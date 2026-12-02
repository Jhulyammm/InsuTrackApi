// Nodo 5 - Plataforma de pesaje
// Celda de carga con HX711 (DT en D5, SCK en D6); LED RGB como actuador.

#include <ESP8266WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <ESP8266HTTPClient.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Crypto.h>
#include <EEPROM.h>              // guarda el contador de comandos
#include "HX711.h"               // librería "HX711 Arduino Library" de bogde
#include "secretos.h"            // WIFI_SSID, WIFI_PASSWORD, API_URL y LLAVE_NODO

const char* mqtt_server = "broker.hivemq.com";
const int mqtt_port = 1883;

const char* NODO_ID = "N5";
const char* TOPIC_TELEMETRIA = "insutrack/equipo/N5/telemetria";
const char* TOPIC_ESTADO     = "insutrack/equipo/N5/estado";
const char* TOPIC_COMANDO    = "insutrack/equipo/N5/comando";
const char* TOPIC_RESPUESTA  = "insutrack/equipo/N5/respuesta";

const bool MODO_DEMO = true;   // true: latido cada 30 s

const unsigned long INTERVALO_LECTURA_MS = 2000;
const unsigned long INTERVALO_VIVO_MS = 5000;
const unsigned long LATIDO_MS = MODO_DEMO ? 30000 : 300000;  // máximo sin mandar nada a la API
const unsigned long INTERVALO_RECONEXION_MS = 10000;

const int PIN_HX711_DT = D5;
const int PIN_HX711_SCK = D4;
const int PIN_LED_R = D1;
const int PIN_LED_G = D7;
const int PIN_LED_B = D2;
const bool LED_ANODO_COMUN = false;
const bool MODO_CALIBRACION = false;

float FACTOR_CALIBRACION = 410.0;
float pesoEsperado_g = 110.0;   // peso correcto: de 70 a 150 g (110 ± 40)
float TOLERANCIA_G = 40.0;      // se cambia con el comando limite
const float RANGO_ESTABLE_G = 15.0;
const int MUESTRAS = 10;
const float CAMBIO_MINIMO_G = 20.0;

unsigned long ultimaLectura = 0;
unsigned long ultimoVivo = 0;
unsigned long ultimoEnvioHttp = 0;
unsigned long ultimoIntentoMQTT = 0;
unsigned long seqActual = 1;

float ultimoPeso_g = 0;
bool hayPeso = false;               // ya hubo una lectura estable
float ultimoPesoEnviado = -100000;  // último valor enviado a la API
bool habiaDiferencia = false;
bool lecturaInestable = false;
String estadoActual = "online";

// Comandos
String apiUrl = API_URL;
long ultimoContador = 0;
String modoActuador = "auto";
bool pedirLecturaAhora = false;
unsigned long identificarHasta = 0;

HX711 balanza;
WiFiClient espClient;
PubSubClient client(espClient);

void colorLED(bool r, bool g, bool b) {
  if (LED_ANODO_COMUN) { r = !r; g = !g; b = !b; }
  digitalWrite(PIN_LED_R, r ? HIGH : LOW);
  digitalWrite(PIN_LED_G, g ? HIGH : LOW);
  digitalWrite(PIN_LED_B, b ? HIGH : LOW);
}

void setup_wifi() {
  delay(100);
  Serial.println();
  Serial.print("macAddress: ");
  Serial.println(WiFi.macAddress());
  Serial.print("Conectando WiFi --> ");
  Serial.println(WIFI_SSID);

  WiFi.mode(WIFI_STA);
  WiFi.setSleepMode(WIFI_MODEM_SLEEP);   // ahorro de energía
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);   // no espera: el ESP8266 conecta solo y revisarWiFi() avisa
}

bool wifiConectado = false;

// Avisa una sola vez cuando el Wi-Fi se conecta o se pierde
void revisarWiFi() {
  bool conectado = (WiFi.status() == WL_CONNECTED);
  if (conectado == wifiConectado) return;
  wifiConectado = conectado;
  if (conectado) {
    Serial.print("WiFi conectado! IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("WiFi desconectado");
  }
}

// firma
// HMAC-SHA256 con la llave del nodo, en hexadecimal
String firmar(const String& texto) {
  return experimental::crypto::SHA256::hmac(texto, LLAVE_NODO, strlen(LLAVE_NODO), 32);
}

double redondear(float valor) {
  return round(valor * 10.0) / 10.0;
}

// mensajes
// JSON de una medición
String armarMedicion(float valor, const char* motivo) {
  JsonDocument doc;
  doc["nodo"] = NODO_ID;
  doc["sensor"] = "HX711";
  doc["variable"] = "peso";
  doc["valor"] = redondear(valor);
  doc["unidad"] = "g";
  doc["seq"] = seqActual;
  doc["uptime_ms"] = millis();
  doc["motivo"] = motivo;
  seqActual++;

  String texto;
  serializeJson(doc, texto);
  return texto;
}

// Telemetría en vivo por MQTT: JSON, salto de línea y firma
void publicarVivo(float valor) {
  if (!client.connected()) return;
  String json = armarMedicion(valor, "vivo");
  String mensaje = json + "\n" + firmar(json);
  if (client.publish(TOPIC_TELEMETRIA, mensaje.c_str())) {
    Serial.print("[MQTT TX] ");
    Serial.println(json);
  } else {
    Serial.println("Error al publicar mensaje");
  }
}

// Estado retenido y firmado: online, normal o alerta:<tipo>
void publicarEstado(const String& texto) {
  estadoActual = texto;
  if (!client.connected()) return;
  String mensaje = texto + "\n" + firmar(texto);
  client.publish(TOPIC_ESTADO, mensaje.c_str(), true);
  Serial.print("[ESTADO] ");
  Serial.println(texto);
}

// Cola en RAM de envíos pendientes, en orden de llegada; se vacía de uno en uno en loop()
const int COLA_MAX = 24;
const unsigned long INTERVALO_COLA_MS = 5000;        // espera tras una falla
const unsigned long INTERVALO_COLA_RAPIDO_MS = 300;  // espera tras un envío exitoso

struct Pendiente {
  char ruta[16];
  char cuerpo[240];
};

Pendiente cola[COLA_MAX];
int colaInicio = 0;      // posición del más viejo
int colaPendientes = 0;
unsigned long descartadas = 0;
unsigned long ultimoIntentoCola = 0;
unsigned long esperaCola = INTERVALO_COLA_MS;

// Guarda ruta y cuerpo tal cual; la firma se calcula al mandar
void encolar(const char* ruta, const String& cuerpo) {
  if (strlen(ruta) >= sizeof(cola[0].ruta) || cuerpo.length() >= sizeof(cola[0].cuerpo)) {
    Serial.println("[COLA] no cabe, no se guardó");
    return;
  }
  if (colaPendientes == COLA_MAX) {
    colaInicio = (colaInicio + 1) % COLA_MAX;
    colaPendientes--;
    descartadas++;
    Serial.println("[COLA] llena, se descartó el más viejo");
  }
  Pendiente& p = cola[(colaInicio + colaPendientes) % COLA_MAX];
  strcpy(p.ruta, ruta);
  strcpy(p.cuerpo, cuerpo.c_str());
  colaPendientes++;
  Serial.print("[COLA] guardado (");
  Serial.print(colaPendientes);
  Serial.println(" pendientes)");
}

// Sin red, timeout o error del servidor: vale la pena reintentar
bool fallaDeRed(int codigo) {
  return codigo <= 0 || codigo >= 500;
}

// POST a la API con la firma en el encabezado X-Firma; regresa el código HTTP (0 si no hay Wi-Fi)
int mandarHttp(const char* ruta, const String& cuerpo) {
  if (WiFi.status() != WL_CONNECTED) return 0;

  // https para el túnel, http para la IP local
  WiFiClient clienteHttp;
  WiFiClientSecure clienteHttps;
  HTTPClient http;
  String url = apiUrl + ruta;
  if (url.startsWith("https://")) {
    clienteHttps.setInsecure();
    clienteHttps.setTimeout(3000);
    http.begin(clienteHttps, url);
  } else {
    clienteHttp.setTimeout(3000);
    http.begin(clienteHttp, url);
  }
  http.setTimeout(3000);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-Nodo", NODO_ID);
  http.addHeader("X-Firma", firmar(cuerpo));

  int codigo = http.POST(cuerpo);
  String respuesta = http.getString();
  http.end();

  if (codigo == 201) {
    JsonDocument doc;
    deserializeJson(doc, respuesta);
    Serial.print("[HTTP OK] id=");
    Serial.print(doc["datos"]["id"].as<long>());
    Serial.print("  ");
    Serial.println(ruta);
    return codigo;
  }
  Serial.print("[HTTP ERROR] codigo=");
  Serial.print(codigo);
  Serial.print("  ");
  Serial.print(url);
  Serial.print("  ");
  Serial.println(respuesta);
  return codigo;
}

// Manda y, si falla por red, lo deja en la cola. Con pendientes se forma detrás para no adelantarse
bool enviarHttp(const char* ruta, const String& cuerpo) {
  if (colaPendientes > 0) {
    encolar(ruta, cuerpo);
    return false;
  }
  int codigo = mandarHttp(ruta, cuerpo);
  if (codigo == 201) return true;
  if (fallaDeRed(codigo)) {
    encolar(ruta, cuerpo);
    ultimoIntentoCola = millis();
    esperaCola = INTERVALO_COLA_MS;
  }
  return false;
}

// Manda solo el más viejo, sin volver a encolarlo: a los 300 ms si el anterior salió, a los 5 s si falló
void vaciarCola() {
  if (colaPendientes == 0 || WiFi.status() != WL_CONNECTED) return;
  if (millis() - ultimoIntentoCola < esperaCola) return;
  Pendiente& p = cola[colaInicio];
  int codigo = mandarHttp(p.ruta, String(p.cuerpo));
  ultimoIntentoCola = millis();
  if (fallaDeRed(codigo)) {
    esperaCola = INTERVALO_COLA_MS;
    return;
  }
  esperaCola = INTERVALO_COLA_RAPIDO_MS;
  colaInicio = (colaInicio + 1) % COLA_MAX;
  colaPendientes--;
  Serial.print(codigo == 201 ? "[COLA] enviado, quedan " : "[COLA] la API lo rechazó, quedan ");
  Serial.println(colaPendientes);
}

// Medición a la API (se guarda en la base)
void enviarPeso(float valor, const char* motivo) {
  String cuerpo = armarMedicion(valor, motivo);
  Serial.print("[HTTP TX] ");
  Serial.println(cuerpo);
  enviarHttp("/api/mediciones", cuerpo);
  ultimoPesoEnviado = valor;
  ultimoEnvioHttp = millis();   // aunque falle el POST
}

// Evento de alerta: "inicio" o "fin"
void enviarEvento(const char* estado, float valor, const String& detalle) {
  JsonDocument doc;
  doc["nodo"] = NODO_ID;
  doc["tipo"] = "peso_incorrecto";
  doc["estado"] = estado;
  doc["valor"] = redondear(valor);
  doc["detalle"] = detalle;
  String cuerpo;
  serializeJson(doc, cuerpo);
  Serial.print("[HTTP TX] ");
  Serial.println(cuerpo);
  enviarHttp("/api/eventos", cuerpo);
}

// comandos
// El contador de comandos sobrevive a reinicios: uint32 en la dirección 0 y la marca "ITK1" en la 4
const char MARCA_CONTADOR[4] = {'I', 'T', 'K', '1'};

void cargarContador() {
  char marca[4];
  uint32_t guardado = 0;
  EEPROM.get(4, marca);
  if (memcmp(marca, MARCA_CONTADOR, 4) == 0) EEPROM.get(0, guardado);
  ultimoContador = guardado;
  Serial.print("Último contador de comandos: ");
  Serial.println(ultimoContador);
}

void guardarContador() {
  EEPROM.put(0, (uint32_t)ultimoContador);
  EEPROM.put(4, MARCA_CONTADOR);
  EEPROM.commit();
}

// Respuesta: "contador|resultado", salto de línea y firma
void responderComando(const String& contador, const char* resultado) {
  String texto = contador + "|" + resultado;
  String mensaje = texto + "\n" + firmar(texto);
  client.publish(TOPIC_RESPUESTA, mensaje.c_str());
  Serial.print("[COMANDO] respuesta: ");
  Serial.println(texto);
}

// Formato: accion|valor|contador|firma
void procesarComando(String mensaje) {
  mensaje.trim();
  int p1 = mensaje.indexOf('|');
  int p2 = mensaje.indexOf('|', p1 + 1);
  int p3 = mensaje.indexOf('|', p2 + 1);
  if (p1 < 0 || p2 < 0 || p3 < 0) {
    Serial.println("[COMANDO] rechazado: no tiene el formato accion|valor|contador|firma");
    return;
  }
  String accion = mensaje.substring(0, p1);
  String valor = mensaje.substring(p1 + 1, p2);
  String contadorTexto = mensaje.substring(p2 + 1, p3);
  String firma = mensaje.substring(p3 + 1);
  long contador = contadorTexto.toInt();

  // la firma incluye el id del nodo
  String firmado = String(NODO_ID) + "|" + accion + "|" + valor + "|" + contadorTexto;
  if (!firmar(firmado).equalsIgnoreCase(firma)) {
    Serial.println("[COMANDO] rechazado: la firma no cuadra (no lo mandó la API)");
    responderComando(contadorTexto, "firma_invalida");
    return;
  }
  if (contador <= ultimoContador) {
    Serial.println("[COMANDO] rechazado: contador repetido o viejo (posible copia)");
    responderComando(contadorTexto, "repetido");
    return;
  }
  ultimoContador = contador;
  guardarContador();

  if (accion == "leer_ahora") {
    pedirLecturaAhora = true;
    responderComando(contadorTexto, "ok");
  } else if (accion == "actuador" && (valor == "on" || valor == "off" || valor == "auto")) {
    modoActuador = valor;
    Serial.print("[COMANDO] LED en modo ");
    Serial.println(modoActuador);
    responderComando(contadorTexto, "ok");
  } else if (accion == "api_url") {
    apiUrl = valor;
    Serial.print("[COMANDO] nueva URL de la API: ");
    Serial.println(apiUrl);
    responderComando(contadorTexto, "ok");
  } else if (accion == "identificar") {
    identificarHasta = millis() + 3000;
    responderComando(contadorTexto, "ok");
  } else if (accion == "limite") {
    float tolerancia = valor.toFloat();
    if (tolerancia >= 1 && tolerancia <= 1000) {
      TOLERANCIA_G = tolerancia;
      String resultado = "ok limite=" + String(TOLERANCIA_G);
      responderComando(contadorTexto, resultado.c_str());
    } else {
      responderComando(contadorTexto, "valor_invalido");
    }
  } else if (accion == "diagnostico") {
    String resultado = "ok rssi=" + String(WiFi.RSSI()) + " heap=" + String(ESP.getFreeHeap())
                       + " uptime=" + String(millis() / 1000) + " ip=" + WiFi.localIP().toString()
                       + " cola=" + String(colaPendientes) + " descartadas=" + String(descartadas)
                       + " contador=" + String(ultimoContador);
    responderComando(contadorTexto, resultado.c_str());
  } else {
    Serial.println("[COMANDO] rechazado: accion desconocida");
    responderComando(contadorTexto, "desconocido");
  }
}

void callback(char* topic, byte* payload, unsigned int length) {
  String mensaje = "";
  for (unsigned int i = 0; i < length; i++) {
    mensaje += (char)payload[i];
  }
  Serial.print("Mensaje recibido en [");
  Serial.print(topic);
  Serial.print("]: ");
  Serial.println(mensaje);

  if (strcmp(topic, TOPIC_COMANDO) == 0) {
    procesarComando(mensaje);
  }
}

void mantenerMQTT() {
  if (WiFi.status() != WL_CONNECTED) return;

  if (client.connected()) {
    client.loop();
    return;
  }

  unsigned long ahora = millis();
  if (ahora - ultimoIntentoMQTT >= INTERVALO_RECONEXION_MS) {
    ultimoIntentoMQTT = ahora;
    // id fijo por placa; último deseo "offline" en el tópico de estado
    String clientId = String("InsuTrack-") + NODO_ID + "-" + String(ESP.getChipId());
    Serial.print("Conectando a MQTT... ");
    if (client.connect(clientId.c_str(), TOPIC_ESTADO, 0, true, "offline")) {
      Serial.println("conectado");
      client.subscribe(TOPIC_COMANDO);
      publicarEstado(estadoActual);
    } else {
      Serial.print("fallo rc=");
      Serial.println(client.state());
    }
  }
}

bool leerPesoEstable(float &peso) {
  if (!balanza.is_ready()) {
    Serial.println("ERROR: HX711 no responde, revisar conexiones");
    return false;
  }
  float suma = 0, minimo = 100000, maximo = -100000;
  for (int i = 0; i < MUESTRAS; i++) {
    float m = balanza.get_units(1);
    suma += m;
    if (m < minimo) minimo = m;
    if (m > maximo) maximo = m;
  }
  peso = suma / MUESTRAS;
  return (maximo - minimo) <= RANGO_ESTABLE_G;
}

// auto: verde = coincide, rojo = no coincide, azul = inestable. on = rojo, off = apagado. identificar: azul a 4 Hz
void aplicarLED() {
  if (millis() < identificarHasta) { colorLED(false, false, (millis() / 125) % 2); return; }
  if (modoActuador == "on")  { colorLED(true, false, false); return; }
  if (modoActuador == "off") { colorLED(false, false, false); return; }
  if (lecturaInestable)     colorLED(false, false, true);
  else if (habiaDiferencia) colorLED(true, false, false);
  else                      colorLED(false, true, false);
}

void procesarNodo() {
  float peso;
  bool estable = leerPesoEstable(peso);
  if (!estable) {
    lecturaInestable = true;
    aplicarLED();
    Serial.println("Lectura inestable (hielera en movimiento), se espera a que este quieta");
    return;
  }
  lecturaInestable = false;
  ultimoPeso_g = peso;
  hayPeso = true;

  float diferencia = peso - pesoEsperado_g;
  bool hayDiferencia = fabs(diferencia) > TOLERANCIA_G;
  bool antes = habiaDiferencia;
  habiaDiferencia = hayDiferencia;
  aplicarLED();

  if (hayDiferencia && !antes) {
    Serial.print("¡ALERTA! El peso no coincide | Medido (g): ");
    Serial.print(peso, 1);
    Serial.print(" | Esperado (g): ");
    Serial.print(pesoEsperado_g, 1);
    Serial.print(" | Diferencia (g): ");
    Serial.println(diferencia, 1);
    publicarEstado("alerta:peso_incorrecto");
    enviarEvento("inicio", peso, "esperado " + String(pesoEsperado_g, 0) + " g, diferencia " + String(diferencia, 1) + " g");
    enviarPeso(peso, "alerta");
  } else if (!hayDiferencia && antes) {
    Serial.print("Peso correcto otra vez | Medido (g): ");
    Serial.println(peso, 1);
    publicarEstado("normal");
    enviarEvento("fin", peso, "volvio a " + String(peso, 1) + " g");
    enviarPeso(peso, "alerta");
  } else if (fabs(peso - ultimoPesoEnviado) >= CAMBIO_MINIMO_G) {
    enviarPeso(peso, "cambio");
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  colorLED(false, false, true);

  balanza.begin(PIN_HX711_DT, PIN_HX711_SCK);
  balanza.set_scale(MODO_CALIBRACION ? 1.0 : FACTOR_CALIBRACION);
  balanza.tare();
  Serial.println("Balanza lista (tarada en cero)");

  if (MODO_CALIBRACION) return;

  EEPROM.begin(16);
  cargarContador();
  setup_wifi();
  client.setServer(mqtt_server, mqtt_port);
  client.setSocketTimeout(3);   // segundos máximos esperando respuesta del broker
  client.setCallback(callback);
  client.setBufferSize(512);  // el mensaje firmado no cabe en los 256 bytes de fábrica
}

void loop() {
  if (MODO_CALIBRACION) {
    Serial.print("Valor crudo (pon un peso conocido): ");
    Serial.println(balanza.get_value(10), 0);
    delay(1000);
    return;
  }

  revisarWiFi();
  mantenerMQTT();
  vaciarCola();
  unsigned long ahora = millis();

  // la lectura del HX711 bloquea ~1 s, así que se pausa mientras dura identificar
  if (ahora - ultimaLectura >= INTERVALO_LECTURA_MS && identificarHasta == 0) {
    ultimaLectura = ahora;
    procesarNodo();
  }

  // identificar: el LED se refresca en cada vuelta y vuelve a lo normal al terminar
  if (identificarHasta > 0) {
    if (millis() >= identificarHasta) identificarHasta = 0;
    aplicarLED();
  }

  if (!hayPeso) return;

  // telemetría en vivo (no se guarda)
  if (ahora - ultimoVivo >= INTERVALO_VIVO_MS) {
    ultimoVivo = ahora;
    Serial.print("Estado ");
    Serial.print(estadoActual);
    Serial.print(" | Peso (g): ");
    Serial.println(ultimoPeso_g, 1);
    publicarVivo(ultimoPeso_g);
  }

  // latido a la API
  if (millis() - ultimoEnvioHttp >= LATIDO_MS) {
    enviarPeso(ultimoPeso_g, "latido");
  }

  // leer_ahora se atiende fuera del callback de MQTT
  if (pedirLecturaAhora) {
    pedirLecturaAhora = false;
    enviarPeso(ultimoPeso_g, "comando");
  }
}

// Nodo 2 - Apertura de tapa y movimiento
// Botón de tapa y PIR HC-SR501; LED RGB como actuador.

#include <ESP8266WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <ESP8266HTTPClient.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Crypto.h>
#include <EEPROM.h>              // guarda el contador de comandos
#include "secretos.h"            // WIFI_SSID, WIFI_PASSWORD, API_URL y LLAVE_NODO

const char* mqtt_server = "broker.hivemq.com";
const int mqtt_port = 1883;

// configuración por nodo
const char* NODO_ID = "N2";
const char* TOPIC_TELEMETRIA = "insutrack/equipo/N2/telemetria";
const char* TOPIC_ESTADO     = "insutrack/equipo/N2/estado";
const char* TOPIC_COMANDO    = "insutrack/equipo/N2/comando";
const char* TOPIC_RESPUESTA  = "insutrack/equipo/N2/respuesta";

const bool MODO_DEMO = true;   // true: latido cada 30 s

const unsigned long INTERVALO_LECTURA_MS = 200;
const unsigned long INTERVALO_VIVO_MS = 5000;
const unsigned long LATIDO_MS = MODO_DEMO ? 30000 : 300000;  // máximo sin mandar nada a la API
const unsigned long INTERVALO_RECONEXION_MS = 10000;
unsigned long TIEMPO_MAX_ABIERTA_MS = 30000;  // más de 30 s abierta es alerta (comando limite)

// Pines
const int PIN_BOTON = D5;   // botón a GND: presionado = tapa cerrada (LOW), suelto = tapa abierta (HIGH)
const int PIN_PIR = D6;     // salida del PIR HC-SR501 (alimentado a 5 V por VIN)
const int PIN_LED_R = D1;
const int PIN_LED_G = D2;
const int PIN_LED_B = D7;
const bool LED_ANODO_COMUN = false;   // LED RGB de cátodo común

unsigned long ultimaLectura = 0;
unsigned long ultimoVivo = 0;
unsigned long ultimoEnvioHttp = 0;
unsigned long ultimoIntentoMQTT = 0;
unsigned long seqActual = 1;

bool tapaAbierta = false;
bool movimiento = false;
bool tapaAbiertaEnviada = false;   // último valor enviado a la API
bool movimientoEnviado = false;
bool primeraLectura = true;
unsigned long momentoApertura = 0; // ms
bool enAlerta = false;
String estadoActual = "online";

// Comandos
String apiUrl = API_URL;
long ultimoContador = 0;
String modoActuador = "auto";
bool pedirLecturaAhora = false;
unsigned long identificarHasta = 0;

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

// mensajes
// JSON de una medición
String armarMedicion(const char* sensor, const char* variable, int valor, const char* motivo) {
  JsonDocument doc;
  doc["nodo"] = NODO_ID;
  doc["sensor"] = sensor;
  doc["variable"] = variable;
  doc["valor"] = valor;
  doc["unidad"] = "bool";
  doc["seq"] = seqActual;
  doc["uptime_ms"] = millis();
  doc["motivo"] = motivo;
  seqActual++;

  String texto;
  serializeJson(doc, texto);
  return texto;
}

// Telemetría en vivo por MQTT: JSON, salto de línea y firma
void publicarVivo(const char* sensor, const char* variable, int valor) {
  if (!client.connected()) return;
  String json = armarMedicion(sensor, variable, valor, "vivo");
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
void enviarMedicion(const char* sensor, const char* variable, int valor, const char* motivo) {
  String cuerpo = armarMedicion(sensor, variable, valor, motivo);
  Serial.print("[HTTP TX] ");
  Serial.println(cuerpo);
  enviarHttp("/api/mediciones", cuerpo);
  ultimoEnvioHttp = millis();   // aunque falle el POST
}

void enviarTapa(const char* motivo) {
  enviarMedicion("BOTON", "tapa_abierta", tapaAbierta ? 1 : 0, motivo);
  tapaAbiertaEnviada = tapaAbierta;
}

void enviarMovimiento(const char* motivo) {
  enviarMedicion("PIR", "movimiento", movimiento ? 1 : 0, motivo);
  movimientoEnviado = movimiento;
}

// Evento de alerta: "inicio" o "fin"
void enviarEvento(const char* tipo, const char* estado, float valor, const String& detalle) {
  JsonDocument doc;
  doc["nodo"] = NODO_ID;
  doc["tipo"] = tipo;
  doc["estado"] = estado;
  doc["valor"] = round(valor * 10.0) / 10.0;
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
    float segundos = valor.toFloat();
    if (segundos >= 3 && segundos <= 600) {
      TIEMPO_MAX_ABIERTA_MS = (unsigned long)(segundos * 1000 + 0.5);
      String resultado = "ok limite=" + String(TIEMPO_MAX_ABIERTA_MS / 1000.0);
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

// Mantener conexión MQTT
void mantenerMQTT() {
  if (WiFi.status() != WL_CONNECTED) return;

  if (client.connected()) {
    client.loop();
    return;
  }

  unsigned long ahora = millis();

  if (ahora - ultimoIntentoMQTT >= INTERVALO_RECONEXION_MS) {
    ultimoIntentoMQTT = ahora;

    String clientId = String("InsuTrack-") + NODO_ID
                      + "-" + String(ESP.getChipId());

    Serial.print("Conectando a MQTT... ");

    // último deseo: "offline" retenido en el tópico de estado
    if (client.connect(clientId.c_str(),
                       TOPIC_ESTADO, 0, true, "offline")) {

      Serial.println("conectado");
      client.subscribe(TOPIC_COMANDO);
      publicarEstado(estadoActual);

    } else {
      Serial.print("fallo rc=");
      Serial.println(client.state());
    }
  }
}

// auto: verde = cerrada, azul = abierta, rojo = alerta. on = rojo, off = apagado. identificar: azul a 4 Hz
void aplicarLED() {
  if (millis() < identificarHasta) { colorLED(false, false, (millis() / 125) % 2); return; }
  if (modoActuador == "on")  { colorLED(true, false, false); return; }
  if (modoActuador == "off") { colorLED(false, false, false); return; }
  if (enAlerta)         colorLED(true, false, false);   // rojo
  else if (tapaAbierta) colorLED(false, false, true);   // azul
  else                  colorLED(false, true, false);   // verde
}

// Lectura del botón y del PIR
void procesarNodo(unsigned long ahora) {
  bool abiertaAhora = (digitalRead(PIN_BOTON) == HIGH);   // suelto = abierta
  movimiento = (digitalRead(PIN_PIR) == HIGH);
  bool seCerroLaAlerta = false;

  if (abiertaAhora && !tapaAbierta) {
    momentoApertura = ahora;
    Serial.println("Tapa abierta");
  }

  if (!abiertaAhora && tapaAbierta) {
    float segundos = (ahora - momentoApertura) / 1000.0;
    Serial.print("Tapa cerrada. Estuvo abierta (s): ");
    Serial.println(segundos, 1);
    if (enAlerta) {
      // cierra la alerta con los segundos que estuvo abierta
      enAlerta = false;
      tapaAbierta = false;
      aplicarLED();
      publicarEstado("normal");
      enviarEvento("tapa_abierta", "fin", segundos, "cerrada despues de " + String(segundos, 1) + " s");
      seCerroLaAlerta = true;
    }
  }
  tapaAbierta = abiertaAhora;
  if (seCerroLaAlerta) enviarTapa("alerta");   // medición de salida de alerta (tapa = 0)

  // abierta más de TIEMPO_MAX_ABIERTA_MS: alerta
  if (tapaAbierta && !enAlerta && (ahora - momentoApertura >= TIEMPO_MAX_ABIERTA_MS)) {
    enAlerta = true;
    aplicarLED();
    publicarEstado("alerta:tapa_abierta");
    Serial.println("¡ALERTA! La tapa lleva más de " + String(TIEMPO_MAX_ABIERTA_MS / 1000) + " s abierta");
    enviarEvento("tapa_abierta", "inicio", (ahora - momentoApertura) / 1000.0, "mas de " + String(TIEMPO_MAX_ABIERTA_MS / 1000) + " s abierta");
    enviarTapa("alerta");
  }

  aplicarLED();

  // cualquier cambio de la tapa o del PIR se manda a la API
  if (primeraLectura || tapaAbierta != tapaAbiertaEnviada) {
    enviarTapa("cambio");
  }
  if (primeraLectura || movimiento != movimientoEnviado) {
    if (movimiento) Serial.println("Movimiento detectado por el PIR");
    enviarMovimiento("cambio");
  }
  primeraLectura = false;
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_BOTON, INPUT_PULLUP);
  pinMode(PIN_PIR, INPUT);
  pinMode(PIN_LED_R, OUTPUT);
  pinMode(PIN_LED_G, OUTPUT);
  pinMode(PIN_LED_B, OUTPUT);
  colorLED(false, false, false);

  EEPROM.begin(16);
  cargarContador();
  setup_wifi();
  client.setServer(mqtt_server, mqtt_port);
  client.setSocketTimeout(3);   // segundos máximos esperando respuesta del broker
  client.setCallback(callback);
  client.setBufferSize(512);  // el mensaje firmado no cabe en los 256 bytes de fábrica
}

void loop() {
  revisarWiFi();
  mantenerMQTT();
  vaciarCola();
  unsigned long ahora = millis();

  if (ahora - ultimaLectura >= INTERVALO_LECTURA_MS) {
    ultimaLectura = ahora;
    procesarNodo(ahora);
  }

  // identificar: el actuador se refresca en cada vuelta y vuelve a lo normal al terminar
  if (identificarHasta > 0) {
    if (millis() >= identificarHasta) identificarHasta = 0;
    aplicarLED();
  }

  // telemetría en vivo (no se guarda)
  if (ahora - ultimoVivo >= INTERVALO_VIVO_MS) {
    ultimoVivo = ahora;
    publicarVivo("BOTON", "tapa_abierta", tapaAbierta ? 1 : 0);
    publicarVivo("PIR", "movimiento", movimiento ? 1 : 0);
  }

  // latido a la API
  if (millis() - ultimoEnvioHttp >= LATIDO_MS) {
    enviarTapa("latido");
    enviarMovimiento("latido");
  }

  // leer_ahora se atiende fuera del callback de MQTT
  if (pedirLecturaAhora) {
    pedirLecturaAhora = false;
    enviarTapa("comando");
    enviarMovimiento("comando");
  }
}

// Nodo 4 - Exposición a luz
// Fotorresistencia (LDR) en A0; LED rojo en D5 como actuador.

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
const char* NODO_ID = "N4";
const char* TOPIC_TELEMETRIA = "insutrack/equipo/N4/telemetria";
const char* TOPIC_ESTADO     = "insutrack/equipo/N4/estado";
const char* TOPIC_COMANDO    = "insutrack/equipo/N4/comando";
const char* TOPIC_RESPUESTA  = "insutrack/equipo/N4/respuesta";

const bool MODO_DEMO = true;   // true: latido cada 30 s

const unsigned long INTERVALO_LECTURA_MS = 200;
const unsigned long INTERVALO_VIVO_MS = 5000;
const unsigned long LATIDO_MS = MODO_DEMO ? 30000 : 300000;  // máximo sin mandar nada a la API
const unsigned long INTERVALO_RECONEXION_MS = 10000;

// Pines y umbrales
const int PIN_LDR = A0;
const int PIN_LED = D5;
int UMBRAL_LUZ = 35;                // ADC medido: 7-8 tapado, 10-12 cuarto normal, 50-65 luz directa (comando limite)
int UMBRAL_LUZ_APAGADO = 30;        // la alerta se apaga abajo de este valor
const float CAMBIO_MINIMO = 10;     // ADC

unsigned long ultimaLectura = 0;
unsigned long ultimoVivo = 0;
unsigned long ultimoEnvioHttp = 0;
unsigned long ultimoIntentoMQTT = 0;
unsigned long seqActual = 1;

int ultimaLecturaLuz = 0;
float ultimoValorEnviado = -1000;  // último valor enviado a la API
bool habiaLuzDirecta = false;
String estadoActual = "online";

// Comandos
String apiUrl = API_URL;
long ultimoContador = 0;
String modoActuador = "auto";     // auto, on u off
bool pedirLecturaAhora = false;
unsigned long identificarHasta = 0;

WiFiClient espClient;
PubSubClient client(espClient);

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
  return round(valor * 100.0) / 100.0;
}

// mensajes
// JSON de una medición
String armarMedicion(const char* sensor, const char* variable, float valor, const char* unidad, const char* motivo) {
  JsonDocument doc;
  doc["nodo"] = NODO_ID;
  doc["sensor"] = sensor;
  doc["variable"] = variable;
  doc["valor"] = redondear(valor);
  doc["unidad"] = unidad;
  doc["seq"] = seqActual;
  doc["uptime_ms"] = millis();
  doc["motivo"] = motivo;
  seqActual++;

  String texto;
  serializeJson(doc, texto);
  return texto;
}

// Telemetría en vivo por MQTT: JSON, salto de línea y firma
void publicarVivo(const char* sensor, const char* variable, float valor, const char* unidad) {
  if (!client.connected()) return;
  String json = armarMedicion(sensor, variable, valor, unidad, "vivo");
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
void enviarMedicion(const char* sensor, const char* variable, float valor, const char* unidad, const char* motivo) {
  String cuerpo = armarMedicion(sensor, variable, valor, unidad, motivo);
  Serial.print("[HTTP TX] ");
  Serial.println(cuerpo);
  enviarHttp("/api/mediciones", cuerpo);
  // se actualiza aunque falle el POST
  ultimoValorEnviado = valor;
  ultimoEnvioHttp = millis();
}

// Evento de alerta: "inicio" o "fin"
void enviarEvento(const char* tipo, const char* estado, float valor, const String& detalle) {
  JsonDocument doc;
  doc["nodo"] = NODO_ID;
  doc["tipo"] = tipo;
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
    float umbral = valor.toFloat();
    if (umbral >= 15 && umbral <= 1000) {
      UMBRAL_LUZ = (int)(umbral + 0.5);
      UMBRAL_LUZ_APAGADO = UMBRAL_LUZ - 5;
      String resultado = "ok limite=" + String(UMBRAL_LUZ);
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

// on/off fuerzan el LED; en auto lo decide la alerta; identificar lo hace parpadear a 4 Hz
void aplicarLED(bool encendidoAutomatico) {
  bool encender = encendidoAutomatico;
  if (modoActuador == "on") encender = true;
  if (modoActuador == "off") encender = false;
  if (millis() < identificarHasta) encender = (millis() / 125) % 2;
  digitalWrite(PIN_LED, encender ? HIGH : LOW);
}

// Lectura de la LDR y control del LED
void procesarNodo() {
  int lecturaLuz = analogRead(PIN_LDR);
  ultimaLecturaLuz = lecturaLuz;

  // histéresis entre UMBRAL_LUZ y UMBRAL_LUZ_APAGADO
  bool hayLuzDirecta;
  if (habiaLuzDirecta) {
    hayLuzDirecta = (lecturaLuz >= UMBRAL_LUZ_APAGADO);
  } else {
    hayLuzDirecta = (lecturaLuz >= UMBRAL_LUZ);
  }

  aplicarLED(hayLuzDirecta);

  if (hayLuzDirecta && !habiaLuzDirecta) {
    Serial.print("¡ALERTA! La insulina se está exponiendo a luz directa | Lectura luz (ADC): ");
    Serial.println(lecturaLuz);
    publicarEstado("alerta:luz");
    enviarEvento("luz", "inicio", lecturaLuz, "umbral " + String(UMBRAL_LUZ) + " ADC");
    enviarMedicion("LDR", "luz_adc", lecturaLuz, "ADC", "alerta");
  } else if (!hayLuzDirecta && habiaLuzDirecta) {
    Serial.print("Vuelve a condición normal | Lectura luz (ADC): ");
    Serial.println(lecturaLuz);
    publicarEstado("normal");
    enviarEvento("luz", "fin", lecturaLuz, "bajo de " + String(UMBRAL_LUZ_APAGADO) + " ADC");
    enviarMedicion("LDR", "luz_adc", lecturaLuz, "ADC", "alerta");
  } else if (fabs(lecturaLuz - ultimoValorEnviado) >= CAMBIO_MINIMO) {
    enviarMedicion("LDR", "luz_adc", lecturaLuz, "ADC", "cambio");
  }

  habiaLuzDirecta = hayLuzDirecta;
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);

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
    procesarNodo();
  }

  // identificar: el LED se refresca en cada vuelta y vuelve a lo normal al terminar
  if (identificarHasta > 0) {
    if (millis() >= identificarHasta) identificarHasta = 0;
    aplicarLED(habiaLuzDirecta);
  }

  // telemetría en vivo (no se guarda)
  if (ahora - ultimoVivo >= INTERVALO_VIVO_MS) {
    ultimoVivo = ahora;
    Serial.print("Reporte en vivo (");
    Serial.print(estadoActual);
    Serial.print(") | Lectura luz (ADC): ");
    Serial.println(ultimaLecturaLuz);
    publicarVivo("LDR", "luz_adc", ultimaLecturaLuz, "ADC");
  }

  // latido a la API
  if (millis() - ultimoEnvioHttp >= LATIDO_MS) {
    enviarMedicion("LDR", "luz_adc", ultimaLecturaLuz, "ADC", "latido");
  }

  // leer_ahora se atiende fuera del callback de MQTT
  if (pedirLecturaAhora) {
    pedirLecturaAhora = false;
    enviarMedicion("LDR", "luz_adc", analogRead(PIN_LDR), "ADC", "comando");
  }
}

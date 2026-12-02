// Base de conexión de un nodo InsuTrack con la API: Wi-Fi, MQTT, HTTPS y firma HMAC-SHA256.
// Solo se modifican la parte 1 (datos del nodo) y la parte 2 (sensor y actuador).

#include <ESP8266WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <ESP8266HTTPClient.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Crypto.h>
#include <EEPROM.h>     // guarda el contador de comandos
#include "secretos.h"   // WIFI_SSID, WIFI_PASSWORD, API_URL y LLAVE_NODO
// librerías del sensor


// Parte 1. Datos del nodo

const char* NODO_ID = "NX";               // N1 a N5
const char* SENSOR = "SENSOR";            // p. ej. "DHT11"

const char* VARIABLE_1 = "variable";      // p. ej. "temperatura"
const char* UNIDAD_1 = "u";               // p. ej. "C"
const float CAMBIO_MINIMO_1 = 1.0;        // cambio mínimo para mandarla a la API

const bool HAY_VARIABLE_2 = false;        // true si el nodo mide dos variables
const char* VARIABLE_2 = "";
const char* UNIDAD_2 = "";
const float CAMBIO_MINIMO_2 = 1.0;

const unsigned long INTERVALO_LECTURA_MS = 1000;
const bool MODO_DEMO = true;                       // true: latido cada 30 s


// Estado del nodo

const char* mqtt_server = "broker.hivemq.com";
const int mqtt_port = 1883;
String TOPIC_TELEMETRIA, TOPIC_ESTADO, TOPIC_COMANDO, TOPIC_RESPUESTA;   // se arman en setup()

const unsigned long INTERVALO_VIVO_MS = 5000;
const unsigned long LATIDO_MS = MODO_DEMO ? 30000 : 300000;
const unsigned long INTERVALO_RECONEXION_MS = 10000;

unsigned long ultimaLectura = 0;
unsigned long ultimoVivo = 0;
unsigned long ultimoEnvioHttp = 0;
unsigned long ultimoIntentoMQTT = 0;
unsigned long seqActual = 1;

float valor1 = 0;              // VARIABLE_1
float valor2 = 0;              // VARIABLE_2
bool lecturaValida = false;
float ultimoEnviado1 = -100000;
float ultimoEnviado2 = -100000;

String alertaActual = "normal";
String estadoActual = "online";

String apiUrl = API_URL;
long ultimoContador = 0;
String modoActuador = "auto";  // auto, on u off
bool pedirLecturaAhora = false;
unsigned long identificarHasta = 0;

WiFiClient espClient;
PubSubClient client(espClient);


// Parte 2. Sensor y actuador

const int PIN_ACTUADOR = D5;   // LED, buzzer o relevador

// begin(), pinMode() y calibración del sensor
void iniciarSensor() {
  pinMode(PIN_ACTUADOR, OUTPUT);
  digitalWrite(PIN_ACTUADOR, LOW);
}

// Guarda la lectura en valor1 (y valor2). Regresa false si la lectura falló.
bool leerSensor() {
  valor1 = analogRead(A0);   // ejemplo
  return true;
}

// "normal" o el tipo de alerta: temperatura_alta, temperatura_baja, tapa_abierta, golpe, inclinacion, luz o peso_incorrecto
String revisarAlerta() {
  if (valor1 > 500) return "ejemplo_alerta";   // ejemplo
  return "normal";
}

// En auto se prende con cualquier alerta; on y off lo fuerzan; identificar lo hace parpadear a 4 Hz
void aplicarActuador(const String& alerta) {
  bool encender = (alerta != "normal");
  if (modoActuador == "on") encender = true;
  if (modoActuador == "off") encender = false;
  if (millis() < identificarHasta) encender = (millis() / 125) % 2;
  digitalWrite(PIN_ACTUADOR, encender ? HIGH : LOW);
}


// Parte 3. Conexión con la API

void conectarWiFi() {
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

// HMAC-SHA256 con la llave del nodo, en hexadecimal
String firmar(const String& texto) {
  return experimental::crypto::SHA256::hmac(texto, LLAVE_NODO, strlen(LLAVE_NODO), 32);
}

double redondear(float valor) {
  return round(valor * 100.0) / 100.0;
}

// JSON de una medición
String armarMedicion(const char* variable, float valor, const char* unidad, const char* motivo) {
  JsonDocument doc;
  doc["nodo"] = NODO_ID;
  doc["sensor"] = SENSOR;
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
void publicarVivo(const char* variable, float valor, const char* unidad) {
  if (!client.connected()) return;
  String json = armarMedicion(variable, valor, unidad, "vivo");
  String mensaje = json + "\n" + firmar(json);
  if (client.publish(TOPIC_TELEMETRIA.c_str(), mensaje.c_str())) {
    Serial.print("[MQTT TX] ");
    Serial.println(json);
  }
}

// Estado retenido y firmado: online, normal o alerta:<tipo>
void publicarEstado(const String& texto) {
  estadoActual = texto;
  if (!client.connected()) return;
  String mensaje = texto + "\n" + firmar(texto);
  client.publish(TOPIC_ESTADO.c_str(), mensaje.c_str(), true);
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

void enviarMedicion(const char* variable, float valor, const char* unidad, const char* motivo) {
  String cuerpo = armarMedicion(variable, valor, unidad, motivo);
  Serial.print("[HTTP TX] ");
  Serial.println(cuerpo);
  enviarHttp("/api/mediciones", cuerpo);
  ultimoEnvioHttp = millis();   // aunque falle el POST
}

void enviarVariable1(const char* motivo) {
  enviarMedicion(VARIABLE_1, valor1, UNIDAD_1, motivo);
  ultimoEnviado1 = valor1;
}

void enviarVariable2(const char* motivo) {
  if (!HAY_VARIABLE_2) return;
  enviarMedicion(VARIABLE_2, valor2, UNIDAD_2, motivo);
  ultimoEnviado2 = valor2;
}

// Evento de alerta: "inicio" o "fin"
void enviarEvento(const String& tipo, const char* estado, float valor, const String& detalle) {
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
  client.publish(TOPIC_RESPUESTA.c_str(), mensaje.c_str());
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
    Serial.println("[COMANDO] rechazado: formato incorrecto");
    return;
  }
  String accion = mensaje.substring(0, p1);
  String valor = mensaje.substring(p1 + 1, p2);
  String contadorTexto = mensaje.substring(p2 + 1, p3);
  String firma = mensaje.substring(p3 + 1);
  long contador = contadorTexto.toInt();

  String firmado = String(NODO_ID) + "|" + accion + "|" + valor + "|" + contadorTexto;
  if (!firmar(firmado).equalsIgnoreCase(firma)) {
    Serial.println("[COMANDO] rechazado: la firma no cuadra");
    responderComando(contadorTexto, "firma_invalida");
    return;
  }
  if (contador <= ultimoContador) {
    Serial.println("[COMANDO] rechazado: contador repetido o viejo");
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
    Serial.print("[COMANDO] actuador en modo ");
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
  } else if (accion == "diagnostico") {
    String resultado = "ok rssi=" + String(WiFi.RSSI()) + " heap=" + String(ESP.getFreeHeap())
                       + " uptime=" + String(millis() / 1000) + " ip=" + WiFi.localIP().toString()
                       + " cola=" + String(colaPendientes) + " descartadas=" + String(descartadas)
                       + " contador=" + String(ultimoContador);
    responderComando(contadorTexto, resultado.c_str());
  } else {
    responderComando(contadorTexto, "desconocido");
  }
}

void callback(char* topic, byte* payload, unsigned int length) {
  String mensaje = "";
  for (unsigned int i = 0; i < length; i++) {
    mensaje += (char)payload[i];
  }
  if (TOPIC_COMANDO == topic) {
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
  if (ahora - ultimoIntentoMQTT < INTERVALO_RECONEXION_MS) return;
  ultimoIntentoMQTT = ahora;

  String clientId = String("InsuTrack-") + NODO_ID + "-" + String(ESP.getChipId());
  Serial.print("Conectando a MQTT... ");
  // último deseo: "offline" retenido en el tópico de estado
  if (client.connect(clientId.c_str(), TOPIC_ESTADO.c_str(), 0, true, "offline")) {
    Serial.println("conectado");
    client.subscribe(TOPIC_COMANDO.c_str());
    publicarEstado(estadoActual);
  } else {
    Serial.print("fallo rc=");
    Serial.println(client.state());
  }
}

// Lectura, alerta y envío de lo representativo
void procesarNodo() {
  if (!leerSensor()) {
    lecturaValida = false;
    Serial.println("Error al leer el sensor");
    return;
  }
  lecturaValida = true;

  String nuevaAlerta = revisarAlerta();
  aplicarActuador(nuevaAlerta);

  if (nuevaAlerta != alertaActual) {
    if (alertaActual != "normal") {
      Serial.println("Fin de la alerta: " + alertaActual);
      enviarEvento(alertaActual, "fin", valor1, "termino la alerta");
    }
    if (nuevaAlerta != "normal") {
      Serial.println("ALERTA: " + nuevaAlerta);
      enviarEvento(nuevaAlerta, "inicio", valor1, "empezo la alerta");
    }
    alertaActual = nuevaAlerta;
    enviarVariable1("alerta");
    enviarVariable2("alerta");
    publicarEstado(alertaActual == "normal" ? String("normal") : "alerta:" + alertaActual);
  } else {
    if (fabs(valor1 - ultimoEnviado1) >= CAMBIO_MINIMO_1) enviarVariable1("cambio");
    if (HAY_VARIABLE_2 && fabs(valor2 - ultimoEnviado2) >= CAMBIO_MINIMO_2) enviarVariable2("cambio");
  }
}

void setup() {
  Serial.begin(115200);
  String base = String("insutrack/equipo/") + NODO_ID + "/";
  TOPIC_TELEMETRIA = base + "telemetria";
  TOPIC_ESTADO = base + "estado";
  TOPIC_COMANDO = base + "comando";
  TOPIC_RESPUESTA = base + "respuesta";
  if (String(NODO_ID) == "NX") {
    Serial.println("OJO: falta poner tu NODO_ID en la parte 1 (N1 a N5)");
  }

  iniciarSensor();
  EEPROM.begin(16);
  cargarContador();
  conectarWiFi();
  client.setServer(mqtt_server, mqtt_port);
  client.setSocketTimeout(3);   // segundos máximos esperando respuesta del broker
  client.setCallback(callback);
  client.setBufferSize(512);   // el mensaje firmado no cabe en los 256 bytes de fábrica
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

  // identificar: el actuador se refresca en cada vuelta y vuelve a lo normal al terminar
  if (identificarHasta > 0) {
    if (millis() >= identificarHasta) identificarHasta = 0;
    aplicarActuador(alertaActual);
  }
  if (!lecturaValida) return;

  if (ahora - ultimoVivo >= INTERVALO_VIVO_MS) {
    ultimoVivo = ahora;
    publicarVivo(VARIABLE_1, valor1, UNIDAD_1);
    if (HAY_VARIABLE_2) publicarVivo(VARIABLE_2, valor2, UNIDAD_2);
  }

  if (millis() - ultimoEnvioHttp >= LATIDO_MS) {
    enviarVariable1("latido");
    enviarVariable2("latido");
  }

  if (pedirLecturaAhora) {
    pedirLecturaAhora = false;
    enviarVariable1("comando");
    enviarVariable2("comando");
  }
}

// Nodo 1 - Temperatura y humedad (Caro)
// DHT11 en D2; ventilador por relevador en D7 y LED rojo en D1.
// La lectura del sensor y el control de los actuadores vienen del código de Caro
// (leerSensor y controlarTemperatura). La conexión con Wi-Fi, MQTT y la API es la
// misma en los 5 nodos.

#include <ESP8266WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <ESP8266HTTPClient.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Crypto.h>
#include <EEPROM.h>              // guarda el contador de comandos
#include <DHT.h>
#include "secretos.h"            // WIFI_SSID, WIFI_PASSWORD, API_URL y LLAVE_NODO

const char* mqtt_server = "broker.hivemq.com";
const int mqtt_port = 1883;

// Configuración del nodo
const char* NODO_ID = "N1";
const char* TOPIC_TELEMETRIA = "insutrack/equipo/N1/telemetria";
const char* TOPIC_ESTADO     = "insutrack/equipo/N1/estado";
const char* TOPIC_COMANDO    = "insutrack/equipo/N1/comando";
const char* TOPIC_RESPUESTA  = "insutrack/equipo/N1/respuesta";

const bool MODO_DEMO = true;   // true: latido cada 30 s y máximo de prueba (25 C)

const unsigned long INTERVALO_LECTURA_MS = 2000;    // el DHT11 se lee máximo 1 vez por segundo
const unsigned long INTERVALO_VIVO_MS = 5000;
const unsigned long LATIDO_MS = MODO_DEMO ? 30000 : 300000;  // máximo sin mandar nada a la API
const unsigned long INTERVALO_RECONEXION_MS = 10000;

// Sensor y actuadores
#define DHTPIN D2
#define DHTTYPE DHT11
#define PIN_VENTILADOR D7   // relevador del ventilador, activo en LOW
#define PIN_LED_ROJO D1     // LED rojo: temperatura baja

// CAMBIAR SOLO ESTOS VALORES PARA LAS PRUEBAS
// RANGO REAL DE LA INSULINA: 2 A 8 °C
const float TEMP_MIN = 2.0;
float TEMP_MAX = MODO_DEMO ? 25.0 : 8.0;   // también se cambia con el comando limite
const float CAMBIO_MINIMO_TEMP = 0.5;   // C
const float CAMBIO_MINIMO_HUM = 3.0;    // %

DHT dht(DHTPIN, DHTTYPE);

unsigned long ultimaLectura = 0;
unsigned long ultimoVivo = 0;
unsigned long ultimoEnvioHttp = 0;
unsigned long ultimoIntentoMQTT = 0;
unsigned long seqActual = 1;

float temperatura = 0;
float humedad = 0;
bool lecturaValida = false;
float ultimaTempEnviada = -1000;   // último valor enviado a la API
float ultimaHumEnviada = -1000;

String alertaActual = "normal";   // normal, temperatura_alta o temperatura_baja
String estadoActual = "online";

// Comandos
String apiUrl = API_URL;
long ultimoContador = 0;
String modoActuador = "auto";
bool pedirLecturaAhora = false;
unsigned long identificarHasta = 0;

WiFiClient espClient;
PubSubClient client(espClient);

// Conexión WiFi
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
void enviarMedicion(const char* variable, float valor, const char* unidad, const char* motivo) {
  String cuerpo = armarMedicion("DHT11", variable, valor, unidad, motivo);
  Serial.print("[HTTP TX] ");
  Serial.println(cuerpo);
  enviarHttp("/api/mediciones", cuerpo);
  ultimoEnvioHttp = millis();   // aunque falle el POST
}

void enviarTemperatura(const char* motivo) {
  enviarMedicion("temperatura", temperatura, "C", motivo);
  ultimaTempEnviada = temperatura;
}

void enviarHumedad(const char* motivo) {
  enviarMedicion("humedad", humedad, "%", motivo);
  ultimaHumEnviada = humedad;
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
    Serial.print("[COMANDO] ventilador en modo ");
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
    float nuevoMax = valor.toFloat();
    if (nuevoMax > TEMP_MIN && nuevoMax <= 60) {
      TEMP_MAX = nuevoMax;
      String resultado = "ok limite=" + String(TEMP_MAX);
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

// Recepción de mensajes MQTT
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

bool ventiladorPrendido = false;
bool ledRojoPrendido = false;

// on/off fuerzan el ventilador; en auto lo decide la temperatura
void aplicarVentilador(bool encendidoAutomatico) {
  bool encender = encendidoAutomatico;
  if (modoActuador == "on") encender = true;
  if (modoActuador == "off") encender = false;
  ventiladorPrendido = encender;
  digitalWrite(PIN_VENTILADOR, encender ? LOW : HIGH);   // EL RELEVADOR ES ACTIVO EN LOW
}

// LED rojo: temperatura baja; identificar lo hace parpadear a 4 Hz (el ventilador no se toca)
void aplicarLedRojo(bool encendidoAutomatico) {
  bool encender = encendidoAutomatico;
  if (millis() < identificarHasta) encender = (millis() / 125) % 2;
  ledRojoPrendido = encender;
  digitalWrite(PIN_LED_ROJO, encender ? HIGH : LOW);
}

// Cómo quedaron los actuadores (el comando actuador puede forzar el ventilador)
void imprimirActuadores() {
  Serial.println(ventiladorPrendido ? "Ventilador: ON" : "Ventilador: OFF");
  Serial.println(ledRojoPrendido ? "LED rojo: ON" : "LED rojo: OFF");
}

// LEE TEMPERATURA Y HUMEDAD DEL DHT11
// Si la lectura falla se quedan los últimos valores buenos
bool leerSensor() {
  float t = dht.readTemperature();
  float h = dht.readHumidity();

  if (isnan(t) || isnan(h)) {
    Serial.println("Error al leer DHT11");
    return false;
  }

  temperatura = t;
  humedad = h;

  Serial.print("Temperatura: ");
  Serial.print(temperatura);
  Serial.println(" C");

  Serial.print("Humedad: ");
  Serial.print(humedad);
  Serial.println(" %");

  return true;
}

// CONTROLA EL VENTILADOR Y EL LED SEGÚN LA TEMPERATURA
// Regresa la alerta: normal, temperatura_alta o temperatura_baja
String controlarTemperatura() {

  // ARRIBA DEL MÁXIMO: VENTILADOR PRENDIDO
  if (temperatura > TEMP_MAX) {
    aplicarVentilador(true);
    aplicarLedRojo(false);
    Serial.println("ALERTA: TEMPERATURA ALTA");
    imprimirActuadores();
    return "temperatura_alta";
  }

  // ABAJO DEL MÍNIMO: LED ROJO PRENDIDO
  if (temperatura < TEMP_MIN) {
    aplicarVentilador(false);
    aplicarLedRojo(true);
    Serial.println("ALERTA: TEMPERATURA BAJA");
    imprimirActuadores();
    return "temperatura_baja";
  }

  // DENTRO DEL RANGO: TODO APAGADO
  aplicarVentilador(false);
  aplicarLedRojo(false);
  Serial.println("Temperatura normal");
  imprimirActuadores();
  return "normal";
}

// Al cambiar de alerta: estado retenido por MQTT y eventos de fin e inicio a la API
void avisarCambioDeAlerta(const String& nuevaAlerta) {
  publicarEstado(nuevaAlerta == "normal" ? String("normal") : "alerta:" + nuevaAlerta);
  // cierra la alerta anterior y abre la nueva
  if (alertaActual != "normal") {
    Serial.println("Fin de la alerta: " + alertaActual);
    enviarEvento(alertaActual, "fin", temperatura, "volvio al rango " + String(TEMP_MIN, 1) + " a " + String(TEMP_MAX, 1) + " C");
  }
  if (nuevaAlerta == "temperatura_alta") {
    enviarEvento(nuevaAlerta, "inicio", temperatura, "limite " + String(TEMP_MAX, 1) + " C");
  } else if (nuevaAlerta == "temperatura_baja") {
    enviarEvento(nuevaAlerta, "inicio", temperatura, "limite " + String(TEMP_MIN, 1) + " C");
  }
}

void setup() {
  Serial.begin(115200);
  dht.begin();

  pinMode(PIN_VENTILADOR, OUTPUT);
  digitalWrite(PIN_VENTILADOR, HIGH);
  pinMode(PIN_LED_ROJO, OUTPUT);
  digitalWrite(PIN_LED_ROJO, LOW);

  EEPROM.begin(16);
  cargarContador();
  setup_wifi();

  client.setServer(mqtt_server, mqtt_port);
  client.setSocketTimeout(3);   // segundos máximos esperando respuesta del broker
  client.setCallback(callback);
  client.setBufferSize(512);  // el mensaje firmado no cabe en los 256 bytes de fábrica

  Serial.println("Nodo N1 listo");
}

void loop() {
  revisarWiFi();
  mantenerMQTT();
  vaciarCola();
  unsigned long ahora = millis();

  // LEE EL SENSOR CADA 2 SEGUNDOS
  if (ahora - ultimaLectura >= INTERVALO_LECTURA_MS) {
    ultimaLectura = ahora;
    lecturaValida = leerSensor();

    if (lecturaValida) {
      String nuevaAlerta = controlarTemperatura();

      // SI CAMBIA ENTRE NORMAL, ALTA O BAJA,
      // GUARDA INMEDIATAMENTE LA MEDICIÓN
      if (nuevaAlerta != alertaActual) {
        avisarCambioDeAlerta(nuevaAlerta);
        alertaActual = nuevaAlerta;
        enviarTemperatura("alerta");
        enviarHumedad("alerta");
      } else {
        // sin cambio de alerta: solo si el valor se movió lo suficiente
        if (fabs(temperatura - ultimaTempEnviada) >= CAMBIO_MINIMO_TEMP) enviarTemperatura("cambio");
        if (fabs(humedad - ultimaHumEnviada) >= CAMBIO_MINIMO_HUM) enviarHumedad("cambio");
      }
    }
  }

  // identificar: el LED se refresca en cada vuelta y vuelve a lo normal al terminar
  if (identificarHasta > 0) {
    if (millis() >= identificarHasta) identificarHasta = 0;
    aplicarLedRojo(alertaActual == "temperatura_baja");
  }

  if (!lecturaValida) return;

  // MANDA TEMPERATURA Y HUMEDAD POR MQTT CADA 5 SEGUNDOS (en vivo, no se guarda)
  if (ahora - ultimoVivo >= INTERVALO_VIVO_MS) {
    ultimoVivo = ahora;
    publicarVivo("DHT11", "temperatura", temperatura, "C");
    publicarVivo("DHT11", "humedad", humedad, "%");
  }

  // SI LLEVA 30 S SIN MANDAR NADA, GUARDA TEMPERATURA Y HUMEDAD EN LA API (latido)
  if (millis() - ultimoEnvioHttp >= LATIDO_MS) {
    enviarTemperatura("latido");
    enviarHumedad("latido");
  }

  // leer_ahora se atiende fuera del callback de MQTT
  if (pedirLecturaAhora) {
    pedirLecturaAhora = false;
    enviarTemperatura("comando");
    enviarHumedad("comando");
  }
}

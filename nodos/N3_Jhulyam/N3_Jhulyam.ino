// Nodo 3 - Golpes e inclinación
// Acelerómetro ADXL345 por I2C; buzzer activo en D5 como actuador.

#include <ESP8266WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <ESP8266HTTPClient.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <Crypto.h>
#include <EEPROM.h>              // guarda el contador de comandos
#include <Wire.h>                // bus I2C del acelerómetro
#include "secretos.h"            // WIFI_SSID, WIFI_PASSWORD, API_URL y LLAVE_NODO

const char* mqtt_server = "broker.hivemq.com";
const int mqtt_port = 1883;

// configuración por nodo
const char* NODO_ID = "N3";
const char* TOPIC_TELEMETRIA = "insutrack/equipo/N3/telemetria";
const char* TOPIC_ESTADO     = "insutrack/equipo/N3/estado";
const char* TOPIC_COMANDO    = "insutrack/equipo/N3/comando";
const char* TOPIC_RESPUESTA  = "insutrack/equipo/N3/respuesta";

const bool MODO_DEMO = true;     // true: latido cada 30 s
const bool MODO_PRUEBA = false;  // true: no manda a la API e imprime la lectura cada 500 ms

const unsigned long INTERVALO_LECTURA_MS = 10;      // 100 Hz, igual que el sensor, para no perder golpes cortos
const unsigned long INTERVALO_CAMBIO_MS = 1000;     // revisión de cambios para la API
const unsigned long INTERVALO_VIVO_MS = 5000;
const unsigned long LATIDO_MS = MODO_DEMO ? 30000 : 300000;  // máximo sin mandar nada a la API
const unsigned long INTERVALO_RECONEXION_MS = 10000;
const unsigned long DURACION_GOLPE_MS = 3000;       // el golpe se cierra 3 s después del último

// Pines y límites
const int PIN_SDA = D2;      // SDA del ADXL345 (CS a 3V3, SDO a GND)
const int PIN_SCL = D1;      // SCL del ADXL345
const int PIN_BUZZER = D5;   // buzzer (+); (-) a GND
const bool BUZZER_ACTIVO = true;         // activo: suena con HIGH; pasivo: necesita tone()
const float LIMITE_GOLPE_G = 2.0;        // en reposo se mide 1 g
float LIMITE_INCLINACION = 45.0;         // grados contra la vertical (comando limite)
float INCLINACION_APAGADO = 40.0;        // la alerta de inclinación se apaga abajo de este valor
const float CAMBIO_MINIMO_ACEL = 0.15;   // g
const float CAMBIO_MINIMO_INCL = 10.0;   // grados

unsigned long ultimaLectura = 0;
unsigned long ultimaRevisionCambio = 0;
unsigned long ultimoVivo = 0;
unsigned long ultimoEnvioHttp = 0;
unsigned long ultimoIntentoMQTT = 0;
unsigned long ultimoErrorSensor = 0;
unsigned long seqActual = 1;

float aceleracion = 1.0;      // magnitud en g
float inclinacion = 0.0;      // grados
bool lecturaValida = false;
int adxlDireccion = 0x53;     // 0x53 con SDO a GND, 0x1D con SDO a 3V3
float ultimaAcelEnviada = -1000;
float ultimaInclEnviada = -1000;

bool golpeActivo = false;
unsigned long ultimoGolpe = 0;
float picoGolpe = 0;
bool inclinacionActiva = false;
bool buzzerSonando = false;
int frecuenciaActual = 0;
unsigned long ultimaImpresionPrueba = 0;
String estadoActual = "online";

// Comandos
String apiUrl = API_URL;
long ultimoContador = 0;
String modoActuador = "auto";
bool pedirLecturaAhora = false;
unsigned long identificarHasta = 0;

// Alarma que manda la API cuando otro nodo avisa: "tapa" (abierta), "temp" (temperatura fuera de rango) u "off"
const unsigned long DURACION_ALARMA_MS = 20000;   // si no llega "off", se calla sola a los 20 s
String alarmaRemota = "off";
unsigned long alarmaHasta = 0;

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

// acelerómetro
void escribirRegistro(byte registro, byte valor) {
  Wire.beginTransmission(adxlDireccion);
  Wire.write(registro);
  Wire.write(valor);
  Wire.endTransmission();
}

// Regresa -1 si el dispositivo no contesta
int leerRegistro(int direccion, byte registro) {
  Wire.beginTransmission(direccion);
  Wire.write(registro);
  if (Wire.endTransmission(false) != 0) return -1;
  Wire.requestFrom((uint8_t)direccion, (uint8_t)1);
  if (Wire.available() < 1) return -1;
  return Wire.read();
}

// Busca el ADXL345 en 0x53 o 0x1D y lo pone a medir
bool iniciarAcelerometro() {
  // DEVID (0x00) del ADXL345 vale 0xE5
  if (leerRegistro(0x53, 0x00) == 0xE5) {
    adxlDireccion = 0x53;
  } else if (leerRegistro(0x1D, 0x00) == 0xE5) {
    adxlDireccion = 0x1D;
  } else {
    Serial.println("ERROR: no encuentro el ADXL345. Revisa SDA (D2), SCL (D1), VCC a 3V3, GND y CS a 3V3");
    return false;
  }
  escribirRegistro(0x2C, 0x0A);   // BW_RATE: 100 Hz
  escribirRegistro(0x31, 0x0B);   // DATA_FORMAT: resolución completa, +-16 g (256 cuentas por g)
  escribirRegistro(0x2D, 0x08);   // POWER_CTL: modo medición
  Serial.print("ADXL345 encontrado en 0x");
  Serial.print(adxlDireccion, HEX);
  Serial.println(" (+-16 g)");
  return true;
}

// Lee los 3 ejes en g
bool leerAcelerometro(float &ax, float &ay, float &az) {
  Wire.beginTransmission(adxlDireccion);
  Wire.write(0x32);                         // DATAX0
  if (Wire.endTransmission(false) != 0) return false;
  Wire.requestFrom((uint8_t)adxlDireccion, (uint8_t)6);
  if (Wire.available() < 6) return false;

  // cada eje: byte bajo y luego byte alto
  int xBajo = Wire.read(); int xAlto = Wire.read();
  int yBajo = Wire.read(); int yAlto = Wire.read();
  int zBajo = Wire.read(); int zAlto = Wire.read();
  int16_t x = (xAlto << 8) | xBajo;
  int16_t y = (yAlto << 8) | yBajo;
  int16_t z = (zAlto << 8) | zBajo;

  // 0, 0, 0: el sensor quedó en espera y hay que reconfigurarlo
  if (x == 0 && y == 0 && z == 0) return false;

  ax = x / 256.0;
  ay = y / 256.0;
  az = z / 256.0;
  return true;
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
String armarMedicion(const char* variable, float valor, const char* unidad, const char* motivo) {
  JsonDocument doc;
  doc["nodo"] = NODO_ID;
  doc["sensor"] = "ADXL345";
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
  if (MODO_PRUEBA) {
    Serial.print("[PRUEBA] no se manda a la API: ");
    Serial.println(ruta);
    return false;
  }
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
  String cuerpo = armarMedicion(variable, valor, unidad, motivo);
  Serial.print("[HTTP TX] ");
  Serial.println(cuerpo);
  enviarHttp("/api/mediciones", cuerpo);
  ultimoEnvioHttp = millis();   // aunque falle el POST
}

void enviarAceleracion(float valor, const char* motivo) {
  enviarMedicion("aceleracion", valor, "g", motivo);
  ultimaAcelEnviada = valor;
}

void enviarInclinacion(const char* motivo) {
  enviarMedicion("inclinacion", inclinacion, "grados", motivo);
  ultimaInclEnviada = inclinacion;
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
    Serial.print("[COMANDO] buzzer en modo ");
    Serial.println(modoActuador);
    responderComando(contadorTexto, "ok");
  } else if (accion == "api_url") {
    apiUrl = valor;
    Serial.print("[COMANDO] nueva URL de la API: ");
    Serial.println(apiUrl);
    responderComando(contadorTexto, "ok");
  } else if (accion == "alarma") {
    if (valor == "tapa" || valor == "temp") {
      alarmaRemota = valor;
      alarmaHasta = millis() + DURACION_ALARMA_MS;
      Serial.print("[COMANDO] alarma: ");
      Serial.println(valor);
      responderComando(contadorTexto, "ok");
    } else if (valor == "off") {
      alarmaRemota = "off";
      Serial.println("[COMANDO] alarma apagada");
      responderComando(contadorTexto, "ok");
    } else {
      responderComando(contadorTexto, "valor_invalido");
    }
  } else if (accion == "identificar") {
    identificarHasta = millis() + 3000;
    responderComando(contadorTexto, "ok");
  } else if (accion == "limite") {
    float grados = valor.toFloat();
    if (grados >= 10 && grados <= 90) {
      LIMITE_INCLINACION = grados;
      INCLINACION_APAGADO = grados - 5;
      String resultado = "ok limite=" + String(LIMITE_INCLINACION);
      responderComando(contadorTexto, resultado.c_str());
    } else {
      responderComando(contadorTexto, "valor_invalido");
    }
  } else if (accion == "diagnostico") {
    String resultado = "ok rssi=" + String(WiFi.RSSI()) + " heap=" + String(ESP.getFreeHeap())
                       + " uptime=" + String(millis() / 1000) + " ip=" + WiFi.localIP().toString()
                       + " cola=" + String(colaPendientes) + " descartadas=" + String(descartadas)
                       + " contador=" + String(ultimoContador) + " alarma=" + alarmaRemota;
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

// Sonidos, de mayor a menor prioridad (en modo auto):
//   golpe: continuo
//   temperatura fuera de rango (alarma "temp"): pitido largo, 800 ms sí / 200 ms no
//   tapa abierta (alarma "tapa"): dos pitidos cortos y pausa, 150 ms sí / 150 ms no / 150 ms sí / 1000 ms no
//   inclinación: 500 ms sí / 500 ms no
// on: continuo; off: callado. identificar gana a todo: 150 ms sí / 150 ms no.
void aplicarBuzzer(unsigned long ahora) {
  int frecuencia = 0;     // tono, solo para un buzzer pasivo
  bool sonar = false;

  // la alarma de otro nodo se vence sola si no llega "off"
  if (alarmaRemota != "off" && (long)(ahora - alarmaHasta) >= 0) {
    alarmaRemota = "off";
  }

  if (modoActuador == "on") {
    frecuencia = 2000;
    sonar = true;
  } else if (modoActuador == "auto") {
    if (golpeActivo) {
      frecuencia = 2500;
      sonar = true;
    } else if (alarmaRemota == "temp") {
      frecuencia = 3000;
      sonar = (ahora % 1000) < 800;
    } else if (alarmaRemota == "tapa") {
      unsigned long t = ahora % 1450;
      frecuencia = 1500;
      sonar = (t < 150) || (t >= 300 && t < 450);
    } else if (inclinacionActiva) {
      frecuencia = 1000;
      sonar = ((ahora / 500) % 2 == 0);
    }
  }
  if (ahora < identificarHasta) {
    frecuencia = 2000;
    sonar = ((ahora / 150) % 2 == 0);
  }

  if (sonar && (!buzzerSonando || frecuencia != frecuenciaActual)) {
    prenderBuzzer(frecuencia);
    frecuenciaActual = frecuencia;
  }
  if (!sonar && buzzerSonando) apagarBuzzer();
  buzzerSonando = sonar;
}

void prenderBuzzer(int frecuencia) {
  if (BUZZER_ACTIVO) digitalWrite(PIN_BUZZER, HIGH);
  else tone(PIN_BUZZER, frecuencia);
}

void apagarBuzzer() {
  if (BUZZER_ACTIVO) digitalWrite(PIN_BUZZER, LOW);
  else noTone(PIN_BUZZER);
}

// prioridad: golpe, luego inclinación
String calcularEstado() {
  if (golpeActivo) return "alerta:golpe";
  if (inclinacionActiva) return "alerta:inclinacion";
  return "normal";
}

void actualizarEstado() {
  String nuevoEstado = calcularEstado();
  if (nuevoEstado != estadoActual) {
    publicarEstado(nuevoEstado);
  }
}

// Lectura del acelerómetro, alertas y buzzer
void procesarNodo(unsigned long ahora) {
  float ax, ay, az;
  if (!leerAcelerometro(ax, ay, az)) {
    lecturaValida = false;
    if (buzzerSonando) {
      apagarBuzzer();
      buzzerSonando = false;
    }
    // reintenta encontrar el sensor cada 2 s
    if (ahora - ultimoErrorSensor >= 2000) {
      ultimoErrorSensor = ahora;
      iniciarAcelerometro();
    }
    return;
  }
  lecturaValida = true;

  aceleracion = sqrt(ax * ax + ay * ay + az * az);
  // ángulo contra el eje Z: 0 grados = hielera derecha
  if (aceleracion > 0.1) {
    float coseno = az / aceleracion;
    if (coseno > 1.0) coseno = 1.0;
    if (coseno < -1.0) coseno = -1.0;
    inclinacion = acos(coseno) * 180.0 / PI;
  }

  // Golpe
  if (aceleracion > LIMITE_GOLPE_G) {
    ultimoGolpe = ahora;
    if (!golpeActivo) {
      golpeActivo = true;
      picoGolpe = aceleracion;
      aplicarBuzzer(ahora);
      actualizarEstado();
      Serial.print("¡ALERTA! Golpe de ");
      Serial.print(aceleracion, 2);
      Serial.println(" g");
      enviarEvento("golpe", "inicio", aceleracion, "mas de " + String(LIMITE_GOLPE_G, 1) + " g");
      enviarAceleracion(aceleracion, "alerta");
    } else if (aceleracion > picoGolpe) {
      picoGolpe = aceleracion;
    }
  } else if (golpeActivo && (ahora - ultimoGolpe >= DURACION_GOLPE_MS)) {
    golpeActivo = false;
    aplicarBuzzer(ahora);
    actualizarEstado();
    Serial.print("Fin del golpe. Pico (g): ");
    Serial.println(picoGolpe, 2);
    enviarEvento("golpe", "fin", picoGolpe, "pico de " + String(picoGolpe, 2) + " g");
    enviarAceleracion(aceleracion, "alerta");
  }

  // Inclinación con histéresis
  bool inclinadaAhora;
  if (inclinacionActiva) inclinadaAhora = (inclinacion >= INCLINACION_APAGADO);
  else inclinadaAhora = (inclinacion > LIMITE_INCLINACION);

  if (inclinadaAhora && !inclinacionActiva) {
    inclinacionActiva = true;
    aplicarBuzzer(ahora);
    actualizarEstado();
    Serial.print("¡ALERTA! Hielera inclinada (grados): ");
    Serial.println(inclinacion, 1);
    enviarEvento("inclinacion", "inicio", inclinacion, "mas de " + String(LIMITE_INCLINACION, 0) + " grados");
    enviarInclinacion("alerta");
  } else if (!inclinadaAhora && inclinacionActiva) {
    inclinacionActiva = false;
    aplicarBuzzer(ahora);
    actualizarEstado();
    Serial.print("Hielera derecha otra vez (grados): ");
    Serial.println(inclinacion, 1);
    enviarEvento("inclinacion", "fin", inclinacion, "bajo de " + String(INCLINACION_APAGADO, 0) + " grados");
    enviarInclinacion("alerta");
  }

  aplicarBuzzer(ahora);
  actualizarEstado();
}

// envía aceleración o inclinación si variaron más del mínimo
void revisarCambios() {
  if (fabs(aceleracion - ultimaAcelEnviada) >= CAMBIO_MINIMO_ACEL) {
    enviarAceleracion(aceleracion, "cambio");
  }
  if (fabs(inclinacion - ultimaInclEnviada) >= CAMBIO_MINIMO_INCL) {
    enviarInclinacion("cambio");
  }
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  // prueba del buzzer al arrancar
  delay(500);
  Serial.println();
  Serial.println("Prueba del buzzer: medio segundo");
  prenderBuzzer(2000);
  delay(500);
  apagarBuzzer();
  Wire.begin(PIN_SDA, PIN_SCL);
  iniciarAcelerometro();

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
    aplicarBuzzer(millis());
  }

  if (!lecturaValida) return;

  // modo prueba: lectura cada 500 ms
  if (MODO_PRUEBA && ahora - ultimaImpresionPrueba >= 500) {
    ultimaImpresionPrueba = ahora;
    Serial.print("[PRUEBA] aceleracion = ");
    Serial.print(aceleracion, 2);
    Serial.print(" g   inclinacion = ");
    Serial.print(inclinacion, 1);
    Serial.print(" grados   estado = ");
    Serial.println(calcularEstado());
  }

  if (ahora - ultimaRevisionCambio >= INTERVALO_CAMBIO_MS) {
    ultimaRevisionCambio = ahora;
    revisarCambios();
  }

  // telemetría en vivo (no se guarda)
  if (ahora - ultimoVivo >= INTERVALO_VIVO_MS) {
    ultimoVivo = ahora;
    Serial.print("Reporte en vivo (");
    Serial.print(estadoActual);
    Serial.println(")");
    publicarVivo("aceleracion", aceleracion, "g");
    publicarVivo("inclinacion", inclinacion, "grados");
  }

  // latido a la API
  if (millis() - ultimoEnvioHttp >= LATIDO_MS) {
    enviarAceleracion(aceleracion, "latido");
    enviarInclinacion("latido");
  }

  // leer_ahora se atiende fuera del callback de MQTT
  if (pedirLecturaAhora) {
    pedirLecturaAhora = false;
    enviarAceleracion(aceleracion, "comando");
    enviarInclinacion("comando");
  }
}

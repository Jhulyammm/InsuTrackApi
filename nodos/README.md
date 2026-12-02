# Sketches de los nodos

Un sketch por nodo (NodeMCU ESP8266). Todos siguen el mismo contrato con la API y comparten la parte de conexión de `BASE_conexion_API`.

| Carpeta | Nodo | Responsable |
|---|---|---|
| `N1_Caro/` | Temperatura y humedad | Caro |
| `N2_Andres/` | Tapa y movimiento | Andrés |
| `N3_Jhulyam/` | Golpes e inclinación | Jhulyam |
| `N4_Dani/` | Luz | Dani |
| `N5_Jime/` | Peso | Jimena |
| `BASE_conexion_API/` | Plantilla para integrar la conexión en otro código | |

## Qué hace cada nodo

1. Lee su sensor y mueve su actuador solo, sin esperar a la red.
2. Cada 5 s publica su lectura **en vivo por MQTT** (HiveMQ). Eso se ve en el tablero y no se guarda.
3. Manda por **HTTPS a la API** solo lo representativo, que se guarda en MySQL: al entrar o salir de alerta, cuando el valor cambia lo suficiente, cada 30 s si no ha mandado nada (latido de la demo; 5 min en operación normal) o cuando la API pide `leer_ahora`.
4. Al entrar y salir de alerta manda un evento (`POST /api/eventos`) y publica su estado por MQTT.
5. Todo mensaje lleva firma HMAC-SHA256 con la llave del nodo.
6. Recibe comandos firmados: `leer_ahora`, `actuador` (`on`, `off`, `auto`), `identificar`, `limite`, `diagnostico` y `api_url`.
7. **Sin internet:** guarda hasta 24 envíos pendientes en RAM, en orden, y al volver la red los reenvía uno cada 300 ms (cada 5 s si el anterior falló); si se llena, descarta el más viejo. La API no duplica una lectura que llega dos veces (mismo `seq` y `uptime_ms`).
8. Ahorro de energía: el Wi-Fi duerme entre avisos del router (`WIFI_MODEM_SLEEP`). No hay deep sleep porque el nodo tiene que escuchar comandos.
9. Arranca aunque no haya Wi-Fi: lee y actúa desde el primer momento y se conecta por su lado. Los intentos de conexión esperan como máximo 3 s, para no congelar el actuador.
10. Guarda en la EEPROM el último contador de comandos, así que después de un reinicio tampoco acepta un comando viejo copiado.

## Pines

| Nodo | Sensor | Actuador |
|---|---|---|
| N1 | DHT11: DATA en D2 | Relevador del ventilador en D7 (activo en LOW); LED rojo en D1 |
| N2 | Botón de tapa en D5 (a GND: presionado = cerrada); PIR en D6 (5 V por VIN) | LED RGB: R D1, G D2, B D7 |
| N3 | ADXL345: SDA D2, SCL D1, VCC 3V3, GND, CS a 3V3, SDO a GND | Buzzer en D5 |
| N4 | Fotorresistencia en A0 (divisor) | LED en D5 |
| N5 | HX711: DT D5, SCK D4 | LED RGB: R D1, G D7, B D2 |

El N5 usa los pines y la calibración de la placa de Jimena: factor 410, peso correcto de 70 a 150 g (esperado 110 g ± 40) y lectura estable si varía menos de 15 g. Si cambia la celda, se vuelve a calibrar `FACTOR_CALIBRACION`.

## Límites de alerta

| Nodo | Alerta | Al arrancar | Se cambia con `limite` |
|---|---|---|---|
| N1 | Temperatura fuera de rango | 2–25 °C en la demo (`MODO_DEMO`); 2–8 °C real | Temperatura máxima, hasta 60 °C |
| N2 | Tapa abierta | 30 s | De 3 a 600 s |
| N3 | Golpe / inclinación | 2 g / 45° | Inclinación, de 10 a 90° |
| N4 | Luz adentro | 35 ADC | De 15 a 1000 |
| N5 | Peso fuera de 70–150 g | 110 g ± 40 g | Tolerancia, de 1 a 1000 g |

## Cómo usarlo

1. En tu carpeta copia `secretos.ejemplo.h` como `secretos.h` y llena `WIFI_SSID`, `WIFI_PASSWORD` (red de 2.4 GHz con internet), `API_URL` (la del túnel, con `https://`) y `LLAVE_NODO` (te la pasa Jhulyam por privado). `secretos.h` no se sube al repo ni va en el reporte.
2. Placa **NodeMCU 1.0 (ESP-12E Module)**, core esp8266 3.1.2. Librerías: ArduinoJson 7, PubSubClient 2.8, DHT sensor library (N1) y HX711 Arduino Library de Bogdan Necula (N5).
3. Sube el sketch y abre el monitor serie a 115200.

## Qué se ve en el monitor serie

```
WiFi conectado!
Conectando a MQTT... conectado
[MQTT TX] {"nodo":"N4",...,"motivo":"vivo"}      lectura en vivo (no se guarda)
[HTTP TX] {"nodo":"N4",...,"motivo":"cambio"}    lectura representativa
[HTTP OK] id=123 /api/mediciones                 guardada en la base
[COMANDO] respuesta: 5|ok                        comando firmado recibido
[COLA] guardado (2 pendientes)                   sin red: se guarda para reenviar
WiFi desconectado                                se perdió la red; el nodo sigue actuando
```

`[HTTP ERROR] codigo=-1`: el nodo no llega a la API (revisa `API_URL` y que la API esté prendida). `codigo=401`: la llave no es la de tu nodo.

`probar_firma.py` calcula las mismas firmas que los nodos, para comprobar que la API firma igual.

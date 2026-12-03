# InsuTrack: cadena de frío de insulina

Reto de TC1004B (Implementación de internet de las cosas), grupo 503, equipo 5. Cinco nodos NodeMCU ESP8266 monitorean una hielera con insulina y mandan sus datos a una API en .NET que los guarda en MySQL y los muestra en un tablero.

## Qué hay en el repositorio

| Carpeta | Contenido |
|---|---|
| `src/` | API en .NET 10 en cuatro capas (Entities, Data, Business, Api). El tablero está en `src/InsuTrack.Api/wwwroot`. |
| `database/` | Scripts SQL: `01_tablas.sql`, `02_procedimientos.sql`, `03_datos.sql`, `04_consultas_evidencia.sql`, `05_historico.sql`. |
| `nodos/` | Sketches de los cinco nodos (N1 a N5) y `BASE_conexion_API`. Ver `nodos/README.md`. |
| `fritzing/` | Diagramas de Fritzing (`.fzz` y PNG). |

## Cómo funciona

- Cada nodo publica su lectura en vivo por MQTT (HiveMQ, `insutrack/equipo/Nx/...`) cada 5 s; eso no se guarda.
- Lo representativo (alerta, cambio grande, latido o comando) se manda por HTTPS a `POST /api/mediciones` y `POST /api/eventos`, firmado con HMAC-SHA256 y una llave por nodo.
- La API manda comandos firmados por MQTT y coordina nodos: cuando uno entra en alerta, pide lectura a los que pueden confirmarlo.
- El tablero consulta `GET /api/tablero` cada 3 s.

## Cómo ejecutarlo

1. Base de datos: correr en MySQL los scripts de `database/` en orden (01 a 05).
2. API: copiar `src/InsuTrack.Api/secretos.ejemplo.json` como `secretos.json` y llenar la cadena de conexión, las llaves de los nodos y la clave del tablero. Después correr `iniciar_api.bat` (puerto 5000).
3. Túnel: `tunel.bat` abre un túnel de Cloudflare y muestra la URL `https://...trycloudflare.com` que usan los nodos y el tablero.
4. Nodos: en la carpeta de cada nodo, copiar `secretos.ejemplo.h` como `secretos.h` y llenar el Wi-Fi, la URL de la API y la llave del nodo. Placa NodeMCU 1.0 (ESP-12E), core esp8266 3.1.2; librerías ArduinoJson 7, PubSubClient 2.8, DHT sensor library (N1) y HX711 (N5).

Los archivos `secretos.json` y `secretos.h` no se suben: llevan las llaves, la contraseña del Wi-Fi y la de la base.

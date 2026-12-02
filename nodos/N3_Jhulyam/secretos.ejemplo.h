// Plantilla: copiar como secretos.h en la misma carpeta y llenar los valores.
// secretos.h no se comparte: lleva la contraseña del Wi-Fi y la llave del nodo.

#define WIFI_SSID     "TU_RED_2.4GHZ"           // red de 2.4 GHz (el ESP8266 no ve 5 GHz)
#define WIFI_PASSWORD "TU_CONTRASENA"
#define API_URL       "http://10.14.255.112:5000"   // o la URL del túnel, con https
#define LLAVE_NODO    "PEGA_AQUI_LA_LLAVE_DE_N3"   // llave HMAC del nodo (la misma que tiene la API)

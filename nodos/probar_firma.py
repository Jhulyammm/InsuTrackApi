"""probar_firma.py - Calcula la firma HMAC-SHA256 igual que los nodos, para comprobar que la API firma igual.

Cómo firman los nodos (Crypto.h del core esp8266 3.1.2):
  firma = HMAC-SHA256(llave, texto) en hexadecimal (64 caracteres, el nodo la escribe en MAYÚSCULAS).
  La llave se usa TAL CUAL está escrita en secretos.h (sus caracteres ASCII), NO se convierte de hexadecimal.
  El texto es exactamente lo que se manda: el cuerpo JSON del HTTP, el JSON de la telemetría,
  el texto del estado o "contador|resultado". Para los comandos el nodo verifica "Nx|accion|valor|contador".

Uso:
  python probar_firma.py                         -> imprime los ejemplos con la llave de prueba
  python probar_firma.py --llave L --texto T     -> firma un texto con la llave que tú digas
Solo usa la biblioteca estándar de Python.
"""
import argparse
import hashlib
import hmac

LLAVE_DE_PRUEBA = "llave-de-prueba-0123456789abcdef"


def firmar(llave: str, texto: str) -> str:
    """Igual que firmar() en los sketches: HMAC-SHA256 en hexadecimal (mayúsculas, como el ESP8266)."""
    return hmac.new(llave.encode("utf-8"), texto.encode("utf-8"), hashlib.sha256).hexdigest().upper()


def ejemplos(llave: str) -> None:
    print(f"Llave de prueba: {llave!r}\n")

    medicion = '{"nodo":"N3","sensor":"ADXL345","variable":"aceleracion","valor":1.02,"unidad":"g","seq":12,"uptime_ms":123456,"motivo":"cambio"}'
    print("1) POST /api/mediciones  (encabezados X-Nodo: N3, X-Firma: <firma>)")
    print("   cuerpo:", medicion)
    print("   X-Firma:", firmar(llave, medicion), "\n")

    evento = '{"nodo":"N1","tipo":"temperatura_alta","estado":"inicio","valor":9.4,"detalle":"limite 8.0 C"}'
    print("2) POST /api/eventos  (encabezados X-Nodo: N1, X-Firma: <firma>)")
    print("   cuerpo:", evento)
    print("   X-Firma:", firmar(llave, evento), "\n")

    vivo = '{"nodo":"N4","sensor":"LDR","variable":"luz_adc","valor":11,"unidad":"ADC","seq":7,"uptime_ms":65000,"motivo":"vivo"}'
    print("3) MQTT insutrack/equipo/N4/telemetria  (json + salto de línea + firma)")
    print("   mensaje:", repr(vivo + "\n" + firmar(llave, vivo)), "\n")

    estado = "alerta:golpe"
    print("4) MQTT insutrack/equipo/N3/estado (retenido)")
    print("   mensaje:", repr(estado + "\n" + firmar(llave, estado)), "\n")

    firmado = "N3|leer_ahora|-|1"
    print("5) MQTT insutrack/equipo/N3/comando  (la API firma 'Nx|accion|valor|contador')")
    print("   texto firmado:", firmado)
    print("   mensaje:", "leer_ahora|-|1|" + firmar(llave, firmado))
    firmado_url = "N3|api_url|http://abc.trycloudflare.com|2"
    print("   ejemplo api_url:", "api_url|http://abc.trycloudflare.com|2|" + firmar(llave, firmado_url), "\n")

    respuesta = "1|ok"
    print("6) MQTT insutrack/equipo/N3/respuesta  (contador|resultado + salto de línea + firma)")
    print("   mensaje:", repr(respuesta + "\n" + firmar(llave, respuesta)), "\n")

    # Vector de prueba conocido (RFC 4231, caso 2) para confirmar que el cálculo es HMAC-SHA256 estándar
    rfc = firmar("Jefe", "what do ya want for nothing?")
    esperado = "5BDCC146BF60754E6A042426089575C75A003F089D2739839DEC58B964EC3843"
    print("Comprobación RFC 4231 caso 2:", "OK" if rfc == esperado else "FALLA", rfc)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description="Firma HMAC-SHA256 como los nodos de InsuTrack")
    p.add_argument("--llave", help="llave tal cual está en secretos.h")
    p.add_argument("--texto", help="texto exacto a firmar")
    a = p.parse_args()
    if a.llave and a.texto is not None:
        print(firmar(a.llave, a.texto))
    else:
        ejemplos(a.llave or LLAVE_DE_PRUEBA)

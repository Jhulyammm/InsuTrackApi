# revisar_servidor.ps1 - Se corre EN EL SERVIDOR (escritorio remoto). Revisa lo que la API necesita.
# Uso: clic derecho > Ejecutar con PowerShell   (o: powershell -ExecutionPolicy Bypass -File revisar_servidor.ps1)

function Revisar($nombre, $servidor, $puerto) {
    $ok = Test-NetConnection $servidor -Port $puerto -InformationLevel Quiet -WarningAction SilentlyContinue
    "{0,-45} {1}" -f $nombre, $(if ($ok) { "SI" } else { "NO" })
}

"Revisión del servidor para InsuTrack - $(Get-Date -Format 'yyyy-MM-dd HH:mm')"
""
Revisar "MySQL local (localhost:3306)"                     "localhost" 3306
Revisar "Salida a HiveMQ (broker.hivemq.com:1883)"         "broker.hivemq.com" 1883
Revisar "Salida a Cloudflare para el túnel (7844)"         "region1.v2.argotunnel.com" 7844
Revisar "Salida web (443) por si el túnel usa http2"       "www.cloudflare.com" 443
Revisar "La API ya está escuchando (localhost:5000)"       "localhost" 5000
""
$regla = Get-NetFirewallRule -DisplayName "InsuTrack API 5000" -ErrorAction SilentlyContinue
"Regla de firewall para el puerto 5000:          $(if ($regla) { 'SI' } else { 'NO (solo se ve desde el mismo servidor o por el túnel)' })"
""
"Si HiveMQ dice NO: la API arranca pero no recibe nada en vivo ni manda comandos -> usar el plan B (API en la laptop)."
"Si Cloudflare dice NO: los nodos solo alcanzan la API desde la red del Tec -> abrir el túnel desde la laptop (ver LEEME)."
Read-Host "Enter para cerrar"

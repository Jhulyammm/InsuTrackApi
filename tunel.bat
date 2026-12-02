@echo off
rem Abre un túnel de Cloudflare hacia la API (puerto 5000) para que los nodos la alcancen
rem desde cualquier red (hotspot, casa). Busca en lo que imprime una línea como:
rem     https://algo-algo-algo.trycloudflare.com
rem Esa URL se pega en el tablero ("URL pública de la API") y se manda a todos los nodos
rem tal cual, con https:// (el túnel no acepta http: contesta 301; los nodos usan WiFiClientSecure).
rem La URL cambia cada vez que se abre el túnel. Si se cierra esta ventana, el túnel se cae.
cd /d "%~dp0"
title Tunel Cloudflare -> InsuTrack API
cloudflared.exe tunnel --no-autoupdate --url http://localhost:5000
pause

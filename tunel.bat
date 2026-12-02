@echo off
rem Abre un tunel de Cloudflare hacia la API en el puerto 5000.
rem La URL https://...trycloudflare.com que imprime se manda a los nodos desde el tablero.
cd /d "%~dp0"
title Tunel Cloudflare - InsuTrack API
cloudflared.exe tunnel --url http://localhost:5000 --protocol http2 --no-autoupdate
pause

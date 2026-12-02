@echo off
rem Compila y arranca la API desde el codigo, en el puerto 5000 (todas las interfaces).
rem Para detenerla: Ctrl+C o cerrar la ventana.
cd /d "%~dp0src\InsuTrack.Api"
if not exist secretos.json (
  echo Falta secretos.json en src\InsuTrack.Api
  pause
  exit /b 1
)
title InsuTrack API - puerto 5000
dotnet run -c Release --no-launch-profile
pause

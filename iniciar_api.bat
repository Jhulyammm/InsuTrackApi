@echo off
rem Compila y arranca la API en el puerto 5000.
cd /d "%~dp0"
if not exist src\InsuTrack.Api\secretos.json (
  echo Falta secretos.json en src\InsuTrack.Api
  pause
  exit /b 1
)
title InsuTrack API - puerto 5000
dotnet build
dotnet run --project src\InsuTrack.Api
pause

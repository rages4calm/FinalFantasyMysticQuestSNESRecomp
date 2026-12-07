@echo off
rem Import an FFMQ MSU-1 music pack: drop the pack's .zip, its folder, or
rem its .pcm files onto this file (or double-click it and pick them).
rem "Import Music Pack.cmd /remove" puts the original music back.
rem Where to get packs: music\README.txt in this folder.
setlocal
set ARGS=%*
if /i "%~1"=="/remove" set ARGS=-Remove
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0import_music.ps1" %ARGS%
echo.
pause

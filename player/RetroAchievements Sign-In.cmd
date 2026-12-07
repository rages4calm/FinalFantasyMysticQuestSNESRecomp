@echo off
rem Sign in to RetroAchievements for this game (Casual mode): asks for your
rem retroachievements.org user name and password. The password is sent once,
rem over HTTPS, to retroachievements.org and is never saved; only your user
rem name and a sign-in token are kept, in retroachievements.token here.
rem "RetroAchievements Sign-In.cmd /signout" deletes that file.
rem More in docs\RETROACHIEVEMENTS.md (or the README).
setlocal
set ARGS=
if /i "%~1"=="/signout" set ARGS=-SignOut
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0retroachievements_signin.ps1" %ARGS%
echo.
pause

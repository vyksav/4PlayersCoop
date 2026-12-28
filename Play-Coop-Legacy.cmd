@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\launch-coop.ps1" -Legacy %*
set "coop_exit=%errorlevel%"
pause
exit /b %coop_exit%

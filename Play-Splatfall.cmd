@echo off
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Tools\Play-Splatfall.ps1" %*
exit /b %errorlevel%

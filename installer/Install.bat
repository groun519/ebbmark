@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0files\setup.ps1"
if errorlevel 1 echo Setup failed.
pause

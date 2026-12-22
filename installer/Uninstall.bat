@echo off
setlocal
if not "%~1"=="run" (
  copy /y "%~f0" "%TEMP%\Ebbmark_Uninstall.bat" >nul
  "%TEMP%\Ebbmark_Uninstall.bat" run
)
set "APP=%LOCALAPPDATA%\Ebbmark"
powershell -NoProfile -ExecutionPolicy Bypass -File "%APP%\uninstall.ps1" <nul
echo Ebbmark was removed, and this PC was disconnected from Google if it was connected.
echo Delete all local files too? (y/N)
set /p "ANS="
if /I "%ANS%"=="y" (
  cd /d "%TEMP%"
  rmdir /S /Q "%APP%"
  echo Removed %APP%
)
pause
exit /b

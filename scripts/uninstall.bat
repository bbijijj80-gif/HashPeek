@echo off
setlocal
cd /d "%~dp0"

set "DLL=%~dp0HashPeek.dll"
if not exist "%DLL%" set "DLL=%~dp0..\build\Release\HashPeek.dll"
if not exist "%DLL%" set "DLL=%~dp0..\build\HashPeek.dll"

if not exist "%DLL%" (
    echo [ERROR] HashPeek.dll not found.
    pause
    exit /b 1
)

echo Unregistering HashPeek Shell Extension...
regsvr32 /s /u "%DLL%"
regsvr32 /s /n /i:user /u "%DLL%"
echo [OK] HashPeek unregistered.
endlocal

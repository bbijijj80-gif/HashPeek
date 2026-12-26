@echo off
setlocal
cd /d "%~dp0"

set "DLL=%~dp0HashPeek.dll"
if not exist "%DLL%" set "DLL=%~dp0..\build\Release\HashPeek.dll"
if not exist "%DLL%" set "DLL=%~dp0..\build\HashPeek.dll"

if not exist "%DLL%" (
    echo [ERROR] HashPeek.dll not found next to install.bat or in ..\build\.
    pause
    exit /b 1
)

echo Registering HashPeek Shell Extension: %DLL%
regsvr32 /s "%DLL%"
if %errorlevel% neq 0 (
    echo Trying per-user registration...
    regsvr32 /s /n /i:user "%DLL%"
)

if %errorlevel% equ 0 (
    echo [OK] HashPeek installed! Right-click any file -^> Properties -^> "File Hashes" / "Хэши файлов".
) else (
    echo [ERROR] Registration failed with code %errorlevel%.
)
endlocal

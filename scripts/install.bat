@echo off
rem ==============================================================================
rem QuantaGlia Windows Installer Launcher
rem
rem Launches the root PowerShell installer (install.ps1) under Windows.
rem ==============================================================================

set "INSTALLER=%~dp0..\install.ps1"
if not exist "%INSTALLER%" set "INSTALLER=%~dp0install.ps1"

echo Launching QuantaGlia PowerShell Installer...
powershell -NoProfile -ExecutionPolicy Bypass -File "%INSTALLER%" %*
if %errorlevel% neq 0 (
    echo Error: Installer failed with code %errorlevel%
    pause
    exit /b %errorlevel%
)
pause

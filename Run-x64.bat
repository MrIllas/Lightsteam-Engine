@echo off
setlocal

set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Release"

if /I not "%CONFIG%"=="Release" if /I not "%CONFIG%"=="Debug" (
    echo Usage: Run-x64.bat [Release^|Debug]
    exit /b 2
)

set "ROOT=%~dp0"
set "EXE=%ROOT%Output\bin\%CONFIG%\x64\Lightsteam Engine.exe"

if not exist "%EXE%" (
    echo The %CONFIG% x64 build was not found. Build the solution with the x64 platform first.
    exit /b 1
)

cd /d "%ROOT%Output\dev" || exit /b 1
"%EXE%"
exit /b %errorlevel%

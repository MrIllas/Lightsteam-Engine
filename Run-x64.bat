@echo off
setlocal

set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Release"

if /I not "%CONFIG%"=="Release" if /I not "%CONFIG%"=="Debug" (
    echo Usage: Run-x64.bat [Release^|Debug]
    exit /b 2
)

set "BIN=%USERPROFILE%\Documents\_Lightsteam Engine\%CONFIG%\x64"
set "EXE=%BIN%\Lightsteam Engine.exe"

if not exist "%EXE%" (
    echo The %CONFIG% x64 build was not found. Build the solution with the x64 platform first.
    exit /b 1
)

cd /d "%BIN%" || exit /b 1
"%EXE%"
exit /b %errorlevel%

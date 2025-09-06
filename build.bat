@echo off
REM build.bat - Windows build script for WHIP Receiver

echo ============================================
echo         WHIP Receiver Build Script
echo ============================================

REM Check for required tools
where cmake >nul 2>nul
if %ERRORLEVEL% NEQ 0 (
    echo ERROR: CMake not found in PATH
    echo Please install CMake from https://cmake.org/download/
    pause
    exit /b 1
)

where git >nul 2>nul
if %ERRORLEVEL% NEQ 0 (
    echo ERROR: Git not found in PATH
    echo Please install Git from https://git-scm.com/
    pause
    exit /b 1
)

REM Set build configuration
set BUILD_TYPE=Release
set GENERATOR="Visual Studio 17 2022"
set PLATFORM=x64

REM Parse command line arguments
:parse_args
if "%1"=="--debug" (
    set BUILD_TYPE=Debug
    shift
    goto parse_args
)
if "%1"=="--mingw" (
    set GENERATOR="MinGW Makefiles"
    shift
    goto parse_args
)
if "%1"=="--vs2019" (
    set GENERATOR="Visual Studio 16 2019"
    shift
    goto parse_args
)
if "%1"=="--clean" (
    echo Cleaning build directory...
    if exist build rmdir /s /q build
    shift
    goto parse_args
)
if "%1"=="--help" (
    echo Usage: build.bat [OPTIONS]
    echo.
    echo Options:
    echo   --debug      Build in Debug mode (default: Release)
    echo   --mingw      Use MinGW instead of Visual Studio
    echo   --vs2019     Use Visual Studio 2019 instead of 2022
    echo   --clean      Clean build directory before building
    echo   --help       Show this help message
    echo.
    pause
    exit /b 0
)
if not "%1"=="" (
    shift
    goto parse_args
)

echo Build Configuration:
echo   Build Type: %BUILD_TYPE%
echo   Generator: %GENERATOR%
echo   Platform: %PLATFORM%
echo.

REM Create and enter build directory
if not exist build mkdir build
cd build

REM Configure project
echo Configuring project...
if "%GENERATOR%"=="MinGW Makefiles" (
    cmake .. -G %GENERATOR% -DCMAKE_BUILD_TYPE=%BUILD_TYPE%
) else (
    cmake .. -G %GENERATOR% -A %PLATFORM%
)

if %ERRORLEVEL% NEQ 0 (
    echo ERROR: CMake configuration failed
    cd ..
    pause
    exit /b 1
)

REM Build project
echo.
echo Building project...
cmake --build . --config %BUILD_TYPE% --parallel

if %ERRORLEVEL% NEQ 0 (
    echo ERROR: Build failed
    cd ..
    pause
    exit /b 1
)

REM Copy additional files
echo.
echo Copying additional files...
if not exist bin mkdir bin
if exist %BUILD_TYPE%\whip_receiver.exe (
    copy %BUILD_TYPE%\whip_receiver.exe bin\ >nul
)

cd ..

echo.
echo ============================================
echo          Build completed successfully!
echo ============================================
echo.
echo Executable location: build\bin\whip_receiver.exe
echo.
echo Usage examples:
echo   build\bin\whip_receiver.exe https://your-server.com/whip
echo   build\bin\whip_receiver.exe --output ./recordings https://live.example.com/whip
echo.

REM Ask if user wants to run the application
set /p "run_app=Run the application now? (y/N): "
if /i "%run_app%"=="y" (
    echo.
    echo Starting WHIP receiver...
    echo Press Ctrl+C to stop
    echo.
    build\bin\whip_receiver.exe
)

pause

@echo off
echo ===================================
echo HAL 9000 Piper TTS Server Setup
echo ===================================
echo.

cd /d "%~dp0"

:: Check for Python
python --version >nul 2>&1
if errorlevel 1 (
    echo ERROR: Python not found. Please install Python 3.x first.
    pause
    exit /b 1
)

:: Create virtual environment
echo [1/4] Creating virtual environment...
if not exist "venv" (
    python -m venv venv
)

:: Activate and install dependencies
echo [2/4] Installing Flask...
call venv\Scripts\activate.bat
pip install flask requests >nul 2>&1

:: Download Piper for Windows
echo [3/4] Downloading Piper...
if not exist "piper" (
    mkdir piper
)

if not exist "piper\piper.exe" (
    echo Downloading Piper Windows release...
    curl -L -o piper_windows.zip "https://github.com/rhasspy/piper/releases/download/2023.11.14-2/piper_windows_amd64.zip"
    powershell -command "Expand-Archive -Force piper_windows.zip piper"
    del piper_windows.zip
)

:: Download HAL 9000 model
echo [4/4] Downloading HAL 9000 voice model...
if not exist "piper\hal9000.onnx" (
    curl -L -o piper\hal9000.onnx "https://huggingface.co/campwill/HAL-9000-Piper-TTS/resolve/main/hal9000.onnx"
)
if not exist "piper\hal9000.onnx.json" (
    curl -L -o piper\hal9000.onnx.json "https://huggingface.co/campwill/HAL-9000-Piper-TTS/resolve/main/hal9000.onnx.json"
)

echo.
echo ===================================
echo Setup complete!
echo ===================================
echo.
echo Run 'start_server.bat' to start the HAL TTS server.
echo.
pause

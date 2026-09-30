#!/usr/bin/env python3
"""
HAL 9000 Piper TTS Server (Windows/Local)
Provides TTS for ESP32 HAL 9000 Mini
"""

from flask import Flask, request, Response, jsonify
import subprocess
import tempfile
import os
import socket
import logging

app = Flask(__name__)
logging.basicConfig(level=logging.INFO)

# Get the directory where this script is located
SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
PIPER_DIR = os.path.join(SCRIPT_DIR, "piper")

# Paths - auto-detect based on OS
if os.name == 'nt':  # Windows
    PIPER_PATH = os.path.join(PIPER_DIR, "piper", "piper.exe")
else:  # Linux/Mac
    PIPER_PATH = os.path.join(PIPER_DIR, "piper")

MODEL_PATH = os.path.join(PIPER_DIR, "hal.onnx")

def get_local_ip():
    """Get the local IP address for the ESP32 to connect to"""
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except:
        return "127.0.0.1"

@app.route('/health', methods=['GET'])
def health():
    """Health check endpoint"""
    return jsonify({"status": "ok", "model": "HAL-9000"})

@app.route('/synthesize', methods=['POST'])
def synthesize():
    """
    Synthesize speech from text
    Returns: WAV audio (16-bit PCM, 22050 Hz)
    """
    try:
        data = request.get_json()
        if not data or 'text' not in data:
            return jsonify({"error": "Missing 'text' field"}), 400

        text = data['text'].strip()
        if not text:
            return jsonify({"error": "Empty text"}), 400

        app.logger.info(f"Synthesizing: {text[:50]}...")

        # Create temp file for output
        fd, output_path = tempfile.mkstemp(suffix='.wav')
        os.close(fd)

        try:
            # Run Piper
            process = subprocess.run(
                [PIPER_PATH, '--model', MODEL_PATH, '--output_file', output_path],
                input=text.encode('utf-8'),
                capture_output=True,
                timeout=30
            )

            if process.returncode != 0:
                app.logger.error(f"Piper error: {process.stderr.decode()}")
                return jsonify({"error": "TTS synthesis failed"}), 500

            # Read the WAV file
            with open(output_path, 'rb') as f:
                wav_data = f.read()

            app.logger.info(f"Generated {len(wav_data)} bytes of audio")

            return Response(
                wav_data,
                mimetype='audio/wav',
                headers={'Content-Length': len(wav_data)}
            )

        finally:
            if os.path.exists(output_path):
                os.remove(output_path)

    except subprocess.TimeoutExpired:
        return jsonify({"error": "TTS timeout"}), 504
    except Exception as e:
        app.logger.error(f"Error: {e}")
        return jsonify({"error": str(e)}), 500

@app.route('/synthesize_raw', methods=['POST'])
def synthesize_raw():
    """
    Synthesize and return raw PCM (no WAV header)
    Better for ESP32 playback
    """
    try:
        data = request.get_json()
        if not data or 'text' not in data:
            return jsonify({"error": "Missing 'text' field"}), 400

        text = data['text'].strip()
        if not text:
            return jsonify({"error": "Empty text"}), 400

        fd, output_path = tempfile.mkstemp(suffix='.wav')
        os.close(fd)

        try:
            process = subprocess.run(
                [PIPER_PATH, '--model', MODEL_PATH, '--output_file', output_path],
                input=text.encode('utf-8'),
                capture_output=True,
                timeout=30
            )

            if process.returncode != 0:
                return jsonify({"error": "TTS synthesis failed"}), 500

            # Read WAV and skip 44-byte header to get raw PCM
            with open(output_path, 'rb') as f:
                wav_data = f.read()
                # WAV header is 44 bytes for standard PCM
                pcm_data = wav_data[44:]

            return Response(
                pcm_data,
                mimetype='audio/pcm',
                headers={
                    'X-Sample-Rate': '22050',
                    'X-Channels': '1',
                    'X-Bits': '16',
                    'Content-Length': len(pcm_data)
                }
            )

        finally:
            if os.path.exists(output_path):
                os.remove(output_path)

    except Exception as e:
        app.logger.error(f"Error: {e}")
        return jsonify({"error": str(e)}), 500

if __name__ == '__main__':
    # Check if Piper exists
    if not os.path.exists(PIPER_PATH):
        print(f"ERROR: Piper not found at {PIPER_PATH}")
        print("Run install.bat first to download Piper")
        input("Press Enter to exit...")
        exit(1)

    # Check if model exists
    if not os.path.exists(MODEL_PATH):
        print(f"ERROR: Model not found at {MODEL_PATH}")
        print("Run install.bat first to download the HAL model")
        input("Press Enter to exit...")
        exit(1)

    local_ip = get_local_ip()

    print()
    print("=" * 50)
    print("  HAL 9000 TTS Server")
    print("=" * 50)
    print()
    print(f"  Server running at: http://{local_ip}:5000")
    print()
    print("  Update your ESP32 secrets.h with:")
    print(f'  #define PIPER_SERVER_URL "http://{local_ip}:5000"')
    print()
    print("=" * 50)
    print()

    # Run server
    app.run(host='0.0.0.0', port=5000, threaded=True)

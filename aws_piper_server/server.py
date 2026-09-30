#!/usr/bin/env python3
"""
HAL 9000 Piper TTS Server
Run on AWS EC2 to provide TTS for ESP32 HAL 9000 Mini
"""

from flask import Flask, request, Response, jsonify
import subprocess
import tempfile
import os
import io
import wave
import logging

app = Flask(__name__)
logging.basicConfig(level=logging.INFO)

# Path to Piper and HAL model
PIPER_PATH = "/usr/local/bin/piper"
MODEL_PATH = "/opt/piper/hal9000.onnx"
CONFIG_PATH = "/opt/piper/hal9000.onnx.json"

@app.route('/health', methods=['GET'])
def health():
    """Health check endpoint"""
    return jsonify({"status": "ok", "model": "HAL-9000"})

@app.route('/synthesize', methods=['POST'])
def synthesize():
    """
    Synthesize speech from text

    POST JSON: {"text": "Hello Dave"}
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
        with tempfile.NamedTemporaryFile(suffix='.wav', delete=False) as f:
            output_path = f.name

        try:
            # Run Piper
            process = subprocess.run(
                [
                    PIPER_PATH,
                    '--model', MODEL_PATH,
                    '--config', CONFIG_PATH,
                    '--output_file', output_path
                ],
                input=text,
                capture_output=True,
                text=True,
                timeout=30
            )

            if process.returncode != 0:
                app.logger.error(f"Piper error: {process.stderr}")
                return jsonify({"error": "TTS synthesis failed"}), 500

            # Read the WAV file
            with open(output_path, 'rb') as f:
                wav_data = f.read()

            app.logger.info(f"Generated {len(wav_data)} bytes of audio")

            return Response(
                wav_data,
                mimetype='audio/wav',
                headers={
                    'Content-Disposition': 'inline; filename="speech.wav"',
                    'Content-Length': len(wav_data)
                }
            )

        finally:
            # Cleanup temp file
            if os.path.exists(output_path):
                os.remove(output_path)

    except subprocess.TimeoutExpired:
        app.logger.error("Piper timeout")
        return jsonify({"error": "TTS timeout"}), 504
    except Exception as e:
        app.logger.error(f"Error: {e}")
        return jsonify({"error": str(e)}), 500

@app.route('/synthesize_raw', methods=['POST'])
def synthesize_raw():
    """
    Synthesize and return raw PCM (no WAV header)
    Better for streaming to ESP32

    POST JSON: {"text": "Hello Dave", "sample_rate": 16000}
    Returns: Raw 16-bit PCM audio
    """
    try:
        data = request.get_json()
        if not data or 'text' not in data:
            return jsonify({"error": "Missing 'text' field"}), 400

        text = data['text'].strip()
        target_sample_rate = data.get('sample_rate', 22050)

        if not text:
            return jsonify({"error": "Empty text"}), 400

        # Create temp file for output
        with tempfile.NamedTemporaryFile(suffix='.wav', delete=False) as f:
            output_path = f.name

        try:
            # Run Piper
            process = subprocess.run(
                [
                    PIPER_PATH,
                    '--model', MODEL_PATH,
                    '--config', CONFIG_PATH,
                    '--output_file', output_path
                ],
                input=text,
                capture_output=True,
                text=True,
                timeout=30
            )

            if process.returncode != 0:
                return jsonify({"error": "TTS synthesis failed"}), 500

            # Read WAV and extract raw PCM
            with wave.open(output_path, 'rb') as wav:
                pcm_data = wav.readframes(wav.getnframes())
                sample_rate = wav.getframerate()

            # If sample rate conversion needed, we'd do it here
            # For now, return as-is (Piper outputs 22050 Hz)

            return Response(
                pcm_data,
                mimetype='audio/pcm',
                headers={
                    'X-Sample-Rate': str(sample_rate),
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
    # Check if model exists
    if not os.path.exists(MODEL_PATH):
        print(f"ERROR: Model not found at {MODEL_PATH}")
        print("Please download from: https://huggingface.co/campwill/HAL-9000-Piper-TTS")
        exit(1)

    print("Starting HAL 9000 TTS Server...")
    print(f"Model: {MODEL_PATH}")

    # Run server (use gunicorn in production)
    app.run(host='0.0.0.0', port=5000, threaded=True)

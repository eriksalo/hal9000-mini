#!/bin/bash
# HAL 9000 Piper TTS Server - AWS EC2 Setup Script
# Run this on a fresh Ubuntu 22.04 EC2 instance

set -e

echo "==================================="
echo "HAL 9000 TTS Server Setup"
echo "==================================="

# Update system
echo "[1/7] Updating system..."
sudo apt-get update
sudo apt-get upgrade -y

# Install dependencies
echo "[2/7] Installing dependencies..."
sudo apt-get install -y python3 python3-pip python3-venv wget unzip

# Install Piper
echo "[3/7] Installing Piper..."
PIPER_VERSION="2023.11.14-2"
wget -q "https://github.com/rhasspy/piper/releases/download/${PIPER_VERSION}/piper_linux_x86_64.tar.gz"
tar -xzf piper_linux_x86_64.tar.gz
sudo mv piper/piper /usr/local/bin/
sudo chmod +x /usr/local/bin/piper
rm -rf piper piper_linux_x86_64.tar.gz
echo "Piper installed: $(piper --version 2>&1 | head -1)"

# Create model directory
echo "[4/7] Setting up model directory..."
sudo mkdir -p /opt/piper
sudo chown $USER:$USER /opt/piper

# Download HAL 9000 model from HuggingFace
echo "[5/7] Downloading HAL 9000 voice model..."
cd /opt/piper

# Download model files from HuggingFace
wget -q "https://huggingface.co/campwill/HAL-9000-Piper-TTS/resolve/main/hal9000.onnx" -O hal9000.onnx
wget -q "https://huggingface.co/campwill/HAL-9000-Piper-TTS/resolve/main/hal9000.onnx.json" -O hal9000.onnx.json

echo "Model downloaded successfully"

# Test Piper with HAL model
echo "[6/7] Testing Piper..."
echo "I am HAL 9000" | piper --model /opt/piper/hal9000.onnx --output_file /tmp/test.wav
if [ -f /tmp/test.wav ]; then
    echo "Piper test successful!"
    rm /tmp/test.wav
else
    echo "ERROR: Piper test failed!"
    exit 1
fi

# Setup Python server
echo "[7/7] Setting up Python server..."
cd /opt/piper

# Create virtual environment
python3 -m venv venv
source venv/bin/activate

# Install Flask and gunicorn
pip install flask gunicorn

# Copy server script (assuming it's in the current directory when running remotely)
# For manual setup, copy server.py to /opt/piper/server.py

# Create systemd service
sudo tee /etc/systemd/system/hal-tts.service > /dev/null << 'EOF'
[Unit]
Description=HAL 9000 TTS Server
After=network.target

[Service]
Type=simple
User=ubuntu
WorkingDirectory=/opt/piper
Environment="PATH=/opt/piper/venv/bin"
ExecStart=/opt/piper/venv/bin/gunicorn -w 2 -b 0.0.0.0:5000 server:app
Restart=always
RestartSec=5

[Install]
WantedBy=multi-user.target
EOF

echo ""
echo "==================================="
echo "Setup Complete!"
echo "==================================="
echo ""
echo "Next steps:"
echo "1. Copy server.py to /opt/piper/server.py"
echo "2. Enable and start the service:"
echo "   sudo systemctl enable hal-tts"
echo "   sudo systemctl start hal-tts"
echo ""
echo "3. Open port 5000 in your EC2 Security Group"
echo ""
echo "4. Test: curl http://YOUR_EC2_IP:5000/health"
echo ""
echo "API Endpoints:"
echo "  GET  /health     - Health check"
echo "  POST /synthesize - Returns WAV audio"
echo "       Body: {\"text\": \"Hello Dave\"}"
echo ""

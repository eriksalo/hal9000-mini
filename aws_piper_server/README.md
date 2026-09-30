# HAL 9000 Piper TTS Server - AWS Deployment

This server provides text-to-speech using the HAL 9000 voice model from Piper.

## Quick Start (AWS Console)

### 1. Launch EC2 Instance

- **AMI**: Ubuntu 22.04 LTS (x86_64)
- **Instance Type**: t3.small (~$15/month)
- **Storage**: 20 GB
- **Security Group**: Allow inbound TCP port 5000 from anywhere (or your IP)

### 2. Connect via SSH and Run Setup

```bash
# Download setup script
wget https://raw.githubusercontent.com/YOUR_REPO/hal_9000_mini/main/aws_piper_server/setup_aws.sh
chmod +x setup_aws.sh
./setup_aws.sh

# Copy server.py to /opt/piper/
sudo cp server.py /opt/piper/

# Enable and start service
sudo systemctl enable hal-tts
sudo systemctl start hal-tts

# Check status
sudo systemctl status hal-tts
```

### 3. Test the Server

```bash
# Health check
curl http://YOUR_EC2_IP:5000/health

# Test synthesis
curl -X POST http://YOUR_EC2_IP:5000/synthesize \
  -H "Content-Type: application/json" \
  -d '{"text": "Hello Dave. I am HAL 9000."}' \
  --output test.wav

# Play the audio (locally)
play test.wav  # or use any audio player
```

### 4. Update ESP32 Configuration

Edit `include/secrets.h` on your ESP32 project:
```cpp
#define PIPER_SERVER_URL "http://YOUR_EC2_PUBLIC_IP:5000"
```

## API Endpoints

### GET /health
Health check endpoint.

**Response:**
```json
{"status": "ok", "model": "HAL-9000"}
```

### POST /synthesize
Convert text to speech (WAV format).

**Request:**
```json
{"text": "Hello Dave"}
```

**Response:** WAV audio file (22050 Hz, 16-bit, mono)

### POST /synthesize_raw
Convert text to speech (raw PCM format, for ESP32).

**Request:**
```json
{"text": "Hello Dave"}
```

**Response:** Raw 16-bit PCM audio
- Header `X-Sample-Rate`: Sample rate (default 22050)
- Header `X-Channels`: Number of channels (1)
- Header `X-Bits`: Bits per sample (16)

## Security Notes

For production use, consider:
- Adding API key authentication
- Using HTTPS with SSL certificate
- Restricting Security Group to your network
- Using a domain name with Route 53

## Troubleshooting

```bash
# View logs
sudo journalctl -u hal-tts -f

# Restart service
sudo systemctl restart hal-tts

# Test Piper directly
echo "Test" | piper --model /opt/piper/hal9000.onnx --output_file /tmp/test.wav
```

## Cost Estimate

- t3.small: ~$15/month
- Data transfer: ~$0.09/GB (minimal for TTS)
- Total: ~$15-20/month

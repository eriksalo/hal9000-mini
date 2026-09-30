import serial
import time
import sys

port = sys.argv[1] if len(sys.argv) > 1 else 'COM7'
baud = int(sys.argv[2]) if len(sys.argv) > 2 else 115200

try:
    s = serial.Serial(port, baud, timeout=1)
    time.sleep(5)  # Wait for device to boot

    data = b''
    for i in range(20):
        d = s.read(4096)
        if d:
            data += d
        time.sleep(0.5)

    print(data.decode('utf-8', errors='ignore'))
    s.close()
except Exception as e:
    print(f"Error: {e}")

import serial
import time
import sys

port = sys.argv[1] if len(sys.argv) > 1 else 'COM7'
baud = int(sys.argv[2]) if len(sys.argv) > 2 else 115200

try:
    s = serial.Serial(port, baud, timeout=1)
    # Reset the device
    s.dtr = False
    s.rts = True
    time.sleep(0.1)
    s.rts = False
    time.sleep(3)  # Wait for boot

    # Read output
    for _ in range(10):
        data = s.read(4096)
        if data:
            print(data.decode('utf-8', errors='ignore'), end='')
        time.sleep(0.5)
    s.close()
except Exception as e:
    print(f"Error: {e}")

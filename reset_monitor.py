import serial
import time
import sys

port = sys.argv[1] if len(sys.argv) > 1 else 'COM7'
baud = int(sys.argv[2]) if len(sys.argv) > 2 else 115200

try:
    print(f"Opening {port}...")
    s = serial.Serial(port, baud, timeout=1)

    # Reset the device using DTR/RTS
    print("Resetting device...")
    s.dtr = False
    s.rts = True
    time.sleep(0.1)
    s.dtr = True  # Enable DTR to keep device running
    s.rts = False  # Release reset

    print("Waiting for boot...")
    time.sleep(3)  # Wait for device to boot

    print("Reading serial output...")
    print("-" * 40)

    for i in range(30):
        d = s.read(1024)
        if d:
            print(d.decode('utf-8', errors='ignore'), end='', flush=True)
        time.sleep(0.2)

    print()
    print("-" * 40)
    s.close()
    print("Done.")
except Exception as e:
    print(f"Error: {e}")

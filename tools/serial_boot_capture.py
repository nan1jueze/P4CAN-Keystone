# -*- coding: utf-8 -*-
"""Reset the board over RTS and capture the boot log."""
import sys, time
import serial

port = sys.argv[1] if len(sys.argv) > 1 else 'COM3'
secs = float(sys.argv[2]) if len(sys.argv) > 2 else 25.0
out = sys.argv[3] if len(sys.argv) > 3 else None

ser = serial.Serial(port, 115200, timeout=0.2)
ser.setDTR(False)
ser.setRTS(True)   # assert reset
time.sleep(0.15)
ser.setRTS(False)  # release
ser.reset_input_buffer()
buf = []
end = time.time() + secs
while time.time() < end:
    try:
        chunk = ser.read(4096)
    except Exception:
        break
    if chunk:
        buf.append(chunk)
ser.close()
data = b''.join(buf).decode('utf8', 'replace')
print(data)
if out:
    open(out, 'w', encoding='utf8').write(data)

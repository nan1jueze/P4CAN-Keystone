# -*- coding: utf-8 -*-
"""Send commands to the board over the USB console and print the replies."""
import serial, sys, time

port = sys.argv[1] if len(sys.argv) > 1 else 'COM3'
cmds = sys.argv[2:] or ['LOGGER HELLO', 'STATUS']

ser = serial.Serial(port, 115200, timeout=0.2)
time.sleep(0.4)
ser.reset_input_buffer()
for cmd in cmds:
    ser.write((cmd + '\n').encode('utf8'))
    time.sleep(0.5)
    data = b''
    end = time.time() + 4.0
    while time.time() < end:
        try:
            chunk = ser.read(8192)
        except Exception:
            break
        if chunk:
            data += chunk
            end = time.time() + 0.8
    print('===== %s =====' % cmd)
    print(data.decode('utf8', 'replace'))
    print()
ser.close()

#!/usr/bin/env python3
"""c3_capture.py <port> <logfile> <marker> <timeout_s> [-q] — reset an ESP board
through RTS (normal boot), capture its UART until a line containing <marker>
appears (or the timeout), and write everything to <logfile>.  Lines are
echoed with a timestamp as they arrive unless -q is given."""
import sys
import time
import serial

port, log, marker, timeout = sys.argv[1], sys.argv[2], sys.argv[3].encode(), float(sys.argv[4])
s = serial.Serial()
s.port, s.baudrate, s.timeout = port, 115200, 0.2
s.dtr = False
s.rts = False
s.open()
s.rts = True
time.sleep(0.1)
s.rts = False
buf = b''
t0 = time.time()
live = '-q' not in sys.argv[5:]     # echo lines as they arrive (default)
shown = 0
def reopen():
    # USB-serial adapters sometimes drop off the bus and come back: reopen
    # the port without the RTS pulse, so the board keeps running.
    global s
    try:
        s.close()
    except Exception:
        pass
    while time.time() - t0 < timeout:
        time.sleep(1)
        try:
            s = serial.Serial()
            s.port, s.baudrate, s.timeout = port, 115200, 0.2
            s.dtr = False
            s.rts = False
            s.open()
            print(time.strftime('%H:%M:%S'), '[c3_capture: port reopened]', flush=True)
            return
        except (serial.SerialException, OSError):
            continue


while time.time() - t0 < timeout:
    try:
        buf += s.read(4096)
    except (serial.SerialException, OSError) as e:
        print(time.strftime('%H:%M:%S'), f'[c3_capture: {e}; reopening]', flush=True)
        reopen()
        continue
    if live:
        end = buf.rfind(b'\n') + 1
        for l in buf[shown:end].decode('utf-8', 'replace').replace('\r', '').splitlines():
            if l.strip():
                print(time.strftime('%H:%M:%S'), l, flush=True)
        shown = max(shown, end)
    if marker in buf:
        # keep the rest of the line
        time.sleep(0.3)
        buf += s.read(4096)
        break
try:
    s.close()
except Exception:
    pass
open(log, 'wb').write(buf)
sys.exit(0 if marker in buf else 1)

#!/usr/bin/env python3
"""dabao_capture.py <uart> <log> [timeout_s] -- capture the Dabao console (PB14,
115200 baud) to <log> until [PASS], [FAIL] or !TRAP, or the timeout.
Lines are echoed with a timestamp; boot1's 1 Mbaud noise is dropped."""
import sys
import time

import serial

BOOT1_SPAM = {"Console moved to USB serial", "ted!", ""}   # boot1 chatter
port, log = sys.argv[1], sys.argv[2]
timeout = float(sys.argv[3]) if len(sys.argv) > 3 else 2400
u = serial.Serial(port, 115200, timeout=0.5)
u.reset_input_buffer()
t0, line, out, status = time.time(), b"", [], 2
while time.time() - t0 < timeout and status == 2:
    for b in u.read(256):
        if b == 0x0A:
            text = "".join(c for c in line.decode("ascii", "ignore").rstrip("\r") if c.isprintable())
            line = b""
            if text in BOOT1_SPAM:
                continue
            out.append(text)
            print(time.strftime("%H:%M:%S"), text, flush=True)
            if "[PASS]" in text or "[FAIL]" in text or "!TRAP" in text:
                status = 0 if "[PASS]" in text else 1
        else:
            line = line + bytes([b]) if len(line) < 4096 else b""
open(log, "w").write("\n".join(out) + "\n")
print(f"capture: status {status}, {len(out)} lines -> {log}", flush=True)
sys.exit(status)

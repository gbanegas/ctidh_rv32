#!/usr/bin/env python3
"""iotlab_capture.py <host> <port> <log> <marker> <timeout_s>

Runs on an IoT-LAB SSH frontend: reads a node's serial output from its
TCP redirection (port 20000), writes it to <log>, and stops 2 s after a
line containing <marker> or after <timeout_s>.  Exit 0 if the marker was
seen, 1 on timeout.
"""
import socket
import sys
import time

host, port, log, marker, timeout = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4], float(sys.argv[5])
end = time.time() + timeout
seen_at = None
buf = b''
with open(log, 'wb') as f:
    s = socket.create_connection((host, port), timeout=10)
    s.settimeout(1.0)
    while time.time() < end and (seen_at is None or time.time() < seen_at + 2):
        try:
            d = s.recv(4096)
        except socket.timeout:
            continue
        if not d:
            break
        f.write(d)
        f.flush()
        buf = (buf + d)[-4096:]
        if seen_at is None and marker.encode() in buf:
            seen_at = time.time()
    s.close()
sys.exit(0 if seen_at is not None else 1)

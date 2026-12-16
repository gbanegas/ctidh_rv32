#!/usr/bin/env bash
# scripts/monitor.sh — Read UART output from ESP32 board after flashing.
#
# Usage:
#   ./scripts/monitor.sh [port] [baud]
#   ./scripts/monitor.sh /dev/ttyUSB0 115200
#   ./scripts/monitor.sh --reset [port] [baud]
#
# --reset: open the port first, then reset the board through the usual ESP
# auto-reset circuit (RTS -> EN, DTR -> GPIO9/boot), so the output is
# captured from the ROM banner on.  Without it, anything the program
# printed before the monitor was opened is lost — short tests (e.g.
# ml-dsa-44 on the ESP32-C3) finish in seconds after esptool's own reset.
# Harmless on adapters that don't wire RTS/DTR (e.g. the Dabao's UART).
#
# Requires pyserial:  pip install pyserial
#                 OR: apt install python3-serial
#
# Exit: Ctrl+]  or  Ctrl+C

RESET=0
if [ "${1:-}" = "--reset" ]; then RESET=1; shift; fi
PORT="${1:-/dev/ttyUSB0}"
BAUD="${2:-115200}"

if [ "$RESET" = 1 ]; then
    echo "Monitoring $PORT @ $BAUD baud, resetting the board  (Ctrl+C to exit)"
    exec python3 - "$PORT" "$BAUD" <<'EOF'
import sys, time, serial
s = serial.Serial()
s.port, s.baudrate, s.timeout = sys.argv[1], int(sys.argv[2]), 0.1
s.dtr = False          # GPIO9 high: normal boot, not download mode
s.rts = False          # EN released
s.open()
s.rts = True           # EN low: hold in reset
time.sleep(0.1)
s.rts = False          # release EN: the board boots and runs the image
try:
    while True:
        data = s.read(4096)
        if data:
            sys.stdout.write(data.decode('utf-8', 'replace'))
            sys.stdout.flush()
except KeyboardInterrupt:
    pass
EOF
fi

# miniterm --raw passes through CR/LF unchanged; --eol CR is optional.
# Press Ctrl+] to exit miniterm, or Ctrl+C to kill the script.
echo "Monitoring $PORT @ $BAUD baud  (Ctrl+] to exit)"
python3 -m serial.tools.miniterm --raw "$PORT" "$BAUD"

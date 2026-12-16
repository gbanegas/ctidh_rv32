#!/usr/bin/env bash
# pipeline/run_pipe.sh <esp32c3|esp32c6> [port|build] — build the pipeline
# micro-kernels, flash them and capture the output (port "build": build only).
# The kernels read the ESP cycle counter (CSR 0x7E2), so ESP only.
#   ESP32-C3 uses PREFIX=riscv64-elf (newlib-nano), see mk/esp32c3.mk.
source "$(dirname "$0")/../common.sh"
PL=$1; PORT=${2:-/dev/ttyUSB0}
P=$HERE/pipeline
cd "$REPO"
pre=(); [ "$PL" = esp32c3 ] && pre=(PREFIX=${C3_PREFIX:-riscv64-elf})
B=$WORK/pipe-$PL
# reuse the framework's platform objects via a NIKE build (startup + libcommon)
make -s BUILD=$B PLATFORM=$PL "${pre[@]}" SCHEME=ctidh-511 test >/dev/null
CC=$(make -s --no-print-directory PLATFORM=$PL "${pre[@]}" -f - <<'EOF'
include mk/config.mk
include mk/$(PLATFORM).mk
all:
	@echo $(CC)
EOF
)
FLAGS=$(make -s --no-print-directory PLATFORM=$PL "${pre[@]}" -f - <<'EOF'
include mk/config.mk
include mk/$(PLATFORM).mk
all:
	@echo $(PLATFORM_CFLAGS) @@ $(PLATFORM_LDFLAGS) @@ $(STARTUP_SOURCE)
EOF
)
CFL=${FLAGS%% @@ *}; rest=${FLAGS#* @@ }; LDF=${rest%% @@ *}; SU=${rest##* @@ }
$CC -Os $CFL -c "$P/pipe_kernels.S" -o "$B/pipe_kernels.o"
$CC -Os $CFL -c "$P/pipe_main.c" -o "$B/pipe_main.o"
$CC -Os $CFL -Wl,--gc-sections $LDF -o "$B/pipe.elf" "$B/ctidh-511/obj/$(basename "$SU").o" \
    "$B/pipe_main.o" "$B/pipe_kernels.o" -Wl,--start-group "$B/ctidh-511/libcommon.a" -Wl,--end-group
echo "built $B/pipe.elf"
[ "$PORT" = build ] && exit 0
case $PL in
  esp32c3|esp32c6)
    esptool --chip $PL elf2image --flash-mode dio --flash-freq 80m --flash-size 4MB -o "$B/pipe.bin" "$B/pipe.elf" >/dev/null
    esptool --chip $PL --port "$PORT" --baud 460800 write-flash 0x0 "$B/pipe.bin" | grep -E 'Wrote|verified'
    timeout 20 bash scripts/monitor.sh --reset "$PORT" 115200 | grep -aE 'cpu:|PIPE' ;;
esac

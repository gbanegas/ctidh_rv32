#!/usr/bin/env bash
# 07_c3_board.sh [port] — ESP32-C3 measurements (ESP32-C3-12F, 160 MHz):
#   test_ctidh_fp (per-op cycles, timing classes, one action) and the CTIDH
#   benchmark, with the assembly field arithmetic ("asm") and with
#   fp_mul3/fp_sq2 on the RSA accelerator ("hw", CTIDH_HWMUL=1).
# Logs go to data/raw/c3/<job>.log.  Flashes the board: about 1 hour.
# JOBS="fp-asm-511 bench-hw-1024 ..." selects jobs (default: all below).
# ct-hw-511 ... : long timing-class runs (C3_CT_SAMPLES), only when named.
# act-hw-511 ... : whole-action classes (C3_CT_ACTIONS), only when named.
source "$(dirname "$0")/common.sh"
PORT=${1:-/dev/ttyUSB1}
OUT=${C3_OUT:-$PAPER/data/raw/c3}; mkdir -p "$OUT"   # C3_OUT: write logs elsewhere
PRE=PREFIX=${C3_PREFIX:-riscv32-esp-elf}
ALL="fp-asm-511 fp-hw-511 fp-asm-1024 fp-hw-1024 fp-asm-2048 fp-hw-2048 test-hw-2048 \
     bench-hw-511 test-asm-512 test-hw-512 bench-asm-512 bench-hw-512 bench-hw-1024 bench-hw-2048 test-hw-1024"
JOBS=${JOBS:-$ALL}
cd "$REPO"
for job in $JOBS; do
  IFS=- read -r kind be B <<< "$job"
  echo "$(date +%H:%M:%S) $job: build, flash, capture ..."
  hw=$([ "$be" = hw ] && echo 1 || echo 0)
  bd=$WORK/c3-$be
  case $kind in
    fp)    target=$bd/ctidh-$B/test_ctidh_fp.bin; extra=(CTIDH_FP_SCHEME=ctidh-$B); marker='RESULT:'; to=1500 ;;
    # ct: the timing-class test with C3_CT_SAMPLES samples per operation
    # (default 700000, ~10^5 per class), in its own build directory
    ct)    bd=$WORK/c3-$be-ct; target=$bd/ctidh-$B/test_ctidh_fp.bin
           extra=(CTIDH_FP_SCHEME=ctidh-$B CT_SAMPLES=${C3_CT_SAMPLES:-700000}); marker='RESULT:'; to=21600 ;;
    # act: whole-action classes, C3_CT_ACTIONS actions with a fixed key and
    # as many with fresh keys (default 100), in its own build directory
    act)   bd=$WORK/c3-$be-act; target=$bd/ctidh-$B/test_ctidh_fp.bin
           extra=(CTIDH_FP_SCHEME=ctidh-$B CT_ACTIONS=${C3_CT_ACTIONS:-100}); marker='RESULT:'; to=21600 ;;
    bench) target=$bd/ctidh-$B/bench.bin;         extra=(SCHEME=ctidh-$B);          marker='BENCH_DONE'; to=3600 ;;
    test)  target=$bd/ctidh-$B/test.bin;          extra=(SCHEME=ctidh-$B);          marker='RESULT:'; to=2400 ;;
  esac
  # CT_SAMPLES is a compile-time constant: rebuild the test object for ct jobs
  case $kind in ct|act) rm -f "$bd/ctidh-$B/obj/test_ctidh_fp.c.o" ;; esac
  make -s BUILD=$bd PLATFORM=esp32c3 $PRE CTIDH_HWMUL=$hw "${extra[@]}" "$target" >/dev/null 2>&1 \
    || { echo "$job: BUILD FAILED"; continue; }
  esptool --chip esp32c3 --port "$PORT" --baud 460800 write-flash 0x0 "$target" >/dev/null 2>&1 \
    || { echo "$job: FLASH FAILED"; continue; }
  t0=$(date +%s)
  if python3 "$HERE/c3_capture.py" "$PORT" "$OUT/$job.log" "$marker" $to; then st=done; else st=TIMEOUT; fi
  echo "$job: $st in $(( $(date +%s) - t0 )) s  -> $OUT/$job.log"
done

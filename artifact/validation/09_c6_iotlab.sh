#!/usr/bin/env bash
# 09_c6_iotlab.sh — ESP32-C6 measurements on FIT IoT-LAB (Strasbourg,
# ESP32-C6-DevKitC-1, 160 MHz): the same jobs as 07_c3_board.sh, with the
# assembly field arithmetic ("asm") and with fp_mul3/fp_sq2 on the RSA
# accelerator ("hw").  Logs go to data/raw/c6/<job>.log.
#
#   IOTLAB_LOGIN=<login> bash validation/09_c6_iotlab.sh
#
# Environment:
#   IOTLAB_LOGIN  IoT-LAB account (required)
#   IOTLAB_JUMP   ssh jump host if strasbourg.iot-lab.info is not reachable
#                 directly, e.g. <login>@grenoble.iot-lab.info
#   EXP_ID        use this running experiment instead of submitting one
#   NODE          node id (default: first Alive ESP32-C6 node)
#   ARCHI         IoT-LAB archi (default esp32-c6c1)
#   DURATION      experiment length in minutes (default 150)
#   JOBS          subset of jobs, as in 07_c3_board.sh
#   KEEP=1        do not stop the experiment at the end
# Needs IoT-LAB REST credentials on the frontend: run `iotlab-auth -u <login>`
# there once (it stores ~/.iotlabrc).  One ssh connection is shared by all commands (ControlMaster), so a key
# passphrase is asked once.  IoT-LAB flashes a single image at 0x0, which
# is what the build produces (the ROM loads it directly; no bootloader).
source "$(dirname "$0")/common.sh"
: "${IOTLAB_LOGIN:?set IOTLAB_LOGIN to your IoT-LAB login}"
SITE=strasbourg; ARCHI=${ARCHI:-esp32-c6c1}; DURATION=${DURATION:-150}
OUT=$PAPER/data/raw/c6; mkdir -p "$OUT"
PRE=PREFIX=${C3_PREFIX:-riscv32-esp-elf}
ALL="fp-asm-511 fp-hw-511 fp-asm-1024 fp-hw-1024 fp-asm-2048 fp-hw-2048 \
     bench-hw-511 bench-hw-1024 bench-hw-2048 test-hw-1024"
JOBS=${JOBS:-$ALL}
CM=$HOME/.ssh/cm-ctidh-%C
SSHO=(-o ControlMaster=auto -o ControlPath="$CM" -o ControlPersist=15m -o ServerAliveInterval=30)
[ -n "${IOTLAB_JUMP:-}" ] && SSHO+=(-J "$IOTLAB_JUMP")
FE=$IOTLAB_LOGIN@$SITE.iot-lab.info
rsh() { ssh "${SSHO[@]}" "$FE" "$@"; }
RD=ctidh-c6                                       # remote work directory

# ---- build --------------------------------------------------------------
cd "$REPO"
STAGE=$WORK/c6-stage; rm -rf "$STAGE"; mkdir -p "$STAGE"
cp "$HERE/iotlab_capture.py" "$STAGE/"
for job in $JOBS; do
  IFS=- read -r kind be B <<< "$job"
  hw=$([ "$be" = hw ] && echo 1 || echo 0); bd=$WORK/c6-$be
  case $kind in
    fp)    t=$bd/ctidh-$B/test_ctidh_fp.bin; extra=(CTIDH_FP_SCHEME=ctidh-$B) ;;
    bench) t=$bd/ctidh-$B/bench.bin;         extra=(SCHEME=ctidh-$B) ;;
    test)  t=$bd/ctidh-$B/test.bin;          extra=(SCHEME=ctidh-$B) ;;
  esac
  make -s BUILD=$bd PLATFORM=esp32c6 $PRE CTIDH_HWMUL=$hw "${extra[@]}" "$t" >/dev/null 2>&1 \
    || { echo "$job: BUILD FAILED"; exit 1; }
  cp "$t" "$STAGE/$job.bin"
done
echo "built: $(ls "$STAGE" | tr '\n' ' ')"

# ---- upload, experiment ---------------------------------------------------
rsh 'test -f ~/.iotlabrc' || { echo "no IoT-LAB credentials on $SITE: run 'iotlab-auth -u $IOTLAB_LOGIN' there once"; exit 1; }
rsh "mkdir -p $RD" && scp "${SSHO[@]}" -q "$STAGE"/* "$FE:$RD/" || { echo "upload failed"; exit 1; }
if [ -z "${NODE:-}" ]; then
  NODE=$(rsh "iotlab-status --nodes --site $SITE --archi $ARCHI --state Alive" \
         | python3 -c 'import json,sys; n=json.load(sys.stdin)["items"]; print(n[0]["network_address"].split(".")[0].rsplit("-",1)[1] if n else "")')
  [ -n "$NODE" ] || { echo "no Alive $ARCHI node at $SITE"; exit 1; }
fi
NL=$SITE,$ARCHI,$NODE
NH=$ARCHI-$NODE.$SITE.iot-lab.info
if [ -z "${EXP_ID:-}" ]; then
  EXP_ID=$(rsh "iotlab-experiment submit -n ctidh-c6 -d $DURATION -l $NL" \
           | python3 -c 'import json,sys; print(json.load(sys.stdin)["id"])') || { echo "submit failed"; exit 1; }
  echo "experiment $EXP_ID on $NH"
  rsh "iotlab-experiment wait -i $EXP_ID" >/dev/null || { echo "experiment did not start"; exit 1; }
  STARTED=1
fi

# ---- jobs ---------------------------------------------------------------
for job in $JOBS; do
  case ${job%%-*} in fp|test) marker='RESULT:'; to=2400 ;; bench) marker='BENCH_DONE'; to=3600 ;; esac
  rsh "iotlab-node -i $EXP_ID --flash $RD/$job.bin -l $NL" >/dev/null || { echo "$job: FLASH FAILED"; continue; }
  t0=$(date +%s)
  # connect first, then reset: the log starts at boot
  if rsh "python3 $RD/iotlab_capture.py $NH 20000 $RD/$job.log '$marker' $to & sleep 3; \
          iotlab-node -i $EXP_ID --reset -l $NL >/dev/null; wait \$!"; then st=done; else st=TIMEOUT; fi
  scp "${SSHO[@]}" -q "$FE:$RD/$job.log" "$OUT/$job.log"
  echo "$job: $st in $(( $(date +%s) - t0 )) s  -> $OUT/$job.log ($(grep -a -m1 -o 'cpu: [^)]*)' "$OUT/$job.log"))"
done
[ -n "${STARTED:-}" ] && [ "${KEEP:-0}" != 1 ] && rsh "iotlab-experiment stop -i $EXP_ID" >/dev/null
ssh "${SSHO[@]}" -O exit "$FE" 2>/dev/null || true

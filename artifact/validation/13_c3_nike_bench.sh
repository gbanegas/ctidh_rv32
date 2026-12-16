#!/usr/bin/env bash
# Run the missing assembly benchmarks or paint the accelerated benchmark stack.
set -euo pipefail

if [[ $# != 2 || ( $1 != asm && $1 != stack ) ]]; then
    echo "Usage: $0 {asm|stack} /dev/ttyUSB0" >&2
    exit 2
fi
mode=$1
port=$2
here=$(cd "$(dirname "$0")" && pwd)
paper=$(dirname "$here")
repo=${REPO:-$( [[ -d $paper/software ]] && echo "$paper/software" || dirname "$paper" )}
prefix=${C3_PREFIX:-riscv32-esp-elf}
esptool=${C3_ESPTOOL:-esptool}

if [[ $mode == asm ]]; then
    sizes=(1024 2048)
    hw=0
    backend=asm
    out=${C3_OUT:-$paper/data/raw/c3}
else
    sizes=(511 512 1024 2048)
    hw=1
    backend=hw
    out=${C3_OUT:-$paper/data/raw/c3-bench-stack}
fi

[[ -c $port ]] || { echo "Serial device unavailable: $port" >&2; exit 1; }
command -v "$prefix-gcc" >/dev/null
command -v "$esptool" >/dev/null
python3 -c 'import serial'
mkdir -p "$out"
# Make does not track changes to command-line compiler flags.
build=$(mktemp -d "/tmp/ctidh-c3-$mode.XXXXXX")
"$prefix-gcc" -dumpfullversion

for size in "${sizes[@]}"; do
    case $size in
        511|512) iterations=10 ;;
        1024) iterations=4 ;;
        2048) iterations=2 ;;
    esac
    flags="-DNBENCH=$iterations"
    if [[ $mode == stack ]]; then
        flags+=" -DNIKE_BENCH_STACK_PAINT"
    fi
    log=$out/bench-$backend-$size.log
    [[ ! -e $log ]] || { echo "Log exists: $log (use C3_OUT for a rerun)" >&2; exit 1; }
    image_dir=$build/ctidh-$size
    target=$image_dir/bench.bin
    frozen=()
    if [[ $mode == stack ]]; then
        archived=${WORK:-$paper/work}/c3-hw/ctidh-$size
        mkdir -p "$image_dir/obj"
        for object in obj/startup_esp32c3.S.o libscheme.a libcommon.a; do
            cp "$archived/$object" "$image_dir/$object"
            frozen+=(-o "$image_dir/$object")
        done
    fi
    make -C "$repo" "${frozen[@]}" PLATFORM=esp32c3 PREFIX="$prefix" BUILD="$build" \
        SCHEME="ctidh-$size" CTIDH_ASM=1 CTIDH_HWMUL="$hw" \
        NIKE_BENCH_CPPFLAGS="$flags" ESPTOOL="$esptool" "$target"
    if [[ $mode == stack ]]; then
        "$prefix-nm" "$image_dir/bench.elf" > "$image_dir/symbols.txt"
        grep -Eq ' T .*_fp_mul4$' "$image_dir/symbols.txt" ||
            { echo "Three-input accelerator backend missing: $image_dir/bench.elf" >&2; exit 1; }
    fi
    "$esptool" --chip esp32c3 --port "$port" --baud 460800 write-flash 0x0 "$target"
    python3 "$here/c3_capture.py" "$port" "$log.partial" BENCH_DONE 3600
    tr -d '\r' < "$log.partial" > "$log.check"
    grep -Eq "^iterations: $iterations$" "$log.check"
    grep -q '^cpu: 160 MHz' "$log.check"
    grep -Eq '^keygen_avg: [0-9]+$' "$log.check"
    grep -Eq '^shared_avg: [0-9]+$' "$log.check"
    if grep -q '^shared_failures:' "$log.check"; then
        echo "Shared-secret derivation failed: $log.partial" >&2
        exit 1
    fi
    if [[ $mode == stack ]]; then
        grep -q '^stack_paint_saturated: 0$' "$log.check"
    fi
    mv "$log.partial" "$log"
    rm "$log.check"
done

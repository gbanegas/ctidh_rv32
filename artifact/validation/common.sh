# common.sh — sourced by the validation scripts.
#
#   REPO  CTIDH source tree (default: software/ next to validation/)
#   WORK  scratch directory for downloads and host builds (default: work/)
#
# QEMU builds go to $WORK/build-qemu (not $REPO/build), so they never touch
# the board builds in $REPO/build/<scheme>, and "make clean" there leaves them alone.

set -euo pipefail
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
PAPER=$(dirname "$HERE")
REPO=${REPO:-$( [[ -d $PAPER/software ]] && echo "$PAPER/software" || dirname "$PAPER" )}   # source tree: software/ if present, else the repository root above this folder
WORK=${WORK:-$PAPER/work}
HC_VERSION=20210523
HC_URL=https://ctidh.isogeny.org/high-ctidh-$HC_VERSION.tar.gz
HC=$WORK/high-ctidh-$HC_VERSION        # pristine upstream sources
HB=$WORK/hostbuild                     # upstream x86-64 build (reference)
QB=$WORK/build-qemu                    # outside $REPO/build: "make clean" there leaves it alone
SIZES_ALL="511 512 1024 2048"
mkdir -p "$WORK"

prime_of() { case $1 in 511|512) echo p512;; *) echo p$1;; esac; }

qemu_run() {   # qemu_run <elf> [extra qemu args...]
  local elf=$1; shift
  timeout 3000 qemu-system-riscv32 -machine virt -bios none -nographic "$@" -kernel "$elf" 2>&1 | tr -d '\r'
}

need_reference() {
  [ -d "$HB" ] || { echo "run validation/00_setup_reference.sh first" >&2; exit 2; }
}

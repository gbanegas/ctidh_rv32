# Build and test environment for the QEMU and Dabao builds (GCC 14.2.0,
# picolibc, QEMU 10) and for the host-side TIMECOP check.
#
#   docker build -t ctidh-rv32 .
#   docker run --rm -v "$PWD":/w -w /w ctidh-rv32 make SCHEME=ctidh-511 run-test
FROM debian:trixie
RUN apt-get update && apt-get install -y --no-install-recommends \
    gcc-riscv64-unknown-elf binutils-riscv64-unknown-elf picolibc-riscv64-unknown-elf \
    qemu-system-misc make python3 gcc libc6-dev valgrind bc \
 && rm -rf /var/lib/apt/lists/*
CMD ["bash"]

# CTIDH on 32-bit RISC-V microcontrollers

A port of [high-ctidh](https://ctidh.isogeny.org/) (version 20210523) to
bare-metal RV32, for all four parameter sets (`ctidh-511`, `ctidh-512`,
`ctidh-1024`, `ctidh-2048`), with:

- generated RV32IM assembly for the field arithmetic of the three primes
  (CIOS in registers for 16 limbs; for 32 and 64 limbs, operand caching or
  one limb per sweep, selectable per board);
- a dedicated squaring for every prime;
- an optional back end on the ESP32-C3 RSA accelerator, including
  three-input products, with R mod p kept in the accelerator's Y memory
  between two-input products;
- a compact memory layout that lets CTIDH-2048 run in about 190 KiB of
  stack;
- known-answer tests, a field-arithmetic test with operand-class timing,
  a benchmark, and a host-side TIMECOP check.

This tree is the CTIDH part of a larger bare-metal framework (called
`anonlib` in comments), reduced to what CTIDH needs. Details on the port,
the memory changes, the constant-time measures, and the measured results
are in [crypto_nike/ctidh/README.md](crypto_nike/ctidh/README.md). The
measurement logs, the scripts that regenerate the paper's tables and
figures, and the validation steps (including the RV32 branch and address
audits and their classifications) are in [artifact/](artifact/README.md).

## Layout

| Path | Contents |
|------|----------|
| `crypto_nike/ctidh/` | the CTIDH sources, the assembly generator `gen_fp_rv32.py` and its output, the accelerator driver, `host/` (TIMECOP) |
| `crypto_nike/ctidh-{511,512,1024,2048}/` | per-set `api.h` and build options |
| `common/` | HAL, linker scripts and startup code for QEMU `virt`, ESP32-C3 and Dabao (Baochip-1x); RNG |
| `mk/` | per-platform toolchain and flashing rules |
| `test/` | `test_nike.c` (known-answer test), `bench_nike.c` (benchmark), `test_ctidh_fp.c` (field arithmetic), `test_rsa_phases.c` (ESP32-C3 accelerator phases) |
| `scripts/` | flashing and serial helpers for the ESP32-C3 and the Dabao |
| `artifact/` | measurement logs, derived data, table and figure scripts, validation steps (see [artifact/README.md](artifact/README.md)) |

## Building and running

### QEMU (RV32IMAC)

Needs `riscv64-unknown-elf-gcc` with picolibc and `qemu-system-riscv32`.
The [Dockerfile](Dockerfile) gives the Debian trixie environment
(GCC 14.2.0) used for the QEMU and Dabao numbers:

```bash
docker build -t ctidh-rv32 .
docker run --rm -v "$PWD":/w -w /w ctidh-rv32 make SCHEME=ctidh-511 run-test
```

```bash
make SCHEME=ctidh-511 run-test        # key exchange against the high-ctidh known answers
make SCHEME=ctidh-1024 run-bench      # key generation and shared secret
make run-all-nike                     # all four tests
make CTIDH_FP_SCHEME=ctidh-1024 QEMU_EXTRA="-icount shift=0" run-test-ctidh-fp
                                      # field operations vs. a reference; instruction counts
```

With `-icount shift=0`, one tick of `test_ctidh_fp` is 100 instructions.

### ESP32-C3

The paper's ESP32-C3 images were built with Espressif's
`riscv32-esp-elf` GCC 15.2.0 (`esp-15.2.0_20251204`, as installed by
ESP-IDF 6.0). Any newlib-nano RV32 toolchain works:

```bash
make PLATFORM=esp32c3 PREFIX=riscv32-esp-elf SCHEME=ctidh-1024 bench bin-bench
make PLATFORM=esp32c3 PREFIX=riscv32-esp-elf SCHEME=ctidh-1024 FLASH_PORT=/dev/ttyUSB0 flash-bench
./scripts/monitor.sh --reset /dev/ttyUSB0
```

The RSA accelerator is the default back end; `CTIDH_HWMUL=0` builds the
pure assembly. To paint the stack in the benchmark, as for the stack
measurements of the accelerated benchmark:

```bash
make PLATFORM=esp32c3 PREFIX=riscv32-esp-elf SCHEME=ctidh-2048 \
     NIKE_BENCH_CPPFLAGS="-DNBENCH=2 -DNIKE_BENCH_STACK_PAINT" bench bin-bench
```

`test_rsa_phases` drives the accelerator directly and times the phases of
one call (operand writes, start, polling, result read). It also checks
that software can run during the computation, that operand writes
during the computation are ignored, and the call with R mod p kept in Y.
It is built with `CTIDH_HWMUL=0`, so the software multiplication serves
as the reference:

```bash
make PLATFORM=esp32c3 PREFIX=riscv32-esp-elf CTIDH_HWMUL=0 \
     CTIDH_FP_SCHEME=ctidh-1024 test-rsa-phases
```

### Dabao (Baochip-1x)

Same toolchain as QEMU. `make PLATFORM=dabao ...` produces a signed
`.uf2` image; `run-test` and `run-bench` copy it to the `BAOCHIP` drive
and read the UART (see `mk/dabao.mk`, `scripts/run_dabao.py`).

```bash
make PLATFORM=dabao SCHEME=ctidh-1024 run-bench
```

## Build options

| Variable | Values | Default |
|----------|--------|---------|
| `PLATFORM` | `qemu`, `esp32c3`, `dabao` | `qemu` |
| `CTIDH_ASM` | `1` generated assembly, `0` portable C | `1` |
| `CTIDH_HWMUL` | `1` RSA accelerator (ESP32-C3), `0` assembly | `1` on the ESP32-C3 |
| `CTIDH_FP_KERNEL` | `opcache` (operand caching), `fios` (one limb per sweep); 32 and 64 limbs only | `fios` on the Dabao, else `opcache` |
| `CTIDH_STEPS` | `tunemults`, `costrv32`, `costc3hw`, `untuned` (√élu step tables) | `tunemults` |
| `NIKE_BENCH_CPPFLAGS` | extra flags for `bench_nike.c`, e.g. `-DNBENCH=4`, `-DNIKE_BENCH_STACK_PAINT` | empty |

On the Dabao, which executes from RRAM through an instruction cache, the
larger operand-caching kernels make key generation and shared-secret
derivation 2.6–4.1% slower, so it keeps the one-limb kernels. Both kernel variants are generated by
`gen_fp_rv32.py`:

```bash
cd crypto_nike/ctidh
python3 gen_fp_rv32.py p1024 asm > fp_rv32_p1024.S                             # operand caching
python3 gen_fp_rv32.py p1024 asm --mul=fios --sqred=pairs > fp_rv32_p1024_fios.S
```

## Constant-time check on the host

```bash
make -C crypto_nike/ctidh/host timecop SIZES="511 512" \
     VALGRIND="valgrind --suppressions=glibc-static.supp"
```

needs `gcc`, `valgrind` and a static libc (all in the Dockerfile). In
the Debian trixie container, memcheck flags the start-up code of the
statically linked glibc, before `main` and before any value is marked
secret; `glibc-static.supp` suppresses exactly that report. Without it,
the check still runs CTIDH to the end but fails on those two libc
reports.

## Licence

See [LICENSE](LICENSE).

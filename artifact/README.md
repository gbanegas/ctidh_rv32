# Measurement data and validation scripts

This folder holds the raw measurement logs, the derived CSV files, and the
scripts behind the tables, figures and validation results of the paper
*Small Cove, Steady Tide: CTIDH on 32-bit RISC-V Microcontrollers*. Place it
at the root of the ctidh-rv32 repository: the validation scripts take the
CTIDH sources from the folder above this one (override with `REPO=...`).

## Layout

- `data/raw/`: logs as captured from QEMU, the boards and the host, one
  folder per measurement campaign:
  - ESP32-C3: `c3-*`;
  - Baochip-1x: `dabao`, `dabao-opcache`;
  - nRF52840 CryptoCell-310: `nrf52840`;
  - ESP32-C6: `c6`;
  - TIMECOP: `timecop`;
  - host actions with random keys (operation counts): `host-actions`.

  `scripts/raw_to_csv.py` and `scripts/mktables.py` name the folder that
  each table is read from; some folders, such as `c3-act-buggy`, hold
  earlier runs that no table uses.
- `data/*.csv`: values extracted from the logs (`scripts/raw_to_csv.py`).
- `data/rv32_branch_classification.tsv`: the classification by hand of
  every conditional-branch source line that `04_rv32_static.sh` lists
  (QEMU and ESP32-C3 builds, all four parameter sets).
- `data/rv32_address_audit.tsv`: the classification by hand of every
  source line with a load or store whose address may be computed, as
  listed by `15_rv32_address_audit.sh`.
- `data/stack_intermediate.csv`: the three intermediate rows of Table 5,
  recorded during development; their raw logs were not kept.
- `scripts/`:
  - `mktables.py DATA OUT` writes the LaTeX tables, and
    `mkfigures.py DATA OUT` the figures. Tables 1--3, 5, 6 and 8--15
    are generated; Tables 4 and 7 are text in the paper.
    Table 8 and Tables 12 and 14 are read from the raw logs
    (`c3-ct-fullrange`, `c3-gcc15-opcache/stackp-hw-*`, `dabao` and
    `dabao-opcache`).
  - `ct_stats.py` computes the per-class statistics of the accelerator
    timing, and `ct_table.py` the rows of Table 8 from
    `data/raw/c3-ct-fullrange/ct-hw-{511,1024,2048}.log` (operands
    drawn uniformly from [0, p); the `fp-asm-*` logs there give the
    assembly cycle counts in Section 5.2).
  - `rv32_mem_audit.py OBJDUMP ELF SRC` lists the loads and stores of
    the CTIDH code whose address may be computed.
  - `host_actions.py LOG...` summarises the host actions (mean
    multiplications, coefficient of variation, largest action).
  - `ct_actions.py LOG...` computes the fixed-key vs random-key
    whole-action comparison, with Welch's t and Welch 95% intervals.
- `validation/`: the numbered steps that produce the logs.
  - Reference outputs and field checks: `01_kat.sh`, `02_field_diff.sh`.
  - Host TIMECOP runs: `03_timecop.sh`.
  - RV32 branch and division audit: `04_rv32_static.sh`; it fails on a
    branch line missing from `data/rv32_branch_classification.tsv`.
  - RV32 address audit: `15_rv32_address_audit.sh`, with a self-test
    (`address_audit_selftest.c`); it fails on a flagged line missing from
    `data/rv32_address_audit.tsv`.
  - Host actions: `14_host_actions.sh`.
  - Stack profiling: `06_stack_profile.sh`.
  - Board runs: `07_c3_board.sh`, `11_dabao_board.sh`,
    `13_c3_nike_bench.sh`.
  - ESP32-C3 build comparison: `12_c3_build_diff.sh`.
  - Ablation: `08_ablation.sh`.
  - Step-size tuning: `tune/`.
  - CPI micro-kernels: `pipeline/`.

## Requirements

- QEMU (`qemu-system-riscv32`) and a `riscv64-unknown-elf` GCC 14.2.0
  toolchain with picolibc.
- For the ESP32-C3: Espressif's `riscv32-esp-elf` GCC 15.2.0 (the
  default `C3_PREFIX`) and `esptool`.
- Valgrind for TIMECOP.
- Python 3 with SciPy and matplotlib.
- For the board scripts, the board itself and its flashing tools.
- The CryptoCell experiment needs Nordic's `nrf_cc310` 0.9.13 library from
  the nRF5 SDK 17, which is not redistributed here.

## Provenance

`SOURCES.sha256` lists the SHA-256 of every file of the CTIDH source tree
used for the measurements and audits added in round 4 (Table 8, the host
actions, and both RV32 audits); run `sha256sum -c artifact/SOURCES.sha256`
in the repository root. `IMAGES.sha256` lists the images flashed for
`data/raw/c3-ct-fullrange`. The line numbers in the two classification
files refer to this source tree.

# Snapshot provenance

This standalone artifact was extracted from pqriscv branch `ctidh` at
commit `b379445` (`paper: address review; whole-action timing test and
build diff`). The build entry point, README, Dockerfile, and bundled
license texts were adapted for this repository. CTIDH implementation,
platform support, validation scripts, and measurement data are copies
of the tracked source at that commit. The manuscript source and PDF
are intentionally omitted. Uncommitted working-tree edits,
local build products, downloaded references, and temporary files were
not copied.

To compare implementations, inspect the CTIDH directories and
`common/` against that pqriscv commit. The validation data under `artifact/` are a reproducibility snapshot,
not an assertion that every outstanding experiment is complete.

Commit `11123e5` moved the measurement data, scripts and validation steps
into `artifact/` and added the round-4 material (see `artifact/README.md`,
section Provenance). Its CTIDH sources differ from `677d556`, the commit
used for the performance measurements, only in public-key validation
(`crypto_nike/ctidh/validate.c`) and in `test/test_nike.c` and
`test/test_ctidh_fp.c`.

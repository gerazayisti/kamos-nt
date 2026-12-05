# Status: Build and tooling

Owner: A02

Wave 1 is closed with approval and reservations; see
[`gate-wave1.md`](../reports/gate-wave1.md). The default build is the real kernel.

| Feature | Status | Evidence |
|---|---|---|
| Real kernel build (C11, NASM, x86_64-elf cross GCC) | Tested (QEMU) | `docs/testing/evidence.md`: A10 replayed all four debug/release and qemu64/max build-and-boot cells; 42 tests pass in each |
| `make iso`, `make test` | Tested (QEMU) | QEMU TCG, qemu64 and max, debug and release; Wave 1 gate. The 1% timer criterion remains open; current TCG band is 0.98 to 1.02 |
| x86_64-elf cross toolchain (GCC 16.2.0, binutils 2.47, no-red-zone multilib) | Built | `toolchain/versions.txt`; `docs/testing/evidence.md` |
| Reproducible `kernel.elf` and ISO | Tested (host) | A10 replayed debug and release reproducible builds in a clean clone; `docs/testing/evidence.md` |
| CI workflow and pinned actions | Implemented | GitHub run 41249667288 reported 16/16 jobs green in [`gate-wave1.md`](../reports/gate-wave1.md); A10 replayed the CI scripts locally but could not independently replay GitHub-only evidence |
| Placeholder kernel | Implemented (test fixture only) | Built explicitly by placeholder/self-test targets; it is not the default kernel |
| Dependabot major-version updates | Open | Three PRs await a founder/A01 decision; see `docs/coordination/BOARD.md` |

<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Wave 2 bootstrap checks

Run from a clean Linux checkout. Record `git rev-parse HEAD`, host type (including
whether it is WSL2), compiler versions and the QEMU version in the
[evidence log](evidence.md). Use the pinned compiler for acceptance. A build with
`CROSS=` is diagnostic only.

## W2-O10: timer EOI test switch

This is the symbol check requested by the [Wave 1 gate](../reports/gate-wave1.md#closure-2026-11-01).
Wave 1's existing O10 still refers to boot input validation.

1. Run `make toolchain-check` and `make test-host`. Build `make KAMOS_DEBUG=1 all iso`
   and `make KAMOS_DEBUG=0 all iso`. Both builds must retain the test.
2. Build the negative control in a separate directory:
   `make BUILD=build/no-seam KAMOS_DEBUG=0 KAMOS_KTEST=0 all`.
3. Inspect each unstripped image separately with `nm --defined-only` (or the
   corresponding cross `nm`). Require a successful command and check the exact
   symbol names, not substrings:
   - `MmInitializeKernel` and `KiPml4` must be present in all three, ruling out
     an empty symbol table or the placeholder.
   - `HalpTestHoldTimerEoi` must be defined once in `build/debug/kernel.elf`
     and `build/release/kernel.elf`, and absent from `build/no-seam/kernel.elf`.
   - `pic spurious7_irq0_in_service` must pass in both normal test profiles.

Disabling this one switch does not produce a production kernel. A future production
image must additionally exclude the test runner and the IRQ 0 test branch.

## Guest and host verdicts

For each of `debug` and `release`, run `tests/hal/run-scenarios.sh <profile> <cpu>`
once with `qemu64` and once with `max`. No scenario argument means **all** manifests.
Archive `build/<profile>/scenario-*` before repeating a run: the same CPU and
profile reuse filenames. `all lock-rank` is a useful subset, not the full run.

- Require the `MM ready` line and all six `mm` cases in the `all` manifest.
  `translate_image` checks the original boot root and read-only NX aliases.
  `live_mapping` writes through a new mapping, reads via the direct map and walks
  CR3 after protection and removal. `live_faults` then requires a refused write
  (`#PF` error `0x3`) and a refused read after unmap (`#PF` error `0x0`) at
  `0xffffa0ffffffe000`, with the original data unchanged. These are not tests of
  replacing the boot root.
- Require `pic spurious7_irq0_in_service`: ISR0 set before the spurious IRQ,
  unchanged across it, and clear after cleanup, then a later tick.
- Require `ke nested_spinlocks`: saved levels `PASSIVE` then `DISPATCH`, current
  level `DISPATCH` after each acquire and after releasing rank 70, `PASSIVE`
  after releasing rank 60, IF still set, and a pending dispatch only on the outer
  release.
- The `lock-rank` boot must give an assertion from `ke_lock.c` and QEMU exit 37
  in debug; the release control must reach `scenario fell_through` and exit 33.
- For `all`, require QEMU exit 33 **and** a passing host verdict. `make test`
  alone does not apply the timestamped manifest. Preserve guest counts, the
  failed assertion if any, and both timer spans even if the guest reports success.
  The TCG interval is 0.98–1.02; hardware accuracy remains a separate criterion.

For a timing failure, also boot the existing standalone PIT probe from
`tests/framework/probes/timer-noise/boot.asm` with the same QEMU machine and CPU.
It counts 1,000 interrupts without the kernel. Record concurrent build load.
A slow probe can establish that the symptom occurs without the kernel; it cannot
prove the kernel clock correct or explain a separate interrupt assertion.

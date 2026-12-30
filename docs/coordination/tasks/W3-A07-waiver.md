<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# W3-A07: dated founder sequencing waiver (G-W2 remains open)

Date recorded: 2026-12-30. Role: A01 Lead Architect (recording an explicit
separate founder sequencing waiver). This waiver authorizes **implementation
start** for `W3-A07` (`ntoskrnl/ps/`, `arch/x86_64/syscall/`,
`sdk/syscalls/table.def`, `tests/ps/`, and coordinated minimal `hal/`,
`arch/x86_64/`, `ntoskrnl/ke/`, and `Makefile` plumbing per conditions C4, C7,
and C8) only. It is **not** a Wave 2 or Wave 3 gate closure, **not** an A10
replay, and **not** a retroactive edit of
[`W3-A07-process-syscall.md`](../methodology/W3-A07-process-syscall.md) or the
original decision / C1 text in
[`W3-A07-process-syscall-review.md`](../methodology/W3-A07-process-syscall-review.md).
History was not rewritten. No approval was backdated.

## Waiver

On 2026-12-30, after `W3-A06` merged (PR #38–#42), the founder granted an
explicit **separate** dated sequencing waiver authorizing `W3-A07`
(`ntoskrnl/ps/`, `arch/x86_64/syscall/`, `sdk/syscalls/table.def`, `tests/ps/`,
and coordinated minimal `hal/`/`arch/x86_64/`/`ntoskrnl/ke/`/`Makefile` plumbing
per C4/C7/C8) to begin while `G-W2` remains **open and unsigned**:

> "oui pour la dérogation datée séparée"

(Recorded in direct response to asking whether to grant a separate dated
sequencing waiver for `W3-A07` while keeping `G-W2` open and unsigned.)

This clears condition **C1** of
[`W3-A07-process-syscall-review.md`](../methodology/W3-A07-process-syscall-review.md)
for `W3-A07` only. This waiver must merge on `main` before any `ntoskrnl/ps/`
or `arch/x86_64/syscall/` code commit is merged. It is distinct from the prior
[`W3-A06` waiver](W3-A06-waiver.md), which explicitly did not authorize
`W3-A07`.

## Verified baseline snapshot

All GitHub Actions results below are **CI only (Linux GitHub runners, QEMU
TCG / host GCC)** — not WSL2, not KVM, and not physical hardware.

- **`main` HEAD:** `92627404de8dd247bcd2bac0990af116932f81d4` (`9262740`,
  PR #42 merge) — PR #42 `CI` run
  [`52751662704`](https://github.com/gerazayisti/kamos-nt/actions/runs/52751662704)
  (head `e8b590113f51b86dec33d5b209dd9c218b8bf3eb`): **16 of 16** jobs `success`
  (CI only, Linux). Post-merge `main` push `CI` run
  [`52752047735`](https://github.com/gerazayisti/kamos-nt/actions/runs/52752047735)
  on `9262740` was **`in_progress`** when checked (`createdAt`
  `2026-12-30T12:41:02Z`, `updatedAt` `2026-12-30T12:41:41Z`; success not
  claimed).
- **Superseded `main` push CI:** PR #41 merge push `CI` run
  [`52750440097`](https://github.com/gerazayisti/kamos-nt/actions/runs/52750440097)
  on `53a15428f6d8669779fa4622b183bb12f96c6895` (`53a1542`): completed with
  conclusion **`cancelled`** (`updatedAt` `2026-12-30T12:41:18Z`, after PR #42
  merged at `2026-12-30T12:41:02Z`).
- **Latest completed green `main` push CI runs:**
  [`52749256546`](https://github.com/gerazayisti/kamos-nt/actions/runs/52749256546)
  on `a0e11fdf288401fed7f0b104186e0d1310bd2d0c` (`a0e11fd`, PR #40): **16 of
  16** jobs `success`; and
  [`52748125844`](https://github.com/gerazayisti/kamos-nt/actions/runs/52748125844)
  on `46adb6f5eae89ff57bb2b533fe1f877117c0a5ef` (`46adb6f`, PR #39): **16 of
  16** jobs `success` (both CI only, Linux).
- **`W3-A06` merged (Phase 5):** PR #38 (`f3d566b`, waiver), PR #39 (`46adb6f`,
  core), PR #40 (`a0e11fd`, C8 mutation harness), PR #41 (`53a1542`, QEMU `ob`
  suite — PR CI
  [`52748629083`](https://github.com/gerazayisti/kamos-nt/actions/runs/52748629083)
  **16 of 16** `success`, **64/64** tests across 4 cells), and PR #42
  (`9262740`, evidence sync). `SeAccessCheck` remains explicitly **`Stubbed`**
  (Phase 7). See [`docs/testing/evidence.md`](../../testing/evidence.md).
- **`RFC-0003` merged (clears C3):**
  [`RFC-0003`](../../rfc/RFC-0003-kernel-space-lock-rank.md) merged on `main`
  at `f0f8ec276908e16f1391b0f5d7f7e79838fb12d3` (`f0f8ec2`, PR #31), with
  cleanup and `mm mutex_pool_rank` merged at
  `6632578ea2db547c789d4aaabe8a78bc4da1f99c` (`6632578`, PR #36).
- **`W3-A07` C2 ADR amendments merged:** PR #32 merged at
  `a1c2e8854bfe00d720abbc7092fc0dd23282d1ea` (`a1c2e88`), amending
  [`ADR-0006`](../../adr/0006-syscall-abi.md) (`IA32_FMASK = 0x44700ull` and
  non-canonical `rcx` rejection),
  [`ADR-0013`](../../adr/0013-page-fault-policy.md) (expanded rule 3 for
  synchronous ring-3 fatal faults), and
  [`threat-model.md`](../../security/threat-model.md) (B2 FPU/SIMD deferral).
- **Mutation checks:** `Mutation checks` workflow run
  [`52749258329`](https://github.com/gerazayisti/kamos-nt/actions/runs/52749258329)
  on `a0e11fd` (`workflow_dispatch`, `debug`/`qemu64` for KE and HAL; host GCC
  ASan/UBSan for MM and OB): **4 of 4** jobs `success` — **19/19 `KILLED`**
  (5/5 OB C8 + 8/8 MM + 4/4 KE C7 + 2/2 HAL C8; CI only, Linux TCG / host GCC;
  `release` and `max` were not dispatched for KE/HAL).
- **Wave 2 gate preparation:**
  [`docs/reports/gate-wave2-prep.md`](../../reports/gate-wave2-prep.md) exists
  as an **unsigned draft** (no A01/founder or A10 signatures recorded).

## Conditions resolved / carried forward from W3-A07-process-syscall-review.md

- **C1 (cleared by this waiver for `W3-A07` only):** Implementation in
  `ntoskrnl/ps/`, `arch/x86_64/syscall/`, `sdk/syscalls/table.def`,
  `tests/ps/`, and coordinated minimal `hal/`/`arch/x86_64/`/`ntoskrnl/ke/`/
  `Makefile` plumbing (per C4/C7/C8) may start while `G-W2` remains open and
  unsigned.
- **C2 (ADR amendments merged; header freeze unchanged):** PR #32 (`a1c2e88`)
  amended ADR-0006, ADR-0013, and `threat-model.md` B2. `sdk/include/kamos/ps.h`
  and `sdk/include/kamos/status.h` remain **frozen** (use
  `STATUS_NOT_IMPLEMENTED` / `STATUS_INVALID_PARAMETER`; do not add
  `STATUS_INVALID_SYSTEM_SERVICE` without live `[MS-ERREF]` 2.3.1 verification
  and a `provenance.md` entry).
- **C3 (satisfied on `main`):** `RFC-0003` (PR #31 `f0f8ec2`, cleanup PR #36
  `6632578`) is merged on `main`, removing `LockSlots[]` and promoting
  `KernelSpace.Lock` to rank 40.
- **C4–C9 (unchanged, still required):** Conditional `swapgs` / IST safety /
  `TSS.RSP0` & `KernelSyscallRsp` switching (C4); `IA32_FMASK = 0x44700ull`,
  non-canonical `rcx` rejection, and GPR scrubbing (C5); single-fetch user copy
  and strict W^X ELF64/ustar validation (C6); deferred `PASSIVE_LEVEL`
  termination for ring-3 faults (C7); `KAMOS_KTEST`-gated test syscalls in
  `sdk/syscalls/table.def`, `tests/ps/user/` excluded from `KSRC_DIRS`, and
  GPR-only user execution with `CR4.OSFXSR = 0` and `CR0.EM`/`CR0.TS` set (C8);
  host ASan/UBSan tests, pinned-compiler QEMU CI on `qemu64` and `max`
  (`debug`/`release`), `tests/ps/mutation-check.sh` killing M1–M6, and no
  `Tested (QEMU)` label before independent A10 replay (C9).

## What this waiver is NOT

- **NOT** a `G-W2` signature or closure — the Wave 2 gate stays **OPEN** and
  unsigned.
- **NOT** a `G-W3` signature or closure.
- **NOT** a substitute for independent local A10 WSL2/hardware replay
  (`W2-14`..`W2-19`, `RFC-0003`, `W2-18`, `W3-A06` remain CI-only on Linux until
  replayed).
- **NOT** a close of `M-HW` (1 % timer band on KVM/hardware) or `D08` (legal
  review).
- **NOT** authorization to modify `sdk/include/kamos/ps.h` or
  `sdk/include/kamos/status.h` (C2 frozen; no `STATUS_INVALID_SYSTEM_SERVICE`
  without a live `[MS-ERREF]` 2.3.1 check and a `provenance.md` entry).
- **NOT** authorization to claim real ACL enforcement (`SeAccessCheck` stays
  `Stubbed` until Phase 7) or FPU/SIMD context switching (GPR-only Phase 6;
  Phase 10 for `fxsave`/`fxrstor`).

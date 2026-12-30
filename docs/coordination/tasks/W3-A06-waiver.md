<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# W3-A06: dated founder sequencing waiver (G-W2 remains open)

Date recorded: 2026-12-30. Role: A01 Lead Architect (recording an explicit
founder sequencing waiver). This waiver authorizes **implementation start** for
`W3-A06` (`ntoskrnl/ob/` and `ntoskrnl/se/`) only. It is **not** a Wave 2 gate
closure, **not** an A10 replay, and **not** a retroactive edit of
[`W3-A06-objects.md`](../methodology/W3-A06-objects.md) or the original C1
text in [`W3-A06-objects-review.md`](../methodology/W3-A06-objects-review.md).
History was not rewritten. No approval was backdated.

## Waiver

On 2026-12-30, the founder granted an explicit dated sequencing waiver
authorizing `W3-A06` (`ntoskrnl/ob/`, `ntoskrnl/se/`) implementation to begin
while `G-W2` remains **open and unsigned**:

> "Accorder une dérogation datée de séquencement (G-W2 reste ouverte) et lancer W3-A06 (ntoskrnl/ob/, ntoskrnl/se/) par sous-agents"

This clears condition **C1** of
[`W3-A06-objects-review.md`](../methodology/W3-A06-objects-review.md) for
`W3-A06` (`ntoskrnl/ob/` and `ntoskrnl/se/`) only. This waiver must merge on
`main` before any `ntoskrnl/ob/` or `ntoskrnl/se/` code commit is merged.

## Verified baseline snapshot

All GitHub Actions results below are **CI only (Linux GitHub runners, QEMU
TCG)** — not WSL2, not KVM, and not physical hardware.

- **`main` HEAD:** `c1bb68b039ea2e2bd063a4454c2606ae1640d896` (`c1bb68b`,
  PR #37) — GitHub Actions `CI` run
  [`52728261896`](https://github.com/gerazayisti/kamos-nt/actions/runs/52728261896):
  **16 of 16** jobs `success` (CI only, Linux TCG).
- **Mutation checks:** `Mutation checks` workflow run
  [`52726436474`](https://github.com/gerazayisti/kamos-nt/actions/runs/52726436474)
  on `658b1cacf4814409a922e5dc83a0d82b851a757d` (`658b1ca`, `debug`/`qemu64`
  for KE/HAL): **3 of 3** jobs `success` — **8/8 MM** (host ASan/UBSan) +
  **4/4 KE C7** + **2/2 HAL W2-18 C8** `KILLED` (CI only, Linux TCG; `release`
  and `max` were not dispatched).
- **Wave 2 gate preparation:**
  [`docs/reports/gate-wave2-prep.md`](../../reports/gate-wave2-prep.md) exists
  as an **unsigned draft** (no A01/founder or A10 signatures recorded).

## Conditions resolved / carried forward from W3-A06-objects-review.md

- **C1 (cleared by this waiver for `W3-A06` only):** Implementation in
  `ntoskrnl/ob/` and `ntoskrnl/se/` may start while `G-W2` remains open and
  unsigned.
- **C6 (case-folding scope settled):** Namespace case folding is settled to
  **ASCII-only (`'A'..'Z'` -> `'a'..'z'`) for Phase 5 Slice 1**, with
  case-preserving UTF-16 storage and no Latin-1 or full Unicode collation yet.
  This limit must be recorded in `docs/status/ob.md` when implemented. All
  other C6 rules (existing `sdk/include/kamos/status.h` constants and path
  validation) remain in force.
- **C7 (satisfied on `main`):** [`RFC-0003`](../../rfc/RFC-0003-kernel-space-lock-rank.md)
  is already merged on `main` at `f0f8ec2` (PR #31, `KernelSpace.Lock`
  promoted to rank 40 and `mm_hw_kernel.c` `LockSlots[]` replaced by static
  spinlock records plus embedded per-space `KMUTEX`), with cleanup and
  `mm mutex_pool_rank` merged at `6632578` (PR #36).
- **C2–C5 and C8 (unchanged, still required):** `ULONG64 Gen` and matching
  `ULONG HandleCount` (C2); `ObDuplicateHandle` / `ObInheritHandles` /
  cross-rank lock rules (C3); `SeAccessCheck` explicitly `Stubbed` and
  non-NULL `SECURITY_DESCRIPTOR` rejected with `STATUS_NOT_IMPLEMENTED` (C4);
  exact-once deferred delete via embedded `KWORK_ITEM` at `PASSIVE_LEVEL` (C5);
  host ASan/UBSan tests, pinned-compiler QEMU CI, `tests/ob/mutation-check.sh`,
  and no `Tested (QEMU)` label before independent A10 replay (C8).

## What this waiver is NOT

- **NOT** a `G-W2` signature or closure — the Wave 2 gate stays **OPEN** and
  unsigned.
- **NOT** a substitute for independent local A10 WSL2/hardware replay
  (`W2-14`..`W2-19`, `RFC-0003`, and `W2-18` remain CI-only on Linux until
  replayed).
- **NOT** a close of `M-HW` (1 % timer band on KVM/hardware) or `D08` (legal
  review).
- **NOT** authorization to modify `sdk/include/kamos/ob.h`,
  `sdk/include/kamos/se.h`, or `sdk/include/kamos/status.h`.
- **NOT** authorization to start `W3-A07` (`ntoskrnl/ps/`,
  `arch/x86_64/syscall/`) — `W3-A07` C1 remains blocked until `W3-A06`
  completes and either `G-W2` closes or a separate dated founder sequencing
  waiver is granted.

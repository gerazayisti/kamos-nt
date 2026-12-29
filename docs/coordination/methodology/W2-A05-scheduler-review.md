<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# A01 review of the W2-19 scheduler methodology

Date: 2026-12-29. Note reviewed: `W2-A05-scheduler.md` on
`agent/a05/p4-w2-19-sched-method` at `83544fe` (CI run
`52567949287`: 16/16 checks green). Base tree: `cursor/w2-15-stacks-method-c354`
at `e673757`. This decision is dated today. It is not backdated. The note
itself is not rewritten.

**Decision: Methodology accepted, with conditions.**

The note is methodology only. It answers the eight required sections in order,
preserves `sdk/include/kamos/ke.h` signatures and lock ranks, keeps trap entry
and the PIT timer ISR decoupled from context switching (ADR-0009, RFC-0001),
uses `HalQueryMonotonicTime()` instead of tick counts (RFC-0002), addresses
Wave 1 gate reservation 6 (bounding self-requeueing DPCs), and cites only
sources allowed by ADR-0012.

Acceptance of the note is **not** permission to write scheduler, thread, wait,
DPC, or work-item kernel code. `W2-A01.md` still requires W2-09 through W2-13
to close before any new kernel code. W2-11 stays **hold merge** on PR #9.

## Conditions that bind later work

- C1. No scheduler kernel code until W2-09, W2-10 (pinned compiler), W2-11,
  W2-12 and W2-13 close, **and** W2-14 (IRQL handover), W2-15 (kernel stacks),
  and W2-17 (`NonPagedPool` at `DISPATCH_LEVEL`) have landed.
- C2. Document and test invalid inputs to `KeWaitForSingleObject` (`Object == NULL`,
  invalid `DISPATCHER_TYPE`, negative `Timeout100ns`) and negative
  `KeDelayExecutionThread` intervals without changing `ke.h` signatures.
- C3. **DPC drain bound vs `HalpDeliverSoftwareInterrupts` loop:**
  `hal/irql.c` loops `while ((cpu->Pending & HALP_PENDING_DISPATCH) != 0)`.
  After hitting `KE_DPC_DRAIN_LIMIT`, the A05 dispatch handler must **not**
  immediately re-set `HALP_PENDING_DISPATCH` inside that same pass (which
  would spin at `DISPATCH_LEVEL` and defeat the bound). Leave remaining DPCs
  queued and resume draining on the next timer tick or explicit yield, with
  zero dropped DPCs and documented fairness behaviour.
- C4. Replace `ke_lock.c`'s static debug `Held[16]` / `Depth` with per-`KTHREAD`
  state before enabling preemption, including `KeAcquireInterruptSpinLock` /
  `KeReleaseInterruptSpinLock`. Thread 0 must start with depth 0.
- C5. Run `sched lifecycle_10k` in its own dedicated manifest with an explicit
  timeout so `tests/hal/all.manifest` and its `0.98–1.02` TCG timer band stay
  unchanged. Sample frame-database and pool counts **after** the reaper worker
  finishes draining all terminated threads.
- C6. Do not invoke mutex-backed MM paths from `DISPATCH_LEVEL`; the W2-17 C2
  `lock-order.md` amendment must precede any pool-dispatch implementation.
- C7. Before claiming `Tested (QEMU)`, A10 replays the section 5 table from a
  clean checkout with mutation checks (at minimum: removing the DPC cap,
  restoring a global shared `Held[]`/`Depth`, and skipping deferred stack reap).

## What was checked

- Commit `83544fe` changes documentation only (`W2-A05-scheduler.md`,
  `BOARD.md`, and inbox notes for A01, A03, A04, A10).
- `ntoskrnl/ke/` contains only `ke_lock.c`; `arch/x86_64/context/` does not
  exist; no `KeCreateThread`, `KeWaitForSingleObject`, `KeInsertQueueDpc`, or
  `KeQueueWorkItem` definition exists yet.
- `hal/irql.c` lines 74–80 confirm the `while (Pending & HALP_PENDING_DISPATCH)`
  loop that drives condition C3.
- All symbols referenced in section 1 match `sdk/include/kamos/ke.h` and
  `sdk/include/kamos/mm.h`.
- CI run `52567949287` on `83544fe` reported 16/16 jobs successful.

## Note on branch ancestry

While this review was prepared, `cursor/w2-15-stacks-method-c354` (PR #13) was
rebased onto `4ba637f` (the merge of PR #10 into PR #9's branch) and now sits
at `e89a578`. History on `agent/a05/p4-w2-19-sched-method` was not rewritten;
PR #14 remains stacked on `e673757` and must be reconciled before any eventual
merge.

## Limits of this decision

- Not a Wave 2 gate.
- Not a merge recommendation or authorization.
- Not authorization to write scheduler, DPC, work-item, or context-switch code.
- Not WSL2 or pinned-compiler verification for `W2-19`.
- Does not lift `W2-11` (**hold merge** on PR #9) or close the 1 % timer
  criterion (`M-HW`).

## Addendum, 2026-12-29: restack after the founder merge

The decision above is unchanged and is not backdated. After that review,
the founder recorded a one-time sequencing waiver and merged PR #9 into
`main` at `536a386`. `agent/a05/p4-w2-19-sched-method` was then restacked
onto `cursor/w2-15-stacks-method-c354`. Scheduler kernel code stays blocked
until W2-09, the pinned-compiler W2-10 replay, and W2-13 close, and until
W2-14, W2-15 and W2-17 land. The 1 % timer criterion stays open.

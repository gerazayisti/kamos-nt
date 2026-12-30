<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# A01 review of the W2-14 IRQL handover methodology

Date: 2026-12-29. Note reviewed: `W2-A05-irql.md` on
`cursor/w2-14-irql-method-c354`. Base tree: `cursor/wave2-linux-tests-c354`
at `cb01930`. This decision is dated today. It is not backdated to the note
date 2026-12-28. The note itself is not rewritten.

**Decision: Methodology accepted.**

The note is methodology only. It answers the eight required sections, keeps
the public IRQL ABI, leaves `KiTrapDispatch` as a direct `HALP_CPU.Irql`
write, and cites only sources allowed by ADR-0012. The three functions
`KeGetCurrentIrql`, `KeRaiseIrql` and `KeLowerIrql` still live in
`hal/irql.c`. The debug manifests still name `hal/irql.c` in the
`ASSERT FAILED` line.

Acceptance of the note is not permission to write IRQL implementation code.
`W2-A01.md` still requires W2-09 through W2-13 to close before any new
kernel code. W2-09, the pinned-compiler replay, and the W2-11 hold remain
open.

## What was checked

- The W2-14 commit changes only the methodology note and the board row.
- `hal/irql.c` still defines the three `Ke*` functions.
- `tests/hal/irql-raise-down-debug.manifest`,
  `irql-lower-up-debug.manifest` and `irql-lower-section-debug.manifest`
  match `hal/irql.c`.
- `arch/x86_64/interrupts/exception.c` writes and restores `cpu->Irql`
  directly and does not call `KeRaiseIrql` or `KeLowerIrql`.
- `sdk/include/kamos/irql.h` keeps the current names, types and level
  values.

## Limits of this decision

- Not a Wave 2 gate.
- Not a merge recommendation.
- Not W2-01 acceptance.
- Not WSL2 or pinned-compiler verification.
- Not authorization to move the IRQL functions, retarget the debug
  manifests, or edit `irql.h`.
- W2-15 through W2-17 may now write methodology notes. They still write no
  kernel code.

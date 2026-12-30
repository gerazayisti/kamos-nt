<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# A01 review of the W2-16 user-copy methodology

Date: 2026-12-29. Note reviewed: `W2-A04-usercopy.md` on
`cursor/w2-15-stacks-method-c354` at `588eb48`. This decision is dated
today. It is not backdated. The note itself is not rewritten.

**Decision: Methodology accepted, with conditions.**

The note is methodology only. It answers the eight required sections, keeps
the public `mm.h` copy contract, follows the live two-qword exact-`RIP`
`.kfixup` table, and cites only sources allowed by ADR-0012.
`MmCopyFromUser` and `MmCopyToUser` remain declared and unimplemented.
The mapped-copy and unmapped-recovery oracles are independent of the copy
routines' own success flags.

Acceptance of the note is not permission to write user-copy implementation
code. `W2-A01.md` still requires W2-09 through W2-13 to close before any
new kernel code.

One finding in the independent draft is not adopted: W2-14 is already
**Methodology accepted** on this branch. That sequencing dependency is met
for a methodology note. It is not met for kernel code.

## Conditions that bind later work

- C1. No user-copy kernel code until W2-09, W2-10 (pinned compiler),
  W2-11, W2-12 and W2-13 close.
- C2. Before the first implementation commit, A01 records whether a static
  fixup also requires `CR2` in the user range. Today
  `KiExceptionDispatch` matches only `Tf->Rip`. This review does not pick
  that policy.
- C3. Before claiming `Tested (QEMU)`, run the new `mm user_copy` cases on
  debug/release × qemu64/max, so SMAP on `max` is exercised.
- C4. Before claiming the slice `Implemented`, reconcile `memory.md`
  section 6 with the live two-qword exact-`RIP` table by a dated addendum
  or an A01 architecture edit. Do not change `.kfixup` to ranges without
  an ADR-0013 amendment.
- C5. The copy routines call `MiIsUserRange` before touching user memory.
  Lookup stays in A03. New `.kfixup` entries stay in A04 objects.

## What was checked

- `588eb48` adds documentation only.
- `mm.h` lines 76–81 declare the two functions. `mm_api.c` lines 6–8 say
  they are not here yet.
- `fixup.h`, `interrupts.md` and `exception.c` use two qwords and an exact
  `RIP` match. `memory.md` section 6 still describes three words and a
  range.
- `exception.c` lines 99–104 apply a static fixup for vector 14 at
  `PASSIVE_LEVEL` and do not check `CR2`.
- Host `test_user_range_check` already covers the range rule.

## Limits of this decision

- Not a Wave 2 gate.
- Not a merge recommendation.
- Not W2-01 acceptance.
- Not WSL2 or pinned-compiler verification.
- Not authorization to implement `MmCopyFromUser` or `MmCopyToUser`.
- Not a `CR2` policy decision and not an ADR-0013 amendment.

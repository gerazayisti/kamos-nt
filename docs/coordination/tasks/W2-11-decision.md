<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# W2-11: A01 decision on W2-01 sequencing

Date recorded: 2026-12-29. Role: A01 ARCH. This is a sequencing decision for
merge. It is not a Wave 2 gate, not an A10 replay, and not methodology
acceptance of the original W2-A03, W2-A04 or W2-A05 notes. History was not
rewritten. No approval was backdated.

## Decision

**Hold merge.**

Do not grant a sequencing exception for the current slice. Do not open a
successor branch now to re-land the same notes and code. PR #9
(`cursor/wave2-mm-kernel-c354`) and PR #10 (`cursor/wave2-linux-tests-c354`)
stay unmerged.

## Why hold

`docs/coordination/methodology/README.md` requires A01 to record
`Methodology accepted` or `Methodology rejected` before a branch whose first
code commit predates that acceptance can merge.

`334b1f4` (2026-12-28) is still an ancestor of both Wave 2 branches. Its
parent is Wave 1 `main` at `c0a8dbd`. That commit added the first Wave 2
methodology notes and the first Wave 2 kernel code together. No earlier
notes-only commit exists. No later commit records `Methodology accepted` for
those original notes. The A01 text in `W2-A01.md` remains a technical review,
not prior approval.

W2-06 through W2-08 later followed notes, then a recorded acceptance, then
code. That later sequence does not repair W2-01.

An exception is a founder decision still listed in `W2-plan.md`. A01 does not
treat this hold as that waiver. A successor that only recopies the existing
notes would restore commit order without showing that the notes constrained
the design. That work should not start while W2-09 and the pinned-compiler
replay remain open.

## Recheck, 2026-12-29

- `334b1f4` is an ancestor of `cursor/wave2-mm-kernel-c354` at `bab3d90` and
  of `cursor/wave2-linux-tests-c354` at `a5e4bd3`.
- CI is green on those heads. CI does not cure the sequencing defect.
- Founder WSL2 checks, pinned-compiler W2-O10, and peer review are still
  open. Merge would stay held even if sequencing were later waived.

## What this decision is not

- Not `Methodology accepted` for W2-01.
- Not permission to merge.
- Not permission to write W2-14 IRQL code.
- Not a close of the 1 % timer criterion.

## Addendum, 2026-12-29: explicit founder sequencing waiver

The original A01 **hold merge** decision above stands unedited and is not
backdated. History is not rewritten (`334b1f4` remains an ancestor of
`cursor/wave2-mm-kernel-c354`).

On 2026-12-29, the founder granted an explicit one-time sequencing exception
for merging PR #9 into `main` once PR #15 passed CI:
> "dérogation explicite pour merger PR #9 une fois #15 verte"

The condition is now satisfied:
- PR #15 (`agent/a02/p2-w2-o10-ci`, `8a5a0c7`) completed GitHub Actions run
  [`52598141163`](https://github.com/gerazayisti/kamos-nt/actions/runs/52598141163)
  with **16 of 16** jobs `success`, including `toolchain-check: OK`
  (`x86_64-elf-gcc 16.2.0`, `GNU ld 2.47.20260726`) and `check-w2-o10: PASS`
  (`MmInitializeKernel=1`, `KiPml4=1`, `HalpTestHoldTimerEoi=1, 1, 0`).
- PR #15 was merged into `cursor/wave2-mm-kernel-c354` at `2d5ec30`.

This waiver authorizes merging **PR #9** only. It is:
- Not retroactive `Methodology accepted` for `W2-01`.
- Not a substitute for an independent local A10 replay with the pinned
  compiler (`W2-10` remains distinct from CI).
- Not a close of the 1 % KVM/hardware timer criterion (`M-HW`).

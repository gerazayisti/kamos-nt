<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Wave 2 methodology: A04 MM and A03 HAL (user copy and `.kfixup`)

Date: 2026-12-29. Task: W2-16. Base: `cursor/w2-15-stacks-method-c354`.
This note is methodology only. No kernel code is written here. A01 has not
accepted it. Status of this slice stays `Planned` until that decision.
W2-A01 still forbids new kernel code until W2-09 through W2-13 close.

## 1. Goal in observable terms

A third party builds the test kernel and sees all of the following.

- `MmCopyFromUser` and `MmCopyToUser` are defined once, in `ntoskrnl/mm/`.
  `sdk/include/kamos/mm.h` keeps the current names and signatures: both
  take a kernel pointer, a user pointer and a length, both run at
  `PASSIVE_LEVEL`, and both return `STATUS_ACCESS_VIOLATION` when any user
  byte is unmapped, not user, or out of range.
- A range that wraps or leaves `0x10000`–`0x7FFFFFFEFFFF` returns
  `STATUS_ACCESS_VIOLATION` and touches no destination byte. Length 0
  succeeds and touches nothing.
- A copy of a mapped user range returns `STATUS_SUCCESS` and the kernel
  buffer matches the user bytes. The comparison uses a second mapping or
  a pre-filled pattern, not the copy routine's own success flag.
- After the user page is unmapped, the same copy returns
  `STATUS_ACCESS_VIOLATION`. The serial log shows a `#PF` whose `RIP` is
  an exact `.kfixup` entry and whose action is `resume`. The guest does
  not stop.
- A `#PF` whose `RIP` is one byte off every `.kfixup` entry still stops,
  as the existing `pf-offbyone` scenario already requires.
- `tests/hal/run-scenarios.sh` for debug and release, `qemu64` and `max`,
  still requires the existing `all` cases. `make test` still returns 0.
  QEMU success is still exit 33.

## 2. Approach

`mm.h` already declares the two functions. `mm_api.c` says they are not
here yet. Host MM already tests `MiIsUserRange` in
`tests/mm/host/test_space.c`. A03's static table is live: the linker
section `.kfixup` holds pairs of qwords `{FaultRip, ResumeRip}`, the match
is on the exact address, and a fixup is used only for vector 14 when the
interrupted code ran at `PASSIVE_LEVEL` (ADR-0013, `fixup.h`,
`interrupts.md`). The current handler does not yet require `CR2` to lie
in the user range.

This slice follows that live A03 contract. `memory.md` section 6 still
describes three 64-bit words and a `[start, end)` range. That older design
is not the published table. Changing `.kfixup` to ranges would be an A01
edit of ADR-0013, not a silent change in this note.

A04 implements the two copy routines. Each labelled user load or store
gets one exact `.kfixup` entry. On `max`, SMEP and SMAP are on, so the
routines bracket the copy with `stac` and `clac`, and those instructions
are themselves labelled if they can fault. A03 keeps lookup and resume.
Before code, A01 records whether a static fixup also requires `CR2` in
the user range. Until that edit, the published rule stays exact `RIP`.

This slice does not add processes, system calls, or demand paging. The
first consumer is a kernel test that maps one user-range page in the
current address space, copies both directions, then unmaps the page and
repeats the copy. Sources: ADR-0005, ADR-0013, `mm.h`, `fixup.h`,
`memory.md` section 6, `interrupts.md`, Intel SDM vol. 2 `STAC`/`CLAC`
and vol. 3 page faults. No source outside ADR-0012.

## 3. Alternatives rejected

Leaving the two functions unimplemented would keep `mm.h` declaring a
contract that a later system-call path cannot use, and would leave SMAP
without a legal user-copy path.

Adopting the three-word range table from `memory.md` section 6 in this
slice would contradict the live exact-address table and the existing
`pf-offbyone` oracle.

Copying user memory with a direct kernel dereference would violate
ADR-0005 and would stop the guest on the first unmapped user byte.

Probing every user page with `MmVirtualToPhysical` before the copy would
still race a later unmap and would not replace fault recovery.

Waiting for A07 processes before any copy test would leave the Wave 2
plan blocked on a later wave. A mapped user-range page is enough for the
first oracle.

## 4. Order of work

No code until A01 records `Methodology accepted`, and no kernel code until
W2-09 through W2-13 close. Then the smallest slices:

1. Keep the existing host range-check cases. Add the two routines and
   their exact `.kfixup` entries. This removes the largest uncertainty:
   whether a labelled copy can resume through the live table without
   changing ADR-0013.
2. A kernel test that copies a mapped user page, then unmaps it and
   requires `STATUS_ACCESS_VIOLATION` plus a resumed `#PF`.
3. Re-run `pf-offbyone`, `pf-nofixup` and `pf-device`. Record evidence.
   Do not start processes or system calls in this slice.

## 5. Verification

| Deliverable | Test | Layer | Oracle | Evidence |
|---|---|---|---|---|
| Range check unchanged | existing `mm.space` `test_user_range_check` | host | wrap, null guard, top guard and kernel addresses rejected; length 0 accepted | `test-host: PASS` |
| Mapped copy succeeds | new `mm user_copy` | QEMU | kernel buffer equals a pre-filled user pattern after `MmCopyFromUser`; user page equals a second pattern after `MmCopyToUser`; both return `STATUS_SUCCESS` | `mm user_copy: mapped copy matches pattern` |
| Unmapped copy recovers | same test | QEMU | after unmap, both routines return `STATUS_ACCESS_VIOLATION`; `EXC` line is vector 14, action `resume`, `RIP` equal to a `.kfixup` `FaultRip`; guest continues | `mm user_copy: unmapped copy resumes` |
| Off-by-one still stops | existing `pf-offbyone` | QEMU | QEMU exit 37 and `UNHANDLED_EXCEPTION` | `pf-offbyone: still exit 37` |
| Existing suite unchanged | `tests/hal/run-scenarios.sh` with no scenario list | QEMU | `all` exit 33 and host verdict PASS; timer band 0.98–1.02 unchanged | `all: exit 33 after user copy` |

A10 records the rows. Cloud runs stay labelled Linux. WSL2 runs stay
labelled WSL2.

## 6. Risks

- A missing `.kfixup` entry turns a recoverable user fault into a stop.
  Detect with the unmapped-copy case. Keep the failing log.
- A range match, or an entry whose `FaultRip` is not the exact faulting
  instruction, would hide a bug beside the copy. Keep exact addresses and
  re-run `pf-offbyone`.
- SMAP on `max` stops a copy that omits `stac`/`clac`. Run the new case
  on `max` as well as `qemu64`.
- The current handler does not check that `CR2` is a user address. A
  kernel fault at a labelled `RIP` could resume. A01 decides before code
  whether to add that check.
- Timer band stays 0.98–1.02. Do not widen it.
- Clean room: ADR-0013 and the Intel SDM, not a Microsoft binary.

If a risk fires, stop the slice, keep the failing log, and do not claim a
status above `Implemented`.

## 7. Interfaces

Needs from A03: the live `.kfixup` lookup, `PASSIVE_LEVEL` rule, resume
path, and the existing `pf-*` scenarios. Needs from A01: `mm.h` stays the
public contract; any `CR2` user-range rule is an ADR-0013 edit. Needs
from A10: replay and evidence.

Provides: `MmCopyFromUser` and `MmCopyToUser` as declared, plus the
`.kfixup` entries those routines emit.

Assumptions not written in a public header: one CPU; no processes; the
test maps a user-range page in the current space; both routines run at
`PASSIVE_LEVEL` with no spinlock held; length 0 succeeds; the current
kernel is still the `KAMOS_KTEST` test kernel; `.kfixup` stays two qwords
with an exact `RIP` match unless A01 amends ADR-0013.

## 8. Limits

This work does not add processes, system calls, demand paging, or a
three-word `.kfixup` range table. It does not implement kernel stacks. It
does not retire the low identity map. It does not claim A01 acceptance,
Wave 2 gate approval, or A10 verification.

At the end of the later implementation, the strongest labels this slice
may claim are `Implemented` for the two copy routines, and `Tested (QEMU)`
only for the cases in section 5 that actually ran and passed. This note
itself claims neither.

## Addendum, 2026-12-29

A01 accepted this note with conditions
(`W2-A04-usercopy-review.md`). The original sections stay as written.
This addendum does not authorize kernel code and does not decide the
`CR2` policy.

The copy routines call `MiIsUserRange` before any user load or store.
The new `mm user_copy` cases run on debug and release, `qemu64` and
`max`. `memory.md` section 6 stays the older three-word design until an
A01 architecture edit or a later dated reconciliation. `.kfixup` stays
two qwords with an exact `RIP` match.

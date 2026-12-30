<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Wave 2 methodology: A04 MM (kernel stacks with guard pages)

Date: 2026-12-29. Task: W2-15. Base: `cursor/w2-14-irql-method-c354`.
This note is methodology only. No kernel code is written here. A01 has not
accepted it. Status of this slice stays `Planned` until that decision.
W2-A01 still forbids new kernel code until W2-09 through W2-13 close.

## 1. Goal in observable terms

A third party builds the test kernel and sees all of the following.

- `MmCreateKernelStack` and `MmDeleteKernelStack` are defined once, in
  `ntoskrnl/mm/`. `sdk/include/kamos/mm.h` keeps the current names and
  signatures: create returns the stack top or NULL, delete takes that top
  and the same size, both at `PASSIVE_LEVEL`.
- An independent walk of CR3 finds, for a created stack of `Size` bytes,
  `Size / 4096` present RW NX leaves in
  `0xFFFFB00000000000`–`0xFFFFB00FFFFFFFFF` (ADR-0005), and one unmapped
  page immediately below the lowest mapped page. The page above the
  returned top is not part of that stack.
- A deliberate store into the guard page stops the guest. The double-fault
  path runs on IST1. The serial log names a stack overflow. Until A01 adds
  `KAMOS_STOP_KERNEL_STACK_OVERFLOW`, the stop code stays
  `KAMOS_STOP_ASSERTION_FAILED` with a documented parameter, as
  `memory.md` section 7 already allows.
- `tests/hal/run-scenarios.sh` for debug and release, `qemu64` and `max`,
  still requires the existing `all` cases. `make test` still returns 0.
  QEMU success is still exit 33.

## 2. Approach

`memory.md` section 7 already designs this slice. `mm.h` already declares
the two functions. Host MM maps the stack window in the random page-table
tests, but the booting kernel still runs on `boot_stack` in
`arch/x86_64/boot/boot.asm` (16 KiB, no guard) and on the three IST arrays
in `gdt.c`. TSS `RSP0` still points at the boot stack.

A04 implements create and delete in the kernel memory manager. Create
rounds `Size` up to whole pages, rejects 0, maps Active frames in the
stack region, leaves the guard unmapped, and returns the top. Delete
unmaps, frees the frames, and frees empty tables (invariant I). Gaps
between stacks stay unmapped.

This slice does not switch the boot CPU onto a guarded stack and does not
create threads. The first consumer is a kernel test that creates a stack,
walks the live tables, then writes the guard. A03 owns the fault path:
a not-present kernel fault whose `CR2` lies in the stack region and on a
guard page is a stack overflow, reported from the double-fault IST if the
overflowing stack cannot take the `#PF` frame. Sources: ADR-0005,
ADR-0007, `mm.h`, `memory.md` sections 3 and 7, Intel SDM vol. 3 paging
and exception stacks. No source outside ADR-0012.

## 3. Alternatives rejected

Leaving the boot stack as the only kernel stack would keep Wave 2 without
a guard page and would leave `mm.h` declaring functions that do not exist.

Mapping stacks in the pool window would mix two ADR-0005 regions and would
make a pool overflow look like a stack overflow.

Switching the boot stack in the same slice would change early boot, TSS
`RSP0`, and every current test before the allocator itself is proven.

Using a canary word instead of an unmapped guard would miss a jump over
the canary and would not use the page-fault hardware.

## 4. Order of work

No code until A01 records `Methodology accepted`, and no kernel code until
W2-09 through W2-13 close. Then the smallest slices:

1. Create and delete in the stack region, with the guard left unmapped.
   Host or in-kernel walk of the live tables. This removes the largest
   uncertainty: whether the kernel mapper can place a guarded stack
   without touching the boot stack.
2. A kernel test that writes the guard and requires the overflow stop on
   IST1. A03 supplies the fault classification.
3. Record evidence. Do not start threads, and do not move `RSP0`, in this
   slice.

## 5. Verification

| Deliverable | Test | Layer | Oracle | Evidence |
|---|---|---|---|---|
| Create maps stack pages and leaves the guard | new `mm kernel_stack` | QEMU | independent CR3 walk: RW NX leaves in the ADR-0005 stack region; guard page not present; returned top 16-byte aligned | `mm kernel_stack: guard unmapped, stack RW NX` |
| Delete restores the prior map | same test | QEMU | after delete, those leaves are absent and the frame counts match the snapshot before create | `mm kernel_stack: delete restores frames` |
| Guard write is a stack overflow | new scenario `stack-guard` | QEMU | `#PF` or `#DF` with `CR2` on the guard; IST1 used if the faulting stack cannot push the frame; stop line present; QEMU exit 37 | `stack-guard: overflow stop on IST1` |
| Existing suite unchanged | `tests/hal/run-scenarios.sh` with no scenario list | QEMU | `all` exit 33 and host verdict PASS; timer band 0.98–1.02 unchanged | `all: exit 33 after kernel stacks` |
| Host MM unchanged | `make test-host` | host | existing ASan/UBSan suites | `test-host: PASS` |

A10 records the rows. Cloud runs stay labelled Linux. WSL2 runs stay
labelled WSL2.

## 6. Risks

- A guard write on the current stack double-faults. Detect with the IST1
  scenario. Keep the overflow report on the double-fault stack.
- Create that maps the guard, or delete that leaves a stale TLB entry,
  shows up as a successful write or as a later walk mismatch. The walk
  and the overflow scenario are independent of the allocator's own
  bookkeeping.
- The stack region is empty today. A collision with a leftover boot
  mapping stops create. Do not reuse the boot stack pages.
- Timer band stays 0.98–1.02. Do not widen it.
- Clean room: ADR-0005 and the Intel SDM, not a Microsoft binary.

If a risk fires, stop the slice, keep the failing log, and do not claim a
status above `Implemented`.

## 7. Interfaces

Needs from A03: page-fault and double-fault delivery, IST1, and the
published `EXC` / `KAMOS STOP` lines. Needs from A01: `mm.h` stays the
public contract; a new `KAMOS_STOP_KERNEL_STACK_OVERFLOW` is an A01
header edit if A01 wants a dedicated code. Needs from A05: nothing in
this slice; threads come later. Needs from A10: replay and evidence.

Provides: `MmCreateKernelStack` and `MmDeleteKernelStack` as declared.

Assumptions not written in a public header: one CPU; no scheduler; boot
stack and IST stacks stay where they are; create and delete run at
`PASSIVE_LEVEL`; the current kernel is still the `KAMOS_KTEST` test
kernel.

## 8. Limits

This work does not add threads, a scheduler, user stacks, or a switch of
the boot stack. It does not retire the low identity map. It does not
implement `MmCopyFromUser`. It does not claim A01 acceptance, Wave 2 gate
approval, or A10 verification.

At the end of the later implementation, the strongest labels this slice
may claim are `Implemented` for create and delete, and `Tested (QEMU)`
only for the cases in section 5 that actually ran and passed. This note
itself claims neither.

## Addendum, 2026-12-29

A01 accepted this note with conditions C1 to C7
(`W2-A04-stacks-review.md`). The original sections stay as written. This
addendum records the later approach required by C3, C4 and C5. It does
not authorize kernel code.

The first overflow probe stays on `boot_stack`. The test creates a stack,
walks the live tables, then stores into that stack's guard. The CPU can
push the `#PF` frame on `boot_stack`, so the expected path is a kernel
`#PF` with `CR2` on the guard, not a double fault on IST1. IST1 remains
the path only if a later slice puts the CPU on a guarded stack and that
stack cannot take the `#PF` frame. The overflow evidence line is
`stack-guard: overflow stop, CR2 on guard`. Until A01 adds
`KAMOS_STOP_KERNEL_STACK_OVERFLOW`, the stop code stays
`KAMOS_STOP_ASSERTION_FAILED` with parameter 1 equal to that `CR2`.

Host MM maps the stack window in `tests/mm/host/test_pagetable.c`. The
random page-table tests do not name that window.

Create rounds `Size` up to whole pages and rejects 0. Delete takes the
same `Size` argument that create received and rounds it the same way.
The public `mm.h` names and signatures stay unchanged.

After delete, an independent CR3 walk requires the former stack leaves
and the guard to be absent. Frame recount uses a snapshot of free and
active counts taken before create, not a counter owned by create or
delete.

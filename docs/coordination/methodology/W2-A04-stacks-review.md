<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# A01 review of the W2-15 kernel-stack methodology

Date: 2026-12-29. Note reviewed: `W2-A04-stacks.md` on
`cursor/w2-15-stacks-method-c354` at `9db2d7a`. Parent:
`cursor/w2-14-irql-method-c354` at `86dccac`. This decision is dated today.
It is not backdated. The note itself is not rewritten.

**Decision: Methodology accepted, with conditions.**

The note is methodology only. It answers the eight required sections, keeps
the public `mm.h` stack contract, cites only sources allowed by ADR-0012,
leaves the boot stack and IST stacks where they are, and does not add
threads. `MmCreateKernelStack` and `MmDeleteKernelStack` remain declared
and unimplemented. A missing `KAMOS_STOP_KERNEL_STACK_OVERFLOW` is handled
by keeping `KAMOS_STOP_ASSERTION_FAILED` until A01 edits `bugcheck.h`.
The create and overflow oracles named in section 5 are independent of the
allocator under test.

Acceptance of the note is not permission to write stack implementation
code. `W2-A01.md` still requires W2-09 through W2-13 to close before any
new kernel code. The founder WSL2 paste stays unverified until A10 replay.
The pinned-compiler half of W2-10 and the W2-11 hold remain open.

## Conditions that bind later work

- C1. No kernel stack code until W2-09, W2-10 (pinned compiler), W2-11,
  W2-12 and W2-13 close.
- C2. Do not add `KAMOS_STOP_KERNEL_STACK_OVERFLOW` unless A01 edits
  `sdk/include/kamos/bugcheck.h`. Until then the stop code stays
  `KAMOS_STOP_ASSERTION_FAILED`. The parameter must be documented before
  the overflow case is claimed.
- C3. Before any stack code, a dated addendum must reconcile the overflow
  probe with the slice limits. With the CPU still on `boot_stack`, a store
  into a created stack's guard is a kernel `#PF` delivered on the boot
  stack, not a double fault on IST1. Section 5 already allows `#PF` or
  `#DF`. The evidence line must match the probe that will actually run.
- C4. The delete oracle's frame recount must be independent of
  `MmCreateKernelStack` / `MmDeleteKernelStack` bookkeeping. The CR3 walk
  is the independent map check. A live counter owned by the create path
  is not enough.
- C5. Create's round-up of `Size` to whole pages, and delete's "same
  size", must be specified without changing the current `mm.h` names or
  signatures.
- C6. A03 owns the fault classification. Today a kernel `#PF` without a
  fixup stops as `KAMOS_STOP_UNHANDLED_EXCEPTION`, and `#DF` stops as
  `KAMOS_STOP_DOUBLE_FAULT`. Changing that classification is later A03
  work, after this note's acceptance and after W2-09 through W2-13 close.
- C7. This slice does not move `RSP0`, `boot_stack`, or the IST arrays,
  and it does not add threads.

## What was checked

- The W2-15 commit `9db2d7a` changes documentation only.
- `MmCreateKernelStack` and `MmDeleteKernelStack` are declared in `mm.h`
  and defined in no `.c` file.
- `boot_stack` is 16 KiB with no guard. IST stacks are static 8 KiB
  arrays. TSS `RSP0` is `KiBootStackTop`.
- The eight required sections are present. Cited sources stay inside
  ADR-0012.
- The note does not switch the boot stack and does not add threads.
- Host MM maps the stack window in `tests/mm/host/test_pagetable.c`, not
  in the random page-table tests named by the note. That slip does not
  change the create/delete design.

## Limits of this decision

- Not a Wave 2 gate.
- Not a merge recommendation.
- Not W2-01 acceptance.
- Not WSL2 or pinned-compiler verification.
- Not authorization to implement `MmCreateKernelStack` or
  `MmDeleteKernelStack`, classify guard faults, or edit `bugcheck.h`.
- Not a boot-stack switch, `RSP0` move, IST change, or thread start.

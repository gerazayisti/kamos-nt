<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Wave 2 methodology: A04 MM and A05 KE (nonpaged pool at `DISPATCH_LEVEL`)

Date: 2026-12-29. Task: W2-17. Base: `cursor/w2-15-stacks-method-c354`.
This note is methodology only. No kernel code is written here. A01 has not
accepted it. Status of this slice stays `Planned` until that decision.
W2-A01 still forbids new kernel code until W2-09 through W2-13 close.

## 1. Goal in observable terms

A third party builds the test kernel and sees all of the following.

- `sdk/include/kamos/mm.h` keeps the current names and signatures.
  `NonPagedPool` stays usable up to `DISPATCH_LEVEL`. `PagedPool` stays
  `PASSIVE_LEVEL` only.
- `MmAllocatePool(NonPagedPool, ...)` at `DISPATCH_LEVEL` returns a
  writable block when frames remain, including the case that must grow
  the pool window. `MmFreePool` of a large nonpaged block at
  `DISPATCH_LEVEL` returns those pages. Neither path returns NULL solely
  because the caller is above `PASSIVE_LEVEL`.
- `MmAllocatePool(PagedPool, ...)` at `DISPATCH_LEVEL` still stops in
  debug with `KAMOS_STOP_IRQL_VIOLATION`, as the current debug check
  already requires.
- An independent walk of CR3 finds the new pool leaves RW NX in
  `0xFFFFA00000000000`–`0xFFFFA0FFFFFFFFFF` after growth, and finds those
  leaves absent after a large-block free that shrinks the window.
- `tests/hal/run-scenarios.sh` for debug and release, `qemu64` and `max`,
  still requires the existing `all` cases. `make test` still returns 0.
  QEMU success is still exit 33.

## 2. Approach

`mm.h` already allows `NonPagedPool` up to `DISPATCH_LEVEL`. The pool
lock is a spinlock at rank 60. The frame-database lock is a spinlock at
rank 70. Debug allocation already rejects `PagedPool` above
`PASSIVE_LEVEL` and any pool above `DISPATCH_LEVEL`.

The bootstrap provider does not yet match that contract.
`KernelPoolGetPages` returns `STATUS_NO_MEMORY` unless
`KeGetCurrentIrql()` is `PASSIVE_LEVEL`, because growth takes the
address-space mutex. `KernelPoolPutPages` unmaps through the same mutex
and reclaims virtual space only at the top of the allocation window.
`memory.md` already says pool growth and releasing large blocks require
`PASSIVE_LEVEL`, and that this must change before scheduling.

A04 makes nonpaged growth and large-block release safe at
`DISPATCH_LEVEL`. The kernel-half map and unmap used by the provider must
run at `DISPATCH_LEVEL` without taking a mutex. Rank 30 stays a mutex for
a process user half. The kernel-space lock used by the provider becomes a
spinlock that can be taken at `DISPATCH_LEVEL`, or A01 records another
lock type before code. The pool still drops rank 60 before asking the
provider for pages. `PagedPool` growth stays at `PASSIVE_LEVEL`.

This slice does not add threads, DPCs as KE objects, or a pager. The
first consumer is a kernel test that raises to `DISPATCH_LEVEL`,
allocates enough nonpaged bytes to force growth, writes the block, frees
a large block, then lowers. Sources: ADR-0005, ADR-0009, `mm.h`,
`memory.md` bootstrap limits and section 5, `lock-order.md`, Intel SDM
vol. 3 paging. No source outside ADR-0012.

## 3. Alternatives rejected

Leaving growth at `PASSIVE_LEVEL` would keep `mm.h` promising
`DISPATCH_LEVEL` use that fails as soon as the free lists are empty.

Preallocating a reserve at `PASSIVE_LEVEL` and never growing at
`DISPATCH_LEVEL` would still return NULL while frames remain, once the
reserve is gone.

Deferring growth or release to a later `PASSIVE_LEVEL` worker would make
a `DISPATCH_LEVEL` caller wait for a level it cannot drop to, and Wave 2
has no scheduler to run that worker.

Taking the current address-space mutex at `DISPATCH_LEVEL` would violate
the mutex rule in `lock-order.md`.

Allowing `PagedPool` at `DISPATCH_LEVEL` would contradict `mm.h` and the
current debug IRQL check.

## 4. Order of work

No code until A01 records `Methodology accepted`, and no kernel code until
W2-09 through W2-13 close. Then the smallest slices:

1. A kernel test that allocates `NonPagedPool` at `DISPATCH_LEVEL` while
   the free lists already hold blocks, so no growth is required. This
   records the current success path.
2. Make provider growth and large-block release run at `DISPATCH_LEVEL`
   without a mutex. This removes the largest uncertainty: whether the
   kernel half can map and unmap at that level without breaking rank 30.
3. Force growth and a large free at `DISPATCH_LEVEL`. Walk CR3. Re-run
   the existing pool host tests. Record evidence. Do not start threads.

## 5. Verification

| Deliverable | Test | Layer | Oracle | Evidence |
|---|---|---|---|---|
| Nonpaged alloc at DISPATCH without growth | new `mm pool_dispatch` | QEMU | returned pointer non-NULL; write then read matches a pattern; `KeGetCurrentIrql` is `DISPATCH_LEVEL` during the call | `mm pool_dispatch: nonpaged alloc at DISPATCH` |
| Growth at DISPATCH maps pool leaves | same test | QEMU | independent CR3 walk: new RW NX leaves in the ADR-0005 pool window; pointer non-NULL | `mm pool_dispatch: growth maps pool leaves` |
| Large free at DISPATCH unmaps | same test | QEMU | after free, those leaves are absent; a later walk does not see the old mapping | `mm pool_dispatch: large free unmaps` |
| Paged pool still PASSIVE | same test, debug | QEMU | `PagedPool` at `DISPATCH_LEVEL` stops with `IRQL_VIOLATION` and QEMU exit 37 | `mm pool_dispatch: paged pool still PASSIVE` |
| Host pool unchanged | `make test-host` | host | existing ASan/UBSan pool suites | `test-host: PASS` |
| Existing suite unchanged | `tests/hal/run-scenarios.sh` with no scenario list | QEMU | `all` exit 33 and host verdict PASS; timer band 0.98–1.02 unchanged | `all: exit 33 after pool DISPATCH` |

A10 records the rows. Cloud runs stay labelled Linux. WSL2 runs stay
labelled WSL2.

## 6. Risks

- Growth that still takes the address-space mutex at `DISPATCH_LEVEL`
  deadlocks or trips the debug lock-order check. Detect at the first
  growth case. Keep the mutex for process user halves only.
- A provider that holds rank 60 while mapping pages inverts ranks 60 and
  70. Keep the current rule: drop the pool lock before the provider.
- Unmap that leaves a stale TLB entry shows up as a later walk or write
  mismatch. The CR3 walk is independent of the pool's free-list flags.
- `PagedPool` at `DISPATCH_LEVEL` must still fail. A silent success would
  hide the IRQL contract.
- Timer band stays 0.98–1.02. Do not widen it.
- Clean room: ADR-0005, ADR-0009 and the Intel SDM, not a Microsoft
  binary.

If a risk fires, stop the slice, keep the failing log, and do not claim a
status above `Implemented`.

## 7. Interfaces

Needs from A05: `KeRaiseIrql` / `KeLowerIrql` and the current spinlock
raise path. Needs from A01: `mm.h` stays the public contract; a change of
the kernel-space lock type is a `lock-order.md` edit. Needs from A03:
nothing beyond the current IRQL and interrupt path. Needs from A10:
replay and evidence.

Provides: nonpaged pool growth and large-block release that honour the
existing `DISPATCH_LEVEL` contract.

Assumptions not written in a public header: one CPU; no scheduler; the
pool lock is dropped before the provider runs; `PagedPool` stays
`PASSIVE_LEVEL`; the current kernel is still the `KAMOS_KTEST` test
kernel; rank 30 remains a mutex for a process user half.

## 8. Limits

This work does not add threads, a scheduler, DPCs as KE objects, a pager,
or `PagedPool` at `DISPATCH_LEVEL`. It does not implement user copy or
kernel stacks. It does not retire the low identity map. It does not claim
A01 acceptance, Wave 2 gate approval, or A10 verification.

At the end of the later implementation, the strongest labels this slice
may claim are `Implemented` for nonpaged growth and release at
`DISPATCH_LEVEL`, and `Tested (QEMU)` only for the cases in section 5
that actually ran and passed. This note itself claims neither.

## Addendum, 2026-12-29

A01 accepted this note with conditions
(`W2-A04-pool-dispatch-review.md`). The original sections stay as
written. This addendum does not authorize kernel code.

The first `DISPATCH_LEVEL` allocation uses small-class `NonPagedPool`
only, with free lists primed so the provider is not called. Large
allocations stay in the later growth slice. A01 records the kernel-space
lock kind in `lock-order.md` and `memory.md` section 5 before any kernel
commit of this slice. The growth test documents the byte count that
forces a provider call.

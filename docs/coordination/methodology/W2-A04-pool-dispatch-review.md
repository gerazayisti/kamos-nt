<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# A01 review of the W2-17 nonpaged-pool-at-DISPATCH methodology

Date: 2026-12-29. Note reviewed: `W2-A04-pool-dispatch.md` on
`cursor/w2-15-stacks-method-c354` at `588eb48`. This decision is dated
today. It is not backdated. The note itself is not rewritten.

**Decision: Methodology accepted, with conditions.**

The note is methodology only. It answers the eight required sections, keeps
the public `mm.h` pool IRQL contract, names the current PASSIVE-only
provider, and cites only sources allowed by ADR-0012. Growth and unmap
oracles use an independent CR3 walk. `PagedPool` stays `PASSIVE_LEVEL`.

Acceptance of the note is not permission to write pool implementation
code. `W2-A01.md` still requires W2-09 through W2-13 to close before any
new kernel code.

## Conditions that bind later work

- C1. No pool-dispatch kernel code until W2-09, W2-10 (pinned compiler),
  W2-11, W2-12 and W2-13 close.
- C2. Before the first kernel commit of this slice, A01 amends
  `lock-order.md` and `memory.md` section 5 to record the kernel-space
  lock kind and the IRQL at which it may be held. Today every rank-30
  lock is a mutex taken with `KeAcquireMutex`.
- C3. The first vertical slice uses small-class `NonPagedPool` only, with
  free lists primed so `Provider.GetPages` is not called. Large
  allocations always call the provider first.
- C4. If the kernel-space lock becomes a spinlock, the host lock hooks
  must be updated in the same implementation series, or a dated addendum
  must state that DISPATCH provider behaviour is QEMU-only until then.
- C5. `mm_hw_kernel.c` must not take a mutex at `DISPATCH_LEVEL`.
- C6. When implementation lands, update the pool comments and
  `memory.md` bootstrap limits so they match the new IRQL rule.
- C7. The growth-forcing test documents how many bytes or allocations are
  required, without changing `mm.h` signatures.

## What was checked

- `588eb48` adds documentation only.
- `mm.h` allows `NonPagedPool` up to `DISPATCH_LEVEL` and `PagedPool` at
  `PASSIVE_LEVEL` only.
- `KernelPoolGetPages` returns `STATUS_NO_MEMORY` unless the current IRQL
  is `PASSIVE_LEVEL`.
- `MiLockSpace` always acquires rank 30. `mm_hw_kernel.c` initializes and
  acquires that rank as a mutex.
- The pool drops rank 60 before calling the provider.
- Large allocations call `GetPages` before any free-list use.

## Limits of this decision

- Not a Wave 2 gate.
- Not a merge recommendation.
- Not W2-01 acceptance.
- Not WSL2 or pinned-compiler verification.
- Not authorization to change the provider, the kernel-space lock, or
  `lock-order.md`.
- Not a decision on whether rank 30 keeps one rank with two kinds or
  splits into two ranks. A01 records that shape before code.

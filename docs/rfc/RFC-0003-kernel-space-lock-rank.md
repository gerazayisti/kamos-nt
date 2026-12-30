<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# RFC-0003: Promote `KernelSpace.Lock` to rank 40 and replace `LockSlots[]` LIFO release

- Date: 2026-12-30
- Author and decision: A01 Lead Architect
- Triggered by: A05 inbox entry (`docs/coordination/inbox/A01.md`, 2026-12-30) and preserved
  failed W2-19 CI run [`52700285508`](https://github.com/gerazayisti/kamos-nt/actions/runs/52700285508)
  (`docs/testing/evidence.md`, W2-19 section)
- Amends (to be applied in follow-up implementation PRs, not this docs-only RFC):
  `sdk/include/kamos/ke.h`, `docs/architecture/lock-order.md`, `docs/architecture/memory.md`
  (section 5), `ntoskrnl/mm/mm_internal.h`, `ntoskrnl/mm/mm_pagetable.c`,
  `ntoskrnl/mm/mm_space.c`, `arch/x86_64/mm/mm_hw_kernel.c`, `tests/mm/host/test_pagetable.c`
- State: **Accepted (design decision)** — ready for A04/A05 implementation before Wave 3
  user-space code (A06/A07). No kernel code or `sdk/include/` header is changed by this RFC.

## Context

W2-17 C2 allowed `NonPagedPool` growth and large-block release at `DISPATCH_LEVEL` by making
`KernelSpace.Lock` a spinlock while keeping it at rank `30` (`LOCK_RANK_ADDRESS_SPACE`)
alongside per-process user-space `KMUTEX` locks (`docs/architecture/lock-order.md:14-15,25-30`).
W2-19 then replaced global lock tracking with per-thread `Held[]`/`Depth` (`ntoskrnl/ke/ke_lock.c:14-61`)
and enabled preemptive threads. That surfaced **two distinct Wave 3 blockers**:

### Issue 1: Rank-30 `KMUTEX` (`Spin=false`) vs rank-30 `KernelSpace.Lock` (`Spin=true`) collision

In `ntoskrnl/ke/ke_lock.c:33-35`:

```c
ASSERT(self->Held[last].Rank < Rank ||
       (self->Held[last].Rank == Rank && self->Held[last].Spin == Spin &&
        self->Held[last].Address < (ULONG_PTR)Lock));
```

When a thread holds a rank-30 `KMUTEX` (`Spin=false`, such as a future user-space
`ADDRESS_SPACE` lock or `KtScenarioMutexWrongOwner` in CI run `52700285508`) and calls
`MmAllocatePool`, `MmFreePool`, `MmCreateKernelStack`, or `KeCreateThread`:

1. `MmAllocatePool` takes `LOCK_RANK_POOL` (60, `Spin=true`): `30 < 60` passes.
2. When a slab page or large block is needed, `MiPoolAllocate` releases rank 60
   (`ntoskrnl/mm/mm_pool.c:182`) and calls `KernelPoolGetPages` → `MiMapPages(&KernelSpace, ...)`.
3. `MiMapPages` takes `KernelSpace.Lock` at rank `30` (`Spin=true`,
   `ntoskrnl/mm/mm_pagetable.c:191`).
4. `ke_lock.c:33-35` sees `last.Rank == 30`, `Rank == 30`, `last.Spin == false`, `Spin == true`,
   and **asserts** — even though `lock-order.md:23-24` explicitly permits acquiring a spinlock
   while holding a mutex, and `KernelSpace.Lock` protects a completely disjoint structure from
   any process user half.

### Issue 2: `arch/x86_64/mm/mm_hw_kernel.c` `LockSlots[]` LIFO release, aliasing, and cap

`arch/x86_64/mm/mm_hw_kernel.c:22-68,112-146` keeps a single global 16-entry stack
`LockSlots[16]` / `LockSlotCount` written for pre-scheduler UP bootstrap. Under preemptive
threads (Wave 3 user-space `ADDRESS_SPACE` locks), it fails in **three** ways:

1. **LIFO assertion (`mm_hw_kernel.c:133-134`):** Thread A acquires `SpaceA->Lock` (slot 0),
   is preempted; Thread B acquires `SpaceB->Lock` (slot 1), is preempted; Thread A releases
   `SpaceA->Lock` → `slot != &LockSlots[LockSlotCount - 1]` triggers `KeBugCheckEx`.
2. **Duplicate-ID contention bug (`mm_hw_kernel.c:52-53`):** Thread A holds `SpaceA->Lock`
   (slot 0) and is preempted; Thread B attempts to acquire the *same* `SpaceA->Lock` →
   `FindSlot(..., Create=true)` matches `LockSlots[0].Id == Id` and triggers `KeBugCheckEx`
   instead of blocking on the same `KMUTEX`.
3. **Fixed cap and lifetime hazard (`mm_hw_kernel.c:31,136`):** Only 16 concurrent distinct
   locks fit in `LockSlots[]`, and popping/reusing a slot immediately on release would corrupt
   a `KMUTEX` while another thread is still parked on its `WaitList`.

## Verified slot availability

Checking both `docs/architecture/lock-order.md:10-19` and `sdk/include/kamos/ke.h:19-26`:

| Rank | Existing constant | Kind | Status |
|---|---|---|---|
| `0` | `LOCK_RANK_NONE` | test only | used |
| `10` | `LOCK_RANK_HANDLE_TABLE` | `KMUTEX` | reserved (A06) |
| `20` | `LOCK_RANK_NAMESPACE` | `KMUTEX` | reserved (A06) |
| `30` | `LOCK_RANK_ADDRESS_SPACE` | `KMUTEX` | used (A04, user half) |
| **`40`** | *(none)* | — | **FREE** |
| `50` | `LOCK_RANK_DISPATCHER` | spinlock | used (A05) |
| `60` | `LOCK_RANK_POOL` | spinlock | used (A04) |
| `70` | `LOCK_RANK_FRAME_DB` | spinlock | used (A04) |
| `90` | `LOCK_RANK_DEBUG_CONSOLE` | interrupt spinlock | reserved (A03) |

`40u` is completely free and sits cleanly between the mutex tier (`10`–`30`, matching
`sdk/include/kamos/ke.h:76`: *"This is the lock type of ranks 10 to 30"*) and the spinlock
tier (`40`–`90`).

## Decision

### Issue 1 decision: Promote `KernelSpace.Lock` to rank `40` (`LOCK_RANK_KERNEL_SPACE`)

1. Add `#define LOCK_RANK_KERNEL_SPACE 40u` to `sdk/include/kamos/ke.h` (A05/A01 PR) and add
   the rank-40 row to `docs/architecture/lock-order.md` and `docs/architecture/memory.md` s5.
2. Keep `LOCK_RANK_ADDRESS_SPACE = 30u` strictly for per-process user-half `KMUTEX` locks
   (`PASSIVE_LEVEL` only).
3. In `ntoskrnl/mm/mm_pagetable.c:188-198`, pass `Kernel ? LOCK_RANK_KERNEL_SPACE : LOCK_RANK_ADDRESS_SPACE`
   to `AcquireLock` / `ReleaseLock` (and update `arch/x86_64/mm/mm_hw_kernel.c` to match
   `Rank == LOCK_RANK_KERNEL_SPACE` as a spinlock instead of comparing `Id == KernelSpaceLockId`).
4. Leave `ntoskrnl/ke/ke_lock.c:33-35` **unchanged**: same-rank ordering (`Spin == Spin` and
   increasing address) remains intact for `ObDuplicateHandle` (rank 10) and any two user-half
   `ADDRESS_SPACE` mutexes (rank 30). No rank now mixes `KMUTEX` and spinlock.

**Lock-order check across all paths:**
- User `KMUTEX` (30) → `MmAllocatePool` (60, release) → `KernelSpace.Lock` (40) → `FrameDb` (70, release) → release 40 → `Pool` (60, release): **30 < 40 < 60 < 70** (strictly ascending at every hold point).
- User `KMUTEX` (30) → `MmCreateKernelStack` → `FrameDb` (70, release) → `KernelSpace.Lock` (40) → `FrameDb` (70, release) → release 40: **30 < 40 < 70**.
- User `KMUTEX` (30) → `KeCreateThread` → `MmAllocatePool` / `MmCreateKernelStack` (40/60/70) → `KiDispatcherLock` (50, release): **30 < 40 < 50 < 60 < 70**.
- `DISPATCH_LEVEL` caller holding neither rank 40, 50, nor 60 → `MmAllocatePool(NonPagedPool, ...)` / `MmFreePool`: unchanged from W2-17 C2 (`40`, `60`, `70` only; never held across `KiDispatcherLock` rank 50).
- `tests/mm/host/mm_host.c:80-81` checks strictly ascending ranks; `30 < 40 < 60 < 70` passes with zero relaxation.

### Issue 2 decision: Replace `LockSlots[]` with 3 static spinlock records + embedded per-space `KMUTEX`

Eliminate the dynamic global `LockSlots[16]` stack in `arch/x86_64/mm/mm_hw_kernel.c` completely:

1. **Three dedicated static spinlock records** inside `mm_hw_kernel.c` (one each for
   `LOCK_RANK_KERNEL_SPACE` (40), `LOCK_RANK_POOL` (60), and `LOCK_RANK_FRAME_DB` (70)), each
   pairing a `KSPIN_LOCK` and a `KIRQL OldIrql`, initialized once in `MmKernelHwOps()`.
   Verify `Lock` identity matches the single registered object for that rank (bug check on
   unexpected pointer or duplicate rank). Saving `OldIrql` inside the static record is UP-safe
   because holding a spinlock keeps the CPU at `DISPATCH_LEVEL` (no preemption on UP); `M-SMP`
   must move `OldIrql` to a caller-stack token via an `MM_HW_OPS` amendment before enabling APs.
2. **Embedded `KMUTEX` per user `ADDRESS_SPACE`**: add `KMUTEX Mutex;` (or an opaque lock
   field initialized via an optional `MM_HW_OPS.InitSpaceLock(void *Context, ADDRESS_SPACE *)`
   hook that is `NULL` on host tests, so `mm_hw_kernel.c` never needs a global slot table)
   directly inside `struct _ADDRESS_SPACE` (`ntoskrnl/mm/mm_internal.h:46-52`).
   - Initialized with `KeInitializeMutex(&Space->Mutex, LOCK_RANK_ADDRESS_SPACE)` inside
     `MiCreateAddressSpace` (via `InitSpaceLock`, or unconditionally since `mm_internal.h:12`
     already includes `<kamos/ke.h>` — calling `InitSpaceLock` keeps host tests link-clean
     without stubbing `KeInitializeMutex`).
   - `KernelAcquireLock` / `KernelReleaseLock` for `Rank == LOCK_RANK_ADDRESS_SPACE` simply
     cast back from `&Space->Lock` (using `offsetof(ADDRESS_SPACE, Lock)` — or pass `Space` —
     never a global table lookup) and call `KeAcquireMutex` / `KeReleaseMutex`.
   - `MiDestroyAddressSpace` asserts/checks (under debug or invariant stop) that no thread owns
     the mutex and its `WaitList` is empty before freeing `Space` to pool.
3. **Why this eliminates all three bugs at once:**
   - Out-of-order release across preempted threads works natively (each `ADDRESS_SPACE` owns its
     own `KMUTEX`; `ke_lock.c` already tracks lock depth per `KTHREAD`).
   - Concurrent contention by two threads on the *same* `ADDRESS_SPACE` blocks cleanly on that
     space's `WaitList` instead of hitting `FindSlot` line 52.
   - No 16-slot ceiling and no risk of reusing a slot with parked waiters.
   - Remove `MmKernelSetSpaceLock` once `KernelSpace.Lock` is identified strictly by
     `LOCK_RANK_KERNEL_SPACE` (40).

## Alternatives rejected

- **Option 1B: Forbid holding rank-30 `KMUTEX` across `MmAllocatePool`, `MmFreePool`,
  `MmCreateKernelStack`, and `KeCreateThread`.** Rejected because Wave 3 callers (A07 process
  memory ops, fault-in, loader helpers) naturally allocate metadata or pool blocks while
  holding a user address-space mutex; forbidding it invites fragile release/reacquire races
  (TOCTOU on user mappings) and hides a genuine rank mismatch caused by sharing rank 30 across
  two disjoint lock kinds.
- **Option 1C: Relax `ke_lock.c:33-35` to allow `Spin=false` → `Spin=true` at the same rank.**
  Rejected because it weakens the global strict-rank invariant and would silently permit
  acquiring `KernelSpace.Lock` while holding a user-space mutex in the *opposite* direction
  from any future lock that orders against `KernelSpace.Lock`, and breaks `mm_host.c`'s strict
  ascending-rank check (`mm_host.c:81`).
- **Option 1D: Put `KernelSpace.Lock` above rank 50 (e.g., 55).** Rejected because
  `KernelSpace.Lock` must be strictly **below** `LOCK_RANK_FRAME_DB` (70), and keeping it at
  40 (below `LOCK_RANK_DISPATCHER` 50) preserves full freedom to inspect/change kernel mappings
  strictly below dispatcher and pool locks without reversing W2-17 C2.
- **Option 2A: Keep `LockSlots[16]` and replace LIFO pop with slot-matching + refcounts under
  `ArchIrqSave`.** Rejected as the final design because the 16-slot cap will fail as soon as
  more than 16 processes or threads hold concurrent locks, and manual refcounted slot reuse
  around blocking `KeAcquireMutex`/`KeReleaseMutex` adds subtle lifetime bugs for no gain over
  embedding the `KMUTEX` inside `ADDRESS_SPACE` (which is already pool-allocated per space).

## Implementation order and owners

All changes happen in **follow-up PRs**, not in this RFC:

1. **A01 + A05:** Add `LOCK_RANK_KERNEL_SPACE = 40u` to `sdk/include/kamos/ke.h` (re-run
   `make headers-check`), update `docs/architecture/lock-order.md`, and keep `ke_lock.c`
   strictness intact.
2. **A04:** Update `ntoskrnl/mm/mm_internal.h`, `mm_pagetable.c`, `mm_space.c`,
   `mm_init.c`, `arch/x86_64/mm/mm_hw_kernel.{h,c}`, `docs/architecture/memory.md` s5, and
   `tests/mm/host/test_pagetable.c` (`test_pagetable.c:609-621` asserts rank 30 for
   `KernelSpace.Lock` today) plus `tests/mm/mutation-check.sh`.
3. **A04 + A05 + A10 verification:** Add two targeted QEMU tests (and host coverage where
   applicable):
   - Acquire a rank-30 `KMUTEX` and trigger pool growth (`MmAllocatePool` forcing
     `KernelPoolGetPages` → `LOCK_RANK_KERNEL_SPACE` 40 → `LOCK_RANK_FRAME_DB` 70) with zero
     lock-rank violations on debug and release.
   - Preempted non-LIFO `ADDRESS_SPACE` test: Thread A acquires `SpaceA` mutex, Thread B
     acquires `SpaceB` mutex, Thread A releases `SpaceA` before Thread B releases `SpaceB`, and
     a third thread contends on `SpaceA` simultaneously (blocking cleanly instead of bug
     checking), plus >16 concurrent user `ADDRESS_SPACE` mutexes if feasible in QEMU memory.
   - Run full 4-cell `tests/hal/run-scenarios.sh` and `make test-host` on pinned-compiler CI,
     plus A10 independent replay.

## Limits

- Single processor only (v0.1). `OldIrql` stored inside the 3 static spinlock records in
  `mm_hw_kernel.c` relies on UP non-preemption at `DISPATCH_LEVEL`; `M-SMP` must pass `OldIrql`
  through `MM_HW_OPS` per acquisition before bringing up secondary CPUs.
- Does not change any `sdk/include/kamos/mm.h`, `ob.h`, or `se.h` function signatures.
- Does not authorize starting A06/A07 code before the Wave 2 gate (or explicit founder
  sequencing waiver).

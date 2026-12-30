# Global lock order

A lock may only be acquired while holding locks of strictly **lower** rank, with one exception:
several locks of the same rank and the same kind may be held together when taken in increasing
address order (rules below). Each owner adds
its locks through a light RFC. The rank is stored in the lock when it is initialised
(`KeInitializeSpinLock`, `KeInitializeMutex`, constants `LOCK_RANK_*` in `ke.h`). Debug builds
assert the order and the execution level (ADR-0009) at every acquire.

| Rank | Lock | Type | Owner | Level when held | Protects |
|---|---|---|---|---|---|
| 10 | (reserved) process handle table | `KMUTEX` | A06 | PASSIVE_LEVEL | |
| 20 | (reserved) object namespace | `KMUTEX` | A06 | PASSIVE_LEVEL | |
| 30 | address space, per process user half | `KMUTEX` | A04 | PASSIVE_LEVEL | user half of that process |
| 30 | kernel address space (`KernelSpace.Lock`) | spinlock | A04 | DISPATCH_LEVEL | kernel-half tables below the fixed PDPTs (W2-17 C2) |
| 50 | (reserved) dispatcher | spinlock | A05 | DISPATCH_LEVEL | |
| 60 | pool | spinlock | A04 | DISPATCH_LEVEL | free lists, tag table, counters |
| 70 | physical frame database | spinlock | A04 | DISPATCH_LEVEL | `Pfn[]`, bitmap, counters |
| 90 | (reserved) debug console | interrupt spinlock | A03 | DEVICE_LEVEL | |

Rules (amended 2026-10-31, RFC-0001; amended 2026-12-30, W2-17 C2):

- A mutex is taken at `PASSIVE_LEVEL` with no spinlock held. A spinlock may be taken while a
  mutex is held; never the reverse.
- Rank 30 carries two distinct lock kinds: process user-space locks are `KMUTEX` (`PASSIVE_LEVEL`
  only), while `KernelSpace.Lock` is a spinlock (`DISPATCH_LEVEL`) so `NonPagedPool` growth and
  large-block release can map/unmap kernel pages at `DISPATCH_LEVEL` without acquiring a mutex.
  `KernelSpace.Lock` is never acquired while holding rank 50 (`LOCK_RANK_DISPATCHER`) or rank 60
  (`LOCK_RANK_POOL`); callers at `DISPATCH_LEVEL` calling `MmAllocatePool(NonPagedPool, ...)` or
  `MmFreePool` must hold neither rank 50 nor rank 60.
- Two locks of the same rank (for example the handle tables of two processes in
  `ObDuplicateHandle`) are taken in increasing address order.
- The panic path never takes the debug console lock. It writes to the port directly, so a
  crash while the lock is held cannot deadlock the report.

No lock is defined yet; ranks are placeholders reserved in Phase 0.

<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Wave 2 methodology: A05 KE (UP threads, scheduler, waits, DPC bound)

Date: 2026-12-29. Task: W2-19. Base: `cursor/w2-15-stacks-method-c354` (`e673757`).
This note is methodology only. No kernel code is written here. A01 has not
accepted it. Status of this slice stays `Planned` until that decision and
until W2-09 through W2-13 close.

## 1. Goal in observable terms

A third party builds the test kernel (debug and release, `qemu64` and `max`)
and observes the following through `tests/hal/run-scenarios.sh` and `nm`:

- `nm --defined-only` on `kernel.elf` shows the A05 symbols from
  `sdk/include/kamos/ke.h` defined once under `ntoskrnl/ke/` (plus the context
  switch stub under `arch/x86_64/context/`): `KeCreateThread`,
  `KeGetCurrentThread`, `KeExitThread`, `KeDelayExecutionThread`,
  `KeInitializeEvent`, `KeSetEvent`, `KeClearEvent`, `KeWaitForSingleObject`,
  `KeInitializeDpc`, `KeInsertQueueDpc`, `KeInitializeWorkItem`,
  `KeQueueWorkItem`, and `KeAcquireInterruptSpinLock` /
  `KeReleaseInterruptSpinLock`. `sdk/include/kamos/ke.h` keeps its existing
  names, signatures and lock-rank constants.
- Two or more kernel threads run on one CPU and preempt each other via the
  dispatch software interrupt requested by the PIT timer. Thread-local lock
  tracking replaces the global boot `Held[16]` / `Depth` in `ke_lock.c`.
- `KeWaitForSingleObject` blocks on `KEVENT` (`NotificationEvent` and
  `SynchronizationEvent`) and `KMUTEX`, handles `Timeout100ns == NULL`
  (infinite), `0` (poll, allowed up to `DISPATCH_LEVEL`), negative
  (`STATUS_INVALID_PARAMETER`), and returns `STATUS_TIMEOUT` using
  `HalQueryMonotonicTime()`.
- A self-requeueing `KDPC` hits the per-drain cap and yields back to the
  scheduler instead of starving threads; remaining queued DPCs are never
  dropped and run in subsequent passes.
- A `KWORK_ITEM` queued from `DISPATCH_LEVEL` executes at `PASSIVE_LEVEL` on
  the system worker thread.
- `10 000` `KeCreateThread` / `KeExitThread` cycles complete with zero leaked
  physical frames and zero leaked pool allocations measured independently
  (`docs/roadmap.md` v0.1 criterion 5).
- Existing Wave 1 and Wave 2 oracles (`irql`, `dispatch`, `ke nested_spinlocks`,
  `lock-rank`, `mm`, `pfpolicy`, `pic`, `timer` band `0.98–1.02` under TCG)
  remain green; `make test` still returns 0 and QEMU success stays exit 33.

## 2. Approach

This slice replaces the Wave 2 boot-only lock model in `ntoskrnl/ke/ke_lock.c`
with a uniprocessor preemptive scheduler and dispatcher objects, strictly
under ADR-0009 (as amended by RFC-0001 and RFC-0002), `docs/architecture/lock-order.md`,
and `sdk/include/kamos/ke.h`.

**Per-CPU and thread representation.** The kernel remains single-CPU
(`HalpCurrentCpu()` -> `HalpCpu0`). Each `KTHREAD` owns:
- its state (`Ready`, `Running`, `Waiting`, `Terminated`), priority, remaining
  quantum ticks, saved stack pointer, kernel stack base/size (from
  `MmCreateKernelStack` / `MmDeleteKernelStack`, W2-15), wait block/status,
  wake deadline in 100 ns monotonic units, and list links;
- in debug builds (`KAMOS_DEBUG=1`), its own lock-order stack `Held[16]` and
  `Depth` so preemption across threads never corrupts lock-rank checks.
The initial bootstrap execution becomes thread 0 (keeping `boot_stack` intact
for this slice); an idle thread runs at the lowest priority executing `hlt`
with `IF=1` at `PASSIVE_LEVEL`.

**Context switch (`arch/x86_64/context/`).** Kernel code is compiled with
`-mgeneral-regs-only` (ADR-0003), so the switch routine saves and restores only
the System V AMD64 callee-saved registers (`rbx`, `rbp`, `r12`–`r15`), `rsp`,
and return address. Thread entry uses a small trampoline that lowers IRQL from
`DISPATCH_LEVEL` to `PASSIVE_LEVEL` (enabling interrupts), calls
`Start(Context)`, and calls `KeExitThread()` if `Start` returns. All switches
occur with `LOCK_RANK_DISPATCHER` (rank 50) held at `DISPATCH_LEVEL` and are
released immediately after the incoming thread resumes (or in the entry
trampoline). No address-space switch (`MmSwitchAddressSpace`) and no TSS `RSP0`
change occur yet because all threads in this slice are kernel-mode only.

**Timer and dispatch handoff.** The PIT timer ISR continues to only request
the dispatch software interrupt via `HalRequestDispatchInterrupt()` (ADR-0009);
it never switches threads itself. The installed A05 dispatch handler runs at
`DISPATCH_LEVEL` with `IF` set at depth 1 (W2-14). On each pass it:
1. Drains the per-CPU DPC queue **up to `KE_DPC_DRAIN_LIMIT`** (proposed
   initial cap: 64 invocations per pass; tunable without ABI change). Each DPC
   sets `Queued = 0` immediately before calling `Routine(Dpc, Context)` so the
   routine may legally re-queue itself without allocation (`ke.h`). If the queue
   is still non-empty when the cap is reached, draining stops for this pass,
   remaining DPCs stay queued, and a flag requests rescheduling so ready
   threads cannot be starved (Wave 1 gate reservation 6).
2. Wakes any threads whose `Timeout100ns` deadline is `<= HalQueryMonotonicTime()`
   (using the TSC-calibrated monotonic clock per RFC-0002, never raw tick
   counts), completing their wait with `STATUS_TIMEOUT`.
3. Decrements the current thread's quantum and, if expired or a higher-priority
   thread is ready, switches to the highest-priority ready thread (round-robin
   within equal priority).

**Dispatcher objects and blocking mutexes.** A single uniprocessor dispatcher
spinlock at `LOCK_RANK_DISPATCHER` (rank 50) protects `DISPATCHER_HEADER`
(`Signaled`, `WaitList`), ready queues, sleep queue, and the reap list.
- `KeWaitForSingleObject`: validates `Object` and `Timeout100ns`. Negative
  timeout returns `STATUS_INVALID_PARAMETER` without touching queues. Zero
  timeout polls up to `DISPATCH_LEVEL`. Non-zero or `NULL` timeout asserts
  `PASSIVE_LEVEL` and `Depth == 0` (no held spinlock or mutex; wait-path lock
  rule in `lock-order.md` — wait acquires rank 50 internally and releases it
  across context switch). Waiters are woken in FIFO order;
  `NotificationEvent` wakes all waiters and stays signaled,
  `SynchronizationEvent` wakes one and clears, `KMUTEX` transfers ownership
  (`Owner = waiter`) while staying unsignaled.
- `KeAcquireMutex` / `KeReleaseMutex`: assert `PASSIVE_LEVEL`, no held
  spinlock, and non-recursive ownership (`Owner != KeGetCurrentThread()`).
  Contention now waits on the mutex's `DISPATCHER_HEADER` instead of calling
  `KeBugCheckEx`. Lock rank checking uses the thread's own `Held[]` stack.
- `KeAcquireInterruptSpinLock` / `KeReleaseInterruptSpinLock`: raise/lower to
  `DEVICE_LEVEL` (`cli`/`sti`) and check rank 90 (or caller rank) on the
  current thread's debug stack.

**Deferred thread destruction and work items.** `KeExitThread` never frees
its own active stack. It marks the thread `Terminated`, appends it to the
reap list, wakes the system worker/reaper thread (which runs at
`PASSIVE_LEVEL`), and switches away permanently. The worker thread executes
queued `KWORK_ITEM` entries (`Queued` cleared before callback) and reaps
terminated threads by calling `MmDeleteKernelStack(StackTop, Size)` and
`MmFreePool(Thread, 'THRD')`.

**Sources used (ADR-0012 clean-room):** `docs/adr/0003-toolchain.md`,
`docs/adr/0005-address-space-layout.md`, `docs/adr/0007-status-codes.md`,
`docs/adr/0009-irql.md`, `docs/rfc/RFC-0001-phase0-contract-gaps.md`,
`docs/rfc/RFC-0002-wave1-test-contracts.md`, `docs/architecture/lock-order.md`,
`docs/architecture/interrupts.md`, `sdk/include/kamos/ke.h`,
`sdk/include/kamos/mm.h`, `docs/reports/gate-wave1.md` (reservation 6),
System V AMD64 ABI (callee-saved GPRs), Intel SDM vol. 2/3 (`HLT`, `PUSHF`,
`CLI`/`STI`). No source outside ADR-0012.

## 3. Alternatives rejected

- **Switching threads directly inside the PIT timer ISR.** Rejected by
  ADR-0009: the timer runs at `DEVICE_LEVEL` with `IF=0`; switching there
  breaks level invariants, mixes interrupt entry with scheduler locking, and
  violates RFC-0001.
- **Keeping a single global `Held[16]` / `Depth` array from `ke_lock.c`.**
  Rejected because preemption across two threads holding mutexes at rank 30
  would report false rank inversions or let a release in thread B pop thread
  A's entry.
- **Unbounded DPC drain loop.** Rejected per Wave 1 gate reservation 6: a DPC
  that calls `KeInsertQueueDpc(Dpc)` inside its own routine would execute
  forever at `DISPATCH_LEVEL` and starve every thread and the reaper.
- **Freeing a thread's stack inside `KeExitThread`.** Rejected because the CPU
  is still executing on that stack until the context switch completes; doing
  so corrupts the return frame or faults on the unmapped stack.
- **Using raw PIT tick counts for `KeDelayExecutionThread` and wait timeouts.**
  Rejected by RFC-0002: lost ticks under slow console or TCG stalls would make
  timeouts stretch silently. `HalQueryMonotonicTime()` is the single timebase.

## 4. Order of work

No code until A01 accepts this note, **and** W2-09 through W2-13 close,
**and** W2-14 (IRQL handover), W2-15 (kernel stacks), and W2-17
(`NonPagedPool` at `DISPATCH_LEVEL`, including A01's `lock-order.md` update)
land. Then the smallest buildable/testable slices:

1. **Per-thread lock tracking + interrupt spinlocks + `KDPC` queue with drain
   cap.** Introduce `KTHREAD` shell for thread 0, move debug `Held[]`/`Depth`
   into it, implement `KeAcquireInterruptSpinLock`/`KeReleaseInterruptSpinLock`,
   and hook the bounded DPC drain into the A05 dispatch handler. Removes the
   largest concurrency risk (rank checks and DPC starvation) before any stack
   switch.
2. **Context switch stub + `KeCreateThread` / `KeExitThread` + reaper worker
   thread.** Implement `arch/x86_64/context/switch.asm`, ready queues, idle
   thread, and deferred stack reclamation using `MmCreateKernelStack` /
   `MmDeleteKernelStack`. Test ping-pong yields and 10 000 create/destroy
   cycles.
3. **Dispatcher objects (`KEVENT`, blocking `KMUTEX`, `KeWaitForSingleObject`,
   `KeDelayExecutionThread`) + `KWORK_ITEM`.** Replace the boot-only panic on
   mutex contention with real blocking waits, timeout handling via
   `HalQueryMonotonicTime()`, and the system worker thread.
4. **Preemption stress and full regression.** Enable quantum preemption from
   the dispatch interrupt, verify all existing Wave 1/2 scenarios and new
   scheduler scenarios on both profiles and both CPUs.

## 5. Verification

Every oracle is independent of internal scheduler counters (`ReadyCount`,
`DpcCount`).

| Deliverable | Test | Layer | Oracle | Evidence |
|---|---|---|---|---|
| Symbols and unchanged ABI | `nm --defined-only` on debug/release `kernel.elf`; `make headers-check` | host | Every implemented `ke.h` symbol defined once under `ntoskrnl/ke/` or `arch/x86_64/context/`; `headers-check: OK` | `ke symbols: all W2-19 symbols single-defined, headers-check OK` |
| Bounded self-requeueing DPC | QEMU suite `dpc self_requeue_bounded` | QEMU | A DPC that re-queues itself runs at least once and hits the cap while a `PASSIVE_LEVEL` thread still makes forward progress (counter incremented) and completes before timeout; no queued DPC lost after disarming | `dpc self_requeue_bounded: thread progressed under self-requeueing DPC` |
| Context switch & preemption | QEMU suite `sched preempt_two_threads` | QEMU | Two equal-priority threads increment independent volatile counters without calling yield; both counters advance monotonically within the test window; callee-saved sentinel registers (`rbx`,`rbp`,`r12`–`r15`) match on exit | `sched preempt_two_threads: both threads ran, callee-saved intact` |
| `KEVENT` notification & sync | QEMU suite `ke event_notify_sync` | QEMU | `NotificationEvent` wakes all 3 waiters; `SynchronizationEvent` wakes exactly 1 waiter and clears; `KeWaitForSingleObject` with `Timeout=0` polls at `DISPATCH_LEVEL`; negative timeout returns `STATUS_INVALID_PARAMETER` | `ke event_notify_sync: notify wakes 3, sync wakes 1, poll/neg OK` |
| Blocking `KMUTEX` & per-thread ranks | QEMU suite `ke mutex_contention` + debug scenario `mutex-wrong-owner` | QEMU | Thread B blocks while A holds mutex and acquires immediately after A releases (sequence log `[A-acq, A-rel, B-acq, B-rel]`); two threads each holding their own rank-30 mutex do not falsely trip rank check; wrong-owner release asserts in debug (exit 37) | `ke mutex_contention: FIFO handoff, per-thread ranks OK` |
| `KeDelayExecutionThread` & timeout | QEMU suite `ke wait_timeout` | QEMU | Host-stamped start/end across a 200 ms wait and a 200 ms `KeDelayExecutionThread` measured against `HalQueryMonotonicTime()` and host clock; returns `STATUS_TIMEOUT` / `STATUS_SUCCESS` without sleeping shorter than requested | `ke wait_timeout: timeout and delay >= requested interval` |
| `KWORK_ITEM` at `PASSIVE_LEVEL` | QEMU suite `ke work_item` | QEMU | Item queued from `DISPATCH_LEVEL` executes with `KeGetCurrentIrql() == PASSIVE_LEVEL`, `RFLAGS.IF == 1`, and `KeGetCurrentThread()` equal to a worker thread (not the caller); duplicate queue returns `FALSE` | `ke work_item: ran at PASSIVE on worker, duplicate rejected` |
| 10 000 thread cycles (no leaks) | QEMU suite `sched lifecycle_10k` | QEMU | Independent frame-database free count and pool allocated-byte/block count sampled after warm-up and again after 10 000 create/exit/reap cycles are equal (0 leaked frames, 0 leaked pool blocks) | `sched lifecycle_10k: 10000 cycles, 0 frame/pool leaks` |
| Non-regression of Wave 1/2 | `tests/hal/run-scenarios.sh` (full set, debug/release × `qemu64`/`max`) | QEMU | Exit 33 on `all`, timer ratio `0.98–1.02` under TCG; `lock-rank`, `irql-*`, `pf-*`, `df`, `fixup-nonpf`, `assert`, `mm live_faults`, `pic spurious7_irq0_in_service`, `ke nested_spinlocks` all pass | `all: exit 33, host verdict PASS, Wave 2 scheduler` |

Note on `lifecycle_10k` timing: if 10 000 full page-table stack create/destroy
cycles exceed the default `TIMEOUT_S=30` under QEMU TCG, run it as its own
dedicated manifest scenario with an explicit timeout rather than weakening the
10 000-cycle count or relaxing `all`'s timer band.

A10 independently replays every row from a clean checkout. Cloud runs are
labelled Linux; WSL2 runs stay labelled WSL2.

## 6. Risks

- **Lock inversion or deadlock in the dispatcher.** Taking rank 50 while
  holding rank 60/70 (or calling `MmCreateKernelStack` / `MmDeleteKernelStack`
  while holding rank 50) deadlocks or trips rank debug checks. Mitigation:
  all allocations and stack create/delete occur at `PASSIVE_LEVEL` *outside*
  rank 50; rank 50 is held only for short queue/state transitions.
- **Self-requeueing DPC starvation or lost wakeups.** Stopping the DPC loop
  at `KE_DPC_DRAIN_LIMIT` must *not* clear the pending dispatch request if the
  queue is still non-empty; otherwise remaining DPCs stall until the next
  timer tick. Keep a re-request flag checked after the loop, or re-assert
  `HALP_PENDING_DISPATCH` outside the loop only after allowing the thread to
  execute once on the next tick (document exact fairness guarantee in code).
- **Reaper starvation during `lifecycle_10k`.** Creating threads faster than
  the reaper frees their stacks exhausts physical RAM. Mitigation: bound or
  synchronize test bursts when checking memory exhaustion, and verify the
  reaper priority ensures terminated threads are reclaimed promptly.
- **Failing to keep `IF` consistent across context switch.** Switching out a
  thread with `IF=0` (at `DISPATCH_LEVEL`) into a fresh thread trampoline must
  always end with `KeLowerIrql(PASSIVE_LEVEL)` enabling `IF=1` before running
  `Start(Context)`. Detect early via `pushfq` check inside the trampoline and
  thread tests.
- **Race between `KeWaitForSingleObject` timeout and `KeSetEvent`.** Both
  execute under `LOCK_RANK_DISPATCHER` (rank 50) on one CPU; a thread is
  removed from both `WaitList` and the sleep queue on the first completion so
  it cannot be woken twice or return the wrong status.
- **Global state in `ke_lock.c` accidentally left shared.** Audit all static
  variables in `ntoskrnl/ke/` during review; only the global run/sleep/reap
  queues and dispatcher lock stay global.
- **Toolchain / ABI mismatch.** `-mno-red-zone` and `-mgeneral-regs-only`
  apply to C; `switch.asm` must preserve 16-byte stack alignment before `call`
  to the C trampoline (System V AMD64 ABI).

If any risk fires during implementation, stop the slice, preserve the failing
log, and do not claim a status above `Implemented`.

## 7. Interfaces

- **Needs from A01:** acceptance of this note; `lock-order.md` update required
  by W2-17 C2 before pool-dispatch code; optional decision on whether
  `KE_DPC_DRAIN_LIMIT` should be documented in `docs/adr/0009-irql.md` or kept
  internal to A05; promotion of `HalRequestDispatchInterrupt` and
  `HalSetDispatchInterruptHandler` into a public header (open request in
  `inbox/A01.md`).
- **Needs from A03:** `HalpCurrentCpu()`, `HalRequestDispatchInterrupt()`,
  `HalSetDispatchInterruptHandler()`, `HalQueryMonotonicTime()`, and the
  existing `irql`/`dispatch`/`pfpolicy` tests. `KiTrapDispatch` and IST stacks
  stay unchanged.
- **Needs from A04:** `MmCreateKernelStack` / `MmDeleteKernelStack` (W2-15) for
  per-thread stacks with guard pages, and `NonPagedPool` safe at
  `DISPATCH_LEVEL` (W2-17) if any DPC/dispatcher helper allocates.
- **Needs from A10:** independent replay and evidence rows for the table in
  section 5, plus mutation checks (e.g. disabling DPC cap, disabling per-thread
  `Held[]`, skipping stack reap).
- **Provides (to A06, A07, A08):** all `ke.h` primitives listed in section 1
  for kernel mode on one CPU.

Assumptions not written in a public header: single CPU; kernel-mode threads
only (no user-mode iret or `MmSwitchAddressSpace` yet); `LONG Priority`
clamped to a small documented range (e.g. `0..31`, idle at `0`); `boot_stack`
remains the stack of thread 0; default kernel stack size chosen by A05 within
A04's W2-15 rounding rule (e.g. 16 KiB usable + 4 KiB guard).

## 8. Limits

This work does **not** implement:
- user-mode threads, processes, `MmSwitchAddressSpace`, or TSS `RSP0` updates
  (A07);
- SMP, APIC, CR8 masking, cross-CPU IPIs, or lock-free work stealing (`M-SMP`);
- priority inheritance on `KMUTEX`, alertable waits, or
  `KeWaitForMultipleObjects`;
- moving `boot_stack` or retiring the low identity map (W2-18);
- closing the 1 % hardware/KVM timer criterion (`M-HW`);
- changing `sdk/include/kamos/ke.h` signatures.

At the end of the later implementation, the strongest labels this slice may
claim are `Implemented`, and `Tested (QEMU)` only for the cases in section 5
that actually ran and passed on both profiles and both CPUs and were replayed
by A10. This note itself claims neither, and authorizes no code.

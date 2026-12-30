<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# A01 review of the Wave 3 A06 methodology note (Object Manager and SE stub)

Date: 2026-12-30. Note reviewed: [`W3-A06-objects.md`](W3-A06-objects.md) (checked against
worktree HEAD `db446d2`). Reviewer: A01 Lead Architect.

**Decision: Methodology accepted, with conditions C1 to C8.**

The note covers the eight methodology sections, keeps `sdk/include/kamos/ob.h` and
`sdk/include/kamos/se.h` frozen, isolates pure C11 logic for host ASan/UBSan testing, handles
`DISPATCH_LEVEL` dereference via `KWORK_ITEM`, preserves `SeAccessCheck` as explicitly
`Stubbed`, and defines mutation checks. **No `ntoskrnl/ob/` or `ntoskrnl/se/` code may start
until the Wave 2 gate closes or an explicit dated founder sequencing waiver is recorded (C1).**
This review is **not** a Wave 2 or Wave 3 gate.

## What was checked

Every factual claim in `W3-A06-objects.md` was verified against the public headers, ADRs,
lock-order contract, and kernel source:

- **`sdk/include/kamos/ob.h`** — Defines opaque `OBJECT_TYPE` and `HANDLE_TABLE` (lines 23–24),
  `OBJECT_TYPE_INITIALIZER` (lines 26–32, with `void (*CloseProcedure)(void *Object, ULONG HandleCount)`),
  `OB_HANDLE_INHERIT` (`0x1u`, line 62), and all 13 `Ob*` functions. Line 52 indeed states
  `/* Up to DISPATCH_LEVEL. */` for `ObReferenceObject`/`ObDereferenceObject`.
  - **Contract gap identified (`ob.h:39` vs `se.h:22`):** `ob.h:39` states that `Descriptor`
    is copied, while `SECURITY_DESCRIPTOR` is opaque (`se.h:22`) and `ObCreateObject` takes no
    `DescriptorSize` parameter. Phase 5 therefore cannot safely copy an arbitrary non-NULL
    `SECURITY_DESCRIPTOR` (see C4).
  - **Error-code alignment:** `ob.h:70` specifies `STATUS_INVALID_HANDLE` for closed, forged,
    stale-generation, or wrong-type handles; `ob.h:75` specifies `STATUS_INVALID_PARAMETER` for
    `GrantedAccess` outside `ValidAccessMask`; `ob.h:92` lists `STATUS_OBJECT_NAME_NOT_FOUND`,
    `STATUS_ACCESS_DENIED`, and `STATUS_INVALID_PARAMETER` for `ObReferenceObjectByName`.
    `sdk/include/kamos/status.h` does **not** define `STATUS_OBJECT_TYPE_MISMATCH`.
- **`sdk/include/kamos/se.h` and `docs/status/se.md`** — `GENERIC_READ` (`0x80000000u`),
  `GENERIC_WRITE` (`0x40000000u`), `GENERIC_EXECUTE` (`0x20000000u`), and `GENERIC_ALL`
  (`0x10000000u`) match (lines 16–19). `SeGetCurrentToken()` (line 36) returns a non-NULL
  static system token (`Stubbed`), and `SeAccessCheck` (lines 44–46) documents `NULL`
  `Descriptor` as unprotected. `docs/status/se.md:7` currently marks `SeAccessCheck` as
  `Planned (will be Stubbed: grants everything until Phase 7)`.
- **`sdk/include/kamos/types.h`** — `ULONG` is `uint32_t` (line 17) and `HANDLE` is `ULONG64`
  (`uint64_t`, line 28). **Width bug identified:** `W3-A06-objects.md:55` describes a **42-bit**
  generation counter (`bits 63:22`), yet line 57 stores `ULONG Gen` (32 bits), which silently
  truncates bits `41:32` (see C2).
- **`docs/adr/0011-pe-visible-abi.md`** — Line 21 confirms handles are opaque, multiples of 4,
  index plus generation, and never a pointer. Line 23 confirms case-insensitive,
  case-preserving paths. **Internal note inconsistency:** `W3-A06-objects.md:82` says
  "ASCII/BMP-folded comparison", whereas line 153 says "ASCII + Latin-1 folding" (see C6).
- **`sdk/include/kamos/ke.h` and `ntoskrnl/ke/ke_sched.c:459-479`** —
  `LOCK_RANK_HANDLE_TABLE` is `10u` (`ke.h:20`) and `LOCK_RANK_NAMESPACE` is `20u` (`ke.h:21`).
  `KWORK_ITEM` (`ke.h:127-136`) and `KeQueueWorkItem` (`ke_sched.c:459-479`) perform no
  allocation, accept up to `DISPATCH_LEVEL`, acquire `KiDispatcherLock` (rank 50), reject
  duplicate queuing via `Item->Queued`, and dispatch onto `KiWorkerThread` (`ke_sched.c:21`)
  at `PASSIVE_LEVEL`.
- **`docs/architecture/lock-order.md`** — Confirms rank 10 (`KMUTEX`, `PASSIVE_LEVEL`), rank
  20 (`KMUTEX`, `PASSIVE_LEVEL`), same-rank ascending address order (`ObDuplicateHandle`,
  lines 31–32), and mutex-before-spinlock ordering (lines 23–24). Because `10 < 20 < 30`,
  holding rank 10 or 20 does not directly trigger the rank-30 `KMUTEX`/spinlock collision,
  **but** `mm_hw_kernel.c` `LockSlots[]` LIFO release remains a real Wave 3 hazard addressed
  by [`RFC-0003`](../../rfc/RFC-0003-kernel-space-lock-rank.md) (see C7).

## Conditions

- **C1. Respect the Wave 2 sequencing gate.** This acceptance covers **methodology only**. Do
  not add code in `ntoskrnl/ob/` or `ntoskrnl/se/` (and do not mark rows `Implemented`) until
  either the Wave 2 gate closes or an explicit dated founder sequencing waiver is recorded. As
  of `db446d2`, `W2-18` is not yet implemented and `W2-19` still awaits A10 replay and C7
  mutations.
- **C2. Fix handle generation field width and `HandleCount` type.** Keep `HANDLE` opaque, a
  multiple of 4 (`bits 1:0 == 0`), slot index in `bits 21:2` with slot `0` reserved so
  `HANDLE 0` is always invalid, and non-zero monotonic generation skipping `0` on wrap
  (`ADR-0011:21`). Change `ULONG Gen` (`W3-A06-objects.md:57`) to `ULONG64 Gen` so a 42-bit
  generation in `bits 63:22` is not truncated (or explicitly limit generation to 32 bits in
  `bits 53:22` with `bits 63:54 == 0`). Match `OB_HEADER.HandleCount` (or its external
  callback argument) to `ob.h:31` (`ULONG HandleCount`), updated safely under lock or atomic
  operations.
- **C3. Enforce `ObDuplicateHandle`, `ObInheritHandles`, and cross-rank lock rules.** In
  `ObDuplicateHandle`, lock once when `Source == Target`, otherwise lock the lower table
  address first (`Source < Target ? Source : Target`, `lock-order.md:31-32`). Validate
  `SourceHandle` (`STATUS_INVALID_HANDLE`) before checking `(DesiredAccess & ~GrantedAccess) != 0`
  (`STATUS_ACCESS_DENIED`). Reject generic bits in handle-table access masks or document that
  only specific rights enter handles (`ob.h:90-91`). In `ObInheritHandles`, reject
  `Source == Target` (`STATUS_INVALID_PARAMETER`) and non-empty `Target`, lock in ascending
  address order, and copy only `OB_HANDLE_INHERIT` (`0x1u`) entries preserving exact `HANDLE`
  values. Never hold rank 10 across `CloseProcedure`, `DeleteProcedure`, `ObDereferenceObject`,
  `ObInsertObject`, or `ObReferenceObjectByName`; never hold rank 20 across `ObInsertHandle`,
  `CloseProcedure`, or `DeleteProcedure`.
- **C4. Keep `SeAccessCheck` explicitly `Stubbed` and contain opaque `SECURITY_DESCRIPTOR`.**
  Do not modify `sdk/include/kamos/ob.h` or `sdk/include/kamos/se.h` (`make headers-check`
  stays `OK`). `SeGetCurrentToken()` returns a static non-NULL sentinel; `SeAccessCheck`
  validates non-NULL `Token`, `Mapping`, and `GrantedAccess` (`STATUS_INVALID_PARAMETER`),
  maps `GENERIC_READ`/`WRITE`/`EXECUTE`/`ALL` via `*Mapping`, clears generic bits, and remains
  labelled **`Stubbed`** in `docs/status/se.md` (zero access-enforcement claims until Phase 7).
  Because `SECURITY_DESCRIPTOR` is opaque (`se.h:22`) and `ObCreateObject` lacks a size
  parameter, Phase 5 accepts `Descriptor == NULL` as unprotected and explicitly rejects any
  non-NULL `Descriptor` with `STATUS_NOT_IMPLEMENTED` (never dereferencing or guessing a byte
  length) until a Phase 7 RFC defines the internal layout.
- **C5. Exact-once deferred delete via embedded `KWORK_ITEM` at `PASSIVE_LEVEL`.** Embed
  `KWORK_ITEM` in `OB_HEADER` (no allocation on deref). Update `RefCount` with acquire-release
  atomics; stop with `KAMOS_STOP_ASSERTION_FAILED` on bad magic, underflow (`<= 0`), or
  overflow. At `PASSIVE_LEVEL`, invoke `Type->DeleteProcedure(body)` outside all Ob locks and
  free `OB_HEADER`. Above `PASSIVE_LEVEL`, call `KeQueueWorkItem(&hdr->WorkItem)` and stop
  with `KAMOS_STOP_ASSERTION_FAILED` if it returns `false`. Document that
  `ObDereferenceObject` must never be called while holding any lock of rank `>= 50` (because
  `KeQueueWorkItem` takes `KiDispatcherLock`, rank 50). Assert
  `KeGetCurrentIrql() == PASSIVE_LEVEL` in the work-item routine.
- **C6. Align `NTSTATUS` codes and pick one exact case-folding scope.** Use only existing
  `sdk/include/kamos/status.h` constants: `STATUS_INVALID_HANDLE` for closed, forged,
  stale-generation, or wrong-type handles in `ObReferenceObjectByHandle`, `ObCloseHandle`, and
  `ObDuplicateHandle` (`ob.h:70`); `STATUS_INVALID_PARAMETER` for `GrantedAccess` outside
  `ValidAccessMask` in `ObInsertHandle` (`ob.h:75`), NULL out-pointers, and `Type` mismatch in
  `ObReferenceObjectByName` (`ob.h:92`); `STATUS_OBJECT_NAME_COLLISION` for duplicate namespace
  insert. Reconcile lines 82 vs 153 of `W3-A06-objects.md` by choosing **one** exact folding
  table (e.g., ASCII + Latin-1, or ASCII-only for Slice 1), validating leading `\`, rejecting
  trailing `\`, `\\`, odd `Length`, embedded NUL, and oversize paths, and recording the folding
  limit in `docs/status/ob.md`.
- **C7. Track `RFC-0003` before concurrent Wave 3 handle-table growth.** Reference
  [`RFC-0003`](../../rfc/RFC-0003-kernel-space-lock-rank.md) for the two Wave 3 lock fixes
  (promoting `KernelSpace.Lock` to rank 40 and replacing `mm_hw_kernel.c` `LockSlots[]` LIFO
  release). Until `RFC-0003` lands, keep handle-table growth allocations outside rank 10 (or
  use fixed/pre-grown capacity in Slice 1) so preempted concurrent calls cannot trip
  `LockSlots[]`.
- **C8. Verification, `tests/ob/mutation-check.sh`, and A10 replay.** Host unit tests
  (`tests/ob/host/test_ob.c`) must pass under GCC and Clang with ASan/UBSan
  (`make test-host`), and in-kernel QEMU tests must pass all 4 cells on pinned-compiler CI
  (verifying deferred delete runs strictly on `KiWorkerThread` at `PASSIVE_LEVEL` exactly once
  with 0 pool leaks, and `ObDuplicateHandle` passes both `(A, B)` and `(B, A)` lock orders).
  `tests/ob/mutation-check.sh` must kill at least: (1) removing the generation check,
  (2) removing `(Desired & ~Granted)`, (3) skipping ascending address ordering in
  `ObDuplicateHandle`, (4) invoking `DeleteProcedure` at `DISPATCH_LEVEL`, and (5) removing
  the `ValidAccessMask` check in `ObInsertHandle`. No `Tested (QEMU)` label before A10
  independent replay.

## Answers

1. **Two Wave 3 lock issues from `inbox/A01.md`.** Decided in
   [`RFC-0003`](../../rfc/RFC-0003-kernel-space-lock-rank.md): `KernelSpace.Lock` moves to
   rank `40` (`LOCK_RANK_KERNEL_SPACE`), and `arch/x86_64/mm/mm_hw_kernel.c` drops LIFO
   `LockSlots[]` in favour of 3 static spinlock records plus an embedded `KMUTEX` per
   `ADDRESS_SPACE`.
2. **Pre-existing `ob.h` / `se.h` signatures.** No header changes authorized in this review.

## Limits

- This review approves **methodology only** and authorizes no code before C1 is cleared.
- It makes no claim of real ACL enforcement (`SeAccessCheck` stays `Stubbed`), no symbolic
  links (`\??\`), no full Unicode collation, no process/syscall layer (A07), and no A10 replay
  or gate signature.

## Addendum (2026-12-30): founder sequencing waiver

The original decision and C1 text above stand unedited and are not backdated. On 2026-12-30,
the founder recorded an explicit dated sequencing waiver in
[`docs/coordination/tasks/W3-A06-waiver.md`](../tasks/W3-A06-waiver.md) (`main` at
`c1bb68b`, CI run `52728261896` `success`, `Mutation checks` run `52726436474` on `658b1ca`
8/8 MM + 4/4 KE C7 + 2/2 HAL W2-18 C8 `KILLED`, CI only Linux TCG; `gate-wave2-prep.md`
unsigned):

- **C1 cleared for `ntoskrnl/ob/` and `ntoskrnl/se/` only**, while `G-W2` remains **OPEN**
  and unsigned. This does not clear `W3-A07` C1, authorize `sdk/include/` edits, or replace
  independent local A10 replay.
- **C6 case-folding settled to ASCII-only (`'A'..'Z'` -> `'a'..'z'`) for Phase 5** (Slice 1),
  with case-preserving UTF-16 storage and no Latin-1 or full Unicode collation yet; record
  this limit in `docs/status/ob.md` when implemented.
- **C7 satisfied** by [`RFC-0003`](../../rfc/RFC-0003-kernel-space-lock-rank.md) merged on
  `main` at `f0f8ec2` (cleanup and `mm mutex_pool_rank` at `6632578`).

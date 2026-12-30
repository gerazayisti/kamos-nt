<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Wave 3 methodology: Object Manager, handle tables, namespace, and SE stub (A06)

Date: 2026-12-30. Owner: A06 (`ntoskrnl/ob/`, `ntoskrnl/se/`).
Status: **Drafted, awaiting A01 acceptance and Wave 2 gate before any code.**

## 1. Goal in observable terms

Once accepted and implemented (Phase 5 / v0.1 acceptance criterion 6):
- Every function in `sdk/include/kamos/ob.h` and `sdk/include/kamos/se.h` is defined once with no
  signature changes (`make headers-check` remains `OK`).
- Host unit tests (`tests/ob/host/test_ob.c`) pass under GCC and Clang with ASan and UBSan
  (`make test-host`), covering object types, reference counting, deferred deletion, handle tables
  (opaque multiples of 4 with index + generation), access masks, inheritance, duplication across
  two tables, and case-insensitive / case-preserving namespace lookup.
- In-kernel QEMU tests (`tests/hal/all.manifest` or dedicated `ob` suite) verify:
  - A closed, forged, wrong-type, or stale-generation handle returns `STATUS_INVALID_HANDLE`.
  - A handle request exceeding granted access returns `STATUS_ACCESS_DENIED`.
  - `ObDereferenceObject` invoked at `DISPATCH_LEVEL` defers `DeleteProcedure` via `KWORK_ITEM`
    to the system worker thread at `PASSIVE_LEVEL`, running deletion **exactly once**.
  - `ObDuplicateHandle` locks two tables in ascending address order (rank 10) with zero lock-rank
    violations.
  - `ObReferenceObjectByName` maps generic rights via `GenericMapping` and calls
    `SeAccessCheck(Descriptor, SeGetCurrentToken(), ...)` (currently stubbed to grant all mapped
    rights and labelled `Stubbed` in `docs/status/se.md`).

## 2. Approach

Both `ob` and `se` are pure C11 modules written with an explicit allocator/lock/work-item seam so
the entire logic runs natively under host ASan/UBSan (`tests/ob/host/`) and links unchanged into the
kernel (`ntoskrnl/ob/`, `ntoskrnl/se/`) on top of W2-19 (`ke.h`) and W2-17 (`mm.h`).

**Object headers and lifetime (`ntoskrnl/ob/ob_object.c`).**
- Each object is allocated as `[OB_HEADER][caller body]` from `NonPagedPool` (`'OBHD'`) so
  `ObReferenceObject` and `ObDereferenceObject` are safe up to `DISPATCH_LEVEL` (no paging, no
  mutex, atomic reference count).
- `OB_HEADER` holds: magic (`'OBHT'`), `OBJECT_TYPE *Type`, atomic `LONG64 RefCount`,
  `LONG64 HandleCount`, `SIZE_T BodySize`, copied `SECURITY_DESCRIPTOR *Descriptor` (NULL if
  unprotected — Phase 5 treats descriptors as opaque copy-if-present), and an embedded `KWORK_ITEM`
  for deferred destruction.
- When `RefCount` drops from `1` to `0`:
  - At `PASSIVE_LEVEL`: invoke `Type->DeleteProcedure(body)` immediately, free descriptor copy and
    object block.
  - Above `PASSIVE_LEVEL` (e.g. `DISPATCH_LEVEL`): queue the embedded `KWORK_ITEM` via
    `KeQueueWorkItem` (no allocation!) so deletion executes at `PASSIVE_LEVEL` on `KiWorkerThread`.
  - Underflow (`RefCount <= 0` on deref) or bad magic stops with `KAMOS_STOP_ASSERTION_FAILED`.

**Handle tables (`ntoskrnl/ob/ob_handle.c`).**
- Per ADR-0011, handles are opaque `HANDLE` values, **never pointers**, and **multiples of 4**
  (bits `1:0` always `0`, reserved):
  - bits `1:0`: `00` (multiple of 4)
  - bits `21:2`: slot index (`0 .. MAX_SLOTS - 1`, rejecting `0` or using slot 1+ so `HANDLE 0` is
    always invalid)
  - bits `63:22`: monotonic non-zero generation counter per slot (42 bits; on wrap skip `0` —
    never reuses an open or recently closed handle value)
- Each slot stores `void *Object`, `ACCESS_MASK GrantedAccess`, `ULONG Attributes`, `ULONG Gen`,
  `BOOLEAN InUse`.
- Each `HANDLE_TABLE` owns a `KMUTEX` at `LOCK_RANK_HANDLE_TABLE` (rank 10, `PASSIVE_LEVEL` only).
- **Important Wave 2 cross-owner precondition (`inbox/A01.md`, 2026-12-30):** holding a rank-10
  `KMUTEX` and calling `MmAllocatePool` currently collides with `KernelSpace.Lock` (spinlock at
  rank 30) only when a rank-30 `KMUTEX` is held — rank 10 < rank 30, so handle-table mutexes do
  not trip the rank-30 mutex/spinlock collision, **except** `mm_hw_kernel.c` `LockSlots[]` should
  be verified before preempted concurrent table growth (mitigation: allocate any expanded table
  array *outside* rank 10 or keep fixed/pre-grown capacity in Slice 1).
- `ObDuplicateHandle(Source, SourceHandle, Target, DesiredAccess, TargetHandle)`:
  - If `Source == Target`: lock once.
  - Otherwise lock `(Source < Target ? Source : Target)` first, then the higher address
    (`lock-order.md` same-rank rule).
  - Verify `DesiredAccess` is a subset of `SourceEntry.GrantedAccess` (`(Desired & ~Granted) == 0`),
    otherwise return `STATUS_ACCESS_DENIED`.
  - Release locks before calling `ObDereferenceObject` on error paths if needed.
- `ObInheritHandles(Source, Target)`: locks in address order, asserts `Target` is empty, copies
  entries with `OB_HANDLE_INHERIT` preserving the exact `HANDLE` value (slot index + generation)
  and incrementing `RefCount` and `HandleCount`.
- `ObCloseHandle` / `ObDestroyHandleTable`: increments slot generation on close, invokes
  `Type->CloseProcedure(body, newHandleCount)` outside the table lock, then `ObDereferenceObject`.

**Namespace (`ntoskrnl/ob/ob_namespace.c`).**
- Flat or slash-delimited (`\`) UTF-16 object directory protected by a single `KMUTEX` at
  `LOCK_RANK_NAMESPACE` (rank 20, `PASSIVE_LEVEL`).
- Stores original UTF-16 spelling (case-preserving) alongside ASCII/BMP-folded comparison
  (case-insensitive, matching ADR-0011; full Unicode collation deferred beyond v0.1 and documented
  in section 8).
- Rejects empty paths, leading-backslash violations, embedded NUL, and paths exceeding a fixed
  maximum byte length with `STATUS_INVALID_PARAMETER`.
- Duplicate insert (case-insensitive match) returns `STATUS_OBJECT_NAME_COLLISION`.
- `ObInsertObject` adds the namespace's own reference (`RefCount++`).
- `ObReferenceObjectByName` searches under rank 20, calls `SeAccessCheck` with
  `SeGetCurrentToken()` and the type's `GenericMapping`, references the object before dropping
  rank 20, and returns `*GrantedAccess`.

**Security stub (`ntoskrnl/se/se_stub.c`).**
- `SeGetCurrentToken()` returns a static non-NULL system token sentinel.
- `SeAccessCheck(Descriptor, Token, DesiredAccess, Mapping, GrantedAccess)`:
  - Validates `Token != NULL`, `Mapping != NULL`, `GrantedAccess != NULL`
    (`STATUS_INVALID_PARAMETER` otherwise).
  - Maps `GENERIC_READ`, `GENERIC_WRITE`, `GENERIC_EXECUTE`, `GENERIC_ALL` using `*Mapping` and
    clears the generic bits.
  - Grants the mapped mask unconditionally until Phase 7 (explicitly marked `Stubbed` in
    `docs/status/se.md`; no claim of access enforcement yet).

Sources allowed by ADR-0012: `docs/adr/0007-status-codes.md`, `docs/adr/0008-naming.md`,
`docs/adr/0009-irql.md`, `docs/adr/0011-pe-visible-abi.md`,
`docs/rfc/RFC-0001-phase0-contract-gaps.md`, `docs/architecture/lock-order.md`,
`sdk/include/kamos/ob.h`, `sdk/include/kamos/se.h`, `sdk/include/kamos/ke.h`.

## 3. Alternatives rejected

- **Encoding object pointers inside `HANDLE` values.** Rejected by ADR-0011 and security hygiene:
  leaks kernel addresses, prevents stale-handle detection after free, and violates opaque handle
  rules.
- **Holding `LOCK_RANK_HANDLE_TABLE` across `DeleteProcedure` or `CloseProcedure`.** Rejected
  because a delete/close callback may acquire other locks or destroy nested objects, risking lock
  inversions and deadlocks.
- **Requiring `ObDereferenceObject` at `PASSIVE_LEVEL` only.** Rejected by `ob.h:52` ("Up to
  `DISPATCH_LEVEL`"): freeing must defer cleanly via W2-19's `KWORK_ITEM`.
- **Implementing real ACLs in Phase 5.** Rejected to keep vertical slices small; `se.h` defines the
  frozen seam so Phase 7 drops in real tokens/ACLs without touching `ob`.

## 4. Order of work

No code until Wave 2 closes (or explicit founder/A01 waiver) and A01 accepts this note. Then:
1. **`ntoskrnl/se/se_stub.c` + `ob_object.c`** (types, create, ref/deref, deferred delete via
   `KWORK_ITEM`) + host tests.
2. **`ntoskrnl/ob/ob_handle.c`** (create/destroy table, insert, reference by handle, close,
   duplicate with address-ordered rank-10 locks, inherit preserving handle values) + host tests.
3. **`ntoskrnl/ob/ob_namespace.c`** (insert, case-insensitive/case-preserving lookup with
   `SeAccessCheck`) + host tests.
4. **Kernel integration & QEMU suite (`tests/hal/all.manifest` + `tests/ob/mutation-check.sh`)**
   exercising deferred delete from `DISPATCH_LEVEL` on `KiWorkerThread` and lock-rank order.

## 5. Verification

| Deliverable | Test | Layer | Oracle | Evidence |
|---|---|---|---|---|
| Handle opacity & generation | `test_ob` (`handles`) | host + QEMU | Handle `% 4 == 0`; closed, forged, wrong-type, and stale-generation handles return `STATUS_INVALID_PARAMETER`/`STATUS_INVALID_HANDLE`; 1000 close/reopen cycles never recycle old handle | `ob handles: closed/forged/stale rejected, mod-4 OK` |
| Exact-once deferred delete | `test_ob` (`deferred_delete`) | host + QEMU | Dropping last ref at `DISPATCH_LEVEL` leaves `DeleteCount == 0` until worker runs, then `DeleteCount == 1` at `PASSIVE_LEVEL` on `KiWorkerThread` with 0 pool leaks | `ob deferred_delete: deleted once at PASSIVE on worker` |
| Access mask & duplicate | `test_ob` (`access_dup`) | host + QEMU | `GrantedAccess` outside `ValidAccessMask` -> `STATUS_INVALID_PARAMETER`; `ObDuplicateHandle` widening rights -> `STATUS_ACCESS_DENIED`; cross-order `(A,B)` and `(B,A)` duplicates trip 0 lock-rank violations | `ob access_dup: rights enforced, rank-10 order OK` |
| Inheritance | `test_ob` (`inherit`) | host | Only `OB_HANDLE_INHERIT` handles copied; exact handle values preserved; destroying parent leaves child reference valid | `ob inherit: inherit flag and refcounts OK` |
| Namespace & SE stub | `test_ob` (`namespace`) | host + QEMU | `\Base\Obj` found via `\base\obj`; duplicate returns `STATUS_OBJECT_NAME_COLLISION`; `GENERIC_READ` mapped via `GenericMapping`; `SeAccessCheck` called | `ob namespace: CI/CP lookup, collision, generic map OK` |
| Mutation checks | `tests/ob/mutation-check.sh` | host | Removing generation check, removing `Desired & ~Granted` check, skipping address ordering, or calling `DeleteProcedure` at `DISPATCH_LEVEL` are each killed | `ob mutation: all killed` |

## 6. Risks

- **Lock-order collision with `LOCK_RANK_HANDLE_TABLE` (10) vs `LOCK_RANK_NAMESPACE` (20) vs
  `KernelSpace.Lock` (30).** Mitigation: never call `ObInsertObject`/`ObReferenceObjectByName`
  while holding a handle table lock; never hold rank 20 while calling `ObInsertHandle`; test both
  `(A, B)` and `(B, A)` in `ObDuplicateHandle`.
- **Use-after-free on `CloseProcedure`/`DeleteProcedure`.** Mitigation: `CloseProcedure` runs
  while the caller still holds the handle's reference; `ObDereferenceObject` drops it only after
  `CloseProcedure` returns.
- **Unicode case folding scope.** ASCII + Latin-1 folding handles all Kamos-NT v0.1 paths
  (`\??\C:\...`); full Unicode case mapping table is explicitly deferred to a later wave.
- **Generation counter wrap.** 42 bits (> 4 trillion closes per slot) cannot wrap during v0.1; code
  still skips generation `0`.

## 7. Interfaces

- **Needs from A01:** acceptance of this methodology note; decision on the two Wave 3 lock items
  logged in `inbox/A01.md` (distinct rank for `KernelSpace.Lock` vs `KMUTEX` rank 30, and
  `mm_hw_kernel.c` `LockSlots[]` LIFO check).
- **Needs from A04:** `NonPagedPool` (`MmAllocatePool`/`MmFreePool`) safe up to `DISPATCH_LEVEL`
  (W2-17, already merged).
- **Needs from A05:** `KMUTEX` (W2-19), `KWORK_ITEM` (W2-19), `KeGetCurrentIrql` (W2-14).
- **Provides (to A07, A08):** `sdk/include/kamos/ob.h` and stubbed `sdk/include/kamos/se.h`.

## 8. Limits

This work does **not**:
- enforce real ACLs or privilege checks (`SeAccessCheck` stays `Stubbed` until Phase 7);
- implement directory enumeration, symbolic links (`\??\`), or full Unicode Simple Case Folding;
- implement processes, user threads, or syscall dispatch (A07);
- claim `Tested (QEMU)` before A10 independent replay.

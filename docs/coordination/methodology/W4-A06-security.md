<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Wave 4 methodology: Security Reference Monitor (Phase 7, A06)

Date: 2026-12-31. Owner: A06 (`ntoskrnl/se/`, `ntoskrnl/ob/` integration).
Status: **Drafted, awaiting A01 acceptance and gate/waiver sequencing before any code.**

Both `G-W2` ([`gate-wave2-prep.md`](../../reports/gate-wave2-prep.md)) and `G-W3`
([`gate-wave3-prep.md`](../../reports/gate-wave3-prep.md)) remain **OPEN and UNSIGNED**.
No `ntoskrnl/se/` or `ntoskrnl/ob/` Phase 7 code may start until A01 accepts this note **and**
either `G-W2`/`G-W3` close or the founder issues an explicit dated sequencing waiver for `W4-A06`.
Until then, `SeGetCurrentToken` and `SeAccessCheck` remain **`Stubbed`** in
[`docs/status/se.md`](../../status/se.md).

## 1. Goal in observable terms

Once accepted, authorized, and implemented (Phase 7, threat model boundary `B3`):
- `SeGetCurrentToken()` and `SeAccessCheck()` keep their existing signatures in
  [`sdk/include/kamos/se.h`](../../../sdk/include/kamos/se.h) (`make headers-check` stays `OK`),
  and the unconditional-allow stub in
  [`ntoskrnl/se/se_stub.c`](../../../ntoskrnl/se/se_stub.c) is replaced by a real token, SID,
  DACL, and access-check implementation.
- `ObCreateObject()` copies and stores a validated `SECURITY_DESCRIPTOR` (removing the
  `Descriptor != NULL -> STATUS_NOT_IMPLEMENTED` guard in
  [`ntoskrnl/ob/ob_object.c`](../../../ntoskrnl/ob/ob_object.c)), and
  `ObReferenceObjectByName()` passes `hdr->Descriptor` instead of `NULL` to `SeAccessCheck()`
  ([`ntoskrnl/ob/ob_namespace.c`](../../../ntoskrnl/ob/ob_namespace.c)).
- Host unit tests (`tests/se/host/test_se.c`) pass under GCC and Clang with ASan and UBSan
  (`make test-host`), covering SID validation/equality, token creation/destruction, descriptor
  and ACL bounds checking, NULL vs empty DACL semantics, deny-before-allow evaluation, generic
  rights mapping without bit leakage, and `OB` descriptor copy/lifetime.
- In-kernel QEMU tests (`hal/ktest/test_se.c` via `tests/hal/all.manifest`) verify:
  - A restricted user token opening a System-only named object fails with `STATUS_ACCESS_DENIED`.
  - A token holding an allowed group SID succeeds with exact mapped `*GrantedAccess`.
  - A token explicitly listed in an `ACCESS_DENIED` ACE is rejected even when also granted by an
    `ACCESS_ALLOWED` ACE.
  - A present empty DACL denies every non-zero request, while a `NULL` descriptor or absent
    (`NULL`) DACL allows mapped access.
  - Kernel threads without an `EPROCESS` still receive non-NULL `SeSystemToken`, while a user
    process receives its assigned restricted primary token.
- Mutation checks (`tests/se/mutation-check.sh`) kill every planted defect listed in section 5.

## 2. Approach

`se` is implemented as pure C11 freestanding logic in `ntoskrnl/se/` using an explicit ops seam
(`SE_OPS`: `Alloc`, `Free`, `GetIrql`, `GetCurrentTokenOverride`, `BugCheck`) mirroring
`OB_OPS` in [`ntoskrnl/ob/ob_internal.h`](../../../ntoskrnl/ob/ob_internal.h), so the exact same
code compiles under host ASan/UBSan (`tests/se/host/`) and into the kernel.

**Data structures (immutable after creation — zero new lock ranks).**
- **`SE_SID`**: fixed-size value struct (`UCHAR Revision` = `1`, `UCHAR SubAuthorityCount`
  `1..8`, `UCHAR IdentifierAuthority[6]`, `ULONG SubAuthority[8]`). No nested heap pointers.
  Well-known SIDs initialized at boot: Local System (`S-1-5-18`), Administrators (`S-1-5-32-544`),
  and Everyone/World (`S-1-1-0`).
- **`ACCESS_TOKEN`**: opaque immutable object allocated from `NonPagedPool` (`'SETK'`), carrying
  `Magic`, `Kind` (system vs primary user), `UserSid`, `GroupCount` (`0..16`), `Groups[16]`,
  `OwnerSid`, and atomic `LONG64 RefCount` (or owned for the lifetime of `EPROCESS`, destroyed
  only after process teardown at `PASSIVE_LEVEL`). Because tokens are immutable once published,
  `SeGetCurrentToken()` and `SeAccessCheck()` acquire **no locks** and cannot invert with ranks
  10–70 in [`lock-order.md`](../../architecture/lock-order.md).
- **Self-contained `SECURITY_DESCRIPTOR`**: opaque header carrying `Magic` (`'SESD'`), `Revision`
  (`1`), `TotalSize` (bounded by `SE_MAX_DESCRIPTOR_SIZE`, 4096 bytes), `Flags`
  (`SE_SD_DACL_PRESENT`), `OwnerSid`, `DaclOffset`, and `DaclSize`. Because `TotalSize` is
  self-describing and verified against `SE_MAX_DESCRIPTOR_SIZE` and overflow-safe offset checks,
  `ObCreateObject()` can copy the exact validated byte span without changing the existing
  `ObCreateObject(Type, BodySize, Descriptor, Object)` signature in `ob.h`.
- **DACL and ACEs**: contiguous header (`Magic`, `Revision` = `1`, `AceCount`, `AclSize`)
  followed by packed `SE_ACE` records (`Type`: `SE_ACE_TYPE_ACCESS_ALLOWED` or
  `SE_ACE_TYPE_ACCESS_DENIED`, `Flags`, `Size`, `ACCESS_MASK Mask`, `SE_SID Sid`).

**`SeAccessCheck` evaluation algorithm (fail-closed).**
1. Reject `Token == NULL`, `Mapping == NULL`, `GrantedAccess == NULL`, or invalid `Token->Magic`
   with `STATUS_INVALID_PARAMETER` (zero `*GrantedAccess` when non-NULL).
2. Map `GENERIC_READ`, `GENERIC_WRITE`, `GENERIC_EXECUTE`, `GENERIC_ALL` in `DesiredAccess`
   using `*Mapping`, then mask off all generic bits (`0xF0000000u`). If the mapped mask is `0`,
   set `*GrantedAccess = 0` and return `STATUS_SUCCESS`.
3. If `Descriptor == NULL` (unprotected object per `se.h:40`), set `*GrantedAccess = mapped`,
   return `STATUS_SUCCESS`.
4. Validate `Descriptor` thoroughly (`Magic`, `Revision`, `TotalSize`, `OwnerSid` bounds,
   overflow-safe `DaclOffset + DaclSize <= TotalSize`, every ACE aligned and bounded inside
   `DaclSize`, known ACE types only, valid `SE_SID`s). Any validation failure returns
   `STATUS_INVALID_PARAMETER` (fail-closed; never grants access).
5. If `(Descriptor->Flags & SE_SD_DACL_PRESENT) == 0` (**NULL DACL**), set
   `*GrantedAccess = mapped` and return `STATUS_SUCCESS`.
6. **Present DACL (two-pass deny-first):**
   - Pass 1 (deny): for every `SE_ACE_TYPE_ACCESS_DENIED` ACE whose `Sid` matches
     `Token->UserSid` or any `Token->Groups[i]`, map generic bits in `Ace->Mask` and strip
     generic bits. If `(mapped & aceMask) != 0`, set `*GrantedAccess = 0` and return
     `STATUS_ACCESS_DENIED`.
   - Pass 2 (allow): accumulate `granted |= (remaining & aceMask); remaining &= ~aceMask;` for
     every matching `SE_ACE_TYPE_ACCESS_ALLOWED` ACE.
   - If `remaining != 0` (including a present empty DACL where `AceCount == 0`), set
     `*GrantedAccess = 0` and return `STATUS_ACCESS_DENIED`.
   - Otherwise set `*GrantedAccess = granted` (generic bits guaranteed clear) and return
     `STATUS_SUCCESS`.
   - No implicit bypass for `SeSystemToken`: kernel objects must either carry `Descriptor == NULL`
     or grant System explicitly, keeping ACL evaluation uniform and testable.

**`SeGetCurrentToken` resolution.**
- `SE_OPS.GetCurrentTokenOverride()` queries the active process token (`EPROCESS->Token` once
  A07 adds it). When `NULL` (boot, idle, worker, or ktest kernel thread with no `EPROCESS`),
  `SeGetCurrentToken()` returns static immutable `SeSystemToken` (`S-1-5-18`, group
  `S-1-5-32-544`). It never returns `NULL` (`se.h:32`).

**`OB` integration.**
- `OB_HEADER` adds `SECURITY_DESCRIPTOR *Descriptor` (allocated/copied via
  `SeCaptureSecurityDescriptor` in `ObiCreateObject`, freed in `ObiDestroyObject` using tag
  `'OBSD'` / `'SESD'`, keeping `sizeof(OB_HEADER) % 16 == 0`).
- `ObiReferenceObjectByName` passes `hdr->Descriptor` to `SeAccessCheck` while holding rank 20
  (`SeAccessCheck` takes no locks and performs no allocation).
- Existing callers passing `Descriptor == NULL` keep identical behaviour.

Sources allowed by ADR-0012:
- Microsoft Learn public documentation: *AccessCheck*, *How DACLs Control Access to an Object*,
  *Security Descriptors*, *Security Identifiers (SIDs)*.
- `[MS-DTYP]` section 2.4.2 (SID), section 2.4.4 (ACL), section 2.4.5 (ACE) for conceptual
  semantics only (internal binary layout is a clean-room Kamos-NT design).
- Project contracts: [`ADR-0007`](../../adr/0007-status-codes.md),
  [`ADR-0009`](../../adr/0009-irql.md), [`ADR-0012`](../../adr/0012-compatibility-and-clean-room.md),
  [`lock-order.md`](../../architecture/lock-order.md),
  [`threat-model.md`](../../security/threat-model.md) (B3),
  [`sdk/include/kamos/se.h`](../../../sdk/include/kamos/se.h),
  [`sdk/include/kamos/ob.h`](../../../sdk/include/kamos/ob.h).

## 3. Alternatives rejected

- **Mutable tokens and descriptors guarded by a new `KMUTEX` rank.** Rejected: introduces lock
  ordering risk with `LOCK_RANK_NAMESPACE` (20) inside `ObiReferenceObjectByName` and blocks any
  future check above `PASSIVE_LEVEL`, with zero benefit for Phase 7.
- **Single-pass DACL walk without deny-first validation.** Rejected: a caller-supplied or
  non-canonical descriptor with an `ACCESS_ALLOWED` ACE before an `ACCESS_DENIED` ACE would
  grant access that the deny ACE meant to forbid. Two-pass deny-first guarantees deny always wins.
- **Unconditional god-mode bypass for `SeSystemToken`.** Rejected: hides missing ACEs on kernel
  objects and prevents negative ACL testing under kernel threads.
- **Changing `ObCreateObject`'s signature to add a `DescriptorSize` parameter.** Rejected: breaks
  the frozen early `ob.h` contract and all existing callers; a self-describing, bounds-checked
  `SECURITY_DESCRIPTOR` header avoids any `ob.h` signature churn.
- **Adding full Windows wire-format self-relative SD parsing and privileges in Phase 7.**
  Rejected: out of scope until user-mode security APIs exist; keeping Phase 7 focused on SIDs,
  tokens, DACLs, and `SeAccessCheck` yields a small, auditable, host-fuzzable core.

## 4. Order of work

No code before A01 accepts this note and `G-W2`/`G-W3` sequencing is cleared. Then:
1. **Contract update (A01):** approve minimal builder/helper declarations in `sdk/include/kamos/se.h`
   (see section 7) — no changes to existing `SeGetCurrentToken` / `SeAccessCheck` signatures.
2. **Slice 1 — pure host core (`ntoskrnl/se/se_core.c`, `se_internal.h`, `tests/se/host/test_se.c`):**
   SID helpers, immutable tokens, descriptor/DACL validator and builders, two-pass
   `SeAccessCheck`, replacing `se_stub.c` behind the `SE_OPS` seam; tested with GCC and Clang
   ASan/UBSan.
3. **Slice 2 — kernel binding + `OB` wiring (`se_kernel.c`, `ob_internal.h`, `ob_object.c`,
   `ob_namespace.c`):** copy `Descriptor` in `ObiCreateObject`, free in `ObiDestroyObject`, pass
   `hdr->Descriptor` in `ObiReferenceObjectByName`, wire `SeGetCurrentToken()` to A07's
   `EPROCESS->Token` hook (falling back to `SeSystemToken`).
4. **Slice 3 — QEMU suite + mutation harness (`hal/ktest/test_se.c`, `tests/hal/all.manifest`,
   `tests/se/mutation-check.sh`):** end-to-end checks on `qemu64`/`max` × `debug`/`release` and
   mutation checks (plus CI job wired via A02).

## 5. Verification

| Deliverable | Test | Layer | Oracle | Evidence |
|---|---|---|---|---|
| SID & descriptor bounds | `test_se` (`validate`) | host (GCC+Clang ASan/UBSan) | Malformed magic, revision, `SubAuthorityCount > 8`, overflowing `DaclOffset + DaclSize`, truncated ACE, and unknown ACE type all return `STATUS_INVALID_PARAMETER` with `*GrantedAccess == 0` | `se validate: malformed SD/ACL/SID rejected` |
| NULL vs empty DACL | `test_se` (`dacl_empty`) | host + QEMU | `Descriptor == NULL` and `DACL` absent allow mapped rights; present DACL with `AceCount == 0` returns `STATUS_ACCESS_DENIED` | `se dacl_empty: NULL allows, empty denies` |
| Deny-first semantics | `test_se` (`deny_order`) | host + QEMU | Both deny-before-allow and allow-before-deny DACLs deny the overlapping bit and return `STATUS_ACCESS_DENIED` | `se deny_order: deny overrides allow in any order` |
| Generic mapping & no leak | `test_se` (`generic_map`) | host + QEMU | `GENERIC_READ`/`WRITE`/`EXECUTE`/`ALL` map via `Mapping`; `(*GrantedAccess & 0xF0000000u) == 0`; partial missing right denies the whole request | `se generic_map: mapped cleanly, no generic bits leaked` |
| OB descriptor copy & enforce | `test_se` (`ob_enforce`) | host + QEMU | Mutating caller SD buffer after `ObCreateObject` does not alter enforcement; restricted token opening protected named object returns `STATUS_ACCESS_DENIED`; pool leak counter = 0 after destroy | `se ob_enforce: SD copied, denied, 0 leaks` |
| Token resolution | `test_se` (`token`) | QEMU | Kernel thread gets `SeSystemToken`; user process assigned restricted token gets denied on System-only object and allowed on World-readable object | `se token: kernel vs user token enforced` |
| Mutation checks | `tests/se/mutation-check.sh` | host + QEMU | (M1) ignore deny ACEs, (M2) allow-before-deny short-circuit, (M3) empty DACL treated as NULL, (M4) leak generic bits, (M5) pass `NULL` SD in `ObiReferenceObjectByName`, (M6) skip `DaclOffset + DaclSize` overflow check — all `KILLED` | `se mutation: 6/6 killed` |

## 6. Risks

- **Integer overflow or OOB read on hostile descriptors.** Mitigation: `SIZE_T` checked
  arithmetic for `DaclOffset + DaclSize` and every ACE walk; `TotalSize <= SE_MAX_DESCRIPTOR_SIZE`;
  ASan/UBSan host tests and targeted malformed inputs.
- **Empty DACL confused with absent (NULL) DACL.** Mitigation: explicit `SE_SD_DACL_PRESENT` flag;
  dedicated positive/negative test and mutation M3.
- **Allow-before-deny bypass.** Mitigation: two-pass deny-first evaluation; mutation M2.
- **Use-after-free on `OB_HEADER.Descriptor` or `EPROCESS.Token`.** Mitigation: `ObCreateObject`
  copies the descriptor into its own pool allocation freed only in `ObiDestroyObject` after
  `RefCount` reaches 0; `EPROCESS.Token` lives until `PspFreeProcess`.
- **Breaking existing Wave 3 tests.** Mitigation: existing objects created with
  `Descriptor == NULL` remain unprotected (`STATUS_SUCCESS` after mapping), so `ob` and `ps`
  suites keep passing unchanged while new `se` tests enforce real DACLs.
- **Cross-owner coupling with A07 (`EPROCESS.Token`).** Mitigation: `SE_OPS` defaults to
  `SeSystemToken` when no override is registered, allowing Slice 1 and Slice 2 host/OB tests
  before A07 wires process tokens.

## 7. Interfaces

- **Needs from A01 (`sdk/include/kamos/se.h`, `status.h`):**
  - Review and accept this note.
  - Approve minimal additive declarations in `sdk/include/kamos/se.h` for `SE_SID`, well-known
    SID getters, token create/destroy/reference helpers, and descriptor builder/destroy helpers
    (preserving `SeGetCurrentToken` and `SeAccessCheck` signatures untouched).
  - Confirm whether Phase 7 uses existing `STATUS_INVALID_PARAMETER` / `STATUS_ACCESS_DENIED` or
    adds `[MS-ERREF]` codes (`STATUS_INVALID_SECURITY_DESCR`, `STATUS_INVALID_ACL`,
    `STATUS_INVALID_SID`) to `sdk/include/kamos/status.h`.
  - Confirm explicit sequencing decision (wait for `G-W2`/`G-W3` or issue a dated waiver).
- **Needs from A07 (`ntoskrnl/ps/`):**
  - Optional `ACCESS_TOKEN *Token` field on `struct _EPROCESS` (requested in `inbox/A07.md`),
    assigned a restricted default user token on `PsCreateProcessFromImage` and destroyed on
    `PspFreeProcess`, plus a small getter invoked by `se_kernel.c`.
- **Needs from A04 (`mm.h`) and A05 (`ke.h`):** `NonPagedPool` (`MmAllocatePool`/`MmFreePool`),
  `KeGetCurrentIrql()`, `KeBugCheckEx()`. Already present.
- **Needs from A02 (`.github/workflows/mutation-checks.yml`):** add an `se-mutations` job once
  Slice 3 lands (requested later via `inbox/A02.md`).
- **Provides (to A07, A08, A09, A10):** real `SeGetCurrentToken()` and `SeAccessCheck()` backed
  by SIDs, immutable tokens, and validated DACLs.

Assumptions not yet in headers:
- `SE_SID_MAX_SUB_AUTHORITIES = 8`, `SE_TOKEN_MAX_GROUPS = 16`, `SE_MAX_DESCRIPTOR_SIZE = 4096`.
- `Descriptor == NULL` and absent DACL both mean unprotected access (already documented for
  `Descriptor == NULL` in `se.h:40`).
- Zero mapped `DesiredAccess` succeeds with `*GrantedAccess = 0`.

## 8. Limits

This work does **not**:
- implement user-mode security syscalls, Windows wire-format self-relative SD serialization,
  token privileges (`SeDebugPrivilege`, etc.), impersonation tokens, SACLs/auditing, or ACE
  inheritance;
- enforce owner-implicit `READ_CONTROL` / `WRITE_DAC` or `MAXIMUM_ALLOWED` (deferred to a follow-up
  addendum if needed);
- provide cryptographic identity or multi-user authentication;
- claim `Tested (host)` or `Tested (QEMU)` before implementation and independent A10 replay
  (target status after Slice 1: `Tested (host)`; after Slice 3 + A10 replay: `Tested (QEMU)`).

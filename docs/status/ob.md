# Status: Objects

Owner: A06

All entries below are **`Implemented — CI only (Linux), awaits A10 replay`** (**NOT** `Tested (QEMU)`).
Authorizing waiver: [`W3-A06-waiver.md`](../coordination/tasks/W3-A06-waiver.md) (PR #38, `f3d566b`; `G-W2` remains **OPEN**).
Implementation: PR #39 (`46adb6f`), C8 mutations: PR #40 (`a0e11fd`), QEMU suite: PR #41 (`53a1542`).

| Feature | Status | Evidence |
|---|---|---|
| Object types, creation, reference counting (`ObCreateObjectType`, `ObCreateObject`, `ObReferenceObject`, `ObDereferenceObject`) | Implemented — CI only (Linux), awaits A10 replay | `ntoskrnl/ob/ob_object.c`, `ob_kernel.c` (PR #39 `46adb6f`, CI `52747634546` 16/16). `Descriptor != NULL` returns `STATUS_NOT_IMPLEMENTED` (C4). Host `test_ob` 7/7 (GCC 13.3.0 & Clang 18.1.3 ASan/UBSan, CI only) |
| Deferred deletion via embedded `KWORK_ITEM` at `PASSIVE_LEVEL` | Implemented — CI only (Linux), awaits A10 replay | `ntoskrnl/ob/ob_object.c` (C5). PR #41 (`52748629083`, 4 cells): `KTEST ob deferred_delete PASS leaked_blocks=0 deleted=1 worker=1`. `Mutation checks` `52749258329`: `invoke DeleteProcedure at DISPATCH_LEVEL` KILLED (rc=98, host ASan/UBSan) |
| Handle tables (`ObCreateHandleTable`, `ObDestroyHandleTable`, `ObInsertHandle`, `ObReferenceObjectByHandle`, `ObCloseHandle`) | Implemented — CI only (Linux), awaits A10 replay | `ntoskrnl/ob/ob_handle.c`: 42-bit non-zero `ULONG64 Gen`, slot 0 reserved, multiples of 4 (`% 4 == 0`), **255 usable slots** fixed capacity (`OB_HANDLE_TABLE_CAPACITY = 256u`), `ULONG HandleCount`. PR #41 (`52748629083`, 4 cells): `KTEST ob handles PASS leaked_blocks=0 cycles=128 close_calls=130`. `Mutation checks` `52749258329`: generation & `DesiredAccess` & `ValidAccessMask` mutations KILLED |
| `ObDuplicateHandle` (ascending lock order) and `ObInheritHandles` | Implemented — CI only (Linux), awaits A10 replay | `ntoskrnl/ob/ob_handle.c`: rank-10 `KMUTEX` acquired in ascending table address order. PR #41 (`52748629083`, 4 cells): `KTEST ob access_dup PASS leaked_blocks=0 dup_orders=2`. `Mutation checks` `52749258329`: `skip ascending address order in ObiDuplicateHandle` KILLED |
| Object namespace (`ObInsertObject`, `ObReferenceObjectByName`) | Implemented — CI only (Linux), awaits A10 replay | `ntoskrnl/ob/ob_namespace.c`: rank-20 `KMUTEX`, **ASCII-only** `'A'..'Z'` -> `'a'..'z'` case folding with case-preserving UTF-16 storage (C6, `W3-A06-waiver.md`). PR #41 (`52748629083`, 4 cells): `KTEST ob namespace PASS leaked_blocks=0 entries=3`, `KTEST-END pass=64 fail=0 skip=0` |
| C8 mutation suite (`tests/ob/mutation-check.sh`) | Implemented — CI only (Linux), awaits A10 replay | PR #40 (`a0e11fd`, CI `52748545854` 16/16); `Mutation checks` [`52749258329`](https://github.com/gerazayisti/kamos-nt/actions/runs/52749258329): **5/5 OB C8 KILLED** (host GCC ASan/UBSan, CI only) |

## Explicit limits (Phase 5 Slice 1)

- **Case folding:** ASCII-only (`'A'..'Z'` -> `'a'..'z'`); non-ASCII UTF-16 code units are compared verbatim. No Latin-1 or full Unicode collation.
- **Namespace paths:** no symbolic links (`\??\`) and no directory enumeration.
- **Handle tables:** fixed capacity of **255 usable slots** (slot 0 reserved out of 256).
- **Security:** no real ACL enforcement; `Descriptor != NULL` returns `STATUS_NOT_IMPLEMENTED`, and `SeAccessCheck` is `Stubbed` (see [`se.md`](se.md)).
- **Verification scope:** CI only (Linux GitHub runners, TCG / host ASan/UBSan) — not WSL2, not hardware, not `Tested (QEMU)` until independent A10 replay completes.

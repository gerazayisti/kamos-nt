/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * In-kernel QEMU test suite for the Object Manager (W3-A06 Slice 2a). Owner: A06.
 *
 * Covers handle table validation and non-recycling across 128 cycles, deferred deletion at
 * DISPATCH_LEVEL onto KiWorkerThread, access-mask/duplication lock-rank symmetry/inheritance, and
 * ASCII-only case-insensitive namespace lookup with generic-right mapping via SeAccessCheck stub.
 * (Internal OB_NS_ENTRY byte-preservation is opaque here and covered by tests/ob/host/test_ob.c.)
 */

#include "../../ntoskrnl/ke/ke_internal.h"
#include "../../ntoskrnl/mm/mm_internal.h"
#include "../../ntoskrnl/ob/ob_internal.h"
#include "ktest_internal.h"

#define OB_HANDLE_CYCLES  128u
#define OB_DEFER_TIMEOUT  50000000LL /* 5 s in 100 ns units */
#define OB_TEST_RIGHT_R   0x00000001u
#define OB_TEST_RIGHT_W   0x00000002u
#define OB_TEST_RIGHT_X   0x00000004u
#define OB_TEST_RIGHT_Q   0x00000008u
#define OB_TEST_RIGHT_ALL 0x0000000Fu
#define OB_TEST_RIGHT_OOB 0x00000010u

static ULONG64 AbsDiffU64(ULONG64 A, ULONG64 B)
{
    return A > B ? A - B : B - A;
}

static void SamplePoolBaseline(OB_STATS *Ob, ULONG64 *Live, ULONG64 *Bytes, ULONG64 *Large)
{
    ULONG64 slab = 0u;

    ObiQueryStats(Ob);
    MiQueryGlobalPoolStats(Live, Bytes, &slab, Large);
    (void)slab;
}

static void CheckNoLeaks(const OB_STATS *Ob0, const OB_STATS *Ob1, ULONG64 Live0, ULONG64 Bytes0,
                         ULONG64 Large0, ULONG64 Live1, ULONG64 Bytes1, ULONG64 Large1)
{
    KTX_CHECK_EQ(Ob1->LiveTypes, Ob0->LiveTypes);
    KTX_CHECK_EQ(Ob1->LiveObjects, Ob0->LiveObjects);
    KTX_CHECK_EQ(Ob1->LiveHandleTables, Ob0->LiveHandleTables);
    KTX_CHECK_EQ(Ob1->LiveNamespaceEntries, Ob0->LiveNamespaceEntries);
    KTX_CHECK_EQ(Live1, Live0);
    KTX_CHECK_EQ(Bytes1, Bytes0);
    KTX_CHECK_EQ(Large1, Large0);
    KtNoteU64("leaked_blocks", AbsDiffU64(Live0, Live1));
}

/* ---- 1. Handle validation, CloseProcedure, non-recycling over 128 cycles ----------------------
 */

typedef struct _OB_HANDLE_BODY {
    ULONG  CloseCalls;
    ULONG  LastCloseCount;
    ULONG  CloseBadIrql;
    ULONG *DeleteCallsOut;
    ULONG *DeleteIrqlOut;
} OB_HANDLE_BODY;

static void HandleCloseProc(void *Object, ULONG HandleCount)
{
    OB_HANDLE_BODY *body = (OB_HANDLE_BODY *)Object;

    body->CloseCalls++;
    body->LastCloseCount = HandleCount;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
        body->CloseBadIrql++;
    }
}

static void HandleDeleteProc(void *Object)
{
    OB_HANDLE_BODY *body = (OB_HANDLE_BODY *)Object;

    if (body->DeleteCallsOut != NULL) {
        (*body->DeleteCallsOut)++;
    }
    if (body->DeleteIrqlOut != NULL) {
        *body->DeleteIrqlOut = (ULONG)KeGetCurrentIrql();
    }
}

static void ObHandles(void)
{
    OB_STATS                ob0, ob1;
    ULONG64                 live0 = 0u, bytes0 = 0u, large0 = 0u;
    ULONG64                 live1 = 0u, bytes1 = 0u, large1 = 0u;
    OBJECT_TYPE_INITIALIZER initA;
    OBJECT_TYPE_INITIALIZER initB;
    OBJECT_TYPE            *typeA     = NULL;
    OBJECT_TYPE            *typeB     = NULL;
    HANDLE_TABLE           *table     = NULL;
    void                   *obj       = NULL;
    void                   *badObj    = NULL;
    void                   *ref       = NULL;
    OB_HANDLE_BODY         *body      = NULL;
    ULONG64                 dummyDesc = 0u;
    HANDLE                  seen[OB_HANDLE_CYCLES];
    HANDLE                  h1 = 0u;
    HANDLE                  h2 = 0u;
    HANDLE unoccupied = ((HANDLE)1u << OB_HANDLE_GEN_SHIFT) | ((HANDLE)2u << OB_HANDLE_INDEX_SHIFT);
    HANDLE zeroIdx    = ((HANDLE)1u << OB_HANDLE_GEN_SHIFT);
    ULONG  delCalls   = 0u;
    ULONG  delIrql    = HIGH_LEVEL;
    ULONG  closeCalls = 0u;
    ULONG  closeBad   = 0u;
    ULONG  badAlign   = 0u;
    ULONG  recycled   = 0u;
    ULONG  staleOk    = 0u;
    ULONG  countBad   = 0u;
    NTSTATUS st;

    memset(seen, 0, sizeof seen);
    SamplePoolBaseline(&ob0, &live0, &bytes0, &large0);

    memset(&initA, 0, sizeof initA);
    initA.Name                          = "KtestHandleA";
    initA.ValidAccessMask               = OB_TEST_RIGHT_ALL;
    initA.GenericMapping.GenericRead    = OB_TEST_RIGHT_R;
    initA.GenericMapping.GenericWrite   = OB_TEST_RIGHT_W;
    initA.GenericMapping.GenericExecute = OB_TEST_RIGHT_X;
    initA.GenericMapping.GenericAll     = OB_TEST_RIGHT_ALL;
    initA.DeleteProcedure               = HandleDeleteProc;
    initA.CloseProcedure                = HandleCloseProc;

    memset(&initB, 0, sizeof initB);
    initB.Name                          = "KtestHandleB";
    initB.ValidAccessMask               = OB_TEST_RIGHT_ALL;
    initB.GenericMapping.GenericRead    = OB_TEST_RIGHT_R;
    initB.GenericMapping.GenericWrite   = OB_TEST_RIGHT_W;
    initB.GenericMapping.GenericExecute = OB_TEST_RIGHT_X;
    initB.GenericMapping.GenericAll     = OB_TEST_RIGHT_ALL;

    st = ObCreateObjectType(&initA, &typeA);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    st = ObCreateObjectType(&initB, &typeB);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    st = ObCreateHandleTable(&table);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }

    /* Non-NULL Descriptor must return STATUS_NOT_IMPLEMENTED without dereferencing it. */
    st = ObCreateObject(typeA, sizeof(OB_HANDLE_BODY), (const SECURITY_DESCRIPTOR *)&dummyDesc,
                        &badObj);
    KTX_CHECK_EQ(st, STATUS_NOT_IMPLEMENTED);
    KTX_CHECK(badObj == NULL);

    st = ObCreateObject(typeA, sizeof(OB_HANDLE_BODY), NULL, &obj);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    body                 = (OB_HANDLE_BODY *)obj;
    body->DeleteCallsOut = &delCalls;
    body->DeleteIrqlOut  = &delIrql;

    /* Invalid handle forms: 0, misaligned, index 0, unoccupied valid-shape slot. */
    ref = NULL;
    KTX_CHECK_EQ(ObReferenceObjectByHandle(table, 0u, 0u, typeA, &ref), STATUS_INVALID_HANDLE);
    KTX_CHECK(ref == NULL);
    KTX_CHECK_EQ(ObCloseHandle(table, 0u), STATUS_INVALID_HANDLE);
    KTX_CHECK_EQ(ObReferenceObjectByHandle(table, 1u, 0u, typeA, &ref), STATUS_INVALID_HANDLE);
    KTX_CHECK_EQ(ObReferenceObjectByHandle(table, 2u, 0u, typeA, &ref), STATUS_INVALID_HANDLE);
    KTX_CHECK_EQ(ObReferenceObjectByHandle(table, 3u, 0u, typeA, &ref), STATUS_INVALID_HANDLE);
    KTX_CHECK_EQ(ObReferenceObjectByHandle(table, zeroIdx, 0u, typeA, &ref), STATUS_INVALID_HANDLE);
    KTX_CHECK_EQ(ObReferenceObjectByHandle(table, unoccupied, 0u, typeA, &ref),
                 STATUS_INVALID_HANDLE);
    KTX_CHECK_EQ(ObCloseHandle(table, unoccupied), STATUS_INVALID_HANDLE);

    /* 128 close/reopen cycles must never recycle an earlier handle value. */
    for (ULONG i = 0u; i < OB_HANDLE_CYCLES; i++) {
        HANDLE h         = 0u;
        ULONG  prevClose = body->CloseCalls;

        st = ObInsertHandle(table, obj, OB_TEST_RIGHT_R | OB_TEST_RIGHT_W, 0u, &h);
        if (!NT_SUCCESS(st)) {
            KTX_CHECK_EQ(st, STATUS_SUCCESS);
            goto out;
        }
        if (h == 0u || (h % 4u) != 0u) {
            badAlign++;
        }
        for (ULONG j = 0u; j < i; j++) {
            if (seen[j] == h) {
                recycled++;
                break;
            }
        }
        seen[i] = h;

        /* Valid lookup, wrong type, ungranted right, forged misaligned copy. */
        ref = NULL;
        st  = ObReferenceObjectByHandle(table, h, OB_TEST_RIGHT_R, typeA, &ref);
        KTX_CHECK_EQ(st, STATUS_SUCCESS);
        if (NT_SUCCESS(st)) {
            KTX_CHECK(ref == obj);
            ObDereferenceObject(ref);
        }
        ref = NULL;
        KTX_CHECK_EQ(ObReferenceObjectByHandle(table, h, OB_TEST_RIGHT_R, typeB, &ref),
                     STATUS_INVALID_HANDLE);
        KTX_CHECK(ref == NULL);
        KTX_CHECK_EQ(ObReferenceObjectByHandle(table, h, OB_TEST_RIGHT_X, typeA, &ref),
                     STATUS_ACCESS_DENIED);
        KTX_CHECK_EQ(ObReferenceObjectByHandle(table, h | 1u, OB_TEST_RIGHT_R, typeA, &ref),
                     STATUS_INVALID_HANDLE);

        /* Previous cycle's handle shares slot 1 with a stale generation while slot 1 is live. */
        if (i > 0u) {
            ref = NULL;
            if (ObReferenceObjectByHandle(table, seen[i - 1u], 0u, typeA, &ref) !=
                STATUS_INVALID_HANDLE) {
                staleOk++;
            }
            if (ObCloseHandle(table, seen[i - 1u]) != STATUS_INVALID_HANDLE) {
                staleOk++;
            }
        }

        st = ObCloseHandle(table, h);
        KTX_CHECK_EQ(st, STATUS_SUCCESS);
        if (body->CloseCalls != prevClose + 1u || body->LastCloseCount != 0u) {
            countBad++;
        }
        ref = NULL;
        KTX_CHECK_EQ(ObReferenceObjectByHandle(table, h, 0u, typeA, &ref), STATUS_INVALID_HANDLE);
        KTX_CHECK_EQ(ObCloseHandle(table, h), STATUS_INVALID_HANDLE);
    }

    /* Two simultaneous handles: closing first reports HandleCount 1, second reports 0. */
    st = ObInsertHandle(table, obj, OB_TEST_RIGHT_R, 0u, &h1);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    st = ObInsertHandle(table, obj, OB_TEST_RIGHT_R, 0u, &h2);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    KTX_CHECK(h1 != 0u && (h1 % 4u) == 0u);
    KTX_CHECK(h2 != 0u && (h2 % 4u) == 0u);
    KTX_CHECK(h1 != h2);
    if (h1 != 0u) {
        KTX_CHECK_EQ(ObCloseHandle(table, h1), STATUS_SUCCESS);
        KTX_CHECK_EQ(body->LastCloseCount, 1u);
    }
    if (h2 != 0u) {
        KTX_CHECK_EQ(ObCloseHandle(table, h2), STATUS_SUCCESS);
        KTX_CHECK_EQ(body->LastCloseCount, 0u);
    }

    closeCalls = body->CloseCalls;
    closeBad   = body->CloseBadIrql;

    KTX_CHECK_EQ(badAlign, 0u);
    KTX_CHECK_EQ(recycled, 0u);
    KTX_CHECK_EQ(staleOk, 0u);
    KTX_CHECK_EQ(countBad, 0u);
    KTX_CHECK_EQ(closeCalls, OB_HANDLE_CYCLES + 2u);
    KTX_CHECK_EQ(closeBad, 0u);

out:
    if (table != NULL) {
        ObDestroyHandleTable(table);
    }
    if (obj != NULL) {
        ObDereferenceObject(obj);
        KTX_CHECK_EQ(delCalls, 1u);
        KTX_CHECK_EQ(delIrql, PASSIVE_LEVEL);
    }
    if (typeB != NULL) {
        ObiDestroyObjectType(typeB);
    }
    if (typeA != NULL) {
        ObiDestroyObjectType(typeA);
    }

    SamplePoolBaseline(&ob1, &live1, &bytes1, &large1);
    CheckNoLeaks(&ob0, &ob1, live0, bytes0, large0, live1, bytes1, large1);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KTX_CHECK_EQ(KeTestGetCurrentLockDepth(), 0u);
    KtNoteU64("cycles", OB_HANDLE_CYCLES);
    KtNoteU64("close_calls", closeCalls);
}

/* ---- 2. Deferred deletion from DISPATCH_LEVEL onto KiWorkerThread -----------------------------
 */

typedef struct _OB_DEFERRED_CTX {
    KEVENT   Done;
    ULONG    DeleteCount;
    ULONG    DeleteIrql;
    KTHREAD *DeleteThread;
} OB_DEFERRED_CTX;

/* Static so Done remains valid even if KeWaitForSingleObject ever times out. */
static OB_DEFERRED_CTX ObDefCtx;

static void DeferredDeleteProc(void *Object)
{
    OB_DEFERRED_CTX *ctx = *(OB_DEFERRED_CTX **)Object;

    if (ctx == NULL) {
        return;
    }
    __atomic_store_n(&ctx->DeleteIrql, (ULONG)KeGetCurrentIrql(), __ATOMIC_RELEASE);
    __atomic_store_n(&ctx->DeleteThread, KeGetCurrentThread(), __ATOMIC_RELEASE);
    __atomic_fetch_add(&ctx->DeleteCount, 1u, __ATOMIC_RELEASE);
    (void)KeSetEvent(&ctx->Done);
}

static void ObDeferredDelete(void)
{
    const LONG64            timeout = OB_DEFER_TIMEOUT;
    OB_STATS                ob0, ob1;
    ULONG64                 live0 = 0u, bytes0 = 0u, large0 = 0u;
    ULONG64                 live1 = 0u, bytes1 = 0u, large1 = 0u;
    OBJECT_TYPE_INITIALIZER init;
    OBJECT_TYPE            *type            = NULL;
    void                   *obj             = NULL;
    KTHREAD                *caller          = KeGetCurrentThread();
    KTHREAD                *delThread       = NULL;
    ULONG                   countAtDispatch = 0u;
    ULONG                   delCount        = 0u;
    ULONG                   delIrql         = HIGH_LEVEL;
    ULONG                   ranOnWorker     = 0u;
    KIRQL                   oldIrql;
    NTSTATUS                st;

    /* Ensure scheduler/worker exist before sampling baseline pool statistics. */
    KeInstallDispatchHandler();
    KeInitializeScheduler();
    KiWaitForReaperIdle();

    KeInitializeEvent(&ObDefCtx.Done, NotificationEvent, false);
    __atomic_store_n(&ObDefCtx.DeleteCount, 0u, __ATOMIC_RELEASE);
    __atomic_store_n(&ObDefCtx.DeleteIrql, HIGH_LEVEL, __ATOMIC_RELEASE);
    __atomic_store_n(&ObDefCtx.DeleteThread, NULL, __ATOMIC_RELEASE);

    SamplePoolBaseline(&ob0, &live0, &bytes0, &large0);

    memset(&init, 0, sizeof init);
    init.Name            = "KtestDeferred";
    init.ValidAccessMask = OB_TEST_RIGHT_R;
    init.DeleteProcedure = DeferredDeleteProc;

    st = ObCreateObjectType(&init, &type);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    st = ObCreateObject(type, sizeof(OB_DEFERRED_CTX *), NULL, &obj);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        ObiDestroyObjectType(type);
        goto out;
    }
    *(OB_DEFERRED_CTX **)obj = &ObDefCtx;

    KeRaiseIrql(DISPATCH_LEVEL, &oldIrql);
    ObDereferenceObject(obj);
    countAtDispatch = __atomic_load_n(&ObDefCtx.DeleteCount, __ATOMIC_ACQUIRE);
    KeLowerIrql(oldIrql);

    KTX_CHECK_EQ(countAtDispatch, 0u);

    st = KeWaitForSingleObject(&ObDefCtx.Done, &timeout);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (st == STATUS_SUCCESS) {
        /* Wait until ObiDeferredDeleteWorker finishes decrementing LiveObjects and freeing hdr. */
        KiWaitForReaperIdle();
        ObiDestroyObjectType(type);
        type = NULL;
    }

    delCount  = __atomic_load_n(&ObDefCtx.DeleteCount, __ATOMIC_ACQUIRE);
    delIrql   = __atomic_load_n(&ObDefCtx.DeleteIrql, __ATOMIC_ACQUIRE);
    delThread = __atomic_load_n(&ObDefCtx.DeleteThread, __ATOMIC_ACQUIRE);
    if (delThread != NULL && delThread != caller && delThread == KeTestGetWorkerThread()) {
        ranOnWorker = 1u;
    }

    KTX_CHECK_EQ(delCount, 1u);
    KTX_CHECK_EQ(delIrql, PASSIVE_LEVEL);
    KTX_CHECK(delThread != NULL);
    KTX_CHECK(delThread != caller);
    KTX_CHECK(delThread == KeTestGetWorkerThread());

out:
    SamplePoolBaseline(&ob1, &live1, &bytes1, &large1);
    KTX_CHECK_EQ(ob1.LiveObjects, 0);
    KTX_CHECK_EQ(ob1.DeferredQueued - ob0.DeferredQueued, 1);
    KTX_CHECK_EQ(ob1.DeferredCompleted - ob0.DeferredCompleted, 1);
    CheckNoLeaks(&ob0, &ob1, live0, bytes0, large0, live1, bytes1, large1);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KTX_CHECK_EQ(KeTestGetCurrentLockDepth(), 0u);
    KtNoteU64("deleted", delCount);
    KtNoteU64("worker", ranOnWorker);
    (void)type;
}

/* ---- 3. Access mask checks, symmetric ObDuplicateHandle lock order, ObInheritHandles ----------
 */

static void ObAccessDup(void)
{
    OB_STATS                ob0, ob1;
    ULONG64                 live0 = 0u, bytes0 = 0u, large0 = 0u;
    ULONG64                 live1 = 0u, bytes1 = 0u, large1 = 0u;
    OBJECT_TYPE_INITIALIZER init;
    OBJECT_TYPE            *type        = NULL;
    HANDLE_TABLE           *t1          = NULL;
    HANDLE_TABLE           *t2          = NULL;
    HANDLE_TABLE           *tChild      = NULL;
    void                   *obj         = NULL;
    void                   *ref         = NULL;
    HANDLE                  hBad        = 0u;
    HANDLE                  h1          = 0u;
    HANDLE                  hNonInherit = 0u;
    HANDLE                  h2          = 0u;
    HANDLE                  hBack       = 0u;
    HANDLE                  hSelf       = 0u;
    NTSTATUS                st;

    SamplePoolBaseline(&ob0, &live0, &bytes0, &large0);

    memset(&init, 0, sizeof init);
    init.Name = "KtestAccess";
    /* Include GENERIC_READ in ValidAccessMask to verify explicit generic-bit rejection. */
    init.ValidAccessMask               = OB_TEST_RIGHT_ALL | GENERIC_READ;
    init.GenericMapping.GenericRead    = OB_TEST_RIGHT_R;
    init.GenericMapping.GenericWrite   = OB_TEST_RIGHT_W;
    init.GenericMapping.GenericExecute = OB_TEST_RIGHT_X;
    init.GenericMapping.GenericAll     = OB_TEST_RIGHT_ALL;

    st = ObCreateObjectType(&init, &type);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    st = ObCreateHandleTable(&t1);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    st = ObCreateHandleTable(&t2);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    st = ObCreateHandleTable(&tChild);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    st = ObCreateObject(type, sizeof(ULONG), NULL, &obj);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }

    /* Out-of-mask and generic bits must be rejected in ObInsertHandle. */
    KTX_CHECK_EQ(ObInsertHandle(t1, obj, OB_TEST_RIGHT_OOB, 0u, &hBad), STATUS_INVALID_PARAMETER);
    KTX_CHECK_EQ(ObInsertHandle(t1, obj, GENERIC_READ, 0u, &hBad), STATUS_INVALID_PARAMETER);
    KTX_CHECK_EQ(ObInsertHandle(t1, obj, OB_TEST_RIGHT_R | GENERIC_READ, 0u, &hBad),
                 STATUS_INVALID_PARAMETER);
    KTX_CHECK_EQ(ObInsertHandle(t1, obj, OB_TEST_RIGHT_R, 0x2u, &hBad), STATUS_INVALID_PARAMETER);

    st = ObInsertHandle(t1, obj, OB_TEST_RIGHT_R | OB_TEST_RIGHT_W, OB_HANDLE_INHERIT, &h1);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    st = ObInsertHandle(t1, obj, OB_TEST_RIGHT_R, 0u, &hNonInherit);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }

    /* Widening access on duplicate must fail with STATUS_ACCESS_DENIED. */
    KTX_CHECK_EQ(ObDuplicateHandle(t1, h1, t2, OB_TEST_RIGHT_R | OB_TEST_RIGHT_X, &hBad),
                 STATUS_ACCESS_DENIED);

    /* Duplicate in both (t1 -> t2) and (t2 -> t1) directions exercises ascending lock ordering. */
    st = ObDuplicateHandle(t1, h1, t2, OB_TEST_RIGHT_R, &h2);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    KTX_CHECK(h2 != 0u && (h2 % 4u) == 0u);
    ref = NULL;
    KTX_CHECK_EQ(ObReferenceObjectByHandle(t2, h2, OB_TEST_RIGHT_W, type, &ref),
                 STATUS_ACCESS_DENIED);
    st = ObReferenceObjectByHandle(t2, h2, OB_TEST_RIGHT_R, type, &ref);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        KTX_CHECK(ref == obj);
        ObDereferenceObject(ref);
    }

    st = ObDuplicateHandle(t2, h2, t1, OB_TEST_RIGHT_R, &hBack);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        ref = NULL;
        KTX_CHECK_EQ(ObReferenceObjectByHandle(t1, hBack, OB_TEST_RIGHT_R, type, &ref),
                     STATUS_SUCCESS);
        if (ref != NULL) {
            KTX_CHECK(ref == obj);
            ObDereferenceObject(ref);
        }
    }

    /* Same-table duplicate exercises the single-lock path (Source == Target). */
    st = ObDuplicateHandle(t1, h1, t1, OB_TEST_RIGHT_R, &hSelf);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        ref = NULL;
        KTX_CHECK_EQ(ObReferenceObjectByHandle(t1, hSelf, OB_TEST_RIGHT_R, type, &ref),
                     STATUS_SUCCESS);
        if (ref != NULL) {
            KTX_CHECK(ref == obj);
            ObDereferenceObject(ref);
        }
    }

    /* Inherit rejects Source == Target and non-empty Target; copies only OB_HANDLE_INHERIT. */
    KTX_CHECK_EQ(ObInheritHandles(t1, t1), STATUS_INVALID_PARAMETER);
    KTX_CHECK_EQ(ObInheritHandles(t1, t2), STATUS_INVALID_PARAMETER);
    st = ObInheritHandles(t1, tChild);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        ref = NULL;
        KTX_CHECK_EQ(
            ObReferenceObjectByHandle(tChild, h1, OB_TEST_RIGHT_R | OB_TEST_RIGHT_W, type, &ref),
            STATUS_SUCCESS);
        if (ref != NULL) {
            KTX_CHECK(ref == obj);
            ObDereferenceObject(ref);
        }
        ref = NULL;
        KTX_CHECK_EQ(ObReferenceObjectByHandle(tChild, h1, OB_TEST_RIGHT_X, type, &ref),
                     STATUS_ACCESS_DENIED);
        KTX_CHECK_EQ(ObReferenceObjectByHandle(tChild, hNonInherit, OB_TEST_RIGHT_R, type, &ref),
                     STATUS_INVALID_HANDLE);
        KTX_CHECK_EQ(ObReferenceObjectByHandle(tChild, hBack, OB_TEST_RIGHT_R, type, &ref),
                     STATUS_INVALID_HANDLE);
        KTX_CHECK_EQ(ObReferenceObjectByHandle(tChild, hSelf, OB_TEST_RIGHT_R, type, &ref),
                     STATUS_INVALID_HANDLE);
    }

out:
    if (tChild != NULL) {
        ObDestroyHandleTable(tChild);
    }
    if (t2 != NULL) {
        ObDestroyHandleTable(t2);
    }
    if (t1 != NULL) {
        ObDestroyHandleTable(t1);
    }
    if (obj != NULL) {
        ObDereferenceObject(obj);
    }
    if (type != NULL) {
        ObiDestroyObjectType(type);
    }

    SamplePoolBaseline(&ob1, &live1, &bytes1, &large1);
    CheckNoLeaks(&ob0, &ob1, live0, bytes0, large0, live1, bytes1, large1);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KTX_CHECK_EQ(KeTestGetCurrentLockDepth(), 0u);
    KtNoteU64("dup_orders", 2u);
}

/* ---- 4. Namespace lookup, ASCII folding, non-ASCII distinctness, generic mapping --------------
 */

static UNICODE_STRING MakeUs(WCHAR *Buf, SIZE_T Chars)
{
    UNICODE_STRING s;

    s.Length        = (USHORT)(Chars * sizeof(WCHAR));
    s.MaximumLength = s.Length;
    s.Buffer        = Buf;
    return s;
}

static void ObNamespace(void)
{
    OB_STATS                ob0, obMid, ob1;
    ULONG64                 live0 = 0u, bytes0 = 0u, large0 = 0u;
    ULONG64                 live1 = 0u, bytes1 = 0u, large1 = 0u;
    OBJECT_TYPE_INITIALIZER initA;
    OBJECT_TYPE_INITIALIZER initB;
    OBJECT_TYPE            *typeA      = NULL;
    OBJECT_TYPE            *typeB      = NULL;
    void                   *objMain    = NULL;
    void                   *objDup     = NULL;
    void                   *objUpper   = NULL;
    void                   *objLower   = NULL;
    void                   *found      = NULL;
    ACCESS_MASK             granted    = 0u;
    WCHAR                   bufMixed[] = {'\\', 'B', 'a', 's', 'e', '\\', 'O', 'b', 'j'};
    WCHAR                   bufLower[] = {'\\', 'b', 'a', 's', 'e', '\\', 'o', 'b', 'j'};
    WCHAR                   bufUpper[] = {'\\', 'B', 'A', 'S', 'E', '\\', 'O', 'B', 'J'};
    WCHAR                   bufEaUp[]  = {'\\', 'B', 'a', 's', 'e', '\\', 0x00C9u};
    WCHAR                   bufEaUpL[] = {'\\', 'b', 'a', 's', 'e', '\\', 0x00C9u};
    WCHAR                   bufEaLo[]  = {'\\', 'b', 'a', 's', 'e', '\\', 0x00E9u};
    WCHAR                   bufMiss[]  = {'\\', 'B', 'a', 's', 'e', '\\', 'N', 'o', 'n', 'e'};
    UNICODE_STRING          usMixed    = MakeUs(bufMixed, KAMOS_ARRAY_SIZE(bufMixed));
    UNICODE_STRING          usLower    = MakeUs(bufLower, KAMOS_ARRAY_SIZE(bufLower));
    UNICODE_STRING          usUpper    = MakeUs(bufUpper, KAMOS_ARRAY_SIZE(bufUpper));
    UNICODE_STRING          usEaUp     = MakeUs(bufEaUp, KAMOS_ARRAY_SIZE(bufEaUp));
    UNICODE_STRING          usEaUpL    = MakeUs(bufEaUpL, KAMOS_ARRAY_SIZE(bufEaUpL));
    UNICODE_STRING          usEaLo     = MakeUs(bufEaLo, KAMOS_ARRAY_SIZE(bufEaLo));
    UNICODE_STRING          usMiss     = MakeUs(bufMiss, KAMOS_ARRAY_SIZE(bufMiss));
    LONG64                  entries    = 0;
    NTSTATUS                st;

    SamplePoolBaseline(&ob0, &live0, &bytes0, &large0);

    memset(&initA, 0, sizeof initA);
    initA.Name                          = "KtestNsA";
    initA.ValidAccessMask               = OB_TEST_RIGHT_ALL;
    initA.GenericMapping.GenericRead    = OB_TEST_RIGHT_R;
    initA.GenericMapping.GenericWrite   = OB_TEST_RIGHT_W;
    initA.GenericMapping.GenericExecute = OB_TEST_RIGHT_X;
    initA.GenericMapping.GenericAll     = OB_TEST_RIGHT_ALL;

    memset(&initB, 0, sizeof initB);
    initB.Name                          = "KtestNsB";
    initB.ValidAccessMask               = OB_TEST_RIGHT_ALL;
    initB.GenericMapping.GenericRead    = OB_TEST_RIGHT_R;
    initB.GenericMapping.GenericWrite   = OB_TEST_RIGHT_W;
    initB.GenericMapping.GenericExecute = OB_TEST_RIGHT_X;
    initB.GenericMapping.GenericAll     = OB_TEST_RIGHT_ALL;

    st = ObCreateObjectType(&initA, &typeA);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    st = ObCreateObjectType(&initB, &typeB);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    st = ObCreateObject(typeA, sizeof(ULONG), NULL, &objMain);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    st = ObCreateObject(typeA, sizeof(ULONG), NULL, &objDup);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    st = ObCreateObject(typeA, sizeof(ULONG), NULL, &objUpper);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }
    st = ObCreateObject(typeA, sizeof(ULONG), NULL, &objLower);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }

    st = ObInsertObject(objMain, &usMixed);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (!NT_SUCCESS(st)) {
        goto out;
    }

    /* ASCII case-insensitive lookup maps GENERIC_READ and clears all generic bits. */
    found   = NULL;
    granted = 0u;
    st = ObReferenceObjectByName(&usLower, typeA, GENERIC_READ | OB_TEST_RIGHT_Q, &granted, &found);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        KTX_CHECK(found == objMain);
        KTX_CHECK_EQ(granted, OB_TEST_RIGHT_R | OB_TEST_RIGHT_Q);
        KTX_CHECK_EQ(granted & OB_GENERIC_RIGHTS_MASK, 0u);
        ObDereferenceObject(found);
    }

    /* Case-folded duplicates must collide. */
    KTX_CHECK_EQ(ObInsertObject(objDup, &usLower), STATUS_OBJECT_NAME_COLLISION);
    KTX_CHECK_EQ(ObInsertObject(objDup, &usUpper), STATUS_OBJECT_NAME_COLLISION);

    /* Wrong type returns STATUS_INVALID_PARAMETER; missing entry returns NOT_FOUND. */
    found = NULL;
    KTX_CHECK_EQ(ObReferenceObjectByName(&usLower, typeB, OB_TEST_RIGHT_R, &granted, &found),
                 STATUS_INVALID_PARAMETER);
    KTX_CHECK(found == NULL);
    found = NULL;
    KTX_CHECK_EQ(ObReferenceObjectByName(&usMiss, typeA, OB_TEST_RIGHT_R, &granted, &found),
                 STATUS_OBJECT_NAME_NOT_FOUND);
    KTX_CHECK(found == NULL);

    /* Non-ASCII 0x00C9 and 0x00E9 stay distinct while ASCII prefix still folds. */
    KTX_CHECK_EQ(ObInsertObject(objUpper, &usEaUp), STATUS_SUCCESS);
    KTX_CHECK_EQ(ObInsertObject(objLower, &usEaLo), STATUS_SUCCESS);

    found = NULL;
    st    = ObReferenceObjectByName(&usEaUpL, typeA, OB_TEST_RIGHT_R, &granted, &found);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        KTX_CHECK(found == objUpper);
        ObDereferenceObject(found);
    }
    found = NULL;
    st    = ObReferenceObjectByName(&usEaLo, typeA, OB_TEST_RIGHT_R, &granted, &found);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        KTX_CHECK(found == objLower);
        ObDereferenceObject(found);
    }

    ObiQueryStats(&obMid);
    entries = obMid.LiveNamespaceEntries - ob0.LiveNamespaceEntries;
    KTX_CHECK_EQ(entries, 3);

out:
    ObiResetNamespace();
    if (objLower != NULL) {
        ObDereferenceObject(objLower);
    }
    if (objUpper != NULL) {
        ObDereferenceObject(objUpper);
    }
    if (objDup != NULL) {
        ObDereferenceObject(objDup);
    }
    if (objMain != NULL) {
        ObDereferenceObject(objMain);
    }
    if (typeB != NULL) {
        ObiDestroyObjectType(typeB);
    }
    if (typeA != NULL) {
        ObiDestroyObjectType(typeA);
    }

    SamplePoolBaseline(&ob1, &live1, &bytes1, &large1);
    CheckNoLeaks(&ob0, &ob1, live0, bytes0, large0, live1, bytes1, large1);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KTX_CHECK_EQ(KeTestGetCurrentLockDepth(), 0u);
    KtNoteU64("entries", (ULONG64)(entries >= 0 ? entries : 0));
}

const KTX_CASE KtObCases[] = {
    {"ob", "handles", ObHandles},
    {"ob", "deferred_delete", ObDeferredDelete},
    {"ob", "access_dup", ObAccessDup},
    {"ob", "namespace", ObNamespace},
};
const size_t KtObCaseCount = KAMOS_ARRAY_SIZE(KtObCases);

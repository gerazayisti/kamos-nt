/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Host unit tests for Object Manager and SE stub. Owner: A06.
 *
 * Oracles:
 *   - allocation shadow table verifying exact free tags and 0 leaked bytes/blocks
 *   - lock-order checker enforcing rank 10/20 rules and ascending address order for same-rank
 *   - simulated IRQL + deferred KWORK_ITEM queue proving exact-once PASSIVE_LEVEL deletion
 *   - setjmp/longjmp BugCheck capture proving fail-closed invariant checks
 *   - independent handle-uniqueness array across 1000 close/reopen cycles
 */
#define KTEST_HOST 1
#include <ktest.h>

#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../../ntoskrnl/ob/ob_internal.h"

/* ---- mock allocation tracker ---- */
#define MOCK_MAX_ALLOCS 4096u

typedef struct MockAllocEntry {
    void  *ptr;
    SIZE_T size;
    ULONG  tag;
    int    live;
} MockAllocEntry;

static MockAllocEntry g_allocs[MOCK_MAX_ALLOCS];
static SIZE_T         g_allocCount;
static SIZE_T         g_allocBytes;
static unsigned       g_allocErrors;

static void *MockAlloc(SIZE_T Size, ULONG Tag)
{
    void *p;

    if (Size == 0u) {
        g_allocErrors++;
        return NULL;
    }
    p = malloc(Size);
    if (p == NULL) {
        return NULL;
    }
    for (unsigned i = 0u; i < MOCK_MAX_ALLOCS; i++) {
        if (!g_allocs[i].live) {
            g_allocs[i].ptr  = p;
            g_allocs[i].size = Size;
            g_allocs[i].tag  = Tag;
            g_allocs[i].live = 1;
            g_allocCount++;
            g_allocBytes += Size;
            return p;
        }
    }
    free(p);
    g_allocErrors++;
    return NULL;
}

static void MockFree(void *Ptr, ULONG Tag)
{
    if (Ptr == NULL) {
        g_allocErrors++;
        return;
    }
    for (unsigned i = 0u; i < MOCK_MAX_ALLOCS; i++) {
        if (g_allocs[i].live && g_allocs[i].ptr == Ptr) {
            if (g_allocs[i].tag != Tag) {
                g_allocErrors++;
            }
            g_allocBytes -= g_allocs[i].size;
            g_allocCount--;
            g_allocs[i].live = 0;
            g_allocs[i].ptr  = NULL;
            g_allocs[i].size = 0u;
            g_allocs[i].tag  = 0u;
            free(Ptr);
            return;
        }
    }
    g_allocErrors++;
}

/* ---- mock lock checker ---- */
#define MOCK_MAX_HELD 16u

typedef struct MockLockState {
    ULONG       rank[MOCK_MAX_HELD];
    const void *obj[MOCK_MAX_HELD];
    unsigned    depth;
    unsigned    violations;
    unsigned    sameRankPairs;
    unsigned    ascPairs;
} MockLockState;

static MockLockState g_locks;

/* ---- mock IRQL and work queue ---- */
#define MOCK_WORK_CAP 64u

static KIRQL       g_irql;
static KWORK_ITEM *g_workQueue[MOCK_WORK_CAP];
static unsigned    g_workHead;
static unsigned    g_workTail;
static unsigned    g_workCount;
static int         g_failQueueWorkItem;

/* ---- mock stop capture ---- */
typedef struct MockStop {
    volatile int       armed;
    jmp_buf            jb;
    volatile unsigned  count;
    volatile int       code;
    volatile ULONG_PTR p[4];
} MockStop;

static MockStop g_stop;

#define OB_CATCH(var, ...)                                                                         \
    do {                                                                                           \
        g_stop.count = 0u;                                                                         \
        g_stop.code  = 0;                                                                          \
        g_stop.armed = 1;                                                                          \
        if (setjmp(g_stop.jb) == 0) {                                                              \
            __VA_ARGS__;                                                                           \
            (var) = 0;                                                                             \
        } else {                                                                                   \
            (var) = 1;                                                                             \
        }                                                                                          \
        g_stop.armed  = 0;                                                                         \
        g_locks.depth = 0u;                                                                        \
    } while (0)

static void MockInitMutex(KMUTEX *Mutex, ULONG Rank)
{
    memset(Mutex, 0, sizeof(*Mutex));
    Mutex->Header.Type = DispatcherMutex;
    Mutex->Rank        = Rank;
}

static void MockAcquireMutex(KMUTEX *Mutex)
{
    if (g_irql != PASSIVE_LEVEL) {
        g_locks.violations++;
    }
    if (Mutex->Rank != LOCK_RANK_HANDLE_TABLE && Mutex->Rank != LOCK_RANK_NAMESPACE) {
        g_locks.violations++;
    }
    if (g_locks.depth >= MOCK_MAX_HELD) {
        g_locks.violations++;
        return;
    }
    if (g_locks.depth > 0u) {
        ULONG       prevRank = g_locks.rank[g_locks.depth - 1u];
        const void *prevObj  = g_locks.obj[g_locks.depth - 1u];

        if (prevRank == Mutex->Rank) {
            g_locks.sameRankPairs++;
            if (Mutex->Rank == LOCK_RANK_HANDLE_TABLE && (ULONG_PTR)prevObj < (ULONG_PTR)Mutex) {
                g_locks.ascPairs++;
            } else {
                g_locks.violations++;
            }
        } else if (Mutex->Rank < prevRank) {
            g_locks.violations++;
        }
    }
    g_locks.rank[g_locks.depth] = Mutex->Rank;
    g_locks.obj[g_locks.depth]  = Mutex;
    g_locks.depth++;
}

static void MockReleaseMutex(KMUTEX *Mutex)
{
    if (g_irql != PASSIVE_LEVEL) {
        g_locks.violations++;
    }
    if (g_locks.depth == 0u || g_locks.rank[g_locks.depth - 1u] != Mutex->Rank ||
        g_locks.obj[g_locks.depth - 1u] != Mutex) {
        g_locks.violations++;
        return;
    }
    g_locks.depth--;
}

static KIRQL MockGetIrql(void)
{
    return g_irql;
}

static void MockInitWorkItem(KWORK_ITEM *Item, KWORK_ROUTINE Routine, void *Context)
{
    memset(&Item->Link, 0, sizeof(Item->Link));
    Item->Routine = Routine;
    Item->Context = Context;
    Item->Queued  = 0u;
}

static BOOLEAN MockQueueWorkItem(KWORK_ITEM *Item)
{
    if (g_irql > DISPATCH_LEVEL || Item == NULL || Item->Routine == NULL) {
        return false;
    }
    if (g_failQueueWorkItem || Item->Queued != 0u || g_workCount >= MOCK_WORK_CAP) {
        return false;
    }
    Item->Queued            = 1u;
    g_workQueue[g_workTail] = Item;
    g_workTail              = (g_workTail + 1u) % MOCK_WORK_CAP;
    g_workCount++;
    return true;
}

static void DrainWorkQueue(void)
{
    while (g_workCount > 0u) {
        KWORK_ITEM *item = g_workQueue[g_workHead];

        g_workQueue[g_workHead] = NULL;
        g_workHead              = (g_workHead + 1u) % MOCK_WORK_CAP;
        g_workCount--;
        item->Queued = 0u;
        item->Routine(item, item->Context);
    }
}

static void MockBugCheck(KAMOS_STOP_CODE Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3,
                         ULONG_PTR P4)
{
    g_stop.count++;
    g_stop.code = (int)Code;
    g_stop.p[0] = P1;
    g_stop.p[1] = P2;
    g_stop.p[2] = P3;
    g_stop.p[3] = P4;
    if (g_stop.armed) {
        longjmp(g_stop.jb, 1);
    }
    fprintf(stderr, "UNEXPECTED STOP code=%d p1=%#lx p2=%#lx p3=%#lx p4=%#lx\n", (int)Code,
            (unsigned long)P1, (unsigned long)P2, (unsigned long)P3, (unsigned long)P4);
    abort();
}

static const OB_OPS MockOps = {
    .Alloc         = MockAlloc,
    .Free          = MockFree,
    .InitMutex     = MockInitMutex,
    .AcquireMutex  = MockAcquireMutex,
    .ReleaseMutex  = MockReleaseMutex,
    .GetIrql       = MockGetIrql,
    .InitWorkItem  = MockInitWorkItem,
    .QueueWorkItem = MockQueueWorkItem,
    .BugCheck      = MockBugCheck,
};

/* ---- callback instrumentation ---- */
typedef struct TestBody {
    ULONG Marker;
    ULONG Id;
} TestBody;

static unsigned g_deleteCount;
static unsigned g_deleteLockViol;
static unsigned g_deleteIrqlViol;
static ULONG    g_lastDeletedId;

static unsigned g_closeCount;
static unsigned g_closeLockViol;
static ULONG    g_lastCloseHandleCount;

static void TestDeleteProc(void *Object)
{
    OB_HEADER *hdr  = ((OB_HEADER *)Object) - 1;
    TestBody  *body = (TestBody *)Object;

    if (g_locks.depth != 0u) {
        g_deleteLockViol++;
    }
    if (g_irql != PASSIVE_LEVEL) {
        g_deleteIrqlViol++;
    }
    g_deleteCount++;
    if (hdr->BodySize >= sizeof(TestBody)) {
        g_lastDeletedId = body->Id;
    }
}

static void TestCloseProc(void *Object, ULONG HandleCount)
{
    (void)Object;
    if (g_locks.depth != 0u) {
        g_closeLockViol++;
    }
    g_closeCount++;
    g_lastCloseHandleCount = HandleCount;
}

static void ResetTestEnv(void)
{
    g_irql              = PASSIVE_LEVEL;
    g_failQueueWorkItem = 0;
    g_workHead          = 0u;
    g_workTail          = 0u;
    g_workCount         = 0u;
    memset(g_workQueue, 0, sizeof(g_workQueue));
    memset(&g_locks, 0, sizeof(g_locks));
    g_deleteCount          = 0u;
    g_deleteLockViol       = 0u;
    g_deleteIrqlViol       = 0u;
    g_lastDeletedId        = 0u;
    g_closeCount           = 0u;
    g_closeLockViol        = 0u;
    g_lastCloseHandleCount = 0u;
    g_allocErrors          = 0u;
    ObiSetOps(&MockOps);
    ObiInitNamespace();
}

static void FinishTestChecks(void)
{
    OB_STATS st;

    ObiResetNamespace();
    DrainWorkQueue();
    ObiQueryStats(&st);

    KT_CHECK_EQ(g_irql, PASSIVE_LEVEL);
    KT_CHECK_EQ(g_workCount, 0u);
    KT_CHECK_EQ(g_locks.violations, 0u);
    KT_CHECK_EQ(g_locks.depth, 0u);
    KT_CHECK_EQ(g_deleteLockViol, 0u);
    KT_CHECK_EQ(g_deleteIrqlViol, 0u);
    KT_CHECK_EQ(g_closeLockViol, 0u);
    KT_CHECK_EQ(g_allocErrors, 0u);
    KT_CHECK_EQ(g_allocCount, 0u);
    KT_CHECK_EQ(g_allocBytes, 0u);
    KT_CHECK_EQ(st.LiveTypes, 0);
    KT_CHECK_EQ(st.LiveObjects, 0);
    KT_CHECK_EQ(st.LiveHandleTables, 0);
    KT_CHECK_EQ(st.LiveNamespaceEntries, 0);
}

#define RIGHT_READ  0x0001u
#define RIGHT_WRITE 0x0002u
#define RIGHT_EXEC  0x0004u
#define RIGHT_ALL   0x0007u

static OBJECT_TYPE *MakeTestType(const char *Name, ACCESS_MASK ValidMask)
{
    OBJECT_TYPE_INITIALIZER init = {
        .Name            = Name,
        .ValidAccessMask = ValidMask,
        .GenericMapping  = {.GenericRead    = RIGHT_READ,
                            .GenericWrite   = RIGHT_WRITE,
                            .GenericExecute = RIGHT_EXEC,
                            .GenericAll     = RIGHT_ALL},
        .DeleteProcedure = TestDeleteProc,
        .CloseProcedure  = TestCloseProc,
    };
    OBJECT_TYPE *type = NULL;
    NTSTATUS     st   = ObiCreateObjectType(&init, &type);

    return NT_SUCCESS(st) ? type : NULL;
}

static void MakeUnicodeString(UNICODE_STRING *Out, WCHAR *Buf, const char *Ascii)
{
    USHORT n = 0u;

    while (Ascii[n] != '\0') {
        Buf[n] = (WCHAR)(unsigned char)Ascii[n];
        n++;
    }
    Out->Length        = (USHORT)(n * 2u);
    Out->MaximumLength = (USHORT)(n * 2u);
    Out->Buffer        = Buf;
}

/* ---- tests ---- */

static void ob_se_stub(void)
{
    const ACCESS_TOKEN        *tok;
    const SECURITY_DESCRIPTOR *fakeDesc = (const SECURITY_DESCRIPTOR *)(uintptr_t)0xDEAD;
    GENERIC_MAPPING            mapping  = {
                    .GenericRead = RIGHT_READ | GENERIC_READ, /* verify generic bit stripped on output */
                    .GenericWrite   = RIGHT_WRITE,
                    .GenericExecute = RIGHT_EXEC,
                    .GenericAll     = RIGHT_ALL,
    };
    ACCESS_MASK granted = 0u;

    ResetTestEnv();
    tok = SeGetCurrentToken();
    KT_REQUIRE(tok != NULL);
    KT_CHECK(SeGetCurrentToken() == tok);

    KT_CHECK_EQ(SeAccessCheck(NULL, NULL, RIGHT_READ, &mapping, &granted),
                STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(SeAccessCheck(NULL, tok, RIGHT_READ, NULL, &granted), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(SeAccessCheck(NULL, tok, RIGHT_READ, &mapping, NULL), STATUS_INVALID_PARAMETER);

    KT_CHECK_EQ(
        SeAccessCheck(NULL, tok, GENERIC_READ | GENERIC_WRITE | 0x0010u, &mapping, &granted),
        STATUS_SUCCESS);
    KT_CHECK_EQ(granted, RIGHT_READ | RIGHT_WRITE | 0x0010u);
    KT_CHECK_EQ(granted & (GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | GENERIC_ALL), 0u);

    /* Non-NULL Descriptor must not be dereferenced while stubbed. */
    KT_CHECK_EQ(SeAccessCheck(fakeDesc, tok, GENERIC_ALL | GENERIC_EXECUTE, &mapping, &granted),
                STATUS_SUCCESS);
    KT_CHECK_EQ(granted, RIGHT_ALL);

    FinishTestChecks();
}

static void ob_descriptor_c4(void)
{
    const SECURITY_DESCRIPTOR *fakeDesc = (const SECURITY_DESCRIPTOR *)(uintptr_t)0xDEAD;
    OBJECT_TYPE_INITIALIZER    badInit  = {0};
    OBJECT_TYPE               *type     = NULL;
    OBJECT_TYPE                fakeType = {0};
    void                      *obj      = NULL;
    TestBody                  *body;

    ResetTestEnv();
    KT_CHECK_EQ(ObiCreateObjectType(NULL, &type), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(ObiCreateObjectType(&badInit, &type), STATUS_INVALID_PARAMETER);
    badInit.Name = "";
    KT_CHECK_EQ(ObiCreateObjectType(&badInit, &type), STATUS_INVALID_PARAMETER);
    badInit.Name =
        "0123456789012345678901234567890123456789012345678901234567890123"; /* 64 chars */
    KT_CHECK_EQ(ObiCreateObjectType(&badInit, &type), STATUS_INVALID_PARAMETER);

    type = MakeTestType("Widget", RIGHT_ALL);
    KT_REQUIRE(type != NULL);
    KT_CHECK_EQ(ObiCreateObjectType(&badInit, NULL), STATUS_INVALID_PARAMETER);

    /* C4: non-NULL Descriptor returns STATUS_NOT_IMPLEMENTED without dereferencing. */
    KT_CHECK_EQ(ObiCreateObject(type, sizeof(TestBody), fakeDesc, &obj), STATUS_NOT_IMPLEMENTED);
    KT_CHECK(obj == NULL);

    KT_CHECK_EQ(ObiCreateObject(NULL, sizeof(TestBody), NULL, &obj), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(ObiCreateObject(&fakeType, sizeof(TestBody), NULL, &obj), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(ObiCreateObject(type, sizeof(TestBody), NULL, NULL), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(ObiCreateObject(type, SIZE_MAX, NULL, &obj), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(ObiCreateObject(type, SIZE_MAX - 16u, NULL, &obj), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(ObiCreateObject(type, OB_MAX_BODY_SIZE + 1u, NULL, &obj), STATUS_INVALID_PARAMETER);

    KT_REQUIRE_EQ(ObiCreateObject(type, sizeof(TestBody), NULL, &obj), STATUS_SUCCESS);
    KT_CHECK_EQ((ULONG_PTR)obj % 16u, 0u);
    body = (TestBody *)obj;
    KT_CHECK_EQ(body->Marker, 0u);
    KT_CHECK_EQ(body->Id, 0u);

    ObiDereferenceObject(obj);
    KT_CHECK_EQ(g_deleteCount, 1u);

    /* Zero-sized body marker object works cleanly. */
    obj = NULL;
    KT_REQUIRE_EQ(ObiCreateObject(type, 0u, NULL, &obj), STATUS_SUCCESS);
    KT_CHECK_EQ((ULONG_PTR)obj % 16u, 0u);
    ObiDereferenceObject(obj);
    KT_CHECK_EQ(g_deleteCount, 2u);

    ObiDestroyObjectType(type);
    FinishTestChecks();
}

static void ob_handles(void)
{
    OBJECT_TYPE  *typeA;
    OBJECT_TYPE  *typeB;
    HANDLE_TABLE *tbl = NULL;
    void         *obj = NULL;
    void         *ref = NULL;
    HANDLE        h1  = 0u;
    HANDLE        h2  = 0u;
    HANDLE        seen[1000];
    HANDLE        fill[OB_HANDLE_TABLE_CAPACITY];
    unsigned      fillCount = 0u;
    NTSTATUS      st;

    ResetTestEnv();
    typeA = MakeTestType("TypeA", RIGHT_ALL);
    typeB = MakeTestType("TypeB", RIGHT_ALL);
    KT_REQUIRE(typeA != NULL && typeB != NULL);
    KT_REQUIRE_EQ(ObiCreateHandleTable(&tbl), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiCreateObject(typeA, sizeof(TestBody), NULL, &obj), STATUS_SUCCESS);
    ((TestBody *)obj)->Id = 42u;

    /* HANDLE 0, misaligned handles, slot 0, zero generation, and out-of-range slot are invalid. */
    KT_CHECK_EQ(ObiReferenceObjectByHandle(tbl, 0u, 0u, NULL, &ref), STATUS_INVALID_HANDLE);
    KT_CHECK_EQ(ObiCloseHandle(tbl, 0u), STATUS_INVALID_HANDLE);
    KT_CHECK_EQ(
        ObiReferenceObjectByHandle(tbl, (UINT64_C(1) << OB_HANDLE_GEN_SHIFT), 0u, NULL, &ref),
        STATUS_INVALID_HANDLE);
    KT_CHECK_EQ(
        ObiReferenceObjectByHandle(tbl, (UINT64_C(1) << OB_HANDLE_INDEX_SHIFT), 0u, NULL, &ref),
        STATUS_INVALID_HANDLE);
    KT_CHECK_EQ(
        ObiReferenceObjectByHandle(tbl,
                                   (UINT64_C(1) << OB_HANDLE_GEN_SHIFT) |
                                       ((ULONG64)OB_HANDLE_TABLE_CAPACITY << OB_HANDLE_INDEX_SHIFT),
                                   0u, NULL, &ref),
        STATUS_INVALID_HANDLE);

    KT_REQUIRE_EQ(ObiInsertHandle(tbl, obj, RIGHT_READ | RIGHT_WRITE, 0u, &h1), STATUS_SUCCESS);
    KT_CHECK_EQ(h1 & 3u, 0u);
    KT_CHECK(h1 != 0u);
    KT_CHECK_EQ(ObiReferenceObjectByHandle(tbl, h1 | 1u, 0u, NULL, &ref), STATUS_INVALID_HANDLE);
    KT_CHECK_EQ(ObiReferenceObjectByHandle(tbl, h1 | 2u, 0u, NULL, &ref), STATUS_INVALID_HANDLE);
    KT_CHECK_EQ(ObiReferenceObjectByHandle(tbl, h1 | 3u, 0u, NULL, &ref), STATUS_INVALID_HANDLE);

    /* Wrong type returns STATUS_INVALID_HANDLE (C6). */
    KT_CHECK_EQ(ObiReferenceObjectByHandle(tbl, h1, RIGHT_READ, typeB, &ref),
                STATUS_INVALID_HANDLE);
    KT_REQUIRE_EQ(ObiReferenceObjectByHandle(tbl, h1, RIGHT_READ, typeA, &ref), STATUS_SUCCESS);
    KT_CHECK(ref == obj);
    ObiDereferenceObject(ref);

    /* Second handle verifies CloseProcedure handle-count argument (ob.h:31). */
    KT_REQUIRE_EQ(ObiInsertHandle(tbl, obj, RIGHT_READ, 0u, &h2), STATUS_SUCCESS);
    KT_CHECK_EQ(ObiCloseHandle(tbl, h1), STATUS_SUCCESS);
    KT_CHECK_EQ(g_closeCount, 1u);
    KT_CHECK_EQ(g_lastCloseHandleCount, 1u);
    KT_CHECK_EQ(ObiReferenceObjectByHandle(tbl, h1, 0u, NULL, &ref), STATUS_INVALID_HANDLE);
    KT_CHECK_EQ(ObiCloseHandle(tbl, h1), STATUS_INVALID_HANDLE);
    KT_CHECK_EQ(ObiCloseHandle(tbl, h2), STATUS_SUCCESS);
    KT_CHECK_EQ(g_closeCount, 2u);
    KT_CHECK_EQ(g_lastCloseHandleCount, 0u);

    /* Stale generation and 1000 close/reopen cycles never recycle a handle value. */
    for (unsigned i = 0u; i < 1000u; i++) {
        HANDLE h = 0u;

        KT_REQUIRE_EQ(ObiInsertHandle(tbl, obj, RIGHT_READ, 0u, &h), STATUS_SUCCESS);
        KT_CHECK_EQ(h & 3u, 0u);
        for (unsigned j = 0u; j < i; j++) {
            KT_REQUIRE(seen[j] != h);
        }
        seen[i] = h;
        if (i > 0u) {
            KT_CHECK_EQ(ObiReferenceObjectByHandle(tbl, seen[i - 1u], 0u, NULL, &ref),
                        STATUS_INVALID_HANDLE);
        }
        KT_REQUIRE_EQ(ObiReferenceObjectByHandle(tbl, h, RIGHT_READ, typeA, &ref), STATUS_SUCCESS);
        ObiDereferenceObject(ref);
        KT_REQUIRE_EQ(ObiCloseHandle(tbl, h), STATUS_SUCCESS);
    }

    /* Fill to capacity (255 usable handles); 256th fails with STATUS_INSUFFICIENT_RESOURCES. */
    for (unsigned i = 0u; i < OB_HANDLE_TABLE_CAPACITY - 1u; i++) {
        st = ObiInsertHandle(tbl, obj, RIGHT_READ, 0u, &fill[fillCount]);
        KT_REQUIRE_EQ(st, STATUS_SUCCESS);
        fillCount++;
    }
    KT_CHECK_EQ(ObiInsertHandle(tbl, obj, RIGHT_READ, 0u, &h1), STATUS_INSUFFICIENT_RESOURCES);

    /* Closing one slot makes room again. */
    KT_REQUIRE_EQ(ObiCloseHandle(tbl, fill[0]), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiInsertHandle(tbl, obj, RIGHT_READ, 0u, &fill[0]), STATUS_SUCCESS);

    /* Destroy table closes all remaining handles cleanly outside rank 10. */
    ObiDereferenceObject(obj); /* Only handle refs keep obj alive now. */
    KT_CHECK_EQ(g_deleteCount, 0u);
    ObiDestroyHandleTable(tbl);
    KT_CHECK_EQ(g_deleteCount, 1u);
    KT_CHECK_EQ(g_lastDeletedId, 42u);

    ObiDestroyObjectType(typeA);
    ObiDestroyObjectType(typeB);
    FinishTestChecks();
}

static void ob_deferred_delete(void)
{
    OBJECT_TYPE *type;
    void        *obj = NULL;
    OB_HEADER   *hdr;
    OB_STATS     before;
    OB_STATS     after;
    int          stopped;
    KWORK_ITEM   savedItem;

    ResetTestEnv();
    type = MakeTestType("Defer", RIGHT_ALL);
    KT_REQUIRE(type != NULL);

    /* Immediate delete at PASSIVE_LEVEL. */
    ObiQueryStats(&before);
    KT_REQUIRE_EQ(ObiCreateObject(type, sizeof(TestBody), NULL, &obj), STATUS_SUCCESS);
    ((TestBody *)obj)->Id = 7u;
    ObiDereferenceObject(obj);
    ObiQueryStats(&after);
    KT_CHECK_EQ(g_deleteCount, 1u);
    KT_CHECK_EQ(g_lastDeletedId, 7u);
    KT_CHECK_EQ(after.DeferredQueued - before.DeferredQueued, 0);
    KT_CHECK_EQ(after.DeferredCompleted - before.DeferredCompleted, 0);

    /* Deferred delete at DISPATCH_LEVEL: not deleted until drained at PASSIVE_LEVEL. */
    g_deleteCount = 0u;
    ObiQueryStats(&before);
    KT_REQUIRE_EQ(ObiCreateObject(type, sizeof(TestBody), NULL, &obj), STATUS_SUCCESS);
    ((TestBody *)obj)->Id = 99u;
    ObiReferenceObject(obj);

    g_irql = DISPATCH_LEVEL;
    ObiDereferenceObject(obj); /* 2 -> 1 */
    KT_CHECK_EQ(g_deleteCount, 0u);
    KT_CHECK_EQ(g_workCount, 0u);
    ObiDereferenceObject(obj); /* 1 -> 0: queued */
    KT_CHECK_EQ(g_deleteCount, 0u);
    KT_CHECK_EQ(g_workCount, 1u);
    ObiQueryStats(&after);
    KT_CHECK_EQ(after.DeferredQueued - before.DeferredQueued, 1);
    KT_CHECK_EQ(after.DeferredCompleted - before.DeferredCompleted, 0);

    /* Invoking the work-item routine above PASSIVE_LEVEL must BugCheck with IRQL violation. */
    savedItem = *g_workQueue[g_workHead];
    OB_CATCH(stopped, savedItem.Routine(&savedItem, savedItem.Context));
    KT_CHECK_EQ(stopped, 1);
    KT_CHECK_EQ(g_stop.code, KAMOS_STOP_IRQL_VIOLATION);
    KT_CHECK_EQ(g_deleteCount, 0u);

    g_irql = PASSIVE_LEVEL;
    DrainWorkQueue();
    ObiQueryStats(&after);
    KT_CHECK_EQ(g_deleteCount, 1u);
    KT_CHECK_EQ(g_lastDeletedId, 99u);
    KT_CHECK_EQ(after.DeferredCompleted - before.DeferredCompleted, 1);

    /* BugCheck paths: NULL ref, bad magic, underflow, overflow, QueueWorkItem failure, IRQL. */
    OB_CATCH(stopped, ObiReferenceObject(NULL));
    KT_CHECK_EQ(stopped, 1);
    KT_CHECK_EQ(g_stop.code, KAMOS_STOP_ASSERTION_FAILED);

    KT_REQUIRE_EQ(ObiCreateObject(type, sizeof(TestBody), NULL, &obj), STATUS_SUCCESS);
    hdr = ((OB_HEADER *)obj) - 1;

    hdr->Magic = 0x12345678u;
    OB_CATCH(stopped, ObiReferenceObject(obj));
    KT_CHECK_EQ(stopped, 1);
    KT_CHECK_EQ(g_stop.code, KAMOS_STOP_ASSERTION_FAILED);

    OB_CATCH(stopped, ObiDereferenceObject(obj));
    KT_CHECK_EQ(stopped, 1);
    KT_CHECK_EQ(g_stop.code, KAMOS_STOP_ASSERTION_FAILED);
    hdr->Magic = OB_HEADER_MAGIC;

    hdr->RefCount = 0;
    OB_CATCH(stopped, ObiDereferenceObject(obj));
    KT_CHECK_EQ(stopped, 1);
    KT_CHECK_EQ(g_stop.code, KAMOS_STOP_ASSERTION_FAILED);

    hdr->RefCount = INT64_MAX;
    OB_CATCH(stopped, ObiReferenceObject(obj));
    KT_CHECK_EQ(stopped, 1);
    KT_CHECK_EQ(g_stop.code, KAMOS_STOP_ASSERTION_FAILED);

    hdr->RefCount       = 1;
    g_irql              = DISPATCH_LEVEL;
    g_failQueueWorkItem = 1;
    OB_CATCH(stopped, ObiDereferenceObject(obj));
    KT_CHECK_EQ(stopped, 1);
    KT_CHECK_EQ(g_stop.code, KAMOS_STOP_ASSERTION_FAILED);
    g_failQueueWorkItem = 0;

    void *tmp = NULL;
    OB_CATCH(stopped, (void)ObiCreateObject(type, sizeof(TestBody), NULL, &tmp));
    KT_CHECK_EQ(stopped, 1);
    KT_CHECK_EQ(g_stop.code, KAMOS_STOP_IRQL_VIOLATION);

    g_irql = DEVICE_LEVEL;
    OB_CATCH(stopped, ObiReferenceObject(obj));
    KT_CHECK_EQ(stopped, 1);
    KT_CHECK_EQ(g_stop.code, KAMOS_STOP_IRQL_VIOLATION);

    g_irql        = PASSIVE_LEVEL;
    hdr->RefCount = 1;
    ObiDereferenceObject(obj);

    ObiDestroyObjectType(type);
    FinishTestChecks();
}

static void ob_access_dup(void)
{
    OBJECT_TYPE  *type;
    OBJECT_TYPE  *wideType;
    HANDLE_TABLE *tblA = NULL;
    HANDLE_TABLE *tblB = NULL;
    HANDLE_TABLE *low;
    HANDLE_TABLE *high;
    void         *obj  = NULL;
    void         *wobj = NULL;
    void         *ref  = NULL;
    HANDLE        hSrc = 0u;
    HANDLE        hDup = 0u;
    HANDLE        hBad = 0u;

    ResetTestEnv();
    type     = MakeTestType("Access", RIGHT_READ | RIGHT_WRITE);
    wideType = MakeTestType("Wide", 0xFFFFFFFFu);
    KT_REQUIRE(type != NULL && wideType != NULL);
    KT_REQUIRE_EQ(ObiCreateHandleTable(&tblA), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiCreateHandleTable(&tblB), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiCreateObject(type, sizeof(TestBody), NULL, &obj), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiCreateObject(wideType, sizeof(TestBody), NULL, &wobj), STATUS_SUCCESS);

    /* Outside ValidAccessMask, generic bits, and bad attributes rejected. */
    KT_CHECK_EQ(ObiInsertHandle(tblA, obj, RIGHT_EXEC, 0u, &hBad), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(ObiInsertHandle(tblA, wobj, GENERIC_READ, 0u, &hBad), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(ObiInsertHandle(tblA, wobj, GENERIC_WRITE, 0u, &hBad), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(ObiInsertHandle(tblA, wobj, GENERIC_EXECUTE, 0u, &hBad), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(ObiInsertHandle(tblA, wobj, GENERIC_ALL, 0u, &hBad), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(ObiInsertHandle(tblA, obj, RIGHT_READ, 0x2u, &hBad), STATUS_INVALID_PARAMETER);

    KT_REQUIRE_EQ(ObiInsertHandle(tblA, obj, RIGHT_READ, OB_HANDLE_INHERIT, &hSrc), STATUS_SUCCESS);
    KT_CHECK_EQ(ObiReferenceObjectByHandle(tblA, hSrc, RIGHT_WRITE, type, &ref),
                STATUS_ACCESS_DENIED);

    /* Duplicate widening and generic bits denied; invalid handle checked BEFORE access denied. */
    KT_CHECK_EQ(ObiDuplicateHandle(tblA, hSrc, tblB, RIGHT_READ | RIGHT_WRITE, &hDup),
                STATUS_ACCESS_DENIED);
    KT_CHECK_EQ(ObiDuplicateHandle(tblA, hSrc, tblB, GENERIC_READ, &hDup), STATUS_ACCESS_DENIED);
    KT_CHECK_EQ(ObiDuplicateHandle(tblA, hSrc + (UINT64_C(1) << OB_HANDLE_GEN_SHIFT), tblB,
                                   RIGHT_WRITE, &hDup),
                STATUS_INVALID_HANDLE);
    KT_CHECK_EQ(ObiDuplicateHandle(tblA, (UINT64_C(1) << OB_HANDLE_GEN_SHIFT) | 8u, tblB,
                                   RIGHT_WRITE, &hDup),
                STATUS_INVALID_HANDLE);

    /* Same-table duplicate works. */
    KT_REQUIRE_EQ(ObiDuplicateHandle(tblA, hSrc, tblA, RIGHT_READ, &hDup), STATUS_SUCCESS);
    KT_CHECK(hDup != hSrc);
    KT_REQUIRE_EQ(ObiCloseHandle(tblA, hDup), STATUS_SUCCESS);
    KT_CHECK_EQ(ObiDuplicateHandle(tblA, hDup, tblB, RIGHT_WRITE, &hDup), STATUS_INVALID_HANDLE);

    /* Both (low, high) and (high, low) lock in ascending address order without violations. */
    if ((ULONG_PTR)tblA < (ULONG_PTR)tblB) {
        low  = tblA;
        high = tblB;
    } else {
        low  = tblB;
        high = tblA;
    }
    KT_REQUIRE_EQ(ObiDuplicateHandle(low, hSrc, high, RIGHT_READ, &hDup), STATUS_SUCCESS);
    if (tblA == low) {
        HANDLE hBack = 0u;

        KT_REQUIRE_EQ(ObiDuplicateHandle(high, hDup, low, RIGHT_READ, &hBack), STATUS_SUCCESS);
        KT_REQUIRE_EQ(ObiCloseHandle(low, hBack), STATUS_SUCCESS);
    } else {
        HANDLE hBack = 0u;

        KT_REQUIRE_EQ(ObiDuplicateHandle(high, hSrc, low, RIGHT_READ, &hBack), STATUS_SUCCESS);
        KT_REQUIRE_EQ(ObiCloseHandle(low, hBack), STATUS_SUCCESS);
    }
    KT_CHECK_EQ(g_locks.violations, 0u);
    KT_CHECK(g_locks.sameRankPairs >= 2u);
    KT_CHECK_EQ(g_locks.ascPairs, g_locks.sameRankPairs);

    /* Duplicate into full target returns STATUS_INSUFFICIENT_RESOURCES cleanly. */
    ObiDestroyHandleTable(tblB);
    KT_REQUIRE_EQ(ObiCreateHandleTable(&tblB), STATUS_SUCCESS);
    for (unsigned i = 0u; i < OB_HANDLE_TABLE_CAPACITY - 1u; i++) {
        HANDLE hf = 0u;

        KT_REQUIRE_EQ(ObiInsertHandle(tblB, obj, RIGHT_READ, 0u, &hf), STATUS_SUCCESS);
    }
    KT_CHECK_EQ(ObiDuplicateHandle(tblA, hSrc, tblB, RIGHT_READ, &hDup),
                STATUS_INSUFFICIENT_RESOURCES);

    ObiDestroyHandleTable(tblB);
    ObiDestroyHandleTable(tblA);
    ObiDereferenceObject(wobj);
    ObiDereferenceObject(obj);
    ObiDestroyObjectType(wideType);
    ObiDestroyObjectType(type);
    FinishTestChecks();
}

static void ob_inherit(void)
{
    OBJECT_TYPE  *type;
    HANDLE_TABLE *parent = NULL;
    HANDLE_TABLE *child  = NULL;
    void         *objInh = NULL;
    void         *objNo  = NULL;
    void         *objGen = NULL;
    void         *ref    = NULL;
    HANDLE        hInh   = 0u;
    HANDLE        hNo    = 0u;
    HANDLE        hTmp   = 0u;
    HANDLE        hGen   = 0u;
    HANDLE        hNew   = 0u;

    ResetTestEnv();
    type = MakeTestType("Inherit", RIGHT_ALL);
    KT_REQUIRE(type != NULL);
    KT_REQUIRE_EQ(ObiCreateHandleTable(&parent), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiCreateHandleTable(&child), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiCreateObject(type, sizeof(TestBody), NULL, &objInh), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiCreateObject(type, sizeof(TestBody), NULL, &objNo), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiCreateObject(type, sizeof(TestBody), NULL, &objGen), STATUS_SUCCESS);

    KT_CHECK_EQ(ObiInheritHandles(parent, parent), STATUS_INVALID_PARAMETER);

    /* Create inheritable, non-inheritable, and a higher-generation inheritable handle. */
    KT_REQUIRE_EQ(ObiInsertHandle(parent, objInh, RIGHT_READ, OB_HANDLE_INHERIT, &hInh),
                  STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiInsertHandle(parent, objNo, RIGHT_READ, 0u, &hNo), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiInsertHandle(parent, objGen, RIGHT_READ, 0u, &hTmp), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiCloseHandle(parent, hTmp), STATUS_SUCCESS);
    KT_REQUIRE_EQ(
        ObiInsertHandle(parent, objGen, RIGHT_READ | RIGHT_WRITE, OB_HANDLE_INHERIT, &hGen),
        STATUS_SUCCESS);
    KT_CHECK(hGen != hTmp);

    /* Non-empty target must be rejected. */
    KT_REQUIRE_EQ(ObiInsertHandle(child, objNo, RIGHT_READ, 0u, &hTmp), STATUS_SUCCESS);
    KT_CHECK_EQ(ObiInheritHandles(parent, child), STATUS_INVALID_PARAMETER);
    KT_REQUIRE_EQ(ObiCloseHandle(child, hTmp), STATUS_SUCCESS);

    KT_REQUIRE_EQ(ObiInheritHandles(parent, child), STATUS_SUCCESS);
    KT_CHECK_EQ(g_locks.violations, 0u);

    /* Drop creator refs and destroy parent; inherited objects remain alive in child. */
    ObiDereferenceObject(objInh);
    ObiDereferenceObject(objNo);
    ObiDereferenceObject(objGen);
    ObiDestroyHandleTable(parent);

    KT_CHECK_EQ(g_deleteCount, 1u); /* Only objNo deleted. */
    KT_CHECK_EQ(ObiReferenceObjectByHandle(child, hNo, RIGHT_READ, type, &ref),
                STATUS_INVALID_HANDLE);
    KT_REQUIRE_EQ(ObiReferenceObjectByHandle(child, hInh, RIGHT_READ, type, &ref), STATUS_SUCCESS);
    KT_CHECK(ref == objInh);
    ObiDereferenceObject(ref);
    KT_REQUIRE_EQ(ObiReferenceObjectByHandle(child, hGen, RIGHT_WRITE, type, &ref), STATUS_SUCCESS);
    KT_CHECK(ref == objGen);
    ObiDereferenceObject(ref);

    /* Closing and reopening an inherited slot in child must not recycle its handle value. */
    KT_REQUIRE_EQ(ObiCloseHandle(child, hInh), STATUS_SUCCESS);
    KT_CHECK_EQ(g_deleteCount, 2u);
    KT_REQUIRE_EQ(ObiInsertHandle(child, objGen, RIGHT_READ, 0u, &hNew), STATUS_SUCCESS);
    KT_CHECK(hNew != hInh);

    ObiDestroyHandleTable(child);
    KT_CHECK_EQ(g_deleteCount, 3u);
    ObiDestroyObjectType(type);
    FinishTestChecks();
}

static void ob_namespace(void)
{
    OBJECT_TYPE   *typeA;
    OBJECT_TYPE   *typeB;
    HANDLE_TABLE  *tbl     = NULL;
    void          *obj1    = NULL;
    void          *obj2    = NULL;
    void          *obj3    = NULL;
    void          *found   = NULL;
    HANDLE         h       = 0u;
    ACCESS_MASK    granted = 0u;
    WCHAR          buf1[64];
    WCHAR          buf2[64];
    WCHAR          buf3[64];
    WCHAR          bufBig[260];
    UNICODE_STRING p1, p2, p3, pBig;

    ResetTestEnv();
    typeA = MakeTestType("NsA", RIGHT_ALL);
    typeB = MakeTestType("NsB", RIGHT_ALL);
    KT_REQUIRE(typeA != NULL && typeB != NULL);
    KT_REQUIRE_EQ(ObiCreateHandleTable(&tbl), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiCreateObject(typeA, sizeof(TestBody), NULL, &obj1), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiCreateObject(typeA, sizeof(TestBody), NULL, &obj2), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiCreateObject(typeA, sizeof(TestBody), NULL, &obj3), STATUS_SUCCESS);

    /* Case-insensitive ASCII lookup and duplicate collision. */
    MakeUnicodeString(&p1, buf1, "\\Base\\Obj");
    MakeUnicodeString(&p2, buf2, "\\base\\obj");
    MakeUnicodeString(&p3, buf3, "\\BASE\\OBJ");
    KT_REQUIRE_EQ(ObiInsertObject(obj1, &p1), STATUS_SUCCESS);
    KT_CHECK_EQ(ObiInsertObject(obj2, &p2), STATUS_OBJECT_NAME_COLLISION);

    KT_REQUIRE_EQ(ObiReferenceObjectByName(&p2, typeA, GENERIC_READ, &granted, &found),
                  STATUS_SUCCESS);
    KT_CHECK(found == obj1);
    KT_CHECK_EQ(granted, RIGHT_READ);
    KT_REQUIRE_EQ(ObiInsertHandle(tbl, found, granted, 0u, &h), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiCloseHandle(tbl, h), STATUS_SUCCESS);
    ObiDereferenceObject(found);

    /* Type mismatch returns STATUS_INVALID_PARAMETER (C6 / ob.h:92). */
    KT_CHECK_EQ(ObiReferenceObjectByName(&p3, typeB, RIGHT_READ, &granted, &found),
                STATUS_INVALID_PARAMETER);

    /* Non-ASCII Latin-1 letters (0x00C9 vs 0x00E9) remain DISTINCT under ASCII-only folding. */
    MakeUnicodeString(&p2, buf2, "\\Cafe\\X");
    MakeUnicodeString(&p3, buf3, "\\Cafe\\X");
    buf2[6] = 0x00C9u;
    buf3[6] = 0x00E9u;
    KT_REQUIRE_EQ(ObiInsertObject(obj2, &p2), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiInsertObject(obj3, &p3), STATUS_SUCCESS);
    KT_REQUIRE_EQ(ObiReferenceObjectByName(&p2, typeA, RIGHT_READ, &granted, &found),
                  STATUS_SUCCESS);
    KT_CHECK(found == obj2);
    ObiDereferenceObject(found);
    KT_REQUIRE_EQ(ObiReferenceObjectByName(&p3, typeA, RIGHT_READ, &granted, &found),
                  STATUS_SUCCESS);
    KT_CHECK(found == obj3);
    ObiDereferenceObject(found);

    /* Missing path and NULL out-parameters. */
    MakeUnicodeString(&p1, buf1, "\\Missing");
    KT_CHECK_EQ(ObiReferenceObjectByName(&p1, NULL, RIGHT_READ, &granted, &found),
                STATUS_OBJECT_NAME_NOT_FOUND);
    KT_CHECK_EQ(ObiReferenceObjectByName(&p1, NULL, RIGHT_READ, NULL, &found),
                STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(ObiReferenceObjectByName(&p1, NULL, RIGHT_READ, &granted, NULL),
                STATUS_INVALID_PARAMETER);

    /* Invalid path rejection matrix. */
    KT_CHECK_EQ(ObiInsertObject(obj1, NULL), STATUS_INVALID_PARAMETER);
    p1.Buffer        = NULL;
    p1.Length        = 4u;
    p1.MaximumLength = 4u;
    KT_CHECK_EQ(ObiInsertObject(obj1, &p1), STATUS_INVALID_PARAMETER);

    MakeUnicodeString(&p1, buf1, "");
    KT_CHECK_EQ(ObiInsertObject(obj1, &p1), STATUS_INVALID_PARAMETER);
    MakeUnicodeString(&p1, buf1, "Base\\Obj");
    KT_CHECK_EQ(ObiInsertObject(obj1, &p1), STATUS_INVALID_PARAMETER);
    MakeUnicodeString(&p1, buf1, "\\");
    KT_CHECK_EQ(ObiInsertObject(obj1, &p1), STATUS_INVALID_PARAMETER);
    MakeUnicodeString(&p1, buf1, "\\Base\\");
    KT_CHECK_EQ(ObiInsertObject(obj1, &p1), STATUS_INVALID_PARAMETER);
    MakeUnicodeString(&p1, buf1, "\\\\Base");
    KT_CHECK_EQ(ObiInsertObject(obj1, &p1), STATUS_INVALID_PARAMETER);
    MakeUnicodeString(&p1, buf1, "\\Base\\\\Obj");
    KT_CHECK_EQ(ObiInsertObject(obj1, &p1), STATUS_INVALID_PARAMETER);

    MakeUnicodeString(&p1, buf1, "\\Base\\Obj");
    p1.Length = 5u; /* odd byte length */
    KT_CHECK_EQ(ObiInsertObject(obj1, &p1), STATUS_INVALID_PARAMETER);
    p1.Length        = 10u;
    p1.MaximumLength = 8u; /* Length > MaximumLength */
    KT_CHECK_EQ(ObiInsertObject(obj1, &p1), STATUS_INVALID_PARAMETER);
    MakeUnicodeString(&p1, buf1, "\\B_O");
    buf1[2] = 0u; /* embedded NUL */
    KT_CHECK_EQ(ObiInsertObject(obj1, &p1), STATUS_INVALID_PARAMETER);

    /* Exact OB_MAX_PATH_BYTES (512 bytes = 256 WCHARs) accepted; 514 rejected. */
    bufBig[0] = (WCHAR)'\\';
    for (unsigned i = 1u; i < 256u; i++) {
        bufBig[i] = (WCHAR)'a';
    }
    pBig.Buffer        = bufBig;
    pBig.Length        = OB_MAX_PATH_BYTES;
    pBig.MaximumLength = OB_MAX_PATH_BYTES;
    KT_REQUIRE_EQ(ObiInsertObject(obj1, &pBig), STATUS_SUCCESS);
    pBig.Length        = OB_MAX_PATH_BYTES + 2u;
    pBig.MaximumLength = OB_MAX_PATH_BYTES + 2u;
    KT_CHECK_EQ(ObiInsertObject(obj1, &pBig), STATUS_INVALID_PARAMETER);

    ObiDestroyHandleTable(tbl);
    ObiDereferenceObject(obj1);
    ObiDereferenceObject(obj2);
    ObiDereferenceObject(obj3);
    ObiResetNamespace(); /* Drops namespace refs and triggers deletes outside rank 20. */
    KT_CHECK_EQ(g_deleteCount, 3u);
    ObiDestroyObjectType(typeA);
    ObiDestroyObjectType(typeB);
    FinishTestChecks();
}

int main(void)
{
    static const kt_case cases[] = {
        KT_CASE("ob", ob_se_stub),    KT_CASE("ob", ob_descriptor_c4),
        KT_CASE("ob", ob_handles),    KT_CASE("ob", ob_deferred_delete),
        KT_CASE("ob", ob_access_dup), KT_CASE("ob", ob_inherit),
        KT_CASE("ob", ob_namespace),
    };
    return kt_run(cases, KAMOS_ARRAY_SIZE(cases)) == 0u ? 0 : 1;
}

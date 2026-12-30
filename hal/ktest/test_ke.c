/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * In-kernel tests for W2-19: bounded DPC drain, preemptive UP threads, KEVENT, blocking KMUTEX,
 * per-thread lock-rank tracking, interrupt spinlocks, monotonic timeouts/delays, KWORK_ITEM, and
 * 10 000 create/exit/reap lifecycle cycles. Owner: A05.
 */

#include "../../ntoskrnl/ke/ke_internal.h"
#include "../../ntoskrnl/mm/mm_internal.h"
#include "ktest_internal.h"

extern BOOLEAN KtSentinelLoop(volatile ULONG *Counter, volatile ULONG *Stop, ULONG64 Seed);

static ULONG64 FlagIf(void)
{
    return ArchReadRflags() & ARCH_RFLAGS_IF;
}

/* ---- 1. Bounded self-requeueing DPC (C3) ----------------------------------------------------- */

#define SELF_DPC_TARGET 250u

typedef struct _SELF_DPC_CTX {
    volatile ULONG Runs;
    volatile ULONG MaxRuns;
    volatile ULONG SawLevelOk;
    volatile ULONG SentinelRuns;
} SELF_DPC_CTX;

static void SelfRequeueRoutine(KDPC *Dpc, void *Context)
{
    SELF_DPC_CTX *ctx = (SELF_DPC_CTX *)Context;
    ULONG         n   = ctx->Runs + 1u;

    ctx->Runs = n;
    if (KeGetCurrentIrql() != DISPATCH_LEVEL || FlagIf() != ARCH_RFLAGS_IF) {
        ctx->SawLevelOk = 0u;
    }
    if (n < ctx->MaxRuns) {
        (void)KeInsertQueueDpc(Dpc);
    }
}

static void SentinelDpcRoutine(KDPC *Dpc, void *Context)
{
    SELF_DPC_CTX *ctx = (SELF_DPC_CTX *)Context;

    (void)Dpc;
    ctx->SentinelRuns++;
}

static void DpcSelfRequeueBounded(void)
{
    SELF_DPC_CTX ctx = {0u, SELF_DPC_TARGET, 1u, 0u};
    KDPC         selfDpc;
    KDPC         sentinelDpc;
    ULONG64      runs0, cap0, passes0;
    ULONG64      runs1, cap1, passes1;
    ULONG        afterFirst;
    ULONG64      progress = 0u;
    ULONG64      deadline;
    KIRQL        oldIrql;

    KeInstallDispatchHandler();
    KeInitializeDpc(&selfDpc, SelfRequeueRoutine, &ctx);
    KeInitializeDpc(&sentinelDpc, SentinelDpcRoutine, &ctx);

    /* Duplicate queue rejection while held at DISPATCH_LEVEL. */
    KeRaiseIrql(DISPATCH_LEVEL, &oldIrql);
    KTX_CHECK(KeInsertQueueDpc(&sentinelDpc));
    KTX_CHECK(!KeInsertQueueDpc(&sentinelDpc));
    KTX_CHECK_EQ(ctx.SentinelRuns, 0u);
    KeLowerIrql(oldIrql);
    KTX_CHECK_EQ(ctx.SentinelRuns, 1u);
    ctx.SentinelRuns = 0u;

    /* Self-requeueing DPC must hit KE_DPC_DRAIN_LIMIT instead of starving PASSIVE_LEVEL. */
    KeTestGetDpcStats(&runs0, &cap0, &passes0);
    KTX_CHECK(KeInsertQueueDpc(&selfDpc));
    afterFirst = ctx.Runs;
    KeTestGetDpcStats(&runs1, &cap1, &passes1);
    KTX_CHECK(afterFirst >= KE_DPC_DRAIN_LIMIT);
    KTX_CHECK(afterFirst < SELF_DPC_TARGET);
    KTX_CHECK(cap1 > cap0);

    /* Queue an ordinary sentinel DPC behind the remaining backlog: zero drops. */
    (void)KeInsertQueueDpc(&sentinelDpc);
    deadline = HalQueryMonotonicTime() + 30000000ull; /* 3 s */
    while ((ctx.Runs < SELF_DPC_TARGET || ctx.SentinelRuns < 1u) &&
           HalQueryMonotonicTime() < deadline) {
        progress++;
    }
    KTX_CHECK_EQ(ctx.Runs, SELF_DPC_TARGET);
    KTX_CHECK_EQ(ctx.SentinelRuns, 1u);
    KTX_CHECK_EQ(ctx.SawLevelOk, 1u);
    KTX_CHECK(progress > 0u);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KtNoteU64("first_burst", afterFirst);
    KtNoteU64("runs", ctx.Runs);
    KtNoteU64("cap_hits", cap1 - cap0);
    KtNoteU64("progress", progress);
    (void)runs0;
    (void)runs1;
    (void)passes0;
    (void)passes1;
}

/* ---- 2. Preemptive context switch & callee-saved registers --------------------------------- */

typedef struct _PREEMPT_CTX {
    volatile ULONG Counter;
    volatile ULONG Stop;
    ULONG64        Seed;
    BOOLEAN        SentinelOk;
    BOOLEAN        EntryOk;
    KEVENT         Done;
} PREEMPT_CTX;

static void PreemptWorker(void *Context)
{
    PREEMPT_CTX *ctx = (PREEMPT_CTX *)Context;

    ctx->EntryOk    = (KeGetCurrentIrql() == PASSIVE_LEVEL && FlagIf() == ARCH_RFLAGS_IF);
    ctx->SentinelOk = KtSentinelLoop(&ctx->Counter, &ctx->Stop, ctx->Seed);
    (void)KeSetEvent(&ctx->Done);
}

static void SchedPreemptTwoThreads(void)
{
    PREEMPT_CTX a;
    PREEMPT_CTX b;
    ULONG64     deadline;
    ULONG       a1 = 0u, b1 = 0u, a2 = 0u, b2 = 0u;
    BOOLEAN     sawBoth = false;

    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    a.Seed = 0xCAFEBABE12345678ull;
    b.Seed = 0x0123456789ABCDEFull;

    KeInstallDispatchHandler();
    KeInitializeEvent(&a.Done, NotificationEvent, false);
    KeInitializeEvent(&b.Done, NotificationEvent, false);
    KTX_REQUIRE_EQ(KeCreateThread(PreemptWorker, &a, KE_PRIORITY_DEFAULT, NULL), STATUS_SUCCESS);
    KTX_REQUIRE_EQ(KeCreateThread(PreemptWorker, &b, KE_PRIORITY_DEFAULT, NULL), STATUS_SUCCESS);

    deadline = HalQueryMonotonicTime() + 30000000ull; /* 3 s */
    while (HalQueryMonotonicTime() < deadline) {
        if (a.Counter > 0u && b.Counter > 0u) {
            if (a1 == 0u) {
                a1 = a.Counter;
                b1 = b.Counter;
            } else if (a.Counter > a1 && b.Counter > b1) {
                a2      = a.Counter;
                b2      = b.Counter;
                sawBoth = true;
                break;
            }
        }
        (void)KeDelayExecutionThread(100000); /* 10 ms */
    }
    a.Stop = 1u;
    b.Stop = 1u;
    KTX_CHECK_EQ(KeWaitForSingleObject(&a.Done, NULL), STATUS_SUCCESS);
    KTX_CHECK_EQ(KeWaitForSingleObject(&b.Done, NULL), STATUS_SUCCESS);
    KiWaitForReaperIdle();

    KTX_CHECK(sawBoth);
    KTX_CHECK(a2 > a1 && b2 > b1);
    KTX_CHECK(a.EntryOk && b.EntryOk);
    KTX_CHECK(a.SentinelOk && b.SentinelOk);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KtNoteU64("a", a2);
    KtNoteU64("b", b2);
}

/* ---- 3. KEVENT notification/sync & C2 invalid-input checks ----------------------------------- */

typedef struct _WAIT_CTX {
    KEVENT        *Event;
    volatile ULONG Woken;
    NTSTATUS       Status;
    KEVENT         Done;
} WAIT_CTX;

static void EventWaiter(void *Context)
{
    WAIT_CTX *ctx = (WAIT_CTX *)Context;

    ctx->Status = KeWaitForSingleObject(ctx->Event, NULL);
    __atomic_fetch_add(&ctx->Woken, 1u, __ATOMIC_RELEASE);
    (void)KeSetEvent(&ctx->Done);
}

static void KeEventNotifySync(void)
{
    KEVENT            notifyEv, syncEv;
    KMUTEX            pollMutex;
    DISPATCHER_HEADER badHdr;
    LONG64            zero = 0;
    LONG64            neg  = -1;
    WAIT_CTX          nw[3];
    WAIT_CTX          sw[3];
    KIRQL             oldIrql;
    ULONG             wokenCount;

    KeInstallDispatchHandler();
    KeInitializeEvent(&notifyEv, NotificationEvent, false);
    KeInitializeEvent(&syncEv, SynchronizationEvent, false);
    KeInitializeMutex(&pollMutex, LOCK_RANK_ADDRESS_SPACE);
    memset(&badHdr, 0, sizeof badHdr);

    /* C2: invalid inputs must return STATUS_INVALID_PARAMETER. */
    KTX_CHECK_EQ(KeWaitForSingleObject(NULL, NULL), STATUS_INVALID_PARAMETER);
    KTX_CHECK_EQ(KeWaitForSingleObject(&badHdr, NULL), STATUS_INVALID_PARAMETER);
    badHdr.Type = 99u;
    KTX_CHECK_EQ(KeWaitForSingleObject(&badHdr, NULL), STATUS_INVALID_PARAMETER);
    KTX_CHECK_EQ(KeWaitForSingleObject(&notifyEv, &neg), STATUS_INVALID_PARAMETER);
    KTX_CHECK_EQ(KeDelayExecutionThread(-1), STATUS_INVALID_PARAMETER);
    KeRaiseIrql(DISPATCH_LEVEL, &oldIrql);
    KTX_CHECK_EQ(KeWaitForSingleObject(&notifyEv, &zero), STATUS_TIMEOUT);
    KTX_CHECK_EQ(KeWaitForSingleObject(&pollMutex, &zero), STATUS_INVALID_PARAMETER);
    KeLowerIrql(oldIrql);

    /* NotificationEvent wakes all 3 waiters and stays signaled. */
    for (unsigned i = 0; i < 3; i++) {
        nw[i].Event  = &notifyEv;
        nw[i].Woken  = 0u;
        nw[i].Status = STATUS_UNSUCCESSFUL;
        KeInitializeEvent(&nw[i].Done, NotificationEvent, false);
        KTX_REQUIRE_EQ(KeCreateThread(EventWaiter, &nw[i], KE_PRIORITY_DEFAULT, NULL),
                       STATUS_SUCCESS);
    }
    KTX_CHECK_EQ(KeDelayExecutionThread(300000), STATUS_SUCCESS); /* 30 ms */
    KTX_CHECK_EQ(nw[0].Woken + nw[1].Woken + nw[2].Woken, 0u);
    KTX_CHECK_EQ(KeSetEvent(&notifyEv), 0);
    for (unsigned i = 0; i < 3; i++) {
        KTX_CHECK_EQ(KeWaitForSingleObject(&nw[i].Done, NULL), STATUS_SUCCESS);
        KTX_CHECK_EQ(nw[i].Status, STATUS_SUCCESS);
    }
    KeRaiseIrql(DISPATCH_LEVEL, &oldIrql);
    KTX_CHECK_EQ(KeWaitForSingleObject(&notifyEv, &zero), STATUS_SUCCESS);
    KeLowerIrql(oldIrql);

    /* SynchronizationEvent wakes exactly 1 waiter per set and clears. */
    for (unsigned i = 0; i < 3; i++) {
        sw[i].Event  = &syncEv;
        sw[i].Woken  = 0u;
        sw[i].Status = STATUS_UNSUCCESSFUL;
        KeInitializeEvent(&sw[i].Done, NotificationEvent, false);
        KTX_REQUIRE_EQ(KeCreateThread(EventWaiter, &sw[i], KE_PRIORITY_DEFAULT, NULL),
                       STATUS_SUCCESS);
    }
    KTX_CHECK_EQ(KeDelayExecutionThread(300000), STATUS_SUCCESS);
    KTX_CHECK_EQ(sw[0].Woken + sw[1].Woken + sw[2].Woken, 0u);
    KTX_CHECK_EQ(KeSetEvent(&syncEv), 0);
    KTX_CHECK_EQ(KeDelayExecutionThread(300000), STATUS_SUCCESS);
    wokenCount = sw[0].Woken + sw[1].Woken + sw[2].Woken;
    KTX_CHECK_EQ(wokenCount, 1u);
    KeRaiseIrql(DISPATCH_LEVEL, &oldIrql);
    KTX_CHECK_EQ(KeWaitForSingleObject(&syncEv, &zero), STATUS_TIMEOUT);
    KeLowerIrql(oldIrql);

    KTX_CHECK_EQ(KeSetEvent(&syncEv), 0);
    KTX_CHECK_EQ(KeSetEvent(&syncEv), 0);
    for (unsigned i = 0; i < 3; i++) {
        KTX_CHECK_EQ(KeWaitForSingleObject(&sw[i].Done, NULL), STATUS_SUCCESS);
        KTX_CHECK_EQ(sw[i].Status, STATUS_SUCCESS);
    }
    KiWaitForReaperIdle();
}

/* ---- 4. Blocking KMUTEX, per-thread ranks (C4), interrupt spinlock --------------------------- */

typedef struct _MUTEX_CTX {
    KMUTEX         Mutex;
    KMUTEX         RankA;
    KMUTEX         RankB;
    volatile ULONG Seq[4];
    volatile ULONG SeqIdx;
    volatile ULONG AHeld;
    volatile ULONG BAboutToBlock;
    volatile ULONG HoldA;
    volatile ULONG HoldB;
    volatile ULONG RelA;
    KEVENT         DoneA;
    KEVENT         DoneB;
} MUTEX_CTX;

static void RecordSeq(MUTEX_CTX *Ctx, ULONG Val)
{
    ULONG idx = __atomic_fetch_add(&Ctx->SeqIdx, 1u, __ATOMIC_ACQ_REL);

    if (idx < 4u) {
        Ctx->Seq[idx] = Val;
    }
}

static void MutexThreadA(void *Context)
{
    MUTEX_CTX *ctx = (MUTEX_CTX *)Context;
    ULONG64    waitEnd;

    KeAcquireMutex(&ctx->Mutex);
    RecordSeq(ctx, 1u); /* A-acq */
    __atomic_store_n(&ctx->AHeld, 1u, __ATOMIC_RELEASE);
    while (__atomic_load_n(&ctx->BAboutToBlock, __ATOMIC_ACQUIRE) == 0u) {
        KeYieldThread();
    }
    waitEnd = HalQueryMonotonicTime() + 200000ull; /* 20 ms so B parks on WaitList */
    while (HalQueryMonotonicTime() < waitEnd) {
        KeYieldThread();
    }
    RecordSeq(ctx, 2u); /* A-rel */
    KeReleaseMutex(&ctx->Mutex);
    (void)KeSetEvent(&ctx->DoneA);
}

static void MutexThreadB(void *Context)
{
    MUTEX_CTX *ctx = (MUTEX_CTX *)Context;

    while (__atomic_load_n(&ctx->AHeld, __ATOMIC_ACQUIRE) == 0u) {
        KeYieldThread();
    }
    __atomic_store_n(&ctx->BAboutToBlock, 1u, __ATOMIC_RELEASE);
    KeAcquireMutex(&ctx->Mutex);
    RecordSeq(ctx, 3u); /* B-acq */
    RecordSeq(ctx, 4u); /* B-rel */
    KeReleaseMutex(&ctx->Mutex);
    (void)KeSetEvent(&ctx->DoneB);
}

static void RankThreadA(void *Context)
{
    MUTEX_CTX *ctx = (MUTEX_CTX *)Context;

    KeAcquireMutex(&ctx->RankA);
    __atomic_store_n(&ctx->HoldA, 1u, __ATOMIC_RELEASE);
    while (__atomic_load_n(&ctx->HoldB, __ATOMIC_ACQUIRE) == 0u) {
        KeYieldThread();
    }
    KeReleaseMutex(&ctx->RankA);
    __atomic_store_n(&ctx->RelA, 1u, __ATOMIC_RELEASE);
    (void)KeSetEvent(&ctx->DoneA);
}

static void RankThreadB(void *Context)
{
    MUTEX_CTX *ctx = (MUTEX_CTX *)Context;

    while (__atomic_load_n(&ctx->HoldA, __ATOMIC_ACQUIRE) == 0u) {
        KeYieldThread();
    }
    KeAcquireMutex(&ctx->RankB);
    __atomic_store_n(&ctx->HoldB, 1u, __ATOMIC_RELEASE);
    while (__atomic_load_n(&ctx->RelA, __ATOMIC_ACQUIRE) == 0u) {
        KeYieldThread();
    }
    KeReleaseMutex(&ctx->RankB);
    (void)KeSetEvent(&ctx->DoneB);
}

static void KeMutexContention(void)
{
    MUTEX_CTX  ctx;
    KSPIN_LOCK intLock;
    KIRQL      oldIrql;
    KIRQL      lockIrql;
    ULONG64    lockIf;

    KeInstallDispatchHandler();
    memset(&ctx, 0, sizeof ctx);
    KeInitializeMutex(&ctx.Mutex, LOCK_RANK_ADDRESS_SPACE);
    KeInitializeMutex(&ctx.RankA, LOCK_RANK_ADDRESS_SPACE);
    KeInitializeMutex(&ctx.RankB, LOCK_RANK_ADDRESS_SPACE);
    KeInitializeEvent(&ctx.DoneA, NotificationEvent, false);
    KeInitializeEvent(&ctx.DoneB, NotificationEvent, false);

    /* Blocking FIFO handoff. */
    KTX_REQUIRE_EQ(KeCreateThread(MutexThreadA, &ctx, KE_PRIORITY_DEFAULT, NULL), STATUS_SUCCESS);
    KTX_REQUIRE_EQ(KeCreateThread(MutexThreadB, &ctx, KE_PRIORITY_DEFAULT, NULL), STATUS_SUCCESS);
    KTX_CHECK_EQ(KeWaitForSingleObject(&ctx.DoneA, NULL), STATUS_SUCCESS);
    KTX_CHECK_EQ(KeWaitForSingleObject(&ctx.DoneB, NULL), STATUS_SUCCESS);
    KTX_CHECK_EQ(ctx.Seq[0], 1u);
    KTX_CHECK_EQ(ctx.Seq[1], 2u);
    KTX_CHECK_EQ(ctx.Seq[2], 3u);
    KTX_CHECK_EQ(ctx.Seq[3], 4u);

    /* Per-thread rank tracking: two threads holding separate rank-30 mutexes concurrently. */
    KeInitializeEvent(&ctx.DoneA, NotificationEvent, false);
    KeInitializeEvent(&ctx.DoneB, NotificationEvent, false);
    KTX_REQUIRE_EQ(KeCreateThread(RankThreadA, &ctx, KE_PRIORITY_DEFAULT, NULL), STATUS_SUCCESS);
    KTX_REQUIRE_EQ(KeCreateThread(RankThreadB, &ctx, KE_PRIORITY_DEFAULT, NULL), STATUS_SUCCESS);
    KTX_CHECK_EQ(KeWaitForSingleObject(&ctx.DoneA, NULL), STATUS_SUCCESS);
    KTX_CHECK_EQ(KeWaitForSingleObject(&ctx.DoneB, NULL), STATUS_SUCCESS);

    /* Interrupt spinlock raises to DEVICE_LEVEL with IF=0 and tracks per-thread depth. */
    KeInitializeSpinLock(&intLock, LOCK_RANK_DEBUG_CONSOLE);
    KTX_CHECK_EQ(KeTestGetCurrentLockDepth(), 0u);
    KeAcquireInterruptSpinLock(&intLock, &oldIrql);
    lockIrql = KeGetCurrentIrql();
    lockIf   = FlagIf();
    KeReleaseInterruptSpinLock(&intLock, oldIrql);
    KTX_CHECK_EQ(oldIrql, PASSIVE_LEVEL);
    KTX_CHECK_EQ(lockIrql, DEVICE_LEVEL);
    KTX_CHECK_EQ(lockIf, 0u);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KTX_CHECK_EQ(FlagIf(), ARCH_RFLAGS_IF);
    KTX_CHECK_EQ(KeTestGetCurrentLockDepth(), 0u);

    KiWaitForReaperIdle();
}

/* ---- 5. Wait timeout & KeDelayExecutionThread ------------------------------------------------ */

static void KeWaitTimeout(void)
{
    const LONG64 span = 2000000; /* 200 ms in 100 ns units */
    KEVENT       ev;
    ULONG64      t0, t1, t2;
    NTSTATUS     st1, st2;

    KeInstallDispatchHandler();
    KeInitializeEvent(&ev, NotificationEvent, false);
    t0  = HalQueryMonotonicTime();
    st1 = KeWaitForSingleObject(&ev, &span);
    t1  = HalQueryMonotonicTime();
    st2 = KeDelayExecutionThread(span);
    t2  = HalQueryMonotonicTime();

    KTX_CHECK_EQ(st1, STATUS_TIMEOUT);
    KTX_CHECK_EQ(st2, STATUS_SUCCESS);
    KTX_CHECK(t1 - t0 >= (ULONG64)span);
    KTX_CHECK(t2 - t1 >= (ULONG64)span);
    KtNoteU64("wait_100ns", t1 - t0);
    KtNoteU64("delay_100ns", t2 - t1);
}

/* ---- 6. KWORK_ITEM at PASSIVE_LEVEL on worker thread ----------------------------------------- */

typedef struct _WORK_CTX {
    KEVENT   Done;
    KIRQL    SeenIrql;
    ULONG64  SeenIf;
    KTHREAD *SeenThread;
} WORK_CTX;

static void WorkRoutine(KWORK_ITEM *Item, void *Context)
{
    WORK_CTX *ctx = (WORK_CTX *)Context;

    (void)Item;
    ctx->SeenIrql   = KeGetCurrentIrql();
    ctx->SeenIf     = FlagIf();
    ctx->SeenThread = KeGetCurrentThread();
    (void)KeSetEvent(&ctx->Done);
}

static void KeWorkItemTest(void)
{
    WORK_CTX   ctx;
    KWORK_ITEM item;
    KIRQL      oldIrql;
    KTHREAD   *caller = KeGetCurrentThread();

    memset(&ctx, 0, sizeof ctx);
    ctx.SeenIrql = HIGH_LEVEL;

    KeInstallDispatchHandler();
    KeInitializeEvent(&ctx.Done, NotificationEvent, false);
    KeInitializeWorkItem(&item, WorkRoutine, &ctx);

    KeRaiseIrql(DISPATCH_LEVEL, &oldIrql);
    KTX_CHECK(KeQueueWorkItem(&item));
    KTX_CHECK(!KeQueueWorkItem(&item)); /* duplicate rejected while queued */
    KeLowerIrql(oldIrql);

    KTX_CHECK_EQ(KeWaitForSingleObject(&ctx.Done, NULL), STATUS_SUCCESS);
    KTX_CHECK_EQ(ctx.SeenIrql, PASSIVE_LEVEL);
    KTX_CHECK_EQ(ctx.SeenIf, ARCH_RFLAGS_IF);
    KTX_CHECK(ctx.SeenThread == KeTestGetWorkerThread());
    KTX_CHECK(ctx.SeenThread != caller);
    KiWaitForReaperIdle();
}

/* ---- Dedicated scenario: 10 000 create/exit/reap cycles (C5) --------------------------------- */

#define LIFECYCLE_TOTAL 10000u
#define LIFECYCLE_BATCH 8u
#define LIFECYCLE_WARM  16u

typedef struct _BATCH_CTX {
    volatile ULONG Remaining;
    KEVENT         Done;
} BATCH_CTX;

static void BatchWorker(void *Context)
{
    BATCH_CTX *ctx = (BATCH_CTX *)Context;

    if (__atomic_sub_fetch(&ctx->Remaining, 1u, __ATOMIC_ACQ_REL) == 0u) {
        (void)KeSetEvent(&ctx->Done);
    }
}

static BOOLEAN RunLifecycleBatch(ULONG Count)
{
    BATCH_CTX ctx;

    ctx.Remaining = Count;
    KeInitializeEvent(&ctx.Done, NotificationEvent, false);
    for (ULONG i = 0; i < Count; i++) {
        if (!NT_SUCCESS(KeCreateThread(BatchWorker, &ctx, KE_PRIORITY_DEFAULT, NULL))) {
            return false;
        }
    }
    return KeWaitForSingleObject(&ctx.Done, NULL) == STATUS_SUCCESS;
}

static void SchedLifecycle10k(void)
{
    ULONG64 free0 = 0, active0 = 0, pt0 = 0;
    ULONG64 free1 = 0, active1 = 0, pt1 = 0;
    ULONG64 live0 = 0, bytes0 = 0, slab0 = 0, large0 = 0;
    ULONG64 live1 = 0, bytes1 = 0, slab1 = 0, large1 = 0;
    ULONG64 reaped0, reaped1;

    KeInstallDispatchHandler();
    /* Warm up slabs and stack-slot page tables before sampling baseline. */
    KTX_REQUIRE(RunLifecycleBatch(LIFECYCLE_WARM));
    KiWaitForReaperIdle();

    reaped0 = KeTestGetReapedCount();
    MiQueryGlobalFrameCounts(&free0, &active0, &pt0);
    MiQueryGlobalPoolStats(&live0, &bytes0, &slab0, &large0);

    for (ULONG done = 0; done < LIFECYCLE_TOTAL; done += LIFECYCLE_BATCH) {
        KTX_REQUIRE(RunLifecycleBatch(LIFECYCLE_BATCH));
        KiWaitForReaperIdle();
    }

    reaped1 = KeTestGetReapedCount();
    MiQueryGlobalFrameCounts(&free1, &active1, &pt1);
    MiQueryGlobalPoolStats(&live1, &bytes1, &slab1, &large1);

    KtNoteU64("cycles", LIFECYCLE_TOTAL);
    KtNoteU64("reaped", reaped1 - reaped0);
    KtNoteU64("leaked_frames", free0 > free1 ? free0 - free1 : free1 - free0);
    KtNoteU64("leaked_blocks", live0 > live1 ? live0 - live1 : live1 - live0);

    KTX_CHECK_EQ(reaped1 - reaped0, LIFECYCLE_TOTAL);
    KTX_CHECK_EQ(free1, free0);
    KTX_CHECK_EQ(active1, active0);
    KTX_CHECK_EQ(pt1, pt0);
    KTX_CHECK_EQ(live1, live0);
    KTX_CHECK_EQ(bytes1, bytes0);
    KTX_CHECK_EQ(slab1, slab0);
    KTX_CHECK_EQ(large1, large0);
}

void KtScenarioLifecycle10k(void)
{
    static const KTX_CASE c[1] = {{"sched", "lifecycle_10k", SchedLifecycle10k}};
    KTX_TABLE             t    = {c, 1};

    HalHaltSystem(KtRunSingleTable(&t) == 0u ? HAL_EXIT_TESTS_PASSED : HAL_EXIT_TESTS_FAILED);
}

/* ---- Dedicated scenario: wrong-owner KMUTEX release ------------------------------------------ */

typedef struct _WRONG_OWNER_CTX {
    KMUTEX         Mutex;
    volatile ULONG Held;
} WRONG_OWNER_CTX;

static void WrongOwnerReleaser(void *Context)
{
    WRONG_OWNER_CTX *ctx = (WRONG_OWNER_CTX *)Context;

    while (__atomic_load_n(&ctx->Held, __ATOMIC_ACQUIRE) == 0u) {
        KeYieldThread();
    }
    kprintf("scenario mutex-wrong-owner: releasing mutex owned by another thread\n");
    KeReleaseMutex(&ctx->Mutex);
}

void KtScenarioMutexWrongOwner(void)
{
    WRONG_OWNER_CTX ctx;

    KeInstallDispatchHandler();
    ctx.Held = 0u;
    KeInitializeMutex(&ctx.Mutex, LOCK_RANK_ADDRESS_SPACE);
    if (NT_SUCCESS(KeCreateThread(WrongOwnerReleaser, &ctx, KE_PRIORITY_DEFAULT, NULL))) {
        KeAcquireMutex(&ctx.Mutex);
        __atomic_store_n(&ctx.Held, 1u, __ATOMIC_RELEASE);
        for (ULONG i = 0; i < 100000u; i++) {
            KeYieldThread();
        }
        KeReleaseMutex(&ctx.Mutex);
    }
    KtScenarioFellThrough("mutex-wrong-owner");
}

const KTX_CASE KtKeCases[] = {
    {"dpc", "self_requeue_bounded", DpcSelfRequeueBounded},
    {"sched", "preempt_two_threads", SchedPreemptTwoThreads},
    {"ke", "event_notify_sync", KeEventNotifySync},
    {"ke", "mutex_contention", KeMutexContention},
    {"ke", "wait_timeout", KeWaitTimeout},
    {"ke", "work_item", KeWorkItemTest},
};
const size_t KtKeCaseCount = KAMOS_ARRAY_SIZE(KtKeCases);

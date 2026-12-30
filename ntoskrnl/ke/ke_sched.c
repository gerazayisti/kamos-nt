/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Uniprocessor preemptive scheduler, thread lifecycle, idle thread, and system worker/reaper
 * (W2-19, ADR-0009, RFC-0001). Owner: A05.
 *
 * All thread allocation and stack creation/deletion happen at PASSIVE_LEVEL outside
 * LOCK_RANK_DISPATCHER (rank 50), preserving W2-17 C2 and W2-19 C6.
 */

#include "ke_internal.h"
#include <kamos/mm.h>

extern char KiBootStackTop[];

/* Thread 0 runs on boot_stack; never freed or passed to MmDeleteKernelStack. */
KTHREAD    KiThread0;
KTHREAD   *KiCurrentThread = &KiThread0;
KSPIN_LOCK KiDispatcherLock;

/* Static idle KTHREAD object (stack allocated once via MmCreateKernelStack). */
static KTHREAD  KiIdleThreadObj;
static KTHREAD *KiWorkerThread;

static LIST_ENTRY KiReadyList[KE_PRIORITY_COUNT];
LIST_ENTRY        KiSleepList;
static LIST_ENTRY KiReapList;
static LIST_ENTRY KiWorkList;

static KEVENT  KiWorkEvent;
static KEVENT  KiReaperIdleEvent;
static BOOLEAN KiWorkerBusy;
static BOOLEAN KiSchedulerInitialized;
static ULONG64 KiReapedCount;

/* KTHREAD must fit in the small pool slab (class 4, 1024 B) so thread churn avoids large maps. */
KAMOS_STATIC_ASSERT(sizeof(KTHREAD) <= 984u, "KTHREAD must fit in small NonPagedPool slab");

static LONG ClampPriority(LONG Priority)
{
    if (Priority < KE_PRIORITY_MIN) {
        return KE_PRIORITY_MIN;
    }
    if (Priority > KE_PRIORITY_MAX) {
        return KE_PRIORITY_MAX;
    }
    return Priority;
}

static void InitThreadFrame(KTHREAD *Thread, void *StackTop)
{
    ULONG64 *sp = (ULONG64 *)StackTop;

    /* StackTop is page-aligned (16-byte aligned). Ret pops KiThreadEntryStub leaving RSP=StackTop.
     */
    sp[-1]           = (ULONG64)(uintptr_t)KiThreadEntryStub;
    sp[-2]           = 0; /* rbp */
    sp[-3]           = 0; /* rbx */
    sp[-4]           = 0; /* r12 */
    sp[-5]           = 0; /* r13 */
    sp[-6]           = 0; /* r14 */
    sp[-7]           = 0; /* r15 */
    Thread->SavedRsp = (ULONG64)(uintptr_t)&sp[-7];
}

static KTHREAD *PickNextReadyLocked(void)
{
    for (int prio = KE_PRIORITY_MAX; prio >= KE_PRIORITY_MIN; prio--) {
        if (!KiListEmpty(&KiReadyList[prio])) {
            LIST_ENTRY *entry = KiListRemoveHead(&KiReadyList[prio]);
            return KE_CONTAINER_OF(entry, KTHREAD, QueueLink);
        }
    }
    return &KiIdleThreadObj;
}

static int HighestReadyPriorityLocked(void)
{
    for (int prio = KE_PRIORITY_MAX; prio >= KE_PRIORITY_MIN; prio--) {
        if (!KiListEmpty(&KiReadyList[prio])) {
            return prio;
        }
    }
    return -1;
}

void KiEnqueueReadyLocked(KTHREAD *Thread)
{
    Thread->State   = ThreadReady;
    Thread->Quantum = KE_DEFAULT_QUANTUM_TICKS;
    KiListInsertTail(&KiReadyList[Thread->Priority], &Thread->QueueLink);
}

/*
 * Switches from the current thread to the highest-priority ready thread (or idle).
 * Caller holds KiDispatcherLock (rank 50) at DISPATCH_LEVEL.
 * Saves/restores HALP_CPU.SoftActive and SoftDepth per thread so switching out of
 * HalpDeliverSoftwareInterrupts never permanently blocks dispatch delivery on the incoming thread.
 */
void KiSwitchLocked(void)
{
    KTHREAD       *prev = KiCurrentThread;
    KTHREAD       *next = PickNextReadyLocked();
    HALP_CPU      *cpu  = HalpCurrentCpu();
    ULONG64        flags;
    ULONG64        kstack;
    ADDRESS_SPACE *nextSpace;

    next->State   = ThreadRunning;
    next->Quantum = KE_DEFAULT_QUANTUM_TICKS;
    if (next == prev) {
        return;
    }
    flags                 = ArchIrqSave();
    prev->SavedSoftActive = cpu->SoftActive;
    prev->SavedSoftDepth  = cpu->SoftDepth;
    KiCurrentThread       = next;
    cpu->SoftActive       = next->SavedSoftActive;
    cpu->SoftDepth        = next->SavedSoftDepth;
    kstack                = next->StackTop != NULL ? (ULONG64)(uintptr_t)next->StackTop
                                                   : (ULONG64)(uintptr_t)KiBootStackTop;
    nextSpace             = next->AddressSpace != NULL ? (ADDRESS_SPACE *)next->AddressSpace
                                                       : MmGetKernelAddressSpace();
    ArchSetTssRsp0(kstack);
    KiCpuSyscallData.KernelSyscallRsp = kstack;
    KiCpuSyscallData.CurrentKThread   = next;
    if (nextSpace != NULL && nextSpace != MmGetCurrentAddressSpace()) {
        MmSwitchAddressSpace(nextSpace);
    }
    KiSwitchContext(&prev->SavedRsp, next->SavedRsp);
    ArchIrqRestore(flags);
}

BOOLEAN KiRescheduleLocked(BOOLEAN ForceRotate)
{
    KTHREAD *self = KiCurrentThread;
    int      bestPrio;

    if (self->State == ThreadRunning && self->Quantum > 0u) {
        self->Quantum--;
    }
    bestPrio = HighestReadyPriorityLocked();
    if (bestPrio < 0) {
        if (self->Quantum == 0u) {
            self->Quantum = KE_DEFAULT_QUANTUM_TICKS;
        }
        return false;
    }
    if (self == &KiIdleThreadObj || bestPrio > self->Priority || self->YieldRequested ||
        ((ForceRotate || self->Quantum == 0u) && bestPrio >= self->Priority)) {
        self->YieldRequested = false;
        self->Quantum        = KE_DEFAULT_QUANTUM_TICKS;
        if (self != &KiIdleThreadObj && self->State == ThreadRunning) {
            KiEnqueueReadyLocked(self);
        }
        KiSwitchLocked();
        return true;
    }
    if (self->Quantum == 0u) {
        self->Quantum = KE_DEFAULT_QUANTUM_TICKS;
    }
    return false;
}

void KiWakeExpiredSleepersLocked(void)
{
    ULONG64     now;
    LIST_ENTRY *entry;

    if (KiListEmpty(&KiSleepList)) {
        return;
    }
    now   = HalQueryMonotonicTime();
    entry = KiSleepList.Flink;
    while (entry != &KiSleepList) {
        LIST_ENTRY *next = entry->Flink;
        KTHREAD    *t    = KE_CONTAINER_OF(entry, KTHREAD, SleepLink);

        if (t->SleepDeadline <= now) {
            KiListRemove(&t->SleepLink);
            t->HasDeadline = false;
            if (t->WaitObject != NULL) {
                KiListRemove(&t->WaitLink);
                t->WaitObject = NULL;
                t->WaitStatus = STATUS_TIMEOUT;
            } else {
                t->WaitStatus = STATUS_SUCCESS;
            }
            KiEnqueueReadyLocked(t);
        }
        entry = next;
    }
}

/*
 * Installed dispatch handler (runs at DISPATCH_LEVEL with IF=1, SoftActive=1, SoftDepth=1).
 * 1. Drain up to KE_DPC_DRAIN_LIMIT DPCs without holding rank 50 (so DPCs may allocate/signal).
 * 2. Wake expired waiters/sleepers against HalQueryMonotonicTime().
 * 3. Preempt or rotate ready threads; force rotation if the DPC cap fired (C3 fairness).
 */
static void KepDispatchInterrupt(void)
{
    BOOLEAN hitCap;
    KIRQL   oldIrql;

    hitCap = KiDrainDpcs(NULL);
    KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
    KiWakeExpiredSleepersLocked();
    (void)KiRescheduleLocked(hitCap);
    KeReleaseSpinLock(&KiDispatcherLock, oldIrql);
}

_Noreturn void KiThreadTrampoline(void)
{
    KTHREAD       *self;
    KSTART_ROUTINE start;
    void          *context;

    /* KiSwitchContext entered with IF=0 and KiDispatcherLock on top of self->Held[]. */
    __asm__ volatile("sti" : : : "memory");
    KeReleaseSpinLock(&KiDispatcherLock, PASSIVE_LEVEL);

    self    = KiCurrentThread;
    start   = self->Start;
    context = self->Context;
    if (start != NULL) {
        start(context);
    }
    KeExitThread();
}

static void KiIdleRoutine(void *Context)
{
    (void)Context;
    for (;;) {
        __asm__ volatile("sti; hlt" : : : "memory");
    }
}

static void KiWorkerRoutine(void *Context)
{
    KIRQL oldIrql;

    (void)Context;
    KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
    for (;;) {
        if (!KiListEmpty(&KiWorkList)) {
            LIST_ENTRY   *entry   = KiListRemoveHead(&KiWorkList);
            KWORK_ITEM   *item    = KE_CONTAINER_OF(entry, KWORK_ITEM, Link);
            KWORK_ROUTINE routine = item->Routine;
            void         *ctx     = item->Context;

            item->Queued = 0u;
            KiWorkerBusy = true;
            KeReleaseSpinLock(&KiDispatcherLock, oldIrql);
            routine(item, ctx);
            KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
            KiWorkerBusy = false;
            continue;
        }
        if (!KiListEmpty(&KiReapList)) {
            LIST_ENTRY *entry  = KiListRemoveHead(&KiReapList);
            KTHREAD    *victim = KE_CONTAINER_OF(entry, KTHREAD, QueueLink);
            void       *top    = victim->StackTop;
            SIZE_T      size   = victim->StackSize;

            KiWorkerBusy = true;
            KeReleaseSpinLock(&KiDispatcherLock, oldIrql);
            MmDeleteKernelStack(top, size);
            MmFreePool(victim, KE_TAG_THREAD);
            __atomic_fetch_add(&KiReapedCount, 1u, __ATOMIC_RELEASE);
            KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
            KiWorkerBusy = false;
            continue;
        }
        (void)KiSetEventLocked(&KiReaperIdleEvent);
        KiWorkEvent.Header.Signaled = 0u;
        KiWaitOnObjectLocked(&KiWorkEvent.Header, NULL, false);
    }
}

void KeInstallDispatchHandler(void)
{
    HalSetDispatchInterruptHandler(KepDispatchInterrupt);
}

void KeInitializeScheduler(void)
{
    void    *idleStack;
    NTSTATUS st;

    if (KiSchedulerInitialized) {
        return;
    }
    KeInitializeSpinLock(&KiDispatcherLock, LOCK_RANK_DISPATCHER);
    for (unsigned i = 0; i < KE_PRIORITY_COUNT; i++) {
        KiListInit(&KiReadyList[i]);
    }
    KiListInit(&KiSleepList);
    KiListInit(&KiReapList);
    KiListInit(&KiWorkList);
    KiInitializeDpcQueue();
    KeInitializeEvent(&KiWorkEvent, NotificationEvent, false);
    KeInitializeEvent(&KiReaperIdleEvent, NotificationEvent, true);

    /* Bootstrap thread 0 keeps boot_stack and starts with lock Depth 0 (C4). */
    KiListInit(&KiThread0.QueueLink);
    KiListInit(&KiThread0.WaitLink);
    KiListInit(&KiThread0.SleepLink);
    KiThread0.Priority        = KE_PRIORITY_DEFAULT;
    KiThread0.Quantum         = KE_DEFAULT_QUANTUM_TICKS;
    KiThread0.State           = ThreadRunning;
    KiThread0.SavedSoftActive = 0u;
    KiThread0.SavedSoftDepth  = 0u;
    KiInitThreadLockState(&KiThread0);
    KiCurrentThread                   = &KiThread0;
    KiCpuSyscallData.KernelSyscallRsp = (ULONG64)(uintptr_t)KiBootStackTop;
    KiCpuSyscallData.CurrentKThread   = &KiThread0;

    /* Dedicated idle thread (never queued in KiReadyList). */
    idleStack = MmCreateKernelStack(KE_THREAD_STACK_SIZE);
    if (idleStack == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0x19u, 0, 0, 0);
        return;
    }
    memset(&KiIdleThreadObj, 0, sizeof KiIdleThreadObj);
    KiListInit(&KiIdleThreadObj.QueueLink);
    KiListInit(&KiIdleThreadObj.WaitLink);
    KiListInit(&KiIdleThreadObj.SleepLink);
    KiIdleThreadObj.StackTop  = idleStack;
    KiIdleThreadObj.StackSize = KE_THREAD_STACK_SIZE;
    KiIdleThreadObj.Start     = KiIdleRoutine;
    KiIdleThreadObj.Context   = NULL;
    KiIdleThreadObj.Priority  = KE_PRIORITY_MIN;
    KiIdleThreadObj.Quantum   = KE_DEFAULT_QUANTUM_TICKS;
    KiIdleThreadObj.State     = ThreadReady;
    KiInitThreadLockState(&KiIdleThreadObj);
#if KAMOS_DEBUG
    KiIdleThreadObj.Held[0].Rank    = LOCK_RANK_DISPATCHER;
    KiIdleThreadObj.Held[0].Address = (ULONG_PTR)&KiDispatcherLock;
    KiIdleThreadObj.Held[0].Spin    = true;
    KiIdleThreadObj.Depth           = 1u;
#endif
    InitThreadFrame(&KiIdleThreadObj, idleStack);

    KiSchedulerInitialized = true;
    st = KeCreateThread(KiWorkerRoutine, NULL, KE_PRIORITY_WORKER, &KiWorkerThread);
    if (!NT_SUCCESS(st)) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0x19u, (ULONG_PTR)st, 1, 0);
        return;
    }
    KeInstallDispatchHandler();
    HalRequestDispatchInterrupt(); /* Let worker initialize to idle wait state. */
}

KTHREAD *KeGetCurrentThread(void)
{
    return KiCurrentThread;
}

NTSTATUS KeCreateThreadWithContext(KSTART_ROUTINE Start, void *Context, LONG Priority,
                                   void *ThreadContext, void *AddressSpace, KTHREAD **Thread)
{
    KTHREAD *t;
    void    *stackTop;
    LONG     prio;
    KIRQL    oldIrql;
    BOOLEAN  preempt;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Start == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!KiSchedulerInitialized) {
        KeInitializeScheduler();
    }
    prio = ClampPriority(Priority);
    /* Allocate KTHREAD and stack outside rank 50 (C6). */
    t = MmAllocatePool(NonPagedPool, sizeof(*t), KE_TAG_THREAD);
    if (t == NULL) {
        return STATUS_NO_MEMORY;
    }
    stackTop = MmCreateKernelStack(KE_THREAD_STACK_SIZE);
    if (stackTop == NULL) {
        MmFreePool(t, KE_TAG_THREAD);
        return STATUS_NO_MEMORY;
    }
    memset(t, 0, sizeof(*t));
    KiListInit(&t->QueueLink);
    KiListInit(&t->WaitLink);
    KiListInit(&t->SleepLink);
    t->StackTop        = stackTop;
    t->StackSize       = KE_THREAD_STACK_SIZE;
    t->Start           = Start;
    t->Context         = Context;
    t->Priority        = prio;
    t->Quantum         = KE_DEFAULT_QUANTUM_TICKS;
    t->State           = ThreadReady;
    t->SavedSoftActive = 0u;
    t->SavedSoftDepth  = 0u;
    /* Populate higher-layer context and address space before the thread becomes runnable. */
    t->ThreadContext = ThreadContext;
    t->AddressSpace  = AddressSpace;
    KiInitThreadLockState(t);
#if KAMOS_DEBUG
    /* Matches KiThreadTrampoline calling KeReleaseSpinLock(&KiDispatcherLock, PASSIVE_LEVEL). */
    t->Held[0].Rank    = LOCK_RANK_DISPATCHER;
    t->Held[0].Address = (ULONG_PTR)&KiDispatcherLock;
    t->Held[0].Spin    = true;
    t->Depth           = 1u;
#endif
    InitThreadFrame(t, stackTop);
    if (Thread != NULL) {
        *Thread = t;
    }

    KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
    KiEnqueueReadyLocked(t);
    preempt = prio > KiCurrentThread->Priority;
    KeReleaseSpinLock(&KiDispatcherLock, oldIrql);
    if (preempt && KeGetCurrentIrql() == PASSIVE_LEVEL) {
        HalRequestDispatchInterrupt();
    }
    return STATUS_SUCCESS;
}

NTSTATUS KeCreateThread(KSTART_ROUTINE Start, void *Context, LONG Priority, KTHREAD **Thread)
{
    return KeCreateThreadWithContext(Start, Context, Priority, NULL, NULL, Thread);
}

void KeSetThreadAddressSpace(KTHREAD *Thread, void *AddressSpace)
{
    KIRQL oldIrql;

    if (Thread == NULL) {
        return;
    }
    KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
    Thread->AddressSpace = AddressSpace;
    if (Thread == KiCurrentThread) {
        ADDRESS_SPACE *nextSpace =
            AddressSpace != NULL ? (ADDRESS_SPACE *)AddressSpace : MmGetKernelAddressSpace();
        if (nextSpace != NULL && nextSpace != MmGetCurrentAddressSpace()) {
            MmSwitchAddressSpace(nextSpace);
        }
    }
    KeReleaseSpinLock(&KiDispatcherLock, oldIrql);
}

void *KeGetThreadContext(KTHREAD *Thread)
{
    return Thread != NULL ? Thread->ThreadContext : NULL;
}

_Noreturn void KeExitThread(void)
{
    KTHREAD *self = KiCurrentThread;
    KIRQL    oldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KiCurrentLockDepth() == 0u);
    if (self == &KiThread0) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0x19u, (ULONG_PTR)self, 2, 0);
        for (;;) {
            __asm__ volatile("cli; hlt");
        }
    }
    KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
    (void)oldIrql;
    self->State = ThreadTerminated;
    KiListInsertTail(&KiReapList, &self->QueueLink);
    KiReaperIdleEvent.Header.Signaled = 0u;
    (void)KiSetEventLocked(&KiWorkEvent);
    KiSwitchLocked();
    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}

void KeYieldThread(void)
{
    KIRQL oldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
    KiCurrentThread->YieldRequested = true;
    (void)KiRescheduleLocked(true);
    KeReleaseSpinLock(&KiDispatcherLock, oldIrql);
}

void KiWaitForReaperIdle(void)
{
    (void)KeWaitForSingleObject(&KiReaperIdleEvent, NULL);
}

ULONG64 KeTestGetReapedCount(void)
{
    return __atomic_load_n(&KiReapedCount, __ATOMIC_ACQUIRE);
}

KTHREAD *KeTestGetWorkerThread(void)
{
    return KiWorkerThread;
}

/* Queue a work item onto the shared system worker list (called from ke_wait.c). */
BOOLEAN KeQueueWorkItem(KWORK_ITEM *Item)
{
    KIRQL   oldIrql;
    BOOLEAN woke;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (Item == NULL || Item->Routine == NULL) {
        return false;
    }
    if (!KiSchedulerInitialized) {
        KeInitializeScheduler();
    }
    KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
    if (Item->Queued != 0u) {
        KeReleaseSpinLock(&KiDispatcherLock, oldIrql);
        return false;
    }
    Item->Queued = 1u;
    KiListInsertTail(&KiWorkList, &Item->Link);
    KiReaperIdleEvent.Header.Signaled = 0u;
    woke                              = KiSetEventLocked(&KiWorkEvent);
    KeReleaseSpinLock(&KiDispatcherLock, oldIrql);
    if (woke && KeGetCurrentIrql() == PASSIVE_LEVEL) {
        HalRequestDispatchInterrupt();
    }
    return true;
}

void KeInitializeWorkItem(KWORK_ITEM *Item, KWORK_ROUTINE Routine, void *Context)
{
    if (Item == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0, 0, 0, 0);
        return;
    }
    KiListInit(&Item->Link);
    Item->Routine = Routine;
    Item->Context = Context;
    Item->Queued  = 0u;
}

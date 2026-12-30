/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Internal kernel-core structures and scheduler hooks (W2-19). Owner: A05.
 * Not part of the public contract (sdk/include/kamos/ke.h).
 */
#ifndef KAMOS_NTOSKRNL_KE_INTERNAL_H
#define KAMOS_NTOSKRNL_KE_INTERNAL_H

#include "../../hal/halp.h"
#include <kamos/ke.h>

#define KE_DPC_DRAIN_LIMIT       64u
#define KE_THREAD_STACK_SIZE     16384u /* 4 pages usable + 1 guard page (W2-15) */
#define KE_PRIORITY_MIN          0
#define KE_PRIORITY_MAX          31
#define KE_PRIORITY_COUNT        (KE_PRIORITY_MAX + 1)
#define KE_PRIORITY_DEFAULT      8
#define KE_PRIORITY_WORKER       24
#define KE_DEFAULT_QUANTUM_TICKS 2u
#define KE_MAX_HELD_LOCKS        16u
#define KE_TAG_THREAD            0x44524854u /* 'THRD' */

typedef enum _KTHREAD_STATE {
    ThreadReady      = 0,
    ThreadRunning    = 1,
    ThreadWaiting    = 2,
    ThreadTerminated = 3,
} KTHREAD_STATE;

#if KAMOS_DEBUG
typedef struct _KE_HELD_LOCK {
    ULONG     Rank;
    ULONG_PTR Address;
    BOOLEAN   Spin;
} KE_HELD_LOCK;
#endif

struct _KTHREAD {
    LIST_ENTRY         QueueLink; /* Ready queue or reap queue. */
    LIST_ENTRY         WaitLink;  /* Dispatcher object WaitList. */
    LIST_ENTRY         SleepLink; /* Global SleepList. */
    ULONG64            SavedRsp;
    void              *StackTop;
    SIZE_T             StackSize;
    KSTART_ROUTINE     Start;
    void              *Context;
    LONG               Priority;
    ULONG              Quantum;
    ULONG              State;
    BOOLEAN            YieldRequested;
    BOOLEAN            HasDeadline;
    UCHAR              SavedSoftActive;
    UCHAR              Pad;
    ULONG              SavedSoftDepth;
    NTSTATUS           WaitStatus;
    ULONG64            SleepDeadline;
    DISPATCHER_HEADER *WaitObject;
    void              *ThreadContext; /* Process/user thread object owned by higher layers (ps). */
    void              *AddressSpace;  /* ADDRESS_SPACE * for user threads; NULL = kernel space. */
#if KAMOS_DEBUG
    KE_HELD_LOCK Held[KE_MAX_HELD_LOCKS];
    ULONG        Depth;
#endif
};

/* Intrusive list helpers (single-CPU, caller holds the protecting lock or saves IF). */
static inline void KiListInit(LIST_ENTRY *Head)
{
    Head->Flink = Head;
    Head->Blink = Head;
}

static inline BOOLEAN KiListEmpty(const LIST_ENTRY *Head)
{
    return Head->Flink == Head;
}

static inline void KiListInsertTail(LIST_ENTRY *Head, LIST_ENTRY *Entry)
{
    LIST_ENTRY *prev = Head->Blink;
    Entry->Flink     = Head;
    Entry->Blink     = prev;
    prev->Flink      = Entry;
    Head->Blink      = Entry;
}

static inline LIST_ENTRY *KiListRemoveHead(LIST_ENTRY *Head)
{
    LIST_ENTRY *entry = Head->Flink;
    LIST_ENTRY *next  = entry->Flink;
    Head->Flink       = next;
    next->Blink       = Head;
    entry->Flink      = entry;
    entry->Blink      = entry;
    return entry;
}

static inline void KiListRemove(LIST_ENTRY *Entry)
{
    LIST_ENTRY *prev = Entry->Blink;
    LIST_ENTRY *next = Entry->Flink;
    prev->Flink      = next;
    next->Blink      = prev;
    Entry->Flink     = Entry;
    Entry->Blink     = Entry;
}

#define KE_CONTAINER_OF(ptr, type, field) ((type *)((UCHAR *)(ptr) - offsetof(type, field)))

/* Thread 0 and global dispatcher lock (defined in ke_lock.c / ke_sched.c). */
extern KTHREAD    KiThread0;
extern KTHREAD   *KiCurrentThread;
extern KSPIN_LOCK KiDispatcherLock;
extern LIST_ENTRY KiSleepList;

/* Per-thread lock-order checking (ke_lock.c, W2-19 C4). */
#if KAMOS_DEBUG
void  KiCheckLockAcquire(const void *Lock, ULONG Rank, BOOLEAN Spin);
void  KiCheckLockRelease(const void *Lock);
ULONG KiCurrentLockDepth(void);
void  KiInitThreadLockState(KTHREAD *Thread);
#else
static inline void KiCheckLockAcquire(const void *Lock, ULONG Rank, BOOLEAN Spin)
{
    (void)Lock;
    (void)Rank;
    (void)Spin;
}
static inline void KiCheckLockRelease(const void *Lock)
{
    (void)Lock;
}
static inline ULONG KiCurrentLockDepth(void)
{
    return 0u;
}
static inline void KiInitThreadLockState(KTHREAD *Thread)
{
    (void)Thread;
}
#endif

/* DPC queue and bounded drain (ke_dpc.c, W2-19 C3). */
void    KiInitializeDpcQueue(void);
BOOLEAN KiDrainDpcs(ULONG *DrainedOut);
void    KeTestGetDpcStats(ULONG64 *TotalRuns, ULONG64 *CapHits, ULONG64 *Passes);

/* Context switch assembly stubs (arch/x86_64/context/switch.asm). */
void KiSwitchContext(ULONG64 *OldRsp, ULONG64 NewRsp);
void KiThreadEntryStub(void);

/* Scheduler, threads, waits, and worker/reaper (ke_sched.c, ke_wait.c). */
void    KeInitializeScheduler(void);
void    KeInstallDispatchHandler(void);
void    KeYieldThread(void);
void    KiWakeExpiredSleepersLocked(void);
BOOLEAN KiRescheduleLocked(BOOLEAN ForceRotate);
void    KiSwitchLocked(void);
void    KiEnqueueReadyLocked(KTHREAD *Thread);
BOOLEAN KiSetEventLocked(KEVENT *Event);
void KiWaitOnObjectLocked(DISPATCHER_HEADER *Header, const ULONG64 *Deadline, BOOLEAN HasDeadline);
void KiWaitForReaperIdle(void);
NTSTATUS       KeCreateThreadWithContext(KSTART_ROUTINE Start, void *Context, LONG Priority,
                                         void *ThreadContext, void *AddressSpace, KTHREAD **Thread);
void           KeSetThreadAddressSpace(KTHREAD *Thread, void *AddressSpace);
void          *KeGetThreadContext(KTHREAD *Thread);
ULONG64        KeTestGetReapedCount(void);
KTHREAD       *KeTestGetWorkerThread(void);
ULONG          KeTestGetCurrentLockDepth(void);
_Noreturn void KiThreadTrampoline(void);

#endif /* KAMOS_NTOSKRNL_KE_INTERNAL_H */

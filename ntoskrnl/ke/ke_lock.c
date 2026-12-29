/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Uniprocessor locks for Wave 2. Owner: A05.
 *
 * There is no scheduler yet, so a mutex cannot wait: a second acquire of a held mutex stops
 * the kernel. Spinlocks raise to DISPATCH_LEVEL and use a ticket so that a later SMP port
 * keeps the same acquire order. IRQL raise and lower stay in hal/ until the A05 hand-over.
 */

#include <kamos/bugcheck.h>
#include <kamos/ke.h>

/* Single CPU, no thread switches yet. This state must become per-thread before scheduling. */
#if KAMOS_DEBUG
static struct {
    ULONG     Rank;
    ULONG_PTR Address;
    BOOLEAN   Spin;
} Held[16];
static unsigned Depth;

static void CheckAcquire(const void *Lock, ULONG Rank, BOOLEAN Spin)
{
    ASSERT(Depth < KAMOS_ARRAY_SIZE(Held));
    if (Depth != 0) {
        unsigned last = Depth - 1;
        ASSERT(Held[last].Rank < Rank || (Held[last].Rank == Rank && Held[last].Spin == Spin &&
                                          Held[last].Address < (ULONG_PTR)Lock));
    }
    Held[Depth].Rank    = Rank;
    Held[Depth].Address = (ULONG_PTR)Lock;
    Held[Depth].Spin    = Spin;
    Depth++;
}

static void CheckRelease(const void *Lock)
{
    ASSERT(Depth != 0 && Held[Depth - 1].Address == (ULONG_PTR)Lock);
    Depth--;
}
#else
#define CheckAcquire(Lock, Rank, Spin) ((void)0)
#define CheckRelease(Lock)             ((void)0)
#endif

void KeInitializeSpinLock(KSPIN_LOCK *Lock, ULONG Rank)
{
    if (Lock == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, Rank, 0, 0, 0);
        return;
    }
    Lock->Next     = 0;
    Lock->Owner    = 0;
    Lock->Rank     = Rank;
    Lock->Reserved = 0;
}

void KeAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *OldIrql)
{
    ULONG ticket;

    ASSERT(Lock != NULL);
    ASSERT(OldIrql != NULL);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    KeRaiseIrql(DISPATCH_LEVEL, OldIrql);
    CheckAcquire(Lock, Lock->Rank, true);
    ticket = __atomic_fetch_add(&Lock->Next, 1u, __ATOMIC_RELAXED);
    while (__atomic_load_n(&Lock->Owner, __ATOMIC_ACQUIRE) != ticket) {
        __asm__ volatile("pause");
    }
}

void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL OldIrql)
{
    ASSERT(Lock != NULL);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    CheckRelease(Lock);
    __atomic_fetch_add(&Lock->Owner, 1u, __ATOMIC_RELEASE);
    KeLowerIrql(OldIrql);
}

void KeInitializeMutex(KMUTEX *Mutex, ULONG Rank)
{
    if (Mutex == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, Rank, 0, 0, 0);
        return;
    }
    Mutex->Header.Type           = DispatcherMutex;
    Mutex->Header.Signaled       = 1;
    Mutex->Header.Reserved       = 0;
    Mutex->Header.WaitList.Flink = &Mutex->Header.WaitList;
    Mutex->Header.WaitList.Blink = &Mutex->Header.WaitList;
    Mutex->Owner                 = NULL;
    Mutex->Rank                  = Rank;
}

void KeAcquireMutex(KMUTEX *Mutex)
{
    ASSERT(Mutex != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Mutex->Owner != NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Mutex, Mutex->Rank, 0, 0);
    }
    CheckAcquire(Mutex, Mutex->Rank, false);
    Mutex->Owner           = (KTHREAD *)(ULONG_PTR)1; /* UP sentinel until threads exist. */
    Mutex->Header.Signaled = 0;
}

void KeReleaseMutex(KMUTEX *Mutex)
{
    ASSERT(Mutex != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Mutex->Owner != NULL);
    CheckRelease(Mutex);
    Mutex->Owner           = NULL;
    Mutex->Header.Signaled = 1;
}

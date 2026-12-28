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

void KeInitializeSpinLock(KSPIN_LOCK *Lock, ULONG Rank)
{
    ASSERT(Lock != NULL);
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
    ticket = __atomic_fetch_add(&Lock->Next, 1u, __ATOMIC_RELAXED);
    while (__atomic_load_n(&Lock->Owner, __ATOMIC_ACQUIRE) != ticket) {
        __asm__ volatile("pause");
    }
}

void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL OldIrql)
{
    ASSERT(Lock != NULL);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    __atomic_fetch_add(&Lock->Owner, 1u, __ATOMIC_RELEASE);
    KeLowerIrql(OldIrql);
}

void KeInitializeMutex(KMUTEX *Mutex, ULONG Rank)
{
    ASSERT(Mutex != NULL);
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
    Mutex->Owner           = (KTHREAD *)(ULONG_PTR)1; /* UP sentinel until threads exist. */
    Mutex->Header.Signaled = 0;
}

void KeReleaseMutex(KMUTEX *Mutex)
{
    ASSERT(Mutex != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Mutex->Owner != NULL);
    Mutex->Owner           = NULL;
    Mutex->Header.Signaled = 1;
}

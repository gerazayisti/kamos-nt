/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Dispatcher objects (KEVENT, blocking KMUTEX), KeWaitForSingleObject, and KeDelayExecutionThread
 * (W2-19, ADR-0009, RFC-0001, RFC-0002). Owner: A05.
 *
 * Timeouts and delays use HalQueryMonotonicTime() (never raw tick counts). All queue transitions
 * occur under LOCK_RANK_DISPATCHER (rank 50). Invalid inputs return STATUS_INVALID_PARAMETER
 * without modifying sdk/include/kamos/ke.h signatures (C2).
 */

#include "ke_internal.h"

static BOOLEAN WakeOneWaiterLocked(DISPATCHER_HEADER *Header, NTSTATUS Status)
{
    LIST_ENTRY *entry;
    KTHREAD    *waiter;

    if (KiListEmpty(&Header->WaitList)) {
        return false;
    }
    entry              = KiListRemoveHead(&Header->WaitList);
    waiter             = KE_CONTAINER_OF(entry, KTHREAD, WaitLink);
    waiter->WaitObject = NULL;
    if (waiter->HasDeadline) {
        KiListRemove(&waiter->SleepLink);
        waiter->HasDeadline = false;
    }
    waiter->WaitStatus = Status;
    KiEnqueueReadyLocked(waiter);
    return waiter->Priority > KiCurrentThread->Priority;
}

/*
 * Parks the current thread on Header (or on SleepList only when Header == NULL).
 * Caller holds KiDispatcherLock (rank 50) and returns with KiDispatcherLock still held.
 */
void KiWaitOnObjectLocked(DISPATCHER_HEADER *Header, const ULONG64 *Deadline, BOOLEAN HasDeadline)
{
    KTHREAD *self = KiCurrentThread;

    self->WaitObject  = Header;
    self->HasDeadline = HasDeadline;
    self->WaitStatus  = STATUS_SUCCESS;
    self->State       = ThreadWaiting;
    if (Header != NULL) {
        KiListInsertTail(&Header->WaitList, &self->WaitLink);
    }
    if (HasDeadline && Deadline != NULL) {
        self->SleepDeadline = *Deadline;
        KiListInsertTail(&KiSleepList, &self->SleepLink);
    }
    KiSwitchLocked();
}

BOOLEAN KiSetEventLocked(KEVENT *Event)
{
    BOOLEAN wokeHigher = false;

    if (Event->EventType == NotificationEvent) {
        Event->Header.Signaled = 1u;
        while (!KiListEmpty(&Event->Header.WaitList)) {
            if (WakeOneWaiterLocked(&Event->Header, STATUS_SUCCESS)) {
                wokeHigher = true;
            }
        }
        return wokeHigher;
    }
    if (!KiListEmpty(&Event->Header.WaitList)) {
        wokeHigher             = WakeOneWaiterLocked(&Event->Header, STATUS_SUCCESS);
        Event->Header.Signaled = 0u;
    } else {
        Event->Header.Signaled = 1u;
    }
    return wokeHigher;
}

void KeInitializeEvent(KEVENT *Event, EVENT_TYPE Type, BOOLEAN InitialState)
{
    if (Event == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0, 0, 0, 0);
        return;
    }
    ASSERT(Type == NotificationEvent || Type == SynchronizationEvent);
    Event->Header.Type     = DispatcherEvent;
    Event->Header.Signaled = InitialState ? 1u : 0u;
    Event->Header.Reserved = 0u;
    KiListInit(&Event->Header.WaitList);
    Event->EventType = (UCHAR)Type;
}

LONG KeSetEvent(KEVENT *Event)
{
    LONG    prev;
    BOOLEAN wokeHigher;
    KIRQL   oldIrql;

    if (Event == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0, 0, 0, 0);
        return 0;
    }
    ASSERT(Event->Header.Type == DispatcherEvent);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
    prev       = (LONG)Event->Header.Signaled;
    wokeHigher = KiSetEventLocked(Event);
    KeReleaseSpinLock(&KiDispatcherLock, oldIrql);
    if (wokeHigher && KeGetCurrentIrql() == PASSIVE_LEVEL) {
        HalRequestDispatchInterrupt();
    }
    return prev;
}

void KeClearEvent(KEVENT *Event)
{
    KIRQL oldIrql;

    if (Event == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0, 0, 0, 0);
        return;
    }
    ASSERT(Event->Header.Type == DispatcherEvent);
    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
    Event->Header.Signaled = 0u;
    KeReleaseSpinLock(&KiDispatcherLock, oldIrql);
}

void KeInitializeMutex(KMUTEX *Mutex, ULONG Rank)
{
    if (Mutex == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, Rank, 0, 0, 0);
        return;
    }
    Mutex->Header.Type     = DispatcherMutex;
    Mutex->Header.Signaled = 1u;
    Mutex->Header.Reserved = 0u;
    KiListInit(&Mutex->Header.WaitList);
    Mutex->Owner = NULL;
    Mutex->Rank  = Rank;
}

void KeAcquireMutex(KMUTEX *Mutex)
{
    KTHREAD *self = KiCurrentThread;
    KIRQL    oldIrql;

    if (Mutex == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0, 0, 0, 0);
        return;
    }
    ASSERT(Mutex->Header.Type == DispatcherMutex);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Mutex->Owner != self); /* Non-recursive mutex. */
    /* Record mutex rank on this thread BEFORE taking rank-50 KiDispatcherLock. */
    KiCheckLockAcquire(Mutex, Mutex->Rank, false);
    KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
    if (Mutex->Owner == NULL) {
        Mutex->Owner           = self;
        Mutex->Header.Signaled = 0u;
    } else {
        KiWaitOnObjectLocked(&Mutex->Header, NULL, false);
    }
    KeReleaseSpinLock(&KiDispatcherLock, oldIrql);
}

void KeReleaseMutex(KMUTEX *Mutex)
{
    KTHREAD *self       = KiCurrentThread;
    BOOLEAN  wokeHigher = false;
    KIRQL    oldIrql;

    if (Mutex == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0, 0, 0, 0);
        return;
    }
    ASSERT(Mutex->Header.Type == DispatcherMutex);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Mutex->Owner == self);
    if (Mutex->Owner != self) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Mutex, (ULONG_PTR)Mutex->Owner,
                     (ULONG_PTR)self, 0);
        return;
    }
    KiCheckLockRelease(Mutex);
    KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
    if (!KiListEmpty(&Mutex->Header.WaitList)) {
        LIST_ENTRY *entry  = KiListRemoveHead(&Mutex->Header.WaitList);
        KTHREAD    *waiter = KE_CONTAINER_OF(entry, KTHREAD, WaitLink);

        waiter->WaitObject = NULL;
        if (waiter->HasDeadline) {
            KiListRemove(&waiter->SleepLink);
            waiter->HasDeadline = false;
        }
        Mutex->Owner           = waiter;
        Mutex->Header.Signaled = 0u;
        waiter->WaitStatus     = STATUS_SUCCESS;
        KiEnqueueReadyLocked(waiter);
        wokeHigher = waiter->Priority > self->Priority;
    } else {
        Mutex->Owner           = NULL;
        Mutex->Header.Signaled = 1u;
    }
    KeReleaseSpinLock(&KiDispatcherLock, oldIrql);
    if (wokeHigher && KeGetCurrentIrql() == PASSIVE_LEVEL) {
        HalRequestDispatchInterrupt();
    }
}

static ULONG64 ComputeDeadline(ULONG64 Now, LONG64 Interval100ns)
{
    ULONG64 delta = (ULONG64)Interval100ns;

    if (delta > (~(ULONG64)0) - Now) {
        return ~(ULONG64)0;
    }
    return Now + delta;
}

NTSTATUS KeWaitForSingleObject(void *Object, const LONG64 *Timeout100ns)
{
    DISPATCHER_HEADER *hdr;
    BOOLEAN            isPoll;
    BOOLEAN            hasDeadline = false;
    ULONG64            deadline    = 0u;
    NTSTATUS           status      = STATUS_SUCCESS;
    KIRQL              oldIrql;

    if (Object == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    hdr = (DISPATCHER_HEADER *)Object;
    if (hdr->Type != DispatcherEvent && hdr->Type != DispatcherMutex) {
        return STATUS_INVALID_PARAMETER;
    }
    if (Timeout100ns != NULL && *Timeout100ns < 0) {
        return STATUS_INVALID_PARAMETER;
    }
    isPoll = (Timeout100ns != NULL && *Timeout100ns == 0);
    if (isPoll) {
        ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
        if (hdr->Type == DispatcherMutex && KeGetCurrentIrql() != PASSIVE_LEVEL) {
            return STATUS_INVALID_PARAMETER;
        }
    } else {
        ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
        ASSERT(KiCurrentLockDepth() == 0u);
    }

    if (hdr->Type == DispatcherMutex) {
        KMUTEX *m = (KMUTEX *)Object;
        ASSERT(m->Owner != KiCurrentThread);
        KiCheckLockAcquire(m, m->Rank, false);
    }
    if (!isPoll && Timeout100ns != NULL) {
        hasDeadline = true;
        deadline    = ComputeDeadline(HalQueryMonotonicTime(), *Timeout100ns);
    }

    KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
    if (hdr->Type == DispatcherEvent) {
        KEVENT *ev = (KEVENT *)Object;
        if (ev->Header.Signaled != 0u) {
            if (ev->EventType == SynchronizationEvent) {
                ev->Header.Signaled = 0u;
            }
            status = STATUS_SUCCESS;
        } else if (isPoll) {
            status = STATUS_TIMEOUT;
        } else {
            KiWaitOnObjectLocked(hdr, hasDeadline ? &deadline : NULL, hasDeadline);
            status = KiCurrentThread->WaitStatus;
        }
    } else {
        KMUTEX *m = (KMUTEX *)Object;
        if (m->Owner == NULL) {
            m->Owner           = KiCurrentThread;
            m->Header.Signaled = 0u;
            status             = STATUS_SUCCESS;
        } else if (isPoll) {
            status = STATUS_TIMEOUT;
        } else {
            KiWaitOnObjectLocked(hdr, hasDeadline ? &deadline : NULL, hasDeadline);
            status = KiCurrentThread->WaitStatus;
        }
    }
    KeReleaseSpinLock(&KiDispatcherLock, oldIrql);

    if (hdr->Type == DispatcherMutex && status != STATUS_SUCCESS) {
        KiCheckLockRelease(Object);
    }
    return status;
}

NTSTATUS KeDelayExecutionThread(LONG64 Interval100ns)
{
    ULONG64 deadline;
    KIRQL   oldIrql;

    if (Interval100ns < 0) {
        return STATUS_INVALID_PARAMETER;
    }
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KiCurrentLockDepth() == 0u);
    if (Interval100ns == 0) {
        KeYieldThread();
        return STATUS_SUCCESS;
    }
    deadline = ComputeDeadline(HalQueryMonotonicTime(), Interval100ns);
    KeAcquireSpinLock(&KiDispatcherLock, &oldIrql);
    KiWaitOnObjectLocked(NULL, &deadline, true);
    KeReleaseSpinLock(&KiDispatcherLock, oldIrql);
    return STATUS_SUCCESS;
}

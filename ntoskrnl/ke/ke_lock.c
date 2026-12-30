/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Uniprocessor locks with per-thread debug rank tracking (W2-19 C4). Owner: A05.
 *
 * Replaces the Wave 2 boot-only static Held[16]/Depth arrays with per-KTHREAD state so
 * preemption never corrupts lock-order checks across threads. Thread 0 starts with Depth 0.
 * Spinlocks raise to DISPATCH_LEVEL; interrupt spinlocks raise to DEVICE_LEVEL.
 * Blocking mutex acquire/release live in ke_wait.c.
 */

#include "ke_internal.h"

#if KAMOS_DEBUG
void KiInitThreadLockState(KTHREAD *Thread)
{
    if (Thread != NULL) {
        Thread->Depth = 0u;
    }
}

void KiCheckLockAcquire(const void *Lock, ULONG Rank, BOOLEAN Spin)
{
    KTHREAD *self = KeGetCurrentThread();

    if (self == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Lock, Rank, 0, 0);
        return;
    }
    ASSERT(self->Depth < KAMOS_ARRAY_SIZE(self->Held));
    if (self->Depth != 0u) {
        ULONG last = self->Depth - 1u;
        ASSERT(self->Held[last].Rank < Rank ||
               (self->Held[last].Rank == Rank && self->Held[last].Spin == Spin &&
                self->Held[last].Address < (ULONG_PTR)Lock));
    }
    self->Held[self->Depth].Rank    = Rank;
    self->Held[self->Depth].Address = (ULONG_PTR)Lock;
    self->Held[self->Depth].Spin    = Spin;
    self->Depth++;
}

void KiCheckLockRelease(const void *Lock)
{
    KTHREAD *self = KeGetCurrentThread();

    if (self == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Lock, 0, 0, 0);
        return;
    }
    ASSERT(self->Depth != 0u && self->Held[self->Depth - 1u].Address == (ULONG_PTR)Lock);
    self->Depth--;
}

ULONG KiCurrentLockDepth(void)
{
    KTHREAD *self = KeGetCurrentThread();

    return self != NULL ? self->Depth : 0u;
}
#endif

ULONG KeTestGetCurrentLockDepth(void)
{
    return KiCurrentLockDepth();
}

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
    KiCheckLockAcquire(Lock, Lock->Rank, true);
    ticket = __atomic_fetch_add(&Lock->Next, 1u, __ATOMIC_RELAXED);
    while (__atomic_load_n(&Lock->Owner, __ATOMIC_ACQUIRE) != ticket) {
        __asm__ volatile("pause");
    }
}

void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL OldIrql)
{
    ASSERT(Lock != NULL);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    KiCheckLockRelease(Lock);
    __atomic_fetch_add(&Lock->Owner, 1u, __ATOMIC_RELEASE);
    KeLowerIrql(OldIrql);
}

void KeAcquireInterruptSpinLock(KSPIN_LOCK *Lock, KIRQL *OldIrql)
{
    ULONG ticket;

    ASSERT(Lock != NULL);
    ASSERT(OldIrql != NULL);
    ASSERT(KeGetCurrentIrql() <= DEVICE_LEVEL);
    KeRaiseIrql(DEVICE_LEVEL, OldIrql);
    KiCheckLockAcquire(Lock, Lock->Rank, true);
    ticket = __atomic_fetch_add(&Lock->Next, 1u, __ATOMIC_RELAXED);
    while (__atomic_load_n(&Lock->Owner, __ATOMIC_ACQUIRE) != ticket) {
        __asm__ volatile("pause");
    }
}

void KeReleaseInterruptSpinLock(KSPIN_LOCK *Lock, KIRQL OldIrql)
{
    ASSERT(Lock != NULL);
    ASSERT(KeGetCurrentIrql() == DEVICE_LEVEL);
    KiCheckLockRelease(Lock);
    __atomic_fetch_add(&Lock->Owner, 1u, __ATOMIC_RELEASE);
    KeLowerIrql(OldIrql);
}

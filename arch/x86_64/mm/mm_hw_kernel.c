/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Kernel fill-in of MM_HW_OPS. Owner: A04.
 *
 * Before the direct map exists, a physical address is reached through the kernel high map
 * when it lies in the image, otherwise through the boot identity map below 4 GiB. After
 * MiBuildDirectMap, every described frame is reached at MI_DIRECT_MAP_BASE + physical.
 */

#include "../../../hal/halp.h"
#include "mm_hw_kernel.h"
#include "../../../ntoskrnl/mm/mm_internal.h"

#include <kamos/ke.h>

#define KERNEL_VMA UINT64_C(0xFFFFFFFF80000000)

extern char __kernel_phys_start[];
extern char __kernel_phys_end[];

typedef struct _MM_SPIN_RECORD {
    const void *Id;
    KSPIN_LOCK  Spin;
    KIRQL       OldIrql;
} MM_SPIN_RECORD;

/*
 * UP only (RFC-0003): OldIrql stays in the static record because holding a spinlock keeps the
 * CPU at DISPATCH_LEVEL (no preemption on UP). M-SMP must pass OldIrql per acquisition before
 * enabling secondary processors.
 */
static MM_SPIN_RECORD KernelSpaceSpin;
static MM_SPIN_RECORD PoolSpin;
static MM_SPIN_RECORD FrameDbSpin;
static BOOLEAN        SpinLocksReady;
static BOOLEAN        DirectMapReady;
static MM_HW_OPS      KernelHw;

static void InitSpinLocks(void)
{
    if (SpinLocksReady) {
        return;
    }
    KernelSpaceSpin.Id      = NULL;
    KernelSpaceSpin.OldIrql = PASSIVE_LEVEL;
    KeInitializeSpinLock(&KernelSpaceSpin.Spin, LOCK_RANK_KERNEL_SPACE);

    PoolSpin.Id      = NULL;
    PoolSpin.OldIrql = PASSIVE_LEVEL;
    KeInitializeSpinLock(&PoolSpin.Spin, LOCK_RANK_POOL);

    FrameDbSpin.Id      = NULL;
    FrameDbSpin.OldIrql = PASSIVE_LEVEL;
    KeInitializeSpinLock(&FrameDbSpin.Spin, LOCK_RANK_FRAME_DB);

    SpinLocksReady = true;
}

static MM_SPIN_RECORD *FindSpinRecord(ULONG Rank, const void *Lock, BOOLEAN Bind)
{
    MM_SPIN_RECORD *rec;

    if (Lock == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, Rank, 0, 0, 0);
    }
    switch (Rank) {
    case LOCK_RANK_KERNEL_SPACE:
        rec = &KernelSpaceSpin;
        break;
    case LOCK_RANK_POOL:
        rec = &PoolSpin;
        break;
    case LOCK_RANK_FRAME_DB:
        rec = &FrameDbSpin;
        break;
    default:
        return NULL;
    }
    if (Bind && rec->Id == NULL) {
        rec->Id = Lock;
    } else if (rec->Id != Lock) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, Rank, (ULONG_PTR)Lock, (ULONG_PTR)rec->Id, 0);
    }
    return rec;
}

static KMUTEX *UserSpaceMutex(const void *Lock)
{
    /* User ADDRESS_SPACE.Lock is a mutable embedded KMUTEX; MM_HW_OPS uses const void * IDs. */
    KMUTEX *mutex = (KMUTEX *)(ULONG_PTR)Lock;

    if (mutex == NULL || mutex->Header.Type != DispatcherMutex ||
        mutex->Rank != LOCK_RANK_ADDRESS_SPACE) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, LOCK_RANK_ADDRESS_SPACE, (ULONG_PTR)Lock,
                     mutex != NULL ? mutex->Rank : 0u, 0);
    }
    return mutex;
}

static void *KernelPhysicalToPointer(void *Context, PHYSICAL_ADDRESS Physical, SIZE_T Length)
{
    ULONG64 imageStart = (ULONG64)(uintptr_t)__kernel_phys_start;
    ULONG64 imageEnd   = (ULONG64)(uintptr_t)__kernel_phys_end;

    (void)Context;
    if (Length == 0 || Physical + Length < Physical) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, Physical, Length, 0, 0);
    }
    if (DirectMapReady) {
        if (Physical + Length > (MI_DIRECT_MAP_LAST - MI_DIRECT_MAP_BASE + 1u)) {
            KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, Physical, Length, 1, 0);
        }
        return (void *)(ULONG_PTR)(MI_DIRECT_MAP_BASE + Physical);
    }
    if (Physical >= imageStart && Physical + Length <= imageEnd) {
        return (void *)(ULONG_PTR)(KERNEL_VMA + Physical);
    }
    if (Physical >= 0x10000ull && Physical + Length <= 0x100000000ull) {
        return (void *)(ULONG_PTR)Physical;
    }
    KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, Physical, Length, 2, 0);
}

static void KernelInvalidatePage(void *Context, ULONG_PTR Virtual)
{
    (void)Context;
    __asm__ volatile("invlpg (%0)" : : "r"(Virtual) : "memory");
}

static PHYSICAL_ADDRESS KernelGetCurrentRoot(void *Context)
{
    (void)Context;
    return ArchReadCr3() & 0x000FFFFFFFFFF000ull;
}

static void KernelSetCurrentRoot(void *Context, PHYSICAL_ADDRESS Root)
{
    (void)Context;
    ArchWriteCr3(Root);
}

static void KernelInitSpaceLock(void *Context, void *LockSlot)
{
    (void)Context;
    if (LockSlot == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, LOCK_RANK_ADDRESS_SPACE, 0, 0, 0);
        return;
    }
    KeInitializeMutex((KMUTEX *)LockSlot, LOCK_RANK_ADDRESS_SPACE);
}

static void KernelAcquireLock(void *Context, ULONG Rank, const void *Lock)
{
    MM_SPIN_RECORD *rec;
    KIRQL           oldIrql;

    (void)Context;
    if (Rank == LOCK_RANK_ADDRESS_SPACE) {
        KeAcquireMutex(UserSpaceMutex(Lock));
        return;
    }
    rec = FindSpinRecord(Rank, Lock, true);
    if (rec == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, Rank, (ULONG_PTR)Lock, 0, 0);
        return;
    }
    KeAcquireSpinLock(&rec->Spin, &oldIrql);
    rec->OldIrql = oldIrql;
}

static void KernelReleaseLock(void *Context, ULONG Rank, const void *Lock)
{
    MM_SPIN_RECORD *rec;
    KIRQL           oldIrql;

    (void)Context;
    if (Rank == LOCK_RANK_ADDRESS_SPACE) {
        KeReleaseMutex(UserSpaceMutex(Lock));
        return;
    }
    rec = FindSpinRecord(Rank, Lock, false);
    if (rec == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, Rank, (ULONG_PTR)Lock, 1, 0);
        return;
    }
    /* Read OldIrql before lowering IRQL, since pending work may re-acquire this lock. */
    oldIrql      = rec->OldIrql;
    rec->OldIrql = PASSIVE_LEVEL;
    KeReleaseSpinLock(&rec->Spin, oldIrql);
}

static UCHAR KernelGetCurrentIrql(void *Context)
{
    (void)Context;
    return KeGetCurrentIrql();
}

const MM_HW_OPS *MmKernelHwOps(void)
{
    InitSpinLocks();
    KernelHw.Context           = NULL;
    KernelHw.PhysicalToPointer = KernelPhysicalToPointer;
    KernelHw.InvalidatePage    = KernelInvalidatePage;
    KernelHw.GetCurrentRoot    = KernelGetCurrentRoot;
    KernelHw.SetCurrentRoot    = KernelSetCurrentRoot;
    KernelHw.InitSpaceLock     = KernelInitSpaceLock;
    KernelHw.AcquireLock       = KernelAcquireLock;
    KernelHw.ReleaseLock       = KernelReleaseLock;
    KernelHw.GetCurrentIrql    = KernelGetCurrentIrql;
    KernelHw.NotifyFrame       = NULL;
    return &KernelHw;
}

void MmKernelEnableDirectMap(void)
{
    DirectMapReady = true;
}

void MmKernelSetSpaceLock(const void *Lock)
{
    /*
     * Compatibility stub kept until mm_init.c drops the call (RFC-0003).
     * KernelSpace.Lock is now identified strictly by LOCK_RANK_KERNEL_SPACE (rank 40).
     */
    (void)Lock;
}

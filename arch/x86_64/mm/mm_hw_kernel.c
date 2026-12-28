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
#include "../../../ntoskrnl/mm/mm_hw.h"
#include "../../../ntoskrnl/mm/mm_internal.h"

#include <kamos/ke.h>

#define MM_LOCK_SLOTS 32u
#define KERNEL_VMA    UINT64_C(0xFFFFFFFF80000000)

extern char __kernel_phys_start[];
extern char __kernel_phys_end[];

typedef struct _MM_LOCK_SLOT {
    const void *Id;
    ULONG       Rank;
    KIRQL       OldIrql;
    KSPIN_LOCK  Spin;
    KMUTEX      Mutex;
} MM_LOCK_SLOT;

static MM_LOCK_SLOT LockSlots[MM_LOCK_SLOTS];
static ULONG        LockSlotCount;
static BOOLEAN      DirectMapReady;
static MM_HW_OPS    KernelHw;

static MM_LOCK_SLOT *FindSlot(const void *Id, ULONG Rank, BOOLEAN Create)
{
    ULONG i;

    for (i = 0; i < LockSlotCount; i++) {
        if (LockSlots[i].Id == Id) {
            return &LockSlots[i];
        }
    }
    if (!Create || LockSlotCount >= MM_LOCK_SLOTS) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Id, Rank, LockSlotCount, 0);
    }
    i                    = LockSlotCount++;
    LockSlots[i].Id      = Id;
    LockSlots[i].Rank    = Rank;
    LockSlots[i].OldIrql = PASSIVE_LEVEL;
    if (Rank == LOCK_RANK_ADDRESS_SPACE) {
        KeInitializeMutex(&LockSlots[i].Mutex, Rank);
    } else {
        KeInitializeSpinLock(&LockSlots[i].Spin, Rank);
    }
    return &LockSlots[i];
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

static void KernelAcquireLock(void *Context, ULONG Rank, const void *Lock)
{
    MM_LOCK_SLOT *slot = FindSlot(Lock, Rank, true);

    (void)Context;
    if (Rank == LOCK_RANK_ADDRESS_SPACE) {
        KeAcquireMutex(&slot->Mutex);
        return;
    }
    if (Rank == LOCK_RANK_POOL || Rank == LOCK_RANK_FRAME_DB) {
        KeAcquireSpinLock(&slot->Spin, &slot->OldIrql);
        return;
    }
    KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, Rank, (ULONG_PTR)Lock, 0, 0);
}

static void KernelReleaseLock(void *Context, ULONG Rank, const void *Lock)
{
    MM_LOCK_SLOT *slot = FindSlot(Lock, Rank, false);

    (void)Context;
    if (Rank == LOCK_RANK_ADDRESS_SPACE) {
        KeReleaseMutex(&slot->Mutex);
        return;
    }
    if (Rank == LOCK_RANK_POOL || Rank == LOCK_RANK_FRAME_DB) {
        KeReleaseSpinLock(&slot->Spin, slot->OldIrql);
        return;
    }
    KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, Rank, (ULONG_PTR)Lock, 1, 0);
}

static UCHAR KernelGetCurrentIrql(void *Context)
{
    (void)Context;
    return KeGetCurrentIrql();
}

const MM_HW_OPS *MmKernelHwOps(void)
{
    KernelHw.Context           = NULL;
    KernelHw.PhysicalToPointer = KernelPhysicalToPointer;
    KernelHw.InvalidatePage    = KernelInvalidatePage;
    KernelHw.GetCurrentRoot    = KernelGetCurrentRoot;
    KernelHw.SetCurrentRoot    = KernelSetCurrentRoot;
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

BOOLEAN MmKernelDirectMapReady(void)
{
    return DirectMapReady;
}

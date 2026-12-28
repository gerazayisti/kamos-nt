/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Bring-up of the memory manager on the booting kernel. Owner: A04.
 *
 * Order: hardware seam, boot allocator from the real map, frame database, adopt the boot
 * CR3, direct map, then the pool. PhysicalToPointer uses the identity map until the direct
 * map is marked ready.
 */

#include "../../arch/x86_64/mm/mm_hw_kernel.h"
#include "../../hal/halp.h"
#include "mm_internal.h"
#include "mm_kernel.h"

extern ULONG KiBootMbiPhysical;
extern char  __kernel_phys_start[];
extern char  __kernel_phys_end[];

static MM_FRAME_DB KernelFrames;
static MM_CONTEXT  KernelMm;
static ULONG_PTR   PoolNext = MI_POOL_BASE;

static ULONG KernelMaxPhysicalBits(void)
{
    ULONG maxLeaf;
    ULONG eax;
    ULONG ebx;
    ULONG ecx;
    ULONG edx;
    ULONG bits;

    __asm__ volatile("cpuid"
                     : "=a"(maxLeaf), "=b"(ebx), "=c"(ecx), "=d"(edx)
                     : "a"(0x80000000u), "c"(0));
    bits = 36;
    if (maxLeaf >= 0x80000008u) {
        __asm__ volatile("cpuid"
                         : "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
                         : "a"(0x80000008u), "c"(0));
        bits = eax & 0xFFu;
    }
    if (bits < 36u) {
        bits = 36u;
    }
    if (bits > MM_MAX_PHYSICAL_BITS) {
        bits = MM_MAX_PHYSICAL_BITS;
    }
    return bits;
}

static void KernelPoolRollback(MM_CONTEXT *Mm, ULONG_PTR Va, SIZE_T Done)
{
    SIZE_T i;

    for (i = 0; i < Done; i++) {
        PHYSICAL_ADDRESS pa   = 0;
        ULONG_PTR        page = Va + (i << PAGE_SHIFT);

        if (NT_SUCCESS(MiTranslate(&Mm->KernelSpace, page, &pa, NULL))) {
            (void)MiUnmapPages(&Mm->KernelSpace, page, 1);
            (void)MiDereferenceFrame(Mm->Frames, pa & ~(PHYSICAL_ADDRESS)(PAGE_SIZE - 1u),
                                     MmFrameActive);
        }
    }
}

static NTSTATUS KernelPoolGetPages(void *Context, SIZE_T Count, void **Virtual)
{
    MM_CONTEXT *mm = Context;
    SIZE_T      i;
    ULONG_PTR   va;

    if (Count == 0 || Virtual == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (PoolNext + (Count << PAGE_SHIFT) < PoolNext ||
        PoolNext + (Count << PAGE_SHIFT) - 1u > MI_POOL_LAST) {
        return STATUS_NO_MEMORY;
    }
    va = PoolNext;
    for (i = 0; i < Count; i++) {
        PHYSICAL_ADDRESS frame = 0;
        NTSTATUS         st    = MiAllocateFrame(mm->Frames, MmFrameActive, true, &frame);
        if (!NT_SUCCESS(st)) {
            KernelPoolRollback(mm, va, i);
            return st;
        }
        st = MiMapPages(&mm->KernelSpace, va + (i << PAGE_SHIFT), frame, 1,
                        MM_PROT_READ | MM_PROT_WRITE);
        if (!NT_SUCCESS(st)) {
            (void)MiDereferenceFrame(mm->Frames, frame, MmFrameActive);
            KernelPoolRollback(mm, va, i);
            return st;
        }
    }
    PoolNext = va + (Count << PAGE_SHIFT);
    *Virtual = (void *)va;
    return STATUS_SUCCESS;
}

static void KernelPoolPutPages(void *Context, void *Virtual, SIZE_T Count)
{
    MM_CONTEXT *mm = Context;
    SIZE_T      i;
    ULONG_PTR   va = (ULONG_PTR)Virtual;

    for (i = 0; i < Count; i++) {
        PHYSICAL_ADDRESS pa = 0;
        NTSTATUS         st = MiTranslate(&mm->KernelSpace, va + (i << PAGE_SHIFT), &pa, NULL);
        if (!NT_SUCCESS(st)) {
            MI_STOP(MM_STOP_TABLE_CORRUPT, va, i, 0);
        }
        st = MiUnmapPages(&mm->KernelSpace, va + (i << PAGE_SHIFT), 1);
        if (!NT_SUCCESS(st)) {
            MI_STOP(MM_STOP_TABLE_CORRUPT, va, i, 1);
        }
        (void)MiDereferenceFrame(mm->Frames, pa & ~(PHYSICAL_ADDRESS)(PAGE_SIZE - 1u),
                                 MmFrameActive);
    }
}

void MmInitializeKernel(void)
{
    const MM_HW_OPS        *hw   = MmKernelHwOps();
    const BOOT_INFORMATION *boot = HalGetBootInformation();
    MM_RESERVED_RANGE       extra[2];
    ULONG                   extraCount = 0;
    ULONG64                 imageStart = (ULONG64)(uintptr_t)__kernel_phys_start;
    ULONG64                 imageEnd   = (ULONG64)(uintptr_t)__kernel_phys_end;
    PHYSICAL_ADDRESS        root;
    MM_PAGE_PROVIDER        provider;
    NTSTATUS                st;

    extra[extraCount].Base   = imageStart;
    extra[extraCount].Length = imageEnd - imageStart;
    extraCount++;
    if ((ULONG64)KiBootMbiPhysical < imageStart || (ULONG64)KiBootMbiPhysical >= imageEnd) {
        extra[extraCount].Base   = KiBootMbiPhysical;
        extra[extraCount].Length = HALP_BOOTINFO_MAX_SIZE;
        extraCount++;
    }

    MiBootAllocatorInit(&KernelFrames, hw, boot, extra, extraCount);
    MiFrameDbInit(&KernelFrames);
    MiContextInit(&KernelMm, hw, &KernelFrames, KernelMaxPhysicalBits());

    root = hw->GetCurrentRoot(hw->Context);
    st   = MiInitKernelSpace(&KernelMm, root);
    if (!NT_SUCCESS(st)) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)st, root, 0, 0);
    }
    KernelMm.Current = &KernelMm.KernelSpace;
    hw->SetCurrentRoot(hw->Context, KernelMm.KernelSpace.Root);

    st = MiBuildDirectMap(&KernelMm.KernelSpace, boot);
    if (!NT_SUCCESS(st)) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)st, 1, 0, 0);
    }
    MmKernelEnableDirectMap();

    provider.Context  = &KernelMm;
    provider.GetPages = KernelPoolGetPages;
    provider.PutPages = KernelPoolPutPages;
    MiPoolInit(&KernelMm.Pool, hw, &provider, KAMOS_DEBUG ? true : false);
    MiSetGlobalContext(&KernelMm);

    kprintf("MM ready frames=%lu free=%lu\n", (unsigned long)KernelFrames.FrameCount,
            (unsigned long)KernelFrames.StateCount[MmFrameFree]);
}

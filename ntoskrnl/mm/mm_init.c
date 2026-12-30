/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Bring-up of the memory manager on the booting kernel. Owner: A04.
 *
 * Order: hardware seam, boot allocator from the real map, frame database, adopt the boot
 * CR3, direct map, pool, remap VGA at MI_DEVICE_BASE, then retire PML4[0] (low identity map).
 * PhysicalToPointer uses the identity map only until DirectMapReady is set; afterwards it
 * always resolves to MI_DIRECT_MAP_BASE + physical.
 */

#include "../../arch/x86_64/mm/mm_hw_kernel.h"
#include "../../arch/x86_64/mm/pte.h"
#include "../../hal/halp.h"
#include "mm_internal.h"
#include "mm_kernel.h"

#define MI_VGA_PHYSICAL UINT64_C(0xB8000)

extern char __kernel_phys_start[];
extern char __kernel_phys_end[];
extern char __data_start_phys[];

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

static void KernelPoolPutPages(void *Context, void *Virtual, SIZE_T Count);

static NTSTATUS KernelPoolGetPages(void *Context, SIZE_T Count, void **Virtual)
{
    MM_CONTEXT *mm = Context;
    SIZE_T      i;
    ULONG_PTR   va;

    if (Count == 0 || Virtual == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    /* KernelSpace.Lock is a spinlock (W2-17 C2), so pool growth is safe up to DISPATCH_LEVEL.
     * Single-CPU pre-scheduler note: PoolNext updates rely on non-preemption at DISPATCH_LEVEL. */
    if (KeGetCurrentIrql() > DISPATCH_LEVEL ||
        Count > ((MI_POOL_LAST + 1u - PoolNext) >> PAGE_SHIFT)) {
        return STATUS_NO_MEMORY;
    }
    va = PoolNext;
    for (i = 0; i < Count; i++) {
        PHYSICAL_ADDRESS frame = 0;
        NTSTATUS         st    = MiAllocateFrame(mm->Frames, MmFrameActive, true, &frame);
        if (!NT_SUCCESS(st)) {
            KernelPoolPutPages(mm, (void *)va, i);
            return st;
        }
        st = MiMapPages(&mm->KernelSpace, va + (i << PAGE_SHIFT), frame, 1,
                        MM_PROT_READ | MM_PROT_WRITE);
        if (!NT_SUCCESS(st)) {
            (void)MiDereferenceFrame(mm->Frames, frame, MmFrameActive);
            KernelPoolPutPages(mm, (void *)va, i);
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
    if (va + (Count << PAGE_SHIFT) == PoolNext)
        PoolNext = va;
}

void MmInitializeKernel(ULONG MbiPhysical, ULONG MbiSize)
{
    const MM_HW_OPS        *hw         = MmKernelHwOps();
    const BOOT_INFORMATION *boot       = HalGetBootInformation();
    ULONG64                 imageStart = (ULONG64)(uintptr_t)__kernel_phys_start;
    ULONG64                 imageEnd   = (ULONG64)(uintptr_t)__kernel_phys_end;
    MM_RESERVED_RANGE       extra[] = {{imageStart, imageEnd - imageStart}, {MbiPhysical, MbiSize}};
    MM_PFN_RANGE readOnly = {imageStart >> PAGE_SHIFT, (uintptr_t)__data_start_phys >> PAGE_SHIFT};
    PHYSICAL_ADDRESS root;
    MM_PAGE_PROVIDER provider;
    NTSTATUS         st;

    MiBootAllocatorInit(&KernelFrames, hw, boot, extra, KAMOS_ARRAY_SIZE(extra));
    /* The boot allocator selects the highest usable range. Only the low 4 GiB
     * are reachable before the direct map exists. Do not silently drop RAM. */
    if (KernelFrames.FrameCount > (UINT64_C(1) << (32 - PAGE_SHIFT)))
        MI_BOOT_STOP(MM_BOOT_TOO_MANY_FRAMES, KernelFrames.FrameCount, 32, 0);
    MiFrameDbInit(&KernelFrames);
    MiContextInit(&KernelMm, hw, &KernelFrames, KernelMaxPhysicalBits());

    root = hw->GetCurrentRoot(hw->Context);
    st   = MiInitKernelSpace(&KernelMm, root);
    if (!NT_SUCCESS(st)) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)st, root, 0, 0);
    }
    MmKernelSetSpaceLock(&KernelMm.KernelSpace.Lock);
    KernelMm.Current = &KernelMm.KernelSpace;
    hw->SetCurrentRoot(hw->Context, KernelMm.KernelSpace.Root);

    st = MiBuildDirectMap(&KernelMm.KernelSpace, boot, readOnly);
    if (!NT_SUCCESS(st)) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)st, 1, 0, 0);
    }
    MmKernelEnableDirectMap();
    KernelFrames.Pfn    = hw->PhysicalToPointer(hw->Context, KernelFrames.DbPhysical,
                                                KernelFrames.DbPages << PAGE_SHIFT);
    KernelFrames.Bitmap = (ULONG64 *)(void *)(KernelFrames.Pfn + KernelFrames.FrameCount);

    provider.Context  = &KernelMm;
    provider.GetPages = KernelPoolGetPages;
    provider.PutPages = KernelPoolPutPages;
    MiPoolInit(&KernelMm.Pool, hw, &provider, KAMOS_DEBUG ? true : false);
    MiSetGlobalContext(&KernelMm);

    KAMOS_STATIC_ASSERT((MI_DEVICE_BASE & (PAGE_SIZE - 1u)) == 0,
                        "MI_DEVICE_BASE must be page-aligned");
    KAMOS_STATIC_ASSERT(MI_VA_INDEX(MI_DEVICE_BASE, 4) == 384u,
                        "MI_DEVICE_BASE must reside in PML4[384]");

    /* Retire the boot identity map (W2-18): remap legacy VGA text memory into the ADR-0005
     * device window and switch HalpVgaBugCheckScreen strictly before clearing PML4[0].
     * DirectMapReady is true, so hw->PhysicalToPointer always returns MI_DIRECT_MAP_BASE +
     * physical; .pgtbl (holding KiPml4) lies after __data_start_phys outside readOnly. */
    uint64_t *pml4 = hw->PhysicalToPointer(hw->Context, KernelMm.KernelSpace.Root, PAGE_SIZE);
    if ((pml4[384] & MI_PTE_PRESENT) == 0) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, MI_DEVICE_BASE, pml4[384], 2, 0);
    }
    st = MiMapPages(&KernelMm.KernelSpace, MI_DEVICE_BASE, MI_VGA_PHYSICAL, 1,
                    MM_PROT_READ | MM_PROT_WRITE);
    if (!NT_SUCCESS(st)) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)st, MI_DEVICE_BASE, MI_VGA_PHYSICAL,
                     0);
    }
    HalpSetVgaBase((volatile uint16_t *)(uintptr_t)MI_DEVICE_BASE);
    pml4[0] = 0;
    /* Single-CPU v0.1: reload CR3 to flush non-global TLB entries for the retired identity map
     * (pte.h does not set G). Cross-CPU TLB shootdowns remain deferred to M-SMP. */
    ArchWriteCr3(ArchReadCr3());

    kprintf("MM ready frames=%lu free=%lu\n", (unsigned long)KernelFrames.FrameCount,
            (unsigned long)KernelFrames.StateCount[MmFrameFree]);
}

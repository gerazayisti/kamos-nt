/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * In-kernel memory manager tests. Owner: A04.
 * Oracle: a walk of the live page tables from CR3, using the SDM bit layout, independent of
 * the MM macros. Direct-map contents are written and read through the architectural window
 * 0xFFFF800000000000 + physical.
 */

#include "../../../hal/ktest/ktest_internal.h"
#include "../../../ntoskrnl/mm/mm_internal.h"
#include "../../../ntoskrnl/mm/mm_kernel.h"

#include <kamos/ke.h>

void KtDoRead(ULONG64 Address);
void KtReadFault(void);
void KtReadResume(void);
void KtDoWrite(ULONG64 Address);
void KtWriteFault(void);
void KtWriteResume(void);

#define DIRECT_MAP_BASE 0xFFFF800000000000ull
#define KERNEL_VMA      0xFFFFFFFF80000000ull

extern char __kernel_phys_start[];
extern char __kernel_phys_end[];
extern char __text_start[];
extern char __rodata_start[];
extern char KiPml4[];

static const ULONG64 *TablePtr(ULONG64 Phys)
{
    if (Phys >= (ULONG64)(uintptr_t)__kernel_phys_start &&
        Phys < (ULONG64)(uintptr_t)__kernel_phys_end) {
        return (const ULONG64 *)(Phys + KERNEL_VMA);
    }
    return (const ULONG64 *)(uintptr_t)(DIRECT_MAP_BASE + Phys);
}

typedef struct _WALK {
    BOOLEAN Present;
    BOOLEAN Writable;
    BOOLEAN NoExecute;
    ULONG64 Physical;
} WALK;

static WALK Walk(ULONG64 Va)
{
    WALK    w     = {false, true, false, 0};
    ULONG64 table = ArchReadCr3() & 0x000FFFFFFFFFF000ull;

    for (int shift = 39; shift >= 12; shift -= 9) {
        ULONG64 e = TablePtr(table)[(Va >> shift) & 511];

        if ((e & 1) == 0) {
            w.Present = false;
            return w;
        }
        w.Writable  = w.Writable && ((e & 2) != 0);
        w.NoExecute = w.NoExecute || ((e >> 63) != 0);
        if ((shift == 30 || shift == 21) && (e & 0x80) != 0) {
            ULONG64 offsetMask = (1ull << shift) - 1ull;
            w.Physical         = (e & 0x000FFFFFFFFFF000ull & ~offsetMask) | (Va & offsetMask);
            w.Present          = true;
            return w;
        }
        table = e & 0x000FFFFFFFFFF000ull;
    }
    w.Present  = true;
    w.Physical = table | (Va & 0xFFFull);
    return w;
}

static void FrameRoundtrip(void)
{
    PHYSICAL_ADDRESS page = 0;
    NTSTATUS         st   = MmAllocatePhysicalPage(&page);
    volatile ULONG  *p;

    KTX_REQUIRE(NT_SUCCESS(st));
    KTX_REQUIRE(page != 0);
    p = (volatile ULONG *)MmPhysicalToVirtual(page);
    KTX_REQUIRE(p != NULL);
    *p = 0x4D4D0001u;
    KTX_CHECK_EQ(*p, 0x4D4D0001u);
    MmFreePhysicalPage(page);
    KtNoteHex("page", page);
}

static void DirectMapWalk(void)
{
    PHYSICAL_ADDRESS page = 0;
    NTSTATUS         st   = MmAllocatePhysicalPage(&page);
    WALK             w;
    ULONG64          va;

    KTX_REQUIRE(NT_SUCCESS(st));
    va = DIRECT_MAP_BASE + page;
    w  = Walk(va);
    KTX_CHECK(w.Present);
    KTX_CHECK(w.Writable);
    KTX_CHECK(w.NoExecute);
    KTX_CHECK_EQ(w.Physical & ~0xFFFull, page);
    MmFreePhysicalPage(page);
}

static void PoolTag(void)
{
    volatile ULONG *block = MmAllocatePool(NonPagedPool, 64, 0x74736554u); /* 'Test' */

    KTX_REQUIRE(block != NULL);
    block[0] = 0xA5A5A5A5u;
    block[1] = 0x5A5A5A5Au;
    KTX_CHECK_EQ(block[0], 0xA5A5A5A5u);
    KTX_CHECK_EQ(block[1], 0x5A5A5A5Au);
    MmFreePool((void *)block, 0x74736554u);
}

static void TranslateImage(void)
{
    const char *sections[] = {__text_start, __rodata_start};
    KTX_CHECK_EQ(ArchReadCr3() & 0x000FFFFFFFFFF000ull, (ULONG_PTR)KiPml4 - KERNEL_VMA);
    for (unsigned i = 0; i < KAMOS_ARRAY_SIZE(sections); i++) {
        ULONG64 va    = (ULONG_PTR)sections[i];
        ULONG64 pa    = va - KERNEL_VMA;
        WALK    alias = Walk(DIRECT_MAP_BASE + pa);
        KTX_CHECK_EQ(MmVirtualToPhysical(sections[i]), pa);
        KTX_CHECK(alias.Present && !alias.Writable && alias.NoExecute);
        KTX_CHECK_EQ(alias.Physical, pa);
    }
}

static void LiveMapping(void)
{
    PHYSICAL_ADDRESS page;
    void *va = (void *)0xFFFFA0FFFFFFF000ull; /* Last pool page, away from boot allocations. */
    KTX_REQUIRE_EQ(MmAllocatePhysicalPage(&page), STATUS_SUCCESS);
    KTX_REQUIRE_EQ(MmMapPages(va, page, 1, MM_PROT_READ | MM_PROT_WRITE), STATUS_SUCCESS);
    WALK w = Walk((ULONG_PTR)va);
    KTX_CHECK(w.Present && w.Writable && w.NoExecute);
    KTX_CHECK_EQ(w.Physical, page);
    *(volatile ULONG *)va = 0xABCD1234u;
    KTX_CHECK_EQ(*(volatile ULONG *)(DIRECT_MAP_BASE + page), 0xABCD1234u);
    KTX_REQUIRE_EQ(MmProtectPages(va, 1, MM_PROT_READ), STATUS_SUCCESS);
    w = Walk((ULONG_PTR)va);
    KTX_CHECK(w.Present && !w.Writable && w.NoExecute);
    KTX_REQUIRE_EQ(MmUnmapPages(va, 1), STATUS_SUCCESS);
    KTX_CHECK(!Walk((ULONG_PTR)va).Present);
    MmFreePhysicalPage(page);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
}

#define LIVE_FAULT_VA 0xFFFFA0FFFFFFE000ull /* Previous pool page, distinct from live_mapping. */

static ULONG64 FaultLabel(void (*Fn)(void))
{
    return (ULONG64)(uintptr_t)Fn;
}

static void LiveFaultCleanup(BOOLEAN Mapped, BOOLEAN Allocated, PHYSICAL_ADDRESS Page)
{
    KiTestFixupClear();
    if (Mapped) {
        (void)MmUnmapPages((void *)(uintptr_t)LIVE_FAULT_VA, 1);
    }
    if (Allocated) {
        MmFreePhysicalPage(Page);
    }
}

static void LiveFaults(void)
{
    PHYSICAL_ADDRESS page   = 0;
    void            *va     = (void *)(uintptr_t)LIVE_FAULT_VA;
    BOOLEAN          mapped = false;
    ULONG            before;
    WALK             w;

    if (MmAllocatePhysicalPage(&page) != STATUS_SUCCESS) {
        KTX_CHECK(false);
        return;
    }
    if (MmMapPages(va, page, 1, MM_PROT_READ | MM_PROT_WRITE) != STATUS_SUCCESS) {
        LiveFaultCleanup(false, true, page);
        KTX_CHECK(false);
        return;
    }
    mapped                = true;
    *(volatile ULONG *)va = 0xA5A5A5A5u; /* prime the writable mapping */
    KTX_CHECK_EQ(*(volatile ULONG *)(DIRECT_MAP_BASE + page), 0xA5A5A5A5u);
    if (MmProtectPages(va, 1, MM_PROT_READ) != STATUS_SUCCESS) {
        LiveFaultCleanup(mapped, true, page);
        KTX_CHECK(false);
        return;
    }
    w = Walk(LIVE_FAULT_VA);
    KTX_CHECK(w.Present && !w.Writable && w.NoExecute);
    KTX_CHECK_EQ(w.Physical, page);

    before = KiLastException.Count;
    KiTestFixupClear();
    if (!KiTestFixupRegister(FaultLabel(KtWriteFault), FaultLabel(KtWriteResume),
                             KI_FIXUP_CLASS_EXPECT)) {
        LiveFaultCleanup(mapped, true, page);
        KTX_CHECK(false);
        return;
    }
    KtDoWrite(LIVE_FAULT_VA);
    KiTestFixupClear();
    KTX_CHECK_EQ(KiLastException.Count, before + 1);
    KTX_CHECK_EQ(KiLastException.Vector, 14);
    KTX_CHECK_EQ(KiLastException.ErrorCode, 0x3); /* present, write */
    KTX_CHECK_EQ(KiLastException.Cr2, LIVE_FAULT_VA);
    KTX_CHECK_EQ(KiLastException.Rip, FaultLabel(KtWriteFault));
    KTX_CHECK_EQ(*(volatile ULONG *)va, 0xA5A5A5A5u); /* refused write left the data */
    KTX_CHECK_EQ(*(volatile ULONG *)va, 0xA5A5A5A5u); /* read primes the translation again */

    if (MmUnmapPages(va, 1) != STATUS_SUCCESS) {
        LiveFaultCleanup(mapped, true, page);
        KTX_CHECK(false);
        return;
    }
    mapped = false;
    KTX_CHECK(!Walk(LIVE_FAULT_VA).Present);

    before = KiLastException.Count;
    KiTestFixupClear();
    if (!KiTestFixupRegister(FaultLabel(KtReadFault), FaultLabel(KtReadResume),
                             KI_FIXUP_CLASS_EXPECT)) {
        LiveFaultCleanup(false, true, page);
        KTX_CHECK(false);
        return;
    }
    KtDoRead(LIVE_FAULT_VA);
    KiTestFixupClear();
    KTX_CHECK_EQ(KiLastException.Count, before + 1);
    KTX_CHECK_EQ(KiLastException.Vector, 14);
    KTX_CHECK_EQ(KiLastException.ErrorCode, 0x0); /* not present, read */
    KTX_CHECK_EQ(KiLastException.Cr2, LIVE_FAULT_VA);
    KTX_CHECK_EQ(KiLastException.Rip, FaultLabel(KtReadFault));
    KTX_CHECK_EQ(*(volatile ULONG *)(DIRECT_MAP_BASE + page), 0xA5A5A5A5u);
    LiveFaultCleanup(false, true, page); /* backing frame last */
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KtNoteHex("va", LIVE_FAULT_VA);
}

static void KernelStack(void)
{
    const SIZE_T reqSize   = 12289u; /* rounds up to 4 pages (16 KiB), W2-15 C5 */
    const SIZE_T pageCount = 4u;
    ULONG64      free0 = 0, active0 = 0, pt0 = 0;
    ULONG64      free1 = 0, active1 = 0, pt1 = 0;
    void        *top;
    ULONG_PTR    topVa, bottomVa, guardVa;

    MiQueryGlobalFrameCounts(&free0, &active0, &pt0);
    KTX_CHECK(MmCreateKernelStack(0) == NULL);

    top = MmCreateKernelStack(reqSize);
    KTX_REQUIRE(top != NULL);
    topVa    = (ULONG_PTR)top;
    bottomVa = topVa - (pageCount << PAGE_SHIFT);
    guardVa  = bottomVa - PAGE_SIZE;

    KTX_CHECK_EQ(topVa & 0xFu, 0);
    KTX_CHECK_EQ(topVa & (PAGE_SIZE - 1u), 0);
    KTX_CHECK(topVa >= MI_STACK_BASE && topVa <= MI_STACK_LAST);
    KTX_CHECK(guardVa >= MI_STACK_BASE && guardVa <= MI_STACK_LAST);
    KTX_CHECK(MmIsKernelStackGuard(guardVa));
    KTX_CHECK(!Walk(guardVa).Present);
    KTX_CHECK(!Walk(topVa).Present);

    for (SIZE_T i = 0; i < pageCount; i++) {
        WALK w = Walk(bottomVa + (i << PAGE_SHIFT));
        KTX_CHECK(w.Present && w.Writable && w.NoExecute);
    }
    *(volatile ULONG *)(uintptr_t)bottomVa     = 0x53544B31u;
    *(volatile ULONG *)(uintptr_t)(topVa - 4u) = 0x53544B32u;
    KTX_CHECK_EQ(*(volatile ULONG *)(uintptr_t)bottomVa, 0x53544B31u);
    KTX_CHECK_EQ(*(volatile ULONG *)(uintptr_t)(topVa - 4u), 0x53544B32u);

    MmDeleteKernelStack(top, reqSize);
    KTX_CHECK(!MmIsKernelStackGuard(guardVa));
    KTX_CHECK(!Walk(guardVa).Present);
    for (SIZE_T i = 0; i < pageCount; i++) {
        KTX_CHECK(!Walk(bottomVa + (i << PAGE_SHIFT)).Present);
    }

    MiQueryGlobalFrameCounts(&free1, &active1, &pt1);
    KTX_CHECK_EQ(free1, free0);
    KTX_CHECK_EQ(active1, active0);
    KTX_CHECK_EQ(pt1, pt0);
    KtNoteHex("top", topVa);
}

void KtScenarioStackGuard(void)
{
    const SIZE_T size = 16384u;
    void        *top  = MmCreateKernelStack(size);
    ULONG_PTR    guardVa;

    if (top == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0, 0, 0, 0);
        return;
    }
    guardVa = (ULONG_PTR)top - size - PAGE_SIZE;
    kprintf("scenario stack-guard: writing to guard 0x%016lx\n", (unsigned long)guardVa);
    *(volatile ULONG *)(uintptr_t)guardVa = 0x5741434Bu;
    KtScenarioFellThrough("stack-guard");
}

extern char MiUserCopySmapLoad[];
extern char MiUserCopySmapStore[];
extern char MiUserCopyNoSmapLoad[];
extern char MiUserCopyNoSmapStore[];

/* 512 GiB (PML4[1]): outside the 4 GiB boot identity map, so all 4 levels receive U/S=1. */
#define USER_COPY_VA 0x0000008000000000ull
#define RFLAGS_AC    (1ull << 18)

static void UserCopy(void)
{
    PHYSICAL_ADDRESS page  = 0;
    BOOLEAN          smap  = (ArchReadCr4() & CR4_SMAP) != 0;
    ULONG64          expLd = (ULONG64)(uintptr_t)(smap ? MiUserCopySmapLoad : MiUserCopyNoSmapLoad);
    ULONG64 expSt  = (ULONG64)(uintptr_t)(smap ? MiUserCopySmapStore : MiUserCopyNoSmapStore);
    ULONG   before = KiLastException.Count;
    UCHAR   src[64];
    UCHAR   dst[64];
    UCHAR  *direct;

    for (unsigned i = 0; i < sizeof src; i++) {
        src[i] = (UCHAR)(0xA5u ^ i);
        dst[i] = 0;
    }

    /* Length 0 and rejected ranges must not fault. */
    KTX_CHECK_EQ(MmCopyFromUser(dst, NULL, 0), STATUS_SUCCESS);
    KTX_CHECK_EQ(MmCopyToUser(NULL, src, 0), STATUS_SUCCESS);
    KTX_CHECK_EQ(MmCopyFromUser(NULL, (const void *)(uintptr_t)USER_COPY_VA, 1),
                 STATUS_INVALID_PARAMETER);
    KTX_CHECK_EQ(MmCopyToUser((void *)(uintptr_t)USER_COPY_VA, NULL, 1), STATUS_INVALID_PARAMETER);
    KTX_CHECK_EQ(MmCopyFromUser(dst, NULL, 1), STATUS_ACCESS_VIOLATION);
    KTX_CHECK_EQ(MmCopyFromUser(dst, (const void *)(uintptr_t)0xFFFFu, 1), STATUS_ACCESS_VIOLATION);
    KTX_CHECK_EQ(MmCopyFromUser(dst, (const void *)(uintptr_t)0x7FFFFFFF0000ull, 1),
                 STATUS_ACCESS_VIOLATION);
    KTX_CHECK_EQ(MmCopyFromUser(dst, (const void *)(uintptr_t)DIRECT_MAP_BASE, 1),
                 STATUS_ACCESS_VIOLATION);
    KTX_CHECK_EQ(MmCopyToUser((void *)(uintptr_t)DIRECT_MAP_BASE, src, 1), STATUS_ACCESS_VIOLATION);
    KTX_CHECK_EQ(MmCopyFromUser(dst, (const void *)(uintptr_t)0xFFFFFFFFFFFFF000ull, 0x2000),
                 STATUS_ACCESS_VIOLATION);
    KTX_CHECK_EQ(KiLastException.Count, before);

    /* Mapped user-range copy (exercises SMAP stac/clac on max). */
    KTX_REQUIRE_EQ(MmAllocatePhysicalPage(&page), STATUS_SUCCESS);
    direct = (UCHAR *)(uintptr_t)(DIRECT_MAP_BASE + page);
    for (unsigned i = 0; i < sizeof dst; i++) {
        direct[i] = (UCHAR)(0x4Bu ^ i);
    }
    KTX_REQUIRE_EQ(MmMapPages((void *)(uintptr_t)USER_COPY_VA, page, 1,
                              MM_PROT_READ | MM_PROT_WRITE | MM_PROT_USER),
                   STATUS_SUCCESS);

    KTX_CHECK_EQ(MmCopyFromUser(dst, (const void *)(uintptr_t)USER_COPY_VA, sizeof dst),
                 STATUS_SUCCESS);
    KTX_CHECK_EQ(ArchReadRflags() & RFLAGS_AC, 0);
    for (unsigned i = 0; i < sizeof dst; i++) {
        KTX_CHECK_EQ(dst[i], (UCHAR)(0x4Bu ^ i));
    }

    KTX_CHECK_EQ(MmCopyToUser((void *)(uintptr_t)USER_COPY_VA, src, sizeof src), STATUS_SUCCESS);
    KTX_CHECK_EQ(ArchReadRflags() & RFLAGS_AC, 0);
    for (unsigned i = 0; i < sizeof src; i++) {
        KTX_CHECK_EQ(direct[i], src[i]);
    }

    KTX_REQUIRE_EQ(MmUnmapPages((void *)(uintptr_t)USER_COPY_VA, 1), STATUS_SUCCESS);
    MmFreePhysicalPage(page);
    KTX_CHECK(!Walk(USER_COPY_VA).Present);

    /* Unmapped copy must fault on the exact .kfixup instruction, resume, and clear AC. */
    before = KiLastException.Count;
    KTX_CHECK_EQ(MmCopyFromUser(dst, (const void *)(uintptr_t)USER_COPY_VA, 16),
                 STATUS_ACCESS_VIOLATION);
    KTX_CHECK_EQ(ArchReadRflags() & RFLAGS_AC, 0);
    KTX_CHECK_EQ(KiLastException.Count, before + 1);
    KTX_CHECK_EQ(KiLastException.Vector, 14);
    KTX_CHECK_EQ(KiLastException.Resumed, 1);
    KTX_CHECK_EQ(KiLastException.Cr2, USER_COPY_VA);
    KTX_CHECK_EQ(KiLastException.Rip, expLd);

    before = KiLastException.Count;
    KTX_CHECK_EQ(MmCopyToUser((void *)(uintptr_t)USER_COPY_VA, src, 16), STATUS_ACCESS_VIOLATION);
    KTX_CHECK_EQ(ArchReadRflags() & RFLAGS_AC, 0);
    KTX_CHECK_EQ(KiLastException.Count, before + 1);
    KTX_CHECK_EQ(KiLastException.Vector, 14);
    KTX_CHECK_EQ(KiLastException.Resumed, 1);
    KTX_CHECK_EQ(KiLastException.Cr2, USER_COPY_VA);
    KTX_CHECK_EQ(KiLastException.Rip, expSt);

    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KtNoteU64("smap", smap ? 1 : 0);
}

static void PoolDispatch(void)
{
    /* C3: prime class 0 (64 B) at PASSIVE_LEVEL first.
     * C7: 2048 B > MM_POOL_SMALL_MAX (984 B) always calls Provider.GetPages directly;
     *     900 B targets class 4 (1024 B slab), unused by earlier tests, forcing slab growth. */
    const ULONG tag  = 0x37313257u; /* 'W217' */
    void       *seed = MmAllocatePool(NonPagedPool, 16, tag);
    KIRQL       oldIrql;
    UCHAR      *small;
    UCHAR      *slabGrow;
    UCHAR      *large;
    ULONG64     largeVa;
    WALK        w;

    KTX_REQUIRE(seed != NULL);
    MmFreePool(seed, tag);

    KeRaiseIrql(DISPATCH_LEVEL, &oldIrql);
    KTX_CHECK_EQ(KeGetCurrentIrql(), DISPATCH_LEVEL);

    /* 1. Primed small-class allocation at DISPATCH_LEVEL. */
    small = MmAllocatePool(NonPagedPool, 16, tag);
    KTX_CHECK(small != NULL);
    if (small != NULL) {
        small[0]  = 0x5Au;
        small[15] = 0xA5u;
        KTX_CHECK_EQ(small[0], 0x5Au);
        KTX_CHECK_EQ(small[15], 0xA5u);
        MmFreePool(small, tag);
    }

    /* 2. Small-class slab growth at DISPATCH_LEVEL (class 4, 900 B payload). */
    slabGrow = MmAllocatePool(NonPagedPool, 900, tag);
    KTX_CHECK(slabGrow != NULL);
    if (slabGrow != NULL) {
        ULONG64 slabVa = (ULONG64)(uintptr_t)slabGrow;
        w              = Walk(slabVa);
        KTX_CHECK(slabVa >= MI_POOL_BASE && slabVa <= MI_POOL_LAST);
        KTX_CHECK(w.Present && w.Writable && w.NoExecute);
        slabGrow[0]   = 0x33u;
        slabGrow[899] = 0xCCu;
        KTX_CHECK_EQ(slabGrow[0], 0x33u);
        KTX_CHECK_EQ(slabGrow[899], 0xCCu);
        MmFreePool(slabGrow, tag);
    }

    /* 3. Large allocation (2048 B > 984 B) forces provider growth and unmap at DISPATCH_LEVEL. */
    large = MmAllocatePool(NonPagedPool, 2048, tag);
    KTX_CHECK(large != NULL);
    if (large != NULL) {
        largeVa = (ULONG64)(uintptr_t)large;
        w       = Walk(largeVa);
        KTX_CHECK(largeVa >= MI_POOL_BASE && largeVa <= MI_POOL_LAST);
        KTX_CHECK(w.Present && w.Writable && w.NoExecute);
        for (unsigned i = 0; i < 2048; i++) {
            large[i] = (UCHAR)(0x71u ^ (i & 0xFFu));
        }
        for (unsigned i = 0; i < 2048; i++) {
            KTX_CHECK_EQ(large[i], (UCHAR)(0x71u ^ (i & 0xFFu)));
        }
        MmFreePool(large, tag);
        KTX_CHECK(!Walk(largeVa).Present);
    }

    KTX_CHECK_EQ(KeGetCurrentIrql(), DISPATCH_LEVEL);
    KeLowerIrql(oldIrql);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
}

void KtScenarioPoolPagedDispatch(void)
{
    KIRQL oldIrql;

    KeRaiseIrql(DISPATCH_LEVEL, &oldIrql);
    kprintf("scenario pool-paged-dispatch: PagedPool at DISPATCH_LEVEL\n");
    (void)MmAllocatePool(PagedPool, 64, 0x50444750u /* 'PGDP' */);
    KeLowerIrql(oldIrql);
    KtScenarioFellThrough("pool-paged-dispatch");
}

static void MutexPoolRank(void)
{
    /*
     * RFC-0003: holding a rank-30 user-space KMUTEX (LOCK_RANK_ADDRESS_SPACE) at PASSIVE_LEVEL
     * while forcing large-block NonPagedPool growth and release (2048 B > MM_POOL_SMALL_MAX =
     * 984 B) exercises KernelSpace.Lock (rank 40), Pool (rank 60), and FrameDb (rank 70) with
     * strictly ascending ranks and zero lock-rank violation.
     */
    const ULONG tag = 0x33304652u; /* 'RF03' */
    KMUTEX      spaceLock;
    UCHAR      *block;
    LONG64      zero = 0;
    NTSTATUS    st;

    KTX_REQUIRE_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KeInitializeMutex(&spaceLock, LOCK_RANK_ADDRESS_SPACE);
    KeAcquireMutex(&spaceLock);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);

    block = MmAllocatePool(NonPagedPool, 2048, tag);
    KTX_CHECK(block != NULL);
    if (block != NULL) {
        ULONG64 va = (ULONG64)(uintptr_t)block;
        WALK    w  = Walk(va);

        KTX_CHECK(va >= MI_POOL_BASE && va <= MI_POOL_LAST);
        KTX_CHECK(w.Present && w.Writable && w.NoExecute);
        for (unsigned i = 0; i < 2048; i++) {
            block[i] = (UCHAR)(0xC3u ^ (i & 0xFFu));
        }
        for (unsigned i = 0; i < 2048; i++) {
            KTX_CHECK_EQ(block[i], (UCHAR)(0xC3u ^ (i & 0xFFu)));
        }
        MmFreePool(block, tag);
        KTX_CHECK(!Walk(va).Present);
    }

    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KeReleaseMutex(&spaceLock);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);

    /* Confirm the mutex was cleanly released without touching private KMUTEX fields. */
    st = KeWaitForSingleObject(&spaceLock, &zero);
    KTX_CHECK_EQ(st, STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        KeReleaseMutex(&spaceLock);
    }
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
}

const KTX_CASE KtMmCases[] = {
    {"mm", "frame_roundtrip", FrameRoundtrip},
    {"mm", "direct_map", DirectMapWalk},
    {"mm", "pool_tag", PoolTag},
    {"mm", "translate_image", TranslateImage},
    {"mm", "live_mapping", LiveMapping},
    {"mm", "live_faults", LiveFaults},
    {"mm", "kernel_stack", KernelStack},
    {"mm", "user_copy", UserCopy},
    {"mm", "pool_dispatch", PoolDispatch},
    {"mm", "mutex_pool_rank", MutexPoolRank},
};
const size_t KtMmCaseCount = KAMOS_ARRAY_SIZE(KtMmCases);

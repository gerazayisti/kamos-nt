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

#define DIRECT_MAP_BASE 0xFFFF800000000000ull
#define KERNEL_VMA      0xFFFFFFFF80000000ull

extern char __kernel_phys_start[];
extern char __kernel_phys_end[];
extern char __text_start[];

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
            w.Physical = (e & 0x000FFFFFFFFFF000ull) | (Va & ((1ull << shift) - 1ull));
            w.Present  = true;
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
    ULONG *block = MmAllocatePool(NonPagedPool, 64, 0x74736554u); /* 'Test' */

    KTX_REQUIRE(block != NULL);
    block[0] = 0xA5A5A5A5u;
    block[1] = 0x5A5A5A5Au;
    KTX_CHECK_EQ(block[0], 0xA5A5A5A5u);
    KTX_CHECK_EQ(block[1], 0x5A5A5A5Au);
    MmFreePool(block, 0x74736554u);
}

static void TranslateImage(void)
{
    ULONG64          va = (ULONG64)(uintptr_t)__text_start;
    PHYSICAL_ADDRESS pa = MmVirtualToPhysical((const void *)(ULONG_PTR)va);
    WALK             w  = Walk(va);

    KTX_CHECK(w.Present);
    KTX_CHECK_EQ(pa, w.Physical & ~0xFFFull);
}

const KTX_CASE KtMmCases[] = {
    {"mm", "frame_roundtrip", FrameRoundtrip},
    {"mm", "direct_map", DirectMapWalk},
    {"mm", "pool_tag", PoolTag},
    {"mm", "translate_image", TranslateImage},
};
const size_t KtMmCaseCount = KAMOS_ARRAY_SIZE(KtMmCases);

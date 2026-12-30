/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Kernel stacks with an unmapped guard page below (ADR-0005, W2-15). Owner: A04.
 *
 * Each active slot occupies MI_STACK_SLOT_PAGES (1 MiB) inside [MI_STACK_BASE, MI_STACK_LAST]:
 *   - page 0:             unmapped bottom guard page (faulting address for overflow detection)
 *   - pages 1..Pages:     zeroed Active frames mapped read/write, no-execute (W^X)
 *   - pages Pages+1..255: unmapped gap (at least one page, so two stacks never touch)
 *
 * Size is rounded up to whole pages; Size == 0 and Sizes rounding above MI_STACK_MAX_PAGES are
 * rejected with NULL. Delete takes the same Size argument and rounds it the same way.
 */
#include "mm_internal.h"

static SIZE_T MiStackRoundPages(SIZE_T Size)
{
    SIZE_T pages;

    if (Size == 0 || Size > ~(SIZE_T)0 - (PAGE_SIZE - 1u)) {
        return 0;
    }
    pages = (Size + (PAGE_SIZE - 1u)) >> PAGE_SHIFT;
    if (pages == 0 || pages > MI_STACK_MAX_PAGES) {
        return 0;
    }
    return pages;
}

static void MiStackTeardownRange(MM_CONTEXT *Mm, ULONG_PTR BottomVa, SIZE_T Pages)
{
    for (SIZE_T i = 0; i < Pages; i++) {
        ULONG_PTR        va = BottomVa + (i << PAGE_SHIFT);
        PHYSICAL_ADDRESS pa = 0;
        NTSTATUS         st = MiTranslate(&Mm->KernelSpace, va, &pa, NULL);
        if (!NT_SUCCESS(st)) {
            MI_STOP(MM_STOP_TABLE_CORRUPT, va, i, 2);
        }
        st = MiUnmapPages(&Mm->KernelSpace, va, 1);
        if (!NT_SUCCESS(st)) {
            MI_STOP(MM_STOP_TABLE_CORRUPT, va, i, 3);
        }
        (void)MiDereferenceFrame(Mm->Frames, pa & ~(PHYSICAL_ADDRESS)(PAGE_SIZE - 1u),
                                 MmFrameActive);
    }
}

void *MiCreateKernelStack(MM_CONTEXT *Mm, SIZE_T Size)
{
    SIZE_T           pages;
    ULONG            slotIdx = MI_MAX_KERNEL_STACKS;
    MM_STACK_SLOT   *slot;
    ULONG_PTR        guardVa;
    ULONG_PTR        bottomVa;
    ULONG_PTR        topVa;
    PHYSICAL_ADDRESS existingPa = 0;

    if (Mm == NULL || Mm->Hw == NULL || Mm->Frames == NULL) {
        MI_STOP(MM_STOP_SPACE_BAD, (ULONG_PTR)Mm, Size, 0);
        return NULL;
    }
    ASSERT(Mm->Hw->GetCurrentIrql(Mm->Hw->Context) == PASSIVE_LEVEL);
    if (Mm->Hw->GetCurrentIrql(Mm->Hw->Context) != PASSIVE_LEVEL) {
        return NULL;
    }
    pages = MiStackRoundPages(Size);
    if (pages == 0) {
        return NULL;
    }
    for (ULONG i = 0; i < MI_MAX_KERNEL_STACKS; i++) {
        if (Mm->Stacks[i].InUse == 0) {
            slotIdx = i;
            break;
        }
    }
    if (slotIdx == MI_MAX_KERNEL_STACKS) {
        return NULL;
    }

    guardVa  = (ULONG_PTR)(MI_STACK_BASE + (ULONG64)slotIdx * MI_STACK_SLOT_SIZE);
    bottomVa = guardVa + PAGE_SIZE;
    topVa    = bottomVa + ((ULONG_PTR)pages << PAGE_SHIFT);

    /* Ensure the guard page and trailing gap page are unmapped before building the stack. */
    if (NT_SUCCESS(MiTranslate(&Mm->KernelSpace, guardVa, &existingPa, NULL)) ||
        NT_SUCCESS(MiTranslate(&Mm->KernelSpace, topVa, &existingPa, NULL))) {
        return NULL;
    }

    for (SIZE_T i = 0; i < pages; i++) {
        PHYSICAL_ADDRESS frame = 0;
        NTSTATUS         st    = MiAllocateFrame(Mm->Frames, MmFrameActive, true, &frame);
        if (!NT_SUCCESS(st)) {
            MiStackTeardownRange(Mm, bottomVa, i);
            return NULL;
        }
        st = MiMapPages(&Mm->KernelSpace, bottomVa + (i << PAGE_SHIFT), frame, 1,
                        MM_PROT_READ | MM_PROT_WRITE);
        if (!NT_SUCCESS(st)) {
            (void)MiDereferenceFrame(Mm->Frames, frame, MmFrameActive);
            MiStackTeardownRange(Mm, bottomVa, i);
            return NULL;
        }
    }

    slot          = &Mm->Stacks[slotIdx];
    slot->GuardVa = guardVa;
    slot->Top     = topVa;
    slot->Pages   = pages;
    __atomic_store_n(&slot->InUse, 1u, __ATOMIC_RELEASE);
    return (void *)topVa;
}

void MiDeleteKernelStack(MM_CONTEXT *Mm, void *StackTop, SIZE_T Size)
{
    SIZE_T         pages;
    ULONG_PTR      topVa = (ULONG_PTR)StackTop;
    ULONG_PTR      bottomVa;
    MM_STACK_SLOT *slot = NULL;

    if (Mm == NULL || Mm->Hw == NULL || Mm->Frames == NULL) {
        MI_STOP(MM_STOP_SPACE_BAD, topVa, Size, 1);
        return;
    }
    if (StackTop == NULL && Size == 0) {
        return;
    }
    ASSERT(Mm->Hw->GetCurrentIrql(Mm->Hw->Context) == PASSIVE_LEVEL);
    if (Mm->Hw->GetCurrentIrql(Mm->Hw->Context) != PASSIVE_LEVEL) {
        MI_STOP(MM_STOP_SPACE_BAD, topVa, Size, 2);
        return;
    }
    pages = MiStackRoundPages(Size);
    if (StackTop == NULL || pages == 0) {
        MI_STOP(MM_STOP_SPACE_BAD, topVa, Size, 3);
        return;
    }
    for (ULONG i = 0; i < MI_MAX_KERNEL_STACKS; i++) {
        if (Mm->Stacks[i].InUse != 0 && Mm->Stacks[i].Top == topVa) {
            slot = &Mm->Stacks[i];
            break;
        }
    }
    if (slot == NULL || slot->Pages != pages) {
        MI_STOP(MM_STOP_SPACE_BAD, topVa, Size, slot != NULL ? slot->Pages : 0);
        return;
    }

    bottomVa = topVa - (pages << PAGE_SHIFT);
    __atomic_store_n(&slot->InUse, 0u, __ATOMIC_RELEASE);
    MiStackTeardownRange(Mm, bottomVa, pages);
    slot->GuardVa = 0;
    slot->Top     = 0;
    slot->Pages   = 0;
}

/* Lock-free lookup safe from the page-fault handler at DEVICE_LEVEL with IF clear. */
BOOLEAN MiIsKernelStackGuard(const MM_CONTEXT *Mm, ULONG64 Address)
{
    ULONG_PTR pageVa;

    if (Mm == NULL || Address < MI_STACK_BASE || Address > MI_STACK_LAST) {
        return false;
    }
    pageVa = (ULONG_PTR)(Address & ~(ULONG64)(PAGE_SIZE - 1u));
    for (ULONG i = 0; i < MI_MAX_KERNEL_STACKS; i++) {
        if (__atomic_load_n(&Mm->Stacks[i].InUse, __ATOMIC_ACQUIRE) != 0 &&
            Mm->Stacks[i].GuardVa == pageVa) {
            return true;
        }
    }
    return false;
}

/* Walks Pfn[] directly so tests do not rely on StateCount[] or stack bookkeeping (W2-15 C4). */
void MiCountFramesWalk(const MM_FRAME_DB *Db, ULONG64 *Free, ULONG64 *Active, ULONG64 *PageTable)
{
    ULONG64 nFree   = 0;
    ULONG64 nActive = 0;
    ULONG64 nPt     = 0;

    if (Db == NULL || Db->Hw == NULL || Db->Pfn == NULL) {
        MI_STOP(MM_STOP_SPACE_BAD, (ULONG_PTR)Db, 0, 4);
        return;
    }
    Db->Hw->AcquireLock(Db->Hw->Context, LOCK_RANK_FRAME_DB, &Db->Lock);
    for (ULONG64 i = 0; i < Db->FrameCount; i++) {
        switch (Db->Pfn[i].State) {
        case MmFrameFree:
            nFree++;
            break;
        case MmFrameActive:
            nActive++;
            break;
        case MmFramePageTable:
            nPt++;
            break;
        default:
            break;
        }
    }
    Db->Hw->ReleaseLock(Db->Hw->Context, LOCK_RANK_FRAME_DB, &Db->Lock);
    if (Free != NULL) {
        *Free = nFree;
    }
    if (Active != NULL) {
        *Active = nActive;
    }
    if (PageTable != NULL) {
        *PageTable = nPt;
    }
}

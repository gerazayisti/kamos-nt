/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Object Manager handle tables. Owner: A06.
 *
 * Fixed-capacity table (256 slots; slot 0 reserved, 255 usable handles) protected by a rank-10
 * KMUTEX (PASSIVE_LEVEL only). Handles encode a 20-bit slot index and a 42-bit monotonic non-zero
 * generation counter, always a multiple of 4 (bits 1:0 == 00).
 *
 * Rank-10 locks are never held across CloseProcedure, DeleteProcedure, or ObiDereferenceObject.
 * Operations locking two tables acquire the lower address first (C3).
 */
#include "ob_internal.h"

void *memset(void *Dest, int Value, size_t Count);

static ULONG64 ObiNextGen(ULONG64 Gen)
{
    ULONG64 next = (Gen + 1u) & OB_HANDLE_GEN_MASK;

    return next == 0u ? 1u : next;
}

static HANDLE ObiEncodeHandle(ULONG Index, ULONG64 Gen)
{
    return (((HANDLE)Gen & OB_HANDLE_GEN_MASK) << OB_HANDLE_GEN_SHIFT) |
           (((HANDLE)Index & OB_HANDLE_INDEX_MASK) << OB_HANDLE_INDEX_SHIFT);
}

static BOOLEAN ObiDecodeHandle(HANDLE Handle, ULONG *Index, ULONG64 *Gen)
{
    ULONG64 idx;
    ULONG64 gen;

    if ((Handle & OB_HANDLE_ALIGN_MASK) != 0u) {
        return false;
    }
    idx = (Handle >> OB_HANDLE_INDEX_SHIFT) & OB_HANDLE_INDEX_MASK;
    gen = (Handle >> OB_HANDLE_GEN_SHIFT) & OB_HANDLE_GEN_MASK;
    if (idx == 0u || idx >= OB_HANDLE_TABLE_CAPACITY || gen == 0u) {
        return false;
    }
    *Index = (ULONG)idx;
    *Gen   = gen;
    return true;
}

static void ObiLockTwoTables(HANDLE_TABLE *A, HANDLE_TABLE *B, HANDLE_TABLE **First,
                             HANDLE_TABLE **Second)
{
    const OB_OPS *ops = ObiGetOps();

    if (A == B) {
        ops->AcquireMutex(&A->Lock);
        *First  = A;
        *Second = NULL;
    } else if ((ULONG_PTR)A < (ULONG_PTR)B) {
        ops->AcquireMutex(&A->Lock);
        ops->AcquireMutex(&B->Lock);
        *First  = A;
        *Second = B;
    } else {
        ops->AcquireMutex(&B->Lock);
        ops->AcquireMutex(&A->Lock);
        *First  = B;
        *Second = A;
    }
}

static void ObiUnlockTwoTables(HANDLE_TABLE *First, HANDLE_TABLE *Second)
{
    const OB_OPS *ops = ObiGetOps();

    if (Second != NULL) {
        ops->ReleaseMutex(&Second->Lock);
    }
    ops->ReleaseMutex(&First->Lock);
}

static void ObiCloseObjectRef(void *Object)
{
    OB_HEADER *hdr      = ObiValidateObject(Object);
    ULONG      newCount = ObiAdjustHandleCount(hdr, -1);
    void (*closeProc)(void *, ULONG);

    if (hdr->Type == NULL || hdr->Type->Magic != OB_TYPE_MAGIC) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)hdr, 0u, 20u, 0u);
    } else {
        closeProc = hdr->Type->CloseProcedure;
        if (closeProc != NULL) {
            closeProc(Object, newCount);
        }
        ObiDereferenceObject(Object);
    }
}

NTSTATUS ObiCreateHandleTable(HANDLE_TABLE **Table)
{
    const OB_OPS *ops = ObiGetOps();
    HANDLE_TABLE *tbl;

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 10u, 0u);
    }
    if (Table == NULL) {
        return STATUS_INVALID_PARAMETER;
    }

    tbl = (HANDLE_TABLE *)ops->Alloc(sizeof(*tbl), OB_TAG_TABLE);
    if (tbl == NULL) {
        return STATUS_NO_MEMORY;
    }
    memset(tbl, 0, sizeof(*tbl));
    tbl->Magic = OB_TABLE_MAGIC;
    ops->InitMutex(&tbl->Lock, LOCK_RANK_HANDLE_TABLE);

    ObiStatAdd(&ObiStats.LiveHandleTables, 1);
    *Table = tbl;
    return STATUS_SUCCESS;
}

void ObiDestroyHandleTable(HANDLE_TABLE *Table)
{
    const OB_OPS *ops    = ObiGetOps();
    ULONG         cursor = 1u;

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 11u, 0u);
    }
    if (Table == NULL) {
        return;
    }
    if (Table->Magic != OB_TABLE_MAGIC) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Table, (ULONG_PTR)Table->Magic, 21u,
                    0u);
    }

    /* Pop one slot at a time so rank 10 is never held across CloseProcedure/DeleteProcedure. */
    while (cursor < OB_HANDLE_TABLE_CAPACITY) {
        void *obj = NULL;

        ops->AcquireMutex(&Table->Lock);
        while (cursor < OB_HANDLE_TABLE_CAPACITY) {
            OB_HANDLE_ENTRY *slot = &Table->Slots[cursor++];

            if (slot->InUse) {
                obj                 = slot->Object;
                slot->InUse         = false;
                slot->Object        = NULL;
                slot->GrantedAccess = 0u;
                slot->Attributes    = 0u;
                slot->Gen           = ObiNextGen(slot->Gen);
                break;
            }
        }
        ops->ReleaseMutex(&Table->Lock);

        if (obj != NULL) {
            ObiCloseObjectRef(obj);
        }
    }

    Table->Magic = 0u;
    ObiStatAdd(&ObiStats.LiveHandleTables, -1);
    ops->Free(Table, OB_TAG_TABLE);
}

NTSTATUS ObiInsertHandle(HANDLE_TABLE *Table, void *Object, ACCESS_MASK GrantedAccess,
                         ULONG Attributes, HANDLE *Handle)
{
    const OB_OPS *ops = ObiGetOps();
    OB_HEADER    *hdr;
    ULONG         slotIdx = 0u;
    ULONG64       gen;

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 12u, 0u);
    }
    if (Table == NULL || Handle == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (Table->Magic != OB_TABLE_MAGIC) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Table, (ULONG_PTR)Table->Magic, 22u,
                    0u);
    }
    hdr = ObiValidateObject(Object);
    if (hdr->Type == NULL || hdr->Type->Magic != OB_TYPE_MAGIC) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)hdr, 0u, 23u, 0u);
    }
    if ((Attributes & ~OB_HANDLE_INHERIT) != 0u) {
        return STATUS_INVALID_PARAMETER;
    }
    /* C3: reject generic bits explicitly even if ValidAccessMask includes them. */
    if ((GrantedAccess & OB_GENERIC_RIGHTS_MASK) != 0u) {
        return STATUS_INVALID_PARAMETER;
    }
    if ((GrantedAccess & ~hdr->Type->ValidAccessMask) != 0u) {
        return STATUS_INVALID_PARAMETER;
    }

    ops->AcquireMutex(&Table->Lock);
    for (ULONG i = 1u; i < OB_HANDLE_TABLE_CAPACITY; i++) {
        if (!Table->Slots[i].InUse) {
            slotIdx = i;
            break;
        }
    }
    if (slotIdx == 0u) {
        ops->ReleaseMutex(&Table->Lock);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    gen                                 = ObiNextGen(Table->Slots[slotIdx].Gen);
    Table->Slots[slotIdx].Object        = Object;
    Table->Slots[slotIdx].GrantedAccess = GrantedAccess;
    Table->Slots[slotIdx].Attributes    = Attributes;
    Table->Slots[slotIdx].Gen           = gen;
    Table->Slots[slotIdx].InUse         = true;

    ObiReferenceObject(Object);
    (void)ObiAdjustHandleCount(hdr, 1);
    ops->ReleaseMutex(&Table->Lock);

    *Handle = ObiEncodeHandle(slotIdx, gen);
    return STATUS_SUCCESS;
}

NTSTATUS ObiReferenceObjectByHandle(HANDLE_TABLE *Table, HANDLE Handle, ACCESS_MASK DesiredAccess,
                                    OBJECT_TYPE *Type, void **Object)
{
    const OB_OPS    *ops = ObiGetOps();
    ULONG            idx;
    ULONG64          gen;
    OB_HANDLE_ENTRY *slot;
    OB_HEADER       *hdr;
    void            *obj;

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 13u, 0u);
    }
    if (Table == NULL || Object == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (Table->Magic != OB_TABLE_MAGIC) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Table, (ULONG_PTR)Table->Magic, 24u,
                    0u);
    }
    if (!ObiDecodeHandle(Handle, &idx, &gen)) {
        return STATUS_INVALID_HANDLE;
    }

    ops->AcquireMutex(&Table->Lock);
    slot = &Table->Slots[idx];
    if (!slot->InUse || slot->Gen != gen) {
        ops->ReleaseMutex(&Table->Lock);
        return STATUS_INVALID_HANDLE;
    }
    hdr = ObiValidateObject(slot->Object);
    if (Type != NULL && hdr->Type != Type) {
        ops->ReleaseMutex(&Table->Lock);
        return STATUS_INVALID_HANDLE;
    }
    if ((DesiredAccess & ~slot->GrantedAccess) != 0u) {
        ops->ReleaseMutex(&Table->Lock);
        return STATUS_ACCESS_DENIED;
    }

    obj = slot->Object;
    ObiReferenceObject(obj);
    ops->ReleaseMutex(&Table->Lock);

    *Object = obj;
    return STATUS_SUCCESS;
}

NTSTATUS ObiCloseHandle(HANDLE_TABLE *Table, HANDLE Handle)
{
    const OB_OPS    *ops = ObiGetOps();
    ULONG            idx;
    ULONG64          gen;
    OB_HANDLE_ENTRY *slot;
    void            *obj;

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 14u, 0u);
    }
    if (Table == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (Table->Magic != OB_TABLE_MAGIC) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Table, (ULONG_PTR)Table->Magic, 25u,
                    0u);
    }
    if (!ObiDecodeHandle(Handle, &idx, &gen)) {
        return STATUS_INVALID_HANDLE;
    }

    ops->AcquireMutex(&Table->Lock);
    slot = &Table->Slots[idx];
    if (!slot->InUse || slot->Gen != gen) {
        ops->ReleaseMutex(&Table->Lock);
        return STATUS_INVALID_HANDLE;
    }

    obj                 = slot->Object;
    slot->InUse         = false;
    slot->Object        = NULL;
    slot->GrantedAccess = 0u;
    slot->Attributes    = 0u;
    slot->Gen           = ObiNextGen(slot->Gen);
    ops->ReleaseMutex(&Table->Lock);

    ObiCloseObjectRef(obj);
    return STATUS_SUCCESS;
}

NTSTATUS ObiDuplicateHandle(HANDLE_TABLE *Source, HANDLE SourceHandle, HANDLE_TABLE *Target,
                            ACCESS_MASK DesiredAccess, HANDLE *TargetHandle)
{
    const OB_OPS    *ops = ObiGetOps();
    ULONG            srcIdx;
    ULONG64          srcGen;
    ULONG            dstIdx = 0u;
    ULONG64          dstGen;
    HANDLE_TABLE    *first;
    HANDLE_TABLE    *second;
    OB_HANDLE_ENTRY *srcSlot;
    OB_HEADER       *hdr;

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 15u, 0u);
    }
    if (Source == NULL || Target == NULL || TargetHandle == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (Source->Magic != OB_TABLE_MAGIC || Target->Magic != OB_TABLE_MAGIC) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Source, (ULONG_PTR)Target, 26u, 0u);
    }
    if (!ObiDecodeHandle(SourceHandle, &srcIdx, &srcGen)) {
        return STATUS_INVALID_HANDLE;
    }

    ObiLockTwoTables(Source, Target, &first, &second);

    /* C3: validate SourceHandle before checking DesiredAccess. */
    srcSlot = &Source->Slots[srcIdx];
    if (!srcSlot->InUse || srcSlot->Gen != srcGen) {
        ObiUnlockTwoTables(first, second);
        return STATUS_INVALID_HANDLE;
    }
    if ((DesiredAccess & ~srcSlot->GrantedAccess) != 0u) {
        ObiUnlockTwoTables(first, second);
        return STATUS_ACCESS_DENIED;
    }

    for (ULONG i = 1u; i < OB_HANDLE_TABLE_CAPACITY; i++) {
        if (!Target->Slots[i].InUse) {
            dstIdx = i;
            break;
        }
    }
    if (dstIdx == 0u) {
        ObiUnlockTwoTables(first, second);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    hdr                                 = ObiValidateObject(srcSlot->Object);
    dstGen                              = ObiNextGen(Target->Slots[dstIdx].Gen);
    Target->Slots[dstIdx].Object        = srcSlot->Object;
    Target->Slots[dstIdx].GrantedAccess = DesiredAccess;
    Target->Slots[dstIdx].Attributes    = 0u;
    Target->Slots[dstIdx].Gen           = dstGen;
    Target->Slots[dstIdx].InUse         = true;

    ObiReferenceObject(srcSlot->Object);
    (void)ObiAdjustHandleCount(hdr, 1);
    ObiUnlockTwoTables(first, second);

    *TargetHandle = ObiEncodeHandle(dstIdx, dstGen);
    return STATUS_SUCCESS;
}

NTSTATUS ObiInheritHandles(HANDLE_TABLE *Source, HANDLE_TABLE *Target)
{
    const OB_OPS *ops = ObiGetOps();
    HANDLE_TABLE *first;
    HANDLE_TABLE *second;

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 16u, 0u);
    }
    if (Source == NULL || Target == NULL || Source == Target) {
        return STATUS_INVALID_PARAMETER;
    }
    if (Source->Magic != OB_TABLE_MAGIC || Target->Magic != OB_TABLE_MAGIC) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Source, (ULONG_PTR)Target, 27u, 0u);
    }

    ObiLockTwoTables(Source, Target, &first, &second);

    for (ULONG i = 1u; i < OB_HANDLE_TABLE_CAPACITY; i++) {
        if (Target->Slots[i].InUse) {
            ObiUnlockTwoTables(first, second);
            return STATUS_INVALID_PARAMETER;
        }
    }

    for (ULONG i = 1u; i < OB_HANDLE_TABLE_CAPACITY; i++) {
        OB_HANDLE_ENTRY *srcSlot = &Source->Slots[i];

        if (srcSlot->InUse && (srcSlot->Attributes & OB_HANDLE_INHERIT) != 0u) {
            OB_HEADER *hdr = ObiValidateObject(srcSlot->Object);

            Target->Slots[i] = *srcSlot;
            ObiReferenceObject(srcSlot->Object);
            (void)ObiAdjustHandleCount(hdr, 1);
        }
    }

    ObiUnlockTwoTables(first, second);
    return STATUS_SUCCESS;
}

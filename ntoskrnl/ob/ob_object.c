/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Object Manager core: object types, headers, reference counting, and deferred deletion.
 * Owner: A06.
 *
 * Important lock-order rule (W3-A06-objects-review.md C5):
 *   Never call ObDereferenceObject while holding any lock of rank >= 50 (LOCK_RANK_DISPATCHER),
 *   because a final dereference above PASSIVE_LEVEL queues the embedded KWORK_ITEM through
 *   KeQueueWorkItem, which acquires KiDispatcherLock (rank 50).
 */
#include "ob_internal.h"

void *memset(void *Dest, int Value, size_t Count);
void *memcpy(void *Dest, const void *Source, size_t Count);

static const OB_OPS *ObiOps;
OB_STATS             ObiStats;

void ObiSetOps(const OB_OPS *Ops)
{
    ObiOps = Ops;
}

const OB_OPS *ObiGetOps(void)
{
    return ObiOps;
}

void ObiQueryStats(OB_STATS *Out)
{
    if (Out == NULL) {
        return;
    }
    Out->LiveTypes            = __atomic_load_n(&ObiStats.LiveTypes, __ATOMIC_ACQUIRE);
    Out->LiveObjects          = __atomic_load_n(&ObiStats.LiveObjects, __ATOMIC_ACQUIRE);
    Out->LiveHandleTables     = __atomic_load_n(&ObiStats.LiveHandleTables, __ATOMIC_ACQUIRE);
    Out->LiveNamespaceEntries = __atomic_load_n(&ObiStats.LiveNamespaceEntries, __ATOMIC_ACQUIRE);
    Out->DeferredQueued       = __atomic_load_n(&ObiStats.DeferredQueued, __ATOMIC_ACQUIRE);
    Out->DeferredCompleted    = __atomic_load_n(&ObiStats.DeferredCompleted, __ATOMIC_ACQUIRE);
}

static void ObiDestroyObject(OB_HEADER *Header)
{
    const OB_OPS *ops = ObiGetOps();
    void (*del)(void *);
    void *body;

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 0u, 0u);
    }
    if (Header == NULL || Header->Magic != OB_HEADER_MAGIC) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Header, 0u, 1u, 0u);
    } else if (Header->Type == NULL || Header->Type->Magic != OB_TYPE_MAGIC) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Header, 0u, 2u, 0u);
    } else {
        del  = Header->Type->DeleteProcedure;
        body = (void *)(Header + 1);
        if (del != NULL) {
            del(body);
        }

        Header->Magic = 0u;
        Header->Type  = NULL;
        ObiStatAdd(&ObiStats.LiveObjects, -1);
        ops->Free(Header, OB_TAG_HEADER);
    }
}

static void ObiDeferredDeleteWorker(KWORK_ITEM *Item, void *Context)
{
    const OB_OPS *ops = ObiGetOps();
    OB_HEADER    *hdr = (OB_HEADER *)Context;

    (void)Item;

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 1u, 0u);
    }
    if (hdr == NULL || hdr->Magic != OB_HEADER_MAGIC) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)hdr, 0u, 3u, 0u);
    }

    ObiStatAdd(&ObiStats.DeferredCompleted, 1);
    ObiDestroyObject(hdr);
}

NTSTATUS ObiCreateObjectType(const OBJECT_TYPE_INITIALIZER *Init, OBJECT_TYPE **Type)
{
    const OB_OPS *ops = ObiGetOps();
    OBJECT_TYPE  *type;
    SIZE_T        nameLen = 0u;

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 2u, 0u);
    }
    if (Init == NULL || Init->Name == NULL || Type == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    while (nameLen < OB_TYPE_NAME_MAX && Init->Name[nameLen] != '\0') {
        nameLen++;
    }
    if (nameLen == 0u || nameLen >= OB_TYPE_NAME_MAX) {
        return STATUS_INVALID_PARAMETER;
    }

    type = (OBJECT_TYPE *)ops->Alloc(sizeof(*type), OB_TAG_TYPE);
    if (type == NULL) {
        return STATUS_NO_MEMORY;
    }
    memset(type, 0, sizeof(*type));
    type->Magic = OB_TYPE_MAGIC;
    memcpy(type->Name, Init->Name, nameLen);
    type->Name[nameLen]   = '\0';
    type->ValidAccessMask = Init->ValidAccessMask;
    type->GenericMapping  = Init->GenericMapping;
    type->DeleteProcedure = Init->DeleteProcedure;
    type->CloseProcedure  = Init->CloseProcedure;

    ObiStatAdd(&ObiStats.LiveTypes, 1);
    *Type = type;
    return STATUS_SUCCESS;
}

void ObiDestroyObjectType(OBJECT_TYPE *Type)
{
    const OB_OPS *ops = ObiGetOps();

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 3u, 0u);
    }
    if (Type == NULL) {
        return;
    }
    if (Type->Magic != OB_TYPE_MAGIC) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Type, (ULONG_PTR)Type->Magic, 4u, 0u);
    }

    Type->Magic = 0u;
    ObiStatAdd(&ObiStats.LiveTypes, -1);
    ops->Free(Type, OB_TAG_TYPE);
}

NTSTATUS ObiCreateObject(OBJECT_TYPE *Type, SIZE_T BodySize, const SECURITY_DESCRIPTOR *Descriptor,
                         void **Object)
{
    const OB_OPS *ops = ObiGetOps();
    OB_HEADER    *hdr;
    SIZE_T        totalSize;

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 4u, 0u);
    }
    if (Type == NULL || Type->Magic != OB_TYPE_MAGIC || Object == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    /* C4: SECURITY_DESCRIPTOR is opaque with no size parameter; never dereference it. */
    if (Descriptor != NULL) {
        return STATUS_NOT_IMPLEMENTED;
    }
    if (BodySize > OB_MAX_BODY_SIZE || BodySize > ((SIZE_T)-1) - sizeof(*hdr)) {
        return STATUS_INVALID_PARAMETER;
    }

    totalSize = sizeof(*hdr) + BodySize;
    hdr       = (OB_HEADER *)ops->Alloc(totalSize, OB_TAG_HEADER);
    if (hdr == NULL) {
        return STATUS_NO_MEMORY;
    }
    memset(hdr, 0, sizeof(*hdr));
    if (BodySize > 0u) {
        memset((void *)(hdr + 1), 0, BodySize);
    }

    hdr->Magic       = OB_HEADER_MAGIC;
    hdr->HandleCount = 0u;
    hdr->Type        = Type;
    hdr->RefCount    = 1;
    hdr->BodySize    = BodySize;
    ops->InitWorkItem(&hdr->WorkItem, ObiDeferredDeleteWorker, hdr);

    ObiStatAdd(&ObiStats.LiveObjects, 1);
    *Object = (void *)(hdr + 1);
    return STATUS_SUCCESS;
}

OB_HEADER *ObiValidateObject(void *Object)
{
    OB_HEADER *hdr;

    if (Object == NULL) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, 0u, 0u, 5u, 0u);
    } else {
        hdr = ((OB_HEADER *)Object) - 1;
        if (hdr->Magic != OB_HEADER_MAGIC) {
            ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)hdr, (ULONG_PTR)hdr->Magic, 6u, 0u);
        }
        return hdr;
    }
}

void ObiReferenceObject(void *Object)
{
    const OB_OPS *ops = ObiGetOps();
    KIRQL         irql;
    OB_HEADER    *hdr;
    LONG64        prev;

    irql = ops->GetIrql();
    if (irql > DISPATCH_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)irql, DISPATCH_LEVEL, 0u, 0u);
    }
    hdr  = ObiValidateObject(Object);
    prev = __atomic_fetch_add(&hdr->RefCount, 1, __ATOMIC_ACQ_REL);
    if (prev <= 0 || prev == INT64_MAX) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)hdr, (ULONG_PTR)prev, 7u, 0u);
    }
}

void ObiDereferenceObject(void *Object)
{
    const OB_OPS *ops = ObiGetOps();
    KIRQL         irql;
    OB_HEADER    *hdr;
    LONG64        prev;

    irql = ops->GetIrql();
    if (irql > DISPATCH_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)irql, DISPATCH_LEVEL, 1u, 0u);
    }
    hdr  = ObiValidateObject(Object);
    prev = __atomic_fetch_sub(&hdr->RefCount, 1, __ATOMIC_ACQ_REL);
    if (prev <= 0) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)hdr, (ULONG_PTR)prev, 8u, 0u);
    }
    if (prev != 1) {
        return;
    }

    if (irql == PASSIVE_LEVEL) {
        ObiDestroyObject(hdr);
        return;
    }

    ObiStatAdd(&ObiStats.DeferredQueued, 1);
    if (!ops->QueueWorkItem(&hdr->WorkItem)) {
        ObiStatAdd(&ObiStats.DeferredQueued, -1);
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)hdr, (ULONG_PTR)irql, 9u, 0u);
    }
}

ULONG ObiAdjustHandleCount(OB_HEADER *Header, LONG Delta)
{
    ULONG prev;

    if (Delta == 1) {
        prev = __atomic_fetch_add(&Header->HandleCount, 1u, __ATOMIC_ACQ_REL);
        if (prev == UINT32_MAX) {
            ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Header, (ULONG_PTR)prev, 10u, 0u);
        }
        return prev + 1u;
    }
    if (Delta == -1) {
        prev = __atomic_fetch_sub(&Header->HandleCount, 1u, __ATOMIC_ACQ_REL);
        if (prev == 0u) {
            ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Header, (ULONG_PTR)prev, 11u, 0u);
        }
        return prev - 1u;
    }
    ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)Header, (ULONG_PTR)Delta, 12u, 0u);
}

/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Object Manager namespace. Owner: A06.
 *
 * Protected by a single KMUTEX at LOCK_RANK_NAMESPACE (rank 20), PASSIVE_LEVEL only.
 * Case folding is ASCII-only ('A'..'Z' -> 'a'..'z') for Phase 5 Slice 1 per W3-A06-waiver.md (C6);
 * non-ASCII UTF-16 code units are compared verbatim, and the original UTF-16 buffer is stored
 * verbatim (case-preserving).
 *
 * Rank 20 is never held across ObiInsertHandle, CloseProcedure, or DeleteProcedure.
 */
#include "ob_internal.h"

void *memcpy(void *Dest, const void *Source, size_t Count);

typedef struct _OB_NS_ENTRY {
    struct _OB_NS_ENTRY *Next;
    void                *Object;
    USHORT               NameBytes;
    USHORT               Reserved;
} OB_NS_ENTRY;

static KMUTEX       ObiNsLock;
static OB_NS_ENTRY *ObiNsHead;
static BOOLEAN      ObiNsInitialized;

static const WCHAR *ObiEntryName(const OB_NS_ENTRY *Entry)
{
    return (const WCHAR *)(Entry + 1);
}

static WCHAR ObiFoldAscii(WCHAR Ch)
{
    if (Ch >= (WCHAR)'A' && Ch <= (WCHAR)'Z') {
        return (WCHAR)(Ch + ((WCHAR)'a' - (WCHAR)'A'));
    }
    return Ch;
}

static BOOLEAN ObiValidatePath(const UNICODE_STRING *Path)
{
    ULONG count;

    if (Path == NULL || Path->Buffer == NULL) {
        return false;
    }
    if (Path->Length == 0u || (Path->Length & 1u) != 0u) {
        return false;
    }
    if (Path->Length > Path->MaximumLength || Path->Length > OB_MAX_PATH_BYTES) {
        return false;
    }

    count = (ULONG)Path->Length / 2u;
    if (Path->Buffer[0] != (WCHAR)'\\') {
        return false;
    }
    /* Rejects trailing '\\' as well as the bare root string "\\". */
    if (Path->Buffer[count - 1u] == (WCHAR)'\\') {
        return false;
    }
    for (ULONG i = 0u; i < count; i++) {
        WCHAR ch = Path->Buffer[i];

        if (ch == 0u) {
            return false;
        }
        if (i > 0u && ch == (WCHAR)'\\' && Path->Buffer[i - 1u] == (WCHAR)'\\') {
            return false;
        }
    }
    return true;
}

static BOOLEAN ObiNamesEqual(const WCHAR *A, USHORT ABytes, const WCHAR *B, USHORT BBytes)
{
    ULONG count;

    if (ABytes != BBytes) {
        return false;
    }
    count = (ULONG)ABytes / 2u;
    for (ULONG i = 0u; i < count; i++) {
        if (ObiFoldAscii(A[i]) != ObiFoldAscii(B[i])) {
            return false;
        }
    }
    return true;
}

static OB_NS_ENTRY *ObiFindEntryLocked(const UNICODE_STRING *Path)
{
    OB_NS_ENTRY *cur = ObiNsHead;

    while (cur != NULL) {
        if (ObiNamesEqual(ObiEntryName(cur), cur->NameBytes, Path->Buffer, Path->Length)) {
            return cur;
        }
        cur = cur->Next;
    }
    return NULL;
}

void ObiInitNamespace(void)
{
    const OB_OPS *ops = ObiGetOps();

    if (ObiNsInitialized) {
        return;
    }
    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 20u, 0u);
    }
    ops->InitMutex(&ObiNsLock, LOCK_RANK_NAMESPACE);
    ObiNsHead        = NULL;
    ObiNsInitialized = true;
}

void ObiResetNamespace(void)
{
    const OB_OPS *ops = ObiGetOps();
    OB_NS_ENTRY  *list;

    if (!ObiNsInitialized) {
        return;
    }
    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 21u, 0u);
    }

    ops->AcquireMutex(&ObiNsLock);
    list      = ObiNsHead;
    ObiNsHead = NULL;
    ops->ReleaseMutex(&ObiNsLock);

    /* Free nodes and drop namespace references strictly outside rank 20. */
    while (list != NULL) {
        OB_NS_ENTRY *next = list->Next;
        void        *obj  = list->Object;

        ObiStatAdd(&ObiStats.LiveNamespaceEntries, -1);
        ops->Free(list, OB_TAG_NS);
        ObiDereferenceObject(obj);
        list = next;
    }
}

NTSTATUS ObiInsertObject(void *Object, const UNICODE_STRING *Path)
{
    const OB_OPS *ops = ObiGetOps();
    OB_HEADER    *hdr;
    OB_NS_ENTRY  *entry;
    WCHAR        *nameDst;

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 22u, 0u);
    }
    if (!ObiNsInitialized) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, 0u, 0u, 30u, 0u);
    }
    hdr = ObiValidateObject(Object);
    if (hdr->Type == NULL || hdr->Type->Magic != OB_TYPE_MAGIC) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)hdr, 0u, 31u, 0u);
    }
    if (!ObiValidatePath(Path)) {
        return STATUS_INVALID_PARAMETER;
    }

    /* Allocate and copy before acquiring rank 20 to minimize lock hold time. */
    entry = (OB_NS_ENTRY *)ops->Alloc(sizeof(*entry) + Path->Length, OB_TAG_NS);
    if (entry == NULL) {
        return STATUS_NO_MEMORY;
    }
    entry->Next      = NULL;
    entry->Object    = Object;
    entry->NameBytes = Path->Length;
    entry->Reserved  = 0u;
    nameDst          = (WCHAR *)(entry + 1);
    memcpy(nameDst, Path->Buffer, Path->Length);

    ops->AcquireMutex(&ObiNsLock);
    if (ObiFindEntryLocked(Path) != NULL) {
        ops->ReleaseMutex(&ObiNsLock);
        ops->Free(entry, OB_TAG_NS);
        return STATUS_OBJECT_NAME_COLLISION;
    }

    entry->Next = ObiNsHead;
    ObiNsHead   = entry;
    ObiReferenceObject(Object);
    ObiStatAdd(&ObiStats.LiveNamespaceEntries, 1);
    ops->ReleaseMutex(&ObiNsLock);
    return STATUS_SUCCESS;
}

NTSTATUS ObiReferenceObjectByName(const UNICODE_STRING *Path, OBJECT_TYPE *Type,
                                  ACCESS_MASK DesiredAccess, ACCESS_MASK *GrantedAccess,
                                  void **Object)
{
    const OB_OPS *ops = ObiGetOps();
    OB_NS_ENTRY  *entry;
    OB_HEADER    *hdr;
    ACCESS_MASK   granted = 0u;
    NTSTATUS      st;
    void         *obj;

    if (ops->GetIrql() != PASSIVE_LEVEL) {
        ObiBugCheck(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)ops->GetIrql(), PASSIVE_LEVEL, 23u, 0u);
    }
    if (!ObiNsInitialized) {
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, 0u, 0u, 32u, 0u);
    }
    if (Path == NULL || GrantedAccess == NULL || Object == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (Type != NULL && Type->Magic != OB_TYPE_MAGIC) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!ObiValidatePath(Path)) {
        return STATUS_INVALID_PARAMETER;
    }

    ops->AcquireMutex(&ObiNsLock);
    entry = ObiFindEntryLocked(Path);
    if (entry == NULL) {
        ops->ReleaseMutex(&ObiNsLock);
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    hdr = ObiValidateObject(entry->Object);
    if (Type != NULL && hdr->Type != Type) {
        ops->ReleaseMutex(&ObiNsLock);
        return STATUS_INVALID_PARAMETER;
    }
    if (hdr->Type == NULL || hdr->Type->Magic != OB_TYPE_MAGIC) {
        ops->ReleaseMutex(&ObiNsLock);
        ObiBugCheck(KAMOS_STOP_ASSERTION_FAILED, (ULONG_PTR)hdr, 0u, 33u, 0u);
    }

    /* C4: Descriptor is always NULL in Phase 5; SeAccessCheck remains Stubbed until Phase 7. */
    st = SeAccessCheck(NULL, SeGetCurrentToken(), DesiredAccess, &hdr->Type->GenericMapping,
                       &granted);
    if (!NT_SUCCESS(st)) {
        ops->ReleaseMutex(&ObiNsLock);
        return st;
    }

    obj = entry->Object;
    ObiReferenceObject(obj);
    ops->ReleaseMutex(&ObiNsLock);

    *GrantedAccess = granted;
    *Object        = obj;
    return STATUS_SUCCESS;
}

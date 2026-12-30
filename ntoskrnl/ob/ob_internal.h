/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Internal interface of the Object Manager. Owner: A06.
 *
 * All kernel services (allocation, mutexes, IRQL, work items, bugcheck) pass through OB_OPS so
 * that the core logic compiles and runs unmodified in host ASan/UBSan tests as well as in the
 * freestanding kernel (via ob_kernel.c).
 *
 * Lock ordering (docs/architecture/lock-order.md, W3-A06-objects-review.md C3/C5):
 *   - Handle table locks use LOCK_RANK_HANDLE_TABLE (10), PASSIVE_LEVEL only; two tables are
 *     always acquired in ascending address order.
 *   - The namespace lock uses LOCK_RANK_NAMESPACE (20), PASSIVE_LEVEL only.
 *   - Never hold rank 10 across CloseProcedure, DeleteProcedure, ObiDereferenceObject,
 *     ObiInsertObject, or ObiReferenceObjectByName.
 *   - Never hold rank 20 across ObiInsertHandle, CloseProcedure, or DeleteProcedure.
 *   - Never call ObDereferenceObject while holding any lock of rank >= 50 (LOCK_RANK_DISPATCHER),
 *     because deferred deletion at > PASSIVE_LEVEL calls KeQueueWorkItem.
 */
#ifndef KAMOS_NTOSKRNL_OB_INTERNAL_H
#define KAMOS_NTOSKRNL_OB_INTERNAL_H

#include <kamos/bugcheck.h>
#include <kamos/ke.h>
#include <kamos/ob.h>
#include <kamos/se.h>
#include <kamos/status.h>
#include <kamos/types.h>

#define OB_TAG(a, b, c, d)                                                                         \
    ((ULONG)(a) | ((ULONG)(b) << 8) | ((ULONG)(c) << 16) | ((ULONG)(d) << 24))

#define OB_TAG_TYPE   OB_TAG('O', 'B', 'T', 'Y')
#define OB_TAG_HEADER OB_TAG('O', 'B', 'H', 'D')
#define OB_TAG_TABLE  OB_TAG('O', 'B', 'T', 'B')
#define OB_TAG_NS     OB_TAG('O', 'B', 'N', 'S')

#define OB_TYPE_MAGIC   0x5954424Fu /* 'OBTY' */
#define OB_HEADER_MAGIC 0x5448424Fu /* 'OBHT' */
#define OB_TABLE_MAGIC  0x4254424Fu /* 'OBTB' */

#define OB_GENERIC_RIGHTS_MASK (GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | GENERIC_ALL)

/*
 * Handle bit layout (64 bits total, ADR-0011, W3-A06-objects-review.md C2):
 *   bits  1:0  always 00 (multiples of 4)
 *   bits 21:2  slot index (1..255; slot 0 is reserved so HANDLE 0 is always invalid)
 *   bits 63:22 42-bit monotonic non-zero generation (skips 0 on wrap)
 */
#define OB_HANDLE_ALIGN_MASK     UINT64_C(0x3)
#define OB_HANDLE_INDEX_SHIFT    2u
#define OB_HANDLE_INDEX_MASK     UINT64_C(0xFFFFF)
#define OB_HANDLE_GEN_SHIFT      22u
#define OB_HANDLE_GEN_MASK       UINT64_C(0x3FFFFFFFFFF)
#define OB_HANDLE_TABLE_CAPACITY 256u

#define OB_TYPE_NAME_MAX  64u
#define OB_MAX_PATH_BYTES 512u
#define OB_MAX_BODY_SIZE  ((SIZE_T)(16u * 1024u * 1024u))

typedef struct _OB_OPS {
    void *(*Alloc)(SIZE_T Size, ULONG Tag);
    void (*Free)(void *Ptr, ULONG Tag);
    void (*InitMutex)(KMUTEX *Mutex, ULONG Rank);
    void (*AcquireMutex)(KMUTEX *Mutex);
    void (*ReleaseMutex)(KMUTEX *Mutex);
    KIRQL (*GetIrql)(void);
    void (*InitWorkItem)(KWORK_ITEM *Item, KWORK_ROUTINE Routine, void *Context);
    BOOLEAN (*QueueWorkItem)(KWORK_ITEM *Item);
    void (*BugCheck)(KAMOS_STOP_CODE Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3, ULONG_PTR P4);
} OB_OPS;

typedef struct _OB_STATS {
    LONG64 LiveTypes;
    LONG64 LiveObjects;
    LONG64 LiveHandleTables;
    LONG64 LiveNamespaceEntries;
    LONG64 DeferredQueued;
    LONG64 DeferredCompleted;
} OB_STATS;

/* Immutable after creation via ObiCreateObjectType. */
struct _OBJECT_TYPE {
    ULONG           Magic;
    ULONG           Reserved;
    char            Name[OB_TYPE_NAME_MAX];
    ACCESS_MASK     ValidAccessMask;
    GENERIC_MAPPING GenericMapping;
    void (*DeleteProcedure)(void *Object);
    void (*CloseProcedure)(void *Object, ULONG HandleCount);
};

/*
 * Precedes every object body in memory; body pointer is (void *)(hdr + 1).
 * RefCount is updated with acquire-release atomics; HandleCount is ULONG to match
 * OBJECT_TYPE_INITIALIZER.CloseProcedure (ob.h:31, C2).
 * WorkItem is embedded so > PASSIVE_LEVEL dereference allocates nothing (C5).
 */
typedef struct _OB_HEADER {
    ULONG        Magic;
    ULONG        HandleCount;
    OBJECT_TYPE *Type;
    LONG64       RefCount;
    SIZE_T       BodySize;
    KWORK_ITEM   WorkItem;
    ULONG64      Reserved;
} OB_HEADER;

KAMOS_STATIC_ASSERT(sizeof(OB_HEADER) % 16u == 0u, "OB_HEADER must be 16-byte aligned");

typedef struct _OB_HANDLE_ENTRY {
    void       *Object;
    ACCESS_MASK GrantedAccess;
    ULONG       Attributes;
    ULONG64     Gen;
    BOOLEAN     InUse;
    UCHAR       Reserved[7];
} OB_HANDLE_ENTRY;

/* Protected by embedded Lock at LOCK_RANK_HANDLE_TABLE (rank 10), PASSIVE_LEVEL only. */
struct _HANDLE_TABLE {
    ULONG           Magic;
    ULONG           Reserved;
    KMUTEX          Lock;
    OB_HANDLE_ENTRY Slots[OB_HANDLE_TABLE_CAPACITY];
};

extern OB_STATS ObiStats;

static inline void ObiStatAdd(LONG64 *Counter, LONG64 Delta)
{
    (void)__atomic_fetch_add(Counter, Delta, __ATOMIC_ACQ_REL);
}

/* Ops seam and diagnostics. */
void          ObiSetOps(const OB_OPS *Ops);
const OB_OPS *ObiGetOps(void);
void          ObiQueryStats(OB_STATS *Out);

static inline _Noreturn void ObiBugCheck(KAMOS_STOP_CODE Code, ULONG_PTR P1, ULONG_PTR P2,
                                         ULONG_PTR P3, ULONG_PTR P4)
{
    const OB_OPS *ops = ObiGetOps();

    if (ops != NULL && ops->BugCheck != NULL) {
        ops->BugCheck(Code, P1, P2, P3, P4);
    }
    for (;;) {
    }
}

/* Object lifecycle (ob_object.c). */
NTSTATUS ObiCreateObjectType(const OBJECT_TYPE_INITIALIZER *Init, OBJECT_TYPE **Type);
void     ObiDestroyObjectType(OBJECT_TYPE *Type);
NTSTATUS ObiCreateObject(OBJECT_TYPE *Type, SIZE_T BodySize, const SECURITY_DESCRIPTOR *Descriptor,
                         void **Object);
OB_HEADER *ObiValidateObject(void *Object);
void       ObiReferenceObject(void *Object);
void       ObiDereferenceObject(void *Object);
ULONG      ObiAdjustHandleCount(OB_HEADER *Header, LONG Delta);

/* Handle tables (ob_handle.c). */
NTSTATUS ObiCreateHandleTable(HANDLE_TABLE **Table);
void     ObiDestroyHandleTable(HANDLE_TABLE *Table);
NTSTATUS ObiInheritHandles(HANDLE_TABLE *Source, HANDLE_TABLE *Target);
NTSTATUS ObiInsertHandle(HANDLE_TABLE *Table, void *Object, ACCESS_MASK GrantedAccess,
                         ULONG Attributes, HANDLE *Handle);
NTSTATUS ObiReferenceObjectByHandle(HANDLE_TABLE *Table, HANDLE Handle, ACCESS_MASK DesiredAccess,
                                    OBJECT_TYPE *Type, void **Object);
NTSTATUS ObiCloseHandle(HANDLE_TABLE *Table, HANDLE Handle);
NTSTATUS ObiDuplicateHandle(HANDLE_TABLE *Source, HANDLE SourceHandle, HANDLE_TABLE *Target,
                            ACCESS_MASK DesiredAccess, HANDLE *TargetHandle);

/* Object namespace (ob_namespace.c). */
void     ObiInitNamespace(void);
void     ObiResetNamespace(void);
NTSTATUS ObiInsertObject(void *Object, const UNICODE_STRING *Path);
NTSTATUS ObiReferenceObjectByName(const UNICODE_STRING *Path, OBJECT_TYPE *Type,
                                  ACCESS_MASK DesiredAccess, ACCESS_MASK *GrantedAccess,
                                  void **Object);

#endif /* KAMOS_NTOSKRNL_OB_INTERNAL_H */

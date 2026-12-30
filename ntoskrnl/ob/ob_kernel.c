/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Kernel binding for the Object Manager (sdk/include/kamos/ob.h). Owner: A06.
 *
 * Supplies the production OB_OPS backed by MmAllocatePool(NonPagedPool, ...), Ke*Mutex,
 * KeGetCurrentIrql, Ke*WorkItem, and KeBugCheckEx, and exposes all 13 public Ob* functions.
 */
#include <kamos/bugcheck.h>
#include <kamos/ke.h>
#include <kamos/mm.h>

#include "ob_internal.h"

static void *ObKernelAlloc(SIZE_T Size, ULONG Tag)
{
    return MmAllocatePool(NonPagedPool, Size, Tag);
}

static void ObKernelFree(void *Ptr, ULONG Tag)
{
    MmFreePool(Ptr, Tag);
}

static void ObKernelInitMutex(KMUTEX *Mutex, ULONG Rank)
{
    KeInitializeMutex(Mutex, Rank);
}

static void ObKernelAcquireMutex(KMUTEX *Mutex)
{
    KeAcquireMutex(Mutex);
}

static void ObKernelReleaseMutex(KMUTEX *Mutex)
{
    KeReleaseMutex(Mutex);
}

static KIRQL ObKernelGetIrql(void)
{
    return KeGetCurrentIrql();
}

static void ObKernelInitWorkItem(KWORK_ITEM *Item, KWORK_ROUTINE Routine, void *Context)
{
    KeInitializeWorkItem(Item, Routine, Context);
}

static BOOLEAN ObKernelQueueWorkItem(KWORK_ITEM *Item)
{
    return KeQueueWorkItem(Item);
}

static void ObKernelBugCheck(KAMOS_STOP_CODE Code, ULONG_PTR P1, ULONG_PTR P2, ULONG_PTR P3,
                             ULONG_PTR P4)
{
    KeBugCheckEx(Code, P1, P2, P3, P4);
}

static const OB_OPS ObKernelOps = {
    .Alloc         = ObKernelAlloc,
    .Free          = ObKernelFree,
    .InitMutex     = ObKernelInitMutex,
    .AcquireMutex  = ObKernelAcquireMutex,
    .ReleaseMutex  = ObKernelReleaseMutex,
    .GetIrql       = ObKernelGetIrql,
    .InitWorkItem  = ObKernelInitWorkItem,
    .QueueWorkItem = ObKernelQueueWorkItem,
    .BugCheck      = ObKernelBugCheck,
};

static ULONG ObInitialized;

/* Idempotent early init expected to run first at PASSIVE_LEVEL before concurrent OB use. */
static void ObEnsureInit(void)
{
    if (__atomic_load_n(&ObInitialized, __ATOMIC_ACQUIRE) != 0u) {
        return;
    }
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
        KeBugCheckEx(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)KeGetCurrentIrql(), PASSIVE_LEVEL, 0u,
                     0u);
    }
    ObiSetOps(&ObKernelOps);
    ObiInitNamespace();
    __atomic_store_n(&ObInitialized, 1u, __ATOMIC_RELEASE);
}

NTSTATUS ObCreateObjectType(const OBJECT_TYPE_INITIALIZER *Init, OBJECT_TYPE **Type)
{
    ObEnsureInit();
    return ObiCreateObjectType(Init, Type);
}

NTSTATUS ObCreateObject(OBJECT_TYPE *Type, SIZE_T BodySize, const SECURITY_DESCRIPTOR *Descriptor,
                        void **Object)
{
    ObEnsureInit();
    return ObiCreateObject(Type, BodySize, Descriptor, Object);
}

NTSTATUS ObInsertObject(void *Object, const UNICODE_STRING *Path)
{
    ObEnsureInit();
    return ObiInsertObject(Object, Path);
}

void ObReferenceObject(void *Object)
{
    ObEnsureInit();
    ObiReferenceObject(Object);
}

void ObDereferenceObject(void *Object)
{
    ObEnsureInit();
    ObiDereferenceObject(Object);
}

NTSTATUS ObCreateHandleTable(HANDLE_TABLE **Table)
{
    ObEnsureInit();
    return ObiCreateHandleTable(Table);
}

void ObDestroyHandleTable(HANDLE_TABLE *Table)
{
    ObEnsureInit();
    ObiDestroyHandleTable(Table);
}

NTSTATUS ObInheritHandles(HANDLE_TABLE *Source, HANDLE_TABLE *Target)
{
    ObEnsureInit();
    return ObiInheritHandles(Source, Target);
}

NTSTATUS ObInsertHandle(HANDLE_TABLE *Table, void *Object, ACCESS_MASK GrantedAccess,
                        ULONG Attributes, HANDLE *Handle)
{
    ObEnsureInit();
    return ObiInsertHandle(Table, Object, GrantedAccess, Attributes, Handle);
}

NTSTATUS ObReferenceObjectByHandle(HANDLE_TABLE *Table, HANDLE Handle, ACCESS_MASK DesiredAccess,
                                   OBJECT_TYPE *Type, void **Object)
{
    ObEnsureInit();
    return ObiReferenceObjectByHandle(Table, Handle, DesiredAccess, Type, Object);
}

NTSTATUS ObCloseHandle(HANDLE_TABLE *Table, HANDLE Handle)
{
    ObEnsureInit();
    return ObiCloseHandle(Table, Handle);
}

NTSTATUS ObDuplicateHandle(HANDLE_TABLE *Source, HANDLE SourceHandle, HANDLE_TABLE *Target,
                           ACCESS_MASK DesiredAccess, HANDLE *TargetHandle)
{
    ObEnsureInit();
    return ObiDuplicateHandle(Source, SourceHandle, Target, DesiredAccess, TargetHandle);
}

NTSTATUS ObReferenceObjectByName(const UNICODE_STRING *Path, OBJECT_TYPE *Type,
                                 ACCESS_MASK DesiredAccess, ACCESS_MASK *GrantedAccess,
                                 void **Object)
{
    ObEnsureInit();
    return ObiReferenceObjectByName(Path, Type, DesiredAccess, GrantedAccess, Object);
}

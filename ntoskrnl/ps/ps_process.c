/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Process and user thread lifecycle (W3-A07 Slice 3).
 * Owner: A07.
 *
 * Implements the public sdk/include/kamos/ps.h contract using the pure Slice 1 ELF64
 * validator (PsElfParseImage), A04 address spaces/frames, A06 handle tables, and A05
 * threads/events. All operations except PsGetCurrentProcess, PsGetCurrentThread, and
 * PspUserFaultMark require PASSIVE_LEVEL.
 */
#include "ps_kernel.h"

static ULONG   PspNextProcessId;
static ULONG   PspNextThreadId;
static BOOLEAN PspFaultHooksRegistered;

static void PspCopyProcessName(char Dst[PS_PROCESS_NAME_MAX], const UNICODE_STRING *Name)
{
    SIZE_T count = 0u;

    memset(Dst, 0, PS_PROCESS_NAME_MAX);
    if (Name == NULL || Name->Buffer == NULL || Name->Length == 0u) {
        return;
    }
    count = (SIZE_T)(Name->Length / sizeof(WCHAR));
    if (count > PS_PROCESS_NAME_MAX - 1u) {
        count = PS_PROCESS_NAME_MAX - 1u;
    }
    for (SIZE_T i = 0u; i < count; i++) {
        WCHAR ch = Name->Buffer[i];
        Dst[i]   = (ch >= 0x20u && ch <= 0x7Eu) ? (char)ch : '?';
    }
    Dst[count] = '\0';
}

static void PspReleaseProcessPages(EPROCESS *Process)
{
    for (ULONG r = 0u; r < Process->RegionCount; r++) {
        PS_USER_REGION *reg = &Process->Regions[r];

        if (Process->AddressSpace != NULL) {
            for (SIZE_T p = 0u; p < reg->MappedCount; p++) {
                ULONG64  va = reg->PageBase + ((ULONG64)p << PAGE_SHIFT);
                NTSTATUS st = MmUnmapPagesInSpace(Process->AddressSpace, (void *)(uintptr_t)va, 1u);
                ASSERT(NT_SUCCESS(st));
                (void)st;
            }
        }
        reg->MappedCount = 0u;

        if (reg->Phys != NULL) {
            for (SIZE_T p = 0u; p < reg->AllocCount; p++) {
                MmFreePhysicalPage(reg->Phys[p]);
            }
            MmFreePool(reg->Phys, PS_TAG_PAGES);
            reg->Phys = NULL;
        }
        reg->AllocCount = 0u;
        reg->PageBase   = 0u;
        reg->PageCount  = 0u;
    }
    Process->RegionCount = 0u;
}

static BOOLEAN PspSegmentOverlapsStack(const PS_ELF_SEGMENT *Seg)
{
    ULONG64 segLast   = Seg->PageBase + ((ULONG64)(Seg->PageCount - 1u) << PAGE_SHIFT);
    ULONG64 stackLast = PS_USER_STACK_TOP - PAGE_SIZE;

    return Seg->PageBase <= stackLast && PS_USER_STACK_GUARD <= segLast;
}

static NTSTATUS PspLoadSegment(EPROCESS *Process, const UCHAR *ImageBytes,
                               const PS_ELF_SEGMENT *Seg)
{
    PS_USER_REGION *reg         = NULL;
    ULONG64         fileStartVa = Seg->Vaddr;
    ULONG64         fileEndVa   = Seg->Vaddr + Seg->FileSize;

    if (Process->RegionCount >= PS_MAX_USER_REGIONS || Seg->PageCount == 0u ||
        Seg->PageCount > (SIZE_MAX / sizeof(PHYSICAL_ADDRESS))) {
        return STATUS_NO_MEMORY;
    }

    reg              = &Process->Regions[Process->RegionCount++];
    reg->PageBase    = Seg->PageBase;
    reg->PageCount   = Seg->PageCount;
    reg->AllocCount  = 0u;
    reg->MappedCount = 0u;
    reg->Phys =
        MmAllocatePool(NonPagedPool, Seg->PageCount * sizeof(PHYSICAL_ADDRESS), PS_TAG_PAGES);
    if (reg->Phys == NULL) {
        return STATUS_NO_MEMORY;
    }

    for (SIZE_T p = 0u; p < Seg->PageCount; p++) {
        PHYSICAL_ADDRESS phys    = 0u;
        void            *kva     = NULL;
        ULONG64          pageVa  = Seg->PageBase + ((ULONG64)p << PAGE_SHIFT);
        ULONG64          pageEnd = pageVa + PAGE_SIZE;
        NTSTATUS         st      = MmAllocatePhysicalPage(&phys);

        if (!NT_SUCCESS(st)) {
            return st;
        }
        kva = MmPhysicalToVirtual(phys);
        if (kva == NULL) {
            MmFreePhysicalPage(phys);
            return STATUS_NO_MEMORY;
        }
        reg->Phys[p]    = phys;
        reg->AllocCount = p + 1u;

        /* Zero the entire frame first so .bss tails and sub-page gaps never leak kernel bytes. */
        memset(kva, 0, PAGE_SIZE);
        if (Seg->FileSize > 0u && pageVa < fileEndVa && pageEnd > fileStartVa) {
            ULONG64 copyStart = (pageVa > fileStartVa) ? pageVa : fileStartVa;
            ULONG64 copyEnd   = (pageEnd < fileEndVa) ? pageEnd : fileEndVa;
            SIZE_T  dstOff    = (SIZE_T)(copyStart - pageVa);
            SIZE_T  srcOff    = (SIZE_T)(Seg->FileOffset + (copyStart - fileStartVa));
            SIZE_T  copyLen   = (SIZE_T)(copyEnd - copyStart);
            memcpy((UCHAR *)kva + dstOff, ImageBytes + srcOff, copyLen);
        }

        /* Map one frame at a time because individual page allocations need not be contiguous. */
        st = MmMapPagesInSpace(Process->AddressSpace, (void *)(uintptr_t)pageVa, phys, 1u,
                               Seg->Prot);
        if (!NT_SUCCESS(st)) {
            return st;
        }
        reg->MappedCount = p + 1u;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS PspMapUserStack(EPROCESS *Process)
{
    PS_USER_REGION *reg  = NULL;
    const ULONG     prot = MM_PROT_READ | MM_PROT_WRITE | MM_PROT_USER;

    if (Process->RegionCount >= PS_MAX_USER_REGIONS) {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    reg              = &Process->Regions[Process->RegionCount++];
    reg->PageBase    = PS_USER_STACK_BASE;
    reg->PageCount   = PS_USER_STACK_PAGES;
    reg->AllocCount  = 0u;
    reg->MappedCount = 0u;
    reg->Phys =
        MmAllocatePool(NonPagedPool, PS_USER_STACK_PAGES * sizeof(PHYSICAL_ADDRESS), PS_TAG_PAGES);
    if (reg->Phys == NULL) {
        return STATUS_NO_MEMORY;
    }

    for (SIZE_T p = 0u; p < PS_USER_STACK_PAGES; p++) {
        PHYSICAL_ADDRESS phys   = 0u;
        void            *kva    = NULL;
        ULONG64          pageVa = PS_USER_STACK_BASE + ((ULONG64)p << PAGE_SHIFT);
        NTSTATUS         st     = MmAllocatePhysicalPage(&phys);

        if (!NT_SUCCESS(st)) {
            return st;
        }
        kva = MmPhysicalToVirtual(phys);
        if (kva == NULL) {
            MmFreePhysicalPage(phys);
            return STATUS_NO_MEMORY;
        }
        reg->Phys[p]    = phys;
        reg->AllocCount = p + 1u;
        memset(kva, 0, PAGE_SIZE);

        /* PS_USER_STACK_GUARD directly below PS_USER_STACK_BASE remains unmapped. */
        st = MmMapPagesInSpace(Process->AddressSpace, (void *)(uintptr_t)pageVa, phys, 1u, prot);
        if (!NT_SUCCESS(st)) {
            return st;
        }
        reg->MappedCount = p + 1u;
    }
    return STATUS_SUCCESS;
}

static void PspUserThreadStart(void *Context)
{
    ETHREAD *ethread = (ETHREAD *)Context;

    if (ethread == NULL || ethread->Magic != PS_ETHREAD_MAGIC || ethread->Process == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0xA700u, (ULONG_PTR)ethread, 0u, 0u);
        for (;;) {
            __asm__ volatile("cli; hlt");
        }
    }
    PspEnterUserMode(ethread->UserEntryRip, ethread->UserStackTop);
}

NTSTATUS PsCreateProcessFromImage(const void *Image, SIZE_T ImageSize, const UNICODE_STRING *Name,
                                  EPROCESS **Process)
{
    PS_ELF_IMAGE elf;
    EPROCESS    *proc    = NULL;
    ETHREAD     *ethread = NULL;
    KTHREAD     *kthread = NULL;
    NTSTATUS     st      = STATUS_SUCCESS;

    if (Process != NULL) {
        *Process = NULL;
    }
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (KeGetCurrentIrql() != PASSIVE_LEVEL || Image == NULL || ImageSize == 0u ||
        Process == NULL) {
        return STATUS_INVALID_PARAMETER;
    }

    st = PsElfParseImage(Image, ImageSize, &elf);
    if (!NT_SUCCESS(st)) {
        return st;
    }
    for (ULONG i = 0u; i < elf.SegmentCount; i++) {
        if (PspSegmentOverlapsStack(&elf.Segments[i])) {
            return STATUS_INVALID_IMAGE_FORMAT;
        }
    }

    proc = MmAllocatePool(NonPagedPool, sizeof(*proc), PS_TAG_EPROCESS);
    if (proc == NULL) {
        return STATUS_NO_MEMORY;
    }
    memset(proc, 0, sizeof(*proc));

    ethread = MmAllocatePool(NonPagedPool, sizeof(*ethread), PS_TAG_ETHREAD);
    if (ethread == NULL) {
        MmFreePool(proc, PS_TAG_EPROCESS);
        return STATUS_NO_MEMORY;
    }
    memset(ethread, 0, sizeof(*ethread));

    proc->Magic     = PS_EPROCESS_MAGIC;
    proc->ProcessId = __atomic_fetch_add(&PspNextProcessId, 1u, __ATOMIC_RELAXED) + 1u;
    PspCopyProcessName(proc->Name, Name);
    KeInitializeEvent(&proc->ExitEvent, NotificationEvent, false);

    ethread->Magic        = PS_ETHREAD_MAGIC;
    ethread->ThreadId     = __atomic_fetch_add(&PspNextThreadId, 1u, __ATOMIC_RELAXED) + 1u;
    ethread->Process      = proc;
    ethread->UserEntryRip = elf.EntryRip;
    ethread->UserStackTop = PS_USER_STACK_TOP;
    proc->MainThread      = ethread;

    st = MmCreateAddressSpace(&proc->AddressSpace);
    if (!NT_SUCCESS(st)) {
        goto fail;
    }
    st = ObCreateHandleTable(&proc->HandleTable);
    if (!NT_SUCCESS(st)) {
        goto fail;
    }

    for (ULONG i = 0u; i < elf.SegmentCount; i++) {
        st = PspLoadSegment(proc, (const UCHAR *)Image, &elf.Segments[i]);
        if (!NT_SUCCESS(st)) {
            goto fail;
        }
    }
    st = PspMapUserStack(proc);
    if (!NT_SUCCESS(st)) {
        goto fail;
    }

    if (!__atomic_load_n(&PspFaultHooksRegistered, __ATOMIC_ACQUIRE)) {
        KiRegisterUserFaultHooks(PspUserFaultMark, PspUserFaultFinish);
        __atomic_store_n(&PspFaultHooksRegistered, true, __ATOMIC_RELEASE);
    }

    st = KeCreateThreadWithContext(PspUserThreadStart, ethread, KE_PRIORITY_DEFAULT, ethread,
                                   proc->AddressSpace, &kthread);
    if (!NT_SUCCESS(st)) {
        goto fail;
    }
    __atomic_store_n(&ethread->KThread, kthread, __ATOMIC_RELEASE);
    *Process = proc;
    return STATUS_SUCCESS;

fail:
    PspReleaseProcessPages(proc);
    if (proc->HandleTable != NULL) {
        ObDestroyHandleTable(proc->HandleTable);
        proc->HandleTable = NULL;
    }
    if (proc->AddressSpace != NULL) {
        MmDestroyAddressSpace(proc->AddressSpace);
        proc->AddressSpace = NULL;
    }
    MmFreePool(ethread, PS_TAG_ETHREAD);
    MmFreePool(proc, PS_TAG_EPROCESS);
    return st;
}

ETHREAD *PsGetCurrentThread(void)
{
    void *ctx = KeGetThreadContext(KeGetCurrentThread());

    if (ctx == NULL) {
        return NULL;
    }
    return (ETHREAD *)ctx;
}

EPROCESS *PsGetCurrentProcess(void)
{
    ETHREAD *thread = PsGetCurrentThread();

    if (thread == NULL) {
        return NULL;
    }
    return thread->Process;
}

NTSTATUS PsTerminateProcess(EPROCESS *Process, NTSTATUS ExitStatus)
{
    if (Process == NULL || Process->Magic != PS_EPROCESS_MAGIC) {
        return STATUS_INVALID_PARAMETER;
    }
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
        return STATUS_INVALID_PARAMETER;
    }

    if (PsGetCurrentProcess() == Process) {
        HANDLE_TABLE  *ht    = NULL;
        ADDRESS_SPACE *space = NULL;

        Process->ExitStatus = ExitStatus;
        __atomic_store_n(&Process->Terminating, true, __ATOMIC_RELEASE);
        if (Process->MainThread != NULL) {
            __atomic_store_n(&Process->MainThread->PendingExitStatus, ExitStatus, __ATOMIC_RELEASE);
            __atomic_store_n(&Process->MainThread->PendingTerminate, true, __ATOMIC_RELEASE);
        }

        /* Leave the dying user address space before unmapping or freeing its page tables. */
        KeSetThreadAddressSpace(KeGetCurrentThread(), NULL);
        PspReleaseProcessPages(Process);

        ht = Process->HandleTable;
        if (ht != NULL) {
            Process->HandleTable = NULL;
            ObDestroyHandleTable(ht);
        }
        space = Process->AddressSpace;
        if (space != NULL) {
            Process->AddressSpace = NULL;
            MmDestroyAddressSpace(space);
        }

        __atomic_store_n(&Process->Exited, true, __ATOMIC_RELEASE);
        (void)KeSetEvent(&Process->ExitEvent);
        /* Do not touch Process or ETHREAD after waking any waiter that may call PspFreeProcess. */
        KeExitThread();
    }

    if (__atomic_load_n(&Process->Exited, __ATOMIC_ACQUIRE)) {
        return STATUS_SUCCESS;
    }
    if (Process->MainThread != NULL) {
        __atomic_store_n(&Process->MainThread->PendingExitStatus, ExitStatus, __ATOMIC_RELEASE);
        __atomic_store_n(&Process->MainThread->PendingTerminate, true, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&Process->Terminating, true, __ATOMIC_RELEASE);
    return KeWaitForSingleObject(&Process->ExitEvent, NULL);
}

_Noreturn void PspTerminateCurrentProcess(NTSTATUS ExitStatus)
{
    ETHREAD *thread = PsGetCurrentThread();

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
        KeBugCheckEx(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)KeGetCurrentIrql(), PASSIVE_LEVEL,
                     (ULONG_PTR)(ULONG)ExitStatus, 0u);
    }
    if (thread == NULL || thread->Process == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0xA701u, (ULONG_PTR)thread,
                     (ULONG_PTR)(ULONG)ExitStatus, 0u);
        for (;;) {
            __asm__ volatile("cli; hlt");
        }
    }
    (void)PsTerminateProcess(thread->Process, ExitStatus);
    for (;;) {
        __asm__ volatile("cli; hlt");
    }
}

NTSTATUS PsWaitForProcess(EPROCESS *Process, NTSTATUS *ExitStatus)
{
    NTSTATUS st = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (KeGetCurrentIrql() != PASSIVE_LEVEL || Process == NULL ||
        Process->Magic != PS_EPROCESS_MAGIC || PsGetCurrentProcess() == Process) {
        return STATUS_INVALID_PARAMETER;
    }

    st = KeWaitForSingleObject(&Process->ExitEvent, NULL);
    if (NT_SUCCESS(st) && ExitStatus != NULL) {
        *ExitStatus = Process->ExitStatus;
    }
    return st;
}

NTSTATUS PspFreeProcess(EPROCESS *Process)
{
    ETHREAD *mainThread = NULL;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (KeGetCurrentIrql() != PASSIVE_LEVEL || Process == NULL ||
        Process->Magic != PS_EPROCESS_MAGIC) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!__atomic_load_n(&Process->Exited, __ATOMIC_ACQUIRE) || Process->AddressSpace != NULL ||
        Process->HandleTable != NULL || Process->RegionCount != 0u) {
        return STATUS_INVALID_PARAMETER;
    }

    mainThread          = Process->MainThread;
    Process->MainThread = NULL;
    if (mainThread != NULL) {
        mainThread->Magic   = 0u;
        mainThread->Process = NULL;
        MmFreePool(mainThread, PS_TAG_ETHREAD);
    }
    Process->Magic = 0u;
    MmFreePool(Process, PS_TAG_EPROCESS);
    return STATUS_SUCCESS;
}

void PspUserFaultMark(ULONG Vector, NTSTATUS Status)
{
    ETHREAD *thread   = PsGetCurrentThread();
    BOOLEAN  expected = false;

    /* Runs at DEVICE_LEVEL with IF=0: lock-free state marking only (W3-A07 C7). */
    if (thread == NULL) {
        return;
    }
    if (__atomic_compare_exchange_n(&thread->PendingTerminate, &expected, true, false,
                                    __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        __atomic_store_n(&thread->PendingExitStatus, Status, __ATOMIC_RELEASE);
    }
    thread->LastFaultVector = Vector;
}

void PspUserFaultFinish(void)
{
    ETHREAD *thread = PsGetCurrentThread();

    /* Runs inside KiTrapDispatch after restoring PASSIVE_LEVEL with IF=1 (W3-A07 C7). */
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
        KeBugCheckEx(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)KeGetCurrentIrql(), PASSIVE_LEVEL, 0xA7u,
                     0u);
    }
    if (KeTestGetCurrentLockDepth() != 0u) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0xA702u, (ULONG_PTR)KeTestGetCurrentLockDepth(),
                     0u, 0u);
    }
    if (thread == NULL || thread->Process == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0xA703u, (ULONG_PTR)thread, 0u, 0u);
        for (;;) {
            __asm__ volatile("cli; hlt");
        }
    }
    PspTerminateCurrentProcess(__atomic_load_n(&thread->PendingExitStatus, __ATOMIC_ACQUIRE));
}

/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * SYSCALL MSR initialization and C-side ADR-0006 system call dispatch (W3-A07 Slice 4).
 * Owner: A07.
 *
 * Enforces ADR-0006 (amended 2026-12-30) and W3-A07 conditions C5, C6, and C8:
 *   - IA32_FMASK = 0x44700ull (TF | IF | DF | NT | AC), IA32_CSTAR = 0, EFER.SCE = 1.
 *   - Single-fetch stack arguments from Frame->Rsp + 0x28 via MmCopyFromUser.
 *   - Validate Frame->Rip within [PS_USER_FIRST, PS_USER_LAST] before sysretq or iretq;
 *     terminate with STATUS_ACCESS_VIOLATION on the kernel stack if invalid.
 *   - Sanitize Frame->Rflags before returning to ring 3.
 *   - Compile out all bring-up test syscalls and test hooks when KAMOS_KTEST == 0.
 */
#include "ps_kernel.h"

static BOOLEAN PspSyscallMsrsInitialized;

#if KAMOS_KTEST
static BOOLEAN          PspForceIret;
static PS_SYSCALL_STATS PspSyscallStats;

void PspSetSyscallTestState(BOOLEAN ForceIret, BOOLEAN ResetStats)
{
    ULONG64 flags = ArchIrqSave();

    PspForceIret = ForceIret;
    if (ResetStats) {
        memset(&PspSyscallStats, 0, sizeof(PspSyscallStats));
    }
    ArchIrqRestore(flags);
}

void PspQuerySyscallStats(PS_SYSCALL_STATS *Out)
{
    ULONG64 flags = 0u;

    if (Out == NULL) {
        return;
    }
    flags = ArchIrqSave();
    *Out  = PspSyscallStats;
    ArchIrqRestore(flags);
}
#endif /* KAMOS_KTEST */

void PspInitSyscallMsrs(void)
{
    ULONG64 efer = 0u;
    ULONG64 star = 0u;

    if (PspSyscallMsrsInitialized) {
        return;
    }

    /* Preserve LME, LMA, and NXE while enabling SYSCALL/SYSRET. */
    efer = ArchReadMsr(MSR_EFER);
    ArchWriteMsr(MSR_EFER, efer | EFER_SCE);

    star = ((ULONG64)KI_SELECTOR_UCODE32 << 48u) | ((ULONG64)KI_SELECTOR_KCODE << 32u);
    ArchWriteMsr(MSR_STAR, star);
    ArchWriteMsr(MSR_LSTAR, (ULONG64)(uintptr_t)KiSyscallEntry);
    ArchWriteMsr(MSR_CSTAR, 0ull);
    ArchWriteMsr(MSR_FMASK, PS_SYSCALL_FMASK);

    /* Kernel mode holds &KiCpuSyscallData in GS.base; swapgs flips it with user GS.base (0). */
    ArchWriteMsr(MSR_GS_BASE, (ULONG64)(uintptr_t)&KiCpuSyscallData);
    ArchWriteMsr(MSR_KERNEL_GS_BASE, 0ull);

    PspSyscallMsrsInitialized = true;
}

#if KAMOS_KTEST
static NTSTATUS PspHandleTestSyscall(const KTRAP_FRAME *Frame, const PS_SYSCALL_DESC *Desc,
                                     const ULONG64 StackArgs[4], ULONG64 *ReturnRip)
{
    NTSTATUS st = STATUS_NOT_IMPLEMENTED;

    switch (Desc->Number) {
    case KAMOS_SYS_TEST_PING: {
        ULONG64 reply = Frame->R10 ^ PS_TEST_PING_XOR;
        st            = MmCopyToUser((void *)(uintptr_t)Frame->Rdx, &reply, sizeof(reply));
        PspSyscallStats.PingCount++;
        if (NT_SUCCESS(st)) {
            PspSyscallStats.LastPingOut = reply;
        }
        return st;
    }
    case KAMOS_SYS_TEST_STACK_ARGS: {
        ULONG64 sum = Frame->R10 + Frame->Rdx + Frame->R8 + Frame->R9 + StackArgs[0] + StackArgs[1];
        PspSyscallStats.StackArgsCount++;
        PspSyscallStats.LastArgs[0]  = Frame->R10;
        PspSyscallStats.LastArgs[1]  = Frame->Rdx;
        PspSyscallStats.LastArgs[2]  = Frame->R8;
        PspSyscallStats.LastArgs[3]  = Frame->R9;
        PspSyscallStats.LastArgs[4]  = StackArgs[0];
        PspSyscallStats.LastArgs[5]  = StackArgs[1];
        PspSyscallStats.LastStackSum = sum;
        return (NTSTATUS)(ULONG)(sum & UINT64_C(0x7FFFFFFF));
    }
    case KAMOS_SYS_TEST_PROBE_READ: {
        UCHAR tmp[PS_TEST_PROBE_READ_MAX];
        if (Frame->Rdx > PS_TEST_PROBE_READ_MAX) {
            st = STATUS_INVALID_PARAMETER;
        } else {
            memset(tmp, 0, sizeof(tmp));
            st = MmCopyFromUser(tmp, (const void *)(uintptr_t)Frame->R10, (SIZE_T)Frame->Rdx);
        }
        PspSyscallStats.ProbeReadCount++;
        PspSyscallStats.LastProbeStatus = st;
        return st;
    }
    case KAMOS_SYS_DEBUG_WRITE: {
        char tmp[PS_TEST_DEBUG_WRITE_MAX + 1u];
        if (Frame->Rdx > PS_TEST_DEBUG_WRITE_MAX) {
            return STATUS_INVALID_PARAMETER;
        }
        if (Frame->Rdx > 0u) {
            st = MmCopyFromUser(tmp, (const void *)(uintptr_t)Frame->R10, (SIZE_T)Frame->Rdx);
            if (!NT_SUCCESS(st)) {
                return st;
            }
            for (SIZE_T i = 0u; i < (SIZE_T)Frame->Rdx; i++) {
                UCHAR ch = (UCHAR)tmp[i];
                if (!((ch >= 0x20u && ch <= 0x7Eu) || ch == (UCHAR)'\n')) {
                    tmp[i] = '.';
                }
            }
        }
        tmp[(SIZE_T)Frame->Rdx] = '\0';
        kprintf("%s", tmp);
        PspSyscallStats.DebugWriteCount++;
        return STATUS_SUCCESS;
    }
    case KAMOS_SYS_TEST_BAD_SYSRET_RIP:
        *ReturnRip = Frame->R10;
        PspSyscallStats.BadSysretCount++;
        return STATUS_SUCCESS;
    default:
        return STATUS_NOT_IMPLEMENTED;
    }
}
#endif /* KAMOS_KTEST */

ULONG KiSyscallDispatch(KTRAP_FRAME *Frame)
{
    PS_SYSCALL_DESC desc;
    ULONG64         stackArgs[4] = {0u, 0u, 0u, 0u};
    ETHREAD        *thread       = PsGetCurrentThread();
    NTSTATUS        st           = STATUS_SUCCESS;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {
        KeBugCheckEx(KAMOS_STOP_IRQL_VIOLATION, (ULONG_PTR)KeGetCurrentIrql(), PASSIVE_LEVEL,
                     (ULONG_PTR)Frame->Rax, (ULONG_PTR)Frame->Rip);
    }

#if KAMOS_KTEST
    PspSyscallStats.SyscallCount++;
#endif

    if (thread != NULL && __atomic_load_n(&thread->PendingTerminate, __ATOMIC_ACQUIRE)) {
        PspTerminateCurrentProcess(__atomic_load_n(&thread->PendingExitStatus, __ATOMIC_ACQUIRE));
    }

    st = PsSyscallDecode(Frame->Rax, &desc);
    if (!NT_SUCCESS(st)) {
        Frame->Rax = (ULONG64)(ULONG)st;
        goto out_check;
    }

    /* Single-fetch stack arguments (args 5+) from user stack once into kernel memory (C6). */
    if (desc.StackArgBytes > 0u) {
        if (desc.StackArgCount > KAMOS_ARRAY_SIZE(stackArgs) ||
            Frame->Rsp > UINT64_MAX - UINT64_C(0x28)) {
            Frame->Rax = (ULONG64)(ULONG)STATUS_ACCESS_VIOLATION;
            goto out_check;
        }
        st = MmCopyFromUser(stackArgs, (const void *)(uintptr_t)(Frame->Rsp + UINT64_C(0x28)),
                            desc.StackArgBytes);
        if (!NT_SUCCESS(st)) {
            Frame->Rax = (ULONG64)(ULONG)st;
            goto out_check;
        }
    }

    if (desc.Number == KAMOS_SYS_TERMINATE_PROCESS) {
        PspTerminateCurrentProcess((NTSTATUS)(ULONG)Frame->R10);
    }
#if KAMOS_KTEST
    else {
        st         = PspHandleTestSyscall(Frame, &desc, stackArgs, &Frame->Rip);
        Frame->Rax = (ULONG64)(ULONG)st;
    }
#else
    else {
        Frame->Rax = (ULONG64)(ULONG)STATUS_NOT_IMPLEMENTED;
    }
#endif

out_check:
    if (thread != NULL && __atomic_load_n(&thread->PendingTerminate, __ATOMIC_ACQUIRE)) {
        PspTerminateCurrentProcess(__atomic_load_n(&thread->PendingExitStatus, __ATOMIC_ACQUIRE));
    }

    /* C5: reject non-canonical or non-user return RIP before sysretq or iretq. */
    if (!PsSyscallValidateReturnRip(Frame->Rip)) {
#if KAMOS_KTEST
        PspSyscallStats.RejectRipCount++;
        PspSyscallStats.LastRejectedRip = Frame->Rip;
#endif
        kprintf("SYSRET reject rip=0x%016lx action=terminate_process\n", (unsigned long)Frame->Rip);
        PspTerminateCurrentProcess(STATUS_ACCESS_VIOLATION);
    }

    Frame->Rflags = PsSyscallSanitizeRflags(Frame->Rflags);

#if KAMOS_KTEST
    if (PspForceIret) {
        PspSyscallStats.ForceIretCount++;
        return 1u;
    }
#endif
    if (Frame->Cs != (KI_SELECTOR_UCODE64 | KI_RPL_USER) ||
        Frame->Ss != (KI_SELECTOR_UDATA | KI_RPL_USER)) {
        return 1u;
    }
    return 0u;
}

/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Kernel-only process lifecycle and syscall entry declarations (W3-A07 Slices 3-4).
 * Owner: A07. Not part of the public contract (sdk/include/kamos/ps.h).
 *
 * Kept separate from ps_internal.h so the pure host-tested parsers (ps_initrd.c,
 * ps_elf.c, ps_scdecode.c) remain completely free of kernel headers and inline assembly.
 */
#ifndef KAMOS_NTOSKRNL_PS_KERNEL_H
#define KAMOS_NTOSKRNL_PS_KERNEL_H

#include "../../hal/halp.h"
#include "../ke/ke_internal.h"
#include "ps_internal.h"
#include <kamos/ke.h>
#include <kamos/mm.h>
#include <kamos/ob.h>
#include <kamos/ps.h>

/* Fixed user stack layout (W3-A07 Slice 3). Guard page stays unmapped. */
#define PS_USER_STACK_GUARD UINT64_C(0x00007FFFF0000000)
#define PS_USER_STACK_BASE  UINT64_C(0x00007FFFF0001000)
#define PS_USER_STACK_PAGES 4u
#define PS_USER_STACK_TOP   UINT64_C(0x00007FFFF0005000)

KAMOS_STATIC_ASSERT(PS_USER_STACK_BASE == PS_USER_STACK_GUARD + PAGE_SIZE,
                    "PS_USER_STACK_BASE must sit directly above guard page");
KAMOS_STATIC_ASSERT(PS_USER_STACK_TOP ==
                        PS_USER_STACK_BASE + ((ULONG64)PS_USER_STACK_PAGES * PAGE_SIZE),
                    "PS_USER_STACK_TOP must match PS_USER_STACK_PAGES");
KAMOS_STATIC_ASSERT(PS_USER_STACK_GUARD >= PS_USER_FIRST &&
                        (PS_USER_STACK_TOP - 1u) <= PS_USER_LAST,
                    "User stack layout must stay inside ADR-0005 user bounds");
KAMOS_STATIC_ASSERT((PS_USER_STACK_TOP & 0xFu) == 0u, "User stack top must be 16-byte aligned");

/* Assembly contract assertions matching arch/x86_64/syscall/entry.asm and hal/halp.h. */
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, R15) == 0u, "KTRAP_FRAME.R15 offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, R14) == 8u, "KTRAP_FRAME.R14 offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, R13) == 16u, "KTRAP_FRAME.R13 offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, R12) == 24u, "KTRAP_FRAME.R12 offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, R11) == 32u, "KTRAP_FRAME.R11 offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, R10) == 40u, "KTRAP_FRAME.R10 offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, R9) == 48u, "KTRAP_FRAME.R9 offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, R8) == 56u, "KTRAP_FRAME.R8 offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, Rbp) == 64u, "KTRAP_FRAME.Rbp offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, Rdi) == 72u, "KTRAP_FRAME.Rdi offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, Rsi) == 80u, "KTRAP_FRAME.Rsi offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, Rdx) == 88u, "KTRAP_FRAME.Rdx offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, Rcx) == 96u, "KTRAP_FRAME.Rcx offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, Rbx) == 104u, "KTRAP_FRAME.Rbx offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, Rax) == 112u, "KTRAP_FRAME.Rax offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, Vector) == 120u, "KTRAP_FRAME.Vector offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, ErrorCode) == 128u, "KTRAP_FRAME.ErrorCode offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, Rip) == 136u, "KTRAP_FRAME.Rip offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, Cs) == 144u, "KTRAP_FRAME.Cs offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, Rflags) == 152u, "KTRAP_FRAME.Rflags offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, Rsp) == 160u, "KTRAP_FRAME.Rsp offset");
KAMOS_STATIC_ASSERT(offsetof(KTRAP_FRAME, Ss) == 168u, "KTRAP_FRAME.Ss offset");
KAMOS_STATIC_ASSERT(sizeof(KTRAP_FRAME) == 176u, "KTRAP_FRAME total size");

/* Pool tags (little-endian ASCII). */
#define PS_TAG_EPROCESS 0x434F5250u /* 'PROC' */
#define PS_TAG_ETHREAD  0x52485445u /* 'ETHR' */
#define PS_TAG_PAGES    0x47505350u /* 'PSPG' */

#define PS_EPROCESS_MAGIC   0x434F5250u
#define PS_ETHREAD_MAGIC    0x52485445u
#define PS_PROCESS_NAME_MAX 64u
#define PS_MAX_USER_REGIONS (PS_ELF_MAX_SEGMENTS + 1u) /* PT_LOAD segments + user stack */

/* Owned contiguous virtual range backed by individually allocated physical frames. */
typedef struct _PS_USER_REGION {
    ULONG64           PageBase;
    SIZE_T            PageCount;
    SIZE_T            AllocCount;
    SIZE_T            MappedCount;
    PHYSICAL_ADDRESS *Phys;
} PS_USER_REGION;

/*
 * Process object (Phase 6: single main thread per process).
 * Owner: A07. Lifetime: created by PsCreateProcessFromImage, torn down on exit in
 * PsTerminateProcess, freed by PspFreeProcess once Exited == true.
 * Locking: ExitEvent is protected by KiDispatcherLock; Terminating/Exited use release/acquire
 * atomics; OwnedPages/AddressSpace/HandleTable are mutated only before the thread starts and
 * by the owning thread during self-termination at PASSIVE_LEVEL.
 */
struct _EPROCESS {
    ULONG          Magic;
    ULONG          ProcessId;
    char           Name[PS_PROCESS_NAME_MAX];
    ADDRESS_SPACE *AddressSpace;
    HANDLE_TABLE  *HandleTable;
    ETHREAD       *MainThread;
    KEVENT         ExitEvent;
    NTSTATUS       ExitStatus;
    BOOLEAN        Terminating;
    BOOLEAN        Exited;
    ULONG          RegionCount;
    PS_USER_REGION Regions[PS_MAX_USER_REGIONS];
};

/*
 * Executive thread object (one per EPROCESS in Phase 6).
 * Owner: A07. Lifetime: matches owning EPROCESS; freed by PspFreeProcess.
 * Locking: PendingTerminate/PendingExitStatus use release/acquire atomics so
 * PspUserFaultMark (DEVICE_LEVEL, IF=0) and external PsTerminateProcess are lock-free.
 */
struct _ETHREAD {
    ULONG     Magic;
    ULONG     ThreadId;
    EPROCESS *Process;
    KTHREAD  *KThread;
    ULONG64   UserEntryRip;
    ULONG64   UserStackTop;
    BOOLEAN   PendingTerminate;
    NTSTATUS  PendingExitStatus;
    ULONG     LastFaultVector;
};

/* Syscall MSR setup and assembly entry/exit (ps_syscall.c, arch/x86_64/syscall/entry.asm). */
void           PspInitSyscallMsrs(void);
void           KiSyscallEntry(void);
_Noreturn void PspEnterUserMode(ULONG64 UserRip, ULONG64 UserRsp);
ULONG          KiSyscallDispatch(KTRAP_FRAME *Frame);

/* Process termination, cleanup, and ring-3 fault hooks (ps_process.c). */
_Noreturn void PspTerminateCurrentProcess(NTSTATUS ExitStatus);
NTSTATUS       PspFreeProcess(EPROCESS *Process);
void           PspUserFaultMark(ULONG Vector, NTSTATUS Status);
void           PspUserFaultFinish(void);

#if KAMOS_KTEST
#define PS_TEST_PING_XOR        UINT64_C(0xCAFEBABE12345678)
#define PS_TEST_PROBE_READ_MAX  64u
#define PS_TEST_DEBUG_WRITE_MAX 128u

typedef struct _PS_SYSCALL_STATS {
    ULONG64  SyscallCount;
    ULONG64  RejectRipCount;
    ULONG64  ForceIretCount;
    ULONG64  LastRejectedRip;
    ULONG64  PingCount;
    ULONG64  LastPingOut;
    ULONG64  StackArgsCount;
    ULONG64  LastArgs[6];
    ULONG64  LastStackSum;
    ULONG64  ProbeReadCount;
    NTSTATUS LastProbeStatus;
    ULONG64  DebugWriteCount;
    ULONG64  BadSysretCount;
} PS_SYSCALL_STATS;

void PspSetSyscallTestState(BOOLEAN ForceIret, BOOLEAN ResetStats);
void PspQuerySyscallStats(PS_SYSCALL_STATS *Out);
#endif /* KAMOS_KTEST */

#endif /* KAMOS_NTOSKRNL_PS_KERNEL_H */

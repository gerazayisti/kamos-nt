/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * In-kernel QEMU test suite for ring-3 processes, ADR-0006 SYSCALL/SYSRET, and
 * ring-3 fault containment (W3-A07 Slice 5). Owner: A07.
 *
 * Loads static ELF64 binaries from the boot-loader ustar module "initrd" and verifies:
 *   - ps abi:            ELF64 W^X bounds, .data at 0x140010000, exact 11-byte ADR-0006 stubs
 *   - ps syscall_ok:     ring-3 CPL=3, .bss zeroing, ping, 6-arg stack ABI, debug write, badptr,
 *                        nonzero upper rax, out-of-range syscall number, zero pool leaks
 *   - ps syscall_badptr: kernel, wrap-around, and unmapped user RSP for stack args 5..6 (C6)
 *   - ps sysret_canon:   non-canonical & kernel-range return RIP termination (C5) + iretq fallback
 *   - ps user_pf:        ring-3 null write #PF terminates process without stopping kernel (C7)
 *   - ps lifecycle:      two concurrent processes isolated at identical VA 0x140010000
 */

#include "../../ntoskrnl/ke/ke_internal.h"
#include "../../ntoskrnl/mm/mm_internal.h"
#include "../../ntoskrnl/ps/ps_kernel.h"
#include "ktest_internal.h"

#if KAMOS_KTEST

#define PS_TEST_REAP_TIMEOUT  UINT64_C(50000000) /* 5 s in 100 ns units */
#define PS_TEST_ISO_EXIT_A    KAMOS_STATUS(0x00000041u)
#define PS_TEST_ISO_EXIT_B    KAMOS_STATUS(0x00000042u)
#define PS_TEST_USER_STACK_LO UINT64_C(0x00007FFFF0000000)
#define PS_TEST_USER_STACK_HI UINT64_C(0x00007FFFF0005000)
#define PS_TEST_DATA_VA       UINT64_C(0x0000000140010000)
#define PS_TEST_BADRIP_NC     UINT64_C(0x0000800000000000)
#define PS_TEST_BADRIP_KERN   UINT64_C(0xFFFFFFFF80000000)
#define PS_TEST_PING_INPUT    UINT64_C(0x1122334455667788)
#define PS_TEST_NAME_CAP      32u

static ULONG64 AbsDiffU64(ULONG64 A, ULONG64 B)
{
    return A > B ? A - B : B - A;
}

static void FillAsciiUs(WCHAR *Buf, SIZE_T Cap, const char *Ascii, UNICODE_STRING *Out)
{
    SIZE_T n = 0u;

    while (n < Cap && Ascii[n] != '\0') {
        Buf[n] = (WCHAR)(UCHAR)Ascii[n];
        n++;
    }
    Out->Length        = (USHORT)(n * sizeof(WCHAR));
    Out->MaximumLength = Out->Length;
    Out->Buffer        = Buf;
}

static void SamplePool(ULONG64 *Live, ULONG64 *Bytes, ULONG64 *Large)
{
    ULONG64 slab = 0u;

    MiQueryGlobalPoolStats(Live, Bytes, &slab, Large);
    (void)slab;
}

static void CheckPoolNoLeak(ULONG64 Live0, ULONG64 Bytes0, ULONG64 Large0, ULONG64 Live1,
                            ULONG64 Bytes1, ULONG64 Large1)
{
    KTX_CHECK_EQ(Live1, Live0);
    KTX_CHECK_EQ(Bytes1, Bytes0);
    KTX_CHECK_EQ(Large1, Large0);
    KtNoteU64("leaked_blocks", AbsDiffU64(Live0, Live1));
}

static BOOLEAN LoadInitrdFile(const char *Name, const UCHAR **DataOut, SIZE_T *SizeOut)
{
    const BOOT_INFORMATION *bi      = HalGetBootInformation();
    const BOOT_MODULE      *mod     = NULL;
    const void             *archive = NULL;
    PS_INITRD_FILE          file;
    NTSTATUS                st;

    if (DataOut != NULL) {
        *DataOut = NULL;
    }
    if (SizeOut != NULL) {
        *SizeOut = 0u;
    }
    if (bi == NULL || Name == NULL || DataOut == NULL || SizeOut == NULL) {
        return false;
    }
    for (ULONG i = 0u; i < bi->ModuleCount; i++) {
        if (strlen(bi->Modules[i].Name) == 6u && memcmp(bi->Modules[i].Name, "initrd", 6u) == 0) {
            mod = &bi->Modules[i];
            break;
        }
    }
    if (mod == NULL || mod->Length == 0u) {
        return false;
    }
    archive = MmPhysicalToVirtual(mod->Base);
    if (archive == NULL) {
        return false;
    }
    st = PsInitrdFindFile(archive, (SIZE_T)mod->Length, Name, &file);
    if (!NT_SUCCESS(st)) {
        return false;
    }
    *DataOut = file.Data;
    *SizeOut = file.Size;
    return true;
}

static NTSTATUS LaunchFromInitrd(const char *ElfName, const char *ProcName, EPROCESS **ProcOut)
{
    const UCHAR   *data = NULL;
    SIZE_T         size = 0u;
    WCHAR          nameBuf[PS_TEST_NAME_CAP];
    UNICODE_STRING us;

    *ProcOut = NULL;
    if (!LoadInitrdFile(ElfName, &data, &size)) {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    FillAsciiUs(nameBuf, KAMOS_ARRAY_SIZE(nameBuf), ProcName, &us);
    return PsCreateProcessFromImage(data, size, &us, ProcOut);
}

/*
 * PspTerminateCurrentProcess wakes ExitEvent just before calling KeExitThread, so WaitForReaped
 * loops on KeTestGetReapedCount instead of trusting a single KiWaitForReaperIdle signal.
 */
static void WaitForReapedCount(ULONG64 TargetReaped)
{
    ULONG64 deadline = HalQueryMonotonicTime() + PS_TEST_REAP_TIMEOUT;

    while (KeTestGetReapedCount() < TargetReaped && HalQueryMonotonicTime() < deadline) {
        KiWaitForReaperIdle();
        if (KeTestGetReapedCount() < TargetReaped) {
            (void)KeDelayExecutionThread(10000); /* 1 ms */
        }
    }
}

/* ---- 1. ELF64 W^X layout & exact 11-byte ADR-0006 syscall stubs -------------------------------
 */

static void PsAbi(void)
{
    const UCHAR *data = NULL;
    SIZE_T       size = 0u;
    PS_ELF_IMAGE elf;
    NTSTATUS     st;
    ULONG        seenMask  = 0u;
    ULONG        stubCount = 0u;
    ULONG        dupCount  = 0u;
    ULONG        dataSegs  = 0u;

    KTX_REQUIRE(LoadInitrdFile("hello.elf", &data, &size));
    st = PsElfParseImage(data, size, &elf);
    KTX_REQUIRE_EQ((ULONG)st, (ULONG)STATUS_SUCCESS);
    KTX_CHECK_EQ(elf.SegmentCount, 2u);

    for (ULONG i = 0u; i < elf.SegmentCount; i++) {
        const PS_ELF_SEGMENT *seg = &elf.Segments[i];
        ULONG64 segLast           = seg->PageBase + ((ULONG64)(seg->PageCount - 1u) << PAGE_SHIFT) +
                          ((ULONG64)PAGE_SIZE - 1u);

        KTX_CHECK(seg->PageBase >= PS_USER_FIRST);
        KTX_CHECK(segLast <= PS_USER_LAST);
        KTX_CHECK_EQ(seg->Prot & (MM_PROT_READ | MM_PROT_USER), MM_PROT_READ | MM_PROT_USER);
        KTX_CHECK(!((seg->Prot & MM_PROT_WRITE) != 0u && (seg->Prot & MM_PROT_EXECUTE) != 0u));
        KTX_CHECK(!(seg->PageBase < PS_TEST_USER_STACK_HI && segLast >= PS_TEST_USER_STACK_LO));

        if ((seg->Prot & MM_PROT_WRITE) != 0u) {
            dataSegs++;
            KTX_CHECK_EQ(seg->Vaddr, PS_TEST_DATA_VA);
        }
        if ((seg->Prot & MM_PROT_EXECUTE) != 0u && seg->FileSize >= PS_SYSCALL_STUB_LEN) {
            const UCHAR *segBytes = data + (SIZE_T)seg->FileOffset;
            SIZE_T       limit    = (SIZE_T)seg->FileSize - PS_SYSCALL_STUB_LEN;

            for (SIZE_T off = 0u; off <= limit; off++) {
                ULONG svc = 0u;
                if (PsSyscallCheckStubBytes(segBytes + off, PS_SYSCALL_STUB_LEN, &svc)) {
                    if (svc < KAMOS_SYSCALL_COUNT) {
                        ULONG bit = 1u << svc;
                        if ((seenMask & bit) != 0u) {
                            dupCount++;
                        }
                        seenMask |= bit;
                    }
                    stubCount++;
                }
            }
        }
    }

    KTX_CHECK_EQ(dataSegs, 1u);
    KTX_CHECK_EQ(dupCount, 0u);
    KTX_CHECK_EQ(stubCount, KAMOS_SYSCALL_COUNT);
    KTX_CHECK_EQ(seenMask, (1u << KAMOS_SYSCALL_COUNT) - 1u);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KTX_CHECK_EQ(KeTestGetCurrentLockDepth(), 0u);
    KtNoteU64("segs", elf.SegmentCount);
    KtNoteU64("stubs", stubCount);
    KtNoteHex("entry", elf.EntryRip);
}

/* ---- 2. Ring-3 syscalls, 6-arg stack ABI, debug write, badptr/rax/num -------------------------
 */

static void PsSyscallOk(void)
{
    ULONG64          live0 = 0u, bytes0 = 0u, large0 = 0u;
    ULONG64          live1 = 0u, bytes1 = 0u, large1 = 0u;
    ULONG64          reaped0    = 0u;
    EPROCESS        *proc       = NULL;
    NTSTATUS         exitStatus = STATUS_UNSUCCESSFUL;
    PS_SYSCALL_STATS stats;
    NTSTATUS         st;

    memset(&stats, 0, sizeof(stats));
    KeInstallDispatchHandler();
    KeInitializeScheduler();
    KiWaitForReaperIdle();

    reaped0 = KeTestGetReapedCount();
    SamplePool(&live0, &bytes0, &large0);
    PspSetSyscallTestState(false, true);

    st = LaunchFromInitrd("hello.elf", "hello", &proc);
    KTX_CHECK_EQ((ULONG)st, (ULONG)STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        KTX_CHECK_EQ((ULONG)PsWaitForProcess(proc, &exitStatus), (ULONG)STATUS_SUCCESS);
        KTX_CHECK_EQ((ULONG)exitStatus, (ULONG)STATUS_SUCCESS);
        KTX_CHECK_EQ((ULONG)PspFreeProcess(proc), (ULONG)STATUS_SUCCESS);
        WaitForReapedCount(reaped0 + 1u);
        KTX_CHECK(KeTestGetReapedCount() >= reaped0 + 1u);
    }

    PspQuerySyscallStats(&stats);
    KTX_CHECK_EQ(stats.PingCount, 1u);
    KTX_CHECK_EQ(stats.LastPingOut, PS_TEST_PING_INPUT ^ PS_TEST_PING_XOR);
    KTX_CHECK_EQ(stats.StackArgsCount, 1u);
    KTX_CHECK_EQ(stats.LastArgs[0], 1u);
    KTX_CHECK_EQ(stats.LastArgs[1], 2u);
    KTX_CHECK_EQ(stats.LastArgs[2], 3u);
    KTX_CHECK_EQ(stats.LastArgs[3], 4u);
    KTX_CHECK_EQ(stats.LastArgs[4], 50u);
    KTX_CHECK_EQ(stats.LastArgs[5], 600u);
    KTX_CHECK_EQ(stats.LastStackSum, 660u);
    KTX_CHECK_EQ(stats.DebugWriteCount, 1u);
    KTX_CHECK_EQ(stats.ProbeReadCount, 5u);
    KTX_CHECK_EQ((ULONG)stats.LastProbeStatus, (ULONG)STATUS_ACCESS_VIOLATION);
    KTX_CHECK_EQ(stats.RejectRipCount, 0u);
    KTX_CHECK_EQ(stats.BadSysretCount, 0u);
    KTX_CHECK_EQ(stats.ForceIretCount, 0u);

    SamplePool(&live1, &bytes1, &large1);
    CheckPoolNoLeak(live0, bytes0, large0, live1, bytes1, large1);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KTX_CHECK_EQ(KeTestGetCurrentLockDepth(), 0u);
    KtNoteHex("exit", (ULONG)exitStatus);
    KtNoteU64("syscalls", stats.SyscallCount);
    KtNoteU64("stack_sum", stats.LastStackSum);
}

/* ---- 3. Hostile user RSP for stack arguments (C6) ---------------------------------------------
 */

static void PsSyscallBadPtr(void)
{
    ULONG64          live0 = 0u, bytes0 = 0u, large0 = 0u;
    ULONG64          live1 = 0u, bytes1 = 0u, large1 = 0u;
    ULONG64          reaped0    = 0u;
    EPROCESS        *proc       = NULL;
    NTSTATUS         exitStatus = STATUS_UNSUCCESSFUL;
    PS_SYSCALL_STATS stats;
    NTSTATUS         st;

    memset(&stats, 0, sizeof(stats));
    KeInstallDispatchHandler();
    KeInitializeScheduler();
    KiWaitForReaperIdle();

    reaped0 = KeTestGetReapedCount();
    SamplePool(&live0, &bytes0, &large0);
    PspSetSyscallTestState(false, true);

    st = LaunchFromInitrd("badrsp.elf", "badrsp", &proc);
    KTX_CHECK_EQ((ULONG)st, (ULONG)STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        KTX_CHECK_EQ((ULONG)PsWaitForProcess(proc, &exitStatus), (ULONG)STATUS_SUCCESS);
        KTX_CHECK_EQ((ULONG)exitStatus, (ULONG)STATUS_SUCCESS);
        KTX_CHECK_EQ((ULONG)PspFreeProcess(proc), (ULONG)STATUS_SUCCESS);
        WaitForReapedCount(reaped0 + 1u);
        KTX_CHECK(KeTestGetReapedCount() >= reaped0 + 1u);
    }

    PspQuerySyscallStats(&stats);
    KTX_CHECK_EQ(stats.StackArgsCount, 0u);

    SamplePool(&live1, &bytes1, &large1);
    CheckPoolNoLeak(live0, bytes0, large0, live1, bytes1, large1);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KTX_CHECK_EQ(KeTestGetCurrentLockDepth(), 0u);
    KtNoteHex("exit", (ULONG)exitStatus);
    KtNoteU64("syscalls", stats.SyscallCount);
}

/* ---- 4. SYSRET canonical/user return-RIP guard (C5) & iretq fallback --------------------------
 */

static void PsSysretCanon(void)
{
    ULONG64          live0 = 0u, bytes0 = 0u, large0 = 0u;
    ULONG64          live1 = 0u, bytes1 = 0u, large1 = 0u;
    ULONG64          reaped0  = 0u;
    ULONG64          launched = 0u;
    EPROCESS        *proc     = NULL;
    NTSTATUS         exitNc   = STATUS_UNSUCCESSFUL;
    NTSTATUS         exitKern = STATUS_UNSUCCESSFUL;
    NTSTATUS         exitIret = STATUS_UNSUCCESSFUL;
    PS_SYSCALL_STATS stats;
    NTSTATUS         st;

    memset(&stats, 0, sizeof(stats));
    KeInstallDispatchHandler();
    KeInitializeScheduler();
    KiWaitForReaperIdle();

    reaped0 = KeTestGetReapedCount();
    SamplePool(&live0, &bytes0, &large0);
    PspSetSyscallTestState(false, true);

    st = LaunchFromInitrd("badrip_nc.elf", "badrip_nc", &proc);
    KTX_CHECK_EQ((ULONG)st, (ULONG)STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        launched++;
        KTX_CHECK_EQ((ULONG)PsWaitForProcess(proc, &exitNc), (ULONG)STATUS_SUCCESS);
        KTX_CHECK_EQ((ULONG)exitNc, (ULONG)STATUS_ACCESS_VIOLATION);
        KTX_CHECK_EQ((ULONG)PspFreeProcess(proc), (ULONG)STATUS_SUCCESS);
    }
    PspQuerySyscallStats(&stats);
    KTX_CHECK_EQ(stats.RejectRipCount, 1u);
    KTX_CHECK_EQ(stats.LastRejectedRip, PS_TEST_BADRIP_NC);

    proc = NULL;
    st   = LaunchFromInitrd("badrip_kern.elf", "badrip_kern", &proc);
    KTX_CHECK_EQ((ULONG)st, (ULONG)STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        launched++;
        KTX_CHECK_EQ((ULONG)PsWaitForProcess(proc, &exitKern), (ULONG)STATUS_SUCCESS);
        KTX_CHECK_EQ((ULONG)exitKern, (ULONG)STATUS_ACCESS_VIOLATION);
        KTX_CHECK_EQ((ULONG)PspFreeProcess(proc), (ULONG)STATUS_SUCCESS);
    }
    PspQuerySyscallStats(&stats);
    KTX_CHECK_EQ(stats.RejectRipCount, 2u);
    KTX_CHECK_EQ(stats.LastRejectedRip, PS_TEST_BADRIP_KERN);
    KTX_CHECK_EQ(stats.BadSysretCount, 2u);

    /* Confirm the .iret_return fallback path works cleanly on valid canonical user RIP. */
    PspSetSyscallTestState(true, false);
    proc = NULL;
    st   = LaunchFromInitrd("badrsp.elf", "iret_check", &proc);
    KTX_CHECK_EQ((ULONG)st, (ULONG)STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        launched++;
        KTX_CHECK_EQ((ULONG)PsWaitForProcess(proc, &exitIret), (ULONG)STATUS_SUCCESS);
        KTX_CHECK_EQ((ULONG)exitIret, (ULONG)STATUS_SUCCESS);
        KTX_CHECK_EQ((ULONG)PspFreeProcess(proc), (ULONG)STATUS_SUCCESS);
    }
    PspSetSyscallTestState(false, false);

    PspQuerySyscallStats(&stats);
    KTX_CHECK(stats.ForceIretCount > 0u);

    WaitForReapedCount(reaped0 + launched);
    KTX_CHECK(KeTestGetReapedCount() >= reaped0 + launched);

    SamplePool(&live1, &bytes1, &large1);
    CheckPoolNoLeak(live0, bytes0, large0, live1, bytes1, large1);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KTX_CHECK_EQ(KeTestGetCurrentLockDepth(), 0u);
    KtNoteU64("rejected", stats.RejectRipCount);
    KtNoteU64("iret_forced", stats.ForceIretCount);
}

/* ---- 5. Ring-3 page fault terminates process without stopping kernel (C7) ---------------------
 */

static void PsUserPf(void)
{
    ULONG64   live0 = 0u, bytes0 = 0u, large0 = 0u;
    ULONG64   live1 = 0u, bytes1 = 0u, large1 = 0u;
    ULONG64   reaped0    = 0u;
    EPROCESS *proc       = NULL;
    NTSTATUS  exitStatus = STATUS_UNSUCCESSFUL;
    NTSTATUS  st;

    KeInstallDispatchHandler();
    KeInitializeScheduler();
    KiWaitForReaperIdle();

    reaped0 = KeTestGetReapedCount();
    SamplePool(&live0, &bytes0, &large0);

    st = LaunchFromInitrd("userpf.elf", "userpf", &proc);
    KTX_CHECK_EQ((ULONG)st, (ULONG)STATUS_SUCCESS);
    if (NT_SUCCESS(st)) {
        KTX_CHECK_EQ((ULONG)PsWaitForProcess(proc, &exitStatus), (ULONG)STATUS_SUCCESS);
        KTX_CHECK_EQ((ULONG)exitStatus, (ULONG)STATUS_ACCESS_VIOLATION);
        KTX_CHECK_EQ((ULONG)PspFreeProcess(proc), (ULONG)STATUS_SUCCESS);
        WaitForReapedCount(reaped0 + 1u);
        KTX_CHECK(KeTestGetReapedCount() >= reaped0 + 1u);
    }

    SamplePool(&live1, &bytes1, &large1);
    CheckPoolNoLeak(live0, bytes0, large0, live1, bytes1, large1);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KTX_CHECK_EQ(KeTestGetCurrentLockDepth(), 0u);
    KtNoteHex("exit", (ULONG)exitStatus);
}

/* ---- 6. Concurrent process isolation at identical VA 0x140010000 ------------------------------
 */

static void PsLifecycle(void)
{
    ULONG64   live0 = 0u, bytes0 = 0u, large0 = 0u;
    ULONG64   live1 = 0u, bytes1 = 0u, large1 = 0u;
    ULONG64   reaped0  = 0u;
    ULONG64   launched = 0u;
    EPROCESS *procA    = NULL;
    EPROCESS *procB    = NULL;
    NTSTATUS  exitA    = STATUS_UNSUCCESSFUL;
    NTSTATUS  exitB    = STATUS_UNSUCCESSFUL;
    NTSTATUS  stA;
    NTSTATUS  stB = STATUS_UNSUCCESSFUL;

    KeInstallDispatchHandler();
    KeInitializeScheduler();
    KiWaitForReaperIdle();

    reaped0 = KeTestGetReapedCount();
    SamplePool(&live0, &bytes0, &large0);

    stA = LaunchFromInitrd("iso_a.elf", "iso_a", &procA);
    KTX_CHECK_EQ((ULONG)stA, (ULONG)STATUS_SUCCESS);
    if (NT_SUCCESS(stA)) {
        launched++;
        stB = LaunchFromInitrd("iso_b.elf", "iso_b", &procB);
        KTX_CHECK_EQ((ULONG)stB, (ULONG)STATUS_SUCCESS);
        if (NT_SUCCESS(stB)) {
            launched++;
        }
    }

    if (procA != NULL) {
        KTX_CHECK_EQ((ULONG)PsWaitForProcess(procA, &exitA), (ULONG)STATUS_SUCCESS);
        KTX_CHECK_EQ((ULONG)exitA, (ULONG)PS_TEST_ISO_EXIT_A);
        KTX_CHECK_EQ((ULONG)PspFreeProcess(procA), (ULONG)STATUS_SUCCESS);
    }
    if (procB != NULL) {
        KTX_CHECK_EQ((ULONG)PsWaitForProcess(procB, &exitB), (ULONG)STATUS_SUCCESS);
        KTX_CHECK_EQ((ULONG)exitB, (ULONG)PS_TEST_ISO_EXIT_B);
        KTX_CHECK_EQ((ULONG)PspFreeProcess(procB), (ULONG)STATUS_SUCCESS);
    }

    if (launched > 0u) {
        WaitForReapedCount(reaped0 + launched);
        KTX_CHECK(KeTestGetReapedCount() >= reaped0 + launched);
    }

    SamplePool(&live1, &bytes1, &large1);
    CheckPoolNoLeak(live0, bytes0, large0, live1, bytes1, large1);
    KTX_CHECK_EQ(KeGetCurrentIrql(), PASSIVE_LEVEL);
    KTX_CHECK_EQ(KeTestGetCurrentLockDepth(), 0u);
    KtNoteHex("exit_a", (ULONG)exitA);
    KtNoteHex("exit_b", (ULONG)exitB);
}

const KTX_CASE KtPsCases[] = {
    {"ps", "abi", PsAbi},
    {"ps", "syscall_ok", PsSyscallOk},
    {"ps", "syscall_badptr", PsSyscallBadPtr},
    {"ps", "sysret_canon", PsSysretCanon},
    {"ps", "user_pf", PsUserPf},
    {"ps", "lifecycle", PsLifecycle},
};
const size_t KtPsCaseCount = KAMOS_ARRAY_SIZE(KtPsCases);

#else /* !KAMOS_KTEST */

const KTX_CASE KtPsCases[] = {
    {NULL, NULL, NULL},
};
const size_t KtPsCaseCount = 0u;

#endif /* KAMOS_KTEST */

/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Pure ADR-0006 system call decoder, return-RIP/RFLAGS validators, and stub
 * byte matcher (W3-A07 Slice 1).
 * Owner: A07.
 */
#include "ps_internal.h"

typedef struct _PS_SYSCALL_ENTRY {
    ULONG   Number;
    ULONG   ArgCount;
    BOOLEAN IsKtest;
} PS_SYSCALL_ENTRY;

/* Keep synchronized with sdk/syscalls/table.def. */
static const PS_SYSCALL_ENTRY PspSyscallTable[KAMOS_SYSCALL_COUNT] = {
    {KAMOS_SYS_TERMINATE_PROCESS, 1u, false},
#if KAMOS_KTEST
    {KAMOS_SYS_TEST_PING, 2u, true},           {KAMOS_SYS_TEST_STACK_ARGS, 6u, true},
    {KAMOS_SYS_TEST_PROBE_READ, 2u, true},     {KAMOS_SYS_DEBUG_WRITE, 2u, true},
    {KAMOS_SYS_TEST_BAD_SYSRET_RIP, 1u, true},
#endif
};

KAMOS_STATIC_ASSERT(KAMOS_ARRAY_SIZE(PspSyscallTable) == KAMOS_SYSCALL_COUNT,
                    "PspSyscallTable length must match KAMOS_SYSCALL_COUNT");

NTSTATUS PsSyscallDecode(ULONG64 RawRax, PS_SYSCALL_DESC *Out)
{
    ULONG                   num   = 0u;
    const PS_SYSCALL_ENTRY *entry = NULL;

    if (Out == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    Out->Number        = 0u;
    Out->ArgCount      = 0u;
    Out->StackArgCount = 0u;
    Out->StackArgBytes = 0u;
    Out->IsKtest       = false;

    /* ADR-0006 / W3-A07 review answer 2b: upper 32 bits of rax must be zero. */
    if ((RawRax >> 32u) != UINT64_C(0)) {
        return STATUS_INVALID_PARAMETER;
    }
    num = (ULONG)RawRax;
    /* W3-A07 review answer 2a: out-of-range service returns STATUS_NOT_IMPLEMENTED. */
    if (num >= KAMOS_SYSCALL_COUNT) {
        return STATUS_NOT_IMPLEMENTED;
    }

    entry         = &PspSyscallTable[num];
    Out->Number   = entry->Number;
    Out->ArgCount = entry->ArgCount;
    Out->StackArgCount =
        (entry->ArgCount > PS_SYSCALL_REG_ARGS) ? (entry->ArgCount - PS_SYSCALL_REG_ARGS) : 0u;
    Out->StackArgBytes = (SIZE_T)Out->StackArgCount * sizeof(ULONG64);
    Out->IsKtest       = entry->IsKtest;
    return STATUS_SUCCESS;
}

BOOLEAN PsSyscallValidateReturnRip(ULONG64 Rip)
{
    /* Inclusive ADR-0005 user bounds also imply canonical user form ((Rip >> 47) == 0). */
    return Rip >= PS_USER_FIRST && Rip <= PS_USER_LAST;
}

ULONG64 PsSyscallSanitizeRflags(ULONG64 RawRflags)
{
    const ULONG64 clearMask = PS_RFLAGS_TF | PS_RFLAGS_IOPL_MASK | PS_RFLAGS_NT | PS_RFLAGS_RF |
                              PS_RFLAGS_VM | PS_RFLAGS_AC;
    const ULONG64 setMask = PS_RFLAGS_RESERVED1 | PS_RFLAGS_IF;

    return (RawRflags & ~clearMask) | setMask;
}

BOOLEAN PsSyscallCheckStubBytes(const UCHAR *Bytes, SIZE_T Len, ULONG *ServiceOut)
{
    ULONG service = 0u;

    if (ServiceOut != NULL) {
        *ServiceOut = 0u;
    }
    /* Exact 11-byte ADR-0006 sequence: 4C 8B D1 B8 <imm32-le> 0F 05 C3. */
    if (Bytes == NULL || Len != PS_SYSCALL_STUB_LEN) {
        return false;
    }
    if (Bytes[0] != 0x4Cu || Bytes[1] != 0x8Bu || Bytes[2] != 0xD1u || Bytes[3] != 0xB8u) {
        return false;
    }
    if (Bytes[8] != 0x0Fu || Bytes[9] != 0x05u || Bytes[10] != 0xC3u) {
        return false;
    }

    service = (ULONG)Bytes[4] | ((ULONG)Bytes[5] << 8u) | ((ULONG)Bytes[6] << 16u) |
              ((ULONG)Bytes[7] << 24u);
    if (ServiceOut != NULL) {
        *ServiceOut = service;
    }
    return true;
}

/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Fault-recoverable copies between kernel and user memory (sdk/include/kamos/mm.h, W2-16).
 * Owner: A04. Lives in its own translation unit so host MM tests (mm_all.c) do not depend on
 * the kernel assembly helper arch/x86_64/mm/usercopy.asm.
 *
 * Enforces MiIsUserRange before touching user memory (W2-16 C5). Static .kfixup entries match
 * exact FaultRip values (C4) without a CR2 filter in KiExceptionDispatch (C2, memory.md s6).
 */

#include "../../hal/halp.h"
#include "mm_internal.h"

extern BOOLEAN MiUserCopyRaw(void *Dst, const void *Src, SIZE_T Length, BOOLEAN UseSmap);

static BOOLEAN ArchHasSmap(void)
{
    return (ArchReadCr4() & CR4_SMAP) != 0;
}

NTSTATUS MmCopyFromUser(void *KernelDst, const void *UserSrc, SIZE_T Length)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Length == 0) {
        return STATUS_SUCCESS;
    }
    if (KernelDst == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!MiIsUserRange((ULONG_PTR)UserSrc, Length)) {
        return STATUS_ACCESS_VIOLATION;
    }
    return MiUserCopyRaw(KernelDst, UserSrc, Length, ArchHasSmap()) ? STATUS_SUCCESS
                                                                    : STATUS_ACCESS_VIOLATION;
}

NTSTATUS MmCopyToUser(void *UserDst, const void *KernelSrc, SIZE_T Length)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Length == 0) {
        return STATUS_SUCCESS;
    }
    if (KernelSrc == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!MiIsUserRange((ULONG_PTR)UserDst, Length)) {
        return STATUS_ACCESS_VIOLATION;
    }
    return MiUserCopyRaw(UserDst, KernelSrc, Length, ArchHasSmap()) ? STATUS_SUCCESS
                                                                    : STATUS_ACCESS_VIOLATION;
}

/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Internal pure interfaces for process loading and syscall decoding (W3-A07 Slice 1).
 * Owner: A07.
 *
 * Dual host/kernel header: contains no inline assembly and no kernel-only headers so
 * ps_initrd.c, ps_elf.c, and ps_scdecode.c compile both freestanding and under host
 * ASan/UBSan tests.
 */
#ifndef KAMOS_NTOSKRNL_PS_INTERNAL_H
#define KAMOS_NTOSKRNL_PS_INTERNAL_H

#include <kamos/mm.h>
#include <kamos/ps.h>
#include <kamos/status.h>
#include <kamos/types.h>

/* User virtual address bounds (ADR-0005, matching MI_USER_FIRST / MI_USER_LAST). */
#define PS_USER_FIRST UINT64_C(0x0000000000010000)
#define PS_USER_LAST  UINT64_C(0x00007FFFFFFEFFFF)

/* IA32_FMASK / SFMASK (ADR-0006 amendment 2026-12-30): TF | IF | DF | NT | AC. */
#define PS_RFLAGS_RESERVED1 UINT64_C(0x00000002)
#define PS_RFLAGS_TF        UINT64_C(0x00000100)
#define PS_RFLAGS_IF        UINT64_C(0x00000200)
#define PS_RFLAGS_DF        UINT64_C(0x00000400)
#define PS_RFLAGS_IOPL_MASK UINT64_C(0x00003000)
#define PS_RFLAGS_NT        UINT64_C(0x00004000)
#define PS_RFLAGS_RF        UINT64_C(0x00010000)
#define PS_RFLAGS_VM        UINT64_C(0x00020000)
#define PS_RFLAGS_AC        UINT64_C(0x00040000)

#define PS_SYSCALL_FMASK UINT64_C(0x00044700)

KAMOS_STATIC_ASSERT(PS_SYSCALL_FMASK ==
                        (PS_RFLAGS_TF | PS_RFLAGS_IF | PS_RFLAGS_DF | PS_RFLAGS_NT | PS_RFLAGS_AC),
                    "PS_SYSCALL_FMASK must equal TF|IF|DF|NT|AC");

/*
 * Default to 1 only for standalone host test builds that omit -DKAMOS_KTEST.
 * Makefile always passes -DKAMOS_KTEST=0 or -DKAMOS_KTEST=1 explicitly.
 */
#ifndef KAMOS_KTEST
#define KAMOS_KTEST 1
#endif
#if (KAMOS_KTEST != 0) && (KAMOS_KTEST != 1)
#error "KAMOS_KTEST must be 0 or 1"
#endif

/* Kamos-NT syscall numbers matching sdk/syscalls/table.def (ADR-0006). */
#define KAMOS_SYS_TERMINATE_PROCESS 0u
#if KAMOS_KTEST
#define KAMOS_SYS_TEST_PING           1u
#define KAMOS_SYS_TEST_STACK_ARGS     2u
#define KAMOS_SYS_TEST_PROBE_READ     3u
#define KAMOS_SYS_DEBUG_WRITE         4u
#define KAMOS_SYS_TEST_BAD_SYSRET_RIP 5u
#define KAMOS_SYSCALL_COUNT           6u
#else
#define KAMOS_SYSCALL_COUNT 1u
#endif

#define PS_SYSCALL_REG_ARGS 4u
/* Exact ADR-0006 stub: 4C 8B D1 (3) + B8 <imm32> (5) + 0F 05 (2) + C3 (1) = 11 bytes. */
#define PS_SYSCALL_STUB_LEN 11u

/* Read-only POSIX.1-2017 ustar initrd lookup result pointing into Archive. */
typedef struct _PS_INITRD_FILE {
    const UCHAR *Data;
    SIZE_T       Size;
} PS_INITRD_FILE;

NTSTATUS PsInitrdFindFile(const void *Archive, SIZE_T ArchiveSize, const char *Name,
                          PS_INITRD_FILE *Out);

/* Validated static ELF64 PT_LOAD image description (no dynamic allocation). */
#define PS_ELF_MAX_SEGMENTS 8u

typedef struct _PS_ELF_SEGMENT {
    ULONG64 Vaddr;
    ULONG64 FileOffset;
    ULONG64 FileSize;
    ULONG64 MemSize;
    ULONG64 PageBase;
    SIZE_T  PageCount;
    ULONG   Prot; /* MM_PROT_READ | MM_PROT_USER, plus MM_PROT_WRITE or MM_PROT_EXECUTE. */
} PS_ELF_SEGMENT;

typedef struct _PS_ELF_IMAGE {
    ULONG64        EntryRip;
    ULONG          SegmentCount;
    PS_ELF_SEGMENT Segments[PS_ELF_MAX_SEGMENTS];
} PS_ELF_IMAGE;

NTSTATUS PsElfParseImage(const void *Image, SIZE_T ImageSize, PS_ELF_IMAGE *Out);

/* Decoded Kamos-NT syscall descriptor (ADR-0006). */
typedef struct _PS_SYSCALL_DESC {
    ULONG   Number;
    ULONG   ArgCount;
    ULONG   StackArgCount;
    SIZE_T  StackArgBytes;
    BOOLEAN IsKtest;
} PS_SYSCALL_DESC;

NTSTATUS PsSyscallDecode(ULONG64 RawRax, PS_SYSCALL_DESC *Out);
BOOLEAN  PsSyscallValidateReturnRip(ULONG64 Rip);
ULONG64  PsSyscallSanitizeRflags(ULONG64 RawRflags);
BOOLEAN  PsSyscallCheckStubBytes(const UCHAR *Bytes, SIZE_T Len, ULONG *ServiceOut);

#endif /* KAMOS_NTOSKRNL_PS_INTERNAL_H */

/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Host unit tests for pure W3-A07 Slice 1 parsers and syscall decoder.
 * Owner: A07.
 *
 * Covers:
 *   - ps_initrd.c: POSIX.1-2017 ustar parsing, checksums, prefix/name, ./ handling,
 *     EOF markers, truncation, invalid octal, path traversal, and embedded NULs.
 *   - ps_elf.c: strict static ELF64 PT_LOAD validation, W^X, user VA bounds,
 *     integer wrap, page overlap, prohibited segments, and entry checks.
 *   - ps_scdecode.c: ADR-0006 rax decoding (including KAMOS_KTEST=0/1 gating),
 *     canonical return-RIP bounds, RFLAGS sanitization, and 11-byte stub bytes.
 */
#define KTEST_HOST 1
#include <ktest.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../../ntoskrnl/ps/ps_internal.h"

/* ---- ustar builder helpers ---- */

#define TAR_BLK 512u

static void TarWriteOctal(UCHAR *Field, SIZE_T Len, ULONG64 Value)
{
    memset(Field, '0', Len - 1u);
    Field[Len - 1u] = '\0';
    for (SIZE_T i = Len - 1u; i > 0u; i--) {
        Field[i - 1u] = (UCHAR)('0' + (Value & 7u));
        Value >>= 3u;
    }
}

static void TarComputeChecksum(UCHAR *Hdr)
{
    ULONG sum = 0u;

    memset(Hdr + 148u, ' ', 8u);
    for (SIZE_T i = 0u; i < TAR_BLK; i++) {
        sum += (ULONG)Hdr[i];
    }
    memset(Hdr + 148u, 0, 8u);
    for (int i = 5; i >= 0; i--) {
        Hdr[148u + (SIZE_T)i] = (UCHAR)('0' + (sum & 7u));
        sum >>= 3u;
    }
    Hdr[154u] = '\0';
    Hdr[155u] = ' ';
}

static SIZE_T TarAppendEntry(UCHAR *Buf, SIZE_T Pos, SIZE_T Cap, const char *Prefix,
                             const char *Name, UCHAR TypeFlag, const UCHAR *Data, SIZE_T Size,
                             int OldGnuMagic)
{
    UCHAR *hdr     = Buf + Pos;
    SIZE_T rounded = (Size + (TAR_BLK - 1u)) & ~(SIZE_T)(TAR_BLK - 1u);

    if (Pos + TAR_BLK + rounded > Cap) {
        abort();
    }
    memset(hdr, 0, TAR_BLK);
    if (Name != NULL) {
        SIZE_T nlen = strlen(Name);
        if (nlen > 100u) {
            abort();
        }
        memcpy(hdr, Name, nlen);
    }
    TarWriteOctal(hdr + 100u, 8u, 0644u);
    TarWriteOctal(hdr + 108u, 8u, 0u);
    TarWriteOctal(hdr + 116u, 8u, 0u);
    TarWriteOctal(hdr + 124u, 12u, (ULONG64)Size);
    TarWriteOctal(hdr + 136u, 12u, 0u);
    hdr[156u] = TypeFlag;
    if (OldGnuMagic) {
        memcpy(hdr + 257u, "ustar ", 6u);
        hdr[263u] = ' ';
        hdr[264u] = '\0';
    } else {
        memcpy(hdr + 257u, "ustar\0", 6u);
        hdr[263u] = '0';
        hdr[264u] = '0';
    }
    if (Prefix != NULL) {
        SIZE_T plen = strlen(Prefix);
        if (plen > 155u) {
            abort();
        }
        memcpy(hdr + 345u, Prefix, plen);
    }
    TarComputeChecksum(hdr);
    if (Size > 0u) {
        memset(Buf + Pos + TAR_BLK, 0, rounded);
        memcpy(Buf + Pos + TAR_BLK, Data, Size);
    }
    return Pos + TAR_BLK + rounded;
}

static SIZE_T TarAppendEof(UCHAR *Buf, SIZE_T Pos, SIZE_T Cap)
{
    if (Pos + 2u * TAR_BLK > Cap) {
        abort();
    }
    memset(Buf + Pos, 0, 2u * TAR_BLK);
    return Pos + 2u * TAR_BLK;
}

static void TarBuildBasicValid(UCHAR *Buf, SIZE_T Cap, SIZE_T *LenOut, const UCHAR *PayloadA,
                               SIZE_T SizeA, const UCHAR *PayloadB, SIZE_T SizeB)
{
    SIZE_T pos = 0u;

    pos     = TarAppendEntry(Buf, pos, Cap, NULL, "./", '5', NULL, 0u, 0);
    pos     = TarAppendEntry(Buf, pos, Cap, NULL, "dir/", '5', NULL, 0u, 0);
    pos     = TarAppendEntry(Buf, pos, Cap, NULL, "link.elf", '2', NULL, 0u, 0);
    pos     = TarAppendEntry(Buf, pos, Cap, NULL, "./hello.elf", '0', PayloadA, SizeA, 0);
    pos     = TarAppendEntry(Buf, pos, Cap, NULL, "exact512.bin", '\0', PayloadB, SizeB, 0);
    pos     = TarAppendEntry(Buf, pos, Cap, NULL, "empty.txt", '0', NULL, 0u, 0);
    pos     = TarAppendEntry(Buf, pos, Cap, "bin", "tool.elf", '0', PayloadA, SizeA, 1);
    pos     = TarAppendEof(Buf, pos, Cap);
    *LenOut = pos;
}

/* ---- ELF64 builder helpers ---- */

static void ElfPutU16(UCHAR *P, USHORT V)
{
    P[0] = (UCHAR)(V & 0xFFu);
    P[1] = (UCHAR)((V >> 8u) & 0xFFu);
}

static void ElfPutU32(UCHAR *P, ULONG V)
{
    P[0] = (UCHAR)(V & 0xFFu);
    P[1] = (UCHAR)((V >> 8u) & 0xFFu);
    P[2] = (UCHAR)((V >> 16u) & 0xFFu);
    P[3] = (UCHAR)((V >> 24u) & 0xFFu);
}

static void ElfPutU64(UCHAR *P, ULONG64 V)
{
    ElfPutU32(P, (ULONG)(V & 0xFFFFFFFFu));
    ElfPutU32(P + 4u, (ULONG)(V >> 32u));
}

static void ElfInitHeader(UCHAR *Buf, SIZE_T Cap, ULONG64 Entry, ULONG64 Phoff, USHORT Phnum)
{
    memset(Buf, 0, Cap);
    Buf[0] = 0x7Fu;
    Buf[1] = 'E';
    Buf[2] = 'L';
    Buf[3] = 'F';
    Buf[4] = 2u;               /* ELFCLASS64 */
    Buf[5] = 1u;               /* ELFDATA2LSB */
    Buf[6] = 1u;               /* EV_CURRENT */
    ElfPutU16(Buf + 16u, 2u);  /* ET_EXEC */
    ElfPutU16(Buf + 18u, 62u); /* EM_X86_64 */
    ElfPutU32(Buf + 20u, 1u);  /* EV_CURRENT */
    ElfPutU64(Buf + 24u, Entry);
    ElfPutU64(Buf + 32u, Phoff);
    ElfPutU16(Buf + 52u, 64u); /* e_ehsize */
    ElfPutU16(Buf + 54u, 56u); /* e_phentsize */
    ElfPutU16(Buf + 56u, Phnum);
}

static void ElfSetPhdr(UCHAR *Buf, ULONG64 Phoff, USHORT Index, ULONG Type, ULONG Flags,
                       ULONG64 Offset, ULONG64 Vaddr, ULONG64 Filesz, ULONG64 Memsz, ULONG64 Align)
{
    UCHAR *ph = Buf + (SIZE_T)Phoff + (SIZE_T)Index * 56u;

    ElfPutU32(ph + 0u, Type);
    ElfPutU32(ph + 4u, Flags);
    ElfPutU64(ph + 8u, Offset);
    ElfPutU64(ph + 16u, Vaddr);
    ElfPutU64(ph + 24u, Vaddr);
    ElfPutU64(ph + 32u, Filesz);
    ElfPutU64(ph + 40u, Memsz);
    ElfPutU64(ph + 48u, Align);
}

static void ElfBuildValidTwoSeg(UCHAR *Buf, SIZE_T Cap)
{
    ElfInitHeader(Buf, Cap, UINT64_C(0x140000000), 64u, 2u);
    ElfSetPhdr(Buf, 64u, 0u, 1u, 0x5u, 0x1000u, UINT64_C(0x140000000), 0x40u, 0x40u, 0x1000u);
    ElfSetPhdr(Buf, 64u, 1u, 1u, 0x6u, 0x2000u, UINT64_C(0x140001000), 0x20u, 0x1200u, 0x1000u);
}

/* ---- initrd tests ---- */

static void test_initrd_valid_and_lookup(void)
{
    UCHAR          archive[16384];
    UCHAR          payloadA[17];
    UCHAR          payloadB[TAR_BLK];
    SIZE_T         arcLen = 0u;
    PS_INITRD_FILE file   = {NULL, 0u};
    UCHAR          maxTar[4096];
    char           maxPrefix[156];
    char           maxName[101];
    char           maxFull[257];
    SIZE_T         pos = 0u;

    for (SIZE_T i = 0u; i < sizeof(payloadA); i++) {
        payloadA[i] = (UCHAR)(0x41u + i);
    }
    for (SIZE_T i = 0u; i < sizeof(payloadB); i++) {
        payloadB[i] = (UCHAR)(i ^ 0x5Au);
    }
    TarBuildBasicValid(archive, sizeof(archive), &arcLen, payloadA, sizeof(payloadA), payloadB,
                       sizeof(payloadB));

    /* ./hello.elf matched both without and with ./ prefix. */
    KT_REQUIRE_EQ(PsInitrdFindFile(archive, arcLen, "hello.elf", &file), STATUS_SUCCESS);
    KT_CHECK_EQ(file.Size, sizeof(payloadA));
    KT_CHECK(file.Data >= archive && file.Data < archive + arcLen);
    KT_CHECK(memcmp(file.Data, payloadA, sizeof(payloadA)) == 0);

    KT_REQUIRE_EQ(PsInitrdFindFile(archive, arcLen, "./hello.elf", &file), STATUS_SUCCESS);
    KT_CHECK_EQ(file.Size, sizeof(payloadA));
    KT_CHECK(memcmp(file.Data, payloadA, sizeof(payloadA)) == 0);

    /* Legacy '\0' typeflag with exact 512-byte payload. */
    KT_REQUIRE_EQ(PsInitrdFindFile(archive, arcLen, "exact512.bin", &file), STATUS_SUCCESS);
    KT_CHECK_EQ(file.Size, sizeof(payloadB));
    KT_CHECK(memcmp(file.Data, payloadB, sizeof(payloadB)) == 0);

    /* Zero-byte regular file. */
    KT_REQUIRE_EQ(PsInitrdFindFile(archive, arcLen, "empty.txt", &file), STATUS_SUCCESS);
    KT_CHECK_EQ(file.Size, 0u);
    KT_CHECK(file.Data != NULL);

    /* prefix/name with old-GNU "ustar " magic. */
    KT_REQUIRE_EQ(PsInitrdFindFile(archive, arcLen, "bin/tool.elf", &file), STATUS_SUCCESS);
    KT_CHECK_EQ(file.Size, sizeof(payloadA));
    KT_CHECK(memcmp(file.Data, payloadA, sizeof(payloadA)) == 0);

    /* Non-regular entries (dir, symlink) and missing names return NOT_FOUND. */
    KT_CHECK_EQ(PsInitrdFindFile(archive, arcLen, "dir/", &file), STATUS_OBJECT_NAME_NOT_FOUND);
    KT_CHECK_EQ(PsInitrdFindFile(archive, arcLen, "link.elf", &file), STATUS_OBJECT_NAME_NOT_FOUND);
    KT_CHECK_EQ(PsInitrdFindFile(archive, arcLen, "missing.elf", &file),
                STATUS_OBJECT_NAME_NOT_FOUND);
    KT_CHECK(file.Data == NULL && file.Size == 0u);

    /* Valid empty archive (two zero blocks). */
    memset(maxTar, 0, 2u * TAR_BLK);
    KT_CHECK_EQ(PsInitrdFindFile(maxTar, 2u * TAR_BLK, "hello.elf", &file),
                STATUS_OBJECT_NAME_NOT_FOUND);

    /* Full 155-byte prefix + '/' + 100-byte name (no trailing NULs in fields). */
    memset(maxPrefix, 'p', 155u);
    maxPrefix[155] = '\0';
    memset(maxName, 'n', 100u);
    maxName[100] = '\0';
    memcpy(maxFull, maxPrefix, 155u);
    maxFull[155] = '/';
    memcpy(maxFull + 156u, maxName, 100u);
    maxFull[256] = '\0';
    pos          = TarAppendEntry(maxTar, 0u, sizeof(maxTar), maxPrefix, maxName, '0', payloadA,
                                  sizeof(payloadA), 0);
    pos          = TarAppendEof(maxTar, pos, sizeof(maxTar));
    KT_REQUIRE_EQ(PsInitrdFindFile(maxTar, pos, maxFull, &file), STATUS_SUCCESS);
    KT_CHECK_EQ(file.Size, sizeof(payloadA));
    KT_CHECK(memcmp(file.Data, payloadA, sizeof(payloadA)) == 0);
}

static void test_initrd_reject_malformed(void)
{
    UCHAR          archive[4096];
    UCHAR          payload[5] = {'k', 'a', 'm', 'o', 's'};
    PS_INITRD_FILE file       = {NULL, 0u};
    SIZE_T         pos        = 0u;
    SIZE_T         badOff     = 0u;

    pos = TarAppendEntry(archive, 0u, sizeof(archive), NULL, "hello.elf", '0', payload,
                         sizeof(payload), 0);
    pos = TarAppendEof(archive, pos, sizeof(archive));

    /* NULL / empty parameters. */
    KT_CHECK_EQ(PsInitrdFindFile(NULL, pos, "hello.elf", &file), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos, NULL, &file), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos, "", &file), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos, "../evil", &file), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos, "/abs", &file), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos, "hello.elf", NULL), STATUS_INVALID_PARAMETER);

    /* Size violations: zero, too small, non-multiple of 512, truncated payload, single zero EOF. */
    KT_CHECK_EQ(PsInitrdFindFile(archive, 0u, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);
    KT_CHECK_EQ(PsInitrdFindFile(archive, 512u, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos - 1u, "hello.elf", &file),
                STATUS_INVALID_IMAGE_FORMAT);
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos - 2u * TAR_BLK, "hello.elf", &file),
                STATUS_INVALID_IMAGE_FORMAT);
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos - TAR_BLK, "hello.elf", &file),
                STATUS_INVALID_IMAGE_FORMAT);

    /* Bad magic. */
    {
        UCHAR bad[4096];
        memcpy(bad, archive, pos);
        bad[257u] = 'X';
        TarComputeChecksum(bad);
        KT_CHECK_EQ(PsInitrdFindFile(bad, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);
    }

    /* Bad version with POSIX ustar\0 magic. */
    {
        UCHAR bad[4096];
        memcpy(bad, archive, pos);
        bad[263u] = '9';
        bad[264u] = '9';
        TarComputeChecksum(bad);
        KT_CHECK_EQ(PsInitrdFindFile(bad, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);
    }

    /* Bad checksum (single bit flip in header and invalid octal checksum field). */
    {
        UCHAR bad[4096];
        memcpy(bad, archive, pos);
        bad[100u] ^= 1u;
        KT_CHECK_EQ(PsInitrdFindFile(bad, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);
        memcpy(bad, archive, pos);
        memcpy(bad + 148u, "000008\0 ", 8u);
        KT_CHECK_EQ(PsInitrdFindFile(bad, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);
    }

    /* Invalid octal in size: non-octal digit, trailing garbage, binary base-256, huge value. */
    {
        UCHAR bad[4096];
        memcpy(bad, archive, pos);
        bad[124u + 10u] = '8';
        TarComputeChecksum(bad);
        KT_CHECK_EQ(PsInitrdFindFile(bad, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);

        memcpy(bad, archive, pos);
        bad[124u + 11u] = 'x';
        TarComputeChecksum(bad);
        KT_CHECK_EQ(PsInitrdFindFile(bad, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);

        memcpy(bad, archive, pos);
        bad[124u] = 0x80u;
        TarComputeChecksum(bad);
        KT_CHECK_EQ(PsInitrdFindFile(bad, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);

        memcpy(bad, archive, pos);
        TarWriteOctal(bad + 124u, 12u, 0100000u);
        TarComputeChecksum(bad);
        KT_CHECK_EQ(PsInitrdFindFile(bad, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);
    }

    /* Corrupt second entry AFTER a valid matching first entry must still fail. */
    badOff = TarAppendEntry(archive, 0u, sizeof(archive), NULL, "hello.elf", '0', payload,
                            sizeof(payload), 0);
    pos    = TarAppendEntry(archive, badOff, sizeof(archive), NULL, "other.elf", '0', payload,
                            sizeof(payload), 0);
    pos    = TarAppendEof(archive, pos, sizeof(archive));
    archive[badOff + 100u] ^= 1u;
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);

    /* Non-zero byte in second EOF block. */
    pos = TarAppendEntry(archive, 0u, sizeof(archive), NULL, "hello.elf", '0', payload,
                         sizeof(payload), 0);
    pos = TarAppendEof(archive, pos, sizeof(archive));
    archive[pos - 1u] = 1u;
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);
}

static void test_initrd_reject_paths(void)
{
    UCHAR          archive[4096];
    UCHAR          payload[4] = {1u, 2u, 3u, 4u};
    PS_INITRD_FILE file       = {NULL, 0u};
    const char    *badNames[] = {"../evil", "a/../evil", "a/..", "/abs", "./../evil", ""};
    SIZE_T         pos        = 0u;

    for (SIZE_T i = 0u; i < KAMOS_ARRAY_SIZE(badNames); i++) {
        pos = TarAppendEntry(archive, 0u, sizeof(archive), NULL, badNames[i], '0', payload,
                             sizeof(payload), 0);
        pos = TarAppendEof(archive, pos, sizeof(archive));
        KT_CHECK_EQ(PsInitrdFindFile(archive, pos, "hello.elf", &file),
                    STATUS_INVALID_IMAGE_FORMAT);
    }

    /* Symlink with traversal path is also rejected. */
    pos = TarAppendEntry(archive, 0u, sizeof(archive), NULL, "../escape", '2', NULL, 0u, 0);
    pos = TarAppendEof(archive, pos, sizeof(archive));
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);

    /* Bad prefix combinations (leading '/', '..', or leading '/' in name with prefix). */
    pos = TarAppendEntry(archive, 0u, sizeof(archive), "/abs", "hello.elf", '0', payload,
                         sizeof(payload), 0);
    pos = TarAppendEof(archive, pos, sizeof(archive));
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);

    pos = TarAppendEntry(archive, 0u, sizeof(archive), "..", "hello.elf", '0', payload,
                         sizeof(payload), 0);
    pos = TarAppendEof(archive, pos, sizeof(archive));
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);

    pos = TarAppendEntry(archive, 0u, sizeof(archive), "bin", "/hello.elf", '0', payload,
                         sizeof(payload), 0);
    pos = TarAppendEof(archive, pos, sizeof(archive));
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);

    /* Embedded NUL in name field. */
    pos          = TarAppendEntry(archive, 0u, sizeof(archive), NULL, "hello.elf", '0', payload,
                                  sizeof(payload), 0);
    pos          = TarAppendEof(archive, pos, sizeof(archive));
    archive[10u] = 'x';
    TarComputeChecksum(archive);
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos, "hello.elf", &file), STATUS_INVALID_IMAGE_FORMAT);

    /* Embedded NUL in prefix field. */
    pos           = TarAppendEntry(archive, 0u, sizeof(archive), "bin", "hello.elf", '0', payload,
                                   sizeof(payload), 0);
    pos           = TarAppendEof(archive, pos, sizeof(archive));
    archive[350u] = 'x';
    TarComputeChecksum(archive);
    KT_CHECK_EQ(PsInitrdFindFile(archive, pos, "bin/hello.elf", &file),
                STATUS_INVALID_IMAGE_FORMAT);
}

/* ---- ELF64 tests ---- */

static void test_elf_valid(void)
{
    UCHAR        img[12288];
    PS_ELF_IMAGE out;

    ElfBuildValidTwoSeg(img, sizeof(img));
    KT_REQUIRE_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_SUCCESS);
    KT_CHECK_EQ(out.EntryRip, UINT64_C(0x140000000));
    KT_CHECK_EQ(out.SegmentCount, 2u);
    KT_CHECK_EQ(out.Segments[0].PageBase, UINT64_C(0x140000000));
    KT_CHECK_EQ(out.Segments[0].PageCount, 1u);
    KT_CHECK_EQ(out.Segments[0].Prot, MM_PROT_READ | MM_PROT_EXECUTE | MM_PROT_USER);
    KT_CHECK_EQ(out.Segments[1].PageBase, UINT64_C(0x140001000));
    KT_CHECK_EQ(out.Segments[1].PageCount, 2u);
    KT_CHECK_EQ(out.Segments[1].Prot, MM_PROT_READ | MM_PROT_WRITE | MM_PROT_USER);

    /* Congruent non-page-aligned offset/vaddr, pure BSS, benign PT_* headers. */
    ElfInitHeader(img, sizeof(img), UINT64_C(0x140000120), 64u, 6u);
    ElfSetPhdr(img, 64u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);             /* PT_NULL */
    ElfSetPhdr(img, 64u, 1u, 4u, 0u, 0u, 0u, 0u, 0u, 0u);             /* PT_NOTE */
    ElfSetPhdr(img, 64u, 2u, 0x6474E553u, 0x4u, 0u, 0u, 0u, 0u, 8u);  /* PT_GNU_PROPERTY */
    ElfSetPhdr(img, 64u, 3u, 0x6474E551u, 0x6u, 0u, 0u, 0u, 0u, 16u); /* PT_GNU_STACK RW */
    ElfSetPhdr(img, 64u, 4u, 1u, 0x5u, 0x1120u, UINT64_C(0x140000120), 0x40u, 0x40u, 0x1000u);
    ElfSetPhdr(img, 64u, 5u, 1u, 0x6u, 0x2000u, UINT64_C(0x140002000), 0u, 0x2000u, 0x1000u);
    KT_REQUIRE_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_SUCCESS);
    KT_CHECK_EQ(out.SegmentCount, 2u);
    KT_CHECK_EQ(out.Segments[0].PageBase, UINT64_C(0x140000000));
    KT_CHECK_EQ(out.Segments[0].PageCount, 1u);
    KT_CHECK_EQ(out.Segments[1].PageBase, UINT64_C(0x140002000));
    KT_CHECK_EQ(out.Segments[1].PageCount, 2u);

    /* Exact inclusive user-range endpoints PS_USER_FIRST and PS_USER_LAST. */
    ElfInitHeader(img, sizeof(img), PS_USER_FIRST, 64u, 2u);
    ElfSetPhdr(img, 64u, 0u, 1u, 0x5u, 0x1000u, PS_USER_FIRST, 0x10u, 0x10u, 0x1000u);
    ElfSetPhdr(img, 64u, 1u, 1u, 0x6u, 0x2000u, UINT64_C(0x00007FFFFFFEF000), 0x10u, 0x1000u,
               0x1000u);
    KT_REQUIRE_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_SUCCESS);
    KT_CHECK_EQ(out.Segments[1].PageBase, UINT64_C(0x00007FFFFFFEF000));
    KT_CHECK_EQ(out.Segments[1].PageCount, 1u);
}

static void test_elf_reject_headers_and_types(void)
{
    UCHAR        img[12288];
    PS_ELF_IMAGE out;

    ElfBuildValidTwoSeg(img, sizeof(img));
    KT_CHECK_EQ(PsElfParseImage(NULL, sizeof(img), &out), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), NULL), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(PsElfParseImage(img, 63u, &out), STATUS_INVALID_IMAGE_FORMAT);

    /* Bad magic, 32-bit, big-endian, EI_VERSION, ET_DYN, machine, e_version, ehsize, phentsize. */
    img[0] = 0u;
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    img[4] = 1u; /* ELFCLASS32 */
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    img[5] = 2u; /* ELFDATA2MSB */
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    img[6] = 2u; /* invalid EI_VERSION */
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfPutU16(img + 16u, 3u); /* ET_DYN */
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfPutU16(img + 18u, 3u); /* EM_386 */
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfPutU32(img + 20u, 2u); /* e_version */
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfPutU16(img + 52u, 60u); /* e_ehsize < 64 */
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfPutU16(img + 52u, (USHORT)(sizeof(img) + 1u)); /* e_ehsize > ImageSize */
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfPutU16(img + 54u, 52u); /* e_phentsize != 56 */
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    /* phoff wrap and zero/excessive phnum. */
    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfPutU64(img + 32u, UINT64_MAX - 10u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfInitHeader(img, sizeof(img), UINT64_C(0x140000000), 64u, 0u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfInitHeader(img, sizeof(img), UINT64_C(0x140000000), 64u, 33u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    /* Zero PT_LOAD segments (only PT_NULL). */
    ElfInitHeader(img, sizeof(img), UINT64_C(0x140000000), 64u, 1u);
    ElfSetPhdr(img, 64u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    /* Prohibited segment types: PT_DYNAMIC, PT_INTERP, PT_SHLIB, PT_TLS, exec PT_GNU_STACK. */
    {
        const ULONG badTypes[] = {2u, 3u, 5u, 7u, 0x12345678u};
        for (SIZE_T i = 0u; i < KAMOS_ARRAY_SIZE(badTypes); i++) {
            ElfInitHeader(img, sizeof(img), UINT64_C(0x140000000), 64u, 2u);
            ElfSetPhdr(img, 64u, 0u, 1u, 0x5u, 0x1000u, UINT64_C(0x140000000), 0x40u, 0x40u,
                       0x1000u);
            ElfSetPhdr(img, 64u, 1u, badTypes[i], 0x4u, 0x1000u, UINT64_C(0x140010000), 0x10u,
                       0x10u, 8u);
            KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);
        }
    }
    ElfInitHeader(img, sizeof(img), UINT64_C(0x140000000), 64u, 2u);
    ElfSetPhdr(img, 64u, 0u, 1u, 0x5u, 0x1000u, UINT64_C(0x140000000), 0x40u, 0x40u, 0x1000u);
    ElfSetPhdr(img, 64u, 1u, 0x6474E551u, 0x7u, 0u, 0u, 0u, 0u, 16u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);
}

static void test_elf_reject_segments_and_entry(void)
{
    UCHAR        img[12288];
    PS_ELF_IMAGE out;

    /* W+X rejected. */
    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfSetPhdr(img, 64u, 0u, 1u, 0x7u, 0x1000u, UINT64_C(0x140000000), 0x40u, 0x40u, 0x1000u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    /* Unreadable (X-only) and unknown flag bit rejected. */
    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfSetPhdr(img, 64u, 0u, 1u, 0x1u, 0x1000u, UINT64_C(0x140000000), 0x40u, 0x40u, 0x1000u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfSetPhdr(img, 64u, 0u, 1u, 0xDu, 0x1000u, UINT64_C(0x140000000), 0x40u, 0x40u, 0x1000u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    /* p_filesz > p_memsz and p_memsz == 0. */
    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfSetPhdr(img, 64u, 1u, 1u, 0x6u, 0x2000u, UINT64_C(0x140001000), 0x100u, 0x40u, 0x1000u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfSetPhdr(img, 64u, 1u, 1u, 0x6u, 0x2000u, UINT64_C(0x140001000), 0u, 0u, 0x1000u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    /* Truncated file payload and p_offset + p_filesz wrap. */
    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfSetPhdr(img, 64u, 1u, 1u, 0x6u, 0x2000u, UINT64_C(0x140001000), 0x2000u, 0x2000u, 0x1000u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfSetPhdr(img, 64u, 1u, 1u, 0x6u, UINT64_MAX - 15u, UINT64_C(0x140001000), 32u, 32u, 0x1000u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    /* Forbidden VAs: null guard, kernel half, top guard, non-canonical, crossing top guard, wrap.
     */
    {
        const ULONG64 badVaddrs[] = {UINT64_C(0x0),
                                     UINT64_C(0xF000),
                                     UINT64_C(0x00007FFFFFFF0000),
                                     UINT64_C(0x0000800000000000),
                                     UINT64_C(0xFFFF800000000000),
                                     UINT64_C(0xFFFFFFFF80100000)};
        for (SIZE_T i = 0u; i < KAMOS_ARRAY_SIZE(badVaddrs); i++) {
            ElfInitHeader(img, sizeof(img), badVaddrs[i], 64u, 1u);
            ElfSetPhdr(img, 64u, 0u, 1u, 0x5u, 0x1000u, badVaddrs[i], 0x40u, 0x40u, 0x1000u);
            KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);
        }
    }
    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfSetPhdr(img, 64u, 1u, 1u, 0x6u, 0x2000u, UINT64_C(0x00007FFFFFFEF000), 0x10u, 0x1001u,
               0x1000u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfSetPhdr(img, 64u, 1u, 1u, 0x6u, 0x2000u, UINT64_C(0x140001000), 0x10u, UINT64_MAX - 0x1000u,
               0x1000u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    /* Same-page overlap between RX and RW segments rejected. */
    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfSetPhdr(img, 64u, 1u, 1u, 0x6u, 0x1100u, UINT64_C(0x140000100), 0x20u, 0x20u, 0x1000u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    /* Misaligned p_offset/p_vaddr modulo 4096 and non-power-of-two p_align. */
    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfSetPhdr(img, 64u, 0u, 1u, 0x5u, 0x1080u, UINT64_C(0x140000000), 0x40u, 0x40u, 0x1000u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfSetPhdr(img, 64u, 0u, 1u, 0x5u, 0x1000u, UINT64_C(0x140000000), 0x40u, 0x40u, 0x1500u);
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    /* Entry in non-executable RW segment, in BSS (>= p_filesz), or outside segments. */
    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfPutU64(img + 24u, UINT64_C(0x140001000));
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfSetPhdr(img, 64u, 0u, 1u, 0x5u, 0x1000u, UINT64_C(0x140000000), 0x20u, 0x100u, 0x1000u);
    ElfPutU64(img + 24u, UINT64_C(0x140000040));
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    ElfBuildValidTwoSeg(img, sizeof(img));
    ElfPutU64(img + 24u, UINT64_C(0x140050000));
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);

    /* Too many PT_LOAD segments (> PS_ELF_MAX_SEGMENTS). */
    ElfInitHeader(img, sizeof(img), UINT64_C(0x140000000), 64u, PS_ELF_MAX_SEGMENTS + 1u);
    for (USHORT i = 0u; i <= PS_ELF_MAX_SEGMENTS; i++) {
        ULONG64 va = UINT64_C(0x140000000) + (ULONG64)i * 0x1000u;
        ElfSetPhdr(img, 64u, i, 1u, (i == 0u) ? 0x5u : 0x6u, 0x1000u, va, 0x10u, 0x10u, 0x1000u);
    }
    KT_CHECK_EQ(PsElfParseImage(img, sizeof(img), &out), STATUS_INVALID_IMAGE_FORMAT);
}

/* ---- syscall decoder tests ---- */

static void test_scdecode_table_and_rax(void)
{
    PS_SYSCALL_DESC d;

    KT_CHECK_EQ(PS_SYSCALL_FMASK, UINT64_C(0x44700));
    KT_CHECK_EQ(PsSyscallDecode(0u, NULL), STATUS_INVALID_PARAMETER);

    /* CORE service 0 is always present. */
    KT_REQUIRE_EQ(PsSyscallDecode(KAMOS_SYS_TERMINATE_PROCESS, &d), STATUS_SUCCESS);
    KT_CHECK_EQ(d.Number, 0u);
    KT_CHECK_EQ(d.ArgCount, 1u);
    KT_CHECK_EQ(d.StackArgCount, 0u);
    KT_CHECK_EQ(d.StackArgBytes, 0u);
    KT_CHECK_EQ(d.IsKtest, false);

#if KAMOS_KTEST
    KT_CHECK_EQ(KAMOS_SYSCALL_COUNT, 6u);

    KT_REQUIRE_EQ(PsSyscallDecode(KAMOS_SYS_TEST_PING, &d), STATUS_SUCCESS);
    KT_CHECK_EQ(d.Number, 1u);
    KT_CHECK_EQ(d.ArgCount, 2u);
    KT_CHECK_EQ(d.StackArgCount, 0u);
    KT_CHECK_EQ(d.IsKtest, true);

    KT_REQUIRE_EQ(PsSyscallDecode(KAMOS_SYS_TEST_STACK_ARGS, &d), STATUS_SUCCESS);
    KT_CHECK_EQ(d.Number, 2u);
    KT_CHECK_EQ(d.ArgCount, 6u);
    KT_CHECK_EQ(d.StackArgCount, 2u);
    KT_CHECK_EQ(d.StackArgBytes, 16u);
    KT_CHECK_EQ(d.IsKtest, true);

    KT_REQUIRE_EQ(PsSyscallDecode(KAMOS_SYS_TEST_PROBE_READ, &d), STATUS_SUCCESS);
    KT_CHECK_EQ(d.ArgCount, 2u);
    KT_CHECK_EQ(d.IsKtest, true);

    KT_REQUIRE_EQ(PsSyscallDecode(KAMOS_SYS_DEBUG_WRITE, &d), STATUS_SUCCESS);
    KT_CHECK_EQ(d.ArgCount, 2u);
    KT_CHECK_EQ(d.IsKtest, true);

    KT_REQUIRE_EQ(PsSyscallDecode(KAMOS_SYS_TEST_BAD_SYSRET_RIP, &d), STATUS_SUCCESS);
    KT_CHECK_EQ(d.ArgCount, 1u);
    KT_CHECK_EQ(d.IsKtest, true);
#else
    KT_CHECK_EQ(KAMOS_SYSCALL_COUNT, 1u);
    for (ULONG64 n = 1u; n <= 5u; n++) {
        KT_CHECK_EQ(PsSyscallDecode(n, &d), STATUS_NOT_IMPLEMENTED);
    }
#endif

    /* Nonzero upper 32 bits of rax -> STATUS_INVALID_PARAMETER (answer 2b). */
    KT_CHECK_EQ(PsSyscallDecode(UINT64_C(1) << 32u, &d), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(PsSyscallDecode(UINT64_C(0xFFFFFFFF00000000), &d), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(PsSyscallDecode((UINT64_C(1) << 63u) | 0u, &d), STATUS_INVALID_PARAMETER);
    KT_CHECK_EQ(PsSyscallDecode((UINT64_C(1) << 32u) | 1u, &d), STATUS_INVALID_PARAMETER);

    /* Out-of-range service numbers -> STATUS_NOT_IMPLEMENTED (answer 2a). */
    KT_CHECK_EQ(PsSyscallDecode(KAMOS_SYSCALL_COUNT, &d), STATUS_NOT_IMPLEMENTED);
    KT_CHECK_EQ(PsSyscallDecode(6u, &d), STATUS_NOT_IMPLEMENTED);
    KT_CHECK_EQ(PsSyscallDecode(100u, &d), STATUS_NOT_IMPLEMENTED);
    KT_CHECK_EQ(PsSyscallDecode(UINT64_C(0xFFFFFFFF), &d), STATUS_NOT_IMPLEMENTED);
}

static void test_scdecode_rip_rflags_and_stub(void)
{
    ULONG service                   = 0u;
    UCHAR stub[PS_SYSCALL_STUB_LEN] = {0x4Cu, 0x8Bu, 0xD1u, 0xB8u, 0u,   0u,
                                       0u,    0u,    0x0Fu, 0x05u, 0xC3u};

    /* Canonical user-range RIP bounds (ADR-0005 / ADR-0006 amendment). */
    KT_CHECK_EQ(PsSyscallValidateReturnRip(UINT64_C(0x0000000000010000)), true);
    KT_CHECK_EQ(PsSyscallValidateReturnRip(UINT64_C(0x0000000140000000)), true);
    KT_CHECK_EQ(PsSyscallValidateReturnRip(UINT64_C(0x00007FFFFFFEFFFF)), true);
    KT_CHECK_EQ(PsSyscallValidateReturnRip(UINT64_C(0x0000000000000000)), false);
    KT_CHECK_EQ(PsSyscallValidateReturnRip(UINT64_C(0x000000000000FFFF)), false);
    KT_CHECK_EQ(PsSyscallValidateReturnRip(UINT64_C(0x00007FFFFFFF0000)), false);
    KT_CHECK_EQ(PsSyscallValidateReturnRip(UINT64_C(0x0000800000000000)), false);
    KT_CHECK_EQ(PsSyscallValidateReturnRip(UINT64_C(0xFFFF7FFFFFFFFFFF)), false);
    KT_CHECK_EQ(PsSyscallValidateReturnRip(UINT64_C(0xFFFF800000000000)), false);
    KT_CHECK_EQ(PsSyscallValidateReturnRip(UINT64_C(0xFFFFFFFF80000000)), false);
    KT_CHECK_EQ(PsSyscallValidateReturnRip(UINT64_C(0xFFFFFFFFFFFFFFFF)), false);

    /* RFLAGS sanitizer clears TF, IOPL, NT, RF, VM, AC; forces bit 1 and IF. */
    KT_CHECK_EQ(PsSyscallSanitizeRflags(0u), UINT64_C(0x202));
    KT_CHECK_EQ(PsSyscallSanitizeRflags(PS_RFLAGS_TF | PS_RFLAGS_IOPL_MASK | PS_RFLAGS_NT |
                                        PS_RFLAGS_RF | PS_RFLAGS_VM | PS_RFLAGS_AC),
                UINT64_C(0x202));
    {
        ULONG64 arith = UINT64_C(0x0001 | 0x0004 | 0x0010 | 0x0040 | 0x0080 | 0x0400 | 0x0800);
        ULONG64 dirty = arith | PS_RFLAGS_TF | PS_RFLAGS_IOPL_MASK | PS_RFLAGS_NT | PS_RFLAGS_RF |
                        PS_RFLAGS_VM | PS_RFLAGS_AC;
        KT_CHECK_EQ(PsSyscallSanitizeRflags(dirty), arith | UINT64_C(0x202));
    }

    /* Stub matcher: exact 11-byte ADR-0006 shape with little-endian imm32. */
    for (ULONG n = 0u; n <= 5u; n++) {
        stub[4] = (UCHAR)n;
        KT_CHECK_EQ(PsSyscallCheckStubBytes(stub, sizeof(stub), &service), true);
        KT_CHECK_EQ(service, n);
    }
    stub[4] = 0x78u;
    stub[5] = 0x56u;
    stub[6] = 0x34u;
    stub[7] = 0x12u;
    KT_CHECK_EQ(PsSyscallCheckStubBytes(stub, sizeof(stub), &service), true);
    KT_CHECK_EQ(service, 0x12345678u);
    KT_CHECK_EQ(PsSyscallCheckStubBytes(stub, sizeof(stub), NULL), true);

    /* Reject NULL, wrong length, and tampered opcodes. */
    KT_CHECK_EQ(PsSyscallCheckStubBytes(NULL, sizeof(stub), &service), false);
    KT_CHECK_EQ(PsSyscallCheckStubBytes(stub, sizeof(stub) - 1u, &service), false);
    KT_CHECK_EQ(PsSyscallCheckStubBytes(stub, sizeof(stub) + 1u, &service), false);
    {
        const SIZE_T opcodeIdx[] = {0u, 1u, 2u, 3u, 8u, 9u, 10u};
        for (SIZE_T i = 0u; i < KAMOS_ARRAY_SIZE(opcodeIdx); i++) {
            UCHAR bad[PS_SYSCALL_STUB_LEN];
            memcpy(bad, stub, sizeof(bad));
            bad[opcodeIdx[i]] ^= 0xFFu;
            KT_CHECK_EQ(PsSyscallCheckStubBytes(bad, sizeof(bad), &service), false);
        }
    }
}

static const kt_case g_cases[] = {
    KT_CASE("ps", test_initrd_valid_and_lookup),
    KT_CASE("ps", test_initrd_reject_malformed),
    KT_CASE("ps", test_initrd_reject_paths),
    KT_CASE("ps", test_elf_valid),
    KT_CASE("ps", test_elf_reject_headers_and_types),
    KT_CASE("ps", test_elf_reject_segments_and_entry),
    KT_CASE("ps", test_scdecode_table_and_rax),
    KT_CASE("ps", test_scdecode_rip_rflags_and_stub),
};

int main(void)
{
    unsigned fails = kt_run(g_cases, KAMOS_ARRAY_SIZE(g_cases));
    return fails == 0u ? 0 : 1;
}

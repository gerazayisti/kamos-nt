/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Strict static ELF64 PT_LOAD image validator (W3-A07 Slice 1).
 * Owner: A07.
 *
 * Pure freestanding C11 with zero dynamic allocation and explicit little-endian
 * field reads (no unaligned struct casts). Rejects dynamic/TLS/interp headers,
 * W+X segments, overlapping page ranges, integer wrap, non-user addresses, and
 * entry points outside file-backed executable segments.
 */
#include "ps_internal.h"

#define PS_ELF_EHDR_SIZE 64u
#define PS_ELF_PHDR_SIZE 56u
#define PS_ELF_MAX_PHNUM 32u

#define PS_EI_CLASS    4u
#define PS_EI_DATA     5u
#define PS_EI_VERSION  6u
#define PS_ELFCLASS64  2u
#define PS_ELFDATA2LSB 1u
#define PS_EV_CURRENT  1u
#define PS_ET_EXEC     2u
#define PS_EM_X86_64   62u

#define PS_PT_NULL         0u
#define PS_PT_LOAD         1u
#define PS_PT_NOTE         4u
#define PS_PT_GNU_STACK    0x6474E551u
#define PS_PT_GNU_PROPERTY 0x6474E553u

#define PS_PF_X 0x1u
#define PS_PF_W 0x2u
#define PS_PF_R 0x4u

#define PS_PAGE_MASK ((ULONG64)PAGE_SIZE - 1u)

static USHORT PsElfReadU16(const UCHAR *P)
{
    return (USHORT)((USHORT)P[0] | (USHORT)((USHORT)P[1] << 8u));
}

static ULONG PsElfReadU32(const UCHAR *P)
{
    return (ULONG)P[0] | ((ULONG)P[1] << 8u) | ((ULONG)P[2] << 16u) | ((ULONG)P[3] << 24u);
}

static ULONG64 PsElfReadU64(const UCHAR *P)
{
    return (ULONG64)PsElfReadU32(P) | ((ULONG64)PsElfReadU32(P + 4u) << 32u);
}

static void PsElfResetImage(PS_ELF_IMAGE *Out)
{
    Out->EntryRip     = 0u;
    Out->SegmentCount = 0u;
    for (ULONG i = 0u; i < PS_ELF_MAX_SEGMENTS; i++) {
        Out->Segments[i].Vaddr      = 0u;
        Out->Segments[i].FileOffset = 0u;
        Out->Segments[i].FileSize   = 0u;
        Out->Segments[i].MemSize    = 0u;
        Out->Segments[i].PageBase   = 0u;
        Out->Segments[i].PageCount  = 0u;
        Out->Segments[i].Prot       = 0u;
    }
}

static BOOLEAN PsElfCheckHeader(const UCHAR *Bytes, SIZE_T ImageSize, ULONG64 *EntryOut,
                                ULONG64 *PhoffOut, USHORT *PhnumOut)
{
    USHORT  eType      = 0u;
    USHORT  eMachine   = 0u;
    ULONG   eVersion   = 0u;
    ULONG64 eEntry     = 0u;
    ULONG64 ePhoff     = 0u;
    USHORT  eEhsize    = 0u;
    USHORT  ePhentsize = 0u;
    USHORT  ePhnum     = 0u;
    ULONG64 phBytes    = 0u;

    if (ImageSize < PS_ELF_EHDR_SIZE) {
        return false;
    }
    if (Bytes[0] != 0x7Fu || Bytes[1] != (UCHAR)'E' || Bytes[2] != (UCHAR)'L' ||
        Bytes[3] != (UCHAR)'F') {
        return false;
    }
    if (Bytes[PS_EI_CLASS] != PS_ELFCLASS64 || Bytes[PS_EI_DATA] != PS_ELFDATA2LSB ||
        Bytes[PS_EI_VERSION] != PS_EV_CURRENT) {
        return false;
    }

    eType      = PsElfReadU16(Bytes + 16u);
    eMachine   = PsElfReadU16(Bytes + 18u);
    eVersion   = PsElfReadU32(Bytes + 20u);
    eEntry     = PsElfReadU64(Bytes + 24u);
    ePhoff     = PsElfReadU64(Bytes + 32u);
    eEhsize    = PsElfReadU16(Bytes + 52u);
    ePhentsize = PsElfReadU16(Bytes + 54u);
    ePhnum     = PsElfReadU16(Bytes + 56u);

    if (eType != PS_ET_EXEC || eMachine != PS_EM_X86_64 || eVersion != PS_EV_CURRENT) {
        return false;
    }
    if (eEhsize < PS_ELF_EHDR_SIZE || (SIZE_T)eEhsize > ImageSize) {
        return false;
    }
    if (ePhentsize != PS_ELF_PHDR_SIZE || ePhnum == 0u || ePhnum > PS_ELF_MAX_PHNUM) {
        return false;
    }
    if (ePhoff < (ULONG64)eEhsize || ePhoff > (ULONG64)ImageSize) {
        return false;
    }
    phBytes = (ULONG64)ePhnum * (ULONG64)PS_ELF_PHDR_SIZE;
    if (phBytes > (ULONG64)ImageSize - ePhoff) {
        return false;
    }

    *EntryOut = eEntry;
    *PhoffOut = ePhoff;
    *PhnumOut = ePhnum;
    return true;
}

static BOOLEAN PsElfParseLoadSegment(const UCHAR *Ph, SIZE_T ImageSize,
                                     const PS_ELF_SEGMENT *Existing, ULONG ExistingCount,
                                     PS_ELF_SEGMENT *SegOut)
{
    ULONG   pFlags   = PsElfReadU32(Ph + 4u);
    ULONG64 pOffset  = PsElfReadU64(Ph + 8u);
    ULONG64 pVaddr   = PsElfReadU64(Ph + 16u);
    ULONG64 pFilesz  = PsElfReadU64(Ph + 32u);
    ULONG64 pMemsz   = PsElfReadU64(Ph + 40u);
    ULONG64 pAlign   = PsElfReadU64(Ph + 48u);
    ULONG64 lastByte = 0u;
    ULONG64 pageBase = 0u;
    ULONG64 lastPage = 0u;
    ULONG64 pagesU64 = 0u;
    ULONG   prot     = 0u;

    if (ExistingCount >= PS_ELF_MAX_SEGMENTS) {
        return false;
    }
    if (pMemsz == 0u || pFilesz > pMemsz) {
        return false;
    }
    if (pOffset > (ULONG64)ImageSize || pFilesz > (ULONG64)ImageSize - pOffset) {
        return false;
    }
    if (pVaddr < PS_USER_FIRST || pVaddr > PS_USER_LAST) {
        return false;
    }
    if (pMemsz - 1u > PS_USER_LAST - pVaddr) {
        return false;
    }
    if ((pFlags & ~(PS_PF_R | PS_PF_W | PS_PF_X)) != 0u) {
        return false;
    }
    if ((pFlags & PS_PF_R) == 0u) {
        return false;
    }
    /* Strict W^X: reject segments that are both writable and executable. */
    if ((pFlags & PS_PF_W) != 0u && (pFlags & PS_PF_X) != 0u) {
        return false;
    }
    if ((pOffset & PS_PAGE_MASK) != (pVaddr & PS_PAGE_MASK)) {
        return false;
    }
    if (pAlign != 0u && (pAlign & (pAlign - 1u)) != 0u) {
        return false;
    }

    lastByte = pVaddr + (pMemsz - 1u);
    pageBase = pVaddr & ~PS_PAGE_MASK;
    lastPage = lastByte & ~PS_PAGE_MASK;
    pagesU64 = ((lastPage - pageBase) >> PAGE_SHIFT) + 1u;
    if (pagesU64 > (ULONG64)SIZE_MAX) {
        return false;
    }

    for (ULONG j = 0u; j < ExistingCount; j++) {
        ULONG64 prevBase = Existing[j].PageBase;
        ULONG64 prevLast = prevBase + ((ULONG64)(Existing[j].PageCount - 1u) << PAGE_SHIFT);
        if (pageBase <= prevLast && prevBase <= lastPage) {
            return false;
        }
    }

    prot = MM_PROT_READ | MM_PROT_USER;
    if ((pFlags & PS_PF_W) != 0u) {
        prot |= MM_PROT_WRITE;
    }
    if ((pFlags & PS_PF_X) != 0u) {
        prot |= MM_PROT_EXECUTE;
    }

    SegOut->Vaddr      = pVaddr;
    SegOut->FileOffset = pOffset;
    SegOut->FileSize   = pFilesz;
    SegOut->MemSize    = pMemsz;
    SegOut->PageBase   = pageBase;
    SegOut->PageCount  = (SIZE_T)pagesU64;
    SegOut->Prot       = prot;
    return true;
}

NTSTATUS PsElfParseImage(const void *Image, SIZE_T ImageSize, PS_ELF_IMAGE *Out)
{
    const UCHAR *bytes = (const UCHAR *)Image;
    PS_ELF_IMAGE parsed;
    ULONG64      eEntry     = 0u;
    ULONG64      ePhoff     = 0u;
    USHORT       ePhnum     = 0u;
    BOOLEAN      entryValid = false;

    if (Out == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    PsElfResetImage(Out);

    if (Image == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    if (!PsElfCheckHeader(bytes, ImageSize, &eEntry, &ePhoff, &ePhnum)) {
        return STATUS_INVALID_IMAGE_FORMAT;
    }

    PsElfResetImage(&parsed);
    parsed.EntryRip = eEntry;

    for (USHORT i = 0u; i < ePhnum; i++) {
        const UCHAR *ph    = bytes + (SIZE_T)ePhoff + (SIZE_T)i * PS_ELF_PHDR_SIZE;
        ULONG        pType = PsElfReadU32(ph);

        if (pType == PS_PT_LOAD) {
            if (!PsElfParseLoadSegment(ph, ImageSize, parsed.Segments, parsed.SegmentCount,
                                       &parsed.Segments[parsed.SegmentCount])) {
                return STATUS_INVALID_IMAGE_FORMAT;
            }
            parsed.SegmentCount++;
        } else if (pType == PS_PT_NULL || pType == PS_PT_NOTE || pType == PS_PT_GNU_PROPERTY) {
            continue;
        } else if (pType == PS_PT_GNU_STACK) {
            ULONG pFlags = PsElfReadU32(ph + 4u);
            if ((pFlags & PS_PF_X) != 0u) {
                return STATUS_INVALID_IMAGE_FORMAT;
            }
        } else {
            return STATUS_INVALID_IMAGE_FORMAT;
        }
    }

    if (parsed.SegmentCount == 0u) {
        return STATUS_INVALID_IMAGE_FORMAT;
    }

    for (ULONG i = 0u; i < parsed.SegmentCount; i++) {
        const PS_ELF_SEGMENT *seg = &parsed.Segments[i];
        if ((seg->Prot & MM_PROT_EXECUTE) != 0u && eEntry >= seg->Vaddr &&
            (eEntry - seg->Vaddr) < seg->FileSize) {
            entryValid = true;
            break;
        }
    }
    if (!entryValid) {
        return STATUS_INVALID_IMAGE_FORMAT;
    }

    *Out = parsed;
    return STATUS_SUCCESS;
}

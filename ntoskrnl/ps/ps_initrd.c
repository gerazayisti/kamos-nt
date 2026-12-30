/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Read-only POSIX.1-2017 ustar initrd archive parser (W3-A07 Slice 1).
 * Owner: A07.
 *
 * Pure freestanding C11 with zero dynamic allocation. Every header in the
 * archive is validated through the double-zero end-of-archive marker even
 * after a match is found, so trailing corruption or path traversal entries
 * are rejected fail-closed.
 */
#include "ps_internal.h"

#define PS_USTAR_BLOCK_SIZE  512u
#define PS_USTAR_NAME_OFF    0u
#define PS_USTAR_NAME_LEN    100u
#define PS_USTAR_SIZE_OFF    124u
#define PS_USTAR_SIZE_LEN    12u
#define PS_USTAR_CHKSUM_OFF  148u
#define PS_USTAR_CHKSUM_LEN  8u
#define PS_USTAR_TYPE_OFF    156u
#define PS_USTAR_MAGIC_OFF   257u
#define PS_USTAR_MAGIC_LEN   6u
#define PS_USTAR_VERSION_OFF 263u
#define PS_USTAR_PREFIX_OFF  345u
#define PS_USTAR_PREFIX_LEN  155u
#define PS_USTAR_PATH_CAP    (PS_USTAR_PREFIX_LEN + 1u + PS_USTAR_NAME_LEN + 1u)

static BOOLEAN PsUstarIsZeroBlock(const UCHAR *Block)
{
    for (SIZE_T i = 0u; i < PS_USTAR_BLOCK_SIZE; i++) {
        if (Block[i] != 0u) {
            return false;
        }
    }
    return true;
}

static BOOLEAN PsUstarBytesEqual(const UCHAR *A, const char *B, SIZE_T Len)
{
    for (SIZE_T i = 0u; i < Len; i++) {
        if (A[i] != (UCHAR)B[i]) {
            return false;
        }
    }
    return true;
}

static BOOLEAN PsUstarCheckMagic(const UCHAR *Hdr)
{
    const UCHAR *magic   = Hdr + PS_USTAR_MAGIC_OFF;
    const UCHAR *version = Hdr + PS_USTAR_VERSION_OFF;

    if (PsUstarBytesEqual(magic, "ustar\0", PS_USTAR_MAGIC_LEN)) {
        return version[0] == (UCHAR)'0' && version[1] == (UCHAR)'0';
    }
    if (PsUstarBytesEqual(magic, "ustar ", PS_USTAR_MAGIC_LEN)) {
        return (version[0] == (UCHAR)' ' && version[1] == 0u) ||
               (version[0] == (UCHAR)'0' && version[1] == (UCHAR)'0');
    }
    return false;
}

static BOOLEAN PsUstarParseOctal(const UCHAR *Field, SIZE_T Len, ULONG64 *Out)
{
    SIZE_T  i        = 0u;
    ULONG64 val      = 0u;
    BOOLEAN hasDigit = false;

    while (i < Len && Field[i] == (UCHAR)' ') {
        i++;
    }
    while (i < Len && Field[i] >= (UCHAR)'0' && Field[i] <= (UCHAR)'7') {
        ULONG64 digit = (ULONG64)(Field[i] - (UCHAR)'0');
        if (val > (UINT64_MAX - digit) / 8u) {
            return false;
        }
        val      = val * 8u + digit;
        hasDigit = true;
        i++;
    }
    if (!hasDigit) {
        return false;
    }
    while (i < Len) {
        if (Field[i] != 0u && Field[i] != (UCHAR)' ') {
            return false;
        }
        i++;
    }
    *Out = val;
    return true;
}

static BOOLEAN PsUstarVerifyChecksum(const UCHAR *Hdr)
{
    ULONG64 expected = 0u;
    ULONG64 actual   = 0u;

    if (!PsUstarParseOctal(Hdr + PS_USTAR_CHKSUM_OFF, PS_USTAR_CHKSUM_LEN, &expected)) {
        return false;
    }
    for (SIZE_T i = 0u; i < PS_USTAR_BLOCK_SIZE; i++) {
        if (i >= PS_USTAR_CHKSUM_OFF && i < PS_USTAR_CHKSUM_OFF + PS_USTAR_CHKSUM_LEN) {
            actual += (ULONG64)(UCHAR)' ';
        } else {
            actual += (ULONG64)Hdr[i];
        }
    }
    return actual == expected;
}

/*
 * Measures a NUL-padded ustar string field and rejects any non-zero byte after
 * the first NUL (embedded NUL smuggling).
 */
static BOOLEAN PsUstarFieldLength(const UCHAR *Field, SIZE_T Cap, SIZE_T *LenOut)
{
    SIZE_T len = Cap;

    for (SIZE_T i = 0u; i < Cap; i++) {
        if (Field[i] == 0u) {
            len = i;
            for (SIZE_T j = i + 1u; j < Cap; j++) {
                if (Field[j] != 0u) {
                    return false;
                }
            }
            break;
        }
    }
    *LenOut = len;
    return true;
}

static BOOLEAN PsUstarIsSafePath(const char *Path, SIZE_T Len)
{
    SIZE_T i = 0u;

    if (Len == 0u || Path[0] == '/') {
        return false;
    }
    while (i < Len) {
        SIZE_T start = i;
        while (i < Len && Path[i] != '/') {
            i++;
        }
        SIZE_T compLen = i - start;
        if (compLen == 2u && Path[start] == '.' && Path[start + 1u] == '.') {
            return false;
        }
        if (i < Len) {
            i++;
        }
    }
    return true;
}

static void PsUstarStripLeadingDotSlash(const char **Path, SIZE_T *Len)
{
    while (*Len >= 2u && (*Path)[0] == '.' && (*Path)[1] == '/') {
        *Path += 2u;
        *Len -= 2u;
    }
}

static BOOLEAN PsUstarBuildPath(const UCHAR *Hdr, char Out[PS_USTAR_PATH_CAP], SIZE_T *LenOut)
{
    SIZE_T nameLen   = 0u;
    SIZE_T prefixLen = 0u;
    SIZE_T pos       = 0u;

    if (!PsUstarFieldLength(Hdr + PS_USTAR_NAME_OFF, PS_USTAR_NAME_LEN, &nameLen) ||
        !PsUstarFieldLength(Hdr + PS_USTAR_PREFIX_OFF, PS_USTAR_PREFIX_LEN, &prefixLen)) {
        return false;
    }
    if (nameLen == 0u) {
        return false;
    }
    /* Reject a leading slash in name even when prefix is non-empty. */
    if (Hdr[PS_USTAR_NAME_OFF] == (UCHAR)'/') {
        return false;
    }
    if (prefixLen > 0u) {
        for (SIZE_T i = 0u; i < prefixLen; i++) {
            Out[pos++] = (char)Hdr[PS_USTAR_PREFIX_OFF + i];
        }
        Out[pos++] = '/';
    }
    for (SIZE_T i = 0u; i < nameLen; i++) {
        Out[pos++] = (char)Hdr[PS_USTAR_NAME_OFF + i];
    }
    Out[pos] = '\0';

    if (!PsUstarIsSafePath(Out, pos)) {
        return false;
    }
    *LenOut = pos;
    return true;
}

static BOOLEAN PsUstarNamesMatch(const char *A, SIZE_T ALen, const char *B, SIZE_T BLen)
{
    PsUstarStripLeadingDotSlash(&A, &ALen);
    PsUstarStripLeadingDotSlash(&B, &BLen);

    if (ALen == 0u || ALen != BLen) {
        return false;
    }
    for (SIZE_T i = 0u; i < ALen; i++) {
        if (A[i] != B[i]) {
            return false;
        }
    }
    return true;
}

static BOOLEAN PsUstarCallerNameLen(const char *Name, SIZE_T *LenOut)
{
    SIZE_T len = 0u;

    if (Name == NULL || Name[0] == '\0') {
        return false;
    }
    while (Name[len] != '\0') {
        len++;
        if (len >= PS_USTAR_PATH_CAP) {
            return false;
        }
    }
    if (!PsUstarIsSafePath(Name, len)) {
        return false;
    }
    *LenOut = len;
    return true;
}

NTSTATUS PsInitrdFindFile(const void *Archive, SIZE_T ArchiveSize, const char *Name,
                          PS_INITRD_FILE *Out)
{
    const UCHAR *base       = (const UCHAR *)Archive;
    const UCHAR *matchData  = NULL;
    SIZE_T       matchSize  = 0u;
    SIZE_T       targetLen  = 0u;
    SIZE_T       offset     = 0u;
    BOOLEAN      found      = false;
    BOOLEAN      sawTrailer = false;

    if (Out == NULL) {
        return STATUS_INVALID_PARAMETER;
    }
    Out->Data = NULL;
    Out->Size = 0u;

    if (Archive == NULL || !PsUstarCallerNameLen(Name, &targetLen)) {
        return STATUS_INVALID_PARAMETER;
    }
    if (ArchiveSize < 2u * PS_USTAR_BLOCK_SIZE || (ArchiveSize % PS_USTAR_BLOCK_SIZE) != 0u) {
        return STATUS_INVALID_IMAGE_FORMAT;
    }

    while (offset < ArchiveSize) {
        const UCHAR *hdr = base + offset;
        char         pathBuf[PS_USTAR_PATH_CAP];
        SIZE_T       pathLen       = 0u;
        ULONG64      fileSize      = 0u;
        SIZE_T       payloadOffset = 0u;
        SIZE_T       roundedSize   = 0u;
        UCHAR        typeFlag      = 0u;

        if (ArchiveSize - offset < PS_USTAR_BLOCK_SIZE) {
            return STATUS_INVALID_IMAGE_FORMAT;
        }
        if (PsUstarIsZeroBlock(hdr)) {
            if (ArchiveSize - offset < 2u * PS_USTAR_BLOCK_SIZE ||
                !PsUstarIsZeroBlock(hdr + PS_USTAR_BLOCK_SIZE)) {
                return STATUS_INVALID_IMAGE_FORMAT;
            }
            sawTrailer = true;
            break;
        }
        if (!PsUstarCheckMagic(hdr) || !PsUstarVerifyChecksum(hdr)) {
            return STATUS_INVALID_IMAGE_FORMAT;
        }
        if (!PsUstarParseOctal(hdr + PS_USTAR_SIZE_OFF, PS_USTAR_SIZE_LEN, &fileSize)) {
            return STATUS_INVALID_IMAGE_FORMAT;
        }
        if (!PsUstarBuildPath(hdr, pathBuf, &pathLen)) {
            return STATUS_INVALID_IMAGE_FORMAT;
        }

        payloadOffset = offset + PS_USTAR_BLOCK_SIZE;
        if (fileSize > (ULONG64)(ArchiveSize - payloadOffset)) {
            return STATUS_INVALID_IMAGE_FORMAT;
        }
        if ((SIZE_T)fileSize > SIZE_MAX - (PS_USTAR_BLOCK_SIZE - 1u)) {
            return STATUS_INVALID_IMAGE_FORMAT;
        }
        roundedSize =
            ((SIZE_T)fileSize + (PS_USTAR_BLOCK_SIZE - 1u)) & ~(SIZE_T)(PS_USTAR_BLOCK_SIZE - 1u);
        if (roundedSize > ArchiveSize - payloadOffset) {
            return STATUS_INVALID_IMAGE_FORMAT;
        }

        typeFlag = hdr[PS_USTAR_TYPE_OFF];
        if ((typeFlag == (UCHAR)'0' || typeFlag == 0u) && !found &&
            PsUstarNamesMatch(pathBuf, pathLen, Name, targetLen)) {
            found     = true;
            matchData = base + payloadOffset;
            matchSize = (SIZE_T)fileSize;
        }

        offset = payloadOffset + roundedSize;
    }

    if (!sawTrailer) {
        return STATUS_INVALID_IMAGE_FORMAT;
    }
    if (!found) {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    Out->Data = matchData;
    Out->Size = matchSize;
    return STATUS_SUCCESS;
}

/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Security reference monitor stub. Owner: A06.
 *
 * Stubbed until Phase 7: SeGetCurrentToken returns a static non-NULL sentinel token and
 * SeAccessCheck maps generic rights and grants every valid request without ACL enforcement.
 */
#include <kamos/se.h>

#define SE_GENERIC_RIGHTS_MASK (GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | GENERIC_ALL)

struct _ACCESS_TOKEN {
    ULONG Kind;
};

static const ACCESS_TOKEN SeSystemToken = {1u};

const ACCESS_TOKEN *SeGetCurrentToken(void)
{
    return &SeSystemToken;
}

NTSTATUS SeAccessCheck(const SECURITY_DESCRIPTOR *Descriptor, const ACCESS_TOKEN *Token,
                       ACCESS_MASK DesiredAccess, const GENERIC_MAPPING *Mapping,
                       ACCESS_MASK *GrantedAccess)
{
    ACCESS_MASK granted;

    /* Stubbed until Phase 7: Descriptor is ignored and all mapped rights are granted. */
    (void)Descriptor;

    if (Token == NULL || Mapping == NULL || GrantedAccess == NULL) {
        return STATUS_INVALID_PARAMETER;
    }

    granted = DesiredAccess & ~SE_GENERIC_RIGHTS_MASK;
    if ((DesiredAccess & GENERIC_READ) != 0u) {
        granted |= Mapping->GenericRead;
    }
    if ((DesiredAccess & GENERIC_WRITE) != 0u) {
        granted |= Mapping->GenericWrite;
    }
    if ((DesiredAccess & GENERIC_EXECUTE) != 0u) {
        granted |= Mapping->GenericExecute;
    }
    if ((DesiredAccess & GENERIC_ALL) != 0u) {
        granted |= Mapping->GenericAll;
    }

    /* Guarantee generic bits never leak into granted specific rights. */
    granted &= ~SE_GENERIC_RIGHTS_MASK;

    *GrantedAccess = granted;
    return STATUS_SUCCESS;
}

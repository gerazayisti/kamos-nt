/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/* Kernel MM_HW_OPS. Owner: A04. */
#ifndef KAMOS_ARCH_MM_HW_KERNEL_H
#define KAMOS_ARCH_MM_HW_KERNEL_H

#include "../../../ntoskrnl/mm/mm_hw.h"

const MM_HW_OPS *MmKernelHwOps(void);
void             MmKernelEnableDirectMap(void);
void             MmKernelSetSpaceLock(const void *Lock);

#endif /* KAMOS_ARCH_MM_HW_KERNEL_H */

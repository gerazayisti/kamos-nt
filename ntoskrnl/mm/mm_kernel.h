/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Kernel entry of the memory manager. Owner: A04.
 * Called once from KiStartKernel after boot information and the timer are up.
 */
#ifndef KAMOS_NTOSKRNL_MM_KERNEL_H
#define KAMOS_NTOSKRNL_MM_KERNEL_H

void MmInitializeKernel(void);

#endif /* KAMOS_NTOSKRNL_MM_KERNEL_H */

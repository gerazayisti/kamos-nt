/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/* Port I/O (hal.h) and CPU feature setup. Sources: Intel SDM vol. 2 (IN, OUT, CPUID), vol. 3 ch. 2.
 */

#include "../../../hal/halp.h"

UCHAR HalReadPortUchar(USHORT Port)
{
    UCHAR v;
    __asm__ volatile("inb %1, %0" : "=a"(v) : "Nd"(Port));
    return v;
}

void HalWritePortUchar(USHORT Port, UCHAR Value)
{
    __asm__ volatile("outb %0, %1" : : "a"(Value), "Nd"(Port));
}

ULONG HalReadPortUlong(USHORT Port)
{
    ULONG v;
    __asm__ volatile("inl %1, %0" : "=a"(v) : "Nd"(Port));
    return v;
}

void HalWritePortUlong(USHORT Port, ULONG Value)
{
    __asm__ volatile("outl %0, %1" : : "a"(Value), "Nd"(Port));
}

ULONG64 ArchInitCpuFeatures(void)
{
    ULONG   maxLeaf, a, b, c, d;
    ULONG64 cr0, oldCr4, cr4;
    ULONG64 set = 0;

    /*
     * W3-A07 C8 / answer 8 (GPR-only Phase 6): kernel is built with -mgeneral-regs-only and
     * per-thread FPU/SIMD save/restore is deferred to Phase 10. Set CR0.EM and clear CR0.MP so
     * x87 instructions raise #NM, and clear CR4.OSFXSR defensively so SSE raises #UD.
     */
    cr0 = (ArchReadCr0() | CR0_EM) & ~CR0_MP;
    ArchWriteCr0(cr0);

    __asm__ volatile("cpuid" : "=a"(maxLeaf), "=b"(b), "=c"(c), "=d"(d) : "a"(0), "c"(0));
    if (maxLeaf >= 7) {
        __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(7), "c"(0));
        if ((b & (1u << 7)) != 0) {
            set |= CR4_SMEP;
        }
        if ((b & (1u << 20)) != 0) {
            set |= CR4_SMAP;
        }
    }
    oldCr4 = ArchReadCr4();
    cr4    = (oldCr4 & ~CR4_OSFXSR) | set;
    if (cr4 != oldCr4) {
        ArchWriteCr4(cr4);
    }
    return set;
}

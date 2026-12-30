/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Public software execution-level API (sdk/include/kamos/irql.h, ADR-0009 as amended by
 * RFC-0001 and RFC-0002). Owner: A05 (handover W2-14 from hal/irql.c).
 *
 * DEVICE_LEVEL and above run with RFLAGS.IF clear; DISPATCH_LEVEL is software-only and delivered
 * through HalpDeliverSoftwareInterrupts when the level drops below DISPATCH_LEVEL.
 * Trap entry in arch/x86_64/interrupts/exception.c keeps writing HALP_CPU.Irql directly.
 */

#include "../../hal/halp.h"

KIRQL KeGetCurrentIrql(void)
{
    return HalpCurrentCpu()->Irql;
}

void KeRaiseIrql(KIRQL NewIrql, KIRQL *OldIrql)
{
    HALP_CPU *cpu = HalpCurrentCpu();
    KIRQL     cur = cpu->Irql;

    ASSERT(NewIrql >= cur);
    ASSERT(NewIrql <= HIGH_LEVEL);
    if (NewIrql < cur) {
        NewIrql = cur; /* release build: never lower through Raise */
    }
    if (OldIrql != NULL) {
        *OldIrql = cur;
    }
    if (NewIrql >= DEVICE_LEVEL && cur < DEVICE_LEVEL) {
        __asm__ volatile("cli" : : : "memory");
    }
    cpu->Irql = NewIrql;
}

void KeLowerIrql(KIRQL NewIrql)
{
    HALP_CPU *cpu = HalpCurrentCpu();
    KIRQL     cur = cpu->Irql;

    ASSERT(NewIrql <= cur);
    ASSERT(cpu->IntSectionDepth == 0);
    if (NewIrql >= cur) {
        return; /* release build: never raise through Lower */
    }
    if (cur >= DEVICE_LEVEL && NewIrql < DEVICE_LEVEL) {
        /* IF is still clear: finish the bookkeeping, deliver, then open the gate. */
        cpu->Irql = NewIrql;
        HalpDeliverSoftwareInterrupts();
        __asm__ volatile("sti" : : : "memory");
        return;
    }
    cpu->Irql = NewIrql;
    if (NewIrql < DISPATCH_LEVEL) {
        HalpDeliverSoftwareInterrupts();
    }
}

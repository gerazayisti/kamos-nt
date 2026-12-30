/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Deferred procedure call queue with bounded draining (Wave 1 gate reservation 6, W2-19 C3).
 * Owner: A05.
 *
 * The queue is protected by saving and clearing RFLAGS.IF so DEVICE_LEVEL interrupt handlers can
 * call KeInsertQueueDpc without taking LOCK_RANK_DISPATCHER (rank 50).
 *
 * Fairness (C3): each dispatch pass drains at most KE_DPC_DRAIN_LIMIT (64) DPCs. While a drain
 * pass is active (KiInDpcDrain == true), KeInsertQueueDpc appends the DPC to the tail of the
 * queue without setting HALP_PENDING_DISPATCH. Therefore, if the 64th DPC re-queues itself, the
 * drain pass returns cleanly to HalpDeliverSoftwareInterrupts without spinning at DISPATCH_LEVEL.
 * Remaining DPCs stay queued (zero drops) and resume on the next timer tick or explicit yield.
 */

#include "ke_internal.h"

static LIST_ENTRY       KiDpcList;
static BOOLEAN          KiDpcInitialized;
static volatile BOOLEAN KiInDpcDrain;
static ULONG64          KiDpcTotalRuns;
static ULONG64          KiDpcCapHits;
static ULONG64          KiDpcPasses;

static void EnsureInitLocked(void)
{
    if (!KiDpcInitialized) {
        KiListInit(&KiDpcList);
        KiDpcInitialized = true;
    }
}

void KiInitializeDpcQueue(void)
{
    ULONG64 flags = ArchIrqSave();

    EnsureInitLocked();
    ArchIrqRestore(flags);
}

void KeInitializeDpc(KDPC *Dpc, KDEFERRED_ROUTINE Routine, void *Context)
{
    if (Dpc == NULL) {
        KeBugCheckEx(KAMOS_STOP_ASSERTION_FAILED, 0, 0, 0, 0);
        return;
    }
    KiListInit(&Dpc->Link);
    Dpc->Routine = Routine;
    Dpc->Context = Context;
    Dpc->Queued  = 0u;
}

BOOLEAN KeInsertQueueDpc(KDPC *Dpc)
{
    ULONG64 flags;
    BOOLEAN needRequest;

    ASSERT(KeGetCurrentIrql() <= DEVICE_LEVEL);
    if (Dpc == NULL || Dpc->Routine == NULL) {
        return false;
    }
    flags = ArchIrqSave();
    EnsureInitLocked();
    if (Dpc->Queued != 0u) {
        ArchIrqRestore(flags);
        return false;
    }
    Dpc->Queued = 1u;
    KiListInsertTail(&KiDpcList, &Dpc->Link);
    needRequest = !KiInDpcDrain;
    ArchIrqRestore(flags);
    if (needRequest) {
        HalRequestDispatchInterrupt();
    }
    return true;
}

/*
 * Called from KepDispatchInterrupt at DISPATCH_LEVEL with IF set.
 * Returns true if the drain stopped at KE_DPC_DRAIN_LIMIT with DPCs still queued.
 */
BOOLEAN KiDrainDpcs(ULONG *DrainedOut)
{
    ULONG   drained = 0u;
    BOOLEAN hitCap  = false;
    ULONG64 flags;

    flags = ArchIrqSave();
    EnsureInitLocked();
    if (KiListEmpty(&KiDpcList)) {
        ArchIrqRestore(flags);
        if (DrainedOut != NULL) {
            *DrainedOut = 0u;
        }
        return false;
    }
    KiInDpcDrain = true;
    KiDpcPasses++;
    while (drained < KE_DPC_DRAIN_LIMIT && !KiListEmpty(&KiDpcList)) {
        LIST_ENTRY       *entry   = KiListRemoveHead(&KiDpcList);
        KDPC             *dpc     = KE_CONTAINER_OF(entry, KDPC, Link);
        KDEFERRED_ROUTINE routine = dpc->Routine;
        void             *context = dpc->Context;

        dpc->Queued = 0u; /* Must be clear before Routine so it may re-queue itself. */
        KiDpcTotalRuns++;
        drained++;
        ArchIrqRestore(flags);
        routine(dpc, context);
        flags = ArchIrqSave();
    }
    if (!KiListEmpty(&KiDpcList) && drained >= KE_DPC_DRAIN_LIMIT) {
        hitCap = true;
        KiDpcCapHits++;
    }
    KiInDpcDrain = false;
    ArchIrqRestore(flags);
    if (DrainedOut != NULL) {
        *DrainedOut = drained;
    }
    return hitCap;
}

void KeTestGetDpcStats(ULONG64 *TotalRuns, ULONG64 *CapHits, ULONG64 *Passes)
{
    ULONG64 flags = ArchIrqSave();

    if (TotalRuns != NULL) {
        *TotalRuns = KiDpcTotalRuns;
    }
    if (CapHits != NULL) {
        *CapHits = KiDpcCapHits;
    }
    if (Passes != NULL) {
        *Passes = KiDpcPasses;
    }
    ArchIrqRestore(flags);
}

/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Host tests for kernel stacks with guard pages (W2-15). Owner: A04.
 * Oracles: independent page-table walker (mm_dump.h), independent PFN walk (MiCountFramesWalk),
 * frame-database snapshot (HostSnap), and stop-code capture.
 */
#define KTEST_HOST 1
#include <ktest.h>

#include "../../../ntoskrnl/mm/mm_kernel.h"
#include "mm_dump.h"

static HostMachine M;

static void setup(void)
{
    HostMachineSmall(&M, 12);
    HostInitMm(&M, 1);
}

static void finish_checks(void)
{
    KT_CHECK_EQ(g_locks.violations, 0);
    KT_CHECK_EQ(g_locks.depth, 0);
    KT_CHECK_EQ(g_simWild, 0);
}

static void test_stack_roundup_and_rejects(void)
{
    setup();
    KT_CHECK(MmCreateKernelStack(0) == NULL);
    KT_CHECK(MmCreateKernelStack(SIZE_MAX) == NULL);
    KT_CHECK(MmCreateKernelStack((SIZE_T)(MI_STACK_MAX_PAGES + 1u) * PAGE_SIZE) == NULL);

    /* Non-PASSIVE_LEVEL rejected in release-style branch; test guard returns NULL if non-passive.
     */
    g_hostIrql  = DISPATCH_LEVEL;
    int stopped = 0;
    HOST_CATCH(stopped, (void)MmCreateKernelStack(PAGE_SIZE));
    g_hostIrql = PASSIVE_LEVEL;
    KT_CHECK_EQ(stopped, 1); /* debug ASSERT fires at DISPATCH_LEVEL */

    /* Size == 1 rounds up to 1 page. */
    void *t1 = MmCreateKernelStack(1);
    KT_REQUIRE(t1 != NULL);
    ULONG_PTR top1 = (ULONG_PTR)t1;
    KT_CHECK_EQ(top1 & 0xFu, 0);
    KT_CHECK_EQ(top1 & (PAGE_SIZE - 1u), 0);
    KT_CHECK_EQ(oracle_leaf(M.mm.KernelSpace.Root, top1 - PAGE_SIZE) & (X86O_P | X86O_RW | X86O_XD),
                X86O_P | X86O_RW | X86O_XD);
    KT_CHECK_EQ(oracle_leaf(M.mm.KernelSpace.Root, top1 - 2 * PAGE_SIZE), 0);
    KT_CHECK_EQ(oracle_leaf(M.mm.KernelSpace.Root, top1), 0);
    MmDeleteKernelStack(t1, 1);

    /* Size == 12289 rounds up to 4 pages (16 KiB). */
    void *t4 = MmCreateKernelStack(12289);
    KT_REQUIRE(t4 != NULL);
    ULONG_PTR top4 = (ULONG_PTR)t4;
    for (unsigned i = 1; i <= 4; i++) {
        uint64_t pte = oracle_leaf(M.mm.KernelSpace.Root, top4 - i * PAGE_SIZE);
        KT_CHECK_EQ(pte & (X86O_P | X86O_RW | X86O_XD), X86O_P | X86O_RW | X86O_XD);
    }
    KT_CHECK_EQ(oracle_leaf(M.mm.KernelSpace.Root, top4 - 5 * PAGE_SIZE), 0);
    MmDeleteKernelStack(t4, 12289);

    KT_CHECK_EQ(MiFrameDbVerify(&M.db), 0);
    finish_checks();
    HostTeardown(&M);
}

static void test_stack_guard_and_delete(void)
{
    setup();
    HostSnap snap;
    ULONG64  free0 = 0, active0 = 0, pt0 = 0;
    ULONG64  free1 = 0, active1 = 0, pt1 = 0;

    HostSnapTake(&M.db, &snap);
    MiCountFramesWalk(&M.db, &free0, &active0, &pt0);

    void *top = MmCreateKernelStack(16384);
    KT_REQUIRE(top != NULL);
    ULONG_PTR topVa    = (ULONG_PTR)top;
    ULONG_PTR bottomVa = topVa - 4 * PAGE_SIZE;
    ULONG_PTR guardVa  = bottomVa - PAGE_SIZE;

    KT_CHECK(MmIsKernelStackGuard(guardVa));
    KT_CHECK(MmIsKernelStackGuard(guardVa + PAGE_SIZE - 1));
    KT_CHECK(!MmIsKernelStackGuard(guardVa - 1));
    KT_CHECK(!MmIsKernelStackGuard(bottomVa));
    KT_CHECK(!MmIsKernelStackGuard(topVa));
    KT_CHECK(!MmIsKernelStackGuard(MI_POOL_BASE));

    /* Backing pages must be zeroed Active frames and mapped RW NX. */
    for (unsigned i = 0; i < 4; i++) {
        uint64_t         pte = oracle_leaf(M.mm.KernelSpace.Root, bottomVa + i * PAGE_SIZE);
        PHYSICAL_ADDRESS pa  = pte & X86O_ADDR_MASK;
        const uint8_t   *p   = g_hw.PhysicalToPointer(NULL, pa, PAGE_SIZE);
        KT_CHECK_EQ(pte & (X86O_P | X86O_RW | X86O_XD), X86O_P | X86O_RW | X86O_XD);
        KT_CHECK_EQ(MiGetFrame(&M.db, pa)->State, MmFrameActive);
        for (unsigned b = 0; b < PAGE_SIZE; b++) {
            KT_CHECK_EQ(p[b], 0);
        }
    }
    KT_CHECK_EQ(oracle_leaf(M.mm.KernelSpace.Root, guardVa), 0);
    KT_CHECK_EQ(oracle_leaf(M.mm.KernelSpace.Root, topVa), 0);

    MmDeleteKernelStack(top, 16384);
    KT_CHECK(!MmIsKernelStackGuard(guardVa));
    KT_CHECK_EQ(oracle_leaf(M.mm.KernelSpace.Root, guardVa), 0);
    for (unsigned i = 0; i < 4; i++) {
        KT_CHECK_EQ(oracle_leaf(M.mm.KernelSpace.Root, bottomVa + i * PAGE_SIZE), 0);
    }

    MiCountFramesWalk(&M.db, &free1, &active1, &pt1);
    KT_CHECK_EQ(free1, free0);
    KT_CHECK_EQ(active1, active0);
    KT_CHECK_EQ(pt1, pt0);
    KT_CHECK(HostSnapSame(&M.db, &snap));
    KT_CHECK_EQ(MiFrameDbVerify(&M.db), 0);
    HostSnapFree(&snap);
    finish_checks();
    HostTeardown(&M);
}

static void test_stack_reuse_and_isolation(void)
{
    setup();
    HostSnap snap;
    HostSnapTake(&M.db, &snap);

    void *s0 = MmCreateKernelStack(4096);
    void *s1 = MmCreateKernelStack(8192);
    void *s2 = MmCreateKernelStack(12288);
    KT_REQUIRE(s0 != NULL && s1 != NULL && s2 != NULL);
    KT_CHECK(s0 != s1 && s1 != s2 && s0 != s2);

    /* Delete middle stack and recreate; slot must be reused cleanly without touching s0 or s2. */
    MmDeleteKernelStack(s1, 8192);
    void *s1b = MmCreateKernelStack(16384);
    KT_REQUIRE(s1b != NULL);
    KT_CHECK_EQ((ULONG_PTR)s1b - 16384, (ULONG_PTR)s1 - 8192);
    KT_CHECK(MmIsKernelStackGuard((ULONG_PTR)s0 - 4096 - PAGE_SIZE));
    KT_CHECK(MmIsKernelStackGuard((ULONG_PTR)s1b - 16384 - PAGE_SIZE));
    KT_CHECK(MmIsKernelStackGuard((ULONG_PTR)s2 - 12288 - PAGE_SIZE));
    MmDeleteKernelStack(s0, 4096);
    MmDeleteKernelStack(s1b, 16384);
    MmDeleteKernelStack(s2, 12288);

    for (unsigned i = 0; i < 64; i++) {
        SIZE_T sz = (SIZE_T)(1u + (i % 4u)) * PAGE_SIZE;
        void  *s  = MmCreateKernelStack(sz);
        KT_REQUIRE(s != NULL);
        MmDeleteKernelStack(s, sz);
    }

    KT_CHECK(HostSnapSame(&M.db, &snap));
    KT_CHECK_EQ(MiFrameDbVerify(&M.db), 0);
    HostSnapFree(&snap);
    finish_checks();
    HostTeardown(&M);
}

static void test_stack_oom_rollback(void)
{
    setup();
    HostSnap snap;
    HostSnapTake(&M.db, &snap);

    /* Inject page-table allocation failure at each step while mapping a 4-page stack. */
    for (long k = 0; k < 6; k++) {
        g_tableFailAfter = k;
        void *s          = MmCreateKernelStack(16384);
        g_tableFailAfter = -1;
        if (s != NULL) {
            MmDeleteKernelStack(s, 16384);
        }
        KT_CHECK(HostSnapSame(&M.db, &snap));
        KT_CHECK(!MmIsKernelStackGuard(MI_STACK_BASE));
    }

    /* Afterwards, a normal create/delete succeeds cleanly. */
    void *ok = MmCreateKernelStack(16384);
    KT_REQUIRE(ok != NULL);
    MmDeleteKernelStack(ok, 16384);
    KT_CHECK(HostSnapSame(&M.db, &snap));
    KT_CHECK_EQ(MiFrameDbVerify(&M.db), 0);
    HostSnapFree(&snap);
    finish_checks();
    HostTeardown(&M);
}

static void test_stack_delete_refusals(void)
{
    setup();
    int stopped;

    /* NULL + 0 is a no-op; NULL + non-zero stops. */
    MmDeleteKernelStack(NULL, 0);
    HOST_CATCH(stopped, MmDeleteKernelStack(NULL, PAGE_SIZE));
    KT_CHECK_EQ(stopped, 1);
    KT_CHECK_EQ(g_stop.p[0], MM_STOP_BASE | MM_STOP_SPACE_BAD);

    /* Mismatched size stops and leaves the stack intact. */
    void *top = MmCreateKernelStack(8192);
    KT_REQUIRE(top != NULL);
    HOST_CATCH(stopped, MmDeleteKernelStack(top, 4096));
    KT_CHECK_EQ(stopped, 1);
    KT_CHECK_EQ(g_stop.p[0], MM_STOP_BASE | MM_STOP_SPACE_BAD);
    KT_CHECK(MmIsKernelStackGuard((ULONG_PTR)top - 8192 - PAGE_SIZE));

    /* Delete with same size succeeds; double delete stops. */
    MmDeleteKernelStack(top, 8192);
    HOST_CATCH(stopped, MmDeleteKernelStack(top, 8192));
    KT_CHECK_EQ(stopped, 1);
    KT_CHECK_EQ(g_stop.p[0], MM_STOP_BASE | MM_STOP_SPACE_BAD);

    /* Collision with a pre-existing mapping on the guard page refuses creation. */
    PHYSICAL_ADDRESS f;
    KT_REQUIRE_EQ(MiAllocateFrame(&M.db, MmFrameActive, true, &f), STATUS_SUCCESS);
    KT_REQUIRE_EQ(MiMapPages(&M.mm.KernelSpace, MI_STACK_BASE, f, 1, MM_PROT_READ | MM_PROT_WRITE),
                  STATUS_SUCCESS);
    KT_CHECK(MmCreateKernelStack(4096) == NULL);
    KT_REQUIRE_EQ(MiUnmapPages(&M.mm.KernelSpace, MI_STACK_BASE, 1), STATUS_SUCCESS);
    (void)MiDereferenceFrame(&M.db, f, MmFrameActive);

    KT_CHECK_EQ(MiFrameDbVerify(&M.db), 0);
    finish_checks();
    HostTeardown(&M);
}

int main(void)
{
    static const kt_case cases[] = {
        KT_CASE("mm.stack", test_stack_roundup_and_rejects),
        KT_CASE("mm.stack", test_stack_guard_and_delete),
        KT_CASE("mm.stack", test_stack_reuse_and_isolation),
        KT_CASE("mm.stack", test_stack_oom_rollback),
        KT_CASE("mm.stack", test_stack_delete_refusals),
    };
    return kt_run(cases, KAMOS_ARRAY_SIZE(cases)) ? 1 : 0;
}

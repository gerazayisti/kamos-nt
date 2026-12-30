<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# A01 review of the W2-18 methodology note (retire low identity map)

Date: 2026-12-30. Note reviewed: [`W2-A04-retire-idmap.md`](W2-A04-retire-idmap.md) (checked
against worktree HEAD `db446d2`; the note cites `2c440f7`, and all referenced files match).
Reviewer: A01 Lead Architect.

**Decision: Methodology accepted, with conditions C1 to C8.**

The note covers the eight methodology sections, traces the remaining post-`MmInitializeKernel`
identity-map users, chooses the ADR-0005 device window (`MI_DEVICE_BASE`) over keeping a low
identity page or abusing the direct map, defines independent live-CR3 and `#PF` fault oracles,
and states what is out of scope. This acceptance authorizes implementation of `W2-18` in a
separate PR once C1–C8 are satisfied; it is **not** a Wave 2 gate and claims no implementation
or test status.

## What was checked

Every factual claim in `W2-A04-retire-idmap.md` was verified against the actual source files:

- **`hal/console.c:76`** — `#define VGA_BASE ((volatile uint16_t *)0xB8000)` is exact. It is
  referenced only in `VgaText` (lines 84, 87), called only by `HalpVgaBugCheckScreen`
  (lines 91–99).
- **`hal/halp.h`** — `HalpVgaBugCheckScreen` is declared at line 257; no `HalpSetVgaBase`
  helper exists yet. `ArchReadCr3` / `ArchWriteCr3` exist at lines 35–45.
- **`ntoskrnl/mm/mm_internal.h:26-27` and `ntoskrnl/mm/mm_pagetable.c:20`** —
  `MI_DEVICE_BASE` is `0xFFFFC00000000000` (1 TiB window through `0xFFFFC0FFFFFFFFFF`, matching
  ADR-0005), page-aligned, with PML4 index `(0xFFFFC00000000000 >> 39) & 0x1FF == 384` and
  PDPT/PD/PT indices `0`. `MiKernelRegions[]` already includes `{MI_DEVICE_BASE, MI_DEVICE_LAST}`.
- **`ntoskrnl/mm/mm_space.c:53-62`** — `MiInitKernelSpace` allocates a zeroed PDPT frame for
  every absent `pml4[256..511]` entry and installs it with `MI_PTE_PRESENT | MI_PTE_WRITE`.
  `PML4[384]` therefore holds a live PDPT before `MiMapPages` runs.
- **`ntoskrnl/mm/mm_pagetable.c:226,231`** — `MiMapPages` enforces `MmFrameActive` only when
  `(Prot & MM_PROT_USER) != 0`. Physical `0xB8000` is page-aligned, `0xB8FFF` fits in
  `MaxPhysicalBits >= 36`, and `MM_PROT_READ | MM_PROT_WRITE` produces supervisor-only RW NX
  (`P | RW | XD`). No page-table engine change is needed.
- **`ntoskrnl/mm/mm_init.c:120,138-155` and `arch/x86_64/mm/mm_hw_kernel.c:79-90`** —
  - `MmKernelSetSpaceLock(&KernelMm.KernelSpace.Lock)` (line 138) and `MmKernelEnableDirectMap()`
    (line 146) run before `MiSetGlobalContext(&KernelMm)` (line 155).
  - **Precision correction:** the note (line 40–41) says `hw->PhysicalToPointer` is "backed by
    the direct map / kernel VMA". In code (`mm_hw_kernel.c:79-84`), once `DirectMapReady` is
    `true`, `KernelPhysicalToPointer` *always* returns `MI_DIRECT_MAP_BASE + Physical` (never
    `KERNEL_VMA + Physical`). The pre-`DirectMapReady` branch (lines 85–90) becomes unreachable
    after `MmInitializeKernel`.
  - Writing `pml4[0] = 0` via the direct map is writable because `.pgtbl` (holding `KiPml4`) is
    placed after `__data_start_phys` in `arch/x86_64/boot/kernel.ld:66-74`, outside `readOnly`
    (`mm_init.c:120`).
- **`arch/x86_64/boot/boot.asm` and `arch/x86_64/boot/start.c`** — `boot.asm:46-59` reserves
  `KiPml4`, `pdpt_low` (4 KiB), `KiPdLow` (16 KiB), and `KiPtLow` (4 KiB) in `.pgtbl`
  (**terminology correction:** the note line 113 calls the 24 KiB static tables "BSS", whereas
  `kernel.ld:72-74` puts `.pgtbl` in its own `NOLOAD` section outside `.bss` so `.bss` zeroing
  does not wipe live page tables). `start.c:49,52` reads MBI through the identity map before
  `ArchFinishBootMappings` (`start.c:19-32`), and `MmInitializeKernel` (`start.c:59`) runs
  before `KeInitializeScheduler` (`start.c:60`) and `KtMain` (`start.c:62`).
- **`hal/ktest/test_boot.c`** — Line 52 returns `(const ULONG64 *)(uintptr_t)Phys`; line 113
  asserts `KTX_CHECK(Walk(0x10000).Present);` (must invert); lines 122–131 and 204 define
  `MapIdentityIsNx` / `{"map", "identity_nx", MapIdentityIsNx}`. **Gap noticed:** `WALK`
  (lines 40–44) currently tracks only `Present`, `Writable`, and `NoExecute`, not the
  translated physical address, so it must be extended (or the leaf PTE read) to prove
  `MI_DEVICE_BASE` translates to `0xB8000`.
- **`tests/hal/all.manifest:20` and `hal/ktest/ktests.c:186-204`** — `identity_nx` appears in
  only two files (`hal/ktest/test_boot.c:204` and `tests/hal/all.manifest:20`). `Scenarios[]`
  currently holds 14 entries and has no `idmap-removed` scenario yet. Repository grep confirmed
  no other `0xB8000` consumer outside `hal/console.c` and `hal/ktest/test_boot.c`.
- **`docs/coordination/tasks/W2-plan.md:35`** — `W2-18` dependency (`W2-15`) is satisfied
  (`W2-15` merged at `b4d2935`, PR #18).

## Conditions

- **C1. Verify `MI_DEVICE_BASE` alignment, PDPT presence, and `MiMapPages` status.** Keep
  `MI_DEVICE_BASE` (`0xFFFFC00000000000`, `PML4[384]`, PDPT/PD/PT index `0`) in
  `MiKernelRegions[]`, map `0xB8000` (1 × 4 KiB page, `MM_PROT_READ | MM_PROT_WRITE`,
  supervisor NX) after `MmKernelSetSpaceLock` and `MmKernelEnableDirectMap` (and relying on
  `MiInitKernelSpace` having populated `PML4[384]`'s PDPT), and bug check with `KeBugCheckEx`
  if `MiMapPages` fails (matching `MiInitKernelSpace` and `MiBuildDirectMap`).
- **C2. Order `HalpSetVgaBase` strictly before clearing `pml4[0]`, and clarify direct-map
  write.** Keep `VgaBase` initialized to `(volatile uint16_t *)0xB8000` for early bug checks.
  Call `HalpSetVgaBase((volatile uint16_t *)(uintptr_t)MI_DEVICE_BASE)` strictly **before**
  zeroing `pml4[0]`. Zero `pml4[0]` in `KernelMm.KernelSpace.Root` via `hw->PhysicalToPointer`
  (noting it resolves strictly to `MI_DIRECT_MAP_BASE + Physical` after `DirectMapReady = true`,
  and relies on `.pgtbl` sitting after `__data_start_phys` outside `readOnly`).
- **C3. Flush TLB immediately via CR3 reload.** Execute `ArchWriteCr3(ArchReadCr3())` right
  after `pml4[0] = 0` to flush all non-global TLB entries for the retired identity map (`pte.h`
  does not set `G`). Record single-CPU scope; TLB shootdowns remain deferred to `M-SMP`.
- **C4. Keep early-boot identity-map code intact.** Do **not** alter
  `arch/x86_64/boot/boot.asm`, `ArchFinishBootMappings` (`arch/x86_64/boot/start.c`),
  `HalInitializeBootInformation`, the `mbiSize` copy (`start.c:52`), or
  `KernelPhysicalToPointer`'s pre-`DirectMapReady` path (`mm_hw_kernel.c:85-90`). Leave
  reclamation of the 24 KiB `.pgtbl` tables (`pdpt_low`, `KiPdLow`, `KiPtLow`) out of scope,
  and describe them as `.pgtbl` (`NOLOAD`), not `.bss`.
- **C5. Rename `map identity_nx` to `map identity_removed` and strengthen `test_boot.c`.**
  The rename from `identity_nx` to `identity_removed` is **approved** in both
  `hal/ktest/test_boot.c:204` and `tests/hal/all.manifest:20`. Update `TablePtr` fallback
  (`test_boot.c:52`) to `MI_DIRECT_MAP_BASE + Phys` (reusing the constant or documenting the
  single value to prevent drift against `mm_internal.h`). Invert `test_boot.c:113` to
  `!Walk(0x10000).Present`. Extend `WALK` (or inspect the leaf PTE directly from live `CR3`)
  in `MapIdentityRemoved` so it independently verifies: `pml4[0] == 0` in the live `CR3` root;
  `0x10000`, `0xB8000`, and `0x40000000` are absent; and `MI_DEVICE_BASE` is present,
  writable, NX, supervisor-only (`U/S == 0`), and translates to physical `0xB8000`.
- **C6. Add dedicated `idmap-removed` `#PF` scenario.** Register `idmap-removed` in
  `hal/ktest/ktests.c` and add `tests/hal/idmap-removed.manifest` covering both profiles and
  both CPUs (4 cells). Perform a `volatile` read of `0xB8000` followed by
  `KtScenarioFellThrough("idmap-removed")` so release builds cannot optimize the load away.
  Require exit `37`, `EXC v=14`,
  `EXC-PF cr2=0x00000000000b8000 present=0 write=0 user=0 rsvd=0 fetch=0`, and
  `KAMOS STOP ... UNHANDLED_EXCEPTION`.
- **C7. Sync comments and docs in the implementation PR.** Update the stale comments/text in
  `ntoskrnl/mm/mm_init.c:7-8`, `docs/architecture/boot-contract.md`,
  `docs/architecture/memory.md:20,31-32`, `docs/coordination/BOARD.md`, and
  `docs/testing/evidence.md` in the same PR so no doc still claims the low identity map is live
  after `MmInitializeKernel`.
- **C8. Full 4-cell verification, A10 independent replay, and mutation checks.** Run
  `tests/hal/run-scenarios.sh` across all 4 cells (`debug`/`release` × `qemu64`/`max`) on
  pinned-compiler CI: `all` exits `33`, TCG timer band `0.98..1.02` unchanged, `lifecycle-10k`
  0 leaks, `W2-O10` `1/1/0`, and every exit-37 scenario completes with `KAMOS STOP` and exit
  `37` without secondary fault or hang. Before claiming `Tested (QEMU)`, A10 replays all 4
  cells independently and verifies two mutations fail: (a) skip `pml4[0] = 0` →
  `map identity_removed` and `idmap-removed` fail; (b) omit `HalpSetVgaBase` → exit-37 scenarios
  fault again inside `HalpVgaBugCheckScreen` (recursive bug check halts instead of writing
  exit `0x12` to port `0xF4`, failing the exit-37 oracle).
  *Clarification (2026-12-30, A10):* `hal/bugcheck.c:49-51` actually calls
  `HalHaltSystem(HAL_EXIT_BUGCHECK)` (writes `0x12` to port `0xF4`, exit `37`) immediately on
  recursive bug check, after `arch/x86_64/interrupts/exception.c:142-147` logs the secondary
  write `#PF` at `0xB8000` (`EXC-PF cr2=0x00000000000b8000 present=0 write=1`). To keep the
  oracle faithful to the "without secondary fault" requirement and kill mutation (b),
  `tests/hal/idmap-removed.manifest` explicitly forbids
  `^EXC-PF cr2=0x00000000000b8000 present=0 write=1`.

## Answers

1. **Renaming `map identity_nx` to `map identity_removed`.** Approved (see C5).
2. **Scope of `PWT`/`PCD`/PAT bits.** Confirmed out of scope for `W2-18`; revisit via RFC if
   `M-HW` observes display-caching issues.
3. **Splitting across A03 and A04.** A single PR or sequential A03-then-A04 PRs are both
   acceptable as long as `HalpSetVgaBase` defaults to `0xB8000` and is invoked before
   `pml4[0] = 0` (C2).

## Limits

- This review approves **methodology only**. It is **not** a Wave 2 gate, grants no waiver on
  unrelated open Wave 2 items (`W2-19` A10 replay/C7 mutations), and modifies no kernel code,
  `sdk/include/`, or `.github/`.
- No cross-CPU TLB shootdown (`M-SMP`), no UEFI GOP handling (`M-UEFI`), no `.pgtbl`
  reclamation, and no hardware or WSL2 verification is claimed here.

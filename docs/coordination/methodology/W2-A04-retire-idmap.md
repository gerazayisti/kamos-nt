<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Wave 2 methodology: retire the low identity map (W2-18)

Date: 2026-12-30. Owners: A04 (`ntoskrnl/mm/`), A03 (`hal/console.c`, `hal/ktest/test_boot.c`).
Status: **Drafted, awaiting A01 acceptance before any code.**

## 1. Goal in observable terms

After `MmInitializeKernel` completes on a booting kernel:
- `PML4[0]` (`KiPml4[0]`) is zero and the TLB is flushed, so no low identity map
  (`0x0000000000000000..0x0000007FFFFFFFFF`) remains mapped at boot.
- `HalpVgaBugCheckScreen` writes to physical `0xB8000` through a high-half device-window mapping at
  `MI_DEVICE_BASE` (`0xFFFFC00000000000`, RW, NX, supervisor-only) instead of virtual `0xB8000`.
- `hal/ktest/test_boot.c` walks page tables through the direct map (`0xFFFF800000000000 + phys`)
  and kernel VMA (`0xFFFFFFFF80000000 + phys`), never raw physical addresses.
- `tests/hal/all.manifest` passes on `qemu64` and `max` (`debug` and `release`, exit 33, TCG timer
  band `0.98..1.02` unchanged) with `map identity_removed` verifying that `0x10000`, `0xB8000`, and
  `0x40000000` are absent and `MI_DEVICE_BASE` maps `0xB8000` RW/NX.
- A dedicated fault scenario (`idmap-removed`) reads `0xB8000` after `MmInitializeKernel` and
  stops with `#PF` (`cr2=0x00000000000b8000`, `present=0`, exit 37) on both profiles.

## 2. Approach

Audit of `main` (`2c440f7`) found only three post-`MmInitializeKernel` users of the 4 GiB boot
identity map built by `arch/x86_64/boot/boot.asm`:

1. **`hal/console.c:76`** — `#define VGA_BASE ((volatile uint16_t *)0xB8000)` used by
   `HalpVgaBugCheckScreen`.
   - Keep `0xB8000` as the initial pointer before `MmInitializeKernel` so an early boot bug check
     still renders on VGA while `KiPml4[0]` is live.
   - Add `void HalpSetVgaBase(volatile uint16_t *Base);` in `hal/halp.h` and `hal/console.c`.
2. **`ntoskrnl/mm/mm_init.c`** — after `MmKernelEnableDirectMap()` and `MiSetGlobalContext`:
   - Map 1 × 4 KiB page for physical `0xB8000` at `MI_DEVICE_BASE` (`0xFFFFC00000000000`) via
     `MiMapPages(&KernelMm.KernelSpace, MI_DEVICE_BASE, 0xB8000, 1, MM_PROT_READ | MM_PROT_WRITE)`.
     `MiMapPages` only enforces `MmFrameActive` when `MM_PROT_USER` is set
     (`ntoskrnl/mm/mm_pagetable.c:231`), so mapping legacy MMIO in supervisor space requires no
     page-table engine change. `PML4[384]` already holds a PDPT allocated by `MiInitKernelSpace`.
   - Call `HalpSetVgaBase((volatile uint16_t *)(uintptr_t)MI_DEVICE_BASE)`.
   - Zero `pml4[0]` in `KernelMm.KernelSpace.Root` (reached via `hw->PhysicalToPointer`, now
     backed by the direct map / kernel VMA) and reload CR3 (`ArchWriteCr3(ArchReadCr3())`) to
     flush all TLB entries for the retired identity map.
3. **`hal/ktest/test_boot.c`** —
   - Change `TablePtr(Phys)` fallback from `(const ULONG64 *)(uintptr_t)Phys` to
     `(const ULONG64 *)(uintptr_t)(DIRECT_MAP_BASE + Phys)`.
   - In `MapNullGuardAbsent`, assert `!Walk(0x10000).Present` alongside `0`, `0x8`, and `0xFFFF`.
   - Replace `MapIdentityIsNx` (`identity_nx`) with `MapIdentityRemoved` (`identity_removed`):
     assert `!Walk(0x10000).Present`, `!Walk(0xB8000).Present`, `!Walk(0x40000000ull).Present`,
     `KiPml4[0] == 0`, and that `Walk(MI_DEVICE_BASE)` is present, writable, NX, and translates to
     physical `0xB8000`.

Early boot (`boot.asm`, `ArchFinishBootMappings` in `arch/x86_64/boot/start.c`,
`HalInitializeBootInformation`, and `PhysicalToPointer` before `DirectMapReady`) stays unchanged:
it still needs the low identity map until `MmInitializeKernel` switches to the direct map.

Note: `KiUserCopy` test mapping (`0x0000008000000000`) sits in `PML4[1]` and is unaffected.
`MmCreateAddressSpace` copies only `PML4[256..511]`, so new address spaces stay free of the
identity map.

Sources allowed by ADR-0012: `docs/adr/0005-address-space-layout.md`,
`docs/architecture/boot-contract.md`, `docs/architecture/memory.md`, Intel SDM vol. 3A ch. 4
(4-level paging, CR3 reload TLB flush), IBM VGA text mode buffer address (`0xB8000`).

## 3. Alternatives rejected

- **Dropping `KiPml4[0]` inside `boot.asm` or `ArchFinishBootMappings`.** Rejected because
  `HalInitializeBootInformation` and `MmInitializeKernel` still need to read the Multiboot2
  structure and newly allocated page-table frames below 4 GiB before `DirectMapReady` is true.
- **Keeping `0xB8000` mapped permanently as a single low-half identity page.** Rejected because it
  leaves a writable supervisor mapping in the user half (`PML4[0]`), violating the ADR-0005 user/
  kernel split and weakening null/low-pointer fault containment.
- **Re-reading `0xB8000` through the direct map (`0xFFFF8000000B8000`).** Rejected because
  `MiBuildDirectMap` maps only `BootMemoryUsable` and `BootMemoryAcpiReclaimable` regions; the
  legacy VGA window is MMIO and may not appear as usable RAM in firmware memory maps. Mapping it
  explicitly at `MI_DEVICE_BASE` matches ADR-0005.

## 4. Order of work

1. **A03 helper (`hal/halp.h`, `hal/console.c`)**: add `HalpSetVgaBase` defaulting to `0xB8000`.
   Buildable and testable alone; behaviour unchanged until MM calls it.
2. **A04 VGA remap + retirement (`ntoskrnl/mm/mm_init.c`)**: map `0xB8000` at `MI_DEVICE_BASE`,
   call `HalpSetVgaBase`, clear `pml4[0]`, reload CR3.
3. **A03/A10 tests (`hal/ktest/test_boot.c`, `hal/ktest/ktests.c`, `tests/hal/all.manifest`,
   `tests/hal/idmap-removed.manifest`)**: switch `TablePtr` to direct map, update
   `null_guard_absent` and `identity_removed`, and add the `idmap-removed` `#PF` fault probe.
4. **Docs and evidence**: update `docs/architecture/boot-contract.md`,
   `docs/architecture/memory.md`, `docs/coordination/BOARD.md`, and `docs/testing/evidence.md`.

## 5. Verification

| Deliverable | Test | Layer | Oracle | Evidence |
|---|---|---|---|---|
| Direct-map page-table walk in boot tests | `boot` / `map` suites in `all.manifest` | QEMU | `Walk` reads hardware CR3 tables via `DIRECT_MAP_BASE` / `KERNEL_VMA` with no low identity map | `map text_rx/rodata_r_nx/data_rw_nx/null_guard_absent/image_alias_removed: PASS` |
| Identity map gone & VGA remapped | `map identity_removed` in `all.manifest` | QEMU | Independent CR3 walk: `PML4[0] == 0`; `0x10000`, `0xB8000`, `0x40000000` absent; `MI_DEVICE_BASE` present RW NX -> PA `0xB8000` | `map identity_removed: PASS vga=0xffffc00000000000` |
| Hardware refuses low access | Scenario `idmap-removed` (`tests/hal/idmap-removed.manifest`) | QEMU | Reading `0xB8000` raises `#PF` (`cr2=0x00000000000b8000`, `present=0`) and stops with exit 37 on both profiles and CPUs | `idmap-removed: exit 37, #PF cr2=0x00000000000b8000` |
| Bug check VGA screen still safe | Existing exit-37 scenarios (`assert`, `df`, `pf-nofixup`, `stack-guard`, `mutex-wrong-owner`) | QEMU | Every scenario calls `HalpVgaBugCheckScreen` after `PML4[0]` is zero without triggering a secondary `#PF` or triple fault | All exit-37 manifests PASS (4 cells) |
| Non-regression of Wave 1/2 | Full `tests/hal/run-scenarios.sh` (4 cells) | QEMU | Exit 33 on `all`, timer band `0.98..1.02` unchanged, `lifecycle-10k` 0 leaks, `W2-O10` 1/1/0 | `run-scenarios: PASS (4 cells)` |

## 6. Risks

- **Triple fault on early bug check before `HalpSetVgaBase`.** Mitigation: `VgaBase` defaults to
  `0xB8000` while `KiPml4[0]` is still mapped, and `HalpSetVgaBase` is called **before**
  `pml4[0]` is cleared.
- **Any hidden post-MM caller dereferencing `< 4 GiB` physical memory.** Mitigation: removing
  `PML4[0]` immediately turns any remaining dereference into a clean `#PF` caught by the full
  4-cell scenario matrix (including `all`, `lifecycle-10k`, and every exit-37 scenario).
- **Stale TLB entry serving `0xB8000` after clearing `pml4[0]`.** Mitigation: execute
  `ArchWriteCr3(ArchReadCr3())` immediately after `pml4[0] = 0`; the `idmap-removed` scenario
  probes `0xB8000` directly and fails if a stale translation survives.
- **VGA caching attributes (`PWT`/`PCD`).** Text-mode VGA under QEMU TCG works with WB, and
  `pte.h` does not define `PWT`/`PCD` yet. If real hardware shows display caching issues, add
  `MI_PTE_PWT | MI_PTE_PCD` (or PAT WC) in a follow-up RFC before `M-HW`.
- **Static boot tables (`pdpt_low`, `KiPdLow`, `KiPtLow`) still occupy BSS.** Acceptable for
  W2-18; reclaiming those 24 KiB is out of scope and would require linker/trampoline churn.

If any risk fires during implementation, stop, preserve the failing log, and keep `W2-18` below
`Tested (QEMU)`.

## 7. Interfaces

- **Needs from A01:** acceptance of this methodology note; confirmation on renaming
  `map identity_nx` to `map identity_removed` in `tests/hal/all.manifest`.
- **Needs from A03:** `HalpSetVgaBase` in `hal/halp.h` and `hal/console.c`; `TablePtr` and
  `MapNullGuardAbsent`/`MapIdentityRemoved` updates in `hal/ktest/test_boot.c`; scenario hook in
  `hal/ktest/ktests.c`.
- **Needs from A04:** `MiMapPages` call for `MI_DEVICE_BASE -> 0xB8000`, `HalpSetVgaBase` handoff,
  and clearing `pml4[0]` + CR3 flush in `ntoskrnl/mm/mm_init.c`.
- **Needs from A10:** independent replay across all 4 cells plus mutation check (skip clearing
  `pml4[0]` -> `idmap-removed` and `map identity_removed` fail; omit `HalpSetVgaBase` -> exit-37
  scenarios fault on `0xB8000`).

Assumptions not written in a public header: single CPU (no cross-CPU TLB shootdown needed yet);
`MI_DEVICE_BASE` (`0xFFFFC00000000000`) has no other consumer in Wave 2; VGA text buffer sits at
physical `0xB8000` (`4096` bytes) under legacy BIOS boot (ADR-0001).

## 8. Limits

This work does **not**:
- reclaim the 24 KiB BSS pages holding `pdpt_low`, `KiPdLow`, `KiPtLow`;
- change `boot.asm`, UEFI GOP framebuffer handling (`M-UEFI`), or `ArchFinishBootMappings`;
- add `PWT`/`PCD`/PAT caching bits to `pte.h` or build a general MMIO allocator (A08);
- implement TLB shootdowns (`M-SMP`) or touch `sdk/include/`.

This note itself authorizes no kernel code and claims no implementation status. After A01
acceptance and later implementation, the strongest labels are `Implemented` and, after A10 replay,
`Tested (QEMU)`.

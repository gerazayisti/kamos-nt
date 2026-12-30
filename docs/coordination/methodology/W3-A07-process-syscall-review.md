<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# A01 review of the Wave 3 A07 methodology note (Processes, user threads, and system call dispatch)

Date: 2026-12-30. Note reviewed: [`W3-A07-process-syscall.md`](W3-A07-process-syscall.md)
(checked against worktree HEAD `c4a6fc0`). Reviewer: A01 Lead Architect.

**Decision: Methodology accepted, with conditions C1 to C9.**

The note covers all eight methodology sections required by [`README.md`](README.md), keeps
`sdk/include/kamos/ps.h` frozen, separates pure C11 parsers and validators for host ASan/UBSan
testing, follows ADR-0006's `syscall`/`sysretq` ABI and single-fetch rules, addresses non-canonical
`rcx` and SMAP/SMEP hazards explicitly, and defines concrete oracles and mutations M1–M6. **No
`ntoskrnl/ps/` or `arch/x86_64/syscall/` code may start until Phase 5 (A06) completes (and the
Wave 2 gate closes, or an explicit dated founder sequencing waiver is recorded) — see C1.** This
review is **not** a Wave 2 or Wave 3 gate.

## What was checked

Every factual claim cited in `W3-A07-process-syscall.md` was checked against the repository at
`c4a6fc0`:

- **`arch/x86_64/cpu/gdt.c` (lines 35–58)** — `Tss` is `static` (line 35). GDT descriptors match
  the `IA32_STAR[63:48] = 0x18` layout: `0x00` null, `0x08` kernel code64 (`L=1, DPL=0`), `0x10`
  kernel data (`DPL=0`), `0x18` user code32 (`DPL=3`), `0x20` user data (`0x23` with RPL 3,
  `D/B=1, DPL=3`), `0x28` user code64 (`0x2B` with RPL 3, `L=1, D=0, DPL=3`), and `0x30` 16-byte
  available 64-bit TSS (`0x89`). `hal/halp.h:148-150` defines only `KI_SELECTOR_KCODE`,
  `KI_SELECTOR_KDATA`, and `KI_SELECTOR_TSS`, and `hal/halp.h:107-110` defines only `MSR_EFER`,
  `EFER_LME`, `EFER_LMA`, and `EFER_NXE`; user selectors, `ArchSetTssRsp0`, `EFER_SCE`, and the
  `STAR`/`LSTAR`/`CSTAR`/`FMASK`/`GS_BASE`/`KERNEL_GS_BASE` MSR definitions are indeed absent.
- **`arch/x86_64/interrupts/stubs.asm` (lines 38–73)** — `isr_common` pushes `rax` through `r15`
  matching `KTRAP_FRAME` (`hal/halp.h:139-145`) and executes **no** `swapgs` on entry or exit.
- **`arch/x86_64/interrupts/exception.c` (lines 98, 162, 165–186)** — `KiExceptionDispatch`
  exempts only NMI (2), `#DF` (8), and `#MC` (18) from recovery (line 98) and bug-checks with
  `KAMOS_STOP_UNHANDLED_EXCEPTION` on every other non-fixup, non-kernel-stack-guard exception
  (line 162). `KiTrapDispatch` elevates `cpu->Irql` to `DEVICE_LEVEL` and restores `interrupted`
  at line 185 (with `IF=0` on interrupt-gate exceptions).
- **`sdk/include/kamos/status.h` and `docs/compatibility/provenance.md` (D06)** — Defines the 16
  D06-verified `[MS-ERREF]` 2.3.1 constants including `STATUS_NOT_IMPLEMENTED` (`0xC0000002u`),
  `STATUS_ACCESS_VIOLATION` (`0xC0000005u`), `STATUS_INVALID_PARAMETER` (`0xC000000Du`),
  `STATUS_UNSUCCESSFUL` (`0xC0000001u`), and `STATUS_INVALID_IMAGE_FORMAT` (`0xC000007Bu`).
  `STATUS_INVALID_SYSTEM_SERVICE` does **not** exist in `status.h` and is **not** cited in
  `provenance.md` D06. `[MS-ERREF]` 2.3.1 was **not** fetched or re-verified in this session.
- **`docs/adr/0006-syscall-abi.md`** — Specifies `syscall`/`sysretq` (or `iretq` fallback when
  `RCX` is not canonical or thread state was changed), `SFMASK` clearing `IF, TF, DF, AC` (no
  mention of `NT` yet), upper 32 bits of `rax` zero, `r10`/`rdx`/`r8`/`r9` args 1–4,
  `[rsp+0x28]` and up read once into kernel memory, stub bytes `4C 8B D1 B8 <n> 0F 05 C3`, and
  `sdk/syscalls/table.def`.
- **`docs/adr/0013-page-fault-policy.md`** — Rule 3 covers user-mode `#PF` termination with
  `STATUS_ACCESS_VIOLATION` (from Phase 6); it does not yet list `#DE`/`#UD`/`#GP`/`#SS`/`#AC`
  or `#NM`.
- **`Makefile` (lines 75, 164–166)** — `KSRC_DIRS ?= boot arch/x86_64 hal ntoskrnl tests/mm/kernel`
  already covers `arch/x86_64/syscall/` and `ntoskrnl/ps/` while excluding `tests/ps/user/`.
  `$(INITRD)` (`build/initrd.tar`) is currently created empty with `-T /dev/null` and the
  deterministic `ustar` flags cited by A07; `boot/grub/grub.cfg:6` loads `/boot/initrd.tar` as
  Multiboot2 module `"initrd"`.
- **`ntoskrnl/ke/ke_sched.c` (lines 35, 98–118, 292–302) and `ntoskrnl/ke/ke_internal.h` (line 39)**
  — `KAMOS_STATIC_ASSERT(sizeof(KTHREAD) <= 984u)` holds; `KiSwitchLocked` runs under
  `KiDispatcherLock` (rank 50) with `ArchIrqSave()`; `KiThread0.StackTop` is indeed `NULL`.
- **`ntoskrnl/mm/mm_space.c` (lines 98–99, 128–129, 140–148), `mm_frame.c` (lines 141–142),
  `mm_pagetable.c` (lines 120–137), `mm_usercopy.c` (lines 22–52), `mm_internal.h` (lines 18–19)**
  — `MiCreateAddressSpace` copies only `PML4[256..511]`; `MiDestroyAddressSpace` stops if the
  space is current or matches `CR3`; `MiSwitchAddressSpace` takes no lock and writes `CR3` and
  `mm->Current`; `mm_frame.c:141-142` reserves `Boot->Modules[i]`; `MmCopyFromUser`/`MmCopyToUser`
  assert `PASSIVE_LEVEL` and enforce `MiIsUserRange` (`[0x10000, 0x7FFFFFFEFFFF]`).
  - **Minor precision note (`mm_pagetable.c:129`):** `MiEnsureLeaf` sets `MI_PTE_USER` when
    allocating a new intermediate table for a user mapping, and leaves an already-present
    intermediate entry unchanged (safe for fresh user spaces whose `PML4[0..255]` start empty;
    worth confirming with A04 if any mixed-privilege entry can ever share an intermediate table).
  - **Minor redundancy note (`W3-A07-process-syscall.md:83`):** checking
    `Frame->Rip >= MI_USER_FIRST && Frame->Rip <= MI_USER_LAST` (`0x10000`–`0x00007FFFFFFEFFFF`)
    already implies `(Frame->Rip >> 47) == 0` (canonical user address) and excludes both 64 KiB
    guard bands.
- **`arch/x86_64/cpu/cpu.c` and `hal/halp.h`** — No code currently configures `CR0.EM`, `CR0.TS`,
  `CR4.OSFXSR`, `fxsave`/`fxrstor`, or `XSAVE`.
- **`sdk/include/kamos/ps.h`** — All five public functions match the methodology note.
  `HalGetBootInformation()` is declared at `sdk/include/kamos/boot.h:72`.

## Answers to A07's 8 open questions

1. **Methodology acceptance and Phase 5 (A06) sequencing.** **Accepted, with conditions C1–C9.**
   No Phase 6 implementation commit (`ntoskrnl/ps/`, `arch/x86_64/syscall/`) is permitted before
   Phase 5 (A06) completes and the Wave 2 gate closes, unless an explicit dated founder sequencing
   waiver is recorded.
2. **Exact `NTSTATUS` for (a) invalid/out-of-range syscall number and (b) nonzero upper 32 bits of
   `rax`.** Keep `sdk/include/kamos/status.h` unchanged for now because `[MS-ERREF]` 2.3.1 was
   **not** re-fetched in this review session and `STATUS_INVALID_SYSTEM_SERVICE` is not yet in
   `provenance.md` D06. Use existing verified codes:
   - (a) out-of-range or unimplemented service number: **`STATUS_NOT_IMPLEMENTED`**
     (`0xC0000002u`);
   - (b) nonzero upper 32 bits of `rax`: **`STATUS_INVALID_PARAMETER`** (`0xC000000Du`).
   If distinct `STATUS_INVALID_SYSTEM_SERVICE` is later needed for PE/Win32 fidelity (ADR-0011),
   add it in a dedicated A01 PR only after verifying the numeric value against live `[MS-ERREF]`
   2.3.1 and adding a D06-style entry to `docs/compatibility/provenance.md`.
3. **`IA32_FMASK` (`SFMASK`).** **Yes, clear `NT` (bit 14, `0x4000`) as well**, alongside `IF`
   (`0x200`), `TF` (`0x100`), `DF` (`0x400`), and `AC` (`0x40000`), for
   **`IA32_FMASK = 0x44700ull`**. This prevents a user-controlled `NT` flag from causing `#GP` on
   any `iretq` taken in kernel context or fallback. A01 will amend ADR-0006 in a follow-up docs PR
   before Slice 4 merges (no ADR edit is made here).
4. **ADR-0006 `iretq` fallback for non-canonical or kernel-range `rcx`.** **Approved: reject and
   terminate before executing `sysretq` or `iretq`.** While still on the kernel stack with `IF=0`
   and kernel `GS`, verify `Frame->Rip` (saved `rcx`) lies in `[MI_USER_FIRST, MI_USER_LAST]`.
   If it is non-canonical or outside that range, never execute `sysretq` or `iretq` to it; log the
   rejection, restore `PASSIVE_LEVEL` / `IF=1` on the kernel stack, and call
   `PspTerminateCurrentProcess(STATUS_ACCESS_VIOLATION)`. Reserve `iretq` fallback solely for
   valid canonical user-range `Frame->Rip` when `ForceIret` is set or selectors require `iretq`.
5. **ADR-0013 rule 3 scope for ring-3 exceptions.** **Expand to synchronous user-originated fatal
   faults** — `#DE` (0), `#NM` (7, if triggered under C8), `#UD` (6), `#SS` (12), `#GP` (13),
   `#PF` (14), and `#AC` (17) — whenever `(Tf->Cs & 3) == 3`: log `EXC ... action=terminate_process`
   and perform deferred `PASSIVE_LEVEL` termination rather than `KeBugCheckEx`. Keep `NMI` (2),
   `#DF` (8), and `#MC` (18) as unrecoverable kernel stops even if raised while executing ring 3
   (`exception.c:98`). Return `STATUS_ACCESS_VIOLATION` for `#PF` (and `#GP`/`#SS`/`#AC` in Phase
   6) and `STATUS_UNSUCCESSFUL` for `#DE`/`#UD`/`#NM` until `[MS-ERREF]`-verified exception codes
   are added with provenance. A01 will amend ADR-0013 before Slice 2 modifies `exception.c`.
6. **Wave 2 lock-rank collision (`KernelSpace.Lock` vs rank-30 `KMUTEX` and `LockSlots[]`).**
   **Resolved in [`RFC-0003`](../../rfc/RFC-0003-kernel-space-lock-rank.md)** (merged on `main` at
   `c4a6fc0`, PR #27): promote `KernelSpace.Lock` to rank `40` (`LOCK_RANK_KERNEL_SPACE`) and
   replace `mm_hw_kernel.c` `LockSlots[]` with 3 static spinlock records plus an embedded `KMUTEX`
   per user `ADDRESS_SPACE`. Implementation of `RFC-0003` (A01/A04/A05) must land **before Slice 3**.
7. **`sdk/syscalls/table.def` and `KAMOS_KTEST` gating.** **Approved** to create
   `sdk/syscalls/table.def` in Phase 6 Slice 1 (owned by A07, closing the `table.def` part of
   `BOARD` D09) with Kamos-NT numbering only (never copied from Windows). Gate all bring-up test
   syscalls (`NtTestPing`, `NtTestStackArgs`, `NtTestProbeRead`, any non-canonical `rcx` test
   hook, and `NtDebugWrite` unless promoted to a permanent contract) behind
   `#if defined(KAMOS_KTEST) && KAMOS_KTEST` so `KAMOS_KTEST=0` builds omit them completely
   (mirroring `W2-O10` / `HalpTestHoldTimerEoi`). Keep `tests/ps/user/` excluded from `KSRC_DIRS`.
8. **FPU/SIMD/XMM policy for Phase 6 (`threat-model.md` B2).** **GPR-only user code in Phase 6;
   defer `fxsave`/`fxrstor` and `OSFXSR` to Phase 10.** Because neither `cpu.c` nor `halp.h`
   currently sets `CR0.EM`, `CR0.TS`, or `CR4.OSFXSR`, A03+A07 must confirm `CR4.OSFXSR == 0`
   (blocking SSE with `#UD`) and set `CR0.EM = 1` or `CR0.TS = 1` (blocking x87 with `#NM`,
   terminating the offending user process per answer 5) so accidental FP/SIMD usage cannot leak
   stale state between processes. Keep `docs/security/threat-model.md` B2 marked deferred until
   per-thread save/restore and clear-on-first-use land in Phase 10 before PE code runs.

## Conditions

- **C1. Respect Phase 5 and Wave 2 sequencing.** Methodology acceptance only. No code in
  `ntoskrnl/ps/` or `arch/x86_64/syscall/` (and no status change past `Planned` in
  `docs/status/ps.md`) until Phase 5 (A06) completes and the Wave 2 gate closes, or a dated
  founder sequencing waiver is recorded.
- **C2. Freeze `sdk/include/` and document status/ADR follow-ups.** Do not modify
  `sdk/include/kamos/ps.h` or `sdk/include/kamos/status.h` in Phase 6 Slices 1–4
  (`make headers-check` remains `OK`). Apply answer 2 (`STATUS_NOT_IMPLEMENTED` /
  `STATUS_INVALID_PARAMETER`). Record the `IA32_FMASK` `NT` bit (answer 3) and expanded user
  fault scope (answer 5) as A01 amendments to ADR-0006 and ADR-0013 before Slices 4 and 2
  respectively. Do not add `STATUS_INVALID_SYSTEM_SERVICE` without live `[MS-ERREF]` 2.3.1
  verification and a `provenance.md` entry.
- **C3. `RFC-0003` prerequisite before Slice 3.** `RFC-0003` (rank-40 `LOCK_RANK_KERNEL_SPACE`
  and removal of `mm_hw_kernel.c` `LockSlots[]`) must be implemented before Slice 3 creates
  concurrent user processes. Keep rank-10 (`HANDLE_TABLE`) and rank-20 (`NAMESPACE`) mutexes
  outside `Mm*` calls where feasible.
- **C4. `swapgs`, IST safety, and `TSS.RSP0` / `KernelSyscallRsp` switching.** Coordinate A03
  changes to `hal/halp.h`, `gdt.c`, and `stubs.asm` so every interrupt/exception entry and exit
  performs conditional `swapgs` gated by `(CS & 3) == 3`, IST handlers (`#NMI`, `#DF`, `#MC`)
  never rely on user `gs:` during the `syscall`/`sysretq` window, and `KiSwitchLocked` updates
  `TSS.RSP0` (with `KiBootStackTop` fallback for `KiThread0`), `KCPU_SYSCALL_DATA.KernelSyscallRsp`,
  and `CR3` (only when `nextSpace != MmGetCurrentAddressSpace()`).
- **C5. Non-canonical `rcx` safety, `IA32_FMASK = 0x44700ull`, and GPR scrubbing.** Program
  `IA32_FMASK = 0x44700ull` (`IF|TF|DF|NT|AC`), `IA32_CSTAR = 0`, and `EFER.SCE = 1` (preserving
  `LME|LMA|NXE`). Validate `Frame->Rip` is inside `[MI_USER_FIRST, MI_USER_LAST]` before `swapgs`
  and user `rsp` restore; terminate with `STATUS_ACCESS_VIOLATION` instead of executing `sysretq`
  or `iretq` on a bad `rcx`. Scrub unused caller-saved GPRs in both `PspEnterUserMode` and syscall
  return, and sanitize `r11` (`IOPL`, `NT`, `VM`, `RF`, `AC`, `TF` cleared; bit 1 and `IF` set).
- **C6. Single-fetch user copy and W^X ELF64/ustar validation.** Extract stack arguments 5+
  **once** from `Frame->Rsp + 0x28` via `MmCopyFromUser`; copy all user buffers solely via
  `MmCopyFromUser`/`MmCopyToUser`. Validate `ustar` headers/checksums/paths and ELF64 `PT_LOAD`
  segments strictly (no W+X, no overlap, no wrap, `p_filesz <= p_memsz`, all segments and
  `e_entry` inside `[MI_USER_FIRST, MI_USER_LAST]`), confirming `MiEnsureLeaf` (`mm_pagetable.c:129`)
  grants `MM_PROT_USER` on every intermediate table of every user mapping.
- **C7. Deferred `PASSIVE_LEVEL` termination for ring-3 faults.** Never invoke
  `PsTerminateProcess` from `KiExceptionDispatch` (`DEVICE_LEVEL`, `IF=0`). Check `(Tf->Cs & 3) == 3`,
  exempt `NMI`/`#DF`/`#MC`, lower `cpu->Irql` to `PASSIVE_LEVEL`, verify lock depth `0`, and
  terminate only the offending process per answer 5.
- **C8. `table.def` `KAMOS_KTEST` gating and GPR-only FPU/SIMD containment.** Gate all bring-up
  test syscalls behind `KAMOS_KTEST` (verify `KAMOS_KTEST=0` exposes none) and keep
  `tests/ps/user/` out of `KSRC_DIRS`. Keep Phase 6 user programs GPR-only with `CR4.OSFXSR = 0`
  and `CR0.EM`/`CR0.TS` set (answer 8); record FPU/SIMD save/restore as deferred to Phase 10.
- **C9. Verification, mutation checks M1–M6, and A10 replay.** Pure parsers/decoders
  (`ps_initrd.c`, `ps_elf.c`, `ps_scdecode.c`) must pass `make test-host` under GCC and Clang
  ASan/UBSan. In-kernel QEMU manifests must pass on both `qemu64` and `max` (SMAP/SMEP), debug
  and release, on pinned-compiler CI, proving zero frame/pool leaks and exact ADR-0006 stub bytes.
  `tests/ps/mutation-check.sh` must kill at least M1–M6 (plus a `KAMOS_KTEST=0` check on test
  syscalls). No `Tested (QEMU)` label before independent A10 replay; record Linux/CI runs as
  Linux/CI (never WSL2 or hardware).

## Limits

- This review approves **methodology only** and authorizes no code before C1 is cleared.
- It makes **no** `[MS-ERREF]` verification claim for `STATUS_INVALID_SYSTEM_SERVICE` or any new
  status constant beyond the 16 codes in `docs/compatibility/provenance.md` D06.
- It does not edit `sdk/include/`, `docs/adr/0006-syscall-abi.md`,
  `docs/adr/0013-page-fault-policy.md`, `Makefile`, `hal/`, `ntoskrnl/`, or `.github/`.
- No PE32+ loader, `ntdll.dll`, TEB/PEB, TLS, ACL/token enforcement, SMP `GS`/TLB shootdown,
  FPU/SIMD context switch, hardware verification, or gate sign-off is claimed here.

## Addendum (2026-12-30): founder sequencing waiver

On 2026-12-30, after `W3-A06` merged (PR #38–#42), the founder granted a separate dated sequencing
waiver authorizing `W3-A07` implementation while `G-W2` remains **open and unsigned**. See
[`docs/coordination/tasks/W3-A07-waiver.md`](../tasks/W3-A07-waiver.md). The original decision and
C1 text above are preserved unchanged.

- **C1 (cleared for `W3-A07` implementation only):** `ntoskrnl/ps/`, `arch/x86_64/syscall/`,
  `sdk/syscalls/table.def`, `tests/ps/`, and coordinated minimal
  `hal/`/`arch/x86_64/`/`ntoskrnl/ke/`/`Makefile` plumbing (per C4/C7/C8) may start once
  `W3-A07-waiver.md` merges on `main`. `G-W2` remains **OPEN** and unsigned.
- **C2 (ADRs merged; `sdk/include/` still frozen):** ADR-0006, ADR-0013, and `threat-model.md` B2
  amendments merged in PR #32 (`a1c2e88`). `sdk/include/kamos/ps.h` and `sdk/include/kamos/status.h`
  remain frozen.
- **C3 (`RFC-0003` merged):** [`RFC-0003`](../../rfc/RFC-0003-kernel-space-lock-rank.md)
  implementation merged in PR #31 (`f0f8ec2`) with cleanup and `mm mutex_pool_rank` in PR #36
  (`6632578`).
- **C4–C9:** Remain in full force. This addendum is not a `G-W2` or `G-W3` gate signature and not
  an A10 replay.

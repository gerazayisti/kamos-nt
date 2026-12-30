<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Wave 3 methodology: Processes, user threads, and system call dispatch (A07)

Date: 2026-12-30. Owner: A07 (`ntoskrnl/ps/`, `arch/x86_64/syscall/`).
Status: **Drafted (methodology only — authorizes no code). Awaits A01 acceptance and Phase 5 (A06) completion before any implementation commit.**

## 1. Goal in observable terms

Once accepted, Phase 5 (A06) complete, and implemented (Phase 6 / v0.1 acceptance criterion 7):
- Every function in `sdk/include/kamos/ps.h` (`PsCreateProcessFromImage`, `PsGetCurrentProcess`, `PsGetCurrentThread`, `PsTerminateProcess`, `PsWaitForProcess`) is implemented once with no public signature changes (`make headers-check` remains `OK`).
- `make iso` packs a minimal user-mode program into `build/initrd.tar` (loaded as Multiboot2 module `"initrd"` by `boot/grub/grub.cfg`).
- `make test` and the Phase 6 QEMU scenario manifest boot headless on both `qemu64` (no SMAP/SMEP) and `max` (SMAP/SMEP enabled) and exit with code `33` (`HAL_EXIT_TESTS_PASSED`), printing `KTEST ps ... PASS` lines proving:
  1. The kernel locates `"initrd"` via `HalGetBootInformation()`, parses the `ustar` archive, loads the user image into a fresh `ADDRESS_SPACE` with W^X mappings (`RX` code, `RW` data/stack, unmapped guard page below stack), creates a `HANDLE_TABLE`, and transitions to ring 3 (`CS = 0x2B`, `SS = 0x23`).
  2. The ring-3 program invokes Kamos-NT syscalls using the ADR-0006 stub shape (`4C 8B D1 B8 <n> 0F 05 C3`), including stack arguments (argument 5+), and receives the expected `NTSTATUS` values and copied outputs.
  3. Passing a kernel-space pointer (e.g., `0xFFFF800000000000`, `0xFFFFFFFF80000000`), null-guard pointer, unmapped user pointer, or non-canonical/overflowing `(ptr, len)` range returns `STATUS_ACCESS_VIOLATION` with no kernel stop; passing a nonzero upper 32 bits in `rax` or an out-of-range service number is rejected; returning with a non-canonical `rcx` does not trigger a ring-0 `#GP` privilege failure.
  4. A deliberate user-mode `#PF` terminates only the offending process with `STATUS_ACCESS_VIOLATION` (ADR-0013 rule 3); the kernel continues and subsequent tests pass.
  5. The normal user program exits cleanly via syscall; `PsWaitForProcess` observes its exit status; process teardown destroys the handle table and address space and frees all mapped frames/pool blocks with zero leaks.

## 2. Approach

Kamos-NT keeps process and thread internals opaque in `sdk/include/kamos/ps.h`. Pure logic (ustar archive parsing, ELF64 `PT_LOAD` validation, syscall number/range decoding, canonicality checks) is factored into host-compilable C11 files with no inline assembly so it runs under host ASan/UBSan before entering the kernel.

**`EPROCESS` and `ETHREAD` metadata (`ntoskrnl/ps/ps_process.c`).**
- `EPROCESS` (Kamos-NT internal struct, allocated from `NonPagedPool` with tag `'PROC'`, and once Phase 5 lands, registered as an `OBJECT_TYPE` with `ObCreateObjectType` or wrapped inside an OB body — see Section 7 question for A06/A01):
  - `ULONG ProcessId` (monotonic non-zero ID; never reused during v0.1).
  - `ADDRESS_SPACE *AddressSpace` (created via `MmCreateAddressSpace`, destroyed via `MmDestroyAddressSpace` only after all user pages are unmapped/freed and no thread has it current).
  - `HANDLE_TABLE *HandleTable` (created via `ObCreateHandleTable`, destroyed via `ObDestroyHandleTable`).
  - `LIST_ENTRY ThreadList` (threads belonging to the process) and `ULONG ActiveThreadCount`.
  - `KEVENT ExitEvent` (`NotificationEvent`, initially unsignaled; signaled on process exit so `PsWaitForProcess` wakes cleanly at `PASSIVE_LEVEL`).
  - `NTSTATUS ExitStatus`, `BOOLEAN Terminating`, `BOOLEAN Exited`.
  - Linked list of owned user page mappings (`VA`, `PHYSICAL_ADDRESS`, `PageCount`) so `PsTerminateProcess` unmaps and frees every leaf frame before calling `MmDestroyAddressSpace` (respecting `mm.h:44-46`: `MmDestroyAddressSpace` frees page-table pages only).
  - Fixed-size/bounded copy of `Name` for diagnostics.
- `ETHREAD` (tag `'THRD'`/`'ETHR'`):
  - `EPROCESS *Process` (NULL for pure kernel threads).
  - `KTHREAD *KThread` (created via A05's `KeCreateThread` or internal `KeCreateProcessThread` seam).
  - `ULONG ThreadId`, `PVOID UserStackTop`, `ULONG64 UserEntryRip`, `BOOLEAN IsUserThread`, `BOOLEAN PendingTerminate`, `NTSTATUS PendingExitStatus`.
  - `KTHREAD` carries one opaque 8-byte back-pointer (`void *ThreadContext` or `ETHREAD *`) added by A05 — fitting comfortably within `ntoskrnl/ke/ke_sched.c:35`'s `KAMOS_STATIC_ASSERT(sizeof(KTHREAD) <= 984u)`.
- `PsGetCurrentProcess()` and `PsGetCurrentThread()` derive the current `ETHREAD *` and `EPROCESS *` from `KeGetCurrentThread()` (returning `NULL` for bootstrap/kernel threads without an `ETHREAD`).

**GDT/TSS ring-3 selectors and `TSS.RSP0` update (`arch/x86_64/cpu/gdt.c`, `ke_sched.c`).**
- `arch/x86_64/cpu/gdt.c` already defines the exact selector layout compatible with `IA32_STAR[63:48] = 0x18` (Intel SDM Vol. 3A 3.4.5, 5.8.8, 7.2.3; Vol. 2B `SYSRET`):
  - `0x00` null, `0x08` kernel code64 (`L=1, D=0, DPL=0`), `0x10` kernel data (`DPL=0`), `0x18` user code32 (unused slot for `SYSRET` base, `DPL=3`), `0x20` user data (`0x23` with RPL 3, `D/B=1, DPL=3`), `0x28` user code64 (`0x2B` with RPL 3, `L=1, D=0, DPL=3`), `0x30` 16-byte TSS descriptor.
- `Tss` is currently `static` in `gdt.c` and `hal/halp.h` omits `KI_SELECTOR_UCODE32`/`UDATA`/`UCODE64` and a setter. A03 exposes those constants and `void ArchSetTssRsp0(ULONG64 Rsp0)` (plus `ArchSetKernelGsBase` / per-CPU GS initialization; see below).
- On every context switch inside `KiSwitchLocked` (`ntoskrnl/ke/ke_sched.c:98`, holding `KiDispatcherLock` with `IF` saved via `ArchIrqSave()`), immediately before `KiSwitchContext(&prev->SavedRsp, next->SavedRsp)`:
  1. Update `TSS.RSP0` to `next->StackTop != NULL ? (ULONG64)(uintptr_t)next->StackTop : (ULONG64)(uintptr_t)KiBootStackTop` (handling `KiThread0`, whose `StackTop` is currently `NULL` in `ke_sched.c:293-302`).
  2. Update the per-CPU `KernelSyscallRsp` slot (used by `KiSyscallEntry`) to the same kernel stack top so `syscall` from ring 3 never reuses another thread's kernel stack.
  3. Switch address space if needed (next paragraph).

**`MmSwitchAddressSpace` on process switch (`KiSwitchLocked`).**
- Determine `nextSpace` = incoming thread's `Process->AddressSpace`, or `MmGetKernelAddressSpace()` for kernel threads.
- If `nextSpace != MmGetCurrentAddressSpace()`, call `MmSwitchAddressSpace(nextSpace)` (`mm.h:47-48`, `DISPATCH_LEVEL` only; `mm_space.c:140-148` validates `Magic`, writes `CR3`, and updates `mm->Current`). Skipping identical `Space` avoids unnecessary TLB flushes between kernel threads or sibling threads of one process.
- Note: `KiSwitchContext` runs strictly in the shared kernel half (`PML4[256..511]`, ADR-0005), so changing `CR3` right before `KiSwitchContext` keeps the kernel stack, code, and `KiDispatcherLock` mapped throughout the switch.
- On process teardown (`PASSIVE_LEVEL`, on `KiWorkerThread` or waiter outside the exiting thread's context), the exiting thread has already switched away to another thread/space before `MmDestroyAddressSpace` runs, satisfying `mm_space.c:128` (`Space != Current && CR3 != Space->Root`).

**`syscall`/`sysret` MSR setup, `swapgs`, and kernel stack transition (`arch/x86_64/syscall/`).**
- MSR initialization (`PspInitSyscallMsrs`, once at boot after GDT/TSS/per-CPU GS setup; Intel SDM Vol. 2B `SYSCALL`/`SYSRET`, Vol. 3A 5.8.8, Vol. 4 Table 2-2; AMD APM Vol. 2 ch. 6.1):
  - `IA32_EFER` (`0xC0000080`): read-modify-write to set `SCE` (bit 0), preserving `LME`, `LMA`, `NXE`.
  - `IA32_STAR` (`0xC0000081`): `(0x0018ull << 48) | (0x0008ull << 32)` -> `SYSCALL` loads `CS=0x08`, `SS=0x10`; `SYSRET` (64-bit) loads `CS=(0x18+16)|3=0x2B`, `SS=(0x18+8)|3=0x23`.
  - `IA32_LSTAR` (`0xC0000082`): canonical address of `KiSyscallEntry`.
  - `IA32_CSTAR` (`0xC0000083`): `0` (32-bit compatibility-mode `syscall` is not supported in v0.1).
  - `IA32_FMASK` (`0xC0000084`, `SFMASK` in ADR-0006): clear `IF` (`0x200`), `TF` (`0x100`), `DF` (`0x400`), `AC` (`0x40000`) -> `0x40700ull` (and confirm with A01 whether `NT` `0x4000` should also be cleared; see Section 7).
  - `IA32_GS_BASE` (`0xC0000101`) / `IA32_KERNEL_GS_BASE` (`0xC0000102`): initialize `IA32_GS_BASE` in kernel mode to a static per-CPU `KCPU_SYSCALL_DATA` block (`+0`: `KernelSyscallRsp`, `+8`: `UserRspScratch`, `+16`: `CurrentKThread`) and `IA32_KERNEL_GS_BASE` to `0` (user GS base; later the TEB pointer for `gs:[0x30]`/`gs:[0x58]` per ADR-0011).
- Entry stub `KiSyscallEntry` (`arch/x86_64/syscall/entry.asm`):
  1. Entered at CPL 0 with `IF=0`, `TF=0`, `DF=0`, `AC=0`, `rcx = user RIP`, `r11 = user RFLAGS`, `rsp = untrusted user RSP`.
  2. `swapgs` immediately to bring `KCPU_SYSCALL_DATA` into `gs:`.
  3. `mov [gs:8], rsp` (save untrusted user RSP without dereferencing it); `mov rsp, [gs:0]` (switch to current thread's kernel stack top).
  4. Build a full `KTRAP_FRAME`-shaped record on the kernel stack (synthesizing `Ss = 0x23`, `Rsp = [gs:8]`, `Rflags = r11`, `Cs = 0x2B`, `Rip = rcx`, `ErrorCode = 0`, `Vector = 0`, and pushing all GPRs `rax..r15`). Maintain 16-byte stack alignment before calling C (`KiSyscallDispatch(KTRAP_FRAME *Frame)`).
  5. `sti` only *after* `swapgs`, stack switch, and frame save are complete; entry from ring 3 is always at `PASSIVE_LEVEL` (ADR-0009), so `KeGetCurrentIrql()` stays `PASSIVE_LEVEL` (verified with `ASSERT` in debug builds).
  6. Note on `stubs.asm`: `arch/x86_64/interrupts/stubs.asm` currently has no `swapgs` on entry/exit. Before any ring-3 code runs with `IF=1`, A03 must add conditional `swapgs` (`test qword [rsp + CS_OFF], 3; jz ...`) on interrupt/exception entry and exit (and ensure IST vectors `#NMI`/`#DF`/`#MC` do not corrupt `GS` if they interrupt the instruction window between `syscall`/`sysretq` and `swapgs`; see Section 6).
- **ADR-0006 calling shape and argument validation (`ntoskrnl/ps/ps_syscall.c`).**
  - Stub bytes in user mode: `4C 8B D1 B8 <n> 0F 05 C3` (`mov r10, rcx; mov eax, <num>; syscall; ret`; provenance D07, `chromium/src 9fd91410ef3d`).
  - `KiSyscallDispatch` validates:
    1. `(Frame->Rax >> 32) == 0` (upper 32 bits must be zero; ADR-0006) and `(ULONG)Frame->Rax < KAMOS_SYSCALL_COUNT`. Otherwise returns error status (see Section 7 for exact `NTSTATUS` code).
    2. Extracts register arguments: `arg1 = Frame->R10`, `arg2 = Frame->Rdx`, `arg3 = Frame->R8`, `arg4 = Frame->R9`.
    3. For services declaring `N > 4` arguments, reads `(N - 4) * 8` bytes **once** from `(const void *)(Frame->Rsp + 0x28)` into a local kernel `ULONG64 stackArgs[]` buffer via `MmCopyFromUser` (W2-16). Never dereferences `Frame->Rsp`, never reads user stack twice (no double fetch). If `MmCopyFromUser` fails, returns `STATUS_ACCESS_VIOLATION`.
    4. Every user pointer argument (input struct, output buffer, string buffer) is copied into/out of kernel stack/pool memory **exclusively** via `MmCopyFromUser`/`MmCopyToUser` (W2-16, `MiIsUserRange` + exact `.kfixup` + `stac`/`clac` when `CR4.SMAP` is set). Integer overflow on `(addr, len)` is rejected inside `MiIsUserRange`.
    5. Service numbers are generated from `sdk/syscalls/table.def` (owned by A07; not yet in tree — see Section 7). Minimal Phase 6 bring-up syscall table (Kamos-NT numbers, never copied from Windows): `NtTestPing` (echoes/checks scalar args + writes output via `MmCopyToUser`), `NtTestStackArgs` (reads args 5 and 6 from `[rsp+0x28]`/`[rsp+0x30]`), `NtTestProbeRead` (reads caller-supplied user pointer via `MmCopyFromUser` so kernel-pointer rejection is tested end-to-end), `NtDebugWrite` (bounded buffer copied via `MmCopyFromUser` and printed via `HalDebugConsoleWrite`), `NtTerminateProcess` (current process, exit status).
    6. Checks whether `PendingTerminate` is set after dispatch (or before return); if so, calls `PspTerminateCurrentProcess` at `PASSIVE_LEVEL`.
- **Safe return path (`sysretq` vs `iretq` fallback).**
  - Before restoring user `rsp` and executing `swapgs`:
    1. `cli` so no interrupt arrives during the teardown window.
    2. Validate `Frame->Rip` (saved from `rcx`) is a canonical user-mode address (`Frame->Rip >= MI_USER_FIRST && Frame->Rip <= MI_USER_LAST`, and strictly `((Frame->Rip >> 47) == 0)`). Also verify the return uses the fast path only when `Frame->Cs == 0x2B`, `Frame->Ss == 0x23`, and no kernel modification flagged `ForceIret`.
    3. Sanitize `Frame->Rflags` (saved from `r11`): clear `IOPL` (`bits 13:12`), `NT` (`bit 14`), `VM` (`bit 17`), `RF` (`bit 16`), `AC` (`bit 18`), `TF` (`bit 8` unless debugging); force reserved bit 1 (`0x2`) and `IF` (`0x200`).
    4. **Fast path (`sysretq`)**: zero caller-saved/unused GPRs that could leak kernel addresses (`rdi`, `rsi`, `rdx`, `r8`-`r10`, plus `rax` holds `NTSTATUS`), restore `rbx`, `rbp`, `r12`-`r15`, load `rcx = Frame->Rip`, `r11 = sanitized RFLAGS`, `mov rsp, Frame->Rsp`, `swapgs`, `o64 sysret` (`sysretq`).
    5. **Fallback (`iretq`)**: if `Frame->Rip` (return `rcx`) is non-canonical or outside user range, or `ForceIret` is set, keep kernel stack and kernel `GS`, check if `Frame->Rip` is non-canonical or kernel-range (terminate process with `STATUS_ACCESS_VIOLATION` before `iretq` rather than taking a ring-0 `#GP` — open confirmation item for A01 in Section 7), otherwise restore GPRs, clear scratch GPRs, `swapgs`, and execute `iretq`.
- **Initial transition to ring 3 (`PspEnterUserMode`).**
  - Entered on the new thread's `KiThreadTrampoline` (`PASSIVE_LEVEL`, lock depth 0) after `PsCreateProcessFromImage` has mapped code/data/stack into `Process->AddressSpace` and queued the thread.
  - Builds a synthetic ring-3 `iretq` frame (`SS=0x23`, `RSP=UserStackTop`, `RFLAGS=0x202`, `CS=0x2B`, `RIP=UserEntryRip`), clears all GPRs to `0` (prevents kernel address leaks), `cli`, `swapgs`, `iretq`.

**Minimal user program loaded from `initrd.tar`.**
- Format: **minimal static ELF64 subset** (`e_ident` = `\x7FELF`, `ELFCLASS64`, `ELFDATA2LSB`, `e_type = ET_EXEC`, `e_machine = EM_X86_64`, `e_phoff`/`e_phnum`/`e_phentsize` bounds-checked with overflow-safe arithmetic; accept `PT_LOAD` segments only; reject `PT_INTERP`/`PT_DYNAMIC`/zero segments/overlapping ranges/non-page-aligned conflicting permissions/`p_filesz > p_memsz`/any segment outside `[MI_USER_FIRST, MI_USER_LAST]`, or W+X segment; verify `e_entry` lies inside an executable `PT_LOAD` segment).
- Archive: minimal read-only `ustar` parser (`ntoskrnl/ps/ps_initrd.c`) reading `Boot->Modules[i]` named `"initrd"` via `MmPhysicalToVirtual(mod->Base)` (A04's `ntoskrnl/mm/mm_frame.c:142` already reserves boot module frames in the frame DB). Rejects bad magic, bad header checksum, invalid octal fields, truncated entries, or `..`/leading-`/` paths.
- User program (`tests/ps/user/hello.asm`, built with `nasm -f elf64` + `x86_64-elf-ld` using ADR-0006 stubs, linked at `0x140000000` — above the legacy 4 GiB low identity range and matching ADR-0011's default base):
  1. Executes in ring 3; reads `cs` to verify RPL == 3 (passed to `NtTestPing`).
  2. Calls `NtTestPing` with valid user output buffer; checks `NT_SUCCESS` and echoed value.
  3. Calls `NtTestStackArgs` with 6 arguments; verifies args 5 and 6 arrived intact.
  4. Calls `NtTestProbeRead` with a kernel address (`0xFFFF800000000000` and `0xFFFFFFFF80000000`), null-guard (`0x0`), and wraparound `(0x00007FFFFFFEFFF0, 0x100)`; asserts each returns `STATUS_ACCESS_VIOLATION`.
  5. Calls `NtDebugWrite` with a short ASCII marker string.
  6. Calls `NtTerminateProcess(0)` with `STATUS_SUCCESS`.
  - A second tiny mode/image (or arg passed in register/entry) triggers (a) a deliberate user-mode `#PF` write to `0x0` (ADR-0013 rule 3), and (b) a `syscall` with non-zero upper 32 bits in `rax` / invalid service number, and (c) a `syscall` leaving a non-canonical `rcx` test hook (or kernel-side return-frame test) to prove `sysretq` safety.

**User-mode exception handling (ADR-0013 rule 3).**
- `arch/x86_64/interrupts/exception.c:162` currently bug-checks on every non-fixup exception. With A03, when `(Tf->Cs & 3) == 3` and the exception is `#PF` (vector 14; confirm with A01 whether `#DE`/`#UD`/`#GP`/`#SS`/`#AC` in ring 3 also terminate the process), `KiExceptionDispatch` logs the decoded `EXC` line with `action=terminate_process` and marks the current `ETHREAD` `PendingTerminate = true`, `PendingExitStatus = STATUS_ACCESS_VIOLATION`, rather than calling `KeBugCheckEx`.
- Crucially, `KiExceptionDispatch` runs at `DEVICE_LEVEL` with `IF=0`, so it must **not** call `PsTerminateProcess` (`PASSIVE_LEVEL`) directly. Instead, `KiTrapDispatch` lowers `cpu->Irql` back to `PASSIVE_LEVEL` and calls `PspTerminateCurrentProcess(STATUS_ACCESS_VIOLATION)` (with `IF=1`, lock depth 0) before returning to ring 3.

**Allowed sources (ADR-0012):**
- Intel SDM Vol. 2B (`SYSCALL`, `SYSRET`, `IRET`, `SWAPGS`), Vol. 3A (3.4.5, 5.8.8, 6.14, 7.2.3), Vol. 4 (Table 2-2 MSRs).
- AMD APM Vol. 2 (ch. 6.1 System Call / Return, `STAR`/`LSTAR`/`SFMASK`/`KERNEL_GS_BASE`).
- System V AMD64 ABI and Microsoft Learn "x64 calling convention" (referenced in ADR-0006, ADR-0011).
- POSIX.1-2017 `ustar` archive format specification; System V gABI / ELF64 specification (temporary Phase 6 image format only).
- Kamos-NT ADRs: ADR-0002, ADR-0003, ADR-0005, ADR-0006, ADR-0007, ADR-0008, ADR-0009, ADR-0010, ADR-0011, ADR-0012, ADR-0013; RFC-0001, RFC-0002; `docs/architecture/lock-order.md`; `docs/compatibility/provenance.md` (D07).
- No Windows source, no ReactOS/Wine code, no disassembly of proprietary binaries.

## 3. Alternatives rejected

- **Raw headerless flat binary for Phase 6 user program.** Rejected: cannot separate `.text` (`RX`) from `.data`/`.bss` (`RW`) to preserve W^X (ADR-0005), has no magic/version check to trigger `STATUS_INVALID_IMAGE_FORMAT`, and cannot prove `e_entry` bounds. A minimal static ELF64 `PT_LOAD`-only subset reuses the repository's existing `nasm`/`x86_64-elf-ld` toolchain and lets `readelf` act as an independent oracle. (A small Kamos flat header with separate RX/RW sections remains a fallback if A01 prefers avoiding ELF parsing in `ntoskrnl/ps/`.)
- **Legacy `int 0x80` software interrupt instead of `syscall`/`sysret`.** Rejected by ADR-0006 and ADR-0011: incompatible with the `4C 8B D1 B8 <n> 0F 05 C3` `ntdll` stub shape.
- **Direct dereference of user pointers inside `#PF` fixup without `MiIsUserRange`.** Rejected by ADR-0005/W2-16: bypasses SMAP (`stac`/`clac`) and risks reading kernel mappings in the same `CR3` if a bug allows a kernel address through. All user memory goes exclusively through `MmCopyFromUser`/`MmCopyToUser`.
- **Single shared `TSS.RSP0` or single global kernel syscall stack.** Rejected: breaks preemptive multitasking (a timer IRQ preempting Thread A inside a syscall would overwrite Thread A's kernel stack when Thread B enters ring 0). Each thread already owns a guarded kernel stack (`KE_THREAD_STACK_SIZE`, W2-15); `TSS.RSP0` and `KCPU_SYSCALL_DATA.KernelSyscallRsp` switch with the thread in `KiSwitchLocked`.
- **Reusing `sysretq` unconditionally or skipping `rcx` canonicality check.** Rejected: Intel CPUs raise `#GP(0)` in CPL 0 on `sysretq` with non-canonical `rcx` after `swapgs` and user `rsp` restore, enabling privilege escalation (threat model B2, ADR-0006).
- **Calling `PsTerminateProcess` directly inside `KiExceptionDispatch`.** Rejected: violates ADR-0009 (`KiExceptionDispatch` runs at `DEVICE_LEVEL` with `IF=0`, while handle-table/address-space teardown acquires `KMUTEX`es at `PASSIVE_LEVEL`).

## 4. Order of work

No code before A01 accepts this note and Phase 5 (A06) completes (or explicit founder/A01 waiver). Then, smallest buildable/testable vertical slices (first slice removes the largest uncertainty — user-space parsers and table validation without needing ring 3, followed immediately by `swapgs`/`syscall` transition):

1. **Slice 1 — Pure host-tested parsers & syscall validator (`ntoskrnl/ps/ps_initrd.c`, `ps_elf.c`, `ps_scdecode.c`, `sdk/syscalls/table.def`).**
   Ustar archive parser, strict ELF64 `PT_LOAD` validator (W^X, user-range, overflow checks), and ADR-0006 `rax`/arg-count decoder. Host unit tests under GCC/Clang ASan+UBSan (`tests/ps/host/`). Removes parsing/bounds risk before touching ring 3.
2. **Slice 2 — A03/A05 arch plumbing prerequisites (`hal/halp.h`, `gdt.c`, `stubs.asm`, `exception.c`, `ke_internal.h`, `ke_sched.c`).**
   Done via owners' inboxes (or coordinated PRs): user selector macros, `ArchSetTssRsp0`, conditional `swapgs` on ring-3 traps/IRQs, `KTHREAD` back-pointer, `TSS.RSP0` + `KernelSyscallRsp` + `MmSwitchAddressSpace` hook inside `KiSwitchLocked`, and ADR-0013 rule-3 deferred termination path at `PASSIVE_LEVEL`. Existing Wave 1/2 manifests stay green.
3. **Slice 3 — `EPROCESS`/`ETHREAD` lifecycle (`ntoskrnl/ps/ps_process.c`).**
   `PsCreateProcessFromImage` (maps segments with `MmMapPagesInSpace`, builds guarded user stack, creates `HANDLE_TABLE`), `PsGetCurrentProcess`/`Thread`, `PsTerminateProcess` (unmaps & frees owned frames, destroys `HANDLE_TABLE`, switches away if self, destroys `ADDRESS_SPACE`), `PsWaitForProcess`. Tested with dummy kernel-only address space first, verifying 0 frame/pool leaks.
4. **Slice 4 — MSR setup, `KiSyscallEntry`, `KiSyscallDispatch`, `PspEnterUserMode` (`arch/x86_64/syscall/entry.asm`, `ntoskrnl/ps/ps_syscall.c`).**
   `IA32_EFER.SCE`, `STAR`, `LSTAR`, `CSTAR=0`, `FMASK`, `GS_BASE`/`KERNEL_GS_BASE`, `swapgs`, single-fetch `MmCopyFromUser` for arg 5+, `MmCopyFromUser`/`MmCopyToUser` validation, `sysretq` canonical `rcx` + `r11` sanitize / `iretq` fallback, clean GPR scrubbing.
5. **Slice 5 — Phase 6 user program, `initrd.tar` wiring (A02), QEMU scenarios & mutation checks (`tests/ps/`).**
   Tiny ring-3 ELF64 test program using ADR-0006 stubs; QEMU manifests covering `qemu64` and `max` (SMAP/SMEP), debug and release profiles, user `#PF` isolation, kernel-pointer rejection, non-canonical `rcx` test, and `NtTerminateProcess` + leak check.

## 5. Verification

| Deliverable | Test | Layer | Oracle (independent of code under test) | Evidence line |
|---|---|---|---|---|
| `ustar` archive parser | `test_ps_host` (`initrd`) | host (GCC+Clang ASan/UBSan) | Archive built by host `tar --format=ustar`; valid file byte-for-byte equal to source; corrupted checksum, bad magic, `../` path, and truncated entry each return `STATUS_INVALID_IMAGE_FORMAT` | `ps initrd: ustar parse and reject OK` |
| ELF64 `PT_LOAD` validator | `test_ps_host` (`elf`) | host (GCC+Clang ASan/UBSan) | ELF built by `x86_64-elf-ld` checked against `readelf -l`; W+X, `p_filesz > p_memsz`, kernel VA, null-guard VA, overlap, wrap, `PT_DYNAMIC`, and out-of-segment entry each return `STATUS_INVALID_IMAGE_FORMAT` | `ps elf: PT_LOAD W^X and bounds OK` |
| ADR-0006 decoder & stub bytes | `test_ps_host` (`scdecode`) + `objdump` | host + build | Machine bytes of user stub match `4C 8B D1 B8 <imm32> 0F 05 C3`; nonzero upper 32 bits of `rax` and `num >= COUNT` rejected | `ps abi: stub bytes and rax check OK` |
| `EPROCESS`/`ETHREAD` & `CR3`/`RSP0` switch | `ps lifecycle` | QEMU (`qemu64`, `max`) | Two user processes with distinct values mapped at identical user VA `0x140010000` each read only their own value across preemptive timer ticks; frame/pool counters match pre-test baseline after both exit | `ps lifecycle: isolated spaces and zero leaks` |
| Ring-3 entry & syscall round-trip | `ps syscall_ok` | QEMU (`qemu64`, `max`, dbg+rel) | User reads `CS & 3 == 3`, `NtTestPing` echoes scalar + writes output buffer, `NtTestStackArgs` returns exact sum/XOR of args 5 & 6, `NtDebugWrite` prints known serial token, exits with exact sentinel status observed by `PsWaitForProcess` | `ps syscall_ok: ring3, args 1-6, exit status OK` |
| Kernel-pointer & bad-arg rejection | `ps syscall_badptr` | QEMU (`qemu64`, `max`, dbg+rel) | Passing `0xFFFF800000000000`, `0xFFFFFFFF80000000`, `0x0`, `0x7FFFFFFEFFF0+0x100`, unmapped user VA, and bad user `rsp` (for arg 5) each return `STATUS_ACCESS_VIOLATION`; kernel stays alive and exits 33 | `ps syscall_badptr: kernel/null/wrap/rsp rejected` |
| Non-canonical `rcx` / `sysretq` safety | `ps sysret_canon` | QEMU (`qemu64`, `max`) | Return path invoked with synthetic non-canonical `rcx = 0x0000800000000000` and kernel `rcx = 0xFFFFFFFF80000000` takes fallback / terminates process cleanly without ring-0 `#GP` bug check; `r11` sanitizer clears `IOPL`/`NT`/`AC`/`TF` | `ps sysret_canon: non-canonical rcx safe` |
| User `#PF` isolation (ADR-0013 rule 3) | `ps user_pf` | QEMU (`qemu64`, `max`) | Deliberate ring-3 write to `0x0` emits `EXC v=14 ... action=terminate_process`; `PsWaitForProcess` sees `STATUS_ACCESS_VIOLATION`; kernel continues to next test and exits 33 | `ps user_pf: process killed, kernel alive` |
| Mutation checks | `tests/ps/mutation-check.sh` | host + QEMU (CI/A10) | Each mutation must turn red: (M1) omit `rax >> 32` check; (M2) skip `MmCopyFromUser` on arg 5; (M3) bypass `rcx` canonical check; (M4) skip `TSS.RSP0` update in `KiSwitchLocked`; (M5) skip `MmSwitchAddressSpace` in `KiSwitchLocked`; (M6) remove `stac`/`clac` on `max` CPU (SMAP) | `ps mutation: M1-M6 killed` |

Note: `docs/testing/evidence.md` records Linux/QEMU runs explicitly as Linux/TCG (never WSL2 or hardware), preserving any failed runs. Independent replay and mutation execution are left to A10.

## 6. Risks

- **Non-canonical `SYSRET` ring-0 `#GP` (Intel vs AMD difference).** Intel executes `#GP` in CPL 0 *after* `sysretq` checks `rcx` — if `rsp` and `GS` were already restored to user values, the `#GP` handler runs on an untrusted user stack with user `GS`. *Mitigation:* validate `rcx` is canonical **and** within `[MI_USER_FIRST, MI_USER_LAST]` while still on the kernel stack with `IF=0` and kernel `GS`, before `swapgs` and `mov rsp, user_rsp`. Test both `0x0000800000000000` and `0xFFFFFFFF80000000` under QEMU.
- **SMAP/SMEP faults on `max` CPU (absent on `qemu64`).** With `CR4.SMEP` and `CR4.SMAP` enabled (`arch/x86_64/cpu/cpu.c:32-51`), any accidental direct kernel dereference of user memory raises `#PF` (or `#UD` if `stac`/`clac` runs on `qemu64`). *Mitigation:* touch user memory solely through `MmCopyFromUser`/`MmCopyToUser` (W2-16); run every Phase 6 manifest on **both** `qemu64` and `max`.
- **Missing `swapgs` on interrupts/exceptions from ring 3, and IST window.** `arch/x86_64/interrupts/stubs.asm` currently executes no `swapgs`. Furthermore, an `#NMI`, `#DF`, or `#MC` (IST vectors) can fire in the 2-instruction window after `syscall` before `swapgs`, or after `swapgs` before `sysretq`. *Mitigation:* A03 adds conditional `swapgs` gated by `(CS & 3) == 3` for normal interrupts/exceptions, and IST paths either avoid `gs:` entirely (valid on UP v0.1, which uses `HalpCpu0`) or check `IA32_GS_BASE` sign bit before touching `gs:`.
- **Wave 2 lock-rank collision (`inbox/A01.md`, 2026-12-30, A05).** Creating/mapping user address spaces acquires per-process `KMUTEX` (rank 30) while `MmAllocatePool` / page-table allocation may acquire `KernelSpace.Lock` (spinlock, rank 30), and `arch/x86_64/mm/mm_hw_kernel.c` `LockSlots[]` requires LIFO release (vulnerable if two preempted threads hold rank-30 mutexes concurrently). *Mitigation:* resolve A01/A04/A05 decision before Slice 3; never hold a `HANDLE_TABLE` mutex (rank 10) across `Mm*` calls if avoidable, and keep `LockSlots[]` contention impossible until fixed.
- **User `RSP` pointing at kernel memory or unaligned stack.** *Mitigation:* `KiSyscallEntry` saves `rsp` to `[gs:8]` without dereferencing it, loads `KernelSyscallRsp`, and passes `Frame->Rsp + 0x28` to `MmCopyFromUser`.
- **Double fetch (TOCTOU) of syscall args or buffers.** *Mitigation:* copy stack arguments and caller buffers into kernel memory once before validating or acting on them (ADR-0006).
- **FPU/SIMD/XMM state leakage (`threat-model.md` B2).** Kernel uses `-mgeneral-regs-only` (ADR-0003), so kernel code never touches XMM/FP. Between two user processes, stale XMM/x87 state could leak if SSE/x87 is enabled. *Mitigation:* confirm in Slice 4/open question whether Phase 6 clears/saves XMM+x87 (`fxsave`/`fxrstor` or `CR0.TS` / zeroing) or keeps user code GPR-only until A03 enables `OSFXSR` — see Sections 7 & 8.
- **Kernel address leakage in return GPRs / stack.** *Mitigation:* zero unused GPRs before `sysretq`/`iretq` in both `PspEnterUserMode` and `KiSyscallEntry`.
- **Low identity map overlap (`W2-18` pending).** `mm_space.c:98` only copies `PML4[256..511]`, so new user spaces already have empty `PML4[0..255]`, and placing the test binary at `0x140000000` avoids `< 4 GiB` entirely; still confirm `W2-18` status before kernel-pointer rejection tests check low addresses.
- **Toolchain / build gap on `devbox`.** `devbox` lacks `nasm`, `qemu-system-x86_64`, `grub-mkrescue`, and `~/opt/cross`; all cross-builds, NASM assembly, and QEMU manifests must be verified on GitHub Actions CI (or founder WSL2) and never claimed passed locally.

## 7. Interfaces

**Needs from A01 (open questions / decisions before code):**
1. Accept this methodology note and confirm Phase 5 (A06) gate sequencing.
2. Exact `NTSTATUS` to return for (a) invalid/out-of-range syscall number, and (b) nonzero upper 32 bits of `rax` (`sdk/include/kamos/status.h` has `STATUS_INVALID_PARAMETER` and `STATUS_NOT_IMPLEMENTED`, but no `STATUS_INVALID_SYSTEM_SERVICE`).
3. Confirm `IA32_FMASK`: ADR-0006 specifies `IF | TF | DF | AC` (`0x40700`); should `NT` (bit 14, `0x4000`) also be cleared to prevent `#GP` on `iretq` fallback if user sets `NT`?
4. Confirm ADR-0006 `iretq` fallback policy for non-canonical/kernel `rcx`: terminate process with `STATUS_ACCESS_VIOLATION` before executing `iretq`, rather than letting `iretq` raise a ring-0 `#GP`.
5. Confirm ADR-0013 rule 3 scope: do ring-3 `#DE`, `#UD`, `#GP`, `#SS`, `#AC` also terminate the process (with suitable status) instead of bug-checking the kernel, or only `#PF` in v0.1?
6. Decision on Wave 2 lock-rank collision (`KernelSpace.Lock` vs rank-30 `KMUTEX` and `mm_hw_kernel.c` `LockSlots[]`, logged in `inbox/A01.md` 2026-12-30).
7. Confirm creation of `sdk/syscalls/table.def` (referenced in ADR-0006, currently missing per BOARD D09) and whether `Nt*` bring-up test syscalls are temporary or placed behind `KAMOS_KTEST`.
8. Confirm FPU/SIMD policy for v0.1 Phase 6 (`threat-model.md` B2: clear/save `fxsave`/`fxrstor` now vs GPR-only user program with `CR0.EM`/`OSFXSR` deferred to Phase 10).

**Needs from A02:**
- `Makefile` rule to populate `$(INITRD)` (`build/initrd.tar`, currently empty `-T /dev/null` at `Makefile:164-166`) with the built Phase 6 user ELF deterministically (`--sort=name --mtime=@$(SOURCE_DATE_EPOCH) --owner=0 --group=0 --numeric-owner --format=ustar`). Note `arch/x86_64/syscall/` and `ntoskrnl/ps/` are already matched by `KSRC_DIRS`.
- Confirm whether `tests/ps/user/` stays excluded from `KSRC_DIRS` (it must not be linked into `kernel.elf`).

**Needs from A03 (open questions / small HAL additions):**
1. Export `KI_SELECTOR_UCODE32` (`0x18u`), `KI_SELECTOR_UDATA` (`0x20u`), `KI_SELECTOR_UCODE64` (`0x28u`), `KI_RPL_USER` (`3u`), and `void ArchSetTssRsp0(ULONG64 Rsp0)` (plus `MSR_STAR`, `MSR_LSTAR`, `MSR_CSTAR`, `MSR_FMASK`, `MSR_GS_BASE`, `MSR_KERNEL_GS_BASE`, `EFER_SCE`) in `hal/halp.h` / `arch/x86_64/cpu/gdt.c`.
2. Add conditional `swapgs` on `(CS & 3) == 3` entry/exit in `arch/x86_64/interrupts/stubs.asm`, and confirm IST vectors (`#NMI`, `#DF`, `#MC`) do not read `gs:`.
3. Coordinate `KiExceptionDispatch` / `KiTrapDispatch` change in `arch/x86_64/interrupts/exception.c` for ADR-0013 rule 3 (ring-3 fault logs `EXC` and requests deferred `PASSIVE_LEVEL` process termination instead of calling `KeBugCheckEx`).
4. Confirm whether `CR4.OSFXSR` / `CR0.TS` are configured or left disabled (for FPU/SIMD policy).
5. Confirm `HalGetBootInformation()` `"initrd"` module name truncation/format assumptions remain unchanged.

**Needs from A04 (open questions / confirmation):**
1. Existing W2-16 `MmCopyFromUser`/`MmCopyToUser` (`ntoskrnl/mm/mm_usercopy.c`, `arch/x86_64/mm/usercopy.asm`) and W2-17 `MmCreateAddressSpace` / `MmDestroyAddressSpace` / `MmSwitchAddressSpace` / `MmMapPagesInSpace` / `MmUnmapPagesInSpace` (`sdk/include/kamos/mm.h`).
2. Confirm `Boot->Modules[i].Base..Base+Length` is always mapped in the direct map (`MmPhysicalToVirtual`) and reserved from allocation (`mm_frame.c:142` reserves it; confirm no eviction/unmap occurs before Phase 6 reads it).
3. Confirm `MmSwitchAddressSpace` called inside `KiSwitchLocked` with `IF=0` (under `KiDispatcherLock`, rank 50) is safe — `mm_space.c:140-148` currently takes no lock and only updates `CR3` and `mm->Current`.
4. Coordinate resolution of `mm_hw_kernel.c` `LockSlots[]` LIFO limitation and rank-30 `KernelSpace.Lock` collision before concurrent process creation.
5. Confirm `MmUnmapPagesInSpace` + `MmFreePhysicalPage` ordering satisfies `MmDestroyAddressSpace` (`mm.h:44-46`), and whether `MmMapPagesInSpace` enforces `MM_PROT_USER` on all intermediate page-table entries (`PML4E`/`PDPTE`/`PDE`/`PTE`).

**Needs from A05:**
- One opaque 8-byte `void *ThreadContext` (or `ETHREAD *`) field in `struct _KTHREAD` (`ke_internal.h:39`), plus `KiThread0.StackTop` fallback handling.
- Hook inside `KiSwitchLocked` (`ke_sched.c:98`) to update `TSS.RSP0`, `KCPU_SYSCALL_DATA.KernelSyscallRsp`, and call `MmSwitchAddressSpace` when switching processes.
- Internal helper (or `KeCreateThread` variant) to attach `ETHREAD *` before a new user thread is enqueued onto `KiReadyList` (avoiding a race where the thread runs on first tick before `ETHREAD` is linked).
- Existing `KEVENT`, `KWORK_ITEM`, `KeWaitForSingleObject`, `KeExitThread`, and `KiWorkerThread` reaper (W2-19).

**Needs from A06 (open questions / Phase 5 dependency):**
1. Completed `ObCreateHandleTable`, `ObDestroyHandleTable`, `ObInheritHandles`, `ObCloseHandle` (`sdk/include/kamos/ob.h`).
2. Confirm whether `EPROCESS` and `ETHREAD` should be registered as `OBJECT_TYPE`s via `ObCreateObjectType` in Phase 6 (and whether `ObCreateHandleTable` / `ObDestroyHandleTable` can be called safely from `DeleteProcedure` at `PASSIVE_LEVEL` without holding rank-10/rank-20 locks).
3. Confirm `SeGetCurrentToken()` stub remains safe to call from a user-mode syscall context once `Ps` creates user threads.

**Needs from A10:**
- Independent replay of Phase 6 QEMU scenarios and mutation checks (M1–M6) in `docs/testing/evidence.md`, plus fuzzing harness guidance for `ps_initrd.c`, `ps_elf.c`, and `ps_scdecode.c`.

**Provides:**
- `sdk/include/kamos/ps.h` implementation (`ntoskrnl/ps/`).
- `arch/x86_64/syscall/` (`syscall`/`sysret` entry, MSR setup, user-mode trampoline).
- `sdk/syscalls/table.def` format (ADR-0006; numbering changes remain RFCs).

## 8. Limits

This note is **methodology only**: it authorizes no code commit, PR, or contract change.

When Phase 6 is later implemented, it will **not**:
- implement a PE32+ loader, `ntdll.dll`, TEB/PEB, TLS, or `.pdata`/`.xdata` unwinding (Phase 10, A09);
- implement real tokens, ACLs, privilege checks, or security enforcement (Phase 7, A06);
- implement SMP / multi-CPU `GS` / TLB shootdowns (milestone M-SMP);
- implement `fork`, copy-on-write, demand paging, swapping, user-mode heap (`NtAllocateVirtualMemory`), or signals/APCs (later phases);
- implement a full POSIX `tar` or full ELF loader (no relocations, no dynamic linking, no `PT_INTERP`, no TLS segments, no debug sections);
- implement Win32/GUI or driver compatibility, or claim any Windows compatibility matrix row (ADR-0012);
- claim `Tested (QEMU)` before pinned-compiler CI runs and A10 independent replay (no `Tested (hardware)` until M-HW).

Target status label upon Phase 6 completion and A10 replay: `Tested (host)` for pure parsers/decoders (`ps_initrd.c`, `ps_elf.c`, `ps_scdecode.c`) and `Tested (QEMU)` for process lifecycle, ring-3 `syscall`/`sysret`, pointer validation, and user `#PF` isolation (`qemu64` and `max`).

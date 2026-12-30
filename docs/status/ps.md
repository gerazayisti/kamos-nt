# Status: Processes, syscalls

Owner: A07

All entries below are **`Implemented — CI only (Linux), awaits A10 replay`** (**NOT** `Tested (QEMU)`).
Authorizing waiver: [`W3-A07-waiver.md`](../coordination/tasks/W3-A07-waiver.md) (PR #43, `216dfcc`; `G-W2` and `G-W3` remain **OPEN**).
Implementation: PR #44 (`b64281c`), PR #45 (`60e0c6a`), PR #46 (`f7df27f`), PR #47 (`50ee6ae`), PR #48 (`81db7de`).

| Feature | Status | Evidence |
|---|---|---|
| Syscall table & ADR-0006 decoder (`sdk/syscalls/table.def`, `ps_scdecode.c`), `ustar` initrd & strict static ELF64 `PT_LOAD`-only W^X parsers (`ps_initrd.c`, `ps_elf.c`) | Implemented — CI only (Linux), awaits A10 replay | PR #45 (`60e0c6a`, CI `52754920095` & `main` `52756713197` 16/16): `test_ps` `pass=8 fail=0 skip=0` under GCC 13.3.0 & Clang 18.1.3 ASan/UBSan. `Mutation checks` `52760744766`: `M1` & `M3-host` KILLED (`2/2`) |
| Arch & scheduler ring-3 plumbing (`swapgs`, `TSS.RSP0`, `KiCpuSyscallData`, `CR0.EM`/`CR4.OSFXSR=0`, `ADR-0013` rule 3 hooks, `MmSwitchAddressSpace`) | Implemented — CI only (Linux), awaits A10 replay | PR #44 (`b64281c`, CI `52754837247` 16/16). `Mutation checks` `52760744766` (`max`, `debug`): `M4` (`ArchSetTssRsp0`) & `M5` (`MmSwitchAddressSpace`) KILLED |
| `EPROCESS`/`ETHREAD` lifecycle, `syscall`/`sysretq` + `iretq` fallback, `IA32_FMASK=0x44700`, single-fetch `MmCopyFromUser`, C5 canonical `Rip` reject, `KAMOS_KTEST` gating | Implemented — CI only (Linux), awaits A10 replay | PR #46 (`f7df27f`, CI `52757507033` & `main` `52759414381` 16/16). `Mutation checks` `52760744766`: `M2`, `M3-kernel`, `M6` (SMAP `stac`/`clac`) KILLED + `check-ktest0: PASS` (zero test symbols at `KAMOS_KTEST=0`) |
| Ring-3 user ELF64 test suite, initrd packing, QEMU `ps` tests & C9 mutations (`tests/ps/user/`, `hal/ktest/test_ps.c`, `tests/ps/mutation-check.sh`) | Implemented — CI only (Linux), awaits A10 replay | PR #47 (`50ee6ae`, CI `52759882127` & `main` `52760341824` 16/16); PR #48 (`81db7de`, CI `52760289781` & `main` `52760743297` 16/16, 4 cells): `ps abi`, `PS-RING3-OK`, `ps syscall_ok` (`syscalls=11 stack_sum=660`), `ps syscall_badptr` (`syscalls=4`), `ps sysret_canon` (`rejected=2 iret_forced=3`), `ps user_pf` (`exit=0xc0000005`), `ps lifecycle` (`exit_a=0x41 exit_b=0x42`), `KTEST-END pass=70 fail=0 skip=0`. `Mutation checks` `52760744766`: **26/26 executions KILLED** (`M1`–`M6`, `M3` host+kernel) |

## Explicit limits (Phase 6)

- **Executable format / runtime:** static ELF64 `PT_LOAD`-only (strict W^X) packed in read-only POSIX.1-2017 `ustar` initrd; **no** PE32+, **no** `ntdll.dll`, **no** TEB/PEB/TLS.
- **CPU state:** GPR-only context switch in Phase 6 (`CR0.EM=1`, `CR0.MP=0`, `CR4.OSFXSR=0`); **no** `fxsave`/`fxrstor` or FPU/SIMD context switch.
- **Security:** `SeAccessCheck` remains `Stubbed` (see [`se.md`](se.md)); **no** real ACL enforcement.
- **Topology:** single processor only; **no** SMP or TLB shootdown.
- **Verification scope:** CI only (Linux GitHub runners, TCG / host ASan/UBSan) — not WSL2, not hardware, not `Tested (QEMU)` until independent A10 replay completes.

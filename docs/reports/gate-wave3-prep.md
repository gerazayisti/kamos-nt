<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Wave 3 gate preparation (unsigned draft — NOT a signed gate)

- Date: 2026-12-30
- Base snapshot: `main` at `5f55fbf86b3e7d15dd38b187d9b9f9d9f2ca418d` (`5f55fbf`, PR #49 merge; `CI` run [`52761852554`](https://github.com/gerazayisti/kamos-nt/actions/runs/52761852554), **16/16 `success`**, CI only (Linux, TCG); `Mutation checks` run [`52762269953`](https://github.com/gerazayisti/kamos-nt/actions/runs/52762269953) on `5f55fbf` with `release`/`max`: GitHub reported 6/6 jobs `success`, **HOWEVER** raw logs show **25/26 executions `KILLED` and 1/26 `SURVIVED`** — `global shared Held[]/Depth` in `KE W2-19 C7` (`163305766136`, `KAMOS_DEBUG=0`, debug-only tracking) printed `SURVIVED` / `SURVIVORS DETECTED` (`exit 1`), masked by `| tee` under `shell: /usr/bin/bash -e {0}` without `pipefail` — see preserved failures below)
- Status: **UNSIGNED DRAFT — NOT A GATE CLOSURE.** Prepared for founder and A10 review only. Both **`G-W2`** ([`gate-wave2-prep.md`](gate-wave2-prep.md)) and **`G-W3`** remain **OPEN and UNSIGNED**. Do **not** treat this document as a closed gate, as an independent A10 replay, or as a `Tested (QEMU)` sign-off.

## Wave 3 inventory (`W3-A06` and `W3-A07`)

All GitHub Actions runs listed below are **CI only (Linux GitHub runners, TCG / host GCC & Clang ASan/UBSan)** — **not** WSL2, **not** KVM, **not** physical hardware, and **not** independent local A10 replay.

Prior Wave 3 methodology and ADR prep PRs (docs only, before waivers): PR #25 (`db446d2`, `W3-A06` methodology draft), PR #26 (`5793692`, `W3-A07` methodology draft), PR #27 (`c4a6fc0`, `W3-A06` C1–C8 acceptance), PR #30 (`4d3b5d3`, `W3-A07` acceptance), and PR #32 (`a1c2e88`, head `bd58681`, `W3-A07` C2 amendments to [`ADR-0006`](../adr/0006-syscall-abi.md), [`ADR-0013`](../adr/0013-page-fault-policy.md), and [`threat-model.md`](../security/threat-model.md) B2; PR CI [`52724615290`](https://github.com/gerazayisti/kamos-nt/actions/runs/52724615290) 16/16 `success`; `main` [`52725021190`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725021190) `cancelled`).

The Wave 2 baseline carried forward without local A10 replay — `W2-14` through `W2-19`, `RFC-0003` (incl. PR #36), and `W2-18` — is inventoried in [`gate-wave2-prep.md`](gate-wave2-prep.md).

### `W3-A06` — Phase 5 Object Manager, handle tables, ASCII namespace, and SE stub

Authorizing waiver: [`W3-A06-waiver.md`](../coordination/tasks/W3-A06-waiver.md) (clears C1 for `W3-A06` only; `G-W2` remains OPEN).

| PR / Merge SHA | Head SHA | Scope | CI run(s) — **CI only (Linux, TCG / host sanitizers)** | Observed result / caveats |
|---|---|---|---|---|
| PR #38 (`f3d566b`) | `ec5d9b5` | Dated founder sequencing waiver (`W3-A06-waiver.md`) | `main` [`52746424426`](https://github.com/gerazayisti/kamos-nt/actions/runs/52746424426) (`success`) | Docs-only waiver merged before any `ntoskrnl/ob/` or `ntoskrnl/se/` code |
| PR #39 (`46adb6f`) | `34f4a29` | `ntoskrnl/ob/*`, `ntoskrnl/se/se_stub.c`, `tests/ob/host/test_ob.{c,srcs}` | PR [`52747634546`](https://github.com/gerazayisti/kamos-nt/actions/runs/52747634546) (16/16 `success`); `main` [`52748125844`](https://github.com/gerazayisti/kamos-nt/actions/runs/52748125844) (16/16 `success`) | `test_ob` 7/7 (GCC 13.3.0 & Clang 18.1.3 ASan/UBSan; `11 program(s), 0 bad`); `W2-O10` `1/1/0`; `SeAccessCheck` / `SeGetCurrentToken` **`Stubbed`** |
| PR #40 (`a0e11fd`) | `94bdbd2` | `tests/ob/mutation-check.sh` + `ob-mutations` workflow job | PR [`52748545854`](https://github.com/gerazayisti/kamos-nt/actions/runs/52748545854) (16/16 `success`); `main` [`52749256546`](https://github.com/gerazayisti/kamos-nt/actions/runs/52749256546) (16/16 `success`) | `W2-O10` `1/1/0` PASS; mutation script verified via run `52749258329` below |
| `Mutation checks` | `a0e11fd` | `workflow_dispatch` (`debug`/`qemu64` for KE/HAL; host GCC ASan/UBSan for MM/OB) | [`52749258329`](https://github.com/gerazayisti/kamos-nt/actions/runs/52749258329) (4/4 jobs `success`) | **19/19 `KILLED`**: **5/5 OB C8** + 8/8 MM + 4/4 KE C7 + 2/2 HAL C8 (CI only, Linux; `release`/`max` not dispatched in this run) |
| PR #41 (`53a1542`) | `c8737b9` | In-kernel QEMU `ob` test suite (`hal/ktest/test_ob.c`, `tests/hal/all.manifest`) | PR [`52748629083`](https://github.com/gerazayisti/kamos-nt/actions/runs/52748629083) (16/16 `success`); `main` [`52750440097`](https://github.com/gerazayisti/kamos-nt/actions/runs/52750440097) (`cancelled`, superseded by PR #42) | `all` **64/64** across 4 cells (`ob handles`, `deferred_delete`, `access_dup`, `namespace`); TCG ratios `0.999938`–`0.999967` (band `0.98..1.02`) |
| PR #42 (`9262740`) | `e8b5901` | `W3-A06` evidence sync, `ob.md` / `se.md` status, `52749258329` log | PR [`52751662704`](https://github.com/gerazayisti/kamos-nt/actions/runs/52751662704) (16/16 `success`); `main` [`52752047735`](https://github.com/gerazayisti/kamos-nt/actions/runs/52752047735) (16/16 `success`) | Docs sync only; CI only (Linux, TCG) |

### `W3-A07` — Phase 6 processes, user threads, and system call dispatch

Authorizing waiver: [`W3-A07-waiver.md`](../coordination/tasks/W3-A07-waiver.md) (separate dated waiver clearing C1 for `W3-A07` only; `G-W2` and `G-W3` remain OPEN).

| PR / Merge SHA | Head SHA | Scope | CI run(s) — **CI only (Linux, TCG / host sanitizers)** | Observed result / caveats |
|---|---|---|---|---|
| PR #43 (`216dfcc`) | `7c702ec` | Separate dated founder sequencing waiver (`W3-A07-waiver.md`) | PR [`52752472821`](https://github.com/gerazayisti/kamos-nt/actions/runs/52752472821) (16/16 `success`); `main` [`52754248822`](https://github.com/gerazayisti/kamos-nt/actions/runs/52754248822) (`cancelled`) | Docs-only waiver merged before any `ntoskrnl/ps/` or `arch/x86_64/syscall/` code |
| PR #44 (`b64281c`) | `784381c` | Slice 2 arch & scheduler plumbing (`swapgs`, `TSS.RSP0`, `KiCpuSyscallData`, `CR0.EM`/`CR4.OSFXSR=0`, `ADR-0013` rule 3, `MmSwitchAddressSpace`) | PR [`52754837247`](https://github.com/gerazayisti/kamos-nt/actions/runs/52754837247) (16/16 `success`); `main` [`52755498275`](https://github.com/gerazayisti/kamos-nt/actions/runs/52755498275) (`cancelled`) | GPR-only ring-3 containment; no FPU/SIMD switch |
| PR #45 (`60e0c6a`) | `859fee8` | Slice 1 parsers (`sdk/syscalls/table.def`, `ps_initrd.c`, `ps_elf.c`, `ps_scdecode.c`, `tests/ps/host/test_ps.{c,srcs}`) | PR [`52754920095`](https://github.com/gerazayisti/kamos-nt/actions/runs/52754920095) (16/16 `success`); `main` [`52756713197`](https://github.com/gerazayisti/kamos-nt/actions/runs/52756713197) (16/16 `success`) | `test_ps` 8/8 (GCC 13.3.0 & Clang 18.1.3 ASan/UBSan; `12 program(s), 0 bad`) |
| PR #46 (`f7df27f`) | `6948ffd` | Slices 3–4 (`ps_kernel.h`, `ps_process.c`, `arch/x86_64/syscall/entry.asm`, `ps_syscall.c`, `PspInitSyscallMsrs()`) | PR [`52757507033`](https://github.com/gerazayisti/kamos-nt/actions/runs/52757507033) (16/16 `success`); `main` [`52759414381`](https://github.com/gerazayisti/kamos-nt/actions/runs/52759414381) (16/16 `success`) | `IA32_FMASK=0x44700`, single-fetch `MmCopyFromUser`, C5 canonical `Rip` reject, `KAMOS_KTEST` gating |
| PR #47 (`50ee6ae`) | `5f67dfe` | `tests/ps/mutation-check.sh` + `ps-host-mutations` / `ps-qemu-mutations` workflow jobs | PR [`52759882127`](https://github.com/gerazayisti/kamos-nt/actions/runs/52759882127) (16/16 `success`); `main` [`52760341824`](https://github.com/gerazayisti/kamos-nt/actions/runs/52760341824) (16/16 `success`) | Mutation harness verified via run `52760744766` below |
| PR #48 (`81db7de`) | `7710e79` | Slice 5 ring-3 user ELF64 suite, initrd packing, QEMU `ps` tests (`hello.asm`, `user.ld`, `hal/ktest/test_ps.c`, `Makefile`, `tests/hal/all.manifest`) | PR [`52760289781`](https://github.com/gerazayisti/kamos-nt/actions/runs/52760289781) (16/16 `success`); `main` [`52760743297`](https://github.com/gerazayisti/kamos-nt/actions/runs/52760743297) (16/16 `success`) | `all` **70/70** across 4 cells (`ps abi`, `PS-RING3-OK`, `ps syscall_ok`, `syscall_badptr`, `sysret_canon`, `user_pf`, `lifecycle`); TCG ratios `0.999961`–`0.999985` (band `0.98..1.02`); `W2-O10` `1/1/0` |
| `Mutation checks` | `81db7de` | `workflow_dispatch` (`debug`/`max` for QEMU jobs; host GCC ASan/UBSan for MM, OB, PS-host) | [`52760744766`](https://github.com/gerazayisti/kamos-nt/actions/runs/52760744766) (6/6 jobs `success`) | **26/26 executions `KILLED`** (8 MM + 5 OB + 4 KE + 2 HAL + 2 PS-host [`M1`, `M3-host`] + 5 PS-QEMU [`M2`, `M3-kernel`, `M4`, `M5`, `M6`]) + `check-ktest0: PASS` (both PS jobs). CI only (Linux; `release`/`qemu64` not dispatched here) |
| PR #49 (`5f55fbf`) | `f715c28` | `W3-A07` evidence sync, `ps.md` status, `52760744766` log | PR [`52761411150`](https://github.com/gerazayisti/kamos-nt/actions/runs/52761411150) (16/16 `success`); `main` [`52761852554`](https://github.com/gerazayisti/kamos-nt/actions/runs/52761852554) (16/16 `success`) | Docs sync only; CI only (Linux, TCG) |
| `Mutation checks` | `5f55fbf` | `workflow_dispatch` (`release`/`max` for QEMU jobs; host GCC ASan/UBSan for MM, OB, PS-host) | [`52762269953`](https://github.com/gerazayisti/kamos-nt/actions/runs/52762269953) (6/6 jobs `success` — **false green**, see caveat) | **25/26 executions `KILLED`, 1/26 `SURVIVED`**: 8/8 MM, 5/5 OB, 2/2 HAL W2-18, 2/2 PS-host + `check-ktest0: PASS`, 5/5 PS-QEMU + `check-ktest0: PASS`, **3/4 KE W2-19** (`global shared Held[]/Depth` **`SURVIVED`** under `KAMOS_DEBUG=0`, job `163305766136`; `SURVIVORS DETECTED` masked by `| tee` without `pipefail`). CI only (Linux) |

## `v0.1 Minimal kernel` acceptance criteria cross-reference (Phases 0–6)

Mapped against [`docs/roadmap.md`](../roadmap.md#v01-acceptance-criteria). Per `roadmap.md`, a version ships only when its acceptance criteria are observed and logged by A10.

| # | `v0.1` criterion (`docs/roadmap.md`) | Current CI evidence (**CI only — Linux, TCG**) | Still open before A10 sign-off |
|---|---|---|---|
| 1 | `make test` boots the ISO headless and exits with code 33 on `qemu64` and `max` CPUs. | `Build and boot` and `HAL scenarios` pass on all 4 cells (`qemu64`/`max` × `debug`/`release`) in PR #48 [`52760289781`](https://github.com/gerazayisti/kamos-nt/actions/runs/52760289781), `main` [`52760743297`](https://github.com/gerazayisti/kamos-nt/actions/runs/52760743297), and `main` [`52761852554`](https://github.com/gerazayisti/kamos-nt/actions/runs/52761852554) (`KTEST-END pass=70 fail=0 skip=0`, exit 33). | Local A10 WSL2/hardware replay (`make test` on `qemu64` and `max`, both profiles). |
| 2 | Exceptions `#DE`, `#UD`, `#GP`, `#PF` are decoded and logged; a deliberate page fault is handled. | Enforced by `tests/hal/all.manifest` (`exc de`, `exc ud`, `exc gp_noncanonical`, `exc gp_selector`, `pf not_present_read`/`write`/`null_guard`/`nx_fetch`/`write_read_only`, `pfpolicy *`, exact `EXC`/`EXC-PF` formats) plus `pf-device`, `pf-nofixup`, `pf-offbyone`, `stack-guard`, `idmap-removed`, and `ps user_pf` (`EXC v=14 ... action=terminate_process`). Passed across all 4 cells in CI. | Local A10 WSL2/hardware replay covering `W2-14`–`W2-19`, `W2-18`, and `W3-A07`. |
| 3 | Timer measured within 1 % over 10 s. | **NOT closed on TCG.** CI TCG ratios in PR #41 (`0.999938`–`0.999967`) and PR #48 (`0.999961`–`0.999985`) pass the **relaxed `0.98..1.02` TCG band** ([`RFC-0002`](../rfc/RFC-0002-wave1-test-contracts.md) addendum 3, `BOARD.md` `D21`). | **`M-HW` OPEN:** 1 % band (`0.99..1.01`) requires KVM or physical hardware, plus local A10 replay. |
| 4 | Map/unmap tests read back the real page tables; kernel write to an NX page is refused. | Enforced by `map text_rx`, `map rodata_r_nx`, `map data_rw_nx`, `map null_guard_absent`, `map image_alias_removed`, `map identity_removed`, `pf nx_fetch`, `pf write_read_only`, `mm translate_image`, `mm live_mapping`, `mm live_faults`, `mm kernel_stack`, `mm user_copy` (`smap=0` on `qemu64`, `smap=1` on `max`), `mm pool_dispatch`, `mm mutex_pool_rank`. Passed across 4 cells in CI; 8/8 MM + 2/2 HAL C8 mutations killed on CI. | Local A10 WSL2/hardware replay (incl. `W2-15`–`W2-18`, `RFC-0003`, PR #36). |
| 5 | 10 000 thread create/destroy cycles without leaks. | `lifecycle-10k.manifest`: `KTEST sched lifecycle_10k PASS cycles=10000 reaped=10000 leaked_frames=0 leaked_blocks=0` across all 4 cells in PR #41 (`52748629083`) and PR #48 (`52760289781`); `skip deferred stack reap` mutation killed in `52726436474`, `52749258329`, and `52760744766` (CI only). | Local A10 WSL2/hardware replay for `W2-19` / `lifecycle-10k`. |
| 6 | A closed or forged handle is rejected; objects are destroyed exactly once. | `test_ob` 7/7 (GCC & Clang ASan/UBSan); QEMU `ob handles`, `ob deferred_delete`, `ob access_dup`, `ob namespace` across 4 cells (`leaked_blocks=0`, `deleted=1`, `worker=1`, PR #41 `52748629083` & PR #48 `52760289781`); 5/5 OB C8 mutations killed (`52749258329`, `52760744766`). | Local A10 WSL2/hardware replay for `W3-A06`. Note Phase 5 limits (`ob.md`, `se.md` `Stubbed`). |
| 7 | A user program from the initrd starts, makes system calls and exits; a kernel pointer passed as an argument is rejected. | `test_ps` 8/8 (GCC & Clang ASan/UBSan); QEMU `ps abi`, `PS-RING3-OK`, `ps syscall_ok` (`syscalls=11 stack_sum=660`), `ps syscall_badptr` (`syscalls=4`), `ps sysret_canon` (`rejected=2 iret_forced=3`), `ps user_pf` (`exit=0xc0000005`), `ps lifecycle` (`exit_a=0x41 exit_b=0x42`) across 4 cells (PR #48 `52760289781`); 6/6 distinct PS mutants (`M1`–`M6`, 7 executions) killed + `check-ktest0: PASS` (`52760744766`). | Local A10 WSL2/hardware replay for `W3-A07`. Note Phase 6 limits (`ps.md`: ELF64, GPR-only, UP). |

## Preserved failed historical runs and explicit limits

### Preserved failed runs (never deleted or rewritten)

- **`W2-19` PR #21 — [`52700285508`](https://github.com/gerazayisti/kamos-nt/actions/runs/52700285508) (`f07e1b1`, 14/16 `success`, 2 debug `HAL scenarios` failed):** (1) `lock-rank-debug.manifest` expected `Held[last].Rank` instead of `self->Held[last].Rank`; (2) `KtScenarioMutexWrongOwner` called `KeCreateThread` while holding rank-30 `KMUTEX`, colliding with rank-30 `KernelSpace.Lock` spinlock. Fixed in `ccbfd4a` ([`evidence.md`](../testing/evidence.md#wave-2-w2-19-ci-runs-2026-12-30)).
- **`RFC-0003` PR #31 — [`52723574753`](https://github.com/gerazayisti/kamos-nt/actions/runs/52723574753) (`42b46ed`, 8/16 `success`, 8/16 `failure`):** All 4 `Build and boot` and all 4 `HAL scenarios` jobs hit `KAMOS STOP 0x00000001 ASSERTION_FAILED P1=0x1e` inside `mm user_copy` when mapping a user-half VA in `KernelSpace` (`Kernel=false` took rank `0x1e` / 30 instead of 40). Fixed in `15fb229` ([`evidence.md`](../testing/evidence.md#wave-2-rfc-0003-ci-runs-2026-12-30)).
- **`Mutation checks` `release`/`max` — [`52762269953`](https://github.com/gerazayisti/kamos-nt/actions/runs/52762269953) (`5f55fbf`, 6/6 jobs reported `success`, raw logs: 25/26 `KILLED`, 1/26 `SURVIVED`):** In `KE W2-19 C7 mutation checks (max, release)` (job `163305766136`), `remove DPC drain cap`, `skip deferred stack reap`, and `disable wrong-owner mutex stop` were `KILLED`, while `global shared Held[]/Depth` (debug-only `#if KAMOS_DEBUG` tracking, absent under `KAMOS_DEBUG=0`) printed `SURVIVED  global shared Held[]/Depth (scenario 'all' still passed)` and `mutation-check (release, max): SURVIVORS DETECTED`. The job still exited green because GitHub Actions ran `shell: /usr/bin/bash -e {0}` without `pipefail` while piping through `| tee`. Separate A10 PR fixes `set -o pipefail` in `.github/workflows/mutation-checks.yml` and records `52762269953` in `docs/testing/evidence.md`.
- Earlier Wave 2 diagnostic/infrastructure failures remain preserved in [`evidence.md`](../testing/evidence.md) (apt-timeout cancellations `52351523182`, `52365631838`, `52380198581`, and diagnostic `release/qemu64` `timer end` failure at `b17a949`). Superseded/cancelled `main` push runs remain logged (`52724922786`, `52725021190`, `52726094691`, `52726434649`, `52726668822`, `52750440097`, `52754248822`, `52755498275`).

### Explicit subsystem and verification limits

- **Objects ([`docs/status/ob.md`](../status/ob.md)):** ASCII-only namespace case folding (`'A'..'Z'` → `'a'..'z'`, case-preserving UTF-16 storage; no Latin-1 or full Unicode collation); no symbolic links (`\??\`) or directory enumeration; fixed capacity of **255 usable handle slots** (slot 0 reserved out of 256); `Descriptor != NULL` returns `STATUS_NOT_IMPLEMENTED`.
- **Security ([`docs/status/se.md`](../status/se.md)):** `SeGetCurrentToken` and `SeAccessCheck` are **`Stubbed`** until Phase 7 (zero security enforcement claim; `SeAccessCheck` ignores `Descriptor`, maps generic rights, and grants every valid request unconditionally).
- **Processes / syscalls ([`docs/status/ps.md`](../status/ps.md)):** static ELF64 `PT_LOAD`-only (strict W^X) packed in read-only POSIX.1-2017 `ustar` initrd (**no** PE32+, **no** `ntdll.dll`, **no** TEB/PEB/TLS); **GPR-only** context switch (`CR0.EM=1`, `CR0.MP=0`, `CR4.OSFXSR=0`; **no** `fxsave`/`fxrstor` or FPU/SIMD context switch); **single processor only** (**no** SMP or TLB shootdown).
- **Mutation caveats preserved:** KE C7 `global shared Held[]/Depth` mutates `#if KAMOS_DEBUG` tracking (debug-only — empirically **`SURVIVED`** under `release`/`max` in `52762269953`); `disable wrong-owner mutex stop` left `KiCheckLockRelease` active in debug; HAL C8 `omit HalpSetVgaBase` kept `qemu exit code: 37` and was killed by PR #34's forbidden-line check; PS C9 `M6` requires SMAP (`cpu=max`).
- **Verification label:** `W2-14`–`W2-19`, `RFC-0003`, `W2-18`, `W3-A06`, and `W3-A07` remain **CI only (Linux), awaits A10 replay** — **not** `Tested (QEMU)`.

## Still open before signing `G-W2` or `G-W3`

1. **Independent local A10 replay (WSL2 or hardware)** covering `W2-14`–`W2-19`, `RFC-0003` (incl. PR #36), `W2-18`, `W3-A06`, and `W3-A07` (use the single-pass checklist below; prior founder paste at `0e25df1` predates `W2-14` and reused existing ISOs).
2. **`mutation-checks.yml` `pipefail` fix & `52762269953` evidence sync:** merge the separate A10 PR adding `set -o pipefail` to `.github/workflows/mutation-checks.yml` (so `| tee` cannot mask `SURVIVED` exits) and recording [`52762269953`](https://github.com/gerazayisti/kamos-nt/actions/runs/52762269953) (`25/26 KILLED`, `1/26 SURVIVED`) in [`docs/testing/evidence.md`](../testing/evidence.md). `release`/`qemu64` mutations have not been dispatched on CI.
3. **1 % timer band (`M-HW`):** requires KVM or physical hardware; QEMU TCG stays on `0.98..1.02` (`RFC-0002` addendum 3, `D21`).
4. **`D08` legal review:** Windows VM licence terms and SDK header redistribution (founder / lawyer).
5. **Dependabot PRs #4–#7:** major GitHub Actions bumps await a founder decision.
6. **Historical stacked docs PRs #11, #13, #14:** leave untouched or decide archival with founder.
7. **Reproducibility & clean-checkout `W2-O10` local replay:** confirm fresh clean builds (no reused ISOs) and raw `serial.log` excerpts are archived in [`docs/testing/evidence.md`](../testing/evidence.md).

## Single copy-pasteable WSL2 replay checklist (`DESKTOP-G31R15N`, Ubuntu 24.04)

Run **only** inside WSL2 Ubuntu 24.04 on Linux storage (`~/src/kamos-nt`). **Do NOT run in Windows or under `/mnt/c`.**

This single block creates a **fresh clean detached worktree** from `~/src/kamos-nt` at `5f55fbf86b3e7d15dd38b187d9b9f9d9f2ca418d` (override with `REPLAY_REF=origin/main` after reviewing newer commits), saves every line to a timestamped log directory, covers `W2-14`–`W2-19`, `RFC-0003`, `W2-18`, `W3-A06`, and `W3-A07`, extracts raw serial highlights for `docs/testing/evidence.md`, and gates the optional full mutation suite behind `RUN_MUTATIONS=1` (off by default so the core replay finishes first).

```bash
(
  set -euo pipefail

  REPO="${REPO:-$HOME/src/kamos-nt}"
  REPLAY_REF="${REPLAY_REF:-5f55fbf86b3e7d15dd38b187d9b9f9d9f2ca418d}"
  WT="${WT:-$HOME/src/kamos-nt-replay-$(date -u +%Y%m%dT%H%M%SZ)}"
  LOG_DIR="${LOG_DIR:-$HOME/src/kamos-nt-replay-logs-$(date -u +%Y%m%dT%H%M%SZ)}"
  RUN_REPRO="${RUN_REPRO:-1}"
  RUN_MUTATIONS="${RUN_MUTATIONS:-0}"

  case "$REPO:$WT:$LOG_DIR" in
    */mnt/*) echo "ABORT: do NOT run under /mnt/c (use Linux storage under \$HOME)." >&2; exit 2 ;;
  esac
  [ -e "$REPO/.git" ] || { echo "ABORT: repo not found at $REPO" >&2; exit 2; }

  mkdir -p "$LOG_DIR"
  exec > >(tee "$LOG_DIR/replay.log") 2>&1

  echo "=== [1/8] Clean detached checkout ($REPLAY_REF) ==="
  if [ "$REPLAY_REF" = "origin/main" ] || ! git -C "$REPO" cat-file -e "${REPLAY_REF}^{commit}" 2>/dev/null; then
    git -C "$REPO" fetch origin
  fi
  git -C "$REPO" worktree add --detach "$WT" "$REPLAY_REF"
  cd "$WT"
  export PATH="$HOME/opt/cross/bin:$PATH"
  export CROSS="${CROSS:-$HOME/opt/cross/bin/x86_64-elf-}"

  echo "=== [2/8] Identity and tool versions ==="
  git rev-parse HEAD
  git status -sb
  uname -a
  grep -E '^PRETTY_NAME=' /etc/os-release || true
  make toolchain-check
  for tool in "${CROSS}gcc" "${CROSS}ld" nasm grub-mkrescue xorriso qemu-system-x86_64 gcc clang cppcheck clang-format python3; do
    if command -v "$tool" >/dev/null 2>&1; then
      printf '%-28s %s\n' "$tool:" "$("$tool" --version 2>&1 | sed -n '1p')"
    else
      printf '%-28s MISSING\n' "$tool:"
    fi
  done

  echo "=== [3/8] Repo policy, static analysis, and host tests ==="
  tools/ci/spdx-check.sh
  tools/ci/check-pins.sh
  tools/ci/static-analysis.sh
  make test-framework-selftest
  make test-host

  echo "=== [4/8] Fresh clean debug, release, and W2-O10 / KAMOS_KTEST=0 builds ==="
  tools/ci/check-w2-o10.sh --selftest
  make KAMOS_DEBUG=1 all iso
  make KAMOS_DEBUG=0 all iso
  tools/ci/check-w2-o10.sh
  tests/ps/mutation-check.sh --check-ktest0
  sha256sum build/debug/kernel.elf build/debug/kamos.iso build/release/kernel.elf build/release/kamos.iso

  echo "=== [5/8] Roadmap v0.1 #1: make test (4 cells) ==="
  for prof_dbg in 1 0; do
    for cpu in qemu64 max; do
      echo "--- make KAMOS_DEBUG=$prof_dbg QEMU_CPU=$cpu test ---"
      make KAMOS_DEBUG="$prof_dbg" QEMU_CPU="$cpu" test
    done
  done

  echo "=== [6/8] Full scenario manifests (16 unique scenarios x 4 cells = 64 boots) ==="
  # Covers W2-14..W2-19, RFC-0003 (incl. mm mutex_pool_rank), W2-18 (idmap-removed), W3-A06 (ob *), W3-A07 (ps *).
  for profile in debug release; do
    for cpu in qemu64 max; do
      echo "--- tests/hal/run-scenarios.sh $profile $cpu ---"
      tests/hal/run-scenarios.sh "$profile" "$cpu"
    done
  done

  echo "=== [7/8] Reproducible build checks (RUN_REPRO=$RUN_REPRO) ==="
  if [ "$RUN_REPRO" = "1" ]; then
    tools/ci/reproducible.sh debug
    tools/ci/reproducible.sh release
  else
    echo "SKIPPED (set RUN_REPRO=1 to enable)"
  fi

  echo "=== [8/8] Extract raw serial highlights for docs/testing/evidence.md ==="
  {
    echo "# Replay HEAD: $(git rev-parse HEAD)"
    echo "# Host: $(uname -a)"
    for profile in debug release; do
      for cpu in qemu64 max; do
        echo ""
        echo "=== $profile / $cpu (scenario-all) ==="
        grep -E '^(Kamos-NT kernel|TSC |MM ready|KTEST map identity_removed|KTEST mm |KTEST dpc |KTEST ke |KTEST ob |KTEST ps |PS-RING3-OK|SYSRET reject|EXC v=14 .* action=terminate_process|KTEST-END)' \
          "build/$profile/scenario-all-$cpu.log" || true
        grep -E '^(ratio timer|VERDICT )' \
          "build/$profile/scenario-all-$cpu.log.out" || true
        echo "--- $profile / $cpu (lifecycle-10k) ---"
        grep -E '^(KTEST sched lifecycle_10k|KTEST-END)' \
          "build/$profile/scenario-lifecycle-10k-$cpu.log" || true
        echo "--- $profile / $cpu (idmap-removed) ---"
        grep -E '^(EXC-PF cr2=0x00000000000b8000|KAMOS STOP)' \
          "build/$profile/scenario-idmap-removed-$cpu.log" || true
      done
    done
  } | tee "$LOG_DIR/serial-highlights.txt"

  echo "=== Optional mutation checks (RUN_MUTATIONS=$RUN_MUTATIONS) ==="
  if [ "$RUN_MUTATIONS" = "1" ]; then
    tests/mm/mutation-check.sh
    tests/ob/mutation-check.sh
    tests/ps/mutation-check.sh host
    tests/ke/mutation-check.sh debug qemu64
    # global shared Held[]/Depth is debug-only (#if KAMOS_DEBUG) and intentionally survives on release:
    tests/ke/mutation-check.sh debug max
    tests/hal/mutation-check-w2-18.sh debug qemu64
    tests/hal/mutation-check-w2-18.sh release max
    tests/ps/mutation-check.sh debug max
    tests/ps/mutation-check.sh release max
  else
    echo "SKIPPED (re-run with RUN_MUTATIONS=1 to execute MM, OB, KE, HAL, and PS mutation checks)"
  fi

  echo ""
  echo "REPLAY COMPLETE"
  echo "  Worktree:   $WT"
  echo "  Full log:   $LOG_DIR/replay.log"
  echo "  Highlights: $LOG_DIR/serial-highlights.txt"
  echo "  Cleanup after review: git -C \"$REPO\" worktree remove \"$WT\""
)
```

Note on optional mutations: for HAL W2-18 (`debug max`, `release qemu64`), you can also run `tests/hal/mutation-check-w2-18.sh debug max` and `tests/hal/mutation-check-w2-18.sh release qemu64`. For KE W2-19, `tests/ke/mutation-check.sh` expects `debug` because `global shared Held[]/Depth` is `#if KAMOS_DEBUG`-only (on `release`, the other 3 KE mutants are killed while `global shared Held[]/Depth` intentionally prints `SURVIVED` and exits `1`, as observed in run `52762269953`). `tests/ps/mutation-check.sh` automatically forces `M6` to `cpu=max` because `qemu64` lacks SMAP.

## Signatures (UNSIGNED)

> **Do not treat this file as signed until both blocks below are explicitly completed and committed by the respective reviewers.**

| Role | Decision | Date | Scope / reservations | Signature |
|---|---|---|---|---|
| A01 Lead Architect / Founder | *(pending)* | *(unsigned)* | *(none recorded)* | *(unsigned)* |
| A10 Quality & Security (independent replay) | *(pending)* | *(unsigned)* | *(none recorded)* | *(unsigned)* |

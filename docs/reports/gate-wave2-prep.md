<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Wave 2 gate preparation (unsigned draft — NOT a signed gate)

- Date: 2026-12-30
- Base snapshot: `main` at `1bb4d5180ae2a2e7e5aac431a012ddc6783e50e9` (includes PR #33 `2d3386a`, PR #34 `658b1ca`, PR #36 `6632578`, and PR #35 `1bb4d51`; latest completed `main` CI run: [`52725320677`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725320677) at `884a302`, 16/16 `success`; `52726668822` at `6632578` `cancelled`, superseded by `1bb4d51`; `52727443127` at `1bb4d51` `in_progress` when drafted)
- Status: **UNSIGNED DRAFT — NOT A GATE CLOSURE.** Prepared for founder and A10 review only. Do **not** treat this document as a closed `G-W2` gate or as authorization to start gated Wave 3 implementation code.

## Wave 2 inventory (W2-09 through W2-19 and RFC-0003)

All GitHub Actions runs listed below are **CI only (Linux GitHub runners, TCG)** — not WSL2, not KVM, and not physical hardware.

| ID | Scope | PR / Merge SHA | CI run(s) | Preserved failures / caveats |
|---|---|---|---|---|
| `W2-09` | Founder WSL2 checks (`make test-host`, full manifests, `W2-O10`) | Closed by founder decision 2026-12-30 (no code PR) | WSL2 paste at `0e25df1` (GCC 16.2.0, ld 2.47, QEMU 8.2.2): 44/44 scenarios PASS (`0.996992`–`1.001457`) | Existing ISOs reused (`Nothing to be done for 'iso'`); raw `all` serial logs not pasted. See [`evidence.md`](../testing/evidence.md#wave-2-founder-wsl2-full-w2-09-and-w2-o10-paste-2026-12-29) |
| `W2-10` | Independent A10 replay of initial Wave 2 slice | Closed by founder decision 2026-12-30 | Combined `main` CI [`52601915408`](https://github.com/gerazayisti/kamos-nt/actions/runs/52601915408) (`536a386`, 16/16 `success`, `W2-O10` 1/1/0) + founder WSL2 paste `0e25df1` | Independent local A10 pinned-compiler replay waived for that slice only; Linux `CROSS=` diagnostic replay at `5a6a08e` stays recorded |
| `W2-11` | Sequencing decision on `W2-01` (`334b1f4`) | Closed by founder sequencing waiver 2026-12-29 (authorized PR #9 merge `536a386`) | PR #15 CI [`52598141163`](https://github.com/gerazayisti/kamos-nt/actions/runs/52598141163) (16/16 `success`) | Original A01 hold preserved; no history rewrite, no backdated acceptance ([`W2-11-decision.md`](../coordination/tasks/W2-11-decision.md)) |
| `W2-12` | Keep CI green; verify `W2-O10` on pinned compiler | PR #15 (`2d5ec30` into PR #9 -> `536a386` on `main`) | [`52598141163`](https://github.com/gerazayisti/kamos-nt/actions/runs/52598141163) (`8a5a0c7`, 16/16 `success`, `check-w2-o10: PASS`) | CI only (Linux) |
| `W2-13` | Sync `hal.md`, `mm.md`, `ke.md` status | PR #16 (`b36f247`) | Synced against `5a6a08e`, `52601915408`, `0e25df1` | Docs sync for initial slice only |
| `W2-14` | IRQL handover (`ke_irql.c`, `hal/irql.c`) | PR #17 (`da0c0aa`) | [`52695554727`](https://github.com/gerazayisti/kamos-nt/actions/runs/52695554727) (16/16 `success`) | CI only (Linux); awaits local A10 replay |
| `W2-15` | Kernel stacks with guard pages (`mm_stack.c`) | PR #18 (`b4d2935`) | [`52697491515`](https://github.com/gerazayisti/kamos-nt/actions/runs/52697491515) (16/16 `success`) | CI only (Linux); awaits local A10 replay |
| `W2-16` | User copy and `.kfixup` (`usercopy.asm`, `mm_usercopy.c`, SMAP) | PR #19 (`25682b2`) | [`52697035396`](https://github.com/gerazayisti/kamos-nt/actions/runs/52697035396) (16/16 `success`) | CI only (Linux); awaits local A10 replay |
| `W2-17` | Pool growth/release at `DISPATCH_LEVEL` | PR #20 (`a77f884`) | [`52699092273`](https://github.com/gerazayisti/kamos-nt/actions/runs/52699092273) (16/16 `success`); post-merge `main` [`52699488944`](https://github.com/gerazayisti/kamos-nt/actions/runs/52699488944) (`success`) | CI only (Linux); awaits local A10 replay |
| `W2-18` | Retire low identity map; VGA at `MI_DEVICE_BASE` | Methodology PR #23 (`c534812`), accepted C1–C8 PR #27 (`c4a6fc0`); code PR #29 (`884a302`, head `42bcee9`); C8 harness PR #33 (`2d3386a`, head `2edd693`); oracle PR #34 (`658b1ca`, head `e6f7a7d`) | PR CI [`52723086443`](https://github.com/gerazayisti/kamos-nt/actions/runs/52723086443), [`52725734508`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725734508), [`52725948934`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725948934) (all 16/16 `success`); `main` CI [`52725320677`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725320677) (16/16 `success`); `Mutation checks` [`52726436474`](https://github.com/gerazayisti/kamos-nt/actions/runs/52726436474) (`658b1ca`, **2/2 HAL C8 KILLED**, `debug`/`qemu64`) | `main` runs `52726094691` (`2d3386a`) and `52726434649` (`658b1ca`) `cancelled`. `release`/`max` not dispatched in `52726436474`. CI only (Linux); awaits local A10 replay |
| `W2-19` | UP threads, scheduler, waits, bounded DPCs | PR #21 (`336395f`, head `ccbfd4a`); evidence PR #22 (`2c440f7`); mutation script PR #24 (`febe50a`); workflow PR #28 (`4cc80ca`) | PR CI [`52700863809`](https://github.com/gerazayisti/kamos-nt/actions/runs/52700863809) (16/16 `success`); `Mutation checks` [`52721717522`](https://github.com/gerazayisti/kamos-nt/actions/runs/52721717522) and [`52726436474`](https://github.com/gerazayisti/kamos-nt/actions/runs/52726436474) (both **4/4 KE C7 KILLED**, `debug`/`qemu64`) | **Failed run [`52700285508`](https://github.com/gerazayisti/kamos-nt/actions/runs/52700285508) (`f07e1b1`, 14/16) preserved** (`lock-rank-debug.manifest` + rank-30 `KMUTEX` vs spinlock). KE C7 `global shared Held[]/Depth` debug-only; `KiCheckLockRelease` stayed active on wrong-owner stop. CI only (Linux); awaits local A10 replay |
| `RFC-0003` | Promote `KernelSpace.Lock` to rank 40; replace `LockSlots[]` | RFC accepted PR #27 (`c4a6fc0`); code PR #31 (`f0f8ec2`, head `15fb229`); cleanup PR #36 (`6632578`, head `ebfcf38`) | PR CI [`52724532102`](https://github.com/gerazayisti/kamos-nt/actions/runs/52724532102) (16/16 `success`, 59/59); PR #36 CI [`52726107305`](https://github.com/gerazayisti/kamos-nt/actions/runs/52726107305) (16/16 `success`, `mm mutex_pool_rank` PASS, **60/60**); `main` CI [`52724922786`](https://github.com/gerazayisti/kamos-nt/actions/runs/52724922786) (`cancelled`), [`52726668822`](https://github.com/gerazayisti/kamos-nt/actions/runs/52726668822) (`cancelled`, superseded by `1bb4d51`) | **Failed run [`52723574753`](https://github.com/gerazayisti/kamos-nt/actions/runs/52723574753) (`42b46ed`, 8/16 failed) preserved** (`ASSERTION_FAILED P1=0x1e` inside `mm user_copy` when mapping user-half VA in `KernelSpace`). CI only (Linux); awaits local A10 replay |

Related Wave 3 methodology and ADR prep PRs already merged (docs only — **no** Wave 3 code started):
- PR #25 (`db446d2`): `W3-A06` methodology draft; accepted C1–C8 in PR #27 (`c4a6fc0`).
- PR #26 (`5793692`): `W3-A07` methodology draft; accepted in PR #30 (`4d3b5d3`, along with C7 mutation evidence).
- PR #32 (`a1c2e88`, head `bd58681`): `W3-A07` C2 ADR-0006, ADR-0013, and threat-model B2 amendments; PR CI [`52724615290`](https://github.com/gerazayisti/kamos-nt/actions/runs/52724615290) (16/16 `success`); post-merge `main` [`52725021190`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725021190) (`cancelled`, superseded by `884a302` / `52725320677`).

Earlier preserved Wave 2 diagnostic/infrastructure failures remain in [`docs/testing/evidence.md`](../testing/evidence.md) (apt-timeout cancellations `52351523182`, `52365631838`, `52380198581`, and diagnostic `release/qemu64` `timer end` failure at `b17a949`). Earlier Wave 2 fault/lock test PR #10 merged at `4ba637f`.

## What IS verified

- **Pinned-compiler Linux CI (16/16 across cells):** Every merged PR listed above passed all 16 CI jobs (`Cross toolchain`, `Host unit tests`, `Licence headers`, `Static analysis and format`, `Reproducible build` debug/release, `Build and boot` 4 cells, `HAL scenarios` 4 cells, `Kernel build rules` with `W2-O10` `1/1/0`, and `negative-selftest`). Latest completed `main` CI run: [`52725320677`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725320677) at `884a302` (16/16 `success`); `52726668822` (`6632578`) `cancelled` and `52727443127` (`1bb4d51`) `in_progress` when drafted. PR #36 CI [`52726107305`](https://github.com/gerazayisti/kamos-nt/actions/runs/52726107305) (`ebfcf38`) passed `all` **60/60** (`mm mutex_pool_rank PASS`) across all 4 cells, TCG ratios `0.999946`–`0.999973` (band `0.98..1.02` unchanged).
- **14/14 mutation checks (CI only, Linux):** Workflow run [`52726436474`](https://github.com/gerazayisti/kamos-nt/actions/runs/52726436474) (`658b1ca`, `debug`, `qemu64` for KE/HAL) reported **8/8 MM mutations KILLED** (host GCC ASan/UBSan), **4/4 KE W2-19 C7 mutations KILLED** (pinned cross compiler + QEMU TCG), and **2/2 HAL W2-18 C8 mutations KILLED** (including `omit HalpSetVgaBase`, caught by PR #34's forbidden-line check `/^EXC-PF cr2=0x00000000000b8000 present=0 write=1/`). Earlier run [`52721717522`](https://github.com/gerazayisti/kamos-nt/actions/runs/52721717522) (`4cc80ca`) also killed 8/8 MM + 4/4 KE C7. `release` and `max` were not dispatched; KE C7 scope caveats above remain preserved.
- **RFC-0003 cleanup and rank-30/40 in-kernel test (CI only, Linux):** PR #36 (`6632578`, CI [`52726107305`](https://github.com/gerazayisti/kamos-nt/actions/runs/52726107305) 16/16 `success`) removed the no-op `MmKernelSetSpaceLock` stub, synced `docs/architecture/memory.md`, and added `KTEST mm mutex_pool_rank PASS` across all 4 cells.
- **Founder WSL2 paste at `0e25df1` (`W2-09`/`W2-10` slice only):** Pinned GCC 16.2.0 / ld 2.47 / QEMU 8.2.2, `toolchain-check: OK`, `test-host: PASS`, `W2-O10` `1/1/0`, 44/44 scenarios PASS (`0.996992`–`1.001457`). Does **not** cover `W2-14`–`W2-19`, `RFC-0003`, or `W2-18`.
- **A10 Linux `CROSS=` diagnostic replay at `5a6a08e` (`W2-02`–`W2-08` slice only):** Host GCC 13.3.0 (not pinned cross compiler), four cells PASS, `W2-O10` `1/1/0`. Does **not** cover `W2-14`–`W2-19`, `RFC-0003`, or `W2-18`.

## Still open before signing G-W2 / entering Wave 3

1. **Independent local A10 replay (WSL2 or hardware)** for `W2-14`–`W2-19`, `RFC-0003` (incl. PR #36), and `W2-18` (all currently **CI only (Linux)**).
2. **Optional `release` / `max` mutation runs** if desired (`52726436474` ran `debug` / `qemu64` only for KE C7 and HAL C8).
3. **1 % timer band (`M-HW`):** requires KVM or physical hardware; QEMU TCG remains on the `0.98..1.02` band (RFC-0002 addendum 3, `D21`).
4. **`D08` legal review:** Windows VM licence terms and SDK header redistribution (founder / lawyer).
5. **Dependabot PRs #4–#7:** major GitHub Actions bumps (`actions/cache/restore`, `actions/cache`, `actions/checkout`, `actions/upload-artifact`) await a founder decision.
6. **Historical stacked docs PRs #11, #13, #14:** leave untouched or decide archival with founder.
7. **Wave 3 sequencing decision:** `W3-A06` (`ntoskrnl/ob/`, `ntoskrnl/se/`) C1 and `W3-A07` (`ntoskrnl/ps/`, `arch/x86_64/syscall/`) C1 require either a **closed `G-W2`** or an **explicit dated founder sequencing waiver** (and `W3-A07` C1 additionally sequences after `W3-A06` unless waived).

## Signatures (UNSIGNED)

> **Do not treat this file as signed until both blocks below are explicitly completed and committed by the respective reviewers.**

| Role | Decision | Date | Scope / reservations | Signature |
|---|---|---|---|---|
| A01 Lead Architect / Founder | *(pending)* | *(unsigned)* | *(none recorded)* | *(unsigned)* |
| A10 Quality & Security (independent replay) | *(pending)* | *(unsigned)* | *(none recorded)* | *(unsigned)* |

<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Wave 2 gate preparation (unsigned draft — NOT a signed gate)

- Date: 2026-12-30
- Base snapshot: `main` at `884a302eee98fc2e142912305519731775471486` (post-merge `main` CI run [`52725320677`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725320677): 16/16 `success`)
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
| `W2-18` | Retire low identity map; VGA at `MI_DEVICE_BASE` | Methodology PR #23 (`c534812`), accepted C1–C8 PR #27 (`c4a6fc0`); code PR #29 (`884a302`, head `42bcee9`) | PR CI [`52723086443`](https://github.com/gerazayisti/kamos-nt/actions/runs/52723086443) (16/16 `success`); post-merge `main` [`52725320677`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725320677) (16/16 `success`) | CI only (Linux); awaits local A10 replay and C8 mutations (skip `pml4[0] = 0`; omit `HalpSetVgaBase`) |
| `W2-19` | UP threads, scheduler, waits, bounded DPCs | PR #21 (`336395f`, head `ccbfd4a`); evidence PR #22 (`2c440f7`); mutation script PR #24 (`febe50a`); workflow PR #28 (`4cc80ca`) | PR CI [`52700863809`](https://github.com/gerazayisti/kamos-nt/actions/runs/52700863809) (16/16 `success`); `Mutation checks` [`52721717522`](https://github.com/gerazayisti/kamos-nt/actions/runs/52721717522) (8/8 MM + 4/4 KE C7 KILLED, `debug`/`qemu64`) | **Failed run [`52700285508`](https://github.com/gerazayisti/kamos-nt/actions/runs/52700285508) (`f07e1b1`, 14/16) preserved** (`lock-rank-debug.manifest` + rank-30 `KMUTEX` vs spinlock). KE C7 `global shared Held[]/Depth` debug-only; `KiCheckLockRelease` stayed active on wrong-owner stop. CI only (Linux); awaits local A10 replay |
| `RFC-0003` | Promote `KernelSpace.Lock` to rank 40; replace `LockSlots[]` | RFC accepted PR #27 (`c4a6fc0`); code PR #31 (`f0f8ec2`, head `15fb229`) | PR CI [`52724532102`](https://github.com/gerazayisti/kamos-nt/actions/runs/52724532102) (16/16 `success`); post-merge `main` [`52724922786`](https://github.com/gerazayisti/kamos-nt/actions/runs/52724922786) (`cancelled`, superseded by `884a302` / `52725320677`) | **Failed run [`52723574753`](https://github.com/gerazayisti/kamos-nt/actions/runs/52723574753) (`42b46ed`, 8/16 failed) preserved** (`ASSERTION_FAILED P1=0x1e` inside `mm user_copy` when mapping user-half VA in `KernelSpace`). CI only (Linux); awaits local A10 replay |

Related Wave 3 methodology and ADR prep PRs already merged (docs only — **no** Wave 3 code started):
- PR #25 (`db446d2`): `W3-A06` methodology draft; accepted C1–C8 in PR #27 (`c4a6fc0`).
- PR #26 (`5793692`): `W3-A07` methodology draft; accepted in PR #30 (`4d3b5d3`, along with C7 mutation evidence).
- PR #32 (`a1c2e88`, head `bd58681`): `W3-A07` C2 ADR-0006, ADR-0013, and threat-model B2 amendments; PR CI [`52724615290`](https://github.com/gerazayisti/kamos-nt/actions/runs/52724615290) (16/16 `success`); post-merge `main` [`52725021190`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725021190) (`cancelled`, superseded by `884a302` / `52725320677`).

Earlier preserved Wave 2 diagnostic/infrastructure failures remain in [`docs/testing/evidence.md`](../testing/evidence.md) (apt-timeout cancellations `52351523182`, `52365631838`, `52380198581`, and diagnostic `release/qemu64` `timer end` failure at `b17a949`). Earlier Wave 2 fault/lock test PR #10 merged at `4ba637f`.

## What IS verified

- **Pinned-compiler Linux CI (16/16 across cells):** Every merged PR listed above passed all 16 CI jobs (`Cross toolchain`, `Host unit tests`, `Licence headers`, `Static analysis and format`, `Reproducible build` debug/release, `Build and boot` 4 cells, `HAL scenarios` 4 cells, `Kernel build rules` with `W2-O10` `1/1/0`, and `negative-selftest`), plus post-merge `main` CI [`52725320677`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725320677) at `884a302` (16/16 `success`). TCG timer ratios in `W2-18` (`52723086443`) were `0.999951`–`0.999996` (band `0.98..1.02` unchanged).
- **W2-19 C7 mutation checks (CI only, Linux):** Workflow run [`52721717522`](https://github.com/gerazayisti/kamos-nt/actions/runs/52721717522) (`4cc80ca`, `debug`, `qemu64`) reported **8/8 MM mutations KILLED** (host GCC ASan/UBSan) and **4/4 KE C7 mutations KILLED** (pinned cross compiler + QEMU TCG). `release` and `max` were not dispatched in that run; scope limits above remain preserved.
- **Founder WSL2 paste at `0e25df1` (`W2-09`/`W2-10` slice only):** Pinned GCC 16.2.0 / ld 2.47 / QEMU 8.2.2, `toolchain-check: OK`, `test-host: PASS`, `W2-O10` `1/1/0`, 44/44 scenarios PASS (`0.996992`–`1.001457`). Does **not** cover `W2-14`–`W2-19`, `RFC-0003`, or `W2-18`.
- **A10 Linux `CROSS=` diagnostic replay at `5a6a08e` (`W2-02`–`W2-08` slice only):** Host GCC 13.3.0 (not pinned cross compiler), four cells PASS, `W2-O10` `1/1/0`. Does **not** cover `W2-14`–`W2-19`, `RFC-0003`, or `W2-18`.

## Still open before signing G-W2 / entering Wave 3

1. **Independent local A10 replay (WSL2 or hardware)** for `W2-14`–`W2-19`, `RFC-0003`, and `W2-18` (all currently **CI only (Linux)**).
2. **`W2-18` C8 mutation execution:** verify both required mutations fail — (a) skip `pml4[0] = 0` (`map identity_removed` and `idmap-removed` fail); (b) omit `HalpSetVgaBase` (exit-37 scenarios fault recursively inside `HalpVgaBugCheckScreen`). *(Not yet recorded here.)*
3. **Optional cleanup PR (in progress separately):** remove the no-op `MmKernelSetSpaceLock` compatibility stub in `arch/x86_64/mm/mm_hw_kernel.c` / `ntoskrnl/mm/mm_init.c` and add an RFC-0003 rank-30/40 in-kernel test.
4. **1 % timer band (`M-HW`):** requires KVM or physical hardware; QEMU TCG remains on the `0.98..1.02` band (RFC-0002 addendum 3, `D21`).
5. **`D08` legal review:** Windows VM licence terms and SDK header redistribution (founder / lawyer).
6. **Dependabot PRs #4–#7:** major GitHub Actions bumps (`actions/cache/restore`, `actions/cache`, `actions/checkout`, `actions/upload-artifact`) await a founder decision.
7. **Historical stacked docs PRs #11, #13, #14:** leave untouched or decide archival with founder.
8. **Wave 3 sequencing decision:** `W3-A06` (`ntoskrnl/ob/`, `ntoskrnl/se/`) C1 and `W3-A07` (`ntoskrnl/ps/`, `arch/x86_64/syscall/`) C1 require either a **closed `G-W2`** or an **explicit dated founder sequencing waiver** (and `W3-A07` C1 additionally sequences after `W3-A06` unless waived).

## Signatures (UNSIGNED)

> **Do not treat this file as signed until both blocks below are explicitly completed and committed by the respective reviewers.**

| Role | Decision | Date | Scope / reservations | Signature |
|---|---|---|---|---|
| A01 Lead Architect / Founder | *(pending)* | *(unsigned)* | *(none recorded)* | *(unsigned)* |
| A10 Quality & Security (independent replay) | *(pending)* | *(unsigned)* | *(none recorded)* | *(unsigned)* |

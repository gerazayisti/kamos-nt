# Coordination board

Each agent updates only its own rows. Blocked work stays blocked here; nobody works around it.

| ID | Task | Owner | Status | Blocker | Evidence |
|---|---|---|---|---|---|
| P0-01 | ADR-0001 to ADR-0012 drafted | A01 | Done (draft), awaiting A10 review | | `docs/adr/` |
| P0-02 | Interface headers in `sdk/include/kamos/` | A01 | Done (provisional) | | `make headers-check` |
| P0-03 | Host packages installed (Annex A.1) | A02 | Done | | `tools/check-toolchain.sh`: all host tools OK |
| P0-04 | x86_64-elf cross toolchain built and pinned | A02 | Done (GCC 16.2.0, binutils 2.47, multilib no-red-zone), awaiting A10 replay | | `toolchain/versions.txt`, evidence 2026-10-31 |
| P0-05 | `make toolchain-check` passes | A02 | Done, awaiting A10 replay | | evidence 2026-10-31 |
| P0-06 | `make iso` builds the placeholder ISO | A02 | Done with the cross toolchain, awaiting A10 replay | | evidence 2026-10-31 |
| P0-07 | `make test` passes (QEMU exit 33) | A02, A10 | Done with the cross toolchain, awaiting A10 replay | | evidence 2026-10-31 |
| P0-08 | Two builds give identical `kernel.elf` and ISO | A02 | Done (ISO dates pinned to SOURCE_DATE_EPOCH), awaiting A10 replay from a clean checkout | | evidence 2026-10-31 |
| P0-09 | CI workflow | A02 | Done. Remote run 41208173101 (main 4a5f486): 12 of 12 jobs green, incl. reproducible debug/release and host tests; red proof done (run 41197225495) | | evidence 2026-10-31 |
| P0-09b | Pin the actions to full commit SHAs | A02 | Done and green on GitHub (run 41208173101); `tools/ci/check-pins.sh` enforces it. The 3 Dependabot PRs (majors) stay open for a founder/A01 decision | | `.github/workflows/ci.yml` |
| P0-10 | ADR consistency review | A10 | Reviewed 2026-10-31, **not signed**: contradictions found (D01 to D05), all five now decided by A01 in RFC-0001 | A10 re-review of RFC-0001 by an independent session | `docs/reports/p0-A10.md` |
| P0-11 | Threat model skeleton, provenance audit | A10 | Done (skeleton and SPDX audit); open items D07, D08 | | `docs/security/threat-model.md`, `docs/compatibility/provenance.md` |
| D01 | IRQL in CR8 does nothing under the PIC (ADR-0009 vs ADR-0001). Blocks Wave 1 gate | A01, A03, A05 | Resolved by A01 (RFC-0001, ADR-0009), awaiting A10 re-review | | `docs/rfc/RFC-0001-phase0-contract-gaps.md` |
| D02 | `SeAccessCheck` unreachable from the Ob open path; no namespace insert. Blocks Wave 3 | A06, A01 | Resolved by A01 (RFC-0001, `ob.h`, `se.h`), awaiting A10 re-review | | `docs/rfc/RFC-0001-phase0-contract-gaps.md` |
| D03 | Missing contracts: boot info (A03), address spaces (A04), handle table lifecycle (A06, A07) | A03, A04, A06, A07 | Resolved by A01 (RFC-0001, `boot.h`, `mm.h`, `ob.h`), awaiting A10 re-review | | `docs/rfc/RFC-0001-phase0-contract-gaps.md` |
| D04 | `ke.h`: no DPC or work item, no `KeInitializeEvent`, no lock rank, no blocking lock | A05, A01 | Resolved by A01 (RFC-0001, `ke.h`, `lock-order.md`), awaiting A10 re-review | | `docs/rfc/RFC-0001-phase0-contract-gaps.md` |
| D05 | ADR-0007, ADR-0009 vs headers: NULL-returning APIs, `STATUS_CANCELLED`, `KeBugCheckEx`, wait level | A01 | Resolved by A01 (RFC-0001, ADR-0007, ADR-0009), awaiting A10 re-review | | `docs/rfc/RFC-0001-phase0-contract-gaps.md` |
| D06 | NTSTATUS values not checked against MS-ERREF; "customer bit never used" overclaim | A01, A10 | A10: 16 of 16 values equal [MS-ERREF] 2.3.1 (`provenance.md`). Customer-bit wording fixed. Left for A01: add the reserved N bit sentence (D15). Awaiting A01 to close | | `docs/compatibility/provenance.md` |
| D07 | Chromium stub citation has no revision; not replayable | A01, A10 | A10: revision recorded (chromium/src 9fd91410ef3d); the matcher accepts three shapes, so ADR-0006 "required" is too strong (D13). Awaiting A01 wording | | `docs/compatibility/provenance.md` |
| D08 | Legal review: Windows VM licence terms, SDK header redistribution | Founder | Open (Medium) | A lawyer | same |
| D09 | Referenced files missing (table.def, hardware.md, overview.md, toolchain.md, CI, matrix pages) | A01, A02, A10 | Recounted at c373958 by A10 (list in `docs/reports/p0-A10-rereview.md`); awaiting A01/A02 to create or reword | | same |
| D10 | `ASSERT` always on; `MmVirtualToPhysical` has no error value | A01, A04 | Open (Low) | | same |
| P0-12 | Phase 0 gate file | A01 | Written 2026-10-31: approved with reservations R1 to R5, **A10 has not signed** | A10 signature (re-review W1-05) | `docs/reports/gate-phase0.md` |
| W1-01 | Methodology note, A03 | A03 | Written (with addendum 2026-10-31), awaiting A01/A10 review | | `docs/coordination/methodology/W1-A03.md` |
| W1-02 | Methodology note, A02 | A02 | **Methodology accepted** with conditions C1 to C3 | | `docs/coordination/methodology/W1-A02-review.md` |
| W1-03 | Methodology note, A04 | A04 | Written (36ef029), not yet accepted by A01 | | `docs/coordination/tasks/W1-A04.md` |
| W1-04 | Methodology note, A10 | A10 | **Methodology accepted** with RFC-0002 decisions; contracts and harness before replay | | `docs/coordination/methodology/W1-A10-review.md` |
| W1-05 | Independent re-review of RFC-0001 and RFC-0002 and replay of unverified evidence | A10 | Done 2026-10-31 (signed with reservations R-a to R-c, defects D13 to D17). Replay of 13 rows done, see evidence | | `docs/reports/p0-A10-rereview.md`, `docs/testing/evidence.md` |
| W1-06 | Kernel build rules in the Makefile | A02 | Done, merged (`kbuild-selftest` 12/12 reviewed by A01); real-kernel use waits for A03's first source | | evidence 2026-10-31 (A02 rows) |
| W1-07 | Host unit-test harness with ASan and UBSan | A10 | Done: `tests/framework/host/run-host-tests.sh`. `make test-host` waits for A02's include line (inbox A02) | A02 include | `tests/framework/`, evidence 2026-10-31 |
| W1-08 | Oracles for the Phase 1 and 2 criteria (timer, exceptions, level masking) | A10 | Done (document): `docs/testing/oracles-wave1.md`; timer method noise measured | | `docs/testing/oracles-wave1.md` |
| W1-09 | Phase 1: boot, console, boot information | A03 | Done on the branch `agent/a03/p1-boot`, not merged, not verified by A10 | A10 replay | `docs/reports/p2-A03.md` |
| W1-10 | Phase 2: GDT, IDT, exceptions, PIC, PIT, software levels | A03 | Done on the branch `agent/a03/p1-boot`, not merged, not verified by A10 | A10 replay | `docs/reports/p2-A03.md` |
| W1-11 | Host-side frame allocator, page tables, pool | A04 | Done on host (`Tested (host)`), awaiting A01 review; code was written before A01 accepted the note (W1-03), see its section 8 | W1-03 accepted, W1-07 | `docs/architecture/memory.md`, `docs/status/mm.md`, `docs/reports/p3-host-A04.md`, evidence 2026-10-31 (A04 rows) |
| W1-12 | Split the cache key: host tool versions out of `versions.txt` (C1) | A02 | Done, merged. Note: `check-toolchain.sh` reads `gcc=` from `versions.txt`, which stays there | | `toolchain/host-tools.txt` |
| W1-13 | `ASSERT` per build profile (D10): debug-only `ASSERT`, `VERIFY`, security checks never removed | A01 (header), A02 (`KAMOS_DEBUG` switch) | Header done 2026-10-31; `KAMOS_DEBUG` switch pending (A02, task R) | | `sdk/include/kamos/bugcheck.h` |
| W1-14 | Exit-code table: harness distinguishes 33, 35, 37; `run-test.sh` wiring | A10 (parser), A02 (wiring) | Parser done (`tests/framework/ktest-run.py`); wiring waits for A02 (inbox A02) | W1-04 | `docs/rfc/RFC-0002-wave1-test-contracts.md` |
| D12 | Findings from the A10 methodology read: `ob.h` granted access, `boot.h` wording, lock-order wording, `irql.h` owner, wait timeout sign, ADR-0002 text | A01 | Fixed in RFC-0002, awaiting A10 re-review | | `docs/rfc/RFC-0002-wave1-test-contracts.md` |
| D13 | ADR-0006 says the stub shape is "required by the Chromium sandbox"; the Chromium matcher accepts three x64 shapes | A01 | Fixed 2026-10-31 (A01, awaiting A10 check) | | `docs/compatibility/provenance.md` D07 |
| D14 | ISO not reproducible on the GitHub runner (identical locally, 65 s apart and with another TZ). Cause unknown | A02 | Fixed and confirmed on GitHub (run 41208173101) | Needs the next remote run | run 41193587030 |
| D18 | ADR-0011 `gs:[0x58]` (A10's report calls it D14) is not documented by the public `winternl.h` TEB page; clang emits it for `__declspec(thread)` | A01 | Fixed 2026-10-31 (A01, awaiting A10 check) | | `docs/compatibility/provenance.md` |
| D15 | ADR-0007 does not mention the reserved N bit (bit 28, MUST be 0 in MS-ERREF) | A01 | Fixed 2026-10-31 (A01, awaiting A10 check) | | `docs/compatibility/provenance.md` D06 |
| D16 | RFC-0002 item 8: TSC calibrated on the PIT; a busy-polling guest sees QEMU PIT time at about 0.8 of host time; calibration shape is a design risk | A03 | Addressed by A03 (interrupt-driven calibration, median estimator); 10 of 10 boots in 0.996 to 1.004; awaiting A10 replay | A10 | `docs/reports/p2-A03.md` |
| D17 | `run-test.sh` accepts only exit 33; the placeholder prints a constant `KTEST-END` with no `KTEST` line, which the parser rejects | A02 | Fixed (A02, merged 4a5f486) | | `docs/reports/p0-A10-rereview.md` |
| D19 | A03 tests do not catch: (a) a FIXUP-class entry used at a non-#PF fault (ADR-0013 "vector 14 only"), mutation M10 survived; (b) the exception handler not running at DEVICE_LEVEL (R-a), M03 survived | A03 | Fixed (A03, a5aeda9); A10 reran M03 and M10 red 2026-11-01 | A03 adds one case each; A10 reruns M03, M10 | `docs/reports/w1-gate-A10.md` |
| D20 | `pic spurious7` has an empty ISR, so an EOI wrongly sent for a spurious IRQ 7 is not seen (M16 survived); `dispatch depth_is_one` uses the HAL's own counter `SoftMaxDepth` | A03 | Fixed (A03, a5aeda9); A10 reran M16 and M11 with SoftMaxDepth pinned red 2026-11-01 | Raise IRQ 0 in service before the spurious interrupt; add a stack-pointer check for depth | `docs/reports/w1-gate-A10.md` |
| D21 | O4 timer ratio not deterministic: 1.0105 once in 20 runs (debug qemu64), one run failed with no ratio line; band is 0.99 to 1.01 | A01, A03, A10 | Resolved by decision (RFC-0002 addendum 3, band 0.98 to 1.02 under TCG); the 1 % target waits for M-HW | A01 decides band or rerun rule | `docs/reports/w1-gate-A10.md` section 3 |
| G-W1 | Wave 1 gate | A01 | **Closed 2026-11-01: approved** (A10 signed; reservations carried to Wave 2 in `docs/reports/gate-wave1.md`) | | `docs/reports/gate-wave1.md`, `docs/reports/w1-gate-A10.md` |
| W2-01 | Methodology notes for Wave 2 (A03, A04, A05) | A01 | Blocked: `334b1f4` introduced notes and code together | No prior acceptance; resolve sequencing before merge | [Review and handoff](tasks/W2-A01.md) |
| W2-02 | Guard `HalpTestHoldTimerEoi` with `KAMOS_KTEST` | A03 | Implemented on `cursor/wave2-mm-kernel-c354`, awaiting A10 | | `hal/pic.c`, Makefile |
| W2-03 | UP spinlocks and mutexes for the MM seam | A05 | Implemented on the same branch, awaiting review | | `ntoskrnl/ke/ke_lock.c` |
| W2-04 | Link the memory manager to the booting kernel | A04, A03 | Implemented on the same branch, awaiting A10 replay | | `ntoskrnl/mm/mm_init.c`, `arch/x86_64/mm/mm_hw_kernel.c` |
| W2-05 | Replay the Linux diagnostics with the pinned compiler and on WSL2 | A10, A02 | Founder reported a WSL2 replay at `0e25df1`: pinned GCC 16.2.0, `all` and `lock-rank` PASS on all 4 cells, timer ratios 0.999851–1.000107. Cloud host-GCC timer failures stay recorded. A10 has not replayed this | Full scenario set, `make test-host` on WSL2, and A10 replay still open | [WSL2 report](../testing/evidence.md#wave-2-wsl2-replay-reported-by-the-founder-2026-12-28), [checks](../testing/oracles-wave2.md) |
| W2-06 | Stabilize IRQ0 hold and diagnose tick delivery | A03 | Implemented on `cursor/wave2-linux-tests-c354`. Founder reported WSL2 `all` PASS on all 4 cells at `0e25df1`, which requires M16. Awaiting A10 | A10 replay; full scenario set | [Method](methodology/W2-A03.md), [WSL2 report](../testing/evidence.md#wave-2-wsl2-replay-reported-by-the-founder-2026-12-28) |
| W2-07 | Check live protection and removal with fault probes | A04, A03 | Implemented on the same branch. Founder reported WSL2 `all` PASS on all 4 cells at `0e25df1`, which requires `mm live_faults`. Awaiting A10 | A10 replay; full scenario set | [Method](methodology/W2-A04.md), [WSL2 report](../testing/evidence.md#wave-2-wsl2-replay-reported-by-the-founder-2026-12-28) |
| W2-08 | Verify valid nested locks and deferred dispatch | A05, A03 | Implemented on the same branch. Founder reported WSL2 `all` and `lock-rank` PASS on all 4 cells at `0e25df1`. Awaiting A10 | A10 replay; full scenario set | [Method](methodology/W2-A05.md), [WSL2 report](../testing/evidence.md#wave-2-wsl2-replay-reported-by-the-founder-2026-12-28) |
| W2-09 | Finish the founder WSL2 checks: `make test-host`, full scenario manifests, W2-O10 | Founder | Open | | [Plan](tasks/W2-plan.md) |
| W2-10 | Independent A10 replay of the current slice | A10 | Open | Clean checkout; pinned compiler | [Plan](tasks/W2-plan.md) |
| W2-11 | A01 decision on W2-01 sequencing before merge | A01 | Open | No history rewrite, no backdated acceptance | [Plan](tasks/W2-plan.md), [W2-01](tasks/W2-A01.md) |
| W2-12 | Keep CI green and check W2-O10 on the pinned compiler | A02 | Open | | [Plan](tasks/W2-plan.md) |
| W2-13 | Update HAL, MM and KE status after A10 replay | A03, A04, A05 | Blocked | W2-10 | [Plan](tasks/W2-plan.md) |
| W2-14 | Methodology: IRQL handover from `hal/` to A05 | A05, A03 | Open: note only, no code | A01 acceptance before code | [Plan](tasks/W2-plan.md) |
| W2-15 | Methodology: kernel stacks with guard pages | A04 | Blocked | W2-14 accepted | [Plan](tasks/W2-plan.md) |
| W2-16 | Methodology: user copy and `.kfixup` | A04, A03 | Blocked | W2-14 accepted | [Plan](tasks/W2-plan.md) |
| W2-17 | Methodology: pool growth and release at `DISPATCH_LEVEL` | A04, A05 | Blocked | W2-14 accepted | [Plan](tasks/W2-plan.md) |
| W2-18 | Methodology: retire the low identity map | A04, A03 | Blocked | Boot-test and VGA migration planned | [Plan](tasks/W2-plan.md) |
| W2-19 | Methodology: UP threads, scheduler, waits, DPC bound | A05 | Blocked | W2-14 through W2-17 accepted | [Plan](tasks/W2-plan.md) |

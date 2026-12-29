<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Wave 2 remaining plan

This plan assigns the work that is still open after the boot, memory-manager and
UP-lock slice. It is not a gate decision and it does not authorize a merge.
Methodology acceptance by A01 still comes before any new code. Do not backdate
W2-01. Do not start the scheduler on the boot-only lock model.

Base for the current slice: `cursor/wave2-linux-tests-c354` at `0e25df1` for
code, later documentation commits on the same branch. Each agent uses a
separate worktree. Cloud results are Linux. WSL2 results stay labelled WSL2.
The 1 % timer criterion stays open for KVM or hardware.

## Close the current slice

| ID | Owner | Work | May start now | Done when |
|---|---|---|---|---|
| W2-09 | Founder | On WSL2, from `~/src/kamos-nt`: `make test-host`, the full `tests/hal/run-scenarios.sh` set for debug/release × qemu64/max, and the [W2-O10](../../testing/oracles-wave2.md#w2-o10-timer-eoi-test-switch) symbol check | Yes | Pasted outputs recorded, still unverified until A10 |
| W2-10 | A10 | Independent replay from a clean checkout: `make test-host`, both profiles, four cells, full manifests, W2-O10. Record every failure. Do not sign a gate | Yes | Evidence rows marked replayed or failed |
| W2-11 | A01 | Decide W2-01 sequencing: the first notes and code landed together at `334b1f4`. Recommend hold, exception, or successor. Do not rewrite history | Yes | Written decision on the board |
| W2-12 | A02 | Keep CI green. W2-O10 on the pinned compiler. Dependabot majors stay a founder decision | Yes | CI and symbol counts recorded |
| W2-13 | A03, A04, A05 | Update subsystem status only after A10 replay | After W2-10 | Status labels match evidence |

## Next Wave 2 slices, methodology first

No code in these rows until A01 records `Methodology accepted`.

| ID | Owner | Work | Depends on | Done when |
|---|---|---|---|---|
| W2-14 | A05, A03 | Methodology: hand IRQL raise and lower from `hal/` to A05, without a scheduler | Current slice reviewed | Note written, A01 decision recorded |
| W2-15 | A04 | Methodology: kernel stacks with a guard page | W2-14 accepted, thread structure still later | Note written, A01 decision recorded |
| W2-16 | A04, A03 | Methodology: `MmCopyFromUser` / `MmCopyToUser` and the `.kfixup` hook | W2-14 accepted | Note written, A01 decision recorded |
| W2-17 | A04, A05 | Methodology: nonpaged pool growth and release safe at `DISPATCH_LEVEL` | W2-14 accepted | Note written, A01 decision recorded |
| W2-18 | A04, A03 | Methodology: move VGA and boot-test users off the low identity map, then remove that map | W2-15 or an explicit boot-test migration | Note written, A01 decision recorded |
| W2-19 | A05 | Methodology: UP threads, scheduler, waits. Replace boot lock ownership. Bound a DPC that requeues itself | W2-14 through W2-17 accepted | Note written, A01 decision recorded |

## Later waves, not started

Objects and security (A06), processes and system calls (A07), I/O (A08), PE
loader (A09), Win32 (A11) stay planned. They wait for the scheduler slice.
D08 legal review and Dependabot majors stay founder decisions.

## Founder decisions still open

- Whether to treat the WSL2 paste as enough to ask A10 for a formal replay.
- Whether W2-01 can merge with an explicit sequencing exception.
- Dependabot majors.
- D08 legal review.

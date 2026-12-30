# Wave 2 methodology: A05 KE (IRQL handover from `hal/`)

Date: 2026-12-28. Task: W2-14. Base: `cursor/wave2-linux-tests-c354`.
This note is methodology only. No kernel code is written here. A01 has not
accepted it. Status of this slice stays `Planned` until that decision.

## 1. Goal in observable terms

A third party builds the test kernel and sees all of the following.

- `nm --defined-only` on the unstripped `kernel.elf` shows `KeGetCurrentIrql`,
  `KeRaiseIrql` and `KeLowerIrql` defined once. The defining translation unit
  is under `ntoskrnl/ke/`. `hal/irql.c` still defines the HAL software-interrupt
  and `HalDisableInterrupts` helpers, and no longer defines those three `Ke*`
  symbols.
- `sdk/include/kamos/irql.h` keeps the same names, types and level values
  (`PASSIVE_LEVEL` 0, `DISPATCH_LEVEL` 2, `DEVICE_LEVEL` 12, `HIGH_LEVEL` 15).
  Callers in `ke_lock.c`, the memory manager, HAL tests and exception dispatch
  keep the same call sites.
- `tests/hal/run-scenarios.sh <profile> <cpu>` for debug and release, `qemu64`
  and `max`, still requires the existing `irql`, `dispatch`, `ke nested_spinlocks`
  and `pfpolicy` cases. Debug scenarios `irql-raise-down`, `irql-lower-up` and
  `irql-lower-section` still stop with QEMU exit 37 and an `ASSERT FAILED` line
  whose file is the new A05 source. Release controls still reach
  `scenario fell_through` and exit 33.
- `make test` still returns 0. QEMU success is still exit 33. The host verdict
  still applies the `all` manifest.

## 2. Approach

RFC-0002 item 3 and `irql.h` already assign the three functions to A05 at the
start of Wave 2. Wave 1 left them in `hal/irql.c` because A03 owned interrupt
entry. The current bodies keep the software level in `HALP_CPU.Irql`, execute
`cli` when raising to `DEVICE_LEVEL` or above, and on `KeLowerIrql` deliver a
pending dispatch software interrupt before `sti` when the new level is below
`DEVICE_LEVEL` (ADR-0009 as amended by RFC-0001 and RFC-0002,
`docs/architecture/interrupts.md`).

A05 moves only the three public functions into `ntoskrnl/ke/` (one new file,
proposed name `ke_irql.c`). The moved bodies keep the current observable
behaviour: debug `ASSERT` on raise-down, lower-up and lower inside a
`HalDisableInterrupts` section; release clamp; `OldIrql` written when the
pointer is non-NULL; IF clear at `DEVICE_LEVEL` and above. Delivery of the
dispatch interrupt stays a HAL helper (`HalpDeliverSoftwareInterrupts`).
`HalRequestDispatchInterrupt`, `HalSetDispatchInterruptHandler`,
`HalDisableInterrupts` and `HalRestoreInterrupts` stay in `hal/`.

Trap entry in `KiTrapDispatch` already saves the interrupted level, writes
`HALP_CPU.Irql` directly, and restores that level on exit. That path does not
call `KeRaiseIrql` or `KeLowerIrql`, because a handler may interrupt
`HIGH_LEVEL` and because restore must not run `KeLowerIrql`'s delivery rules
in the middle of the stub. This slice leaves that A03 path unchanged.

The kernel remains one CPU (`HalpCurrentCpu` returns `HalpCpu0`). There is
still no scheduler. Spinlocks continue to call the public raise and lower
functions. Sources: ADR-0009, RFC-0001, RFC-0002, `irql.h`, `ke.h`,
`docs/architecture/interrupts.md`, `docs/architecture/lock-order.md`, Intel
SDM vol. 2 (`CLI`/`STI`/`PUSHF`) and vol. 3 interrupt gates. No source outside
ADR-0012.

A03 reviews this handover. HAL call sites of the three `Ke*` functions stay
as they are. A03 updates the three debug manifests that currently name
`hal/irql.c` in the `ASSERT FAILED` line, because that file name is part of
the published assertion format. That is a test-oracle edit, not a HAL
call-site change, so this slice has no separate W2-A03 companion note.

## 3. Alternatives rejected

Leaving the three functions in `hal/irql.c` would keep A03 as the implementer
after RFC-0002's Wave 2 handover date, and would leave A05 locks calling a
HAL-owned raise path.

Rewriting `KiTrapDispatch` to call `KeRaiseIrql(DEVICE_LEVEL)` on every trap
would break a trap that interrupted `HIGH_LEVEL`, and `KeLowerIrql` on the
way out would deliver software interrupts and possibly `sti` before the stub
returns. Trap entry stays a direct software-level write.

Moving software-interrupt delivery and `HalDisableInterrupts` into A05 in the
same slice would mix HAL interrupt policy with the public raise/lower API
and would force A03 to change HAL internals before the current Wave 2 slice
is closed.

Starting threads, waits or SMP here would violate the Wave 2 plan: do not
start the scheduler on the boot-only lock model.

## 4. Order of work

No code until A01 records `Methodology accepted`. Then the smallest slices:

1. Move the three functions to `ntoskrnl/ke/`, remove their definitions from
   `hal/irql.c`, and keep `HALP_CPU` plus the HAL helpers. Build debug and
   release. This slice removes the largest uncertainty: duplicate or missing
   symbols, and whether A05 can implement raise/lower without changing trap
   entry.
2. Re-run the existing O8, dispatch, nested-lock and exception-level cases
   on both profiles and both CPUs. Hardware state is the oracle.
3. Retarget the three debug `irql-*` manifests to the new A05 file name.
   Re-run those scenarios and their release controls.
4. Record evidence. Do not start W2-15 through W2-19 from this slice.

## 5. Verification

Every row has an oracle independent of the moved functions. `KeGetCurrentIrql`
alone is not an oracle for masking or delivery.

| Deliverable | Test | Layer | Oracle | Evidence |
|---|---|---|---|---|
| Symbols moved, ABI names unchanged | `nm --defined-only` on `build/debug/kernel.elf` and `build/release/kernel.elf`; `nm -A` or the link map for the defining object | host | Each of the three names defined once; defining object under `ntoskrnl/ke/`; `MmInitializeKernel` and `KiPml4` still present so the table is not empty; `make headers-check` still OK | `irql handover: three Ke* symbols in ntoskrnl/ke, headers-check OK` |
| IF tracks the level | existing `irql if_per_level` | QEMU | `pushfq` / `RFLAGS.IF`: set at PASSIVE and DISPATCH, clear at DEVICE and HIGH (O8 observation 1, Intel SDM `RFLAGS.IF`) | `irql if_per_level: IF set/clear per level, both profiles and CPUs` |
| DEVICE holds a tick | existing `irql device_holds_tick` plus `irql control_tick_at_passive` | QEMU | Raw PIT latch wraps; tick count unchanged while masked; 8259 IRR bit 0 set via OCW3; after lower, tick count increases. Control: the same spin at PASSIVE must see ticks, else the result is void (O8 observations 2, 3 and control) | `masking: device holds tick, control ok` |
| `HalDisableInterrupts` leaf | existing `irql disabled_section` | QEMU | IF clear inside the section; `KeGetCurrentIrql` stays PASSIVE; IF restored after `HalRestoreInterrupts` (O8 observation 5, RFC-0002) | `irql disabled_section: section raises no level` |
| Dispatch waits for lower | existing `dispatch held_until_lowered`, `held_at_device`, `immediate_at_passive` | QEMU | Handler run count sampled after the raise; handler itself records `DISPATCH_LEVEL` and IF set; a request at PASSIVE runs at least once | `dispatch: held until lowered, handler level DISPATCH` |
| Dispatch depth 1 | existing `dispatch depth_is_one` | QEMU | Handler-local `HandlerMaxActive` stays 1; frame addresses lie on the current stack. `SoftMaxDepth` is recorded and is not the sole oracle (Wave 1 D20) | `dispatch: HandlerMaxActive 1` |
| Nested UP locks still restore | existing `ke nested_spinlocks` | QEMU | Saved levels PASSIVE then DISPATCH; current DISPATCH after each acquire and after releasing rank 70; PASSIVE after rank 60; IF still set; pending dispatch only on outer release (W2-08 / oracles-wave2) | `ke nested_spinlocks: saved PASSIVE/DISPATCH, restore PASSIVE` |
| Exception level restore | existing `pfpolicy handler_frame`, `fixup_resumes_state_intact`, `expect_at_device_level` | QEMU | Handler record: `HandlerIrql` is DEVICE, `HandlerIf` is 0; after resume, IF and level match the interrupted frame (R-a, `interrupts.md`) | `pfpolicy: handler DEVICE, interrupted level restored` |
| Raise-down / lower-up / lower-in-section | scenarios `irql-raise-down`, `irql-lower-up`, `irql-lower-section` | QEMU | Debug: exit 37, `ASSERT FAILED: <expr> at ntoskrnl/ke/<file>:<line>`, `KAMOS STOP 0x00000001`. Release: exit 33, `scenario fell_through`, forbid `ASSERT FAILED` (O8 observation 4; boot-contract line format) | `irql scenarios: debug 37 at ntoskrnl/ke, release 33` |
| Full suite still judged | `tests/hal/run-scenarios.sh` with no scenario list, both profiles, both CPUs | QEMU | QEMU exit 33 and a passing host verdict on `all`; required `irql`/`dispatch`/`ke`/`pfpolicy` names present | `all: exit 33, host verdict PASS, irql handover` |
| Host MM stubs unchanged | `make test-host` | host | Existing ASan/UBSan suites; host IRQL remains the MM test stub | `test-host: PASS` |

A10 records the rows. Results from this agent stay unverified until that
replay. Cloud runs are labelled Linux. WSL2 runs stay labelled WSL2.

## 6. Risks

- Duplicate symbols if `hal/irql.c` still defines the three functions. Detect
  at link time. Keep a single definition in `ntoskrnl/ke/`.
- `KeLowerIrql` delivers software interrupts and may `sti`. A wrong order
  (IF opened before the level drops, or delivery skipped) shows up as O8
  tick/IRR failure or as `dispatch held_until_lowered`. Restore the current
  order: write the new level, deliver if the new level is below
  `DISPATCH_LEVEL`, then `sti` only when leaving `DEVICE_LEVEL`.
- Trap entry and the public functions share `HALP_CPU.Irql`. A mismatch
  appears as `pfpolicy` seeing the wrong interrupted or handler level.
  Leave `KiTrapDispatch` writes unchanged in this slice.
- Debug manifests still match `hal/irql.c`. After the move, a correct ASSERT
  would fail the host parser. Update those three debug manifests in the same
  change as the move. Release manifests do not name the file.
- `OldIrql` NULL is accepted by the current `KeRaiseIrql`. Keep that
  behaviour so existing callers do not break. The public header still
  documents the pointer form.
- Timer ratio stays the Wave 2 TCG band 0.98 to 1.02. Do not widen it. A
  handover that leaves IF clear after lower can stall ticks and fail the
  timer cases; report the spans, do not retune the oracle.
- Clean room: implementation follows ADR-0009 and the Intel SDM, not a
  Microsoft binary.

If a risk fires, stop the slice, keep the failing log, and do not claim a
status above `Implemented`.

## 7. Interfaces

Needs from A03: `HALP_CPU`, `HalpCurrentCpu`, `HalpDeliverSoftwareInterrupts`,
`IntSectionDepth`, `ArchIrqSave` / `cli`/`sti`, and the existing `irql` /
`dispatch` / `pfpolicy` tests. Needs from A01: `irql.h` and ADR-0009 stay the
public contract; a comment change in `irql.h` that still says A03 implements
the functions is an A01 header edit after acceptance. Needs from A10: replay
and evidence rows.

Provides: the three functions of `irql.h`, implemented in `ntoskrnl/ke/`,
with the same preconditions. Spinlocks in `ke.h` keep calling them.
`lock-order.md` ranks stay unchanged.

A03 reviews the handover and retargets the debug manifests. A03 does not
change HAL call sites of `KeGetCurrentIrql`, `KeRaiseIrql` or `KeLowerIrql`
in this slice. Trap entry continues to write `HALP_CPU.Irql` directly.

Assumptions not written in a public header: one CPU; software levels, CR8
unused; `hal/halp.h` remains the private seam for CPU state and dispatch
delivery; `KeRaiseIrql` still accepts a NULL `OldIrql`; release builds still
clamp rather than bug-check; the current kernel is still the `KAMOS_KTEST`
test kernel.

## 8. Limits

This work does not add threads, waits, DPCs as KE objects, work items,
interrupt spinlocks, a scheduler, SMP, the APIC, or CR8 masking. It does not
change public ABI names or level values. It does not bound a dispatch handler
that requeues itself. It does not close the 1 % timer criterion. It does not
claim A01 acceptance, Wave 2 gate approval, or A10 verification.

At the end of the later implementation, the strongest labels this slice may
claim are `Implemented` for the moved functions, and `Tested (QEMU)` only for
the cases in section 5 that actually ran and passed on both profiles and both
CPUs. This note itself claims neither.

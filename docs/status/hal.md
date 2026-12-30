# Status: Boot, CPU, HAL

Owner: A03

Status words: Done = built and run under QEMU; Wave 1 results were independently replayed by A10.
Open = not done. See `docs/testing/evidence.md` and the [Wave 1 gate](../reports/gate-wave1.md)
for the scope and remaining reservations.

| Feature | Status | Evidence |
|---|---|---|
| Multiboot2 entry, long mode, own page tables (W^X image, null guard) | Done | `docs/architecture/boot-contract.md`, GDB walk |
| COM1 console, `kprintf`, VGA bug check screen | Done | `tests/hal/all.manifest` |
| `BOOT_INFORMATION` parser (merge rule of `boot.h`) | Done | host `test_bootinfo`, kernel suite `boot` |
| `ASSERT` / bug check path, exit 0x12 | Done | scenario `assert` (debug 37, release 33) |
| GDT, TSS, IST1 #DF, IST2 NMI, IST3 #MC | Done | suite `exc`, scenario `df` |
| IDT, 256 stubs, exception line format | Done | `docs/architecture/interrupts.md`, suites `exc`, `pf` |
| ADR-0013 page fault policy, `.kfixup` table | Done | suite `pfpolicy`, scenarios `pf-*`, host `test_fixup` |
| PIC remap, spurious IRQ 7 and 15 | Done | suite `pic` |
| PIT 100 Hz, TSC calibration (interrupt driven), monotonic clock | Done; accuracy in `docs/reports/p2-A03.md` | suite `timer`, ratio line in `all.manifest` |
| Software levels (ADR-0009): `KeGetCurrentIrql/RaiseIrql/LowerIrql`, dispatch interrupt at depth 1 | Done | suites `irql`, `dispatch`, scenarios `irql-*` |
| Test seam `HalpTestHoldTimerEoi` guarded by `KAMOS_KTEST` | Implemented | Makefile `KAMOS_KTEST=1` on the current test kernel. A10 Linux `CROSS=` replay at `5a6a08e`: symbol count 1, 1, 0 and M16 PASS on four cells. Pinned-compiler CI `52601915408` on `main` (`536a386`): 16/16 `success`, `check-w2-o10: PASS` (1, 1, 0). Founder WSL2 paste at `0e25df1` (1, 1, 0; 44/44 scenarios) remains `unverified` until local A10 pinned replay (`W2-10`) |
| SMEP and SMAP enabled | Done, but no `stac`/`clac` yet (A04 user copy must add them) | CR4 0x300020 on `max` |
| RSDP search | Partial: EBDA is not scanned | `hal/bootinfo.c` |
| APIC, SMP, HPET | Open (outside Phase 2) | |

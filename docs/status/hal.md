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
| Test seam `HalpTestHoldTimerEoi` guarded by `KAMOS_KTEST` | Implemented | Makefile `KAMOS_KTEST=1` on the current test kernel. A10 Linux `CROSS=` replay at `5a6a08e`: symbol count 1, 1, 0 and M16 PASS on four cells. Pinned-compiler CI `52601915408` on `main` (`536a386`): 16/16 `success`, `check-w2-o10: PASS` (1, 1, 0). Founder WSL2 paste at `0e25df1` (1, 1, 0; 44/44 scenarios) accepted by founder decision (`W2-09`/`W2-10`, caveats preserved). Also `check-w2-o10: PASS` in `52723086443` (CI only, Linux) |
| VGA bug-check base relocated to `MI_DEVICE_BASE` (`HalpSetVgaBase`) and low identity map retired (`W2-18`) | Implemented (CI only, Linux) | PR #29 (`884a302`, head `42bcee9`), PR CI `52723086443` 16/16 `success`, `main` CI `52725320677` 16/16 `success`: `map identity_removed PASS vga=0xffffc00000000000` and `idmap-removed` (`#PF cr2=0x00000000000b8000`, exit 37) across 4 cells. C8 script PR #33 (`2d3386a`, CI `52725734508` 16/16) & oracle PR #34 (`658b1ca`, CI `52725948934` 16/16); `Mutation checks` `52726436474`: **2/2 HAL C8 KILLED** (`debug`, `qemu64`; secondary write `#PF` forbidden check caught `omit HalpSetVgaBase`). **CI only (Linux)** — awaits independent local A10 replay |
| SMEP and SMAP enabled | Done; `stac`/`clac` in W2-16 user copy (CI only, Linux) | CR4 0x300020 on `max`; W2-16 PR #19 (`25682b2`) reports `mm user_copy PASS smap=1` on `max` / `smap=0` on `qemu64` (also in `52723086443`, `52724532102`, **CI only (Linux)**, awaits A10 replay) |
| RSDP search | Partial: EBDA is not scanned | `hal/bootinfo.c` |
| APIC, SMP, HPET | Open (outside Phase 2) | |

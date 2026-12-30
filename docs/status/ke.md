# Status: Kernel core, scheduler

Owner: A05

| Feature | Status | Evidence |
|---|---|---|
| UP ticket spinlock and non-waiting mutex (historical Wave 2 seam) | Superseded by W2-19 | `ntoskrnl/ke/ke_lock.c`. A10 Linux `CROSS=` replay at `5a6a08e`: `ke nested_spinlocks` and `lock-rank` PASS on four cells. Pinned-compiler `main` CI `52601915408` (`536a386`): 16/16 `success` |
| IRQL public API handover (W2-14) | Implemented (CI only) | `ntoskrnl/ke/ke_irql.c` (PR #17, `da0c0aa`). Pinned-compiler CI `52695554727`: 16/16 `success`. Awaits independent A10 replay |
| Per-thread lock tracking, interrupt spinlocks, bounded DPCs, UP scheduler, `KEVENT`, blocking `KMUTEX`, `KeWaitForSingleObject`, `KeDelayExecutionThread`, `KWORK_ITEM`, reaper (W2-19) | Implemented (CI only) | `arch/x86_64/context/switch.asm`, `ntoskrnl/ke/{ke_lock,ke_dpc,ke_sched,ke_wait}.c` (PR #21, `336395f`). Pinned-compiler CI `52700863809` (`ccbfd4a`): 16/16 `success`, `all` 59/59 PASS, `lifecycle-10k` 10000/10000 (0 leaks) on 4 cells, `mutex-wrong-owner` exit 37 debug/release. Failed run `52700285508` preserved. Mutation checks [`52721717522`](https://github.com/gerazayisti/kamos-nt/actions/runs/52721717522) (`4cc80ca`, `debug`, `qemu64`): 4/4 KE C7 KILLED (CI only; Linux, pinned cross compiler + QEMU; `global shared Held[]/Depth` debug-only, `KiCheckLockRelease` stayed active on wrong-owner stop). Awaits independent A10 replay |

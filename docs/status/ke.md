# Status: Kernel core, scheduler

Owner: A05

| Feature | Status | Evidence |
|---|---|---|
| UP ticket spinlock and non-waiting mutex | Implemented | `ntoskrnl/ke/ke_lock.c`; used by the MM seam. No scheduler yet. A10 Linux `CROSS=` replay at `5a6a08e`: `ke nested_spinlocks` and `lock-rank` PASS on four cells. Pinned-compiler `main` CI `52601915408` (`536a386`): 16/16 `success`. Founder WSL2 paste at `0e25df1` (`lock-rank` exit 37 debug / 33 release, 44/44 scenarios) remains `unverified` until local A10 pinned replay (`W2-10`) |

# Status: Kernel core, scheduler

Owner: A05

| Feature | Status | Evidence |
|---|---|---|
| UP ticket spinlock and non-waiting mutex | Implemented | `ntoskrnl/ke/ke_lock.c`; used by the MM seam. No scheduler yet. A10 Linux `CROSS=` replay at `5a6a08e`: `ke nested_spinlocks` and `lock-rank` PASS on four cells. Pinned compiler and WSL2 still open |

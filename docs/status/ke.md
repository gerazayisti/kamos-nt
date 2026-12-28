# Status: Kernel core, scheduler

Owner: A05

| Feature | Status | Evidence |
|---|---|---|
| UP ticket spinlock and non-waiting mutex | Implemented | `ntoskrnl/ke/ke_lock.c`; used by the MM seam. No scheduler yet. |

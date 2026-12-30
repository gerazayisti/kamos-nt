# Status: Memory

Owner: A04

Labels: `Designed`, `Tested (host)`. Wave 2 links the memory manager to the booting kernel
(`MmInitializeKernel`), adds kernel stacks (`W2-15`, PR #18), user copy (`W2-16`, PR #19),
`DISPATCH_LEVEL` pool growth/release (`W2-17`, PR #20), low identity-map retirement (`W2-18`,
PR #29), and `KernelSpace.Lock` rank-40 promotion / `LockSlots[]` replacement (`RFC-0003`,
PR #31). Earlier slice `W2-09`/`W2-10` was closed by founder decision (2026-12-30) on `main` CI
`52601915408` (`536a386`) and founder WSL2 paste `0e25df1` (caveats preserved); independent local
A10 replay remains open for `W2-15`–`W2-18` and `RFC-0003` (currently **CI only (Linux)**).
Design: `docs/architecture/memory.md`. Report: `docs/reports/p3-host-A04.md`.

| Feature | Status | Evidence |
|---|---|---|
| Boot map classification, boot allocator, frame database (`mm_frame.c`) | Tested (host) | `tests/mm/host/test_frames.c`, 10 cases, gcc and clang with ASan and UBSan |
| PTE layout, map, unmap, protect, translate, rules, rollback (`mm_pagetable.c`) | Tested (host) | `test_pagetable.c` (9 cases), `test_random.c` (20 seeds against a model) |
| Address spaces, kernel half sharing, destroy, public wrappers, user-range check (`mm_space.c`, `mm_api.c`) | Tested (host) | `test_space.c`, 6 cases |
| Kernel pool, tags, debug fill, corruption stops (`mm_pool.c`) | Tested (host) | `test_pool.c`, 9 cases, 12 random seeds |
| Lock order 30/60/70 (updated to 30/40/60/70 by RFC-0003) | Tested (host); kernel Implemented (CI only, Linux) | Host lock-order checker in every test (0 violations, depth 0); `RFC-0003` (PR #31, `f0f8ec2`, head `15fb229`) promotes `KernelSpace.Lock` to rank 40 (`LOCK_RANK_KERNEL_SPACE`), keeps rank 30 for user-space `KMUTEX`, replaces `LockSlots[]` with 3 static spinlock records + embedded per-space `KMUTEX`, and adds `Kernel \|\| Space->IsKernel` regression in `test_pagetable.c`. PR CI `52724532102`: 16/16 `success` (failed run `52723574753` on `42b46ed` preserved). PR #36 (`6632578`, head `ebfcf38`, CI `52726107305` 16/16 `success`) removed no-op `MmKernelSetSpaceLock`, synced `memory.md`, and added `mm mutex_pool_rank` PASS (`60/60`). **CI only (Linux)** — awaits independent local A10 replay |
| Mutation check (8 deliberate defects) | Tested (host); CI only (`52721717522`, `52726436474`) | `tests/mm/mutation-check.sh` (8/8 KILLED in host A10 Wave 1 replay and `Mutation checks` CI `52721717522` & `52726436474`, Linux host GCC ASan/UBSan) |
| Kernel stacks with guard pages | Designed (host/QEMU replay pending; W2-15 merged) | `docs/architecture/memory.md` section 7; implementation merged PR #18 (`b4d2935`, CI `52697491515` 16/16 `success`, **CI only (Linux)**, awaits A10 replay) |
| `MmCopyFromUser`, `MmCopyToUser` and the fault fixup | Designed (host/QEMU replay pending; W2-16 merged) | `memory.md` section 6; implementation merged PR #19 (`25682b2`, CI `52697035396` 16/16 `success`, `smap=1` on `max`, **CI only (Linux)**, awaits A10 replay) |
| Retire low identity map, VGA at `MI_DEVICE_BASE` (`W2-18`) | Implemented (CI only, Linux) | PR #29 (`884a302`, head `42bcee9`), PR CI `52723086443` 16/16 `success`, `main` CI `52725320677` 16/16 `success`. `map identity_removed PASS vga=0xffffc00000000000`, `idmap-removed` `#PF cr2=0x00000000000b8000` exit 37, `all` 60/60 (PR #36 `52726107305`), `lifecycle-10k` 0 leaks across 4 cells. C8 script PR #33 (`2d3386a`) & oracle PR #34 (`658b1ca`); `Mutation checks` `52726436474`: **2/2 HAL C8 KILLED** (`debug`, `qemu64`). **CI only (Linux)** — awaits independent local A10 replay |
| Large pages, demand paging, sections, copy-on-write, paged pool paging | Not started | out of scope for v0.1 |
| SMP, TLB shootdown | Not started | single processor in v0.1 |
| Kernel bootstrap, real boot map, direct map, pool | Implemented | `ntoskrnl/mm/mm_init.c`, `tests/mm/kernel/test_mm.c`. A10 Linux `CROSS=` replay at `5a6a08e`: `mm live_faults` and the six `mm` cases PASS on four cells. Pinned-compiler `main` CI `52601915408` (`536a386`): 16/16 `success`, `MmInitializeKernel=1`. `W2-09`/`W2-10` closed by founder decision (2026-12-30) with `0e25df1` WSL2 paste caveats preserved; later `W2-15`–`W2-18` and `RFC-0003` remain **CI only (Linux)** pending local A10 replay |
| Behaviour on hardware (accessed/dirty bits, `invlpg`, PCID) | Not tested | waits for M-HW |

Known limits: small slab pages are not returned to the frame database; the free-list link in a freed
block is not hardened.

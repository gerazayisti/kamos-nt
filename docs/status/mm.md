# Status: Memory

Owner: A04

Labels: `Designed`, `Tested (host)`. Wave 2 links the memory manager to the booting kernel
(`MmInitializeKernel`). The A10 Linux `CROSS=` replay (`5a6a08e`), pinned-compiler `main` CI
(`52601915408` at `536a386`, 16/16 `success`), and founder WSL2 paste (`0e25df1`, `unverified`)
are recorded in the evidence log. Independent local A10 pinned-compiler replay (`W2-10`) remains open.
Design: `docs/architecture/memory.md`. Report: `docs/reports/p3-host-A04.md`.

| Feature | Status | Evidence |
|---|---|---|
| Boot map classification, boot allocator, frame database (`mm_frame.c`) | Tested (host) | `tests/mm/host/test_frames.c`, 10 cases, gcc and clang with ASan and UBSan |
| PTE layout, map, unmap, protect, translate, rules, rollback (`mm_pagetable.c`) | Tested (host) | `test_pagetable.c` (9 cases), `test_random.c` (20 seeds against a model) |
| Address spaces, kernel half sharing, destroy, public wrappers, user-range check (`mm_space.c`, `mm_api.c`) | Tested (host) | `test_space.c`, 6 cases |
| Kernel pool, tags, debug fill, corruption stops (`mm_pool.c`) | Tested (host) | `test_pool.c`, 9 cases, 12 random seeds |
| Lock order 30/60/70 | Tested (host) | lock-order checker in every test: 0 violations, depth 0, no lock held across the page provider |
| Mutation check (8 deliberate defects) | Tested (host) | `tests/mm/mutation-check.sh` |
| Kernel stacks with guard pages | Designed | `docs/architecture/memory.md` section 7 |
| `MmCopyFromUser`, `MmCopyToUser` and the fault fixup | Designed | `memory.md` section 6; only the range check is host-tested. Needs A03's page-fault handler |
| Large pages, demand paging, sections, copy-on-write, paged pool paging | Not started | out of scope for v0.1 |
| SMP, TLB shootdown | Not started | single processor in v0.1 |
| Kernel bootstrap, real boot map, direct map, pool | Implemented | `ntoskrnl/mm/mm_init.c`, `tests/mm/kernel/test_mm.c`. A10 Linux `CROSS=` replay at `5a6a08e`: `mm live_faults` and the six `mm` cases PASS on four cells. Pinned-compiler `main` CI `52601915408` (`536a386`): 16/16 `success`, `MmInitializeKernel=1`. Founder WSL2 paste at `0e25df1` (44/44 scenarios) remains `unverified` until local A10 pinned replay (`W2-10`) |
| Behaviour on hardware (accessed/dirty bits, `invlpg`, PCID) | Not tested | waits for M-HW |

Known limits: small slab pages are not returned to the frame database; the free-list link in a freed
block is not hardened.

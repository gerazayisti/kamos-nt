# ADR-0013: Page fault policy

- Status: Accepted (provisional until the Wave 1 gate). Amended 2026-12-30 (W3-A07 review, answer 5)
- Date: 2026-10-31
- Owner: A01, implemented by A03, with A04 and A07

## Context

Phase 2 requires that "a deliberate page fault is handled according to the policy". No policy
existed. A10 asked who decides and proposed three cases.

## Decision

The `#PF` handler decodes the error code and CR2, then applies the first rule that matches:

1. **Registered fixup.** If the faulting instruction address is in the fault-fixup table (the user
   copy routines `MmCopyFromUser` and `MmCopyToUser`, and nothing else), execution resumes at the
   fixup address and the copy returns `STATUS_ACCESS_VIOLATION`. Allowed when the interrupted code ran at `PASSIVE_LEVEL` only. After a fixup, IF and the level are those from before the fault, also inside a `HalDisableInterrupts` section.
2. **Fault taken by code that was running at `DEVICE_LEVEL` or above** (the level saved by the exception entry stub, not the level of the handler, which always runs at `DEVICE_LEVEL`), or any kernel-mode fault without a fixup: bug check
   `KAMOS_STOP_UNHANDLED_EXCEPTION` with the decoded fault (address, present, write, user,
   reserved bit, instruction fetch, RIP). There is no recovery and no demand paging in v0.1.
3. **User-mode fault** (from Phase 6): the process is terminated with `STATUS_ACCESS_VIOLATION`;
   the kernel does not stop. *(Expanded by Amendment 2026-12-30 below.)*

Faults in the fixup table are matched by exact address, never by range, so a bug elsewhere in the
copy routine cannot be hidden.

## Consequences

Wave 1 tests: a fault inside a registered test fixup resumes and is logged; a fault without a
fixup ends in a bug check with exit value `0x12` and the decoded line (ADR-0010), which the
harness expects explicitly.

## Amendment (2026-12-30)

Per [`W3-A07-process-syscall-review.md`](../coordination/methodology/W3-A07-process-syscall-review.md)
(answer 5, condition C2; deferred termination tracked in C7), rule 3 is expanded as follows:

- **Synchronous user-originated fatal faults (from Phase 6).** Whenever `(Tf->Cs & 3) == 3`,
  rule 3 covers `#DE` (0), `#UD` (6), `#NM` (7), `#SS` (12), `#GP` (13), `#PF` (14), and
  `#AC` (17). The fault is logged and only the offending process is terminated by deferred
  termination at `PASSIVE_LEVEL` with lock depth `0` (never directly inside
  `KiExceptionDispatch` at `DEVICE_LEVEL` with `IF=0`), without stopping the kernel.
- **Termination status codes in Phase 6.** Using status constants verified in
  [`provenance.md`](../compatibility/provenance.md) D06:
  - `STATUS_ACCESS_VIOLATION` (`0xC0000005u`) for `#PF`, `#GP`, `#SS`, and `#AC`;
  - `STATUS_UNSUCCESSFUL` (`0xC0000001u`) for `#DE`, `#UD`, and `#NM`, until
    `[MS-ERREF]`-verified exception codes are added with provenance.
- **Unrecoverable exceptions.** `NMI` (2), `#DF` (8), and `#MC` (18) remain unrecoverable kernel
  stops even when raised from ring 3.
- **Kernel-mode policy unchanged.** Rules 1 (registered fixup) and 2 (fault taken at
  `DEVICE_LEVEL` or above, or any kernel-mode fault without a fixup) are unchanged.

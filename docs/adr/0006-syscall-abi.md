# ADR-0006: System call ABI

- Status: Accepted (provisional until the Wave 3 gate). Amended 2026-12-30 (W3-A07 review, answers 3 and 4)
- Date: 2026-10-30
- Owner: A01 and A07

## Decision

- Entry by `syscall`; return by `sysretq`, or `iretq` when RCX is not canonical or the
  thread state was changed by the kernel. `EFER.SCE`, `STAR`, `LSTAR`, `SFMASK` (IF, TF, DF,
  AC cleared) are set by A07. *(Partially superseded/clarified by Amendment 2026-12-30 below.)*
- Register contract at the `syscall` instruction:

| Register | Content |
|---|---|
| `rax` | Kamos-NT service number (32 bits, upper bits must be zero) |
| `r10` | Argument 1 (copied from `rcx` by the user stub) |
| `rdx`, `r8`, `r9` | Arguments 2–4 |
| `[rsp+0x28]` and up | Arguments 5 and up, read once into kernel memory |
| `rcx`, `r11` | Clobbered by the CPU (return RIP, RFLAGS) |
| `rax` (return) | `NTSTATUS` (ADR-0007) |

- User stubs in `ntdll` have exactly this shape, accepted by the Chromium sandbox's service resolver (it recognises several x64 stub shapes, so this one is a choice, not a requirement; see provenance D07)
  (bytes `4C 8B D1 B8 <n> 0F 05 C3`, checked 2026-10-30 against
  `sandbox/win/src/service_resolver_64.cc`):

```
mov r10, rcx
mov eax, <Kamos service number>
syscall
ret
```

- Service numbers belong to Kamos-NT. They are generated from `sdk/syscalls/table.def` and
  never copied from any Windows release.
- The kernel validates every user pointer and copies arguments into kernel memory once
  before use (no double fetch).

## Consequences

The kernel side uses the System V ABI; translation from the Microsoft x64 convention happens
only in the entry stub. The table format is owned by A07; numbering changes are RFCs.

## Amendment (2026-12-30)

Per [`W3-A07-process-syscall-review.md`](../coordination/methodology/W3-A07-process-syscall-review.md)
(answers 3 and 4, condition C2; implementation constraints in C5), the following provisions
supersede the corresponding clauses of the original decision above:

- **`IA32_FMASK` (`SFMASK`).** Set `IA32_FMASK = 0x44700ull`, clearing `TF` (`0x100`),
  `IF` (`0x200`), `DF` (`0x400`), `NT` (`0x4000`), and `AC` (`0x40000`). Clearing `NT` (bit 14)
  prevents a user-controlled Nested Task flag from triggering `#GP` on any `iretq` taken in kernel
  context or on the fallback return path.
- **Non-canonical or out-of-range return `RIP` (saved `RCX`).** While still on the kernel stack
  (with `IF=0` and kernel `GS`), verify that `Frame->Rip` lies within `[MI_USER_FIRST, MI_USER_LAST]`
  (`0x0000000000010000`–`0x00007FFFFFFEFFFF`, ADR-0005), which also implies canonical user form
  (`(Frame->Rip >> 47) == 0`). If `Frame->Rip` is non-canonical or outside that range, reject it
  and terminate the current process with `STATUS_ACCESS_VIOLATION` (`0xC0000005u`) on the kernel
  stack (after restoring `PASSIVE_LEVEL` / `IF=1`) **before** executing `sysretq` or `iretq`.
- **Scope of `iretq` fallback.** Reserve the `iretq` fallback solely for valid canonical
  user-range `Frame->Rip` (for example, when `ForceIret` is set because the kernel modified thread
  state, or when segment selectors require `iretq`).

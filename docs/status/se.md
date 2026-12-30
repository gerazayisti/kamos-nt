# Status: Security

Owner: A06

| Feature | Status | Evidence |
|---|---|---|
| `SeGetCurrentToken` | **Stubbed** (returns static non-NULL sentinel token `SeSystemToken` until Phase 7; zero security enforcement claim) | `ntoskrnl/se/se_stub.c` (PR #39 `46adb6f`, head `34f4a29`, CI `52747634546` 16/16 `success`, **CI only (Linux)**) |
| `SeAccessCheck` | **Stubbed** (ignores `Descriptor`, maps generic rights to specific rights without leaking generic bits, and grants every valid request unconditionally until Phase 7; zero security enforcement claim) | `ntoskrnl/se/se_stub.c` (PR #39 `46adb6f`, head `34f4a29`, CI `52747634546` 16/16 `success`, **CI only (Linux)**); `ObCreateObject` rejects `Descriptor != NULL` with `STATUS_NOT_IMPLEMENTED` |

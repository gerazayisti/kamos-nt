; SPDX-License-Identifier: Apache-2.0
; Copyright (c) 2026 The Kamos-NT Authors
;
; Uniprocessor kernel context switch (System V AMD64 ABI, ADR-0003 -mgeneral-regs-only).
; Owner: A05 (W2-19).
;
; void KiSwitchContext(ULONG64 *OldRsp, ULONG64 NewRsp);
;   rdi = OldRsp, rsi = NewRsp.
; Saves callee-saved GPRs (rbp, rbx, r12-r15), swaps RSP, restores the incoming thread's
; callee-saved GPRs, and returns to its saved RIP.
;
; KiThreadEntryStub sits at the top of a newly created thread's initial frame. When
; KiSwitchContext executes `ret` into it, RSP is 16-byte aligned (matching the System V ABI
; precondition before `call KiThreadTrampoline`).

extern KiThreadTrampoline
global KiSwitchContext
global KiThreadEntryStub

section .text
bits 64

KiSwitchContext:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15
    mov [rdi], rsp
    mov rsp, rsi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

KiThreadEntryStub:
    cld
    call KiThreadTrampoline
    ud2                                 ; KiThreadTrampoline is _Noreturn

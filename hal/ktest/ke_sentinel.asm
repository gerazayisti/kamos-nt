; SPDX-License-Identifier: Apache-2.0
; Copyright (c) 2026 The Kamos-NT Authors
;
; Callee-saved register sentinel loop for W2-19 scheduler preemption test (test_ke.c).
; Owner: A05.
;
; BOOLEAN KtSentinelLoop(volatile ULONG *Counter, volatile ULONG *Stop, ULONG64 Seed);
;   rdi = Counter, rsi = Stop, rdx = Seed.
; Loads distinct 64-bit sentinels into rbp, rbx, r12, r13, r14, r15, increments *Counter in a loop
; without yielding until *Stop != 0, then checks every callee-saved register matches its sentinel.
; Returns 1 if all six matched, 0 otherwise.

global KtSentinelLoop

section .text
bits 64

KtSentinelLoop:
    push rbp
    push rbx
    push r12
    push r13
    push r14
    push r15

    mov rbp, rdx
    xor rbp, 0x1111111111111111
    mov rbx, rdx
    xor rbx, 0x2222222222222222
    mov r12, rdx
    xor r12, 0x3333333333333333
    mov r13, rdx
    xor r13, 0x4444444444444444
    mov r14, rdx
    xor r14, 0x5555555555555555
    mov r15, rdx
    xor r15, 0x6666666666666666

sentinel_spin:
    lock inc dword [rdi]
    cmp dword [rsi], 0
    je sentinel_spin

    mov eax, 1
    mov r8, rdx
    xor r8, 0x1111111111111111
    cmp rbp, r8
    jne sentinel_fail
    mov r8, rdx
    xor r8, 0x2222222222222222
    cmp rbx, r8
    jne sentinel_fail
    mov r8, rdx
    xor r8, 0x3333333333333333
    cmp r12, r8
    jne sentinel_fail
    mov r8, rdx
    xor r8, 0x4444444444444444
    cmp r13, r8
    jne sentinel_fail
    mov r8, rdx
    xor r8, 0x5555555555555555
    cmp r14, r8
    jne sentinel_fail
    mov r8, rdx
    xor r8, 0x6666666666666666
    cmp r15, r8
    jne sentinel_fail
    jmp sentinel_done

sentinel_fail:
    xor eax, eax

sentinel_done:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret

; SPDX-License-Identifier: Apache-2.0
; Copyright (c) 2026 The Kamos-NT Authors
;
; Ring-3 static ELF64 test program (W3-A07 Slice 5). Owner: A07.
; Strictly GPR-only: zero x87, MMX, SSE, or AVX instructions (W3-A07 C8).
;
; Built with NASM -f elf64 -DMODE=<0..6>:
;   0: hello.elf       - CS&3, .bss zero, ping, 6-arg stack ABI, debug write, badptr, bad rax/num
;   1: userpf.elf      - deliberate ring-3 #PF at VA 0x0 (expect STATUS_ACCESS_VIOLATION)
;   2: badrip_nc.elf   - non-canonical SYSRET return RIP 0x0000800000000000 (C5)
;   3: badrip_kern.elf - kernel-range SYSRET return RIP 0xFFFFFFFF80000000 (C5)
;   4: iso_a.elf       - cross-process .data isolation at 0x140010000 (exit 0x41)
;   5: iso_b.elf       - cross-process .data isolation at 0x140010000 (exit 0x42)
;   6: badrsp.elf      - kernel, wrap-around, and unmapped user RSP for stack args (C6)

%ifndef MODE
%error "MODE must be defined (0..6)"
%endif
%if MODE < 0 || MODE > 6
%error "MODE must be in range 0..6"
%endif

bits 64
default rel

%define STATUS_SUCCESS            0x00000000
%define STATUS_NOT_IMPLEMENTED    0xC0000002
%define STATUS_ACCESS_VIOLATION   0xC0000005
%define STATUS_INVALID_PARAMETER  0xC000000D

%define PS_TEST_PING_XOR          0xCAFEBABE12345678
%define PS_PING_INPUT             0x1122334455667788
%define PS_DATA_VA                0x0000000140010000
%define PS_ISO_A_MARKER           0x1111222233334444
%define PS_ISO_B_MARKER           0xAAAABBBBCCCCDDDD
%define PS_ISO_ITERS              2000000

global _start

section .text

_start:
    sub rsp, 0x40                       ; 16-byte aligned; room for shadow space + stack args 5..6

%if MODE == 0
    ; 1. Verify CPL == 3.
    xor eax, eax
    mov ax, cs
    and eax, 3
    cmp eax, 3
    mov ecx, 0xE0000001
    jne .exit

    ; 2. Verify .bss is zero-initialized.
    cmp qword [rel g_out], 0
    mov ecx, 0xE0000002
    jne .exit

    ; 3. NtTestPing(PS_PING_INPUT, &g_out).
    mov rcx, PS_PING_INPUT
    lea rdx, [rel g_out]
    call stub_ping
    test eax, eax
    mov ecx, 0xE0000003
    jnz .exit
    mov rax, PS_PING_INPUT
    mov rdx, PS_TEST_PING_XOR
    xor rax, rdx
    cmp qword [rel g_out], rax
    mov ecx, 0xE0000003
    jne .exit

    ; 4. NtTestStackArgs(1, 2, 3, 4, 50, 600) == 660.
    ; Before call: [rsp+0x00..0x1F] is shadow space, [rsp+0x20] = arg5, [rsp+0x28] = arg6.
    ; Inside stub (after call pushes 8-byte return addr): Frame->Rsp+0x28 = arg5, +0x30 = arg6.
    mov ecx, 1
    mov edx, 2
    mov r8d, 3
    mov r9d, 4
    mov qword [rsp + 0x20], 50
    mov qword [rsp + 0x28], 600
    call stub_stack_args
    cmp eax, 660
    mov ecx, 0xE0000004
    jne .exit

    ; 5. NtDebugWrite("PS-RING3-OK\n", 12).
    lea rcx, [rel msg_ring3_ok]
    mov edx, msg_ring3_ok_len
    call stub_debug_write
    test eax, eax
    mov ecx, 0xE0000005
    jnz .exit

    ; 6. NtTestProbeRead negative cases (all <= PS_TEST_PROBE_READ_MAX = 64).
    mov rcx, 0xFFFF800000000000
    mov edx, 8
    call stub_probe_read
    cmp eax, STATUS_ACCESS_VIOLATION
    mov ecx, 0xE0000006
    jne .exit

    mov rcx, 0xFFFFFFFF80000000
    mov edx, 8
    call stub_probe_read
    cmp eax, STATUS_ACCESS_VIOLATION
    mov ecx, 0xE0000007
    jne .exit

    xor ecx, ecx
    mov edx, 8
    call stub_probe_read
    cmp eax, STATUS_ACCESS_VIOLATION
    mov ecx, 0xE0000008
    jne .exit

    mov rcx, 0x00007FFFFFFEFFF0
    mov edx, 0x20                       ; crosses PS_USER_LAST (0x7FFFFFFEFFFF)
    call stub_probe_read
    cmp eax, STATUS_ACCESS_VIOLATION
    mov ecx, 0xE0000009
    jne .exit

    mov rcx, 0x0000000150000000         ; unmapped canonical user VA
    mov edx, 8
    call stub_probe_read
    cmp eax, STATUS_ACCESS_VIOLATION
    mov ecx, 0xE000000A
    jne .exit

    ; 7. Raw syscall with nonzero upper 32 bits of rax -> STATUS_INVALID_PARAMETER.
    mov rax, 0x0000000100000001
    xor r10d, r10d
    xor edx, edx
    syscall
    cmp eax, STATUS_INVALID_PARAMETER
    mov ecx, 0xE000000B
    jne .exit

    ; 8. Raw syscall with out-of-range service number -> STATUS_NOT_IMPLEMENTED.
    mov eax, 99
    xor r10d, r10d
    xor edx, edx
    syscall
    cmp eax, STATUS_NOT_IMPLEMENTED
    mov ecx, 0xE000000C
    jne .exit

    xor ecx, ecx
.exit:
    call stub_terminate
.hang:
    jmp .hang

%elif MODE == 1
    ; Deliberate ring-3 write to VA 0x0; kernel must terminate with STATUS_ACCESS_VIOLATION.
    xor eax, eax
    mov qword [rax], 1
    mov ecx, 0xE0000011
    call stub_terminate
.hang:
    jmp .hang

%elif MODE == 2
    ; Non-canonical SYSRET return RIP; kernel C5 gate must terminate with STATUS_ACCESS_VIOLATION.
    mov rcx, 0x0000800000000000
    call stub_bad_sysret_rip
    mov ecx, 0xE0000012
    call stub_terminate
.hang:
    jmp .hang

%elif MODE == 3
    ; Kernel-range SYSRET return RIP; kernel C5 gate must terminate with STATUS_ACCESS_VIOLATION.
    mov rcx, 0xFFFFFFFF80000000
    call stub_bad_sysret_rip
    mov ecx, 0xE0000013
    call stub_terminate
.hang:
    jmp .hang

%elif MODE == 4 || MODE == 5
    ; Verify .data sits at exact VA 0x140010000 across both concurrent processes.
%if MODE == 4
    %define ISO_MARKER PS_ISO_A_MARKER
    %define ISO_EXIT   0x00000041
%else
    %define ISO_MARKER PS_ISO_B_MARKER
    %define ISO_EXIT   0x00000042
%endif
    lea r12, [rel g_marker]
    mov rax, PS_DATA_VA
    cmp r12, rax
    mov ecx, 0xE0000098
    jne .exit

    mov r13, ISO_MARKER
    xor r14d, r14d
    mov [r12 + 8], r13                  ; g_scratch = ISO_MARKER ^ 0

.iso_loop:
    cmp qword [r12], r13
    mov ecx, 0xE0000099
    jne .exit

    mov rax, r13
    xor rax, r14
    cmp qword [r12 + 8], rax
    mov ecx, 0xE0000099
    jne .exit

    ; Invoke stub_ping every 4096 iterations to exercise syscall across preemptive switches.
    test r14d, 0xFFF
    jnz .iso_no_ping
    mov rcx, r14
    lea rdx, [rel g_out]
    call stub_ping
    test eax, eax
    mov ecx, 0xE000009A
    jnz .exit
    mov rax, r14
    mov rcx, PS_TEST_PING_XOR
    xor rax, rcx
    cmp qword [rel g_out], rax
    mov ecx, 0xE000009A
    jne .exit

.iso_no_ping:
    inc r14
    mov rax, r13
    xor rax, r14
    mov [r12 + 8], rax
    cmp r14, PS_ISO_ITERS
    jb .iso_loop

    mov ecx, ISO_EXIT
.exit:
    call stub_terminate
.hang:
    jmp .hang

%elif MODE == 6
    ; Preserve valid user RSP in callee-saved rbx across raw syscalls with hostile RSP values.
    mov rbx, rsp

    mov r10d, 1
    mov edx, 2
    mov r8d, 3
    mov r9d, 4
    mov eax, 2                          ; KAMOS_SYS_TEST_STACK_ARGS (reads 16 bytes at rsp+0x28)
    mov rsp, 0xFFFF800000000000         ; kernel-range RSP
    syscall
    mov rsp, rbx
    cmp eax, STATUS_ACCESS_VIOLATION
    mov ecx, 0xE0000021
    jne .exit

    mov r10d, 1
    mov edx, 2
    mov r8d, 3
    mov r9d, 4
    mov eax, 2
    mov rsp, 0xFFFFFFFFFFFFFFF0         ; wraps on rsp + 0x28
    syscall
    mov rsp, rbx
    cmp eax, STATUS_ACCESS_VIOLATION
    mov ecx, 0xE0000022
    jne .exit

    mov r10d, 1
    mov edx, 2
    mov r8d, 3
    mov r9d, 4
    mov eax, 2
    mov rsp, 0x0000000150000000         ; unmapped user RSP
    syscall
    mov rsp, rbx
    cmp eax, STATUS_ACCESS_VIOLATION
    mov ecx, 0xE0000023
    jne .exit

    xor ecx, ecx
.exit:
    call stub_terminate
.hang:
    jmp .hang
%endif

; Exact 11-byte ADR-0006 syscall stubs:
;   4C 8B D1            mov r10, rcx
;   B8 <imm32-le>       mov eax, <service>
;   0F 05               syscall
;   C3                  ret
stub_terminate:
    db 0x4C, 0x8B, 0xD1, 0xB8
    dd 0
    db 0x0F, 0x05, 0xC3

stub_ping:
    db 0x4C, 0x8B, 0xD1, 0xB8
    dd 1
    db 0x0F, 0x05, 0xC3

stub_stack_args:
    db 0x4C, 0x8B, 0xD1, 0xB8
    dd 2
    db 0x0F, 0x05, 0xC3

stub_probe_read:
    db 0x4C, 0x8B, 0xD1, 0xB8
    dd 3
    db 0x0F, 0x05, 0xC3

stub_debug_write:
    db 0x4C, 0x8B, 0xD1, 0xB8
    dd 4
    db 0x0F, 0x05, 0xC3

stub_bad_sysret_rip:
    db 0x4C, 0x8B, 0xD1, 0xB8
    dd 5
    db 0x0F, 0x05, 0xC3

%if MODE == 0
section .rodata
msg_ring3_ok: db "PS-RING3-OK", 10
msg_ring3_ok_len equ $ - msg_ring3_ok
%endif

section .data
align 8
g_marker:
%if MODE == 4
    dq PS_ISO_A_MARKER
    dq 0                                ; g_scratch at 0x140010008
%elif MODE == 5
    dq PS_ISO_B_MARKER
    dq 0                                ; g_scratch at 0x140010008
%else
    ; Keep .data non-empty in every mode so ld never emits a zero-sized PT_LOAD segment.
    dq MODE
%endif

section .bss
align 8
g_out:
    resq 1

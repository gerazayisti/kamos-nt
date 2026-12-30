; SPDX-License-Identifier: Apache-2.0
; Copyright (c) 2026 The Kamos-NT Authors
;
; x86_64 SYSCALL/SYSRET entry stub and initial ring-3 entry helper (W3-A07 Slice 4).
; Owner: A07.
;
; Matches KTRAP_FRAME (hal/halp.h, 176 bytes, verified by static asserts in ps_kernel.h):
;   R15=0, R14=8, R13=16, R12=24, R11=32, R10=40, R9=48, R8=56,
;   Rbp=64, Rdi=72, Rsi=80, Rdx=88, Rcx=96, Rbx=104, Rax=112,
;   Vector=120, ErrorCode=128, Rip=136, Cs=144, Rflags=152, Rsp=160, Ss=168.
; Matches KCPU_SYSCALL_DATA (hal/halp.h):
;   +0 KernelSyscallRsp, +8 UserRspScratch, +16 CurrentKThread.
;
; On entry to KiSyscallEntry:
;   CS=0x08, SS=0x10 (STAR[47:32]), RFLAGS masked by IA32_FMASK=0x44700 (IF=TF=DF=NT=AC=0),
;   RCX=user return RIP, R11=user RFLAGS, RAX=service number, R10/RDX/R8/R9=args 1..4,
;   RSP=user RSP, GS.base=0 (user), IA32_KERNEL_GS_BASE=&KiCpuSyscallData.
;
; KiSyscallDispatch returns eax == 0 for fast sysretq return or eax != 0 for iretq fallback.
; Non-canonical or out-of-range Frame->Rip is rejected and terminated inside KiSyscallDispatch
; before returning here (ADR-0006 amendment 2026-12-30, W3-A07 C5).

extern KiSyscallDispatch
global KiSyscallEntry
global PspEnterUserMode

section .text
bits 64

KiSyscallEntry:
    swapgs
    mov [gs:8], rsp                     ; save user RSP into UserRspScratch (IF=0)
    mov rsp, [gs:0]                     ; load current thread's KernelSyscallRsp (16-byte aligned)
    push qword 0x23                     ; Ss (KI_SELECTOR_UDATA | KI_RPL_USER)
    push qword [gs:8]                   ; Rsp (saved user RSP)
    push r11                            ; Rflags (user RFLAGS saved by syscall)
    push qword 0x2B                     ; Cs (KI_SELECTOR_UCODE64 | KI_RPL_USER)
    push rcx                            ; Rip (user return RIP saved by syscall)
    push qword 0                        ; ErrorCode
    push qword 0                        ; Vector
    push rax                            ; Rax
    push rbx                            ; Rbx
    push rcx                            ; Rcx
    push rdx                            ; Rdx
    push rsi                            ; Rsi
    push rdi                            ; Rdi
    push rbp                            ; Rbp
    push r8                             ; R8
    push r9                             ; R9
    push r10                            ; R10
    push r11                            ; R11
    push r12                            ; R12
    push r13                            ; R13
    push r14                            ; R14
    push r15                            ; R15 (frame size = 176, RSP % 16 == 0)
    cld
    mov rdi, rsp                        ; arg1: KTRAP_FRAME *Frame
    sti                                 ; run syscall dispatch at PASSIVE_LEVEL with IF=1
    call KiSyscallDispatch
    cli                                 ; keep IF=0 across register scrub, RSP swap, and swapgs
    test eax, eax
    jnz .iret_return

    ; Fast path (sysretq): restore callee-saved regs, RAX, RCX=Rip, R11=Rflags; scrub others.
    mov r15, [rsp + 0]
    mov r14, [rsp + 8]
    mov r13, [rsp + 16]
    mov r12, [rsp + 24]
    mov r11, [rsp + 152]                ; sanitized Frame->Rflags
    mov rbp, [rsp + 64]
    mov rcx, [rsp + 136]                ; validated canonical user Frame->Rip
    mov rbx, [rsp + 104]
    mov rax, [rsp + 112]                ; NTSTATUS return value
    xor edx, edx
    xor esi, esi
    xor edi, edi
    xor r8d, r8d
    xor r9d, r9d
    xor r10d, r10d
    mov rsp, [rsp + 160]                ; restore user RSP last
    swapgs
    o64 sysret

.iret_return:
    ; Fallback path (iretq): valid canonical user Frame->Rip only; scrub all non-preserved GPRs.
    mov r15, [rsp + 0]
    mov r14, [rsp + 8]
    mov r13, [rsp + 16]
    mov r12, [rsp + 24]
    mov rbp, [rsp + 64]
    mov rbx, [rsp + 104]
    mov rax, [rsp + 112]
    xor r11d, r11d
    xor r10d, r10d
    xor r9d, r9d
    xor r8d, r8d
    xor edi, edi
    xor esi, esi
    xor edx, edx
    xor ecx, ecx
    add rsp, 136                        ; point RSP to Rip, Cs, Rflags, Rsp, Ss
    swapgs
    iretq

; _Noreturn void PspEnterUserMode(ULONG64 UserRip /*rdi*/, ULONG64 UserRsp /*rsi*/);
PspEnterUserMode:
    cli
    push qword 0x23                     ; SS (KI_SELECTOR_UDATA | KI_RPL_USER)
    push rsi                            ; RSP (user stack top)
    push qword 0x202                    ; RFLAGS (IF=1, reserved bit 1=1)
    push qword 0x2B                     ; CS (KI_SELECTOR_UCODE64 | KI_RPL_USER)
    push rdi                            ; RIP (validated user entry point)
    xor eax, eax
    xor ebx, ebx
    xor ecx, ecx
    xor edx, edx
    xor esi, esi
    xor edi, edi
    xor ebp, ebp
    xor r8d, r8d
    xor r9d, r9d
    xor r10d, r10d
    xor r11d, r11d
    xor r12d, r12d
    xor r13d, r13d
    xor r14d, r14d
    xor r15d, r15d
    swapgs
    iretq

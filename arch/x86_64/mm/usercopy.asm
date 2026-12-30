; SPDX-License-Identifier: Apache-2.0
; Copyright (c) 2026 The Kamos-NT Authors
;
; Fault-recoverable byte copy for MmCopyFromUser / MmCopyToUser (ADR-0013, W2-16). Owner: A04.
; Every potentially faulting load/store has an exact two-qword {FaultRip, ResumeRip} entry in
; .kfixup. Brackets the loop with stac/clac only when UseSmap != 0 (CPUs without SMAP such as
; qemu64 raise #UD on stac/clac). Always clears AC on both normal exit and fault resume.
;
; System V AMD64 ABI:
;   BOOLEAN MiUserCopyRaw(void *Dst, const void *Src, SIZE_T Length, BOOLEAN UseSmap)
;   rdi = Dst, rsi = Src, rdx = Length, ecx = UseSmap (low byte)
;   returns 1 on success, 0 if a #PF hit a labelled load/store.

section .text
bits 64

global MiUserCopyRaw
global MiUserCopySmapLoad, MiUserCopySmapStore
global MiUserCopyNoSmapLoad, MiUserCopyNoSmapStore

MiUserCopyRaw:
    test rdx, rdx
    jz usercopy_ok
    test cl, cl
    jz usercopy_loop_nosmap
    stac
usercopy_loop_smap:
MiUserCopySmapLoad:
    mov al, [rsi]
MiUserCopySmapStore:
    mov [rdi], al
    inc rsi
    inc rdi
    dec rdx
    jnz usercopy_loop_smap
    clac
    jmp usercopy_ok
usercopy_smap_fault:
    clac
    xor eax, eax
    ret
usercopy_loop_nosmap:
MiUserCopyNoSmapLoad:
    mov al, [rsi]
MiUserCopyNoSmapStore:
    mov [rdi], al
    inc rsi
    inc rdi
    dec rdx
    jnz usercopy_loop_nosmap
usercopy_ok:
    mov eax, 1
    ret
usercopy_nosmap_fault:
    xor eax, eax
    ret

section .kfixup progbits alloc noexec nowrite align=8
    dq MiUserCopySmapLoad, usercopy_smap_fault
    dq MiUserCopySmapStore, usercopy_smap_fault
    dq MiUserCopyNoSmapLoad, usercopy_nosmap_fault
    dq MiUserCopyNoSmapStore, usercopy_nosmap_fault

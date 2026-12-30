/* SPDX-License-Identifier: Apache-2.0 */
/* Copyright (c) 2026 The Kamos-NT Authors */
/*
 * Linker script for ring-3 static ELF64 test images (W3-A07 Slice 5).
 * Owner: A07.
 *
 * Strict W^X, page-separated PT_LOAD segments only (PF_R|PF_X and PF_R|PF_W).
 * Virtual base 0x140000000 matches ADR-0011 and stays disjoint from the user
 * stack at 0x7FFFF0000000..0x7FFFF0005000. .data is fixed at 0x140010000 so
 * ps lifecycle verifies per-process isolation at an identical virtual address.
 */
OUTPUT_FORMAT("elf64-x86-64")
OUTPUT_ARCH(i386:x86-64)
ENTRY(_start)

PHDRS
{
    text PT_LOAD FLAGS(5); /* PF_R | PF_X */
    data PT_LOAD FLAGS(6); /* PF_R | PF_W */
}

SECTIONS
{
    . = 0x140000000;
    .text : ALIGN(0x1000) {
        *(.text .text.*)
        *(.rodata .rodata.*)
    } :text
    ASSERT(. <= 0x140010000, ".text/.rodata overlaps .data at 0x140010000")

    . = 0x140010000;
    .data : ALIGN(0x1000) {
        *(.data .data.*)
    } :data
    ASSERT(ADDR(.data) == 0x140010000, ".data must reside at 0x140010000")

    .bss : ALIGN(0x1000) {
        *(.bss .bss.*)
        *(COMMON)
    } :data

    /DISCARD/ : {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}

#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 The Kamos-NT Authors
#
# W2-O10: verify the KAMOS_KTEST timer-EOI seam switch on unstripped kernel images
# (docs/testing/oracles-wave2.md#w2-o10-timer-eoi-test-switch). Owner: A02.
# Usage: tools/ci/check-w2-o10.sh [--selftest]
set -euo pipefail

cd "$(dirname "$0")/../.."

CROSS="${CROSS:-${HOME}/opt/cross/bin/x86_64-elf-}"
NM="${NM:-${CROSS}nm}"

count_exact_symbol() {
    local nm_output="$1"
    local symbol="$2"
    awk -v s="$symbol" '$3 == s { c++ } END { print c + 0 }' <<<"$nm_output"
}

check_image() {
    local img="$1"
    local expect_seam="$2"
    local nm_out mm_cnt pml4_cnt seam_cnt

    if [ ! -f "$img" ]; then
        echo "FAIL  $img: missing"
        return 1
    fi
    nm_out="$("$NM" --defined-only "$img")"
    mm_cnt="$(count_exact_symbol "$nm_out" "MmInitializeKernel")"
    pml4_cnt="$(count_exact_symbol "$nm_out" "KiPml4")"
    seam_cnt="$(count_exact_symbol "$nm_out" "HalpTestHoldTimerEoi")"

    echo "w2-o10: $img: MmInitializeKernel=$mm_cnt KiPml4=$pml4_cnt HalpTestHoldTimerEoi=$seam_cnt"
    if [ "$mm_cnt" -ne 1 ] || [ "$pml4_cnt" -ne 1 ] || [ "$seam_cnt" -ne "$expect_seam" ]; then
        echo "FAIL  $img: expected MmInitializeKernel=1 KiPml4=1 HalpTestHoldTimerEoi=$expect_seam"
        return 1
    fi
}

if [ "${1:-}" = "--selftest" ]; then
    sample_on=$'ffffffff8010a6c5 T MmInitializeKernel\nffffffff80114000 B KiPml4\nffffffff801267c0 B HalpTestHoldTimerEoi\nffffffff801267d0 B HalpTestHoldTimerEoiSuffix\n'
    sample_off=$'ffffffff8010aee0 T MmInitializeKernel\nffffffff80115000 B KiPml4\nffffffff801267d0 B HalpTestHoldTimerEoiSuffix\n'
    [ "$(count_exact_symbol "$sample_on" "MmInitializeKernel")" -eq 1 ] || { echo "FAIL  selftest MmInitializeKernel on"; exit 1; }
    [ "$(count_exact_symbol "$sample_on" "KiPml4")" -eq 1 ] || { echo "FAIL  selftest KiPml4 on"; exit 1; }
    [ "$(count_exact_symbol "$sample_on" "HalpTestHoldTimerEoi")" -eq 1 ] || { echo "FAIL  selftest exact match rejected substring"; exit 1; }
    [ "$(count_exact_symbol "$sample_off" "HalpTestHoldTimerEoi")" -eq 0 ] || { echo "FAIL  selftest HalpTestHoldTimerEoi off"; exit 1; }
    echo "check-w2-o10 selftest: PASS"
    exit 0
fi

echo "== W2-O10: build debug, release, and no-seam control (CROSS=$CROSS, NM=$NM)"
make KAMOS_DEBUG=1 CROSS="$CROSS" all
make KAMOS_DEBUG=0 CROSS="$CROSS" all
make BUILD=build/no-seam KAMOS_DEBUG=0 KAMOS_KTEST=0 CROSS="$CROSS" all

check_image build/debug/kernel.elf 1
check_image build/release/kernel.elf 1
check_image build/no-seam/kernel.elf 0

echo "check-w2-o10: PASS"

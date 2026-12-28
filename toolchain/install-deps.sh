#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 The Kamos-NT Authors
#
# Host packages for Ubuntu 24.04 (native or WSL2). Owner: A02. Annex A.1.
# A slow Ubuntu mirror must fail a request and retry, not sit until the CI job
# timeout. Three attempts cover a transient stall; a persistent outage still fails.
set -euo pipefail

apt_get() {
    sudo apt-get \
        -o Acquire::Retries=5 \
        -o Acquire::http::Timeout=30 \
        -o Acquire::https::Timeout=30 \
        "$@"
}

attempt=1
while true; do
    if apt_get update && apt_get install -y \
        build-essential bison flex libgmp3-dev libmpc-dev libmpfr-dev texinfo curl xz-utils \
        nasm qemu-system-x86 ovmf xorriso mtools grub-pc-bin grub-common gdb git cmake python3 \
        clang libclang-rt-18-dev lld llvm clang-format clang-tidy cppcheck gcc-mingw-w64-x86-64
    then
        exit 0
    fi
    if [ "$attempt" -ge 3 ]; then
        echo "install-deps: apt failed after ${attempt} attempts" >&2
        exit 1
    fi
    echo "install-deps: apt attempt ${attempt} failed, retrying" >&2
    attempt=$((attempt + 1))
    sleep 10
done

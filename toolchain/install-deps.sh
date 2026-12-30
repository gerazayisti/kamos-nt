#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 The Kamos-NT Authors
#
# Host packages for Ubuntu 24.04 (native or WSL2). Owner: A02. Annex A.1.
# Acquire timeouts fire only when a transfer goes idle. A mirror that still
# sends bytes can occupy the whole CI job. On GitHub Actions, bound each apt
# attempt and, after a stall, retry from archive.ubuntu.com. A developer
# machine keeps the unbounded install: a slow home link can need longer.
set -euo pipefail

packages=(
    build-essential bison flex libgmp3-dev libmpc-dev libmpfr-dev texinfo curl xz-utils
    nasm qemu-system-x86 ovmf xorriso mtools grub-pc-bin grub-common gdb git cmake python3
    clang libclang-rt-18-dev lld llvm clang-format clang-tidy cppcheck gcc-mingw-w64-x86-64
)

apt_limit=0
update_limit=0
if [ "${GITHUB_ACTIONS:-}" = "true" ]; then
    apt_limit="${KAMOS_APT_TIMEOUT:-180}"
    update_limit=90
    if [ "$apt_limit" -lt "$update_limit" ]; then
        update_limit="$apt_limit"
    fi
    apt_opts=(
        -o Acquire::Retries=3
        -o Acquire::http::Timeout=15
        -o Acquire::https::Timeout=15
        -o DPkg::Lock::Timeout=60
    )
else
    apt_opts=(
        -o Acquire::Retries=5
        -o Acquire::http::Timeout=30
        -o Acquire::https::Timeout=30
        -o DPkg::Lock::Timeout=60
    )
fi

run_apt() {
    local limit="$1"
    shift
    if [ "$limit" -gt 0 ]; then
        sudo timeout --signal=TERM --kill-after=20 "$limit" \
            apt-get "${apt_opts[@]}" "$@"
    else
        sudo apt-get "${apt_opts[@]}" "$@"
    fi
}

rewrite_mirror() {
    local from="$1" to="$2" f changed=0
    local from_re="${from//./\\.}"
    for f in /etc/apt/apt-mirrors.txt /etc/apt/sources.list \
        /etc/apt/sources.list.d/*.list /etc/apt/sources.list.d/*.sources
    do
        [ -f "$f" ] || continue
        if grep -qF "$from" "$f"; then
            echo "install-deps: switching mirror in ${f} (${from} -> ${to})" >&2
            sudo sed -i "s|${from_re}|${to}|g" "$f"
            changed=1
        fi
    done
    if [ "$changed" -eq 0 ]; then
        echo "install-deps: no apt sources matched ${from}" >&2
    fi
}

recover_apt() {
    sudo dpkg --configure -a >/dev/null 2>&1 || true
}

# Keep downloaded .deb archives across retries so attempt 2 only fetches missing packages.
attempt=1
while true; do
    rc=0
    if run_apt "$update_limit" update; then
        run_apt "$apt_limit" install -y "${packages[@]}" || rc=$?
    else
        rc=$?
    fi
    if [ "$rc" -eq 0 ]; then
        exit 0
    fi
    recover_apt
    if [ "$attempt" -ge 3 ]; then
        echo "install-deps: apt failed after ${attempt} attempts (last exit ${rc})" >&2
        exit 1
    fi
    echo "install-deps: apt attempt ${attempt} failed (exit ${rc}), retrying" >&2
    if [ "${GITHUB_ACTIONS:-}" = "true" ] && [ "$attempt" -eq 1 ]; then
        rewrite_mirror "azure.archive.ubuntu.com" "archive.ubuntu.com"
    fi
    attempt=$((attempt + 1))
    sleep 10
done

#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 The Kamos-NT Authors
#
# Every "uses:" in .github/workflows/ must name a full 40-hex commit SHA (threat model B6),
# and repeated uses of the same action must share the exact same SHA across workflows.
# Local actions (./path) are allowed. Owner: A02.
# Usage: tools/ci/check-pins.sh [--selftest]
set -uo pipefail

cd "$(dirname "$0")/../.."
check() { # file...: print the offending lines, return 1 if any
    local LC_ALL=C bad=0 line loc spec action sha
    local -A seen_sha=() seen_loc=()
    while IFS= read -r line; do
        if [[ ! "$line" =~ ^([^:]*:[0-9]+):[[:space:]]*-?[[:space:]]*uses:[[:space:]]*([^[:space:]#]+) ]]; then
            echo "not pinned: $line"; bad=1; continue
        fi
        loc="${BASH_REMATCH[1]}"
        spec="${BASH_REMATCH[2]}"
        case "$spec" in ./*) continue ;; esac
        if [[ ! "$spec" =~ ^[^@]+@[0-9a-f]{40}$ ]]; then
            echo "not pinned: $line"; bad=1; continue
        fi
        action="${spec%%@*}"
        sha="${spec##*@}"
        if [ -z "${seen_sha["$action"]+x}" ]; then
            seen_sha["$action"]="$sha"
            seen_loc["$action"]="$loc"
        elif [ "${seen_sha["$action"]}" != "$sha" ]; then
            echo "inconsistent pin for $action: ${seen_loc["$action"]} uses ${seen_sha["$action"]}, but $loc uses $sha"
            bad=1
        fi
    done < <(grep -nE '^[[:space:]]*-?[[:space:]]*uses:' "$@" /dev/null)
    return $bad
}

if [ "${1:-}" = "--selftest" ]; then
    tmpdir=$(mktemp -d); trap 'rm -rf "$tmpdir"' EXIT
    sha_a=11d5960a326750d5838078e36cf38b85af677262
    sha_b=ea165f8d65b6e75b540449e92b4886f43607fa02
    # (a) tag-pinned line rejected
    printf '      - uses: actions/checkout@v4\n' >"$tmpdir/a.yml"
    check "$tmpdir/a.yml" >/dev/null && { echo "FAIL  a tag-pinned line was accepted"; exit 1; }
    # (b) SHA-pinned line accepted
    printf '      - uses: actions/checkout@%s # v4.4.0\n' "$sha_a" >"$tmpdir/a.yml"
    check "$tmpdir/a.yml" >/dev/null || { echo "FAIL  a SHA-pinned line was rejected"; exit 1; }
    # (c) two workflow files pinning the same action to different SHAs rejected
    printf '      - uses: actions/checkout@%s # other\n' "$sha_b" >"$tmpdir/b.yml"
    if out=$(check "$tmpdir/a.yml" "$tmpdir/b.yml"); then
        echo "FAIL  same action pinned to different SHAs was accepted"; exit 1
    fi
    for needle in "$tmpdir/a.yml:1" "$tmpdir/b.yml:1" "$sha_a" "$sha_b" "actions/checkout"; do
        grep -qF -- "$needle" <<<"$out" || { echo "FAIL  mismatch diagnostic missing $needle: $out"; exit 1; }
    done
    # (d) two workflow files pinning the same action to the same SHA accepted
    printf '      - uses: actions/checkout@%s # v4.4.0\n' "$sha_a" >"$tmpdir/b.yml"
    check "$tmpdir/a.yml" "$tmpdir/b.yml" >/dev/null || { echo "FAIL  same action pinned to the same SHA was rejected"; exit 1; }
    # (e) different actions with different SHAs accepted
    printf '      - uses: actions/upload-artifact@%s # v4.6.2\n' "$sha_b" >"$tmpdir/b.yml"
    check "$tmpdir/a.yml" "$tmpdir/b.yml" >/dev/null || { echo "FAIL  different actions with different SHAs were rejected"; exit 1; }
    echo "check-pins selftest: PASS"; exit 0
fi

check .github/workflows/*.yml && echo "check-pins: PASS ($(grep -hcE '^[[:space:]]*-?[[:space:]]*uses:' .github/workflows/*.yml | awk '{s+=$1} END {print s+0}') uses, all pinned)"

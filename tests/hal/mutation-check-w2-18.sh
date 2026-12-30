#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 The Kamos-NT Authors
#
# Mutation check for W2-18 (low identity map retirement) matching
# docs/coordination/methodology/W2-A04-retire-idmap-review.md condition C8.
# Owner: A10.
# Each mutation breaks one rule in a private copy of the repository; at least one targeted QEMU
# scenario must then fail. A mutation that survives is reported as SURVIVED and the script exits 1.
#
# Usage:
#   tests/hal/mutation-check-w2-18.sh --dry-run [name-substring]
#   tests/hal/mutation-check-w2-18.sh [debug|release] [qemu64|max] [name-substring]
set -u

root=$(cd "$(dirname "$0")/../.." && pwd)
dry_run=0
if [ "${1:-}" = "--dry-run" ]; then
  dry_run=1
  shift
  profile="debug"
  cpu="qemu64"
  filter="${1:-}"
else
  profile="${1:-debug}"
  cpu="${2:-qemu64}"
  filter="${3:-}"
fi

case "$profile" in
  debug) kdebug=1 ;;
  release) kdebug=0 ;;
  *) echo "usage: $0 [--dry-run [filter]] | [debug|release] [qemu64|max] [filter]" >&2; exit 2 ;;
esac
case "$cpu" in
  qemu64 | max) ;;
  *) echo "cpu must be qemu64 or max, got '$cpu'" >&2; exit 2 ;;
esac

CROSS="${CROSS:-$HOME/opt/cross/bin/x86_64-elf-}"
if [ "$dry_run" -eq 0 ]; then
  if ! command -v "${CROSS}gcc" >/dev/null 2>&1 || ! command -v qemu-system-x86_64 >/dev/null 2>&1; then
    echo "mutation-check-w2-18: missing ${CROSS}gcc or qemu-system-x86_64 (use --dry-run to validate regexes only)" >&2
    exit 2
  fi
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# name|file|space-separated scenarios|perl expression
mutations=(
  "skip pml4[0] clear|ntoskrnl/mm/mm_init.c|all idmap-removed|s/pml4\\[0\\] = 0;/\\/* mutated: skip pml4[0] clear *\\//"
  "omit HalpSetVgaBase|ntoskrnl/mm/mm_init.c|idmap-removed|s/HalpSetVgaBase\\(\\(volatile uint16_t \\*\\)\\(uintptr_t\\)MI_DEVICE_BASE\\);/\\/* mutated: omit HalpSetVgaBase *\\//"
)

survived=0
ran=0
for m in "${mutations[@]}"; do
  IFS='|' read -r name file scenarios expr <<<"$m"
  case "$name" in *"$filter"*) ;; *) continue ;; esac
  ran=$((ran + 1))

  rm -rf "$work/src" "$work"/run-*.log
  mkdir -p "$work/src"
  cp -r "$root/Makefile" "$root/boot" "$root/arch" "$root/hal" "$root/ntoskrnl" \
    "$root/sdk" "$root/tests" "$root/tools" "$work/src/"

  before=$(md5sum "$work/src/$file" | cut -d' ' -f1)
  perl -0pi -e "$expr" "$work/src/$file"
  after=$(md5sum "$work/src/$file" | cut -d' ' -f1)
  if [ "$before" = "$after" ]; then
    echo "MUTATION-NOT-APPLIED  $name ($file)"
    survived=1
    continue
  fi
  if [ "$dry_run" -eq 1 ]; then
    echo "DRY-RUN-OK  $name ($file -> $scenarios)"
    diff -u "$root/$file" "$work/src/$file" || true
    continue
  fi

  echo "=== MUTATION: $name (profile=$profile, cpu=$cpu, scenarios=$scenarios) ==="
  if ! make -C "$work/src" KAMOS_DEBUG="$kdebug" CROSS="$CROSS" iso >"$work/build.log" 2>&1; then
    echo "BUILD-ERROR  $name (see $work/build.log)"
    tail -n 20 "$work/build.log"
    survived=1
    continue
  fi

  read -r -a target_scenarios <<<"$scenarios"
  killers=()
  passed=()
  for s in "${target_scenarios[@]}"; do
    if "$work/src/tests/hal/run-scenarios.sh" "$profile" "$cpu" "$s" >"$work/run-$s.log" 2>&1; then
      passed+=("$s")
      echo "  scenario '$s': PASS (not caught)"
    else
      killers+=("$s")
      echo "  scenario '$s': FAIL (caught)"
      tail -n 5 "$work/run-$s.log"
    fi
  done

  if [ "${#killers[@]}" -gt 0 ]; then
    echo "KILLED    $name  by: ${killers[*]}"
    if [ "${#passed[@]}" -gt 0 ]; then
      echo "  note: scenario(s) still passed: ${passed[*]}"
    fi
  else
    echo "SURVIVED  $name (scenario(s) still passed: ${passed[*]})"
    survived=1
  fi
done

if [ "$ran" -eq 0 ]; then
  echo "mutation-check-w2-18: no mutation matched filter '$filter'" >&2
  exit 2
fi
if [ "$dry_run" -eq 1 ]; then
  [ "$survived" -eq 0 ] && echo "mutation-check-w2-18 --dry-run: PASS ($ran mutations matched)" || echo "mutation-check-w2-18 --dry-run: FAIL"
else
  [ "$survived" -eq 0 ] && echo "mutation-check-w2-18 ($profile, $cpu): ALL $ran KILLED" || echo "mutation-check-w2-18 ($profile, $cpu): SURVIVORS DETECTED"
fi
exit "$survived"

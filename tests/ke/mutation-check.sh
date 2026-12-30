#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 The Kamos-NT Authors
#
# Mutation check for W2-19 (ntoskrnl/ke) matching W2-A05-scheduler-review.md condition C7.
# Owner: A10.
# Each mutation breaks one rule in a private copy of the repository; the targeted QEMU scenario
# must then fail. A mutation that survives is reported as SURVIVED and the script exits 1.
#
# Usage:
#   tests/ke/mutation-check.sh --dry-run [name-substring]
#   tests/ke/mutation-check.sh [debug|release] [qemu64|max] [name-substring]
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
    echo "mutation-check: missing ${CROSS}gcc or qemu-system-x86_64 (use --dry-run to validate regexes only)" >&2
    exit 2
  fi
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# name|file|scenario|perl expression
mutations=(
  "remove DPC drain cap|ntoskrnl/ke/ke_dpc.c|all|s/while \\(drained < KE_DPC_DRAIN_LIMIT && !KiListEmpty\\(&KiDpcList\\)\\)/while (!KiListEmpty(\\&KiDpcList))/"
  "global shared Held[]/Depth|ntoskrnl/ke/ke_lock.c|all|s/KTHREAD \\*self = KeGetCurrentThread\\(\\);/KTHREAD *self = \\&KiThread0;/g"
  "skip deferred stack reap|ntoskrnl/ke/ke_sched.c|lifecycle-10k|s/MmDeleteKernelStack\\(top, size\\);/(void)top; (void)size;/"
  "disable wrong-owner mutex stop|ntoskrnl/ke/ke_wait.c|mutex-wrong-owner|s/ASSERT\\(Mutex->Owner == self\\);/\\/* mutated *\\//; s/if \\(Mutex->Owner != self\\)/if (0)/"
)

survived=0
ran=0
for m in "${mutations[@]}"; do
  IFS='|' read -r name file scenario expr <<<"$m"
  case "$name" in *"$filter"*) ;; *) continue ;; esac
  ran=$((ran + 1))

  rm -rf "$work/src"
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
    echo "DRY-RUN-OK  $name ($file -> $scenario)"
    diff -u "$root/$file" "$work/src/$file" || true
    continue
  fi

  echo "=== MUTATION: $name (profile=$profile, cpu=$cpu, scenario=$scenario) ==="
  if ! make -C "$work/src" KAMOS_DEBUG="$kdebug" CROSS="$CROSS" iso >"$work/build.log" 2>&1; then
    echo "BUILD-ERROR  $name (see $work/build.log)"
    tail -n 20 "$work/build.log"
    survived=1
    continue
  fi
  if "$work/src/tests/hal/run-scenarios.sh" "$profile" "$cpu" "$scenario" >"$work/run.log" 2>&1; then
    echo "SURVIVED  $name (scenario '$scenario' still passed)"
    survived=1
  else
    echo "KILLED    $name  by: $scenario"
    tail -n 5 "$work/run.log"
  fi
done

if [ "$ran" -eq 0 ]; then
  echo "mutation-check: no mutation matched filter '$filter'" >&2
  exit 2
fi
if [ "$dry_run" -eq 1 ]; then
  [ "$survived" -eq 0 ] && echo "mutation-check --dry-run: PASS ($ran mutations matched)" || echo "mutation-check --dry-run: FAIL"
else
  [ "$survived" -eq 0 ] && echo "mutation-check ($profile, $cpu): ALL $ran KILLED" || echo "mutation-check ($profile, $cpu): SURVIVORS DETECTED"
fi
exit "$survived"

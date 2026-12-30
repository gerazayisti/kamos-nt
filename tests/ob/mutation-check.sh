#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 The Kamos-NT Authors
#
# Mutation check for W3-A06 (ntoskrnl/ob) matching
# docs/coordination/methodology/W3-A06-objects-review.md condition C8.
# Owner: A10.
# Each mutation breaks one rule in a private copy of the sources; tests/ob/host/test_ob.c (built
# with ASan/UBSan and judged via tests/framework/ktest-run.py) must then fail. A mutation that
# survives, fails to apply, or fails to build causes exit 1.
#
# Usage:
#   tests/ob/mutation-check.sh --dry-run [name-substring]
#   tests/ob/mutation-check.sh [name-substring]
set -u

root=$(cd "$(dirname "$0")/../.." && pwd)
dry_run=0
if [ "${1:-}" = "--dry-run" ]; then
  dry_run=1
  shift
fi
filter="${1:-}"
if [ "$#" -gt 1 ]; then
  echo "usage: $0 [--dry-run] [name-substring]" >&2
  exit 2
fi

cc="${HOSTCC:-gcc}"
if [ "$dry_run" -eq 0 ]; then
  if ! command -v "$cc" >/dev/null 2>&1 || ! command -v python3 >/dev/null 2>&1; then
    echo "mutation-check: missing $cc or python3 (use --dry-run to validate regexes only)" >&2
    exit 2
  fi
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

san="-fsanitize=address,undefined -fno-sanitize-recover=all"
cflags="-std=c11 -Wall -Wextra -Werror -g -O1 -fno-omit-frame-pointer $san -Itests/framework/include -Isdk/include"
export ASAN_OPTIONS=detect_leaks=0:exitcode=99 UBSAN_OPTIONS=halt_on_error=1:exitcode=98

# name|file|perl expression
# Note: mutation 3 targets ObiLockTwoTables, the shared helper called by ObiDuplicateHandle.
mutations=(
  'remove generation check|ntoskrnl/ob/ob_handle.c|s/\b(slot|srcSlot)->Gen != (gen|srcGen)/$2 == 0u/g'
  'remove DesiredAccess check|ntoskrnl/ob/ob_handle.c|s/if \(\(DesiredAccess & ~slot->GrantedAccess\) != 0u\)/if (0 && (DesiredAccess & ~slot->GrantedAccess) != 0u)/'
  'skip ascending address order in ObiDuplicateHandle|ntoskrnl/ob/ob_handle.c|s/else if \(\(ULONG_PTR\)A < \(ULONG_PTR\)B\)/else if (1 || (ULONG_PTR)A < (ULONG_PTR)B)/'
  'invoke DeleteProcedure at DISPATCH_LEVEL|ntoskrnl/ob/ob_object.c|s/if \(irql == PASSIVE_LEVEL\)\s*\{\s*ObiDestroyObject\(hdr\);\s*return;\s*\}/if (1) { if (hdr->Type->DeleteProcedure != NULL) { hdr->Type->DeleteProcedure((void *)(hdr + 1)); } hdr->Magic = 0u; hdr->Type = NULL; ObiStatAdd(&ObiStats.LiveObjects, -1); ops->Free(hdr, OB_TAG_HEADER); return; }/s'
  'remove ValidAccessMask check in ObiInsertHandle|ntoskrnl/ob/ob_handle.c|s/if \(\(GrantedAccess & ~hdr->Type->ValidAccessMask\) != 0u\)/if (0 && (GrantedAccess & ~hdr->Type->ValidAccessMask) != 0u)/'
)

prepare_src() {
  rm -rf "$work/src"
  mkdir -p "$work/src"
  cp -r "$root/ntoskrnl" "$root/sdk" "$root/tests" "$work/src/"
}

run_test_ob() {
  local out="$work/t_ob"
  local -a srcs=() man=()
  local line rc code verdict_rc san_hit

  while IFS= read -r line; do
    [ -n "$line" ] && srcs+=("$line")
  done <"$work/src/tests/ob/host/test_ob.srcs"

  # shellcheck disable=SC2086
  if ! (cd "$work/src" && "$cc" $cflags -o "$out" "tests/ob/host/test_ob.c" "${srcs[@]}" >"$work/cc.log" 2>&1); then
    return 10
  fi

  "$out" >"$work/run.log" 2>"$work/run.err"
  rc=$?
  code=33
  [ "$rc" -ne 0 ] && code=35
  [ -f "$work/src/tests/ob/host/test_ob.manifest" ] && man=(--manifest "$work/src/tests/ob/host/test_ob.manifest")
  python3 "$work/src/tests/framework/ktest-run.py" parse "$work/run.log" --exit "$code" "${man[@]}" >"$work/verdict.log" 2>&1
  verdict_rc=$?
  san_hit=0
  if grep -qE 'Sanitizer|runtime error' "$work/run.err" || [ "$rc" -ge 90 ]; then
    san_hit=1
  fi

  LAST_RC=$rc
  LAST_VERDICT_RC=$verdict_rc
  LAST_SAN_HIT=$san_hit
  if [ "$rc" -eq 0 ] && [ "$verdict_rc" -eq 0 ] && [ "$san_hit" -eq 0 ]; then
    return 0
  fi
  return 1
}

if [ "$dry_run" -eq 0 ]; then
  prepare_src
  run_test_ob
  base_rc=$?
  if [ "$base_rc" -eq 10 ]; then
    echo "BASELINE-BUILD-ERROR (see below)" >&2
    tail -n 20 "$work/cc.log" >&2
    exit 1
  elif [ "$base_rc" -ne 0 ]; then
    echo "BASELINE-FAIL (rc=$LAST_RC, verdict_rc=$LAST_VERDICT_RC, san_hit=$LAST_SAN_HIT)" >&2
    cat "$work/verdict.log" >&2
    head -n 20 "$work/run.err" >&2
    exit 1
  fi
  echo "BASELINE  PASS  ($(tail -n 1 "$work/run.log"))"
fi

survived=0
ran=0
killed=0
for m in "${mutations[@]}"; do
  IFS='|' read -r name file expr <<<"$m"
  case "$name" in *"$filter"*) ;; *) continue ;; esac
  ran=$((ran + 1))

  prepare_src
  before=$(md5sum "$work/src/$file" | cut -d' ' -f1)
  perl -0pi -e "$expr" "$work/src/$file"
  after=$(md5sum "$work/src/$file" | cut -d' ' -f1)
  if [ "$before" = "$after" ]; then
    echo "MUTATION-NOT-APPLIED  $name ($file)"
    survived=1
    continue
  fi
  if [ "$dry_run" -eq 1 ]; then
    echo "DRY-RUN-OK  $name ($file)"
    diff -u "$root/$file" "$work/src/$file" || true
    continue
  fi

  run_test_ob
  res=$?
  if [ "$res" -eq 10 ]; then
    echo "BUILD-ERROR  $name"
    tail -n 20 "$work/cc.log"
    survived=1
    continue
  fi
  if [ "$res" -ne 0 ]; then
    killed=$((killed + 1))
    killers=$(awk '/^KTEST [^ ]+ [^ ]+ FAIL/ { printf "%s%s/%s", (n++ ? " " : ""), $2, $3 }' "$work/run.log")
    if [ -n "$killers" ]; then
      if [ "$LAST_SAN_HIT" -ne 0 ]; then
        echo "KILLED    $name  by: $killers (plus sanitizer/crash rc=$LAST_RC)"
      else
        echo "KILLED    $name  by: $killers"
      fi
    elif [ "$LAST_SAN_HIT" -ne 0 ]; then
      errline=$(grep -m1 -E 'ERROR:|runtime error:' "$work/run.err" || head -n 1 "$work/run.err")
      echo "KILLED    $name  by: sanitizer/crash (rc=$LAST_RC${errline:+: $errline})"
    else
      echo "KILLED    $name  by: ktest-run.py verdict FAIL (rc=$LAST_RC)"
    fi
  else
    echo "SURVIVED  $name"
    survived=1
  fi
done

if [ "$ran" -eq 0 ]; then
  echo "mutation-check: no mutation matched filter '$filter'" >&2
  exit 2
fi
if [ "$dry_run" -eq 1 ]; then
  [ "$survived" -eq 0 ] && echo "mutation-check --dry-run: PASS ($ran mutations matched)" || echo "mutation-check --dry-run: FAIL"
else
  [ "$survived" -eq 0 ] && echo "mutation-check (host $cc): $killed/$ran KILLED" || echo "mutation-check (host $cc): $killed/$ran KILLED (SURVIVORS/ERRORS DETECTED)"
fi
exit "$survived"

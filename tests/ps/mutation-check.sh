#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 The Kamos-NT Authors
#
# Mutation check for W3-A07 (processes, user threads, and syscall dispatch) matching
# docs/coordination/methodology/W3-A07-process-syscall.md (M1-M6) and
# docs/coordination/methodology/W3-A07-process-syscall-review.md condition C9.
# Owner: A10.
#
# Host mutations (M1, M3-host) break one rule in a private copy of the pure sources;
# tests/ps/host/test_ps.c (built with ASan/UBSan and judged via tests/framework/ktest-run.py)
# must then fail.
#
# QEMU mutations (M2, M3-kernel, M4, M5, M6) break one rule in a private copy of the repository;
# the targeted QEMU scenario ("all", which includes `mm user_copy` and, once Slice 5a merges,
# `ps *`) must then fail. M6 removes stac/clac in arch/x86_64/mm/usercopy.asm and always runs
# with cpu=max because qemu64 lacks SMAP.
#
# --check-ktest0 verifies that KAMOS_KTEST=0 omits all bring-up test syscall symbols and test
# hooks from ps_syscall.o / ps_scdecode.o (with a KAMOS_KTEST=1 positive control) and that
# tests/ps/host/test_ps.c still passes when built with -DKAMOS_KTEST=0.
#
# Usage:
#   tests/ps/mutation-check.sh --dry-run [name-substring]
#   tests/ps/mutation-check.sh --check-ktest0
#   tests/ps/mutation-check.sh host [name-substring]
#   tests/ps/mutation-check.sh [debug|release] [qemu64|max] [name-substring]
set -u

root=$(cd "$(dirname "$0")/../.." && pwd)
usage() {
  cat >&2 <<'EOF'
usage:
  tests/ps/mutation-check.sh --dry-run [name-substring]
  tests/ps/mutation-check.sh --check-ktest0
  tests/ps/mutation-check.sh host [name-substring]
  tests/ps/mutation-check.sh [debug|release] [qemu64|max] [name-substring]
EOF
  exit 2
}

mode=""
profile="debug"
cpu="qemu64"
kdebug=1
filter=""

case "${1:-}" in
  --dry-run)
    mode="dry-run"
    shift
    [ "$#" -le 1 ] || usage
    filter="${1:-}"
    ;;
  --check-ktest0)
    mode="ktest0"
    shift
    [ "$#" -eq 0 ] || usage
    ;;
  host)
    mode="host"
    shift
    [ "$#" -le 1 ] || usage
    filter="${1:-}"
    ;;
  "" | debug | release)
    mode="qemu"
    profile="${1:-debug}"
    cpu="${2:-qemu64}"
    filter="${3:-}"
    [ "$#" -le 3 ] || usage
    ;;
  *)
    usage
    ;;
esac

if [ "$mode" = "qemu" ]; then
  case "$profile" in
    debug) kdebug=1 ;;
    release) kdebug=0 ;;
    *) usage ;;
  esac
  case "$cpu" in
    qemu64 | max) ;;
    *)
      echo "cpu must be qemu64 or max, got '$cpu'" >&2
      exit 2
      ;;
  esac
fi

host_cc="${HOSTCC:-gcc}"
CROSS="${CROSS:-$HOME/opt/cross/bin/x86_64-elf-}"

if [ "$mode" = "host" ]; then
  if ! command -v "$host_cc" >/dev/null 2>&1 || ! command -v python3 >/dev/null 2>&1; then
    echo "mutation-check: missing $host_cc or python3 (use --dry-run to validate regexes only)" >&2
    exit 2
  fi
elif [ "$mode" = "qemu" ]; then
  if ! command -v "${CROSS}gcc" >/dev/null 2>&1 || ! command -v qemu-system-x86_64 >/dev/null 2>&1; then
    echo "mutation-check: missing ${CROSS}gcc or qemu-system-x86_64 (use --dry-run to validate regexes only)" >&2
    exit 2
  fi
fi

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

san="-fsanitize=address,undefined -fno-sanitize-recover=all"
host_cflags="-std=c11 -Wall -Wextra -Werror -g -O1 -fno-omit-frame-pointer $san -Itests/framework/include -Isdk/include"
export ASAN_OPTIONS=detect_leaks=0:exitcode=99 UBSAN_OPTIONS=halt_on_error=1:exitcode=98

# Host mutations: name|file|perl expression
host_mutations=(
  'M1: omit rax >> 32 check|ntoskrnl/ps/ps_scdecode.c|s/if \(\(RawRax >> 32u\) != UINT64_C\(0\)\)/if (0 && (RawRax >> 32u) != UINT64_C(0))/'
  'M3-host: bypass PsSyscallValidateReturnRip|ntoskrnl/ps/ps_scdecode.c|s/return Rip >= PS_USER_FIRST && Rip <= PS_USER_LAST;/(void)Rip;\n    return true; \/* mutated: bypass PsSyscallValidateReturnRip *\//'
)

# QEMU mutations: name|file|scenario|required-cpu (any|max)|perl expression
# M2..M5 target "all" (which exercises ps * once Slice 5a adds them to tests/hal/all.manifest).
# M6 targets "all" with cpu=max because mm user_copy exercises SMAP stac/clac only when CR4.SMAP=1.
qemu_mutations=(
  'M2: skip MmCopyFromUser on stack args|ntoskrnl/ps/ps_syscall.c|all|any|s/st = MmCopyFromUser\(stackArgs,\s*\(const void \*\)\(uintptr_t\)\(Frame->Rsp \+ UINT64_C\(0x28\)\),\s*desc\.StackArgBytes\);/st = STATUS_SUCCESS; \/* mutated: skip MmCopyFromUser on stack args *\//s'
  'M3-kernel: bypass PsSyscallValidateReturnRip call|ntoskrnl/ps/ps_syscall.c|all|any|s/if \(!PsSyscallValidateReturnRip\(Frame->Rip\)\)/if (0 && !PsSyscallValidateReturnRip(Frame->Rip))/'
  'M4: skip ArchSetTssRsp0 in KiSwitchLocked|ntoskrnl/ke/ke_sched.c|all|any|s/ArchSetTssRsp0\(kstack\);/\/* mutated: skip ArchSetTssRsp0 *\//'
  'M5: skip MmSwitchAddressSpace in KiSwitchLocked|ntoskrnl/ke/ke_sched.c|all|any|s/if \(nextSpace != NULL && nextSpace != MmGetCurrentAddressSpace\(\)\) (\{\s*MmSwitchAddressSpace\(nextSpace\);\s*\}\s*KiSwitchContext)/if (0 && nextSpace != NULL && nextSpace != MmGetCurrentAddressSpace()) $1/s'
  'M6: remove stac/clac in MiUserCopyRaw (SMAP)|arch/x86_64/mm/usercopy.asm|all|max|s/^([ \t]*)stac[ \t]*$/$1; mutated: stac removed/mg; s/^([ \t]*)clac[ \t]*$/$1; mutated: clac removed/mg'
)

prepare_host_src() {
  rm -rf "$work/src"
  mkdir -p "$work/src"
  cp -r "$root/ntoskrnl" "$root/sdk" "$root/tests" "$work/src/"
}

prepare_qemu_src() {
  rm -rf "$work/src"
  mkdir -p "$work/src"
  cp -r "$root/Makefile" "$root/boot" "$root/arch" "$root/hal" "$root/ntoskrnl" \
    "$root/sdk" "$root/tests" "$root/tools" "$work/src/"
}

run_test_ps() {
  local extra_cflags="${1:-}"
  local out="$work/t_ps"
  local -a srcs=() man=()
  local line rc code verdict_rc san_hit

  while IFS= read -r line; do
    [ -n "$line" ] && srcs+=("$line")
  done <"$work/src/tests/ps/host/test_ps.srcs"

  # shellcheck disable=SC2086
  if ! (cd "$work/src" && "$host_cc" $host_cflags $extra_cflags -o "$out" "tests/ps/host/test_ps.c" "${srcs[@]}" >"$work/cc.log" 2>&1); then
    return 10
  fi

  "$out" >"$work/run.log" 2>"$work/run.err"
  rc=$?
  code=33
  [ "$rc" -ne 0 ] && code=35
  [ -f "$work/src/tests/ps/host/test_ps.manifest" ] && man=(--manifest "$work/src/tests/ps/host/test_ps.manifest")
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

run_check_ktest0() {
  local kcc knm klabel kflags forbidden pos_syms hits bad=0 sym
  local -a ktest1_required=(
    PspHandleTestSyscall
    PspSetSyscallTestState
    PspQuerySyscallStats
    PspForceIret
    PspSyscallStats
  )

  if command -v "${CROSS}gcc" >/dev/null 2>&1 && command -v "${CROSS}nm" >/dev/null 2>&1; then
    kcc="${CROSS}gcc"
    knm="${CROSS}nm"
    klabel="cross ${CROSS}gcc"
  elif command -v "$host_cc" >/dev/null 2>&1 && command -v nm >/dev/null 2>&1; then
    kcc="$host_cc"
    knm="nm"
    klabel="host-freestanding $host_cc (cross compiler absent)"
  else
    echo "check-ktest0: missing compiler or nm" >&2
    exit 2
  fi

  kflags="-std=c11 -ffreestanding -fno-pic -fno-pie -fno-stack-protector -mno-red-zone -mcmodel=kernel -mgeneral-regs-only -fno-omit-frame-pointer -Wall -Wextra -Werror -Wdate-time -Isdk/include -DKAMOS_DEBUG=1"
  forbidden='PspHandleTestSyscall|PspSetSyscallTestState|PspQuerySyscallStats|PspForceIret|PspSyscallStats|NtTest|DebugWrite|BadSysret'

  echo "=== KAMOS_KTEST=0 gate check ($klabel) ==="
  # shellcheck disable=SC2086
  if ! (cd "$root" && "$kcc" $kflags -DKAMOS_KTEST=0 -c ntoskrnl/ps/ps_syscall.c -o "$work/ps_syscall_k0.o" >"$work/k0.log" 2>&1); then
    echo "CHECK-KTEST0 FAIL: ps_syscall.c failed to compile with -DKAMOS_KTEST=0" >&2
    tail -n 20 "$work/k0.log" >&2
    return 1
  fi
  # shellcheck disable=SC2086
  if ! (cd "$root" && "$kcc" $kflags -DKAMOS_KTEST=0 -c ntoskrnl/ps/ps_scdecode.c -o "$work/ps_scdecode_k0.o" >"$work/k0_sc.log" 2>&1); then
    echo "CHECK-KTEST0 FAIL: ps_scdecode.c failed to compile with -DKAMOS_KTEST=0" >&2
    tail -n 20 "$work/k0_sc.log" >&2
    return 1
  fi
  # Positive control: verify KAMOS_KTEST=1 actually emits the test symbols checked above.
  # shellcheck disable=SC2086
  if ! (cd "$root" && "$kcc" $kflags -DKAMOS_KTEST=1 -c ntoskrnl/ps/ps_syscall.c -o "$work/ps_syscall_k1.o" >"$work/k1.log" 2>&1); then
    echo "CHECK-KTEST0 FAIL: ps_syscall.c failed to compile with -DKAMOS_KTEST=1 (positive control)" >&2
    tail -n 20 "$work/k1.log" >&2
    return 1
  fi

  "$knm" "$work/ps_syscall_k0.o" >"$work/syms_k0.txt"
  "$knm" "$work/ps_scdecode_k0.o" >>"$work/syms_k0.txt"
  "$knm" "$work/ps_syscall_k1.o" >"$work/syms_k1.txt"

  if hits=$(grep -E "$forbidden" "$work/syms_k0.txt"); then
    echo "CHECK-KTEST0 FAIL: test symbol(s) leaked into KAMOS_KTEST=0 object(s):" >&2
    echo "$hits" >&2
    bad=1
  else
    echo "PASS  nm KAMOS_KTEST=0: zero test symbols in ps_syscall.o and ps_scdecode.o"
  fi

  for sym in "${ktest1_required[@]}"; do
    if ! grep -qw "$sym" "$work/syms_k1.txt"; then
      echo "CHECK-KTEST0 FAIL: positive control missing '$sym' in KAMOS_KTEST=1 ps_syscall.o" >&2
      bad=1
    fi
  done
  if [ "$bad" -eq 0 ]; then
    pos_syms="${ktest1_required[*]}"
    echo "PASS  nm KAMOS_KTEST=1 positive control: found $pos_syms"
  fi

  if command -v "$host_cc" >/dev/null 2>&1 && command -v python3 >/dev/null 2>&1; then
    prepare_host_src
    run_test_ps "-DKAMOS_KTEST=0"
    local trc=$?
    if [ "$trc" -eq 10 ]; then
      echo "CHECK-KTEST0 FAIL: host test_ps.c failed to build with -DKAMOS_KTEST=0" >&2
      tail -n 20 "$work/cc.log" >&2
      bad=1
    elif [ "$trc" -ne 0 ]; then
      echo "CHECK-KTEST0 FAIL: host test_ps.c failed with -DKAMOS_KTEST=0 (rc=$LAST_RC, verdict_rc=$LAST_VERDICT_RC, san_hit=$LAST_SAN_HIT)" >&2
      cat "$work/verdict.log" >&2
      head -n 20 "$work/run.err" >&2
      bad=1
    else
      echo "PASS  host test_ps (-DKAMOS_KTEST=0, $host_cc): $(tail -n 1 "$work/run.log")"
    fi
  else
    echo "SKIP  host test_ps (-DKAMOS_KTEST=0): missing $host_cc or python3"
  fi

  [ "$bad" -eq 0 ] && echo "check-ktest0: PASS" || echo "check-ktest0: FAIL"
  return "$bad"
}

if [ "$mode" = "ktest0" ]; then
  run_check_ktest0
  exit $?
fi

if [ "$mode" = "host" ]; then
  prepare_host_src
  run_test_ps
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
forced_max=0

apply_mutation() {
  local name="$1" file="$2" expr="$3"
  before=$(md5sum "$work/src/$file" | cut -d' ' -f1)
  perl -0pi -e "$expr" "$work/src/$file"
  after=$(md5sum "$work/src/$file" | cut -d' ' -f1)
  if [ "$before" = "$after" ]; then
    echo "MUTATION-NOT-APPLIED  $name ($file)"
    survived=1
    return 1
  fi
  return 0
}

if [ "$mode" = "dry-run" ] || [ "$mode" = "host" ]; then
  for m in "${host_mutations[@]}"; do
    IFS='|' read -r name file expr <<<"$m"
    case "$name" in *"$filter"*) ;; *) continue ;; esac
    ran=$((ran + 1))

    prepare_host_src
    if ! apply_mutation "$name" "$file" "$expr"; then
      continue
    fi
    if [ "$mode" = "dry-run" ]; then
      echo "DRY-RUN-OK  $name ($file -> host)"
      diff -u "$root/$file" "$work/src/$file" || true
      continue
    fi

    run_test_ps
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
fi

if [ "$mode" = "dry-run" ] || [ "$mode" = "qemu" ]; then
  for m in "${qemu_mutations[@]}"; do
    IFS='|' read -r name file scenario req_cpu expr <<<"$m"
    case "$name" in *"$filter"*) ;; *) continue ;; esac
    ran=$((ran + 1))

    prepare_qemu_src
    if ! apply_mutation "$name" "$file" "$expr"; then
      continue
    fi
    if [ "$mode" = "dry-run" ]; then
      echo "DRY-RUN-OK  $name ($file -> $scenario, cpu=$req_cpu)"
      diff -u "$root/$file" "$work/src/$file" || true
      continue
    fi

    eff_cpu="$cpu"
    cpu_note=""
    if [ "$req_cpu" = "max" ] && [ "$cpu" != "max" ]; then
      eff_cpu="max"
      cpu_note=", forced for SMAP"
      forced_max=1
    fi

    echo "=== MUTATION: $name (profile=$profile, cpu=$eff_cpu$cpu_note, scenario=$scenario) ==="
    if ! make -C "$work/src" KAMOS_DEBUG="$kdebug" CROSS="$CROSS" iso >"$work/build.log" 2>&1; then
      echo "BUILD-ERROR  $name (see $work/build.log)"
      tail -n 20 "$work/build.log"
      survived=1
      continue
    fi
    if "$work/src/tests/hal/run-scenarios.sh" "$profile" "$eff_cpu" "$scenario" >"$work/run.log" 2>&1; then
      echo "SURVIVED  $name (scenario '$scenario' still passed on cpu=$eff_cpu$cpu_note)"
      survived=1
    else
      killed=$((killed + 1))
      echo "KILLED    $name  by: $scenario (cpu=$eff_cpu$cpu_note)"
      tail -n 5 "$work/run.log"
    fi
  done
fi

if [ "$ran" -eq 0 ]; then
  echo "mutation-check: no mutation matched filter '$filter'" >&2
  exit 2
fi

if [ "$mode" = "dry-run" ]; then
  [ "$survived" -eq 0 ] && echo "mutation-check --dry-run: PASS ($ran mutations matched)" || echo "mutation-check --dry-run: FAIL"
elif [ "$mode" = "host" ]; then
  [ "$survived" -eq 0 ] && echo "mutation-check (host $host_cc): $killed/$ran KILLED" || echo "mutation-check (host $host_cc): $killed/$ran KILLED (SURVIVORS/ERRORS DETECTED)"
else
  extra=""
  [ "$forced_max" -eq 1 ] && extra="; M6 ran with cpu=max for SMAP"
  [ "$survived" -eq 0 ] && echo "mutation-check ($profile, $cpu$extra): $killed/$ran KILLED" || echo "mutation-check ($profile, $cpu$extra): $killed/$ran KILLED (SURVIVORS/ERRORS DETECTED)"
fi
exit "$survived"

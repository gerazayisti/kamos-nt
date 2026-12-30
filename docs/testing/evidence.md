# Evidence log

Owner: A10. One entry per acceptance criterion: command, date, commit, observed output.
An entry recorded by another agent is marked `unverified` until A10 replays it from a
clean checkout.

| Date | Criterion | Command | Commit | Result | Verified by A10 |
|---|---|---|---|---|---|
| 2026-10-30 | `make all iso` builds placeholder kernel and ISO (host binutils 2.42, cross toolchain not built yet) | `make all iso CROSS=` | initial commit | Pass: `grub-file --is-x86-multiboot2` OK, `headers-check: OK`, `iso: build/kamos.iso` | Replayed 2026-10-31 by A10 (independent session) in a fresh clone at 88b86da with host binutils: `make all iso CROSS=` rc 0, `kernel.elf` sha256 126129e2be4dc292, ISO built. Observed, matches. |
| 2026-10-30 | `make test` boots the ISO headless | `make test CROSS=` | initial commit | Pass: serial `Multiboot2 handoff OK`, `KTEST-END pass=1 fail=0 skip=0`, QEMU 8.2.2 exit code 33 | Replayed at 88b86da: `make test CROSS=` printed `Multiboot2 handoff OK`, `KTEST-END pass=1 fail=0 skip=0`, QEMU exit 33, PASS. Observed, matches. Weak as a test: the line is a constant in `entry.asm` (see 2026-10-31 note below). |
| 2026-10-30 | Reproducible build | two `make clean iso CROSS=` runs | initial commit | `kernel.elf` identical (sha256 126129e2…e23f); `kamos.iso` differs (xorriso dates), open | Replayed at 88b86da: two builds 3 s apart, `kernel.elf` identical (126129e2be4dc292), ISO differs (d8e762a7a400f12a vs 96288d150bb10e3c), as recorded. Observed, matches. |
| 2026-10-31 | Cross toolchain built | `KAMOS_JOBS=1 toolchain/build-cross.sh` | 53479bb + uncommitted build-cross.sh | Pass: `x86_64-elf-gcc` 16.2.0, `-print-multi-lib` lists `no-red-zone;@mno-red-zone` | Cannot be replayed as written (`53479bb + uncommitted`, and the build takes hours; not rebuilt). Observable part replayed at c373958: `x86_64-elf-gcc` 16.2.0, `-print-multi-lib` lists `no-red-zone;@mno-red-zone`, `x86_64-elf-ld` 2.47.20260726, pins in `versions.txt` 2.47 and 16.2.0. Toolchain build itself: not verified by A10. |
| 2026-10-31 | `make toolchain-check` | `make toolchain-check` | 53479bb + uncommitted | Pass: `toolchain-check: OK`, exit 0 | Cannot be replayed at `53479bb + uncommitted`. Equivalent replayed at c373958 (clean clone): `toolchain-check: OK`, rc 0. Observed. |
| 2026-10-31 | `make all iso test` with cross toolchain | `make all iso test CROSS=x86_64-elf-` | 53479bb + uncommitted | Pass: `Multiboot2 OK`, `headers-check: OK`, `KTEST-END pass=1 fail=0 skip=0`, QEMU exit 33 | Cannot be replayed at `53479bb + uncommitted`. Equivalent replayed at c373958 (clean clone): `make all iso test CROSS=x86_64-elf-` rc 0, `headers-check: OK`, exit 33, `kernel.elf` 126129e2be4dc292. Observed. Same weakness as row 10. |
| 2026-10-31 | Reproducible ISO | three `make iso CROSS=x86_64-elf-` runs, 2 s apart, `cmp -l` | 53479bb + uncommitted Makefile | Pass: identical sha256 `daf4a064fa8827df…`, 0 differing bytes; fix is `--modification-date`, `-iso_nowtime =$SOURCE_DATE_EPOCH`, `-alter_date_r b =$SOURCE_DATE_EPOCH /` | Cannot be replayed at `53479bb + uncommitted`. Equivalent at c373958: three `make iso` 2 s apart gave one ISO hash (0fe8836bf513fa3f); a build under `TZ=Asia/Tokyo LC_ALL=C.UTF-8 umask 077` gave the same `kernel.elf` and ISO. Observed. Determinism, not correctness. ISO hashes are valid only at one commit (they depend on the commit date, `Makefile:24`). |
| 2026-10-31 | Replay from two clean clones at different paths, 3 s apart | `git clone` twice, `make clean all iso CROSS=x86_64-elf-` in each, `cmp` | dde257e | Pass: `kernel.elf` sha256 `126129e2be4dc292bf68…` and `kamos.iso` `75e60fba1087bd0aa1aa…` identical in both; no build path in `kernel.elf` strings | Replayed at c373958 in two clean clones with paths of different length, 3 s apart: `kernel.elf` 126129e2be4dc292 and ISO 0fe8836bf513fa3f identical (`cmp`), 0 build-path strings in `kernel.elf`. Observed, matches (the ISO value differs from the recorded one only because the commit differs; `kernel.elf` is the same value). |
| 2026-10-31 | `make test` in a clean clone | `make test CROSS=x86_64-elf-` | dde257e | Pass: `KTEST-END pass=1 fail=0 skip=0`, QEMU exit 33 | Replayed at c373958 in a clean clone: exit 33, PASS, `KTEST-END pass=1 fail=0 skip=0`. Observed. Same weakness as row 10. |
| 2026-10-31 | No dynamic section, no undefined symbols | `readelf -d`, `x86_64-elf-nm -u` on `kernel.elf` | dde257e | Pass: "There is no dynamic section", no undefined symbols | Replayed at c373958: `There is no dynamic section in this file.`, `nm -u` empty. Observed. |
| 2026-10-31 | Broken assembly fails the build | append an invalid instruction to `entry.asm`, `make all CROSS=x86_64-elf-` | dde257e | Pass: `make` exit 2, file restored | Replayed at c373958: invalid instruction appended to `entry.asm`, `make all` rc 2, file restored (`git status` clean). Observed. Still not a CI test (no remote run). |
| 2026-10-31 | Cross GCC compiles C with the kernel flags and uses the no-red-zone libgcc | compile a small file with the ADR-0003 flags, `-mno-red-zone -print-libgcc-file-name` | dde257e | Pass: compiles, 0 `rsp-N` accesses, libgcc path ends in `no-red-zone/libgcc.a`, broken source gives gcc exit 1 | Replayed at c373958 with a 128-bit division and a loop: compiles with the ADR-0003 flags, 0 negative-`rsp` accesses in the object, libgcc path ends in `16.2.0/no-red-zone/libgcc.a`, broken source gives gcc rc 1. Observed. Linking was not checked (as recorded). |
| 2026-10-31 | CI scripts pass locally | `tools/ci/spdx-check.sh`, `build-test.sh qemu64`, `build-test.sh max`, `reproducible.sh`, `negative-selftest.sh` | 60a5cd6 | Pass: SPDX check on all tracked files; both CPUs exit 33; `kernel.elf` 126129e2… and `kamos.iso` 8e45c356… identical across two worktrees at different paths; the broken-source self-test passes; workflow YAML parses and every job has a timeout | Replayed at c373958 in a clean clone: `spdx-check: PASS`; `build-test.sh qemu64` and `max` both PASS (exit 33); `reproducible.sh` identical `kernel.elf` 126129e2be4dc292 and ISO; `negative-selftest.sh` PASS. Observed. Not run on GitHub. `spdx-check.sh` only tests that the string `SPDX-License-Identifier` occurs in the file, not that it is `Apache-2.0` or on the first line. |
| 2026-10-31 | Kernel build rules keep the placeholder identical | `tools/ci/build-test.sh qemu64` and `max` | da68b1b | Pass (recorded by A02): `kernel.elf` sha256 `126129e2be4d...e23f` unchanged, `KTEST-END pass=1 fail=0 skip=0`, QEMU exit 33 on both CPUs | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). Not replayable as written: the default kernel is now the real one, so the placeholder hash cannot be compared. Observed instead: `build-test.sh` on `qemu64` and `max`, debug and release, 4 of 4 PASS with `KTEST-END pass=42 fail=0 skip=0`, exit 33; the placeholder build (`KERNEL_PLACEHOLDER=1`) is only exercised by `negative-selftest.sh`, which passed. |
| 2026-10-31 | Kernel build rules on the kernel-c fixture (NASM + C, long-mode switch, libgcc) | `tools/ci/kbuild-selftest.sh` | da68b1b | Pass (recorded by A02): 12 checks. Link without libgcc fails with `undefined reference to __udivti3`; with `no-red-zone/libgcc.a` it links; no dynamic section, no undefined symbols, `grub-file` accepts, entry equals `ENTRY()`, no negative `%rsp` offset; header change rebuilds only `main.c.o`; boot exits 33 on `qemu64` and `max` with `KTEST fixture udivti3 PASS`; broken C and `__DATE__` fail the build | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). `tools/ci/kbuild-selftest.sh`: 16 PASS lines (the row says 12 checks; the script has grown), among them link without libgcc fails on `__udivti3`, no dynamic section, no undefined symbols, `grub-file` accepts, entry equals `ENTRY()`, no red-zone access, `__DATE__` rejected. |
| 2026-10-31 | Reproducible build on the fixture, no path in the image | `tools/ci/reproducible.sh` with `KAMOS_BUILD_DIR`, `KAMOS_MAKE_ARGS` set for the fixture | 6ec8824 | Pass (recorded by A02): `identical: kernel.elf d4831b89c7c8013a`, `identical: kamos.iso 9e6c5618be904611`. Before 6ec8824 the same check FAILED: worktree path, `$HOME` and the toolchain build path were in `kernel.elf` (NASM DWARF, compiler include directory, libgcc debug info) | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). Not replayed on the fixture. Observed on the real kernel: `tools/ci/reproducible.sh debug` gave `identical: kernel.elf 2b24cebeba4ac4c2`, `kamos.iso e37d4fbfb7d55470`; `release` gave `kernel.elf 5fddcf3b9ab52cf4`, `kamos.iso e0a014bbb26f84e5`. The claim "no path in the image" is therefore seen on the real kernel only. |
| 2026-10-31 | GDB follows QEMU into long mode; `set architecture` | `tools/debug/arch-check.sh` (GDB 15.1, QEMU 8.2.2, fixture) | da68b1b | Observed (recorded by A02): without the command and with `i386:x86-64` GDB steps across `mov %eax,%cr0` and the far jump, `cs` goes 0x10 to 0x8, breaks in `fixture_main`, `bt` works. `set architecture i386`: `Remote 'g' packet reply is too long (expected 312 bytes, got 608 bytes)`. 32-bit code is decoded as 64-bit in all attached variants (`inc %ecx` read as REX prefix), compared with `objdump -M i386`. Full text in `docs/development/toolchain.md` | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). `tools/debug/arch-check.sh`, exit 0. Variants none, `i386:x86-64` and `disasm-i386` reach `fixture_main` in C with `cs` going 0x10 to 0x8 and `bt` working. Variant `i386` prints `Remote g packet reply is too long (expected 312 bytes, got 608 bytes)` and the script says it did NOT reach C. The three `DIFFERS from objdump` lines compare GDB text with `objdump -M i386` and differ in register names (`%rcx` vs `%ecx`); they do not mean failure. |
| 2026-10-31 | QEMU profiles on `qemu64` and `max` | `tools/qemu/selftest.sh` | da68b1b | Pass (recorded by A02): command lines match Annex A.5; serial log has `KTEST-END`; `qemu.log` has `CPU Reset`; gdb port opens and guest is silent while halted; `info block` lists `build/disk.img` raw | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). `tools/qemu/selftest.sh`: 9 PASS lines per CPU on `qemu64` and `max`, plus the `run-test` verdict check, `qemu-selftest: PASS`. |
| 2026-10-31 | First GitHub run, observed while running | `gh run view 41193587030` | df59d44 | Observation only (recorded by A02), run not finished when read: `Licence headers` success (5 s); `Cross toolchain` in progress in the cache-miss build step (0 caches in the repository); other jobs not started. Node.js 20 deprecation notice for `actions/checkout@v4`. Outcome pending | Cannot be replayed: this is an observation of a running GitHub job; `gh` is not installed in this WSL and I have no independent access. Not verified. |
| 2026-10-31 | First GitHub run, final state | `gh run view 41193587030`, `gh run download 41193587030`, `gh api .../actions/caches` | df59d44 | Observed (recorded by A02), run conclusion **failure**. `Licence headers` success 5 s. `Cross toolchain` success, cache miss, 9 min 33 s, cache saved (485 MB). `Build and boot (qemu64)` success 49 s and `(max)` success 40 s, `KTEST-END pass=1 fail=0 skip=0`. `The pipeline rejects a broken source` success 62 s. `Reproducible build` **failure** 42 s: `identical: kernel.elf 126129e2be4dc292` then `FAIL: kamos.iso differs between the two builds`. The uploaded `SHA256SUMS` of the two boot jobs agree on `kernel.elf` (`126129e2...`, same as the local value) and differ on `kamos.iso` (`39d29a41...` against `48ffcd1f...`). Locally the ISO is identical across a 65 s gap and a different `TZ`. Cause on the runner not yet known; `reproducible.sh` now prints the differing offsets. Runner image ubuntu-24.04 20261025.353.1 | Cannot be replayed: needs `gh` and the repository credentials. Not verified by A10. A01 reports the later runs green; I have not seen them. |
| 2026-10-31 | D14 reproduced locally before any fix | `sudo apt-get install grub-efi-amd64-bin`, then `tools/ci/reproducible.sh` | a33bce3 (+ f6efbc1 merged) | Observed (recorded by A02): `/usr/lib/grub` gains `x86_64-efi` and `x86_64-efi-signed`; the ISO then differs between the two builds (33 bytes between two builds; 28 to 29 bytes in later runs), `kernel.elf` identical. Extracting `/efi.img` from two ISOs three seconds apart: FAT volume serial `386B-21AE` against `3011-2E92`, directory time `12:36` from the clock; ISO shrinks from 11.3 MB to 5.1 MB when EFI is left out | Not replayed: it needs `sudo apt-get install grub-efi-amd64-bin` on this machine. Consistent observation: `reproducible-negative.sh` at fc542ce printed `FAIL: kamos.iso differs between the two builds`, `differing bytes: 35` and `reproducible-negative: PASS`, so the all-platform ISO still differs (35 bytes here; the row says 28 to 33). |
| 2026-10-31 | D14 fix: BIOS-only ISO (`grub-mkrescue -d /usr/lib/grub/i386-pc`), with the EFI platform installed | `tools/ci/reproducible.sh` (default, debug, release); `tools/ci/reproducible-negative.sh`; `build-test.sh qemu64\|max debug\|release` | 4b7be62 | Pass (recorded by A02): `identical: kernel.elf 126129e2be4dc292`, `identical: kamos.iso 01d23a9d907ce141` for each profile; `kernel.elf` sha256 `126129e2...e23f` unchanged; QEMU exit 33 on `qemu64` and `max` in both profiles; `reproducible-negative.sh` PASS (with `GRUB_DIR=` reproducible.sh fails, 29 differing bytes); `tools/qemu/selftest.sh` PASS. Not yet seen on GitHub | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). Observed: `reproducible.sh debug` and `release` both identical (hashes in row 24); `reproducible-negative.sh` PASS; `build-test.sh` 4 of 4 PASS. Hashes differ from the row because the kernel is no longer the placeholder. |
| 2026-10-31 | Debug and release profiles | `tools/ci/kbuild-selftest.sh` (fixture with ASSERT and VERIFY) | 4b7be62 | Pass (recorded by A02): debug `assert_probe` has 2 calls to `KeBugCheckEx`, release 0; both boot with exit 33; a failing ASSERT gives QEMU exit 37 in debug and 33 in release; `KAMOS_DEBUG=1\|0` choose `build/debug\|build/release`, default stays `build/`, `KAMOS_DEBUG=2` is rejected; switching profile in one directory recompiles | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). `kbuild-selftest.sh`: `debug: assert_probe calls KeBugCheckEx (2)`, `debug: boots ... (exit 33)`, `debug: failing ASSERT gives QEMU exit 37`, `release: assert_probe has no KeBugCheckEx call` all PASS. On the real kernel, scenario `assert` gave exit 37 (debug) and exit 33 (release) on both CPUs. |
| 2026-10-31 | clang-format and cppcheck fail on planted defects | `tools/ci/static-analysis.sh --selftest`, then `tools/ci/static-analysis.sh` | 4b7be62 | Pass (recorded by A02): cppcheck 2.13 reports `nullPointer`, `arrayIndexOutOfBounds`, `uninitvar` on `fixtures/analysis/bad.c`, exits non-zero, is silent on `good.c`; clang-format 18.1.3 rejects a badly formatted file and accepts a good one. Real run analysed 1 file (the fixture); there is no kernel C yet. `.clang-format` leaves 86 differences on A01's hand-aligned headers, which are not checked | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). `static-analysis.sh --selftest`: 7 PASS lines (cppcheck nullPointer, arrayIndexOutOfBounds, uninitvar, non-zero exit on bad.c, silent on good.c, clang-format rejects and accepts). `static-analysis.sh` on the tree: PASS. |
| 2026-10-31 | CI turns red on a broken source (red proof), authorised by the founder | Branch `ci-red-proof/broken-asm` (main plus `this_is_not_an_instruction rax,` in `tools/image/placeholder/entry.asm`), `workflow_dispatch`, run 41197225495 | d7bfe3d | Observed (recorded by A01): `Licence headers` success, `Cross toolchain` success, `Build and boot (qemu64)` **failure**, `Build and boot (max)` **failure**, `Reproducible build` failure (D14, unrelated to the broken source), `The pipeline rejects a broken source` success. Branch deleted on the remote and locally afterwards; the remote now holds `main` and the Dependabot branches only | Cannot be replayed: needs a GitHub run on a pushed branch. Local equivalent observed at fc542ce: `negative-selftest.sh` printed `ok control: the unbroken tree builds` and rejected broken `boot.asm`, `hal/console.c` and the placeholder `entry.asm`. Not the same evidence as a red CI run. |

## A10 entries, 2026-10-31

Weakness of the placeholder test, found during the replay: `tools/image/placeholder/entry.asm` prints one
of two fixed result lines chosen by the Multiboot magic check, and `tools/qemu/run-test.sh` accepts any run that
exits 33 with a `KTEST-END ... fail=0` line. Rows 10, 14, 17 and 21 therefore prove that boot, hand-off and the
exit path work, not that a test ran. The new parser rejects that log (fixture `bad_placeholder_end_only`).

| Date | Criterion | Command | Commit | Result | Verified |
|---|---|---|---|---|---|
| 2026-10-31 | Parser judges serial logs as intended | `python3 tests/framework/ktest-run.py selftest tests/framework/fixtures` | c373958 (clean clone) | 25 of 25 hand-judged fixtures give the expected verdict, and each bad one fails for the stated reason | A10 |
| 2026-10-31 | Host harness: sanitizers work, framework reports failures, `ktest.h` is freestanding | `tests/framework/host/run-host-tests.sh` | c373958 (clean clone) | gcc 13.3.0 and clang 18.1.3: canaries heap overflow, signed overflow, leak killed (rc 98/99), clean program passes; `test_ktest_selftest` pass=4 skip=1 (the skip is declared in its manifest); negative program reports 3 FAIL and 1 PASS; `ktest.h` compiled with the kernel flags leaves only `kt_sink` undefined; `test-host: PASS`. Note: gcc kills the heap-overflow canary through UBSan's object-size check, clang through ASan. A first run of the harness found a real bug in `ktest.h` (newline turned into a space), fixed before commit | A10. Status `Tested (host)` for the harness |
| 2026-10-31 | Timer method noise under QEMU TCG | `tests/framework/probes/timer-noise/noise.sh 20 qemu64`, `... 10 max` | 417f55c | 30 of 30 ratios in 0.9921 to 1.0001 (qemu64 min 0.993204, max 1.000039; max-CPU min 0.992104, max 1.000056). Busy-polling variant: 0.55 to 0.82. See `docs/testing/oracles-wave1.md` section 5 | A10. Method noise only; no A03 kernel exists |
| 2026-10-31 | D06: 16 NTSTATUS values vs [MS-ERREF] | fetched table, compared by reading | n/a | 16 of 16 equal (list in `provenance.md`); read through a fetch summariser, not a byte-exact copy | A10 |
| 2026-10-31 | D07: Chromium matcher | fetched `service_resolver_64.cc` at chromium/src 9fd91410ef3d | n/a | three x64 shapes accepted; ADR-0006 wording "required" is too strong (defect D13) | A10 |
| 2026-10-31 | ADR-0011 `gs:[0x58]` | `clang --target=x86_64-pc-windows-msvc -O1 -S` on `__declspec(thread) int x; int f(void){return x;}` | n/a | emits `movq %gs:88, %rcx` (88 = 0x58) after `movl _tls_index(%rip), %eax`; `x86_64-w64-mingw32-gcc` (13-win32) uses emulated TLS (`__emutls_get_address`) and no `gs:` access. The public `winternl.h` TEB page does not document 0x58 (defect D14) | A10 |
| 2026-10-31 | Modes after RFC-0002 | `git ls-files -s` in a clean clone | c373958 | 11 files 100755 (all scripts), 159 files 100644 | A10 |
| 2026-10-31 | Actions pinned to full commit SHAs (P0-09b) | `gh api repos/actions/{checkout,cache,upload-artifact}/git/ref/tags/<tag>`; log of run 41207475966 (success, main 0c1e415); `tools/ci/check-pins.sh --selftest` and `tools/ci/check-pins.sh` | b781dc5 | Observed (recorded by A02): v4.4.0 -> `11d5960a...`, v4.3.0 -> `0057852b...`, v4.6.2 -> `ea165f8d...`; each equals the commit of the floating `v4` tag on 2026-10-31 and equals the `Download action repository ... (SHA:...)` lines of the green run, so the pinned workflow runs the same code that was observed green. `check-pins.sh`: 14 uses all pinned; selftest rejects a tag-pinned line and accepts a SHA-pinned one; on the previous ci.yml (tags) it reports the lines as not pinned. The pinned workflow has not run on GitHub yet. Dependabot PRs untouched | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). `check-pins.sh --selftest` PASS and `check-pins.sh`: `PASS (17 uses, all pinned)`. The mapping tag to commit through `gh api` was not replayed (no `gh`), so the SHAs themselves are unchecked by me. |
| 2026-10-31 | `make test-host` wired in and run | `make test-host`, `make test-framework-selftest` | b781dc5 | Pass (recorded by A02): gcc and clang canaries killed as expected, positive control passes, `test_ktest_selftest` KTEST-END pass=4 fail=0 skip=1, negative program fails as expected, `test-host: PASS`; parser fixtures `25 fixtures as expected, 0 wrong`. New CI job `Host unit tests`, not yet run on GitHub | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). `make test-host`: gcc and clang canaries killed, `test-host: PASS`; `test_ktest_selftest pass=4 skip=1`, `test_bootinfo 15`, `test_fixup 4`, `test_format 5`, `test_frames 10`, `test_pagetable 9`, `test_pool 9`, `test_random 1`, `test_space 6`, all fail=0, on both compilers (two passes). `make test-framework-selftest`: 25 fixtures as expected, 0 wrong. The CI job itself was not seen. |
| 2026-10-31 | run-test.sh judges the log with ktest-run.py | `make test QEMU_CPU=qemu64\|max`; `tools/qemu/selftest.sh`; `tools/ci/kbuild-selftest.sh` | b781dc5 | Pass (recorded by A02): placeholder prints `KTEST boot magic PASS`, `VERDICT PASS`, QEMU exit 33 on both CPUs (kernel.elf sha256 `8bfcc43b...`, changed because of the new line). An old-style placeholder (no KTEST line, exit 33) is rejected: `no test ran`, run-test exit non-zero. Fixture with a failing ASSERT: QEMU exit 37 in debug, `make test` fails; release exit 33. Reproducible for default, debug, release (`kernel.elf 8bfcc43b0fb9b1a2`, ISO identical). Exit 35 is not exercised end to end here: only the parser fixtures cover it | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). `tools/qemu/selftest.sh` includes `PASS run-test: exit 33 with no KTEST line is a failure (no test ran)`; `build-test.sh` 4 of 4 PASS. Observation: the release `assert` scenario still prints a constant `KTEST-END pass=1` line (`scenario fell_through`); it is judged by a manifest that requires `fell_through`, so it is no longer a placeholder. |
| 2026-10-31 | A03 Phase 1: boot, console, boot info (qemu64 debug, max release) | `tools/ci/build-test.sh qemu64 debug`, `tools/ci/build-test.sh max release` | see p2-A03.md | Pass (recorded by A03): KTEST suites `boot`, exit 33; banner, boot information and ASSERT path observed. Scenario `assert`: debug exit 37 with `ASSERT FAILED: KiBootMagic == 0 ...` and `KAMOS STOP 0x00000001`, release exit 33 (negative control). Host `test_bootinfo` 15/15, `test_format` 5/5 under gcc and clang with ASan and UBSan | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). `build-test.sh qemu64 debug`, `qemu64 release`, `max debug`, `max release`: all PASS, `KTEST-END pass=42 fail=0 skip=0`, exit 33; suites boot (5), map (6), exc (5), pf (5), pfpolicy (5), pic (3), irql (4), dispatch (5), timer (4). Scenario `assert`: debug exit 37 with `ASSERTION_FAILED P1=0x95`, release exit 33. Mutation checks of these tests: `docs/reports/w1-gate-A10.md`. |
| 2026-10-31 | A03 Phase 2: exceptions, ADR-0013 policy, IST, PIC, levels | `tests/hal/run-scenarios.sh debug\|release qemu64\|max` | see p2-A03.md | Pass (recorded by A03): full suite plus 8 scenarios, 2 profiles, 2 CPUs: all PASS (`pf-nofixup`, `pf-offbyone`, `pf-device`, `df` exit 37; `irql-*` exit 37 in debug and 33 in release). Host `test_fixup` 4/4 and a mutant (lookup skipping entry 1) is caught. Found by the release run: the MBI sits in a gap of the image and was unmapped before parsing (fixed) | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). `tests/hal/run-scenarios.sh` 4 cells. First pass: release qemu64, debug max, release max PASS; debug qemu64 FAIL on the timer ratio only (`ratio 1.010486`, allowed 0.99 to 1.01), the 8 scenarios of that cell all PASS. Second pass (8 more runs of `all` per CPU, debug): 15 PASS, 1 FAIL without a ratio line (qemu64 run 1, cause not captured). So the statement "all PASS" held in 3 of 4 first-pass cells. |
| 2026-10-31 | A03 D16: TSC calibration by interrupt-driven PIT ticks | `a03-o4.sh 12 qemu64` (full boot repeated; ratio line from the manifest) | see p2-A03.md | Recorded by A03, 10 boots of qemu64 debug after the final estimator: ratios 1.003666, 0.999190, 1.002867, 0.998503, 1.000915, 0.997593, 0.999720, 0.996517, 0.999087, 0.996090 (allowed 0.99 to 1.01). Earlier estimators failed once in 8 (ratio 0.988): see the methodology addendum | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). Not the same measure as A03 (their `a03-o4.sh` is not in the tree). Ratios of 20 `all` runs I made, host clock against guest: qemu64 debug 1.0105 (FAIL), 0.9999, 1.0060, 0.9999, 1.0014, 0.9999, 0.9957, 0.9999; max debug 0.9918, 0.9999, 1.0073, 0.9999, 1.0050, 0.9999, 0.9995, 0.9997, 0.9998; release qemu64 0.9997, release max 0.9996. Range 0.9918 to 1.0105 against the A03 range 0.9961 to 1.0037. One of 20 outside the 1 % band, one of 20 failing without a ratio line. Method noise from my probe was 0.9921 to 1.0001; this kernel adds a high side. |
| 2026-10-31 | MM host tests: frame database, page tables, address spaces, pool, random model run | `tests/framework/host/run-host-tests.sh` (gcc 13.3.0 and clang 18.1.3, ASan and UBSan, no recover) | cbde46f + uncommitted (committed afterwards, see `git log` on `agent/a04/p3-mm-host`) | Observed (recorded by A04): `test_frames pass=10 fail=0`, `test_pagetable pass=9 fail=0`, `test_pool pass=9 fail=0`, `test_random pass=1 fail=0`, `test_space pass=6 fail=0` on both compilers; canaries killed as expected; `test-host: PASS`. Host only: simulated physical memory, no hardware | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). Replayed at fc542ce through `make test-host` (gcc and clang, ASan and UBSan): `test_frames 10`, `test_pagetable 9`, `test_pool 9`, `test_space 6`, `test_random 1`, all fail=0, equal to the row. The row names an uncommitted state; fc542ce is its merged descendant. |
| 2026-10-31 | MM mutation check: each of 8 deliberate defects must make a test fail | `tests/mm/mutation-check.sh` (gcc, ASan and UBSan) | same | Observed (recorded by A04): all 8 KILLED. No W^X check (pagetable); no user-frame state check (pagetable); no rollback of leaves (pagetable); no pruning after rollback (pagetable, random); no TLB invalidation (pagetable); address-space lock at rank 70 (pagetable, space, random); double free not detected (frames, space); pool trailer not checked (pool). Run in two parts: the first full run reported the user-frame mutation as a build error (unused variable), the mutation was corrected and that one re-run alone: KILLED by pagetable | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). `tests/mm/mutation-check.sh`: 8 of 8 KILLED, same killers as the row (for example `double free not detected` by frames and space, `pool trailer not checked` by pool), rc 0. My own 10 extra mutations: see `docs/reports/w1-gate-A10.md`. |
| 2026-10-31 | MM static checks | `cppcheck`, `clang-format --dry-run`, `tools/ci/spdx-check.sh` on A04 files | same | Observed (recorded by A04): cppcheck rc 0, clang-format rc 0, `spdx-check: PASS`. The repo-wide `static-analysis.sh` also flags files of A03 that are not mine, so it was run on my files only | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). Not replayed separately: `static-analysis.sh` (cppcheck, clang-format over the whole tree, selftest) and `spdx-check.sh` both PASS at fc542ce, which includes A04 files. |
| 2026-10-31 | A03 review fixes: `run-scenarios.sh` flake and cppcheck `comparePointers` | `bash a03-twelve.sh` (build debug and release, then `tests/hal/run-scenarios.sh <profile> <cpu>` three times per combination); `tools/ci/static-analysis.sh` | see p2-A03.md | Recorded by A03: before the fix `release max` failed 3 of 6 runs (ratios 1.046, 1.055, 1.072, one `timer end` FAIL); cause: the guest TSC frequency was 2.706 GHz in some boots and 2.959 GHz in others and changed rate in a few; A10's `noise.sh 8 max` gave 0.992074 to 1.000529 meanwhile. After the fix (rate re-measured every 100 ticks, dispatch tests made tick-tolerant) the 12 outcomes (debug and release by qemu64 and max, 3 each) are all PASS | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). The flake is visible again: see row 55 (1 of 4 first-pass cells failed on the timer ratio only). cppcheck: `static-analysis.sh` PASS. Not a confirmation of the claim that the flake was fixed. |
| 2026-10-31 | CI scripts on the merged tree (ec88616 + A02 branch), real kernel as default | every script of `ci.yml`, run locally one at a time | HEAD of agent/a02/p1-build after `ci: HAL scenarios job` | Pass (recorded by A02): spdx, check-pins (17 uses pinned), static-analysis (36 files, selftest PASS), `build-test.sh` qemu64/max x debug/release (`KTEST-END pass=42 fail=0`, exit 33, VERDICT PASS), `reproducible.sh` debug (`kernel.elf 2b24cebeba4ac4c2`, ISO `1384ac89308b97c0`), release (`5fddcf3b9ab52cf4`, ISO `64f89cdb7faf4671`) and default, all identical; `reproducible-negative.sh` PASS (35 differing bytes with EFI); `negative-selftest.sh` PASS with a control and three breakages (boot.asm and hal/console.c of the real kernel, entry.asm with KERNEL_PLACEHOLDER=1); `kbuild-selftest.sh` PASS; `tools/qemu/selftest.sh` PASS on the explicit placeholder (build/ph) including 'no KTEST line is a failure'; `make test-host` PASS and framework selftest 25/25 | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). Every script of `ci.yml` run once, in order: `spdx-check`, `check-pins` (selftest and real), `static-analysis` (selftest and real), `make test-host`, `make test-framework-selftest`, `build-test.sh` 4 cells, `reproducible.sh` debug and release, `reproducible-negative`, `kbuild-selftest`, `negative-selftest`, `tools/qemu/selftest.sh`, `tools/debug/arch-check.sh`: every one exit 0. |
| 2026-10-31 | `tests/hal/run-scenarios.sh` x debug/release x qemu64/max | `tests/hal/run-scenarios.sh <profile> <cpu>` | same | Pass (recorded by A02): 4 of 4 cells `run-scenarios (...): PASS`, no flaky scenario in this single run; debug gives exit 37 on irql-lower-up, irql-raise-down and the three pf-* scenarios, release gives exit 33 on the two irql ones (ASSERT removed) and 37 on the pf ones, each with VERDICT PASS. One run per cell is not a flakiness measurement. New CI job `HAL scenarios`, not yet run on GitHub | Replayed 2026-11-01 by A10 in a clean clone at fc542ce (merge of A02, A03, A04; the commit named in the row is an ancestor). See row 55: 3 of 4 cells PASS on the first pass, the debug qemu64 cell failed on the timer ratio (1.010486). Debug exits: `irql-lower-up`, `irql-raise-down`, `irql-lower-section`, `pf-nofixup`, `pf-offbyone`, `pf-device`, `df` give 37; `irql-*` in release give 33. Observed on every cell. |
| 2026-11-01 | A03 gate reservations C1/C2: new tests for M03, M10, M16, independent depth observation; timer band 0.98 to 1.02 under TCG | `bash a03-mut.sh`, `bash a03-mut2.sh` (scratch copy, debug, qemu64), then `bash a03-twelve.sh` (3 runs of `tests/hal/run-scenarios.sh` per cell) | see p2-A03.md | Recorded by A03: unmutated copy passes `all` and `fixup-nonpf`; M03, M10, M16 and M11 (HAL counter blinded) each go red (`HandlerIrql == DEVICE_LEVEL (0x0 vs 0xc)`; `fixup-nonpf` exit 33 instead of 37; `isrAfter == isrHeld (0x0 vs 0x1)`; `handler_max_active=4` while `SoftMaxDepth` reads 0). 12 of 12 scenario outcomes PASS, ratios 0.998223 to 1.009051 (allowed 0.98 to 1.02) | unverified |

## Wave 2 diagnostic runs, 2026-12-28

Ubuntu 24.04 Linux cloud VM, **not WSL2**. QEMU 8.2.2 TCG, 512 MiB. Diagnostic
kernel builds used host GCC 13.3 (`CROSS=`), not the pinned cross compiler, which
was building concurrently. These are not gate results. Keep the timer band unchanged.

| Criterion | Command | Commit | Observed result | Verified by A10 |
|---|---|---|---|---|
| Baseline | `make CROSS= KAMOS_DEBUG=1 iso` then `tests/hal/run-scenarios.sh debug qemu64 all` | `c0a8dbd` | FAIL: ratio 0.969615 | unverified |
| First integration run | Same commands | `334b1f4` plus PIC build fix in `64f67f6` | 4 MM tests passed; FAIL: `irql device_holds_tick` and ratio 0.764188 | unverified |
| Host logic | `make test-host` | `70c9a0b` | PASS: 9 programs each on GCC 13.3 and Clang 18.1 with ASan/UBSan, 25 parser fixtures. Freestanding header check skipped (cross compiler still building) | unverified |
| PIC seam | `make CROSS= KAMOS_DEBUG=1 all iso`, repeat with `0`; `make CROSS= BUILD=build/no-seam KAMOS_KTEST=0 all`; `nm` on each ELF | `70c9a0b` | `HalpTestHoldTimerEoi` present in debug and release, absent with the seam off | unverified |
| Debug | `tests/hal/run-scenarios.sh debug qemu64 all lock-rank` | `70c9a0b` | All 48 guest tests passed including 5 MM cases, exit 33; manifest FAIL: ratio 0.849834. Rank inversion PASS (expected assertion, exit 37) | unverified |
| Release | `tests/hal/run-scenarios.sh release max all lock-rank` | `70c9a0b` | 47 passed including 5 MM cases, `dispatch from_timer_tick` failed, exit 35; manifest FAIL, ratio 0.867188. Rank inversion control PASS (exit 33) | unverified |
| Debug | `tests/hal/run-scenarios.sh debug max all lock-rank` | `bbf57cf` | 48/48 including 5 MM cases, exit 33. Host manifest FAIL: 10.010139 s guest / 11.860401 s host = 0.843997. Rank inversion PASS (expected assertion, exit 37) | A10 clean worktree, diagnostic only |
| Release | `tests/hal/run-scenarios.sh release qemu64 all lock-rank` | `bbf57cf` | 48/48 including 5 MM cases, exit 33. Host manifest FAIL: 10.002843 s guest / 12.199510 s host = 0.819938. Rank inversion control PASS (exit 33) | A10 clean worktree, diagnostic only |
| [W2-O10](oracles-wave2.md) | `make CROSS= BUILD=build/no-seam-release KAMOS_DEBUG=0 KAMOS_KTEST=0 all`; `nm --defined-only` on both test images and this control | `2f453e9` (same kernel sources as `70c9a0b`) | Boot and MM symbols present in each image. Exact EOI symbol counts: 1 debug, 1 release, 0 release with switch off | unverified |
| Bootstrap limit | `python3 tests/framework/ktest-run.py qemu --iso build/debug/kamos.iso --cpu qemu64 --mem 5G --timeout 35` | `70c9a0b` | Expected rejection observed: `BAD_BOOT_INFORMATION P1=0x4d0a P2=0x1c0000 P3=0x20 P4=0x0`, exit 37 before MM ready. Default success judge reports FAIL. This is not support for high RAM. | unverified |

Only `all` and `lock-rank` were sampled across the four cells, not the complete
scenario set. The two A10 runs used the same source tree for code, tests and
build rules as `70c9a0b`; the intervening commit changed documentation only.
The release/max failure was `HalpTickCount() > t0` in `DispatchFromTimerTick`;
the test does not report how many PIT wraps it actually saw. This does not
isolate a dispatch defect. Initial calibration reported 75/91 outlying windows
on debug/qemu64 and 84/91 on release/max, not counts of lost interrupts.

### Independent timer control (2026-12-28)

On the same cloud VM with the cross build still active, the 512-byte raw disk
timed out on Q35 without a serial line on either CPU (40 s, exit 124). With
the same assembled boot sector padded to 16 MiB, both runs emitted both lines
and exited 33, but failed the probe's 0.99–1.01 check. Commands from the repo
root at `2f453e9` (probe sources unchanged at `db57033`):

```sh
probe=tests/framework/probes/timer-noise
nasm -f bin -o build/probe-w2-padded.img "$probe/boot.asm"
qemu-img resize -f raw build/probe-w2-padded.img 16M
for cpu in qemu64 max; do
    python3 tests/framework/ktest-run.py qemu --disk build/probe-w2-padded.img \
        --machine q35 --cpu "$cpu" --extra=-nic --extra=none --timeout 35 \
        --manifest "$probe/timer.manifest" --log "build/w2-padded-$cpu.log"
done
```

For 1,000 ticks (nominal 10 s), the host saw 13.658720 s on qemu64
(ratio 0.732133) and 13.294257 s on max (0.752205). One observation per CPU,
unverified. The first run overlapped another QEMU process. The delay occurs
without Kamos-NT; this does not establish the cause of the kernel failures.
Repeat sequentially on an idle host with no concurrent build before drawing
conclusions about calibration. Keep both thresholds and every failed log.

## Wave 2 W2-06 to W2-08, 2026-12-28

Ubuntu 24.04 Linux cloud VM, **not WSL2**. QEMU 8.2.2 TCG, 512 MiB. Builds used
host GCC 13.3 (`CROSS=`). The pinned cross compiler was not installed. These are
not gate results. Timer band left at 0.98–1.02. Tested commit: `0e74612`.

Isolated reproduction of the earlier CI failure, copy `/tmp/kamos-pic-repro` at
`dbbe4f5` with only a forced tick inserted before the old M16 arming:
`make CROSS= KAMOS_DEBUG=1 iso` then
`KT_TIMEOUT=12 tests/hal/run-scenarios.sh debug max all`. Observed:
`pic spurious7_irq0_in_service FAIL test_irql.c:325 (isrHeld & 1) != 0`, then
`irql control_tick_at_passive` and `irql device_holds_tick`, QEMU exit 124.
The copy lacked the later MM cases, so the manifest also reported those names
missing. This confirms the pre-arm EOI race; it is not a result of the fix.

| Criterion | Command | Observed result | Verified by A10 |
|---|---|---|---|
| Host logic | `make CROSS= test-host` | PASS: 9 programs on GCC 13.3 and Clang 18.1 with ASan/UBSan, 25 parser fixtures. Freestanding header check skipped (no pinned compiler) | unverified |
| Debug / qemu64 | `make CROSS= KAMOS_DEBUG=1 iso` then `tests/hal/run-scenarios.sh debug qemu64 all lock-rank` | 50/50 guest tests, exit 33. M16 `isr=0x1 wraps=3`. `ke nested_spinlocks` and `mm live_faults` PASS. Ratio 0.999628. Rank inversion PASS, exit 37 | unverified |
| Debug / max | `tests/hal/run-scenarios.sh debug max all lock-rank` | 50/50, exit 33. Same three cases PASS. Ratio 0.996958. Rank inversion PASS, exit 37 | unverified |
| Release / qemu64 | `make CROSS= KAMOS_DEBUG=0 iso` then `tests/hal/run-scenarios.sh release qemu64 all lock-rank` | 50/50, exit 33. Same three cases PASS. Ratio 0.999440. Rank inversion control PASS, exit 33 | unverified |
| Release / max | `tests/hal/run-scenarios.sh release max all lock-rank` | 50/50, exit 33. Same three cases PASS. Ratio 0.999821. Rank inversion control PASS, exit 33 | unverified |
| [W2-O10](oracles-wave2.md#w2-o10-timer-eoi-test-switch) | `make CROSS= BUILD=build/no-seam KAMOS_DEBUG=0 KAMOS_KTEST=0 all`; `nm --defined-only` | `MmInitializeKernel` and `KiPml4` present in debug, release and no-seam. `HalpTestHoldTimerEoi` count 1, 1, 0 | unverified |
| Static analysis | `tools/ci/static-analysis.sh` | PASS, 41 files | unverified |
| Forced tick before the fixed M16 sample | Scratch copy of the fixed `test_irql.c` on `51f31ed`, diagnostic tick wait inserted before `ArchIrqSave`, `debug max all` | M16 PASS `isr=0x1 wraps=3`; `control_tick_at_passive` and `device_holds_tick` PASS. Guest count 49 because that scratch tree did not include `mm live_faults` | unverified |

The four-cell `all` and `lock-rank` runs were sequential on an otherwise idle
host. The paused cross-compiler build was not resumed. Full scenario set,
pinned compiler and WSL2 replay remain open.

### M16 cleanup uses the ISR read after the spurious IRQ

A03 asked that the withheld EOI be sent only if IRQ0 is still in service after
`int $0x27`. The working tree after `5f8854c` was rebuilt with host GCC and
replayed. Failed logs of the release/qemu64 timer verdict were copied aside
before any later command reused those filenames.

| Criterion | Command | Observed result | Verified by A10 |
|---|---|---|---|
| Debug / qemu64 | `tests/hal/run-scenarios.sh debug qemu64 all lock-rank` | 50/50, exit 33. M16 PASS. Ratio 0.999669. Rank inversion PASS, exit 37 | unverified |
| Debug / max | `tests/hal/run-scenarios.sh debug max all lock-rank` | 50/50, exit 33. M16 PASS. Ratio 0.999314. Rank inversion PASS, exit 37 | unverified |
| Release / qemu64 | `tests/hal/run-scenarios.sh release qemu64 all lock-rank` | Guest 50/50, exit 33. M16, `ke nested_spinlocks` and `mm live_faults` PASS. Host manifest FAIL: guest 10.004030 s / host 10.472132 s = 0.955300. Rank inversion control PASS, exit 33. Calibration ignored 33 of 91 windows | unverified |
| Independent PIT probe after that failure | padded `timer-noise` boot sector, qemu64, same Q35/TCG | Probe PASS: guest 10.000000 s / host 10.020335 s = 0.997971 against its own 0.99–1.01 band. This does not erase the kernel ratio failure | unverified |
| Release / max | `tests/hal/run-scenarios.sh release max all lock-rank` | 50/50, exit 33. M16 PASS. Ratio 0.991448. Rank inversion control PASS, exit 33 | unverified |

## Wave 2 WSL2 replay reported by the founder, 2026-12-28

These lines were pasted from the founder's Ubuntu WSL2 session. This agent did
not run them. They remain unverified until A10 replays them from a clean
checkout. Host: `~/src/kamos-nt` on `DESKTOP-G31R15N`, kernel
`6.18.58.1-microsoft-standard-WSL2`. Commit `0e25df1f31a706f6b67f48d5eff472dd22160aae`.
`make toolchain-check` listed every tool as OK, including
`x86_64-elf-gcc` 16.2.0 and `x86_64-elf-ld` 2.47.20260726, matching
`toolchain/versions.txt`. The closing `toolchain-check: OK` line was not in
the pasted excerpt. `make test-host` and the full scenario set were not pasted.

Earlier the same session, `make test` printed QEMU exit 33,
`VERDICT PASS (build/serial.log)` and `PASS`. That default boot does not apply
the timestamped `all` manifest.

| Criterion | Command | Observed result | Verified by A10 |
|---|---|---|---|
| Identity | `git rev-parse HEAD`; `uname -r`; `pwd` via the prompt | `0e25df1f31a706f6b67f48d5eff472dd22160aae`; `6.18.58.1-microsoft-standard-WSL2`; `~/src/kamos-nt` | unverified |
| Toolchain | `make toolchain-check` | Every listed tool OK. Cross GCC 16.2.0, cross ld 2.47.20260726. Closing OK line not pasted | unverified |
| Default boot | `make test` | QEMU exit 33, `VERDICT PASS (build/serial.log)`, `PASS` | unverified |
| Debug / qemu64 | `tests/hal/run-scenarios.sh debug qemu64 all lock-rank` | `all` exit 33, ratio 0.999855, VERDICT PASS. `lock-rank` assertion, exit 37, PASS | unverified |
| Debug / max | `tests/hal/run-scenarios.sh debug max all lock-rank` | `all` exit 33, ratio 0.999983, VERDICT PASS. `lock-rank` assertion, exit 37, PASS | unverified |
| Release / qemu64 | `tests/hal/run-scenarios.sh release qemu64 all lock-rank` | `all` exit 33, ratio 1.000107, VERDICT PASS. `lock-rank` `KTEST-END pass=1 fail=0 skip=0`, exit 33, PASS | unverified |
| Release / max | `tests/hal/run-scenarios.sh release max all lock-rank` | `all` exit 33, ratio 0.999851, VERDICT PASS. `lock-rank` `KTEST-END pass=1 fail=0 skip=0`, exit 33, PASS | unverified |

The `all` manifest requires the six `mm` cases, M16, `ke nested_spinlocks` and
the 0.98–1.02 timer band. A passing verdict is the founder's reported result
for that subset, not an A10 sign-off and not a Wave 2 gate.

## Wave 2 A10 Linux diagnostic replay, 2026-12-28

Independent A10 replay from a clean detached worktree at
`5a6a08ed616256c603d323d4c7edf48864446e2d`. Code under test is
`0e25df1f31a706f6b67f48d5eff472dd22160aae`; the later commits change only
documentation. Ubuntu 24.04 Linux cloud VM, **not WSL2** and not hardware.
QEMU 8.2.2 TCG, q35, 512 MiB. Builds used host GCC 13.3.0 with `CROSS=`.
The pinned `x86_64-elf-gcc` 16.2.0 was absent and was not installed for this
replay. Timer band left at 0.98–1.02. This is not a gate signature, not a
merge authorization, and not a verification of the founder's WSL2 paste.

A concurrent GCC build into `~/opt/cross` was running during the replay and
was stopped afterwards. `x86_64-elf-gcc` remained absent. No timer ratio left
the band, so the standalone PIT probe was not required.

| Criterion | Command | Observed result | Verified by A10 |
|---|---|---|---|
| Toolchain check | `make CROSS= toolchain-check` | FAIL: `MISSING /home/ubuntu/opt/cross/bin/x86_64-elf-gcc`, `toolchain-check: 1 problem(s)`, make Error 1 | Linux diagnostic, `CROSS=` |
| Host tests | `make CROSS= test-host` | PASS rc 0. Parser fixtures 25/25. GCC and Clang each 9 programs, 0 bad. Freestanding `ktest.h` check SKIPPED (no cross compiler) | Linux diagnostic, `CROSS=` |
| Debug ISO | `make CROSS= KAMOS_DEBUG=1 all iso` | PASS rc 0. `headers-check: OK`. `grub-file` accepted the kernel | Linux diagnostic, `CROSS=` |
| Release ISO | `make CROSS= KAMOS_DEBUG=0 all iso` | PASS rc 0. Same host checks | Linux diagnostic, `CROSS=` |
| Debug / qemu64, full set | `tests/hal/run-scenarios.sh debug qemu64` | PASS. `all` exit 33, `KTEST-END pass=50 fail=0 skip=0`, ratio 0.999005. `lock-rank` assertion `ke_lock.c:28`, exit 37 | Linux diagnostic, `CROSS=` |
| Debug / max, full set | `tests/hal/run-scenarios.sh debug max` | PASS. `all` exit 33, 50/50, ratio 1.000009. `lock-rank` exit 37 | Linux diagnostic, `CROSS=` |
| Release / qemu64, full set | `tests/hal/run-scenarios.sh release qemu64` | PASS. `all` exit 33, 50/50, ratio 1.000017. `lock-rank` `scenario fell_through`, exit 33 | Linux diagnostic, `CROSS=` |
| Release / max, full set | `tests/hal/run-scenarios.sh release max` | PASS. `all` exit 33, 50/50, ratio 0.998831. `lock-rank` `scenario fell_through`, exit 33 | Linux diagnostic, `CROSS=` |
| Wave 2 oracles on every `all` cell | serial logs of the four cells | `mm live_faults` PASS at `0xffffa0ffffffe000`; `#PF` `present=1 write=1` then `present=0`; M16 `isr=0x1 wraps=3`; `ke nested_spinlocks PASS runs=1` | Linux diagnostic, `CROSS=` |
| [W2-O10](oracles-wave2.md#w2-o10-timer-eoi-test-switch) symbols | `nm --defined-only` on debug, release, no-seam | `MmInitializeKernel` and `KiPml4` count 1 in all three. `HalpTestHoldTimerEoi` count 1, 1, 0 | Linux diagnostic, `CROSS=`. Pinned-compiler W2-O10 remains open |

Pinned-compiler acceptance was not obtained. The founder's WSL2 paste at
`0e25df1` remains unverified. The 1 % timer criterion stays open for KVM or
hardware.

## Wave 2 CI cancellations, 2026-12-28

GitHub CI, not a local replay. Two jobs hit their 30-minute limit while
`toolchain/install-deps.sh` was still downloading packages from
`azure.archive.ubuntu.com`. The kernel steps never started. Other jobs on the
same runs finished `install-deps` in about one minute and passed.

| Run | Job | Commit | Observed result |
|---|---|---|---|
| [52351523182](https://github.com/gerazayisti/kamos-nt/actions/runs/52351523182) | Build and boot (max, debug) | `bbf57cf` | Cancelled at 18:29 UTC during `apt-get`, last package `mingw-w64-x86-64-dev` |
| [52365631838](https://github.com/gerazayisti/kamos-nt/actions/runs/52365631838) | Kernel build rules (fixture) | `0427563` | Cancelled at 19:41 UTC during `apt-get`, last package `gcc-mingw-w64-x86-64-posix` |
| [52380198581](https://github.com/gerazayisti/kamos-nt/actions/runs/52380198581) | Build and boot (max, release) | `fdca5ba` | Cancelled at 21:19 UTC during `apt-get`. The mirror kept sending bytes: `cmake` 11.2 MB took about 8 minutes, then `gcc-mingw-w64-x86-64-posix` 35.4 MB was still downloading. Idle timeouts never fired. The same job on PR #10 finished `install-deps` in 51 seconds |

The first follow-up retries apt and bounds each idle request. That did not
stop the `fdca5ba` job: the transfer stayed alive and used the 45-minute
limit. PR #10 and PR #11 were green on that same script.

The next follow-up keeps the kernel oracles unchanged. On GitHub Actions,
each apt attempt has an 8-minute wall clock. After the first failure the
script retries from `archive.ubuntu.com`. A developer machine keeps the
unbounded install. Linux diagnostic on this cloud VM, host packages already
present: `./toolchain/install-deps.sh` exited 0; with `GITHUB_ACTIONS=true`
and `KAMOS_APT_TIMEOUT=1` the script retried three times and exited 1.
A persistent apt failure still fails the job.

The follow-up runs were green: [52388546082](https://github.com/gerazayisti/kamos-nt/actions/runs/52388546082) on `bab3d90`, [52388553229](https://github.com/gerazayisti/kamos-nt/actions/runs/52388553229) on `46b3da0`, and [52388552970](https://github.com/gerazayisti/kamos-nt/actions/runs/52388552970) on `b17a949`. Each run reported 16 of 16 checks successful.

## Wave 2 Linux diagnostic at the stack tip, 2026-12-29

Clean detached worktree at `b17a94911ead3fa55f5c5ec17bf4f7c5ef94396c`.
Ubuntu 24.04 Linux cloud VM, **not WSL2** and not hardware. QEMU 8.2.2 TCG.
Builds used host GCC 13.3.0 with `CROSS=`. `x86_64-elf-gcc` was absent and
was not installed. `x86_64-elf-ld` 2.47 was present from an earlier stopped
toolchain attempt and was not used. Timer band left at 0.98–1.02. This is
not an A10 replay, not a gate signature, and not a merge authorization.

| Criterion | Command | Observed result | Label |
|---|---|---|---|
| Toolchain check | `make CROSS= toolchain-check` | FAIL: `MISSING /home/ubuntu/opt/cross/bin/x86_64-elf-gcc`, `toolchain-check: 1 problem(s)`, rc 2 | Linux diagnostic, `CROSS=` |
| Host tests | `make CROSS= test-host` | PASS rc 0. Parser fixtures 25/25. GCC and Clang each 9 programs, 0 bad. Freestanding `ktest.h` check SKIPPED | Linux diagnostic, `CROSS=` |
| Debug ISO | `make CROSS= KAMOS_DEBUG=1 all iso` | PASS rc 0. `headers-check: OK` | Linux diagnostic, `CROSS=` |
| Release ISO | `make CROSS= KAMOS_DEBUG=0 all iso` | PASS rc 0. `headers-check: OK` | Linux diagnostic, `CROSS=` |
| Debug / qemu64, full set | `tests/hal/run-scenarios.sh debug qemu64` | PASS rc 0. `all` exit 33, ratio 0.999619. `lock-rank` exit 37 | Linux diagnostic, `CROSS=` |
| Debug / max, full set | `tests/hal/run-scenarios.sh debug max` | PASS rc 0. `all` exit 33, ratio 0.989890. `lock-rank` exit 37 | Linux diagnostic, `CROSS=` |
| Release / qemu64, full set | `tests/hal/run-scenarios.sh release qemu64` | First pass FAIL: `all` exit 35, `KTEST timer end FAIL` at `test_irql.c:526`, `tsc_hz` min 2399581886 max 2916681984, 43 of 91 calibration windows ignored, host ratio 0.981731 still inside 0.98–1.02, `KTEST-END pass=49 fail=1`. Three later `all` reruns PASS, ratios 0.999728, 0.997840, 0.999446. A later full cell PASS, `all` ratio 0.999960 | Linux diagnostic, `CROSS=`. Failure kept |
| Release / max, full set | `tests/hal/run-scenarios.sh release max` | PASS rc 0. `all` exit 33, ratio 0.999929. `lock-rank` exit 33 | Linux diagnostic, `CROSS=` |
| Wave 2 oracles on the passing `all` cells | serial logs | `mm live_faults` PASS; M16 `isr=0x1 wraps=3`; `ke nested_spinlocks PASS runs=1` | Linux diagnostic, `CROSS=` |
| [W2-O10](oracles-wave2.md#w2-o10-timer-eoi-test-switch) symbols | `nm --defined-only` on debug, release, no-seam | `MmInitializeKernel` and `KiPml4` count 1 in all three. `HalpTestHoldTimerEoi` count 1, 1, 0 | Linux diagnostic, `CROSS=`. Pinned-compiler W2-O10 remains open |

The first `timer end` failure is a guest check that ticks ran ahead of the
TSC clock by more than 1 %. The host ratio stayed inside the band. The
threshold was not changed.

## Wave 2 founder scenario paste, 2026-12-29

These three lines were pasted by the founder at 07:26 Africa/Douala. This
agent did not run them. The paste has no `git rev-parse HEAD`, no `uname`,
no `make test-host`, no W2-O10 symbols, and no earlier scenario lines. Host
type and commit are therefore unknown. They remain unverified until A10
replays them from a clean checkout. This is not a Wave 2 gate and not a
merge authorization.

`tests/hal/run-scenarios.sh` prints only the last three lines of each
scenario, then the overall verdict. With no scenario argument it runs `all`
and every other manifest, sorted by name. The last name is `pf-offbyone`,
whose manifest requires QEMU exit 37 and a bug check. Exit 37 on that last
boot is the expected stop, not a failed `all` boot. `all` still requires
exit 33 and the 0.98–1.02 timer band. The overall `PASS` line is printed
only when every scenario in that invocation held.

| Criterion | Command | Observed result | Verified by A10 |
|---|---|---|---|
| Release / max, last lines only | inferred `tests/hal/run-scenarios.sh release max` from the final line; command itself not pasted | `qemu exit code: 37`; `VERDICT PASS (build/release/kamos.iso)`; `run-scenarios (release, max): PASS` | unverified. Commit, host, `all` exit, timer ratio, `make test-host` and W2-O10 were not in the paste |

## Wave 2 founder WSL2 full W2-09 and W2-O10 paste, 2026-12-29

These outputs were pasted by the founder from their Ubuntu 24.04 WSL2 session at
`~/src/kamos-nt` (`DESKTOP-G31R15N`). This agent did not run them and has no
access to the founder's WSL2 host. They remain `unverified` until A10 replays
them from a clean checkout. This is not a Wave 2 gate, not an A10 sign-off, and
not a merge authorization; `W2-11` stays **hold merge**.

| Criterion | Command | Observed result | Verified by A10 |
|---|---|---|---|
| Identity | `git rev-parse HEAD`; `git status -s`; `uname -a` | `0e25df1f31a706f6b67f48d5eff472dd22160aae`; clean status (no lines printed); `Linux DESKTOP-G31R15N 6.18.58.1-microsoft-standard-WSL2 #1 SMP PREEMPT_DYNAMIC Tue Oct 27 00:24:11 UTC 2026 x86_64` | unverified |
| Toolchain | `make toolchain-check`; version queries | `toolchain-check: OK`. `x86_64-elf-gcc` 16.2.0, `x86_64-elf-ld` 2.47.20260726, `nasm` 2.16.01, `grub-mkrescue` 2.12-1ubuntu7.3, `xorriso` 1.5.6, `mformat` 4.0.43, `gdb` 15.1, `make` 4.3, `tar` 1.35, `readelf` 2.42, `python3` 3.12.3, `clang` 18.1.3, `lld-link` 18.1.3, `x86_64-w64-mingw32-gcc` 13-win32, QEMU 8.2.2 (`1:8.2.2+ds-0ubuntu1.20`) | unverified |
| Host tests | `make test-host` | `test-host: PASS`. Parser fixtures 25/25. GCC 13.3.0: 3/3 canaries killed (`rc=98`/`98`/`99`), positive control OK, 9 programs (0 bad), negative program OK. Clang 18.1.3: 3/3 canaries killed (`rc=98`/`98`/`98`), positive control OK, 9 programs (0 bad), negative program OK. Same counts on both: `test_ktest_selftest` pass=4 fail=0 skip=1, `test_bootinfo` 15, `test_fixup` 4, `test_format` 5, `test_frames` 10, `test_pagetable` 9, `test_pool` 9, `test_random` 1, `test_space` 6. Freestanding `ktest.h`: compiles with kernel flags, undefined symbols `kt_sink` | unverified |
| [W2-O10](oracles-wave2.md#w2-o10-timer-eoi-test-switch) builds | `make KAMOS_DEBUG=1 all iso`; `make KAMOS_DEBUG=0 all iso`; `make BUILD=build/no-seam KAMOS_DEBUG=0 KAMOS_KTEST=0 all` | `headers-check: OK` on all three. Both test ISOs printed `make: Nothing to be done for 'iso'` (existing ISOs reused, not rebuilt after `clean`) | unverified |
| W2-O10 symbols | `~/opt/cross/bin/x86_64-elf-nm --defined-only` with exact awk match on `MmInitializeKernel`, `KiPml4`, `HalpTestHoldTimerEoi` | `build/debug/kernel.elf`: `HalpTestHoldTimerEoi` (`ffffffff801267c0 B`), `KiPml4` (`ffffffff80114000 B`), `MmInitializeKernel` (`ffffffff8010a6c5 T`). `build/release/kernel.elf`: `HalpTestHoldTimerEoi` (`ffffffff801277c0 B`), `KiPml4` (`ffffffff80115000 B`), `MmInitializeKernel` (`ffffffff8010b1e0 T`). `build/no-seam/kernel.elf`: `KiPml4` (`ffffffff80115000 B`), `MmInitializeKernel` (`ffffffff8010aee0 T`), `HalpTestHoldTimerEoi` absent (counts 1, 1, 0) | unverified |
| Debug / qemu64, full set | `tests/hal/run-scenarios.sh debug qemu64` | `run-scenarios (debug, qemu64): PASS` (11/11 `VERDICT PASS`). `all`: exit 33, guest `10.000629 s`, host `9.991604 s`, ratio `1.000903` (allowed 0.98..1.02). `assert` (`ASSERTION_FAILED P1=0xa3`), `df` (`DOUBLE_FAULT P1=0xffffffff80103ef7 P4=0xffffffff80123f60`), `fixup-nonpf` (`UNHANDLED_EXCEPTION P1=0x0 P2=0xffffffff80103e29`), `irql-lower-section` (`P1=0x5d`), `irql-lower-up` (`P1=0x5c`), `irql-raise-down` (`P1=0x23`), `lock-rank` (`P1=0x1c`), `pf-device` (`P1=0xe P2=0xffffffff80103e46 P4=0xffff900000000038`), `pf-nofixup` (`P4=0xffff900000000018`), `pf-offbyone` (`P4=0xffff900000000028`): all exit 37 | unverified |
| Debug / max, full set | `tests/hal/run-scenarios.sh debug max` | `run-scenarios (debug, max): PASS` (11/11 `VERDICT PASS`). `all`: exit 33, guest `10.005902 s`, host `9.991349 s`, ratio `1.001457`. Same 10 fault/assert stop lines and exit 37 verdicts as `debug/qemu64` | unverified |
| Release / qemu64, full set | `tests/hal/run-scenarios.sh release qemu64` | `run-scenarios (release, qemu64): PASS` (11/11 `VERDICT PASS`). `all`: exit 33, guest `10.001256 s`, host `10.031433 s`, ratio `0.996992`. `assert`, `irql-lower-section`, `irql-lower-up`, `irql-raise-down`, `lock-rank`: `KTEST-END pass=1 fail=0 skip=0`, exit 33. `df` (`P1=0xffffffff80103e97 P4=0xffffffff80124f60`), `fixup-nonpf` (`P2=0xffffffff80103dc9`), `pf-device`/`pf-nofixup`/`pf-offbyone` (`P2=0xffffffff80103de6`, same `P4` values): exit 37 | unverified |
| Release / max, full set | `tests/hal/run-scenarios.sh release max` | `run-scenarios (release, max): PASS` (11/11 `VERDICT PASS`). `all`: exit 33, guest `10.000319 s`, host `10.001536 s`, ratio `0.999878`. Same exit codes and stop lines as `release/qemu64` | unverified |

Caveats preserved from the pasted log:
- `build/debug/kamos.iso` and `build/release/kamos.iso` were already present (`Nothing to be done for 'iso'`), not rebuilt from `make clean`.
- `run-scenarios.sh` prints summaries only, so raw `serial.log` lines (`MM ready`, the six `mm` cases, `pic spurious7_irq0_in_service`, `ke nested_spinlocks`, and `KTEST-END pass=...` for `all`) were not pasted; `VERDICT PASS` enforces `tests/hal/all.manifest`.
- The four WSL2/TCG ratios (`0.996992` to `1.001457`) lie inside `0.98..1.02` (and within ±0.31%), but the 1 % timer criterion stays open for KVM or hardware (`M-HW`).
- `W2-11` (**hold merge**) is unaffected; no code change and no merge.

## Wave 2 W2-O10 pinned-compiler CI run, 2026-12-29

GitHub Actions CI run [`52598141163`](https://github.com/gerazayisti/kamos-nt/actions/runs/52598141163) on PR #15 (`agent/a02/p2-w2-o10-ci`, commit `8a5a0c7544d386424c334c783622680226fc1419`, merged into `cursor/wave2-mm-kernel-c354` at `2d5ec30`). All **16 of 16** jobs succeeded. This is pinned-compiler CI evidence, **not** an independent local A10 replay, **not** WSL2, and **not** KVM or hardware timer verification.

| Criterion | Command (job `Kernel build rules (fixture)`, ID `162763293666`) | Observed result | Label |
|---|---|---|---|
| Toolchain check | `make toolchain-check CROSS=x86_64-elf-` | `OK x86_64-elf-gcc x86_64-elf-gcc (GCC) 16.2.0`; `OK x86_64-elf-ld GNU ld (GNU Binutils) 2.47.20260726`; `toolchain-check: OK` | CI only (pinned cross compiler) |
| W2-O10 selftest | `tools/ci/check-w2-o10.sh --selftest` | `check-w2-o10 selftest: PASS` | CI only (pinned cross compiler) |
| [W2-O10](oracles-wave2.md#w2-o10-timer-eoi-test-switch) symbols | `CROSS=x86_64-elf- tools/ci/check-w2-o10.sh` | `build/debug/kernel.elf`: `MmInitializeKernel=1 KiPml4=1 HalpTestHoldTimerEoi=1`; `build/release/kernel.elf`: `MmInitializeKernel=1 KiPml4=1 HalpTestHoldTimerEoi=1`; `build/no-seam/kernel.elf`: `MmInitializeKernel=1 KiPml4=1 HalpTestHoldTimerEoi=0`; `check-w2-o10: PASS` | CI only (pinned cross compiler) |
| Full matrix | All 16 jobs in run `52598141163` | 16/16 `success` (`Cross toolchain`, `Host unit tests`, `Licence headers`, `Static analysis and format`, `Reproducible build` debug/release, `Build and boot` 4 cells, `HAL scenarios` 4 cells, `Kernel build rules`, `negative-selftest`) | CI only (pinned cross compiler) |
| Post-merge `main` CI | Run [`52601915408`](https://github.com/gerazayisti/kamos-nt/actions/runs/52601915408) on `main` `536a386` (job `162778624593`) | 16/16 `success`. `x86_64-elf-gcc` 16.2.0, `GNU ld` 2.47.20260726, `toolchain-check: OK`, `check-w2-o10 selftest: PASS`, `MmInitializeKernel=1 KiPml4=1 HalpTestHoldTimerEoi=1, 1, 0`, `check-w2-o10: PASS` | CI only (pinned cross compiler) |

## Wave 2 W2-19 CI runs, 2026-12-30

PR #21 (`agent/a05/p4-w2-19-scheduler`) merged into `main` at `336395f`. Evidence below is **CI only (pinned cross compiler on Linux GitHub runners)** — **not** WSL2, **not** KVM or hardware, and **not** an independent local A10 replay (`W2-19` C7). The 1 % timer criterion stays open for `M-HW`.

| Criterion | Run / commit | Observed result | Label |
|---|---|---|---|
| Preserved failed run | [`52700285508`](https://github.com/gerazayisti/kamos-nt/actions/runs/52700285508) (`f07e1b1`) | 14/16 `success`; `HAL scenarios (qemu64, debug)` and `(max, debug)` failed on 2 scenarios: (1) `lock-rank-debug.manifest` still expected `Held[last].Rank` instead of `self->Held[last].Rank`; (2) `KtScenarioMutexWrongOwner` called `KeCreateThread` while holding rank-30 `KMUTEX`, colliding with rank-30 `KernelSpace.Lock` spinlock (`Spin=false` vs `Spin=true` in `ke_lock.c`). Both fixed in `ccbfd4a` | CI only (failure preserved) |
| Green PR #21 run | [`52700863809`](https://github.com/gerazayisti/kamos-nt/actions/runs/52700863809) (`ccbfd4a`) | 16/16 `success`. `toolchain-check: OK`, `check-w2-o10: PASS`. `all` (4 cells): `KTEST-END pass=59 fail=0 skip=0`, `user_copy smap=0` (`qemu64`) / `smap=1` (`max`). `lifecycle-10k` (4 cells): `cycles=10000 reaped=10000 leaked_frames=0 leaked_blocks=0`. `mutex-wrong-owner`: debug `ASSERT FAILED: Mutex->Owner == self at ntoskrnl/ke/ke_wait.c:179` (exit 37); release `KAMOS STOP 0x00000001 ASSERTION_FAILED P1=0xffffffff80136ec0 P2=0xffffffff8012dde0 P3=0xffffa00000000e20 P4=0x0` (exit 37) | CI only (pinned cross compiler) |
| Timer ratios (`52700863809`) | `HAL scenarios` (4 cells) | `qemu64/debug`: `0.999972` (10.000235 / 10.000519 s); `max/debug`: `0.999949` (10.000102 / 10.000608 s); `qemu64/release`: `0.999944` (10.000154 / 10.000715 s); `max/release`: `0.999952` (10.000102 / 10.000587 s). Band `0.98..1.02` unchanged | CI only (TCG, not `M-HW`) |
| Post-merge PR #20 `main` CI | [`52699488944`](https://github.com/gerazayisti/kamos-nt/actions/runs/52699488944) (`a77f884`) | `success` (`2m2s`) | CI only (pinned cross compiler) |

## Wave 2 mutation checks CI run, 2026-12-30

GitHub Actions [`Mutation checks` run `52721717522`](https://github.com/gerazayisti/kamos-nt/actions/runs/52721717522) on `main` (`workflow_dispatch`, commit `4cc80ca974640201d0ae176f05328d9ba4b7fa6b`, PR #28 merge; `createdAt` `2026-12-30T09:30:58Z`, conclusion `success`). Inputs: `profile=debug`, `cpu=qemu64`. **Evidence below is CI only (Linux GitHub runners, pinned cross compiler for KE; host GCC ASan/UBSan for MM)** — **not** WSL2, **not** KVM or hardware, and **not** an independent local A10 replay.

| Job | ID / Artifact | Environment | Observed summary | Label |
|---|---|---|---|---|
| `MM mutation checks (host ASan/UBSan)` | Job `163168893576` / artifact `mm-mutation-log` (`18228407120`, `mm-mutation-check.log`) | `ubuntu-24.04` runner, `tests/mm/mutation-check.sh` | **8/8 MM mutations KILLED** (`success`, `09:31:02Z`–`09:32:10Z`) | CI only (Linux, host GCC ASan/UBSan) |
| `KE W2-19 C7 mutation checks (qemu64, debug)` | Job `163168893901` / artifact `ke-mutation-log-qemu64-debug` (`18228887535`, `ke-mutation-check-debug-qemu64.log`, zip SHA-256 `8bde7571c9101df7d12ea8340f545c6b7a80d2dc7f5c13dba81b7f5bcab1935a`) | `ubuntu-24.04` runner, cache hit `cross-toolchain-Linux-34246ad2fca8c85ca07027e31499d11fdf03e001aa86fd0b94f07d45716d1fe9` (keyed on `toolchain/versions.txt`: `x86_64-elf-gcc` 16.2.0 / binutils 2.47; `make toolchain-check` not run separately in this job), `qemu-system-x86 1:8.2.2+ds-0ubuntu1.20` | **4/4 KE W2-19 C7 mutations KILLED** (`success`, `09:31:02Z`–`09:32:35Z`) | CI only (Linux, pinned cross compiler + QEMU TCG) |

Verbatim lines from `mm-mutation-check.log`:

```text
KILLED    no W^X check  by: pagetable
KILLED    no user-frame state check  by: pagetable
KILLED    no rollback of leaves  by: pagetable
KILLED    no pruning after rollback  by: pagetable random
KILLED    no TLB invalidation  by: pagetable
KILLED    address-space lock taken at rank 70  by: pagetable space random
KILLED    double free not detected  by: frames space
KILLED    pool trailer not checked  by: pool
```

Verbatim lines from `ke-mutation-check-debug-qemu64.log`:

```text
=== MUTATION: remove DPC drain cap (profile=debug, cpu=qemu64, scenario=all) ===
KILLED    remove DPC drain cap  by: all
PROBLEM: exit 33 but 1 FAIL line(s)
PROBLEM: test dpc self_requeue_bounded is FAIL, expected PASS
VERDICT FAIL (build/debug/kamos.iso): 3 problem(s)
scenario all: FAIL (see build/debug/scenario-all-qemu64.log.out)
run-scenarios (debug, qemu64): FAIL
=== MUTATION: global shared Held[]/Depth (profile=debug, cpu=qemu64, scenario=all) ===
KILLED    global shared Held[]/Depth  by: all
PROBLEM: forbidden line /KAMOS STOP/: 'KAMOS STOP 0x00000001 ASSERTION_FAILED P1=0x21 P2=0x0 P3=0x0 P4=0x0'
PROBLEM: forbidden line /ASSERT FAILED/: 'ASSERT FAILED: self->Held[last].Rank < Rank || (self->Held[last].Rank == Rank && self->Held[last].Spin == Spin && self->Held[last].Address < (ULONG_PTR)Lock) at ntoskrnl/ke/ke_lock.c:33'
VERDICT FAIL (build/debug/kamos.iso): 7 problem(s)
scenario all: FAIL (see build/debug/scenario-all-qemu64.log.out)
run-scenarios (debug, qemu64): FAIL
=== MUTATION: skip deferred stack reap (profile=debug, cpu=qemu64, scenario=lifecycle-10k) ===
KILLED    skip deferred stack reap  by: lifecycle-10k
PROBLEM: test sched lifecycle_10k is FAIL, expected PASS
PROBLEM: no serial line matches /^KTEST sched lifecycle_10k PASS .*cycles=10000 reaped=10000 leaked_frames=0 leaked_blocks=0$/
VERDICT FAIL (build/debug/kamos.iso): 4 problem(s)
scenario lifecycle-10k: FAIL (see build/debug/scenario-lifecycle-10k-qemu64.log.out)
run-scenarios (debug, qemu64): FAIL
=== MUTATION: disable wrong-owner mutex stop (profile=debug, cpu=qemu64, scenario=mutex-wrong-owner) ===
KILLED    disable wrong-owner mutex stop  by: mutex-wrong-owner
qemu exit code: 37
PROBLEM: no serial line matches /^ASSERT FAILED: Mutex->Owner == self at ntoskrnl/ke/ke_wait\.c:[0-9]+$/
VERDICT FAIL (build/debug/kamos.iso): 1 problem(s)
scenario mutex-wrong-owner: FAIL (see build/debug/scenario-mutex-wrong-owner-qemu64.log.out)
run-scenarios (debug, qemu64): FAIL
mutation-check (debug, qemu64): ALL 4 KILLED
```

Caveats and scope limits preserved:
- `debug` / `qemu64` only for KE C7 (`release` and `max` were not dispatched in this run).
- `global shared Held[]/Depth` mutates `#if KAMOS_DEBUG` tracking (`ntoskrnl/ke/ke_lock.c:14-61`, `ntoskrnl/ke/ke_internal.h:59-62`), so that mutation is **debug-only**.
- `disable wrong-owner mutex stop` (`tests/ke/mutation-check.sh:55`) removes `ASSERT(Mutex->Owner == self);` and turns `if (Mutex->Owner != self)` into `if (0)` at `ntoskrnl/ke/ke_wait.c:179-180`, leaving `KiCheckLockRelease(Mutex);` (`ntoskrnl/ke/ke_wait.c:185`, `#if KAMOS_DEBUG` in `ntoskrnl/ke/ke_lock.c:43-53`) active in debug. The summary shows `qemu exit code: 37` and that the expected `Mutex->Owner == self` assertion line did not match; raw `scenario-mutex-wrong-owner-qemu64.log.out` was not uploaded as an artifact, so the secondary stop line inside QEMU is not quoted. The `release` path (no `KiCheckLockRelease`) was not exercised by this run.

## Wave 2 W2-18 CI runs, 2026-12-30

PR #29 (`agent/a04/w2-18-retire-idmap`, head `42bcee943ca350f3b1d91b391e9d8c3311f961a3`) merged into `main` at `884a302eee98fc2e142912305519731775471486`. Evidence below is **CI only (Linux) — not WSL2 or hardware**, not KVM, and not an independent local A10 replay (`W2-18` C8 replay and mutations remain open). Timer band `0.98..1.02` unchanged.

| Criterion | Run / commit | Observed result | Label |
|---|---|---|---|
| PR #29 full matrix | [`52723086443`](https://github.com/gerazayisti/kamos-nt/actions/runs/52723086443) (`42bcee9`) | 16/16 `success`. `Kernel build rules (fixture)` (job `163180355076`): `toolchain-check: OK`, `check-w2-o10 selftest: PASS`, `MmInitializeKernel=1 KiPml4=1 HalpTestHoldTimerEoi=1, 1, 0`, `check-w2-o10: PASS` | CI only (Linux) |
| Post-merge `main` CI | [`52725320677`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725320677) (`884a302`) | 16/16 `success` (`completed`, covers `884a302` including PR #31 `f0f8ec2` and PR #32 `a1c2e88`) | CI only (Linux) |
| `all` timer ratios (`52723086443`) | `HAL scenarios` (4 cells) | `qemu64/debug` (`163180355959`): `ratio timer start->end: guest 10.000158 s, host 10.000455 s, ratio 0.999970 (allowed 0.98..1.02)`; `max/debug` (`163180356301`): `guest 10.000215 s, host 10.000708 s, ratio 0.999951`; `qemu64/release` (`163180403083`): `guest 10.000231 s, host 10.000476 s, ratio 0.999976`; `max/release` (`163180355627`): `guest 10.000411 s, host 10.000451 s, ratio 0.999996` | CI only (Linux, TCG) |

Verbatim excerpts from run `52723086443` downloaded scenario artifacts across all 4 cells (`qemu64-debug`, `max-debug`, `qemu64-release`, `max-release`):

```text
# All 4 cells (scenario-all-*.log; smap=0 on qemu64, smap=1 on max; wait/delay timings vary per cell):
KTEST map identity_removed PASS vga=0xffffc00000000000
KTEST ke nested_spinlocks PASS runs=1
KTEST mm frame_roundtrip PASS page=0x34a000
KTEST mm direct_map PASS
KTEST mm pool_tag PASS
KTEST mm translate_image PASS
KTEST mm live_mapping PASS
KTEST mm live_faults PASS va=0xffffa0ffffffe000
KTEST mm kernel_stack PASS top=0xffffb00000205000
KTEST mm user_copy PASS smap=0   # qemu64-debug, qemu64-release (smap=1 on max-debug, max-release)
KTEST mm pool_dispatch PASS
KTEST-END pass=59 fail=0 skip=0

# All 4 cells (scenario-lifecycle-10k-*.log):
KTEST sched lifecycle_10k PASS cycles=10000 reaped=10000 leaked_frames=0 leaked_blocks=0
KTEST-END pass=1 fail=0 skip=0

# idmap-removed — qemu64-debug and max-debug (scenario-idmap-removed-*.log):
scenario idmap-removed: reading retired identity-mapped VGA address
EXC v=14 err=0x0 rip=0xffffffff80105805 cs=0x8 rflags=0x202 rsp=0xffffffff80137f10 cr2=0x00000000000b8000 irql=0 name=PF action=stop
EXC-PF cr2=0x00000000000b8000 present=0 write=0 user=0 rsvd=0 fetch=0
KAMOS STOP 0x00000002 UNHANDLED_EXCEPTION P1=0xe P2=0xffffffff80105805 P3=0x0 P4=0xb8000

# idmap-removed — qemu64-release and max-release (scenario-idmap-removed-*.log):
scenario idmap-removed: reading retired identity-mapped VGA address
EXC v=14 err=0x0 rip=0xffffffff80106787 cs=0x8 rflags=0x202 rsp=0xffffffff80137f00 cr2=0x00000000000b8000 irql=0 name=PF action=stop
EXC-PF cr2=0x00000000000b8000 present=0 write=0 user=0 rsvd=0 fetch=0
KAMOS STOP 0x00000002 UNHANDLED_EXCEPTION P1=0xe P2=0xffffffff80106787 P3=0x0 P4=0xb8000
```

`boot-*/serial.log` on all 4 cells likewise printed `KTEST map identity_removed PASS vga=0xffffc00000000000` and `KTEST-END pass=59 fail=0 skip=0`. C8 mutation checks (skip `pml4[0] = 0`; omit `HalpSetVgaBase`) and local A10 replay remain open.

## Wave 2 RFC-0003 CI runs, 2026-12-30

PR #31 (`agent/a04/rfc-0003-lock-rank`, head `15fb229a1dd4a24728ea0ba1fce86d272182dc16`) merged into `main` at `f0f8ec276908e16f1391b0f5d7f7e79838fb12d3`. Evidence below is **CI only (Linux) — not WSL2 or hardware**, not KVM, and not an independent local A10 replay.

| Criterion | Run / commit | Observed result | Label |
|---|---|---|---|
| Preserved failed run | [`52723574753`](https://github.com/gerazayisti/kamos-nt/actions/runs/52723574753) (`42b46ed`) | 8/16 `success`, 8/16 `failure` (all 4 `Build and boot` + all 4 `HAL scenarios` jobs). Stopped inside `mm user_copy` right after `KTEST mm kernel_stack PASS` because mapping a user-half VA in `KernelSpace` passed `Kernel=false` to `MiLockSpace`, taking `LOCK_RANK_ADDRESS_SPACE` (`0x1e` / 30) instead of `LOCK_RANK_KERNEL_SPACE` (40). Fixed in `15fb229` (`Kernel \|\| Space->IsKernel` + `test_pagetable.c` regression) | CI only (Linux; failure preserved) |
| Green PR #31 run | [`52724532102`](https://github.com/gerazayisti/kamos-nt/actions/runs/52724532102) (`15fb229`) | 16/16 `success`. `Kernel build rules (fixture)` (`163178559360`): `toolchain-check: OK`, `check-w2-o10 selftest: PASS`, `check-w2-o10: PASS`. `boot-*/serial.log`: `KTEST-END pass=59 fail=0 skip=0` (`smap=0` `qemu64`, `smap=1` `max`) | CI only (Linux) |
| `all` timer ratios (`52724532102`) | `HAL scenarios` (4 cells) | `qemu64/debug` (`163178559519`): `guest 10.000146 s, host 10.000603 s, ratio 0.999954`; `max/debug` (`163178559493`): `guest 10.000186 s, host 10.000536 s, ratio 0.999965`; `qemu64/release` (`163178559506`): `guest 10.000184 s, host 10.000414 s, ratio 0.999977`; `max/release` (`163178559550`): `guest 10.000111 s, host 10.000424 s, ratio 0.999969` (allowed `0.98..1.02`) | CI only (Linux, TCG) |
| Post-merge `main` CI | [`52724922786`](https://github.com/gerazayisti/kamos-nt/actions/runs/52724922786) (`f0f8ec2`) | `cancelled` (superseded by subsequent merge `884a302` / green run `52725320677`) | CI only (Linux; cancelled) |

Verbatim failure lines from preserved failed run `52723574753`:

```text
# scenario-all-*.log (qemu64-debug and max-debug; stopped after kernel_stack, before mm user_copy printed PASS):
KTEST mm live_faults PASS va=0xffffa0ffffffe000
KTEST mm kernel_stack PASS top=0xffffb00000205000
KAMOS STOP 0x00000001 ASSERTION_FAILED P1=0x1e P2=0xffffffff8012f0c8 P3=0x0 P4=0x0

# scenario-all-*.log (qemu64-release and max-release):
KTEST mm live_faults PASS va=0xffffa0ffffffe000
KTEST mm kernel_stack PASS top=0xffffb00000205000
KAMOS STOP 0x00000001 ASSERTION_FAILED P1=0x1e P2=0xffffffff8012edc8 P3=0x0 P4=0x0

# Build and boot (qemu64, debug) (job 163175268280):
--- qemu exit code: 37 ---
PROBLEM: exit code 37, the manifest expects 33 (tests passed)
PROBLEM: exit 33 but no KTEST-END line
VERDICT FAIL (build/debug/serial.log): 2 problem(s)

# HAL scenarios (qemu64, debug) (job 163175268319):
PROBLEM: no serial line matches /^EXC v=14 err=0x2 rip=0x[0-9a-f]{16} cs=0x8 rflags=0x[0-9a-f]+ rsp=0x[0-9a-f]{16} cr2=0x0000008000000000 irql=0 name=PF action=resume$/
PROBLEM: forbidden line /KAMOS STOP/: 'KAMOS STOP 0x00000001 ASSERTION_FAILED P1=0x1e P2=0xffffffff8012f0c8 P3=0x0 P4=0x0'
VERDICT FAIL (build/debug/kamos.iso): 13 problem(s)
scenario all: FAIL (see build/debug/scenario-all-qemu64.log.out)
```

Verbatim `mm` and summary lines from green run `52724532102` (all 4 cells):

```text
KTEST mm frame_roundtrip PASS page=0x348000   # debug (page=0x347000 on release)
KTEST mm direct_map PASS
KTEST mm pool_tag PASS
KTEST mm translate_image PASS
KTEST mm live_mapping PASS
KTEST mm live_faults PASS va=0xffffa0ffffffe000
KTEST mm kernel_stack PASS top=0xffffb00000205000
KTEST mm user_copy PASS smap=0   # qemu64 (smap=1 on max)
KTEST mm pool_dispatch PASS
KTEST-END pass=59 fail=0 skip=0
KTEST sched lifecycle_10k PASS cycles=10000 reaped=10000 leaked_frames=0 leaked_blocks=0
KTEST-END pass=1 fail=0 skip=0
```

## W3-A07 C2 ADR amendments CI run, 2026-12-30

PR #32 (`agent/a01/w3-a07-adr-amendments`, head `bd586815d3f2529c0570a30ff0796016ec4fffe8`, docs-only: ADR-0006, ADR-0013, threat model B2) merged into `main` at `a1c2e8854bfe00d720abbc7092fc0dd23282d1ea`. Evidence below is **CI only (Linux) — not WSL2 or hardware**. No Wave 3 kernel code is included.

| Criterion | Run / commit | Observed result | Label |
|---|---|---|---|
| PR #32 full matrix | [`52724615290`](https://github.com/gerazayisti/kamos-nt/actions/runs/52724615290) (`bd58681`) | 16/16 `success`. `Kernel build rules (fixture)` (`163178837490`): `toolchain-check: OK`, `check-w2-o10 selftest: PASS`, `check-w2-o10: PASS`. `boot-*/serial.log`: `KTEST-END pass=59 fail=0 skip=0` (`smap=0` `qemu64`, `smap=1` `max`). Timer ratios: `qemu64/debug` `0.999976` (`10.000199`/`10.000442 s`), `max/debug` `0.999975` (`10.000193`/`10.000447 s`), `qemu64/release` `0.999977` (`10.000156`/`10.000384 s`), `max/release` `0.999966` (`10.000097`/`10.000439 s`) | CI only (Linux) |
| Post-merge `main` CI | [`52725021190`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725021190) (`a1c2e88`) | `cancelled` (superseded by subsequent merge `884a302` / green run `52725320677`) | CI only (Linux; cancelled) |

## Wave 2 PR #33 and PR #34 CI runs (W2-18 C8 mutation harness and oracle), 2026-12-30

Evidence below is **CI only (Linux) — not WSL2 or hardware**, not KVM, and not an independent local A10 replay. Timer band `0.98..1.02` unchanged.

| PR / Merge SHA | Head SHA | CI run | Observed result | Label |
|---|---|---|---|---|
| PR #33 (`2d3386a`): `tests/hal/mutation-check-w2-18.sh` + `mutation-checks.yml` job | `2edd693b3d71a482b1fd0ab56d130f55d4ad62c3` | [`52725734508`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725734508) | 16/16 `success`. `Kernel build rules (fixture)` (`163182576899`): `toolchain-check: OK`, `check-w2-o10 selftest: PASS`, `check-w2-o10: PASS`. Timer ratios: `qemu64/debug` `0.999964` (`10.000178`/`10.000538 s`), `max/debug` `0.999957` (`10.000124`/`10.000554 s`), `qemu64/release` `0.999945` (`10.000049`/`10.000600 s`), `max/release` `0.999941` (`10.009994`/`10.010584 s`). Post-merge `main` run [`52726094691`](https://github.com/gerazayisti/kamos-nt/actions/runs/52726094691) (`2d3386a`): `cancelled` | CI only (Linux, TCG) |
| PR #34 (`658b1ca`): forbid secondary VGA write `#PF` in `tests/hal/idmap-removed.manifest` | `e6f7a7d68ca5683cc221e55703f15b663ec2c1c8` | [`52725948934`](https://github.com/gerazayisti/kamos-nt/actions/runs/52725948934) | 16/16 `success`. `Kernel build rules (fixture)` (`163183295016`): `toolchain-check: OK`, `check-w2-o10 selftest: PASS`, `check-w2-o10: PASS`. Timer ratios: `qemu64/debug` `0.999963` (`10.010070`/`10.010440 s`), `max/debug` `0.999975` (`10.000205`/`10.000453 s`), `qemu64/release` `0.999980` (`10.000203`/`10.000403 s`), `max/release` `0.999975` (`10.000188`/`10.000443 s`). Post-merge `main` run [`52726434649`](https://github.com/gerazayisti/kamos-nt/actions/runs/52726434649) (`658b1ca`): `cancelled` | CI only (Linux, TCG) |

## Wave 2 PR #36 CI run (RFC-0003 cleanup and `mm mutex_pool_rank`), 2026-12-30

PR #36 (`agent/a04/w2-rfc0003-cleanup`, head `ebfcf385db1342c65f861ba619e99f0729faa91d`) merged into `main` at `6632578ea2db547c789d4aaabe8a78bc4da1f99c`. Removes the no-op `MmKernelSetSpaceLock` compatibility stub, syncs `docs/architecture/memory.md`, and adds the in-kernel `mm mutex_pool_rank` test (60 total `all` tests). Evidence below is **CI only (Linux) — not WSL2 or hardware**, not KVM, and not an independent local A10 replay.

| Criterion | Run / commit | Observed result | Label |
|---|---|---|---|
| PR #36 full matrix | [`52726107305`](https://github.com/gerazayisti/kamos-nt/actions/runs/52726107305) (`ebfcf38`) | 16/16 `success`. `Kernel build rules (fixture)` (`163183816365`): `toolchain-check: OK`, `check-w2-o10 selftest: PASS`, `MmInitializeKernel=1 KiPml4=1 HalpTestHoldTimerEoi=1, 1, 0`, `check-w2-o10: PASS`. `boot-*/serial.log` (4 cells): `KTEST mm mutex_pool_rank PASS`, `KTEST-END pass=60 fail=0 skip=0` | CI only (Linux) |
| `all` timer ratios (`52726107305`) | `HAL scenarios` (4 cells) | `qemu64/debug` (`163183816534`): `ratio timer start->end: guest 10.000103 s, host 10.000435 s, ratio 0.999967 (allowed 0.98..1.02)`; `max/debug` (`163183816671`): `guest 10.000110 s, host 10.000420 s, ratio 0.999969`; `qemu64/release` (`163183816532`): `guest 10.009963 s, host 10.010499 s, ratio 0.999946`; `max/release` (`163183816796`): `guest 10.000139 s, host 10.000406 s, ratio 0.999973` | CI only (Linux, TCG) |
| Post-merge `main` CI (snapshot) | [`52726668822`](https://github.com/gerazayisti/kamos-nt/actions/runs/52726668822) (`6632578`) / [`52727443127`](https://github.com/gerazayisti/kamos-nt/actions/runs/52727443127) (`1bb4d51`, PR #35 merge) | `52726668822` `cancelled` (superseded by `1bb4d51`), `52727443127` `in_progress` when read (not yet complete — success not claimed) | CI only (Linux; incomplete) |

Verbatim excerpts from run `52726107305` downloaded scenario artifacts (all 4 cells):

```text
# All 4 cells (scenario-all-*.log; smap=0 on qemu64, smap=1 on max):
KTEST map identity_removed PASS vga=0xffffc00000000000
KTEST mm user_copy PASS smap=0   # qemu64-debug, qemu64-release (smap=1 on max-debug, max-release)
KTEST mm mutex_pool_rank PASS
KTEST-END pass=60 fail=0 skip=0

# All 4 cells (scenario-lifecycle-10k-*.log):
KTEST sched lifecycle_10k PASS cycles=10000 reaped=10000 leaked_frames=0 leaked_blocks=0
KTEST-END pass=1 fail=0 skip=0

# idmap-removed (debug: P2=0xffffffff80105805; release: P2=0xffffffff801067c7):
EXC-PF cr2=0x00000000000b8000 present=0 write=0 user=0 rsvd=0 fetch=0
KAMOS STOP 0x00000002 UNHANDLED_EXCEPTION P1=0xe P2=0xffffffff80105805 P3=0x0 P4=0xb8000   # debug (0xffffffff801067c7 on release)
```

## Wave 2 Mutation checks CI run `52726436474` (14/14 KILLED), 2026-12-30

GitHub Actions [`Mutation checks` run `52726436474`](https://github.com/gerazayisti/kamos-nt/actions/runs/52726436474) on `main` (`workflow_dispatch`, commit `658b1cacf4814409a922e5dc83a0d82b851a757d`, PR #34 merge; `createdAt` `2026-12-30T10:00:37Z`, `updatedAt` `2026-12-30T10:02:13Z`, conclusion `success`). Inputs: `debug`, `qemu64` for KE and HAL jobs. **Evidence below is CI only (Linux) — not WSL2 or hardware**, not KVM, and not an independent local A10 replay.

| Job | ID / Artifact | Observed summary | Label |
|---|---|---|---|
| `MM mutation checks (host ASan/UBSan)` | `163184838475` / `mm-mutation-log` (`18230334278`, `mm-mutation-check.log`) | **8/8 MM mutations KILLED** (`success`) | CI only (Linux, host GCC ASan/UBSan) |
| `KE W2-19 C7 mutation checks (qemu64, debug)` | `163184838442` / `ke-mutation-log-qemu64-debug` (`18231011054`, `ke-mutation-check-debug-qemu64.log`) | **4/4 KE W2-19 C7 mutations KILLED** (`success`) | CI only (Linux, pinned cross compiler + QEMU TCG) |
| `HAL W2-18 C8 mutation checks (qemu64, debug)` | `163184838297` / `hal-w2-18-mutation-log-qemu64-debug` (`18229823673`, `hal-w2-18-mutation-check-debug-qemu64.log`) | **2/2 HAL W2-18 C8 mutations KILLED** (`success`) | CI only (Linux, pinned cross compiler + QEMU TCG) |

Verbatim lines from `mm-mutation-check.log` (`52726436474`):

```text
KILLED    no W^X check  by: pagetable
KILLED    no user-frame state check  by: pagetable
KILLED    no rollback of leaves  by: pagetable
KILLED    no pruning after rollback  by: pagetable random
KILLED    no TLB invalidation  by: pagetable
KILLED    address-space lock taken at rank 70  by: pagetable space random
KILLED    double free not detected  by: frames space
KILLED    pool trailer not checked  by: pool
```

Verbatim lines from `ke-mutation-check-debug-qemu64.log` (`52726436474`):

```text
=== MUTATION: remove DPC drain cap (profile=debug, cpu=qemu64, scenario=all) ===
KILLED    remove DPC drain cap  by: all
PROBLEM: exit 33 but 1 FAIL line(s)
PROBLEM: test dpc self_requeue_bounded is FAIL, expected PASS
VERDICT FAIL (build/debug/kamos.iso): 3 problem(s)
scenario all: FAIL (see build/debug/scenario-all-qemu64.log.out)
run-scenarios (debug, qemu64): FAIL
=== MUTATION: global shared Held[]/Depth (profile=debug, cpu=qemu64, scenario=all) ===
KILLED    global shared Held[]/Depth  by: all
PROBLEM: forbidden line /KAMOS STOP/: 'KAMOS STOP 0x00000001 ASSERTION_FAILED P1=0x21 P2=0x0 P3=0x0 P4=0x0'
PROBLEM: forbidden line /ASSERT FAILED/: 'ASSERT FAILED: self->Held[last].Rank < Rank || (self->Held[last].Rank == Rank && self->Held[last].Spin == Spin && self->Held[last].Address < (ULONG_PTR)Lock) at ntoskrnl/ke/ke_lock.c:33'
VERDICT FAIL (build/debug/kamos.iso): 7 problem(s)
scenario all: FAIL (see build/debug/scenario-all-qemu64.log.out)
run-scenarios (debug, qemu64): FAIL
=== MUTATION: skip deferred stack reap (profile=debug, cpu=qemu64, scenario=lifecycle-10k) ===
KILLED    skip deferred stack reap  by: lifecycle-10k
PROBLEM: test sched lifecycle_10k is FAIL, expected PASS
PROBLEM: no serial line matches /^KTEST sched lifecycle_10k PASS .*cycles=10000 reaped=10000 leaked_frames=0 leaked_blocks=0$/
VERDICT FAIL (build/debug/kamos.iso): 4 problem(s)
scenario lifecycle-10k: FAIL (see build/debug/scenario-lifecycle-10k-qemu64.log.out)
run-scenarios (debug, qemu64): FAIL
=== MUTATION: disable wrong-owner mutex stop (profile=debug, cpu=qemu64, scenario=mutex-wrong-owner) ===
KILLED    disable wrong-owner mutex stop  by: mutex-wrong-owner
qemu exit code: 37
PROBLEM: no serial line matches /^ASSERT FAILED: Mutex->Owner == self at ntoskrnl/ke/ke_wait\.c:[0-9]+$/
VERDICT FAIL (build/debug/kamos.iso): 1 problem(s)
scenario mutex-wrong-owner: FAIL (see build/debug/scenario-mutex-wrong-owner-qemu64.log.out)
run-scenarios (debug, qemu64): FAIL
mutation-check (debug, qemu64): ALL 4 KILLED
```

Verbatim lines from `hal-w2-18-mutation-check-debug-qemu64.log` (`52726436474`):

```text
=== MUTATION: skip pml4[0] clear (profile=debug, cpu=qemu64, scenarios=all idmap-removed) ===
  scenario 'all': FAIL (caught)
PROBLEM: test map null_guard_absent is FAIL, expected PASS
PROBLEM: test map identity_removed is FAIL, expected PASS
VERDICT FAIL (build/debug/kamos.iso): 4 problem(s)
scenario all: FAIL (see build/debug/scenario-all-qemu64.log.out)
run-scenarios (debug, qemu64): FAIL
  scenario 'idmap-removed': FAIL (caught)
PROBLEM: no serial line matches /^EXC-PF cr2=0x00000000000b8000 present=0 write=0 user=0 rsvd=0 fetch=0$/
PROBLEM: no serial line matches /^KAMOS STOP 0x00000002 UNHANDLED_EXCEPTION P1=0xe P2=0x[0-9a-f]+ P3=0x0 P4=0xb8000$/
VERDICT FAIL (build/debug/kamos.iso): 5 problem(s)
scenario idmap-removed: FAIL (see build/debug/scenario-idmap-removed-qemu64.log.out)
run-scenarios (debug, qemu64): FAIL
KILLED    skip pml4[0] clear  by: all idmap-removed
=== MUTATION: omit HalpSetVgaBase (profile=debug, cpu=qemu64, scenarios=idmap-removed) ===
  scenario 'idmap-removed': FAIL (caught)
qemu exit code: 37
PROBLEM: forbidden line /^EXC-PF cr2=0x00000000000b8000 present=0 write=1/: 'EXC-PF cr2=0x00000000000b8000 present=0 write=1 user=0 rsvd=0 fetch=0'
VERDICT FAIL (build/debug/kamos.iso): 1 problem(s)
scenario idmap-removed: FAIL (see build/debug/scenario-idmap-removed-qemu64.log.out)
run-scenarios (debug, qemu64): FAIL
KILLED    omit HalpSetVgaBase  by: idmap-removed
mutation-check-w2-18 (debug, qemu64): ALL 2 KILLED
```

Scope limits preserved: `debug` / `qemu64` only for KE C7 and HAL C8 (`release` and `max` were not dispatched in `52726436474`). On `omit HalpSetVgaBase`, `qemu exit code: 37` still matched, so the single PR #34 forbidden-line check (`/^EXC-PF cr2=0x00000000000b8000 present=0 write=1/`) is what killed that mutant. Same KE C7 caveats as `52721717522` (`global shared Held[]/Depth` debug-only; `KiCheckLockRelease` stayed active on wrong-owner stop).

## Wave 3 / Phase 5 (`W3-A06`) CI runs, 2026-12-30

Evidence below is **CI only (Linux) — not WSL2 or hardware**, not KVM, and not an independent local A10 replay. **`G-W2` remains OPEN and unsigned.** Timer band `0.98..1.02` unchanged.

| PR / Merge SHA | Head SHA | Scope | CI run(s) | Observed result | Label |
|---|---|---|---|---|---|
| PR #38 (`f3d566b`) | `ec5d9b5187801746700ce89b3080030c5edf3f66` | Dated founder sequencing waiver for `W3-A06` (`docs/coordination/tasks/W3-A06-waiver.md`; clears C1 for `W3-A06` only; `G-W2` stays OPEN) | `main` [`52746424426`](https://github.com/gerazayisti/kamos-nt/actions/runs/52746424426) | `completed` / `success` | CI only (Linux) |
| PR #39 (`46adb6f`) | `34f4a29b0903d9853b2a45ab7d8a53dfff45556f` | `ntoskrnl/ob/*`, `ntoskrnl/se/se_stub.c`, `tests/ob/host/test_ob.{c,srcs}` | PR [`52747634546`](https://github.com/gerazayisti/kamos-nt/actions/runs/52747634546) (16/16 `success`); `main` [`52748125844`](https://github.com/gerazayisti/kamos-nt/actions/runs/52748125844) (`success`) | `Host unit tests` (`163256291380`): GCC 13.3.0 & Clang 18.1.3 ASan/UBSan each `test test_ob: KTEST-END pass=7 fail=0 skip=0`, `11 program(s), 0 bad`, `test-host: PASS` (`freestanding: SKIPPED`). `W2-O10` (`163256417318`): `MmInitializeKernel=1 KiPml4=1 HalpTestHoldTimerEoi=1, 1, 0`, `check-w2-o10: PASS`. Timer ratios: `qemu64/debug` `0.999968`, `max/debug` `0.999968`, `qemu64/release` `0.999953`, `max/release` `0.999967` | CI only (Linux, TCG) |
| PR #40 (`a0e11fd`) | `94bdbd23e3c7a1ab74c092d10336c5c1e6931580` | `tests/ob/mutation-check.sh` + `ob-mutations` workflow job | PR [`52748545854`](https://github.com/gerazayisti/kamos-nt/actions/runs/52748545854) (16/16 `success`); `main` [`52749256546`](https://github.com/gerazayisti/kamos-nt/actions/runs/52749256546) (`success`) | `Kernel build rules (fixture)` (`163259584725`): `toolchain-check: OK`, `check-w2-o10 selftest: PASS`, `MmInitializeKernel=1 KiPml4=1 HalpTestHoldTimerEoi=1, 1, 0`, `check-w2-o10: PASS` | CI only (Linux, TCG) |
| PR #41 (`53a1542`) | `c8737b9c0f7b3eea4cb6206a683a4b4e0aed8a61` | In-kernel QEMU `ob` test suite (`hal/ktest/test_ob.c`, `tests/hal/all.manifest`) | PR [`52748629083`](https://github.com/gerazayisti/kamos-nt/actions/runs/52748629083) (16/16 `success`); `main` [`52750440097`](https://github.com/gerazayisti/kamos-nt/actions/runs/52750440097) (**`in_progress`** when read — success not claimed) | `W2-O10` (`163264674237`): `toolchain-check: OK`, `check-w2-o10 selftest: PASS`, `MmInitializeKernel=1 KiPml4=1 HalpTestHoldTimerEoi=1, 1, 0`, `check-w2-o10: PASS`. Timer ratios: `qemu64/debug` (`163264724722`) `0.999961` (`10.000165`/`10.000555 s`), `max/debug` (`163264674295`) `0.999958` (`10.000116`/`10.000533 s`), `qemu64/release` (`163264671500`) `0.999967` (`10.000112`/`10.000446 s`), `max/release` (`163264674728`) `0.999938` (`10.000166`/`10.000785 s`) | CI only (Linux, TCG; `main` run incomplete) |

Verbatim excerpts from PR #39 (`52747634546`, job `163256291380`):

```text
== [gcc] gcc (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0
test test_ob: KTEST-END pass=7 fail=0 skip=0
tests [gcc]: 11 program(s), 0 bad
== [clang] Ubuntu clang version 18.1.3 (1ubuntu1)
test test_ob: KTEST-END pass=7 fail=0 skip=0
tests [clang]: 11 program(s), 0 bad
freestanding: SKIPPED, no cross compiler at /home/runner/opt/cross/bin/x86_64-elf-gcc
```

Verbatim excerpts from PR #41 (`52748629083`, downloaded scenario and boot artifacts across all 4 cells):

```text
# All 4 cells (scenario-all-*.log and boot-*/serial.log):
KTEST ob handles PASS leaked_blocks=0 cycles=128 close_calls=130
KTEST ob deferred_delete PASS leaked_blocks=0 deleted=1 worker=1
KTEST ob access_dup PASS leaked_blocks=0 dup_orders=2
KTEST ob namespace PASS leaked_blocks=0 entries=3
KTEST-END pass=64 fail=0 skip=0

# All 4 cells (scenario-lifecycle-10k-*.log):
KTEST sched lifecycle_10k PASS cycles=10000 reaped=10000 leaked_frames=0 leaked_blocks=0
KTEST-END pass=1 fail=0 skip=0
```

## Wave 3 Mutation checks CI run `52749258329` (19/19 KILLED), 2026-12-30

GitHub Actions [`Mutation checks` run `52749258329`](https://github.com/gerazayisti/kamos-nt/actions/runs/52749258329) on `main` (`workflow_dispatch`, commit `a0e11fdf288401fed7f0b104186e0d1310bd2d0c`, PR #40 merge; `createdAt` `2026-12-30T12:23:47Z`, `updatedAt` `2026-12-30T12:36:46Z`, conclusion `success`). Inputs: `debug`, `qemu64` for KE/HAL jobs; host ASan/UBSan for MM and OB jobs. **Evidence below is CI only (Linux) — not WSL2 or hardware**, not KVM, and not an independent local A10 replay.

| Job | ID / Artifact | Observed summary | Label |
|---|---|---|---|
| `OB W3-A06 C8 mutation checks (host ASan/UBSan)` | `163268278914` / `ob-mutation-log` (`18239692794`, `ob-mutation-check.log`) | **5/5 OB W3-A06 C8 mutations KILLED** (`success`) | CI only (Linux, host GCC ASan/UBSan) |
| `MM mutation checks (host ASan/UBSan)` | `163268268842` / `mm-mutation-log` (`18239912322`, `mm-mutation-check.log`) | **8/8 MM mutations KILLED** (`success`) | CI only (Linux, host GCC ASan/UBSan) |
| `KE W2-19 C7 mutation checks (qemu64, debug)` | `163268187134` / `ke-mutation-log-qemu64-debug` (`18240496600`, `ke-mutation-check-debug-qemu64.log`) | **4/4 KE W2-19 C7 mutations KILLED** (`success`) | CI only (Linux, pinned cross compiler + QEMU TCG) |
| `HAL W2-18 C8 mutation checks (qemu64, debug)` | `163268183423` / `hal-w2-18-mutation-log-qemu64-debug` (`18241950157`, `hal-w2-18-mutation-check-debug-qemu64.log`) | **2/2 HAL W2-18 C8 mutations KILLED** (`success`) | CI only (Linux, pinned cross compiler + QEMU TCG) |

Verbatim `ob-mutation-check.log` (`52749258329`):

```text
BASELINE  PASS  (KTEST-END pass=7 fail=0 skip=0)
KILLED    remove generation check  by: ob/ob_handles ob/ob_deferred_delete ob/ob_access_dup ob/ob_inherit ob/ob_namespace
KILLED    remove DesiredAccess check  by: ob/ob_access_dup ob/ob_inherit ob/ob_namespace
KILLED    skip ascending address order in ObiDuplicateHandle  by: ob/ob_access_dup
KILLED    invoke DeleteProcedure at DISPATCH_LEVEL  by: sanitizer/crash (rc=98: tests/ob/host/test_ob.c:627:15: runtime error: load of null pointer of type 'struct KWORK_ITEM')
KILLED    remove ValidAccessMask check in ObiInsertHandle  by: ob/ob_access_dup
mutation-check (host gcc): 5/5 KILLED
```

Verbatim summaries from `mm-mutation-check.log`, `ke-mutation-check-debug-qemu64.log`, and `hal-w2-18-mutation-check-debug-qemu64.log` (`52749258329`):

```text
# mm-mutation-check.log (8/8 KILLED):
KILLED    no W^X check  by: pagetable
KILLED    no user-frame state check  by: pagetable
KILLED    no rollback of leaves  by: pagetable
KILLED    no pruning after rollback  by: pagetable random
KILLED    no TLB invalidation  by: pagetable
KILLED    address-space lock taken at rank 70  by: pagetable space random
KILLED    double free not detected  by: frames space
KILLED    pool trailer not checked  by: pool

# ke-mutation-check-debug-qemu64.log (4/4 KILLED):
KILLED    remove DPC drain cap  by: all
KILLED    global shared Held[]/Depth  by: all
KILLED    skip deferred stack reap  by: lifecycle-10k
KILLED    disable wrong-owner mutex stop  by: mutex-wrong-owner
mutation-check (debug, qemu64): ALL 4 KILLED

# hal-w2-18-mutation-check-debug-qemu64.log (2/2 KILLED):
KILLED    skip pml4[0] clear  by: all idmap-removed
KILLED    omit HalpSetVgaBase  by: idmap-removed
PROBLEM: forbidden line /^EXC-PF cr2=0x00000000000b8000 present=0 write=1/: 'EXC-PF cr2=0x00000000000b8000 present=0 write=1 user=0 rsvd=0 fetch=0'
mutation-check-w2-18 (debug, qemu64): ALL 2 KILLED
```

Scope limits preserved: `debug` / `qemu64` only for KE C7 and HAL C8 (`release` and `max` were not dispatched); `OB` mutations ran on host GCC ASan/UBSan only. Same KE C7 caveats (`global shared Held[]/Depth` debug-only; `KiCheckLockRelease` stayed active on wrong-owner stop) and `omit HalpSetVgaBase` observation (`qemu exit code: 37`, killed by PR #34 forbidden-line check).

## Wave 3 / Phase 6 (`W3-A07`) CI runs, 2026-12-30

Evidence below is **CI only (Linux) — not WSL2 or hardware**, not KVM, and not an independent local A10 replay. **`G-W2` and `G-W3` remain OPEN and unsigned.** Timer band `0.98..1.02` unchanged.

| PR / Merge SHA | Head SHA | Scope | PR CI / `main` CI | Observed result | Label |
|---|---|---|---|---|---|
| PR #43 (`216dfcc`) | `7c702ec78f6d4f39621023755779bec188efccc3` | Separate dated founder sequencing waiver (`docs/coordination/tasks/W3-A07-waiver.md`; clears `W3-A07` C1; `G-W2` stays OPEN) | PR [`52752472821`](https://github.com/gerazayisti/kamos-nt/actions/runs/52752472821) (16/16 `success`); `main` [`52754248822`](https://github.com/gerazayisti/kamos-nt/actions/runs/52754248822) (`cancelled`) | Docs-only waiver merged before any `W3-A07` code | CI only (Linux) |
| PR #44 (`b64281c`) | `784381cc102dacb737b1897bbe0954ff0cc30968` | Slice 2 arch & scheduler plumbing (`swapgs`, `TSS.RSP0`, `KiCpuSyscallData`, `CR0.EM`/`CR4.OSFXSR=0`, `ADR-0013` rule 3 hooks, `MmSwitchAddressSpace`) | PR [`52754837247`](https://github.com/gerazayisti/kamos-nt/actions/runs/52754837247) (16/16 `success`); `main` [`52755498275`](https://github.com/gerazayisti/kamos-nt/actions/runs/52755498275) (`cancelled`) | 16/16 PR jobs `success` | CI only (Linux, TCG) |
| PR #45 (`60e0c6a`) | `859fee8f9064fb179dfc0a7e73c389533cb93506` | Slice 1 parsers (`sdk/syscalls/table.def`, `ps_initrd.c`, `ps_elf.c`, `ps_scdecode.c`, `tests/ps/host/test_ps.{c,srcs}`) | PR [`52754920095`](https://github.com/gerazayisti/kamos-nt/actions/runs/52754920095) (16/16 `success`); `main` [`52756713197`](https://github.com/gerazayisti/kamos-nt/actions/runs/52756713197) (16/16 `success`) | `Host unit tests`: GCC 13.3.0 & Clang 18.1.3 ASan/UBSan each `test test_ps: KTEST-END pass=8 fail=0 skip=0`, `12 program(s), 0 bad`, `test-host: PASS` (`freestanding: SKIPPED`) | CI only (Linux, TCG) |
| PR #46 (`f7df27f`) | `6948ffd1413635da3d1e09f6b26bcf25302fdb16` | Slices 3–4 (`ps_kernel.h`, `ps_process.c`, `arch/x86_64/syscall/entry.asm`, `ps_syscall.c`, `PspInitSyscallMsrs()`) | PR [`52757507033`](https://github.com/gerazayisti/kamos-nt/actions/runs/52757507033) (16/16 `success`); `main` [`52759414381`](https://github.com/gerazayisti/kamos-nt/actions/runs/52759414381) (16/16 `success`) | 16/16 PR & `main` jobs `success` | CI only (Linux, TCG) |
| PR #47 (`50ee6ae`) | `5f67dfe03670d80e0a6b5378816a67678e951d13` | `tests/ps/mutation-check.sh` + `ps-host-mutations` / `ps-qemu-mutations` workflow jobs | PR [`52759882127`](https://github.com/gerazayisti/kamos-nt/actions/runs/52759882127) (16/16 `success`); `main` [`52760341824`](https://github.com/gerazayisti/kamos-nt/actions/runs/52760341824) (16/16 `success`) | 16/16 PR & `main` jobs `success` | CI only (Linux, TCG) |
| PR #48 (`81db7de`) | `7710e79e0e3a0ab092fedef134e3e72e8a442876` | Slice 5 ring-3 user ELF64 suite, initrd packing, QEMU `ps` tests (`hello.asm`, `user.ld`, `hal/ktest/test_ps.c`, `Makefile`, `tests/hal/all.manifest`) | PR [`52760289781`](https://github.com/gerazayisti/kamos-nt/actions/runs/52760289781) (16/16 `success`); `main` [`52760743297`](https://github.com/gerazayisti/kamos-nt/actions/runs/52760743297) (16/16 `success`) | `Host unit tests` (`163299020945`): `test_ps` 8/8 GCC+Clang. `W2-O10` (`163299176564`): `MmInitializeKernel=1 KiPml4=1 HalpTestHoldTimerEoi=1, 1, 0`, `check-w2-o10: PASS`. Timer ratios: `qemu64/debug` (`163299176826`) `0.999964` (`10.000086`/`10.000444 s`), `max/debug` (`163299176767`) `0.999985` (`10.000281`/`10.000432 s`), `qemu64/release` (`163299176709`) `0.999961` (`10.000106`/`10.000499 s`), `max/release` (`163299176970`) `0.999979` (`10.000161`/`10.000370 s`) | CI only (Linux, TCG) |

Verbatim excerpts from PR #45 (`52754920095`, `Host unit tests`):

```text
== [gcc] gcc (Ubuntu 13.3.0-6ubuntu2~24.04.1) 13.3.0
test test_ps: KTEST-END pass=8 fail=0 skip=0
tests [gcc]: 12 program(s), 0 bad
== [clang] Ubuntu clang version 18.1.3 (1ubuntu1)
test test_ps: KTEST-END pass=8 fail=0 skip=0
tests [clang]: 12 program(s), 0 bad
freestanding: SKIPPED, no cross compiler at /home/runner/opt/cross/bin/x86_64-elf-gcc
test-host: PASS
```

Verbatim excerpts from PR #48 (`52760289781`, downloaded scenario and boot artifacts across all 4 cells):

```text
# All 4 cells (scenario-all-*.log; boot-*/serial.log also print all 6 KTEST ps lines and KTEST-END pass=70 fail=0 skip=0):
KTEST ps abi PASS segs=2 stubs=6 entry=0x140000000
PS-RING3-OK
KTEST ps syscall_ok PASS leaked_blocks=0 exit=0x0 syscalls=11 stack_sum=660
KTEST ps syscall_badptr PASS leaked_blocks=0 exit=0x0 syscalls=4
SYSRET reject rip=0x0000800000000000 action=terminate_process
SYSRET reject rip=0xffffffff80000000 action=terminate_process
KTEST ps sysret_canon PASS leaked_blocks=0 rejected=2 iret_forced=3
EXC v=14 err=0x6 rip=0x0000000140000006 cs=0x2b rflags=0x246 rsp=0x00007ffff0004fc0 cr2=0x0000000000000000 irql=0 name=PF action=terminate_process
KTEST ps user_pf PASS leaked_blocks=0 exit=0xc0000005
KTEST ps lifecycle PASS leaked_blocks=0 exit_a=0x41 exit_b=0x42
KTEST-END pass=70 fail=0 skip=0

# All 4 cells (scenario-lifecycle-10k-*.log):
KTEST sched lifecycle_10k PASS cycles=10000 reaped=10000 leaked_frames=0 leaked_blocks=0
KTEST-END pass=1 fail=0 skip=0
```

## Wave 3 Mutation checks CI run `52760744766` (26/26 executions KILLED), 2026-12-30

GitHub Actions [`Mutation checks` run `52760744766`](https://github.com/gerazayisti/kamos-nt/actions/runs/52760744766) on `main` (`workflow_dispatch`, commit `81db7decdc8184821760aa028d1d2d20f9e93521`, PR #48 merge; `createdAt` `2026-12-30T13:33:39Z`, `updatedAt` `2026-12-30T13:35:46Z`, conclusion `success`, **6/6 jobs `success`**). Inputs: `debug`, `max` for QEMU jobs; host ASan/UBSan for MM, OB, and PS-host jobs. Total: **26/26 mutation executions `KILLED`** (`8` MM + `5` OB + `4` KE + `2` HAL + `2` PS-host [`M1`, `M3-host`] + `5` PS-QEMU [`M2`, `M3-kernel`, `M4`, `M5`, `M6`], covering all six distinct PS mutants `M1`–`M6` with `M3` checked on both host and kernel) plus `check-ktest0: PASS` in both PS jobs. **Evidence below is CI only (Linux) — not WSL2 or hardware**, not KVM, and not an independent local A10 replay.

| Job | ID / Artifact | Observed summary | Label |
|---|---|---|---|
| `MM mutation checks (host ASan/UBSan)` | `163300563527` / `mm-mutation-log` (`18245606712`) | **8/8 MM mutations KILLED** (`success`) | CI only (Linux, host GCC ASan/UBSan) |
| `OB W3-A06 C8 mutation checks (host ASan/UBSan)` | `163300563411` / `ob-mutation-log` (`18243694079`) | **5/5 OB W3-A06 C8 mutations KILLED** (`success`) | CI only (Linux, host GCC ASan/UBSan) |
| `KE W2-19 C7 mutation checks (max, debug)` | `163300563518` / `ke-mutation-log-max-debug` (`18244727342`) | **4/4 KE W2-19 C7 mutations KILLED** (`success`) | CI only (Linux, pinned cross compiler + QEMU TCG `max`) |
| `HAL W2-18 C8 mutation checks (max, debug)` | `163300563149` / `hal-w2-18-mutation-log-max-debug` (`18244088467`) | **2/2 HAL W2-18 C8 mutations KILLED** (`success`) | CI only (Linux, pinned cross compiler + QEMU TCG `max`) |
| `PS W3-A07 C9 host mutations (ASan/UBSan)` | `163300563535` / `ps-host-mutation-log` (`18245192862`) | **2/2 PS host mutations KILLED** (`M1`, `M3-host`) + **`check-ktest0: PASS`** (host-freestanding GCC) | CI only (Linux, host GCC ASan/UBSan) |
| `PS W3-A07 C9 QEMU mutations (max, debug)` | `163300563687` / `ps-qemu-mutation-log-max-debug` (`18244919379`) | **5/5 PS QEMU mutations KILLED** (`M2`, `M3-kernel`, `M4`, `M5`, `M6`) + **`check-ktest0: PASS`** (cross `x86_64-elf-gcc`) | CI only (Linux, pinned cross compiler + QEMU TCG `max`) |

Verbatim `ps-host-mutation-check.log` (`52760744766`):

```text
BASELINE  PASS  (KTEST-END pass=8 fail=0 skip=0)
KILLED    M1: omit rax >> 32 check  by: ps/test_scdecode_table_and_rax
KILLED    M3-host: bypass PsSyscallValidateReturnRip  by: ps/test_scdecode_rip_rflags_and_stub
mutation-check (host gcc): 2/2 KILLED
=== KAMOS_KTEST=0 gate check (host-freestanding gcc (cross compiler absent)) ===
PASS  nm KAMOS_KTEST=0: zero test symbols in ps_syscall.o and ps_scdecode.o
PASS  nm KAMOS_KTEST=1 positive control: found PspHandleTestSyscall PspSetSyscallTestState PspQuerySyscallStats PspForceIret PspSyscallStats
PASS  host test_ps (-DKAMOS_KTEST=0, gcc): KTEST-END pass=8 fail=0 skip=0
check-ktest0: PASS
```

Verbatim `ps-qemu-mutation-check-debug-max.log` (`52760744766`):

```text
=== KAMOS_KTEST=0 gate check (cross /home/runner/opt/cross/bin/x86_64-elf-gcc) ===
PASS  nm KAMOS_KTEST=0: zero test symbols in ps_syscall.o and ps_scdecode.o
PASS  nm KAMOS_KTEST=1 positive control: found PspHandleTestSyscall PspSetSyscallTestState PspQuerySyscallStats PspForceIret PspSyscallStats
PASS  host test_ps (-DKAMOS_KTEST=0, gcc): KTEST-END pass=8 fail=0 skip=0
check-ktest0: PASS
=== MUTATION: M2: skip MmCopyFromUser on stack args (profile=debug, cpu=max, scenario=all) ===
KILLED    M2: skip MmCopyFromUser on stack args  by: all (cpu=max)
PROBLEM: test ps sysret_canon is FAIL, expected PASS
PROBLEM: no serial line matches /^PS-RING3-OK$/
VERDICT FAIL (build/debug/kamos.iso): 6 problem(s)
scenario all: FAIL (see build/debug/scenario-all-max.log.out)
run-scenarios (debug, max): FAIL
=== MUTATION: M3-kernel: bypass PsSyscallValidateReturnRip call (profile=debug, cpu=max, scenario=all) ===
KILLED    M3-kernel: bypass PsSyscallValidateReturnRip call  by: all (cpu=max)
PROBLEM: no serial line matches /^SYSRET reject rip=0x0000800000000000 action=terminate_process$/
PROBLEM: no serial line matches /^SYSRET reject rip=0xffffffff80000000 action=terminate_process$/
VERDICT FAIL (build/debug/kamos.iso): 5 problem(s)
scenario all: FAIL (see build/debug/scenario-all-max.log.out)
run-scenarios (debug, max): FAIL
=== MUTATION: M4: skip ArchSetTssRsp0 in KiSwitchLocked (profile=debug, cpu=max, scenario=all) ===
KILLED    M4: skip ArchSetTssRsp0 in KiSwitchLocked  by: all (cpu=max)
PROBLEM: required test ps lifecycle is missing
PROBLEM: forbidden line /KAMOS STOP/: 'KAMOS STOP 0x00000002 UNHANDLED_EXCEPTION P1=0xe P2=0xffff800000183000 P3=0x11 P4=0xffff800000183000'
VERDICT FAIL (build/debug/kamos.iso): 5 problem(s)
scenario all: FAIL (see build/debug/scenario-all-max.log.out)
run-scenarios (debug, max): FAIL
=== MUTATION: M5: skip MmSwitchAddressSpace in KiSwitchLocked (profile=debug, cpu=max, scenario=all) ===
KILLED    M5: skip MmSwitchAddressSpace in KiSwitchLocked  by: all (cpu=max)
PROBLEM: no serial line matches /^SYSRET reject rip=0x0000800000000000 action=terminate_process$/
PROBLEM: no serial line matches /^SYSRET reject rip=0xffffffff80000000 action=terminate_process$/
VERDICT FAIL (build/debug/kamos.iso): 9 problem(s)
scenario all: FAIL (see build/debug/scenario-all-max.log.out)
run-scenarios (debug, max): FAIL
=== MUTATION: M6: remove stac/clac in MiUserCopyRaw (SMAP) (profile=debug, cpu=max, scenario=all) ===
KILLED    M6: remove stac/clac in MiUserCopyRaw (SMAP)  by: all (cpu=max)
PROBLEM: test ps lifecycle is FAIL, expected PASS
PROBLEM: no serial line matches /^PS-RING3-OK$/
VERDICT FAIL (build/debug/kamos.iso): 6 problem(s)
scenario all: FAIL (see build/debug/scenario-all-max.log.out)
run-scenarios (debug, max): FAIL
mutation-check (debug, max): 5/5 KILLED
```

Verbatim summaries from `mm-mutation-check.log`, `ob-mutation-check.log`, `ke-mutation-check-debug-max.log`, and `hal-w2-18-mutation-check-debug-max.log` (`52760744766`):

```text
# mm-mutation-check.log: 8/8 KILLED (no W^X check; no user-frame state check; no rollback of leaves;
#   no pruning after rollback; no TLB invalidation; address-space lock taken at rank 70;
#   double free not detected; pool trailer not checked)

# ob-mutation-check.log:
BASELINE  PASS  (KTEST-END pass=7 fail=0 skip=0)
KILLED    remove generation check  by: ob/ob_handles ob/ob_deferred_delete ob/ob_access_dup ob/ob_inherit ob/ob_namespace
KILLED    remove DesiredAccess check  by: ob/ob_access_dup ob/ob_inherit ob/ob_namespace
KILLED    skip ascending address order in ObiDuplicateHandle  by: ob/ob_access_dup
KILLED    invoke DeleteProcedure at DISPATCH_LEVEL  by: sanitizer/crash (rc=98: tests/ob/host/test_ob.c:627:15: runtime error: load of null pointer of type 'struct KWORK_ITEM')
KILLED    remove ValidAccessMask check in ObiInsertHandle  by: ob/ob_access_dup
mutation-check (host gcc): 5/5 KILLED

# ke-mutation-check-debug-max.log:
KILLED    remove DPC drain cap  by: all
KILLED    global shared Held[]/Depth  by: all
KILLED    skip deferred stack reap  by: lifecycle-10k
KILLED    disable wrong-owner mutex stop  by: mutex-wrong-owner
mutation-check (debug, max): ALL 4 KILLED

# hal-w2-18-mutation-check-debug-max.log:
KILLED    skip pml4[0] clear  by: all idmap-removed
PROBLEM: forbidden line /^EXC-PF cr2=0x00000000000b8000 present=0 write=1/: 'EXC-PF cr2=0x00000000000b8000 present=0 write=1 user=0 rsvd=0 fetch=0'
KILLED    omit HalpSetVgaBase  by: idmap-removed
mutation-check-w2-18 (debug, max): ALL 2 KILLED
```

Scope limits preserved: `debug` / `max` only for KE C7, HAL C8, and PS C9 QEMU mutations (`release` and `qemu64` were not dispatched in `52760744766`; note `M6` requires SMAP on `max`, and `52726436474`/`52749258329` already covered `debug`/`qemu64` for KE/HAL). Same KE C7 caveats (`global shared Held[]/Depth` debug-only; `KiCheckLockRelease` stayed active on wrong-owner stop).

## Wave 3 Mutation checks CI run 52762269953 (release/max: 25/26 KILLED, 1/26 debug-only SURVIVED), 2026-12-30

GitHub Actions [`Mutation checks` run `52762269953`](https://github.com/gerazayisti/kamos-nt/actions/runs/52762269953) on `main` (`workflow_dispatch`, commit `5f55fbf86b3e7d15dd38b187d9b9f9d9f2ca418d`, PR #49 merge; `createdAt` `2026-12-30T13:42:47Z`, `updatedAt` `2026-12-30T13:45:01Z`). Inputs: `profile=release`, `cpu=max` for QEMU jobs; host ASan/UBSan for MM, OB, and PS-host jobs. GitHub Actions reported `conclusion: success` (**6/6 jobs `success`**), **but job `163305766136` (`KE W2-19`) is a false green**: `tests/ke/mutation-check.sh` reported `SURVIVED  global shared Held[]/Depth (scenario 'all' still passed)` and `mutation-check (release, max): SURVIVORS DETECTED` (`exit 1`), yet the job succeeded because all 6 jobs ran under `shell: /usr/bin/bash -e {0}` (without `pipefail`) and piped their mutation script through `2>&1 | tee ...`. Actual total: **25/26 mutation executions `KILLED`, 1/26 `SURVIVED`** (`8` MM + `5` OB + `2` HAL + `2` PS-host + `5` PS-QEMU + `3/4` KE `KILLED`, `1/4` KE `SURVIVED`), plus `check-ktest0: PASS` in both PS jobs. **Evidence below is CI only (Linux, TCG / host ASan/UBSan) — NOT WSL2, NOT hardware**, not KVM, and not an independent local A10 replay.

| Job | ID / Artifact | Observed summary | Label |
|---|---|---|---|
| `MM mutation checks (host ASan/UBSan)` | `163305765559` / `mm-mutation-log` (`18245287931`) | **8/8 MM mutations KILLED** (`success`) | CI only (Linux, host GCC ASan/UBSan) |
| `OB W3-A06 C8 mutation checks (host ASan/UBSan)` | `163305765939` / `ob-mutation-log` (`18244543787`) | **5/5 OB W3-A06 C8 mutations KILLED** (`success`) | CI only (Linux, host GCC ASan/UBSan) |
| `HAL W2-18 C8 mutation checks (max, release)` | `163305765849` / `hal-w2-18-mutation-log-max-release` (`18245982482`) | **2/2 HAL W2-18 C8 mutations KILLED** (`success`) | CI only (Linux, pinned cross compiler + QEMU TCG `max`) |
| `PS W3-A07 C9 host mutations (ASan/UBSan)` | `163305766012` / `ps-host-mutation-log` (`18245279584`) | **2/2 PS host mutations KILLED** (`M1`, `M3-host`) + **`check-ktest0: PASS`** (host-freestanding GCC) | CI only (Linux, host GCC ASan/UBSan) |
| `PS W3-A07 C9 QEMU mutations (max, release)` | `163305765864` / `ps-qemu-mutation-log-max-release` (`18246471069`) | **5/5 PS QEMU mutations KILLED** (`M2`, `M3-kernel`, `M4`, `M5`, `M6`) + **`check-ktest0: PASS`** (cross `x86_64-elf-gcc`) | CI only (Linux, pinned cross compiler + QEMU TCG `max`) |
| `KE W2-19 C7 mutation checks (max, release)` | `163305766136` / `ke-mutation-log-max-release` (`18246330675`) | **3/4 KILLED, 1/4 SURVIVED** (`global shared Held[]/Depth`, debug-only `KAMOS_DEBUG=1` lock tracking; job falsely reported `success` due to `| tee` without `pipefail`) | CI only (Linux, pinned cross compiler + QEMU TCG `max`) |

Verbatim `ke-mutation-check-release-max.log` (`52762269953`, downloaded via `gh run download 52762269953 -R gerazayisti/kamos-nt`):

```text
=== MUTATION: remove DPC drain cap (profile=release, cpu=max, scenario=all) ===
KILLED    remove DPC drain cap  by: all
PROBLEM: exit 33 but 1 FAIL line(s)
PROBLEM: test dpc self_requeue_bounded is FAIL, expected PASS
VERDICT FAIL (build/release/kamos.iso): 3 problem(s)
scenario all: FAIL (see build/release/scenario-all-max.log.out)
run-scenarios (release, max): FAIL
=== MUTATION: global shared Held[]/Depth (profile=release, cpu=max, scenario=all) ===
SURVIVED  global shared Held[]/Depth (scenario 'all' still passed)
=== MUTATION: skip deferred stack reap (profile=release, cpu=max, scenario=lifecycle-10k) ===
KILLED    skip deferred stack reap  by: lifecycle-10k
PROBLEM: test sched lifecycle_10k is FAIL, expected PASS
PROBLEM: no serial line matches /^KTEST sched lifecycle_10k PASS .*cycles=10000 reaped=10000 leaked_frames=0 leaked_blocks=0$/
VERDICT FAIL (build/release/kamos.iso): 4 problem(s)
scenario lifecycle-10k: FAIL (see build/release/scenario-lifecycle-10k-max.log.out)
run-scenarios (release, max): FAIL
=== MUTATION: disable wrong-owner mutex stop (profile=release, cpu=max, scenario=mutex-wrong-owner) ===
KILLED    disable wrong-owner mutex stop  by: mutex-wrong-owner
PROBLEM: exit 37 (bug check) but a KTEST-END line is present
PROBLEM: no serial line matches /^KAMOS STOP 0x00000001 ASSERTION_FAILED P1=0x[0-9a-f]+ P2=0x[0-9a-f]+ P3=0x[0-9a-f]+ P4=0x0$/
VERDICT FAIL (build/release/kamos.iso): 3 problem(s)
scenario mutex-wrong-owner: FAIL (see build/release/scenario-mutex-wrong-owner-max.log.out)
run-scenarios (release, max): FAIL
mutation-check (release, max): SURVIVORS DETECTED
```

Verbatim summaries from the other 5 downloaded logs (`52762269953`):

```text
# mm-mutation-check.log:
KILLED    no W^X check  by: pagetable
KILLED    no user-frame state check  by: pagetable
KILLED    no rollback of leaves  by: pagetable
KILLED    no pruning after rollback  by: pagetable random
KILLED    no TLB invalidation  by: pagetable
KILLED    address-space lock taken at rank 70  by: pagetable space random
KILLED    double free not detected  by: frames space
KILLED    pool trailer not checked  by: pool

# ob-mutation-check.log:
BASELINE  PASS  (KTEST-END pass=7 fail=0 skip=0)
KILLED    remove generation check  by: ob/ob_handles ob/ob_deferred_delete ob/ob_access_dup ob/ob_inherit ob/ob_namespace
KILLED    remove DesiredAccess check  by: ob/ob_access_dup ob/ob_inherit ob/ob_namespace
KILLED    skip ascending address order in ObiDuplicateHandle  by: ob/ob_access_dup
KILLED    invoke DeleteProcedure at DISPATCH_LEVEL  by: sanitizer/crash (rc=98: tests/ob/host/test_ob.c:627:15: runtime error: load of null pointer of type 'struct KWORK_ITEM')
KILLED    remove ValidAccessMask check in ObiInsertHandle  by: ob/ob_access_dup
mutation-check (host gcc): 5/5 KILLED

# hal-w2-18-mutation-check-release-max.log:
KILLED    skip pml4[0] clear  by: all idmap-removed
PROBLEM: forbidden line /^EXC-PF cr2=0x00000000000b8000 present=0 write=1/: 'EXC-PF cr2=0x00000000000b8000 present=0 write=1 user=0 rsvd=0 fetch=0'
KILLED    omit HalpSetVgaBase  by: idmap-removed
mutation-check-w2-18 (release, max): ALL 2 KILLED

# ps-host-mutation-check.log:
BASELINE  PASS  (KTEST-END pass=8 fail=0 skip=0)
KILLED    M1: omit rax >> 32 check  by: ps/test_scdecode_table_and_rax
KILLED    M3-host: bypass PsSyscallValidateReturnRip  by: ps/test_scdecode_rip_rflags_and_stub
mutation-check (host gcc): 2/2 KILLED
=== KAMOS_KTEST=0 gate check (host-freestanding gcc (cross compiler absent)) ===
PASS  nm KAMOS_KTEST=0: zero test symbols in ps_syscall.o and ps_scdecode.o
PASS  nm KAMOS_KTEST=1 positive control: found PspHandleTestSyscall PspSetSyscallTestState PspQuerySyscallStats PspForceIret PspSyscallStats
PASS  host test_ps (-DKAMOS_KTEST=0, gcc): KTEST-END pass=8 fail=0 skip=0
check-ktest0: PASS

# ps-qemu-mutation-check-release-max.log:
=== KAMOS_KTEST=0 gate check (cross /home/runner/opt/cross/bin/x86_64-elf-gcc) ===
PASS  nm KAMOS_KTEST=0: zero test symbols in ps_syscall.o and ps_scdecode.o
PASS  nm KAMOS_KTEST=1 positive control: found PspHandleTestSyscall PspSetSyscallTestState PspQuerySyscallStats PspForceIret PspSyscallStats
PASS  host test_ps (-DKAMOS_KTEST=0, gcc): KTEST-END pass=8 fail=0 skip=0
check-ktest0: PASS
KILLED    M2: skip MmCopyFromUser on stack args  by: all (cpu=max)
KILLED    M3-kernel: bypass PsSyscallValidateReturnRip call  by: all (cpu=max)
KILLED    M4: skip ArchSetTssRsp0 in KiSwitchLocked  by: all (cpu=max)
KILLED    M5: skip MmSwitchAddressSpace in KiSwitchLocked  by: all (cpu=max)
KILLED    M6: remove stac/clac in MiUserCopyRaw (SMAP)  by: all (cpu=max)
mutation-check (release, max): 5/5 KILLED
```

Root cause, masking bug, and audit of prior run `52760744766`:

- **Why `global shared Held[]/Depth` survived under `release`:** In `ntoskrnl/ke/ke_lock.c` (lines 14–61), `KiInitThreadLockState`, `KiCheckLockAcquire`, `KiCheckLockRelease`, and `KiCurrentLockDepth` (all occurrences of `KTHREAD *self = KeGetCurrentThread();`) are guarded by `#if KAMOS_DEBUG`. Under `profile=release` (`KAMOS_DEBUG=0`), the mutation edits compiled-out lines and is a binary no-op, so scenario `all` passes.
- **Why job `163305766136` reported `success`:** Every job in `52762269953` ran with `shell: /usr/bin/bash -e {0}` (verified in `gh run view 52762269953 --job <id> --log` for all 6 jobs) and piped the mutation script into `2>&1 | tee ...`. Without `pipefail`, `tee`'s exit status `0` masked `tests/ke/mutation-check.sh`'s exit status `1`.
- **Prior run `52760744766` (`debug`/`max`) unaffected in outcome:** Although KE job `163300563518` in `52760744766` also ran with `shell: /usr/bin/bash -e {0}`, downloading all 6 artifacts from `52760744766` and scanning for `SURVIVED|SURVIVORS|BUILD-ERROR|MUTATION-NOT-APPLIED` returned zero hits: logs explicitly show `mutation-check (debug, max): ALL 4 KILLED` (KE), `mutation-check-w2-18 (debug, max): ALL 2 KILLED` (HAL), `mutation-check (host gcc): 5/5 KILLED` (OB), `mutation-check (host gcc): 2/2 KILLED` + `check-ktest0: PASS` (PS host), `mutation-check (debug, max): 5/5 KILLED` + `check-ktest0: PASS` (PS QEMU), and 8/8 `KILLED` lines in `mm-mutation-check.log` (`tests/mm/mutation-check.sh` emits no summary line).
- **Fix (this branch):** `.github/workflows/mutation-checks.yml` adds workflow-level `defaults.run.shell: bash` and explicit `set -o pipefail` at the top of each mutation `run:` step piping to `tee` across all 6 jobs. `.github/workflows/ci.yml` was audited and has no shell pipes (`|`). `tests/ke/mutation-check.sh` is **not** weakened: the `release` survivor remains visible as a failing result until A01/A10 explicitly change policy for debug-only mutations. `mutation-checks.yml` was not re-dispatched yet.

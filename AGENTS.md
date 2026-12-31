<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- Copyright (c) 2026 The Kamos-NT Authors -->
# Resuming Kamos-NT work

1. Check `git status -sb` and `git log -1`. Read [CONTRIBUTING](CONTRIBUTING.md),
   [ADR-0012](docs/adr/0012-compatibility-and-clean-room.md), the latest
   [gate](docs/reports/gate-wave1.md), and the [board](docs/coordination/BOARD.md).
   Do not treat historical Wave 1 task rows as current assignments.
2. Pick one unblocked task in your [ownership area](docs/coordination/OWNERS.md).
   Read your inbox, the subsystem status and the
   [Wave 2 handoff](docs/coordination/tasks/W2-A01.md). Use a separate worktree.
   Request cross-owner changes through the owner's inbox. Get A01 acceptance of
   the [methodology](docs/coordination/methodology/README.md) before coding.
3. On a Windows workstation use **WSL2, Ubuntu 24.04**, in `~/src/kamos-nt`
   on Linux storage. Do not run the build or tests in Windows or `/mnt/c`.
   A native Ubuntu cloud VM can run the [same commands](README.md#build);
   label its results as Linux, never as WSL2 or hardware verification.
4. Run the tests appropriate to the change. For boot changes use the scenario
   manifests, not just `make test`. Record the commit, compiler, CPU, profile,
   commands, observed failures and skipped checks in the
   [evidence log](docs/testing/evidence.md). Preserve failed runs. Leave
   independent replay to A10; do not relax thresholds or sign your own gate.
5. Update your board rows and subsystem status with evidence, blockers and the
   next action. Commit in English, push the working branch and hand it off for
   review. Do not merge your own work.
6. Never commit with an AI identity as author or committer and never add AI
   attribution trailers (`Co-authored-by:`, `Assisted-by:`, `Generated-by:`,
   `Made-with:`) naming an AI tool or bot. Enable `git config core.hooksPath .githooks`;
   CI checks this with `tools/ci/check-no-ai-attribution.sh`.

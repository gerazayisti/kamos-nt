# Kamos-NT

Kamos-NT is an independent, open-source operating system for x86-64 whose kernel
architecture is inspired by the published design of Windows NT: a hybrid kernel with an
object manager, a security reference monitor, an I/O manager and a PE image loader.
It is not Windows, contains no Microsoft code, and makes no compatibility claim beyond what
[`docs/compatibility/matrix/`](docs/compatibility/matrix/index.md) records with evidence.

**Status:** Wave 1 closed (boot, exceptions, host memory manager, CI). Wave 2 links the
memory manager to the booting kernel. See [`docs/status/`](docs/status/README.md),
[`docs/reports/gate-wave1.md`](docs/reports/gate-wave1.md) and [`docs/roadmap.md`](docs/roadmap.md).

## Build

Host: Ubuntu 24.04, native or under WSL2 (repository on the Linux file system).

On Windows, check `wsl -l -v` in PowerShell for a version 2 Ubuntu distribution.
Run the following in **Ubuntu**, not PowerShell. Keep any Windows checkout for
browsing only; use a separate Linux checkout for builds and tests, as required by
[ADR-0003](docs/adr/0003-toolchain.md). For a PR, use its head branch in both checkouts.

```sh
git clone https://github.com/gerazayisti/kamos-nt.git ~/src/kamos-nt
cd ~/src/kamos-nt
```

From the Linux checkout (skip the installation steps if already set up):

```
toolchain/install-deps.sh        # host packages
toolchain/build-cross.sh         # x86_64-elf binutils + GCC into ~/opt/cross (30-60 min)
make toolchain-check
make test-host                   # GCC and Clang with sanitizers
make iso                         # build/kamos.iso
make test                        # headless QEMU run, PASS on exit code 33
```

## Project rules

- Architecture decisions: [`docs/adr/`](docs/adr/). Interface changes go through
  [`docs/rfc/`](docs/rfc/).
- Clean-room policy: [ADR-0012](docs/adr/0012-compatibility-and-clean-room.md).
- Contributing: [`CONTRIBUTING.md`](CONTRIBUTING.md).

## License

Apache License 2.0, see [`LICENSE`](LICENSE). Boot images built by `make iso` contain
GRUB, which is distributed under GPLv3 with its own license and source.

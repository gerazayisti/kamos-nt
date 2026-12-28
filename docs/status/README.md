# Status

One file per subsystem, edited only by its owner. Labels are defined in `CONTRIBUTING.md`.
`Tested (host)` and `Tested (QEMU)` need an entry in `docs/testing/evidence.md`.

| Subsystem | Owner | File | Overall |
|---|---|---|---|
| Build and tooling | A02 | [build.md](build.md) | Tested (QEMU) |
| Boot, CPU, HAL | A03 | [hal.md](hal.md) | Tested (QEMU) |
| Memory | A04 | [mm.md](mm.md) | Implemented (kernel link); host tests remain Tested (host) |
| Kernel core, scheduler | A05 | [ke.md](ke.md) | Implemented (UP locks) |
| Objects | A06 | [ob.md](ob.md) | Planned |
| Security | A06 | [se.md](se.md) | Planned |
| Processes, syscalls | A07 | [ps.md](ps.md) | Planned |
| I/O, drivers, FS, registry | A08 | [io.md](io.md) | Planned |
| PE loader, ntdll | A09 | [pe.md](pe.md) | Planned |
| Win32 compatibility | A11 | [win32.md](win32.md) | Planned |

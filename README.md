# DOS64

DOS64 is a recreational project to build a fully 64-bit operating system for x86-64 UEFI machines. It offers the
same interface and utilities as MS-DOS and can still run 32-bit (DPMI) and 16-bit DOS applications.

## Goals

- **64-bit DOS:** single user and single task, except for TSRs, with a small and simple set of system calls.
- **UEFI as the new BIOS:** UEFI loads the system and describes the machine. After boot only UEFI runtime services are
  used, and DOS64's own drivers handle the hardware: framebuffer console, AHCI/ATAPI, PS/2 and USB input, NVMe,
  network and audio.
- **Classic configuration:** `CONFIG.SYS` and `AUTOEXEC.BAT`, including MS-DOS 6 style boot menus.
- **4DOS-compatible shell:** a command interpreter with the same command set as 4DOS.
- **Filesystems:** FAT12, FAT16, FAT32, exFAT and ISO9660 with long file names everywhere. The system can boot from
  any of them.
- **Compatibility:** 32-bit DPMI programs run natively in compatibility mode. 16-bit programs run in an integrated,
  seamless DOSBox Staging.
- **Complete utility set:** reimplementations of the programs that came with MS-DOS, PC-DOS and DR-DOS, including
  networking with SMB. DoubleSpace, DriveSpace, Stacker and a few duplicates are excluded (see the roadmap).
- **Clang SDK:** cross-compiles from a host and also runs inside DOS64.

## Documentation

- [Architecture](docs/ARCHITECTURE.md): design decisions and how the system fits together.
- [Roadmap](docs/ROADMAP.md): milestones and tasks, in priority order.
- [Testing](docs/TESTING.md): unit tests with GoogleTest and runtime tests with LEMU.
- [AGENTS.md](AGENTS.md): conventions for contributors and AI coding agents.

## License

DOS64 is free software, licensed under the GNU General Public License version 3 or (at your option) any later
version. See [LICENSE](LICENSE).
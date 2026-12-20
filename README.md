<p align="center"><img src="docs/logo/dos64-1200.png" alt="DOS64" width="600"></p>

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

## Sound in DOS programs

DOS programs run in the VDM, DOSBox Staging, whose emulated sound cards play on DOS64's sound card:

1. Load the sound card's driver in `CONFIG.SYS`, such as `DEVICE=C:\DOS64\HDA.SYS` (Intel HD Audio) or
   `DEVICE=C:\DOS64\AC97.SYS` (AC'97). `INSTALLHW` finds the drivers the machine's hardware needs and adds them.
2. Run `MIXER` to set the volumes and, with several cards, the one that plays. F2 saves them in `MIXER.INI`, and
   `MIXER /LOAD` in `AUTOEXEC.BAT` sets them at every start.

The VDM gives programs a Sound Blaster 16 (`BLASTER=A220 I7 D1 H5 T6`), an OPL3 (AdLib) at 388h, a PC speaker and an
MPU-401 at 330h, whose General MIDI music FluidSynth plays with the GeneralUser GS sound font. Other sound fonts go in
`C:\DOS64\VDM\soundfonts`, chosen with `soundfont =` in the `[fluidsynth]` section. `MIXER`'s VDM tab, or
`C:\DOS64\VDM\VDM.INI` itself, changes them for every program, and `C:\DOS64\VDM\PROGRAMS\NAME.INI` or `NAME.VDM` beside
the program for one program.

### Gravis Ultrasound

Add a Gravis Ultrasound with `[gus]` and `gus = on` in `VDM.INI` or in a program's settings. Programs then see
`ULTRASND=240,3,3,5,5` and `ULTRADIR=C:\ULTRASND`. Programs that play MIDI music through the GUS, and some games,
need the GUS's instrument patches, which DOS64 does not include:

1. Create `C:\ULTRASND` on DOS64's drive C:, which is the VDM's C: too.
2. Copy into it the whole `ULTRASND` directory of a Gravis Ultrasound driver installed from its original disks: above
   all its `MIDI` subdirectory, which holds the patches (`*.PAT`), so that they end up in `C:\ULTRASND\MIDI`.
3. To keep them elsewhere, set `ultradir = D:\GUS` (for example) in the `[gus]` section.

### Roland MT-32

Games written for a Roland MT-32 or CM-32L sound best on one. The VDM emulates them with Munt, which needs the ROMs of
a real MT-32 or CM-32L; DOS64 does not include them:

1. Put them in `C:\DOS64\VDM\mt32-roms`, named as the Munt emulator names them: `MT32_CONTROL.ROM` and
   `MT32_PCM.ROM` for an MT-32, `CM32L_CONTROL.ROM` and `CM32L_PCM.ROM` for a CM-32L.
2. Set `mididevice = mt32` in the `[midi]` section of the game's own settings (`NAME.VDM` beside it, or
   `C:\DOS64\VDM\PROGRAMS\NAME.INI`), or of `VDM.INI` for every program.

Without the ROMs, the game runs without MIDI music.

## Documentation

- [Architecture](docs/ARCHITECTURE.md): design decisions and how the system fits together.
- [Roadmap](docs/ROADMAP.md): milestones and tasks, in priority order.
- [Testing](docs/TESTING.md): unit tests with GoogleTest and runtime tests with LEMU.
- [AGENTS.md](AGENTS.md): conventions for contributors and AI coding agents.

## License

DOS64 is free software, licensed under the GNU General Public License version 3 or (at your option) any later
version. See [LICENSE](LICENSE).
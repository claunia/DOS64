# DOS64 Testing

DOS64 has two kinds of tests:

- **Unit tests:** GoogleTest on the host, for portable code.
- **Runtime tests:** a QEMU virtual machine driven through LEMU's MCP server, for everything that runs inside DOS64.

Every task in [ROADMAP.md](ROADMAP.md) should leave at least one of the two behind.

## 1. Unit tests (GoogleTest)

### What is unit tested

- Everything in `lib/` (filesystems, partition tables, the PE loader, the shell parser and expression evaluator, name
  and code page conversion), and the code of the kernel, the network stack, drivers and programs that does not touch
  hardware: the CONFIG.SYS parser, the allocators, the AML interpreter, network protocols, DEBUG's assembler.
- Host tools in `tools/`.
- Pure logic extracted from the kernel or the utilities, such as allocator bookkeeping or `DIR` sorting and formatting.
  Move such logic into a file of its own in the component that uses it, so it can be tested; into `lib/` only when
  several components use it (D154).

### Layout and build

- Tests live in `tests/unit/<name>/`, one executable per library or per component's code: `fs_tests`, `config_tests`
  and so on. A test of a component's code compiles its source files from where they are, with no library target:
  `SOURCES config_tests.cpp "${PROJECT_SOURCE_DIR}/kernel/src/core/config.c"`.
- GoogleTest is the `third_party/googletest` submodule. The tests are C++, and the code under test is C.
- Build and run:

  ```sh
  cmake --preset host-tests
  cmake --build --preset host-tests
  ctest --preset host-tests --output-on-failure
  ```

- `lib/` code builds on the host with `DOS64_HOST=1`. `lib/base` maps its platform hooks (allocation, logging) to the
  host C library.
- The target presets (`uefi-debug`, `uefi-release`) compile with DOS64's own clang and lld, which their first
  configuration builds in `build/toolchain` and every build directory then shares (D124). That first configuration
  takes as long as a build of clang and lld; it is made again only when DOS64's patches to LLVM change.

### Filesystem test images

Filesystem tests run against small images that `tests/unit/fs/images/make-images.sh` builds at build time with
external tools (mkfs.fat, mtools, xorriso), so the images are known-good and do not depend on DOS64's own code. No tool
adds files to exFAT without mounting it, so the exFAT image is written once by the Linux exFAT driver through udisks
(`tests/unit/fs/images/make-exfat-image.sh`) and kept in the repository as `exfat.img.xz`. The tests check two
directions:

- DOS64 reads images made by the external tools.
- Images written by DOS64 pass the external checkers (`fsck.fat`, `fsck.exfat`) and other systems read them back
  (`tests/unit/fs/cross_tests.cpp`): mtools for FAT, xorriso and 7-Zip for ISO9660. For exFAT the only other reader
  is the Linux kernel, reached through udisks, which needs a desktop session; set `DOS64_TEST_UDISKS=1` to run that
  test.

UDF's images are made the same way, once, by `tests/unit/udf/images/make-udf-images.sh`, and kept compressed in the
repository: mkudffs makes empty volumes for each medium and UDF revision it knows; Linux's UDF driver, through udisks,
fills those it writes, and `udfimage.py` beside the script fills discs written once with their VAT, which Linux does
not write, moves a packet of a CD-RW to its spare area, and turns volumes into ones with a metadata partition, which
mkudffs does not make.

Keep the images small, ideally under 2 MiB, and compress them in the repository if needed.

The IFS manager's tests (`tests/unit/ifs/`) run the kernel's router on the host three times: with a fake file system
driver that records how it is called (`router_tests.cpp`), with fakes loaded as from files, for the checks of an image's
exports and the poll of their instances (`instance_tests.cpp`), and with `drivers/fs`'s adapter on the filesystem tests'
images (`adapter_tests.cpp`), the test giving the `FSH_*` helpers the adapter calls, FSH_DOVOLIO reading and writing the
image in memory.

The btrfs reader's tests (`tests/unit/btrfs/`) read volumes that `tests/unit/btrfs/images/make-images.sh` makes with
`mkfs.btrfs --rootdir`, uncompressed, compressed with each of zlib, LZO and Zstandard, and with subvolumes; without
`mkfs.btrfs` they are skipped. `mkfs.btrfs` cannot fill a volume over several devices, so the RAID 0, 1, 10, 5 and 6
volumes are filled once by Linux, mounted through loop devices with sudo (`make-raid-images.sh`), and kept as
`raid.img.xz`. The images are sparse files: mostly holes, they take a few megabytes on the disk.

### AML test tables

The AML interpreter's tests (`tests/unit/acpi/`) run tables that `iasl`, from the ACPI Component Architecture,
compiles at build time from the ASL files in `tests/unit/acpi/asl/`; without `iasl` those tests are skipped. They also
load a DSDT dumped from QEMU, kept in `tests/unit/acpi/data/` with its origin in `UPSTREAM.md`. The fake machine in
`fake_host.h` backs memory, I/O ports and PCI configuration space with arrays and maps, so the tests check what
fields read and write.

## 2. Runtime tests (LEMU)

### Virtual machine

| Setting         | Value
|-----------------|-------
| Machine         | QEMU `q35`, 1 CPU, 512 MiB RAM
| Firmware        | OVMF from `/usr/share/edk2/x64` (`OVMF_CODE.4m.fd` with a per-VM copy of `OVMF_VARS.4m.fd`)
| Disk            | AHCI controller; the boot image `build/<preset>/images/dos64-usb.img`, the USB image (exFAT), or a
|                 | FAT disk that `tests/lemu/vms/make-disk.sh` makes when a test puts files on it from the host
| CD-ROM          | ATAPI on AHCI; `build/<preset>/images/dos64-dvd.iso`, the DVD image, for ISO boot tests
| NVMe            | Variant `nvme`: the disk on NVMe, no AHCI disk, and a controller of 512-byte and 4 KiB namespaces
| NVMe shell      | Variant `nvme-shell`: the M9 shell suite booted from NVMe
| USB             | Variant `usb`: no PS/2; xHCI with a keyboard, a hub with another and a flash drive
| USB boot        | Variant `usb-boot`: the disk on a USB flash drive, no AHCI disk, no PS/2
| Installing      | Variants `install-usb` and `install-dvd`: the USB image on an xHCI flash drive, or the DVD image,
|                 | first in the boot order, and a blank AHCI disk for SETUP; `installed` starts that disk
| Serial          | COM1, read through LEMU's serial tools
| Display         | Standard VGA with GOP via OVMF, captured with LEMU's screenshot tool
| Variants        | FAT12, FAT16, FAT32 and exFAT, NVMe, USB input and storage without PS/2, network cards

VM definitions and launch notes are in `tests/lemu/vms/`. The two images, which hold the packages, are built by
`tools/mkimage`, run from the `images` build target, which the default build makes. Both start with a menu that
chooses `Start live demonstration` after ten seconds, and logs `the [MENU] menu shows 2 items, choosing LIVE in 10 s`
when it shows: a scenario presses Enter to go on at once, or waits for the next marker.

### Conventions

- **Serial log:** the loader and the kernel log to COM1 at 115200 8N1. Each line starts with a subsystem tag, such as
  `[boot]`, `[mm]` or `[ahci]`. Scenarios wait on these lines with `serial-expect` instead of sleeping.
- **Milestone markers:**
  - The kernel prints `DOS64: kernel ready` once its core is up.
  - The shell prints `DOS64: shell ready` on serial when it first shows a prompt.
  - Scenarios wait for these markers.
- **Test configuration:** test images may include a `CONFIG.SYS` and an `AUTOEXEC.BAT` that run a test batch file and
  call `REBOOT /P` (power off) at the end, so a scenario can run unattended.
- **Results:** a test batch file writes `PASS <name>` or `FAIL <name> <reason>` lines to `AUX` (COM1). The scenario
  collects them from serial.
- **Look before you act:** take a screenshot before interacting.
- **Reading the console:** DOS64 draws its text console on a framebuffer, so LEMU's `screen-text` tool cannot read it.
  Send `screen` to the debug monitor on COM1 instead: it prints every row of the console as `[screen]` lines between
  `[monitor] screen 80xN begin` and `[monitor] screen end`. The monitor is only built into debug builds
  (`DOS64_DEBUG_MONITOR`), so runtime tests use the `uefi-debug` images.

### Scenarios

Each milestone has a directory in `tests/lemu/`, such as `tests/lemu/m1-boot/`, holding:

- `README.md`: the steps to run through the LEMU MCP tools, what to wait for, and the expected result.
- Any files to put on the image (`CONFIG.SYS`, `AUTOEXEC.BAT`, test batches and test programs).
- `expected.txt` when the scenario compares a transcript.

The VMs' logs and every disk a scenario makes, by its scripts, by `run-vm.sh`'s variants or by hand in its steps, go
in `build/<preset>/lemu`. Once a scenario has passed, its last step deletes the disks it made with
`tests/lemu/vms/clean.sh <names>`, and the logs of the last run stay; the scripts that run a scenario by themselves do
it when every check passes. After a failure everything stays, to be examined. `tests/lemu/vms/clean.sh --all` empties
the folder (see `tests/lemu/README.md`).

### Smoke scenarios by milestone

| Milestone | Scenario
|-----------|----------
| M0        | The UEFI test application prints its hello message on serial
| M1        | The loader logs each step; the stub kernel prints after `ExitBootServices`
| M2        | The kernel reports memory and timer; a deliberate fault shows a readable panic; power off works
| M3        | Typed text echoes in colour; scrolling is correct; the monitor's screen dump matches
| M4        | Every disk, partition and CD is listed with the right drive letter
| M5        | Boot from FAT12, FAT16, FAT32, exFAT and ISO9660; the root directory is listed with long names
| M6        | The syscall test program passes: files, EXEC, return codes, TSR timer counter
| M7        | HELLO.EXE, HELLOCPP.EXE and HELLOASM.EXE run; the C++ exception test passes
| M8        | Each item of a three-item menu boots and sets `%CONFIG%`
| M9        | The shell test batch suite matches its transcript
| M10       | `FDISK`, `FORMAT /S`, reboot, `CHKDSK` on a blank disk; one scenario per utility
| M11       | Full use with USB input and NVMe, without PS/2
| M12       | A 16-bit program runs from the prompt and returns its exit code
| M13       | The DPMI test matrix runs natively
| M14       | `\DEV\DEVVARS`, then `CLANG HELLO\HELLO.C -o HELLO.EXE` in `\DEV\SAMPLES`; it runs.
|           | `MAKE CLEAN` and `MAKE` there build every sample in its directory, `HELLOASM.EXE` among them, which NASM
|           | assembles with `dos64.inc` and clang links without the C library, and it runs;
|           | a second `MAKE` has nothing to do, and `MAKE CLEAN` removes what it built. `NINJA` there builds them
|           | again, with their objects in `BUILD`, a second `NINJA` has "no work to do", and `NINJA -t clean` removes
|           | them
| M15       | DHCP and PING through each card, QEMU's rocker switch among them; `NET USE` maps a Samba share; `COPY`
|           | and `DIR` work on it (`tests/lemu/m15-network`)
| M16       | A Sound Blaster test program plays audio, as detected by LEMU's sound tool
| M17       | One scenario per program
| M19       | Stopping DEFRAG partway leaves every file in place, on exFAT and FAT; large files read at the disk's speed
|           | (`tests/lemu/m19-speed`); a disk pulled out answers "Not ready" and comes back with Retry
|           | (`tests/lemu/m19-lost-drive`)
| M20       | Key presses and releases seen; coroutines joined by a pipe; a TSR serves TCP from its hooks
|           | (`tests/lemu/m20-syscalls`)
| M21       | Each program's scenario: CONFIGURE's files boot, archives and hashes match Linux's, WGET, NTP
|           | (`tests/lemu/m21-ntp`, `tests/lemu/m21-compressors`)
| M23       | Two programs, a DOS program and a Windows client opening a file with sharing modes and locking ranges
|           | (`tests/lemu/m23-sharing`); COPY, PRINT, a program and a DOS program printing on Samba's printer share
|           | (`tests/lemu/m23-printers`); a CD's audio played from a USB CD drive passed through (`USB_HOST`);
|           | a program and a DOS program asking for a single floppy drive's other diskette themselves (`FLOPTEST`,
|           | `FLOPSWAP`); DOS64's logo while it starts; the RTC's alarm and ACPI's RTC wake set as DOS64 switches
|           | off for ALARM's and SCHEDULER's times, and a real computer switching itself on at them
| M24       | On real hardware, an iPhone pairs once, then tethers (DHCP, PING, DNS) each time it is plugged in
| M25       | On real hardware, `\TESTS\WIFITEST.EXE` lists each Wi-Fi adapter, scans with it and shows the networks in
|           | range with their channel, signal and security; the kernel log shows each channel's probe request and the
|           | frames heard there. `WIFITEST JOIN 0 <ssid> <passphrase file>` joins a WPA2-Personal network (a WPA2/WPA3
|           | transition network too) and `WIFITEST JOIN 0 <ssid>` an open one: the states go by, DHCP gives an
|           | address, then PING and DNS work through the adapter; the kernel log shows the authentication, the
|           | association, each EAPOL message with its replay counter and MIC check, the keys installed, the network
|           | interface and its first data frames; `WIFITEST LEAVE 0` deauthenticates. A band after the passphrase
|           | file, `WIFITEST JOIN 0 <ssid> <passphrase file> 2.4` (or `5`, `6`; `-` for no file), scans and joins the
|           | name's strongest access point of that band, for a network of one name on two; `/PSK` gives the layer the
|           | passphrase's PSK, which joins a WPA2/WPA3 network with WPA2. The host's `wifi_tests` play the access point
|           | of the 4-way and group key handshakes, with IEEE 802.11's PSK and CCMP test vectors
| M27       | `tests/lemu/m27-usb/uas.sh`: USB Attached SCSI disks on USB 3 (xHCI, with streams) and USB 2 (EHCI,
|           | without), each with a FAT and an exFAT unit, read, written, compared with FC and checked with CHKDSK
|           | beside a Bulk-Only disk; the USB 3 disk unplugged and plugged in again through QEMU's monitor.
|           | `tests/lemu/m27-usb/joystick.sh`: JOYSTICK, the joystick calls and the VDM's game port (port 201h, INT 15h
|           | AH=84h) without a joystick, and with a USB gamepad of the host's passed through (`JOY_USB`).
|           | `tests/lemu/m27-usb/quirks.sh`: LOADER.INI's `usb-storage.quirks=` gives QEMU's `usb-uas` and
|           | `usb-storage` quirks in place of their own and besides them, by Linux's letters and DOS64's names; the
|           | log names what each device gets and the one written wrongly, and the disks are read and written
| M29       | `tests/lemu/m29-debug/debug.sh`: `DBGTEST.EXE`, linked with `TESTDLL.DLL`, calls it, and a step held
|           | back into the kernel by MOV SS ends it, not the system; DEBUG on it, its commands from a file, stops on
|           | a write, after a step, before a function, on a file the kernel reads into a watched buffer and on the
|           | program's reads of it, and `.DLL` lists the program and the DLL; after its end, the commands that run
|           | it or look into it say no program is running, until `L` loads it again. The debug registers need KVM
|           | with `-cpu host` (the default) or TCG.
|           | `tests/lemu/m29-debug/symbols.sh`: DEBUG finds the shipped FORMAT.EXE's debug file in
|           | `\DOS64\SYMBOLS`, the build's symbol tree, and reads its symbols and lines; a debug file of another
|           | build put there as LABEL.EXE's is passed over.
|           | `tests/lemu/m29-debug/pkgdebug.sh`: PKG's repositories of debug packages, made with `mkpkg`: never
|           | offered, `PKG INSTALL /DEBUG` takes the one of the installed version, `PKG UPGRADE` takes them along or
|           | removes those without a new version, and `PKG REMOVE` removes them with their packages.
|           | `tests/lemu/m29-source/source.sh`: DEBUG on `DBGSRC.EXE`, built by the SDK with `-g`, steps by line
|           | into an inlined call, over and out of calls and over the C library's, stops at a function, at lines
|           | with a condition and a hit count, on the write of a variable it watches by name and on Ctrl+Break
|           | (QEMU's `sendkey`) in a loop without system calls; and a breakpoint set before `DBGTEST.EXE` is loaded
|           | waits for `TESTDLL.DLL` and stops in it.
|           | `tests/lemu/m29-inspect/inspect.sh`: DEBUG stops `DBGEXPR.EXE` (C) and `DBGEXPRX.EXE` (C++) in
|           | `TESTDLL.DLL` and shows the call stack through the DLL, the programs and the C library, each frame's
|           | arguments and locals, structures, a class with its base, a template's instance, arrays, strings and
|           | enumerations, sets variables that the programs then print, watches a variable by `@name` and an element
|           | of an array, and shows expressions at a stop
|           | `tests/lemu/m29-view/view.sh`: DEBUG's full-screen view on `DBGSRC.EXE`, driven by its keys (QEMU's
|           | `sendkey`) and read after each with the debug monitor's `screen`: a command typed on its command line,
|           | F9 to a breakpoint, F8, F7 and Alt+F8 by line, F2 setting a breakpoint at the cursor and F9 to it, a
|           | watched expression, the caller's frame chosen in the call stack, a one-letter command's output, and
|           | Alt+X back to the prompt
|           | `tests/lemu/m29-exit/exit.sh`: M29's exit criteria: DEBUG on a C and a C++ program of the SDK built
|           | with `-g`, each calling a DLL (`tests/sdk/dbgexit`), first with DWARF and then with PDB files, at its
|           | prompt and in its full-screen view: breakpoints on a function, a method written on one line and a
|           | line, stepping into and out of the DLL, the call stack with its arguments, the locals, a structure and
|           | a class with its base, a condition, a watchpoint stopping on a write, and a breakpoint in the DLL
| M30       | `tests/lemu/m30-cdfs`: a High Sierra and a CD-i disc, written by the host's `cdimage_write`, in two
|           | CD-ROM drives: their labels, directories and files through the debug monitor and DIR, and a CD-i CD-DA
|           | file refused
|           | `tests/lemu/m30-ifs`: `TESTFS.IFS`, a test file system driver, loaded by DEVLOAD and by `IFS=` lines:
|           | its instances, a second one giving the same volume a drive of its own, and the lines refused
|           | `tests/lemu/m30-udf`: `UDF.IFS` on `mkudffs` media filled by Linux, a CD in an AHCI and a USB CD drive
|           | and a hard disk without a partition table, and an ISO 9660 and UDF bridge disc: DEVLOAD and `IFS=`,
|           | DIR with long names, TYPE, COPY, and XCOPY /S checked by MD5DEEP; the bridge disc CDFS's without the
|           | driver and UDF.IFS's with it
|           | `tests/lemu/m30-ext4`: `EXT4.IFS` on disks mke2fs made, an ext2 and an ext4 with inline data on MBR type
|           | 83h and an ext3 with a dirty journal on GPT: no letters without it, DEVLOAD and `IFS=`, DIR with long
|           | names and case twins, TYPE through aliases and a symbolic link, COPY, XCOPY /S and FC, nothing written
|           | `tests/lemu/m30-ntfs`: `NTFS.IFS` on two NTFS partitions mkntfs made, the reader's test image and a tree
|           | ntfs-3g filled with Windows' short names: `IFS=` and DEVLOAD, DIR with long names and aliases, TYPE,
|           | COPY, compressed and compact files, XCOPY /S of each checked by MD5DEEP, nothing written
|           | `tests/lemu/m30-btrfs`: `BTRFS.IFS` on disks mkfs.btrfs made, two Linux partitions compressed with
|           | Zstandard and LZO and a RAID 0 volume over two whole disks: two `IFS=` lines showing the default
|           | subvolume and `@home` as two drives, DIR with aliases, TYPE, COPY, XCOPY /S checked by MD5DEEP, nothing
|           | written
|           | `tests/lemu/m30-smb`: SMB.IFS with a private Samba: NET USE of drives and printers, UNC names in DIR,
|           | COPY, REN, DEL, RD and a program run from a share, NET VIEW, TIME and PASSWORD, sharing and locks met
|           | through the server, IFS= and SMB1
| M33       | `tests/lemu/m33-samples/progs.sh`: the samples of programs, files and the system built in `\DEV\SAMPLES`
|           | with MAKE and NINJA and run, their keys sent on QEMU's monitor: arguments, a child's handles in files,
|           | Ctrl+C, Ctrl+Break and an empty CD drive's critical error answered by the program, atexit, TREE browsed,
|           | a file shared with a child against its lock and sharing mode, the drives and a USB stick ejected, two
|           | countries, the system, a DLL by name and ordinal, the sieve, ALARM's box and BIGCLOCK
|           | `tests/lemu/m33-samples/sound.sh`: the sound, joystick and device samples built in `\DEV\SAMPLES` with
|           | MAKE and NINJA and run, their keys sent on QEMU's monitor: the audio devices and their volumes, tones,
|           | a WAV file played and one recorded, the piano, no joystick, the USB devices with a mouse plugged in and
|           | out, the PCI functions named, no Bluetooth, the power, the UEFI variables and SMBIOS; 400 Hz in the WAV
|           | file QEMU writes
|           | `tests/lemu/m33-samples/video.sh`: the video samples built in `\DEV\SAMPLES` with MAKE and NINJA and
|           | run, their screens taken with QEMU's `screendump` and measured by colour, driven with `sendkey` and the
|           | mouse: every mode MODES /T sets, GRDEMO's fills, CHARTS's colours, MANDEL cycling and zooming at a click,
|           | NATIVE, PLASMA and FIRE moving, SORTDEMO's bars in order and its tones between 100 and 500 Hz, LIFE's
|           | cells set with the mouse, EDID and MODES's lists
|           | `tests/lemu/m33-samples/netdrv.sh`: the network samples, TSRs and drivers built in `\DEV\SAMPLES` with
|           | MAKE and NINJA and run, with host servers on unprivileged ports and a second computer on a QEMU
|           | multicast network: names resolved both ways, PING, TCP and UDP echo with three clients at once, HTTP and
|           | HTTPS with a refused certificate, a Samba share mapped, used and dropped, frames sniffed, a chat, SNAP's
|           | file with TSRCLOCK's clock, the NOTES service, TIMER$, and RAM disks from CONFIG.SYS and DEVLOAD
|           | `tests/lemu/m33-samples/games.sh`: SNAKE, DICE, GALLERY and CPPDEMO built in `\DEV\SAMPLES` with MAKE
|           | and NINJA and run, played with `sendkey` and the mouse on QEMU's monitor: CPPDEMO's checks, SNAKE turned,
|           | crashed and run with Space held in `screendump`s, DICE rolled, held with a key and a click and scored,
|           | GALLERY's targets and shots, and their sound in the WAV file QEMU writes, under 500 Hz
|           | `tests/lemu/m33-chrioctl/ioctl.sh`: CHRIOCTL.SYS's devices checked by CHRTEST.EXE: a device's control
|           | channel read and written, `DOS64_DEVICE_IOCTL`, its opens and closes counted, an open refused, and a
|           | device added as a driver built before driver ABI 20 adds it, without IOCTLs; SAMPLE.SYS still loads
|           | `tests/lemu/m33-refresh/refresh.sh`: `DOS64_SYS_VIDEO_REFRESH` and WAIT_RETRACE timed for five seconds in
|           | text mode, 13h, 12h and the native mode on QEMU's standard VGA, bochs-display and virtio-vga: 60 Hz
|           | assumed without an EDID, the frames within 1% of it

### Debugging with LEMU

- **Symbols:** load symbols with `debug-symbols`. Feed it the link map from lld-link (`/map`) or `llvm-nm` output for
  `DOS64.SYS`, so addresses show as function names. The files staged for the images have no DWARF (D379): the
  kernel's, a program's or a driver's is in the symbol tree, `build/<preset>/symbols/<file name>/<GUID><age>/`, and
  in the file the build linked, before staging.
- **Stopping and stepping:** use `debug-run` to stop at a function, on a memory write or on an exception, and
  `debug-step` to step.
- **Inspecting the machine:** use `hmp` for registers and memory, and `debug-trace` to log hits while the guest keeps
  running.
- **Performance:** use `debug-profile` to find hot spots and busy-wait loops.

### Software that is not DOS64's

Some scenarios run commercial DOS programs that DOS64 may not distribute. They are never committed, never put on the
images DOS64 builds, and never published with test results.
- **Supplying them:** the tester puts their own copies in a directory outside the repository and names it in
  `DOS64_TEST_SOFTWARE`. The scenarios copy what they need onto a disk image of their own, which stays in the build
  directory (`tests/lemu/m12-vdm/make-software.sh`, attached as D: by the `software` VM variant).
- **Skipping:** a scenario whose program is not there is skipped and says so; it does not fail.
- **The programs:** The Secret of Monkey Island and Dune II, real mode games that misbehave even on real hardware
  unless DOS's environment is much to their liking: free conventional memory, the memory managers, the sound card's
  settings and the timer. They test how close the VDM comes to a real DOS.

The DPMI test matrix's programs (tests/lemu/m13-dpmi) are not of this kind either: they are freely licensed, and
`make-matrix.sh` downloads FreeDOS's packages of them into the build directory, attached as D: by the `matrix` VM
variant. They are still never committed or put on DOS64's images. Borland C++, for the PowerPack's test, is the one
of this kind: the tester's own copy, named in `BORLAND` when `make-matrix.sh` builds the disk; without it the test is
skipped.

The VDM's demos are not of this kind: Turbo C 2.01 and the Wolfenstein 3D shareware episode, which DOS64 distributes
by their copyright holders' permission (D094), and SYSTEM SPEED TEST, 3D Bench, Landmark System Speed Test and the
DOOM and Quake shareware episodes, which it distributes under their own terms (D368), and Future Crew's demo Second
Reality, freeware whose source and data are in the public domain (D391), are on the images in `C:\DEMOS`.

### DPMI test matrix

Programs built with each DOS extender, run from the DOS64 prompt by tests/lemu/m13-dpmi. "Native" means the
program ran on the VDM's DPMI host, in compatibility mode, rather than fully in the emulated CPU. Last run on
2026-12-22, in LEMU's QEMU (TCG). The Borland PowerPack's test needs the tester's own copy of Borland C++, which is not
freely distributable: tests/lemu/m13-dpmi says which files, from Borland C++ 4.52 and 5.02, and how to make the two
neither has. Its program, built with `BCC32 -WX` on DOS64, allocates 8 MB, writes and reads back a file and asks the
DPMI host its version.

| Extender          | Program                      | Test                                  | Result
|-------------------|------------------------------|---------------------------------------|-------
| CWSDPMI, DJGPP v2 | NASM 3.02                    | assembles a .COM that runs            | Native
| DJGPP v2          | UnZip 6.0, Lua               | extracts ZIP's archive; runs a script | Native
| DJGPP v1 (go32)   | GZIP386 1.2.4                | compresses and expands a file         | Native
| PMODE/W           | Zip 3.0, 7ZDEC (7-Zip 24.09) | archives; extracts 7-Zip's archive    | Native
| CauseWay          | 7ZA (7-Zip 24.09), Euphoria  | archives; runs a script               | Native
| DOS/4GW 1.97      | Regina REXX                  | runs a script                         | Native
| DOS/4GW 1.97      | Open Watcom 1.9 WCL386       | compiles, links and runs a C program  | Native
| DOS/32A 9.1.2     | SB/32A                       | shows its help                        | Native
| FASM's own        | flat assembler 1.73.35       | assembles a .COM that runs            | Native
| HX                | JWasm 2.20 (JWASMD)          | assembles a .COM that runs            | Native
| Borland PowerPack | Borland C++ 4.52 BCC32       | compiles, links and runs a C program  | Native

### RBASIC's speed

The interpreter's speed is measured with `tests/unit/rbasic/bench/BENCH.BAS`, which times six loops of 200,000 turns
with `TIMER`: four statements (`LOOP4`: a LONG `FOR`, an INTEGER sum and an `IF`), INTEGER arithmetic and `AND`
(`INT`), a DOUBLE sum of a LONG times a constant (`FLT`), a string grown by concatenation and emptied (`STR`), an
INTEGER array's element from the one before it (`ARR`), and a `SUB` called with a LONG by reference (`SUB`). On DOS64
it runs with `RBASIC /RUN BENCH.BAS` in LEMU (QEMU with TCG, q35, 1 GB, on the disk of `tests/lemu/vms/make-disk.sh`);
on the host, a program built with `-O2` from `apps/rbasic` (as the unit tests take it, without `dos64/`) runs it with
the turns raised to 5,000,000, and the best of five runs is kept. Seconds; the speed-up in brackets.

| Loop  | DOS64 before | DOS64 after   | Host before | Host after   |
|-------|--------------|---------------|-------------|--------------|
| LOOP4 | 1.32         | 0.27 (4.9x)   | 0.71        | 0.27 (2.6x)  |
| INT   | 0.99         | 0.22 (4.5x)   | 0.65        | 0.22 (3.0x)  |
| FLT   | 1.10         | 0.28 (3.9x)   | 0.70        | 0.22 (3.2x)  |
| STR   | 1.37         | 0.49 (2.8x)   | 0.88        | 0.43 (2.0x)  |
| ARR   | 1.54         | 0.33 (4.7x)   | 1.20        | 0.38 (3.2x)  |
| SUB   | 2.69         | 0.44 (6.1x)   | 1.65        | 0.38 (4.3x)  |

Before is devel at 9ef507ce, after is D332's fast forms with DOS64's clock looked at once a millisecond. `LOOP4`
went from about 450,000 statements a second to 2.2 million on DOS64 in LEMU, and from 21 to 56 million on the host
(2026-12-22). On DOS64 most of the gain is the display's: the clock and the screen were looked at far too often.

## 3. Real hardware

The image for a USB flash drive is the `uefi-debug` build's USB image, `dos64-usb.img`, with `log=both` in
`\EFI\DOS64\LOADER.INI` on both partitions, a line in its `AUTOEXEC.BAT` that saves the start-up log to
`C:\KLOG.TXT` (`COPY KLOG$ C:\KLOG.TXT`), and a test plan in `C:\TESTPLAN.TXT`; mtools reaches the EFI System
partition, and Linux's exFAT driver, or DOS64 itself, the exFAT one. Start-up problems are found from the log on the
screen and in `KLOG.TXT`; addresses it reports are looked up in the unstripped `DOS64.SYS` with `llvm-addr2line`.

### Results

**2026-12-17: desktop with an AMD Ryzen (Cezanne, 16 threads) on an ASUS board with AMI firmware.**

- **The machine:**
  - Hardware:
    - 64 GiB of RAM;
    - a 3840x2160 screen;
    - an AMD 500-series chipset;
    - two NVMe drives;
    - three xHCI controllers;
    - an AMD firmware TPM.
  - Input: USB only, no PS/2 controller.
  - Boot: from a USB flash drive.
- **What works:**
  - Start-up: to the prompt.
  - Keyboard: USB, behind a chain of USB 2 hubs (Genesys, AOC).
  - Mouse: a full speed gaming mouse (258a:1007) whose report descriptor declares 16-bit X and Y.
  - NVMe: both drives are found and their partition tables read.
  - `REBOOT` restarts through the ACPI reset register.
  - `REBOOT /P` switches off through ACPI S5, after `\_PTS(5)`.
- **Fixed along the way:**
  - xHCI:
    - the command abort that wrote the whole 64-bit CRCR;
    - transfers that timed out and were never cancelled;
    - report endpoints never restarted after an error;
    - a mouse that answers only once its device descriptor is read before SET_ADDRESS.
  - USB hubs: SuperSpeed hub change bits cleared with the USB 2 features.
  - Console: the log drawn only on the timer tick.
  - Boot processor and SMIs:
    - the other processors left in firmware memory (D081);
    - the APIC base MSR write that cleared the BSP flag, after which the firmware handled no SMI (D083), so ACPI
      mode, S5 and ResetSystem failed.
- **Fixed after the first results:**
  - xHCI ports at SuperSpeedPlus speeds were taken for full speed: a VIA USB 3 hub (2109:0822) behind one did not
    answer.
  - Drive letters went to the NTFS partitions of Windows.
  - CMOS listed floppy drives on a machine without a floppy controller.
- **Known behaviour:**
  - A VIA Labs HID device (2109:8888) ignores one of the HID setup requests (SET_PROTOCOL or SET_IDLE); DOS64 waits
    250 ms for it and logs the timeout.
- **Not tried yet:**
  - booting from NVMe;
  - a second flash drive;
  - EDIT with the mouse;
  - low speed devices;
  - unplugging and plugging devices back in;
  - a laptop with a PS/2 keyboard inside.

**2026-12-19: SYSINFO's disk benchmark, an SSD over USB 3.**

| Measure               | Result
|-----------------------|----------
| Sequential read       | 75.5 MB/s
| Random 8 KiB reads    | 250 a second
| Access time           | 4 ms
| Cached read           | 355 MB/s
| File write            | 39.6 MB/s

The SSD gives 550 MB/s, and the machine's NVMe drives, which give 1500 MB/s, read 350 MB/s: the limit was DOS64's
path to the disks, which D248 describes and fixes.

**2026-12-20: the same machine with D248**, started from an SSD in a JMicron USB 3 enclosure (`152d:0583`) on a
5 Gb/s port, FAT32.

| Measure                                          | Result
|--------------------------------------------------|------------
| Sequential read, NVMe that takes 256 KiB a command | 745 MB/s
| Sequential read, NVMe that takes 1 MiB a command | 1208 MB/s
| Sequential read, the USB 3 SSD                   | 370 MB/s
| Random 8 KiB reads, NVMe                         | 8737 and 6088 a second
| Random 8 KiB reads, the USB 3 SSD                | 295 a second, 3.39 ms each
| Cached read                                      | 5200 to 5650 MB/s
| File write, the USB 3 SSD                        | 181 MB/s

The USB disk's sequential read is near what its link gives. Its small reads, the first NVMe drive's commands and the
writes are D250's; to be measured again on that machine.

**2026-12-20: the same benchmark in QEMU with KVM, before and after D248** (`tests/lemu/m19-speed/bench.sh`, the debug
build, disks that are sparse files the host reads at gigabytes a second).

| Measure                              | Before     | After
|--------------------------------------|------------|-----------
| Sequential read, AHCI                | 105 MB/s   | 1450 MB/s
| Sequential read, NVMe                | 162 MB/s   | 1275 MB/s
| Sequential read, USB 3 (xHCI)        | 107 MB/s   | 913 MB/s
| Sequential read, USB 2 (EHCI)        | 43 MB/s    | 80 MB/s
| Sequential read, full speed (OHCI)   | 6.6 MB/s   | 6.6 MB/s
| Sequential read, full speed (UHCI)   | 1.2 MB/s   | 1.2 MB/s
| Cached read                          | 190 MB/s   | 2100 MB/s
| File write, FAT16 on AHCI            | 58 MB/s    | 200 to 600 MB/s
| `COPY` of 64 MB to `NUL`             | 0.80 s     | 0.06 s
| `CLANG --version`                    | not taken  | 0.23 s, then 0.17 s

The figures change by a fifth or so from run to run. Without KVM the copy takes 0.10 s, where 32 MB took 12.9 s,
and clang starts in 1.2 s. `tests/lemu/m19-speed/integrity.sh` passes on the six controllers, with FAT32 and, but
for OHCI and UHCI, exFAT.

**2026-12-21: M25's Wi-Fi adapters on a WPA2/WPA3 router** (2.4 and 5 GHz, the same name, SAE with hash-to-element).
The USB adapters were passed to QEMU with KVM; the AX210 ran on its own computer, from a USB flash drive. Each scanned,
then joined with `WIFITEST JOIN` or `NET JOIN`, got its address by DHCP and pinged the router and `www.google.com`,
first with WPA2 and then with WPA3, management frames protected; the passphrase was in no log.

| Adapter                        | Driver         | Band joined        | WPA2 | WPA3
|--------------------------------|----------------|--------------------|------|------
| Realtek RTL8188CUS             | `RTL8XXXU.SYS` | 2.4 GHz, channel 1 | yes  | yes
| TP-Link TL-WN725N (RTL8188EUS) | `RTL8XXXU.SYS` | 2.4 GHz, channel 1 | yes  | yes
| Realtek RTL8811CU              | `RTW88.SYS`    | 5 GHz, channel 44  | yes  | yes
| Intel AX210                    | `IWX.SYS`      | 5 GHz, channel 44  | yes  | yes

- **Fixed along the way:**
  - the router kept an association left without a deauthentication, after a reset, and ended the new authentication
    with it (reason 9): the station authenticates again, once;
  - the DHCP release sent as a network is left was logged as a frame the card could not send;
  - `NET SCAN`'s windows opened over a blank screen, and its signal bars ran into one another.
- **Seen, not a fault:** the AX210, deep in its computer, heard 12 networks where the RTL8811CU heard 64; the
  RTL8811CU's weakest 2.4 GHz signals read some 15 dB low, as `rtw88`'s formula gives them.
- **802.11n on the TL-WN725N:** at the router's 40 MHz on channel 1 (the secondary channel above), the driver tuned
  the radio to channel 3 at 40 MHz and its AMRR started at MCS 0 with the short guard interval and stepped up to MCS 1
  (30 Mbit/s) after 12 frames acknowledged, none retried; WPA3, pings to `www.google.com` at 29–34 ms. IPCONFIG's data
  rate line, 81 columns with the width and the guard interval, was split: the width went to the Channel line, the
  streams and the guard interval to lines of their own under `/ALL`.
- **802.11n on the RTL8188CUS:** WPA3 at 40 MHz on channel 1, its firmware's rate adaptation at MCS 7. An RTL8811CU
  in monitor mode on the host (channel 1, HT40+) captured its frames during a 16 MB upload with `WGET --post-file` to
  an HTTP sink on the host: at MCS 7 on 20 MHz, 65 Mbit/s, while the driver left the descriptor's 40 MHz bits out as
  FreeBSD's `rtwn` does; at MCS 7 on 40 MHz, 135 Mbit/s, with them, retries down from 6587 to 2703, the upload from
  6.1 to 9.5–9.9 Mbit/s. Every frame read as the long guard interval, the access point's too: the RTL8811CU's Linux
  driver tells none. Downloads stayed at 6.5 Mbit/s while the access point sent at MCS 4 to 7 on 40 MHz: the limit
  is DOS64's, not the air's.
- **The TL-WN725N's frames in the air:** captured the same way, at MCS 7 on 40 MHz (135 Mbit/s), AMRR having climbed
  one MCS at a time from MCS 0; the upload 9.7 Mbit/s. Behind a small hub with three Wi-Fi adapters, the TL-WN725N
  once failed every transfer at once (its interrupt endpoint's error 6, then the bulk OUT's timeout) and found no
  stable IQ calibration, its SYS_CFG and APS_FSMCO as if left running; with one adapter fewer on the hub it started
  as usual. The hub's power, not the driver.

**2026-12-21: throughput over Wi-Fi** (D307). 16 MB each way with `WGET` between DOS64, through a TL-WN725N
(`RTL8XXXU.SYS`, MCS 7 on 40 MHz, WPA3) passed to QEMU with KVM, and an HTTP server on the host, on Ethernet behind
the same router, that timed each transfer and printed its connection's `TCP_INFO`. The same transfers through QEMU's
e1000 and user networking, without Wi-Fi: 212 Mbit/s down, 97 up.

| Stack and driver                                         | Down        | Up
|----------------------------------------------------------|-------------|------------
| Before: 16 KiB windows, an ACK for each segment          | 6.5 Mbit/s  | 5.3 to 9.9
| A ring of 128 received transfers, where 8 overflowed     | 9.3 Mbit/s  |
| The window scale and 256 KiB, without keeping early data | 3.7 Mbit/s  |
| With early data kept and SACK, delayed ACKs              | 10.6 Mbit/s | 6.6
| AMRR started by the signal, a ring of 64                 | 13.2 Mbit/s | 8.7

- **What told:** the host's `TCP_INFO` (14.36 of 14.44 s limited by DOS64's window of 14,924 bytes; then 589
  segments sent again once the window was large and early data still dropped); a count in the driver, taken out
  again, of its bulk OUT transfers' time by the TSC (240 us each with room in the chip, 800 us when it has none) and
  of the ring's overflows (13 a second); AMRR's lines in the log (MCS 0 to 7 in 14 seconds).
- **With the interface's queue of 256 frames (D315):** 14.3 Mbit/s down, 10.5 up, no segment sent again.
- **Fragments (D315):** `ping -s` from the host to DOS64 over the same link, 4 each of 3,000, 20,000, 30,000, 65,000
  and 65,507 bytes: all answered, in 7 to 63 ms. Before the queue grew, those from 30,000 bytes had no answer.
- **Left:** both ways are at what the air gives without A-MPDUs, the Block Ack task of M25.

**2026-12-21: `RTW88.SYS` at 802.11n's rates at 2.4 GHz** (D311). An RTL8811CU passed to QEMU with KVM, the same
router, whose network has one name on channel 1 of 2.4 GHz, 40 MHz wide with the secondary channel above, and on
channel 44 of 5 GHz: `WIFITEST JOIN 0 Claunia.com C:\WIFI.KEY 2.4`, then `5`, each with WPA3, management frames
protected, an address by DHCP, `PING` of the host (3 to 27 ms) and of `www.google.com` (21 to 44 ms), and 16 MB each
way with `WGET` against the HTTP timer on the host. The passphrase was in no log.

| Joined                                   | The firmware's rates (its RA reports)       | Down        | Up
|------------------------------------------|---------------------------------------------|-------------|------------
| 2.4 GHz, channel 1, 40 MHz, 802.11n      | MCS 5 to 7, 108 to 135 Mbit/s               | 14.7 Mbit/s | 9.3 Mbit/s
| 2.4 GHz, channel 1, 20 MHz, 802.11n      | MCS 4 to 7, 39 to 65 Mbit/s                 | 10.3 Mbit/s | 6.3 Mbit/s
| 5 GHz, channel 44, 80 MHz, 802.11ac      | VHT-MCS 7 to 9, 292.5 to 433.3 Mbit/s       | 21.8 Mbit/s | 18.1 Mbit/s

- **At 40 MHz:** the chip tuned to channel 3 (`DATA_SC` 02, `RF 18` 03803), each access category's EDCA register
  from the network's WMM parameters, the RA of rate table 1 (`BGN_40M_1SS`), mask 000FF015 (MCS 0 to 7, CCK's 1 and
  5.5 Mbit/s, OFDM's 6), the short guard interval allowed: `H2C` 41A10040 000FF015. QoS data by queue 0 with the RA's
  rate table and MCS 7 to start from; 33 RA reports over the pings and both transfers. IPCONFIG: `Channel 1 (2.4
  GHz, 2412 MHz, 40 MHz)`, `Data Rate 108 Mbit/s, MCS 5`, `Guard Interval 0.8 us`: the firmware took the short guard
  interval at 5 GHz and never at 2.4 GHz.
- **At 20 MHz:** by a driver built for the run without its 40 and 80 MHz channels, as the router has no 20 MHz
  network: the layer joined `on 20 MHz of the network's 40`, the RA of rate table 3 (`BGN_20M_1SS`), `H2C` 40A30040
  000FF015. IPCONFIG: `Data Rate 58.5 Mbit/s, MCS 6`.
- **802.11ac as before:** 80 MHz centred on channel 42, `Data Rate 390 Mbit/s, VHT-MCS 8`, the short guard interval.
- **Seen, not a fault:** the first time the adapter joined at 2.4 GHz, the router, which had had it at 5 GHz that day,
  sent an unprotected disassociation (reason 1) as the 4-way handshake ended and answered no SA Query, then no SAE
  commit of the next join; the third join, minutes later, and every one since, a fresh start's first too, stayed.
  A router that steers a station of both bands to 5 GHz does so. Frames the access point sent again, its ACK lost,
  are counted as replayed by CCMP's packet number, the layer filtering no duplicates by sequence number: 84 of 28,000
  at 40 MHz, 259 of 27,000 at 20 MHz, 31 of 23,500 at 5 GHz.
- **Left:** aggregation, as for `RTL8XXXU.SYS`: without A-MPDUs 135 Mbit/s of air gives 14.7 Mbit/s.
**2026-12-21: throughput over Wi-Fi with A-MPDUs** (D309). The same transfers, 16 MB each way with `WGET` through a
TL-WN725N (`RTL8XXXU.SYS`, RTL8188EUS, 40 MHz, WPA3) passed to QEMU with KVM, while other adapters were tried on the
same network, which moves the figures from run to run.

| Layer and driver                                             | Down              | Up
|--------------------------------------------------------------|-------------------|------------------
| Before: Block Ack sessions declined                          | 13.9 Mbit/s       | 8.1 Mbit/s
| Sessions accepted and asked for, a ring of 64 transfers      | 40.4 to 48.7      | 26.0 to 26.9
| With the ring of 1 MiB of transfers                          | 58.2 and 64.3     | 23.2

- **The log:** `Block Ack session of TID 0 accepted: A-MPDUs received, a window of 64 frames`, the same of TID 6,
  `Block Ack session of TID 0 agreed by the access point: A-MPDUs sent by the device, of up to 64 frames`, the
  driver's `QoS data frame of TID 0 ... sent for an A-MPDU: least spacing 0, MAX_AGG 31; ... TXDW2 00081000`, and the
  frames out of order as they came (`frame 30 of TID 0 came before 25: held`). After two downloads and an upload, the
  layer's counters: 24,926 frames received in order, 3,489 held for one before them, 343 before the window, none
  given up; the driver's: 39,781 frames in 47,372 transfers, none dropped for want of room.
- **What told of the ring:** with 64 transfers the driver's new counters showed 97 dropped for want of room in each
  download, the layer 13 to 48 frames given up after 100 ms, and the host's `TCP_INFO` 51 to 75 segments sent again;
  with the ring of bytes, none of the three.
- **Block Ack Requests:** the filter lets them in, and the driver logged them; none came for a session that was on
  in the last runs, so the window's move by one is proven by the unit tests alone.
- **What the stack sends as it takes a frame, sent at once:** the host pinged DOS64 40 times through the TL-WN725N:
  9.5 ms on average (3.0 to 25.4) while the answer waited for the layer's tick, 3.8 ms (2.1 to 19.5) when it goes as
  the frame is done. The downloads, 41.7 and 50.7 Mbit/s before and 46.6 and 40.0 after, the uploads 24.3 and 28.5,
  did not move beyond the network's noise: the window the host waits on is the access point's queue, its round trip
  3 ms empty and 34 to 43 ms in a download.
- **Left:** the RTL8188C's and RTL8192C's A-MPDUs sent are untried: no such adapter was plugged in. In two of
  six runs the station lost the access point while idle, its beacons not heard for 2 seconds, with the declined
  sessions of before too: other adapters were sending on the channel.

**2026-12-22: the AX210 at 802.11ax** (D342). The AX210 in its own computer, booted from a flash drive with
`COUNTRY=034`, `IWX.SYS` with CCMP in its firmware, joined the router's network at each band with `WIFITEST JOIN`,
pinged the router and `www.google.com`, and moved 16 MB each way with `WGET` against the HTTP timer on the host; the
last 64 KiB of the kernel's log came back on the drive. The passphrase was in no log.

| Joined                                     | Result                                               | Down | Up
|--------------------------------------------|------------------------------------------------------|------|-----
| 5 GHz, channel 44, 80 MHz, 802.11ax, WPA3  | joined, DHCP, HE-MCS 9 on two streams, 960.8 Mbit/s  | 21.9 | 7.9
| 6 GHz, channel 85 (by a neighbour report)  | not found: the scan had no 6 GHz channel             |      |
| 2.4 GHz, channel 1, 40 MHz, 802.11ax, WPA3 | associated, then nothing sent: deauthenticated (7)   |      |

The speeds are in Mbit/s.

- **At 5 GHz:** the first 802.11ax connection of DOS64: SAE with hash-to-element, management frames protected, the PHY
  context of 80 MHz centred on channel 42, STA_HE_CTXT_CMD taken, the firmware's rate scaling from HE-MCS 3 to 11;
  27,413 frames encrypted and 32,535 decrypted by the firmware, 32,337 A-MSDUs put together again. Pings to the router
  took 1 to 2 ms or 103 to 310 ms, 97 ms on average; the host's `TCP_INFO` had a round trip of 80 ms under load.
- **What the log told:** the 6 GHz channels were never read (the device entries lacked iwx's `uhb`); at 2.4 GHz the
  firmware's notification 5F4, the extension channel's CCA, before the deauthentication, the secondary channel
  under a neighbour's channel 6; at 5 GHz the access point's protected ADDBA requests, decrypted by the firmware and
  dropped by the driver, never answered. D342 fixes the three; the next run is to tell.

**2026-12-22: the AX210's A-MPDUs sent, WPA2 and 802.11n** (D355). The AX210 passed with VFIO to a KVM virtual
machine (D342), `IWX.SYS` with CCMP in its firmware, joined the router's network with `WIFITEST JOIN` at each band,
pinged the router 40 times and moved 16 MB each way with `WGET` against the HTTP timer on the host; WPA2 with `/PSK`,
802.11n with `IWX.SYS /11N`, single frames sent with `/NOAMPDUTX`. The passphrase was in no log.

| Joined                                         | Result                                           | Down  | Up
|------------------------------------------------|--------------------------------------------------|-------|------
| 5 GHz, 80 MHz, 802.11ax, WPA2                  | PSK-SHA256, the firmware's A-MPDUs, no ping lost | 300.5 | 338.4
| 5 GHz, 80 MHz, 802.11ax, WPA3                  | the firmware's A-MPDUs, no ping lost             | 290.2 | 332.7
| 5 GHz, 80 MHz, 802.11ax, WPA3, `/NOAMPDUTX`    | single frames sent, no ping lost                 | 60.1  | 17.6
| 2.4 GHz, 20 MHz, 802.11ax, WPA3                | the firmware's A-MPDUs, no ping lost             | 104.7 | 112.4
| 2.4 GHz, 20 MHz, 802.11ax, WPA3, `/NOAMPDUTX`  | single frames sent, no ping lost                 | 35.1  | 15.5
| 6 GHz, 160 MHz, 802.11ax, WPA3                 | sending on 20 MHz, its secondary busy; 2 lost    | -     | 5.5
| 5 GHz, 40 MHz, 802.11n, WPA2, `/11N`           | MCS 15, short GI, 300 Mbit/s, no ping lost       | 175.5 | 145.8
| 5 GHz, 40 MHz, 802.11n, WPA3, `/11N`           | no ping lost                                     | 155.0 | 171.1
| 2.4 GHz, 20 MHz, 802.11n, WPA2, `/11N`         | MCS 15, short GI, 144.4 Mbit/s, no ping lost     | 42.6  | 75.7

The speeds are in Mbit/s.

- **The layer's sessions first:** with the layer asking the access point for a session of TID 0, three ADDBA
  requests went unanswered with CCMP in the firmware, and were answered at once with `/SOFTCCMP`: the firmware, which
  manages the station's sessions itself, kept the answers. With a queue for each TID instead, the firmware asked for
  the session and sent A-MPDUs; BA_NOTIF told of 500 to 750 Block Acks a transfer.
- **6 GHz:** a neighbour kept the secondary channel busy: two joins on 160 MHz stopped at message 2 of the 4-way
  handshake before the station learnt to send on 20 MHz; with it the station joins, but the download got nothing.
- **The country:** `COUNTRY=034` gave "ES", which the firmware refused; no `COUNTRY=` gave "00", the world's rules.
  Either way the firmware's scan found GB and opened 6 GHz.

**2026-12-21: protection in `RTL8XXXU.SYS`** (D310). The same TL-WN725N on the same network, whose beacons have an
ERP element of 04h, Barker_Preamble_Mode alone, and an HT Operation of 20 MHz protection: the driver's log told
`protection: HT protection 2, ERP protection not asked for, long preamble: HT frames after RTS and CTS, OFDM frames
as they are`, and of each of the first frames `protected: RTS and CTS at rate 8, before a frame at rate 19; TXDW4
02101148`, RTSEN with the 40 MHz bits at MCS 7. With every A-MPDU sent after an RTS: 52.9 and 50.6 Mbit/s down, 23.6
and 27.4 up, as without it. The RTS and CTS themselves were not captured from the air; a CTS to itself, the RTS at a
CCK rate and the short preamble need a network with 802.11b stations, and are proven by the unit tests alone.

**2026-12-21: `RTW88.SYS` with A-MPDUs** (D316). The RTL8811CU of D311's runs on the same network, WPA3, 16 MB each
way with `WGET` against the HTTP timer on the host, twice on each band, and once more at 5 GHz after a fresh start.

| Joined                               | Down, before | Down, with A-MPDUs       | Up, before  | Up, with A-MPDUs
|--------------------------------------|--------------|--------------------------|-------------|------------------
| 5 GHz, channel 44, 80 MHz, 802.11ac  | 21.8 Mbit/s  | 56.6, 67.5, 55.1 Mbit/s  | 18.1 Mbit/s | 28.9, 28.2, 28.7
| 2.4 GHz, channel 1, 40 MHz, 802.11n  | 14.7 Mbit/s  | 49.3, 55.2 Mbit/s        | 9.3 Mbit/s  | 32.4, 32.9

- **The log:** the layer's `A-MPDUs: received, their frames put in order by the layer; sent, in the sessions the
  layer asks for`; the driver's `Block Ack session of TID 6: A-MPDUs received, of up to 64 frames from sequence
  number 2, which the chip acknowledges` and the same of TID 0; `Block Ack session of TID 0: A-MPDUs sent, the access
  point's window 64 frames, from sequence number 9: MAX_AGG_NUM 31, least spacing 0, of A-MPDU parameters 03`; then
  `QoS data frame of TID 0, sequence number 14, 88 bytes, sent for an A-MPDU ... descriptor words 2 and 3: 00001000
  003E0000`. The layer's counters after the first download and upload at 5 GHz: `frames received in order 6952, held
  for one before them 4576, duplicates 0, before the window 0, dropped 0; frames missing given up 0`.
- **Nothing lost:** the host's TCP sent no segment again in any of the ten transfers; the driver's `received so far:
  36717 transfers, 36704 frames, 13 reports; 0 transfers dropped for want of room` after a download and an upload.
  IPCONFIG: `0 not decrypted, 0 replayed`, at `433.3 Mbit/s, VHT-MCS 9` and at `135 Mbit/s, MCS 7`.
- **The firmware's rates:** VHT-MCS 7 to 9 at 5 GHz, MCS 3 to 7 at 2.4 GHz, lower than without A-MPDUs (MCS 5 to 7),
  as its RA now sees the losses of whole A-MPDUs.
- **Block Ack Requests:** none came in a session, by the driver's count and the layer's; other networks' were seen
  while scanning, 20 bytes each, so the chip hands them on. At 2.4 GHz the layer's window dropped what the access
  point sent again: `duplicates 7, before the window 150` of 29,600 frames.
- **The router's steering again:** the first join at 2.4 GHz after one at 5 GHz was ended with an unprotected
  disassociation (reason 1), as in D311's runs, and the next ones stayed.
- **Left:** the downloads wait on DOS64's TCP window 1.3 to 1.8 of their 2 to 2.7 seconds, as the host's `TCP_INFO`
  tells; the uploads are at one bulk OUT transfer a frame. `rtw88`'s USB aggregation, several frames in a transfer,
  is not ported.

**2026-12-22: the RTL8188CUS's A-MPDUs and protection on the air** (D309, D310, D317). The RTL8188CUS passed to QEMU
with KVM, joined with WPA3 at 40 MHz on channel 1; an RTL8811CU in monitor mode on the host, channel 1 HT40+,
captured every frame to or from it during a 16 MB upload (28.8 Mbit/s) and download (43.6 Mbit/s).

- **A-MPDUs sent:** the driver counted 22,589 of its 22,614 frames sent for A-MPDUs; the access point answered with
  3,341 Block Acks, and the station with 1,272 for the access point's.
- **RTS and CTS:** 4,359 RTSs from the station, answered by 4,048 CTSs, 4,323 of them at 11 Mbit/s, 31 at 5.5 and 5
  at 1, all with the long preamble, the network's ERP element having Barker_Preamble_Mode. None at an OFDM rate,
  though the router turned Use_Protection on and off about 1.4 times a second: before a frame at the firmware's rate
  the chip takes the rate of `INIRTS_RATE_SEL`, the fastest basic rate, CCK's 11 Mbit/s here.
- **The width:** 40 MHz. The capture read 20,052 data frames as of 20 MHz and 3,696 of 40, but the RTL8811CU's
  driver tells the width of an A-MPDU's first frame alone, the one with a signal: every frame with a signal is of
  40 MHz, in this capture and the ones below.
- **The RTS's rate in `INIRTS_RATE_SEL`:** with the register written with the protection, OFDM's 24 Mbit/s while
  802.11n's protection alone was asked for, 192 RTSs of 4,598 went at 24 Mbit/s, the ERP element asking for
  protection most of the time. Three more builds, each with one change, 16 MB each way, one run each:

| Build                                       | Up          | Down
|---------------------------------------------|-------------|------------
| As committed, RTS at 24 when it may be      | 26.9 Mbit/s | 40.7 Mbit/s
| With `RTS_BW40` for an OFDM RTS             | 31.0        | 38.7
| Without protection                          | 35.8        | 61.1
| Without A-MPDUs sent                        | 7.9         | 14.0

- **The TL-WN725N's RTSs (2026-12-22):** captured the same way, 4,362 at 11 Mbit/s and 47 at 1 to 5.5, all with the
  long preamble, answered by 4,454 CTSs; 4,132 Block Acks to its A-MPDUs, of 40 MHz, MCS 7; 27.6 Mbit/s up, 41.6 down.

- **Not tried:** the CTS to itself and the short preamble, which only a network with stations of 802.11b asks for.

**2026-12-22: `HDA.SYS` on real controllers** (D360). Each of the three High Definition Audio controllers of an ASUS
TUF Gaming B550M-Plus with a Ryzen 7 5700G and an RTX 5070, alone in its IOMMU group, moved from `snd_hda_intel` to
`vfio-pci` and passed to QEMU with KVM (`-device vfio-pci,host=...`, 512 MB), then given back; `DEVLOAD
C:\DOS64\HDA.SYS`, `AUDIOTEST LIST`, `VOLUME`, `TONE 440 3`, `TONE 1000 2 22050 8 1` and `RECORD`, the kernel's log
on COM1. Before a run, Linux's dumps of the codecs (`/proc/asound/card*/codec#*`, `eld#*`) are the reference; they are
the unit tests' codecs in `tests/unit/hda/codecs`.

| Controller                       | Codec                 | Result
|----------------------------------|-----------------------|-----------------------------------------------------------
| `1022:15E3`, the Ryzen's audio   | Realtek ALCS1200A     | DAC 2 to the line outs and front headphones, the rear
|                                  |                       | microphone recorded; 142 interrupts for 3 s, no underruns
| `10DE:2F80`, the RTX 5070's HDMI | NVIDIA `10DE:00AF`    | HDMI pin 4 to the AOC U27G4R, by its ELD; 142 interrupts
| `1002:1637`, the Radeon's HDMI   | ATI R6xx HDMI         | left out: no display connected

- **The line out plays:** with pin 14h both output and input, and ADC 8 recording it through mixer 23h, an experiment
  not kept, a 1000 Hz tone at MASTER 80 came back at 1000 Hz, peaks of 29,607, and a 440 Hz one at MASTER 40, 26 dB
  lower. The microphone input, with nothing plugged in, recorded a noise floor of about 100.
- **Not yet heard:** speakers or headphones on the green jacks, and the monitor's speakers, are the proof left.
- **Snooping:** register 42h of the AMD controller reads 00 before and after it is written, after Linux wrote it too:
  this controller does not keep the bit, and plays without it. NVIDIA's 4Eh takes 0Fh.

**2026-12-22: TCP's loss recovery in LEMU** (D354). QEMU's networks lose nothing, so `loss-relay.py` (M15's
scenario, step 25) dropped TCP segments with data at random, from the same seed for each build, and timed each way.
Two DOS64s with KVM, each a virtio card on `-netdev dgram` to the relay: one runs `SERVER`, the other copies 16 MB
from and to its share with `COPY` after `NET USE`, SACK permitted both ways. One DOS64 on user networking, whose
frames to QEMU go through the relay: `WGET --post-file` of 16 MB to an HTTP timer on the host, QEMU's TCP having no
SACK. Before: the build without D354, its fast retransmit and go-back after a timeout. `FC /B` found the copies equal.

| Lost | Two DOS64s, SMB, from the server | to the server  | Upload to QEMU's TCP, before | after
|------|----------------------------------|----------------|------------------------------|------------------
| 0%   | 61.0 to 63.7 Mbit/s              | 100.4 to 97.9  | 136.8                        | 135.1
| 1%   | 19.1 to 47.2                     | 12.4 to 21.4   | 61.7, 35.5                   | 59.0, 59.7
| 3%   | 4.7 to 10.2                      | 3.4 to 6.3     | 8.3, 8.8                     | 19.9, 21.8

- **What went again:** with SACK, the 16 MB and about the segments lost, as the relay counted (at 1%, 155 KB more
  for 117 segments lost). Before, about as much went again, as the receiver kept what came after a gap, but a second
  loss in a window waited for the timer, at least 200 ms, and the window started again from one segment.
- **Left:** the window of 256 KiB and the round trip of a virtual machine keep a run without loss at what QEMU gives;
  timestamps (RFC 7323) would time the round trip from every ACK, and RACK (RFC 8985) would find a lost
  retransmission without a timeout, which at 3% still happens.

**2026-12-22: a Bluetooth dongle passed through to QEMU.**

QEMU has no Bluetooth controller; a real one is passed through to the VM's xHCI with `guest-reset=false`, as some
cheap dongles hang when they are reset:

    tests/lemu/vms/run-vm.sh disk -device qemu-xhci,id=hx \
        -device usb-host,bus=hx.0,hostbus=B,hostaddr=A,guest-reset=false

after `lsusb` gave the bus and address and the device's node in `/dev/bus/usb` was made the tester's. In the VM's
monitor, `device_del` of the `usb-host` device unplugs it and `device_add` plugs it in again. Lists of devices heard
show the addresses of real devices around: none goes in the repository.

- **The dongle:** a CSR8510 A10 (`0a12:0001`, bcdDevice 88.91h, one of the clones), Bluetooth 4.0, BR/EDR and LE,
  full speed.
- **What works:**
  - set up as it comes: version, features and address read, event masks and inquiry mode set;
  - `BLUETOOTH` lists it; `BLUETOOTH OFF` resets it and `BLUETOOTH SCAN` then says it is off; `BLUETOOTH ON` sets it
    up again;
  - `BLUETOOTH SCAN` of 10 and 3 seconds: LE's active scanning heard 9 or 10 devices around (254 and 90 advertising
    reports), each with its signal; the inquiry ran its time and ended with Inquiry Complete;
  - unplugged and plugged in again, at the prompt and in the middle of a scan, which `BLUETOOTH SCAN` reports as the
    controller gone.
- **Not tried yet:** inquiry results and remote names, as no device around was discoverable: a DualSense in pairing
  mode, or a phone with its Bluetooth settings open, will show them.

**2026-12-23: connections and L2CAP, through a test build's self test.**

No program connects yet (the system calls come with pairing), so a test build does: configured with
`-DDOS64_BLUETOOTH_SELFTEST=BR:AA:BB:CC:DD:EE:FF` (a BR/EDR device), `LE:...` (an LE public address) or `LER:...` (an
LE random one), the address written most significant byte first as `BLUETOOTH SCAN` shows it, the kernel connects to
that device three seconds after the first controller is on, and logs each step on COM1 as `[bluetooth] self test: ...`.
An empty value builds the kernel without it again. Only a device the tester owns and names is connected to.

- **BR/EDR** (a DualSense or a phone, neither needing pairing for this): `link 1: connected to ... (BR/EDR, ...)`, the
  L2CAP features the device gave, `echo answered`, `SDP's channel open`, `SDP's ServiceSearchAttributeResponse, n
  bytes: 07 00 01 ...`, the channel closed (0) and `link 1 disconnected, reason 16`. A phone in its Bluetooth settings
  and a DualSense in pairing mode (PS and Create held) answer pages; a DualSense not in pairing mode does not.
- **LE**: `link 1: connected to ... (LE, handle ..., central, interval ..., latency ..., timeout ...)`, `ATT's
  Exchange MTU Response: the device takes n bytes`, any parameters the device asks for, then `disconnected, reason
  16` five seconds later.
- **A failure** says why: error 04 is the page timeout (the device did not answer), 02 an LE connection cancelled
  after 20 s.
- **2026-12-23, CSR8510:** with addresses no device has, `BR:00:00:00:00:00:01` ended in the page timeout and
  `LER:C0:00:00:00:00:01` was cancelled after 20 s, scanning working after both. No real device connected yet.

**2026-12-23: pairing (D374).**

- **On the host:** `bluetooth_tests` runs `Pairing.*` (SMP as the central against a peripheral written in the test,
  every method, the specification's c1 and s1 sample data, failures and timeouts, and the key file with an RPA
  resolved) and `Hci.Pairing*` (the pairing events and replies).
- **On the dongle alone, 2026-12-23, CSR8510:** no setup command failed (Write Simple Pairing Mode accepted; a 4.0
  controller has no Secure Connections host support to set); `BLUETOOTH PAIRED` with no file says no device is paired;
  `BLUETOOTH PAIR 00:00:00:00:00:01` ends in `Pairing failed: the device could not be connected, or went away (04)`,
  the page timeout, and `BLUETOOTH PAIR C0:00:00:00:00:01 /LE` given up with Esc while connecting; a
  `\DOS64\BLUETOOTH.INI` of two made-up bonds put on the disk with mtools (sections of D371's format, `Controller`
  the dongle's address) is read at start (`[bluetooth] C:\DOS64\BLUETOOTH.INI: 2 paired devices`), listed by
  `BLUETOOTH PAIRED` as not connected, `BLUETOOTH CONNECT` to the BR/EDR one says the device did not answer, `FORGET`
  rewrites the file with the other section, and the last `FORGET` removes it.
- **With the user's devices** (only theirs, which need their hands). Boot with the dongle passed through, as above.
  - *DualSense (BR/EDR):* hold Create and PS until the light bar flashes quickly (pairing mode); `BLUETOOTH SCAN` lists
    it as `BR/EDR  Gamepad  ...  DualSense Wireless Controller`; `BLUETOOTH PAIR <its address>`. It has neither
    display nor keys: expect `Connecting...`, `Pairing...`, then `Paired with <address>, DualSense Wireless Controller
    (Just Works, ...)` with no question asked (`Secure Connections` only where both controllers have it; the CSR8510
    is 4.0, so not). The log shows `pairing with ... (BR/EDR, a user answers)`, `link N: connected`, `link N:
    encrypted (status 00)`, `paired with ... (BR/EDR, Just Works)`, `C:\DOS64\BLUETOOTH.INI written: 1 paired
    device`, and the link let go two seconds later. `TYPE C:\DOS64\BLUETOOTH.INI` shows its section with `LinkKey`
    and `LinkKeyType=4` (5 if it asked for MITM). Then, with the pad in pairing mode again (it does not answer pages
    otherwise), `BLUETOOTH CONNECT <address>` should show `Connected, encrypted`: the log says `is paired:
    authenticating with its link key`, then `encrypted`. A failure prints its reason code: 05 authentication failure,
    06 key missing (the pad forgot DOS64), 18 pairing not allowed.
  - *iPhone with LightBlue (LE Secure Connections):* in LightBlue, Virtual Devices, add and turn on a virtual
    peripheral (here "Find Me"), keeping the app in the foreground; `BLUETOOTH SCAN` lists an `LE random` device
    named as the phone or the peripheral (the address changes every few minutes: scan just before). DOS64 as central
    starts SMP by itself as it connects: no characteristic needs encryption. `BLUETOOTH PAIR <that address>` (it is
    taken as LE random as heard). Expect `Does the device show NNNNNN? (Y/N)` while the iPhone shows a "Bluetooth
    Pairing Request" with the same six digits: tap Pair on the phone and press Y. Then `Paired with ...
    (authenticated, Secure Connections)`; the log shows `paired with ... (LE, Secure Connections, authenticated)` and
    the file written with `LTK`, `IRK`, `IdentityAddress` (the phone's identity address, which `BLUETOOTH PAIRED`
    lists) and `SecureConnections=1`. Pressing N, or Cancel on the phone, must end in `it was given up` or `the device
    refused (0C)`. Afterwards, `BLUETOOTH SCAN` marks the phone's current random address `(paired)`, and `BLUETOOTH
    CONNECT <identity address>` connects to it and encrypts with the LTK (`encrypting with its LTK`, then
    `encrypted`). On the phone, Settings, Bluetooth then lists the PC; forget it there before pairing again.

**2026-12-23: keyboards, mice and gamepads, and paired devices coming back (D376).**

- **On the host:** `usb_tests` runs `HidKeyboard.*` (keyboards in the report protocol: arrays, bitmaps, IDs, LEDs);
  `bluetooth_tests` runs `BluetoothReconnect.*` (page scan, callers answered, advertisers by address, identity and
  IRK, the role, the waits); `bluetooth_profile_tests` runs `BluetoothHidSession.*` and `BluetoothSonyPad.*` (the
  short and full reports, the CRCs, the output report).
- **On the dongle alone, 2026-12-23, CSR8510:** with two made-up bonds in `BLUETOOTH.INI` (one BR/EDR with a link key,
  one LE with an LTK, `Controller` the dongle's address), the log shows `listening for paired devices` (Write Scan
  Enable, page scan) and `scanning for paired LE devices` (the passive scan); `BLUETOOTH SCAN 5` works between them,
  the background scan starting again after; `BLUETOOTH OFF` and `ON` set both up again; `BLUETOOTH CONNECT` to the
  BR/EDR one ends in the page timeout, the background scan stopping while it connects; `FORGET` of both logs `no
  longer listening` and stops the scan. No device heard around was connected to.
- **With the user's devices** (theirs only; their hands are needed). Boot with the dongle passed through as above, an
  empty `BLUETOOTH.INI` or none. The log lines are on COM1, `[bluetooth] ...`.
  - *DualSense (BR/EDR):* hold Create and PS until the light bar flashes quickly; `BLUETOOTH SCAN`, then
    `BLUETOOTH PAIR <address>`. Expect, after `paired with ... (BR/EDR, Just Works)`: `link N: HID record: subclass
    .., report descriptor of ... bytes, PSMs 0011 and 0013`, `device 054C:0CE6`, the channels `open to PSM 0011` and
    `open to PSM 0013`, `DualSense Wireless Controller (054C:0CE6): a joystick of 6 axes, 1 hats, 15 buttons`, `... is
    a joystick`, three `report of ... bytes` lines, `feature report 05, ... bytes`, then `the pad sends its full
    reports`; the light bar turns blue with the middle player light. The connection is no longer let go after the
    pairing. `JOYSTICK` lists it; `JOYSTICK 1` follows its sticks, triggers, hat and buttons (mute is button 15). In
    `C:\DEMOS\WOLF3D` (WOLF3D, Configure, joystick, calibrate), it walks and fires through the game port.
  - *DualSense coming back:* hold PS about 10 s to switch it off: `link N disconnected (reason 13)` and `its devices
    are gone`; `JOYSTICK` no longer lists it. Press PS: `... calls: answered`, `link N: connected ... called us`,
    authentication with the link key (`encrypted`), the HID channels opened by the pad (or `not encrypted yet:
    authenticating`, then the host's), and the joystick again, with no command. `BLUETOOTH PAIRED` shows it
    `Connected, encrypted`.
  - *Xbox Wireless Controller (LE, firmware 5.x):* switch it on, hold its pair button until the Xbox button flashes
    quickly; `BLUETOOTH SCAN`, then `BLUETOOTH PAIR <address> /LE`. Expect `paired with ... (LE, ...)`, then
    `HID over GATT: report map of ... bytes, N reports`, `device 045E:0B13` (or its product), `... a joystick of ...
    axes`, the bond named `Xbox Wireless Controller` if it had no name, and reports. `JOYSTICK 1` follows it; Wolf3D
    as above. Switch it off (hold Xbox): the link goes, the joystick with it. Switch it on: `paired device ...
    advertises as ...: connecting`, `encrypting with its LTK`, `encrypted`, HID over GATT again, the joystick back.
    A failure says why: `HID over GATT failed: error 05` means the pad wants an authenticated pairing.
  - *A device paired with no scan before:* `BLUETOOTH FORGET` it, put it in pairing mode, `BLUETOOTH OFF`, `ON` (the
    table is empty), `BLUETOOTH PAIR <address>`: `BLUETOOTH PAIRED` first shows no name; once connected the log says
    `... is <name>` and `... is a device of kind Gamepad`, and `BLUETOOTH PAIRED` and `BLUETOOTH.INI` have both.

**2026-12-26: a Bluetooth device's battery level, on the user's DualSense.** The CSR8510 passed through as above, to
a FAT disk of `make-disk.sh` with KVM. With the pad in pairing mode, `BLUETOOTH SCAN 15` listed it as `BR/EDR  Gamepad
-55 dBm  Wireless Controller`; a first `BLUETOOTH PAIR` came too late, the pad having left pairing mode (page timeout,
`error 04`), and a second, at once, paired it (Just Works, encrypted). The pad sent its full reports, from which the
log said `... battery at 85%`; `BLUETOOTH PAIRED` showed `Connected, encrypted  85%  Wireless Controller` and the
`btdevs` sample `Battery at 85%`. Not tried: an LE device's Battery Service, a HID battery usage, a headset.

**2026-12-23: firmware (D377).**

- **On the host:** `btfw_tests` checks the kernel's list of controllers that wait for their vendor's setup, the reading
  of whether one runs its firmware, BTINTEL.SYS's TLVs, file names, both headers' fragments and the commands of
  linux-firmware's real `ibt-0041-0041.sfi` byte for byte, its `.ddc`'s records, and BTRTL.SYS's chips, formats,
  project IDs and patches cut from the real `rtl_bt` files of both formats.
- **An Intel AX210 through VFIO on artemisa:** its Bluetooth (`8087:0032`) is behind a hub of the chipset's xHCI
  (`0000:02:00.0`, IOMMU group 11, alone), which is bound to `vfio-pci` for the run and back to `xhci_hcd` after, as for
  the G5's tests. Linux has loaded its firmware already, and the controller keeps it through the passthrough, so the
  kernel starts it without BTINTEL.SYS. To load the firmware, `DEVICE=C:\DOS64\BTINTEL.SYS /RELOAD` resets it to its
  bootloader: the log shows `resetting it to its bootloader`, the device `disconnected` and enumerated again, `BTINTEL
  sets it up`, `loading ibt-0041-0041.sfi`, `sent in 2878 fragments, ... ms; boot address 00100800`, `image type 3,
  build 00014118`, the `.ddc`'s settings written, then the layer's line for it, Bluetooth 5.4 (HCI revision 3118). An
  AUTOEXEC.BAT that waits 15 s (`CHOICE /C:YN /T:Y,15`), then runs `BLUETOOTH`, `BLUETOOTH SCAN 6`, `OFF` and `ON`,
  shows it on and scanning. Without `/RELOAD`, the setup finds the firmware running and the controller is started
  again.

## 4. Before every commit

- The code is formatted with `.clang-format` (`tools/check-format.sh`).
- The unit tests pass (`ctest --preset host-tests`).
- Kernel, loader or utility changes have been run in LEMU with the relevant scenario, and the result is mentioned in
  the commit body when it is not obvious.
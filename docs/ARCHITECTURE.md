# DOS64 Architecture

This document describes how DOS64 is designed and why. It is the reference for anyone, human or agent, implementing
the tasks in [ROADMAP.md](ROADMAP.md). When an implementation needs a design choice this document does not cover,
make it, then record it in the [Decision log](#decision-log) at the end in the same commit.

## 1. Principles

- **DOS, not Unix.** One user, one running program, drive letters, `CONFIG.SYS`, `AUTOEXEC.BAT`, DOS error codes and
  DOS semantics. The only programs resident alongside the running one are TSRs and loaded drivers.
- **UEFI is the new BIOS, until boot.** UEFI loads the system and describes the machine. After `ExitBootServices` only
  UEFI runtime services are used. DOS64 owns everything else with its own drivers.
- **Simple over clever.** No scheduler, no threads, no fork, no users and no permissions in the kernel. Polling is
  fine where interrupts add little. A program may have cooperative threads of its own, from the SDK (D084).
- **Testable portable core.** Anything that does not touch hardware (filesystems, parsers, loaders, network protocols)
  builds for the host as well, and is unit tested with GoogleTest. It lives with the component that uses it, and in
  `lib/` only when several components share it (D154).
- **Clean room.** Programs are reimplemented from documentation and observed behaviour. Never copy code from MS-DOS,
  PC-DOS, DR-DOS or 4DOS sources. The MIT-licensed MS-DOS 1.25, 2.0 and 4.0 sources, and the 4DOS 7.50.1 and 8.00
  sources released under an MIT-style license, may be read as a reference for how those did things, but their code is
  not used (decision D032).
- **Third-party code.** Code linked into DOS64 must be compatible with GPL-3.0-or-later, as DOSBox Staging is. Bundled
  programs that are separate executables only need a license that allows distribution (decision D008).
- **FreeDOS first.** Utilities start from FreeDOS programs where possible, then are completed to match the originals
  (decision D009).

## 2. Target and toolchain

- **CPU:** x86-64 only. The baseline is x86-64-v1, with no AVX assumed in the kernel.
- **Firmware:** UEFI 2.x, Class 2 or Class 3, with no CSM needed. The development and test machine is QEMU q35 with
  OVMF.
- **Compiler:** Clang and LLVM tools only (clang, lld, llvm-ar, llvm-objcopy). No GCC-specific extensions beyond what
  clang supports.
- **Binary format:** PE32+ (AMD64) for everything: the loader, the kernel, drivers and programs. This is the same
  format as UEFI images, so one toolchain covers all of them.
- **Calling convention:** the Microsoft x64 ABI, the same as UEFI, so the kernel calls runtime services directly.
- **Targets:**
  - The loader uses DOS64's own triple, `x86_64-pc-dos64`, with `-ffreestanding`, linked through the clang driver
    by lld in its GNU (PE/COFF) mode with `--subsystem efi_application` (`cmake/toolchain-uefi.cmake`), by DOS64's
    clang, which the build makes first in `build/toolchain` (D124).
  - The kernel and drivers use the same target with `--subsystem native`.
  - SDK programs use DOS64's own triple, `x86_64-pc-dos64` (PE/COFF with MinGW's conventions and the Itanium C++
    ABI), with the DOS64 sysroot, built by the same clang and lld (D123). `__DOS64__` is defined and
    no Windows macro is.
  - A long-term goal is upstreaming the `x86_64-pc-dos64` triple to LLVM.
- **Language:** C17 for the system and utilities. C++ only where a dependency requires it (DOSBox Staging, LLVM).

## 3. Boot

### 3.1 Files on the boot volume

| Path                        | Purpose
|-----------------------------|---------
| `\EFI\BOOT\BOOTX64.EFI`     | The DOS64 loader (`boot/`)
| `\DOS64.SYS`                | The kernel, including built-in drivers (`kernel/`, `drivers/`)
| `\COMMAND.COM`              | The 4DOS-compatible shell, a PE32+ image despite the extension
| `\CONFIG.SYS`               | Kernel configuration
| `\AUTOEXEC.BAT`             | Startup batch file
| `\DOS64\`                   | External commands, drivers (`*.SYS`), keyboard layouts and country data

### 3.2 Boot flow

1. The firmware runs `BOOTX64.EFI`.
2. The loader starts serial (COM1) and ConOut logging, then locates the system volume:
   - First it tries its own volume through `EFI_SIMPLE_FILE_SYSTEM_PROTOCOL`.
   - Otherwise, or when its own volume does not hold `\DOS64.SYS`, it looks on the other volumes, the disk it came
     from first: those the firmware reads, through the same protocol, as when the firmware starts the loader from the
     EFI System Partition rather than from the DOS partition beside it; then every `EFI_BLOCK_IO_PROTOCOL` device and
     partition, with DOS64's own filesystem readers (`lib/fs`). This is how DOS64 boots from **exFAT** and **ISO9660**,
     which UEFI firmware cannot read.
3. The loader reads `\DOS64.SYS` and relocates it to the kernel's higher-half base.
4. The loader picks the framebuffer mode with GOP. The mode cannot change after boot without a native GPU driver, so the
   loader takes a mode in this order: an optional `\EFI\DOS64\LOADER.INI` setting, then the firmware's current mode,
   which the monitor is known to show (D076), then, when that one has no framebuffer, the closest that has.
5. The loader collects the memory map, the GOP framebuffer, the ACPI RSDP, SMBIOS, the boot device path and the
   partition identity, and the runtime services table.
6. It builds the initial page tables: identity map of low memory for the transition, higher-half kernel, and a direct
   map of all physical memory.
7. It calls `ExitBootServices`, then `SetVirtualAddressMap` to move the runtime services into the direct map.
8. It jumps to the kernel entry with a pointer to a versioned `BootInfo` structure, defined in
   `boot/include/bootinfo.h` and shared with the kernel. `log=screen` or `log=both` in `LOADER.INI` (D262) shows the
   loader's progress on the screen, and sets a flag in it with which the kernel shows its log there until its console
   starts: on machines without a serial port, the screen tells how far start-up goes.

### 3.3 Boot media

- **FAT12/16/32:** the system is on a FAT partition. The firmware starts the loader from the disk's EFI System
  partition, or from the volume's own `\EFI\BOOT` when the disk has none. DOS64's disk images put the system first and
  an 8 MiB EFI System partition at the end of the disk; the EFI System partition gets no drive letter (D039).
- **ISO9660:** an El Torito EFI boot entry points to a small FAT image that holds only the loader. The system files live
  on the ISO9660 filesystem, Joliet and Rock Ridge included, which the loader reads with `lib/fs`.
- **exFAT:** the firmware cannot read exFAT, so the disk needs a small FAT ESP holding the loader. The loader finds the
  exFAT partition that holds `\DOS64.SYS`. `SYS` and `FDISK` set this layout up automatically.

## 4. Kernel

### 4.1 Address space

There is one address space, as in DOS. Programs run in ring 3 so that a crash in a program cannot corrupt the kernel,
but there is no isolation between a program and the TSRs it shares the space with.

| Range                                  | Use
|----------------------------------------|-----
| `0` - `4 GiB`                          | Reserved for 16/32-bit DOS programs (VDM guest memory, DPMI clients)
| `4 GiB` - `128 TiB`                    | Native programs, TSRs, user heap
| `0xFFFF800000000000` and up            | Direct map of physical memory, UEFI runtime services included
| `0xFFFFFFFF80000000` and up            | Kernel image, kernel heap

Page 0 is never mapped for native programs, to catch null pointers.

### 4.2 Core services

- **Descriptor tables and interrupts:** GDT with ring 0 and ring 3 64-bit segments, 32-bit and 16-bit compatibility
  segments for DPMI, a TSS with IST stacks for NMI, double fault and machine check, and an IDT with handlers for every
  exception.
- **Panic:** a full-screen register dump on the framebuffer and serial, in the spirit of a Windows 9x or DOS
  "General Protection Fault".
- **Memory:**
  - A physical memory manager built from the UEFI memory map: a free-list of runs plus a bitmap for low memory.
  - A virtual memory manager that maps and unmaps pages, with no demand paging and no swapping.
  - A kernel heap, a slab allocator over pages.
- **Interrupt controllers:** LAPIC and IOAPIC, discovered through ACPI MADT. The legacy 8259 PIC is masked, and used
  only as a fallback when there is no MADT.
- **Time:** the LAPIC timer, calibrated against the HPET or the PIT, ticks at 1 kHz. The DOS 18.2 Hz tick count is
  derived from it. Date and time come from UEFI runtime `GetTime`/`SetTime`, with CMOS as a fallback.
- **ACPI:** the static tables (RSDP, XSDT, MADT, FADT, HPET, MCFG) are read at start-up. Once PCI is up the DSDT and
  SSDTs are loaded into an AML interpreter, `kernel/src/acpi/aml` (D070), which runs `\_PIC` and the devices' `_STA` and
  `_INI`, and gives the kernel devices by `_HID` and `_CID` and the methods they have: the floppy controller (`PNP0700`,
  with `_CRS`, `_FDE` and `_FDI`), the serial ports (`PNP0501`, D068) and `\_S5` come from it. Shutdown uses UEFI
  `ResetSystem`, and ACPI's S5 when that fails.
- **Logging:** a kernel log ring buffer, mirrored to COM1 at 115200 8N1, written to the UART directly so that it works
  before interrupts are up and in a panic (D068). Tests rely on it.
- **Vector extensions:** SSE always, and AVX, AVX2 and AVX-512 when the CPU has them, enabled through XSAVE. Kernel
  code never uses the vector registers, so syscalls and interrupts leave them as they are. Their state, sized by
  CPUID, is saved only when one program's code stops for another's: a parent around the child it starts, and a
  program around the TSR hooks that interrupt it. Every program starts with them in their initial state.

### 4.3 Execution model

There is no scheduler. The CPU runs the current program, interrupt handlers, or the kernel on behalf of a syscall.

- Interrupt handlers do the minimum and queue deferred work.
- Deferred work runs on return from a syscall, in the idle loop (a program waiting for input or I/O, where the kernel
  executes `hlt`), and from the timer when the program is running in user mode. Timer-driven deferred work is limited
  to TSR hooks and drivers that ask for it.
- Disk I/O is interrupt-driven with a `hlt` wait. Polling is allowed where simpler.
- Only the BSP runs. Application processors stay parked. SMP is out of scope.

### 4.4 DOS data model

- **Drive table (CDS equivalent):** drive letters A: to the `LASTDRIVE` setting, Z: by default. Each entry has a type
  (local, CD, network, SUBST, JOIN, VDM), a current directory, the mounted filesystem instance and flags.
- **System file table:** a global table of open files, sized by `FILES=`. Each process has a handle table that maps
  handles to entries, with handles 0 to 4 being stdin, stdout, stderr, stdaux and stdprn.
- **Process Info Block (PIB):** the native equivalent of the PSP. It holds:
  - The parent PIB.
  - The command line (UTF-8, no 127-byte limit).
  - The environment block.
  - The handle table.
  - The termination and Ctrl-C callbacks.
  - The return code.
  - The memory owned by the process.

  `EXEC` creates a child PIB and runs it to completion. The parent sleeps inside the `EXEC` syscall, so there is
  exactly one running program.
- **Memory ownership:** every user allocation is tagged with its owner PIB. When a process exits, its memory is freed,
  unless it ended with `KeepResident` (TSR).
- **Errors:** syscalls return DOS error codes, such as 2 (file not found), 3 (path not found), 5 (access denied) and
  8 (insufficient memory), extended with new codes above 0x100 when DOS has none.
- **Critical errors:** a disk error calls the critical-error handler of the current process. The default handler is
  the shell's "Abort, Retry, Ignore, Fail?" prompt, and a process may install its own.
- **Ctrl-C and Ctrl-Break:** checked according to `BREAK=`. They call the process's Ctrl-C handler, which terminates it
  by default.

### 4.5 System calls

Programs enter the kernel with the `syscall` instruction.

- **Registers:** `RAX` holds the function number. Arguments go in `RDI`, `RSI`, `RDX`, `R10`, `R8` and `R9`.
- **Results:** `RAX` holds the result, or a negated DOS error code. `RDX` holds a secondary result. `RCX` and `R11` are
  clobbered by the instruction itself.
- **Wrappers:** `libdos64` in the SDK provides the wrappers, so programs never use the raw registers.
- **Kernel stack:** a program runs on the kernel stack below the point where the kernel entered ring 3 for it. Its
  syscalls and the interrupts that arrive while it runs use that stack, and ending the program returns to that point.
  A child started by `EXEC` therefore runs below its parent's `EXEC` call, which stays intact until the child ends.
- **Faults:** an exception raised in ring 3 ends the program, not the system.

Function numbers are grouped as in INT 21h, with a group in the high byte and the function in the low byte:

| Group  | Area
|--------|------
| `0x00` | Process: exec, exit, keep resident, get return code, PIB, environment, command line
| `0x01` | Console: read and write characters and lines, check input, raw and cooked mode
| `0x02` | File handles: open, create, close, read, write, seek, duplicate, truncate, flush, lock, attributes
| `0x03` | Directories and names: find first and next, mkdir, rmdir, chdir, getcwd, rename, delete, truename
| `0x04` | Memory: allocate, free, resize, query; executable memory for the VDM
| `0x05` | Time: date, time, ticks, sleep
| `0x06` | Devices: IOCTL, device information, install and query drivers
| `0x07` | Drives: current drive, drive information, free space, volume label, SUBST, JOIN, ASSIGN, mount and unmount
| `0x08` | System: version, country, NLS and code pages, `CONFIG.SYS` values, UEFI variables, reboot, power off
| `0x09` | Hooks: register and unregister TSR hooks, multiplex services
| `0x0A` | Video: mode information, framebuffer mapping, text-mode cell access, font, cursor
| `0x0B` | System information: memory figures and maps, loaded modules, devices, memory blocks (D045) and disk buffers
| `0x0C` | Mouse to `0x0C3F`, INT 33h's functions (D066); network from `0x0C40`: sockets, name resolution, interfaces
| `0x0D` | DPMI's descriptors and runs to `0x0D3F` (D099); audio from `0x0D40`: devices, streams, volumes (D163)
| `0x0E` | Ports: serial and parallel port settings, for `MODE` (D046), and serial breaks (D068)
| `0x0F` | National language support: country information, code pages, console fonts, keyboard layouts (D048)

The concrete function table lives in `kernel/include/dos64/syscalls.h`, with the IOCTL functions' in
`kernel/include/ioctl.h` (D302). Those headers are the single source of truth and are also installed in the SDK, where
`<dos64.h>` declares a function for each call.

### 4.6 TSRs and hooks

A 64-bit program cannot simply patch an interrupt vector, so TSRs use a hook API instead:

- **Ending resident:** `KeepResident(bytes)` ends the program and keeps its image, minus what the program releases,
  and any memory it allocated.
- **Unloading:** a resident program unloads itself from one of its hooks or services, usually when another program
  asks through its multiplex service: `ReleaseResident()` unhooks it at once, and the kernel frees it, with its files,
  sockets and memory, once that callback returns (D160).
- **Hooks:** `RegisterHook(event, callback, context)` subscribes to an event: the timer tick, a keystroke before the
  program sees it, idle, Ctrl-C, before or after a given syscall, video output, or a multiplex service.
  - Hooks run in ring 3 on a dedicated hook stack.
  - A hook may consume the event or chain to the next one.
- **Multiplex services:** the native INT 2Fh. A TSR registers a service name and answers calls to it. This is how
  `DOSKEY`-like tools, `PRINT`, `SHARE`, `APPEND` and the network redirector cooperate with the shell and the kernel.

### 4.7 Drivers

- **Character devices:** `CON`, `AUX`, `PRN`, `NUL`, `CLOCK$`, `COM1`-`COM4` and `LPT1`-`LPT3`, with names that work
  in any directory, as in DOS. `COM1`-`COM4` are 16550 UARTs driven by interrupts, with buffers and flow control
  (D068). `KLOG$` reads the kernel log, as far as its ring keeps it, ending with Ctrl-Z: `COPY KLOG$ C:\KLOG.TXT`
  saves it on machines without a serial port. `RANDOM$` gives random bytes without end, as `/dev/urandom` does on
  Unix: from the processor's RDRAND when it has one, mixed with the time stamp counter and the HPET. What is written to
  it is mixed in. The C library's `getentropy` and C++'s `std::random_device` read it.
- **Block devices:** disks and partitions, exposing a sector read/write interface to the block layer.
- **Built-in drivers:** the drivers needed to boot are linked into `DOS64.SYS`: framebuffer console, PS/2, AHCI and
  ATAPI, NVMe, USB (xHCI, EHCI, OHCI, UHCI, with keyboards, mice and mass storage), PCI and the timer.
- **Loadable drivers:** PE32+ images with the `.SYS` extension, loaded by `DEVICE=` in `CONFIG.SYS` or by `DEVLOAD`
  (decision D031).
  - The entry point is `int DriverEntry(const dos64_driver_info *)`, which gets the driver's path and arguments.
  - They import kernel functions from `DOS64.SYS`, through the import library `dos64krnl.lib` in the SDK, and add
    character and block devices; `<dos64/driver.h>` is their whole interface.

## 5. Console, video and input

- **Framebuffer console:** a text-mode emulation on the GOP framebuffer.
  - Cell grids of 80x25 (8x16 font, scaled to fit), 80x43 and 80x50, as with `MODE CON LINES=`.
  - The 16 CGA colours, attributes, blinking (or bright backgrounds), cursor shapes and scrolling.
  - Rendering is incremental: only dirty cells are redrawn.
- **Fonts:** bitmap fonts per code page, in standard CPI files from FreeDOS CPIDOS (`\DOS64\EGA*.CPI`). The code page
  437 fonts are built into the kernel (decision D011).
- **Double-byte code pages:** 932, 936, 949 and 950 are shown as DOS/V showed them: a lead byte and its trail byte in
  two cells are one character drawn 16x16 across both, with glyphs from GNU Unifont in `\DOS64\DBCSFONT.SYS`, and the
  teletype keeps the two bytes in one row (decision D056).
- **Input methods:** `FEP`, a TSR, types Japanese, Korean and Chinese in the double-byte code pages as DOS/V's
  front-end processors did, from dictionaries in `\DOS64`, showing what it composes over the screen (decision D060).
- **Text encoding:** the screen and the keyboard work in the active code page; native programs speak UTF-8 to CON, and
  the kernel converts between the two (decision D053).
  - What a native program writes to CON is shown in the code page. A UTF-8 sequence cut between two writes waits for
    the rest; a byte that starts no valid sequence is shown as the code page byte it is, so code page text still
    shows right. A character the code page lacks gets the font's glyph of bytes 01h-1Fh when it is one of them (☺, ♥,
    arrows), else the nearest the code page has (the letter without its accent, straight quotes, lighter or single box
    lines, ASCII), else `?`; combining marks and zero-width characters take no cell.
  - Typed characters reach native programs as UTF-8, a byte a read, in raw and cooked reads alike; scan codes of keys
    without a character are not converted. Cooked line input edits in the code page, a cell a character, and gives
    the line as UTF-8, its size limit counted in UTF-8 bytes. COMMAND.COM's own line editor and its INKEY and INPUT
    work on whole UTF-8 characters.
  - A program that wants code page bytes asks with `DOS64_SYS_CONSOLE_ENCODING` (0x0190); lib/tui's screens do so
    while open, as their cells are code page bytes. Raw mode (`DOS64_CONSOLE_RAW`) only turns off line editing, Ctrl-C
    and tab expansion, not the conversion. Cells written through the video syscalls are code page bytes. DOS programs
    in the VDM and under the DPMI host use code pages directly.
  - Files, pipes and devices other than CON get the bytes a program writes, so a native program's redirected output
    is UTF-8, in text mode as D040 says; TYPE, MORE and the other filters read both (D043).
- **Video syscalls:** the services of the VGA and VESA BIOS (INT 10h and VBE) as syscalls of group `0x0A`: modes,
  cursor, pages, scrolling, characters and attributes, palette and DAC, fonts, pixels and video state.
  - Text colours go through 16 palette registers into a 256-entry DAC with 8 bits a component, as on VGA; text modes
    start with EGA's 64 colours in the DAC. Setting a mode puts back the palette, the DAC, blinking and the fonts.
  - Fonts are RAM copies of the 8x16 font (25 rows) and the 8x8 font (43 and 50 rows). A loaded glyph may be shorter
    than the mode's font, such as an EGA 8x14 one, and gets blank lines below; there is no 8x14 font of its own.
  - The video state is the mode, cursors, palette, DAC and fonts, not the screen's contents, as with INT 10h AH=1Ch.
- **Graphics:** UEFI cannot change the display mode once the kernel runs, so the display keeps the mode chosen at
  start-up. The classic CGA, EGA, VGA and VESA modes are surfaces in memory, with their palettes, that the kernel
  scales and centres onto the display at every tick or when a program asks. Programs may map the surface, or in the
  native mode the framebuffer itself, and draw directly. The VDM renders emulated VGA output the same way.
- **Keyboard:** PS/2 through the i8042, and USB HID through xHCI.
  - Scan codes are translated to keys by `KEYB` layouts, with the US layout built in.
  - A type-ahead buffer and a key stack for the `KEYSTACK` command.
  - Many machines stop emulating PS/2 once boot services exit, so USB HID is required for real hardware.
- **Mouse:** PS/2 and USB HID, behind an API with the same semantics as INT 33h (position, buttons, ranges, text and
  graphics cursor), with CuteMouse's wheel (D066). The VDM exposes it to DOS programs as INT 33h.

## 6. Storage and filesystems

- **Block layer:** an LRU buffer cache sized from memory (D188), which `BUFFERS=` grows and `SMARTDRV` sets (D189),
  with write-back flushed on idle and on demand.
- **Disk drivers:** AHCI (SATA disks, plus ATAPI CD/DVD), NVMe, USB mass storage (USB Attached SCSI, D299,
  and Bulk-Only Transport) and the floppy disk controller (D069), and RAM disks from the loadable RAMDRIVE.SYS (D191).
- **Partitions:** MBR, including extended and logical partitions, and GPT, including the protective MBR.
- **Drive letters follow DOS order:**
  1. Removable floppy-like devices take A: and B:; a single floppy drive takes both, as in DOS (D069).
  2. The first primary partition of each hard disk.
  3. Logical partitions.
  4. Other primary partitions.
  5. CD and DVD drives, then RAM disks, SUBST and network drives.

  The boot volume is recorded in `BootInfo` and becomes the boot drive.
- **VFS:** the drive table plus a filesystem driver interface: mount, statfs, lookup, open, read, write, truncate,
  readdir, create, unlink, rename, mkdir, rmdir, attributes, times and label.
  - Network drives and the VDM use a **redirector** interface, the equivalent of the INT 2Fh/AH=11h redirector.
- **Names and long file names:** long file names are first-class.
  - The native API takes UTF-8 long names.
  - Lookups are case-insensitive and names keep their case.
  - Both `\` and `/` are path separators.
  - Every file has an 8.3 alias. The FAT alias comes from the directory entry. On other filesystems it is generated
    with numeric tails (`LONGFI~1.TXT`), as Windows does.
  - DOS programs see 8.3 names through the classic INT 21h calls, and long names through INT 21h AX=71xxh.
- **Filesystems:** each lives in `lib/fs/`. All of them build freestanding for the kernel and the loader, and on the
  host for GoogleTest and `tools/mkimage`.

  | Filesystem   | Support
  |--------------|---------
  | FAT12/16/32  | Read and write, VFAT long names, FSInfo on FAT32, and label and serial number
  | exFAT        | Read and write, the up-case table, allocation bitmap and checksums
  | ISO9660      | Read only, with Joliet, Rock Ridge and multi-extent files; El Torito boot catalogue parsing

## 7. Configuration and startup

The kernel parses `\CONFIG.SYS` with the portable parser in `kernel/src/core/config.c`. It supports:

- **Directives:** `FILES`, `BUFFERS`, `LASTDRIVE`, `BREAK`, `SHELL`, `DEVICE`, `DEVICEHIGH`, `INSTALL`, `INSTALLHIGH`,
  `SET`, `COUNTRY`, `NUMLOCK`, `SWITCHES`, `REM` and `;`, `DOS` and `STACKS`.
  - `DEVICEHIGH` and `INSTALLHIGH` are aliases of `DEVICE` and `INSTALL`.
  - `DOS` and `STACKS` are accepted and ignored.
- **MS-DOS 6 menus:** `[MENU]`, `[COMMON]`, `MENUITEM`, `MENUDEFAULT`, `MENUCOLOR`, `SUBMENU` and `INCLUDE`. The chosen
  item is passed to `AUTOEXEC.BAT` as `%CONFIG%`.
- **F5 and F8:** "Starting DOS64..." waits two seconds for them, unless `SWITCHES=/F` or `/N`. F5 skips `CONFIG.SYS`
  and `AUTOEXEC.BAT`. F8 asks before each line, as `DEVICE?=` does for one; Esc answers yes to the rest, F5 skips it.
- **DR-DOS extensions:** `?"prompt"` lines, `:labels`, `GOTO`, `GOSUB`, `RETURN`, `EXIT`, `SWITCH` (a choice of labels
  by key), `ECHO`, `CLS`, `CPOS` and `TIMEOUT` (how long `?` and `SWITCH` wait before taking their default).
- **Order:** the lines are carried out as they come, `INSTALL` programs once the file is read, then `SHELL`
  (decision D030 gives the limits' meaning). A `DEVICE` line that names a program (`.EXE` or `.COM`) rather than a
  driver runs it with the `INSTALL` programs, at its place among them: `HIMEM`, `EMM386` and `DPMS` (D108).

After processing, the kernel runs `SHELL=` (by default `\COMMAND.COM /P`), which runs `AUTOEXEC.BAT`; while there is
no shell, the kernel's own console takes over. Settings are readable by programs through `DOS64_SYS_CONFIG_INFO`.

## 8. Program loading

`EXEC` looks at the file contents, not the extension. `.BAT` and `.BTM` files are handed to the shell.

| Content                                               | Runs as
|-------------------------------------------------------|---------
| PE32+, machine AMD64, `.dos64` program header        | Native program
| MZ with an LE, LX or PE32 (i386) payload, or a DOS extender stub | VDM, with the native DPMI host
| Plain MZ or headerless `.COM`                         | 16-bit DOS program in the VDM

- **Native loader:** the PE32+ loader lives in `lib/pe` and is shared with the loader and the host tests.
  - Every program shares one address space with its parents and the TSRs, so images go where there is room in the
    native program space and are always relocated.
  - Each section gets the protection it asks for; no page is ever writable and executable.
  - The stack has the size the image asks for (1 MiB by default), with a guard page below.
  - It applies base relocations.
  - It loads the DLLs the program imports from, and the DLLs those import from, and binds the imports by name or
    ordinal, following forwarders (decision D026).
  - It sets up thread-local storage and runs the DLLs' entry points and the TLS callbacks.
  - It calls the entry point with the PIB. When the program ends normally, the DLLs and TLS callbacks hear of it.

## 9. DOS program compatibility

### 9.1 VDM: integrated DOSBox Staging

16-bit programs, and the real-mode parts of 32-bit programs, run in the **VDM** (virtual DOS machine), a native DOS64
program built from DOSBox Staging.

- **Source:** DOSBox Staging is a git submodule in `third_party/dosbox-staging`, pinned at release v0.83.1 (commit
  8888ea1, GPL-2.0-or-later, which allows GPL-3.0-or-later). DOS64-specific code lives in `dosbox/`. The libraries
  its core needs are submodules too, built with the SDK by `dosbox/cmake/VdmLibraries.cmake` (D085): iir1 1.11.1
  (MIT) and speexdsp 1.2.1 (BSD-3-Clause), of which only the resampler is used; for MIDI (D172), FluidSynth 2.6.4
  (LGPL-2.1-or-later) with gcem (commit 012ae73, Apache-2.0) and Munt's mt32emu 2.8.6 (LGPL-2.1-or-later). The
  GeneralUser GS 2.0.3 sound font (commit 684543d, its own license, which allows distribution) is
  `third_party/generaluser-gs`.
- **Backends:** DOSBox's SDL GUI, mapper and renderers are replaced by a frontend of DOS64's own (D087):
  - Video renders to the framebuffer, scaled.
  - Input comes from the DOS64 keyboard, in raw mode (D089), and mouse.
  - Audio goes to the DOS64 audio API, on the default output device (D171).
  - Timing uses the DOS64 timer.
- **Drives:** each DOS64 drive appears in the VDM under the same letter, through a DOSBox drive class that calls the
  DOS64 file API (D091). Current directories, the environment, the command line and the return code pass through
  both ways. The user never sees DOSBox's own shell or `MOUNT` commands.
- **Launch:** the kernel's `EXEC` starts `\DOS64\VDM\VDM.EXE` on the boot drive in the program's place, with the
  program's short path and its command tail, so to the user the program simply runs. Until the DPMI host (M13),
  DOS-extended programs go to the VDM too. A text-mode program shares the console's screen as it is, with no mode
  change and nothing cleared (D086).
- **Configuration:** the machine type, memory, CPU cycles and sound cards are set in `\DOS64\VDM\VDM.INI`, with
  sensible defaults. A program's own settings override them, as a PIF did: `\DOS64\VDM\PROGRAMS\NAME.INI`, then
  `NAME.VDM` beside the program (DOSBox patch 0012, in place of a `dosbox.conf` in the current directory).
- **Files:** the VDM's directory, `\DOS64\VDM`, holds `VDM.EXE`, DOSBox Staging's license and the resources DOSBox
  loads from beside its executable, in `RESOURCES`.
- **C++ runtime:** DOSBox Staging requires the SDK's C++ runtime (libc++, libc++abi, libunwind). The dynamic recompiler
  needs executable memory, which syscall group `0x04` provides.

### 9.2 Native DPMI host

32-bit DPMI programs run natively on the CPU in long-mode compatibility mode, for speed:

1. The program starts in the VDM, because DOS extender stubs begin in real mode. The VDM's guest RAM (conventional and
   extended memory) is mapped at linear address 0 of the DOS64 address space, so real-mode and protected-mode
   addresses agree.
2. When the program calls the DPMI entry point (INT 2Fh AX=1687h), the VDM's DPMI host takes the CPU state from the
   emulated CPU.
3. The DPMI host builds an LDT with the client's 32-bit or 16-bit segments, and the kernel runs the client in ring 3
   compatibility mode until it raises an exception or its time slice ends (D099).
4. Real-mode interrupts, far calls and callbacks requested by the client are reflected into the VDM's emulated CPU, and
   the results are copied back. Long mode has no V86 mode, so emulation is the only way to run real-mode code.
   A 32-bit client's INT 21h calls are translated as Windows and HDPMI translate them: their data, above the first
   megabyte, goes through a transfer buffer (D112).
5. Hardware interrupts and exceptions are delivered to the client's handlers as the DPMI specification requires.

The host gives DPMI 1.0 (D107), plus XMS and VCPI where extenders need them. Programs that misbehave under the
native host run fully inside the emulator instead: `[dpmi] host = off` in their own settings
(`\DOS64\VDM\PROGRAMS\NAME.INI` or `NAME.VDM`), or in `\DOS64\VDM\VDM.INI` for every program, hides the host, and
the program enters protected mode its own way, in the emulated CPU. While the host is on, real mode looks like V86
mode under an EMM386, so that extenders with a host of their own use DPMI instead of switching the CPU themselves
(D105). `HIMEM`, `EMM386` and `DPMS` are programs that turn XMS, EMS, VCPI, UMBs and the native host on or off in
`VDM.INI` (D108).

## 10. Shell

`COMMAND.COM` is a clean-room reimplementation of the **4DOS** command interpreter, as a native program. It provides:

- **Commands and syntax:** every 4DOS internal command, with the same switches, syntax and messages wherever
  practical.
- **Scripting:** batch files and `.BTM` files, aliases, variable functions (`%@...[]`), internal variables (`%_...`),
  command history, filename completion, `COMMAND.INI` (4DOS.INI's directives, D033) and descriptions
  (`DESCRIPT.ION`).
- **Pipes:** run through temporary files, as DOS did, because only one program runs at a time.
- **Startup:** the switches `/P`, `/C`, `/K`, `/E` and `/F` work as in COMMAND.COM and 4DOS.

The command parser and the expression evaluator live in `lib/shell`, so they can be unit tested on the host.

## 11. SDK

The SDK is installed to a sysroot (`<build>/sdk/sysroot` while building DOS64) together with a CMake toolchain file
(`sdk/cmake/dos64-toolchain.cmake`) and a CMake platform module (`sdk/cmake/Platform/DOS64.cmake`).

- **Target:** `x86_64-pc-dos64` (D123): `__DOS64__` defined, no Windows macro, a 32-bit `wchar_t`. The SDK builds
  the clang and lld that know it, for the host, into `<build>/sdk/host`.
  Programs are `.exe` files starting at `dos64_start` in `crt1.o`; DLLs are `.dll` files starting at
  `dos64_dll_start` in `dllcrt1.o`, with an import library.
- **Building:** `sdk/CMakeLists.txt` builds each runtime as an external project with the toolchain file, from the
  llvm-project submodule (`third_party/llvm-project`, pinned at llvmorg-23.1.8, Apache-2.0 WITH LLVM-exception). LLVM
  libc is built from a copy of its sources given DOS64's patches (`sdk/libc/patches`) and overlay of new files
  (`sdk/libc/overlay`, which mirrors LLVM's tree), as the `dos64` operating system (D028).

| Component                                    | Role
|----------------------------------------------|------
| `crt0`                                       | Entry point, PIB parsing, argument splitting, exit
| `libdos64`                                   | Syscall wrappers and DOS64 headers (`<dos64/...>`)
| LLVM libc (full build)                       | ISO C library, with a DOS64 OS layer under `sdk/libc`; no POSIX (D111)
| compiler-rt, libunwind, libc++abi, libc++    | Runtime and C++ standard library

The SDK is used in two ways:

- **Cross-compiling:** with the host's clang and lld, using `sdk/cmake/dos64-toolchain.cmake`.
- **Self-hosted:** with clang, lld, the LLVM binary tools and NASM built with the cross SDK, running on DOS64.

Programs get ISO C and C++ and DOS64's own API, not POSIX (D111): the C library has ISO C's functions, C23's
included, with C11's threads (D113) and DOS64's extensions in `<dos64/stdio.h>` (D114), and `libdos64` the rest.

## 12. Networking

Networking is built in layers, all loaded as drivers or TSRs from `CONFIG.SYS` or `AUTOEXEC.BAT`. It polls from the
timer and idle hooks, because there are no threads.

1. **NIC drivers:** virtio-net, Intel e1000 and e1000e, Realtek RTL8139, and Realtek RTL8125 (D134).
2. **TCP/IP stack:** DOS64's own stack in `net/`. Its protocol logic lives in `net/core` and is unit tested on the host.
   - It covers Ethernet, ARP, IPv4, ICMP, UDP, TCP, DHCP and DNS. IPv6 is not supported (D137).
   - Programs reach it through the socket syscalls in group `0x0C`, from `0x0C40` (D066).
3. **Packet driver interface:** a packet driver inside the VDM, so 16-bit DOS network programs work.
4. **SMB client:** a redirector that mounts SMB2 and SMB3 shares as drive letters, with NTLMv2 authentication, and
   SMB1's NT LM 0.12 shares of servers that have nothing newer (D143).
5. **Commands:** `NET` (USE, VIEW, LOGON, LOGOFF, TIME, START, STOP, CONFIG, PASSWORD), plus `PING`, `IPCONFIG`, `FTP`
   and `TELNET`.
6. **SMB server:** `NET SHARE`, in a later milestone.

## 13. Audio

- **Drivers:** Intel HDA, with AC97 for older and emulated machines, loadable `.SYS` files that register devices
  playing, and recording, 16-bit stereo at one rate (driver ABI 10).
- **API:** native PCM stream syscalls in group `0x0D` from `0x0D40`: any rate, mono or stereo, 8 or 16 bits, which
  the kernel converts and mixes into the device's format (D163).
- **DOS programs:** the VDM's Sound Blaster, OPL, GUS and similar emulations play through this API.

## 14. Repository layout

| Path              | Content
|-------------------|---------
| `boot/`           | UEFI loader and the `BootInfo` definition
| `kernel/`         | Kernel core, VFS, syscalls, program loader, DPMI host
| `drivers/`        | Hardware drivers: built-in and loadable `.SYS`
| `lib/`            | Libraries several components share (`base`, `fs`, `nls`, `pe`, `shell`, `usb`), also for the host
| `apps/`           | Shell and utilities, one subdirectory per program
| `sdk/`            | Sysroot sources, libc OS layer, toolchain files, samples
| `dosbox/`         | DOS64 backends and integration for DOSBox Staging
| `net/`            | Network stack and redirector drivers
| `demos/`          | The VDM's demos in `C:\DEMOS`, from programs imported in `third_party/` (D094, D368)
| `packages/`       | The definitions of DOS64's packages: the paths each owns and its licenses (D213)
| `tools/`          | Host tools, such as `mkimage` for disk and ISO images and `mkpkg` for packages
| `tests/`          | GoogleTest unit tests (`tests/unit/`) and LEMU scenarios (`tests/lemu/`)
| `third_party/`    | Git submodules: DOSBox Staging, LLVM components, GoogleTest
| `docs/`           | Architecture, roadmap, testing guide

## 15. Testing

See [TESTING.md](TESTING.md). In short:

- Code that does not touch hardware, in `lib/` or in the component that uses it, and host tools are covered by
  GoogleTest.
- Everything that runs in DOS64 is verified in a QEMU and OVMF virtual machine driven through LEMU's MCP server, using
  the serial log and screen text.

## Decision log

Append entries here as `### DNNN: Title`, with the date, the decision and the reason. Never rewrite an earlier entry.
Add a new one that supersedes it.

### D001: Exit boot services after loading

2026-12-15. The loader calls `ExitBootServices`. The kernel uses only UEFI runtime services afterwards and owns the
hardware with its own drivers. This gives full control over interrupts, memory and devices, which DPMI and the VDM
need.

### D002: PE32+ and the Microsoft x64 ABI everywhere

2026-12-15. The loader, kernel, drivers and programs are all PE32+. This matches UEFI images and lets one Clang and
lld-link toolchain build everything. `.COM` and `.EXE` names stay natural because `EXEC` inspects the contents.

### D003: DOSBox Staging for 16-bit programs

2026-12-15. DOSBox Staging is integrated as the VDM, chosen over DOSBox-X and the original DOSBox for its modern,
maintained C++ codebase, which is easier to separate from SDL. It is licensed GPL-2.0-or-later, so it can be combined
with GPL-3.0-or-later code.

### D004: Native DPMI host with emulated real mode

2026-12-15. 32-bit DPMI clients run natively in compatibility mode. Real-mode code runs in the VDM's emulated CPU,
because long mode has no V86 mode. Programs that fail natively can run fully inside the VDM.

### D005: License GPL-3.0-or-later

2026-12-15. Every source file starts with `SPDX-License-Identifier: GPL-3.0-or-later`, except the SDK's runtime (D027).

### D006: SDK on LLVM libc and the MinGW-style triple

2026-12-15. SDK programs are built with `x86_64-w64-windows-gnu` (PE/COFF with the Itanium C++ ABI) and a DOS64 sysroot
that uses LLVM libc with a DOS64 OS layer. Every runtime component then comes from the LLVM project. The Windows macros
are undefined and `__DOS64__` is defined. Revisit this if LLVM libc's full build proves too hard to port; picolibc
plus a POSIX shim is the fallback.

### D007: 7-Zip as the bundled archiver

2026-12-15. DOS64 ships the 7-Zip console program as `7Z.EXE`, built with the SDK. 7-Zip is licensed under the GNU
LGPL 2.1 or later, with some parts under the BSD 3-clause license, and both are compatible with GPL-3.0-or-later. Its
RAR decoder carries the unRAR license restriction, which is not GPL-compatible, so 7-Zip is built without the RAR
code and cannot extract RAR archives. If 7-Zip ever cannot be included, use Info-ZIP's `unzip` (Info-ZIP license,
BSD-like and GPL-compatible) instead. If neither can be included, ship no archiver.

### D008: Bundled programs only need a redistributable license

2026-12-15. Supersedes the license reasoning of D007. Programs bundled as separate executables are aggregated with
DOS64, not linked with it, so their licenses only need to allow distribution. Code linked into DOS64 must still be
compatible with GPL-3.0-or-later. 7-Zip is therefore built with its RAR support, under the unRAR license restriction
(the code may not be used to create RAR archives).

### D009: Utilities start from FreeDOS

2026-12-15. When FreeDOS has a program that DOS64 needs and its license allows distribution, DOS64 imports it and
ports it to a native program instead of writing it from scratch. Many FreeDOS programs lack switches or behaviour of
the MS-DOS, PC-DOS and DR-DOS originals, so every imported program is compared against them and completed. Imported
files keep their original license, since these programs are separate executables (D008).

### D010: Runtime services in the direct map, loader memory types

2026-12-15. The loader gives the UEFI runtime services virtual addresses in the direct map (physical address plus
`0xFFFF800000000000`), so they stay reachable for as long as the direct map exists, with no separate mappings. The
direct map covers RAM, the framebuffer and runtime memory up to at least 4 GiB; high device memory such as 64-bit PCI
windows is mapped by the kernel on demand. The loader allocates the kernel image, its stack, the boot information and
the page tables with OS loader memory types (0x80000000 to 0x80000003), which the memory map reports as
`DOS64_MEMORY_KERNEL`, `DOS64_MEMORY_KERNEL_STACK`, `DOS64_MEMORY_BOOT_INFO` and `DOS64_MEMORY_PAGE_TABLES`.

### D011: Fonts from FreeDOS CPIDOS

2026-12-15. The console and the code page support use the fonts of the FreeDOS CPIDOS package (GPL-2.0-or-later),
imported in `third_party/cpidos`. The kernel's built-in code page 437 fonts, 8x16 and 8x8, are generated from
`EGA.CPI` at build time by `tools/cpi2c`; other code pages are read from the CPI files at run time with `lib/cpi`.

### D012: Default graphics mode 1280x800

2026-12-15. Superseded by D076 for the loader's choice. The loader picks the mode closest to 1280x800 unless
`LOADER.INI` says otherwise. The console draws text
modes at integer scales, centred: 80x25 with the 8x16 font is 640x400 pixels, so 1280x800 shows it at exactly twice
its size, filling the screen. Panels with other sizes usually offer 1280x1024 or larger, which also scale by two.

### D013: MSI for PCI interrupts; bounce buffers for disk DMA

2026-12-15. Without an ACPI AML interpreter the kernel cannot read the PCI interrupt routing (`_PRT`), so PCI
drivers use MSI, and poll on the 1 ms timer tick when a device has no MSI. Disk drivers move data through a bounce
buffer below 4 GiB (64 KiB per AHCI port): any caller buffer then works whatever its alignment, location or physical
contiguity, at the cost of one copy. Drivers can switch to direct DMA later where that copy matters.

### D014: Rock Ridge names before Joliet ones; short names for CDs

2026-12-15. When a CD has both, the ISO9660 driver takes names from Rock Ridge (in the primary tree) rather than from
Joliet: they are not limited to 64 characters and keep their case, and the primary tree gives DOS its 8.3 names. The
short name of an entry is its ISO9660 name under Rock Ridge, or its own name under Joliet and on plain discs, when
that is a valid 8.3 name; otherwise it is a `~N` alias made as on FAT, against the names given earlier in the same
directory. Aliases therefore depend only on the order of the directory, which never changes on a CD. A real name that
looks like an alias given earlier can still collide with it.

### D015: exFAT reading and its short names

2026-12-15. (The aliases are now kept on disk: see D016.) exFAT keeps no 8.3 names, but the classic DOS calls need
them, so exFAT listings give aliases the same way as CDs (D014). On a volume that changes, an alias can change when an
entry earlier in the directory is created or deleted, as with any name generated at listing time. Entry sets with a
wrong checksum are skipped rather than failing the listing, and a main boot region with a wrong checksum is not
mounted. The exFAT test image is written by the Linux exFAT driver through udisks and kept compressed in the
repository, since no tool adds files to exFAT without mounting it.

### D016: Short names of exFAT kept in a file of each directory

2026-12-15. Replaces the aliases made at listing time of D015, which could change when another entry came or went.
Each exFAT directory DOS64 lists or changes gets a hidden, system file, `.dos64-shortnames` (the dot also hides it on
Unix), keeping the short name of every entry by its long name, the way Mac OS X keeps `.DS_Store`. Listings give
entries the file does not know a name that no recorded entry has and record it, and drop the records of entries
that are gone once they have seen the whole directory; creating, removing and renaming through DOS64 update it. A
rename that only changes the case keeps the short name; other renames get a new one, as on Windows. DOS64 never
lists the file, refuses its name for new entries, and counts a directory holding only it as empty. Read-only volumes
use the file without writing it. Changes other systems make are caught up at the next listing; a short name only
changes if its entry is renamed or removed elsewhere. Entry parent ids carry the cluster count of contiguous
directories, so that a directory known only by its id is still bounded.

### D017: No QBASIC; EDIT highlights syntax instead

2026-12-15. A QBasic-compatible interpreter would be a project of its own: the language, its graphics, sound and
hardware access, and the IDE with its debugger. DOS64 leaves `QBASIC` out. (Revisited by D318: it became that project,
M26's Claunia's Rapid BASIC.) `EDIT`, which on MS-DOS 5 and 6 was QBASIC
in editor mode, is its own program, and gains syntax highlighting from definition files users can add. Users who own
QBASIC run it in the VDM like any 16-bit program.

### D018: Programs get AVX and AVX-512; the kernel stays off the vector registers

2026-12-15. The kernel enables every vector extension the CPU offers to ring 3, AVX-512 included, and saves their
state with XSAVE (FXSAVE on CPUs without it) only where one program's code gives way to another's: `EXEC` and TSR
hooks. The kernel itself is built with general registers only, so syscalls and interrupts cost no state saving and a
syscall keeps every vector register. AMX and other components that need a permission request are left off.

### D019: Native programs carry a .dos64 header

2026-12-15. A DOS64 program is a PE32+ console image for AMD64, like a Windows one, so the format alone cannot tell
them apart. Native programs carry a `dos64_program_header` (magic `DOS64EXE` and the ABI version) in a section named
`.dos64`, which the SDK's crt0 provides; `EXEC` runs only images that have it, and refuses other AMD64 PE files as
Windows programs. The header leaves room for flags a later ABI needs.

### D020: Executable memory blocks are also writable

2026-12-15. Program images are never writable and executable at once, but a block a program allocates as executable
is writable too, so that programs that make code at run time, such as JIT compilers and DOSBox's dynamic core, can
write and run it without a protection syscall for every change.

### D021: Graphics modes are chunky surfaces of one byte a pixel

2026-12-15. The CGA, EGA, VGA and VESA modes a native program sets are surfaces in memory with one byte a pixel,
whatever their depth, not the planar or interleaved memory of the real adapters. The kernel draws the lines that
changed onto the display at every redraw, at the largest integer scale that fits, with the lines of 640x200 modes
doubled. Native programs gain nothing from planes and bit masks, and DOS programs that program the VGA registers run
in the VDM, which emulates them. Only the 8-bit VESA modes are offered: a program that wants more colours uses the
native mode, the display itself. Text written in a graphics mode is drawn into the pixels with the screen's fonts,
the 14-line cells of 350-line modes taking the middle 14 lines of the 8x16 glyphs.

### D022: ClamAV instead of MSAV and VSAFE

2026-12-15. DOS64 does not write a virus scanner of its own. It bundles ClamAV (GPL-2.0-only, a separate program,
so D008 allows it), built with the SDK: `CLAMSCAN` scans files and drives and `FRESHCLAM` updates the signature
database over the network. MS-DOS's `MSAV` and its resident monitor `VSAFE` are not provided, under those names or
any other. ClamAV 1.x needs Rust, so the SDK gains a Rust target first. `clamd` and on-access scanning have no place
in a single-tasking system.

### D023: DOOM and MPlayer are bundled

2026-12-15. DOS64 ships `DOOM.EXE`, a native build of doomgeneric (the GPL-2.0 release of id Software's DOOM source,
made portable), with the shareware `DOOM1.WAD` unmodified, and `MPLAYER.EXE`, a native port of MPlayer and its
built-in FFmpeg. Both are separate programs (D008). The WAD is not free software: it is included only once its
shareware terms are checked to allow it, and those terms are recorded here when they are. The original `DOOM.EXE`,
a DOS/4GW program, also serves as a test of the native DPMI host (M13) for those who have it.

### D024: rsync runs its processes as coroutines

2026-12-15. DOS64 bundles rsync (GPL-3.0-or-later, a separate program under D008). rsync forks: a local copy, or a
pull, splits into a sender, a generator and a receiver talking over sockets, and remote transfers start `ssh` as a
child. DOS64 has no fork and runs one program at a time, so the port runs those roles as coroutines inside one
process, switching stacks wherever one would block on a pipe, and links libssh2 for the SSH transport instead of
starting `ssh`. The coroutine support goes in the SDK, where other ports that fork for the same reason can use it.

### D025: SSH from Dropbear, with the server as a TSR

2026-12-15. DOS64 bundles Dropbear (MIT): `SSH` and `SCP` from its client, and `SSHD` from its server. Dropbear is
small, carries its own cryptography, and has both halves. DOS64 runs one program at a time and has no fork, so
`SSHD` is a TSR that handles its connections from the timer and idle hooks. A shell session does not get a session of
its own: it shares the console, showing the remote side the screen and putting its keys into the keyboard buffer, as
remote control programs did on DOS. File transfers (SFTP and `scp`) are served in the background without involving
the console. DOS64 has no users or permissions, so anyone who logs in owns the machine: `SSHD` accepts only public
keys unless configured otherwise, and is never started unless the user asks for it.

### D026: DLLs are per process, and TLS works as on Windows

2026-12-15. A native program may import from DLLs: PE32+ DLLs that carry the `.dos64` program header like programs.
Each process loads its own copy of every DLL it uses, freed when it ends; with one program running at a time, sharing
code between processes would save little and complicate unloading. A DLL is looked for in the program's directory,
then in `\DOS64` on the boot drive, then along the program's `PATH`. Its entry point gets the module address and the
reason, 1 at the start and 0 at the end, as `DllMain` does, and runs on the program's stack; refusing, or ending the
program, makes `EXEC` fail. Thread-local storage follows the Windows layout, which is what clang generates for the
SDK's MinGW-style target: GS points to a per-process thread block shaped like the start of a Windows TEB (stack base
and limit at 8 and 10h, itself at 30h, the TLS array at 58h), and each module with a TLS directory gets an index and a
block copied from its template. The kernel never uses GS, so it simply loads the current process's thread block
whenever the current process changes.

### D027: The SDK's runtime is Apache-2.0 with the LLVM exception

2026-12-15. What the SDK links into every program (the start-up code, libdos64, DOS64's operating system layer in LLVM
libc, and the public `<dos64/syscalls.h>`) is licensed Apache-2.0 WITH LLVM-exception, like LLVM libc and libc++, which
it extends. Programs built with the SDK may then carry any license, GPL-2.0-only ones such as ClamAV included. The
rest of DOS64 stays GPL-3.0-or-later; Apache-2.0 code may be linked into it, as the kernel does with the header.

### D028: LLVM libc on a dos64 operating system of its own

2026-12-15. The SDK's C library is LLVM libc in full-build mode, given a `dos64` operating system: an overlay of new
files under `sdk/libc/overlay` and small patches to LLVM's own files under `sdk/libc/patches`, applied to a copy of
the llvm-project submodule's `libc` at build time, so the submodule stays pristine. The choices behind its behaviour:

- `long` is 32 bits wide (LLP64, as the target's ABI has it), and `wchar_t` 32 bits, as POSIX programs expect.
- errno values are Linux's, so that ported programs and LLVM's message tables agree; DOS errors map onto them.
- Files are read and written as they are, with LF line ends. Character devices, such as the console, get CR LF on
  output and have CR removed on input, so that `printf("\n")` works on the screen without text and binary modes.
- `time()` is UTC, which the kernel keeps; `localtime()` and `mktime()` take local time in the zone of `TZ=`, and so
  do files' times as POSIX times, each at the offset in force then (D257).
- `malloc` is LLVM's free-list heap over 1 MiB blocks from `DOS64_SYS_ALLOCATE`, larger requests getting blocks of
  their own.
- There are no threads and no signals: `abort()` ends the program with code 3, and the errno is one shared variable.
- `setjmp` keeps what the Microsoft x64 ABI requires: RSI, RDI and XMM6 to XMM15 besides the System V registers.
- Each DLL links its own copy of the C library; its constructors and exit handlers run when it attaches and
  detaches.

### D029: C++ exceptions unwind with DWARF tables

2026-12-15. On `x86_64-w64-windows-gnu` clang unwinds C++ exceptions with Windows' SEH tables, whose unwinder is part of
Windows. The SDK compiles with `-fdwarf-exceptions` instead: images carry `.eh_frame` (shortened to `.eh_fram` by the
linker) and the personality is `__gxx_personality_v0`. libunwind reads those tables; it is built as for Windows x64,
whose register conventions and object format DOS64 programs share, but finds a frame's tables by asking the kernel for
the module holding its address (`DOS64_SYS_FIND_MODULE`) and reading that image's section table, with no Windows API.
libc++abi and libc++ are built for LLVM libc, statically, without threads, the file system, a random device, time zones
or wide characters, which the C library does not offer yet; libc++abi takes the 64-bit exception layout, as `long` is
32 bits wide.

Superseded in part: libc++ has threads by D084 and D113, the file system with DOS paths by D088, a random device on
`RANDOM$`, wide characters by D121 and time zones by D275.

### D031: Drivers see a small interface of their own

2026-12-16. Loadable drivers do not use the kernel's internal structures. `<dos64/driver.h>` declares what `DOS64.SYS`
exports to them (logging, memory, time, device memory, and adding character and block devices, plus `memcpy`,
`memmove`, `memset` and `memcmp`, which the compiler calls) and the structures they fill in; the kernel wraps their
devices in its own, so that the kernel may change while drivers keep working. A driver is a PE32+ image for the
native subsystem, which the SDK makes of a CMake `MODULE` library; the kernel refuses any other image, as a program
would run in ring 0. It is laid out in the driver area at `0xFFFFFFFFA0000000`, bound to the kernel's exports, given
each section's protection and started at `DriverEntry`, which can refuse to stay. Drivers are compiled without the
vector registers and get no C library, as both would disturb the program the kernel serves. Devices a driver adds come
before the built-in ones of the same name, as DOS's device chain had it, and block devices take the next free drive
letters.

### D032: The 4DOS sources may be read as a reference

2026-12-16. Rex Conn released the 4DOS sources (4DOS 7.50.1, then 8.00) under an MIT-style license. Like the
MIT-licensed MS-DOS sources, they may be read to learn how 4DOS behaves: its command list, switches, parsing rules,
messages and edge cases, so that `COMMAND.COM` matches it. Their code is not copied into DOS64: the license forbids
use in a commercial product without Rex Conn's written permission, which GPL-3.0-or-later cannot carry, and most of it
is 16-bit assembly besides.

### D033: The shell's settings file is COMMAND.INI

2026-12-16. DOS64's `COMMAND.COM` is its own shell, compatible with 4DOS rather than 4DOS itself, so its settings file
is `COMMAND.INI`, not `4DOS.INI`. It takes 4DOS.INI's sections and directives, so that a 4DOS.INI copied under the
new name works, and is looked for as 4DOS looks for its file: where `@inifile` on the command line says, next to
`COMMAND.COM`, then in the root of the boot drive.

### D034: The shell's own files and name are COMMAND's

2026-12-16. As with COMMAND.INI (D033), what 4DOS names after itself is named after COMMAND in DOS64's shell. The
automatic batch files are `COMSTART` and `COMEXIT` (`.BTM` or `.BAT`) instead of 4START and 4EXIT, `%_cmdproc` is
`COMMAND`, and COMMAND.INI's global section may be called `[COMMAND]` as well as `[4DOS]`. 4DOS's directive names,
4StartPath among them, are kept, so that its settings carry over.

### D035: COMMAND.COM's help is the system's

2026-12-16. COMMAND.COM has no help of its own. Its `HELP` command and `/?` after any internal command run the
operating system's `HELP` program on that command, so that one help system covers the shell, the utilities and the
rest of DOS64. Until that program exists, they say that HELP is not installed. Revised by D192: `/?` shows the
command's usage itself, and only `HELP` runs the program.

### D036: Removable media is controlled through SCSI passthrough

2026-12-16. There is no system call for each thing a drive can do with its media. Instead, `DOS64_IOCTL_SCSI`, a
drive IOCTL like DOS's 4408h and 440Dh, passes any SCSI command through to the drive's device, as ASPI did, and
programs build the commands they need: `EJECTMEDIA` and `CLOSETRAY` send START STOP UNIT, and a CD player or a
burner can send the rest. The kernel copies the data through its own memory, takes no more than 64 KiB per command,
and checks the media again before its next use, as the command may have ejected or changed it.

### D037: Disk utilities reach disks through drive IOCTLs

2026-12-16. FDISK, FORMAT, SYS, CHKDSK and SCANDISK read and write sectors through drive IOCTL functions of
`DOS64_SYS_IOCTL`, as DOS's INT 25h, INT 26h and IOCTL 440Dh did, rather than through handles or new system calls. The
handle argument names a drive: 0 for the current one, 1 for A: to 26 for Z:, and from `DOS64_DISK_FIRST` (0x80, as in
INT 13h) the physical disks in the order the kernel found them. Functions give the drive's or disk's information,
read and write sectors through the disk cache, and lock and unlock a volume: a locked volume is dismounted and no
program can open files on it, and only the locking program may write its sectors. A lock ends with the program that
took it. A changed partition table takes effect when DOS64 restarts, as with MS-DOS's FDISK.

### D038: CHKDSK reports and SCANDISK repairs

2026-12-16. CHKDSK only reports: the volume's information (size, files, directories, free space, clusters and their
size) and the errors it finds. It has no `/F` and changes nothing, and when it finds errors it tells the user to run
SCANDISK, which is the program that repairs volumes.

### D039: C: is the drive DOS64 started from, and EFI System partitions get no letter

2026-12-16. The volume the loader read `\DOS64.SYS` from is always C:, whatever disk, partition or CD it is, so that
the system's files are where DOS programs expect them. A floppy is the exception, and keeps its A: or B: as in DOS.
The other volumes take the letters after it in DOS's order. An EFI System partition never gets a letter, even when
DOS64 started from one: it holds the loader and belongs to the firmware, and SYS reaches it through the drive IOCTLs
of its disk. So a system volume cannot be the EFI System partition itself, and DOS64's disk images have a FAT
system partition at 1 MiB and an 8 MiB EFI System partition at the end of the disk; exFAT disks keep theirs first.

### D040: SDK streams are text mode unless opened as binary

2026-12-16. As in DOS's C compilers, a stdio stream of a program built with the SDK is in text mode unless its mode
has `b`: what it writes has each LF as CR LF, and when it reads, CR LF becomes LF. The standard streams are text mode
too, so a program's redirected output is a DOS text file. `t` in a mode is accepted, and devices keep the
translation they always had. DOS64's own `dos64_read` and `dos64_write` move bytes as they are.

### D041: SCANDISK repairs a locked volume, with its undo file on another drive

2026-12-16. SCANDISK locks the volume before it checks it, unless `/CHECKONLY`, and repairs it through the drive
IOCTLs (D037) while it is locked; a volume in use is checked only. Before each sector is first changed, what it held
goes to the undo file `SCANDISK.UND` in the root of another drive the user chooses, as MS-DOS ScanDisk kept its undo
information on a floppy: a 64-byte header (`DOS64UND`, the version, the sector size, the drive letter, the volume's
first sector and size on its disk, and when) and then each sector's number and old contents. `SCANDISK /UNDO` writes
them back to the same volume, locked, after checking it is where it was, and deletes the file. `/AUTOFIX` keeps no undo
information. The clusters the surface scan cannot read are given to a second check, which moves what files had in
them and marks them bad.

### D042: FreeDOS utilities under GPL-2.0-only are rewritten, not ported

2026-12-16. Refines D009. A FreeDOS program licensed GPL-2.0-only cannot be combined in one executable with DOS64's
GPL-3.0-or-later libraries (lib/copy, lib/shell, lib/tui and the rest), which the utilities share. Such a program is
therefore not imported and ported; DOS64 writes its own, using the FreeDOS program's documentation only to see what
it adds over the MS-DOS, PC-DOS and DR-DOS originals. XCOPY and REPLACE (both GPL-2.0-only) are the first; DELTREE,
GPL-2.0-or-later but written in 16-bit assembly, is rewritten under D009's step 4 instead.

### D043: The text filters read UTF-8, or the code page where a file is not UTF-8

2026-12-16. MORE, FIND, SORT and FC share lib/text, which reads a text file's characters as UTF-8 and takes any byte
that does not start a valid UTF-8 sequence as a character of the active code page, so files written by DOS programs
and by DOS64's own programs both work, even mixed. Case is folded on Unicode characters, and SORT weighs accented Latin
letters as their base letters until country data gives a collating table. Lines end at a line feed, with the carriage
return before it dropped, and a Ctrl-Z ends a text, as in DOS. The filters read their whole input before they work on
it, as the shell's pipes are temporary files anyway; MORE then takes its keys from CON.

### D044: SUBST drives are kept by the kernel and resolved to their host's paths

2026-12-16. A SUBST drive is an entry of the kernel's drive table that names a directory of another drive, its host,
not a volume. Every path is resolved through it before it reaches a volume: `X:\SUB\FILE` becomes `C:\DIR\SUB\FILE`,
so every program and the shell see the drive, and TRUENAME shows where a file really is, as on MS-DOS. Only the
drive's current directory is its own, kept below its root; `..` cannot climb above it. Its drive information is its
host volume's, with `DOS64_DRIVE_FLAG_SUBST` set, so that `DIR` shows the free space, while the drive IOCTLs (D037) and
the volume label refuse it: FORMAT, CHKDSK, SCANDISK, SYS and LABEL refuse SUBST drives, as MS-DOS's did. A SUBST
drive always points at a real drive, a path on another SUBST drive being followed when it is made, and its letter must
be free and within `LASTDRIVE`. Its host volume cannot be locked, and its directory cannot be removed, while it
exists. The current drive cannot stop being a SUBST drive. JOIN and ASSIGN, which the drive table also allows for, are
left for later.

### D045: MEM shows flat memory, through system information syscalls

2026-12-16. DOS64's memory is flat, so MEM keeps MS-DOS 6's look and switches but not its memory types. Instead of the
conventional, upper, reserved and extended rows, its summary has `Native`, the RAM DOS64 manages, and `Firmware`, the
RAM the firmware keeps (UEFI runtime services and ACPI storage), with Total, Used and Free for each. The largest
executable program is all the free memory, since program blocks need not be physically contiguous; the largest
contiguous free run is shown beside it. `/CLASSIFY` lists the kernel image, the kernel heap, the rest of what the kernel
uses (`System`: page tables, stacks, buffers, video surfaces), the drivers, the resident and the running programs.
`/DEBUG` adds the firmware's memory map, the kernel's figures, the devices under the module that added them, and every
block of program memory with its use. MEM asks the kernel through a new syscall group, `0x0B`, system information, which
the table had kept for input (the keyboard functions are in group `0x01`, and the mouse will have a group of its own):
`DOS64_SYS_MEMORY_INFO` gives the figures, and `DOS64_SYS_MEMORY_MAP`, `DOS64_SYS_FREE_MEMORY`, `DOS64_SYS_MODULE_INFO`
and `DOS64_SYS_MEMORY_BLOCK` give one item of a list by its index, so nothing has to be kept between calls. Once the VDM
and the DPMI host give DOS programs conventional, upper, extended and expanded memory, MEM shows those as MS-DOS's rows,
through new functions of the same group.

### D046: The ports' settings are kept by the kernel

2026-12-16. `MODE COMn` and `MODE LPTn` set the ports up through two system calls, `DOS64_SYS_PORT_GET` and
`DOS64_SYS_PORT_SET`, functions 0x00 and 0x01 of group 0x0E, the ports', instead of a resident part as MS-DOS's MODE had
for `RETRY=`. The kernel keeps each port's speed, data bits, parity, stop bits and retry action and, for a parallel
port, the serial port its output is rerouted to (`MODE LPTn=COMm`), until DOS64 restarts. Values that MODE's command
line leaves out keep their current settings, as in Windows NT's MODE, rather than taking MS-DOS's defaults of even
parity and 7 data bits; new ports start at 9600 baud, 8N1. `RETRY=` applies when a port does not take a byte in time: P
tries until it does or Ctrl-C is pressed, R drops the byte as if it had been sent, and E, B and N fail the write as not
ready. COM1, the kernel log's and debug monitor's port, starts at 115200 baud and may be changed like the others; the
log follows. The ports stay polled until the M11 serial driver. `MODE CON RATE= DELAY=` goes through
`DOS64_SYS_KEYBOARD_TYPEMATIC` (0x0180).

### D047: Keyboard layouts are Unicode records that the kernel builds for the active code page

2026-12-16. DOS64's `KEYBOARD.SYS` (`lib/kbd/keyfile.h`) keeps each layout once, in Unicode, rather than a table of
bytes for each code page as MS-DOS's did: what each key gives normally, with Shift, AltGr and Shift+AltGr, the scan
code it reports when it is another key's (German Y and Z), Caps Lock, and dead keys with their combinations; keyboards
with two alphabets have two layers. It is generated at build time from the FreeDOS layout sources (GPL-2.0-or-later
data; FreeDOS's KEYB itself is not used). `KEYB` finds the record and hands it to the kernel (`DOS64_SYS_KEYB_INSTALL`),
which keeps a copy and builds the layout's bytes for the active code page, again whenever the code page changes, so
`KEYB` does not stay resident and `CHCP` needs nothing from it. Characters a code page lacks give nothing. The kernel
does what MS-DOS's resident KEYB did: dead keys, Ctrl+Alt+F1 for the US layout and Ctrl+Alt+F2 for the installed one,
and, as FreeDOS's KEYB has it, Alt+Left Shift and Alt+Right Shift for the two alphabets.

### D048: Country data and code pages live in the kernel, and NLSFUNC only enables switching

2026-12-16. DOS64's `COUNTRY.SYS` is its own format (`lib/nls/country.h`), generated at build time from a table of
countries (`tools/nls/countries.txt`): one record for each country and code page, with INT 21h AH=38h's 34 bytes and
the upper-case, file name, collating and terminator tables of AX=65xxh, all in that code page. The kernel reads the
record `COUNTRY=` names, from `\DOS64\COUNTRY.SYS` unless the line gives a file, after the rest of `CONFIG.SYS` and
before `INSTALL` lines, and keeps the current country for programs (`DOS64_SYS_NLS_*`, syscall group
`0x0F`). A code page is only taken when the console can show it: 437 has the built-in font; the others need a
font a program prepared (`DOS64_SYS_NLS_PREPARE_FONT`, for `MODE CON CP PREPARE`) or, failing that, one the kernel
finds in a CPI file of `\DOS64`, so `CHCP` works without `DISPLAY.SYS` and `MODE` lines. Changing the code page or the
country reloads the record and switches the console font and the keyboard layout's characters together, which is what
`CHCP` did on MS-DOS. As on MS-DOS, programs may only change them once `NLSFUNC` has run; as the kernel holds all of it,
`NLSFUNC` does not stay resident and only tells the kernel which country file to read.

### D049: XCOPY /Z keeps a restart record beside each partial copy

2026-12-16. Windows NT's XCOPY /Z keeps how far a copy got with the copy itself; DOS64's file systems have nowhere to
put that, so XCOPY /Z writes the copy in place and keeps a hidden restart record beside it, named after the copy with
`.$XZ` added (`BIG.BIN.$XZ`). The record (`lib/copy`, `copy_restart`) holds the source's absolute path, size and last
change and the number of bytes of the copy known to be on the disk, with a checksum. A file's directory entry, with its
size, is only written when the file is closed, so every 4 MiB XCOPY closes and reopens the copy, flushes the drive,
then rewrites the record in place and flushes again: the record never counts bytes that are not on the disk, and a
power cut leaves the old record, the new one or a torn one that the checksum rejects. Ctrl-C, which XCOPY otherwise
only obeys between files, stops a /Z copy at once, and a read or write error also keeps the partial copy and its
record. Run again with /Z, XCOPY resumes a copy whose record matches the source and whose size is at least what the
record says, from that byte, without asking to overwrite it and whatever its date (/D); anything else starts the copy
again. A finished copy loses its record, including one left by an earlier /Z that a copy without /Z replaced. Clusters
written after the last record of a copy cut off by a power cut are lost clusters, for SCANDISK.

### D050: MODE CON CP selects code pages as CHCP does, without NLSFUNC

2026-12-16. DOS64 has one code page for the console, the keyboard and the country data together (D048), so `MODE CON
CP SELECT` makes a code page active through `DOS64_SYS_NLS_SET_CODEPAGE`, as `CHCP` does, rather than changing the
display alone as MS-DOS's did. Since MS-DOS's MODE needed no NLSFUNC and `AUTOEXEC.BAT` files select code pages with
it, MODE passes `DOS64_NLS_SELECT_DEVICE`, with which the call does not need NLSFUNC; it still needs the current
country to have data for the code page, where MS-DOS's would have switched the display anyway. `PREPARE` gives the
kernel a CPI file's 16 and 8-line fonts (`DOS64_SYS_NLS_PREPARE_FONT`) after checking that the file has every code
page asked for. The built-in font is the hardware code page, 437, and every other font the kernel holds, prepared or
loaded from `\DOS64` for `CHCP`, is a prepared one. `REFRESH` has nothing to restore, as the kernel draws the console
from the font it keeps; it only checks that the active code page has one. Printers have no code pages.

### D051: Code pages beyond MS-DOS's, and double-byte code pages without a console for them yet

2026-12-16. lib/nls knows the code pages of the FreeDOS keyboard layouts and CPIDOS fonts that published mappings
cover: 775, 808, 848, 849, 853, 859, 864, 872, 1125 and 1131 besides MS-DOS's set. `tools/nls/codepages.py` takes each
from Python's codecs, or from the mappings imported in `third_party/codepages` (ICU's, Unicode License v3, and GNU
libiconv's code page 853, LGPL-2.1-or-later) when Python lacks it, and all the generators of `tools/nls` share it.
Bytes 0x00-0x7F stay ASCII in every code page, 864 included.

- **FreeDOS's own code pages:** the 30000 series, 899, 58152, 58210, 58335, 59234, 59829, 60258, 60853 and 62306, by
  Henrique Peron, and the other code pages of CPIDOS's fonts that Python lacks (113, 667, 668, 770 to 778, 790, 851,
  867, 895, 991, 1116 to 1119, 3012, 3021, 3845, 3846 and 3848) have no mapping from IBM, Microsoft or Unicode.
  DOSBox Staging wrote one from the fonts and published references (GPL-2.0-or-later, imported in
  `third_party/codepages/dosbox-staging`), which `codepages.py` reads. It was checked against the fonts, since the
  console shows those: the code pages with published mappings give each glyph of their fonts its characters, and
  each byte of a FreeDOS code page is confirmed when its glyph is its character's, in conflict when it is another's,
  or unverified when no other code page has its glyph; those glyphs, 789 different ones, were drawn beside their
  characters and compared by eye (`tools/nls/check_codepages.py` repeats the check). Where the font shows another
  character, the font wins (`FONT_FIXES`: the Baltic 773, 774 and 1118 have 775's symbols where the table has box
  drawing, 30002's and 30039's last bytes are shifted, and so on), except for letters of another script drawn alike
  (Cyrillic Ө and Greek Θ, Cherokee and Latin letters), which keep the table's. Code page 60853's capitals are
  Mtavruli (U+1C90 on), the Mkhedruli letters' capitals the font draws, not the old Asomtavruli letters the table
  names. Letters Unicode has no character for (vowels with a tone and an underline in 30003, 30005, 30029 and 30030,
  Cyrillic letters with a macron in 30016, the accented Lithuanian of 777 and 778, 267 bytes in all) are given the
  letter without their marks by DOSBox Staging; DOS64 leaves them undefined, so that every character has one byte
  and text converts back to its bytes, and the layouts cannot type them (D059 makes them a letter and its marks).
  Code page 60258's font has Azeri's dotted capital I on 49h and the I at F2h, which DOS64, keeping 49h ASCII, gives
  the dotted capital I; the kernel swaps the two glyphs when it loads the font. FreeDOS's Azeri layout, made for the
  font's order, therefore types I with Shift and the I key and the dotted capital I with Shift and the dotless i's
  key, the other way round from an Azeri keyboard, as a layout's record cannot give Shift+I the dotted I in 60258 and
  the plain one in 58210 (D059 swaps them when the layout is built). The private code points DOSBox Staging gives the
  Polish zloty sign and a few Cyrillic letters Unicode lacks are kept. Code page 856 comes from Python. All the
  FreeDOS layouts but LT 210, whose file has a mistake, are in `KEYBOARD.SYS` now, with these code pages' fonts in
  `\DOS64`; FreeDOS's own versions of 852, 853, 856, 857 and 869, whose fonts add the euro sign, are still read with
  the standard tables (D059 follows their fonts).

- **Double-byte code pages:** 932, 936, 949 and 950 are in `nls_codepages[]` like the others, with their lead byte
  ranges (`nls_codepage.lead_bytes`, a field added at the end so that existing code keeps working: their single bytes
  convert as before, and a lead byte alone is U+FFFD). Their characters of two bytes, about 62,000, would add 400 KiB
  to the kernel and to every program that links lib/nls, so they live in a file, `\DOS64\DBCS.SYS` (`nls_dbcs`),
  generated at build time from Python's `cp932`, `gbk`, `cp949` and `cp950` codecs, which follow the mappings
  Microsoft published through Unicode: a table to Unicode for each lead byte and a sorted one from Unicode. Programs
  that need them read the file; `nls_codepage_decode` and `nls_codepage_encode` convert text one character at a time,
  in any code page, given the code page and, for double-byte ones, its `nls_dbcs`.
- **Country data and the console:** Japan, Korea, China and Taiwan have their double-byte code page in `COUNTRY.SYS`,
  after 437 and 850, and since format version 2 every record carries its code page's DBCS lead byte table, which
  `DOS64_SYS_NLS_DBCS` (0x0F20) gives as INT 21h AX=6507h did. The console's fonts have 256 glyphs of 8 pixels, and
  CPIDOS has no double-byte fonts, so the kernel does not make a double-byte code page active: `CHCP 932` fails as
  for a code page without a font, rather than showing lead bytes as box drawing. Showing them needs a font of
  characters two cells wide (16x16, from a bitmap font whose license allows it) and a console that keeps the two
  bytes of a character together, which is a task of its own; the keyboard layout JP waits for it as well.
- **Shift planes, strings and the decimal key in KEYBOARD.SYS:** format version 2 keeps, after a layout's dead keys,
  what the FreeDOS `.KEY` files give beyond four characters a key: every shift plane of their `[PLANES]` section with
  its conditions (shift states that must be on or off, and the layout's eight user flags, of which Kana Lock is the
  eighth), what each key gives in each, the strings keys type (`[STRINGS]`, such as the Arabic letters that need their
  tail fragment) and the keypad's decimal character (`DecimalChar=`). The kernel tries the planes in order, as
  FreeDOS's KEYB does, when Ctrl, Alt, a lock key a plane mentions or a user flag is on: so Caps Lock gives Swiss German
  its capital umlauts, the right Ctrl key is a shift for the Canadian multilingual layout's fourth characters, and Ctrl
  planes give the control characters of keys the US rules do not know. A key a plane leaves alone, and a shift state
  no plane matches, follow the BIOS's rules as before. Of the commands, DOS64 does nothing, the decimal character,
  strings and the user flags; switching submappings (`!120` and up) is left to Alt with a Shift key, as before, and the
  power, interrupt and beep commands are ignored. (Submappings, keys beyond F12 and release lines: D055.)

### D052: Short names are bytes, read and written in the active code page

2026-12-16. As on MS-DOS, and as Windows does with the OEM code page, a short name is the 11 bytes on disk, and the
active code page only says which characters they are. The kernel mounts every volume in the active code page and,
when `CHCP` or `COUNTRY` changes it, gives the new one to every mounted volume (`fs_set_codepage`): nothing on disk
changes, and the same bytes now read as other characters, so a name made in 850 as `SØ.TXT` reads `S¥.TXT` in 437 and
is found by those characters. Names are not converted between code pages, because DOS programs keep paths as bytes
(in their files, batch files and settings) and must still find them after `CHCP`; and no name can change on disk
without the user asking. New short names, aliases of long names (Windows' rule: characters the code page lacks become
`_`) and FAT labels are made in the active code page. A name typed as an 8.3 name also finds the entry whose short
name has its bytes once upper-cased with the code page's own table, as DOS matched names; a long name that is the
same as another entry's short name wins over it, which matters once a code page change makes them read alike. The
current directories and SUBST drives' directories, which the kernel keeps as text, are written anew
(`fs_walk_recode`): a name that still finds the same entry stays, and one that found it by its short name takes the
characters its bytes have now. Labels and names are not cached as text: FAT and ISO9660 keep their labels' bytes.
exFAT's short name files (D016) hold bytes in the same way, so a file written in another code page is kept as it is;
SCANDISK expects an entry's own name as its short name only when the name is ASCII, since the short name of an
accented name depends on the code page it was made in. CHKDSK, SCANDISK and FORMAT read and write names and labels
in the active code page, and COMMAND compares names without regard to case in any script lib/nls folds. A code page
lib/nls has no table for leaves short names in 437; double-byte code pages are left for their own task.

### D053: The kernel's CON converts between native programs' UTF-8 and the console's code page

2026-12-16. The screen's cells and the keyboard's key words hold bytes of the active code page, as on DOS, while
native programs and DOS64's interfaces use UTF-8. The conversion is done once, in the kernel's CON device, rather
than in the SDK's stdio, so that every way of reaching the console (stdio, `write`, `DOS64_SYS_CONSOLE_*`, a handle to
`CON` opened by name) and every language behaves the same, and the code page needs no copy in each program. Each
process has a console encoding, UTF-8 when it starts; `DOS64_SYS_CONSOLE_ENCODING` (0x0190) switches its own to the
code page's bytes, which lib/tui does while a screen is open and the DPMI host and the VDM will do for DOS programs.
Output keeps a sequence cut short by the end of a write until the next write, until the program waits for a key, or
until another program runs; then it is shown as code page bytes. Any byte that does not start a valid UTF-8 sequence
is taken as a code page byte, as the text filters do (D043), so code page text from DOS programs and old files shows
as before. A character the code page lacks gets one cell: the font's glyph for bytes 01h-1Fh and 7Fh if it is one of
those, else the nearest character the code page has, else `?`; combining marks and zero-width characters get none.
Input is given as UTF-8 a byte at a time, so a program that reads keys one by one never mistakes part of a character
for ASCII; line input is edited in the code page and handed over as UTF-8. Redirected output is left as the program
wrote it, UTF-8 for native programs: converting it would lose every character the code page lacks and make a file's
contents depend on `CHCP`, while DOS64's TYPE, MORE, FIND, SORT, FC and EDIT read UTF-8 and code page text alike.

### D054: DEBUG runs the program it debugs nested below its own syscall

2026-12-16. DEBUG loads a program with `DOS64_SYS_DEBUG_LOAD`, which does what EXEC does up to running it: the
program and its DLLs are loaded and started, and it waits at its entry. `DOS64_SYS_DEBUG_RUN` runs it from the
registers DEBUG gives, below DEBUG's syscall, as a child runs below EXEC; every exception it raises (an INT 3, a
single step with TF, a fault) goes to a trap hook instead of ending it, which keeps its registers and vector
registers and leaves to DEBUG as a program that ends would, without ending it. The next run enters it again with
every register as it was, through an entry that loads them all. When it ends, it is finished as EXEC finishes a
program. INT 3 and INTO have DPL 3 gates, so that programs raise them rather than a general protection fault. Memory
is shared by every program (D012), so `DOS64_SYS_DEBUG_READ` and `DEBUG_WRITE` reach it through the direct map after
checking that ring 3 may read the page, which lets breakpoints go into read-only code. Without a file, DEBUG loads a
program of nothing but a stack and runs the code it has in a 64 KiB work area of its own, allocated executable, which
plays the part of DEBUG's segment: addresses below 10000h are offsets in it. Ctrl-C ends the debugged program, as it
would end it outside DEBUG.

### D055: Keyboard layouts keep keys beyond F12, each character's scan code, releases and their layers' switches

2026-12-16. `KEYBOARD.SYS` format version 3 (`lib/kbd/keyfile.h`) describes every key code up to 7Fh rather than up
to F12, for the Japanese keyboard's Hiragana/Katakana (70h), Henkan (79h), Muhenkan (7Bh), Ro (73h) and Yen (7Dh)
keys and the Brazilian ABNT keyboard's slash (73h) and keypad separator (7Eh), which the PS/2 driver now decodes.
FreeDOS's `.KEY` files give those keys, and others, a scan code for each character rather than one for the key: the
Japanese layout's Henkan key gives DOS/V's key codes A7h to AAh, a scan code with character 0, with Shift, Ctrl and
Alt. So each of a key's four characters and each value of a shift plane keeps its own scan code, and a character 0
with a scan code gives that scan code alone, where a character 0 without one still gives nothing.

- **Lock keys:** a layout may give a lock key something of its own in some shift states, and then the key gives that
  rather than toggling its lock: on the Japanese layout, Caps Lock without Shift is the Eisu key (B3h), and Shift
  with it is Caps Lock. FreeDOS's commands for the BIOS's shifts and locks (80 to 99) are not kept: a layout cannot
  make another key a lock.
- **Releases:** the `.KEY` files' release lines (`R58S`) are kept for each layer, with a value for the normal and
  Shift planes and each shift plane, and the kernel does what they say when the key comes up: a character, or a
  command. The Japanese layout turns Kana Lock off when the Eisu key is released with Kana Lock on, and Colemak types
  Backspace when Caps Lock is released.
- **Submapping switches:** FreeDOS's commands 120 to 139 choose a submapping by its place in the `[SUBMAPPINGS]`
  section, while DOS64 merges the submappings of a code page into layers (D047). The generator turns each command
  into the layer its submapping became, its place among the submappings of its code page, so a file's commands mean
  the same in every code page of the layout, and the kernel carries them out on modifier keys too, with the
  modifiers held before the key: Alt with a Shift key in nearly every layout, and with the left Ctrl key for Latvian
  455's third alphabet in code page 3012. A layout may have four layers. A command for a submapping of another code
  page chooses the layer of the same place, as DOS64 does not change the code page for a key; layouts with two
  layers and no commands keep Alt+Left Shift and Alt+Right Shift.

The Japanese layout's Kana Lock (user flag 8) is turned on with Alt+Hiragana and off with Alt+Hiragana again or the
Eisu key; its kana planes give code page 932's half-width katakana (A1h-DFh), as DOS/V's KEYB JP did, which the
console shows since D056 and native programs read as their UTF-8 (U+FF61-U+FF9F); in other code pages Kana Lock gives
the key codes and the ASCII characters of the kana planes only. The other commands (interrupts, power, beeps,
Alt+keypad digits, enabling other layouts) are still ignored, as is the ambiguity of set 1's 0xFC, which is taken as
a keyboard error rather than a key's release.

### D056: Double-byte code pages are shown two cells a character, with Unifont's glyphs in DBCSFONT.SYS

2026-12-16. The screen's cells keep holding code page bytes, as DOS/V's text screen did: in code pages 932, 936, 949
and 950 a lead byte and the trail byte (0x40 or more) after it in the same row are one character, which the screen
finds by reading each row from the left when it draws, and draws as a 16x16 glyph across the two cells, each half in
its own cell's colours (two lines at a time in 43 and 50-line modes). Nothing else about the screen changes, so the
video syscalls, programs that map the cells and the VDM see bytes as before. The teletype keeps the two bytes of a
character in one row: one that would start in the last column leaves it blank and goes to the next line, and writing
over half of one blanks the other half, as Windows' console does; scrolling moves whole rows.

- **Glyphs:** GNU Unifont (18.0.02) is the only bitmap font with 16x16 glyphs for every character of the four code
  pages whose license allows DOS64 to use it: GPL-2.0-or-later with the font embedding exception, or OFL-1.1. Only the
  glyphs of the four code pages' characters are imported (`third_party/unifont`), with unifont_jp's Japanese forms
  of the ideographs for code page 932. Like the pairs (D051) they are too large to build in, about 41,000 glyphs and
  1.3 MiB, so `tools/nls/gen_dbcs_font.py` makes `\DOS64\DBCSFONT.SYS` (`lib/nls/font.h`): for each code page the
  8x16 glyphs of its single bytes from 0x80 (code page 932's half-width katakana) and a table of 16x16 glyphs by
  Unicode character, which the Chinese and Korean code pages share. The kernel reads it and `DBCS.SYS` the first time
  a double-byte code page is selected, and keeps them; the screen finds a pair's glyph through its character. Bytes
  0x00-0x7F keep code page 437's glyphs. `CHCP` and `MODE CON CP SELECT` take the four code pages when both files are
  there, and fail as for a code page without a font otherwise.
- **Pairs for every part of the kernel:** `nls_dbcs_register` makes a code page's pairs the ones lib/nls uses when it
  is given none, so lib/fs and CON convert pairs without carrying them; the kernel registers those of `DBCS.SYS`.
  Programs that link lib/fs (CHKDSK, SCANDISK, FORMAT, SYS) read the volumes themselves, so in a double-byte code
  page they read the `DBCS.SYS` beside them and register its pairs for that code page (`nls_dbcs_load_beside`, in
  `lib/nls/src/dbcsfile.c`, which needs a C library and so is not in the kernel's lib/nls).
- **CON (D053):** UTF-8 a double-byte code page has as a pair is shown as the pair, except box drawing characters,
  which keep one cell as programs count them as one (as ASCII lines when the code page has no single byte for them).
  As pairs of code page text very often read as UTF-8 one sequence at a time, in a double-byte code page a write is
  taken as UTF-8 only when all of it is, but for a sequence cut short at its end, and as code page text otherwise, as
  the text filters decide for whole files (D043); a lead byte at the end of a write waits for its trail byte. Typed
  pairs reach programs as their UTF-8, and line input edits a pair as one character.
- **Short names (D052):** a pair goes into a short name, an alias, a pattern or a label whole or not at all, and its
  trail byte, which may be a lowercase letter or a backslash, is neither upper-cased nor refused; an alias's tail never
  cuts one in half. A first byte 0xE5, a lead byte in all four code pages, is stored as 0x05, as DOS did. Each part of
  an 8.3 name is decoded on its own.
- **Programs:** COMMAND's line editor and DIR count East Asian wide characters as two cells while the code page is a
  double-byte one. lib/tui's screens draw code page 437's lines, shades and blocks in ASCII there, as those bytes are
  katakana or lead bytes; in every other code page each of code page 437's characters that lib/tui and its programs draw
  is the code page's own byte for it, or the nearest the console would show, or ASCII (`*` for the check mark). lib/tui
  writes a pair's two cells at once, and like the teletype blanks the other half of a character it writes over half of,
  which a window's frame or a menu does at its edges; putting back what was under the window brings those halves back.
  Its fields take a pair whole for Backspace and never show half of one.
- **EDIT:** EDIT reads `DBCS.SYS` beside `EDIT.EXE` and registers the pairs of the active code page, as the kernel's
  copy is not reachable from programs. Files in a double-byte code page are read and written with their pairs, a
  character each in the UTF-8 lines; Save As and Settings name the code page. A character the code page has as a pair
  takes two cells, in its columns, the cursor and the status bar, and one the horizontal scroll or the window's edge
  would cut shows as blanks. A lead byte typed waits for the trail byte that CON gives after it, and the two are one
  character typed. File names, which are UTF-8, are shown in the code page in titles, menus, messages and the file
  dialogs, whose name field is code page text turned back into UTF-8 when it is changed.

### D057: COMMAND reads each line as UTF-8, or in the code page where it is not UTF-8, and writes UTF-8

2026-12-16. COMMAND.COM keeps its lines in UTF-8, as the names it gives the kernel are (D052, D053), while batch files
and the other text it reads may have been written by DOS programs and editors in a code page's bytes. Each line it
reads is taken as it is when it is valid UTF-8 and otherwise as bytes of the code page active when it is read
(`shell_line_to_utf8`): batch files (`.BAT` and `.BTM`, AUTOEXEC.BAT, COMSTART and COMEXIT), its own command line
(from EXEC, or CONFIG.SYS's `SHELL` line) and the environment it starts with (CONFIG.SYS's `SET` lines), redirected
input (`COMMAND < file`, `INPUT`), `COMMAND.INI`, and the files of `ALIAS /R`, `FUNCTION /R`, `SET /R`, `HISTORY /R`,
`DESCRIPT.ION` and the `@file` lists of names, `FOR`'s and `DO`'s lines and the functions `@LINE`, `@LINES`,
`@SELECT` and `@INIREAD`. So `TYPE café.txt` in a batch file saved in code page 850 finds `café.txt`, and a short name
written in the code page's bytes finds the same entry after `CHCP`, as the kernel reads it in the new one (D052). The
choice is made for each line rather than for each byte, as the text filters do (D043): a line with one byte that is
not UTF-8 is all code page, so that code page text whose bytes happen to make a UTF-8 character (`├®`, C3h A9h in 850)
is still read as what it is, and a file may mix lines of both. A batch file is read line by line as it runs, so lines
after a `CHCP` in it are read in the new code page; a label is found by its characters, whatever its line was written
in. What COMMAND writes is UTF-8, as every native program's redirected output is (D053): `ECHO` and `TEXT` to a file,
`LOG` and the history log, `HISTORY` and `ALIAS` saved with `>`, and `DESCRIPT.ION` files, which are written again
whole in UTF-8 when a description changes. Bytes copied as they are stay as they were: `COPY`, `TEE`, `Y` and `TYPE`
do not convert what they move, nor does `@INIWRITE` the lines of the file it does not change. Text that COMMAND shows
or searches rather than runs (`TYPE`, `LIST`, `FFIND`, the file handle functions) is not converted either. The kernel's
own uses of CONFIG.SYS read its lines in the same way (D062).

### D058: The loader builds in code page 437's table alone

2026-12-16. The loader links lib/fs, and through it lib/nls, to read its volume, which it does in code page 437 only
(`boot/src/volume.c`). With the 99 code pages lib/nls has (D051, D055) the loader and the kernel no longer fitted
together on the 1.44 MB floppy image. `tools/nls/gen_codepages.py` puts each code page's tables in
`codepages.c` behind `NLS_HAS(number)`, true for every code page unless `NLS_ONLY_CODEPAGE` names one, and the table
count is the array's size. The loader compiles `codepages.c` again with `NLS_ONLY_CODEPAGE` 437 (`boot/src/codepage.c`):
as that object defines `nls_codepages` and `nls_codepage_count`, the only symbols lib/nls's `codepages.c` has, the
linker never takes that object from the library. The loader is 53 KB smaller, and the floppy has about 52 KB free.

### D059: A byte of a code page may stand for a letter and its combining marks

2026-12-16. FreeDOS's own code pages have 274 letters with marks that Unicode has no character for: 777 and 778's
accented Lithuanian, the vowels with tones and an underline of 30003, 30005, 30029 and 30030, 30016's Cyrillic letters
with a macron, the African 30022 to 30027 and others. D051 left them undefined; each of those bytes now stands for a
letter and its combining marks, which DOSBox Staging's mapping gives and which were checked glyph by glyph against the
fonts (`tools/nls/check_codepages.py` counts them apart). `nls_codepage.sequences` lists them, the byte, its count of
characters and the characters, in NFC and then in NFD when that differs, about 4 KB for all code pages; `to_unicode`
keeps U+FFFD for them, so `nls_byte_to_unicode` and the code that takes one character a byte (sorting, the text
filters) are unchanged.

- **To Unicode:** `nls_byte_to_characters` gives the NFC, at most `NLS_SEQUENCE_MAX` (4) characters and 6 bytes of
  UTF-8, which `nls_codepage_to_utf8`, short names (`FS_SHORT_UTF8`, and `dos64_find_data.short_name`, now 78 bytes),
  CON's typed keys and line input, COMMAND's lines in the code page (D057) and EDIT's files read.
- **From Unicode:** `nls_characters_to_byte` takes the longest letter with marks, in NFC or NFD, that a byte stands
  for, or the first character's byte; `nls_codepage_encode_utf8` does it for UTF-8 text, for short names, aliases,
  patterns, labels and EDIT's code page files. Other forms of the same letter (marks in another order, precomposed
  letters written decomposed when no sequence has them) still take the letter's byte, and their marks none.
- **The console:** CON shows a letter and the marks after it as their byte. A letter that may begin one, at the end of
  a write, waits for the next write with its marks, as a cut UTF-8 sequence does (D053), and is shown when another
  write comes, when the program waits for a key or when another program runs (`nls_console_flush` now converts it).
- **Upper case:** a sequence's upper case is its letter's with the same marks; `nls_unicode_upper` now folds the
  Latin Extended-B, Latin Extended Additional, African and IPA letters these code pages have, so that `ɛ̆.txt` finds
  `Ɛ̆.TXT`.
- **Keyboard layouts:** a key or dead key whose byte stands for a sequence is kept in `KEYBOARD.SYS` as a string of its
  characters, which lib/kbd turns back into the byte; `KBD_STRINGS_MAX` is 64, for LT's 777 and 778 submappings.

Where the font shows another letter than the mapping, the font wins as in D051: 30016's Mansi vowels with a macron
are Cyrillic letters and a macron rather than the Latin letters, 30019's iotified E has its dot, 30030's F7h is z
with a breve (the mapping's comment says so; its code says e with acute), and 30006's C5h is A with breve without the
mapping's dot. 58335's 97h, a second u with grave, stays undefined. No byte is a letter without any decomposition.

The glyphs the font cannot tell apart were decided from FreeDOS's own files. 30027's breve-like marks on u, open e and
open o are breves: FreeDOS's Beninese layout (`BN.KEY`, documented in `ENHANCED.TXT`) types F4h, F6h, E7h, E8h, FCh
and FDh with its breve dead key, with the other vowels' breves, so they are ŭ, Ŭ and open e and o with a breve, where
the mapping has carons and an open o. CPIDOS's history says 777 and 778's C2h was redrawn as the reversed open e, which
both keep; their CBh is the small theta of the IPA these code pages carry, as the mapping has; and 30012's CFh is the
Ukrainian I, the "latin-like i/I" of the RX layout's documentation (`RUSSIA.TXT`), as the mapping has.

FreeDOS's fonts of IBM's code pages, which are those DOS64 loads (852 from `EGA.CPI`, the others from their only
file), differ from IBM's tables, and lib/nls now follows them: the euro sign at 852's AAh (IBM's not sign), 856's ADh,
857's D5h and 869's 87h; 853's euro, cent, yen, lira and spesmilo signs, plus-minus sign and middle dot; 856's new
shekel sign at 9Fh; and 1125's division and plus-minus signs at FAh and FBh (IBM's middle dot and square root).

Code page 60258's font has Azeri's dotted capital I at 49h and the I at F2h, which the kernel swaps (D051). FreeDOS's
layouts that list 60258 type the font's bytes, so lib/kbd swaps 49h and F2h in what they type in 60258
(`nls_codepage_moved_ascii`): AZ types the dotted capital I with Shift and the I key and the I with Shift and the
dotless i's key, as an Azeri keyboard does, and is unchanged in 58210. COUNTRY.SYS gives Lithuania 777 and 778 and has
Benin (229, code page 30027), so that `MODE CON CP SELECT` and `CHCP` reach them.

### D060: Input methods are a TSR, FEP, with their logic in apps/fep and their dictionaries in \DOS64

2026-12-16. DOS/V typed Japanese through a front-end processor loaded from `CONFIG.SYS` (IBM's `$IAS.SYS`, Microsoft's
MS-KANJI API drivers, ATOK, VJE), and the Korean and Chinese DOSes had resident input methods of their own. DOS64's is
`FEP.EXE` in `\DOS64`, a TSR (`INSTALL=` or `AUTOEXEC.BAT`), rather than a driver or part of the kernel: TSRs already
get every key before programs through `DOS64_HOOK_KEYBOARD`, run in ring 3 where the dictionaries can be read with the
C library, and leave the kernel, which the floppy must hold (D058), nearly as it was. FreeDOS has no such program.

- **The kernel:** three syscalls of group 0x01. `DOS64_SYS_KEYBOARD_INSERT` (0x01B0) puts key words after the key the
  hooks are deciding about and before those they have not seen, without passing them to the hooks, so the characters
  a method makes take the place of the keys it swallowed even when more keys are waiting; `KEYBOARD_STUFF` would put
  them after those. `DOS64_SYS_KEYBOARD_KEY_SHIFTS` (0x01B1) gives the shift state each key was typed with, which the
  type-ahead buffer now keeps, as the BIOS's key words do not tell Ctrl+Space or Shift+Space from Space and a hook may
  run after the keys are released. `DOS64_SYS_CONSOLE_OVERLAY` (0x01B2) shows up to two runs of cells over the screen
  without changing its cells, which programs keep writing: the composition at the cursor and the status row. Pairs
  reach programs as two key words, a lead and a trail byte, as from DOS/V's front-end processors, which CON reads as
  one character (D056).
- **apps/fep** holds what each key does, tested on the host with the real dictionaries; `FEP` only passes it the keys
  and the code page, gives the program its characters in the code page's bytes (with `DBCS.SYS`'s pairs) and draws.
  `FEP` follows the active code page, so `CHCP` changes the method: Japanese in 932, Korean in 949, pinyin in 936,
  zhuyin in 950 (`FEP /P`: pinyin). A candidate the code page cannot show is left out.
- **Keys:** as the systems they come from. Japanese, as DOS/V and MS-IME: Alt+半角/全角 (the Kanji key, Alt+` on
  other keyboards) and 半角/全角 turn it on and off, and ひらがな turns it on, Shift with it in katakana; romaji, or
  Kana Lock's half-width kana, are typed as hiragana, Space or 変換 converts, the third press opening the candidate
  list, Left and Right move between segments and Shift with them resize one, F6, F7, F8 and 無変換 give hiragana,
  katakana and half-width katakana, Enter takes the conversion and Esc goes back to the kana. Korean, as the Hangul
  DOSes: Shift+Space switches between Hangul and English (PS/2 has no 한/영 key code), the two-set keyboard composes
  syllables, which go to the program as each is finished, and F9 offers the hanja of the one being composed. Chinese,
  as Chinese DOS and Windows: Ctrl+Space; pinyin a syllable at a time, chosen with 1 to 9 or Space, - and = (or Page
  Up and Down) for the other candidates; zhuyin on the Dai-Chien keyboard, Space, 6, 3, 4 and 7 ending a syllable
  with its tone.
- **On screen:** what is composed is shown at the cursor in reverse colours, the segment being converted highlighted;
  while a method is on the bottom row shows it at its right end (`[かな]`, `[한글]`, `[拼音]`, `[注音]`), and the
  whole row the candidates, nine at a time, while a list is open. DOS/V reserved its bottom row for the front-end
  processor; DOS64's overlay leaves the screen its rows and covers that corner only while a method is on.
- **Dictionaries:** `tools/nls/gen_ime.py` makes them at build time (`apps/fep/dict.h`): `FEPJA.DIC` from
  SKK-JISYO.ML (GPL-2.0-or-later, 48,000 readings, `third_party/skk-jisyo`), the words of each in SKK's order,
  `FEPKO.DIC` with the hanja of code page 949 by kHangul, and `FEPZH.DIC` with the characters of 936 and 950 by
  toneless pinyin, each with its tone, the most used first by the Xiandai Hanyu Pinlu Cidian's counts (kHanyuPinlu,
  which traditional characters take from their simplified forms, after them), then Hong Kong's grades and the first
  levels of GB 2312 and Big5, from Unihan (Unicode License v3, `third_party/unihan`). Japanese is converted in
  segments: the fewest readings the dictionary has, with okurigana (SKK's okuri-ari readings, the stem and the
  okurigana's first romaji letter), a single kana first as itself, as it is most often a particle. Chinese has no
  dictionary of words, so it is typed a character at a time, as with the full-pinyin methods of Chinese DOS. Nothing
  is learnt from what is chosen.

### D062: CONFIG.SYS is read in the code page of the COUNTRY line that applies, which is selected first

2026-12-16. The kernel reads CONFIG.SYS's lines as COMMAND reads its own (D057): a line that is valid UTF-8 is kept,
and any other line is all bytes of a code page, its pairs included in a double-byte one (`config_to_utf8`). The code
page is the one the COUNTRY line chooses, which is only known once the lines are read, and with a menu once an item
is chosen. So the text is read twice, in two steps. First the lines that apply whatever the item (those before any
block and in `[COMMON]`) are searched for the COUNTRY line (`config_country`), its words and digits being ASCII in
any code page; the menu's texts are read in its code page, or 437 without one. Once the item is chosen, the COUNTRY
line that applies to it is found the same way, and the text read anew in its code page when that differs. A COUNTRY
line without a code page reads in its country's own, from the country file.

That country is selected before any line is carried out, rather than after the whole file, as MS-DOS carried out
COUNTRY in its first pass, before loading drivers: short names are read in the active code page (D052), so a
`DEVICE` path whose directory was named in code page 850 (`DRVØ`, 9Dh) is found only once 850 is active, wherever the
COUNTRY line is in the file. The kernel's own text from CONFIG.SYS (`ECHO`, the `[Y,N]?` prompts, errors and the
menu) is shown from UTF-8 in that code page, and `SET` values, `SHELL` and `INSTALL` lines reach programs as UTF-8.
When the COUNTRY line is to be confirmed (F8, or `?`), or its country file is not there yet (on a drive a `DEVICE`
line adds), or the walk carries out another COUNTRY line (only reachable through `SWITCH`, which the search does not
follow), it is selected after the walk as before, and the lines before it find names in code page 437.

### D063: The floppy image takes the loader and the kernel without their debugging information

2026-12-16. Superseded by D300: there is no floppy image. The debug build's DOS64.SYS and BOOTX64.EFI carry DWARF
sections, more than half of their size, and with the code pages, the double-byte console and the input methods the
floppy image had 17 KB left even after D058. The floppy is there to start the system, not to debug it: its two files are
copies made with `llvm-objcopy --strip-debug` (`cmake/Dos64Images.cmake`), 495 KB and 110 KB, which leaves about 850 KB
free. The disk, exFAT and CD images, from which the kernel is debugged, keep the files as built.

### D064: DEBUG writes AVX-512 in Intel's syntax, and its EVEX table is checked against LLVM

2026-12-16. AVX-512 adds to an instruction what Intel's syntax writes beside its operands: DEBUG writes them as it
writes the rest, in capitals and without blanks, `VADDPS ZMM1{K1}{Z},ZMM2,DWORD PTR [RAX+08]{1TO16}`, the opmask and
zeroing after the destination, a broadcast after its memory operand, and rounding or SAE as an operand of its own
(`{RN-SAE}`, `{SAE}`) after the vector registers, before an immediate or a general register, where LLVM puts it.
Displacements are shown after disp8*N's scaling. The assembler takes the same forms and uses EVEX only when nothing
shorter fits, as an assembler for the encodings people expect would; zeroing with no opmask is shown as `{K0}{Z}`.

The EVEX space has about 400 opcodes in five maps, each with its prefix, W, vector lengths, broadcast element, rounding
and opmask rules. Their forms were surveyed from LLVM's disassembler (libLLVM, called one instruction at a time on
every map, opcode, prefix and W, and the forms of each), turned into DEBUG's notation, reviewed and corrected by hand,
and are kept in `apps/debug/tables.c` like the rest; the decoder is checked against LLVM on those 44,000 forms and on
random encodings, and every decoded form is assembled back. Where LLVM differs from Intel's manuals DEBUG follows the
manuals: EVEX.L'L 11 without rounding is no instruction, EVEX.W is honoured outside 64-bit code, the store forms of
AVX10.2's VMOVD and VMOVW write to ModRM.rm. Xeon Phi's AVX-512ER, PF, 4FMAPS and 4VNNIW are left out, and APX's EVEX
forms of legacy and VEX instructions come with APX.

### D065: DEBUG writes APX's instructions as LLVM does, and reads their encodings as Intel's specification gives them

2026-12-16. APX adds R16 to R31, REX2 for legacy instructions and EVEX forms of them (map 4) with a new data
destination (ND), without flags (NF), and CCMPcc, CTESTcc, CFCMOVcc, SETZUcc, IMULZU, PUSH2 and POP2. DEBUG writes the
new destination as the first operand, `ADD RBX,RDX,RCX`, NF as `{NF}` before the mnemonic, and CCMPcc's and CTESTcc's
default flags as `{DFV=OF,SF}` after it, as LLVM does; the assembler takes the same and uses REX2 or EVEX only when a
register above 15, a new destination, `{NF}` or an instruction of APX's own needs it. Map 4's entries are in the legacy
notation with flags for what ND, NF and the condition do (`apps/debug/apx.c` gives an entry's form for them, for the
decoder and the assembler alike); the EVEX forms of VEX instructions on general and opmask registers are in the EVEX
table, flagged `apx`.

Their forms were surveyed from LLVM's disassembler as AVX-512's were (D064) and checked against it, and REX2's limits
against GNU objdump. Where LLVM is more lenient than Intel's specification DEBUG follows the specification: REX2 takes
no Jcc, moffs MOV, LOOP, relative call or jump, nor MOV to or from CR and DR; map 4 takes F3 and F2 only where they
choose another instruction; a SIB base 101 with mod 00 is no base even with B4; B4 is not a vector register's fifth bit,
and rounding takes no clear P1 bit 2 (AVX10.2's 256-bit rounding, which its final version leaves out). DEBUG shows no
memory value for an address made with R16 to R31, which it does not keep.

### D066: One kernel mouse that every mouse driver feeds, with INT 33h's functions as syscalls

2026-12-16. The kernel has one pointer, kept in `kernel/src/dev/mouse.c` with the state INT 33h programs see
(`kernel/src/dev/mouse_state.c`, unit tested), and mouse drivers only know their hardware: each registers its mouse with
`mouse_register(name, kind, irq, buttons, wheel)` and hands every report to `mouse_report(device, dx, dy, dz, buttons)`,
the movement in mickeys right and down, the wheel's steps towards the user and the buttons down after it, from an
interrupt or from polling. The buttons of several mice are put together and their movements add up, so the PS/2 mouse
and the USB HID mouse can be used at once. Pointers that know where they are, such as USB tablets (and the virtual
machines' pointers LEMU drives), hand theirs to `mouse_report_absolute()`, a position in their own range that puts the
pointer at the same place across the screen. The PS/2 driver (`ps2mouse.c`) resets the mouse on the i8042's auxiliary
port, finds the IntelliMouse wheel and the fifth button with the sample-rate knocks, and finds the start of a packet
again after a lost byte; the keyboard and the mouse share the controller's output buffer, which `i8042_dispatch()`
reads for both.

The syscalls take group `0x0C`'s functions `0x00` to `0x3F`, the rest of the group staying the network's: each
function's low byte is the INT 33h function it does (`DOS64_SYS_MOUSE_SHOW` is `0x0C01` for AX=0001h), so that the VDM
maps INT 33h onto them one for one. Positions are Microsoft's virtual screen coordinates: pixels in graphics modes, 640
across for the 320-pixel ones, and eight a cell in text modes, sixteen across in 40-column ones, rounded to a cell. The
wheel is CuteMouse's extension: a counter returned and cleared with the status and by AX=0005h's button -1, and bit 7
of the event mask. An event handler (AX=000Ch) is a program's function that the kernel calls in ring 3 at the next
safe point, as hooks are (4.6), once for what happened since its last call, with the conditions, buttons, wheel steps,
position and mickeys packed in its arguments; it goes when its program ends, and so does the cursor a program showed
and did not hide. The state is the same for every program, as INT 33h's was; AX=0016h and 0017h save and restore it.

The cursor is drawn by the console over what the screen shows, without changing the cells or pixels, so it stays
right whatever writes or scrolls the screen, programs mapping the cells included. In text modes it is the cell under
it ANDed with the screen mask and XORed with the cursor mask (by default the colours inverted), or the hardware
cursor's scan lines; in the classic graphics modes a 16x16 cursor with its two masks over the surface's pixels, by
default a white arrow with a black edge. Programs drawing on the display itself (the native mode) draw their own.

### D067: NVMe runs one command at a time on one queue pair, through a bounce buffer with a fixed PRP list

2026-12-16. Each NVMe controller gets its admin queue pair and a single I/O queue pair, one page each, and runs one
command at a time, as the system does one thing at a time. Data moves through a physically contiguous bounce buffer as
large as the controller takes in one command (MDTS), at most 256 KiB, as AHCI's does (D013): its PRP list is written
once, so a command only points PRP1 at the buffer and PRP2 at its second page or at the list. Each active namespace
(from the active namespace list, NVMe 1.1) is a disk named `nvme<controller>n<namespace>`, as `nvme0n1`, with 512-byte
to 64 KiB sectors; namespaces with metadata are left out. Partitions, drive letters and the boot drive work as for any
disk: the boot volume is found from the hard drive node of the loader's device path (D039), whatever bus is above it.
At power off and restart the controllers are told to shut down (CC.SHN) after the buffers are written.

Completions are signalled by MSI-X (`pci_enable_msix`, as QEMU's NVMe has no MSI), else MSI, on one vector per
controller from NVMe's range 0x60-0x6F (AHCI has 0x50-0x57, xHCI 0x58-0x5F); without either the driver looks at the
completion queue in a short spin before waiting for the next tick. While a command runs the driver halts with
`sti; hlt` rather than `kernel_wait()`: deferred work, such as the disk buffers' delayed flush, would otherwise run
inside the command and reuse the queue and the bounce buffer.

### D068: Serial ports are interrupt driven and buffered, and COM1 keeps the kernel log

2026-12-16. The 16550 driver (`kernel/src/dev/serial.c`, with its rings and flow control in `kernel/src/dev/uart.c`)
finds COM1 to COM4 at start-up at 3F8h, 2F8h, 3E8h and 2E8h, as the BIOS data area that listed them is not there under
UEFI; ACPI's `PNP0501` devices give a standard port another IRQ, and ports at other addresses the numbers left (their
`_UID` when it is free), then PCI UARTs with I/O registers (class 07h, subclass 00h) take what remains. COM1 is 3F8h's
alone, where the log writes. Ports interrupt on IRQ 4 and IRQ 3, or the IRQ ACPI gives, through the I/O APIC; COM1 and
COM3, and COM2 and COM4, share an edge-triggered line, so the handler serves every port on its IRQ until none has an
interrupt pending, and the timer tick looks at them every 16 ms in case an edge was lost all the same. PCI UARTs are
polled every millisecond, which their 16-byte FIFO bridges at 115200 baud, as their INTx line is not routed.

Each port has a 4 KiB receive ring and a 2 KiB transmit ring. MODE COMn sets, besides speed, framing and `RETRY=`,
Windows NT's `TO=`, `XON=`, `OCTS=`, `ODSR=`, `IDSR=`, `DTR=` and `RTS=` (`RTS=TG` is not supported), kept in
`dos64_port_settings`. XON/XOFF works both ways; with `RTS=HS` or `DTR=HS` the line drops when the receive ring is
three quarters full and rises again at a quarter. A write waits while the port takes bytes; once it has taken nothing
for the timeout, a second unless `TO=` gives seconds, `RETRY=` decides as D046 says. A read waits for its first byte,
for ever unless `TO=` is set, when `RETRY=R` ends it with nothing and the others fail it as not ready; Ctrl-C ends the
wait. `DOS64_SYS_PORT_BREAK` (0x0E40) sends a break, and MODE COMn BREAK uses it. Line status errors and breaks
received are counted and shown by MODE.

The kernel log does not go through the rings: it waits for COM1's transmitter and writes to it, with interrupts off,
first sending what programs had queued for COM1, so log lines and AUX output stay in order and the log works from the
first line to a panic, without flow control. The debug monitor reads COM1 too; it leaves the input to a program that
reads COM1 (CTTY COM1, COPY COM1 file), while it waits and for two seconds after. Lines read from a device, such as
COM2 after CTTY COM2, end at a carriage return without waiting for a line feed, and what is typed is echoed, as DOS's
buffered input did with AUX as the console. COPY and TYPE read devices until Ctrl-Z.

### D069: Floppies are formatted through two IOCTLs that every floppy driver implements

2026-12-16. DOS formatted floppies through INT 13h's format track and IOCTL 440Dh's set device parameters and format
track. DOS64's FORMAT uses two drive IOCTLs (D037) instead: `DOS64_IOCTL_FLOPPY_INFO` (0x0770) gives the drive's type
and capacity, the format of its disk and the geometries it can write, and `DOS64_IOCTL_FORMAT_TRACK` (0x0771) formats
one track of a disk of a given geometry, which the disk takes from then on, and reads it back when asked; a volume is
formatted only by the program that locked it. Behind them are two block operations, `floppy_info` and `format_track`,
which any floppy driver implements: the floppy controller's writes each track's ID fields with FORMAT TRACK, with the
gaps of each format and DMF's interleave, and verifies it with READ DATA; a USB floppy's UFI driver is to list READ
FORMAT CAPACITIES's descriptors as geometries, and format a track with FORMAT UNIT's single-track bit and a format
descriptor, and verify it with VERIFY. The formats, the drives that take them and what FORMAT's `/F`, `/T`, `/N`, `/1`,
`/4` and `/8` mean are kept in `lib/floppy`, which FORMAT and the controller's driver share. FORMAT checks a disk that
has the format already instead of formatting it, as MS-DOS 6 did, unless `/U` asks; `fs_fat_mark_bad` marks the
clusters of sectors that do not read.

The controller's driver finds a disk's format by trying the data rates the drive takes on the first sector, then the
largest sector count that reads on track 0, and the second head; other rates follow, as QEMU records its 1.2M drive's
double-density disks at 250 kbit/s, and a drive that refuses to step past 40 cylinders reaches a 360K disk's without
double stepping. Its waits halt between interrupts without running deferred work, which could come back to it in the
middle of a command.

As in DOS, a single floppy drive is both A: and B:. Going from one letter to the other asks for the other letter's
diskette, after the cache's writes for the one taken out reach it; a program that locks the volume, as FORMAT does,
asks for the diskette itself, as with IOCTL 440Fh. Each letter keeps its volume: a diskette is known by its boot
sector's BPB and serial number, as DOS 4 knew it, so one taken out and put back keeps its volume and its open files,
and a file is copied from A: to B: on one drive. Files of a diskette look at the drive before each use, and one changed
for another disk gives the invalid disk change error.

USB floppy drives (the UFI command set, over the Control/Bulk/Interrupt or Bulk-Only transport) answer the same two
operations in the USB storage driver: what the drive formats comes from READ FORMAT CAPACITIES, its largest capacity
taken as the drive's own (a drive that does not know the command can format what it has), with `drive_type` 0; a track
is formatted with UFI's single-track FORMAT UNIT, whose format descriptor gives the whole disk's size, and verified
with VERIFY. They are floppies to the drive table, taking A: or B: when one is free, even when plugged in later.

### D070: An AML interpreter of our own, evaluating as it parses, that answers _OSI as Windows

2026-12-16. `kernel/src/acpi/aml` is written from the ACPI specification rather than taken from ACPICA, to keep DOS64's
code its own and small. It evaluates AML by recursive descent over the bytes, with no parse tree: a method call parses
as many arguments as the method declares, so code at a table's top level can only call methods defined before it, which
is how firmware is written. Integers are shared and never changed; strings, buffers and packages are copied when stored
into a local variable, and shared otherwise, so that `Index()` and buffer fields change the object they name. An unknown
opcode or a failed operation ends the method with an error and nothing else; while a table loads, it skips the rest of
the enclosing `Scope()` or `Device()`. A `While` loop gives up after 30 seconds, as one waiting for hardware that never
answers would hang the boot.

`_OSI` answers true for every `Windows 20xx` string and for the feature strings Windows reports, and false for
anything else, `Linux` included, as firmware is tested against Windows; `\_OS` is `Microsoft Windows NT` and `\_REV`
is 2. The kernel copies the tables to its heap, as the firmware's ACPI memory is reclaimed, and gives the interpreter
memory (through a few reused uncached mappings), I/O ports and PCI configuration space; embedded controllers, SMBus
and the other address spaces have no handler, so methods using them fail and the devices they describe are taken as
present. `_REG` is not run. The PCI interrupt routing (`_PRT`) can now be read, but PCI drivers keep using MSI (D013)
until a device needs INTx.

### D071: The USB core works through each host controller's operations, and waits for its transfers

2026-12-16. USB is in `drivers/usb`, with what can be tested on the host in `lib/usb` (descriptors, HID reports).
Each host controller driver (xHCI now, EHCI and OHCI after it) registers a `usb_host` with its operations: taking a
device a port has reset (giving it its address: xHCI's Address Device, or SET_ADDRESS), control, bulk and interrupt
transfers, configuring endpoints, telling the controller that a device is a hub, clearing halts, and keeping an
interrupt IN endpoint listened to, its reports given to a callback in interrupt context. The core (`usb.c`) enumerates
a device through them, from its descriptors to its configuration, and offers each interface to the class drivers
(hubs, HID, storage); hubs (`hub.c`) enumerate what their ports have and follow their changes. Root ports stay with
their controller's driver.

DOS64 does one thing at a time, so transfers wait for their completion; the events come by MSI-X or MSI (xHCI's vectors
0x58 to 0x5F, after AHCI's 0x50 to 0x57) or, without either, are looked for on each timer tick. Hot-plugging, root
ports' and hubs' alike, is deferred work, run while something waits; waits run pending work, so a port's work, which
waits during resets, does not run inside itself: a call that finds it running leaves the change to it, and it looks
again before it ends. A controller's ports are looked at as changes come only once its first scan at boot is done.

### D072: EHCI keeps a queue head per endpoint, polls them, and hands slower devices to its companions

2026-12-16. The EHCI driver (`drivers/usb/ehci.c`) implements D071's operations with one queue head per endpoint:
control and bulk ones in the asynchronous schedule, interrupt ones in the periodic schedule. Every entry of the 1024
frame list reaches the same chain of interrupt queue heads, so each is visited every frame: high speed endpoints in the
microframes of an S-mask that follows their interval below a frame, and full and low speed ones, behind a high speed
hub's transaction translator, start their split in microframe 0 and look for its completion in microframes 2 to 4.
Polling an endpoint more often than its interval asks is allowed, and saves building a bandwidth-balanced tree for the
few devices DOS64 drives. A transfer queues one chain of transfer descriptors (setup, data, status; or one descriptor
of at most 20 KiB from a page-aligned bounce buffer) and waits by looking at them; a timeout, a stall or an error takes
the queue head out of the schedule (Interrupt on Async Advance, or a frame for the periodic one) so that the controller
forgets what it cached. Queue heads, descriptors and the frame list stay below 4 GiB, the one segment
CTRLDSSEGMENT names; buffers go anywhere when the controller has 64-bit addressing.

EHCI has no MSI on most chipsets and DOS64 does not route legacy interrupts, so the port change bit, and the interrupt
endpoints that are listened to, are looked at on each timer tick. The driver sets CONFIGFLAG, routing every port to
itself, and gives a port back to its companion controller (OHCI or UHCI, whose driver then sees the device connect)
when the device on it is low speed (the line idles in the K state) or is not enabled by the reset (full speed). EHCI is
therefore started after xHCI and before the companions' drivers.

### D073: OHCI reads completions from its endpoint descriptors, and owns the default address from reset to SET_ADDRESS

2026-12-16. The OHCI driver (`drivers/usb/ohci.c`) is polled on the timer tick, like xHCI without MSI. A transfer's
descriptors are queued behind its endpoint's dummy descriptor, and the transfer is over when the endpoint's head
reaches its tail or the endpoint halts; each descriptor's condition code and current buffer pointer, written back
when the controller retires it, give the error and the bytes moved. The done queue is therefore only emptied, never
followed: descriptors can be freed as soon as their transfer ends, with no list of retired descriptors to keep in
step. Interrupt IN endpoints hang from a tree of 63 skipped EDs (intervals of 1 to 32 frames), on the least used node
of their interval, and are looked at on each tick. EDs leave the control and bulk lists with the list disabled for a
frame, as the controller keeps its place in them; periodic ones are unlinked and left two frames.

OHCI gives every new device the default address 0 until SET_ADDRESS, so two devices must never be there at once: from a
root port's reset to its device's SET_ADDRESS the driver waits without running deferred work (where a hub's work could
reset another port).

### D074: Drives that come and go get and lose their letters at a safe point, the start of a system call

2026-12-16. USB disks, flash drives and card readers can be plugged in and pulled out at any time, but the drive table,
the mounted volumes and the buffer cache are used by operations that may be under way: deferred work, which is where
hot-plugging runs, also runs whenever the kernel waits, in the middle of a read on another disk or of a buffer flush. So
a device that comes or goes only marks itself (a gone device answers "no media" at once), and its drive letters change
through `work_defer_safe()`, whose work runs at the start of the next system call, when no kernel operation is half
done. `drives_attach()` gives the volumes of a disk registered after start-up the first free letters from C:, in DOS's
order (the first primary partition, the logical drives, the other primaries); `drives_detach()` takes them, and those of
SUBST drives on them, and the VFS lets their volumes go as it does on a media change: files open on one keep it,
failing, until they are closed. The block devices of a device that went away stay in memory, unregistered, as such a
volume may still point at them. Removable units whose media comes or changes, such as a card reader's, have their
partitions scanned anew at a safe point the same way. Devices found before `drives_init()` get their letters from it, in
the usual order. The USB storage driver waits for its transfers without running deferred work, so a device cannot be
taken away under its own command.

### D075: UHCI walks a chain of one descriptor per packet depth first, and keeps the data toggles itself

2026-12-16. The UHCI driver (`drivers/usb/uhci.c`) implements D071's operations with a queue head per endpoint after
a skeleton queue head: one skeleton per interrupt interval (1, 2, 4 ... 128 frames), each leading to the next shorter
one, the 1-frame one to the control skeleton and that one to the bulk skeleton. Frame n of the 1024-entry frame list
enters the chain at the longest interval that divides n, so an interrupt queue head is visited every 2^k frames, the
longest power of two not above its endpoint's interval; queue heads of the same interval are not spread over frames,
as DOS64 drives few devices. A UHCI descriptor carries one packet, so a transfer is a chain of them (at most 16 KiB of
bulk data at once from a bounce buffer below 4 GiB), linked depth first so that the controller moves as many packets
of the queue in a frame as the frame has room for; there is no bandwidth reclamation loop. The descriptors carry the
data toggles, which the driver keeps per endpoint: each packet that completes flips it, and clearing a halt sets it
back to DATA0.

IN descriptors have short packet detection on: a short packet leaves the queue head pointing at its descriptor, which
the driver takes as the end of a bulk transfer, or, in a control transfer, points the queue head at the status stage.
A transfer is over when the queue head's element pointer ends or stops at an inactive descriptor that failed or was
short. Descriptors still active after an error, a short packet or a timeout are made inactive and left two frames
before the element pointer is cleared and they are freed, since the controller may be writing one back. Root ports have
no change interrupt: their status registers are read on each timer tick, like the listened interrupt endpoints. The
driver times a root port's reset itself (50 ms) and enables the port after it; as with OHCI (D073), it waits without
running deferred work from that reset to SET_ADDRESS. Legacy support (USBLEGSUP) is cleared to end the firmware's SMIs
and keyboard emulation before the global and controller resets; `uhci_init()` runs after `ehci_init()`, so that the
ports EHCI hands over are there when the companion's ports are first scanned.

### D076: The loader keeps the firmware's graphics mode

2026-12-16. Changes D012. Firmware lists the modes its graphics adapter can produce, not those the attached monitor
accepts, so switching to the mode closest to 1280x800 could leave a real machine's screen without a picture. Without a
`resolution=` setting in `LOADER.INI` the loader keeps the mode the firmware is showing, usually the panel's native
one, and only looks for another, the closest in size, when that mode has no framebuffer. The console still draws its
text modes at the largest integer scale that fits, centred, as D012 describes; `resolution=1280x800` gives the old
choice.

### D077: Start-up shows its progress on the screen when there is no serial port

2026-12-16. Between leaving the boot services and the kernel's first use of the framebuffer, DOS64 logged only to COM1,
which most machines no longer have: a real machine that stopped there showed nothing. With `log=screen` in `LOADER.INI`
the loader writes its progress to the UEFI console, and from `ExitBootServices` on paints a row of white squares at the
top of the screen straight into the framebuffer, one per step: boot services left, memory map converted, runtime
services moved, kernel entered; the kernel paints three more (entered, serial port set up, boot information checked)
through the direct map, and then shows its log on the screen, and, once its console has started, in the console's text.
The squares count how far start-up got. A second row of thin bars counts the `ExitBootServices` attempts, one painted
before each call (the memory map is fetched again for each), and a grey bar under them tells that every attempt failed,
when the console can no longer be trusted to show it. `runtime=off` skips `SetVirtualAddressMap`, which some firmware
gets wrong: the kernel then reads the clock from CMOS and switches off through ACPI.

### D078: The loader allocates only EfiLoaderData, and tells its areas apart by address

2026-12-16. The loader allocated the kernel image, its stack, the boot information and the page tables with memory
types of its own, from `0x80000000` on, which UEFI reserves for OS loaders, so that the kernel would find them in the
memory map. Some firmware mishandles those types, and a real machine hung inside `ExitBootServices`. The loader now
allocates everything as `EfiLoaderData`, remembers each area it allocates for the kernel, and, when it converts the
map for the kernel, splits loader data around those areas and gives them their DOS64 types: the kernel's map is the
same as before.

### D079: The PIT gives the tick when the local APIC timer stops in C-states

2026-12-16. The kernel's 1 ms tick came from the local APIC timer, and its waits halt the CPU between interrupts. On
processors without ARAT (CPUID leaf 6, EAX bit 2), as many AMD ones, that timer stops while the core sleeps in the
deeper C-states a halt may lead to, so time crawled: on a real machine start-up seemed to hang at "Starting DOS64...",
whose two second wait for F5 and F8 lasted minutes, and the cursor blinked very slowly. Without ARAT the tick comes from
the PIT through the I/O APIC, an interrupt from outside the CPU that wakes it, once the HPET confirms that it ticks at
the right rate (chipsets may gate the PIT); otherwise, and with ARAT, the local APIC timer gives it as before.

### D080: DOS64 switches off through ACPI first, and the firmware's ResetSystem after

2026-12-16. Power-off asked the firmware's runtime `ResetSystem` first and used ACPI's S5 only when it returned; on a
real machine the call hung instead. As Linux does, DOS64 now evaluates `\_PTS(5)`, writes the S5 sleep type to the
PM1 control registers and then sets SLP_EN in a second write, and only calls `ResetSystem` when there is no S5 state
or the machine is still on.

### D081: DOS64 parks the other processors in a halt loop of its own

2026-12-17. DOS64 runs on one processor and left the others in the loop the firmware parks them in, which can live in
the boot services memory the kernel takes back and overwrites. On a real machine every System Management Interrupt then
hung or did nothing: switching into ACPI mode, `\_PTS(5)` and `ResetSystem`, because firmware waits for every
processor to enter SMM. As Linux starts every processor, the kernel now sends the others INIT and two Startup IPIs into
a few bytes of real mode code in a page of the first megabyte, which the memory manager never hands out, before it
takes back the boot memory. Each processor counts itself in and halts with interrupts off for ever; an SMI returns it
to the halt. They are started for nothing else: DOS64 stays single processor.

### D082: The I/O APIC inputs that deliver SMIs are left to the firmware

2026-12-17. The kernel masked and cleared every I/O APIC input at start-up. Firmware may set an input to deliver a
System Management Interrupt for its own use, and overwriting it can stop the firmware from handling that SMI source.
As Linux does in `clear_IO_APIC_pin`, an input whose delivery mode is SMI is now left as the firmware set it, and is
never routed to or masked for a device. It was found while looking for why a real AMD machine stopped handling SMIs,
which turned out to have another cause (D083); that machine has no such input.

### D083: The APIC base MSR keeps the BSP flag and x2APIC mode the firmware set

2026-12-17. The kernel enabled the local APIC by writing the APIC base MSR with its low 12 bits cleared but for the
enable bit. That also cleared bit 8, the BSP flag, which Intel processors ignore but AMD processors let software
clear. On a real AMD machine with AMI firmware the firmware's SMM code then found no bootstrap processor: the first
System Management Interrupt after the write never finished, and none was handled again, which broke switching into
ACPI mode, S5 and `ResetSystem`. The write now keeps every bit it does not set. In the same change the kernel keeps
x2APIC mode when the firmware enabled it, as Linux does, and then reaches the local APIC through its MSRs (800h plus
the xAPIC offset divided by 16): the ID is the whole 32-bit register and the interrupt command register one 64-bit
MSR. xAPIC mode, through memory, is used when the firmware left it so.

### D084: A program's threads are cooperative fibers of the SDK

2026-12-17. DOSBox Staging, and most C++ code written today, uses `std::thread`, `std::mutex` and
`std::condition_variable`: 186 of its 237 source files need them. The kernel stays without threads. The SDK's C
library gives each program cooperative threads of its own instead, as a pthread subset that libc++ and libc++abi are
built on (C11's `<threads.h>` since D113):
- **Fibers:** each thread is a fiber with its own stack (1 MiB unless the program asks otherwise). One runs until it
  waits: for a mutex, a condition variable, another thread to end, a `pthread_once` call, a sleep or a yield. Then the
  next one in a ring that can go on runs.
- **Switching:** the switch keeps what a Microsoft x64 call keeps (RBX, RBP, RDI, RSI, R12 to R15, XMM6 to XMM15 and
  the floating-point control settings), and each fiber has its own errno.
- **Waiting:** when every fiber waits with a deadline, the program sleeps until the nearest. When every fiber waits
  without one, nothing can go on, and the program is aborted. `nanosleep` lets the other fibers run.
- **No atomics needed:** nothing interrupts a fiber, so the locks need no atomic operations.
- **Shared TLS:** thread-local storage is shared by all of a program's fibers. Only per-thread names in DOSBox's
  logging library use it. Superseded by D276: each fiber has its own copy.
- **What it costs:** a thread that computes without ever waiting keeps the others from running, which code built for
  preemptive threads must allow for.

This supersedes D028's and D029's "no threads".

### D085: The VDM is built with the libraries its core needs, and without the optional features

2026-12-17. DOSBox Staging 0.83 links SDL2, SDL2_image, iir1, speexdsp, libpng, zlib-ng, Opus and opusfile,
FluidSynth, mt32emu, asio and slirp. Its core needs only two of them: iir1 for the mixer's and the noise gate's
filters, and speexdsp for the mixer's resampler. Those two are built with the SDK, from their sources, as part of the
VDM. SDL is replaced by DOS64's backends. The other features are left out of the VDM's build until a milestone brings
them:
- **Screenshots and video capture** (libpng, zlib-ng): the backlog.
- **CD audio tracks in Opus** (Opus, opusfile), **FluidSynth MIDI** and **MT-32 emulation** (mt32emu): M16.
- **IPX and Ethernet emulation** (asio, slirp): M15, over DOS64's own network stack.
- **SHOWPIC** (SDL2_image) and **CLAP audio plugins**, which load libraries at run time: out of the build.

### D086: A text-mode DOS program in the VDM shares the console's screen

2026-12-17. A 16-bit text-mode program, such as a DOS utility, must run in the VDM as seamlessly as a native one does.
Starting it must not change the video mode or clear the screen, and what it writes must appear where the cursor is,
scrolling the console's text as a native program's output does.
- **Starting:** the VDM's emulated adapter starts in the console's current text mode, 80x25, 80x50 or another, with
  its text memory holding the console's cells and its cursor where the console's is.
- **Running in text mode:** the emulated text memory is the console's text, through `DOS64_SYS_VIDEO_MAP` or the cell
  syscalls. Writes through the BIOS, DOS or straight into `B800h` show at once, and the cursor and its shape follow.
- **Graphics:** only when the program sets another mode does the VDM draw the emulated screen itself, scaled to the
  framebuffer.
- **Ending:** the console carries on from the screen the program left, as DOS does. After a graphics mode, it goes
  back to its own text mode and draws its text again.

### D087: The VDM meets DOSBox at its own frontend interfaces, not by imitating SDL

2026-12-17. DOSBox Staging uses SDL mostly in its GUI, mapper and renderers. SDL's model, a window, a pixel renderer
and an event queue, cannot express a text-mode program sharing the console's cells (D086), and would put a second
translation in front of input and timing. So the VDM leaves those files out and gives DOSBox's core what they gave it:
- **Its own interfaces:** a frontend of DOS64's own implements `GFX_*`, feeds keys through `KEYBOARD_AddKey` and the
  mouse through the mouse event functions, and takes the mixer's output and the main loop's pacing.
- **SDL's declarations only:** the core still names some SDL types, key codes and a few calls (timing, mutexes, the
  audio device, the clipboard). SDL2's own headers, a submodule at 2.32.10 under the zlib license, declare them
  unchanged, and the VDM gives only the functions the core calls. SDL itself is never built.
- **Patches, kept small:** the core is compiled from a copy of the submodule's sources with DOS64's patches applied
  (`dosbox/patches`, by `dosbox/cmake/PrepareDosboxSource.cmake`), as the SDK does with LLVM. Each patch makes an
  optional feature switchable, or adapts DOSBox to DOS64. A module left out is replaced by stubs at link time when that
  is simpler than a patch.

### D088: C++'s std::filesystem understands DOS paths

2026-12-17. libc++ gives POSIX programs POSIX paths, where "\" is an ordinary character: `C:\DOS64\VDM\VDM.EXE`
was one name without a parent, so every DOS path that `getcwd`, `realpath` or the PIB gave came apart wrong in C++.
DOS64's libc++ takes Windows' path rules wherever they do not depend on Windows' wide characters:
- **Separators:** "\" separates as "/" does, and is the preferred one, so joined paths look like DOS paths.
- **Root names:** a drive letter is a root name. A path is absolute only with a drive and a root directory, as `\X` is
  relative to the current drive and `C:X` to drive C's current directory.
- **Joining:** appending a path with a drive or a root directory follows Windows' rules.
- **Generic form:** `generic_string()` gives "/".

`path::value_type` stays `char`, with names in UTF-8.

### D089: A program can take the keyboard's raw key events

2026-12-17. DOSBox emulates a keyboard controller, so it needs each key's press and release, which the type-ahead
buffer of BIOS key words cannot give. A program puts the keyboard in raw mode (`DOS64_SYS_KEYBOARD_RAW`):
- **Queue:** keys stop going through the layout to the type-ahead buffer, and their presses and releases are queued as
  set 1 codes, 0x80 added for E0 keys, which `DOS64_SYS_KEYBOARD_EVENTS` takes without waiting.
- **State:** the shift and lock state still follow the keys, so the lock LEDs keep working and the shell finds the
  state right when the program ends. The modifiers are cleared at each change of mode, as their keys may be held.
- **Ctrl+Alt+Del:** it still restarts the computer, as the way out of a program that hangs.
- **End:** the mode ends with the program that started it.

### D090: The VDM draws graphics modes on the display's native mode

2026-12-17. DOSBox's renderer, scalers and shaders are left out. The VDM takes the emulated adapter's lines itself:
- **Pixels:** each line, in the mode's pixel format (paletted, 15, 16, 24 or 32 bits), becomes the display's 32-bit
  pixels as it comes. Only the rows that differ from the last frame are drawn again.
- **Scaling:** with the first graphics frame the console goes to `DOS64_VIDEO_NATIVE`. The picture is scaled to the
  largest size the display allows with the mode's aspect ratio (4:3 for the classic modes), nearest pixel, centred on
  black.
- **Text:** text modes are never rendered; they share the console's cells (D086). When the program sets a text mode
  again, the console takes that mode (40 or 80 columns, 25, 43 or 50 rows) and is drawn whole.
- **End:** a program that ends in a graphics mode leaves the console the text it showed before, rather than a picture
  the shell cannot write on.

### D091: The VDM's drives call DOS64's file API, not the C library

2026-12-17. DOSBox's local drive could have mounted each DOS64 drive through the C library, but it makes up its own
short names for long ones and keeps attributes in a cache of its own. The VDM's drive class calls DOS64's file API
instead, so a DOS program sees the short names the file system stores, the same ones native programs and the shell
see, and the file system's attributes, times, label and free space. Every DOS64 drive but Z: is mounted under its
letter with DOS64's current directory, and DOSBox mounts nothing of its own (`automount = off`). A program given on
VDM.EXE's command line runs by that path on DOS64's current drive, rather than from its directory remounted as C:
(DOSBox patch 0010). Searches left unfinished by a program are ended when 64 newer ones need their slots.

### D092: The VDM gives DOS programs Windows 95's long name functions

2026-12-17. DOSBox Staging answers INT 21h AH=71h as a DOS without long names. DOSBox patch 0011 passes the function
to the VDM, which carries out Windows 95's set (710Dh, 7139h to 713Bh, 7141h, 7143h, 7147h, 714Eh, 714Fh, 7156h,
7160h, 716Ch, 71A0h, 71A1h, 71A6h to 71A9h) on DOS64's drives:
- **Paths:** made whole from the emulated DOS's current drive and directory, and given to DOS64's file API with their
  long names. Names are in the DOS code page in the emulated machine and in UTF-8 on DOS64.
- **Handles and directories:** opening (716Ch) and changing directory (713Bh) find the short name and let DOSBox's
  DOS do the rest, so the handle or directory is DOSBox's, as for the other functions.
- **Searches:** 714Eh's handles are DOS64's searches, 32 at a time, until 71A1h ends them.
- **Times:** DOS64's are local, and FILETIMEs carry them as they are.

### D093: DOS programs get DOS64's country, code page and keyboard layout through DOSBox's own

2026-12-17. DOSBox's DOS already answers INT 21h AH=38h, AH=65h and AX=66xxh, and translates keys, from its country,
code page and keyboard layout settings, with the FreeDOS layouts and code pages the VDM ships. Rather than a second
implementation, the VDM sets those settings to DOS64's (`DOS64_SYS_NLS_COUNTRY_INFO`, `DOS64_SYS_NLS_GET_CODEPAGE`,
`DOS64_SYS_KEYB_INFO`) before the program's own settings are read (DOSBox patch 0012), so a program's file can still
override them. DOSBox has no KEYB to answer INT 2Fh AH=ADh, so the VDM does, as MS-DOS's KEYB 6.00: installation
check, code page, the US or the installed layout, and which is in use. The country's data are DOSBox's for that
country, not DOS64's country file.

### D094: Turbo C 2.01 and Wolfenstein 3D's shareware episode come with DOS64, by permission

2026-12-17. The VDM's demos in `C:\DEMOS` are Turbo C 2.01 (`TC`) and the shareware episode of Wolfenstein 3D 1.4
(`WOLF3D`), both copyrighted. Neither license allows giving them away with DOS64 by itself: Borland gave Turbo C away
for personal use only, and Apogee's `VENDOR.DOC` needs written permission for software bundles. Their files are
imported unmodified in `third_party/turboc`and `third_party/wolf3d`, each with an `UPSTREAM.md` giving its origin
and checksum, and `VENDOR.DOC` goes with Wolfenstein 3D as its license requires. Turbo C is laid out as its INSTALL
lays it out on a hard disk (`INCLUDE`, `LIB`, the ARC archives unpacked), with `TURBOC.CFG` and `TCCONFIG.TC`
naming those directories, so that both TC and TCC work from any directory; TCC, as on DOS, finds TLINK through the PATH.

### D095: Disks are removed safely through the kernel, and stay removed until unplugged

2026-12-17. A USB flash drive unplugged while DOS64 still has its sectors cached, or a write half done, loses them.
`DOS64_IOCTL_REMOVE_DISK`, which `EJECT` calls, takes a whole disk away at once, since unplugging takes all its
partitions: when no file is open on any of its volumes and no program has one locked, every volume is written out and
dismounted, the disk's cache is written out, and the disk gets SYNCHRONIZE CACHE and START STOP UNIT with eject
(ignored by devices without SCSI commands). Its drive letters then go, with any SUBST drive on them, and the device is
marked ejected, so that a media check or a rescan does not give them back: plugged in again, the disk is a new device
and gets its letters as any other. The disk DOS64 started from is refused, as its files are the system's. A volume
in use refuses the whole disk, with nothing done, rather than leaving it half removed.

### D096: DEBUG hands 16-bit programs to FreeDOS DEBUG in the VDM

2026-12-17. DOS64's DEBUG debugs 64-bit programs natively (D054), but 16-bit and DPMI programs run on the VDM's
emulated CPU, in another process. Rather than a second engine that drives DOSBox's CPU core from outside, DEBUG
starts FreeDOS DEBUG 2.51 (MIT, imported in `third_party/freedos-debug`) in the VDM with the same command line,
which gives those programs a complete DEBUG of their own era: the 8086 to 80386 assembler and disassembler, every
MS-DOS DEBUG command, and, as its DEBUGX build is the one used, DPMI programs too. It is installed as
`\DOS64\VDM\DEBUG16.COM`, beside its manual and license, not on the PATH, so that no second program is called
DEBUG. A program is handed over when it is an MZ program that is not a 64-bit one, or any other `.COM` file; it is
named by its short name, which DOS programs can open. `DEBUG /16` starts it without a program, for 16-bit code.

### D097: Keys typed ahead go to the DOS program, and the ones it leaves come back

2026-12-17. On a PC, keys typed while a program loads wait in the BIOS's buffer for it, and those it leaves unread
are there for COMMAND.COM afterwards. The VDM takes the keyboard in raw mode (D089) only once DOSBox has started, so
keys typed before stay in DOS64's type-ahead buffer. `DOS64_SYS_KEYBOARD_READ` takes them without waiting, and the VDM
moves them into the BIOS's buffer as soon as DOSBox's BIOS has set it up, the rest following as it empties, since it
holds 15 keys to DOS64's 64. When the program ends, before DOSBox destroys the emulated memory (DOSBox patch 0015), the
keys left in the BIOS's buffer go back into DOS64's with `DOS64_SYS_KEYBOARD_STUFF`, ahead of any typed since, for
the shell.

### D098: The VDM's guest RAM is shown again at linear address 0

2026-12-17. A DPMI client that runs natively (M13) addresses memory by the linear addresses it has in the emulated
PC, while DOSBox keeps the guest RAM on the VDM's heap, above 4 GiB. Rather than moving DOSBox's memory, whose
pointers its core and recompiler hold, the same physical pages are mapped a second time: DOSBox allocates its RAM as
one page-aligned DOS64 block (DOSBox patch 0016, the VDM's `guestmem.cpp`), and `DOS64_SYS_MAP_LOW` shows a whole
block of the caller's own at a page-aligned address below 4 GiB, readable, writable and executable from ring 3. The
kernel keeps the aliases in `proc/lowmem.c` and removes one when any page of its block is freed, as when the block
is shrunk or freed or its owner ends, so that it never shows pages given to someone else. While the VDM runs, page 0
is mapped, as DOS's interrupt vector table is there: the null-pointer trap of section 4.1 does not hold for the
VDM itself. Without the alias the VDM still runs every program emulated.

### D099: The kernel runs DPMI clients; the VDM is their DPMI host

2026-12-17. Refines 9.2, which put the whole DPMI host in the kernel. A client's DPMI services need the real-mode side
at every turn (DOS calls, reflected interrupts, callbacks, DOS memory), and that side is DOSBox's emulated CPU in the
VDM. The kernel therefore only provides the mechanism, in syscall group 0x0D: an LDT of up to 8192 descriptors for one
program, which `lib/dpmi` checks so that a client stays in ring 3 (code and data descriptors of DPL 3 or not present,
never system descriptors or 64-bit code), and `DOS64_SYS_DPMI_RUN`, which runs the client in compatibility mode from
registers the host gives, nested below its syscall as DEBUG runs a program (D054), until it raises an exception or its
time slice ends at an interrupt's return. Its selectors are checked before they are loaded, so that nothing faults in
ring 0. INT, CLI, STI, IN, OUT and HLT raise general protection faults at IOPL 0, and come back to the VDM like page
faults, which carries out DPMI's services, its virtual interrupt flag and the reflection into the emulated CPU. The
syscall instruction is off (EFER.SCE) while a client runs, so that AMD processors raise #UD for it rather than
entering CSTAR; the client's GS takes the place of the thread block in GS's base, which is put back after each run.
TSR hooks do not run on top of a client.

2026-12-23: the slice is the VDM's, not one run's. The emulated machine (its timers, interrupts and screen) runs when 20
ms have passed since it last ran, however often the client came back meanwhile: each run is given only what is left of
the slice. Before, each run had a whole slice of its own, and Quake, which reads the timer's ports between frames, came
back for each IN long before one ended, so the emulated machine never ran: no timer tick, no screen.

### D100: The DPMI host reports version 0.90 and gives the DPMI 1.0 functions it can

2026-12-17. Superseded by D107. DPMI 1.0 also asks for shared memory, resident service providers, and device and
conventional memory mapping, which the host does not have yet. A client that sees 1.0 may count on any of them, so the
host reports 0.90, as CWSDPMI and Windows' host do, and gives the DPMI 1.0 functions it can carry out fully, for the
clients that try them regardless: multiple descriptors (000Eh, 000Fh), the extended exception handlers (0210h to 0213h)
with DPMI 1.0's expanded frame, capabilities (0401h: demand zero-fill, as blocks are zeroed DOS64 memory), linear memory
blocks at a chosen address, resized with the client's descriptors following (0504h, 0505h, 050Ah), page attributes
(0506h, 0507h: every page committed and writable), and the coprocessor's status (0E00h, 0E01h). Every exception handler
gets both frames, DPMI 0.9's and 1.0's 20h above it, and may return from either. Real-mode exceptions never reach the
client: real mode is emulated, and the emulated CPU handles its own.

Shared memory is the VDM's: named blocks shown at the same linear address, from E0000000h up, for every client that
allocates them, freed with their last user; as no other client can hold a serialization, serializing always
succeeds. A resident service provider's descriptors are kept, but its callback is never called: the VDM ends with its
program, so no later client runs where it stayed resident; 0C01h ends the client as DOS's INT 21h AH=31h.

### D101: DPMI clients reach the emulated devices' memory through the emulated CPU

2026-12-17. The VGA's memory and the linear framebuffer are DOSBox's emulated card's, kept in DOSBox's own buffers and
reached through its page handlers, which carry out the VGA's planes, latches and write modes: a native client writing
to A0000h or B8000h would write RAM pages nobody draws. So those addresses are left out of what a client reaches
directly (`DOS64_SYS_UNMAP_LOW_PAGES` takes A0000h to BFFFFh out of the guest RAM's alias; DOSBox's PCI devices'
addresses, from C0000000h to E0000000h, are never mapped, the extended memory clients allocate staying below and
shared memory above), and an access there raises a page fault, for which the host has DOSBox's
CPU carry the instruction out: in protected mode, with a copy of the client's LDT, its registers and segments, one
instruction at a time until EIP moves on, so that a REP string instruction runs to its end in one fault. The emulated
CPU's memory above the guest RAM is DOS64's at the same addresses (DOSBox patch 0018), so an instruction copying from
the client's own memory to the screen reaches both. Its state is saved and put back around each instruction. A
client that draws a pixel at a time pays a fault for each; one that copies its frame from memory, as most games do,
pays one a copy. INT 31h AX=0800h gives the linear framebuffer's physical address as its linear one, so that a client
draws on it as on real hardware.

2026-12-23: where the emulated adapter keeps the memory as plain memory, the linear framebuffer and the SVGA modes'
banked window, the client now reaches it directly (D375); the rest stays as described here.

### D102: A DPMI client that runs another waits below it, sharing the host's area and LDT

2026-12-17. DOS programs that are DPMI clients run others that are too, as DJGPP's make runs gcc, all in one VDM.
When a program calls the host's entry point while a client runs, the client is waiting in its EXEC: the host keeps
its state and runs the new client on top of it, with its own interrupt and exception handlers, memory blocks and
callbacks, but the same host area, the same LDT, whose entries in use stay the waiting client's, and the same
real-mode vectors hooked. When the new client ends, it frees only its own selectors and blocks and puts back only the
vectors it hooked, and the waiting client goes on from its EXEC. The kernel keeps one copy of the running client's
vector registers, so the waiting client's x87 and SSE registers are the new client's when it goes on.

### D103: XMS and VCPI are DOSBox's

2026-12-17. DOSBox already gives DOS programs XMS, EMS and, with EMS, VCPI, which the VDM keeps on. XMS memory is guest
RAM above the first megabyte, which DPMI clients reach natively at its physical addresses (D098): INT 31h AX=0800h
maps any of the guest RAM's physical addresses to the same linear ones, so that a client can use an XMS block it
locked. A VCPI client switches the CPU to protected mode itself, which only the emulated CPU can do: such a program
runs fully emulated, as DOSBox runs it, unless it prefers DPMI when a host is there, as most extenders do.

### D104: Returns to a DPMI client's 16-bit stack go through an espfix stack

2026-12-17. IRET to a 16-bit stack segment loads only SP: ESP's high half keeps the bits of the kernel's RSP. DJGPP v2
and PMODE/W programs, which run 32-bit code on a 16-bit stack segment with a 64 KiB limit whose ESP's high half is
not 0, then fault on their first stack access. When the kernel returns to a DPMI client whose stack segment is
16-bit, from the client's entry or from an interrupt or exception, it copies the IRET frame to an espfix stack and
runs IRET there. The stack is one page, mapped in kernel space at 0xFFFFFE0000000000 plus the client's ESP's high half
shifted left by 16, so that RSP's bits 31 to 16 at the IRET are the client's. The page is mapped again for each high
half the clients use, the first time it is needed. A fault on that IRET runs its handler on the espfix stack, which
has 3840 bytes: the kernel checks a client's selectors before loading them, so it does not happen.

### D105: While the native DPMI host is on, the VDM's real mode looks like V86 mode

2026-12-17. DOS extenders with a host of their own, such as DOS/32A, CauseWay and DOS/4GW, look for a DPMI host only
when DOS runs in V86 mode, as under an EMM386. In real mode they switch the CPU to protected mode themselves, which
only the emulated CPU can do, so they ran fully emulated. While the native host is on, the VDM's emulated CPU makes
real mode look like V86 mode: POPF and IRET leave IOPL at 3, and SMSW shows protected mode (DOSBox patch 0021).
These extenders find no VCPI, which DOSBox gives only in real V86 mode, and use the native host. A program that
needs real mode, or VCPI, runs with `[dpmi] host = off`, which turns the V86 look off with the host. The V86 look is
the user's choice, over real mode and over a setting each program would have to turn on.

### D106: DPMI clients have selector 0040h for the BIOS data area

2026-12-17. Windows and most DPMI hosts give their clients a selector 0040h whose segment is the BIOS data area,
400h for 64 KiB, so that code written for real mode reads it unchanged; DOS/4GW's own kernel relies on it, and
failed with a general protection fault as soon as WCL386 ran the compiler. DOS64's GDT has that segment at 0040h, a
16-bit data segment of DPL 3, where the DPMI clients' LDT descriptor was: the LDT's is now at 0050h. A DPMI
client's DS, ES, FS and GS may hold it, and the VDM's host gives the emulated CPU the same descriptor when it carries
out a client's instructions. Linear 400h is the VDM's guest RAM while a client runs (D098), as in real mode; to a
native program the selector reaches nothing.

### D107: The DPMI host reports version 1.0

2026-12-17. With shared memory, resident service providers and memory information (050Bh) in place, the host gives
every function of DPMI 1.0 and reports version 1.00 in INT 2Fh AX=1687h and INT 31h AX=0400h. Where the
specification lets a host decline, it does, and says so: device and conventional memory mapping (0508h, 0509h) are
absent, as 0401h's capabilities show; no debug watchpoint can be set (0B00h fails with 8016h, and 0B01h to 0B03h
find no handle); and there is no vendor API for 0A00h. 0400h's flags describe a 32-bit host without virtual memory
that reflects interrupts in V86 mode, as real mode looks to its clients (D105). Every test matrix program and the
DPMI test programs run as before.

### D108: HIMEM, EMM386 and DPMS are programs that change VDM.INI

2026-12-17. DOS programs get XMS, EMS, VCPI and upper memory from the VDM (D103) and DPMI from the native host
(D099), each set in `\DOS64\VDM\VDM.INI`. `HIMEM`, `EMM386` and `DPMS` are DOS64 programs that change those
settings for the DOS programs started after them, and show them as the originals did: `HIMEM` sets `[dos] xms`,
`EMM386` `[dos] ems` and `umb`, and `DPMS` `[dpmi] host`. They take the originals' switches: MS-DOS's HIMEM.SYS
ones concern hardware DOS64 handles itself, and are accepted, as are EMM386's options that place the page frame or
choose memory ranges, which the VDM lays out itself; HIMEM's `/OFF` and DPMS's `ON` and `OFF` are DOS64's own.
Without a parameter, HIMEM turns XMS on and DPMS the host, as loading them did; EMM386 shows the state. A `DEVICE=`
line in `CONFIG.SYS` that names a program runs it with the `INSTALL` programs, so the originals' `DEVICE=` lines work
once their paths are DOS64's. The settings stay in `VDM.INI`, rather than lasting until the next start, so that a
line taken out of `CONFIG.SYS` does not turn them back: the user chose this over drivers or settings of the kernel.
The library that reads and changes `VDM.INI` (`lib/vdmini`) keeps the rest of the file, comments included.

### D109: LLVM is ported to DOS64's API, and DOS64 is not made POSIX

2026-12-17. The self-hosted SDK runs clang, lld and the LLVM tools on DOS64. They are ported the way LLVM is ported to
Windows: `llvm/lib/Support`'s operating system layer gets a DOS64 implementation, beside its `Unix` and `Windows`
ones, written against DOS64's syscalls and `libdos64`. Where LLVM needs something DOS64 cannot do yet, DOS64 gains a
call in its own style (a syscall group's function, a `libdos64` wrapper, DOS's semantics and names), not a POSIX
one. DOS64 stays a DOS, with no POSIX layer for LLVM to sit on (D111). The user asked for this.

### D110: MEM starts the VDM to measure DOS programs' memory

2026-12-17. DOS programs have conventional, upper, HMA, XMS and EMS memory in the VDM, which exists only while one
runs, so MEM, a native program, cannot read it. MEM starts the VDM with `Z:\VDMMEM.COM` as its program; the VDM puts
that program on its Z: drive for this run only (DOSBox patch 0022), and DOSBox's shell runs it as it would any
program. It measures with DOSBox's own MEM's functions, which walk the memory control block chains and ask the XMS
driver and the EMM, counts its own blocks as free, and gives the figures and the blocks to the kernel
(`DOS64_SYS_SET_VDM_MEMORY`), which keeps them for MEM (`DOS64_SYS_VDM_MEMORY_INFO` and `_BLOCK`). MEM shows them as
MS-DOS's rows of the summary, `/CLASSIFY`'s modules below 1 MB and `/DEBUG`'s memory detail, beside DOS64's own
figures. The figures are exact and follow `VDM.INI` as it is, `HIMEM`'s and `EMM386`'s changes included, at the
price of a VDM start, about a second; a program's own settings (`NAME.INI`) are not applied. The user chose this over
figures the VDM would record at each start, which could be stale, or estimated from `VDM.INI`.

### D111: The SDK gives ISO C and DOS64's API, and no POSIX

2026-12-17. DOS64 is a DOS, not another POSIX system, so its SDK gives programs ISO C (C17, and C11's `<threads.h>`),
ISO C++ and DOS64's own API (`libdos64` and its headers), and nothing of POSIX. This supersedes D109's allowance for a
POSIX shim, and the POSIX parts of D028's C library:
- **The C library:** LLVM libc is built for DOS64 with ISO C's entry points only, C23's included (`strdup`,
  `memccpy`, `localtime_r`), and its floating and fixed point extensions. `unistd`, `fcntl`, `dirent`, `sys/stat`,
  `sys/statvfs`, `sys/time`, `sched`, `search`, `strings` and POSIX's, BSD's and GNU's additions to `stdio`,
  `stdlib`, `string`, `time` and `signal` go, `environ` with them; its DOS64 layer still carries ISO C's files, time
  and memory out on DOS64's syscalls.
- **Threads:** the cooperative fibers of D084 are given as C11's `<threads.h>` instead of pthread, and libc++ and
  libc++abi use them through libc++'s C11 threading support.
- **`libdos64`'s POSIX shim goes:** `glob`, `fnmatch`, `libgen`, `mmap`, `dlopen`, `alloca.h` and `arpa/inet.h`.
  What programs needed from it is DOS64 API in DOS's style: wildcard matching with DOS's rules, path splitting,
  memory with execute rights, loading DLLs.
- **Ported programs** use DOS64's API where they used POSIX, as their Windows ports use Win32: DOSBox Staging gets
  DOS64 implementations of what it has for POSIX (files and directories, the dynamic core's memory, modules), and
  libc++'s `<filesystem>`, random device and clocks get DOS64 implementations beside its POSIX and Windows ones.
- **DOS64's own programs** move from `unistd.h`, `fcntl.h` and `strings.h` to `libdos64` and ISO C; case-insensitive
  comparison, which they need often, is a `libdos64` function.
The user asked for this, over taking out only `libdos64`'s shim. The work is M14's first tasks, before LLVM's port,
which they make possible.

### D112: The DPMI host translates 32-bit clients' DOS calls, as Windows and HDPMI do

2026-12-17. A DPMI 0.9 host only reflects INT 21h to real mode, and extenders such as DOS/4GW bring their own
translation of DOS calls. Windows and HDPMI translate them for their clients themselves, and say so with the "MS-DOS"
vendor API (INT 2Fh AX=168Ah); HX's programs, such as JWasm's JWASMD, rely on it. DOS64's host now does the same
for 32-bit clients:
- **The vendor API:** INT 2Fh AX=168Ah with "MS-DOS" at DS:(E)SI gives AL 0 and an entry point, whose functions all
  fail with the carry set (none, such as 0100h's LDT selector, can be given). INT 2Fh AX=1686h gives AX 0.
- **Translation:** an INT 21h function the client did not hook, with a pointer, has its data copied through a 16 KiB
  transfer buffer in the client's private area, which INT 2Fh AX=1687h's size now includes (20 KiB in all), and runs
  in real mode with DS and ES at it; the pointer registers come back as the client gave them. ECX is the count of
  3Fh and 40h, which go in pieces, and EAX what they did. The functions: 09h, 0Ah, 1Ah and 2Fh (the DTA is the
  client's, copied to and from a real-mode one for 4Eh and 4Fh), 25h and 35h (protected-mode vectors, as INT 31h's
  0204h and 0205h), 38h, 39h to 3Dh, 3Fh, 40h, 41h, 43h, 44h's 02h to 05h, 47h, 4B00h (with Windows' 32-bit parameter
  block), 4Eh, 4Fh, 51h and 62h (the PSP's selector), 56h, 5Ah, 5Bh, 60h, 6Ch, the long file name functions 7139h to
  7143h, 7147h, 714Eh, 714Fh, 7156h, 7160h, 716Ch, 71A0h, 71A6h to 71A8h, and 7303h.
- **Not translated:** functions without pointers are reflected, as before. DOS memory (48h to 4Ah) is reflected too,
  with real-mode segments, as the extenders that run on the host expect; so are the functions that give a real-mode
  pointer back (1Bh, 1Ch, 1Fh, 32h, 34h, 52h), 44h's generic IOCTLs, 4B01h and 4B03h, and 65h. 16-bit clients keep
  plain reflection, in which a selector of a real-mode segment goes as that segment.
Extenders with their own translation hook INT 21h and never reach it, and those that chain to the host's handler get
the translation of calls whose pointers DOS could not have used before. DPMIDOS.COM tests it, and JWASMD joins the
test matrix.

2026-12-22: Borland's PowerPack (32RTM, DPMI32VM.OVL) needed two more. The PSP calls are translated for 32-bit clients:
AH=50h takes a selector of the client's and gives DOS its real-mode segment (anything else goes to DOS as it is), and
AH=51h and 62h give back the selector the client set, the first PSP's, or one made as INT 31h AX=0002h makes it; 32RTM
switches between three PSPs in a run, and read its environment's selector as a segment before. And a client's MOV to and
from CR0 at ring 3, which 32RTM uses to find the coprocessor, is emulated as Windows does: a read gives 80010033h, with
EM and TS clear, and a write changes nothing. `dpmi32.S` tests both, and a program built with Borland C++ 4.52's
PowerPack, from the tester's own copy, joins the matrix.

### D113: C11's threads on LLVM libc, with libc++ on them

2026-12-17. The cooperative fibers of D084 are given as C11's `<threads.h>` (D111), in
`sdk/libc/overlay/src/threads/dos64` over the same scheduler as the pthread functions, and libc++ and libc++abi are
built with libc++'s C11 thread support (`LIBCXX_HAS_C11_THREAD_API`; libc++abi follows libc++'s configuration). LLVM
libc's own C11 functions need its Linux thread support, and its `<threads.h>` does not fit libc++ as it is, so DOS64's
libc patch 0008:
- declares `thrd_sleep`, `thrd_yield` and `mtx_timedlock`, which C11 has and libc++ uses;
- gives the constants glibc's values (`thrd_success` 0, `thrd_busy` 1, `thrd_error` 2, `thrd_nomem` 3, `thrd_timedout`
  4; `mtx_plain` 0, `mtx_recursive` 1, `mtx_timed` 2), as libc++ takes a result other than 0 for an error and adds
  `mtx_recursive` to `mtx_plain`; LLVM's numbered them as one enumeration;
- makes `thrd_t` a pointer to the fiber, as libc++ compares thread ids with `<` and with 0.
C11's timed waits use `TIME_UTC`, the real-time clock, which DOS64 reads to the hundredth: `CLOCK_REALTIME` now takes
its microseconds from the monotonic counter while the two agree to the hundredth. The fibers' deadlines, which count
milliseconds, are rounded up, so that a sleep or a wait may end late but never early. Loguru keeps its error context
in C11's thread-specific storage, as the fibers share thread-local storage.

### D114: The C library's DOS64 extensions are named for DOS64

2026-12-17. ISO C has no way to reach a stream's handle, and its `fseek` and `ftell` take a `long`, which has 32 bits
in DOS64's ABI, so a file stream could not seek past 2 GiB. libc++'s file streams, and many programs, need both;
POSIX's `fileno`, `fseeko` and `ftello` are not given (D111). DOS64's C library has `dos64_fileno`, `dos64_fseek64` and
`dos64_ftell64` instead, declared in `<dos64/stdio.h>`, as MSVC's has `_fileno` and `_fseeki64`. Further additions the
C library needs follow the same rule: DOS64's names, in a DOS64 header. The user chose this over keeping the three
POSIX functions or living with ISO C's limits.

### D115: How LLVM's DOS64 layer fills what DOS lacks

2026-12-17. LLVM's Support library has a DOS64 implementation (D109), and its other files test `__DOS64__` where they
test for Unix or Windows. DOS64 lacks some of what LLVM expects, and the port fills it this way:

- **File identity.** DOS has no file numbers. A file's identity is its drive and a hash of its canonical path, from
  `dos64_truename`; handles opened through LLVM remember their file's path for its status and permissions.
- **Mapped files.** DOS64 maps no files. A mapped region is a copy of the file; one mapped to be written goes back
  through a handle of its own when it is unmapped.
- **Renames and temporary files.** DOS replaces no file in a rename and renames no open file, so LLVM's rename
  removes the target first, and a kept temporary file is closed before it is renamed.
- **Child programs.** EXEC runs a child to its end, so a child LLVM starts has ended when it returns, and waiting for
  it gives its code. Arguments are quoted the way crt1 splits a command line.
- **The console.** It takes no escape codes: colours are console attributes, set between writes as on Windows. A
  stream to a device writes each LF as CR LF, as the C library's text streams do.
- **Signals and crashes.** Ctrl-C reaches the program's handler, which removes LLVM's temporary files. DOS64 tells a
  program nothing of its exceptions, so crash recovery catches only `HandleExit()`; there are no stack traces yet.
- **COFF without Windows.** DOS64's programs are COFF but do not define `_WIN32`, so LLVM's tests for COFF quirks
  (visibility, weak symbols, the ABI-breaking check, BLAKE3's assembly) also test `__DOS64__`.
- **POSIX's leftovers.** `strnlen` gives way to an LLVM `boundedLength`; the double `erf` and `erfc`, which ISO C has
  and LLVM libc lacks, join the C library; libc++abi keeps `thread_local` destructors itself.

The host tools that run during LLVM's build (TableGen) are built for the host, as LLVM does when cross-compiling.

### D116: The self-hosted SDK lives in \DEV, with clang configured for DOS64

2026-12-17. The hard disk images and the CD carry the SDK in `\DEV`, as MS-DOS's compilers lived in their own
directory: `BIN` holds the tools, `INCLUDE` and `LIB` the sysroot's headers and libraries with clang's own under
`LIB\clang`, `SAMPLES` the C and C++ samples, and `DEVVARS.BAT` puts `BIN` on the `PATH`, as Visual C++'s `VCVARS`
did. The hard disk images grow to 512 MiB to hold it; `DOS64_IMAGE_DEV` leaves it out.

- **clang's configuration.** clang reads `clang.cfg`, or `clang++.cfg` in C++ mode, from beside `CLANG.EXE`: the
  MinGW target with Windows' macros undefined and `__DOS64__` defined, the sysroot as `\DEV`, so the MinGW driver
  finds the headers for each language (libc++'s for C++), and, for links only, DOS64's start-up code and libraries.
  The SDK's toolchain file gives programs built on the host the same flags. `CLANG HELLO.C -o HELLO.EXE` builds a
  program with nothing more.
- **One copy of each program.** DOS has no links, and LLVM's tools take their role from their name. Each program is
  there once, under the name it is run by (`CLANG.EXE`; `LD.LLD.EXE`, which clang runs, in MinGW mode), and the other
  names are batch files: `CLANG++.BAT` runs clang with `--driver-mode=g++`, `LLD-LINK.BAT` runs lld with
  `-flavor link`.
- **Names without extensions.** LLVM finds and runs a program named without its extension with `.EXE` or `.COM`, as
  DOS runs it and Windows' LLVM does with `.exe`.

The tools are built by `sdk-llvm` and the tree is staged by `StageDev.cmake`, which copies only what changed, so that
the images are only made again when `\DEV` changes.

### D117: GNU make on DOS64's API, one command at a time

2026-12-18. The SDK's make is GNU make 4.4.1, imported in `third_party/make` and installed as `\DEV\BIN\MAKE.EXE`:
it is the make programs' makefiles are written for, and its DJGPP code already runs commands one at a time with
COMMAND.COM as the shell. DOS64's patch (`apps/make/patches`) adds DOS64 beside its POSIX, MS-Windows and MSDOS code,
and DOS64's layer (`apps/make/dos64.c`) gives, on DOS64's API, what POSIX gives elsewhere: a file's status and time,
directories, wildcards, temporary files, the current directory and the running of commands. No POSIX is added
(D111).

- **One command at a time.** DOS64's EXEC runs a program to its end, so make takes a command's status as soon as it
  starts it, as on DJGPP, and `-j` falls back to one job. The jobserver, output synchronisation, archive members,
  loadable objects and Guile are left out.
- **COMMAND.COM is the shell.** `SHELL` comes from `MAKESHELL`, then `COMSPEC`. A line with the shell's characters,
  or whose first word is no `.EXE` or `.COM` program (one of COMMAND.COM's commands, a batch file), runs as
  `COMMAND.COM /C line`, unchanged; other lines run directly. A makefile's `SHELL=/bin/sh` is taken only when that
  shell is found, by its path or by its name along `PATH`, as on DJGPP; a Bourne shell, if there is one, gets lines
  as on POSIX.
- **Each command in a shell of its own.** DOS64's current drive and directory are the system's, as DOS's were: make
  puts them back after each command, so that a recipe's `CD` does not move make, and at its end, after `-C`.
- **No pipes, signals or exec.** `$(shell)` sends its command's output to a temporary file and reads it when the
  command ends. Ctrl-C, whether it ends make's command or reaches make itself, which stops at its next command, does
  what SIGINT does elsewhere: the targets being made are deleted and make ends with 130. A remade makefile makes make
  run make again and end with its status.
- **Names without case.** Make compares file names without regard to case, as DOS's file systems do: `hello.c` in a
  makefile and `HELLO.C` on the disk are the same file. clang on DOS64 takes an extension in small letters for the
  same reason, so that `HELLO.C` is C and not C++.
- **DOS64's tools by default.** `CC` is `clang`, `CXX` `clang++`, `AR` `llvm-ar`, `AS` `clang -c`, `LD` `ld.lld` and
  `RM` `del /e /q`; `-lNAME` is also looked for in `\DEV\LIB`.

`\DEV\SAMPLES` has a makefile for the C and C++ samples.

### D118: NASM is built with ISO C only, under its own license

2026-12-18. The SDK's assembler is NASM 3.02, imported in `third_party/nasm` and installed as `\DEV\BIN\NASM.EXE`
and `NDISASM.EXE`. Its release carries the sources its build makes with Perl, so the SDK builds it with no tools but
clang, as NASM's own makefiles for MSVC list its files.

- **ISO C only.** DOS64's configuration (`apps/nasm/config/config.h`) declares ISO C's headers and functions and
  clang's builtins and attributes, and none of POSIX's (D111). NASM then takes its portable ways: a file's size by
  seeking, files read rather than mapped, paths as given. One patch keeps it from calling `fileno()` where it has
  none; the C library gains ISO C's `FILENAME_MAX` and `FOPEN_MAX`, which NASM uses.
- **DOS's paths.** NASM's paths are MS-DOS's: `\`, `/` and a drive's `:` separate directories.
- **NASM's license.** DOS64's files for NASM, its configuration, build and patch, are under NASM's BSD-2-Clause, as
  DOS64's patches to DOSBox are under its GPL and those to LLVM under Apache-2.0, so that NASM stays under its own
  license.
- **COFF objects.** `NASM -f win64` makes the COFF objects clang and lld link into DOS64's programs, with the
  Microsoft x64 convention: `\DEV\SAMPLES\HELLOASM.ASM` is a `main` that calls the C library.

### D119: ninja runs one command at a time, as Windows runs them

2026-12-18. The SDK's ninja is ninja 1.13.2, imported in `third_party/ninja` and installed as `\DEV\BIN\NINJA.EXE`.
DOS64's patch (`apps/ninja/patches`) adds DOS64 beside ninja's POSIX and Windows code, and DOS64's port gives its
subprocesses and its jobserver client on DOS64's API. DOS64's files for ninja are under ninja's Apache-2.0, as
D118's are under NASM's license.

- **Windows' paths.** Paths are Windows': `\` and `/` separate, and paths in commands are quoted as Windows quotes
  them, which DOS64's C library splits.
- **One command at a time.** DOS64's EXEC runs a program to its end, so a subprocess runs when ninja waits for one,
  with its standard output and error in a temporary file that becomes its output. ninja guesses one job, so that
  the command it shows is the one running, and has no jobserver client.
- **Commands as on Windows.** A command whose first word is an `.EXE` or `.COM` program runs directly, as ninja runs
  commands with CreateProcess on Windows; any other, one of COMMAND.COM's commands or a batch file, runs as
  `COMSPEC /C` command. The current drive and directory, which are the system's, are put back after each command,
  and after `-C` when ninja ends.
- **The console.** The status line is written over in place, padded with blanks to the screen's width, as DOS64's
  console takes no ANSI escapes.
- **Ctrl-C** stops the build, as an interruption.

ninja takes the time a command starts from a lock file it makes anew: an existing empty file opened with
truncation now gets the time it is made again, as DOS's create gives it.

### D120: libuv on DOS64 has no poller: what it waits for is ready

2026-12-18. CMake runs programs, reads their output and times them through libuv, which it bundles
(`third_party/cmake/Utilities/cmlibuv`). DOS64's libuv (`apps/cmake/libuv`) keeps the parts all platforms share and
puts a layer of its own in place of the Unix and Windows ones, on DOS64's API without POSIX (D111). It gives what
CMake uses: the loop, timers, idle, prepare, check and async handles, signals, pipes, TTYs, processes and file
requests. Networking, directory reading and threads are left out: thread types are placeholders, as in CMake's
bootstrap. DOS64's files for libuv are under libuv's MIT license, as D118's are under NASM's.

- **Nothing to poll.** DOS64's EXEC runs a program to its end, so when `uv_spawn()` returns the process has ended and
  its output is written: a loop has only a queue of what is ready to be called back. A pass runs the due timers,
  the requests done, the idle and prepare handles, the reads, the ended processes' exits, async sends and signals,
  the check handles and the closed handles; with nothing ready it sleeps until its next timer.
- **Pipes are files.** A pipe is a temporary file with two handles, duplicates of one open file so that both see its
  size; the pipe keeps how far it was read and puts the shared position there before a read, and at the end before a
  write. A read gives what is there and then the end of the file, which is right because the writers have ended.
  The file goes with the last of its ends. CMake's process chains, a program's output read by the next, work so.
- **Processes.** A program is found as COMMAND.COM finds it, with `.EXE` or `.COM` added, and a batch file runs with
  `COMSPEC /C`. Its standard handles are redirected as asked, to `NUL` when ignored, and its working directory is
  entered; the parent's handles, current drive and directory are put back. A process cannot be killed: it has ended.
- **Signals.** Ctrl-C is SIGINT, whether it comes while the parent runs or ends a child, as a console's programs all
  get it elsewhere.
- **Files.** Requests are done at once: without a callback their result is returned, with one it is called back from
  the loop. `uv_stat_t` takes POSIX's file kinds in `st_mode`, which its users read; links give `UV_ENOTSUP`.

`UVTEST.EXE` checks the loop, processes, a chain of two programs, working directories and file requests.

### D121: The C++ library has wide characters

2026-12-18. LLVM libc now gives `<wchar.h>`'s functions, so libc++ is built with wide characters
(`LIBCXX_ENABLE_WIDE_CHARACTERS`), where D030 left them out: `std::wstring`, wide streams and conversions work in
DOS64's programs, as CMake's sources need. The C library adds the two libc++ calls that were missing, `fputwc()` and
`swprintf()`, which LLVM lists as experimental; `fputwc()` builds with a patch that names the assertion header it
uses. Wide characters are UTF-32, as `wchar_t` has 32 bits (`-fno-short-wchar`).

### D122: Programs change their environment with dos64_setenv

2026-12-18. ISO C reads the environment (`getenv()`) but does not change it, and POSIX's `setenv()` is not DOS64's
(D111). The C library gives `dos64_setenv(name, value)`, declared in `<dos64/stdlib.h>` as D114's extensions are:
it sets a variable, or removes it when the value is NULL. Names compare without regard to case, as DOS's do. The
change is `getenv()`'s, through LLVM libc's environment manager, and the children's: the PIB's environment block is
made anew in the C library's memory, which EXEC copies for a program given no environment of its own. The first
block, the PIB's, is not written over, as the strings `getenv()` gave point into it. kwsys, and so CMake, sets
variables with it.

### D123: The SDK has its own triple, x86_64-pc-dos64

2026-12-18. Supersedes D006's triple. SDK programs, DOS64's LLVM and the runtimes are built for `x86_64-pc-dos64`, not
`x86_64-w64-windows-gnu` with Windows' macros taken away. LLVM learns the `dos64` operating system
(`sdk/llvm/patches/0004-dos64-triple.patch`): its object format is COFF, and as DOS64's programs follow Windows x64's
ABI and the GNU conventions for COFF that MinGW uses (`__main`, `___chkstk_ms`, the Itanium C++ ABI), LLVM's
predicates take it for Windows with the GNU environment, never MSVC's, but not for MSVCRT: its C library is LLVM's.
clang gets a DOS64 target (`__DOS64__`, none of Windows' or MinGW's macros, a 32-bit `wchar_t` and `wint_t`, MinGW's
80-bit `long double`) and a DOS64 toolchain (`sdk/clang/overlay/lib/Driver/ToolChains/DOS64.cpp`): DWARF exceptions
(D029), the sysroot's headers, libc++'s first in C++, and links through lld's GNU mode with `crt1.o` or `dllcrt1.o`,
the C++ libraries, `-lc -lm -ldos64` and the builtins. The sysroot is `--sysroot`'s, or the directory above clang's,
which is `\DEV` on DOS64, so the self-hosted clang needs no configuration file. libunwind and compiler-rt's builtins
take DOS64 where they took Windows x64 for its registers, calling convention and COFF.

The system's clang does not know the triple, so the build makes clang and lld for the host from the same patched
sources (D124), and everything the SDK builds uses them; LLVM's build for DOS64 runs their TableGen. The toolchain
file finds them through `DOS64_SDK_BIN`.

### D124: One DOS64 toolchain builds everything, made before the build is configured

2026-12-18. The loader, the kernel and its drivers, and every program and library, are compiled by DOS64's clang for
`x86_64-pc-dos64` (D123), not by the system's clang for `x86_64-unknown-windows-gnu`. The compiler of a CMake build is
chosen when it is configured, so the target build makes the toolchain before its `project()`:
`cmake/Dos64Toolchain.cmake` prepares LLVM's sources with DOS64's patches to llvm, clang and lld, then builds and
installs clang, lld and clang's headers in `DOS64_TOOLCHAIN_DIR`, `build/toolchain` by default, which every build
directory shares, compiled by the host's clang and lld; the SDK uses it too, rather than building its own for each,
through `<build>/sdk/host`, a link to it, so that its projects' compiler path stays the same wherever the toolchain is,
and passes LLVM's build for DOS64 the toolchain's TableGen by name, as LLVM keeps the paths of its host tools in its
cache. The toolchain files take the compiler from the directory rather than with `find_program()`, whose cached answer
would outlive a change of directory. It is made again only when LLVM's commit, a patch or an overlay of those three, or
the script changes, which also configures the build again; a lock keeps two configurations from making it at once. The
first configuration takes as long as a build of clang and lld.

The loader is an EFI application, but it is built for `x86_64-pc-dos64` rather than LLVM's `x86_64-unknown-uefi`: UEFI's
target follows MSVC (`lld-link`'s options, CodeView debugging information), while the loader keeps the same compiler,
linker mode and DWARF as the kernel, and needs only Windows x64's calling convention, which both give. The freestanding
builds take `-nostdlibinc`, so that clang's DOS64 toolchain adds only its own headers, and `-nostdlib`, so that it links
neither the SDK's start-up code nor its libraries; the targets' `--subsystem` and `--entry` come after the toolchain's
and are the ones lld keeps. The MinGW target had also searched the host's MinGW-w64 headers, which hid that `lib/usb`
included `<string.h>`; freestanding code takes `<base/string.h>` instead.

### D125: CMake is ported with its own build, without the network or archives

2026-12-18. CMake 4.5.1 (BSD-3-Clause, the `third_party/cmake` submodule) is built for DOS64 by its own CMakeLists,
as an SDK program, from a copy of its sources with DOS64's patches (`apps/cmake/patches`) and libuv's
(`apps/cmake/libuv`, D120); only the `cmake` program is built, and it is installed as `\DEV\BIN\CMAKE.EXE` with its
modules and templates in `\DEV\SHARE\CMAKE`, where it looks for them from its own directory. The bootstrap build was
tried first and set aside: it lacks `--version`, `--build` and `--install`, and finds its modules at a fixed path.

What CMake bundles is built for DOS64 but curl and nghttp2, its network features, which DOS64 has no sockets for yet:
`file(DOWNLOAD)` and `file(UPLOAD)` say so. libarchive was left out at first; it is ported since, with bzip2, zstd and
liblzma (D127). zlib is built without
its gzip file functions, which are POSIX's `open()` and `read()`; the one CMake uses, compressing a file, is made with
`deflate()` and ISO C's streams. expat takes its hash salt from the `RANDOM$` device. kwsys has no processes: programs
run through libuv. kwsys and CMake take DOS paths, as on Windows: drive letters with a working directory each, `\` as
well as `/`, names compared without regard to case and normalized to their case on disk, `;` between the directories of
`PATH`, `.EXE` programs, and backslashes in output paths. CMake finds itself from the PIB's program path and reads the
environment from the PIB's block. A file lock always succeeds, as DOS64 runs one program at a time. There are no
signals, and nothing is loaded at run time. The rest is DOS64's calls in place of POSIX's.

CTest is built too and installed as `\DEV\BIN\CTEST.EXE`. It runs tests through libuv, as CMake runs programs, so a test
runs to its end before CTest goes on: a time limit cannot stop it, and DOS64 has no job server for CTest to join.
Submitting and uploading to a dashboard need the network, which this CTest does not have, and say so.

### D126: The console drops ANSI escape sequences, and ANSI.SYS carries them out

2026-12-18. Programs made for terminals, CMake's coloured messages among them, write ANSI escape sequences. As on
MS-DOS, the console does not carry them out by itself: it reads ESC [, the parameters and the final byte, and drops the
sequence, so that it does not show as text; an ESC that starts no sequence shows, with the byte after it, and control
characters act within a sequence. `DEVICE=ANSI.SYS` (or DEVLOAD) loads the driver that carries them out: it installs a
filter of the console's output (`dos64k_set_console_filter`, driver ABI 2) that gets each byte written to CON, reads the
sequences with its parser, `lib/ansi/src/parser.c` (in `apps/ansi` until LOCK used it too, D154), which is unit tested
on the host, and acts on the screen and the keyboard through new kernel exports (`dos64k_screen_*`,
`dos64k_keyboard_stuff`). It takes what ANSI.SYS took (cursor position and moves, saving and restoring it, erasing the
screen and lines, colours and attributes, the cursor position report, key reassignments read and ignored) and the bright
and default colours of later terminals. Native programs ask whether it is loaded with `DOS64_SYS_CONSOLE_ANSI`
(`dos64_console_ansi()`), as DOS programs ask INT 2Fh AX=1A00h; CMake takes the console for a colour terminal then.

### D127: libarchive is ported with a DOS64 layer of its own, as it has for Windows

2026-12-18. libarchive, as CMake bundles it, is built for DOS64 with bzip2, zstd and liblzma, so that CMake's `tar`
and archive commands and CPack work. Its own POSIX code needs `open()`, `stat()` and the like, which the SDK does not
have (it is ISO C and DOS64's calls). So libarchive gets a DOS64 layer, as it has one for Windows
(`archive_windows.h`): `archive_dos64.h` and `archive_dos64.c` give it file descriptors that are DOS64's handles, a
`struct stat` with what DOS's directory entries record, and POSIX's open, read, write, seek, close, stat and unlink on
DOS64's calls. DOS64 frees a file's clusters when it is deleted even while it is open, so the layer holds back the
deletion of an open file, which libarchive does to its temporary files, until it is closed. Temporary files go where
`%TEMP%` says, as on DOS (`C:\DOS\TEMP` for those who set it), or `%TMP%`, or else in the current directory. Random
bytes come from `RANDOM$`.

Reading files from disk (`archive_read_disk_dos64.c`) and extracting them (`archive_write_disk_dos64.c`) are written
for DOS64 in place of the POSIX and Windows ones. Directories are walked with DOS64's find calls, and a root may be a
wildcard pattern. DOS has no links, owners or devices: every file read is a regular file or a directory owned by user
and group 0, programs (`.COM`, `.EXE`, `.BAT`, `.BTM`) are marked executable, and the read-only, hidden and system
attributes are libarchive's file flags. When extracting, a file without write permission becomes read-only, a hard
link becomes a copy of the file it names, and symbolic links, devices, FIFOs and sockets are skipped with a warning.
Paths are made DOS's: `\`, and `_` for the characters DOS names cannot hold. A directory's times are set when the
archive is closed. The archive being read cannot be recognized among the files extracted, as DOS files have no inode
numbers. Filtering through an external program, such as `gzip` or `lrzip`, is not possible: a program runs to its
end, so data cannot stream through it. The filters that libarchive has itself (gzip, bzip2, xz, lzma, zstd and
others) work. Names are UTF-8 in archives, as they are on DOS64. zstd and liblzma are built without threads, as
DOS64's are cooperative.

CPack is built with libarchive and installed as `\DEV\BIN\CPACK.EXE`. Its archive generators (ZIP, TGZ, TXZ, TZST,
7Z and the others libarchive writes) work. The generators that run another program (NSIS, WiX, Inno Setup, NuGet and
IFW) find nothing to run, and RPM, which needs `rpmbuild`, is left out as on Windows.

### D128: NIC drivers are loadable modules on a Linux-like interface over a small kernel ABI

2026-12-18. Network card drivers are loadable `.SYS` files, loaded with `DEVICE=` or `DEVLOAD`, never part of
`DOS64.SYS`. As D031 has it, they import only what `<dos64/driver.h>` declares. Its ABI 3 adds:
- PCI functions: configuration space, BARs, enabling, and claiming a function so two drivers never drive it;
- DMA memory: physically contiguous and below 4 GiB, and the physical address of any mapped memory;
- interrupts through MSI-X or MSI on the vectors 0x70-0x7F, else a PCI card's INTx line where ACPI's `_PRT` routes
  it, a vector of the driver's own, or a GSI routed through the I/O APIC (D145); polling only where none is had;
- deferred work and periodic timers, which run when the kernel waits or a system call returns;
- network interfaces (`dos64_net_device`): the kernel names each card `ethN`, applies its NET.CFG link section, opens
  it, copies the frames it receives to the stack, and queues up to 16 frames while the card has no room to send.

The Linux-like interface the roadmap asks for is a library compiled into each driver (`drivers/net/linux`), not
kernel code. It is DOS64's own implementation of the names Linux's network drivers use, written from their
documentation: `net_device` and `net_device_ops`, `sk_buff`, NAPI, `pci_driver` with its ID tables and probing,
`pci_iomap` and `ioread`/`iowrite`, `dma_alloc_coherent` and `dma_map_single`, `request_irq`, timers, work, and
`module_pci_driver()`, which makes `DriverEntry`. The `<linux/...>` headers include it, so a driver ported from Linux
changes little. Only drivers whose license fits GPL-3.0-or-later can be ported (GPL-2.0-or-later or dual-licensed);
the others are written anew on the same interface from the cards' documentation. Keeping the kernel's ABI small and
plain C lets it stay stable while the library follows Linux.

DOS64 runs one thing at a time, so spin locks only turn interrupts off, and NAPI polls, timers and work run as
deferred work, one at a time. Socket buffers are one physically contiguous piece each, so a streaming DMA mapping is
the buffer's physical address. DOS64 is LLP64: `long` is 32 bits, where Linux's is 64, so ported code that keeps
addresses or 64-bit masks in `long` must change; `BIT()` and `GENMASK()` are 64 bits wide.

NET.CFG, in the root of the boot drive (in `\DOS64` since D140), keeps the network's configuration in Novell's form,
parsed by `net/core` and read when the first card is registered: Link Driver sections by the driver's name (`VIRTIO`,
`E1000`, or `AUTO` for any), with `NODE ADDRESS` and `MTU`, and a Protocol TCPIP section with a fixed address or `DHCP`,
the netmask, the router, up to three DNS servers, the domain and host names, and the link it binds to. Without the file
every card is used, by DHCP.

### D129: The kernel runs net/core's stack, and the network's syscalls are group 0x0C from 0x40

2026-12-18. The TCP/IP stack is `net/core`'s, an object without a heap or globals that the host's tests drive as well.
The kernel runs one (`net/core/ipstack.c`) over the cards drivers register:
- frames come in from the drivers' deferred work, and go out through the interface's transmit queue;
- the stack ticks every 100 ms from deferred work, for ARP's retries and ageing;
- a card is configured when it registers, from NET.CFG's Protocol TCPIP section that binds to it (D140). An address
  of DHCP starts the DHCP client on it, which renews the lease and gives the address back when the card goes away.

The stack sets Don't Fragment on what fits the MTU, as TCP keeps to its MSS; what is larger goes in fragments, and
fragments that come in are put together (D315). ICMP answers echo requests, except to broadcasts, and hands replies and
the errors about echo requests to the program that waits for them.

Programs reach the network through group 0x0C from function 0x40, after the mouse's:
- `DOS64_SYS_NET_INTERFACE` describes an interface (its card, addresses, link and counters), for IPCONFIG;
- `DOS64_SYS_NET_ECHO` sends one echo request and waits for its reply, an error or the timeout, for PING, which
  shows them as Microsoft's TCP/IP's PING does.
- `DOS64_SYS_NET_RESOLVE` gives a host name's IPv4 addresses from DNS: NET.CFG's DNS servers and domain, or else the
  DHCP lease's. One lookup runs at a time and the program waits for it; answers are cached for their TTL.

Sockets come next in the group. Addresses are 32-bit numbers in host order in the syscalls.

### D130: Sockets are DOS64 system calls of their own, not BSD's

2026-12-18. Programs reach TCP and UDP through sockets that are system calls of group 0x0C, from 0x50, with libdos64's
`dos64_socket()`, `dos64_connect()`, `dos64_send()`, `dos64_receive()` and the rest. The SDK stays ISO C and DOS64's
API, so there is no `<sys/socket.h>`; a port that needs BSD sockets writes its few calls on these.

A socket belongs to the program that made it, and the kernel closes it when the program ends. A call waits in the
kernel, which runs the stack and the drivers meanwhile, until it can be done. A socket can be set not to wait
(`DOS64_E_WOULD_BLOCK`), or to wait at most a time (`DOS64_E_TIMED_OUT`); Ctrl-C stops any wait
(`DOS64_E_INTERRUPTED`). A stream's send waits until all the program's bytes are queued; a receive gives what has
come, and 0 at the end of the stream. A UDP socket keeps 256 KiB of datagrams until they are read, and a connected one
takes only its peer's. `DOS64_SYS_NET_POLL` waits for any of several sockets, and a connect that does not wait says
it is done by making its socket writable. The new error codes (refused, reset, timed out, not connected, address in
use, host unreachable, interrupted) map to the C library's errno values through `dos64_to_errno()`.

### D131: The SMB redirector gives shares drive letters, through drivers/smb's client and volume

2026-12-18. `NET USE X: \\server\share` connects a share and gives it a drive letter. Each drive has its own connection,
made by the redirector, in the kernel at first and now the loadable `SMB.SYS` (`drivers/smb/smb.c`, D147):
- the server is resolved by DNS, or given as an address;
- a TCP connection goes to its port 445;
- an SMB2 session logs on as the user given, or anonymously, and the share's tree is connected;
- `drivers/smb`'s smbfs makes the tree a volume of `lib/fs`'s driver interface, which a new kind of drive,
  `DRIVE_NETWORK`, holds instead of a block device.

The VFS serves the volume as any other; locking, sector IOCTLs and the block cache leave it out. The volume, and with
it the connection, goes when the drive is disconnected; with files open on it the disconnection is refused, or with
force the volume stays until they are closed.

The client (`drivers/smb`) is written from Microsoft's MS-SMB2 and MS-NLMP:
- dialects 2.0.2 to 3.0.2, one request at a time, at most 64 KiB moved by a READ or a WRITE;
- NTLMv2 in SPNEGO, with a MIC, without key exchange, so messages are neither signed nor encrypted. A server that
  requires either is refused (`DOS64_E_NOT_SUPPORTED`), which Samba's and Windows' defaults for shares outside a
  domain controller do not; signing is a later step.

smbfs gives each path a number, as `lib/fs` names entries by numbers. It lists a directory whole and keeps the listing
for two seconds, as looking a path up lists each directory on the way, until something is changed through the volume.
Times are UTC, which DOS64 takes as its local time, having no time zone. Long names the server gives no 8.3 name, as
Samba gives none, get an alias the way Windows makes them (`fs_alias_make()`), unique in their directory in the order
the server lists it; a name that is 8.3 but for its case is its own alias in upper case.

NET USE's failures are MS-DOS's network errors: 53 when the server cannot be reached, 65 when it refuses the logon, 67
when the share does not exist, 85 when the letter is taken.

Later the same day, for NET LOGON, LOGOFF and TIME: the kernel keeps one logon, a user, domain and password, which
NET USE takes when it is given no user, as the MS Network Client's workstation logon did; it is kept in memory only,
never saved. Logging off forgets it and disconnects every network drive, refusing while files are open on one unless
forced. NET TIME asks a server for its clock with a connection that only negotiates (`smb_negotiate()`): SMB2's
NEGOTIATE response carries the server's time, so no logon is needed.

NET VIEW and NET PASSWORD (calls `0x0C4B` and `0x0C4C`) open a session of their own, as the given user or NET LOGON's,
and call the server through DCE/RPC on its IPC$ pipes (`drivers/smb`'s rpc.c): SRVSVC's NetrShareEnum lists the shares,
and SAMR's SamrUnicodeChangePasswordUser2 changes a password, the new one encrypted with RC4 under the old one's NT
hash, and the old hash with DES under the new one's. NET VIEW without a computer would list the workgroup's, which
needs the browser service over SMB1 or NetBIOS; DOS64 has neither, and says so. A changed password of the logged-on
user becomes the logon's.

### D132: Packet channels give the VDM raw Ethernet frames under an address of its own

2026-12-18. DOS programs that use the network bring their own TCP/IP stack, which speaks to a packet driver or an
NE2000 card in raw Ethernet frames. The VDM gets those frames from the kernel through packet channels (calls
`0x0C60` to `0x0C63`):
- a channel is opened on a card, and has its own MAC address: the card's, locally administered, with its fourth
  byte changed by the channel's number. A DOS stack then gets its own address from DHCP, and never shares DOS64's;
- it receives the frames sent to its address, and every broadcast and multicast, in a queue of 32 frames that loses
  the oldest when full. It is polled: the VDM takes frames when its emulation runs;
- frames between a channel and DOS64's stack, or between two channels, are handed over in the kernel, since a card
  does not give back what it sends. A DOS program can reach DOS64's own address;
- a card is promiscuous while a channel is open on it, through a new device callback, `set_promiscuous` (driver ABI
  4), which the Linux interface maps to `IFF_PROMISC` and `ndo_set_rx_mode`. A card without it, as virtio-net, already
  receives every frame. DOS64's stack still takes only its own frames;
- a channel belongs to its program, closed when it ends, and stops when its card goes.

Sharing the card's own address was rejected: the DOS stack's DHCP would get DOS64's lease and its address, and every
frame would need sorting by IP address and port between the two stacks.

### D133: The VDM has a packet driver of its own, and its NE2000 uses a packet channel

2026-12-18. DOS network programs reach a card through a packet driver (FTP Software's specification 1.11), usually the
card's own TSR on an NE2000 or the like. The VDM gives them one built in, on INT 60h (`[ethernet] pktdrvint`), so that
they need no card's driver, as DOSBox gives IPX:
- it has the basic functions and the extended ones a channel allows: parameters, receive modes, statistics and an
  empty multicast list. It cannot be terminated, nor take another address;
- it opens a packet channel (D132) on DOS64's first card the first time a program asks for a type or sends, so that
  the card is promiscuous only for programs on the network; the channel goes when the VDM ends;
- frames are taken from the channel on each emulated millisecond and given to the receivers from IRQ 10, whose
  handler saves the registers, calls each receiver twice, for a buffer and with the frame, and ends the interrupt, as a
  card's driver does from its own. DPMI programs get them through the host's reflection of the IRQ;
- it is on by default (`packetdriver`); a program can turn it off in its settings.

DOSBox's NE2000 is built too, off by default as in DOSBox, for programs that bring their own card's driver. Its
frames go through a packet channel in place of slirp (patch 0024), and it takes the channel's address whatever its
`macaddr` setting says, since DOS64 gives frames the channel's address.

### D134: The Realtek RTL8125 driver is OpenBSD's rge(4), and both Realtek drivers use linux-firmware's microcode

2026-12-18. No emulator DOS64 is tested on (QEMU, VirtualBox, Bochs) has a Realtek RTL8125 or RTL8168, so their
drivers are tested on real cards only. Linux's r8169, which drives both, is GPL-2.0-only and cannot be ported (D128).
OpenBSD's rge(4), by Kevin Lo, is ISC-licensed and drives the RTL8125 family:
- `RTL8125.SYS` is rge ported to the Linux driver interface (if_rge.c 1.53), and its source keeps rge's ISC license
  and notice, as the libuv port keeps libuv's. It knows the 8125A, 8125B, 8125BP and 8125D by their revision bits,
  sets the chip and the PHY's parameters up as rge does, and drives one receive and one transmit ring of copied 2 KiB
  buffers with one interrupt vector, as RTL8139.SYS does. rge's 8126 and 8127, multiple queues, offloads, SFP and
  wake-on-LAN are left out;
- Realtek's microcode for the MAC and the PHY comes from linux-firmware's `rtl_nic` files, which Realtek lets be
  redistributed with its copyright notice. They are imported unmodified in `third_party/linux-firmware` and installed
  in `\DOS64\FIRMWARE\rtl_nic` with the notice, under their own names, so that a newer file from linux-firmware can
  replace one. rge's own files, in another format, are not used;
- a file is a program of reads, writes, masks, tests, jumps and delays on the PHY's registers, or on the MAC's after a
  switch, paged by register 0x1F. `drivers/net/realtek/firmware.c` checks the file (its checksum, and that every jump
  stays in it) and runs it with the driver's register access, before the PHY's parameters are set, where Linux runs
  it. Without the file the chip is driven as the system's firmware left its microcode;
- drivers read files with `dos64k_read_file()` (driver ABI 5), whose relative paths are from the boot drive's
  `\DOS64`, and the Linux interface's `request_firmware()` reads from `\DOS64\FIRMWARE`.
- `RTL8168.SYS` is written from Realtek's RTL8111/RTL8168 datasheets, as the BSD re(4) drivers carry an advertising
  clause: rings of C+ descriptors, the revision from TxConfig's XID bits, and linux-firmware's file for the 8168D and
  later run as RTL8125.SYS runs its own, the PHY reached through PHYAR, or through its OCP window from the 8168G on.
  Realtek's other per-revision PHY tuning is left out. It has never run: no emulator has the chip and none was at
  hand, so it keeps to what every revision shares.

### D135: Drivers announce their cards, ISA cards come from the command line, and drivers take ISA IRQs

2026-12-18. A driver says on the console what it took as it loads, as DOS drivers did, unless its command line has
`/Q`: the interface, the card's name and address, then its bus, the I/O ports and memory it uses, and its interrupt
(MSI-X, MSI, an IRQ, or polled). The Linux interface prints it when a card's interface is registered, from the BARs the
driver mapped (`pci_iomap()` and `pci_resource_start()`), the interrupt `request_irq()` got, and the name the driver
gives in `net_device.dos64_card`, which the drivers take from their ID tables. `dos64k_print()` writes the line to the
console and the log, and `dos64k_format()` gives drivers the kernel's formatting, as they have no C library (driver
ABI 5).

ISA cards have no IDs to find them by, and probing ports can upset other ISA hardware, so an ISA card is only looked
for where the driver's command line says: `/IO:port` (hexadecimal) starts a card and `/IRQ:n` after it gives its
IRQ, and several pairs give several cards, each its own interface. Without `/IRQ:` the card is polled every
millisecond. `dos64k_isa_interrupt()` routes an ISA IRQ to a driver's handler, run in the interrupt, as ACPI's
overrides say, and refuses an IRQ the kernel or another driver has.

NE2000.SYS drives the NE2000 and its clones on both buses: PCI ones (the RTL8029 and others) by their IDs, ISA ones from
the command line. Its frames go through the card's memory by remote DMA with string I/O, one frame sent at a time.
The DP8390's receive count includes a checksum only where the card keeps one, so the driver passes the frame with the
count's bytes, as Linux's does, and IP and ARP go by their own lengths.

### D136: VMXNET3.SYS is OpenBSD's vmx(4)

2026-12-18. VMware publishes no datasheet for its paravirtual vmxnet3, and Linux's vmxnet3 is GPL-2.0-only (D128), so
`VMXNET3.SYS` is OpenBSD's vmx(4) (if_vmx.c, ISC license, by Tsubai Masanari) ported to the Linux driver interface,
its source keeping vmx's license and notice, as RTL8125.SYS keeps rge's (D134). It keeps vmx's shared structures,
commands, descriptors and generation bits, for one queue with copied 2 KiB buffers and one interrupt vector the
device masks itself, and leaves out vmx's offloads, RSS, LRO and multicast table (every multicast group passes).

### D137: No IPv6

2026-12-18. DOS64's network stack is IPv4 only: the user decided that IPv6 will not be supported, so M15 no longer has
an IPv6 task, and net/core, the socket calls and the programs keep to IPv4 addresses.

### D138: Loadable drivers for USB devices, and USBNET.SYS

2026-12-18. The kernel's USB core takes hubs, HID and mass storage itself; any other interface can now go to a
loadable driver (driver ABI 6). A driver registers a `dos64_usb_driver` with `dos64k_usb_register()`, and is offered
each interface no driver took: those the core set aside before it registered, and each one of a device plugged in
later, so that a driver can stay loaded with no device there. Taking an interface puts an instance in the device's
list, and the driver's disconnect is called when the device goes away, before the controller forgets it. Drivers use
the core's own transfers: control, bulk or interrupt transfers waited for, and listening, which keeps an IN endpoint
transferring and calls back, in the interrupt, with each transfer's data.

`USBNET.SYS` is the first: RNDIS devices (QEMU's usb-net, Android's USB tethering), written from Microsoft's Remote
NDIS specification. It stays loaded with no device, and takes each RNDIS control interface, then the CDC data
interface after it, whose bulk endpoints carry the frames behind RNDIS's 44-byte header. A device that goes away
takes its interface down and has its memory freed without a crash: its listening endpoint reaches it only through a
slot the disconnect empties with interrupts off, and the freeing is deferred work queued after any poll already
queued. It drives CDC-ECM devices too: their address is a string descriptor their Ethernet functional descriptor
names, their data interface's endpoints are in its alternate setting 1, which the driver selects, and their frames
are bare. The USB core chooses a device's configuration without RNDIS when it has several, as Linux does, so that a
device with both comes up in the standard class. iPhones tether through Apple's USB Ethernet interface (FF/FD/01):
the core prefers the configuration that has it, and the driver selects its alternate setting 1, asks the iPhone for
its address and, each second, whether Personal Hotspot is on, and takes each frame from behind 2 bytes of padding.
The protocol's facts are from Linux's ipheth driver, GPL-2.0-only, whose code is not used. CDC-NCM devices, from
the CDC NCM specification, are addressed and selected as CDC-ECM ones are; while their data interface is in alternate
setting 0 the driver reads their NTB parameters and sets the largest block they send to a receive slot's 2048 bytes,
so a block holds one large frame or a few small ones. Received blocks are taken apart through the NTH16 header and
each NDP16 table it chains; each frame goes out alone in a block of its own, placed where the device's divisor and
remainder say. They are tested with a Linux NCM gadget on dummy_hcd passed through to QEMU, as QEMU emulates none.
Vendors' own adapters (ASIX, Realtek) have modules of their own (D139).

A driver's announcement (D135) starts on a line of its own, as one that comes when a device is plugged in can come in
the middle of the shell's line.

### D139: USB network modules share a common part, one module per vendor's family of chips

2026-12-18. USB Ethernet adapters with vendors' own protocols (ASIX's AX88772 and AX88179, Realtek's RTL8152 and
RTL8153) get a loadable module each, as OpenBSD and Linux have a driver each, so that `CONFIG.SYS` loads only what a
machine has: `ASIX.SYS`, `AX88179.SYS`, `RTL8152.SYS`. `USBNET.SYS` keeps the classes (RNDIS, CDC-ECM, CDC-NCM); iPhones
have `IPHETH.SYS`, which M24's pairing will join. Each module links the same common part, `drivers/net/usbnet/usbnet.c`,
with a file of its own that defines its `dos64_link_name` and a `usbnet_module`: whether it takes the classes, whether
it takes iPhones, and a table of the vendor and product IDs it takes, each with its chip. The common part finds the
device, sets up its bulk endpoints, keeps its bulk IN endpoint listening into a ring, polls it with NAPI, sends frames,
asks for the link each second, and frees everything on unplugging (D138); a chip gives the rest through a `usbnet_chip`:
its start (reset, address, PHY, receiver), the headers around frames in each direction, its receive filter and its link.
A chip is taken only on interface 0 of a device in its vendor configuration: a device the core sets to a CDC
configuration goes to `USBNET.SYS`.

Chips that batch frames send bulk IN transfers of many kilobytes. The kernel's listening, held to one page a
transfer, now takes up to a bulk endpoint's buffer: 64 KiB behind xHCI and 20 KiB behind EHCI. A chip says how
large its receive slots are, at most 16 KiB, and sets its batching to fit.

`ASIX.SYS` is written from Linux's asix driver, GPL-2.0-or-later, as OpenBSD's axe(4) carries Bill Paul's licence with
its advertising clause: its receiver takes frames behind 4-byte headers in transfers of at most 2048 bytes, a frame that
runs into the next transfer is dropped, and the PHY is asked about the link each second instead of the interrupt
endpoint.

`AX88179.SYS` is ported from OpenBSD's axen(4), ISC: its bulk IN batches are held to 14 KiB, below a 16 KiB receive
slot, and the medium mode is set by the link's speed as axen does.

`RTL8152.SYS` is ported from OpenBSD's ure(4), BSD-2-Clause: the chip is told its receive buffer is 16 KiB, so its
batches fit a slot, and a frame whose transfer would be a whole number of packets is sent a byte longer, as the common
part sends no zero-length packet.

`SR9700.SYS` drives CoreChip's SR9700 (`0fe6:9700`), written from Davicom's DM9601 datasheet and from what Linux's
sr9700 driver, GPL-2.0-only, read and not used, shows of how the SR9700 differs from the DM9601: it has neither an
MII nor a multicast filter, runs at 10 Mbit/s and half duplex only, and has its address in its registers, which it
loads from its EEPROM. Its registers are read and written with vendor requests 0, 1 and 3 (one register from wValue);
each received frame comes behind a status byte, which has bit 6 set, and its length with its CRC, and the frames of a
transfer follow each other; each sent frame goes behind its 2-byte length, one byte longer when the transfer would be
a whole number of packets. What touches the chip only through its registers, given as a bus of requests, and the
headers are in `sr9700chip.c`, which the host's unit tests compile with a fake of the requests. Two things the common
part gained for it: a chip may give a status() that the common part feeds from the interface's interrupt IN endpoint,
listened to through the same slot as the bulk one, so that the SR9700's link is the network status register its
interrupt endpoint sends when it changes (the register is read each second until a status has come); and a match may
name the interface the chip is with `USBNET_INTERFACE(n)` in its flags, as the SR9700's `0fe6:9702` has a CD of drivers
as interface 0 and the chip as interface 1. The receive slots hold 4 KiB, the most a full speed device's bulk endpoint
is listened to with behind OHCI and UHCI.

A chip takes frames for the address it is told, so NET.CFG's NODE ADDRESS reaches it through a set_address() of its
own, which the common part's `ndo_set_mac_address` calls: ASIX's AX88772 family, the AX88179, Realtek's chips and the
SR9700 have one. A chip without one (the AX88172) keeps its address, and the stack is told so; the classes' devices
take the host's address as they are given it. Before, every module took NODE ADDRESS without telling its chip, which
then dropped the frames sent to the new address.

### D140: NET.CFG configures each card with a Protocol TCPIP section of its own

2026-12-18. NET.CFG takes up to four Protocol TCPIP sections, each configuring one card, so that every card can have
an address of its own or DHCP. A section's `BIND` names its card by driver and, as Novell's NET.CFG does, by number
among that driver's cards: `BIND NE2000 #2` is the second NE2000 card, counted in the order the cards registered, and
`BIND NE2000` the first. A section without `BIND` takes the first card no `BIND` names and no earlier such section
took, so the single section older NET.CFG files have still configures the first card. A card no section configures
has no address, which the log says. Without a Protocol TCPIP section every card asks DHCP for its address, as
without the file. DNS servers, the domain and the host name come from the first section that gives them, else from
the first DHCP lease. The matching is `netcfg_find_tcpip()` in `net/core`, tested on the host. `#` starts a comment
only as the first character of a line, so that `#2` is BIND's. The stack already routes over several interfaces:
to the interface whose network has the destination, else through the first router.

NET.CFG moves from the root of the boot drive to `\DOS64`, with the system's other files, as `C:\DOS64\NET.CFG`;
the root is no longer read.

### D141: PCI finds ECAM through a host bridge's _CBA when there is no MCFG

2026-12-18. QEMU's `microvm` describes its PCIe host bridge only in the DSDT: a `PNP0A08` device whose `_CBA` is its
ECAM, with no MCFG table, and its configuration space is not reachable through ports 0xCF8 and 0xCFC. When MCFG gives
no ECAM for segment 0, the kernel, once the AML namespace is loaded, takes the first `PNP0A08` of segment 0 that has a
`_CBA`, its buses from its `_CRS` (else from `_BBN` to 255), and scans the buses again; no driver has started by
then. As Linux does, an ECAM base, MCFG's or `_CBA`'s, is the place bus 0 would have, whatever bus the range starts
at. On `microvm` with edk2's `MICROVM.4m.fd` and `pcie=on`, DOS64 then boots from an AHCI disk to the shell, with a
USB keyboard on xHCI, as `microvm` has no PS/2 controller.

### D142: VIRTIO.SYS drives virtio-mmio devices the ACPI namespace describes

2026-12-18. Loadable drivers find devices that are not on PCI through `dos64k_acpi_device()` (driver ABI 7): the present
devices with an ID, with the memory ranges and interrupts of their `_CRS`. `VIRTIO.SYS` takes, after its PCI cards, each
`LNRO0005` device whose registers hold virtio-mmio's magic and the network device's ID: version 2, which is virtio 1.x
with its 12-byte header, and version 1, the legacy one QEMU's `microvm` gives unless told
`virtio-mmio.force-legacy=false`, with 32 feature bits, no FEATURES_OK, each queue in one block whose used ring starts
on a page, given by its page number, and a 10-byte header. Each takes its interrupt on the GSI of its `_CRS`, routed
through the I/O APIC (D145; at first they were polled each millisecond). The glue announces such a device by its ACPI
path, memory and GSI. Tested on `microvm` (D141) with both versions: DHCP and PING with 1400 bytes.

### D143: SMB1 behind the same client, chosen by one NEGOTIATE

2026-12-18. drivers/smb's client speaks SMB1's NT LM 0.12 (MS-CIFS, MS-SMB) to servers that have nothing newer, behind
the calls the redirector, NET and DCE/RPC already use. Its first message is SMB1's NEGOTIATE offering NT LM 0.12 and
SMB2's wildcard, "SMB 2.???", as Windows clients send it: a server that speaks SMB2 answers in SMB2 with the wildcard,
and SMB2's own NEGOTIATE follows as message 1; one that speaks only SMB1 picks NT LM 0.12, and each call goes to
`smb1.c`, the dialect then given as 0x0100. NTLMv2 logs on through extended security and SPNEGO, as for SMB2, or, with a
server without extended security, by SESSION_SETUP's LMv2 and NTLMv2 responses to the challenge its NEGOTIATE gave, with
an NTLMv2 blob that has no target information (tested against Samba with `raw NTLMv2 auth`, which uses that logon when
the client does not ask for extended security). Servers that require signing were refused at first; they are signed for
now (D148). Files are opened with NT_CREATE_ANDX; READ_ANDX and WRITE_ANDX move at most 60 KiB, whose counts fit their
16-bit fields, which named pipes heed (a 64 KiB read, through the high count field, waits forever on Samba's pipes);
TRANS2 describes, changes and lists, its answer asked to fit one message. SMB1 names a directory to list it, and a
file's old and new names to move it to another directory, where SMB2 uses handles: the paths of the 32 files opened last
are kept. Renaming within a directory passes FILE_RENAME_INFORMATION through, with the new name alone. Tested against
Samba limited to NT1: NET USE, DIR, TYPE, COPY both ways matching byte for byte, MD, REN, MOVE, DEL, RD and NET VIEW.

### D144: XENNET.SYS drives Xen's netfront, from OpenBSD's xnf(4)

2026-12-18. `XENNET.SYS` drives Xen's paravirtual network device in an HVM guest, ported from OpenBSD's xen(4), xenstore
and xnf(4), ISC; the definitions of Xen's public interface it needs are written from Xen's MIT headers. It finds Xen
through CPUID's hypervisor leaves, installs the hypercall page through the MSR they name (a page of the driver's own
code, which Xen fills), maps the XenStore page and finds its event channel through the HVM parameters, and places the
grant table's first frame in a page of its own. A XenStore client, which waits for each answer while the driver loads,
reads each `device/vif`, grants the TX and RX ring pages and a page for each buffer, allocates an unbound event channel
to the backend, and connects through XenBus's states; frames are copied into granted pages, one request each. The
netfront's events come by interrupt, through Xen's callback on a vector of the driver's own and the shared info page's
pending bits (D145); at first the rings were polled each millisecond. Pages granted to the backend, or with a Xen frame
over them, are never given back. Tested under QEMU's Xen emulation on KVM (`-accel
kvm,xen-version=0x4000a,kernel-irqchip=split`, q35, OVMF and `xen-net-device`): DHCP and PING with 1400 bytes; without
Xen it says so and does not load.

### D145: Drivers take interrupts by vector or GSI, not by polling

2026-12-18. DOS64 runs one program at a time, so a driver that polls takes time from it whether or not anything
happens; drivers take interrupts wherever the hardware has them. Driver ABI 8 adds two ways, from the kernel's pool
of drivers' vectors (0x70-0x7F, which MSI and MSI-X use too): `dos64k_vector_interrupt()` gives a driver a vector of
its own, for a device that is told the vector itself, as Xen's event channel callback is; `dos64k_gsi_interrupt()`
routes a GSI through the I/O APIC, level or edge triggered and active low or high, as a device's `_CRS` says, which
`dos64k_acpi_device()` now gives with each interrupt. `XENNET.SYS` maps Xen's shared info page and sets
`HVM_PARAM_CALLBACK_IRQ` to its vector: the upcall clears vCPU 0's pending flag, takes the pending selector, and runs
the handler of each pending, unmasked port it bound, clearing its bit first; its event channel schedules the NAPI
poll, which looks at the rings once more after completing, for a response that came before their event indexes
moved. `VIRTIO.SYS`'s virtio-mmio devices use the GSI of their `_CRS` (47 on `microvm`). Polling is left only where
no interrupt can be had, and the log and the announcement say so: a virtio-mmio device whose GSI cannot be routed,
an ISA card given no IRQ, and a PCI card with neither MSI nor an INTx line `_PRT` routes.

PCI cards without MSI or MSI-X use their INTx line: its pin is looked up in the `_PRT` of the host bridge of its bus,
or of a bridge above it that ACPI describes with one; a bridge without one swizzles the pin by the device number onto
its own line on the bus above. A `_PRT` entry either gives the GSI, level triggered and active low as PCI lines are,
or names a link device, looked up from the bridge's scope upwards, whose `_CRS` gives the GSI with its trigger and
polarity (QEMU's q35 links are active high). Lines that share a GSI share a vector, and its dispatch runs each of
their handlers, which must quiet their own device, as the line is level triggered; the last one to go masks the GSI.
`dos64k_pci_interrupt()` returns 3 for INTx. On q35, an e1000, an NE2000 and an RTL8139 behind a bridge without
`_PRT`, all on GSI 22, each get DHCP and answer PING with 1400 bytes.

### D146: mbedTLS 3.6 in the SDK, with entropy from the processor and a TLS client over DOS64's sockets

2026-12-18. Programs get TLS and cryptography from mbedTLS (`third_party/mbedtls`, Apache-2.0 OR GPL-2.0-or-later,
taken as Apache-2.0 like the SDK's runtime), version 3.6, the long-term branch: mbedTLS 4 moved its cryptography into
TF-PSA-Crypto and dropped the classic primitives' interfaces that SMB signing wants; moving to it is for later. It is
built by its own CMake, which needs its `framework` submodule, with the SDK's toolchain; its configuration is the
default with `sdk/mbedtls/dos64_config.h` appended, which leaves out what needs POSIX (its sockets, its timers, file
reading, which lists directories, and PSA's key storage in files), and that configuration is installed as the
sysroot's `mbedtls_config.h`, so that programs see what the library was built with. libdos64 gives it what DOS64
does differently: entropy from RDSEED, else RDRAND (`mbedtls_hardware_poll`; a processor with neither gives none,
and mbedTLS then refuses to start rather than use a guessable seed), and milliseconds from `dos64_ticks()`
(`mbedtls_ms_time`). `libdos64tls`, `<dos64/tls.h>`, is the client programs use: TLS 1.2 and 1.3 over a connected
DOS64 socket, the server's certificate checked against a PEM file of root certificates, `\DOS64\CERTS\CACERT.PEM`
on the boot drive (`%COMSPEC%`'s, as there is no call for it) unless `%SSL_CERT_FILE%` names another, and its name
sent and checked; sessions can be resumed, as FTPS servers want for data connections, and a refused certificate's
reasons are told. `TLSTEST.EXE` runs mbedTLS's self-tests on DOS64 and connects: against OpenSSL's `s_server` on the
host (`tests/lemu/m15-network/start-tls-server.sh`), with a test CA, TLS 1.3 and TLS 1.2 verify, a wrong host name
is refused, and example.org answers.

### D147: The SMB client is SMB.SYS, a loadable network redirector

2026-12-18. The SMB client left the kernel, as the NIC drivers did (D128): `SMB.SYS` (`drivers/smb`) is the network
redirector, loaded by `DEVICE=` or `DEVLOAD`, never by NET. It compiles the client's sources in itself, with the parts
of lib/fs (its names and aliases), lib/nls and lib/base that smbfs needs, freestanding, without SIMD and without stack
probes, as the kernel is. Driver ABI 9 gives a redirector what it needs from the kernel:
- NET's system calls (DOS64_SYS_NET_USE to DOS64_SYS_NET_PASSWORD) stay the kernel's, and go to the one redirector a
  driver registered with `dos64k_redirector_register()`, with the program's arguments, which
  `dos64k_user_read()`, `dos64k_user_write()` and `dos64k_user_string()` reach; without one they fail with the new
  DOS64_E_NO_REDIRECTOR (280), which NET explains: the network client is not loaded;
- network drives: `dos64k_network_drive_add()` gives the redirector's volume, lib/fs's `fs_volume` built by the
  driver with its own operations, a letter, `dos64k_network_drive_remove()` takes it away, refused while files are
  open unless forced, and `dos64k_network_drive()` tells what a letter is;
- the kernel's TCP: `dos64k_tcp_connect()` by name or address, `dos64k_tcp_send()` and `dos64k_tcp_receive()`,
  which wait as the kernel's own calls do and give up after a time without progress, and `dos64k_tcp_close()`;
- the host's name, random bytes and the system's date and time.
The kernel no longer links the SMB client. The interface is not SMB's: an NFS or AFP client would be a redirector too,
one at a time.

### D148: SMB signing, on mbedTLS's primitives built for drivers

2026-12-18. Drivers cannot link the SDK's mbedTLS, which uses vector registers and the C library: the SDK also builds
`libmbedcrypto_driver`, mbedTLS's hashes, AES and its modes, and CMAC through its md and cipher layers, without PSA,
AES-NI or any SIMD, freestanding and without stack probes, with its memory from `dos64k_alloc()` through mbedTLS's
platform layer and its own `strcmp()`, the one C function the kernel does not export to drivers. Its configuration,
`<mbedtls/driver_config.h>`, is complete in itself, and a driver selects it with
`-DMBEDTLS_CONFIG_FILE=<mbedtls/driver_config.h>`, so it never mixes with the programs' configuration. The host's
tests build the same sources with the same configuration for the client's.

drivers/smb signs when the server requires it, once the session is set up; requests that set it up go unsigned:
- SMB 2.0.2 and 2.1: HMAC-SHA256 under NTLM's session key, its first 16 bytes in the header's signature, the
  SIGNED flag set; SMB 3.0 and 3.0.2: AES-128-CMAC under the key SP800-108 derives from it ("SMB2AESCMAC",
  "SmbSign"). Signed answers are checked, and one that does not check ends the connection.
- SMB1: the first 8 bytes of MD5 over the MAC key and the message, whose signature field holds a sequence number:
  the logon takes 0 and 1, each request the next even number and its answer the odd one after. The MAC key is NTLM's
  session key under extended security, and without it the session key and the NTLMv2 response, as Linux's CIFS
  client takes it.
- An anonymous or guest session has no key: it goes unsigned, as servers do not sign it, and the server says whether
  it takes that; NET VIEW's anonymous sessions are taken.

Tested against Samba with `server signing = mandatory`, which DOS64 refused before: with SMB 3.0.2 (AES-CMAC), SMB
2.1 (HMAC-SHA256) and SMB1, NET USE, DIR, COPY both ways matching byte for byte, DEL and NET VIEW work. Encryption
followed (D149).

### D149: SMB 3 encryption with AES-128-CCM

2026-12-18. SMB 3.0 and 3.0.2 sessions and shares the server wants encrypted are: NEGOTIATE offers the encryption
capability, a non-guest logon under 3.0.x derives the AES-128-CCM keys from NTLM's session key as the signing key is
(SP800-108, "SMB2AESCCM" with "ServerIn " for what the client sends and "ServerOut" for what it receives), and from the
SESSION_SETUP whose flags ask for it, or the TREE_CONNECT whose share flags do, every message is wrapped in a transform
header (0xFD 'S' 'M' 'B') and encrypted, the header's last 32 bytes authenticated with it and its nonce a counter.
Encrypted messages are not also signed. Encrypted answers are opened with the session's keys, and one that does not
check ends the connection. A guest's or an anonymous session has no keys: one the server wants encrypted is refused, as
Samba refuses an anonymous NET VIEW when it encrypts everything; after NET LOGON it works. SMB 3.1.1, with AES-GCM and
pre-authentication integrity, followed (D150). Tested against Samba with `server smb encrypt = required`: NET USE, DIR,
COPY both ways matching byte for byte, DEL, and NET VIEW after NET LOGON; Samba without encryption still serves as
before.

### D150: SMB 3.1.1, with pre-authentication integrity and AES-GCM

2026-12-18. NEGOTIATE offers dialect 3.1.1 after 3.0.2, with two contexts, 8-aligned after the dialects:
pre-authentication integrity, SHA-512 with a random 32-byte salt, and encryption, AES-128-GCM then AES-128-CCM. A
3.1.1 answer must carry SHA-512, else the connection fails; its cipher, if any, is one offered. The hash starts at
zeros and takes, each as SHA-512 of the hash and the message, the NEGOTIATE request and its answer, then each
SESSION_SETUP request and every answer but the last, successful one; the messages are hashed as they go on the wire,
from the SMB2 header. Under 3.1.1 the keys are derived with that hash as SP800-108's context: "SMBSigningKey", which
signs with AES-128-CMAC, and "SMBC2SCipherKey" and "SMBS2CCipherKey", which encrypt with the agreed cipher, AES-GCM
taking a 12-byte nonce in the transform header. A 3.1.1 session with a key signs its TREE_CONNECT even when signing is
not required, as MS-SMB2 asks and Samba enforces with ACCESS_DENIED. SMB 3.1.1's signing and compression contexts,
AES-GMAC and AES-256 are not offered. Unit tests check the hash and keys against a computation of their own over the
messages; against Samba, which now chooses 3.1.1, NET USE, COPY both ways matching, DEL and NET VIEW work as is, with
mandatory signing, and with required encryption by AES-128-GCM, or AES-128-CCM when Samba is limited to it; a server
limited to 3.0.2 still gets 3.0.2.

### D151: Mozilla's root certificates, as curl publishes them, in \DOS64\CERTS

2026-12-18. `<dos64/tls.h>` checks servers' certificates against `\DOS64\CERTS\CACERT.PEM` (D146), which DOS64 ships:
Mozilla's root certificates, those of the CA programme Firefox trusts, as curl's mk-ca-bundle.pl extracts them from
NSS's certdata.txt into one PEM file. It is kept unmodified in `third_party/cacert`, with its licence, MPL-2.0, which
lets DOS64 distribute it and is installed beside it as `LICENSE.TXT`, and `UPSTREAM.md` says where it came from, its
date, its count and its SHA-256, checked against curl's published one. Updating it is taking a newer one the same way.
Tested with TLSTEST and no options: example.org and www.google.com verify; badssl.com's self-signed, expired and
wrong-host certificates are refused with their reasons, as is the local test server, whose CA is not Mozilla's.

### D152: Accepted certificates and imported CAs in \DOS64\CERTS

2026-12-18. `<dos64/tls.h>` takes a server certificate that no root certificate vouches for (self-signed, a private
CA's, expired, for another name) when the user accepted that very certificate, by its SHA-256 fingerprint, for that
host and port. The handshake checks the certificate in mbedTLS's optional mode, so that it ends even when the check
fails; before any data goes, the check's result is then looked at, and a failed certificate is taken only when it
matches an acceptance. Acceptances for the program's run are a list in memory, looked at first; lasting ones are
`\DOS64\CERTS\ACCEPTED.TXT` on the boot drive, a text file of `host:port` and the fingerprint in browsers' colon
form, with `;` and `#` comments, which `sdk/tls/store.c` reads and rewrites without system calls, so that a driver
and the unit tests use it too. A refused certificate is kept for `dos64_tls_refused()`: host, port, subject, issuer,
validity, fingerprint, the reasons, and whether another certificate was accepted for that server, in which case
`dos64_tls_error()` says it may be an impostor. `dos64_tls_accept()` accepts it once or always, the new acceptance
replacing that server's earlier one; the program then connects again. Programs ask the user, as TLSTEST does (once,
always, no). `dos64_tls_connect()` takes the server's port for that. A company's or private CA is imported by copying
its PEM file into `\DOS64\CERTS`: without a file of the program's own, the roots are DOS64's bundle (or
`%SSL_CERT_FILE%`) and every other `.PEM` file there. SMB over TCP has no certificates: the server is authenticated by
NTLM, and its messages by signing; certificates come with SMB over QUIC, in M31, whose SMB.SYS would read the
same store, `NET USE` asking the user. Tested with TLSTEST against OpenSSL's s_server: refused, once (asked again on
the next run), always (not asked again, ACCEPTED.TXT written), a changed certificate refused over TLS 1.2, an imported
CA trusted while www.google.com still verifies, and a wrong name refused even under the imported CA.

### D153: TELNET, a terminal emulator of its own on the text screen

2026-12-18. TELNET draws the host's screen itself, through its terminal emulator (`apps/telnet/term.c`), rather than
writing to the console, whose ANSI interpreter (D126) takes only what ANSI.SYS took: hosts' programs need xterm's
sequences. The emulator keeps the screen as Unicode cells with colours 0 to 15 and attributes, and reads UTF-8 with the
subset of xterm's sequences that the "xterm", "vt100" and "ansi" descriptions use (positioning, erasing with the current
background, inserting and deleting, scrolling regions, origin mode, the alternate screen, tab stops, DEC line drawing,
the 16 colours with 256 colours and true colour brought to the nearest of them, cursor reports and device attributes),
dropping the rest (titles, mouse modes, bracketed paste). TELNET writes the changed rows to the text screen with
`dos64_video_write_cells()`, in the active code page: a character the code page lacks is shown as a near one (heavy,
rounded and dashed lines as single ones, typographic quotes and dashes as ASCII), as the font's glyphs at bytes 1 to 31
when it is one of them, as ASCII box drawing, or as '?'; bold is the bright foreground, and blinking is turned off for
bright backgrounds. `apps/telnet/protocol.c` speaks the protocol with RFC 1143's option negotiation: it takes the
server's ECHO, SGA and BINARY, and offers TERMINAL-TYPE (XTERM, VT100, ANSI in turn, or /TERM:'s), NAWS (the text mode's
size) and SGA, actively only on port 23, so that other ports' text protocols can be used too. Keys are sent as xterm
sends them, the arrows and Home and End following the application cursor mode; typed characters go as UTF-8, and are
shown locally when the server does not echo. Ctrl+C goes to the host; Ctrl+] opens a prompt (QUIT, SEND, STATUS). When
the connection ends, the host's last screen stays, as on a Unix terminal. No FreeDOS program was started from: DOS64's
MS-DOS forebears had no TELNET, and FreeDOS's, mTCP's, is a 16-bit program built on its own stack. Both are unit tested
on the host; the LEMU test runs against a scripted server (`tests/lemu/m15-network/telnet-server.py`) that offers no
shell.

### D154: lib/ holds only what several components share

2026-12-18. A library in `lib/` is for code that two or more components use: the kernel, drivers, programs, the VDM, the
boot loader or host tools. Code that only one of them uses lives in its directory, in files of its own when it is to be
unit tested, and the test compiles those files from there, with no library target. Libraries of one user only added a
directory, a CMake target and a level of indirection to that user's code. They were moved: `lib/ansi` to ANSI.SYS
(`apps/ansi/parser.c`), `lib/term` and `lib/telnet` to TELNET (`apps/telnet/term.c`, `protocol.c`), `lib/x86` to DEBUG,
`lib/editor` to EDIT, `lib/mode` to MODE, `lib/ime` to FEP (whose dictionaries are made by
`apps/fep/dictionaries.cmake`, for the image and for the tests), `lib/smb` to SMB.SYS (the host build of mbedTLS's
primitives going to its tests), `lib/net` to the network stack (`net/core`, its headers in `net/include/net`), and
`lib/acpi`, `lib/mm`, `lib/cache`, `lib/config`, `lib/uart` and `lib/mouse` to the kernel (`kernel/src/acpi/aml`, `mm`,
`block/cache.c`, `core/config.c`, `dev/uart.c`, `dev/mouse_state.c` and `dev/ps2_packet.c`). `lib/` keeps `base`,
`copy`, `cpi`, `dpmi`, `floppy`, `fs`, `kbd`, `nls`, `part`, `pe`, `shell`, `text`, `tui`, `usb` and `vdmini`, each used
by several components. `lib/smb` came back with the SMB server, SERVER.EXE: the hashes, ciphers and NTLM that it and
SMB.SYS share (`crypto.c`, `ntlm.c`). `lib/efiboot` came with SETUP: the UEFI boot entries that it and SYS make, and the
loader on the EFI System partition, which SYS and PKG write. `lib/pkg` came with the packages: their format, which PKG,
SETUP and the host tools share (D213). `lib/ansi` came back with LOCK: the parser of ANSI.SYS reads LOCK's screens too,
LOCK.TXT and LOCK.ERR, which are drawn whether ANSI.SYS is loaded or not. `lib/wificfg` came with NET.CFG's Wi-Fi
networks: the syntax of their lines, which the kernel, NET and CONFIGURE share, and the edits of NET.CFG's text that NET
and CONFIGURE make (D296).

### D155: FTP, Microsoft's FTP's commands with FTPS by default

2026-12-18. `FTP` takes the switches and commands of the FTP that came with Microsoft's TCP/IP (`-v`, `-n`, `-i`, `-d`,
`-g`, `-A`, `-s:`; `open`, `user`, `get`, `put`, `mget`, `mput`, `dir`, `ls`, `cd`, `lcd`, `hash`, `prompt`, `quote`,
`!` and the rest, shortened while unique), and asks for missing arguments as it did. It asks for TLS once connected
(`AUTH TLS`, RFC 4217) and goes without it, after a warning, only when the server lacks it; `/TLS` requires it,
`/FTPS` speaks it from the start (port 990), `/NOTLS` does without. Data connections are protected (`PBSZ 0`,
`PROT P`) and resume the control connection's TLS session, as ProFTPD and vsftpd require; for TLS 1.3, `<dos64/tls.h>`
now keeps the tickets servers send after the handshake, which mbedTLS ignores unless asked. A refused certificate is
shown and may be accepted once or always (D152); the question is asked at the console even when `-s:` gives the
commands, since a script cannot know whether to trust a server. Data connections are passive only, EPSV and then
PASV, and always go to the control connection's address, never to PASV's, which a server behind NAT gets wrong and
which could aim at another host; active mode (`PORT`) would need a listening socket the user's NAT forwards, and is
left out. ASCII transfers keep the bytes as they are: DOS text and FTP's network text both end lines with CR LF. The
replies, the passive answers and the command line are parsed by `apps/ftp/protocol.c`, unit tested on the host; the
LEMU test runs against ProFTPD, on the host's loopback, with explicit and implicit FTPS, TLS 1.3 and 1.2.

### D156: TSR hooks do not run while a file system operation waits

2026-12-18. The kernel calls the TSR hooks in every wait (`kernel_wait()`), and a disk's or a network drive's operation
waits too, in the middle of a file system operation whose state may then be half done: a FAT chain extended and its
directory entry not yet written, a redirector's reply awaited. A hook that opens or writes files there, as the SMB
server does, would act on that state. As DOS's InDOS flag told its TSRs to wait, the kernel now counts such waits
(`work_busy_enter()` and `work_busy_leave()`): the block layer around each device operation (reads, writes, flushes,
media checks, track formats, SCSI commands), and the redirector's TCP calls, which SMB.SYS's network drives wait in.
While the count is above zero, `kernel_wait()` calls no hook; the timer hooks catch up on the ticks that went by, up to
four, at the next wait or safe point, and keystrokes wait in the buffer for the keyboard hooks. Hooks still run in the
waits of the console, of `SLEEP`, of sockets and of a program's EXEC, and at the end of each syscall and on the way
back to a program from an interrupt, where no kernel operation is under way.

### D157: SERVER.EXE, an SMB2 and SMB3 server as a TSR

2026-12-18. The SMB server is `SERVER.EXE` in `\DOS64`, a TSR, as LAN Manager's and Windows' file server is the
"Server" service: `NET START SERVER` loads it and
`NET STOP SERVER` unloads it (D160), and it can be run from `AUTOEXEC.BAT`. It reads `\DOS64\SERVER.INI`:
the server's name and workgroup, its port (445), its shares, each a directory, their remarks, and its accounts, each
with its password's NT hash, never the password; IPC$ is always there. It offers SMB 2.0.2, 2.1, 3.0, 3.0.2 and 3.1.1,
with 3.1.1's pre-authentication integrity (SHA-512), and answers SMB1's NEGOTIATE only to move a client to SMB2, with
the "SMB 2.???" wildcard: SMB1 is not served. Logons are NTLMv2 in SPNEGO, checked against the accounts
(`apps/server/auth.c`, which answers a client's mechListMIC as Windows clients want); anonymous and guest logons and
NTLMv1 are refused, as modern Windows clients refuse guests anyway. Signing is required, HMAC-SHA256 for 2.x and
AES-128-CMAC for 3.x with SMB 3's key derivation, and every answer of a session is signed; compound requests are
answered compounded. Files are DOS64's, through its system calls with their long names: CREATE's dispositions and
options, READ and WRITE of up to 64 KiB, QUERY_DIRECTORY with "." and ".." and the 8.3 aliases, the information classes
Windows and Samba ask for, renames, delete-on-close, and FSCTL_VALIDATE_NEGOTIATE_INFO. DOS64's local times are given as
UTC in the zone of `TZ=` (D257); there are no users, so the security descriptor gives everyone everything, and locks are
granted without being kept. No oplocks or leases are offered, and shares say that clients should not cache. Being a TSR,
it runs from the timer and idle hooks, never in a file system operation's waits (D156): each time it takes new
connections, reads without waiting, handles at most 16 messages and sends what the socket takes, the rest waiting for
the next time. SMB.SYS and the server share `lib/smb`: its hashes and ciphers, NTLM, and SMB2's numbers (`wire.h`).
Tested with Samba's smbclient through a host forward (`NET_HOSTFWD` in `run-vm.sh`), each dialect, about 2 MB/s, and
with DOS64 copying files meanwhile, which found that hooks ran with an uncleared user context; and with Windows 11 25H2,
through an SSH tunnel to the forward and `New-SmbMapping -TcpPort`: SMB 3.1.1, signed, its mechListMIC taken, copies
both ways with matching hashes, directories, renames, attributes, robocopy and deletes.

### D158: SERVER.EXE encrypts with SMB 3's ciphers, as clients ask and SERVER.INI wants

2026-12-18. SERVER.EXE offers SMB 3's encryption: AES-128-CCM with 3.0 and 3.0.2, through `SMB2_GLOBAL_CAP_ENCRYPTION`
when the client has it, and with 3.1.1 the cipher of the client's encryption context, AES-128-GCM before AES-128-CCM,
answered with a context of its own. The keys come with the signing key from the session key: "SMB2AESCCM" with
"ServerIn " and "ServerOut" for 3.0.x, "SMBC2SCipherKey" and "SMBS2CCipherKey" with the pre-authentication hash for
3.1.1, the client's encryption key being the server's decryption key. A message in a transform header is decrypted
with its session's key, in place, and answered in one, with a random nonce and the cipher's tag as its signature, and
neither signed; a message that does not decrypt ends the connection, as MS-SMB2 asks. `SERVER.INI` may require it:
`encrypt=yes` under `[server]` encrypts every session (`SMB2_SESSION_FLAG_ENCRYPT_DATA`), and a share named under
`[encrypt]` requires it of its tree (`SMB2_SHAREFLAG_ENCRYPT_DATA`); a client that cannot encrypt is refused at its
logon or at the share with `ACCESS_DENIED`, and an unencrypted request of a session or tree that requires encryption is
refused. AES-256 and the GMAC signing of 3.1.1 are not offered. Tested with smbclient, which encrypted in each SMB 3
dialect and with both ciphers, and with Windows 11 25H2, which encrypted for a share that requires it, for a mapping
with `-RequirePrivacy`, and for a server that requires it.

### D159: SERVER.EXE lists its shares through SRVSVC on IPC$'s srvsvc pipe

2026-12-18. Clients list a server's shares through DCE/RPC (C706, MS-RPCE) on the named pipe `srvsvc` of IPC$, with the
server service's calls (MS-SRVS), as `NET VIEW`, `smbclient -L` and Windows' Explorer do. SERVER.EXE serves that pipe
and no other: CREATE opens it, and each PDU written to it, by WRITE or by IOCTL's FSCTL_PIPE_TRANSCEIVE, is answered
at once, the answer kept for READ when it does not fit (BUFFER_OVERFLOW, as a message-mode pipe does).
`apps/server/rpc.c` accepts a BIND or ALTER_CONTEXT of SRVSVC 3.0 with NDR 2.0, refusing other interfaces and
transfer syntaxes (NDR64, bind time feature negotiation) as provider rejections, and answers NetrShareEnum (15) and
NetrShareEnumSticky (36) at levels 0 and 1, the configured shares and IPC$ (`STYPE_IPC` with `STYPE_SPECIAL`, "Remote
IPC"), all in one answer without a resume handle, NetrShareGetInfo (16) at levels 0, 1 and 1005, and
NetrServerGetInfo (21) at levels 100 and 101 (platform 500, version 10.0, workstation and server); levels 2 and 502,
the administrators', are `ERROR_ACCESS_DENIED`, other levels `ERROR_INVALID_LEVEL`, a missing share
`NERR_NetNameNotFound`, other calls a fault. Answers are cut into fragments the client's bind allows, up to 4280
bytes. Unit tested with SMB.SYS's own client PDUs and NetrShareEnum reader; tested with smbclient, rpcclient and
Windows 11's `net view`.

### D160: A TSR unloads itself through DOS64_SYS_RELEASE_RESIDENT

2026-12-18. DOS TSRs unloaded themselves, after checking that no one had hooked their vectors since; DOS64's hooks are
kept by the kernel, so that check is not needed, but the TSR still decides when to go, and only it knows what to close
first. `DOS64_SYS_RELEASE_RESIDENT` (`dos64_release_resident()`), called by a resident program in one of its callbacks
(a hook or its multiplex service, as another program calls it to stop it), removes its hooks and services at once, so
that nothing calls it again, and marks it. The kernel cannot free it there, inside its running callback; when the
callback returns to `call_on()`, the program leaves the residents and is destroyed as an ended program is: its handles,
directories, sockets, packet channels, DPMI state, memory and modules. A running program or a callback of one that is
not resident is refused with `DOS64_E_ACCESS_DENIED`. SERVER.EXE uses it: its service's function 1, called by `SERVER
/U` and later `NET STOP SERVER`, ends its connections, closes its files and its listening socket, and asks to be
released. Tested by loading and unloading it three times, MEM listing it only while loaded, a connected client
disconnected by the unload, and a new SERVER listening on the same port.

### D161: NET SHARE manages the running server's shares, which keeps them in SERVER.INI

2026-12-18. As in LAN Manager and Windows, `NET SHARE` asks the running server: it lists the shares (IPC$ first, as
"Remote IPC"), shows one, shares a directory (`NET SHARE name=path [/REMARK:"text"] [/ENCRYPT]`, `/UNLIMITED`
taken and ignored) and stops sharing one (`/DELETE`), and says that the Server service is not started when it is not.
It calls SERVER.EXE's multiplex service, whose functions and structures are `lib/smb/include/smb/service.h`; DOS64's
programs and TSRs share one address space, so they take pointers to NET's memory. The server checks the name (up to
63 characters, none of `\/:*?"<>|,;=[]+`, not IPC$, not taken) and the directory, which must exist and is kept by its
truename, saves SERVER.INI, and only then changes the running configuration; a share removed disconnects the trees
of it, whose clients then get `NETWORK_NAME_DELETED`, and the trees of later shares follow their new places.
SERVER.INI is changed line by line (`server_ini_set()`): a key's line is replaced or removed where it is, a new one
goes after its section's last line, or in a new section at the end, so the user's comments and order stay. Errors are
LAN Manager's: 2118 for a name in use, 2116 for a missing directory, 1215 for an invalid name, 2310 for a missing
share, 2121 when the 32 shares are taken.

### D162: NET USER manages the server's accounts, kept as NT hashes in SERVER.INI

2026-12-18. DOS64 has no users of its own; the SMB server's accounts are its, in SERVER.INI's `[users]`. `NET USER`,
with Windows' syntax, asks the running server through its service, as `NET SHARE` does (D161): it lists the accounts,
shows one, adds one (`NET USER name password /ADD`), changes a password (`NET USER name password`) and removes one
(`/DELETE`); `*` for the password asks for it twice without showing it. NET hands the server the password in its own
memory and wipes it after; the server keeps only its NT hash (`smb_nt_hash()`), in SERVER.INI and in memory, which is
all NTLMv2 needs. Removing an account ends the sessions it logged on, closing their files, so that its access stops
then rather than at the client's next logon; a changed password leaves the sessions alone, as Windows does. Errors
are LAN Manager's: 2224 for an account that exists, 2221 for one that does not, 1315 for an invalid name, 2245 for
two passwords typed that differ.

### D163: Audio is the kernel's mixer over devices that drivers register

2026-12-18. A sound card's driver, loadable as the network cards' are, registers a device (`dos64k_audio_register()`,
driver ABI 10) that plays, and maybe records, 16-bit stereo at one rate of its own, from a cyclic DMA buffer: each
period's interrupt, it asks the kernel for the next period's samples (`dos64k_audio_fill()`), and hands over what it
recorded (`dos64k_audio_captured()`); it is started when its first stream opens and stopped when its last closes, and
gives volume controls (master, PCM, line, microphone, CD) that the kernel sets to 80 of 100 at first. Programs open
streams on it (group 0x0D from 0x40, beside DPMI's three calls, as the network follows the mouse in 0x0C): any rate
from 4 to 192 kHz, mono or stereo, 8-bit unsigned or 16-bit signed, each with a ring of a quarter of a second unless
asked otherwise, written by the program and read in the interrupt without a lock, one writer and one reader each
moving its own counter. The interrupt resamples each stream with linear interpolation in 32.32 fixed point, scales it
by the stream's volume, adds them in 32 bits and clips the sum to 16 (`kernel/src/audio/mixer.c`, unit tested), so
the VDM, a program and a TSR may play together; recording converts the device's frames to each recording stream's
format. Floating point is not used: the kernel never touches the vector registers. WRITE and READ wait for room or
data in the kernel's waits unless the stream is non-blocking, as the VDM's will be, giving up after two seconds
without progress, when a device stopped; CLOSE may first drain what is queued; STATUS tells what is queued, what
played and the underruns. A program's streams close when it ends, and a device whose driver goes leaves its streams
silent. `DOS64_E_NO_AUDIO` (0x119) says that there is no device, or no input.

### D164: HDA.SYS plays through the first codec's way from a DAC to its output pins

2026-12-18. HDA.SYS is written from Intel's High Definition Audio Specification 1.0a, on DOS64's own driver interface
rather than the network drivers' Linux layer, which has no sound. It claims the first PCI function of class 04h,
subclass 03h, resets it, and sends verbs through the CORB, reading their answers from the RIRB, which it polls. The
RIRB's interrupt is enabled though the controller's (CIE) is not: QEMU, like a controller may, stops taking verbs once
it has answered RINTCNT of them until that interrupt's status is cleared, which the driver does after each answer.
The first codec with an audio function group and a way to play is used: its pins that can play and that the default
configuration connects, line out, speaker and headphones in that order, are searched back through mixers and
selectors, at most six widgets deep, to a DAC; the first found chooses the DAC, and the others are routed to it when
they can reach it. On the way, each widget is powered up, selects the next (or unmutes that input of a mixer), and its
output amplifier is set to 0 dB; the pins play, drive headphones when they can, and turn their external amplifier on.
The device plays 16-bit stereo at 48 kHz, the rate every codec has, through the first output stream descriptor, from
four periods of 1024 frames in a cyclic buffer; each period's interrupt (MSI, MSI-X or INTx) has the kernel fill every
period that played since, as the link position tells. The master volume is the DAC's output amplifier, or the pins'
when it has none, scaled over its steps. It records too: an ADC with a way back, through mixers and
selectors, to a pin the default configuration calls a microphone, else a line input, is set up as the output's path
is, the pin taking input, through the first input stream descriptor and its own cyclic buffer, each period handed to
the kernel (`dos64k_audio_captured()`); its volume, MIC or LINE by the pin, is the ADC's input amplifier on the
connection it records from, else the pin's. Tested in QEMU (`intel-hda`
with `hda-duplex`), whose wav backend recorded tones of the frequencies, formats and volumes asked for, and whose
none backend, which records silence where the wav backend records nothing, gave a recording of the length asked
for.

### D165: AC97.SYS keeps the bus master's last valid index one entry behind the current one

2026-12-18. AC97.SYS is written from Intel's Audio Codec '97 Specification 2.3 and its I/O Controller Hub AC'97
programmer's reference, on DOS64's own driver interface like HDA.SYS (D164). It claims the first PCI function of class
04h, subclass 01h, from Intel, AMD or NVIDIA, whose bus masters are made like the ICH's; VIA's and SiS's are not, and
are left out. The mixer (BAR 0) and the bus masters (BAR 1) are I/O ports, reached with the port instructions, since
drivers run in ring 0. The link is taken out of cold reset, the primary codec reset and its variable rate audio turned
off, so it plays and records at 48 kHz and the kernel resamples (D163). PCM out plays 16-bit stereo from four periods of
1024 frames, which the 32 entries of the buffer descriptor list name in turn, each with its interrupt on completion.
Each interrupt has the kernel fill the periods of the entries the engine finished, then sets the last valid index to the
entry before the current one, so the engine, which stops when it finishes the last valid entry, never reaches it, and no
entry needs to be rewritten. PCM in records from line in the same way. The volumes are the master (five or six bits of
attenuation, whichever the codec keeps), PCM out from 0 dB down, leaving out the codec's gain above it, and LINE, the
record gain from 0 to 22.5 dB. Tested in QEMU (`AC97`, a SigmaTel STAC9700), whose wav backend recorded tones of the
frequencies, formats and volumes asked for, and whose none backend gave a recording of the length asked for.

### D166: Each audio driver drives every controller it knows, each a device of its own

2026-12-18. A machine can have several sound cards of a kind, such as a motherboard's HDA controller and another on a
graphics card, or two AC'97 cards. HDA.SYS and AC97.SYS claim every PCI function they know, up to four, the kernel's
number of audio devices (D163), and register each as a device of its own, in PCI order. Each controller's state is a
structure of its own, which the device's context, and the interrupt's, point to, so that two controllers on one shared
INTx line each serve only their own streams' status. A controller that fails (no registers, no codec, no interrupt) is
announced with its PCI address and left out; the driver loads when one at least plays. AUDIOTEST's `/D:n` plays or
records with device n. Tested in QEMU with two HDA and two AC'97 cards, each with a wav backend of its own, which each
recorded only the tone played on its device.

### D167: Beeps sound the PC speaker for a time, without the caller waiting

2026-12-18. DOS64_SYS_AUDIO_BEEP (0x0D49, `dos64_beep()`) takes a frequency and a length in milliseconds: PIT channel 2
makes a square wave of that frequency (mode 3), gated to the speaker through port 61h, and the timer's tick silences it
when its time is up, so the call returns at once and a program that ends mid-beep leaves no tone behind. A new beep
replaces the one sounding; a frequency outside 20 to 20000 Hz, or no time, silences the speaker, and a beep lasts 10 s
at most. The console sounds BEL (07h), in text and graphics modes, as 896 Hz (the 8254's divisor 1331) for 120 ms.
COMMAND's BEEP sounds each frequency and length pair and waits as long, a frequency below 20 Hz being a pause, and
silences the speaker at the end, Ctrl-C included. Channel 2 also calibrates the local APIC timer at boot when there is
no HPET, before any beep. Machines without a speaker stay silent; sending beeps to a sound card instead is left for
later. Tested in QEMU with `pcspk-audiodev` (`AUDIO=pcspk`), whose wav backend recorded BEEP's tones and the bell.

### D168: Beeps play on the first sound card as well as the PC speaker

2026-12-18. No machine says whether a speaker is wired to port 61h: ACPI's PNP0800 device is often missing where one is
(QEMU never lists it), port 61h's channel 2 output only shows the chipset's timer, and many machines have no speaker at
all, or feed its signal to the HDA codec's beep input. So each beep also plays on the first audio device, when there is
one: the kernel's mixer adds a square wave of the beep's frequency, about a fifth of full scale, to what the device's
streams play, at the device's volumes, for the beep's length. The beep holds the device playing as a stream does,
starting it when nothing played, and lets it go 250 ms after its time is up, so a run of tones and pauses, such as
BEEP's, keeps it playing between them; a newer beep replaces the tone and extends the hold. Starting and releasing the
device are deferred work, as a beep may come from an interrupt handler or the console. On a machine with both a speaker
and a sound card, a beep sounds on both, as the card's tone starts a period or two later. Tested in QEMU with an HDA
card and no speaker, whose wav backend recorded BEEP's tones and pause and the bell.

### D169: The kernel keeps a default output and input device, and a system volume over every device

2026-12-18. With several sound cards (D166), a program that opens device -1 and a beep (D168) should go where the user
chose, not to the first card. DOS64_SYS_AUDIO_GET_DEFAULT and SET_DEFAULT (0x0D4A, 0x0D4B; `dos64_audio_get_default()`
and `dos64_audio_set_default()`) read and set the device that plays and the one that records; one without input cannot
record. Until one is chosen, or when the one chosen goes, the first device that can do it is the default, as before. The
system volume is GET_VOLUME's and SET_VOLUME's control MASTER of device DOS64_AUDIO_SYSTEM (0xFF), left and right from 0
to 100, which the kernel's mixer applies to every device's samples, beeps included, before the card's own volumes; it is
squared, as loudness grows faster than the samples' size, so 50 is a quarter. It starts at 100, which changes nothing.
Tested in QEMU with an HDA and an AC'97 card: a stream opened on -1 played on the AC'97 card once it was the default
output.

### D170: MIXER.EXE sets the volumes and devices, and MIXER.INI keeps them for MIXER /LOAD

2026-12-18. No MS-DOS, PC-DOS or DR-DOS program controlled sound, so DOS64's is its own, named MIXER, on lib/tui in
MS-DOS 6's colours. A tab bar (Alt and the tab's letter, or the mouse) shows three tabs. Mixer has a vertical slider for
the system volume (D169) and one for each control of a card, a pair of bars for the left and right sides that move
together until Space unlinks them; Up and Down move by 2, Page Up and Page Down by 10, Home and End to 100 and 0, M
mutes and unmutes, the mouse sets a bar where it is pressed or dragged and the wheel moves it, and Left and Right on the
card's name show another card. Devices chooses the default output and input. Test plays 440 Hz on an output, a second on
the left then one on the right, and records three seconds from an input with each side's level, then plays it back on
the default output; an input that sends nothing for two seconds is said to. Changes apply at once. F2, or Yes when
leaving with changes, writes MIXER.INI beside MIXER.EXE: [System] with Volume, and Output and Input as card numbers, and
a [Card n] for each card with its Name, as the kernel gives it, and each control's volume. Cards are matched by name, in
order among cards of the same name, as indexes change when cards come and go; cards in the file but not in the machine
stay in it. `MIXER /LOAD` sets what the file says without the screen, for AUTOEXEC.BAT, since the kernel starts every
card at 80. The settings of the VDM's emulated sound cards will be a fourth tab once the VDM plays through DOS64. Tested
in QEMU with an HDA and an AC'97 card, and with unit tests of MIXER.INI's reading, writing and matching.

2026-12-23. A card without a Name is taken by its place, so that a MIXER.INI written by hand works: `Output=1` alone in
[System] had chosen nothing, since no card had a name to match and Output beyond the file's cards was dropped. Now a
device that no named card matches takes the card of its own place in the kernel's order, when that card has no Name or
no section at all; Output, Input and the volumes of such a card go to that device, and a number beyond the devices
chooses none. A named card is still found only by its name, wherever its device is, and chooses nothing when it is
absent. F2 still writes every card's name, so saved files keep matching by name. Tested in QEMU with an HDA and an
AC'97 card: an Output alone naming the AC'97 moved the output to it, and its card's section with `Master=30,20` alone
set its volume.

2026-12-23. MIXER.INI counts from 0, as the user decided: `[Card 0]` is the first card and `Output=0` and `Input=0` the
first device, as MIXER's Devices tab, AUDIOTEST and the kernel number them, so a number in the file is the one the
Devices tab shows. It had counted from 1, with `Output=0` keeping the kernel's choice; now only leaving Output or Input
out keeps it. No migration: DOS64 is unreleased, and in a file the 1-based MIXER wrote, every card has its name, so the
volumes still find their cards; only Output and Input move to the next card, until the devices are chosen again in
MIXER and saved with F2. Unnamed cards, written by hand, move the same way. Tested with unit tests and in QEMU with
an HDA and an AC'97 card: `Output=1` alone made the AC'97, device 1 on the Devices tab, the output, and F2 wrote
`[Card 0]` and `[Card 1]` with their names.

### D171: The VDM's sound plays on a stream of DOS64's default output, fed by a thread of its own

2026-12-18. DOSBox Staging mixes its emulated devices (Sound Blaster, OPL, Gravis Ultrasound, PC speaker, Tandy, CMS and
the others) in a thread of its own into a queue, which SDL's audio callback empties in floating-point stereo. The VDM's
SDL_OpenAudioDevice opens a DOS64 audio stream on the default output (device -1, D169) at the mixer's rate, 16-bit
stereo, holding four of the mixer's blocks, and does not wait on it. A thread of its own, a cooperative fiber (D084),
loops: while the stream has room for a block, it calls the mixer's callback for one, converts its samples from -1..1 to
16 bits and writes them; then it sleeps a quarter of a block, which lets the emulation and the mixer's thread run. A
blocking write would have held up every fiber, the emulation included. The emulation sleeps whenever it is ahead of real
time, and those sleeps are where the mixer's and the audio's fibers run. Without a sound card the device does not open
and the mixer runs without sound, as before, so VDM.INI's `[mixer] nosound` is off. Tested in QEMU with an HDA card:
Wolfenstein 3D's AdLib music and Sound Blaster sound effects reached the card's output; a test program's PC speaker, OPL
and Sound Blaster DMA tones did too, at the frequencies it played.

### D172: The VDM plays MIDI through FluidSynth and the MT-32 through Munt, built with the SDK

2026-12-18. DOSBox Staging's MIDI synthesizers are FluidSynth and Munt's mt32emu, which D085 left out until M16. Both
are LGPL-2.1-or-later and are built from submodules as static libraries of the VDM's (VdmLibraries.cmake), as iir1 and
speexdsp are. FluidSynth 2.6.4 is built without glib: its OS layer is C++'s threads, mutexes and files (osal "cpp11"),
which the SDK's cooperative threads (D084) and libc++ give, and without its audio and MIDI drivers, LADSPA, libsndfile
(SF3 sound fonts) and its shell's network server. Its compile-time tables need gcem (Apache-2.0), a submodule of
FluidSynth's that is one of DOS64's own, so that a non-recursive checkout has it. A patch (dosbox/patches/fluidsynth,
applied as DOSBox's are) gives its OS layer a DOS64 branch: no thread priorities, the shell's streams as the C library's
stdin and stdout, DOS64's case-insensitive comparisons in place of POSIX's, and no command files, which need file
descriptors. mt32emu 2.8.6 is built with its C interface, which DOSBox's MT-32 device uses, and its own resampler.
VDM.INI makes FluidSynth the MIDI device, playing GeneralUser GS 2.0.3 (S. Christian Collins's sound font, whose license
lets DOS64 distribute it), which is staged in `\DOS64\VDM\soundfonts` with its license; DOSBox looks there, and for
MT-32 ROMs in `\DOS64\VDM\mt32-roms`, because the VDM's data and configuration directories are its own (D111), so no
drive letter is written down. The ROMs are the user's, and a program that wants an MT-32 says `mididevice = mt32` in its
own settings; without them, MIDI falls back to nothing. Its 32 MB make the hard disk images 640 MiB, as exFAT's 32 KiB
clusters at 512 MiB no longer hold the tree. The device opens when the VDM starts, not at a program's first MIDI byte:
opening it then would stop a game in the middle of running for as long as the sound font takes to read. That is now
about 14 s, as DOS64 reads files at about 2.5 MB/s in QEMU, which M19's task on reading speed is to fix. Tested
in QEMU with an HDA card: a program's MIDI notes, A4 on a piano and A5 on a flute, played at 440 and 880 Hz; and with
`mididevice = mt32` and no ROMs, the VDM listed where it looked and ran the program without MIDI.

### D173: MIXER's VDM tab sets the emulated sound cards in VDM.INI

2026-12-18. The sound cards the VDM emulates are DOSBox Staging's settings in VDM.INI, which the VDM reads when it
starts. MIXER's fourth tab, VDM, shows and changes the ones a user is likely to want: the Sound Blaster's type, address,
IRQ, DMA and high DMA, the FM synthesis (OPL) mode, the Gravis Ultrasound with its address, IRQ and DMA, the PC speaker,
the MIDI device (FluidSynth, the MT-32 or none), FluidSynth's sound font, from those in `\DOS64\VDM\soundfonts`, and the
MT-32's model. Each offers only the values DOSBox takes; where VDM.INI says nothing, DOSBox's default is shown, and a
value VDM.INI has that is not one of the choices is shown as it is and kept until the user picks another. Up and Down
choose a setting, Left and Right, Space, Enter or a click its value. F2 writes the settings changed, and only those,
into VDM.INI, which is beside MIXER.EXE in VDM: each as `key = value` in its line's place, or after its section's last
line, or in a new section at the end, with comments and the other lines kept, by lib/shell's `shell_ini_set`, which
SERVER's INI writer became when MIXER became its second user. The DOS programs started afterwards take them, unless
their own settings say otherwise. Tested in QEMU: the Sound Blaster Pro 2 on IRQ 5 and the MT-32 chosen in the tab were
what the VDM started with, and unit tests cover reading and writing VDM.INI.

### D174: Programs list the machine's PCI functions, USB devices and ACPI devices

2026-12-18. INSTALLHW has to find the drivers that fit the machine, and nothing told a program what hardware there is.
Three system calls of group 0x0B, beside MEM's, list it, each by index from 0 until DOS64_E_NO_MORE_FILES:
DOS64_SYS_PCI_FUNCTION (0x0B30) gives a PCI function's address, IDs, subsystem IDs, class, subclass, interface and
revision, and whether a loadable driver has claimed it, as the driver interface's dos64k_pci_get describes it;
DOS64_SYS_USB_DEVICE (0x0B31) a USB device's IDs, class, speed, its configuration's interfaces (alternate settings 0,
eight at most) with their classes, whether a driver has it, and where it is ("xhci0:5"), from a list the USB core now
keeps of the devices attached; DOS64_SYS_ACPI_DEVICE (0x0B32) a device of ACPI's namespace that has a _HID, with its
full name, its _HID, up to four _CIDs, as strings whether the AML gives an EISA ID or a string, and its _STA. The SDK
wraps them as `dos64_get_pci_function()`, `dos64_get_usb_device()` and `dos64_get_acpi_device()`. The kernel's own
drivers (AHCI, the USB controllers) do not claim their PCI functions, so only the loadable drivers' show as claimed.
Tested in QEMU with HWTEST, a test program that lists all three.

### D175: A driver declares the hardware it drives in its .SYS's .hwids section

2026-12-18. INSTALLHW must know which driver fits which hardware without loading every driver to ask it. Each driver
says so in its own file, where its tables already are, so that a new driver needs no list kept elsewhere.
`DOS64_DRIVER_HWIDS(kind, table)` (`dos64/hwids.h`, which driver.h includes and programs can include alone) puts a
24-byte record in the `.hwids` section: a magic number ("HIDS"), the kind of table, the size of its entries, their count
and the table's address, which in the file is its preferred address, the image's base plus its RVA, so a program finds
the table through the PE headers' image base and section table. The tables stay as the drivers have them: PCI tables are
Linux's `pci_device_id`, whose first fields are a `dos64_pci_match` (IDs, DOS64_HWIDS_ANY for any, and a class under a
mask), which the Linux layer checks at compile time; USB ID tables start with the vendor and product IDs, as usbnet's
`usbnet_match` does; USB class tables are `dos64_usb_class_match` (an interface's class, subclass and protocol); ACPI
tables are 16-character IDs. An entry of zeros, as tables end, matches nothing. The Linux layer's
`MODULE_DEVICE_TABLE(pci, table)` makes the record, so the network drivers say it as Linux's do; HDA declares class 04h
03h, AC97 its three vendors' class 04h 01h, USBNET the CDC-ECM, CDC-NCM and RNDIS classes, IPHETH Apple's FF/FD/01
interface, and XENNET the Xen platform PCI device that HVM guests have, as it finds Xen itself by CPUID. ISA cards,
which nothing detects, have none. lld keeps the section, as `used` marks the records.

### D176: INSTALLHW matches the drivers' hardware to the machine's and edits CONFIG.SYS's DEVICE lines

2026-12-18. INSTALLHW.EXE, in `\DOS64` with the drivers, reads each `.SYS` beside it for the hardware it declares (D175)
and the kernel's lists of PCI functions, USB devices and ACPI devices (D174), and matches them: a PCI entry by its IDs,
DOS64_HWIDS_ANY for any, and its class under the mask; a USB ID entry by vendor and product; a USB class entry by any
interface's class, subclass and protocol; an ACPI entry by the _HID or a _CID of a device whose _STA says it is present.
It reads only a driver's headers, its `.hwids` section and the tables the records name, with fseek, not the whole file,
as some `.SYS` files are megabytes long. It then reads CONFIG.SYS on the drive DOS64 started from (COMSPEC's) and its
DEVICE= and DEVICEHIGH= lines, with MS-DOS 6's ? and DEVICEHIGH's SIZE= and /L: before the path. A full screen in MS-DOS
6's colours lists, each with a check box: a driver that fits hardware and has no line, to add, checked; a line whose
driver fits nothing here, to take out, checked unless the driver is a USB one, since its device may only be unplugged;
and the lines whose drivers fit, set up already. A line that gives an /IO: port names an ISA card, which nothing
detects, so it is the user's and stays. Space checks, Enter writes CONFIG.SYS after asking, taking out lines from the
last up and adding `DEVICE=` with INSTALLHW's directory at the end, in a [COMMON] block of their own when the file has a
boot menu's blocks and the last is not [COMMON], and keeping the old file as CONFIG.BAK. The drivers load when DOS64
starts again. Its name is nine characters, which DOS64's long names allow. Tested in QEMU with an HDA card and a virtio
network card, and with unit tests of reading `.hwids` from a PE image, of the matching and of CONFIG.SYS's lines.

### D177: ASSIGN's drives are kept by the kernel and followed where paths and drive numbers are taken

2026-12-18. MS-DOS's ASSIGN sent the requests for one drive to another, so that programs that only knew A: found their
files on C:. As SUBST's drives (D044), DOS64's assignments are the kernel's, in vfs.c's table: DOS64_SYS_ASSIGN (0x0783)
assigns a letter to a drive or ends that, DOS64_SYS_ASSIGNED (0x0784) says where a letter goes, and `dos64_assign()` and
`dos64_assigned()` wrap them. A path's letter, or the current drive's for a relative path, is replaced by the drive's it
is assigned to before the path is resolved, before SUBST is followed, so every program, the shell and the VDM's DOS
programs, whose drives go through the same calls, see it. The drive calls that take a number (its information, its
label, the current directory of a drive) take the drive assigned; an assigned letter becomes the current drive under its
own name, so the prompt stays `Q:\>` and its directory is the assigned drive's. Its information carries
DOS64_DRIVE_FLAG_ASSIGNED, so LABEL, FORMAT, CHKDSK, SCANDISK and SYS refuse it as they refuse SUBST drives, and the
kernel's label call refuses it too; the disk IOCTLs are not sent on, as MS-DOS's were not. A letter may be assigned to a
drive there is, not to itself, not to a drive that is assigned, and not when another letter is assigned to it, so a
request goes one step at most. A drive that goes away, or a letter that becomes a drive (SUBST, NET USE, a USB disk),
ends the assignments to it and of it; ending the assignment of the current letter, when it is no drive of its own, makes
the drive it went to current. The VDM shows only the letters that are drives, so an assigned letter with no drive of its
own, such as Q:, is not one of a DOS program's drives. ASSIGN.EXE is written from scratch, as FreeDOS's hooks DOS's
interrupts: `ASSIGN x=y [...]`, with or without colons and blanks, `ASSIGN /STATUS` and `ASSIGN` alone, as MS-DOS's.
Tested in QEMU.

### D178: JOIN's drives are directories of other drives, followed when paths are resolved

2026-12-18. MS-DOS's JOIN made a drive a directory of another, so that programs that knew one drive found another's
files under it. DOS64's joins are the kernel's, as SUBST's (D044) and ASSIGN's (D177) drives are: vfs.c keeps, for each
joined drive, the drive it is joined to and the directory, with its names as the disk has them. DOS64_SYS_JOIN (0x0785)
joins a drive to a directory, DOS64_SYS_UNJOIN (0x0786) ends that, DOS64_SYS_JOIN_PATH (0x0787) says where a drive is
joined, and `dos64_join()`, `dos64_unjoin()` and `dos64_join_path()` wrap them. Resolving a path follows a join after
SUBST: `C:\MNT\SUB` becomes `D:\SUB`, so every program, the shell and the VDM's DOS programs see the drive's files under
the directory, and its free space under its own volume's; a directory's current path is kept on the drive it was changed
on, `C:\MNT\SUB`. While it is joined, the drive's letter is no drive: paths on it, its information, its current
directory and making it current are refused, and its volume cannot be locked, so FORMAT and the like cannot reach it,
nor the volume it is joined to while it is. A true name below a join directory is the path through it, `C:\MNT\SUB`, its
names as the disk has them, long or short as asked, as EXEC gives programs their paths with them; the join directory
itself is named on its own drive's volume, as resolving it would lead back into the joined drive. A drive may be joined
when it is a drive of its own (not SUBST, a share, joined or assigned), not current, and with no drive joined to it; the
directory must be on another such drive, not a root, and empty, so no file is hidden under the drive's. A drive that
goes away, or comes, ends the joins to it and of it. JOIN.EXE is written from scratch, as FreeDOS's changes DOS's CDS:
`JOIN d: path`, which makes the directory when it is not there, `JOIN d: /D` and `JOIN` alone, as MS-DOS's. Tested in
QEMU with a second disk, and with the host tests.

### D179: APPEND's directories are the kernel's, tried when an open finds nothing

2026-12-19. MS-DOS's APPEND let programs open data files that were not where they looked, by trying each of a list of
directories. DOS64's kernel keeps the list and its flags (kernel/src/proc/append.c): DOS64_SYS_SET_APPEND (0x0310) sets
them, DOS64_SYS_GET_APPEND (0x0311) reads them, and `dos64_set_append()` and `dos64_get_append()` wrap them. Opening a
file that exists, not creating one, that is not found tries its name, after its drive and directories, in each directory
in turn, and opens the first there is. DOS64_APPEND_PATH (/PATH:ON, MS-DOS's default) lets a name given with a drive or
a directory go through the list too; DOS64_APPEND_SEARCH (/X, off by default) makes finding files (DOS64_SYS_FIND_FIRST,
when nothing matches) and running programs (EXEC, when the program is not there) use it as well. With
DOS64_APPEND_ENVIRONMENT (/E) the list is the APPEND variable of the program that asks, read from its environment
through its PIB, so each program and its children have their own; MS-DOS's APPEND then changed the shell's variable when
given a list, which a DOS64 program cannot do to its parent, so APPEND says to use `SET APPEND=` instead. COMMAND's own
commands, as 4DOS's, list whole directories and match names themselves, for several patterns and ranges, so /X reaches
the programs that search for a name, not DIR, TYPE or COPY, while every program's opens go through the list. APPEND.EXE
is written from scratch, as FreeDOS's hooks DOS's interrupts, with MS-DOS's syntax and messages; APPTEST, a test
program, finds, opens and runs files by name to check it. Tested in QEMU.

### D180: BACKUP writes a DOS64 variant of MS-DOS's backup files, and RESTORE reads both

2026-12-19. MS-DOS 3.3 to 5's BACKUP wrote BACKUP.nnn, the files' data one after another, and CONTROL.nnn, which
describes it: a 139-byte header (its length, the signature "BACKUP  ", the diskette's number, 0xFF in its last byte on
the last diskette), then for each directory a 70-byte block (its length, a 63-byte path without the drive, the number of
files, the next directory block's offset, 0xFFFFFFFF after the last) followed by a 34-byte block per file (its length, a
12-byte 8.3 name, the flags, bit 0 for its last part and bit 1 for a part backed up whole, the whole file's size, the
part's number, its offset in BACKUP.nnn and size, the attributes, time and date), all little-endian, as the MS-DOS 4.0
sources released under the MIT license show. That format holds neither long names nor files of 4 GiB or more, which
DOS64 has. RESTORE reads it, so old backups can be restored, but BACKUP writes a variant that is recognisably DOS64's:
the same files, header and order of blocks, with the signature "DOS64BK " and a format version (1) in the first reserved
byte, so MS-DOS's RESTORE says it holds no backup rather than misreading it; and blocks that start with a 16-bit length
and a kind ('D' or 'F'), with 64-bit sizes, offsets and links, a 32-bit part number, and UTF-8 names: a directory's
path, a file's 8.3 name and its long name. The code is apps/backup/format.c, which BACKUP and RESTORE, built from the
same directory, share, as a pair of programs of one format; unit tests write and read both formats, and read an MS-DOS
CONTROL file put together from the layout itself.

### D181: BACKUP backs up to a drive or a directory, and erases the last backup only when it has files to back up

2026-12-19. BACKUP.EXE takes MS-DOS 3.3 to 5's syntax, `BACKUP source destination [/S] [/M] [/A] [/D:date] [/T:time]
[/L[:logfile]]`, and writes DOS64's variant of the backup files (D180). The source is a drive, a directory, or a pattern
in one; a pattern's directory that is not there is an error. The destination is a drive, as on MS-DOS, whose root holds
the backup on a removable disk and its \BACKUP directory, made when it is not there, on a fixed one, or, as DOS64's
disks are large, a directory, also made when it is not there. Each file's directory is kept from the root of its drive,
so RESTORE puts it back where it was; its long name and 8.3 alias, size, attributes, and DOS time and date go in
CONTROL.nnn, its data at the end of BACKUP.nnn. /S takes the subdirectories, /M only files with the archive bit, /D
files changed on or after a date (in XCOPY's form), and /T with it at or after a time on that date. Every file backed up
loses its archive bit, as on MS-DOS, so /M then takes only what changed. /L appends to a log, BACKUP.LOG in the source's
root unless named, the date and time, then each file's diskette number and path. /A reads the last CONTROL.nnn back and
adds to it and to its BACKUP.nnn, in the format it has. The destination's own directory, its backup files and the log
are never backed up. Without /A, the destination's BACKUP.nnn and CONTROL.nnn are erased, not every file there as
MS-DOS's BACKUP erased a diskette's root, and only when the first file is about to be backed up, after a warning and a
key: a source that is mistyped or matches nothing leaves the last backup as it was. Its messages are MS-DOS's where they
say the same, and its exit codes too: 1 when no file was found, 4 when a file could not be backed up. Spanning diskettes
is a task of its own. Tested in QEMU, to a directory and to a fixed drive, and by reading the CONTROL file it wrote with
the format's code on the host.

### D182: RESTORE reads both backup formats and puts each file back where it was, by its directory or by its name

2026-12-19. RESTORE.EXE takes MS-DOS 3.3 to 5's syntax, `RESTORE source target[path[name]] [/S] [/P] [/B:date] [/A:date]
[/E:time] [/L:time] [/M] [/N] [/D]`, and reads MS-DOS's backup files and DOS64's (D180), by the signature of each
CONTROL.nnn, from CONTROL.001 until the one marked last. The source is found as BACKUP writes it (D181): a removable
disk's root, a fixed disk's \BACKUP, or a directory. The target names a directory from the root of its drive and a
pattern; a name without wildcards that the backup holds as a directory takes that directory, so a directory that was
deleted comes back by its name, as `RESTORE C:\SAVES C:\DOCS /S` after `DELTREE C:\DOCS`. Each file goes back to its own
directory, made when it is not there. MS-DOS's backups hold 8.3 names in the code page, turned into UTF-8 through the
current code page's table; DOS64's give the long name. Parts are written in order, the first truncating the file and the
next ones appending to it; the data is read through 64-bit seeks, as the C library's long is 32 bits. The last part
gives the file its time, date and attributes, but not the archive bit: the file is as it was backed up, so /M, which
takes files changed since the backup by a later time or the archive bit, leaves it until it changes again. /N takes only
files that are not there; /P asks before replacing a read-only file or one changed since; /B, /A, /E and /L compare the
backed-up date and time; /D lists without restoring. The messages are MS-DOS's, with `*** Files were backed up
mm-dd-yyyy ***` from CONTROL.001. Tested in QEMU with DOS64's backups and with an MS-DOS one written on the host from
the layout.

### D183: BACKUP fills each diskette and splits the file that does not fit, and RESTORE asks for each diskette in turn

2026-12-19. On a diskette drive, BACKUP writes as much of BACKUP.nnn as fits and asks for the next diskette as MS-DOS
asked for it, `Insert backup diskette nn in drive A:`, then a key. What fits is counted from the diskette's free
clusters when it was started, less the clusters CONTROL.nnn will take with room for two more blocks: the FAT driver is
not asked again after each write, and a disk-full error never ends a part halfway. A file that does not fit is split,
each part with its number, its offset and its size in its own diskette's CONTROL.nnn, the last part marked as the last;
CONTROL.nnn is written as each diskette is finished, marked as the last only on the final one. Each new diskette's own
backup files are erased after the same warning as the first one's (D181); one too full of other files for a part is
refused with `Insufficient space on diskette` and asked for again, under the same number. With /A on a diskette, BACKUP
asks for the last backup diskette and goes on from what is free on it. The log names the diskette each file starts on.
RESTORE, from a diskette drive, asks for each diskette from the first until the one marked last; one whose CONTROL.nnn
has another number is refused with `Diskette out of sequence` and the same diskette is asked for again, while a first
diskette without a backup ends RESTORE. A file's later parts are added to it only when its first part was restored, and
the file is listed once. Fixed disks and directories hold one BACKUP.nnn of any size, as before. Tested in QEMU with
three 1.44 MB diskettes, a 2.9 MB file split over two and another over three, comparing what was put back, and the parts
on the diskettes, with the originals.

### D184: DISKCOPY and DISKCOMP take diskettes and image files, and write DR-DOS's images

2026-12-19. DISKCOPY.EXE and DISKCOMP.EXE take MS-DOS's syntax and messages, `DISKCOPY [source [target]] [/1] [/V] [/M]
[/A]` and `DISKCOMP [first [second]] [/1] [/8] [/A]`, where each name is a diskette drive, `A:`, or an image file, so
that a diskette can be copied to an image, an image to a diskette and an image to an image, and any two compared. Drives
must be diskette drives, which DOS64_IOCTL_FLOPPY_INFO answers for, not SUBSTed or ASSIGNed letters; a blank diskette
counts, though it has no volume. A diskette is read whole into memory, track by track through the drive IOCTLs, a track
that does not read being read sector by sector and its bad sectors left as zeros with MS-DOS's `Unrecoverable read
error` message; with one drive, the target is asked for once, as on a machine with memory enough. A target diskette of
another format, or none, is formatted track by track with DOS64_IOCTL_FORMAT_TRACK as it is written (`Formatting while
copying`), and a track that does not take the data is formatted and written again; /V reads each track back. As MS-DOS's
DISKCOPY did, a copy whose boot sector has an extended BPB gets a volume serial number of its own, made from the time,
and DISKCOMP leaves the serial numbers out of the comparison. DR-DOS's /A sounds an alarm before each change of
diskette, and /M, DR-DOS's more copies of a source read once (MS-DOS's /M, copying in passes with conventional memory,
does not apply). Images are written in DR-DOS DISKCOPY's format, as Aaru's DriDiskCopy plugin documents it and DR-DOS's
own images show: the sectors, then the 51-byte signature `DiskImage 2.01 (C) 1990,1991 Digital Research Inc.` and two
copies of a 184-byte record laid out as DOS's generic IOCTL device parameters, with special functions 5, the drive's
device type (7 for a 1.44M drive, whatever the disk), attributes 2, the cylinders, the boot sector's BPB from bytes per
sector to heads, or DOS's standard one for the size when the boot sector has none, the hidden and large sector counts
zero, and the track layout's sector count. Read back, an image is DR-DOS's when its footer is and its geometry accounts
for the file's size, else the sectors alone, whose geometry comes from the boot sector's BPB or the standard sizes. Of
the 188 images in Aaru's DR-DOS test set, the footer written for each one's geometry and boot sector is byte for byte
DR-DOS's in 175; the others are of formats without a usable BPB, for which DR-DOS filled the record in its own ways. The
image code is apps/diskcopy/image.c, unit tested, and the two programs share it and apps/diskcopy/disk.c from one
directory. Tested in QEMU with two 1.44M drives: copies between diskettes and images, a DR-DOS image written to a
diskette and read back identical to the original, footer included, and comparisons that find a changed file.

### D185: Console line input takes the template a program gives it

2026-12-19. MS-DOS programs that edit a line hand INT 21h function 0Ah a buffer that already holds it, which DOS's
editing keys then take from (F1 a character, F3 the rest, Delete skipping one); EDLIN edits each line that way.
DOS64_SYS_CONSOLE_LINE takes a third argument for it, a string or NULL, which the SDK's dos64_console_line_template
passes: when it is a string and the input is the console, it becomes the template of that line in place of the previous
line read, cut to a line's length and, on a UTF-8 console, put in the code page the line editor works in. NULL, which
every existing caller passes, keeps the previous line as the template. Redirected input has no template to take from,
and ignores it.

### D186: EDLIN is FreeDOS EDLIN with MS-DOS EDLIN's syntax

2026-12-19. EDLIN.EXE is ported from FreeDOS EDLIN 2.24 (Gregory Pietsch, GPL-2.0-or-later), imported unmodified into
apps/edlin, reformatted, then changed; its files keep their license notices, and imported COPYING files are left out of
the format check. FreeDOS EDLIN changes MS-DOS's syntax so as not to need control characters, which DOS64's console
types as DOS's did, so DOS64's follows MS-DOS's: `EDLIN [drive:][path]filename [/B]`, a file name required, a .BAK file
or a read-only one refused, the file read up to its first Ctrl+Z unless /B, lines ending at CR LF or LF and written with
CR LF, `End of input file` or `New file` at the start. A line is edited with the console's DOS editing keys and itself
as the template (D185), Enter alone keeping it, and Enter alone at the prompt edits the line after the current one; text
is taken as typed, Ctrl+V and a letter typing a control character, where FreeDOS took backslash escapes that would break
paths. Insert mode ends at a line that starts with Ctrl+Z (F6) or at Ctrl+C, which elsewhere cancels the line being
typed instead of ending EDLIN. Line numbers are digits, `.`, `#`, and `+n` or `-n` from the current line, with FreeDOS's
`$` for the last line. S and R take their text to a Ctrl+Z or the end of the line, R its two strings separated by
Ctrl+Z, both without text taking the last again, and both starting after the current line; commands share a line
separated by semicolons; L, P, C, M, D and I move the current line as MS-DOS's did. As the whole file is in memory, A
says `End of input file`, and `[n]W` takes the first n lines out of memory, which E writes before the rest; E writes the
file as name.$$$, renames the old one to name.BAK, then names the new one, without asking, and Q asks `Abort edit
(Y/N)?`. FreeDOS's `E` and `W` followed by a file name, writing there instead, and its `?` list of commands remain. No
Ctrl+Z is added at the end of a file written, as DOS64's other editors add none.

### D187: EXE2BIN is Open Watcom's, under its own license, with MS-DOS EXE2BIN's behaviour

2026-12-19. EXE2BIN.EXE is ported from FreeDOS EXE2BIN 1.5a, Open Watcom's EXE2BIN, imported unmodified into
apps/exe2bin, reformatted, then changed. Its license, the Sybase Open Watcom Public License 1.0, is not compatible with
the GPL, so it stays a program of its own aggregated with DOS64, as AGENTS.md allows bundled programs, linking nothing
of DOS64's but the SDK's runtime; UPSTREAM.md lists its changes, as that license asks. It behaves as MS-DOS's EXE2BIN:
`EXE2BIN input-file [output-file]`, .EXE and .BIN by default, nothing shown when the conversion works, an image with
CS:IP 0000:0100 written without its first 100h bytes as a .COM file, a binary file with relocations made for the segment
typed at `Fix-ups needed - base segment (hex):`, and MS-DOS's messages: `File not found`, `File cannot be converted` for
a file that is not an .EXE or breaks MS-DOS's limits (64 KB, no stack, CS:IP 0000:0000 or 0000:0100, no relocations in a
.COM file), `File creation error`, `Insufficient disk space`. Open Watcom's switches stay, in either case: /Q, /H and /R
to show the header and the relocations, /L=seg for the segment without asking, and /X to convert files beyond MS-DOS's
limits. Its relocations are sorted before they are applied, as an .EXE file need not list them in the order of the
places they patch.

### D188: The disk cache is sized from memory at start, so FASTOPEN has nothing left to do

2026-12-19. The kernel makes its disk cache when it starts, before the disks are found, so every drive is cached from
its first use, its directories and FATs included: what MS-DOS's FASTOPEN remembered of file locations, the cache keeps
as sectors, and FASTOPEN is left out. The cache takes 1/128 of the memory, at least 1 MiB (256 buffers of 4 KiB) and at
most 64 MiB (16384 buffers), where it took 256 buffers on any computer; BUFFERS= still makes it larger, up to the same
64 MiB. The cache's hash table has 4096 buckets instead of 256, so the largest cache keeps chains of four sectors or so.
SHARE is left out too: sharing files with other computers is NET SHARE's (D161).

### D189: Programs change the disk cache's size, write-behind and each disk's caching

2026-12-19. Three calls let a program, SMARTDRV, change the kernel's disk cache (D188), which stays the one shared
cache. DOS64_SYS_BUFFER_SET takes a dos64_buffer_settings and changes what it sets, leaving the fields marked to be
kept: the size, from 16 to 16384 buffers, larger or smaller, written and emptied first and left as it was when there is
not the memory; the write-behind delay, 2 seconds by default, after which written sectors go to the disks once nothing
more is written; and whether what waits to be written goes to the disks when a program ends, which it now does by
default, as MS-DOS 6.2's SMARTDRV did before the prompt came back, and costs nothing when nothing waits. It gives every
setting back, so it also reads them. DOS64_SYS_BUFFER_MODE sets how a disk's sectors are kept, by the disk's index in
DOS64_SYS_BUFFER_DISK's order: not at all, read only (written to the disk at once, and kept), or read and written
behind. A disk's partitions share its mode, as they share its sectors. Removable disks now default to read only, as
MS-DOS's SMARTDRV kept diskettes, so a diskette or a flash drive taken out has what was written on it; fixed disks keep
write-behind. DOS64_SYS_BUFFER_COMMIT writes what waits to be written, and with DOS64_BUFFER_EMPTY forgets every sector
too.

### D190: SMARTDRV is MS-DOS 6.22's, on the kernel's cache

2026-12-19. SMARTDRV.EXE takes MS-DOS 6.22's syntax, `SMARTDRV [/X] [[drive[+|-]]...] [/U] [/C | /R] [/F | /N] [/L] [/V
| /Q | /S] [InitCacheSize [WinCacheSize]] [/E:ElementSize] [/B:BufferSize]`, and sets the kernel's cache with D189's
calls instead of loading a cache of its own, so it stays nowhere in memory and is run, in AUTOEXEC.BAT or at the prompt,
to change the settings. A drive alone turns write-behind off on its disk, with `+` on and with `-` turns caching off; /X
turns write-behind off everywhere, /U caching of CD-ROM drives; /C commits what waits, /R also empties the cache; /F
writes when each program ends, /N only after the delay; InitCacheSize is the cache's size in KB, from 64 to 65536.
Alone, or with /S (hits, misses and the room) or /V, it shows MS-DOS's status table, a line a drive letter with its
disk's read and write caching, and how written data goes out. /L, the size while Windows runs, /E: (checked for MS-DOS's
values) and /B: are accepted with nothing to set: the cache is not in DOS's memory, DOS64 runs no Windows, its buffers
hold whole sectors, and the kernel reads no more than asked. The banner is DOS64's, not Microsoft's.

### D191: RAMDRIVE.SYS makes RAM disks as a loadable driver

2026-12-19. RAMDRIVE.SYS takes MS-DOS's line, `DEVICE=RAMDRIVE.SYS [DiskSize [SectorSize [NumEntries]]] [/E | /A]`, in
CONFIG.SYS or with DEVLOAD, and each line makes one more RAM disk with the next free drive letter, through
dos64k_add_block_device, named ram0, ram1 and so on. DiskSize is in KB, 64 by default, from MS-DOS's 16 up to 4 GiB, as
DOS64's memory is not MS-DOS's; SectorSize is 512 by default, 1024, 2048 or 4096, MS-DOS's 128 and 256 becoming 512, as
FAT has no smaller sectors; NumEntries, the root directory's, from 2 to 1024 and 64 by default, is rounded up to fill
its sectors. /E and /A, extended and expanded memory, are accepted, as there is only the system's memory, and /Q keeps
the announcement to the log as with other drivers (D135). The disk's memory is taken a mebibyte at a time, so a large
disk needs no large run of free physical memory. It is formatted with lib/fs's FAT formatter, which picks FAT12, FAT16
or FAT32 by the size, with one FAT, media byte F8h and the label RAMDRIVE, which the formatter writes through lib/fs's
FAT driver, built into the driver with it. The kernel's own RAM disk, which nothing made, is removed. Like other fixed
disks, a RAM disk's sectors also go through the disk cache (D189); `SMARTDRV D-` turns that off.

### D192: Every command shows its usage with /?, the internal ones from COMMAND.COM's own texts

2026-12-19. As on MS-DOS, `name /?` shows a command's usage itself, without the HELP program, which stays for the full
help (revising D035): one sentence on what the command does, its syntax, and its arguments and switches, in at most 79
columns so that nothing wraps on an 80-column screen. COMMAND.COM keeps the texts of its internal commands in
apps/command/usage.c, one for each name of its builtin tables, a second name of a command showing its first name's text,
and writes them through its own output, so `DIR /? | MORE` pages them; a name with no text would still run HELP. Each
text says what the code does, read from its implementation, in DOS64's own words rather than 4DOS's or MS-DOS's. A unit
test reads COMMAND.COM's sources for the builtin tables and fails when a command has no text, a text names no command,
or a line is wider than 79 columns or not plain ASCII. Every program in \DOS64 already took `/?`; the usage screens of
25 of them are wrapped to 79 columns. Texts longer than a screen, as DIR's and COPY's, scroll as MS-DOS's did.

### D193: HELP shows topics built with DOS64, and the build fails without a topic for every program

2026-12-19. HELP.EXE is MS-DOS 6's hypertext help on lib/tui: a menu bar (File: Print, Exit; Search: Find, Repeat Last
Find), the topic's title and its pages (its main page, Notes, Examples and, for directives shared with commands,
CONFIG.SYS), its text with links, a scroll bar and a status bar; Tab, Shift+Tab, Enter and clicks follow links, Alt+B
goes back, Alt+C to the contents, Alt+N and Alt+P to the next and previous topics, F1 to HELP's own topic, Esc ends it;
`HELP topic` opens a topic, with .EXE, .COM or .BAT taken off when needed, and with its output redirected HELP writes
the topic's pages as text, which `HELP DIR > DIR.TXT` and the tests use. COMMAND.COM's HELP command runs it, and `/?`
shows a command's usage itself (D192). The topics are text files in apps/help/topics, one a topic, in a small markup
(apps/help/topics/FORMAT.md): `.topic` names, `.title`, `.page`, `<NAME>` links, `.usage NAME` for an internal command's
/? text from apps/command/usage.c, written once, `.extend` for a page added to another topic, and `.list` for CONTENTS's
lists of commands, programs, drivers and directives, made from the topics so they keep up. tools/help/mkhelp.py checks
them all, every link included, makes the INDEX, and writes \DOS64\HELP.HLP, the expanded text behind a signature line,
which HELP parses as it starts (apps/help/helpfile.c, unit tested). The build fails when a program, driver or data file
staged in \DOS64, COMMAND.COM, the VDM, an internal command or a CONFIG.SYS directive has no topic: dos64_add_help_file,
run after every directory has staged its files, gives mkhelp the list, so a program added comes with its topic, as
AGENTS.md now says; the host tests run mkhelp over the topics too. The topics cover every internal command, every
program, every driver and data file, the loader's settings in LOADER.INI and how DOS64 starts and its UEFI boot entries
(BOOT), CONFIG.SYS and each of its directives, AUTOEXEC.BAT, and the shell's language (batch files, variables,
functions, redirection, wildcards, ranges, keys, COMMAND.INI, colours). They describe what DOS64's code does, read from
it, in DOS64's own words.

### D194: SETVER sets the version the VDM tells each program as it loads, from a table beside the VDM

2026-12-19. SETVER.EXE keeps MS-DOS SETVER's table in \DOS64\VDM\SETVER.INI, lines NAME.EXT=n.nn, rather than inside
itself, and DOS64 needs no DEVICE=SETVER.EXE: the table is the VDM's, as only the DOS programs the VDM runs ask DOS for
its version that way. The VDM reads it when it starts and, through DOSBox patch 0025, looks up the file name of every
program EXEC loads, the one DOS64 started and those it starts in turn, and puts the version found in the program's PSP,
where DOSBox's INT 21h AH=30h already reads it, as MS-DOS 5 and later did; AX=3306h still gives the true version,
VDM.INI's [dos] ver, which every other program gets. A change takes effect the next time the program starts. SETVER
takes MS-DOS 6's syntax, `SETVER [drive:path] [filename n.nn | filename /DELETE [/QUIET]]`, an 8.3 file name without a
path, versions from 2.11 to 9.99 (5.0 meaning 5.00), its messages and its exit codes; drive:path, where MS-DOS's table
was, is accepted. Native DOS64 programs are not affected. LOADFIX is left out, as it has nothing to do on DOS64.

### D195: Programs can ask where an open file's data is on its drive

2026-12-19. lib/fs's drivers have a file_extents operation, which FAT and exFAT implement: an open file's runs of the
device's sectors, in the file's order, from a given run on, as many as fit; FAT follows the chain (the FAT12 and FAT16
root directory is its own area), exFAT the chain or, for a file without one, the run its allocated clusters make. The
open file is asked, not its directory entry, as its first cluster may have come with writes since it was opened.
DOS64_IOCTL_FILE_EXTENTS gives them to programs on a file's handle, in the drive's sectors, numbered as the drive IOCTLs
number them (D037), so a program can find a file's sectors and read or write them with the volume locked: FORMAT, MIRROR
and UNFORMAT keep the unformat image in a file whose sectors they reach that way, and DEFRAG will move files with them.
The SDK gives dos64_get_file_extents.

### D196: The unformat image is the old contents of the sectors a format writes, kept where a safe format leaves them

2026-12-19. MIRROR, FORMAT and UNFORMAT share lib/mirror. The image, MIRROR.FIL, holds the contents of ranges of a
volume's sectors as they were: a 512-byte header (signature, sector size, volume size, serial number, label, filesystem,
date, what saved it, the counts and a CRC-32 of the data, and a CRC-32 of itself), the table of the ranges saved, the
table of the image file's own runs on the volume, then the saved sectors. FORMAT, before a safe format, saves every
sector its format will write, which a dry run of the formatter on a device that only records the writes gives, and the
clusters after them that MIRORSAV.FIL, a grown root directory and /S's system files will take, for these overwrite old
files' data too. It writes the image as a file of the old filesystem, so in clusters no file uses, and finds its sectors
with DOS64_IOCTL_FILE_EXTENTS (D195); a safe format leaves the data area alone, so the image survives it, and FORMAT
then writes MIRORSAV.FIL in the new filesystem: the image file's runs, with a CRC-32. UNFORMAT reads MIRORSAV.FIL, then
the image straight from its sectors with the volume locked, checks both checksums, and writes the saved sectors back:
the old filesystem comes back as it was just before the format, the image's own file in it. MIRROR saves, for a damaged
or reformatted volume, the boot area, the FATs and the root directory (the FAT12 and FAT16 area, or the FAT32 and exFAT
root directory's runs, exFAT's bitmap and up-case table with them), keeping the last image as MIRROR.BAK unless /1. When
MIRORSAV.FIL is gone, UNFORMAT looks for an image's header at the start of each cluster, whose runs table then gives the
rest. A format by another program, or FORMAT /U, overwrites what it overwrites, and the image can only put back what it
holds.

### D197: UNFORMAT without an image rebuilds a FAT or exFAT volume from the directories left in its data area

2026-12-19. When no image can be found, or with /U, UNFORMAT reads every cluster of the FAT volume as it is now and
takes those that start with a "." entry naming the cluster and a ".." entry as subdirectories, each going on into the
clusters after it while it is full and they hold only valid directory entries. Each file is given, from its first
cluster on, the clusters its size needs, one after another; a file that runs into a cluster already taken is cut, its
size and first cluster written to say what it kept. The new FAT is these chains. The directories whose ".." is the root,
or a directory not found, go in the root directory as SUBDIR.1, SUBDIR.2 and on, with their "." entry's dates, their
".." pointed at the root; FAT32's root keeps the cluster the format gave it. The files of the old root are lost with it,
fragmented files come back damaged, and the volume must have been formatted again with the same layout, so that the
cluster numbers in the directories still name the same sectors, as MS-DOS's UNFORMAT also needed. exFAT directories have
no "." entries: a cluster that starts with an entry set whose checksum is right is a directory's, those another
directory's stream extension entries name are its subdirectories, and the rest start top directories, each going on
while the clusters after it start sets too. A contiguous file comes back whole; one whose FAT chain was lost gets the
clusters after its first. The new FAT and allocation bitmap start from the format's, so the files the new root holds,
such as MIRORSAV.FIL, keep theirs, and the root's top directories get entry sets named SUBDIR.n. apps/unformat/scan.c
and scan_exfat.c work on an fs_device and are unit tested on volumes filled, formatted again and rebuilt.

### D198: The kernel protects deleted files with the Delete Sentry or the Delete Tracker, which UNDELETE sets

2026-12-19. Delete protection is the kernel's, set for each drive with DOS64_SYS_SET_PROTECTION: none, the Delete
Tracker or the Delete Sentry, with the Sentry's days, percentage and file patterns and the Tracker's number of files.
DEL's syscall deletes through it. The Sentry renames a file the patterns name into the hidden \SENTRY directory as
Dnnnnnnn.DEL and records its path, size, attributes and date in \SENTRY\CONTROL.FIL; then it purges the files older than
the days set, and the oldest while the rest take more than the percentage of the drive. A file larger than that share is
deleted. The Tracker records the same and the runs of sectors the file's data is in, from the filesystem's file_extents
(D195), in \PCTRACKR.DEL, a ring of a number of records by the drive's size as MS-DOS's, then deletes it. Both files'
formats are lib/undelete, which the kernel and UNDELETE share. UNDELETE keeps the settings in \DOS64\UNDELETE.INI, in
MS-DOS's sections, and /LOAD gives them to the kernel at startup; MIRROR /T starts the Tracker without saving it, and
MIRROR /U and UNDELETE /UNLOAD stop it. UNDELETE moves a Sentry file back; from the Tracker or from the directory entry
alone, which keeps the first cluster and size, and on exFAT the whole name and whether the clusters follow each other,
it reads the data of every file chosen while its clusters are free, then writes each as a new file through the
filesystem, so no volume lock is needed and putting one back does not overwrite another. A FAT entry's lost first
character comes back from its long name's checksum when it has one, else UNDELETE asks for it.

### D199: SYSINFO names PCI and USB devices from pciids and usbids, compiled into SYSINFO.IDS

2026-12-19. SYSINFO, DOS64's MSD, names devices from the pci.ids and usb.ids databases, git submodules in third_party
(pciutils/pciids, GPL-2.0-or-later or BSD-3-Clause; usbids/usbids, GPL-3.0). tools/ids/mkids.py compiles them at build
time into \DOS64\SYSINFO.IDS: sorted tables of fixed records, one for each kind (PCI vendors, devices, subsystems and
classes; USB vendors, products and classes), each record its key and the offset of its name in a pool of strings that
are kept once. The databases' versions and header comments, which carry their notices, go in too. SYSINFO reads the file
whole, 2 MB, and finds a name by binary search; the text files would be 2.4 MB and need parsing on every start. Updating
the names is updating the submodules.

### D200: Programs read the SMBIOS and ACPI tables through two system calls

2026-12-19. SYSINFO decodes the firmware's tables itself, so the kernel gives them as they are. DOS64_SYS_SMBIOS gives
the SMBIOS version and entry point, SMBIOS 3's 64-bit one when the loader found it and the 32-bit one otherwise, and
copies the structure table into the program's buffer, as much as fits, returning its length. DOS64_SYS_ACPI_TABLE gives
ACPI tables by index, the XSDT, or the RSDT, first, then each table it lists, then the DSDT and the FACS that the FADT
names, with their signatures, lengths and addresses, and copies each one's bytes the same way. Decoding stays in the
program: the kernel only reads what it already maps for its own ACPI.

### D201: lib/tui's views: tabs, tables, trees, gauges and graphs, in MS-DOS 6's colours

2026-12-19. SYSINFO shows far more than a dialog holds, so lib/tui has views besides its dialogs: tabs, tables of
columns with headings whose cells the program gives as they are drawn, trees whose nodes are a list in order with their
depths, gauges and bar graphs in half cells, and the scroll bar they share with the dialogs' lists. A view keeps its
state in the program's structure (the selection, the first line shown, which nodes are open), is drawn where the program
says, and takes the events the program gives it, so the program lays out its windows and moves the focus. They keep
MS-DOS 6's look, with three more colours in the themes: tabs, the selected tab, and headings. The other programs keep
their dialogs.

### D202: The kernel sizes every PCI BAR when it scans the buses, and gives programs the configuration space

2026-12-19. Sizing a BAR writes ones into it with the function's decoding off for a moment, which a device in use, such
as the disk controller, must not see from a program's request. The scan sizes every BAR once, before any driver starts,
and keeps the results. DOS64_SYS_PCI_CONFIG gives a function's configuration space, 256 bytes or, through ECAM, 4096
with the extended capabilities, and its BARs as the scan found them; reading configuration space changes nothing.
SYSINFO decodes from it the interrupt, the resources, the capabilities with the PCI Express link's speed and width, and
the extended capabilities.

### D203: Disks tell programs what they say of themselves, and their health, through two IOCTLs

2026-12-19. SYSINFO shows a disk's model, serial number, firmware, features and health, which only the device's own
commands tell. Block devices have two optional operations. Identify gives what the device said of itself when its driver
found it: AHCI keeps the IDENTIFY or IDENTIFY PACKET DEVICE data it read when the port started, and NVMe identifies its
controller; a device without the operation that takes SCSI commands, as a USB disk, answers INQUIRY. SMART reads the
device's health from it now, as it changes: AHCI reads SMART READ DATA and its thresholds from a disk whose SMART is on,
and NVMe the SMART / health log page. They are DOS64_IOCTL_IDENTIFY and DOS64_IOCTL_SMART, for a drive or a whole disk,
a partition asking its disk; SMART has its own, as it sends the drive commands and only the programs that want the
health should, and its data is another kind. Decoding stays in the program.

### D204: Transfers of 16 sectors or more go around the disk cache

2026-12-19. The cache moves sectors to and from the disks one at a time, which suits the FATs and directories that
filesystems change a sector at a time but made a file's clusters, written 16 KB at a time, go to the disk as single
sectors once the cache was full: SYSINFO's disk benchmark wrote 2.2 MB/s through FAT16 where the disk read 100 MB/s. A
read or write of 16 sectors or more, as the sector IOCTLs already did, now goes to the device in one command. A long
read then takes from the cache the sectors it holds, which are newer than the disk's; a long write gives its data to the
cached copies of its sectors and marks them clean, so that the old data is never written over it. Small transfers, and
so the filesystems' structures, keep the cache and its write-behind. The same write ran at 45 MB/s.

### D205: POWER sets how the kernel halts programs that poll, and shows the power sources from ACPI

2026-12-19. MS-DOS's POWER was a driver that drove APM and, with ADV, noticed programs polling the keyboard and let the
processor rest. DOS64's kernel halts the processor whenever a program waits, so POWER keeps the part that still matters:
with ADV, a run of system calls that only asked whether a key was pressed (CONSOLE_STATUS returning 0, KEYBOARD_READ
finding none) or what time it is (TICKS, GET_TIME) halts the program until the next interrupt, after 64 of them (MIN), 8
(REG, the setting the kernel starts with) or each (MAX); any other call ends the run, so a program doing work is not
slowed. MICROSECONDS does not count: the monotonic clocks of libc and the VDM use it to time their work. STD and OFF
never halt a polling program. DOS64_SYS_POWER_SETTING sets it; DOS64_SYS_POWER_STATUS gives it with the time the
processor spent halted since start-up, which kernel_wait() counts, the polls halted, and the AC adapter and batteries as
ACPI's _PSR, _BIX or _BIF and _BST describe them. APM is not used: DOS64 runs on UEFI machines, which have ACPI.

### D206: PRINT is a resident program that feeds the printer from its timer and idle hooks

2026-12-19. MS-DOS's PRINT stayed resident and printed from the timer interrupt and INT 28h, the idle call. DOS64's
PRINT is one program: the first run stays resident with the queue, a timer hook that takes a turn at the printer every
/S DOS ticks, an idle hook that takes one whenever the system waits for a key, and a PRINT multiplex service; later runs
add files, cancel them and list the queue through that service, and pass it paths it copies, as resident programs share
the address space (4.6). A turn reads the first file /B bytes at a time and writes them to the device for at most /M
ticks; character devices report how much a busy printer took, so a printer off line or out of paper is tried again /U
ticks later where it stopped. /D, /B, /U, /M, /S and /Q keep MS-DOS's meaning and defaults. A file canceled while it
prints ends on the paper with a note and a form feed, as on MS-DOS. The turns come at the safe points where hooks run,
so a program that computes without system calls pauses the printing.

### D207: DEFRAG moves clusters in an order that a power cut cannot turn into lost data

2026-12-19. DEFRAG reads the volume itself, FAT12, FAT16, FAT32 or exFAT, into a model of every file's and directory's
clusters and the place of its entry, instead of asking lib/fs, which hides where data lies. Each move of a run of a
file's clusters copies them to free clusters and reads the copy back; chains the new clusters into what follows the run,
and marks them in exFAT's bitmap, while nothing points at them; relinks the file, through the cluster before the run or
its entry; and frees the old clusters last. A cut before the relink leaves the new clusters lost, which CHKDSK reclaims;
after it, the old ones. Moving a FAT directory's first cluster also rewrites its "." in the copy and its subdirectories'
"..", which a cut can leave stale but which point at a whole copy. An exFAT entry set's stream entry and checksum are
written in one write when they share a sector, and the root's cluster in exFAT's backup boot region before the main one,
each region in one write, so that one region is always whole. exFAT files without a FAT chain are chained before part of
them moves, and lose the chain again when they end up in one piece. The bitmap, the up-case table, and FAT12's and
FAT16's root never move.

### D208: DEFRAG's full methods place each object in turn, a run no longer than the free space at a time

2026-12-19. DEFRAG offers MS-DOS DEFRAG's full optimization (/F) and unfragmenting files only (/U), and Norton Speed
Disk's full optimization with the directories first (/FD) and with the files reordered directory by directory after them
(/FF), unfragmenting free space (/Q) and directories only. The full methods and directories only order the objects, put
files whose names match the patterns to place first before the other files, and give each object the next clusters from
the start of the volume, past those that never move: the bitmap and up-case table of exFAT, bad clusters, hidden and
system files unless /H, files an unmovable pattern names, and MIRROR.FIL and MIRORSAV.FIL, whose clusters MIRORSAV.FIL
records for UNFORMAT. exFAT's short name files (D016) are hidden and system but found by name, so they move. Around
clusters that never move, files whole come first, then the free space in one piece, then the order: a gap too small for
the next object is filled with later objects that fit whole, of its kind first; when none fits, the object goes to the
first gap that holds it, if what remains still fits after it, and the gaps passed are filled by later objects that fit;
only an object no gap holds is cut. An object is put in place a run at a time: whatever is in the run's way moves to
free space, beyond the object's place if there is room there, then the run moves in. A run is never longer than the free
clusters, which moves do not change, so the volume needs one free cluster to be optimized at all. /U moves each file in
pieces whole to the first free run that holds it and leaves the others; /Q moves the last run of data into the first gap
until the data is packed, leaving the files in the pieces they had. Stopping between moves leaves the volume whole.

### D209: DEFRAG sorts a directory by writing it sorted to free clusters, directories first and deleted entries kept

2026-12-19. /S sorts each directory's entries by name, extension, date and time, or size, ascending or descending.
Subdirectories come before files, as DIR /OGN lists them; ties keep their order. "." and "..", the volume label, and
exFAT's bitmap and up-case table entries stay first; deleted entries, which UNDELETE reads, follow the live ones instead
of being dropped; the unused entries after them are cleared. A directory is cut into records, a FAT file's long name
pieces with its short entry or an exFAT entry set, and sorted only when every entry belongs to one: orphaned long name
pieces or entries DEFRAG does not know leave it as it is. The sorted directory is written to free clusters and relinked
with the move engine (D207), so a power cut leaves either order whole; FAT12's and FAT16's root, which has a fixed
place, is written over in one write. exFAT's short name file (D016) is keyed by long name, so it needs no change.
Clearing unused space writes zeros over every free cluster, so that deleted data cannot be read back; it also ends what
UNDELETE could recover.

### D210: DEFRAG locks the drive while it works, and shows its map from the model and the drive's reads and writes

2026-12-19. DEFRAG reads a drive with DOS64_IOCTL_READ_SECTORS while it shows it, and locks it with
DOS64_IOCTL_LOCK_VOLUME while it sorts, optimizes and clears: the lock dismounts the volume, so no file is open on it
and no cache holds its old FAT or directories, and the model is read again under it; unlocking flushes the disk cache
and the volume is mounted afresh when next used. That works on the drive DOS64 started from while COMMAND.COM runs from
it, as the shell keeps no file open. The screen is MS-DOS DEFRAG's: a map of blocks of clusters (used, unused, bad,
unmovable, and r and W where the drive is read and written, as the I/O passes through DEFRAG's device), a status box and
a legend, with the recommendation after the drive is read: Full Optimization when there are gaps among the data that can
move, Unfragment Files Only when files are in pieces but the data is packed, or none. Speed Disk's tools are its
Information menu: the statistics, a fragmentation report as a tree of directories and a table of files, and a walk
through the map's blocks listing the files in each. Esc is noticed between moves, which leave the volume whole. With a
drive and a method on the command line, DEFRAG works without asking and prints how it ended; its exit codes are MS-DOS
DEFRAG's.

### D211: exFAT mounts from its backup boot region, read only, when the main one is damaged

2026-12-19. exFAT keeps a backup of its boot region twelve sectors after the main one. When the main region is not an
exFAT boot region or its checksum does not match, as after a write cut short, lib/fs mounts the volume from the backup
region instead, read only, so that the files can be read and copied but nothing is written to a volume whose first
sectors are wrong until they are repaired. A volume whose regions are both damaged is not mounted.

### D212: SETUP writes the disk through its sectors, with lib/part and lib/fs and a write cache of its own

2026-12-19. SETUP installs DOS64 from the drive it runs from, the CD or a disk DOS64 started from, on the whole of a
disk, which gets a new GPT (by default) or MBR, on its free space, or on a partition there is, formatted or keeping its
files, as an installation is updated. Its partitions are laid out as the disk images' (D039): FAT first and an 8 MiB EFI
System partition after it, exFAT after its EFI System partition, on MiB boundaries; a disk that has an EFI System
partition keeps it, a FAT partition on a disk without one takes the loader itself, and a partition there is that is
formatted as exFAT on such a disk gives its first 8 MiB to a new one, which keeps the images' order; when it is a
logical partition or the table has no room for another, and when an exFAT partition keeps its files, exFAT is not
offered. FAT16 stops at 2 GiB and FAT32 starts where 65525 clusters of a sector fit; a partition keeps its MBR type when
it already stands for the file system, as 06h does for FAT16. SETUP writes the table with lib/part, formats with lib/fs
and copies the files through lib/fs's drivers over the disk's sector IOCTLs, so that the new partitions need no drive
letter, which the kernel gives them only when it starts again. lib/fs writes a FAT file a cluster at a time and each FAT
copy a sector at a time, each a system call that the kernel writes through, about 0.4 MB/s: SETUP puts an 8 MiB write
cache between them, which keeps what is written, the FAT's sectors rewritten again and again included, and writes it
sorted in runs of 1 MiB when full and at the end, and the copy goes at about 20 MB/s. The components are DOS64
(DOS64.SYS, COMMAND.COM, `\EFI` and `\DOS64`), always, and the demos, the SDK (`\DEV` and `\SAMPLES`) and the test
programs (`\TESTS`), which are optional, the last left out unless asked; a component not on the source is not offered.
The room they take is counted for every cluster size, files and directories rounded up to clusters, and checked before
anything is written; on a drive that keeps its files, what it has of them already counts as free. No CONFIG.SYS or
AUTOEXEC.BAT is written: DOS64 starts with its defaults without them. The program shows MS-DOS 6 Setup's screens, the
settings to check and change before anything is written, and installs without them with `/DISK:n` or a drive and
switches; it locks the drives it writes over, cannot erase the disk it runs from, and makes the firmware's Boot####
entry with lib/efiboot, first in BootOrder unless `/LAST`. After the partition table changed it only restarts, as the
kernel's drive letters still follow the old one.

### D213: Packages are ZIPs compressed with Zstandard, with DOS64's own manifest, and PKG installs FreeDOS's too

2026-12-19. DOS64 is installed, updated and extended through packages. DOS64 itself is one package, `DOS64`, as it is
built and tested as one; the demos, the SDK, the test programs and each program of the backlog that does not belong to
DOS64 are packages of their own. A package, `NAME.PKG`, is a ZIP archive whose files are compressed with Zstandard
(method 93 of the ZIP specification), so that the container is one that tools know and its contents are smaller and
faster to unpack than deflate's. DOS64's own format is what is inside: the manifest `PACKAGE.INI` (name, version, title,
description, group, the licenses by SPDX identifier, where the source is, as the repository and the commits of DOS64 and
its submodules, the dependencies and conflicts, and every file with its size and SHA-256, configuration files marked),
the files at their paths from the drive's root, and the components' license texts under `\DOS64\LICENSES`. That gives
every package its licenses and the way to its source, as the GPL asks of what is distributed. Every package installed is
remembered, whether DOS64's or FreeDOS's and whether PKG, SETUP or the build of the images installed it: its record in
`\DOS64\PACKAGES` holds its manifest, or a FreeDOS package's LSM, every file it put with its size and SHA-256, and the
directories it made, so that it can always be uninstalled. The `DOS64` package itself is never removed, only upgraded. A
file belongs to one package, and a package whose files another owns is refused. Removing a package removes its files
that are unchanged since it was installed and the directories left empty, and keeps and lists those the user changed;
verifying one checks its files, and an upgrade keeps the files the user changed, putting a configuration file's new
version beside it as `.NEW`.

When PKG installs or upgrades the `DOS64` package, it puts the new loader on the EFI System partition of the drive's
disk and updates the drive's boot entry, as SYS does, through `lib/efiboot`, leaving the partition alone when it has
that loader already. PKG works from the command line, with commands for scripts and batch files, and without parameters
opens a TUI that does the same: the packages by group with their descriptions, search as you type in names and
descriptions, and packages checked to install, upgrade or remove together. A repository is a directory, on the CD or any
drive, or a URL, reached over HTTPS with mbedTLS, holding the packages and `INDEX.INI`, which lists each one's kind,
version, file, size, SHA-256 and dependencies and is signed with ECDSA P-256 by the key the build is given
(`DOS64_PACKAGE_KEY`, a private key that stays with whoever publishes DOS64, which `mkpkg key` makes, by default
`~/dos64-packages.pem` when there is one): `INDEX.SIG` holds the signature of the index's SHA-256 and the signing key's
ID, the first 16 bytes of the SHA-256 of its public DER form, and the public keys committed in `packages/KEYS` are
installed in `\DOS64\PKGKEYS`; PKG trusts the public keys in `\DOS64\PKGKEYS`, and an unsigned repository only when
told. PKG's repositories are listed in `\DOS64\PKG.INI`; without any, it uses `\PACKAGES` on the drives that have it, as
DOS64's CD does, and when the network is set up, DOS64's own, `https://claunia.com/dos64/packages`. A network repository
is reached over HTTP or HTTPS by PKG's own HTTP/1.1 client, the SDK's TLS client checking the server's certificate; its
index is kept in `\DOS64\PKGCACHE\NAME`, fetched again by `PKG UPDATE` or when there is none, a fetch that fails leaving
the one kept, and its packages are downloaded there, resuming what was cut short, checked against the index, and deleted
once installed. One repository may hold DOS64's `.PKG` files and FreeDOS's `.ZIP` packages side by side: `mkpkg`, which
makes the packages, also makes the index of such a directory, taking a FreeDOS package's entry from its `APPINFO\*.LSM`.
Installing, upgrading, removing and verifying are `lib/pkg`'s, over any drive through a small interface of file calls,
which PKG gives with DOS64's system calls, SETUP with lib/fs over a disk's sectors and the tests with a directory of the
host; a record is written as incomplete before the first file and complete after the last, so that a package whose
installing stopped half way is still removed whole. PKG also installs FreeDOS's packages, ZIPs with deflate and an
`APPINFO\*.LSM`, from a file or a FreeDOS repository: they go to `C:\FREEDOS` as FreeDOS lays them out under its
`%DOSDIR%`, their sources only when asked for, with the LSM kept beside their record, and are recorded with their files,
so that they are removed whole; their programs, 16-bit, run in the VDM. The packages are defined in `packages/NAME.INI`:
the manifest's fields, the paths of the staged tree the package owns (a file belongs to the package with the longest
path holding it, so that a program of its own in `\DOS64` can be one), and its components' licenses with their texts in
the repository; `mkpkg` makes them on every build that changes them, failing when a staged file belongs to no package.
The format's code is `lib/pkg`, as PKG, SETUP and the host tools that make the packages and the images use it. SETUP
never runs PKG: it knows packages itself, and installs only from the local repository, `\PACKAGES` on the medium it
started from, never from the network, reading the repository's index, checking its signatures, installing the packages
and recording them with `lib/pkg`, as PKG does, so that installing DOS64 depends on no other program; Zstandard and zlib
(for FreeDOS's deflate) are submodules built into the SDK's sysroot, under their BSD and zlib licenses. mkimage makes
two USB images of the packages, to be written to a stick: the installer, which has DOS64 alone to start from and every
package in `\PACKAGES` as a repository, and starts SETUP when it boots, SETUP installing from there; and the live image,
with every package installed, with its records, to use DOS64 from the stick. Both are FAT32 disks with an EFI System
partition, made by mkimage from directories that `mkpkg install` fills from the build's repository with `lib/pkg`, as
PKG installs on a drive: every package for the live image; DOS64 alone for the installer, beside the repository in
`\PACKAGES` and an AUTOEXEC.BAT that runs SETUP. (Superseded by D300: one USB image and one DVD, each live and
installer.)

### D214: DOS64's built-in PATH is its own directory alone, and AUTOEXEC.BAT adds the rest

2026-12-19. The environment the kernel gives the first program sets PATH to `\DOS64` on the drive DOS64 started from,
and nothing else; the root directory is no longer in it. Any other directory to search, the user's or a package's, goes
in AUTOEXEC.BAT, as `PATH %PATH%;C:\UTILS`, so that the search path is in one file the user reads and edits, and not
partly built into the system. PKG keeps to this: installing the first FreeDOS package adds `PATH %PATH%;C:\FREEDOS\BIN`
to AUTOEXEC.BAT, making the file when there is none, and removing the last takes the line out again; the shell running
keeps its PATH, which the user sets with the same line or by starting DOS64 again.

### D215: Each package is signed on its own, beside the repository's index

2026-12-19. A package is no longer trusted only through the signed index that gives its SHA-256: each file a repository
holds is signed too, with the same ECDSA P-256 keys and form as `INDEX.SIG` (the signature of the file's SHA-256 and the
key's ID), in `FILE.SIG` beside it (`debug.zip.SIG`, `DOS64.PKG.SIG`). `mkpkg index --key` writes them with the index,
from the SHA-256 it computes for the index, and deletes them when it runs without a key, so that no stale signature is
left; `mkpkg sign --key` signs files one by one. PKG fetches the package's signature after checking its size and SHA-256
against the index, and installs it only when a key of `\DOS64\PKGKEYS` verifies it; a signature that does not verify
refuses the package always, even with `/UNSIGNED`, which lets only a package with no signature in. A package copied out
of its repository thus carries its own proof of origin, and an index signed by one key cannot vouch for a package the
publisher did not sign.

### D216: FreeDOS's repositories are read as FreeDOS publishes them, and the newest version of a package wins

2026-12-19. PKG reads a FreeDOS repository as FreeDOS's servers publish it, rather than asking for a DOS64 index of it:
a repository without `INDEX.INI` but with `index.gz` is one group of FreeDOS's packages, its index a gzip'd list,
tab-separated, of each package's name, version, description and its ZIP's CRC-32, under an `FD-REPOv1` line. The index
gives no size, no SHA-256, no dependencies and no signature, so the package downloaded is checked by its CRC-32 alone,
its size is shown as `?`, and the repository, which nobody signed, is used only with `/UNSIGNED`, as any unsigned
repository is; DOS64's own repository, which mirrors FreeDOS's packages signed, is the way to have them checked. `PKG
REPO ADD prefix FDNPKG.CFG`, a file or an address ending in `.CFG`, adds every repository that FreeDOS's FDNPKG
configuration names on its `REPO` lines, as `prefix-GROUP`, so FreeDOS 1.3's fourteen groups are added at once; PKG
holds 32 repositories. A package may be named by its file, `PKG INSTALL D:\DEBUG.ZIP`: it is the only offer of its name,
checked by its `.SIG` beside it or installed unsigned with `/UNSIGNED`. When several repositories offer a package, PKG
takes the newest version, whichever repository has it; of the same version, the repository listed first, and the others'
are not offered at all, so a list shows it once.

### D217: SETUP installs DOS64's packages from its own medium, with lib/pkg, as PKG does

2026-12-19. SETUP's components are no longer fixed lists of paths it copies: they are the DOS64 packages of the
repository in `\PACKAGES` on the drive it runs from, the CD or the installer's USB stick, which is the only repository
it uses (D213). It reads `INDEX.INI`, checks `INDEX.SIG` with the keys of the drive's `\DOS64\PKGKEYS` when the index is
signed, reads each package's manifest for the room it takes, and offers DOS64 itself, always installed, and the others,
all chosen but the tests; a package that one chosen needs is chosen with it. It installs them with lib/pkg's
`pkg_install()`, each before those needing it, through a `pkg_target` over the lib/fs volume it writes through the
disk's sectors, writing over what a kept installation has, and records them in `\DOS64\PACKAGES`, so the installed
system's PKG knows them. Each package is checked against its index entry and its own signature, which must verify when
there is one, and must be there when the index is signed; a repository with no signature at all is accepted, as it comes
with the SETUP that reads it. FreeDOS's packages, and the packages of any other repository, are PKG's to install once
DOS64 is. The CD holds the repository, beside its staged tree, so that SETUP installs from it too.

### D218: The console draws VGA's 9-dot character cells

2026-12-19. Changes D012's 8-dot cells. VGA's text modes clock 9 dots across each character, 720 by 400 in 80 by 25: the
font's 8 and a ninth, which repeats the eighth in the line-drawing characters, C0h to DFh, so that their lines meet, and
is the background in the others, so that characters have a column between them, as the blocks of MS-DOS's Defrag map do.
The console now draws its text cells the same way, the cursor, the mono underline and the mouse's text cursor taking the
nine dots, and the halves of a character of two bytes joined by their ninth dot. The lines are scaled by the most the
screen's height takes, and the dots as much across; a screen too narrow for that, as 1280 by 800 is for 720 dots at
twice their size, gives each cell what it has, 16 pixels there, as a monitor squeezed VGA's 720 dots into its width: the
dots that get a pixel less are the last two, the glyph's eighth column, which VGA's font leaves blank but in the
line-drawing characters, and the ninth. Graphics modes are unchanged.

### D219: The display's EDID comes from the firmware's GOP, through BootInfo

2026-12-19. Without a video driver of its own DOS64 cannot read the monitor's EDID over DDC, which VBE's INT 10h
AX=4F15h did on BIOS machines. UEFI's GOP drivers read it themselves, and may install it on their handle as
`EFI_EDID_ACTIVE_PROTOCOL`, the EDID in use, and `EFI_EDID_DISCOVERED_PROTOCOL`, the one the monitor gave. The loader
looks for them on the handle of the GOP it chose, the active one first, and copies up to 1 KiB, the base block and seven
extensions, into BootInfo, whose version becomes 2; `DOS64_SYS_VIDEO_EDID` gives it to programs, which read it as they
please: SYSINFO decodes the base block. Firmware that installs neither, as OVMF's video drivers do not, gives none, and
the system call says so. The native drivers of M35 will read the EDID themselves.

### D220: REXX is Regina, built as its DOS port on a layer over DOS64's API

2026-12-19. PC-DOS 7's REXX was IBM's own, which is not free; Regina REXX, LGPL-2.0-or-later, is the free REXX that runs
on DOS, OS/2 and Windows and has OS/2's and PC-DOS's functions. Its release is imported as it is in
`third_party/regina`, copied with `apps/rexx/patches` applied into the build directory and built with the SDK as
`REXX.EXE` from the objects its DJGPP makefile lists, defining `DOS`, so that names, paths, line ends and its OS layer
are DOS's. What it takes from POSIX, D111 keeps out of the SDK: `apps/rexx/include` gives it the headers it includes,
which all take `dos64rexx.h`, and `apps/rexx/dos64.c` implements them on DOS64's calls: handles, `stat()` from the
file's information, `dup2()` as DOS64's redirection, `_fullpath()` as TRUENAME, `system()` as `COMSPEC /C` run through
`dos64_exec`, SIGINT as the Ctrl-C handler, which returns 1 so that Regina raises HALT and goes on, and the sockets of
its external queue (`RXQUEUE`, `queue@host`) as DOS64's. DOS's interface, `<dos.h>`, is the SDK's (D221). Commands run
through COMMAND.COM, and `ADDRESS ... WITH` redirects them through temporary files in `%TEMP%`, as on DOS. The patches
are the few lines where Regina must know it is on DOS64: 64 bits, `USERID()`, the OS layer's name, the CPU time,
`closesocket()`, a drive's root in full names, and `/?`. As on DOS, a Ctrl-C waiting is noticed by cooked console
output, which drops what it had left to write, so that a script that only SAYs and sleeps can be halted.

### D221: The SDK has the DOS C libraries' `<dos.h>`

2026-12-19. Programs written for DOS's C compilers, and the ports that have a DOS build, as Regina's, use `<dos.h>`:
`_dos_getdrive()`, `_dos_setdrive()`, `_osmajor` and `_osminor`, the date and time, `_dos_getdiskfree()`, files'
attributes and times, and `_dos_findfirst()`, as Microsoft C, Watcom C and DJGPP have them. They are DOS's API, which
DOS64 reimplements, so libdos64 gives them, on DOS64's calls, not each port: drives are 1 for A:, attributes and times
are DOS's, errors are DOS's codes, and a search gives 8.3 names, as on DOS, `_dos_findclose()` ending it. The
interrupts, `int86()` and the far pointers of 16-bit DOS have no meaning in 64 bits, and are not there.

### D222: PC-DOS 7's REXX utilities are built into REXX.EXE

2026-12-19. PC-DOS 7's REXX came with 24 utilities, RXCHDIR to RXWRSCR, in place of OS/2's REXXUTIL: external functions
in `.RX` files, 16-bit programs that took their arguments and gave their result through far pointers in their PSP. DOS64
cannot run such files in REXX's process, so the utilities are Regina's built-in functions instead, which
`apps/rexx/rxutil.c` implements on DOS64's calls and the patch adds to Regina's table. A program's own labels still come
first, as with PC-DOS's search order. They behave as the PC-DOS 7 REXX reference describes them: changes return 0 or
DOS's error code, questions the empty string when there is nothing to give, and RXCLS and RXWRSCR write to the screen
through the video calls, not to standard output. Where the reference says no more, DOS64 chooses: RXFINFO's attributes
are five letters, `DAHRS`, as its example's `-A---` has the archive bit second; RXQSYS gives `80686` for the processor,
the family of every x86-64 one, `1` for the FPU, `VGA`, `COLOR` and `ENHANCED`, and counts the floppy and fixed disks
and the serial and parallel ports DOS64 found; and RXWRSCR returns how many characters it did not place, where the
reference's example counts one fewer than fit.

### D223: REXX programs can be .BAT files, as on PC-DOS 7

2026-12-19. PC-DOS 7's REXX programs were `.BAT` files that start with a comment, run by typing their names, and its
external functions written in REXX were `.BAT` files too. COMMAND.COM looks at the start of every `.BAT` file it is
about to run, typed, run from a batch file or with CALL, or AUTOEXEC.BAT: when the first characters after blanks are
`/*`, it runs the file through `REXX.EXE`, found as programs are, as a program rather than as a batch file, so the shell
or the batch file that ran it goes on when it ends, its exit code the ERRORLEVEL. `.BTM` files stay 4DOS's. Regina looks
for a program named without an extension, and for external functions, as `.BAT` files first, then `.REXX`, `.REX` and
`.CMD`; Regina's `.RX` is left out, as PC-DOS reserved it for its compiled utilities. PARSE SOURCE already gives `DOS`,
how the program was called and its full name, as PC-DOS's did.

### D224: A program can set its parent's environment, which takes the changes when it ends

2026-12-19. DOS programs changed COMMAND.COM's master environment by finding it through the PSPs, which PC-DOS 7's REXX
did for `VALUE(..., 'DOSENVIRONMENT')`, and MS-DOS's APPEND /E for its list. DOS64's COMMAND.COM keeps its variables in
its own memory, and a program's environment is a copy, so no program could change the shell's. `DOS64_SYS_PARENT_SETENV`
lets a program ask: the kernel keeps the change, `NAME=value`, with the parent, up to 32 KB of them, and the parent
takes them with `DOS64_SYS_ENVIRONMENT_CHANGES`, oldest first, an empty value removing the variable. COMMAND.COM takes
them after each program it runs and sets them, as SET would, so they reach the shell only when the program ends, and
only the program's parent: a program run by a program sets that program's. A parent that never asks frees them when it
ends.

### D225: REXX runs REXXDUMP itself

2026-12-19. PC-DOS 7's REXXDUMP.EXE listed the variables of the REXX program that ran it, which it reached through a
pointer to REXX's variable pool in its PSP. A DOS64 program cannot reach another's memory, so there is no REXXDUMP.EXE:
when a program gives COMMAND.COM, or any environment of the shell's, the command `REXXDUMP`, or `REXXDUMP.EXE`, with
nothing after it, REXX runs it itself, as the reference's example shows it: `Source info:` and PARSE SOURCE's string,
then each variable of the current procedure as `NAME="value"`, compound ones as `STEM.TAIL`, on standard output, RC 0.
PC-DOS listed them newest first; Regina keeps them hashed, with no order, so DOS64 lists them in alphabetical order.

### D226: XDF's layouts are XDF.COM's and XDFCOPY's, in lib/floppy

2026-12-19. IBM's eXtended Density Format puts 1.52 MB on a 5.25" high density disk and 1.86 MB on a 3.5" one: 19 and 23
logical sectors a track, recorded past cylinder 0 as a few sectors of 1 to 8 KB numbered 80h plus their size code, some
of a logical track on the other head, and on cylinder 0 as 512-byte sectors from 81h on beside eight standard ones, 1 to
8, a little FAT volume that tells other systems what the disk is. Nothing describes it but its programs, so
`lib/floppy/src/xdf.c` holds the tables PC-DOS 7's XDF.COM and XDFCOPY 1.7d hold, read from them: each logical sector's
sector, cylinder 0's with the second FAT read from the first and clusters 2 to 6 without any; and each track's format,
cylinder 0's IDs in XDFCOPY's order and gap 3Ch, the other tracks as 128-byte sectors with gap 29h (5.25") or 7Ah
(3.5"), of which those where the big sectors start bear their IDs, laid in turn by cylinder and head as XDFCOPY lays
them; FORMAT TRACK fills them with 69h. They agree with fdutils' xdfcopy, found apart, and with an ImageDisk image of an
XDF disk. The floppy controller driver and XDFCOPY both use them. An image file holds the logical sectors, but the
standard sectors in the place of the second FAT's first eight and again from 4 on in that of clusters 2 to 6, as the XDF
images there are have them, so that an image keeps the whole disk. 3.5" ED XDF, 3.68 MB, is left out: XDF.COM and
XDFCOPY map its cylinder 0 differently.

### D227: Raw floppy IOCTLs address sectors by their ID fields

2026-12-19. FORMAT's floppy IOCTLs (D069) take standard formats, 512-byte sectors numbered from 1, which every floppy
drive reads, USB's through UFI's block addresses. XDF and formats like it need what only the floppy controller does: a
sector named by its ID field, of any size from 128 bytes to 16 KB, and a FORMAT TRACK of any list of IDs, with its own
size, gap and fill. `DOS64_IOCTL_FLOPPY_READ_RAW`, `WRITE_RAW` and `FORMAT_RAW` give them to programs, at the data rate
they name, through the block layer's optional raw operations, which only the floppy controller's driver has: USB floppy
drives, and other drives, answer `DOS64_E_NOT_SUPPORTED`. Writing and formatting a volume's disk need its lock, as
sector writes do; the disk cache is emptied first, and the driver finds the disk's format again before the next read, as
after a disk change.

### D228: The floppy controller driver reads XDF disks itself, which XDF turns on

2026-12-19. PC-DOS 7's XDF.COM stayed resident and translated INT 13h's reads of an XDF disk's logical sectors into
those of its big sectors. DOS64's programs reach disks through the kernel, so the floppy controller driver does it:
`DOS64_SYS_XDF` turns its XDF view on and off, which `XDF` and `XDF /U` call, with XDF.COM's messages. With the view on,
a 5.25" high density drive or a 3.5" one looks at a disk for an XDF boot sector, 81h on cylinder 0, before its standard
formats; an XDF disk is then 3040 or 3680 logical sectors through D226's layout, and the FAT12 driver mounts it as any
other volume, as its BIOS parameter block describes it. The driver reads a logical cylinder at a time into a cache, from
its sectors from 81h on, and writes the sectors that hold what was written, whole; it never writes the second FAT, which
it reads from the first, nor where there is no sector, which reads as zeros. The view is off until XDF turns it on, as
on PC-DOS, and turning it on or off makes the drives look at their disks again. USB floppy drives read only standard
formats, so they have none.

### D229: MAXVIEW is DOS64's ViewMAX, drawn on VGA's 640x480 mode

Replaced in part by D251: MAXVIEW's drawing and controls become Sapphire, a library for every graphical program.

2026-12-19. DR-DOS 6's graphical shell, ViewMAX, ran on GEM's AES and VDI. DOS64's, MAXVIEW, is written from the ViewMAX
User Guide (2nd edition, August 1991), its screens, menus, dialogs and keys, with no GEM code, as other programs are
from their documentation; ViewMAX's own menu bears MAXVIEW's name, and its TaskMAX commands are left out. It draws on
VGA's 640x480 16-colour mode, ViewMAX's on VGA, which DOS64 maps into the program a byte a pixel and scales onto the
display, with the kernel drawing the mouse pointer over it; text takes the console's 8x16 font, in its code page, and
icons' names its 8x8 one. Its drawing, `gfx.c`, calls nothing of DOS64's and is unit tested on the host; `screen.c` and
`input.c` hold what does, the mode, the fonts and the events, polled. Its code stays in `apps/maxview`, as only it uses
it. It is built from its first task on, and put in `\DOS64`, with its HELP topic, once it can be used. Its look is
ViewMAX/2's in its Colour scheme, measured from screenshots of it on VGA: a blue desktop; raised things with a black
border, white top and left edges, dark grey bottom and right ones and a cyan and grey face, buttons with rounded
corners; title bars patterned, their title in a white box, an inactive window's plain and dimmed; dialogs with a dotted
title bar over a white panel and their buttons below it; and a red bar under each underlined letter. Its alerts' icons
are its own. Its desktop is ViewMAX's: two windows, the top one split into the current drive's tree and folder, the
bottom one with the drives, each opening a drive or a folder in place and closing back up to the drives; folders' items
in ViewMAX's orders and through its wildcards, as icons or text. It shows long names, cut with a ~ to the 12 characters
of an icon's cell, which the 8x8 font makes 96 pixels wide where ViewMAX's smaller font made 80; it leaves out hidden
and system files, as DIR does; and its icons are its own drawings. The mouse's presses and releases are counted by DOS64
between two looks, so that a click quicker than a look is not lost.

The File menu's commands work on the files themselves through DOS64's calls: copying keeps a file's modified time and
its read-only and archive attributes, merges a folder into a folder of its name and never copies a folder into itself,
asks for a new name on a conflict, and counts what it will do first, as ViewMAX's dialogs show; deleting stops at a
read-only file. Dragging icons copies them onto the folder, drive or window they are dropped on, after the pointer has
moved 4 pixels, with a hand pointer while it drags. Show contents is MAXVIEW's own viewer, text or hexadecimal, Ctrl+T
switching between them, for files up to 16 MB. Programs, Undelete and Format diskette (diskette drives only) run through
`COMSPEC /C`, and Enter DOS commands runs `COMSPEC` itself, with the graphics mode closed and the screen cleared, in the
folder shown, and come back to MAXVIEW, after a key for the programs it waits on; a program's name with blanks in it is
given in quotes, which COMMAND.COM takes as 4DOS does. Password and Global password stay dimmed until DOS64 has DR-DOS's
passwords.

### D230: MAXVIEW's colour schemes are DR DOS 6's, in GEM's palette

2026-12-19. MAXVIEW's colour schemes are the eight colour sets DR DOS 6's VIEWMAX.INI defines (Monochrome, Color,
LCD/Plasma, Bright, Pastel, Pasture, Trad and Sunset), kept as that file gives them, in GEM's VDI terms: for each of six
parts a foreground and a background colour, an interior and a style. What each part paints was found by running DR DOS
6's ViewMAX in a virtual machine with each set and measuring its screens: Name is an active window's title bar, Info the
information lines, Slctdname the other windows' title bars, under a white checker that dims them, Desktop the space
between the windows and the Color Schemes dialog's sample, Slider the scroll bars' tracks, and Button raised things
(buttons, sliders, dialogs' frames). GEM's eight patterns go from an eighth of the pixels in the foreground to all of
them, as measured; hatches, which no set uses, are taken as patterns. MAXVIEW loads GEM's palette on VGA, as ViewMAX
did, measured from it: its six full colours at full brightness (pure blue, cyan and so on, where VGA's light ones are
paler) and its dark colours and greys at VGA's levels, the dark grey a little lighter; so GEM's colours 0 to 15 are
MAXVIEW's white, black, light red, light green, light blue, light cyan, yellow, light magenta, light grey, dark grey,
red, green, blue, cyan, brown (GEM's dark yellow) and magenta. It sets the DAC entries its colours' palette registers
name, and gives the display back as it found it. The Color Schemes dialog previews the set chosen in its own colours, as
ViewMAX's does, through a hook the dialogs call when a list box's line changes.

### D231: MAXVIEW's programs list takes ViewMAX's form

2026-12-19. MAXVIEW's programs list holds what ViewMAX's [Programs] list does, in the same form, as `(P:15,15) EDIT.EXE
*.TXT,*.INI`: whether the application takes parameters (P) or not (M; ViewMAX's p and m, which asked for full memory,
are the same on DOS64), its icon set and its documents', its name or a pattern of names, and up to eight document types;
ViewMAX's lines for folders and GEM's programs are left out. MAXVIEW starts with patterns for the types that run, which
take parameters, and DOS64's EDIT, REXX and DEBUG. The last application configured for a type opens its documents, as
the guide says, found in the document's folder or else on PATH, the search path; one that takes parameters asks for them
in the Open Application dialog, the document's name filled in, and one that does not runs at once. A program with no
entry of its own takes its pattern's. MAXVIEW's sixteen icon sets are the kinds of program the guide's chapter 5 names
(Accounting to Word Processor), in its own drawings: an application is a window and a document a folded page, as the
generic ones, each with the set's sign; a set's number in the list is MAXVIEW's, so ViewMAX's numbers past them are
taken as the generic set. A list box can show one page a line, drawn by its dialog, as the Icon type window shows one
set at a time; Configure application is dimmed unless an application or a document is selected, as in ViewMAX.

### D232: MAXVIEW.INI takes VIEWMAX.INI's layout

2026-12-19. MAXVIEW keeps its settings in MAXVIEW.INI beside MAXVIEW.EXE, as MIXER keeps MIXER.INI, in the layout of DR
DOS 6's VIEWMAX.INI so that one reads like the other: [Prefs] with ViewMAX's keys (ConfirmDeletes, ConfirmCopies,
ClicksSpeed 0 to 4, ConfirmOverwrites, MenuKind, AutoSave, Sound), [Window1] and [Window2] with Tree, View (1 text, 2
icons), Sort (ViewMAX's numbers: name, date, size, type), Path (a folder and its wildcard, or ~ for the drives) and
Wildcards, and MAXVIEW's own Full for the window that fills the desktop in place of ViewMAX's Size and Sliders,
[Programs] with the programs list's lines (D231), and [Colors] with CurrentColor and each colour set as a
ColorSetN="name" line and its six parts' lines (D230). A # starts a comment, and keys MAXVIEW does not know are left. It
is read at start, a window whose folder cannot be read showing the drives, and written by Save preferences and, when
Save configuration on exit is set, on exit; a set a file gives only in part takes Color's other parts. MAXVIEW has its
own reader, as its sections are not all key=value lines and only it reads them.

### D233: MAXVIEW's accessories are windows over the desktop's

2026-12-19. MAXVIEW's accessories, the Calculator and the Clock, are windows of their own over the desktop's, as the
guide's chapter 6 describes ViewMAX's and as ViewMAX shows them running: one chosen from the ViewMAX menu (A, C),
clicked or reached with Tab from the last window comes in front, active, the desktop's windows drawn inactive; a click
in a window sends it behind them, where it shows only in the desktop's gaps between them; its title bar moves it, an
outline following the pointer, and its close box or Alt+F4 puts it away, the Calculator keeping its values. They are
drawn through a hook the desktop calls before it shows what it drew, so that whatever the desktop redraws, the
accessories are repainted over it, the ones behind clipped to the gaps. The Calculator's layout and colours were
measured from ViewMAX: a blue body, a yellow value window with an m while the memory holds something, white digit keys
and cyan others. Its arithmetic, in calc.c, works as a pocket calculator's, as it goes (2+3*4= is 20), with twelve
digits, % of the result so far when adding or subtracting and a hundredth otherwise, and an error, until C, for a
division by zero or a value too large; keys can be typed by their names (MR as M and R, EC, \ for +\-), Enter is =,
Backspace EC and Esc C. The ViewMAX menu's Information shows MAXVIEW's own box, with DOS64's version, in place of
Digital Research's.

### D234: MAXVIEW's Clock sets DOS64's date and time

2026-12-19. MAXVIEW's Clock is ViewMAX's, as the guide's chapter 6 describes it and ViewMAX shows it: a mode box (C, or
A for the alarm), the time on a 12-hour dial in green, the alarm's note, dimmed while it is off, and the date in cyan.
Left and Right go through the hour, minute, am/pm, day, month and year and a place with none highlighted; Up and Down
step the one highlighted, digits are typed into it (two make a value when they can, as 1 and 2 make 12; a first digit
that is no value alone waits for the second), am/pm and the month only step, and a date or time that does not exist is
refused with a beep, when the preferences have sound. A change sets DOS64's date and time at once. Enter, or a click on
the mode box, gives the alarm's time, from 12.00 am, and Space, or a click on the note, turns the alarm on or off.
MAXVIEW looks at the time whenever it waits, redrawing the Clock when the minute changes and sounding the alarm, a
second's tone, once in its minute, whether the Clock shows or not, until MAXVIEW ends, as ViewMAX's did. Its arithmetic,
in clockface.c, is apart from DOS64's calls and unit tested.

### D235: DOSKEY is COMMAND.COM's, on its aliases and history

2026-12-19. MS-DOS's DOSKEY was a resident program that kept macros and a command history of its own and edited
COMMAND.COM's lines. DOS64's COMMAND.COM has aliases, a history and a line editor already, as 4DOS did, and a program
cannot reach the shell's memory, so DOSKEY is one of COMMAND.COM's internal commands, working on them: a macro is an
alias, its $ codes turned into the shell's own forms when it is made ($1 to $9 into %1 to %9, $* into %$, $T into the
command separator, $G, $L and $B into >, < and |, $$ into $, any other $ kept) and back when /MACROS lists it, keystroke
aliases left out; an empty text removes it. /HISTORY lists the shell's history as HISTORY does; /INSERT and /OVERSTRIKE
set EditMode's mode for each new line; /REINSTALL and /BUFSIZE are accepted and do nothing, the history's size being
COMMAND.INI's. ALIAS and UNALIAS see DOSKEY's macros, and DOSKEY /MACROS the aliases.

### D236: SCHEDULER is one program, which runs its events from a timer hook

2026-12-19. PC-DOS 7's Central Point Scheduler was two programs, CPSCHED, resident, and SCHEDULE, its calendar. DOS64's
SCHEDULER is one: `SCHEDULER /LOAD` stays resident with a timer hook and a multiplex service, `SCHEDULER /U` unloads it
(D160), and the calendar comes without switches. The events are in SCHEDULER.INI beside SCHEDULER.EXE, a text file of
its own: [Options] with Workdays (a letter a day, Sunday first, - for a day off) and List, then an [Event] section each,
with Date (yyyy-mm-dd), Time (24 hours), Frequency, as the guide names them, and Command. Once a second, the hook looks
at the time; an event that occurs on a day at a minute after the last one it looked at and up to now is due, so that a
minute the hooks could not run in, a long file operation, is caught up, but one missed while DOS64 was off is not. A due
event stops whatever program runs, as PC-DOS 7's did: from the hook, at one of the kernel's safe points, SCHEDULER
copies the mapped screen, cells or pixels, saves the video state, warns in text mode for 15 seconds (Enter runs the
event at once, Esc leaves it out this time), runs `COMSPEC /C command`, then gives the video state and the screen's
contents back and presents them, so a graphics program such as MAXVIEW goes on with its screen and palette as they were.
The service's functions are 0, the signature, 1, read SCHEDULER.INI again, which the calendar asks for after saving, and
2, unload.

The calendar (`SCHEDULER [command]`, lib/tui) keeps its changes in memory and writes SCHEDULER.INI only on Exit, when
the Close window's check box, checked unless cleared, says so; then it asks the resident part, when it is loaded, to
read the file again. The command given starts the command of each event added, as `SCHEDULE program` did, and Browse
chooses among a directory's programs (.EXE, .COM, .BAT and .BTM) by their short names, which the screen's code page
can always show. Dates are typed as mm/dd/yy, as the guide has them, and times as hh:mm with a or p, or in 24 hours.

### D237: The access aids are kernel filters between the keyboards and the layout

2026-12-19. AccessDOS 1.1, which MS-DOS 6 and PC-DOS 7 came with, was a TSR on INT 9 and INT 16h. DOS64's aids are in
the kernel instead (`kernel/src/console/access.c`), so that they work the same for every keyboard, PS/2 and USB, for
DOS64's programs, and for the VDM, whose raw keyboard (D089) takes the events after them: every key event goes through
them before the layout sees it, with the time, and they pass it on, hold it back, change when it is released, or make
key events of their own. A press of a key already down is the keyboard's repeat: the PS/2 keyboard's own, or the USB
keyboard's in software. The filters keep no global state, so the host tests run them on recorded keys. Their settings
and defaults are AccessDOS's, as its program shows them (StickyKeys off, with its sirens, its modifier beeps, no click,
turned off by two keys at once, and locking), and the ACCESS program will set them. The sounds are notes on the PC
speaker, and the first sound card (D168), played one after the other by `beep_notes()`: a siren is ten notes of
30 ms from 400 to 1300 Hz, up to turn an aid on and down to turn it off; a modifier latched sounds a low then a high
beep, locked a high one, let go a low one. StickyKeys latches a modifier pressed once, down for the next key that is not
a modifier, and locks one pressed twice; a modifier held while another key is pressed is a chord, as without it.
ToggleKeys asks the layout, through a function the kernel gives the filters, whether a lock key turned its lock on or
off, and beeps high or low after passing the key on; the keyboard's repeats of a lock key held change no lock, so
they are silent. What keys held do over time, such as Num Lock held five seconds turning ToggleKeys on and off, the
timer's tick checks every millisecond through `access_tick()`.

The Keyboard Response group (RepeatKeys, SlowKeys, BounceKeys) works on the keys as the keyboard gives them, before
StickyKeys and ToggleKeys, which see only the keys it takes: SlowKeys holds a press back until the timer finds it held
for the acceptance delay, BounceKeys leaves out a press, and its release, that comes too soon after the same key's
release, and RepeatKeys leaves out the keyboard's repeats and makes its own from the tick, at its delay and rate, for
the keys the keyboard repeats (not the modifiers, the lock keys, Pause and Break). Its settings are AccessDOS's choices
in milliseconds (repeat rate 1000, delay 1000, acceptance delay 1000 with clicks, no debounce), and SlowKeys, when on,
leaves BounceKeys out, as AccessDOS will not have both. The timers of the keys held, Num Lock and the right Shift, run
on the keys as pressed, so that SlowKeys does not delay them: the right Shift held warns with three short beeps at 4
seconds, turns the group on or off at 8, and, if it turned it on, sets its emergency settings at 12 (no repeat, no
SlowKeys, BounceKeys at 1 s; two sirens) and at 16 (no repeat, SlowKeys at 2 s; three sirens).

MouseKeys is a mouse of the kernel's own, registered as "MouseKeys" the first time it is turned on (from deferred work,
as the keys come in interrupts), so it moves the pointer whether or not a mouse is plugged in, as AccessDOS needed
FAKEMOUS.COM for. It moves the pointer by pixels with `mouse_report_pixels()`, which the program's mickey ratio,
sensitivity and double speed threshold leave as they are, so that its top speed is the one set, in pixels a second
(80 by default, AccessDOS's choices 10 to 360), reached after the time set (1 second by default, 1 to 4); the mickeys
count what a mouse would have counted. A keypad key held moves the pointer a pixel at once, then a distance that grows
with the square of the time until the top speed, and evenly after. Its keys are taken after the Keyboard Response
group, so SlowKeys and BounceKeys work on them too, and before StickyKeys, whose latched Alt and Shift count for the
Num Lock that turns it on. While it is on, Num Lock switches the keypad without changing its lock, so the keypad comes
back as the numeric or cursor pad it was. The double click of + is four steps, 60 ms apart, from the tick.

ShowSounds (`console/showsounds.c`) shows each sound as AccessDOS's help screens draw it: in the top left corner, the
note (0Eh) and after it an arrow up (18h) or down (19h) for a siren, a solid dot (07h) for a high beep, a hollow one
(09h) for a low beep, or nothing for another program's sound, in black on grey, for as long as the sound and at least a
second; or, with the flash chosen instead, every cell's colours swapped for 150 ms. The aids' clicks are not shown, and
a program's beep (`DOS64_SYS_AUDIO_BEEP` and the console's bell) only from half a second on, as AccessDOS showed only
longer sounds of other programs: once it has sounded that long, judged by the time it sounds, not the time it was asked
for, and until it ends or a silence stops it (a program may ask for a long tone and stop it, as RBASIC's music does,
whose notes showed the symbol for the whole time asked). The symbol is a third overlay of the text screen, after the two
programs' (D060), which only the kernel sets; the screen changes in deferred work, as the sounds come in interrupts. The
note and the flash are both off until ACCESS turns one on: AccessDOS had the note on, but none of DOS64's aids is on by
default. Text modes show it, the VDM's included, as they share the console's cells; graphics modes, DOS64's and the
VDM's, do not yet, nor the VDM's emulated speaker, as AccessDOS could not show its note over every program either.

SerialKeys (`console/serialkeys.c`) reads a COM port the kernel takes from programs with `serial_listen()`, byte by
byte in the port's interrupt, with whether each came with an error, at the settings' port and speed (COM1 and 300 baud
by default, off, as AccessDOS had them), 8 data bits, no parity, one stop bit, RTS and DTR on. Its keys go through the
other aids, as a keyboard's do, so that MouseKeys and StickyKeys work on them, as AccessDOS meant SerialKeys's `lock`
of a keypad key for MouseKeys; its mouse is one of the kernel's own, "SerialKeys", besides MouseKeys's, so that their
buttons do not mix; `move` is in pixels, as MouseKeys's movement, and `goto`, `moureset` and `mouanchor` set the
pointer where they say. It takes AccessDOS's commands and key names, in either case, and also the capitals and
shifted symbols, typed with Shift, and carriage return, tab and backspace, which aids send; a command it cannot make
out beeps short, three NULs reset it, and three bytes in a row with errors reset it to 300 baud with a long beep.
The timer's tick follows the settings, taking the port or giving it back, in deferred work.

TimeOut turns StickyKeys, MouseKeys, ToggleKeys and the Keyboard Response group off, with a down-siren as set, once
neither a key has been pressed or let go, on any keyboard or through SerialKeys, nor a mouse used (the kernel's mouse
tells the aids of every report) for the time set: off by default, 10 minutes, AccessDOS's choices being 5, 10, 15 and
30. It counts from the last use, or from when it is turned on; ShowSounds and SerialKeys, which are set up rather than
turned on, and TimeOut itself, stay as they are.

Programs read and set the aids with `DOS64_SYS_ACCESS_GET` and `DOS64_SYS_ACCESS_SET` (0x01C0 and 0x01C1), whose
`dos64_access_settings` has a size, so that it can grow, a byte for each switch and milliseconds for the times; the
kernel takes any value in each range, and AccessDOS's lists of choices are only the ACCESS program's. ACCESS
(`apps/access`) is AccessDOS's program: its File, Adjust and Help menus, opened on Adjust, a dialog for each aid whose
lines are chosen with Up and Down and their values with Left and Right, ACCESS.INI beside ACCESS.EXE, `/A` with its
20 seconds and `/X` at start-up, and `/C`, `/M` and `/L` for the display. As DOS64's aids are always there, ACCESS
without `/A` or `/X` starts from their settings as they are, not from the defaults, which only Enter in `/A`'s wait
gives, as AccessDOS did; SlowKeys and BounceKeys are saved off, as AccessDOS saved them, so that no one finds the
keyboard slowed at the next start. AccessDOS's Miscellaneous dialog, for IBM's Space Saving Keyboard, is left out:
DOS64 reads every keyboard the same way.

### D238: DR-DOS's passwords on FAT12 and FAT16, as DR DOS 6 writes them

2026-12-20. DR DOS 6's guide says how to set passwords, not where they go, so DOS64 learned the format by installing
DR DOS 6 in QEMU, protecting files with its PASSWORD and reading the directory entries from the disk image, and, as the
hash could not be told from its outputs alone, by disassembling the few instructions of DR DOS 6's kernel that make it.
DOS64's code (`lib/fs/src/password.c`) is written anew from this description. A protected file or directory has the
hidden attribute set, so that other DOSes do not show it. The word at offset 0x0E, where FAT keeps the creation time,
holds the password's hash, and the word at 0x14, where FAT32 keeps the high word of the first cluster, holds the rights:
bits 0 to 3 are the owner's, 4 to 7 the group's and 8 to 11 the world's, and in each group 1 means deleting, renaming
or changing the attributes needs the password, 4 writing does and 8 reading does. A single-user system gives the three
the same rights: PASSWORD `/D` writes 0x0111, `/W` 0x0555 and `/R`, and `/P` on a directory, 0x0DDD. The hash is made
from the password's first eight characters in capitals, blanks after a shorter one: the eight bytes are summed modulo
256, each is XORed with the sum, they are taken from the last to the first as four little-endian words, which are
rotated left by 4, 3, 2 and 1 bits and XORed together, and a result of 0 becomes 1, as 0 is kept for no password. A
blank password hashes to 0. The unit tests check it against 48 hashes DR DOS 6 wrote. As the format uses the high word
of the first cluster, it is only for FAT12 and FAT16; FAT32 and exFAT get DOS64's own storage (the next task).

### D239: Passwords are the kernel's, in DR-DOS's fields or a hidden file of each directory

2026-12-20. DOS64 protects files and directories with passwords as DR DOS 6 did, for every program, in the kernel's
system calls. On FAT12 and FAT16 a password is kept as DR DOS 6 keeps it (D238), so that each system reads the disks
the other protected; the FAT driver gives the rights and the hash in `fs_entry`, without the hidden mark in the
attributes, and keeps them when the entry is renamed or its attributes and creation time change. FAT32 and exFAT have
no room for them: each directory keeps its entries' rights and passwords in a hidden, system file, `DOS64.PWD`, as
DESCRIPT.ION keeps descriptions, made with the first password and removed with the last; a record holds the rights
word, a random salt of 16 bytes, PBKDF2-HMAC-SHA256 of the password with 4096 rounds, and the entry's name. The
password is the same eight-character field on both, upper-cased and padded with blanks, so that a password means the
same on every volume and the global password works on all. Deleting an entry forgets its password, renaming or moving
it moves it, and removing a directory removes its file first; searches do not show the file, programs cannot open,
make or rename it, and no other file may take its name. ISO9660 and network drives have no passwords: a server keeps
its own rights.

What DR DOS 6 was seen doing is what the kernel does. A file's level says what needs its password: `/D` deleting,
renaming and changing its attributes, `/W` writing and changing its times too, `/R` reading too, which running it is; a
directory's `/P` makes reading it, going into it, and anything below it need the password. A program gives the password
after a `;` at the end of the name it is for, `R.TXT;FPW` or `\P;DPW\Q.TXT`, unless an entry has that name with its
`;`; a password after a file's name is not its directory's. The current directory of each drive, and those above it,
need no password: the `CD` that went there gave it. The global password, which `PASSWORD /G` sets until `/NG` or the
next start, is tried for every entry. A missing password is DOS's error 86, invalid password; deleting files by a
pattern leaves those whose password was not given, as it leaves read-only files. The checks are in
`kernel/src/fs/passwords.c`, which the host tests run on disk images, and `vfs.c` gives them the current directory and
the global password. The system calls that set, remove and give the passwords, and the global one, are
`DOS64_SYS_PASSWORD_SET`, `DOS64_SYS_PASSWORD_GET` and `DOS64_SYS_PASSWORD_GLOBAL`.

### D240: LOCK locks the computer with the keyboard's secure mode, drawing its screens itself

2026-12-20. LOCK is DR DOS 6's: it shows `LOCK.TXT` until its password, up to 12 characters in either case, is typed,
`LOCK.ERR` after a wrong one until Enter, and clears the screen when it lets go; until `LOGIN` gives the system a key,
the password is LOCK's argument. The screens are text in the active code page with ANSI's colours and cursor movements,
as DR-DOS's were, so its files can be used: LOCK reads them with lib/ansi's parser (D154) into the screen's cells,
whether ANSI.SYS is loaded or not, and puts the password's field, 12 cells showing a star for each character, where
`<PASSWORD>` is written and in its colours, or after the screen in reverse colours without it. The files are DOS64's
own, beside LOCK.EXE. Keys typed while it is locked must reach LOCK alone, which DOS64_SYS_KEYBOARD_SECURE gives: in the
keyboard's secure mode Ctrl+Alt+Del does not restart the computer, Ctrl+Break is no break, and resident programs'
keyboard and Ctrl-C hooks (DOS64_HOOK_KEYBOARD, DOS64_HOOK_CTRL_C) are not called, so no pop-up comes over the screen;
the mode ends with the program that set it, however it ends.

### D241: DR-DOS 6's system security on disk

2026-12-20. DR DOS 6's guide tells what system security does, not how, so DOS64 learned it by turning it on with DR DOS
6's SETUP in QEMU and comparing the disk before and after, and learned the keys' hash from the code of its LOGIN.EXE,
read in memory while it ran; `lib/part/src/security.c` is written anew from this description. SETUP marks each FAT
partition secured by adding 0xC0 to its MBR type (0x01, 0x04, 0x05 and 0x06 become 0xC1, 0xC4, 0xC5 and 0xC6; Multiuser
DOS adds 0xD0 instead, and DR-DOS 7 secures FAT32 and the LBA types the same way, as 0xCB, 0xCC, 0xCE and 0xCF), so that
other systems leave it alone, a secured extended partition still holding logical ones, and keeps the Master Key's hash
in the MBR: the hash at 0x1BA, and the hash minus 0xAA55AA56 at 0x1B6 as its check, where a disk signature would
otherwise be. The User Key's hash is in USER.SYS in the security directory, `\DRDOS`: "US0" and CR LF, then six bytes
for each user, its number and its key's hash, little endian, user 0 being the User Key's. A key is 1 to 12 letters,
digits, apostrophes, underscores or hyphens, in either case. The hash takes the key in capitals and four bytes that
start as a seed, the user's number, or the first character for user 0, twice; each round multiplies the four bytes, as a
32-bit number, by 125 and takes the remainder of a division by 0x2AAAAB, adds it to the hash, shifts it left by 9 bits
and XORs it in, shifts it 9 bits again and adds it; then the next four characters replace the bytes, the last group,
when the key ends in it, filled with the byte before XORed with 0x5A shifted left by its place less one. The unit tests
check it against the keys DR DOS 6's SETUP set. As a secured disk's MBR holds its keys where the signature would be,
writing its table keeps those bytes. DR-DOS knew no GPT: DOS64 secures a GPT basic data partition by giving it a type
GUID of its own, 615E9BE6-E39E-4349-B393-357939F8AB2A, which other systems do not know, as DR-DOS's types are unknown to
them, and keeps a GPT disk's Master Key in its protective MBR, at the same place; writing its GPT keeps it there too.

### D242: The kernel keeps DR-DOS's system security: closed disks, keys and the security directory

2026-12-20. DR DOS 6 started from its secured disk reads it, and LOGIN, from CONFIG.SYS, guards it with the User Key or
the Master Key; started from a diskette, it reaches no secured partition until LOGIN is given that disk's Master Key,
which opens it in memory only, the disk staying as it is. The kernel does the same. Secured partitions, DR-DOS's MBR
types and DOS64's GPT type (D241), get drive letters as other FAT partitions do, so that letters do not move, but each
disk is closed or open: the one DOS64 started from is open, and any other opens when its own Master Key, the hash in its
MBR, is given; the VFS refuses a closed partition's volume (access denied). Security is on when DOS64 started from a
disk with a Master Key and secured partitions: then the User Keys in USER.SYS, in the security directory, count too.
The security directory is `C:\DOS64` on the drive DOS64 started from until LOGIN sets another, as DR-DOS's LOGIN took
`\DRDOS` from its command line. Turning security on secures the FAT partitions of the disk DOS64 started from, MBR or
GPT, writes the Master Key's hash into its MBR, or its protective MBR, and the User Key's into USER.SYS; turning it off
undoes it; both need the Master Key while it is on. The system calls are DOS64_SYS_SECURITY_GET, _KEY, which checks a
key and opens the disks it is the Master Key of, _DIRECTORY and _SET, which CONFIGURE (M21) is to use.

### D243: LOGIN asks for a key when CONFIG.SYS runs it, and shows or sets the security directory otherwise

2026-12-20. DR DOS 6's SETUP puts `INSTALL=C:\DRDOS\LOGIN.EXE C:\DRDOS` in CONFIG.SYS, and that LOGIN shows LOGIN.TXT
until a key is typed, while the same command at the prompt only shows the security directory, "Security path is
C:\DRDOS", or with a path sets it. DOS64's LOGIN tells the two apart by `dos64_config_info`'s `starting`, which the
kernel sets while CONFIG.SYS's INSTALL programs run. At start-up it sets the directory it is given, then, while security
is on (D242), takes the User Key or the Master Key; when DOS64 did not start from a secured disk but others are closed,
only a Master Key, which opens its disk; without either it does nothing. It draws LOGIN.TXT and LOGIN.ERR, from the
security directory, as LOCK draws its screens (D240), with lib/ansi's `screen.c`, and keeps the keyboard secure while it
waits, so that Ctrl+C cannot skip it. DOS64's LOGIN.TXT and LOGIN.ERR are its own, in `\DOS64`, the security directory
until LOGIN is given another. LOCK without a password takes the same keys while security is on, as DR DOS 6's did; a
password given to LOCK is then the only one that unlocks it.

### D244: CONFIG.SYS takes DR-DOS 6's CHAIN, not DRIVPARM, FCBS or HISTORY

2026-12-20. DR DOS 6's CHAIN goes on with another configuration file, when it is there, never coming back to the first;
DOS64 stops walking the file at the line and walks the other one, read as CONFIG.SYS is, with the menu item chosen,
eight files deep at most so that files chaining to each other cannot hang start-up; INSTALL lines of all of them run
after the last. When the file is not there, the line is passed over, as DR-DOS does. DRIVPARM, FCBS and HISTORY are left
out: DRIVPARM's drive parameters are for BIOS floppy drives, which DOS64's drivers find themselves; FCBS limits FCBs,
which DOS64's programs do not use and the VDM's DOS keeps for itself; and HISTORY's line editing of programs' input is
COMMAND.COM's own on DOS64. CONFIG.SYS files that have them get "Unrecognized command in CONFIG.SYS" for those lines,
the rest applying.

### D245: FILELINK speaks DR DOS 6's FILELINK protocol, learned from its program and its traffic

2026-12-20. DOS64's FILELINK trades files with DR DOS 6's FILELINK, so its link and payloads are DR DOS's, learned from
the unpacked FILELINK.EXE and from the cable between two DR DOS 6 machines (QEMU needs `-icount` for DR's calibrated
delays, `nodelay` on its socket serial ports, and DR's IRQ probe skipped, as it writes the MSR to raise an interrupt).
A frame is SOH, a sequence number, a command, the length big-endian, the payload, and the CRC-16 of XMODEM
(polynomial 1021h, from 0) of all but the SOH, big-endian; payloads are at most 800h bytes. Each frame is answered with
ACK, or NAK when its CRC is wrong or a byte of it is not there within about 4.3 seconds; the sender drains its input
and sends it again, without limit, when the answer is NAK or none comes within about 16 seconds. A frame below the
sequence number expected, or more than 100 above, is acknowledged and dropped. Between frames the receiver waits as
long as it takes. Three SYNs connect: a slave sets both numbers to 0, acknowledges, and abandons what it was doing; a
master that gets them has lost its slave. Six SYNs end a session. There is no flow control.

The commands: 00 quit; 02 a part of a file; 03 the end of a file or of the list; 05 the free bytes after a listing; 06
the sender's directory, `c:\dir` in lower case, and pattern; 07 and 10 ask for a file's or a directory's password, and
0D answers `;password`; 08 a 16-bit answer; 09, 0A and 0E ask the slave to send files, list them, or take the master's,
with a path, the switches (/A 01h, /D 02h, /H 04h, /R 08h, /S 10h, /U 20h, /P 40h, /M 80h) and /D's date; 0B a file:
DOS's find data, of which the attribute, time, date, size and 8.3 name are read, and its directory at 2Dh, which the
receiver uses for /S by taking away as many characters as the sender's directory has; 0C a message about a file or an
error, by DR's number; 0F a question for the master's user. Numbers in payloads are little-endian. DR DOS sends what
its stack held after each string; DOS64 sends zeros, and reads strings only up to their NUL. FILELINK's link and
payloads are in `apps/filelink/link.c` and `wire.c`, unit tested with frames and payloads DR DOS 6 sent.

DOS64's FILELINK sends files by their 8.3 names and their directories in 8.3 names in lower case, as DR DOS's fields
hold, and passes over files of 4 GB or more and directories too deep for the 67 characters of the field. The receiver
makes the directories /S needs, keeps the date, time and attributes of each file, and deletes a file whose transfer
was abandoned. Passwords are DOS64's own (D239): the master asks its user for the ones the slave asks for, three times
at most. A /D date of two digits is 20xx below 80, where DR DOS refused it. Its port is opened raw through the COMn
device and polled for what has come; Ctrl-C ends FILELINK, which sends the six SYNs. DUPLICATE, which typed a loader
into a computer without FILELINK through CTTY, is left out: every DOS64 has FILELINK, and DR DOS's FILELINK could not
run DOS64's.

### D246: FILELINK's masters ask which FILELINK their slave is

2026-12-20. DR DOS 6's FILELINK has no version: its slave acknowledges three SYNs and takes requests. A DOS64 master
sends, after the SYNs, a frame of its own command 11h with "DOS64", its NUL, a 16-bit version and 32 bits of features.
A DOS64 slave answers with the same frame, its own version and features; DR DOS 6's slave, as for any command it does
not know, answers with its error frame (0Ch, a fatal error 7Bh) and waits for the next request, as seen on the cable.
The master takes that as DR DOS, version 0, and goes on as before. Version 1 is DR DOS 6's protocol: what both ends
can do beyond it, such as long names, files of 4 GB or more or larger frames, is to be added with the features both
have, used only when both sides give them. The probe costs one frame each way per run.

### D247: System applications go in \DOS64; additional programs in \APPS, each a package of its own

2026-12-20. The programs of M21, additional system applications, are part of DOS64: they go in `C:\DOS64` with the
rest of its programs, each has its HELP topic (D193), and they are in the `DOS64` package (`DOS64.PKG`). The
additional programs, which come with DOS64 but are not part of it, go each in `C:\APPS\NAME`, with their executables
in `C:\APPS\BIN`, so that one directory in PATH reaches them all, and each is a package of its own, `NAME.PKG`.
Unix programs keep what they put in `/usr/share` (FILE's magic database, for one) in `C:\APPS\SHARE`. PKG adds
`PATH %PATH%;C:\APPS\BIN` to AUTOEXEC.BAT when it installs the first of them and takes it out when it removes the last,
as it does for FreeDOS's packages (D214).

### D248: The disk cache reads what it misses in one command, and transfers are copied by string instructions

2026-12-20. SYSINFO's benchmark gave 75 MB/s on an SSD over USB 3 and 350 MB/s on NVMe drives that give 550 MB/s and
1500 MB/s, and 355 MB/s from the cache itself, in memory: the limit was DOS64's path to the disk, not the disks.
Its parts, each fixed where it was:

- The debug build, the one run on real hardware, is not optimised, and `base_memcpy` moved a byte in each turn of a
  loop, through which every sector went twice or more. `lib/base` now copies and fills with the processor's string
  instructions, as fast in any build and without SIMD registers.
- The cache's hash took its bucket from 8 bits, so 256 of the 4096 buckets (D188) held everything.
- A read of fewer than 16 sectors (D204) that the cache did not hold went to the disk one sector to a command. The
  cache now gives the sectors it holds from the start of the read, reads the rest in one command, puts over it what it
  holds of that rest, which is newer, and keeps the others. Reads of 16 sectors or more look at the cache only while
  it holds sectors that wait to be written, the only ones that differ from the disk's.
- The sector IOCTLs sent a flush to the disk before each long read and copied the data through a buffer of their own;
  they now read and write through the cache's calls, into the program's buffer, as files do.
- FAT and exFAT gave the device a file's clusters one at a time, so a cluster of 4 KiB, 8 sectors, went through the
  cache however long the program's read was. A read or a write now takes the clusters that follow each other on the
  disk as one transfer, up to 64 MiB, which D204 sends to the disk around the cache; COPY's buffer is 256 KiB.
- The drivers moved little in a command: AHCI 64 KiB, NVMe 256 KiB, USB mass storage 64 KiB, of which xHCI moved a TRB
  at a time and EHCI 20 KiB at a time, each with a wait. AHCI and NVMe now move 1 MiB in a command; SuperSpeed disks get
  commands of 1 MiB, which xHCI moves as one chain of TRBs through a bounce buffer of 1 MiB that a bulk endpoint gets
  with its first long transfer; EHCI moves a command's 64 KiB as one chain of descriptors. Slower USB devices keep
  commands of 64 KiB. AHCI without MSI looks at the port for a while before it halts until the next tick. UHCI already
  moved all that full speed gives; OHCI sends 32 packets at most in a descriptor that goes out, since QEMU's OHCI ends
  itself past 33 in a frame, which larger writes now reached.

The bounce buffers stay: a megabyte copied by string instructions costs a tenth of what the fastest of these disks
takes to give it. In QEMU with KVM, in the debug build, from a host file that reads at gigabytes a second, SYSINFO's
sequential read went from 105 MB/s to 1650 MB/s on AHCI, from 162 MB/s to 1680 MB/s on NVMe, from 254 MB/s to
930 MB/s on USB 3 and from 43 MB/s to 81 MB/s on USB 2; a file of 64 MB copied to NUL in 0.06 s, from 0.80 s, and
in 0.10 s without KVM, where 32 MB took 12.9 s; SYSINFO's file write went from 58 MB/s to about 600 MB/s.

### D249: A disk that goes away keeps its letter, which answers "Not ready" until it is back or ejected

2026-12-20. On real hardware (D248's machine, started from a USB 3 flash drive), after DEFRAG and `SYSINFO /R`,
`SYSINFO` gave "Unknown command" and `DIR` "File not found", as if C: were empty, and all was there after a restart.
In LEMU the steps themselves lose nothing, with the old and the new disk path, exFAT and FAT, a full cache of 16384
buffers, a drive in pieces, DEFRAG stopped or finished, and other disks beside it; what gives those two messages,
word for word, is the flash drive leaving the bus: its letter was taken away, and a letter with no drive was "not
found". So the drive was lost, not its files, and DOS64 said nothing of it. What made the real drive leave is not
known: its log was not kept. Three things follow.

- A letter whose disk goes away without being removed safely (unplugged, or its controller's port lost it) is kept
  as lost: the VFS answers DOS's critical error for it, "Not ready reading drive C", with Abort, Retry, Ignore and
  Fail. A disk plugged in takes the first free letter, so the same disk takes its own again; Retry runs the deferred
  work of a safe point first, since the system call starts anew, so the disk that came back while the question
  waited has its letter by then. A letter stops being lost when a drive takes it, or when `EJECT` is given it:
  DOS64_IOCTL_REMOVE_DISK on a lost letter gives it up, and it is no drive again. A disk removed with `EJECT`
  before it is unplugged leaves no lost letter.
- COMMAND shows MS-DOS's prompt for a current drive that is not there, "Current drive is no longer valid>", does not
  look for programs on drives that are not there, which would ask once for each extension, and DIR says "Invalid
  drive specification" for one.
- xHCI gives a warm reset to a USB 3 port whose link is Inactive or in Compliance Mode when its status changes, and
  enumerates what is on it anew. Such a port shows no device, or one not enabled, and never comes back by itself: the
  driver took it for an unplugged device and waited for a connection that the controller would not report. This is
  what Linux does for such ports; QEMU's ports never fail so, so it waits for real hardware to be seen working.

### D250: Writes go to the disk in fewer commands: tables once an operation, neighbours together

2026-12-20. With D248 on the real machine, the NVMe drives read 745 MB/s and 1208 MB/s, the SSD on USB 3 370 MB/s,
near what its 5 Gb/s link gives, and the cache 5.6 GB/s; a file was written at 181 MB/s, and a small read of the
USB disk took 3.4 ms, 295 a second. What still held writes, and small transfers, back:

- FAT wrote the sector of an entry to every copy of the FAT for each byte of it that changed, and exFAT its bitmap's
  sector for each cluster. The sector a volume holds in memory is now marked as changed and written when another is
  wanted and when the operation that changed it ends (a write, a truncation, a creation, a removal, a rename, a
  flush), so a file that grows writes each sector of its tables once. Nothing waits past the operation: a removable
  disk still has all of it when the call returns (D189).
- A flush of the disk cache wrote each waiting sector as a command of its own. It now writes the sectors that follow
  each other on a disk together, 64 at most in a command, which is also what a write of fewer than 16 sectors to a
  removable disk becomes.
- xHCI waited for each transfer's interrupt, which the controller holds back after the one before (interrupt
  moderation): the three transfers of a disk's command each waited for it. The wait now looks at the event ring
  itself, and the time between interrupts is 40 us.
- NVMe gave a controller that takes 256 KiB in a command a megabyte as four commands, one after the other. A
  transfer's commands, up to 16, are now given together, each with its part of the bounce buffer.

USB Attached SCSI would halve the transfers of a command and let several run at once; a megabyte at a time over
Bulk-Only Transport loses little to it, so it stays in its milestone.

### D251: Sapphire is DOS64's library for graphical programs, grown from MAXVIEW's code; D229's "its code stays" ends

2026-12-20. D229 made MAXVIEW a program of its own, with its drawing and controls kept in `apps/maxview` because only
it used them, and nothing of GEM's AES and VDI, on which ViewMAX ran, for other programs. That part of D229 was not
what was wanted and is replaced: the rest of it, MAXVIEW's look and behaviour from ViewMAX's guide and screens, stays.
DOS64 gets a library for graphical programs, Sapphire, with what the VDI and the AES gave GEM's: drawing in any mode
and depth, fonts, windows, events and messages, trees of objects, resources, the file selector, the clipboard and
accessories. Its API is a modern one of its own: it keeps none of GEM's names, bindings or file formats, and a GEM
program is ported by changing its calls, with a tool to convert its resource file. It is made by moving MAXVIEW's
drawing, controls, screen and input code into `lib/sapphire`, which D154 allows now that other programs will use it,
and adding what is missing; MAXVIEW becomes its first program. GEM's sources, released under the GPL, may be read as
a reference for what the VDI and the AES do, as MS-DOS's released sources are for MS-DOS. Sapphire depends on M20:
DOS64 runs one program at a time, so programs and accessories that share the screen are coroutines, and the keys come
as M20's events. It is M34 of the roadmap; the video drivers follow as M35.

### D252: A program takes the keyboard as key events, through the layout: presses and releases with what they gave

2026-12-20. Games and graphical programs (DOOM, MPlayer, Sapphire's of D251) need each key's press and release,
which the type-ahead buffer of key words cannot give, and the characters too, for names and menus. Raw mode (D089)
gives presses and releases, but takes the keys before the layout, the locks and the dead keys, as the VDM wants,
whose guest has a layout of its own; a native program would have to carry layouts itself. So the keyboard has a
third mode, DOS64_KEYBOARD_MODE_KEYS, set by the call that sets raw mode: a key goes its usual way, through the
access aids, the modifiers, the locks, the layout with its dead keys and strings and Alt with the keypad's digits,
but the key words it gives are not put in the type-ahead buffer: they are queued with the key that gave them.
DOS64_SYS_KEYBOARD_KEYS takes the events, each a dos64_key_event: the key as raw events name it (scan code set 1,
0x80 added for E0 keys), whether it was pressed, released or is a repeat of a key that is held, the key word it
gave or 0, the shift state after it with which Ctrl and Alt keys are down, and the time in milliseconds. A key that
gives several key words gives the others as events with no key. The call waits for the first event up to a time it
is given, so a program that only waits for input sleeps. Pause is a key like the others there, since nothing reads
the console to be held up; Ctrl+Break is still a break and Ctrl+Alt+Del still restarts, the ways out of a program
that hangs. Resident programs' keyboard hooks see no keys meanwhile, as in raw mode. The mode ends with the program
that set it. The queue, with its repeats, is `kernel/src/console/keyevents.c`, unit tested on the host.

### D253: The SDK's coroutines are its threads; pipes join them, and wait by letting the others run

2026-12-20. D024 put coroutine support in the SDK for ports whose roles are processes elsewhere, rsync's sender,
generator and receiver first, which switch stacks wherever one would block. The SDK's threads are already that: each a
fiber with its own stack, one running until it waits, then the next (D084), as C11's `<threads.h>` (D111). A second
mechanism for the same thing is left out; a port starts each role with `thrd_create`. What the roles lacked is what
joins them: a process writes to a pipe or a socket that another reads, and DOS64's pipes are between programs. So
libdos64 has pipes between a program's threads, in `<dos64/pipe.h>`: `dos64_pipe_open` makes one that holds a given
number of bytes, `dos64_pipe_read` takes what waits, at least a byte, `dos64_pipe_read_all` all it is asked for,
`dos64_pipe_write` all it is given, and each end is closed on its own, the reader then getting what is left and the
end, the writer being told that nothing more is taken. A read from an empty pipe or a write to a full one waits on a
C11 condition variable, which lets the program's other threads run: no system call is made, and a role that waits
costs nothing. The names are DOS64's, as D114 asks; the code is C11 alone, so its unit tests run it on the host's
preemptive threads, where it is right as well.

### D254: The time zone is CONFIG.SYS's TZ=, and NTP.EXE sets the clock from time servers

Replaced in part by D255: TZ= names a zone of IANA's database, and the kernel keeps local time from UTC itself.

2026-12-20. DOS64's clock keeps local time, as DOS's did, and had no time zone, so nothing could turn UTC, which time
servers give, into it. CONFIG.SYS's `TZ=`, or its alias `TIMEZONE=`, sets the zone, in POSIX's form for now (as
`CET-1CEST,M3.5.0,M10.5.0/3`), kept in `dos64_config_info.time_zone` and put in the TZ environment variable, where
the libraries of DOS's C compilers looked for it. `NTP.EXE`, in `\DOS64`, is an SNTP client (RFC 4330): it asks the
servers in turn, two seconds each, until one gives the time, checking that the answer gives back the request's
transmit timestamp, is a server's, from a server whose own clock is set, and not a "kiss of death"; the time is the
server's transmit time plus half the round trip less the server's holding time. The servers are those on its command
line; else the ones the DHCP lease gave (option 42, which the DHCP client now asks for), then `\DOS64\NTP.INI`'s,
which comes with the NTP Pool's and Cloudflare's, the same list being built in for when NTP.INI is not there. With
`/R` it stays resident and sets the clock again at an interval from its timer hook, with a non-blocking socket,
never waiting; its multiplex service answers `/S` and `/U`. The SNTP messages and the zone's rules are in
`apps/ntp/sntp.c` and `tz.c`, unit tested on the host.

### D255: The kernel keeps UTC and local time in a zone of IANA's database, and moves an RTC in local time itself

2026-12-20. D254 gave the zone as a POSIX string and left the clock in local time, so summer time came and went only
when something set the clock. The user chose IANA's database instead, with the kernel keeping the zone. IANA's tz
(public domain) is `third_party/tz`; the build compiles its zones with its own `zic`, built as a host tool, to slim
TZif files (RFC 8536) in `\DOS64\ZONEINFO`, each zone a file at the path of its name, the `backward` file's old
names included, some 600 of them in 200 KB. CONFIG.SYS's `TZ=` (and `TIMEZONE=`) takes IANA names only, as the user
chose, and loads the zone from there; a name that is none is an error of its line, and the zone stays UTC. The zone is
the file's transitions, each the UTC second a kind of local time starts (offset, summer or not, abbreviation), and
its footer's POSIX rules for the times after the last one (`kernel/src/core/tz.c`, unit tested against files the
build's zic makes). The footer is also put in the TZ environment variable, for C programs.

The clock (`kernel/src/core/clock.c`) counts UTC in microseconds: from the RTC when the kernel starts, and whenever
the zone or `RTC=` changes, then from the timer, so that a time set to the microsecond, as NTP sets it, is kept so.
DOS's calls, CLOCK$ and files' times get local time in the zone; setting local time takes the zone's offset then.
`DOS64_SYS_GET_UTC` and `DOS64_SYS_SET_UTC` give and set UTC, and `DOS64_SYS_TIME_ZONE` the zone's name and the local
time in force (its abbreviation, offset and whether it is summer time). The RTC holds local time unless CONFIG.SYS's
`RTC=UTC` says it holds UTC, as the user chose: local time keeps a computer that also runs Windows right, UTC one that
runs Linux. Holding local time, the RTC is rewritten by the kernel within a second of each change of offset, as
Windows does. When DOS64 starts in the hour that repeats as summer time ends, the RTC's local time is taken as the
first of the two, so the clock may be an hour behind until that hour is over; DOS64 keeps nowhere which of the two the
RTC was written in. NTP now sets the clock in UTC with `DOS64_SYS_SET_UTC` and no longer has rules of its own.

### D256: The compressors are ports in \DOS64, their other names copies, and streams can be made binary

2026-12-20. M21's compressors are their upstream programs, built with the SDK, each with a patch that gives it a
DOS64 section beside its Unix and Windows ones: files' details, times and attributes through DOS64's calls,
consoles told by `dos64_is_console()`, and wildcards, which COMMAND.COM leaves to programs, expanded by the program.
They go in `\DOS64`, as system programs (D247). Their other names, as BUNZIP2 and BZCAT, which the programs tell
apart by their own name as on Unix, where they are links, are copies of the same executable: DOS has no links, and a
batch file would not take part in a pipe as a program does; a copy costs some hundreds of KB. One HELP topic has
all of a program's names. As DOS's C compilers' libraries have it, the SDK's standard streams are text streams
(D040), so a program that writes compressed data to stdout turned its LFs into CR LF. The C library gets
`dos64_set_binary(stream, binary)` in `<dos64/stdio.h>`, as MSVC's `_setmode()`: it writes out what the stream holds
and puts it in binary or text mode, devices keeping their CR LF; DOS64's name, as D114 asks. Each port is
really ported, as it is to Windows, with no POSIX layer (D111): its patch gives the program a DOS64 section beside its
Unix and Windows ones, on DOS64's calls, as zstd's `util.c` and `fileio.c` get. Wildcards, which a Unix shell expands,
are expanded by `dos64_expand_arguments()`, as MSVC's `setargv` does on Windows, which each port's `main()` calls
first. GNU gzip's gnulib is configured by hand, in `apps/gzip/config.h`, as GNU make's port is, without its configure:
only the portable gnulib modules gzip calls are built, none of gnulib's replacements of the system's headers are used,
and the two getopt headers it needs are made from their templates by CMake's `configure_file()`, whose `@VAR@` is
gnulib's. GUNZIP and ZCAT, scripts running `gzip -d` and `gzip -cd` on Unix, are copies too: gzip built with
`GNU_STANDARD` 0 tells them by their name. GNU Wget gets DOS64 sections beside its Unix, Windows and VMS ones, sharing
`apps/wget/dos64port.h`, which its `sysdep.h` includes as it includes `mswindows.h`: its connections are DOS64's
sockets (D130), its addresses DOS64's IPv4 numbers, kept as their four bytes in Wget's `ip_address` and its address
families Wget's own names (`WGET_AF_IPV4`), and its files DOS64's details of a file; POSIX's headers are left out of
DOS64's build, `strcasecmp()` becomes gnulib's `c_strcasecmp()`, `fseeko()` the SDK's `dos64_fseek64()`, `unlink()`
ISO C's `remove()`, and what ISO C lacks of GNU's string functions (`getline()`, `memrchr()`, `strchrnul()`,
`strtok_r()`) comes from gnulib's modules written in ISO C. Its patterns use DOS's wildcards (`dos64_match_name()`),
which take no account of case. WGET's TLS is a backend of Wget's `ssl.h` on DOS64's TLS client (`apps/wget/tls.c`), in
place of OpenSSL's and GnuTLS's: the handshake leaves the certificate's check to `dos64_tls_check()`
(`DOS64_TLS_CHECK_LATER`), so that Wget refuses with its own exit code, 5, or goes on with a warning with
`--no-check-certificate`, as its own backends do.

### D257: Programs' time is UTC, and files' local times are converted in the zone

2026-12-20. Until D255 DOS64 had no time zone, so the C library took DOS's local time as UTC: `time()` read the local
clock, `localtime()` was `gmtime()`, and the C library's and LLVM's file times, the SMB server and SMB.SYS counted
files' local times as UTC. With `TZ=` set that put every program's times, and the times SMB gives
other computers, off by the zone's offset: GZIP wrote a file's time an hour ahead of what gzip on Linux writes for
it. Now `time()` and `CLOCK_REALTIME` are UTC, from `DOS64_SYS_GET_UTC`, and `DOS64_SYS_CONVERT_TIME` takes a time
between UTC and local time in the zone at the offset in force then, from `tz_local()` and `tz_utc_of()`, or
`tz_utc_of_second()` for the second of a repeated hour; drivers have `dos64k_local_time()` and `dos64k_utc_time()`
(ABI 11). LLVM libc's `localtime()` and `mktime()` are patched to use it (`sdk/libc/patches/0014-local-time.patch`;
LLVM libc has no zones yet): `localtime()` sets `tm_isdst`, and `mktime()` takes the fields as local time, `tm_isdst`
only choosing, in the hour that repeats as summer time ends, the second when 0, so that the many callers that leave
it 0 still get the zone's offset. Files' times, which DOS keeps in local time, are converted the same way wherever
they become POSIX or Windows times: the C library's `posix.h`, LLVM's `DOS64.h`, SERVER and SMB.SYS; ports that
take them to the epoch's seconds, as GZIP's header does, use `mktime()`. `dos64k_date_time()` now gives the clock's
local time, not the RTC's, which holds UTC with `RTC=UTC`. Without `TZ=` the zone is UTC and nothing changes.

### D258: MD5DEEP and its family are one program, md5deep's by default and hashdeep's with -c

2026-12-20. M21's hashing programs are DOS64's own, `apps/hashdeep`: MD5DEEP, SHA1DEEP, SHA256DEEP and XXHDEEP are
copies of one executable that tells its algorithm by its name, as the compressors do (D256). md5deep and hashdeep are
two programs whose switches clash (`-a` adds a hash to md5deep but audits with hashdeep, `-k` prints an asterisk but
reads known hashes); the roadmap asks for hashdeep's, so `-a`, `-k`, `-m`, `-x`, `-M`, `-X`, `-w` and `-v` are
hashdeep's, with md5deep's `-z` and `-f` besides, which clash with none. Without `-c` a run writes md5deep's lines, a
hash, two spaces and the whole name, in the program's algorithm; `-c` names the algorithms and writes hashdeep's file
format, header and all. Known files are read in both formats, md5deep's with or without sizes, and names compare as
DOS takes them, without regard to case and with `/` and `\` alike, so that files hashdeep made on Linux audit DOS64's
copies. The exit codes are those of hashdeep's manual, a bit for a known hash no file matched and one for a file that
matched none; hashdeep 4.4 itself gives only the first. MD5, SHA-1 and SHA-256 are mbedTLS's, XXH64 xxHash's
(`third_party/xxhash`, BSD-2-Clause), written in its canonical order as xxhsum writes it. The hashes and the known
files (`hashes.c`, `known.c`) make no system call and are unit tested on the host.

### D259: CONFIGURE edits only its settings' lines of CONFIG.SYS and AUTOEXEC.BAT

2026-12-20. CONFIGURE (M21) is a wizard of pages on `lib/tui`, one setting a page, each showing what the files set
now, and a last page that shows what will be written. It writes each setting where DOS64 already reads it, so that
the files stay ones the user can edit: the country and code page as CONFIG.SYS's `COUNTRY=` (a country file the line
named stays), the keyboard layout as AUTOEXEC.BAT's `KEYB xx,cp`, and 50 lines as its `MODE CON LINES=50`; choosing
the US layout or 25 lines takes the line out. Every other line stays as it was (`apps/configure/edit.c`, unit tested):
a directive is looked for in CONFIG.SYS's common part, the lines before its first block and its `[COMMON]` blocks, and
added at that part's end; a command is found by the program it runs, however it is written (`KEYB`, `keyb.exe`,
`C:\DOS64\KEYB.EXE`, after `@` or `LH`), and added at the file's end. The files are those of COMSPEC's drive, and
their old copies are kept as CONFIG.BAK and AUTOEXEC.BAK, as INSTALLHW keeps CONFIG.BAK. The countries listed are
those COUNTRY.SYS has, named from CONFIGURE's own table, and the layouts KEYBOARD.SYS's codes, the country's usual
one offered when none is set.

### D260: A stream socket can be peeked at

2026-12-20. Programs that read a header up to its end without taking what follows it, as Wget reads HTTP's, look at
what came before they take it: BSD's `recv()` has `MSG_PEEK` for it. DOS64's sockets get a call of their own in their
group, `DOS64_SYS_NET_PEEK` (`dos64_peek()`), that gives what `DOS64_SYS_NET_RECEIVE` would, waiting the same way, but
leaves it to be received again; datagram sockets refuse it. The TCP layer copies from its receive buffer at an offset
without moving its head (`net_tcp_peek()`), unit tested beside `net_tcp_receive()`.

### D261: An open file cannot be deleted or renamed

2026-12-20. DOS64 deleted a file that was open, freeing its clusters at once (D127), and a handle closing a file it
had written wrote its size and first cluster back into the directory slot the file had had, which another file may
have taken since: WGET, which deleted its WARC temporary files once open, cost another file its long name, and could
as well have given it another's clusters. As DOS does with SHARE loaded, and Windows always, `DOS64_SYS_DELETE` now
leaves a file that is open in the system file table, its entry's directory and position the same, and answers
`DOS64_E_SHARING_VIOLATION` when only such files matched; `DOS64_SYS_RENAME` refuses an open file with the same
error. Programs delete their temporary files once they are closed, as D127's libarchive layer already did.
`C:\TESTS\SHARETEST.EXE` checks both, and that the file is renamed and deleted once closed.

### D262: The start-up log goes to the serial port, the screen, both or nowhere

2026-12-20. LOADER.INI's `log=` takes `serial`, the default, `screen`, `both` or `none`; `log=screen` was the screen and
COM1 both, now `both`. A second BootInfo flag, `DOS64_BOOT_LOG_NO_SERIAL`, tells the kernel to leave COM1 alone: it
reads it before its first log line, and then neither the log nor panics write to COM1 and the debug monitor does not
start, so COM1 is an ordinary port for programs, which CONFIGURE's Serial ports offer. The loader keeps what it logs
before it has read LOADER.INI, and sends it to COM1 when LOADER.INI lets it, or when an error comes first. KLOG$ keeps
the log whatever `log=` says.

LOADER.INI is on the volume the firmware started the loader from, which is not always where DOS64.SYS is, nor the EFI
System partition: a disk image can start the loader from its FAT partition's own `\EFI\BOOT`. BootInfo version 3
appends that volume's device path, and `DOS64_SYS_LOADER_VOLUME` (0x031C) tells programs its drive letter, or, for a
volume without one such as the EFI System partition, its disk and sectors. lib/efiboot's `efiboot_read_file()` and
`efiboot_write_file()` then use the drive's files, so that the file system's caches stay right, or mount the volume
from its disk; CONFIGURE's Loader category changes LOADER.INI through them, keeping the old one as LOADER.BAK.

### D263: The VDM lists its settings for CONFIGURE

2026-12-20. `VDM /SETTINGS file` writes every setting DOSBox Staging and the VDM register, once they all are and before
anything starts: `[section]` lines, then a line a setting with its name, type (bool, int, hex, double, string or list),
default, the values it takes separated by `|`, and its help, separated by tabs, the help's line ends as `\n`, in ASCII
without DOSBox's markup. Deprecated settings are left out.

CONFIGURE does not run it: the settings change only when DOSBox Staging is updated, and CONFIGURE explains each of a
setting's choices, which DOSBox mostly describes in the setting's own text. `tools/vdm/gen_settings.py` makes
`apps/configure/vdmtable.c` from the listing, once each time DOSBox Staging is updated: each setting with its own
help, and each choice with its line of the setting's "Possible values:" list, the line of a `<placeholder>` such as
`<version>`, or, where DOSBox says nothing of it, an explanation written in `tools/vdm/choices.txt`.

The listing the table was made from is kept as `tools/vdm/settings.txt`, and a unit test runs the script on it with
`--check`, which fails when the table differs from what the script makes of it: a table edited by hand, or a listing
changed without the table, is caught by the build's tests. When DOSBox Staging is updated, the M12 scenario compares a
new listing with the one kept.

### D264: File sharing modes and record locking as SHARE gave them

2026-12-20. `DOS64_SYS_OPEN` takes the sharing modes of INT 21h AH=3Dh in the same bits: compatibility (0, what every
program asks unless it says otherwise), deny all, deny write, deny read and deny none. An open of a file the system file
table has open already is checked against each entry that has it, in `kernel/src/proc/sharing.c`, by table 01403 of Ralf
Brown's Interrupt List, which gives DOS 3 to 6.22's answers: it goes ahead, fails with `DOS64_E_SHARING_VIOLATION`, or,
where compatibility mode meets another mode, fails as a critical error, "Sharing violation reading drive C", which
offers Abort, Retry and Fail. A handler's Ignore becomes Fail there, as in DOS. Two of the table's cases go ahead for a
read-only file. DOS 7's table, which lets more readers in, is not followed: programs written for DOS expect the older
one, and Windows' clients come through the SMB server, which maps their share access itself.

SHARE is not a program: the check is always on, as DOS 4 and later made it for programs that open with sharing modes.
Handles a program duplicates or a child inherits share their entry, so they are never checked against each other. Before
it fails, an open is tried again `DOS64_SYS_SHARING_RETRY` times (3 at first), a pause apart (1 ms at first), as INT 21h
AX=440Bh set them, in milliseconds rather than DOS's loops, whose length hung on the processor's speed.

Record locking, `DOS64_SYS_LOCK`, is INT 21h AH=5Ch's: a lock is a byte range of a file, owned, as SHARE's lock records
were, by the entry of the system file table it was locked through and by the process that locked it, so that handles
duplicated from it share it and a child's inherited ones do not. Locks are kept by the file, its volume and where its
entry is, so that each program's own open of it meets them. Ranges may not overlap, the owner's own neither, and an
unlock names a range locked before, exactly. A range of no bytes locks nothing, as Windows has it, for the SMB server's
clients. Another's read or write that touches a locked byte fails with `DOS64_E_LOCK_VIOLATION`, or, for a file in
compatibility mode, as DOS made it, with the critical error "Lock violation reading drive C". A program's locks go when
it closes its last handle of the entry, or ends, which closes them all. The system holds 1024 locks, where SHARE's /L:
had 20; past them, `DOS64_E_SHARING_BUFFER_FULL`, DOS's error 36. Reads and writes look no further while no lock is
held.

The VDM passes DOS programs' sharing modes to DOS64's open, and INT 21h AH=5Ch on DOS64's drives locks through DOS64's
record locking (`dosbox/patches/0027-dos64-locking.patch`), so native programs, other VDMs and the SMB server's clients
meet a DOS program's opens and locks, and it theirs. DOSBox's own SHARE emulation, which its file_locking setting turns
on, still keeps the locks of its other drives. An open DOS64 refuses gives the DOS program DOS's error 20h, or 53h after
a critical error answered Fail, not the "file not found" DOSBox gave every refused open. All the programs of one VDM are
one DOS64 process, so a child DOS program owns its parent's locks through the handles it inherits, where SHARE's would
not: they share one DOSBox file.

The critical errors DOS64 meets for a DOS program go to that program's INT 24h, as DOS gave them (the VDM's
`critical.cpp`, `dosbox/patches/0028-dos64-critical-errors.patch`). The VDM is one DOS64 process, so DOS64's prompt
would be drawn over the VDM's screen, and its Abort would end the whole VDM: the VDM's DOS64 handler only notes the
error and answers Fail, and once the call is back in the VDM, the program's INT 24h is called with DOS's registers: AH
with writing, the file's data and the answers allowed, AL the drive, DI DOS's error code (0Dh for a sharing violation,
0Eh for a lock violation), BP:SI a block device's header, and the INT 21h caller's registers on the stack below the
handler's frame, where DOS left them. Retry makes the DOS64 call again; Ignore counts a read or write as done, as DOS
did, and is Fail for other calls; Fail gives DOS's error 53h; Abort ends the program once its INT 21h call has failed,
with the return mode of a critical-error abort. An answer the error does not allow becomes Fail, and a Fail it does
not allow Abort, as in DOS. The shell's INT 24h, which a program that sets none has, chains to DOS's prompt, written
through the BIOS on the VDM's own screen and answered from its keyboard. A program running in protected mode gets that
prompt without its INT 24h being called.

The SMB server opens each client's file with the sharing mode its CREATE's ShareAccess gives: sharing reading and
writing is deny none, reading alone deny write, writing alone deny read, neither deny all; FILE_SHARE_DELETE has no DOS
counterpart and is not kept. It asks DOS64 for the access the client asked for, reading, writing or both, so that the
modes meet as Windows' would. An open for nothing but the file's attributes, times or name holds no DOS64 handle, as on
Windows, where such an open passes whatever others share. SMB2 LOCK takes DOS64's locks through the open's handle:
every open is a system file table entry of its own, so each is its own lock owner, as Windows' handles are. Reads and
writes of another's locked range answer STATUS_FILE_LOCK_CONFLICT, a lock that cannot be had STATUS_LOCK_NOT_GRANTED,
and an unlock of a range not locked STATUS_RANGE_NOT_LOCKED; when one of a request's locks fails, those it took before
are unlocked. Shared locks are taken as exclusive ones, as DOS has no other kind: two clients' shared locks of the same
bytes refuse each other. Nothing waits for a lock: a request without FAIL_IMMEDIATELY is refused at once, as DOS
refused, and the client's program sees a lock violation. Renaming an open file closes and reopens its handle around the
rename, so its locks are lost. No one sits at the server to answer a critical error, such as a client's open meeting a
file a DOS64 program has in compatibility mode, so the server's handler answers Fail and the client gets the status of
the error that was failed, STATUS_SHARING_VIOLATION there.

The SMB redirector sends a program's sharing mode and locks to the server, so that its other clients meet them: lib/fs
gained two optional operations, `file_open_shared`, an open with the program's access and what it lets others do, and
`file_lock`. A filesystem others share gives them; DOS64's own leave them NULL, where the system file table's check and
DOS64's locks are all there is. A program's open on such a volume asks the server for its access, reading, writing or
both, and its sharing mode as CREATE's ShareAccess (NT_CREATE_ANDX's on SMB1): deny none shares reading and writing,
deny write reading, deny read writing, deny all nothing. Compatibility mode, which other computers do not know, shares
as deny none, as Windows' OpenFile maps OF_SHARE_COMPAT. DOS64's own opens, as for its passwords, still share
everything. Each entry of the system file table is an open of its own on the server, so its locks have the owner they
have in DOS64. A lock is DOS64's first, then the server's, exclusive and failing at once (SMB2 LOCK, SMB1's
LOCKING_ANDX); DOS64 lets go of its own when the server refuses. When a program closes its last handle of an entry
another process still has open, its locks are unlocked on the server too; closing the entry ends them there. The
server's refusals come back as `FS_SHARING_VIOLATION` and `FS_LOCK_VIOLATION`, DOS's errors 32 and 33: an open the
server refuses is tried again as DOS64's own are, and a read or write of bytes another client locked is the critical
error "Lock violation" for a file in compatibility mode, as a local lock is. A refused open never becomes the critical
error of compatibility mode meeting another mode, since the server does not say which modes met. A delete or rename of
a file open elsewhere is a sharing violation too now, where it was "access denied".

### D265: Programs in assembly get DOS64's API from an include made from syscalls.h

2026-12-20. DOS64's programs can be written in x86-64 assembly for NASM, without the C library, as DOS's were: the SDK
has what they need, and its Impulse Tracker port is to show it.

- **An include made from the C header.** `dos64/dos64.inc` includes `dos64/syscalls.inc`, which `tools/sdk/mkinc.py`
  makes from `syscalls.h` when the SDK is built, so that the two never part: its constants, function-like macros and
  enumerations, and each structure's members as `name.member` offsets with a `name_size`, the names NASM's `struc`
  gives, so that `istruc`, `at` and `iend` work with them. The offsets are not computed from the header's text but
  taken from the SDK clang's record layout dump for DOS64's target: they are those C programs use, padding included.
  Every name is a `%define`, not an `equ`, which would put each of the 1,600 in every program's symbol table.
- **Macros, not a library.** `dos64_entry` gives the program's entry point, `dos64_start`, and the `.dos64` header
  DOS64 runs only programs with, which crt1.o gives a C program; `dos64_call` makes a system call from DOS64's own
  convention (RAX the number, RDI, RSI, RDX, R10, R8 and R9 the arguments, RCX and R11 lost), which needs no stub;
  `dos64_exit` ends the program. `clang -nostdlib` links the object: the driver keeps the entry point, the subsystem
  and the base relocations, and leaves out crt1.o and the libraries.
- **NASM for the host.** The SDK builds NASM 3.02 for the host from `third_party/nasm` with its own configure script,
  out of its tree and without DOS64's patches, which are for NASM on DOS64 (D118); the toolchain file gives it to
  CMake's `ASM_NASM` language with the sysroot's include directory and the `win64` format, and the SDK's package has
  it in `bin`. On DOS64, `\DEV\DEVVARS` sets `NASMENV` to `\DEV\INCLUDE`.
- **One sample.** `sdk/samples/helloasm`, which writes a greeting and its command line from the process info block,
  is built on the host into `C:\SAMPLES\HELLOASM.EXE` and staged as source in `\DEV\SAMPLES`, where MAKE and ninja
  build it again with the self-hosted SDK. It replaces the sample there that called the C library from `main`: what
  that showed, the Microsoft x64 convention for calling C, the SDK's README tells.

### D266: Network printers are LPTn's, in print jobs the kernel ends as DOS's redirector did

2026-12-20. `NET USE LPTn: \\server\printer` connects a printer share, as INT 21h AX=5F03h's printers did, and what
LPT1 to LPT3 (and PRN, which is LPT1) print then goes to it instead of the parallel port. The kernel keeps the jobs,
in `net/core/printers.c`, and the redirector the share, so that any redirector can print and the rules are one:

- **What the redirector does.** Driver ABI 12 gives `dos64k_network_printer_add()` and `_remove()`, with a job's
  three calls: begin, named for the program that prints, write and end. SMB.SYS makes each job a file created on the
  printer share, written and closed, which the server prints: SMB2's CREATE, WRITE and CLOSE on a tree whose type is
  a printer's, and the same on SMB1, whose NT_CREATE_ANDX Samba and Windows take on printer shares, so the old
  print-file commands are not needed. Each printer has a connection of its own, as each drive has.
- **When a job ends.** As DOS's redirector ended them: when the handle that printed is closed for good (`COPY file
  LPT1`, a redirection to PRN), when the program that printed ends while jobs are separate, DOS's default, and when
  it is flushed (AX=5D09h), by a program or as the printer is disconnected. Combined jobs (AX=5D08h with 0) go on
  across programs until flushed; going back to separate jobs prints what was combined. A character device gained a
  close call for the first; the end of a process calls the second. PRINT, resident and never ending, flushes after
  each file, so that each file is a job.
- **What a job holds.** The printer's setup string first (AX=5E02h, 64 bytes at most), then what was printed. In text
  mode, DOS's default (AX=5E04h), tabs become blanks to the next column of eight, the column counted from the last
  carriage return, line feed or form feed, as DOS's redirector expanded them for printers that have no tab stops;
  binary mode sends the bytes as they are. The setup string and the mode stay with LPTn across disconnections.
- **One call.** `DOS64_SYS_NET_PRINTER`, the kernel's own rather than the redirector's, gets and sets the job mode,
  flushes, and gets and sets a printer's setup string and mode, for the VDM's INT 21h functions too. NET USE gained
  `dos64_net_use.printer` and NET's mapping list the printers after the drives, in bytes that were reserved.

The VDM prints on DOS64's printers too (`dosbox/vdm/printer.cpp`, `redirect.cpp`, patch 0029). DOSBox has no printer:
its LPT1 lost what was printed, INT 17h timed out and INT 21h AH=05h stopped it. The VDM's LPT1 to LPT3, PRN being
LPT1, are DOS devices that write to DOS64's through a DOS64 handle each, opened when first printed on; INT 17h prints
and reports a status through it, and AH=05h writes to the standard printer, handle 4. As the VDM is one DOS64 process
for all its programs, it ends their jobs as DOS's redirector would have: closing a DOS file of the device closes the
handle, which ends the job, and the end of a DOS program flushes what it printed while jobs are separate. A printer's
error through a file is a character device's critical error, which the DOS program's INT 24h gets with AH's bit 7 set
and the device's name in a header at BP:SI, or DOS's prompt, "Not ready writing device LPT3", shows; where DOSBox
silently took the output of a printer that is not there, DOS programs now meet it as they met DOS's. INT 21h's network
functions go to DOS64's: AX=5D07h to 5D09h and 5E02h to 5E05h to `DOS64_SYS_NET_PRINTER`, AX=5F02h to DOS64's
redirection list, drives then printers, and AX=5F03h and 5F04h to NET USE's calls, with NET LOGON's user and the
password the program gives. A drive connected that way is mounted in the VDM at once, and one disconnected taken away;
a disk with no letter, which DOS let a program reach by its name, is refused, as DOS64's drives all have one. The user
data AX=5F03h gives each entry the VDM keeps for AX=5F02h.

### D267: A CD's audio is read and played on the sound card, the drive playing it only as a fallback

2026-12-21. MSCDEX's audio requests had the drive play its audio, which came out of the drive's analog output and
reached the sound card through a cable. USB drives and most machines now have no such cable, so `DOS64_SYS_CD_AUDIO`
reads the audio sectors instead, with READ CD, and plays them in a stream of the kernel's on the default sound card:
2352 bytes a sector, 16-bit stereo at 44.1 kHz, 75 sectors a second. The drive's own commands, PLAY AUDIO MSF,
PAUSE/RESUME, STOP PLAY/SCAN and READ SUB-CHANNEL, are kept for a drive that cannot read audio sectors or a computer
without a sound card; the audio control mode page sets the drive's volume either way.

- **One player a drive.** `kernel/src/block/cdaudio.c` holds the logic, on the drive's SCSI commands and the stream as
  calls, so that its tests stand in for both; `cdplay.c` gives each CD drive letter a player on its block device the
  first time it is asked for, ATAPI and USB alike, as both pass SCSI commands through.
- **Filling the stream.** The stream holds a second. While a player plays on the card, the timer asks every 50 ms for
  the streams to be filled; the deferred work reads only when no disk operation waits halfway (`work_is_busy()`), and
  otherwise leaves it to the next tick, so that a CD's reads never come in the middle of another command to a drive.
  A program that keeps the processor without a system call holds the filling up, as it holds the kernel's other
  deferred work, and the music stops once the stream runs dry.
- **Where it plays.** On the card, the sector read last less what waits in the stream; from the drive, READ
  SUB-CHANNEL's position. Pausing on the card closes the stream, dropping what waited, and resuming opens it again
  from the sector paused at, so that a pause is heard at once.
- **The kernel's own streams.** `audio.c` gained streams no process owns, which no program reaches and no process's
  end closes; a CD's is scaled in software by the device's CD volume, which on a card's codec only reaches the analog
  CD line, and by the channels' volumes MSCDEX's programs set (255 at first).
- **Playing outlives the program,** as MSCDEX's did: a game's music goes on while it loads its next part.

LEMU's QEMU cannot play a CD's audio: its images have no audio tracks and its ATAPI drive plays nothing. The logic is
tested on the host with a simulated drive and sound card, the call against QEMU's drive for its table of contents and
its refusals, and on a real USB DVD drive with an audio CD, passed through to the VM (`USB_HOST` in `run-vm.sh`): its
fourteen tracks were read over USB, and a track played on the VM's HDA card, paused, resumed and stopped, the
position moving about 75 sectors a second and the recording holding the music.

DOS programs reach it through MSCDEX (`dosbox/vdm/cdrom.cpp`, patch 0030). DOSBox's MSCDEX answers INT 2Fh AX=15xxh and
its device driver's requests through a `CDROM_Interface` a drive; each of DOS64's CD drives gets one of the VDM's,
named by a path such as `DOS64:D`: the table of contents, play, pause, resume, stop, the Q channel and each channel's
volume through `DOS64_SYS_CD_AUDIO`, sectors through `DOS64_IOCTL_READ_SECTORS` (2048 bytes each; raw sectors are not
given), and the tray through `DOS64_IOCTL_REMOVE_DISK` and START STOP UNIT. MSCDEX asks for the table of contents a
track at a time, so the interface keeps it for a second. MSCDEX takes DOS64's CD drives under the letters DOS64 gave
them, which need not follow each other, as they did under MSCDEX. A stopped player tells where it stopped, the
range's end when it played to it, as a drive's Q channel does, rather than where the range began. A CD drive whose
disc has no file system, as a CD of music alone, is mounted in the VDM all the same, its kind taken from its device.
A DOS program played a track of a real USB drive's CD through MSCDEX's requests: PLAY AUDIO, the Q channel moving a
second at a time, STOP pausing it with the audio status's paused bit, RESUME playing to the range's end.

### D268: A program can ask for a single floppy drive's other diskette itself

A single floppy drive is A: and B:, and going from one letter to the other asks for the other letter's diskette
(D069): the kernel prints "Insert diskette for drive B: and press any key when ready" on the console and waits for a
key. Over a full-screen program, as a file manager or the VDM's screen, that line breaks the screen. DOS let programs
see it coming: IO.SYS called INT 2Fh AX=4A00h with the new and the current drive before showing its message, and
skipped the message when a program answered CX=FFFFh; the letter the drive was is at 0050h:0004h.

DOS64 gives the same as a hook and a call. `DOS64_HOOK_FLOPPY` hooks are called where the kernel would ask, in the
middle of the file operation, with the new letter and the current one (new | current << 8, 0 for A:); one returning
1 asked for the diskette on its own screen, and the kernel shows nothing and waits for nothing. The hook runs as its
program, as the other hooks, and may use the console and the keyboard, not the disks, which are in the middle of the
operation. `DOS64_SYS_FLOPPY_LETTER` (0x0705) tells which letter the drive is, 1 for A:, or 0 before either has been
used, when the first used takes the drive without asking; given a letter, it makes the drive that letter without
asking, after the cache's writes for the other letter's diskette reach it, for a program that asked for the diskette
before its file operation. It fails with invalid function when A: and B: are not one drive.

FLOPTEST.EXE (`tests/sdk/floptest`), on one floppy drive of QEMU's, reads a file through B:, A: and B:: without a
hook the kernel asks at each change; with one, the hook is called with B: from A:, A: from B: and B: from A:, its own
line shows in place of the kernel's and nothing waits; the call then makes the drive A: and asks nothing.

DOS programs ask as they did under DOS (`dosbox/vdm/critical.cpp`). Before each of a program's calls on A: or B:
that goes through a path or asks for the drive's space, the VDM looks at which letter the drive is; when it is the
other one, it calls the program's INT 2Fh AX=4A00h, then, unless the program answered CX=FFFFh, prints DOS's "Insert
diskette for drive B: and press any key when ready" on the VDM's screen and reads a key through the BIOS, and makes the
drive the letter with `DOS64_SYS_FLOPPY_LETTER`, which keeps the kernel from asking over the VDM's screen. The letter
is kept at 0050h:0004h, from the kernel's when the VDM starts. The VDM mounts the letter the drive is not without
asking for its diskette, which before stopped the VDM's start at the kernel's line. A program in protected mode gets
DOS's line without its INT 2Fh, as with INT 24h. FLOPSWAP.COM (`tests/programs16/flopswap.S`) read a file through B:,
A: and B: with DOS's line on the VDM's screen and no line of the kernel's in its log; with its own INT 2Fh, the handler
was called with A: from B: and B: from A: and DOS's line did not show.

### D269: Sapphire draws in true colour at the display's resolution, with stb_truetype, colour icons and themes

2026-12-21. D251 gives Sapphire what GEM's VDI and AES did, but DOS64 does not have their limits: the loader leaves
the kernel a GOP framebuffer of 32 bits a pixel, often 1920x1080 or 3840x2160, that cannot change mode (D012, D076).
VGA's 640x480 in 16 colours, which MAXVIEW draws in, is a surface the kernel scales by the largest whole number that
fits: on a 30" 3840x2160 display, 147 pixels an inch, a pixel becomes a block of 4x4, 0.7 mm wide, where a 14" VGA
monitor's was 0.4 mm, between black bars. So Sapphire keeps GEM's look and drops its limits:

- **Licence:** Sapphire is linked into the programs built with the SDK, ports of GEM's programs and others of any
  licence, so it is under the SDK runtime's Apache-2.0 WITH LLVM-exception (D027), as are its header and resources.
  MAXVIEW's code that becomes Sapphire's takes that licence as it moves into `lib/sapphire`; MAXVIEW itself stays
  GPL-3.0-or-later. What Sapphire links must allow it: stb_truetype does, FreeType and HarfBuzz stay outside it, for
  the programs that want them.
- **Colour:** a colour is red, green, blue and alpha, 8 bits each, in every call, whatever the display's depth.
  Surfaces are in the display's format, or indexed with a palette for the classic modes, where colours are taken to
  the nearest entry. GEM's 16 colours are named colours. The writing modes stay (replace, transparent, XOR, reverse
  transparent), and blending by alpha is added.
- **Resolution:** a program draws in Sapphire's pixels, which are the display's times a whole number, the scale,
  chosen from the display's size and pixels (from EDID when known) so that things are about the size a VGA monitor
  showed them, and changed in CONFIGURE: 2 on that 30" display, a desktop of 1920x1080. Sapphire draws on the native
  mode, the framebuffer itself, not on a scaled classic mode: bitmaps, bitmap fonts, patterns and frames repeat each
  pixel by the scale, and look as on VGA; outline text, lines, curves and images are drawn at the display's own
  pixels, and are sharp. A scale of 1 on a 640x480 surface is what MAXVIEW shows now.
- **Fonts:** bitmap fonts, the console's 8x16 and 8x8 in the code page and others in GEM's style, and outline fonts,
  TrueType and OpenType, drawn by stb_truetype (MIT or public domain): it reads TrueType's and CFF's outlines, font
  collections and the `GPOS` table's kerning, where today's fonts keep it, and draws glyphs with grey edges.
  libschrift, smaller and more careful with bad files, reads only TrueType's outlines and the old `kern` table, so it
  would kern no recent font and refuse every `.otf` one; FreeType is far larger and its licence has an advertising
  clause. stb_truetype trusts its files, so Sapphire checks a font's tables before giving it to it (their offsets
  and lengths within the file, glyphs' within `glyf`, how deep composite glyphs go), and the check is fuzzed on the
  host with libFuzzer. Nothing is hinted: at a scale of 2 or more, text 8 of Sapphire's pixels tall is 16 or more of
  the display's, where grey edges do without hinting; small text at scale 1 takes bitmap fonts. Text is not shaped:
  scripts that need it are for programs with HarfBuzz.
- **The fonts that come with DOS64:** GEM's own bitmap fonts, its system font and GDOS's Swiss and Dutch in their
  sizes, released under the GPL with GEM's sources in 1999 (version 2 only, as FreeGEM gives it), imported in
  `third_party/gem-fonts` and converted to Sapphire's format by a host tool. They are files of their own, read at run
  time, never built into Sapphire or a program: their licence fits neither Apache-2.0 nor GPL-3.0-or-later code they
  would be linked into, and a file read is only aggregated. Beside them, open-source TrueType or OpenType fonts that
  may be redistributed and look close enough to GEM's: one for its system font, a sans-serif for Swiss and a serif
  for Dutch, imported with their origin and licence. Which is the default for menus
  and dialogs, GEM's bitmap font or an outline one, is chosen by comparing them on the screen at each scale.
- **Icons:** GEM's icons were one colour on a mask. Sapphire's are in colour with alpha, in several sizes, the
  nearest drawn and the others scaled; a GEM icon, as the `.RSC` converter brings it, is one of them, in two colours.
- **Themes:** MAXVIEW's colour schemes, GEM's palette with DR DOS 6's eight colour sets, its fills and its frames,
  become Sapphire's themes, one chosen for the whole of DOS64 and used by every program, in CONFIGURE and in MAXVIEW's
  Color Schemes dialog. A theme may give any colour, not only GEM's 16.

### D270: The computer switches itself on at a time through the RTC's alarm, set as DOS64 switches it off

A PC's RTC has an alarm, and ACPI lets it switch a computer in S5 on again: RTC_EN in PM1's enable register makes the
alarm a wake event. DOS64 uses it for programs that want the computer on at a time: SCHEDULER for its events, and
ALARM, which does nothing else. The BIOS's own alarm, INT 1Ah AH=06h and INT 4Ah, is not given to DOS programs: none
of DOS64's needs it.

`DOS64_SYS_WAKE` keeps the times, each program's under a name of its own ("ALARM", "SCHEDULER") so that one does not
undo another's; they are local time, kept as UTC, and last until DOS64 switches the computer off or restarts. A time
gone by is refused, and every time where the computer has neither the CMOS RTC (with ACPI's PM1 event block) nor the
firmware's SetWakeupTime. As DOS64 switches the computer off, the earliest time still at least ten seconds ahead is
set into the RTC's alarm, as Linux's rtc-cmos sets it: seconds, minutes and hours in registers 01h, 03h and 05h, in
the RTC's own encoding (BCD or binary, 12 or 24 hours), the day and month in the registers the FADT names (offsets 106
and 107) where it names them, and AIE in status B, the alarm's flag cleared by reading status C; the time is the
RTC's, UTC or local as RTC= says. Then, after `\_PTS(5)` and the clearing of the wake status, RTC_EN (bit 10) is set
in PM1's enable registers before S5. Without a time, the RTC's alarm is turned off, so that an earlier one does not
switch the computer on again. A computer without the CMOS RTC gets the time through UEFI's SetWakeupTime. The alarm's
registers are read back into the log, for a computer that does not switch itself on.

Without the FADT's day and month alarm registers, as on QEMU, the RTC only matches the time, so the computer switches
itself on the next time the time comes. QEMU does not wake from S5, so the switch-off was tested with -no-shutdown and
the log: ALARM's 20:00:00 went into the RTC as 20h:00h:00h with status B 22h (AIE, 24 hours), and RTC_EN into PM1a's
enable register (0400h).

SCHEDULER's events can wake the computer, each with "Wake the computer for this task" (`Wake=Yes` in SCHEDULER.INI).
Its resident part keeps its time, under the name SCHEDULER, two minutes before the next such event, looked at each
minute and when the events are read again, so that SCHEDULER /LOAD in AUTOEXEC.BAT is resident when the event's time
comes; unloading it cancels the time. With ALARM's time on 25 December and a daily event at 08:30 that wakes the
computer, DOS64 switched off with SCHEDULER's 08:28 in the RTC, the earlier of the two.

### D271: A logo covers the screen while DOS64 starts, LOGO.SYS as on MS-DOS 7

MS-DOS 7 showed a picture while it started, LOGO.SYS, a BMP in the root of the boot drive, until Windows or the
prompt took the screen, and Esc took it away to show what was written behind it. DOS64 does the same with its own
logo (`docs/logo`).

The logo is on the screen before the kernel reads CONFIG.SYS, so the loader reads it, and LOADER.INI sets it: `logo=`
takes a BMP file on C:, the drive DOS64 starts from, or `off`; without it, `logo=C:\LOGO.SYS`. The loader knows no
drive letters, so C: is where it finds DOS64.SYS: its own volume first, then the others; another letter is refused in
its log. `C:\LOGO.SYS` is made when DOS64 is built (`tools/logo/mklogo.py`), from the PNG laid over black, as an
uncompressed 24-bit BMP, which any paint program reads and writes. The loader reads uncompressed BMPs of 1, 4, 8, 24
and 32 bits (`boot/src/bmp.c`, unit tested), 32 bits with an alpha channel laid over black, up to 4096 pixels each
way, decodes it into pages of their own, DOS64_MEMORY_LOGO, and gives them to the kernel in BootInfo version 4. With
the log on the screen (`log=screen` or `both`) there is no logo: who asked to see the log sees it. INT 2Fh
AX=160Eh, MS-DOS 7's own logo call, is not given: what it did is not known, and no program DOS64 runs needs it.

The kernel draws the logo as the screen starts (`console/screen.c`), centred on black, scaled down by averaging when
it is wider than two thirds of the screen or taller than half of it. The text screen goes on behind it: its cells
change unseen, and nothing is drawn over the logo. It goes away when DOS64 needs the screen seen: a program reading
the keyboard (the console's reads, as the first prompt, the critical error's and the floppy's prompts, and the
keyboard calls), the boot menu and F8's questions, Esc, and a program taking the screen (a graphics mode, the text
memory mapped, a mode set). The kernel's own wait for F5 and F8 does not take it away. Esc is taken from every
keyboard before anything else sees it, and goes no further. Taking it away only marks it, as Esc comes in an
interrupt; the screen's next redraw draws every cell again, and frees the logo's pages. Tested in QEMU: the logo
stayed through a DELAY 20 in AUTOEXEC.BAT and left at the prompt, the line AUTOEXEC.BAT wrote behind it then shown;
Esc in the middle of the DELAY showed it at once, and the DELAY went on.

CONFIGURE's Loader category asks for it: DOS64's logo, none, or another picture, whose path on C: a page of its own
takes, checked on the drive DOS64 started from; DOS64's own logo writes no line. `C:\LOGO.SYS` and `C:\DOS64.SYS` are
read-only, hidden and system files, as DOS's own system files were, on every image mkimage makes and where SYS puts
them; SYS copies LOGO.SYS with DOS64.SYS when the source has one.

### D272: MS Mouse 6 and 7's later calls, with acceleration profiles of DOS64's own

MS Mouse 6 and 7 added calls DOS64's mouse lacked: alternate handlers chosen by the shift keys (INT 33h AX=0018h and
0019h), the interrupt rate (001Ch), the hot spot and the cursor's counter read back (002Ah), the ranges read back
(0026h and 0031h), and acceleration profiles (002Bh to 002Dh). They are DOS64 calls in the mouse's group, each with
the INT 33h function as its low byte.

An alternate handler has a mask of the conditions it is called for, movement and the left and right buttons', and of
the keys, Shift, Ctrl and Alt, of which one at least; there are three at most, one for each set of keys, and the same
keys again replace it. While its keys are held, exactly, it is called in place of the event handler of 000Ch, its
event's conditions carrying the keys; else the event handler is called as before. They go when their program ends,
and at a reset, as the event handler does.

The rate is the PS/2 mouse's sample rate: INT 33h's 30, 50, 100 and 200 reports a second become the nearest PS/2 has,
40, 60, 100 and 200, and 0 stops the reports until another rate. The mouse's interrupt is held off meanwhile; it is
told to stop reporting, the bytes of a packet on its way read past until it acknowledges, the rate set, and its
reports started again, the packet decoder starting afresh. USB mice report as they do.

There are four acceleration profiles, laid out as INT 33h AX=002Bh's buffer: each up to 32 steps of a speed and a
factor, in sixteenths, and a name of 16 characters. The speed is in mickeys a thirtieth of a second, the rate MS
Mouse's reports had, from the mickeys and the time since the last report, as the double speed threshold measures it;
the factor is the one of the last step that speed has reached, 1 below the first. It applies after the sensitivity and
the double speed threshold, which stay as they were. The profiles are DOS64's own, not MS Mouse's curves: Normal, the
first and the one at start, adds nothing, so that the mouse moves as it did; Moderate, Fast and Fastest speed it up
from 4, 2 and 1 mickeys a thirtieth of a second, to 1.75, 3 and 4 times. A reset keeps them, as it keeps the
sensitivity; a program's saved state carries them. MOUSE7.EXE (`tests/sdk/mouse7`) tried them in QEMU: the cursor's
counter, hot spot and ranges, the profiles and their names, Fast chosen and 9 refused, the movements going to the
event handler without Shift and to Shift's alternate handler with it, and the rate set.

CONFIG.SYS's `MOUSE=across,down,threshold,profile` sets the sensitivities, 1 to 100, and the acceleration profile the
mouse starts with, any of them left out for its default, as `MOUSE=,,,3`; the kernel's mouse is set up before
CONFIG.SYS is read, and a reset keeps them. CONFIGURE's System category asks for them on two pages, Mouse speed and
Mouse acceleration, and writes the line without the fields left at their defaults, or none at all. Set to 70, 60 and 40
with Fast, they were in force after a restart.

DOS programs get the same in the VDM, from DOSBox's INT 33h driver (patch 0031), which had neither the alternate
handlers nor the profiles. The alternate handlers are kept beside the driver's state; at each interrupt, the keys held,
from the BIOS's shift flags at 0040h:0017h, choose one, which is called in place of the event handler with the
conditions and the keys in AX. The profiles are kept in DOS memory of their own, laid out as AX=002Bh's buffer, so that
AX=002Ch and 002Dh hand programs a pointer into it, and applied as the mouse moves, from its speed since the last
movement. The driver starts with DOS64's sensitivity and profiles, as `MOUSE=` set them (`VDM_MouseSettings`), and
AX=002Bh with BX=FFFFh puts them back. MOUSE7D.COM (`tests/programs16/mouse7d.S`) read MOUSE=70,60,40,2 back from the
driver, chose and refused profiles, and counted movements in its event handler without Shift and in Shift's alternate
handler with it.

### D273: DOS64's manuals look as Open Watcom's do, made by asciidoctor-pdf with a theme and a converter of their own

DOS64's manuals, the SDK's, the DDK's, the guide to `lib/tui` and the User's Guide (M22), are AsciiDoc books made into
PDF files by asciidoctor-pdf when DOS64 is built, and look as Open Watcom's documentation looks, which programmers of
DOS know: its C Library Reference was measured for it, its text and layout read, never its words copied. Letter
pages; Times for the text, ten points, Courier for code, and Helvetica bold oblique for headings and running titles,
as Open Watcom's use Times, Courier and Helvetica Narrow Bold Oblique; these are the PDF base fonts, which need no font
files nor their licences, but set Western European text only, so a screen with box-drawing characters goes in as a
picture. Headings stand at the margin and their text is indented under them. A chapter starts a page under a heavy
rule and a thin one, its number before its title, with no running header; sections are numbered "1.1", no dot after.
The book's title is at the top of the left pages and the chapter's on the right ones, and the page number and the
section's title at their foot. Terms are bold italic, their descriptions indented under them; the contents are
centred, with dotted leaders. A reference's entries are sections with the role `function`: each starts a page,
unnumbered, its name over a rule, its labels (Synopsis:, Description:, Returns:, Errors:, See Also:, Example:,
Systems:) bold at the margin with their text beside them in a horizontal description list with the role `entry`, and
a rule closes it.

`docs/style` holds the theme, `dos64-theme.yml`, and the converter, `dos64-pdf.rb`, a subclass of asciidoctor-pdf's
for what a theme cannot give: the chapter's rules and the header it leaves out, the entries' pages, rules, margin and
bold labels with their colons, the section numbers without their dot, and the entries unnumbered. `STYLE.adoc` is how
the manuals are written, and the specimen of every element they use; the build makes it into `STYLE.pdf`.
`cmake/Dos64Docs.cmake`'s `dos64_add_manual()` makes each book, dated by SOURCE_DATE_EPOCH when it is set; without
asciidoctor-pdf on the host the manuals are left out, and the build says so.

The SDK's book is `docs/sdk/SDK.adoc`, a file for each chapter: the programmer's guide (the SDK and its licences,
installing it, building programs, what a DOS64 program is, assembly, the samples), then the reference of
`<dos64/dos64.h>`, which its tasks write a group of calls at a time. The host test `sdk_reference_tests` keeps the
reference and the header together, as HELP's test keeps its topics and the programs: every function of the header,
each line that declares a name beginning with `dos64_` and a parenthesis, has an entry, a section with the role
`function` whose title names it, or a line in `docs/sdk/pending.txt`, never both; and every entry and line names one
of the header's. A new function then gets its entry, or at least its line in the list.

### D274: A struct tm carries its zone's offset and abbreviation

2026-12-21. LLVM libc's `strftime` wrote `%z` and `%Z` from `struct tm`'s `tm_gmtoff` and `tm_zone`, which it gives only
on Linux; elsewhere it wrote `+0000` and `UTC`, so that on DOS64, whose `localtime` is in `CONFIG.SYS`'s zone since
D257, a program printing a local time with its zone wrote the wrong one. DOS64's `struct tm` now has the two fields too
(libc patch 0019), as glibc's and BSD's have: `localtime` and `mktime` set the offset and the abbreviation in force at
the time, and `gmtime` sets 0 and `GMT`. `tm_zone` points into a table of the abbreviations seen, which the library
keeps for the program's life, as a zone has few. The kernel gives the abbreviation of any time: `DOS64_SYS_CONVERT_TIME`
fills `dos64_zone_time`'s new `abbreviation` when asked with `DOS64_CONVERT_ABBREVIATION`, and otherwise reads and
writes the structure without it, so that callers built before it are left alone. A `struct tm` is 16 bytes longer:
programs built with the SDK before this change are rebuilt.

### D275: libc++'s time zone database reads IANA's tzdata.zi from \DOS64\ZONEINFO

2026-12-21. libc++ was built without its time zone database, as DOS64 had no zones when the SDK began; since D255 it
has IANA's, so `<chrono>`'s `tzdb`, `current_zone()`, `zoned_time` and `locate_zone()` are built too. libc++ reads the
database as text, IANA's `tzdata.zi` and `leap-seconds.list`, not the TZif files the kernel reads: the build makes
`tzdata.zi` from `third_party/tz` as tz's Makefile does, with its `ziguard.awk` and `zishrink.awk`
(`cmake/TzdataZi.cmake`, needing an awk on the host), and puts both files beside the compiled zones in
`\DOS64\ZONEINFO`, some 110 KB; their names have a dot, which CONFIGURE's list of zones leaves out. libc++'s patch
0006 looks for them in the boot drive's `\DOS64\ZONEINFO`, the drive of `COMSPEC`, as the TLS library finds its
certificates, and takes the current zone from `dos64_time_zone_info()`, the name `CONFIG.SYS`'s `TZ=` gave, `UTC`
without it: DOS64's `TZ` variable holds the zone's POSIX rule for C programs, which is no zone's name. A `TZ` that is a
zone's name still comes first, as libc++ has it. libc++ counts the database as experimental: programs that use it are
compiled with Clang's `-fexperimental-library`, which links `libc++experimental.a`.

### D276: Each of a program's threads has its own thread-local storage

2026-12-21. Supersedes D084's shared TLS. With one copy for the whole program, a C++ `thread_local` object was one
object, destroyed when the first thread that used it ended while the others still used it, as libc++abi keeps the list
of a thread's `thread_local` destructors in `__thread` variables; and libc++abi's exception globals, a `thread_local`,
were shared, so that exceptions caught at once in two threads mixed. Each fiber now has its own copy, as threads have
on every other system:
- **The kernel makes the copies:** it alone knows every module of the program and its TLS template.
  `DOS64_SYS_TLS_CREATE` (0Fh of group 00h) allocates, in the program's memory, an array of 256 block pointers laid
  out as the one at the thread block's 800h, followed by a block for each module with a TLS directory, copied from its
  template and zero-filled after it, each aligned as its directory asks (16 bytes at least, a page at most), and
  returns the array. `DOS64_SYS_TLS_FREE` (10h) frees one, refusing the one GS:58h points to. The memory is the
  program's, not the kernel's (not `UMEM_SYSTEM`), so the kernel keeps no list of copies and frees them with the
  program. `libdos64` gives them as `dos64_thread_storage_create()` and `dos64_thread_storage_free()`, named so as not
  to be taken for `<dos64/tls.h>`'s Transport Layer Security.
- **The C library switches them:** the first fiber keeps the array the program started with; every other gets a copy
  when it is created, and the switch from one fiber to the next stores the next one's array at GS:58h, which the
  thread block lets the program write. Code the compiler made keeps finding a variable through GS:58h and the module's
  `_tls_index`, so nothing changes for programs or DLLs. A fiber's copy is freed with its stack when it is joined, or
  when a detached one is swept, after its `tss` destructors ran, which run libc++abi's `thread_local` destructors.
- **No thread callbacks:** TLS callbacks and DLL entry points are not called with Windows' `DLL_THREAD_ATTACH` and
  `DLL_THREAD_DETACH`. The kernel has no threads and would call them on the creating fiber with another's storage in
  place; C's `tss` destructors and C++'s `thread_local` objects do what a program needs at a thread's end.
- **errno stays as it was:** LLVM libc is built for a single thread (`LIBC_THREAD_MODE_SINGLE`, errno shared), so the
  fibers still keep errno in their own structure across a switch.
- **What it costs:** a page or more for each thread (the array takes 2 KiB) and two system calls in its life; a switch
  costs one store more.

### D277: C++'s type_info objects compare by name, as on Windows

2026-12-21. Each DOS64 image, a program or a DLL, is linked on its own, with its own copy of the `type_info` object of
every type it uses, as on Windows: no dynamic linker merges them, as ELF's does. libc++ compared them by address, as on
ELF, so that an exception thrown in a DLL was not caught by its type in the program, and `dynamic_cast` and `typeid`
told one type apart from itself across images. libc++ is built with `LIBCXX_TYPEINFO_COMPARISON_IMPLEMENTATION=2`, its
comparison by name that Windows and MinGW get, which libc++abi's catching and `dynamic_cast` use too. Two types of the
same name with internal linkage in two images compare equal, as on Windows. libunwind is built with its symbols hidden
(`LIBUNWIND_HIDE_SYMBOLS`), as on Windows, so that a C++ DLL does not export libunwind's API.

### D278: lib/tui and lib/nls are under the SDK runtime's licence

2026-12-21. Refines D027. A program of any licence built with the SDK should be able to look and work as DOS64's own
full-screen programs do, so lib/tui, the text-mode user interface library, is licensed Apache-2.0 WITH LLVM-exception,
as the SDK's runtime and Sapphire (D269) are, and so is all of lib/nls, the code pages, country data, fonts and DBCS
tables, which lib/tui's DOS64 backend compiles in to draw its lines and boxes in any code page. Both were written for
DOS64 alone, so no one else's consent was needed. lib/tui no longer uses lib/base, which stays GPL-3.0-or-later: its
sources take `memcpy()`, `memset()` and `strlen()` from the C library, which every program built with the SDK and the
host tests have. The programs of DOS64 that use them stay GPL-3.0-or-later, as Apache-2.0 code may be part of a GPL-3
work. The guide to lib/tui (M22) says what a program must keep: the libraries' notices with their sources.

### D279: What a driver's DriverEntry registered is counted, and a driver that fails with some left stays in memory

2026-12-21. The kernel cannot undo what a driver registered before its DriverEntry failed: only the driver knows how to
quiet its hardware first, and its interrupt handlers, timers, devices and callbacks point into its image. So the loader
counts them: it binds a driver's imports of the kernel functions that register or release something (interrupts,
timers, deferred work, network cards, USB and audio drivers, the redirector, network drives and printers, the console
filter, character and block devices) to wrappers that count the calls made from the image being started, matched by
the export's address so that imports by ordinal are caught too. Deferred work and USB listens count as held for good.
A DriverEntry that fails with nothing left is unmapped as before; one that leaves registrations keeps its image mapped,
in the list of loaded drivers so that MEM shows its memory, and the log says how many it left. The loader gives the
program that loaded it `DOS64_E_DLL_INIT_FAILED` whatever the driver returned, which DEVLOAD shows as "the driver did
not start", the driver having printed its reason; the driver's own code goes to the log. A block device the kernel
refuses leaves nothing behind (no registration, no drive), names longer than 15 characters are refused rather than
cut, a taken name gives `DOS64_E_FILE_EXISTS`, and a removable device takes A: or B: when one is free, then C: up to
LASTDRIVE. Driver ABI 13 says so, which RAMDRIVE checks to know whether it may free a refused disk. Drivers check the
ABI they need, not the header's latest, and give `DOS64_E_NOT_SUPPORTED` with a message naming it.

### D280: One disk's sector that cannot be written never stops another's transfer

2026-12-21. A write-protected diskette showed that a dirty sector the disk cache could not write back stopped every
other disk: each transfer that needed room tried to write it first and failed with its error, so creating a file on C:
gave "Write protect error writing drive C". Now read caching, which removable disks use, writes to the device first and
keeps the data only when the write succeeded, so a failed write leaves nothing dirty. When the cache makes room, a dirty
sector that cannot be written stays dirty and moves to the newest end, and the next oldest is taken; with no room at
all, the transfer goes to its device around the cache. The cache asks each disk its media generation: a dirty sector of
an older one, of a diskette taken out or changed, is dropped and counted as lost, not written to the new one. A failed
write to a removable disk checks its media. Every error is the error of the device the transfer was for.

### D281: COMMAND.COM has a critical error handler of its own, and Abort ends the command

2026-12-21. On MS-DOS, Abort at "Abort, Retry, Fail?" during an internal command ended the command, not COMMAND.COM,
and a batch program went on with its next line (checked on MS-DOS 6.22). DOS64's COMMAND.COM had no handler unless /F
or CritFail asked for one, so the kernel ended it, and the primary shell's end left the system without a shell.
COMMAND.COM now always installs its handler: with CritFail or /F it answers Fail; otherwise it asks the user with
DOS64_SYS_CRITICAL_ASK (libdos64's `dos64_critical_ask()`), which puts DOS64's own question and returns the answer
without acting on it, and turns Abort into Fail with a flag that stops the command quietly, as Ctrl-C does. Programs
COMMAND.COM starts still get the kernel's question, where Abort ends them. When the command interpreter cannot be
started, or the primary one ends, the kernel asks for one to start, as MS-DOS did, instead of the test console it had
before COMMAND.COM could run, which is gone. DIR reports why a search failed ("Fail on INT 24") instead of "File not
found", as MS-DOS 6.22 does.

### D282: DOS programs in the VDM cannot read or write DOS64's sectors

2026-12-21. DOSBox's INT 25h and 26h read and write sectors only of its own FAT images, and reported success doing
nothing on its other drives, which DOS64's drives are in the VDM: a DOS disk tool believed it had worked on an empty
buffer. A patch of DOS64's makes them fail with AX=8002h, drive not ready, and the carry set on those drives, so the
tools say they cannot work. DOS64's own CHKDSK, SCANDISK, DEFRAG and the others do that work.

### D283: DOS64's loader goes in \EFI\DOS64 on an EFI System partition another system uses

2026-12-21. SETUP, SYS and PKG wrote DOS64's loader as \EFI\BOOT\BOOTX64.EFI, the firmware's fallback path, which on a
partition shared with Windows or Linux replaced their own fallback loader. Now, when that file exists and is not
DOS64's, recognised by the path \EFI\DOS64\LOADER.INI that only DOS64's loader names, the loader goes to
\EFI\DOS64\BOOTX64.EFI and DOS64's boot entry names it there; otherwise \EFI\BOOT as before. lib/efiboot does it for
the three programs; SYS reads the loader from \EFI\DOS64 first.

### D284: DOS64's version is major.minor.patch, the build's project version

2026-12-21. VER said "DOS64 0.01" from the kernel's own numbers while the packages said 0.1.0 from CMake's project
version. The kernel now takes its version from the project's, passed when it is compiled, and DOS64_SYS_VERSION gives
it as major << 16 | minor << 8 | patch (DOS64_RELEASE); VER prints "DOS64 0.1.0 (DOS 7.10)", and SYSINFO, MAXVIEW and
CMake's system information read it so. The DOS version DOS programs see does not change.

### D285: Programs learn a disk's model with DOS64_IOCTL_DISK_MODEL

2026-12-21. SETUP and FDISK named disks only "Disk 1" and "Disk 2", where several look alike; MS-DOS's FDISK did too,
but a user choosing which disk SETUP erases needs to know which is which. DOS64_IOCTL_IDENTIFY gives a disk's raw
identify data, which only SYSINFO decodes. DOS64_IOCTL_DISK_MODEL (0x19, libdos64's `dos64_get_disk_model()`) gives
the model the kernel takes from it: an ATA or NVMe disk's model number, a SCSI or USB disk's vendor and product,
without their padding, at most 47 characters, or DOS64_E_NOT_SUPPORTED when the device names nothing. SETUP's and
FDISK's disk lists, and the screens that name the disk SETUP installs on, show it beside the disk's number. SYSINFO
keeps its own decoder for the rest of the identify data.

### D286: The manuals are the DOCS package

2026-12-21. DOS64's manuals, the User's Guide, the SDK's, the C and C++ libraries', the DDK's and the TUI library's
(D273), are a package of their own, DOCS, as the demos and the SDK are: their PDF files, staged in `\DOS64\DOCS` when
the build makes them, so that PKG installs, upgrades and removes them as any package, and a build without
asciidoctor-pdf makes none. The manuals' own style guide is for writing them, and stays out.

### D287: SETUP.INI says what SETUP installs, and /WITH and /WITHOUT choose components

2026-12-21. What SETUP installs of the repository is no longer written in its code. `\PACKAGES\SETUP.INI`, from
`apps/setup`, put beside the index and signed as it is, gives in its `[Packages]` section each package `Required`,
`Chosen` or `Offered`: installed always, chosen at first, or left out until the user chooses it. DOS64 is always
required, a package the file does not name is offered, and one the repository has not is left alone, as TESTS in a
release build. In a signed repository SETUP.INI must verify too, or SETUP stops, as it stops for the index. The switches
name the components by their packages, `/WITH:` and `/WITHOUT:`, each with one name or several separated by commas,
applied in order after `/M`, which keeps only the required ones; they take the place of `/NODEMOS`, `/NOSDK` and
`/TESTS`, so a new package needs no new switch.

### D288: IPHETH.SYS speaks the iPhone's protocols itself: usbmux, lockdown, its session and its pairing

2026-12-21. An iPhone tethers only for a computer it trusts that opens a lockdown session with it (M24). DOS has no
service running beside the programs, so the driver that takes the iPhone does all of it: `IPHETH.SYS` takes the
iPhone's management interface (FF/FE/02), which the USB core offers before the Ethernet interface, and speaks usbmux on
its bulk endpoints; on each connection of a paired iPhone it opens the session, and a program asks it, through a
character device, to pair, check or forget an iPhone, writing the pairing record the driver reads. The protocols are
written from what usbmuxd and libimobiledevice show of them (GPL-2.0-only or GPL-3.0-only, and LGPL-2.1-or-later),
whose code is not used; their code is in the driver's directory, as only `IPHETH.SYS` uses it, and the host's unit
tests compile it there.

usbmux (`usbmux.c`) knows no USB: it takes what the bulk IN endpoint brings, which the driver copies into a ring in
the interrupt and gives it in deferred work, and sends each packet through the driver, ended with a packet of no bytes
when it fills its last USB packet. The host sends version 2.0 under the 8-byte header, and on the iPhone's version 2 a
SETUP packet holding 07 under the 16-byte header, whose numbering starts there: the host's packets count from 0, and
each echoes the number the iPhone sent last. The host's magic is FEEDFACE; the iPhone 16 Pro Max on iOS 26 answers with
FACEFACE, so the iPhone's is not checked, as usbmuxd does not check it. Connections are TCP without its checksum: SYN
from the host's port, from 1, answered with SYN and ACK, data under ACK alone and acknowledged at once, a window of 128
KiB sent shifted right by 8, and anything but ACK ending the connection with RST. Nothing in it waits: the driver's
deferred work runs it, as the kernel's waits and system calls come.

Pairing makes two RSA keys of 2048 bits and three certificates with mbedTLS, in the driver: the SDK's
`libmbedtls_driver`, configured by `driver_tls_config.h`, adds to the drivers' primitives RSA and its key generation,
elliptic curves, X.509 read and written, a CTR_DRBG the driver seeds from `dos64k_random()` and a TLS 1.2 client,
without the 128-bit division that drivers have no runtime for, and with its own `snprintf`, as the kernel exports none
that takes a `va_list`. A driver links it alone, its structures differing from `libmbedcrypto_driver`'s. The
certificates are named, DOS64 Root, DOS64 Host and iPhone, as libimobiledevice's are not, because mbedTLS reads no
certificate without a name, and the session's TLS reads the host's. Both keys take some 1.2 seconds under KVM.

A program pairs through `IPHETH$`, the driver's character device, which takes a command written to it and gives its
answer to the next read, as text: `LIST` gives each iPhone's UDID, state, version and name; `PAIR` makes the keys and
sends Pair, with HostID a new UUID and SystemBUID the computer's from `\DOS64\LOCKDOWN\SYSTEM.PLIST`, or a new one;
`RECORD` gives the record made, which the program writes as `\DOS64\LOCKDOWN\<UDID>.PLIST`; `UNPAIR` sends Unpair
with it. Pair carries the PairRecord without the private keys, ProtocolVersion 2 and ExtendedPairingErrors. While the
iPhone answers PairingDialogResponsePending, as it asks its user, or PasswordProtected, being locked, Pair is sent
again every two seconds, on the drivers' timer and on each LIST of the program that waits; the record keeps the keys,
the EscrowBag the answer brings and the Wi-Fi address. `IPHONE.EXE` lists, pairs and unpairs. The iPhone 16 Pro Max
paired so, its certificates named as above. Everything that reaches an iPhone's usbmux goes through one gate, as the
kernel runs deferred work while a USB transfer waits: a drain or a command that finds it held is left to its holder.

Each time a paired iPhone is plugged in, IPHETH.SYS reads its record and sends StartSession with its HostID and
SystemBUID; on EnableSessionSSL the host is a TLS 1.2 client on the same connection (`tls.c`), showing the host's
certificate and key and not checking the device's, and lockdown's messages go inside it from then on. The session is
kept open while the iPhone is plugged in. With it, the iPhone 16 Pro Max on iOS 26.3.1 tethers: it sends its frames in
CDC-NCM transfer blocks, each starting with NTH16's signature, as Linux's ipheth takes them in its NCM mode, and takes
the host's frames as they are; IPHETH.SYS reads a transfer that starts with the signature as USBNET.SYS reads a CDC-NCM
device's, and any other as a frame behind 2 bytes of padding, in receive slots of 16 KiB. An iPhone answering
InvalidHostID has forgotten the computer, and is listed so until it is paired again. The iPhone's DNS server,
172.20.10.1, answers DOS64's resolver as any other: it refused only example.com and www.example.com, whatever the
query's shape, as its own resolver refuses them, while www.google.com, github.com and apple.com resolved.

`IPHONE VALIDATE` asks whether the iPhone still trusts the record: IPHETH.SYS opens a second connection to lockdown and
sends StartSession with the record, as at each connection, closing it at the answer, so that the session open on the
first is left alone; InvalidHostID means the iPhone forgot the computer. ValidatePair is not used: iOS 26 ends the
connection that sends it, and the session on it. A connection lockdown ends is opened again, and its session with it,
three times at most until a session opens.

### D289: The kernel does 802.11 for every Wi-Fi driver; RTL8XXXU.SYS first

2026-12-21. Wi-Fi cards of today are SoftMAC devices: the chip sends and receives 802.11 frames and the host does the
rest, scanning, joining, and WPA's key exchange. DOS64 does it once, in the kernel, as Linux's mac80211 and OpenBSD's
net80211 do, and not in each driver: `net/wifi`, beside the IP stack. A Wi-Fi driver registers a device through driver
ABI 15, giving the layer what it has to do with the hardware: send an 802.11 frame, set the channel, install and remove
keys when the device encrypts itself, and tell the channels and rates it has; it hands each frame it receives to the
layer, with its signal. The layer scans, keeps the networks heard, joins one, does WPA2-Personal and WPA3-Personal, and
presents the card to the IP stack as an Ethernet interface, turning frames from 802.3 to 802.11 and back. Programs reach
it through system calls that scan, join, leave and tell the state, which NET, IPCONFIG and CONFIGURE use, whatever the
card. Every Wi-Fi driver, Intel's included, is written on that ABI and carries no 802.11 stack of its own: until the
layer exists, a driver brings its device up and receives, and waits for the layer to scan and join.

WPA needs SHA-1, HMAC, PBKDF2 and AES, and WPA3 elliptic curves, which the kernel did not have: it links mbedTLS's
primitives, configured as the drivers' are, without SIMD and with the kernel's memory, and CCMP is done in software for
a device that has no encryption of its own.

The first driver is `RTL8XXXU.SYS`, for Realtek's RTL8188CUS and RTL8192CU USB adapters, ported from OpenBSD's `rtwn`
and `urtwn`, under the ISC licence, which GPL-3.0-or-later takes with its notice kept; Linux's `rtl8xxxu` and `rtlwifi`,
GPL-2.0-only, are not used. Its firmware, linux-firmware's `rtlwifi/rtl8192cufw_*.bin`, Realtek's and redistributable
unmodified, goes in `\DOS64\FIRMWARE\rtlwifi` with its licence, and the driver chooses the file by the chip's vendor and
cut. It is brought up before the layer exists, scanning by itself, and moves onto the layer's ABI with the layer.

2026-12-21, extended. `RTL8XXXU.SYS` also takes the RTL8188EUS, TP-Link's TL-WN725N first, as `urtwn` takes both
families: one driver, not a second one, since the chips share the MAC, the descriptors and `rtwn_init()`'s order, and
differ only where OpenBSD's `RTWN_CHIP_88E` branches do. The RTL8188E is told by its USB IDs, `urtwn`'s
`URTWN_DEV_8188EU` entries in the driver's table and its `.hwids`, not by its registers, and takes those branches: its
power-on, its ROM of 512 bytes read from an EFUSE of 256 with extended headers, its firmware, linux-firmware's
`rtlwifi/rtl8188eufw.bin`, staged beside the RTL8192CU's, and its 8051's reset, its pages, interrupts and aggregation,
its MAC, baseband and RF programs from `r92creg.h`, its crystal, its transmit power by six channel groups, its signal,
and its transmit descriptor, whose MAC ID and aggregation break move. Its reports of frames sent, which only `urtwn`'s
AMRR reads, are not asked for, and any that comes is dropped from the bulk IN transfers; its interrupt endpoint is not
opened, as `urtwn` does not. Like the RTL8188C, it is not powered off when it goes, and one left running has its
8051 reset as its firmware is loaded, as OpenBSD does.

2026-12-21, extended. `RTL8XXXU.SYS` sends at 802.11n's rates through D297's growth of ABI 15, on 20 and 40 MHz.
OpenBSD's `rtwn` has no 802.11n: it declares HT capabilities but sends at legacy rates. What it lacks comes from
FreeBSD's `rtwn`, by the same authors and Andriy Voskoboinyk, under the same ISC licence: the MCS in the rate
adaptation's mask, its mode of 802.11b, g and n, the short guard interval bit, the media status command, the
transmit descriptor's 40 MHz bits and its queue by TID; Linux's drivers are still not used. The device declares rate
control, QoS, and HT capabilities of MCS 0 to 7 for each receive chain (8 to 15 too on the RTL8192CU), 40 MHz, the
short guard interval at 20 and 40 MHz and SM power save off; and A-MPDUs of 64 KiB, which the chip would hand on one
MPDU at a time, as `urtwn_rxeof()` walks them, but which no access point sends while the layer declines Block Ack.
`set_peer` sets the rate adaptation up as `rtwn_ra_init()` does, with the MCS both have of the streams the chip sends.
The RTL8188C and RTL8192C have it in their firmware: FreeBSD's media status (`JOINBSS_RPT`), then
`rtwn_r92c_ra_init()`'s `MACID_CONFIG` of the broadcast MAC ID with the basic rates and of the BSS's with every rate
both have, the short guard interval of the width used, through `rtwn_fw_cmd()`'s mailboxes, and the average signal
`rtwn_calib()` tells it every 2 seconds. The RTL8188E's firmware has none: as `urtwn` does, the driver runs net80211's
AMRR every 2 seconds from the chip's reports of frames sent, now asked for and counted, over the MCS on an HT network
and the legacy rates otherwise, from the slowest, with `rtwn_r88e_ra_init()`'s RTS and response rates and its 802.11b
mode for a network of 802.11b alone. Every network, HT or not, takes the rate adaptation, as OpenBSD's does: the
layer's fixed rate is gone with `DOS64_WIFI_DEVICE_RATE_CONTROL`. The slot, and with QoS the network's EDCA
parameters, are set as `rtwn_updateslot()` and `rtwn_updateedca()` set them, and undone as `rtwn_newstate()` leaves
RUN. QoS data frames go by their TID's queue and endpoint. `get_rate` is AMRR's rate on the RTL8188E; the RTL8192C's
firmware tells the host nothing of its choice, so it is the fastest rate the mask allows, said so in the log. On a
network's 40 MHz, which the layer gives the device only when it declared it, the chips tune as `rtwn_set_chan()`'s
40 MHz path, which OpenBSD has for the RTL8188E as for the others but never takes, the radio on the channel between
the primary and the secondary one as FreeBSD tunes it, where OpenBSD leaves an "XXX center freq!", with the
transmit power of 40 MHz. The RTL8188E's frames at AMRR's MCS carry the descriptor's 40 MHz width and side, and so
do those the RTL8188C and RTL8192C's firmware chooses the rate of, which FreeBSD's `rtwn` sends without them. An
RTL8188CUS's frames, captured from the air by a second adapter in monitor mode, went at MCS 7 on 20 MHz (65 Mbit/s)
without the bits and at MCS 7 on 40 MHz (135 Mbit/s) with them, with less than half the retries; its upload went
from 6.1 to 9.5 Mbit/s. Their descriptor asks for the short guard interval too, as the MACID configuration does;
whether the firmware takes it is not known, as the capturing adapter's driver tells no guard interval.

### D290: The 802.11 layer's scan: ABI 15's Wi-Fi device, its timing, and the Wi-Fi system calls

2026-12-21. The first part of D289's layer is scanning, and ABI 15 gives it only what scanning needs: a
`dos64_wifi_device` with its address, its channels (each a frequency, a number and a passive flag, so that 5 GHz adds
entries, not fields), its 802.11b/g rates, and `start`, `stop`, `set_channel`, `set_filter` and `transmit`; and
`dos64k_wifi_register()`, `dos64k_wifi_unregister()` and `dos64k_wifi_receive()`, which takes a frame without its FCS
with its signal in dBm and the frequency heard on. The structure starts with its `size`, so that keys and the joined
network's filter come as new members and filters, not as a new structure; `set_filter` already takes a BSSID for them.
A frame goes to `transmit` without the FCS and at a rate in 500 kbit/s, 0 leaving a basic rate to the driver: the
driver adds its descriptor and nothing else. The layer calls the device's functions from deferred work and system calls,
never from an interrupt, and they may wait, as a USB device's do; a busy flag keeps a device's steps from overlapping
and a generation number tells a step that its device went away while it waited.

A scan goes through the device's channels in its order from a 10 ms timer of the kernel's, which runs only while a
device scans: on each it tunes, sends one broadcast probe request (wildcard SSID, the device's rates, the DS Parameter
Set) and listens 120 ms; on a passive channel, 2.4 GHz's 12 to 14 for RTL8XXXU.SYS, it listens 150 ms, more than a
beacon interval, and sends the probe request only once a beacon there showed a network, or when one was heard there in
the last minute, as regulatory caution. The dwell starts once the device is tuned, so a slow USB tuning does not
shorten it. At the end the device goes back to the channel it was on with the filter it had. Between scans the device
stays on its channel taking every frame, so the beacons heard there keep the table fresh. The table keeps 64 networks a
device, one per BSSID, the oldest making room, and forgets one not heard for a minute; a frame heard beside its own
channel does not change its signal. The layer scans once as a device registers, so that the kernel log shows on real
hardware what the device hears.

Programs reach it through group 0Ch's calls from 70h, after the sockets' and packet channels':
`DOS64_SYS_WIFI_INTERFACE` (70h) describes a Wi-Fi interface, numbered apart from the network interfaces, which it
becomes only once it joins; `DOS64_SYS_WIFI_SCAN` (71h) starts a scan and returns at once; `DOS64_SYS_WIFI_SCANNING`
(72h) tells whether it goes on; `DOS64_SYS_WIFI_NETWORKS` (73h) gives the networks heard, the strongest first. Security
is a set of flags (WEP, WPA's element, RSN, PSK, SAE, 802.1X) rather than one value, as one network may take WPA2 and
WPA3 at once. Joining and leaving will come as the next numbers. The pure logic, frames, the table and the scan's steps,
lives in `net/wifi` files the host's tests compile.

RTL8XXXU.SYS's own scan went away. Its transmit path is OpenBSD's `urtwn_tx()` for frames that are not unicast data:
the 32-byte USB descriptor of the RTL8188C/8192C with its checksum, the management queue, CCK 1 Mbit/s unless told,
the chip's sequence numbers, the bulk OUT endpoint of voice and management frames, `urtwn_open_pipes()`'s first, and a
zero-length packet after a transfer that fills its last USB packet.

### D291: Joining a network: the station's steps, WPA2-Personal, CCMP in software, and the Wi-Fi interface's data

2026-12-21. The rest of D289's layer joins open and WPA2-Personal networks, at 802.11b and g's rates, and makes the
card a network interface of the stack.

A join, `DOS64_SYS_WIFI_JOIN` (0C74h), takes a name, an optional access point and a passphrase, which the system call
turns into the PMK at once, PBKDF2-HMAC-SHA1 of 4096 rounds, or takes as the PSK when it is 64 hexadecimal digits, and
wipes: the passphrase is never kept nor logged, only its length. The network is the strongest access point of the name
in the table; one not heard in the last minute is scanned for first, as the state `SEARCHING`. The layer tunes its
channel, sets the device's new filter, `DOS64_WIFI_FILTER_BSSID`, and hands the rest to the station, `net/wifi/sta.c`,
which touches no device: open system authentication, then the association request with the SSID, the network's rates
the device has, basic bits kept, and the station's RSN element, each sent up to 3 times 200 ms apart; then, for
WPA2-Personal, the 4-way handshake, for which it waits 10 seconds after the association. A network whose basic rates
or membership selectors the device does not have, 802.11n's only, is refused before anything is sent, and so are WEP,
WPA's own element, TKIP, 802.1X, WPA3 without PSK, and networks that require protected management frames, as
`DOS64_WIFI_FAIL_UNSUPPORTED`. A WPA2/WPA3 transition network is joined with PSK. The access point's deauthentication
or disassociation ends the connection with its reason; so does silence: after 10 beacon intervals, at least a second,
without a frame of the access point, a probe request goes to it, and after 20, at least two seconds, it is lost.
`DOS64_SYS_WIFI_LEAVE` (0C75h) deauthenticates, and `DOS64_SYS_WIFI_STATE` (0C76h) gives the state, why it failed,
the access point's status or reason code, the network, the rate and the counters; failures are numbered so that NET
can say "wrong passphrase" apart from "network not found" or "refused". While joining or joined, a scan is refused, as
it would take the device off its channel.

WPA2-Personal is IEEE 802.11-2020's 12.7: the PTK by PRF-384, key descriptor version 2's HMAC-SHA1-128 MICs and AES key
wrap, message 2 carrying the station's RSN element, message 3's RSN element compared byte for byte with the one the
network beacons, and refused with reason 17 when it differs, its GTK KDE unwrapped, message 4 sent before the keys are
installed. Replay counters only grow; a retransmitted message 3 is answered without installing its keys again, nor
resetting their packet numbers, as KRACK taught; the group key handshake installs new group keys. A deauthentication
after message 2, or the handshake's timeout after it, is `DOS64_WIFI_FAIL_WRONG_PASSPHRASE`: the access point drops a
message 2 whose MIC it cannot check, and says nothing more. The kernel log has each step, each EAPOL message's replay
counter and whether its MIC was right, and the keys installed, never key material.

CCMP is the layer's, in software, on mbedTLS's AES-CCM, for every device; ABI 15 grows, not being released, with
`set_key` and `delete_key` for a device that encrypts itself, which take a `dos64_wifi_key` and then see protected
frames with their CCMP header and without their MIC, the layer still checking packet numbers per key and TID. A key a
device refuses is done in software. `RTL8XXXU.SYS` installs no key: its CAM stays empty, so that the chip passes
protected frames as they are, as it does for OpenBSD's TKIP and WEP, which net80211 does in software; putting CCMP in
its CAM is a task of its own.

mbedTLS is in the kernel as D289 decided: `dos64_wifi_mbedtls`, a static library of mbedTLS's own sources for SHA-1,
md, PBKDF2, AES, CCM, the cipher layer and NIST's key wrap, configured by `net/wifi/mbedtls/config.h` without vector
code, AES's tables computed at run time, and memory from the kernel's heap. `net/wifi/mbedtls/include` gives it the
few C library headers it includes, as the kernel is built without them. Only `net/wifi/crypto.c` includes mbedTLS: the
rest of the layer calls its five functions, and the host's tests build it with the host's whole mbedTLS.

Data frames are a station's: To DS to the access point, with LLC/SNAP, RFC 1042's or 802.1H's bridge tunnel for AARP
and IPX, without QoS, which the association does not ask for, and numbered by the device; those received From DS,
with or without QoS, are turned back into Ethernet frames, in place, and the others dropped, as are aggregated MSDUs.
On a network with security, only EAPOL comes in the clear. The layer sends data at the fastest rate it shares with the
network up to 24 Mbit/s, as it has no rate adaptation, and management and EAPOL frames at the device's basic rate;
802.11n's rates and rate adaptation come with a task of their own. Once connected, with its keys for a network with
security, the device is registered as a network interface, its NET.CFG name the driver's, so DHCP and the rest of the
stack run on it as on Ethernet; it is unregistered as the connection ends, and the filter takes every frame again.

The layer never calls the device while it takes a frame in: frames the station builds wait in a queue of four that
the layer's 10 ms tick sends, and the stack's frames are told to wait, `DOS64_E_NOT_READY`, while the device is busy
or a frame is taken in, the tick telling the stack when to go on. A driver's own deferred work, run while one of its
functions waits for a USB transfer, then never finds the layer half way through a frame. `RTL8XXXU.SYS` sets a joined
network's filter as OpenBSD's `rtwn_newstate()` does for a station in RUN state, the BSSID register, the media status
of an infrastructure network, data frames received and the AC queues going, and sends unicast data by the best effort
queue at the layer's rate, as `urtwn_tx_fill_desc()` does for the RTL8188E, with the chip's retries.

### D292: RTW88.SYS, the RTL8811CU and RTL8821CU, ported from Linux's rtw88 under BSD-3-Clause

2026-12-21. Realtek's RTL8811CU and RTL8821CU (USB `0bda:c811` and the other IDs of `rtw8821cu.c`), 802.11ac with one
stream at 2.4 and 5 GHz, are a different family from RTL8XXXU.SYS's: a 3081 CPU instead of an 8051, a firmware loaded
through the reserved pages and the DDMA, a 48-byte TX descriptor, tables with conditions on the board's front end
(its RFE option), cut and package. OpenBSD has no driver for them; Linux's `rtw88`, by Realtek, is "GPL-2.0 OR
BSD-3-Clause", and DOS64 takes it under BSD-3-Clause, which GPL-3.0-or-later takes with its notice kept in each file.
The driver is `RTW88.SYS` in `drivers/net/wifi/rtw88`, named after the Linux driver it comes from, as RTL8XXXU.SYS is,
so that the family's other chips can join it; for now it knows the RTL8821C only, and refuses a chip of two RF paths
and the RFE options `rtw88` has no tables for (0, 2, 4 and 6 are known).

It brings the chip up in `rtw_core_start()`'s order, in one power-on where Linux powers the chip twice: the power
sequence, the EFUSE, the firmware (linux-firmware's `rtw88/rtw8821c_fw.bin`, in `\DOS64\FIRMWARE\rtw88` with its
licence), the TX DMA's queues and pages and the H2C queue, the MAC, the baseband, AGC and RF tables walked with their
conditions, the antenna given to Wi-Fi as `rtw88`'s coexistence does for a board without Bluetooth, and a 20 MHz
channel. It sends no H2C command: scanning needs none. The transmit power of each rate is the EFUSE's base for its
channel group, with OFDM's difference, without the power by rate and the regulatory limits, which only lower it or
raise the lower rates. It registers with the 802.11 layer (D290) with both bands' channels: 2.4 GHz's, 12 to 14
passive, and 5 GHz's of 20 MHz, 36 to 48 active, the radar channels 52 to 144 and 149 to 165 passive. Its pure
logic, the EFUSE, the firmware's header, the power sequences, the tables' conditions, the power, the queues, receiving
and the descriptors, lives in files the host's tests compile.

ABI 15 gives a device one list of rates, of 802.11b and g, which the layer puts in every probe request: at 5 GHz they
still list CCK's, which a network there does not take. A list of rates for each band would be ABI 15's to add; the
driver sends the probe requests themselves at OFDM's 6 Mbit/s at 5 GHz.

It joins networks through D291's layer as `rtw88` makes port 0 a station. `DOS64_WIFI_FILTER_BSSID` writes what
`rtw_ops_bss_info_changed()` and `rtw_vif_port_config()` leave once associated, at once, before the authentication, as
the layer sets the filter only once: the BSSID register, the network type of an infrastructure network linked, the
beacons' control of a station (the TSF following the access point), the receive configuration without `AAP` and with
`CBSSID_DATA` and `CBSSID_BCN`, the management and data filters taking every subtype and the control filter
`rtw8821c_mac_init()`'s, and the EDCA parameters of a network without QoS, mac80211's defaults through
`__rtw_conf_tx()`, in every access category. `DOS64_WIFI_FILTER_ALL` gives the scan's filter back, without link nor
BSSID. A data frame goes as `rtw_tx_data_pkt_info_update()` describes one with a fixed rate: by the queue of its TID
(0, best effort, for the layer's frames without QoS), the rate the layer gives (the band's lowest for 0) with
`USE_RATE` and without falling back, MAC ID 0, the rate table of 802.11b and g at 2.4 GHz and g's at 5 GHz, and the
chip's sequence numbers from the counter of the management frames, as the layer leaves numbering to the device; the
chip retries until acknowledged. Without the firmware's rate adaptation, which needs its RA and media status H2C
commands, the rate stays the layer's; 802.11n and ac's rates come with it, below.

CCMP stays in the layer's software: the driver has no `set_key`. At start-up the security engine is turned off and the
CAM's 32 entries cleared, `rtw_sec_clear_cam()` for each, neither `rtw_sec_enable_sec_engine()`'s bit in `REG_CR` nor
its bits in `RTW_SEC_CONFIG` set, and the descriptor's security type is 0: the chip then sends the frames the layer
encrypted as they are, and passes protected frames up with their CCMP header and MIC, their descriptor saying `SWDEC`.
A frame whose descriptor says its ICV is wrong is handed on, as `rtw88` hands it to mac80211, rather than dropped:
with no key the chip cannot check one, and the layer checks the MIC. Software CCMP needs nothing of the chip, so the
CAM is left for a task of its own, as for `RTL8XXXU.SYS`. The log shows the port's registers as set, the first data
frames sent with their descriptor, queue, rate and USB result, and the first ones received with their descriptor's
security flags.

802.11n and ac's rates, the same day (D297, D304). `RTW88.SYS` declares rate control, QoS, the HT capabilities
`rtw_init_ht_cap()` gives the RTL8821C (MCS 0 to 7, short GI at 20 and 40 MHz, 40 MHz, RX STBC of one stream, no LDPC
nor TX STBC, A-MPDUs of 64 KiB 2 microseconds apart; SM power save off, as mac80211 sends it; A-MSDUs of 3839 bytes,
the layer's, rather than rtw88's 7935), the VHT capabilities of `rtw_init_vht_cap()` without beamformee (VHT-MCS 0 to 9
of one stream, short GI at 80 MHz, RX STBC, +HTC-VHT, A-MPDUs of 1 MiB), and 40 and 80 MHz channels, as the
firmware's report of the hardware allows them. Once its transfers run, the firmware is told of the chip as
`rtw_core_start()` does, by H2C packets through the H2C queue: general information (its TX buffer) and PHY information
(RFE option, one path, cut). `set_peer` does `rtw_sta_add()` and what `rtw_ops_bss_info_changed()` and
`rtw_ops_conf_tx()` do once associated: the channel's width tuned as `rtw8821c_set_channel()` tunes it (the primary's
place, `REG_RXSB`, `REG_ADCCLK`, `REG_DATA_SC`, `BIT_RFMOD`, RF 18's width, the RX DFIR, the power of every rate of one
stream at that width, from the centre channel's group), the AID in port 0's register, each access category's EDCA
parameters, the network's WMM ones with the slot of its capabilities, then `rtw_update_sta_info()`'s RA for MAC ID 0
(the legacy rates both have, the MCS or VHT-MCS of one stream, the band's masks, the rate table, the width, its short
GI) sent as `H2C_CMD_RA_INFO` through the HMEBOX mailboxes, and `H2C_CMD_MEDIA_STATUS_RPT` connected; with NULL, media
status disconnected and the channel back to 20 MHz. rtw88 sets neither protection nor preamble registers, and nor does
the driver: they are logged. A data frame to the access point given no rate goes as `rtw_tx_data_pkt_info_update()`
sends a station's, at the RA: its rate table and MAC ID, the highest rate both have to start from, neither `USE_RATE`
nor `DISDATAFB`, the width; by the queue of its TID, its CCMP in the CAM as before; if the firmware was not told,
frames go at the layer's rate as before. The firmware's C2H reports come in the bulk IN transfers, as
`rtw_usb_rx_handler()` passes them on; its RA reports (`C2H_RA_RPT`) give the rate, short GI and width, in kbit/s as
`cfg80211_calculate_bitrate()` reckons them, which `get_rate` tells; before the first, `get_rate` tells the highest the
RA starts from, and logs that it does. The log has the capabilities declared, each H2C command and packet with its
words, the width's registers, the EDCA registers, the RA's mask, table and width, each new rate the reports tell (the
first 32, then one in a hundred), and the rate, width and kind of the first data frames sent and received.
Aggregation, which the layer's declined Block Ack sessions leave out, is a task of its own.

### D293: IWX.SYS, Intel's AX200 and AX210, ported from OpenBSD's iwx, the layer's listener and a station

2026-12-21. Intel's Wi-Fi 6 cards (M25) get `IWX.SYS`, in `drivers/net/wifi/iwx`, ported from OpenBSD's `iwx(4)`
(`if_iwx.c` 1.230, `if_iwxreg.h` 1.75), under the ISC licence, with the BSD licence of the Intel iwlwifi modules it was
written from; GPL-3.0-or-later takes both with their notices kept. Linux's iwlwifi is not read, so that the driver has
one source. It takes the discrete AX200 (8086:2723) and AX210 (8086:2725); the AX201 and AX211, built into Intel's
chipsets, need their SoC's settings and are left for later. `if_iwxreg.h` is kept whole as `iwxreg.h`, its structures
being the firmware's API; the logic that touches no device, the microcode file's TLVs, the platform NVM, the NVM's
channels, the commands and the notifications, is in files the host's tests compile.

The microcode is linux-firmware's, of the API iwx loads, 77: `iwlwifi-cc-a0-77.ucode` for the AX200, and
`iwlwifi-ty-a0-gf-a0-77.ucode` with `iwlwifi-ty-a0-gf-a0.pnvm` for the AX210, chosen by the chip's MAC type, 42h, or by
the subsystems iwx lists; an AX210 of the So MAC takes `iwlwifi-so-a0-gf-a0-77.ucode` and `iwlwifi-so-a0-gf-a0.pnvm`,
bundled since 2026-12-21. Only the AX210 of the Ty MAC has been tried: the AX200 and the So MAC's AX210 follow iwx's
code for them with no card to try them on. They go in `\DOS64\FIRMWARE\iwlwifi` with Intel's licence. The device loads
its microcode itself from the context information, and is brought up as iwx does: power-up, microcode, ALIVE, platform
NVM, INIT_COMPLETE, NVM, then `iwx_init_hw()`'s commands, once, rather than iwx's two runs at attach and at start.

Intel's firmware scans by itself, a command whose results come as frames and a notification at the end; D290's layer
scans by tuning the device, sending probe requests and listening, and has no call for a device that scans. IWX.SYS fits
the layer instead of changing ABI 15: it makes the device a listener, as iwx does in monitor mode, with one PHY context
on the channel, a MAC context of the listener type taking every frame (without the FCS iwx asks for), its binding, the
monitor's station and its queue, by which the layer's probe requests go at 1 Mbit/s at 2.4 GHz and 6 Mbit/s at 5 GHz.
Tuning modifies the PHY context; changing band, when the firmware asks for its PHY context to be added again then (its
BINDING_CDB_SUPPORT, as `iwx_phy_ctxt_update()` tests), takes the binding away, adds the PHY context again on the new
band and binds it again, on the 5 GHz LMAC when the firmware has one for each band. The channels are the NVM's, then the
regulatory domain's once the firmware is told the world's ("ZZ"), at 2.4 GHz and 5 GHz, passive where the firmware
allows no active scan or radar must be watched for; 6 GHz is left out, its channel numbers being those of 2.4 GHz to the
layer. The layer's model would need, for the firmware's own scan, a `scan` call that the device completes by itself, and
for 6 GHz, a band in each channel.

The interrupt only takes the device's causes, from MSI-X's registers or CSR_INT's (the ICT table is not used), and
defers the rest; a command waits for its answer by reading the receive ring itself, and a 20 ms timer reads it should no
interrupt come.

Station mode, the same day. D291's layer joins by tuning the channel and calling `set_filter` with the BSSID; IWX.SYS
answers as iwx changes state, without a change to ABI 15. The listener goes as `iwx_deauth()` takes it away (the
monitor's station flushed, its queue removed with SCD_QUEUE_CONFIG's third version, the station, binding, MAC and PHY
contexts removed), and `iwx_auth()` makes the device a station of the network: a PHY context on the channel, a MAC
context of the BSS_STA type with the BSSID, the ack rates and the EDCA parameters, its binding, the access point's
station, 0, a link station of its address, the queue of the management TID on queue 1 for it, and a session protection
of nine beacon intervals that keeps the firmware on the channel while the layer authenticates and associates. The
layer's authentication, association, EAPOL and data frames all go on that queue, which iwx gives the frames that are not
QoS ones: the layer's station is a non-HT one without WMM, its association request offering neither. They are
acknowledged and retried by the firmware. `set_filter(DOS64_WIFI_FILTER_ALL)` takes the station away as `iwx_run_stop()`
and `iwx_deauth()` do, after the frames queued, such as the layer's deauthentication, are given 200 ms to go, and brings
the listener back.

What net80211's node gives iwx of the access point, the layer does not pass: the driver reads it from the frames it
receives, as they go by. Every beacon and probe response heard, while scanning too, is kept for its BSSID (its interval,
DTIM, capabilities, ERP protection, rates, timestamp and the device's time of its reception), 64 access points at most,
the oldest replaced; the joined one's go on being read. When the access point's association response with status 0 goes
by, its AID and rates are taken, and `iwx_run()` is done from deferred work, or before the next frame sent, whichever
comes first, not from the receive ring's reading, where commands cannot be waited for: the station modified, the MAC
context associated with the AID, the beacon interval and the next DTIM in the device's time and in the TSF, the smart
FIFO full on, MCAST_FILTER passing every group frame, power saving off with its keep-alive period, and TLC_MNG_CONFIG
for a non-HT node with the access point's rates. The beacons stay passed up once associated, where iwx stops them, since
the layer counts them to tell a lost access point. iwx's ack rates count the rates in its own table, where MIMO rates
come between the OFDM ones; IWX.SYS counts them in the 11b and 11a sets' order, as TLC_MNG_CONFIG does. The default EDCA
parameters are IEEE 802.11-2020's, as net80211 sets them without WMM.

Data frames to the access point go without a rate, at the firmware's rate scaling, as iwx sends them; should
TLC_MNG_CONFIG not be taken, they go at the rate the layer gives. Management and group frames go at the rate given, the
lowest basic one by default; EAPOL frames at high priority, as iwx sends them while the keys are agreed. CCMP stays the
layer's (D291): IWX.SYS has no `set_key`, every TX command has ENCRYPT_DIS, as iwx's frames that net80211 encrypts, and
the Protected bit and the CCMP header go as the layer set them; with no key in the firmware, protected frames received
come up as they were, the RX_MPDU status not decrypted, and are not dropped for it (`iwx_rx_hwdecrypt()` drops only
those the firmware should have decrypted with a key it has). The firmware's CCMP, with ADD_STA_KEY, would save the CPU's
AES; it waits for the software's to be proven on this card. The kernel log tells each step: the access point as heard,
each context and its answer, the session protection's notifications, the association with its AID and timing, the rate
scaling's, the TX status and tries of the first frames, and the RX_MPDU status of the first data frames.

### D294: NET's Wi-Fi commands: NET SCAN's dialog, NET JOIN and NET LEAVE

2026-12-21. Wi-Fi is NET's, as Windows' `netsh wlan` and DOS's network commands keep the network in one program: `NET
SCAN` scans and lists the networks in a lib/tui dialog to join one, `NET JOIN` joins one by its name and `NET LEAVE`
leaves it, over D290's and D291's system calls. The list has one line per network name, the strongest access point of
the name, as the layer joins the strongest itself; hidden networks are lines of their own, not joined, as the layer
probes for no name. A network whose security the layer does not do (WEP, WPA, WPA3 alone, 802.1X) is refused before the
join, with its security in words. The passphrase is asked for in a dialog field that shows a `*` for each character
(lib/tui's `secret` fields), or at the console without echo, or read from the first line of a file with `/KEY:` for
batch files and tests, never from the command line, so that it stays out of the shell's history; it is wiped once
`DOS64_SYS_WIFI_JOIN` has it. A join is followed through phases made from the layer's states and the network
interface's address, as IPCONFIG reads it: 30 seconds to connect, then 15 for DHCP. The join, `wifi_join_begin()` and
`wifi_join_step()`, is apart from the dialog and the console so that NET.CFG's networks can use it. `NET SCAN` prints a
table instead when its output is not the console, or with `/LIST`. `NET JOIN`'s exit codes tell why it did not join:
2 for the network, 3 for the passphrase, 4 for its security, 5 for no address.

### D295: WPA3-Personal: SAE, protected management frames, and the choice of the AKM

2026-12-21. D291's layer joins WPA3-Personal networks: SAE (IEEE 802.11-2020 12.4) as authentication algorithm 3, then
the 4-way handshake of AKM 00-0F-AC:8, and protected management frames (12.6), which WPA3 requires.

SAE is `net/wifi/sae.c`, for group 19, NIST's P-256, alone, the group WPA3-Personal requires and every access point
offers; another group's refusal, status 77, ends the join as refused. Its arithmetic is mbedTLS's bignums and
elliptic curves, the kernel's build of mbedTLS growing by bignum, bignum_core, ecp and ecp_curves with P-256 and its
NIST reduction alone, SHA-256 and CMAC, configured as before, with `MBEDTLS_HAVE_ASM`'s general register
multiplications and `MBEDTLS_NO_UDBL_DIVISION`, as the kernel has no 128-bit division of the compiler's run time. Like
`crypto.c`, `sae.c` is the only other file of the layer that includes mbedTLS; it reaches the points' coordinates,
which mbedTLS 3 makes private, with `MBEDTLS_ALLOW_PRIVATE_ACCESS`, as hostap does. Its functions take and give
scalars and points as bytes, as the frames carry them, so that the station, `sta.c`, holds no mbedTLS type.

The password element is hash-to-element's (12.4.4.2.3, the simplified SWU method, without a password identifier)
when the network's RSN Extension element has SAE-H2E, or its basic rates the hash-to-element-only selector, 123; the
commit then has status 126, and the station's association request and EAPOL-Key message 2 carry an RSN Extension
element of SAE-H2E. Otherwise it is hunting and pecking's (12.4.4.2.2), which many access points still use, with
status 0. Where the standard asks for constant time, the layer does as far as mbedTLS lets it: hunting and pecking
always does its 40 rounds, keeps the first point found with masks, and blinds its quadratic residue test with a random
square and a known residue or non-residue; hash-to-element selects with mbedTLS's constant-time assignment; powers are
mbedTLS's constant-time exponentiation, and scalar multiplications mbedTLS's, with randomised coordinates. The
password element is reckoned as the join starts, when the access point's address is known, in the layer's tick: the
passphrase is kept by the system call until then, beside PSK's PMK, and wiped. Rand and mask are random of [2, r),
from the kernel's random bytes. The access point's commit is checked (scalar of (1, r), element on the curve, not a
reflection of the station's own), the shared secret's x gives the KCK and PMK by KDF-512 and the PMKID; the confirm,
send-confirm 1 and up, is HMAC-SHA256 of both commits. An anti-clogging token, status 76, is sent back with the same
commit, after the group, or in its container element for hash-to-element. Commits and confirms are sent up to 5 times,
500 ms apart, as an access point reckons as long as the station; a confirm never answered is a wrong passphrase, as
the access point drops a confirm it cannot check. The state stays `DOS64_WIFI_STATE_AUTHENTICATING` through SAE.

AKM 8's handshake uses key descriptor version 0, whose MIC is AES-128-CMAC and whose key data is wrapped with AES's key
wrap (Table 12-11), and the PTK of KDF-SHA256-384 (12.7.1.7.2); message 1's PMKID KDE is compared with SAE's, and
logged. PSK-SHA256, AKM 6, the same KDF with version 3, is joined too, so that a WPA2 network that requires protected
management frames is.

The AKM is SAE whenever the network offers it and a passphrase is given, so a WPA2/WPA3 transition network is joined
with WPA3; else PSK-SHA256, else PSK. A way to force WPA2 on a transition network is not needed yet. The PMK of PSK is
still made by the system call when the passphrase is one PSK takes; SAE takes 1 to 64 characters, which the system call
now accepts, and NET too for a network of WPA3 alone, keeping WPA2's 8 to 63 elsewhere. `dos64_wifi_state`'s security
is RSN and SAE for a connection of SAE. Enterprise, WEP, WPA and TKIP stay unsupported.

Management frames are protected when the network's RSN element has MFPC and its group management cipher is BIP-CMAC-128,
named or by default: the station's RSN element then has MFPC, MFPR when the network's has it, and names BIP-CMAC-128
after a PMKID count of 0 when the network names it. A network requiring protection with another group management cipher
is refused. Message 3's IGTK KDE is installed, and the group key handshake's. Once the pairwise key is in, the
station's deauthentication and SA Query frames go protected by CCMP with the pairwise key, CCMP's nonce with its
Management flag and its AAD with the frame's subtype; the access point's protected unicast management frames are
decrypted and checked against their own replay counter; group addressed deauthentications and disassociations need a
right BIP-CMAC-128 MMIE of an IGTK installed and a new IPN (`net/wifi/pmf.c`). An unprotected unicast
deauthentication or disassociation is not obeyed: the station asks the access point with an SA Query, protected, 5
times 201 ms apart, and ends the connection with the frame's reason only when it is not answered, as when the access
point lost its state; the access point's SA Query requests are answered. An association refused with status 30, the
access point checking an old association, is tried again a second later. A WPA2 network with MFPC now has its
management frames protected too.

The drivers need nothing new: RTL8XXXU.SYS, RTW88.SYS and IWX.SYS have no `set_key`, send what the layer builds, the
protected management frames' CCMP header within the body as for data, and hand protected frames up as they came. The
kernel log tells each step: the commits and confirms sent and received, their status, group and method, the token,
the confirm verified, the PMKID, the handshake's key descriptor version and MIC, the IGTK, the protected management
frames counted and the SA Queries; never the passphrase nor key material. The unit tests check SAE against IEEE
802.11-2020 Annex J.10's vectors for group 19, hunting and pecking's commit, KCK, PMK and PMKID and hash-to-element's
password element, as hostap's tests give them; AES-CMAC against RFC 4493's; BIP on Annex J's broadcast
deauthentication against a MIC reckoned with mbedTLS; and a whole SAE and AKM 8 join against a test access point, with
SA Query both ways and BIP.

An access point that still has the station's last association, one left without a deauthentication as when the
computer is reset, ends it as the station authenticates again: tried on a real router, it sent a disassociation
protected with the old keys, then answered the association request with a deauthentication of reason 9, the station not
authenticated, the new authentication gone with the old association. Before the association completes, a
deauthentication or disassociation of reason 6, 7 or 9 starts the authentication again, once, as a station coming back
does; SAE's password element is kept for it until the station is connected, and wiped then, so that the passphrase is
still not kept.

### D296: NET.CFG's Wi-Fi networks, joined by the 802.11 layer itself

2026-12-21. NET.CFG keeps the Wi-Fi networks to join, and the kernel's 802.11 layer joins them itself, not a program, so
that a USB adapter plugged in long after AUTOEXEC.BAT joins too, as one there at start-up does.

The syntax follows NET.CFG's sections: a `Wi-Fi` section, at the left margin, with one indented line per network,
`Network "name" Passphrase "passphrase"`, without Passphrase for an open network, and an optional `Bind driver [#n]` as
Protocol TCPIP's. A card joins the networks of the section whose Bind names it, by its driver and which of that driver's
Wi-Fi cards it is, or else those of the first section without Bind; up to four sections and 16 networks. Names and
passphrases go between double quotes, a quote within doubled, as BASIC and CSV write them: an SSID is 0 to 32 bytes of
any value and a passphrase may have blanks, quotes and semicolons. Bytes of 80h and up are kept as they are; control
characters cannot be written, so a name or passphrase with one cannot be saved, which NET and CONFIGURE say. A `;`
within quotes no longer starts a comment, for every section. One without blank, quote or `;` may be written bare. The
passphrase is kept as typed, in the clear, as Novell's NET.CFG kept passwords: storing the PSK instead would not do for
WPA3, whose SAE needs the password itself, and would not protect the network any better, as the PSK joins it as well.
HELP says plainly that NET.CFG then holds it and is to be kept as a password; the kernel's log gives only its length,
and the texts NET and CONFIGURE read and write are wiped once used.

The syntax is `lib/wificfg` (D154: the kernel, NET and CONFIGURE share it): `line.c`, freestanding, reads and writes a
line and finds a line's comment, quotes and all, and the kernel's `netcfg.c` reads NET.CFG's lines with it; `edit.c`,
which NET and CONFIGURE compile, lists, saves, forgets and orders the networks in NET.CFG's text, every other line kept
as it was, as CONFIGURE's own edits keep them. `NET JOIN /SAVE` saves a network once joined, in the section the card
joins, a new section without Bind at the end when there is none, on the line of the network of the name when there is
one; `NET SCAN`'s dialog asks "Join name again when DOS64 starts?" after a join that connected, unless NET.CFG has it
already with that passphrase; `NET FORGET name` takes it out of every section, and a section left with nothing but blank
lines goes. NET writes NET.$$$ beside NET.CFG and renames it, so that a failure leaves NET.CFG as it was. CONFIGURE's
Network category gains a Wi-Fi networks page, with a Wi-Fi card's driver chosen: the networks of the section for every
card, listed in their order, added with a passphrase field that shows stars, removed, moved up and down; its summary
shows a passphrase as stars. RTL8XXXU, RTW88 and IWX join the network drivers CONFIGURE knows, so that a Wi-Fi card gets
its Protocol TCPIP section when another card's address is fixed.

The layer reads NET.CFG again as each Wi-Fi device registers (`netif_read_config()`, without logging its errors a second
time), so that a network saved since DOS64 started is joined when an adapter is plugged in, and keeps the networks of
the device's section until the device goes. When a scan ends with the device idle, its first scan as it is added
included, a round starts: the first network of the list, in NET.CFG's order, that the scan heard, through the same path
as `DOS64_SYS_WIFI_JOIN`, whose strongest access point of the name is joined. The file's order, not the strongest
network, decides, as the user's preference does in Windows and in wpa_supplicant's priorities: a home network is
preferred to a stronger neighbour's that happens to be saved too. A join that fails, for a wrong passphrase, a network
that does not answer or refuses, is logged with why, and the next network heard is tried; each is tried once a round,
and a round that joins none ends, without retrying: another scan, as NET SCAN's, or the device added again starts the
next. A connection of a saved network that ends, lost or ended by the access point, starts a scan, and a round. A
program's join or leave, `NET JOIN`, `NET SCAN`'s or `NET LEAVE`, stops the layer joining by itself until the device is
added again or DOS64 restarts, and wipes the networks it kept, so that `NET LEAVE` of a network joined by itself is not
undone at once. The log has each step: how many networks NET.CFG saves for the device, "joining "name", NET.CFG's
network 2 of 3", "joined "name", from NET.CFG", "not joined (wrong passphrase): NET.CFG's next network heard is tried",
"none of NET.CFG's networks was heard", "the connection ended: scanning to join NET.CFG's networks again", and "a
program left the network: NET.CFG's networks are not joined again until the device is added again". Which networks a
card joins, and which it tries next from a table of networks heard, are `net/wifi/autojoin.c`, which touches no device,
so the host's tests check them from a NET.CFG text.

### D297: 802.11n on a joined network: ABI 15 grown, QoS data, HT capabilities, and IWX.SYS at HT rates

2026-12-21. The layer joins 802.11n networks with the device's HT capabilities, on 20 MHz, with QoS, and leaves the
rate to the device's rate adaptation; `IWX.SYS` is the first driver to do it, its firmware's rate scaling sending at
802.11n's rates.

ABI 15 grows rather than becoming 16. `dos64_wifi_device` has a `size`, which the kernel already read so that the
structure could grow, and no driver of it was released: the new members go after the kernel's `name` and `index`, so
that a driver built before them keeps its layout, and the kernel takes a structure that reaches `index` and reads each
new member only when `size` takes it in, as 0 otherwise. A driver built after them on a kernel before them is taken
too, its new members unread: it joins at legacy rates, as before. No new kernel function is exported, which is what an
ABI number tells a driver it can call. The members: `flags`, `DOS64_WIFI_DEVICE_RATE_CONTROL` for a device that
chooses the data frames' rate itself, whose `transmit` then gets 0 for them, and `DOS64_WIFI_DEVICE_QOS` for one that
sends QoS data frames; `ht`, a `dos64_wifi_ht` as the HT Capabilities element carries them (capability information,
A-MPDU parameters, Supported MCS Set), with QoS, as an HT station is a QoS one; `set_peer`, which the layer calls once
associated, before the handshake's frames go, and with NULL as the connection ends, with a `dos64_wifi_peer`: the
access point's address, AID, capabilities, beacon interval and DTIM period, channel, the legacy rates both have with
their basic bits, whether the connection is HT and QoS, the access point's HT capabilities and HT Operation body (its
protection, and whether it allows 40 MHz, kept but not used), and WMM's EDCA parameters by access category; and
`get_rate`, which gives the rate the device last told, in kbit/s with its MCS and guard interval, without waiting, for
`DOS64_SYS_WIFI_STATE`. `dos64_wifi_state` grows too, by its size: `rate_kbps`, exact for 802.11n's rates that the
500 kbit/s unit cannot hold, the `mcs`, and `link` flags (HT, QoS, short GI, 40 MHz, the device's rate); `rate` stays,
255 past 127.5 Mbit/s.

The layer reads the HT Capabilities, HT Operation, TIM and WMM Parameter elements of beacons into its table. A device
with QoS joins a network with WMM with QoS: WMM's Information element in the association request, QoS Info 0 as the
station never sleeps, and QoS data frames of TID 0, numbered by the layer with a counter of their own, as a QoS data
frame's number is its TID's; mapping priorities to TIDs and access categories is not needed until something sends
other than best effort. One with HT capabilities too joins an 802.11n network, one with HT Capabilities and HT
Operation elements, with its HT Capabilities element, the 40 MHz bits taken out, and takes the HT membership selector
that would otherwise refuse the network. CCMP already masked QoS Control but for the TID in the AAD and put the TID in
the nonce; a QoS frame's AAD and nonce are now checked against mbedTLS's CCM with them built by the test as the
standard says. An HT station receives A-MSDUs, so the layer takes them apart, each subframe's MSDU delivered or taken
by the handshakes; frames up to 3885 bytes, an A-MSDU of 3839 with its headers and CCMP's, are taken. A-MPDUs need a
Block Ack session and their frames reordered by sequence number, which no driver does for the layer yet: an ADDBA
request is answered, declined with status 37, never left unanswered, protected once management frames are, and a DELBA
only logged. The layer passes the rate it chose to `transmit` for a device without rate control, as before.

`RTL8XXXU.SYS` and `RTW88.SYS` declare none of it and join as before. `IWX.SYS` declares rate control and QoS, and HT
when the NVM's SKU enables 802.11n, as `iwx_setup_ht_rates()`: short GI at 20 MHz, SM power save off, RX STBC of one
stream, TX STBC with two sending antennas, A-MPDUs of 64 KiB with 4 microseconds between MPDUs, MCS 0 to 7, and 8 to
15 when MIMO is not disabled and two antennas receive. Its `set_peer` takes the access point's HT and QoS into the
driver's view of the network, as net80211's node gives them to iwx, and does `iwx_run()`'s steps they shape: the PHY
context's receive chains, two for MIMO, by RLC_CONFIG on firmware that has it; ADD_STA of an HT node, MIMO2, the
largest A-MPDU and its density; the MAC context with the network's EDCA parameters, IWX_MAC_QOS_FLG_UPDATE_EDCA, TGN
and the HT protection of non-member and mixed protection; the smart FIFO's SISO or MIMO2 watermark; and TLC_MNG_CONFIG
of an HT node on 20 MHz, the MCS both have of each number of streams, short GI when both have it, STBC when the access
point receives it, 3839-byte MPDUs. When the association response was not yet seen by the driver, or its contexts are
busy, the steps wait for `iwx_run()`, its deferred work or the next frame sent. QoS data frames go on the one queue of
the management TID, as iwx sends those that are not aggregated: per-TID queues come with aggregation. The firmware's
TLC notifications are read as `iwx_rs_update()` reads them, both rate_n_flags versions, into kbit/s by MCS, and are
`get_rate`; each change is logged, the first 32 and then one in a hundred. The kernel log tells, for the hardware's
test: the device's HT capabilities and flags as it registers, the network's HT capabilities, HT operation and EDCA
parameters and why 802.11n or QoS is or is not used, the HT Capabilities sent, what `set_peer` was told and its
answer, each command with its flags and bitmaps, the rate changes, and the A-MSDUs and declined Block Ack sessions
beside the counters.

2026-12-21, extended. The station joins on a network's 40 MHz when the device takes it, as D304's channel width says
(the device's `wide.widths`, the peer's `wide.width` and `wide.center`; `DOS64_WIFI_PEER_40MHZ` keeps telling that the
network allows 40 MHz): when the access point operates a 40 MHz channel for its stations (a secondary channel above
or below and any width in its HT Operation), takes 40 MHz and is not 40 MHz intolerant, as 20/40 MHz coexistence asks
at 2.4 GHz, and the secondary channel, 4 channels away, is one of 2.4 GHz's, 1 to 13. A device that does not declare
40 MHz, `IWX.SYS` so far, joins on 20 MHz as before. An access point that later goes back to 20 MHz, as coexistence
may make it, is not followed: the station stays as it joined until it joins again.

### D298: CCMP in the device: data frames by the device, management frames by the layer

2026-12-21. D291's `set_key` lets a device that encrypts and decrypts itself do the CCMP of a key. Realtek's chips, the
first to take keys, encrypt and decrypt data frames in their CAM, and nothing tells whether they do the same for
protected management frames (D295's): Linux's `rtw88` leaves those to mac80211's software (`SW_MGMT_TX`) and tells each
frame received as decrypted or not, which `dos64k_wifi_receive()` cannot. The contract is narrowed rather than ABI 15
grown: a device with a key encrypts the protected data frames it sends and decrypts the data frames it receives, drops
those whose MIC is wrong and those of the key it did not decrypt; management frames stay the layer's, which protects
the station's robust ones and checks the access point's with CCMP itself, keys in the device or not, the device sending
and handing them on as they are. One the device decrypted all the same, which the layer could not tell from one it did
not, it drops. Should a chip be found to decrypt management frames, a flag of `dos64k_wifi_receive()`'s for frames
decrypted would be ABI 15's to add.

The layer's side is `net/wifi/keys.c`, out of `wifi.c` so that the host's tests run it against a device of their own:
at each tick, after the queued frames are sent, the station's keys not offered yet go to `set_key`, the pairwise key
first; one taken is the device's from then on, one refused the layer's, so that a device may take the pairwise key and
not a group key. A new group key, of the group key handshake, replaces the device's of its ID with another `set_key`;
as the connection ends, every key ID goes to `delete_key`. A new pairwise key the device does not have yet holds the
stack's frames back until the tick gives it to the device: built before, they would be encrypted by the layer, and by
the device again with its old key. The log tells each key installed or refused, by its ID, never its bytes.

`RTL8XXXU.SYS` takes CCMP keys as OpenBSD's `urtwn_set_key()` has `rtwn_set_key()` put them, on the RTL8188C, RTL8192C
and RTL8188E alike, whose CAM and `SECCFG` are the same: a group key in the CAM entry of its key ID, 0 to 3, with an
address of zeros, the pairwise key in entry 4 with the access point's, each word through `CAMWRITE` and `CAMCMD`, the
key first and `CTL0` last, which makes the entry valid, `CAMCMD`'s polling bit waited for after each; `SECCFG` stays as
`rtwn_init()` sets it, encryption and decryption with the default keys, and the CAM cleared at start-up, so that the
chip passes protected frames as they came until a key is in. A protected data frame to the access point, the pairwise
key in the CAM, goes with the descriptor's `CIPHER` of AES, by the best effort queue even as an EAPOL frame without a
rate, as `urtwn` sends every data frame. A frame received is told decrypted as `urtwn_rx_frame()` tells it, a
protected data frame of a key in the CAM with its Extended IV, those whose ICV the chip found wrong being dropped, and
goes to the layer without the MIC's 8 bytes the chip leaves; a unicast one of another key ID is dropped, so that a
group key cannot pass for the pairwise key. Management frames are not the chip's: the descriptor's bit 27, which
OpenBSD names `DECRYPTED` and does not read, is logged with the first frames decrypted and passed encrypted, for
real hardware to tell.

`RTW88.SYS` takes them as `rtw88`'s `rtw_ops_set_key()` does with the default key search `rtw_sec_enable_sec_engine()`
chooses: a group key in the entry of its key ID, 0 to 3, with the broadcast address, the pairwise key in the first free
entry from 4, or the one it has, with the access point's, each of the entry's eight words written from the last by
`rtw_sec_write_cam()`'s `RTW_SEC_WRITE_REG` and `RTW_SEC_CMD_REG`, whose polling bit is waited for. D292's security
engine stays off at start-up, its CAM cleared, and goes on with the first key, `REG_CR`'s bit and `RTW_SEC_CONFIG`'s
as `rtw_sec_enable_sec_engine()` sets them, and off again as the last is taken out. A protected data frame to the
access point, the pairwise key in the CAM, has the descriptor's security type of CCMP, 3, as
`rtw_tx_pkt_info_update_sec()` sets it; management frames go without, as mac80211 encrypts them in software for
`rtw88` (`IEEE80211_KEY_FLAG_SW_MGMT_TX`). A frame received is the chip's by its descriptor, as `rtw_rx_query_rx_desc()`
reads it: a protected data frame of a key in the CAM that came decrypted, a cipher and no `SWDEC`, goes to the layer
without the MIC's 8 bytes the receive configuration's `APP_MIC` keeps; one with `SWDEC` or a wrong ICV is dropped, and
so is a unicast one of another key ID. A protected management frame with `SWDEC` goes to the layer as it came; one the
chip decrypted, which the layer could not tell, is dropped and logged.

### D299: USB Attached SCSI is a transport of the mass storage driver, with streams on xHCI

2026-12-21. UAS (T10's UAS-2, the USB-IF's UASP) is not a driver of its own but a third transport in the kernel's mass
storage driver, beside Bulk-Only and Control/Bulk/Interrupt: the SCSI layer of `drivers/usb/storage.c` (INQUIRY, TEST
UNIT READY, READ CAPACITY (10) and (16), MODE SENSE, READ and WRITE (10) and (16), SYNCHRONIZE CACHE, units as block
devices, media changes) is shared, and `drivers/usb/uas.c` only carries a command. What they share is in
`drivers/usb/msc.h`; the information units, the pipe lookup, the tags and the quirks list, which touch no device, are
in `drivers/usb/uas_iu.c`, which the host's tests compile (D154). `lib/usb` parses any alternate setting of an
interface now, with each endpoint's pipe usage descriptor and its SuperSpeed companion's MaxStreams.

The driver looks at every alternate setting of a mass storage interface and prefers one with protocol 62h and its four
pipes, as Linux and Windows do, over Bulk-Only's 50h, which such disks have in setting 0. UAS starts by configuring
the four pipes, selecting the setting with SET_INTERFACE, and asking REPORT LUNS for the units; when any of that
fails, the device is put back in its Bulk-Only setting and driven through Bulk-Only, and an interface with UAS alone
is left without a driver. Devices whose UAS is known not to work are listed by vendor and product in
`uas_iu.c`, as Linux's `unusual_uas.h` lists them, and get Bulk-Only; the list is empty until such a device is seen.

Commands still go one at a time (D071), each with a tag handed out in turn from a small set, so that a command given up
on leaves its tag unused for as long as possible:

- **USB 3:** UAS needs streams there. The xHCI driver gives a bulk endpoint streams when a driver asks for them in
  `usb_endpoint.streams`: as many as the endpoint, the controller (MaxPSASize) and 16 allow, each stream a ring of its
  own named by a linear stream context array, and `usb_streams()` says how many it got; a controller without them
  leaves UAS unstarted. The tag is the stream. Since the device chooses when the status and data of a stream move,
  the status transfer, the data transfer and the command IU are queued together by `usb_transfers()`, a new
  operation of the host controllers that only xHCI has: it queues transfers on different endpoints at once and waits
  until the first, the status, ends, cancelling what has not ended with it (Stop Endpoint and Set TR Dequeue Pointer
  with the stream). An endpoint configured again, as in another alternate setting, is now dropped and added in one
  Configure Endpoint command.
- **USB 2:** there are no streams, on EHCI or on an xHCI port of USB 2. The command IU goes out, then the status pipe
  is read: a read ready or write ready IU of the tag moves the data, and the sense IU (or a response IU, when the
  command IU was refused) ends the command. This needs only the controllers' plain transfers.

A sense IU carries the sense data, which goes to the SCSI layer as Bulk-Only's REQUEST SENSE would. A command that
times out is aborted with ABORT TASK, then LOGICAL UNIT RESET when the device does not do that, then the pipes' halts
are cleared, and it fails as a timeout. QEMU's `usb-uas` tests UAS on `qemu-xhci` with streams and on EHCI without,
with FAT and exFAT on two units each, unplugged and plugged in (`tests/lemu/m27-usb`); the fallback to Bulk-Only, the
task management and the quirks list wait for a real UAS enclosure. Several commands under way at once, which UAS
allows and the tags already make room for, would need the block layer to give more than one request at a time.

### D300: Two images, each live and installer: an exFAT USB stick and an ISO9660 DVD, with a start-up menu

2026-12-21. Supersedes D063, and D213's images. The build makes two images, and nothing else: `dos64-usb.img`, an MBR
disk with an 8 MiB EFI System partition for the loader and an exFAT partition, to be written to a USB stick, and
`dos64-dvd.iso`, ISO9660 with Joliet and Rock Ridge names and an El Torito EFI boot image, to be written to a DVD. The
default target makes both, through `images`, after `packages`; `dos64.img`, `dos64-exfat.img`, the floppy, the CD
and the two USB images of D213 are gone, and with the floppy its loader and kernel stripped of their debugging
information. The DVD is named for the medium the user writes it to, beside the stick's image: with the SDK it is
about 640 MB, and grows with each package, past what a CD holds.

Both hold the same: every package installed with its records, as `mkpkg install` makes the tree
(`<build>/stage-live`), so that DOS64 runs from them ready to use; the repository, the packages with their index,
SETUP.INI and their signatures, in `\PACKAGES`, which SETUP installs from and PKG offers; and a CONFIG.SYS and an
AUTOEXEC.BAT of their own (`apps/setup/media`), which mkimage adds to the root with `--add`, now repeatable and taking
files as well as directories. mkimage sizes a disk itself when no `--size` is given: its files on 32 KiB clusters,
the largest FAT16 and exFAT take at these sizes, with a quarter more and at least 128 MiB free for the user, which
takes the place of the sizes the modules asked for (`dos64_require_disk_size`).

The CONFIG.SYS's menu chooses what they do: `Start live demonstration`, the default, and `Start installation`, with
MENUDEFAULT's ten seconds: long enough to read two lines and press a key, short enough for a computer left to start by
itself. AUTOEXEC.BAT runs SETUP for INSTALL, and for LIVE says "Type
SETUP to install DOS64 on this computer". The menu already had what this needs (MENUITEM, MENUDEFAULT's count down,
blocks); the kernel now also logs when a menu shows, its items and its default with the time, `the [MENU] menu shows 2
items, choosing LIVE in 10 s`, so that a test reading the serial port knows that the menu waits, and presses Enter or
waits for the default.

A DVD cannot be written, and the live system must still work: its CONFIG.SYS loads RAMDRIVE.SYS with 32 MB in its
[COMMON] block, and AUTOEXEC.BAT finds the RAM drive by its label, RAMDRIVE, with `%@LABEL[]` over the letters D: to
Z:, as its letter follows the computer's disks, and points TEMP and TMP at it. Pipes, compilers and the other
programs that make temporary files work, clang included; files the user keeps go on another drive; writing on C:
fails as on any disc, with the program's own message. The USB stick is written as a hard disk, and needs none of
this: the drive the AUTOEXEC.BAT shared by both looks for is not there.

SETUP never installs on the disk it runs from: not its partition, not its free space, not the whole disk, so that a
stick larger than its image keeps its image as it was written. That disk is shown in the list of disks, not offered,
and SETUP asks for a disk only when there are several others; with none, it says so and ends.

The first start of the DOS64 SETUP installs runs CONFIGURE. SETUP adds `IF EXIST C:\1STBOOT CONFIGURE` at the end of
AUTOEXEC.BAT, making it when there is none, and makes `\1STBOOT`, a line saying what it is. CONFIGURE, when the file
is there, takes that line out of AUTOEXEC.BAT's text as it reads it, so that the changes it lists never show it, and
when it is left, whether it wrote the user's changes or not, deletes `\1STBOOT` and writes AUTOEXEC.BAT without the
line, every other line kept: cancelled, the user has seen what DOS64 asks for and chose to leave it, and is not to be
asked again at every start; CONFIGURE is one command away. The line goes last, so that the shell, which reads
AUTOEXEC.BAT by its position in the file, finds the file ended when CONFIGURE has shortened it. When CONFIGURE cannot
open its screen it does nothing, and runs again at the next start. The edit is `config_remove_first_boot()`, unit
tested; SETUP's side, `install_first_boot()`, is tested on FAT16, FAT32 and exFAT volumes.

Started from AUTOEXEC.BAT, CONFIGURE was hidden behind the start-up logo of D271: the text-mode user interface asks
whether a key waits and sleeps, which COMMAND.COM's checks for Ctrl+C between a batch file's lines do too, so that
cannot take the logo away. A program writing the screen's cells itself, through `dos64_video_write_cells()`, now does,
as one that sets a mode or maps the screen does.

The tests boot the USB image: tests/lemu's `run-vm.sh` starts `dos64-usb.img` for every variant that started
`dos64.img`, or the disk `DISK_IMAGE` names, and `dos64-dvd.iso`, or `DVD_IMAGE`, for those that started the CD; the
floppy variant is gone, and `install-usb`, `install-dvd` and `installed` install DOS64 with SETUP on a blank disk and
start it. A test that puts files on the disk from the host, with mtools, which reads FAT and not exFAT, makes a FAT
disk at test time with `tests/lemu/vms/make-disk.sh`, mkimage from the installed tree without the menu, as the shell
suite's image and M19's speed tests do; M5 makes its FAT12 floppy, with the loader and kernel stripped, itself.

**2026-12-23: the scenarios clean up after themselves.** `build/<preset>/lemu`, where `run-vm.sh` keeps its variants'
logs and UEFI variables and every scenario makes its disks, had grown to 8.5 GB, as nothing ever deleted a disk: M4's
partition tables, M5's file systems, M19's disks of each controller, the USB sticks, NVMe namespaces, blank disks and
the writable copies steps make by hand. `tests/lemu/vms/clean.sh <names>` deletes named files and folders there (names
relative to the folder, patterns allowed), keeping a folder's `*.log`; `clean.sh --all` empties it. Once a scenario
has passed, its last step (a `Cleaning up` section in its README) deletes the disks it made, and the scripts that run a
scenario by themselves (the shell suite's and RBASIC suite's `check.sh`, M19's, M27's and M29's) call it when every
check passes. The logs stay, as they explain a failure and QEMU writes them anew on each run, so they do not grow; after
a failure nothing is deleted, so that the disks can be examined. Disks a step names without a folder are made in
`build/<preset>/lemu`, so `clean.sh` reaches them. It never deletes a file a running program holds open, as found in
`/proc`, so a VM still running keeps its disks. Inputs no script can make again, such as the tester's installed DR DOS
disks and M13's downloaded packages, are not named.

### D301: USB mass storage quirks come from Linux's lists, with DOS64's own quirks

2026-12-21. USB disks, flash drives, card readers and enclosures that do not follow the mass storage specifications
are many, and Linux has listed them for twenty years: `drivers/usb/storage/unusual_devs.h` for Bulk-Only and
Control/Bulk(/Interrupt), and `unusual_uas.h` for UAS. DOS64 takes the lists rather than starting its own, which was
empty (D299). Both are GPL-2.0-or-later, so they are imported unmodified in `third_party/linux-usb-storage` and become
part of the kernel. The header that defines their quirk flags in Linux, `include/linux/usb_usual.h`, is GPL-2.0-only,
which GPL-3.0-or-later cannot take: it was not imported, copied or read, and neither was Linux's driver code.

- **The quirks are DOS64's own.** The lists name each quirk (`US_FL_IGNORE_UAS`, `US_FL_FIX_CAPACITY`...);
  `tools/usb/mkquirks.py` reads those names as plain names and maps each to one of DOS64's quirks, `USB_QUIRK_*` in
  `drivers/usb/quirks.h`, whose meanings and handling were written from the SCSI (SPC, SBC, MMC) and USB mass storage
  specifications, the names, and what the lists' own comments say of their devices. A name it does not know is
  counted and reported, and its entry kept with the quirks it does know; the unit tests fail when an entry in the
  table has such a name, so that an update gives each new name a meaning.
- **Generated when the kernel is built.** The generator follows the lists' preprocessor lines (#if, #ifdef, #else,
  #define, #include, with `defined()` and `IS_ENABLED()`), taking Linux's configuration to have UAS and none of its
  vendor-specific drivers, and stops at anything else. Updating the lists is replacing the two files. Each entry
  becomes vendor, product, bcdDevice range, subclass and transport (or the interface's own), whether it is from the
  UAS list, and the quirks. Entries that need a vendor-specific initialisation (Huawei and other modems' mode
  switches, SCM's eUSCSI bridges), subclass or transport are left out and counted, as there is no subdriver for them
  to fake; `USUAL_DEV`'s class entries are left out, as the driver takes those by class. From Linux commit
  `a3e4404bbb72`: 349 entries, 263 kept (24 of them UAS's), 86 left out for their initialisation, 18 class entries;
  every name in a kept entry is known.
- **Lookup.** Through Bulk-Only or CB/CBI, the first entry covering the device's vendor, product and bcdDevice, in the
  lists' order, with the UAS list's after the other as Linux includes it; through UAS, the first of the UAS list's.
  UAS is set aside for the device's Bulk-Only setting when either says `NO_UAS`. A forced transport also takes an
  interface whose class is its vendor's own.
- **What the driver does** (`drivers/usb/storage.c`): `NO_UAS` Bulk-Only instead of UAS; `IGNORE` not driven;
  `SINGLE_LUN` no GET MAX LUN or REPORT LUNS, and `NO_REPORT_LUNS` no REPORT LUNS on UAS: unit 0 alone;
  `CAPACITY_COUNT` one block less than READ CAPACITY says, `CAPACITY_ODD` one less when the count is odd;
  `NO_CAPACITY_16` never READ CAPACITY (16), `CAPACITY_16` it first; `NO_MODE_SENSE` no MODE SENSE for write
  protection; `MAX_64`, `MAX_240`, `MAX_PAGE` transfers of at most 64 or 240 blocks or 4 KiB; `SLOW` a millisecond
  before each command; `FIRST_READ` a READ (10) of block 0 when media arrives, its result dropped; `NO_INQUIRY` no
  INQUIRY, a removable disk; `CBW_32` the wrapper sent as 32 bytes; `ANY_TAG` the status wrapper's tag not checked;
  `SYNC_WRITES` SYNCHRONIZE CACHE after each write; `SENSE_AFTER_SYNC` REQUEST SENSE after each SYNCHRONIZE CACHE.
  Commands that programs send through the block layer's SCSI pass-through: `NO_LOCK` PREVENT ALLOW MEDIUM REMOVAL
  answered as done; `NO_ATA_PASS`, `NO_REPORT_OPCODES`, `NO_WRITE_SAME`, `NO_DISC_INFO` ATA PASS-THROUGH (12) and
  (16), REPORT SUPPORTED OPERATION CODES, WRITE SAME (10) and (16), READ DISC INFORMATION refused as invalid
  operation codes without reaching the device; `NO_FUA` a write's FUA cleared and SYNCHRONIZE CACHE after it.
- **Quirks that need nothing.** DOS64 already behaves as they ask: `NO_RESIDUE` (the residue is never used),
  `WRITE_CACHE` (every flush sends SYNCHRONIZE CACHE), `SENSE_ANY` and `SENSE_18` (18 bytes of sense are asked),
  `CAPACITY_OK` (there is no capacity guess to turn off), `OVERRIDE` (a note that the entry's subclass and transport
  are needed). They have bits so that the log names them.
- **Log.** A device with quirks gets `xhci0:1: vvvv:pppp quirks: NAME, NAME`, by its port, one whose UAS is set
  aside `UAS set aside for Bulk-Only: a quirk says it does not work`, and one with UAS alone that it is used anyway.

A user's own quirks for a device, as Linux's `usb-storage.quirks=`, need a setting with its CONFIGURE page and HELP
topic, and are a task of M27. QEMU's `usb-storage` (46F4:0001) and `usb-uas` (46F4:0003) have fixed IDs, in none of
the lists, so they were tried by rewriting two entries of the running kernel's table to their IDs before plugging
them in: the `usb-uas` disk, given the Apricorn entry's `NO_UAS`, logged that UAS was used anyway, having no Bulk-Only
setting, and still read, wrote and compared a file; the `usb-storage` disk, given `SINGLE_LUN`, `SLOW`, `ANY_TAG`,
`NO_RESIDUE`, `NO_MODE_SENSE`, `FIRST_READ`, `SYNC_WRITES` and `MAX_64`, logged them and copied, compared and
checked a 4 MiB file, and with `CAPACITY_COUNT` showed one sector less, its partition then running past the end. A
real device of the lists is still to be seen.

### D302: The SDK's API in `<dos64.h>`, and the IOCTL functions in `<ioctl.h>`

2026-12-21. DOS's compilers had the DOS calls in `<dos.h>`; the SDK has DOS64's in `<dos64.h>`, at the top of the
sysroot's `include` directory: what was `<dos64/dos64.h>`, the syscall instruction's inline functions, a typed function
for each system call, and the helpers for names and paths, moved whole (`sdk/libdos64/include/dos64.h`). It includes
`<dos64/syscalls.h>` and `<ioctl.h>`. `<dos64/dos64.h>` stays, only including `<dos64.h>`, so that programs written
for it, and the parts of DOS64 not moved yet, still build. `<dos.h>` keeps the DOS compilers' own functions (D221),
`<dos64/stdio.h>`, `<dos64/stdlib.h>` and `<dos64/pipe.h>` their extensions to the C library, and `<dos64/tls.h>` its
TLS client.

The IOCTL functions' numbers, `DOS64_IOCTL_*`, with what they give and take (the device information's
`DOS64_DEVICE_*` bits, `DOS64_DISK_FIRST`, the identities, the floppy data rates and the structures, from
`dos64_extent` to `dos64_scsi_request`), leave the system calls' numbers for `kernel/include/ioctl.h`, which the SDK
installs as `<ioctl.h>`; `DOS64_SYS_IOCTL` stays in `<dos64/syscalls.h>`. The kernel and the drivers use them too, so
the header is the kernel's, as `syscalls.h` is, and Apache-2.0 WITH LLVM-exception as it is (D027). `syscalls.h`
includes it, so that what includes only `syscalls.h` (the kernel, the C library's operating system layer, drivers) gets
them as before. `dos64/syscalls.inc` for NASM is made from both headers, in one file as before (D265).

DOS64's programs, the ports and their patches (libc++'s included), the VDM, the SDK's tests and samples, and the
manuals now include `<dos64.h>`. NET, IPCONFIG, CONFIGURE, the Wi-Fi test, USB's drivers and LLVM libc's operating
system layer were being changed by other work as this was done, and keep `<dos64/dos64.h>` until they are next
changed; so do clang's and LLVM's patches and overlay, which are also the host's toolchain's sources, so that a change
to them builds the toolchain again for every build that shares it. The SDK Reference names each IOCTL function, which
`sdk_reference_tests` checks against `<ioctl.h>`.

### D303: The samples in `\DEV\SAMPLES`, each in its directory, built beside its sources

2026-12-21. The SDK's samples were built in `\SAMPLES` at the root of the drive, and their sources, renamed, in
`\DEV\SAMPLES`. Each sample now has a directory of its own, in `sdk/samples` as in `\DEV\SAMPLES`, which holds its
sources, the `CMakeLists.txt` that builds it alone on a host, and on DOS64 the program, built: `\DEV\SAMPLES\HELLO`
holds `HELLO.C`, `CMakeLists.txt` and `HELLO.EXE`. `\SAMPLES` is gone; the SDK package, whose path is `\DEV`, holds
them.

`sdk/samples` has the files that build them all: a `CMakeLists.txt` for a host, which adds each sample's directory,
and a `MAKEFILE` and a `build.ninja` for DOS64, which build each program beside its sources, the objects ninja makes
in `BUILD`. The build makes the samples as a user of the SDK makes them all, one external project of
`sdk/samples`, and `sdk/cmake/StageSamples.cmake` stages the tree with what it built in `\DEV\SAMPLES`, putting the
names that fit 8.3 in capitals (`HELLO\HELLO.C`) and keeping long ones (`CMakeLists.txt`). It does so with or without
the on-target LLVM, which `\DEV`'s other contents need; `StageDev.cmake` leaves `\DEV\SAMPLES` to it.

### D304: Wider channels and 802.11ac: ABI 15 grown again, the device tuning the network's width itself

2026-12-21. D297 joined 802.11n networks on 20 MHz alone. The layer now joins them on 40 MHz, and 802.11ac networks
with VHT capabilities on 80 MHz, for a device that tunes a wider channel itself: `RTW88.SYS` on the RTL8811CU and
RTL8821CU, whose firmware's rate adaptation then sends at 802.11ac's rates, up to 433.3 Mbit/s on one stream.

ABI 15 grows as for D297, by structures of their own at the ends of `dos64_wifi_device` and `dos64_wifi_peer`, read
only when the `size` takes them in, so that a driver of D297's keeps its 20 MHz and HT alone, and another growth, such
as 6 GHz's and 802.11ax's, can follow them. `dos64_wifi_device` ends with `wide`, a `dos64_wifi_wide`: `widths`, the
40 and 80 MHz channels the device tunes itself, and `vht`, its VHT capabilities as the VHT Capabilities element carries
them (`dos64_wifi_vht`). `dos64_wifi_peer` ends with `wide`, a `dos64_wifi_peer_wide`: the width the station uses, in
MHz, the channel at its centre, and with `DOS64_WIFI_WIDE_VHT`, the access point's VHT capabilities and VHT Operation
body. `dos64_wifi_rate` names a reserved byte `nss` and gains `DOS64_WIFI_RATE_80MHZ` and `DOS64_WIFI_RATE_VHT`, its
`mcs` then a VHT-MCS; `dos64_wifi_state`'s `link` gains `DOS64_WIFI_LINK_VHT` and `DOS64_WIFI_LINK_80MHZ`.

The device tunes the width, not the layer, because the channel's width is the driver's register settings while the
layer's `set_channel` names a primary channel: a 40 or 80 MHz channel is told once, with the connection, as mac80211
tells a driver its channel definition. The layer reads the VHT Capabilities and VHT Operation elements of beacons, and
chooses as it joins: 40 MHz when the device has it and the HT Operation has a secondary channel, above or below, any
width allowed, with 40 MHz in the access point's HT capabilities, centred two channels towards the secondary; 802.11ac
when the device has HT, 80 MHz and VHT capabilities, the network VHT capabilities, at 5 GHz; 80 MHz when the VHT
Operation is of 80 MHz or more and the primary channel is in the 80 MHz of its first segment, whose centre is that
segment's, or 8 channels from it towards the primary in 160 MHz's old signalling. A VHT station is sent 80 MHz frames,
so where its width is not the network's 80 MHz, the station joins with HT alone. The association request carries the
HT capabilities with their 40 MHz bits when the station uses 40 MHz or more, and the VHT Capabilities element after
them, with MPDUs of 3895 bytes at most, which the layer's buffers, grown to 3891 bytes without the FCS, take. The VHT
membership selector is taken when joining with VHT. Each choice is logged, with the network's VHT capabilities and
operation and the VHT Capabilities sent; `set_peer`'s line tells the width, centre and VHT given.

### D305: The regulatory country, and channels told apart by their frequency

2026-12-21. Wi-Fi cards may use the channels their country allows, and 6 GHz's numbers repeat 2.4 GHz's: the 802.11
layer is told the country, and keys every channel by its frequency.

The country is `CONFIG.SYS`'s `COUNTRY`, the kernel NLS's, which a program may change once NLSFUNC runs:
`nls_named_country()` gives the code `COUNTRY=` named, or 0 when it named none, the United States' formats being then
only a default and not a place. `net/wifi/band.c` turns it into ISO 3166's two letters by a table of COUNTRY.SYS's
codes and a few more of the telephone's, "00", the world's, for none and for codes of no one country (003 Latin
America, 061 International English, 785 Arabic). No Wi-Fi setting of its own is added: the country is the computer's,
and a second setting would only disagree with it.

ABI 15 grows by `set_country(context, "ES")`, a function rather than a field the device reads as it registers,
because a firmware must be told, a command that waits, both as the device is added and when NLSFUNC changes the
country, and because the device's answer, new channels, follows: `set_country` may change `channels` and
`channel_count` before it returns, and the layer reads them again. A device whose firmware keeps the rules says so,
`DOS64_WIFI_DEVICE_REGULATORY`, and its channels are taken as they are; the layer cuts the others' to their country's:
ETSI's (EN 300 328, EN 301 893, and 6 GHz's 5945 to 6425 MHz of decision 2021/1067) for the European Economic Area,
Switzerland and the United Kingdom, the FCC's (15.247, 15.407, 6 GHz whole) for the United States, and elsewhere the
world's, which send first only on 2.4 GHz's channels 1 to 11. Radar channels are passive; a channel the device marks
passive stays so. The layer tells each device its country before it tunes it as it registers, and again before a
program's scan when the country changed.

`dos64_wifi_channel` keeps its frequency, number and flags: the band is the frequency's (2.4 GHz below 4900 MHz, 5 GHz
below 5925 MHz, 6 GHz from it, where channel n is at 5950 + 5n MHz and channel 2 at 5935 MHz), so no field is added
and RTL8XXXU.SYS and RTW88.SYS register as before. The layer keys channels by frequency everywhere: the scan and its
passive channels, the networks heard (`wifi_bss` gains `mhz`), the station, a frame's channel as the device gives its
frequency, and the DS Parameter Set's or HT Operation's channel number read in the band the frame was heard in (at 6
GHz, which has neither, the HE Operation's primary channel). Flags `DOS64_WIFI_CHANNEL_NO_40MHZ`, `_NO_80MHZ` and
`_NO_160MHZ` tell the widths a channel allows, a device without them allowing every width. `dos64_wifi_network`
already had `mhz`; `dos64_wifi_interface` gives the `country` in a reserved word. The kernel log tells the country,
whether the device took it, and the channels by band, passive, and 6 GHz's preferred scanning ones.

### D306: 6 GHz, 160 MHz and 802.11ax: the layer's, ABI 15 grown, and IWX.SYS

2026-12-21. The AX210 joins 6 GHz networks at 802.11ax's rates, on their channel's width up to 160 MHz, and 5 GHz ones
at 802.11ac's, and 802.11ax's, on 80 MHz; the layer does 6 GHz's discovery, its rules and HE's elements, on D304's wider
channels, and IWX.SYS tells the firmware.

**Discovery.** 6 GHz access points are found three ways (IEEE 802.11ax-2021 26.17.2.3). The Reduced Neighbor Report
element of 2.4 and 5 GHz beacons and probe responses (9.4.2.170) names them, by operating class and channel, with a
BSSID, Short SSID and BSS parameters of TBTT Information fields of every defined length: each 6 GHz one goes in the
table as *reported*, of the reporter's name when said to be the same SSID or when its Short SSID, the SSID's CRC-32, is
the reporter's, its channel then probed. The scan goes through 6 GHz's channels after 5 GHz's: every one passive but
the 15 preferred scanning channels (5, 21 ... 229), on which a broadcast probe request goes as at 5 GHz; on another a
probe request goes only once a beacon, a FILS Discovery frame (IEEE 802.11-2020 9.6.7.36, taken as a beacon heard,
its access point reported) or a neighbour report showed an access point there, and then to that access point, for its
name. Probe requests at 5 and 6 GHz name no CCK rate, and at 6 GHz carry the device's HE Capabilities and HE 6 GHz Band
Capabilities and no DS Parameter Set. A passive dwell is 150 ms, past the 100 ms of a beacon interval; a scan of the
AX210's 110 channels takes about 16 seconds, so NET and WIFITEST wait 30. A reported access point is joined only once
heard: the join scans for it first. `dos64_wifi_network` gives `he` and `DOS64_WIFI_NETWORK_REPORTED`.

**Joining at 6 GHz.** Only WPA3-Personal: SAE of hash-to-element alone, never hunting and pecking, and the network
requiring protected management frames (12.13.2); OWE, the other mode 6 GHz allows, is not done, so open networks there
are refused, and so is a device without 802.11ax, as 6 GHz takes HE stations alone. When a network's name has an
access point at 6 GHz heard at -82 dBm or better, of a security 6 GHz allows, and a passphrase SAE takes was given, it
is joined before stronger 2.4 and 5 GHz ones, as 6 GHz is the faster and the quieter band. At 6 GHz the station sends
no HT Capabilities, there being no HT there; it is QoS's, WMM's, as an HE station is.

**802.11ax.** `dos64_wifi_device` grows, after D304's `wide` and D305's `set_country`, by `he`, a `dos64_wifi_he`, with
`DOS64_WIFI_DEVICE_HE`: the HE MAC and PHY capabilities as the HE Capabilities element carries them (9.4.2.248), the
HE-MCS maps of each width and the HE 6 GHz Band Capabilities (9.4.2.263); no PPE thresholds, a device needing packet
extension saying so by the PHY's nominal packet padding. The layer reads the HE Capabilities and HE Operation elements
(Element ID Extension 35 and 36, 9.4.2.249 with its 6 GHz Operation Information) into its table, and joins with the
device's HE Capabilities, and at 6 GHz its HE 6 GHz Band Capabilities, after the RSN Extension and before WMM's vendor
element, without the widths past the channel the station uses, as an access point sends a station as wide as it says it
takes; at 2.4 GHz HE goes with HT, at 5 GHz with VHT, as an HE station is a VHT one there (26.1). The membership
selector of HE, 122, is taken when the station joins with HE.

**Widths.** D304's width and centre are kept, and extended: `DOS64_WIFI_WIDTH_160` for a device that tunes 160 MHz
channels, and `wide.width` 160 at 6 GHz. At 6 GHz the station uses the 6 GHz Operation Information's 20, 40, 80 or 160
MHz (80+80 as its primary 80), up to the device's HE PHY capabilities and `wide.widths`, the access point's HE PHY
capabilities, and the channel's `DOS64_WIFI_CHANNEL_NO_*` flags; its centre is reckoned from the primary channel by 6
GHz's layout from channel 1. Elsewhere D304's choice stands, narrowed to what the channel's flags allow. A 20 MHz-only
HE station is allowed at 6 GHz, but the user's router is of 160 MHz and the AX210 takes it. `wide.center` stays a
channel number; `dos64_wifi_peer` grows after `wide` by `he`, a `dos64_wifi_peer_he`, whose `mhz`, the primary
channel's frequency, tells the band of `channel` and `wide.center`, as 6 GHz's numbers are 2.4 GHz's too, with
`center_mhz`, the centre's frequency, and with `DOS64_WIFI_PEER_HE` the access point's HE capabilities and the HE
Operation's body. `dos64_wifi_rate` gains `DOS64_WIFI_RATE_HE` (0x10) and `DOS64_WIFI_RATE_160MHZ` (0x20), and names
D304's last reserved byte `gi`, an HE rate's guard interval, `nss` being D304's; `dos64_wifi_state` grows by `nss`,
`gi` and `width`, with `DOS64_WIFI_LINK_HE` (0x80). IPCONFIG, NET and WIFITEST show the band, the HE rate ("286.8
Mbit/s, HE-MCS 11, 2 streams, 0.8 us GI") and the width.

**IWX.SYS.** OpenBSD's iwx has 802.11ac and 160 MHz, which are followed: its VHT capabilities, of
`iwx_setup_vht_rates()`, without 160 MHz, which the layer does not use at 5 GHz and an access point would then send,
and TLC_MNG_CONFIG of a VHT node as `iwx_rs_init_v4()` makes it; `wide.widths` of 40, 80, and 160 where a channel allows
it. It has no 6 GHz (net80211 cannot tell its channel numbers) and no 802.11ax, which are written from the firmware's
API that `iwxreg.h` has and the standard:

- The NVM's and MCC_UPDATE's channel profiles go on past 5 GHz with `iwx_nvm_channels_uhb[]`'s 59 channels of 6 GHz,
  each with the widths its flags allow; MCC_UPDATE is sent with the country, as `iwx_send_update_mcc_cmd()` sends "ZZ",
  of source `IWX_MCC_SOURCE_MCC_API` where the firmware takes a source (the world's "00" sent as "ZZ"), the answer's
  status, country, source and channels logged.
- The PHY context takes a frequency, width and centre: the band `IWX_PHY_BAND_6` in the ultra high band's channel
  information, the width and the control channel position as `iwx_get_vht_ctrl_pos()` reckons them, on the 5 GHz LMAC
  as 5 GHz's; changing between 5 and 6 GHz adds it again, as between 2.4 and 5.
- The device's HE capabilities, which iwx does not have, are made of what the NVM's SKU (`sku_cap_11ax_enable`), the
  antennas and the channels tell: 40 MHz at 2.4 GHz, 40 and 80 MHz at 5 and 6 GHz, 160 MHz when a channel allows it;
  LDPC, 1x HE-LTF with 0.8 us, RX STBC, TX STBC with two antennas; 16 us of nominal packet padding; HE-MCS 0 to 11 of
  one or two streams; at 6 GHz the A-MPDU parameters of 802.11n, 3895-byte MPDUs, SM power save off. The HT capabilities
  gain 40 MHz and its short guard interval, as `iwx_attach()` sets them.
- Once the layer tells of the access point, the PHY context is modified to the channel's width, ADD_STA has its
  FAT_EN width and MIMO2 by the access point's HE-MCS map, the MAC context TGN for an HE node too, and TLC_MNG_CONFIG
  mode `IWX_TLC_MNG_MODE_HE`, the HE-MCS both have of each number of streams in `ht_rates` up to 80 MHz and at 160 MHz,
  as `iwx_rs_init_v4()` puts VHT's, LDPC and STBC when both take them, 3895-byte MPDUs, and the width.
- Rates are read from rate_n_flags of both versions: HE's MCS, streams, width, and guard interval and HE-LTF by HE type.

2026-12-21, extended. STA_HE_CTXT_CMD, the HE station context of the firmware's API, which OpenBSD's iwx does not
define, is taken from Linux's iwlwifi firmware API headers alone, `fw/api/datapath.h` (its ID, 7 of the data path group)
and `fw/api/mac.h` (`iwl_he_sta_context_cmd_v1` and `_v2`, and the context's flags), by Intel, "GPL-2.0 OR
BSD-3-Clause", taken under BSD-3-Clause with Intel's notice in `drivers/net/wifi/iwx/iwlapi.h`; iwlwifi's driver is not
read. The AX200's and AX210's microcode of API 77 take its version 2. It goes after ADD_STA and before TLC_MNG_CONFIG,
of an HE node: the access point's BSS color, or color disabled, the HE Operation's default PE duration and TXOP duration
RTS threshold, the packet extension its HE PHY capabilities' nominal packet padding asks for (16 us for every width and
number of streams when it gives PPE thresholds, which the layer does not keep), no +HTC, fragmentation, multiple BSSID
nor random access, multi-TID aggregation not supported, and the network's EDCA parameters for the trigger-based queues
with the MU EDCA flag clear, as the layer does not read the MU EDCA Parameter Set element. Every field is logged. The
firmware's own scan (`iwx_umac_scan()`) is not needed: the layer's listening scan hears 6 GHz once MCC_UPDATE opened its
channels. Whether the firmware takes the host's country with `IWX_MCC_SOURCE_MCC_API`, rather than keeping "ZZ"'s, the
log tells: it says when the domain answered is not the country asked.

The kernel log of one run tells: the country and its source, MCC_UPDATE's answer and the channels by band; the neighbour
reports' 6 GHz access points; each 6 GHz dwell, passive or preferred; the join (SAE commit of status 126, protected
management frames required), the HE capabilities both sides have and the width chosen; the PHY context, ADD_STA,
STA_HE_CTXT_CMD and TLC_MNG_CONFIG with their HE fields; and every rate change with its HE-MCS, streams, guard interval
and width.

### D307: TCP for fast links: scaled windows, delayed and selective acknowledgements, and what comes early kept

2026-12-21. D130's TCP had 16 KiB to send from and 16 KiB to receive into, no options but the MSS, an ACK for every
segment, and dropped what came after a gap. On Ethernet in a virtual machine none of it showed: 212 Mbit/s down and
97 up. Over Wi-Fi, where a round trip takes 10 ms, a 16 MB download through `RTL8XXXU.SYS` ran at 6.5 Mbit/s while the
air carried frames at 135: the sending host's `TCP_INFO` told it had waited on DOS64's window, 14,924 bytes, for 14.36
of 14.44 seconds. The stack now does what a window of that kind of link needs:

- **Window scale (RFC 7323):** each way a connection has 256 KiB (`NET_TCP_BUFFER`), and offers a scale of 2 in its
  SYN, so that its window says all of it; it answers a SYN's scale with its own, and a peer without the option gets
  windows of 65,535 bytes at most, both ways unscaled. The congestion window goes as far as the buffer. Timestamps are
  not sent: the round trip is still timed from one segment at a time.
- **Rings:** the send buffer was moved down with each ACK, 256 KiB at a time now; both buffers are rings, copied in
  one or two pieces.
- **Delayed ACK (RFC 1122, RFC 5681):** a segment that comes whole and in order waits for the next, so that one ACK
  answers two: half the frames go back over a medium where each one costs a turn. A lone one's ACK goes within
  `NET_TCP_ACK_DELAY`, at the stack's next tick; a segment with PSH or FIN, one out of order, one that fills a gap and
  one that comes while a gap is open are answered at once.
- **What comes early is kept, and told (RFC 2018):** data after a gap goes to its place in the receive buffer, past
  what is in order, as far as the window goes, and up to 8 runs of it are noted (`NET_TCP_HOLES`), joined as they
  touch; when the gap is filled they are taken in at once. SACK is permitted in the SYN and, to a peer that permits
  it, an ACK without data tells up to 3 runs, the one that last grew first. With the window grown and without this,
  the same download fell to 3.7 Mbit/s: the sender then fills the access point's queue until a frame is lost, as TCP
  does, and each loss cost everything after it, 589 segments sent again. The sender's side does not read the peer's
  SACK blocks yet: it sends again the first segment not acknowledged after three duplicate ACKs, or all from it after
  a timeout.
- **No pieces of segments (RFC 1122, 4.2.3.4):** the sender waits for the room of a whole segment while others are
  on their way; it sent what room the congestion window's arithmetic left, pieces of some 160 bytes.
- **The window's update:** a read tells the peer when the window's edge has moved on by half the buffer since it was
  last told, as well as when it opens from less than a segment.

UDP had the same fault: a socket kept 16 KiB of datagrams not read yet, 11 of the largest, and dropped the rest
without a count. It keeps 256 KiB now, copied in pieces, and the stack counts those it drops (`udp_queue_full`).

With these the download runs at 13.2 Mbit/s and the upload at 8.7, both at what the air gives a station that sends and
receives one frame at each turn: `RTL8XXXU.SYS` waits some 800 us in each bulk OUT transfer for the chip to take the
next frame. More needs A-MPDUs, M25's Block Ack task. Two faults of the driver's showed on the way. Its ring of 8
received transfers overflowed 13 times a second during a download, as deferred work runs between system calls: it
has 64 now. And net80211's AMRR, which the RTL8188E's rate adaptation is, starts at the slowest rate and goes one up
every 2 seconds, 14 seconds to MCS 7, most of an upload: it starts by the access point's signal now, the fastest
rate from -60 dBm, the middle one from -70 dBm, as the chip falls back to slower rates by itself when it sends a
frame again.

### D308: One workflow builds DOS64 in stages on GitHub, and a tag makes the release

2026-12-21. The cross toolchain, the SDK, the kernel and the host tests each had a workflow on GitHub, the SDK's and the
kernel's started by the toolchain's, and none built the programs, the manuals or the images. One workflow, Build,
replaces the first three; the host tests keep theirs. Its first job makes the cross toolchain, or finds it cached under
the key of what it is made from (D124). Its second builds everything else in one build directory, each stage a step
that names its target: `sdk`; `bootx64` and `kernel`; `programs`, every program and driver built with the SDK, with
clang and lld for DOS64 and the samples; `manuals`; `demos`, the third-party programs staged as they are; and the
default target, for the packages and the two images (D300). The stages are steps and not jobs because a job starts on a
new machine: it would compile the earlier stages again, or carry a build directory of gigabytes between machines. The
workflow publishes no artifact.

Every build is the `uefi-release` preset, a branch's as a tag's: optimized, and without the test programs of
`\TESTS` or the kernel's debug monitor, which the workflow also turns off by name. A step fails the build when
`TESTS.PKG` or a `\TESTS` folder is made anyway, since the images are made of the packages. The test programs are
for the LEMU scenarios, which run on a developer's `uefi-debug` build, not on GitHub, so a branch's build has no use
for them; it is built as what a user would be given. (It was `uefi-debug` until 2026-12-22.)

A tag `v*`, and only a tag, makes a release. Its packages are signed: the job takes the environment `packages`, which
holds the publisher's key (D213), for a tag alone, so no other build is given the key. A third job, the only one that
may write to the repository, creates the release: its assets are `dos64-<version>-usb.img`, `dos64-<version>-dvd.iso`
and the seven manuals of the DOCS package as `dos64-<version>-<manual>.pdf`, and its notes the subjects of the commits
since the tag before it, newest first, or of every commit for the first tag, cut at 100000 characters with a link to the
rest. The files go from the build's job to the release's in a cache of that run, which the release's job removes. A tag
with a hyphen, as `v1.0.0-rc1`, makes a prerelease.

### D315: IPv4 fragments: put together as they come, and sent for what is larger than the MTU

2026-12-21. D130's stack dropped the fragments that came and refused to send more than the MTU: a UDP socket held
1472 bytes at most, and a larger datagram from another host, or its ping of more than 1472 bytes, was never seen.

- **Coming in:** a fragment for this host goes to its place in one of 4 datagrams kept at a time
  (`NET_REASSEMBLIES`), told apart by source, destination, protocol and identification, each with room for the
  65,535 bytes a datagram can have and a bit for each block of 8 bytes that has come (RFC 815's holes, kept as a
  bitmap). When the last fragment has told the length, the first has given the header and every block has come, the
  datagram is handed to its protocol whole. One that waits 30 seconds (`NET_REASSEMBLY_MS`) is given up; so is the
  oldest when a fifth starts. A fragment with more to follow that does not end on a block, one past what a datagram
  holds and one past the end already told are refused. Fragments that overlap are taken as they come, the later over
  the earlier. The buffers are the stack's own, 320 KiB with the one large datagrams are built in: nothing is
  allocated as fragments come.
- **Going out:** `net_ipv4_send()` cuts what is larger than the interface's MTU into fragments of whole blocks, with
  one identification and without Don't Fragment. UDP sends up to 65,507 bytes and the sockets take as much; ICMP
  answers an echo request of any size, in fragments when it came in them. PING's own requests keep to 1472 bytes.
  Fragments that wait for ARP are held as any frame, 8 of them: the rest of a large datagram to a neighbour not known
  yet is lost, as with any stack whose hold queue is short.
- **The interface's queue:** a Wi-Fi card takes no frame while one it received is being handled, so what answers a
  frame waits in the interface's queue, which held 16: a host's ping of 30,000 bytes had 16 of its answer's 21
  fragments, and TCP lost what an ACK let it send beyond them. It holds 256 now. The upload of D307's runs went from
  8.7 to 10.5 Mbit/s with it, the download to 14.3, both without a segment sent again.

Tried from the host over Wi-Fi: pings of 3,000 to 65,507 bytes to DOS64, 45 fragments each way, none lost.

### D312: IWX.SYS at an 802.11n network's 40 MHz, and the way back when the firmware refuses it

2026-12-21. The task asked for 40 MHz of 802.11n in `IWX.SYS`; D306 had brought nearly all of it with 802.11ax's
widths, and this decision records what an HT-only access point on 40 MHz gets, at 2.4 and at 5 GHz, and adds what was
missing. What was there: the HT capabilities with 40 MHz and its short guard interval, as `iwx_attach()` sets them,
which the layer advertises when the network operates 40 MHz (D297, D304); `wide.widths` with 40 MHz; and, once
`set_peer` tells the width and its centre, the PHY context modified to 40 MHz with the control channel below or above
as `iwx_phy_ctxt_cmd_uhb_v3_v4()` puts it of the secondary channel, ADD_STA's FAT_EN of 40 MHz, the MAC context's HT
and FAT protection for the HT Operation's 20 MHz protection on a 40 MHz channel, and TLC_MNG_CONFIG of an HT node of
40 MHz with the short guard interval of each width both have. OpenBSD's iwx does the same of net80211's secondary
channel offset, on either band.

What was missing:

- The width the layer tells is taken by one function, which the tests run: 40 MHz at most for an HT node, 80 for a VHT
  one, 160 for an HE one, and 20 for a width or a centre that is not one of that width around the primary channel,
  which the PHY context would otherwise have taken as 40 MHz with the control channel below.
- A refused wider PHY context left ADD_STA and TLC_MNG_CONFIG at 40 MHz on a PHY context of 20, the firmware sending
  40 MHz frames from a radio of 20. Now the station goes back to its primary channel's 20 MHz: the PHY context is
  modified again for its receive chains alone, ADD_STA, the MAC context and TLC_MNG_CONFIG are of 20 MHz, and, as the
  association request told the access point of 40 MHz, the driver sends it a Notify Channel Width frame of 20 MHz
  (IEEE 802.11-2020 9.6.11.2), the HT action frame a station changes its width with, so that it sends on the primary
  channel. The frame is the driver's and not the layer's because the layer does not know the device narrowed; an
  access point that ignores it loses the frames it sends on 40 MHz until its rate control gives up on them. The
  receive chains a refused PHY context did not take are no longer kept as taken.

No card was at hand: the commands are compared byte for byte in the host's tests, with the versions the AX200's and
AX210's microcode of API 77 have (PHY_CONTEXT 4 with the ultra high band's channel information, TLC_MNG_CONFIG 4), at
2.4 GHz with the secondary channel above and below and at 5 GHz. The kernel log tells, for the card's run: the HT
capabilities with 40 MHz as the device registers, the width and centre `set_peer` gave, the PHY context's band,
channel, width and control position, ADD_STA's FAT_EN, TLC_MNG_CONFIG's width and guard intervals, the refusal and the
Notify Channel Width frame when there is one, and the rates the firmware then tells, whose width is 40.

### D313: CCMP in IWX.SYS's firmware: SEC_KEY_CMD, the firmware's packet numbers, and its A-MSDUs put together

2026-12-21. `IWX.SYS` gives the keys the layer agrees to its firmware through ABI 15's `set_key` and `delete_key`,
under D298's contract: the firmware encrypts and decrypts the data frames of a key it has, and management frames stay
the layer's. Written from OpenBSD's `iwx_add_sta_key()`, `iwx_delete_key()`, `iwx_tx()`, `iwx_rx_hwdecrypt()` and
`iwx_ccmp_decap()`; no card was at hand, so nothing of it was tried, and the driver is built to fall back and to tell
in the log what the firmware did.

**The command.** The task named ADD_STA_KEY. `iwx_add_sta_key()` sends it only to a firmware without SEC_KEY_CMD,
whose version it looks up; the AX200's and the AX210's microcode of API 77 both have SEC_KEY_CMD of version 1 (the
tests read it from the files), so that is the command the cards get, as `iwx_mld_set_sta_key_cmd()` builds it: the
action, a mask of stations, the key ID, the flags (CCMP, and multicast for a group key), the key, and the transmit
sequence counter, 0. ADD_STA_KEY, as `iwx_add_sta_key_cmd()` builds it, is kept for a firmware without the other: the
pairwise key at offset 0, a group key at offset 1, its status checked. A key is taken out with the same command, the
action REMOVE, or `iwx_delete_key()`'s ADD_STA_KEY of an invalid key. A key of an ID the firmware already has is
removed before the new one is added, with SEC_KEY_CMD; ADD_STA_KEY writes over the key of its offset, so it keeps one
group key, and the frames of the older one, which the layer still takes for decrypted, are dropped as they come.

**Not the management frames.** iwx sets the keys' management frame protection flag for a network that protects them,
and gives the firmware the IGTK, so that the firmware does it all. D298 keeps protected management frames in the
layer, which has the checks D295 wrote (the unprotected deauthentication's SA Query, BIP's replay counter), so the
flag is never set and MGMT_MCAST_KEY is not sent: the firmware has keys for data alone, sends the management frames
the layer protected as they are (IWX_TX_FLAGS_ENCRYPT_DIS, as before), and hands on those it receives as they came.
One it decrypted all the same is dropped and logged, as in the Realtek drivers.

**Frames sent.** The layer gives a device with the pairwise key a protected data frame with its CCMP header, its
packet number in it, and without the MIC. The firmware of this generation writes the CCMP header itself, counting the
packet numbers from the command's sequence counter (`iwx_tx()`: "Hardware increments PN internally and adds IV"), so
the driver takes the layer's header out and gives the frame without IWX_TX_FLAGS_ENCRYPT_DIS, its length without
header and MIC. The layer's packet numbers and the firmware's then run apart: the layer's go on protected management
frames, the firmware's on data frames. Both only grow, a management frame's nonce has its management bit, and a
receiver keeps a replay counter for management frames apart from those of each TID (IEEE 802.11-2020 12.5.3.4.4), so
neither a nonce nor a replay check is spent twice. A data frame is given to the firmware to encrypt only once
`set_key` returned 0, and D298's layer holds the stack's frames until then.

**Frames received.** By the RX_MPDU status, as `iwx_rx_hwdecrypt()` reads it, and by the keys the layer was told the
firmware took: a protected data frame of the access point, of one of those keys, must come decrypted by CCM with its
MIC right, and is handed on with its Protected bit and CCMP header; one not decrypted, one of a wrong MIC, one to the
station of another key ID than the pairwise key's, and one the firmware decrypted with a key the layer does not know
it has, are dropped and counted, as the layer would take each for what it is not. Frames of a key the firmware
refused, management frames and other senders' frames go as they came. The replay check is the layer's, on the header
kept.

- **The MIC.** `iwx_ccmp_decap()` notes that some firmware versions strip the MIC and some do not, and leaves it; the
  contract wants it gone. The descriptor has a field for the MIC and CRC's length, but which bytes it counts could
  not be seen, and a frame cut short of its data is worse than one with 8 bytes too many. So the MIC is taken off
  only when the frame proves it: when the MSDU tells its own length (IPv4, IPv6, ARP, EAPOL) and exactly 8 bytes
  follow it. Other frames keep what the firmware gave, which their protocols ignore. The field is logged.
- **A-MSDUs.** The firmware takes apart an A-MSDU it could decrypt and gives each MSDU as a frame of its own, with the
  same header and the same packet number (`iwx_rx_mpdu_mq()`), which iwx lets through net80211's replay check with
  IEEE80211_RXI_HWDEC_SAME_PN. The layer's check takes a packet number once, and `dos64k_wifi_receive()` has no way
  to say otherwise, so the driver puts the A-MSDU together again: the subframes that follow one another with the same
  sender, TID, sequence and packet number, each with the destination and source of its frame's addresses, under the
  first one's header with A-MSDU Present, handed on when the last one comes (the descriptor says which), when
  another frame comes, or after two passes of the ring without one. The layer then takes it apart as it does a
  Realtek chip's, with its one packet number; a flag of `dos64k_wifi_receive()`'s for a frame that may repeat a
  packet number would be ABI 15's to add, should the copy be worth saving. What follows a subframe's headers is taken
  for the MSDU, as iwx takes it; should the firmware leave the subframe's own header there, the place of the
  LLC/SNAP header tells, and the subframe is kept as it is. An A-MSDU in the clear, which the firmware takes apart
  too, has no packet number: each subframe goes as a frame, A-MSDU Present cleared before an MSDU as iwx does.

**Falling back.** A key the firmware refuses, by the command's failure or ADD_STA_KEY's status, makes `set_key`
return the error, and D298's layer does that key's CCMP in software as before; iwx deauthenticates there, having no
software CCMP of the key to go back to. A firmware that takes the keys and then loses frames cannot be told from
here, so the driver has a switch, `/SOFTCCMP`, with which it gives the firmware no key and the layer does it all, as
before this decision: for the card's first runs, and for a card it does not work on.

The kernel log tells, for the card's run: each key command with its version, fields and the firmware's answer, never
the key; the first frames given to the firmware to encrypt; the first frames it decrypted, with the status, the flags,
the MIC and CRC length told, what the MSDU says its length is and whether a MIC was taken off; the subframes of the
first A-MSDUs, whether each was an MSDU or a subframe with its header, and the A-MSDU handed on; every kind of frame
dropped for its decryption; and, as the network is left, the counts of each.

### D314: The 802.11 layer's rates by band, without growing ABI 15, and 256 networks kept

2026-12-21. Two things the 802.11 layer (D290, D291) had of 2.4 GHz alone, which the cards of both bands showed (D304).

**The rates of each band.** ABI 15 gives a device one list of rates, 802.11b and g's twelve when it gives none, and
the roadmap asked for a list for each band, so that nothing at 5 GHz names CCK's four, 1, 2, 5.5 and 11 Mbit/s, which
are 2.4 GHz's alone. The layer makes the lists itself, and `dos64_wifi_device` does not grow. A band's list would tell
the layer nothing it does not know: at 5 and 6 GHz the rates are OFDM's eight, 6 to 54 Mbit/s, of which 6, 12 and 24
are mandatory and every card has all; which of them are basic is the network's to say, in its beacons, never the
station's; and the three drivers would each have declared the same eight. A growth of the structure would also have
been one more for every driver to fill, and one to merge with the Block Ack session's. So `wifi_band_rates()`, which
D306 added for the probe requests of the scan, is the list of a band: the device's list at 2.4 GHz, and at 5 and 6 GHz
what it has without CCK's, or OFDM's eight when that leaves none, as a card with channels there has them whatever its
list says. Everything takes its rates through it: the scan's probe requests, the probe request to a silent access
point, and the join, whose rates are those of the band's list the network has too, so the association request's
Supported Rates, the rates `set_peer` tells the driver and the rate the layer fixes for data, the fastest up to
24 Mbit/s, are never CCK's at 5 GHz; a network there that makes a CCK rate basic is refused, as one asking for a rate
the device does not have. The rate IPCONFIG, NET and `DOS64_SYS_WIFI_STATE` show is that one, or the device's own.
Management and EAPOL frames go with a rate of 0, the driver's choice, which ABI 15 now says is a basic rate of the
band of the channel tuned: 1 Mbit/s at 2.4 GHz, 6 Mbit/s at 5 and 6 GHz. `RTW88.SYS` and `IWX.SYS` already chose so,
and `RTL8XXXU.SYS` has 2.4 GHz alone, so no driver changes.

**The networks kept.** A device kept the 64 access points last heard, and an RTL8811CU heard 64 in one scan of both
bands in a city: some were lost, the first channels' for the last ones', as a full table gave the place of the one heard
longest ago. It keeps 256 now, `DOS64_WIFI_NETWORKS_MAX` in `<dos64/syscalls.h>`, which programs size their arrays by:
`DOS64_SYS_WIFI_NETWORKS` is as it was, the count and the first of them into the program's array, so NET and WIFITEST,
which had room for 128 and 64, take 256. A network is 320 bytes in the layer, so the 80 KiB of a table are not in the
kernel's image four times, once for each of the four devices it takes: `wifi_bss_table` points at its entries, which
come from the heap when a device is first added and stay for the devices after it, and the host's tests give it tables
of any size. When 256 are not enough, a new access point takes the place of one not heard for a minute, else of the
weakest kept, the one heard longest ago of those as weak, if it is stronger; else it is not kept, so that what stays is
the strongest, the ones a station can join, and not the last channels scanned. A device that tells no signal keeps the
newest, as before. The scan's last line in the log counts how often the table was full. Not done: the network joined is
not held in the table against 256 stronger ones, which no place has; the station keeps its own copy of it.

Tried on the host: a probe request at 5 GHz byte for byte, the lists of each band, a join at 5 GHz of a network that
lists CCK's rates, a table of 256 filled and one overflowing, NET's grouping of 256. A scan of both bands with a card,
in a city, is the main session's to run.

### D311: RTW88.SYS's 802.11n at 2.4 GHz is D292's and D304's code, proven there; WIFITEST chooses the band

2026-12-21. The task of `RTW88.SYS` at 802.11n's rates was left open when D304 gave the driver 802.11ac at 5 GHz,
because the adapter had only ever joined the 5 GHz access point of a network named the same on both bands: the layer
takes the strongest access point of a name. Nothing of the driver's was missing for an 802.11n network at 2.4 GHz. What
D292 and D304 wrote for a station serves both: the general and PHY information H2C packets as the transfers start,
`set_peer`'s width, AID, EDCA registers, `H2C_CMD_RA_INFO` and media status, the descriptor of a frame at the RA, and
the RA reports as `get_rate`. An HT peer at 2.4 GHz differs only in what `rtw_update_sta_info()` reckons, which
`rtw88_ra_from_peer()` already did and the host's tests already checked: the wireless modes CCK, OFDM and HT, the mask
of MCS 0 to 7 with CCK's 1 and 5.5 Mbit/s and OFDM's 6, and the rate table `RTW_RATEID_BGN_40M_1SS` on 40 MHz or
`RTW_RATEID_BGN_20M_1SS` on 20; and in the 40 MHz channel, whose CCK side band (`REG_RXSB`) and transmit power, the
2.4 GHz base without its 20 MHz difference, `rtw8821c_set_channel()`'s port already set. So the driver is not changed:
the task is ticked by the run on real hardware that TESTING.md records, WPA3 on channel 1 at 40 MHz with the firmware
between MCS 5 and 7, and 802.11ac at 5 GHz as before.

To get there, `WIFITEST JOIN` takes a band after the passphrase file, 2.4, 5 or 6: it scans and gives
`DOS64_SYS_WIFI_JOIN` the address of the name's strongest access point of that band, which the call already took. It
is the test program's alone. NET JOIN and NET.CFG keep joining the strongest of any band, and no setting for a band is
added: a user who wants one band names its network differently on the router, and a switch would need its page in
CONFIGURE and the manual for what was only ever needed to test.

The 20 MHz channel at 2.4 GHz was tried with a driver built for the run without its 40 and 80 MHz channels, not kept,
since the router has no 20 MHz network: `RTW88.SYS` gets no switch to give up widths either, for the same reason.
Aggregation stays the next task.

### D309: Block Ack sessions: A-MPDUs received and sent, ABI 15 grown, the layer's window, and RTL8XXXU.SYS

2026-12-21. D297's layer declined the access point's Block Ack sessions, and D307 showed what that costs: a frame at
each turn at the air, 14 Mbit/s down and 10 up at MCS 7 on 40 MHz. The layer now sets sessions up both ways, for any
driver, and `RTL8XXXU.SYS` is the first to use them: 58 to 64 Mbit/s down and 23 to 27 up through a TL-WN725N.

**ABI 15 grows**, as for D297, at the end of `dos64_wifi_device`, read when its `size` takes it in:

- Three flags. `DOS64_WIFI_DEVICE_AMPDU_RX`: the device receives A-MPDUs and acknowledges them with Block Acks
  itself, as every chip does, the answer being due 16 microseconds after the frame. `DOS64_WIFI_DEVICE_REORDER`: it
  also hands their frames on in order and without duplicates, as a firmware with a reorder buffer does; without it the
  layer does both, and the device hands on the access point's Block Ack Requests too. `DOS64_WIFI_DEVICE_AMPDU_TX`: it
  sends A-MPDUs. They count for a device with HT capabilities alone.
- `block_ack`, which tells the device of a session of one TID in a `dos64_wifi_block_ack`: the action, the TID, whether
  A-MSDUs may be in it, the frames of the receiver's window, the first sequence number and the timeout.
  `DOS64_WIFI_BA_RX_START` comes before the access point is answered, and the device's result is the answer, so that a
  driver whose firmware needs a session set up, or has no room for another, decides. `DOS64_WIFI_BA_TX_START` comes
  once the access point agreed: from then on the device may aggregate that TID's QoS data frames, which the layer
  numbers; an error has the layer end the session with a DELBA. The stops tell of a DELBA or a timeout. Every session
  ends with the connection, which `set_peer(NULL)` tells, without a stop; a start for a TID with a session replaces it.
  A device without `block_ack` takes every session of its flags. What an A-MPDU sent may be, its longest length and
  the least spacing of its frames, is the access point's HT capabilities', which `set_peer` already gives.

The device is told from the tick, as keys are (D298), never while a frame is taken in: a request is noted as it comes,
and answered at the next tick, 10 ms at most, once the device took it.

**Receiving** (`net/wifi/blockack.c`, `reorder.c`). Sessions of immediate Block Ack are taken, for TIDs 0 to 7, with
a window of 64 frames at most, the number 802.11n's Block Ack answers; delayed Block Ack, other TIDs and a device
without the flag are declined with status 37, at once. A-MSDUs are allowed in a session as the request asks. The
window is IEEE 802.11-2020 10.25.6.6's: the frame waited for is released with those held after it; one further in
the window is held; one past it moves the window, what leaves it released in order; one before it is a duplicate, and
dropped. A Block Ack Request moves the window's start. A frame missing is given up after 100 ms (`WIFI_BA_HOLE_MS`),
at the tick, as an access point that gave a frame up may send no Block Ack Request; a session's timeout, when it has
one, ends it with a DELBA. The frames held are in memory the layer allocates for the device as it is added, 64 frames
of the longest length shared by its TIDs, 249 KiB: none for a device that reorders itself or receives no A-MPDU. A
frame goes through the window as it came, before CCMP: its packet number is checked as it is released, in order, so
that a frame sent again does not pass for a replay.

**A frame sent again** outside a session, when the access point missed its acknowledgement, came twice: CCMP's
replay check dropped it on a protected network, and logged it, and on an open one the stack got it twice. The layer
now keeps the last Sequence Control of each TID, and of frames without QoS, and drops a frame to the station with the
Retry bit and the same one (10.3.2.14). One cache suffices, a station having one transmitter, its access point.

**Sending.** For a device with `DOS64_WIFI_DEVICE_AMPDU_TX`, once 8 data frames of a TID went on the connection the
station asks for a session of 64 frames from the next sequence number, without A-MSDUs, which it does not send, and
without a timeout; 3 times, a second apart, then not again on that connection, nor when the access point refuses.
One the access point ends later is asked for again after 15 seconds. The layer sends TID 0 alone (D297), so one
session. The layer does not send a Block Ack Request when the device gives a frame up, as it is not told: the access
point's own timeout releases what waits behind the gap.

**`RTL8XXXU.SYS`** declares receiving and sending, and leaves the order to the layer. The chips answer A-MPDUs with
Block Acks without being told of a session, as under FreeBSD's `rtwn`, whose net80211 reorders: `block_ack` only notes
those to receive in. The receive filter of a network lets Block Ack Requests in, `RXFLTMAP1`'s bit 8 as
`rtwn_run()` sets it. In a session to send in, a frame's descriptor has the aggregation's enable bit in place of its
break bit, `R92C_TXDW1_AGGEN` or the RTL8188E's `R88E_TXDW2_AGGEN`, the least spacing of the access point's HT
capabilities (`R92C_TXDW2_AMPDU_DEN`) and half the window, 31 at most, in `R92C_TXDW6_MAX_AGG`, as FreeBSD's
`r92c_fill_tx_desc()` and `r92c_calculate_tx_agg_window()` set them; the handshakes' EAPOL frames are kept out. The
chip aggregates what waits in its queue: the driver still sends a frame in each bulk OUT transfer, and the chip's USB
transmit aggregation, several frames in a transfer, was not needed for A-MPDUs to form. The RTL8188C and RTL8192C's
descriptors are written and unit tested, and untried: no such adapter was plugged in.

A fault showed with the first A-MPDUs: the driver's ring of 64 received transfers (D307) overflowed 97 times in a
download, the access point now sending 64 frames in a burst while deferred work waits for a system call to end, and
each overflow was a frame the chip had already acknowledged, which TCP sent again, 51 to 75 segments in 16 MB. The
ring is of bytes now, 1 MiB, each transfer after its length: 600 frames where it held 64, with the same memory. The
driver's counters of what it received and dropped go to the log every 30 seconds while frames come.

Left: the download is now limited by the station's TCP window, the sender waiting on it 1.8 of 2.1 seconds, as the
stack's ACKs go out at the layer's tick; the upload by the one bulk OUT transfer a frame. `RTW88.SYS` and `IWX.SYS`
declare none of it yet.

### D310: Protection and the short preamble: the ERP element told to the device, and RTL8XXXU.SYS's RTS and CTS

2026-12-21. `RTL8XXXU.SYS` sent every frame as it was. A network with stations that do not understand its frames
asks for more: the ERP element's Use_Protection when stations of 802.11b are about, which hear no OFDM, and the HT
Operation's HT Protection when stations without HT are, in the network or on its channel. A frame is then sent after
an RTS, which the access point answers with a CTS, or after a CTS the station sends to itself, both at a rate those
stations hear, so that they keep off the air for its length.

**The layer** reads the ERP element (IEEE 802.11-2020 9.4.2.11) of beacons and probe responses, and tells the device
with the access point: `dos64_wifi_peer` grows at its end by `erp`, the element's byte, with `DOS64_WIFI_PEER_ERP` in
`flags` when the network has one, and `DOS64_WIFI_ERP_NON_ERP`, `_USE_PROTECTION` and `_BARKER` for its bits. A driver
reads it when the peer's `size` takes it in. The HT Operation's body and the capabilities, with the short preamble's
bit, were already there (D297). They are the network's as the station joined: a change in a later beacon, a station
of 802.11b joining after it, is not told, which is a task of the ROADMAP's.

**`RTL8XXXU.SYS`** does what FreeBSD's `r92c_tx_protection()` does to the descriptor of a data frame to the access
point, TXDW4's `RTSEN` or `CTS2SELF` and its RTS rate, and chooses as `r92c_tx_get_protmode()` does, but by what the
network tells where net80211 has a setting of the user's, which is RTS and CTS before every HT frame unless changed:

- An HT frame, the firmware's rate on an HT network included, goes after RTS and CTS when the HT Operation's
  protection is nonmember (1) or mixed (3), when it is 20 MHz protection (2) and the frame is of 40 MHz, and when the
  ERP element asks for protection.
- An OFDM frame goes after a CTS to itself when the ERP element asks, net80211's default for 802.11g.
- A CCK frame is never protected.

The RTS or CTS goes at net80211's control rate of the frame's, OFDM's 6, 12 or 24 Mbit/s, the fastest no faster than
the frame, and at 24 before the firmware's rate, as FreeBSD sends it. When the ERP element asks for protection it
goes at the fastest basic CCK rate instead, with the short preamble when the network has it: FreeBSD sends it at an
OFDM rate then too, which the stations it is for cannot read. In an A-MPDU the chip protects the whole of it once.
Before a frame at the firmware's rate the descriptor's RTS rate is not the one used: captured from the air, an
RTL8188CUS sent 4,323 of its 4,359 RTSs at 11 Mbit/s and none at an OFDM rate, though the ERP element asked for
protection only half the time. The chip takes the rate of `INIRTS_RATE_SEL`, which the RTL8188C was given once, CCK's
11 Mbit/s, and the RTL8188E the network's fastest basic rate. The driver now writes it with the protection, at join
and as D317's beacons change it: the fastest basic CCK rate while the ERP element asks for protection, OFDM's 24
Mbit/s while 802.11n's alone is asked for, as a CCK RTS reserves the primary 20 MHz alone. Captured again, 192 RTSs
went at 24 Mbit/s, the ERP element asking for protection most of the time on this router.

Both adapters send their A-MPDUs at 40 MHz. The captures at first said otherwise, some 80% of the frames at 20 MHz
with or without protection and none without A-MPDUs: the capturing RTL8811CU's driver tells the width only of an
A-MPDU's first frame, which alone has the signal, and 0 for the others, sent tens of microseconds after it. Of the
frames with a signal, every one is of 40 MHz. The descriptor's `RTS_BW40`, for an OFDM RTS in non-HT duplicate, was
tried and changed nothing that could be seen: it is not set. Without protection one run gave 35.8 Mbit/s up and 61.1
down, with it 27 to 31 and 39 to 44: protection costs, as it is meant to, and is what the network asks for; A-MPDUs
give 27 to 36 up and 39 to 61 down, single frames 7.9 and 14.0.
The short preamble, when the access point's capabilities have it and the ERP element's Barker_Preamble_Mode does not
forbid it, is set for a frame at CCK's 2, 5.5 or 11 Mbit/s of the driver's (`R92C_TXDW4_DATA_SHPRE`, FreeBSD's
`r92c_fill_tx_desc_shpreamble()`) and for the chip's own answers (`R92C_WMAC_TRXPTCL_CTL`'s bit, as
`rtwn_set_ack_preamble()`), and taken back as the connection ends. The log tells what the network asks and what the
driver does of it, and the first frames protected with their TXDW4.

### D317: Protection that follows the network: later beacons' ERP element and HT Operation told to the device

2026-12-21. D310 told the device the network's protection once, as the station joined. A station of 802.11b that
comes later turns the ERP element's Use_Protection on in the access point's beacons, and one without 802.11n the HT
Operation's HT Protection; when they go, the beacons turn them off. A station that keeps what it saw at join protects
too little, and its frames collide with those stations', or too much, and spends an RTS and a CTS on every A-MPDU for
nothing.

- **The station** reads every beacon and probe response of its access point while associated
  (`wifi_sta_beacon()`): when the ERP element, present or not and its byte, or the HT Operation's protection bits, HT
  Protection, Nongreenfield HT STAs Present and OBSS Non-HT STAs Present, are not what it has, it takes them and marks
  the change. The rest of the HT Operation, its channel and width, is not taken: a network that moves its channel or
  width is another matter, which the station does not follow.
- **ABI 15 grows** once more at the end of `dos64_wifi_device`, guarded by its `size`: `update_peer`, which the layer
  calls from its tick with the access point as `set_peer` had it but with the new protection. `set_peer` itself is not
  called again, as a driver takes it for a new connection, its rate adaptation, keys and Block Ack sessions started
  over. A driver without `update_peer` keeps what `set_peer` told it, as before.
- **`RTL8XXXU.SYS`** recomputes its link's protection and short preamble from the new peer, as at join
  (`rtl8xxxu_link_protection()`, now shared with `rtl8xxxu_link_init()`), and sets the preamble of the chip's own
  answers again; the frames it sends from then on carry the new protection. The log tells each change, with the
  station's line of what the beacon said.

The router here changes them all the time. Joined through a TL-WN725N, the station saw its HT Protection go from 1,
nonmember, as the network was joined, to 2, 20 MHz protection, and its ERP element turn Use_Protection on and off
(06 and 04) about 1.4 times a second, as the router hears and stops hearing older stations about: 117 changes in under
three minutes, each told to the device, its OFDM frames sent after a CTS to itself or as they are by turns. A
station that kept what it saw at join would have been wrong most of the time. The layer and the driver log the first
five changes, then one in a hundred.

### D316: Aggregation in RTW88.SYS: the layer's sessions, rtw88's descriptor bits, and the layer's sequence numbers

2026-12-21. `RTW88.SYS` uses D309's Block Ack sessions as `RTL8XXXU.SYS` does, with what Linux's `rtw88` does of
them: 16 MB through an RTL8811CU went at 55 to 67 Mbit/s down and 28 to 29 up at 5 GHz on 80 MHz, where 21.8 and
18.1 went, and at 49 to 55 down and 32 to 33 up at 2.4 GHz on 40 MHz, where 14.7 and 9.3 went.

It declares `DOS64_WIFI_DEVICE_AMPDU_RX` and `DOS64_WIFI_DEVICE_AMPDU_TX`, not `DOS64_WIFI_DEVICE_REORDER`.
`rtw_ops_ampdu_action()` does nothing for a session to receive in: the chip answers A-MPDUs with Block Acks by
itself, no H2C command tells the firmware of a session, and mac80211 puts the frames in order. So the layer's window
does, and `block_ack` only notes the session. The access point's Block Ack Requests need no change either: a
station's `RXFLTMAP1`, `rtw8821c_mac_init()`'s 0FFFh, already lets control frames of subtype 8 in, and the driver
hands every frame on, which it logs for these.

To send, `rtw88` marks a TID's queue (`RTW_TXQ_AMPDU`) once mac80211's session is operational, and
`rtw_tx_data_pkt_info_update()` gives each of its frames the descriptor's `AGG_EN`, `AMPDU_DEN`, the least spacing of
the access point's HT capabilities, and `MAX_AGG_NUM`, which counts pairs of frames: `get_tx_ampdu_factor()`'s 3, 7,
15 or 31 by the exponent of the access point's longest A-MPDU, of its HT capabilities for a VHT peer too. The driver
does the same from `DOS64_WIFI_BA_TX_START` on, with half the session's window at most, for QoS data frames to the
access point at the RA's rate, EAPOL frames kept out as mac80211 keeps them. The chip then aggregates what waits in
its queue; nothing else is set, neither RTS nor the descriptor's break bit, which `rtw88` has no field for.

**The sequence numbers of QoS data frames are the layer's now.** D292 had the chip number every data frame from the
counter of its management frames (`EN_HWSEQ`, `DISQSELSEQ`), as the layer numbered none then. D297's layer numbers
QoS data frames by TID, and a session's window, which the ADDBA request starts at the layer's next number, is of
those numbers: a frame the chip numbered otherwise would fall outside it. `rtw88` sets neither bit for a data frame
and sends mac80211's number, in the descriptor's `SW_SEQ` too; the driver does so for QoS data frames, in a session or
not, so that a TID has one counter, and keeps the chip's numbers for frames without QoS, which the layer still leaves
to the device.

**The ring of received transfers** held 8, each with room for the longest: with A-MPDUs of 64 frames it would have
dropped frames the chip had acknowledged, the fault D309 found in `RTL8XXXU.SYS`'s ring of 64. It is the same ring of
bytes now, 1 MiB, in the driver's own `rx.c`, as code of one driver is not shared (D154); the count of transfers
dropped for want of room goes to the log as a connection ends, and was 0 in the runs.

Left: `rtw88`'s USB aggregation, several frames in a bulk transfer, up to 3 sent for the RTL8821C
(`usb_tx_agg_desc_num`) and received by `rtw_usb_dynamic_rx_agg()`: the upload is at one bulk OUT transfer a frame,
some 410 microseconds each, and the download waits on the station's TCP window most of its time, as D309 found.

### D318: Claunia's Rapid BASIC replaces QBASIC, and QBASIC.COM runs it

2026-12-22. D017 left `QBASIC` out as a project of its own. It is now one, M26: Claunia's Rapid BASIC, `RBASIC.EXE`, a
clone of QBasic 1.1 with all of its language, its IDE and its debugger, which also compiles programs to executables,
as QuickBASIC did. `QBASIC.COM` in `\DOS64` does nothing but run `RBASIC.EXE` with its command line, so that `QBASIC`
and `QBASIC /RUN GAME.BAS` work as on MS-DOS; it is not a second name of RBASIC's, which M17's rule forbids, but
MS-DOS's command, kept for what calls it. Both have their HELP topic and their `/?` text.

What D017 decided otherwise stands. `EDIT` stays its own program, as on PC-DOS 7, and does not become RBASIC in an
editor mode; QBasic itself still runs in the VDM for those who have it, and is what RBASIC is compared with, from the
MS-DOS 6.22 reference media, by its documentation and its observed behaviour: its code is never read or used. M17's
exclusion of `QBASIC` now names the original alone.

### D319: How RBASIC runs and compiles programs: lines checked as typed, one IR for the interpreter and the compiler

2026-12-22. RBASIC is written in C17 in `apps/rbasic/`, under GPL-3.0-or-later as DOS64's programs are, and its unit
tests compile its sources from there (D154). It has five parts, each usable without the IDE, so that the tests run them
on the host:

- **Lines.** The program is kept as QBasic keeps it, a list of lines of text, each `SUB` and `FUNCTION` in its own
  list. A line is tokenized and parsed as it is typed, or as a file is loaded, which puts keywords in capitals, spaces
  it as QBasic does, and gives a syntax error at once, with QBasic's message, as QBasic does when a line is left. Lines
  are written back as text, so that the files are QBasic's.
- **The tree and its checking.** On Run, Make EXE File, or a change that needs it, the lines' parse trees are put
  together and checked as a whole: the `DEFtype` ranges, the types of variables and arrays, `SHARED`, `STATIC` and
  `COMMON`, the procedures and their `DECLARE`s, labels and line numbers, and block structure (`IF`, `SELECT`, `DO`,
  `FOR`, `SUB`), with QBasic's messages for what it finds wrong, at the line it finds them, as QBasic does before it
  runs a program.
- **One intermediate representation.** The checked tree is lowered to RBASIC's IR: for each procedure, a list of
  typed instructions on numbered slots (its variables and temporaries, each INTEGER, LONG, SINGLE, DOUBLE, a string
  descriptor or an array descriptor), with jumps to labels, calls to procedures and to the runtime, and a statement
  mark at the start of each statement, which carries its line. The marks are where events are checked, where the
  debugger stops, where `ON ERROR`'s handler takes over and where `RESUME` and `RESUME NEXT` go back to. The
  interpreter and the compiler read the same IR, so a program behaves the same in both by construction, as M26's exit
  criteria ask: what QBasic computes is decided once, in the lowering and the runtime.
- **The interpreter** runs the IR directly, as a machine of slots, with the runtime's functions. It is fast enough for
  QBasic's programs, which ran on machines a thousand times slower, and it is what the IDE and the debugger use: Step,
  Procedure Step, breakpoints, Set Next Statement and the Immediate window work on the statement marks, and the
  Immediate window's statements are lowered against the stopped procedure's slots.
- **The runtime**, in C, is everything a statement does beyond arithmetic: strings and their garbage collection, the
  numeric conversions and their errors, `PRINT USING`, files and devices, the screen, graphics, sound, the model of DOS
  memory for `PEEK` and `POKE`, errors and events. The interpreter and compiled programs share it.

**The compiler is RBASIC's own** (the user's choice over clang and the SDK, so that compiling needs no `\DEV`, as
QuickBASIC's `BC` and `LINK` needed nothing else). It turns the IR into x86-64 code itself: each procedure's slots in
its stack frame, the instructions in a few machine instructions each, with a simple allocation of registers within a
statement and SSE2 for SINGLE and DOUBLE, and calls to the runtime by the System V calling convention that DOS64's
programs use. It writes no object file and has no linker. The runtime is built, with the SDK, as a complete DOS64
program, `RBRT.OVL`, in `\DOS64\RBASIC`, whose PE32+ image has an empty section reserved for a program, and whose
entry point, after it has set the runtime up, calls the program's main procedure through a table at that section's
start. Make EXE File copies `RBRT.OVL` and fills the section in: the program's code, its constants, its statement
table (each statement's address and line, for `ERL`, errors and `RESUME`), and its table of entry points; then it sets
the section's sizes and the image's in the headers. The program's code calls the runtime through a table of function
addresses the runtime gives it in a register at entry, so no relocation crosses between the two, and the code is
position-independent within its section, RIP-relative for its data. The executable is a native DOS64 program with its
`.dos64` header (D019), runs without RBASIC, and is as large as the runtime and the program.

**Error checking and event trapping** cost compiled code only when asked for, as QuickBASIC's `/X`, `/V` and `/W`
did: without `ON ERROR`, statement marks compile to nothing; without `ON event`, no event checks; with them, a call at
each statement mark. Overflow and subscript checks follow the program's options in Make EXE File, as QuickBASIC's
`/D`.

**Numbers** are QBasic's: INTEGER of 16 bits and LONG of 32 with overflow errors, SINGLE and DOUBLE in IEEE 754 (and
Microsoft's binary format with `/MBF`, for `MKS$`, `CVS` and their kin), rounding as QBasic rounds when it converts and
prints; `RND` and `RANDOMIZE` give QBasic's sequence. Strings have descriptors and are moved by a collector the
runtime owns, so that `FRE`, `SADD` and `VARPTR` answer in QBasic's terms; their limits are QBasic's (32,767 bytes a
string) so that programs that test them behave the same.

### D322: RBASIC's graphics: QBasic's screens as surfaces of attributes, drawn as QBasic 1.1 draws them

2026-12-22. RBASIC's graphics (`apps/rbasic/graphics/`, `gfx.h`) keep each screen as QBasic sets it up on a VGA, in
memory: its pages, each a surface of one byte a pixel holding the pixel's attribute, what `POINT` returns (D021), and
the state `SCREEN`, `COLOR`, `PALETTE`, `VIEW`, `WINDOW` and `DRAW` leave, with the graphics cursor. What an attribute
looks like is the palette's: `rbg_rgb()` turns it into a colour as the mode's `PALETTE` takes them (the CGA's 16 in
`SCREEN` 1, 2, 7 and 8, the EGA's 64 in 9, the monochrome levels and blinking of 10, the VGA's 262,144 in 11 to 13).
Whatever shows the visible page, the IDE's output screen or a compiled program's runtime, copies its bytes and looks
their colours up; nothing in the part calls DOS64.

Every rule was measured on QBasic 1.1 in MS-DOS 6.22, with programs that drew scenes, read them back with `POINT`,
and read the VGA's registers; the programs are in `tests/unit/rbasic/qbasic/`, and the unit tests draw the same
scenes and compare hashes of what QBasic drew. What they found:

- **Modes.** Pages as on a VGA with 256 KB: 8 in `SCREEN` 7, 4 in 8, 2 in 9 and 10, 1 in the others; a visual page
  follows the active one when only that is given. `SCREEN` with the mode already set changes only the pages; another
  mode clears its pages and resets the palette, `COLOR`, `VIEW`, `WINDOW` and `DRAW`, and puts the graphics cursor in
  the middle. Colours beyond a mode's are taken: `SCREEN` 13 keeps the low byte, the others take their highest.
- **Coordinates.** `WINDOW` maps onto the `VIEW`, or onto the whole screen under `VIEW SCREEN`, by factors kept as
  doubles and products in extended precision, rounded half to even as `CINT` does. `DRAW`'s absolute `M` is in the
  screen's pixels even in a `VIEW`. `POINT(2)` and `POINT(3)` keep the last `WINDOW` coordinates, which `DRAW` leaves.
- **Lines** are drawn from the left end, their minor coordinate the slope times the major one plus three quarters,
  truncated, after being cut to the viewport where they cross its edges; a style starts afresh with each statement
  and goes round a box's sides in a fixed order.
- **Circles** are midpoint circles of the radius rounded, their other axis scaled by the aspect in 256ths; an arc's
  ends are the octant points whose minor coordinate is the radius times the angle's sine or cosine, the two points
  nearest a diagonal counting as one.
- **`PAINT`** paints a row's run between borders, then the runs next to it; a run it leaves unchanged stops it, which
  is why a tile stops on a background that looks like one of its rows, and what `PAINT`'s background is for.
- **`DRAW`** turns moves by `A` or `TA` in a space where a pixel's height counts as the aspect makes it, and keeps the
  fraction of the position; its colour is the last one drawn with, which `COLOR` does not change.
- **`GET` and `PUT`** use QBasic's arrays: the width (in bits where pixels are packed, in pixels where they are in
  planes) and the height, then the rows, a run of bytes for each plane in `SCREEN` 7 to 10 and 12.

Errors are QBasic's numbers, returned by each function (5, Illegal function call; 6, Overflow; 7, Out of memory),
until they become the common ones of `common/errors.h`.

### D320: RBASIC's lines: parsed as typed, listed back as QBasic lists them, and a tree whose names the checker resolves

2026-12-22. RBASIC's front end, in `apps/rbasic/front/`, is what D319 calls the lines: a program as QBasic keeps it,
each line parsed when it is typed or loaded and listed back from its tokens. What QBasic 1.1 does was measured on it,
by loading files and saving them and by typing lines in its editor, and the unit tests hold what it did.

**The program** (`program.h`) is a list of procedures, the first the main module, each a list of parsed lines. A file
loads line by line: a `SUB` or `FUNCTION` line starts a procedure, which takes with it the comments, blank lines and
`DEFtype` statements just before it (less the blank lines first), and ends at its `END SUB` or `END FUNCTION`; what
follows goes back to the main module, and the main module's last blank lines are dropped. Loading never fails for a
syntax error: QBasic keeps such a line as it was typed, and so does RBASIC. A file saves as QBasic saves it: first the
`DECLARE`s QBasic adds, then the main module, then each procedure in the order of their names, each after a blank
line, a blank line last, every line ending in CR LF; no `DEFtype` is written before a procedure. QBasic adds a
`DECLARE` for each `FUNCTION`, used or not, and each `SUB` called, with `CALL` or without, that the main module does not
declare, at the top, in the order the procedures were made, with every parameter's type written out from the
`DEFtype`s where the procedure starts (`b()` is `b!()`, `c` after `DEFINT A-Z` is `c%`); a `SUB` never called gets
none. Each procedure keeps the `DEFtype`s in force where it starts, for those `DECLARE`s and for the
checker. A program saved and loaded again saves the same.

**A line** (`front.h`) is its text as typed, its tokens, its tree, and its syntax error if it has one: the message, in
QBasic's words, and the column QBasic puts the cursor on, the start of the token it could not take or just past the
end of the line. A line with an error has no tree and lists as typed. `rbf_line_parse()` takes a context: in a
procedure (`RBF_CTX_PROC`) `SHARED` is allowed, and outside one it is "Illegal outside of SUB/FUNCTION", as QBasic
says when the line is typed; outside one `EXIT SUB` and `EXIT FUNCTION` list as `EXIT DEF`, as QBasic lists them. QBasic
checks nothing but the syntax when a line is entered (`x = "a" + 1` is accepted), and neither does the front end.

**Tokens** keep the column they were typed at and the blanks before them, and the parser marks those whose listing
depends on what they are (a sign, the dash of a point, the parentheses of a procedure's header, PRINT's missing `;`,
CASE's missing `IS`). The listing is made from them: keywords in capitals, a name spelt the way it was last typed
anywhere in the program (the names are a table the whole program shares, and a line respells its names only if it
parses), a space around operators and after commas, none inside parentheses, the indentation and the blanks after a
line number or label kept as typed, a statement after a colon kept at the column it was typed at when it was typed
with two blanks or more before it, a `'` comment kept at its column when there is room, else against the code.
Numbers are kept as values with a type and listed as QBasic lists them: without a suffix an INTEGER up to 32767, a
LONG up to 2147483647, beyond that a DOUBLE; with a point or an `E` a SINGLE of 7 digits or fewer, else a DOUBLE; a
suffix only where the listing would not tell the type (`1&`, `1000!`, `2.5#`), 7 or 16 digits, `E` or `D` exponents of
two digits at least, `&H` and `&O` in capitals. Each token also gets its column in the listing, which is where the
checker and the debugger point.

**The tree** is one kind of node (`rbf_node`) for statements and expressions: a kind, a type, an operator or a keyword,
flags, a name, a number or a text, and children, a left-out part being a NULL child so that each kind's children keep
their places; `front.h` documents each kind's children, and `rbf_line_dump()` writes a tree as compact text, which is
how the tests check every statement. Expressions follow QBasic's precedence; the built-in functions are checked for
their arguments' count and parentheses as QBasic checks them when a line is typed.

**Names are resolved by the checker, not the parser.** QBasic cannot know, when it reads `x(1)`, whether `x` is an
array or a `FUNCTION`, and neither does the parser: a name in an expression is an `RBF_N_VAR` with its suffix and, if
it had parentheses, its arguments (`a()` with none). The checker makes it an array's element when the procedure or the
main module has an array of that name (dimensioned, or used with subscripts and no `FUNCTION` of that name, which
QBasic dimensions to 10), a call when a `FUNCTION` of that name exists, a whole array where one is passed or named
(`LBOUND`, `ERASE`, a `CALL`'s argument), and a variable otherwise. A name with periods (`a.b.c`) is one name, flagged
`RBF_F_DOTTED`: the checker reads it as a record's elements when `a` is a variable of a `TYPE`, and as a name with
periods otherwise; an element after a subscript, `a(1).b`, is an `RBF_N_MEMBER`. A statement that starts with a name is
an assignment when `=` follows its reference, and a call without `CALL` otherwise, its first argument in parentheses
if it starts with one (`x (1)` passes 1 by value, as QBasic reads it), and `x(1, 2)` alone is "Expected: =", as in
QBasic. Labels are `RBF_N_LABEL` nodes, a line number or a name, matched to lines by the checker. `name AS type` is a
`TYPE`'s element wherever it is typed; the checker refuses it outside a `TYPE` block, and the other statements that are
only allowed in some blocks.

**Not measured, so guessed**: the words of a few messages, where several parts of a statement may be missing and
QBasic's message was read for the first. Two of QBasic's ways were
found only by measuring them, and are followed: `PRINT USING` lists a comma as `;`, and a SINGLE constant below the
smallest SINGLE is 0 (`1E-45` lists as `0!`, where IEEE 754 would round it up).

### D321: RBASIC's runtime values: errors returned, SINGLE kept wide, and QBasic's numbers, text and strings measured

2026-12-22. The runtime's first part, `apps/rbasic/runtime/` (`number`, `format`, `string`) with QBasic's error numbers
and messages in `apps/rbasic/common/errors`, is what the interpreter and compiled programs share for values (D319).
Every expected value of its unit tests was measured on QBasic 1.1: programs that wrote each case's result to a file,
and `ERROR n` for every n read from QBasic's screen.

- **Errors are returned, never jumped.** Each runtime function that can fail returns QBasic's error number, 0 for
  none, and writes its result through a pointer. The interpreter goes to its `ON ERROR` handler on a non-zero answer,
  and compiled code tests it after the call; the runtime keeps no state an error would leave half done. Numeric
  arguments arrive converted to their QBasic type by the caller, so a conversion's Overflow is raised where QBasic
  raises it (`LEFT$(A$, 32768)`).
- **SINGLE values are DOUBLE within expressions.** QBasic computes in the x87's registers and rounds to SINGLE only
  where it stores a value in a SINGLE variable, prints it or makes it bytes: `1E+38 * 10 / 100` is `1E+37`, `CDBL(1 /
  3)` has 16 digits, `A! * A! = 1.21` is false for `A! = 1.1`, and Overflow comes when `1E+38 * 10` is printed. The
  runtime's numbers of type SINGLE therefore hold a DOUBLE, which `rbrt_to_single` rounds at those places; SINGLE and
  DOUBLE share their operators and functions. The x87's 64-bit precision is not kept, so the last bits of a long
  calculation may differ, which the tests bound to one unit in the last place.
- **Numbers as measured.** Conversions to INTEGER and LONG round to even; LONG with SINGLE gives DOUBLE; `/` and `^`
  are DOUBLE with a LONG operand; `\`, `MOD` and the logical operators round floating operands to LONG; 0 / 0 is
  Overflow, x / 0 Division by zero, 0 ^ -1 Illegal function call; zero results are never negative. `SIN`, `COS` and
  `TAN` reduce their argument by the x87's 64-bit pi, which shows in their last digits and near pi / 2, and refuse 2^31
  and more. `RND` is QBasic's 24-bit generator (multiplier &HFD43FD, increment &HC39EC3, seed &H50000), and `RND` of a
  negative number and `RANDOMIZE` derive their seeds from the bits of the SINGLE and of the DOUBLE as QBasic does.
- **Two of QBasic's faults are not copied.** INTEGER `-32768 \ -1` stops QBasic with a processor fault that resumes
  at the wrong place; RBASIC gives Overflow, and 0 for `MOD`. `PRINT USING` of a number with a fraction that is far too
  wide for its field gives QBasic a wrong exponent (`"##"` with 1234567.5 prints `% 1D+05`); RBASIC prints the right
  one. `PRINT USING` of an infinity or a NaN, which only `CVS` and `CVD` can make, prints QBasic's text of it
  (`1.#INF`) instead of QBasic's garbled digits.
- **Text of numbers.** `STR$` and `PRINT` use 7 significant digits for SINGLE and 16 for DOUBLE, from the C library's
  correctly rounded conversion. `PRINT USING` rounds the value's 16 significant digits half away from zero, as
  QBasic's results show (`.15#` gives 0.2, `.15` gives 0.2, `.35` gives 0.3), and turns a number more than four
  characters wider than its field into its exponent form. `VAL`'s quirks are kept: `"1.5E"` is 0, `"&H-10"` is -16,
  `"-&H10"` is Type mismatch, hexadecimal beyond 32 bits keeps QBasic's result.
- **Strings live in a string space the runtime owns.** Descriptors (length and address) are what variables and
  temporaries hold; each string's block in the space names its descriptor, so a compacting collector, run when an
  allocation finds no room, moves strings and updates them, as QBasic's did. The caller gives the space its memory and
  the address `SADD` counts from, so that the interpreter and compiled programs can place it in their model of DOS
  memory. Functions read their arguments through descriptors after they allocate, so a collection in between cannot
  leave them pointing at moved bytes. A string holds at most 32,767 bytes; a string or a space too large is Out of
  string space, as QBasic says when its space, much smaller than DOS64's, fills.
- **`/MBF`** is a switch of the whole process, `rbrt_set_mbf()`, as QBasic's was of the whole session: `MKS$`, `MKD$`,
  `CVS` and `CVD` then give and take what `MKSMBF$` and its kin do, with QBasic 1.1 /MBF's bytes, Overflow for numbers
  above the format's 1.701412E+38 and zeros below its smallest (measured for zero, rounding, signs, both ends and IEEE
  754's denormals); `PUT` and `GET` keep IEEE 754, as QBasic's did. RBASIC sets it from its command line for every
  program the IDE runs, and `RBASIC /EXE /MBF` sets the program section's `RBX_HF_MBF`, which RBRT.OVL gives the
  runtime: the compiler's only part in it.

### D324: RBASIC's console: QBasic's screen of text, its keyboard and its clock, measured and kept in memory

2026-12-22. RBASIC's console (`apps/rbasic/screen/`, `text.h`) is what `PRINT`, `INPUT`, `LOCATE`, `COLOR`, `CLS`,
`WIDTH`, `VIEW PRINT`, `KEY`, `SCREEN`, `DATE$`, `TIME$`, `TIMER` and `SLEEP` work on (D319's runtime). In `SCREEN` 0 it
keeps the text pages as a VGA does, a character and an attribute a cell in a model of the 32 KB at B800h, so that the
hardware model can give them to `PEEK`; in the graphics modes it draws characters into the graphics part's surfaces
(D322) with the font it is given, and reads them back from there. DOS64's keyboard, clock and beep come through
callbacks, and whoever shows the console (the IDE's output screen, a compiled program's runtime) reads the visible
page and the cursor; nothing in the part calls DOS64. The interpreter formats `PRINT`'s items (numbers with the
runtime's text) and hands them over one by one, with the commas, `TAB` and `SPC`, so that the console places them.

Every rule was measured on QBasic 1.1 in MS-DOS 6.22, with programs that printed scenes and read every cell back with
`SCREEN(row, col)` and `SCREEN(row, col, 1)`, or every pixel of a cell with `POINT`; the programs are in
`tests/unit/rbasic/qbasic/SCREEN*.BAS`, and the unit tests play the same scenes and compare the screens. What they
found:

- **The cursor after the last column.** A character in the last column leaves the cursor past it; what is written
  next starts the next line first. So a line that fills the width and ends its `PRINT` takes one line, not two, and
  one at the bottom of the view scrolls only when something follows; `CSRLIN` and `POS` show such a cursor where the
  next line will start. A carriage return printed as `CHR$(13)` is written, so it starts a line of its own.
- **Placing items.** An item that does not fit in what is left of the line starts the next one, unless the cursor is
  in the first column; a number's text counts its spaces. A comma goes to the next zone of 14 columns if a whole zone
  is left (the last at column 57 in 80 columns, 15 in 40), and to the next line otherwise. `TAB(n)` takes n from 1 to
  the width, n beyond it modulo the width, and goes to the next line when n is left of the cursor; `SPC(n)` writes n
  modulo the width spaces. Both write spaces, in the current colour; a `PRINT` that ends with one of them keeps its
  line.
- **Control characters** in `PRINT`: 7 beeps, 9 writes spaces to the column after the next multiple of 8, 10 and 13
  start a line, 11 goes to the view's first row, 12 clears the view as `CLS` does, 28 to 31 move the cursor within the
  view (right and left continue on the next and previous rows); the others, and 0, are written as characters, 0 kept
  in the text memory and read as a space.
- **The view.** A program starts with `VIEW PRINT 1 TO` the last row but one, and `VIEW PRINT` alone takes every row;
  `WIDTH` and a change of mode set the first again. A line feed on the view's last row, or below it, scrolls the view
  and blanks its last row in the current colour (colour 0 in the graphics modes). `LOCATE` takes the view's rows, and
  the last row too while the function keys' line is off.
- **`CLS`**: 0 clears the screen, 2 the view, 1 the graphics viewport (nothing in `SCREEN` 0); `CLS` alone clears the
  view and draws the function keys' line again, or blanks its row, and in a graphics mode clears the viewport if
  `VIEW` set one (the text cursor left alone) or the whole screen. Each puts the cursor at the view's top.
- **`WIDTH`** takes 40 or 80 columns and 25, 43 or 50 rows in `SCREEN` 0; a new size clears the screen. In a graphics
  mode it changes its rows (43 in 9 and 10, 60 in 11 and 12), or goes to the mode of the other width (1 and 2, 7 and
  8, 9 to 7), or to `SCREEN` 0 when only text has the size, as QBasic does; `SCREEN 10` takes `WIDTH 40` as 80. A new
  mode keeps the rows of the one before when it has them, and `SCREEN` 0 the columns, after `COLOR 7, 0`.
- **`COLOR`** in `SCREEN` 0 takes a foreground of 0 to 31 (16 and more blink), a background and a border of 0 to 15
  (the background's attribute bits are 3), and not nothing at all. **Pages**: 8 in 25 rows, 4 in 43 and 50, each
  with its own cursor.
- **The function keys' line**: QBasic gives the keys no texts. The line shows ten keys in 80 columns, five in 40,
  eight columns each: the number, as much of the text as fits in the 7 columns less the number's, and a space; in
  `SCREEN` 0 the text is black on grey when `COLOR`'s background is 0, grey on black otherwise, its control characters
  as symbols. It is drawn on the last row and nothing protects it: what is printed there overwrites it, and a view
  that has the row scrolls it. `KEY LIST` prints F1 to F12, a carriage return as a space. `KEY 15` to 26 take the two
  bytes of a key for `ON KEY`, `KEY 30` and 31 are F11 and F12.
- **Text in the graphics modes**: a character fills its cell, its glyph in the foreground colour and the rest in
  colour 0; the function keys' line is all in the foreground colour. `SCREEN(row, col)` finds the character whose
  glyph has the cell's lit pixels, a space when none has, and gives the colour of its last lit pixel as the attribute
  (`SCREEN` 10 shows its colours 1, 2 and 3 as 3, 12 and 15).
- **`INPUT` and `LINE INPUT`** read a line with QBasic's editor, in overwrite mode until Ins: Left, Right, Home, End,
  Ctrl+Left and Ctrl+Right, Backspace, Del, Ctrl+End to delete to the end, Esc to empty the line, Tab for spaces up to
  the next multiple of 8 characters, a function key for its text, Enter. The line wraps and scrolls as text does.
  `INPUT` adds "? " after a prompt followed by `;` or when there is none; a line that does not hold one value of each
  variable's type, quoted strings keeping their commas, gets a blank line, "Redo from start" (after "Overflow" when a
  number is too large), and the prompt again; an empty number is 0. `INKEY$` gives a key's one byte or `CHR$(0)` and
  its scan code, a function key with a text that text a character at a time; `INPUT$` takes bytes without echo.
  `SLEEP` waits for a key typed after it, or its seconds; none, 0 or less waits for a key alone, a key already waiting
  does not end it, and the key stays to be read.
- **Time**: `TIMER` counts the PC's ticks, 1,573,040 a day, as seconds cut to hundredths, so it steps by 0.05 or 0.06.
  `TIME$ =` takes hours, minutes and, after a second separator, seconds, of one or two digits each, separated by `:`
  or `.`; `DATE$ =` takes month, day and year separated by `-` or `/`, the year of two digits (1980 to 1999) or four
  (to 2099), the day checked against its month; what follows a whole time or date is ignored, anything else is
  Illegal function call.

Two things were not copied: QBasic in the measuring machine took each grey cursor key twice, which an emulated
keyboard may cause and DOS64's keyboard will not; and the VGA's font, which the console takes from whoever shows it
(DOS64's code page fonts), so that the tests check where and in what colours a glyph goes with a font of their own.

Measured later on QBasic 1.1, with PALETTE 1, 63 set before each statement and the attribute controller read with
`INP`: `SCREEN 0` in `SCREEN 0` sets the text mode up again (every page cleared, `COLOR 7, 0`, the view and the
cursors reset, the palette the text mode's) only when its colour switch changes colour from on to off or back: 0 turns
it off, any other value or none on, so that `SCREEN 0, 0` clears once and again only after colour was on; its pages
alone change nothing else. `WIDTH` with other columns or rows resets the palette as well as clearing the screen.
`rbs_screen_switch()` takes the switch, which the interpreter is to pass. A program that starts with DOS's cursor below
the view's last row (DOS's prompt on the screen's last row) scrolls the view once and starts on its last row
(`rbs_enter_view()`, which the host calls on a new console): the screen's last row stays blank, so that DOS's next
prompt or a compiled program's error message overwrites nothing printed.

### D323: RBASIC's checker, IR and interpreter: typed slots, arguments by address, a mark for each statement

2026-12-22. The core D319 describes is three parts of `apps/rbasic/`: `check/` puts a program's lines together, checks
them and lowers them, `ir/` is what it lowers them to, and `interp/` runs that. Every rule below that is QBasic's was
measured on QBasic 1.1: the programs of `tests/unit/rbasic/programs/` were run with `QBASIC /RUN` and their screens read
back, the error dialogs too, and each program's `.OUT` is what QBasic showed; the unit tests run them all.

**The IR** (`ir/ir.h`) is, for each procedure (the main module, each `SUB` and `FUNCTION`, each `DEF FN`), a list of
16-byte instructions (an opcode, two types, a small operand and three operands) on numbered slots. A slot has a storage
type: INTEGER, LONG and DOUBLE as themselves; a SINGLE twice, `F32` in memory, a float, and `SNG` while it is computed,
a double, so that it is rounded only where QBasic rounds it (D321); a string descriptor; and, held by address, a
fixed-length string, a record or an array's descriptor. An operand is a slot's number with two flags: global (the
module's variables, every `STATIC` variable and what `SHARED` and `COMMON` name, which live as long as the program) and
indirect (the slot holds the address of the storage: a parameter, an array's element, a record's element). One `MOV`
converts between any two types as QBasic does; `BIN` applies any operator of the runtime's numbers to operands already
converted to the operator's type; `RT` calls a runtime function from a fixed list whose arguments each have a type, so
that the compiler calls one function for each. Arrays keep QBasic's layout: elements packed by type, the first
subscript varying fastest; a `$STATIC` array's bounds are in its slot and it is allocated with the slot, a dynamic one
by `DIM` when it runs. Strings are descriptors that own their bytes in the runtime's string space; a constant is a
view of the program's text that is copied, never stored, when a variable takes it. Every argument of a `CALL` is an
address: a variable's, an element's, or that of a temporary of the parameter's type into which an expression, a
variable in parentheses, or any argument of a `DEF FN` was copied, which is how QBasic passes them. A `FUNCTION`'s
result is a slot of its frame, moved to the caller's when it returns. `rbir_dump()` writes it all as text.

**Statement marks.** Each statement starts with `STMT`, the index of its entry in the statement table: its procedure,
line, column, the last line number before it (`ERL`) and its instruction. The debugger stops at marks, Step and
Procedure Step count them, and Set Next Statement jumps to one. `ON ERROR`, the next task, fits them so: an error leaves
the machine at the statement that raised it, whose mark it ran last; with a handler, the machine keeps its frames,
notes the statement, its frame and `ERR`, and runs the handler in the module's code; `RESUME` goes back to that frame
and that statement's mark, `RESUME NEXT` to the next mark of its procedure, `RESUME label` to the module's label. The
compiler's statement table holds the same entries with addresses.

**The checker** resolves names as QBasic does: a variable is its name and its type (from its suffix, or its first
letter's `DEFtype` where it is used), except that one declared `AS` a type takes no other suffix; arrays and variables
are apart; a name with periods is a record's elements when its first part is a record. What QBasic was found to do:

- **Arrays.** The main module makes an array by its first use, from `OPTION BASE` to 10; a procedure must dimension
  its own ("Array not defined"). `DIM` with constant bounds in the main module or a `STATIC` procedure makes a
  `$STATIC` array, unless `$DYNAMIC` is in force: it exists from the start, its `DIM` does nothing when run again, and
  `ERASE` zeroes it. Other arrays, a procedure's and `REDIM`'s are dynamic: `ERASE` frees them, and `DIM` of one that
  has its bounds is Duplicate definition when it runs. `$STATIC` and `$DYNAMIC` count wherever they are in a comment,
  the last one winning: `' $STATIC and $DYNAMIC arrays` makes the arrays after it dynamic. Subscripts are converted to
  INTEGER (`a(40000)` is Overflow, `a(2.5)` is `a(2)`).
- **Before running**, QBasic reports, at the token it highlights: Duplicate definition (a variable given a type after
  its use, another suffix for one declared `AS`, a variable named as a procedure, a constant assigned to, a scalar
  dimensioned twice), Array already dimensioned (an array dimensioned twice or after its first use, `REDIM` of a
  `$STATIC` one, `OPTION BASE` after any array), Wrong number of dimensions, Array not defined, Type mismatch (at the
  right operand, or at an assignment's target), Argument-count mismatch, Parameter type mismatch (a variable of another
  type passed by reference), Subprogram not defined, Function not defined, Label not defined, Duplicate label, Element
  not defined, Type not defined, Invalid constant, Overflow (`DIM a(40000)`), and the blocks' messages (NEXT without
  FOR, FOR without NEXT, Block IF without END IF, ELSE without IF, END IF without block IF, DO without LOOP, LOOP
  without DO, WHILE without WEND, WEND without WHILE, SELECT without END SELECT, CASE without SELECT, EXIT DO not within
  DO...LOOP, EXIT not within FOR...NEXT), "Illegal outside of SUB/FUNCTION" for `EXIT SUB` in the main module, "Illegal
  outside of SUB, FUNCTION or DEF FN" for `STATIC` there, "Illegal in procedure or DEF FN" for `DEF FN` in a `SUB`,
  "Expected: *" for a variable-length string in a `TYPE`, and a line's syntax error. Constant subscripts out of range,
  Overflow, Division by zero, Out of DATA, `READ` of text into a number (Syntax error), `RETURN` without `GOSUB` (a
  `SUB`'s `RETURN` cannot return to the module's `GOSUB`), Illegal function call for `ON` below 0 or above 255, and
  Out of stack space are run-time errors.
- **DEF FN** is defined where its lines are, after them: it cannot call itself ("Function not defined"), and a `SUB`
  may call it. Its parameters are its own, by value; its `STATIC` variables are its own; every other name is the
  module's.
- **FOR** keeps its limit and its step in hidden slots of its variable's type (`STEP .6` for an INTEGER is 1), adds the
  step to the variable, stores it rounded, and compares the sum before rounding with the limit: `FOR x! = 0 TO 2 STEP
  1 / 3` runs 6 times, as QBasic's x87 compares a sum of 2.0000001 that it stores as 2.
- Unmeasured, so guessed: the words of TYPE without END TYPE, END TYPE without TYPE, DEF without END DEF, END DEF
  without DEF, END SELECT without SELECT, statements before a `SELECT`'s first `CASE`, and a `TYPE`'s element outside
  one; and that `DEF FNA`'s type comes from the `DEFtype` of F.

**The interpreter** (`interp/interp.h`) is a machine with its own stack of frames, a frame a block of 16-byte cells
for a procedure's slots and the memory its slots own, never moved while it lives, as the string space's blocks name
their owners. `rbi_run()` runs until the program ends, `STOP`s, fails (the error's number and statement), a number of
statements has started, or a hook called at each mark asks to break, and runs on from there when called again: the
debugger's Step, Procedure Step (`rbi_depth()`), breakpoints and Continue. It prints to a console of callbacks (write,
new line, the cursor's column, the width, read a line, read a key, the time), which the text screen part provides and
the tests implement in memory. PRINT is QBasic's: a number is STR$'s text and a space; an item that does not fit on what
is left of the line, its space counted, goes to the next one, even one wider than the line; a comma goes to the next
zone of 14 columns, or to the next line when no whole zone is left; `TAB(n)` takes n less the width while it is wider,
and goes to the next line when the cursor is past it. INPUT asks again with a blank line and "Redo from start" when
the fields do not fit the variables. Statements of the parts still to come (files, the screen, graphics, sound, events
and errors) are checked and lowered to `RT UNSUPPORTED`, which stops the program with Advanced feature unavailable
until their parts add their runtime functions.

### D325: RBASIC's files, devices and sound: the system behind callbacks, QBasic's answers measured

2026-12-22. RBASIC's files and devices (`apps/rbasic/io/`, `io.h`) and its sound (`apps/rbasic/sound/`, `sound.h`)
are parts of the runtime (D319) that never call the system. Every access to files, directories, the screen, the
keyboard, the printer and the serial ports goes through a table of callbacks, `io/files.h`'s `rbio_host`, which the
program's entry fills with `libdos64`'s calls and the unit tests with a drive C: on a temporary directory and devices
kept in strings. Each callback answers with one of QBasic's error numbers, so the system's own errors become QBasic's
where they happen. Sound goes to an `rbsnd_output` (start a tone by the timer's divisor, stop it, wait for the clock),
which DOS64's beeper and mixer (D163, D167) implement. What QBasic 1.1 does was measured on it, by programs that ran
each case under `ON ERROR` and wrote what they got to files read back afterwards, with QBasic's writes to the timer
traced and its speaker heard from QEMU; the unit tests hold the answers.

- **Files.** The runtime keeps the table of file numbers, each file's position, a cache of 512 bytes, and RANDOM's
  record buffer, which `FIELD` maps variables on (they become empty strings at `CLOSE`, and leave the buffer when
  assigned). `OPEN` checks the number, the name (empty is Bad file name or number, a wildcard Bad file name) and whether
  the file is open already: a file may be opened again unless the new opening is `OUTPUT` or `APPEND` (measured
for every pair of modes: a file open for `OUTPUT` can be opened again for `INPUT`). `BINARY` and
  `RANDOM` without `ACCESS` open a read-only file to read it. Names longer than 8.3 go to the system as they are, which
  DOS64 takes (QBasic refused them).
- **Positions.** `LOC` counts blocks of 128 bytes in sequential files (those read, from 1, or those written), records
  in `RANDOM` ones and bytes in `BINARY` ones; `SEEK` is the next of them. `GET` past the end reads zeros and makes
  `EOF` true; in `BINARY` the position moves by what was read, and an empty string reads nothing without moving.
  `PUT` of a variable writes its bytes alone, a variable-length string after its length in two bytes in a record.
  Reading from a file open for `OUTPUT` or `APPEND` is Input past end of file, as in QBasic.
- **Text.** `INPUT #` reads a number up to a blank, a comma or a carriage return as `VAL` reads it, and a string quoted
  (to the next quote, line ends included) or up to a comma or a carriage return, its blanks around taken off; line feeds
  and NULs inside items are dropped, ^Z ends a text file. `LINE INPUT #` ends at a carriage return that does not follow
  a line feed. `PRINT #` and `WRITE #` write as QBasic did, byte for byte: zones of 14, `TAB` beyond the width taken
  modulo it, items moved to a new line when `WIDTH #` would cut them, `WRITE`'s numbers without their blank and its
  strings in quotes as they are. `PRINT #`, `WRITE #` and `INPUT #` on a `RANDOM` file work in its record buffer.
- **Devices.** `SCRN:` and `LPTn:` take `OUTPUT` and `RANDOM`, `CONS:` `OUTPUT`, `KYBD:` `INPUT`, `COMn:` all but
  `BINARY`, as QBasic allows; `LOF`, `LOC` and `EOF` give its errors on them, and a serial port's `LOC` and `LOF` are
  what waits in its buffer and the room left. `COM1:` and `COM2:`'s options are checked as QBasic checks them (speeds
  75 to 19200, 8 data bits only without parity, no 1.5 stop bits, `ASC` not with `BIN`, numbers up to 65535).
- **Environment.** The program's environment is the runtime's: `ENVIRON` takes `NAME=value` or `NAME value`, names keep
  their case, a variable set again moves to the end and one with no value goes. QBasic's own environment filled up at
  once (Out of memory); DOS64's does not. `COMMAND$` gives the command line in capitals, as QuickBASIC's did: QBasic
  1.1 had none (Advanced feature unavailable), but compiled programs need it.
- **Sound.** QBasic programs the timer to interrupt 32 times as often while music plays, and so does RBASIC's model: a
  clock of 1193182 / 2048 ticks a second, which the runtime advances. QBasic turns durations into those ticks as if the
  clock ran at 600 a second, which is why its music is 3% slower than written: a whole note at `T120` is 1200 ticks and
  sounded 2.06 seconds from QEMU's speaker, and `SOUND`'s ticks of `TIMER` are 600 / 18.2 of them each. A note is
  144000 / (tempo × length) ticks, its dots added on that, `MN` sounding 7/8 of it and `MS` 3/4. The 84 notes' divisors
  are the table QBasic writes to the timer (octave 2's A is 440 Hz); a `SOUND`'s is 1193180 / frequency. The queue
  holds 38 tones and silences besides the one that sounds (19 notes in `MN`, whose ending silences take room);
  `PLAY(n)` counts the notes and pauses that wait, and `ON PLAY(n)` comes as that count falls from n to n - 1. In the
  foreground `PLAY` returns once its last note or pause is the next to sound, and `SOUND` once no more than itself
  waits. QBasic's own rounding was not found in full: it played some notes a tick shorter than this formula, and notes
  under about 20 milliseconds up to a fifth shorter (`T255 L64` is 7 ticks, not 8), which RBASIC does not copy.

The parts are tested on the host: files on the temporary drive and the devices' strings, and the sound on the stream of
tones and silences its output records against a clock the tests advance. DOS64's callbacks, which use `libdos64`, and
its sound output come with the program's entry.

Measured later by one program that used every file statement and device on QBasic 1.1 and on DOS64, with QEMU's
parallel and serial ports written to files: `SCRN:` takes a carriage return and the line feed after it as one new line
(either alone starts one), while `PRINT` to the screen takes them as two; `PRINT #` ends a line on a serial port with a
carriage return alone, which the `LF` option follows with a line feed, and on a printer with both; `FILES` writes its
directory before File not found; `CONS:` writes where the program's cursor is without moving it, and its text stays
on the screen. Without SHARE, QBasic's `LOCK` gave Permission denied; DOS64 locks.

### D329: RBASIC's editor colours BASIC's syntax, beyond QBasic

2026-12-22. QBasic 1.1's editor shows a program in one colour, with the current statement and breakpoints in their
own. RBASIC's colours each part of a line by what it is, as EDIT does for the languages it knows (D017), and as
programmers expect of an editor now: it is the one place where RBASIC's IDE goes beyond QBasic's look on purpose.

The colours come from the front end, not from a definition file as EDIT's do: each line is tokenized as it is typed
and listed (D320), and its tokens already say what they are. The classes are keywords (statements and clauses),
built-in functions, operators, numbers, strings, comments (`REM` and `'`) with the metacommands in them (`$STATIC`,
`$DYNAMIC`) apart, labels and line numbers, names, and a line with a syntax error, whose tokens past the error are
not trusted. A line is coloured on its own, as BASIC's lines stand alone, so colouring costs nothing as the editor
scrolls.

The colours are chosen in Options, Display, which in QBasic sets normal text, the current statement and breakpoint
lines; RBASIC's adds one for each class, and saves them with the other options as QBasic saves them in QBASIC.INI.
The defaults read well on QBasic's blue: keywords bright white, functions light cyan, numbers light green, strings
yellow, comments light grey, labels light magenta, names and operators in the normal text's white, and an error's
line in light red. Colouring is off, the program in the normal text's colour as in QBasic, with `/B` (a monochrome or
composite screen), with `/NOHI` (no high-intensity colours, which the defaults need), and with a check box in the
dialog.

EDIT colours the same way: one scheme for both editors, so that a program looks the same in EDIT and in RBASIC.
EDIT's classes, from its definition files, grow to RBASIC's: besides keywords, types, comments, strings, numbers and
the preprocessor (where BASIC's metacommands go), functions, operators and labels, each with a section or a rule of
its definition files; only the syntax error's class is RBASIC's alone, as EDIT does not parse. The default colours of
each class are one table in `lib/tui`, which both programs use, and EDIT's Colors dialog names the classes as
RBASIC's Display dialog does; each program keeps its own choices, EDIT in EDIT.INI. EDIT's BASIC definition lists
QBasic's keywords, functions and operators as RBASIC's front end knows them, so that EDIT colours a .BAS file as
RBASIC's editor does, but for errors.

The table is `tui_syntax_colours`, with `tui_syntax_names` for the dialogs, indexed by `tui_syntax_class`: names,
keywords, types, functions, operators, numbers, strings, comments, directives, labels and errors. Names and operators
are `0x17`, keywords `0x1F`, functions `0x1B`, numbers `0x1A`, strings `0x1E`, labels `0x1D` and errors `0x1C`, as
above; comments are `0x18`, dark grey (the grey QBasic's Display dialog calls Gray), as the light grey above is the
normal text's own and a comment should read dimmer than the code; types are `0x13`, cyan, apart from the light cyan of
functions; and the preprocessor's class, named Directives so that one name fits C's lines, NASM's and BASIC's
metacommands, is `0x16`, brown. EDIT keeps the directives' colour under EDIT.INI's old `Preprocessor` key, and a file
whose six syntax colours are still the old defaults takes the new scheme. A word of no list is a name in EDIT too.

EDIT's definitions express BASIC with rules of a general kind: a comment's `Directive=$` colours a word starting with
`$` first in a comment (`REM $STATIC`); `[Label]` makes a label of a line's first word before `Suffix=:`, of a number
first on a line (`LineNumbers`), and of the names and numbers after the `After` words (`GOTO`, `GOSUB`, `RESTORE`,
`RESUME`, `RETURN`, `RUN`, through `ON ... GOTO a, b`'s commas) and the numbers after the `NumberAfter` words (`THEN`,
`ELSE`); `Suffixes` and `NumberPrefixes` read `A$`, `10#` and `&H1F`. A word that is both a statement and a function
(`SCREEN`, `PLAY`, `MID$`, `SEEK`, `PEN`, `STRIG`) is in both lists and is a function before a parenthesis;
`DATE$`, `TIME$` and `TIMER`, read far more than set, are functions alone. Where EDIT, which does not parse, still
differs from RBASIC: a name after `THEN` or `ELSE` is never a label (it would be a variable as often), and `DATA`'s
items are coloured as numbers, strings and names.

### D328: RBASIC on DOS64: one host behind the parts' callbacks, the console copied to DOS64's screen, QBASIC.COM

2026-12-22. RBASIC's parts never call DOS64 (D319); `apps/rbasic/dos64/` is what fills their callbacks, and
`apps/rbasic/main.c` is `RBASIC.EXE`'s entry. Both are built only with the SDK, and the host unit tests leave them out.

- **One host.** `dos64/host.h`'s `rbd_host` is the context of every callback: `rbd_env()` gives the console's
  `rbs_env` (D324), `rbd_io` is `io/files.h`'s `rbio_host` (D325), `rbd_sound()` gives `sound/sound.h`'s
  `rbsnd_output`. Whoever runs a program (today's `main.c`, the IDE, a compiled program's runtime) sets one up, gives
  the parts their tables, and calls `rbd_poll()` at each statement.
- **The screen is copied, not shared.** The console and the graphics keep the screen in memory, as QBasic kept it in
  the VGA's; `rbd_show()` copies the visible page onto DOS64's mapped screen (D021) when a sixtieth of a second has
  passed, before any wait and at the end: SCREEN 0's cells, which are laid out as DOS64's, in DOS64's text mode of the
  console's columns and rows (43 and 50 rows in 80 columns only), blinking on, the cursor where and as `LOCATE` put it
  (LOCATE's scan lines under 8 as a CGA's eighths, a block while the line editor inserts); a graphics mode's attributes,
  a byte a pixel, in DOS64's mode of the same resolution (SCREEN 9 and 10 both in 640x350 of 16 colours), whose palette
  registers are set to name the DAC's first entries so that the DAC holds `rbg_rgb()`'s colours, SCREEN 10's blinking
  colours changing phase twice a second. The console's page starts with what DOS's screen showed, and its cursor, as
  QBasic's output screen does; at the end a text screen stays as the program left it, and a graphics mode gives way to
  the video state DOS64 had. After `SHELL`, what the command left on the text screen is taken into the console's page.
- **The keyboard is polled** into a queue of the host's own, every 10 milliseconds while a program waits, as MAXVIEW
  polls it, so that `SLEEP` tells a key typed while it waits from one already waiting and leaves both to be read.
  Extended keys are `RBS_KEY_EXT` and their scan code. Ctrl+Break is DOS64's Ctrl-C handler, which notes it: the
  interpreter's hook stops the program at its next statement, and a wait for a key ends the program at once. A
  critical error fails the call, which returns QBasic's error, as QBasic's own handler did.
- **Sound** is DOS64's beeps (D167, D168): each tone a beep of the frequency of the timer's divisor, until the next
  tone or a silence replaces it, up to a beep's 10 seconds; QBasic's music clock, 1193182 / 2048 ticks a second, runs on
  `dos64_microseconds()`. Fonts are the code page's of 8 and 16 lines, the 14-line one the middle of the 16-line glyphs
  as DOS64's console makes it (D021); the bell is the console's (896 Hz, 120 ms).
- **Files** are DOS64's handles, not inherited by `SHELL`'s commands; DOS64's errors become QBasic's numbers as DOS's
  did. `SCRN:` and `KYBD:` are the console's, `CONS:` standard output, `LPTn:` and `COMn:` DOS64's devices, a serial
  port set with `dos64_port_set()` and read only for what it received, so that a read never waits. `SHELL` runs
  `COMSPEC` with `/C`.

**Until the IDE.** `RBASIC [/B] [/EDITOR] [/G] [/H] [/MBF] [/NOHI] [[/RUN] file]` takes QBasic's switches; `/EDITOR`
runs DOS64's `EDIT`, as MS-DOS's `EDIT` was QBasic in that mode (D017), and the others wait for the IDE and the
runtime. With a file, with or without `/RUN`, RBASIC loads it (`.BAS` added to a name without an extension), checks it
and runs it; without one it says that the editor is not there yet. QBasic 1.1 was watched with `QBASIC /RUN`: a run-time
error or a check's error opens the editor at the line, with the message alone in a dialog; a program that ends with
`END` or its last line writes "Press any key to continue" on the screen's last row and goes to the editor, and `SYSTEM`
returns to DOS; on leaving, DOS's screen is the program's. RBASIC, which has no editor yet, ends with the message and
where it is instead: "Illegal function call in line 3 of ERR.BAS" (the line counted from 1 in its procedure, and "of
Boom in SUBERR.BAS" in a procedure), then the line as listed; it says "Press any key to continue" as QBasic does,
restoring the row afterwards. The interpreter prints through an `rbi_console` adapter over the console, kept small for
the interpreter's own console to replace. Exit codes are 0, and 1 when the program could not be loaded or run, or
failed.

**QBASIC.COM** (D318) is a native DOS64 program named `.COM`, as `COMMAND.COM` is, since EXEC tells programs by their
`.dos64` header and not their name (D019): it runs `RBASIC.EXE` from its own directory with its command line as given
and returns RBASIC's exit code. Its `/?` is its own; the rest is RBASIC's.

Tested in LEMU on DOS64: text, `PRINT USING`, `INPUT` with "Redo from start", `LINE INPUT`, `INKEY$` with extended keys,
`TIMER`, the errors of the checker and of a run, `SYSTEM` and Ctrl+Break, by `RBASIC /RUN` and `QBASIC /RUN`. Graphics,
files and sound statements are not yet joined to the interpreter and stop with Advanced feature unavailable; the
display of SCREEN 1, 2, 7 (on page 1), 8, 9, 10 (blinking), 11, 12 (with `PALETTE`) and 13 with text, and `PLAY`,
`SOUND` and `BEEP` (their notes' frequencies and lengths recorded from QEMU's PC speaker: 3.35 s for them all, as the
music clock makes it), were tested by a harness that called the parts directly, not kept.

Later, with the parts joined to the interpreter (D326), tested in LEMU on DOS64 against the same programs run on
QBasic 1.1: `DATE$`, `TIME$`, `TIMER`, `SLEEP` with seconds, without, woken by `ON TIMER` and by a key `ON KEY` traps
and not by a trap stopped, `BEEP` and the bell (heard from QEMU's speaker, 260 and 113 ms); every file statement and
device, `LPT1:` and `COM1:`/`COM2:` read from QEMU's files, the only differences `LOCK` and `ENVIRON` (D325); the
visible page of `SCREEN , , 1, 0` in text and graphics modes on the output screen and with F4; `/MBF` in the
interpreter and in a compiled program, byte for byte as QBasic's. `CONS:` writes to standard output after showing the
page, at the console's cursor, and takes the screen back into the page without moving the cursor. QBasic resets the
palette when a program ends in `SCREEN 0`, its text left on the screen (read at DOS's prompt with DEBUG): the host keeps
DOS64's palette registers and the DAC's first 16 entries at the start and sets them again at the end, and forgets the
screen it showed, so that the next program shown sets its mode and colours up again.

**The music's time.** Between statements the background music's clock was TIMER, which moves in ticks of 55 ms: a look
just after a tick gave the music 32 ticks of its clock that had not passed, enough to end `PLAY "MB T255 L64 CDE"`
before `PLAY(0)` (DRAWPLAY compiled on DOS64 printed 0 where QBasic prints 3). On DOS64 that look came after a pause:
DOS64 runs the work its interrupts queued, such as redrawing its screen, on the way back from a system call, and that
redraw took 85 ms in QEMU after the call that read the clock at the end of the PLAY (`debug-profile` found the program
in `draw_cell`; RBASIC's own display had not shown the new mode yet). When the host has a clock of microseconds
(`rbi_host`'s `hw`, which DOS64 has), the music now runs on it, between statements and in the waits of PLAY, SOUND and
BEEP alike, and the music's time after PLAY, SOUND or BEEP starts from a second reading of it, after the work the first
one let run. Hosts without one keep TIMER.

**The screen redrawn at the start.** The 85 ms were RBASIC's own: taking DOS's screen at the start sets the palette's
registers to name the DAC's first entries, which changes the colours of every cell, and DOS64 drew all of them again at
one of its later ticks, on the way back from whichever call came next, in the middle of the program (EVPLAY's first
`PLAY(0)` gave 5 instead of 10 once in the suite). `rbd_attach()` now presents the screen itself, so that the redraw is
done before the first statement.

**Printer ports that are not there.** DOS64 opens `LPT1` to `LPT3` whether their ports answer or not; QBasic fails
`OPEN "LPT3:"` with Device unavailable (ERDEV 1, ERDEV$ "LPT3") on a PC without that port. The host asks DOS64 whether
the port is present, or sends its output to a serial port as MODE sets it, before it opens the device (ERDEV in the
suite on DOS64, whose VM has only LPT1).

**^C on the output screen.** DOS64 writes ^C on standard output before it calls a program's Ctrl-C handler, as DOS
did; QBasic took Ctrl+Break itself and nothing was written. The console's page, shown only where it changed, kept the
^C for as long as the program went on, as through a foreground `PLAY`, and the IDE's output screen with it: the handler
now notes that DOS64 wrote on the screen, and the next showing shows the page whole.

### D327: RBASIC's hardware: a PC of QBasic's time in memory, and CALL ABSOLUTE run by an 8086 of its own

2026-12-22. `PEEK`, `POKE`, `DEF SEG`, `VARPTR`, `VARSEG`, `SADD`, `BLOAD`, `BSAVE`, `INP`, `OUT`, `WAIT`, `STICK`,
`STRIG`, `PEN` and `CALL ABSOLUTE` work on a model of the machine a QBasic program knew, `apps/rbasic/hw/` (`hw.h`,
prefix `rbhw_`), part of the runtime (D319) and, like the rest of it, without DOS64's calls: what only the system has
(a clock of microseconds, the keyboard's flags and last scan code, the joystick, the mouse, the speaker, Ctrl+Break)
comes through callbacks. DOS64 is a 64-bit system whose programs have no real-mode memory, so the model does not map a
real one: it answers each address and each port from the parts that hold what QBasic kept there.

- **Memory.** One megabyte and the HMA (`FFFF:0010` is not `0000:0000`, as on QBasic's machine with `DOS=HIGH`), by
  `DEF SEG` and an offset, each -32768 to 65535. The interrupt vectors and plain memory keep what is written; the ROM
  reads FFh but the model byte, FCh; nothing (FFh) where a VGA in the mode has no memory (A000h in text, B000h). The
  BIOS's data at 0040h starts as QBasic found it and computes the fields that follow the program from the console and
  the clock: the equipment word (monochrome in `SCREEN` 10), the keyboard's flags (written back, so programs set Caps
  Lock) and buffer (setting its head to its tail empties it), the BIOS mode, columns, page size and start, each
  page's cursor and its shape, the visual page, rows and character height, and the timer's ticks; every byte but the
  ticks and two of the VGA BIOS's own matched QBasic's in all ten modes, three text sizes and two page settings.
- **Video memory** is the console's and the graphics part's own (D322, D324), turned into a VGA's bytes when read and
  back when written: the text pages at B800h (page 1 of 40 columns at 0800h, which the console now does too); `SCREEN`
  1 and 2's interleaved lines at B800h; `SCREEN` 13's bytes at A000h; and in 7 to 12 the four planes, through the
  latches, the read map and colour compare, the map mask, set/reset, the rotation, the logical functions, the bit mask
  and write modes 0 to 3. `SCREEN` 10 writes an attribute's bits to planes 0 and 1 and to 2 and 3 and reads them from
  0 and 2; `SCREEN` 11 writes all four and reads plane 0; the planes last written are kept, so that what a program
  wrote reads back as on the VGA while its pixels show it. QBasic's drawing leaves set/reset off, write mode 0, the
  whole bit mask and every plane in 7 to 10 and 12 (not in 11), which the interpreter tells the model after each
  graphics statement. A program that runs the scenes of the measuring program gets QBasic's bytes and pixels.
- **Ports.** The VGA's registers start as QBasic left them in each mode; the DAC and the attribute controller follow
  `PALETTE`, and what `OUT` writes to them changes the colours shown (`rbhw_rgb`, the graphics part's own colours until
  a program does), `SCREEN` 0's too, with the blink bit. Port 3DAh has a vertical retrace 70 times a second from the
  clock, and a read in a frame whose retrace it missed still sees one, so `WAIT &H3DA, 8` paces at 70 frames a second
  however coarse the clock. The timer counts at 1,193,182 Hz and its channel 2 plays through the sound part's output
  while port 61h lets it; 61h's refresh bit changes at each read; 60h is the last scan code, 64h 1Ch; the joystick
  port's one-shots last as many reads as the axes' positions. Other ports read FFh.
- **Devices.** `STICK(0)` reads both joysticks and `STICK(1)` to 3 give what it read; even `STRIG`s are presses since
  the last call, odd ones buttons held, and `ON STRIG`'s events have their own record. Without a joystick both give 0:
  QBasic on the measuring machine returned what its BIOS left in the registers (0, 1, 78, 1 and -1 for odd `STRIG`s),
  which is not copied. `PEN` without a light pen gives 0, and 1 for the rows and columns, as QBasic did.
- **The program's data.** QBasic's DGROUP is 428Ah, as measured, and `VARSEG` of a variable is that. The interpreter
  gives the model a block for each variable, array or temporary `VARPTR`, `VARSEG` or `CALL ABSOLUTE` asks about (its
  storage, its size in QBasic's layout, whether it is strings, whether it is an array of numbers or records), and the
  model gives it a place at its first request: variables and string arrays in DGROUP from 0A00h, and each array of
  numbers or records a segment of its own from 5290h, at offset 0, as QBasic gave them. Bytes are read and written in
  the storage itself, in QBasic's layout (an INTEGER's 2 bytes, a LONG's 4, IEEE 754 SINGLE and DOUBLE); a string is a
  descriptor of 4 bytes, its length and `SADD`, whose length a `POKE` may shorten, as QBasic's does; the string space
  lies in DGROUP from its origin (D321), so `PEEK(SADD(a$))` reads the characters and `POKE` changes them. The model
  does not lay variables out where QBasic did (its addresses depend on QBasic's own tables), only as QBasic did.
- **`BSAVE` and `BLOAD`** use QBasic's file, FDh, the segment, the offset and the length, and the bytes, through the
  file callbacks of D325; `BLOAD` without an offset loads where the file says.

**`CALL ABSOLUTE` runs the code in an 8086 of RBASIC's own.** QBasic 1.1 has no statement for the mouse, so its
programs that use one call INT 33h from machine code with `CALL ABSOLUTE`; the others call the video BIOS (cursor
shapes, the DAC, blinking) or fill memory. Refusing them would leave out the programs the task names, and a QBasic
program that is to give the same output in RBASIC and in QBasic, as M26's suite and `TANKS.BAS`'s mouse do, needs
QBasic's way to reach the mouse. The model already holds the memory and the ports that code reaches, so an 8086
interpreter over it (with the 80186's additions) runs such routines as QBasic did: DS, SS and CS as QBasic sets them
(DS and SS DGROUP, CS `DEF SEG`'s), the arguments' near addresses pushed in order, an array's element through a
temporary in DGROUP as QBasic copies it, a far return. Interrupt vectors are real: those the model serves (INT 10h's
modes, cursor, scrolling, characters, pixels and palette; 11h, 12h; 16h's keys; 1Ah's clock; 21h's console, clock,
vectors and version; 33h's driver with Microsoft's coordinates as the reference machine's driver gave them in each
mode) point into its ROM, and a vector a program sets is followed. What it cannot run, it refuses with Advanced feature
unavailable: an interrupt nothing serves, the 80386's and the 8087's instructions, and ending the program from machine
code; a division overflow is Division by zero, and Ctrl+Break stops a loop that never returns.

**What the interpreter provides.** For `VARPTR`, `VARSEG` and `CALL ABSOLUTE`'s arguments, the `rbhw_block` of the
variable (its storage in QBasic's layout), and `rbhw_release` or `rbhw_release_range` when storage goes (`ERASE`,
`REDIM`, a frame's return); the string space's origin in DGROUP at or above 0A00h, clear of the stack below it, so that
`SADD` and the model agree; a call to `rbhw_graphics_used` after each graphics statement and to `rbhw_poll` at the
statement marks where events are checked; `rbhw_rgb` and `rbhw_blink` to whoever shows the screen; and `RBHW_BREAK`
from `WAIT` and `CALL ABSOLUTE` taken as Ctrl+Break.

Every expected value of the unit tests was measured on QBasic 1.1 in MS-DOS 6.22 on QEMU's VGA with CuteMouse: the
programs `tests/unit/rbasic/qbasic/HW1.BAS` to `HW4.BAS` PEEKed the BIOS's data and the video memory, read the VGA's
registers and DAC, drove the graphics controller's write and read modes, ran routines with `CALL ABSOLUTE`, and wrote
what they found to files.

### D326: RBASIC's parts joined: one machine on an rbi_host, QBasic's error handlers and event traps measured

2026-12-22. The interpreter (D323) now owns the runtime's parts and runs every statement they implement. A machine is
made from a checked program and an `rbi_host` (`interp/interp.h`), which the program's entry (D328) and the tests fill
in, and which is copied:

- `screen`: the console's `rbs_env` (keyboard, clock, beep, fonts). The machine reads the keyboard through a layer of
  its own, so that ON KEY takes its keys before `INKEY$`, `INPUT` and `SLEEP` see them, and uses the clock for `TIMER`,
  `ON TIMER` and the music.
- `files`, `files_ctx`: `io/files.h`'s `rbio_host`; `environment` and `command` start `ENVIRON$` and `COMMAND$`.
- `sound`: an `rbsnd_output`, whose `wait` lets time pass while music waits in the foreground; NULL is silent music
  whose waits follow the console's clock.
- `device_event`, `device_ctx`: whether `ON STRIG(n)`'s button or `ON PEN`'s pen was pressed since the last call.

`rbi_new(program, host, string_space)` builds the console (which owns the graphics screen), the files and the music;
`rbi_console()` gives the console to whoever shows it; `rbi_run()`, `rbi_stmt()`, `rbi_error()`, `rbi_depth()` and
`rbi_set_hook()` are D323's; `rbi_break()` is Ctrl+Break, taken at the next statement; `rbi_system()` tells `SYSTEM`
from `END`; `rbi_free()` closes the files and stops the music, as the end of a program, an error or `END` does. The
string space is 52 KB from offset 2000h of DGROUP, so that `SADD` stays above `CALL ABSOLUTE`'s stack (D327).

**The IR** grows by what the parts need, and stays the compiler's: a runtime function for each statement and function
of the console, files, graphics and sound (`RBIR_RT_LIST_PARTS`, an INTEGER mask of the optional arguments given where
there are some, coordinates as DOUBLEs, records as LONGs with `RBIO_NONE` for none, a reference's width or record size
in its ARG), and four instructions: `ONERROR`, `RESUME`, `ONEVENT` and `EVENT`. `END` has a fourth kind, the end of the
module's code, and each statement in the table its `next`, where `RESUME NEXT` goes on. `PRINT`'s items go to the
console, which places them (D324); `PRINT #`, `WRITE #` and `INPUT #` to the files, an item a call (D325); `LPRINT` to
`LPT1:`, opened by the first, with `PRINT`'s zones and the width of `WIDTH LPRINT`. `FIELD`'s variables are forgotten by
the files when their frame or array goes away, so that `CLOSE` never empties freed memory. `VARPTR$` gives QBasic's
type byte and an index in a table of the variables it named, which `DRAW`'s and `PLAY`'s `X` and `=` read back. The
music clock advances from the console's clock at the statement marks while music plays.

**Errors**, as measured on QBasic 1.1 (`tests/unit/rbasic/programs/ERRS*.BAS`, `E*.BAS`, `KONERSUB`, `KRESSUB`):

- The handlers are the main module's. `ON ERROR GOTO` in a `SUB` names a label of the module (one of the `SUB` is Label
  not defined), and `RESUME` anywhere but the module is "Illegal in procedure or DEF FN". An error in a procedure runs
  the handler in the module's code with the procedures' frames kept; `RESUME` and `RESUME NEXT` go back into them,
  `RESUME label` leaves them.
- `RESUME NEXT` goes on with the statement after the one that failed: after an `IF`'s condition, with its `THEN`
  statements (block or single line); after `DO WHILE`'s, `WHILE`'s or `ON GOSUB`'s expression, with what follows in
  the code (the loop's body; past the `ON`); after `SELECT CASE`'s expression, past its `END SELECT`; after a `FOR`'s,
  into its body, the variable, limit and step not set (QBasic loops for ever there, and so does RBASIC).
- `RESUME` sets `ERR` to 0 and leaves `ERL`. `ERL` is the last line number before the statement in its own procedure,
  0 in a procedure without any. An error in the handler stops the program at it; `ON ERROR GOTO 0` in the handler
  stops it with the handler's error, at that statement; a handler that runs off the module's code is No RESUME, at its
  last statement; `RESUME` outside one is RESUME without error.

**Events**, measured with `EVTIMER`, `EVPLAY`, `EVARGS` and a program whose keys LEMU typed: an event of a trap that is
ON is taken at the next statement mark, as a `GOSUB` of its handler in the module that comes back to that statement,
which runs before any other event is taken; the event is held, as STOP, until its `RETURN`; a trap of another event may
come within it. STOP keeps an event that comes and takes it at ON; OFF loses it, and ON starts `ON TIMER`'s period
afresh. A key that `ON KEY` traps (ON or STOP) never reaches `INKEY$`. `SLEEP` ends at an event that will be taken, as
at a key typed after it. The arguments QBasic takes: `ON TIMER` 1 to 86400 seconds, `ON KEY` 1 to 25, 30 and 31
(`KEY(0)` for all), `ON PLAY` 1 to 32, `ON COM` 1 and 2 (`COM(1) ON` needs no open port), `ON STRIG` 0, 2, 4 and 6;
others are Illegal function call. `KEY 15` to 25 match a key's scan code and its Shift, Ctrl and Alt; the state of the
lock keys and whether a key is on the extended keyboard are not known from DOS64's keyboard and are not compared, and
the arrows of `KEY 11` to 14 are trapped whichever arrow keys typed them (QBasic, in QEMU, did not trap the grey ones).
`ON COM(n)` comes when more bytes wait at the open port than before.

`RANDOMIZE` alone asks "Random-number seed (-32768 to 32767)? ", then "? " after "Redo from start"; the INTEGER typed is
the generator's middle bits itself, where `RANDOMIZE n` mixes a DOUBLE's.

Not done: the hardware's statements (`PEEK`, `POKE`, `INP`, `OUT`, `CALL ABSOLUTE` and their kin, D327) are still
checked and stop with Advanced feature unavailable, as are `IOCTL`, `FILEATTR`, `ERDEV` and `UEVENT`.

### D334: RBASIC's manual: a guide by subjects, a generated reference, and appendices of messages and differences

2026-12-22. RBASIC's manual is `RBASIC.pdf`, made from `docs/rbasic/RBASIC.adoc` by `manual_rbasic` with M22's theme
(D273) and staged in `\DOS64\DOCS` for the DOCS package, as the other manuals are. It is one book, in the order Open
Watcom's language books keep: the guide first (what RBASIC is, starting it, the environment, the debugger, then the
language by subjects: its structure, the screen, graphics, sound, files and devices, the hardware model, errors,
events, running and compiling), then the reference, an entry for each statement and function, then the appendices of
the error messages and of every deliberate difference from QBasic 1.1. The guide's chapters never describe a keyword
in full: they say what a subject is and how its statements work together, and leave each keyword's syntax, arguments,
errors and example to its entry.

The reference is not written by hand: `docs/rbasic/reference.adoc` is written by the reference's generator from the
same source as RBASIC's help, so that the book and the help cannot disagree; the frame only includes it. The appendix
of messages follows `common/errors.h` and the checker's and the parser's messages, and the appendix of differences
lists what the decisions of RBASIC's parts (D320 to D329, and those after them) record as done otherwise than QBasic,
each in the reader's terms. Pictures of programs' output are taken on DOS64 in LEMU, as the User's Guide's are; those of
the environment and the debugger are taken from RBASIC's IDE itself.

The two appendices are not written by hand either, since D333's help has a page for each (ERRORS and DIFFERENCES)
that told the same in other words: those pages are marked `.appendix` and the generator writes each whole into its
appendix's file, its headings the appendix's sections, with two forms D333's text lacked, a list of terms (`.terms`,
shown in the help as an argument's term and text, in the manual as a list of terms) for the messages that have no
number and the differences' headings, so that the help and the book say the same with the same words. The generator
also refuses code written just before an apostrophe (`` `CONST`'s ``), which AsciiDoc prints as a curved quote and
an unclosed name. After the chapter on compiling, a chapter reads TANKS.BAS (D335), the example: how it is played, run
and compiled, and which parts of the language each part of the game shows.

### D335: TANKS.BAS, RBASIC's example: QBasic 1.1's language only, in \DOS64 beside RBASIC

2026-12-22. M26's example program is an artillery duel of our own, `apps/rbasic/examples/TANKS.BAS`, staged as
`\DOS64\TANKS.BAS`, beside `RBASIC.EXE` and where its help will be, as MS-DOS put QBasic's examples beside `QBASIC.EXE`
in `C:\DOS`; it is in the DOS64 package with RBASIC, and RBASIC's HELP topic names it. One file in `\DOS64` needs no
folder of its own; more examples would get `\DOS64\RBASIC\`.

- **QBasic 1.1's language and nothing more**, so that it shows what RBASIC runs and doubles as a check of RBASIC
  against QBasic: it is played on QBasic 1.1 in MS-DOS 6.22 before each change, and wherever RBASIC behaves otherwise
  the fault is RBASIC's, fixed there rather than worked around in the game.
- **The mouse through INT 33h**, as QBasic programs reach it: 51 bytes of 8086 code read from `DATA` into a string and
  run with `CALL ABSOLUTE`, after a look at INT 33h's vector with `PEEK`. Where machine code cannot run, the error is
  taken by `ON ERROR` and the game is played from the keyboard alone, which does everything the mouse does.
- **Time from `TIMER`**: a shell's flight takes the steps that the time since it was fired asks for, and pauses wait
  for `TIMER` to move, so the game plays at one speed on any machine, interpreted or compiled; foreground `SOUND`
  paces the explosions.
- **Commented to be read**, as the example a user learns from: what each `SUB` and `FUNCTION` does, and why for GET
  and PUT's masks, the machine code, the computer's search for its shot and the craters.

Its unit test, `tests/unit/rbasic/examples_tanks.cpp`, loads and checks it with the checker and plays a turn against
the computer in the interpreter on the host, with keys typed as the game waits for them; the LEMU scenario
`tests/lemu/m26-tanks` plays a round on DOS64. Played so on DOS64 in LEMU, with QEMU's PS/2 mouse through DOS64's
mouse driver, interpreted (`RBASIC /RUN TANKS`, against the computer) and compiled (`TANKS.EXE`, two players), it
showed the screens QBasic 1.1 showed: the title, the status, aiming from the keyboard and with the pointer, flights and
craters, the computer's answers, a tank blown up and the box of the round's winner with the score, the next round
started by the other tank, leaving the match and quitting; the speaker played the title's tune, the turn's tone, the
shot and the bursts. The interpreter draws the title in about 11 s in QEMU without acceleration, the compiled program
in under 2 s; the flights follow `TIMER`, so both play at one speed.

### D333: RBASIC's language reference: one source for its help and its manual, and a help engine the IDE draws

2026-12-22. RBASIC's help on the language and the reference half of its manual are one source, `apps/rbasic/ref/`:
text files, one topic after another, in a format of our own (`ref/FORMAT.md`), each topic a keyword's (its names,
title, kind, group, summary, syntax, arguments, description, result, errors by number, examples with the input they
read and the screen they leave, and links to the topics near it) or a page (the contents, Using Help, the keys, the
error messages, the scan codes, the characters, the language's pages, and how RBASIC differs from QBasic 1.1). Every
word is ours, written from what RBASIC does and what QBasic 1.1 was measured to do; QBasic's help is not copied, and
was looked at only for how it is organised and how it is navigated.

**One generator, three outputs.** `tools/rbasic/mkrbhelp.py` reads the topics, checks them, and writes:

- `RBASIC.HLP`, staged in `\DOS64` beside `RBASIC.EXE` when DOS64 is built: a header, a table of topics (title, body,
  flags), a table of every name a topic is found by, sorted for a binary search, and the bodies, in code page 437.
  A body is lines of a few kinds (a paragraph, a heading, an item, an argument or an error with its term, a line
  shown as it is, an index letter, an empty row) with links inline, so that the help lays it out for any width rather
  than storing it laid out; the contents come first and the pages before the keywords, the order Ctrl+F1 follows. The
  index and Keywords by Programming Task are made from the topics' titles and groups.
- The manual's Language Reference chapter (D334), `docs/rbasic/reference.adoc` and
  `docs/rbasic/reference/keywords.adoc`: an entry for each keyword topic in the form STYLE.adoc gives (Synopsis,
  Description, Returns, Errors, See Also, Example with what it produces, Systems), in alphabetical order. They are
  generated into the source tree, where the manual's sources are, and kept there; a unit test fails when they are not
  what the topics make. The help's pages are the help's: a page names the manual's chapter that tells the same
  (`language`, `messages`, `differences`), where the manual's links to it go, or none (the keys, the scan codes, the
  characters), and is then plain words in the manual; the generator fails when the chapter's anchor does not exist.
- For the unit tests, each example as a program, the lines it is typed and the screen it must show.

**What the build checks.** Every reserved word of the front end's keyword table (D320) is a name of some topic, every
link and "see also" names a topic, every error is one of `common/errors.h`'s numbers (the messages come from
`common/errors.c`, and the error list has each of them), and what the help shows as it is fits in 76 columns. Every
example is loaded, checked and run in the interpreter on the host, and must end without an error and with the screen
its topic shows: the help and the manual cannot show a program that does not work in RBASIC. An example of a
statement not yet joined to the interpreter is marked with the error it stops with, and the test fails once it runs,
so the mark goes.

**The help engine**, `apps/rbasic/help/` (`help.h`, prefix `rbh_`), is plain C without DOS64's calls, tested on the
host: it opens the file's bytes, finds a topic by name in any case, finds the topic of the word under the cursor (with
a `$` before it or a type suffix after it, two words that are one name together, `?` as PRINT, a name starting with FN
as DEF FN's), lays a topic out for a window's width with its links, and keeps the places Back goes to. The IDE draws
what it lays out. As QBasic 1.1 was measured to show its help: the window's frame titled "HELP: " and the topic's title,
a bar of `◄Contents►  ◄Index►  ◄Back►` on the topic's first row and a rule across its second, both scrolled with the
text, the text from the window's first column at 78 columns in 80, and links between ◄ and ► (11h and 10h), the markers
bright green and the link's text bright white. Shift+F1 shows Using Help, as QBasic 1.1 does, not the contents; Tab and
Shift+Tab go from link to link, a letter to the next link that starts with it, Enter or F1 follows a link, Alt+F1 goes
back through twenty places, Ctrl+F1 and Shift+Ctrl+F1 to the next and the previous topic. QBasic's index lists its
keywords as plain words that F1 looks up; RBASIC's lists them as links, under the same boxed letters, so that Tab,
Enter and the first letter reach them as anywhere else in the help. A topic is one page, its example and its "see
also" at its end, as QBasic 1.1's are.

### D330: RBASIC's IDE: QBasic 1.1's screen measured, an editor model apart, and programs run on a machine kept

2026-12-22. RBASIC starts its IDE, which is QBasic 1.1's as it was measured on MS-DOS 6.22 from dumps of the text
screen's cells and attributes: every menu, dialog and window was opened on QBasic and its places, sizes, words and
colours copied, and RBASIC's were compared with them in LEMU.

**Three parts.** `apps/rbasic/edit/` is the editor without its screen, plain C tested on the host: a view
(`rbe_view`) is a procedure of the program and its cursor, with the cursor's line held as text while it is typed and
committed when the cursor leaves it, through the front end (D320): parsed, put in the program, listed again; a syntax
error keeps the line as typed, the cursor on the error's column, as QBasic does; a `SUB` or `FUNCTION` line typed
anywhere but on its own procedure's header makes the procedure, its `END` line and an empty line between. Enter splits
and indents the new line as the one before; a selection across lines takes whole lines; find, cut, copy, paste, Ctrl+Y
and the WordStar keys are its functions. `edit/options.h` is RBASIC.INI, beside RBASIC.EXE as EDIT.INI is beside
EDIT.EXE: QBasic's display options and the syntax classes' colours. `apps/rbasic/ide/` is the screen, on lib/tui as
EDIT is, and only built for DOS64; `main.c` starts it. The mouse opens the menus, places the cursor, selects by
dragging, moves the scroll bars, zooms with the maximize arrow, and presses the status line's keys.

**The screen, as measured.** The menu bar's titles from column 3, two blanks apart, Help at the right; each menu's box
a column before its title's highlight, of its own width (lib/tui's menus size themselves to their items, as MS-DOS
EDIT's, so the IDE draws QBasic's with lib/tui's cells); the status line says what the highlighted item does. On 25
rows the View window takes rows 2 to 21 with its title centred and highlighted while active, the maximize arrow near its
right end, and while active its scroll bars (the vertical one's thumb where the cursor's line is among the view's
lines, a black cell on shades); the Immediate window's title on row 22 and its two lines below; the status line on row
25 with the keys and, from column 63, the cursor's line and column, `00001:001`. Split makes two View windows of ten
rows; Ctrl+F10 gives the active window every row between the menu bar and the status line. QBasic's dialogs have fields
in frames of their own on the dialog's grey, a line across above the buttons, and show their letters only with Alt:
the IDE gives lib/tui's dialogs a theme of those colours and draws the frames and lines with canvases. Message boxes
are QBasic's: the text two blanks from the sides at least, buttons of eight cells three apart, centred on the screen
unless that hides the cursor's line, at the bottom then. QBasic 1.1 has no list of recent files and its SUBs dialog
has no Move; RBASIC has neither.

**Colours (D329).** Each line is coloured by its tokens when Options, Display's Syntax Colors is checked; the line being
typed is parsed in a table of names of its own as it is drawn, so that its colours follow the typing without changing
the program's spellings, and shows no error until it is checked; a line with an error is the error's colour whole, as
its error is often past its end. The Display dialog lists QBasic's three items and the eleven classes, with sixteen
foreground colours, as the defaults need the bright ones.

**Running.** Start checks the program (D323) and shows the checker's error in the editor at its line and token; then
it makes a machine (D326) on DOS64's host (D328), with `rbd_host`'s `ide` set so that Ctrl+Break ends a wait instead of
RBASIC, and runs it. The output screen starts with what DOS showed, or what the last program left, as QBasic's does;
it is kept as cells after each run, for F4, for the next program and for DOS's screen when RBASIC ends (QBasic leaves
the output screen). A program that ends says "Press any key to continue" on its last row and goes back to the editor;
`SYSTEM` does the same from the editor and ends RBASIC after `/RUN` (both measured on QBasic 1.1). A run-time error goes
to the editor at its statement, highlighted as the current statement with its first token selected, and QBasic's
message.

**The debugger's way in.** The machine is kept after it stops: `rbi_run()` returns at `STOP`, at Ctrl+Break and when the
hook given to `rbi_set_hook()` returns true, and Continue (F5) runs it again from its statement while the program is
unchanged since it was made (a counter of the document's changes tells); Restart makes a new machine stopped before
the first statement. The hook is where Step (stop at the next mark), Procedure Step (stop at the next mark at the same
`rbi_depth()` or less), breakpoints (a set of statements, the marks' lines) and Trace On (show each statement, then go
on) will go, with the current statement shown as now; the Immediate window runs each line as a program of its own
today, and will be lowered against the stopped machine's slots (D319).

**Not done.** The help (F1, Shift+F1, the Help menu, Help Path's files) and the debugger's commands, which are shown
disabled; `/MBF` is accepted but the interpreter has no Microsoft binary format mode yet; printing goes to `LPT1:`
through the files' host and was not seen on paper.

**Ctrl+Break while a line is read** (measured on QBasic 1.1 in its IDE, Ctrl+Break sent as Ctrl+Scroll Lock, which
QEMU's Ctrl+Pause did not deliver). `INPUT` stops the program at itself, highlighted: its variables keep their values,
what was typed stays on the output screen with the cursor after it, without a new line, and F5 runs `INPUT` again,
whose prompt follows what was typed ("x? 123x? 5"). `LINE INPUT` and `RANDOMIZE`'s question stop it at the next
statement, nothing read, the cursor likewise left. Ctrl+C does the same there, while a running program, `INPUT$` and
`INKEY$` take it as `CHR$(3)`; `INPUT$` waits on through Ctrl+Break and the program stops after it, its characters
read; `SLEEP` ends. RBASIC's keyboard gives the IDE's waits `RBS_KEY_BREAK` once for each Ctrl+Break, in place of the
Enter it gave before: the line editor returns `RBS_BREAK` at it or at Ctrl+C, and the machine breaks before the
`INPUT`'s statement (as Continue runs it again) or at the next one; `INKEY$`, `INPUT$`, the `ON KEY` traps and `KYBD:`
never see it. A compiled program ends there, as Ctrl+Break ends it anywhere.

**Ctrl+Break during PLAY and SOUND** (measured on QBasic 1.1, in the IDE and with `/RUN` alike, the break early and
late, QEMU's speaker recorded). Ctrl+Break does not cut a foreground `PLAY` short: the program stops at the statement
after it, once it has queued its last note, as RBASIC already did; Ctrl+C is a key there, and the program runs on. The
notes still sounding and waiting then are heard to their end while the editor shows the stopped program: 7 of
`PLAY "T60 L2 CDEFGAB"`'s 7 half notes, and both tones of `SOUND 440, 36: SOUND 660, 36` (4.1 s) broken at 0.5 s.
RBASIC silenced the speaker as the editor came back, cutting the last note: `rbi_music_play_out()` now plays the
foreground music's queue out first (a note or two). Background music (MB), which QBasic plays on under its editor,
is left for the program, which plays it on when it continues. One measurement is not followed: four `SOUND`s of 2.9 s
broken during the fourth's wait sounded three tones, the fourth never, as if the `SOUND` that waited was dropped.

**The block in the top left corner** that a program run from the IDE showed while it played is ShowSounds's note (D237),
character 0Eh in black on grey, the kernel's overlay over a beep of half a second or longer (read from the kernel's
cells as drawn: 700Eh at row 0, column 0, while the cells held the program's text and the mouse's pointer was hidden).
It is the access aid at work, which now shows only once ACCESS turns it on (D237). The mouse's pointer is not on the
output screen: the IDE hides it there, as QBasic 1.1 does (measured with CuteMouse, moving the mouse while a program
ran).

### D331: RBASIC's compiler: its own x86-64 code on the interpreter's runtime, and RBRT.OVL with the program added

2026-12-22. D319's compiler is `apps/rbasic/comp/` (`comp.h`, prefix `rbx_`) and RBASIC's runtime, `RBRT.OVL`, is
every part of RBASIC a program runs with (the interpreter's machine, the runtime, the console, files, sound, graphics,
the hardware model and the DOS64 host) without the lines, the checker and the compiler, with its own entry,
`dos64/rbrt.c`, staged in `\DOS64\RBASIC\`.

**The section.** `rbx_compile()` makes a program section of a checked program: a header, the code, the IR the compiler
read (written as it is in memory, its counts and arrays), the offset of every IR instruction's code, and the names of
the source and its procedures, which a run-time error gives. `RBRT.OVL` reserves no section: Make EXE File adds the
section, named `.rbprog`, after the runtime's last, in the image's addresses and at the end of the file, sets the
image's size, the number of sections, the size of code and the checksum, and marks it code, executable and readable.
The image is always relocated (D019's loader), and nothing of the runtime moves, so none of its relocations change;
reserving a section in the middle of the image would have moved what follows it. `RBRT.OVL`'s entry finds the section
by its name in its own headers, refuses one of another version or of other structures' sizes, and runs it; without one
it says what it is. The code is position-independent and holds no address: it calls the runtime only through the table
it is given.

**The code.** The entry is `int entry(rbx_table *t)` by the System V convention, D319's, which the runtime's functions
are declared with too (`sysv_abi`): DOS64's programs are otherwise built with Microsoft's x64 convention, as PE32+
images are, and the host tests' with System V's. R15 holds the table, R14 the global
slots' cells, R13 the running procedure's cells, RBP its frame; a slot is a 16-byte cell, as in the interpreter, so
that the runtime reads the same cells. Each procedure's frame holds, from RSP, the arguments of the calls it makes
(the result's address and type, then each argument's address, as D323 passes them), its cells, the memory of its
fixed-length strings, records and array descriptors, and the runtime's record of the frame, which the interpreter's
runtime functions take for one of the interpreter's frames. The main module's cells are the machine's. RSP does not
move within a procedure, so the runtime can send the code back to any statement. What the code does itself:
numbers moved and converted with QBasic's rounding, SINGLE kept wide and rounded where it is stored (D321), INTEGER,
LONG, SINGLE and DOUBLE arithmetic, comparisons and logic in the general registers and SSE2, jumps, `ON ... GOTO`,
array elements and records' elements, and the calls of the program's procedures. Each has a fast path, and whatever
it cannot decide alone (an overflow, a division by zero, an infinity or a NaN, a subscript out of range, an array not
dimensioned) goes to an out-of-line stub that has the runtime run the whole instruction as the interpreter does, which
gives QBasic's result or error. Strings, `RT`'s functions, `DIM`, `READ`, `SWAP`, the math functions and the events'
statements are always calls of the runtime's EXEC with the instruction's index: the runtime reads the arguments from
the cells by the instruction's ARGs, as the interpreter does, so that a runtime function added to the IR needs nothing
in the compiler, and both run the same code for it.

**Statements, errors and events.** Each statement mark stores its number in the table: one instruction, which keeps a
run-time error's line, `ERL` and `RESUME` exact even after a jump into the middle of a loop, where D319 had marks
compile to nothing. Marks call the runtime only in programs with event traps or music, which it advances, as D319
asks, with `/D`, and in the tests, which count statements. Errors, `ON ERROR`'s handler, `RESUME`, `GOSUB`, `RETURN`,
`END` and events are the runtime's, following the interpreter's rules (D323, D326): it answers with where the code
goes on and the stack, frame and cells to jump with. An error's handler, or an event's, taken in a procedure runs the
main module's code with the main module's cells below the procedure's frame, which stays for `RESUME` and `RETURN`.
A frame that cannot be made (Out of stack space, at 2000 calls or when the stack runs low) is the caller's statement's
error. `RBRT.OVL` has a stack of 8 MB.

**Make EXE File** is `RBASIC /EXE [/D] file`, which checks the program as for running it and writes `NAME.EXE` beside
it, from `RBASIC\RBRT.OVL` beside `RBASIC.EXE`; the IDE's Run menu calls the same `rbx_make_exe_file()`. Of
QuickBASIC's options, error checking (`/E`, `/X`) and event trapping (`/V`, `/W`) need no switch: the compiler sees
whether the program has `ON ERROR` and `ON event`. `/D` is QuickBASIC's: INTEGER and LONG overflow and subscripts out
of range are errors, and Ctrl+Break is looked at every statement. Without it they wrap and go unchecked, and Ctrl+Break
is looked at when the program calls the runtime (printing, strings, the keyboard, files), once every 64 calls as at
the marks; conversions, divisions and
the statements' errors are errors always, as the x87 and QuickBASIC's runtime made them. A stand-alone program is the
only kind: there is no shared runtime to choose. A compiled program starts with DOS's screen and leaves the screen as
it is, without "Press any key to continue"; an error ends it with "message in line n of NAME.BAS" (and "of procedure"
in one), exit code 1; `COMMAND$` is its command line in capitals, as QuickBASIC's programs had it.

A compiled program contains `RBRT.OVL`, whose code is RBASIC's; D338 licenses it, and the code the compiler writes,
so that a compiled program can be given away under any terms. The runtime is named `RBRT.OVL`, not `.EXE`: it is a PE
image like any program, but it is never run by itself, only copied into the programs RBASIC compiles, and an `.OVL`
is what DOS calls such a file, which COMMAND.COM does not offer to run; started anyway, it says what it is.

Tested on the host: the suite of BASIC programs runs compiled, its section in executable memory with the runtime's
table, and gives QBasic's output with `/D`, and without it where nothing overflows; 300 programs of random arithmetic
on every type, operator and conversion, their errors taken by a handler that goes on, give what the interpreter gives;
a loop of arithmetic, array elements and a `FUNCTION` called 100,000 times leaves only `PRINT`'s calls to the runtime;
the IR is read back from a section as it was; the image is written into a runtime's PE32+ headers and the program runs
from it. On DOS64 in LEMU, `RBASIC /EXE` made executables of the suite's `SORT`, `ERRS2` (errors in `SUB`s and
`FUNCTION`s with `RESUME` and `RESUME NEXT`), `EDIVZ` (an error that ends the program), `FILES1` (sequential files)
and `EVTIMER` (`ON TIMER`, `SLEEP` woken by it, `TIMER STOP` and `OFF`), which gave the suite's outputs from the
prompt, and of a `SCREEN 12` program whose screen was the interpreter's, pixel for pixel; `/D` stopped a loop at
Ctrl+Break. A loop of 2,000,000 passes of LONG and DOUBLE arithmetic and `MOD` took 16.04 s interpreted, 0.22 s
compiled and 1.75 s compiled with `/D`, in QEMU without acceleration. The whole suite is compiled on DOS64 by a LEMU
scenario, `tests/lemu/m26-suite`: each program made with `RBASIC /EXE` (all but the nine whose errors only `/D`
catches) and with `/EXE /D`, run from a batch file, `KEYSTACK` typing what `INPUT` reads, and the screen it leaves read
back by a compiled `SAVESCR.BAS` with `SCREEN()`, as a compiled program starts with the screen DOS showed; its run-time
error goes to a file, as RBRT.OVL writes it to standard output. All 261 runs give QBasic's output but `DRAWPLAY`'s,
whose `PLAY(0)` just after a `PLAY` in the background mostly finds the notes played: a tick of `TIMER`, which the
music's clock follows, passes between the two, most likely in the display's deferred change from `SCREEN 1` back to
`SCREEN 0`; a statement between them that reads `TIMER` avoids it. `HWCALL`'s mouse reset gives 3 buttons for the VM's
mouse, 2 for the one QBasic was measured with.

### D338: RBASIC's runtime and code generator are Apache-2.0 WITH LLVM-exception, so compiled programs are the author's

**Decision:** what RBASIC copies into the programs it compiles is licensed Apache-2.0 WITH LLVM-exception, as the
SDK's runtime is (D027), instead of GPL-3.0-or-later: the parts `RBRT.OVL` is built from (`common/`, `runtime/`,
`graphics/`, `screen/`, `io/`, `sound/`, `hw/`, `ir/`, `interp/`, `dos64/` but `qbasic.c`, `comp/crt.c` and
`comp/image.c`, with the three headers of `front/` they read), and the whole of `comp/`, whose generator writes its
code into every program. The rest of RBASIC (the lines, the checker, the IDE, its editor and help, `main.c` and
`QBASIC.COM`) stays GPL-3.0-or-later; RBASIC.EXE, which holds both, is GPL-3.0-or-later as a whole, which Apache-2.0
allows. `apps/rbasic/CMakeLists.txt` lists the files and fails the configuration when one of them carries another
license, so a part added to the runtime later cannot bring the GPL into compiled programs unnoticed. The DOS64
package lists the runtime's license as "RBASIC runtime", with LLVM's text.

**Why:** a compiled program is `RBRT.OVL` with the program added (D331). Under the GPL alone, every program compiled
with RBASIC would have to be given away under the GPL with its source, which QuickBASIC's and every other BASIC
compiler's users never had to do. GCC solves it with its runtime library exception, but that text is written for
GCC and may not be changed; LLVM's exception is written for the same case (runtime code embedded in a compiled
program needs no notice and no license of the program's), is the one the SDK's runtime already uses, and needs no
text of DOS64's own. The user chose it. Every file changed is the project's own, written for DOS64.

### D332: RBASIC's interpreter joined to the model of the PC, and made fast

2026-12-22. The hardware's statements and functions now run in the interpreter on the model of D327.

**Lowering.** `PEEK`, `POKE`, `DEF SEG`, `INP`, `OUT`, `WAIT`, `BLOAD`, `BSAVE`, `STICK`, `STRIG` and `PEN` are runtime
functions of the IR whose offsets, ports, values and segments are LONGs, so that the model gives QBasic's Overflow
beyond -32768 to 65535. `VARPTR` and `VARSEG` take two references: the variable, record or array that holds what they
name, which the checker notes as it lowers any variable (`rbc_ctx`'s `holder`), then the variable, element or record's
element; the machine gives the model the holder's whole storage as one block (an array's elements, a record's bytes,
a string's descriptor) and the offset of the value in it, so that an element's `VARPTR` is its place in its array's
segment, as in QBasic. `CALL ABSOLUTE` is QBasic's when the program has no procedure named `ABSOLUTE`: each argument
is such a pair, a variable by reference or an expression (a variable in parentheses too) in a temporary of its own
type, then the offset. `VARPTR`, `VARSEG` and `SADD` are INTEGERs, as measured (QBasic's `SADD(t$) + 32767` overflows):
an offset from 8000h on is negative. `VARPTR$` gives QBasic's type byte and `VARPTR`, and `DRAW`'s and `PLAY`'s `X` and
`=` find the variable by that offset.

**The machine.** It makes the model with its console and its string space, whose origin is 2000h of DGROUP (D326). A
block leaves the model when its storage goes: an array's at `ERASE`, `REDIM` and its frame's end, a frame's variables
at its return, by the range of addresses, which also takes the blocks `VARPTR$` made of single elements. After each
drawing statement (`CLS`, `PSET`, `LINE`, `CIRCLE`, `PAINT`, `VIEW`, `GET`, `PUT`, `DRAW`, `PCOPY`) it calls
`rbhw_graphics_used`; at the marks where `ON STRIG` is on it calls `rbhw_poll` and takes the model's events as well as
the host's. Ctrl+Break in `WAIT` or in `CALL ABSOLUTE`'s code stops the program at the next mark. `rbi_host` grows by
the model's `rbhw_env`: its clock, the keyboard's shift flags and last scan code, Ctrl+Break, the joystick, the mouse
and the speaker; the machine puts its own keyboard in front (the model's `key_peek` sees the keys the machine keeps,
its `flush_keys` empties them) and the sound's output is the speaker when the host gives none. `rbi_hw()` gives the
model to whoever shows the screen.

**Measured on QBasic 1.1** in MS-DOS 6.22 on QEMU with CuteMouse, the programs of the suite `HWPEEK` (the BIOS's data,
B800h and A000h, the keyboard's flags written), `HWVAR` (`VARPTR`, `VARSEG` and `SADD` with `POKE` into INTEGERs,
LONGs, SINGLEs, DOUBLEs, strings, arrays and records, a string's length shortened by `POKE`), `HWBLOAD` (an array and
the text screen saved and loaded, the file's header), `HWOUT` (the DAC and the VGA's registers through `OUT` and `INP`
in SCREEN 13, 12 and 0) and `HWCALL` (a routine's arguments, by reference, in parentheses and an array's element, and
INT 33h's reset, position and move with a mouse of two buttons). QEMU's VGA reads its PEL mask, 3C6h, as 0, where a
VGA reads the mask, FFh, which the model gives; the suite leaves it out. QBasic itself reports "String space corrupt"
when it leaves after a program shortened a string by `POKE`, which RBASIC does not.

**Music while the program waits.** QBasic's timer interrupt plays the background queue whatever the program does: on
QBasic 1.1, with QEMU's speaker recorded, `SOUND 440, 36 : SLEEP 3` sounded 2.06 s during the `SLEEP`, and
`PLAY "MB T120 L2 CDEFGABC"` followed by the program's end played its 8.2 s while "Press any key to continue" waited.
The machine's music advances at the statement marks (D326) and now in its waits too: `SLEEP` waits in steps of 50 ms
while music plays, advancing it from the console's clock between them, and goes on with one wait once the queue is
empty; the keyboard's wait (`INPUT`, `LINE INPUT`, `INPUT$`) looks at the keyboard every 10 ms while music plays.
`END` and the end of the module's code play the queue to its end before the program ends, as the host's "Press any key
to continue" comes after the machine; `SYSTEM` and errors stop it at once.

**Speed.** A four-statement loop ran about 450,000 statements a second on DOS64 in LEMU, about 15 million on the host.
Measured with callgrind on the host, the time went to the runtime's general numbers: each `BIN` made two `rbrt_num`s,
converted them to the operator's type and back with `rbrt_convert`, and each operand went through `rbi_addr`; a
procedure's call allocated its frame and cells and walked every file for `FIELD`'s variables at its return. The
machine now keeps beside each procedure's code a byte an instruction, its fast form (`interp/fast.c`), chosen once
when the machine is made: the loop runs the forms in a switch of their own with the frame's code and cells in locals,
and only the other instructions on the general path. The fast forms are the statement mark, jumps on an INTEGER, the
constants, moves between numbers of the same or of the common types, an element of one dimension, a record's
element, `LEN`, and + - * AND OR XOR and the comparisons of INTEGERs and LONGs, + - * / and the comparisons of SINGLEs
and DOUBLEs being computed. Each gives what the general path gives in every case (the same Overflow, Division by
zero, rounding to SINGLE, and no negative zero), which the suite and tests of the fast forms' errors show; the IR is
unchanged, so the compiler is not concerned. A procedure without strings, records or arrays keeps its cells from one
return for its next call, frames are kept for the next calls, and the files are looked at for `FIELD` only once a
`FIELD` ran. The hook is still called at each mark when the host sets one; the events' check is a test of flags.

On DOS64 that alone changed little: profiled in LEMU, the guest was idle three quarters of the time, and a build whose
statements never looked at the clock ran five times faster. `rbd_poll()` called `dos64_ticks()` every 64 statements
and showed the text page 60 times a second whether it changed or not, and DOS64 draws the cells anew when told to.
The clock is now looked at about once a millisecond (the statements between two looks double while it has not moved
and halve when it moved more than two), and a text page and cursor that did not change since they were last shown are
not shown again; a graphics page is still shown 60 times a second. A loop that prints a counter at each turn still
shows it moving while it runs.

**Compiled programs** run the hardware's statements through the same runtime functions, and `comp/crt.c` does at its
marks and frames what the interpreter does: it polls the model's devices now and then, gives back the blocks of a
frame's cells and of an array when they go, and plays the background music to its end at `END`. `rbhw_graphics_used`
is called from `rbi_runtime()` itself after a drawing function, so that both have it. The suite's `HW` programs give
QBasic's output compiled too, with and without `/D`.

In SCREEN 0 the model's attribute controller follows `PALETTE` too: its 16 registers take the console's text palette,
EGA colours 0 to 63, as QBasic sets them (qbasic/PALTEXT.BAS), so that `INP(&H3C1)` reads them back and `rbhw_rgb`
shows them.

**More faults, measured on QBasic 1.1:**

- An array may not take a constant's name, whatever its case or suffix: `CONST GRASS = 2` then `DIM SHARED
  Grass(0 TO 9)` is Duplicate definition at the `DIM`.
- `DECLARE` is checked against the procedure the program has: a `FUNCTION` whose type differs from what the
  `DECLARE` gave it, by its suffix or the `DEFtype` in force there (`DECLARE FUNCTION F (a)` then `DEFINT A-Z`), is
  Duplicate definition at its `FUNCTION` line; a parameter of another type, or one marked `BYVAL` (which QBasic keeps
  for procedures in other languages), is Parameter type mismatch at the `DECLARE`; `AS ANY` checks nothing, the
  procedure's own parameter deciding as at any call (a string passed to a SINGLE is Type mismatch at the call). A
  `DECLARE` of a procedure the program does not have says nothing until it is called, and one with another number
  of parameters is Argument-count mismatch, which was not measured.
- `LSET` between records copies the bytes the smaller of the two holds and leaves the rest of the target as it was
  (a record of a 2-byte string set from one of an INTEGER and a 3-byte string takes the INTEGER's bytes), lowered to
  a `MOV` of records of that size; `RSET` between records is Type mismatch.
- `FRE(-1)` is the room left for arrays and `FRE(-2)` the stack left, as QBasic gives them; other numbers and strings
  give the string space's free bytes. RBASIC's arrays are not in a PC's memory, so `FRE(-1)` counts down from 160102
  the bytes of the arrays of numbers, records and fixed-length strings that exist, in QBasic's layout: QBasic 1.1
  gave 140102 with an INTEGER array of 10000 elements, and 8000 bytes fewer after `REDIM` of 1000 DOUBLEs. RBASIC's
  procedures take no QBasic stack, so `FRE(-2)` is always 1048, what QBasic gave at every depth of a recursion (1052
  in another program).

### D336: RBASIC's help window and debugger: QBasic 1.1's measured, on models tested on the host

2026-12-22. D330 left the help and the debugger to later work; this is how the IDE does them. Every screen was measured
on QBasic 1.1 in MS-DOS 6.22 from dumps of the text screen's cells and attributes (T2.BAS, a module that calls a SUB in
a loop, was the program), and RBASIC's were compared with them on DOS64 in LEMU.

**Two models apart from the screen.** As `edit/edit.h` is the editor without its screen, `edit/helpview.h`
(`rbe_help_*`) is the help window's topic, cursor, selection and history on `help/help.h`, and `edit/debug.h`
(`rbe_debug_*`) the breakpoints, where Step and Procedure Step stop, and the Immediate window's lines in a stopped
program. Both are plain C tested on the host, with the generated `RBASIC.HLP` and the interpreter; `ide/help.c` and
`ide/run.c` draw them and give them the keys.

**The help window, as measured.** It opens above the other windows: on 25 rows its title is on row 2 and its text on
rows 3 to 21, each View window keeps its title and one row and the Immediate window its title alone, as F1 left them in
QBasic (opened from the Help menu QBasic gave the Immediate window its row back; RBASIC keeps one layout). Its text is
grey on black from the window's first column; the links' arrows are bright green and their text grey, headings bright
white, and the bar's link to the topic shown (Index in the index) bright white whole. F1 on a keyword shows its topic
and leaves the cursor in the View window; on a word that is no keyword it does nothing, as QBasic 1.1 has no help on a
program's names. Shift+F1 and the Help menu (Index, Contents, Topic: with the word at the cursor, Using Help) make the
help window active: its title highlighted, a vertical scroll bar alone, and the status line `<Shift+F1=Help> <F6=Window>
<Esc=Cancel> <Ctrl+F1=Next> <Alt+F1=Back>` with an empty place. F6 goes from the View windows to the Immediate window
and then to the help window; Esc closes it and goes back to a View window, even from the Immediate window. A topic is
shown from its top with the cursor on its first link's first letter; Tab, Shift+Tab and a letter put the cursor on a
link, one out of sight on the window's sixth row (QBasic's index shows P's box above PAINT); Enter or F1 follows it, or
looks up the word under the cursor; Alt+F1 goes back through twenty topics, each from its top again (not where it was
left, as D333's history allowed: QBasic does not). The arrows, PgUp and PgDn move the cursor, and Shift with them
selects, whole rows across rows; Edit, Copy (Ctrl+Ins) copies the selection without the links' arrows or the rows'
trailing blanks, for Shift+Ins in the program. The right mouse button on a word or a link is F1, as in QBasic.
`RBASIC.HLP` is looked for in Options, Help Path's directories, beside `RBASIC.EXE`, then in the current directory;
missing, it is QBasic's message with RBASIC's file's name, Retry and Cancel. A message box's Help button shows the error
messages' page for a run-time error's message and the contents otherwise; the dialogs' Help buttons say that the manual
tells of them, as RBASIC's help is on the language and not on the environment.

**Make EXE File and COMMAND$.** QBasic 1.1's Run menu has Start, Restart and Continue alone (measured), and QBasic 1.1
has no `COMMAND$` (D331 gives RBASIC QuickBASIC's). RBASIC's Run menu adds QuickBASIC 4.5's two items after them, Modify
COMMAND$... and, after a line, Make EXE File...; the other items of QuickBASIC's (Make Library, Set Main Module) have
nothing to do in RBASIC. Modify COMMAND$ sets, in capitals, what `COMMAND$` gives the programs run from the IDE; it
starts as what follows the program's name on RBASIC's command line (`RBASIC /RUN REPORT MARCH` gives `MARCH`), so that
the words after the file are the program's, as QuickBASIC's `/CMD` gave them, and no longer "Too many parameters". Make
EXE File's dialog is QuickBASIC 4.5's less what RBASIC has no use for: the EXE File Name, the program's with `.EXE`, and
one check box, Produce Debug Code, which is `/D` (D331's overflow and subscript checks and Ctrl+Break at every
statement), with two lines that say so, since the name means less than in QuickBASIC; there is no choice of a run-time
module, as a stand-alone executable is the only kind. Its buttons are Make EXE, Make EXE and Exit, Cancel and Help. An
untitled program is saved first, as errors in the executable name its source. The program is checked as Start checks it,
its error shown at its line, and `rbx_make_exe_file()` writes the executable from `RBASIC\RBRT.OVL` beside `RBASIC.EXE`,
as `RBASIC /EXE` does; a message box says it was made, with `/EXE`'s words, or why it was not (QuickBASIC showed its
compiler's and linker's output instead).

**Stepping, as measured.** The interpreter's hook (D330) asks `rbe_debug_stop()` at every statement mark, with the
mark's line and `rbi_depth()`. QBasic 1.1 stepped T2.BAS so: the first F8 shows the first executable statement (past
`DECLARE`) highlighted without running it; each F8 then runs one, into a `SUB` at its first statement in the SUB's view,
`END SUB` and `NEXT` being statements of their own; F10 runs a `CALL` whole; F5 runs to a breakpoint. RBASIC's marks
stop where QBasic's did, which `tests/unit/rbasic/edit_debug_tests.cpp` checks. The current statement is QBasic's
colour, 1Fh, from its first column to the one after it (QBasic highlights the blank or colon that follows); a
breakpoint's line is the breakpoint colour, 47h, across the whole window, and the current statement on it 4Fh, the
current statement's foreground on the breakpoint's background. With the syntax colours (D329), whose keywords are the
current statement's bright white, the current statement keeps its colours on a background of its own: the current
statement colour's when it differs from Normal Text's, dark grey for QBasic's default. A breakpoint is a line of the
program (its parsed line, so that it follows the line when lines are put before it) and stops a running program when it
comes to the line, not at each statement of a loop within the line; breakpoints of lines deleted are forgotten before
each run. While a program is stopped the status line is `<Shift+F1=Help> <F5=Continue> <F9=Toggle Bkpt> <F8=Step>`, and
its keys are buttons for the mouse. Set Next Statement takes the statement of the cursor's line at or before the cursor,
in the procedure that is running (`rbi_set_stmt()` refuses another, with RBASIC's message). Trace On is a bullet in the
Debug menu; while it is on, each statement of a running program in a text mode is drawn highlighted in the editor before
it runs, and the output screen put back, as QBasic shows a trace. F10 is Procedure Step, as in QBasic 1.1, and no longer
opens the menus, which Alt does. An edited program does not go on where it stopped: F5, F8 and F10 start it again
(QBasic 1.1 kept going after most edits; edit and continue is a task of its own).

**The Immediate window in a stopped program.** QBasic 1.1 runs a line typed there among the stopped program's variables:
measured at `NEXT` in the module, `PRINT i%; x` gave the loop's counter and 0, and `i% = 2` changed the loop; stopped in
the SUB, `n% = 9: y = 7` and `PRINT n%; y; x; i%` gave ` 9  7  0  0`, the SUB's own variables, and the argument passed
by reference changed the caller's counter. D319 foresaw the line lowered against the machine's slots; RBASIC does it
without a checker of its own for the window: `rbe_debug_immediate()` puts the line at the end of the procedure the
program stopped in (before `END SUB`), and a `STOP` after it, checks the whole program again, and verifies that every
slot of the stopped program kept its number, the module's and each procedure's, which holds since the checker numbers
slots in the order it meets them; then `rbi_immediate()` runs the line's statements in the stopped frame with the new
program, its fast forms and its spare cells, the cells of the line's own slots and temporaries added for its time, and
everything put back after it, strings moved with their owners. The line's errors are shown and leave the program stopped
where it was; `ON ERROR` does not take them; a `CALL` runs whole; `END` ends the program; Ctrl+Break stops a line that
loops. A variable new to the module of a program with `SUB`s or `FUNCTION`s moves the slots of the procedures' `STATIC`
and `SHARED` variables, so it cannot run in the stopped program: RBASIC says so (QBasic's answer was not measured).
Stopped inside a `DEF FN`, the line runs as a program of its own. A line that writes on the screen shows the output
screen and "Press any key to continue", and one that does not leaves the editor as it is, as QBasic 1.1 did after
`PRINT` and after an assignment; without a stopped program the line still runs as a program of its own.

**What the IDE's other parts gained.** QBasic 1.1 indents the lines selected with Tab and takes the indentation away
with Shift+Tab (`rbe_indent()`, a tab stop of Options, Display, 8 by default); Alt+Plus and Alt+Minus make the active
window a row taller or shorter, the row taken from or given to the window below it (`edit/layout.h`, the Immediate
window keeping its title at least and ten rows at most); "Press any key to continue" goes on the page that shows, also
after `SCREEN 0, , 1, 0` (`edit/output.h`); a message box's buttons take their first letters, as N for No in "Save it
now?"; and Make EXE File compiles with `/MBF` when RBASIC was started with it.

**Tested.** The models on the host: the help window with the generated `RBASIC.HLP`, the debugger and the Immediate
window with the interpreter on the program QBasic 1.1 was measured with, the layout, the indentation and the prompt. The
IDE on DOS64 in LEMU by `tests/lemu/m26-ide`, which wrote, opened, edited, ran, debugged and compiled a program and took
the manual's pictures of the environment.
### D339: RBASIC's last statements of QBasic 1.1, as QBasic ran them

**Context.** RBASIC still refused with Advanced feature unavailable `IOCTL`, `IOCTL$`, `FILEATTR`, `ERDEV`, `ERDEV$`,
`SETMEM`, user events, `CLEAR`, `RUN` and `CHAIN`, and never said String space corrupt. Each was measured on QBasic 1.1
under MS-DOS 6.22 (QBASIC /RUN of programs writing what they saw to a file, then the suite's programs read off the
screen), and RBASIC does what was measured.

**Decision.**

- `IOCTL` and `IOCTL$` fail with Illegal function call on every open number (files, `SCRN:`, `KYBD:`, `CONS:`,
  `LPT1:`, `COM1:`, `CON`, `PRN`, `NUL`, a working printer too), Bad file name or number on another: no driver QBasic
  opens takes control strings. `FILEATTR` is a LONG: mode 1, 2, 4, 8 or 32, and as handle the one DOS would have given,
  the lowest free from 5 among files and printers (QBasic opens those through DOS), 0 for `SCRN:`, `KYBD:`, `CONS:` and
  `COMn:`; another attribute is Illegal function call. `io/attr.c` keeps the handle in the file (`dos_handle`).
- `ERDEV` and `ERDEV$` stay 0 and empty through every file and disk error measured (File not found, Path not found,
  Path/File access error, a drive with no disk, which QBasic reported as Path not found) and `ERROR n`. The one device
  error that set them is a printer port the PC does not have (`OPEN "LPTn:"` or `LPRINT`: Device unavailable): `ERDEV`
  1 and four bytes of `ERDEV$` that name nothing, which RBASIC fills with the port's name. `io` notes it
  (`rbio_device_error`).
- `SETMEM` moves a far heap's top by paragraphs, never above its start and never so low that `FRE(-1)` falls under
  1030; there the top is rounded up to a paragraph, and what the rounding takes stays lost to arrays. The heap is
  `FRE(-1)` and 5170 bytes (a program with a file open showed 9184: the file's buffer is in the heap, which RBASIC does
  not model). QBasic counts arrays in paragraphs: `REDIM` of 1001 DOUBLEs took 8016 bytes, so `rbi_far_size` rounds.
- User events: QBasic 1.1 checks `ON UEVENT` and `UEVENT ON`, `OFF` and `STOP`, and each stops with a trappable
  Advanced feature unavailable when it runs. RBASIC keeps doing so, now on purpose.
- String space corrupt: a `POKE` that lengthens or shortens a descriptor, changes its address, or writes the two bytes
  before a string's characters lets QBasic go on until `FRE("")` (or `FRE` of a number but -1 and -2) moves the
  strings; then it prints the message and quits, untrappable. A length put back first leaves the strings whole; a loop
  of 20000 allocations found nothing. The model of the PC lets a length change within its block, notes what it cannot
  show (`strings_poked`), and `FRE` asks it and `rbrt_heap_intact`, which checks every live block against its
  descriptor; the machine stops with `RBI_ERR_STRING_SPACE_CORRUPT`, which `ON ERROR` does not take.
- `CLEAR` empties every variable in place (numbers 0, strings empty, fixed-length strings and records zero bytes,
  `$STATIC` arrays zeros, dynamic ones erased), closes the files, forgets the traps, `ON ERROR` and the `GOSUB`s
  (a `RETURN` after it is RETURN without GOSUB), and is Illegal function call in a procedure. Its stack size makes
  `FRE(-2)` the size less 56 (as the suite's program showed; another showed 80); a negative one is Out of stack space,
  one past 32767 Overflow (QBasic said Out of data space at 32767, which RBASIC does not model).
- `RUN [line]` leaves the procedures, clears as `CLEAR` does and starts the main module again at its first instruction
  or the line's, `DATA` from its first item. `RUN file$` and `CHAIN file$` load another program through `rbi_host`'s
  `load` callback, which reads, checks and keeps it; the machine then lets the old program go (its frames, cells and
  tables) and runs the new one in its place, its console, files (closed by `RUN`), sound and model kept. `CHAIN` hands
  on the variables `COMMON` names by their places where both programs' types agree, a whole array included: the checker
  lists `COMMON`'s global slots in `rbir_program`'s `common`. A file that is not there is a trappable File not found.
- The runtime functions of `CLEAR`, `RUN` and `CHAIN` return `RBI_DO_CLEAR`, `RBI_DO_RUN` and `RBI_DO_CHAIN`, which
  the interpreter's loop and compiled programs' `fn_exec` and `fn_raise` act on where they handle errors: they own the
  frames and the `GOSUB` stack. A compiled program cannot load another, so its `CHAIN` and `RUN file$` are Advanced
  feature unavailable, and the compiled suite skips the programs that use them.

**Consequences.** The reference's last pending examples run. The IDE and `RBASIC /RUN` do not give `load` yet: a task
of M26 has them load the chained program into the editor, as QBasic does, and show its statements through
`rbi_program()`.

### D340: RBASIC's edit and continue: QBasic 1.1's rules measured, the machine moved to the program checked again

2026-12-22. D336 left an edited program to start again. QBasic 1.1 lets a stopped program go on after most edits, so
RBASIC does, with the rules measured on QBasic 1.1 in MS-DOS 6.22 (programs stopped by `STOP` in the module, in a `SUB`,
in a `SUB` called from a `GOSUB` routine; each edit made, the line left, and F5 pressed).

**What QBasic 1.1 does, as measured.** The question comes when the line is left (or deleted with Ctrl+Y, the line shown
selected), not at F5: a message box "You will have to restart your program after this edit. Proceed anyway?" with OK,
Cancel and Help, 76 columns wide on 25 rows. OK keeps the edit and ends the program (the status line shows `<F5=Run>`
again, and F5 starts it from its first line); Cancel puts the line back as it was (a line being put in stays an empty
line) and the program stays stopped. It went on, with its variables, after: an expression changed; lines put in before
or after the current statement (one put just after a `STOP` runs next); the current statement's line deleted (it went on
with the next) or changed (it ran the new line from its start); a new variable, in the module of a program with a `SUB`
too, and in the `SUB` it stopped in; `DIM b(5)` put in; a label put in or deleted; `STATIC` and `SHARED` put in a `SUB`;
`TYPE` begun; the `FOR` line of the loop it was in changed (the loop kept its old limit); `NEXT i` changed to `NEXT`;
lines of a `SUB` not running, and of the one running; the line after a `GOSUB` routine's `CALL` it was in. It asked
after: a `DIM` changed or deleted, `DIM ... AS ...` put in (array or not), `CONST` put in or changed, `DEF FN` put in,
`DEFINT` put in, `DATA` changed, `COMMON SHARED` changed, a `SUB`'s parameters changed, a `SUB` made, the line of the
`CALL` the program was in, and the `GOSUB` line it was to come back to.

**How RBASIC does it.** Three parts, each tested on the host with QBasic's outcomes (`edit_cont_tests.cpp`,
`edit_journal_tests.cpp`):

- `edit/cont.h`: a snapshot of the program's listed lines is taken when the machine is made; after an edit the program
  is checked again (D323) and `rbe_cont_plan()` compares the two by their text, procedure by procedure (the longest
  common lines, the lines between paired as changed). A line changed, put in or taken away that holds `CONST`, `DEF FN`,
  a `DEF`type, `COMMON`, `DATA`, `DECLARE`, `OPTION BASE`, a `SUB` or `FUNCTION` line, or a `DIM` (but one put in
  without `AS`), a procedure made or gone, parameters changed, or a variable kept with another type, size or `$STATIC`
  bounds, is a restart, as QBasic's. Otherwise the plan maps the IR: procedures by their kinds and names; old statements
  on lines kept to the new ones by their places in the line; variables by name, suffix and arrayness (the k-th of a name
  to the k-th, as the checker's slot numbers move when a variable is new); a `FOR`'s and `SELECT CASE`'s hidden slots by
  the statement that sets them, so that a loop keeps its limit and step; and the temporaries a statement kept passes to
  a procedure or takes a function's result in, by their places in its code.
- `interp/interp.h`'s `rbi_remap_program()` (added alone, D326's machine unchanged otherwise): every frame's cells made
  for the new program and the mapped values moved into them (strings with their owners, arrays' descriptors, records'
  and fixed-length strings' bytes), the addresses passed by reference and a function's result slot moved with them,
  `VARPTR$`'s names too; then the frames' procedures and statements, where each `CALL` and `GOSUB` comes back (just
  after the instruction of its statement that made it, so its own line must be kept), event returns, `ON ERROR`'s and
  the traps' handlers (through the new program's `ON ERROR` and `ON event` instructions that name them) and the
  statement `RESUME` would go back to. The place the machine stopped at follows its statement (after a `STOP`, to what
  follows the `STOP` in the new code), the start of its line when the line changed, the next statement when it went.
  When a place to come back to is on a changed line it refuses, the machine as it was: that is the question too.
  `FIELD`'s variables whose cells moved are forgotten, as `rbi_immediate()` forgets them.
- `edit/edit.h`'s journal: while a program is stopped, every change the editor makes to the program's lines (and a
  procedure it makes) is noted, so that Cancel takes the edit back; the IDE's Change notes its replacements too, and
  deleting a `SUB` from the SUBs dialog asks QBasic's question first.

The IDE checks after each key or command that changed a stopped program (`ide_after_edit()`): moved, the current
statement is marked again where it is now; a check error waits (the program may be half typed) and F5 shows it;
otherwise QBasic's question. RBASIC differs where QBasic's editor does: QBasic changes the line the cursor was on when
Enter splits it at its first column, so the new text there ran before the `STOP` that moved down, where RBASIC puts a
new line in before the `STOP`, which the program then does not run.

**CHAIN and RUN file$ in the IDE (D339's task).** `ide/run.c` gives `rbi_host`'s `load`: the file (`.BAS` added to a
name without an extension) is read and parsed; when the program in the editor was changed, "Loaded file is not saved.
Save it now?" is asked over the editor, as QBasic 1.1 asked it when its `CHAIN` ran (measured); Yes saves, No goes on,
and Cancel returns `RBI_LOAD_CANCELLED`, a value added to the interpreter for it, which breaks the machine before its
`CHAIN`, resumable as at a breakpoint (QBasic stayed stopped there). The program loaded becomes the editor's, as File,
Open makes it (its title in the View window, as QBasic showed CB.BAS after `CHAIN "CB"`), is checked, and its IR given
to the machine; the IR left is kept until the machine goes, as the machine frees its cells after the load. Restart and
Shift+F5 then start the chained program, as QBasic's did. A chained program with a syntax error is shown at its error,
as Start shows one. The IDE shows statements of the program the machine runs through `rbi_program()`: errors, the
current statement, breakpoints, Set Next Statement and the Immediate window.

### D341: AHCI commands wait 30 seconds, by the HPET, and a timeout resets the port and tries again

2026-12-22. A write of 1929 sectors failed with "Not ready writing drive C" while another agent compiled programs on
DOS64 in QEMU without acceleration, on a busy host: the port gave each command 5 seconds, counted in timer ticks, and
QEMU took longer to write the megabyte to the host's file. Real disks take long too: a disk spinning up, a busy SSD
collecting its garbage, a USB-SATA bridge. A slow disk must not make DOS fail a write.

- **How long.** Reads, writes and flushes of a disk, and CD commands, are given 30 seconds, as Linux's SCSI disk and CD
  drivers give theirs; IDENTIFY and SMART, which only a disk spinning up holds, 10 seconds. The ATA specification sets
  no limit, and AHCI 1.3.1 leaves the timeout to software.
- **Counted by what.** By the HPET's counter, read directly (`ahci_milliseconds()`), which counts the time that passes:
  in QEMU without acceleration it follows the host's clock, while the 1 ms ticks come late or are lost when the
  virtual CPU is not run, so a count of ticks makes a timeout longer than asked. Without an HPET the ticks are counted:
  they lose time but never gain it, so the wait is then longer, never shorter.

- **What a timeout does.** The command is not left in the slot: the port is reset with a COMRESET (AHCI 1.3.1 10.4.2:
  the command engine stopped, PxSCTL.DET held at 1 for a millisecond, the link waited for up to a second and the
  device's BSY for up to 10 seconds, PxSERR cleared, the engine started again), and the command is tried again, up to
  three tries in all, each with its whole timeout, before the error goes up to DOS. The same is done when the link or
  the controller fails a command (interface, host bus or overflow errors, a PhyRdy change) and when the device is
  still busy before a command is issued. A command the device ends with an error goes up at once, after the command
  engine's restart (6.2.2.1), as before: the device answered, and DOS's critical error handler offers Retry. A SCSI
  command passed through to a CD drive is tried once, and the port reset all the same, since its caller knows whether
  it may be repeated. Each step is in the kernel's log: the timeout with its try, the reset, the device ready, the
  next try, the try that worked or the giving up. Linux's libata does the same in outline (a timeout ends in its error
  handler, a hard reset and up to five tries); its code was not used, only what it does.
- **Tested.** `ahci_port.c` holds the port's command engine, which reaches the hardware through hooks, so
  `tests/unit/ahci` runs it against a model of a port: a command slower than its timeout, one stuck once (reset and
  done on the second try), one stuck for good (three tries, then `BLOCK_TIMEOUT`, and the port still usable), an
  interface error, a device busy before the command, a device error not tried again, and a passed-through command
  tried once.

Reproduced in LEMU: QEMU's write throttle (`block_set_io_throttle`, 15000 bytes a second) on the AHCI disk made a
`COPY` of a 1 MiB file fail after 5 seconds with the kernel's "command 35 timed out" and DOS's "Not ready writing
drive C". With 30 seconds by the HPET the same copies ended well, the writes taking 7.5 seconds each on average. At
2500 bytes a second a write timed out after 30 seconds, the port was reset and the second try ended it; at 1000
bytes a second all three tries timed out, DOS asked Abort, Retry, Ignore, Fail, and Retry, with the throttle lifted,
finished the copies on the same port. Every copy compared equal to its source, and `fsck.fat` found the disk clean.

### D342: IWX.SYS after the AX210's 802.11ax run: 6 GHz's channels, a busy secondary channel, and ADDBA requests kept

2026-12-22. The AX210, in its own computer and booted from a flash drive with `COUNTRY=034`, joined the WPA2/WPA3
router's 5 GHz network on channel 44, 80 MHz wide, with 802.11ax and WPA3, CCMP in the firmware (D313): SAE, the
4-way handshake, DHCP, pings and 16 MB each way with `WGET`, 21.9 Mbit/s down and 7.9 up, the firmware's rate
scaling at HE-MCS 9 on two streams, 960.8 Mbit/s. Three things failed, each found in the kernel's log of the run.

**6 GHz was never scanned.** The 6 GHz access point of the network, on channel 85, was known only from the 2.4 and
5 GHz beacons' neighbour reports; the join scanned 38 channels, of 2.4 and 5 GHz alone, and did not find it. The
AX210's device entries never set `uhb`, which OpenBSD's iwx sets (`sc_uhb_supported`) for the discrete AX210, so the
NVM's and MCC_UPDATE's channel profiles were cut at 5 GHz and the HE 6 GHz Band Capabilities left 0, which the
association showed as "6 GHz band capabilities 0000". Both entries, Ty's and So's, now set it, which the unit tests
check. Whether the firmware opens Spain's 6 GHz channels for the country, and lets the station send on them, is what
the next run tells: the log has the channels by band after MCC_UPDATE. `WIFITEST JOIN` of a band named that access
point with -128 dBm, `DOS64_WIFI_NO_SIGNAL`; it says now that a neighbour reported it and it is not heard yet, and
`NET SCAN` shows ? for its security, which only its own beacons tell, rather than Open.

**2.4 GHz's 40 MHz stalled.** On channel 1 with the secondary channel above, after SAE and the association, the PHY
context of 40 MHz, ADD_STA of an HE node of 40 MHz and TLC_MNG_CONFIG of width 1 were taken, and from then no frame
sent had a TX response: the access point sent message 1 of the 4-way handshake again and deauthenticated the station
with reason 7. Before it, the firmware sent notification 5F4, which `iwxreg.h` does not have and iwlwifi's firmware
API headers do: MONITOR_NOTIF of the data path group (`fw/api/datapath.h`, GPL-2.0 OR BSD-3-Clause, taken under
BSD-3-Clause as D306 took its HE station context), of type `IWL_DP_MON_NOTIF_TYPE_EXT_CCA`, the clear channel
assessment of the extension channel: the secondary 20 MHz, channel 5, under a neighbour's network on channel 6, was
busy, and the firmware sent nothing at 40 MHz. The headers only name the notification; what to do is IWX.SYS's:

- MONITOR_NOTIF of that type, on a station of 40 MHz at 2.4 GHz, takes it to its primary channel's 20 MHz as D312
  does for a refused PHY context: the frames stuck in the queue flushed (the layer sends again what it must, the
  access point repeating message 1), the PHY context, ADD_STA, the MAC context and TLC_MNG_CONFIG of 20 MHz, and the
  access point told with a Notify Channel Width frame. The commands are deferred: the notification comes while the
  receive ring is read.
- A queue whose frames have no TX response for 500 ms is a stall, logged with its frames and width, and its end too.
  On 40 MHz at 2.4 GHz it does the same, should the notification not come. At 5 and 6 GHz it is only logged: no
  neighbour shares a secondary channel there so often, and 80 MHz worked.
- Once either happened, later joins keep to 20 MHz at 2.4 GHz, told to the access point the same way, until the driver
  is loaded again: a busy secondary channel stays busy.

**Pings of 100 ms, and 22 Mbit/s at 960.** The router answered pings in 1 or 2 ms, or 103 to 310 ms, and TCP's round
trip under load was 80 ms. Power saving was ruled out: POWER_TABLE and MAC_PM_POWER_TABLE of flags 0 are OpenBSD's
`iwx_set_pslevel()` at level 0, constantly awake, and the replies were not tied to the beacons' 102.4 ms, the pings
being 1000 ms apart. What the log showed instead: right after the keys, the access point sent the station protected
action frames of 52 bytes, 24 of them before the log's limit of management frames shown, by their length an ADDBA
request with its ADDBA Extension element and the MIC, and the firmware decrypted each (RX_MPDU status 7A5F, MIC OK,
the descriptor's flags 40 telling 8 bytes of MIC left), so IWX.SYS dropped each, as D298's contract wanted: the
layer took every protected management frame for encrypted. The layer saw none ("Block Ack sessions declined 0"),
the access point never had its answer, kept asking, and sent its frames one at a time. The hypothesis: an access
point that holds a TID's frames while its ADDBA request waits for an answer gives such delays, and frames one at a
time such throughput. The same loss took any SA Query request and protected deauthentication the access point sent.
So:

- `dos64_wifi_device`'s flags gain `DOS64_WIFI_DEVICE_MGMT_DECRYPT` (80h), ABI 15 not grown: a device whose pairwise
  key decrypts the protected management frames to the station too hands them on as its data frames, CCMP header kept
  and MIC taken off, and drops those it did not decrypt or whose MIC is wrong; the layer then checks only their packet
  number against the management frames' own. A device without the flag is as D298 says. IWX.SYS sets it unless
  `/SOFTCCMP`, takes off the MIC its descriptor tells, and logs each frame's category and action.
- IWX.SYS takes the access point's Block Ack sessions, `DOS64_WIFI_DEVICE_AMPDU_RX` without `REORDER`, as OpenBSD's
  `iwx_sta_rx_agg()` sets them up: RX_BAID_ALLOCATION_CONFIG on a firmware of BAID_ML_SUPPORT, ADD_STA's immediate
  Block Ack otherwise, the answer's BAID kept. The firmware acknowledges the A-MPDUs and hands their frames on as they
  come; the layer puts them in order (D309). A BAR_FRAME_RELEASE notification, the access point's Block Ack Request
  the firmware answered, goes to the layer as that request, a compressed BAR of 20 bytes, which moves its window, as
  iwx releases its frames on it. `/NOAMPDU` declines every session, for comparing on the card.
- Every 10 seconds on a network, for ten minutes, the log tells the interrupts, the receive buffers drained after one
  and those the 20 ms tick found, which would be all were interrupts lost, and the TX responses' average and longest
  latency: the device's side of a slow ping, told from the network's.

A-MPDUs sent, which need a queue for each TID and the firmware's aggregation, are left for a task of their own: the
upload's 7.9 Mbit/s is single frames from the management TID's queue.

**What the next run must tell:** the channels by band after MCC_UPDATE of "ES", 6 GHz's among them, and the join at
6 GHz; at 2.4 GHz the notification, or the stall, and the 4-way handshake going on at 20 MHz; at 5 GHz the access
point's ADDBA request logged and accepted with a BAID, the pings without their 100 ms, and the downloads' speed with
and without `/NOAMPDU`.

**The second run, in a virtual machine (2026-12-22).** The AX210 was then passed through to a KVM virtual machine
on another computer, with VFIO, which let DOS64 be tried on it as often as needed; its firmware is OVMF's, without
the ACPI and UEFI tables a laptop's has. Learned from the logs, and, for what the firmware wants, from Linux's iwlwifi
and mac80211 read as a reference only, none of their code taken:

- **The teardown.** The access point's disassociation made the firmware assert (UMAC `2010303A`, last command
  REMOVE_STA): the station was removed with its two BAIDs still allocated. OpenBSD's `iwx_run_stop()` ends every
  session right after the flush, before `iwx_rm_sta()`, and mac80211 tears a station's sessions down before it
  removes it; `stop_station()` now does so. A second request for a TID's session, which the access point sent a
  second after the first, asserted too (`2010350B`): the TID's BAID is removed before the new one, as mac80211 stops a
  session before it starts the one asked for again.
- **A firmware that fails is started again.** After an assert every command failed until DOS64 started again. As
  `iwx_nic_error()`'s task does with `iwx_stop()` and `iwx_init()`, and iwlwifi restarts its firmware, the driver
  resets the device, empties its rings, loads the microcode and platform NVM again, runs the init sequence and gives
  the country back, at the layer's next call, at most 8 times and never after a critical temperature; the network is
  lost, and joined again by whoever joined it.
- **The disassociation 22 seconds after each join.** With the access point's sessions taken, the router disassociated
  the station, reason 1, 22.7 seconds after every join, with no TX failure, no stall and no Block Ack Request before
  it, and kept it with `/NOAMPDU`. The station told the access point HE MAC capabilities of all 0, a Trigger Frame
  MAC Padding Duration of 0 us, which the firmware cannot answer a trigger frame in, and STA_HE_CTXT_CMD did not
  tell the firmware NIC_NOT_ACK_ENABLED, that the station takes no ack-enabled A-MPDUs, as its capabilities say; iwlwifi
  gives both. With 16 us and the flag, the sessions held through every run since. (The "TX stall" of frames 10 to 12
  in the first run's log was the log's limit of the first frames shown, not a stall: those frames had their TX
  responses, the latency lines counting them.)
- **2.4 GHz.** The secondary channel was busy again: the frames stopped on 40 MHz, and the way back to 20 MHz
  modified the PHY context under a station of 40 MHz, which asserted (`20101A28`). As mac80211 narrows a station's
  bandwidth before its channel, ADD_STA and TLC_MNG_CONFIG of 20 MHz go first, and then the PHY context; the 4-way
  handshake then ends at 20 MHz.
- **The country, and 6 GHz.** MCC_UPDATE of "ES", and of "SP", is refused as illegal (status 4, no channel) with every
  source there is: MCC_API, BIOS, WIFI, ME, both 3G_LTE, DEFAULT and OLD_FW; the firmware keeps the world domain 00,
  whose 110-channel profile has every 6 GHz channel invalid. iwlwifi never gives the firmware a country of the host's:
  its device keeps the rules itself (self-managed), and the firmware's country comes from the computer's ACPI or UEFI
  tables (WRDD, with the source BIOS, and LARI_CONFIG_CHANGE's bitmap of where 6 GHz is allowed, from the DSM
  function ENABLE_6E) or from the access points the firmware hears in its own scans, which it tells with
  MCC_CHUB_UPDATE, and the driver then asks for with MCC_UPDATE of that source. IWX.SYS now does the latter, and the
  layer takes a device's channels again when they change; but the notification never came, the firmware's own scan
  (OpenBSD's `iwx_umac_scan()`) not being used. Writing the platform's 6 GHz permission into LARI_CONFIG_CHANGE
  without the computer's tables would give the card a permission its maker did not, so it is not done. In a virtual
  machine there are no such tables; on bare metal a laptop's would have to be read by DOS64 from ACPI. What is left to
  open 6 GHz: the firmware's scan, so that it finds Spain from the access points, and, on computers that have them,
  the ACPI tables.

Measured on the AX210, WPA3 to the router at `172.21.2.1:8103`, 16 MB each way, with the A-MPDUs taken, and declined
with `/NOAMPDU`, in the last runs:

| Band, width, mode      | Join                  | Pings lost, average   | 16 MB down  | 16 MB up    |
|------------------------|-----------------------|-----------------------|-------------|-------------|
| 6 GHz                  | not heard: no channel |                       |             |             |
| 5 GHz, 80, HW2         | 802.11ax, WPA3        | 0 of 40, 17 and 14 ms | 50.9 Mbit/s | 17.0 Mbit/s |
| 5 GHz, 80, NA2         | 802.11ax, WPA3        | 0 of 40, 10 and 8 ms  | 23.5 Mbit/s | 10.8 Mbit/s |
| 2.4 GHz, 40 to 20, HW2 | 802.11ax, WPA3        | 0 of 40, 4 and 3 ms   | 32.6 Mbit/s | 12.2 Mbit/s |
| 2.4 GHz, 40 to 20, NA2 | 802.11ax, WPA3        | 0 of 40, 8 and 5 ms   | 11.4 Mbit/s | 5.3 Mbit/s  |

A-MPDUs received double the download at 5 GHz and nearly triple it at 2.4 GHz; the uploads, single frames from the
management TID's queue, gain less. The first run's 100 ms pings are gone, the worst ones now 35 to 150 ms. One
assert is not explained: 20101A28 at a PHY_CONTEXT modify came twice at 2.4 GHz's way back to 20 MHz, before
ADD_STA and TLC_MNG_CONFIG went first, and then once more in a `/NOAMPDU` run, at the listener's tuning from
channel 1 to 2 after leaving the 5 GHz network; the firmware was started again each time and the next join
worked.

### D343: Sapphire has a host of its own, SAPPHIRE.EXE, as GEM.EXE; MAXVIEW is its Desktop; `.APP` and `.ACC`

2026-12-22. D251 and the roadmap had Sapphire's components live in MAXVIEW, which hosted them, so that a Sapphire
program started at the prompt started MAXVIEW and ran in it: MAXVIEW was both what GEM.EXE was, the program that held
the VDI and the AES, and GEM's Desktop, the first program GEM ran. They are two programs, as in GEM. Sapphire, GEM's VDI
and AES, gets a host of its own, `SAPPHIRE.EXE`, in `\DOS64` with its HELP topic: it holds Sapphire's components
(drawing, windows and events, controls and resources, the accessories) and runs the programs, which reach it through
Sapphire's bindings and carry none of its code. MAXVIEW is GEM's Desktop: a Sapphire program like the others, the one
SAPPHIRE runs when it is started alone, as GEM.EXE ran DESKTOP.APP. Started with a program, `SAPPHIRE NAME.APP`, it runs
that program instead. So Sapphire does not need MAXVIEW, and MAXVIEW is replaced or left out without touching Sapphire.
MAXVIEW's drawing and controls still become Sapphire's components, as D251 said, but they move into SAPPHIRE, not stay
in MAXVIEW; the components keep the licence D269 gives Sapphire, and SAPPHIRE and MAXVIEW are DOS64's programs, under
its own.

As in GEM, whose programs DOS's COMMAND.COM could not run, Sapphire's programs are `.APP` files and its accessories
`.ACC` files, which SAPPHIRE loads as it starts and offers in every program's menu, MAXVIEW's calculator and clock among
them. COMMAND.COM looks only for `.COM`, `.EXE` and `.BAT` in the path, so a program's name typed at the prompt does not
start it: it is started from MAXVIEW, or with `SAPPHIRE NAME.APP` at the prompt or in a batch file. MAXVIEW is the one
exception, `MAXVIEW.EXE`, which typed at the prompt starts SAPPHIRE with the Desktop, as `GEM` did; `SAPPHIRE.EXE` is a
program like any other. The extension only keeps COMMAND.COM from them: an `.APP` or `.ACC` is marked as one by the
subsystem of its PE header, 5341h ("SA"), a value of DOS64's own outside Microsoft's, which DOS64's LLD names `sapphire`
and the SDK's CMake files give the programs and accessories they make. The loader refuses an image of that subsystem
unless SAPPHIRE asks for it, whatever the file is called, so a program that loads one by its name through the EXEC call
is told it is not a DOS64 program, and Sapphire's bindings refuse to start without the host besides, as a second check.
MAXVIEW.EXE, the Desktop itself, keeps the console subsystem, so the loader runs it: started at the prompt, its bindings
find no host and start SAPPHIRE with it, the one program allowed to; SAPPHIRE started alone runs it too.

### D344: Resources in the executable: Sapphire's in `.rsrc`, in PE's tree, and icons, SVG and PNG, in `.icon`

2026-12-22. GEM kept a program's menus, dialogs, icons and strings in a `.RSC` file beside it, which the program loaded
and could lose. DOS64's are inside the executable instead, as Windows keeps its own: DOS64's programs are PE32+ (D002),
whose `.rsrc` section and resource data directory already have a format that LLVM's tools make, link and read.
Sapphire's resources go there, in PE's container with data of Sapphire's own. Icons go in a section of their own,
`.icon`, because they are not only Sapphire's: any program, a text-mode one too, may carry the icon MAXVIEW shows for
it, and MAXVIEW reads it from the file on the disk, without loading the program or walking its resource tree. Every
number is little-endian, as in PE.

- **The container:** the `.rsrc` section of PE/COFF, found by the image's resource data directory (entry 2), with its
  three levels of directories: the type, the resource's number or name, and its language, then the data entry. A DLL
  carries resources the same way, and Sapphire is told which loaded image to look in.
- **The types** are named, never numbered, so that none is taken for one of Windows' numbered types: `SAPPTREE` (a tree
  of objects: a dialog, a form, a toolbar), `SAPPMENU` (a menu bar and its menus), `SAPPSTR` (a table of strings),
  `SAPPIMG` (an image), `SAPPCURS` (a mouse pointer), `SAPPFONT` (a font) and `SAPPDATA` (bytes the program reads
  itself). Icons are not among them: they are in `.icon`. Other types are left alone, so a program may also carry
  Windows' version resource for the tools that show it.
- **Names:** a resource is found by a number from 1 to 65535, which the script gives each by a symbolic name and writes
  to a C header for the program, or by a name of its own.
- **Languages:** the third level is Windows' 16-bit language identifier, as PE has it and the tools write it. A program
  carries a tree, a menu or a string table once per language it is translated to, and once neutral (0). Sapphire takes
  the one for the language of `COUNTRY=` (its table maps DOS's country codes to language identifiers), then the same
  primary language in any sublanguage, then the neutral one, then US English (0409h), then the first there is.
- **Every resource's data** starts with the same 16 bytes: the signature `SRES`, the format's version (1) in 16 bits,
  the type again in 16 bits (1 tree, 2 menu, 3 strings, 4 image, 6 pointer, 7 font, 8 data), the size of the data that
  follows in 32 bits, and 32 bits reserved, 0. Text is UTF-8, never a code page, in a pool at the end of the resource; a
  field names a string by its offset from the start of the resource, FFFFFFFFh for none. Sapphire checks every offset,
  count and size against the resource before it uses any, and refuses a resource that does not fit, as it does a corrupt
  font.
- **A tree** is an array of objects of 40 bytes, the first the root: the next sibling, the first child and the last
  child by index (FFFFh for none); the kind (box, text, editable field, button, check box, radio button, list, image,
  icon, frame, or the program's own drawing); the flags (selectable, default, exit, editable, radio group, hidden, focus
  first); the state (selected, checked, disabled, focused); the position and size relative to the parent, in layout
  units, a quarter of the theme's system font's average character width across and an eighth of its height down, so that
  a dialog follows the font and the scale (D269); the text; a value of the kind's (an image's number, an icon's number
  in `.icon`, an editable field's longest length and the template and characters it takes, a list's strings); the
  theme's colour roles for text and fill, never colours, so that themes apply; and the key that chooses it, with its
  modifiers.
- **A menu** is a list of items in order, each with its depth (0 for the bar's titles), its flags (separator, checked,
  disabled, has a submenu), the command number the program is sent, its text with the letter to underline, and its
  shortcut key with modifiers.
- **A string table** is its count, then the string's number and its offset, sorted by number.
- **An image** is a PNG file as it is, decoded by Sapphire; **a pointer** is an image and its hot spot; **a font** is a
  TrueType or OpenType file as it is, or a bitmap font in Sapphire's format of its fonts; **data** is bytes as they are.
- **The `.icon` section** is an initialized, read-only data section named `.icon`, found by its name in the section
  table, in the file as in memory. It starts with the signature `ICON`, the format's version (1) in 16 bits and the
  number of entries in 16 bits, then the entries, 16 bytes each: the icon's number in 16 bits (1 is the program's own,
  the one MAXVIEW shows; others are its documents' or for its dialogs), the picture's kind in 16 bits (1 SVG, 2 PNG),
  its width and height in pixels in 16 bits each (an SVG's are the size it was drawn for, the pictures being scalable),
  and the picture's offset from the start of the section and its size, in 32 bits each. An icon is every entry with its
  number: an SVG, any number of PNGs at sizes, or both. For a size, DOS64 takes the PNG of that size, drawn by hand to
  be sharp there, then the SVG drawn at that size, then the nearest PNG scaled; alpha is the mask. The SVG is the subset
  a small renderer draws (paths and the basic shapes, fills, strokes and gradients, transforms; no text, scripts,
  external references or animation), drawn by an imported one under a licence the SDK's runtime allows (such as
  nanosvg's zlib licence), and checked before it is drawn, the check fuzzed on the host and a bad icon refused, not
  crashing, as a font is. GEM's two-colour icons, converted from a `.RSC`, become PNGs.
- **The script:** resources and icons are written in a text file, a `.SRS` (Sapphire resource script), with statements
  of Sapphire's own for each type, the language each block is in, and images, icons and fonts named by their files.
  `SRSC`, the resource compiler, built for the host and for DOS64 (`\DEV\BIN`), checks it and writes a COFF object
  holding the `.rsrc` and `.icon` sections, linked into the program as any object (lld keeps `.icon` a section of its
  own), and the C header of the numbers; the SDK's CMake files give `sapphire_add_resources()`, and a program with only
  an icon is given one by a script of a single statement. The tool converting GEM's `.RSC` files writes a script, so
  that a port's resources are then edited as text. A visual editor, as GEM's RCS was, may come later and reads and
  writes the same script.
- **At run time:** the loader maps `.rsrc` and `.icon` with the rest of the image; Sapphire's bindings tell the host
  (D343) the image to read, and the host walks the tree in place, copying nothing it only reads. MAXVIEW reads a
  program's `.icon` from the file through the section table.

### D345: The firmware's own scan in IWX.SYS: a device that scans itself, and the country its access points name

2026-12-22. The AX210's firmware refuses a country of the host's (D342); it takes one only from the access points it
hears in scans of its own, which it tells with MCC_CHUB_UPDATE, and until then keeps the world's domain, 00, without
6 GHz. The 802.11 layer scanned by tuning the device channel by channel (D290), so the firmware never scanned and
never learnt a country. The firmware's own scan is now used, and the layer gained the call for it.

**ABI 15 grown, not bumped.** `dos64_wifi_device` gains, after `update_peer`, `scan` and `scan_status`, read when
`size` takes them in. `scan` starts the device's scan of a `dos64_wifi_scan`: the channels, the network a join looks
for, and with 6 GHz's channels the 6 GHz access points the table has there, each a `dos64_wifi_reported` (BSSID,
frequency, short SSID). The layer asks for 2.4 and 5 GHz's channels first, then for 6 GHz's alone, with the access
points the first batch's Reduced Neighbor Reports added, as cfg80211 splits a scan for iwlwifi; it polls
`scan_status` every tick, 1 while the scan goes on, and gives a batch up after 15 seconds. Frames come by
`dos64k_wifi_receive()` with their frequency, as before; the layer neither tunes the device nor sets its filter
meanwhile. A device that keeps the rules itself may change its channels before it says the scan ended: the layer
takes them again before the next batch, which is how 6 GHz's channels, opened by the country found in the first
batch, are scanned in the second. A `scan` that fails makes the layer scan channel by channel itself, so other
drivers and a firmware that cannot scan are as before. Polling, rather than a new `dos64k_` function for the end,
keeps the kernel's exports as they are and the device's calls in the layer's tick, where they may wait.

**IWX.SYS's scan.** SCAN_CFG_CMD as OpenBSD's `iwx_config_umac_scan_reduced()` at init, and SCAN_REQ_UMAC of
versions 14 to 17 (the AX210's firmware 77 reports 15), whose structures `if_iwxreg.h` has: `iwx_umac_scan_v14()`'s
and v17's general parameters, adaptive dwell, every beacon and probe response passed up, the iteration's end notified,
and the probe request template by band, 2.4 GHz's rates and DS Parameter Set, 5 GHz's with the VHT capabilities, 6
GHz's with the HE 6 GHz Band Capabilities, the HE capabilities for all. Before version 17 a channel's band is the byte
after its number, from it in the flags. The command, of 1940 bytes, goes from a buffer of its own, as iwx sends a
command longer than a slot of the command queue. The listener goes for the scan and comes back after it, as iwx scans
without a context; SCAN_COMPLETE_UMAC ends it, SCAN_ABORT_UMAC after 12 seconds without it. What Linux's iwlwifi does
for 6 GHz, read as a reference only, and Intel's firmware API headers, taken under BSD-3-Clause as D306 does for their
flags, gave the rest:

- **The passive scan of 6 GHz.** While the firmware has no 6 GHz channel, the scan of 2.4 and 5 GHz adds 6 GHz's 15
  preferred scanning channels with `IWX_UMAC_SCAN_GEN_FLAGS_V2_6GHZ_PASSIVE_SCAN`, on firmware that has the
  capability (58), within a minute of its start and fifty minutes after the last time otherwise, as iwlwifi limits it.
  The firmware only listens there.
- **The scan of 6 GHz.** The reported access points' BSSIDs and short SSIDs, and the joined network's short SSID, in
  the probe parameters; each channel probes for those reported on it, BSSIDs first, up to iwlwifi's limits, and is
  passive past them; a preferred scanning channel without one probes for any network; the others are left out.
- **The band of a frame** is the AX210's descriptor's (`mac_phy_idx`'s top bits), as iwlwifi reads it: a scan hears
  every band, and the channel number alone does not tell 6 GHz's from 2.4 GHz's.
- **The country.** MCC_CHUB_UPDATE, taken since D342, is asked for with MCC_UPDATE of its source as the scan ends,
  before the layer is told the scan ended, so its channels are the layer's at once.

`/LAYERSCAN` leaves the scans to the layer, for comparing. The builder of SCAN_REQ_UMAC is in `cmd.c`, tested on the
host byte for byte; the layer's batches and reported access points are `scan.c`'s, tested too.

**What the firmware did.** In the VM of D342, with `COUNTRY=034`: MCC_UPDATE of "ES" refused as before; the first
scan, of 2.4 and 5 GHz with 6 GHz's preferred channels listened to, took 4.3 seconds, and the firmware then sent
MCC_CHUB_UPDATE of GB, source 5 (WIFI), the country the router's Country elements name; MCC_UPDATE of GB, source 5,
was taken (status 0, new channel profile) and opened 24 channels at 6 GHz, 1 to 93, 5945 to 6425 MHz, all passive
until a beacon is heard, as Europe's low power indoor rules have them. The 6 GHz batch, 6 channels, found the
router's 6 GHz access point on channel 85, heard and not only reported, and the layer joined it with WPA3, SAE's
hash-to-element, the HE 6 GHz Band Capabilities and the 6 GHz operation information of its HE Operation, on 160 MHz
centred on channel 79. The country of the access points is the one used, not CONFIG.SYS's: no permission was asked
of the firmware that its platform did not give; the LARI_CONFIG_CHANGE and ACPI questions of D342 did not arise,
the firmware allowing 6 GHz in GB without them. Once, after a firmware restart, a 6 GHz batch ended with
MCC_CHUB_UPDATE of ZZ, which the driver followed back to 00 until the next scan found GB again. The scans' probe
requests drew probe responses at 6 GHz but none counted at 2.4 and 5 GHz, where every network was found by its
beacons; why is not known yet.

**Faults found on the way.**

- `set_peer` told while the contexts were busy, as `run_station()` waited for a command, wrote the access point's
  width into the driver's state under the commands being built: the PHY context stayed 20 MHz and TLC_MNG_CONFIG
  went for 160 MHz, which the firmware asserted on (`20101A27`). What the layer tells while the contexts are busy is
  now copied and taken once they are free.
- The layer started a scan right after a program left a network, before the next tick tore the connection down, so it
  tuned a device that was still the network's station: IWX.SYS modified the station's PHY context, and the firmware
  asserted (`20101A28`), D342's unexplained assert at a retune after leaving. The scan now tears a left connection
  down first, and IWX.SYS refuses to retune a station.
- The layer told programs the width it chose, 40 MHz, after IWX.SYS had gone to 20 at 2.4 GHz (D342): the width of
  the device's rate of 802.11n, ac or ax is now the one told.

Measured on the AX210, WPA3 to the router at `172.21.2.1:8103`, 16 MB each way, A-MPDUs taken:

| Band, width            | Join                         | Pings lost, average   | 16 MB down  | 16 MB up    |
|------------------------|------------------------------|-----------------------|-------------|-------------|
| 6 GHz, 160             | 802.11ax, WPA3, SAE H2E      | 0 of 40, 5 and 4 ms   | 28.1 Mbit/s | 11.2 Mbit/s |
| 5 GHz, 80              | 802.11ax, WPA3               | 0 of 40, 6 and 5 ms   | 60.4 Mbit/s | 17.1 Mbit/s |
| 2.4 GHz, 40 to 20      | 802.11ax, WPA3               | 0 of 40, 4 and 3 ms   | 33.4 Mbit/s | 13.5 Mbit/s |

The 6 GHz link's rate was HE-MCS 3 at 490 Mbit/s right after the join; its downloads are slower than 5 GHz's, for
reasons not looked into yet.

### D346: A user's own USB mass storage quirks are LOADER.INI's `usb-storage.quirks=`, read before USB starts

2026-12-22. A device that needs a quirk the lists of D301 do not give it, or that one of their entries gives a quirk it
does not need, gets its quirks from the user, as Linux's `usb-storage.quirks=` gives them. The setting is in
LOADER.INI, not CONFIG.SYS: the USB disks plugged in when DOS64 starts are found before CONFIG.SYS is read, as it is on
one of them, and the disk DOS64 starts from, a flash drive that says it has a block too many or hangs on a command, is
the one most likely to need a quirk; a CONFIG.SYS setting would reach only the devices plugged in later. LOADER.INI is
read by the loader before the kernel starts, as Linux's command line is, and the loader hands the value to the kernel as
text in BootInfo, version 5, 256 bytes; the kernel reads it before it starts the USB host controllers.

`usb-storage.quirks=VID:PID:QUIRKS[,VID:PID:QUIRKS...]`, the vendor and product in hexadecimal, for every release of
the device. The quirks are Linux's letters, as its documentation of the parameter gives them to the user (`a` to `y`,
each the DOS64 quirk the same quirk of the lists became, D301), so that a line from a Linux guide works as it is; the
quirks Linux has no letter for (SLOW, CBW_32, ANY_TAG, NO_INQUIRY, CAPACITY_16, SENSE_AFTER_SYNC, NO_FUA, MAX_PAGE,
OVERRIDE) are written by the names the log shows, and names and letters are separated by `+`. A part is taken as a
name first, so that `SLOW` is the quirk and not `s`, `l`, `o` and `w`. The quirks take the place of those the table
gives the device, as Linux's do, the table's subclass and transport kept; quirks that start with `+` are added to the
table's instead, and an entry with no quirks takes them all away. Up to 16 devices; a device written wrongly is left out
and logged, the others kept.

The parser is `usb_quirk_parse()` in `lib/usb`, with the quirks' bits and names, which moved there from the driver,
since the kernel and CONFIGURE both read the setting: CONFIGURE's Loader category has a page for it, which checks what
is typed with the same parser. Through Bulk-Only or UAS alike the user's entry for the device applies on top of the
table's (D301's two lookups). The log says what the setting gives at start, `usb: LOADER.INI gives 46f4:0003 its
quirks: NO_UAS`, and, when a device is driven, `xhci0:1: 46f4:0003 quirks, as LOADER.INI says: NO_UAS`, and that UAS
was set aside, or used anyway, because LOADER.INI says so. `tests/lemu/m27-usb/quirks.sh` gives QEMU's `usb-uas` and
`usb-storage` quirks through LOADER.INI and reads the log.

### D347: USB isochronous streams: packets queued ahead, each handed back as it ends and queued again

2026-12-22. D071's operations gain an isochronous stream, for USB audio (D348) and M28's headset microphones. A class
driver makes the endpoint usable with `usb_configure_endpoint()`, which takes isochronous endpoints now, after it
selected the alternate setting that has it, and starts its stream with `usb_iso_start()`: an endpoint, a count of
packets (at most 128) and the most bytes one moves, a callback and its context. The controller queues the packets one
each service interval of the endpoint (2^(bInterval - 1) frames at full speed, microframes at high speed), from a few
frames on. As it ends each one, in the order they were queued, the callback gets it with its length and its status:
moved, or lost (an error on the bus, an overrun or underrun, a (micro)frame the controller missed), whose data does not
count; an IN packet holds what came, an OUT packet is filled with what goes next and its length set; then it is queued
again after the others. As the stream starts, each packet goes to the callback first as fresh, to be filled. The
callback runs in the controller's interrupt (xHCI with MSI) or on the timer tick (the polled controllers), with
interrupts off.

Starting and stopping never wait, as the kernel's mixer starts and stops a sound card with interrupts off (D163): a
stream's memory comes at its first start, from allocators that are safe with interrupts off, and stays until the
endpoint is configured again or the device goes; `usb_iso_stop()` only ends the callbacks and the queueing again, and
the packets still queued end by themselves; a stream started again goes on with them, and with other sizes only once
none is queued. A controller without isochronous transfers leaves the operations NULL, and the start fails. What the
four drivers share and what touches no controller (the service interval, the frame each packet goes in, a frame counter
made 64 bits long, and each controller's descriptors, built from plain values and read back) is in
`drivers/usb/iso.c`, tested on the host.

**xHCI** (`xhci.c`): an isochronous endpoint's context has its type, its interval in 125 microsecond units from its
speed, no retries (CErr 0), a high speed endpoint's extra transactions a microframe as its Max Burst Size with Mult 0,
as the specification asks, and its Max ESIT Payload. Each packet is a TD of one Isoch TRB with Start Isoch ASAP and an
event at its end, so the controller runs it one interval after the endpoint's last; the event names the TRB, and
packets queued before it that had no event of their own (a Missed Service) are lost. Underrun and overrun events name
no packet and are let be: the next packet's doorbell starts the ring again. Tested in QEMU with `usb-audio`, on a root
port and behind a full speed hub, and plugged in and out while it played.

**OHCI** (`ohci.c`): an isochronous endpoint's ED, of the isochronous format and with its direction, goes at the end
of the 1-frame list, after every interrupt ED, as OHCI wants them, and the controller runs isochronous EDs (IE). Each
packet is an isochronous TD of one frame, from a ring of 129 whose last queued leads to the ED's tail, so the TDs
queued are a run retired in turn; a TD is over when its condition code is written, and its packet's status word gives
the bytes an IN received (a data underrun is no error). Tested in QEMU with `usb-audio`, on a root port and behind a
hub, and plugged in and out.

**UHCI** (`uhci.c`): each packet is an isochronous TD of its own, put in its frame's entry of the frame list, ahead of
the skeleton queue heads, and taken out on the timer tick once its frame has passed (not as it goes inactive, as the
controller may still be reading its link then); a TD still active then was not reached and its packet is lost. The
packets queued stay within the 1024 frames of the list. Tested in QEMU with `usb-audio` behind a hub, and through the
UHCI companions of an ICH9 EHCI controller.

**EHCI** (`ehci.c`): a high speed endpoint's packets go in iTDs, one a frame with the transactions of the
microframes its interval asks for (8 at an interval of one microframe), its buffer from a page boundary within an
iTD's seven pages; a full speed endpoint behind a high speed hub's transaction translator has an siTD a packet, its
start splits in microframes 0 onwards, one each 188 bytes, going out, or one in microframe 0 with complete splits in
microframes 2 to 7 coming in (the hub's address and port from the device, the back pointer unused). Each descriptor
goes in its frame's entry of the frame list, ahead of the periodic schedule's queue heads, three frames ahead at
least, as a controller may cache a whole frame, and is taken out on the timer tick once its frame has passed. QEMU's
EHCI does not run siTDs, and QEMU has no high speed isochronous device, so this code is tested only on the host
(the descriptors in `iso.c`), not yet in a machine: full speed audio devices on QEMU's EHCI go to its companions.

**Loadable drivers** (driver ABI 16): `dos64k_usb_iso_start()` and `dos64k_usb_iso_stop()` give D138's drivers the
streams, through a record of each, as listens have, so that a driver that unregisters or a device that goes away has
its streams stopped before its disconnect is called; `dos64k_usb_speed()` tells a device's speed, which times its
isochronous endpoints. The packet's layout is the core's, handed through as it is.

### D348: USBAUDIO.SYS: each USB audio function is a device of the mixer, its streams isochronous

2026-12-22. USB Audio Class devices, releases 1 and 2, are driven by `USBAUDIO.SYS`, a loadable USB driver (D138) like
`USBNET.SYS`, written from the USB-IF's Audio Device Class Definitions 1.0 and 2.0 and their Audio Data Formats. It
takes an audio function's control interface (class 01h, subclass 01h; protocol 00h for UAC 1, 20h for UAC 2) and the
streaming interfaces that belong to it: those its UAC 1 header names, those of its interface association for UAC 2.
What touches no device is in `uac.c`, tested on the host with QEMU's `usb-audio`, a made-up headset and a UAC 2 speaker:

- **Settings:** of each streaming interface's alternate settings, PCM of type I with 2 to 4 bytes a sample and up to
  8 channels, the one whose endpoint goes out plays and the one whose endpoint comes in records; of several, the one
  with the most preferred rate its endpoint can carry (48 kHz, then 44.1, 96, 32 kHz and others), then stereo, then
  16 bits. A UAC 2 function's rates are its clock source's (through clock selectors), asked with RANGE.
- **One rate:** the kernel's device has one rate (D163): the most preferred that playing and recording both take; when
  they share none, recording is a second device of its own rate, "(recording)". A function that only records is a
  device that does not play (its start fails).
- **Setup at probe:** the settings are selected with SET_INTERFACE, the rate set on the UAC 1 endpoint or the UAC 2
  clock, and the endpoints configured, as the device comes, since the mixer's start and stop come with interrupts off
  and only start and stop the isochronous streams (D347). A stream has 32 ms of packets queued, a multiple of 8.
- **Samples:** each packet going out carries the frames its share of time gives the rate, in 16.16 fixed point, as
  many as the mixer fills (`dos64k_audio_fill()`), converted to the device's channels (left and right to the first two,
  the rest silent, their mean to a single one) and sample size (the 16 bits in the top bytes); an asynchronous
  endpoint's feedback endpoint, streamed too, gives the frames a packet instead, 10.14 a frame at full speed or 16.16 a
  microframe at high speed (or the other, as some devices send). Packets that come in go to the mixer's recording
  streams the other way, a single channel to both sides.
- **Volumes:** the playing path's feature unit, the first on the way back from its output terminal to the streaming
  terminal, is the master volume; the recording path's is MIC for a microphone's terminal (02xxh, a headset's 0402h),
  else LINE. Each channel's volume when it has one, else the master's at their mean; mute at 0. 100 is 0 dB (or the
  unit's maximum below it), the rest linear in decibels over the 48 dB below it, or the unit's range when smaller, as
  AC'97's 32 steps of 1.5 dB go. They are set by deferred work, as the mixer may set them with interrupts off.
- **Hot-plugging:** a function plugged in is set up and announced; one unplugged has its streams stopped by the kernel
  before the driver's disconnect, which unregisters its devices, so the streams on them go silent.

Tested in QEMU with `usb-audio` on xHCI, OHCI, UHCI and the UHCI companions of an ICH9 EHCI, heard with LEMU's sound
tool: tones of the length asked for, at the frequency asked for in QEMU's recording, quieter with the master volume
and silent when muted, played again after the device was unplugged and plugged into a hub. QEMU's device only plays;
recording, UAC 2 and feedback are tested on the host alone.

### D349: Joysticks and gamepads: one kernel interface, HID's report descriptors, Xbox's protocols, the game port

2026-12-22. Games and emulators need joysticks and gamepads, which USB brought in two kinds: HID devices, which describe
their reports, and Xbox controllers, which speak protocols of their own. The kernel keeps them in one interface
(`kernel/src/dev/joystick.c`): a driver registers each device with what it is (HID, Xbox 360, Xbox One), its USB IDs,
its name, up to 8 axes, each of a kind (X, Y, Z, Rx, Ry, Rz, slider, dial, wheel, the Simulation Controls' rudder,
throttle, accelerator, brake and steering, and the Xbox triggers), up to 4 hats and up to 32 buttons, with how its
axes are calibrated until the user does it, and hands each report to `joystick_report()` from its interrupt. Programs
read it through four calls in a block of their own, group 0x06 from 0x40: `DOS64_SYS_JOYSTICK_INFO` (0x0640),
`DOS64_SYS_JOYSTICK_STATE` (0x0641), `DOS64_SYS_JOYSTICK_GET_CALIBRATION` (0x0642) and
`DOS64_SYS_JOYSTICK_SET_CALIBRATION` (0x0643). Devices are numbered from 0 in the order they were plugged in, each
with an ID of its own so that a program tells one that took another's number; the state is polled, as games read a
joystick each frame and DOS read the game port: each axis raw and calibrated, from -32767 to 32767 with 0 at rest, the
hats' directions, the buttons, and a count of reports that tells a program whether anything moved. A calibration (each
axis's least, rest and most, and a dead zone) belongs to a kind of device, its vendor and product, as games and
Windows's control panel calibrated a model: the kernel keeps 16, applies one to every device of its kind, plugged in
then or later, and an axis without one uses its driver's. Tested on the host (`joystick_calibration.c`).

HID joysticks are read from their report descriptors by `lib/usb/src/hidjoy.c`: a walk of the descriptor's input
fields, each with its usage and its top-level application collection, which any HID parser can be written on, and on
it the joystick parser, which takes a Joystick, Game Pad or Multi-axis Controller collection's axes, hats and buttons
from the first report that has any. The HID driver offers each interface without a boot keyboard to it first
(`drivers/usb/gamepad.c`), before it is taken as a mouse: a gamepad's X and Y made it a tablet before. An axis's
default centre is the middle of its logical range. Its tests parse the descriptors of a DualShock 4, a DualSense, a
Switch Pro Controller and an Xbox One controller over Bluetooth, as the devices sent them; a Switch Pro Controller
over USB reports only after Nintendo's own handshake, which is left out, and Sony's pads report over USB as they are.

Xbox controllers are not HID devices: the Xbox 360 controller's interface FF/5D/01, which many third-party gamepads
copy, sends 20-byte reports on its interrupt endpoint, and the Xbox One and Xbox Series controllers' interface 0,
FF/47/D0, speaks GIP, whose messages have a 4-byte header (command, flags, sequence, length), and reports only once the
host has turned it on with GIP's power message. `drivers/usb/xboxpad.c` decodes both and makes GIP's replies (power on
after the controller's announcement, an acknowledgement for each message that asks for one, the Xbox button's
among them), tested on the host; `gamepad.c` sends them from deferred work, as the reports come in the interrupt.
Both give the sticks' Y down positive, as HID does, buttons in the same order (A, B, X, Y, LB, RB, View, Menu, the
sticks pressed, Xbox), and the directional pad as a hat. Their sticks have a dead zone of an eighth of their travel
until calibrated, as they rest near, not at, their centre. The protocols are written from their public descriptions
and captures of the controllers; Linux's xpad, GPL-2.0-only, was not used. Wireless receivers, and Xbox One
controllers whose firmware needs more than the power message, are left for when one can be tried.

The VDM feeds DOSBox's game port emulation (port 201h, and INT 15h AH=84h on it), which SDL's mapper fed, from the
interface (`dosbox/vdm/joystick.cpp`), as VDM.INI's joysticktype says: with auto, joystick A is the first device's
first two axes (or its first hat while pressed) and two buttons, and joystick B the second device, or the first one's
next two axes and buttons, as DOSBox's four-axis type. With no device, the port reads FFh and INT 15h AH=84h sets the
carry, as on a PC without a joystick. `JOYSTICK` (`apps/joystick`) lists the devices, shows one's axes, hats and
buttons as they move, and calibrates one: where its axes rest, then how far they go, an axis resting within a
twentieth of an end taken as a trigger; it keeps the calibrations in `\DOS64\JOYSTICK.INI`, by vendor and product,
which `JOYSTICK /LOAD` sets again at start-up from AUTOEXEC.BAT, as `MIXER /LOAD` does the volumes, and CONFIGURE's
Start-up category adds that line.

### D350: Graphics tablets: the kernel's HID takes them, the pen is the mouse, and group 06h's 50h and 51h give the rest

2026-12-22. USB graphics tablets are HID interfaces, and the kernel's USB core takes every HID interface itself (D138),
so tablets are in the kernel too: `drivers/usb/tablet.c`, which the HID driver offers each interface it does not take
as a boot keyboard before it takes it as a mouse. A loadable driver would have needed the core to give up interfaces
it takes as mice, and the pen is the kernel's mouse anyway. What can be tested on the host is in `lib/usb/src/pen.c`.

- **HID digitizers.** A report descriptor has a pen when an input is inside an application collection of the
  Digitizers page's Pen (0D:02), or inside a Stylus (0D:20) inside a Digitizer (0D:01); a touch screen's or touch
  pad's finger is not a pen, and such a device stays a mouse or nothing. The pen's fields are taken by report ID, up
  to four reports (the XP-Pen Deco 01 V2 has the same pen in reports 7 and 8): X and Y, In Range, Tip Switch, Tip
  Pressure, Barrel Switch, Secondary Barrel Switch or, without it, Secondary Tip Switch (Huion's second barrel
  button), Eraser, Invert, Tilt X and Tilt Y. A report of another ID, the mouse that Huion's tablets have beside
  their pen, goes to the mouse as the HID driver would send it. A pen without In Range is in range whenever it
  reports; out of range its tip is up whatever its bit says. The eraser touching is the tip, with the eraser's flag,
  as Invert is. Tilt is in degrees: through its physical range when its unit is degrees (14h), with its exponent;
  otherwise its logical values are taken as degrees, as the tablets that give no unit mean them (DIGImend's
  recordings); either way kept within 90.
- **Wacom's own protocol.** Tablets from before HID's digitizers come up as boot mice and speak Wacom's protocol once
  told to: SET_REPORT of feature report 2, `{2, 2}`. They are found by vendor and product in a table, for now the
  PenPartner (056A:0000), which QEMU's `usb-wacom-tablet` is. Its packet is report 2: X and Y to 5040 and 3780, a flags
  byte (80h proximity, 40h the barrel's button, 20h the eraser), and the pressure as a signed byte, -127 for none,
  so 0 to 254. QEMU never sets the proximity bit, so a tablet is in range until it has sent a packet with it; the tip
  touches from a pressure of 24, a pen resting on the tablet and not one hovering. The packet's facts were learnt
  from QEMU's emulation and from what Linux's wacom driver says of the tablet, both GPL; their code is not used.
  Wacom's later protocols (Graphire, Intuos, Cintiq) wait for a tablet to test them with.
- **The pointer.** Each tablet registers a mouse (`USB pen ...`) and a pen (`kernel/src/dev/pen.c`). While the pen is
  in range the pointer goes where it points, the tablet's whole surface the whole virtual screen within the range
  programs set (`mouse_report_absolute()`); the tip is the left button, the barrel's buttons the right and the
  middle. Out of range the buttons are let go and the pointer stays, so a mouse goes on from there.
- **The VDM.** DOSBox's mouse driver follows DOS64's mickeys (D066), and absolute moves counted none. They now count
  what a mouse would have counted for the pixels the pointer went, at the program's mickey ratio, as MouseKeys' moves
  do: at DOS64's and DOSBox's default ratio the DOS program's pointer goes as far as DOS64's. DOSBox's seamless mode,
  which takes absolute positions, follows a host window's pointer and is not used. With an acceleration profile
  other than Normal or a sensitivity other than 50, which the VDM copies to DOSBox (D272), the DOS pointer drifts
  from the pen's place until it reaches an edge.
- **The calls.** Group 0Ch's functions are INT 33h's by their low byte up to 3Fh and the network's from 40h, so the
  pen's are in group 06h, devices: `DOS64_SYS_PEN_STATE` (0650h), the last report of any tablet and the number of
  tablets, and `DOS64_SYS_PEN_READ` (0651h), the reports since the last call, oldest first, from a queue of the last
  64, so that a drawing program polling at its frame rate has every point of a stroke. A report, `dos64_pen`, has
  the flags (in range, tip, the two barrel buttons, eraser, and whether the tablet tells pressure and tilt), the
  pressure scaled to 0 to 65535 whatever the tablet's levels, which it gives too, the tilt in degrees, the pointer's
  position in the virtual screen's coordinates, the pen's on the tablet with the tablet's largest, which tablet, and
  the time in milliseconds. `libdos64` has `dos64_pen_state()` and `dos64_pen_read()`.

Not done: touch digitizers (fingers), tablets' own buttons and wheels (Wacom's ExpressKeys, Huion's frame keys sent on
vendor pages), several pens on one tablet told apart by their serial numbers, and a setting to map part of the tablet
to the screen or keep its aspect.

### D351: A device has 50 ms after its port's reset, as Linux gives it, not the specification's 10

2026-12-22. After a port's reset, a hub's or a root port's on any host controller, DOS64 leaves the device alone for
`USB_RESET_RECOVERY`, 50 ms, before its first request. The 10 ms of USB 2.0's reset recovery (TRSTRCY, 7.1.7.5) are
a minimum the device may ask more than, and some do: the full speed mouse `258a:1007`, behind a Genesys `05e3:0610`
hub with one transaction translator, left its first request (GET_DESCRIPTOR of the device descriptor at the default
address) unanswered for the whole 2 s timeout after 10 ms and after 25, and answered it at once after 40 and after 50,
on the real machine. The slot contexts were right in each case (the hub's slot a hub with its ports and think time,
the mouse's naming the hub's slot and port as its translator), and the request a second time worked, so the device
was not ready, not the path to it. Linux waits 10 ms plus 40 after every port's reset, which is why its first try
worked. Enumeration takes 40 ms more a device; a device that answers sooner loses nothing else.

### D353: PING's requests of up to 65,500 bytes, in fragments

2026-12-22. D315 put fragments together and sent datagrams larger than the MTU, but PING's own requests stayed at
1472 bytes: `net_icmp_echo()` built them in the stack's `scratch` of 1500 bytes, the kernel kept a static buffer of
1472 for their data, and `DOS64_SYS_NET_ECHO` and PING refused more.

- **The stack:** `net_icmp_echo()` takes up to `NET_ICMP_ECHO_MAX`, 65,507 bytes, what an IPv4 datagram holds after
  the ICMP header, and builds what does not fit in `scratch` in `large`, as UDP does; `net_ipv4_send()` cuts it into
  fragments. Their reply comes in fragments and is put together by D315's reassembly, whose 4 datagrams of 65,535
  bytes and 30 seconds are enough for a request a second.
- **The system call:** `<dos64/syscalls.h>` names the limit, `DOS64_NET_ECHO_MAX` (65,507). `dos64_net_echo`'s
  `length` and `reply_length` were already 16-bit, so the structure and its size are unchanged and programs built
  before keep working. The kernel takes the request's data from the heap for each request, up to 64 KiB, and gives
  it back once it is sent, instead of a buffer kept for good; with no room it fails with `DOS64_E_NO_MEMORY`.
- **PING:** `-l` takes 0 to 65,500, as Microsoft's PING does, with its message for a value out of range.

Tried in LEMU on QEMU's user network with VIRTIO.SYS: 1473, 4000, 8000 and 65,500 bytes to 10.0.2.2, 20 requests of
65,500 bytes in a row (45 fragments each way), and 1473 and 8000 bytes to an Internet host through it, every one
answered; 65,501 is refused. A host on the Internet that answers small pings and not large ones is the network's doing:
the host itself got no answer to them either.

### D354: TCP's sender recovers with the peer's SACK blocks (RFC 6675), and as NewReno without them (RFC 6582)

2026-12-22. D307's receiver tells what came after a gap, but its sender read no SACK blocks: after three duplicate ACKs
it sent the first segment not acknowledged again, left its congestion window inflated by three segments without
deflating it, and after a timeout sent everything from the first byte not acknowledged. A second loss in a window
waited for the timer, at least 200 ms, and cost every segment after the hole. The sender now recovers as the RFCs say:

- **The scoreboard** (`net/core/tcp_sack.c`) keeps up to `NET_TCP_SACKED` (16) runs the peer SACKed, in order and
  apart, rather than a mark for each byte, as RFC 6675, section 3, allows; the cumulative ACK trims them, blocks below
  it (D-SACKs) or past what was sent are cut, and with no room the highest run is forgotten, which makes its bytes look
  unSACKed: at worst sent again. Between two runs the bytes of a hole have the same runs above them, so IsLost() is one
  answer for the whole hole and SetPipe() and NextSeg() go from hole to hole. They are pure functions, which the host's
  tests drive with RFC 6675's definitions. IsLost() counts runs for its "DupThresh discontiguous SACKed sequences",
  together with its "more than (DupThresh - 1) * SMSS bytes".
- **With a peer that permits SACK** (RFC 6675, 5): a duplicate ACK is one that SACKs what was not; the third, or the
  first after which IsLost(HighACK + 1) holds, starts the recovery. RecoveryPoint is HighData; ssthresh and the window
  become half of FlightSize, less what Limited Transmit sent (RFC 5681's equation 4, two segments at least); the first
  segment not acknowledged goes again, up to the first SACKed byte, and sets HighRxt and RescueRxt. Then, at each ACK,
  while the window has a segment's room beyond the pipe, NextSeg()'s rules choose: a hole deemed lost, new data the
  peer's window takes, a hole below the highest run not deemed lost yet, and once a recovery the rescue of the tail.
  A cumulative ACK of RecoveryPoint ends the recovery, the window at ssthresh. RFC 6298's timer is restarted by each
  ACK of new data, as section 6 allows.
- **The rescue retransmission** (rule 4) is only of bytes past HighRxt. The rule's text would also send again, a third
  time, the last hole below the highest run once the cumulative ACK passes RescueRxt; that segment was sent again by
  rule 1 or 3 already, so rule 4 is left for a tail nothing told of, which is what it is for.
- **Without SACK** (RFC 6582): the third duplicate ACK in RFC 5681's sense starts the recovery when the ACK covers more
  than `recover`; the window is ssthresh and three segments, and each later duplicate ACK grows it by one. A partial
  ACK sends the next hole at once, deflates the window by what it acknowledged and adds back a segment, and keeps the
  recovery; only the first restarts the timer. A full ACK ends it, with the window at min(ssthresh, FlightSize + SMSS).
  `recover` starts at the ISS taken as the byte before the first, so that a loss of the very first data segment is
  recovered too.
- **Limited Transmit** (RFC 3042; RFC 6675, 5, step 3): the first two duplicate ACKs send new data, as far as the pipe
  leaves room in the window with SACK, two segments past the window without.
- **Timeouts** (RFC 6298, RFC 5681, RFC 6675, 5.1): a timeout ends any recovery, sets RecoveryPoint to HighData so that
  none begins until all that was sent is acknowledged, and forgets the scoreboard, as RFC 2018 says, the receiver
  being allowed to throw SACKed data away. Going back from the first byte not acknowledged, what ACKs SACK afterwards
  is skipped, and not counted on its way. ssthresh comes down at the first timeout of a segment only, as RFC 5681
  says, and from all the data outstanding: before, each later timeout halved again what had just been sent again.
  A segment sent again is never timed (Karn's rule), which the fast retransmit broke.

Nothing changes in `<dos64/syscalls.h>` or the driver ABI: the connection's structure, `net/include/net/stack.h`, is
the kernel's own.

In LEMU, with 1% and 3% of TCP segments lost on their way, 16 MB went 1.7 to 2.5 times faster between two DOS64s,
with SACK, and 2.4 times faster at 3% to QEMU's user networking, whose TCP has no SACK (at 1%, as fast as before, a
loss a window); without loss, as fast as before (TESTING.md, "TCP's loss recovery").

### D355: A-MPDUs sent by IWX.SYS: a queue for each TID, the firmware's own sessions, and M25's last tasks

2026-12-22. The AX210's uploads were single frames, every data frame from the station's queue of the management TID
(D342): 17 Mbit/s up at 5 GHz where 60 came down. IWX.SYS now sends A-MPDUs. How the firmware wants it was learnt on
the card, the first way failing:

- **The layer's sessions, first.** IWX.SYS declared `DOS64_WIFI_DEVICE_AMPDU_TX`, so that the layer asked the access
  point for a Block Ack session of TID 0 (D309), and on `DOS64_WIFI_BA_TX_START` enabled the TID's queue, as OpenBSD's
  `iwx_sta_tx_agg_start()` does once net80211's session is agreed. With CCMP in the firmware the access point never
  answered: three requests, no ADDBA response. With `/SOFTCCMP` it answered at once. The firmware, which then has the
  pairwise key, decrypted the access point's ADDBA response and kept it: its microcode, of the rate scaling in the
  firmware (TLC_MNG_CONFIG), manages the station's Block Ack sessions to send itself, which Linux's iwlwifi, read as
  a reference only, tells mac80211 with `TX_AMPDU_SETUP_IN_HW` and by never calling its own session code with such a
  firmware. A session the layer set up with `/SOFTCCMP` made no A-MPDU either: 22,703 frames went one at a time from
  the TID's queue, no BA_NOTIF came.
- **So the firmware's sessions.** IWX.SYS leaves `DOS64_WIFI_DEVICE_AMPDU_TX` clear: the layer asks nothing. It gives
  each TID of QoS data its own queue instead, as iwlwifi gives each TID of a station one: the first QoS data frame of
  TID 0 to 7 to the access point asks for it, and SCD_QUEUE_CONFIG for the station and the TID makes it once the
  contexts are free (the frames meanwhile on the station's queue), with a ring of 256 slots made the first time and
  kept; the firmware picks the queue's number. From then on the TID's QoS data frames, not the QoS Nulls nor group
  frames, go to that queue, numbered by the layer, and the firmware asks the access point for the session, sends
  A-MPDUs and takes the Block Acks. A queue the firmware does not give is not asked for again on that connection.
- **The firmware's management frames protected.** The firmware's ADDBA request is a robust management frame, which
  a connection of protected management frames requires protected. The pairwise key is given with the management frame
  protection flag (`IWX_SEC_KEY_FLAG_MFP`, ADD_STA_KEY's `STA_KEY_MFP`) when the connection protects them, as iwlwifi
  gives it to such a station, which IWX.SYS tells from the association request the layer sends: its RSN element's
  MFPC, which the layer sets only then. The layer's own protected management frames are still the layer's, sent as
  they are.
- **Their frames done.** A TX response of a TID's queue tells a frame sent alone, whose SSN, which counts the ring's
  slots and not sequence numbers on these devices, frees the queue up to it, or an A-MPDU, whose frames the compressed
  Block Ack notification (BA_NOTIF) that follows frees, by each queue's TFD index, as `iwx_rx_tx_cmd()` and
  `iwx_rx_compressed_ba()` do. The stall watch and the latency of D342 count every queue.
- **The teardown.** The station's flush drops the TIDs' queues' frames too, and the queues are removed after it and
  after the Block Ack sessions received (D342), before REMOVE_STA, as `iwx_deauth()` disables its aggregation queues.
- `/NOAMPDUTX` keeps every frame on the station's queue, for comparing; `/NOAMPDU` now does both. The log tells each
  TID's queue, the first Block Acks, and at the end the frames sent from the TIDs' queues, in A-MPDUs and acknowledged.

The commands and notifications are `cmd.c`'s, tested on the host: the frames a TID's queue takes, SCD_QUEUE_CONFIG of
a TID, the association's MFPC and the key's flag, the TX responses' SSN, BA_NOTIF's queues, the ring's advance.

**M25's other tasks on the card.** What their text asked and the runs had not shown:

- **WPA2 with CCMP in the firmware.** The router is WPA2/WPA3, and the layer joined it with WPA3 whenever given a
  passphrase. A PSK of 64 hexadecimal digits is WPA2's key itself, which SAE cannot take as its password; the layer
  took it for one, as any passphrase. It now joins a network that takes PSK too with PSK, as wpa_supplicant tells its
  `psk` from its `sae_password`; `WIFITEST JOIN /PSK` reckons the passphrase's PSK (PBKDF2) and gives its digits.
- **802.11n alone.** The router is of 802.11ax; IWX.SYS's `/11N` gives the layer neither the VHT nor the HE
  capabilities, so that the card joins at 802.11n's rates and widths, as at an 802.11n router.
- **2.4 GHz's way back to 20 MHz** flushed the station's queue as it began (D342), after the stall had ended in a run:
  the 4-way handshake's message 4, queued meanwhile, went with it, and the access point disassociated the station. The
  frames queued are now given 200 ms to go first; only those still stuck are flushed.
- **6 GHz's secondary channel busy.** The 6 GHz joins of these runs, on 160 MHz, stopped at the 4-way handshake's
  message 2: no TX response, and the firmware's MONITOR_NOTIF told the extension channel's CCA busy, as D342 saw at
  2.4 GHz, until the access point deauthenticated the station (reason 7). D345's join there had gone. At 5 and 6 GHz
  the station now sends on its primary channel's 20 MHz from then on, ADD_STA and TLC_MNG_CONFIG of 20 MHz with its
  PHY context left as it is, so that it still receives on the whole channel and the access point needs no telling, on
  that notification or on a stall of its queue there. The frames queued are kept, to go on 20 MHz: message 2 flushed,
  in the next run, was not asked for again before the access point gave the station up. Later joins in that band send
  on 20 MHz from the start, until the driver is loaded again, as 2.4 GHz's stay on 20 MHz (D342).

Measured on the AX210 in the VM of D342, to the router at `172.21.2.1:8103`, 16 MB each way, A-MPDUs received and
sent, and with `/NOAMPDUTX`; `/11N` without `COUNTRY=`, the others with `COUNTRY=034`:

| Band, width, mode          | Join                   | Pings lost, average   | 16 MB down   | 16 MB up     |
|----------------------------|------------------------|-----------------------|--------------|--------------|
| 5 GHz, 80                  | 802.11ax, WPA2 (PSK)   | 0 of 40, 3 and 1 ms   | 300.5 Mbit/s | 338.4 Mbit/s |
| 5 GHz, 80                  | 802.11ax, WPA3         | 0 of 40, 6 and 2 ms   | 290.2 Mbit/s | 332.7 Mbit/s |
| 5 GHz, 80, `/NOAMPDUTX`    | 802.11ax, WPA3         | 0 of 40, 3 and 1 ms   | 60.1 Mbit/s  | 17.6 Mbit/s  |
| 2.4 GHz, 20                | 802.11ax, WPA3         | 0 of 40, 3 and 3 ms   | 104.7 Mbit/s | 112.4 Mbit/s |
| 2.4 GHz, 20, `/NOAMPDUTX`  | 802.11ax, WPA3         | 0 of 40, 4 and 5 ms   | 35.1 Mbit/s  | 15.5 Mbit/s  |
| 6 GHz, 160, sending on 20  | 802.11ax, WPA3         | 2 of 40, 68 and 34 ms | failed       | 5.5 Mbit/s   |
| 5 GHz, 40, `/11N`          | 802.11n, WPA2 (PSK)    | 0 of 40, 3 and 1 ms   | 175.5 Mbit/s | 145.8 Mbit/s |
| 5 GHz, 40, `/11N`          | 802.11n, WPA3          | 0 of 40, 4 and 1 ms   | 155.0 Mbit/s | 171.1 Mbit/s |
| 2.4 GHz, 20, `/11N`        | 802.11n, WPA2 (PSK)    | 0 of 40, 3 and 3 ms   | 42.6 Mbit/s  | 75.7 Mbit/s  |

Each transfer sent some 22,000 frames in A-MPDUs, of 2 to 20 frames each in the first Block Acks logged, 94 to 98 % of
them acknowledged at their first try. The downloads rose with the uploads: the station's TCP ACKs go aggregated. At
802.11n the rate scaling reached MCS 15 with the short GI, 300 Mbit/s on 40 MHz and 144.4 on 20. The router's network
at 2.4 GHz is of 20 MHz now. At 6 GHz a neighbour kept the 160 MHz channel's secondary busy through these runs: the
station sends on 20 MHz and joins, but the access point's frames hardly reached it, and the download got nothing in
its 30 seconds; D345's 6 GHz figures were taken before.

### D356: A USB microphone's volume is its gain, up to its feature unit's maximum, in the unit's own steps

2026-12-22. D348 made 100 of every volume 0 dB, or the unit's maximum below it, and the rest the 48 dB below. That
suits a way to the speakers, but a microphone's feature unit is mostly gain above 0 dB: a Generalplus 1B3F:2008
headset's microphone goes from -12 dB to +33 dB in steps of 1.5 dB, so the kernel's 80 gave it -2.4 dB, 35 dB less
than the +33 dB Linux leaves it at. Its recordings had speech peaks at -24 dBFS, and the 1 kHz of its own earphones
was 35 dB quieter than under Linux. So a recording's volume, MIC or LINE, now reaches the unit's maximum at 100,
linear in decibels over the 48 dB below it, or the whole range when it is smaller: that microphone's 80 is +24 dB, its
0 the -12 dB it can go down to. An output keeps 0 dB at 100 unless its range is all gain, then its maximum. Each value
goes to the nearest of the unit's steps from its minimum, the resolution UAC 1's GET_RES and UAC 2's RANGE give, as
a device may refuse others. With the headset passed to QEMU's xHCI, the room's noise recorded at -68 to -73 dBFS RMS
before, and at -41 to -45 at 80 and -35 to -37 at 100 after, where Linux recorded -45 at +24 dB and -40 at +33 dB.

A feature unit's automatic gain control, which UAC 1 and 2 give a bit and a pair of bits of its controls, is turned
off as the device comes, as it would undo the volume set: the same microphone's unit has one.

### D357: USBAUDIO.SYS leaves out the first frame a device records after a pause in its packets

2026-12-22. The Generalplus 1B3F:2008 headset begins what it sends after the host stopped asking for a while with
one sample near full scale (+32000 or so), then the sound; Linux's recordings of it start with one too. The stream's
start is such a pause, and so is each packet that ends empty or lost, which QEMU's passing through of a real device
gives about ten times a second on a busy host: each was a click in DOS64's recordings, and with the millisecond missing
around it, the "speckles and cuts" heard in MIXER's test. USBAUDIO.SYS now leaves out the first frame of the first
packet with data after the stream starts and after a packet lost or empty, a 21 us gap that cannot be heard, where
the click could. Recordings had 1 to 5 such clicks in 3 to 5 s before, each at the packet after empty ones, and
none after in 15 s at the microphone's 100 and 11 s at 80, MIXER's test among them, which lost no frame either. The
empty packets themselves come from the passing through, as QEMU's host side fills them late, and are not the
driver's, it seems: with more of QEMU's isochronous buffers (isobufs=16), one of two 5 s recordings had none, and the
other 35 against 51 and 56 without.

### D358: Bluetooth: the host in the kernel, its controllers' USB transport with it, and group 06h's calls from 60h

2026-12-22. M28 brings Bluetooth's keyboards, mice, gamepads and headphones, which must work at the prompt with no
command, in EDIT and in the VDM, as USB's do. The design, written from the Bluetooth Core Specification (5.4); FreeBSD's
`ng_hci` and `ng_l2cap` and NetBSD's `bluetooth` stack, BSD-licensed, may be read and their ideas used with
attribution; BlueZ and Linux's `btusb`, GPL-2.0, only to learn how controllers behave, their code not used.

- **The host is the kernel's**, in `drivers/bluetooth`, built into the kernel image as the USB core is, as D289 put
  802.11 in the kernel once for every Wi-Fi card: HCI (the controllers, their commands and events, inquiry and LE
  scanning, connections), L2CAP (signalling and channels over BR/EDR's ACL links, and LE's fixed channels and
  credit-based ones), SDP's client (to read a HID device's descriptor and an audio device's records), ATT and GATT's
  client (services, characteristics, notifications), SMP (LE pairing) and BR/EDR's Secure Simple Pairing, the paired
  devices' keys, and the HID profile over both, which feeds the kernel's keyboard, mouse and joystick interface
  (D349) as USB's HID does. A keyboard must come back at the prompt after a restart, before any `CONFIG.SYS` line:
  that is the kernel's to do, as it does USB's keyboards. What is pure (packets built and taken apart, parsers, the
  key file, the cryptography's functions) is in files the host's tests compile.
- **The USB transport is the kernel's too**, `drivers/usb/bluetooth.c`, beside HID and storage in the USB core
  (D138), since laptops' built-in controllers are USB devices of Bluetooth's class (E0h/01h/01h) and the keyboards
  behind them must work from the start: HCI commands on the control endpoint, events on the interrupt endpoint, ACL
  data on the bulk endpoints, the isochronous interface (SCO) taken with them for HFP later. A controller is plugged
  in or out at any time.
- **Loadable drivers**: what not every machine needs. A vendor's setup, such as Intel's and Realtek's firmware, which
  their controllers need before they answer the standard commands, is a module (`BTINTEL.SYS`, `BTRTL.SYS`) that the
  driver ABI will let register a setup for its USB IDs, called before the layer starts the controller; the audio
  profiles, A2DP's AVDTP with its SBC encoder, AVRCP's volume and HFP over SCO, are `BTAUDIO.SYS`, a device of the
  kernel's mixer (D163) over L2CAP channels and SCO links the ABI will give it. The ABI grows when those tasks come;
  until then a controller that needs firmware is logged and left alone.
- **BR/EDR and LE**: a controller is used for both when it has both (its LMP features say), and a device is known by
  its address: a dual-mode device's BR/EDR address and its LE public address are one device. A scan runs BR/EDR's
  inquiry (the General Inquiry Access Code, with RSSI and extended inquiry responses where the controller has them),
  then LE's active scanning, then asks the names of the BR/EDR devices that gave none; names come from extended
  inquiry responses, LE's advertising data and scan responses, and remote name requests, and what a device is from
  its class of device (BR/EDR) or its appearance (LE).
- **Events in the interrupt**: the USB transport puts the packets together from the endpoints' transfers, and the
  layer takes each event as it comes, in the interrupt, updating its tables with interrupts off; commands go one at
  a time, from system calls and deferred work, which wait for their Command Complete or Command Status; ACL data goes
  to deferred work, as L2CAP's work may wait.
- **The paired devices' keys** are in `\DOS64\BLUETOOTH.INI`, which the kernel reads as a controller starts and
  writes as a device is paired or forgotten, so that they survive a restart and a reconnection needs no program: a
  section a device, named by its address, with its address type, the address of the controller that paired it (keys
  belong to that pair of addresses), its name and kind, and its keys in hexadecimal: BR/EDR's link key and its type,
  LE's long-term key with its EDIV and Rand, its IRK and its identity address. A machine with two controllers keeps
  each one's devices apart.
- **LE's private addresses**: LE devices change their address every few minutes. A device that pairs gives its IRK
  and identity address through SMP's key distribution; each advertising report from a resolvable private address
  (its two top bits 01) is checked against the IRKs kept with SMP's `ah` function (AES-128, mbedTLS's, as the 802.11
  layer has it): a match is that paired device, known by its identity address. The controller's resolving list
  (Link Layer privacy) is used where it has one, to let its background scan find them; the host checks either way.
  DOS64's own LE address stays its public one until a task asks for privacy.
- **The system calls**, group 06h from 60h to 6Fh, after the joysticks' (40h) and the pens' (50h), as Bluetooth's
  devices are devices: `DOS64_SYS_BLUETOOTH_CONTROLLER` (0660h) describes controller n (from 0, in the order they
  were plugged in; one unplugged leaves its number to the next): its address, versions, manufacturer, features,
  whether it is on and whether it scans; `DOS64_SYS_BLUETOOTH_POWER` (0661h) turns it on (reset and set up again) or
  off (reset, nothing more: no scan, no connection, nothing heard); `DOS64_SYS_BLUETOOTH_SCAN` (0662h) starts a scan
  of so many seconds and returns at once; `DOS64_SYS_BLUETOOTH_SCANNING` (0663h) tells whether it goes on;
  `DOS64_SYS_BLUETOOTH_DEVICES` (0664h) gives the devices heard, and later the paired ones, each with its address
  and its type, its name, its kind, its class of device or appearance, its signal and flags. Pairing takes the next
  numbers, as its task comes: `DOS64_SYS_BLUETOOTH_PAIR` (0665h) starts pairing a device and returns at once;
  `DOS64_SYS_BLUETOOTH_PAIRING` (0666h) tells its state, with the passkey a keyboard must type or the number to
  compare, and takes the user's answer; `DOS64_SYS_BLUETOOTH_FORGET` (0667h), `DOS64_SYS_BLUETOOTH_CONNECT` (0668h)
  and `DOS64_SYS_BLUETOOTH_DISCONNECT` (0669h) do as they say. `libdos64` wraps each.
- **`BLUETOOTH`** (`apps/bluetooth`) is the program: it shows the controllers, turns one on and off, scans and lists
  the devices around with their names and kinds, and, as their tasks come, pairs, lists the paired devices,
  connects, disconnects and forgets them.

### D359: Bluetooth's first layer: controllers over USB, set up, scanning, and BLUETOOTH's list

2026-12-22. The first part of D358's host: controllers come and go, are set up and turned on and off, and scan.

- **The USB transport** (`drivers/usb/bluetooth.c`) is offered each interface before the loadable drivers are, and
  takes those of Bluetooth's class, E0h/01h/01h: the first, with an interrupt IN endpoint and bulk IN and OUT ones, is
  a controller, and a second of the device, the isochronous one of SCO, goes with it, left alone. A command is a class
  request to the device (`bmRequestType` 20h, `bRequest` 0, `wIndex` the interface) whose data stage is the packet.
  The interrupt endpoint is listened to a packet (16 bytes at full speed) at a time and the bulk IN endpoint 1 KiB at a
  time; the pieces are put together by the length in each packet's header (`hci_reassemble()`), so that an event or an
  ACL packet longer than a transfer, or ending at one's end with no short packet after it, comes whole, and one too
  long for its 1028 bytes is dropped. A controller unplugged is taken from the layer before its memory goes, which is
  freed by deferred work queued after any work that may hold it.
- **Events in the interrupt**: the layer (`drivers/bluetooth/bluetooth.c`) takes each event where the transport hands
  it, with interrupts off: a Command Complete or Command Status of the command waiting wakes it with its status and
  return parameters; inquiry results (plain, with RSSI, extended), LE advertising reports and remote names go into the
  controller's table; a Hardware Error starts the controller again from deferred work. ACL data is dropped until
  L2CAP comes. An event that reports several devices is taken as one record a device, each record's fields together,
  as FreeBSD's `ng_hci` reads them; every controller tried sends one device an event.
- **Commands**, one at a time, wait for their result, 2 s (5 s for a reset); a controller's busy flag keeps the scan's
  steps and the system calls from overlapping, and its generation, which changes as it goes, tells a waiting command
  that its controller went away. Its slot is static, so nothing waiting touches freed memory.
- **Setting a controller up**: HCI Reset; Read Local Version Information, Read Local Supported Features and Read
  BD_ADDR, which must work; then, each allowed to fail, Set Event Mask (every event up to LE Meta but the reserved
  ones), Write Inquiry Mode (extended inquiry responses when the features have them, else RSSI), Write LE Host Support
  and LE Set Event Mask (the events of 4.0) on a controller with LE. The controller is neither discoverable nor
  connectable, as after a reset, until pairing needs it. Off is a reset and nothing more.
- **A scan** is steps of a 100 ms timer of the kernel's that runs only while a controller scans: an inquiry of the
  General Inquiry Access Code for the seconds asked in units of 1.28 s (cancelled 2 s past its end if no Inquiry
  Complete came), then LE's active scanning, 30 ms of each 60 ms from the public address, for the seconds asked, with
  duplicates reported so that the signal stays fresh, then a Remote Name Request, with the page scan repetition mode
  and clock offset the inquiry gave, to each BR/EDR device that gave no whole name, one at a time, each waited for
  12 s at most (cancelled then). The kernel logs a summary as it ends: the devices, BR/EDR and LE, those named, and
  the inquiry results, advertising reports and names counted.
- **The devices** (`drivers/bluetooth/devices.c`): 64 a controller, one an address, where a BR/EDR address and an LE
  public one are one device and an LE random one is a device of its own; the one heard longest ago makes room. Each
  report adds what it tells: its signal, class of device, appearance, page scan values, and its name, whole or
  shortened, which a shortened one does not replace. Its kind is from its appearance, the Assigned Numbers'
  categories and the HID subcategories, and otherwise from its class of device, its major class and, for audio and
  peripherals, its minor class. `DOS64_SYS_BLUETOOTH_DEVICES` gives them the strongest first, then those without a
  signal, with addresses written most significant byte first.
- **`BLUETOOTH`**: alone it lists the controllers; `ON` and `OFF`; `SCAN [seconds]` starts a scan, shows a dot each
  second while it goes on, and lists the devices: address, type (BR/EDR, LE, both, LE random), kind, signal and name,
  UTF-8 as native programs write it. `/C:n` chooses the controller.

Tested with a CSR8510 A10 USB dongle (`0a12:0001`, Bluetooth 4.0, BR/EDR and LE, one of the clones whose bcdDevice is
88.91h) passed through to QEMU's xHCI: it was set up as it came (version, features, address), scanned, turned off
(a scan then refused) and on, unplugged and plugged in again, and unplugged while it scanned, which ended the scan and
left the layer working. Its LE scans heard 9 or 10 devices around, with their signals; BR/EDR's inquiry ran its time
and ended with Inquiry Complete, but no device around was discoverable, so inquiry results and remote names are tested
on the host only so far.

### D360: HDA.SYS on real codecs: tested against Linux's dumps, and HDMI and DisplayPort on displays

2026-12-22. HDA.SYS had only played on QEMU's codec. The codec's half (`drivers/audio/hda/codec.c`) reaches the codec
only through a verb function, so its unit tests answer as codecs of a real machine answered, from what Linux dumped
of them (`/proc/asound/card*/codec#*`): an ASUS TUF Gaming B550M-Plus's Realtek ALCS1200A, and the HDMI codecs of its
Ryzen 7 5700G and of an RTX 5070. What they found, and what running there through VFIO found, was fixed: a way to a
DAC went through another pin (the analog loopback mixer's input from the rear microphone's jack, which became an
output); line outs were given the headphone amplifier; the microphone had no bias voltage (80% of the reference, else
50%, else 100%, as Linux gives an electret microphone); the output pins of a kind are ordered by association and
sequence, so the front line out chooses the DAC; the audio function group is waited for until it reports D0; Realtek's
ALC899, ALC900, ALCS1200A and ALC1220 get the coefficient Linux's driver sets first (bit 1 of coefficient 7 of widget
20h cleared); unsolicited responses in the RIRB are passed over; and AMD's, ATI's and NVIDIA's controllers are told
to snoop, as Linux tells them, by their PCI registers 42h (AMD and ATI southbridges) and 4Ch to 4Eh (NVIDIA).

A codec with no analog output pins, a graphics card's, plays on a display: the first HDMI or DisplayPort pin, or
device of a multi-stream pin, whose presence detect sees one when the driver loads. The pin selects its first
converter, plays, and sends the audio InfoFrame (HDMI's, or DisplayPort's secondary data packet; NVIDIA's DisplayPort
pins take HDMI's layout with DisplayPort's version and length); the converter has its digital output on and two
channels. The ELD names the connection and the display, which the announcement gives. Converters have no amplifier,
so such a device has no MASTER control, and the system volume is its volume. A controller whose displays are all
disconnected is left out, saying so. The displays' devices are registered after the sound cards', each kind in PCI
order, rather than all in PCI order as D166 had it: a graphics card's controller is often first on the bus, and device
0 plays when nothing chose another. AMD's own HDMI verbs (Linux's ATI channel allocation and ELD verbs) are not used:
its controllers play with the standard ones or not at all, untried with a display.

On artemisa through VFIO, the ALCS1200A played a 3 s tone in 142 interrupts and 141 periods (48 kHz, 1024 frames),
without underruns, and recorded the microphone input's noise floor; recorded through its own line out's jack (pin 14h
both output and input, an experiment not kept), the 1000 Hz tone came back at 1000 Hz, and 26 dB lower at MASTER 40
than at 80, so the analog path plays. The RTX 5070 played on the AOC U27G4R on its HDMI pin 4 the same way. The 5700G's
HDMI, without a display, was left out. Whether the sound is heard is the user's to say.

### D362: A driver speaks on the screen only as it loads; what it says later goes only to the kernel's log

2026-12-22. `dos64k_print()` wrote every line to the console, so a driver that spoke after it had loaded, as
USBAUDIO.SYS does when a headset is unplugged and plugged in again, or the USB network and Wi-Fi drivers when an adapter
comes, drew its lines over the screen of the program running, a game in a graphics mode in the VDM included. A DOS
driver spoke only as it loaded, from `CONFIG.SYS` or `DEVLOAD`, and the screen was then the program's. Now the line
always goes to the kernel's log (KLOG$, and COM1 or the screen as `log=` says), and to the console only while a driver
is being loaded, through `driver_load()`, whatever it was loaded by, or before the first program starts, while
`CONFIG.SYS` is read: a device plugged in as DOS64 starts is still announced. Once the shell runs, a device's coming and
going is in the log, at the prompt as well as in a program, as the kernel cannot tell a prompt from a program waiting
for a key. The line is drawn in the kernel's print path, not decided by each driver, so every loadable driver follows
it, and `/Q` keeps its meaning: the driver says nothing, to the log either. The kernel's own messages that belong to the
program in the foreground, as the request for another diskette, are not driver lines and still go to the console.
Writing to the console from deferred work also went through the cooked output's Ctrl-S check, which could wait for a key
there, in the middle of a program; after start-up, deferred work no longer writes to the console at all.

### D363: Keys typed while a DOS program ends or starts are kept, in order, with their shift state

2026-12-22. Keys typed while the VDM ended were lost, and those typed with Shift sometimes lost it: `MD U` arrived as
`MD`, `F.COM` as `fM`. Changing the keyboard's mode emptied the queue of raw events (D089) and cleared the modifiers,
so the keys the VDM had not taken yet were dropped, and a capital whose Shift went down before the change came out
small. Native programs never lost type-ahead, so D097's rule is kept and completed at the boundary:
- **Kernel:** when raw mode ends, the events nobody took go through the layout into the type-ahead buffer, as if typed
  then, in the new mode. The raw queue (`console/rawkeys.c`, unit tested on the host) keeps the shift and lock state
  as it stood before its oldest event, following the events as they are taken, so the keys left are typed from the
  state they were typed in, and the state they leave is the one the keys made. The modifiers are no longer cleared
  when the mode changes: every mode follows them, so a key held across the change stays held.
- **VDM:** DOSBox's keyboard holds eight scan codes and drops them all when it overflows, and what it holds is lost
  when the program ends. So the VDM takes a key from DOS64's queue only when DOSBox can pass it to the guest at once
  (DOSBox patch 0033), and holds them in DOS64's queue, which holds 128 events, while the BIOS's buffer has no room for
  them: until the BIOS has set it up, behind the keys typed before the program started (D097), and while it is full.
  A program that took INT 9 reads the keys itself, and keys typed with Ctrl or Alt held need no room, Ctrl+Break and
  hot keys, so those go to the guest anyway. A modifier held when the VDM takes the keyboard is pressed in DOSBox
  first. When the program ends, the BIOS's keys go back first, then those DOS64 kept, so the next reader gets every
  key, in the order typed; the most DOSBox can lose is the one key its controller holds as DOSBox ends.

### D364: While a sound card plays, the VDM's emulation yields to the mixer each emulated millisecond

2026-12-22. The VDM's sound (D171) comes from two fibers (D084), DOSBox's mixer and the thread that feeds DOS64's
stream, which ran only while the emulation slept, and DOSBox sleeps only when it is ahead of real time. On a machine
that cannot keep up, as QEMU without KVM is for Wolfenstein 3D, it never was: the stream stayed empty and the card
played silence, through USBAUDIO.SYS (a real headset passed through, and QEMU's `usb-audio`) as through HDA.SYS, while
native programs played. Now the frontend's GFX_PollAndHandleEvents, which DOSBox calls once each emulated millisecond,
yields to the other fibers while the audio device is open, so the mixer fills the stream as the device takes it. Mixing
in real time costs what it costs, so a machine too slow for it runs the program slower with sound, as DOSBox does on a
slow host; without a sound card nothing is heard, and the mixer keeps to the emulation's sleeps as before, costing it
nothing. Tested in QEMU: without KVM, Wolfenstein 3D's music reached `usb-audio` and HDA where both played nothing
before, the menu's music at -30 dBFS (about a quarter of it lost to underruns, as the emulation cannot keep up);
with KVM, as fast as before, the menu's music at -23 dBFS and the pistol at -14 dBFS on `usb-audio`, the music at
-24 dBFS on HDA; and with a Generalplus headset passed through, whose packets all carried the music with and without
KVM.

### D365: The VDM's machine keeps the real time while a native DPMI client runs, and has MTRRs of its own

2026-12-23. The emulated machine runs between the native client's slices (D099), but its time moved on only with the
cycles its CPU ran there, a few instructions and a jump to its next event: the BIOS's tick count moved 0.7 times a
second instead of 18.2 while a client ran, DOOM and CACHECHK crawled, and the benchmarks that time themselves with the
PIT or the BIOS's ticks gave scores many times too high. A client polling the VGA's status port saw the retrace's
time stand still for a whole slice. Now the time the client runs natively is the emulated machine's too:
- **Catching up:** idle() spends the client's time as the emulated CPU's cycles, at the configured cycles a
  millisecond, starting each millisecond it finishes, with its timers and interrupts, up to 100 ms at once. The time
  the emulated CPU itself runs (a reflected interrupt, a translated call, the machine's own millisecond) is its own,
  and is not counted again. The catching up stops at the first hardware interrupt the client takes, and the rest waits
  for a millisecond of the client's, as on the hardware the client runs between two of them: DOOM waits for its tick
  count to reach a value exactly, and can miss it when two come at once. Inside a hardware interrupt's handler, the
  time goes on without another.
- **Ports:** before a client's IN or OUT, the time up to that moment is spent within the current millisecond, so the
  retrace, the PIT's counter and the like move as the client polls them. A millisecond that ends runs the machine
  when the client takes interrupts; when it has them off, as while it times something with the PIT, the millisecond
  still ends and the next starts, with its timers, and the interrupts they raise wait in the emulated PIC for the
  machine's next run.
- An instruction the emulated CPU carries out on the devices' memory (D101) leaves the millisecond's cycles as they
  were, instead of ending it.

The MTRRs are the VDM's too. Programs that speed up video memory, as FASTVID does, read and write them with RDMSR and
WRMSR, which fault at ring 3; the VDM's video memory is the emulated adapter's, whose speed no memory type changes. As
with CR0, the host carries the instructions out for a native client, and the emulated CPU for a program at ring 0 or
in real mode, on a copy of the VDM's own: MTRRCAP gives 8 variable ranges, the fixed ones and write-combining; memory
starts write-back, the VGA window uncacheable, the BIOS areas write-protected and the linear framebuffer uncacheable;
a write is kept and read back, and one with reserved bits or types faults as on a CPU. No other MSR is reachable: its
RDMSR or WRMSR faults as before. Nothing reaches the processor's own MTRRs.

2026-12-23: the machine's time ran ahead of the clock in two ways, and DOOM's timedemo hung at its end about one time
in two, waiting thirty tics for its tick count to reach a value exactly while the count went at more than twice its
rate. A handler of the client's that runs nested from the emulated machine (a hardware interrupt's, or a real-mode
callback's) saw, at its first port, all the time the client owed from before as its own and spent it, and the catching
up that called it spent it again: now the client's time starts again whenever the host borrows the emulated CPU, and
what was owed before is owed again after. And idle() ended by running the emulated machine once more beyond the time
caught up, which could end a millisecond's cycles early or take a second interrupt right after the first: it no longer
does. With both, the tick count follows the clock, and the timedemo ended cleanly in every run since.

### D366: DOS64 hides its descriptor tables from programs where the processor can

2026-12-23. Without help from the processor, SGDT, SIDT, SLDT, STR and SMSW work in ring 3 and give the kernel's own
values. A DPMI client saw the low half of the GDT's address in DOS64's kernel space: MTRRLFBE, which looks for a free
GDT entry to put a call gate in, as it may under Windows 9x and CWSDPMI, made a selector for that address and ended with
a page fault. When the processor has user-mode instruction prevention (UMIP), DOS64 turns it on, and the five
instructions raise general protection faults in ring 3. The VDM's DPMI host carries them out for its clients in the
emulated CPU, which decodes their operands, with the values a client may see: no GDT (base and limit 0), no LDT
(selector 0), the real-mode interrupt table, and CR0 as the host already shows it to MOV from CR0 (D112). MTRRLFBE then
says it cannot read the LDT and ends, its own way of saying that it cannot set MTRRs here, which no ring 3 program can.
A native DOS64 program has no use for those instructions and ends with the fault, as it would for any privileged
instruction. Without UMIP, as on processors older than 2019 and virtual machines that do not offer it, nothing changes.

### D367: A text-mode DOS program's characters, colours and blinking reach the console; the rest stays the console's

2026-12-23. Norton's System Information blinked all over and showed its frames and mouse pointer as stray characters in
the VDM: it turns blinking off for bright backgrounds (INT 10h AX=1003h) and draws its frames and its pointer with
characters of its own, loaded into the font, and D086 gave the console only the program's cells and cursor. The
console's video syscalls have all of it (blinking, fonts, the palette registers and the DAC), so the VDM now passes it
on as it passes the cells, at each sync:
- **Blinking** follows the emulated attribute controller's bit.
- **Characters** are the program's only where its font differs from the emulated BIOS's for the character height in
  use, its 9-dot replacements included; the others stay the console's own, so its code page's characters survive a
  program that loads only a few, or that sets a mode and so reloads the BIOS's whole font. A glyph shorter than the
  console's font gets blank lines below, a taller one loses its last lines.
- **Palette registers and DAC entries** are the program's where they differ from what the emulated BIOS set when the VDM
  started, and the console's own otherwise.

The console's own look is read when the VDM starts and again whenever the VDM sets the console's text mode, which puts
it back. When a program that changed any of it ends, the VDM sets the console's text mode again and draws the screen
the program left, as it already did after a graphics mode: the prompt comes back in the console's characters, colours
and blinking. The choice of what is the program's (`dosbox/vdm/look.cpp`) is unit tested on the host.

### D368: Three benchmarks and DOOM's and Quake's shareware episodes join the demos, each under its own terms

2026-12-23. `C:\DEMOS` (D094) gains five programs the user chose, which time the VDM or show it running the games of
DOS's last years: SYSTEM SPEED TEST 4.78 (`SPEEDSYS`, Vladimir Afanasiev's system information and benchmark program),
Superscape 3D Benchmark VGA 1.0c (`3DBENCH`, Dimension International's frames per second), Landmark System Speed Test
6.00 (`LANDMARK`, the processor's, coprocessor's and video's rating in MHz), and the shareware episodes of DOOM 1.9
(`DOOM`) and Quake 1.06 (`QUAKE`, a 32-bit program, with its own CWSDPMI). Each is imported in `third_party/` from
its original release, never from a later collection, unmodified, with an `UPSTREAM.md` giving its origin, checksums,
license and date; what an archive's BBS added (comments, empty marker entries) is left out. DOOM's and Quake's
installers only unpack a self-extracting archive, so their directories hold that archive's files, read with 7-Zip, as
the installer leaves them; DOOM's SETUP, which the installer then runs, is left to the user. Like Wolfenstein 3D's,
the files are committed as they are, the largest Quake's 18 MB `PAK0.PAK`. Why each may be shipped, free of charge:
SYSTEM SPEED TEST is freeware, free to copy and distribute unmodified for noncommercial use without a fee (its author
later released 4.79's source under the GPL); 3D Bench's `3DBENCH.DOC` permits free distribution, without charge,
unaltered and not detached; DOOM's shareware version is made to be given away free, and John Carmack wrote in 1999
that its WAD is freely distributable; Quake's `SLICNSE.TXT` lets the end user distribute the Software as a whole, free
of charge only, with the license always beside it, which is why every file of its archive comes, and the user chose to
ship it so. Landmark's release states no license ("All Rights Reserved", no terms of distribution); it was Landmark's
free promotional release, given away on BBSes ("Release to the public" in its `FILE_ID.DIZ`), and the user chose to
ship it as that, unmodified with its documentation. CWSDPMI's source is not in Quake's files: where it is available is
said in `C:\DEMOS\README.TXT` and in Quake's `UPSTREAM.md`, outside Quake's own files, which stay as id made them.

### D369: The VDM's DPMI host tells a client of a largest block that keeps part of DOS64's memory free

2026-12-23. INT 31h AX=0500h and AX=050Bh no longer give a 32-bit DPMI client all the memory DOS64 has free as its
largest block. They give that less a reserve, the larger of a sixteenth of the free memory and 16 MB, less the page
tables the block and its alias below 4 GB would need, and no more than the linear room the client has left below the
VDM's linear framebuffer. A client that asked for everything it was told of could not be given it, as the page tables
need memory too, and clients such as CACHECHK then asked again a page less each time, clearing hundreds of megabytes
on every try. Even a block that could be given would leave DOS64, the VDM's own emulation and the other programs with
nothing. The reserve keeps them a share that grows with the machine; a client that knows better can still ask for
more with AX=0501h, which is only refused when DOS64 cannot give it.

### D370: Bluetooth's connections and L2CAP: queues that never wait, and the profiles' interface

2026-12-23. The rest of M28's HCI and L2CAP task, after D359: connections made and taken, and L2CAP's channels over
them, for BR/EDR and LE, written from the Core Specification 5.4 (volume 4, part E; volume 3, part A), FreeBSD's
`ng_l2cap` read for how its state machine is kept.

- **Nothing waits but the controller's command**: L2CAP and the profiles answer what comes from deferred work, and a
  callback that waited for a command could sit beneath the very work holding the controller. So what must not wait
  queues: PDUs go into a queue of 16 a controller that deferred work cuts into ACL packets, and the commands of
  connections (Create Connection, Disconnect, answering a device, LE's parameter updates) into a queue of 8 that
  deferred work sends once the controller is not busy (`bt_release()` sends it). A controller started again by a
  Hardware Error while busy is started when it is free, instead of waiting for it.
- **The interrupt** hands ACL packets and the connections' events to deferred work through a ring of 8, in the order
  they came, so a Connection Complete is handled before the connection's first data and a Disconnection Complete
  after its last. It counts Number of Completed Packets itself: the controller's buffers, from Read Buffer Size and LE
  Read Buffer Size (BR/EDR's shared when LE has none of its own), are the only flow control of BR/EDR's basic mode,
  each connection keeping the count of packets the controller holds, given back when it goes.
- **ACL**: a PDU goes in packets of the controller's ACL length, its first one flushable on BR/EDR and not on LE; a
  PDU coming is put together by the packet boundary flags and L2CAP's length, up to 1028 bytes, and one cut short or
  too long is dropped.
- **Connections**: one being made at a time a controller; BR/EDR's with the page scan mode and clock offset an
  inquiry gave, ended by the page timeout (5.12 s, set as the controller starts); LE's from DOS64's public address at
  30 to 50 ms, cancelled after 20 s. LE Extended Create Connection only on a controller without the legacy command: the
  scans are legacy, and the specification refuses the two families mixed until a reset, so extended connections come
  with extended scanning. A device that calls is answered only when a profile listens (`bt_link_listen()`), DOS64
  staying the peripheral; until pairing, none does. LE's connection parameters asked by the peripheral, through the
  link layer or L2CAP's signalling, are taken when within the specification's limits.
- **L2CAP** (`l2cap.c`, pure, unit tested) on BR/EDR: the information requests (extended features, then fixed
  channels) before the first channel, given up after 5 s; channels in the basic mode only, configured with their MTU
  (1024 taken, a peer's below 48 refused), other modes answered with the basic one; echo. On LE: credit-based
  channels, with 8 credits given, given back by half, an MPS of 247, and a peer sending past its credits or an SDU past
  the MTU disconnected; ATT's and SMP's fixed channels handed to whoever takes them. Requests time out after 20 s,
  60 s once pending.
- **The profiles' interface** is in `bluetooth.h`: connections and channels known by a link number never used again
  and the CID on DOS64's side, callbacks from deferred work. It is the kernel's only: programs will connect through
  D358's calls 0668h and 0669h, with pairing.
- **Trying it** before a profile uses it: a test build's self test (`DOS64_BLUETOOTH_SELFTEST`) connects to a device
  named in the build and logs every step, kept out of any other build.

Tested with the CSR8510 dongle passed through to QEMU: its 10 ACL buffers of 310 bytes, LE sharing them, its supported
commands and the page timeout read and set; a Create Connection to an address no device has paged until the page
timeout, and an LE Create Connection to another was cancelled after 20 s, scanning working after both. No device was
connected to: a connection, the channels and their data are tested on the host only so far.

### D371: Pairing's foundations: SMP's cryptography and commands, the method table, and BLUETOOTH.INI

2026-12-23. What pairing (D358) is built on, pure and tested on the host, before the state machines that need L2CAP:

- **The cryptography** (`drivers/bluetooth/smpcrypto.c`), on mbedTLS as the 802.11 layer has it (D289): SMP's `e`,
  `ah`, `c1`, `s1`, AES-CMAC, `f4`, `f5`, `f6`, `g2`, `h6` and `h7`, the conversions between an LTK and a BR/EDR link
  key both ways (through `h7` when both sides set CT2, else `h6`), Secure Simple Pairing's `f1`, `g`, `f2` and `f3`
  with P-256 (HMAC-SHA-256 and SHA-256), and P-256's key pairs and DHKey. The peer's public key is checked to be a
  point of the curve before it is used (both coordinates below p, on the curve, not the infinity), as the "Invalid
  Curve" erratum demands; the debug key pair is known, and two public keys of the same X, neither the debug one, are
  told apart for the pairing to fail. Values are kept as SMP and HCI carry them, least significant byte first; the
  functions put the specification's messages together most significant byte first. It is the only file of the layer
  that includes mbedTLS: the kernel builds it in a library of its own with the 802.11 layer's configuration
  (`net/wifi/mbedtls/config.h`), which already had every module it calls (AES, CMAC, MD with SHA-256, and the bignums
  and ECP of P-256 that SAE uses), so the kernel's mbedTLS did not grow; the tests build it with the host's. Random
  numbers are the caller's, a function as SAE takes (the kernel's `random_bytes()`); mbedTLS's blinding draws from it.
  BR/EDR's `h3`, `h4` and `h5` are not written: Secure Simple Pairing, its AES-CCM keys included, is the controller's
  Link Manager's work, the host giving only its IO capabilities and its user's answers, so `f1` to `f3` are kept for
  the tests and for out-of-band data the host might make.
- **Every function is checked against the specification's sample data**: volume 3, part H, appendix D (AES-CMAC's
  RFC 4493 vectors, `f4`, `f5`, `f6`, `g2`, `h6`, `ah`, `h7`, and the four key conversions) and the examples of `c1`
  and `s1` in 2.2.3 and 2.2.4; volume 2, part G, 7.1.2 (both P-256 data sets: each public key from its private key,
  and the same DHKey both ways, the first set's A being the debug key) and 7.2 (`f1`, `g`, `f2` and `f3` with P-256).
  The sample of `g` gives as its "output" the six digits already, 147680 (000240E0h), not the 32 bits.
- **SMP's commands** (`drivers/bluetooth/smp.c`): all fourteen built and taken apart, a wrong length or a field out of
  its range (IO capability, OOB flag, key size outside 7 to 16, keypress type, identity address type) answered with
  Invalid Parameters, a reserved code ignored. The pairing is decided from the Pairing Request and Response as 2.3.5.1
  says: Secure Connections when both set SC; OOB when both sides have OOB data in legacy pairing, or either side with
  Secure Connections; else Just Works when neither asks for MITM; else table 2.8, by the responder's IO capability and
  the initiator's, whose cells with two methods are Just Works or Passkey Entry in legacy pairing and Numeric
  Comparison with Secure Connections. The key size is the smaller of the two, the keys distributed those of the
  response within the request's, bonding, keypress notifications and CT2 only when both ask.
- **`\DOS64\BLUETOOTH.INI`** (`drivers/bluetooth/keys.c`), read from and written to a buffer, the file's I/O being the
  kernel's: a section a device, `[AA:BB:CC:DD:EE:FF]`, its address most significant byte first, with `AddressType`
  (Public or Random), `Controller` (the address of the controller that paired it, which a section must have; a device
  paired with two controllers has two sections of the same name), `Name`, `Kind` (BLUETOOTH's names of the kinds),
  `LinkKey` and `LinkKeyType` (HCI's number), `LTK`, `EDIV`, `Rand`, `KeySize`, `Authenticated` and
  `SecureConnections`, `IRK`, and `IdentityAddress` with `IdentityAddressType`. Keys are in hexadecimal, most
  significant byte first as the specification prints them; lines end with CR LF and are read with LF alone too, names
  without case, `;` and `#` start comments, and what is not understood is passed over. A resolvable private address
  (its two top bits 01) is resolved against the IRKs kept with `ah`, the controller's own bonds only.

### D372: BTAUDIO.SYS's pure half: the SBC encoder, AVDTP's packets and AVRCP's absolute volume

2026-12-23. The parts of D358's `BTAUDIO.SYS` that touch no channel, written before the L2CAP channels and the driver
ABI they will come over, from A2DP 1.3.2 (its appendix B, SBC), AVDTP 1.3 and AVRCP 1.6; libsbc, BlueZ and FFmpeg's
code were not read.

- **Where**: `drivers/audio/btaudio/`, beside USBAUDIO.SYS, as `BTAUDIO.SYS` will be a loadable audio driver built
  with the SDK, a device of the kernel's mixer; its pure files (`sbc.c`, `avdtp.c`, `avrcp.c`) are what the driver and
  `tests/unit/btaudio` both compile, as USBAUDIO.SYS's `uac.c` is. The driver's own file, its build and HELP topic come
  with the task that gives it the channels.
- **The SBC encoder** does all of appendix B: 4 and 8 subbands, 4 to 16 blocks, the four channel modes, loudness and
  SNR allocation, bitpools 2 to 250, the header with its CRC-8. Drivers have no floating point, so it is integers: the
  input samples go through figure 12.5's analysis filter with the specification's prototype in Q31 and the matrix in
  Q28 (tables of the spec's numbers and formula), 64-bit sums, the subband samples kept in Q12; the scale factor is
  the smallest whose 2^(sf + 1) exceeds the subband's peak; 12.7.5's quantisation is done exactly, as
  ((sample + 2^(sf+1)) * levels) >> (sf + 2) in Q12; a joint stereo subband (never the last) is coded as sum and
  difference when their scale factors add to less than the left and right ones'. It takes the kernel's 16-bit stereo
  frames whatever the mode, mono coding their mean. The bitpool can change between frames, as A2DP lets a source
  change its rate without suspending the stream.
- **How it is proven**: FFmpeg 9.0.2 decodes SBC and encodes it, so its encoder made three small streams of signals
  the tests make again (a sine pair at 44.1 kHz, stereo, bitpool 54; noise at 48 kHz, stereo, bitpool 52; a sine at
  32 kHz, mono, 4 subbands, 12 blocks, bitpool 12), kept in `tests/unit/btaudio/data`. The tests have a decoder of
  their own, in floating point from the same appendix (figure 12.3's synthesis), which decodes those at 67.9 and
  67.3 dB, 11.5 and 10.0 dB, and 44.2 dB of signal to noise, so it is right; then it decodes the encoder's frames:
  at 16 blocks, 8 subbands, loudness, joint stereo, the sines come back at 66.8/57.6 dB (44.1 kHz, bitpool 35),
  67.6/67.7 dB (44.1 kHz, 53), 61.8/58.9 dB (48 kHz, 35) and 63.6/64.7 dB (48 kHz, 53), white noise at 5.1/4.8 dB at
  bitpool 35 and 12.0/11.7 dB at 53 (FFmpeg's own encoder gives such noise 11.5/10.0 dB at 52). Every mode, block
  count, subband count and allocation at bitpools 2, 19 and the largest gives frames of the length and header the
  decoder expects, with right CRCs. FFmpeg's decoder also decoded the encoder's frames while it was written (sines at
  61 to 69 dB in joint stereo, stereo, dual channel, 4 subbands and SNR allocation), which the tests do not repeat, as
  FFmpeg is not a dependency of the build. The encoder makes 95,000 to 185,000 frames a second on the host optimised
  (about 22,000 in the tests' debug build), where 48 kHz is 375 frames a second.
- **AVDTP**: messages are built in their single packet's form; one longer than the signalling channel's MTU is cut into
  start, continue and end packets of the MTU, and they are put together again with 8.4.6's checks (labels, order,
  lengths, the number of packets), a single packet such as an Abort allowed between them. Discover's answers and the
  service capabilities are taken apart; Set Configuration sends media transport, SBC and, when the sink offers it,
  delay reporting. From a sink's SBC capabilities DOS64 chooses 48 kHz (else 44.1, 32, 16; the mixer resamples to a
  device's rate), joint stereo (else stereo, dual channel, mono), 16 blocks, 8 subbands, loudness, and A2DP's high
  quality bitpool of table 4.7 (53 at 44.1 kHz, 51 at 48 kHz, 31 and 29 in one channel) within the sink's range and
  the mode's limit; the sink's minimum is kept as the configured minimum, the floor of a bitpool lowered later. Media
  packets are an RTP header (version 2, payload type 96, the first dynamic one, sequence and timestamp in samples) and
  SBC's payload header with up to 15 whole frames, as many as the media channel's MTU takes; a frame larger than the
  MTU is cut into fragments of one timestamp, as A2DP's 4.3.4 (b) says.
- **AVRCP**: DOS64, the source, is absolute volume's controller and the headphones its target (6.13.2): MIXER's volume,
  0 to 100, goes as Set Absolute Volume, 0 to 127, and the headphones' own changes come back through the volume changed
  notification; GetCapabilities tells whether a target has it. Commands that a headphones' controller sends DOS64's
  target are answered NOT IMPLEMENTED, with the IPID bit for another profile's identifier.

### D373: Bluetooth's protocol clients: SDP, ATT, GATT, HID over GATT and HIDP, pure and without a transport

2026-12-23. The keyboards, mice, gamepads and headphones of M28 need, above L2CAP, the clients of D358's list. They are
written first, in files of `drivers/bluetooth` that the kernel and the host's tests compile, as hci.c is, with nothing
of a transport: L2CAP's channels hand them the PDUs received and send the PDUs they give. Written from the Core
Specification 5.4 (volume 3, parts B, F and G), the HID Profile 1.1.1, HID over GATT 1.0, the HID Service, the Battery
Service and A2DP 1.3.

- **SDP** (`sdp.c`): data elements of every type and size taken apart, each length checked against the bytes there are
  and the sequences nested at most eight deep, so that a record cut or forged anywhere is refused without reading past
  it. A ServiceSearchAttributeRequest is built, and an `sdp_query` puts its responses together across their
  continuation states into a buffer the caller gives, checking each response's transaction ID and lengths. From the
  records: a HID device's report descriptor (the first of type 22h of its HIDDescriptorList), its control and interrupt
  PSMs (from its protocol descriptor list and additional ones, 11h and 13h when it names none), and its boot,
  reconnection, connectability, virtual cable, battery and remote wake flags, its subclass and supervision timeout; an
  A2DP sink's AVDTP PSM, AVDTP and A2DP versions and features. A record without a report descriptor is no HID record;
  the other attributes the profile calls mandatory are read when there, as devices leave some out.
- **ATT** (`att.c`): every PDU of part F, 3.4, built and parsed, the responses' lists walked entry by entry. A write too
  long for the MTU is refused, not cut; a server's values are cut to it, as the specification says (the tests' server
  uses those builders). The Signed Write Command and 5.2's Read Multiple Variable and Multiple Handle Value
  Notification are not taken.
- **GATT** (`gatt.c`): each procedure a state machine. A start function writes its first request; `gatt_receive()`
  takes each PDU received and writes the next to send; what is found goes to a callback, and a done event, with ATT's
  error or GATT's own (protocol, timeout, too long, mismatch), ends the procedure. The MTU exchange, primary services
  (all or by UUID), characteristics, descriptors, long reads with Read Blob (ended by a short part, an empty one, or
  Attribute Not Long and Invalid Offset), long writes with Prepare Write (each echo compared, a mismatch cancelled) and
  Execute Write, CCC writes, Write Commands. Notifications and indications are taken at any time and indications
  confirmed. A discovery whose server gives handles outside its range or not past the last ends with a protocol error
  rather than looping. The server's own client gets what an empty GATT server answers (Attribute Not Found to
  discoveries, Invalid Handle to reads and writes) and its MTU. The 30 s ATT timeout is the caller's: `gatt_abort()`.
- **HID over GATT** (`hogp.c`): the report host as steps of GATT procedures: MTU, services, the HID service's
  characteristics, the descriptors of its Reports, Report Map and boot inputs (and of the battery level), each Report's
  Report Reference (its ID and type), the Report Map read long into the caller's buffer (512 bytes hold any), HID
  Information, the Protocol Mode (a device found in the boot protocol is put in the report protocol with a Write
  Command, which `hogp_poll()` gives after the PDU before as it waits for no answer), the Battery Service's level, then
  the input reports' and the battery's notifications enabled. Notified reports reach a callback with their IDs, and
  `hogp_usb_report()` puts the ID first, as lib/usb's parser takes a report of a descriptor with IDs. What a device
  must have (the HID service, a Report Map, the references, the CCC writes of input reports) fails the set-up with its
  ATT error, so that Insufficient Authentication or Encryption tells the caller to pair or encrypt and start again;
  HID Information, the Protocol Mode and the battery are passed over when they fail. External Report References are
  noted, not followed.
- **HIDP** (`hidp.c`): HID 1.1.1's header and messages on the control and interrupt channels, built and taken apart:
  HANDSHAKE, HID_CONTROL (with VIRTUAL_CABLE_UNPLUG), GET_REPORT with its report ID and BufferSize, SET_REPORT,
  GET_PROTOCOL, SET_PROTOCOL, DATA, and the deprecated GET_IDLE, SET_IDLE and DATC taken apart only. An input report's
  payload is handed over as it is, its ID first, which is what lib/usb's HID functions decode. Boot reports (IDs 1 and
  2) are told apart only for a device the host put in the boot protocol: in the report protocol a DualShock 4's report
  1 is ten bytes and would pass for a keyboard's.
- **The USB HID parser is shared already**: the report descriptor's parser, the pointer and joystick decoders and the
  boot keyboard's changes are in `lib/usb` (`usb/hid.h`, `usb/hidjoy.h`), pure and linked into the kernel and the
  host's tests; `drivers/usb/hid.c` is only USB's glue (endpoints, the keyboard, mouse and joystick devices).
  Bluetooth's HID feeds the same functions, and its tests link `dos64_usb` to prove it. Nothing needs moving.

Tested on the host: data elements of each type and size, malformed and cut ones (every cut of a real record), the
request's bytes, a record put together from three continued responses; a DualShock 4's record with the PSMs and flags
FreeBSD's bthidcontrol read from it, its report descriptor and two of its input reports as published on the FreeBSD
forums, decoded by lib/usb's joystick parser through HIDP; an A2DP sink's record as A2DP 1.3 lays it out; ATT's PDUs
byte for byte and malformed ones; GATT and HID over GATT against an attribute table answering as a GATT server does:
a keyboard laid out as the HID Service describes one (HID 1.11's boot keyboard descriptor as its Report Map, read in
three parts at the default MTU and in one at 185), its report notified and decoded by lib/usb, a mouse with no battery
or Protocol Mode, a Report Map that needs pairing first, and devices that lack their HID service or Report Map or stop
answering. Nothing runs on a device yet: that waits for L2CAP's channels and pairing.
### D374: Pairing and bonding: the controller's Secure Simple Pairing, SMP as the central, and the keys at safe points

2026-12-23. M28's pairing, on D371's foundations and D370's connections, written from the Core Specification 5.4 (volume
4, part E, 7.1, 7.3 and 7.7; volume 3, part H, 2.3 to 3.6; volume 3, part C, 5.2.2.6).

- **BR/EDR's pairing is the controller's**: Secure Simple Pairing runs in its Link Manager. The host turns Simple
  Pairing Mode on as a controller starts, and Secure Connections host support where Read Local Supported Commands has
  it; the event mask of D359 already had every pairing event. To pair, the host asks for Authentication Requested on the
  connection and answers: Link Key Request negatively for the device being paired (a new key) and with the bond's key
  for a paired one; IO Capability Request with DisplayYesNo and MITM protection (General Bonding) when a user answers,
  NoInputNoOutput without (and negatively for a device nobody pairs); User Confirmation Request accepted by itself when
  the peer said NoInputNoOutput or nobody answers (Just Works: a gamepad or headphones pair with nothing to compare),
  else shown to the user; User Passkey Request typed by the user; User Passkey Notification and Keypress Notification
  shown. Link Key Notification's key and type are kept; Authentication Complete is followed by Set Connection
  Encryption, and Encryption Change ends the pairing. PIN Code Request is refused: legacy pairing, of devices older than
  2.1, is not done. An HCI pairing event is parsed into one structure (`hci_pairing_event()`).
- **LE's pairing is the host's**, as the central only (`lepair.c`, pure): DOS64 says KeyboardDisplay when a user
  answers, as a PC has both, so that a phone does Numeric Comparison, a keyboard types the passkey DOS64 shows, and a
  device that shows a passkey has it typed on DOS64 (with DisplayYesNo neither side could type with a display-only
  device, and it would be Just Works); NoInputNoOutput when nobody answers. AuthReq asks for bonding, Secure Connections
  and CT2, and MITM with a user; the peripheral is asked for its LTK (legacy) and IRK with identity address, DOS64
  distributing nothing of its own (its address is public; when a peripheral asks for DOS64's keys they are random ones,
  as DOS64 is never the peripheral that would use them). The CSRK is not asked for. Secure Connections' public key is
  checked, and a reflected one refused; Passkey Entry is its twenty rounds; legacy pairing's STK and the LTKs are cut to
  the key size. The 30 s timeout restarts with each command sent; after it nothing is sent. A peripheral's Security
  Request is answered with the bond's LTK, or with a pairing nobody answers when none goes on; a Pairing Request (DOS64
  as peripheral) and an LE LTK Request are refused.
- **One pairing at a time**, its state kept until the next starts, so that the program polls it
  (`DOS64_SYS_BLUETOOTH_PAIRING`), sees the number or the passkey, and answers yes, no or the passkey typed. The
  connection made to pair is let go two seconds after the end: profiles connect on their own.
- **A paired device's connection is encrypted with its keys** as it is made (when DOS64 called it): LE Enable Encryption
  with the LTK as central, Authentication Requested (then the stored link key) on BR/EDR. A device that called DOS64
  asks for what it needs itself.
- **BLUETOOTH.INI at safe points**: deferred work may run inside a file system operation's wait, so the file is read and
  written from `work_defer_safe()` (the start of a system call) and from the Bluetooth system calls, never from the
  events' work; it is read as the first controller starts, and every pairing call reads it first if not yet. Keys made
  before it could be read are merged with it, not written over. It is removed when the last device is forgotten. An LE
  device is kept by its identity address; its later resolvable addresses are recognised with its IRK in the list of
  devices, CONNECT (which connects to the address last heard advertising) and DISCONNECT.
- **The calls** (D358's 0665h to 0669h) take a `dos64_bluetooth_address` (address and type, ANY choosing as the device
  was heard: BR/EDR first). `DOS64_SYS_BLUETOOTH_DEVICES` keeps its structure and lists the paired devices not heard
  after those heard, with new flags (heard, paired, connected, encrypted); `DOS64_BLUETOOTH_PAIRED_MAX` bonds at most,
  every controller's together, the oldest making room.

Tested on the host: every SMP method against a peripheral written in the tests from the specification (Secure
Connections' Just Works, Numeric Comparison and both Passkey Entries, legacy Just Works and both passkeys), with 2.2.3's
sample data giving the Mconfirm sent and 2.2.4's the STK encrypted with; failures each way, timeouts, wrong passkeys,
keys off the curve or reflected; the keys written to BLUETOOTH.INI, read back and an RPA resolved; HCI's pairing events
and replies byte for byte. On the CSR8510 dongle: the setup accepted, BLUETOOTH.INI read at start, listed, forgotten,
rewritten and removed, and pairing and connecting to addresses no device has ending in the page timeout or given up. No
device was paired: that needs the user's devices and hands.
### D375: Native DPMI clients draw on the emulated adapter's plain video memory at the CPU's speed

2026-12-23. Refines D101. Every access a native client made to the VGA window or the linear framebuffer faulted and
went through the emulated CPU: PC Player Benchmark's 640x480 mode drew 0.3 frames a second and Quake's 640x480 0.6.
Where DOSBox's adapter keeps a window as plain memory, the VDM now shows that memory there to the client:
- **Which pages:** the ones DOSBox's own page handlers give the emulated CPU as host memory, the same for reading and
  writing (`PFLAG_READABLE` and `PFLAG_WRITEABLE`), within the adapter's memory: the linear framebuffer, the banked
  window of the SVGA modes of 8 bits and more while the bank read is the bank written, and the CGA modes. DOSBox
  decides, so the VDM repeats none of the VGA's rules. Mode 13h is not among them: DOSBox keeps chain-4 as the planes,
  each byte four apart, and copies it to a linear cache only for the display. Planar modes such as DOOM's mode X need
  the latches, the map mask and the write modes, and text modes their planes, so all three stay with the emulated CPU,
  as does an S3's MMIO window. A shadow of a plane, copied in and out around each change of the map mask, would be
  wrong as soon as a program loads the latches with a read and copies them in write mode 1, which mode X games do:
  it is not done.
- **How:** DOSBox's video memory is a block of DOS64 memory of its own (DOSBox patch 0037). At a client's page fault
  there, the VDM shows the run of pages around the fault whose memory follows on from one page to the next, with
  `DOS64_SYS_MAP_LOW_PAGES`, a new call that shows pages of a block of the program's own below 4 GiB as
  `DOS64_SYS_MAP_LOW` shows a whole one, and lets the client go on: the whole framebuffer, or the 64 KiB of the bank,
  at once. The pages are RAM, write-back as in the block: write-combining would only slow down the renderer, which
  reads them back.
- **When they go:** whenever DOSBox changes how its memory is reached (it calls the VDM at the end of
  `VGA_SetupHandlers`, for every mode and bank change, and when the framebuffer moves) and when the client ends.
  The next access shows what is there then. A bank switch costs a fault and a remap, not one fault a pixel.
- **What stays right:** the aliases are the adapter's memory itself, so the emulated CPU, real-mode code and
  reflected interrupts included, reads and writes the same bytes, and DOSBox's renderer, which keeps no record of
  changes (`VGA_KEEP_CHANGES` is off) and draws every frame from the memory, shows what the client drew.

The run of pages and the aliases kept (`dosbox/vdm/vidmap.cpp`) are unit tested on the host. With KVM, PC Player
Benchmark's 640x480 mode went from 0.3 to 224.7 frames a second, Chris's 3D SVGA Benchmark from 97.8 to 785 and more,
and Quake's 640x480 timedemo from about 0.6 to 215; DOOM, in mode X, stays at 2.3.

### D376: Bluetooth's keyboards, mice and gamepads, and paired devices coming back by themselves

2026-12-23. M28's HID tasks and its reconnection, on D370's connections, D373's protocol clients and D374's bonds,
written from the HID Profile 1.1.1, HID over GATT 1.0 and the Core Specification 5.4 (volume 4, part E, 7.3.18 and
7.8; volume 3, part C, 9.3). Sony's pads from their public protocol notes; Linux's hid-playstation and BlueZ, GPL-2.0,
were not used.

- **The HID host** (`drivers/bluetooth/hidhost.c`) starts when a connection is encrypted, as security.c tells it, never
  before: a device answers SDP fully, and reports what it must, only then (the DualSense answered an empty
  ServiceSearchAttribute before pairing). BR/EDR: the HID record (report descriptor, PSMs, subclass, boot flag) and the
  Device ID record (vendor, product) are read over SDP; the control and interrupt channels are opened by DOS64 when it
  connected, or taken when the device opens them as it calls back (PSMs 11h and 13h are listened on), the host opening
  them itself when a device that called has not within 3 s. A pure state machine decides those steps
  (`hidsession.c`). Reports are taken in the report protocol, a BR/EDR device's default: SET_PROTOCOL is sent only to
  put a boot device whose descriptor is not understood in the boot protocol. LE: HID over GATT (`hogp.c`) runs on the
  ATT channel, which the host takes on every LE connection so that a device's own requests are answered as an empty
  GATT server's; a set-up that fails for want of authentication or encryption on a link not yet encrypted starts again
  once it is. Then the PnP ID (2A50h), the Device Name (2A00h) and the Appearance (2A01h) are read by type, the first
  before the devices are made, as a joystick is known by its vendor and product.
- **One decoder for USB's and Bluetooth's reports**: reports go through lib/usb as USB's do. Keyboards needed one more
  parser, `usb_hid_parse_keyboard()` in lib/usb (`hidkbd.c`): HID over GATT keeps a keyboard in the report protocol, so
  its modifiers, keys (an array or a bitmap) and LEDs are found in the descriptor, each report turned into the boot
  report's eight bytes and given to `usb_hid_keyboard_changes()`; its keys repeat from the kernel's tick, and the lock
  LEDs go as an output report (HIDP DATA on the interrupt channel, or a write of the Output Report characteristic).
  Pointers go to the mouse, joysticks and gamepads to D349's interface, kind HID, with the vendor and product the
  device gave, so that a calibration of a model serves it over USB and Bluetooth alike. The kinds of mouse and joystick
  are USB's: the system calls have none for Bluetooth, and adding one is left for a change of `syscalls.h`.
- **Sony's pads** (`sonypad.c`): the DualSense and DualShock 4 send a short report (01h) until a feature report, the
  calibration (05h, 02h), is read; DOS64 reads it, then takes the full report (31h, 11h), whose CRC-32 of the HIDP
  header and the report is checked. Both are decoded into USB's six axes (X, Y, Z, Rz, Rx, Ry), hat and buttons in
  Sony's order (the DualSense's fifteenth, mute, only in the full report), and the output report, with its CRC, turns
  the light bar blue and the first player's light on, which shows the pad is taken.
- **Reconnection** (`listen.c`, decisions in the pure `reconnect.c`): BR/EDR devices call back, as keyboards, mice and
  the DualSense's PS button do, and do not answer pages otherwise; so the controller keeps page scan on (Write Scan
  Enable 02h, not inquiry scan: it is not discoverable) while it has a BR/EDR bond, and answers only the devices paired
  with it. DOS64 stays the peripheral of a device that calls, unless it has another BR/EDR connection and can switch
  roles: then it asks to be the central rather than the peripheral of several piconets. A device that called and has
  not encrypted after 3 s is asked to authenticate with its link key. LE devices advertise: while an LE bond is not
  connected, no program scans and no connection is being made, the controller scans passively (30 ms of each 60 ms,
  duplicates reported, so that a device is heard again after an attempt that failed), and a paired device heard
  advertising as connectable within the last 1.5 s, by its address, identity address or the RPA its IRK resolves (in
  the host: a 4.0 controller has no resolving list), is connected to, the scan stopped first as legacy commands are
  not mixed with it. BLUETOOTH SCAN stops the background scan, which starts again after. A device that does not answer,
  or whose connection goes within 10 s (as when it lost its keys), waits 2 s, doubled each time up to a minute. The
  connections made or taken this way that no profile uses after 15 s are let go. A paired HID device's connection is no
  longer let go after pairing. A device that goes has its keys released, its mouse buttons up and its joystick taken
  away.
- **Names and kinds**: a device paired with no scan before had neither. Now a paired device connected without a name
  is asked for it (Remote Name Request, the answer given to its bond), and its kind comes from the class of device of
  the call, the HID record's subclass, or the LE appearance; GATT's Device Name names an LE device. A bond's name or
  kind is never changed once it has one; BLUETOOTH.INI is written with them.

Tested on the host: keyboards' descriptors (the boot keyboard, one with IDs and a consumer report, a bitmap one), the
session's states, the reconnection decisions (with the specification's ah sample for an RPA), Sony's reports and CRCs
(computed with zlib). On the CSR8510 dongle with made-up bonds: page scan and the background scan start and stop with
the bonds, give way to BLUETOOTH SCAN and to a connection, and start again after BLUETOOTH OFF and ON; no device heard
was connected to. No HID device was connected: that needs the user's devices and hands.

### D377: Bluetooth controllers' firmware: vendors' setups in loadable drivers, BTINTEL.SYS and BTRTL.SYS

2026-12-23. D358 left a controller that needs its vendor's firmware alone until the driver ABI let a loadable driver set
it up. Intel's controllers of a bootloader (the AX210's `8087:0032` among them) answer nothing but Intel's commands
until their firmware is loaded, and Realtek's run a ROM that wants a patch. Written from FreeBSD's iwmbtfw, rtlbtfw,
ng_ubt_intel and ng_ubt_rtl (BSD-2-Clause), whose lists, file layouts and orders of commands are used with attribution;
Linux's btintel and btrtl, GPL-2.0, were not used.

- **The ABI grows, not its number** (`<dos64/driver.h>`, at its end): a driver registers a `dos64_bluetooth_setup`, its
  USB IDs (a product of `DOS64_BLUETOOTH_ANY_PRODUCT` for all of a vendor's) and a `setup` function, with
  `dos64k_bluetooth_setup_register()`; the setup gets the controller as an opaque `dos64_bluetooth_hci` and a
  `dos64_bluetooth_hci_info` (its names and IDs), and `dos64k_bluetooth_hci_command()` (a command and its Command
  Complete or Status, on the control endpoint, or on the bulk OUT one with `DOS64_BLUETOOTH_HCI_BULK`, or not waited for
  with `DOS64_BLUETOOTH_HCI_NO_WAIT`) and `dos64k_bluetooth_hci_event()` (the next event of a code, the vendor's FFh).
  Both structures have a size, to grow by.
- **Which controllers wait** (`drivers/bluetooth/vendorid.c`, pure, from FreeBSD's lists): Intel's of a bootloader, from
  the 8260 on, and Realtek's, every one of its vendor ID and its chips under other vendors' IDs. Without a setup
  registered for it, such a controller is asked, as FreeBSD's kernel asks, whether it already runs its firmware (Intel
  Read Version's image type, or the firmware variant of the older version; Realtek's LMP subversion, not one of its
  ROMs'): one that does is started at once, as after a restart that kept it powered, so that its keyboards can come back
  before `CONFIG.SYS`; one that does not is logged and left alone (STARTING, which BLUETOOTH lists as starting). A
  controller whose IDs a registered setup names is always set up before the layer starts it: `start_controller()` asks
  `bt_vendor_ready()` first, which is all `bluetooth.c` gained, with the hook that hands the setup the controller's
  events.
- **Where a setup runs**: it reads files and waits seconds, so never from plain deferred work, which may run inside a
  file system's wait (D374). `dos64k_bluetooth_setup_register()` runs it at once for the controllers of its IDs that
  wait, and for those started without it, which are started again after: `DriverEntry` may read files. A controller
  plugged in later has its setup queued with `work_defer_safe()`, run at the next system call's start. Meanwhile the
  controller is marked busy, so the layer sends it nothing; every event it sends goes to a ring of sixteen of the
  setup's, from which a command takes its result (other commands' results passed over, the vendor's events kept) and a
  wait its event. A setup that fails leaves the controller FAILED until BLUETOOTH ON, which runs it again; one that does
  not know the controller (`DOS64_E_NOT_SUPPORTED`) lets the layer start it as it is.
- **The USB transport** takes a command of the new type `BT_TRANSPORT_BULK_COMMAND` on its bulk OUT endpoint, and, while
  a setup has asked for it, puts the bulk IN endpoint's bytes together as events, as Intel's bootloader answers Secure
  Send there.
- **BTINTEL.SYS** (`drivers/bluetooth/btintel`), for the TLV generation (`8087:0032`, `0033`, `0035`, `0036`): Intel
  Read Version with FFh; in the bootloader (image type 1), with each fragment answered (no limited CCE) and an RSA or
  ECDSA engine, the file `ibt-<CNVi>-<CNVr>.sfi` named from the tops (the AX210's `ibt-0041-0041`), from
  `\DOS64\FIRMWARE\intel`; its CSS header, public key and signature (RSA's halves at 0, or ECDSA's after the RSA header,
  on the hardware variants from 17h), then its commands, those that end four bytes aligned together, in Secure Send
  fragments of 252 bytes at most, on the bulk endpoint; the boot address from the file's command FC0Eh; the vendor event
  06h for the result; Intel Reset (boot option 1, that address), not waited for; the vendor event 02h for the boot; the
  `.ddc`'s records with FC8Bh; Intel's event mask as iwmbtfw sets it. Older controllers, which answer with the version
  of before the TLVs (the AX200, the AX201), are refused: they stay alone. `/RELOAD` resets a controller running a
  firmware to its bootloader once (Intel Reset's hard reset), so that it leaves the bus and comes back to load the
  file's, for a firmware updated without a power cycle; that is how the loading was tried on a controller that a restart
  kept powered.
- **BTRTL.SYS** (`drivers/bluetooth/btrtl`): Read Local Version names the chip from rtlbtfw's table; Read ROM Version
  (FC6Dh) its cut; for the second format, the key ID from the register rtlbtfw reads (FC61h); the patch for that cut
  from `rtl_bt/<chip>_fw.bin` (the first format's patch for the ROM version, its last four bytes the file's version; the
  second's subsections of the cut, by priority, ties the last first, as rtlbtfw sorts them), then the chip's config
  file; Realtek's download (FC20h) in fragments of 252 bytes, indexed from 0 and wrapping from 7Fh to 1, the last marked
  80h. A patched chip's subversion is no ROM's, so the kernel starts it without the driver.
- **The firmware**, from linux-firmware's tag 20261019 as the Wi-Fi's (`third_party/linux-firmware`): the AX210's
  `ibt-0041-0041.sfi` and `.ddc` with `LICENCE.ibt_firmware`, in `\DOS64\FIRMWARE\intel`; Realtek's USB chips' patches
  and configs (RTL8761BU, 8821C, 8723D, 8822CU, 8852AU, 8852BU, 8852CU, 8851BU) with the rtlwifi licence, in
  `\DOS64\FIRMWARE\rtl_bt`, a config that WHENCE links to another's installed as a copy under the chip's name.
- **USB hot-plugging**, found as the AX210 left the bus and came back faster than the hub was looked at: a port whose
  connection changed but showed a device again kept the device it had, and the new one was never enumerated. A connect
  change that leaves the port disabled now removes the device that was there, on hubs' ports and xHCI's root ports, then
  enumerates what is there; a port still enabled keeps its device, as a hub may tell a change after a high speed
  device's reset.

Tested on artemisa through VFIO (its chipset xHCI, the AX210's Bluetooth behind a hub): a controller running Linux's
firmware, reset to its bootloader by `/RELOAD`, came back, took `ibt-0041-0041.sfi` in 2878 fragments in about 1.2 s
(boot address 00100800h), booted (image type 3, build 14118h), took the `.ddc`, and was started: Bluetooth 5.4, HCI
revision 3118h, BR/EDR and LE, 4 ACL buffers of 1021 bytes and 6 of LE's of 251; `BLUETOOTH SCAN 6` heard 13 LE
devices around (212 advertising reports), OFF and ON worked. On the host, the TLVs, the files' names, both headers'
fragments and the commands of the real `.sfi` byte for byte, its `.ddc`'s records, and Realtek's formats, project IDs
and patches cut from the real `rtl_bt` files of both formats. No Realtek controller was at hand: BTRTL.SYS is untried
on one.

### D378: BTAUDIO.SYS: paired sinks as the mixer's devices, A2DP at the mixer's pace, and Bluetooth for drivers

2026-12-23. M28's headphones and speakers: D372's pure half made a driver, over the driver ABI that D358 said would give
it L2CAP's channels. Written from AVDTP 1.3, A2DP 1.3.2 and AVRCP 1.6, as D372 was.

- **Bluetooth for loadable drivers** (`dos64k_bluetooth_*`, driver ABI 16 grown with new functions only): a driver
  registers a client, whose callbacks come from deferred work as bluetooth.h's do (D370). It lists the paired devices
  (each controller's, those heard and those not, as `DOS64_SYS_BLUETOOTH_DEVICES` gives them, without reading
  BLUETOOTH.INI, which the kernel read as the first controller started); connects one, or holds the connection anyone
  else made (a program, a pairing, the device calling, another driver), a connection the layer made ending when its
  last holder lets it go; opens channels to a PSM and listens for those devices open over BR/EDR; sends, a full
  controller queue refusing as busy and telling the client when there is room, and asks a connection's backlog in the
  queue; and hears of every connection made and gone, whoever made it, from a 100 ms timer that compares the
  connections with those seen last, as connection.c tells only a connection's owner. `drivers/bluetooth/export.c` is a
  thin layer over bluetooth.h; connection.c gained `bt_l2cap_channel_info()`, a channel's PSM and MTU. SDP stays the
  driver's: it compiles the kernel's pure `sdp.c`, which needs only a channel. `dos64k_audio_volume_changed()` lets a
  device's own volume change reach MIXER without calling its `set_volume` back.
- **Which devices**: a paired BR/EDR device whose class of device makes it headphones, a headset or a speaker is
  registered as the driver loads, or within a second of being paired, named after it, so that MIXER can choose it
  while it is switched off; its SDP record is read at its first connection, and one with no A2DP sink is let go. Any
  other paired device that connects (by anyone), but the input devices HID drives, is asked by SDP and registered when
  it is a sink. The driver stays loaded with none, as USBAUDIO.SYS does, and declares Bluetooth controllers' USB class
  as its hardware, so that INSTALLHW and CONFIGURE offer it where headphones can be paired. A device forgotten is let
  go and unregistered.
- **48 kHz**: the mixer's device has one rate (D163), fixed as it registers, before the sink's capabilities are known;
  A2DP makes every sink take 44.1 and 48 kHz (4.3.2.1), so the device plays at 48 kHz and a sink without it is refused.
- **The stream** (`a2dp.c`, pure, tested on the host against a sink played from AVDTP's procedures): as initiator,
  Discover, Get All Capabilities (Get Capabilities for an AVDTP 1.2 sink, or one that rejects it), Set Configuration of
  the first free audio sink end point taking SBC at 48 kHz, with no content protection asked for, though the sink offers
  it, as most offer SCMS-T (avdtp.c's choice, delay reporting when offered), Open, then Start and Suspend as the mixer
  plays and stops, Close when it is let go; one command at a time, aborted after 4 s without an answer. As acceptor,
  DOS64's one end point (SEID 1, an SBC source at 48 kHz, every mode, bitpools 2 to 53) answers Discover, the
  capabilities, Get Configuration, a sink's own Set Configuration, Open, Start (suspended again at once when nothing
  plays), Suspend (not started again until the mixer stops and plays), Close, Abort and Delay Report; Reconfigure and
  Security Control are rejected and unknown signals generally rejected. A device that calls DOS64 is given 1.5 s to open
  AVDTP's signalling itself before DOS64 does; the first channel to AVDTP's PSM is the signalling channel, the second
  the media channel, whoever opens them. The media channel lost with the stream configured aborts it.
- **Connected ahead**: a sink is connected as it is registered and its stream set up and opened, so that the sound
  starts when the mixer plays with a Start alone; the mixer's start and stop, which come with interrupts off, only
  mark it and defer the work.
- **The pace** (`pace.c`, pure, tested on the host): a Bluetooth sink has no clock the source sees, so the media
  packets are due from the kernel's milliseconds since the stream started, at the configured rate, 40 ms ahead at
  first; the mixer is read for every packet due, whether it can be sent or not, so programs' streams drain at their
  rate and nothing drifts (an hour of a jittery 10 ms timer is within a packet of the clock). Packets more than 200 ms
  late, as when deferred work was held up, are read and dropped. A 5 ms timer runs while something plays. While the
  sink is not streaming (connecting, away, suspended by it), the mixer is read at the same pace and the sound dropped,
  so that a program never waits on the radio.
- **Media packets**: SBC frames (D372's encoder) at the configured bitpool, as many whole frames as the media
  channel's MTU takes (15 at most), with RTP's sequence, timestamp and SSRC starting at random. The controller's ACL
  buffers are the flow control: a packet is dropped, its time advancing the timestamp, when four of the connection's
  PDUs already wait in the kernel's queue, or the queue is full; how many went and were dropped is logged as each
  stream ends.
- **Volume**: AVRCP's control channel is opened with the stream; GetCapabilities tells whether the device has
  absolute volume. With it, MIXER's master volume is sent as Set Absolute Volume, the samples going at full scale, and
  the volume changed notification is registered (again after each change), its value reaching MIXER. Without it, or
  when the device refuses, the samples are scaled by the volume squared, as the system volume is. What the device's
  controller asks of DOS64's target is answered NOT IMPLEMENTED (D372).
- **Gone and back**: a device that goes away mid-stream has its stream, channels and connection forgotten (the layer
  ending them), its audio device staying registered and silent; while something plays on it, it is called again every
  5 s, and the stream is set up again when it answers. One that connects to DOS64 by itself is taken again as it
  opens its channels, or as its connection is heard.

Tested on the host: the stream's every step as initiator and acceptor, refusals, a sink without 48 kHz or SBC, the old
capabilities command, timeouts and aborts, the media channel lost; the pace's lead, its drift over an hour, late
packets dropped. On a CSR8510 dongle passed through to QEMU: the driver loads and waits with only a gamepad paired; with
a made-up headset paired, it registers it as audio device 0, calls it (the page timeout ends it), plays AUDIOTEST's
5 s tone on it to its end with no underrun while it is away, calls it again as the tone starts, and lets it go when
it is forgotten; scans work with it loaded. No real headphones were connected: their stream, AVRCP and reconnection
wait for the user's.

### D379: DEBUG reads DWARF and PDB into one model, DOS64's own files ship without it, and debug packages hold it

2026-12-23. M29 makes DEBUG a source-level debugger. What it reads, where it comes from, and the commands it gains:

- **The formats**: DWARF 4 and 5 in PE32+ sections, and CodeView in PDB files. clang's default debugging format for
  `x86_64-pc-dos64` is DWARF, as for every target that is not Windows' MSVC environment, and DWARF is what the SDK
  makes with `-g` (version 5 by default; `-gdwarf-4` gives 4). lld's GNU mode, which the SDK's driver runs, keeps the
  `.debug_*` sections in the image under their full names, which the COFF string table holds as `/n` names; sections
  that are not for debugging are cut to eight characters, so `.eh_frame` is `.eh_fram` in an image (D029), and a reader
  of sections finds a section by its full name or by its first eight characters. `-gcodeview` with `-Wl,--pdb=` gives a
  PDB beside the image instead (lld's GNU mode keeps CodeView only in a PDB), the image's debug directory naming it.
  Unwinding never depends on the format: images always have `.eh_frame` (D029), also with CodeView.
- **Matching a debug file to its image** is by the CodeView (`RSDS`) entry of the image's debug directory: its GUID and
  age. lld writes that entry, a hash of the image, whenever it links without stripping (`-s` drops it), DWARF or not;
  for a PDB the same GUID and age are in its info stream, for a DWARF debug file in its own copy of the entry. A debug
  file whose GUID or age differ is never used, whatever its name.
- **DOS64's own files never carry their debugging information.** The build compiles the kernel, the drivers, the
  programs and the DLLs it ships with `-g`, links them unstripped, and splits each: `llvm-objcopy --only-keep-debug`
  makes the debug file, `NAME.DBG`, a PE32+ file holding the image's headers, the debug directory and the `.debug_*`
  sections, with the other sections emptied; `llvm-objcopy --strip-debug` makes the file shipped, which keeps its debug
  directory, so that the two still match. DWARF in a debug file rather than PDB: it is what the build makes already,
  one reader serves both the debug files and the programs that embed DWARF, and `llvm-objcopy` splits it the same way on
  the host and in `\DEV` (D125), where the self-hosted SDK has it.
- **Where debug files go**: a symbol tree, as symbol stores lay it out, `\DOS64\SYMBOLS\<image's file
  name>\<GUID><age>\<image's base name>.DBG`, the GUID written as 32 hexadecimal digits (its first three fields as
  numbers, then its eight bytes) and the age in hexadecimal without leading zeros: FORMAT.EXE of GUID
  `802DD890-4EC2-49CE-4C4C-44205044422E` and age 1 has `FORMAT.EXE\802DD8904EC249CE4C4C44205044422E1\FORMAT.DBG`
  there. Every package's debug files go in that one tree, an image's versions side by side, so none overwrites another.
- **How DEBUG finds them**, for each image it loads (program or DLL), taking the first that matches: DWARF embedded in
  the image; `NAME.DBG`, then the PDB the debug directory names (by its file name), beside the image; the symbol tree;
  and the directories of the `DBGPATH` environment variable, separated by `;`, each one a symbol tree or a plain
  directory. An image with none is debugged without source, from its exports.
- **Debug packages**: each package of DOS64's build has its debug package, `NAME-DBG`, made by `mkpkg` from the same
  build with the debug files of the package's images, at their paths in the symbol tree, signed as every package is
  (D215), depending on `NAME` at exactly its version. They are published in a repository of their own, beside the
  normal one and never in it: `https://claunia.com/dos64/debug`, with its own signed `INDEX.INI`. PKG lists such a
  repository in `PKG.INI` as one of debug packages (`PKG REPO ADD /DEBUG name url`): its packages are not offered with
  the others; `PKG INSTALL /DEBUG NAME` installs the debug package matching the installed `NAME`, `PKG UPGRADE` upgrades
  the debug packages installed with their packages, and removing a package removes its debug package. None is installed
  unless the user asks: only who debugs needs them.
- **Programs built with the SDK** carry DWARF in the image with `-g`, the default, or have it split as DOS64's are:
  the platform module gives `dos64_split_debug(target)`, which runs the two `llvm-objcopy` steps after linking and puts
  `NAME.DBG` beside the image, where DEBUG looks; `-DDOS64_DEBUG_FORMAT=CodeView` builds with `-gcodeview` and links
  with `-Wl,--pdb=` in the configurations with debugging information. The CMake configurations `Debug` and
  `RelWithDebInfo` compile with `-g`, with the SDK's toolchain file on another computer and in `\DEV` alike.
- **The readers live in `apps/debug/`** (D154): DEBUG is the only program that reads debugging information. When a
  second one does, they move to `lib/`. Files: `pefile.c` (sections, long names, the debug directory, the exports),
  `dwarf.c` (the reading primitives, units, abbreviations, forms, strings and the DIE tree), `dwline.c` (line
  programs), `dwsym.c` (functions, variables, inlined calls, scopes), `dwtype.c` (types), `dbginfo.c` (the model and its
  queries), `demangle.cpp` (the demangler's C interface), and later `pdb.c` (CodeView). The call frame information
  and the DWARF expression evaluator are `cfi.c` and `dwexpr.c`, written to the model below; the kernel's side
  (watchpoints, the loaded images and their events) is D380's, unwinding's D381's.
- **The model** (`dbginfo.h`) that every reader fills, one `dbg_info` per image, addresses as linked (at the image's
  preferred base; DEBUG adds the difference to where the image was loaded, as `dynamicbase` images move):
  compilation units (name, directory, producer, language, address ranges); source files (directory and name, shared by
  the units); line rows sorted by address (address, file, line, column, and the statement, prologue end, epilogue
  begin and end of sequence marks); functions (name, linkage name, address ranges, unit, declaration's file and line,
  frame base, return type, external, and for an inlined call its parent function, call file and line and depth); scopes
  (lexical blocks with their ranges, nested in functions); variables (name, type, kind: global, static, argument or
  local, the scope holding it, and its location); types (kind, name, size, the type it refers to, and members,
  enumerators, array bounds, bases, bit offsets and sizes); and the exports, as symbols of no type. A location is a
  DWARF expression or a location list (bytes and where the list's unit takes its bases): the PDB reader writes
  CodeView's locations as DWARF expressions (`S_REGREL32` as `DW_OP_bregN`, a register range as a location list), so
  that one evaluator, `dwexpr.c`'s, reads every one. Frames come from `cfi.c` on the image's `.eh_frame` or
  `.debug_frame`, which the model reaches through `pefile.c`'s section lookup. The reading primitives (`dwarf.h`'s
  cursor: fixed-size integers, ULEB128, SLEB128, offsets of 32 or 64 bits, strings) are shared by every DWARF reader.
- **C++ names** are demangled by LLVM's Itanium demangler (Apache-2.0 WITH LLVM-exception), its files imported in
  `third_party/llvm-demangle` from the llvm-project submodule's version, as libc++abi keeps its own copy, so that
  DEBUG and its tests need not check out all of LLVM. DEBUG is C; `demangle.cpp`, the one C++ file, gives it
  `dbg_demangle()`, and DEBUG links with libc++ for it, as AGENTS.md allows C++ where a dependency needs it.
- **The commands**: MS-DOS DEBUG's single-letter commands stay as they are, numbers hexadecimal. Source-level work is a
  family of its own, a dot and a word, which no MS-DOS command begins with: `.BP` place, `[IF expr]`, `[HITS n]` sets
  a breakpoint on a function, a `file:line` or an address; `.BL` lists them, `.BC n|*` clears, `.BD n` disables,
  `.BE n` enables; `.WP expr [R|W]` watches a variable or memory (the debug registers, D380); `.S [n]` steps a line
  into calls, `.N [n]` over them, `.O` out of the function; `.K` shows the call stack and `.F n` chooses a frame; `.V`
  the chosen frame's arguments and locals; `.P expr` prints an expression in its type and `.P lvalue = expr` sets it;
  `.W expr` adds an expression to show at every stop, `.WL` lists and `.WC n|*` clears them; `.DLL` lists the images
  loaded, their bases and their debugging information; `.LINE address|file:line` gives an address's function, file and
  line, or a line's addresses; `.SYM name|address` finds symbols, `*` and `?` allowed in names; `.SRC [file:line]`
  lists the source; `.VIEW` the full-screen view. Their numbers are C's: decimal, or `0x` hexadecimal. The
  single-letter commands take a symbol where they take an address, written `@name` or `@file:line` (`U @main`,
  `G @hello.c:12`), as a bare word could be a hexadecimal number.

2026-12-24. How the build splits DOS64's files and makes the debug packages:

- **Compiled with `-g` in every configuration**: the target's own targets (the loader, the kernel, the test programs)
  through `toolchain-uefi.cmake`'s flags, the programs and drivers built with the SDK through Release's flags with `-g`
  added (`-O3 -DNDEBUG -g`), so that the code is the same as without it: ZSTD.EXE built both ways, the one with `-g`
  stripped, has the same size and the same `.text`. `dos64_add_sdk_program(... NO_DEBUG)` leaves it out for the
  programs staged otherwise than file by file, which nothing splits: the SDK's samples, which users build themselves,
  and MAKE, NASM, Ninja and CMake in `\DEV`.
- **Split as they are staged**: `dos64_stage_file()` gives each `.EXE`, `.DLL`, `.SYS`, `.COM`, `.OVL` and `.EFI` to
  `mkpkg split`, which runs `llvm-objcopy --only-keep-debug` and `--strip-debug` on a PE32+ image that has `.debug_*`
  sections and a CodeView entry, and copies anything else (16-bit programs, images without DWARF) as it is. It checks
  that both files keep the image's GUID and age and that the one staged has no DWARF left. The debug file goes in the
  symbol tree, `<build>/symbols`, laid out as `\DOS64\SYMBOLS` is, under the name the file is staged as (BZIP2.EXE,
  BUNZIP2.EXE and BZCAT.EXE, one image, have a debug file each, as DEBUG looks by the name it loaded); the other
  GUIDs' directories of that name go, so that the tree holds only what the build staged. The tree is beside the
  staged files, outside every package and image. A debug build's DOS64.SYS goes from 4.4 MB, its DWARF inside, to
  1.7 MB.
- **Debug packages**: `mkpkg build --symbols <tree> --debug-output <dir>` makes, beside each package whose images have
  debug files in the tree, `NAME-DBG.PKG` with them at `DOS64\SYMBOLS\<file name>\<GUID><age>\<base name>.DBG`, its
  manifest NAME's with `Depends=NAME = <version>`, its licenses and `SOURCE.TXT` in `DOS64\LICENSES\NAME-DBG` so that
  they never meet NAME's, and the same group, title "Debugging information for <title>". A package without images,
  as DOCS, has none. The build writes them to `<build>/packages-debug` and indexes that directory on its own,
  `INDEX.INI` titled "DOS64 <version> debugging information", signed with the key that signs the packages. The images
  take only `<build>/packages`. GitHub's build checks that no debug package is among the packages or on the images and
  that no staged image kept DWARF, and a release has the debug repository as an asset of its own,
  `dos64-<version>-debug.zip`, to be put at `https://claunia.com/dos64/debug` as it is.

2026-12-24. `pdb.c` reads CodeView in PDB files into the same model, from Microsoft's description of the format and
LLVM's documentation of it. The PDB fills the model of its image, which keeps the image's sections, frames and exports;
it is matched by the GUID and age of its info stream, and the PDB tried is the one beside the image of the file name
its debug directory gives, not its path where it was linked, which may be another computer's. What CodeView has
otherwise than DWARF:

- **Units** are the DBI's modules that a compiler made (not the linker's own), their names and directories from their
  build information, their ranges from their section contributions of code, and their file tables from their file
  checksums. Each unit has a unit of DWARF 5 beside it in `dw.units`, which has the numbers a location list is read
  with.
- **Lines**: every line is a place for a breakpoint (CodeView's statement bit tells statements from expressions, and
  clang never sets it), and there is no mark of the prologue's end unless a procedure gives one (clang's give none). A
  breakpoint on a function then goes to its second line; a function written on one line has a single row, and its
  body is taken to start where the ranges of its own arguments and locals first begin, after the prologue that stored
  them (`dbg_function.body`), not at its entry, before the frame is made. The lines of inlined
  calls, which CodeView keeps in their call sites' binary annotations rather than in the line table, are written into
  the rows where the calls are, as DWARF has them; an inlined call's caller's line at its first address is its call
  line.
- **Locations**: `S_DEFRANGE_FRAMEPOINTER_REL` is `DW_OP_bregN` on the frame register `S_FRAMEPROC` gives for locals or
  for parameters, `S_DEFRANGE_REGISTER_REL` and `S_REGREL32` on their register, `S_DEFRANGE_REGISTER` and `S_REGISTER`
  are `DW_OP_regN`, globals `DW_OP_addr`. A variable in memory at one place with no gaps has an expression, as DWARF
  writes one; any other has a location list, with its gaps left out, written in DWARF 5's form (`DW_LLE_start_length`,
  absolute addresses) into the model's own `.debug_loclists`. Parts of structures in registers
  (`S_DEFRANGE_SUBFIELD_REGISTER`) are not followed: such a variable has no location.
- **Types** come from TPI, every record that refers to a declaration taking its definition; a type keeps its type
  index in `die`. Names are CodeView's, qualified (`shapes::buffer<long,4>`), the name without its scopes being the
  part after the last `::`; templates have no parameters. The typedefs, which CodeView has only as `S_UDT` symbols, are
  types of their own; `LF_VFUNCTAB` is the artificial `_vptr$class`. A function's name to show is its public symbol's,
  demangled, as the publics hold the linkage names. TPI's types belong to no module: they are C++'s when a module with
  source in the program is C++, the compiler's record that every object has (also one without debugging information,
  as the C library's, which says C++) not counting.

2026-12-24, PKG's side of debug packages. `PKG.INI` lists repositories of debug packages in a section of their own,
`[Debug repositories]`, as `name=location` as in `[Repositories]`, which PKG before it ignores; `PKG REPO ADD /DEBUG`
adds one there, and PKG's screens have a check box for it. Their packages are kept apart from the offers: never listed
by `PKG LIST /AVAILABLE`, searched or shown in the screens until installed. `PKG INSTALL /DEBUG NAME` (or `NAME-DBG`)
installs the first debug repository's `NAME-DBG` whose version is the installed `NAME`'s and that needs `NAME` at
exactly that version (`=`), a looser need not making it `NAME`'s debug package; `NAME` not installed is an error, not a
reason to install it. An installed debug package never holds its package back: the resolver ignores its need of `NAME`
when `NAME` is upgraded, and `lib/pkg`'s `pkg_resolve_debug()` then picks the debug package of the new version,
installed after `NAME`, or, when no debug repository has it, removes the old one after asking with the rest, as a debug
package of another version is of no use. Removing `NAME` removes an installed `NAME-DBG` first; removing resolves the
list of packages together (`pkg_resolve_remove_list()`), so that a package removed with the one it needs is no longer
refused.

2026-12-24. The call stack and expressions (`stack.c`, `expr.c`, and `inspect.c` for their commands, which reach the
program through callbacks so that the host's tests run them on images the SDK built with memory of their own):

- **Frames**: `cfi.c`'s unwinder (D381) through each image's `.eh_frame` as the program has it in memory, its absolute
  pointers relocated by the loader, else its `.debug_frame` from the file the debugging information came from, moved
  by the image's bias, as DOS64's own DLLs carry only that. A call the compiler inlined is a frame of its own above its
  function's, sharing its registers, and sees only its own variables, as in the source; its caller's line is the call.
  A frame without debugging information is shown by the symbol before it and its image, or by its offset in its image.
  Where no image has CFI the walk follows RBP (D381), but a return address it finds outside every image ends the stack:
  the code that called the frame without CFI, as the C library's start of a program, kept something else in RBP.
  Each stop chooses frame 0; registers are set only there, as a caller's are saved wherever its callees put them.
- **Names** are looked up as C and C++ do: the frame's locals, innermost block first, and arguments; the members of
  `this`; the function's class and namespaces (from its demangled name: `geo::point::count`, then `geo::count`); the
  statics of its unit; the globals of its image, then of the others; any image's statics; functions, enumerators (an
  `enum class`'s only with its name, as `DW_AT_enum_class` marks it), exports; then registers, `$rax` always, `rax`
  when no variable has that name. `a::b` matches the demangled linkage names of globals and statics.
- **Types**: the model's, of the image a value came from, or C's own for numbers and registers, with DOS64's sizes
  (`long` is 4 bytes, as on Windows); a pointer or a part of an array the model has no type for is its type with
  pointers added or dimensions indexed. Numbers follow C's promotions and usual conversions, literals the type C gives
  them. A reference is followed where it is read, and shown with its own type.
- **Values** are shown as `(type) value`: integers in decimal, characters with their character, enumerators by name
  (flags as `(A | B)`), pointers in 16 hexadecimal digits with the string a `char` pointer points to or the symbol of a
  code pointer, aggregates expanded (a class's bases first as `<base> = {...}`, at most 100 elements and 8 levels),
  `char` arrays as strings. `.V` writes each variable as declared, `type name = value`; `.K` writes arguments briefly,
  aggregates as `{...}`.
- **Conditions** of breakpoints call `dbg_expr_truth()` in frame 0, which never sets anything (`=` is taken only by
  `.P`); `dbg_expr_lvalue()` gives an expression's address and size for a watchpoint on a variable.

2026-12-24. **Stepping by line and breakpoints** (`step.c`, `srcpos.c`, `bp.c`):

- **A step by line** runs the program an instruction at a time and stops at the first address of a line table row
  marked as a statement whose file or line differs from the line it started on, as GDB does: staying on the line, or
  landing in the middle of another, goes on. A call is stepped over by running to its return address with an INT 3
  there, and only when the stack pointer is back where it was before the call, so that a recursive call reaching the
  same address does not stop it. `.S` steps into a call whose first instruction has a line and runs to the end of the
  callee's prologue (`dbg_function_body`); a callee without one (the C library's, a DLL built without `-g`) is stepped
  over. `.N` steps over a call inlined into the line too: while the program is in an inlined call nested in the
  function it started in, it goes on. A `RET` of the function stops both in the caller, in the middle of the caller's
  line, which is what was being stepped out of. `.O` steps over calls until the function's `RET` runs, or, in an
  inlined call, until the program leaves its ranges. No unwinding is needed for any of it; the call frame information
  stays for `.K`. Each stop shows the address, the function, file and line, the calls inlined there and the line's
  text, its file found at its path, by its name beside the program, or in the current directory (the build's paths do
  not exist on DOS64), then the expressions of `.W`, as a stop of G or T does.
- **Breakpoints** are kept as written (a name, `file:line`, a C number) and found again in the images every time a
  program is loaded, so that one set before the program, or on a DLL's function, waits pending until an image has it:
  DOS64 loads a program's DLLs with it (D380), and that is the "later" a DLL is loaded. A name gives the end of the
  function's prologue and the entry of every call inlined from it, or an export of that name in an image without
  DWARF; a line, every run of rows it starts (up to eight places). Their INT 3 go in only for a run and come out again,
  so memory shows the program's bytes between runs; a run from a breakpoint's address steps its instruction first
  without it. G, P and the steps' runs to a return address stop at them; single steps do not need to.
- **Hits and conditions**: a hit counts when the condition holds; `HITS n` stops at the nth hit and every one after
  it (Visual Studio's "is greater than or equal to"), 1 by default. A condition that cannot be evaluated stops the
  program and says why, as GDB does, rather than letting it run past silently.
- **Conditions** are evaluated by `expr.c`, the evaluator of `.P`, in frame 0 of the stopped program: `bp.c` asks a
  callback, which DEBUG gives as `insp_truth()` and the tests as `dbg_expr_truth()` on an env of their own, so that
  `bp.c` needs no frames. A stop at a breakpoint shows the expressions of `.W`, as every stop does.
- **Watched variables**: `.WP` takes a variable by its name, or any lvalue, and watches it whole, its address and size
  from `dbg_expr_lvalue()` in the frame chosen with `.F`; `@name` is a variable, or else the address of a symbol, as
  the single-letter commands take it. The kind and the size are the last words of the line when they follow an
  operand, so that an expression may hold blanks.

2026-12-24. **The full-screen view** (`.VIEW`; `view.c` on `lib/tui`, its layout, the kinds of its command lines, its
command line and its panes' lines in `viewlay.c`, unit tested):

- **A face of DEBUG's commands, not a debugger of its own**: its keys type them, as Turbo Debugger's keys are known
  to DOS's users (F7 `.S`, F8 `.N`, Alt+F8 `.O`, F9 `G`, F4 `G` with the cursor's addresses, F2 `.BP` or `.BC`;
  among the instructions F7 `T` and F8 `P`), each echoed in the output pane, and its command line runs any command
  through `ctl_execute()`, as the prompt does. F3 switches the source and the instructions mixed with it (CodeView's
  key), F5 zooms a pane, F6 and Tab go through them, Ctrl+G shows a place, Alt+F5 the program's screen, Alt+X
  leaves. The breakpoints, the frame chosen and the expressions of `.W` are DEBUG's own, kept when the view is left.
- **Output to its pane**: while a command runs, standard output (handle 1) is a temporary file in `TEMP`, `TMP` or the
  root, as COMMAND.COM's pipes, which the pane reads back. A program loaded meanwhile would inherit that handle, so
  `view_debug_load()`, which debug.c calls in place of `dos64_debug_load()`, gives it the console for the load. The
  panes made of DEBUG's text (`.K`, `.V`, `.W`) are written by its functions into a second temporary file, as LLVM
  libc has no stream in memory. The output file is opened not to be inherited.
- **Screens swapped**: the program's screen is the screen as it was before the view, put back by closing the view
  while the program runs (G, P, T, the steps), as debuggers of DOS swap screens, and taken again when it stops. `A`,
  `E` without a list and `R` with a register read lines of their own, so they run at that screen too.
- **Layout**: 80 x 25 at least; the panes take the rows between the title bar and DEBUG's command line and keys. The
  left column holds the code, the call stack beside the locals, memory and the output, the right one (23 columns,
  as `RAX 0000000000000000` and `R`'s flags line need) the registers and the watches; a taller screen gives the code
  half of its extra rows. The mouse is not used.
- **No vector registers**: `DOS64_SYS_DEBUG_*` give a debugger the general registers, RIP and RFLAGS only, so the
  view shows those; showing XMM, YMM and ZMM needs a debugging call of the kernel that reads the program's saved
  extended state, not added here.

2026-12-24. **The vector registers** (`.VR`, `vregs.c`, unit tested), through D380's `DOS64_SYS_DEBUG_VECTORS`:

- **`.VR [register]`**, a dot and a word as the family is, the V of vector before R's letter: without a register, the
  x87 words and pointers, ST0 to ST7 (their 80 bits and their value), MXCSR and only the widest vector registers the
  processor has, ZMM0 to ZMM31, YMM0 to YMM15 or XMM0 to XMM15, each holding the narrower ones, with K0 to K7 under
  AVX-512; with one, that register alone: XMMn, YMMn and ZMMn also as floats and doubles, STn, MMn (physical register
  n, as MMX names them, not ST(n)), Kn or MXCSR. A register the processor lacks says so; another name is an error.
  Vector registers are written as numbers are, the most significant part first, in groups of 32 bits, and their lanes
  in the same order. ST's value is converted to a double, enough to read it.
- **Reading only.** The kernel's call writes them too, but DEBUG sets registers with `.P`, and its evaluator has no
  vector types: `$xmm0` in expressions, and setting a vector register, are left for when they are needed.
- **The view's registers pane** goes on, below the general registers and the flags, with the same registers, one 64-bit
  part a line under its register's name (" ZMM31 " and 16 digits fill its 23 columns). The pane, which had no focus,
  takes it with F6 and Tab as the others, and Up, Down, PgUp and PgDn scroll it, so that at 80 x 25 PgDn shows the
  x87 registers and MXCSR at once; a line that changed since the last command is highlighted, as a register is. This
  ends the bullet "No vector registers" above.

2026-12-24. **`.SRC [file:line|name|address]`** (`srclist.c`, unit tested) lists ten lines of source: around the line of
the frame chosen, which `.K` marks with `>` and `.F` changes, or around a place given as `.LINE` takes it; each line
as `MB nnnnn  text`, M being `>` on the frame chosen's line and B `*` on a line with an enabled breakpoint, `-` when
its breakpoints are all disabled. `.SRC` alone again lists the ten lines after the last ones, as `U` and `D` go on,
for as long as the program is still where it was when they were listed: once it has moved, `.SRC` lists around its
new place. The file is found as a stop's line is (`src_open_source()`), and `dbg_file_named()` gives the debugging
information's path of a file named by its name, as `.BP` and `.LINE` take it.

2026-12-24. The paths in DOS64's own debugging information are relative to the source tree: the target's files and the
SDK's programs that the build compiles with `-g` take `-ffile-prefix-map=<source tree>/=`, so that their debug files,
in the debug packages, name `apps/fc/fc.c` rather than the computer and the folder that built them, and `__FILE__` does
the same. The same files built in another folder or worktree are the same, which ccache's results shared between them
rely on.

### D380: Watchpoints are the debugged program's own debug registers, and a debugger lists the program's images

2026-12-23. M29's kernel side of source-level debugging, beside D054's calls: watchpoints, and the loaded images. DOS64
loads a program's DLLs only when the program starts, those it was linked with (D026); it has no loading of DLLs while
a program runs, and a debugger's list of the images is made once the program is loaded.

- **Watchpoints per program**: `DOS64_SYS_DEBUG_WATCH` (0046h) sets one of four watchpoints of the debugged program,
  on execution, writes, or reads and writes, of 1, 2, 4 or 8 bytes aligned to their size (execution: 1 byte), at a
  program's address (below 800000000000h). They are the processor's DR0 to DR3 and DR7, kept in the debug session and
  belonging to the program's `user_context`: there are no threads in the kernel (a program's fibers share its
  context), so per program is per thread. `arch/watch.c` computes DR7 (its local enables, conditions and lengths, and
  LE), pure and unit tested.
- **Loaded only while their program runs**: every entry into ring 3 (`user_call`, `user_resume`, `user_run_dpmi`) loads
  the debug registers of the context it enters and loads the previous context's back when it returns, DR7 being
  written only when a context with watchpoints comes or goes, so that nothing changes while nobody debugs. The programs
  the debugged program starts, its callbacks (a TSR's hook on top of it, a DLL's entry point), DPMI clients and the
  VDM run with DR7 clear, and so does DEBUG while the program is stopped. The VDM's DPMI host offers no watchpoints
  (functions 0B00h to 0B03h fail, as before), and DPMI clients cannot reach the debug registers: nothing of theirs
  changes.
- **The kernel itself keeps them set** while it works for the program, as a write into a watched buffer by READ is the
  program's write too. #DB has a handler of its own, on a stack of its own (IST 4), which reads DR6 and clears it
  (DR6 is sticky). From ring 3 the program stops (or, not being debugged, ends) as for any exception, with DR6's
  conditions; from ring 0 the watchpoints that fired are kept in the context and the kernel goes on, a data
  breakpoint being a trap after the access; the program stops when its system call returns, or the interrupt that set
  them off returns to it, as if the `syscall` instruction had raised it, with `DOS64_DEBUG_WATCH_SYSTEM`. The IST
  stack matters because MOV SS or POP SS holds a #DB back to the end of the next instruction: a `syscall` there takes
  it at the first instruction of the syscall entry, still on the program's stack. That same case with TF (a step held
  back into the kernel, whose TF the syscall cleared) panicked the kernel before; it is now ignored. Execution
  breakpoints never fire in the kernel, whose addresses they cannot be set to.
- **The event**: `DOS64_DEBUG_EVENT_WATCHPOINT` gives the vector 1, DR6 as the error code (bit _n_ for watchpoint _n_,
  and `DOS64_DEBUG_DR6_STEP`, which shows a step of TF ending on the same instruction: a step and a watchpoint
  coexist) and the address of the first that fired. An execution watchpoint stops before its instruction: the kernel
  sets RF in the registers it gives the debugger, so that the program runs on through it.
- **The loaded images**: `DOS64_SYS_DEBUG_MODULE` (0047h) lists the debugged program's modules in a
  `dos64_module_info`, as `DOS64_SYS_MODULE_INFO` describes a running program's: the program first, then the DLLs it
  was linked with, in the order the loader loaded them, with their names, the full paths they were loaded from (which
  each module now keeps), their bases and sizes, so that DEBUG finds their files and debugging information.
- **DEBUG** gets the least that proves them, in D379's family of commands beginning with a dot: `.WP [address [W|R|X]
  [size]]` (the address may be a register, as the program stopped at an INT 3 gives it in RAX), `.WPC n|*` and `.DLL`,
  which source-level work replaces or extends; and it says which watchpoint stopped the program.

Tested on the host: DR7's fields for each kind and length, the alignment and address rules, clearing, and DR6's hits
masked by what is enabled. In LEMU, with KVM and `-cpu host`, `tests/lemu/m29-debug/debug.sh`: DBGTEST.EXE, linked with
TESTDLL.DLL, calls it; a step held back by MOV SS into the syscall entry ends its program and not the system; and under
DEBUG the program stops on a write of 8 bytes, a step with the watchpoints set, an execution and runs on through it, a
file the kernel reads into a buffer watched for reads and writes of 4 bytes, and the program's own reads of it, and
`.DLL` lists the program and TESTDLL.DLL; under TCG too.

2026-12-24. **Ctrl+Break stops a running debugged program** (M29's source stepping): `DOS64_DEBUG_EVENT_BREAK`. The
keyboard sets a flag as the key comes, in its interrupt, beside the break it defers to the console; as an interrupt
or a system call returns to a debugged program, `user_debug_break` takes that flag and the program stops there, as
for a watchpoint the kernel set off, so that a loop that makes no system call stops too. `break_take` leaves a
debugged program's Ctrl+Break to that stop instead of ending it, and `DEBUG_RUN` swallows the console's break once the
program stopped (its deferred work run, then `con_check_break`), so that the debugger does not end by it as `^C`; a
Ctrl+Break pressed while the debugger waited is dropped before the program runs. Ctrl+C, a key in the buffer, stays
the program's, as D054 says. A new event rather than an exception of a made-up vector: the program raised nothing.

2026-12-24. **The vector registers**: `DOS64_SYS_DEBUG_VECTORS` (0048h) reads, or writes, the debugged program's x87,
SSE, AVX and AVX-512 registers in a `dos64_debug_vectors`: the x87 words and pointers, ST(0) to ST(7), MXCSR, ZMM0 to
ZMM31 (XMM and YMM being their low halves and quarters, so that one array serves every processor) and K0 to K7, with
`present`, the `DOS64_VECTORS_*` the processor and the kernel have (`fpu.c` enables AVX-512 only whole), the others
zero. They are the XSAVE (or FXSAVE) area the trap hook saves as the program stops, so they are as of the stop; before
it first runs, an area in the initial state every program starts with is made then, and kept, so that a write before
the first run holds. A write takes every register present, marks every component in use in XSTATE_BV and leaves the
rest of the header zero, as XRSTOR needs, so that it cannot fault in the kernel; an MXCSR with bits outside the mask
FXSAVE gives (FFBFh without one) is refused for the same reason. One call with a flag to write, as `DEBUG_PORT` has,
rather than a pair: the structure is read, changed and written back whole. `arch/xstate.c` reads and writes the area's
standard layout, the components' offsets from CPUID 0Dh, pure and unit tested (`tests/unit/xstate`).

### D381: DEBUG's locations and unwinding: readers of bytes and callbacks, apart from the program's model

2026-12-23. M29's DWARF expressions, location lists and call frame information are read in `apps/debug` (`dwexpr.c`,
`cfi.c`), written from the DWARF 4 and 5 specifications and the Linux Standard Base's `.eh_frame`. They take sections
as bytes with the address they have in the program, and ask everything else of the program through callbacks, so that
they depend on no model of the program and DEBUG's (D379) fills them from its own.

- **Expressions are evaluated to locations**: memory, a register, a value that is nowhere (`DW_OP_stack_value`), the
  expression's bytes (`DW_OP_implicit_value`), a pointer to an object that is nowhere (`DW_OP_implicit_pointer`),
  nothing (optimized out), or unavailable, and any of them in pieces, bit pieces too. Every operation of DWARF 4 and
  5 is done but those of other address spaces (`DW_OP_xderef*`), with DWARF 5's typed values of base types of up to 8
  bytes, floating point included, and the GNU forms compilers still emit. Memory, registers by their DWARF numbers
  (XMM registers 16 bytes wide), the frame base, the CFA, `.debug_addr`'s entries, thread-local addresses, base types
  and the locations of DIEs that `DW_OP_call*` name come through callbacks; a missing one makes the operations that
  need it unsupported, not wrong. An entry value cannot be known without the caller's frame at the call, so the piece
  it is in is unavailable: the rest of the object is still shown.
- **Objects are read and written through their locations**, gathering their pieces bit by bit; values that are nowhere
  are read but cannot be set.
- **Addresses move with the image**: a bias (where the image is less where it was linked) is added to `DW_OP_addr`,
  `DW_OP_addrx` and the location lists' ranges, not to `DW_OP_constx`'s constants.
- **Location lists** are DWARF 4's `.debug_loc` (base address selection entries) and DWARF 5's `.debug_loclists`
  (every `DW_LLE_*`, `DW_FORM_loclistx` through the offsets table); the default location holds where no range does,
  and a list with no range at the address makes the variable unavailable there.
- **The frame base** is `DW_AT_frame_base` evaluated: a register location gives the register's content (clang's
  `DW_OP_reg6` is RBP's value), a memory location its address (`DW_OP_call_frame_cfa` is the CFA).
- **Call frame information** is `.eh_frame` and `.debug_frame` (CIEs of versions 1, 3 and 4, DWARF 32 and 64; the
  augmentations z, R, P, L, S and those skipped by z's length; every pointer encoding, indirect ones through a memory
  callback), one table per section of a module, with its own bias. DOS64's images keep `.eh_frame`'s pointers
  absolute (lld's COFF output), so the bias moves them as it moves `.debug_frame`'s; pc-relative ones are taken from
  where the section is. An FDE is found through `.eh_frame_hdr`'s table where there is one (ELF), else through an index
  sorted once, else by reading every entry; an entry DEBUG cannot read is passed over, not taken as the end. Every
  `DW_CFA_*` but SPARC's and AArch64's is run; `DW_CFA_remember_state` keeps the CFA's rule with the registers', as
  compilers expect after an epilogue in the middle of a function. Rules are kept for the general registers, the return
  address and XMM0 to XMM15 (the Windows x64 convention DOS64 follows preserves XMM6 to XMM15); others are read and
  dropped.
- **Walking the stack** takes a frame's registers and gives its caller's: through the CFI of whichever module holds the
  address, which a callback finds, so that the walk goes through DLLs and the C library linked into each; a return
  address is looked up one byte before it, unless the frame below is a signal frame. A register with no rule is kept
  when the convention preserves it (a mask: DOS64's, or System V's for the host's tests) and unknown otherwise. Where
  no module has CFI for an address the walk goes on through RBP's chain, and the caller's frame says it was found so.
  The stack ends at a return address the CFI makes undefined, a return address or a frame pointer of 0 (the slot the
  kernel leaves above a program's entry is 0), or outside bounds the caller may give; a stack that would go down is an
  error, so that no walk runs for ever.

Tested on the host: every operation in hand-made expressions and CFA programs, every pointer encoding and augmentation,
`.eh_frame_hdr`; every row of the `.eh_frame` of an SDK-built C program and of part of a C++ one's, and of two
`.debug_frame`s, against llvm-dwarfdump's; a walk from a DLL into a program to the end of its stack; and the test
program's own stack, unwound from its CFI through each way of finding an FDE and through its frame pointers alone.

### D382: After an access to planar or chain-4 video memory, the emulated CPU goes on with the client's code

2026-12-23. Refines D101 and D375. In the VGA's planar modes and mode 13h's chain-4, each of a native client's accesses
to video memory faulted and the emulated CPU carried out that one instruction: DOOM 1.9, in mode X, drew 3 frames a
second, a fault for each pixel of a column or a span.
- **What was weighed:** a shadow of the planes, copied in and out around each change of the map mask, is wrong with the
  latches (D375). Chain-4 cannot be shown at the page level either: DOSBox keeps chain-4's byte *n* in plane *n* mod 4
  at plane offset *n* with its two low bits clear, so in its memory each four bytes of the window are followed by
  twelve that chain-4 does not reach, and a page of the window is spread over four of DOSBox's, which no alias
  shows; keeping it the other way would break a program that draws in mode 13h and then unchains it. A fast path for
  planar writes in write mode 0 with every plane enabled would still cost a fault a store, and would repeat the VGA's
  rules that DOSBox already has. Carrying on in the emulated CPU costs one fault a loop and leaves the map mask, the
  latches, the read map, the write modes, the bit mask and set/reset all to DOSBox's page handlers, as before.
- **The run:** after the faulting instruction, the emulated CPU goes on with the client's next instructions, with the
  client's LDT, segments and registers, while they keep reaching the VGA window's pages that are not plain memory: a
  counting page handler stands for them and passes each access on to DOSBox's own. The run ends when 256 instructions
  in a row reached none, when the client's slice ends (the hardware interrupts then come as when it runs natively),
  or before an instruction the emulated CPU does not carry out exactly as the processor would: anything of the FPU,
  MMX or SSE, whose registers are the processor's; segment loads, PUSHF and POPF, far transfers, interrupts, IRET,
  HLT, RDTSC, CPUID, privileged instructions; anything that can raise an exception (BOUND, INTO, invalid encodings,
  DIV and IDIV of memory); REP CMPS and REP SCAS, which DOSBox runs to their end and then goes on unseen; and 486
  instructions on an emulated 386. A DIV or IDIV of a register is carried out when its divisor and quotient are seen
  to raise no divide error, as DOOM's fixed-point divisions between columns do not. The client then goes on
  natively from there, with the registers and arithmetic flags the run left; its FPU, SSE and segment registers were
  never touched. IN, OUT, CLI and STI on the way are carried out by the host between two runs, exactly as when they
  fault natively, so ports see the time they are reached at (D365) and the virtual interrupt flag stays the host's;
  an interrupt taken there gives the client back to its native loop. A client that single-steps sees one instruction.
- **Speed:** instructions are decoded a straight run at a time, up to a jump, a call or a return, which the emulated
  CPU carries out in one go; the runs decoded are kept, by address, for the next pass of a loop, and used again only
  while their code is the same byte for byte. A REP MOVS, STOS or LODS is given as many cycles as its count, so that
  it ends in one go and the emulated CPU stops right after it.
- **Time:** the run takes the client's real time, which idle() catches up as the client's (D365); the machine's cycles
  are left as they were, as for one instruction.
- **Limits:** the emulated CPU reads the client's memory through DOSBox, where a page the client has not reads as
  FFh rather than faulting, which only a faulty program would notice; the linear framebuffer's pages that are not
  plain memory, as an S3's MMIO, are not counted, so a run there ends after 256 instructions.

The choice of instructions, their lengths, the runs kept and when a run ends (`dosbox/vdm/vidrun.cpp`) are unit
tested on the host. With KVM, against the VDM before this change: DOOM 1.9's `-timedemo demo3` from 3.0 frames a
second (24,643 realtics, with D365's fixes of the same day; without them it hung at its end) to 17.5 (4,274); Quake's
timedemo in mode 10 from 3.5 to 29.8, in mode 0 from 105.2 to 119.0, in mode 12 (640x480) from 193.9 to 279.8; PC
Player Benchmark's VGA mode from 283.4 to 772.0 and its 640x480 mode from 243.8 to 732.1, most of both from D365's
fixes, which alone give 464.2 there; Chris's 3D Benchmark 900.7 and 915.9, Superscape's 3D Benchmark 6.6 and 6.6, and
CACHECHK's clock 125.3 MHz in both. The DPMI test programs pass, and the screens of DOOM, Quake, PC Player Benchmark
and Wolfenstein 3D look as they should.

### D383: RFCOMM, DOS64's SDP records and SCO links in the kernel's layer, and the Headset profile in BTAUDIO.SYS

2026-12-23. M28's headsets' microphones need a voice link and the profiles that control it: HSP and HFP over RFCOMM,
SPP over RFCOMM too, each announcing itself in DOS64's SDP records. Those shared layers are the kernel's, written from
the RFCOMM specification 1.2 with ETSI TS 07.10's basic option, the Core Specification 5.4 (volume 4, part E, 7.1.26 to
7.1.28, 7.1.45, 7.7.35 and 7.7.36; volume 4, part B, 2.1) and the Hands-Free Profile 1.8's synchronous settings, before
any profile; the profiles build on their interfaces, which stay as committed.

- **RFCOMM** (`rfcomm.c`, pure, host tested; `rfcommlink.c`, the kernel's): one session a BR/EDR connection on L2CAP's
  PSM 3, started by DOS64 with its first data link connection (DLC) to the device, or taken when the device opens PSM 3;
  both at once, the device's channel is kept and DOS64's closed. A DLC DOS64 opens is negotiated with PN (credit-based
  flow control asked for, 7 credits, N1 the most both L2CAP channels carry, 1018 bytes with DOS64's MTU) then
  established with SABM; each side sends MSC once open. A peer without credits is flowed with MSC's FC bit and
  FCon/FCoff. Credits are given back as they are used, piggybacked on data or in an empty UIH. RPN is answered with its
  settings taken, or with 9600 8N1 when asked; RLS and Test are answered; an unknown command gets NSC. SABM, DISC and PN
  wait 20 s (T1). The initiator ends the session with its last DLC. The DLCI is the server channel shifted once with
  the direction bit: the channels of the side that did not start the session are on even DLCIs. A DLC's data is refused
  as busy while the controller's queue has fewer than 4 free slots, so that the session's own frames always fit.
- **The interface**, in `bluetooth.h` for the kernel and `driver.h` for loadable drivers (ABI 16, grown with functions
  only): `bt_rfcomm_open()` / `dos64k_bluetooth_rfcomm_open()` open a DLC to a device's server channel over a connection
  the caller holds; `_listen()` takes the DLCs devices open to a server channel (0 chooses the first free, 1 to 30),
  `_unlisten()`, `_send()` (at most the DLC's MTU, busy telling the client's `sent` later), `_modem()` (MSC's V.24
  signals), `_close()`. A DLC is known by a number never used again; its client's callbacks (`opened` with the
  connection, channel and MTU, `closed` with 0 or REFUSED, TIMEOUT, LOST, `received`, `modem`, `sent`) come from
  deferred work, as L2CAP's do. A driver's `dos64_bluetooth_rfcomm_client` has a size, to grow by.
- **DOS64's SDP records**: `sdpserver.c` keeps, after its A2DP source and AVRCP controller, up to 16 records added with
  `bt_sdp_add()` / `dos64k_bluetooth_sdp_add()`: a data element sequence whose first attribute is the record's handle,
  which the server writes (from 00010010h); `_remove()` takes one back. `sdp.c` gains, for the profiles' clients,
  `sdp_rfcomm_record()` (the first record of a list with one of the classes asked for, in their order, with its RFCOMM
  channel, profile version, SupportedFeatures and HSP's Remote Audio Volume Control) and `sdp_rfcomm_service()`, which
  builds a service's record on a server channel.
- **SCO and eSCO** (`sco.c`, the kernel's; HCI's commands, events and packets pure in `hci.c`): `bt_sco_open()` /
  `dos64k_bluetooth_sco_open()` sets a link up on a connection, CVSD in the air from the host's 16-bit linear samples
  at 8 kHz (voice setting 0060h), or transparent (0063h) for HFP's mSBC: eSCO with HFP 1.8's settings, best first,
  skipping those the controller's features lack (S3: 2-EV3, 10 ms, for power; S2: 2-EV3, 7 ms; S1: EV3, 7 ms; then
  SCO's D1: HV3 and D0: HV1 for CVSD; T2: 2-EV3, 13 ms, for quality, and T1: EV3, 8 ms, for transparent data), each
  refused one trying the next. `_accept()` takes the link the device sets up on a connection, accepted with any packet
  type and latency; a device's link nobody accepts is rejected. Setup Synchronous Connection is the legacy command, as
  every controller has it and the CSR8510 has no enhanced one; HCI's enhanced commands are built for a profile that
  will need them. One link a controller at a time.
- **SCO's data never waits on deferred work**: synchronous flow control stays off, as after a reset, so the link's pace
  is the transport's. The USB transport puts the controller's isochronous interface (the second, taken with the
  controller since D359) in the alternate setting for one link (2 for 16-bit CVSD, 1 for transparent data: the table of
  volume 4, part B, 2.1.1) as the link comes up, and back in 0 as it goes, and runs an isochronous stream each way of
  24 packets (D347). Each SCO packet is three of the endpoint's packets: its header and 3 x MaxPacketSize - 3 bytes of
  data (48, 24 samples, in setting 2's packets of 17 bytes), less if the controller's SCO buffers are shorter. As each
  packet goes out the layer fills it, asking the link's owner (`fill`) for the next SCO packet's data; the packets
  coming in are put together by their headers and handed to the owner (`received`), zeros where the controller says it
  received nothing; both in the stream's interrupt, with interrupts off. So a sound card's device fed from those
  callbacks runs at the controller's clock, as a USB sound card runs at its own. The link's `connected` and
  `disconnected` come from deferred work.

2026-12-23, on hardware (a CSR8510 and a Razer Kraken Kitty V2 BT over eSCO CVSD): the microphone recorded a constant
roar at full scale, whether the user talked or not. The controller's samples are 16-bit little-endian, but each of its
48-byte SCO packets started on the second byte of a sample, the last byte of the packet before's last sample;
`headset.c` paired the bytes of each packet from its first, so that every sample's high byte was the next one's low
byte. A USB capture's packets, paired one byte later, give the microphone's quiet noise (77 of 32767). The SCO data is
the controller's byte stream, not a packet of whole samples: `hfprate.c`'s `hfp_voice_in` takes the bytes across
packets, a sample cut between two put together, and pairs them on the even or the odd byte, the one whose samples
change less from one to the next, judged on each 128 samples (16 ms) and changed only when the other is four times
smoother; paired wrongly, a signal is noise at full scale, and a tone near full scale at 3.4 kHz still changes less
than that. The stream is taken from the link's start, while nothing records too, so that a recording starts paired.
Playing through the same link was right: the controller takes the host's samples from the packets' first byte.

2026-12-23, on the same headset: its button sends no AT+CKPD, even while the voice link is up, but AVRCP's PASS THROUGH
PLAY on the AVCTP channel, to DOS64 as the target, which answered NOT IMPLEMENTED, so the press did nothing and no
release followed. Many headsets and headphones have only that button. BTAUDIO.SYS answers PASS THROUGH's PLAY and
PAUSE, pressed and released, ACCEPTED, and makes each press the headset's button, Space, as AT+CKPD gives it; a press
repeated while the button is held (within 2.5 s of the last, the release unheard) is not another key, and the release
none. It holds for every A2DP sink, headphones without a microphone too: the play button of a Bluetooth audio device is
the headset's button, whichever device of the mixer plays. Its other operations stay NOT IMPLEMENTED, as DOS64 has no
player to control.

### D384: The Hands-Free Profile's pure half: DOS64 as the Audio Gateway, mSBC, and CVSD's 8 kHz

2026-12-23. M28's headsets' microphones, the part of HFP that touches no channel, written while D383's RFCOMM and SCO
are, from the Hands-Free Profile 1.8 (its Service Level Connection, codec connection, AT commands and appendix A's
mSBC) and A2DP 1.3.2's appendix B for SBC's decoding; BlueZ, oFono, PipeWire and libsbc were not read. Nothing here
has run with a headset: it is tested on the host only.

- **Where**: `drivers/audio/btaudio/`, pure files that BTAUDIO.SYS will compile and `tests/unit/btaudio` compiles now:
  `hfp.c` (the gateway), `msbc.c` (mSBC's packets and decoder), `hfprate.c` (CVSD's rate), and `sbc.c`'s encoder,
  which makes mSBC's frames.
- **DOS64 is the Audio Gateway**, the headset the hands-free unit, as a phone is. `hfp.c` is a state machine fed the
  bytes of the RFCOMM channel and giving the result codes to send, with no channel of its own. The Service Level
  Connection is AT+BRSF (DOS64 announces extended errors, codec negotiation, HF indicators and eSCO S4: 0F00h), AT+BAC
  when both negotiate codecs, AT+CIND=? and AT+CIND? (a computer that is on: in service, full signal and battery, no
  call), AT+CMER, AT+CHLD=? when both announce three-way calling (answered with (0,1,2); DOS64 does not announce it)
  and AT+BIND when both have HF indicators, the headset's battery level enabled. The steps are taken in any order; the
  connection is up once the last one the features call for is answered.
- **No calls**: DOS64 never sends RING, and call, callsetup and callheld stay 0. The audio connection is the gateway's
  own, without a call (4.11.3): with codec negotiation +BCS proposes mSBC when both have it and the controller carries
  transparent eSCO (the driver says), else CVSD, and the headset's AT+BCS agrees; an answer of another codec or none in
  time fails it, and a new AT+BAC while it waits starts it again. AT+BCC, the headset asking for audio, is an event:
  the driver decides, as only the HFP device chosen in MIXER uses the headset's audio. Section 5.7's settings of each
  codec are given to try in turn: T2 then T1 for mSBC; S4 when both have it, S3, S1 and SCO's D1 for CVSD.
- **Buttons are keys**: ATA, AT+CHUP, AT+BLDN, AT+BVRA, ATD and HSP's AT+CKPD each become an event for the driver to
  give the kernel as a key, and are answered ERROR, or +CME ERROR 3 (not allowed) once the headset asked for them with
  AT+CMEE, where they need a call; AT+BVRA is refused unless voice recognition is announced, which it is not. What
  DOS64 does not know is ERROR, or +CME ERROR 4. AT+CLIP, AT+CCWA, AT+COPS, AT+CLCC, AT+CNUM and AT+BTRH? are answered
  as a phone with no call answers them; AT+NREC=0 is refused, DOS64 having no echo cancelling to switch off.
- **Volume**: AT+VGS and AT+VGM, the headset's own buttons, are events; +VGS and +VGM set it, when it has remote volume
  control. MIXER's 0 to 100 is HFP's 0 to 15, rounded, each gain coming back to itself. +CIEV reports the gateway's
  indicators as AT+CMER and AT+BIA ask; AT+BIEV gives the headset's battery.
- **Commands as headsets write them**: ended by CR, LF or both, in any case, with spaces outside quotes, cut into any
  pieces or several in one packet; a line longer than 128 bytes is answered ERROR and the next is read.
- **mSBC** is `sbc.c`'s encoder with a flag in its configuration: syncword ADh, the two reserved bytes of zero (which
  the CRC covers as they are), 15 blocks, the rest fixed; 57 bytes a frame, each in a 60-byte packet behind the H2
  header (01h and 08h, 38h, C8h, F8h by sequence number) and before a byte of padding. FFmpeg 9.0.2's mSBC encoder made
  a stream of two tones that the tests keep (`data/tone16.msbc`); the encoder makes the same bytes, the tests'
  floating point decoder decodes it at 47.1 dB of signal to noise. The microphone's decoder is in integers, as
  drivers have no floating point: 12.6.4's reconstruction in Q12, figure 12.3's synthesis with its matrix in Q28 and
  the prototype in Q31, 64-bit sums; it agrees with the floating point decoder at 89.7 dB. It finds the H2 headers in
  the SCO data however the controller cuts it (USB's 24 and 48 bytes, HCI's 60, single bytes) and finds its step again
  after noise; a frame whose CRC fails, and the frames a jump of the sequence numbers says were lost (up to three), are
  concealed by the last good frame at half the level of the one before, silence from the fourth.
- **CVSD's 8 kHz**: the controller codes CVSD itself from 16-bit linear samples at 8 kHz (voice setting 0060h), so the
  host has no CVSD codec. The headset's HFP device of the mixer has one rate, fixed as it registers before any codec is
  agreed (D163): mSBC's 16 kHz. A CVSD link has the mixer's samples halved and the microphone's doubled by a half-band
  filter of 47 taps (Kaiser, in Q15, flat to 3.4 kHz, 50 dB down from 4.6 kHz): tones of 300 Hz to 3 kHz pass at 65
  to 82 dB, and 6 kHz, which halving would fold to 2 kHz, is 84 dB down.
- **What the driver still needs**, once D383's RFCOMM and SCO are in BTAUDIO.SYS: DOS64's SDP record of the gateway
  (service class 111Fh, its RFCOMM server channel, HFP 1.8, SupportedFeatures from `hfp_ag_sdp_features()`) and an
  RFCOMM server on that channel, as headsets connect to the gateway; the headset's hands-free record (111Eh) read for
  its channel when DOS64 connects, which it prefers to HSP's when the headset has both; the DLC's bytes given to the
  state machine and its output sent; the codec's settings tried with the SCO layer, mSBC on the transparent
  isochronous setting, its packets encoded and decoded here; the "(headset)" device of the mixer, mono at 16 kHz,
  output and input, which, chosen in MIXER, moves the headset from A2DP to HFP; the buttons as keys and the battery
  shown by BLUETOOTH.

### D385: Bluetooth's serial ports: BTCOM.SYS's COM devices over RFCOMM, MODE's settings as RPN, the lines as MSC

2026-12-23. M28's Serial Port Profile (SPP 1.2), on the RFCOMM layer D383 gives the kernel, written from SPP 1.2,
RFCOMM 1.2 (its null-modem emulation) and the TS 07.10 control messages it keeps. Untested on hardware, as the user
asked: no serial device was paired.

- **A loadable driver, BTCOM.SYS** (`drivers/bluetooth/btcom`), as few machines need it:
  `DEVICE=BTCOM.SYS [COMn=address[,channel]]... [COMn=SERVER] [/IDLE:seconds] [/Q]`, up to four ports named COM2 to
  COM9; COM1 is refused, as it carries the kernel's log and the debug monitor (D068). With no port named, COM5 is the
  server port. A port named as a UART's hides that UART from programs, as a DOS device driver replaced the device of
  its name: COM5 and up are the convention, COM2 to COM4 for an old program that knows only those.
- **A client port** belongs to a paired device's address. As a program opens it, the driver holds the device's ACL
  connection (`dos64k_bluetooth_connect()`), asks SDP for its Serial Port records (1101h) and takes the first whose
  ProtocolDescriptorList is L2CAP then RFCOMM with a server channel, or the channel the line gives (for a device with
  several, or one that publishes none), joins the device's RFCOMM session, the kernel's one for the link, which HSP and
  HFP share, and opens the DLC. SPP 1.2 asks for security mode 4: the layer encrypts with the device's key, so a port
  works only with a paired device. The connection is let go `/IDLE:` seconds (10 by default) after the last handle
  closes, once what was written has gone, or 10 s past that at most, so that commands one after another (a COPY, then a
  TYPE) do not page the device each time. A connection that cannot be made fails reads and writes as not ready for 2 s,
  then the next use calls again, so a program that tries in a loop does not page without end. A connection lost drops
  DSR, CTS and DCD (their changes marked), drops what was not sent, keeps what came for reading, fails a read waiting
  as not ready, and the next use calls again.
- **The server port**: DOS64 publishes an SDP record, the Serial Port class, L2CAP and RFCOMM on the server channel the
  RFCOMM layer gives, the public browse group, English's language base, the profile at 1.2 and the name `DOS64 COMn`,
  and listens on its channel. A paired device that opens a DLC to it gets the port, one device at a time; the device
  ends the connection, never DOS64. Until one comes, reads wait as on a UART with nothing plugged in, and writes fill
  the ring until `TO=` and `RETRY=` decide, as D068 says.
- **Bytes** go through unchanged: the line settings are a virtual port's, told to the device, which may bridge to a
  real line (an RS-232 adapter) or ignore them (a GPS, a printer, a microcontroller's module). The rings are D068's:
  4 KiB received, 2 KiB to send, with `kernel/src/dev/uart.c`'s rings and flow control.
- **MODE's settings are RPN's** (sent as a DLC opens, and again when a change alters what RPN carries): the speed as
  the nearest of RPN's nine rates, 2400 to 230400 (the faster halfway, 2400 for the slower speeds), the speed asked
  kept for MODE to show; the data bits; one stop bit, or one and a half, which TS 07.10 has for two with 6 data bits
  or more; parity and its type; `XON=ON` as XON/XOFF on input and output, `RTS=HS` as RTR on input, `OCTS=ON` as RTR on
  output, `DTR=HS` as RTC on input and `ODSR=ON` as RTC on output; `IDSR=` stays the port's, RPN having no flag for
  it. A device's RPN command is answered taking every parameter but a rate with no code, and its values become the
  port's, so that MODE shows what the device set; a port's speed goes to 230400.
- **The modem lines are MSC's**, RFCOMM's null modem: DOS64 sends RTC for DTR, RTR for RTS, and DV with DTR (a null
  modem wires DTR to the other end's DCD), never IC or FC; the device's RTR is CTS, its RTC DSR, its IC RI and its DV
  DCD, in the 16550's modem status register with its change bits, which `DOS64_SYS_PORT_GET` clears as it reads
  them. The handshakes are D068's: RTS or DTR drop at three quarters of the receive ring and come back at a quarter;
  XON and XOFF go ahead of the data; output waits for CTS with `OCTS=ON` and for DSR with `ODSR=ON`. MODE COMn BREAK
  sends MSC's break octet, in its 200 ms units (1 to 15); a break received is counted as D068's.
- **Credits** are RFCOMM's flow control, which SPP 1.2 requires: a port gives the device credits only for the frames
  its receive ring has room for, so nothing the device sends is dropped while a program does not read; RTS and XOFF
  only reach a device that bridges to a real line.
- **The pure half** is written and tested on the host: `spp.c` (RPN's values both ways and the answer to a device's,
  MSC's signals and breaks, a device's Serial Port record found and DOS64's built, checked with the kernel's SDP
  server), `port.c` (rings, flow control, credits, the settings and status `DOS64_SYS_PORT_GET` gives, the connection's
  decisions as a client and a server) and `config.c` (the command line). The driver compiles the kernel's `sdp.c` and
  `dev/uart.c`, as BTAUDIO.SYS compiles `sdp.c`.
- **What the driver waits for.** The driver ABI's character devices (`dos64_char_device`) are told neither of opens
  nor of closes, and carry no port settings: BTCOM.SYS needs a serial device of its own, added by a new function with a
  structure that has a size field (read, write, input ready, open, close, get and set `dos64_port_settings`, break),
  and the kernel's `DOS64_SYS_PORT_GET`, `DOS64_SYS_PORT_SET` and `DOS64_SYS_PORT_BREAK` must take `DOS64_PORT_COM1`
  + 4 to + 8 (05h to 09h, below LPT's 11h) and route them to the device, and MODE take COM5 to COM9. Until then a port
  would connect at its first read or write and let go `/IDLE:` seconds after its last use (a program polling for
  input or a read waiting counts as a use), its settings 9600 baud, 8 data bits, no parity, 1 stop bit, out of MODE's
  reach. And D383's RFCOMM must be reachable by a loadable driver: the session of a device's link shared by its
  profiles, a DLC opened to a channel and a server channel listened on, an SDP record registered with the kernel's
  server, and the credits it gives asked of the DLC's owner instead of its fixed seven. The glue is written once both
  are on devel.
- **The VDM**: its DOSBox Staging has serial ports with the null modem and soft modem backends. A backend opening
  DOS64's COMn as a device (`serialN=` naming the port in `VDM.INI`) would take BTCOM.SYS's ports as any other, and
  give DOS programs a Bluetooth serial device on their COM1 to COM4; no change to the VDM now.

### D386: LE Audio: liblc3 in the vector registers' sections, the kernel's isochronous channels, BAP in BTAUDIO.SYS

2026-12-23. M28's LE Audio task: headsets that play and record at once over LE's connected isochronous channels, as a
third device of the mixer beside the A2DP and HFP ones, chosen in MIXER and never switched by itself, as the user
decided. Written from the Bluetooth Core Specification 5.4 (volume 4, parts B and E; volume 6, part B), the Basic Audio
Profile 1.0.1, PACS 1.0.1, ASCS 1.0.1, VCS and VCP 1.0, CSIS and CSIP 1.0.1, LC3 1.0 and the Assigned Numbers.

- **LC3 is Google's liblc3, imported, not written again** (`third_party/liblc3`, 1.1.3 and eleven commits, Apache-2.0,
  compatible with GPL-3.0-or-later; linked into BTAUDIO.SYS, a loadable driver, so its licence goes with DOS64's
  package). Weighed against an encoder and decoder written from the specification: liblc3 passes the Bluetooth SIG's
  LC3 conformance tests (its repository's reports), is about 130 KB built without LC3plus (`LC3_PLUS` and
  `LC3_PLUS_HR` 0), and encodes a 10 ms stereo frame at 48 kHz in 73 µs and decodes a microphone's 10 ms at 32 kHz to
  48 kHz in 65 µs (on the build machine, with SSE and no AVX); a fixed-point LC3 of our own, which drivers' general
  registers would have allowed, would be thousands of lines (MDCT, LTPF, TNS, noise shaping, the arithmetic coder,
  concealment) proven by nothing but its own tests. liblc3 is floating point, so:
- **Drivers may use the vector registers between `dos64k_fpu_begin()` and `dos64k_fpu_end()`** (driver ABI 16 grown):
  the program's state is saved with XSAVE or FXSAVE into one area of the kernel's, the initial state loaded (every
  exception masked, default rounding, so a program's MXCSR never faults the codec), and restored after. One section at
  a time, none from an interrupt, nothing in between that waits, so that no other work runs inside it; a second is
  refused and the driver does without (an SDU dropped). liblc3 is built with SSE but not AVX, as its own object
  library, with `-mstackrealign`, as kernel paths need not keep the stack aligned for SSE; `lc3math.c` gives the six
  `<math.h>` functions it calls.
- **The kernel carries isochronous channels; the driver sets them up** (`drivers/bluetooth/iso.c`, `isodata.c`, pure
  and host tested): as a controller with CISes starts, LE Read Local Supported Features, LE Read Buffer Size v2 (the
  ISO buffers), LE CIS Established in the LE event mask, and LE Set Host Feature for isochronous channels (bit 32),
  without which the controller refuses a CIG. A driver sends the commands of isochronous channels through
  `dos64k_bluetooth_iso_command()` (a whitelist, and Disconnect only of a CIS), queued like the connections' commands
  and told their result, a reset dropping them telling -1; the kernel watches LE Set CIG Parameters and LE Remove CIG
  for the CISes' handles. Over USB, ISO data goes on the bulk endpoints with the ACL data (volume 4, part B), told
  apart by the handle: a packet of a CIS's handle is put together (the PB flags, the SDU header, its time stamp) and
  handed to the driver that set the CIS up, with LE CIS Established and the CIS's Disconnection Complete. SDUs sent
  (`dos64k_bluetooth_iso_send()`, which never waits) are cut to the ISO packets' length and go first in the connections'
  sending work, in the ISO buffers Number of Completed Packets gives back.
- **ATT stays the HID host's**, which answers the device's requests and runs HID over GATT on every encrypted LE link.
  Once it is done there (or found no HID service), the responses it does not wait for, and every notification and
  indication (which it confirms), go to the drivers holding the link; `dos64k_bluetooth_att_mtu()` says when a driver
  may send, one request at a time. A paired LE device's connection is now given, and found by
  `dos64k_bluetooth_connect()`, by the address it was paired with rather than its resolvable private one; and a
  connection a driver holds is no longer let go as unused by the reconnection's housekeeping.
- **BAP's unicast client is BTAUDIO.SYS's** (`bap.c`, pure, over the kernel's GATT client, tested against a headset
  written from ASCS's state machine): discovery of PACS (the LC3 capabilities, audio locations, available and
  supported contexts), ASCS (the ASEs and the Control Point), VCS and CSIS; the configuration chosen once: stereo as one
  ASE of both front channels (the left frame first in each SDU), as two ASEs of one channel each on two CISes, or mono;
  LC3 at 48 kHz where the device takes it, 10 ms frames where it takes them, else 7.5, 120 bytes a channel (96 kbit/s,
  BAP's 48_4) within its range; a mono microphone at the highest of 48, 32, 24 and 16 kHz it gives, on the first CIS,
  both ways. The ASEs go through Config Codec, Config QoS (the device's preferred framing, PHY, retransmissions,
  latency, and a presentation delay of 40 ms within its range), Enable (media's context for the sink, conversation's
  for the source, where available), Receiver Start Ready for the source, and back through Disable and Receiver Stop
  Ready, one Control Point operation at a time, each waited for until every ASE named has notified. The CIG and CISes
  are the driver's (`leiso.c`): LE Set CIG Parameters with BAP's SDU interval both ways, LE Create CIS, the data paths
  over HCI (transparent, the codec in the host), Disconnect when the stream stops (the CIG kept for the next), LE
  Remove CIG when the device goes. A coordinated set's size and rank are read; only the member paired plays.
- **The mixer's device** (`leaudio.c`): "<name> (LE Audio)", 48 kHz, output and input at once. A paired LE device of a
  headset's or speaker's appearance is registered as the driver loads, any other paired LE device that may play sound
  asked once it connects (the background scan of D376 connects paired LE devices), and one without PACS and ASCS let
  go. The sound is read from the mixer at the SDU interval's pace (`pace.c`, 20 ms ahead at first, dropped past 100 ms
  late), encoded a channel at a time by liblc3 (which takes the mixer's 48 kHz to a lower stream rate itself), and sent
  with consecutive sequence numbers; the microphone's SDUs are decoded at 48 kHz (liblc3's decoder taking the stream's
  rate up), a lost or short one concealed, and given to the programs that record, both channels the same. The volume
  is Volume Control's, both ways (Set Absolute Volume with its change counter, read again when out of date), or the
  samples are scaled. Nothing plays or records: the ASEs are disabled and the CISes disconnected.

Tested on the host: liblc3 as the driver builds it at BAP's settings, round trips of two tones at 67 dB (48 kHz, 96
kbit/s) to 41 dB (16 kHz, 32 kbit/s), decoded at 48 kHz too, a lost frame concealed, and `lc3math.c` against the C
library; ISO data packets byte for byte, cut to the controller's length and put together, malformed ones refused; BAP's
discovery, configurations of one ASE, two ASEs and mono, a whole stream and its stop and release, the volume both
ways with a stale change counter, a device without ASCS, an unencrypted link and a refusal; the HCI commands and LE CIS
Established byte for byte. On artemisa's AX210 through VFIO, with no device: the kernel read its LE features (CIS
central and peripheral) and its 8 ISO buffers of 248 bytes, took isochronous channels, and BTAUDIO.SYS's CIG of
BAP's 48_4 setting (10 ms, 240 bytes to the device and 80 from it, 2M, 2 retransmissions, 20 ms) was set up (CIS
handle 900h), its input data path over HCI accepted (the AX210 takes it before the CIS is established), and the CIG
removed. No LE Audio headset was connected: discovery on a real device, the CIS, the ISO data both ways and the volume
wait for one.

- **The Headset profile in BTAUDIO.SYS** (`hsp.c` and `at.c`, pure, host tested; `headset.c`): DOS64 is the audio
  gateway of HSP 1.2. Its record (Headset Audio Gateway 1112h and Generic Audio, HSP 1.2, "Voice Gateway") is added to
  DOS64's SDP records on the first free RFCOMM channel, which BTAUDIO.SYS listens on. When a paired audio device's
  connection is made, its records are asked for the Headset profile; the first with a headset's class, HSP 1.2's 1131h
  before the older 1108h, gives its RFCOMM channel, and the headset gets its "(headset)" device. DOS64 opens a DLC to
  that channel 1.5 s after the connection, unless the headset opened one to DOS64's first, which is taken instead.
  AT+CKPD=200, AT+VGS and AT+VGM are answered OK, anything else ERROR. A headset whose only profile is HSP but has no
  A2DP sink is not taken: its connection is the A2DP device's.
- **One device a profile, chosen with MIXER, never switched by itself** (the user's decision): the "(headset)" device
  plays and records in mono at 16 kHz, the Hands-Free profile's wide band rate, so that HFP's control can drive the
  same device, preferred to HSP when a headset has both. The driver looks every 200 ms at the devices MIXER chose to
  play and to record (`dos64k_audio_chosen()`, a new function of the driver ABI): while the "(headset)" device is one
  of them, or plays or records, the headset's A2DP stream is held suspended (the A2DP device's mixer read at its pace
  and dropped, as when the headset is away) and a CVSD link is set up; once it is neither, the link is ended and A2DP
  let go, streaming again if something plays on it. A link refused is tried again every 5 s; after the second refusal
  DOS64 sends RING, and the headset's button tries again at once, for headsets that take the gateway's link only once
  their user answers.
- **The voice**: the link's fill callback reads the mixer's 16 kHz frames and halves them with D384's half-band filter
  (`hfprate.c`) into the CVSD link's 8 kHz samples; its received callback doubles the microphone's samples for the
  streams that record; both in the controller's isochronous interrupt, so the device runs at the controller's clock.
- **Volume and button**: MIXER's master volume is the headset's speaker gain (+VGS, 0 to 100 as 0 to 15, rounded) and
  its microphone volume the headset's microphone gain (+VGM); the headset's AT+VGS and AT+VGM come back to MIXER. Its
  button is a key: Space (scan code 39h), which pauses players and answers "press any key".

Tested on the host: RFCOMM's frames against TS 07.10's FCS (SABM 1Ch, UA D7h, DISC FDh, UIH 70h), two sessions talking
as client and server (PN, SABM, MSC, credits run out and given back, N1 lowered by a small L2CAP MTU, a peer without
credits flowed by MSC and FCon/FCoff, RPN, RLS, Test, NSC, timeouts); SDP's RFCOMM records built and found; HCI's
synchronous commands, events and SCO packets put together from 17-byte pieces; the AT parser and HSP's gateway. The
CSR8510 dongle was in another session's use while this was written: the synchronous side on it and a headset, the
user's Razer Kraken Kitty V2 BT, wait for the main session.

### D387: DOS64 being found: visible for a while, and the pairings a device starts, as the responder on BR/EDR and LE

2026-12-23. M28's "Being found": a phone pairs with DOS64 from its own Bluetooth settings. Written from the Core
Specification 5.4 (volume 4, part E, 7.3.11, 7.3.26, 7.3.56, 7.8.5 to 7.8.9 and 7.8.25; volume 3, part H, 2.3 to 3.6
from the responder's side; volume 3, part C, 4.1 and 9.2) and the Supplement's data types.

- **Visible for a while, never by default.** A new call of group 06h, `DOS64_SYS_BLUETOOTH_VISIBLE` (066Ah), makes a
  controller visible for so many seconds, 120 for `BLUETOOTH VISIBLE`, 300 at most, 0 ending it, and returns at once;
  `DOS64_SYS_BLUETOOTH_VISIBLE_TIME` (066Bh) tells the seconds left. A timer of `visible.c`, running only while a
  controller is visible or must be put back, sends the commands from deferred work, the controller held: the local
  name, which is NET.CFG's `HOST_NAME` or DOS64, the class of device of a desktop computer (000104h) and the extended
  inquiry response with the name, then LE's advertising parameters (ADV_IND every 100 to 150 ms from the public
  address), data (Flags, the appearance of a generic computer, the name, shortened when it does not fit) and scan
  response, and the advertising turned on. listen.c's Write Scan Enable becomes 03h, inquiry scan with page scan, and
  LE's background scan waits, legacy scanning and advertising together not being every controller's; legacy
  advertising only, as D370 keeps the legacy and extended commands apart. A central that connects stops the
  advertising, which starts again once it has gone; a controller that refuses it three times is found over BR/EDR
  only. When the time is over the advertising stops and listen.c sets back what reconnection needs (02h with a BR/EDR
  bond, else 00h); the name and the class of device stay, unseen. A reset ends the visibility.
- **Devices that are not paired are answered while visible**: BR/EDR's Connection Request, through listen.c's owner,
  DOS64 the peripheral as with paired devices, its class of device kept for the device's kind; and an LE connection to
  the advertising (LE Connection Complete with the peripheral's role, never taken for the connection DOS64 makes), with
  the same owner. Those connections are let go as listen.c lets go the others, but not while a pairing goes on over
  them. Only paired devices are asked to authenticate after 3 s.
- **A pairing a device starts is DOS64_SYS_BLUETOOTH_PAIRING's pairing**, marked `DOS64_BLUETOOTH_PAIRED_INCOMING`,
  only when the call asked for `DOS64_BLUETOOTH_PAIR_INTERACTIVE` and a program has called
  `DOS64_SYS_BLUETOOTH_VISIBLE_TIME` in the last 2.5 s: a user is there to compare the number. Otherwise, and while
  another pairing goes on, it is refused as before, so that nobody near pairs with a computer left visible.
  - BR/EDR: the first of the device's IO Capability Response, IO Capability Request or user events starts it; DOS64
    answers DisplayYesNo with MITM protection and general bonding, the number of User Confirmation Request goes to the
    user, a device without input or output pairs as Just Works, a PIN is refused. The pairing is done once Link Key
    Notification's key is kept, the device encrypting when it wishes; its name is then asked for.
  - LE: a central that connects while a user answers is sent a Security Request (bonding, MITM, Secure Connections),
    and its Pairing Request starts `leresp.c`, SMP's responder, pure and beside lepair.c: DOS64 answers
    KeyboardDisplay as it does as the central, Secure Connections and CT2, the central's IRK and identity asked for,
    DOS64's LTK (legacy pairing) and identity given, its IRK a random one as its address is public. LE legacy pairing
    and Secure Connections, every method; the central's DHKey check is kept while the user compares and checked before
    DOS64's is sent; the controller's LTK Request is answered with the STK or the LTK (EDIV and Rand 0), and DOS64's
    keys go first once the link is encrypted, then the central's are taken. One LTK is kept a bond: legacy pairing's is
    the one DOS64 gave, which the central uses only while DOS64 is its peripheral, so the central's own is not asked
    for, and the bond is marked (`PeripheralKey=Yes` in BLUETOOTH.INI) not to be used by DOS64 as the central;
    Secure Connections' LTK serves both roles.
  - **The LE LTK Request is answered** from then on: the pairing's key, or a bond's whose LTK serves DOS64 as the
    peripheral and whose EDIV and Rand match; refused otherwise.
- **`BLUETOOTH VISIBLE [seconds | OFF]`** waits while the controller is visible, the seconds left on one line, polling
  `DOS64_SYS_BLUETOOTH_VISIBLE_TIME` and the pairing; it shows a pairing as PAIR does (the number, the passkey shown or
  typed) and ends when a device is paired, the time is over or Esc is pressed, ending the visibility. The full-screen
  view uses the same two calls.

Tested on the host: the responder paired with lepair.c's central for every method and failure, against 2.2.3's and
2.2.4's sample data from the responder's side, the key file's mark, and what DOS64 advertises read back with the scan's
parser. On the CSR8510 dongle passed through to QEMU: every command accepted (Write Local Name, Write Class of Device,
Write Extended Inquiry Response, Write Scan Enable 03h, LE Set Advertising Parameters, Data, Scan Response Data and
Enable, on and off), and the controller back to Write Scan Enable 00h without bonds when the time was over, after Esc
and after `BLUETOOTH VISIBLE OFF`. No device was paired or connected: a phone pairing with DOS64 needs the user's.

### D388: BLUETOOTH's full-screen view, and BLUETOOTH alone opening it at the console

2026-12-23. `BLUETOOTH` alone opens a full-screen view on lib/tui, in MIXER's style: a bar of tabs, a framed panel on
the desktop, and a key bar whose keys take a click too. Three tabs: Devices, those the controller heard, the strongest
first, as `DOS64_SYS_BLUETOOTH_DEVICES` gives them, with their names, kinds, signals, addresses and a paired or
connected mark; Paired, the devices paired with it and their connections; Controllers, as `BLUETOOTH /LIST` lists
them. The view reads the controllers and the shown controller's devices twice a second, so a scan fills Devices as it
hears them and a device connecting by itself shows up; the selection follows a device by its address as the list
changes its order. S scans, Enter pairs in Devices and connects or disconnects in Paired, C, D and F connect,
disconnect and forget, O turns the controller on or off, asking before turning it off. It needs no new system call:
it is the calls of D358, D359 and D374 that the command line makes.

A pairing runs in a window of the view's own that follows `DOS64_SYS_BLUETOOTH_PAIRING` without waiting for a key, as
lib/tui's dialogs do: the device may move on, or give up, while a number is on the screen. The number to compare is
answered with Yes or No (Y, N, a click; Esc is No), the passkey to type on the device shows a star for each digit the
device tells, and the passkey a device shows is typed in a lib/tui dialog with a field. Connecting waits in a window
like it, until the connection is encrypted or 30 seconds have gone, as `BLUETOOTH CONNECT` does; Esc stops waiting.

`BLUETOOTH` alone listed the controllers, with exit code 1 when there are none. As NET SCAN does (D294), it opens the
view only when its output is the console; redirected, or with `/LIST`, it lists them as before, so a batch file that
asks whether there is a controller with `BLUETOOTH > NUL` still gets its exit code, and one that shows the list adds
`/LIST`. Every other form, `ON`, `OFF`, `SCAN`, `PAIR`, `PAIRED`, `CONNECT`, `DISCONNECT` and `FORGET`, is as it was.
`/C:n` chooses the controller the view starts on. Names are UTF-8 and shown in the screen's code page, a character it
lacks as `?`.

The controllers' and devices' words, addresses and the lists of devices heard and paired are `apps/bluetooth/words.c`,
which calls nothing of the system and is tested on the host in `tests/unit/btcmd`; the view is `view.c`.

2026-12-23, later. With D387's `DOS64_SYS_BLUETOOTH_VISIBLE` on devel, V makes the controller shown visible for
`DOS64_BLUETOOTH_VISIBLE_SECONDS`, with `DOS64_BLUETOOTH_PAIR_INTERACTIVE`, and V again stops it. The view's refresh
asks `DOS64_SYS_BLUETOOTH_VISIBLE_TIME` every 500 ms, well inside the two seconds the kernel wants to see a user
there, and the pairing window asks it too while a pairing goes on; the seconds left show in the heading. A pairing a
device starts, `DOS64_BLUETOOTH_PAIRED_INCOMING` in its flags, is told from the last one as BLUETOOTH VISIBLE does:
the pairing's state is kept when V starts, and one with another address, state or flags is new. It goes through the
same window as Enter's, and once a device is paired the controller stops being visible, as BLUETOOTH VISIBLE stops.
Leaving the view stops it too, as nobody is left to answer a device. The Devices key bar gives C's place to V, to fit
80 columns; C still connects.

### D389: DOS64_SYS_CONFIG_INFO fills as much of `dos64_config_info` as the caller's size says, at least 404 bytes

2026-12-23. `dos64_config_info`'s `size` says the structure "may grow", but the call wrote the whole of the kernel's
structure whatever the caller had: once it grew, every program built before would have had bytes written past its
own. Of its callers, COMMAND passed a structure of zeros, size 0; the CFGINFO test program left `size` unset; LOGIN
alone set it. The user approved the fix.

- **The caller sets `size`** to its structure's size; the kernel writes the smaller of it and its own structure's, and
  the `size` it writes back is its own structure's, so that a program learns there is more, as `dos64_net_interface`
  is given (`write_sized`).
- **Old callers**: a `size` smaller than the structure's first version, 404 bytes (`CONFIG_INFO_FIRST_SIZE`, today's
  `sizeof`), is taken as 404: every program built so far has a structure of at least that size, so COMMAND's 0 is
  given exactly what it was given before. A program that left `size` unset with a larger value gets no more than the
  kernel's structure, which is still 404 bytes; once the structure grows, such a program could be written past, so
  COMMAND and CFGINFO now set `size`, and the SDK Reference tells programs to.
- `dos64_get_config_info()`, a new function of libdos64, makes the call, so that the SDK Reference documents it.

### D390: The computer's name is CONFIG.SYS's HOSTNAME, kept by the kernel; NET.CFG's Host_Name is a card's for DHCP

2026-12-23. The user asked that the computer's name be set in CONFIG.SYS and apply wherever the network uses one. It
was NET.CFG's `Host_Name`, a setting of each Protocol TCPIP section: `dos64k_host_name()` took the first section's,
"DOS64" without one, so a computer had no name before NET.CFG was read, none without a card, and one per card.

- **`HOSTNAME=name` in CONFIG.SYS**, a directive beside LASTDRIVE and COUNTRY, read by `config.c`
  (`config_host_name()`) and kept by the kernel (`startup_host_name()`, in `startup.c`), "DOS64" without it, so the
  name exists before and without the network's stack. The name is a DNS label (RFC 1123): 1 to 63 letters, digits and
  hyphens, neither first nor last a hyphen, kept as written; anything else is "Error in CONFIG.SYS line n" and the name
  stays. No dots: the domain is NET.CFG's `Domain_Name` or the lease's.
- **Known before the first DEVICE line**: a network card's driver asks DHCP for an address as it loads, with the name,
  so the HOSTNAME line that applies to the menu item chosen (the last one the walk visits, `config_last()`, which
  `config_country()` now uses too) is taken before the walk, as COUNTRY's is (D052); the walk then carries it out again
  in order, reporting a bad line. A line to be confirmed (F8, `?`) is taken only when the walk reaches it, and a
  HOSTNAME in a CHAINed file once its line is reached, after the earlier cards' DHCP began.
- **What takes it**: `dos64k_host_name()` returns it, so SMB.SYS's session setup gives it as the workstation's name, as
  does every driver that names the computer, as Bluetooth's visible name will; each card's DHCP sends it as option 12.
- **NET.CFG's `Host_Name` stays, as a card's override for DHCP**: a section's `Host_Name` is what its card sends to DHCP
  in place of HOSTNAME's, and what `dos64_net_interface.host_name` (IPCONFIG /ALL) shows for it; nothing machine-wide
  takes it any more. Precedence: for a card's DHCP, its section's `Host_Name`, then HOSTNAME, then "DOS64"; for
  everything else, HOSTNAME, then "DOS64". Old NET.CFG files keep working: their name still reaches DHCP.
- **DHCP always sends a name** now, "DOS64" without HOSTNAME or `Host_Name`, as Windows always sends its own; before,
  a card without `Host_Name` sent none.
- **NetBIOS's 15 characters**: DOS64's SMB client and server speak to port 445 directly and need no NetBIOS name; NTLM's
  workstation field takes the whole name. Where a NetBIOS name is needed, the first 15 characters are taken, as Windows
  takes them of a longer computer name; HELP, CONFIGURE and the User's Guide say to keep names to 15 characters on
  Windows networks.
- **Not machine names, left as they are**: SMB1's native OS and LAN manager strings ("DOS64", the system's name, as
  Windows sends "Windows 2000 2195"), the iPhone lockdown client's label ("DOS64", the program's name, as
  libimobiledevice sends its program's), the pairing certificate's "CN=DOS64 Host" (a fixed subject Apple's devices do
  not show), and the names of DOS64's EFI boot entries, volumes and packages.
- **Programs** read it with a call of its own, `DOS64_SYS_HOST_NAME` (0x081A: a buffer and its size; the name's
  length, or DOS64_E_INVALID_PARAMETER when it does not fit), and libdos64's `dos64_get_host_name()`, rather than a
  field at the end of `dos64_config_info`, which could not grow safely until D389. The user approved it. NET CONFIG
  shows it, with or without a card; SERVER takes its first 15 characters as its NetBIOS name when SERVER.INI gives
  none (`server_config_parse()` is given the computer's name as the default).
- The loader's settings mirror no CONFIG.SYS directive, so HOSTNAME has no LOADER.INI setting.

- **Programs**: NET's computer name and SERVER's default name need the name without a card. The proposed reading is a
  call of its own, `DOS64_SYS_HOST_NAME` (0x081A: a buffer and its size; the name's length), rather than a field at the
  end of `dos64_config_info`: DOS64_SYS_CONFIG_INFO writes the whole structure whatever the caller's size, and COMMAND
  passes it none, so growing it would write past the programs built before. It waits for the user's approval, as
  changes to `<dos64/syscalls.h>` do. Until then NET shows the first card's name, which is HOSTNAME's unless its
  section has a `Host_Name`, and SERVER's default name stays "DOS64".
- The loader's settings mirror no CONFIG.SYS directive, so HOSTNAME has no LOADER.INI setting.

### D391: Future Crew's Second Reality joins the demos, as released, freeware and public domain, at a 486's speed

2026-12-23. `C:\DEMOS` (D094, D368) gains Future Crew's demo Second Reality (`2NDREAL`), the winner of Assembly '93,
which the user chose. As D368's programs are, it is imported in `third_party/secondreality` from its original release
of 1993-10-07, never a later collection, unmodified, with an `UPSTREAM.md` giving its origin (the Hornet Archive's
`demos/1993/0-9/2ndreal.zip`, which holds what Future Crew's `2NDREAL1.ZIP` and `2NDREAL2.ZIP` unpack to and has no
BBS comment), checksums, license and date; the five files keep the upper-case names `README.1ST` gives them. Future
Crew's patch of 1994 (`2NDFIX.EXE`, for some motherboards' timers) is left out: the demo is shipped as released, and
runs in the VDM without it. Why it may be shipped, free of charge: `README.1ST` says "This demo is freeware. It can be
freely distributed without modifications. No money can be charged for it.", and `FCINFO10.TXT` says the same of all of
Future Crew's demos; and in 2013 Future Crew's Mika Tuomi published its source code and data under the Unlicense,
which releases them into the public domain and lets anyone distribute the software in source form or as a compiled
binary, for any purpose. `FCINFO10.TXT` asks PD distributors to contact Future Crew first; the Unlicense, which came
twenty years later from Future Crew, needs no such contact, and DOS64 charges nothing for it.

- **Its speed**: Second Reality is a real-mode program made for a 486 at 33 MHz. At the VDM's own speed for 16-bit
  programs (3000 cycles, a 386SX's) its 3D parts draw about 6 frames a second; with 12000 cycles, the User's Guide's
  figure for a 486 at 33 MHz, about 20. DOS64's `SECOND.VDM` beside `SECOND.EXE`, the program's own settings (as a PIF
  was), gives it those 12000 cycles; the VDM's default stays as it is for the older programs it suits.
- **Its sound**: the setup screen offers the Gravis UltraSound, the Sound Blaster and the Sound Blaster Pro; README.TXT
  and the User's Guide name the Sound Blaster Pro, which the VDM emulates (its Sound Blaster 16 answers as one) and
  which plays the music in stereo on DOS64's sound card. The 1 MB of EMS it needs with a Sound Blaster is there by
  default.
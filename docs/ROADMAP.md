# DOS64 Roadmap

Milestones are listed from most to least important. Work on the lowest-numbered milestone that is not finished.
Within a milestone, take the first unchecked task unless a later one is a prerequisite.

## How to use this file

- Each `- [ ]` task is roughly one commit. Split a task into several commits when it turns out larger. Never merge
  tasks into one commit.
- Tick the box (`- [x]`) in the same commit that completes the task.
- When a task needs a new subtask, add it to the list in the same commit as the work that revealed it.
- A milestone is finished when all its tasks are ticked and its **exit criteria** pass, as described in
  [TESTING.md](TESTING.md).
- Design decisions made while working go in the decision log of [ARCHITECTURE.md](ARCHITECTURE.md).
- The [Additional programs](#additional-programs) and the [Backlog](#backlog) at the end hold wanted programs and
  features with no milestone. They come after every milestone, the additional programs first, unless the user asks
  for one of their tasks earlier.

---

## M0. Project infrastructure

- [x] Top-level `CMakeLists.txt` with options and subdirectories for every module
- [x] `CMakePresets.json` with the presets `uefi-debug`, `uefi-release` and `host-tests`
- [x] `cmake/toolchain-uefi.cmake`: clang plus lld-link for `x86_64-unknown-windows-gnu`, freestanding, no red zone,
      no SSE in kernel code
- [x] GoogleTest as a `third_party/googletest` submodule, with the `tests/unit` target in the `host-tests` preset
- [x] `lib/base`: freestanding string, memory and formatted-print helpers, built both freestanding and for the host,
      with a first unit test
- [x] `tools/check-format.sh`: runs clang-format on changed files and checks the final-newline and blank-line rules
- [x] `tools/mkimage`: host tool that builds a FAT disk image and an ISO from a staging directory. It may call mtools
      and xorriso until `lib/fs` can write images itself
- [x] `tests/lemu/`: VM definitions (q35, OVMF, AHCI disk, CD-ROM, COM1 to file) and a README for driving them through
      the LEMU MCP server
- [x] Source file header template (SPDX line plus license block), documented in AGENTS.md

**Exit criteria:** `cmake --preset host-tests && ctest --preset host-tests` passes. `cmake --preset uefi-debug` builds
an empty UEFI application that LEMU boots to its "hello" message on serial.

## M1. Bootloader

- [x] UEFI entry, with serial (COM1) and ConOut logging helpers
- [x] `BootInfo` structure in `boot/include/bootinfo.h`, versioned
- [x] Load `\DOS64.SYS` from the loader's own volume through Simple File System
- [x] PE32+ image loading and relocation, using `lib/pe` (create the library here, with unit tests)
- [x] Collect the memory map, GOP framebuffer, ACPI RSDP, SMBIOS and the boot device path
- [x] GOP mode selection, with optional `\EFI\DOS64\LOADER.INI`
- [x] Page tables: identity map for the transition, higher-half kernel, direct map
- [x] `ExitBootServices` with a memory-map retry loop, then `SetVirtualAddressMap`
- [x] Jump to the kernel entry. A stub kernel prints `DOS64` to serial and halts

**Exit criteria:** in LEMU the loader logs every step and the stub kernel prints its message after exiting boot
services.

## M2. Kernel core

- [x] Kernel entry, `BootInfo` validation, early serial log
- [x] GDT and TSS with IST stacks; IDT with exception handlers
- [x] Panic screen on serial and the framebuffer, with registers and a stack trace
- [x] Physical memory manager from the UEFI memory map, with unit tests for the allocator logic
- [x] Virtual memory manager: map, unmap and protect pages
- [x] Kernel heap (slab plus large allocations)
- [x] ACPI table discovery: RSDP, XSDT, MADT, FADT, HPET, MCFG
- [x] LAPIC and IOAPIC setup, with the 8259 masked (and the 8259 as a fallback)
- [x] HPET and PIT drivers; LAPIC timer calibrated to 1 kHz; tick counters
- [x] RTC through UEFI `GetTime`/`SetTime`, with CMOS as a fallback
- [x] Reboot and power off through UEFI `ResetSystem`
- [x] Kernel log ring buffer
- [x] Deferred-work queue and idle loop (`hlt`)

**Exit criteria:** the kernel boots, prints the memory size and the timer frequency, survives a deliberate page fault
test with a readable panic, and powers off on command.

## M3. Console

- [x] Built-in code page 437 fonts (8x16 and 8x8) from FreeDOS CPIDOS, generated at build time
- [x] Framebuffer text renderer: cell grid, the 16 colours, attributes
- [x] Cursor drawing and shapes, scrolling, dirty-cell updates
- [x] Text modes of 80x25, 80x43 and 80x50
- [x] i8042 controller and PS/2 keyboard driver; scan code set 1 and 2 decoding
- [x] Key translation with the US layout built in; shift states and LEDs; typematic
- [x] Type-ahead buffer and key stack
- [x] `CON` device: cooked and raw input, line editing, Ctrl-C, Ctrl-Break and Ctrl-S
- [x] Built-in debug monitor: extend the M2 COM1 monitor (`kernel/src/core/monitor.c`) to inspect memory and
      devices, and make it removable in release builds

**Exit criteria:** text typed on the keyboard echoes on screen in colour, the screen scrolls correctly, and the debug
monitor's `screen` command returns the console text. (LEMU's screen-text tool only reads VGA text mode, and the DOS64
console is drawn on a framebuffer.)

## M4. Storage

- [x] PCI enumeration over ECAM (MCFG), with the legacy port I/O method as a fallback
- [x] Block device layer and request interface
- [x] Buffer cache (LRU, write-back)
- [x] AHCI driver: port discovery and IDENTIFY
- [x] AHCI read and write DMA, interrupt-driven
- [x] ATAPI over AHCI: READ(10), READ TOC, media change
- [x] MBR partitions, including extended and logical (parser in `lib/part`, unit tested)
- [x] GPT partitions, including CRC checks
- [x] RAM disk driver
- [x] Drive letter assignment in DOS order; boot drive from `BootInfo`

**Exit criteria:** the kernel lists every disk, partition and CD-ROM in the LEMU VM, with drive letters in the right
order, and reads sectors from each.

## M5. Filesystems and long file names

- [x] VFS core: drive table, mount and filesystem driver interface
- [x] Path parsing: drive letters, `\` and `/` separators, `.` and `..`, device names, truename (unit tested)
- [x] 8.3 name rules, alias generation with numeric tails, wildcard matching (unit tested)
- [x] Code page and UTF-8 conversion tables (437, 850, 852, 866 and others later)
- [x] FAT12/16/32: BPB parsing and FAT chains, read only
- [x] FAT: directory reading with VFAT long names
- [x] FAT: file and directory creation, writing, deletion and renaming, with long names
- [x] FAT32 FSInfo; volume label and serial number
- [x] FAT formatting code (used by `mkimage` and later by `FORMAT`)
- [x] ISO9660: volume descriptors, directories and files
- [x] ISO9660: Joliet and Rock Ridge long names; multi-extent files
- [x] ISO9660: El Torito boot catalogue parsing
- [x] exFAT: boot region, up-case table and allocation bitmap, read only
- [x] exFAT: writing, including checksums and the allocation bitmap
- [x] exFAT formatting code
- [x] `tools/mkimage` switched to `lib/fs` for FAT and exFAT images, and for the FAT El Torito boot image
- [x] ISO9660 image writing in `lib/fs` (primary tree, Joliet, Rock Ridge, El Torito), and `mkimage iso` switched to it
- [x] Loader: boot from ISO9660 through Block I/O and `lib/fs`
- [x] Loader: boot from exFAT by scanning partitions from a FAT ESP
- [x] Unit tests: every filesystem reads images built by external tools (mtools, mkfs.exfat, xorriso) and the other way
      round

**Exit criteria:** LEMU boots from a FAT12 floppy image, FAT16 and FAT32 disks, an exFAT disk with a small ESP, and an
ISO9660 CD. In each case the kernel lists the root directory with long names. Scenario:
[tests/lemu/m5-filesystems](../tests/lemu/m5-filesystems/README.md); the floppy is read from an AHCI copy until the
USB drivers of M11. The floppy's variant was dropped on 2026-12-23, as the user decided: the kernel alone no longer fits
on a 1.44 MB floppy, even without its debugging information.

## M6. System calls and program loading

- [x] `syscall` and `sysret` entry, ring 3 transition, register conventions
- [x] Syscall table and `kernel/include/dos64/syscalls.h`
- [x] Process Info Block (PIB), environment block and command line
- [x] Handle table and system file table; standard handles bound to `CON`, `AUX` and `PRN`
- [x] File handle syscalls: open, create, close, read, write, seek, duplicate, truncate, flush
- [x] Directory syscalls: find first and next with long names, mkdir, rmdir, chdir, getcwd, rename, delete, attributes,
      times
- [x] Drive syscalls: current drive, free space, volume information
- [x] Memory syscalls: allocate, free, resize and query, with owner tagging
- [x] Time syscalls: date, time, ticks, sleep
- [x] Console syscalls: character and line I/O, raw and cooked modes, input status
- [x] Video syscalls, text (the INT 10h services): 40x25, 80x25, 80x43, 80x50 and monochrome modes, cursor position
      and shape, pages, scrolling, reading and writing characters and attributes, teletype output, writing strings
- [x] Video syscalls, palette and fonts: attribute palette, DAC, blinking or bright backgrounds, loading and reading
      fonts, saving and restoring the video state
- [x] Video syscalls, graphics: the CGA, EGA, VGA and VESA modes as surfaces scaled onto the display, the native mode,
      pixels, mapping the screen into programs, presenting and waiting for retrace
- [x] Device IOCTL syscalls
- [x] UEFI variable syscalls (get, set, enumerate) over runtime services
- [x] PE32+ program loading in ring 3, with relocation
- [x] `EXEC` and `EXIT`, return codes, freeing resources on exit
- [x] Executable type detection: native, DPMI or 16-bit (the 16-bit and DPMI types report "not supported" until M12)
- [x] Critical-error handler hook and the default "Abort, Retry, Ignore, Fail?" prompt
- [x] Ctrl-C and Ctrl-Break handling according to `BREAK`
- [x] `KeepResident` (TSR)
- [x] Hook API: timer, keyboard, idle, Ctrl-C, before and after syscalls, multiplex services
- [x] Character devices: `NUL`, `CLOCK$`, `COMn`, `LPTn`

**Exit criteria:** a test program built against a minimal crt0 opens, writes and reads a file, runs a child program,
gets its return code, and installs a TSR that keeps counting timer ticks after the program exits.

## M7. SDK (cross-compiling)

- [x] Program loader: imports from DOS64 libraries (DLLs) and TLS callbacks
- [x] `sdk/cmake/dos64-toolchain.cmake` for `x86_64-w64-windows-gnu` with the DOS64 sysroot (`x86_64-pc-dos64`
      since D123)
- [x] `crt0`: entry point, argument splitting, exit
- [x] `libdos64`: syscall wrappers and the `<dos64/...>` headers
- [x] LLVM libc full build with a DOS64 OS layer: string, ctype, stdlib, math
- [x] LLVM libc: stdio, files, time, errno mapping from DOS errors
- [x] POSIX shim: `open`, `read`, `write`, `stat`, `dirent`, `getcwd`, `unistd` basics
- [x] compiler-rt builtins
- [x] libunwind, libc++abi and libc++ (no threads)
- [x] `sdk/samples/hello` (C), staged in `\SAMPLES`
- [x] `sdk/samples/hellocpp` (C++ with exceptions), staged in `\SAMPLES`
- [x] SDK packaging: install tree and a README (`sdk-package` target)

**Exit criteria:** HELLO.EXE and HELLOCPP.EXE, built on the host, run in LEMU and print their output. The C++ sample
throws and catches an exception.

## M8. CONFIG.SYS and the boot sequence

- [x] `kernel/src/core/config.c` parser with unit tests: directives, comments, case-insensitivity
- [x] `FILES`, `BUFFERS`, `LASTDRIVE`, `BREAK`, `STACKS`, `DOS` (the last two ignored)
- [x] `SET`, `COUNTRY`, `NUMLOCK`, `SWITCHES`
- [x] Kernel import library `dos64krnl.lib`: the functions the kernel exports to drivers, and a sample loadable driver
- [x] `DEVICE` and `DEVICEHIGH`: load PE32+ `.SYS` drivers
- [x] `DEVLOAD`: loads a `.SYS` driver from the command line after boot, with its arguments, through a driver loading
      syscall that `DEVICE` shares; block drivers get the next free drive letters, character devices their names
- [x] `INSTALL` and `INSTALLHIGH`, run in order once `CONFIG.SYS` is read
- [x] `SHELL` and the default shell, `\COMMAND.COM /P`; the kernel's console when there is none
- [x] Menus: `[MENU]`, `[COMMON]`, `MENUITEM`, `MENUDEFAULT`, `MENUCOLOR`, `SUBMENU`, `INCLUDE`; `%CONFIG%`
- [x] F5 (clean boot) and F8 (step-by-step confirmation); `?` before a directive
- [x] DR-DOS extensions: `GOTO`, `GOSUB`, `RETURN`, `ECHO`, `CLS`, `CPOS`, `TIMEOUT`, `SWITCH`

**Exit criteria:** a `CONFIG.SYS` with a three-item menu boots with each item, and the chosen item reaches
`AUTOEXEC.BAT` as `%CONFIG%`.

## M9. 4DOS-compatible shell (`COMMAND.COM`)

The command list below was checked against the command table of the 4DOS 8.00 sources (`CMDS.C`). Those sources
may be read as a reference for behaviour, switches and messages (decision D032); their code is not used.

### Core

- [x] `lib/shell` tokenizer and parser: quoting, escape character, command separators, conditional `&&` and `||`,
      grouping with `( )`
- [x] Redirection: `<`, `>`, `>>`, `>&`, `>&>`; pipes through temporary files
- [x] Variable expansion: `%VAR%`, `%n`, `%&`, `%$`, nested expansion
- [x] Internal variables (`%_cwd`, `%_date`, `%_dos`, `%_row` and the rest of the 4DOS set)
- [x] Variable functions (`%@ext[]`, `%@len[]`, `%@substr[]`, `%@eval[]` and the rest of the 4DOS set)
- [x] Expression evaluator for `@EVAL` and `IF`
- [x] Program search through `PATH`, executable extensions and `PATHEXT`-like rules
- [x] Batch file execution (`.BAT`) with labels and `%0`-`%9`
- [x] `.BTM` files (loaded in memory)
- [x] Aliases, including multi-command and keystroke aliases
- [x] Command line editing, history, history window and filename completion
- [x] Directory history
- [x] `COMMAND.INI` parsing and options, with 4DOS.INI's directives (D033)
- [x] `DESCRIPT.ION` file descriptions
- [x] Switches `/P`, `/C`, `/K`, `/E`, `/F`, `/L`, `/Y`
- [x] `/P` runs `AUTOEXEC.BAT` from the boot drive, with `%CONFIG%` from the `CONFIG.SYS` menu
- [x] Ctrl-C handling and "Terminate batch job" prompts

### Internal commands

- [x] `?`, `ALIAS`, `UNALIAS`, `ATTRIB`, `BEEP`, `BREAK`, `CALL`, `CANCEL`, `QUIT`
- [x] `CD`/`CHDIR`, `CDD`, `MD`/`MKDIR`, `RD`/`RMDIR`, `PUSHD`, `POPD`, `DIRS`, `DIRHISTORY`
- [x] `CHCP`, `CLS`, `COLOR`, `CTTY`, `DATE`, `TIME`, `TIMER`, `DELAY`
- [x] `COPY` (including concatenation, `/S`, `/U`, `/R` and the rest of the switches)
- [x] `DEL`/`ERASE`, `MOVE`, `REN`/`RENAME`
- [x] `DESCRIBE`
- [x] `DIR` with every 4DOS switch (colours, descriptions, sorting, `/F`, `/B` and so on)
- [x] `DO` with all its forms; `FOR` (with `/R`, `/L`, `/F`); `LFNFOR`
- [x] `ECHO`, `ECHOS`, `ECHOERR`, `ECHOSERR`, `TEXT`/`ENDTEXT`
- [x] `DRAWBOX`, `DRAWHLINE`, `DRAWVLINE`, `SCREEN`, `SCRPUT`, `VSCRPUT`
- [x] `ESET`, `SET`, `UNSET`, `SETLOCAL`, `ENDLOCAL`
- [x] `EXCEPT`, `GLOBAL`, `SELECT`
- [x] `EXIT`, `REBOOT`
- [x] `FFIND`, `HEAD`, `TAIL`, `TEE`, `Y`, `LIST`, `TYPE`
- [x] `FREE`, `MEMORY`, `TREE`, `TRUENAME`, `VOL`, `VER`, `VERIFY`
- [x] `GOSUB`, `RETURN`, `GOTO`, `SHIFT`, `REM`, `PAUSE`
- [x] `IF`, `IFF`/`ELSEIFF`/`ELSE`/`ENDIFF`, `SWITCH`/`CASE`/`DEFAULT`/`ENDSWITCH`
- [x] `INKEY`, `INPUT`, `KEYBD`, `KEYSTACK`
- [x] `HELP` (runs the system's `HELP`, D035), `HISTORY`, `LOG`, `ON`, `OPTION`, `SETDOS`
- [x] `LH`/`LOADHIGH`, `LOADBTM`, `SWAPPING` (accepted; meaningful where possible)
- [x] `PATH`, `PROMPT` (all 4DOS prompt metacharacters)
- [x] `TOUCH`
- [x] `FUNCTION`, `UNFUNCTION`: user-defined functions
- [x] `SETERROR`, `WHICH`, `TRANSIENT`, `COUNTRY`, `IDLE`
- [x] `EJECTMEDIA`, `CLOSETRAY`, `LOCK`, `UNLOCK` (`LOCK` and `UNLOCK`, which did nothing, were removed later: `LOCK`
      is DR-DOS's)
- [x] `START`, `TITLE` (4DOS's commands for Windows sessions: accepted, explaining what DOS64 does instead)

**Exit criteria:** a LEMU scenario runs a batch test suite under `tests/lemu/shell/` that touches every internal
command, and its output matches the expected transcript.

## M10. Essential utilities

Each utility goes in `apps/<name>/` and accepts the union of the MS-DOS, PC-DOS and DR-DOS switches where they do not
conflict. Start from the FreeDOS program whenever one exists and its license allows distribution, following the
procedure in [FreeDOS-based programs](#freedos-based-programs). This applies to M17 too.

### FreeDOS-based programs

1. Import the unmodified FreeDOS source into `apps/<name>/` in its own commit, with an `UPSTREAM.md` giving the
   origin, version and license.
2. Port it to a native DOS64 program built with the SDK, in separate commits.
3. Compare it against the MS-DOS, PC-DOS and DR-DOS documentation, and add a task here for every missing switch,
   behaviour or message. Many FreeDOS programs are incomplete, and the program is not done until it matches the
   originals.
4. When the FreeDOS code is mostly 16-bit or BIOS-specific and porting would cost more than rewriting, write the
   program from scratch instead and say so in `UPSTREAM.md` or the commit body.

### Tasks

- [x] Drive IOCTLs for the disk utilities: disk and volume information, sector reads and writes, volume locks (D037)
- [x] `FDISK`: MBR and GPT; creating and deleting partitions; ESP creation for exFAT boot disks
- [x] `FORMAT`: FAT12/16/32 and exFAT; `/Q`, `/S`, `/V`, `/FS:`
- [x] `SYS`: makes a volume bootable, ESP handling included
- [x] `SYS`: creates or updates the volume's UEFI `Boot####` entry and can make it the default boot entry in
      `BootOrder` (with a switch to list entries and choose the default)
- [x] `LABEL`
- [x] `CHKDSK`: FAT and exFAT volume report and checks; it repairs nothing and sends users to `SCANDISK` (D038)
- [x] `SCANDISK`: a check as thorough as `fsck.vfat` and `fsck.exfat`, or more, built on lib/fs's `fs_check`: the boot
      sector and its FAT32 and exFAT backups, FSInfo, the exFAT boot checksum and up-case table, every directory entry
      (names, long-name pieces and their checksums, `.` and `..`, duplicate names, dates, attributes), the FAT copies,
      cluster chains, lost and cross-linked clusters and the allocation bitmap
- [x] Text-mode user interface library (`lib/tui`), which SCANDISK, EDIT and the other full-screen programs share:
      MS-DOS 6's menu bar and pull-down menus, dialogs with buttons, fields, check boxes, radio buttons, lists and
      progress bars, message boxes, colour and monochrome themes, and its DOS64 backend
- [x] `SCANDISK`: MS-DOS ScanDisk's screens on `lib/tui`: the areas as they are checked, with Pause, More Info and
      Exit; the surface scan's map of the clusters; the results and the log; a report instead when the output is
      redirected
- [x] `SCANDISK`: FAT repairs in `fs_check`, each problem in MS-DOS ScanDisk's dialog (Fix It, Don't Fix, More
      Info) unless `/AUTOFIX`, lost clusters saved as files or freed (`/NOSAVE`), with an undo file (`/UNDO`)
- [x] `SCANDISK`: `SCANDISK.INI` and `/CUSTOM`, which take the answers from it, and `/FRAGMENT` for a file's
      fragments
- [x] `SCANDISK`: exFAT repairs in `fs_check`, and DOS64's short name files (D016) checked against their
      directories and brought up to date
- [x] `SCANDISK`: marking the clusters the surface scan cannot read as bad, and moving what files had in them
- [x] `XCOPY`
- [x] `XCOPY`: `/Z` resumes a copy that was cut off, as Windows NT's restartable mode does (D049)
- [x] `DELTREE`
- [x] `MORE`: a filter and with files, the console's height, and Windows NT's `/E`, `/C`, `/P`, `/S`, `/Tn` and `+n`
- [x] `FIND`: `/V`, `/C`, `/N`, `/I`, DR-DOS's `/F` and `/S`, several files, wildcards and long names
- [x] `SORT`: `/R`, `/+n`, a collating order, large inputs, and Windows NT's input file, `/O`, `/L C`, `/M`, `/T` and
      `/REC`
- [x] `SORT`: the collating table of the country chosen in `CONFIG.SYS`, once there is country data, instead of its
      own order (case ignored, accented Latin letters with their base letters)
- [x] `FC`: text comparisons with MS-DOS's resynchronisation and output (`/A`, `/C`, `/L`, `/LBn`, `/N`, `/T`, `/W`,
      `/nnnn`), binary ones (`/B`), wildcards and exit codes
- [x] `MEM`: reports DOS64 memory, TSRs and drivers (D045)
- [x] `MEM`: DR DOS 6's own switches (`/A`, `/B`, `/S`, `/M`, `/H`), checked against the DR DOS 6.0 User Guide
- [x] `MEM`: the switches Novell DOS 7, OpenDOS 7.01 and DR-DOS 7.03 added (`/I`, `/HELP`), from Matthias Paul's
      NWDOSTIP and Novell's Novell DOS 7 TIDs, DOSBook not being found as text
- [x] `MODE`: console lines and columns, serial and parallel ports, typematic rate (D046)
- [x] `MODE CON CP PREPARE/SELECT/REFRESH/ /STATUS`, after the country data and code page work
- [x] `KEYB` and the keyboard layouts (US, UK, DE, FR, ES, IT and the rest of the MS-DOS set)
- [x] Country data (`COUNTRY.SYS` equivalent) and `NLSFUNC`
- [x] `KEYB`: the FreeDOS layouts for the code pages that have published mappings (Arabic, Baltic, Maltese), with
      those code pages and their countries, and what `KEYBOARD.SYS` left out of the `.KEY` files: the keypad decimal
      key, strings, Ctrl and Alt planes, and shift planes on Caps Lock, Kana Lock or one Ctrl key (D051)
- [x] `KEYB`: the layouts of FreeDOS's own code pages (Armenian, Azeri, Georgian, Kazakh, Kyrgyz, Mongolian, Tajik,
      Turkmen, Uzbek, Vietnamese, the 30000 series and the rest that only CPIDOS's fonts define), once their Unicode
      tables are written from those fonts and the layouts' documentation, as no published mapping has them (D051)
- [x] Code pages: the 267 bytes of FreeDOS's code pages that are letters Unicode has no character for (777, 778,
      30003, 30005, 30016, 30029, 30030 and others, `APPROXIMATE` in `tools/nls/codepages.py`), undefined for now,
      which would need a byte to stand for a letter and its combining marks; the few whose character the font cannot
      tell (777 and 778's CBh, theta or capital theta, 778's C2h, reversed open e or open e, 30027's F4h and F6h,
      u with caron or breve, 30012's CFh, Cyrillic I or a dotted I); FreeDOS's versions of 852, 853, 856, 857 and
      869, whose fonts add the euro sign and a few symbols lib/nls's tables lack, and 1125, whose font has ÷ and ±
      at FAh and FBh; and the Azeri layout's Shift+I and Shift with the dotless i's key, swapped in 60258 (D051, D059)
- [x] `KEYB`: keys beyond F12 in layouts (the Japanese keyboard's Hiragana, Henkan and Muhenkan keys, with which Kana
      Lock is turned on and off), keys' release lines, and switching submappings with the `!120` commands (D055)
- [x] Code page 864 (Arabic) with country 785, and the double-byte code pages 932, 936, 949 and 950 with their DBCS
      tables for Japan, China, Korea and Taiwan (D051)
- [x] Console: double-byte code pages shown, with a 16x16 font whose license allows it and characters two cells
      wide, so that `CHCP 932`, `936`, `949` and `950` work; DBCS in short names and in the conversion of native
      programs' UTF-8 (D051, D056)
- [x] `KEYB JP`: the kana of the JP layout's Kana Lock planes in code page 932, once Kana Lock can be turned on (the
      Hiragana key and the layout's commands, in the task of keys beyond F12); the layout itself installs in 932 (D055)
- [x] `EDIT`: files in double-byte code pages, their pairs read, shown across two cells, and edited as one character
      (D056)
- [x] `CHKDSK`, `SCANDISK`, `FORMAT` and `SYS`: read `DBCS.SYS` and register its pairs, so that short names and labels
      of double-byte code pages read as their characters (D056)
- [x] Console: input methods for typing the characters of double-byte code pages (DOS/V's front-end processors), as
      today only pairs that programs or `KEYSTACK` put in the type-ahead buffer reach CON: `FEP`, with Japanese kanji
      conversion from SKK-JISYO, Korean Hangul and hanja, and Chinese pinyin and zhuyin from Unihan (D060)
- [x] Short names on FAT, exFAT and ISO9660 read and written in the active code page rather than 437, following `CHCP`
      (D052)
- [x] `COMMAND`: command lines and batch files read as UTF-8, or in the code page where a line is not UTF-8, so that
      names with accented letters written in a code page's bytes reach the system as the characters they are (D043,
      D052, D057)
- [x] Kernel: `CONFIG.SYS` lines read as UTF-8, or in the code page where a line is not UTF-8, as COMMAND reads its
      lines (D057), so that `DEVICE`, `INSTALL` and `SHELL` paths with accented letters saved in a code page name
      their files; the code page `COUNTRY=` chooses is only known after the other lines are read (D062)
- [x] Console: native programs' UTF-8 output shown in the active code page, and keyboard input given to them as UTF-8
- [x] `EDIT`: full-screen editor with the MS-DOS 6 menus, dialogs, mouse, several windows and long names; the
      text-mode user interface (menus, dialogs, mouse) is `lib/tui`, which other programs share
- [x] `EDIT`: large files, any line length, undo and redo, search and replace, code pages and UTF-8, DOS and Unix line
      endings
- [x] `EDIT`: syntax highlighting driven by definition files (`.SYN`) in `\DOS64\SYNTAX`, so users add languages
      without rebuilding: keywords, comments, strings, numbers and preprocessor lines, chosen by file extension or
      first line, with colours from the colour scheme
- [x] `EDIT`: definitions for batch files (`.BAT`, `.BTM`), `CONFIG.SYS`, `.INI`, C and C++, C#, Java, JavaScript,
      NASM, BASIC, REXX, Makefiles and CMake, Markdown and HTML
- [x] `EDIT`: the active code page for the screen, the keyboard and new files, instead of code page 437, so it follows
      `CHCP` and `MODE CON CP SELECT`
- [x] `DEBUG`: the x86 disassembler (`apps/debug`): general-purpose, system, x87, MMX, SSE and SSE2 instructions, with a
      few SSE3, SSSE3 and others, in 16-, 32- and 64-bit code, in DEBUG's style
- [x] `DEBUG`: the assembler for its `A` command, from the same tables
- [x] `DEBUG`: kernel support for debugging a program: loading it stopped, running and single-stepping it, breakpoints,
      its registers and memory, port I/O
- [x] `DEBUG`: the 64-bit native debugger, with MS-DOS DEBUG's commands
- [x] `DEBUG`: the rest of SSE3 to SSE4.2, and AVX and AVX2 (VEX), in the disassembler and the assembler, with AES,
      PCLMULQDQ, SHA, FMA, F16C, BMI1 and BMI2
- [x] `DEBUG`: the AVX2 gathers (VSIB addressing), in the disassembler and the assembler
- [x] `DEBUG`: the newest VEX instructions (GFNI, AVX-VNNI and its INT8 and INT16 forms, AVX-IFMA, AVX-NE-CONVERT,
      SHA512, SM3, SM4, CMPccXADD), in the disassembler and the assembler
- [x] `DEBUG`: AMD's FMA4, XOP, TBM and LWP, AVX-512 (EVEX) with AVX-512-FP16, AVX-512-BF16 and AVX10.2, and AMX,
      in the disassembler and the assembler (D064)
- [x] `DEBUG`: APX (REX2, and the EVEX forms of legacy and VEX instructions with R16 to R31), in the disassembler and
      the assembler (D065)
- [x] `SUBST`: SUBST drives in the kernel, seen by every program, refused by the disk utilities (D044)
- [x] `REPLACE`
- [x] `CHOICE`
- [x] `ATTRIB` (external version, for scripts that call it directly)

**Exit criteria:** a fresh LEMU disk is partitioned with `FDISK`, formatted with `FORMAT /S`, boots, and passes
`CHKDSK`. Every utility has a LEMU scenario.

## M11. More hardware

- [x] PS/2 mouse driver; mouse API with INT 33h semantics; text-mode cursor; mouse events in `lib/tui`'s DOS64
      backend (D066)
- [x] xHCI controller driver (D071)
- [x] EHCI controller driver (USB 2), handing full and low speed devices to its companion controllers, with split
      transactions through high speed hubs (D072)
- [x] OHCI controller driver (USB 1.1) (D073)
- [x] UHCI controller driver (USB 1.1), the companion of Intel chipsets' EHCI controllers (D075)
- [x] USB enumeration, hubs (D071)
- [x] USB HID keyboard (D071)
- [x] USB HID mouse and tablet (D066)
- [x] USB mass storage (Bulk-Only Transport) feeding the block layer (D074)
- [x] USB floppy drives: the UFI command set over Control/Bulk/Interrupt and Bulk-Only transports, with media change
- [x] Floppy disk controller driver (82077AA-compatible, ISA DMA): detection through CMOS register 10h and probing the
      controller at 3F0h, then reading, writing, formatting tracks and media change for 360 KiB to 2.88 MiB drives
- [x] Floppy controller detection through the ACPI `PNP0700` device and its `_FDE` and `_FDI` methods, once AML can be
      evaluated
- [x] `FORMAT`: low-level formatting of floppies through the floppy controller driver (track formatting), with
      `/F:size`, `/T`, `/N`, `/1`, `/4`, `/8` and `/U`, and verifying the tracks it formats (D069)
- [x] `FORMAT`: low-level formatting of USB floppies: the UFI driver implements the floppy IOCTLs (D069) with READ
      FORMAT CAPACITIES, FORMAT UNIT and VERIFY
- [x] NVMe driver (D067)
- [x] Serial port driver with interrupts and buffering for `COMn` (D068)
- [x] Test on real hardware with no PS/2 emulation, and record the results in TESTING.md
- [x] xHCI: SuperSpeedPlus devices answer their device descriptor request (the first real machine's xHCI port 1)
- [x] USB HID: a control request a device never answers (2109:8888 on the first real machine) does not hold up start-up
- [x] Drive letters only for GPT partitions DOS64 can read, not for other systems' (D: and E: on the first real machine)
- [x] Floppy: no CMOS probe when ACPI describes the machine and lists no floppy controller (`PNP0700`)
- [x] `EJECT`: removes a disk safely before it is unplugged, such as a USB flash drive: its volumes are written out
      and dismounted, it is stopped, and its letters go until it is plugged in again (`DOS64_IOCTL_REMOVE_DISK`, D095)

**Exit criteria:** with LEMU set up for USB keyboard, USB mouse and NVMe and no PS/2, the system boots from NVMe and is
fully usable.

## M12. VDM: DOSBox Staging integration

- [x] Add DOSBox Staging as `third_party/dosbox-staging`; document the pinned revision
- [x] SDK: `<sys/types.h>` installs every type header it includes (LLVM libc leaves out three pthread types)
- [x] SDK: cooperative threads inside a program, a pthread subset (threads, mutexes, condition variables, once, keys,
      sleeping and yielding), and libc++ built with threads on it
- [x] SDK: libc++ `<filesystem>` and `<fstream>`, with the POSIX functions they need
- [x] SDK: the other POSIX functions DOSBox uses (`setenv`, `glob`, `dlopen` that fails, `mprotect`, clearing the
      instruction cache)
- [x] The libraries DOSBox needs, built with the SDK: iir1 and speexdsp (D085)
- [x] VDM build: DOSBox Staging's core compiled with the SDK by a CMake project in `dosbox/`, without the features
      D085 leaves out
- [x] SDK: double `sinh`, `cosh` and `tanh`, which LLVM libc does not have yet (DOSBox's core calls them)
- [x] VDM: the 26 SDL functions DOSBox's core calls outside its GUI (memory, mutexes, the audio device, file reading
      for its decoders, the CPU count, errors, opening URLs), given over DOS64 with SDL2's headers declaring them (D087)
- [x] VDM: a frontend of DOS64's own in place of DOSBox's SDL GUI, mapper and renderers (`GFX_*`, `RENDER_*`,
      `MAPPER_*`, the title bar, the clipboard, `main`), with stubs for the modules left out (capture, networking, the
      IBM Music Feature Card, ManyMouse, SHOWPIC, the Opus decoder), enough to link `VDM.EXE` and start it headless
- [x] VDM resources in `C:\DOS64\VDM`: DOSBox's Unicode mappings, code pages and other files it loads at start-up
- [x] Video backend, text modes: the console's screen shared with the program, with no mode change or clearing (D086)
- [x] Video backend, graphics modes: rendered to the framebuffer, with scaling and aspect correction, and the console
      drawn again afterwards (D090)
- [x] Keyboard and mouse backends: raw key events (D089) and the console's mouse
- [x] Timer and pacing backend: DOSBox paces itself on the C++ clocks, which now count microseconds
- [x] Null audio backend (a real one comes in M16): DOSBox's nosound mixer, set in VDM.INI
- [x] DOS64 drive class: every drive letter mapped to the native file API, with DOS64's own short names (D091)
- [x] Long names in the VDM through INT 21h AX=71xxh (D092)
- [x] Pass through the environment, current directory, command line and return code
- [x] `EXEC` starts `\DOS64\VDM\VDM.EXE` for 16-bit programs, so they run without user interaction
- [x] No blank line before a program's output: DOSBox's autoexec, which starts the program, echoes none of the
      VDM's commands
- [x] `\DOS64\VDM\VDM.INI` configuration and per-program overrides
- [x] Hide DOSBox's banner, messages and log: the log goes to the kernel log, and its configuration stays in
      `C:\DOS64\VDM\VDM.INI`
- [x] Keep DOSBox's own commands (`MOUNT`, `CONFIG` and the rest of its Z: drive) out of DOS programs' reach
- [x] National language support for DOS programs: INT 21h AH=38h, AH=65h and AX=66xxh, and KEYB's INT 2Fh AD80h
      functions, from the kernel's country, code page and keyboard layout (`DOS64_SYS_NLS_*`, `DOS64_SYS_KEYB_*`)
      (D093)
- [x] `DEBUG`: 16-bit mode, loading and running 16-bit programs through the VDM CPU core (moved from M10, which it
      depends on this milestone for): DEBUG hands 16-bit and DPMI programs, and `DEBUG /16`, to FreeDOS DEBUG in the
      VDM (D096)
- [x] Demos of the VDM in `C:\DEMOS`: Turbo C 2.01 and the Wolfenstein 3D shareware episode, unmodified and with
      their own license texts
- [x] LEMU scenarios for the demos: Turbo C builds and runs a program, and Wolfenstein 3D starts a game and plays
- [x] More demos in `C:\DEMOS`, from their original releases, unmodified and with their own terms (D368): the
      benchmarks SYSTEM SPEED TEST 4.78, Superscape 3D Benchmark VGA 1.0c and Landmark System Speed Test 6.00, and
      the shareware episodes of DOOM 1.9 and Quake 1.06
- [x] Future Crew's demo Second Reality (1993) in `C:\DEMOS\2NDREAL`, from its original release, unmodified, with its
      own settings for a 486's speed, playing its music on the Sound Blaster (D391)
- [x] LEMU scenarios with games the tester supplies, never put in the repository or on DOS64's images (TESTING.md):
      The Secret of Monkey Island and Dune II, which misbehave unless the environment is much to their liking

**Exit criteria:** from the shell, typing the name of a 16-bit program (for example a FreeDOS utility or a test
`.COM`) runs it and returns to the prompt with its return code in `%?`. A text-mode program's output appears in the
console's text where the cursor was, with no mode change or clearing, as a native program's does; a graphics program
runs full screen.

## M13. Native DPMI

- [x] Map VDM guest memory at linear address 0 (D098)
- [x] LDT management and compatibility-mode code and data segments (32-bit and 16-bit) (D099)
- [x] Mode switch from the VDM into the native host at the INT 2Fh AX=1687h entry point (D099)
- [x] DPMI 0.9 functions: descriptors, DOS memory, interrupts and exceptions, translation services
- [x] Real-mode interrupt and far call reflection into the VDM CPU core; real-mode callbacks
- [x] Hardware interrupt and exception delivery to the client
- [x] DPMI 1.0 functions the host can give fully: multiple descriptors, extended exception handlers and frame,
      capabilities, linear memory blocks and page attributes, coprocessor status (D100)
- [x] DPMI 1.0 shared memory (0D00h to 0D03h) and resident service providers (0C00h, 0C01h)
- [x] Nested DPMI clients: a DPMI program that runs another, as DJGPP's make runs gcc, each with its own state while
      the other waits (D102)
- [x] Video memory for native DPMI clients: the VGA's A0000h to BFFFFh and the linear framebuffer, through the
      emulated CPU, which carries out each instruction that touches them (D101)
- [x] INT 31h AX=0800h above the first megabyte: the VESA linear framebuffer, at its physical address, through the
      emulated CPU (D101); 0508h and 0509h, which DPMI 1.0 makes optional, stay unsupported, as 0401h says
- [x] Report DPMI 1.0 in INT 2Fh AX=1687h and INT 31h AX=0400h once every DPMI 1.0 function is there (D107)
- [x] XMS and VCPI services for extenders that need them: DOSBox's, XMS memory mapped for native clients (D103)
- [x] Compatibility list in `VDM.INI` for programs that must run fully emulated: `[dpmi] host = off`, in `VDM.INI`
      or a program's own `NAME.INI` or `NAME.VDM`
- [x] `HIMEM`, `EMM386` and `DPMS` as front ends that configure the VDM and the DPMI host (D108)
- [x] `MEM`: the VDM's conventional, upper, HMA, XMS and EMS memory, as MS-DOS's rows of the summary and in
      `/CLASSIFY` and `/DEBUG`, through new system information syscalls (D045, D110)
- [x] Test matrix: DOS/4GW, PMODE/W, DOS32A, CWSDPMI/DJGPP, CauseWay and FASM programs, natively
      (tests/lemu/m13-dpmi, results in docs/TESTING.md)
- [x] A Borland PowerPack (RTM32) program in the test matrix: tested with a program built locally with Borland C++
      4.52's PowerPack, with BCC32 and TLINK32 running on DOS64 themselves; it is not kept in the repository, as
      Borland's compiler and run-time are not freely distributable (tests/lemu/m13-dpmi)
- [x] The "MS-DOS" vendor API (INT 2Fh AX=168Ah) and its DOS call translation for 32-bit clients, as Windows and
      HDPMI give them: INT 21h with buffers above the first megabyte, selectors for the PSP and DOS memory blocks.
      HX programs, such as JWasm's JWASMD.EXE, need them (D112)

**Exit criteria:** the test matrix programs run natively in LEMU and their results are listed in TESTING.md.

## M14. Self-hosted SDK

The SDK first loses POSIX (D111): these tasks come before LLVM's port.

- [x] `libdos64`: DOS-style functions for what programs took from POSIX: case-insensitive comparison
      (`dos64_stricmp`, `dos64_strnicmp`), wildcard matching with DOS's rules (`dos64_match_name`, the kernel's own
      through `DOS64_SYS_MATCH_NAME`), path splitting and joining (`dos64_split_path`, `dos64_make_path`); memory with
      execute rights was there (`DOS64_MEMORY_EXECUTE`). Loading DLLs at run time is not added: the shim's `dlopen`
      always failed, so ports leave out the code that uses it
- [x] DOS64's programs and `lib/` on `libdos64` and ISO C only: no `unistd.h`, `fcntl.h` or `strings.h`
- [x] The fibers of D084 as C11's `<threads.h>`; libc++ and libc++abi built on libc++'s C11 threading support
      (D113)
- [x] libc++'s `<filesystem>`, random device and clocks on DOS64's API, beside its POSIX and Windows implementations
- [x] libc++'s other POSIX calls on DOS64's API or ISO C: fstream's `fileno`, `fseeko` and `ftello` (D114), `<print>`'s
      `isatty`, `system_error`'s `strerror_r`, and the locales' `newlocale`, `freelocale` and `asprintf`
- [x] DOSBox Staging on DOS64's API: patches with DOS64 implementations of its POSIX code (`fs_utils`, `cross`,
      the dynamic core's memory, `dynlib`, the network definitions, CD images)
- [x] LLVM libc with ISO C's entry points and headers only: `unistd`, `fcntl`, `dirent`, `sys/*`, `pthread`, `sched`,
      `search`, `strings` and POSIX's additions to `stdio`, `stdlib`, `time` and `signal` taken out
- [x] `libdos64`'s POSIX shim removed (`glob`, `fnmatch`, `libgen`, `mmap`, `dlopen`, `alloca.h`, `arpa/inet.h`)
      with its tests
- [x] Build LLVM (clang, lld, llvm-ar, llvm-objcopy and friends) with the cross SDK, into `<build>/sdk/dev`
- [x] Port LLVM's operating system layer (`llvm/lib/Support`: files, processes, programs, memory, signals, time) to
      DOS64's native API, as a `DOS64` implementation beside its `Unix` and `Windows` ones, with no threads (D109,
      D115). Add DOS64-style syscalls and `libdos64` functions where one is missing, rather than POSIX ones
- [x] Port a `make`: GNU make 4.4.1 on DOS64's API, running commands one at a time with COMMAND.COM as its shell
      (D117)
- [x] Add NASM as `third_party/nasm` and build it with the SDK as `NASM.EXE` (and `NDISASM.EXE`) (D118)
- [x] Install the SDK into `\DEV\` on the system image, with a `DEVVARS.BAT` (D116)
- [x] Port ninja: commands run one at a time, as Windows runs them (D119)
- [x] libuv on DOS64's API (its loop, processes, files and timers), which CMake needs (D120)
- [x] DOS64's own triple, `x86_64-pc-dos64`, in LLVM and clang, with clang and lld built for the host to compile
      the SDK, its runtimes and programs, and the self-hosted clang (D123)
- [x] The loader, the kernel and its drivers built by DOS64's clang for `x86_64-pc-dos64`, instead of the system's
      clang for `x86_64-unknown-windows-gnu`, with one host toolchain made before the build is configured (D124)
- [x] Port CMake (the `cmake` program) with its bundled libraries but libarchive, without its network features (curl
      and nghttp2): DOS64's calls and DOS paths, installed in `\DEV` with its modules (D125)
- [x] CMake configures and generates on DOS64 for ninja: the DOS64 platform module among its modules, clang found and
      identified for `x86_64-pc-dos64`, its ABI detected, commands through COMMAND.COM (D125)
- [x] CMake's makefile generator on DOS64, for GNU make with COMMAND.COM as its shell (D125)
- [x] CTest on DOS64: tests run through libuv, without signals, and without the network for submitting; a test runs
      to its end, past its time limit (D125)
- [x] Port libarchive to DOS64's API, for CMake's `tar` and archive commands and for CPack, installed in `\DEV`
      (D127)
- [x] CMake on DOS64 builds C++, with clang in C++ mode as its compiler and no settings (D549)

**Exit criteria:** inside LEMU, `clang` and `lld-link` build HELLO.EXE from source, and it runs. NASM assembles a
sample that links into a working program.

## M15. Networking

- [x] NIC driver interface and `NET.CFG`-style configuration. The interface follows Linux's as closely as DOS64
      allows (`net_device`, `net_device_ops`, `sk_buff`, NAPI-style polling, `pci_driver` probing, DMA mapping and
      interrupt helpers), so that drivers port from Linux with few changes. Only drivers whose license fits
      GPL-3.0-or-later can be ported: dual BSD/GPL or GPL-2.0-or-later ones, not GPL-2.0-only ones (D128)
- [x] virtio-net driver
- [x] Intel e1000 and e1000e drivers
- [x] Realtek RTL8139 driver
- [x] QEMU's other models of these cards, which the drivers above already take: `e1000-82544gc`, `e1000-82545em`,
      `virtio-net-pci-transitional` and `virtio-net-pci-non-transitional`
- [x] NE2000 driver, `NE2000.SYS`: QEMU's `ne2k_pci` (the RTL8029) and `ne2k_isa`, whose ports and IRQ the driver's
      command line gives (`/IO:300 /IRQ:9`)
- [x] AMD PCnet driver, `PCNET.SYS`: QEMU's `pcnet` (the Am79C970A PCnet-PCI II) and the PCnet family
- [x] Intel 8255x driver, `EEPRO100.SYS`: QEMU's eleven models, `i82550` to `i82801`, and the EtherExpress PRO/100
      family
- [x] DEC 21x4x driver, `TULIP.SYS`: QEMU's `tulip` (the 21143), LEMU's `tulip-21041`, and the Tulip family
- [x] VMware vmxnet3 driver, `VMXNET3.SYS`: QEMU's `vmxnet3`
- [x] Intel 82576 driver, `IGB.SYS`: QEMU's `igb`, and the 82575, 82576, 82580, I350 and I210/I211
- [x] Rocker switch driver, `ROCKER.SYS`: QEMU's `rocker`, each front port an interface. DHCP and PING work through a
      port in LEMU, whose rocker no longer gives the CPU each frame a byte early with its last byte lost, as QEMU 11.0
      and 11.1 do
- [x] USB network devices, `USBNET.SYS`: RNDIS, QEMU's `usb-net`, on a new USB interface for loadable drivers
      (D138); it stays loaded with no device and takes devices as they are plugged in
- [x] CDC-ECM USB network devices in `USBNET.SYS`, the data interface's alternate setting chosen by the driver
- [x] iPhone USB tethering in `USBNET.SYS`: Apple's USB Ethernet interface, written from what Linux's ipheth driver
      shows of the protocol (D138)
- [x] iPhone USB tethering in a module of its own, `IPHETH.SYS`, built from USBNET's common part (D139)
- [x] ASIX USB Ethernet driver, `ASIX.SYS`, written without a test: the AX88172, AX88172A, AX88178 and
      AX88772/A/B/C, from Linux's asix driver (GPL-2.0-or-later; OpenBSD's axe(4) has an advertising clause) (D139)
- [x] ASIX AX88179 and AX88178A driver, `AX88179.SYS`, ported from OpenBSD's axen(4) (ISC) without a test (D139)
- [x] Realtek USB Ethernet driver, `RTL8152.SYS`, ported from OpenBSD's ure(4) (BSD-2-Clause) without a test: the
      RTL8152, RTL8153, RTL8153B, RTL8153D, RTL8156 and RTL8156B; not the RTL8157 and RTL8159, whose PHY needs firmware
- [x] Test iPhone USB tethering on real hardware: DHCP from Personal Hotspot, PING and DNS through it, once M24
      pairs DOS64 with the iPhone; done with an iPhone 16 Pro Max on iOS 26.3.1 through `IPHETH.SYS` (D288)
- [x] CDC-NCM USB network devices in `USBNET.SYS`: NCM's transfer blocks (NTH16 and NDP16) around the frames
- [x] LEMU's e1000 82543GC (`e1000-82543gc`), which E1000.SYS already takes (LEMU, unlike QEMU, has these cards)
- [x] VIA Rhine driver, `RHINE.SYS`: LEMU's `via-rhine` (the VT6102 Rhine-II), and the Rhine and Rhine-III
- [x] 3Com EtherLink XL driver, `3C905.SYS`: LEMU's `3c905c` (the 3C905C/3C920)
- [x] Broadcom Tigon3 driver, `TG3.SYS`: LEMU's `bcm5701` and `bcm5704`
- [x] Western Digital WD8003E driver, `WD8003.SYS`: LEMU's `wd8003` on ISA, a DP8390 with shared memory; its port,
      IRQ and memory from the command line
- [x] TCP/IP on several cards: NET.CFG's TCP/IP section binds one card (BIND names a driver, else the first card), so
      a second card is up but has no address; let each card have its own address or DHCP, and BIND tell apart two
      cards of one driver (`BIND NE2000 #2`, as Novell's NET.CFG does)
- [x] Find out whether DOS64 boots where virtio-mmio and Xen's netfront are: on QEMU's `microvm` with edk2's
      `MICROVM.4m.fd` and `pcie=on`, DOS64 boots from an AHCI disk but finds no PCI device, as `microvm` has no MCFG
      (its ECAM, at 0xE0000000, is the DSDT's PCIe host bridge's `_CBA`), and no PS/2 keyboard; its virtio-mmio devices
      are the DSDT's `LNRO0005`. Under QEMU's Xen emulation (`-accel kvm,xen-version=0x4000a,kernel-irqchip=split`,
      q35 and OVMF) DOS64 boots, with the Xen platform device and `xen-net-device`, so no Xen host is needed
- [x] PCI without MCFG: the ECAM of each PCIe host bridge in the DSDT (`PNP0A08`'s `_CBA`), so that `microvm`'s
      AHCI disk and xHCI (a USB keyboard) work
- [x] virtio-mmio in `VIRTIO.SYS`: the DSDT's `LNRO0005` devices (their registers and interrupt from `_CRS`), versions
      1 (legacy) and 2, for `microvm`'s `virtio-net-device`
- [x] Xen's netfront, `XENNET.SYS`: the hypercall page, shared info and event channels, grant tables, XenStore and
      XenBus's handshake, and netfront's rings; tested under QEMU's Xen emulation
- [x] Realtek RTL8168 driver, `RTL8168.SYS`, written without a test: QEMU does not emulate the card and no real one is
      available (D134)
- [x] Realtek RTL8125 (2.5 Gbit/s, PCI `10ec:8125`) driver, `RTL8125.SYS`, ported from OpenBSD's rge(4) (D134)
- [x] Test `RTL8125.SYS` on a real RTL8125: an RTL8125B with linux-firmware's rtl8125b-2 (0.0.2), MSI-X, a 1000
      Mbit/s link, DHCP, and a 64 MiB copy to an SMB share that kept its MD5
- [x] `net/core`: Ethernet, ARP and IPv4 with unit tests
- [x] ICMP and `PING`
- [x] UDP; DHCP client; DNS resolver
- [x] TCP
- [x] Socket syscalls (group `0x0C`) and the SDK headers (D130)
- [x] `IPCONFIG`
- [x] Packet channels: raw Ethernet frames under an address of their own, for the VDM, with promiscuous cards
      (D132)
- [x] Packet driver interface inside the VDM: a packet driver of its own on INT 60h, and DOSBox's NE2000 on a
      packet channel (D133)
- [x] SMB2 and SMB3 client: negotiate, session setup with NTLMv2, tree connect (D131)
- [x] SMB redirector: shares as drive letters with long names; reading and writing (D131)
- [x] 8.3 aliases for network drives' long names when the server gives none, as Samba does not, for programs that
      only know short names
- [x] SMB1 client (optional, for old servers)
- [x] `NET` command: USE, LOGON, LOGOFF, TIME, START, STOP, CONFIG, HELP
- [x] `NET VIEW` and `NET PASSWORD`, through DCE/RPC over SMB2 named pipes: SRVSVC's share listing, and SAMR's
      password change
- [x] mbedTLS in the SDK: the library (Apache-2.0) as a third-party submodule, built for DOS64 programs with its
      entropy from the CPU's RDSEED and RDRAND, and a small TLS client interface over DOS64's sockets for programs,
      `<dos64/tls.h>`; M24's iPhone pairing uses it too (D146)
- [x] The SMB client as a loadable driver outside the kernel (`SMB.SYS`), as the NIC drivers are (D128): the client and
      the redirector move out of the kernel, which offers loadable drivers what a network redirector needs (drive
      letters it serves, the file operations through it, sockets in the kernel); it is loaded by `DEVICE=` or `DEVLOAD`,
      never by `NET`, which says that SMB.SYS must be loaded and does nothing without it; the kernel carries no SMB
      code
- [x] mbedTLS's cryptography built without SIMD, for loadable drivers to link: the SMB driver's signing
- [x] SMB signing, on mbedTLS's SHA-256 and AES: SMB1's MD5 signatures with their sequence numbers, SMB 2.0.2 and
      2.1's HMAC-SHA256, and SMB 3.0 and 3.0.2's AES-128-CMAC with the SP800-108 signing key, from the NTLM session
      key; requests signed when the server requires it, responses checked, and servers that require signing (Windows
      11 24H2 and Server 2025 by default, domain controllers) no longer refused
- [x] SMB 3 encryption: AES-128-CCM in transform headers for SMB 3.0 and 3.0.2 sessions and shares that the server
      wants encrypted, with keys derived from the NTLM session key (D149)
- [x] SMB 3.1.1: its negotiate contexts, SHA-512 pre-authentication integrity, the keys derived from it, AES-128-GCM
      encryption, and TREE_CONNECT signed (D150)
- [x] Root certificates: Mozilla's CA list, as curl publishes it (MPL-2.0), in `C:\DOS64\CERTS\CACERT.PEM`, with its
      licence and where it came from, and certificate checking against it by default
- [x] Accepted certificates of unknown trust: a store in `\DOS64\CERTS` of the certificates the user accepted
      although no root certificate vouches for them (self-signed, a private CA's, expired), each by its SHA-256
      fingerprint and the host and port it was accepted for; `<dos64/tls.h>` accepts a certificate that fails its
      check but matches a saved acceptance for that host, refuses one that does not, saying that the host's
      certificate changed, and lets programs show a refused certificate (subject, issuer, validity, fingerprint, why)
      and save its acceptance, so that each can ask the user to accept it once, always, or not; a company's or a
      private CA is imported by copying its certificate, as a `.PEM` file, into `\DOS64\CERTS`
- [x] `TELNET`: a TELNET client whose screen is a terminal emulator, xterm's sequences in the 16 colours, with
      TERMINAL-TYPE and NAWS, the host's characters shown in the code page, and a Ctrl+] prompt (D153)
- [x] `FTP`: FTP with FTPS, explicit (`AUTH TLS`) and implicit, through mbedTLS (D155)
- [x] TSR hooks that use files: the kernel does not run the idle and timer hooks in waits inside a disk's or a network
      drive's operation, as DOS's InDOS flag told TSRs, so that a hook's file operations never meet a half done one
      (D156)
- [x] `SERVER.EXE`, the SMB server, a TSR serving from the timer and idle hooks: TCP port 445; SMB 2.0.2 to 3.1.1
      with signing; NTLMv2 logon to the accounts of `\DOS64\SERVER.INI` (NT hashes, never passwords); the shares it
      names, and IPC$; opening, reading, writing, listing, renaming and deleting files and directories with their
      long names, times and attributes. The SMB code SMB.SYS shares with it (hashes, NTLM) moves to `lib/smb` (D157)
- [x] `SERVER.EXE`: SMB 3 encryption (AES-128-CCM and -GCM), for clients that ask and shares that require it (D158)
- [x] `SERVER.EXE`: its shares listed over IPC$ (SRVSVC's NetrShareEnum), for `NET VIEW` and `smbclient -L` (D159)
- [x] Unloading a TSR: a resident program asks the kernel to end it, which frees it at a safe point with its hooks,
      services, sockets, files and memory, as `NET STOP SERVER` needs (D160)
- [x] `NET START SERVER` and `NET STOP SERVER`: load `SERVER.EXE` resident and unload it
- [x] `NET SHARE`: list the shares, add one (`NET SHARE name=path [/REMARK:text]`) and remove one (`/DELETE`), at the
      running server and in `SERVER.INI` (D161)
- [x] `NET USER`: the server's accounts, added, changed and removed in `SERVER.INI` (D162)
- [x] TCP for fast links (D307): 256 KiB each way with the window scale, delayed ACKs, data that comes after a gap
      kept and told with SACK, no pieces of segments; and 256 KiB of unread datagrams in a UDP socket
- [x] IPv4 fragments (D315): datagrams that come in pieces put together again, 4 at a time for 30 seconds, and
      datagrams larger than the MTU sent in pieces, so that UDP sends and takes datagrams of up to 65,507 bytes and
      large pings are answered; the interface's queue of 256 frames for what answers a frame being received
- [x] PING `-l` beyond 1472 bytes, now that the stack fragments: the echo call's limit in `<dos64/syscalls.h>`, the
      kernel's buffer, PING's switch and its help (D353)
- [x] TCP's sender reads the peer's SACK blocks, and sends again only what they leave out (RFC 6675), with NewReno's
      partial acknowledgements (RFC 6582) for a peer without them (D354)
- [x] IPv4 loopback: 127.0.0.0/8 and the cards' own addresses reach the computer itself, with no card needed, and
      `localhost` names it (D582)
- [x] IPv4 multicast: sockets join and leave groups (IGMPv2), send to them with a time to live of their own, and
      receive what is sent to them, this computer's own too unless asked not to (D583)

**Exit criteria:** in LEMU with user networking and a host Samba share, `NET USE X: \\HOST\SHARE` maps the share, and
`COPY` and `DIR` work on it with long names.

## M16. Audio

- [x] Audio driver interface and syscalls (group `0x0D`, from `0x0D40`) (D163)
- [x] Intel HDA driver: playing, from the first codec's DAC to its output pins (D164)
- [x] Intel HDA: recording, from the microphone or line input through an ADC (D164)
- [x] Intel HDA on real hardware, heard: a Realtek codec's line out and headphones, and a graphics card's HDMI or
      DisplayPort display (D360). Done on an ASUS B550M with a Ryzen 7 5700G and an RTX 5070, through VFIO: the
      ALCS1200A's streams ran without underruns, its line out's own jack recorded the tone played, its microphone input
      recorded; the RTX 5070 played on its HDMI monitor's pin, heard on the monitor's speakers. The ALCS1200A's jacks
      have nothing to hear them with: its line out's own recording of the tone stands for it, as the user decided
- [x] AC97 driver: playing and recording from line in (D165)
- [x] VDM audio backend: Sound Blaster, OPL, GUS and PC speaker playing through DOS64 (D171)
- [x] PC speaker for `BEEP` and the console's bell (D167)
- [x] Default output and input devices, and a system volume over every device (D169)
- [x] Audio control program, `MIXER`, a text-mode program with tabs and sliders: a mixer with each card's volumes and
      the system volume, the output and input device, a test that plays a tone on each output and records from each
      input, and `MIXER.INI`, which `MIXER /LOAD` sets at start-up (D170)
- [x] `MIXER`: a tab with the settings of the VDM's emulated sound cards (Sound Blaster, OPL, GUS, MIDI), once the
      VDM plays through DOS64 (D173)
- [x] VDM: MIDI through FluidSynth with the GeneralUser GS SoundFont, whose licence lets DOS64 distribute it, and
      Roland MT-32 emulation (mt32emu), with the user's ROMs in `\DOS64\VDM\mt32-roms`, as README.md says (D172)
- [x] System calls that list the machine's hardware (group 0x0B, beside MEM's): the PCI functions with their IDs,
      class and whether a driver has them, the USB devices with their IDs and interfaces' classes, and the ACPI
      namespace's devices with their _HID and _CIDs; and the SDK's wrappers (D174)
- [x] Loadable drivers declare the hardware they drive in a section of their `.SYS` that a program reads without
      loading them: PCI IDs and classes, USB IDs and classes, ACPI IDs; the Linux layer's `MODULE_DEVICE_TABLE` makes
      it from the drivers' own tables, and the native drivers (HDA, AC97) say theirs (D175)
- [x] `INSTALLHW`: a text-mode program that finds the machine's hardware, matches it to the drivers in `\DOS64` that
      fit it, such as the sound and network ones, and adds their `DEVICE=` lines to `CONFIG.SYS`, asking before each
      on a list the user checks, and takes out those whose hardware is gone (D176)

**Exit criteria:** a 16-bit Sound Blaster test program plays sound in LEMU, and LEMU's sound tool detects it.

## M17. Remaining MS-DOS, PC-DOS and DR-DOS programs

These programs are excluded on purpose:

- DoubleSpace, DriveSpace, Stacker and SuperStor.
- MS-DOS `MEMMAKER` (not applicable to DOS64) and `DOSSHELL` (`MAXVIEW`, after DR-DOS's ViewMAX, is the graphical
  shell instead).
- MS-DOS `QBASIC` itself: Claunia's Rapid BASIC replaces it, and `QBASIC.COM` runs `RBASIC.EXE` (M26, D318). `EDIT`
  stays the editor, and the original runs in the VDM for those who have it.
- PC-DOS `E`, and `RAMBOOST`, `QCONFIG` and the PCMCIA programs (not applicable to DOS64).
- DR-DOS `TASKMGR`, `DISKOPT` (a clone of `DEFRAG`), `NWCACHE` (clashes with `SMARTDRV`, which is implemented) and
  `DOSBOOK` (DR-DOS's `HELP`, which is implemented). Programs are not installed under second names.
- DR-DOS 6's second names of what DOS64 has: `DELWATCH` and `DELPURGE` (`UNDELETE`'s delete protection),
  `DISKMAP` (`MIRROR`), `SUPERPCK` and `PCKWIN.SYS` (`SMARTDRV`), `EDITOR` (`EDIT`), `TASKMAX` (`TASKMGR`), and
  COMMAND.COM's `DELQ`, `ERAQ`, `RENDIR` and `HILOAD` (`DEL /P`, `ERASE /P`, `REN` and `LH`), `SID` (`DEBUG`),
  `XDEL` (`DELTREE`, which takes the features it lacks), `XDIR` (`DIR`, likewise) and `MEMMAX` (`EMM386`'s upper
  memory switch, and `LOADFIX`, which DOS64 does not need).
- ViewMAX's TaskMAX commands, as TaskMAX is left out.
- DR-DOS 6's `SCRIPT`, which translated text files for PostScript printers, not wanted, and `CURSOR`, the cursor's
  flash rate on LCD screens, not applicable.
- DR-DOS 6's `UNINSTAL` (removes DR-DOS from a disk), `DEVSWAP.COM` (SuperStor's drive letters) and `EEMS.SYS`
  (EEMS memory boards).
- MS-DOS `MSAV` and `VSAFE`: ClamAV is bundled as the virus scanner instead (decision D022).

Mark each entry as **full** (does the real job on DOS64) or **stub** (accepts the command line and explains why the
hardware or feature does not apply).

### MS-DOS

- [x] `ASSIGN`: one drive letter's requests go to another drive, kept by the kernel as SUBST drives are (D177)
- [x] `JOIN`: a drive appears as a directory of another drive, its own letter out of use (D178)
- [x] `APPEND`: the directories where programs find data files that are not where they open them (D179)
- [x] `BACKUP` and `RESTORE`'s files: MS-DOS 3.3 to 5's CONTROL.nnn and BACKUP.nnn read, and a DOS64 variant of them,
      known by its header, written with long names and files over 4 GiB; with unit tests (D180)
- [x] `BACKUP`: files of a drive or directory, with /S, /M, /A, /D, /T and /L, to a drive (a removable disk's root,
      a fixed disk's \BACKUP) or to a directory (D181)
- [x] `RESTORE`: MS-DOS's and DOS64's backups, with /S, /P, /B, /A, /E, /L, /M, /N and /D (D182)
- [x] `BACKUP` and `RESTORE` across several diskettes, a file split between them, with MS-DOS's prompts (D183)
- [x] `DISKCOPY`, `DISKCOMP`, with DR-DOS disk images: copying a disk to an image file, an image to a disk and an
      image to an image, and comparing images with disks or images. The format is the raw sectors followed by a footer
      with the `DiskImage 2.01 (C) 1990,1991 Digital Research Inc` signature and two copies of a BPB-like record
      (Aaru's `DriDiskCopy` plugin documents it) (D184)
- [x] `EDLIN` (D186) and `EXE2BIN` (D187), from FreeDOS's; `EXPAND`, which only unpacked MS-DOS's own installation
      files, is left out
- [x] Disk cache sized at start from the computer's memory, with hash buckets enough for it (D188)
- [x] Disk cache settings for programs: its size, the write-behind delay, the write at the end of each program, each
      disk's caching (none, read, read and write; removable disks read only by default), committing and emptying it
      (D189)
- [x] `SMARTDRV`: MS-DOS 6.22's syntax and status table, on the kernel's cache settings (D190)
- `FASTOPEN` is left out, as the kernel caches every drive from the start, its directories included, and `SHARE`, as
  sharing files with other computers is `NET SHARE`'s
- [x] `RAMDRIVE.SYS`: RAM disks as a loadable driver, with MS-DOS's size, sector size and directory entries, in
      place of the kernel's unused built-in one (D191)
- `GRAFTABL`, `GRAPHICS`, `DISPLAY.SYS` and `DRIVER.SYS` are left out: the VDM loads the code page's fonts, INT 1Fh's
  included, CHCP switches the console's without DISPLAY.SYS (D048), DOS64 has no Print Screen to print graphics with,
  and every floppy drive, USB ones included, already has its drive letters
- [x] `ANSI.SYS`: a driver that makes the console carry out ANSI escape sequences, which it drops without it, and
      that programs find with `DOS64_SYS_CONSOLE_ANSI` (D126)
- [x] `/?` after any command shows its usage, as MS-DOS's did, without running `HELP`: COMMAND.COM's internal
      commands, which ran `HELP` for it (D035, revised), and every program that did not show it yet (D192)
- [x] `HELP` (hypertext help for every command, COMMAND.COM's internal ones included, every program, driver and
      CONFIG.SYS directive, the loader's settings and the shell's language; the build fails without a topic: D193)
- `INTERLNK` and `INTERSVR` are left out: DR-DOS's `FILELINK` links two computers by cable instead
- [x] `SETVER`: the DOS version the VDM tells particular programs, MS-DOS's table looked up as each program loads
      (D194)
- `LOADFIX` is left out, as it has nothing to do on DOS64
- [x] A file's extents: an IOCTL that gives where a file's sectors are on its volume, on FAT and exFAT (D195)
- [x] The unformat image: `MIRROR.FIL`, the old contents of the sectors a format writes, and `MIRORSAV.FIL`, which
      finds it after a format; in a library MIRROR, FORMAT and UNFORMAT share, unit tested (D196)
- [x] `MIRROR`: saves the image of FAT and exFAT drives (`/1`), and the partition tables (`/PARTN`)
- [x] `FORMAT`: a safe format by default on a formatted volume, as MS-DOS 5 and 6's: the image saved and the data
      area kept, so that UNFORMAT can undo it; `/U` formats unconditionally
- [x] `UNFORMAT`: puts a drive back from its image (`/J`, `/L`, `/TEST`, `/P`), and the partition tables (`/PARTN`)
- [x] `UNFORMAT` without an image, on FAT: finds the directories left in the data area and rebuilds the drive from
      them (`/U`, D197)
- [x] `UNFORMAT` without an image, on exFAT: finds the directory entry sets left in the data area (D197)
- [x] Delete protection in the kernel, set for each drive: the Delete Tracker (`PCTRACKR.DEL`, each deleted file's
      clusters) and the Delete Sentry (deleted files kept in a hidden `\SENTRY`, purged by age and space) (D198)
- [x] `UNDELETE`: from the Sentry, the Tracker or the directory entries alone, on FAT and exFAT (`/LIST`, `/ALL`,
      `/DOS`, `/DT`, `/DS`), and the protection's settings (`/LOAD`, `/UNLOAD`, `/S`, `/T`, `/STATUS`, `/PURGE`);
      `MIRROR /T` starts the Tracker and `MIRROR /U` stops it
- `RECOVER` is left out
- `SYSINFO`, MS-DOS's `MSD` under a name of DOS64's, telling all that Navratil's NSSI tells and more, in a TUI:
  - [x] PCI and USB names: the `pciids` and `usbids` databases as submodules, compiled into `\DOS64\SYSINFO.IDS`
        (D199)
  - [x] Kernel: the SMBIOS entry point and structure table, and the ACPI tables, given to programs (D200)
  - [x] lib/tui widgets: a sidebar of pages, tabs, scrollable tables of names and values, trees, gauges and graphs
        (D201)
  - [x] `SYSINFO`: the program, its pages and its report (`/R`): summary, DOS64 (version, memory, drivers, drives,
        environment, CONFIG.SYS and AUTOEXEC.BAT), and the CPU (CPUID decoded: features, caches, topology, speed)
  - [x] `SYSINFO`: memory (the map, and the SMBIOS memory devices), mainboard, firmware and every SMBIOS structure
        decoded
  - [x] `SYSINFO`: ACPI (tables and namespace devices), PCI (names, classes, resources) and USB (the tree, names,
        classes)
  - [x] `SYSINFO`: storage (drives, disks, partitions, ATA, ATAPI and NVMe identify data, SMART), video, sound,
        network, serial, parallel, keyboard and mouse
  - [x] `SYSINFO`: CPU benchmark (integer, floating point, memory bandwidth, cache and memory latency)
  - [x] `SYSINFO`: disk benchmark (raw sequential, random and cached reads, access time, and writes through a
        temporary file)
- [x] `POWER`: halting programs that poll (`ADV`, `STD`, `OFF`), the processor's idle time, the AC adapter and the
  batteries from ACPI (D205)
- [x] `PRINT`: a resident spooler printing from the timer and idle hooks, with MS-DOS's switches (D206)
- `DEFRAG`, MS-DOS's, with Norton Speed Disk's methods and tools, on FAT12, FAT16, FAT32 and exFAT:
  - [x] The volume's model: every file's and directory's clusters and where its entry is, the free space, and the
        fragmentation; unit tested on volumes lib/fs makes
  - [x] Moving clusters safely: the data copied to free space and checked, then the file relinked, then the old
        clusters freed, so that a power cut leaves lost clusters at worst; unit tested with fsck and every file's data
  - [x] The methods: full optimization (as found, directories first, or with the files reordered by directory),
        unfragment files only, unfragment free space, directories only; files to place first and unmovable files by
        pattern, hidden and system files unmovable unless `/H` (D208)
  - [x] Sorting the directories' entries by name, extension, date or size (`/S`), and clearing unused space (D209)
  - [x] `DEFRAG`: the TUI, with the cluster map and its legend, the recommendation, progress, statistics, a file's
        fragmentation report and the map walked by block; the switches of DEFRAG and Speed Disk (`/F`, `/U`, `/Q`,
        `/FD`, `/FF`, `/S`, `/V`, `/B`, `/H`), and read-after-write verification (D210)
- `SETUP`, installing DOS64 on a disk from the drive it runs from, with the SDK optional (D212):
  - [x] Where DOS64 goes: the whole disk erased with a new GPT or MBR, free space, or a partition there is, formatted
        or keeping its files; the partitions laid out as the disk images' (D039), with the EFI System partition
  - [x] The installation: the components (DOS64, and optionally the demos, the SDK and the test programs) and the room
        they take, formatting, and the copy through lib/fs and a write cache, unit tested with fsck
  - [x] `SETUP`: MS-DOS 6 Setup's screens, the switches for installing without them, and the UEFI boot entry
- [x] `DOSKEY`, on COMMAND.COM's aliases and history: `DOSKEY name=text` makes an alias of the macro, its `$1` to
      `$9`, `$*`, `$T`, `$G`, `$L`, `$B` and `$$` turned into the shell's own forms, and `DOSKEY name=` removes it;
      `/MACROS` (`/M`) and `/HISTORY` (`/H`) list the shell's aliases and history; `/INSERT` and `/OVERSTRIKE` set
      the line editor's mode; `/BUFSIZE` and `/REINSTALL` are accepted; its HELP topic and a LEMU scenario

### PC-DOS

- [x] `REXX`: Regina REXX 3.9.6 imported in `third_party/regina`, its origin and license in `UPSTREAM.md`
- [x] `REXX`: Regina built with the SDK as `REXX.EXE`: DOS64's `config.h`, the port's few headers and its layer on
      DOS64's API (files, directories, the environment, the time, commands run through COMMAND.COM, with temporary
      files for `ADDRESS`'s redirections, the external queue's sockets), and the SDK's `<dos.h>`; its HELP topic, in
      DOS64's package; a LEMU scenario running a script with `SAY`, `PARSE`, arithmetic, stream I/O and
      `ADDRESS COMMAND`
- [x] `REXX`: PC-DOS 7's utilities, `RXCHDIR` to `RXWRSCR`, as built-in functions of `REXX.EXE`
- [x] `REXX`: programs in `.BAT` files, as PC-DOS 7 has them: the shell runs a `.BAT` file that starts with a `/*`
      comment through `REXX`, `REXX` finds external functions in `.BAT` files, and `PARSE SOURCE` says `DOS`
- [x] `REXX`: `VALUE(name, value, 'DOSENVIRONMENT')`, whose changes stay in the shell's environment when the program
      ends, through a kernel call that hands a program's environment back to its parent
- [x] `REXX`: `REXXDUMP`, which lists the variables of the program that runs it
- [x] `XDF`: lib/floppy's XDF layouts, 5.25" (1.52M) and 3.5" HD (1.86M), as XDF.COM and XDFCOPY have them: each
      logical sector's physical sector (cylinder 0's IDs 81h on, the second FAT read from the first, the big sectors of
      1 to 8 KB past it), the 8 standard sectors of the little volume for other systems, each track's format (dummy
      128-byte slots, the big sectors' places, gaps) and the image files' layout; unit tested
- [x] `XDF`: the floppy controller driver reads and writes sectors of any size and ID, and formats a track with any
      list of IDs, size, gap and fill, through IOCTLs that only real floppy drives take, not USB ones
- [x] `XDF`: the driver's XDF view, which `XDF.COM` turns on and `XDF /U` off, as PC-DOS's did: an XDF disk is
      recognised by its boot sector at ID 81h and read and written as its logical sectors, which the FAT12 driver
      mounts; its HELP topic
- [x] `XDFCOPY`: copies XDF disks and image files, a disk to a disk (swapping on one drive), a disk to an image file
      and an image file to a disk, formatting the target as XDF, with `/Y` and `/NV`; only on real floppy drives; its
      HELP topic and a LEMU scenario
- `SCHEDULER`, DOS64's program scheduler, after PC-DOS 7's Central Point Scheduler (PC DOS 7 User's Guide, chapter
  16), which runs commands at the times set; one program, not CPSCHED and SCHEDULE:
  - [x] `SCHEDULER /LOAD`, resident: at an event's time it warns for 15 seconds, then runs the event's command,
        whatever program is running, and goes back to it; `SCHEDULER /U` unloads it
  - [x] `SCHEDULER [command]`: the calendar, with an icon on the days with events, and the Scheduled Events list; Add,
        Edit and Delete through the Schedule or Edit an Event window (date, time, the frequency: one time only, daily,
        workdays only, weekly, monthly on a fixed day or weekday, biweekly; the event's command, or Browse for it);
        Options for the workdays and for the list showing the day's, the month's or all events; the calendar's keys
        (the arrows a day and a week, PgUp and PgDn a month, Ctrl+arrows a year); and saving the changes on Exit; its
        HELP topic and a LEMU scenario
- `ACCESS`, DOS64's keyboard, mouse and sound access aids, after the Trace Center's AccessDOS 1.1 (its User's Guide,
  ADOS.TXT, March 1993), which PC-DOS 7 and MS-DOS came with:
  - [x] The kernel's keyboard filters, between the PS/2 and USB keyboards and the layout, with their settings and
        AccessDOS's defaults (as its program shows them), their sounds (the sirens, the beeps and the click), and
        StickyKeys: Shift, Ctrl and Alt pressed one at a time, latched by one press and locked by two, the lock and
        the sounds as set, turned off by two keys pressed at once if so set; Shift five times turns it on and off;
        unit tested
  - [x] ToggleKeys: a high beep for Caps, Num or Scroll Lock turned on, a low one for off; Num Lock held 5 seconds
        turns it on and off; unit tested
  - [x] The Keyboard Response group: RepeatKeys (the repeat's rate and delay, or no repeat), SlowKeys (a key taken
        only once held for the acceptance delay, with clicks) and BounceKeys (a key pressed again within the debounce
        time ignored), turned on and off together by the right Shift held 8 seconds, with the warning at 4, and its
        emergency settings at 12 and 16; unit tested
  - [x] MouseKeys: the numeric keypad moves the mouse pointer, at a speed that grows, and presses and holds its
        buttons; left Alt, left Shift and Num Lock together turn it on and off, and Num Lock switches the keypad
  - [x] ShowSounds: a symbol in the top left corner of the screen for each kind of sound, or the whole screen
        flashing, when the computer beeps or makes a sound
  - [x] SerialKeys: a device on a serial port that types and moves the mouse, with the commands of the guide's Part 3
  - [x] TimeOut: the aids turned off once the keyboard and mouse have been unused for the time set
  - [x] `ACCESS`: its menus (File's Install/Run, Save Settings and Quit, the aids' settings, Help), the settings kept,
        `/A` and `/X` to install them at start-up, `/A` with its 20 seconds to press Esc or Enter, and `/C`, `/M` and
        `/L` for the display; its HELP topic and a LEMU scenario

### DR-DOS

- `MAXVIEW`, DOS64's graphical shell, written from DR-DOS 6's ViewMAX User Guide (2nd ed., August 1991), with its
  screens, menus, dialogs and keys, and no GEM code:
  - [x] Its graphics: VGA's 640x480 16-colour mode through the mapped screen, drawing, the system font, the mouse
        pointer, and mouse and keyboard events; the drawing unit tested
  - [x] Its windows: the menu bar and its menus, windows with title bar, information line, close and resize boxes and
        scroll bars, dialogs with buttons, text fields, check boxes and radio buttons, alerts, and the keyboard's
        selection frame, Alt keys and Tab, as the guide's chapters 2, 3 and 7 describe them
  - [x] Its desktop: the top window split into a tree and the contents, the bottom one with the drives' icons; disk,
        folder, application and document icons, text or icons, the name, type, size and date orders, wildcards, the
        tree shown or hidden, and selecting with the selection frame, rubber rectangles and Shift
  - [x] The File menu: Open/Run, Show contents, Find, Copy, and dragging icons to copy, Delete, Info/Rename,
        Undelete, Format diskette, and Exit; and Enter DOS commands
  - [x] Color schemes: GEM's VGA palette, the eight colour sets DR DOS 6's `VIEWMAX.INI` defines (Monochrome,
        Color, LCD/Plasma, Bright, Pastel, Pasture, Trad, Sunset), and the Color Schemes dialog
  - [x] Configure application: the sixteen icon sets of the guide's chapter 5 (its own drawings), the Configure
        Application dialog (document types, Takes parameters, Icon type, Remove, Install), the programs list, and
        documents opened with their application, found in their folder or on the search path
  - [x] `MAXVIEW.INI`: the preferences, the windows (their size, drive or folder, view, order and wildcards), the
        applications configured and the colour scheme, read at start, written by Save preferences and on exit when
        the preferences say so
  - [x] The ViewMAX menu's Information, MAXVIEW's own; the accessories as windows over the desktop's (in front or
        behind, Tab, moved by their title bar, Alt+F4), as the guide's chapter 6 describes them; and the Calculator
  - [x] The Clock: the date and time, set with the keys or the mouse, and its alarm
  - [x] The Help menu (Menus, Dialogs, Windows, Trees) and each dialog's help, F1 and its ? button
  - [x] MAXVIEW in `\DOS64` with its HELP topic, and a LEMU scenario
  - [x] File's Password and Options' Global password (the guide's chapter 9), once DOS64 has DR-DOS's passwords
        (`PASSWORD`)
- `PASSWORD` and `LOCK`, DR-DOS 6's protection of files and directories (User Guide, 2nd ed., 4.2 and chapter 10):
  - [x] DR-DOS's passwords on disk, as DR DOS 6 writes them on FAT12 and FAT16 (observed on the real system, the
        guide being silent): where in the directory entry the password attributes (R, W, D) and the password's hash
        go, and how the hash is made, written down before any code; unit tested against entries DR DOS 6 wrote
  - [x] The kernel's passwords, decided in the decision log: DR-DOS's fields on FAT12 and FAT16, a hidden file of
        DOS64's own in each directory on FAT32 and exFAT (as DESCRIPT.ION is, with salted hashes), read, write and
        delete levels on files and passwords on directories, enforced for every program; a password given after a `;`
        in a name, when no file has the name with the `;` itself; the global password tried for every file until it
        is removed or DOS64 restarts; and the system calls that set, remove and give them; unit tested
  - [x] COMMAND.COM and passwords: a name given with `;` and its password keeps it through the commands that find
        files by their names (`TYPE`, `COPY`, `REN`, `DEL`, `DIR`, `ATTRIB` and the rest, as DR DOS 6's COMMAND.COM
        passes it on), and a missing password is "Invalid password", DOS's error 86, in their messages and `%@ERRTEXT`
  - [x] `PASSWORD`: `/R`, `/W`, `/D`, `/P`, `/G`, `/N`, `/NP`, `/NG`, `/S` and `@` lists, as the guide's chapter 10
        has them, and without parameters the password attributes of the current directory's files; its HELP topic
        and a LEMU scenario, with a disk DR DOS 6 protected read on DOS64 and one DOS64 protected read on DR DOS 6
  - [x] `LOCK`: locks the computer until its password, up to 12 characters, or the system security's key once LOGIN
        has one, is typed, showing `LOCK.TXT`; its HELP topic and a LEMU scenario
- `LOGIN`, DR-DOS 6's system security (User Guide, 2nd ed., 4.4), in steps:
  - [x] DR-DOS's system security on disk, as DR DOS 6's SETUP writes it (observed on the real system, the key's hash
        learned from LOGIN.EXE): the Master Key's hash in the MBR, the secured partition types, USER.SYS with the User
        Key's hash; written down before any code, and unit tested against what DR DOS 6 wrote
  - [x] The kernel's system security, decided in the decision log: secured partitions; the one DOS64 started from
        reachable, the others closed until the Master Key is given; the security directory (`\DRDOS` on DR-DOS); the
        system calls that check a key, give the Master Key, set the directory, and turn security on and off and set
        the keys with the Master Key, for `CONFIGURE` (M21); unit tested
  - [x] `LOGIN`: CONFIG.SYS runs it at start-up (`INSTALL=C:\DOS64\LOGIN.EXE dirpath`), which shows `LOGIN.TXT` and
        takes the User Key or the Master Key, or only the Master Key when DOS64 did not start from a secured
        partition, and `LOGIN.ERR` after a wrong one; `LOGIN` alone shows the security directory and `LOGIN dirpath`
        changes it; its HELP topic and a LEMU scenario with a disk DR DOS 6 secured
  - [x] `LOCK` without a password takes the User Key or the Master Key when security is on
- [x] CONFIG.SYS: DR-DOS 6's `HIBUFFERS`, `HIDEVICE`, `HIDOS` and `HIINSTALL`, its names of `BUFFERSHIGH`,
      `DEVICEHIGH`, `DOS=HIGH` and `INSTALLHIGH`
- [x] CONFIG.SYS: DR-DOS 6's `CHAIN` (User Guide, chapter 11); its `DRIVPARM`, `FCBS` and `HISTORY` are left out
- [x] `FILELINK`, which trades files with DR DOS 6's over a null-modem cable:
  - [x] Its link, learned from DR DOS 6's FILELINK.EXE and its traffic: the frames, their CRC, sequence numbers and
        acknowledgements, the SYN resynchronization and the payloads of its commands; written down in the decision
        log and unit tested
  - [x] `FILELINK DIRECTORY`, `TRANSMIT`, `RECEIVE`, `SLAVE`, `QUIT` and `SETUP`, with `/A`, `/D`, `/H`, `/M`, `/P`,
        `/R`, `/S`, `/U` and `SLAVE /X`, file lists and passwords; `DUPLICATE` is left out, as every DOS64 has
        FILELINK; its HELP topic and a LEMU scenario with DR DOS 6's FILELINK at the other end
  - [x] The version probe: a DOS64 master asks which FILELINK its slave is, and DR DOS 6's answers with an error
        (D246)
- [x] `DELTREE`: what DR-DOS 6's `XDEL` does besides: `/S` deletes a pattern's files in every subdirectory and keeps
      the directories, `/D` removes the subdirectories left empty, `/O` overwrites files before deleting them so
      that nothing can recover them, and `/N` deletes without asking, as `/Y`
- [x] `DIR`: what DR-DOS 6's `XDIR` shows besides: each file's checksum, XDIR's `/C`, under a switch that does not
      clash with 4DOS's `/C`, and XDIR's `+` and `-` attribute selections (`DIR +H -S`)

**Exit criteria:** every program has a LEMU scenario, and every stub prints an accurate explanation.

---

## M18. Packages

DOS64 is installed, updated and extended through packages (D213): DOS64 itself is one package, and the demos, the
SDK, the test programs and each program of the backlog that does not belong to DOS64 are packages of their own. A
package is a ZIP whose files are compressed with Zstandard, holding DOS64's own manifest, its files from the drive's
root, and its licenses. `PKG` installs, updates and removes them from repositories on any drive or on the network, and
installs and removes FreeDOS's packages too. SETUP installs them itself, with `lib/pkg`, and never runs PKG.

- [x] Zstandard and zlib in the SDK: `third_party/zstd` and `third_party/zlib` as submodules, built into the sysroot
      for programs, with their license notices; zlib's inflate for FreeDOS's packages
- [x] `lib/pkg`: the package format, shared by PKG, SETUP and the host tools: ZIP reading and writing with Zstandard
      (method 93) and deflate (method 8, reading only), the manifest `PACKAGE.INI` (name, version, title, description,
      group, licenses by SPDX identifier, the source's repository and commit with its submodules', dependencies and
      conflicts, and every file with its size and SHA-256, configuration files marked), version comparison and
      dependency resolution; unit tested
- [x] `mkpkg` and the build: every staged file belongs to a package, the one of `packages/NAME.INI` whose `[Paths]`
      has the longest path holding it, and the build makes `DOS64.PKG`, `DEMOS.PKG`, `SDK.PKG` and `TESTS.PKG` in
      `<build>/packages`, each with its components' licenses (`[Licenses]`) in `\DOS64\LICENSES\NAME\` and
      `SOURCE.TXT` saying where its source is (`DOS64_SOURCE_URL`), at which commits
- [x] Repositories: a directory or a URL with `INDEX.INI`, each package's kind (DOS64's or FreeDOS's), version,
      file, size, SHA-256, title, description, group, licenses and dependencies, and `INDEX.SIG`, its ECDSA P-256
      signature by the build's key (`DOS64_PACKAGE_KEY`), named by the key's ID; the public keys of `packages/KEYS`
      go to `\DOS64\PKGKEYS`. `mkpkg index` makes the index of a directory holding DOS64's `.PKG` files and FreeDOS's
      `.ZIP` packages together, reading each FreeDOS package's `APPINFO\NAME.LSM` for its entry, and `mkpkg key`
      makes a key pair
- [x] PKG trusts a repository whose `INDEX.SIG` a key of `\DOS64\PKGKEYS` verifies, and an unsigned one only with
      `/UNSIGNED`
- [x] Each package is signed on its own: `mkpkg index --key` writes `FILE.SIG` beside each package, `mkpkg sign` signs
      files, and PKG installs a package only when its signature verifies, or with `/UNSIGNED` when it has none
- [x] The installed packages: every package installed, DOS64's or FreeDOS's, by PKG, SETUP or the build of the images,
      is remembered in `\DOS64\PACKAGES` with every file it put (its size and SHA-256), the directories it made and,
      for a FreeDOS package, its LSM; uninstalling removes the files unchanged since and the directories left empty,
      keeping and listing those the user changed; a file belongs to one package, and a package whose files another
      owns is refused; installing, removing, verifying and upgrading are in `lib/pkg`, over any drive, and neither the
      `DOS64` package nor one other packages need is removed; unit tested
- [x] `PKG.EXE` on the command line: `INSTALL`, `REMOVE`, `LIST`, `INFO`, `SEARCH` (in names and descriptions),
      `UPDATE`, `UPGRADE`, `VERIFY`, `FILES`, `OWNER` and `REPO`, over the repositories of `\DOS64\PKG.INI` on any
      drive, each package checked against its index's size and SHA-256, with its `/?` and HELP topic
- [x] Upgrading DOS64 itself puts the new loader on the EFI System partition and updates the boot entry, as SYS
      does, with that code shared in `lib/efiboot` by SYS, SETUP and PKG
- [x] Network repositories: an HTTPS client over DOS64's sockets and mbedTLS, checking the server with
      `\DOS64\CERTS`, downloads that resume, and DOS64's repository, `https://claunia.com/dos64/packages`, as the
      default when the network is set up
- [x] FreeDOS packages: their ZIPs (deflate, `APPINFO\*.LSM`) from a file or a FreeDOS repository (its `index.gz`,
      checked by CRC-32, used with `/UNSIGNED`), installed in `C:\FREEDOS` (`BIN`, `DOC`, `HELP`, `NLS`, and `PROGS`,
      `GAMES` and the other groups), with `C:\FREEDOS\BIN` added to the PATH in AUTOEXEC.BAT (D214), recorded with
      their files so that they are removed whole; their 16-bit programs run in the VDM (D216)
- [x] A package named by its file, `PKG INSTALL D:\DEBUG.ZIP`, installed from it, checked by its `.SIG` beside it
- [x] `PKG REPO ADD prefix FDNPKG.CFG`: the FreeDOS repositories its `REPO` lines name, a file or an address, added as
      `prefix-GROUP`
- [x] Of a package that several repositories have, the newest version; of the same version, the first repository's
- [x] The images: mkimage makes two, each live and installer (D300), to be started on a UEFI computer: the USB
      stick's, `dos64-usb.img`, exFAT, and the DVD's, `dos64-dvd.iso`, ISO9660, each with every package installed,
      with its records, every package in `\PACKAGES` as a repository, and a start-up menu that starts DOS64 live or
      SETUP. They are the only images the build makes
- [x] SETUP on packages: its components are the repository's packages, the optional ones chosen, installed by SETUP
      itself through `lib/pkg` with the database, from the local repository only (`\PACKAGES` on the DVD or the
      USB stick, never the network), reading the index, checking the signatures and recording each package
      as PKG does, without running PKG
- [x] PKG's TUI, `PKG` without parameters, doing all its commands do: the installed and available packages, DOS64's
      and FreeDOS's, by group, with each one's description, version, size, license and dependencies; search by name
      and in the descriptions as you type; packages checked to install, upgrade or remove, then done together with
      their progress; and the repositories to add and remove

**Exit criteria:** DOS64 installed by SETUP from the CD lists its packages with `PKG LIST`, installs the SDK from the
CD with `PKG INSTALL SDK`, upgrades from a newer repository on the network, removes the demos leaving nothing behind,
and installs and removes a FreeDOS package whose program runs in the VDM.

---

## M19. Reliability and speed

A drive that DOS64 stops reading right on real hardware, and programs and files that load far slower than the disk
allows.

- [x] Investigate a drive that DOS64 stops reading right while it runs, seen on real hardware (an ASUS TUF GAMING
      B550M-PLUS, booted from `dos64-usb-live.img` written as exFAT on a USB stick): SCANDISK C: found no problem,
      DEFRAG ran for 5 minutes and was stopped, `SYSINFO /R` then wrote its report, but after it `SYSINFO` gave
      "Unknown command" and `DIR` "File not found", as if C:\ and C:\DOS64 were empty; after a restart everything was
      there and SCANDISK found no problem. The disk was right, and what DOS64 held of it was not. To look at first:
      DEFRAG moves clusters with the sector IOCTLs, beside the VFS, so the block cache's copies of the sectors it moved,
      and what the exFAT volume keeps of its directories and allocation bitmap, may be left stale when it stops
      partway; then the read and write paths of the VFS and the block cache under the same steps in a VM, with an exFAT
      drive and with a FAT one (D249: the steps lose nothing in a VM; the two messages are those of the flash drive
      leaving the bus, which DOS64 now reports as "Not ready reading drive C" and recovers from)
- [ ] On the real machine, with `log=screen` and `KLOG.TXT`: repeat the steps and, if the drive is lost again, read
      why from the log (`[usb] ... disconnected`, `[xhci] ... the link failed`, or a transfer that timed out), and
      see that Retry goes on once the drive is back; D249's warm reset of a failed USB 3 link has only this to prove it
- [x] Find out why clang takes about forty seconds to load on DOS64, as lld and LLVM's other tools do, and make it
      fast: the program loader's reading and relocation of a large image, the file system's reads, the C library's
      start-up and the static constructors are the suspects; measure each, then fix what dominates (the file system's
      reads dominated: with D248 `CLANG --version` takes 0.2 s in QEMU with KVM and 1.2 s without)
- [x] File reading speed: a 32 MB file copies to `NUL` in 12.9 s in QEMU (about 2.5 MB/s), which makes every VDM start
      take about 4.5 s, 14 s more with FluidSynth's sound font. Measure the block layer, AHCI, the cache and the file
      system's reads, and make large reads go at the disk's speed (D248: 64 MB now copies to `NUL` in 0.10 s in QEMU
      without KVM)

**Exit criteria:** the steps that lost the drive's files, reproduced in LEMU with an exFAT and a FAT drive, leave
every file in place, and so do they on the real hardware; large files read at the disk's speed in QEMU, and clang
starts as fast as reading its image allows.

---

## M20. System calls for games, ports and TSRs

System calls and SDK support that games, ports and resident programs in the backlog and the later milestones need:
the keyboard as presses and releases, coroutines for ports that fork, and sockets that TSRs can use.

- [x] Keyboard event syscall for games: key presses and releases with their scan codes, and the modifier state
      (D252: `DOS64_KEYBOARD_MODE_KEYS` and `DOS64_SYS_KEYBOARD_KEYS`, with the key word each key gives)
- [x] SDK coroutines: switching between user-mode stacks, with pipe reads and writes that yield instead of blocking
      (D253: the coroutines are the SDK's threads; `<dos64/pipe.h>` joins them)
- [x] Socket syscalls usable from TSR hooks: non-blocking sockets polled from the timer and idle hooks (already so
      since D156 and D157: SERVER.EXE serves SMB over TCP from its timer and idle hooks with non-blocking sockets)

**Exit criteria:** a test program in LEMU sees each key's presses and releases with their scan codes and the
modifiers; the SDK's coroutines pass their unit tests and run two roles joined by a pipe in one program; a TSR
serves a TCP connection from the timer and idle hooks while the prompt stays usable.

---

## M21. Additional system applications

Programs that are part of DOS64: they go in `C:\DOS64`, each has its HELP topic, and they are in `DOS64.PKG`
(D247).

- [x] An NTP client: a program that sets the clock from a time server with SNTP (RFC 4330, NTPv4's client side),
      from the servers given to it, set in its settings or given by DHCP (option 42), with the time zone's offset, and
      a resident part that keeps the clock in step at an interval; its HELP topic and a LEMU scenario. `CONFIGURE`'s
      NTP time updates turn it on (D254, D255: `NTP.EXE`, with `\DOS64\NTP.INI`'s public servers, and the time
      zone from IANA's database in the kernel; `CONFIGURE`'s part comes with it)
- [x] gzip, bzip2, lzip and zstd as `GZIP.EXE`, `BZIP2.EXE`, `LZIP.EXE` and `ZSTD.EXE`, built with the SDK on DOS64's
      API, with their decompressors and the usual companion names where DOS has no links (`GUNZIP`, `BUNZIP2`, `UNZSTD`)
      as batch files or switches; one task each:
  - [x] `BZIP2.EXE`: bzip2 1.0.8's program and library, `bzip2.c`'s file handling on DOS64's calls, with `BUNZIP2`
        and `BZCAT` (D256)
  - [x] `ZSTD.EXE`: zstd's own program (`programs/`), its files, directories and times on DOS64's calls, with
        `UNZSTD` and `ZSTDCAT` (D256)
  - [x] `LZIP.EXE`: lzip's program, its files and times on DOS64's calls (D256)
  - [x] `GZIP.EXE`: GNU gzip's program, its files and times on DOS64's calls, with `GUNZIP` and `ZCAT` (D256)
- [x] `WGET.EXE`: a port of GNU Wget, built with the SDK on DOS64's sockets and TLS client (mbedTLS, `\DOS64\CERTS`)
      in place of POSIX's and OpenSSL's, as the other ports are
  - [x] GNU Wget 1.25.0 imported, its gnulib configured by hand as GZIP's, with only its portable modules
  - [x] Its files on DOS64's calls, in a DOS64 section beside `mswindows.c`'s: `utils.c`'s files, directories and
        times, `-N`'s and `-c`'s details of a file, `wget.ini` beside `WGET.EXE`, `-b` in the foreground, consoles,
        and `-A` and `-R`'s patterns with `dos64_match_name()` in place of `fnmatch()`
  - [x] Its connections on `dos64_socket()`, `dos64_connect()`, `dos64_poll()` and `dos64_net_resolve()`, as
        `connect.c` and `host.c` are on Winsock for Windows: HTTP and FTP, passive and active, recursion, its HELP
        topic (D256, D260)
  - [x] HTTPS and FTPS: a TLS backend for Wget's `ssl.h` on `<dos64/tls.h>` (`\DOS64\CERTS`, accepted
        certificates, the certificate checked as Wget's own backends do it), HSTS, and a LEMU scenario that
        downloads a file over HTTPS (D256)
- [x] Hashing programs in `\DOS64`: `MD5DEEP`, `SHA1DEEP`, `SHA256DEEP` and `XXHDEEP` (xxHash's XXH64), with
      hashdeep's options: `-r` into subdirectories, `-c` the algorithms of a run, `-k` files of known hashes, matching
      (`-m`, `-x`, `-M`, `-X`, `-w`), audit (`-a`, `-v`), names (`-l` relative, `-b` bare, `-f` a list of files),
      `-z` sizes, `-p` piecewise hashing, `-s` and `-e`, and hashdeep's file format; MD5, SHA-1 and SHA-256 from
      Mbed TLS, xxHash as a `third_party` submodule; their HELP topics and a LEMU scenario that checks hashes made
      by hashdeep on Linux (D258)
- [x] The ported programs' manuals as their HELP topics: each upstream manpage (Wget's manual, from which its manpage
      is made) converted into the program's topic, every switch and note of it there, as the program behaves on DOS64
  - [x] `BZIP2`, from `bzip2.1`
  - [x] `ZSTD`, from `zstd.1`
  - [x] `LZIP`, from `lzip.1`
  - [x] `GZIP`, from `gzip.1`
  - [x] `WGET`, from `wget.texi`'s Invoking chapter
- [x] `CONFIGURE`, a text-mode configuration program on `lib/tui`, a wizard like DR-DOS's SETUP, whose name does not
      clash with `SETUP`, which installs DOS64. Back and Next go to any page at any time, and every choice made is
      remembered; every page explains what its setting does, and the pages come in categories, as many pages as each
      needs. The first page is an index of the categories, to go to one at once; Home returns to it and End goes to
      the last page, which shows every change it will make, file by file, before it writes anything (D259)
  - [x] Its frame: the wizard's pages on `lib/tui`, the configuration read from `CONFIG.SYS`, `AUTOEXEC.BAT` and
        `NET.CFG` and written back with every other line kept (unit tested), its HELP topic; the code page, the
        keyboard layout and the screen mode (D259)
  - [x] The wizard's pages in files of their own by subject, pages shown only when they apply (the network's when a
        network driver is chosen, the mixer's when a sound driver is), and the last page listing the lines each file
        gains, loses or changes
  - [x] The screen: the default text mode, 80x25, 80x43 or 80x50, and `ANSI.SYS`
  - [x] Every kernel setting `CONFIG.SYS` takes as a directive: `BREAK`, `BUFFERS`, `FILES`, `LASTDRIVE`, `STACKS`,
        `DOS`, `NUMLOCK`, `SHELL`, `SWITCHES`, `COUNTRY` and the others that are not menu or flow statements, each
        with what it is now and its default
  - [x] The time: `TZ=` chosen from `\DOS64\ZONEINFO`'s zones, `RTC=` local or UTC, and `NTP /R` when the network
        is configured
  - [x] The hardware's drivers: INSTALLHW's matching of drivers with the hardware found, in a library both programs
        use, every driver offered with what it fits checked, those of USB devices not plugged in yet too; the ISA
        cards' drivers, which nothing detects, ask for their settings when enabled: NE2000.SYS's `/IO:` and `/IRQ:`,
        WD8003.SYS's and its `/MEM:`
  - [x] The network, when a network driver is chosen: each card DHCP or a fixed address, router and DNS servers, in
        `NET.CFG`'s sections as `IPCONFIG` and `NET` take them; the SMB server started in `AUTOEXEC.BAT`
  - [x] The disks: delete protection, the Delete Sentry or the Delete Tracker for the drives chosen, in
        `UNDELETE.INI` with `UNDELETE /LOAD`; `MIRROR` at start-up; and `XDF` when the computer has a floppy
        controller's drive
  - [x] Disk security, in the Disks category: the User Key and the Master Key through `DOS64_SYS_SECURITY_SET`
        (D242), and `LOGIN`'s `INSTALL=` line
  - [x] `MIXER /LOAD` when a sound driver is chosen, and MAXVIEW started at the end of `AUTOEXEC.BAT`
  - [x] The serial ports DOS64 finds: each one's speed, parity, data and stop bits and handshake, as `MODE COMn`
        lines, except a port the kernel's log has
  - [x] The loader's settings: `LOADER.INI` read and written on the EFI System partition through `lib/efiboot`, as
        SYS writes the loader there; the log on the serial port, the screen or nowhere, which the loader passes to
        the kernel (the backlog's `log=serial` item), and the graphics mode kept or chosen
  - [x] The VDM's settings: `VDM.EXE` lists every setting it has, with its section, default and the values it takes,
        for programs to read; `CONFIGURE` shows `VDM.INI`'s, all the defaults when it sets none, and changes any
  - [x] The prompt, in the COMMAND.COM category: `PROMPT` typed with its codes, and previewed with lib/shell's own
        expansion of them, in ANSI.SYS's colours when it is chosen
  - [x] COMMAND.COM's settings: every `COMMAND.INI` directive, from a table COMMAND.COM and `CONFIGURE` share, with
        what it is now and its default
  - [x] The LEMU scenario: `CONFIGURE` writes files that boot with what was chosen, and its HELP topic has every page

**Exit criteria:** each program has its HELP topic and a LEMU scenario that passes: `CONFIGURE` writes a
`CONFIG.SYS` and an `AUTOEXEC.BAT` that boot with what was chosen, the compressors' archives and the hashes match
those made on Linux, `WGET` downloads a file over HTTPS, and the NTP client sets the clock from a time server.

---

## M22. Documentation

The SDK and the DDK come with their documentation, written in AsciiDoc and built with DOS64 so that it follows the
code it describes.

- [x] Check Ralf Brown's Interrupt List for useful DOS and BIOS APIs that DOS64 has not implemented yet, consult
      them first and add as new tasks
- [x] A look and feel like Open Watcom's documentation, for the PDF files: its page layout, fonts, headings and
      the way it presents functions, with their prototypes, descriptions, return values and examples
- [x] Create the SDK's documentation from AsciiDoc
  - [x] The book, `SDK.pdf`, and its programmer's guide: what the SDK is and holds, installing it on a host and on
        DOS64 (`\DEV`), building with CMake and without, on the host and on DOS64 (`CLANG`, `MAKE`, `NINJA`), the
        target and its executables and DLLs, the C and C++ runtimes, the libraries and their licences, assembly with
        NASM and `dos64.inc`, and the samples; a host test that fails when a function of `<dos64/dos64.h>` has no
        reference entry, as HELP's does for programs
  - [x] The reference's entries for processes, the console, file handles, directories and names (groups 00h to 03h)
  - [x] The entries for memory, time, devices and their IOCTLs, and drives (groups 04h to 07h)
  - [x] The entries for the system, hooks and multiplex services, video and system information (groups 08h to 0Bh)
  - [x] The entries for the mouse, the network, audio, the serial and parallel ports, national language support and
        the DPMI calls (groups 0Ch to 0Fh)
  - [x] The reference's entries for `<dos64/tls.h>`, libdos64's TLS library, checked by the same host test
  - [x] The other libraries' chapter: zlib, Zstandard, mbedTLS and the rest of the third-party libraries the SDK
        includes, each with its header, what to link, its version and licence, and what its port to DOS64 leaves out,
        pointing to its upstream manual for its API; the SDK book documents only DOS64's own
- [x] The DOS64 C Library Reference, `CLIB.PDF`, in the SDK book's look: an entry for each function LLVM libc gives
      on DOS64, saying what DOS64 does where ISO C leaves it to the system (file names, `system()`, locales, time
      zones, `errno`), and what it leaves out
  - [x] The book and its first chapters: the library on DOS64 (LLVM libc's version, the headers, DOS64's additions in
        `<dos64/stdio.h>` and `<dos64/stdlib.h>`, what ISO C has that the library leaves out), files and streams, text
        and binary modes, the program's arguments and environment, the locale, time and time zones, threads as fibers,
        and `errno`'s values; a host test that fails when an entry point of the library has no entry
  - [x] The entries for `<ctype.h>`, `<wctype.h>`, `<string.h>`, and `<wchar.h>`'s strings and conversions
  - [x] The entries for `<stdio.h>`, `<wchar.h>`'s streams and `<dos64/stdio.h>`
  - [x] The entries for `<stdlib.h>`, `<dos64/stdlib.h>`, `<inttypes.h>`, `<locale.h>`, `<time.h>`, `<setjmp.h>`,
        `<assert.h>`, `<errno.h>` and `<threads.h>`
  - [x] The entries for `<math.h>`, `<complex.h>` and `<fenv.h>`
  - [x] The entries for `<stdbit.h>`, `<stdckdint.h>` and `<stdfix.h>`
- [x] The DOS64 C++ Library Reference, `CPPLIB.PDF`: what libc++ gives on DOS64 and leaves out (threads,
      `<filesystem>`, locales, exceptions), and how its parts rest on the C library and on DOS64
- [x] Create the DDK's documentation from AsciiDoc
  - [x] The book, `DDK.pdf`, and its guide: what a DOS64 driver is (its image, `DriverEntry`, the driver ABI and what a
        driver may use), building one with the SDK, how DOS64 loads it (`DEVICE=`, `DEVLOAD`, INSTALLHW and the
        hardware IDs, CONFIGURE's pages), and the kinds of drivers (character and block devices, console filters,
        network cards, audio, USB, redirectors and network printers); a host test that fails when a function of
        `<dos64/driver.h>` has no reference entry
  - [x] The reference's entries for memory, PCI and ACPI, interrupts, timers and the kernel's services
  - [x] The entries for devices and the console, the network, audio and USB
- [x] Write how to make a text-mode user interface with `lib/tui`, in AsciiDoc: opening the screen, menus,
      dialogs and their controls, the views (tabs, tables, trees, gauges and graphs), the keyboard and the mouse,
      MS-DOS 6's colours, code pages, and a sample program built step by step
- [x] The User's Guide, in AsciiDoc, in the style of the PC DOS 7 User's Guide (archive.org item `pc-dos-7.0`): a
      book of tasks, in parts and chapters, each task a numbered procedure with its notes and the screens it shows,
      ending in troubleshooting, appendices and an index; it leaves each command's switches to HELP, as PC DOS's left
      them to its Command Reference. Its text is DOS64's own: the IBM guide gives the shape, never the words
  - [x] The book's frame: About This Book (who it is for, how it is organized, its conventions), the parts, the index,
        and DOS64's screens as figures, taken from LEMU
  - [x] Installing: SETUP, its screens and the first start of DOS64; the SDK and the packages chosen at install
  - [x] DOS's concepts: drives, files and long file names, directories and paths, wildcards, the command prompt,
        internal and external commands, and getting help with HELP and `/?`
  - [x] Configuring the system: `CONFIG.SYS`, `AUTOEXEC.BAT` and `COMMAND.INI`, CONFIGURE, the drivers, and the
        country, keyboard and code pages (KEYB, NLSFUNC, MODE)
  - [x] Managing disks: FORMAT, LABEL, SYS, DISKCOPY, CHKDSK, SCANDISK and DEFRAG, the file systems DOS64 reads and
        writes, and partitioning a hard disk with FDISK
  - [x] COMMAND.COM: batch programs, redirecting input and output, pipes and filters, and the command line's editing
        keys, history and aliases
  - [x] Working with the text editor: EDIT, and EDLIN
  - [x] Connecting computers: the network (IPCONFIG, NET, SERVER, FTP, TELNET, WGET, NTP), and FILELINK
  - [x] Protecting data: BACKUP, UNDELETE, MIRROR and UNFORMAT, PASSWORD, LOCK and LOGIN, and running programs at
        their time with SCHEDULER
  - [x] Memory and speed: MEM, SMARTDRV, POWER, and SYSINFO's benchmarks
  - [x] Running DOS programs: the VDM and its settings, 16-bit and 32-bit DOS programs, DPMI, SETVER, and the demos in
        `C:\DEMOS`
  - [x] The optional tools: MAXVIEW, packages with PKG, sound with MIXER, REXX, and the SDK in `\DEV`
  - [x] Troubleshooting: the messages at start-up, the critical errors and their Abort, Retry, Ignore, Fail, starting
        without the commands of `CONFIG.SYS` and `AUTOEXEC.BAT`, and recovering a disk or a deleted file, each with
        what to do
  - [x] The appendices: more about installing (SETUP's switches, installing without its screens), accessibility with
        ACCESS, and the notices: DOS64's license and those of the programs that come with it
- [x] Write in `AGENTS.md` that the documentation is updated every time the SDK or the DDK is modified, and the User's
      Guide every time a program or a setting it describes changes
- [x] The documentation as an optional package, DOCS.PKG (`packages/DOCS.INI`, D213), apart from DOS64's: its PDF files
      in `\DOS64\DOCS`, made when DOS64 is built, offered by SETUP and installed or removed with PKG, and on the images
      as its package

**Exit criteria:** the build makes the SDK's and the DDK's documentation, the guide to writing text-mode user
interfaces with `lib/tui` and the User's Guide from their AsciiDoc sources, and DOCS.PKG holds them as PDF files,
installed in `\DOS64\DOCS`.

---

## M23. DOS services from Ralf Brown's Interrupt List

Services DOS and the BIOS gave programs that DOS64 has not got yet, found in release 61 of Ralf Brown's Interrupt
List: each task names the interrupt functions it comes from, whose entries are read before it is done.

- [x] File sharing modes and record locking: open's sharing modes (compatibility, deny all, deny write, deny read, deny
      none: INT 21h AH=3Dh's mode bits) and the locking of byte ranges (AH=5Ch, the sharing retry count of AX=440Bh),
      honoured for DOS64's programs, the VDM's DOS programs and the SMB server's clients, whose opens and locks map to
      them
  - [x] Sharing modes: open's `DOS64_OPEN_SHARE_*` bits, at INT 21h AH=3Dh's places; an open the files open already
        refuse gives `DOS64_E_SHARING_VIOLATION`, as table 01403 says, its compatibility-mode cases as a critical
        error ("Sharing violation reading drive C"); the number of retries and their pause, as AX=440Bh set them
  - [x] Record locking: a call locking and unlocking a byte range of an open file, the lock owned by the file's entry
        and the process that locked it; reads and writes of a range another owns give `DOS64_E_LOCK_VIOLATION`; locks
        go when their process closes the file or ends
  - [x] The VDM: DOS programs' sharing modes and AH=5Ch's locks through DOS64's
  - [x] The VDM's critical errors through the DOS program's INT 24h: its own handler answers, as on DOS, and DOS's
        prompt is drawn on the VDM's screen rather than over it by the kernel
  - [x] The SMB server: clients' share access and byte-range locks (SMB2 LOCK) through DOS64's, each open its own owner
  - [x] The SMB redirector: DOS64's opens and locks on a server's share sent to the server, as CREATE's ShareAccess and
        SMB2 LOCK, so that the server's other clients meet them
  - [x] The SDK's and HELP's documentation
  - [x] A LEMU scenario: two programs, a DOS program in the VDM, and a Windows client, sharing a file
- [x] Network printers: `NET USE LPT1: \\server\printer` connects a server's printer share, and what goes to LPTn goes
      to it, as INT 21h AX=5F03h did for printers, with the setup strings and modes of AX=5E02h to 5E05h and AX=5D07h to
      5D09h; PRINT and `COPY file LPT1` print on it
  - [x] The kernel, SMB.SYS and NET: `NET USE LPTn: \\server\printer` and `/DELETE`, LPTn's output in print jobs
        on the share (ended when the handle that printed closes, when the program that printed ends in separate-jobs
        mode, or when flushed), the job mode, flush, setup strings and text or binary mode as a DOS64 call; PRINT ends a
        job with each file; HELP and the SDK's documentation
  - [x] The VDM: INT 21h AX=5F02h to 5F04h for printers, AX=5D07h to 5D09h and AX=5E02h to 5E05h through DOS64's call,
        and DOS programs' LPTn output through DOS64's LPTn
  - [x] A LEMU scenario: Samba's printer share, `COPY file LPT1`, PRINT, and a DOS program in the VDM printing on it
- [x] CD audio: MSCDEX's audio requests (INT 2Fh AX=1510h: play, stop, resume, the table of contents, the position
      playing, the volume of each channel) as a DOS64 call for ATAPI and USB drives, and the VDM's CD audio for games
      that play their music from the disc
  - [x] The kernel: `DOS64_SYS_CD_AUDIO` on a CD drive's block device: its table of contents, playing a range of
        sectors, pause, resume, stop, the position, and the volume of each channel. The audio sectors are read with
        READ CD and played on the sound card in a stream of the kernel's, mixed with the rest at the CD volume; the
        drive's PLAY AUDIO MSF, PAUSE/RESUME, STOP and READ SUB-CHANNEL play it where they cannot be read or no sound
        card is loaded (D267). Unit tests with a simulated drive; the SDK's documentation
  - [x] The VDM: MSCDEX's audio requests on DOS64's CD drives (IOCTL input and output's audio status, table of
        contents, Q channel and volume, and the play, stop and resume requests of INT 2Fh AX=1510h), through DOSBox's
        MSCDEX by a `CDROM_Interface` of DOS64's
- [x] The prompt for a single floppy drive's other letter: as INT 2Fh AX=4A00h let a program show it, a program can be
      told when the drive is to change from A: to B: and back and show its own "Insert diskette for drive B:", rather
      than the kernel's line on the console breaking a full-screen screen
  - [x] The kernel: a hook, `DOS64_HOOK_FLOPPY`, called with the new letter and the current one before the kernel asks
        for the other letter's diskette, whose answer skips the kernel's line; and a call that gets and sets which
        letter the drive is, as DOS kept it at 0050h:0004h. The SDK's documentation
  - [x] The VDM: before a DOS program's call on A: or B: that changes the drive's letter, the program's INT 2Fh
        AX=4A00h, then DOS's prompt on the VDM's screen unless it answered CX=FFFFh, and the letter set, so that the
        kernel does not ask over the VDM's screen
- [x] Waking the computer: the computer switched on by itself at a time, through the RTC's alarm and ACPI's RTC wake,
      for SCHEDULER's events and the ALARM program
  - [x] The kernel: `DOS64_SYS_WAKE`, the date and time the computer switches itself on, set into the RTC's alarm
        (the FADT's day and month alarm registers where it has them) and ACPI's RTC_EN when DOS64 switches it off, or
        through UEFI's SetWakeupTime; the RTC's alarm turned off when none is set. The SDK's documentation
  - [x] SCHEDULER: "Wake the computer for this task" in the Schedule or Edit an Event window, kept in SCHEDULER.INI;
        the resident part keeps the wake time two minutes before the next such event, for SCHEDULER /LOAD in
        AUTOEXEC.BAT to run it; its HELP topic
  - [x] ALARM: a program that only sets the time the computer switches itself on (a date and time, or a time, the next
        one), shows it, and cancels it; its HELP topic and `/?`
- [x] A boot logo: as MS-DOS 7's LOGO.SYS, a logo shown while DOS64 starts, DOS64's own in `docs/logo` unless a file
      gives another, until the first prompt or Esc, which shows the start-up's lines; set in LOADER.INI, as the logo
      is on the screen before CONFIG.SYS is read
  - [x] The loader: `logo=` in LOADER.INI, off or a BMP file (8, 24 or 32 bits, uncompressed) on C:, the drive DOS64
        starts from, found as DOS64.SYS is: `C:\LOGO.SYS` as on MS-DOS 7 without it, made from `docs/logo` when DOS64
        is built, and given to the kernel in BootInfo; none with `log=screen` or `both`. Unit tests of the BMP
        reading
  - [x] The kernel: the logo drawn when the screen starts, centred on black and scaled down to fit, the console's
        text kept behind it; taken away, the text shown, when a program first reads the keyboard, at Esc, or when a
        program takes the screen (a graphics mode, the text memory, a mode set); its memory freed then
  - [x] CONFIGURE's page for `logo=`, and the LOADER.INI HELP topic
- [x] The mouse driver's later calls: MS Mouse 6 and 7's acceleration profiles (INT 33h AX=2Bh to 2Dh), the sample rate
      (1Ch), handlers chosen by the shift keys (18h and 19h), the cursor's hot spot (2Ah) and the virtual coordinates
      (26h and 31h), for DOS64's programs and the VDM's, and a page for the mouse's speed in CONFIGURE
  - [x] The kernel: four acceleration profiles of up to 32 speeds and factors each, with names, loaded, read and
        chosen; up to three alternate handlers chosen by Shift, Ctrl and Alt; the PS/2 mouse's sample rate; the hot
        spot and the cursor's visibility, and the virtual coordinates' ranges, read; as DOS64 calls, unit tested, with
        the SDK's documentation
  - [x] CONFIG.SYS's `MOUSE=`: the sensitivity across and down, the double speed threshold and the acceleration
        profile the mouse starts with, its HELP page, and a page for the mouse's speed in CONFIGURE
  - [x] The VDM: DOSBox's INT 33h driver with the alternate handlers (18h, 19h) and the acceleration profiles (2Bh to
        2Dh), started with `MOUSE=`'s sensitivity and profile

**Exit criteria:** programs open files with sharing modes and lock their ranges, print on a server's printer, play
audio CDs, show their own prompt for a single floppy drive's other letter, wake the computer at a time, and use the
mouse driver's later calls; DOS64 shows its logo while it starts.

---

## M24. iPhone pairing

An iPhone sends nothing through USB tethering until the computer it trusts opens a lockdown session with it, on
every connection: tested on Linux, `ipheth` has no carrier while `usbmuxd` is stopped, even with the phone paired, and
gets one as soon as `usbmuxd` runs. `IPHETH.SYS` sees a link, but its bulk transfers time out. This milestone makes
DOS64 a computer the iPhone trusts, from what libimobiledevice and usbmuxd show of the protocols.

- [x] usbmux: the protocol on the iPhone's management interface (class `FF`, subclass `FE`, protocol `02`), its
      version handshake and TCP-like connections to the phone's services
- [x] Property lists: XML plist reading and writing in the driver's directory (D288), for lockdown's messages, with
      unit tests
- [x] Lockdown: `QueryType`, `GetValue`, and the length-prefixed plist messages to `lockdownd` on port 62078
- [x] Pairing keys: an RSA key for the host, and X.509 certificates for the host, its root and the device, made from
      the phone's `DevicePublicKey`, with mbedTLS
- [x] Pairing: the `Pair` request, the Trust prompt on the iPhone (waiting while it is shown, and the messages when it
      is denied or the phone is locked), and the pairing record (`HostID`, `SystemBUID`, keys, certificates, the
      escrow bag) stored on the boot drive in `\DOS64\LOCKDOWN`
- [x] Session: `StartSession` with the stored record and TLS over the usbmux connection, on each connection of a
      paired iPhone; a phone that has forgotten the pairing (`InvalidHostID`) is paired again
- [x] `IPHETH.SYS` runs the session before it starts tethering, and chooses the configuration Linux uses for it
      (configuration 4 on a recent iPhone)
- [x] DNS through the iPhone: its own DNS server, 172.20.10.1, answers DOS64's queries, over UDP and TCP; what it
      refuses (RCODE 5) it refuses for every client, as example.com, which the iPhone's own resolver will not look up
- [x] A program to pair, list and forget iPhones, like `idevicepair` (`pair`, `validate`, `unpair`)
- [x] The User's Guide tells how to share a phone's Internet connection through its USB cable, in the network
      chapter: an Android phone, with USB tethering turned on in its settings, through `USBNET.SYS` (RNDIS or NCM, as
      the phone offers); and an iPhone, with Personal Hotspot turned on, through `IPHETH.SYS`, trusting the computer
      on the phone the first time and forgetting the pairing with the new program; the lines `CONFIG.SYS` and
      `AUTOEXEC.BAT` need, what CONFIGURE offers for them, checking the connection with `NET` and `PING`, and the
      messages when the phone is locked, the trust is denied or tethering is off; with the screens

**Exit criteria:** on real hardware, a recent iPhone with Personal Hotspot shows the Trust prompt once, then gets
DHCP, PING and DNS through `IPHETH.SYS` each time it is plugged in.

## M25. Wi-Fi

DOS64 joins wireless networks: a Wi-Fi card is a network card like any other to the stack above it, with a network to
find and join first. The kernel's 802.11 layer does scanning, joining and WPA for every Wi-Fi driver (D289); a driver
gives it frames, channels and keys. The drivers take their devices' firmware from linux-firmware, bundled with its
licenses.

- [x] Wi-Fi over USB, first: Realtek's 802.11n WLAN Adapter (`0bda:8176`, the RTL8188CUS, 802.11n at 2.4 GHz, one
      stream; seen on real hardware) in `RTL8XXXU.SYS`, ported from OpenBSD's `rtwn` and `urtwn` (ISC), with
      linux-firmware's `rtlwifi/rtl8192cufw_*.bin`: the chip brought up (chip ID, EFUSE, firmware, MAC, baseband and
      RF, calibration), channels set and frames received, the networks heard logged
- [x] The kernel's 802.11 layer (D289, D290), scanning: driver ABI 15 for Wi-Fi devices (sending and receiving 802.11
      frames, setting the channel and the receive filter), scanning (probe requests and beacons, on every channel the
      device has) and the networks heard, the system calls that list the Wi-Fi interfaces, scan and give the networks
      heard, `WIFITEST.EXE` to try them; `RTL8XXXU.SYS` on it, sending probe requests
- [x] The kernel's 802.11 layer (D289, D291), the rest: installing keys in driver ABI 15, mbedTLS's primitives in the
      kernel, the system calls that join, leave and tell the state
- [x] Joining an open network: authentication, association with the network's rates, 802.11 to Ethernet and back
      (LLC/SNAP), so that the card is an interface of the stack and gets its address by DHCP; deauthentication,
      disassociation and lost beacons; `RTL8XXXU.SYS`'s receive filter of a joined network and its data frames;
      `WIFITEST JOIN` and `WIFITEST LEAVE`
- [x] WPA2-Personal: the passphrase's PMK (PBKDF2), the 4-way handshake and the group key handshake (EAPOL-Key), CCMP
      in the layer, in software (D291)
- [x] CCMP in the device's hardware: `RTL8XXXU.SYS`'s keys in the chip's CAM (OpenBSD's `rtwn_set_key()`), through
      ABI 15's `set_key` and `delete_key`, the CCMP header and MIC as the ABI describes them
- [x] 802.11n on a joined network, in the 802.11 layer and `IWX.SYS` (D297): ABI 15 grown for it (the device's HT
      capabilities and flags, `set_peer` with the access point once associated, `get_rate`), the HT Capabilities and
      WMM elements in the association request, QoS data frames, A-MSDUs taken apart, Block Ack sessions declined at
      first and taken since (D342), and `IWX.SYS` at HT rates on 20 MHz (MCS 0 to 7, 8 to 15 on two streams) by the
      firmware's rate scaling, with the network's EDCA parameters and HT protection; tried on real hardware, an AX210
      at the 802.11ax router with `IWX.SYS /11N`, which joins it as an 802.11n router (D355; 2026-12-22: at 2.4 GHz on
      20 MHz, WPA2, from MCS 11 to MCS 15 with the short GI, 144.4 Mbit/s, no ping lost, 16 MB at 42.6 Mbit/s down and
      75.7 up)
- [x] 802.11n in `RTL8XXXU.SYS` (D289): its HT capabilities and QoS data through ABI 15's growth (D297), the
      RTL8188C and RTL8192C's firmware's rate adaptation (its H2C MACID configuration, as OpenBSD's
      `rtwn_r92c_ra_init()`, with FreeBSD's MCS and short GI), the RTL8188E's AMRR from its reports of frames sent, the
      short slot and the network's EDCA parameters; tried on real hardware, an RTL8188CUS and a TL-WN725N at an 802.11n
      router (2026-12-21: the TL-WN725N's AMRR from MCS 0 up; the RTL8188CUS's firmware at MCS 7)
- [x] 40 MHz in `RTL8XXXU.SYS` (D289, D297): the layer's 40 MHz bits and `DOS64_WIFI_PEER_40MHZ` when the network
      operates 40 MHz, `rtwn_set_chan()`'s 40 MHz path on the channel between, the transmit power of 40 MHz, the
      RTL8188E's descriptors at 40 MHz; tried on real hardware at a router of 40 MHz at 2.4 GHz, and whether the
      RTL8188C and RTL8192C's firmware sends at 40 MHz with the descriptor's 40 MHz bits (2026-12-21: both joined
      channel 1 with its secondary above, the radio on channel 3; the RTL8188CUS's firmware sends at 40 MHz with the
      bits, captured in monitor mode; the TL-WN725N's at AMRR's MCS 7 on 40 MHz, captured too)
- [x] RTS/CTS protection and the short preamble in `RTL8XXXU.SYS` (D310): the HT Operation's protection mode and the
      ERP's, as FreeBSD's `r92c_tx_protection()` (2026-12-21: a TL-WN725N on a network of 20 MHz protection and long
      preambles, its 40 MHz frames sent with the descriptor's RTS; not captured from the air)
- [x] Protection that follows the network (D317): the ERP element and the HT Operation of later beacons told to the
      device through ABI 15's `update_peer`, as D310 tells them once, when the station joins; `RTL8XXXU.SYS` follows
- [x] RTS and CTS of `RTL8XXXU.SYS` seen on the air, in a capture in monitor mode (D310): the RTL8188CUS's RTSs, 4,359
      answered by 4,048 CTSs, and a TL-WN725N's, 4,409 answered by 4,454
- [x] Block Ack sessions (D309): A-MPDUs received, their frames reordered by the layer or by the device, the access
      point's ADDBA requests accepted, as D297's layer declined them; and A-MPDUs sent. Without them a station takes a
      turn at the air for each frame: 13 Mbit/s down and 9 up through `RTL8XXXU.SYS` at MCS 7 on 40 MHz (D307)
      (2026-12-21: a TL-WN725N at 58 to 64 Mbit/s down and 23 to 27 up)
- [x] A-MPDUs sent by the RTL8188C and RTL8192C in `RTL8XXXU.SYS`, tried on real hardware (D309): an RTL8188CUS sent
      22,589 of its 22,614 frames in A-MPDUs, which the access point answered with 3,341 Block Acks; the RTL8192CU,
      of the same code, has not been tried, as there is none here
- [x] TCP's ACKs sent as frames come in over Wi-Fi, not at the 802.11 layer's next tick (D309): what the stack sends
      as it takes a frame goes once the frame is done, the host's pings answered in 3.8 ms rather than 9.5; downloads
      did not move beyond the network's noise, as their window waits on the access point's queue
- [x] 40 MHz channels for 802.11n in `IWX.SYS` (D312): its HT capabilities' 40 MHz bits, which the layer advertises
      when the network operates 40 MHz (D297), its PHY context, ADD_STA and rate scaling at 40 MHz, which D306 brought
      with 802.11ax's widths; the station back on 20 MHz, the access point told with a Notify Channel Width frame,
      when the firmware refuses the wider PHY context or finds the secondary channel busy (D342). Tried on the AX210
      with `/11N` (D355; 2026-12-22): at 5 GHz on 40 MHz, channel 44 with its secondary above, MCS 15 with the short
      GI, 300 Mbit/s, 16 MB at 175.5 Mbit/s down and 145.8 up with WPA2, 155.0 and 171.1 with WPA3. At 2.4 GHz the
      router's 40 MHz had its secondary channel under a neighbour's network, which the way back to 20 MHz took (D342),
      and its network is of 20 MHz now: 40 MHz there is the same code as at 5 GHz
- [x] WPA3-Personal: SAE (mbedTLS's elliptic curves) and protected management frames
- [x] The 802.11 layer at 5 GHz: a list of rates for each band in ABI 15, so that probe requests at 5 GHz list no
      CCK rate; a table of networks larger than 64 for each device, which a scan of both bands fills in a city (D314:
      the layer makes each band's list of ABI 15's one, which does not grow; 256 networks, the strongest when more)
- [x] Wi-Fi in `NET`: `NET SCAN` scans and lists the networks in range, one line per name with its signal, security,
      channel and band, in a lib/tui dialog that joins one (its passphrase asked for in a masked field), follows the
      join to DHCP's address, rescans and leaves, or as a table with `/LIST` or redirected output; `NET JOIN` joins
      one by its name, with `/KEY:file` or the passphrase asked for, and `NET LEAVE` leaves it; their `/?` texts and
      HELP topic; tried on real hardware, joining a WPA2 network with each adapter
- [x] Wi-Fi in `IPCONFIG`: a wireless card's network, signal and security shown with its addresses; its `/?` text and
      HELP topic
- [x] Wi-Fi in `NET.CFG`: the networks to join when DOS64 starts, with their passphrases, joined as `NET JOIN` joins
      them; its HELP topic; CONFIGURE's pages for them
- [x] The User's Guide's chapter on wireless networks: what DOS64 needs (a supported card and its driver, loaded by
      `INSTALLHW` or `CONFIGURE`), listing the networks in range with `NET`, joining one with its passphrase,
      keeping it in `NET.CFG` to join it when DOS64 starts, seeing the connection with `IPCONFIG`, leaving it, and the
      messages when a passphrase is wrong, a network is out of range or the card has no driver; with the screens, taken
      on real hardware, every network's name and address in them blurred but Claunia.com's, the network joined
- [x] Wi-Fi over USB: TP-Link's TL-WN725N (`0bda:8179`, Realtek's RTL8188EUS, 802.11n at 2.4 GHz, one stream) in
      `RTL8XXXU.SYS`, as OpenBSD's `urtwn` takes both, with linux-firmware's `rtlwifi/rtl8188eufw.bin`, tried on real
      hardware
- [x] Wi-Fi over USB: a driver for Realtek's RTL8811CU (`0bda:c811`, 802.11ac, one stream), with linux-firmware's
      `rtw88` firmware for it, `RTW88.SYS` ported from Linux's `rtw88` (D292): the chip brought up and scanning both
      bands, tried on real hardware
- [x] `RTW88.SYS` joining open and WPA2-Personal networks through the 802.11 layer: port 0 as a station of the BSSID,
      data frames by the queues of their TID at the layer's rate, protected frames passed as they are for the layer's
      CCMP (D292), tried on real hardware
- [x] CCMP in `RTW88.SYS`'s hardware: the keys in the chip's CAM (`rtw88`'s `rtw_sec_write_cam()`), through ABI 15's
      `set_key` and `delete_key`
- [x] `RTW88.SYS` at 802.11n's rates (D292, D297, D311): the firmware's rate adaptation (its general and PHY
      information, RA and media status H2C commands, its RA reports as `get_rate`), HT capabilities, QoS data by the
      queue of their TID with the network's EDCA parameters; tried on real hardware, an RTL8811CU at an 802.11n router
      at 2.4 GHz, on 40 and 20 MHz
- [x] `RTW88.SYS` at 802.11ac's rates on 40 and 80 MHz channels (D304): the layer's VHT capabilities and widths
      through ABI 15's growth, the chip tuned to the network's width, VHT's RA; tried on real hardware, an RTL8811CU at
      an 802.11ac router on 80 MHz
- [x] Aggregation in `RTW88.SYS` (D316): A-MPDUs received with the layer's Block Ack sessions (D309), their frames
      put in order by the layer, and sent with `rtw88`'s descriptor bits; tried on real hardware, an RTL8811CU at
      5 GHz on 80 MHz and at 2.4 GHz on 40 MHz
- [x] Wi-Fi on PCI Express: Intel's AX200/AX210 family (`8086:2725`, seen on real hardware), with linux-firmware's
      iwlwifi microcode, in `IWX.SYS`, ported from OpenBSD's `iwx` (D293): the AX200 and AX210 brought up (microcode,
      ALIVE, platform NVM, NVM and channels) and listening for the 802.11 layer's scan, tried on an AX210
- [x] `IWX.SYS` joins open and WPA2-Personal networks (D293): a station of the network as OpenBSD's `iwx_auth()` and
      `iwx_run()` make it, the access point's parameters read from its frames, the firmware's rate scaling, CCMP in the
      802.11 layer; tried on an AX210, with DHCP and PING through it
- [x] CCMP in `IWX.SYS`'s firmware (D313): the keys given as OpenBSD's `iwx_add_sta_key()` gives them, with
      SEC_KEY_CMD on the microcode of API 77 and ADD_STA_KEY on one without it, through ABI 15's `set_key` and
      `delete_key`; data frames sent without the layer's CCMP header, which the firmware writes; those received told
      decrypted by the RX_MPDU status, the A-MSDUs the firmware takes apart put together again for the layer's replay
      check; management frames left to the layer; `/SOFTCCMP` to leave every key to the layer. Tried on the AX210 with
      WPA3 (D342, D345) and with WPA2 (D355; 2026-12-22: the router is WPA2/WPA3, joined with WPA2 by the passphrase's
      PSK, `WIFITEST JOIN /PSK`: PSK-SHA256, the pairwise key with the management frame protection flag, no ping lost,
      16 MB at 300.5 Mbit/s down and 338.4 up at 5 GHz on 80 MHz, and at 802.11n's rates with `/11N`)
- [x] `IWX.SYS` on more cards: the AX200 (`8086:2723`), by iwx's code for it, and the `so-a0-gf-a0` microcode and
      platform NVM for the AX210s whose MAC is not the Ty one. Neither has been tried on real hardware: there is no
      such card to try them on
- [x] The regulatory country: `CONFIG.SYS`'s `COUNTRY=` code, as the kernel's NLS keeps it, mapped to ISO 3166's two
      letters and given to the 802.11 layer and its devices, which take from it the channels they may send on and those
      they only listen to; `IWX.SYS` tells its firmware with MCC_UPDATE; the world's rules when `CONFIG.SYS` names no
      country. The AX210's microcode refuses a country of the host's with every MCC source (status 4) and keeps the
      world's domain, without 6 GHz: it takes its country only from the access points of its own scans, which it tells
      with MCC_CHUB_UPDATE, and `IWX.SYS` then asks for that one, as Linux's iwlwifi does (D342, D345). So the card
      opens the bands of the country its access points name, 6 GHz's among them where it has them, not of `COUNTRY=`'s
      code (2026-12-22, D355: `COUNTRY=034` gave "ES", refused; no `COUNTRY=` gave "00", the world's rules, taken;
      either way the firmware found GB, the router's, and opened 6 GHz's 24 channels of Europe)
- [x] 6 GHz on `IWX.SYS`: networks found by the reduced neighbor reports of 2.4 and 5 GHz beacons and on the
      preferred scanning channels, ABI 15's channels told apart by their band as well as their number, 802.11ax's HE
      capabilities and the 6 GHz band capabilities in the association, WPA3 alone as 6 GHz allows; the scan by the
      firmware (OpenBSD's `iwx_umac_scan()`), with a call for a device that scans by itself, delivering what it hears
      and saying when it is done (2026-12-22: the AX210's 6 GHz channels were never read, its device entries lacking
      iwx's `uhb`, D342; read now, but the microcode's domain 00 has no valid one, D342. D345: the firmware's scan,
      `scan` and `scan_status` in ABI 15, from which the AX210 learnt the country and opened 6 GHz; joined at 6 GHz on
      160 MHz with WPA3 in the VM, no ping lost, 16 MB at 28.1 Mbit/s down and 11.2 up)
- [x] `IWX.SYS` after the AX210's first 802.11ax run (D342): the protected management frames its firmware decrypts
      handed on (`DOS64_WIFI_DEVICE_MGMT_DECRYPT`), the access point's Block Ack sessions taken with A-MPDUs received
      (`/NOAMPDU` to decline them), 2.4 GHz's busy secondary channel left for 20 MHz, stalls and latency logged.
      Tried on the AX210 in a VM (D342): the ADDBA requests accepted, the Block Ack sessions ended before the
      station goes, the firmware started again after an error, no ping lost, 16 MB at 50.9 Mbit/s
      down and 17.0 up at 5 GHz, and at 2.4 GHz the 4-way handshake on 20 MHz and 32.6 down and 12.2 up
- [x] A-MPDUs sent by `IWX.SYS` (D355): a queue for each TID of QoS data, made at its first frame, in which the
      firmware, whose rate scaling manages aggregation itself, asks the access point for the Block Ack session and
      sends A-MPDUs, the pairwise key with the management frame protection flag so that it protects its ADDBA request;
      TX responses and compressed Block Ack notifications free the queues, removed before the station. The layer's own
      sessions, as `iwx_sta_tx_agg_start()` takes net80211's, failed: the firmware kept the access point's answers.
      Tried on the AX210 (2026-12-22): 16 MB up at 332.7 Mbit/s with WPA3 at 5 GHz on 80 MHz, 17.6 with `/NOAMPDUTX`,
      and 112.4 at 2.4 GHz on 20 MHz, 15.5 without; some 22,000 frames a transfer sent in A-MPDUs, 94 to 98 % of them
      acknowledged at their first try; the downloads rose too, the TCP ACKs aggregated: 290.2 Mbit/s where 60.1 came

**Exit criteria:** on real hardware, each of the adapters lists the networks in range, joins a WPA2 and a WPA3
network from `NET` and from `NET.CFG` when DOS64 starts, gets an address by DHCP and answers PING; `IPCONFIG` shows
the network joined.

---

## M26. Claunia's Rapid BASIC

Claunia's Rapid BASIC, `RBASIC.EXE`, is a clone of QBasic 1.1 with all its features: the language, its IDE and its
debugger. It also compiles programs to executables. `QBASIC.COM` only runs `RBASIC.EXE`, so that `QBASIC` starts it,
as the user asked. Its sources live in `apps/rbasic/`, and its unit tests in `tests/unit/rbasic/` compile them from
there (D154). Like the rest of DOS64 it is written from documentation and observed behaviour, compared with QBasic 1.1
from the MS-DOS 6.22 reference media; QBasic's code is never used.

### Design

- [x] A decision that revisits D017 and the exclusion of `QBASIC` in M17: RBASIC replaces it, and `QBASIC.COM` runs
      `RBASIC.EXE`; update M17's exclusions to match (D318)
- [x] A decision on how RBASIC runs and compiles programs (D319): the form a program takes once parsed (tokens or a
      tree, as QBasic checks each line when it is typed), the interpreter that runs it, and the compiler's back end (its
      own x86-64 code and PE32+ writer with the runtime linked in, so that it needs no SDK, or LLVM through the SDK's
      clang and lld)

### Language

- [x] Lexer and parser for QBasic 1.1's language: line numbers and labels, keywords, type suffixes (`%`, `&`, `!`, `#`,
      `$`), `DEFINT` and the other `DEFtype` statements, constants, and every statement and function; syntax errors with
      QBasic's messages; unit tested (D320)
- [x] Values and variables: INTEGER, LONG, SINGLE, DOUBLE, variable and fixed-length STRING, user types with `TYPE`,
      `DIM` and `REDIM` with bounds, `$STATIC` and `$DYNAMIC` arrays, `ERASE`, `SHARED`, `STATIC` and `COMMON`;
      QBasic's rules for numeric conversion, overflow and rounding; unit tested (D321, D323)
- [x] Control flow: `IF` in one line and in blocks, `SELECT CASE`, `FOR`, `DO` and `WHILE` loops, `GOTO`, `GOSUB` and
      `RETURN`, `ON ... GOTO` and `ON ... GOSUB`, `SUB` and `FUNCTION` with their parameters by reference and by value,
      recursion, `DEF FN`, `DECLARE`, `END`, `STOP` and `SYSTEM`; unit tested (D323)
- [x] Strings and numbers: every string and math function (`MID$` as a statement too, `INSTR`, `LTRIM$`, `STR$`,
      `VAL`, `HEX$`, `OCT$`, `MKI$` and `CVI` and the other conversions, `RND` and `RANDOMIZE` as QBasic computes
      them), and `PRINT USING`'s formats; unit tested
- [x] Errors and events: `ON ERROR GOTO`, `RESUME`, `ERR`, `ERL`, `ERROR`, QBasic's error numbers and messages, and
      event trapping with `ON TIMER`, `ON KEY`, `ON PLAY`, `ON COM`, `ON STRIG` and `ON PEN`, checked between
      statements; unit tested

### Console, files and devices

- [x] Text screen: `PRINT`, `INPUT`, `LINE INPUT`, `INKEY$`, `INPUT$`, `LOCATE`, `CSRLIN`, `POS`, `COLOR`, `CLS`,
      `WIDTH` (40 and 80 columns, 25, 43 and 50 lines), `VIEW PRINT`, `SCREEN` as a function, and the function key line
      with `KEY`; a console in memory, unit tested against the screens QBasic 1.1 showed (D324)
- [x] The console on DOS64: its visible text page and cursor (the cursor's shape from `LOCATE`, a block while the line
      editor inserts) shown on DOS64's text screen; its keyboard callbacks on DOS64's keyboard (with `Ctrl+Break`), the
      code page's fonts given to it for the graphics modes (D328)
- [x] The rest of the console on DOS64: its clock and beep callbacks proven once `DATE$`, `TIME$`, `SLEEP` and `BEEP`
      run in the interpreter (written in D328), the visible page in the IDE's output screen, and `SLEEP` woken by
      trapped events as well as keys
- [x] The IDE's output screen writes "Press any key to continue" on the visible page, as QBasic 1.1 does: after
      `SCREEN 0, , 1, 0` or `SCREEN 7, , 1, 0` it goes to the active page today and does not show
- [x] The music plays while a program waits: `SOUND 440, 18.2` followed by `SLEEP 2` sounds for a second on QBasic
      1.1 and not at all on DOS64, as the interpreter advances the music only at statements and in trapping waits
- [x] `SCREEN`'s colour switch passed to the console, `rbs_screen_switch()`, so that `SCREEN 0, 0` and
      `SCREEN 0, 1` set the text mode up again as QBasic does (D324)
- [x] Files: `OPEN` in every mode (`INPUT`, `OUTPUT`, `APPEND`, `RANDOM` with `FIELD`, `GET` and `PUT`, `BINARY`),
      `LOCK` and `UNLOCK`, `SEEK`, `EOF`, `LOF`, `LOC`, `FREEFILE`, `WRITE #`, `KILL`, `NAME`, `FILES`, `MKDIR`,
      `CHDIR`, `RMDIR`, `SHELL`, `ENVIRON`, `COMMAND$`, and the devices `CONS:`, `SCRN:`, `KYBD:`, `LPT1:` and
      `COM1:` with its options; long file names where DOS64 takes them; unit tested where no device is needed (D325)
- [x] Files and devices on DOS64: `io/files.h`'s callbacks with `libdos64` (files, directories, `FILES`, `SHELL`),
      `SCRN:` and `KYBD:` on the screen part, `CONS:`, and the printer and serial ports through their drivers (written
      in D328, to be tested once the file statements run in the interpreter)
- [x] Time: `DATE$`, `TIME$` as functions and statements, `TIMER`, `SLEEP`; over the console's clock and keyboard
      callbacks, unit tested against QBasic 1.1 (D324)

### Graphics, sound and hardware

- [x] Graphics modes: `SCREEN` 1, 2, 7, 8, 9, 10, 11, 12 and 13 in memory, with `PSET`, `PRESET`, `LINE` with boxes
      and styles, `CIRCLE` with arcs and aspect, `PAINT` with tiles, `DRAW`'s language, `GET` and `PUT` with QBasic's
      array layout and its actions, `POINT`, `VIEW`, `WINDOW`, `PMAP`, `PALETTE`, `PALETTE USING` and `PCOPY` with
      the screen pages, pixel for pixel as QBasic 1.1 draws them; unit tested on surfaces in memory (D322)
- [x] Graphics modes shown on DOS64's graphics surfaces (D021): the visible page and its palette, `SCREEN` 10's
      blinking, and text written in the graphics modes (D328)
- [x] Sound: `BEEP`, `SOUND` and `PLAY`'s music language, in the foreground and the background, with `PLAY(n)` and
      `ON PLAY`'s count, as a stream of tones and silences on QBasic's music clock; unit tested (D325)
- [x] Sound through the kernel's beeps and the mixer (D163, D167): the sound part's output and its clock on DOS64 (D328)
- [x] Hardware: `PEEK`, `POKE`, `DEF SEG`, `VARPTR`, `VARSEG`, `SADD`, `BLOAD` and `BSAVE` on a model of the
      memory DOS programs know (the BIOS data area, the text and graphics memory at A000h and B800h, the program's
      own variables), `INP`, `OUT` and `WAIT` on the ports QBasic programs use (the palette, the PC speaker, the
      keyboard), `STICK` and `STRIG` on the joystick, `PEN`, and `CALL ABSOLUTE`'s 16-bit machine code, or an
      explanation where it cannot run; unit tested against QBasic 1.1 (D327)
- [x] The hardware model in the interpreter: those statements and functions lowered to `hw/hw.h`'s calls, the
      variables' blocks given to `VARPTR`, `VARSEG` and `CALL ABSOLUTE` and released with their storage, the string
      space's origin in DGROUP, `rbhw_graphics_used` after the graphics statements and `rbhw_poll` at the marks for
      `ON STRIG`; and on DOS64 its callbacks (the clock, the keyboard's flags and scan codes, the joystick, the mouse,
      the speaker) and `rbhw_rgb` for the colours shown (D327)

### IDE

- [x] The editor in QBasic's look, on `lib/tui`: the menus and dialogs, the View and Immediate windows and the split
      view, each `SUB` and `FUNCTION` in its own view and the `SUBs` list (F2), keywords put in capitals and lines
      checked as they are typed, the clipboard, Find and Change, the output screen (F4), and the mouse (D330)
- [x] Syntax colouring in the editor (D329): each line coloured by the front end's tokens as it is typed and listed
      (keywords, functions, operators, numbers, strings, comments and metacommands, labels and line numbers, names, and
      a line with a syntax error), with colours chosen in Options, Display, beside QBasic's for normal text, the current
      statement and breakpoints, and saved with the other options; off with `/B`, `/NOHI` and in the dialog (D330)
- [x] EDIT's highlighting with RBASIC's scheme (D329): the classes of functions, operators and labels in its
      definition files, the default colours of each class in one table of `lib/tui` that RBASIC's editor uses too,
      the Colors dialog naming the classes as RBASIC's does, and BASIC.SYN with QBasic's keywords, functions and
      operators as RBASIC's front end knows them
- [x] Files: New, Open, Save, Save As and Print, programs in QBasic's text format and the files it saves, and the
      `/RUN`, `/EDITOR`, `/B`, `/G`, `/H` and `/NOHI` switches (D330)
- [x] `/MBF`: `MKS$`, `MKD$`, `CVS` and `CVD` in Microsoft's binary format, in the interpreter and in compiled programs
      (D321): `RBASIC /MBF` for the programs the IDE runs, `RBASIC /EXE /MBF` for compiled ones
- [x] The statements QBasic 1.1 has that RBASIC refused, measured on QBasic (D339): `IOCTL`, `IOCTL$` and `FILEATTR`,
      `ERDEV` and `ERDEV$`, `SETMEM` and the far heap's paragraphs in `FRE(-1)`, user events kept unavailable as
      QBasic keeps them, String space corrupt after a `POKE` into a string, `CLEAR`, `RUN`, `RUN file$` and `CHAIN`
      with `COMMON`, each with its suite program and its reference examples run
- [x] `CHAIN` and `RUN file$` in the IDE and `RBASIC /RUN`: `ide/run.c` gives `rbi_host`'s `load`, which loads the
      file into the editor as QBasic does, checks it and gives its IR, and shows the chained program's statements
      (`rbi_program()`) for its errors and its debugger (D339, D340)
- [x] The language reference, one source for the help and the manual (D333): a topic for each keyword with its
      syntax, its details, its errors and an example run by the unit tests, the contents, an index, the keywords by
      task, the keys, the error messages, the scan codes and the characters, and how RBASIC differs from QBasic 1.1;
      written for RBASIC, not copied; `RBASIC.HLP` beside `RBASIC.EXE`, the manual's Language Reference chapter, and
      `help/help.h`, which finds a topic by name or by the word under the cursor, lays it out with its links and keeps
      the way back
- [x] Help on the language in the IDE, as QBasic's help window: `help/help.h`'s topics drawn in the help window with
      their links, `F1` on a keyword and on a link, `Shift+F1`, `Alt+F1`, `Ctrl+F1`, Tab and the Help menu (D336)

### Debugger

- [x] Running: Start, Restart and Continue (F5), the program's screen while it runs and for F4, "Press any key to
      continue", `Ctrl+Break`, `STOP`, and errors shown in the editor at their statement, highlighted as the current
      statement (D330)
- [x] Stepping: Step (F8) and Procedure Step (F10), Trace On, Set Next Statement, breakpoints (F9) and clearing them,
      on the running machine's hook (D330, D336)
- [x] Edit and continue: a stopped program edited goes on where it stopped when its variables can be kept, as QBasic
      1.1 does after most edits, and asks before an edit that must start it again (D340)
- [x] The Immediate window runs statements in the stopped program's context, as QBasic's does (D336)

### Compiler

- [x] RBASIC's runtime: the library a compiled program links, sharing its code with the interpreter (strings, numbers,
      files, the screen, graphics, sound and the hardware model), built in `apps/rbasic/` (`RBRT.OVL`, D331)
- [x] The hardware model in compiled programs, once the interpreter runs its statements: `rbhw_poll` at the marks of a
      program with `ON STRIG`, and whatever the interpreter's frames and statement marks gain for it, in the runtime's
      frames and marks (`comp/crt.c`, D332)
- [x] Code generation and linking as the design decision says, from the parsed program to a native DOS64 program
      (D019) that behaves as the interpreted one, with the error and event handling it uses (D331)
- [x] Make EXE File's command line switch, `RBASIC /EXE [/D]`, with the options QuickBASIC offers that apply (error
      checking, event trapping, a stand-alone program) (D331)
- [x] Make EXE File in the IDE's Run menu, its dialog with `/D`'s option, calling `rbx_make_exe_file()`, and the
      programs' `COMMAND$` in the IDE: Run, Modify COMMAND$ and the words after the file on RBASIC's command line (D336)

### QBASIC and testing

- [x] `QBASIC.COM` in `\DOS64`, which runs `RBASIC.EXE` with its command line, and the HELP topics of both with their
      `/?` text (D328)
- [x] A suite of BASIC programs in `tests/`, each with the output it must give, measured on QBasic 1.1 under MS-DOS
      6.22, run by the interpreter on the host in the unit tests and compiled in LEMU
- [x] LEMU scenario: open a program in the IDE, edit it, run it, stop at a breakpoint, step through it, change a
      variable in the Immediate window, and compile it to an executable that runs from the prompt

### Documentation

- [x] RBASIC's manual in AsciiDoc, made into a PDF in Open Watcom's documentation's style (M22's look and feel): the
      IDE and the debugger, running and compiling programs, the language with each statement and function as a
      reference entry (its syntax, its description, what it gives back, its errors and an example), the error
      messages, and how RBASIC differs from QBasic 1.1 where it does; built with DOS64 so that it follows the code, and
      in DOCS.PKG with the rest (M22)

### The example

- [x] An artillery game written in RBASIC, `TANKS.BAS`, as the example of what RBASIC does: two tanks, two players or
      one against the computer, on hills drawn anew each round, taking turns to give their gun's angle and power, the
      shell flying under gravity and the wind shown by a flag, the ground cratered where it lands and a tank hit
      blown up, with sound and a score kept over the rounds. Its own game in the genre, not a recreation of another:
      its graphics (`SCREEN 12`, `LINE`, `CIRCLE`, `PAINT`, `DRAW`, `GET` and `PUT`), sound (`PLAY` and `SOUND`),
      keyboard and mouse input, `SUB`s and `FUNCTION`s, user types and arrays show the language's basic abilities. It
      comes with RBASIC, beside its help, runs in the interpreter and compiled, and is commented as a program to learn
      from; a LEMU scenario plays a round

**Exit criteria:** the test suite gives the same output in RBASIC's interpreter, in its compiled programs and in QBasic
1.1 in the VDM, the graphics and sound programs draw and play as QBasic's do, and `QBASIC` opens RBASIC's IDE, where a
program is written, debugged and compiled to an executable that runs; `TANKS.BAS` plays a round, interpreted and
compiled.

---

## M27. More USB devices

USB devices beyond the keyboards, mice, hubs and Bulk-Only disks of M11: faster disks, sound, game controllers, and
the isochronous transfers that sound needs.

- [ ] USB HID: find why some devices time out on their first interrupt transfer (seen with keyboard `2109:8888` and
      mouse `258a:1007` behind hubs on real hardware), though they work afterwards. The log of the time named the device
      context's index, not the endpoint: "endpoint 1" was endpoint 0, a control request, as interrupt transfers are
      never waited for; after their configuration these devices get only HID's class requests (SET_PROTOCOL, SET_IDLE)
      and a mouse its report descriptor. Fixed since, without the hardware to prove it: endpoint 0 left halted after any
      error but a stall, so that every later request timed out (xHCI); a timed-out transfer on a halted endpoint not
      cancelled; no CLEAR_TT_BUFFER after a request through a transaction translator failed; MTT claimed for hubs whose
      translators a port were never selected. Then tried on the real machine, its USB controller passed through to a KVM
      machine with both devices behind the same hubs: both work from their first report, the keyboard's Caps Lock light
      too. `2109:8888` is the firmware interface of VIA's hub chip in a monitor's hub, labelled a boot keyboard but with
      no keys in its reports, which answers no boot request: it is now left alone, as Linux leaves it. The mouse's very
      first request, GET_DESCRIPTOR of 64 bytes at the default address through the Genesys hub's single transaction
      translator, went unanswered for 2 s, and the next try worked, because the mouse was not ready 10 ms after its
      port's reset (the specification's minimum): it answers at once after 40 ms and after 50, which Linux waits, and
      every port now waits 50 (D351). Three runs on the real machine since: both devices answer every request from the
      first. Left: one run with hands on both devices, to see their first reports with this kernel
- [x] USB Attached SCSI (UAS) driver for USB mass storage, alongside Bulk-Only Transport
- [x] USB mass storage quirks from Linux's lists of unusual devices (`unusual_devs.h`, `unusual_uas.h`), generated
      into the driver's table when the kernel is built: UAS set aside for Bulk-Only, capacities one block too many,
      transfer sizes, single units, commands the devices mishandle, forced subclasses and transports; logged when they
      apply
- [x] A user's own USB mass storage quirks, as Linux's `usb-storage.quirks=VID:PID:flags`: a setting (in `LOADER.INI`
      or `CONFIG.SYS`, decided in the decision log) that adds or replaces a device's quirks, with its CONFIGURE page,
      its HELP topic, and a LEMU scenario giving QEMU's `usb-uas` and `usb-storage` quirks by it (LOADER.INI's
      `usb-storage.quirks=`, D346; `tests/lemu/m27-usb/quirks.sh`)
- [x] USB isochronous transfers on xHCI, EHCI, OHCI and UHCI, which every host driver refuses today: a stream of
      transfers queued ahead, one each (micro)frame, with their lengths and status given back; the USB audio driver
      and M28's headset microphones need them (D347)
- [ ] EHCI's siTDs with a full speed isochronous device behind a USB 2 hub, on a real EHCI controller, as QEMU's EHCI
      runs no siTDs; and USBAUDIO.SYS's UAC 2 and feedback with real devices (done: a Sound BlasterX G5, UAC 2 and
      asynchronous with feedback, on a real xHCI given to DOS64 with VFIO, heard steady). Proven: EHCI's iTDs, with a
      real high speed device passed through to QEMU's EHCI (a Logitech StreamCam's microphone, UAC 1, 48 kHz stereo,
      196 bytes each millisecond): 5 s recorded whole, no frame lost, no gap, click or packet repeated; and
      USBAUDIO.SYS's recording, with a real USB headset's microphone (D356, D357)
- [ ] USB audio devices: the USB Audio Class 1 and 2 (headsets, speakers, microphones and sound cards), their playback
      and capture streams as output and input devices of the kernel's mixer (D163) at the rates and formats they take,
      their volume and mute through their feature units, plugged in and out at any time; chosen with MIXER like any
      other, so that native programs and the VDM's sound cards play and record through them as through HDA and AC97
      (M16); its HELP topic and a LEMU scenario with QEMU's `usb-audio`, heard with LEMU's sound tool. Written (D348):
      USBAUDIO.SYS, its HELP topic, the scenario in `tests/lemu/m27-usb`, which plays on xHCI, OHCI, UHCI and EHCI's
      companions with its volume, mute and hot-plugging. On a real UAC 1 headset (Generalplus 1B3F:2008, full speed,
      passed to QEMU's xHCI): playing without underruns, recording at 48 and 44.1 kHz with no frame lost and the
      microphone's gain following MIC up to the unit's maximum (D356, D357), MIXER choosing it over an HDA card as the
      output and input, and unplugging and plugging it again while playing and in the VDM. The VDM plays through it
      (D364): Wolfenstein 3D's music and Sound Blaster effects reached QEMU's `usb-audio` and the headset, with and
      without KVM. A UAC 2 device, asynchronous with feedback (Creative Sound BlasterX G5 041E:3243, high speed, 24 bits
      at 48 kHz, a packet each 4 microframes, a clock selector), passed to QEMU's xHCI: found, set up and fed a
      clean, unbroken stream, the bus's packets as Linux's, but heard with holes that follow QEMU's isochronous
      buffering, which gives the real controller its packets only just in time; Linux plays it steadily. On real
      hardware, artemisa's chipset xHCI (AMD 500 series) given to DOS64 with VFIO, the G5 behind two hubs: 8 s at
      48 kHz and 8 s at 44.1 kHz with no underrun, heard perfectly steady. Left: a listener's word that the VDM's
      sound is heard in the headset
- [x] Joysticks and gamepads: a kernel joystick interface (each device's axes, buttons and hats, and a system call
      for programs, decided in the decision log), USB HID joysticks and gamepads read from their report descriptors,
      Xbox controllers' own protocol (not HID), and the VDM's game port (port 201h and INT 15h AH=84h) fed from the
      first one; a `JOYSTICK` program to see and calibrate them; their HELP topics, and a LEMU scenario with a USB
      gamepad passed through to QEMU, which has none of its own
      - Written (D349): the kernel's interface and its calls (0x0640 to 0x0643), HID joysticks from their report
        descriptors, the Xbox 360 protocol and GIP, the VDM's game port, `JOYSTICK` with `JOYSTICK.INI` and
        CONFIGURE's page, tested on the host and, without a device, in `tests/lemu/m27-usb/joystick.sh`. Proven with
        a real Xbox Series controller (`045E:0B12`, GIP) passed through to the VM: JOYSTICK follows its sticks,
        triggers and buttons, and Wolfenstein 3D's player walks, turns and fires with it through the game port, as a
        Gravis GamePad of four buttons
- [x] Joysticks: a wired Xbox 360 controller (`045E:028E`), a USB HID gamepad and the Xbox Series controller proven on
      real hardware, passed through to the VM: the Xbox 360 controller is taken with its own protocol (6 axes, a hat, 11
      buttons), the DualSense (`054C:0CE6`) from its report descriptor (6 axes, a hat, 15 buttons, its buttons in Sony's
      order), the Xbox Series controller (`045E:0B12`) with GIP; JOYSTICK follows them, and each plays Wolfenstein 3D as
      a Gravis GamePad of four buttons through the game port
- [x] A driver for the USB Ethernet adapter `0fe6:9700`, the CoreChip SR9700 (full speed, 10 Mbit/s half duplex,
      Linux's `sr9700`, a relative of Davicom's DM9601), beside the other USB network adapters' in
      `drivers/net/usbnet`: its registers through vendor control requests, its MAC address, its link and its frames'
      headers on the bulk endpoints; its HELP topic, and INSTALLHW's entry for it. `SR9700.SYS` (D139), with unit tests
      on a fake of the chip, proven on a real adapter passed through to a KVM machine: the link at 10 Mbit/s, an address
      by DHCP, and PING of the router (20 of 20, and 10 of 10 of 1400 bytes) and of a name through DNS
- [x] USB graphics tablets: HID digitizers (usage page 0Dh: the pen's position, in range, tip, pressure, tilt, barrel
      buttons and eraser) read from their report descriptors, and Wacom's own protocol for the tablets that are not
      HID's, such as QEMU's `usb-wacom-tablet` (a PenPartner); the pen moving the mouse's pointer absolutely, its tip
      the left button, for native programs and the VDM, and a DOS64 call giving programs the pen's pressure, tilt and
      buttons; their HELP topic, and a LEMU scenario with `usb-wacom-tablet`

**Exit criteria:** the keyboard and mouse that timed out behind hubs work from their first report; a UAS disk is read
and written faster than through Bulk-Only Transport; QEMU's `usb-audio` plays and records through the mixer, in
native programs and in the VDM; a USB gamepad passed through to QEMU moves a DOS game's player through the game port;
an SR9700 adapter gets an address by DHCP and answers PING on real hardware; QEMU's `usb-wacom-tablet` moves the
pointer and draws with its pen's pressure.

---

## M28. Bluetooth

DOS64 talks to Bluetooth devices through the controllers built into laptops and the USB dongles, which are USB
devices of Bluetooth's own class (HCI over USB). Paired devices are kept, and come back by themselves: a keyboard or a
mouse switched on again, or back in range, reconnects with no command, and so does the computer to its headphones
when DOS64 starts. Keyboards and mice reach the kernel's keyboard and mouse as USB ones do, so the access aids and the
VDM see them alike; gamepads reach the joystick interface once M27's joystick task has made it; headphones and
speakers are audio devices of the kernel's mixer (D163). QEMU has no Bluetooth controller: the scenarios pass a real
controller through to the VM, and the exit criteria are on real hardware.

- [x] The design, decided in the decision log: the layers (the USB transport, HCI, L2CAP, SDP, ATT and GATT, SMP),
      BR/EDR and LE, which of them are in the kernel and which are loadable drivers, where the paired devices' keys
      are kept (a file in `\DOS64`, so that they survive a restart), how devices are told apart once paired (LE's
      resolvable private addresses through their IRKs), and the system calls a program uses to scan, pair and forget
      (D358)
- [x] The USB transport: controllers of Bluetooth's USB class (E0h/01h/01h), HCI commands on the control endpoint,
      events on the interrupt endpoint, ACL data on the bulk endpoints; a controller plugged in or out at any time
      (D359: written, with commands, events and hot-plugging proven on a CSR8510 dongle; D370's ACL data carried both
      ways on its bulk endpoints to and from a DualSense)
- [x] Firmware: Intel's controllers (such as `8087:0032`, AX210's) load linux-firmware's `ibt-*` files before they
      answer, and Realtek's theirs; the files are bundled with their licenses, as M25's Wi-Fi drivers bundle
      iwlwifi's
      (D377: vendors' setups registered by loadable drivers through the driver ABI, a controller that needs one left
      alone until it has run; BTINTEL.SYS proven on artemisa's AX210 through VFIO: reset to its bootloader, it took
      `ibt-0041-0041.sfi` in 1.2 s and its `.ddc`, booted, and was set up as Bluetooth 5.4, scanning, off and on.
      BTRTL.SYS is written from FreeBSD's rtlbtfw and tested on the host on linux-firmware's `rtl_bt` files of both
      formats; no Realtek controller was at hand to try it on)
- [x] HCI and L2CAP: the controller reset, its address and features read, inquiry and LE scanning, connections made
      and taken, L2CAP channels over them, for BR/EDR and LE
      (D359: the reset, the address and features read, inquiry and LE scanning, with names from extended inquiry
      responses, advertising data and remote name requests, and kinds from classes of device and appearances, are
      done; LE scanning proven on a CSR8510 dongle, inquiry run but with no device discoverable around. D370:
      connections and L2CAP's channels for BR/EDR and LE are written, the controller's buffers read and Create
      Connection and LE Create Connection run on the dongle to addresses no device has, ending in the page timeout and
      a cancel. On BR/EDR, proven with the self test of TESTING.md on the dongle and a DualSense in pairing mode: the
      connection made, L2CAP's information request and an echo answered, a channel to SDP opened and configured
      (MTU 1024 both ways), a ServiceSearchAttributeRequest answered, the channel closed and the link let go. On LE,
      with an iPhone advertising from LightBlue, at its resolvable private address: the connection made as central
      (interval 50 ms), ATT's MTU exchanged on its fixed channel (247 bytes), the phone's own GATT discovery received,
      and the link let go. A connection taken: the DualSense calling DOS64 by itself (D376). LE's credit-based
      channels are proven on the host, no device here opening one)
- [x] Pairing and bonding: Secure Simple Pairing (numeric comparison, passkey entry for keyboards, Just Works) on
      BR/EDR, LE Secure Connections and legacy pairing through SMP; the link keys, LTKs and IRKs kept
      (D371: SMP's cryptography, P-256 with the public key checked, SMP's commands, the method chosen, the key file
      and private addresses resolved are written and checked against the specification's sample data on the host;
      the pairing state machines over L2CAP and HCI's pairing events, and the file read and written by the kernel,
      are left. D374: BR/EDR's Secure Simple Pairing through the controller's events, LE pairing as the central
      (legacy and Secure Connections, every method), encryption with the keys kept, BLUETOOTH.INI read and written at
      safe points and the calls 0665h to 0669h are written; SMP proven on the host against a peripheral written from
      the specification and its sample data, the setup and the key file on a CSR8510 dongle. On real devices, with the
      dongle: a DualSense paired over BR/EDR (Just Works) and connected again with its link key; an iPhone paired over
      LE Secure Connections (numeric comparison, authenticated), its IRK and identity address kept, and connected again
      by its identity address, its private address resolved, encrypted with its LTK. A passkey typed on a keyboard and
      LE's legacy pairing are proven on the host, against a peripheral written from the specification, no device here
      using them)
- [x] `BLUETOOTH`: scans and lists the devices around with their names and kinds, pairs one (showing the passkey a
      keyboard must type, or the number to compare), lists the paired ones and whether they are connected,
      connects, disconnects and forgets them, and turns the controller on and off; its HELP topic
      (D359: the list of controllers, ON, OFF and SCAN, with its HELP topic, `/?` and the User's Guide's chapter,
      proven on a CSR8510 dongle; PAIR, a list of the paired devices, CONNECT, DISCONNECT and FORGET come with
      pairing, on the system calls D358 numbers 0665h to 0669h. D374: PAIR (the number compared, the passkey shown or
      typed), PAIRED, CONNECT, DISCONNECT and FORGET written, with their HELP and the User's Guide, and run on the
      dongle against made-up bonds and addresses no device has; with a DualSense and an iPhone: PAIR (Just Works, and
      the number compared), PAIRED, CONNECT, DISCONNECT and FORGET. Left: the passkey a keyboard types, with a real
      keyboard. D376: a device paired with no scan before gets its name and kind as it connects, from its remote name,
      class of device, HID record or GATT name and appearance, seen with the Razer headset paired with /BR and no
      scan, listed with its name and as a headset. The passkey a keyboard types is tested on the host only: the
      user's only keyboard pairs Just Works, and the task is ticked as the user decided)
- [x] Reconnecting by itself: the controller listens for paired BR/EDR devices that call back (keyboards and mice
      do), scans in the background for paired LE devices' advertising, and calls the paired audio devices when DOS64
      starts and when they come back in range; a device that goes away is let go cleanly (its keys and buttons up)
      (D376: page scan while BR/EDR devices are paired, only they answered, authenticated if they do not ask; LE's
      passive background scan while an LE device paired is not connected, giving way to BLUETOOTH SCAN, and a
      paired device heard advertising, by its address, identity or RPA, connected to and encrypted, tried again later
      when it does not answer; devices that go have their keys, buttons and joysticks released; the decisions tested
      on the host, page scan and the background scan run on a CSR8510 dongle with made-up bonds. A DualSense, switched
      off and its PS button pressed, called DOS64, was answered, looked at DOS64's SDP records, was encrypted with its
      link key and came back as a joystick with no command. An Xbox Wireless Controller over LE, switched off and on,
      heard in the background scan, connected, encrypted with its LTK and a joystick again; a Razer Kraken Kitty V2 BT
      switched off and on in the middle of a tone, let go cleanly and called again by BTAUDIO.SYS, its stream back
      with the program still playing; and the audio devices called as DOS64
      starts, which BTAUDIO.SYS does as it loads)
- [x] Keyboards and mice over BR/EDR: the HID profile's control and interrupt channels, the boot protocol, and report
      descriptors read with the USB HID code's parser, into the kernel's keyboard (with its LEDs) and mouse
      (D373: SDP's client, with continued responses and a HID record's report descriptor, PSMs and flags, and HIDP's
      messages, with input reports decoded by lib/usb's parser, are written and tested on the host, with a DualShock
      4's record and reports; left: the SDP query and the two channels over L2CAP, SET_PROTOCOL and the LEDs' output
      report, and the reports fed to the kernel's keyboard and mouse as USB's HID feeds them. D376: the SDP query
      after encryption, the channels opened or taken from a device that calls, SET_PROTOCOL for boot devices only,
      keyboards in the report protocol through lib/usb's new keyboard parser with their LEDs, mice and joysticks;
      tested on the host, built and run on the dongle without a device; the same HID session proven with the
      DualSense over BR/EDR. Ticked without a BR/EDR keyboard or mouse, which the user does not have)
- [x] Keyboards and mice over LE: HID over GATT, with the ATT and GATT client it needs (services, characteristics,
      notifications), into the same keyboard and mouse
      (D373: ATT's PDUs, GATT's client procedures and HID over GATT's discovery and set-up (Report Map, reports and
      their references, Protocol Mode, HID Information, battery, notifications) are written as state machines without
      a transport and tested on the host against a GATT server's attribute table; left: running them over LE's ATT
      channel once L2CAP and SMP come, retrying after pairing on an authentication error, and the reports fed to the
      kernel's keyboard and mouse. D376: HID over GATT run on the ATT channel once encrypted with the LTK, started
      again after encryption on an authentication error, the PnP ID, name and appearance read, notifications fed to
      the same keyboard, mouse and joysticks. Proven with a real keyboard and trackpad in one ("Bluetooth Keyboard",
      04E8:7021) on the CSR8510: paired Just Works, a keyboard and a mouse of 5 buttons and a wheel, typing at the
      prompt, and the trackpad moving and clicking in EDIT)
- [x] Gamepads: HID gamepads over both, into the joystick interface, and the ones whose reports are their own, such
      as Sony's DualShock 4 and DualSense, and Xbox's wireless controllers, each as a task when it is taken on
      (D376: HID gamepads over both into the joystick interface; the DualSense and DualShock 4 decoded from their short
      and full reports, the full one asked for, the light bar and player light set; the Xbox Wireless Controller over
      LE through HID over GATT and its standard report map. A DualSense over BR/EDR, paired with a CSR8510 dongle: a
      joystick of 6 axes, a hat and 15 buttons, its full reports, its sticks, triggers and buttons as over USB in
      JOYSTICK, its light bar blue and player light 1. An Xbox Wireless Controller over LE (045E:0B13), paired with LE
      Secure Connections: HID over GATT's report map of 283 bytes, a joystick of 6 axes, a hat and 15 buttons, its
      sticks, triggers and buttons right in JOYSTICK, its battery read)
- [x] Headphones and speakers: A2DP's AVDTP signalling, an SBC encoder, and the stream as an output device of the
      kernel's mixer, chosen with MIXER like any other; the volume through AVRCP's absolute volume
      (D372: the SBC encoder, in integers, every mode, proven by the tests' own decoder, itself proven on FFmpeg's
      frames, at 58 to 68 dB for sines in joint stereo at bitpools 35 and 53; AVDTP's signalling, fragmentation, SBC's
      configuration chosen from a sink's and the media packets; AVRCP's absolute volume packets; all pure, in
      `drivers/audio/btaudio`, host tested. D378: BTAUDIO.SYS written, over a driver ABI that gives loadable drivers
      the paired devices, connections and L2CAP channels: each paired headphones, headset or speaker (or other sink, by
      SDP) an output device of the mixer at 48 kHz, connected ahead, AVDTP's stream set up, started and suspended with
      the mixer (a state machine host tested as initiator and acceptor), SBC packets at the kernel's clock's pace,
      dropped on the controller's flow control, AVRCP's absolute volume both ways, a device gone let go and called
      again; on a CSR8510 dongle it loads, waits with no sink paired, registers a made-up headset, drains a tone at its
      pace while it is away and lets it go when forgotten. With a Razer Kraken Kitty V2 BT on the dongle: paired, its
      SBC end point configured at 48 kHz, bitpool 51, joint stereo (345 kbit/s), a 400 Hz tone heard steady with no
      packet dropped, its volume buttons followed by the mixer and the mixer's volume by the headphones, and Wolfenstein
      3D's sound heard through them from the VDM. A device switched off and on is the reconnecting task's)
- [x] Headsets' microphones: HSP's audio over SCO (the USB transport's isochronous endpoints, after M27's
      isochronous transfers), with CVSD, as an input device of the mixer, and the headset's button as a key. As the
      user decided: a headset is a device of the mixer for each profile it has, chosen with MIXER, never switched by
      itself: one for A2DP (stereo, output only) and one for its headset profile (mono, output and input), the choice
      of one moving the headset to that profile
      (D383: RFCOMM, DOS64's SDP records and SCO/eSCO links over the USB transport's isochronous interface in the
      kernel, for kernel code and loadable drivers; HSP's audio gateway in BTAUDIO.SYS with its "(headset)" device at
      16 kHz, its CVSD link halved and doubled, A2DP held suspended while it is chosen in MIXER, the volumes as +VGS and
      +VGM, the button as Space. Proven on the CSR8510 dongle with the user's Razer Kraken Kitty V2 BT: chosen in
      MIXER, A2DP held suspended and an eSCO CVSD link up with no packet lost, a steady 400 Hz tone and music heard at
      the voice link's quality, the microphone recorded (quiet near -52 dBFS, the voice up to -25 dBFS, once its
      samples were paired on the byte the dongle starts them on), the link let go after it, back to A2DP's stereo,
      and the button, which this headset sends as AVRCP's play, typing one Space at the prompt, during the voice link
      and during A2DP's playback)
- [x] LE Audio: headsets that speak it (an LC3 stream over LE's connected isochronous channels, the Basic Audio
      Profile with its Published Audio Capabilities and Audio Stream Control services), stereo output and the
      microphone at once, as a third device of the mixer beside the A2DP and headset ones; it needs a Bluetooth 5.2
      controller with isochronous channels, such as the AX210, which the CSR8510 is not
      (D386: written. LC3 is Google's liblc3, imported and built without LC3plus, run between the new
      dos64k_fpu_begin() and dos64k_fpu_end() that let drivers use the vector registers; round trips at 67 dB at
      48 kHz, the microphone's 16 to 32 kHz decoded at 48 kHz. The kernel takes isochronous channels as a controller
      with CISes starts, sends drivers' CIG and CIS commands, and carries ISO data on the USB bulk endpoints both ways;
      ATT is shared with drivers once the HID host is done with a link. BTAUDIO.SYS has BAP's unicast client with
      PACS, ASCS, VCS and CSIS, tested on the host against a headset written from ASCS, and makes each LE Audio headset
      an audio device "<name> (LE Audio)" that plays in stereo and records at once. Proven on artemisa's AX210 without
      a device: its features (CIS central) and 8 ISO buffers read, isochronous channels taken, a CIG of BAP's 48_4
      setting set up, its ISO data path over HCI accepted, the CIG removed. Implemented and untested with a headset,
      as the user decided: no LE Audio headset is at hand; a Razer Kraken Kitty V2 BT's LE side is its app's control
      service and Google Fast Pair, not LE Audio)
- [x] Being found: `BLUETOOTH VISIBLE [seconds]` makes DOS64 discoverable for a while, BR/EDR's inquiry scan and LE's
      advertising with the computer's name, and DOS64 takes the pairing a device starts, as Secure Simple Pairing's
      responder on BR/EDR and SMP's peripheral on LE, with the number to compare or the passkey asked of the user, so
      that a phone finds DOS64 and pairs with it
      (D387: written: DOS64_SYS_BLUETOOTH_VISIBLE and _VISIBLE_TIME, inquiry scan, the name, class of device and
      extended inquiry response, LE's legacy advertising, devices that are not paired answered while visible, Secure
      Simple Pairing as the responder, SMP as the peripheral (leresp.c, tested on the host against lepair.c's central
      and the specification's sample data), the LTK Request answered, and `BLUETOOTH VISIBLE`; every command accepted
      by a CSR8510 dongle. Proven with the user's iPhone over LE: LightBlue found "DOS64" and connected, DOS64
      asked it to pair, the same number on both, paired authenticated with Secure Connections and kept in
      BLUETOOTH.INI, and DOS64 then reconnected to the phone by its identity and encrypted with the new LTK. iOS's
      Settings list no computers, so BR/EDR's side is proven only as far as the dongle accepting every command)
- [x] `BLUETOOTH`'s full-screen view on `lib/tui`, as MIXER's: the controllers, the devices heard, updated while it
      scans, with their names, kinds and signal, the paired ones and their state, keys to scan, pair, connect,
      disconnect, forget and make DOS64 visible, and the pairing's number or passkey in a dialog; the command line's
      forms kept for batch files
      (D388: `BLUETOOTH` alone opens it at the console, `/LIST` and redirected output list as before. Proven on the
      CSR8510 with the user's devices: a scan filling Devices live, a keyboard paired from it with Enter,
      disconnected, reconnected by itself and forgotten in Paired, V making DOS64 visible and an iPhone pairing in
      through the view's window with the number compared, authenticated with Secure Connections; its pictures are
      in the User's Guide)
- [x] Each driver's and `BLUETOOTH`'s HELP topics, and a LEMU scenario with a controller passed through to QEMU
      (the HELP topics of BLUETOOTH, BTAUDIO.SYS, BTINTEL.SYS and BTRTL.SYS complete against the code: every form and
      switch of `/?`, the full-screen view's keys, VISIBLE under HOSTNAME's name, the headset's device chosen in MIXER,
      the button, and a page of troubleshooting; the User's Guide's chapter agrees with them. The LEMU scenario with
      the controllers passed through was run by hand, with the CSR8510 dongle here and the AX210 on artemisa, as the
      user decided, rather than committed)

**Exit criteria:** On real hardware with a built-in controller and with a USB dongle, `BLUETOOTH` pairs a keyboard, a
mouse, a gamepad and a pair of headphones; after a restart, each reconnects by itself when switched on, the keyboard
and the mouse work at the prompt, in EDIT and in the VDM, the gamepad moves a DOS game's player through the game port,
and MIXER's test sound plays in the headphones; a device switched off and on again comes back with no command.
Considered met on 2026-12-24, as the user decided. Shown in VMs with the CSR8510 dongle and artemisa's controller
passed through: pairing a keyboard with a trackpad, gamepads and headphones, typing at the prompt and the pointer in
EDIT, Wolfenstein 3D's player moved by a gamepad, sound in the headphones, and devices coming back with no command.
Not shown: DOS64 booted on the hardware itself, pairing through a built-in controller, reconnecting after a restart,
the keyboard and mouse in the VDM, and MIXER's own test sound.

---

## M29. Source-level debugging

`DEBUG` becomes a source-level debugger for the programs and DLLs the SDK builds, in place of porting LLDB or GDB. It
reads the debugging information the SDK puts in them, follows the program by its source lines, and shows its
variables in their C and C++ types, while keeping MS-DOS DEBUG's commands. DEBUG already loads, runs, steps and stops
a program through the kernel's debugging system calls (D054); this milestone adds what those lack.

### Design

- [x] A decision on the debugging information: the formats DEBUG reads (DWARF in PE32+ sections, and CodeView or
      PDB files where they are used), which the SDK makes by default, where the readers live (`apps/debug/`, unless
      another program needs them), and the commands DEBUG gains for source-level work, beside its single-letter ones
      (D379)

### SDK

- [x] The SDK builds with debugging information when asked: `-g` in its toolchain files and its CMake debug
      configuration, DWARF sections kept in PE32+ images by lld-link under their long names, and PDB files with
      `-gcodeview` and `/DEBUG`; the samples built so, and a debug configuration of the self-hosted SDK (M14)
- [x] DOS64's build splits its files' debugging information (D379): the kernel, drivers, programs and DLLs it ships
      compiled with `-g`, linked unstripped, then split by `llvm-objcopy` into the file shipped, without it, and its
      `NAME.DBG`, staged in a symbol tree beside the staged files, outside every package
- [x] Debug packages (D379): `mkpkg` makes `NAME-DBG` for each package, with its images' debug files at their paths
      in `\DOS64\SYMBOLS`, depending on `NAME` at its version, signed, and indexed in a repository of their own that
      the build publishes beside the normal one, never in it
- [x] PKG and debug repositories (D379): `PKG REPO ADD /DEBUG`, its packages kept out of the normal lists,
      `PKG INSTALL /DEBUG NAME` for the installed package's version, upgraded and removed with their packages; unit
      tested in `lib/pkg`, and its HELP topic and `/?` text

### Reading debugging information

- [x] PE32+ sections with long names (the string table's `/n` names) and the DWARF sections in them, in programs and
      DLLs; the compilation units, their abbreviations and strings, of DWARF 4 and 5; unit tested on images the SDK
      builds
- [x] Finding debug files (D379): DWARF in the image, `NAME.DBG` or the PDB beside it, the symbol tree and
      `DBGPATH`, matched by the debug directory's GUID and age, never by name alone; unit tested
      (The image, `NAME.DBG`, the PDB beside the image by the file name its debug directory gives, the tree and
      `DBGPATH`, and DEBUG's `.LINE`, `.SYM`, `.DLL` and `@` addresses run on DOS64, also on `PDBTEST.EXE` and its PDB
      in `tests/lemu/m29-debug`.)
- [x] Line tables: from an address to its file and line and back, with the statement and prologue marks; unit tested
- [x] Symbols: functions and global variables with their address ranges, from DWARF and from the export tables,
      inlined functions, and C++ names demangled (LLVM's Itanium demangler, Apache-2.0 WITH LLVM-exception); unit
      tested
- [x] Types: base types, typedefs, qualifiers, pointers and references, arrays, enumerations, structures, unions,
      bit fields, and C++ classes with their bases, members and templates' names; unit tested
- [x] Locations: DWARF expressions and location lists for arguments and locals, in registers, on the stack or in
      memory, and the frame base; unit tested
- [x] Unwinding: the call frame information in `.debug_frame` and `.eh_frame` (D029), to walk the stack from any
      instruction of a function, through DLLs and into the C library; unit tested
- [x] CodeView and PDB: the MSF container, the DBI, TPI, IPI and module streams, their symbols, lines and types read
      into the same model as DWARF's; unit tested on PDB files lld-link writes

### Kernel

- [x] Watchpoints: the debug registers (DR0 to DR3 and DR7) set for the debugged program, on execution, writes, or
      reads and writes, of 1, 2, 4 or 8 bytes, a new `DOS64_DEBUG_EVENT_WATCHPOINT` with the one that fired, and DR6
      read and cleared; saved and restored with the program's registers
- [x] The loaded images: the debugged program's image and the DLLs it was linked with, with their names, bases and
      sizes, so that breakpoints are set in them

### Debugger

- [x] Source stepping: step by line, step over, step into and step out, through inlined functions and over calls
      that have no debugging information, with `Ctrl+Break` stopping a running program
      (DEBUG's .S, .N and .O, and DOS64_DEBUG_EVENT_BREAK; in the LEMU scenario `tests/lemu/m29-source`)
- [x] Breakpoints on functions, on a file's lines and on addresses, with conditions and hit counts, enabled,
      disabled and listed, kept when a DLL is loaded later; watchpoints on variables and on memory
      (DEBUG's .BP, .BL, .BC, .BD, .BE and .WP on a variable or any lvalue; conditions by the expressions' evaluator;
      in `tests/lemu/m29-source`)
- [x] The call stack with each frame's function, arguments, file and line, moving between frames, and the locals of
      the frame chosen
      (DEBUG's .K, .F and .V, through DLLs and the C library, inlined calls as frames; in `tests/lemu/m29-inspect`)
- [x] Expressions in C and C++: variables, members, indexing, pointers and dereferencing, casts, arithmetic and
      comparisons, registers, shown in their types (structures and classes expanded, arrays, strings, enumerations by
      name) and set; unit tested
      (DEBUG's .P, .W, .WL and .WC; `dbg_expr_truth()` for breakpoints' conditions)
- [x] The loaded DLLs listed with their bases and whether their debugging information was found
      (DEBUG's .DLL: the program and the DLLs it was linked with, with their ranges, paths and where their debugging
      information came from; in the M29 LEMU scenario, `tests/lemu/m29-debug`)

### Full-screen view

- [x] A full-screen text view on `lib/tui`: the source with the current line and the breakpoints, the disassembly
      mixed with source lines, the registers with the vector ones, memory, the call stack, locals and watched
      expressions, and DEBUG's command line below them, with keys for stepping and breakpoints; DEBUG's single-letter
      commands still work in it and without it
      (DEBUG's `.VIEW`, `apps/debug/view.c`, its layout and command line unit tested in `tests/unit/dbgview`, in the
      LEMU scenario `tests/lemu/m29-view`. The registers pane scrolls on to the x87, SSE, AVX and AVX-512 registers,
      which `DOS64_SYS_DEBUG_VECTORS` gives and `.VR` shows at the prompt, in `tests/lemu/m29-debug` too.)

### Testing

- [x] DEBUG's `/?` text and HELP topic with the new commands and the view
- [x] LEMU scenario: a C program and a C++ program with a DLL, built with `-g`, debugged by source line: breakpoints
      on a function and a line, stepping in and out, the call stack, a structure and a class shown, a condition, a
      watchpoint that stops on a write, and a breakpoint in the DLL; then the same with PDB files
      (`tests/lemu/m29-exit`, on `tests/sdk/dbgexit`'s programs, at DEBUG's prompt and in its full-screen view)

### Book

- [x] The book "Debugging in DOS64", in the SDK book's look: building programs and DLLs with debugging information,
      DWARF and PDB files, the debug files and debug packages of DOS64's own programs and where DEBUG finds them, and
      DEBUG at its prompt and in its full-screen view, from MS-DOS DEBUG's commands to source-level work
      (`docs/debug`, target `manual_debug`, `DEBUG.pdf` in the DOCS package, its examples run on DOS64)

**Exit criteria:** in LEMU, DEBUG stops a C and a C++ program built by the SDK with debugging information at a
function and a line, steps through their source into and out of a DLL, shows the call stack, arguments, locals,
structures and classes in their types, stops on a condition and on a watchpoint, and does so in its full-screen view
as well as at its prompt.
Met on 2026-12-24, as the user decided: `tests/lemu/m29-exit` shows every part, with DWARF and with PDB files, at the
prompt and in the full-screen view, beside the other M29 scenarios.

---

## M30. Installable file systems

File systems as drivers loaded only when they are needed, those the kernel has built in today too (FAT, exFAT and
ISO 9660), so that the disks of Windows and Linux, and DVDs and Blu-ray discs, can be read. DOS never had
an interface of its own for file systems: each redirector took INT 21h's calls its own way, as SMB.SYS does today.
DOS64's is OS/2's Installable File System interface, local file systems and redirectors alike, and SMB.SYS is the
first driver converted to it.

- [x] A decision on DOS64's IFS interface, from IBM's "Installable File Systems for OS/2 Version 3.0": the `FS_*`
      entry points a file system driver exports (`FS_MOUNT` for local volumes, polled in the order the drivers were
      loaded, `FS_ATTACH` for a redirector's drives and devices, `FS_OPENCREATE`, `FS_READ`, `FS_FINDFIRST` and the
      others), `FS_NAME` and `FS_ATTRIBUTE` (`FSA_REMOTE`, `FSA_UNC`, `FSA_LOCK`, `FSA_LVL7`), the kernel's `FSH_*`
      helpers, the structures split into the kernel's part and the driver's (the volume's VPB, the current
      directory's, the open file's and the search's), canonical path names with `iCurDirEnd`, UNC names with
      `FS_VERIFYUNCNAME`, info levels and extended attributes. Kept as close to OS/2's as DOS64 allows: names, order
      of arguments, flags, levels and error codes; 64-bit pointers and the C calling convention for 16:16 pointers and
      Pascal's; what DOS64 needs that OS/2 3.0 lacked added as OS/2 itself later added it, as new levels and `L`
      variants (64-bit sizes and offsets as OS/2 4.5's `FS_CHGFILEPTRL`, `FS_NEWSIZEL` and `FIL_STANDARDL`), long names
      through the non-8.3 bit and level 7; what DOS64 has no use for left out (paging and swap files, segments), each
      said; the mini file systems that boot from a volume of an installable file system, as OS/2's `MFS_*` entry points
      and `MFSH_*` helpers did; the names of the drivers of FAT and exFAT once out of the kernel; and how `NET USE`
      attaches SMB's drives through `FS_ATTACH`, as OS/2's `DosFSAttach` does (D392)
- [x] The kernel's IFS manager (D392): file system drivers as `.IFS` files, loaded by a new `IFS=` directive in
      CONFIG.SYS, with `FS_INIT` given the rest of the line, and only by it (or DEVLOAD), never by the kernel when it
      finds a disk; `FS_MOUNT` polled for each volume and again when its medium changes, `FS_ATTACH` for redirected
      drives, every file call of INT 21h and of DOS64's system calls routed to the driver of its drive or UNC name, and
      the `FSH_*` helpers
  - [x] `<dos64/ifs.h>`, once the user has approved it: the structures, the `FS_*` and `MFS_*` declarations, the `FSH_*`
        helpers DOS64.SYS exports (in `dos64krnl.lib`), the levels, and the `FSCTL` functions (`<dos64/driver.h>`'s ABI
        17, which removes the redirector's functions, goes with SMB.SYS's change to SMB.IFS, below, as SMB.SYS is their
        only user). The DDK Reference's chapter on installable file systems, and the reference tests' list. The system
        calls `DOS64_SYS_FS_ATTACH`, `DOS64_SYS_FS_QUERY_ATTACH` and `DOS64_SYS_FS_CTL`, with `dos64_fs_attach()`,
        `dos64_fs_query_attach()` and `dos64_fs_ctl()` and their SDK Reference entries
  - [x] The router on `FS_*`: the VPBs, the current directories' CDSs, the system file table's split entries keyed on
        `sfi_fileid`, the searches (their resumption with `FS_FINDFROMNAME`, `FS_EXIT`), canonical names with
        `iCurDirEnd`, the share set and the locks for local drivers, time stamps with `sfi_tstamp`, the critical
        errors of `FSH_DOVOLIO` and `FSH_CRITERROR`, and the `FSH_*` helpers; DR-DOS's passwords, delete protection,
        SUBST, JOIN, ASSIGN, APPEND and the code page's changes on `FS_*` calls. Built first on `drivers/fs`'s adapter
        to lib/fs, compiled into the kernel as built-in drivers of FAT, exFAT and ISO 9660, so that DOS64 behaves as
        before and every test passes; unit tests of the router with a fake driver on the host, and of the adapter on
        lib/fs's test images
  - [x] Loading `.IFS` files: `IFS=` in CONFIG.SYS (in order with `DEVICE=`, menus, F8 and `?`), DEVLOAD and
        `DOS64_SYS_LOAD_DRIVER`;
        one driver named by several `IFS=` lines, an instance for each with its parameters and its own drives;
        `IFS=`'s HELP topic, and one CONFIGURE page for the `IFS=` lines, listing every `.IFS` driver to load at
        startup; a test driver loaded in LEMU
- [x] Booting from an installable file system (D392): the bootloader finds which file system the boot volume has,
      loads that file system's mini driver (`FAT.MFS`, `EXFAT.MFS`, `CDFS.MFS`) from beside DOS64.SYS and gives it
      to DOS64.SYS in BootInfo version 6, which mounts the boot volume with it, reads through it only the full driver
      (the one CONFIG.SYS's `IFS=` line names, or `\DOS64\<name>.IFS`) and hands the volume to it at once, CONFIG.SYS
      then carried out by the full driver; SYS, SETUP and mkimage copy the mini driver with DOS64.SYS; a LEMU scenario
      booting from FAT, exFAT and an ISO 9660 CD
- [x] High Sierra and CD-i in lib/fs's CD file system, beside ISO 9660: the High Sierra Format's volume descriptors,
      directory records and path tables, and the CD-i file system's disc label and directories (Green Book, Mode 2
      sectors), ported from Aaru's ISO 9660 file system (`Aaru.Filesystems/ISO9660`, C#, LGPL-2.1-or-later, by DOS64's
      author), with its origin and version recorded; unit tested on images of both, the loader and the host tools
      reading them too
- [x] FAT, exFAT and the CD file systems out of the kernel, as `FAT.IFS`, `EXFAT.IFS` and `CDFS.IFS` (D392): each an
      installable file system, local (`FS_MOUNT`), with its mini driver for booting, built in `drivers/fs` from the
      adapter and lib/fs's sources, the kernel keeping none; every file system unit test and LEMU scenario passing
      again, the kernel's size before and after said, and their HELP topics
- [x] SMB.SYS converted to an installable file system, `SMB.IFS` (D392), with `<dos64/driver.h>`'s ABI 17, which removes
      the redirector's functions, in a commit of its own: a remote driver (`FSA_REMOTE`, `FSA_UNC`, `FSA_LOCK`) whose
      drives `NET USE` attaches with `FS_ATTACH` and whose `\\server\share` names it answers with `FS_VERIFYUNCNAME`,
      NET VIEW, NET PASSWORD and NET TIME as `FS_FSCTL`, network printers as attached `\DEV\LPTn` devices, in place of
      the kernel's redirector, which is removed; the CONFIG.SYS lines that load SMB.SYS (CONFIGURE's network pages,
      SETUP, the disk images) changed to `IFS=`, and existing ones changed when the DOS64 package is upgraded; every
      M15, M23 printers' and sharing's, and SMB scenario passing again, its HELP topic, CONFIGURE's network pages and
      the User's Guide changed with it
- [x] NET VIEW, NET PASSWORD and NET TIME through `dos64_fs_ctl()` (D392), as NET USE goes through
      `dos64_fs_attach()`: DOS64_SYS_FS_CTL takes the network's functions, 0x8100 to 0x81FF, from programs, by the
      FSD's name, checked and given NET LOGON's logon as NET's own system calls, which stay, give it, in a commit of
      their own for `<dos64/syscalls.h>`; unit tested, and the SMB scenario with NET VIEW, NET TIME and NET PASSWORD
- [x] NTFS, read-only, as `NTFS.IFS`, with its HELP topic: a port of Linux's new NTFS driver (Namjae Jeon's remake of
      `fs/ntfs`, merged for Linux 7.1), whose files are GPL-2.0-or-later, and MIT for its decompression's common code,
      so that they can be linked into DOS64: imported in `third_party/` with their origin, version and licenses, Linux's
      VFS, page cache and block layer replaced by DOS64's `.IFS` interface; compressed files (LZNT1, and the LZX and
      XPRESS of Windows' compact files) read:
  - [x] The import and the reader: the driver of Linux 7.4 in `third_party/linux-ntfs`, unmodified, with its origin,
        version, licenses and checksums, built read only over a layer of DOS64's own standing for Linux's VFS, page
        cache, block layer, locks and memory, freestanding, behind a small interface (`drivers/fs/ntfs/ntfsread.h`:
        mount from a sector reader, open a path, describe a file, read it, list a directory with its long names,
        attributes, sizes and times); sparse files, LZNT1 and compact files (XPRESS 4K, 8K and 16K, LZX) read; unit
        tested on a volume that ntfs-3g and wimlib wrote, kept compressed in the tests (D393)
  - [x] `NTFS.IFS`: the reader on DOS64's IFS interface, a local file system mounted by `FS_MOUNT`, with 8.3 aliases for
        its long names, its HELP topic, and a LEMU scenario reading volumes that Windows and Linux formatted (no
        Windows-formatted volume was at hand: the scenario's two are mkntfs's, one with Windows' short names)
- [x] ext4's reader: lwext4 (github.com/gkostka/lwext4), an ext2, ext3 and ext4 library for systems without Linux,
      imported in `third_party/` with its origin, version and licenses (BSD-3-Clause, but GPL-2.0-or-later for its
      extents), the files DOS64 builds; built freestanding with the SDK and for the host tests, with no C library but
      the memcpy, memmove, memset and memcmp the kernel exports to drivers, its block device a function that reads
      sectors; under a reader of DOS64's own that mounts a volume read-only, looks up paths, lists directories with
      names, types, sizes and times, and reads files and symbolic links. What lwext4 lacks written for DOS64: inline
      data, files and directories, and the journal of a disk not cleanly unmounted, whose transactions are applied in
      memory so that its last state is read, the disk itself never written; volumes of today's mke2fs (metadata_csum
      and its seed, 64bit, flex_bg, huge_file, extra_isize, orphan_file) mounted, never refused for a read-only
      compatible feature. Unit tests on images mke2fs and debugfs make: ext2, ext3, ext4 with 1 and 4 KiB blocks,
      inline data, dirty journals (revoked and uncommitted transactions, checksums), indexed directories, long and
      UTF-8 names, symbolic links, sparse and 5 GiB files. Linux's `fs/ext4` is GPL-2.0-only, so it is only read as a
      reference
- [x] ext4, read-only, as `EXT4.IFS`, with its HELP topic: the reader above given DOS64's `.IFS` interface, its
      `FS_*` entry points over the reader's functions and its block device over the kernel's sector reads; names and
      times as DOS shows them, symbolic links as the IFS decision says; lwext4's licenses in `packages/DOS64.INI`;
      and a LEMU scenario reading an ext4 disk made by Linux, a dirty one among them
- [x] btrfs's reader: GRUB's btrfs reader (`grub-core/fs/btrfs.c`, GRUB 2.14), GPL-3.0-or-later, imported in
      `third_party/` with its origin, version and license, and miniLZO (GPL-2.0-or-later) for its LZO, GRUB's disks,
      memory and errors given by a layer written for DOS64 and DOS64's own zlib and Zstandard taken for theirs: a
      volume mounted from one or several devices read in sectors, paths looked up, directories listed with their
      entries' names, attributes, sizes and times, files read, holes included. Its trees, chunks and devices (RAID 0, 1,
      10, 5 and 6, a volume over several disks, a missing disk rebuilt from its copies or parity), subvolumes (the
      default one as the root, nested ones as directories, any other by its ID), and files compressed with zlib, LZO
      and Zstandard; unit tested with volumes `mkfs.btrfs` makes and RAID volumes Linux filled. Linux's `fs/btrfs` is
      GPL-2.0-only, so it is only read as a reference
- [x] btrfs, read-only, as `BTRFS.IFS`, with its HELP topic: the reader on DOS64's `.IFS` interface, with zlib,
      Zstandard and miniLZO built for drivers, case-insensitive names with 8.3 aliases, the times in local time, the
      subvolume to show chosen by `IFS=`'s parameters, several subvolumes of one disk as drives of their own through
      several `IFS=` lines, and a LEMU scenario reading a btrfs disk Linux wrote
- [x] UDF's reader, `drivers/fs/udf`, the part of `UDF.IFS` that does not depend on the IFS interface: UDF 1.02 to
      2.60, its anchors and volume descriptors, partition maps (physical, sparable, virtual with its VAT for discs
      written once, and 2.50's metadata partition), file entries and extended file entries, long names in OSTA's
      Unicode with UDF's own MS-DOS names, attributes and times, logical blocks of 512 to 4096 bytes. A port of
      VideoLAN's libudfread, the reader VLC takes DVDs and Blu-ray discs with, LGPL-2.1-or-later, imported in
      `third_party/` with its origin, version and license, its block input given sectors; what it lacks written for
      DOS64 as patches to it: blocks other than 2048 bytes, sparable and virtual partitions with the VATs of UDF 1.50
      and 2.00, metadata files and directories of more than one extent, attributes and times, and no C library. GRUB's
      UDF reads only physical partitions, and Linux's `fs/udf` is GPL-2.0-only, so it is only read as a reference.
      Unit tests on the host with images `mkudffs` makes, for hard disks, CDs, DVDs, CD-RWs (sparable), CD-Rs, DVD-Rs
      and BD-Rs (VAT), UDF 1.02 to 2.60, filled by Linux or by the tests' own script, and with metadata partitions made
      of them
- [x] UDF, read-only, as `UDF.IFS`: DVDs and Blu-ray discs, CDs and DVDs written in packets, and hard disks and USB
      drives formatted UDF, as Windows and macOS format them: the reader on DOS64's IFS interface, its MS-DOS names
      given as the interface's decision says. Its HELP topic, and a LEMU scenario with images `mkudffs` makes, on a CD
      and a hard disk

**Exit criteria:** in LEMU, disks formatted with NTFS, ext4 and btrfs on Windows and Linux get drive letters, with
their drivers loaded by `IFS=`, and `DIR` and `COPY` read their files, long
names included, as they are on the systems that wrote them; a UDF CD and hard disk made by `mkudffs` are read. DOS64
boots from FAT, exFAT and an ISO 9660 CD through their mini drivers, its kernel without a file system of its own, and
SMB's shares are mapped and used through its installable file system.
Met on 2026-12-24, as the user decided: shown by M30's LEMU scenarios (`m30-ntfs`, with volumes Linux's tools and
Windows made, `m30-ext4`, `m30-btrfs`, `m30-udf`, `m30-boot`, `m30-cdfs`, `m30-ifs` and `m30-smb`), each run as its
driver was merged.

---

## M31. More network file systems

Network drives beyond SMB's of M15, each an installable file system as SMB's is (M30): NFS's exports from Unix
servers and AFP's volumes from AppleShare and macOS servers.

- [x] `NET USE`'s names of network drives, each telling which client takes it (the user's rule): SMB's `\\SERVER\SHARE`
      and `smb://server.domain/share`; NFS's `server:/var/log` and `nfs://server.domain/share`; AFP's `server:share`, a
      colon and no slash, and `afp://server.domain/share`. NET recognizes each form and attaches the drive through
      `DOS64_SYS_FS_ATTACH` with its client's name. These six forms are the only ones, and M32's VirtualBox
      `vboxsf://folder` and VMware `.host:/share` and `vmware://share`, which the user added; `\\SERVER\SHARE` is SMB's
      alone, in `NET USE` and in every file call, so NFS's and AFP's drives are reached only by their letters; a
      one-letter server is a drive, never a server. NET's `/?` text, its HELP topic and the User's Guide list every form
- [x] NFS client, `NFS.IFS`: NFS shares as drive letters attached through `FS_ATTACH`, as SMB's are (NFSv3 over TCP,
      with MOUNT and the portmapper, then NFSv4), with `NET USE`-like mapping of `server:/export` and AUTH_SYS's user
      and group
  - [x] A decision on NFS.IFS: written from the RFCs or ported from a library (libnfs, LGPL-2.1-or-later, its files'
        licenses checked), as DOS64's other ports are, without a POSIX layer; how `NET USE` names an export
        (`server:/export` through `DOS64_SYS_FS_ATTACH` with the driver's name, and `\\server\export` through
        `FS_VERIFYUNCNAME`), AUTH_SYS's user and group and where they are set, Unix modes as DOS attributes, case and
        8.3 aliases, times, and locks (NLM for NFSv3, NFSv4's own)
  - [x] ONC RPC over TCP: XDR (RFC 4506), RPC's messages and record marking (RFC 5531), AUTH_NONE and AUTH_SYS, and
        the portmapper and rpcbind (RFC 1833); unit tested
  - [x] Connections from reserved ports for `NFS.INI`'s `Secure=Yes`: `dos64k_tcp_connect_reserved()` in
        `<dos64/driver.h>` (driver ABI 18), from a free port of 1023 down to 512, TIME-WAIT kept per peer; unit tested,
        and seen in a capture by the LEMU scenario `m31-resvport`
  - [x] NFSv3 (RFC 1813) and MOUNT v3: exports listed and mounted, LOOKUP, GETATTR, READDIRPLUS, READ, WRITE with
        COMMIT, CREATE, MKDIR, REMOVE, RMDIR, RENAME, SETATTR and FSSTAT; NLM and NSM for byte-range locks; unit
        tested on recorded exchanges
  - [x] `NFS.IFS` on the IFS interface, a remote driver: drives attached by `NET USE X: server:/export` (NET sending
        such names to "NFS"), `\\server\export` names for servers already attached, every file call over NFSv3, long
        names with 8.3 aliases, AUTH_SYS's user and groups and the ports from `NFS.INI`, the HELP topics of NFS.IFS and
        NFS.INI, and NET's and the User's Guide's network pages
  - [x] NFSv4.0 and 4.1 (RFC 7530, RFC 8881): COMPOUND, 4.1's sessions, stateful opens and locks, names as
        `user@domain`, the version chosen by `NFS.INI` or the highest the server offers
  - [x] The User's Guide's chapter on connecting to UNIX servers, beside its chapter on Windows servers: what an
        NFS server's exports are, asking the server's administrator for an export DOS64 may use (on Linux, the line of
        `/etc/exports`, `insecure` or `Secure=Yes`), who DOS64 is to the server (NFS.INI's user and groups, Unix
        permissions as DOS attributes), connecting with `NET USE X: server:/export`, NFSv3 and NFSv4, what differs from
        a Windows server's share (names in two cases, links, locks lost when the server restarts), and what goes wrong
        and how to tell
  - [x] LEMU scenario: an export of the host by an NFS server that runs without root (nfs-ganesha or unfs3), NFSv3
        and NFSv4, mapped to a drive: `DIR`, `COPY` and `XCOPY` both ways with long names, locks between two
        programs
- [x] AFP over TCP client, `AFP.IFS`: AppleShare and macOS file servers' volumes as drive letters, as SMB's are (DSI,
      AFP 2.x and 3.x, DHX2 logon), long names and resource forks kept out of the way of DOS programs
  - [x] A decision on AFP.IFS: written from Apple's AFP Programming Guide and Reference, or ported from a client whose
        license allows it (afpfs-ng's checked); how `NET USE` names a volume (`server:volume` and `afp://server/volume`,
        no UNC names), names (AFP 3's UTF-8, AFP 2's Macintosh encoding nearest the code page) with 8.3 aliases, what
        becomes of resource forks and Finder information (kept, never shown as files), attributes, times and locks
  - [x] DSI over TCP: its sessions (DSIOpenSession, DSICommand, DSIWrite, DSIAttention, DSITickle, DSICloseSession),
        the server's information (FPGetSrvrInfo), and the logons: No User Authent (guest), Cleartxt Passwrd, Randnum
        Exchange and 2-Way Randnum exchange (DES, as AppleShare's, lib/smb's), DHCAST128 (DHX) and DHX2
        (Diffie-Hellman on mbedTLS's bignum, with CAST-128, which DOS64's mbedTLS lacks, written from RFC 2144);
        FPLogin, FPLoginExt, FPLoginCont, FPLogout and FPChangePassword; the strongest one both the server and AFP.IFS
        know taken, or the one `NET USE` names; unit tested on RFC 2144's and DES's vectors and on exchanges recorded
        with Netatalk
  - [x] Volumes and directories: FPOpenVol, FPEnumerateExt2, FPGetFileDirParms and FPSetFileDirParms, catalog nodes
        by directory ID, AFP 3's UTF-8 names, decomposed going out and composed coming in by a table of lib/nls's of
        the decompositions of the characters DOS64's code pages hold; files: FPOpenFork on the data fork, FPReadExt and
        FPWriteExt with 64-bit offsets, FPSetForkParms, FPCreateFile, FPCreateDir, FPDelete, FPMoveAndRename,
        FPByteRangeLockExt; FPGetSrvrParms' clock and volumes, FPGetVolParms' free space; unit tested on recorded
        exchanges
  - [x] `AFP.IFS` on the IFS interface, a remote driver: volumes attached by `NET USE X: server:volume` and
        `afp://server/volume` (NET sending such names to "AFP"; no UNC names, which are SMB's alone), every file call
        over AFP, tickles and reconnection, resource forks and Finder information kept as the decision says, NET VIEW,
        NET TIME and NET PASSWORD, its HELP topic, and NET's and the User's Guide's network pages
  - [x] LEMU scenario: a Netatalk volume of the host, run without root on a port of its own, mapped to a drive with
        DHX2: `DIR`, `COPY` and `XCOPY` both ways with long names, and a file's resource fork and Finder information
        left as they were when DOS64 rewrites its data, as Netatalk's `nad ls` shows
  - [x] AFP 2.x for AppleShare and older Mac OS servers: 32-bit offsets and the calls before the Ext ones, chosen by
        the version the server offers; names in the Macintosh encoding nearest to the active DOS code page (Mac
        Cyrillic for code page 866, Mac Central European for 852, Mac Greek for 737 and 869, Mac Turkish for 857,
        Mac Icelandic for 861, Mac Hebrew and Mac Arabic for theirs, Mac Japanese, Chinese and Korean for the
        double-byte ones, Mac Roman for 437, 850 and the others), a table of them in lib/nls
  - [x] Microsoft's UAMs, those Windows' Services for Macintosh offers (Microsoft V1.0, V2.0 and V3.0): learned from
        their exchanges, as DOS64 learns DOS, by capturing the logons and password changes between Mac clients with
        Microsoft's UAM, installed from the server's Microsoft UAM Volume, and Windows servers with Services for
        Macintosh, with known passwords, in VMs of the user's (Windows NT 3.1 Advanced Server, Windows 2000 Server,
        Windows Server 2003; Mac OS 7.6 to 9.2.2 and Mac OS X 10.0 to 10.4); the binaries read only where the
        exchanges leave a question, never their code copied; what was learned recorded in a decision; then written in
        AFP.IFS and tested against those servers
  - [x] LEMU scenario: Windows 2000 Server's and Windows Server 2003's Services for Macintosh, AFP 2's servers, with
        the Microsoft UAM and with Randnum, in VMs beside DOS64's: a volume mapped to a drive, `DIR`, `COPY` and
        `XCOPY` both ways with names in the code page's Macintosh encoding; and Mac OS 9.1's own File Sharing, an AFP 2
        server over TCP, installed in Japanese, Spanish and Italian from the user's Developer CD Series of March 2001,
        its names read in Mac Japanese with code page 932 and in Mac Roman with 850 (the Microsoft UAM's logons are
        its task's, above)
  - [x] The User's Guide's chapter on connecting to Macintosh servers, beside its chapters on Windows and UNIX
        servers: AppleShare, Mac OS's File Sharing, Mac OS X and macOS servers, Netatalk and Windows' Services for
        Macintosh; naming a volume with `NET USE`, the logon methods and which one is taken, what becomes of resource
        forks and Finder information, names in AFP 2's Macintosh encodings and the code page, and what goes wrong and
        how to tell

**Exit criteria:** in LEMU, an NFS export of the host (NFSv3 and NFSv4) and a Netatalk volume are each mapped to a drive
letter, and `DIR`, `COPY` and `XCOPY` work on them both ways, long names included.
Met on 2026-12-25, as the user decided: shown by `tests/lemu/m31-nfs` (NFSv3 on ganesha and unfs3, NFSv4.0 and 4.1 on
ganesha and nfs4j) and `tests/lemu/m31-afp` (Netatalk, and Windows' Services for Macintosh and Mac OS 9.1 too), each run
as its client was merged.

---

## M32. Virtual machine shared folders

The folders that VMware and VirtualBox share with their guests, as drive letters, each an installable file system as
SMB's is (M30).

- [x] VMware shared folders as drive letters: a remote installable file system, `VMHGFS.IFS`, speaking VMware's HGFS
      protocol through the guest RPC channel (the backdoor I/O port, or VMCI), loaded as SMB's is, with
      `NET USE`-style mapping of the shares the host offers
- [x] VirtualBox shared folders as drive letters: a remote installable file system, `VBOXSF.IFS`, calling the shared
      folders service through HGCM on the VMM device (`80EE:CAFE`), with the same mapping of the folders the host
      offers
- [x] The User's Guide's chapter on running DOS64 in virtual machines, in three parts: VMware (the virtual machine's
      configuration for DOS64: UEFI firmware, disk, network card, sound, serial port; and its shared folders),
      VirtualBox (the same, and its shared folders) and QEMU (its configuration, and the QEMU Guest Agent)

**Exit criteria:** in VMware and in VirtualBox, the folders the host shares are mapped to drive letters, and `DIR`,
`COPY` and `XCOPY` work on them both ways, long names included.

Met on 2026-12-25, as the user decided: shown by `tests/lemu/m32-vmhgfs` in VMware Workstation 17 and
`tests/vbox/m32-vboxsf` in VirtualBox 7.2, each run as its driver was merged.

---

## M33. SDK samples

The SDK's API gathered in `<dos64.h>`, as DOS compilers had it in `<dos.h>`, and many samples that show it. Each sample
lives in its own directory of `sdk/samples/`, builds on the host and, with `MAKE` and `NINJA`, in `\DEV\SAMPLES` on
DOS64 (M14), and is small and commented. Ideas come from the samples of Microsoft C 5.1, the MS OS/2 1.0 SDK and DDK,
and Open Watcom 2.0, but the samples are written for DOS64 and their code is never copied.

### The SDK's API and layout

- [x] The SDK's API in `<dos64.h>`, as DOS compilers had the DOS calls in `<dos.h>`: every DOS64 API function, now in
      `<dos64/dos64.h>`, declared there, and the IOCTL constants, now among the system call numbers of
      `<dos64/syscalls.h>`, in an `<ioctl.h>` of their own; DOS64's programs, the ports and the samples moved to them
- [x] The SDK's samples, built, go in `\DEV\SAMPLES` beside their sources, not in `\SAMPLES` at the root of the drive:
      the staging, SETUP and the packages, and the docs, HELP topics and LEMU scenarios that name `\SAMPLES`
- [x] Many more SDK samples in `sdk/samples`, covering DOS64's API well beyond HELLO: files and folders, long names
      and the drives, the console and the keyboard, the mouse, changing the video mode and drawing on the screen,
      emitting audio, opening sockets (TCP and UDP clients and servers, DNS, TLS), the clock and timers, processes and
      their environment, TSRs, loadable drivers, and C++. Ideas come from Microsoft's SDKs' samples (the Windows SDK,
      DirectX, the old Win32 and MS-DOS ones) and from everywhere else samples are found; each one small, commented and
      built with the SDK
- [x] `sdk/samples/README.TXT`: a list of the samples with what each shows and the API it uses, and the build of all of
      them at once with `MAKE` and `NINJA` in `\DEV\SAMPLES`

### Programs, files and the system

- [x] `args`: the command line, the arguments as C gives them, the environment, the program's own path and the PIB
- [x] `child`: runs a program, waits for it and shows its exit code and how it ended, passing it an environment of its
      own and redirecting its standard handles to files
- [x] `ctrlc`: `Ctrl+C` and `Ctrl+Break` caught and ignored, the critical error handler's question answered by the
      program, and `atexit` handlers that run however the program ends
- [x] `filelist`: a directory listed with long and short names, sizes, attributes and times, sorted, recursing with
      `/S`; and `tree`, a directory tree browsed with the arrow keys in a text window
- [x] `fileio`: files created, written, read, seeked, truncated, locked and shared between a program and its child,
      with their times and attributes changed
- [x] `drives`: every drive with its kind, file system, label, serial number, free space and long name support, and
      the SUBST, JOIN and ASSIGN in effect; a removable drive ejected safely
- [x] `country`: the country's formats (dates, times, numbers, currency), upper-casing and sorting by its tables, the
      code pages prepared and the keyboard layouts installed
- [x] `sysconf`: DOS64's version, the CPU and its extensions, memory, the loaded drivers and modules, and the
      `CONFIG.SYS` values programs read
- [x] `dll`: a program and a DLL of its own, with exports by name and by ordinal, data shared between them, and the
      DLL's entry point told of the program's start and end; the DLL loaded with the program, as DOS64 loads DLLs only
      when a program starts
- [x] `sieve`: the sieve of Eratosthenes timed with the microsecond clock, a first benchmark
- [x] `alarm`: sleeps until a time given, then sounds an alarm and shows a message; and `bigclock`, the time in big
      digits that change each second

### Console and keyboard

- [x] `keys`: each key's scan code, character and shift states as it is pressed and released, with the keyboard
      events, the typematic rate set and the Num, Caps and Scroll Lock lights changed
- [x] `textui`: the console's calls for a full-screen text program: cells written with their colours, a window
      scrolled, the cursor's shape and position, blinking off for 16 background colours, and 25, 43 and 50 lines
- [x] `font`: a console font of its own loaded, characters redrawn and the original restored
- [x] `terminal`: a terminal for a serial port, with its speed, parity and flow control set, a break sent, and a
      Hayes modem's commands for dialling, after the MS OS/2 SDK's TERMINAL
- [x] `editor`: a small full-screen text editor of one file, with the keys and the mouse, after the MS OS/2 SDK's SSE

### Mouse

- [x] `mouse`: the mouse's position, buttons, wheel and movement shown as they change, a handler called on its events,
      its range and speed set, and its cursor in text and graphics modes
- [x] `chaser`: a cat that chases the mouse's cursor across the screen, after the MS OS/2 SDK's CHASER

### Video and graphics

- [x] `modes`: every video mode listed with its size, colours and kind, each set in turn and drawn in
- [x] `grdemo`: points, lines, rectangles, circles, ellipses, fills and text in a graphics mode, after Microsoft C's
      and Open Watcom's GRDEMO
- [x] `charts`: bar, line and pie charts of a table of figures in a graphics mode, after Open Watcom's PGDEMO
- [x] `mandel`: the Mandelbrot set in 256 colours, zoomed with the mouse, its colours cycled through the DAC
- [x] `native`: drawing on the display itself in its native mode and resolution, double buffered, presented at the
      vertical retrace, with the frame rate shown
- [x] `plasma` and `fire`: two classic demo effects in mode 13h's palette, at the display's refresh rate
- [x] `edid`: the monitor's name, maker, sizes and modes, read from its EDID
- [x] `sortdemo`: six sorting algorithms shown as bars that move, with a tone for each swap, after Microsoft C's
      SORTDEMO
- [x] `life`: Conway's game of life in a graphics mode, its cells set with the mouse, after CodeView's tutorial

### Sound

- [x] `devices`: the audio devices with their formats, the default one chosen, and the volumes read and set
- [x] `beep`: beeps of given tones and lengths on the PC speaker and the sound card, and a tune played with them
- [x] `tone`: a stream opened and fed with a sine, square, triangle and sawtooth at a frequency the keys change
- [x] `wavplay` and `wavrec`: a WAV file played through a stream, and one recorded from the input with a level meter
- [x] `piano`: the keyboard as a piano, notes held while their keys are held, mixed in a stream with an envelope

### Joysticks and other devices

- [x] `joystick`: every joystick and gamepad with its axes, buttons and hats shown as they move (M27)
- [x] `usbdevs`: the USB devices attached, with their IDs, classes, speeds and the hubs they hang from, refreshed as
      they come and go
- [x] `pcidevs`: the PCI functions with their IDs, classes and resources, and the names DOS64 knows for them
- [x] `btdevs`: the Bluetooth devices paired and in range, with their kinds and battery levels (M28)
- [x] `power`: the battery's charge and state, the power source, and the sleep and power-off settings
- [x] `uefivars`: the UEFI variables listed with their GUIDs and sizes, and one read and shown
- [x] `smbios`: the machine's maker, model, BIOS, processors, memory slots and serial numbers from SMBIOS

### Network

- [x] `resolve`: names resolved to addresses and back, and the interfaces with their addresses, routes and DNS servers
- [x] `ping`: echo requests sent to a host and the times of the replies
- [x] `tcpecho` and `udpecho`: a TCP and a UDP echo server, each with its client, serving several clients at once
- [x] `httpget`: a page fetched over HTTP and over HTTPS with the SDK's TLS client, checking the server's certificate
- [x] `chat`: a chat between DOS64 computers on a network, found by UDP broadcasts
- [x] `netuse`: a share of a server mapped to a drive letter from a program, listed, used and dropped
- [x] `sniffer`: the network's packets received and shown, Ethernet, IP, TCP and UDP headers decoded

### TSRs, hooks and drivers

- [x] `tsrclock`: a TSR that shows the time in a corner of the screen, unloaded by running it again
- [x] `snap`: a TSR that saves the screen to a file at a hot key, after Microsoft C's SNAP
- [x] `service`: a multiplex service offered by a TSR and called by another program
- [x] `chardev`: a character device driver of a high-resolution timer, read and set by a program through IOCTLs, after
      Open Watcom's and the MS OS/2 DDK's timer and serial drivers
- [x] `ramdisk`: a block device driver of a RAM disk of a size given in `CONFIG.SYS`, after the MS OS/2 DDK's disk
      driver

### Games

- [x] `sdk/samples/snake`: a simplified Snake, to show the APIs a game uses: the keyboard's events as keys are pressed
      and let go (M20's keyboard event system call), a graphics mode drawn into, the timer pacing the game,
      and beeps and audio for its sounds; small, commented, built with the SDK and put in `\DEV\SAMPLES`
- [x] `dice`: a game of five dice in text mode, played with the keys and the mouse
- [x] `gallery`: a shooting gallery: targets that move across a graphics mode, shot with the mouse or a joystick, with
      sounds mixed in a stream

### C++

- [x] `cppdemo`: classes, templates, the standard library's containers, strings and streams, exceptions and RTTI,
      after Open Watcom's C++ samples

### Testing

- [ ] LEMU scenario: every sample built in `\DEV\SAMPLES` with `MAKE` and `NINJA`, and each run, its output or screen
      checked

**Exit criteria:** DOS64's programs, the ports and the samples include `<dos64.h>` and `<ioctl.h>`; every sample is in
`\DEV\SAMPLES` with its source, builds there with `MAKE` and `NINJA`, and runs in LEMU as its scenario expects.

---

## M34. Sapphire

Sapphire is DOS64's library for graphical programs: what GEM's VDI and AES gave theirs, drawing, windows, menus,
dialogs, events and resources, as a modern API of its own. It keeps none of GEM's names or bindings: a GEM program is
ported to it by changing its calls, which is expected. It is modelled on GEM as a whole, not only on its libraries: as
`GEM.EXE` held the VDI and the AES and its programs reached them through small bindings, Sapphire's components live in a
host of their own, `SAPPHIRE.EXE`, and programs carry only Sapphire's bindings, never the library. Started alone,
SAPPHIRE runs MAXVIEW, as GEM ran its Desktop; started with a program, it runs that program. As in GEM, Sapphire's
programs are `.APP` files and its accessories `.ACC` files, which COMMAND.COM does not run: they are started from
MAXVIEW or with `SAPPHIRE NAME.APP`, and the loader refuses them unless SAPPHIRE asks; MAXVIEW is the one exception,
`MAXVIEW.EXE`, which starts SAPPHIRE with itself. MAXVIEW becomes a Sapphire program, GEM's Desktop: several windows of
drives and folders at once, beside the programs'. Sapphire grows from MAXVIEW's own drawing and controls (D251), which
move into the host (D343). GEM's sources, released under the GPL, may be read as a reference for what the VDI and the
AES do. It depends on M20: programs that share the screen are run with its coroutines, and it reads the keyboard through
its key events. It keeps GEM's look without GEM's limits (D269): true colour, the display's own resolution at a
whole-number scale, outline fonts through FreeType beside bitmap ones, colour icons, and MAXVIEW's colour schemes as
themes for every program. It is licensed Apache-2.0 WITH LLVM-exception, as the SDK's runtime.

- [x] The design, in the decision log: SAPPHIRE as the host of Sapphire's components and the programs' bindings to
      them, as GEM's programs reached its VDI and AES (D343); the layers (drawing, windows and events, controls and
      resources), the API's
      shape and names, how a program is told what to redraw, the coordinates, colours and fonts within D269, how several
      programs and accessories share the screen with M20's coroutines when DOS64 runs one program at a time, and
      what of the VDI and the AES is left out, each with its reason (D402)
- [x] The components and the bindings: MAXVIEW's drawing, controls, screen and input code (`gfx`, `ui`, `screen`,
      `input`) become Sapphire's components, under Sapphire's names, in `SAPPHIRE.EXE`, with their unit tests, and
      MAXVIEW, now a program SAPPHIRE runs, showing nothing changed; Sapphire's bindings, the small library programs
      link, under the SDK runtime's licence (D269), with their public header in the SDK, reach the components in
      SAPPHIRE, which programs never carry; SAPPHIRE's HELP topic and `/?`
- [x] Starting a Sapphire program (D343): programs are `.APP` files and accessories `.ACC` files, of the `sapphire`
      subsystem (5341h) that DOS64's LLD gains and the SDK's CMake files give them; from MAXVIEW, which has SAPPHIRE
      run it in a window of its own, or with `SAPPHIRE NAME.APP` at the prompt and in batch files; the loader refusing
      an image of that subsystem unless SAPPHIRE asks for it, whatever its name, and the bindings refusing to start
      without the host; `SAPPHIRE` alone starts MAXVIEW, and `MAXVIEW.EXE`, the one exception, of the console
      subsystem, starts SAPPHIRE with itself when typed at the prompt; COMMAND.COM's HELP and the User's Guide saying
      how they are started
- [x] Sapphire's files in `C:\DOS64\SAPPHIRE`: every included Sapphire application and accessory goes in
      `C:\DOS64\SAPPHIRE`, with its configuration; the host `SAPPHIRE.EXE` and its configuration `SAPPHIRE.INI` stay in
      `C:\DOS64`. `SAPPHIRE.INI` names `C:\DOS64\SAPPHIRE` as the directory the host searches for MAXVIEW, which is
      always loaded, and the accessories, which are always loaded too. With the included programs:
      `C:\DOS64\SAPPHIRE.EXE`, `C:\DOS64\SAPPHIRE.INI`, `C:\DOS64\SAPPHIRE\MAXVIEW.APP`,
      `C:\DOS64\SAPPHIRE\MAXVIEW.INI`, `C:\DOS64\SAPPHIRE\CPANEL.APP` (the control panel, to implement),
      `C:\DOS64\SAPPHIRE\*.GRP` (MAXVIEW's program groups), `C:\DOS64\SAPPHIRE\CALC.ACC`,
      `C:\DOS64\SAPPHIRE\CLOCK.ACC`; the host, the MAXVIEW stub and the accessories' paths follow
- [x] True colour and the display's resolution (D269): colours as red, green, blue and alpha in every call, surfaces
      in the display's format or indexed with a palette, blending by alpha; drawing on the native mode in Sapphire's
      pixels, the display's times the scale, chosen from the display's size and pixels (EDID when known), bitmaps
      and patterns repeated by it and lines, curves and images at the display's pixels; the scale's page in the
      control panel (CPANEL.APP) and its HELP topic
- [x] Drawing, what the VDI has and MAXVIEW's lacks: any graphics mode DOS64 has and its colour depth, not only
      640x480 in 16 colours, with the palette; bitmaps off the screen to draw on and copy from, with the logic
      operations and transparency; lines with styles, widths and ends; polylines, arcs, ellipses, pie slices and
      rounded boxes; filled polygons, flood fill, fill patterns and a program's own; the writing modes (replace,
      transparent, XOR, reverse transparent); clipping; images; the mouse pointer's shapes
- [x] Host unit tests for every Sapphire component that allows them: the drawing primitives (pixels, fills, lines
      with styles, shapes, flood fill, arcs, pie slices, writing modes, clipping, scaling, alpha blending), the
      window and event queue logic, the control tree (objects, menus, dialogs, hit-testing), the resource readers,
      and the bindings' argument marshaling; each test builds a surface in memory, draws, and checks the pixels.
      Every task below has its host unit tests as a prerequisite: a task is not done until its tests pass
- [x] Icons in the `.icon` section (D344): SVG and PNG, in colour with alpha, where GEM's were one colour on a mask;
      the PNG of the size asked for, then the SVG drawn at it, then the nearest PNG scaled; an SVG renderer under a
      licence the SDK's runtime allows (such as nanosvg, zlib) imported in `third_party`, the SVG checked before it is
      drawn, the check fuzzed on the host with libFuzzer and a bad icon refused, not crashing; read from a program's
      file through its section table, without loading it; GEM's own, from a `.RSC` file, converted to PNG
- [x] Text: bitmap fonts, the console's in the code page and others in GEM's style, and outline fonts, TrueType
      and OpenType with TrueType (glyf) outlines — CFF-based ones are refused, not crashing — drawn by
      FreeType (FTL, imported in `third_party/freetype`) with grey edges, the font's hinting bytecode run, and
      `GPOS` kerning; a font's tables checked before FreeType reads them, the check fuzzed on the host with
      libFuzzer and a corrupt font refused, not crashing; fonts in sizes, with the effects (bold, light, italic,
      underlined, outlined), rotated by right angles, aligned and justified, measured before it is drawn, in the code
      page and in UTF-8
- [x] GEM's bitmap fonts (D269): its system font and GDOS's Swiss and Dutch in their sizes, from GEM's sources
      released under the GPL, imported in `third_party/gem-fonts` with their origin, version and the licence read from
      the release itself; a host tool converting them to Sapphire's format; installed as files of their own, read at
      run time and never built into Sapphire or a program
- [x] Outline fonts that come with DOS64: open-source TrueType or OpenType fonts that look close enough to GEM's
      system font, Swiss and Dutch, found by comparing candidates' glyphs side by side with GEM's bitmaps (shapes,
      proportions, weight, x-height, widths), with a licence that lets DOS64 redistribute them, modified or not (such
      as the SIL Open Font License, or the GPL with the font exception), and that the renderer reads; the candidates
      seen and why each was taken or left written down; the chosen ones imported in `third_party` with their origin,
      version and licence; compared on the screen with GEM's bitmap fonts at scales 1, 2 and 3, with screenshots and
      what was seen written down, and the default for menus and dialogs chosen from it
- [x] Themes: MAXVIEW's colour schemes (GEM's palette, DR DOS 6's eight colour sets, fills and frames) moved into
      Sapphire as themes, one chosen for the whole of DOS64 and used by every program, set by CONFIGURE's page and by
      MAXVIEW's Color Schemes dialog, with HELP; a theme may give any colour, not only GEM's 16. The theme is system-
      wide: stored once, read by SAPPHIRE at start-up and by every program, not kept per program. MAXVIEW itself uses
      the default theme like any other program; its own colour scheme dialog sets the system theme, not a private one
- [x] Windows: any number of them, overlapping, each a program's, with their parts (title, close, full, move, size,
      scroll bars and arrows, information line) and the desktop behind; the visible rectangles a program redraws
      in; moving, sizing, topping and closing by mouse and by keyboard
      - [x] Events: one wait for keys, mouse buttons, the mouse entering and leaving rectangles, timers and messages
      (redraw, topped, closed, moved, sized, scrolled, a menu's item chosen), and messages from one program to
      another
- [x] Proper maximize and minimize widgets for the windows: buttons in the title bar, beside the close box,
      that maximize a window over the desktop and restore it, and minimize it out of the way, with their
      appropriate functionality
- [x] Controls and resources: trees of objects (boxes, text, editable fields, buttons, check boxes, radio buttons,
      lists, icons, images, a program's own drawing) with their states and flags, drawn, found under the mouse and
      edited; menus and dialogs made from them; resources inside the program, in its `.rsrc` section (D344): PE's
      tree with Sapphire's named types and its own data, a copy per language chosen by `COUNTRY=`, every offset and
      size checked
- [x] GEM `.RSC` to `.SRS` converter: a host tool that reads a GEM `.RSC` file and writes a `.SRS` resource script,
      to help ports; needs GEM's sources or `.RSC` files imported first. `rsc2srs` in `tools/rsc2srs` (C17, host),
      reading PC GEM's little-endian format (root-relative links, circular sibling lists, character cells plus
      pixel offsets in each coordinate word), converting free strings, menus and dialogs, and writing GEM's 1bpp
      bit maps and icons as PNG files next to the script referenced by `IMAGE` and `ICON` statements (bit maps
      in the GEM color over white, icons with the mask as alpha); unit tested on the host and round-tripped
      through SRSC on the FreeGEM `.RSC` files; documented in the Sapphire book (`docs/sapphire/`)
- [x] The resource script and its compiler (D344): the `.SRS` language, `SRSC` built for the host, writing the
      `.rsrc` and `.icon` section binaries and the C header of the numbers, unit tested on the host;
      `sapphire_add_resources()` in the SDK's CMake files; the language and the tool in the Sapphire book
      (`docs/sapphire/`)
- [x] SRSC for DOS64 and COFF output: `SRSC` built for DOS64 in `\DEV\BIN`, writing a COFF object with `.rsrc` and
      `.icon` sections linked into the program as any object (D344), instead of the current raw section binaries
      embedded with `llvm-objcopy --add-section`
- [x] The host serves a running program's resources (D344): SAPPHIRE's `host_resource_string`, `host_resource_data`,
      `host_resource_font`, `host_resource_image` and `host_resource_icon` in `apps/sapphire/host.c`, today stubs
      returning NULL, read the program's `.rsrc` and `.icon` sections from the image `DOS64_SYS_LOAD_MODULE` mapped,
      through the resource readers of `lib/sapphire`, so a program's `sap_resource_string()` and the rest of the
      bindings return what its `.SRS` script compiled in; the image base reaches the handlers through
      `host_program`; icons come at the size asked for; each handler with its host unit tests, and a program run on
      a booted VM showing its resources loading
- [x] The file selector, alerts, the clipboard, and accessories: `.ACC` files SAPPHIRE loads as it starts, offered
      in every program's menu; the clipboard holds the same information in several formats at once when copied, so
      that when pasted the receiving application picks the best format it supports (for example, copying a hyperlink
      that pastes as simple text in a notepad, as rich text in a word processor, and as a clickable link in a
      browser), each format named and the receiving program choosing by order of preference
- [x] Several programs at once, in SAPPHIRE: each a coroutine of M20 with its windows, the top one getting the keys,
      the others redrawing when asked; a program started from another, and ended
- [x] MAXVIEW's window list is dynamic (D253): up to 32 windows open at once, not ViewMAX's fixed two. File's New
      Window (Ctrl+N) opens a window showing what the active one shows, cascaded on top of it; double-click and
      Enter on a folder or drive navigate the same window in place; the close box and Alt+F4 destroy the window,
      and the last one goes up a level instead, so the desktop is never empty; Backspace and View's Close go up a
      level; Tab cycles through all the windows' panes; Save preferences keeps every window in MAXVIEW.INI
      ([Window1] to [WindowN]), and the next start restores them
- [x] MAXVIEW's file manager recognises the executable types (D343): double-click and Enter on a `.APP` run it
      beside MAXVIEW through `sap_exec()`, in a window of its own; on a `.ACC` run it modal through
      `sap_exec_wait()`, waited for as the F11/F12 shortcuts run it, so the host routes the keys to the
      accessory; on a `.EXE`, `.COM`, `.BAT` or `.BTM` keep ViewMAX's way — the Open Application dialog asks
      for parameters and COMMAND.COM runs the program at the command line, and when it ends the host repaints
      the desktop whole through `sap_desktop_redraw()` and control returns to MAXVIEW. Sapphire programs take
      no parameters, period: they run at once, without the dialog
- [x] The Computer icon on the desktop (D402): a plain Sapphire window — no frame, never topped — lowered under
      all the others with `sap_window_lower()` carries the desktop's own icons, drawn through it so the flush
      cascade hides them under the windows that cover them and restores them when these move away; MAXVIEW's
      "Computer" icon sits in the left column its windows leave free, selects on a click, deselects on a click
      elsewhere or in a window, and opens a new file manager window at the drives list on a double-click, as
      Windows 95's My Computer does
- [x] MAXVIEW's windows float over the desktop's background (D402): the host draws the desktop's pattern the
      whole screen below the menu bar, and MAXVIEW's windows open at a moderate size — three fifths of the width
      the Computer icon's column leaves free and half the desktop's height — the drives' window at the top left
      of that area and the folder's cascaded over it, so the background shows around them instead of two windows
      tiling the desktop as ViewMAX did; new windows cascade from the active one, and a saved state restores
      them floating
- [x] MAXVIEW controls only its own settings (D269): the Color Schemes dialog has left its Options menu — the
      system theme is Sapphire's, which CONFIGURE's Sapphire theme pages edit today and the control panel takes
      over when it comes; MAXVIEW keeps its own preferences, its programs list and its passwords
- [x] MAXVIEW as GEM's desktop: the desktop's background extends the whole screen, not only the area its windows
      cover; its windows float freely over it, moved, sized, topped and closed, beside the programs' windows, on
      Sapphire's windows, menus and resources. A "Computer" icon on the desktop, as Windows 95's, opens a new file
      manager window at the drives list. The file manager recognises the executable types: `.APP` and `.ACC` files
      are Sapphire programs, opened by SAPPHIRE in a window of its own; `.EXE` and `.COM` files are DOS64 programs,
      run at the command line, and control returns to MAXVIEW when they finish. Each program is shown with the icon
      of its `.icon` section, a generic one when it has none, and DOS64's own programs given theirs. MAXVIEW
      controls only its own settings; Sapphire's settings move to the control panel below. Its own accessories (the
      calculator and the clock) as Sapphire's; its HELP topic updated
- [x] The control panel: a Sapphire program of its own, `CPANEL.APP`, in `\DOS64\SAPPHIRE`, that holds every setting
      of Sapphire and of DOS64 that CONFIGURE edits today — the theme, the display's scale (SAPPHIRE.INI's `Scale`
      key, D269), the keyboard and mouse, the country and code page, the sound volume. As Windows 3.1's: a window
      showing an icon per category, and double-clicking an icon opens that category's options in a dialog of its own,
      with HELP on each. MAXVIEW's own settings (its colour scheme dialog, its file manager preferences) stay in
      MAXVIEW; the control panel takes over Sapphire's and the system's. Opened from MAXVIEW's menu and from the
      desktop, as Windows' Control Panel
- [x] Program groups in MAXVIEW: windows 3.x-style groups, each a window holding the shortcuts of the programs of
      its group, created, named and removed by the user, the shortcuts dragged or added from the file manager;
      double-clicking a shortcut runs the program, as the file manager does. The groups and their shortcuts kept in
      a file of MAXVIEW's, read at start-up and written when they change; a "Main" group with DOS64's own programs
      at first start
- [x] The SDK's part: Sapphire's documentation, a sample in `\DEV\SAMPLES` that opens a window with a menu and a
      dialog from its resources, with its icon, and its HELP topic
- [x] Sapphire Paint, a clean-room recreation of GEM Paint 2.01 as the proof of Sapphire: GEM Paint's sources are
      nowhere to be found, so it is recreated from watching the original run in the MS-DOS 6.22 VM and from its
      decompilation read only to learn what it does, as the clean room rule has the MS-DOS sources read (AGENTS.md),
      its code never translated or copied:
      - [x] The interface (D462): the window, the menu bar as GEM Paint 2.01 shows it with the items the original
            greys out greyed out, and the panels — the tool palette with the selected tool inverted, the sixteen
            inks in the original's grid order on a black band, the width slider with its scale, handle, width
            stroke and readout, and the right panel with the pattern preview, its name and the twenty-one patterns
            on a black band — on the one-pixel checker of GEM's desktop, with their selections working
      - [x] The picture canvas and the .IMG pictures: loading and saving byte-compatible with GEM Paint's, mono and
            four-plane, through the file selector, each picture in its own document window as the original has
      - [x] The tools' drawing: pencil, line, shapes, fill and marquee, with the Selection menu's items enabled by a
            selection, and the text tool with the Typeface and Typestyle menus
      - [x] The patterns: .PAT loading and saving byte-compatible, the swatches applying their fill, Make Pattern
            and the Edit Pattern dialog
      - [x] The dialogs: Brush Shape, View Picture, Size Picture, Paint Info and the Save and Save as dialogs
      - [x] Its own User's Guide, `PAINT.pdf` in `\APPS\PAINT` beside the program, in the style of the other
            manuals (D471), and what the recreation needed written down for the next ones
      - [x] The refinements observed from the original running in the VM: the brush tips retuned to its exact
            geometry and the toggle menus' texts swapped to name the action (D472), View Picture's overlay dragged
            to move the view (D473), Size Picture walking its size ladder (D474), Make Pattern grabbing a fixed
            16x16 block at the selection's corner (D477), Paint Info showing the quarter-page memory (D478), and
            the New Picture dialog laid out inside the host's dialog geometry limits (D479)
      - [x] New Picture asking the picture's width and height, any size allowed, beyond GEM Paint's full-size only
            (D475), and To Output and Snapshot deliberately omitted, DOS64 having no printers to send a picture to
            (D476)
      - [x] The microscope's 8x zoom mode, the width slider thickening every drawing tool, the brush shape picker,
            the rounded rectangle's corners and the three-click triangle and arched triangle (D480)
      - [x] The about box with its copyright text (D482), damage-tracked partial redraws so clicking the canvas no
            longer blinks the whole window, and pattern swatches showing their true colours (D481)
      - [x] PAINT.APP's own icon, shown by MAXVIEW in its file manager and groups (D483)
      - [x] Windows bitmaps (.BMP) opened and saved beside the .IMG pictures, the Save as dialog's format drop-down
            choosing between them and putting the chosen format's extension on the name (D484, D491)
      - [x] The marquee dragged inside a selection moving the selection's content, as GEM Paint does (D493)
      - [x] A marquee click forcing a 16x16 selection, as GEM Paint's does (D493)
      - [x] View Picture's scale fractional as GEM Paint's is, not integer-only (D493)
      - [x] The text tool editing within already typed text, not append-only at the caret (D493)
      - [x] The number of document windows settled: GEM Paint 2.01 holds two, Sapphire Paint eight, DOS64 having
            much more memory than the original's machine; the departure recorded in the User's Guide (D492)
- [x] A font enumerator: `sap_font_enumerate()` lists the TrueType and OpenType fonts in Sapphire's FONTS directory,
      each with the family, style and file name the font gives itself, so a program offers the fonts that are
      installed (D525)
      - [x] The family and style read from a font's `name` table, host unit tested (D525)
      - [x] The host's enumerator and the SDK's binding, the marshaling and the description unit tested, and the
            SDK reference entry (D525)
      - [x] Verified in the DOS64 VM: a program listing the fonts of `\DOS64\SAPPHIRE\FONTS` with their names
            (WRITE's Font dialog lists them and applies a chosen one, D526)
- [x] Pull-down menus under the host (D527, D528): a program's flush redraws an open pull-down over what it drew,
      and the program is told of a pull-down before it is drawn, so its items can be brought up to date first
      - [x] The pull-down redrawn after an intersecting flush, from every program's open menu (D527)
      - [x] SAP_EVENT_MENU_OPEN, sent before the pull-down is drawn, which the host draws at the next wait (D528)
      - [x] Verified in the DOS64 VM: Write's repaints leave an open menu intact, and a program's ticks show when its
            menu opens
- [x] Sapphire Write, a clean-room recreation of GEM Write, the same way Sapphire Paint recreates GEM Paint 2.01:
      GEM Write's sources are nowhere to be found, so it is recreated from watching the original run in the MS-DOS
      6.22 VM and from its decompilation read only to learn what it does, as the clean room rule has the MS-DOS
      sources read (AGENTS.md), its code never translated or copied; the interface as similar as possible, reading
      GEM Write's documents byte-compatible while its own saved format may be better, and the same editing
      algorithms as observed; its own User's Guide, as an
      additional application in `C:\\APPS\\WRITE` with its own package (D247), and what the recreation needed
      written down for the next ones. The original observed is GEM Write 1.0 (8/12/85, Lifetree Software for
      Digital Research), which holds one document window at a time:
      - [x] The interface: the menu bar as GEM Write 1.0 shows it — File, Edit, Search, Font, Page and
            Options with their items, GEM Write's Desk menu (its info item and the desk accessories) being
            Sapphire's right-aligned application menu (D418, D495) — the original's keyboard shortcuts (its
            Alt, Shift and Ctrl codes) and the items it greys out greyed out — and the document window with
            its full-path title, vertical scrollbar and "Page N Line M" status bar
      - [x] The document and its .DOC files: reading GEM Write's .DOC files byte-compatible — plain ASCII
            pre-wrapped at the display width, CR-LF line ends, the 0x14 paragraph-end symbol before each
            paragraph's last CR-LF, the 0x00 blank character, and 0x1A padding to a multiple of 128 bytes —
            typing, Enter inserting the paragraph-end symbol, and the cursor moving over the text without landing
            on the attribute symbols, as the original's does
      - [x] The text attributes: bold, italic and underline as the original's inline toggle symbols (0x12, 0x1D
            and 0x1F) applied to a selection, dragged or marked with F5 and F6, from the Font menu or Shift+F7,
            Shift+F10 and Shift+F9, rendered in the document, and Ctrl+F3 showing the symbols themselves as the
            original's marker glyphs
      - [x] The type: Sapphire's TrueType proportional fonts at variable sizes for the document text, where the
            original is monospaced only, the display width measured per character as the original's own
            proportional width table does — set in ARIMO.TTF at the Font menu's Size items, document-wide (D498)
      - [x] Word wrap and reformat: the display lines pre-wrapped at the margins, Auto-Reformat on and off, F8
            reformatting the paragraph, and the wrap point chosen at the last space before the right margin, as
            the original's REFORM module does — at the text area's width (D499)
      - [x] The ruler: shown above the text with the Page menu's Show Ruler and Hide Ruler, graduated in tenths
            of an inch with a tick at every column, its ">" and "<" margin symbols dragged on the ruler line to
            set the margins, diamond tab symbols placed and removed by clicking the ruler, and Shift+Tab setting
            a temporary left margin at the cursor, as the original's does — at 100 DPI in pixels, margins and
            stops in memory only until the .FMT increment (D500)
      - [x] The .FMT format files: reading GEM Write's 384-byte companions holding the margins, tabs and page
            format — the ruler stored as its ASCII line — with the Set Tabs & Margins dialog, a modeless panel
            while the ruler stays live behind it, and the Page Format dialog (document mode, pagination,
            justification, line spacing, page length, text begins and ends on, left margin)
      - [x] Its own file format for saving (D494): a single file per document instead of the .DOC/.FMT split — logical
            paragraphs never pre-wrapped, so the text re-wraps at any font, size or margin; explicit inline
            attribute markers instead of invisible toggle bytes; embedded commands and pictures as structured
            markers; margins, tabs and page format in font-independent 1/100-inch units inside the same file;
            UTF-8 text for the TrueType path; chunked, versioned and extensible, GEM Write not needing to read it
      - [x] Pagination: the "Page N Line M" status line, the page breaks as the original draws them, and the
            ..page embedded command (D505)
      - [x] The embedded commands, stored as plain text with ".." in columns 1 and 2 and interpreted at display
            time as the original does: ..page, ..HEAD, ..FOOT and comment lines (D506)
      - [x] Search: Find, Replace with its "Replace all?" option and F10 stop, Find Next and Replace Next, Go To
            page and line, and the original's "Unable to Find" alert (D507, D508, D509)
      - [x] The editing commands: Insert Line, Center Line, Delete Line, delete word and rest of line, and Move,
            Copy and Delete of a selection with the original's click-the-destination model (D510, D511, D512)
      - [x] Insert Text... and Insert Graphics... embedding pictures in the text as the format's picture
            anchors and IMGS chunk entries (D513, D514, D515): pictures imported from GEM Paint and
            Sapphire Paint — GEM Paint's .IMG files and its .GEM bitmap wrappers, whose sibling .IMG
            carries the pixels, and Sapphire Paint's .IMG and .BMP files — so a picture made in either
            paint program drops into a Write document. Departure from the original recorded in
            ARCHITECTURE (D514, D515): its vector .GEM pictures (GEM Write's own GEMLOGO.GEM sample
            among them) are refused, their rendering out of scope
      - [x] The dialogs: Find, Replace, Go To, Set Tabs & Margins, Page Format, Set Preferences and Short Cuts,
            the first-run personalization (the name) kept in WRITE.INF, and the about box with the original's
            credits and its "Licensed to:" name (D502, D503, D507, D508, D509, D516, D517, D518)
      - [x] The file commands through the item selector: New, Open, Save, Save As, Abandon and Quit, with
            UNTITLED.SWD as the default name and .BAK backups as the original keeps them (D519)
      - [x] Its own User's Guide, `WRITE.pdf` in `C:\APPS\WRITE` beside the program, in the style of the other
            manuals (D521), and what the recreation needed written down for the next ones, the differences
            chapter being that record
      - [x] Dogfooding the format: a tutorial written in SWD itself, with similar contents and the same spirit
            as GEM Write's included tutorial, shipping beside the program as the original's did (D522)
      - [x] WRITE.APP's own icon, shown by MAXVIEW in its file manager and groups, and the package putting its
            shortcut in a MAXVIEW group as PAINT's does (D520)
      - [x] The departures recorded in the User's Guide: no printers, so Print Draft and To Output are omitted as
            PAINT's were; the original's copy protection (serial number and disk initialization) not recreated;
            documents kept in memory instead of spilled to disk files, DOS64 having much more memory than the
            original's machine; F8 and Auto-Reformat with nothing to reformat, the logical paragraphs re-wrapping
            live at the current width (D504); and Ctrl+F3's symbols mode a byte view of the UTF-8 payloads rather
            than the original's toggle glyphs (D504), the rest recorded in the guide's differences chapter (D521)
      - [x] Per-character typeface, size and attributes: every character carries its own style.
            With a selection the Font commands format the selected characters; without one they
            set the caret's style for subsequently typed characters, never the whole document.
            Normal resets typeface, size and all attributes. The FONT chunk keeps the defaults for
            unmarked text
        - [x] The versioned SWD typeface marker, unified style rewrite and styled insertion that
              restores the following text's style, with native tests (D529)
        - [x] Mixed-family metrics, wrapping, baseline layout and drawing, native and VM tested (D530)
        - [x] The Font, Size and attribute selection/caret commands, menu state and document reset (D531)
- [x] The default color theme moves to a preset of its own named ViewMAX, the current Default kept under that
      name, and a new default theme is created in its place, based on purples and pinks and easy on the eyes
- [x] Every control panel category has a help topic of its own: the categories that today answer with "No help
      is available for this category." get real help text, as the Regional settings category has
- [x] Known bugs found in a review of Sapphire, its host, bindings, tools, programs and manuals, each fixed in a commit
      of its own
  - [x] SAPPHIRE and its library
    - [x] Choosing the first radio button of any group but a parent's first clears the previous group and leaves the
          chosen group's other buttons checked: `clear_radio_group()` never tests the chosen button itself for the
          group's flag (WRITE's Page Format dialog)
    - [x] `sap_send_message()` never reaches the target: the message is queued on the sender and delivered back to it,
          its data freed at once, and `SAP_EVENT_MESSAGE` always arrives with no data
    - [x] A dialog's Alt+letter, Enter's default button and F1's Help button act on disabled and hidden controls
          (MAXVIEW's greyed Remove answers Alt+R; the Control Panel's open tab answers its letter)
    - [x] Up in a pull-down opened with nothing highlighted lands on the item before the last instead of the last
    - [x] Dragging another program's window while a released one still wobbles drops the first one's picture without
          redrawing it, so it vanishes until something repaints it; the release test takes another program's picture for
          its own
    - [x] The file selector takes a typed wildcard path that matches something for a chosen name and returns it
    - [x] An alert's wrapped line longer than 127 bytes is cut silently, its tail lost
    - [x] Alerts and `sap_text_wrap_next()` break a line one word early when the fitting text ends exactly at a space
    - [x] The automatic scale without EDID rounds each axis up and takes the larger, giving fewer than 640x400 Sapphire
          pixels
    - [x] A typed character whose code is E0h is taken for a grey key and loses its character, so it cannot be typed
    - [x] `sap_resource_country_langid()` uses codes that are not DOS's `COUNTRY=` codes above 49: 081 asks for Hebrew,
          086 for Greek, 061 for Arabic
    - [x] `sap_draw_arc()` and `sap_draw_pie_slice()` compute angles wrongly outside the first quadrant, and a 0 to 3600
          sweep collapses to nothing
    - [x] `sap_draw_flood_fill()` stops part-way through regions larger than about half the surface: its stack of w*h
          entries takes two pushes per pixel and drops what does not fit
    - [x] GPOS class kerning (PairPos format 2) ignores the subtable's Coverage and sums every pair subtable of a lookup
    - [x] The font check refuses valid fonts whose simple glyphs carry the OVERLAP_SIMPLE flag
    - [x] TrueType collections never pass the font check: table offsets, already absolute, get the member's offset added
    - [x] Synthetic italic of outline fonts shears each glyph by its own bitmap's height, not the line's, so glyphs
          slant unevenly and the baseline shifts
    - [x] Bitmap fonts' bold and italic ink shifted into a clip rectangle from its left is not drawn on clipped redraws
    - [x] `sap_window_part_at()` reports the first three rows of the content and of the vertical scroll bar as the
          information line
    - [x] The square where a window's two scroll bars meet is never painted
    - [x] `FOCUS_FIRST` is never read: a dialog always starts on its first selectable control
    - [x] The host ignores the `key` of menu items and dialog controls, though the Developer's Guide says it
          chooses them, so PAINT's Escape for Undo did nothing
    - [x] `sap_draw_pattern_round_box()` fills one row out of step with `sap_draw_round_box_outline()`, spilling outside
          it at the corners
  - [x] Tools
    - [x] SRSC writes width and height 0 in every icon entry, so the exact-size PNG is never chosen
    - [x] SRSC reports line numbers too low after the first BEGIN ... END block: the block parsers count in a copy
    - [x] RSC2PNG does not follow the `RSHDR` to the `ICONBLK` table; it scans for a header GEM's `.RSC` files do not
          have, so it fails on real files such as `DESKTOP.RSC`
  - [x] MAXVIEW
    - [x] View > Show as icons is disabled at start-up and never enabled again, so a window shown as text cannot go back
    - [x] Exit with a failed save of the preferences is inverted: Cancel ends MAXVIEW and Exit keeps it running
    - [x] A tree folder that is an ancestor of the folder shown cannot be collapsed: `tree_find()` opens it again
    - [x] Expanding a tree folder with + leaves the selection bar on another folder
    - [x] The scroll position is neither reset nor clamped when a window's contents are read again, leaving the pane
          blank
    - [x] With a group window active, File > Open does nothing with the file chosen, and Find's Go To closes without
          showing the file
    - [x] A shortcut made by dragging a file onto a group window stores its path unquoted, so a path with spaces cannot
          run
    - [x] Show contents' own event loop throws away events for MAXVIEW's other windows, which then draw at their old
          places
    - [x] A short drag that ends on the dragged folder's own icon tries to copy the folder into itself
    - [x] Alt++ on an open folder skips subfolders that are already open, leaving their closed levels hidden
    - [x] MAXVIEW.INI's reader takes a # anywhere as a comment, cutting saved names, commands and paths that contain one
    - [x] The Sound effects preference is read by nothing: MAXVIEW never beeps, and the Clock's beeps ignore it
  - [x] WRITE
    - [x] Delete, Backspace and F4 remove a character's style markers with it, so the rest of the paragraph takes the
          deleted run's style
    - [x] Up and Page Up cannot move above a picture taller than one line, and Delete Line on it does nothing
    - [x] An edit that lowers the number of display lines leaves the old last lines painted below the text
    - [x] Typing or deleting that changes a line's height does not repaint the lines below it
    - [x] Center Line measures the line with its leading spaces, so centring a line again moves it off centre
    - [x] Insert Line and Center Line change the text without clearing or shifting the selection
    - [x] Replace All never ends when the replacement contains the search term: the search wraps into replaced text
    - [x] Page > Turn Insert Mode On/Off only changes the menu's text, typing always inserting; the manual and the
          tutorial describe an overwrite mode
    - [x] Menu commands chosen with the mouse do not cancel a pending Move or Copy, whose click then uses a stale range
    - [x] A drag that returns to its starting character leaves a live selection anchor behind
    - [x] A picture scrolled partly above the top is drawn over the ruler
    - [x] Text before a picture anchor in the same paragraph is wrapped at its last space even when it fits
    - [x] Deleted pictures stay in the picture store and are saved into every later `.SWD`
    - [x] Duplicate mnemonics: Save as and Abandon both A in File; the Page menu's toggles and Format all O
    - [x] The tutorial says Font > Size without a selection sets the whole document's size, and that PgDn and PgUp move
          half a screenful
  - [x] PAINT
    - [x] The line, rectangle, rounded rectangle, ellipse and freeform tools take no undo snapshot
    - [x] A freeform drag of 256 points writes past `ff_x` and `ff_y` on release, overwriting `ff_n`
    - [x] Undo after Size Picture does nothing: `apply_undo()` refuses a snapshot of another size
    - [x] Closing the top picture leaves no active document, though the next window is drawn active
    - [x] New Picture and Size Picture > Screen make pictures larger than the encoders take, which can never be saved
    - [x] A click inside a selection without moving it marks the picture changed and replaces the undo snapshot
    - [x] Live text is drawn unclipped on a full redraw, over the side panels
    - [x] View Picture's frame is PT_ZOOM times too large while the microscope is on
    - [x] A filled ellipse in a box of even width is shifted one pixel right, past the box
    - [x] Duplicate mnemonics: Typeface and Typestyle against Tools, Abandon against Save as, Complement against Clear
    - [x] The manual's Width Slider section says it sizes only the line and the pencil; it sizes the brush, the eraser
          and the airbrush too
  - [x] Control Panel and accessories
    - [x] Categories other than Start-up add their AUTOEXEC.BAT lines after the SAPPHIRE line, so they never run
    - [x] Time: changing one field writes all six, setting the clock back to when the dialog opened
    - [x] Regional: the Keyboard tab selects the country's usual layout when none is set, so OK adds a KEYB line
    - [x] Regional: `LH KEYB SP` or an indented KEYB line reads the layout as KEYB
    - [x] Serial ports: MODE's baud 11 (110) reads as 115200, and 115 is not expanded
    - [x] Display: OK always rewrites LOADER.INI and overwrites LOADER.BAK, and SAPPHIRE.INI, even with nothing changed
    - [x] System > Ignored says CONFIG.SYS has DOS= or STACKS= and that it has none, at the same time
    - [x] COMMAND.COM > COMMAND.INI shows ParameterChar's default & as blank: it is taken for a mnemonic marker
    - [x] Alt+C reaches the pages' Change and Check / clear buttons, never Cancel, and digit mnemonics cannot be typed
    - [x] The Clock's alarm rings only once: the minute it rang is never cleared, so it is silent the next day
    - [x] Clicking a field of the Clock does nothing, though the guide says a click selects it
    - [x] Switching the Clock to its alarm resets the alarm's time to 12:00 am while the alarm stays on
  - [x] Manuals
    - [x] The Developer's Guide prints a decision number in its Menus chapter
    - [x] The resource format chapter counts text offsets from the resource's start; they count from after its 16-byte
          header
    - [x] The reference's rule that a NULL handle returns 0, NULL or false is wrong for about a dozen functions
    - [x] Font resources are offered as a source of fonts, but SRSC cannot make one (nor a cursor resource)
    - [x] The User's Guide and HELP CPANEL say tabs are absent or offered only under conditions (cards, COM ports, XDF,
          sound); they are always shown
    - [x] HELP MAXVIEW and its Windows help say Tab reaches the accessories; it does not
    - [x] The guide says the attributes column and "sorted by" appear when the window is wide enough; they appear when
          its tree is hidden
    - [x] The guide and HELP MAXVIEW say opening a document starts its program; the Open Application dialog comes first
    - [x] The guide's "Type its password" step for taking a password away does not match MAXVIEW, which ignores it

**Exit criteria:** Sapphire's unit tests pass; SAPPHIRE hosts it and MAXVIEW runs on it, with several windows, and
passes its LEMU scenario; the SDK's sample builds on DOS64 with `CLANG`, carries none of Sapphire's components, and is
an `.APP` that runs in SAPPHIRE, started from MAXVIEW and with `SAPPHIRE NAME.APP`, and that the loader refuses when
anything else starts it; two programs and an accessory share the screen, each redrawing its windows as they are moved
over each other; the recreated GEM program (Sapphire Paint) runs and does what it did on GEM.

---

## M35. Video drivers

DOS64 draws on the framebuffer the firmware's GOP leaves it, in the mode the loader chose before leaving UEFI's boot
services (D012, D076), as Linux's efifb and simpledrm do: it works on every UEFI computer, but the mode cannot change
once DOS64 runs. Native drivers add what GOP cannot: other modes, such as 1440 or 2160 pixels across for VGA's 9-dot
text at an integer scale (D218), and the vertical blank, so that the VDM's screens do not tear. They only set modes and
give a linear framebuffer: no 3D, no video decoding. GOP stays the driver of every computer that has no other. The
drivers of real hardware start from Haiku's, which are MIT-licensed and do only modesetting, as DOS64 needs, rather
than from Linux's, whose display code is several times larger and needs Linux's DRM, memory managers and firmware
loading around it.

- [x] The display's EDID from the firmware's GOP, as VBE's DDC gave it: the loader copies the active one, else the
      one the monitor gave, into BootInfo; `DOS64_SYS_VIDEO_EDID` gives it to programs, and SYSINFO's Video page
      shows the display's name, maker, serial, size, preferred mode and EDID version (D219)
- [ ] The video driver interface: a driver lists its modes and the connected displays' preferred ones, sets a mode,
      gives the framebuffer, its stride and its pixel format, and waits for the vertical blank; GOP's framebuffer is
      the built-in driver, with the loader's mode as its only one; the console and the graphics modes lay themselves
      out again when the mode changes; a `VIDEO=` setting in CONFIG.SYS chooses the resolution, and SYSINFO shows the
      driver and its modes; decided in the decision log
- [ ] QEMU's and Bochs's standard VGA (`-vga std`, `-device bochs-display`): modes set through the DISPI registers,
      the framebuffer in BAR 0, as a driver loaded by `DEVICE=` or `DEVLOAD`
- [ ] VMware's SVGA II, which VirtualBox's VMSVGA adapter also offers: modes through its registers, the framebuffer
      and the FIFO's updates
- [ ] virtio-gpu, in 2D: a resource with its backing in memory, set as the scanout, flushed when it changes, the modes
      the display reports
- [ ] Intel: Haiku's `intel_extreme` imported with its license notice; modesetting on the generations it covers,
      starting with the one QEMU's and the test machines' have, the panel's and the outputs' modes from the VBT and
      EDID, then the later generations, one task each as they are taken on
- [ ] AMD: Haiku's `radeon_hd` imported with its license notice; modesetting through AtomBIOS's tables on the cards it
      covers, the outputs' modes from EDID
- [ ] NVIDIA: what modesetting needs, written down before any code: the older cards' VBIOS scripts, and from Turing on
      the GSP firmware NVIDIA signs and redistributes; then the tasks that follow from it, or GOP alone for them
- [ ] Display power: the screen blanked after a time without input and restored by a key or the mouse, as VESA VBE/PM's
      display states (INT 10h AX=4F10h) let programs do, the time set with POWER and CONFIGURE; with the native drivers,
      the display itself turned off and on

**Exit criteria:** In QEMU with `-vga std`, `VIDEO=1440x900` gives the console its 9-dot text at twice its size with
no squeezed dots, and the VDM's demos do not tear; with virtio-gpu and with VMware's SVGA II the same; on a real
Intel and a real AMD machine DOS64 sets the panel's native mode itself; every other computer still starts on GOP's
framebuffer as before.

---

## Additional programs

Programs that come with DOS64 besides those of MS-DOS, PC-DOS and DR-DOS, not scheduled in any milestone. Each goes
in `C:\APPS\NAME`, with its executables in `C:\APPS\BIN`, and is a package of its own, `NAME.PKG` (D247). Unix
programs put what goes in `/usr/share` in `C:\APPS\SHARE`.

- [ ] Add 7-Zip as a `third_party/7zip` submodule; document the pinned version (see decision D008)
- [ ] Build 7-Zip's console program as `7Z.EXE` with the SDK, including RAR support
- [ ] LEMU scenario: create, list, test and extract 7z and ZIP archives with long names; extract a RAR archive
- [ ] Add ClamAV as a `third_party/clamav` submodule; document the pinned version and its dependencies (decision D022)
- [ ] Rust for the SDK: a DOS64 target and its standard library, which ClamAV's `libclamav_rust` needs
- [ ] Single-threaded `pthread` stubs in the SDK for the mutexes and once-calls libclamav uses
- [ ] Port ClamAV's libraries with the SDK: zlib, bzip2, PCRE2, libxml2, json-c and OpenSSL
- [ ] Build `CLAMSCAN.EXE` and `SIGTOOL.EXE`; scanning files, directories and drives with a local database
- [ ] Port libcurl and build `FRESHCLAM.EXE` for database updates over HTTPS (needs M15)
- [ ] LEMU scenario: `CLAMSCAN` finds the EICAR test file with a database on a disk image; `FRESHCLAM` updates it
- [ ] Add doomgeneric (GPL-2.0, the id Software source made portable) as `third_party/doomgeneric` and build it as
      `DOOM.EXE`: mode 13h through `DOS64_SYS_VIDEO_MAP`, keyboard events, the timer; sound and music after M16
- [ ] Bundle the shareware `DOOM1.WAD` (version 1.9) unmodified, after checking that its shareware license
      (`LICENSE.DOC`, `VENDOR.DOC`) allows including it in DOS64; record the terms in decision D023
- [ ] LEMU scenario: `DOOM` starts the shareware episode, plays the demo, and responds to the keyboard
- [ ] Add MPlayer (GPL-2.0-or-later) as `third_party/mplayer` and port it with its built-in FFmpeg as `MPLAYER.EXE`:
      video through the native mode or a VESA mode, audio through the M16 syscalls, no threads
- [ ] LEMU scenario: `MPLAYER` plays a video file with sound, and LEMU's sound tool hears it
- [ ] Add rsync (GPL-3.0-or-later) as `third_party/rsync`; document the pinned version (decision D024)
- [ ] rsync: run the roles it forks (sender, generator and receiver, joined by sockets) as coroutines in one process
- [ ] rsync: local copies and the `rsync://` daemon protocol over TCP (needs M15); DOS attributes instead of owners
      and permissions, and FAT's two-second times taken into account
- [ ] rsync: the SSH transport through libssh2 (BSD-3-Clause) linked in, as no `ssh` child can run beside it
- [ ] LEMU scenario: `RSYNC` mirrors a tree with long names locally, from a host rsync daemon, and over SSH to the host
- [ ] Add Dropbear (MIT) as `third_party/dropbear`; document the pinned version (decision D025)
- [ ] `SSH.EXE` from Dropbear's client: password and public key logins, `known_hosts`, host keys and settings in
      `\DOS64\SSH`, and a VT100/xterm terminal emulator drawing through the video syscalls
- [ ] `SCP.EXE` with Dropbear's client linked in, as no `ssh` child can run beside it
- [ ] `SSHD.EXE`, a TSR: Dropbear's server driven from the timer and idle hooks, public key logins only by default
      (`AUTHORIZED_KEYS`), host keys made on first start; `SSHD /U` unloads it
- [ ] `SSHD`: shell sessions share the console: the remote side sees the screen as text and its keys go into the
      keyboard buffer, like a remote control program
- [ ] `SSHD`: the SFTP subsystem and `scp` served in the background, from the hooks, while the console stays usable
- [ ] LEMU scenario: `SSH` logs into the host; the host logs into `SSHD`, runs `DIR`, and copies files both ways with
      `scp` and `sftp`
- [ ] `FILE.EXE`: a port of Unix's `file` (Ian Darwin's and Christos Zoulas's, BSD-licensed), which tells what a file
      holds from its magic numbers, with libmagic and its compiled magic database beside it, built with the SDK on
      DOS64's API: its POSIX calls (`mmap`, `getopt`, `regcomp` and `regexec` among them) replaced by DOS64's or by
      code of its own, as the other ports do, and its magic extended for DOS64's own formats where it lacks them
- [ ] Add iperf3 (ESnet's, BSD-3-Clause) as a `third_party/iperf` submodule; document the pinned version
- [ ] Build it as `IPERF3.EXE` with the SDK on DOS64's API (needs M15): client and server, TCP and UDP, reverse and
      bidirectional tests, parallel streams, JSON output; its POSIX calls (sockets, `select`, `mmap`, timers) replaced
      by DOS64's, and the thread it starts for each stream by one loop over all of them
- [ ] LEMU scenario: `IPERF3 -c` measures TCP and UDP against an iperf3 server on the host, in both directions, and
      the host's client measures against `IPERF3 -s`
- [ ] Add Impulse Tracker (Jeffrey Lim's, BSD-3-Clause, `https://github.com/jthlim/impulse-tracker`) as a
      `third_party/impulse-tracker` submodule; document the pinned version and check that every part, its sound
      drivers, network drivers and documentation included, is under that license
- [x] The SDK for programs written in assembly, which the Impulse Tracker port shows: `dos64.inc`, NASM's include
      of DOS64's API, made from `syscalls.h` in the build so that it follows it (the call numbers, the `DOS64_E_*`
      errors, the flags and constants, the structures' members and sizes as `struc` names them), with macros for a
      call (RAX the number, RDI, RSI, RDX, R10, R8 and R9 its arguments, RAX the result or a negated error) and a
      program's entry and exit without the C library; installed in the SDK's sysroot and in `\DEV`, with NASM for the
      host in the SDK (D265); a sample, `sdk/samples/helloasm`, assembled with the SDK's NASM and linked with lld-link,
      staged in `\SAMPLES`; and the SDK's documentation of the ABI for assembly programs (the registers a call keeps
      and loses, the stack's alignment, Win64's calling convention for libdos64's functions)
- [ ] Impulse Tracker, a native port in assembly: a 64-bit `IT.EXE` written in x86-64 assembly for NASM, assembled
      with the SDK's NASM and linked with lld-link, calling DOS64 through `dos64.inc` with no C library, to show that
      DOS64's programs can be written in assembly as DOS's were. Its 16-bit real-mode sources for Turbo Assembler are
      translated module by module from `IT.ASM` and the `IT_*.ASM` files, each routine beside the one it comes from:
      segments and far pointers become flat 64-bit addresses, EMS and XMS become memory DOS64 gives, the 16-bit
      arithmetic the code counts on (its wraparounds and carries) is kept where it matters, and what drove the
      hardware becomes DOS64's calls. What the program does stays the original's: its screens, keys, editors, file
      formats (IT, S3M, MOD, XM and the samples it loads) and playback, checked against it running in the VDM. First a
      plan in the decision log: the order of the modules, and how far each is translated before the next
- [ ] Impulse Tracker: the screen. Its 80x50 text screens, with the characters it redefines for its borders, sliders,
      scopes and sample views, drawn on DOS64's console with its own font, or in a graphics mode through
      `DOS64_SYS_VIDEO_MAP` where the console cannot load one; the keyboard through DOS64's key events, with the
      keys IT reads from the scan codes, and the mouse through DOS64's
- [ ] Impulse Tracker: the sound. Its software mixer, from its mixing sound drivers (interpolation, volume ramping
      and the resonant filters included), translated to x86-64 assembly, its output through `DOS64_SYS_AUDIO_*` (M16),
      so it plays on every card DOS64 drives; the drivers for cards that mix themselves (the Gravis UltraSound's, the
      AWE32's) are not ported. Rendering a song to a WAV file, as IT's disk writer does, with the same mixer, and the
      WAV files of a few songs compared with those the original renders in the VDM
- [ ] Impulse Tracker: MIDI output and input through DOS64's MIDI, where DOS64 has it, and the network jamming of
      its network drivers through DOS64's sockets
- [ ] Impulse Tracker: in `C:\APPS\IT` with its package (D247), its HELP topic, `/?` and the program's own
      documentation; its configuration and the files it keeps in `C:\APPS\IT`
- [ ] LEMU scenario: `IT` starts, loads a module, plays it, and LEMU's sound tool hears it; the pattern, sample and
      instrument editors take keys and the mouse; a song saved and loaded again is the same; a WAV file rendered from
      it is the sound played
- [ ] Add cdparanoia (Xiph's, the program GPL-2.0-or-later and its libraries `libcdda_interface` and
      `libcdda_paranoia` LGPL-2.1-or-later) as `third_party/cdparanoia`; document the pinned version and the licenses
- [ ] cdparanoia: its interface's DOS64 section, reading a drive's audio sectors with READ CD through
      `DOS64_IOCTL_SCSI` and the table of contents with READ TOC, instead of Linux's SG and CDROM ioctls; drives named
      by their letter (`-d E:`); built as `CDPARANOIA.EXE` with the SDK on DOS64's API, in `C:\APPS\CDPARANOIA` with its
      package (D247) and its manual
- [ ] LEMU scenario: `CDPARANOIA` rips an audio CD's tracks from an ATAPI and a USB CD drive to WAV files that match
      the CD image's audio, with paranoia's checks on, and `-Q` lists its table of contents
- [ ] A CD and DVD burner: cdrtools' `cdrecord` (Jörg Schilling's, CDDL-1.0) or cdrkit's `wodim` (its GPL-2.0 fork),
      with `mkisofs` or `genisoimage` beside it; decide which by their licenses, their support of DVD and Blu-ray
      media and how much of their SCSI transport has to be replaced, and record it; added as a `third_party`
      submodule with its pinned version
- [ ] The burner: its SCSI transport's DOS64 section, sending its commands through `DOS64_IOCTL_SCSI` (the drive
      locked with `DOS64_IOCTL_LOCK_VOLUME` while it writes), drives named by their letter (`dev=E:`), `-scanbus`
      listing DOS64's CD and DVD drives; built with the SDK on DOS64's API as `CDRECORD.EXE` or `WODIM.EXE`, with
      the ISO 9660 image maker, in `C:\APPS` with its package and manuals
- [ ] LEMU scenario: the burner writes an ISO image made from a tree with long names (Joliet and Rock Ridge) to a
      blank CD-R and DVD-R in an emulated writer, and to a CD-RW it blanks first, and DOS64 reads the disc back; audio
      tracks from WAV files; tested on a real writer too
- [ ] Add smartmontools (GPL-2.0-or-later) as `third_party/smartmontools`; document the pinned version
- [ ] smartmontools: its `os_dos64.cpp`, the DOS64 section beside `os_linux.cpp` and `os_win32.cpp`: SCSI devices
      and SAT through `DOS64_IOCTL_SCSI`, the identity through `DOS64_IOCTL_IDENTIFY`; and the ATA commands
      (SMART's self-tests, logs and settings) and NVMe admin commands it sends, which `DOS64_IOCTL_SMART` alone does
      not give: an ATA and an NVMe pass-through IOCTL in DOS64's style, in `<ioctl.h>`, for AHCI's, IDE's and NVMe's
      drivers and USB bridges' SAT (a public header change, for the user's approval)
- [ ] `SMARTCTL.EXE` built with the SDK on DOS64's API: `-i`, `-H`, `-A`, `-a`, `-x`, `-t short|long`, `-l` logs,
      `--scan` naming DOS64's drives (`C:`, or the disk by its BIOS-style number), in `C:\APPS\SMARTMON` with its
      package and manuals; `smartd` left out, as DOS64 runs no daemons (SMART warnings at start-up are DOS64's own)
- [ ] LEMU scenario: `SMARTCTL` reads the identity, health, attributes and logs of an emulated SATA disk on AHCI and
      IDE, an NVMe disk and a USB disk behind a SAT bridge, and runs a short self-test; tested on real drives too
- [x] `QEMUGA.EXE`, QEMU's guest agent as a TSR, in `\DOS64` (D401): the protocol of qemu-ga (guest-sync and
      guest-sync-delimited, guest-ping, guest-info, the system's information, time, drives and network cards, files,
      guest-exec and guest-shutdown; the rest refused as disabled) over a virtio console port, through a new
      `VIOCON.SYS` whose ports are character devices (`QEMUGA$` for `org.qemu.guest_agent.0`), or a COM port; its
      HELP topic, CONFIGURE page, the User's Guide's QEMU section, unit tests and the LEMU scenario `tests/lemu/qemuga`
- `PMSET.EXE`, DOS64's power management, in `\DOS64` (D406): the disks parked, the monitor turned off, the computer put
  to sleep and switched off after minutes without use, each of them or none, as the user asked on 2026-12-25:
  - [x] The kernel's power timers: the time since the last key, mouse movement or disk transfer, and four settings in
        minutes, 0 for never: the disks' standby (DISK), the monitor's (MONITOR), sleep (SLEEP) and switching off
        (OFF); `POWERSAVE=` in CONFIG.SYS, and `DOS64_SYS_POWER_TIMERS` to read and change them (a public header
        change, approved by the user); unit tested
  - [x] The monitor: the screen blanked after MONITOR minutes, in text modes and in graphics modes drawn from a
        surface, and drawn again by a key, which wakes it and is not typed, or by the mouse
  - [ ] The monitor in the native graphics mode, whose display programs and the VDM draw on themselves: their drawing
        kept off the screen while it is blank
  - [ ] The monitor turned off, not only blanked, through the native display drivers' power states (DPMS), with M35's
        display power
  - [x] The disks: after DISK minutes without a transfer, ATA's STANDBY IMMEDIATE to AHCI's disks and START STOP UNIT
        with the STANDBY power condition to USB's; the next transfer spins them up again
  - [ ] The disks: NVMe's, put in a non-operational power state after DISK minutes, or handed to its autonomous power
        state transitions (APST) with DISK as their idle time
  - [x] Switching off after OFF minutes: the volumes closed and the computer off through ACPI's S5, as `POWER_OFF`
        does
  - [ ] Sleep, ACPI's S3, the kernel's part: `\_PTS(3)`, the SLP_TYP of `\_S3`, the FACS's waking vector pointing at
        a real-mode trampoline that returns to long mode, the processors' state (control registers, GDT, IDT, MSRs, the
        local APIC and the I/O APICs, the timers) saved and restored, `\_WAK(3)`
  - [ ] Sleep: a suspend and a resume callback for drivers in `<dos64/driver.h>` (a public header change), and the
        built-in drivers brought back after a resume: PS/2, AHCI, NVMe, the USB controllers, the network cards, the
        sound cards
  - [ ] Sleep after SLEEP minutes, woken by a key, the mouse, the power button or the RTC's alarm; until then
        `DOS64_SYS_POWER_TIMERS` refuses a SLEEP time as not supported; `tests/lemu/pmset` then suspends the computer
        (`-global ICH9-LPC.disable_s3=0`) and resumes it (the monitor's `system_wakeup`), with the keyboard, the disk
        and the network working after it
  - [x] `PMSET.EXE`: `/DISK:`, `/MONITOR:`, `/SLEEP:` and `/OFF:` in minutes or `OFF`, the settings shown with no
        switch, applied at once and written to CONFIG.SYS's `POWERSAVE=`; its `/?`, HELP topic and the User's Guide's
        power management section
  - [x] CONFIGURE's page for `POWERSAVE=`
  - [x] The SDK: `dos64_set_power_timers()` in libdos64, its SDK Reference entry, and M33's `power` sample showing the
        settings
  - [x] LEMU scenario `tests/lemu/pmset`: the monitor blanked and woken by a key that is not typed, the SATA disk sent
        STANDBY IMMEDIATE and the USB disk START STOP UNIT (seen in QEMU's traces), PMSET's output and the line it
        writes, and the computer switched off after its time

## Known bugs

Faults seen on real hardware and not fixed yet. Each is fixed, or moved into a milestone's tasks, when it is looked
into.

- [ ] PC Player's Benchmark at 640x480 shows glitches
- [ ] DOOM's test for faster PCs: the diskette icon of loading appears and the scene freezes; not always reproduced
- [ ] DOOM's timedemo stutters all the time
- [ ] DOOM suddenly stops receiving the keyboard's keys
- [ ] HDA.SYS detects no monitor connected to the graphics cards' HDMI or DisplayPort outputs, on a machine with an
      NVIDIA card (01:00.1, codec 10DE00AF) and an AMD one (09:00.1, codec 1002AA01): "has no way to play" and "no
      display connected" for both, though monitors are connected to them (the board's codec at 09:00.6, with nothing
      connected, is the only device DOS64 found); the kernel's log is `docs/bugs/hda-no-display-klog.txt`
- [x] WRITE's symbols mode (Ctrl+F3) kept the previous view's line breaks when toggled with a clean layout
      cache: the cache guard compared the width and the line height but never the mode, so the byte grid
      drew the character view's lines until the next edit; found while adding per-character sizes, whose
      per-line metrics also depend on the mode, and fixed by comparing the mode in the guard
- [x] Sapphire's pull-down menus leave ghost pixels when switching titles with the arrow keys, and after closing
- [x] MAXVIEW's "Name Conflict During Copy" dialog's field overlaps its buttons
- [x] MAXVIEW's Open Application and Open a File dialogs' field runs on behind their buttons (the field is
      430 wide and the buttons sit on its row), and its Find File dialog's list runs on behind its buttons
      row, so the list takes the clicks meant for the Go To button; the Assign / Remove dialogs' field and
      lowest protection radio likewise run on behind their buttons row, as do the New Folder and Display by
      Wildcard dialogs' fields (the layouts come from the original hand-built dialogs, kept as-was when they
      moved into DIALOG resources)
- [x] MAXVIEW's Help topics and Information dialogs' OK button overlaps their last text row: the button sits at
      the root's height minus 30, inside the last row (the layout comes from the original hand-built dialogs,
      kept as-was when they moved into DIALOG resources); the Disk Information dialog's centered OK button
      likewise overlaps its "Bytes available" row
- [x] Under the FreeGEM preset, whose title bars are red on red as measured from OpenGEM, window titles and
      selected list lines draw invisibly: the host fills them with the solid title background colour and draws
      the text in the same colour instead of applying the theme's title pattern
- [x] The Configure Application dialog's icon-set list draws its icons stacked over its labels: the host
      passes each visible line's height to the list's painter, which positions the icons as if it were the
      whole list's height; and its eighth document field overlaps the Install button, taking the clicks
      meant for it (the layout comes from the original hand-built dialog, kept as-was)
- [x] Sapphire shows no mouse pointer
- [x] MAXVIEW's self-drawn interface and the programs' Sapphire windows did not coexist: MAXVIEW's own windows
      are Sapphire windows now (the MAXVIEW-as-desktop task above), drawn in z-order, and the flush cascade no
      longer answers a program's own flush with a redraw to itself
- [x] During a window drag the windows underneath redraw only when the drag ends, so their pixels are stale
      under the translucent dragged window until the release
- [x] Sapphire's menus draw a keyboard shortcut's underline marker at the text's own height, so it overlaps the
      letter instead of underlining it
- [x] The menu bar's application-name menu sits among the other titles instead of right-aligned and separated
      from them
- [x] The accessories do not get their own menu: they go inside the application's menu
- [x] MAXVIEW's tree view draws the tree arm beyond the [+] box, overlapping it
- [x] A window's text field draws text beyond the window's bounds: in the `C:\*.*` window the information
      line's "3 file(s)." runs past the window's right edge, "(s)." falling outside it
- [x] MAXVIEW's Set Preferences dialog is broken: its layout is completely out of place
- [x] Ctrl+C is not intercepted by Sapphire: pressing it in a Sapphire program kills back to the DOS64 prompt
      instead of reaching the program
- [x] Sapphire's keyboard shortcuts do not work at all
- [x] Changing the menu bar's title does not close the previous pull-down: the old menu stays open under the new
      one
- [x] There is no way to choose whether a window shows the tree sidebar: on load one window always has it and the
      other does not, and new windows never have it
- [x] The calculator accessory takes over the whole desktop for itself instead of floating over it with the rest
      of the windows, as an accessory does
- [x] Since booting through the mini file system drivers, the start-up logo appears late, read through them: the
      bootloader reads `LOGO.SYS` itself, beside DOS64.SYS, and hands it to the kernel, which shows it before any file
      system driver runs
- [ ] CONFIGURE can leave duplicate keys in the INI files its writers edit: adding or replacing a key without
      removing the other lines the reader recognizes leaves several values for one setting, and which one wins
      depends on the reader (SAPPHIRE.INI's Scale and LOADER.INI's resolution= take the last); CPANEL's writers
      remove the duplicates they recognize
- [x] Sapphire Write's Font menu sizes are em sizes, not pixel heights: Size N loads the font at an
      N-pixel em (the host's font_load takes the em in pixels, applied with FT_Set_Char_Size at
      72 DPI), so the visible text is smaller than the number suggests — measured in the VM at the
      default display scale, Size 16 gives a 12-pixel cap height and a 19-pixel line height, Size 12
      a 9-pixel cap and a 14-pixel line. What a Size item should mean (em, cap height, line height,
      points) needs deciding
      Decision: the sizes stay em sizes, and the default size becomes 12, so a new document opens at
      the size the user expects
- [ ] Sapphire's open pull-down menus are cut by the program's own redraws: the host draws the menu
      over the shared canvas only on menu events, never after a program's present, so any redraw the
      program makes while a menu is open paints over it. Seen in Sapphire Write, whose cursor blink
      timer redraws its line every 500 ms: reproduced with the document's text and cursor printed
      over the open File menu's items. The host should redraw the open pull-down after a program's
      present that intersects it, or give programs a menu-open query — none exists in the SDK today,
      so the program cannot know a menu is open
- [x] Sapphire Write repaints the whole window on every keystroke: the editing paths called
      mark_full(), which fills the entire content with paper and redraws every visible line, so
      typing blinks the whole page
      Fixed: edits now mark only the damaged lines — the paragraph they re-wrap, one line beyond
      each end, and to the bottom of the text area when the line count changes — and the blink
      timer marks the line below the cursor too, whose page-break rule lives in the cursor
      line's slot. Verified in the VM: typing, Enter, Backspace joins and line-count changes
      render without ghosts, and the page-break rule survives blink cycles
- [x] No list of the available fonts anywhere: Sapphire Write hardcodes ARIMO.TTF (the SWD FONT
      chunk's name is not honored on load either), and Sapphire offers no way to enumerate the
      TrueType fonts installed in C:\DOS64\SAPPHIRE\FONTS. Direction given: Sapphire itself should
      have a TrueType font enumerator — an SDK/host API listing the installed fonts — which
      programs such as Write's Font menu can then offer. Checked: no such API exists today —
      the SDK, lib/sapphire and the host offer only per-file font load, free, render and measure,
      and no outline-font concept; the enumerator remains to be added. Fixed (D526): the
      enumerator arrived on devel and Write's Font > Font... dialog lists the installed fonts by
      family and style and honors the FONT chunk's name on load, verified in the VM
- [x] Sapphire's CRT gets no environment data: LLVM libc's environment manager is never initialized, so getenv()
      page-faults inside a Sapphire program (seen in CPANEL.APP, in
      `__llvm_libc_23_1_8_::internal::EnvironmentManager::get_instance()`); the CRT should receive the program's
      environment and initialize it, so getenv() and the rest work
- [x] The dotted line separating some components stops drawing in the middle: visible in the file browser below the
      path field, where the separator draws only part of its width
- [x] Large lists, such as the control panel's keyboard layout list, have no scrollbar: one should appear
      automatically when the number of items exceeds what the list's height shows, and disappear when they fit
- [x] Text labels do not wrap at the end of their container: a label longer than its object draws past the
      container's edge instead of continuing on the next line (CPANEL's explanation lines are kept short by hand for
      this reason)
- [x] The control panel's Time category date/time tab spaces and sizes its fields unevenly: the gap between the day
      and month boxes differs from the month and year one (10 against 2 pixels), and the boxes' widths differ (40,
      48 and 56), the same in the hour, minute and second row; the fields should be equal in size and evenly spaced
- [x] In all dialogs the button row sits flush against the dialog's bottom border: the framework puts the buttons at
      the content's height minus 26 with a height of 22, leaving no margin below them; there should be at least 8
      pixels between the buttons' bottom border and the dialog's bottom
- [x] The control panel's Network category Wi-Fi tab shows a passphrase as typed: Sapphire's fields have no secret
      flag that masks them (CONFIGURE shows a star per character); the field is cleared as soon as the network is
      added and the list never shows the passphrase, but it is visible while typing
- [x] The control panel's Disks category shows the disk security Master and User Keys as typed: Sapphire's fields
      have no secret flag that masks them (CONFIGURE shows a star per character); the fields are wiped as soon as OK
      passes validation, but the keys are visible while typing and while a validation alert is up
- [x] Pressing a window's title bar while a menu is open freezes the whole desktop: no click or key is answered
      (seen with MAXVIEW's Groups menu open and a press on the Disk Drives window's title bar; QMP's info registers
      shows the CPU halted in its idle loop with interrupts enabled and no timer interrupt arriving)
- [x] Alt+letter does not drop down a menu, though MAXVIEW's Help on Menus says it does: the host opens a menu only
      on a mouse press on its title, and the keyboard (arrows, Enter, Esc) works only once a menu is open
- [x] Ctrl+Backspace does not empty a text field, though MAXVIEW's Help on Dialogs says it does (seen in the Rename
      Group dialog, where the typed text was appended to the field's contents instead)
- [x] The old dialogs' controls overlap in their resources: New Folder's field and buttons share rows and columns,
      as the preferences dialog's do, and draw on top of each other; the program groups' new dialogs are laid out
      without overlaps
- [x] Window titles are not centered and draw on the title bar's own background: in real ViewMAX 2 with the
      default theme the title sits centered in the bar, in black text on a solid white box of its own, not on
      the bar's pattern (captures at https://www.seasip.info/Gem/History/viewmax2.html); the other themes
      should be checked against real ViewMAX 2
- [x] The dialogs' buttons do not match ViewMAX 2's: Help, represented only by the `?` character and not the
      word, then Cancel, then OK, right-aligned in that order; this affects all current dialogs except the
      Find File dialog, which keeps its Cancel at the left, Go To in the center and Find at the right
- [x] The keyboard acceleration's underline marker sits too near the text: ViewMAX 2's captures
      (https://www.seasip.info/Gem/History/viewmax2.html) show it lower, with a clear distance below the
      letters' lower part
- [x] Windows and dialogs have no 3D bezels or shadows: the ViewMAX 2 captures
      (https://www.seasip.info/Gem/History/viewmax2.html) show raised borders, light on the top and left edges
      and dark on the bottom and right, with a drop shadow offset to the bottom-right of each window and
      dialog
- [x] Check boxes, radio buttons and push buttons show no focus indicator: SAP_OBJ_STATE_FOCUSED is drawn only
      for text fields (the cursor bar), so in every dialog the keyboard focus on a check box, radio or button is
      invisible; ViewMAX 2 draws a dotted focus rectangle around the focused control's label
- [x] Buttons have inconsistent sizes: except for the help button's width, all buttons should be the same size
      as the control panel's dialog buttons are now, the help buttons' height included: every push button is 72 by 22
      pixels at least, wider when its label needs it, and 8 pixels clear of its dialog's right and bottom
      borders (D437)
- [x] Fonts are not all in `C:\DOS64\SAPPHIRE\FONTS`: every font moves there, and a font whose path is not given
      is loaded from that directory
- [x] Sapphire's controls (scroll bars, buttons, widgets) keep ViewMAX 1's 2D look although ViewMAX 2 was the
      target: the captures at https://www.seasip.info/Gem/History/viewmax2.html show 3D controls, so they get
      the same 3D treatment the windows and dialogs got: push buttons, scroll bars and title bar
      boxes are raised boxes measured from the captures, and check boxes, radio buttons, fields, lists and
      tabs, which the captures show flat or not at all, get the same relief (D438)
- [x] Window titles are surrounded above and below by the title bar's pattern: the title should
      reside in a completely white square, with no pattern showing above or below it: its paper box is as high
      as the title bar (D439)
- [x] Scroll bars' arrows are inverted: the upper arrow points down and the lower arrow points up (window and
      list bars share the arrow drawing, so both are affected)
- [x] Raising a window by clicking its title bar can leave the desktop half-redrawn: seen after clicking the
      Main group's title bar while the control panel's window overlapped it, when windows drew half-overlapped
      with smeared contents (the control panel's icons left behind at the edges, scroll bars floating, the
      raised group's client area empty white, fragments of other windows' text in wrong places) and the
      picture kept changing between screenshots with no input; reproduced twice, the second time on a clean
      boot with a single clean click, on the D434 build too; cause unknown
- [x] The control panel's icon window has no keyboard navigation: the mouse alone reaches the categories, so
      they cannot be selected, opened or left from the keyboard; the arrows or Tab should move the selection
      between the icons and Enter open the selected category's dialog
- [x] Dialog title bars stop several pixels short of the dialog's border instead of reaching it: the title
      strip's fill is inset from the frame, so the strip's ends leave a margin before the side borders; the
      ViewMAX 2 captures (https://www.seasip.info/Gem/History/viewmax2.html) show the title bar running the
      full width of the dialog up to its border: the strip runs from outline to outline, and the title stands
      in a white box on it, black on white (D442); the user then chose the captures' own look, the strip
      inset in the dialog's face with the title in a white box (D443)
- [x] Dialogs paint their whole frame in the paper white of a standard window's content area: the ViewMAX 2
      captures (https://www.seasip.info/Gem/History/viewmax2.html) show the dialog's face — the area around
      the content and under the buttons — in a background of its own, different from standard windows'
      white content, with the white content area inset inside it: the host fills the frame with the theme's
      face and draws the controls in an inset white panel, the button row under it (D441)
- [x] The first click after Sapphire opens is sacrificial — it is lost: the pointer moves but the
      click does nothing (no menu drops down, no window raises); the next click works. Repro: boot
      into the Sapphire desktop and click a menu title once. Why is it lost — the guest pointer
      driver not ready yet, the host dropping the first button transition, or the event queue not
      draining yet?
- [x] Dragging a window should make it transparent and wobble; that is far from what it is doing
      Details: drag_render (apps/sapphire/host.c, D414) already does both: its first render repaints the
      desktop without the window (draw_desktop_skip), saves the footprint (host_draw_save) and draws the
      window with translucent_theme() (every colour alpha 128) over the saved underneath; the wobble is a
      decaying horizontal sine, amplitude 4 px, decaying every other tick (wobble_start/wobble_tick/
      wobble_offset), each present blocking ~40 ms for vsync. Whether the transparency actually shows
      depends on the draw primitives honouring the alpha field; what exactly looks wrong needs a capture.
      Fixed: the host moves a picture of the window, half translucent over what is under it, its title bar at
      the pointer and the rest hanging from it on a spring that settles after it is let go (D450).
- [x] Clicking on a window makes all the windows below it redraw, and itself: specifically when trying
      to start a drag operation, the window becomes totally transparent and makes everything below redraw
      Details: raising a window calls draw_desktop, which repaints the background and every frame and
      broadcasts a full-surface REDRAW to every program (host.c, D253) — by design, but heavy. On drag
      start drag_render's first render repaints the desktop without the window and the window's content
      arrives only via the queued redraw, so until the program processes it the window shows its frame
      only ("totally transparent"). Check the drag-start sequence still delivers the content redraw
      promptly after the D446 per-window repair scoping.
      Fixed: the host paints only the region a change touches and asks only for the contents of the windows
      that show in it; a press on a title changes nothing until the pointer moves; MAXVIEW draws the windows
      an event changes instead of all of them (D449).
- [x] The mouse cursor leaves a ghost whose color depends on the color of the window element behind the
      current window
      Details: pointer_draw (host.c) computes each cursor pixel's ink from the background — the screen
      mask clears to black and the cursor mask inverts the pixel — so the outline colour follows what is
      behind. pointer_erase restores the saved pixel only where pointer_read() == pointer.ink[i]; if the
      background changed between draw and erase the comparison fails and the inverted pixel is left
      behind: a ghost coloured by the background. Masks: arrow_masks, hand_masks, forbidden_masks,
      stop_masks (host.c).
      Fixed: drawing takes the pointer off the display before it writes under it, instead of guessing from the
      colours afterwards what was drawn over it (D447).
- [x] Closing the calculator has given an exception: page fault at 10115f2cf (error 6, address
      1015cf010) in MAXVIEW.APP, offset 1e2cf
      Details: verified by objdump on the staged MAXVIEW.APP (PE32+): offset 0x1e2cf lies inside
      llvm-libc's memcpy (symbol at 0x14001e0b0); the faulting instruction is the SSE store
      movaps %xmm1,0xb0(%rbx,%rdi,1) in memcpy's copy loop; error 6 is a user-mode write to a
      not-present page at 0x1015cf010 — a wild destination pointer; load base 0x101400000. The caller is
      not identified (no stack trace, no line info); needs the kernel's exception dump with a stack
      trace to name the close path that memcpy's with a bad destination.
      Fixed: closing it repaints every window, and MAXVIEW drew the labels of a window with no content, a
      minimized one, cut to 0 characters: the copy's length wrapped and ran over its heap. Minimizing a
      MAXVIEW window crashed the same way. MAXVIEW draws nothing in a window with no content, and cutting a
      name to 0 characters gives an empty one.
- [x] A scrollbar cannot be dragged
      Details: sap_window_part_at (lib/sapphire/src/window.c) returns SAP_PART_VSLIDER/HSLIDER only
      within the slider thumb's span on the track; before/after the thumb it returns PAGE_UP/PAGE_DOWN/
      PAGE_LEFT/PAGE_RIGHT. Drag continuation in window_event (host.c) converts movement via
      sap_window_slider_first. Failure points to check: the thumb hit span, the press edge detection
      (win_was_down) and the movement-to-position conversion.
      Fixed: the release told the program the first line was 0, so the bar went back to the top as the button
      was let go. It gives the line the drag ended at, the program hears of each line once, and a queue that
      never empties no longer drops events.
- [x] Launching a .EXE/.COM does not bring the application full-screen
      Details: not yet traced. Known pieces: the launch path is host_exec_dos (referenced in
      apps/sapphire/input.c), which leaves keyboard key-event mode while the DOS program runs, and
      apps/sapphire/main.c wraps the session with dos64_video_save_restore. What should happen — save
      the Sapphire framebuffer, give the video to the program, restore on exit — and where it breaks is
      unknown.
      Fixed: the host gives the program the text screen SAPPHIRE was started from, and sets and maps the
      graphics mode again when it ends (D448). It never left the graphics mode, and a program that did took
      the display's memory away from Sapphire. Enter DOS commands, which faulted, starts COMMAND.COM.
- [x] It is impossible to close all the windows in MAXVIEW
      Details: by design (D253), not a defect: view_window_event's SAP_EVENT_CLOSED (apps/maxview/
      view.c) deliberately sends the last window up a level instead, "so the desktop is never empty" — a
      group window that is the last becomes the drives' window. Changing it is a design decision.
      Fixed: the last window closes as the others do; Computer, New Window or Ctrl+N opens another (D451).
- [x] Groups do not appear on the desktop as they should when they are closed
      Details: groups are MAXVIEW windows; closing one runs the same SAP_EVENT_CLOSED path
      (window_remove, or the last group window becomes the drives' window). No minimized-group-icon-on-
      desktop representation exists in the code — the desktop draws only its own icons
      (draw_desktop_icons). Needs a design for what a closed group leaves on the desktop.
      Fixed: a group whose window is closed is an icon on the desktop, below Computer; a double-click opens
      its window again (D452).
- [x] In the global password dialog the Cancel button is rendered as a diamond: a problem with the
      compilation of the binary resources
      Details: root cause known — tools/srsc/srsc.c's build_dialog_data holds the pointer
      obj = payload.data + objects_off + i*RSRC_OBJ_SIZE across the text buf_put, which can realloc; the
      text-offset write then lands in freed memory, the record keeps text offset 0, and the string read
      at payload byte 0 (the object count) renders as an ATASCII diamond. Verified earlier: 4 corrupted
      records in maxview.srs (D107/D114/D116 root titles, D117 Cancel button); the corrupted set can vary
      between builds since it depends on realloc behaviour. The fix is one line: recompute obj after the
      text buf_put. build_menu_data and the stringtable writer already recompute payload.data and are
      safe.
      Fixed: SRSC finds the record again after adding its text, which may move the payload.
- [x] Mouse clicks on pull-down menu items hit the wrong item, a separator or nothing: the host's
      hit-test geometry does not match the draw
      Details: root cause found — commit bd15d9dc (D427, the mnemonic underline row) grew the draw-side
      metrics in lib/sapphire/src/control.c (menu bar line height +2 -> +5, pull-down item height
      font->height -> font->height + 2, items starting at font->height + 6) but did not update
      apps/sapphire/host.c's menu_event mouse hit-test, which still uses the pre-D427 geometry (items
      starting at font->height + 3, each font->height tall — exactly matching the old draw). The hit
      rectangles drift 3 + 2*i pixels above the drawn item i. With the default font (height 8): drawn
      item i spans rows 14+10i..23+10i, hit-tested at rows 11+8i..18+8i. Clicks land on the item below,
      on a separator (swallowed), or beyond the last item's hit span (no pick at all; the press just
      closes the menu). Keyboard selection is index-based and unaffected, which is why keyboard-driven
      testing never showed it. Fix: make the hit-test use the same geometry as the draw
      (sap_menu_pulldown_rect and menu_item_height). Symptoms recorded separately below: MAXVIEW's
      Information and File -> Exit to DOS.
      Fixed: sap_menu_pulldown_at, beside the drawing code, finds the item with the geometry that draws it,
      and the host uses it.
- [x] MAXVIEW's Information is not showing the about dialog
      Details: symptom of the pull-down hit-test drift above. Information is item index 0 of the MAXVIEW
      menu: drawn at rows 14-23, hit-tested at rows 11-18 (default font height 8); the bottom half of the
      drawn item, including its centre, falls in the separator's hit span (rows 19-26), so those clicks
      are swallowed and the menu just closes — only the top rows pick it. The command wiring itself is
      fine (value 31 = CMD_INFORMATION; dispatch_command's case calls information(), which loads DIALOG
      105). Once the pick fires, also check the dialog itself: srsc's build_dialog_data corruption (the
      diamond Cancel entry) can corrupt any dialog's records depending on the build.
      Fixed: with the pull-down menus' hit test and SRSC's dialog texts.
- [x] File -> Exit to DOS is doing nothing
      Details: symptom of the pull-down hit-test drift above. Exit is item index 12 of the File
      pull-down: drawn at rows 134-143, hit-tested at rows 107-114 (default font height 8) — every click
      on the drawn item lands beyond the last hit span, item_index stays -1, the press closes the menu
      and no SAP_EVENT_MENU is queued. The command wiring is verified correct end to end: maxview.srs's
      value 10 = commands.h's CMD_EXIT = 10; srsc parses the command for depth-1 items and
      build_menu_data stores it; sap_resource_menu_parse sets item->value from it; host menu_pick queues
      item->value; main.c dispatches SAP_EVENT_MENU to dispatch_command, whose CMD_EXIT case returns
      false and ends the loop. The failure is purely that the pick never fires.
      Fixed: with the pull-down menus' hit test.

## Backlog

Wanted someday, not scheduled in any milestone.

- [x] `EDIT`: a syntax definition (`.SYN`) for Sapphire's resource scripts (`.SRS`), so the resource format gets
      the syntax coloring the other languages have

- [ ] VDMEDIT: a full-screen program on `lib/tui` that edits the VDM settings of one of the DOS programs in the
      current directory, as Windows' PIF Editor did: it lists the programs there, chooses one, and writes its
      `NAME.VDM` beside it (the settings `\DOS64\VDM\PROGRAMS\NAME.INI` and `VDM.INI` give shown as the defaults), each
      setting explained; its HELP topic and `/?` text
- [ ] REXX off its POSIX layer (D111): Regina's `apps/rexx/include` headers and `apps/rexx/dos64.c` give it `open()`,
      `read()`, `stat()`, `dup2()` and the rest on DOS64's calls (D220), which AGENTS.md does not allow; Regina gets a
      DOS64 section beside its DOS, OS/2 and Windows ones, in its patch, calling DOS64's API, and the layer goes
- [x] CMake's libarchive off its POSIX layer (D111), which gave it `open()`, `stat()`, `unlink()` and the like on
      DOS64's calls (D127): libarchive's code calls DOS64's API in DOS64 sections, as its Windows port has its own, and
      the layer is gone (D541)
- [x] MAXVIEW shows a DOS64 program's own icon, which the program carries in a section of its executable kept for it,
      in place of the generic application icon: the section's format, the SDK's way to put an icon in it, and MAXVIEW
      reading it
- [x] An icon for each of DOS64's own programs, in that section of its executable
- [x] XDF on 3.5" ED (3.68M) disks: XDF.COM maps cylinder 0's last logical sectors from 3Dh on to head 1's sector
      88h, XDFCOPY from 3Fh on, and XDFCOPY formats that head with sectors up to A5h, which XDF.COM's map passes;
      settled from OS/2 Warp's XDFCOPY 1.4 and XDFLOPPY.FLT, which format 37 sectors a head and put 3Fh on at 89h to
      A5h (D596): the layout in lib/floppy, unit tested, the floppy controller driver's view and XDFCOPY at 1 Mbit/s
      with the short GAP2, raw formats of up to 128 IDs, and the HELP topics, CONFIGURE's page and the User's Guide
- [ ] VDM: screenshots and video capture, with zlib-ng and libpng (D085)
- [ ] VDM: a DOS program's standard handles follow the shell's redirection: `PROGRAM > FILE`, `> AUX` and pipes
      take what it writes to standard output, which goes to the screen today, and `< FILE` gives its input
- [ ] ShowSounds in graphics modes: its symbol and its flash drawn over DOS64's graphics modes and the VDM's frames,
      and the VDM's emulated PC speaker shown as another program's sound (D237)
- [ ] Virtual CD-ROM drives: ISO images and CUE/BIN images (data tracks and CD audio tracks) mounted as CD-ROM drive
      letters, with a command to mount and eject them; the VDM sees them as real CD-ROMs, answering MSCDEX's calls
      (INT 2Fh AX=15xxh) and its device driver requests, CD audio playing from the image's audio tracks
- [ ] VDM: CD audio tracks in Opus (Opus, opusfile) (D085), after the virtual CD-ROM drives: the VDM decodes FLAC, MP3,
      Vorbis and WAV tracks already, but no CD image can be mounted for any of them to play
- [ ] virtio-blk disk driver: QEMU's virtio disks (`virtio-blk-pci`, legacy, transitional and modern) as block
      devices with drive letters, as AHCI and NVMe disks have
- [ ] A disk I/O speed benchmark in `tests/`: sequential and random reads and writes through the file system and
      the block layer, showing the throughput of each on the console
- [ ] A resident VDM, after M19's file reading speed task: `VDM /LOAD` in `AUTOEXEC.BAT` starts DOSBox once, with
      FluidSynth's sound font read, and keeps it in memory; the kernel's `EXEC` gives each DOS program to it instead of
      starting `VDM.EXE`. Between programs it takes no CPU (its threads asleep, its audio stream closed) and puts the
      emulated machine back as it started (memory, devices, video mode); a program whose own settings change the
      machine (type, memory size, CPU speed) has it built again. It keeps about 60 MB in memory (its code, the guest's
      RAM and the sound font)
- [ ] A speed summary at the end of `COPY`, and of `MOVE` when it copies to another drive (not when it renames on the
      same drive): the bytes copied, the time taken and the throughput
- [ ] `EDIT`: syntax highlighting for every language of the nano-syntax-highlighting collection
      (<https://github.com/galenguyer/nano-syntax-highlighting>, GPL-3.0-or-later as DOS64 is; 132 `.nanorc` files in
      its 2025.07.01 release) and of those GNU nano comes with, each as a `.SYN` definition in `\DOS64\SYNTAX` chosen
      by the same extensions and first lines, with its HELP topic's list of languages; what their regular expressions
      colour and the `.SYN` format cannot say yet is added to the format, and the languages EDIT already has are
      checked against theirs. The colours are EDIT's, not nano's: each thing a definition marks takes its colour from
      EDIT's colour scheme, as the definitions it has do
- [ ] VDM: floppy emulation: diskette images mounted as the emulated machine's A: and B:, which DOS programs reach
      through INT 13h and the emulated floppy controller as real diskettes, with a way to mount, change and eject
      them
- [ ] A port of Archaic (<https://github.com/tenox7/archaic>, Apache-2.0), the small web browser that is a client of
      WRP, the Web Rendering Proxy, which renders pages as pictures with click maps on another computer: built with
      the SDK on DOS64's sockets, graphics modes, keyboard and mouse, as an additional program in `C:\APPS\ARCHAIC`
      with its own package (D247) and its HELP topic
- [x] `FORMAT` makes XDF diskettes, as XDFCOPY formats its targets already: a switch giving XDF's format on the floppy
      controller's drives, 1.86M on a 3.5" high density diskette, 3.68M on an extra-high density one and 1.52M on
      a 5.25" one, with its HELP topic's page and `/?`: `/XDF[:size]`, which formats and writes every track by its
      sectors' ID fields and builds the volume in memory (D597), unit tested
- [ ] GEM's other applications on Sapphire: GEM Publisher 2.0, GEM Graph 2.0, GEM Draw 2.0 and GEM 1st Word Plus 2.0
      (GEM Paint is recreated as Sapphire Paint in M34). First where their sources are: OpenGEM SDK Release 3
      (`https://github.com/shanecoughlan/OpenGEM`, under `source/opengem-sdk-release-3`, "GEM APPLICATIONS AND SOURCE
      CODE") may hold only some of them, or none, and others may be elsewhere, in Caldera's and Lineo's releases of GEM
      or other archives. Then whether the license of each, thought to be the GPL, allows porting and distributing it,
      from the files themselves; for those it does, each really ported to Sapphire (D251) and DOS64's API; those whose
      sources are not found recreated clean-room as Sapphire Paint is, from watching them run and from decompilation
      read only to learn what they do; as additional applications with their packages (D247), HELP topics and `/?`;
      after Sapphire's milestone
- [ ] A PDF reader on Sapphire: pages shown at any size, scrolled, turned and searched, their text selected and copied,
      the outline and the links followed, and printed; on a PDF library whose licence allows it, chosen then, as an
      additional application with its package (D247); after Sapphire's milestone. It reads DOCS.PKG's documentation
      (M22)
- [ ] An image viewer for MAXVIEW, on Sapphire: BMP, PCX, GIF (its animations played), PNG, JPEG and ICO, with the
      decoders' licences allowing it (such as `stb_image`, MIT or public domain), a picture's header and sizes checked
      before it is decoded, the decoders fuzzed on the host and a corrupt file refused, not crashing; the picture fitted
      to its window or at its own size, zoomed, scrolled, rotated by right angles, and the previous and next pictures
      of its folder shown; opened from MAXVIEW as the application of those documents' types, and from the prompt with
      a file's name; in `\DOS64` with its HELP topic, `/?` and a LEMU scenario; after Sapphire's milestone
- [ ] More applications on Sapphire: Klondike, Minesweeper, a terminal, a sound recorder, and Bluetooth and joystick
      control panels, each as an additional application with its package (D247), HELP topic and `/?`; after
      Sapphire's milestone
- [ ] Hard disk noises in DOS64 itself, as the VDM plays them: the spin-up, spinning and seek sounds of a hard disk
      (and of a floppy drive, for a floppy disk) played on the sound card while DOS64 reads and writes a disk, so that
      a transfer such as COPY's or XCOPY's sounds like it would on a PC of the time; the seeks following the requests
      as they jump across the disk, off by default, with a setting and its volume in CONFIGURE and HELP; the samples
      DOSBox Staging plays (its `disk-noises` resources), once their license is checked, or recorded anew
- [ ] Ctrl+Shift+Esc while a DOS program runs in the VDM: an overlay the kernel draws over the VDM's screen, in any
      of its text and graphics modes, with the VDM paused behind it, which changes the disk in an emulated floppy
      drive or CD-ROM drive (an image file chosen from a list of the drives' folders, a drive of DOS64's, or none, as
      ejecting it) and force-closes the VDM when its program hangs, after asking; the keys taken by the kernel before
      the VDM sees them, so a hung program cannot keep them; Esc closes it and the program goes on; its HELP topic,
      the User's Guide, and a LEMU scenario changing a floppy image and closing a hung program
- [ ] Sapphire: crash isolation for .APP programs, so that a program's fault does not bring down SAPPHIRE.EXE and
      every other program it runs. Today the host maps each .APP into its own address space (D403) and calls its
      entry point on the same thread (D343); a null pointer dereference in the program page-faults in the host's
      address space and the kernel kills the whole SAPPHIRE.EXE process. Two ways: each .APP as a separate DOS64
      process with its own address space, the sap_host_api table becoming an IPC protocol (syscalls, shared memory
      or message ports) instead of a function table, which loses D403's zero-copy reading of object trees in the
      program's memory; or a kernel "safe call" mechanism, as the kernel gives TSR callbacks, where the host
      registers an exception handler, calls into the program, and the kernel longjmps back to the host on a fault
      instead of killing the process, containing the crash without full process isolation
- [x] Native DPMI clients' video memory at native speed: the VDM's linear framebuffer, and the VGA window in the
      modes it is linear in, mapped straight into the client's address space, as a new DOS64 call that aliases the
      VDM's memory, so that a write no longer faults and goes through the emulated CPU (D101, D375). PC Player
      Benchmark's 640x480 mode went from 0.3 frames a second to 224.7, Quake's 640x480 from 0.6 to 215
- [x] Native DPMI clients' planar and chain-4 video memory: DOOM 1.9's mode X (2.3 frames a second) and mode 13h still
      go through the emulated CPU a fault an instruction (D375). A shadow of the planes is unsound with the latches;
      a way left to try is carrying on in the emulated CPU past the faulting instruction, for as long as the client's
      code keeps reaching video memory, so that a loop costs one fault. Done so (D382): DOOM's timedemo went from 3.0
      frames a second to 17.5, and ends cleanly; Quake's mode 10 from 3.5 to 29.8
- [ ] Sapphire: when the scale gives an image smaller than the resolution, center the image in the available screen
      space instead of drawing it at the top left
- [ ] Sapphire: when the scale is 0, render at the resolution with no scaling (today 0 is Automatic, which chooses
      the scale from the display's size and its EDID, so this changes what 0 means or adds a separate choice)
- [ ] Boot on BIOS-only machines, through OpenDuet (the DUET firmware of OpenCorePkg's `Legacy/`, BSD-2-Clause-Patent
      but for its APSL-2.0 boot sectors `boot0` and `boot1f32`): a BIOS boot sector loads `boot`, which starts a small
      UEFI environment that runs DOS64's loader unchanged. Found so far: OpenCorePkg goes in `third_party/` as a
      submodule, with a patch applied at build time that makes BDS load `\EFI\BOOT\BOOTX64.EFI` in place of
      `\EFI\OC\OpenCore.efi` (`Legacy/BootPlatform/BdsDxe/BdsEntry.c`); it builds with EDK2's tools, so the build is an
      optional CMake target whose outputs (`boot0`, `boot1f32` and `boot`) `mkimage` reads, none compiled into it, as
      the APSL is not GPL-compatible; `boot1f32` reads FAT32 only, so the 8 MiB ESP grows to 33 MiB or more; the
      loader scans the EBDA and `E0000h`-`FFFFFh` for the ACPI RSDP when the firmware gives none. To find out first, in
      a prototype under SeaBIOS (QEMU q35): whether the loader reaches the kernel, the memory map with more than 4 GiB,
      the framebuffer with and without VBE, and `SetVirtualAddressMap`. Then: the decision (D-number) that records it
      and the firmware line of ARCHITECTURE.md (UEFI only today), `mkimage`'s MBR code, active flag and ESP size, the
      ISO's and the USB images' BIOS boot entries, a SeaBIOS scenario in `tests/lemu/`, TESTING.md, and the User's
      Guide where it describes booting. If the prototype fails on memory or video, a BIOS stage of DOS64's own (E820,
      VBE and INT 13h filling the same `BootInfo`) is the alternative

## SDK libraries

Third-party libraries the SDK could bundle, beside the mbedTLS, zlib and Zstandard it has (D146, D213), so that
programs and ports find them already built for DOS64, not scheduled in any milestone. Each is a submodule in
`third_party/` with its pinned version documented, really ported to DOS64 as it is to Windows: a DOS64 section in its
patch, or a `dos64.c`, on `libdos64` and ISO C, never a POSIX layer (D109, D111). Each is optional, in a package of its
own that puts it in `\DEV`, added with `dos64_add_sdk_library()` in `sdk/libraries/` (D533), with its headers, its
CMake package file (so that `find_package()` finds it), its license, a section in the SDK Reference, a line in the
SDK's README, and a test or sample program run in a LEMU scenario (`tests/lemu/sdk-libraries`).

- [x] First a decision in the log: which licenses the SDK's libraries may have, how a library's optional parts are
      chosen for the SDK's build, and whether each is built again, freestanding, for drivers. Any license that lets
      DOS64 distribute the library, all as static libraries for programs only; what a program links, and the terms it
      is then distributed on, are its developer's choice (D532)
- [x] Each library in an optional package of its own, chosen by SETUP unless it is left out: the build installs it
      apart, puts it in the sysroot and `\DEV`, and gives its package the files it installed; and its archive with
      debugging information in its debug package, as `LIBBZ2-DBG` (D533)
- [x] zlib's `gz*` functions (zlib license) on DOS64's files, which the SDK's zlib left out, in a DOS64 section of
      `gzlib.c` (D535)
- [x] minizip-ng (zlib license) for ZIP archives, its file and time functions on DOS64's and its encryption on the
      SDK's mbedTLS (D536)
- [x] libbz2 (bzip2-1.0.6 license, already `third_party/bzip2` for `BZIP2.EXE`) in the sysroot as `libbz2`
- [x] zlib-ng (zlib license), faster than zlib, as `libz-ng` with its own API, so that it is beside the SDK's zlib, and
      its `gz` functions on DOS64's files (D534)
- [x] liblzma from XZ Utils (0BSD), without its threaded encoder, for `.xz` and `.lzma` data; minizip-ng built with it
      for its LZMA and XZ methods (D537)
- [x] LZ4 (BSD-2-Clause), the fast compressor, without its worker threads (D538)
- [x] LZO (GPL-2.0-or-later), all its algorithms, for the data that uses them (D539)
- [x] Brotli (MIT), the compressor HTTP and WOFF2 fonts use (D540)
- [x] libarchive (BSD-2-Clause) in the sysroot, after its backlog task took CMake's copy off its POSIX layer, built
      with zlib, bzip2, liblzma, LZ4 and Zstandard, and mbedTLS for its encryption and checksums: tar, cpio, ZIP, 7z,
      ISO 9660 and the rest for any program (D542)
- [x] PCRE2 (BSD-3-Clause), 8-bit and 32-bit, with its just-in-time compiler on the executable memory DOS64 gives: the
      regular expressions ports need, as DOS64 has no `regcomp()` (D543)
- [x] Expat (MIT), the small XML parser that reads a document as it comes (D544)
- [x] libxml2 (MIT), without its HTTP and FTP clients and with its I/O on DOS64's files (D545)
- [x] libarchive built with Expat for xar archives, whose writer's temporary file is on DOS64's API (D546)
- [x] cJSON (MIT) for JSON, with its cJSON_Utils (D547)
- [x] inih (BSD-3-Clause) for INI files, as DOS's programs keep their settings (D548)
- [x] SQLite (public domain) with a VFS of DOS64's own, `os_dos64.c` beside its `os_unix.c` and `os_win.c`: files,
      locking through `dos64_lock()` and the sharing modes (D264), so that a database on a network drive is shared
      safely, time and randomness from `RANDOM$`; its shell built as `SQLITE3.EXE`, an additional program (D550)
- [x] PDCurses (public domain) with a DOS64 platform of its own beside its DOS, OS/2 and Windows ones, on DOS64's
      console, key events and mouse: text-mode user interfaces, and the curses programs that are ported (D553)
- [x] libpng (libpng license) for PNG images, on the SDK's zlib (D554)
- [x] libjpeg-turbo (IJG and BSD-3-Clause), its SIMD assembled with NASM, for JPEG images (D555)
- [x] giflib (MIT) for GIF images (D556)
- [x] libwebp (BSD-3-Clause), with its SIMD code and threads, for WebP images (D557)
- [x] libheif (LGPL-3.0-or-later) and libde265, for HEIF and HEIC images (D558)
- [x] Programs of the SDK's libraries in `\DEV\BIN`, in their packages (D559)
- [x] dav1d (BSD-2-Clause), for AV1 decoding, with `DAV1D.EXE` (D560)
- [x] The documentation of the SDK's libraries, in `\DEV\DOCS`, in their packages (D561)
- [x] libaom (BSD-2-Clause), for AV1 encoding and decoding, with `AOMENC.EXE` and `AOMDEC.EXE` (D562)
- [x] kvazaar (BSD-3-Clause), for HEVC encoding, with its program (D563)
- [x] libavif (BSD-2-Clause), for AVIF images, on dav1d and libaom, with `AVIFENC.EXE` and `AVIFDEC.EXE` (D564)
- [x] libheif with dav1d, libaom and kvazaar: AVIF, and writing HEIC (D565)
- [x] libjpeg-turbo's programs: `cjpeg`, `djpeg`, `jpegtran`, `rdjpgcom`, `wrjpgcom` and `tjbench`
- [x] The programs of the libraries added before D559, those upstream's builds can install (D566)
  - [x] `bzip2recover`, in `LIBBZ2`
  - [x] zlib-ng's `minigzip` and `minideflate`, in `ZLIB-NG`
  - [x] XZ Utils' `xz`, `xzdec`, `lzmadec` and `lzmainfo`, in a package of their own, `XZ`, in `\APPS\BIN`
  - [x] `lz4`, in `LIBLZ4`
  - [x] `brotli`, in `BROTLI`
  - [x] `xmlwf`, in `EXPAT`
  - [x] `xmllint` and `xmlcatalog`, in `LIBXML2`
  - [x] `pcre2grep` and `pcre2test`, in `PCRE2`
  - [x] `pngfix` and `png-fix-itxt`, in `LIBPNG`
  - [x] giflib's utilities, in `GIFLIB`
  - [x] `cwebp`, `dwebp` and libwebp's others, in `LIBWEBP`
  - [x] `dec265`, in `LIBDE265`
  - [x] libheif's `heif-enc`, `heif-dec`, `heif-info` and `heif-thumbnailer`, in `LIBHEIF`
  - [x] `minizip`, in `MINIZIP`
  - [x] libarchive's `bsdtar`, `bsdcpio`, `bsdcat` and `bsdunzip`, in `LIBARCHIVE`
- [x] FreeType (FreeType License) and HarfBuzz (MIT): hinted fonts and text shaping for the programs and ports that
      need more than Sapphire's hinted outline fonts (D269), FreeType built with zlib, libpng and Brotli
  - [x] FreeType, in `FREETYPE` (D567)
  - [x] HarfBuzz, in `HARFBUZZ` (D568)
- [x] libogg, libvorbis and FLAC (BSD-3-Clause), Opus and opusfile (BSD-3-Clause), and dr_libs (MIT-0 or public
      domain) for MP3 and WAV: decoding the sound programs play through `DOS64_SYS_AUDIO_*` (M16)
  - [x] libogg, in `LIBOGG`
  - [x] libvorbis, in `LIBVORBIS`
  - [x] FLAC: libFLAC and libFLAC++ in `LIBFLAC`, and `flac` and `metaflac` in a package of their own, `FLAC` (D569)
  - [x] Opus and opusfile, in `LIBOPUS` and `OPUSFILE`
  - [x] dr_libs, in `DR_LIBS`
- [x] libxmp (MIT): MOD, S3M, XM, IT and the other tracker modules, for games and players
- [x] SpeexDSP (BSD-3-Clause, already a submodule for the VDM): resampling and echo cancelling
- [x] FluidSynth (LGPL-2.1-or-later), already a submodule for the VDM, as a static library like the rest (D532) and
      its `fluidsynth` program: General MIDI from a sound font for programs, played through a DOS64 audio driver (D570)
- [x] Munt's libmt32emu (LGPL-2.1-or-later), already a submodule for the VDM, as a static library like the rest
      (D532): the MT-32's sound for programs
- [x] SDL2 in the SDK, really ported to DOS64, as SDL is to each of its platforms, with a backend of DOS64's own for
      each subsystem (video on DOS64's graphics modes, audio, keyboard, mouse and joysticks, threads, timers, files) on
      `libdos64` and ISO C, and no POSIX layer (D109, D111). It is under the zlib license, and it is the submodule whose
      headers the VDM declares its calls with (D087); the VDM keeps its own frontend. Its headers and library go in the
      SDK's sysroot, with CMake package files so that `find_package(SDL2)` works (D571)
  - [x] The package `SDL2`: threads, synchronization, timers, files, battery status, and SDL's software parts
  - [x] Video on the display itself, with the software renderer
  - [x] Keyboard and mouse
  - [x] Audio, played and recorded
  - [x] Joysticks and gamepads
  - [x] A sample program
- [x] SDL3 in the SDK, ported as SDL2 is (D571), with a sample program and `find_package(SDL3)`
  - [x] The package `SDL3`: threads, synchronization, timers, the calendar, files, the locale, battery status and SDL's
        software parts, with CMake and pkg-config files (D572)
  - [x] Video on DOS64's native graphics modes
  - [x] Keyboard and mouse
  - [x] Audio, played and recorded
  - [x] Joysticks and gamepads
  - [x] A sample program
- [x] After SDL's task: SDL_image, SDL_mixer, SDL_ttf and SDL_net (zlib) for SDL2 and SDL3, on the libraries
      above; and PhysicsFS (zlib), the archives-as-directories games read their data through
  - [x] SDL_image for SDL2, the package `SDL2_IMAGE` (D573)
  - [x] SDL_image for SDL3, the package `SDL3_IMAGE` (D574)
  - [x] SDL_mixer for SDL2, the package `SDL2_MIXER` (D575)
  - [x] SDL_mixer for SDL3, the package `SDL3_MIXER` (D576)
  - [x] SDL_ttf for SDL2, the package `SDL2_TTF` (D577)
  - [x] SDL_ttf for SDL3, the package `SDL3_TTF` (D578)
  - [x] SDL_net for SDL2, the package `SDL2_NET` (D579)
  - [x] SDL_net for SDL3, the package `SDL3_NET` (D581)
  - [x] PhysicsFS, the package `PHYSFS` (D584)
- [x] TinyGL (Fabrice Bellard's, MIT): a software OpenGL subset for 3D programs and ports, the package `TINYGL` (D585)
- [x] Box2D (MIT), physics for games, the package `BOX2D` (D586)
- [x] Chipmunk2D (MIT), physics for games, the package `CHIPMUNK2D` (D592)
- [x] libcurl (curl license) on mbedTLS through `libdos64tls`'s certificates (D151, D152) and DOS64's sockets and
      resolver (M15), with nghttp2 (MIT) for HTTP/2: HTTP, HTTPS, FTP and the rest for every program; `CURL.EXE` as an
      additional program. ClamAV's `FRESHCLAM` task then links it from the sysroot
- [x] libssh2 (BSD-3-Clause) on mbedTLS, which rsync's SSH transport needs, for SSH and SFTP in any program, the
      package `LIBSSH2` (D593)
- [x] GoogleTest (BSD-3-Clause, already a submodule for the host's tests) built for DOS64, with GoogleMock:
      programs' own unit tests run on DOS64
- [x] Unity (MIT), for the unit tests of C programs run on DOS64
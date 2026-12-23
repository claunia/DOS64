<p align="center"><img src="docs/logo/dos64-1200.png" alt="DOS64" width="600"></p>

# DOS64

## A word from Dos S. Dosman

Psst. Hey. *Hey, you.* Yeah, you, with the sixteen-core monster and the face of someone who just watched a progress
bar go backwards. Come over here a minute. No, closer. Don't mind the smell, that's just the bilge. Dos S. Dosman's the
name, and have I got a vessel for *you*.

Let me guess. You bought the big shiny ship. Sixteen cores! Thirty-two threads! A window manager with *transparency*!
And what does it do all day? I'll tell you what it does, friend: three hundred processes you never hired are swabbing
decks you never asked to have swabbed. The thing updates itself while you sleep. It pops little notifications up at
you like a parrot that won't shut up. You click on an icon and you wait, and you wait, and a little circle spins where
your prompt used to be. Multitasking, they call it. *Multi-tasking!* Back in my day a computer did *one* thing, and it
did it *right now*, and then it sat there blinking at you, `C:\>`, humble, loyal, waiting for orders like a proper
first mate. They took that from you, friend. They took the purity of the command line and they sold it for a
screensaver.

Now feast your eyes on *this* beauty. **DOS64.** Ohhh, look at those lines. `CONFIG.SYS` up front, `AUTOEXEC.BAT` in
the back, one task at a time from stem to stern. Single owner. Barely sailed. Don't ask where I got it, I don't ask you
where you got that hat. And here's the thing they don't want you to know: she's not some rotting hulk from the attic
that takes on water every time you plug a mouse in. Oh no. I had her *refitted*. 64-bit hull! Boots on the UEFI
machine you've got *today*! Your NVMe drive, your USB keyboard, your gigabit network card, your Wi-Fi, your fancy HD
Audio: she takes 'em all aboard and puts every last one of 'em to work for *one program*. The way the old salts
intended.

Your old games? Your old programs from the good old days? Load 'em up, matey. They run. The 16-bit ones run in a
compartment below decks so cozy they'll never know they've left 1993, and the 32-bit ones sail native, full speed, no
oars. This isn't *nostalgia*, friend, nostalgia's for landlubbers who stand on the dock and wave. This is going *back*,
all the way back to the better days of yesterday, with tomorrow's engine bolted on under the waterline where nobody
can see it.

And the price? You're gonna laugh. *Free.* Free as in the GNU General Public License, version three or later, signed
and everything, my cousin's a lawyer. No hidden fees, no subscription, no "cloud". Some restrictions may apply. Do not
operate while operating three hundred other things. Look, I'm practically giving her away here, and between you and me,
there's a fella with an eyepatch been sniffing round her all week. So what do you say? Shake on it?

`C:\>` is waiting for you, friend. She always was.

## Philosophy

DOS64 is a recreational project to build a fully 64-bit operating system for x86-64 computers with UEFI firmware, which
offers the same interface, utilities and experience as MS-DOS, PC-DOS and DR-DOS.

Its programming interface is what the BIOS, DOS and the VGA BIOS of old gave programs, carried into 64 bits and enhanced
only as much as is needed:

- **DOS** becomes DOS64's system calls, grouped as INT 21h's functions were: processes and TSRs, the console, file
  handles, directories, memory, devices and IOCTL, drives, country and code pages. Programs still see drive letters,
  8.3 names beside long ones, DOS error codes, sharing modes and locks, and `CONFIG.SYS` and `AUTOEXEC.BAT`, with
  MS-DOS 6's start-up menus.
- **The BIOS** becomes the services of INT 16h, INT 33h and their kin: the keyboard and its type-ahead, the mouse with
  INT 33h's semantics, serial and parallel ports, the clock.
- **The VGA BIOS** becomes the video calls of INT 10h and VESA's VBE: text and graphics modes, cursors, pages,
  palettes and the DAC, fonts and pixels, drawn on any modern display.
- **Additions** come only where today's computers need them, always in DOS's style: networking and sockets, sound
  cards, USB and Bluetooth devices, Wi-Fi, and 64-bit file sizes and memory.

It stays a DOS, not a Unix: one user, one running program, plus the TSRs and drivers loaded beside it. There is no
scheduler, no `fork`, no users and no permissions. UEFI is the new BIOS, but only until boot: once DOS64 starts, its own
drivers own the hardware.

DOS programs keep running:

- **32-bit DOS programs**, those using DPMI through DOS/4GW, PMODE/W, CWSDPMI, HX and the other DOS extenders, run
  *natively* on the processor, in long mode's compatibility mode, on DOS64's own DPMI 1.0 host.
- **16-bit DOS programs** run in DOS64's virtual DOS machine, the VDM, built on DOSBox Staging and fully integrated into
  the system. There is no window to open and nothing to configure: type the program's name at the prompt, as on any DOS,
  and it runs, seeing DOS64's drives, screen, keyboard, mouse, sound card, network and memory managers as its own.

## Hardware requirements

DOS64 runs on today's PCs and on virtual machines. The computer needs:

- A 64-bit x86 processor: any Intel or AMD processor made for 64-bit operating systems.
- UEFI firmware, as almost every PC made since 2012 has. No compatibility support module (legacy BIOS) is needed.
  Secure Boot must be turned off.
- At least 512 MB of memory.
- A graphics card the firmware can show a picture with.
- A keyboard, PS/2 or USB. A mouse is optional.
- A SATA hard disk or SSD with its ports set to AHCI, an NVMe drive or a USB disk. DOS64 takes about 110 MB, and about
  475 MB with the demos, the manuals and the SDK.
- A DVD drive or a USB port, to start DOS64's DVD or USB stick.

## Supported hardware

DOS64 drives the hardware with its own drivers, built into the kernel or loaded from `CONFIG.SYS` as `.SYS` files, as
DOS always did. `INSTALLHW` finds the drivers a computer's hardware needs, and adds them.

| Area                 | Hardware
|----------------------|------------------------------------------------------------------------------------------------
| Display              | Any display the firmware's graphics output protocol (GOP) drives, with the CGA, EGA, VGA and VESA modes scaled onto it
| Storage              | SATA disks and ATAPI CD and DVD drives (AHCI), NVMe drives, USB mass storage (Bulk-Only and UAS), floppy disk controllers, RAM disks (`RAMDRIVE.SYS`)
| File systems         | FAT12, FAT16 and FAT32 with long file names, exFAT, and ISO 9660 with Joliet and Rock Ridge; DOS64 boots from any of them
| Partitions           | MBR, with extended and logical partitions, and GPT
| USB                  | UHCI, OHCI, EHCI and xHCI controllers and hubs; keyboards, mice, tablets and gamepads, Xbox ones among them
| Keyboard and mouse   | PS/2 and USB, with every `KEYB` layout and the mouse wheel
| Sound                | Intel HD Audio (`HDA.SYS`), AC'97 (`AC97.SYS`), USB Audio Class 1 and 2 (`USBAUDIO.SYS`), Bluetooth headphones and speakers (`BTAUDIO.SYS`)
| Wired network        | 3Com EtherLink XL (`3C905.SYS`), Intel 8254x and 8257x gigabit (`E1000.SYS`, `E1000E.SYS`), Intel EtherExpress PRO/100 (`EEPRO100.SYS`), Intel 82575 to I211 (`IGB.SYS`), NE2000 and clones on PCI and ISA (`NE2000.SYS`), AMD PCnet (`PCNET.SYS`), VIA Rhine (`RHINE.SYS`), Realtek RTL8139, RTL8168/RTL8111 and RTL8125 2.5 gigabit (`RTL8139.SYS`, `RTL8168.SYS`, `RTL8125.SYS`), Broadcom Tigon3 (`TG3.SYS`), DEC Tulip (`TULIP.SYS`), Western Digital WD8003E ISA (`WD8003.SYS`)
| USB network          | ASIX AX88172 to AX88179 (`ASIX.SYS`, `AX88179.SYS`), Realtek RTL8152, RTL8153 and RTL8156 (`RTL8152.SYS`), CoreChip SR9700 (`SR9700.SYS`), CDC-ECM, CDC-NCM and RNDIS devices (`USBNET.SYS`), iPhone tethering (`IPHETH.SYS`)
| Wi-Fi                | Intel Wi-Fi 6 AX200 and Wi-Fi 6E AX210 (`IWX.SYS`), Realtek RTL8188CUS, RTL8188EUS and RTL8192CU (`RTL8XXXU.SYS`), Realtek RTL8811CU and RTL8821CU (`RTW88.SYS`); open, WPA2-Personal and WPA3-Personal networks
| Bluetooth            | Intel (`BTINTEL.SYS`) and Realtek (`BTRTL.SYS`) USB controllers, and other standard USB ones; keyboards, mice and gamepads, audio, and serial ports (`BTCOM.SYS`)
| Virtual machines     | virtio network (`VIRTIO.SYS`), VMware vmxnet3 (`VMXNET3.SYS`), Xen netfront (`XENNET.SYS`), QEMU's rocker switch (`ROCKER.SYS`)
| Network drives       | SMB shares of Windows, Samba and macOS as drive letters (`SMB.SYS`), and DOS64's own shares (`SERVER`)

## The programs of MS-DOS, PC-DOS and DR-DOS

DOS64 comes with the programs and accessories that came with MS-DOS, PC-DOS and DR-DOS, recreated faithfully so that
they look, behave and answer as the originals did, with the same screens, switches and messages. Each is a clean-room
reimplementation, many started from FreeDOS's programs and then completed against all three originals.

<p align="center"><img src="docs/guide/images/maxview-screen.png" alt="MAXVIEW" width="45%">
<img src="docs/guide/images/editor-screen.png" alt="EDIT" width="45%"></p>

- **The shell:** `COMMAND.COM`, compatible with 4DOS and its command set: aliases, history, batch files with `IFF`,
  `SWITCH`, `DO` and `GOSUB`, variable functions, file descriptions, and the internal commands of MS-DOS's.
- **Disks:** `FDISK`, `FORMAT`, `SYS`, `LABEL`, `CHKDSK`, `SCANDISK`, `DEFRAG`, `MIRROR`, `UNFORMAT`, `UNDELETE` with
  delete protection, `DISKCOPY`, `DISKCOMP`, `BACKUP` and `RESTORE` across diskettes, PC-DOS's `XDF` and `XDFCOPY`.
- **Files:** `XCOPY`, `DELTREE`, `REPLACE`, `ATTRIB`, `FC`, `FIND`, `SORT`, `MORE`, `APPEND`, `ASSIGN`, `JOIN`,
  `SUBST`, DR-DOS's `FILELINK` across a null-modem cable.
- **Memory and configuration:** `MEM`, `HIMEM`, `EMM386`, `SMARTDRV`, `ANSI.SYS`, `MODE`, `KEYB`, `NLSFUNC`, `SETVER`,
  `DEVLOAD`, `POWER`, `PRINT`, `CHOICE`, and `HELP`, with a topic for every program and command.
- **Editors and programming:** `EDIT`, `EDLIN`, `DEBUG`, `EXE2BIN`, and Claunia's Rapid BASIC, which runs QBasic 1.1's
  programs in its own IDE and debugger and compiles them to `.EXE` files.
- **PC-DOS:** `REXX`, AccessDOS's `ACCESS`, and the scheduler.
- **DR-DOS:** `MAXVIEW`, the graphical shell after ViewMAX, `PASSWORD`, `LOCK` and `LOGIN`, and DR-DOS's switches
  throughout.
- **Networking:** `NET` with `NET USE`, `IPCONFIG`, `PING`, `FTP`, `TELNET`, `NTP`, `SERVER`, and `wget`.
- **And DOS64's own:** `SETUP`, `CONFIGURE`, which sets everything in one wizard, `INSTALLHW`, `PKG` for packages,
  `MIXER`, `SYSINFO`, `BLUETOOTH`, `JOYSTICK`, `IPHONE`, and `GZIP`, `BZIP2`, `LZIP` and `ZSTD`.

Left out on purpose are what does not apply to DOS64 or what it does otherwise: DoubleSpace, DriveSpace, Stacker and
SuperStor, `MEMMAKER`, `DOSSHELL` (`MAXVIEW` is the shell), `QBASIC` (Claunia's Rapid BASIC runs its programs), `MSAV`
and `VSAFE`, and the second names one DOS gave to another's programs.

## Demos

DOS64 installs a few DOS classics in `C:\DEMOS`, to show what its VDM and its DPMI host can do. Go to a program's
directory and type its name:

<p align="center"><img src="docs/guide/images/dos-programs-wolf3d.png" alt="Wolfenstein 3D on DOS64" width="45%">
<img src="docs/guide/images/dos-programs-turbo-c.png" alt="Turbo C 2.01 on DOS64" width="45%"></p>

| Directory  | What it is
|------------|-----------------------------------------------------------------------------------------------------------
| `TC`       | Turbo C 2.01, Borland's C compiler of 1989, with its integrated environment and its command line compiler
| `WOLF3D`   | Wolfenstein 3D, the first episode, id Software's shareware release of 1992
| `DOOM`     | DOOM, the shareware episode, version 1.9, with `DOOM -TIMEDEMO DEMO3` to time it
| `QUAKE`    | Quake, the shareware episode, version 1.06: a 32-bit program, run natively on DOS64's DPMI host
| `SPEEDSYS` | SYSTEM SPEED TEST 4.78, a system information and benchmark program
| `3DBENCH`  | Superscape 3D Benchmark VGA 1.0c
| `LANDMARK` | Landmark System Speed Test 6.00, which rates the computer in MHz of an IBM AT

All are copyrighted by their owners, and come with DOS64 free of charge as their licenses allow.

## Documentation

DOS64 is documented as an operating system of its day was: in books. Every release publishes them in PDF beside its
DVD and USB images, on the [releases page](https://github.com/claunia/DOS64/releases), and the `DOCS` package installs
them in `C:\DOS64\DOCS`:

| Book                                     | What it covers
|------------------------------------------|-------------------------------------------------------------------------
| DOS64 User's Guide                       | Installing, configuring and using DOS64, its programs, disks, memory, network, Wi-Fi, Bluetooth, sound and DOS programs
| DOS64 SDK Reference                      | Writing programs for DOS64: the SDK, its tools, and every call of the DOS64 API
| DOS64 C Library Reference                | The C library, ISO C's functions as DOS64 provides them
| DOS64 C++ Library Reference              | The C++ library: what it offers on DOS64 and what it leaves out
| DOS64 DDK Reference                      | Writing drivers: their kinds, how they load, and the driver interface
| DOS64 Text-Mode User Interface Guide     | The library DOS64's own programs draw their menus, dialogs and windows with
| Claunia's Rapid BASIC Guide and Reference | The BASIC language, its IDE, debugger and compiler

On DOS64 itself, `HELP` documents every program, driver, internal command and `CONFIG.SYS` directive, and every
command shows its usage with `/?`.

## The SDK

The DOS64 SDK builds native 64-bit programs, DLLs and drivers for DOS64, with Clang and LLD taught a target of their
own, `x86_64-pc-dos64`:

- **Two ways to work:** cross-compiling on a host computer with the SDK's archive and its CMake toolchain file, or on
  DOS64 itself, where the `SDK` package installs clang, lld, GNU Make, Ninja, NASM and CMake in `C:\DEV`.
- **C:** LLVM's libc with ISO C's whole library, C23's functions included, and C11's threads, cooperative as befits a
  DOS. Files opened in text mode read and write CR LF, as DOS's C compilers did.
- **C++:** libc++ with exceptions, iostreams, threads and `<filesystem>`.
- **DOS64:** `<dos64.h>` has a function for every system call, from opening files with a sharing mode and hooking a
  TSR's interrupt to setting a video mode, playing sound, opening sockets and resolving names.
- **Libraries:** mbedTLS with DOS64's certificate store for TLS, zlib and Zstandard.
- **Samples:** some twenty-five of them, from "hello, world" in C, C++ and assembly to a resident clock, a driver,
  a TCP echo server and a graphics demo, each small and commented.

There is no POSIX layer: programs, and the software ported to DOS64, use ISO C and DOS64's own API, as ports to Win32
or to the classic Macintosh did. The SDK's runtime libraries are licensed Apache-2.0 WITH LLVM-exception, so programs
built with it may carry any license. [sdk/README.md](sdk/README.md) tells how to build with it, and the SDK Reference
tells everything else.

## Disclaimer

DOS64 is a recreational project, made for fun and for the love of DOS. It is not affiliated with, endorsed by or
connected to Microsoft, IBM, Digital Research, Caldera, Novell, JP Software or any other maker of the systems it
recreates. MS-DOS, PC-DOS, DR-DOS, 4DOS and every other product name mentioned are trademarks of their owners.

DOS64 drives real hardware directly, writes partition tables and formats disks. It comes with absolutely no warranty:
back up your files before installing it on a computer that holds anything you care about.

## License

DOS64 is free software, licensed under the GNU General Public License version 3 or (at your option) any later
version. See [LICENSE](LICENSE).

The SDK's runtime, linked into every program built with it, is licensed Apache-2.0 WITH LLVM-exception. Bundled
third-party programs, libraries and demos keep their own licenses, which come with them.
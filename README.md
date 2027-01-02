<p align="center"><img src="docs/logo/dos64-1200.png" alt="DOS64" width="600"></p>

# DOS64

## A word from Dos S. Dosman

Hi there! Hello! Welcome, welcome, WELCOME to Dos S. Dosman's Previously Owned Operating Systems! Dos S. Dosman, that's
me, and I can tell just by looking at you that you're a discerning customer. A customer of *taste*. A customer who
deserves a little better than what they're running right now. Am I right? I'm right. I'm always right, it's in the
brochure.

Now don't tell me, let me guess. You've got one of those brand-new jobs. Sixteen cores! Thirty-two threads! Windows on
top of windows on top of windows! And what's it doing right now, while you stand here talking to me? Three hundred
things! Three hundred things you never asked for, all at once, all the time! Updating! Syncing! Notifying! Spinning a
little circle at you! You can't even remember the last time you typed a command and the computer just *did it*, can
you? Of course you can't. Nobody can. That's what they did to us, friend. They took the purity of the command line, one
program, one task, one blinking `C:\>`, and they traded it in for *eye candy*. Tragic. Truly tragic. I get misty just
thinking about it.

But hey! HEY! Don't you worry about a thing, because have I got a deal for you! Step right over here and feast your eyes
on THIS little beauty: **DOS64!** Look at her! Just look at her! One task at a time, just like the old days!
`CONFIG.SYS`! `AUTOEXEC.BAT`! `DIR /W`! The whole package! And no, no, no, I know what you're thinking: "Dos, I don't
want some rusty old relic that sinks the moment I plug in a USB keyboard." And I respect that! I *respect* that! That's
why this one's been fully refitted, top to bottom, in genuine 64-bit! She boots on the computer you've got *today*!
NVMe drives! USB! Gigabit Ethernet! Wi-Fi! HD Audio! Every last bit of that fancy new hardware, working for *one program
at a time*! The way nature intended!

But wait, there's more! Your old DOS games? Your old DOS programs? Included at NO EXTRA CHARGE! The 32-bit ones run
native on the processor, and the 16-bit ones run in an emulator so seamless, so invisible, you'll never even know it's
there! I don't even know it's there, and I'm the one selling it!

This isn't nostalgia, friend. Nostalgia is for window shoppers! This is the real thing: going *back* to the better
days of yesterday, on the hardware of today! And I'll tell you what, because I like you, because you remind me of
myself at your age, I'm going to let you have her for the low, low price of... nothing! Free! Free software, GNU
General Public License, version three or later, read the fine print, there's a lot of it!

So what do you say? Shall we get the paperwork going? No? Just looking? That's fine! That's fine! Take your time! I'll
be right here! Your `C:\>` will be right here too! It's been waiting for you all this time!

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
| File systems         | FAT12, FAT16 and FAT32 with long file names, exFAT, and ISO 9660 with Joliet and Rock Ridge; DOS64 boots from any of them. UDF 1.02 to 2.60, read-only, on discs and disks (`UDF.IFS`)
| Partitions           | MBR, with extended and logical partitions, and GPT
| USB                  | UHCI, OHCI, EHCI and xHCI controllers and hubs; keyboards, mice, tablets and gamepads, Xbox ones among them
| Keyboard and mouse   | PS/2 and USB, with every `KEYB` layout and the mouse wheel
| Sound                | Intel HD Audio (`HDA.SYS`), AC'97 (`AC97.SYS`), USB Audio Class 1 and 2 (`USBAUDIO.SYS`), Bluetooth headphones and speakers (`BTAUDIO.SYS`)
| Wired network        | 3Com EtherLink XL (`3C905.SYS`), Intel 8254x and 8257x gigabit (`E1000.SYS`, `E1000E.SYS`), Intel EtherExpress PRO/100 (`EEPRO100.SYS`), Intel 82575 to I211 (`IGB.SYS`), NE2000 and clones on PCI and ISA (`NE2000.SYS`), AMD PCnet (`PCNET.SYS`), VIA Rhine (`RHINE.SYS`), Realtek RTL8139, RTL8168/RTL8111 and RTL8125 2.5 gigabit (`RTL8139.SYS`, `RTL8168.SYS`, `RTL8125.SYS`), Broadcom Tigon3 (`TG3.SYS`), DEC Tulip (`TULIP.SYS`), Western Digital WD8003E ISA (`WD8003.SYS`)
| USB network          | ASIX AX88172 to AX88179 (`ASIX.SYS`, `AX88179.SYS`), Realtek RTL8152, RTL8153 and RTL8156 (`RTL8152.SYS`), CoreChip SR9700 (`SR9700.SYS`), CDC-ECM, CDC-NCM and RNDIS devices (`USBNET.SYS`), iPhone tethering (`IPHETH.SYS`)
| Wi-Fi                | Intel Wi-Fi 6 AX200 and Wi-Fi 6E AX210 (`IWX.SYS`), Realtek RTL8188CUS, RTL8188EUS and RTL8192CU (`RTL8XXXU.SYS`), Realtek RTL8811CU and RTL8821CU (`RTW88.SYS`); open, WPA2-Personal and WPA3-Personal networks
| Bluetooth            | Intel (`BTINTEL.SYS`) and Realtek (`BTRTL.SYS`) USB controllers, and other standard USB ones; keyboards, mice and gamepads, audio, and serial ports (`BTCOM.SYS`)
| Virtual machines     | virtio network (`VIRTIO.SYS`), VMware vmxnet3 (`VMXNET3.SYS`), Xen netfront (`XENNET.SYS`), QEMU's rocker switch (`ROCKER.SYS`)
| Network drives       | SMB shares of Windows, Samba and macOS as drive letters or by name (`SMB.IFS`), and DOS64's own shares (`SERVER`)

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
- **DR-DOS:** `MAXVIEW`, the graphical shell after ViewMAX, which is [Sapphire](#sapphire)'s desktop, `PASSWORD`,
  `LOCK` and `LOGIN`, and DR-DOS's switches throughout.
- **Networking:** `NET` with `NET USE`, `IPCONFIG`, `PING`, `FTP`, `TELNET`, `NTP`, `SERVER`, and `wget`.
- **And DOS64's own:** `SETUP`, `CONFIGURE`, which sets everything in one wizard, `INSTALLHW`, `PKG` for packages,
  `MIXER`, `SYSINFO`, `BLUETOOTH`, `JOYSTICK`, `IPHONE`, and `GZIP`, `BZIP2`, `LZIP` and `ZSTD`.

Left out on purpose are what does not apply to DOS64 or what it does otherwise: DoubleSpace, DriveSpace, Stacker and
SuperStor, `MEMMAKER`, `DOSSHELL` (`MAXVIEW` is the shell), `QBASIC` (Claunia's Rapid BASIC runs its programs), `MSAV`
and `VSAFE`, and the second names one DOS gave to another's programs.

## Sapphire

Yes, DOS64 has a graphical environment, and no, Dos S. Dosman has not been told. It is called Sapphire, and it is a
program: type `MAXVIEW` at the prompt to start it, choose `Exit to DOS` to leave it, and the `C:\>` is where you left
it. DOS64 still starts at the command line and still runs one program at a time; Sapphire is the one program that
runs, and gives each of its own a turn.

<p align="center"><img src="docs/sapphire/images/maxview-screen.png" alt="MAXVIEW, Sapphire's desktop" width="45%">
<img src="docs/sapphire/images/cpanel-theme.png" alt="The Control Panel" width="45%"></p>

### Why a DOS has a GUI

Because the DOSes it recreates had one. DR DOS 6 came with ViewMAX, which was GEM's Desktop cut down to a file
manager, and a DOS of the day was as often started into GEM, DOSSHELL or Windows as left at the prompt. Recreating
DR-DOS's programs meant recreating ViewMAX, and a ViewMAX drawn by code that only it used would have been a dead end:
the drawing, the windows and the controls it needed are what every graphical program needs. So they became a library,
and DOS64 gained what MS-DOS never had of its own: one way to write graphical programs, for the display, the fonts and
the pointing devices of today.

### GEM's heritage

Sapphire gives its programs what Digital Research's GEM gave theirs, and is laid out the same way:

- **The VDI** is Sapphire's drawing layer: lines, arcs, polygons, fills, patterns, bitmaps off the screen, clipping,
  the writing modes and text.
- **The AES** is its windows, events, menus, dialogs, object trees, resources, file selector, clipboard and desk
  accessories, with GEM's asynchronous model: a program registers its menu bar and its windows once, then waits in one
  loop for every event.
- **GEM.EXE and DESKTOP.APP** are `SAPPHIRE.EXE`, the host that owns the screen, and MAXVIEW, the desktop it runs when
  started alone. Programs are `.APP` files and accessories `.ACC` files, as GEM's were.

It is a clean-room work. GEM's sources, released under the GPL, were read to learn what the VDI and the AES do; none
of their code is in Sapphire, and Sapphire is not FreeGEM, OpenGEM or a port of either.

### Close to GEM at the source level, not compatible with it

Sapphire does not run GEM's programs and does not compile them unchanged: its API is its own and keeps none of GEM's
names, bindings or file formats. What it keeps is GEM's shape, so that porting a GEM program is changing its calls, not
rewriting it. `appl_init()` becomes `sap_init()`, `evnt_multi()` becomes `sap_event_wait()`, `form_do()` becomes
`sap_dialog_run()`, an `OBJECT` tree a `sap_object` tree, the VDI's `v_` functions the `sap_draw_` ones, and so on down
a table the Sapphire Developer's Guide gives in full. `RSC2SRS` converts a GEM resource file, `.RSC`, into a resource
script that `SRSC` compiles into the program itself.

Some of GEM is left out on purpose, each with its reason: metafiles and GDOS, several workstations, the shell calls
that spoke to GEM's Desktop, macro recording, the window animations, and the drawing along a list of rectangles, which
the host does for the program.

### What Sapphire adds to GEM

- **True colour:** every colour is red, green, blue and alpha, where GEM had sixteen by index; blending by alpha is
  added to GEM's writing modes.
- **The display's own resolution:** Sapphire draws on the native mode, with a whole-number scale chosen from the
  display's size, so that a 4K display shows sharp text at the size a VGA monitor showed it.
- **Outline fonts:** TrueType and OpenType fonts, hinted, beside GEM's own bitmap fonts, with text in UTF-8.
- **Colour icons:** in SVG and PNG, in several sizes, and every DOS64 program carries its own.
- **Themes:** one for the whole system, of seventeen colours named by their role, with ten presets: the default,
  FreeGEM's classic look and DR DOS 6's eight colour sets.
- **Several programs at once:** each with its windows, sharing the screen, where PC GEM ran one program and its
  accessories.
- **Resources inside the program:** menus, dialogs, strings by language, images and icons are sections of the
  executable, not a file beside it.
- **A host apart from its programs:** a program carries only small bindings, so a new theme, a better font or a
  display of another size reaches every program without building it again.
- **Today's files:** long file names in the file selector, and DOS64's clipboard.

### The programs recreated

<p align="center"><img src="apps/paint/images/window.png" alt="Sapphire Paint" width="45%">
<img src="apps/write/images/window.png" alt="Sapphire Write" width="45%"></p>

Three of GEM's programs are recreated on Sapphire, clean-room, from their manuals, their screens and watching the
originals run, as the DOS utilities are:

| GEM's            | DOS64's        | What it is
|------------------|----------------|------------------------------------------------------------------------------
| Desktop, ViewMAX | MAXVIEW        | The desktop, after DR DOS 6's ViewMAX: the drives' tree and folders in two windows, files copied, moved, found and undeleted, programs kept in groups, DR DOS's passwords, and the Calculator and the Clock as accessories. A Control Panel beside it sets the whole of DOS64
| GEM Paint 2.01   | Sapphire Paint | The painting program, tool for tool: its fifteen tools, inks, brush shapes and patterns, reading and writing GEM Paint's `.IMG` pictures and `.PAT` patterns byte for byte, and Windows bitmaps besides, with eight picture windows where the original had two
| GEM Write 1.0    | Sapphire Write | The word processor: the original's menus, keys, ruler, tabs and margins, pagination and embedded commands, its search and replace, and pictures in the text. It opens GEM Write's documents and saves its own format, `.SWD`, with proportional TrueType text

MAXVIEW comes with DOS64. Sapphire Paint and Sapphire Write are additional programs, each a package of its own in
`C:\APPS`, installed unless left out, each with its own User's Guide.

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
| DOS64 Sapphire User's Guide              | Sapphire, MAXVIEW, the accessories and the Control Panel
| DOS64 Sapphire Developer's Guide and Reference | Writing graphical programs: windows, menus, dialogs, drawing, resources, and porting from GEM
| Sapphire Paint and Sapphire Write User's Guides | The two programs, each in a book that comes with its package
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
- **Sapphire:** `<sapphire/sapphire.h>` and its bindings for graphical programs, with `SRSC` for their resources,
  `RSC2SRS` for GEM's, and CMake functions that make `.APP` and `.ACC` files.
- **Libraries:** mbedTLS with DOS64's certificate store for TLS, zlib and Zstandard, and the
  [optional libraries](#the-sdks-optional-libraries) below.
- **Samples:** some twenty-five of them, from "hello, world" in C, C++ and assembly to a resident clock, a driver,
  a TCP echo server and a graphics demo, each small and commented.

There is no POSIX layer: programs, and the software ported to DOS64, use ISO C and DOS64's own API, as ports to Win32
or to the classic Macintosh did. The SDK's runtime libraries are licensed Apache-2.0 WITH LLVM-exception, so programs
built with it may carry any license. The third-party libraries it includes keep their own, which apply to the programs
that choose to link them. [sdk/README.md](sdk/README.md) tells how to build with it, and the SDK Reference tells
everything else.

### The SDK's optional libraries

Third-party libraries come already built for DOS64, ported to its own API, so that programs find them ready to link.
On DOS64 each is a package of its own, which `SETUP` installs with the SDK unless it is left out, and `PKG` installs
and removes later. The SDK's archive for other computers has them all.

| Area                 | Libraries
|----------------------|------------------------------------------------------------------------------------------------
| Compression          | libbz2, zlib-ng, liblzma, LZ4, LZO, Brotli
| Archives             | libarchive, minizip-ng
| Data and text        | SQLite, Expat, libxml2, cJSON, inih, PCRE2
| Images               | libpng, libjpeg-turbo, giflib, libwebp, libavif, libheif
| Video                | dav1d and libaom (AV1), libde265 and kvazaar (HEVC)
| Fonts                | FreeType, HarfBuzz
| Sound                | libogg, libvorbis, libFLAC, libopus, opusfile, dr_libs, libxmp, SpeexDSP, FluidSynth, libmt32emu
| Games and graphics   | SDL 2 and SDL 3, each with its SDL_image, SDL_mixer, SDL_ttf and SDL_net; PhysicsFS, TinyGL, Box2D, Chipmunk2D
| Text-mode interfaces | PDCurses
| Network              | libcurl, nghttp2, libssh2
| Unit tests           | GoogleTest and GoogleMock, Unity

Most have permissive licenses. LZO is under the GPL, and libde265, libheif, FluidSynth and libmt32emu under the LGPL,
whose terms reach the programs linked with them. The SDK Reference gives each library's version, license and use.

## Disclaimer

Ah! The warranty! Yes! Great question! Love that question! Let me tell you all about our warranty. Our warranty is...
look, over there, is that a 486? No? My mistake. Where was I? Right! The warranty! There isn't one! None! Zero! Not on
the hull, not on the sails, not on the stern! DOS64 comes with ABSOLUTELY NO WARRANTY, it says so right here in the
GNU General Public License, and who am I to argue with the GNU General Public License?

Now, between you and me, she drives your real hardware directly. She writes partition tables! She formats disks! She
does it with *gusto*! So if there's anything on that computer you care about, and I mean anything, your files, your
photographs, your high scores, you back it all up *before* you take her out of the lot. Dos S. Dosman's Previously
Owned Operating Systems accepts no responsibility for lost data, lost partitions, lost weekends or lost dignity. All
sales final! No refunds! Not that there was anything to refund, because she was free!

And no, before you ask, I don't work for Microsoft. Or IBM. Or Digital Research, or Caldera, or Novell, or JP Software,
or anybody else who ever made a DOS. Never met 'em! They don't endorse me, they don't sponsor me, they don't return my
calls! DOS64 is a recreational project, built for fun and for the love of DOS. MS-DOS, PC-DOS, DR-DOS, 4DOS and every
other product name I've mentioned belong to their owners, who I'm sure are lovely people.

Pleasure doing business with you! Come back anytime! Tell your friends!

## License

DOS64 is free software, licensed under the GNU General Public License version 3 or (at your option) any later
version. See [LICENSE](LICENSE).

The SDK's runtime, linked into every program built with it, is licensed Apache-2.0 WITH LLVM-exception, and so is
Sapphire's library. Bundled
third-party programs, libraries and demos keep their own licenses, which come with them.
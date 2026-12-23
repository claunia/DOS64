# M13: the DPMI test matrix

Runs a freely licensed DOS program built with each DOS extender from the DOS64 prompt, and checks that it runs on the
VDM's native DPMI host rather than fully emulated: the serial log shows `[vdm] DPMI: a 32-bit client starts` after
each program's `[vdm] arguments:` line. The results are listed in docs/TESTING.md, "DPMI test matrix".

The programs are FreeDOS's packages of them. `make-matrix.sh` downloads them into the build directory, checks their
SHA-256 sums and puts them on a disk of their own, which the `matrix` VM attaches as D:. They are never committed or
put on DOS64's images.

## Setup

1. Build the `uefi-debug` images.
2. `tests/lemu/m13-dpmi/make-matrix.sh` builds `build/uefi-debug/lemu/m13-matrix.img`: the programs in `D:\BIN`, Open
   Watcom's DOS/4GW compiler, linker, headers and libraries in `D:\WATCOM`, and small input files in `D:\TEST`. A
   package it cannot download, or whose sum differs, is skipped and named, and so are its steps below. Run it again
   after the scenario to start from a clean disk.
3. Use LEMU's QEMU (`LEMU_QEMU`, docs/TESTING.md), which runs without KVM: each program takes several seconds to
   start, so give each wait a minute. Each program's end logs `[vdm] atexit` on COM1; keys typed while one runs are
   kept for the next (D097), so several commands can be typed at once.

## Hints

- **Reading the console:** the programs write to DOS64's console, so the debug monitor's `screen` command on COM1
  reads their output: `serial-write` `screen\r`, then `serial-expect` `\[monitor\] screen end`. Or take screenshots.
- **Native or emulated:** a program the native host does not run, because its extender switched the CPU itself,
  logs no `DPMI:` line, which fails the step even if the program works.

## Steps

1. Start the VM: `tests/lemu/vms/run-vm.sh matrix -S &`, `vm-wait` until `dos64-matrix` is up, `vm-power resume`,
   and `serial-expect` `DOS64: shell ready`. The start-up log shows `[drives] D: hd1p1` for the matrix's disk.
2. `type-text` `D:\n`, `CD \TEST\n` and `PATH D:\BIN;%PATH%\n`.
3. **CWSDPMI and DJGPP v2: NASM.** `NASM -f bin -o T.COM T.ASM\n`, then `T\n`: it prints `assembled`.
4. **FASM's own extender.** `FASM T.ASM F.COM\n` prints `flat assembler version 1.73.35` and `2 passes, 18 bytes.`;
   `F\n` prints `assembled`.
5. **PMODE/W: Info-ZIP's ZIP, and DJGPP v2: UNZIP.** `ZIP A.ZIP H.TXT T.ASM\n` prints `adding: h.txt` and
   `adding: t.asm`; `MD U\n`, `UNZIP -d U A.ZIP\n` extracts both; `FC H.TXT U\H.TXT\n` prints
   `FC: no differences encountered`.
6. **DJGPP v1 (go32): GZIP386.** `GZIP386 -9 H.TXT\n` replaces H.TXT with H.TXZ (gzip 1.2's 8.3 name);
   `GZIP386 -d H.TXZ\n` gives `H.TX`, and `FC H.TX U\H.TXT\n` prints `FC: no differences encountered`.
7. **CauseWay: 7-Zip, and PMODE/W: 7ZDEC.** `7ZA a S.7Z U\H.TXT\n` ends with `Everything is Ok`; `MD V\n`, `CD V\n`,
   `7ZDEC e ..\S.7Z\n` prints `- U/h.txt` and `Everything is Ok`; `CD ..\n` and `FC U\H.TXT V\H.TXT\n` print
   `FC: no differences encountered`.
8. **CauseWay: Euphoria.** `EX T.EX\n` prints `Euphoria`.
9. **DJGPP v2: Lua.** `LUA T.LUA\n` prints `Lua` and `42`.
10. **DOS/4GW: Regina REXX.** `REXX T.REX\n` prints DOS/4GW's banner, `DOS/4GW Protected Mode Run-time  Version 1.97`,
    and `REXX 5`.
11. **DOS/32A: its binder.** `SB /H\n` prints `SB/32A -- Bind Utility version 9.1.2` and its commands.
12. **DOS/4GW: Open Watcom.** `WATCOM\n` sets Open Watcom's environment; `WCL386 -l=dos4g HELLO.C\n` runs the
    compiler, `HELLO.C: 6 lines, included 771, 0 warnings, 0 errors`, and the linker, `creating a DOS/4G
    executable`, each under DOS/4GW; `HELLO\n` prints DOS/4GW's banner and `DOS/4GW 42`.
13. **HX: JWasm.** `JWASMD -bin -Fo J.COM J.ASM\n` prints JWasm's banner and `J.ASM: 11 lines, 2 passes`, with no
    errors; `J\n` prints `JWasm assembled`. JWASMD's DOS calls go through the host's translation (D112).
14. **The log.** Every program above logs `[vdm] DPMI: a 32-bit client starts` after its `[vdm] arguments:` line,
    T.COM, F.COM and J.COM excepted (they are real mode programs). The serial log has no `program ended by` line.

## Borland PowerPack

No freely distributable program built with the PowerPack (Borland's 32-bit DOS extender, 32RTM and DPMI32VM) has been
found, and Borland's compiler and run-time are not freely distributable either. This test needs the tester's own copy of
Borland C++: nothing of Borland's is committed, put on DOS64's images or kept with the test. It was run with Borland
C++ 4.52 (the Internet Archive's item `borland-c-4-5`), whose compiler and linker are PowerPack programs themselves, and
the 32RTM of Borland C++ 5.02 (item `borland-c-5-02`): 4.52's own 32RTM runs Borland's tools only, and refuses other
programs with "This program cannot be run in DOS mode".

### The files

Make a directory, `borland` below, with:

- `BIN`: `BCC32.EXE` and `TLINK32.EXE` from 4.52's `BC45\BIN`; `32RTM.EXE` and `DPMI32VM.OVL` from 5.02's `BC5\BIN`;
  `32STUB.EXE`, the stub TLINK32 puts in front of a PowerPack program, which neither release has as a file: the MZ
  program at the start of 4.52's `TLIB.EXE`, its first 2160 bytes, as its MZ header gives the size; `BCC32.CFG` with
  the lines `-ID:\BORLAND\INCLUDE` and `-LD:\BORLAND\LIB`, and `TLINK32.CFG` with `-LD:\BORLAND\LIB`.
- `LIB`: `C0X32.OBJ` and `CW32.LIB` from 4.52's `BC45\LIB`, and `DPMI32.LIB`, which neither release has either: the
  import library of the three `.DEF` files in 4.52's `BC45\SOURCE\RTL\SOURCE\DEFS\DPMI32`, made with Borland's own
  tools on DOS: `IMPLIB R.LIB 32RTM.DEF`, `IMPLIB K.LIB KRNLD32.DEF`, `IMPLIB U.LIB USERD32.DEF`, then
  `TLIB DPMI32.LIB +R.LIB +K.LIB +U.LIB`.
- `INCLUDE`: 4.52's `BC45\INCLUDE`.
- `SRC`: `RTMTEST.C`, a small C program that prints PASS and ends with code 42 when its checks pass: 32-bit `int` and
  pointers, INT 31h AX=0400h (the DPMI version, a 32-bit host) and AX=0500h through `__emit__` and pseudo-registers
  (inline assembly needs TASM32, which Borland C++ 4.52 does not have), eight blocks of 1 MiB allocated, written and
  read back, a file of 1000 lines created, read back, measured and deleted, and DOS's version through INT 21h AH=30h.
  `BCC32 -WX RTMTEST.C` builds it, on MS-DOS 6.22 as on DOS64.

`BORLAND=<the directory> tests/lemu/m13-dpmi/make-matrix.sh` copies it to `D:\BORLAND` on the matrix's disk.

### Steps

1. `D:\n`, `CD \BORLAND\SRC\n` and `PATH D:\BORLAND\BIN;C:\DOS64\n`, each once the prompt is back.
2. `BCC32 -WX RTMTEST.C\n` prints the banners of Borland C++ 4.52 and Turbo Link 1.50 and no error; `ECHO %?\n` prints
   `0`. BCC32 runs TLINK32 itself, in the same client.
3. `RTMTEST\n` prints `DPMI 1.00, flags 0001h`, `allocated 8 MB`, every check `ok` and `RTMTEST: PASS`; `ECHO %?\n`
   prints `42`.
4. The log shows `[vdm] DPMI: a 32-bit client starts` after the `[vdm] arguments:` lines of BCC32.EXE and RTMTEST.EXE,
   and no `DPMI client ended by` line.

## HIMEM, EMM386 and DPMS

These change `\DOS64\VDM\VDM.INI`, so run them on a copy of the image, or put the file back afterwards. The `disk` VM
is enough; DPMI16.COM is in `C:\TESTS`.

1. `EMM386\n` shows the defaults: `EMM386 is active.`, EMS on with its page frame at E000h, VCPI off, UMBs on.
2. `EMM386 NOVCPI RAM W=ON\n` says there is no Weitek coprocessor; `HIMEM /OFF /TESTMEM:OFF\n` says XMS is off;
   `HIMEM /BOGUS\n` says `HIMEM: unrecognized switch: /BOGUS` and changes nothing. `TYPE \DOS64\VDM\VDM.INI\n` shows
   the file with its comments, and a new `[dos]` section with `umb = on`, `ems = on` and `xms = off`.
3. `DPMS OFF\n`, then `\TESTS\DPMI16\n` and `ECHO %?\n`: `1`, as no DPMI host is found, and the log has no `DPMI:`
   line. `DPMS ON\n`, then the same: `DPMI16: all passed` and `42`.
4. `HIMEM /?\n`, `EMM386 /?\n` and `DPMS /?\n` show their usage.
5. `ECHO DEVICE=C:\DOS64\EMM386.EXE NOEMS > C:\CONFIG.SYS\n`, `ECHO DEVICE=C:\DOS64\DPMS.EXE OFF >> C:\CONFIG.SYS\n`,
   then `REBOOT /C\n` and `Y`: after `Starting DOS64...`, EMM386 shows EMS off and UMBs on, and DPMS says the native
   DPMI host is off. Delete `C:\CONFIG.SYS` and run `DPMS ON\n`, `EMM386 ON\n` and `HIMEM\n` to undo the changes.

## MEM and the VDM's memory

MEM starts the VDM to measure what DOS programs get (D110), which takes about a second with KVM.

1. `MEM\n`: after DOS64's own rows, `VDM Memory Type` lists Conventional (640K, about 634K free), Upper (64K), Extended
   (XMS), the total under 1 MB, Total and Free Expanded (EMS), the largest executable program size, the largest free
   upper memory block, and whether VCPI is available and how DPMI programs run. The log has `[vdm] atexit` for the run.
2. `MEM /C\n` adds `Modules using memory below 1 MB in the VDM`: MSDOS, FREE, and MOUSE in upper memory. `MEM /D\n`
   adds the conventional and upper memory detail: each memory control block's segment, size, name and type.
3. `EMM386 OFF\n` and `HIMEM /OFF\n`, then `MEM\n`: no Upper or EMS lines, and no XMS free. `EMM386 ON\n`,
   `EMM386 RAM\n` and `HIMEM\n` put them back.

## Cleaning up

Once the scenario has passed, delete its disk. The packages downloaded stay in `build/uefi-debug/lemu/m13-cache`, so
that `make-matrix.sh` need not download them again; naming `m13-cache` deletes them too. After a failure, keep them to
examine.

```sh
tests/lemu/vms/clean.sh m13-matrix.img
```
# M29: debugging

`debug.sh` runs without a person, on the `uefi-debug` images, in QEMU with KVM and `-cpu host` (LEMU's QEMU when
`LEMU_QEMU` is set; `ACCEL="-accel tcg"` without KVM), and exits with the number of checks that failed:

```sh
tests/lemu/m29-debug/debug.sh
```

It boots a FAT disk of `tests/lemu/vms/make-disk.sh` whose `AUTOEXEC.BAT` runs, with the output on COM1:

1. `\TESTS\DBGTEST` alone: it calls `TESTDLL.DLL`, which it is linked with and the loader loaded with it. Then it
   runs `DBGTEST STEP`, which sets TF and holds the step back with MOV SS over a syscall, so that it is taken in the
   kernel's syscall entry: the kernel goes on, and the child ends by a debug exception once back. It reports
   `DBGTEST.EXE: all passed`.
2. `DEBUG C:\TESTS\DBGTEST.EXE DEBUG`, its commands from `C:\DBGCMDS.TXT`: `G` runs to the program's INT 3, where RAX,
   RBX and RCX hold the addresses of a variable, a buffer and a function; `.WP RAX W 8`, `.WP RCX X` and `.WP RBX R 4`
   watch them, and each `G` stops at the next event: `Watchpoint 0 (write at ...)`, then a step with `T`, `Watchpoint 1
   (execution at ...)` with RIP at the function, `Watchpoint 2 (read or write at ...), by a system call` as the kernel
   reads the program's file into the buffer, the same twice as the program reads it, then `.DLL` lists the program and
   `TESTDLL.DLL` with their paths, and the variable's second write, and `Program terminated normally (0)`. After the
   end, `G`, `T`, `P`, `.S`, `.N`, `.O` and `.P $rax` say `No program is running`, and `.K` and `.V` `No program is
   stopped`, with no fault; `L` loads the program again, `G` stops at its INT 3 and the next `G` runs it to its end.
3. `DEBUG C:\TESTS\PDBTEST.EXE`, its commands from `C:\PDBCMDS.TXT`: `PDBTEST.EXE` is built with `-gcodeview`, its
   debugging information in `PDBTEST.PDB` beside it. `.DLL` names the PDB as where its debugging information came from,
   `.SYM pdbtest_*` finds its function and its variable, `.LINE` gives the function's file and line and line 44's
   address; `.BP pdbtest_add` and `.BL` show where its prologue ends, and `G @pdbtest_add` stops there, after the
   function's first instruction; `G @pdbtest.c:44` stops at that line, where `D @pdbtest_tally L 8` shows
   the variable's members, the count 1 and the total 0, and the program then ends normally.
4. `DEBUG C:\TESTS\VECTEST.EXE`, its commands from `C:\VECCMDS.TXT`: `VECTEST.EXE` sets ST0 to 1.5, MXCSR to 9F80h,
   XMM0 to the bytes 00h to 0Fh, XMM15 to the floats 1 to 4, and, where the processor has them, YMM1, ZMM2 and K1, and
   stops at an INT 3 with RAX saying which it has (1 for AVX, 2 for AVX-512). `.VR` shows the x87 words, ST0, MXCSR
   and XMM0 among the widest registers; `.VR XMM15` its floats, `.VR MM7` the MMX register under ST0, `.VR YMM1` its
   bytes with AVX or that there are none, `.VR ZMM2` and `.VR K1` theirs with AVX-512 or that there are none; `.VR
   RAX` is an error. Run on, the program finds its registers unchanged. With `ACCEL="-accel tcg"` (QEMU's default
   processor, without AVX) the same checks take the paths without AVX.

The log between `DBG-BEGIN` and `DBG-END` is printed, then a `PASS` or `FAIL` line for each check. Once every check has
passed, the script deletes its disks in `build/<preset>/lemu/m29-debug` and keeps `serial.log` there; after a failure,
they stay, to be examined.

`symbols.sh` runs the same way and checks that DOS64's own files are shipped without their debugging information and
that DEBUG finds it in the symbol tree:

```sh
tests/lemu/m29-debug/symbols.sh
```

Its disk has the build's symbol tree entry of `FORMAT.EXE` in `\DOS64\SYMBOLS`, as `FORMAT.EXE\<GUID><age>\FORMAT.DBG`
where the build staged it (`build/<preset>/symbols`), and the same debug file again as `LABEL.EXE`'s, under the GUID
and age of `LABEL.EXE`. DEBUG on the shipped `FORMAT.EXE` lists, with `.DLL`, the debug file in the tree as where its
debugging information came from, finds `main` with `.SYM main` and gives its file and line with `.LINE main`; on
`LABEL.EXE`, whose debug file is another build's, `.DLL` says it has no debugging information. Its log is between
`SYM-BEGIN` and `SYM-END`, and its files in `build/<preset>/lemu/m29-symbols`.

## Debug packages

`pkgdebug.sh` runs PKG's side of debug packages in the same way, and exits with the number of checks that failed:

```sh
tests/lemu/m29-debug/pkgdebug.sh
```

It makes with `mkpkg` two packages, TESTPKG and OTHER, in versions 1.0 and 1.1, and their debug packages, TESTPKG-DBG
and OTHER-DBG, each needing its package at exactly its version and holding a file in `\DOS64\SYMBOLS`; and a second
disk, D:, with four repositories signed by a test key, whose public half goes in `C:\DOS64\PKGKEYS`: `REPO1` with the
packages 1.0, `REPO2` with them in 1.1, `DBG1` with both debug packages 1.0 and `DBG2` with TESTPKG-DBG 1.1 alone. Its
`AUTOEXEC.BAT` runs, with the output on COM1:

1. `PKG REPO ADD R1 D:\REPO1`, then `PKG REPO ADD /DEBUG` of DBG2 and DBG1: `PKG.INI` has them under `[Debug
   repositories]`, `PKG REPO LIST` says `signed, debug packages` of them, and `PKG UPDATE` counts their debug packages.
2. `PKG LIST /AVAILABLE` and `PKG SEARCH TESTPKG` show TESTPKG and no debug package. `PKG INSTALL TESTPKG-DBG` says
   `PKG INSTALL /DEBUG TESTPKG` installs it, and `PKG INSTALL /DEBUG TESTPKG` that TESTPKG is not installed.
3. `PKG INSTALL TESTPKG OTHER`, then `PKG INSTALL /DEBUG TESTPKG OTHER-DBG` installs TESTPKG-DBG 1.0, not DBG2's 1.1,
   and OTHER-DBG 1.0; again, TESTPKG-DBG is installed already; its file is in `C:\DOS64\SYMBOLS`.
4. With REPO2 in place of REPO1, `PKG UPGRADE` lists TESTPKG-DBG 1.1 with the packages and OTHER-DBG to remove, which
   no debug repository has in 1.1, and does both.
5. `PKG REMOVE TESTPKG` removes TESTPKG-DBG, then TESTPKG; `PKG LIST` shows OTHER 1.1 and neither of them, and
   `\DOS64\SYMBOLS` is empty.

The log between `PKG-BEGIN` and `PKG-END` is printed, then a `PASS` or `FAIL` line for each check. Once every check has
passed, the script deletes its disks in `build/<preset>/lemu/m29-pkgdebug` and keeps `serial.log` there.
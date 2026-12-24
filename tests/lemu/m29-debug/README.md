# M29: the kernel's side of debugging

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
   `TESTDLL.DLL` with their paths, and the variable's second write, and `Program terminated normally (0)`.
3. `DEBUG C:\TESTS\PDBTEST.EXE`, its commands from `C:\PDBCMDS.TXT`: `PDBTEST.EXE` is built with `-gcodeview`, its
   debugging information in `PDBTEST.PDB` beside it. `.DLL` names the PDB as where its debugging information came from,
   `.SYM pdbtest_*` finds its function and its variable, `.LINE` gives the function's file and line and line 44's
   address; `G @pdbtest_add` stops at the function, `G @pdbtest.c:44` at that line, where `D @pdbtest_tally L 8` shows
   the variable's members, the count 1 and the total 0, and the program then ends normally.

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
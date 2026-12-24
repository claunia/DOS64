# M29: source-level debugging

`source.sh` runs without a person, on the `uefi-debug` images, in QEMU with KVM and `-cpu host` (LEMU's QEMU when
`LEMU_QEMU` is set; `ACCEL="-accel tcg"` without KVM), and exits with the number of checks that failed:

```sh
tests/lemu/m29-source/source.sh
```

The build splits the debugging information of `DBGSRC.EXE`, `DBGTEST.EXE` and `TESTDLL.DLL` from them as
it stages them: the script copies their debug files from the build's symbol tree, `build/<preset>/symbols`, into the
disk's `\DOS64\SYMBOLS`, as their debug package installs them, where DEBUG finds them.

It boots a FAT disk of `tests/lemu/vms/make-disk.sh` whose `AUTOEXEC.BAT` runs DEBUG twice, its commands from a file
and its output on COM1:

1. `DEBUG C:\TESTS\DBGSRC.EXE SPIN`, `DBGSRC.EXE` built by the SDK with `-g -O0` from `tests/sdk/dbgsrc`, its source
   beside it as `DBGSRC.C`: `.BP dbgsrc_compute`, `.BP DBGSRC.C:<line> IF i == 3` on the loop's second line and
   `.BP DBGSRC.C:<line> HITS 5` on its first; `G` stops at the function; `.SRC` lists the ten lines around it, the
   line marked `>` and its breakpoint `*`, and `.SRC` again the next ten, with the loop's breakpoints; `.S` steps
   into the inlined `dbgsrc_twice`, `.N` out of it and to the call of `dbgsrc_square`, `.S` into it, `.O` back, `.N` to
   the call of `strlen`, which has no debugging information, and `.S` over it; `G` stops at the condition in the
   loop's fourth turn, `.WP dbgsrc_total` watches the variable and `G` stops on its write; `G` stops at the fifth hit
   of the other line, `.BD 3` disables it, `.SRC DBGSRC.C:<line>` lists that line marked `>-`, the program there and
   its breakpoint disabled, and `G` runs to the loop without system calls. Once `DBGSRC: spinning` is in the log,
   the script sends Ctrl+Break with QEMU's `sendkey ctrl-pause` through the monitor's socket: `Stopped by
   Ctrl+Break`. `E @dbgsrc_release 1` ends the loop, and `G` runs the program to its end.
2. `DEBUG` alone: `.BP testdll_add` is pending; `N C:\TESTS\DBGTEST.EXE DEBUG` and `L` load the program with
   `TESTDLL.DLL`, where `.BL` finds it; `G` stops at the program's INT 3, `G` at the breakpoint in the DLL, `.O` returns
   to the program, and `G` runs it to its end.

The lines are found in `dbgsrc.c` by the `L:` marks at their ends, and the script checks the place of every stop, in
order, the messages of the breakpoints and the watchpoint, and that the condition and the hit count stop the loop in
the turns they should, by the lines `DBGSRC.EXE` prints.

The log between `SRC-BEGIN` and `SRC-END` is printed, then a `PASS` or `FAIL` line for each check. Once every check has
passed, the script deletes its disks in `build/<preset>/lemu/m29-source` and keeps `serial.log` there; after a failure,
they stay, to be examined.
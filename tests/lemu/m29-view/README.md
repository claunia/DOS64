# M29: DEBUG's full-screen view

`view.sh` runs without a person, on the `uefi-debug` images, in QEMU with KVM and `-cpu host` (LEMU's QEMU when
`LEMU_QEMU` is set; `ACCEL="-accel tcg"` without KVM), and exits with the number of checks that failed:

```sh
tests/lemu/m29-view/view.sh
```

It boots a FAT disk of `tests/lemu/vms/make-disk.sh` with the debug file of `DBGSRC.EXE` (built by the SDK with `-g
-O0` from `tests/sdk/dbgsrc`, its source beside it as `DBGSRC.C`) in `\DOS64\SYMBOLS`, whose `AUTOEXEC.BAT` runs
`DEBUG C:\TESTS\DBGSRC.EXE` at the keyboard. The script presses keys through QEMU's monitor (`sendkey`), and reads
the screen after each with the debug monitor's `screen` command on COM1, a few times until it shows what is expected:

1. `.VIEW` at the prompt shows the view: its title bar, the panes' titles, the registers and the flags, the keys.
2. `.BP dbgsrc_compute`, typed on the view's command line, writes its message to the output pane.
3. F9 stops at the function: the title bar's `DBGSRC.C:<line>`, the line in the source, the call stack and the locals.
4. F8 steps over the line with the inlined call, F7 into `dbgsrc_square`, Alt+F8 back out of it.
5. Down three times and F2 set a breakpoint on the function's last line (`.BP DBGSRC.C:<line>` in the output), and F9
   runs to it.
6. `.W dbgsrc_total` shows in the watches pane; F6 and Down choose `main`'s frame in the call stack, whose locals then
   show; `D @dbgsrc_word L 8` writes its dump to the output pane.
7. Shift+F6 twice gives the focus to the registers pane, and PgDn scrolls it to the vector registers: `FCW 037F`,
   `MXCSR 1F80` and the first of XMM0, YMM0 or ZMM0, as the processor has them; PgUp brings back the general ones.
8. Alt+X brings back DEBUG's prompt, and `Q` ends it; nothing faults.

The lines are found in `dbgsrc.c` by the `L:` marks at their ends. Every screen read is kept in `screens.log`. Once
every check has passed, the script deletes its disks in `build/<preset>/lemu/m29-view` and keeps `serial.log` and
`screens.log` there; after a failure, they stay, to be examined.
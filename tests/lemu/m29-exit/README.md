# M29: the exit criteria, DEBUG at its prompt and in its view, with DWARF and PDB files

`exit.sh` runs without a person, on the `uefi-debug` images, in QEMU with KVM and `-cpu host` (LEMU's QEMU when
`LEMU_QEMU` is set; `ACCEL="-accel tcg"` without KVM), and exits with the number of checks that failed:

```sh
tests/lemu/m29-exit/exit.sh
```

Its programs are those of `tests/sdk/dbgexit`, built by the SDK with `-g -O0`, each twice:

- `exitc.c`, a C program: a loop fills a structure, `struct sample`, and passes it to `exitc_measure`, which calls the
  DLL's `exitdll_mix`, and writes the global `exitc_total`; it prints `EXITC 125 125`.
- `exitcxx.cpp`, a C++ program: `figures::box`, a class with a base, `figures::figure`, and a virtual method `area()`
  written on one line; its method `mixed()` calls `area()` and the DLL's `exitdll_mix`; a loop over an array of them
  writes the global `exitcxx_total`; it prints `EXITCXX 88 88`.
- `exitdll.c`, the DLL.

`EXITC.EXE`, `EXITCXX.EXE` and `EXITDLL.DLL` have DWARF, which the build splits from them as it stages them: the
script copies their debug files from the build's symbol tree, `build/<preset>/symbols`, into the disk's
`\DOS64\SYMBOLS`, as their debug package installs them, where DEBUG finds them. `EXITCP.EXE`, `EXITCXXP.EXE` and
`EXITDLLP.DLL` are built with `-gcodeview`, their CodeView in `EXITCP.PDB`, `EXITCXXP.PDB` and `EXITDLLP.PDB` beside
them in `\TESTS`. The sources are in `\TESTS` too, where DEBUG finds the lines it shows.

It boots a FAT disk of `tests/lemu/vms/make-disk.sh` whose `AUTOEXEC.BAT` runs DEBUG eight times, then switches off:

1. At the prompt, its commands from a file and its output on COM1, on `EXITC.EXE`, `EXITCXX.EXE`, `EXITCP.EXE` and
   `EXITCXXP.EXE`, the same commands for both builds of a program:
   - C: `.BP exitc_measure` and `.BP EXITC.C:<line> IF i == 2` on the loop's write of the global; `G` stops at the
     function, after its prologue, where `.P *s` shows the structure, `{index = 0, value = 10, shade = DARK, label =
     ... "sample"}`; `.S` steps into the DLL, to `exitdll_mix`'s first line, where `.K` shows `exitdll_mix(a=0,
     b=10)`, `exitc_measure(s=...)` and `main()` with their files and lines, and `.V` the DLL's arguments and local;
     `.O` steps back out to the line of the call. `.BC 1` and `G` stop at the condition, in the loop's third turn,
     where `.V` shows `main`'s locals, the structure and `i = 2`; `.WP exitc_total` watches the global, and `G`
     stops after its write, at the loop's next line; `.BP exitdll_mix` and `G` stop in the DLL, called with `a = 3`;
     `G` runs the program to its end.
   - C++: `.BP figures::box::area`, the method on one line, and `.BP EXITCXX.CPP:<line> IF i == 1`; `G` stops at the
     method after its prologue (with PDB too, where the compiler marks no end of a prologue), where `.P *this` shows
     the class with its base, `{<figures::figure> = {_vptr$figure = ..., id = 1}, width = 2, height = 3}`, `.P width
     * height` its members by their names, and `.K` `figures::box::area(this=...)`, `figures::box::mixed(this=...)`
     and `main()`. `.O` steps out to `mixed`, `.N` to the call of the DLL, `.S` into it, where `.K` shows
     `exitdll_mix(a=6, b=1)` called by `mixed`, and `.O` back. Then the condition, in the loop's second turn, where
     `.V` shows the array of classes and `i = 1` and `.P boxes[1]` an element; the watchpoint on `exitcxx_total`; and
     the breakpoint in the DLL, called with `a = 20`, as in C.
2. At the keyboard, `DEBUG` on the same four programs, each in its full-screen view (`.VIEW`). The script presses keys
   through QEMU's monitor (`sendkey`), and reads the screen after each with the debug monitor's `screen` command on
   COM1, a few times until it shows what is expected:
   - C: the two breakpoints typed on the view's command line; F9 stops at the function: the title bar's
     `EXITC.C:<line>`, the line in the source, `exitc_measure(s=...)` and `main()` in the call stack; `.P *s` shows
     the structure in the output pane; F7 steps into the DLL, `exitdll_mix(a=0, b=10)` in the call stack and `sum` in
     the locals; Alt+F8 steps back out; `.BC 1` and F9 stop at the condition, where `.P i` shows 2; `.WP exitc_total`
     and F9 stop at the loop's next line, where `.P exitc_total` shows the value written, 69; `.BP exitdll_mix` and
     F9 stop in the DLL, `exitdll_mix(a=3, b=10)`; F9 runs the program to its end, `Program terminated normally (0)`
     in the output pane.
   - C++: F9 stops at `figures::box::area`, `figures::box::area(this=...)` above `mixed` and `main()` in the call
     stack; `.P *this` shows the class; Alt+F8 steps out to `mixed`, F8 over its line, F7 into the DLL,
     `exitdll_mix(a=6, b=1)`, and Alt+F8 back; then the condition (`.P i` shows 1), the watchpoint (42 written), the
     breakpoint in the DLL (`exitdll_mix(a=20, b=3)`) and the end, as in C.
   - Alt+X brings back DEBUG's prompt, and `Q` ends it.

The lines are found in the sources by the `L:` marks at their ends. The script checks the place of every stop at the
prompt, in order, and that nothing faults and no command is refused.

The log of the prompt's sessions, between `EXIT-BEGIN` and `EXIT-END`, is printed, then a `PASS` or `FAIL` line for
each check. Every screen read is kept in `screens.log`. Once every check has passed, the script deletes its disks in
`build/<preset>/lemu/m29-exit` and keeps `serial.log` and `screens.log` there; after a failure, they stay, to be
examined.
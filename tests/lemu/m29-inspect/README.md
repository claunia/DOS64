# M29: the call stack and expressions in DEBUG

`inspect.sh` runs without a person, on the `uefi-debug` images, in QEMU with KVM and `-cpu host` (LEMU's QEMU when
`LEMU_QEMU` is set; `ACCEL="-accel tcg"` without KVM), and exits with the number of checks that failed:

```sh
tests/lemu/m29-inspect/inspect.sh
```

The build splits the debugging information of `DBGEXPR.EXE`, `DBGEXPRX.EXE` and `TESTDLL.DLL` from them as
it stages them: the script copies their debug files from the build's symbol tree, `build/<preset>/symbols`, into the
disk's `\DOS64\SYMBOLS`, as their debug package installs them, where DEBUG finds them.

It boots a FAT disk of `tests/lemu/vms/make-disk.sh` whose `AUTOEXEC.BAT` runs DEBUG on two programs that the SDK
builds with debugging information (`tests/sdk/dbgexpr`), both linked with `TESTDLL.DLL` of `tests/programs`, with the
output on COM1:

1. `DEBUG C:\TESTS\DBGEXPR.EXE`, the C program, its commands from `C:\CEXPR.TXT`: `G @testdll_add` runs it into the
   DLL, to the end of `testdll_add`'s prologue. `.K` shows `testdll_add(a=14, b=0)` in `TESTDLL.DLL`, then
   `sum_point(p=..., scale=2)` and `main()` with their files and lines, then the C library's frames to the stack's end.
   `.F 1` and `.V` show `sum_point`'s arguments and its local `total = 14`; `.P` shows the structure `*p`, its
   enumeration `BLUE` and its string `"local"`. `.F 2` and `.V` show `main`'s locals; `.P` shows a global structure,
   an array, a character array as a string, arithmetic on them, `(enum colour)6` as `(GREEN | BLUE)`, says that
   `nosuch` is no symbol, and sets `counter = 42`. `.WP @counter W 4` and `.WP primes[2]` set watchpoints on a
   variable by `@name` and on an element of an array, its size its type's, `.WP` lists them and `.WPC *` clears them.
   `.W` watches two expressions, `.WL` lists them, `T` stops and shows them, and `G` runs the program to its end, where
   it prints `DBGEXPR 14 42`.
2. `DEBUG C:\TESTS\DBGEXPRX.EXE`, the C++ program, its commands from `C:\CXXEXPR.TXT`: stopped in `testdll_add` again,
   `.K` shows `testdll_add(a=6, b=7)`, `shapes::rectangle::area(this=...)`, `measure(s={...})` and `main()`. In the
   method's frame `.P *this` shows the class with its base, `{<shapes::shape> = {_vptr$shape = ..., id = 7}, width = 2,
   height = 3, form = oblong}`, and `width * height` and `id` are found as members of `this`; in `measure`'s, its
   reference argument; in `main`'s, `.V` shows `r`, `.P` the template's instance `shapes::buffer<long, 3>`, sets its
   element `numbers.items[1] = 25` and shows the scoped enumerator `shapes::kind::square`. The program prints
   `DBGEXPRX 13 65`.

The log between `INSP-BEGIN` and `INSP-END` is printed, then a `PASS` or `FAIL` line for each check. Once every check
has passed, the script deletes its disks in `build/<preset>/lemu/m29-inspect` and keeps `serial.log` there; after a
failure, they stay, to be examined.
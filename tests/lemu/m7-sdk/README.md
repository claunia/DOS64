# M7: the SDK

Checks that programs built with the SDK on the host run on DOS64: the C library, the C++ library with exceptions,
DLLs with thread-local storage, cooperative threads, the C++ file system library, and a program written in assembly
without the C library.

## Setup

Build the uefi-debug preset, which builds the SDK's sysroot from the llvm-project submodule (a Python with PyYAML is
needed) and stages `HELLO.EXE`, `HELLOCPP.EXE` and `HELLOASM.EXE` in `C:\DEV\SAMPLES`, each in its directory, and
`DLLTEST.EXE`, `THREADS.EXE` and `FILESYS.EXE` in `C:\TESTS`. Start the `disk` variant: `tests/lemu/vms/run-vm.sh disk
&`, `vm-wait` until `dos64-disk` is up, `serial-expect` `DOS64: kernel ready` from cursor 0, then `serial-write` `cd
C:\TESTS\r`.

## Steps

1. `serial-write` `exec C:\DEV\SAMPLES\HELLO\HELLO.EXE one "two words" three\r`, then `screenshot`. The screen shows
   `Hello from DOS64!`, `argv[0]` to `argv[3]` with `two words` as one argument, `PATH`, `4 squared is 16, pi is about
   3.14159` and the date. The monitor logs `ended: code 0`; with `fail` as the argument the code is 3.
2. `serial-write` `exec C:\DEV\SAMPLES\HELLOCPP\HELLOCPP.EXE\r`, then `screenshot`. The screen shows `Static constructor
   ran`, `Hello from C++ on DOS64!`, `Sorted: 1 3 5 8`, `dos appears 2 times`, `Owned ***` and `Caught: thrown five
   frames down`, and the program ends with code 0.
3. `serial-write` `exec C:\DEV\SAMPLES\HELLOASM\HELLOASM.EXE one "two three"\r`, then `screenshot`. The screen shows
   `Hello from x86-64 assembly on DOS64!` and `Command line: one "two three"`, and the program ends with code 0.
   `HELLOASM > C:\OUT.TXT` at the prompt writes both lines to the file.
4. `serial-write` `exec C:\TESTS\DLLTEST.EXE\r`: AUX reports `TESTDLL.DLL: attached`, `DLLTEST.EXE: all passed` and
   `TESTDLL.DLL: detached`.
5. `serial-write` `exec C:\TESTS\THREADS.EXE\r`: AUX reports `THREADS.EXE: all passed` (threads, mutexes, condition
   variables with and without timeouts, sleeping, `call_once`, errno and thread-specific data of each thread).
6. `serial-write` `exec C:\TESTS\FILESYS.EXE\r`: AUX reports `FILESYS.EXE: all passed` (directories, streams, copying,
   renaming, resizing, iterating, canonical paths, free space, write times, permissions and `remove_all`).
7. `vm-power quit`.

## Expected result

The three samples print what is described, the exception is caught, and the four tests pass.
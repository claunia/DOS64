# M14: the self-hosted SDK

Checks that DOS64 builds programs with its own SDK in `\DEV`: clang and lld, GNU make, NASM and ninja, and that
libuv's DOS64 layer, which CMake will use, runs programs, reads their output and handles files.

## Setup

Build the uefi-debug preset with the self-hosted SDK (`DOS64_BUILD_LLVM` and `DOS64_IMAGE_DEV`, both on by default),
which stages `\DEV` on the hard disk images and `UVTEST.EXE` in `C:\TESTS`. Start the `disk` variant with KVM:
`tests/lemu/vms/run-vm.sh disk -accel kvm -cpu host &`, and wait for `DOS64: shell ready` on COM1. Loading clang takes
about forty seconds a run.

## Steps

1. Type `\DEV\DEVVARS`, then `cd \DEV\SAMPLES`.
2. `CLANG HELLO\HELLO.C -o HELLO.EXE`, then `HELLO a b`: it shows `Hello from DOS64!` and its two arguments.
   `DEL HELLO.EXE`.
3. `MAKE CLEAN` removes the samples that came built, then `MAKE` builds every sample in its directory, among them
   `hello/hello.exe`, `hellocpp/hellocpp.exe`, `helloasm/helloasm.exe`, NASM assembling the last with `dos64.inc`
   from `\DEV\INCLUDE`, which DEVVARS's `NASMENV` names, and clang linking it with `-nostdlib`, and
   `driver/sample.sys`, linked with `-nostdlib` and `-ldos64krnl`. `HELLOASM\HELLOASM one two` shows
   `Hello from x86-64 assembly on DOS64!` and `Command line: one two`. A second `MAKE` says
   `make: Nothing to be done for 'all'.`, and `MAKE CLEAN` removes the programs.
4. `NINJA`: it builds them again, each in its directory, with the objects in `BUILD`; a second `NINJA` says
   `ninja: no work to do.`, and `NINJA -t clean` removes them.
5. `cd \TESTS`, then `UVTEST`: AUX reports `UVTEST.EXE: all passed` (timers, idle and async handles, a child's output
   through a pipe and its exit code, a missing program, a working directory, a chain of two programs through
   `uv_pipe()`, and file requests).
6. `CMAKE --version` shows `cmake version 4.5.1`, with no error about `CMAKE_ROOT`. `CMAKE -E make_directory
   C:\CMTEST\A`, `CMAKE -E copy C:\DEV\SAMPLES\HELLO\HELLO.C C:\CMTEST\A\X.C` and `CMAKE -E sha256sum C:\CMTEST\A\X.C`
   give the hash `sha256sum` gives `sdk/samples/hello/hello.c` on the host. In `C:\`, `CMAKE -E tar czf X.TGZ CMTEST`
   and `CMAKE -E tar tvf X.TGZ` list `CMTEST/`, `CMTEST/A/` and `CMTEST/A/X.C`, of 1119 bytes; `CMAKE -E rm -rf CMTEST`
   removes the directory, and `CMAKE -E tar xvf X.TGZ` brings it back, with the same hash. `CMAKE -E tar cf X.ZIP
   --format=zip CMTEST`, and the same with `--format=7zip`, make archives the host's `bsdtar` extracts. Type each
   command after the last has finished: keys typed while a program runs are lost when the keyboard buffer fills.
7. In a directory of its own on a writable drive, a `CMakeLists.txt` of `cmake_minimum_required(VERSION 3.25)`,
   `project(hello C)` and `add_executable(hello hello.c)`, with `HELLO.C` from `\DEV\SAMPLES\HELLO`: `CMAKE -G Ninja -B
   B` identifies `Clang 23.1.8`, detects the ABI (`done`), and writes the build files; `NINJA -C B` builds `hello.exe`,
   which runs, and a second `NINJA -C B` says `ninja: no work to do.` The configuration takes about four minutes, most
   of them loading clang. `CMAKE -G "Unix Makefiles" -B M` does the same with makefiles; `MAKE -C M` builds `hello.exe`,
   which runs, and a second `MAKE -C M` only says `[100%] Built target hello`.
8. In a directory of its own, a `CMakeLists.txt` of `project(none NONE)` and `enable_testing()`, with tests that run
   `${CMAKE_COMMAND} -E echo hello`, `-E false`, `-E echo "the answer is 42"` with `PASS_REGULAR_EXPRESSION`
   `answer is [0-9]+`, and `-E false` with `WILL_FAIL`: `CMAKE -G Ninja -B B` then `CTEST --test-dir B` reports the
   first, third and fourth passed, the second failed, and `75% tests passed, 1 tests failed out of 4`.
9. In a directory of its own, a `CMakeLists.txt` of `project(hello VERSION 1.2 LANGUAGES NONE)`,
   `install(FILES hello.c DESTINATION src)`, `set(CPACK_GENERATOR "ZIP;TGZ;TXZ")` and `include(CPack)`, with `HELLO.C`:
   `CMAKE -G Ninja -B B`, then `CPACK` in `B` makes `hello-1.2-DOS64.zip`, `.tar.gz` and `.tar.xz`, each holding
   `hello-1.2-DOS64/src/hello.c`, which the host's `bsdtar` extracts.
10. `vm-power quit`.

`cmake-cxx.sh` checks CMake's C++ by itself, with no settings:

    tests/lemu/m14-sdk/cmake-cxx.sh

It builds and runs on DOS64, with `CMAKE -G Ninja -B B` and `NINJA -C B`, a project of C++ alone, one of C and C++20
with a static library and a DLL, which it builds with GNU make too, and one that enables C++ after C; and the first
again with `CXX` set to `clang --driver-mode=g++`, and with `CLANG.EXE` named by its path in `CMAKE_CXX_COMPILER`. Then
CMake splits and joins lists of paths with drives.

## Expected result

Each program builds and runs as described, make and ninja find nothing to do the second time, UVTEST passes, and
CMake runs its commands.
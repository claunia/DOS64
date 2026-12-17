# DOS64 SDK

The DOS64 SDK builds native DOS64 programs and DLLs on a host with clang and lld: PE32+ images for the
`x86_64-w64-windows-gnu` target, linked against DOS64's own C and C++ libraries rather than any Windows library.

## Contents

| Path                          | What it is
|-------------------------------|------------
| `cmake/dos64-toolchain.cmake` | The CMake toolchain file
| `cmake/Platform/DOS64.cmake`  | The CMake platform module the toolchain file uses
| `sysroot/include`             | C and C++ headers, and `<dos64/dos64.h>` with `<dos64/syscalls.h>`
| `sysroot/lib`                 | `crt1.o`, `dllcrt1.o`, LLVM libc, libdos64, compiler-rt, libunwind, libc++abi, libc++
| `samples`                     | `hello` (C) and `hellocpp` (C++)

The runtime libraries are licensed Apache-2.0 WITH LLVM-exception: programs built with the SDK may carry any license.

## Requirements

clang and lld 23 or newer, llvm-ar and llvm-ranlib, and CMake 3.25 or newer.

## Building a program

```sh
cmake -S samples/hello -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$SDK/cmake/dos64-toolchain.cmake
cmake --build build
```

`HELLO.EXE` then runs on DOS64. `DOS64_SYSROOT` names another sysroot when the SDK's own is not wanted.

## What programs get

- **C:** the C17 library, with the functions DOS64 supports from POSIX: `open`, `read`, `write`, `lseek`, `close`,
  `dup`, `stat`, `fstat`, `mkdir`, `rmdir`, `unlink`, `chdir`, `getcwd`, `access`, `isatty`, `opendir`, `readdir`,
  `realpath`, `truncate`, `statvfs`, `utimes`, `setenv` and `unsetenv`. libdos64 adds `glob` and `fnmatch`, which
  ignore case as DOS does, `mmap` for anonymous memory (executable when asked, and always writable, so `mprotect` has
  nothing to do) and a `dlopen` that always fails.
  pthread threads are cooperative: one runs until it waits, sleeps or yields (D084). There are no signals or `fork`;
  `abort()` ends the program with code 3.
- **C++:** libc++ with exceptions, iostreams, threads, `<filesystem>` and `<fstream>`, without `std::random_device`,
  time zones or wide characters. There are no symbolic or hard links.
- **DOS64:** `<dos64/dos64.h>` has a function for every system call, such as `dos64_video_set_mode()` and
  `dos64_hook()`, and `dos64_syscall()` for making one directly.
- **Files** opened without `b` are text mode, as in DOS's C compilers: `\n` is written as CR LF, and CR LF reads
  back as `\n` (D040). Binary streams keep the bytes as they are.
- **Paths** are DOS paths: drive letters, `\` or `/` as separators, and long names.
- **`long`** is 32 bits wide, as on Windows; `wchar_t` is 32 bits wide, as on Unix.

## DLLs

A CMake `add_library(... SHARED ...)` target becomes a `.dll` with an import library. A DLL may define
`DllMain(void *module, unsigned reason, void *reserved)`, called with reason 1 when a program that uses it starts and
0 when it ends. DOS64 looks for DLLs in the program's directory, then in `\DOS64` on the boot drive, then along `PATH`.
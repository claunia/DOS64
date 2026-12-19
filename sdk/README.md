# DOS64 SDK

The DOS64 SDK builds native DOS64 programs and DLLs on a host with its own clang and lld: PE32+ images for DOS64's
target, `x86_64-pc-dos64`, linked against DOS64's own C and C++ libraries.

## Contents

| Path                          | What it is
|-------------------------------|------------
| `bin`, `lib`                  | clang and lld for the host, which know `x86_64-pc-dos64`, and clang's headers
| `cmake/dos64-toolchain.cmake` | The CMake toolchain file
| `cmake/Platform/DOS64.cmake`  | The CMake platform module the toolchain file uses
| `sysroot/include`             | C and C++ headers, `<dos64/dos64.h>` with `<dos64/syscalls.h>`, mbedTLS's headers,
|                               | `<dos64/tls.h>`, `<zstd.h>` and `<zlib.h>`
| `sysroot/lib`                 | `crt1.o`, `dllcrt1.o`, LLVM libc, libdos64, compiler-rt, libunwind, libc++abi, libc++,
|                               | mbedTLS (`libmbedtls`, `libmbedx509`, `libmbedcrypto`), `libdos64tls`, Zstandard
|                               | (`libzstd`) and zlib (`libz`)
| `samples`                     | `hello` (C) and `hellocpp` (C++)

The runtime libraries are licensed Apache-2.0 WITH LLVM-exception, mbedTLS Apache-2.0, Zstandard BSD-3-Clause and
zlib under the zlib license, whose texts are in `sysroot/share/licenses`: programs built with the SDK may carry any
license.

## Requirements

llvm-ar, llvm-ranlib, llvm-nm and llvm-objcopy, and CMake 3.25 or newer. The SDK's own clang compiles: the
system's does not know DOS64's target.

## Building a program

```sh
cmake -S samples/hello -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=$SDK/cmake/dos64-toolchain.cmake
cmake --build build
```

`HELLO.EXE` then runs on DOS64. `DOS64_SYSROOT` names another sysroot when the SDK's own is not wanted, and
`DOS64_SDK_BIN` another directory of clang and lld. Without CMake, `bin/clang --sysroot=$SDK/sysroot hello.c -o
HELLO.EXE` builds a program, and `bin/clang++` a C++ one.

## What programs get

- **C:** ISO C's library, C23's functions included, and nothing of POSIX (D111): files, directories, the console,
  memory and time beyond ISO C are DOS64's own calls in `<dos64/dos64.h>`. `<dos64/stdio.h>` adds a stream's handle
  and 64-bit seeking (`dos64_fileno`, `dos64_fseek64`, `dos64_ftell64`, D114). C11's `<threads.h>` threads are
  cooperative: one runs until it waits, sleeps or yields (D084, D113). There are no signals or `fork`; `abort()` ends
  the program with code 3.
- **C++:** libc++ with exceptions, iostreams, threads, `<filesystem>`, `<fstream>` and `std::random_device` (from
  `RANDOM$`), without time zones or wide characters, and in the C locale only. There are no symbolic or hard links.
- **DOS64:** `<dos64/dos64.h>` has a function for every system call, such as `dos64_video_set_mode()` and
  `dos64_hook()`, and `dos64_syscall()` for making one directly, with DOS-style helpers: `dos64_stricmp`,
  `dos64_match_name`, `dos64_split_path`, `dos64_is_console` and `dos64_to_errno`.
- **Files** opened without `b` are text mode, as in DOS's C compilers: `\n` is written as CR LF, and CR LF reads
  back as `\n` (D040). Binary streams keep the bytes as they are.
- **Paths** are DOS paths: drive letters, `\` or `/` as separators, and long names.
- **TLS and cryptography:** mbedTLS 3.6, its default configuration without what needs POSIX (its sockets, timers and
  file reading), its entropy from the processor's RDSEED or RDRAND (D146). `<dos64/tls.h>` runs a TLS client over a
  DOS64 socket, checking the server's certificate against `\DOS64\CERTS\CACERT.PEM` on the boot drive, or
  `%SSL_CERT_FILE%`, and the CAs imported as other `.PEM` files there: link `dos64tls mbedtls mbedx509 mbedcrypto`.
  A certificate that fails the check can be shown to the user and accepted, for the run or always
  (`dos64_tls_refused()`, `dos64_tls_accept()`, D152). A processor with neither RDSEED nor RDRAND gives no
  entropy, and TLS cannot start on it.
- **Compression:** Zstandard 1.5.7, without threads, and zlib 1.3.2, without its `gz*` file functions, which need
  POSIX's files: link `zstd` or `z`. DOS64's packages are compressed with Zstandard (D213).
- **`long`** is 32 bits wide, as on Windows; `wchar_t` is 32 bits wide, as on Unix.

## DLLs

A CMake `add_library(... SHARED ...)` target becomes a `.dll` with an import library. A DLL may define
`DllMain(void *module, unsigned reason, void *reserved)`, called with reason 1 when a program that uses it starts and
0 when it ends. DOS64 looks for DLLs in the program's directory, then in `\DOS64` on the boot drive, then along `PATH`.
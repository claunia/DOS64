# DOS64 SDK

The DOS64 SDK builds native DOS64 programs and DLLs on a host with its own clang and lld: PE32+ images for DOS64's
target, `x86_64-pc-dos64`, linked against DOS64's own C and C++ libraries.

## Contents

| Path                          | What it is
|-------------------------------|------------
| `bin`, `lib`                  | clang and lld for the host, which know `x86_64-pc-dos64`, clang's headers, and NASM
| `cmake/dos64-toolchain.cmake` | The CMake toolchain file
| `cmake/Platform`              | The CMake platform modules the toolchain file uses, and CMake on DOS64
| `sysroot/include`             | C and C++ headers, `<dos64.h>` with `<dos64/syscalls.h>` and `<ioctl.h>`, mbedTLS's
|                               | headers, `<dos64/tls.h>`, `<zstd.h>` and `<zlib.h>`; `dos64/dos64.inc` for NASM
| `sysroot/lib`                 | `crt1.o`, `dllcrt1.o`, LLVM libc, libdos64, compiler-rt, libunwind, libc++abi, libc++,
|                               | mbedTLS (`libmbedtls`, `libmbedx509`, `libmbedcrypto`), `libdos64tls`, Zstandard
|                               | (`libzstd`) and zlib (`libz`)
|                               | The optional libraries: bzip2's (`libbz2`, `<bzlib.h>`), zlib-ng (`libz-ng`,
|                               | `<zlib-ng.h>`), XZ Utils' (`liblzma`, `<lzma.h>`), LZ4's (`liblz4`,
|                               | `<lz4.h>`), LZO's (`liblzo2`, `lzo/*.h`), Brotli's (`libbrotlienc`,
|                               | `libbrotlidec`, `libbrotlicommon`, `brotli/*.h`), libarchive (`libarchive`,
|                               | `<archive.h>`), PCRE2 (`libpcre2-8`, `libpcre2-32`, `<pcre2.h>`), Expat (`libexpat`,
|                               | `<expat.h>`), cJSON (`libcjson`, `libcjson_utils`, `cjson/*.h`), inih (`libinih`,
|                               | `libINIReader`, `<ini.h>`), SQLite (`libsqlite3`,
|                               | `<sqlite3.h>`), libxml2 (`libxml2`, `libxml2/libxml/*.h`) and minizip-ng
|                               | (`libminizip`, `minizip/*.h`) and FreeType (`libfreetype`, `freetype2/ft2build.h`), HarfBuzz (`libharfbuzz`, `harfbuzz/hb.h`), libogg (`libogg`, `ogg/ogg.h`), libvorbis (`libvorbis`, `vorbis/*.h`), libFLAC (`flac`, `FLAC/*.h`, `FLAC++/*.h`), libopus (`opus`, `opus/*.h`), opusfile (`opusfile`, `opus/opusfile.h`), dr_libs (`dr_flac.h`, `dr_mp3.h`, `dr_wav.h`), libxmp (`libxmp`, `xmp.h`), SpeexDSP (`speexdsp`, `speex/*.h`), FluidSynth (`libfluidsynth`, `fluidsynth.h`), libmt32emu (`libmt32emu`, `mt32emu/mt32emu.h`), SDL 2 (`libSDL2`, `SDL2/SDL.h`), SDL 3 (`libSDL3`, `SDL3/SDL.h`), SDL_image for SDL 2 (`libSDL2_image`, `SDL2/SDL_image.h`), SDL_image for SDL 3 (`libSDL3_image`, `SDL3_image/SDL_image.h`), SDL_mixer for SDL 2 (`libSDL2_mixer`, `SDL2/SDL_mixer.h`), SDL_mixer for SDL 3 (`libSDL3_mixer`, `SDL3_mixer/SDL_mixer.h`), SDL_ttf for SDL 2 (`libSDL2_ttf`, `SDL2/SDL_ttf.h`), SDL_ttf for SDL 3 (`libSDL3_ttf`, `SDL3_ttf/SDL_ttf.h`), SDL_net for SDL 2 (`libSDL2_net`, `SDL2/SDL_net.h`), SDL_net for SDL 3 (`libSDL3_net`, `SDL3_net/SDL_net.h`)
| `samples`                     | `hello` (C), `hellocpp` (C++), `helloasm` (x86-64 assembly), `driver` and some twenty
|                               | more samples of DOS64's API, each in its directory; `README.TXT` lists them

The runtime libraries are licensed Apache-2.0 WITH LLVM-exception: programs built with the SDK may carry any license.
The third-party libraries are there for the programs that want them, and are linked only when asked for by name. Each
keeps its own license, whose terms a program that links it follows: mbedTLS Apache-2.0, Zstandard BSD-3-Clause, zlib,
zlib-ng and minizip-ng the zlib license, liblzma 0BSD, liblz4 and libarchive BSD-2-Clause, PCRE2 BSD-3-Clause, Brotli,
inih BSD-3-Clause, Expat, cJSON and libxml2 MIT, SQLite is in the public domain, libbz2
FreeType the FreeType License,
HarfBuzz the old MIT license, libogg, libvorbis, libFLAC, libopus and opusfile BSD-3-Clause, dr_libs MIT-0, libxmp MIT, SpeexDSP BSD-3-Clause, FluidSynth and libmt32emu LGPL-2.1-or-later, SDL 2 zlib, bzip2's and liblzo2 the GPL, version 2 or later, which then
covers the programs that link it. Their texts are in `sysroot/share/licenses`.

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
  memory and time beyond ISO C are DOS64's own calls in `<dos64.h>`. `<dos64/stdio.h>` adds a stream's handle
  and 64-bit seeking (`dos64_fileno`, `dos64_fseek64`, `dos64_ftell64`, D114). C11's `<threads.h>` threads are
  cooperative: one runs until it waits, sleeps or yields (D084, D113). There are no signals or `fork`; `abort()` ends
  the program with code 3.
- **C++:** libc++ with exceptions, iostreams, threads, `<filesystem>`, `<fstream>` and `std::random_device` (from
  `RANDOM$`), without time zones or wide characters, and in the C locale only. There are no symbolic or hard links.
- **DOS64:** `<dos64.h>` has a function for every system call, such as `dos64_video_set_mode()` and
  `dos64_hook()`, and `dos64_syscall()` for making one directly, with DOS-style helpers: `dos64_stricmp`,
  `dos64_match_name`, `dos64_split_path`, `dos64_is_console` and `dos64_to_errno`.
- **Files** opened without `b` are text mode, as in DOS's C compilers: `\n` is written as CR LF, and CR LF reads
  back as `\n` (D040). Binary streams keep the bytes as they are.
- **Paths** are DOS paths: drive letters, `\` or `/` as separators, and long names.
- **Sharing and locking:** a file is opened with a sharing mode, `DOS64_OPEN_SHARE_*` in `dos64_open()`'s flags, as
  INT 21h AH=3Dh took it, which says what others opening it meanwhile may do. `fopen()` opens in compatibility mode;
  a stream with another mode comes from `dos64_open()` and `dos64_fdopen()`. An open the modes refuse fails with
  `DOS64_E_SHARING_VIOLATION` after the retries `dos64_sharing_retry()` sets (3, 1 ms apart, at first), or, where
  compatibility mode meets another mode, as the critical error "Sharing violation", which the program's handler
  (`dos64_set_handler(DOS64_HANDLER_CRITICAL_ERROR, ...)`) or the user answers. `dos64_lock()` locks a range of
  bytes against everyone else's reads and writes, which fail with `DOS64_E_LOCK_VIOLATION`; an unlock names a locked
  range exactly, and a program's locks go when it closes the file. Both reach every program: native ones, DOS
  programs in the VDM, a server's other clients on a network drive, and SERVER's clients on DOS64's shares (D264).
  In C, `errno` is `EACCES` for both violations, and `ENOLCK` when the system holds as many locks as it can.
- **Printing:** a program prints by writing to `PRN` or `LPT1` to `LPT3`. When NET USE has connected one to a
  server's printer share, what it writes goes into a print job there (D266), which prints when the program closes
  the printer or ends; `dos64_net_printer()` prints the job now, keeps programs' output in one job, gives the setup
  string each job starts with, and turns tab expansion off, as INT 21h AX=5D07h to 5D09h and 5E02h to 5E05h did.
- **CD audio:** `DOS64_SYS_CD_AUDIO` (D267), which `dos64_cd_get_toc()`, `dos64_cd_play()` and the other `dos64_cd_`
  functions make, reads a CD drive's table of contents and plays, pauses, resumes and stops a range of its sectors,
  with each channel's volume and where it plays, as MSCDEX's audio requests did. The audio sectors are read and played
  on the sound card, at the CD volume MIXER sets; where the drive cannot read them, or no sound card is loaded, the
  drive plays them itself, to its own output. Playing goes on after the program ends.
- **A single floppy drive's letters:** a `DOS64_HOOK_FLOPPY` hook is called before the kernel asks for the other
  letter's diskette, with the new letter and the current one; returning 1 says the program asked for it on its own
  screen, as a full-screen program does, and the kernel's line is not shown (D268). `dos64_floppy_letter()` tells
  which letter the drive is, and makes it the other one without asking, as INT 2Fh AX=4A00h and 0050h:0004h did.
- **Mouse:** INT 33h's functions as DOS64 calls (`dos64_mouse_*()`), MS Mouse 6 and 7's later ones too (D272): up
  to three alternate handlers called while Shift, Ctrl or Alt are held, the PS/2 mouse's report rate, the cursor's
  hot spot and the pointer's ranges read back, and four acceleration profiles, loaded, read and chosen, as
  `dos64_mouse_set_profiles()` and `dos64_mouse_profile()`.
- **Switching the computer on:** `dos64_wake()` sets the date and time the computer switches itself on, once DOS64 has
  switched it off, under a name of the program's own, so that ALARM's and SCHEDULER's do not undo each other; DOS64
  sets the earliest into the RTC's alarm as it switches off (D270).
- **TLS and cryptography:** mbedTLS 3.6, its default configuration without what needs POSIX (its sockets, timers and
  file reading), its entropy from the processor's RDSEED or RDRAND (D146). `<dos64/tls.h>` runs a TLS client over a
  DOS64 socket, checking the server's certificate against `\DOS64\CERTS\CACERT.PEM` on the boot drive, or
  `%SSL_CERT_FILE%`, and the CAs imported as other `.PEM` files there: link `dos64tls mbedtls mbedx509 mbedcrypto`.
  A certificate that fails the check can be shown to the user and accepted, for the run or always
  (`dos64_tls_refused()`, `dos64_tls_accept()`, D152). A processor with neither RDSEED nor RDRAND gives no
  entropy, and TLS cannot start on it.
- **Compression:** Zstandard 1.5.7, without threads, and zlib 1.3.2, whose `gz*` functions use
  DOS64's files (D535): link `zstd` or `z`. DOS64's packages are compressed with Zstandard (D213).
- **Optional libraries:** each is in a package of its own on DOS64, which puts it in `\DEV` and needs the SDK, which
  needs none of them (D533); this archive has them all. libbz2 1.0.8, in `LIBBZ2`: link `bz2`. zlib-ng
  2.3.3, in `ZLIB-NG`, with its own API, beside zlib: link `z-ng`. liblzma 5.8.5, without
  threads, in `LIBLZMA` (D537): link `lzma`. liblz4 1.12.0, without threads, in `LIBLZ4` (D538): link `lz4`; its
  program, `LZ4`, comes with it (D566).
  liblzo2 2.10, GPL, in `LIBLZO` (D539): link `lzo2`. Brotli 1.2.1, in `BROTLI` (D540): link
  `brotlienc brotlicommon` to compress, `brotlidec brotlicommon` to expand; its program, `BROTLI`, comes with it (D566).
  libarchive 3.8.12, for archives of many formats, in `LIBARCHIVE`, which needs `LIBBZ2`, `LIBLZMA`, `LIBLZ4`
  and `EXPAT` (D542, D546): link `archive z bz2 lzma lz4 zstd mbedcrypto expat`; with its programs, `BSDTAR`,
  `BSDCPIO`, `BSDCAT` and `BSDUNZIP` (D566).
  PCRE2 10.50, for regular expressions, with its just-in-time compiler and without `regcomp()`, in `PCRE2` (D543):
  link `pcre2-8` or `pcre2-32`; with its programs, `PCRE2GREP` and `PCRE2TEST` (D566).
  Expat 2.11.0, for XML, in `EXPAT` (D544): link `expat`; with its program, `XMLWF` (D566).
  cJSON 1.7.19, for JSON, with cJSON_Utils, in `CJSON` (D547): link `cjson` and `m`, with `cjson_utils` before them,
  and `include/cjson` in the include path.
  inih r63, for INI files, in `INIH` (D548): link `inih`, with `INIReader` before it for C++.
  PDCurses 3.9, curses with its panels, public domain, in `PDCURSES` (D553): link `pdcurses`, or `curses`. It is wide,
  with UTF-8.
  libpng 1.6.59, for PNG images, in `LIBPNG` (D554): link `png`, `z` and `m`; with its programs, `pngfix` and `png-fix-itxt` (D566).
  giflib 6.1.3, for GIF images, in `GIFLIB` (D556): link `gif`; with the programs its Makefile installs (D566).
  libwebp 1.6.0, for WebP images, in `LIBWEBP` (D557): link `webp`, `sharpyuv` and `m`, with `webpdemux` or
  `webpmux` before them, and `include/webp` in the include path for `sharpyuv_csp.h`. `cwebp`, `dwebp` and its other
  tools come with it (D566).
  dav1d 1.6.0, for AV1 decoding, in `LIBDAV1D` (D560): link `dav1d`. `DAV1D.EXE` comes with it.
  libaom 3.15.3, for AV1 encoding and decoding, in `LIBAOM` (D562): link `aom`. `AOMENC.EXE` and `AOMDEC.EXE` come
  with it.
  libavif 1.4.2, for AVIF images, in `LIBAVIF` (D564): link `avif dav1d aom sharpyuv m` with `clang++`, or use its
  CMake package. `AVIFENC.EXE`, `AVIFDEC.EXE` and `AVIFGAINMAPUTIL.EXE` come with it.
  kvazaar 2.3.2, for HEVC encoding, in `LIBKVAZAAR` (D563): link `kvazaar` and `m`, with `KVZ_STATIC_LIB` defined.
  `KVAZAAR.EXE` comes with it.
  libde265 1.1.3, for HEVC decoding, in `LIBDE265`, with `DEC265.EXE` (D566), and libheif 1.23.7, for HEIF, HEIC and AVIF images, in `LIBHEIF`
  (D558, D565): link `heif`, `de265`, `kvazaar`, `dav1d`, `aom`, `jpeg`, `sharpyuv` and `z` with `clang++`. `HEIF-ENC`,
  `HEIF-DEC`, `HEIF-INFO` and `HEIF-THUMBNAILER` come with it (D566).
  libjpeg-turbo 3.2.2, for JPEG images, with its SIMD code, in `LIBJPEG` (D555): link `jpeg` for the libjpeg API, or
  `turbojpeg` and `z` for TurboJPEG's.
  SQLite 3.55.0, for SQL databases, in `LIBSQLITE` (D550): link `sqlite3` and `m`.
  libxml2 2.15.4, for XML and HTML, in `LIBXML2` (D545): link `xml2`, with `include/libxml2` in the include path;
  with its programs, `XMLLINT` and `XMLCATALOG` (D566).
  minizip-ng 4.2.2, for ZIP archives, in `MINIZIP`, which needs `LIBBZ2` and `LIBLZMA` (D536): link
  `minizip bz2 lzma zstd mbedcrypto z`; with its program, `MINIZIP` (D566).
  FreeType 2.15.0, for the glyphs of font files, in `FREETYPE`, which needs `LIBPNG` and `BROTLI` (D567): link
  `freetype png z brotlidec brotlicommon m`, with `include/freetype2` in the include path.
  HarfBuzz 15.2.0, which shapes text, in `HARFBUZZ`, which needs `FREETYPE` and `LIBPNG` (D568): link `harfbuzz`
  before FreeType's, and `harfbuzz-subset`, `harfbuzz-raster` or `harfbuzz-vector` before it, with
  `include/harfbuzz` in the include path.
  libogg 1.3.6, for Ogg streams, in `LIBOGG`: link `ogg`.
  libvorbis 1.3.7, for Vorbis sound, in `LIBVORBIS`, which needs `LIBOGG`: link `vorbisfile` or `vorbisenc`, then
  `vorbis ogg m`.
  libFLAC and libFLAC++ 1.5.0, for FLAC sound, in `LIBFLAC`, which needs `LIBOGG`: link `FLAC++`, `FLAC`, `ogg`.
  FLAC's programs are the `FLAC` package's.
  libopus 1.6.1, for Opus sound, in `LIBOPUS`: link `opus`.
  opusfile 0.12, for Ogg Opus files, in `OPUSFILE`, which needs `LIBOGG` and `LIBOPUS`: link `opusfile`, `opus`,
  `ogg`.
  dr_libs, headers that decode FLAC, MP3 and WAV sound, in `DR_LIBS`: compile them in and link `m`.
  libxmp 4.7.4, for tracker modules, in `LIBXMP`: link `xmp` and `m`.
  SpeexDSP 1.2.1, for resampling, echo cancelling and noise suppression, in `SPEEXDSP`: link `speexdsp` and `m`.
  FluidSynth 2.6.4, which plays MIDI with SoundFonts, and its `fluidsynth` program, in `FLUIDSYNTH`: link `fluidsynth`,
  `m` and `c++`.
  Munt's libmt32emu 2.8.6, which emulates the Roland MT-32 and CM-32L, in `LIBMT32EMU`: link `mt32emu` and `c++`.
  SDL 2.32.10, in `SDL2`: link `SDL2` and `m`.
  SDL 3.4.22, in `SDL3`: link `SDL3` and `m`.
  SDL_image 2.8.12, which loads pictures for SDL 2, and its `showimage` and `showanim`, in `SDL2_IMAGE`: link
  `SDL2_image`, `SDL2` and the libraries of PNG, JPEG, WebP and AVIF, with `clang++`.
  SDL_image 3.4.10, the same for SDL 3, and its `showimage3` and `showanim3`, in `SDL3_IMAGE`: link `SDL3_image`,
  `SDL3` and the same libraries.
  SDL_mixer 2.8.2, which mixes sounds and plays music with SDL 2, and its `playmus` and `playwave`, in `SDL2_MIXER`:
  link `SDL2_mixer`, `SDL2` and the libraries of Opus, Vorbis, FLAC, modules and FluidSynth, with `clang++`.
  SDL_mixer 3.2.6, the same for SDL 3, without programs, in `SDL3_MIXER`: link `SDL3_mixer`, `SDL3` and the same
  libraries, with `clang++`.
  SDL_ttf 2.24.0, which draws text with fonts for SDL 2, shaped by HarfBuzz, in `SDL2_TTF`: link `SDL2_ttf`, `SDL2`
  and the libraries of HarfBuzz and FreeType, with `clang++`.
  SDL_ttf 3.2.2, the same for SDL 3, and its `showfont`, in `SDL3_TTF`: link `SDL3_ttf`, `SDL3` and the same
  libraries, with `clang++`.
  SDL_net 2.4.0, the TCP and UDP networking of SDL 2, on DOS64's sockets, in `SDL2_NET`: link `SDL2_net` and `SDL2`.
  SDL_net 3.2.0, the same for SDL 3, and its examples, in `SDL3_NET`: link `SDL3_net` and `SDL3`.
  PhysicsFS 3.2.0, directories and archives as one tree of files, and its `test_physfs`, in `PHYSFS`: link `physfs`.
  TinyGL 0.4.1, a subset of OpenGL that the processor draws, on the screen or in memory, in `TINYGL`: link `TinyGL`
  and `m`.
  Box2D 3.2.0, 2D physics for games, in `BOX2D`: link `box2d` and `m`.
  Chipmunk2D 7.0.3, 2D physics for games, in `CHIPMUNK2D`: link `chipmunk` and `m`.
  nghttp2 1.72.0, HTTP/2, in `LIBNGHTTP2`: link `nghttp2`.
  libcurl 8.24.0, transfers by URL, in `LIBCURL`: `find_package(CURL CONFIG)`.
  libssh2 1.11.1, SSH, SFTP and SCP, in `LIBSSH2`: `find_package(Libssh2 CONFIG)`.
  GoogleTest and GoogleMock 1.18.0, unit tests for C++, in `GOOGLETEST`: `find_package(GTest CONFIG)`.
  Unity 2.7.0, unit tests for C, in `UNITY`: `find_package(unity CONFIG)`.
- **`long`** is 32 bits wide, as on Windows; `wchar_t` is 32 bits wide, as on Unix.

## Programs in assembly

DOS64's programs can be written in x86-64 assembly for NASM, without the C library (D265). `dos64/dos64.inc` gives
them DOS64's whole API: every constant of `<dos64/syscalls.h>`, made from it when the SDK is built, its structures'
members as offsets (`dos64_pib.command_line`) and sizes (`dos64_pib_size`), laid out as clang lays them out for C, and
macros:

- `dos64_entry`: the program's entry point, `dos64_start`, and the header in a `.dos64` section that DOS64 runs only
  programs with. The process info block, `dos64_pib`, is in RCX; RSP is 8 bytes below a multiple of 16, as after a
  call, with 32 bytes of shadow space above, but the entry point never returns.
- `dos64_call number, a, b, c, d, e, f`: a system call, with its number in RAX and its arguments in RDI, RSI, RDX,
  R10, R8 and R9, as many as it takes. Its result is in RAX, a negated `DOS64_E_*` for an error; RCX and R11 are lost,
  every other register is kept.
- `dos64_exit code`: ends the program.

```sh
nasm -f win64 -I $SDK/sysroot/include/ helloasm.asm -o helloasm.obj
bin/clang --sysroot=$SDK/sysroot -nostdlib helloasm.obj -o HELLOASM.EXE
```

`-nostdlib` leaves the C library and its start-up code out and keeps the entry point. With CMake, the toolchain file
gives NASM to the `ASM_NASM` language, with the include directory and the `win64` format: `samples/helloasm` is such a
project. Assembly that calls the C library or libdos64's functions instead starts at `main`, links without
`-nostdlib`, and calls them with the Microsoft x64 convention. On DOS64, `\DEV\DEVVARS` sets `NASMENV` so that NASM
finds `dos64.inc` in `\DEV\INCLUDE`.

## DLLs

A CMake `add_library(... SHARED ...)` target becomes a `.dll` with an import library. A DLL may define
`DllMain(void *module, unsigned reason, void *reserved)`, called with reason 1 when a program that uses it starts and
0 when it ends. DOS64 looks for DLLs in the program's directory, then in `\DOS64` on the boot drive, then along `PATH`.
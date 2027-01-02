# The SDK's optional libraries

Each of the SDK's optional libraries (`sdk/libraries`, D533) is a package of its own, which puts it in `\DEV` beside
the SDK. `run.sh` checks by itself the packages and SETUP with the first of them, LIBBZ2, and that programs use
ZLIB-NG, LIBLZMA, LIBLZ4, LIBLZO, BROTLI, LIBARCHIVE, PCRE2, EXPAT, CJSON, INIH, PDCURSES,
LIBPNG, GIFLIB, LIBWEBP, LIBJPEG, LIBDAV1D, LIBDE265, LIBHEIF, LIBSQLITE, LIBXML2, MINIZIP, FREETYPE, HARFBUZZ,
LIBOGG, LIBVORBIS, LIBFLAC, LIBOPUS, OPUSFILE, DR_LIBS, LIBXMP, SPEEXDSP, FLUIDSYNTH, LIBMT32EMU, SDL2, SDL3, SDL2_IMAGE, SDL3_IMAGE, SDL2_MIXER, SDL3_MIXER, SDL2_TTF, SDL3_TTF, SDL2_NET, SDL3_NET, PHYSFS, TINYGL, BOX2D, LIBNGHTTP2, LIBCURL, CHIPMUNK2D, LIBSSH2, GOOGLETEST and UNITY, and
SQLite's shell, the SQLITE package, and that SETUP installs each one's documentation in `\DEV\DOCS`:

    tests/lemu/sdk-libraries/run.sh

Given libraries, by their package's name, it builds, runs and checks only theirs, and SETUP installing them:

    tests/lemu/sdk-libraries/run.sh libjpeg

`sqlite` is `libsqlite` and its shell. What is LIBBZ2's alone, its debug package, removing it and SETUP leaving out the
SDK, runs with it; SETUP leaving out the SDK also runs with `sqlite`. A library just added is checked this way. What
follows is what the run of all of them expects.

It boots a FAT disk with every package installed, `\PACKAGES` and the debug packages' repository, and two blank disks.
What it expects:

1. `\TESTS\ZTEST` says `ztest: ok`: the SDK's own Zstandard and zlib work, and zlib's gzip files are written, added to,
   read out of order and refused as its documentation says. `\TESTS\BZ2TEST`, built on the host, says `bz2test: ok`:
   data compressed in memory, through a file and through a DOS64 handle comes back the same. `BZIP2RECOVER`, given the
   full path of a file that `BZIP2` compressed, saves its block to a file that expands to it. `\TESTS\ZNGTEST` says
   `zngtest: ok`: every level of zlib-ng and zlib is read by the other, their checksums are the same, and its gzip files
   do what zlib's do. zlib-ng's `MINIGZIP` and `MINIDEFLATE` compress and expand redirected data as it is.
   `\TESTS\FTTEST` says `fttest: ok`: FreeType has every driver, draws a TrueType font with both hinters, draws the same
   from it packed as WOFF and WOFF2, loads a colour bitmap from a PNG picture and reads a BDF font.
   `\TESTS\HBTEST` says `hbtest: ok`: HarfBuzz shapes Latin text with kerning, Hebrew and a combining accent, alike with
   its own font functions and FreeType's and from several threads, subsets a font, and draws a glyph as pixels and as
   SVG.
   `\TESTS\OGGTEST` says `oggtest: ok`: libogg's pages carry packets to a file and back, a damaged page loses only
   what is on it, and bits are packed both ways round.
   `\TESTS\VORBISTEST` says `vorbistest: ok`: libvorbis encodes two tones into an Ogg file and vorbisfile decodes it,
   from the start and from the middle, 20 dB or more above the difference. The host's ffmpeg, when it is there, decodes
   the file too.
   `\TESTS\FLACTEST` says `flactest: ok`: libFLAC encodes on four threads into FLAC and Ogg FLAC files, libFLAC++ decodes
   them bit for bit and seeks in them, and a tag is written. The FLAC package's `FLAC` and `METAFLAC` expand, encode,
   test and tag files and redirected data. The host's ffmpeg, when it is there, decodes their files too.
   `\TESTS\OPTEST` says `optest: ok`: libopus encodes a tone into an Ogg Opus file, which opusfile decodes and seeks in.
   The host's ffmpeg, when it is there, decodes the file too.
   `\TESTS\DRTEST` says `drtest: ok`: dr_wav writes a WAV file and reads it back, and dr_flac and dr_mp3 decode a tone.
   `\TESTS\XMPTEST` says `xmptest: ok`: libxmp plays a module made there, and upstream's samples, an XM file, a zipped IT
   file and a Fuchs Tracker module that ProWizard unpacks.
   `\TESTS\SPXTEST` says `spxtest: ok`: SpeexDSP resamples a tone, takes an echo and noise away, and puts packets back
   in order.
   `\TESTS\FSTEST` says `fluidsynthtest: ok`: FluidSynth loads a SoundFont, plays a note on a sound card and renders a
   MIDI file; the `fluidsynth` program plays and renders that file, reads a command file and takes commands.
   `\TESTS\MT32TEST` says `mt32test: ok`: libmt32emu, with stand-in ROMs, plays a sine wave timbre sent to it.
   `\TESTS\SDL2TEST` says `sdl2test: ok`: SDL 2's threads, synchronization, timers, files and pictures on the screen work, and it plays and records on the
   sound card, and reads a gamepad the test stands in for.
   `\TESTS\SDL2IMG` says `sdl2imagetest: ok`: SDL_image loads its own test pictures in every format it has, and
   writes PNG and JPEG; `SHOWIMAGE` and `SHOWANIM` show the files of their wildcards.
   `\TESTS\SDL3IMG` says `sdl3imagetest: ok`: the same for SDL 3, with animations loaded and written again, and
   `SHOWIMAGE3` and `SHOWANIM3`.
   `\TESTS\SDL2MIX` says `sdl2mixertest: ok`: SDL_mixer decodes a tone in each format and a module, synthesizes
   MIDI with Timidity and with FluidSynth, and plays; `PLAYWAVE` and `PLAYMUS` play the files of their wildcards.
   `\TESTS\SDL3MIX` says `sdl3mixertest: ok`: the same for SDL 3, without programs.
   `\TESTS\SDL2TTF` says `sdl2ttftest: ok`: SDL_ttf draws text with a TrueType font in each of its ways and styles,
   kerned and shaped by HarfBuzz, Hebrew from right to left, and shows it in a window.
   `\TESTS\SDL3TTF` says `sdl3ttftest: ok`: the same for SDL 3, with text objects drawn on a surface and by a renderer;
   `SHOWFONT` saves pictures of a font's glyphs.
   `\TESTS\SDL2NET` says `sdl2nettest: ok`: SDL_net resolves, sends and receives UDP and TCP, and accepts a connection,
   with `sdl2-net-peer.py` on the host at the other end. The machine has then a virtio card, its driver loaded by
   `CONFIG.SYS`.
   `\TESTS\SDL3NET` says `sdl3nettest: ok`: the same for SDL 3, with the same peer; `GET-LOCAL-ADDRS` and
   `RESOLVE-HOSTNAMES` show the card's address and look one up.
   `\TESTS\PFSTEST` says `physfstest: ok`: PhysicsFS writes, lists and deletes files, mounts a ZIP and a 7z archive
   made on the host, reads them on two threads and finds the disc in the CD drive, whose driver `CONFIG.SYS` loads;
   `TEST_PHYSFS` runs.
   `\TESTS\TGLTEST` says `tinygltest: ok`: TinyGL draws in memory and on the screen, and gives the screen back;
   `gears`, built from the package's documentation, draws 20 frames.
   `\TESTS\BOX2D` says `box2dtest: ok`: stacks of boxes come to rest, the same with one worker and with four;
   `\TESTS\B2SUITE`, Box2D's own unit tests, ends with `All Box2D tests passed!`.
   `\TESTS\NGHTTP2` says `nghttp2test: ok`: an HTTP/2 client and server of nghttp2 exchange eight requests and their
   answers' bodies, larger than the flow control's window, in memory.
   `\TESTS\CURLTEST`, against `curl-peer.js`, which needs Node and OpenSSL on the host, says `curltest: ok`: libcurl
   fetches over HTTP and, over HTTP/2, HTTPS, refusing a certificate until its CA is named or it is accepted; follows
   redirects, sends, authenticates, decompresses and keeps cookies; runs transfers together; downloads, uploads and
   lists over FTP, in active mode and over TLS too; and reads `file:` URLs. `CURL`, the CURL package's program,
   downloads to a file, to redirected output and two files at once, sends its redirected input, makes directories,
   speaks HTTP/2 and FTP, refuses an untrusted certificate, shows its manual and ends with its exit codes.
   `\TESTS\CHIPMUNK` says `chipmunktest: ok`: stacks of boxes come to rest, in a plain space and a threaded one,
   queries find them, a pin joint holds its length and a body left alone falls asleep.
   `\TESTS\SSH2TEST`, against an OpenSSH server that `ssh-peer.sh` runs on the host as the user, on 127.0.0.1 alone,
   says `ssh2test: ok`: libssh2 checks the host key and keeps it in a file of known hosts, logs in with ECDSA keys,
   with and without their public key files, and with an RSA key under a passphrase, runs a command while the program's
   other threads run, and copies files with SFTP and SCP, over a compressed connection too. It needs `sshd` and
   `ssh-keygen` on the host.
   `\TESTS\SDL3TEST` says `sdl3test: ok`: SDL 3's threads, synchronization, timers, calendar, files and pictures
   on the screen work, and it plays and
   records on the sound card.
   `MINIZIP` archives a directory and a wildcard's files, with AES too, and extracts what it archived.
   `\TESTS\MZTEST` says `mztest: ok`: minizip-ng archives files with each method, encrypted both ways
   and not, and extracts them with their names, dates and attributes; names in code page 437, the old minizip API and
   published vectors of its cryptography are right. The host's 7-Zip, when it is there, reads the archives too.
   `\TESTS\LZMATEST` says `lzmatest: ok`: liblzma's `.xz` and `.lzma` data comes back the same, its checksums are the
   published ones, and damaged data is refused. The host's xz, when it is there, reads its files too. The XZ package's
   `XZ`, `UNXZ`, `XZCAT`, `LZMA`, `XZDEC`, `LZMADEC` and `LZMAINFO` compress, expand and list files and redirected data.
   `\TESTS\LZ4TEST` says `lz4test: ok`: liblz4's blocks, frames and files come back the same, a file is read out of
   order, and damaged data is refused. The host's lz4, when it is there, reads its file too. `LZ4`, `UNLZ4` and `LZ4CAT`
   compress and expand files, redirected data and a directory's files.
   `\TESTS\LZOTEST` says `lzotest: ok`: liblzo2's algorithms make the same data as LZO's own build does on Linux, it
   comes back the same, and data cut short is refused.
   `\TESTS\BRTEST` says `brtest: ok`: Brotli's data of every quality comes back the same, whole, in pieces, with a large
   window and with a dictionary, a file of Brotli's own tests expands, what is not Brotli's is refused, and
   running out of memory is an error. The host's brotli, when it is there, reads its file too. `BROTLI` compresses and
   expands files its wildcards name and redirected data.
   `\TESTS\ARCTEST` says `arctest: ok`: libarchive archives a directory as tar, cpio, ZIP, 7z, ISO 9660 and xar, with
   every compression it has, encrypted and not, by name, by handle, as a `FILE`, in memory and in parts, and extracts it
   with its names, data, dates and attributes; dates in UTC do not depend on the zone, which is one with summer time, an
   mtree specification reads its files from the disk, a hole is zeros, a xar archive of 3000 files has names that XML
   must escape, what is damaged, not there or has another password is refused, and no temporary file stays. The host's
   7-Zip, bsdtar and xar, when they are there, read the archives too. `BSDTAR` archives, lists, extracts elsewhere
   without moving the current directory, appends and pipes; `BSDCAT` expands; `BSDCPIO` archives and copies the files a
   list names; and `BSDUNZIP` and `BSDTAR` extract an encrypted ZIP, with the password given or asked for.
   `\TESTS\PCRETEST` says `pcretest: ok`: PCRE2's 8-bit and 32-bit libraries match, replace, convert and refuse as their
   manual says, interpreted and compiled; the compiled code keeps its callers' registers, works on a stack of its own
   and gives its memory back. `\TESTS\PCREJIT`, PCRE2's own test of its compiler, passes its regression tests, and those
   with invalid UTF-8 and UTF-32. `PCRE2GREP` finds lines that end in CR and LF in a directory's files, takes wildcards,
   names to include and redirected input, and `PCRE2TEST` gives the results of PCRE2's first test.
   `\TESTS\EXPTEST` says `exptest: ok`: Expat reads documents whole and in pieces, their namespaces, entities and
   encodings, stops and goes on, and refuses what is wrong, at its place, and what grows without end; its hash tables'
   salt is from `RANDOM$`. `XMLWF` writes documents' canonical form and refuses one that is not well-formed.
   `\TESTS\EXPSUITE`, Expat's own tests, has none that failed.
   `\TESTS\CURSESTEST` says `cursestest: ok`: what PDCurses draws, in windows, panels and pads, with colours, line
   characters and UTF-8, is on the screen in its code page; the cursor, colours, screen sizes and `endwin` work.
   `PNGFIX` keeps a good image and `PNG-FIX-ITXT` mends a wrong `iTXt` length.
   `\TESTS\PNGCHECK` says `pngcheck: ok`: libpng writes images of each kind, in memory and in a file, reads them back
   as they were and refuses damaged ones. In `\PNG`, its own tests, in `\TESTS\PNG`, pass on its images.
   `\TESTS\GIFCHECK` says `gifcheck: ok`: giflib writes an animation by name and through a DOS64 handle, reads it
   back as it was and refuses what is not a GIF. Its own tests, which `gif-tests.py` takes from its makefile, run its
   programs in `\GIF`, those of `\TESTS\GIF` and `GIFLIB`'s utilities, and the host compares what they write with upstream's
   check files.
   `CWEBP` and `DWEBP` keep every pixel of a redirected image, and `IMG2WEBP`, `GIF2WEBP`, `WEBPINFO` and `WEBPMUX`
   make and describe images from PNG, JPEG and GIF ones.
   `\TESTS\WEBPCHEK` says `webpcheck: ok`: libwebp encodes images, lossy and lossless, with and without threads, and
   decodes them again, writes and reads an animation, converts with sharp YUV and refuses damaged data. In `\WEBP`,
   with libwebp-test-data's images, `\TESTS\WEBP\DWEBP` writes each in five formats, as `webp-tests.py` takes from
   upstream's `test_dwebp.sh`, with the listed MD5 sums, which the host checks.
   `\TESTS\DAV1DCHK` says `dav1dcheck: ok`: in `\AV1`, dav1d decodes streams of 8 and 10 bits, which the host's
   FFmpeg made, with worker threads. `DAV1D.EXE` decodes them, with its assembly and without, to the MD5 sums of the
   host's decoding.
   `DEC265` decodes the sample stream to the same planes, from a file and from redirected input.
   `\TESTS\DE265CHK` says `de265check: ok`: in `\HEIF`, libde265 decodes its sample stream with worker threads,
   checking the pictures' hashes, into the frames a build for the host decodes. `HEIF-INFO`, `HEIF-CONVERT`, `HEIF-ENC` and
   `HEIF-THUMBNAILER` describe, decode, encode and shrink its sample images. `\TESTS\HEIFCHEK` says
   `heifcheck: ok`: libheif decodes its example HEIC image, into the same planes as on the host, writes JPEG and
   uncompressed images in HEIF files and reads them back, and refuses what is not one. `\TESTS\HEIFSUIT` and
   `\TESTS\HEIFSUI2`, libheif's own tests as two programs, without those of the codecs it does not have, have none that
   failed.
   `\TESTS\JPEGCHEK` says `jpegcheck: ok`: libjpeg-turbo's two APIs write images and read them back, in memory and in a
   file, and refuse what is not one. Its own tests of `cjpeg`, `djpeg` and `jpegtran`, which
   `jpeg-tests.py` takes from their build, run the programs in `\DEV\BIN` and write outputs with upstream's MD5 sums,
   which the host checks. Those programs, `wrjpgcom` and `rdjpgcom` read and write redirected images as they are, and
   `tjbench` runs.
   `\TESTS\CJSONTEST` says `cjsontest: ok`: cJSON reads, changes and prints a document, keeps numbers and UTF-8 as they
   were, writes and reads a file, refuses what is wrong at its place, and points into and patches a document. In
   `\CJSON`, with cJSON's test documents, each of its own tests, in `\TESTS\CJSON`, passes.
   `\TESTS\INITEST` and `\TESTS\INIRTEST` say `initest: ok` and `inirtest: ok`: inih reads INI files with CR LF,
   and INIReader gives their values by type. In `\INIH`, with inih's tests and examples, each of its own test programs,
   in `\TESTS\INIH`, writes what its baseline has.
   `\TESTS\SQLITETEST` says `sqlitetest: ok`: SQLite queries, with FTS5, R-trees and math functions, locks its
   database between two connections, two programs and four threads, rolls back the journal of a program that ended
   in a transaction, and uses WAL in an exclusive connection. `\TESTS\SPEEDTST`, SQLite's speedtest1, verifies its
   results. `SQLITE3.EXE`, the shell, runs a script that writes, reads and lists files, with their modes and times,
   times a query and changes directory, and answers SQL given on its command line.
   `\TESTS\XML2TEST` says `xml2test: ok`: libxml2 reads a document by names with drives, either slash and `file:` URLs,
   with its DTD, entity and XInclude in other files, asks it with XPath, changes and writes it in several encodings, and
   does the same for schemas, HTML, catalogs, streams and threads. In `\XML2`, with libxml2's test documents,
   `XML2RUN`, its own regression tests, ends with `no errors`, and `XML2PARS`, `XML2CAT`, `XML2API`, `XML2CHAR` and
   `XML2DICT` with exit code 0. `XMLLINT` reformats and queries documents, read from files its wildcards name and
   from redirected input, and writes canonical XML; `XMLCATALOG` makes a catalog and looks a name up in it.
2. `PKG LIST` has LIBBZ2; `PKG OWNER` gives it `BZLIB.H` and `LIBBZ2.A`, and `LIBZ.A` to SDK; `PKG VERIFY` finds them
   as installed.
3. `CLANG -o BZ.EXE BZ2TEST.C -lbz2` builds the test on DOS64, and so does CMake, with `find_package(BZip2)`. Both
   build ZNGTEST too, with `-lz-ng -lz` and `find_package(zlib-ng)`, and MZTEST, with `-lminizip` and the libraries it
   needs, and `find_package(minizip)`, which finds them, LZMATEST, with `-llzma` and `find_package(LibLZMA)`, LZ4TEST,
   with `-llz4` and `find_package(lz4)`, LZOTEST, with `-llzo2` and `find_package(lzo2)`, BRTEST, with `-lbrotlienc
   -lbrotlidec -lbrotlicommon` and `find_package(brotli)`, ARCTEST, with `-larchive` and the libraries it needs, and
   `find_package(LibArchive CONFIG)`, PCRETEST, with `-lpcre2-8 -lpcre2-32` and `find_package(PCRE2 CONFIG)`, EXPTEST,
   with `-lexpat` and `find_package(expat CONFIG)`, CURSESTEST, with `-lpdcurses` and `find_package(Curses)`,
   PNGCHECK, with `-lpng -lz -lm` and `find_package(PNG)`,
   GIFCHECK, with `-lgif` and `find_package(GIF)`,
   WEBPCHECK, with
   `-IC:\DEV\INCLUDE\WEBP -lwebpmux -lwebpdemux -lwebp -lsharpyuv -lm` and `find_package(WebP CONFIG)`,
   DAV1DCHECK, with `-ldav1d` and `find_package(dav1d CONFIG)`,
   DE265CHECK, with `CLANG++`, `-lde265` and `find_package(libde265 CONFIG)`, HEIFCHECK, with `CLANG++`,
   `-lheif -lde265 -ljpeg -lsharpyuv -lz` and `find_package(libheif CONFIG)`,
   JPEGCHECK, with `-lturbojpeg -ljpeg -lz` and `find_package(JPEG)`,
   CJSONTEST, with `-IC:\DEV\INCLUDE\CJSON -lcjson_utils -lcjson -lm` and `find_package(cJSON CONFIG)`, INITEST and INIRTEST, with `-linih` and `-lINIReader -linih` and `find_package(inih
   CONFIG)`, SQLITETEST, with `-lsqlite3 -lm` and `find_package(SQLite3 CONFIG)`, and XML2TEST, with
   `-IC:\DEV\INCLUDE\LIBXML2 -lxml2` and `find_package(libxml2 CONFIG)`.
   CMake's own libarchive, which has the same DOS64 sources, lists an archive of ARCTEST's with `cmake -E tar`, makes a
   ZIP, a 7z and a `.tar.xz` one, which the host's 7-Zip reads, and extracts the last two; and CPack makes its packages.
4. `PKG INSTALL /DEBUG LIBBZ2` installs LIBBZ2-DBG. With `-LC:\DEV\LIB\DEBUG`, DEBUG stops at `BZ2_bzopen`, in a line of
   `bzlib.c`.
5. `PKG REMOVE SDK` is refused, as LIBBZ2 needs it, and so is `PKG REMOVE LIBBZ2`, as MINIZIP needs it.
   `PKG REMOVE MINIZIP LIBARCHIVE LIBBZ2` removes the three, with LIBBZ2's debug package; the SDK is still as
   installed and builds HELLO, and a program with `-lbz2` no longer builds. `PKG INSTALL LIBBZ2` brings it back.
6. `SETUP /DISK:2` installs the SDK and the libraries, and `SETUP /DISK:3 /WITHOUT:SDK` neither. Both install
   SQLite's shell, and add `\APPS\BIN` to the PATH of their `AUTOEXEC.BAT`.

A library added later gets its test program in `tests/sdk/`, staged in `\TESTS` and run here as BZ2TEST is,
under its name in `run.sh`'s list of libraries.

zlib-ng chooses its vector code by the processor. This runs it all on one without SSSE3 or AVX:

    ACCEL='-accel kvm -cpu qemu64' tests/lemu/sdk-libraries/run.sh

Last run on 2027-01-01, in LEMU's QEMU with KVM, with the host's processor, which has AVX2 and not
AVX-512, and with qemu64: as written.
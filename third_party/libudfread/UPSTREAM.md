# libudfread

VideoLAN's libudfread, the reader of UDF that VLC and libbluray take DVDs and Blu-ray discs with. DOS64 builds its
volume and file structure layers into its UDF reader, `drivers/fs/udf`, the part of `UDF.IFS` that reads UDF 1.02 to
2.60 from sectors.

| Item     | Value
|----------|-------
| Package  | libudfread 1.3.0 as prepared for release, 72 commits after 1.2.0 (`1.2.0-72-g8394f9d`), not yet tagged
| Origin   | https://code.videolan.org/videolan/libudfread.git, commit `8394f9d70c83138e87a688b65af07f4caa6119ec`
|          | (2026-12-16, "Prepare release 1.3.0")
| Upstream | https://code.videolan.org/videolan/libudfread
| Authors  | VLC authors and VideoLAN; Petri Hintukainen (`src/attributes.h`: hpi1)
| License  | LGPL-2.1-or-later (`COPYING`, SHA-256 `dc626520dcd53a22f727af3ee42c770e56c97a64fe3adb063799d8ab032fe551`), as
|          | the header of every file says
| Imported | 2026-12-24

The files taken, from the library's `src/`: `ecma167.c` and `ecma167.h`, ECMA-167's descriptors; `udf_volume.c` and
`udf_volume.h`, the volume recognition sequence, the anchors and the volume descriptor sequence; `udf_fs.c` and
`udf_fs.h`, file entries, allocation extents and directories; and the headers they include, `blockinput.h`,
`logger.h` and `attributes.h`. They are unmodified but for the line `SPDX-License-Identifier: LGPL-2.1-or-later` added
at the top of each, as none had one. `ChangeLog` is the release's.

Left out: `udfread.c` and `udfread.h`, the library's public interface, which DOS64's reader replaces, as it needs the C
library's files, `getenv()`, `strtok_r()` and threads; `default_blockinput.c`, which reads image files with POSIX's
`open()` and `pread()`; `udf_atomic.h`; the version files; and the Meson build, the examples, the tests and the
documentation.

DOS64's changes are patches in `drivers/fs/udf/patches`, applied to a copy of these files when building.
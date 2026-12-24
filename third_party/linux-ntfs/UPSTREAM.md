# Linux's NTFS driver

The NTFS driver of the Linux kernel, `fs/ntfs`: Namjae Jeon's remake of Anton Altaparmakov's driver, which reads and
writes NTFS volumes, compressed files and Windows' compact files included, merged in Linux 7.1. DOS64's NTFS reader
builds it, read only, over a layer of its own that stands for the Linux kernel: `drivers/ifs/ntfs/` holds the layer
(`compat/`), the interface the reader gives NTFS.IFS (`ntfsread.h`), and the list of what is built (`sources.cmake`).

| Item         | Value
|--------------|-------
| Package      | Linux 7.4, tag `v7.4`, commit `87b69755cfd30f028f8f8822a7f1ea88036f7d88` of 2026-12-20
| Origin       | https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git (`fs/ntfs/`, `LICENSES/preferred/`)
| Authors      | Namjae Jeon and LG Electronics, Anton Altaparmakov and Tuxera, Richard Russon, Jean-Pierre André, Szabolcs Szakacsits, Yura Pakhuchiy, Erik Larsson, Eric Biggers, Martin von Löwis, Régis Duchesne, and the others each file names
| Licence      | GPL-2.0-or-later, but for `lib/decompress_common.c` and `lib/decompress_common.h`, MIT; each file's SPDX line says which
| Distribution | Linked into NTFS.IFS, whose licence is GPL-3.0-or-later
| Imported     | 2026-12-24

The files are unmodified. Every `.c` and `.h` file of `fs/ntfs` and `fs/ntfs/lib` is here; the directory's `Kconfig`
(GPL-2.0-only) and `Makefile` (GPL-2.0) are not, as DOS64 builds the driver with CMake. The kernel as a whole is
GPL-2.0-only with the syscall note (its `COPYING`), but each of its files is under the licence its SPDX line names, and
these say `GPL-2.0-or-later` or `MIT`, which allow them to be linked into DOS64 under GPL-3.0-or-later.
`LICENSES/preferred/GPL-2.0` and `LICENSES/preferred/MIT` are Linux's copies of the two licences' texts.

None of the Linux headers the driver includes is imported: they are GPL-2.0-only, and so is the code behind them (the
VFS, the page cache, the block layer, iomap). `drivers/ifs/ntfs/compat/` writes what the driver needs of them for DOS64,
from what each interface does: the build generates every `<linux/...>` header the driver includes as a line that
includes `compat/kcompat.h`. The driver's `uapi/linux/ntfs.h` (GPL-2.0 WITH Linux-syscall-note), which only `file.c`
and `named_stream.c` include, is not imported either.

Not every file is built. `aops.c`, `iomap.c` and `bdev-io.c` read through Linux's iomap layer and bios, and `file.c`,
`namei.c`, `named_stream.c` and `sysctl.c` are the VFS's file, directory, stream and sysctl operations; the reader
replaces what the rest of the driver needs of them with `compat/kglue.c`. They are kept for the write support a later
NTFS.IFS may have. The driver is built with Linux's own options that change C's meaning (`-funsigned-char`,
`-fno-strict-aliasing`, `-fno-strict-overflow`, `-fno-delete-null-pointer-checks`) and with
`CONFIG_NTFS_FS_WOF_COMPRESSION`, so that compact files are read.

Updating the driver is replacing these files with those of a newer Linux and building the unit tests in
`tests/unit/ntfs/`: the compiler then names what the compatibility layer lacks.

| File | SHA-256
|------|---------
| `aops.c` | `80f1b82a7c0ae55ab0cd95c7650935b6ca55d7d69820970abe7f9934c4382406`
| `attrib.c` | `c055fbde9c753fcbc30ae2bd520199d83019fad9a5e16e8824026f1d60a17b1c`
| `attrlist.c` | `fa0f5a44b8a78f30523c4f9f1f5ef3ce99cf39f012ac97f32c5b97135527433d`
| `bdev-io.c` | `d0c0b23050d35ff8be2f2f15de3ddd9976f1771b2b49489f0d916edb974f6200`
| `bitmap.c` | `67b8483a26a5a1f593a5ccfccebfb8cb81ad8ba799c035607798c6ce27447e04`
| `collate.c` | `e1d8626a487e0a71a7742928405e02fee847d31f5261d530aa0669ef0051712f`
| `compress.c` | `349b34c7a74334a3c10b66ba832f711baf6520fa6eb869da9f34a3fc5dcc986a`
| `debug.c` | `fa9a92cfdb8f47c3cc5244131acaa19a0d8ff3ffa21e04fa5a71237817229988`
| `dir.c` | `cfe5f99216a039c40d3e7edc2f431ad742d26848a27b87950ad6d2d8b4067209`
| `ea.c` | `d569f28e2697c25c70a1699e1b4fecbfebac16fcd2f7ee286bfe72ddebc51422`
| `file.c` | `b7e2af966b713fe96271af6e4679411af6518a6d6ee7e4333f25cf81da7e8077`
| `index.c` | `73f217ba7dcdbb18d08cd0002da099420c07975f37980986e82f4bb5ba148ae1`
| `inode.c` | `b0fe9c55a890a392f3011d736e01c47611b7781cb8a09bdba5618f2eacc5df31`
| `iomap.c` | `0c3a0be68fa4f7bc81d3c2dd8defb26243e88394e963d04f3033075cd06a57d8`
| `lcnalloc.c` | `951c57bdd22caf82584814414f4b72b8381b682014fce5e9517ab584cae2af04`
| `logfile.c` | `149f623ac211dfad4597d8b694e25d0fa6936a1ade197f8f99735ea68c304642`
| `mft.c` | `dae6674282577088070deb50cda6ab854df240cd6ffa878680e693b5fcb47304`
| `mst.c` | `52abc3a2a40b40e58a59f1bb6ae8121250ff7d6f871c527f9c50074aa2da5ee1`
| `named_stream.c` | `fa104a2e19eeb19512a7412a420600c3b3c20c09764a8772a46e035df726b289`
| `namei.c` | `87c77593d33be72a91f216477ffe679e0f0e1637a1c5c9fde1ff9991e788118f`
| `object_id.c` | `84bb3475d914daf45c58a34509ce3e8bc5d539051232c1bcbca384ef2cb58f6f`
| `reparse.c` | `d2db9eab33c118c22365428a3c33b34e1108a4de1ecaaefd1d887b0fdcecfc4d`
| `runlist.c` | `f742e19fff655fe2b3dad55be710574aad0ffe17324c58506b9a7f8936d99b8e`
| `super.c` | `bfa6016b85232451a619aef483ba04a8e9941c0f90a97dd03c21bc5019dedae5`
| `sysctl.c` | `1430e436bc5b478e735aeacc1d52b2b6a4cb10fdcb16c4d053d7a65adfec9b7b`
| `unistr.c` | `8475b555af1deedf0f7c703c8d359d9f8327dfa1f6ee193ea724e7ab804858f2`
| `upcase.c` | `ddec4358ac682b1916647068eb9ab9e1cab935fcf5b421efe1ac97076d0df406`
| `wof.c` | `918470b58aff94781fd939da3f32806bd3506bbe17f2bdb360abf54070529a60`
| `attrib.h` | `07cb2a234007e1467e9edf76f13b678f587acbf888da673b6531c35b17f3e962`
| `attrlist.h` | `0473b67f29374b811d98c8a5cdc761e761e591f56ae3f75c30c3ae0bfaaa619f`
| `bitmap.h` | `7b173b756d5cd9a2fd031b94ef19c05ad8a1a59334fd5aae8f5745b5ae473558`
| `collate.h` | `15a2a9ebdf934016c1c72ec747441612e8ea86ce97176c6a560304f30e1485ef`
| `debug.h` | `14a3fec37e0f2d63e6b686c8cd4a272f6b67a0b7f10b6a4ab39493666df72e3b`
| `dir.h` | `6896c79e07b486f9051dafa2186c0cf283739496e9c5573c78f5b74c3da1dc71`
| `ea.h` | `d96b0e261a545f63347bf4c15d5361f110fd6c8fdbf0b57928ef569cc02f5377`
| `index.h` | `520586f9ec1f0e77b257727d1c600d310f659786981ffe73f236b0cf4aff30bc`
| `inode.h` | `5cf7c0c3c863c022829bc228d49f67e1e7393ac2966be99a9abb3aa413240901`
| `iomap.h` | `c9733696f7a797e67957914a59d3f36299770f6c5231d34f617381738e6619c7`
| `layout.h` | `447c371ae51a4dfc1a69ac733ccada353b5b89e3369ce4ccad8517e704763f4c`
| `lcnalloc.h` | `a5ed692bada562110ac4886d857f5f68d35d7c72fe9e5a8cfb32f6441ea30458`
| `logfile.h` | `bd8b6e360f466f2acaaea2bfc59ca5741dcd35698d676a22cc2e3fac9a950a6d`
| `malloc.h` | `80b8cd247851e0e66d1ed1334be9ecdb01e7855b17cbb7da67d4dc2c56d56a35`
| `mft.h` | `d5c82f41964ac635b92cbf53d6140481de63c5b67f599fb18819429b39aea837`
| `ntfs_codec.h` | `52b69e6676a12394583bd7e1079c73a0ac2f4e55040e4c3ccdc428024b80cfa9`
| `ntfs.h` | `9043a2386a881bb07656915cc87569cf8509db29e995dbd85ab7f85268f542a6`
| `object_id.h` | `51701cdbbe34b2f8debca747f40fec9b3c9f435305c4dad8b44930e40b6c43d0`
| `reparse.h` | `9527ef9ac5d4d60f94a42d6db21b60a605f968a75023093df6e75ce78ccf7f64`
| `runlist.h` | `55bef4765408703fa62cc63026e835ebba6ad7f604071f6fba44e1d896ad7a36`
| `stream.h` | `929949072ae3e4b1440945f314c7687e8b0fff41e74f6aa7057b237709206ad4`
| `sysctl.h` | `295a96c9bf8bf4917a8adc9b846a0b3986b51f3f6c154fc14ca12277df578744`
| `time.h` | `ff68228a1839f51581bde615f47cd12e268144eb5345b52986ada9f83b34f7e6`
| `volume.h` | `8692b3f5f634a10b3547269d80e7282d3942d6bd0a55360cd2f1a2fec00c393d`
| `lib/decompress_common.c` | `01f6b2f3b20c69fea541fe1e4798ee8ea17d02d63e8bac0c10adf5434977446d`
| `lib/decompress_common.h` | `152307fa3257ddcbd0255a96e71fa3431f9273059c1f38d6227b82ad4d0176f0`
| `lib/lib.h` | `83acad9ce4759fd545398c74471011dab34a4c9d9f0c90db8b460024fde03d5c`
| `lib/lzx_decompress.c` | `29ca62a92e7f64eb251b5aa777397fe1b13a1a7d6a6a7927997059e49fc88a31`
| `lib/xpress_decompress.c` | `118139a06a8dd17fa1be2090818e7a5c161875e367678e9bb99a049f1a74342d`
| `LICENSES/preferred/GPL-2.0` | `8780e78a1a737e127f25a65f6d95269bffd36158dc261114de7859b490bfc5aa`
| `LICENSES/preferred/MIT` | `323c587d0ccf10e376f8bf9a7f31fb4ca6078105194b42e0b1e0ee2bc9bde71f`
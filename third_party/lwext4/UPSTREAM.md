# lwext4

Grzegorz Kostka's lwext4, an ext2, ext3 and ext4 library for systems other than Linux. DOS64 reads ext2, ext3 and ext4
volumes with it, read-only: its superblock, block groups, inodes, extents and indirect blocks, block cache and journal
replay, under a reader of DOS64's own in `drivers/fs/ext4` that gives it a sector reader as its block device, keeps
every write it makes in memory, and adds what it lacks (M30).

| Item     | Value
|----------|-------
| Package  | lwext4 1.0.0 and 232 commits after it (`v1.0.0-232-gb2d8fe0`)
| Origin   | https://github.com/gkostka/lwext4.git, commit `b2d8fe025940cf4091fc40334aedd64d56034cdc` (2026-11-21)
| Upstream | https://github.com/gkostka/lwext4
| Authors  | Grzegorz Kostka, Kaho Ng; HelenOS's ext4 by Martin Sucha and Frantisek Princ; BSD's `queue.h` and `tree.h`
| License  | BSD-3-Clause, but `src/ext4_extent.c`, GPL-2.0-or-later, and `include/misc/tree.h`, BSD-2-Clause; each file
|          | says its own. `LICENSE` is the GPL-2.0 text that upstream ships for the files that say so
| Imported | 2026-12-24
| Changes  | None

Only the files DOS64 builds are imported, unmodified. Left out: `ext4.c`, the library's file API over a table of mount
points, as DOS64 calls the layer below it; `ext4_dir.c` and `ext4_dir_idx.c`, directories, which DOS64's reader walks
itself, as it must for directories whose entries are inline in their inode; `ext4_hash.c`, the hashes of indexed
directories, whose half MD4 carries RSA Data Security's MD4 notice, which asks that every material mentioning the
software name it, and so is not compatible with the GPL: DOS64's reader finds names by scanning a directory's blocks,
which an indexed directory's still are; `ext4_xattr.c` (GPL-2.0-or-later), extended attributes, as the reader reads
the one it needs, an inode's inline data, itself; `ext4_mkfs.c`, `ext4_mbr.c` and `ext4_partition.c`, which make file
systems and read partition tables; `ext4_debug.c`, built with its messages off; and the tools, tests, examples,
block devices, build files and CI. The configuration that `ext4_config.h` includes as `generated/ext4_config.h` is
DOS64's, in `drivers/fs/ext4`. `NOTICES.txt` is DOS64's too, not upstream's: the licence notices of the BSD files
built, gathered from their headers, and the extents' GPL notice, which `packages/DOS64.INI` installs with `LICENSE`
for EXT4.IFS.

| File | License | SHA-256
|------|---------|--------
| `LICENSE` | GPL-2.0 text | `969e219ae4d0e45a1fc0ca55ebc8f09eae67a2ccdddc1932e7a655dae4181a50`
| `src/ext4_balloc.c` | BSD-3-Clause | `d588d8222b3ef94203ad5654023a88fca12c94576ad08082195d27c02248d425`
| `src/ext4_bcache.c` | BSD-3-Clause | `98db84d8fd6523627883cd741cd3357a10f884583f106a3760a11ef6bcd740d7`
| `src/ext4_bitmap.c` | BSD-3-Clause | `a1c6bb16c834fecf998a5b565eb99b512acc2449e6a21c4561c33fa946696958`
| `src/ext4_blockdev.c` | BSD-3-Clause | `c5a40f480c44fce99ac1273633a6e5c1480b89e3f6abbd61a11d77aa12bf8fd8`
| `src/ext4_block_group.c` | BSD-3-Clause | `d650c32025c724c3130f080464de3c98ae5e7c574074df731773cf7a0310cf2b`
| `src/ext4_crc32.c` | BSD-3-Clause | `79fd372cc84b9dce6b6ca0631c4f2589cdecfcef142997ec003121e6b4f5ae2b`
| `src/ext4_extent.c` | GPL-2.0-or-later | `4f0a3ef0cbfce486629420d9795013b12d233efd11e7c2dd35b31d553e92feff`
| `src/ext4_fs.c` | BSD-3-Clause | `ac2208089af503c9ae661b81e7c018d411980af7c92aa1723616153231ca779d`
| `src/ext4_ialloc.c` | BSD-3-Clause | `576ac464aad1734ddeff105e77aab9841132343367db26ca07c201815661220d`
| `src/ext4_inode.c` | BSD-3-Clause | `ddd4217ae0ccefd9378a12d01c902c45908ec1d39b1662155b2115c56983d2f3`
| `src/ext4_journal.c` | BSD-3-Clause | `b627be30305201fff5cdd4cfd583fe809a7ab6656e84f5ca5f8d85c5f8d26fca`
| `src/ext4_super.c` | BSD-3-Clause | `e9e9a4188849a6464bd57a791a2708abe43f4c4a1d930c863319ecef83ebfc49`
| `src/ext4_trans.c` | BSD-3-Clause | `ed9078d54245ab9128510bdc69de58a4bc8cd665d8176adc5af79d39f3814728`
| `include/ext4_balloc.h` | BSD-3-Clause | `3503f0b9411df125ec800172d0d83aa9a88ac2443077d874cee288b43bca8076`
| `include/ext4_bcache.h` | BSD-3-Clause | `ace70ac745742c0489870352fadcd9e5632e21c08a6ed16ea02cc0bfb9d256c4`
| `include/ext4_bitmap.h` | BSD-3-Clause | `a8fdb10d0a13bd8351b3b2b43bf00c307d0834b809c0a6c9b9dc9745b4f181cd`
| `include/ext4_blockdev.h` | BSD-3-Clause | `4961bddffdc56dc7ee38f9c65ed15261399bb7b585a72d539828699d030c0d59`
| `include/ext4_block_group.h` | BSD-3-Clause | `9e225684211de9ff823feb828e5a7669927cd02144b6f35dc2defc16e2f2700f`
| `include/ext4_config.h` | BSD-3-Clause | `d83a3402345b8e29402715114ba3a01a94190f9d1405583b6036d8b73f1fb53f`
| `include/ext4_crc32.h` | BSD-3-Clause | `32f6789873f21a73b41a2fe535f43a6ade9ea9eea0270bc47500dd2968859b1a`
| `include/ext4_debug.h` | BSD-3-Clause | `ac0deb563f1d422c82dacd8bab249664b1c0f2906bd167639eec105e56b032c0`
| `include/ext4_errno.h` | BSD-3-Clause | `fc21822172744af4771838a597bd062c2dfda2ea632938c87c189a9781e05a32`
| `include/ext4_extent.h` | BSD-3-Clause | `a687e82d6c4e5d3ec37f2fcab496e4a12193526d1db59d95b7240b67a436a8dd`
| `include/ext4_fs.h` | BSD-3-Clause | `e48e80332155d4d7d36954154f92ba7fb665cb362cb5226939122cd20963358f`
| `include/ext4_ialloc.h` | BSD-3-Clause | `337c8409edbd350314017f9408cb08aebc716989980ede488d4ea7b06b48205f`
| `include/ext4_inode.h` | BSD-3-Clause | `e0d0b6f02b1cf2dceffa2095b646dd904e8d9d195eb3970ba1a0045320e751ca`
| `include/ext4_journal.h` | BSD-3-Clause | `57e6e207b57b0be1355b43957f00bd1ca7350e7ebec9789d3a81253edb1f0e03`
| `include/ext4_misc.h` | BSD-3-Clause | `3b61a9e3c038fa8e83b4aa243f4117eeff3d5d239a17dc5e69e6267c264c5e00`
| `include/ext4_super.h` | BSD-3-Clause | `5c6a8210616cd98bd625c2213df62de97ab430d3720b168a1287a6a9b77a931c`
| `include/ext4_trans.h` | BSD-3-Clause | `9475ddf9d86c18b5790a57e1e9bbd0d3c5e5e9166c727b8422d1f317d9a72c2d`
| `include/ext4_types.h` | BSD-3-Clause | `63c3184f14d4eb88e0f796cfa9d0248318f889b5374111b043c3cd631e47bee9`
| `include/misc/queue.h` | BSD-3-Clause | `cc8e16d9224059f90a21d099f583846e46ec8064768dfe0d6bf1816046bd6f89`
| `include/misc/tree.h` | BSD-2-Clause | `624a1078f719dacbc82f0271a2b3d0b571a947e3b75f9ad0eac15dd262fd36d4`
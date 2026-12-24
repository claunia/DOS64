# GRUB's btrfs reader

The btrfs driver of GNU GRUB, the boot loader, with the RAID 6 recovery it calls: it reads a btrfs volume's
superblock, its chunk tree and its trees of items, maps logical addresses to the stripes of one or several devices
(single, DUP, RAID 0, 1, 1C3, 1C4, 10, 5 and 6, rebuilding a missing stripe of RAID 5 and 6 from the parity), follows
paths through directories, symbolic links and subvolumes, and reads files, inline and in extents, plain or compressed
with zlib, LZO and Zstandard.

DOS64 builds its btrfs reader (`drivers/btrfs/`) from them, with a layer of its own in place of GRUB's disks, files,
memory and errors, its own zlib and Zstandard, and miniLZO (`third_party/minilzo`).

| Item         | Value
|--------------|-------
| Package      | GNU GRUB 2.14, tag `grub-2.14` (commit `d38d6a1a9b79427848976f53d474392cd29c2a71` of 2026-01-14)
| Origin       | https://git.savannah.gnu.org/git/grub.git
| Upstream     | https://www.gnu.org/software/grub/
| Authors      | The Free Software Foundation, to which GRUB's authors assign their copyright
| Licence      | GPL-3.0-or-later, by the notice at the top of each file (`COPYING`)
| Distribution | Linked into DOS64's btrfs driver
| Imported     | 2026-12-24

| File                               | SHA-256
|------------------------------------|---------
| `grub-core/fs/btrfs.c`             | `2d1ed4a6b233b6090e1c9433417c19bbcf1e3e46acb0e2e12bf1408afc75b2d2`
| `grub-core/disk/raid6_recover.c`   | `862dcdbe79510fe6916e5161e75a189fa285993b1c55082212d25f21ca50d513`
| `include/grub/btrfs.h`             | `a4794f667b861a35ff38803d888529539f1efa8ea129831957a0cc5b978f683c`
| `COPYING`                          | `8ceb4b9ee5adedde47b31e975c1d90c73ad27b6b165a1dcd80c7c545eb65b903`

The files are unmodified, in the directories they have in GRUB's tree. DOS64's changes are patches in
`drivers/btrfs/patches`, applied to a copy of them when building. GRUB's other headers are not imported: the reader
gives the files the declarations they need from headers of its own, in `drivers/btrfs/grub`.

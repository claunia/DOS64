# SCANDISK

DOS64's SCANDISK is written from scratch. FreeDOS has no SCANDISK of its own (its DOSFSCK, a port of Linux's
dosfsck, is a separate GPL-2 program for FAT only); DOS64's checks FAT and exFAT through lib/fs's `fs_check`, which
aims to be at least as thorough as `fsck.vfat` and `fsck.exfat`, and reaches the disk through the drive IOCTLs.

Its switches and the order of its areas follow MS-DOS 6.2's ScanDisk.
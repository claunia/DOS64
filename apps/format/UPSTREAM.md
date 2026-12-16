# FORMAT

DOS64's FORMAT is written from scratch, not ported from FreeDOS FORMAT. FreeDOS FORMAT is a 16-bit program that
formats through BIOS INT 13h and DOS IOCTLs and knows FAT12 to FAT32; DOS64's writes the filesystems with lib/fs's
formatters through the drive IOCTLs (D037) and adds exFAT, so little of the FreeDOS code would have remained (roadmap,
FreeDOS-based programs, step 4).

Its messages and switches follow MS-DOS 6 and 7's FORMAT (`/V`, `/Q`, `/U`, `/S`, `/B`, `/C`, `/AUTOTEST`), with
Windows' `/FS` and `/A` for choosing the filesystem and the cluster size. The switches that choose a floppy's format
(`/F`, `/T`, `/N`, `/1`, `/4`, `/8`) wait for low-level formatting, in M11.
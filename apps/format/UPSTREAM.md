# FORMAT

DOS64's FORMAT is written from scratch, not ported from FreeDOS FORMAT. FreeDOS FORMAT is a 16-bit program that
formats through BIOS INT 13h and DOS IOCTLs and knows FAT12 to FAT32; DOS64's writes the filesystems with lib/fs's
formatters through the drive IOCTLs (D037) and adds exFAT, so little of the FreeDOS code would have remained (roadmap,
FreeDOS-based programs, step 4).

Its messages and switches follow MS-DOS 6 and 7's FORMAT (`/V`, `/Q`, `/U`, `/S`, `/B`, `/C`, `/AUTOTEST`), with
Windows' `/FS` and `/A` for choosing the filesystem and the cluster size. Floppies are formatted track by track through
the floppy IOCTLs (D069), with the switches that choose their format (`/F`, `/T`, `/N`, `/1`, `/4`, `/8`), MS-DOS 6's
check of an existing format, which `/U` skips, and its marking of bad sectors. `/XDF` is DOS64's own: PC-DOS made XDF
diskettes only with XDFCOPY, from another one.
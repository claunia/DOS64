# CHKDSK

DOS64's CHKDSK is written from scratch, not ported from FreeDOS CHKDSK, which reads FAT volumes through DOS's absolute
disk calls; DOS64's reads them, and exFAT volumes too, through lib/fs's `fs_check` and the drive IOCTLs (roadmap,
FreeDOS-based programs, step 4). Its report follows MS-DOS's CHKDSK. It repairs nothing, and has no `/F`: SCANDISK
repairs (D038).
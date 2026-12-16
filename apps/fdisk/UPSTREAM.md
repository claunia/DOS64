# FDISK

DOS64's FDISK is written from scratch, not ported from FreeDOS FDISK. FreeDOS FDISK is a 16-bit program built on BIOS
INT 13h and knows only MBR tables; DOS64's reaches disks through its drive IOCTLs (D037) and handles GPT as well, so
little of the FreeDOS code would have remained (roadmap, FreeDOS-based programs, step 4).

Its menus and messages follow MS-DOS 6 and 7's FDISK, and its command-line switches FreeDOS FDISK's (`/PRI`, `/EXT`,
`/LOG`, `/DELETE`, `/ACTIVATE`, `/CLEAR`, `/INFO`, `/STATUS`, `/MBR`, `/SPEC`, `/REBOOT`), from their documentation and
behaviour. DOS64 adds `/ESP` and `/GPT`, the EFI System partition and GPT disks.
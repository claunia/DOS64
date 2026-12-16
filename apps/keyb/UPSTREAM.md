# KEYB

DOS64's KEYB is written from scratch. FreeDOS's KEYB 2.11 (Aitor Santamaría Merino, GPL-2.0) is a resident 16-bit
driver in Pascal and assembly that hooks the BIOS keyboard interrupt; DOS64's keyboard is in the kernel, so porting it
would cost more than writing the small loader KEYB is here (decision D047).

The keyboard layouts are FreeDOS's: KEYBOARD.SYS is generated from the KEYB layouts 3.1a package by Henrique Peron
(GPL-2.0-or-later), imported unmodified in `third_party/keyb_lay` (see its `UPSTREAM.md`).

KEYB takes the switches of MS-DOS 6.22, PC-DOS 7 and DR-DOS 7: `xx`, `,cp`, `,file`, `/ID:nnn`, `/E`, and DR-DOS's
`+` and `-` after the keyboard code. Its messages and exit codes are MS-DOS's.
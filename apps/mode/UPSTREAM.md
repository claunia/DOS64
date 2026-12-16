# MODE

DOS64's MODE is written from scratch, not ported from FreeDOS MODE, which does its work through the PC BIOS (INT 10h
video modes and fonts, INT 14h serial port setup, INT 16h typematic rate, INT 17h printers) and the BIOS data area,
and keeps a resident part for printer retries; DOS64 has none of these, and sets the console, the keyboard and the
ports through its own system calls (decision D046), so porting would cost more than rewriting (roadmap,
FreeDOS-based programs, step 4). Its syntax is the union of MS-DOS's, PC-DOS's and DR-DOS's, and its messages
follow MS-DOS's MODE.

`MODE CON CP` prepares, selects and shows the console's code pages through the national language support calls:
`PREPARE` hands the kernel the fonts of a CPI file (MS-DOS FONT and Windows NT FONT.NT formats, through lib/cpi; not
DR-DOS's compressed DRFONT), `SELECT` makes a code page active as `CHCP` does, without needing `NLSFUNC` (decision
D050), and `REFRESH` has nothing to restore, as the kernel keeps the font it draws with. The built-in font is the
hardware code page, 437. Printers have no code pages: `MODE LPTn CP` says the operation is not supported.

`MODE COMn` also takes Windows NT's `TO=`, `XON=`, `OCTS=`, `ODSR=`, `IDSR=`, `DTR=` and `RTS=` (not `RTS=TG`),
`TO=` being seconds or `OFF`, and DOS64's `BREAK[=ms]`, which sends a break; its status lists them as Windows NT's
MODE did (decision D068).

Not done yet: the screen shifting and test pattern of CGA (`,R`, `,L`, `,T`), which say that the function is not
supported.
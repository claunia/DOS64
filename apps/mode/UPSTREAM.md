# MODE

DOS64's MODE is written from scratch, not ported from FreeDOS MODE, which does its work through the PC BIOS (INT 10h
video modes and fonts, INT 14h serial port setup, INT 16h typematic rate, INT 17h printers) and the BIOS data area,
and keeps a resident part for printer retries; DOS64 has none of these, and sets the console, the keyboard and the
ports through its own system calls (decision D046), so porting would cost more than rewriting (roadmap,
FreeDOS-based programs, step 4). Its syntax is the union of MS-DOS's, PC-DOS's and DR-DOS's, and its messages
follow MS-DOS's MODE.

Not done yet: code page preparation and selection (`MODE CON CP ...`, `MODE LPTn CP ...`), which comes after the
country data and code page work, and the screen shifting and test pattern of CGA (`,R`, `,L`, `,T`), which say that
the function is not supported.
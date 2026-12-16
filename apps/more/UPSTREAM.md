# MORE

DOS64's MORE is written from scratch, not ported from FreeDOS MORE 4.3a (GPL-2.0-or-later, Jim Hall and Imre
Leber), which reads the screen's size and the keyboard through the BIOS, its files through its own long name calls,
and its messages from kitten catalogues (roadmap, FreeDOS-based programs, step 4). DOS64's takes the console's rows
and columns from the video calls, so it fills 25, 43 and 50-row screens, cuts long lines into rows knowing that the
console moves on as soon as a row is full (lib/text, tested on the host), and reads the keys from CON once its input,
which the shell's pipes give it as a temporary file, has been read to the end.

It shows MS-DOS MORE's `-- More --` and continues on any key, and adds Windows NT MORE's files, switches (`/E`,
`/C`, `/P`, `/S`, `/Tn`, `+n`) and prompt keys (Space, Enter, `P n`, `S n`, `F`, `=`, `?`, `Q`), as FreeDOS MORE
also takes files and `/Tn`. MS-DOS, PC-DOS and DR-DOS MORE have no switches of their own; DR-DOS's prompt,
`Strike a key when ready . . .`, is not used, as MS-DOS's is shown instead.
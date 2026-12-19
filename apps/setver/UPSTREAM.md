# SETVER

DOS64's SETVER is written from scratch: FreeDOS has no SETVER program. It keeps the table the VDM reads,
`\DOS64\VDM\SETVER.INI`, rather than a table inside SETVER.EXE, which MS-DOS loaded with `DEVICE=SETVER.EXE` (D194).

Its syntax, messages and exit codes follow MS-DOS 6's SETVER: `SETVER [drive:path] [filename n.nn | filename /DELETE
[/QUIET]]`, versions from 2.11 to 9.99, and exit codes 0, 1, 2, 4, 5, 8, 9, 10, 13 and 14.
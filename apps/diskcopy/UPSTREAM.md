# DISKCOPY and DISKCOMP

DOS64's DISKCOPY and DISKCOMP are written from scratch, not ported from FreeDOS DISKCOPY and DISKCOMP. Those are
16-bit programs built around BIOS INT 13h, DOS's absolute disk reads and writes, and buffering a diskette in XMS, EMS
or a temporary file to fit in conventional memory; DOS64 reads and writes diskettes through its drive and floppy IOCTLs
(D037, D069) and holds a whole diskette in memory, so little of the FreeDOS code would have remained (roadmap,
FreeDOS-based programs, step 4).

Their syntax, prompts and messages follow MS-DOS's DISKCOPY and DISKCOMP (`/1`, `/V`, `/M`; `/1`, `/8`), with DR-DOS's
`/A` alarm and its disk image files (D184). DR-DOS's `/M`, more copies of a source read once, is DISKCOPY's `/M`, as
MS-DOS's (copying in several passes with conventional memory only) does not apply to DOS64.
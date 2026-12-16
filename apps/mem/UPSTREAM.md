# MEM

DOS64's MEM is written from scratch, not ported from FreeDOS MEM 1.11 (GPL-2.0, https://github.com/FDOS/mem). FreeDOS
MEM walks DOS's memory control block chain and asks the XMS and EMS drivers, the BIOS and the HMA, all of it 16-bit
and real-mode code with nothing that applies to DOS64's flat 64-bit memory, so porting it would cost more than
rewriting it (roadmap, FreeDOS-based programs, step 4). DOS64's MEM asks the kernel through the system information
syscalls (decision D045). Its switches and the look of its reports follow MS-DOS 6's MEM.

DR DOS's own switches are taken from the DR DOS 6.0 User Guide (second edition, August 1991, chapter 10, pages 258
and 259), which gives `MEM [/? | /H] [/B] [/D] [/S] [/P] [/M] [/A]`; the DR DOS 6.0 Optimization and Configuration
Tips (September 1991) also name a `/U` for upper memory, which the User Guide does not list. DOS64 follows them where
they do not clash with MS-DOS's switches, which keep their meaning:

- `/H` is `/?`, and `/P` pauses after each screen, as MS-DOS's `/PAGE` does.
- `/B` showed the memory of the parts of the system, the drivers and the BIOS, and the chain of memory control
  blocks; DOS64's lists the kernel, the drivers, every block of program memory and the areas the firmware keeps.
- `/S` showed the disk buffer chain; DOS64's shows the disk buffers (`BUFFERS=`), what each disk has in them and how
  many wait to be written (`DOS64_SYS_BUFFER_INFO` and `DOS64_SYS_BUFFER_DISK`).
- `/M` drew where RAM, ROM and expanded memory were in the first megabyte; DOS64's, when no module name follows it
  (MS-DOS's `/MODULE` needs one), draws the physical memory up to the end of RAM: free, used, the kernel, the
  firmware's, ACPI tables and reserved or device memory.
- `/A` showed all of the above; DOS64's is `/DEBUG` with `/S` and `/M`.
- `/D` listed the device drivers and where they were; MS-DOS's `/DEBUG`, which DOS64 keeps, lists them too.
- `/U` showed upper memory, which DOS64 does not have; it is not taken.

Novell DOS 7's and OpenDOS 7.01's switches come from what was found about them, as DOSBook's Command Reference, where
their manuals send MEM, was not found as text (it ships packed, as `DOSBOOK.EX_`):

- Matthias Paul's NWDOSTIP.TXT (MPDOSTIP collection, 1991-1997, read in Thomas Antoni's HTML conversion at
  http://www.antonis.de/dos/dos-tuts/mpdostip/html/nwdostip.htm), chapter II.4 on MEM.EXE: Novell DOS 7's MEM takes
  `/HELP` (`/H`, `/?`), `/DEBUG` (`/D`), `/CLASSIFY` (`/C`) and `/PROGRAM`, which cannot be shortened to `/P`, the
  pause; `/A` shows all of the information and `/F` the use of the high memory area; it has neither MS-DOS's `/FREE`
  nor `/MODULE`. Chapter IV.3 gives `MEM /I` as the way to see the devices by their names, which need not be those of
  their drivers' files. His MEM.BAT (1996-1997, same collection), a wrapper for the MEM.EXE of Novell DOS 7 and
  OpenDOS 7.01, runs `MEM /A` and `MEM /U` and reads the upper memory sections of `/U`.
- Novell's Technical Information Documents for Novell DOS 7 (the N7TIPS and ND7TID collections of 1994 and 1995):
  TID014912 uses `MEM /U`, `MEM /B` and `MEM /AP`, TID014917 `MEM /A /U`, TID021699 shows the summary box of a plain
  `MEM`.
- DR-DOS 7.03's WHATSNEW.TXT lists only "minor changes" to MEM.EXE since DR-DOS 7.02, and the README files of OpenDOS
  7.01 and DR-DOS 7.02 do not mention MEM, so DOS64 takes Novell DOS 7's switches as those of the whole 7.x line.
- The source code Caldera released for OpenDOS 7.01 (`dossrc.zip`, April 1997: IBMBIO, IBMDOS and COMMAND) has no
  MEM; it was looked at only for that, as a reference, and nothing of it is used.

What DOS64 takes, again without changing MS-DOS's or DR DOS 6's switches:

- `/HELP` is `/?`; `/CLASSIFY`, `/DEBUG` and `/PROGRAM` were MS-DOS's already, and `/P` stays the pause.
- `/I` lists the devices by name: each character or disk device, and the kernel or driver that added it.
- `/F`, the high memory area, is not taken: DOS64 has no high memory area, and `/F` stays MS-DOS's `/FREE`.
- `/U`, upper memory, is still not taken: DOS64 has no upper memory.
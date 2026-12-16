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

The switches of Novell DOS 7, OpenDOS 7.01 and DR-DOS 7.02 and 7.03 could not be checked: their manuals describe MEM
in DOSBook's Command Reference, which was not found as text (see the roadmap).
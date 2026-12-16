# MEM

DOS64's MEM is written from scratch, not ported from FreeDOS MEM 1.11 (GPL-2.0, https://github.com/FDOS/mem). FreeDOS
MEM walks DOS's memory control block chain and asks the XMS and EMS drivers, the BIOS and the HMA, all of it 16-bit
and real-mode code with nothing that applies to DOS64's flat 64-bit memory, so porting it would cost more than
rewriting it (roadmap, FreeDOS-based programs, step 4). DOS64's MEM asks the kernel through the system information
syscalls (decision D045). Its switches and the look of its reports follow MS-DOS 6's MEM.
# SYS

DOS64's SYS is written from scratch, not ported from FreeDOS SYS. FreeDOS SYS writes BIOS boot sectors for the FreeDOS
kernel; DOS64 starts through UEFI and needs none, so SYS only copies the loader, the kernel and the shell, and puts
the loader on the EFI System partition when the volume is exFAT (roadmap, FreeDOS-based programs, step 4).

Its syntax follows MS-DOS's SYS: `SYS [drive1:][path] drive2:`. DOS64 adds `/DEFAULT`, `/NOBOOT`, `/LIST` and
`/DEFAULT:nnnn` for the UEFI boot entries.
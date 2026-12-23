# M19: speed

Large reads and writes go at the disk's speed (D248). Two scripts start QEMU themselves, with KVM, run DOS64 from an
`AUTOEXEC.BAT` that writes its results to COM1 and switches off, and need no LEMU tool; `QEMU` and `ACCEL="-accel
tcg"` run them in LEMU's QEMU, whose VM is `dos64-m19`. Each deletes its disks in `build/<preset>/lemu` once it has
passed, and keeps `m19-serial.log`; after a failure, the disks stay, to be examined.

1. **Speeds.** `tests/lemu/m19-speed/bench.sh` boots a FAT disk of `make-disk.sh` with a sparse disk on each of AHCI,
   NVMe, xHCI, EHCI, OHCI and UHCI, and prints the time `COPY C:\BIG.BIN NUL` takes for a file of 64 MB, the times of
   two `CLANG --version`, and the lines of SYSINFO's disk benchmark, a disk after the other in that order after the boot
   disk. The host gives a sparse file at gigabytes a second, so the figures are DOS64's path, not a disk's. Expected, in
   the debug build with KVM, as on 2026-12-20: the copy in under 0.2 s; clang in under 0.5 s; sequential reads above 800
   MB/s on AHCI, NVMe and xHCI, about 80 MB/s on EHCI, 6.6 MB/s on OHCI and 1.2 MB/s, full speed's own, on UHCI; reads
   from the cache above 1500 MB/s; no "timed out" in `build/<preset>/lemu/m19-serial.log`.
2. **Files stay whole.** `tests/lemu/m19-speed/integrity.sh <controller> <fat32|exfat> <megabytes>` copies a random
   file to a disk on that controller, on it again and back, and prints `PASS` when FC in DOS64 and `cmp` on the host
   find it the same and `fsck.fat` or `fsck.exfat` finds the disk clean. Run it for `ahci`, `nvme`, `xhci` and `ehci`
   with 48 MB and both file systems, and for `ohci` and `uhci` with 2 MB, which take some minutes at 1 MB/s.
3. **Other ways to start.** The `usb-boot`, `nvme` and `cdrom` variants of `tests/lemu/vms/run-vm.sh` reach `DOS64:
   shell ready`: a start from a USB 3 disk, from NVMe and from a CD on AHCI, whose commands stay at 64 KiB.

On real hardware, `SYSINFO`'s disk benchmark should give what the disks give: see the results in
[docs/TESTING.md](../../../docs/TESTING.md).
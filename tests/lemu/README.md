# LEMU runtime tests

Runtime tests boot DOS64 in a QEMU q35 virtual machine with OVMF and drive it through the LEMU MCP server. LEMU is a
QEMU fork: every VM started with its `qemu-system-x86_64` registers itself with the MCP server, which the agent then
uses to read the serial port and the screen, type, and debug.

## Setup

1. Build LEMU with the `x86_64-softmmu` target. Its other targets are not needed:

   ```sh
   cd <lemu>
   mkdir build-x86_64 && cd build-x86_64
   ../configure --target-list=x86_64-softmmu --without-default-features --enable-system --enable-tcg \
       --enable-hmp --enable-sdl --enable-pixman --enable-slirp --enable-fdt=internal --disable-docs --disable-werror
   ninja qemu-system-x86_64
   ```

2. Point the launcher at it:

   ```sh
   export LEMU_QEMU=<lemu>/build-x86_64/qemu-system-x86_64
   ```

3. Build the images:

   ```sh
   cmake --preset uefi-debug && cmake --build --preset uefi-debug
   ```

## Starting a VM

[vms/run-vm.sh](vms/run-vm.sh) starts one of the test VMs. Run it in the background, so the shell stays free:

```sh
tests/lemu/vms/run-vm.sh disk -S &
```

| Variant  | Boot device
|----------|-------------
| `disk`   | `dos64-usb.img`, the USB image, on an AHCI hard disk, or the disk `DISK_IMAGE` names
| `cdrom`  | `dos64-dvd.iso`, the DVD image, on an AHCI CD-ROM drive
| `storage` | The disk plus the M4 test disks and `dos64-dvd.iso`, all on one AHCI controller
| `usb-boot` | The disk on a USB flash drive, with no AHCI disk and no PS/2
| `install-usb` | The disk on a USB flash drive, with a blank 2 GiB disk, `install.img`, on AHCI, for SETUP
| `install-dvd` | `dos64-dvd.iso` on an AHCI CD-ROM drive, with the same blank disk
| `installed` | `install.img`, once SETUP has installed DOS64 on it
| `m5-*`   | The M5 filesystem images: `m5-fat16`, `m5-fat32`, `m5-exfat`, `m5-cdrom`
| `blank`  | The disk plus a blank 1 GiB disk, `blank.img`, kept until deleted
| `shell`  | `shell.img`, a disk of `make-disk.sh` that runs the shell test suite and powers off

The USB and DVD images start with their start-up menu, which chooses `Start live demonstration` after ten seconds; the
log says `the [MENU] menu shows 2 items, choosing LIVE in 10 s` when it shows, and Enter (LEMU's `key`) chooses at
once. A test that puts files on the disk from the host, with mtools, which reads FAT and not the USB image's exFAT,
starts from a FAT disk that [vms/make-disk.sh](vms/make-disk.sh) makes from the build's packages, every one installed,
without the menu, and gives it to the VM with `DISK_IMAGE`:

```sh
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/test.img
mcopy -o -i build/uefi-debug/lemu/test.img@@1M CONFIG.SYS ::/CONFIG.SYS
DISK_IMAGE=build/uefi-debug/lemu/test.img tests/lemu/vms/run-vm.sh disk -S &
```

Each VM is named `dos64-<variant>`. Extra arguments go to QEMU: `-S` starts the VM paused, so that nothing is missed
before the agent attaches. `DISPLAY_UI=sdl` opens a window.

## Driving a VM

1. `vm-wait` with the VM name until it is up.
2. `vm-power resume` if it was started with `-S`.
3. `serial-expect` for the markers the scenario lists. Every line DOS64 logs starts with a subsystem tag such as
   `[boot]`.
4. `screenshot` to look at the screen, and the debug monitor's `screen` command (sent with `serial-write`) to read
   the console as text; see [docs/TESTING.md](../../docs/TESTING.md).
5. `vm-power quit` when done.
6. Once the scenario has passed, its last step deletes the disks it made (see below).

Never use sleeps or scripts to wait: `serial-expect`, `wait-screen` and `vm-wait` do it.

## Cleaning up

What the VMs and the scenarios write goes in `build/<preset>/lemu`: each variant's logs and copy of the UEFI variables,
the disks `run-vm.sh` makes for its variants (`blank.img`, `usb-stick.img`, `nvme-ns1.img` and the others), the disks
a scenario's scripts make (`m4-mbr.img`, `m5-fat16.img`, `shell.img` and the others), and the disks its steps make by
hand, with `make-disk.sh`, `mkfs.fat` or as a copy of an image: a step that names such a disk without a folder, such as
`disk.img`, makes it there. Nothing would delete them, and they would pile up by gigabytes; [vms/clean.sh](vms/clean.sh)
does:

- Once a scenario has passed, its last step deletes the disks it made with `clean.sh` and their names, as its
  `README.md` says. The scripts that run a scenario by themselves (`shell/check.sh`, `m19-speed`, `m26-suite/check.sh`,
  `m27-usb`, `m29-debug`, `m29-source`, `m29-inspect`, `m29-view`, `m29-exit`) do it when every check passes. The
  logs stay, to be read: QEMU writes each anew on the next run, so they do not grow.
- After a failure nothing is deleted, so that the disks can be examined.
- `clean.sh --all` empties the folder: every disk, log and copy of the UEFI variables, of every scenario.

`clean.sh` never deletes a file that a running VM holds open: it names it and returns 1.

```sh
tests/lemu/vms/clean.sh m4-boot.img m4-mbr.img m4-gpt.img
tests/lemu/vms/clean.sh --all
```

## Scenarios

Each milestone has a folder with a `README.md` giving its steps and expected results:

| Folder                     | Milestone
|----------------------------|-----------
| [m0-hello](m0-hello/)      | M0: the UEFI test application boots from every variant
| [m1-boot](m1-boot/)        | M1: the loader starts the kernel
| [m2-kernel](m2-kernel/)    | M2: kernel core, debug monitor, panic, restart and power off
| [m3-console](m3-console/)  | M3: text screen, keyboard, CON line editing, screen dump
| [m4-storage](m4-storage/)  | M4: AHCI disks and CD-ROM, MBR and GPT, drive letters, media change
| [m5-filesystems](m5-filesystems/) | M5: booting from FAT12, FAT16, FAT32, exFAT and ISO9660, long file names
| [m6-programs](m6-programs/) | M6: native programs, system calls, EXEC, TSR hooks, critical errors, video
| [m7-sdk](m7-sdk/)           | M7: programs built with the SDK: C, C++ with exceptions, DLLs, POSIX
| [m8-config](m8-config/)     | M8: CONFIG.SYS: settings, drivers, menus, F5 and F8, DR-DOS commands
| [shell](shell/)             | M9: COMMAND.COM: every internal command, against an expected transcript
| [m10-utilities](m10-utilities/) | M10: the essential utilities and the drive IOCTLs they use
| [m11-hardware](m11-hardware/) | M11: USB, and the other drivers of more hardware
| [m30-cdfs](m30-cdfs/)       | M30: High Sierra and CD-i discs read beside ISO 9660
| [m30-dbcs](m30-dbcs/)       | M30: double-byte short names read and made by FAT.IFS with the kernel's pairs
| [m30-udf](m30-udf/)         | M30: UDF.IFS reading UDF CDs, a hard disk and a bridge disc
| [m30-ext4](m30-ext4/)       | M30: EXT4.IFS reading ext2, ext3 and ext4 disks Linux made, a dirty one among them
| [m30-ntfs](m30-ntfs/)       | M30: NTFS.IFS reading NTFS partitions, compressed and compact files among them
| [m30-btrfs](m30-btrfs/)     | M30: BTRFS.IFS reading btrfs disks mkfs.btrfs made, subvolumes and a RAID 0 volume
| [m30-smb](m30-smb/)         | M30: SMB.IFS, the SMB client as a file system driver: drives, UNC names, printers
| [m31-nfs](m31-nfs/)         | M31: NFS.IFS on exports of the host by nfs-ganesha and unfs3, run without root
| [m31-resvport](m31-resvport/) | M31: TCP connections from reserved ports, for NFS servers, seen in a capture
| [m32-nicirq](m32-nicirq/)   | M32: the PCI network cards without MSI on their INTx line: DHCP, PING, WGET, idle
| [m33-samples](m33-samples/) | M33: the SDK's samples built with MAKE and NINJA in `\DEV\SAMPLES` and run
| [m33-chrioctl](m33-chrioctl/) | M33: character devices' IOCTL, open and close functions, and a driver built before
| [m33-refresh](m33-refresh/) | M33: the display's refresh rate, and WAIT_RETRACE timed against it on three adapters
| [pmset](pmset/)             | PMSET: the disks on standby, the monitor blank, switching off after minutes unused
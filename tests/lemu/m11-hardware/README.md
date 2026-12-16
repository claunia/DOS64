# M11: more hardware

Checks the drivers of M11. Each driver adds its steps here.

## Setup

Build the uefi-debug preset. The steps say which variant of `tests/lemu/vms/run-vm.sh` to start.

## USB

1. **xHCI, enumeration and hubs.** Start the `usb` variant: it has no PS/2 controller, an xHCI controller with a USB
   keyboard on a root port, and a full speed hub with another keyboard on its first port. The kernel log shows the
   controller (`xHCI 1.00, 64 slots, 8 ports`), the keyboard on root port 5 (high speed), the hub on root port 6 with
   8 ports, and the keyboard behind it as `xhci0:6.1` (full speed).
2. **Hot-plugging.** In the QEMU monitor (LEMU's `hmp`), `device_add usb-kbd,bus=xhci.0,port=2.3,id=k2` adds a
   keyboard behind the hub: the log shows `xhci0:6.3`. `device_del k2` logs `xhci0:6.3 disconnected`; `device_del hub`
   logs the hub's and its keyboard's disconnections; `device_add usb-kbd,bus=xhci.0,port=3` gives a root port device
   again. The system goes on as before.
3. **HID keyboard.** In the `usb` variant both keyboards are driven: the log shows `xhci0:5: keyboard` and
   `xhci0:6.1: keyboard`, and typing `echo hello usb` on either runs the command, with no PS/2 controller in the
   machine. Holding a key repeats it at the typematic rate, and Caps Lock and Num Lock light the LEDs of every keyboard
   (`info usb` does not show LEDs; typing after Caps Lock gives capitals). A keyboard added behind the hub with
   `device_add` types at once.

4. **Mass storage.** The `usb` variant's flash drive is `usb0` in the log, `QEMU QEMU HARDDISK, disk, 64 MiB in 512
   byte sectors`, with its partition `usb0p1` as `D:`. `TYPE D:\HELLO.TXT` prints `Hello from the USB stick`;
   `COPY C:\DOS64.SYS D:\` and `FC /B C:\DOS64.SYS D:\DOS64.SYS` find no differences.
5. **Drives that come and go.** `device_del stick` logs `D: usb0p1 is gone` once the next command starts, and `DIR D:`
   finds no drive D:; if D: was the current drive, C: becomes it. A drive added later
   (`drive_add 0 if=none,id=s2,format=raw,file=...` then `device_add usb-storage,bus=xhci.0,drive=s2,id=s2`) gets
   the first free letter, its files intact. A disk without a partition table (made by `mkfs.fat` on the whole image)
   gets one letter for the whole disk.
6. **Booting from USB.** The `usb-boot` variant starts DOS64 from a USB flash drive with no AHCI disk: the log shows
   `C: usb0p1, fixed, 55 MiB, boot drive`, and the prompt comes up.

## NVMe

Start the VM with `tests/lemu/vms/run-vm.sh nvme`: it boots `dos64.img` from an NVMe drive, with no AHCI disk, and
adds a second NVMe controller of two namespaces, one of 256 MiB in 512-byte sectors and one of 64 MiB in 4 KiB
sectors, each with an unformatted FAT partition (delete `build/uefi-debug/lemu/nvme-ns*.img` for fresh ones).

1. **Boot from NVMe.** COM1 shows `[nvme] nvme0: controller ..., MSI-X, 256 KiB a transfer`, `nvme0n1`, `nvme1n1`
   and `nvme1n2` with their sizes, and `[drives] C: nvme0n1p1, fixed, 55 MiB, boot drive`, `D: nvme1n1p1` and
   `E: nvme1n2p1`. The prompt comes up on C:.
2. **Format.** `FORMAT D: /V:NVME1` and `Y` format 255 MiB as FAT32; `FORMAT E: /V:NVME2` formats 63 MiB as FAT16
   with 4,096-byte allocation units.
3. **Large transfers.** `COPY /B C:\DOS64\*.* D:\BIG.BIN` appends 50 files into one of about 16 MB; `COPY D:\BIG.BIN
   E:\` copies it to the other namespace, and `FC /B D:\BIG.BIN E:\BIG.BIN` finds no differences. `DIR E:` lists it.
4. **Checks.** `CHKDSK D:` reports 514,048 allocation units of 512 bytes, its FAT read in parts of 1 MiB; `CHKDSK
   E:` and `CHKDSK C:` report their volumes. `SCANDISK D:` with its surface scan finds no problems.
5. **Disks.** `FDISK /STATUS` lists three fixed disks: C: with the EFI System partition, D: and E:.
6. **Power off.** `REBOOT /P` writes the buffers, tells the controllers to shut down and switches off; on the host,
   `mdir -i build/uefi-debug/lemu/nvme-ns1.img@@1M` lists `BIG.BIN`.
7. **Shell suite.** `tests/lemu/shell/make-image.sh`, then `tests/lemu/vms/run-vm.sh nvme-shell`: the M9 suite runs
   from NVMe and powers off, and `tests/lemu/shell/check.sh build/uefi-debug/lemu/nvme-shell-com2.log` prints
   `PASS shell`.

## OHCI

1. **OHCI, enumeration and hubs.** Start the `ohci` variant: no PS/2 controller, an OHCI controller with a USB
   keyboard (`k1`) on root port 1, and a full speed hub on root port 2 with another keyboard on its first port. The
   kernel log shows the controller (`OHCI 1.0, 3 ports, polled`), `ohci0:1` (full speed keyboard), the hub `ohci0:2`
   with 8 ports, and `ohci0:2.1`, a keyboard.
2. **Typing.** Typing `echo hello ohci` runs the command. Caps Lock gives capitals and turns off again. After
   `device_del k1` in the QEMU monitor, typing goes on through the keyboard behind the hub.
3. **Hot-plugging.** `device_add usb-kbd,bus=ohci.0,port=2.3,id=k2` logs `ohci0:2.3: keyboard`; `device_del k2` logs
   `ohci0:2.3 disconnected`; `device_del hub` logs `ohci0:2 disconnected`; `device_add usb-kbd,bus=ohci.0,port=3,id=k3`
   gives `ohci0:3: keyboard`, which types; `device_del k3` logs `ohci0:3 disconnected`. A device that has no driver,
   such as `device_add usb-tablet,bus=ohci.0,port=2,id=t` or a `usb-storage` drive, enumerates and logs `has no
   driver` (until the mouse and mass storage drivers come). The system goes on as before.
4. **With xHCI.** Started with both a `qemu-xhci` and a `pci-ohci` controller (add them to the `disk` variant), each
   enumerates its own devices, named `xhci0:` and `ohci0:`.
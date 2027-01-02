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
6. **Removing a drive safely.** With the flash drive as `D:`, `EJECT` lists `usb0` with `D:`, and `EJECT C:` answers
   that C: is on the disk DOS64 started from. `ECHO safe > D:\SAVED.TXT`, then `EJECT D:` answers `D: has been
   removed: the disk can now be unplugged.` and the log shows `D: usb0p1 is gone` and `usb0: safe to remove`. `DIR
   D:` finds no drive, and `mtype -i build/uefi-debug/lemu/usb-stick.img@@1M ::/SAVED.TXT` on the host shows `safe`
   while the VM still runs. `device_del stick`, then `drive_add` and `device_add` as in step 5, bring it back as
   `usb1` with `D:`, and `TYPE D:\SAVED.TXT` prints `safe`.
7. **Booting from USB.** The `usb-boot` variant starts DOS64 from a USB flash drive with no AHCI disk: the log shows
   `C: usb0p1, fixed, 55 MiB, boot drive`, and the prompt comes up.
8. **Mouse and tablet.** The `usb` variant's hub also has a mouse and a tablet: the log shows `USB mouse xhci0:6.2: 5
   buttons and a wheel` and `USB tablet xhci0:6.4: ...`. In `C:\TESTS\MOUSETST` (`kind 6`, `2 mice`), QMP's
   `input-send-event` with absolute axes x and y of 16384 (or LEMU's pointer tools, which use the tablet) puts the
   cursor at the middle of the screen, X 312 Y 96; after `mouse_set` to the mouse, `mouse_move 20 10` moves it right
   and down, `mouse_button 2` counts a right click, and `mouse_move 0 0 2` turns the wheel the way the PS/2 mouse
   does for the same command.
9. **USB floppy drives.** QEMU has no UFI device, so the floppy path runs on its `usb-storage` only with a local
   change that makes the storage driver take it for one (`s->ufi` set for QEMU's vendor 46f4), on a 1.44 MB image
   (`mkfs.fat -C fd.img 1440`): the log says `usb0: ... floppy drive, removable`, A: and B: are the drive, and `DIR
   A:` reads it. `FORMAT A: /U /V:UFI` says `Formatting 1.44M` and formats it a track at a time (FORMAT UNIT and
   VERIFY; QEMU does not know READ FORMAT CAPACITIES, so the media's capacity is the format), and `fsck.fat` finds the
   image clean afterwards. Plugged in after start-up, the drive takes A:. The Control/Bulk/Interrupt transport needs a
   real USB floppy drive: most of them use it.

## NVMe

Start the VM with `tests/lemu/vms/run-vm.sh nvme`: it boots `dos64-usb.img` from an NVMe drive, with no AHCI disk, and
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

## ACPI floppy controller detection

Boot the `q35` machine three times and read the kernel log on COM1 (`[acpi]` lines).

1. **No controller.** Without floppy devices the log shows `AML namespace: DSDT revision 1, 0 SSDTs, ... objects`,
   `0 _INI methods run` and `no floppy disk controller (PNP0700)`, with no `AML error` line, and the shell starts.
2. **One drive.** With `-drive if=none,id=f0,format=raw,file=fd.img -device isa-fdc -device floppy,drive=f0,unit=0`
   and a 1.44 MB image, the log shows `floppy disk controller \_SB_.PCI0.SF8_.FDC0 at 3f0h, IRQ 6, DMA 2` and
   `floppy drive A: present, type 4 (1.44 MiB), 83 cylinders, 2 heads, 24 sectors` (QEMU's `_FDI` gives the largest
   geometry the drive type takes).
3. **Two drives.** Adding `-device floppy,drive=f1,unit=1,drive-type=120` with a 1.2 MB image adds
   `floppy drive B: present, type 2 (1.2 MiB), 83 cylinders, 2 heads, 20 sectors`.
4. **Power off.** `REBOOT /P` logs `switching off` and QEMU exits. With UEFI's `ResetSystem` left out of
   `power_off()`, it logs `entering S5 through ACPI` and QEMU exits all the same.

## Mouse

The PS/2 mouse is always there on the q35 machine; LEMU's `mouse-move`, `mouse-button` and `mouse-wheel` (or QEMU's
monitor commands `mouse_move dx dy [dz]` and `mouse_button`) drive it. The kernel log says `[mouse] PS/2 mouse with
five buttons: 5 buttons and a wheel`. Movement faster than 64 mickeys a second counts twice, as on Microsoft's driver:
to land on a given cell, move to the top left corner first and then in steps of at most 60 mickeys a second apart
(8 mickeys a cell across, 16 down).

1. **The cursor at the prompt.** `C:\TESTS\MOUSETST` prints `Mouse: 5 buttons, kind 4, IRQ 12, wheel 1, 1 mice,
   screen 640x200` and shows the cursor, a cell with its colours inverted, in the middle of the screen. Moving the
   mouse moves it a cell at a time, the text under it coming back as it leaves; the last row shows `X=`, `Y=` in
   multiples of 8, the buttons, the wheel's steps (positive towards the user), the left button's presses and releases
   and the event handler's calls with the conditions it saw (`87` after moving, clicking and turning the wheel). A key
   ends it and the cursor goes.
2. **The graphics cursor.** `C:\TESTS\MOUSETST /G` switches to 640x480 in 16 colours with colour bars: the cursor is a
   white arrow with a black edge, drawn over the bars without changing them, and `X=` and `Y=` count pixels.
3. **EDIT.** `EDIT` with a file of a hundred lines. A click in the text puts the cursor there (the status line shows
   its line and column); a drag, or Shift and a click, selects. The wheel scrolls the window three lines a step,
   the cursor staying where it was. Holding the button on the scroll bar's down arrow scrolls on until it is let go;
   dragging the thumb to the bottom shows the end. Pressing File and dragging to Exit, letting go there, ends EDIT; a
   click on File leaves the menu open for a click on an item. In File > Open, a double click on a directory goes into
   it, and the wheel scrolls the file list, which has a scroll bar when it is longer than its box.
4. **ScanDisk.** `SCANDISK C:`: a click on Yes starts the surface scan, View Log shows the log, which the wheel
   scrolls, and OK and Exit end it. With `NumPasses=400` in `C:\DOS64\SCANDISK.INI`, `SCANDISK C: /SURFACE` is slow
   enough to click More Info, OK and Exit while it scans. With `Mouse=Off` there, ScanDisk shows no cursor and ignores
   the mouse.

## Floppy disk controller and FORMAT of floppies

Add an ISA floppy controller and drives to the VM, with images made by `mkfs.fat -C` and files copied by mtools:
`-device isa-fdc,id=fdc -drive if=none,id=fl0,format=raw,file=a.img` and
`-device floppy,bus=fdc.0,unit=0,drive=fl0,drive-type=144`, and `unit=1` for B:. QEMU's drive types are `144`, `288`
and `120`; the change and eject steps use the monitor's `change fl0 <image> raw [read-only]` and `eject -f fl0`.

1. **Detection.** The serial log shows `[fdc] controller at 3F0h, 82077AA, drive types 40 in CMOS`, one
   `[fdc] fd0: drive 0, 3.5" 1.44M` line for each drive, and `A: fd0, floppy`; when a disk is first used,
   `[fdc] fd0: 1440K disk`.
2. **Every format.** `DIR`, `TYPE` and `COPY` to and from A: and B: work with 720K and 1.44M disks in 1.44M drives, a
   1.68M DMF disk (`mkfs.fat -C -g 2/21 -f 2 -r 16 -s 4 dmf.img 1680`) in a 1.44M drive, 2.88M in a 2.88M drive, and
   1.2M, 360K and 160K disks in 1.2M drives; the log names each disk's size, and `fsck.fat -n` finds the images
   clean after the VM is closed.
3. **Disk change.** With A: listed, `eject -f fl0` and `DIR A:` give `Not ready reading drive A` and
   `Abort, Retry, Ignore, Fail?`; `change fl0 b.img raw` to a disk of another size and `R` list the new disk.
4. **Write protection.** On a.img with a directory made by `mmd -i a.img ::/SUB`, after `CD A:\SUB` and `DIR A:`,
   `change fl0 a.img raw read-only`: `COPY C:\AUTOEXEC.BAT A:` gives `Write protect error writing drive A`;
   `change fl0 a.img raw read-write` (without `read-write`, QEMU keeps the image read-only, and `R` gives the error
   again) and `R` copies the file to `A:\SUB`, which stays A:'s current directory. Doing it again with `CONFIG.SYS`
   copies that file too.
5. **One drive for A: and B:.** With one drive, the log lists `B: fd0, floppy` as well. `DIR A:` then `DIR B:` asks
   `Insert diskette for drive B: and press any key when ready`; copying a 300 KB file from A: to B:, swapping the
   images at each prompt, gives a file `cmp` finds identical.
6. **FORMAT /F.** In a 1.44M drive holding a 720K image, `FORMAT A: /F:720 /U` asks for the diskette, shows
   `Formatting 720K` and the percentage, `Format complete.`, asks for the label, gives the summary
   (730,112 bytes total) and asks `Format another (Y/N)?`; `CHKDSK A:` shows the label and 713 free allocation units.
7. **Safe and quick formats.** `FORMAT A: /AUTOTEST` on a 1.44M disk shows `Checking existing disk format.` and
   `Verifying 1.44M`; `/Q` shows `QuickFormatting 1.44M`; `/U` shows `Formatting 1.44M`.
8. **Other sizes.** `FORMAT A: /U /AUTOTEST` formats a 2.88M disk in a 2.88M drive, and `FORMAT B: /4 /U /AUTOTEST`
   a 360K disk in a 1.2M drive (QEMU's 1.2M drive does not double-step: the log says so once); both pass
   `fsck.fat`.
9. **Switches.** `FORMAT A: /T:80 /N:9 /F:720` gives `Parameters not compatible`, `FORMAT A: /F:2.88` in a 1.44M
   drive and `FORMAT A: /4` give `Parameters not supported by drive`, `FORMAT A: /F:999` gives
   `Invalid media size - 999`, and `FORMAT C: /F:720` `Parameters not supported by drive`, all before asking for
   a diskette.
10. **FORMAT /XDF.** With a 1.44M drive as A:, `FORMAT /?` lists `/XDF[:size]`; `FORMAT A: /XDF /Q` gives `Parameters
    not compatible`, `FORMAT A: /XDF:9` `Invalid media size - 9`, `FORMAT A: /XDF:1.52` and `FORMAT A: /XDF:3.68`
    `Parameters not supported by drive`, and `FORMAT C: /XDF` `XDF diskettes are formatted only in the floppy
    controller's drives.` `FORMAT A: /XDF /V:TEST /AUTOTEST` says `Formatting XDF 1.86M 3.5"`, counts to 97 percent
    and, on QEMU's controller, which finds sectors by their place and not by their ID fields, ends with `Invalid
    media or Track 0 bad - disk unusable`. On a machine with a floppy controller it ends with `Format complete.` and
    the summary, 1,865,216 bytes total and 2,560 in bad sectors; with `XDF`, `DIR A:` shows the label and a file
    copied to the diskette and back is the same, and `SCANDISK A:` finds it clean; a 1.2M drive makes a 1.52M one, and
    a 2.88M drive a 3.68M one, or a 1.86M one with `/XDF:1.86`.

## EHCI

1. **Controller and keyboard.** Start the `ehci` variant: it has no PS/2 controller, an ICH9 EHCI controller with two
   UHCI companions, a high speed USB keyboard on port 1 and a full speed hub on port 2. The kernel log shows
   `EHCI 1.00, 6 ports, 2 companions, 32 addressing, polled`, `ehci0:1: 0627:0001, high speed, class HID` and
   `ehci0:1: keyboard`. Typing `echo hello ehci` runs the command.
2. **Companion handoff.** The log shows `ehci0: port 2: full speed device, handed to a companion controller`: the hub
   is full speed only, so its port goes to the UHCI companion, whose driver enumerates it as `uhci0:2` with the
   keyboard behind it (with an OHCI companion, `-device pci-ohci,masterbus=ehci.0,firstport=0,num-ports=6` instead of
   the UHCIs, the OHCI driver takes it). A low speed device is handed over before its port is reset; QEMU has none to
   try this with. See also the UHCI steps below.
3. **Hot-plugging.** In the QEMU monitor (LEMU's `hmp`), `device_add usb-kbd,bus=ehci.0,port=3,id=k3` logs `ehci0:3:
   keyboard`; `device_del k3` logs `ehci0:3 disconnected`. A full speed keyboard, `device_add
   usb-kbd,usb_version=1,bus=ehci.0,port=4,id=f4`, logs the handoff of port 4; after `device_del f4` the port comes back
   to EHCI, and `device_add usb-kbd,bus=ehci.0,port=4` gives `ehci0:4: keyboard` there. `device_del hub` then
   `device_add usb-kbd,bus=ehci.0,port=2` gives `ehci0:2: keyboard`. Typing works on the keyboards added.
4. **Mass storage.** `drive_add 0 if=none,id=sd,format=raw,file=<some image>` then
   `device_add usb-storage,bus=ehci.0,drive=sd` logs a high speed `class storage` device on EHCI (bulk transfers
   carry the mass storage driver's commands once it exists).
5. **Split transactions (real hardware only).** QEMU has no high speed hub, so full and low speed devices behind one,
   whose transfers the hub's transaction translator splits, can only be checked on a real machine: a USB 2 hub on an
   EHCI port, with a USB 1.1 keyboard (low speed) and a full speed device behind it. The log shows the hub as
   `ehci0:N: hub`, the keyboard as `ehci0:N.M: ..., low speed` and `keyboard`, and typing on it works.

## UHCI

1. **UHCI, enumeration and hubs.** Start the `uhci` variant: no PS/2 controller, a PIIX3 UHCI controller with a USB
   keyboard (`k1`) on root port 1, and a full speed hub on root port 2 with a keyboard on its port 1, a flash drive on
   port 2 and a mouse on port 3. The kernel log shows the controller (`uhci0` ... `2 ports, polled`),
   `uhci0:1: keyboard`, `uhci0:2: hub, 8 ports`, `uhci0:2.1: keyboard`, `uhci0:2.2` (`class storage`, then
   `usb0: QEMU QEMU HARDDISK, disk, 8 MiB`), `USB mouse uhci0:2.3: 5 buttons and a wheel`, and `D: usb0, fixed, 8 MiB`.
2. **Typing.** Typing `echo hello uhci` runs the command. Caps Lock gives capitals and turns off again.
3. **Mass storage (bulk transfers).** `DIR D:` lists `HELLO.TXT` and the 1 MiB `BIG.BIN`; `TYPE D:\HELLO.TXT` prints
   `Hello from UHCI`. `COPY D:\BIG.BIN C:\`, `COPY C:\BIG.BIN D:\BIG2.BIN`, then `FC /B D:\BIG.BIN D:\BIG2.BIN` and
   `FC /B C:\BIG.BIN D:\BIG.BIN` find no differences (each copy takes a few seconds: QEMU's UHCI moves about 1 KiB a
   frame).
4. **Mouse.** In `C:\TESTS\MOUSETST`, `mouse_move 20 10` in the QEMU monitor (LEMU's `hmp`) moves the cursor right and
   down.
5. **Hot-plugging.** `device_del k1` logs `uhci0:1 disconnected`, and typing goes on through the keyboard behind the
   hub. `device_add usb-kbd,bus=uhci.0,port=2.4,id=k2` logs `uhci0:2.4: keyboard`; `device_del k2` logs `uhci0:2.4
   disconnected`. `device_del stick` logs `D: usb0 is gone` once the next command starts, and `DIR D:` finds no drive.
   `device_add usb-kbd,bus=uhci.0,port=1,id=k3` gives `uhci0:1: keyboard` again, which types; `device_del hub` logs
   `uhci0:2 disconnected`. A flash drive added on the free root port
   (`drive_add 0 if=none,id=s2,format=raw,file=build/uefi-debug/lemu/uhci-stick.img` then
   `device_add usb-storage,bus=uhci.0,port=2,drive=s2,id=s2`) gets D: again, its files intact.
6. **As EHCI's companion.** Start the `ehci` variant: the full speed hub on EHCI's port 2 is handed over, and the log
   shows `uhci0:2: hub, 8 ports` (the companions are `uhci0` for EHCI ports 1 and 2 and `uhci1` for ports 3 and 4). In
   the monitor, `device_add usb-kbd,bus=ehci.0,port=2.1` logs `uhci0:2.1: keyboard`, and
   `device_add usb-kbd,usb_version=1,bus=ehci.0,port=3,id=f3` logs `ehci0: port 3: full speed device, handed to a
   companion controller` then `uhci1:1: keyboard`. Typing works on both; `device_del f3` logs `uhci1:1 disconnected`.
7. **In VMware.** `tests/lemu/m11-hardware/uhci-vmware.sh` makes a VMware Workstation machine of its own (vmmon must be
   loaded) with VMware's USB 1.1 and 2.0 controllers and its USB mouse and keyboard, boots it without a window and
   checks COM1's log: `[uhci] controller 02:00.0, I/O ..., 2 ports, polled`, never `does not start`, then
   `uhci0:1: mouse`, `uhci0:2: hub, 7 ports` and `uhci0:2.1: keyboard`. VMware's controller moves its frame number
   only now and then, many frames at a time, so it still reads frame 0 a few milliseconds after it runs. Last run on
   2026-12-25 in VMware Workstation 17: all six checks pass.

## Serial ports

Start the VM with COM2 on a Unix socket the host scripts (`-chardev socket,id=c2,path=c2,server=on,wait=off -serial
chardev:c2`), and for the shared-IRQ step COM3 and COM4 as well (`-device isa-serial,chardev=c3,iobase=0x3e8,irq=4`,
`-device isa-serial,chardev=c4,iobase=0x2e8,irq=3`), or a PCI UART instead (`-device pci-serial,chardev=c3`). The
QEMU monitor's `i/b` and `o/b` read and write the UART's registers, and `chardev-send-break c2` sends COM2 a break.

1. **Ports found.** The log has `[serial] COM1 at 3F8h, IRQ 4, 16550A`, `COM2 at 2F8h, IRQ 3`, `COM3 at 3E8h, IRQ 4`
   and `COM4 at 2E8h, IRQ 3`; with `pci-serial` and no COM3, `COM3 at ...h, PCI 1b36:0002, polled`. A port only ACPI
   knows of, `-device isa-serial,chardev=c3,iobase=0x3e0,irq=5`, is `COM3 at 3E0h, IRQ 5` (its `_UID` is 3), and
   step 2 works through it, with `info irq` counting IRQ 5.
2. **Input while busy.** `ECHO READY> COM2`, `DELAY 4`, `COPY COM2 IN.TXT`, `TYPE IN.TXT > COM2`: 3 KB the host sends
   during the DELAY, ended by Ctrl-Z, come back whole. The same at once on COM2, COM3 and COM4 (COM2 and COM4 share
   IRQ 3, COM3 shares IRQ 4 with COM1) and on a PCI COM3.
3. **XON/XOFF.** After `MODE COM2:115,N,8,1 XON=ON`, the host sends 100 KB while COM2 is not read, stopping at the
   XOFF COM2 sends when its buffer is three quarters full and going on at its XON; `COPY COM2 BIG.TXT` gets all of it
   and `MODE COM2` shows no `Errors:` line. The other way, `COPY BIG.TXT COM2` stops when the host sends XOFF (nothing
   more for 3 seconds) and goes on at XON. With `RETRY=P` it waits for as long as XOFF lasts; with `RETRY=R` COPY ends
   about a second after it, dropping the rest; with `RETRY=N`, `Not ready writing device COM2` and `Abort, Retry,
   Ignore, Fail?`.
4. **RTS/CTS.** `MODE COM2 OCTS=ON`; `o/b 0x2fc 0x18` (loopback with RTS off, so CTS off); `ECHO HELD OUTPUT> COM2`
   is held, and arrives on the host's socket after `o/b 0x2fc 0x0b` brings CTS back. `MODE COM2 OCTS=OFF RTS=HS`, the
   host sends 3,500 bytes while COM2 is not read: `i/b 0x2fc` reads 0x09 (RTS off), and 0x0b once `COPY COM2 R.TXT`
   has read them.
5. **Framing and breaks.** `MODE COM2:96,E,7,1` makes `i/b 0x2fb` read 0x1a; with COM2 on a pseudo-terminal (as in the
   MODE steps), `MODE COM2 BAUD=19200 STOP=2` makes `stty -a` show `speed 19200 baud` and `cstopb`. `MODE COM2
   BREAK=3000` says `COM2: break sent`, and `i/b 0x2fb` reads 0x43 meanwhile. After `chardev-send-break c2`, `MODE
   COM2` shows `Errors: overrun 0, parity 0, framing 0, breaks 1, lost 0`.
6. **Timeouts.** `MODE COM2 TO=2 RETRY=R`: `TYPE COM2` ends after 2 seconds with nothing. `MODE COM2 RETRY=N`: `TYPE
   COM2` says `Not ready reading device COM2` after 2 seconds.
7. **CTTY.** `CTTY COM2`: COM2 shows the prompt; `VER` typed on the host is echoed and answered there, Backspace
   erases, `CTTY CON` gives the console back. With COM1 on a socket too, `CTTY COM1` works the same, `COPY COM1
   C1.TXT` takes what the host sends until Ctrl-Z, and after `CTTY CON` the debug monitor answers `help` on COM1
   again. `TYPE COM2` shows what the host sends until Ctrl-Z.
8. **Log.** The monitor's `panic` still writes the `[panic]` lines on COM1 after programs have written to AUX.

## Cleaning up

Once the sections run have passed, delete the disks they made in `build/uefi-debug/lemu`: the flash drives, the NVMe
namespaces, the shell suite's disk and the floppies, the others by the names they were given. After a failure, keep them
to examine.

```sh
tests/lemu/vms/clean.sh usb-stick.img uhci-stick.img 'nvme-ns*.img' shell.img fd.img a.img b.img dmf.img <the others>
```
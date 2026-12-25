# M32: network cards on their INTx line

Checks that the PCI network drivers whose cards have no MSI work on their card's INTx line, which is level triggered
and may be shared: each handler must quiet every cause that can hold the line up, and no event may be lost between
the handler, which masks the card's interrupts, and the NAPI poll, which enables them again. Polling, as the cards had
before their lines were routed, hid both kinds of fault.

`nic.sh <card>` boots a FAT disk of DOS64 made by `tests/lemu/vms/make-disk.sh` on q35, with TCG by default (KVM fails
while VMware's `vmmon` module is loaded; `ACCEL='-accel kvm -cpu host'` otherwise), and LEMU's card of that name on
QEMU's user network. `CONFIG.SYS` loads its driver; a Python HTTP server on the host's 127.0.0.1 serves a random file of
4 MB (`MEGABYTES`). `AUTOEXEC.BAT`, its output on COM1:

1. `IPCONFIG /RENEW` and `IPCONFIG`: the address DHCP gave, 10.0.2.15.
2. `PING -n 4 10.0.2.2`: four replies.
3. `WGET` of the file, then `SHA256DEEP` of it: the host's hash.
4. `DELAY 60`, a minute with nothing to do, then `PING -n 4 10.0.2.2` again: four replies.
5. `REBOOT /P`.

The script checks the log's `interrupts by INTx`, the replies before and after the minute, the hash, and that the
batch came to its end, and prints PASS or FAIL. `DRIVER=<file>` puts another build of the driver on the disk, to
compare; `SWITCHES` goes after the driver on its `DEVICE=` line, and with `/NOMSI` the log must also say that the
kernel left the card's MSI off as its driver asked; `NAME` names the VM and its files.

| Card          | Driver       | Result |
|---------------|--------------|--------|
| `bcm5701`     | TG3.SYS      | PASS   |
| `bcm5704`     | TG3.SYS      | PASS   |
| `tulip-21041` | TULIP.SYS    | PASS   |
| `tulip`       | TULIP.SYS    | PASS   |
| `via-rhine`   | RHINE.SYS    | PASS   |
| `3c905c`      | 3C905.SYS    | PASS   |
| `pcnet`       | PCNET.SYS    | PASS   |
| `i82557b`     | EEPRO100.SYS | PASS   |
| `i82559er`    | EEPRO100.SYS | PASS   |

## TG3.SYS's /NOMSI

TG3.SYS's own `/NOMSI` switch has its `DriverEntry` ask the kernel, with `dos64k_pci_no_msi()`, to leave MSI and
MSI-X off for each card it claims, so that `dos64k_pci_interrupt()` takes the INTx line.

| Run                                                                     | Result                                   |
|-------------------------------------------------------------------------|------------------------------------------|
| `SWITCHES=/NOMSI nic.sh bcm5701`                                        | PASS: `MSI and MSI-X left off`, INTx     |
| `nic.sh bcm5701`, without the switch                                    | PASS: INTx                               |
| `nic.sh e1000e`, the build's E1000E.SYS                                 | MSI-X, as QEMU's e1000e has it (no INTx) |
| `DRIVER=<E1000E.SYS that always calls dos64k_pci_no_msi> nic.sh e1000e` | PASS: `MSI and MSI-X left off`, INTx     |

LEMU's bcm5701 and bcm5704 have no MSI, so on them `/NOMSI` changes only the log's line. The kernel's path was shown
on QEMU's e1000e, which has MSI-X and MSI, with a test build of E1000E.SYS that always asks, which is not kept: no
driver but TG3.SYS takes `/NOMSI`.

`reject.sh` checks that the drivers refuse a command line they do not take with one message: it boots with an e1000 and
a bcm5701 card, `CONFIG.SYS` loading `E1000.SYS /NOMSI`, `TG3.SYS /FAST`, `RAMDRIVE.SYS 8`, `IFS=UDF.IFS /BOGUS` and
`IWX.SYS /BOGUS`, and `AUTOEXEC.BAT` running `DEVLOAD HDA.SYS /BOGUS` and `DEVLOAD RAMDRIVE.SYS /Z`. Each must give
`Unknown or incorrect parameter in command line` once, a `CONFIG.SYS` line's followed by `, CONFIG.SYS line n`, with
neither `Bad or missing`, `Error in CONFIG.SYS line` nor a driver's own words, and not load: no card takes an interrupt,
`IPCONFIG` finds no adapter, no RAM disk is made, and DEVLOAD ends with exit code 1.

Before the fixes, TG3.SYS got no DHCP answer: it kept the chip's MASK_PCI_INT set, which holds INTA down, so its INTx
interrupt never came. TULIP.SYS got none either: the interrupt of the setup frame, the first one it sends, came while
the card was being opened, before NAPI was enabled, and the handler cleared CSR7 for a poll that never ran.

With the 8255x cards QEMU prints `Slirp: Failed to send packet` during the download: the receive unit runs out of
its 32 descriptors under TCG, QEMU drops the frames, and TCP sends them again. The file still comes whole.
# Linux's lists of unusual USB mass storage devices

The two tables of the Linux kernel that list the USB disks, flash drives, card readers and enclosures that need
something other than what the mass storage class specifications say: `unusual_devs.h`, the Bulk-Only,
Control/Bulk(/Interrupt) devices, and `unusual_uas.h`, the USB Attached SCSI devices. Each entry gives a vendor and
product ID, a range of device releases, a vendor and product name, the subclass and transport to use instead of the
interface's, a vendor-specific initialisation, and the names of the quirks that apply.

DOS64 builds the kernel's quirks table from them: `tools/usb/mkquirks.py` reads both files when the kernel is built
and writes the table that `drivers/usb/quirks.c` searches. Updating the lists is replacing the two files with newer
ones from Linux; the generator reports the quirk names it does not know.

| Item         | Value
|--------------|-------
| Package      | Linux, commit `a3e4404bbb721136a8b0ba045562e1288db9ecf3` of 2026-12-21
| Origin       | https://github.com/torvalds/linux (`drivers/usb/storage/`, `LICENSES/preferred/`)
| Authors      | Matthew Dharm, Adam J. Richter, Hans de Goede, and the contributors each entry names
| Licence      | GPL-2.0-or-later, by the SPDX line of each table (`LICENSES/preferred/GPL-2.0`)
| Distribution | Built into the kernel, as data: the tables become DOS64's
| Imported     | 2026-12-21

| File                         | SHA-256
|------------------------------|---------
| `unusual_devs.h`             | `238c5afe0ed34d88c423c1685eb012e9b0148265d417559fc947a5d6d6ab6ac4`
| `unusual_uas.h`              | `82d294d79e5b87daddd4f771b736c46b0bfd629f1c545ac7886851b2f8a655aa`
| `LICENSES/preferred/GPL-2.0` | `8780e78a1a737e127f25a65f6d95269bffd36158dc261114de7859b490bfc5aa`

The files are unmodified. The kernel as a whole is GPL-2.0-only with the syscall note (its `COPYING`), but each of
its files is under the licence its SPDX line names, and these two say `GPL-2.0+`, which allows them to be used under
GPL-3.0-or-later. `LICENSES/preferred/GPL-2.0` is Linux's copy of the licence's text, which covers both identifiers.

Only the tables are imported. The header that defines the quirks in Linux, `include/linux/usb_usual.h`, is
GPL-2.0-only and is not used: the generator reads the quirk names in the tables as plain names, and DOS64's own quirks,
their meanings and how the driver acts on them, are written in `drivers/usb/quirks.h` from the SCSI and USB mass
storage specifications, the names, and the comments of the tables themselves.
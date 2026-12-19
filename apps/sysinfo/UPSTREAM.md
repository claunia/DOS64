# SYSINFO

DOS64's SYSINFO is MS-DOS's MSD, written from scratch under a name of DOS64's, and told to show all that Navratil
Software's System Information (NSSI) shows and more. No code of MSD or NSSI is used.

## PCI and USB names

`\DOS64\SYSINFO.IDS` is made at build time by `tools/ids/mkids.py` from two databases, git submodules in
`third_party`:

- `third_party/pciids`: <https://github.com/pciutils/pciids>, the history of `pci.ids` from the PCI ID Database at
  <https://pci-ids.ucw.cz/>, maintained by Martin Mares and Albert Pool. It may be distributed under the GNU General
  Public License, version 2 or later, or the 3-clause BSD License; DOS64 takes it under the GPL.
- `third_party/usbids`: <https://github.com/usbids/usbids>, a mirror of `usb.ids` from the Linux USB ID Repository at
  <http://www.linux-usb.org/usb-ids.html>, maintained by Stephen J. Gowdy. The repository is under the GNU General
  Public License, version 3.

The version of each database goes into SYSINFO.IDS with its header comment, which carries its notice, and SYSINFO
shows both.
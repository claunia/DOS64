# M19: a drive that goes away

A disk that leaves while DOS64 runs keeps its letter, which answers "Not ready" until the disk is back or ejected
(D249). The VM is LEMU's QEMU with the USB image on a removable USB 3 flash drive and nothing else:

    qemu-system-x86_64 -name dos64-lost -machine q35 -m 512 -nodefaults -vga std -display none \
        <the firmware's two pflash drives> -serial file:lost-serial.log -device qemu-xhci,id=x \
        -drive if=none,id=stick,format=raw,file=<a copy of dos64-usb.img> \
        -device usb-storage,bus=x.0,drive=stick,removable=on,bootindex=0

The disk is pulled out with `hmp`'s `device_del /machine/peripheral-anon/device[0]` and plugged in with `drive_add 0
if=none,id=again,format=raw,file=<the copy>` and `device_add usb-storage,bus=x.0,drive=again,removable=on,id=s2`.

1. **The steps seen on real hardware lose nothing.** `SCANDISK C:`, `DEFRAG C: /F` stopped with Esc and Enter after
   some seconds, `SYSINFO /R`, then `SYSINFO /?` and `DIR`: the usage and the directory are shown. The same with
   `-m 8192` for a cache of 16384 buffers, after `COPY`ing and deleting files so that DEFRAG has clusters to move, and
   with a FAT32 disk made by `tests/lemu/vms/make-disk.sh <disk> --fs fat32` in the stick's place.
2. **The drive goes.** With the disk pulled out, Enter shows the prompt `Current drive is no longer valid>`;
   `SYSINFO /?` answers `Unknown command "SYSINFO"` without a question; `DIR` asks `Not ready reading drive C` and
   `Abort, Retry, Ignore, Fail?`, and `F` gives `Invalid drive specification "C:"`.
3. **Retry finds it again.** `DIR /W` asks again; the disk is plugged in, the log says `[usb] usb0: ...` and its
   partitions, and `R` lists the directory; the prompt is `C:\>` again.
4. **EJECT gives a lost letter up.** With a second flash drive plugged in (D:) and pulled out, `DIR D:` asks `Not
   ready reading drive D`; after `F`, `EJECT D:` says `Drive D: was on a disk that is already unplugged: its letter is
   freed.` and `DIR D:` says `Invalid drive specification "D:"` without a question.

Last run on 2026-12-20, in LEMU's QEMU: all four as written. The warm reset of a USB 3 port whose link failed, which
QEMU's ports never do, is for the real machine: see [docs/TESTING.md](../../../docs/TESTING.md).

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`. After a failure, keep them to
examine.

```sh
tests/lemu/vms/clean.sh <the copy of dos64-usb.img> <the FAT32 disk>
```
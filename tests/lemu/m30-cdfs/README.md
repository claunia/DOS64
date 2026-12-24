# M30: High Sierra and CD-i discs

Checks that DOS64 reads the two CD file systems older than ISO 9660 that its CD driver reads beside it: a High Sierra
disc and a CD-i disc, each in a CD-ROM drive of its own, listed by the debug monitor and by COMMAND.COM's DIR, a file
of each typed, and a CD-i CD-DA file refused.

## Setup

No tool of today writes either format, so the host test build writes them, with the writer the unit tests use
(`tests/unit/fs/cdimage.h`):

```sh
cmake --build --preset host-tests --target cdimage_write
build/host-tests/tests/unit/fs/cdimage_write hsf build/uefi-debug/lemu/m30-hsf.iso
build/host-tests/tests/unit/fs/cdimage_write cdi build/uefi-debug/lemu/m30-cdi.iso
```

| Image         | What it holds
|---------------|---------------
| `m30-hsf.iso` | High Sierra, label `DOS64 HSF`: `README.TXT`, `HSF\NESTED.TXT`, dated 1988-05-17 10:20:30
| `m30-cdi.iso` | CD-i, label `DOS64 CD-I`: `README.TXT`, `CDI\NESTED.TXT`, `Track01.cdda` (a CD-DA file)

## Steps

1. Start the VM with the USB image on the AHCI disk and the two discs in two more CD-ROM drives:

   ```sh
   tests/lemu/vms/run-vm.sh disk -name m30-cdfs \
       -drive if=none,id=cd1,format=raw,media=cdrom,readonly=on,file=build/uefi-debug/lemu/m30-hsf.iso \
       -device ide-cd,drive=cd1,bus=ahci.1 \
       -drive if=none,id=cd2,format=raw,media=cdrom,readonly=on,file=build/uefi-debug/lemu/m30-cdi.iso \
       -device ide-cd,drive=cd2,bus=ahci.2 &
   ```

   `vm-wait` until `m30-cdfs` is up, `serial-expect` `DOS64: kernel ready` from cursor 0. The log gives the two
   CD-ROM drives their letters after the disk's, `D:` and `E:`:

   ```
   [drives] D: cd0, CD-ROM, 0 MiB
   [drives] E: cd1, CD-ROM, 0 MiB
   ```

2. `serial-write` `vol D\r` and `vol E\r`:

   ```
   [monitor] D: High Sierra, label "DOS64 HSF", serial 7814-5B2F, 0 of 24 clusters of 2048 bytes free
   [monitor] E: CD-i, label "DOS64 CD-I", serial E60E-E3DD, 0 of 26 clusters of 2048 bytes free
   ```

3. `serial-write` `dir D:\\\r`, `dir D:\\HSF\r` and `dir E:\\\r`: `README.TXT` and the directory on each, dated
   1988-05-17 10:20, `.` and `..` in `D:\HSF`, and on E: `TRACK0~1.CDD` for `Track01.cdda`, 4096 bytes.
4. `serial-write` `type D:\\README.TXT\r` answers `| A High Sierra disc, read by DOS64.`;
   `type E:\\CDI\\NESTED.TXT\r` answers `| nested`; `type E:\\Track01.cdda\r` answers `type: not supported`.
5. At the live demonstration's prompt, type `DIR D:\HSF` and `DIR E:\` with LEMU's `type-text`: DIR shows the label,
   the files with their sizes and 1988's date, `<DIR>` for the directory, and `Track01.cdda`, 4,096 bytes.
   `TYPE E:\TRACK01.CDDA` answers `Can't open "E:\Track01.cdda"`: it is CD audio.
6. `vm-power quit`.

## Expected result

Every check passes.

## Cleaning up

Once the scenario has passed, delete the two images. After a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh m30-hsf.iso m30-cdi.iso
```
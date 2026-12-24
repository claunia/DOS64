# M30: NTFS.IFS

Checks that `NTFS.IFS` (D392, D393), loaded by `IFS=` and by DEVLOAD, gives NTFS partitions drive letters and reads
them: DIR with long names and 8.3 aliases, Windows' own short names, TYPE and COPY, files NTFS compressed and Windows'
compact files, an XCOPY /S of each volume to C: whose every file MD5DEEP checks against the hashes Linux made, and
everything that would write refused.

No volume formatted by Windows was at hand: both volumes are made on Linux, by mkntfs, and filled through libntfs-3g,
one of them with Windows' short names put where Windows puts them.

## Setup

Build the uefi-debug preset's images, which stage `NTFS.IFS` in `C:\DOS64`. ntfs-3g's mkntfs, ntfs-3g with FUSE,
setfattr, hashdeep and a C compiler make the NTFS disk (`mkntfsdisk.py` says what each partition holds): partition 1 is
the reader's test image (`tests/unit/ntfs/images`), label `DOS64NTFS`; partition 2, label `DOS64 TREE`, a tree of long
names, with `PROGRA~1`, `DOCUME~1`, `DOS64T~1`, `README~1.TXT` and `LETTER~2.TXT` as Windows' short names, a
directory `Compressed Logs` whose 20 files NTFS compressed, and a file of 3 MiB. It writes `KNOWN1.TXT` and
`KNOWN2.TXT` beside the disk, hashdeep's MD5s of each partition's files. A FAT disk of DOS64 gets them and this
CONFIG.SYS:

```
TZ=Europe/Madrid
IFS=C:\DOS64\NTFS.IFS
```

```sh
cmake --build --preset uefi-debug --target images
MKNTFS=<ntfs-3g>/sbin/mkntfs python3 -I tests/lemu/m30-ntfs/mkntfsdisk.py build/uefi-debug/lemu/m30-ntfs.img
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m30-ntfsifs.img --size 1024
cd build/uefi-debug/lemu
mcopy -o -i m30-ntfsifs.img@@1M CONFIG.SYS KNOWN1.TXT KNOWN2.TXT ::/
cd ../../..
DISK_IMAGE=build/uefi-debug/lemu/m30-ntfsifs.img tests/lemu/vms/run-vm.sh disk -name m30-ntfsifs \
    -drive if=none,id=ntfs,format=raw,file=build/uefi-debug/lemu/m30-ntfs.img \
    -device ide-hd,drive=ntfs,bus=ahci.1 &
```

`vm-wait` `m30-ntfsifs`, then `serial-expect` `shell ready` from cursor 0. Type commands with `type-text` and read the
console with the debug monitor's `screen` command (`serial-write` `screen\r`); `CLS` before each step keeps its output
on one screen.

## Steps

1. **IFS= gives the NTFS partitions letters.** COM1: `hd1p1: NTFS, no drive letter` and the same for `hd1p2` as the
   disks are found, then, after CONFIG.SYS's lines, `NTFS.IFS: volume "DOS64NTFS" mounted`, `[drives] D: hd1p1, fixed,
   16 MiB, another system's partition`, `volume "DOS64 TREE" mounted` and `[drives] E: hd1p2, fixed, 64 MiB, another
   system's partition`.
2. **DIR with long names and aliases.** `DIR /X /A D:\`: `Volume in drive D is DOS64NTFS`, the directories
   `compressed` (`COMPRE~1`), `deep`, `MANY` and `wof`, `A file with a rather long name, spaces and more.text` as
   `AFILEW~1.TEX` (the short name on the volume), the hidden `MixedCase.Txt` as `MIXEDC~1.TXT`, the Unicode name's
   alias ending `~1.TXT`, `README.TXT` with no alias of its own, dated ` 9-01-2022   2:14` (00:14 UTC, summer time in
   Madrid), 2,645,177 bytes in 12 files and 4 dirs. Without `/A`, `MixedCase.Txt` is not listed.
3. **Windows' short names.** `DIR /X E:\` lists `PROGRA~1 Program Files`, `DOCUME~1 Documents and Settings`, `COMPRE~1
   Compressed Logs`, `EMPTYF~1.TXT Empty file.txt` and `UPPER.TXT`; `DIR /X E:\DOCUME~1\AUSER~1\MYDOCU~1`, a path of
   Windows' names and DOS64's aliases, lists `.`, `..`, `PHOTOS~1 Photos 2026`, `BUDGET~1.CSV` and `LETTER~2.TXT Letter
   to the editor.txt`, the name Windows gave and not the `~1` DOS64 would make.
4. **Every file read right, on the volume and copied.** `D:`, `MD5DEEP -k C:\KNOWN1.TXT -a -v -r -l *`: `Audit
   passed`, 622 files matched (the compressed, compact, sparse and fragmented ones and the 600 of `MANY` among them);
   `XCOPY D:\ C:\N1\ /S /E`, then in `C:\N1` the same audit: passed, 622. `E:` and `MD5DEEP -k C:\KNOWN2.TXT -a -v -r -l
   *`: passed, 70 matched; `XCOPY E:\ C:\N2\ /S /E` and the audit in `C:\N2`: passed, 70.
5. **TYPE and COPY.** `TYPE D:\DEEP\ER\AND\DEEPER\LEAF.TXT` and `TYPE D:\COMPRE~1\SMALL.TXT` (compressed) show their
   lines, `s0016 L0000000000 of this file.` and on; `COPY D:\wof\lzx.txt C:\` and `COPY "E:\Program Files\DOS64 Test
   Suite\Read Me First.txt" C:\` say `1 file copied`.
6. **Nothing is written.** `COPY C:\KNOWN1.TXT D:\` says `Can't create "D:\KNOWN1.TXT"`, `0 files copied`; `MD D:\NEW`
   `Unable to create directory "D:\NEW"`; `DEL D:\README.TXT` `Can't delete "D:\README.TXT"`.
7. **Directories by alias.** `E:`, `CD \PROGRA~1\DOS64T~1`, `TRUENAME README~1.TXT` answers
   `E:\PROGRA~1\DOS64T~1\README~1.TXT`, and `DIR /B` lists `bin`, `LICENSE.TXT` and `Read Me First.txt`.
8. **DEVLOAD.** `vm-power quit`, CONFIG.SYS without its `IFS=` line, start again: COM1 says `no drive letter` for both
   partitions and gives none later; `DIR D:` answers `Invalid drive specification`. `DEVLOAD C:\DOS64\NTFS.IFS` says
   `loaded.`, COM1 gives D: and E: at once, and `DIR /W E:\` lists its four directories and five files.
9. `vm-power quit`.

Run on 2026-12-24 with the uefi-debug build: every step as written.

## Cleaning up

Once the scenario has passed, delete the disks and what was copied beside them. After a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh m30-ntfsifs.img m30-ntfs.img KNOWN1.TXT KNOWN2.TXT CONFIG.SYS
```
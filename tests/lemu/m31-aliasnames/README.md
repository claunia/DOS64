# M31: names the code page cannot spell are listed by their aliases

Checks D392's rule on DOS64: a long name with characters the active code page lacks is listed by its 8.3 alias, never
with `?` for them, and that alias finds the entry; once a code page that has the characters is active, the real name is
listed. The names are on an ext4 disk read by EXT4.IFS, but the rule is COMMAND.COM's and the VDM's, whatever the file
system: the FSD gives the name in UTF-8 as it is, with its alias.

[mkdisk.sh](mkdisk.sh) makes `m31-aliasnames-greek.img`: MBR, one partition of type 83h, ext4, label `GREEK`, holding
`Αλφα.txt` (`Hello from Greek`), `Ελληνικά\Βήτα.txt` (`Beta inside`) and `Plain.txt`, all dated 2026-12-25 12:00 UTC.

## Setup

```sh
cmake --build --preset uefi-debug --target images
L=build/uefi-debug/lemu
tests/lemu/vms/make-disk.sh $L/m31-aliasnames.img
tests/lemu/m31-aliasnames/mkdisk.sh $L
DISK_IMAGE=$L/m31-aliasnames.img tests/lemu/vms/run-vm.sh disk -name m31-aliasnames \
    -drive if=none,id=g,format=raw,file=$L/m31-aliasnames-greek.img -device ide-hd,drive=g,bus=ahci.1 &
```

`vm-wait` `m31-aliasnames`, then `serial-expect` `kernel ready` from cursor 0. Type with `type-text`; the console is in
a graphics mode, so read it with screenshots, or with the debug monitor's `screen` command (`serial-write` `screen\r`),
which shows bytes above 7Fh as dots.

## Steps

1. **Code page 437 lists the aliases.** `DEVLOAD C:\DOS64\EXT4.IFS`, then `DIR D:\`: `lost+found`, `______~1`
   (`<DIR>`), `Plain.txt` (7) and `__Φα~1.TXT` (18): code page 437 has φ and α, which the alias keeps, and not the
   other letters, which became `_`. No `?` anywhere.
2. **The aliases find the files, and Tab completes them.** `TYPE D:\__` and Tab twice completes `D:\__Φα~1.TXT`
   (the first Tab gives the directory); Enter shows `Hello from Greek`. `TYPE D:\______~1\__` and Tab completes
   `__τα~1.TXT`; Enter shows `Beta inside`.
3. **TREE and DIR's paths.** `TREE /F D:\` draws `lost+found`, `Plain.txt`, `__Φα~1.TXT` and `______~1` with
   `__τα~1.TXT` below it. `DIR /S /B D:\` gives `D:\______~1\__τα~1.TXT` among the others, and `DIR /S D:\*.TXT` heads
   the second directory `Directory of  D:\______~1\*.TXT`.
4. **Code page 737 lists the names.** `NLSFUNC`, `COUNTRY 030`, `CHCP 737` (`CHCP` says `Active code page: 737`), then
   `DIR D:\` lists `Ελληνικά` and `Αλφα.txt`, TREE `/F D:\` the same with `Βήτα.txt` below `Ελληνικά`, and
   `DIR /S /B D:\` gives `D:\Ελληνικά\Βήτα.txt`, headers `Directory of  D:\Ελληνικά\*.TXT`.
5. **Back to 437.** `COUNTRY 001`, `CHCP 437`, `DIR /S /B D:\`: the aliases again, as in step 3.
6. `vm-power quit`.

Run on 2026-12-25 with the uefi-debug build: every step as written.

## Cleaning up

```sh
tests/lemu/vms/clean.sh m31-aliasnames.img m31-aliasnames-greek.img
```
# M21: MD5DEEP and its family

Checks MD5DEEP, SHA1DEEP, SHA256DEEP and XXHDEEP (D258) against md5deep, hashdeep and xxhsum on Linux.

## Setup

On the host, a directory `d` with `a.txt` (`alpha`), `b.txt` (`beta`), `sub/c.txt` (`gamma`), `z.bin` (3000 zeros),
`big.txt` (2500000 bytes of text) and the empty `empty.txt`. Linux makes the references: `md5deep -r -l d`,
`sha256deep -z -r -l d`, `hashdeep -c sha1 -r -l d`, `xxhsum -H1` of each file, `md5deep -p 1000 -l d/z.bin`, and
`KNOWN.TXT` with `hashdeep -c md5,sha256 -r -l d`. A disk made by `make-disk.sh` gets `d` and `KNOWN.TXT` in `C:\T`,
copied with `mcopy -s -m`, and an `AUTOEXEC.BAT` that runs the checks from `C:\T`, their output and exit codes sent to
AUX, then `REBOOT /P`; QEMU runs it with KVM, COM1 to a file.
## Checks

1. `MD5DEEP -r -l d`, `SHA256DEEP -z -r -l d`, `SHA1DEEP -c sha1 -r -l d` (its header aside) and `XXHDEEP -r -l d`
   give, sorted and with `\` read as `/`, Linux's lines; `MD5DEEP -p 1000 -l d\z.bin` its three pieces.
2. `MD5DEEP -k KNOWN.TXT -a -r -l d` says `md5deep: Audit passed`, exit code 0. With `a.txt` copied over `b.txt`,
   `-a -v` says `Audit failed`, 5 matched, 1 moved, 1 known file not found, exit code 1, as hashdeep counts the same
   change on Linux; `-a -vv` also says `d\b.txt: Moved from d/a.txt` and `d/b.txt: Known file not used`.
3. `-m -l d\*.txt` lists the four `.txt` files, all known, exit code 1 (`b.txt`'s known hash is unused); `-x` lists
   none; `-m -w` says `d\a.txt matches d/a.txt`; `-M` writes hashdeep's header, `Invoked from: C:\T`, and the line.
4. `MD5DEEP NOTHERE.TXT` says `No such file or directory`, exit code 0, and nothing with `-s`; `-m` without `-k`
   says `Unable to load any matching files.`, exit code 64; a directory without `-r` says `Is a directory`; `-b`
   names `d\sub\c.txt` as `c.txt`.

Last run on 2026-12-20, in QEMU: as written.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`. After a failure, keep them to
examine.

```sh
tests/lemu/vms/clean.sh <the disk>
```
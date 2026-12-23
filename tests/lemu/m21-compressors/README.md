# M21: the compressors

BZIP2, ZSTD, LZIP and GZIP (D256), on a disk made by `tests/lemu/vms/make-disk.sh` with test files made on Linux in
`C:\BZ` and the others' directories, in LEMU's QEMU. What DOS64 writes is copied out with mtools and checked with
Linux's programs.

## BZIP2

Files: `BIG.TXT` (3 MB of base64 text, its date 2020-05-06 07:08), `LINUX.TXT` and its `LINUX.TXT.bz2` from Linux's
`bzip2 -k`, `A.LOG` and `B.LOG` (`seq` output), and `HELLO.TXT.bz2`, `bzcat works` compressed on Linux.

1. `BZIP2 -v BIG.TXT` says `1.318:1, 6.068 bits/byte, 24.15% saved, 4052632 in, 3073814 out` and leaves
   `BIG.TXT.bz2` dated 2020-05-06 07:08; on the host it is byte for byte what `bzip2 -c BIG.TXT` makes.
2. `BZIP2 -k *.LOG` makes `A.LOG.bz2` and `B.LOG.bz2`, keeping the logs; the host's `bzip2 -t` passes them.
3. `BZIP2 -t LINUX.TXT.bz2` says nothing and ends with 0; `BZCAT HELLO.TXT.bz2` shows `bzcat works`.
4. With `LINUX.TXT` deleted, `BUNZIP2 -v LINUX.TXT.bz2` says `done`, ends with 0, deletes the `.bz2`, and
   `LINUX.TXT` is the host's.
5. `BZIP2 -k A.LOG` again says that `A.LOG.bz2` already exists, and ends with 1.
6. `TYPE A.LOG | BZIP2 -c > PIPE.BZ2` makes a file the host's `bzip2 -d` turns back into `A.LOG` (stdout made
   binary), and `BZCAT PIPE.BZ2 > PIPE.LOG` gives `A.LOG` again.

## ZSTD

Files in `C:\ZT`: `BIG.TXT` (as BZIP2's, dated 2020-05-06 07:08, copied with `mcopy -m`), `A.LOG` and `B.LOG`,
`LINUX.TXT` and its `LINUX.TXT.zst` from Linux's `zstd -19`, `HELLO.TXT.zst` holding `zstdcat works`, and
`DIR\ONE.TXT` and `DIR\SUB\TWO.TXT`. The checks run from `AUTOEXEC.BAT`, each exit code sent to AUX.

1. `ZSTD -q BIG.TXT` ends with 0 and makes `BIG.TXT.zst` dated 2020-05-06 07:08, byte for byte what the host's
   `zstd -c` makes; `ZSTD -q *.LOG` makes both logs' `.zst`, which the host's `zstd -d` turns back into them.
2. `ZSTD -t LINUX.TXT.zst` ends with 0; `ZSTDCAT HELLO.TXT.zst` gives `zstdcat works`; `UNZSTD -q LINUX.TXT.zst -o
   FROMLIN.TXT` gives the host's `LINUX.TXT`; `ZSTD -l BIG.TXT.zst` lists 1 frame, 2.91 MiB of 3.86 MiB, XXH64.
3. `ZSTD -q -r DIR` compresses both files under `DIR`; `--output-dir-mirror=C:\OUT` puts them in `C:\OUT\DIR` and
   `C:\OUT\DIR\SUB`, `--output-dir-flat=C:\FLAT` in `C:\FLAT`.
4. `TYPE A.LOG | ZSTD -c > PIPE.ZST` makes what the host's `zstd -d` turns into `A.LOG`; `ZSTD -q A.LOG` when
   `A.LOG.zst` is there leaves it and ends with 1.
5. `ZSTD -b1 -i1 A.LOG` tells the ratio and both speeds, exit code 0; `ZSTD --adapt` and `ZSTD --rsyncable` say they
   are not compatible with single thread mode, exit code 1; `ZSTD --format=gzip` is an incorrect parameter.

## LZIP

Files in `C:\LT`, copied with `mcopy -m`: `BIG.TXT` (dated 2020-05-06 07:08), `A.LOG`, `B.LOG`, `LINUX.TXT` and its
`LINUX.TXT.lz` from Linux's `lzip -k`, and `HELLO.TXT.lz` holding `lzip works`. The checks run from `AUTOEXEC.BAT`.

1. `LZIP -q BIG.TXT` ends with 0, deletes `BIG.TXT` and leaves `BIG.TXT.lz` dated 2020-05-06 07:08, byte for byte what
   the host's `lzip -c` makes; `LZIP -q -k *.LOG` makes both logs' `.lz`, keeping them.
2. `LZIP -t LINUX.TXT.lz` ends with 0; `LZIP -dc HELLO.TXT.lz` gives `lzip works`; with `LINUX.TXT` deleted,
   `LZIP -d LINUX.TXT.lz` gives the host's file back and deletes the `.lz`.
3. `TYPE A.LOG | LZIP > PIPE.LZ` makes what the host's `lzip -d` turns into `A.LOG`; `LZIP -q -k A.LOG` when
   `A.LOG.lz` is there ends with 1; `LZIP -l BIG.TXT.lz` lists 4_052_632 bytes in 3_114_031, 23.16% saved.
4. `LZIP -d -o C:\NEW\SUB\BIG.TXT BIG.TXT.lz` makes `C:\NEW\SUB` and the host's `BIG.TXT` in it, dated 2020-05-06
   07:08; `LZIP -dc C:\LT` says it is not a regular file and ends with 1; `LZIP -t CON < NUL` will not read from a
   terminal and ends with 2; with `B.LOG` read-only and hidden, `LZIP -v -f B.LOG` gives `B.LOG.lz` the same attributes.

Last run on 2026-12-20, in LEMU's QEMU: as written.

## GZIP

Files in `C:\GT`, copied with `mcopy -m -s`: `BIG.TXT` (dated 2020-05-06 07:08 UTC), `A.LOG`, `B.LOG`, `LINUX.TXT`
and its `LINUX.TXT.gz` from Linux's `gzip -k`, `HELLO.TXT.gz` holding `gzip works`, and `DIR\ONE.TXT` and
`DIR\SUB\TWO.TXT`. The checks run from `AUTOEXEC.BAT`, each exit code sent to AUX.

1. `GZIP -q BIG.TXT` ends with 0, deletes `BIG.TXT` and leaves `BIG.TXT.gz` with its date, whose compressed data is
   byte for byte the host's `gzip -c`, the header's OS byte DOS's; `GZIP -k *.LOG` makes both logs' `.gz`, keeping
   them.
2. `GZIP -t LINUX.TXT.gz` ends with 0; `ZCAT HELLO.TXT.gz` gives `gzip works`; with `LINUX.TXT` deleted,
   `GUNZIP LINUX.TXT.gz` gives the host's file back.
3. `TYPE A.LOG | GZIP > PIPE.GZ` makes what the host's `gzip -d` turns into `A.LOG`; `GZIP -q -k A.LOG < NUL` when
   `A.LOG.gz` is there ends with 2, not overwritten (from the console, GZIP asks first); `GZIP -l BIG.TXT.gz` lists
   4052632 bytes in 3079731, 24.0%.
4. `GZIP -r DIR` ends with 0, leaving `DIR\ONE.TXT.gz` and `DIR\SUB\TWO.TXT.gz`; `GUNZIP -r DIR` gives both back.
5. `GZIP -c -n B.LOG > BN.GZ` makes a header without name or time, the host's `gzip -c -n` byte for byte but for the
   OS byte; `GZIP --synchronous -k -S .SYN B.LOG` ends with 0, and `GUNZIP -c` of it gives `B.LOG` back, as FC shows.

ZSTD again, with `DIR\ONE.TXT` and `DIR\SUB\TWO.TXT` beside their `.zst`: `UNZSTD -q -r DIR` says each exists and is
not overwritten, as on Linux, and ends with 1.

Last run on 2026-12-20, in QEMU: as written.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`, and the files copied out of it. After
a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh <the disk> <the files>
```
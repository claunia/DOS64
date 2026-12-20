# M21: the compressors

BZIP2, ZSTD, LZIP and GZIP (D256), on a copy of `dos64.img` with test files made on Linux in `C:\BZ` and the
others' directories, in LEMU's QEMU. What DOS64 writes is copied out with mtools and checked with Linux's programs.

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

Last run on 2026-12-20, in LEMU's QEMU: as written.
# M30: double-byte short names through the installable file systems

Checks that FAT.IFS reads, finds and makes 8.3 names of double-byte characters in code page 932 with the kernel's
pairs from DBCS.SYS, which an FSD gets through FSH_QSYSINFO's QSI_DBCS (D392), as the kernel's own FAT driver did.

## Setup

Build the uefi-debug preset's images, then make a FAT16 disk with `COUNTRY=081`, a file `AB.TXT` whose 8.3 name is
then overwritten with the Shift-JIS bytes of `日本` (93 FA 96 7B), and a UTF-8 batch file:

```sh
cmake --build --preset uefi-debug --target images
tests/lemu/vms/make-disk.sh build/uefi-debug/lemu/m30-dbcs.img --fs fat16 --size 1024
printf 'FILES=40\r\nCOUNTRY=081\r\n' > CONFIG.SYS
printf 'kanji\r\n' > AB.TXT
printf 'TYPE 日本.TXT\r\nECHO made> 漢字.TXT\r\nDIR /X *.TXT\r\n' > T.BAT
for f in CONFIG.SYS AB.TXT T.BAT; do mcopy -o -i build/uefi-debug/lemu/m30-dbcs.img@@1M $f ::/$f; done
python3 -c "
import sys; p = sys.argv[1]; b = bytearray(open(p, 'rb').read()); k = b.find(b'AB      TXT')
b[k:k + 4] = b'\x93\xfa\x96\x7b'; open(p, 'wb').write(b)" build/uefi-debug/lemu/m30-dbcs.img
DISK_IMAGE=build/uefi-debug/lemu/m30-dbcs.img tests/lemu/vms/run-vm.sh disk -S -name m30-dbcs &
```

`vm-wait`, `vm-power resume`, and `serial-expect` `kernel ready` from cursor 0: COM1 has `read \FAT.MFS`, `C: handed
over to C:\DOS64\FAT.IFS` and `country 81, code page 437`.

## Steps

1. Type `NLSFUNC`, `CHCP 932` and `DIR *.TXT`: the screen lists `日本.TXT`, 7 bytes, where without the kernel's pairs
   it showed two replacement characters.
2. Type `T`: `TYPE 日本.TXT` shows `kanji`, the file found by its double-byte name; `ECHO made> 漢字.TXT` makes a file
   whose 8.3 name is `漢字.TXT`, and `DIR /X *.TXT` lists both.
3. `vm-power quit`. The disk holds the new entry's name in Shift-JIS: `8A BF 8E 9A` and `    TXT`:

   ```sh
   python3 -c "import sys; print(open(sys.argv[1], 'rb').read().find(b'\x8a\xbf\x8e\x9a    TXT') > 0)" \
       build/uefi-debug/lemu/m30-dbcs.img
   ```

   prints `True`.
4. Delete the disk: `tests/lemu/vms/clean.sh m30-dbcs.img`.
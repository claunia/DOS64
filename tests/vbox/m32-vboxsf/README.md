# M32: VirtualBox's shared folders

VBOXSF.IFS in a VirtualBox virtual machine of its own, `m32-vboxsf`, with two shared folders of the host: `Projects`
(auto-mount, mount point `P:`) and `ReadOnly` (read-only). This is not a LEMU scenario: LEMU's QEMU has no VirtualBox
VMM device, so VirtualBox 7.2 runs DOS64 itself, headless, driven by `VBoxManage` (`vm.sh`). No other virtual machine
of the host is touched; `vm.sh destroy` unregisters and deletes this one.

| File           | What it is                                                                                    |
|----------------|-----------------------------------------------------------------------------------------------|
| `vm.sh`        | Makes the folders, the disk and the virtual machine, starts it, types, reads the console      |
| `content.py`   | The folders' files: long names, accents and Japanese, names differing in case, a name DOS     |
|                | cannot take (`colon:and?.txt`), `large.bin` (3,000,000 bytes), `Many\` (120 entries), empty   |
| `serial.py`    | COM1, which VirtualBox makes a Unix socket: logged to `serial.log`, commands sent from a FIFO |
| `AUTOEXEC.BAT` | Runs `VBOXTEST.BAT` at start-up                                                               |
| `VBOXTEST.BAT` | The steps below, each through `RUN.BAT`                                                       |
| `RUN.BAT`      | Runs a command and copies its output and exit codes to AUX (COM1) between `$` lines           |

## Running it

```sh
cmake --build --preset uefi-debug --target images
export VBOX_DIR=/path/to/scratch/m32-vboxsf      # default: build/uefi-debug/vbox/m32-vboxsf
tests/vbox/m32-vboxsf/vm.sh content              # the host's folders
tests/vbox/m32-vboxsf/vm.sh disk                 # make-disk.sh's FAT disk, the batch files, converted to VDI
tests/vbox/m32-vboxsf/vm.sh create               # UEFI, SATA, COM1 a socket, no network, the two shared folders
tests/vbox/m32-vboxsf/vm.sh start
tests/vbox/m32-vboxsf/vm.sh wait "[vboxtest] done"
tests/vbox/m32-vboxsf/vm.sh results              # what each step printed, and its exit codes
tests/vbox/m32-vboxsf/vm.sh compare              # the host's side: PASS or FAIL lines
tests/vbox/m32-vboxsf/vm.sh type "dir X:\\"      # keys, through VBoxManage controlvm keyboardputstring
tests/vbox/m32-vboxsf/vm.sh screen               # the console, through the debug monitor's "screen"
tests/vbox/m32-vboxsf/vm.sh destroy
```

The batch runs once on a fresh disk: run `disk` again before another `start` (XCOPY asks before writing over the
`C:\From host` of an earlier run). F5 while DOS64 starts skips AUTOEXEC.BAT, for steps typed by hand
(`VBoxManage controlvm m32-vboxsf keyboardputscancode 3f bf`).

## The steps

1. `DEVLOAD C:\DOS64\VBOXSF.IFS`: `VBOXSF.IFS: VirtualBox 7.2.22's shared folders, for NET USE X: vboxsf://folder`.
2. `NET CONFIG` lists `VBOXSF.IFS: VirtualBox's shared folders` among the redirectors.
3. `NET VIEW vboxsf://`: `Projects  Disk  Mounted by itself on P:` and `ReadOnly  Disk  Read-only`.
4. `NET USE X: vboxsf://projects` (the folder's name in another case), then `NET USE` lists it.
5. `DIR X:\`, `DIR "X:\Sub Dir" /S`, `DIR X:\case`, `DIR X:\many /W`: long names as the host has them, `Café crème.txt`
   and `日本語.txt`, `NAME.TXT` beside `Name.txt`, `colon:and?.txt` shown as `COLON_~1.TXT`, 120 entries, dates of
   2026-12-24 12:00.
6. `TYPE` of a long name, of a path typed in other cases, and of `X:\case\name.txt`.
7. `COPY X:\large.bin C:\LARGE.BIN`, back to `X:\Copied back.bin`, and `FC /B` of the two: no differences.
8. `COPY C:\COMMAND.COM X:\`.
9. `XCOPY "X:\Sub Dir" "C:\From host" /S /E /I`, `DIR` of it, then `XCOPY "C:\From host" "X:\From DOS64" /S /E /I`.
10. `MD "X:\New folder made by DOS64"`, a note written into it, `REN`, `ATTRIB +R` (then `DEL` refuses it), `ATTRIB -R`,
    `DEL`, `RD`; `MD X:\TEMPDIR` and `RD X:\TEMPDIR`.
11. `NET USE R: vboxsf://readonly`, `TYPE "R:\Read me.txt"`, `COPY C:\COMMAND.COM R:\`: 0 files copied.
12. `NET USE R: /DELETE` and `NET USE X: /DELETE`: VBOXSF.IFS logs `vboxsf: vboxsf://projects detached`.

`vm.sh compare` then checks on the host: `Copied back.bin` is `large.bin`, `COMMAND.COM` is the staged one, `From
DOS64` is `Sub Dir` (`diff -r`), `Kept note.txt` holds `Written by DOS64.`, the folders DOS64 made and removed are gone,
and `ReadOnly` holds only `Read me.txt`.

## Result

Run on 2026-12-25 with VirtualBox 7.2.22 r175245 on CachyOS (Linux 7.3), the host's folders on tmpfs: every step as
above, and all seven checks of `compare` PASS. The files copied keep their times; files DOS64 creates are 0644 on the
host (its umask). By hand, with F5: E1000.SYS (Intel PRO/1000 MT Desktop) gets an address from VirtualBox's NAT, HDA.SYS
finds the Intel HD Audio controller, and the xHCI controller is found, all beside VBOXSF.IFS. PCNET.SYS, with
VirtualBox's default PCnet-FAST III, stopped DOS64 when it loaded, with VBOXSF.IFS loaded or not; since its fix it
gets an address, and PING and a WGET of 3,000,000 bytes from the host work through it.
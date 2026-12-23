# M20: system calls for games, ports and TSRs

In the disk variant, `tests/lemu/vms/run-vm.sh disk`, with the test programs of `C:\TESTS`.

1. **Key events (D252).** `C:\TESTS\KEYS` puts the keyboard in key event mode and writes `KEYS: ready` to COM1, then
   a line for each event until Esc is released. With LEMU's `key` tool, `a`, `shift-a`, `up`, `ctrl-alt-x`, `pause`,
   `f1` and `esc` give, Num Lock being on (`0020`):

       KEYS: key 1e down word 1e61 shifts 0020
       KEYS: key 1e up word 0000 shifts 0020
       KEYS: key 2a down word 0000 shifts 0022
       KEYS: key 1e down word 1e41 shifts 0022
       KEYS: key 1e up word 0000 shifts 0022
       KEYS: key 2a up word 0000 shifts 0020
       KEYS: key c8 down word 48e0 shifts 0020
       KEYS: key c8 up word 0000 shifts 0020
       KEYS: key 1d down word 0000 shifts 0124
       KEYS: key 38 down word 0000 shifts 032c
       KEYS: key 2d down word 2d00 shifts 032c
       KEYS: key 2d up word 0000 shifts 032c
       KEYS: key 38 up word 0000 shifts 0124
       KEYS: key 1d up word 0000 shifts 0020
       KEYS: key c5 down word 0000 shifts 0020
       KEYS: key 3b down word 3b00 shifts 0020
       KEYS: key 3b up word 0000 shifts 0020
       KEYS: key 01 down word 011b shifts 0020
       KEYS: key 01 up word 0000 shifts 0020
       KEYS: done

   Each key's press and release come with its scan code, the E0 keys with 0x80 added (`c8`, the up arrow); the press
   carries the key word the layout gave, with Shift's (`1e41`) and Alt's (`2d00`); the shift state has the Ctrl and
   Alt keys that are down (`0100`, `0200`); Pause is a key that holds nothing up, with no release, as the keyboard
   sends none. A key held with `key`'s `hold-ms` long enough gives `repeat` lines between its `down` and its `up`.
   Back at the prompt, `ECHO %?` shows 19, the events it counted, and the keyboard types as before.

2. **Two roles joined by pipes (D253).** `C:\TESTS\PIPES` runs a sender and a receiver as two of its threads, with a
   pipe of 8 KiB from the first to the second and one back: the sender reads `C:\DOS64.SYS` in blocks of 30000 bytes
   and writes them, the receiver sums what it reads and sends back the count and the sum. AUX shows
   `PIPES.EXE: all passed, <bytes> bytes in <turns> turns`, the turns being the times the receiver found the pipe
   empty and the sender had to run, some three hundred for the kernel's 2.5 MB. `C:\TESTS\THREADS` still passes.

3. **A TSR serves TCP from its hooks.** SERVER.EXE (D157) is that TSR: it listens and talks on non-blocking sockets
   from its timer and idle hooks, which run in the console's waits and at the end of each system call (D156). With
   `tests/lemu/m15-network/make-server-ini.py`'s `SERVER.INI` in `C:\DOS64` and a 2 MB `C:\SHARE\BIG.BIN`, on a copy
   of the image with a virtio card and `hostfwd=tcp:127.0.0.1:4450-:445`: `DEVLOAD C:\DOS64\VIRTIO.SYS`, then
   `SERVER`, which stays resident and gives the prompt back. While `FOR %I IN (1 2 3 4 5 6 7 8) DO DIR C:\DOS64 /W >
   NUL` runs at it, `smbclient //127.0.0.1/SHARE -p 4450 -U 'dos64%Dos64Test!'` lists the share and `put` and `get`
   the file with the same MD5, and the prompt comes back after the loop. With KVM the transfers go at some 40 MB/s;
   in LEMU's QEMU, which has no KVM, give smbclient `-t 200`, as they take longer than its 20 seconds.

Last run on 2026-12-20, in LEMU's QEMU: as written.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`: the copy of the image of step 3.
After a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh <the copy>
```
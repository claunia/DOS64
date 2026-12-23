# M12: the VDM

Runs DOS programs from the DOS64 prompt in the VDM: the demos in `C:\DEMOS` (Turbo C 2.01 and Wolfenstein 3D) and
DEBUG's 16-bit mode, and checks the milestone's exit criteria on the way. A text-mode program's output must appear in
the console where the cursor was, with no mode change or clearing; a graphics program runs full screen; each returns
to the prompt with its return code in `%?`. The games the tester supplies have their own scenario, in
[GAMES.md](GAMES.md).

## Setup

Build the `uefi-debug` images; the demos are on them. Use LEMU's QEMU (`LEMU_QEMU`, docs/TESTING.md), which runs
without KVM: the VDM takes several seconds to start a program, so give each wait a minute or two.

## Hints

- **Reading the console:** DOS programs in text mode draw into DOS64's console, so the debug monitor's `screen` command
  on COM1 reads them too: `serial-write` `screen\r`, then `serial-expect` `\[monitor\] screen end`. The checks below
  quote its `[screen]` lines.
- **Keys:** Wolfenstein 3D's menus act for as long as a key is down: press with `key`'s default `hold-ms`, one key at
  a time or with `delay-ms` of 500 or more. Keys typed before a program has started are kept for it (D097).
- **Waiting:** wait with `wait-screen` `change-then-stable`; where something blinks or moves (Turbo C's "Press any
  key", Wolfenstein 3D's menu pointer and status face) add `ignore-animation`.

## Steps

1. Start the VM: `tests/lemu/vms/run-vm.sh disk -S &`, `vm-wait` until `dos64-disk` is up, `vm-power resume`, and
   `serial-expect` `DOS64: shell ready`.
2. **Turbo C's integrated environment.**
   1. `type-text` `CD \DEMOS\TC\n` and `TC HELLO.C\n`: the blue editor fills the screen with HELLO.C. The screen dump
      shows `File   Edit   Run   Compile   Project   Options   Debug   Break/watch` on its first row and
      `printf("Hello, world\n");` in the editor.
   2. `key` `f9` builds it: a box shows `Linking` with `EXE file : HELLO.EXE`, `Errors: 0`, and `Success : Press any
      key`. `key` `spc`.
   3. `key` `ctrl-f9` runs it, and `key` `alt-f5` shows the screen it wrote on: the DOS64 console as it was, with
      `Hello, world` under `C:\DEMOS\TC>TC HELLO.C`. `key` `spc` returns to the editor.
   4. `key` `alt-x` quits: the console shows the prompt `C:\DEMOS\TC>` under `Hello, world`, with nothing else changed.
3. **Turbo C's command line compiler, and the exit criteria.** `type-text` `DEL HELLO.EXE\n`,
   `PATH %PATH%;C:\DEMOS\TC\n` (TCC runs TLINK through the PATH, as on DOS), `TCC HELLO.C\n`, then `HELLO\n` and
   `ECHO %?\n`. The screen dump shows, in order:

   ```
   [screen] C:\DEMOS\TC>TCC HELLO.C
   [screen] Turbo C  Version 2.01  Copyright (c) 1987, 1988 Borland International
   [screen] hello.c:
   [screen] Turbo Link  Version 2.0  Copyright (c) 1987, 1988 Borland International
   [screen]
   [screen]         Available memory 447054
   [screen] C:\DEMOS\TC>HELLO
   [screen] Hello, world
   [screen] C:\DEMOS\TC>ECHO %?
   [screen] 13
   ```

   HELLO is a 16-bit program: its output follows the command in the console's text, with no mode change, and its
   return code is 13, what `printf` returned, as HELLO.C's `main` returns nothing.
4. **Wolfenstein 3D, full screen.**
   1. `type-text` `CD \DEMOS\WOLF3D\n` and `WOLF3D\n`: the signon screen fills the display in 4:3, with
      `AVAILABLE MEMORY` all green, `MOUSE` and `SOUND BLASTER` lit, and `Press a key`.
   2. `key` `spc` three times, waiting after each: the PC-13 rating, the title picture, then the `Options` menu. On a
      first run the pointer is on `Read This!`: `key` `up` five times (Save Game is skipped) to `New Game`.
   3. `key` `ret` three times, waiting after each: `Which episode to play?`, `How tough are you?`, then the game:
      floor 1, score 0, 3 lives, 100% health, 8 rounds, a door ahead.
   4. `key` `up` with `hold-ms` 2000 walks to the door; `key` `spc` opens it onto the next room.
   5. `key` `f10`, then `key` `y`: the game's exit screen, `Thanks for playing Wolfenstein 3-D (tm)`, in text mode,
      with the prompt `C:\DEMOS\WOLF3D>` on its last row.
5. **DEBUG's 16-bit mode.** `type-text` `CLS\n`, `DEBUG /16\n`, `A 100\n`, `MOV AX,1234\n`, `INT 3\n`, `\n`,
   `G =100\n`, `Q\n` and `ECHO %?\n`, all at once. The screen dump shows FreeDOS DEBUG assembling at `0100` and
   `0103`, `Unexpected breakpoint interrupt`, `AX=1234` and `IP=0104`, then `-Q`, the prompt, and `0` from ECHO.
6. **The VDM's settings for CONFIGURE.** `type-text` `C:\DOS64\VDM\VDM /SETTINGS C:\VDMSET.TXT\n`; once the prompt is
   back, `vm-power quit`. Take the file out of the disk, one made by `tests/lemu/vms/make-disk.sh disk.img` and started
   with `DISK_IMAGE=disk.img`, with `mcopy -i disk.img@@1048576 ::VDMSET.TXT`, and compare it with
   `tools/vdm/settings.txt`, its line ends aside: they must not differ. When they do, as after DOSBox Staging is
   updated, the listing goes in `tools/vdm/settings.txt` and `tools/vdm/gen_settings.py` makes CONFIGURE's table again
   from it.

## Expected result

Every check passes. The images the steps leave changed (HELLO.OBJ, HELLO.EXE, Wolfenstein 3D's settings) are made
afresh by the next build.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`, the disk of step 6. After a failure,
keep them to examine.

```sh
tests/lemu/vms/clean.sh disk.img
```
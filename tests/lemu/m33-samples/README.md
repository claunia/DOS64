# M33: the SDK's samples

Each section of M33's samples has a script here that builds its samples in `\DEV\SAMPLES` with `MAKE` and `NINJA` on
DOS64, runs each, and checks its output or its screen. They run without a person, in QEMU with KVM and `-cpu host`
(LEMU's QEMU when `LEMU_QEMU` is set; `ACCEL="-accel tcg"` without KVM, which makes clang about ten times slower), and
exit with the number of checks that failed. They need a build with the self-hosted SDK in `\DEV` (`DOS64_BUILD_LLVM`
and `DOS64_IMAGE_DEV`, both on by default); `BUILD` names another build directory whose staged tree and `mkimage` to
use, such as the main checkout's when a worktree was configured without LLVM. The samples' sources come from the tree
the script is in, put in `\DEV\SAMPLES` over those staged.

## Console, keyboard and mouse: `console.sh`

```sh
tests/lemu/m33-samples/console.sh
```

It boots a FAT disk of the build's staged tree whose `AUTOEXEC.BAT` builds `KEYS`, `TEXTUI`, `FONT`, `TERMINAL`,
`EDITOR`, `MOUSE` and `CHASER` with `MAKE`, deletes them and builds them again with `NINJA`, runs `NINJA` a second
time, then runs each in turn and switches off. The script presses keys and moves the mouse through QEMU's monitor
(`sendkey`, `mouse_move`, `mouse_button`), reads the text screen with the debug monitor's `screen` command on COM1, and
takes the graphics screens with the monitor's `screendump`, whose pixels it counts. COM2 is joined to `modem.sh`, a
Hayes modem on the host's side, which echoes commands, answers `ATZ` and `ATH0` with `OK` and `ATDT` with `CONNECT`
and a greeting, echoes data back online, and keeps what it received in `modem.log`.

1. `MAKE` runs clang on each of the seven and ends with code 0, without warnings; `NINJA` builds them again, and a
   second `NINJA` says `ninja: no work to do.`
2. `KEYS`: `A` shows `1E pressed 1E61 a` and its release, Shift+B `LShift` in the shift state, Right its `E0` prefix;
   Esc twice ends it.
3. `TEXTUI`: the 16 backgrounds, the scrolling window and the block cursor, then 43 and 50 rows (the debug monitor
   reads the screen as 80x43 and 80x50), and 25 rows again at the end.
4. `FONT`: the screen taken at each step: the bold font changes the characters' pixels, the picture changes those of
   its eight characters, and the font put back gives the very pixels the first screen had.
5. `TERMINAL COM2 19200 /P:E /D:8 /S:2 /F:RTS`: its status row shows `COM2 19200 E82 RTS/CTS` and the modem's lines;
   Alt+I sends `ATZ` (`OK`), Alt+D asks for a number and dials `ATDT5551234` (`CONNECT 19200` and the greeting), a
   line typed comes back, Alt+B sends a break, Alt+S goes to 38400, Alt+H sends `+++` and `ATH0` (`OK`), and Alt+X
   ends. The modem received each of them, and `MODE COM2` shows the same settings after `TERMINAL` as before it.
6. `EDITOR C:\M33.TXT`: a new file, three lines typed, Ctrl+Home and a word inserted, Up, Down and End moving the
   cursor, a click with the mouse at the bottom right putting it on the last line's column 80, `!` typed there, F2
   saving three lines, and Esc ending; `TYPE` shows the file with the three lines.
7. `MOUSE`: a move and a click show mickeys, the handler's moves and one click; `+` and `-` set the speed to 60 and 40,
   `C` changes the text cursor twice; `G` goes to the graphics mode, where the left button held while the mouse moves
   draws yellow pixels; a key comes back to the text screen, and Esc ends.
8. `CHASER`: the mouse moved to the left edge, then to the right one: the cat, its orange pixels counted, is drawn in
   the left quarter of the screen, then in the right one; four seconds later its second row says it sleeps; a key
   ends it.
9. Nothing faults.

Every screen read is kept in `screens.log`. With `SHOTS` set to a directory, the graphics screens are copied there as
PNG files. Once every check has passed, the script deletes its disks in `build/<preset>/lemu/m33-console` and keeps
`serial.log`, `modem.log` and `screens.log` there; after a failure, they stay, to be examined.

## Video and graphics: `video.sh`

    DEV_DIR=<a staged \DEV with BIN\CLANG.EXE> tests/lemu/m33-samples/video.sh

`DEV_DIR` defaults to this build's `stage/DEV`, which has the tools only in a build with `DOS64_BUILD_LLVM`; another
checkout's staged `\DEV` serves as well, as the samples' sources and build files come from this build. The script
takes the screen through QEMU's monitor (`screendump`), measures its colours with Python, and drives the samples with
`sendkey`, `mouse_move` and `mouse_button`:

1. **Built.** `MAKE` and then `NINJA`, each after the ten programs were deleted, make `MODES`, `GRDEMO`, `CHARTS`,
   `MANDEL`, `NATIVE`, `PLASMA`, `FIRE`, `EDID`, `SORTDEMO` and `LIFE`.
2. **EDID** shows the maker's code and product, the timings with their pixel clocks, and with `/D` the bytes, from
   `00 FF FF FF FF FF FF 00`. **MODES** lists mode 13h as 320x200 of 256 colours, and the display's own mode, 0200h.
3. **MODES /T** sets every mode in turn, each screen with the frame it draws, ten modes at least.
4. **GRDEMO** draws in twenty colours at least; its star is flood filled in light magenta and the ellipse around it
   in blue.
5. **CHARTS** draws the bars, lines and slices of its three products in light red, light green and light blue.
6. **MANDEL** draws the set in sixty colours at least, which cycle from one screen to the next; Space stops them, and a
   click of the left button zooms in, the picture changing.
7. **NATIVE**, **PLASMA** and **FIRE** move from one screen to the next; NATIVE draws its squares, PLASMA a hundred
   colours at least, and FIRE red and yellow flames.
8. **SORTDEMO** starts with its bars shuffled, and Q's quick sort leaves them in order, each one longer than the one
   above. Its tones, taken from the PC speaker while it sorts (`wavcapture`), stay between 100 and 500 Hz.
9. **LIFE**'s generations go by; C clears the board, Space stops it, and a drag with the left button sets cells.
10. Each graphical sample ends with code 0.

The screens stay in `build/<preset>/lemu/m33-video/screens`, as PPM files, with `serial.log`.

Last run on 2026-12-25, in LEMU's QEMU with KVM: all 46 checks as written. OVMF gives no EDID for QEMU's VGA, so EDID
says so there; its decoding was checked on the EDIDs of two monitors, against edid-decode. SORTDEMO's tones measured
195 to 470 Hz.

## Sound, joysticks and other devices: `sound.sh`

```sh
tests/lemu/m33-samples/sound.sh
```

It boots a FAT disk of `tests/lemu/vms/make-disk.sh` with an Intel HDA card, whose sound QEMU writes to a WAV file, an
AC97 card whose input records silence, as the WAV backend records nothing, an xHCI controller with a hub, a USB keyboard
on the hub's first port and a tablet, and no Bluetooth controller; its `AUTOEXEC.BAT` writes what it does to COM1 and
switches off with the `power` sample. A build without `DOS64_BUILD_LLVM` has no clang in `\DEV`: `DEV_DIR` names a
staged `\DEV` that has it, as another build's `build/uefi-debug/stage/DEV`, whose tools go on the disk beside the
build's samples. KVM makes it take about two minutes; `ACCEL='-accel tcg'` runs it without, far slower.

In `\DEV\SAMPLES`, after `\DEV\DEVVARS`, it deletes the section's thirteen programs, builds them with `MAKE`, which a
second time finds them up to date, deletes them again and builds them with `NINJA`, which a second time has no work to
do, without a warning. Then it runs each, its output on COM1, the keys sent through QEMU's monitor:

1. `DEVICES`: the HDA card, which plays by default, and the AC97 card, each with its rate, the stream formats it takes
   and its volumes; `/V:0,MASTER,90,80` sets the HDA card's master volume, `/I:1` makes the AC97 card the input, and a
   wrong switch shows the usage.
2. `C:\DEV\SAMPLES\BEEP\BEEP.EXE 400 300`, by its full name, as `BEEP` is COMMAND's own: a tone of 400 Hz.
3. `TONE`: a sine wave at 400 Hz; Up raises it a semitone to 423.8 Hz, `2` makes it a square wave, Space a triangle,
   Page Down an octave lower, 211.9 Hz, and Esc ends it.
4. `WAVPLAY C:\T400.WAV`, a second of 400 Hz made by the script: its format, and played to the end.
5. `WAVREC C:\REC.WAV 2` records two seconds from the AC97 card, which `WAVPLAY` reads back.
6. `PIANO`: Z, N and Q, each held half a second, play C4, A4 and C5; Esc ends it.
7. `JOYSTICK /L` and `JOYSTICK`: no joystick or gamepad, as QEMU has none to give the VM; a key shows the screen that
   asks for one, and a key ends it.
8. `USBDEVS`: the hub, class 09, on a port of the root hub, the keyboard on its first port and the HID interfaces;
   `USBDEVS /W` lists them again when the script plugs a mouse into the hub's second port, and again when it pulls it
   out.
9. `PCIDEVS`: the HDA controller named from `SYSINFO.IDS`, the classes' names, the BARs and the interrupts.
10. `BTDEVS` and `BTDEVS /S:2`: no Bluetooth controller.
11. `POWER`, `POWER /S:4` and `POWER /S:3`: the power source and the setting changed; at the end `POWER /OFF`.
12. `UEFIVARS`: the variables, `BootOrder` with its boot entries' descriptions, and `UEFIVARS Lang`.
13. `SMBIOS /A`: QEMU's system, BIOS, processor and memory, and each structure.

Then the sound: QEMU's WAV file must hold 400 Hz for two seconds or more, from `BEEP`, `TONE` and `WAVPLAY`, and TONE's
423.8 and 211.9 Hz. Once every check has passed, the disk goes, and `serial.log` and `audio.wav` stay in
`build/uefi-debug/lemu/m33-sound`. Not checked: a joystick's axes and buttons as they move, as QEMU has no USB joystick
and the host's devices are left alone, and a Bluetooth device's battery level, which DOS64 does not tell.
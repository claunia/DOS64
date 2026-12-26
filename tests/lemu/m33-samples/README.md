# M33: the SDK's samples

Each section of M33's samples has a script here that builds its samples in `\DEV\SAMPLES` with `MAKE` and `NINJA` on
DOS64, runs each, and checks its output or its screen. They run without a person, in QEMU with KVM and `-cpu host`
(LEMU's QEMU when `LEMU_QEMU` is set; `ACCEL="-accel tcg"` without KVM, which makes clang about ten times slower), and
exit with the number of checks that failed. They need a build with the self-hosted SDK in `\DEV` (`DOS64_BUILD_LLVM`
and `DOS64_IMAGE_DEV`, both on by default); `BUILD` names another build directory whose staged tree and `mkimage` to
use, such as the main checkout's when a worktree was configured without LLVM. The samples' sources come from the tree
the script is in, put in `\DEV\SAMPLES` over those staged.

## Every sample: `all.sh`

```sh
tests/lemu/m33-samples/all.sh
```

First, on the host, every directory of `sdk/samples` must have an output in the MAKEFILE's `all` and in `build.ninja`'s
`all`. Then it boots a FAT disk of `tests/lemu/vms/make-disk.sh` whose `AUTOEXEC.BAT`, in `\DEV\SAMPLES` after
`DEVVARS`, runs `MAKE CLEAN` and `MAKE`, which must build every output, `MAKE` again, which must have nothing to do,
`NINJA -t clean` and `NINJA`, which must build every output, and `NINJA` again, which must have no work to do; the log
must hold no warning and no error. Last, it runs the six sections' scripts below in turn, which run each sample and
check it. It prints a line for each check and each section and exits with the number that failed. `SECTIONS` chooses
the sections (empty for none). It needs a build with `DOS64_BUILD_LLVM`.

## Programs, files and the system: `progs.sh`

```sh
BUILD=/home/user/dos64/build/uefi-debug tests/lemu/m33-samples/progs.sh
```

It runs with TCG by default (`ACCEL='-accel kvm -cpu host'` where KVM works), puts the build's own staged samples on
the disk with `\DEV`'s tools, headers and libraries from `BUILD`'s staged `\DEV` (or `DEV`), and prints PASS or FAIL.
The disk has an empty CD-ROM drive, E:, and a USB flash drive of 16 MiB, D:. `AUTOEXEC.BAT`, its output on COM1, deletes
the section's programs and builds them with `MAKE`, then runs:

1. `ARGS one "two words" *.C /X` in `ARGS`: the words as C splits them, and `*.C` expanded to `ARGS.C`.
2. `CHILD`: `SET` shows the child's own environment; `CHILD /UPPER`, run with its standard handles in files, copies
   `CHILD.IN` to `CHILD.OUT` in capitals, writes `copied 3 lines` to `CHILD.ERR`, and ends normally with code 7.
3. `CTRLC E:`: "Not ready reading drive E", answered by the program, Retry twice and then Fail; the host sends Ctrl+C
   twice, each caught and ignored, then Esc, and the `atexit` handlers run after `main` returns. `CTRLC` again: Ctrl+C,
   Ctrl+Break and Ctrl+C, the third ending it with `exit(3)`, its `atexit` handlers running and `ERRORLEVEL` 3.
4. `FILELIST DLL`: the directory with long and short names.
5. `TREE.EXE C:\DEV` in `TREE`, typed with its extension, as COMMAND.COM has a `TREE` command of its own: the host
   presses Down twice, Right to open `INCLUDE`, and Down, takes a screenshot, and presses Enter, which writes
   `C:\DEV\INCLUDE\` and the directory chosen.
6. `FILEIO`: its child, with the inherited handle, meets the parent's lock (error 33) and sharing mode (error 32), opens
   the file to read with a handle of its own, and writes a line that moves the shared position to the file's end, 163.
7. `COUNTRY.EXE` and `COUNTRY.EXE 49` in `COUNTRY`, for the same reason: the formats, upper case and sorting of
   countries 1 and 49.
8. `SYSCONF`: the version, the processor, the memory, the modules and `CONFIG.SYS`'s values.
9. `DLL`: `DLLDEMO.DLL`'s entry point before `main` and after it, the function of ordinal 2, and the data shared both
   ways: the program's total of 35 and the DLL's count of 100, set by the program.
10. `SIEVE 8191 1000`, then `ALARM +3 ...`: three seconds later its message, its box in a screenshot, and a key from the
    host; `BIGCLOCK`, in a screenshot, ended by a key.
11. `DRIVES`, then `DRIVES /E` on D: to H:, which removes the USB flash drive safely, and `DRIVES` again.
12. The programs deleted and built again with `NINJA`, and `DLL` run again.

The script checks that `MAKE` and `NINJA` built every program and the DLL, and each sample's output. After a pass its
disks are deleted; the log, `build/<preset>/lemu/m33-progs.log`, and the screenshots `m33-progs-tree.png`,
`m33-progs-alarm.png` and `m33-progs-bigclock.png` stay.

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
and the host's devices are left alone, and a Bluetooth device's battery level, as QEMU has no Bluetooth controller.

## Network, TSRs and drivers: `netdrv.sh`

RESOLVE, PING, TCPECHO, UDPECHO, HTTPGET, CHAT, NETUSE and SNIFFER; TSRCLOCK, SNAP, SERVICE and CALLER, TIMER.SYS and
TIMER, and RAMDISK.SYS.

`netdrv.sh` boots a FAT disk of DOS64 made by `tests/lemu/vms/make-disk.sh`, with the self-hosted SDK in `\DEV`
(`DEV_DIR` names a staged `\DEV` with clang when the preset was built without the self-hosted LLVM) and the samples'
sources from the tree, with KVM by default (`ACCEL`). Unlike the others, it prints PASS or FAIL and exits with 0 or 1,
and its QEMU is LEMU's by default (`QEMU`). The VM has two network cards: a virtio-net on QEMU's user
network, by DHCP, and an e1000 on a QEMU multicast socket, 192.168.77.10 by `NET.CFG`, whose other computer,
192.168.77.20, is `netdrv-host.py`. The host serves, on unprivileged ports of 127.0.0.1 and without root, an echo on TCP
and UDP, a page over HTTP, a page over HTTPS whose certificate a test CA signed (`start-tls-server.sh`) and a share with
Samba (`start-samba.sh`, reached as `\\10.0.2.100\share`). `CONFIG.SYS` loads VIRTIO.SYS, E1000.SYS, SMB.IFS and
`RAMDISK.SYS 4096`. `AUTOEXEC.BAT`, its output on COM1:

1. Deletes the programs, builds them with `MAKE`, four to a line, and again: each is up to date. Deletes them, builds
   them with `NINJA`, and again: no work to do.
2. `RESOLVE dns.google 8.8.8.8`: the interfaces, their routes and DNS server, both names' addresses, and the addresses'
   names, `dns.google`, from their PTR records (the Internet's DNS).
3. `PING 10.0.2.2 3`: three replies, none lost.
4. `TCPECHO` and `UDPECHO` to the host's echo; then each as a server on port 7, to which `netdrv-host.py` connects three
   clients at once through QEMU's forwards, then presses Enter through QEMU's monitor.
5. `HTTPGET` of the host's page over HTTP; over HTTPS from the host, which it refuses, describing the certificate,
   `CN=dos64test.local`; and of `https://www.freedos.org/` (the Internet), saved to a file.
6. `NETUSE \\10.0.2.100\share user Dos64Test!`: the drive mapped, listed, a file written, read back and deleted, the
   share's `Long file name.txt` listed, and the drive dropped.
7. `SNIFFER 1 /N:8 /T:30` on the e1000, while `netdrv-host.py` broadcasts an ARP question, an ICMP echo request, a TCP
   SYN and a UDP datagram: each decoded.
8. `CHAT ALICE /T:30`: `netdrv-host.py`, as BOB, hears its hello, answers and says a line, which CHAT shows; it types
   `hi bob` and `/who` through the monitor, and gets ALICE's line and her goodbye.
9. `TSRCLOCK`, `SNAP`, then Shift+F12 through the monitor: `SNAP0001.TXT` holds the screen, with TSRCLOCK's time in its
   first row. Both are run again, and unload.
10. `SERVICE` twice (the second finds it loaded), `CALLER first note`, `CALLER second note` (two notes), `CALLER /U`
    (unloaded), `CALLER` (not loaded).
11. `DEVLOAD CHARDEV\TIMER.SYS`, `CHARDEV\TIMER`: its status through its IOCTLs, running, with one reader, then a wait
    of 250 ms timed by `TIMER$`, and 100 ms stopped, through which it stands still; `TYPE TIMER$`; `CHARDEV\TIMER
    5000000`, which sets it; `CHARDEV\TIMER /STOP` and `/START`, the second of which finds it stopped.
12. The RAM disk of `CONFIG.SYS`, D:, FAT16 of 4096 KB, takes a file; `DEVLOAD RAMDISK\RAMDISK.SYS 1024` adds E:,
    FAT12, which takes one too, after `DEVLOAD RAMDISK\RAMDISK.SYS /X`, which it refuses. `REBOOT /P`.

The script checks each step in the log and in what `netdrv-host.py` saw, and prints PASS or FAIL. `SKIP_BUILD=1`
leaves out step 1, running the programs built on the host, to check them quickly.

## Games and C++: `games.sh`

```sh
ACCEL='-accel tcg' tests/lemu/m33-samples/games.sh
```

It boots a FAT disk of `tests/lemu/vms/make-disk.sh` with an Intel HDA card, whose sound QEMU writes to a WAV file, and
an `AUTOEXEC.BAT` that loads `HDA.SYS`, writes what it does to COM1 and switches off. In `\DEV\SAMPLES`, after
`\DEV\DEVVARS`, it deletes `SNAKE.EXE`, `DICE.EXE`, `GALLERY.EXE` and `CPPDEMO.EXE`, builds them with `MAKE`,
deletes them again and builds them with `NINJA`, then runs each, its output on COM1. The script plays the games with
keys and the mouse sent through QEMU's monitor, takes the graphics screens with `screendump` and reads the text screen
through the kernel's debug monitor:

1. `CPPDEMO`: its seven parts, every check passed, a class's name from `typeid`, and exit code 0.
2. `SNAKE`: the walls, the snake and the food on the screen, the snake waiting; Up starts it upwards, it runs into the
   top wall and the game ends, its message on the screen; Enter plays again, and Right with Space held for 1.4 seconds
   makes the snake run into the right wall, which it would take 2.5 seconds to walk to; Esc ends it and it writes its
   score.
3. `DICE 7`: the dice and the sheet; Space rolls, `1` holds the first die, a click on the second holds it too, Enter
   scores the first row and the second round starts; Esc ends it and it writes its points after one round.
4. `GALLERY`: the targets, the sight and the grass; three clicks are three shots, which it writes when Esc ends it.

Then the sound: the WAV file's loud parts, in windows of 20 ms, must be ten or more, and their median pitch, from how
often they cross zero, under 500 Hz, as the games' sounds are low. The joystick of `GALLERY` is not checked: QEMU has
no joystick to give the VM.

| Run                        | Result |
|----------------------------|--------|
| TCG, 2026-12-25            | PASS   |
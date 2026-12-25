# M33: the SDK's samples

Each section of M33's samples has its script here, which builds its samples in `\DEV\SAMPLES` on DOS64 with `MAKE` and
`NINJA`, runs them and checks their output or their screen. Each runs without a person, on the `uefi-debug` images
built with `\DEV`'s clang, in LEMU's QEMU when `LEMU_QEMU` is set, and exits with the number of checks that failed.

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
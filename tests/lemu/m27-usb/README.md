# M27: more USB devices

## USB Attached SCSI
 `uas.sh` runs by itself, without the LEMU MCP tools, as `tests/lemu/m19-speed/bench.sh` does: it boots a FAT disk made
by `tests/lemu/vms/make-disk.sh` with an `AUTOEXEC.BAT` that writes what it does to COM1, drives QEMU's monitor to
unplug and plug a disk,
prints the log and a PASS or FAIL line for each check, and exits with the number that failed.

    tests/lemu/m27-usb/uas.sh

QEMU's `usb-uas` is a UAS disk with a SCSI bus behind it; each disk here has two units (`scsi-hd` at LUN 0 and 1),
made by `make-disks.sh`: FAT32 and exFAT on the one on `qemu-xhci`, a USB 3 port, where it uses streams; FAT16 and
exFAT on the one on `usb-ehci`, USB 2, where it has none and says with read ready and write ready IUs when the data
moves. A Bulk-Only `usb-storage` disk on a second xHCI controller is beside them for the times.

1. **UAS starts.** The log shows `xhci0:1: USB Attached SCSI, streams` and `ehci0:1: USB Attached SCSI`, and each
   disk's two units from REPORT LUNS: D: (FAT32) and E: (exFAT) on USB 3, F: the Bulk-Only disk, G: (FAT16) and H:
   (exFAT) on USB 2.
2. **Reading and writing.** On each drive `TYPE HELLO.TXT` (the FAT ones), `COPY` of a 32 MB file of random bytes
   there and back to `NUL`, timed, `FC /B` against the original (`no differences encountered`), `DIR` and `CHKDSK`
   with no errors.
3. **Unplugged and plugged in.** `device_del` takes the USB 3 disk away: the log shows `xhci0:1 disconnected` and
   `usb0: removed`, `usb1: removed`. A new `usb-uas` with the same files is added and attached (`qom-set ...
   attached true`, as a `usb-uas` added later waits for its units); it comes up with streams again, and `TYPE` and
   `FC /B` on D: and E: and `CHKDSK E:` find everything as it was.
4. **No timeouts.** No command times out, so no ABORT TASK is sent.

For a manual run with the LEMU MCP tools, `tests/lemu/vms/run-vm.sh uas` starts the same two UAS disks.

What QEMU cannot show: a disk with Bulk-Only in setting 0 and UAS in setting 1, and the fallback to Bulk-Only when
UAS does not start (QEMU's `usb-uas` has UAS alone: on `qemu-xhci,streams=off` the log says `no streams for UAS`
and `USB Attached SCSI does not start`, and the interface is left without a driver), the task management functions
of a command that does not end, and the list of devices whose UAS does not work, empty for now. They wait for a real
UAS enclosure.

Last run on 2026-12-21, in LEMU's QEMU with KVM: all four as written. Copying the 32 MB file took 0.46 s to the USB 3
UAS disk's FAT32 drive and 0.20 s to its exFAT one, 0.52 s to the Bulk-Only disk's FAT32 drive, 1.81 s and 1.48 s
to the USB 2 UAS drives.

## Joysticks and gamepads

`joystick.sh` runs by itself as `uas.sh` does. Without a gamepad, it checks what has no device: JOYSTICK's list, its
`/?` and its errors, the joystick system calls through `JOYSTICK /LOAD`, which sets 16 calibrations from a
`JOYSTICK.INI` of 17 devices and is refused the 17th, and the VDM's game port, read by `\TESTS\JOYPORT.COM`: port 201h
reads FFh and its axes never drop (`COUNTS=2000 2000 2000 2000`), and INT 15h AH=84h sets the carry, with AL=F0h for
the buttons.

    tests/lemu/m27-usb/joystick.sh

QEMU emulates no gamepad, so a real one is passed through from the host with `JOY_USB`, its vendor and product as
`lsusb` shows them. The user running QEMU must be able to write the device's node (as root, `setfacl -m
u:<user>:rw /dev/bus/usb/<bus>/<device>`), and QEMU needs libusb (see `tests/lemu/vms/run-vm.sh`'s `USB_HOST`):

    JOY_USB=045e:028e QEMU=$HOME/Development/lemu/build-x86_64/qemu-system-x86_64 tests/lemu/m27-usb/joystick.sh

Then the kernel log shows `[joystick] 0: <name> (<vendor>:<product>), ...`, JOYSTICK lists it, port 201h's first two
axes drop after a count that follows the stick, and INT 15h AH=84h clears the carry.

Moving a DOS game's player is checked by hand, with the LEMU MCP tools, as nothing moves the stick for the script:

1. Start the VM with the gamepad: `USB_HOST=045e:028e LEMU_QEMU=... tests/lemu/vms/run-vm.sh disk -S &`, and press
   Enter at the start-up menu.
2. `JOYSTICK`: the gamepad is listed. `JOYSTICK 1`: each axis's bar follows its stick or trigger, the hat names the
   directional pad's direction, and the buttons held are shown by number; a key ends it.
3. `JOYSTICK 1 /C`: let go, press a key, move every stick and trigger to its ends, press a key. The axes are
   calibrated and kept in `\DOS64\JOYSTICK.INI`; `JOYSTICK 1` shows each stick at 0 at rest and at -32767 and 32767
   at its ends.
4. `\TESTS\JOYPORT L`: the counts of axes 1 and 2 follow the left stick, and axes 3 and 4 the right one; AL's bits 4
   and 5 clear while A and B are held. A key ends it.
5. A DOS game that takes a joystick, such as Wolfenstein 3D in `C:\DEMOS`: choose the joystick in its control
   menu, calibrate it as it asks, and the player moves and fires with the gamepad.

Gamepads to try: an Xbox 360 controller or one of its many copies (`045e:028e`), for the Xbox 360 protocol; an Xbox
One or Xbox Series controller (`045e:02ea`, `045e:0b12`), for GIP; and a HID gamepad, such as a DualShock 4
(`054c:05c4` or `054c:09cc`), a DualSense (`054c:0ce6`), a Logitech F310 in its DirectInput mode (`046d:c216`) or any
cheap PC gamepad.

## Graphics tablets

QEMU's `usb-wacom-tablet` is a Wacom PenPartner (056A:0000). It comes up as a boot mouse and speaks Wacom's own
protocol once told to; LEMU's pointer tools drive it, the left button being the pen's tip at half pressure and the
right its barrel's button. Start the `usb` variant with it added:

    LEMU_QEMU=$HOME/Development/lemu/build-x86_64/qemu-system-x86_64 \
        tests/lemu/vms/run-vm.sh usb -device usb-wacom-tablet,bus=xhci.0 -name dos64-tablet

1. **The tablet starts.** The log shows `xhci0:8: 056a:0000, full speed, class HID`, `USB pen xhci0:8: 3 buttons`,
   `xhci0:8: tablet, Wacom PenPartner, in Wacom's mode`, then its first packets, report 2 of 7 bytes
   (`02 00 00 00 00 00 81` before the pen moves).
2. **The pen moves the pointer and presses.** At the prompt, `C:\TESTS\PENTEST` says `PENTEST: 1 tablets` and shows
   the pen on the last row. `mouse-move` to (160, 160) of the 1280x800 screen puts the cursor at the cell near it
   (`X= 72 Y= 32 pen 630, 756 flags 0101`: in range, the tablet telling pressure). With `mouse-button down`, a
   natural `mouse-move` to (1100, 640) and `mouse-button up`, the cursor follows and the row shows
   `flags 0103 pressure 32767` while the button is down; a right click adds the barrel's flag. A key ends it: it
   writes, on the screen and on COM1, `Reports 89, moves 87, most pressure 32767, flags seen 0107`, the last report
   (`tablet 0 at 4330,3027 of 5040,3780, pointer 544,152, ... 255 levels`) and `PASS pentest`.
3. **The VDM follows it.** `C:\TESTS\MOUSE7D`, a DOS program in the VDM, says each second how often its event
   handler was called for movement and where its pointer is: moving the pen while it runs calls it (`moved 0043`)
   and moves its pointer (from `0140 0060` to `0200 0098`, then towards the pen). MOUSE7D chooses the Fast
   acceleration profile, which DOSBox applies to the pen's movement too, so its pointer overshoots the pen's place
   until it reaches an edge.

QEMU's tablet has no tilt, no second barrel button and no proximity bit: the tilt is tested on the host with the
XP-Pen Deco 01 V2's report descriptor, and real HID digitizers wait for a tablet on real hardware.

Last run on 2026-12-22, in LEMU's QEMU with KVM: all three as written.

## USB audio and isochronous transfers

QEMU's `usb-audio` is a full speed USB Audio Class 1 speaker: 16-bit stereo at 48 kHz, in packets of exactly 192
bytes a millisecond on an isochronous OUT endpoint, with a feature unit's master mute and each channel's volume.
`run-vm.sh`'s `AUDIO=usb` plugs it into the variant's controller (`USB_AUDIO_BUS` chooses another bus, `none` leaves
it out), and QEMU's wav backend keeps what it plays in `build/uefi-debug/lemu/audio.wav`, which LEMU's sound tool
hears and `tests/lemu/m16-audio/wavcheck.py` measures.

1. Start the VM with `AUDIO=usb tests/lemu/vms/run-vm.sh <variant>`, for each of `usb` (xHCI), `ohci`, `uhci` and
   `ehci` (an ICH9 EHCI, whose UHCI companions take the full speed device). The kernel's log shows the device, such as
   `xhci0:8: 46f4:0002, full speed, class other`, with its interfaces 01/01/00 and 01/02/00 without a driver.
2. `DEVLOAD C:\DOS64\USBAUDIO.SYS` says `audio device 0, QEMU USB Audio`, `plays 2 channels of 16 bits at 48000 Hz`,
   then `waiting for USB audio devices`.
3. With LEMU's sound tool listening (`sound start`), `C:\TESTS\AUDIOTEST TONE 440 2` plays with no underruns, and
   `sound wait` hears one sound 2.00 s long, near -7 dBFS. `AUDIOTEST TONE 1000 3 22050 8 1` gives 3.06 s, and
   wavcheck.py finds the tone's frequency, the same on both channels.
4. `AUDIOTEST VOLUME 0 MASTER 30` makes the tone quieter (QEMU maps the volume's raw value linearly, so by little);
   `AUDIOTEST VOLUME 0 MASTER 0` mutes it: the sound tool hears nothing but its first 10 ms.
5. Hot-plugging: QMP's `device_del` with `id` `usbaudio` makes the driver say `QEMU USB Audio is gone`; a tone that
   was playing ends with AUDIOTEST's `the device stopped taking samples`, and the system goes on. `device_add` of
   `usb-audio` with `audiodev` `snd0` on the same bus, or on a hub's port (`port` `2.3` on `ohci.0`, `2.4` on
   `uhci.0`), announces it again as audio device 0, and a tone plays as in step 3.

Last run on 2026-12-22, in LEMU's QEMU without KVM: steps 1 to 3 and 5 on xHCI, OHCI and UHCI, behind hubs too, and 1
to 3 on EHCI's companions; step 4 on xHCI. 440 Hz for 2 s was heard 2.00 s long at -6.7 dBFS on each; wavcheck.py
found 1000 Hz at peaks of 14229 (xHCI) and 14209 (OHCI), and 250 Hz at 14262 (UHCI), on both channels. QEMU's EHCI
does not run siTDs and QEMU has no high speed isochronous device, so EHCI's own iTDs and siTDs are tested only by the
unit tests.

## A user's own mass storage quirks

`quirks.sh` runs by itself as `uas.sh` does. It puts `\EFI\DOS64\LOADER.INI` on its boot disk with

    usb-storage.quirks=46f4:0003:uj, 46f4:0001:+SLOW+w+sny, 46g4:1:s

which gives QEMU's `usb-uas` (46F4:0003, on `qemu-xhci`, with two units) NO_UAS and NO_REPORT_LUNS in place of its
own quirks, by Linux's letters, gives its `usb-storage` (46F4:0001, on a second `qemu-xhci`) SINGLE_LUN, SLOW,
NO_MODE_SENSE, FIRST_READ and SYNC_WRITES besides its own, by names and letters, and names a device wrongly.

    tests/lemu/m27-usb/quirks.sh

1. **The setting is read.** The log shows `LOADER.INI gives 46f4:0003 its quirks: NO_UAS, NO_REPORT_LUNS`, `LOADER.INI
   gives 46f4:0001 these quirks besides its own: SINGLE_LUN, SLOW, NO_MODE_SENSE, FIRST_READ, SYNC_WRITES`, and that
   `46g4:1:s` was left out.
2. **The quirks apply.** `xhci0:1: 46f4:0003 UAS used though LOADER.INI says it does not work: the device has no
   Bulk-Only` (QEMU's `usb-uas` has UAS alone, so NO_UAS cannot move it to Bulk-Only), and each disk's quirks `as
   LOADER.INI says`. Without REPORT LUNS the `usb-uas` disk has its unit 0 alone: two USB units in all, not three.
3. **The disks work with them.** `TYPE` reads the `usb-uas` disk's HELLO.TXT, and a 4 MB file copied to the
   Bulk-Only disk compares the same with `FC /B`; CHKDSK finds no errors.

Last run on 2026-12-22, in LEMU's QEMU with KVM: all three as written.

## Cleaning up

`uas.sh`, `joystick.sh` and `quirks.sh` delete their disks once every check has passed, and keep their `serial.log`.
Once the scenarios run by hand have passed, delete the disks they made in `build/uefi-debug/lemu`: the UAS disks, the
recording, and the others by the names they were given. After a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh 'uas*.img' audio.wav <the others>
```
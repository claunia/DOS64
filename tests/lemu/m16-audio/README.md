# M16: audio

What the audio drivers play is kept by QEMU's wav backend, and measured on the host.

## Steps

1. Start a VM with a sound card: `AUDIO=hda tests/lemu/vms/run-vm.sh disk` (or the `net` variant), which also writes
   what the card plays to `build/uefi-debug/lemu/audio.wav`; remove that file first.
2. `DEVLOAD C:\DOS64\HDA.SYS`: it says `audio device 0, Intel HD Audio, codec 1AF4:0022, DAC 2, 1 pin`, then the
   controller's PCI address, memory and interrupt (MSI). `C:\TESTS\AUDIOTEST LIST` shows the device at 48000 Hz with
   a MASTER volume.
3. `C:\TESTS\AUDIOTEST TONE 440 2` plays for 2 s with no underruns. `AUDIOTEST TONE 1000 1 11025 8 1` (8-bit mono),
   `AUDIOTEST VOLUME 0 MASTER 30`, `AUDIOTEST VOLUME` (30 30) and `AUDIOTEST TONE 250 1 48000 16 2` play too.
4. Quit QEMU (`vm-power quit`, or `quit` on its monitor), and `tests/lemu/m16-audio/wavcheck.py`: about 440 Hz on
   both channels with peaks near 13000 (the tone's half amplitude at the master volume's first 80), then 1000 Hz near
   13000, then 250 Hz near 4800 (30).

5. Recording: start the VM with `AUDIO=hda AUDIO_DRIVER=none` too, as QEMU's wav backend records nothing and its none
   backend records silence. HDA.SYS ends its first line with `line in`; `AUDIOTEST LIST` shows `input` and the
   volumes MASTER and LINE; `AUDIOTEST VOLUME 0 LINE 60` sets it, as `AUDIOTEST VOLUME` shows; `AUDIOTEST RECORD
   C:\REC.WAV 2` records 352800 bytes, and the file copied out with mtools is a WAV of 2.0 s at 44100 Hz, 16-bit
   stereo, silent.

6. Recording a real signal, through a virtual microphone on a host with PipeWire or PulseAudio, the real one left
   alone: `pactl load-module module-null-sink sink_name=dos64_test` (its number is what to unload), and the VM with
   `AUDIO=hda AUDIO_DRIVER=pa,in.name=dos64_test.monitor,out.name=dos64_test`, whose input is the sink's monitor and
   whose output goes into the sink rather than the speakers. With a 660 Hz tone, 16000 high, playing into it
   (`paplay --device=dos64_test tone.wav`), `AUDIOTEST VOLUME 0 LINE 100` and `AUDIOTEST RECORD C:\R100.WAV 1` record
   660 Hz near 16000; at LINE 30 near 430, as QEMU gives the input gain to PulseAudio, whose volumes are cubic
   (0.3 cubed), and at the first 80 near 8000. `pactl unload-module` the sink afterwards.

7. AC97: start the VM with `AUDIO=ac97` and `DEVLOAD C:\DOS64\AC97.SYS`: it says `audio device 0, AC'97, codec
   8384:7600, line in`, then the controller's PCI address, its two port ranges and INTx. `AUDIOTEST LIST` shows the
   volumes MASTER, PCM and LINE. Steps 3 and 4 play the same tones, whose peaks are lower, near 7600 and then 2700:
   QEMU multiplies the master's and PCM out's attenuations, each linear, and both start at 80. With
   `AUDIO_DRIVER=none`, step 5 records the same 352800 bytes; with the virtual microphone of step 6, LINE
   100 records near 16000, 30 near 300 and 80 near 8200, the record gain's 15 steps then cubed by PulseAudio.

8. Several cards: give each card a wav backend of its own, as `run-vm.sh`'s `EXTRA` arguments for a second HDA and two
   AC97 cards next to `AUDIO=hda`: `-audiodev wav,id=snd1,path=snd1.wav -device intel-hda,id=hda2 -device
   hda-duplex,bus=hda2.0,audiodev=snd1`, then `-audiodev wav,id=snd2,path=snd2.wav -device AC97,audiodev=snd2` and the
   same with `snd3`. HDA.SYS announces audio devices 0 and 1, AC97.SYS 2 and 3, each with its own PCI address.
   `AUDIOTEST TONE 300 1 /D:0`, then 400 on `/D:1`, 500 on `/D:2` and 600 on `/D:3`: wavcheck.py finds each tone
   alone in its own card's file.

9. PC speaker: start the VM with `AUDIO=pcspk`. `BEEP 440 9 0 4 1000 9` sounds 440 Hz for half a second, a pause, then
   1000 Hz for half a second; `TYPE` of a file holding BEL (07h) sounds the bell, 896 Hz for 120 ms. QEMU's wav
   backend keeps only what the speaker plays, without the pauses: wavcheck.py finds 440 Hz, then 1000 Hz, then the
   bell near 890 Hz, all at 24576.

10. Beeps on a sound card: start the VM with `AUDIO=hda` alone. `BEEP 300 5` before any driver is silent and does no
    harm; after `DEVLOAD C:\DOS64\HDA.SYS`, `BEEP 440 9 0 4 1000 9` and the bell of step 9 play on the card:
    wavcheck.py finds 440 Hz, a pause, 1000 Hz, then the bell near 896 Hz, at peaks near 4800 (a square wave of 6000
    at the master's 80). `AUDIOTEST TONE 250 1` afterwards plays as usual.

11. MIXER: with an HDA and an AC97 card (step 8's arguments for one AC97 card), `MIXER` shows the Mixer tab: System,
    then the HDA card's Master and Line. Up five times gives Master 90; Space unlinks it, Right and Down five times
    give its right side 80; Right and M mute Line. Tab to the card's name and Right shows the AC97 card's Master, PCM
    and Line. Alt+D, Down and Enter make the AC97 card the output; on Alt+T, Enter plays its tone into `snd2.wav`, a
    second on the left, then one on the right. Recording from the HDA card, whose wav backend sends nothing, ends in
    two seconds with "The device sends nothing to record.". F2 writes `C:\DOS64\MIXER.INI`. After a restart and the
    two drivers, `MIXER /LOAD` sets Master 90,80 and Line 0,0 again, as `AUDIOTEST VOLUME` shows, and `AUDIOTEST
    TONE 600 1` plays on the AC97 card.

12. The VDM: start the VM with `AUDIO=hda`, `DEVLOAD C:\DOS64\HDA.SYS`, then `C:\DEMOS\WOLF3D\WOLF3D`. The serial
    log says `SDL: DOS64 audio initialised` and `MIXER: Initialised stereo 48000 Hz audio`. The title screens are
    silent; the menu (Space at the title screens) plays AdLib music, and a level (New Game, then Enter twice) plays it
    too, with the pistol's shot (Ctrl) on the Sound Blaster. wavcheck.py finds sound in nearly every window, the shots
    louder than the music. Without HDA.SYS, the VDM runs as before, without sound. Without KVM the emulation cannot
    keep up: the music still plays, with gaps, and the game runs slower while it does.

13. MIXER's VDM tab: `MIXER`, Alt+V, shows VDM.INI's settings, DOSBox's defaults where it says nothing (Sound Blaster
    16 at 220h, IRQ 7, DMA 1 and 5; FluidSynth with GeneralUser-GS.sf2). Right on Sound Blaster gives Sound Blaster
    Pro 2; Down twice and Left give IRQ 5; Down nine times and Right make MIDI the Roland MT-32. F2, then Esc. VDM.INI
    says `mididevice = mt32` where it said fluidsynth, and ends with `[sblaster]`, `sbtype = sbpro2` and `irq = 5`;
    `C:\DEMOS\WOLF3D\WOLF3D` logs `SBPRO2: Running on port 220h, IRQ 5, and DMA 1` and looks for the MT-32's ROMs.

14. The hardware's system calls: start the VM with `AUDIO=hda` and `EXTRA="-device qemu-xhci,id=xhci -device
    usb-tablet,bus=xhci.0 -device usb-kbd,bus=xhci.0"`. `C:\TESTS\HWTEST` lists nine PCI functions, the HDA
    controller 8086:2668 (class 040300) and the xHCI controller 1B36:000D among them; the two USB devices, 0627:0001,
    each with a HID interface (class 03); and thirty of ACPI's devices, such as `\_SB.PCI0` (PNP0A08, with the _CID
    PNP0A03) and the serial ports (PNP0501), then `HWTEST: passed`.

15. INSTALLHW: with `AUDIO=hda` in the net variant, and a `CONFIG.SYS` of `FILES=40`, `DEVICE=C:\DOS64\RTL8139.SYS
    /Q` and `DEVICE=C:\DOS64\ASIX.SYS /Q` (copied in with mtools), `INSTALLHW` lists `[X] Add HDA.SYS` for PCI 00:04.0
    8086:2668, `[X] Add VIRTIO.SYS` for PCI 00:03.0 1AF4:1000, `[X] Take out RTL8139.SYS` and `[ ] Take out
    ASIX.SYS`, as a USB adapter may be unplugged. Enter and Yes write CONFIG.SYS: `FILES=40`, the ASIX line, then the
    HDA and VIRTIO lines; CONFIG.BAK is the old file. After a restart HDA.SYS and VIRTIO.SYS load. Take both files out
    of the image afterwards.

## Expected result

The tones' frequencies and levels in the recording are those asked for, whatever the stream's rate, bits and
channels.

## Cleaning up

Once the scenario has passed, delete the disks it made in `build/uefi-debug/lemu`: the recordings, and the disk of step
15 by the name it was given. After a failure, keep them to examine.

```sh
tests/lemu/vms/clean.sh audio.wav 'snd*.wav' <the disk>
```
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

## Expected result

The tones' frequencies and levels in the recording are those asked for, whatever the stream's rate, bits and
channels.
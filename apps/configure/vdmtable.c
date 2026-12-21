// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file vdmtable.c
 * @brief The VDM's settings, for CONFIGURE: made by tools/vdm/gen_settings.py from VDM /SETTINGS (D263); do not edit.
 *
 * The help texts are DOSBox Staging's (GPL-2.0-or-later), as its settings register them.
 */

#include "vdmtable.h"

// clang-format off: the tables are laid out by the generator.

static const vdm_choice choices1[] = {
    {"hercules",
     "Hercules Graphics Card (HGC) (see 'monochrome_palette')."},
    {"cga_mono",
     "CGA adapter connected to a monochrome monitor (see 'monochrome_palette')."},
    {"cga",
     "IBM Color Graphics Adapter (CGA). Also enables composite video emulation (see [composite] "
     "section)."},
    {"pcjr",
     "An IBM PCjr machine. Also enables PCjr sound and composite video emulation (see "
     "[composite] section)."},
    {"tandy",
     "A Tandy 1000 machine with TGA graphics. Also enables Tandy sound and composite video "
     "emulation (see [composite] section)."},
    {"ega",
     "IBM Enhanced Graphics Adapter (EGA)."},
    {"svga_s3",
     "S3 Trio64 (VESA VBE 2.0; 4MB vmem by default, can be set to 512K, 1MB, 2MB, or 8MB with "
     "'vmemsize') (default)"},
    {"svga_et3000",
     "Tseng Labs ET3000 SVGA card (no VESA VBE; fixed 512K vmem)."},
    {"svga_et4000",
     "Tseng Labs ET4000 SVGA card (no VESA VBE; 1MB vmem by default, can be set to 256K or 512K "
     "with 'vmemsize')."},
    {"svga_paradise",
     "Paradise PVGA1A SVGA card (no VESA VBE; 512K vmem by default, can be set to 256K or 1MB "
     "with 'vmemsize'). This is the closest to IBM's original VGA adapter."},
    {"vesa_nolfb",
     "Same as 'svga_s3' (VESA VBE 2.0), plus the \"no linear framebuffer\" hack (needed only by "
     "a few games)."},
    {"vesa_oldvbe",
     "Same as 'svga_s3' but limited to VESA VBE 1.2."},
};

static const vdm_choice choices3[] = {
    {"repair",
     "Repair (and report) faults using adjacent blocks (default)."},
    {"report",
     "Report faults but otherwise proceed as-is."},
    {"allow",
     "Allow faults to go unreported (hardware behavior)."},
    {"deny",
     "Quit (and report) when faults are detected."},
};

static const vdm_choice choices4[] = {
    {"auto",
     "The video memory the chosen adapter had (the default)."},
    {"1",
     "1 of video memory: megabytes up to 8, kilobytes from 256."},
    {"2",
     "2 of video memory: megabytes up to 8, kilobytes from 256."},
    {"4",
     "4 of video memory: megabytes up to 8, kilobytes from 256."},
    {"8",
     "8 of video memory: megabytes up to 8, kilobytes from 256."},
    {"256",
     "256 of video memory: megabytes up to 8, kilobytes from 256."},
    {"512",
     "512 of video memory: megabytes up to 8, kilobytes from 256."},
    {"1024",
     "1024 of video memory: megabytes up to 8, kilobytes from 256."},
    {"2048",
     "2048 of video memory: megabytes up to 8, kilobytes from 256."},
    {"4096",
     "4096 of video memory: megabytes up to 8, kilobytes from 256."},
    {"8192",
     "8192 of video memory: megabytes up to 8, kilobytes from 256."},
};

static const vdm_choice choices7[] = {
    {"compatible",
     "Only the most compatible VESA modes for the configured video memory size (default). "
     "Recommended with 4 or 8 MB of video memory ('vmemsize') for the widest compatiblity with "
     "games. 320x200 high colour modes are excluded as they were not properly supported until "
     "the late '90s. The 256-colour linear framebuffer 320x240, 400x300, and 512x384 modes are "
     "also excluded as they cause timing problems in Build Engine games."},
    {"all",
     "All modes are available, including extra DOSBox-specific VESA modes. Use 8 MB of video "
     "memory for the best results. Some games misbehave in the presence of certain VESA modes; "
     "try 'compatible' mode if this happens. The 320x200 high colour modes available in this "
     "mode are often required by late '90s demoscene productions."},
    {"halfline",
     "Same as 'compatible', but the 120h VESA mode is replaced with a special halfline mode "
     "used by Extreme Assault. Use only if needed."},
};

static const vdm_choice choices9[] = {
    {"join",
     "Combine them into one big section (default)."},
    {"overwrite",
     "Use the last one encountered, like other config settings."},
};

static const vdm_choice choices11[] = {
    {"auto",
     "Low when a program is started, as in DOS64, else high (the default)."},
    {"high",
     "DOSBox's welcome and its early messages are shown."},
    {"low",
     "DOSBox's early messages are shown, not its welcome."},
    {"quiet",
     "Nothing is shown before the program starts."},
};

static const vdm_choice choices14[] = {
    {"maximum",
     "As fast as possible, no slowdown (default)"},
    {"fast",
     "Typical mid-1990s hard disk speed (~15 MB/s)"},
    {"medium",
     "Typical early 1990s hard disk speed (~2.5 MB/s)"},
    {"slow",
     "Typical 1980s hard disk speed (~600 kB/s)"},
};

static const vdm_choice choices15[] = {
    {"maximum",
     "As fast as possible, no slowdown (default)"},
    {"fast",
     "Extra-high density (ED) floppy speed (~120 kB/s)"},
    {"medium",
     "High density (HD) floppy speed (~60 kB/s)"},
    {"slow",
     "Double density (DD) floppy speed (~30 kB/s)"},
};

static const vdm_choice choices16[] = {
    {"auto",
     "Automatically enable composite emulation for the 640x400 composite mode if the game uses "
     "it (default). You need to enable composite mode manually for the 320x200 mode."},
    {"on",
     "Enable composite emulation in all video modes."},
    {"off",
     "Disable composite emulation."},
};

static const vdm_choice choices17[] = {
    {"auto",
     "PCjr uses 'new', and CGA/Tandy use 'old' (default)"},
    {"old",
     "Emulate an early NTSC IBM CGA composite monitor model."},
    {"new",
     "Emulate a late NTSC IBM CGA composite monitor model."},
};

static const vdm_choice choices20[] = {
    {"auto",
     "'normal' core for real mode programs, 'dynamic' core for protected mode programs "
     "(default). Most programs will run correctly with this setting."},
    {"dynamic",
     "The instructions of the DOS program are translated to host CPU instructions in blocks and "
     "are then executed directly. This puts 3-5 times less load on the host CPU compared to the "
     "'normal' core, but the timings might be less accurate. The 'dynamic' core is a necessity "
     "for demanding DOS programs (e.g., 3D SVGA games). Programs that self-modify their code "
     "might misbehave or crash on the 'dynamic' core; use the 'normal' core for such programs."},
    {"normal",
     "The DOS program is interpreted instruction by instruction. This yields the most accurate "
     "timings, but puts 3-5 times more load on the host CPU compared to the 'dynamic' core. "
     "Therefore, it's generally only recommended for real mode programs that don't need a fast "
     "emulated CPU or are timing-sensitive. The 'normal' core is also necessary for programs "
     "that self-modify their code."},
    {"simple",
     "The 'normal' core optimised for old real mode programs; it might give you slightly better "
     "compatibility with older games. Auto- switches to the 'normal' core in protected mode."},
};

static const vdm_choice choices21[] = {
    {"auto",
     "The fastest and most compatible setting (default). Technically, this is '386_fast' plus "
     "486 CPUID, 486 CR register behaviour, and extra 486 instructions."},
    {"386",
     "386 CPUID and 386 specific page access level calculation."},
    {"386_fast",
     "Same as '386' but with loose page privilege checks which is much faster."},
    {"386_prefetch",
     "Same as '386_fast' plus accurate CPU prefetch queue emulation. Requires 'core = normal'. "
     "This setting is necessary for programs that self-modify their code or employ "
     "anti-debugging tricks. Games that require '386_prefetch' include Contra, FIFA "
     "International Soccer (1994), Terminator 1, and X-Men: Madness in The Murderworld."},
    {"486",
     "486 CPUID, 486+ specific page access level calculation, 486 CR register behaviour, and "
     "extra 486 instructions."},
    {"pentium",
     "Same as '486' but with Pentium CPUID, Pentium CR register behaviour, and RDTSC "
     "instruction support. Recommended for Windows 3.1 games (e.g., Betrayal in Antara)."},
    {"pentium_mmx",
     "Same as 'pentium' plus MMX instruction set support. Very few games use MMX instructions; "
     "it's mostly only useful for demoscene productions."},
};

static const vdm_choice choices29[] = {
    {"4",
     "2 MB for the FBI and one TMU with 2 MB (default)."},
    {"12",
     "4 MB for the FBI and two TMUs, each with 4 MB."},
};

static const vdm_choice choices32[] = {
    {"seamless",
     "Let the mouse move seamlessly between the DOSBox window and the rest of the desktop; "
     "captures only with middle-click or hotkey. Seamless mouse does not work correctly with "
     "all the games. Windows 3.1 can be made compatible with a custom mouse driver."},
    {"onclick",
     "Capture the mouse when clicking any mouse button in the window (default)."},
    {"onstart",
     "Capture the mouse immediately on start. Might not work correctly on some host operating "
     "systems."},
    {"nomouse",
     "Hide the mouse and don't send mouse input to the game."},
};

static const vdm_choice choices37[] = {
    {"off",
     "Disable the built-in mouse driver. You can still start it at runtime by executing the "
     "bundled MOUSE.COM from drive Z."},
    {"on",
     "Simulate a mouse driver TSR program loaded from AUTOEXEC.BAT (default). This is the most "
     "compatible way to emulate the DOS mouse driver, but if it doesn't work with your game, "
     "try the 'no-tsr' setting."},
    {"no-tsr",
     "Enable the mouse driver without simulating the TSR program. Let us know if it fixes any "
     "software not working with the 'on' setting."},
};

static const vdm_choice choices38[] = {
    {"2button",
     "2 buttons, the safest option for most games. The majority of DOS games only support 2 "
     "buttons, some might misbehave if the middle button is pressed."},
    {"3button",
     "3 buttons, only supported by very few DOS games. Only use this if the game is known to "
     "support a 3-button mouse."},
    {"wheel",
     "3 buttons + wheel, supports the CuteMouse WheelAPI version 1.0. No DOS game uses the "
     "mouse wheel, only a handful of DOS applications and Windows 3.1 with special third-party "
     "drivers."},
};

static const vdm_choice choices41[] = {
    {"standard",
     "3 buttons, standard PS/2 mouse."},
    {"intellimouse",
     "3 buttons + wheel, Microsoft IntelliMouse."},
    {"explorer",
     "5 buttons + wheel, Microsoft IntelliMouse Explorer (default)."},
    {"none",
     "no PS/2 mouse."},
};

static const vdm_choice choices42[] = {
    {"2button",
     "2 buttons, Microsoft mouse."},
    {"3button",
     "3 buttons, Logitech mouse; mostly compatible with Microsoft mouse."},
    {"wheel",
     "3 buttons + wheel; mostly compatible with Microsoft mouse."},
    {"msm",
     "3 buttons, Mouse Systems mouse; NOT compatible with Microsoft mouse."},
    {"2button+msm",
     "Automatic choice between '2button' and 'msm'."},
    {"3button+msm",
     "Automatic choice between '3button' and 'msm'."},
    {"wheel+msm",
     "Automatic choice between 'wheel' and 'msm' (default)."},
};

static const vdm_choice choices51[] = {
    {"off",
     "No crossfeed (default)."},
    {"on",
     "Enable crossfeed (normal preset)."},
    {"light",
     "Light crossfeed (strength 15)."},
    {"normal",
     "Normal crossfeed (strength 40)."},
    {"strong",
     "Strong crossfeed (strength 65)."},
};

static const vdm_choice choices52[] = {
    {"off",
     "No reverb (default)."},
    {"on",
     "Enable reverb (medium preset)."},
    {"tiny",
     "Simulates the sound of a small integrated speaker in a room; specifically designed for "
     "small-speaker audio systems (PC speaker, Tandy, PS/1 Audio, and LPT DAC devices)."},
    {"small",
     "Adds a subtle sense of space; good for games that use a single synth channel (typically "
     "OPL) for both music and sound effects."},
    {"medium",
     "Medium room preset that works well with a wide variety of games."},
    {"large",
     "Large hall preset recommended for games that use separate channels for music and digital "
     "audio."},
    {"huge",
     "A stronger variant of the large hall preset; works really well in some games with more "
     "atmospheric soundtracks."},
};

static const vdm_choice choices53[] = {
    {"off",
     "No chorus (default)."},
    {"on",
     "Enable chorus (normal preset)."},
    {"light",
     "A light chorus effect (especially suited for synth music that features lots of white "
     "noise)."},
    {"normal",
     "Normal chorus that works well with a wide variety of games."},
    {"strong",
     "An obvious and upfront chorus effect."},
};

static const vdm_choice choices55[] = {
    {"auto",
     "Pick the best available model (default)."},
    {"cm32l",
     "Pick the best available CM-32L model."},
    {"cm32l_102",
     "The model cm32l_102 exactly: its ROMs must be in \\DOS64\\VDM\\MT32-ROMS."},
    {"cm32l_100",
     "The model cm32l_100 exactly: its ROMs must be in \\DOS64\\VDM\\MT32-ROMS."},
    {"cm32ln_100",
     "The model cm32ln_100 exactly: its ROMs must be in \\DOS64\\VDM\\MT32-ROMS."},
    {"mt32",
     "Pick the best available MT-32 model."},
    {"mt32_old",
     "Pick the best available \"old\" MT-32 model (v1.0x)."},
    {"mt32_107",
     "The model mt32_107 exactly: its ROMs must be in \\DOS64\\VDM\\MT32-ROMS."},
    {"mt32_106",
     "The model mt32_106 exactly: its ROMs must be in \\DOS64\\VDM\\MT32-ROMS."},
    {"mt32_105",
     "The model mt32_105 exactly: its ROMs must be in \\DOS64\\VDM\\MT32-ROMS."},
    {"mt32_104",
     "The model mt32_104 exactly: its ROMs must be in \\DOS64\\VDM\\MT32-ROMS."},
    {"mt32_bluer",
     "The model mt32_bluer exactly: its ROMs must be in \\DOS64\\VDM\\MT32-ROMS."},
    {"mt32_new",
     "Pick the best available \"new\" MT-32 model (v2.0x)."},
    {"mt32_207",
     "The model mt32_207 exactly: its ROMs must be in \\DOS64\\VDM\\MT32-ROMS."},
    {"mt32_206",
     "The model mt32_206 exactly: its ROMs must be in \\DOS64\\VDM\\MT32-ROMS."},
    {"mt32_204",
     "The model mt32_204 exactly: its ROMs must be in \\DOS64\\VDM\\MT32-ROMS."},
    {"mt32_203",
     "The model mt32_203 exactly: its ROMs must be in \\DOS64\\VDM\\MT32-ROMS."},
};

static const vdm_choice choices64[] = {
    {"port",
     "A MIDI port of the host operating system's MIDI interface (default). You can configure "
     "the port to use with the 'midiconfig' setting."},
    {"mt32",
     "The internal Roland MT-32 synthesizer (see the [mt32] section)."},
    {"fluidsynth",
     "The internal FluidSynth MIDI synthesizer (SoundFont player) (requires the FluidSynth "
     "dynamic-link library to be available; see the [fluidsynth] section)."},
    {"none",
     "Disable MIDI output."},
};

static const vdm_choice choices66[] = {
    {"intelligent",
     "The MPU-401's intelligent mode, which some older games need, and its UART mode (the "
     "default)."},
    {"uart",
     "The UART mode alone, which most games use."},
    {"none",
     "No MPU-401: programs find no MIDI port."},
};

static const vdm_choice choices68[] = {
    {"gb",
     "Game Blaster - CMS"},
    {"sb1",
     "Sound Blaster 1.0 - OPL2, CMS"},
    {"sb2",
     "Sound Blaster 2.0 - OPL2"},
    {"sbpro1",
     "Sound Blaster Pro - Dual OPL2"},
    {"sbpro2",
     "Sound Blaster Pro 2 - OPL3"},
    {"sb16",
     "Sound Blaster 16 - OPL3 (default)"},
    {"ess",
     "ESS ES1688 AudioDrive - ESFM"},
    {"none",
     "Disable Sound Blaster emulation."},
};

static const vdm_choice choices69[] = {
    {"220",
     "The Sound Blaster at I/O port 220h, which the BLASTER variable tells programs; 220h is "
     "the usual one."},
    {"240",
     "The Sound Blaster at I/O port 240h, which the BLASTER variable tells programs; 220h is "
     "the usual one."},
    {"260",
     "The Sound Blaster at I/O port 260h, which the BLASTER variable tells programs; 220h is "
     "the usual one."},
    {"280",
     "The Sound Blaster at I/O port 280h, which the BLASTER variable tells programs; 220h is "
     "the usual one."},
    {"2a0",
     "The Sound Blaster at I/O port 2a0h, which the BLASTER variable tells programs; 220h is "
     "the usual one."},
    {"2c0",
     "The Sound Blaster at I/O port 2c0h, which the BLASTER variable tells programs; 220h is "
     "the usual one."},
    {"2e0",
     "The Sound Blaster at I/O port 2e0h, which the BLASTER variable tells programs; 220h is "
     "the usual one."},
    {"300",
     "The Sound Blaster at I/O port 300h, which the BLASTER variable tells programs; 220h is "
     "the usual one."},
};

static const vdm_choice choices70[] = {
    {"3",
     "The Sound Blaster on IRQ 3, which the BLASTER variable tells programs; 7 and 5 are the "
     "usual ones."},
    {"5",
     "The Sound Blaster on IRQ 5, which the BLASTER variable tells programs; 7 and 5 are the "
     "usual ones."},
    {"7",
     "The Sound Blaster on IRQ 7, which the BLASTER variable tells programs; 7 and 5 are the "
     "usual ones."},
    {"9",
     "The Sound Blaster on IRQ 9, which the BLASTER variable tells programs; 7 and 5 are the "
     "usual ones."},
    {"10",
     "The Sound Blaster on IRQ 10, which the BLASTER variable tells programs; 7 and 5 are the "
     "usual ones."},
    {"11",
     "The Sound Blaster on IRQ 11, which the BLASTER variable tells programs; 7 and 5 are the "
     "usual ones."},
    {"12",
     "The Sound Blaster on IRQ 12, which the BLASTER variable tells programs; 7 and 5 are the "
     "usual ones."},
};

static const vdm_choice choices71[] = {
    {"0",
     "The Sound Blaster's 8-bit sound on DMA channel 0; 1 is the usual one."},
    {"1",
     "The Sound Blaster's 8-bit sound on DMA channel 1; 1 is the usual one."},
    {"3",
     "The Sound Blaster's 8-bit sound on DMA channel 3; 1 is the usual one."},
    {"5",
     "The Sound Blaster's 8-bit sound on DMA channel 5; 1 is the usual one."},
    {"6",
     "The Sound Blaster's 8-bit sound on DMA channel 6; 1 is the usual one."},
    {"7",
     "The Sound Blaster's 8-bit sound on DMA channel 7; 1 is the usual one."},
};

static const vdm_choice choices72[] = {
    {"0",
     "The Sound Blaster 16's 16-bit sound on DMA channel 0; 5 is the usual one."},
    {"1",
     "The Sound Blaster 16's 16-bit sound on DMA channel 1; 5 is the usual one."},
    {"3",
     "The Sound Blaster 16's 16-bit sound on DMA channel 3; 5 is the usual one."},
    {"5",
     "The Sound Blaster 16's 16-bit sound on DMA channel 5; 5 is the usual one."},
    {"6",
     "The Sound Blaster 16's 16-bit sound on DMA channel 6; 5 is the usual one."},
    {"7",
     "The Sound Blaster 16's 16-bit sound on DMA channel 7; 5 is the usual one."},
};

static const vdm_choice choices77[] = {
    {"auto",
     "Use the appropriate model determined by 'sbtype'."},
    {"cms",
     "Creative Music System chips instead of an OPL, as the Game Blaster had."},
    {"opl2",
     "Yamaha OPL2 (YM3812, mono)."},
    {"dualopl2",
     "Dual OPL2 (two OPL2 chips in stereo configuration)."},
    {"opl3",
     "Yamaha OPL3 (YMF262, stereo)."},
    {"opl3gold",
     "OPL3 and the optional AdLib Gold Surround module. Use with 'sbtype = sb16' to emulate the "
     "AdLib Gold 1000."},
    {"esfm",
     "ESS ESFM (enhanced Yamaha OPL3 compatible FM synth)."},
    {"none",
     "Disable OPL emulation."},
};

static const vdm_choice choices81[] = {
    {"on",
     "Enable CMS emulation on Sound Blaster 1 and 2."},
    {"off",
     "Disable CMS emulation (except when the Game Blaster is selected)."},
    {"auto",
     "Auto-enable CMS emulation for Sound Blaster 1 and Game Blaster."},
};

static const vdm_choice choices84[] = {
    {"210",
     "The Gravis Ultrasound at I/O port 210h, which the ULTRASND variable tells programs; 240h "
     "is the usual one."},
    {"220",
     "The Gravis Ultrasound at I/O port 220h, which the ULTRASND variable tells programs; 240h "
     "is the usual one."},
    {"230",
     "The Gravis Ultrasound at I/O port 230h, which the ULTRASND variable tells programs; 240h "
     "is the usual one."},
    {"240",
     "The Gravis Ultrasound at I/O port 240h, which the ULTRASND variable tells programs; 240h "
     "is the usual one."},
    {"250",
     "The Gravis Ultrasound at I/O port 250h, which the ULTRASND variable tells programs; 240h "
     "is the usual one."},
    {"260",
     "The Gravis Ultrasound at I/O port 260h, which the ULTRASND variable tells programs; 240h "
     "is the usual one."},
};

static const vdm_choice choices85[] = {
    {"2",
     "The Gravis Ultrasound on IRQ 2, which the ULTRASND variable tells programs."},
    {"3",
     "The Gravis Ultrasound on IRQ 3, which the ULTRASND variable tells programs."},
    {"5",
     "The Gravis Ultrasound on IRQ 5, which the ULTRASND variable tells programs."},
    {"7",
     "The Gravis Ultrasound on IRQ 7, which the ULTRASND variable tells programs."},
    {"11",
     "The Gravis Ultrasound on IRQ 11, which the ULTRASND variable tells programs."},
    {"12",
     "The Gravis Ultrasound on IRQ 12, which the ULTRASND variable tells programs."},
    {"15",
     "The Gravis Ultrasound on IRQ 15, which the ULTRASND variable tells programs."},
};

static const vdm_choice choices86[] = {
    {"1",
     "The Gravis Ultrasound on DMA channel 1."},
    {"3",
     "The Gravis Ultrasound on DMA channel 3."},
    {"5",
     "The Gravis Ultrasound on DMA channel 5."},
    {"6",
     "The Gravis Ultrasound on DMA channel 6."},
    {"7",
     "The Gravis Ultrasound on DMA channel 7."},
};

static const vdm_choice choices90[] = {
    {"2a20",
     "The IBM Music Feature Card at I/O port 2a20h."},
    {"2a30",
     "The IBM Music Feature Card at I/O port 2a30h."},
};

static const vdm_choice choices91[] = {
    {"2",
     "The IBM Music Feature Card on IRQ 2."},
    {"3",
     "The IBM Music Feature Card on IRQ 3."},
    {"4",
     "The IBM Music Feature Card on IRQ 4."},
    {"5",
     "The IBM Music Feature Card on IRQ 5."},
    {"6",
     "The IBM Music Feature Card on IRQ 6."},
    {"7",
     "The IBM Music Feature Card on IRQ 7."},
};

static const vdm_choice choices93[] = {
    {"off",
     "Disable the emulation (default)."},
    {"on",
     "Emulate the Innovation SSI-2001 on base port 280."},
    {"entertainer",
     "Emulate \"The Entertainer\" on base port 280. This variant adds an identification port at "
     "200 that Gunship and Pirates! need for SID sound. Only enable it for these two games as "
     "the identification port can cause phantom joystick input in other games."},
};

static const vdm_choice choices96[] = {
    {"none",
     "Don't use a parallel port DAC (default)."},
    {"disney",
     "Disney Sound Source."},
    {"covox",
     "Covox Speech Thing."},
    {"ston1",
     "Stereo-on-1 DAC, in stereo up to 30 kHz."},
    {"off",
     "Don't use a parallel port DAC (default)."},
};

static const vdm_choice choices98[] = {
    {"impulse",
     "A very faithful emulation of the PC speaker's output (default). Works with most games, "
     "but may result in garbled sound or silence in a small number of programs."},
    {"discrete",
     "Legacy simplified PC speaker emulation; only use this on specific titles that give you "
     "problems with the 'impulse' model."},
    {"none",
     "Don't emulate the PC speaker."},
    {"off",
     "Don't emulate the PC speaker."},
};

static const vdm_choice choices103[] = {
    {"auto",
     "Automatically enable Tandy/PCjr sound for the 'tandy' and 'pcjr' machine types only "
     "(default)."},
    {"on",
     "Enable Tandy/PCjr sound with DAC support, when possible. Most games also need the machine "
     "set to 'tandy' or 'pcjr' to work."},
    {"psg",
     "Only enable the card's three-voice programmable sound generator without DAC to avoid "
     "conflicts with other cards using DMA 1."},
    {"off",
     "Disable Tandy/PCjr sound."},
};

static const vdm_choice choices107[] = {
    {"off",
     "No hard disk noises (default)."},
    {"seek-only",
     "Play hard disk seek noises only, no spin noises."},
    {"on",
     "Play both hard disk seek and spin noises."},
};

static const vdm_choice choices108[] = {
    {"off",
     "No floppy disk noises (default)."},
    {"seek-only",
     "Play floppy disk seek noises only, no spin noises."},
    {"on",
     "Play both floppy disk seek and spin noises."},
};

static const vdm_choice choices112[] = {
    {"auto",
     "Detect and use any joystick(s), if possible (default). Joystick emulation is disabled if "
     "no joystick is found."},
    {"2axis",
     "Support up to two joysticks, each with 2 axis."},
    {"4axis",
     "Support the first joystick only, as a 4-axis type."},
    {"4axis_2",
     "Support the second joystick only, as a 4-axis type."},
    {"fcs",
     "Emulate joystick as an original Thrustmaster FCS."},
    {"ch",
     "Emulate joystick as an original CH Flightstick."},
    {"hidden",
     "Prevent DOS from seeing the joystick(s), but enable them for mapping."},
    {"disabled",
     "Fully disable joysticks: won't be polled, mapped, or visible in DOS."},
};

static const vdm_choice choices122[] = {
    {"dummy",
     "Emulates the port without a device attached to it."},
    {"disabled",
     "Disables the port."},
    {"mouse",
     "Emulates a serial mouse attached to the port."},
    {"modem",
     "Emulates a modem attached to the port."},
    {"nullmodem",
     "Emulates a nullmoden attached to the port."},
    {"direct",
     "Emulates a direct serial link."},
};

static const vdm_choice choices123[] = {
    {"dummy",
     "Emulates the port without a device attached to it."},
    {"disabled",
     "Disables the port."},
    {"mouse",
     "Emulates a serial mouse attached to the port."},
    {"modem",
     "Emulates a modem attached to the port."},
    {"nullmodem",
     "Emulates a nullmoden attached to the port."},
    {"direct",
     "Emulates a direct serial link."},
};

static const vdm_choice choices124[] = {
    {"dummy",
     "Emulates the port without a device attached to it."},
    {"disabled",
     "Disables the port."},
    {"mouse",
     "Emulates a serial mouse attached to the port."},
    {"modem",
     "Emulates a modem attached to the port."},
    {"nullmodem",
     "Emulates a nullmoden attached to the port."},
    {"direct",
     "Emulates a direct serial link."},
};

static const vdm_choice choices125[] = {
    {"dummy",
     "Emulates the port without a device attached to it."},
    {"disabled",
     "Disables the port."},
    {"mouse",
     "Emulates a serial mouse attached to the port."},
    {"modem",
     "Emulates a modem attached to the port."},
    {"nullmodem",
     "Emulates a nullmoden attached to the port."},
    {"direct",
     "Emulates a direct serial link."},
};

static const vdm_choice choices128[] = {
    {"on",
     "Standard LIM EMS via the INT 67h page-frame interface, without emulating a protected-mode "
     "memory manager (default). Provides the best compatibility with most software."},
    {"emsboard",
     "Emulates a physical EMS expansion board rather than a software manager: real mode only, "
     "no VCPI. Useful for software that expects board-style EMS behavior, or on pre-386 CPU "
     "types where EMM386- style emulation isn't possible."},
    {"emm386",
     "Emulates EMS the way loading EMM386.EXE under real DOS would, including VCPI support for "
     "DOS extenders that switch to protected mode, and matching its DMA-wrapping behavior."},
    {"off",
     "Disable EMS entirely. INT 67h is not installed, so programs that probe for it correctly "
     "detect it as absent."},
};

static const vdm_choice choices130[] = {
    {"expanded",
     "640 KB total memory with applications residing above 128 KB. Compatible with most games."},
    {"standard",
     "128 KB total memory with applications residing below 96 KB. Required for some older games "
     "(e.g., Jumpman, Troll)."},
};

static const vdm_choice choices132[] = {
    {"historic",
     "If data is available for the given country, mimic old DOS behavior when displaying time, "
     "dates, or numbers."},
    {"modern",
     "Follow current day practices for user experience more consistent with typical host "
     "systems."},
};

static const vdm_choice choices135[] = {
    {"auto",
     "Enabled if DOS version is 7.0 or above (default)."},
    {"on",
     "Enable expansion of environment variables."},
    {"off",
     "Disable expansion of environment variables."},
};

static const vdm_choice choices138[] = {
    {"auto",
     "Enable file locking only when Windows 3.1 is running."},
    {"on",
     "Always enable file locking."},
    {"off",
     "Always disable file locking."},
};

static const vdm_choice choices140[] = {
    {"200",
     "The NE2000 card at I/O port 200h, where the program's own driver must look for it."},
    {"220",
     "The NE2000 card at I/O port 220h, where the program's own driver must look for it."},
    {"240",
     "The NE2000 card at I/O port 240h, where the program's own driver must look for it."},
    {"260",
     "The NE2000 card at I/O port 260h, where the program's own driver must look for it."},
    {"280",
     "The NE2000 card at I/O port 280h, where the program's own driver must look for it."},
    {"2c0",
     "The NE2000 card at I/O port 2c0h, where the program's own driver must look for it."},
    {"300",
     "The NE2000 card at I/O port 300h, where the program's own driver must look for it."},
    {"320",
     "The NE2000 card at I/O port 320h, where the program's own driver must look for it."},
    {"340",
     "The NE2000 card at I/O port 340h, where the program's own driver must look for it."},
    {"360",
     "The NE2000 card at I/O port 360h, where the program's own driver must look for it."},
};

static const vdm_choice choices141[] = {
    {"3",
     "The NE2000 card on IRQ 3, which the program's own driver must be told."},
    {"4",
     "The NE2000 card on IRQ 4, which the program's own driver must be told."},
    {"5",
     "The NE2000 card on IRQ 5, which the program's own driver must be told."},
    {"9",
     "The NE2000 card on IRQ 9, which the program's own driver must be told."},
    {"10",
     "The NE2000 card on IRQ 10, which the program's own driver must be told."},
    {"11",
     "The NE2000 card on IRQ 11, which the program's own driver must be told."},
    {"12",
     "The NE2000 card on IRQ 12, which the program's own driver must be told."},
    {"14",
     "The NE2000 card on IRQ 14, which the program's own driver must be told."},
    {"15",
     "The NE2000 card on IRQ 15, which the program's own driver must be told."},
};

static const vdm_choice choices147[] = {
    {"native",
     "DPMI programs run natively on DOS64's DPMI host, at the processor's speed (the default)."},
    {"off",
     "No DPMI host: programs enter protected mode their own way, fully emulated, slower but as "
     "on a real PC."},
};

const vdm_setting vdm_settings[] = {
    {"dosbox", "language", "string", "en",
     "Set the DOS messages language ('en' by default). Possible values are 'de', 'en',\n"
     "'es', 'fr', 'it', 'nl', 'pl', 'pt_BR' and 'ru'.\n"
     "\n"
     "Note: English is built-in; the rest is stored in the bundled\n"
     "      'resources/translations' directory.",
     NULL, 0},
    {"dosbox", "machine", "string", "svga_s3",
     "Set the video adapter or machine to emulate ('svga_s3' by default).",
     choices1, 12},
    {"dosbox", "memsize", "int", "16",
     "Amount of memory of the emulated machine has in MB (16 by default). Best leave\n"
     "at the default setting to avoid problems with some games, though a few games\n"
     "might require a higher value. There is generally no speed advantage when raising\n"
     "this value.",
     NULL, 0},
    {"dosbox", "mcb_fault_strategy", "string", "repair",
     "How software-corrupted memory chain blocks should be handled ('repair' by\n"
     "default).",
     choices3, 4},
    {"dosbox", "vmemsize", "string", "auto",
     "Video memory in MB (1-8) or KB (256 to 8192). 'auto' uses the default for\n"
     "the selected video adapter ('auto' by default). See the 'machine' setting for\n"
     "the list of valid options and defaults per adapter.",
     choices4, 11},
    {"dosbox", "vmem_delay", "string", "off",
     "Set video memory access delay emulation ('off' by default).\n"
     "\n"
     "  off:       Disable video memory access delay emulation (default).\n"
     "             This is preferable for most games to avoid slowdowns.\n"
     "\n"
     "  on:        Enable video memory access delay emulation (3000 ns).\n"
     "             This can help reduce or eliminate flicker in Hercules,\n"
     "             CGA, EGA, and early VGA games.\n"
     "\n"
     "Note: Only set this on a per-game basis when necessary as it slows down\n"
     "      the whole emulator.",
     NULL, 0},
    {"dosbox", "dos_rate", "string", "default",
     "Override the emulated DOS video mode's refresh rate with a custom rate\n"
     "('default' by default).\n"
     "\n"
     "  default:   Don't override; use the emulated DOS video mode's refresh rate\n"
     "             (default).\n"
     "\n"
     "  host:      Override the refresh rate of all DOS video modes with the refresh\n"
     "             rate of your monitor. This might allow you to play some 70 Hz VGA\n"
     "             games with perfect vsync on a 60 Hz fixed refresh rate monitor (see\n"
     "             'vsync' for further details).\n"
     "\n"
     "Note: Many games will misbehave when overriding the DOS video mode's refresh\n"
     "      rate with non-standard values. This can manifest in glitchy video,\n"
     "      sped-up or slowed-down audio, jerky mouse movement, mouse button presses\n"
     "      not being registered, and even gameplay bugs. Overriding the DOS refresh\n"
     "      rate is a hack that only works acceptably with a small subset of all DOS\n"
     "      games (typically mid to late 1990s games).",
     NULL, 0},
    {"dosbox", "vesa_modes", "string", "compatible",
     "Controls which VESA video modes are available ('compatible' by default).",
     choices7, 3},
    {"dosbox", "vga_8dot_font", "bool", "off",
     "Use 8-pixel-wide fonts on VGA adapters ('off' by default).",
     NULL, 0},
    {"dosbox", "autoexec_section", "string", "join",
     "How autoexec sections are handled from multiple config files ('join' by\n"
     "default).",
     choices9, 2},
    {"dosbox", "automount", "bool", "on",
     "Mount 'drives/[c]' directories as drives on startup, where [c] is a lower-case\n"
     "drive letter from 'a' to 'y' ('on' by default). The 'drives' folder can be\n"
     "provided relative to the current directory or via built-in resources.\n"
     "Mount settings can be optionally provided using a [c].conf file along-side\n"
     "the drive's directory, with content as follows:\n"
     "\n"
     "  [drive]\n"
     "  type     = dir, overlay, floppy, cdrom or iso (same as cdrom)\n"
     "  label    = custom_label\n"
     "  path     = path-specification (e.g., path = %%path%%;c:\\tools)\n"
     "  override_drive = mount the directory to this drive instead (default empty)\n"
     "  verbose  = on or off\n"
     "  readonly = on or off",
     NULL, 0},
    {"dosbox", "startup_verbosity", "string", "auto",
     "Controls verbosity prior to displaying the program ('auto' by default):\n"
     "\n"
     "  Verbosity   | Welcome | Early stdout\n"
     "  high        |   yes   |    yes\n"
     "  low         |   no    |    yes\n"
     "  quiet       |   no    |    no\n"
     "  auto        | 'low' if exec or dir is passed, otherwise 'high'",
     choices11, 4},
    {"dosbox", "allow_write_protected_files", "bool", "on",
     "Many games open all their files with writable permissions; even files that they\n"
     "never modify. This setting lets you write-protect those files while still\n"
     "allowing the game to read them ('on' by default). A second use-case: if you're\n"
     "using a copy-on-write or network-based filesystem, this setting avoids\n"
     "triggering write operations for these write-protected files.",
     NULL, 0},
    {"dosbox", "shell_config_shortcuts", "bool", "on",
     "Allow shortcuts for simpler configuration management ('on' by default).\n"
     "E.g., instead of 'config -set sbtype sb16', it is enough to execute\n"
     "'sbtype sb16', and instead of 'config -get sbtype', you can just execute\n"
     "the 'sbtype' command.",
     NULL, 0},
    {"dosbox", "hard_disk_speed", "string", "maximum",
     "Set the emulated hard disk speed ('maximum' by default).",
     choices14, 4},
    {"dosbox", "floppy_disk_speed", "string", "maximum",
     "Set the emulated floppy disk speed ('maximum' by default).",
     choices15, 4},
    {"composite", "composite", "string", "auto",
     "Enable CGA composite monitor emulation ('auto' by default). Only available for\n"
     "'cga', 'pcjr', and 'tandy' machine types. This allows the emulation of NTSC\n"
     "artifact colours from the raw CGA RBGI image data, just like on a real NTSC CGA\n"
     "composite monitor.\n"
     "\n"
     "Note: Fine-tune the composite emulation settings (e.g., 'hue') using the\n"
     "      composite hotkeys, then copy the new settings from the logs into your\n"
     "      config.",
     choices16, 3},
    {"composite", "era", "string", "auto",
     "Era of CGA composite monitor to emulate ('auto' by default).",
     choices17, 3},
    {"composite", "hue", "int", "0",
     "Set the hue of the CGA composite colours (0 by default).\n"
     "Valid range is -360 to 360. For example, adjust until the sky appears blue and\n"
     "the grass green in the game. This emulates the tint knob of CGA composite\n"
     "monitors which often had to be adjusted for each game.",
     NULL, 0},
    {"composite", "convergence", "int", "0",
     "Set the sharpness of the CGA composite image (0 by default).\n"
     "Valid range is -50 to 50.",
     NULL, 0},
    {"cpu", "core", "string", "auto",
     "Type of CPU emulation core to use ('auto' by default).",
     choices20, 4},
    {"cpu", "cputype", "string", "auto",
     "CPU type to emulate ('auto' by default). You should only change this if the\n"
     "program doesn't run correctly on 'auto'.",
     choices21, 7},
    {"cpu", "cpu_cycles", "string", "3000",
     "Speed of the emulated CPU ('3000' by default). If 'cpu_cycles_protected' is on\n"
     "'auto', this sets the cycles for both real and protected mode programs.\n"
     "\n"
     "  max:       Emulate as many cycles as your host CPU can handle on a single\n"
     "             core. The number of cycles per millisecond can vary; this might\n"
     "             cause issues in some DOS programs.\n"
     "Notes:\n"
     "  - Setting the CPU speed to 'max' or to high fixed values may result in sound\n"
     "    drop-outs and general lagginess.\n"
     "\n"
     "  - Set the lowest fixed cycles value that runs the game at an acceptable speed\n"
     "    for the best results.\n"
     "\n"
     "  - Ballpark cycles values for common CPUs. DOSBox does not do cycle-accurate\n"
     "    CPU emulation, so treat these as starting points, then fine-tune per game.\n"
     "\n"
     "      8088 (4.77 MHz)     300\n"
     "      286-8               700\n"
     "      286-12             1500\n"
     "      386SX-20           3000\n"
     "      386DX-33           6000\n"
     "      386DX-40           8000\n"
     "      486DX-33          12000\n"
     "      486DX/2-66        25000\n"
     "      Pentium 90        50000\n"
     "      Pentium MMX-166  100000\n"
     "      Pentium II 300   200000",
     NULL, 0},
    {"cpu", "cpu_cycles_protected", "string", "60000",
     "Speed of the emulated CPU for protected mode programs only ('60000' by\n"
     "default).\n"
     "\n"
     "  auto:      Use the `cpu_cycles' setting.\n"
     "\n"
     "  max:       Emulate as many cycles as your host CPU can handle on a single\n"
     "             core. The number of cycles per millisecond can vary; this might\n"
     "             cause issues in some DOS programs.\n"
     "\n"
     "Note: See 'cpu_cycles' setting for further info.",
     NULL, 0},
    {"cpu", "cpu_throttle", "bool", "off",
     "Throttle down the number of emulated CPU cycles dynamically if your host CPU\n"
     "cannot keep up ('off' by default). Only affects fixed cycles settings. When\n"
     "enabled, the number of cycles per millisecond can vary; this might cause issues\n"
     "in some DOS programs.",
     NULL, 0},
    {"cpu", "cycleup", "int", "10",
     "Number of cycles to add with the 'Inc Cycles' hotkey (10 by default).\n"
     "Values lower than 100 are treated as a percentage increase.",
     NULL, 0},
    {"cpu", "cycledown", "int", "20",
     "Number of cycles to subtract with the 'Dec Cycles' hotkey (20 by default).\n"
     "Values lower than 100 are treated as a percentage decrease.",
     NULL, 0},
    {"cpu", "cpu_idle", "bool", "on",
     "Reduce the CPU usage in the DOS shell and in some applications when DOSBox is\n"
     "idle ('on' by default). This is done by emulating the HLT CPU instruction, so\n"
     "it might interfere with other power management tools such as DOSidle and FDAPM\n"
     "when enabled.",
     NULL, 0},
    {"voodoo", "voodoo", "bool", "on",
     "Enable 3dfx Voodoo emulation ('on' by default). This is authentic low-level\n"
     "emulation of the Voodoo card without any OpenGL passthrough, so it requires a\n"
     "powerful CPU. Most games need the DOS Glide driver called 'GLIDE2X.OVL' to be\n"
     "in the path for 3dfx mode to work. Many games include their own Glide driver\n"
     "variants, but for some you need to provide a suitable 'GLIDE2X.OVL' version.\n"
     "A small number of games integrate the Glide driver into their code, so they\n"
     "don't need 'GLIDE2X.OVL'.",
     NULL, 0},
    {"voodoo", "voodoo_memsize", "string", "4",
     "Set the amount of video memory for 3dfx Voodoo graphics (4 by default). The\n"
     "memory is used by the Frame Buffer Interface (FBI) and Texture Mapping Unit\n"
     "(TMU).",
     choices29, 2},
    {"voodoo", "voodoo_threads", "string", "auto",
     "Use threads to improve 3dfx Voodoo performance ('auto' by default). Possible\n"
     "values:\n"
     "\n"
     "  auto:      Use up to 16 threads based on available CPU cores (default).\n"
     "\n"
     "Note: Setting this to a higher value than the number of logical CPUs your\n"
     "      hardware supports is very likely to harm performance. This has been\n"
     "      measured to scale well up to 8-16 threads, but it has not been tested\n"
     "      on a many-core CPU. If you have a Threadripper or similar CPU, please\n"
     "      let us know how it goes.",
     NULL, 0},
    {"voodoo", "voodoo_bilinear_filtering", "bool", "on",
     "Use bilinear filtering to emulate the 3dfx Voodoo's texture smoothing effect\n"
     "('on' by default). Bilinear filtering can impact frame rates on slower systems;\n"
     "try turning it off if you're not getting adequate performance.",
     NULL, 0},
    {"mouse", "mouse_capture", "string", "onclick",
     "Set the mouse capture behaviour ('onclick' by default).\n"
     "\n"
     "Note: Use 'seamless' mode for touch screens.",
     choices32, 4},
    {"mouse", "mouse_middle_release", "bool", "on",
     "Release the captured mouse by middle-clicking, and also capture it in seamless\n"
     "mode ('on' by default).",
     NULL, 0},
    {"mouse", "mouse_multi_display_aware", "bool", "on",
     "Allow seamless mouse behavior and mouse pointer release to work in fullscreen\n"
     "mode on systems with more than one display ('on' by default).\n"
     "\n"
     "Note: You should disable this if it incorrectly detects multiple displays\n"
     "      when only one should actually be used. This might happen if you are\n"
     "      using mirrored display mode or using an AV receiver's HDMI input for\n"
     "      audio-only listening.",
     NULL, 0},
    {"mouse", "mouse_sensitivity", "string", "100",
     "Set global mouse sensitivity (100 by default).\n"
     "\n"
     "  X,Y:      Set X and Y axis sensitivity separately as percentages (e.g.,\n"
     "            100,150). The two values can be separated by a space or a semicolon\n"
     "            as well.\n"
     "\n"
     "Notes:\n"
     "  - Negative values invert an axis, zero disables it.\n"
     "\n"
     "  - Sensitivity can be fine-tuned futher per mouse interface with the internal\n"
     "    MOUSECTL.COM command.",
     NULL, 0},
    {"mouse", "mouse_raw_input", "bool", "on",
     "Bypass the mouse acceleration and sensitivity settings of the host operating\n"
     "system ('on' by default). Works in fullscreen or when the mouse is captured\n"
     "in windowed mode.",
     NULL, 0},
    {"mouse", "builtin_dos_mouse_driver", "string", "on",
     "Built-in DOS mouse driver mode ('on' by default). It bypasses the PS/2 and\n"
     "serial (COM) ports and communicates with the mouse directly. This results in\n"
     "lower input lag, smoother movement, and increased mouse responsiveness, so only\n"
     "disable it and load a real DOS mouse driver if it's really necessary (e.g., if a\n"
     "game is not compatible with the built-in driver).\n"
     "\n"
     "Notes:\n"
     "  - The `ps2_mouse_model` and `com_mouse_model` settings have no effect on the\n"
     "    built-in driver.\n"
     "\n"
     "  - The driver is auto-disabled if you boot into real MS-DOS or Windows 9x\n"
     "    under DOSBox. Under Windows 3.1, the driver is not disabled, but the\n"
     "    Windows 3.1 mouse driver takes over.\n"
     "\n"
     "  - To use a real DOS mouse driver (e.g., MOUSE.COM or CTMOUSE.EXE), configure\n"
     "    the mouse type with `ps2_mouse_model` or `com_mouse_model`, then load the\n"
     "    driver.",
     choices37, 3},
    {"mouse", "builtin_dos_mouse_driver_model", "string", "2button",
     "Set the mouse model to be simulated by the built-in DOS mouse driver ('2button'\n"
     "by default).",
     choices38, 3},
    {"mouse", "builtin_dos_mouse_driver_move_threshold", "string", "1",
     "The smallest amount of mouse movement that will be reported to the guest\n"
     "(1 by default). Some DOS games cannot properly respond to small movements, which\n"
     "were hard to achieve using the imprecise ball mice of the era; in such case\n"
     "increase the amount to the smallest value that results in a proper cursor\n"
     "motion. Possible values:\n"
     "\n"
     "  1-9:  The smallest amount of movement to report, for both horizontal and\n"
     "        vertical axes. 1 reports all the movements (default).\n"
     "\n"
     "  x,y:  Separate values for horizontal and vertical axes, can be separated by\n"
     "        spaces, commas, or semicolons.\n"
     "\n"
     "List of known games requiring the threshold to be set to 2:\n"
     "  - Ultima Underworld: The Stygian Abyss\n"
     "  - Ultima Underworld II: Labyrinth of Worlds",
     NULL, 0},
    {"mouse", "builtin_dos_mouse_driver_options", "string", "",
     "Additional built-in DOS mouse driver settings as a list of space or comma\n"
     "separated options (unset by default). Possible values:\n"
     "\n"
     "  immediate:       Update mouse movement counters immediately, without waiting\n"
     "                   for interrupt. May improve mouse latency in fast-paced games\n"
     "                   (arcade, FPS, etc.), but might cause issues in some titles.\n"
     "                   List of known incompatible games:\n"
     "                     - Ultima Underworld: The Stygian Abyss\n"
     "                     - Ultima Underworld II: Labyrinth of Worlds\n"
     "                   Please report other incompatible games so we can update this\n"
     "                   list.\n"
     "\n"
     "  modern:          If provided, v7.0+ Microsoft mouse driver behaviour is\n"
     "                   emulated, otherwise the v6.0 and earlier behaviour (the two\n"
     "                   are slightly incompatible). Only 'Descent II' with the\n"
     "                   official Voodoo patch has been found to require the v7.0+\n"
     "                   behaviour so far.\n"
     "\n"
     "  no-granularity:  Disables the mouse position granularity. Only enable if the\n"
     "                   game needs it. Only 'Joan of Arc: Siege & the Sword' in\n"
     "                   Hercules mode has been found to require disabled granularity\n"
     "                   so far.",
     NULL, 0},
    {"mouse", "ps2_mouse_model", "string", "explorer",
     "Set the PS/2 AUX port mouse model, or in other words, the type of the virtual\n"
     "mouse plugged into the emulated PS/2 mouse port ('explorer' by default). The\n"
     "setting has no effect on the built-in mouse driver (see 'dos_mouse_driver').",
     choices41, 4},
    {"mouse", "com_mouse_model", "string", "wheel+msm",
     "Set the default COM (serial) mouse model, or in other words, the type of the\n"
     "virtual mouse plugged into the emulated COM ports ('wheel+msm' by default).\n"
     "The setting has no effect on the built-in mouse driver (see 'dos_mouse_driver').\n"
     "\n"
     "Note: Enable COM port mice in the [serial] section.",
     choices42, 7},
    {"mouse", "vmware_mouse", "bool", "on",
     "VMware mouse interface ('on' by default). Fully compatible only with 3rd party\n"
     "Windows 3.1 driver.\n"
     "\n"
     "Note: Requires PS/2 mouse to be enabled.",
     NULL, 0},
    {"mouse", "virtualbox_mouse", "bool", "on",
     "VirtualBox mouse interface ('on' by default). Fully compatible only with 3rd\n"
     "party Windows 3.1 driver.\n"
     "\n"
     "Note: Requires PS/2 mouse to be enabled.",
     NULL, 0},
    {"mixer", "nosound", "bool", "off",
     "Enable silent mode ('off' by default). Sound is still emulated in silent mode,\n"
     "but DOSBox outputs no sound to the host. Capturing the emulated audio output to\n"
     "a WAV file works in silent mode.",
     NULL, 0},
    {"mixer", "rate", "int", "48000",
     "Sample rate of DOSBox's internal audio mixer in Hz (48000 by default). Valid\n"
     "range is 8000 to 96000 Hz. The vast majority of consumer-grade audio hardware\n"
     "uses a native rate of 48000 Hz. Recommend leaving this as-is unless you have\n"
     "good reason to change it. The OS will most likely resample non-standard sample\n"
     "rates to 48000 Hz anyway.",
     NULL, 0},
    {"mixer", "blocksize", "int", "512",
     "Block size of the host audio device in sample frames (512 by default). Valid\n"
     "range is 64 to 8192. Should be set to power-of-two values (e.g., 256, 512, 1024,\n"
     "etc.) Larger values might help with sound stuttering but will introduce more\n"
     "latency. Also see 'negotiate'.",
     NULL, 0},
    {"mixer", "prebuffer", "int", "20",
     "How many milliseconds of sound to render in advance on top of 'blocksize'\n"
     "(20 by default). Larger values might help with sound stuttering but will\n"
     "introduce more latency.",
     NULL, 0},
    {"mixer", "negotiate", "bool", "on",
     "Negotiate a possibly better 'blocksize' setting (on by default). Enable it if\n"
     "you're not getting audio or the sound is stuttering with your 'blocksize'\n"
     "setting. Disable it to force the manually set 'blocksize' value.",
     NULL, 0},
    {"mixer", "compressor", "bool", "on",
     "Enable the auto-leveling compressor on the master channel to prevent clipping\n"
     "of the audio output ('on' by default). Possible values:\n"
     "\n"
     "  off:  Disable compressor.\n"
     "  on:   Enable compressor (default).",
     NULL, 0},
    {"mixer", "crossfeed", "string", "off",
     "Set crossfeed on the OPL and CMS (Gameblaster) mixer channels ('off' by\n"
     "default). Many games pan the instruments 100%% left and 100%% right in the\n"
     "stereo field on these audio devices which is unpleasant to listen to in\n"
     "headphones. With crossfeed enabled, a portion of the left channel signal is\n"
     "mixed into the right channel and vice versa, creating a more natural listening\n"
     "experience.\n"
     "\n"
     "Notes:\n"
     "  - Use the MIXER command to apply crossfeed to other audio channels as well\n"
     "    and to fine-tune the crossfeed strength per channel.",
     choices51, 5},
    {"mixer", "reverb", "string", "off",
     "Reverb effect that adds a sense of space to the sound ('off') by default.\n"
     "\n"
     "Notes:\n"
     "  - The presets apply a noticeable amount of reverb to the synth mixer channels\n"
     "    (except for synths with built-in reverb; e.g., the Roland MT-32), and a\n"
     "    subtle amount to the digital audio channels.\n"
     "\n"
     "  - Use the MIXER command to fine-tune the reverb levels per channel.",
     choices52, 7},
    {"mixer", "chorus", "string", "off",
     "Chorus effect that adds a sense of stereo movement to the sound ('off' by\n"
     "default).\n"
     "\n"
     "Notes:\n"
     "  - The presets apply the chorus effect to the synth channels only (except\n"
     "    for synths with built-in chorus; e.g. the Roland MT-32).\n"
     "\n"
     "  - Use the MIXER command to fine-tune the chorus levels per channel.",
     choices53, 5},
    {"mixer", "denoiser", "bool", "on",
     "Remove low-level residual noise from the output of the OPL synth and the Roland\n"
     "Sound Canvas ('on' by default). The emulation of these devices is accurate to\n"
     "the original hardware units, which includes the emulation of a very low-level\n"
     "semi-random noise. Although this is authentic, most people would find it\n"
     "slightly annoying. Possible values:\n"
     "\n"
     "  off:  Disable the denoiser.\n"
     "\n"
     "  on:   Enable the denoiser on the OPL and SOUNDCANVAS channels (default).\n"
     "        The denoiser does not introduce any sound quality degradation; it only\n"
     "        removes the barely audible residual noise in quiet passages.",
     NULL, 0},
    {"mt32", "model", "string", "auto",
     "Roland MT-32/CM-32L model to use ('auto' by default). You must have the ROM\n"
     "files for the selected model available (see 'romdir'). The lookup for the best\n"
     "models is performed in order as listed.\n"
     "\n"
     "Notes:\n"
     "  - Run `MIXER /LISTMIDI` to see the list of available models.\n"
     "\n"
     "  - This is *NOT* a General MIDI compatible MIDI device; only use it if the\n"
     "    game is known to support Roland MT-32 MIDI (which predates General MIDI).",
     choices55, 17},
    {"mt32", "romdir", "string", "",
     "The directory containing the Roland MT-32/CM-32L ROMs (unset by default).\n"
     "The directory can be absolute or relative, or leave it unset to use the\n"
     "'mt32-roms' directory in your DOSBox configuration directory. Other common\n"
     "system locations will be checked as well.\n"
     "\n"
     "Notes:\n"
     "  - The file names of the ROM files do not matter; the ROMS are identified\n"
     "    by their checksums.\n"
     "\n"
     "  - Both interleaved and non-interlaved ROM files are supported.",
     NULL, 0},
    {"mt32", "mt32_filter", "string", "off",
     "Filter for the Roland MT-32/CM-32L audio output ('off' by default).\n"
     "\n"
     "  off:       Don't filter the output (default).",
     NULL, 0},
    {"fluidsynth", "soundfont", "string", "default.sf2",
     "Name or path of SoundFont file to use ('default.sf2' by default). The SoundFont\n"
     "will be looked up in the following locations in order:\n"
     "\n"
     "  - The user-defined SoundFont directory (see 'soundfont_dir').\n"
     "  - The 'soundfonts' directory in your DOSBox configuration directory.\n"
     "  - Other common system locations.\n"
     "\n"
     "The '.sf2' extension can be omitted. You can use paths relative to the above\n"
     "locations or absolute paths as well.\n"
     "\n"
     "Note: Run `MIXER /LISTMIDI` to see the list of available SoundFonts.",
     NULL, 0},
    {"fluidsynth", "soundfont_dir", "string", "",
     "Extra user-defined SoundFont directory (unset by default). If this is set,\n"
     "SoundFonts are looked up in this directory first, then in the the standard\n"
     "system locations.",
     NULL, 0},
    {"fluidsynth", "soundfont_volume", "int", "100",
     "Set the SoundFont's volume as a percentage (100 by default). This is useful for\n"
     "normalising the volume of different SoundFonts. The percentage value can range\n"
     "from 1 to 800.",
     NULL, 0},
    {"fluidsynth", "fsynth_chorus", "string", "auto",
     "Configure the FluidSynth chorus ('auto' by default).\n"
     "\n"
     "  auto:      Automatically apply optimised settings for common SoundFonts, or\n"
     "             enable chorus with the default settings for all other Soundfonts\n"
     "             (default).\n"
     "\n"
     "  on:        Always enable chorus.\n"
     "  off:       Disable chorus.\n"
     "\n"
     "Note: You can disable the FluidSynth chorus and enable the mixer-level chorus\n"
     "      on the FluidSynth channel instead, or enable both chorus effects at the\n"
     "      same time. Whether this sounds good depends on the SoundFont and the\n"
     "      chorus settings being used.",
     NULL, 0},
    {"fluidsynth", "fsynth_reverb", "string", "auto",
     "Configure the FluidSynth reverb ('auto' by default).\n"
     "\n"
     "  auto:      Automatically apply optimised settings for common SoundFonts, or\n"
     "             enable reverb with the default settings for all other Soundfonts\n"
     "             (default).\n"
     "\n"
     "  on:        Enable reverb.\n"
     "  off:       Disable reverb.\n"
     "\n"
     "Note: You can disable the FluidSynth reverb and enable the mixer-level reverb\n"
     "      on the FluidSynth channel instead, or enable both reverb effects at the\n"
     "      same time. Whether this sounds good depends on the SoundFont and the\n"
     "      reverb settings being used.",
     NULL, 0},
    {"fluidsynth", "fsynth_filter", "string", "off",
     "Filter for the FluidSynth audio output ('off' by default).\n"
     "\n"
     "  off:       Don't filter the output (default).",
     NULL, 0},
    {"midi", "mididevice", "string", "port",
     "Set where MIDI data from the emulated MPU-401 MIDI interface is sent\n"
     "('port' by default).",
     choices64, 4},
    {"midi", "midiconfig", "string", "",
     "Configuration options for the selected MIDI device (unset by default).\n"
     "Notes:\n"
     "\n"
     "  - The setting has no effect when using the internal synthesizers\n"
     "    ('mididevice = fluidsynth', 'mt32', or 'soundcanvas').\n"
     "\n"
     "  - If you're using a physical rev.0 Roland MT-32, the hardware may require a\n"
     "    delay to prevent buffer overflows. You can enable this with 'delaysysex'\n"
     "    after the port ID or name (e.g., 'midiconfig = 2 delaysysex').",
     NULL, 0},
    {"midi", "mpu401", "string", "intelligent",
     "MPU-401 mode to emulate ('intelligent' by default).",
     choices66, 3},
    {"midi", "raw_midi_output", "bool", "off",
     "Enable raw, unaltered MIDI output ('off' by default). The MIDI drivers of many\n"
     "games don't fully conform to the MIDI standard, which makes editing the MIDI\n"
     "recordings of these games very error-prone and cumbersome in MIDI sequencers,\n"
     "often resulting in hanging or missing notes. DOSBox corrects the MIDI output of\n"
     "such games by default. This results in no audible difference whatsoever; it only\n"
     "affects the representation of the MIDI data.\n"
     "\n"
     "You should only enable 'raw_midi_output' if you really need to capture the raw,\n"
     "unaltered MIDI output of a program, e.g. when working with music applications,\n"
     "or when debugging MIDI issues.",
     NULL, 0},
    {"sblaster", "sbtype", "string", "sb16",
     "Sound Blaster model to emulate ('sb16' by default). The models auto-selected\n"
     "with 'oplmode' and 'cms' on 'auto' are also listed.\n"
     "\n"
     "Notes:\n"
     "  - Creative Music System was later rebranded to Game Blaster; they are the\n"
     "    same card.\n"
     "\n"
     "  - The 'ess' option is for getting ESS Enhanced FM music via the card's ESFM\n"
     "    synthesiser in games that support it. The ESS DAC is not emulated but the\n"
     "    card is Sound Blaster Pro compatible; just configure the game for Sound\n"
     "    Blaster digital sound.",
     choices68, 8},
    {"sblaster", "sbbase", "hex", "220",
     "The IO address of the Sound Blaster (220 by default).\n"
     "Possible values: 220, 240, 260, 280, 2a0, 2c0, 2e0, 300",
     choices69, 8},
    {"sblaster", "irq", "int", "7",
     "The IRQ number of the Sound Blaster (7 by default).\n"
     "Possible values: 3, 5, 7, 9, 10, 11, 12",
     choices70, 7},
    {"sblaster", "dma", "int", "1",
     "The DMA channel of the Sound Blaster (1 by default).\n"
     "Possible values: 0, 1, 3, 5, 6, 7",
     choices71, 6},
    {"sblaster", "hdma", "int", "5",
     "The High DMA channel of the Sound Blaster 16 (5 by default).\n"
     "Possible values: 0, 1, 3, 5, 6, 7",
     choices72, 6},
    {"sblaster", "sbmixer", "bool", "on",
     "Allow the Sound Blaster mixer to modify volume levels ('on' by default).\n"
     "Sound Blaster Pro 1 and later cards allow programs to set the volume of the\n"
     "digital audio (DAC), FM synth, and CD Audio output. These correspond to the\n"
     "SB, OPL, and CDAUDIO DOSBox mixer channels, respectively. Possible values:\n"
     "\n"
     "  on:   The final level of the above channels is a combination of the volume\n"
     "        set by the program, and the volume set in the DOSBox mixer.\n"
     "\n"
     "  off:  Only the DOSBox mixer determines the volume of these channels.\n"
     "\n"
     "Note: Some games change the volume levels dynamically (e.g., lower the FM music\n"
     "      volume when speech is playing); it's best to leave 'sbmixer' enabled for\n"
     "      such games.",
     NULL, 0},
    {"sblaster", "sbwarmup", "int", "100",
     "Silence initial DMA audio after card power-on, in milliseconds (100 by default).\n"
     "This mitigates pops heard when starting many SB-based games. Reduce this if you\n"
     "notice intial playback is missing audio.",
     NULL, 0},
    {"sblaster", "sb_filter", "string", "modern",
     "Type of filter to emulate for the Sound Blaster digital sound output ('modern'\n"
     "by default).\n"
     "\n"
     "  auto:      Use the appropriate filter determined by 'sbtype'.\n"
     "\n"
     "  sb1, sb2, sbpro1, sbpro2, sb16:\n"
     "             Use the filter of this Sound Blaster model.\n"
     "\n"
     "  modern:    Use linear interpolation upsampling that acts as a low-pass\n"
     "             filter; this is the legacy DOSBox behaviour (default).\n"
     "\n"
     "  off:       Don't filter the output.",
     NULL, 0},
    {"sblaster", "sb_filter_always_on", "bool", "off",
     "Force the Sound Blaster Pro 2 filter to be always on ('off' by default).\n"
     "Other Sound Blaster models don't allow toggling the filter in software.",
     NULL, 0},
    {"sblaster", "oplmode", "string", "auto",
     "OPL model to emulate ('auto' by default).\n"
     "\n"
     "Notes:\n"
     "  - 'sbtype = none' and 'oplmode = opl2' emulates the original AdLib card.\n"
     "  - Only 'oplmode = esfm' is not enough to get ESS Enhanced FM music in games;\n"
     "    you'll also need to set 'sbtype = ess'. 'oplmode = esfm' is useful to\n"
     "    get ESFM-flavoured OPL with original Sound Blaster models.",
     choices77, 8},
    {"sblaster", "opl_fadeout", "string", "off",
     "Fade out hanging notes on the OPL synth ('off' by default).\n"
     "\n"
     "  off:       Don't fade out hanging notes (default).\n"
     "\n"
     "  fade:      Fade out hanging notes. You should only enable this in games that\n"
     "             sometimes play hanging notes that never stop (e.g., Bard's Tale).",
     NULL, 0},
    {"sblaster", "opl_remove_dc_bias", "bool", "off",
     "Remove DC bias from the OPL output ('off' by default). This should only be used\n"
     "as a last resort to fix popping in games that play PCM audio using the OPL\n"
     "synthesiser on a Sound Blaster or AdLib card, such as in: Golden Eagle (1991),\n"
     "Wizardry 6 (1990), and Wizardry 7 (1992). Please open an issue ticket if you\n"
     "find other affected games.",
     NULL, 0},
    {"sblaster", "opl_filter", "string", "auto",
     "Type of filter to emulate for the Sound Blaster OPL output ('auto' by default).\n"
     "\n"
     "  auto:      Use the appropriate filter determined by 'sbtype' (default).\n"
     "\n"
     "  sb1, sb2, sbpro1, sbpro2, sb16:\n"
     "             Use the filter of this Sound Blaster model.\n"
     "\n"
     "  off:       Don't filter the output.",
     NULL, 0},
    {"sblaster", "cms", "string", "auto",
     "Enable CMS emulation ('auto' by default).",
     choices81, 3},
    {"sblaster", "cms_filter", "string", "on",
     "Filter for the Sound Blaster CMS output ('on' by default).\n"
     "\n"
     "  on:        Filter the output (default).\n"
     "  off:       Don't filter the output.",
     NULL, 0},
    {"gus", "gus", "bool", "off",
     "Enable Gravis UltraSound emulation ('off' by default). Many games and all demos\n"
     "upload their own sounds, but some rely on the instrument patch files included\n"
     "with the GUS for MIDI playback (see 'ultradir' for details). Some games also\n"
     "require ULTRAMID.EXE to be loaded prior to starting the game.\n"
     "\n"
     "Note: The default settings of base address 240, IRQ 5, and DMA 3 have been\n"
     "      chosen so the GUS can coexist with a Sound Blaster card. This works fine\n"
     "      for the majority of programs, but some games and demos expect the GUS\n"
     "      factory defaults of base address 220, IRQ 11, and DMA 1. The default\n"
     "      IRQ 11 is also problematic with specific versions of the DOS4GW extender\n"
     "      that cannot handle IRQs above 7.",
     NULL, 0},
    {"gus", "gusbase", "hex", "240",
     "The IO base address of the Gravis UltraSound (240 by default).\n"
     "Possible values: 210, 220, 230, 240, 250, 260",
     choices84, 6},
    {"gus", "gusirq", "int", "5",
     "The IRQ number of the Gravis UltraSound (5 by default).\n"
     "Possible values: 2, 3, 5, 7, 11, 12, 15",
     choices85, 7},
    {"gus", "gusdma", "int", "3",
     "The DMA channel of the Gravis UltraSound (3 by default).\n"
     "Possible values: 1, 3, 5, 6, 7",
     choices86, 5},
    {"gus", "gus_filter", "string", "on",
     "Filter for the Gravis UltraSound audio output ('on' by default).\n"
     "\n"
     "  on:        Filter the output (default).\n"
     "  off:       Don't filter the output.",
     NULL, 0},
    {"gus", "ultradir", "string", "C:\\\\ULTRASND",
     "Path to the UltraSound directory ('C:\\ULTRASND' by default). This should have a\n"
     "'MIDI' subdirectory containing the patches (instrument files) required by some\n"
     "games for MIDI music playback. Not all games need these patches; many GUS-native\n"
     "games and all demos upload their own custom sounds instead.",
     NULL, 0},
    {"imfc", "imfc", "bool", "off",
     "Enable the IBM Music Feature Card ('off' by default).",
     NULL, 0},
    {"imfc", "imfc_base", "hex", "2a20",
     "The IO base address of the IBM Music Feature Card ('2A20' by default).\n"
     "Possible values: 2A20, 2A30",
     choices90, 2},
    {"imfc", "imfc_irq", "int", "3",
     "The IRQ number of the IBM Music Feature Card (3 by default).\n"
     "Possible values: 2, 3, 4, 5, 6, 7",
     choices91, 6},
    {"imfc", "imfc_filter", "string", "on",
     "Filter for the IBM Music Feature Card output ('on' by default).\n"
     "\n"
     "  on:        Filter the output (default).\n"
     "  off:       Don't filter the output.",
     NULL, 0},
    {"innovation", "innovation", "string", "off",
     "Innovation SSI-2001 sound card emulation ('off' by default). The SSI-2001 and\n"
     "Microprose's \"The Entertainer\" variant use the iconic MOS 6581 SID chip of the\n"
     "Commodore 64 personal computer from the 1980s. Only 15 games are known to\n"
     "support these cards.",
     choices93, 3},
    {"innovation", "innovation_sid_filter", "int", "50",
     "Adjusts the 6581's filtering strength as a percentage from 0 to 100 (50 by\n"
     "default). The SID's analog filtering meant that each chip was physically unique.",
     NULL, 0},
    {"innovation", "innovation_filter", "string", "off",
     "Filter for the Innovation audio output ('off' by default).\n"
     "\n"
     "  off:       Don't filter the output (default).",
     NULL, 0},
    {"speaker", "lpt_dac", "string", "none",
     "Type of DAC plugged into the parallel port ('none' by default).",
     choices96, 5},
    {"speaker", "lpt_dac_filter", "string", "on",
     "Filter for the LPT DAC audio device(s) ('on' by default).\n"
     "\n"
     "  on:        Filter the output (default).\n"
     "  off:       Don't filter the output.",
     NULL, 0},
    {"speaker", "pcspeaker", "string", "impulse",
     "PC speaker emulation model ('impulse' by default).",
     choices98, 4},
    {"speaker", "pcspeaker_filter", "string", "on",
     "Filter for the PC speaker output ('on' by default).\n"
     "\n"
     "  on:        Filter the output (default).\n"
     "  off:       Don't filter the output.",
     NULL, 0},
    {"speaker", "ps1audio", "bool", "off",
     "Enable IBM PS/1 Audio emulation ('off' by default).",
     NULL, 0},
    {"speaker", "ps1audio_filter", "string", "on",
     "Filter for the PS/1 Audio synth output ('on' by default).\n"
     "\n"
     "  on:        Filter the output (default).\n"
     "  off:       Don't filter the output.",
     NULL, 0},
    {"speaker", "ps1audio_dac_filter", "string", "on",
     "Filter for the PS/1 Audio DAC output ('on' by default).\n"
     "\n"
     "  on:        Filter the output (default).\n"
     "  off:       Don't filter the output.",
     NULL, 0},
    {"speaker", "tandy", "string", "auto",
     "Set the Tandy/PCjr 3 Voice sound emulation ('auto') by default.",
     choices103, 4},
    {"speaker", "tandy_fadeout", "string", "off",
     "Fade out the Tandy synth output after the last IO port write ('off' by default).\n"
     "\n"
     "  off:       Don't fade out; residual output will play forever (default).\n"
     "  on:        Wait 0.5s before fading out over a 0.5s period.",
     NULL, 0},
    {"speaker", "tandy_filter", "string", "on",
     "Filter for the Tandy synth output ('on' by default).\n"
     "\n"
     "  on:        Filter the output (default).\n"
     "  off:       Don't filter the output.",
     NULL, 0},
    {"speaker", "tandy_dac_filter", "string", "on",
     "Filter for the Tandy DAC output ('on' by default).\n"
     "\n"
     "  on:        Filter the output (default).\n"
     "  off:       Don't filter the output.",
     NULL, 0},
    {"disknoise", "hard_disk_noise", "string", "off",
     "Enable emulated hard disk noises ('off' by default). Plays spinning disk and\n"
     "seek noise sounds when enabled. It's recommended to set 'hard_disk_speed' to\n"
     "lower than 'maximum' for an authentic experience.\n"
     "\n"
     "Note: You can customise the disk noise volume by changing the volume of the\n"
     "      `DISKNOISE` mixer channel.",
     choices107, 3},
    {"disknoise", "floppy_disk_noise", "string", "off",
     "Enable emulated floppy disk noises ('off' by default). Plays spinning disk and\n"
     "seek noise sounds when enabled. It's recommended to set 'floppy_disk_speed' to\n"
     "lower than 'maximum' for an authentic experience.\n"
     "\n"
     "Note: You can customise the disk noise volume by changing the volume of the\n"
     "      `DISKNOISE` mixer channel.",
     choices108, 3},
    {"reelmagic", "reelmagic", "string", "off",
     "ReelMagic (aka REALmagic) MPEG playback support ('off' by default).\n"
     "\n"
     "  off:       Disable support (default).\n"
     "  cardonly:  Initialize the card without loading the FMPDRV.EXE driver.\n"
     "  on:        Initialize the card and load the FMPDRV.EXE on startup.",
     NULL, 0},
    {"reelmagic", "reelmagic_key", "string", "auto",
     "Set the 32-bit magic key used to decode the game's videos ('auto' by default).\n"
     "\n"
     "  auto:      Use the built-in routines to determine the key (default).\n"
     "  common:    Use the most commonly found key, which is 0x40044041.\n"
     "  thehorde:  Use The Horde's key, which is 0xC39D7088.",
     NULL, 0},
    {"reelmagic", "reelmagic_fcode", "int", "0",
     "Override the frame rate code used during video playback (0 by default).\n"
     "\n"
     "  0:       No override: attempt automatic rate discovery (default).\n"
     "\n"
     "  1 to 7:  Override the frame rate to one the following (use 1 through 7):\n"
     "           1=23.976, 2=24, 3=25, 4=29.97, 5=30, 6=50, or 7=59.94 FPS.",
     NULL, 0},
    {"joystick", "joysticktype", "string", "auto",
     "Type of joystick to emulate ('auto' by default).\n"
     "\n"
     "Note: Remember to reset DOSBox's mapperfile if you saved it earlier.",
     choices112, 8},
    {"joystick", "timed", "bool", "on",
     "Enable timed intervals for axis ('on' by default). Experiment with this option\n"
     "if your joystick drifts away.",
     NULL, 0},
    {"joystick", "autofire", "bool", "off",
     "Fire continuously as long as the button is pressed ('off' by default)",
     NULL, 0},
    {"joystick", "swap34", "bool", "off",
     "Swap the 3rd and the 4th axis ('off' by default). Can be useful for certain\n"
     "joysticks.",
     NULL, 0},
    {"joystick", "buttonwrap", "bool", "off",
     "Enable button wrapping at the number of emulated buttons ('off' by default).",
     NULL, 0},
    {"joystick", "circularinput", "bool", "off",
     "Enable translation of circular input to square output ('off' by default).\n"
     "Try enabling this if your left analog stick can only move in a circle.",
     NULL, 0},
    {"joystick", "deadzone", "int", "10",
     "Percentage of motion to ignore (10 by default). Valid range is 0 to 100.\n"
     "100 turns the stick into a digital one.",
     NULL, 0},
    {"joystick", "use_joy_calibration_hotkeys", "bool", "off",
     "Enable hotkeys to allow realtime calibration of the joystick's X and Y axes\n"
     "('off' by default). Only consider this as a last resort if in-game calibration\n"
     "doesn't work correctly. Instructions:\n"
     "\n"
     "  - Press Ctrl/Cmd+Arrow-keys adjust the axis' scalar value:\n"
     "      - Left and Right diminish or magnify the x-axis scalar, respectively.\n"
     "      - Down and Up diminish or magnify the y-axis scalar, respectively.\n"
     "\n"
     "  - Press Alt+Arrow-keys adjust the axis' offset position:\n"
     "      - Left and Right shift X-axis offset in the given direction.\n"
     "      - Down and Up shift the Y-axis offset in the given direction.\n"
     "\n"
     "  - Reset the X and Y calibration using Ctrl+Delete and Ctrl+Home, respectively.\n"
     "\n"
     "Each tap will report X or Y calibration values you can set below. When you find\n"
     "parameters that work, quit the game, switch this setting back to disabled, and\n"
     "populate the reported calibration parameters.",
     NULL, 0},
    {"joystick", "joy_x_calibration", "string", "auto",
     "Apply X-axis calibration parameters from the hotkeys ('auto' by default).",
     NULL, 0},
    {"joystick", "joy_y_calibration", "string", "auto",
     "Apply Y-axis calibration parameters from the hotkeys ('auto' by default).",
     NULL, 0},
    {"serial", "serial1", "list", "",
     "Set type of device connected to the COM1 port ('dummy' by default).\n"
     "\n"
     "Additional parameters must be on the same line in the form of PARAMETER:VALUE.\n"
     "The optional 'irq' parameter is common for all types. Available parameters:\n"
     "\n"
     "  - for 'mouse':      model (optional; overrides the 'com_mouse_model' setting).\n"
     "\n"
     "  - for 'direct':     realport (required), rxdelay (optional).\n"
     "                      (e.g., realport:COM1, realport:ttyS0).\n"
     "\n"
     "  - for 'modem':      listenport, sock, bps (all optional).\n"
     "\n"
     "  - for 'nullmodem':  server, rxdelay, txdelay, telnet, usedtr,\n"
     "                      transparent, port, inhsocket, sock (all optional).\n"
     "\n"
     "The 'sock' parameter specifies the protocol to use at both sides of the\n"
     "connection. Valid values are 0 for TCP, and 1 for ENet reliable UDP.\n"
     "Example:\n"
     "  serial1=modem listenport:5000 sock:1",
     choices122, 6},
    {"serial", "serial2", "list", "",
     "Set type of device connected to the COM1 port ('dummy' by default).\n"
     "\n"
     "Additional parameters must be on the same line in the form of PARAMETER:VALUE.\n"
     "The optional 'irq' parameter is common for all types. Available parameters:\n"
     "\n"
     "  - for 'mouse':      model (optional; overrides the 'com_mouse_model' setting).\n"
     "\n"
     "  - for 'direct':     realport (required), rxdelay (optional).\n"
     "                      (e.g., realport:COM1, realport:ttyS0).\n"
     "\n"
     "  - for 'modem':      listenport, sock, bps (all optional).\n"
     "\n"
     "  - for 'nullmodem':  server, rxdelay, txdelay, telnet, usedtr,\n"
     "                      transparent, port, inhsocket, sock (all optional).\n"
     "\n"
     "The 'sock' parameter specifies the protocol to use at both sides of the\n"
     "connection. Valid values are 0 for TCP, and 1 for ENet reliable UDP.\n"
     "Example:\n"
     "  serial1=modem listenport:5000 sock:1",
     choices123, 6},
    {"serial", "serial3", "list", "",
     "Set type of device connected to the COM1 port ('dummy' by default).\n"
     "\n"
     "Additional parameters must be on the same line in the form of PARAMETER:VALUE.\n"
     "The optional 'irq' parameter is common for all types. Available parameters:\n"
     "\n"
     "  - for 'mouse':      model (optional; overrides the 'com_mouse_model' setting).\n"
     "\n"
     "  - for 'direct':     realport (required), rxdelay (optional).\n"
     "                      (e.g., realport:COM1, realport:ttyS0).\n"
     "\n"
     "  - for 'modem':      listenport, sock, bps (all optional).\n"
     "\n"
     "  - for 'nullmodem':  server, rxdelay, txdelay, telnet, usedtr,\n"
     "                      transparent, port, inhsocket, sock (all optional).\n"
     "\n"
     "The 'sock' parameter specifies the protocol to use at both sides of the\n"
     "connection. Valid values are 0 for TCP, and 1 for ENet reliable UDP.\n"
     "Example:\n"
     "  serial1=modem listenport:5000 sock:1",
     choices124, 6},
    {"serial", "serial4", "list", "",
     "Set type of device connected to the COM1 port ('dummy' by default).\n"
     "\n"
     "Additional parameters must be on the same line in the form of PARAMETER:VALUE.\n"
     "The optional 'irq' parameter is common for all types. Available parameters:\n"
     "\n"
     "  - for 'mouse':      model (optional; overrides the 'com_mouse_model' setting).\n"
     "\n"
     "  - for 'direct':     realport (required), rxdelay (optional).\n"
     "                      (e.g., realport:COM1, realport:ttyS0).\n"
     "\n"
     "  - for 'modem':      listenport, sock, bps (all optional).\n"
     "\n"
     "  - for 'nullmodem':  server, rxdelay, txdelay, telnet, usedtr,\n"
     "                      transparent, port, inhsocket, sock (all optional).\n"
     "\n"
     "The 'sock' parameter specifies the protocol to use at both sides of the\n"
     "connection. Valid values are 0 for TCP, and 1 for ENet reliable UDP.\n"
     "Example:\n"
     "  serial1=modem listenport:5000 sock:1",
     choices125, 6},
    {"serial", "phonebookfile", "string", "phonebook.txt",
     "File used to map fake phone numbers to addresses\n"
     "('phonebook.txt' by default).",
     NULL, 0},
    {"dos", "xms", "bool", "on",
     "Enable XMS memory support ('on' by default).",
     NULL, 0},
    {"dos", "ems", "string", "on",
     "Enable EMS memory support ('on' by default).",
     choices128, 4},
    {"dos", "umb", "bool", "on",
     "Enable UMB memory support ('on' by default).",
     NULL, 0},
    {"dos", "pcjr_memory_config", "string", "expanded",
     "Set PCjr memory layout ('expanded' by default).",
     choices130, 2},
    {"dos", "ver", "string", "5.0",
     "Set DOS version in MAJOR.MINOR format (5.0 by default). A single number is\n"
     "treated as the major version. Common settings are 3.3, 5.0, 6.22, and 7.1.",
     NULL, 0},
    {"dos", "locale_period", "string", "historic",
     "Set which era of locale data to use ('historic' by default).",
     choices132, 2},
    {"dos", "country", "string", "1",
     "Set the DOS country code ('1' by default, which stands for US English). This\n"
     "affects country-specific information such as date, time, and decimal formats.\n"
     "\n"
     "Note: The list of country codes can be displayed using the '--list-countries'\n"
     "      command-line argument.",
     NULL, 0},
    {"dos", "keyboard_layout", "string", "us",
     "Set the keyboard layout ('us' by default). The layout can be followed by the\n"
     "code page number to override the default one selected by the layout; e.g.,\n"
     "'uk 850' sets the British layout with a Western European code page (screen\n"
     "font).\n"
     "\n"
     "Notes:\n"
     "  - On real MS-DOS, you must configure the keyboard layout and the screen font\n"
     "    separately; DOSBox Staging sets both from the provided layout and code.\n"
     "\n"
     "  - The list of keyboard layout codes can be displayed using the\n"
     "    '--list-layouts' command-line argument; e.g., 'uk' is the British English\n"
     "    layout. \n"
     "\n"
     "  - The list of code pages codes can be displayed using the\n"
     "    '--list-code-pages' command-line argument; e.g., `437` is the original\n"
     "    OEM-US code page.\n"
     "\n"
     "  - Use the 'KEYB' command to manage keyboard layouts and code pages at\n"
     "    runtime (run 'KEYB /?' for details).\n"
     "\n"
     "  - Use the 'CHCP' command to change the code page (screen font) only while\n"
     "    keeping the current keyboard layout (run 'CHCP /?' for details).",
     NULL, 0},
    {"dos", "expand_shell_variable", "string", "auto",
     "Enable expanding environment variables such as %%PATH%% in the DOS command shell\n"
     "('auto' by default). FreeDOS and MS-DOS 7.0+ COMMAND.COM supports this behavior.",
     choices135, 3},
    {"dos", "shell_history_file", "string", "shell_history.txt",
     "File containing persistent command line history ('shell_history.txt' by\n"
     "default). Setting it to empty disables persistent shell history.",
     NULL, 0},
    {"dos", "setver_table_file", "string", "",
     "File containing the list of applications and assigned DOS versions, in a\n"
     "tab-separated format, used by SETVER.EXE as a persistent storage (empty by\n"
     "default).",
     NULL, 0},
    {"dos", "file_locking", "string", "auto",
     "Enable file locking via emulating SHARE.EXE ('auto' by default). This is\n"
     "required for some Windows 3.1 applications to work properly. It generally does\n"
     "not cause problems for DOS games except in rare cases (e.g., Astral Blur demo).\n"
     "If you experience crashes related to file permissions, you can try disabling\n"
     "this.",
     choices138, 3},
    {"ethernet", "ne2000", "bool", "off",
     "Enable emulation of a Novell NE2000 network card on a software-based network\n"
     "with the following properties ('off' by default):\n"
     "\n"
     "  - 255.255.255.0   Subnet mask of the 10.0.2.0 virtual LAN.\n"
     "  - 10.0.2.2        IP of the gateway and DHCP service.\n"
     "  - 10.0.2.3        IP of the virtual DNS server.\n"
     "  - 10.0.2.15       First IP provided by DHCP (this is your IP)\n"
     "\n"
     "Note: Using this feature requires an NE2000 packet driver, a DHCP client, and a\n"
     "      TCP/IP stack set up in DOS. You might need port-forwarding from your host\n"
     "      OS into DOSBox, and from your router to your host OS when acting as the\n"
     "      server in multiplayer games.",
     NULL, 0},
    {"ethernet", "nicbase", "hex", "300",
     "Base address of the NE2000 card (300 by default).\n"
     "Note: Addresses 220 and 240 might not be available as they're assigned to the\n"
     "      Sound Blaster and Gravis UltraSound by default.",
     choices140, 10},
    {"ethernet", "nicirq", "int", "3",
     "The interrupt used by the NE2000 card (3 by default).\n"
     "Note: IRQs 3 and 5 might not be available as they're assigned to\n"
     "      'serial2' and the Gravis UltraSound by default.",
     choices141, 9},
    {"ethernet", "macaddr", "string", "AC:DE:48:88:99:AA",
     "The MAC address of the NE2000 card ('AC:DE:48:88:99:AA' by default).",
     NULL, 0},
    {"ethernet", "tcp_port_forwards", "string", "",
     "Forward one or more TCP ports from the host into the DOS guest (unset by\n"
     "default). The format is:\n"
     "\n"
     "  port1  port2  port3 ... (e.g., 21 80 443)\n"
     "  This will forward FTP, HTTP, and HTTPS into the DOS guest.\n"
     "\n"
     "If the ports are privileged on the host, a mapping can be used:\n"
     "\n"
     "  host:guest  ..., (e.g., 8021:21 8080:80)\n"
     "  This will forward ports 8021 and 8080 to FTP and HTTP in the guest.\n"
     "\n"
     "A range of adjacent ports can be abbreviated with a dash:\n"
     "\n"
     "  start-end ... (e.g., 27910-27960)\n"
     "  This will forward ports 27910 to 27960 into the DOS guest.\n"
     "\n"
     "Mappings and ranges can be combined, too:\n"
     "\n"
     "  hstart-hend:gstart-gend ..., (e.g, 8040-8080:20-60)\n"
     "  This forwards ports 8040 to 8080 into 20 to 60 in the guest.\n"
     "\n"
     "Notes:\n"
     "  - If mapped ranges differ, the shorter range is extended to fit.\n"
     "  - If conflicting host ports are given, only the first one is setup.\n"
     "  - If conflicting guest ports are given, the latter rule takes precedent.",
     NULL, 0},
    {"ethernet", "packetdriver", "bool", "on",
     "Give DOS programs a packet driver of the VDM's own, on DOS64's first network\n"
     "card under an address of its own, so that their TCP/IP stacks need no card's\n"
     "driver ('on' by default). It answers on 'pktdrvint', and calls programs from\n"
     "IRQ 10.",
     NULL, 0},
    {"ethernet", "pktdrvint", "hex", "60",
     "The interrupt of the packet driver, 60 to 80 (60 by default).",
     NULL, 0},
    {"ethernet", "udp_port_forwards", "string", "",
     "Forward one or more UDP ports from the host into the DOS guest (unset by\n"
     "default). The format is the same as for TCP port forwards.",
     NULL, 0},
    {"dpmi", "host", "string", "native",
     "Whether DPMI programs get DOS64's native DPMI host ('native' by default). With 'off', a "
     "program\n"
     "finds no DPMI host and enters protected mode its own way, fully emulated: for the "
     "programs that\n"
     "misbehave natively, in their own NAME.INI or NAME.VDM.",
     choices147, 2},
};

const unsigned vdm_setting_count = sizeof(vdm_settings) / sizeof(vdm_settings[0]);

// clang-format on
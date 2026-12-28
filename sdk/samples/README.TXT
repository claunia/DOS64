SAMPLES: the DOS64 SDK's sample programs

Each sample is a small program, in a directory of its own, that shows a part
of DOS64's API: its sources, commented, the CMakeLists.txt that builds it on
another computer, and on DOS64 the program itself, built. Read a sample's
source beside the SDK Reference, which describes each function it calls.

Programs and files
ARGS      Its command line as typed, the arguments as C splits them, with
          wildcards expanded, its environment, its path and its PIB.
          dos64_get_pib, dos64_expand_arguments, getenv.
CHILD     Runs COMMAND /C SET with an environment of its own, and itself
          with its standard input, output and error in files; shows each
          one's exit code and how it ended. CHILD program [arguments] runs
          another program.
          dos64_exec, dos64_return_code, dos64_duplicate, dos64_redirect.
CTRLC     Ctrl+C and Ctrl+Break caught and ignored, a critical error's
          question answered by the program, and atexit handlers that run
          however it ends: CTRLC [drive:] reads an empty drive first.
          dos64_set_handler, dos64_set_break, atexit.
FILELIST  A directory listed with long and short names, sizes, attributes
          and times, sorted; /S lists the directories below too.
          dos64_find_first, dos64_find_next, dos64_find_close,
          dos64_truename, dos64_stricmp.
TREE      A directory tree browsed with the arrow keys in a text window;
          Enter writes the directory chosen: TREE.EXE [directory], with
          its extension, as COMMAND.COM has a TREE command of its own.
          dos64_find_first, dos64_console_read, dos64_video_write_cells,
          dos64_video_read_cells.
FILEIO    A file with a long name made, written, read, sought, shared with
          a child, locked, truncated, dated, made read-only, renamed and
          deleted.
          dos64_open, dos64_read, dos64_write, dos64_seek, dos64_exec,
          dos64_lock, dos64_truncate, dos64_set_times,
          dos64_set_attributes, dos64_short_name, dos64_rename.
DRIVES    Every drive: kind, file system, label, serial number, free space,
          long names, disk model and whether it can be removed, and the
          SUBST, JOIN and ASSIGN in effect; DRIVES /E d: ejects a disk.
          dos64_get_drive_info, dos64_subst_path, dos64_join_path,
          dos64_assigned, dos64_get_disk_model, dos64_ioctl.
COUNTRY   The country's formats of dates, times, numbers and money, words
          upper-cased and sorted by its tables, its code pages and the
          keyboard layout: COUNTRY.EXE [code], with its extension, as
          COMMAND.COM has a COUNTRY command of its own.
          dos64_get_country, dos64_get_codepage, dos64_get_codepages,
          dos64_get_font_codepages, dos64_keyb_get_info.
SYSCONF   DOS64's version, the processor and its extensions, the memory,
          the drivers and programs loaded, and what CONFIG.SYS set;
          SYSCONF /D lists the devices too.
          dos64_version, dos64_get_memory_info, dos64_get_module_info,
          dos64_get_config_info, CPUID.
DLL       A program and its DLL, DLLDEMO.DLL: functions imported by name
          and by ordinal, data shared both ways, and the DLL's entry point
          told of the program's start and end. dlldemo.def lists the DLL's
          exports. DllMain, __declspec(dllimport), dos64_get_module_info.
SIEVE     The sieve of Eratosthenes, timed: a first benchmark.
          dos64_microseconds.
ALARM     Sleeps until a time, then sounds an alarm and shows a message:
          ALARM hh:mm[:ss] [message], or ALARM +seconds [message].
          dos64_get_time, dos64_microseconds, dos64_sleep, dos64_beep.
BIGCLOCK  The time in big digits, each second, with the date, the time
          zone and UTC, until a key is pressed.
          dos64_get_time, dos64_get_utc, dos64_time_zone_info,
          dos64_video_write_cells, dos64_sleep.

Console, keyboard and mouse
KEYS      Each key's press and release, with its scan code, character and
          shift state; the lock lights and the key repeat. Esc twice ends.
          dos64_keyboard_raw, dos64_keyboard_keys, dos64_keyboard_state,
          dos64_keyboard_typematic.
TEXTUI    Coloured cells, the 16 backgrounds, a window that scrolls, the
          cursor's shape, and 43 and 50 rows; a key goes on.
          dos64_video_write_cells, dos64_video_write_string,
          dos64_video_scroll, dos64_video_blink, dos64_video_cursor_shape,
          dos64_video_text_rows.
FONT      The text mode's font read, a bold font of its own loaded, eight
          characters redrawn into a picture, and the original put back.
          dos64_video_get_font, dos64_video_load_font.
TERMINAL  A terminal for a serial port, which dials a Hayes modem:
          TERMINAL [COMn] [speed] [/P:N|O|E|M|S] [/D:5-8] [/S:1|2]
          [/F:NONE|XON|RTS]. Alt+D dials, Alt+H hangs up, Alt+B sends a
          break, Alt+X ends.
          dos64_port_get, dos64_port_set, dos64_port_break, dos64_open,
          dos64_ioctl, dos64_read, dos64_write, dos64_keyboard_read.
EDITOR    A small full-screen editor of one file, with the keys and the
          mouse: EDITOR file. F2 saves, Esc ends.
          dos64_video_write_cells, dos64_video_set_cursor,
          dos64_keyboard_read, dos64_mouse_get_status.
MOUSE     The mouse's position, buttons, wheel and mickeys as they change,
          with a handler counting its events; + and - set its speed, C its
          text cursor, G a graphics mode with a cursor of its own.
          dos64_mouse_reset, dos64_mouse_get_status, dos64_mouse_handler,
          dos64_mouse_mickeys, dos64_mouse_set_sensitivity,
          dos64_mouse_text_cursor, dos64_mouse_graphics_cursor,
          dos64_mouse_range_x, dos64_mouse_range_y, dos64_mouse_get_info.
CHASER    A cat that chases the mouse's cursor, a mouse, across VGA's
          320x200 mode, until a key is pressed.
          dos64_mouse_graphics_cursor, dos64_video_map_screen,
          dos64_video_set_dac, dos64_video_wait_retrace.

Video and sound
MODES     Every video mode with its kind, size and colours; MODES /T sets
          each mode, text or graphics, and draws in it: a frame, its
          description and, in graphics, a bar of every colour it has.
          dos64_video_next_mode, dos64_video_mode_info,
          dos64_video_set_mode, dos64_video_map_screen,
          dos64_video_write_cells, dos64_video_write_string.
GRDEMO    Points, lines, rectangles, circles, ellipses, a polygon, filled
          shapes, flood fills, a palette and text in VGA's 320x200 mode of
          256 colours.
          dos64_video_set_mode, dos64_video_map_screen, dos64_video_set_dac,
          dos64_video_present.
CHARTS    A year's sales of three products as a bar chart, a line chart and
          a pie chart, in VGA's 640x480 mode of 16 colours.
          dos64_video_set_mode, dos64_video_map_screen,
          dos64_video_write_string.
MANDEL    The Mandelbrot set in 256 colours: the left button zooms in on a
          point, the right one out; its colours cycle through the DAC, Space
          stops them.
          dos64_video_set_dac, dos64_video_wait_retrace,
          dos64_mouse_releases, dos64_keyboard_read.
NATIVE    Squares bouncing on the display itself, in its own resolution:
          each frame drawn in memory and copied at the retrace, with the
          frame rate beside the display's refresh rate.
          DOS64_VIDEO_NATIVE, dos64_video_map_screen,
          dos64_video_wait_retrace, dos64_video_refresh_rate,
          dos64_video_get_font, dos64_microseconds.
PLASMA    The plasma, a demo effect: sines from a table, a palette turned
          each frame, at the display's refresh rate, which it shows.
          dos64_video_set_dac, dos64_video_wait_retrace,
          dos64_video_refresh_rate, dos64_video_present.
FIRE      The fire, a demo effect: heat that rises and cools, through a
          palette of flames, at the display's refresh rate, which it shows.
          dos64_video_set_dac, dos64_video_wait_retrace,
          dos64_video_refresh_rate, dos64_video_present.
EDID      The monitor's maker, model, name, serial number, size and timings,
          its preferred mode among them, from its EDID; EDID /D shows its
          bytes.
          dos64_video_edid.
SORTDEMO  Six sorting algorithms as bars that move, each move with a low
          tone, timed: a key picks each, T the tones, Esc ends.
          dos64_beep, dos64_sleep, dos64_microseconds, dos64_keyboard_read.
LIFE      Conway's game of life, its cells set and cleared with the mouse;
          Space, N, C and R run, step, clear and fill it.
          dos64_mouse_get_status, dos64_mouse_show, dos64_mouse_hide,
          dos64_video_wait_retrace.
BEEP      A test tone of 400 Hz, then a tune, on the PC speaker and the
          sound card at once; BEEP hz [ms] sounds one tone. COMMAND has a
          BEEP of its own: run this one as C:\DEV\SAMPLES\BEEP\BEEP.EXE.
          dos64_beep, dos64_sleep.
TONE      A sine, a square, a triangle or a sawtooth wave played through a
          stream, at 400 Hz or TONE hz, its pitch and wave changed with the
          arrows, Page Up and Down, 1 to 4 and Space; Esc ends.
          dos64_audio_get_default, dos64_audio_info, dos64_audio_open,
          dos64_audio_write, dos64_audio_close, dos64_keyboard_read.
DEVICES   The audio devices with their rates, the stream formats they take
          and their volumes; /O:n and /I:n choose the default devices, and
          /V:device,control,left[,right] sets a volume.
          dos64_audio_info, dos64_audio_get_default,
          dos64_audio_set_default, dos64_audio_get_volume,
          dos64_audio_set_volume, dos64_audio_open, dos64_audio_close.
WAVPLAY   A WAV file played through a stream in its own format, the time
          shown as it plays; a key stops it: WAVPLAY file.wav.
          dos64_audio_open, dos64_audio_write, dos64_audio_get_status,
          dos64_audio_close.
WAVREC    A WAV file recorded from the input, with a level meter: WAVREC
          file.wav [seconds] [hz].
          dos64_audio_get_default, dos64_audio_open, dos64_audio_read,
          dos64_audio_get_status, dos64_audio_close.
PIANO     The keyboard as a piano: notes held while their keys are, mixed
          in one stream, each with an envelope; Esc ends.
          dos64_keyboard_raw, dos64_keyboard_keys, dos64_audio_open,
          dos64_audio_write.

Joysticks and other devices
JOYSTICK  Every joystick and gamepad with its axes, hats and buttons drawn
          as they move, until a key is pressed; JOYSTICK /L lists them.
          dos64_joystick_get_info, dos64_joystick_get_state.
USBDEVS   The USB devices attached, with their IDs, classes, speeds,
          interfaces and the hubs they hang from; /W lists them again as
          they come and go. dos64_get_usb_device.
PCIDEVS   The PCI functions with their IDs, classes, BARs and interrupts,
          and their names from \DOS64\SYSINFO.IDS.
          dos64_get_pci_function, dos64_get_pci_config.
BTDEVS    The Bluetooth controllers and the devices they heard or paired,
          with their kinds, signals and battery levels; /S[:seconds]
          scans first.
          dos64_bluetooth_controller_info, dos64_bluetooth_scan,
          dos64_bluetooth_scanning, dos64_bluetooth_devices.
POWER     The power source, the batteries' charge and state, the power
          setting and the power timers; /S:0-4 changes the setting,
          /T:sleep,off the minutes until sleep and turning off, /OFF turns
          the computer off. dos64_get_power_status, dos64_power_setting,
          dos64_set_power_timers, dos64_power_off.
UEFIVARS  The UEFI variables with their GUIDs, sizes and attributes, and
          one shown: BootOrder, with its boot entries, or UEFIVARS name.
          dos64_uefi_next_variable, dos64_uefi_get_variable.
SMBIOS    The machine's maker, model and serial number, its BIOS, board,
          chassis, processors and memory slots; /A lists every structure.
          dos64_get_smbios.

Network
RESOLVE   The network interfaces with their addresses, routes and DNS
          servers; names resolved to addresses, and addresses back to
          names with DNS's PTR records, asked over UDP: RESOLVE [name...].
          dos64_net_interface_info, dos64_net_resolve, dos64_send_to,
          dos64_receive_from.
PING      ICMP echo requests sent to a host and the times of the replies:
          PING host [count [bytes]].
          dos64_net_ping, dos64_net_resolve.
TCPECHO   A TCP echo server for several clients at once, TCPECHO /S [port],
          and its client, TCPECHO host [port] [text].
          dos64_socket, dos64_bind, dos64_listen, dos64_accept, dos64_poll,
          dos64_connect, dos64_send, dos64_receive.
UDPECHO   The same over UDP: UDPECHO /S [port], UDPECHO host [port] [text].
          dos64_send_to, dos64_receive_from, dos64_poll.
HTTPGET   A page fetched over HTTP, or HTTPS with the SDK's TLS client,
          which checks the server's certificate and describes one it
          refuses: HTTPGET url [file].
          dos64_tls_connect, dos64_tls_refused, dos64_tls_send,
          dos64_tls_receive, and the socket calls. Linked with -ldos64tls
          -lmbedtls -lmbedx509 -lmbedcrypto.
CHAT      A chat between DOS64 computers, which find each other by UDP
          broadcasts: CHAT [name] [/T:seconds]; Esc leaves.
          dos64_set_socket_option (DOS64_SOCKET_BROADCAST), dos64_send_to,
          dos64_receive_from, dos64_poll, dos64_console_status.
NETUSE    A server's share mapped to a drive letter, listed, used and
          dropped: NETUSE \\server\share [user [password]].
          dos64_net_map, dos64_net_mapping, dos64_net_unmap.
SNIFFER   The network's packets received raw and shown, with their
          Ethernet, ARP, IP, ICMP, TCP and UDP headers decoded:
          SNIFFER [interface] [/N:count] [/T:seconds].
          dos64_packet_open, dos64_packet_receive, dos64_packet_close.

Resident programs and drivers
TSRCLOCK  A TSR that shows the time in the corner of the screen; run again,
          it unloads itself.
          dos64_hook, dos64_service_add, dos64_service_call,
          dos64_keep_resident, dos64_release_resident.
SNAP      A TSR that saves the text screen to SNAPnnnn.TXT at Shift+F12;
          run again, it unloads itself.
          dos64_hook (DOS64_HOOK_KEYBOARD, DOS64_HOOK_TIMER),
          dos64_video_read_cells, dos64_create, dos64_write.
SERVICE   SERVICE.EXE, a TSR that offers NOTES, a multiplex service that
          keeps notes, and CALLER.EXE, which calls it: CALLER [text],
          CALLER /C clears them, CALLER /U unloads SERVICE.
          dos64_service_add, dos64_service_call, dos64_keep_resident.
DRIVER    SAMPLE.SYS, a driver of a character device, SAMPLE$: DEVLOAD
          DRIVER\SAMPLE.SYS, then TYPE SAMPLE$. Built from the DDK.
          <dos64/driver.h>: dos64k_add_char_device, dos64k_log.
CHARDEV   TIMER.SYS, a driver of TIMER$, a timer of microseconds from the
          processor's time stamp counter, read and set through its IOCTLs,
          with the structures of timer.h, and told of opens and closes; and
          TIMER.EXE, which reads it, sets, stops and starts it and times a
          wait with it: DEVLOAD CHARDEV\TIMER.SYS, then
          CHARDEV\TIMER [microseconds | /STOP | /START | /RESET].
          <dos64/driver.h>: dos64k_add_char_device_size, dos64k_ticks.
          <dos64.h>: dos64_ioctl (DOS64_IOCTL_READ_CONTROL,
          DOS64_IOCTL_WRITE_CONTROL).
RAMDISK   RAMDISK.SYS, a driver of a block device: a disk in memory,
          formatted with FAT, of the size given in kilobytes:
          DEVICE=C:\DEV\SAMPLES\RAMDISK\RAMDISK.SYS 4096 in CONFIG.SYS.
          <dos64/driver.h>: dos64k_add_block_device, dos64k_alloc.

Games
SNAKE     A simplified Snake in 320x200: the arrows turn it, and it runs
          while Space is held. Each press and release, the clock pacing
          it, beeps and a sound through a stream.
          dos64_keyboard_raw, dos64_keyboard_keys, dos64_microseconds,
          dos64_video_map_screen, dos64_video_present, dos64_beep,
          dos64_audio_open, dos64_audio_set_option, dos64_audio_write.
DICE      A game of five dice in text mode, with the keys and the mouse:
          DICE [seed].
          dos64_video_write_cells, dos64_mouse_show, dos64_mouse_hide,
          dos64_mouse_presses, dos64_keyboard_read,
          dos64_video_cursor_shape.
GALLERY   A shooting gallery in 320x200, aimed with the mouse or a
          joystick, its sounds mixed by the program into one stream.
          dos64_mouse_get_status, dos64_mouse_presses,
          dos64_joystick_get_info, dos64_joystick_get_state,
          dos64_audio_get_status, dos64_audio_write, dos64_video_set_dac.

Languages
HELLO     C: its arguments, PATH, the heap and the time; HELLO fail ends
          with code 3, for ERRORLEVEL.
HELLOCPP  C++: a static constructor, containers, algorithms, iostreams and
          an exception caught five calls down.
HELLOASM  x86-64 assembly for NASM, on the macros of dos64.inc, without the
          C library.
WORDFREQ  C++: the words of files counted, with <filesystem>, <fstream>,
          std::map, algorithms and exceptions: WORDFREQ [file or dir...].
CPPDEMO   C++: classes, templates, containers, strings, streams,
          exceptions and RTTI, each part checked; its exit code is the
          number of checks that failed.

Sapphire
These two are programs for Sapphire, DOS64's graphical environment: .APP
files, which SAPPHIRE runs and COMMAND.COM does not. Start one from MAXVIEW,
or with SAPPHIRE C:\DEV\SAMPLES\SAPSAMPL\SAPSAMPL.APP. MAKE and NINJA here
pass them by: CMake builds each from its directory, with SRSC for its
resources. The Sapphire Developer's Guide and Reference describes them.
SAPHELLO  HELLO.APP: a dialog built in the program, with strings and an
          icon from its resources, and an alert.
          sap_init, sap_resource_string, sap_dialog_run, sap_dialog_alert,
          sap_exit.
SAPSAMPL  A window that greets and shows the time: a menu bar and a dialog
          from its resources, a window drawn when asked, a timer, an icon.
          sap_resource_menu, sap_menu_bar_set, sap_window_create,
          sap_event_wait, sap_event_timer, sap_draw_set_window,
          sap_draw_text, sap_draw_flush, sap_resource_dialog,
          sap_dialog_run, sap_theme_get.

Building them on DOS64
Set up the SDK once in a session, then build every sample with MAKE, or
with NINJA, in this directory:

    CALL C:\DEV\DEVVARS
    CD \DEV\SAMPLES
    MAKE CLEAN
    MAKE

MAKE builds each program beside its sources, as HELLO\HELLO.EXE, and only
what changed since it last built it: MAKE CLEAN first builds them all again.
MAKE hello/hello.exe builds one, named as the makefile names it. NINJA
builds the same programs from build.ninja, with the objects in BUILD; NINJA
-t clean removes them. CMake builds a sample too, from its directory: CMAKE
-G Ninja -B B, then NINJA -C B.

MAKE DEBUG=1 builds them with debugging information, unoptimised, for
DEBUG to follow by their source lines; MAKE DEBUG=split keeps it in a .DBG
file beside each program, and MAKE DEBUG=pdb in a .PDB file. Run MAKE CLEAN
first, as MAKE does not know that the options changed. With CMake,
-DCMAKE_BUILD_TYPE=Debug builds them with debugging information.

Building them on another computer
Each directory is a CMake project, and this one builds all of them, with the
SDK's toolchain file, where the SDK was unpacked in $SDK:

    cmake -S $SDK/samples -B build -G Ninja \
          -DCMAKE_TOOLCHAIN_FILE=$SDK/cmake/dos64-toolchain.cmake
    cmake --build build

The programs are in build, each in its sample's directory, as
build/hello/HELLO.EXE. -DCMAKE_BUILD_TYPE=Debug builds them with debugging
information.

The samples are licensed Apache-2.0 WITH LLVM-exception, as the SDK's
libraries are: take from them what you like.
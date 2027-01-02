// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file syscalls.h
 * @brief The DOS64 system call interface: function numbers, error codes, flags and structures.
 *
 * This header is the single source of truth for the interface between programs and the kernel, and the SDK installs
 * it. Programs enter the kernel with the syscall instruction: RAX holds the function number, arguments go in RDI, RSI,
 * RDX, R10, R8 and R9, and RAX comes back with the result, or a negated DOS64_E_* error code. RDX holds a second result
 * where a function has one. RCX and R11 are lost; every other register, the vector registers included, is kept.
 *
 * Function numbers are grouped as in INT 21h: the group in the high byte, the function in the low byte. Strings are
 * UTF-8 and end with a zero byte; paths may use long names, drive letters, \\ or / and device names.
 */

#ifndef DOS64_SYSCALLS_H
#define DOS64_SYSCALLS_H

#include <stdint.h>

// The IOCTL functions' numbers and structures, in a header of their own (D302), which programs written before it get
// from this one.
#include <ioctl.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define DOS64_SYSCALL_GROUP(number) ((number) >> 8)

    // Group 0x00: processes.

#define DOS64_SYS_EXIT 0x0001  ///< (code): ends the program.
#define DOS64_SYS_EXEC 0x0002  ///< (path, command line, environment or NULL, flags): runs a program to its end.
#define DOS64_SYS_KEEP_RESIDENT   0x0003  ///< (code, bytes of the image to keep): ends the program and stays resident.
#define DOS64_SYS_RETURN_CODE     0x0004  ///< (): the code of the last child, with its dos64_ending in bits 8 to 15.
#define DOS64_SYS_GET_PIB         0x0005  ///< (): the program's dos64_pib.
#define DOS64_SYS_SET_HANDLER     0x0006  ///< (DOS64_HANDLER_*, handler): installs a handler, returns the previous one.
#define DOS64_SYS_CALLBACK_RETURN 0x0007  ///< (value): how kernel callbacks return; programs do not call it.
#define DOS64_SYS_BREAK           0x0008  ///< (1 on, 0 off, -1 to ask): BREAK; returns the old setting.

/** (address): the base of the program image or DLL holding the address; RDX its size. For unwinders. */
#define DOS64_SYS_FIND_MODULE         0x0009
/**
 * (tag, text): a line in the kernel log, which KLOG$ reads and COM1 shows, as "[tag] text". The tag is cut to 15
 * bytes and the text to 255; for diagnostics that would only clutter the screen.
 */
#define DOS64_SYS_LOG                 0x000A
/**
 * (): a resident program asks to be unloaded, from one of its hooks or services: they are unhooked at once, and once
 * the callback returns, the kernel frees the program with its files, sockets and memory. Only a resident program's
 * callback may ask; others get DOS64_E_ACCESS_DENIED.
 */
#define DOS64_SYS_RELEASE_RESIDENT    0x000B
/**
 * (dos64_fault *): the exception that ended the last child, when DOS64_SYS_RETURN_CODE says it ended by one
 * (DOS64_ENDED_FAULT): which, where, and in which module; DOS64_E_FILE_NOT_FOUND when the last child did not.
 */
#define DOS64_SYS_LAST_FAULT          0x000C
/**
 * (name, value or NULL): sets a variable of the parent's environment, as DOS programs set COMMAND.COM's master
 * environment: the change waits for the parent, which takes it with DOS64_SYS_ENVIRONMENT_CHANGES once the program
 * ends; an empty or NULL value removes the variable. The program's own environment is its own to change.
 * DOS64_E_INVALID_FUNCTION for a program without a parent, DOS64_E_INVALID_NAME for a name that is empty or holds an =,
 * DOS64_E_BAD_ENVIRONMENT when the changes waiting would pass 32 KB.
 */
#define DOS64_SYS_PARENT_SETENV       0x000D
/**
 * (buffer, size): the changes the program's children asked for with DOS64_SYS_PARENT_SETENV, oldest first, as
 * NAME=value strings each ending with a zero byte, then an empty string; NAME= removes NAME. Returns their bytes and
 * forgets them, or 0 when there are none. A NULL buffer asks for their size; DOS64_E_BUFFER_TOO_SMALL, keeping them,
 * when size is less.
 */
#define DOS64_SYS_ENVIRONMENT_CHANGES 0x000E
/**
 * (): a new copy of the program's thread-local storage, for another of its threads (D276): an array of 256 pointers
 * laid out as the one the word at GS:58h points to, then a block for each module with a TLS directory, made from the
 * module's template as the program's first one was. Returns the array's address, to store at GS:58h while that thread
 * runs. It is the program's memory, freed with the program; no TLS callback runs for it.
 */
#define DOS64_SYS_TLS_CREATE          0x000F
/**
 * (array): frees a copy DOS64_SYS_TLS_CREATE made. DOS64_E_INVALID_BLOCK when the address does not start a block of
 * the program's memory, DOS64_E_ACCESS_DENIED when GS:58h points to it.
 */
#define DOS64_SYS_TLS_FREE            0x0010
/**
 * (const dos64_critical_error *): asks the user on the console what to do about a critical error, with the question
 * DOS64 asks for a program without a critical-error handler ("Not ready reading drive A", "Abort, Retry, Fail?", as the
 * error allows), and returns the DOS64_CRITICAL_* answer. For a handler that asks DOS's question but chooses itself
 * what an answer does, as COMMAND.COM's own: there Abort ends the command, not COMMAND.COM.
 */
#define DOS64_SYS_CRITICAL_ASK        0x0011
/**
 * (path, flags): maps a PE32+ image of the sapphire subsystem (5341h) into the caller's address space, as SAPPHIRE
 * loads a .APP (D403). Returns the image base; RDX holds the entry point. The image size is read from the PE header
 * at the base. The mapping is reference-counted per process; flags are 0 for now. DOS64_E_BAD_FORMAT when the file is
 * not a sapphire-subsystem PE32+ image.
 */
#define DOS64_SYS_LOAD_MODULE         0x0012
/**
 * (image base): drops one reference to a mapping DOS64_SYS_LOAD_MODULE made; when the count reaches zero the image is
 * unmapped and its memory freed. DOS64_E_INVALID_PARAMETER when the address is not a loaded module's base.
 */
#define DOS64_SYS_UNLOAD_MODULE       0x0013

    // Functions 0x40 to 0x4F of the group: debugging, for DEBUG. A program loaded with DEBUG_LOAD waits, stopped at
    // its entry, until DEBUG_RUN runs it; it runs until it stops (a step, a breakpoint, an exception) or ends, and
    // DEBUG_RUN says which. Between runs its registers are the caller's to read and change. A program has one
    // program to debug at a time; it ends when DEBUG_END is called or the debugger ends.

/**
 * (path, command line, dos64_debug_registers *): loads a program, its DLLs started, and stops it at its entry; its
 * registers go to the third argument. Returns the program's dos64_pib. A NULL path gives a program of nothing but a
 * stack, to run code the debugger has in its own memory (allocated with DOS64_MEMORY_EXECUTE) at the RIP it sets.
 */
#define DOS64_SYS_DEBUG_LOAD 0x0040

/**
 * (dos64_debug_registers *, DOS64_DEBUG_* flags, dos64_debug_event *): runs the program from the registers given,
 * which are updated when it stops; returns the event's kind.
 */
#define DOS64_SYS_DEBUG_RUN 0x0041

/** (address, buffer, bytes): reads program memory; returns the bytes read, fewer where memory is not mapped. */
#define DOS64_SYS_DEBUG_READ 0x0042

/** (address, buffer, bytes): writes program memory, read-only code included; returns the bytes written. */
#define DOS64_SYS_DEBUG_WRITE 0x0043

/** (): ends the program being debugged, as if it had ended itself. */
#define DOS64_SYS_DEBUG_END 0x0044

/** (port, bytes: 1, 2 or 4, value, 1 to write or 0 to read): I/O port access, for DEBUG's I and O; the value read. */
#define DOS64_SYS_DEBUG_PORT 0x0045

/**
 * (index 0 to 3, address, bytes: 1, 2, 4 or 8, DOS64_WATCH_*): sets one of the debugged program's four watchpoints,
 * the processor's debug registers, which stop it with DOS64_DEBUG_EVENT_WATCHPOINT; DOS64_WATCH_OFF clears it. The
 * address is the program's, aligned to the bytes watched; execution watches 1 byte. They hold for the program and its
 * DLLs, not for the programs it starts, until changed or the program ends. DOS64_E_INVALID_PARAMETER otherwise.
 */
#define DOS64_SYS_DEBUG_WATCH 0x0046

/**
 * (index, dos64_module_info *): the debugged program's modules: the program first, then the DLLs it was linked with,
 * which the loader loaded with it, with their names, full paths, bases and sizes. DOS64_E_NO_MORE_FILES past the last.
 */
#define DOS64_SYS_DEBUG_MODULE 0x0047

/**
 * (dos64_debug_vectors *, 1 to write or 0 to read): the debugged program's x87, SSE, AVX and AVX-512 registers as it
 * stopped, or its initial ones before it first runs. A write sets all those the processor has, as the structure gives
 * them, to take effect when the program runs on; DOS64_E_INVALID_DATA for an MXCSR with bits the processor lacks.
 */
#define DOS64_SYS_DEBUG_VECTORS 0x0048

#define DOS64_DEBUG_STEP 0x01  ///< Runs one instruction.

/// What stopped the program.
#define DOS64_DEBUG_EVENT_STEP       1  ///< One instruction ran.
#define DOS64_DEBUG_EVENT_BREAKPOINT 2  ///< An INT 3: RIP is past it.
#define DOS64_DEBUG_EVENT_EXCEPTION  3  ///< Another exception: vector, error code and the faulting address.
#define DOS64_DEBUG_EVENT_ENDED      4  ///< The program ended: exit code and dos64_ending; it is gone.
/**
 * A watchpoint: the address of the first that fired; the error code is the processor's DR6, bit n for watchpoint n
 * and DOS64_DEBUG_DR6_STEP when a step ended there too, with DOS64_DEBUG_WATCH_SYSTEM. A write stops after it, an
 * execution before the instruction, which runs when the program runs on.
 */
#define DOS64_DEBUG_EVENT_WATCHPOINT 5
/** Ctrl+Break was pressed while the program ran: it stopped where it was, to run on from there. */
#define DOS64_DEBUG_EVENT_BREAK      6

/// What a watchpoint watches (DOS64_SYS_DEBUG_WATCH).
#define DOS64_WATCH_OFF     0
#define DOS64_WATCH_EXECUTE 1  ///< An instruction starting at the address.
#define DOS64_WATCH_WRITE   2  ///< Writes.
#define DOS64_WATCH_ACCESS  3  ///< Reads and writes.

#define DOS64_DEBUG_DR6_STEP     0x4000  ///< In a watchpoint's error code: a step ended at the same instruction.
/** In a watchpoint's error code: the system touched the memory during a system call; RIP is after the syscall. */
#define DOS64_DEBUG_WATCH_SYSTEM (1ULL << 32)

/// The registers a dos64_debug_vectors holds (DOS64_SYS_DEBUG_VECTORS): those of the processor and DOS64.
#define DOS64_VECTORS_X87    0x01  ///< The x87 control, status and tag words, pointers and ST(0) to ST(7).
#define DOS64_VECTORS_SSE    0x02  ///< MXCSR and XMM0 to XMM15.
#define DOS64_VECTORS_AVX    0x04  ///< The upper halves of YMM0 to YMM15.
#define DOS64_VECTORS_AVX512 0x08  ///< The upper halves of ZMM0 to ZMM15, ZMM16 to ZMM31 and K0 to K7.

    // Group 0x01: console, through the standard handles.

#define DOS64_SYS_CONSOLE_READ   0x0100  ///< (flags): reads a character; DOS64_CONSOLE_ECHO echoes it.
#define DOS64_SYS_CONSOLE_STATUS 0x0101  ///< (): 1 when a character is waiting, 0 otherwise.
#define DOS64_SYS_CONSOLE_WRITE  0x0102  ///< (buffer, bytes): writes to standard output.
#define DOS64_SYS_CONSOLE_LINE  0x0103  ///< (buffer, size, template or NULL): reads an edited line; returns its length.
#define DOS64_SYS_CONSOLE_MODE  0x0104  ///< (DOS64_CONSOLE_RAW or 0): sets raw or cooked mode; returns the old one.
#define DOS64_SYS_CONSOLE_FLUSH 0x0105  ///< (): discards waiting input.
/** (attribute, or -1 to ask): the colours text written to the console gets; returns the old ones. */
#define DOS64_SYS_CONSOLE_ATTRIBUTE  0x0106
/** (DOS64_KEY_* locks, or -1 to ask): sets Scroll, Num and Caps Lock; returns the shift state, as INT 16h AH=12h. */
#define DOS64_SYS_KEYBOARD_STATE     0x0107
/** (key word: scan code << 8 | character): puts a key in the type-ahead buffer as if typed; 0, or an error when full.
 */
#define DOS64_SYS_KEYBOARD_STUFF     0x0108
/**
 * (DOS64_KEYBOARD_MODE_*, or -1 to ask): the keyboard's mode. Returns the old mode; the mode ends when the program
 * that set it does. Ctrl+Alt+Del restarts the computer in every mode.
 * - DOS64_KEYBOARD_MODE_RAW, for a program that emulates a keyboard (D089): keys stop going through the layout to the
 *   type-ahead buffer, and their presses and releases are queued for DOS64_SYS_KEYBOARD_EVENTS instead.
 * - DOS64_KEYBOARD_MODE_KEYS, for games and graphical programs (D252): keys go through the layout, the locks and the
 *   access aids as ever, but what they give is queued for DOS64_SYS_KEYBOARD_KEYS instead of the type-ahead buffer:
 *   each press and release, with the key word it gave. Pause is a key like the others; Ctrl+Break is still a break.
 *   Resident programs' keyboard hooks see no keys meanwhile.
 */
#define DOS64_SYS_KEYBOARD_RAW       0x0109
#define DOS64_KEYBOARD_MODE_NORMAL   0
#define DOS64_KEYBOARD_MODE_RAW      1
#define DOS64_KEYBOARD_MODE_KEYS     2
/**
 * (uint16_t *events, count): takes the key events raw mode queued, without waiting: each the key's scan code set 1
 * make code, 0x80 added for keys sent with an E0 prefix, and DOS64_KEYBOARD_RELEASED when it was released. A key held
 * down repeats its press. Returns how many it took.
 */
#define DOS64_SYS_KEYBOARD_EVENTS    0x010A
#define DOS64_KEYBOARD_RELEASED      0x0100  ///< A raw key event's release flag.
/**
 * (): takes the next key word from the type-ahead buffer without waiting, scan code << 8 | character as INT 16h
 * AH=10h gives it, or DOS64_E_NOT_READY when none is waiting. A program that turns on raw mode takes the keys typed
 * before it with it, so that they are not left for the next one.
 */
#define DOS64_SYS_KEYBOARD_READ      0x010B
/**
 * (dos64_key_event *events, count, milliseconds): takes the key events DOS64_KEYBOARD_MODE_KEYS queued, the oldest
 * first, waiting up to that many milliseconds for the first when none waits (0 not at all, DOS64_KEYBOARD_WAIT
 * until one comes). Returns how many it took. The queue holds 256; events past that are lost until it is read.
 */
#define DOS64_SYS_KEYBOARD_KEYS      0x010C
#define DOS64_KEYBOARD_WAIT          0xFFFFFFFFFFFFFFFFull
/**
 * (rate, delay; 0 keeps each): the key repeat, as MODE CON RATE= DELAY=: rate from 1 (2 a second) to 32 (30 a
 * second), delay from 1 (a quarter of a second) to 4 (a second). Returns the old rate | delay << 8.
 */
#define DOS64_SYS_KEYBOARD_TYPEMATIC 0x0180

// The keyboard's access aids (D237): StickyKeys, MouseKeys, ToggleKeys, the Keyboard Response group, ShowSounds,
// SerialKeys and TimeOut, which the kernel carries out for every keyboard and program.
/**
 * (dos64_access_settings *, defaults): the aids' settings now, as the keys that turn them on and off left them, or with
 * defaults 1 AccessDOS's defaults; the structure's size must be set. Returns 0 or a negated DOS64_E_* code.
 */
#define DOS64_SYS_ACCESS_GET       0x01C0
/**
 * (const dos64_access_settings *): sets the aids, as the ACCESS program does; an aid turned off lets go of the keys
 * and buttons it holds. DOS64_E_INVALID_PARAMETER for a value out of its range.
 */
#define DOS64_SYS_ACCESS_SET       0x01C1
/**
 * (DOS64_CONSOLE_UTF8 or DOS64_CONSOLE_CODEPAGE, or -1 to ask): how the program's text on CON is encoded; returns the
 * old one. Native programs start with UTF-8: what they write is shown in the active code page, and typed characters
 * come as UTF-8. With DOS64_CONSOLE_CODEPAGE, bytes go to the screen and come from the keyboard as they are.
 */
#define DOS64_SYS_CONSOLE_ENCODING 0x0190
/**
 * (): 1 when the console carries out ANSI escape sequences, as it does once ANSI.SYS is loaded, 0 when it drops them
 * (D126). Native programs ask this where DOS programs ask INT 2Fh AX=1A00h.
 */
#define DOS64_SYS_CONSOLE_ANSI     0x0191

// The input methods' keys and overlays (D060).
/**
 * (key words, count): puts key words in the type-ahead buffer before the keys DOS64_HOOK_KEYBOARD hooks have not seen
 * yet, and after the one they are deciding about, without passing them to the hooks, as an input method gives the
 * characters it made of the keys it swallowed. Returns the words put, fewer when the buffer is full.
 */
#define DOS64_SYS_KEYBOARD_INSERT     0x01B0
/**
 * (): the shift state (DOS64_KEY_*) with which the key DOS64_HOOK_KEYBOARD hooks are deciding about was typed, which
 * tells Ctrl+Space from Space; the current one outside the hooks.
 */
#define DOS64_SYS_KEYBOARD_KEY_SHIFTS 0x01B1
/**
 * (overlay 0 or 1, column, row, cells, count, cursor): shows cells (character | attribute << 8) over the screen from
 * (column, row) on without changing what is under them, as an input method's conversion line and candidates, the
 * cursor on cell @p cursor (count for after the last, -1 for its own place); 0 cells removes the overlay. They go on
 * at the next row, and a character of two bytes keeps to one row. A column of DOS64_OVERLAY_AT_CURSOR puts them where
 * the cursor is. A mode change removes the overlays.
 */
#define DOS64_SYS_CONSOLE_OVERLAY     0x01B2
#define DOS64_OVERLAY_AT_CURSOR       0xFFFFFFFFU  ///< DOS64_SYS_CONSOLE_OVERLAY's column: at the cursor.
/**
 * (1 on, 0 off, -1 to ask): the keyboard's secure mode, which LOCK uses (D240): Ctrl+Alt+Del does not restart the
 * computer, Ctrl+Break is no break, and resident programs' keyboard and Ctrl-C hooks see no keys. It ends with the
 * program that turned it on. Returns the old setting.
 */
#define DOS64_SYS_KEYBOARD_SECURE     0x01B3

/// The shift state of DOS64_SYS_KEYBOARD_STATE, as the BIOS keeps it.
#define DOS64_KEY_RIGHT_SHIFT 0x01
#define DOS64_KEY_LEFT_SHIFT  0x02
#define DOS64_KEY_CTRL        0x04
#define DOS64_KEY_ALT         0x08
#define DOS64_KEY_SCROLL_LOCK 0x10
#define DOS64_KEY_NUM_LOCK    0x20
#define DOS64_KEY_CAPS_LOCK   0x40
#define DOS64_KEY_INSERT      0x80
/// And, in a key event's shifts, which Ctrl and Alt keys are down.
#define DOS64_KEY_LEFT_CTRL   0x0100
#define DOS64_KEY_LEFT_ALT    0x0200
#define DOS64_KEY_RIGHT_CTRL  0x0400
#define DOS64_KEY_RIGHT_ALT   0x0800

#define DOS64_CONSOLE_ECHO 0x01
#define DOS64_CONSOLE_RAW  0x01  ///< No Ctrl-C checks, no line editing, no tab expansion.

#define DOS64_CONSOLE_UTF8     0  ///< DOS64_SYS_CONSOLE_ENCODING: UTF-8, shown in the code page.
#define DOS64_CONSOLE_CODEPAGE 1  ///< DOS64_SYS_CONSOLE_ENCODING: the active code page's bytes as they are.

    // Group 0x02: file handles.

#define DOS64_SYS_OPEN           0x0200  ///< (path, DOS64_OPEN_* flags, attributes for a new file): returns a handle.
#define DOS64_SYS_CREATE         0x0201  ///< (path, attributes): creates or truncates a file, opened to read and write.
#define DOS64_SYS_CLOSE          0x0202  ///< (handle)
#define DOS64_SYS_READ           0x0203  ///< (handle, buffer, bytes): returns the bytes read; 0 at the end.
#define DOS64_SYS_WRITE          0x0204  ///< (handle, buffer, bytes): returns the bytes written.
#define DOS64_SYS_SEEK           0x0205  ///< (handle, offset, DOS64_SEEK_*): returns the new position.
#define DOS64_SYS_DUPLICATE      0x0206  ///< (handle): returns a new handle to the same file.
#define DOS64_SYS_REDIRECT       0x0207  ///< (handle, target): makes target refer to handle's file, closing it first.
#define DOS64_SYS_TRUNCATE       0x0208  ///< (handle): sets the size of the file to the current position.
#define DOS64_SYS_FLUSH          0x0209  ///< (handle): writes what is cached for the file.
#define DOS64_SYS_FILE_INFO      0x020A  ///< (handle, dos64_file_info *)
/**
 * (handle, created, modified, accessed: dos64_time * or NULL each): an open file's times, as INT 21h AX=5701h sets
 * them. Closing the file keeps them, though it was written to.
 */
#define DOS64_SYS_SET_FILE_TIMES 0x020B
/**
 * (retries, pause in milliseconds): how many times, and how far apart, an open is tried again when sharing modes refuse
 * it before it fails, as INT 21h AX=440Bh sets them (D264): 3 and 1 at first. 0 retries leaves the number as it is.
 */
#define DOS64_SYS_SHARING_RETRY  0x020C
/**
 * (handle, start, length, DOS64_LOCK_*): locks a byte range of an open file, as INT 21h AH=5Ch did (D264), or unlocks
 * one, which must be a range locked through the same handle's entry by the same program, exactly. Others reading or
 * writing it get DOS64_E_LOCK_VIOLATION, or, for a file in compatibility mode, the critical error "Lock violation".
 * Ranges may not overlap, the program's own neither: DOS64_E_LOCK_VIOLATION. A range of no bytes locks nothing. A
 * program's locks go when it closes its last handle of the entry or ends. DOS64_E_SHARING_BUFFER_FULL when the
 * system holds as many locks as it can, DOS64_E_INVALID_FUNCTION for a device. On a server's share the server holds
 * the lock too, for its other clients, and refuses one another client has with DOS64_E_LOCK_VIOLATION.
 */
#define DOS64_SYS_LOCK           0x020D

#define DOS64_LOCK_RANGE   0
#define DOS64_UNLOCK_RANGE 1

#define DOS64_OPEN_READ       0x0000
#define DOS64_OPEN_WRITE      0x0001
#define DOS64_OPEN_READ_WRITE 0x0002
#define DOS64_OPEN_ACCESS     0x0003  ///< The access bits.
#define DOS64_OPEN_NO_INHERIT 0x0080  ///< Children do not get the handle.

/**
 * Sharing modes, at INT 21h AH=3Dh's places: what others opening the file may do while it is open (D264). On a
 * server's share, they go to the server as the open's share access, so that its other clients meet them too.
 */
#define DOS64_OPEN_SHARE_COMPAT     0x0000  ///< Compatibility mode, as DOS 2 had it: DOS64's programs' unless they say.
#define DOS64_OPEN_SHARE_DENY_ALL   0x0010  ///< No other open, to read or write.
#define DOS64_OPEN_SHARE_DENY_WRITE 0x0020  ///< Others may open it to read.
#define DOS64_OPEN_SHARE_DENY_READ  0x0030  ///< Others may open it to write.
#define DOS64_OPEN_SHARE_DENY_NONE  0x0040  ///< Others may open it as they like, but in compatibility mode.
#define DOS64_OPEN_SHARE            0x0070  ///< The sharing mode's bits.
#define DOS64_OPEN_CREATE           0x0100  ///< Creates the file when it does not exist.
#define DOS64_OPEN_TRUNCATE         0x0200  ///< Empties the file when it exists.
#define DOS64_OPEN_EXCLUSIVE        0x0400  ///< With DOS64_OPEN_CREATE: fails when the file exists.
#define DOS64_OPEN_APPEND           0x0800  ///< Every write goes to the end.

#define DOS64_SEEK_SET     0
#define DOS64_SEEK_CURRENT 1
#define DOS64_SEEK_END     2

/// Standard handles, open in every program.
#define DOS64_STDIN  0
#define DOS64_STDOUT 1
#define DOS64_STDERR 2
#define DOS64_STDAUX 3
#define DOS64_STDPRN 4

    // Group 0x03: directories and names.

#define DOS64_SYS_FIND_FIRST     0x0300  ///< (pattern, attributes, dos64_find_data *): returns a search handle.
#define DOS64_SYS_FIND_NEXT      0x0301  ///< (search handle, dos64_find_data *)
#define DOS64_SYS_FIND_CLOSE     0x0302  ///< (search handle)
#define DOS64_SYS_MKDIR          0x0303  ///< (path)
#define DOS64_SYS_RMDIR          0x0304  ///< (path)
#define DOS64_SYS_CHDIR          0x0305  ///< (path)
#define DOS64_SYS_GETCWD         0x0306  ///< (drive, 0 for the current one, 1 for A:; buffer, size): "C:\\DIR"
/// (old path, new path): renames or moves within a drive; DOS64_E_SHARING_VIOLATION for an open file (D261).
#define DOS64_SYS_RENAME         0x0307
/// (path): deletes files; wildcards delete every match. Open files stay: DOS64_E_SHARING_VIOLATION when only they
/// matched (D261).
#define DOS64_SYS_DELETE         0x0308
#define DOS64_SYS_GET_ATTRIBUTES 0x0309  ///< (path): returns the attributes.
#define DOS64_SYS_SET_ATTRIBUTES 0x030A  ///< (path, attributes)
#define DOS64_SYS_GET_INFO       0x030B  ///< (path, dos64_file_info *)
#define DOS64_SYS_SET_TIMES      0x030C  ///< (path, created, modified, accessed: dos64_time * or NULL each)
#define DOS64_SYS_TRUENAME       0x030D  ///< (path, buffer, size): the full, canonical long path.
#define DOS64_SYS_SHORT_NAME     0x030E  ///< (path, buffer, size): the full path in 8.3 names.

/**
 * (pattern, name): 1 when the name matches the pattern as DOS64_SYS_FIND_FIRST matches names, else 0. '*' matches any
 * run of characters and '?' any one, without regard to case in the current code page; "*.*" matches every name, and a
 * pattern ending in "." the names without an extension.
 */
#define DOS64_SYS_MATCH_NAME 0x030F

/**
 * (directories or NULL to keep them, DOS64_APPEND_* flags): APPEND's list, "C:\\DATA;D:\\MORE", and how it is used
 * (D179). An existing file opened that is not found is looked for in each directory, by its name.
 */
#define DOS64_SYS_SET_APPEND 0x0310

/** (buffer or NULL, size): APPEND's list into the buffer; returns its DOS64_APPEND_* flags. */
#define DOS64_SYS_GET_APPEND 0x0311

/**
 * (drive, 1 for A:; const dos64_delete_protection *): how the drive keeps the files deleted on it (D198): the Delete
 * Tracker records where each was, the Delete Sentry keeps them in a hidden \SENTRY directory.
 */
#define DOS64_SYS_SET_PROTECTION 0x0312

/** (drive, dos64_delete_protection *): the drive's delete protection. */
#define DOS64_SYS_GET_PROTECTION 0x0313

/** (drive): deletes the files the drive's Delete Sentry keeps; returns how many. */
#define DOS64_SYS_PURGE_SENTRY 0x0314

#define DOS64_PROTECT_NONE    0  ///< Deleted files are gone, but for their directory entries.
#define DOS64_PROTECT_TRACKER 1  ///< \PCTRACKR.DEL records where each deleted file's data was.
#define DOS64_PROTECT_SENTRY  2  ///< Deleted files are moved into \SENTRY, and purged by age and space.

#define DOS64_PROTECT_PATTERNS 256  ///< Bytes of the Sentry's file patterns, with their terminator.

/**
 * (path): the password level of a file or directory, DR-DOS's rights word (D238, D239): DOS64_PASSWORD_* when PASSWORD
 * set it, 0 without a password. The directories on the way need their passwords, given after their names.
 */
#define DOS64_SYS_PASSWORD_GET 0x0315

/**
 * (path, password, level): gives a file or directory @p password with @p level (DOS64_PASSWORD_*, or any rights word),
 * or removes its password with level 0; a NULL @p password with a level changes the level of the password it has,
 * DOS64_E_INVALID_DATA when it has none. A file or directory with a password needs it, after its name or as the
 * global password, to be given another level, another password or none. Only the first eight characters of a password
 * count, in either case. DOS64_E_INVALID_NAME for a blank password, the root and the file passwords are kept in.
 */
#define DOS64_SYS_PASSWORD_SET 0x0316

/** (password): sets the global password, tried for every file and directory until it is removed; NULL removes it. */
#define DOS64_SYS_PASSWORD_GLOBAL 0x0317

#define DOS64_PASSWORD_DELETE 0x0111  ///< PASSWORD /D: deleting, renaming and changing attributes need the password.
#define DOS64_PASSWORD_WRITE  0x0555  ///< /W: writing too.
#define DOS64_PASSWORD_READ   0x0DDD  ///< /R, and /P on a directory: reading and going into it too.

// DR-DOS's system security (D241, D242), which LOGIN and LOCK use.

/** (dos64_security_info *): whether security is on, how many secured drives are closed, and the security directory. */
#define DOS64_SYS_SECURITY_GET 0x0318

/**
 * (key): which key it is: DOS64_SECURITY_USER, the User Key in USER.SYS while security is on, or DOS64_SECURITY_MASTER,
 * the Master Key of the disk DOS64 started from or of others, whose secured drives it opens; DOS64_E_INVALID_PASSWORD
 * for neither.
 */
#define DOS64_SYS_SECURITY_KEY 0x0319

/** (path): sets the security directory, which holds USER.SYS, LOGIN.TXT and LOGIN.ERR. */
#define DOS64_SYS_SECURITY_DIRECTORY 0x031A

/**
 * (master, new master, new user): turns security on, or changes its keys, securing the FAT partitions of the disk
 * DOS64 started from; with a NULL new master, turns it off. While it is on, @p master must be its Master Key:
 * DOS64_E_INVALID_PASSWORD otherwise. DOS64_E_INVALID_NAME for keys that are not, DOS64_E_NOT_SUPPORTED when DOS64 did
 * not start from a partitioned disk: its FAT partitions are DR-DOS's secured types on an MBR disk, DOS64's secured type
 * GUID on a GPT one.
 */
#define DOS64_SYS_SECURITY_SET 0x031B

/**
 * (dos64_loader_volume_info *): the volume the firmware started the loader from, which holds LOADER.INI in \EFI\DOS64
 * (D262): its drive, when it has one, else its disk and sectors, usually the EFI System partition's.
 * DOS64_E_FILE_NOT_FOUND when DOS64 does not know it.
 */
#define DOS64_SYS_LOADER_VOLUME 0x031C

#define DOS64_SECURITY_USER   1
#define DOS64_SECURITY_MASTER 2

#define DOS64_APPEND_SEARCH      0x01  ///< /X: searching for files and running programs use the list too.
#define DOS64_APPEND_PATH        0x02  ///< /PATH:ON: a name given with a drive or a directory goes through it too.
#define DOS64_APPEND_ENVIRONMENT 0x04  ///< /E: the list is each program's APPEND variable, not the kernel's.

/// Attributes.
#define DOS64_ATTR_READ_ONLY 0x01
#define DOS64_ATTR_HIDDEN    0x02
#define DOS64_ATTR_SYSTEM    0x04
#define DOS64_ATTR_VOLUME    0x08
#define DOS64_ATTR_DIRECTORY 0x10
#define DOS64_ATTR_ARCHIVE   0x20

    // Group 0x04: memory.

#define DOS64_SYS_ALLOCATE        0x0400  ///< (bytes, DOS64_MEMORY_* flags): returns the address of a new block.
#define DOS64_SYS_FREE            0x0401  ///< (address)
#define DOS64_SYS_RESIZE          0x0402  ///< (address, bytes): resizes a block in place.
/// (address or NULL): the size of a block, or with NULL the memory free for programs.
#define DOS64_SYS_QUERY           0x0403
/**
 * (block, linear): shows a whole block of the program's own also at @p linear, a page-aligned address below 4 GiB,
 * which DOS programs use (D098): the same memory at two addresses, code included. The alias goes when the block is
 * freed or shrunk, or the program ends. DOS64_E_ACCESS_DENIED when the addresses are taken.
 */
#define DOS64_SYS_MAP_LOW         0x0404
#define DOS64_SYS_UNMAP_LOW       0x0405  ///< (linear): removes the alias DOS64_SYS_MAP_LOW made there.
/**
 * (linear, pages): takes pages out of an alias DOS64_SYS_MAP_LOW made, so that accesses there fault: the VDM leaves
 * the emulated devices' memory out of what DPMI clients reach directly (D101). They stay out until the alias goes.
 */
#define DOS64_SYS_UNMAP_LOW_PAGES 0x0406
/**
 * (address, linear, pages): shows @p pages pages of a block of the program's own, from @p address, a page-aligned
 * address within it, also at @p linear, below 4 GiB, as DOS64_SYS_MAP_LOW shows a whole block: the VDM shows the
 * emulated adapter's video memory where a DPMI client draws (D375). DOS64_SYS_UNMAP_LOW with @p linear removes them;
 * they go too when their pages are freed, or the program ends. DOS64_E_ACCESS_DENIED when the addresses are taken.
 */
#define DOS64_SYS_MAP_LOW_PAGES   0x0407

#define DOS64_MEMORY_EXECUTE 0x01  ///< Code may run from the block.
#define DOS64_MEMORY_ZERO    0x02  ///< The block is zeroed.

    // Group 0x05: time.

#define DOS64_SYS_GET_TIME     0x0500  ///< (dos64_time *): local date and time.
#define DOS64_SYS_SET_TIME     0x0501  ///< (const dos64_time *)
#define DOS64_SYS_TICKS        0x0502  ///< (): milliseconds since start-up.
#define DOS64_SYS_SLEEP        0x0503  ///< (milliseconds)
/** (): microseconds since start-up, the same clock as DOS64_SYS_TICKS with the time within its millisecond. */
#define DOS64_SYS_MICROSECONDS 0x0504
/** (): UTC now, in microseconds since 1970-01-01 00:00 UTC (D255). */
#define DOS64_SYS_GET_UTC      0x0505
/** (microseconds since 1970 in UTC): sets the clock, and the RTC as RTC= keeps it, from UTC, as NTP does (D255). */
#define DOS64_SYS_SET_UTC      0x0506
/** (dos64_time_zone *): the time zone, from CONFIG.SYS's TZ=, and the kind of local time in force now (D255). */
#define DOS64_SYS_TIME_ZONE    0x0507
/**
 * (dos64_zone_time *, DOS64_CONVERT_*): a time in UTC and in local time in the zone, at the offset in force then
 * (D257). From UTC, or from local time: of an hour that repeats as summer time ends, the first, summer's, unless
 * DOS64_CONVERT_SECOND; of one that summer time skips, as if the time before went on. Local time is given back as the
 * zone tells it, the offset and whether it is summer time with it, and with DOS64_CONVERT_ABBREVIATION the
 * abbreviation of the local time then; without it, the structure ends before its abbreviation.
 */
#define DOS64_SYS_CONVERT_TIME 0x0508

/**
 * (DOS64_WAKE_*, name, dos64_time *): the times the computer switches itself on, through the RTC's alarm, when DOS64
 * has switched it off (D270). Each program sets its own under a name, such as "ALARM", up to 15 characters, so that
 * one does not undo another's; the earliest still to come is set into the RTC as DOS64 switches the computer off. The
 * times are local time; they last until DOS64 switches the computer off or restarts it. DOS64_WAKE_GET returns 1 and
 * the name's time, or 0 when it has none; DOS64_WAKE_SET fails with DOS64_E_INVALID_DATA for a time gone by, and with
 * DOS64_E_NOT_SUPPORTED where the computer has no RTC alarm that can switch it on.
 */
#define DOS64_SYS_WAKE 0x0509

#define DOS64_WAKE_GET    0
#define DOS64_WAKE_SET    1
#define DOS64_WAKE_CANCEL 2

#define DOS64_CONVERT_FROM_UTC     0x00  ///< dos64_zone_time.utc is given.
#define DOS64_CONVERT_FROM_LOCAL   0x01  ///< dos64_zone_time.local is given.
#define DOS64_CONVERT_SECOND       0x02  ///< From local time, the second of a repeated hour, standard time's.
#define DOS64_CONVERT_ABBREVIATION 0x04  ///< dos64_zone_time.abbreviation is given back too.

    // Group 0x06: devices.

#define DOS64_SYS_IOCTL 0x0600  ///< (handle, DOS64_IOCTL_*, argument): the functions are in <ioctl.h>.

#define DOS64_BATTERIES       4            ///< Batteries dos64_power_status describes at most.
#define DOS64_BATTERY_UNKNOWN 0xFFFFFFFFU  ///< A battery value its firmware does not know.

#define DOS64_BATTERY_DISCHARGING 0x01
#define DOS64_BATTERY_CHARGING    0x02
#define DOS64_BATTERY_CRITICAL    0x04

    /** A battery, as ACPI's _BIX or _BIF and _BST describe it. */
    typedef struct
    {
        uint8_t  present;    ///< A battery is in the bay.
        uint8_t  milliamps;  ///< Capacities in mAh and rates in mA; otherwise mWh and mW.
        uint8_t  rechargeable;
        uint8_t  reserved;
        uint32_t state;                                      ///< DOS64_BATTERY_* bits.
        uint32_t design_capacity, full_capacity, remaining;  ///< DOS64_BATTERY_UNKNOWN when not known.
        uint32_t rate;                                       ///< Of charge or discharge.
        uint32_t design_voltage, voltage;                    ///< mV.
        uint32_t warning, low;                               ///< The capacities at which the firmware warns.
        uint32_t cycles;                                     ///< Charge cycles.
        char     model[32], serial[32], type[32], oem[32];
    } dos64_battery;

    /** What DOS64_SYS_POWER_STATUS gives. */
    typedef struct
    {
        uint32_t      size;     ///< Of this structure, set by the caller.
        uint8_t       setting;  ///< DOS64_POWER_*.
        int8_t        ac;       ///< 1 on mains power, 0 on batteries, -1 when no AC adapter tells.
        uint8_t       battery_count;
        uint8_t       reserved;
        uint64_t      idle_us;       ///< Microseconds the processor was halted since start-up.
        uint64_t      up_us;         ///< Microseconds since start-up.
        uint64_t      halted_polls;  ///< Times a polling program was halted.
        dos64_battery batteries[DOS64_BATTERIES];
    } dos64_power_status;

#define DOS64_POWER_CAN_SLEEP 0x01  ///< dos64_power_timers.flags: the computer can sleep, so sleep may be set.
#define DOS64_POWER_CAN_OFF   0x02  ///< The computer can switch itself off.
#define DOS64_POWER_BLANK     0x04  ///< The monitor is blank now.

    /**
     * DOS64_SYS_POWER_TIMERS's settings: after how many seconds without a key, the mouse or a disk transfer the disks
     * stand by, the monitor is blanked, the computer sleeps and it switches off; 0 for never.
     */
    typedef struct
    {
        uint32_t size;     ///< Of this structure, set by the caller.
        uint32_t disk;     ///< Seconds since a disk's last transfer before it stands by.
        uint32_t monitor;  ///< Seconds without a key or the mouse before the monitor is blanked.
        uint32_t sleep;    ///< Seconds without a key, the mouse or a disk transfer before the computer sleeps.
        uint32_t off;      ///< Seconds without them before it switches off.
        uint32_t idle;     ///< Given back: seconds since the last key or mouse movement.
        uint32_t flags;    ///< Given back: DOS64_POWER_CAN_SLEEP, _CAN_OFF and _BLANK.
        uint32_t reserved;
    } dos64_power_timers;

    /** A drive's delete protection: DOS64_SYS_SET_PROTECTION and DOS64_SYS_GET_PROTECTION. */
    typedef struct
    {
        uint8_t  mode;  ///< DOS64_PROTECT_*.
        uint8_t  reserved[3];
        uint32_t days;     ///< Sentry: days a file is kept; 0 for no limit.
        uint32_t percent;  ///< Sentry: of the drive's size, at most, that \SENTRY's files take.
        uint32_t entries;  ///< Tracker: files \PCTRACKR.DEL remembers; 0 for the number its size gives.
        char     patterns[DOS64_PROTECT_PATTERNS];  ///< Sentry: the files kept, as "*.* -*.TMP".
    } dos64_delete_protection;

    /** The loader's volume: DOS64_SYS_LOADER_VOLUME. */
    typedef struct
    {
        uint8_t  drive;  ///< 1 for A: to 26 for Z:, when the volume has a letter; 0 when it has none.
        uint8_t  disk;   ///< The DOS64_DISK_FIRST number of its disk.
        uint8_t  reserved[6];
        uint64_t first_sector;  ///< Its first sector on the disk, 0 for a whole disk.
        uint64_t sectors;
    } dos64_loader_volume_info;

    /** DR-DOS's system security: DOS64_SYS_SECURITY_GET. */
    typedef struct
    {
        uint8_t on;              ///< DOS64 started from a disk with a Master Key: LOGIN takes the User Key too.
        uint8_t closed;          ///< Secured drives closed until a Master Key is given.
        char    directory[256];  ///< The security directory.
    } dos64_security_info;

    // Group 0x06, from 0x40: joysticks and gamepads (D349). Each device the kernel's drivers know (USB HID joysticks
    // and gamepads, and Xbox controllers) is numbered from 0 in the order they were plugged in; one unplugged leaves
    // its number to the next. Each has up to DOS64_JOYSTICK_AXES axes, DOS64_JOYSTICK_HATS hat switches and
    // DOS64_JOYSTICK_BUTTONS buttons. An axis is given as the device reports it and calibrated: from -32767 at its
    // least (left, up, or a trigger released) to 32767 at its most, 0 at its centre, as the calibration of its kind of
    // device, known by its vendor and product, says.

/** (index from 0, dos64_joystick_info *): what device @p index is; DOS64_E_NO_MORE_FILES past the last. */
#define DOS64_SYS_JOYSTICK_INFO 0x0640

/**
 * (index from 0, dos64_joystick_state *): the device's axes, hats and buttons as its last report left them;
 * DOS64_E_NO_MORE_FILES past the last.
 */
#define DOS64_SYS_JOYSTICK_STATE 0x0641

/** (index from 0, dos64_joystick_calibration *): the calibration device @p index uses; DOS64_E_NO_MORE_FILES past. */
#define DOS64_SYS_JOYSTICK_GET_CALIBRATION 0x0642

/**
 * (const dos64_joystick_calibration *): sets the calibration of every device of its vendor and product, those plugged
 * in and those plugged in later, until DOS64 restarts. An axis whose minimum is not below its maximum, or whose centre
 * is outside them, keeps the driver's own; a calibration with no such axis forgets the one set before.
 * DOS64_E_NO_MORE_FILES when the kernel keeps DOS64_JOYSTICK_CALIBRATIONS of other devices already.
 */
#define DOS64_SYS_JOYSTICK_SET_CALIBRATION 0x0643

#define DOS64_JOYSTICK_AXES         8
#define DOS64_JOYSTICK_HATS         4
#define DOS64_JOYSTICK_BUTTONS      32
#define DOS64_JOYSTICK_CALIBRATIONS 16    ///< Kinds of devices the kernel keeps a calibration for.
#define DOS64_JOYSTICK_HAT_CENTERED 0xFF  ///< A hat switch not pressed, in dos64_joystick_state's hats.
#define DOS64_JOYSTICK_AXIS_MAX     32767

/// What a device is, in dos64_joystick_info's kind.
#define DOS64_JOYSTICK_HID     1  ///< A USB HID joystick or gamepad.
#define DOS64_JOYSTICK_XBOX360 2  ///< An Xbox 360 controller, or one that speaks its protocol, wired.
#define DOS64_JOYSTICK_XBOXONE 3  ///< An Xbox One or Xbox Series controller (GIP), wired.

/// What an axis is, in dos64_joystick_info's axes.
#define DOS64_JOYSTICK_AXIS_X             1
#define DOS64_JOYSTICK_AXIS_Y             2
#define DOS64_JOYSTICK_AXIS_Z             3
#define DOS64_JOYSTICK_AXIS_RX            4
#define DOS64_JOYSTICK_AXIS_RY            5
#define DOS64_JOYSTICK_AXIS_RZ            6
#define DOS64_JOYSTICK_AXIS_SLIDER        7
#define DOS64_JOYSTICK_AXIS_DIAL          8
#define DOS64_JOYSTICK_AXIS_WHEEL         9
#define DOS64_JOYSTICK_AXIS_RUDDER        10
#define DOS64_JOYSTICK_AXIS_THROTTLE      11
#define DOS64_JOYSTICK_AXIS_ACCELERATOR   12
#define DOS64_JOYSTICK_AXIS_BRAKE         13
#define DOS64_JOYSTICK_AXIS_STEERING      14
#define DOS64_JOYSTICK_AXIS_LEFT_TRIGGER  15
#define DOS64_JOYSTICK_AXIS_RIGHT_TRIGGER 16

    /** A joystick or a gamepad: DOS64_SYS_JOYSTICK_INFO. */
    typedef struct
    {
        uint32_t size;             ///< Of this structure, set by the caller.
        uint32_t id;               ///< Each device plugged in has its own, until DOS64 restarts.
        uint16_t vendor, product;  ///< USB's IDs.
        uint8_t  kind;             ///< DOS64_JOYSTICK_HID, _XBOX360 or _XBOXONE.
        uint8_t  axis_count, hat_count, button_count;
        uint8_t  axes[DOS64_JOYSTICK_AXES];  ///< What each axis is: DOS64_JOYSTICK_AXIS_*.
        char     name[48];                   ///< Its product's name, as the device gives it, or the driver's.
    } dos64_joystick_info;

    /** A joystick's axes, hats and buttons: DOS64_SYS_JOYSTICK_STATE. */
    typedef struct
    {
        uint32_t size;     ///< Of this structure, set by the caller.
        uint32_t id;       ///< As dos64_joystick_info's.
        uint32_t reports;  ///< Reports the device sent since it was plugged in: changes when something moved.
        uint32_t buttons;  ///< Bit n for button n + 1, while it is down.
        int16_t  axes[DOS64_JOYSTICK_AXES];  ///< Calibrated, from -32767 to 32767.
        uint8_t  hats[DOS64_JOYSTICK_HATS];  ///< 0 up, 1 up and right, ... 7 up and left; DOS64_JOYSTICK_HAT_CENTERED.
        int32_t  raw[DOS64_JOYSTICK_AXES];   ///< As the device reported them.
    } dos64_joystick_state;

    /** An axis's calibration, in the values the device reports. */
    typedef struct
    {
        int32_t  minimum, center, maximum;
        uint16_t dead_zone;  ///< Calibrated values from 0 this close to it are 0, out of DOS64_JOYSTICK_AXIS_MAX.
        uint16_t reserved;
    } dos64_joystick_axis_calibration;

    /** A kind of device's calibration: DOS64_SYS_JOYSTICK_GET_CALIBRATION and DOS64_SYS_JOYSTICK_SET_CALIBRATION. */
    typedef struct
    {
        uint32_t                        size;  ///< Of this structure, set by the caller.
        uint16_t                        vendor, product;
        dos64_joystick_axis_calibration axes[DOS64_JOYSTICK_AXES];
    } dos64_joystick_calibration;

    // Group 0x06, functions 0x50 to 0x5F: graphics tablets' pens (D350). A pen moves the mouse's pointer where it
    // points, its tip the left button and its barrel's buttons the right and middle ones (group 0x0C); these give what
    // the mouse cannot: its pressure, its tilt, its buttons and which end is towards the tablet.

/**
 * (dos64_pen *): the last report of a pen, of whichever tablet sent one last; returns how many tablets there are, 0
 * when there is none, and the dos64_pen is then all zero.
 */
#define DOS64_SYS_PEN_STATE 0x0650

/**
 * (dos64_pen *, count): the pens' reports since the last call, oldest first, at most count of them; returns how many it
 * gave. The kernel keeps the last DOS64_PEN_QUEUE reports, so that a drawing program misses none of a stroke's.
 */
#define DOS64_SYS_PEN_READ 0x0651

#define DOS64_PEN_QUEUE         64      ///< Reports DOS64_SYS_PEN_READ keeps.
#define DOS64_PEN_PRESSURE_FULL 0xFFFF  ///< A dos64_pen's pressure pressed as hard as the pen tells.

/// A dos64_pen's flags.
#define DOS64_PEN_IN_RANGE     0x0001  ///< The pen is near enough to the tablet to move the pointer.
#define DOS64_PEN_TIP          0x0002  ///< Its tip, or its eraser, touches the tablet.
#define DOS64_PEN_BARREL       0x0004  ///< Its barrel's first button.
#define DOS64_PEN_BARREL2      0x0008  ///< Its barrel's second button.
#define DOS64_PEN_ERASER       0x0010  ///< It is the other way up: its eraser is towards the tablet.
#define DOS64_PEN_HAS_PRESSURE 0x0100  ///< The tablet tells the pressure.
#define DOS64_PEN_HAS_TILT     0x0200  ///< The tablet tells the tilt.

    /** A pen's report: DOS64_SYS_PEN_STATE and DOS64_SYS_PEN_READ. */
    typedef struct
    {
        uint32_t flags;     ///< DOS64_PEN_*.
        uint16_t pressure;  ///< 0 to DOS64_PEN_PRESSURE_FULL; 0 when the tip is up or the tablet tells none.
        uint8_t  tablet;    ///< Which tablet, from 0.
        uint8_t  reserved;
        int16_t  tilt_x;           ///< Degrees, -90 to 90, the top of the pen to the right of its tip.
        int16_t  tilt_y;           ///< Degrees, -90 to 90, the top of the pen towards the user.
        int32_t  x, y;             ///< Where the pointer is, in the mouse's virtual screen coordinates.
        uint32_t tablet_x;         ///< Where the pen is on the tablet, in the tablet's steps from its left edge...
        uint32_t tablet_y;         ///< ...and from its top edge.
        uint32_t tablet_x_max;     ///< The tablet's largest tablet_x...
        uint32_t tablet_y_max;     ///< ...and tablet_y.
        uint32_t pressure_levels;  ///< The pressures the tablet tells apart, 0 when it tells none.
        uint32_t reserved2;
        uint64_t time;  ///< Milliseconds since DOS64 started.
    } dos64_pen;

    // Group 0x06, functions 0x60 to 0x6F: Bluetooth (D358). Controllers, USB's built-in ones and dongles, are numbered
    // from 0 in the order they were plugged in; one unplugged leaves its number to the next. Each starts on, and a scan
    // finds the devices around it, BR/EDR's and LE's: their addresses, names, kinds and signals.

/** (index from 0, dos64_bluetooth_controller *): what controller @p index is; DOS64_E_NO_MORE_FILES past the last. */
#define DOS64_SYS_BLUETOOTH_CONTROLLER 0x0660

/**
 * (index from 0, 1 for on or 0 for off): turns the controller on, resetting it and setting it up again, or off,
 * resetting it and leaving it so: off, it scans for nothing, takes no connection and is not seen. Returns once it is
 * done: 0, DOS64_E_NO_MORE_FILES past the last, DOS64_E_NOT_READY when the controller does not answer.
 */
#define DOS64_SYS_BLUETOOTH_POWER 0x0661

/**
 * (index from 0, seconds): starts a scan of about @p seconds, DOS64_BLUETOOTH_SCAN_SECONDS for 0, at most
 * DOS64_BLUETOOTH_SCAN_SECONDS_MAX, and returns at once: BR/EDR's inquiry, then LE's active scanning, each for the
 * time asked, then the names of the BR/EDR devices that did not give theirs. The devices heard are kept and
 * DOS64_SYS_BLUETOOTH_DEVICES lists them, during the scan and after it. A scan that is going on goes on.
 * DOS64_E_NOT_READY while the controller is off; DOS64_E_NO_MORE_FILES past the last.
 */
#define DOS64_SYS_BLUETOOTH_SCAN 0x0662

/** (index from 0): 1 while the controller scans, 0 when it does not; DOS64_E_NO_MORE_FILES past the last. */
#define DOS64_SYS_BLUETOOTH_SCANNING 0x0663

/**
 * (index from 0, dos64_bluetooth_device *, count): the devices the controller heard since it was turned on, the
 * strongest first, then those paired with it that it did not hear: how many there are, DOS64_BLUETOOTH_DEVICES_MAX
 * heard and DOS64_BLUETOOTH_PAIRED_MAX paired at most, of which the first @p count are written. DOS64_E_NO_MORE_FILES
 * past the last.
 */
#define DOS64_SYS_BLUETOOTH_DEVICES 0x0664

/**
 * (index from 0, const dos64_bluetooth_address *, DOS64_BLUETOOTH_PAIR_*): starts pairing the device with the
 * controller and returns at once; DOS64_SYS_BLUETOOTH_PAIRING tells how it goes, and takes the user's answers. The
 * device is connected first, unless it is already, and the pairing's keys are kept in \DOS64\BLUETOOTH.INI, where they
 * stay after DOS64 restarts. A device paired already is paired again. One pairing at a time: DOS64_E_ACCESS_DENIED
 * while another goes on; DOS64_E_NOT_READY while the controller is off; DOS64_E_NO_MORE_FILES past the last.
 */
#define DOS64_SYS_BLUETOOTH_PAIR 0x0665

/**
 * (index from 0, dos64_bluetooth_pairing *, DOS64_BLUETOOTH_ANSWER_*, passkey): the pairing's state, after taking the
 * user's answer, if any: DOS64_BLUETOOTH_ANSWER_YES when the device shows the number to compare too,
 * DOS64_BLUETOOTH_ANSWER_NO when it does not, which, as at any time, gives the pairing up, and
 * DOS64_BLUETOOTH_ANSWER_PASSKEY with the @p passkey the user typed. DOS64_BLUETOOTH_PAIRING_NONE when no pairing was
 * started on the controller since it was turned on. DOS64_E_NO_MORE_FILES past the last.
 */
#define DOS64_SYS_BLUETOOTH_PAIRING 0x0666

/**
 * (index from 0, const dos64_bluetooth_address *): forgets a device paired with the controller, disconnecting it, and
 * takes its keys out of \DOS64\BLUETOOTH.INI. DOS64_E_FILE_NOT_FOUND when it is not paired; DOS64_E_NO_MORE_FILES
 * past the last.
 */
#define DOS64_SYS_BLUETOOTH_FORGET 0x0667

/**
 * (index from 0, const dos64_bluetooth_address *): connects a device paired with the controller, and encrypts the
 * connection with the pairing's keys, returning at once: DOS64_SYS_BLUETOOTH_DEVICES tells when it is connected. A Low
 * Energy device that changes its address is found by its last advertising heard (a scan finds it).
 * DOS64_E_FILE_NOT_FOUND when it is not paired, or when a Low Energy device was not heard; DOS64_E_ALREADY_ASSIGNED
 * when it is connected; DOS64_E_NOT_READY while the controller is off, DOS64_E_WOULD_BLOCK while it connects another;
 * DOS64_E_NO_MORE_FILES past the last.
 */
#define DOS64_SYS_BLUETOOTH_CONNECT 0x0668

/**
 * (index from 0, const dos64_bluetooth_address *): disconnects a device connected to the controller, paired or not.
 * DOS64_E_NOT_CONNECTED when it is not; DOS64_E_NO_MORE_FILES past the last.
 */
#define DOS64_SYS_BLUETOOTH_DISCONNECT 0x0669

/**
 * (index from 0, seconds, DOS64_BLUETOOTH_PAIR_INTERACTIVE or 0): makes the controller visible for @p seconds, at most
 * DOS64_BLUETOOTH_VISIBLE_SECONDS_MAX, and returns at once; 0 ends it. While it is visible, other devices find it, as
 * the computer it is, under NET.CFG's HOST_NAME or DOS64: BR/EDR's inquiries and LE's scans. A device that pairs with
 * it then is DOS64_SYS_BLUETOOTH_PAIRING's pairing, DOS64_BLUETOOTH_PAIRED_INCOMING in its flags, when the call asked
 * for DOS64_BLUETOOTH_PAIR_INTERACTIVE and a program calls DOS64_SYS_BLUETOOTH_VISIBLE_TIME at least every two seconds
 * to show its number and take the user's answer; otherwise, and while another pairing goes on, it is refused. When the
 * time is over the controller listens only for the devices paired with it again. DOS64_E_NOT_READY while the
 * controller is off; DOS64_E_NO_MORE_FILES past the last.
 */
#define DOS64_SYS_BLUETOOTH_VISIBLE 0x066A

/**
 * (index from 0): the seconds the controller stays visible, 0 when it is not; a program that answers the pairings
 * devices start calls it at least every two seconds. DOS64_E_NO_MORE_FILES past the last.
 */
#define DOS64_SYS_BLUETOOTH_VISIBLE_TIME 0x066B

#define DOS64_BLUETOOTH_VISIBLE_SECONDS 120  ///< How long BLUETOOTH VISIBLE makes a controller visible, unless told.
#define DOS64_BLUETOOTH_VISIBLE_SECONDS_MAX 300  ///< The longest a controller is visible at once.

#define DOS64_BLUETOOTH_SCAN_SECONDS     10   ///< A scan's length when none is asked for.
#define DOS64_BLUETOOTH_SCAN_SECONDS_MAX 60   ///< The longest scan.
#define DOS64_BLUETOOTH_DEVICES_MAX      64   ///< Devices a controller keeps: where more are heard, the oldest go.
#define DOS64_BLUETOOTH_PAIRED_MAX       64   ///< Devices paired, every controller's together.
#define DOS64_BLUETOOTH_NAME_MAX         64   ///< Bytes of a device's name kept, UTF-8, with no NUL.
#define DOS64_BLUETOOTH_NO_SIGNAL        127  ///< A signal not told, in dos64_bluetooth_device's signal.

/// A controller's state, in dos64_bluetooth_controller's state.
#define DOS64_BLUETOOTH_OFF      0  ///< Turned off.
#define DOS64_BLUETOOTH_STARTING 1  ///< Being reset and set up.
#define DOS64_BLUETOOTH_ON       2  ///< Working.
#define DOS64_BLUETOOTH_FAILED   3  ///< It did not answer as it was set up.

/// What a controller has, in dos64_bluetooth_controller's flags.
#define DOS64_BLUETOOTH_BREDR    0x01  ///< BR/EDR, classic Bluetooth.
#define DOS64_BLUETOOTH_LE       0x02  ///< Low Energy.
#define DOS64_BLUETOOTH_SCANNING 0x04  ///< It scans.

    /** A Bluetooth controller: DOS64_SYS_BLUETOOTH_CONTROLLER. */
    typedef struct
    {
        uint32_t size;         ///< Of this structure, set by the caller.
        uint32_t id;           ///< Each controller plugged in has its own, until DOS64 restarts.
        uint8_t  address[6];   ///< Its address, its most significant byte first, as it is written.
        uint8_t  state;        ///< DOS64_BLUETOOTH_OFF, _STARTING, _ON or _FAILED.
        uint8_t  flags;        ///< DOS64_BLUETOOTH_BREDR, _LE and _SCANNING.
        uint8_t  hci_version;  ///< The Core Specification's version it implements: 6 for 4.0, 9 for 5.0, 13 for 5.4.
        uint8_t  lmp_version;  ///< Its link manager's, numbered as hci_version.
        uint16_t hci_revision;
        uint16_t lmp_subversion;
        uint16_t manufacturer;     ///< The Bluetooth SIG's company identifier: 2 Intel, 10 CSR, 93 Realtek...
        uint16_t vendor, product;  ///< USB's IDs.
        uint8_t  features[8];      ///< Its LMP features, as the controller gives them.
        char     name[16];         ///< The kernel's name for it: hci0, hci1...
        char     device[24];       ///< The USB device it is, as the kernel's log names it.
    } dos64_bluetooth_controller;

/// What a device is, in dos64_bluetooth_device's kind: from its class of device or its appearance.
#define DOS64_BLUETOOTH_KIND_UNKNOWN  0
#define DOS64_BLUETOOTH_KIND_COMPUTER 1
#define DOS64_BLUETOOTH_KIND_PHONE    2
#define DOS64_BLUETOOTH_KIND_HEADSET  3  ///< A headset, headphones or earbuds.
#define DOS64_BLUETOOTH_KIND_SPEAKER  4  ///< A loudspeaker, or another audio device: hi-fi, car audio...
#define DOS64_BLUETOOTH_KIND_KEYBOARD 5
#define DOS64_BLUETOOTH_KIND_MOUSE    6   ///< A mouse, a trackball or a touchpad.
#define DOS64_BLUETOOTH_KIND_COMBO    7   ///< A keyboard with a pointing device.
#define DOS64_BLUETOOTH_KIND_GAMEPAD  8   ///< A gamepad or a joystick.
#define DOS64_BLUETOOTH_KIND_TABLET   9   ///< A graphics tablet, or a pen.
#define DOS64_BLUETOOTH_KIND_REMOTE   10  ///< A remote control.
#define DOS64_BLUETOOTH_KIND_INPUT    11  ///< Another input device.
#define DOS64_BLUETOOTH_KIND_DISPLAY  12  ///< A television, a monitor, a projector, a video device.
#define DOS64_BLUETOOTH_KIND_WATCH    13  ///< A watch, or another wearable.
#define DOS64_BLUETOOTH_KIND_PRINTER  14  ///< A printer, a scanner, a camera.
#define DOS64_BLUETOOTH_KIND_NETWORK  15  ///< A network access point.
#define DOS64_BLUETOOTH_KIND_HEALTH   16  ///< A health or fitness sensor.
#define DOS64_BLUETOOTH_KIND_TOY      17
#define DOS64_BLUETOOTH_KIND_TAG      18  ///< A tag or a beacon.
#define DOS64_BLUETOOTH_KIND_OTHER    19  ///< Something else the device told.

/// What is known of a device, in dos64_bluetooth_device's flags.
#define DOS64_BLUETOOTH_DEVICE_BREDR       0x0001  ///< Heard over BR/EDR, through an inquiry.
#define DOS64_BLUETOOTH_DEVICE_LE          0x0002  ///< Heard over LE, advertising.
#define DOS64_BLUETOOTH_DEVICE_RANDOM      0x0004  ///< Its LE address is a random one, not its public address.
#define DOS64_BLUETOOTH_DEVICE_NAME        0x0008  ///< It told a name, which may be shortened.
#define DOS64_BLUETOOTH_DEVICE_FULL_NAME   0x0010  ///< The name is its whole name.
#define DOS64_BLUETOOTH_DEVICE_CLASS       0x0020  ///< It told its class of device.
#define DOS64_BLUETOOTH_DEVICE_APPEARANCE  0x0040  ///< It told its appearance.
#define DOS64_BLUETOOTH_DEVICE_CONNECTABLE 0x0080  ///< It takes connections over LE.
#define DOS64_BLUETOOTH_DEVICE_PAIRED      0x0100  ///< It is paired with the controller.
#define DOS64_BLUETOOTH_DEVICE_CONNECTED   0x0200  ///< It is connected to the controller.
#define DOS64_BLUETOOTH_DEVICE_ENCRYPTED   0x0400  ///< Its connection is encrypted.
#define DOS64_BLUETOOTH_DEVICE_HEARD   0x0800  ///< The controller heard it since it was turned on: signal and age hold.
#define DOS64_BLUETOOTH_DEVICE_BATTERY 0x1000  ///< It told its battery's level since DOS64 started: battery holds.

    /** A device a controller heard: DOS64_SYS_BLUETOOTH_DEVICES. */
    typedef struct
    {
        uint8_t  address[6];    ///< Its most significant byte first, as it is written.
        uint8_t  kind;          ///< DOS64_BLUETOOTH_KIND_*.
        int8_t   signal;        ///< The last signal heard, in dBm; DOS64_BLUETOOTH_NO_SIGNAL when none was told.
        uint16_t flags;         ///< DOS64_BLUETOOTH_DEVICE_*.
        uint16_t appearance;    ///< LE's appearance, with DOS64_BLUETOOTH_DEVICE_APPEARANCE.
        uint32_t device_class;  ///< BR/EDR's 24-bit class of device, with DOS64_BLUETOOTH_DEVICE_CLASS.
        uint32_t age;           ///< Seconds since it was last heard.
        char     name[DOS64_BLUETOOTH_NAME_MAX + 1];  ///< UTF-8, ending with a NUL; empty when it told none.
        uint8_t  battery;  ///< Its battery's last level, 0 to 100 %, with DOS64_BLUETOOTH_DEVICE_BATTERY; else 0.
        uint8_t  reserved[2];
    } dos64_bluetooth_device;

/// Where an address comes from, in dos64_bluetooth_address's type.
#define DOS64_BLUETOOTH_ADDRESS_ANY       0  ///< As the controller heard the device, BR/EDR first, or as it was paired.
#define DOS64_BLUETOOTH_ADDRESS_BREDR     1  ///< Classic Bluetooth.
#define DOS64_BLUETOOTH_ADDRESS_LE_PUBLIC 2  ///< Low Energy, the device's public address.
#define DOS64_BLUETOOTH_ADDRESS_LE_RANDOM 3  ///< Low Energy, a random address.

    /** A device's address, as DOS64_SYS_BLUETOOTH_PAIR and the calls after it take it. */
    typedef struct
    {
        uint8_t address[6];  ///< Its most significant byte first, as it is written.
        uint8_t type;        ///< DOS64_BLUETOOTH_ADDRESS_*.
        uint8_t reserved;
    } dos64_bluetooth_address;

/// How DOS64_SYS_BLUETOOTH_PAIR pairs.
#define DOS64_BLUETOOTH_PAIR_INTERACTIVE \
    0x01  ///< A user sees the number or the passkey, and answers; else none is asked.

/// A pairing's state, in dos64_bluetooth_pairing's state.
#define DOS64_BLUETOOTH_PAIRING_NONE       0
#define DOS64_BLUETOOTH_PAIRING_CONNECTING 1  ///< The device is being connected.
#define DOS64_BLUETOOTH_PAIRING_WORKING    2  ///< Keys are being exchanged, or the connection encrypted.
#define DOS64_BLUETOOTH_PAIRING_COMPARE    3  ///< The device shows value too? Answer YES or NO.
#define DOS64_BLUETOOTH_PAIRING_DISPLAY    4  ///< The device's user types value; keys tells the digits typed.
#define DOS64_BLUETOOTH_PAIRING_ENTER      5  ///< The user types the passkey the device shows: answer PASSKEY.
#define DOS64_BLUETOOTH_PAIRING_DONE       6  ///< Paired: the keys are kept.
#define DOS64_BLUETOOTH_PAIRING_FAILED     7  ///< failure tells why.

/// The user's answers to DOS64_SYS_BLUETOOTH_PAIRING.
#define DOS64_BLUETOOTH_ANSWER_NONE    0
#define DOS64_BLUETOOTH_ANSWER_YES     1  ///< The device shows the same number.
#define DOS64_BLUETOOTH_ANSWER_NO      2  ///< It does not, or the user gives the pairing up.
#define DOS64_BLUETOOTH_ANSWER_PASSKEY 3  ///< The passkey typed, 0 to 999999.

/// Why a pairing failed, in dos64_bluetooth_pairing's failure.
#define DOS64_BLUETOOTH_FAILURE_NONE           0
#define DOS64_BLUETOOTH_FAILURE_CANCELLED      1  ///< The user answered NO, or gave the pairing up.
#define DOS64_BLUETOOTH_FAILURE_REFUSED        2  ///< The device refused, or its user did.
#define DOS64_BLUETOOTH_FAILURE_TIMEOUT        3  ///< The device stopped answering.
#define DOS64_BLUETOOTH_FAILURE_AUTHENTICATION 4  ///< The values did not match: a wrong passkey, or another device.
#define DOS64_BLUETOOTH_FAILURE_CONNECTION     5  ///< The device could not be connected, or its connection went.
#define DOS64_BLUETOOTH_FAILURE_NOT_SUPPORTED  6  ///< It asks for what DOS64 does not do, as a PIN code.
#define DOS64_BLUETOOTH_FAILURE_PROTOCOL       7  ///< It sent a message out of its place, or one that makes no sense.

/// What a pairing gave, in dos64_bluetooth_pairing's flags.
#define DOS64_BLUETOOTH_PAIRED_AUTHENTICATED 0x01  ///< Protected from another device in between: not Just Works.
#define DOS64_BLUETOOTH_PAIRED_SECURE        0x02  ///< With Secure Connections' P-256 keys.
#define DOS64_BLUETOOTH_PAIRED_INCOMING      0x04  ///< In every state: the device started it, DOS64 being visible.

    /** A pairing: DOS64_SYS_BLUETOOTH_PAIRING. */
    typedef struct
    {
        uint32_t size;        ///< Of this structure, set by the caller.
        uint8_t  state;       ///< DOS64_BLUETOOTH_PAIRING_*.
        uint8_t  failure;     ///< DOS64_BLUETOOTH_FAILURE_*, with DOS64_BLUETOOTH_PAIRING_FAILED.
        uint8_t  reason;      ///< The code behind failure: HCI's error code over BR/EDR, SMP's over LE; 0 for none.
        uint8_t  keys;        ///< DOS64_BLUETOOTH_PAIRING_DISPLAY: the digits the device's user has typed.
        uint8_t  address[6];  ///< The device's, its most significant byte first.
        uint8_t  type;        ///< DOS64_BLUETOOTH_ADDRESS_BREDR, _LE_PUBLIC or _LE_RANDOM.
        uint8_t  flags;       ///< DOS64_BLUETOOTH_PAIRED_*: with _DONE; _INCOMING in every state.
        uint32_t value;       ///< The number to compare, or the passkey to type, 0 to 999999.
        char     name[DOS64_BLUETOOTH_NAME_MAX + 1];  ///< The device's, UTF-8, ending with a NUL; empty when unknown.
        uint8_t  reserved[3];
    } dos64_bluetooth_pairing;

    // Group 0x07: drives.

#define DOS64_SYS_GET_DRIVE  0x0700  ///< (): the current drive, 0 for A:.
#define DOS64_SYS_SET_DRIVE  0x0701  ///< (drive): returns the number of drive letters.
#define DOS64_SYS_DRIVE_INFO 0x0702  ///< (drive, 0 for the current one, 1 for A:; dos64_drive_info *)
#define DOS64_SYS_SET_LABEL  0x0703  ///< (drive, label)

/**
 * (drive, 1 for A:; DOS64_CD_*; argument; second): a CD drive's audio, as MSCDEX's audio requests gave it (D267). The
 * audio sectors are read and played on the sound card, mixed with the rest at the CD volume, or, where the drive cannot
 * read them or no sound card is loaded, played by the drive itself to its own output. Sectors are logical block
 * addresses, 75 a second: MSF 00:02:00 is sector 0. DOS64_E_INVALID_DRIVE for a drive that is not a CD drive,
 * DOS64_E_NOT_READY without a disc, DOS64_E_INVALID_PARAMETER for a range off the disc.
 */
#define DOS64_SYS_CD_AUDIO 0x0704

/**
 * (drive: 0 to ask, 1 for A:, 2 for B:): which letter a single floppy drive is now, A: or B:, as DOS kept it at
 * 0050h:0004h: returns it, 1 for A:, or 0 before either has been used, when the first used takes the drive without
 * asking for its diskette. Given a letter, the drive becomes it without asking for the diskette, as a program
 * does that asked for it itself; what was written to the other letter's diskette is written out first.
 * DOS64_E_INVALID_FUNCTION when A: and B: are not one drive.
 */
#define DOS64_SYS_FLOPPY_LETTER 0x0705

#define DOS64_CD_TOC    0  ///< (dos64_cd_toc *): the disc's table of contents, read again from the disc.
#define DOS64_CD_PLAY   1  ///< (first sector, sectors): plays them, stopping what played.
#define DOS64_CD_STOP   2  ///< Stops, forgetting where it was.
#define DOS64_CD_PAUSE  3  ///< Pauses, keeping where it was.
#define DOS64_CD_RESUME 4  ///< Plays on from where it paused.
#define DOS64_CD_STATUS 5  ///< (dos64_cd_audio_status *)
#define DOS64_CD_VOLUME 6  ///< (left | right << 8, each 0 to 255): each channel's volume, 255 at first.

#define DOS64_CD_STOPPED 0
#define DOS64_CD_PLAYING 1
#define DOS64_CD_PAUSED  2

#define DOS64_CD_TRACK_DATA 0x04  ///< dos64_cd_track.control: a data track; audio tracks have it clear.

/**
 * (drive, 1 for A:; path): makes the drive a SUBST drive for a directory of another drive, as SUBST does; a path on a
 * SUBST drive means the directory on its host. DOS64_E_INVALID_DRIVE when the letter is past LASTDRIVE or already in
 * use, DOS64_E_PATH_NOT_FOUND when the directory does not exist.
 */
#define DOS64_SYS_SUBST 0x0780

/** (drive, 1 for A:): ends a SUBST drive. DOS64_E_INVALID_DRIVE when it is not one, or is the current drive. */
#define DOS64_SYS_UNSUBST 0x0781

/**
 * (drive, 1 for A:; buffer, size): the directory a SUBST drive stands for, as "C:\\DIR". DOS64_E_INVALID_DRIVE when
 * the drive is not a SUBST drive.
 */
#define DOS64_SYS_SUBST_PATH 0x0782

/**
 * (drive, to; both 1 for A:): sends a drive's requests to another drive, as ASSIGN does (D177); to 0 ends that.
 * DOS64_E_INVALID_DRIVE when @p to is not a drive, is the drive itself or is assigned itself, or when another drive is
 * assigned to the drive. The disk IOCTLs are not sent on, as MS-DOS's were not.
 */
#define DOS64_SYS_ASSIGN 0x0783

/** (drive, 1 for A:): the drive it is assigned to, 1 for A:, or 0 when it is not assigned. */
#define DOS64_SYS_ASSIGNED 0x0784

/**
 * (drive, 1 for A:; path): joins a drive to an empty directory of another drive, as JOIN does (D178): the drive's root
 * is that directory, and its letter is no drive until DOS64_SYS_UNJOIN. DOS64_E_INVALID_DRIVE when either drive is
 * not one of its own (SUBST, a share, joined or assigned), the drive is current or has drives joined to it, or the
 * path is a root; DOS64_E_PATH_NOT_FOUND without the directory; DOS64_E_ACCESS_DENIED when it is not empty.
 */
#define DOS64_SYS_JOIN 0x0785

/** (drive, 1 for A:): ends a drive's join. DOS64_E_INVALID_DRIVE when it is not joined. */
#define DOS64_SYS_UNJOIN 0x0786

/** (drive, 1 for A:; buffer, size): the directory a joined drive is, as "C:\\MNT". DOS64_E_INVALID_DRIVE when it is not
 * joined. */
#define DOS64_SYS_JOIN_PATH 0x0787

/**
 * (1 on, 0 off, -1 to ask): XDF's view of the floppy controller's drives, which XDF.COM turns on and XDF /U off;
 * returns the old setting. With it on, an XDF disk is read and written as its logical sectors, which the FAT driver
 * mounts (D228). The disks in the drives are looked at again when it changes.
 */
#define DOS64_SYS_XDF 0x0788

/**
 * Installable file systems, from 0x90 (D392): OS/2's DosFSAttach, DosQueryFSAttach and DosFSCtl, for the drives and
 * devices of the file system drivers (FSDs) and their own functions.
 */

/**
 * (device, FSD name, data, size, DOS64_FS_ATTACH or DOS64_FS_DETACH): attaches the drive "X:", or the device
 * "\\DEV\\name", to the remote file system driver of the name, which takes @p size bytes of @p data as it says, or
 * detaches it, as OS/2's DosFSAttach. DOS64_E_ALREADY_ASSIGNED when the drive is in use, DOS64_E_INVALID_DRIVE when
 * it is not attached, DOS64_E_SHARING_VIOLATION while files are open on it, DOS64_E_NO_REDIRECTOR when no such remote
 * FSD is loaded.
 */
#define DOS64_SYS_FS_ATTACH 0x0790

#define DOS64_FS_ATTACH 0  ///< DOS64_SYS_FS_ATTACH: attach.
#define DOS64_FS_DETACH 1  ///< DOS64_SYS_FS_ATTACH: detach.

/**
 * (device, ordinal from 1, DOS64_FSAIL_*, dos64_fs_attach_info *): what a drive or a device is, and the FSD that has
 * it, as OS/2's DosQueryFSAttach: by its name, "C:" or "\\DEV\\LPT1", with DOS64_FSAIL_QUERYNAME, or the @p ordinal th
 * device or drive. DOS64_E_NO_MORE_FILES past the last, DOS64_E_INVALID_DRIVE for a drive no FSD has.
 */
#define DOS64_SYS_FS_QUERY_ATTACH 0x0791

#define DOS64_FSAIL_QUERYNAME 1  ///< By the device's or drive's name.
#define DOS64_FSAIL_DEVNUMBER 2  ///< The ordinal th device.
#define DOS64_FSAIL_DRVNUMBER 3  ///< The ordinal th drive.

#define DOS64_FSAT_CHARDEV   1  ///< dos64_fs_attach_info.type: a character device.
#define DOS64_FSAT_PSEUDODEV 2  ///< A device an FSD attached.
#define DOS64_FSAT_LOCALDRV  3  ///< A drive of a volume an FSD mounted.
#define DOS64_FSAT_REMOTEDRV 4  ///< A drive a remote FSD attached.

/**
 * (dos64_fs_ctl_request *): sends a function to a file system driver, routed by an open file, a path or the FSD's
 * name, as OS/2's DosFSCtl: 1 and 2 are OS/2's, 3 to 0x7FFF each FSD's own; DOS64's own, from 0x8000, are the
 * kernel's alone, but for the network's, 0x8100 to 0x81FF (DOS64_FSCTL_FUNC_NET_*), which programs send to a remote
 * FSD by its name, NET LOGON's logon given as NET's calls give it. DOS64_E_INVALID_FUNCTION for the kernel's, or a
 * network function routed otherwise, DOS64_E_NO_REDIRECTOR for one to an FSD that is not remote, DOS64_E_NOT_SUPPORTED
 * when the FSD has no such function.
 */
#define DOS64_SYS_FS_CTL 0x0792

#define DOS64_FSCTL_HANDLE   1  ///< dos64_fs_ctl_request.method: routed by the open file of @c handle.
#define DOS64_FSCTL_PATHNAME 2  ///< Routed by the path @c route.
#define DOS64_FSCTL_FSDNAME  3  ///< Routed by the FSD's name, @c route.

/// dos64_fs_ctl_request.function, by name to a network client's FSD: NET VIEW, a dos64_net_use naming the server in its
/// parameters, as many dos64_net_share as fit in its data, and in data_length the bytes all of them take.
#define DOS64_FSCTL_FUNC_NET_VIEW        0x8100
/// NET PASSWORD: a dos64_net_password in its parameters.
#define DOS64_FSCTL_FUNC_NET_PASSWORD    0x8101
/// NET TIME: the server's name in its parameters, ended; its clock, as Windows' FILETIME, in its data.
#define DOS64_FSCTL_FUNC_NET_SERVER_TIME 0x8102

    // Group 0x08: system.

/** (): DOS64's version, as DOS64_RELEASE makes it; RDX gets the DOS version programs see, 7.10. */
#define DOS64_SYS_VERSION 0x0800

/**
 * (name, const dos64_guid *, buffer, size): reads a UEFI variable; returns its size, and RDX its attributes. A buffer
 * too small gives DOS64_E_BUFFER_TOO_SMALL with the size needed in RDX.
 */
#define DOS64_SYS_UEFI_GET_VARIABLE 0x0810

/** (name, const dos64_guid *, attributes, buffer, size): writes a UEFI variable; a size of 0 deletes it. */
#define DOS64_SYS_UEFI_SET_VARIABLE 0x0811

/**
 * (name buffer, its size, dos64_guid *): the variable after the one named, or the first after an empty name; the
 * name and the GUID are replaced. DOS64_E_NO_MORE_FILES after the last.
 */
#define DOS64_SYS_UEFI_NEXT_VARIABLE 0x0812

/**
 * (dos64_config_info *): what CONFIG.SYS set, in as much of the structure as its size field, set by the caller, says,
 * and never less than the structure's first 404 bytes; the size field written back is the kernel's structure's.
 */
#define DOS64_SYS_CONFIG_INFO 0x0818

/**
 * (char *name, size): the computer's name, CONFIG.SYS's HOSTNAME= or DOS64, with its terminator, in @p size bytes: its
 * length, or DOS64_E_INVALID_PARAMETER when they have no room for it. At most 64 bytes are needed.
 */
#define DOS64_SYS_HOST_NAME 0x081A

/** (path, arguments or NULL): loads a driver into the kernel, as DEVICE= does, or an installable file system, as IFS=
 *  does. DEVLOAD uses it. */
#define DOS64_SYS_LOAD_DRIVER 0x0819

/** (): restarts the computer. */
#define DOS64_SYS_REBOOT 0x0820

/** (): turns the computer off. */
#define DOS64_SYS_POWER_OFF 0x0821

/**
 * (DOS64_POWER_*, or -1 to ask): how the kernel saves power while programs wait, as MS-DOS's POWER did (D205);
 * returns the old setting. With DOS64_POWER_ADV_*, a program that only asks whether a key or the time has come is
 * halted until the next interrupt, the sooner the higher the level.
 */
#define DOS64_SYS_POWER_SETTING 0x0822

/** (dos64_power_status *): the power setting, how idle the processor has been, the AC adapter and the batteries. */
#define DOS64_SYS_POWER_STATUS 0x0823

#define DOS64_POWER_OFF     0  ///< Programs that poll are never halted.
#define DOS64_POWER_STD     1  ///< The same: only programs that wait halt the processor.
#define DOS64_POWER_ADV_MIN 2  ///< A program is halted after 64 polls in a row that found nothing.
#define DOS64_POWER_ADV_REG 3  ///< After 8: the default.
#define DOS64_POWER_ADV_MAX 4  ///< After every one.

/**
 * (const dos64_power_timers *new or NULL, dos64_power_timers *old or NULL): the power timers (D406): when the disks
 * stand by, the monitor is blanked, the computer sleeps and it switches off, after a time without use. @p old gets
 * the settings before the change; @p new, when given, replaces them all. DOS64_E_NOT_SUPPORTED for a sleep time on a
 * computer that cannot sleep, or a time to switch off on one that cannot do it itself.
 */
#define DOS64_SYS_POWER_TIMERS 0x0824

/// UEFI variable attributes.
#define DOS64_UEFI_NON_VOLATILE 0x01
#define DOS64_UEFI_BOOT_SERVICE 0x02
#define DOS64_UEFI_RUNTIME      0x04

#define DOS64_VERSION(major, minor) ((major) << 8 | (minor))

/// DOS64's own version, major.minor.patch, as its packages have it: what DOS64_SYS_VERSION returns.
#define DOS64_RELEASE(major, minor, patch) ((major) << 16 | (minor) << 8 | (patch))

    // Group 0x09: TSR hooks and multiplex services.

#define DOS64_SYS_HOOK           0x0900  ///< (DOS64_HOOK_*, callback, context): returns a hook id.
#define DOS64_SYS_UNHOOK         0x0901  ///< (hook id)
#define DOS64_SYS_SERVICE_ADD    0x0902  ///< (name, callback, context): offers a multiplex service.
#define DOS64_SYS_SERVICE_REMOVE 0x0903  ///< (name)
#define DOS64_SYS_SERVICE_CALL   0x0904  ///< (name, function, argument): calls a multiplex service.

#define DOS64_HOOK_TIMER       1  ///< Every DOS tick, 18.2 times a second.
#define DOS64_HOOK_KEYBOARD    2  ///< Each keystroke, before programs see it; returning 1 swallows it.
#define DOS64_HOOK_IDLE        3  ///< While the system waits for input.
#define DOS64_HOOK_CTRL_C      4  ///< Ctrl-C or Ctrl-Break; returning 1 swallows it.
#define DOS64_HOOK_BEFORE_CALL 5  ///< Before every syscall.
#define DOS64_HOOK_AFTER_CALL  6  ///< After every syscall.
/**
 * A single floppy drive, A: and B:, is to be the other letter: the argument is the new drive and the current one, 0
 * for A:, as new | current << 8, as INT 2Fh AX=4A00h gave DOS programs DH and DL. Returning 1 says the program asked
 * for the diskette itself, as for a full-screen program's own "Insert diskette for drive B:", and it is in: the
 * kernel's line is not shown. The hook may use the console and the keyboard, but not the disks.
 */
#define DOS64_HOOK_FLOPPY      7

    // Group 0x0A: video, what the VGA BIOS (INT 10h) and VESA BIOS gave DOS programs.
    //
    // The real display keeps the resolution chosen at start-up: UEFI cannot change it once the kernel runs. The text
    // modes are cell grids the console draws; the classic graphics modes, CGA, EGA, VGA and VESA ones, are surfaces in
    // memory the kernel scales onto the display. DOS64_VIDEO_NATIVE is the display itself, 32 bits a pixel.

/** (dos64_video_mode *): the current mode. INT 10h AH=0Fh. */
#define DOS64_SYS_VIDEO_GET_MODE 0x0A00

/** (mode, DOS64_VIDEO_KEEP or 0): sets a mode. INT 10h AH=00h, VBE 4F02h. */
#define DOS64_SYS_VIDEO_SET_MODE 0x0A01

/** (mode, dos64_video_mode *): describes a mode. VBE 4F01h. */
#define DOS64_SYS_VIDEO_MODE_INFO 0x0A02

/** (mode, or -1 to start): the next mode there is. VBE 4F00h. */
#define DOS64_SYS_VIDEO_NEXT_MODE 0x0A03

/** (25, 43 or 50): rows of the 80-column text mode. INT 10h AX=1111h to 1114h. */
#define DOS64_SYS_VIDEO_TEXT_ROWS 0x0A04

/** (row, column, page). INT 10h AH=02h. */
#define DOS64_SYS_VIDEO_SET_CURSOR 0x0A05

/** (page): row << 8 | column; RDX the shape. INT 10h AH=03h. */
#define DOS64_SYS_VIDEO_GET_CURSOR 0x0A06

/** (first scan line, last scan line, hidden). INT 10h AH=01h. */
#define DOS64_SYS_VIDEO_CURSOR_SHAPE 0x0A07

/** (page): shows a page of the text mode. INT 10h AH=05h. */
#define DOS64_SYS_VIDEO_SET_PAGE 0x0A08

/** (const dos64_rect *, lines, attribute): positive lines go up, negative down, 0 clears. INT 10h AH=06h, 07h. */
#define DOS64_SYS_VIDEO_SCROLL 0x0A09

/** (row, column, uint16_t cells[], count): characters, in the low bytes, and attributes. INT 10h AH=08h. */
#define DOS64_SYS_VIDEO_READ_CELLS 0x0A0A

/** (row, column, const uint16_t cells[], count). INT 10h AH=09h. */
#define DOS64_SYS_VIDEO_WRITE_CELLS 0x0A0B

/** (character, attribute or -1 to keep it, count): at the cursor, which stays. INT 10h AH=09h, 0Ah. */
#define DOS64_SYS_VIDEO_WRITE_CHAR 0x0A0C

/**
 * (character, colour in graphics modes): writes and moves on; bell, backspace, line feed and carriage return act.
 * INT 10h AH=0Eh.
 */
#define DOS64_SYS_VIDEO_TELETYPE 0x0A0D

/** (row, column, string, length, attribute, DOS64_STRING_*). INT 10h AH=13h. */
#define DOS64_SYS_VIDEO_WRITE_STRING 0x0A0E

/** (x, y, colour, DOS64_PIXEL_XOR or 0). INT 10h AH=0Ch. */
#define DOS64_SYS_VIDEO_SET_PIXEL 0x0A0F

/** (x, y): the colour. INT 10h AH=0Dh. */
#define DOS64_SYS_VIDEO_GET_PIXEL 0x0A10

/** (first, count, const dos64_rgb *): 8 bits a component. INT 10h AX=1010h, 1012h. */
#define DOS64_SYS_VIDEO_SET_DAC 0x0A11

/** (first, count, dos64_rgb *). INT 10h AX=1015h, 1017h. */
#define DOS64_SYS_VIDEO_GET_DAC 0x0A12

/** (const uint8_t registers[17]): the 16 attribute palette registers, then the border. INT 10h AX=1002h. */
#define DOS64_SYS_VIDEO_SET_PALETTE 0x0A13

/** (1 for blinking, 0 for bright backgrounds). INT 10h AX=1003h. */
#define DOS64_SYS_VIDEO_BLINK 0x0A14

/** (height, first, count, const uint8_t *bitmaps): replaces characters of the text mode's font. INT 10h AX=1100h. */
#define DOS64_SYS_VIDEO_LOAD_FONT 0x0A15

/** (height, uint8_t *bitmaps): the 256 characters. INT 10h AX=1130h. */
#define DOS64_SYS_VIDEO_GET_FONT 0x0A16

/**
 * (dos64_video_map *): maps the cells of a text mode, or the pixels of a graphics mode, into the program: segments
 * B800h and A000h, the VBE linear framebuffer.
 */
#define DOS64_SYS_VIDEO_MAP 0x0A17

/** (const dos64_rect * or NULL): shows what changed in mapped memory now rather than at the next tick. */
#define DOS64_SYS_VIDEO_PRESENT 0x0A18

/** (): waits for the display's next frame, at its rate (DOS64_SYS_VIDEO_REFRESH); what polling port 3DAh did. */
#define DOS64_SYS_VIDEO_WAIT_RETRACE 0x0A19

/** (dos64_video_state *, 1 to save or 0 to restore). INT 10h AH=1Ch. */
#define DOS64_SYS_VIDEO_STATE 0x0A1A

/** (uint8_t registers[17]): the 16 attribute palette registers, then the border. INT 10h AX=1009h. */
#define DOS64_SYS_VIDEO_GET_PALETTE 0x0A1B

/**
 * (uint8_t *buffer, size): the EDID of the display, as the firmware's GOP gave it, up to @p size bytes of it; returns
 * its whole size, 0 when the firmware gave none. As VBE's DDC, INT 10h AX=4F15h.
 */
#define DOS64_SYS_VIDEO_EDID 0x0A1C

/**
 * (): the display's refresh rate in millihertz, 59940 for 59.94 Hz, which WAIT_RETRACE and the redrawing of the
 * classic modes follow, the same in every mode; RDX how it is known, DOS64_REFRESH_*.
 */
#define DOS64_SYS_VIDEO_REFRESH 0x0A1D

#define DOS64_REFRESH_ASSUMED  0  ///< 60 Hz, nothing telling otherwise.
#define DOS64_REFRESH_DERIVED  1  ///< From the display's timing for its mode, in its EDID.
#define DOS64_REFRESH_MEASURED 2  ///< From the display's vertical retraces, seen and timed.

    // Group 0x0D from 0x40: audio (D163). A device is a sound card's output, and its input when it has one; a stream is
    // a program's, at any rate from 4000 to 192000 Hz, mono or stereo, 8-bit unsigned or 16-bit signed samples, which
    // the kernel converts and mixes with the other streams into the device's format. A program's streams close when
    // it ends.

/** (index from 0, dos64_audio_device_info *): describes a device; DOS64_E_NO_AUDIO past the last. */
#define DOS64_SYS_AUDIO_DEVICE_INFO 0x0D40
/** (device or -1 for the default one, const dos64_audio_format *): opens a stream, its number. */
#define DOS64_SYS_AUDIO_OPEN        0x0D41
/** (stream, data, bytes): queues samples to play, waiting for room unless the stream does not wait; the bytes taken. */
#define DOS64_SYS_AUDIO_WRITE       0x0D42
/** (stream, buffer, bytes): takes recorded samples, waiting for some unless the stream does not wait; the bytes. */
#define DOS64_SYS_AUDIO_READ        0x0D43
/** (stream, dos64_audio_status *): what waits, what played, and the underruns. */
#define DOS64_SYS_AUDIO_STATUS      0x0D44
/** (stream, DOS64_AUDIO_CLOSE_*): closes a stream, letting what waits play first with DOS64_AUDIO_CLOSE_DRAIN. */
#define DOS64_SYS_AUDIO_CLOSE       0x0D45
/** (stream, DOS64_AUDIO_OPTION_*, value): sets a stream's option. */
#define DOS64_SYS_AUDIO_SET_OPTION  0x0D46
/** (device, DOS64_AUDIO_VOLUME_*): a device's volume, left | right << 8, each 0 to 100. */
#define DOS64_SYS_AUDIO_GET_VOLUME  0x0D47
/** (device, DOS64_AUDIO_VOLUME_*, left | right << 8): sets it. */
#define DOS64_SYS_AUDIO_SET_VOLUME  0x0D48
/** (hz, milliseconds): sounds the PC speaker and the default device that long, without waiting; 0 Hz silences. */
#define DOS64_SYS_AUDIO_BEEP        0x0D49
/** (DOS64_AUDIO_DEFAULT_*): the device a stream opens on with -1, and beeps play on; DOS64_E_NO_AUDIO without one. */
#define DOS64_SYS_AUDIO_GET_DEFAULT 0x0D4A
/** (DOS64_AUDIO_DEFAULT_*, device): makes the device the default; one without input cannot be the input's. */
#define DOS64_SYS_AUDIO_SET_DEFAULT 0x0D4B

#define DOS64_AUDIO_DEFAULT_OUTPUT 0  ///< The device that plays.
#define DOS64_AUDIO_DEFAULT_INPUT  1  ///< The device that records.

/** GET_VOLUME's and SET_VOLUME's device for the system's volume, over every device's (DOS64_AUDIO_VOLUME_MASTER). */
#define DOS64_AUDIO_SYSTEM 0xFF

#define DOS64_AUDIO_INPUT 0x01  ///< dos64_audio_format flags: a stream that records.

#define DOS64_AUDIO_CLOSE_DRAIN 0x01  ///< Waits for what the stream has queued to play.

/// Options of DOS64_SYS_AUDIO_SET_OPTION.
#define DOS64_AUDIO_OPTION_NONBLOCKING 1  ///< 1: WRITE and READ take what fits and never wait.
#define DOS64_AUDIO_OPTION_VOLUME      2  ///< The stream's own volume, left | right << 8, each 0 to 100.

/// A device's volume controls, as its hardware has them: DOS64_AUDIO_DEVICE_INFO's volumes tells which.
#define DOS64_AUDIO_VOLUME_MASTER 0
#define DOS64_AUDIO_VOLUME_PCM    1
#define DOS64_AUDIO_VOLUME_LINE   2
#define DOS64_AUDIO_VOLUME_MIC    3
#define DOS64_AUDIO_VOLUME_CD     4

    // Group 0x0E: serial and parallel ports, as MODE COMn and MODE LPTn set them up.

/** (DOS64_PORT_*, dos64_port_settings *): a port's settings and status. */
#define DOS64_SYS_PORT_GET 0x0E00

/**
 * (DOS64_PORT_*, const dos64_port_settings *): sets a serial port's line, retry, timeout and flow control, or a
 * parallel port's retry and redirection; what is read only is ignored. A serial port must be present.
 */
#define DOS64_SYS_PORT_SET 0x0E01

/**
 * (DOS64_PORT_COMn, milliseconds): sends a break, holding the line at space for 1 to 10000 milliseconds once what was
 * written before it has gone out. DOS64_E_NOT_READY when the port is not there.
 */
#define DOS64_SYS_PORT_BREAK 0x0E40

#define DOS64_PORT_COM1 0x01  ///< COM1 to COM4 are 0x01 to 0x04.
#define DOS64_PORT_LPT1 0x11  ///< LPT1 to LPT3 are 0x11 to 0x13.

#define DOS64_PARITY_NONE  0
#define DOS64_PARITY_ODD   1
#define DOS64_PARITY_EVEN  2
#define DOS64_PARITY_MARK  3
#define DOS64_PARITY_SPACE 4

/// What a write does when the port does not take a byte in time, as MODE's RETRY= had it.
#define DOS64_RETRY_NONE       0  ///< N: fails as not ready.
#define DOS64_RETRY_ERROR      1  ///< E: fails as not ready, and the output status says so.
#define DOS64_RETRY_BUSY       2  ///< B: fails as not ready, and the output status says busy.
#define DOS64_RETRY_CONTINUOUS 3  ///< P: tries again until the port takes it, or Ctrl-C.
#define DOS64_RETRY_READY      4  ///< R: drops the byte and goes on as if it had been sent.

/// Flow control of a serial port: dos64_port_settings.flow.
#define DOS64_FLOW_XON  0x01  ///< XON/XOFF both ways: MODE's XON=ON.
#define DOS64_FLOW_OCTS 0x02  ///< Output waits while CTS is off: OCTS=ON.
#define DOS64_FLOW_ODSR 0x04  ///< Output waits while DSR is off: ODSR=ON.
#define DOS64_FLOW_IDSR 0x08  ///< Input is dropped while DSR is off: IDSR=ON.

/// What a serial port's RTS or DTR line does: dos64_port_settings.rts and dtr.
#define DOS64_SIGNAL_OFF       0
#define DOS64_SIGNAL_ON        1
#define DOS64_SIGNAL_HANDSHAKE 2  ///< On, and off while the port's receive buffer is nearly full: MODE's HS.

/// Errors a serial port counts: dos64_port_settings.errors[].
#define DOS64_PORT_ERROR_OVERRUN 0  ///< The UART received a byte before the last one was read.
#define DOS64_PORT_ERROR_PARITY  1
#define DOS64_PORT_ERROR_FRAMING 2
#define DOS64_PORT_ERROR_BREAK   3  ///< Breaks received.
#define DOS64_PORT_ERROR_LOST    4  ///< Bytes dropped because the receive buffer was full.
#define DOS64_PORT_ERRORS        5

/// Bits of a parallel port's status, active high: what INT 17h AH=02h returned.
#define DOS64_PRINTER_TIME_OUT    0x01
#define DOS64_PRINTER_IO_ERROR    0x08
#define DOS64_PRINTER_SELECTED    0x10
#define DOS64_PRINTER_PAPER_OUT   0x20
#define DOS64_PRINTER_ACKNOWLEDGE 0x40
#define DOS64_PRINTER_NOT_BUSY    0x80

/// Mode numbers: the VGA BIOS ones below 0x100, VESA ones from 0x100, and DOS64's own.
#define DOS64_VIDEO_TEXT_40X25    0x01  ///< 16 colours.
#define DOS64_VIDEO_TEXT_80X25    0x03  ///< 16 colours; 43 or 50 rows with DOS64_SYS_VIDEO_TEXT_ROWS.
#define DOS64_VIDEO_CGA_320X200   0x04  ///< 4 colours.
#define DOS64_VIDEO_CGA_640X200   0x06  ///< 2 colours.
#define DOS64_VIDEO_TEXT_MONO     0x07  ///< 80x25, monochrome attributes.
#define DOS64_VIDEO_EGA_320X200   0x0D  ///< 16 colours.
#define DOS64_VIDEO_EGA_640X200   0x0E  ///< 16 colours.
#define DOS64_VIDEO_EGA_640X350   0x10  ///< 16 colours.
#define DOS64_VIDEO_VGA_640X480X2 0x11
#define DOS64_VIDEO_VGA_640X480   0x12   ///< 16 colours.
#define DOS64_VIDEO_VGA_320X200   0x13   ///< 256 colours.
#define DOS64_VIDEO_VESA_640X480  0x101  ///< 256 colours; the other VESA modes up to 1280x1024 follow the VBE numbers.
#define DOS64_VIDEO_NATIVE        0x200  ///< The display itself, 32 bits a pixel.

#define DOS64_VIDEO_KEEP 0x01  ///< Does not clear the screen, as bit 7 of the BIOS mode number did.

#define DOS64_STRING_MOVE_CURSOR 0x01  ///< The cursor follows the string.
#define DOS64_STRING_ATTRIBUTES  0x02  ///< The string holds character and attribute pairs.

#define DOS64_PIXEL_XOR 0x01

    // Group 0x0B: system information, what MEM shows: memory, and what is loaded in it.
    //
    // Memory is flat: there is no conventional, upper, extended or expanded memory, only the RAM DOS64 manages, of
    // which the firmware keeps a part. The lists are read one item at a time by index, from 0, each call giving
    // DOS64_E_NO_MORE_FILES past the last; they may change between calls.

/** (dos64_memory_info *): how much memory there is, how much is free, and what uses the rest. */
#define DOS64_SYS_MEMORY_INFO 0x0B00

/** (index, dos64_memory_range *): region @p index of the memory map the firmware gave, in address order. */
#define DOS64_SYS_MEMORY_MAP 0x0B01

/** (index, dos64_memory_range *): run @p index of contiguous free memory, in address order; type is 0. */
#define DOS64_SYS_FREE_MEMORY 0x0B02

/**
 * (index, dos64_module_info *): what is loaded: the kernel, the drivers loaded with DEVICE= or DEVLOAD, the devices,
 * the resident programs, and the programs running from the first to the caller, each followed by its DLLs.
 */
#define DOS64_SYS_MODULE_INFO 0x0B03

/** (index, dos64_memory_block *): block @p index of program memory, in address order, with its owner and its use. */
#define DOS64_SYS_MEMORY_BLOCK 0x0B04

/** (dos64_buffer_info *): the disk buffers (BUFFERS=): how many there are, their memory and what they hold. */
#define DOS64_SYS_BUFFER_INFO 0x0B10

/** (index, dos64_buffer_disk *): disk @p index, in the order the kernel found the disks, and its sectors in the
 * buffers. */
#define DOS64_SYS_BUFFER_DISK 0x0B11

/**
 * (dos64_buffer_settings *): changes the disk cache's settings, those not marked to be kept, and gives them all back
 * (D189). DOS64_E_INVALID_PARAMETER for a size out of range, DOS64_E_NO_MEMORY when there is not the memory for it.
 */
#define DOS64_SYS_BUFFER_SET 0x0B12

/** (index, DOS64_CACHE_* or -1 to ask): how the cache keeps the sectors of disk @p index; returns the old mode. */
#define DOS64_SYS_BUFFER_MODE 0x0B13

/** (DOS64_BUFFER_EMPTY or 0): writes what waits to be written, and with DOS64_BUFFER_EMPTY forgets every sector. */
#define DOS64_SYS_BUFFER_COMMIT 0x0B14

#define DOS64_CACHE_NONE  0  ///< The disk's sectors are not cached.
#define DOS64_CACHE_READ  1  ///< Cached, and written to the disk at once: removable disks' default.
#define DOS64_CACHE_WRITE 2  ///< Cached, and written behind: fixed disks' default.

#define DOS64_BUFFER_EMPTY 1  ///< DOS64_SYS_BUFFER_COMMIT: then forget every sector.

#define DOS64_BUFFER_KEEP_DELAY UINT32_MAX  ///< dos64_buffer_settings: the write-behind delay as it is.
#define DOS64_BUFFER_KEEP_FLAG  0xFF        ///< dos64_buffer_settings: the flag as it is.

/// The machine's hardware, as INSTALLHW looks for drivers that fit it (D174). Each lists from index 0 and gives
/// DOS64_E_NO_MORE_FILES past the last.

/** (index, dos64_pci_function *): PCI function @p index, in the order the kernel found them. */
#define DOS64_SYS_PCI_FUNCTION 0x0B30
/** (index, dos64_usb_device_info *): USB device @p index of those attached now, hubs included. */
#define DOS64_SYS_USB_DEVICE   0x0B31
/** (index, dos64_acpi_device_info *): device @p index of ACPI's namespace that has a _HID, in namespace order. */
#define DOS64_SYS_ACPI_DEVICE  0x0B32
/**
 * (dos64_smbios_info *, buffer or NULL, size): the SMBIOS version and entry point, SMBIOS 3's when there is one, and
 * the structure table into the buffer, as much as fits; returns the table's bytes. DOS64_E_NO_MORE_FILES without
 * SMBIOS.
 */
#define DOS64_SYS_SMBIOS       0x0B33
/**
 * (index, dos64_acpi_table_info *, buffer or NULL, size): ACPI table @p index, the root table (XSDT or RSDT) first,
 * then those it lists, then the DSDT and the FACS: what it is, and its bytes into the buffer, as many as fit; returns
 * its length. DOS64_E_NO_MORE_FILES past the last.
 */
#define DOS64_SYS_ACPI_TABLE   0x0B34
/**
 * (index, dos64_pci_config *): PCI function @p index's configuration space, and its BARs as the kernel sized them when
 * it scanned the buses (D202); the extended space past 256 bytes only through ECAM.
 */
#define DOS64_SYS_PCI_CONFIG   0x0B35

/**
 * (const dos64_vdm_memory *, const dos64_vdm_block *, count): what DOS programs get in the VDM, as the VDM found it
 * when MEM started it to measure (D110); the VDM calls it. Kept until the next call; DOS64_E_INVALID_DATA for a
 * structure of another size or more blocks than DOS64_VDM_BLOCKS_MAX.
 */
#define DOS64_SYS_SET_VDM_MEMORY 0x0B20

/** (dos64_vdm_memory *): what the VDM last measured. DOS64_E_NOT_READY when it never did. */
#define DOS64_SYS_VDM_MEMORY_INFO 0x0B21

/** (index, dos64_vdm_block *): block @p index the VDM last measured: conventional memory's, then upper memory's. */
#define DOS64_SYS_VDM_MEMORY_BLOCK 0x0B22

/// Flags of dos64_vdm_memory: what DOS programs have in the VDM.
#define DOS64_VDM_XMS       0x01  ///< An XMS driver.
#define DOS64_VDM_HMA       0x02  ///< The High Memory Area, through it.
#define DOS64_VDM_UMB       0x04  ///< Upper memory blocks.
#define DOS64_VDM_EMS       0x08  ///< An expanded memory manager.
#define DOS64_VDM_VCPI      0x10  ///< VCPI, which only programs run with the DPMI host off can use.
#define DOS64_VDM_DPMI_HOST 0x20  ///< DOS64's native DPMI host.

#define DOS64_VDM_BLOCKS_MAX 256

/// Kinds of dos64_vdm_block.
#define DOS64_VDM_BLOCK_FREE        0
#define DOS64_VDM_BLOCK_SYSTEM      1  ///< DOS's own.
#define DOS64_VDM_BLOCK_RESERVED    2  ///< Not memory: upper memory's holes, such as the video memory.
#define DOS64_VDM_BLOCK_PROGRAM     3
#define DOS64_VDM_BLOCK_ENVIRONMENT 4
#define DOS64_VDM_BLOCK_DATA        5  ///< What a program allocated.

/// Regions of DOS64_SYS_MEMORY_MAP, as the loader names the firmware's memory types.
#define DOS64_REGION_USABLE           1   ///< RAM, free or in use.
#define DOS64_REGION_RECLAIMABLE      2   ///< Firmware and loader memory, given back to DOS64 once it started.
#define DOS64_REGION_RUNTIME_CODE     3   ///< UEFI runtime services, which stay.
#define DOS64_REGION_RUNTIME_DATA     4   ///< UEFI runtime services, which stay.
#define DOS64_REGION_ACPI_RECLAIMABLE 5   ///< ACPI tables.
#define DOS64_REGION_ACPI_NVS         6   ///< ACPI's own storage, never usable.
#define DOS64_REGION_MMIO             7   ///< Device memory.
#define DOS64_REGION_RESERVED         8   ///< Kept by the firmware.
#define DOS64_REGION_UNUSABLE         9   ///< RAM with errors.
#define DOS64_REGION_PERSISTENT       10  ///< Non-volatile memory.
#define DOS64_REGION_KERNEL           11  ///< The kernel image.
#define DOS64_REGION_KERNEL_STACK     12  ///< The stack the kernel started on.
#define DOS64_REGION_BOOT_INFO        13  ///< What the loader gave the kernel, the memory map included.
#define DOS64_REGION_PAGE_TABLES      14  ///< The page tables the loader built.

/// Kinds of DOS64_SYS_MODULE_INFO.
#define DOS64_MODULE_KERNEL   1  ///< DOS64.SYS.
#define DOS64_MODULE_DRIVER   2  ///< A driver loaded with DEVICE= or DEVLOAD.
#define DOS64_MODULE_DEVICE   3  ///< A device of DOS64.SYS or of the driver that added it; it has no bytes.
#define DOS64_MODULE_RESIDENT 4  ///< A program that stayed resident (a TSR).
#define DOS64_MODULE_PROGRAM  5  ///< A running program: the shell, the programs it started, the caller last.
#define DOS64_MODULE_DLL      6  ///< A DLL of the program before it; its bytes are part of that program's.

#define DOS64_MODULE_BLOCK_DEVICE 0x01  ///< A DOS64_MODULE_DEVICE that is a disk rather than a character device.
#define DOS64_MODULE_CALLER       0x02  ///< The program asking.

/// Uses of DOS64_SYS_MEMORY_BLOCK.
#define DOS64_BLOCK_SYSTEM      0  ///< The kernel's, in program memory: callback trampolines, thread blocks.
#define DOS64_BLOCK_PROGRAM     1  ///< The program image.
#define DOS64_BLOCK_ENVIRONMENT 2  ///< The PIB, the command line and the environment.
#define DOS64_BLOCK_STACK       3
#define DOS64_BLOCK_DLL         4
#define DOS64_BLOCK_DATA        5  ///< What the program allocated.
#define DOS64_BLOCK_MAPPED      6  ///< Memory of the kernel shown to the program, such as a video surface.

    // Group 0x0C, functions 0x00 to 0x3F: the mouse, with INT 33h's semantics (D066).
    //
    // Each function's low byte is the INT 33h function it does, so the VDM maps INT 33h straight onto them. Positions
    // are in virtual screen coordinates as on Microsoft's driver: the pixels of a graphics mode (640 across for modes
    // 320 pixels wide), and eight a character cell in text modes (sixteen across in 40-column ones), rounded down to a
    // cell. The wheel follows CuteMouse's extension to INT 33h: positive steps are towards the user. The cursor is
    // drawn by the console over what the screen shows, without changing it, in text modes and in the classic graphics
    // modes; programs drawing on the display itself (DOS64_VIDEO_NATIVE) draw their own. The rest of group 0x0C, from
    // 0x40, is the network's.

/** (): resets the mouse as INT 33h AX=0000h: returns its buttons, or 0 when there is no mouse. */
#define DOS64_SYS_MOUSE_RESET 0x0C00

/** (): shows the cursor, once it has been shown as many times as it was hidden. INT 33h AX=0001h. */
#define DOS64_SYS_MOUSE_SHOW 0x0C01

/** (): hides the cursor. INT 33h AX=0002h. */
#define DOS64_SYS_MOUSE_HIDE 0x0C02

/** (dos64_mouse_status *): the position and buttons, and the wheel's steps since they were last asked for. */
#define DOS64_SYS_MOUSE_STATUS 0x0C03

/** (x, y): moves the pointer, inside the range. INT 33h AX=0004h. */
#define DOS64_SYS_MOUSE_SET_POSITION 0x0C04

/**
 * (button, dos64_mouse_count *): a button's presses since they were last asked for, and where the last one was; button
 * 0 is the left one, 1 the right one, 2 the middle one, 3 and 4 a five-button mouse's others. Button -1 gives the
 * wheel's steps, as CuteMouse's INT 33h AX=0005h BX=FFFFh did. INT 33h AX=0005h.
 */
#define DOS64_SYS_MOUSE_PRESSES 0x0C05

/** (button, dos64_mouse_count *): the same for releases. INT 33h AX=0006h. */
#define DOS64_SYS_MOUSE_RELEASES 0x0C06

/** (minimum, maximum): the range across. INT 33h AX=0007h. */
#define DOS64_SYS_MOUSE_RANGE_X 0x0C07

/** (minimum, maximum): the range down. INT 33h AX=0008h. */
#define DOS64_SYS_MOUSE_RANGE_Y 0x0C08

/**
 * (hot spot x, hot spot y, const uint16_t masks[32]): the graphics cursor: 16 rows of the screen mask, ANDed with what
 * is under it, then 16 of the cursor mask, XORed; bit 15 is the leftmost pixel. INT 33h AX=0009h.
 */
#define DOS64_SYS_MOUSE_GRAPHICS_CURSOR 0x0C09

/**
 * (DOS64_MOUSE_SOFTWARE, screen mask, cursor mask) or (DOS64_MOUSE_HARDWARE, first scan line, last scan line): the text
 * cursor. The software one is the cell under the pointer, its character and attribute word ANDed with the screen mask
 * and XORed with the cursor mask. INT 33h AX=000Ah.
 */
#define DOS64_SYS_MOUSE_TEXT_CURSOR 0x0C0A

/** (int32_t mickeys[2]): the mickeys moved across and down since they were last asked for. INT 33h AX=000Bh. */
#define DOS64_SYS_MOUSE_MICKEYS 0x0C0B

/**
 * (DOS64_MOUSE_* conditions, handler or NULL, context): a function the kernel calls when one of the conditions happens,
 * as INT 33h AX=000Ch's. It runs in ring 3 at the next safe point, as hooks do (DOS64_SYS_HOOK), once for what
 * happened since its last call, and is removed when its program ends:
 * uint64_t handler(void *context, uint64_t event, uint64_t position, uint64_t mickeys), with the DOS64_MOUSE_EVENT_*
 * macros to read the arguments.
 */
#define DOS64_SYS_MOUSE_HANDLER 0x0C0C

/** (mickeys across, mickeys down): the mickeys for 8 pixels, 8 and 16 at first. INT 33h AX=000Fh. */
#define DOS64_SYS_MOUSE_RATIO 0x0C0F

/** (left, top, right, bottom): an area the cursor is hidden in, until it is shown again. INT 33h AX=0010h. */
#define DOS64_SYS_MOUSE_EXCLUDE 0x0C10

/** (mickeys a second): the speed above which movement counts twice, 64 at first. INT 33h AX=0013h. */
#define DOS64_SYS_MOUSE_DOUBLE_SPEED 0x0C13

/** (): the bytes DOS64_SYS_MOUSE_SAVE needs. INT 33h AX=0015h. */
#define DOS64_SYS_MOUSE_STATE_SIZE 0x0C15

/** (buffer): saves the state programs set and the counts, for a program that runs another. INT 33h AX=0016h. */
#define DOS64_SYS_MOUSE_SAVE 0x0C16

/** (const buffer): puts back what DOS64_SYS_MOUSE_SAVE saved. INT 33h AX=0017h. */
#define DOS64_SYS_MOUSE_RESTORE 0x0C17

/**
 * (mask, handler or NULL, context): one of up to three alternate handlers, called in place of DOS64_SYS_MOUSE_HANDLER's
 * when Shift, Ctrl and Alt are held as the mask says, as INT 33h AX=0018h's. The mask has the conditions it is called
 * for, DOS64_MOUSE_MOVED and the left and right buttons', and at least one of DOS64_MOUSE_ALT_SHIFT, _CTRL and _ALT;
 * the handler is called as DOS64_SYS_MOUSE_HANDLER's, its event's conditions with the keys held. NULL removes the one
 * of the same keys. DOS64_E_INVALID_PARAMETER without a key, DOS64_E_NO_MEMORY with three of other keys (D272).
 */
#define DOS64_SYS_MOUSE_ALT_HANDLER 0x0C18

/**
 * (mask, dos64_mouse_alternate *): the alternate handler of the mask's keys, as INT 33h AX=0019h finds it: returns 1,
 * or 0 when there is none.
 */
#define DOS64_SYS_MOUSE_GET_ALT_HANDLER 0x0C19

/** (across, down, double speed threshold): the sensitivity, 1 to 100 each, 50 normal. INT 33h AX=001Ah. */
#define DOS64_SYS_MOUSE_SET_SENSITIVITY 0x0C1A

/** (dos64_mouse_sensitivity *): INT 33h AX=001Bh. */
#define DOS64_SYS_MOUSE_GET_SENSITIVITY 0x0C1B

/**
 * (rate: 0 none, 1 30, 2 50, 3 100, 4 200 reports a second): how often a PS/2 mouse reports, as INT 33h AX=001Ch set
 * an InPort mouse's; PS/2 takes the nearest it has, 40, 60, 100 or 200, and 0 stops its reports until another rate.
 * USB mice report as they do. DOS64_E_INVALID_PARAMETER past 4 (D272).
 */
#define DOS64_SYS_MOUSE_RATE 0x0C1C

/** (): stops following the mouse and hides the cursor. INT 33h AX=001Fh. */
#define DOS64_SYS_MOUSE_DISABLE 0x0C1F

/** (): follows the mouse again. INT 33h AX=0020h. */
#define DOS64_SYS_MOUSE_ENABLE 0x0C20

/** (): resets the state as DOS64_SYS_MOUSE_RESET does, without the hardware. INT 33h AX=0021h. */
#define DOS64_SYS_MOUSE_SOFT_RESET 0x0C21

/** (dos64_mouse_info *): what the mouse is, and the virtual screen. INT 33h AX=0024h, AX=0026h and CuteMouse's 0011h.
 */
#define DOS64_SYS_MOUSE_INFO 0x0C24

/** (dos64_mouse_cursor *): the cursor's visibility counter and hot spot. INT 33h AX=002Ah. */
#define DOS64_SYS_MOUSE_CURSOR 0x0C2A

/**
 * (const dos64_mouse_profiles * or NULL, active profile, 1 to 4): loads the four acceleration profiles, or DOS64's with
 * NULL, and chooses one, as INT 33h AX=002Bh. The pointer goes faster as the mouse does, by the factor of the last
 * speed the movement reached in the profile in use, after the sensitivity and the double speed threshold (D272).
 */
#define DOS64_SYS_MOUSE_SET_PROFILES 0x0C2B

/** (dos64_mouse_profiles *): the four acceleration profiles; returns the one in use. INT 33h AX=002Ch. */
#define DOS64_SYS_MOUSE_GET_PROFILES 0x0C2C

/** (profile, 1 to 4, or 0 to ask): chooses the acceleration profile; returns the one in use. INT 33h AX=002Dh. */
#define DOS64_SYS_MOUSE_PROFILE 0x0C2D

/** (dos64_mouse_ranges *): where the pointer may go, and the virtual screen's most. INT 33h AX=0026h and 0031h. */
#define DOS64_SYS_MOUSE_RANGES 0x0C31

    // Group 0x0C, from 0x40: the network (D129). Addresses are IPv4's, as 32-bit numbers in host order: 10.0.2.15 is
    // 0x0A00020F.

/** (index from 0, dos64_net_interface *): describes a network interface; DOS64_E_NO_MORE_FILES past the last. */
#define DOS64_SYS_NET_INTERFACE 0x0C40

/**
 * (dos64_net_echo *): sends an ICMP echo request and waits for its reply, an error about it, or the timeout, as PING
 * does. Its result says which; it fails only for bad arguments.
 */
#define DOS64_SYS_NET_ECHO 0x0C41

/**
 * (name, uint32_t *addresses, count): the IPv4 addresses of a host name, from DNS, or of a dotted address: how many
 * were written, at most @p count. DOS64_E_FILE_NOT_FOUND when the name does not exist or has no IPv4 address,
 * DOS64_E_NOT_READY when no DNS server is known or none answered.
 */
#define DOS64_SYS_NET_RESOLVE 0x0C42

/**
 * Sockets (D130): a program's, closed when it ends. TCP's are streams and UDP's datagrams. Calls wait unless
 * DOS64_SOCKET_NONBLOCKING is set (DOS64_E_WOULD_BLOCK), at most the socket's DOS64_SOCKET_TIMEOUT (DOS64_E_TIMED_OUT),
 * and Ctrl-C stops them (DOS64_E_INTERRUPTED). Ports are in host order.
 */

/** (DOS64_SOCKET_STREAM or DOS64_SOCKET_DATAGRAM): a new socket. */
#define DOS64_SYS_NET_SOCKET       0x0C50
/** (socket, address, port): connects a stream to a server; a datagram socket's default destination. */
#define DOS64_SYS_NET_CONNECT      0x0C51
/** (socket, port): the local port, 0 for one the system chooses. DOS64_E_ADDRESS_IN_USE when it is taken. */
#define DOS64_SYS_NET_BIND         0x0C52
/** (socket, backlog): a bound stream socket waits for connections. */
#define DOS64_SYS_NET_LISTEN       0x0C53
/** (socket, dos64_net_peer * or NULL): the next connection to a listening socket, as a new socket. */
#define DOS64_SYS_NET_ACCEPT       0x0C54
/** (socket, buffer, length): sends on a connected socket; a stream waits until all is queued. Returns the bytes. */
#define DOS64_SYS_NET_SEND         0x0C55
/** (socket, buffer, length): what came; 0 at the end of a stream. A datagram is cut to the buffer. */
#define DOS64_SYS_NET_RECEIVE      0x0C56
/** (socket, buffer, length, address, port): sends a datagram. */
#define DOS64_SYS_NET_SEND_TO      0x0C57
/** (socket, buffer, length, dos64_net_peer * or NULL): a datagram, and who sent it. */
#define DOS64_SYS_NET_RECEIVE_FROM 0x0C58
/** (socket): a stream sends no more: the peer reads its end. */
#define DOS64_SYS_NET_SHUTDOWN     0x0C59
/** (socket): closes it; a stream's queued data still goes, then the connection ends. */
#define DOS64_SYS_NET_CLOSE        0x0C5A
/** (socket, DOS64_SOCKET_*, value): sets an option. */
#define DOS64_SYS_NET_SET_OPTION   0x0C5B
/** (dos64_net_poll *, count, milliseconds or 0xFFFFFFFF): waits until a socket is ready. Returns how many are. */
#define DOS64_SYS_NET_POLL         0x0C5C
/** (socket, dos64_net_socket_info *): describes a socket. */
#define DOS64_SYS_NET_SOCKET_INFO  0x0C5D
/**
 * (socket, buffer, length): what came on a stream, as DOS64_SYS_NET_RECEIVE gives it, waiting for it the same way, but
 * left to be received again: a program that reads a header up to its end looks first, then takes what it needs.
 */
#define DOS64_SYS_NET_PEEK         0x0C5E

#define DOS64_SOCKET_STREAM   1  ///< TCP.
#define DOS64_SOCKET_DATAGRAM 2  ///< UDP.

/** Sockets the system has at once, and TCP connections: the most DOS64_SYS_NET_POLL takes. */
#define DOS64_SOCKET_MAX 2048

/// Options of DOS64_SYS_NET_SET_OPTION.
#define DOS64_SOCKET_NONBLOCKING 1  ///< 1: calls never wait.
#define DOS64_SOCKET_TIMEOUT     2  ///< Milliseconds a call waits at most, 0 for as long as it takes (the default).
#define DOS64_SOCKET_BROADCAST   3  ///< 1: a datagram socket may send to broadcast addresses.
/**
 * An address of 224.0.0.0/4: a datagram socket joins the multicast group, on every card, and receives what is sent to it
 * on the port it is bound to, until it leaves or is closed. DOS64_SOCKET_MEMBERSHIPS at most per socket;
 * DOS64_E_ADDRESS_IN_USE when it is in it already.
 */
#define DOS64_SOCKET_JOIN_GROUP     4
#define DOS64_SOCKET_LEAVE_GROUP    5  ///< The address of a group the socket joined: it leaves it.
#define DOS64_SOCKET_MULTICAST_TTL  6  ///< What the socket sends to groups crosses routers while it is above 1 (1).
#define DOS64_SOCKET_MULTICAST_LOOP 7  ///< 1, the default: this computer's members receive what the socket sends.
#define DOS64_SOCKET_MEMBERSHIPS    8

/// Events of dos64_net_poll.
#define DOS64_POLL_READ   0x01  ///< Data, a connection to accept, or the end of the stream.
#define DOS64_POLL_WRITE  0x02  ///< Room to send.
#define DOS64_POLL_ERROR  0x04  ///< The connection failed: always reported.
#define DOS64_POLL_HANGUP 0x08  ///< The peer sent no more: always reported.

/**
 * Packet channels (D132): raw Ethernet frames on a card, under an address of their own, for the VDM's packet driver
 * and emulated cards. A channel receives the frames for its address, and every broadcast and multicast; a program's,
 * closed when it ends.
 */

/** (interface index, dos64_net_packet_info *): opens a channel: its number. */
#define DOS64_SYS_NET_PACKET_OPEN    0x0C60
/** (channel): closes it. */
#define DOS64_SYS_NET_PACKET_CLOSE   0x0C61
/**
 * (channel, frame, length): sends a frame, from its destination address to the end of the payload, whose source
 * address is the channel's. DOS64_E_NOT_READY when the card has no room, DOS64_E_INVALID_PARAMETER when the length is
 * out of 14 to the MTU and the header.
 */
#define DOS64_SYS_NET_PACKET_SEND    0x0C62
/**
 * (channel, buffer, size): takes the oldest frame received, without waiting: its length, or 0 when none waits. A frame
 * longer than @p size is cut.
 */
#define DOS64_SYS_NET_PACKET_RECEIVE 0x0C63

/**
 * (dos64_net_use *): connects a server's share, named "\\\\server\\share", and gives it a drive letter, as NET USE
 * does: the drive, 1 for A:. With dos64_net_use.printer, a printer share instead, which LPTn's output then goes to, as
 * INT 21h AX=5F03h's printers did (D266): returns the printer, 1 for LPT1. DOS64_E_BAD_NETWORK_PATH when the server
 * cannot be reached, DOS64_E_NETWORK_ACCESS_DENIED when it refuses the user, DOS64_E_BAD_NETWORK_NAME when it has no
 * such share, or it is not a printer's when one is asked for, DOS64_E_ALREADY_ASSIGNED when the letter or the printer
 * is in use (D131).
 */
#define DOS64_SYS_NET_USE 0x0C44

/**
 * (drive, 1 for A:; force; printer, 1 for LPT1, with drive 0): disconnects a network drive, or a network printer, whose
 * job is printed. DOS64_E_SHARING_VIOLATION while files are open on the drive, unless @p force.
 */
#define DOS64_SYS_NET_UNUSE 0x0C45

/**
 * (index from 0, dos64_net_use_info *): describes a network drive, or after them a network printer;
 * DOS64_E_NO_MORE_FILES past the last.
 */
#define DOS64_SYS_NET_USE_INFO 0x0C46

/** (dos64_net_use *, whose user, password and domain are taken): logs on, for the NET USE calls without a user. */
#define DOS64_SYS_NET_LOGON 0x0C47

/**
 * (force): logs off: forgets the logon and disconnects every network drive. DOS64_E_SHARING_VIOLATION while files
 * are open on one, unless @p force.
 */
#define DOS64_SYS_NET_LOGOFF 0x0C48

/** (dos64_net_use *): the user and domain logged on, with the password left empty; the user is empty without one. */
#define DOS64_SYS_NET_WHO 0x0C49

/**
 * (server name, uint64_t *): the server's clock, as Windows' FILETIME, from SMB2's negotiation, as NET TIME shows it.
 * DOS64_E_BAD_NETWORK_PATH when it cannot be reached.
 */
#define DOS64_SYS_NET_SERVER_TIME 0x0C4A

/**
 * (dos64_net_use *, whose unc is "\\\\server" and whose user, password and domain log on, or NET LOGON's when the
 * user is empty; dos64_net_share *, count): lists the server's shares, as NET VIEW does, through its SRVSVC service:
 * how many it has, of which the first @p count are written. Errors as DOS64_SYS_NET_USE's.
 */
#define DOS64_SYS_NET_VIEW 0x0C4B

/**
 * (dos64_net_password *): changes a user's password on a server, as NET PASSWORD does, through its SAMR service; the
 * user is NET LOGON's when empty, and the logon then takes the new password. DOS64_E_NETWORK_ACCESS_DENIED when the
 * old password is wrong or the new one breaks the server's rules.
 */
#define DOS64_SYS_NET_PASSWORD 0x0C4C

/**
 * (printer, 1 for LPT1, or 0 for all; DOS64_PRINTER_*; value; length): a network printer's print jobs, as INT 21h
 * AX=5D07h to 5D09h and AX=5E02h to 5E05h set them (D266). What LPTn prints goes into a job on the server's printer
 * share, which prints when the handle that printed is closed, when the program that printed ends while jobs are
 * separate, or when it is flushed. The kernel's own, without a redirector. DOS64_E_INVALID_DRIVE for a printer that is
 * not a network printer.
 */
#define DOS64_SYS_NET_PRINTER 0x0C4D

#define DOS64_PRINTER_GET_JOBS  0  ///< (0): DOS64_PRINTER_COMBINED or DOS64_PRINTER_SEPARATE, for every printer.
#define DOS64_PRINTER_SET_JOBS  1  ///< (0, mode): sets it; DOS64_PRINTER_SEPARATE prints the jobs begun now.
#define DOS64_PRINTER_FLUSH     2  ///< (printer, or 0 for all): prints the job begun, if any.
#define DOS64_PRINTER_GET_SETUP 3  ///< (printer, buffer, size): copies the setup string; returns its length.
#define DOS64_PRINTER_SET_SETUP 4  ///< (printer, string, length): sent at the start of each job, 64 bytes at most.
#define DOS64_PRINTER_GET_MODE  5  ///< (printer): DOS64_PRINTER_TEXT or DOS64_PRINTER_BINARY.
#define DOS64_PRINTER_SET_MODE  6  ///< (printer, mode)

#define DOS64_PRINTER_COMBINED  0  ///< Programs' output goes into one job until it is flushed.
#define DOS64_PRINTER_SEPARATE  1  ///< Each program's output is a job of its own: the default.
#define DOS64_PRINTER_TEXT      0  ///< Tabs become blanks, to the next column of eight: the default.
#define DOS64_PRINTER_BINARY    1  ///< Bytes go as they are.
#define DOS64_PRINTER_SETUP_MAX 64

/**
 * (index from 0, DOS64_DHCP_*): gives the interface's lease back, or gets a new one, waiting up to 10 seconds for it.
 * DOS64_E_INVALID_FUNCTION when the interface's address is not DHCP's, DOS64_E_TIMED_OUT when no server answered.
 */
#define DOS64_SYS_NET_DHCP 0x0C43

#define DOS64_DHCP_RELEASE 1
#define DOS64_DHCP_RENEW   2

/**
 * The most data DOS64_SYS_NET_ECHO sends, what an IPv4 datagram holds after the ICMP header: a request larger than the
 * interface's MTU goes in fragments.
 */
#define DOS64_NET_ECHO_MAX 65507

/// The results of DOS64_SYS_NET_ECHO.
#define DOS64_ECHO_REPLY         0
#define DOS64_ECHO_TIMEOUT       1
#define DOS64_ECHO_UNREACHABLE   2  ///< With ICMP's code: 0 network, 1 host, 3 port, and so on.
#define DOS64_ECHO_TIME_EXCEEDED 3  ///< The TTL ran out on the way.
#define DOS64_ECHO_NO_ROUTE      4  ///< No interface is configured to reach the address.

/**
 * Wi-Fi, from 0x70 (D289, D290): the wireless cards, which the kernel's 802.11 layer drives for their drivers. A Wi-Fi
 * interface is numbered apart from the network interfaces; it becomes one of them once it joins a network.
 */

/** (index from 0, dos64_wifi_interface *): describes a Wi-Fi interface; DOS64_E_NO_MORE_FILES past the last. */
#define DOS64_SYS_WIFI_INTERFACE 0x0C70

/**
 * (index from 0): starts a scan of every channel the card has, and returns at once: the networks heard are kept, and
 * DOS64_SYS_WIFI_NETWORKS lists them, during the scan and after it. A scan that is going on goes on. A scan takes about
 * two seconds on 2.4 GHz's 13 channels. DOS64_E_NO_MORE_FILES for no such interface.
 */
#define DOS64_SYS_WIFI_SCAN 0x0C71

/** (index from 0): 1 while the interface scans, 0 when it does not. DOS64_E_NO_MORE_FILES for no such interface. */
#define DOS64_SYS_WIFI_SCANNING 0x0C72

/**
 * (index from 0, dos64_wifi_network *, count): the networks the interface heard in the last minute, the strongest
 * first: how many there are, DOS64_WIFI_NETWORKS_MAX at most, of which the first @p count are written.
 * DOS64_E_NO_MORE_FILES for no such interface.
 */
#define DOS64_SYS_WIFI_NETWORKS 0x0C73

/**
 * The most networks an interface keeps, and DOS64_SYS_WIFI_NETWORKS lists (D314): where more are heard, the strongest.
 */
#define DOS64_WIFI_NETWORKS_MAX 256

/**
 * (index from 0, const dos64_wifi_join_request *): joins a network, and returns at once (D291, D295). A network not
 * heard in the last minute is scanned for first; the strongest access point of the name is joined, with WPA3's SAE when
 * it takes it. DOS64_SYS_WIFI_STATE follows the join: once connected, the interface is a network interface, which DHCP
 * configures as NET.CFG says. A network joined before is left first. DOS64_E_INVALID_PARAMETER for a name of no or
 * more than 32 bytes, or a passphrase of more than 64 characters; DOS64_E_NO_MORE_FILES for no such interface. While
 * the interface joins or has joined a network, DOS64_SYS_WIFI_SCAN gives DOS64_E_NOT_READY: it would leave its channel.
 * A join, as a leave, stops the 802.11 layer joining NET.CFG's networks by itself until the card is added again (D296).
 */
#define DOS64_SYS_WIFI_JOIN 0x0C74

/**
 * (index from 0): leaves the network joined, or stops joining one: the interface is no network interface any more, and
 * does not join NET.CFG's networks by itself until the card is added again (D296).
 */
#define DOS64_SYS_WIFI_LEAVE 0x0C75

/** (index from 0, dos64_wifi_state *): the state of the interface's connection, and the network joined. */
#define DOS64_SYS_WIFI_STATE 0x0C76

/// The states of a connection, in dos64_wifi_state's state.
#define DOS64_WIFI_STATE_DISCONNECTED   0  ///< No network joined, nor being joined.
#define DOS64_WIFI_STATE_SEARCHING      1  ///< Scanning for the network, not heard lately.
#define DOS64_WIFI_STATE_AUTHENTICATING 2  ///< 802.11's authentication with the access point: SAE's, for WPA3.
#define DOS64_WIFI_STATE_ASSOCIATING    3  ///< Association with it.
#define DOS64_WIFI_STATE_HANDSHAKE      4  ///< WPA's 4-way handshake, which agrees the keys.
#define DOS64_WIFI_STATE_CONNECTED      5  ///< Joined: the interface sends and receives.
#define DOS64_WIFI_STATE_FAILED         6  ///< The join failed, or the connection was lost: dos64_wifi_state's failure.

/// Why a join failed or a connection ended, in dos64_wifi_state's failure.
#define DOS64_WIFI_FAIL_NONE        0
#define DOS64_WIFI_FAIL_NOT_FOUND   1  ///< No access point of the name answered a scan.
#define DOS64_WIFI_FAIL_UNSUPPORTED 2  ///< Its security is not one DOS64 does yet: WEP, WPA, TKIP, 802.1X.
#define DOS64_WIFI_FAIL_PASSPHRASE  3  ///< A network with security joined without a passphrase, or an open one with.
#define DOS64_WIFI_FAIL_NO_ANSWER   4  ///< The access point did not answer the authentication or association.
#define DOS64_WIFI_FAIL_REFUSED     5  ///< It refused the authentication or association: status has its code.
#define DOS64_WIFI_FAIL_WRONG_PASSPHRASE 6   ///< The handshake, or SAE's confirm, was not taken: a wrong passphrase.
#define DOS64_WIFI_FAIL_HANDSHAKE        7   ///< The handshake failed otherwise, as when it did not start.
#define DOS64_WIFI_FAIL_DEAUTHENTICATED  8   ///< The access point ended the connection: reason has its code.
#define DOS64_WIFI_FAIL_DISASSOCIATED    9   ///< The access point ended the association: reason has its code.
#define DOS64_WIFI_FAIL_LOST             10  ///< Nothing was heard of the access point for 20 beacon intervals.
#define DOS64_WIFI_FAIL_DEVICE           11  ///< The card could not be tuned, or send.

/// The security of a network, in dos64_wifi_network's security: 0 for an open network.
#define DOS64_WIFI_SECURITY_WEP        0x0001  ///< WEP: its beacons ask for privacy, and have no WPA or RSN element.
#define DOS64_WIFI_SECURITY_WPA        0x0002  ///< WPA's own element, the first WPA's.
#define DOS64_WIFI_SECURITY_RSN        0x0004  ///< The RSN element: WPA2 or WPA3.
#define DOS64_WIFI_SECURITY_PSK        0x0008  ///< A passphrase: WPA-Personal, or WPA2-Personal with RSN.
#define DOS64_WIFI_SECURITY_SAE        0x0010  ///< SAE: WPA3-Personal.
#define DOS64_WIFI_SECURITY_ENTERPRISE 0x0020  ///< 802.1X: WPA-Enterprise, or WPA2 and WPA3-Enterprise with RSN.

#define DOS64_WIFI_NO_SIGNAL (-128)  ///< A signal the card did not tell, in dBm.
#define DOS64_WIFI_NO_MCS    0xFF    ///< A rate of 802.11a, b or g, which has no MCS of 802.11n's.

/// Buttons, in dos64_mouse_status's buttons and handlers' events.
#define DOS64_MOUSE_LEFT    0x01
#define DOS64_MOUSE_RIGHT   0x02
#define DOS64_MOUSE_MIDDLE  0x04
#define DOS64_MOUSE_BUTTON4 0x08
#define DOS64_MOUSE_BUTTON5 0x10

/// Conditions of DOS64_SYS_MOUSE_HANDLER: INT 33h AX=000Ch's, and CuteMouse's wheel.
#define DOS64_MOUSE_MOVED       0x01
#define DOS64_MOUSE_LEFT_DOWN   0x02
#define DOS64_MOUSE_LEFT_UP     0x04
#define DOS64_MOUSE_RIGHT_DOWN  0x08
#define DOS64_MOUSE_RIGHT_UP    0x10
#define DOS64_MOUSE_MIDDLE_DOWN 0x20
#define DOS64_MOUSE_MIDDLE_UP   0x40
#define DOS64_MOUSE_WHEEL       0x80

/// A handler's arguments: event holds the conditions, the buttons down and the wheel's steps, position the pointer,
/// and mickeys the mickeys counted, as INT 33h gave in SI and DI.
#define DOS64_MOUSE_EVENT_CONDITIONS(event) ((uint32_t)((event) & 0xFFFF))
#define DOS64_MOUSE_EVENT_BUTTONS(event)    ((uint32_t)(((event) >> 16) & 0xFFFF))
#define DOS64_MOUSE_EVENT_WHEEL(event)      ((int32_t)(uint32_t)((event) >> 32))
#define DOS64_MOUSE_EVENT_X(pair)           ((int32_t)(uint32_t)((pair) & 0xFFFFFFFF))
#define DOS64_MOUSE_EVENT_Y(pair)           ((int32_t)(uint32_t)((pair) >> 32))

/// The keys of an alternate handler's mask (DOS64_SYS_MOUSE_ALT_HANDLER), as INT 33h AX=0018h's.
#define DOS64_MOUSE_ALT_SHIFT 0x20
#define DOS64_MOUSE_ALT_CTRL  0x40
#define DOS64_MOUSE_ALT_ALT   0x80

#define DOS64_MOUSE_PROFILES      4   ///< Acceleration profiles, 1 to 4.
#define DOS64_MOUSE_PROFILE_STEPS 32  ///< Speeds and factors in each.

#define DOS64_MOUSE_SOFTWARE 0  ///< DOS64_SYS_MOUSE_TEXT_CURSOR: masks over the cell.
#define DOS64_MOUSE_HARDWARE 1  ///< DOS64_SYS_MOUSE_TEXT_CURSOR: scan lines, as the text cursor.

/// Kinds of mouse, in dos64_mouse_info: INT 33h AX=0024h's, and DOS64's own for USB.
#define DOS64_MOUSE_NONE 0
#define DOS64_MOUSE_PS2  4
#define DOS64_MOUSE_USB  6

    // Group 0x0D: running DPMI clients natively, for the VDM's DPMI host (D099).
    //
    // A client runs on the CPU in compatibility mode, in ring 3, with code and data segments of its own in an LDT the
    // VDM fills. The kernel only runs it: everything it raises, an INT instruction or a CLI included as general
    // protection faults, and the end of its time slice, come back to the VDM, which carries out DPMI's services, its
    // virtual interrupts and the real-mode code it reflects into the emulated CPU. One program at a time has an LDT;
    // it goes when that program ends.

/**
 * (index, descriptor): sets entry @p index (0 to 8191) of the caller's LDT, made at the first call.
 * DOS64_E_INVALID_DATA for a descriptor a client may not have: only code and data descriptors of privilege level 3, or
 * ones not present. DOS64_E_ACCESS_DENIED when another program has the LDT.
 */
#define DOS64_SYS_DPMI_SET_DESCRIPTOR 0x0D00
/** (index, uint64_t *descriptor): reads entry @p index of the caller's LDT. */
#define DOS64_SYS_DPMI_GET_DESCRIPTOR 0x0D01
/**
 * (dos64_dpmi_context *): runs a client from the context until it stops, and gives back its registers and why it
 * stopped. DOS64_E_INVALID_DATA when a selector is not one of the LDT's, of privilege level 3, of the right kind
 * (data ones may be null), or EIP is past CS's limit.
 */
#define DOS64_SYS_DPMI_RUN            0x0D02

/// dos64_dpmi_context's vector when the client's time slice ended, rather than an exception.
#define DOS64_DPMI_SLICE 0x100

    /** A DPMI client's registers, and what stopped it. */
    typedef struct
    {
        uint32_t eax, ebx, ecx, edx, esi, edi, ebp, esp;
        uint32_t eip, eflags;  ///< EFLAGS' IF is always set and IOPL 0 while it runs, as for programs.
        uint16_t cs, ss, ds, es, fs, gs;
        uint32_t slice;          ///< Milliseconds it may run before stopping with DOS64_DPMI_SLICE; 0 for no limit.
        uint32_t vector;         ///< Set when it stops: the exception's vector, or DOS64_DPMI_SLICE.
        uint32_t error_code;     ///< The exception's error code, or 0.
        uint32_t fault_address;  ///< Page faults: the linear address.
    } dos64_dpmi_context;

    // Group 0x0F: national language support, what COUNTRY.SYS, NLSFUNC and KEYB gave DOS.
    //
    // The kernel keeps the current country's information and tables for the active code page, from DOS64's
    // COUNTRY.SYS. Changing the code page also changes the console's font and the keyboard layout's characters; it
    // needs NLSFUNC, as on MS-DOS. Errors: DOS64_E_FILE_NOT_FOUND without the country file, DOS64_E_BAD_FORMAT when it
    // is damaged, DOS64_E_INVALID_DATA when it lacks the country or code page, DOS64_E_NOT_SUPPORTED when the console
    // has no font for the code page, DOS64_E_INVALID_FUNCTION when NLSFUNC is needed and not installed.

/**
 * (country or 0 for the current one, code page or 0 for the country's own, dos64_country_info *): a country's
 * information and tables, as INT 21h AH=38h and AX=6501h to 6507h gave them. Other countries come from the country
 * file.
 */
#define DOS64_SYS_NLS_COUNTRY_INFO 0x0F00

/**
 * (country): makes it the current country, as INT 21h AH=38h with DX=FFFFh, keeping the code page when the country has
 * data for it and taking the country's own otherwise.
 */
#define DOS64_SYS_NLS_SET_COUNTRY 0x0F01

/** (): the active code page; RDX gets the system code page, the one COUNTRY= started with. INT 21h AX=6601h. */
#define DOS64_SYS_NLS_GET_CODEPAGE 0x0F02

/**
 * (code page, flags): makes it the active code page of the current country, as CHCP and INT 21h AX=6602h. With
 * DOS64_NLS_SELECT_DEVICE in flags it is MODE CON CP SELECT, which does not need NLSFUNC.
 */
#define DOS64_SYS_NLS_SET_CODEPAGE 0x0F03

/// DOS64_SYS_NLS_SET_CODEPAGE's flags.
#define DOS64_NLS_SELECT_DEVICE 0x01

/**
 * (path of the country file, empty for the one COUNTRY= used; or NULL to ask): NLSFUNC, which lets programs change the
 * code page and the country. Returns 1 when it was already installed, and 0 when asked and it is not.
 */
#define DOS64_SYS_NLS_INSTALL 0x0F04

/** (uint16_t *code pages, how many fit): the code pages the current country has data for; returns their number. */
#define DOS64_SYS_NLS_CODEPAGES 0x0F05

/**
 * (code page, height, const uint8_t glyphs[256 * height] or NULL): gives the console a font for a code page, 16 rows
 * for 25-line modes and 8 for 43 and 50, as MODE CON CODEPAGE PREPARE; NULL forgets the code page's fonts. Without one,
 * the console looks for the code page in the CPI files of \\DOS64.
 */
#define DOS64_SYS_NLS_PREPARE_FONT 0x0F06

/** (uint16_t *code pages, how many fit): the code pages the console has fonts for so far; returns their number. */
#define DOS64_SYS_NLS_FONT_CODEPAGES 0x0F07

/**
 * (const void *layout, bytes): installs a keyboard layout, one record of DOS64's KEYBOARD.SYS (kbd/keyfile.h), as KEYB
 * does; NULL leaves the built-in US layout alone. The kernel turns the layout's Unicode characters into the active code
 * page's, again whenever it changes.
 */
#define DOS64_SYS_KEYB_INSTALL 0x0F08

/** (dos64_keyb_info *): the keyboard layout. */
#define DOS64_SYS_KEYB_INFO 0x0F09

/** (0 for the US layout, 1 for the installed one): switches layouts, as Ctrl+Alt+F1 and Ctrl+Alt+F2 do. */
#define DOS64_SYS_KEYB_SELECT 0x0F0A

/**
 * (country or 0 for the current one, code page or 0 for the country's own, uint8_t *table, bytes it holds): the DBCS
 * lead byte table, as INT 21h AX=6507h gave it: a length word, the ranges of lead bytes, first and last, and 0, 0,
 * which the length counts; single-byte code pages have only the 0, 0. At most DOS64_DBCS_TABLE_SIZE bytes; returns
 * how many were written. The double-byte code pages 932, 936, 949 and 950 have country data, but the console cannot
 * show them yet, so they cannot be made active (D051).
 */
#define DOS64_SYS_NLS_DBCS 0x0F20

#define DOS64_DBCS_TABLE_SIZE 16

/// dos64_country_info.info.date_format
#define DOS64_DATE_MDY 0
#define DOS64_DATE_DMY 1
#define DOS64_DATE_YMD 2

/// dos64_country_info.info.currency_format bits
#define DOS64_CURRENCY_AFTER   0x01  ///< The symbol follows the amount.
#define DOS64_CURRENCY_SPACE   0x02  ///< A space between the amount and the symbol.
#define DOS64_CURRENCY_DECIMAL 0x04  ///< The symbol takes the place of the decimal separator.

#define DOS64_TIME_24 0x01  ///< dos64_country_info.info.time_format: a 24-hour clock.

/// Handlers of DOS64_SYS_SET_HANDLER.
#define DOS64_HANDLER_CTRL_C         1  ///< int handler(void): 1 to go on, 0 to end the program.
#define DOS64_HANDLER_CRITICAL_ERROR 2  ///< int handler(const dos64_critical_error *): a DOS64_CRITICAL_* answer.

#define DOS64_CRITICAL_IGNORE 0
#define DOS64_CRITICAL_RETRY  1
#define DOS64_CRITICAL_ABORT  2
#define DOS64_CRITICAL_FAIL   3

    // Errors, as DOS numbers them; those above 0x100 are DOS64's own.

#define DOS64_E_INVALID_FUNCTION      1
#define DOS64_E_FILE_NOT_FOUND        2
#define DOS64_E_PATH_NOT_FOUND        3
#define DOS64_E_TOO_MANY_OPEN         4
#define DOS64_E_ACCESS_DENIED         5
#define DOS64_E_INVALID_HANDLE        6
#define DOS64_E_ARENA_TRASHED         7
#define DOS64_E_NO_MEMORY             8
#define DOS64_E_INVALID_BLOCK         9
#define DOS64_E_BAD_ENVIRONMENT       10
#define DOS64_E_BAD_FORMAT            11
#define DOS64_E_INVALID_ACCESS        12
#define DOS64_E_INVALID_DATA          13
#define DOS64_E_INVALID_DRIVE         15
#define DOS64_E_CURRENT_DIRECTORY     16
#define DOS64_E_NOT_SAME_DEVICE       17
#define DOS64_E_NO_MORE_FILES         18
#define DOS64_E_WRITE_PROTECT         19
#define DOS64_E_NOT_READY             21
#define DOS64_E_SEEK                  25
#define DOS64_E_WRITE_FAULT           29
#define DOS64_E_READ_FAULT            30
#define DOS64_E_GENERAL_FAILURE       31
#define DOS64_E_SHARING_VIOLATION     32
#define DOS64_E_LOCK_VIOLATION        33
#define DOS64_E_SHARING_BUFFER_FULL   36  ///< As many locks as the system holds.
#define DOS64_E_DISK_FULL             39
#define DOS64_E_NOT_SUPPORTED         50
#define DOS64_E_BAD_NETWORK_PATH      53  ///< The server cannot be found or reached.
#define DOS64_E_NETWORK_ACCESS_DENIED 65  ///< The server refused the user and password.
#define DOS64_E_BAD_NETWORK_NAME      67  ///< The server has no such share.
#define DOS64_E_FILE_EXISTS           80
#define DOS64_E_CANNOT_MAKE           82
#define DOS64_E_FAIL_ON_CRITICAL      83
#define DOS64_E_ALREADY_ASSIGNED      85  ///< The drive letter is in use.
#define DOS64_E_INVALID_PASSWORD      86  ///< A file or directory has a password, which was not given (D239).
#define DOS64_E_INVALID_PARAMETER     87
#define DOS64_E_BUFFER_TOO_SMALL      122
#define DOS64_E_INVALID_NAME          123
#define DOS64_E_MODULE_NOT_FOUND      126  ///< EXEC: a DLL the program imports from is nowhere to be found.
#define DOS64_E_PROC_NOT_FOUND        127  ///< EXEC: a DLL lacks a function the program imports.
#define DOS64_E_DIRECTORY_NOT_EMPTY   145
#define DOS64_E_BAD_POINTER           0x101  ///< An argument points to memory the program cannot use.
#define DOS64_E_NOT_A_PROGRAM         0x102  ///< EXEC: a 16-bit or DPMI program, without \DOS64\VDM\VDM.EXE.
#define DOS64_E_DLL_INIT_FAILED       0x103  ///< EXEC: a DLL's entry point refused to start, or ended the program.
#define DOS64_E_WOULD_BLOCK           0x110  ///< A socket that does not wait has nothing to do now.
#define DOS64_E_CONNECTION_REFUSED    0x111
#define DOS64_E_CONNECTION_RESET      0x112
#define DOS64_E_TIMED_OUT             0x113
#define DOS64_E_NOT_CONNECTED         0x114
#define DOS64_E_ADDRESS_IN_USE        0x115
#define DOS64_E_HOST_UNREACHABLE      0x116  ///< No interface reaches the address, or a router says nothing does.
#define DOS64_E_INTERRUPTED           0x117  ///< Ctrl-C or Ctrl-Break stopped a wait.
#define DOS64_E_NO_REDIRECTOR         0x118  ///< No network redirector, such as SMB.SYS, is loaded.
#define DOS64_E_NO_AUDIO              0x119  ///< No sound card's driver is loaded, or the device has no input.

    // Structures.

    /** A local date and time. Zero year means unknown. */
    typedef struct
    {
        uint16_t year;
        uint8_t  month;
        uint8_t  day;
        uint8_t  hour;
        uint8_t  minute;
        uint8_t  second;
        uint8_t  hundredths;
    } dos64_time;

    typedef struct
    {
        uint64_t   size;
        dos64_time created;
        dos64_time modified;
        dos64_time accessed;
        uint8_t    attributes;
        uint8_t    drive;  ///< 0 for A:.
    } dos64_file_info;

    /** A debugged program's registers (DOS64_SYS_DEBUG_*). */
    typedef struct
    {
        uint64_t rax, rbx, rcx, rdx, rsi, rdi, rbp, rsp;
        uint64_t r8, r9, r10, r11, r12, r13, r14, r15;
        uint64_t rip, rflags;
    } dos64_debug_registers;

    /** A debugged program's vector registers (DOS64_SYS_DEBUG_VECTORS); those not present are zero. */
    typedef struct
    {
        uint32_t present;  ///< DOS64_VECTORS_*.
        uint32_t mxcsr;
        uint16_t fcw, fsw;  ///< The x87 control and status words.
        uint8_t  ftw;       ///< The x87 tags as FXSAVE gives them: bit n set when physical register n is not empty.
        uint8_t  reserved;
        uint16_t fop;          ///< The last x87 instruction's opcode.
        uint64_t fip, fdp;     ///< The last x87 instruction's address and its operand's.
        uint8_t  st[8][16];    ///< ST(0) to ST(7), 10 bytes each; an MMX register is its low 8 bytes.
        uint64_t k[8];         ///< The opmask registers.
        uint8_t  zmm[32][64];  ///< ZMM0 to ZMM31, little-endian: XMMn is its first 16 bytes, YMMn its first 32.
    } dos64_debug_vectors;

    /** Why a debugged program stopped. */
    typedef struct
    {
        uint32_t kind;        ///< DOS64_DEBUG_EVENT_*.
        uint32_t vector;      ///< Exceptions and watchpoints: the vector.
        uint64_t error_code;  ///< Exceptions: the error code the processor gave, or 0; watchpoints: DR6.
        uint64_t address;     ///< Page faults: the address; watchpoints: the one that fired.
        uint64_t exit_code;   ///< Ended: the code, and its dos64_ending in bits 8 to 15.
    } dos64_debug_event;

    /** One match of a search. */
    typedef struct
    {
        dos64_file_info info;
        char            short_name[13 * 6];  ///< "NAME.EXT", UTF-8; empty when the file system has none.
        char            name[768];           ///< The long name, UTF-8.
    } dos64_find_data;

    /** A stream's format, for DOS64_SYS_AUDIO_OPEN. */
    typedef struct
    {
        uint32_t rate;      ///< Frames a second, 4000 to 192000.
        uint8_t  channels;  ///< 1 or 2, left first.
        uint8_t  bits;      ///< 8 (unsigned) or 16 (signed, little-endian).
        uint16_t flags;     ///< DOS64_AUDIO_INPUT to record.
        uint32_t buffer;    ///< Bytes queued at most, 0 for a quarter of a second.
    } dos64_audio_format;

    /** A device, from DOS64_SYS_AUDIO_DEVICE_INFO. */
    typedef struct
    {
        char     name[64];
        uint32_t rate;     ///< The rate it plays at, which streams are converted to.
        uint32_t input;    ///< 1 when it records too.
        uint32_t volumes;  ///< 1 << DOS64_AUDIO_VOLUME_* for each control it has.
        uint32_t streams;  ///< Open now.
    } dos64_audio_device_info;

    /** A stream's state, from DOS64_SYS_AUDIO_STATUS. */
    typedef struct
    {
        uint32_t queued;     ///< Bytes waiting to play, or recorded and waiting to be read.
        uint32_t room;       ///< Bytes more that fit.
        uint64_t frames;     ///< Played or recorded since it opened, in the device's frames.
        uint32_t underruns;  ///< Times it ran dry while playing, or recorded what did not fit.
        uint32_t reserved;
    } dos64_audio_status;

    typedef struct
    {
        char     filesystem[16];  ///< "FAT16", "exFAT", "ISO9660" and so on.
        char     label[64];       ///< UTF-8, empty when there is none.
        uint32_t serial;
        uint32_t cluster_size;
        uint64_t clusters;
        uint64_t free_clusters;
        uint8_t  kind;   ///< DOS64_DRIVE_*.
        uint8_t  flags;  ///< DOS64_DRIVE_FLAG_*.
    } dos64_drive_info;

/** The drive is a directory of another drive (SUBST): its volume's information is its host's. */
#define DOS64_DRIVE_FLAG_SUBST    0x01
/** The letter is ASSIGNed to another drive (D177): its information is that drive's. */
#define DOS64_DRIVE_FLAG_ASSIGNED 0x02

#define DOS64_DRIVE_FLOPPY  1
#define DOS64_DRIVE_FIXED   2
#define DOS64_DRIVE_CDROM   3
#define DOS64_DRIVE_RAM     4
#define DOS64_DRIVE_NETWORK 5  ///< A server's share, which NET USE gave a letter (D131).

    typedef struct
    {
        uint8_t  drive;  ///< 0 for A:, or 0xFF for a character device.
        uint8_t  writing;
        uint8_t  allowed;  ///< DOS64_CRITICAL_* bits the handler may answer.
        uint16_t error;    ///< A DOS64_E_* code.
        char     device[16];
    } dos64_critical_error;

    /** The time zone, as DOS64_SYS_TIME_ZONE gives it (D255). */
    typedef struct
    {
        uint32_t size;             ///< Of this structure, set by the caller.
        char     name[64];         ///< IANA's, as Europe/Madrid; "UTC" without TZ=.
        char     abbreviation[8];  ///< Of the local time in force now: CET, CEST.
        int32_t  offset;           ///< Seconds east of UTC now: local = UTC + offset.
        uint8_t  summer;           ///< 1 while summer time is in force.
        uint8_t  rtc_utc;          ///< 1 when the RTC holds UTC (RTC=UTC), 0 when it holds local time.
        uint8_t  reserved[2];
    } dos64_time_zone;

    /** A time of DOS64_SYS_CONVERT_TIME (D257), in seconds since 1970; local time counted as if it were UTC. */
    typedef struct
    {
        int64_t utc;
        int64_t local;
        int32_t offset;  ///< Seconds east of UTC then: local = utc + offset.
        uint8_t summer;  ///< 1 when summer time is in force then.
        uint8_t reserved[3];
        char    abbreviation[8];  ///< With DOS64_CONVERT_ABBREVIATION: the local time's then, as CET or CEST.
    } dos64_zone_time;

#define DOS64_KEY_EVENT_RELEASED  0x01  ///< The key was released; else it was pressed.
#define DOS64_KEY_EVENT_REPEAT    0x02  ///< A press the keyboard repeats while the key is held.
#define DOS64_KEY_EVENT_CHARACTER 0x04  ///< No key: one more key word of the key before it, as a dead key's.

    /** A key event of DOS64_SYS_KEYBOARD_KEYS (D252). */
    typedef struct
    {
        /** The key: its scan code set 1 make code, 0x80 added for keys sent with an E0 prefix, as raw events' are. */
        uint8_t  key;
        uint8_t  flags;  ///< DOS64_KEY_EVENT_*.
        /** The key word the event gave, scan code << 8 | character as INT 16h AH=10h gives it, or 0 for none. */
        uint16_t word;
        uint32_t shifts;  ///< The shift state after the event: DOS64_KEY_*.
        uint64_t time;    ///< When, in milliseconds since DOS64 started.
    } dos64_key_event;

    typedef struct
    {
        uint16_t number;
        uint8_t  graphics;        ///< 0 for a text mode.
        uint8_t  bits_per_pixel;  ///< 1, 2, 4, 8 or 32 in graphics modes.
        uint16_t width;           ///< Pixels, or columns in text modes.
        uint16_t height;          ///< Pixels, or rows in text modes.
        uint16_t columns;         ///< Character cells.
        uint16_t rows;
        uint16_t pages;
        uint16_t font_height;  ///< Scan lines of a character.
        uint32_t colours;
        uint8_t  native;  ///< 1 when the mode is the display itself rather than scaled onto it.
    } dos64_video_mode;

    typedef struct
    {
        uint16_t top, left, bottom, right;  ///< Rows and columns in text modes, pixels in graphics modes; inclusive.
    } dos64_rect;

    typedef struct
    {
        uint8_t red, green, blue;
    } dos64_rgb;

    /**
     * A serial or parallel port, for DOS64_SYS_PORT_GET and DOS64_SYS_PORT_SET. A serial port's status has the error
     * bits (1 to 4) of every byte received since the last DOS64_SYS_PORT_GET, as INT 14h AH=03h had them. Its timeout
     * is how long a read waits for its first byte, and a write for the port to take more, before RETRY= decides; 0
     * is the standard: reads wait for as long as it takes, writes for a second.
     */
    typedef struct
    {
        uint8_t  present;       ///< 1 when the port answers.
        uint8_t  parity;        ///< DOS64_PARITY_*; serial ports.
        uint8_t  data_bits;     ///< 5 to 8; serial ports.
        uint8_t  stop_halves;   ///< Stop bits times two: 2, 3 (only with 5 data bits) or 4 (6 data bits or more).
        uint8_t  retry;         ///< DOS64_RETRY_*.
        uint8_t  redirect;      ///< Parallel ports: the DOS64_PORT_COMn their output goes to, or 0.
        uint16_t address;       ///< The I/O port.
        uint32_t baud;          ///< Serial ports: 50 to 115200, whose divisor of 115200 is kept.
        uint8_t  status;        ///< The line status register (serial) or DOS64_PRINTER_* bits (parallel).
        uint8_t  modem_status;  ///< Serial ports: the modem status register.
        uint8_t  flow;          ///< Serial ports: DOS64_FLOW_* bits.
        uint8_t  rts;           ///< Serial ports: DOS64_SIGNAL_*.
        uint8_t  dtr;           ///< Serial ports: DOS64_SIGNAL_*.
        uint8_t  irq;           ///< Serial ports: the IRQ, or 0 when polled; read only.
        uint16_t timeout;       ///< Serial ports: seconds, 1 to 3600, or 0.
        uint16_t unread;        ///< Serial ports: bytes received and not read yet; read only.
        uint16_t unsent;        ///< Serial ports: bytes written and not sent yet; read only.
        uint32_t errors[DOS64_PORT_ERRORS];  ///< Serial ports: DOS64_PORT_ERROR_* counts since start-up; read only.
    } dos64_port_settings;

    /**
     * The keyboard's access aids, for DOS64_SYS_ACCESS_GET and DOS64_SYS_ACCESS_SET: each field 0 or 1 but the
     * numbers, whose times are milliseconds. AccessDOS's choices of them are the ACCESS program's; the kernel takes
     * any value in the ranges given.
     */
    typedef struct
    {
        uint32_t size;  ///< sizeof(dos64_access_settings), set by the caller.

        uint8_t sticky;                 ///< StickyKeys is on.
        uint8_t sticky_sound_on_off;    ///< Its sirens when Shift five times turns it on or off.
        uint8_t sticky_sound_modifier;  ///< Its beeps when a modifier is latched, locked and let go.
        uint8_t sticky_click;           ///< A click for every key pressed while it is on.
        uint8_t sticky_two_keys_off;    ///< Two keys pressed at once turn it off.
        uint8_t sticky_lock;            ///< A modifier pressed twice locks.
        uint8_t mouse;                  ///< MouseKeys is on.
        uint8_t mouse_sound;            ///< Its sirens when left Alt, left Shift and Num Lock turn it on or off.
        uint8_t toggle;                 ///< ToggleKeys is on.
        uint8_t toggle_sound_on_off;    ///< Its sirens when Num Lock held turns it on or off.
        uint8_t response;               ///< The Keyboard Response group is on.
        uint8_t response_sound;         ///< Its sirens when the right Shift held turns it on or off.
        uint8_t slow_click;             ///< SlowKeys's clicks when a key is pressed and when it is taken.
        uint8_t show_note;              ///< ShowSounds's symbol in the top left corner.
        uint8_t show_flash;             ///< ShowSounds's flash instead.
        uint8_t serial;                 ///< SerialKeys takes its port.
        uint8_t serial_port;            ///< SerialKeys's port: 1 to 4, for COM1 to COM4.
        uint8_t timeout;                ///< TimeOut is on.
        uint8_t timeout_sound;          ///< Its siren when it turns the aids off.
        uint8_t reserved[3];

        uint32_t mouse_speed;      ///< MouseKeys's top speed, 1 to 1000 pixels a second.
        uint32_t mouse_ramp;       ///< Milliseconds to reach it, 100 to 10000.
        uint32_t repeat_rate;      ///< RepeatKeys: milliseconds between repeats, 0 for none, up to 10000.
        uint32_t repeat_delay;     ///< RepeatKeys: milliseconds before the first, 100 to 10000.
        uint32_t slow;             ///< SlowKeys: milliseconds a key is held to be taken, 0 for off, up to 10000.
        uint32_t bounce;           ///< BounceKeys: milliseconds after a key's release it is not taken again, 0 for
                                   ///< off, up to 10000.
        uint32_t serial_baud;      ///< SerialKeys: 300, 600, 1200, 2400, 4800 or 9600.
        uint32_t timeout_minutes;  ///< TimeOut: 1 to 240.
    } dos64_access_settings;

    /** A GUID, laid out as UEFI has it, for UEFI variables. */
    typedef struct
    {
        uint32_t data1;
        uint16_t data2;
        uint16_t data3;
        uint8_t  data4[8];
    } dos64_guid;

    /** Where DOS64_SYS_VIDEO_MAP put the screen. */
    typedef struct
    {
        void    *address;  ///< uint16_t cells in text modes; pixels, one byte each up to 8 bits, in graphics modes.
        uint32_t pitch;    ///< Bytes from one row to the next.
        uint16_t width;
        uint16_t height;
        uint8_t  bits_per_pixel;
        uint8_t  red_shift, green_shift, blue_shift;  ///< In 32-bit modes.
    } dos64_video_map;

    /** The whole video state: mode, cursors, palette, DAC and font, for a program to give back what it found. */
    typedef struct
    {
        uint8_t data[8192];
    } dos64_video_state;

    /** What DOS64_SYS_MEMORY_INFO gives, in bytes. */
    typedef struct
    {
        uint32_t size;              ///< Of this structure, which may grow.
        uint32_t page_size;         ///< Memory is handed out in pages of this size.
        uint64_t installed;         ///< RAM in the firmware's memory map, the firmware's own included.
        uint64_t total;             ///< RAM DOS64 manages: installed less what the firmware keeps.
        uint64_t free;              ///< Free RAM; a program can allocate all of it as one block.
        uint64_t largest_run;       ///< The largest contiguous free run, which only drivers and devices need.
        uint64_t firmware;          ///< RAM the firmware keeps: UEFI runtime services and ACPI storage.
        uint64_t kernel;            ///< The kernel image.
        uint64_t kernel_heap;       ///< Pages of the kernel heap.
        uint64_t kernel_heap_used;  ///< Of which handed out.
        uint64_t drivers;           ///< Images of the drivers loaded with DEVICE= or DEVLOAD.
        uint64_t programs;          ///< Memory of the running programs.
        uint64_t resident;          ///< Memory of the resident programs.
        uint64_t system;       ///< The rest of what is used: page tables, buffers, video surfaces, the kernel's stacks.
        uint32_t free_runs;    ///< Entries of DOS64_SYS_FREE_MEMORY.
        uint32_t map_regions;  ///< Entries of DOS64_SYS_MEMORY_MAP.
    } dos64_memory_info;

    /** A region of DOS64_SYS_MEMORY_MAP or DOS64_SYS_FREE_MEMORY. */
    typedef struct
    {
        uint64_t address;  ///< Physical.
        uint64_t bytes;
        uint32_t type;  ///< DOS64_REGION_*, 0 for free runs.
    } dos64_memory_range;

    /** What DOS64_SYS_MODULE_INFO gives about one module. */
    typedef struct
    {
        uint8_t  kind;            ///< DOS64_MODULE_*.
        uint8_t  flags;           ///< DOS64_MODULE_* flags.
        uint64_t id;              ///< The process id of programs, and of the program a DLL belongs to; 0 otherwise.
        uint64_t parent_id;       ///< The program that started a running one; 0 otherwise.
        uint64_t address;         ///< Where the image starts; for a device, that of the module that added it.
        uint64_t bytes;           ///< Memory it holds: the image, and for programs every block they own.
        uint64_t blocks;          ///< DOS64_SYS_MEMORY_BLOCK blocks a program owns.
        char     name[64];        ///< The file or device name, without a directory.
        char     path[260];       ///< The full path; for devices, the name of the module that added it.
        char     arguments[128];  ///< What followed a driver's name; a program's command line, cut short.
    } dos64_module_info;

    /** What DOS64_SYS_MEMORY_BLOCK gives about one block of program memory. */
    typedef struct
    {
        uint64_t address;
        uint64_t bytes;
        uint64_t owner;  ///< The process id, 0 for the kernel.
        uint8_t  use;    ///< DOS64_BLOCK_*.
        uint8_t  writable;
        uint8_t  executable;
    } dos64_memory_block;

    /** What DOS64_SYS_BUFFER_INFO gives about the disk buffers. */
    typedef struct
    {
        uint32_t size;          ///< Of this structure, which may grow.
        uint32_t buffers;       ///< BUFFERS=, or the default.
        uint32_t buffer_bytes;  ///< Of each buffer: the largest sector it can hold.
        uint32_t held;          ///< Buffers that hold a sector.
        uint32_t dirty;         ///< Of which written, and not on the disk yet.
        uint32_t disks;         ///< Entries of DOS64_SYS_BUFFER_DISK.
        uint64_t address;       ///< Physical address of the buffers' memory, which is contiguous.
        uint64_t hits;          ///< Sectors read from the buffers.
        uint64_t misses;        ///< Sectors read from the disks into them.
        uint64_t writes;        ///< Sectors written from them to the disks.
    } dos64_buffer_info;

    /** What DOS64_SYS_BUFFER_DISK gives about one disk. */
    typedef struct
    {
        char     name[16];     ///< The kernel's name for the disk, as "ahci0".
        char     drives[28];   ///< The letters of its drives, as "CD"; SUBST drives are left out.
        uint32_t sector_size;  ///< Sectors larger than a buffer are not kept in the buffers.
        uint32_t held;         ///< Buffers that hold one of its sectors.
        uint32_t dirty;        ///< Of which written, and not on the disk yet.
        uint64_t sectors;      ///< Of the disk.
    } dos64_buffer_disk;

    /** The disk cache's settings, for DOS64_SYS_BUFFER_SET, which changes those set and gives them all back. */
    typedef struct
    {
        uint32_t buffers;        ///< The buffers, from 16 to 16384; 0 keeps them.
        uint32_t buffer_bytes;   ///< Given back: of each buffer.
        uint32_t write_delay;    ///< Milliseconds without writes before written sectors go out; KEEP_DELAY keeps it.
        uint8_t  flush_at_exit;  ///< 1 to write what waits when a program ends, 0 not to; KEEP_FLAG keeps it.
        uint8_t  reserved[3];
    } dos64_buffer_settings;

    /** What DOS64_SYS_PCI_FUNCTION gives about one PCI function. */
    typedef struct
    {
        uint16_t segment;
        uint8_t  bus;
        uint8_t  device;
        uint8_t  function;
        uint8_t  class_code;
        uint8_t  subclass;
        uint8_t  prog_if;
        uint16_t vendor_id;
        uint16_t device_id;
        uint16_t subsystem_vendor_id;
        uint16_t subsystem_id;
        uint8_t  revision;
        uint8_t  claimed;  ///< 1 when a loadable driver has it; the kernel's own (AHCI, USB) do not say.
    } dos64_pci_function;

#define DOS64_USB_INTERFACES 8  ///< Interfaces dos64_usb_device_info describes at most.

    /** What DOS64_SYS_USB_DEVICE gives about one USB device. */
    typedef struct
    {
        uint16_t vendor_id;
        uint16_t product_id;
        uint16_t release;  ///< bcdDevice.
        uint8_t  device_class;
        uint8_t  subclass;
        uint8_t  protocol;
        uint8_t  speed;    ///< 1 low, 2 full, 3 high, 4 super speed.
        uint8_t  claimed;  ///< 1 when a driver has it, or one of its interfaces.
        uint8_t  interface_count;

        struct
        {
            uint8_t number;
            uint8_t interface_class;
            uint8_t subclass;
            uint8_t protocol;
        } interfaces[DOS64_USB_INTERFACES];  ///< Of its configuration, alternate settings 0.

        char location[24];  ///< Its controller and ports, as "usb3:1.2".
    } dos64_usb_device_info;

    /** A BAR of a PCI function, as DOS64_SYS_PCI_CONFIG gives it. */
    typedef struct
    {
        uint64_t address;
        uint64_t size;  ///< 0 for a BAR without a range.
        uint8_t  io;    ///< I/O ports rather than memory.
        uint8_t  prefetchable;
        uint8_t  reserved[6];
    } dos64_pci_bar;

    /** What DOS64_SYS_PCI_CONFIG gives. */
    typedef struct
    {
        dos64_pci_bar bars[6];
        uint32_t      config_size;  ///< 256, or 4096 with the extended space.
        uint32_t      reserved;
        uint8_t       config[4096];
    } dos64_pci_config;

    /** What DOS64_SYS_SMBIOS gives besides the structure table. */
    typedef struct
    {
        uint8_t  major, minor, revision;  ///< Version, as 3.4.0; revision is SMBIOS 3's docrev, or 0.
        uint8_t  entry_length;            ///< Bytes of the entry point, as the firmware gave it.
        uint8_t  entry[32];               ///< The entry point: "_SM_" or "_SM3_" and the rest.
        uint32_t table_length;            ///< Bytes of the structure table; SMBIOS 3's maximum.
        uint32_t structures;              ///< Structures, as a 2.x entry point counts them; 0 for SMBIOS 3.
        uint64_t table_address;           ///< Where the table is in physical memory.
    } dos64_smbios_info;

    /** What DOS64_SYS_ACPI_TABLE gives besides the table's bytes. */
    typedef struct
    {
        char     signature[4];  ///< As "FACP"; the FACS's is "FACS".
        uint32_t length;
        uint64_t address;  ///< In physical memory.
    } dos64_acpi_table_info;

#define DOS64_ACPI_CIDS 4  ///< _CIDs dos64_acpi_device_info gives at most.

    /** What DOS64_SYS_ACPI_DEVICE gives about one device of ACPI's namespace. */
    typedef struct
    {
        char     path[64];  ///< Its full name, as "\\_SB.PCI0.SBRG.COM1".
        char     hid[16];   ///< _HID, as "PNP0501" or "ACPI0003".
        char     cids[DOS64_ACPI_CIDS][16];
        uint32_t cid_count;
        uint32_t status;  ///< _STA: bit 0 present, bit 3 working; 0x0F when it has none.
    } dos64_acpi_device_info;

    /** What DOS64_SYS_VDM_MEMORY_INFO gives, in bytes: what DOS programs get in the VDM. */
    typedef struct
    {
        uint32_t size;                  ///< Of this structure, which may grow.
        uint32_t flags;                 ///< DOS64_VDM_*.
        uint32_t conventional_total;    ///< Below 640 KB, as the BIOS says.
        uint32_t conventional_free;     ///< Free for a program the shell starts.
        uint32_t conventional_largest;  ///< The largest program it can start.
        uint32_t upper_total;           ///< Upper memory blocks, between 640 KB and 1 MB.
        uint32_t upper_free;
        uint32_t upper_largest;
        uint32_t hma_free;  ///< Of the High Memory Area's 64 KB.
        uint32_t extended;  ///< RAM above 1 MB.
        uint32_t xms_total;
        uint32_t xms_free;
        uint32_t xms_largest;
        uint32_t ems_total;
        uint32_t ems_free;
        uint32_t blocks;  ///< Entries of DOS64_SYS_VDM_MEMORY_BLOCK.
    } dos64_vdm_memory;

    /** What DOS64_SYS_VDM_MEMORY_BLOCK gives about one memory control block of the VDM's DOS. */
    typedef struct
    {
        uint16_t segment;  ///< Of the memory control block; the block follows it.
        uint16_t owner;    ///< The PSP of the program that owns it, 0 when it is free, 8 for DOS.
        uint32_t bytes;
        uint8_t  kind;   ///< DOS64_VDM_BLOCK_*.
        uint8_t  upper;  ///< In upper memory.
        char     name[9];
    } dos64_vdm_block;

    /// SWITCHES= in CONFIG.SYS.
#define DOS64_SWITCH_F 0x01  ///< /F: no pause after "Starting DOS64".
#define DOS64_SWITCH_N 0x02  ///< /N: F5 and F8 do nothing.
#define DOS64_SWITCH_K 0x04  ///< /K: an enhanced keyboard acts as a conventional one.
#define DOS64_SWITCH_E 0x08  ///< /E: accepted for compatibility.
#define DOS64_SWITCH_W 0x10  ///< /W: accepted for compatibility.

    /** What CONFIG.SYS set, as DOS64_SYS_CONFIG_INFO gives it. */
    typedef struct
    {
        uint32_t size;  ///< Of this structure, which may grow: set by the caller, the kernel's on return.
        uint16_t files;
        uint16_t buffers;
        uint8_t  last_drive;  ///< Drive letters: 26 for A: to Z:.
        uint8_t  break_on;
        uint8_t  numlock;   ///< 1 on, 0 off, 0xFF left as it was.
        uint8_t  switches;  ///< DOS64_SWITCH_* bits.
        uint16_t country;
        uint16_t code_page;  ///< 0 when COUNTRY gave none.
        char     country_file[128];
        char     config[64];  ///< The menu item chosen, as %CONFIG% has it; empty without a menu.
        char     shell[128];
        uint8_t  start;     ///< DOS64_START_*: how the user asked the system to start, for AUTOEXEC.BAT.
        uint8_t  starting;  ///< 1 while CONFIG.SYS's INSTALL programs run, before the shell, as LOGIN asks.
        /** TZ= or TIMEZONE=: the time zone, by IANA's name, as Europe/Madrid; empty for none (D255). */
        char     time_zone[64];
    } dos64_config_info;

/// How the system was started: F5 bypasses CONFIG.SYS and AUTOEXEC.BAT, F8 asks before each of their lines.
#define DOS64_START_NORMAL  0
#define DOS64_START_BYPASS  1
#define DOS64_START_CONFIRM 2

    /// The program header of native programs.
#define DOS64_PROGRAM_MAGIC "DOS64EXE"
#define DOS64_ABI_MAJOR     0
#define DOS64_ABI_MINOR     1

    /**
     * What marks a PE32+ file as a DOS64 program: this header in a section named .dos64. The SDK's crt0 provides it, so
     * that Windows programs, which share the format, are not taken for DOS64 ones.
     */
    typedef struct
    {
        char     magic[8];  ///< DOS64_PROGRAM_MAGIC, without its zero byte.
        uint16_t abi_major;
        uint16_t abi_minor;
        uint32_t flags;
        uint64_t reserved[2];
    } dos64_program_header;

    /** A country's information, the 34 bytes of INT 21h AH=38h, then its tables. Strings are in the code page. */
    typedef struct
    {
        uint16_t country;
        uint16_t codepage;

        struct
        {
            uint16_t date_format;  ///< DOS64_DATE_*
            char     currency[5];
            char     thousands[2];
            char     decimal[2];
            char     date_separator[2];
            char     time_separator[2];
            uint8_t  currency_format;  ///< DOS64_CURRENCY_* bits.
            uint8_t  currency_digits;
            uint8_t  time_format;  ///< DOS64_TIME_24 or 0.
            uint8_t  case_map[4];  ///< DOS's case map routine; zero.
            char     list_separator[2];
            uint8_t  reserved[10];
        } info;

        uint8_t upper[128];       ///< Upper case of bytes 0x80 to 0xFF, as INT 21h AX=6502h.
        uint8_t file_upper[128];  ///< The same for file names, AX=6504h.
        uint8_t collate[256];     ///< Sorting weight of each byte, AX=6506h.
        uint8_t terminators[24];  ///< The file name terminator table of AX=6505h, its size word first.
    } dos64_country_info;

    /** Where the mouse is, as DOS64_SYS_MOUSE_STATUS gives it. */
    typedef struct
    {
        int32_t  x, y;
        uint32_t buttons;  ///< DOS64_MOUSE_LEFT and the others down.
        int32_t  wheel;    ///< Steps towards the user since the last call; away from the user when negative.
    } dos64_mouse_status;

    /** A button's presses or releases, as DOS64_SYS_MOUSE_PRESSES and DOS64_SYS_MOUSE_RELEASES give them. */
    typedef struct
    {
        int32_t  count;    ///< Since the last call; for the wheel, its steps.
        int32_t  x, y;     ///< Where the pointer was at the last one.
        uint32_t buttons;  ///< The buttons down now.
    } dos64_mouse_count;

    /** DOS64_SYS_MOUSE_GET_SENSITIVITY. */
    typedef struct
    {
        uint32_t x, y, double_speed;
    } dos64_mouse_sensitivity;

    /** An alternate handler, as DOS64_SYS_MOUSE_GET_ALT_HANDLER gives it. */
    typedef struct
    {
        uint32_t mask;  ///< Its whole mask, conditions and keys.
        uint32_t reserved;
        uint64_t handler;
        uint64_t context;
    } dos64_mouse_alternate;

    /** DOS64_SYS_MOUSE_CURSOR. */
    typedef struct
    {
        int32_t shown;         ///< 0 when the cursor shows, below when hidden as many times.
        int32_t hot_x, hot_y;  ///< The graphics cursor's hot spot, from its top left corner.
    } dos64_mouse_cursor;

    /** DOS64_SYS_MOUSE_RANGES. */
    typedef struct
    {
        int32_t min_x, min_y, max_x, max_y;  ///< Where the pointer may go, as DOS64_SYS_MOUSE_RANGE_X and _Y set it.
        int32_t most_x, most_y;              ///< The virtual screen's largest coordinates.
    } dos64_mouse_ranges;

    /**
     * The acceleration profiles, laid out as INT 33h AX=002Bh's buffer: each profile's steps, each step a speed, in
     * mickeys a thirtieth of a second, rising, and its factor in sixteenths, 16 being 1; then their names, padded
     * with blanks. Unused steps hold 7Fh and 16.
     */
    typedef struct
    {
        uint8_t lengths[DOS64_MOUSE_PROFILES];
        uint8_t speeds[DOS64_MOUSE_PROFILES][DOS64_MOUSE_PROFILE_STEPS];
        uint8_t factors[DOS64_MOUSE_PROFILES][DOS64_MOUSE_PROFILE_STEPS];
        char    names[DOS64_MOUSE_PROFILES][16];
    } dos64_mouse_profiles;

    /** What the mouse is, as DOS64_SYS_MOUSE_INFO gives it. */
    typedef struct
    {
        uint16_t version;        ///< Of the driver's interface, as INT 33h AX=0024h's BX: 8.20 is 0x0820.
        uint8_t  type;           ///< DOS64_MOUSE_*: the first mouse's.
        uint8_t  irq;            ///< 0 for a USB mouse.
        uint8_t  buttons;        ///< The most any mouse has.
        uint8_t  wheel;          ///< 1 when a mouse has a wheel.
        uint8_t  mice;           ///< How many there are; their movements and buttons are put together.
        uint8_t  enabled;        ///< 0 after DOS64_SYS_MOUSE_DISABLE.
        int32_t  width, height;  ///< The virtual screen: coordinates go from 0 to width - 1 and height - 1.
    } dos64_mouse_info;

    /** A track of a CD's table of contents. */
    typedef struct
    {
        uint32_t start;    ///< Its first sector.
        uint8_t  number;   ///< 1 to 99.
        uint8_t  control;  ///< The Q channel's control bits: DOS64_CD_TRACK_DATA, and 0x01 pre-emphasis.
        uint8_t  reserved[2];
    } dos64_cd_track;

    /** A CD's table of contents, as DOS64_CD_TOC gives it. */
    typedef struct
    {
        uint32_t       size;  ///< Of this structure, set by the caller.
        uint8_t        first, last;
        uint8_t        reserved[2];
        uint32_t       lead_out;    ///< The sector after the last track: the disc's length.
        dos64_cd_track tracks[99];  ///< tracks[0] is the first track's, up to the last's.
    } dos64_cd_toc;

    /** What a CD drive plays, as DOS64_CD_STATUS gives it. */
    typedef struct
    {
        uint32_t size;   ///< Of this structure, set by the caller.
        uint8_t  state;  ///< DOS64_CD_STOPPED, PLAYING or PAUSED.
        uint8_t  track, index;
        uint8_t  digital;      ///< 1 when it plays on the sound card, 0 when the drive plays it.
        uint32_t position;     ///< The sector playing.
        uint32_t relative;     ///< Sectors into the track.
        uint32_t start, end;   ///< The range PLAY gave, the end the sector after it.
        uint8_t  left, right;  ///< Each channel's volume, 0 to 255.
        uint8_t  reserved[2];
        int32_t  error;  ///< The last error playing met, a negated DOS64_E_* code, or 0.
    } dos64_cd_audio_status;

    /** What DOS64_SYS_NET_USE connects. */
    typedef struct
    {
        uint32_t size;     ///< Of this structure, set by the caller.
        uint8_t  drive;    ///< 1 for A:, or 0 for the highest free letter.
        uint8_t  printer;  ///< 1 for LPT1: to 3 for LPT3:, with drive 0, for a printer share (D266); 0 for a drive.
        uint8_t  reserved[2];
        char     unc[260];  ///< "\\\\server\\share".
        char     user[64];  ///< Empty for an anonymous logon; the server may make it its guest.
        char     password[128];
        char     domain[64];  ///< The user's domain or workgroup, or empty.
    } dos64_net_use;

    /** A share, as DOS64_SYS_NET_VIEW lists it. */
    typedef struct
    {
        char     name[80];
        uint32_t type;  ///< DOS64_SHARE_*, with DOS64_SHARE_SPECIAL for administrative shares such as C$.
        char     remark[128];
    } dos64_net_share;

#define DOS64_SHARE_DISK    0
#define DOS64_SHARE_PRINTER 1
#define DOS64_SHARE_DEVICE  2
#define DOS64_SHARE_IPC     3
#define DOS64_SHARE_SPECIAL 0x80000000u

    /** What DOS64_SYS_NET_PASSWORD changes. */
    typedef struct
    {
        uint32_t size;         ///< Of this structure, set by the caller.
        char     server[256];  ///< "\\\\server" or "server".
        char     user[64];
        char     domain[64];
        char     old_password[128];
        char     new_password[128];
    } dos64_net_password;

    /** A drive or device, as DOS64_SYS_FS_QUERY_ATTACH describes it. */
    typedef struct
    {
        uint32_t size;  ///< Of this structure, set by the caller.
        uint16_t type;  ///< DOS64_FSAT_*.
        uint16_t reserved;
        char     name[260];     ///< "C:", or "\\DEV\\LPT1".
        char     fsd_name[16];  ///< The FSD's name, as "FAT"; empty for a character device.
        uint32_t data_length;   ///< Bytes of data.
        uint8_t  data[512];     ///< What the FSD says of an attached drive or device, as it was attached.
    } dos64_fs_attach_info;

    /** What DOS64_SYS_FS_CTL sends, as OS/2's DosFSCtl's arguments. */
    typedef struct
    {
        uint32_t    size;      ///< Of this structure, set by the caller.
        uint32_t    function;  ///< The FSD's function.
        uint32_t    method;    ///< DOS64_FSCTL_*.
        uint32_t    reserved;
        int64_t     handle;             ///< With DOS64_FSCTL_HANDLE.
        const char *route;              ///< The path, or the FSD's name.
        void       *parameters;         ///< In and out.
        uint32_t    parameters_size;    ///< Bytes @c parameters holds.
        uint32_t    parameters_length;  ///< In: the bytes given; out: the bytes the FSD returned.
        void       *data;               ///< Out.
        uint32_t    data_size;          ///< Bytes @c data holds.
        uint32_t    data_length;        ///< In: the bytes given; out: the bytes the FSD returned.
    } dos64_fs_ctl_request;

    /** A network drive, as DOS64_SYS_NET_USE_INFO describes it. */
    typedef struct
    {
        uint32_t size;       ///< Of this structure, set by the caller.
        uint8_t  drive;      ///< 1 for A:, or 0 for a printer.
        uint8_t  guest;      ///< 1 when the server took the logon as its guest's.
        uint8_t  connected;  ///< 0 once the connection was lost.
        uint8_t  printer;    ///< 1 for LPT1: to 3 for LPT3:, for a network printer; 0 for a drive.
        char     unc[260];
        char     user[64];
        uint16_t dialect;  ///< SMB's, as 0x0302 for 3.0.2; 0x0100 for SMB1's NT LM 0.12.
    } dos64_net_use_info;

    /** A network interface, as DOS64_SYS_NET_INTERFACE describes it. */
    typedef struct
    {
        uint32_t size;        ///< Of this structure, set by the caller.
        char     name[8];     ///< "eth0".
        char     driver[16];  ///< Its NET.CFG name: "VIRTIO".
        uint8_t  mac[6];
        uint16_t mtu;
        uint8_t  link;  ///< 1 while the card's link is up.
        uint8_t  dhcp;  ///< 1 when its address is DHCP's to give.
        uint8_t  reserved[2];
        uint32_t address;  ///< 0 while it has none.
        uint32_t netmask;
        uint32_t router;  ///< 0 for none.
        uint32_t dns[3];  ///< 0 after the last.
        uint64_t rx_packets, rx_bytes, rx_dropped;
        uint64_t tx_packets, tx_bytes, tx_errors;
        uint32_t dhcp_server;      ///< The server of the lease, 0 without one.
        uint32_t lease;            ///< Its length in seconds; 0xFFFFFFFF for ever.
        uint32_t lease_remaining;  ///< Seconds left.
        char     host_name[64];    ///< The name it sends to DHCP: NET.CFG's Host_Name, or else HOSTNAME's.
        char     domain[64];       ///< The DNS domain: NET.CFG's, or the lease's.
        uint32_t ntp[3];           ///< The time servers the DHCP lease gave (option 42); 0 after the last.
    } dos64_net_interface;

    /** An address and port, as sockets give them. */
    typedef struct
    {
        uint32_t address;
        uint16_t port;
        uint16_t reserved;
    } dos64_net_peer;

    /** A socket for DOS64_SYS_NET_POLL. */
    typedef struct
    {
        int32_t  socket;
        uint16_t events;   ///< In: DOS64_POLL_READ and DOS64_POLL_WRITE.
        uint16_t revents;  ///< Out: those that hold, and DOS64_POLL_ERROR and DOS64_POLL_HANGUP.
    } dos64_net_poll;

    /** A socket, as DOS64_SYS_NET_SOCKET_INFO describes it. */
    typedef struct
    {
        uint32_t       size;   ///< Of this structure, set by the caller.
        uint8_t        type;   ///< DOS64_SOCKET_STREAM or DOS64_SOCKET_DATAGRAM.
        uint8_t        state;  ///< A stream's TCP state, RFC 793's in order from 0 for CLOSED.
        uint16_t       reserved;
        dos64_net_peer local, remote;
        uint32_t       readable, writable;  ///< Bytes that wait to be read, and room to send.
    } dos64_net_socket_info;

    /** A packet channel, as DOS64_SYS_NET_PACKET_OPEN describes it. */
    typedef struct
    {
        uint32_t size;  ///< Of this structure, set by the caller.
        uint8_t  mac[6];
        uint16_t mtu;  ///< Of the payload, without the Ethernet header.
    } dos64_net_packet_info;

    /** A Wi-Fi interface, as DOS64_SYS_WIFI_INTERFACE describes it. */
    typedef struct
    {
        uint32_t size;           ///< Of this structure, set by the caller.
        char     name[8];        ///< "wlan0".
        char     driver[16];     ///< Its driver's name: "RTL8XXXU".
        uint8_t  mac[6];         ///< The card's address.
        uint8_t  scanning;       ///< 1 while it scans.
        uint8_t  channel;        ///< The channel it listens on: its number, 0 for none.
        uint16_t mhz;            ///< And its frequency.
        uint16_t channel_count;  ///< The channels the card can use.
        int32_t  net_index;      ///< The network interface it is, from 0, or -1 while it has joined no network.
        uint32_t networks;       ///< The networks DOS64_SYS_WIFI_NETWORKS lists now.
        uint32_t scans;          ///< Scans finished since the card was added.
        char     country[2];  ///< The country whose rules the card follows, ISO 3166's letters: "00" for the world's.
        uint8_t  reserved[2];
        uint64_t rx_frames;  ///< 802.11 frames received.
        uint64_t tx_frames;  ///< 802.11 frames sent.
        uint64_t tx_errors;  ///< Frames the card could not send.
    } dos64_wifi_interface;

    /** A network heard, as DOS64_SYS_WIFI_NETWORKS lists it: an access point, which beacons for one network. */
    typedef struct
    {
        uint8_t  bssid[6];      ///< The access point's address.
        uint8_t  ssid_length;   ///< The name's bytes, 0 to 32: 0 for a hidden network whose name was not heard.
        uint8_t  hidden;        ///< 1 when its beacons hide its name.
        char     ssid[33];      ///< The name: ssid_length bytes, of any value, and a null.
        uint8_t  channel;       ///< Its channel's number, in the band of mhz.
        int8_t   signal;        ///< In dBm, as last heard; DOS64_WIFI_NO_SIGNAL when the card did not tell.
        uint8_t  max_rate;      ///< Its fastest rate of 802.11b and g, in 500 kbit/s: 108 for 54 Mbit/s.
        uint16_t mhz;           ///< Its channel's frequency.
        uint16_t security;      ///< DOS64_WIFI_SECURITY_*; 0 for an open network.
        uint16_t capabilities;  ///< Its capability information, as 802.11 gives it.
        uint16_t interval;      ///< Between its beacons, in time units of 1024 microseconds.
        uint8_t  ht;            ///< 1 when it does 802.11n.
        uint8_t  he;            ///< 1 when it does 802.11ax.
        uint8_t  flags;         ///< DOS64_WIFI_NETWORK_*.
        uint8_t  reserved;
        uint32_t age;  ///< Milliseconds since it was last heard.
    } dos64_wifi_network;

    /** The network DOS64_SYS_WIFI_JOIN joins. */
    typedef struct
    {
        uint32_t size;               ///< Of this structure, set by the caller.
        uint8_t  ssid_length;        ///< The name's bytes, 1 to 32.
        uint8_t  passphrase_length;  ///< 0 for an open network; WPA2's 8 to 63, or 64 hex digits; WPA3's 1 to 64.
        uint8_t  reserved[2];
        char     ssid[32];
        char     passphrase[64];  ///< Not terminated. WPA2 or WPA3-Personal's: never logged, and wiped once used.
        uint8_t  bssid[6];        ///< The access point to join; all 0 for the strongest of the name.
        uint8_t  reserved2[2];
    } dos64_wifi_join_request;

    /** A Wi-Fi interface's connection, as DOS64_SYS_WIFI_STATE describes it. */
    typedef struct
    {
        uint32_t size;      ///< Of this structure, set by the caller.
        uint8_t  state;     ///< DOS64_WIFI_STATE_*.
        uint8_t  failure;   ///< DOS64_WIFI_FAIL_*, with DOS64_WIFI_STATE_FAILED.
        uint16_t status;    ///< The access point's status code when it refused, as 802.11 numbers them.
        uint16_t reason;    ///< Its reason code when it ended the connection.
        uint8_t  bssid[6];  ///< The access point joined, or being joined.
        uint8_t  ssid_length;
        char     ssid[33];  ///< ssid_length bytes, and a null.
        uint8_t  channel;   ///< Its channel's number.
        int8_t   signal;    ///< In dBm, as last heard; DOS64_WIFI_NO_SIGNAL when the card did not tell.
        uint16_t mhz;       ///< Its channel's frequency.
        uint16_t security;  ///< DOS64_WIFI_SECURITY_* of the connection: RSN and PSK for WPA2, RSN and SAE for WPA3.
        uint8_t  rate;      ///< The rate data is sent at, in 500 kbit/s; 255 for those of 127.5 Mbit/s and faster.
        uint8_t  reserved;
        int32_t  net_index;       ///< The network interface it is, from 0, or -1 while it is none.
        uint32_t connected_ms;    ///< Milliseconds since it connected; 0 while not connected.
        uint64_t rx_data;         ///< Data frames received, and handed to the network.
        uint64_t tx_data;         ///< Data frames sent.
        uint64_t rx_dropped;      ///< Data frames dropped: not for the station, not decrypted, replayed.
        uint64_t decrypt_errors;  ///< Frames whose CCMP MIC was wrong.
        uint64_t replays;         ///< Frames dropped as replays: their packet number was not new.
        uint32_t rate_kbps;       ///< The rate data is sent at, in kbit/s: rate's, exact for 802.11n's.
        uint8_t  mcs;             ///< Its 802.11n MCS or 802.11ac VHT-MCS, or DOS64_WIFI_NO_MCS for 802.11a, b or g.
        uint8_t  link;            ///< DOS64_WIFI_LINK_*.
        uint8_t  reserved2[2];
        uint8_t  nss;    ///< With the card's VHT or HE rate: its spatial streams, from 1; else 0.
        uint8_t  gi;     ///< With an HE rate, its guard interval: 0 for 0.8 microseconds, 1 for 1.6, 2 for 3.2.
        uint16_t width;  ///< The width of the channel used, in MHz: 20, 40, 80 or 160; 0 while not connected.
    } dos64_wifi_state;

#define DOS64_WIFI_LINK_HT          0x01  ///< The connection is 802.11n's.
#define DOS64_WIFI_LINK_QOS         0x02  ///< Its data frames are QoS ones, WMM's.
#define DOS64_WIFI_LINK_SHORT_GI    0x04  ///< The rate is one of the short guard interval,
#define DOS64_WIFI_LINK_40MHZ       0x08  ///< of a 40 MHz channel.
#define DOS64_WIFI_LINK_DEVICE_RATE 0x10  ///< The card told the rate, choosing it itself; else the layer chose it.
#define DOS64_WIFI_LINK_VHT         0x20  ///< The rate is one of 802.11ac: mcs is a VHT-MCS, of one stream or more.
#define DOS64_WIFI_LINK_80MHZ       0x40  ///< The rate is one of an 80 MHz channel.
#define DOS64_WIFI_LINK_HE          0x80  ///< The connection is 802.11ax's: mcs is an HE-MCS with the card's rate.

#define DOS64_WIFI_NETWORK_REPORTED 0x01  ///< Not heard itself: another access point's neighbour report named it.

    /** What DOS64_SYS_NET_ECHO sends, and what it found. */
    typedef struct
    {
        uint32_t size;         ///< Of this structure, set by the caller.
        uint32_t destination;  ///< In.
        uint32_t timeout;      ///< In: milliseconds to wait.
        uint16_t length;       ///< In: data bytes, at most DOS64_NET_ECHO_MAX.
        uint8_t  ttl;          ///< In: 0 for 64.
        uint8_t  result;       ///< DOS64_ECHO_*.
        uint8_t  code;         ///< An error's ICMP code.
        uint8_t  reply_ttl;
        uint16_t reply_length;  ///< Data bytes in the reply.
        uint32_t from;          ///< Who answered.
        uint32_t microseconds;  ///< From the request to the answer.
    } dos64_net_echo;

    /** The keyboard, as DOS64_SYS_KEYB_INFO gives it. */
    typedef struct
    {
        char     name[9];       ///< The installed layout's code, such as "GR"; empty when there is none.
        uint8_t  installed;     ///< 1 when KEYB installed a layout.
        uint8_t  active;        ///< 1 while the installed layout is used, 0 while the US one is.
        uint8_t  layer;         ///< The layout's layer, for layouts with two alphabets.
        uint16_t id;            ///< The keyboard id of /ID:.
        uint16_t codepage;      ///< The code page the layout's characters are in: the active one.
        uint16_t codepages[8];  ///< Those the layout was made for, the first preferred; 0 after the last.
    } dos64_keyb_info;

    /**
     * The Process Info Block: what the PSP was to a DOS program. A program gets it in RCX at its entry point, and it
     * stays in the program's memory until the program ends.
     */
    typedef struct
    {
        uint32_t    size;  ///< Of this structure, which may grow.
        uint32_t    version;
        uint64_t    id;
        uint64_t    parent_id;         ///< 0 for the first program.
        const char *program;           ///< The full path of the program.
        const char *command_line;      ///< What follows the program's name, as given, without a length limit.
        char       *environment;       ///< NAME=value strings, each ending with a zero byte, then an empty string.
        uint64_t    environment_size;  ///< Bytes the environment may take, its strings and the room left.
        void       *image;
        uint64_t    image_size;
        void       *stack;  ///< The lowest byte of the stack.
        uint64_t    stack_size;
    } dos64_pib;

    /** How a program ended, as DOS64_SYS_RETURN_CODE reports it. */
    typedef enum
    {
        DOS64_ENDED_NORMALLY = 0,
        DOS64_ENDED_CTRL_C   = 1,
        DOS64_ENDED_CRITICAL = 2,
        DOS64_ENDED_RESIDENT = 3,
        DOS64_ENDED_FAULT    = 4,  ///< DOS64's own: the program raised an exception.
    } dos64_ending;

    /** The exception that ended a program, as DOS64_SYS_LAST_FAULT gives it. */
    typedef struct
    {
        uint32_t vector;  ///< The exception's: 0 divide error, 6 invalid opcode, 13 general protection, 14 page fault.
        uint32_t error_code;  ///< The processor's, for the exceptions that have one: for page faults, bit 1 a write and
                              ///< bit 4 an instruction fetch.
        uint64_t address;     ///< Where the instruction is.
        uint64_t accessed;    ///< Page faults: the address accessed.
        uint64_t offset;      ///< Of address in the module.
        char     module[64];  ///< The program or DLL the instruction is in, "" when it is in neither.
        char     name[32];    ///< The exception's name, as "page fault".
    } dos64_fault;

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SYSCALLS_H
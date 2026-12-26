// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64.h
 * @brief DOS64's API, as DOS compilers had the DOS calls in <dos.h> (D302): the syscall instruction, a typed function
 * for each system call, and helpers for names and paths.
 *
 * Programs include <dos64.h> and link libdos64, which the SDK's compiler links by default. The calls' numbers, flags
 * and structures come from <dos64/syscalls.h>, and the IOCTL functions' from <ioctl.h>, which it includes.
 */

#ifndef DOS64_SDK_DOS64_H
#define DOS64_SDK_DOS64_H

#include <stddef.h>
#include <stdint.h>

#include <dos64/syscalls.h>
#include <ioctl.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The result and second result (RDX) of a syscall. */
    typedef struct
    {
        int64_t value;
        int64_t second;
    } dos64_result;

    /**
     * Makes syscall @p number with up to six arguments. Returns the result, or a negated DOS64_E_* error; RCX and R11
     * are lost, every other register is kept.
     */
    static inline int64_t dos64_syscall(uint64_t number, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e,
                                        uint64_t f)
    {
        register uint64_t r10 __asm__("r10") = d;
        register uint64_t r8 __asm__("r8")   = e;
        register uint64_t r9 __asm__("r9")   = f;
        int64_t           result;

        __asm__ volatile("syscall"
                         : "=a"(result), "+D"(a), "+S"(b), "+d"(c), "+r"(r10), "+r"(r8), "+r"(r9)
                         : "a"(number)
                         : "rcx", "r11", "memory");

        return result;
    }

    /** Like dos64_syscall(), for the calls that also give a second result in RDX. */
    static inline dos64_result dos64_syscall2(uint64_t number, uint64_t a, uint64_t b, uint64_t c, uint64_t d,
                                              uint64_t e, uint64_t f)
    {
        register uint64_t r10 __asm__("r10") = d;
        register uint64_t r8 __asm__("r8")   = e;
        register uint64_t r9 __asm__("r9")   = f;
        dos64_result      result;

        __asm__ volatile("syscall"
                         : "=a"(result.value), "+D"(a), "+S"(b), "+d"(c), "+r"(r10), "+r"(r8), "+r"(r9)
                         : "a"(number)
                         : "rcx", "r11", "memory");

        result.second = (int64_t)c;

        return result;
    }

/// True when a result, a pointer one included, is a negated error.
#define DOS64_FAILED(result) ((int64_t)(intptr_t)(result) < 0 && (int64_t)(intptr_t)(result) > -0x10000)

    /// Typed wrappers, one for each syscall, in libdos64. Each returns what the syscall does.

    /** Ends the program with @p code. */
    _Noreturn void dos64_exit(int code);
    /** Runs a program to its end: its code, with its dos64_ending in bits 8 to 15, or a negated error. */
    int64_t        dos64_exec(const char *path, const char *command_line, const char *environment, uint64_t flags);
    /** Ends the program and stays resident, keeping @p keep_bytes of the image, or all of it with 0. */
    _Noreturn void dos64_keep_resident(int code, uint64_t keep_bytes);
    /** From a resident program's hook or service: unloads it once that returns, unhooking it at once. */
    int64_t        dos64_release_resident(void);
    /** The code of the last child, with its dos64_ending in bits 8 to 15. */
    int64_t        dos64_return_code(void);
    /** The exception that ended the last child, when it ended by one; DOS64_E_FILE_NOT_FOUND when it did not. */
    int64_t        dos64_last_fault(dos64_fault *fault);
    /** Sets a variable of the parent's environment, which it takes when the program ends; NULL removes it. */
    int64_t        dos64_parent_setenv(const char *name, const char *value);
    /** The variables children set with dos64_parent_setenv(), as NAME=value strings; a NULL buffer asks the size. */
    int64_t        dos64_environment_changes(char *buffer, size_t size);
    /** The program's PIB. */
    dos64_pib     *dos64_get_pib(void);
    /**
     * The base of the program's image or DLL that holds @p address, its size to @p size when not NULL, as unwinders
     * find their tables; a negated error cast to a pointer otherwise: use DOS64_FAILED().
     */
    void          *dos64_find_module(const void *address, size_t *size);
    int64_t        dos64_log(const char *tag, const char *text);
    /**
     * A new copy of the program's thread-local storage, for another thread: the array of block pointers to store at
     * GS:58h while that thread runs, or a negated error cast to a pointer; use DOS64_FAILED().
     */
    void          *dos64_thread_storage_create(void);
    /** Frees a copy of the program's thread-local storage, which no thread may be using. */
    int64_t        dos64_thread_storage_free(void *storage);
    /**
     * Maps a PE32+ image of the sapphire subsystem (5341h) into the program's address space, as SAPPHIRE loads a
     * .APP (D403). Returns the image base, with the entry point to @p entry when not NULL; a negated error cast to a
     * pointer otherwise: use DOS64_FAILED(). The image size is read from the PE header at the base.
     */
    void          *dos64_load_module(const char *path, void **entry);
    /** Drops one reference to a mapping dos64_load_module() made; the image is freed when the count reaches zero. */
    int64_t        dos64_unload_module(void *base);
    /** Installs a DOS64_HANDLER_* handler; returns the previous one. */
    int64_t        dos64_set_handler(int which, void *handler);
    /** Asks the user DOS's question about a critical error; returns the DOS64_CRITICAL_* answer, acting on none. */
    int64_t        dos64_critical_ask(const dos64_critical_error *error);
    /** BREAK: 1 on, 0 off, -1 to ask; returns the old setting. */
    int64_t        dos64_set_break(int setting);
    /** Reads a character from the console; DOS64_CONSOLE_ECHO echoes it. */
    int64_t        dos64_console_read(unsigned flags);
    /** 1 when a character is waiting, 0 otherwise. */
    int64_t        dos64_console_status(void);
    /** Writes to standard output. */
    int64_t        dos64_console_write(const void *buffer, size_t bytes);
    /** Reads an edited line, without its end; returns its length. */
    int64_t        dos64_console_line(char *buffer, size_t size);
    /**
     * Reads an edited line, without its end, whose template for F1, F3 and Delete is @p template_line instead of the
     * previous line, as a program gives INT 21h function 0Ah a line to edit; returns its length.
     */
    int64_t        dos64_console_line_template(char *buffer, size_t size, const char *template_line);
    /** Sets raw (DOS64_CONSOLE_RAW) or cooked mode; returns the old one. */
    int64_t        dos64_console_mode(unsigned mode);
    /** How the program's console text is encoded: DOS64_CONSOLE_UTF8 or _CODEPAGE, or -1 to ask; returns the old one.
     */
    int64_t        dos64_console_encoding(int encoding);
    /** 1 when the console carries out ANSI escape sequences (ANSI.SYS is loaded), 0 when it drops them. */
    int64_t        dos64_console_ansi(void);
    /** Discards waiting console input. */
    int64_t        dos64_console_flush(void);
    /** The colours of console text: sets them, or with -1 only asks; returns the old ones. */
    int64_t        dos64_console_attribute(int attribute);
    /** The lock keys (DOS64_KEY_*): sets them, or with -1 only asks; returns the shift state. */
    int64_t        dos64_keyboard_state(int locks);
    /** Puts a key (scan code << 8 | character) in the type-ahead buffer as if it had been typed. */
    int64_t        dos64_keyboard_stuff(unsigned key);
    /** Sets the keyboard's mode, a DOS64_KEYBOARD_MODE_* (raw, key events or normal), or asks (-1); returns the old. */
    int64_t        dos64_keyboard_raw(int mode);
    /**
     * Takes up to @p count key events of DOS64_KEYBOARD_MODE_KEYS, each a press or a release with its key word and
     * the shift state, waiting up to @p milliseconds for the first (0, or DOS64_KEYBOARD_WAIT); returns how many.
     */
    int64_t        dos64_keyboard_keys(dos64_key_event *events, size_t count, uint64_t milliseconds);
    /** Takes up to @p count key events raw mode queued: set 1 code, 0x80 for E0 keys, DOS64_KEYBOARD_RELEASED. */
    int64_t        dos64_keyboard_events(uint16_t *events, size_t count);
    /** The next key word typed, scan code << 8 | character, without waiting; DOS64_E_NOT_READY negated for none. */
    int64_t        dos64_keyboard_read(void);
    /** Sets the key repeat's rate (1 to 32) and delay (1 to 4), 0 keeping each; returns the old rate | delay << 8. */
    int64_t        dos64_keyboard_typematic(unsigned rate, unsigned delay);
    /** The keyboard's access aids' settings now, or with @p defaults non-zero AccessDOS's; sets the structure's size.
     */
    int64_t        dos64_access_get(dos64_access_settings *settings, int defaults);
    /**
     * The keyboard's secure mode, 1 on, 0 off, -1 to ask, as LOCK uses it: no restart with Ctrl+Alt+Del, no break and
     * no resident program's keyboard hooks, until it is turned off or the program ends. Returns the old setting.
     */
    int64_t        dos64_keyboard_secure(int on);
    /**
     * From a DOS64_HOOK_KEYBOARD hook, as an input method gives the characters it made of the keys it swallowed: puts
     * @p count key words in the type-ahead buffer after the key the hooks decide about, before those they have not
     * seen, without passing them to the hooks; returns how many it put, fewer when the buffer is full.
     */
    int64_t        dos64_keyboard_insert(const uint16_t *keys, size_t count);
    /** The shift state (DOS64_KEY_*) of the key DOS64_HOOK_KEYBOARD hooks decide about; outside them, the current. */
    int64_t        dos64_keyboard_key_shifts(void);
    /**
     * Shows @p count cells (character | attribute << 8) of overlay @p overlay, 0 or 1, over the screen from @p column
     * (or DOS64_OVERLAY_AT_CURSOR) and @p row, without changing what is under them, the cursor on cell @p cursor
     * (@p count after the last, -1 where it is); 0 cells remove the overlay. As an input method's conversion line.
     */
    int64_t        dos64_console_overlay(unsigned overlay, unsigned column, unsigned row, const uint16_t *cells,
                                         unsigned count, int cursor);
    /** Sets the keyboard's access aids, as the ACCESS program does. */
    int64_t        dos64_access_set(const dos64_access_settings *settings);
    /** A serial or parallel port's settings and status, by DOS64_PORT_* number. */
    int64_t        dos64_port_get(unsigned port, dos64_port_settings *settings);
    /** Sets a serial or parallel port up, as MODE COMn and MODE LPTn do. */
    int64_t        dos64_port_set(unsigned port, const dos64_port_settings *settings);
    /** Sends a break on a serial port for 1 to 10000 milliseconds. */
    int64_t        dos64_port_break(unsigned port, unsigned milliseconds);
    /** Opens a file with DOS64_OPEN_* flags; returns a handle. */
    int64_t        dos64_open(const char *path, unsigned flags, unsigned attributes);
    /** Creates or truncates a file, opened to read and write; returns a handle. */
    int64_t        dos64_create(const char *path, unsigned attributes);
    /** Closes a handle. */
    int64_t        dos64_close(int64_t handle);
    /** Returns the bytes read; 0 at the end. */
    int64_t        dos64_read(int64_t handle, void *buffer, size_t bytes);
    /** Returns the bytes written. */
    int64_t        dos64_write(int64_t handle, const void *buffer, size_t bytes);
    /** Moves the position, from a DOS64_SEEK_* origin; returns the new one. */
    int64_t        dos64_seek(int64_t handle, int64_t offset, int whence);
    /** Returns a new handle to the same file. */
    int64_t        dos64_duplicate(int64_t handle);
    /** Makes @p target refer to @p handle's file, closing it first. */
    int64_t        dos64_redirect(int64_t handle, int64_t target);
    /** Sets the size of the file to the current position. */
    int64_t        dos64_truncate(int64_t handle);
    /** Writes what is cached for the file. */
    int64_t        dos64_flush(int64_t handle);
    /** Describes an open file. */
    int64_t        dos64_handle_info(int64_t handle, dos64_file_info *info);
    int64_t        dos64_set_file_times(int64_t handle, const dos64_time *created, const dos64_time *modified,
                                        const dos64_time *accessed);
    /** How many times, and how many milliseconds apart, an open sharing modes refuse is tried again. */
    int64_t        dos64_sharing_retry(unsigned retries, unsigned pause);
    /** Locks (DOS64_LOCK_RANGE) or unlocks (DOS64_UNLOCK_RANGE) @p length bytes of an open file from @p start. */
    int64_t        dos64_lock(int64_t handle, uint64_t start, uint64_t length, int action);
    /** Starts a search; returns a search handle. */
    int64_t        dos64_find_first(const char *pattern, unsigned attributes, dos64_find_data *data);
    /** The next match of a search. */
    int64_t        dos64_find_next(int64_t search, dos64_find_data *data);
    /** Ends a search. */
    int64_t        dos64_find_close(int64_t search);
    /** Makes a directory. */
    int64_t        dos64_mkdir(const char *path);
    /** Removes an empty directory. */
    int64_t        dos64_rmdir(const char *path);
    /** Changes the current directory of the drive @p path names, or of the current one; as DOS's CHDIR, it does not
     *  change the current drive, which dos64_set_drive() does. */
    int64_t        dos64_chdir(const char *path);
    /** The current directory of a drive (0 for the current one, 1 for A:), as "C:\\DIR". */
    int64_t        dos64_getcwd(int drive, char *buffer, size_t size);
    /** Renames, or moves within a drive. */
    int64_t        dos64_rename(const char *from, const char *to);
    /** Deletes files; wildcards delete every match. */
    int64_t        dos64_delete(const char *path);
    /** Returns the attributes. */
    int64_t        dos64_get_attributes(const char *path);
    /** Sets the attributes. */
    int64_t        dos64_set_attributes(const char *path, unsigned attributes);
    /** Describes a file or directory. */
    int64_t        dos64_get_info(const char *path, dos64_file_info *info);
    /** Sets the times given; NULL leaves one alone. */
    int64_t        dos64_set_times(const char *path, const dos64_time *created, const dos64_time *modified,
                                   const dos64_time *accessed);
    /** The full, canonical long path. */
    int64_t        dos64_truename(const char *path, char *buffer, size_t size);
    /** The full path in 8.3 names. */
    int64_t        dos64_short_name(const char *path, char *buffer, size_t size);
    /** 1 when @p name matches @p pattern as a find matches names, with DOS's wildcards, else 0. */
    int64_t        dos64_match_name(const char *pattern, const char *name);
    /**
     * Expands the wildcards of a program's arguments, which COMMAND.COM leaves to programs, as MSVC's setargv does on
     * Windows: each argument after the program's name that has * or ? becomes the files it matches, in the order the
     * directory gives them, each with the argument's directory part before it; one that matches nothing stays as it
     * is. Arguments that begin with a character of @p switches (such as "-" or "/"), or NULL for none, are switches
     * and stay as they are, until one that is "--". The new list, ended by NULL, goes in @p expanded; returns its
     * count, or -1 when out of memory.
     */
    int            dos64_expand_arguments(int argc, char *argv[], const char *switches, char ***expanded);
    /** A new memory block with DOS64_MEMORY_* flags, or a negated error cast to a pointer; use DOS64_FAILED(). */
    void          *dos64_allocate(size_t bytes, unsigned flags);
    /** Frees a memory block. */
    int64_t        dos64_free(void *block);
    /** Resizes a memory block in place. */
    int64_t        dos64_resize(void *block, size_t bytes);
    /** The size of a block, or with NULL the memory free for programs. */
    int64_t        dos64_query(void *block);
    /** Shows a whole block of the program's own also at @p linear, below 4 GiB, for DOS programs. */
    int64_t        dos64_map_low(void *block, uint64_t linear);
    /** Removes the alias dos64_map_low made at @p linear. */
    int64_t        dos64_unmap_low(uint64_t linear);
    /** Takes @p pages pages from @p linear out of an alias, so that accesses there fault. */
    int64_t        dos64_unmap_low_pages(uint64_t linear, uint64_t pages);
    /** Shows @p pages pages of a block of the program's own, from @p address, also at @p linear, below 4 GiB. */
    int64_t        dos64_map_low_pages(void *address, uint64_t linear, uint64_t pages);
    /** Sets entry @p index of the caller's LDT, for DPMI clients. */
    int64_t        dos64_dpmi_set_descriptor(unsigned index, uint64_t descriptor);
    /** Reads entry @p index of the caller's LDT. */
    int64_t        dos64_dpmi_get_descriptor(unsigned index, uint64_t *descriptor);
    /** Runs a DPMI client natively from @p context until it stops; its registers and why come back in it. */
    int64_t        dos64_dpmi_run(dos64_dpmi_context *context);
    /** Local date and time. */
    int64_t        dos64_get_time(dos64_time *time);
    /** Sets the date and time. */
    int64_t        dos64_set_time(const dos64_time *time);
    /** Milliseconds since start-up. */
    int64_t        dos64_ticks(void);
    /** UTC now, in microseconds since 1970 (D255). */
    int64_t        dos64_get_utc(void);
    /** Sets the clock from UTC, in microseconds since 1970; the kernel keeps local time in TZ='s zone. */
    int64_t        dos64_set_utc(int64_t microseconds);
    /** The time zone and the local time in force now; set @p zone's size first. */
    int64_t        dos64_time_zone_info(dos64_time_zone *zone);
    /** A time in UTC and in local time, from either, as DOS64_CONVERT_* says (D257). */
    int64_t        dos64_convert_time(dos64_zone_time *time, unsigned how);
    /** Microseconds since start-up, on the clock of dos64_ticks(). */
    int64_t        dos64_microseconds(void);
    /** Waits. */
    int64_t        dos64_sleep(uint64_t milliseconds);
    /** A DOS64_IOCTL_* function on a handle. */
    int64_t        dos64_ioctl(int64_t handle, unsigned function, uint64_t argument);
    /** 1 when @p handle is the console, as IOCTL's device information says, else 0. */
    int            dos64_is_console(int64_t handle);
    /** The current drive, 0 for A:. */
    int64_t        dos64_get_drive(void);
    /** Makes a drive current, 0 for A:; returns the number of drive letters. */
    int64_t        dos64_set_drive(int drive);
    /** Describes a drive (0 for the current one, 1 for A:). */
    int64_t        dos64_get_drive_info(int drive, dos64_drive_info *info);
    /** A drive's or disk's model, as its device names itself, into @p model: DOS64_IOCTL_DISK_MODEL. */
    int64_t        dos64_get_disk_model(int drive, char *model, size_t size);
    /** Sets a volume label. */
    int64_t        dos64_set_label(int drive, const char *label);
    /**
     * The table of contents of the disc in CD drive @p drive, 1 for A:, read again from the disc; the program sets its
     * size first. With the dos64_cd_ functions after it, a CD's audio, as MSCDEX's audio requests gave it (D267).
     */
    int64_t        dos64_cd_get_toc(int drive, dos64_cd_toc *toc);
    /** Plays @p sectors from sector @p first, 75 a second, MSF 00:02:00 being sector 0, stopping what played. */
    int64_t        dos64_cd_play(int drive, uint32_t first, uint32_t sectors);
    /** Stops playing, forgetting where it was. */
    int64_t        dos64_cd_stop(int drive);
    /** Pauses, keeping where it was. */
    int64_t        dos64_cd_pause(int drive);
    /** Plays on from where it paused. */
    int64_t        dos64_cd_resume(int drive);
    /** What the drive plays, and where; the program sets the structure's size first. */
    int64_t        dos64_cd_get_status(int drive, dos64_cd_audio_status *status);
    /** Each channel's volume, 0 to 255. */
    int64_t        dos64_cd_set_volume(int drive, unsigned left, unsigned right);
    /** A single floppy drive's letter: 1 for A:, 2 for B:; @p letter 0 asks, 1 or 2 sets it without asking (D268). */
    int64_t        dos64_floppy_letter(unsigned letter);
    /** The time the computer switches itself on, set by each program under a name: DOS64_WAKE_* (D270). */
    int64_t        dos64_wake(int operation, const char *name, dos64_time *time);
    /** Makes a drive (1 for A:) a SUBST drive for the directory @p path. */
    int64_t        dos64_subst(int drive, const char *path);
    /** Ends a SUBST drive (1 for A:). */
    int64_t        dos64_unsubst(int drive);
    /** The directory a SUBST drive (1 for A:) stands for, as "C:\\DIR". */
    int64_t        dos64_subst_path(int drive, char *buffer, size_t size);
    /** APPEND's directories and DOS64_APPEND_* flags; NULL keeps the directories. */
    int64_t        dos64_set_append(const char *directories, unsigned flags);
    /** APPEND's directories into @p buffer (or NULL); returns its flags. */
    int64_t        dos64_get_append(char *buffer, size_t size);
    /** Sets how a drive (1 for A:) keeps the files deleted on it. */
    int64_t        dos64_set_protection(int drive, const dos64_delete_protection *protection);
    /** A drive's delete protection. */
    int64_t        dos64_get_protection(int drive, dos64_delete_protection *protection);
    /** Deletes the files a drive's Delete Sentry keeps; returns how many. */
    int64_t        dos64_purge_sentry(int drive);
    /** A file's or directory's password level (DOS64_PASSWORD_*), 0 without a password. */
    int64_t        dos64_password_get(const char *path);
    /**
     * Gives a file or directory @p password with @p level, or removes its password with level 0; a NULL @p password
     * changes the level of the one it has. One it has already is given after its name, "NAME;OLD", or as the global
     * password.
     */
    int64_t        dos64_password_set(const char *path, const char *password, unsigned level);
    /** DR-DOS's system security: whether it is on, the secured drives closed, and the security directory. */
    int64_t        dos64_security_get(dos64_security_info *info);
    /** Which key @p key is, DOS64_SECURITY_USER or DOS64_SECURITY_MASTER, opening the disks it is the Master Key of. */
    int64_t        dos64_security_key(const char *key);
    /** Sets the security directory, which holds USER.SYS, LOGIN.TXT and LOGIN.ERR. */
    int64_t        dos64_security_directory(const char *path);
    /** Turns security on or changes its keys, or with a NULL @p new_master turns it off, @p master being its key. */
    int64_t        dos64_security_set(const char *master, const char *new_master, const char *new_user);
    /** The volume the firmware started the loader from, which holds LOADER.INI (D262). */
    int64_t        dos64_loader_volume(dos64_loader_volume_info *volume);
    /** Sets the global password, tried for every file and directory; NULL removes it. */
    int64_t        dos64_password_global(const char *password);
    /** Sends a drive's requests (1 for A:) to drive @p to, as ASSIGN does; 0 ends that. */
    int64_t        dos64_assign(int drive, int to);
    /** The drive a drive (1 for A:) is assigned to, 1 for A:, or 0. */
    int64_t        dos64_assigned(int drive);
    /** Joins a drive (1 for A:) to the empty directory @p path of another drive, as JOIN does. */
    int64_t        dos64_join(int drive, const char *path);
    /** Ends a drive's join (1 for A:). */
    int64_t        dos64_unjoin(int drive);
    /** The directory a joined drive (1 for A:) is, as "C:\\MNT". */
    int64_t        dos64_join_path(int drive, char *buffer, size_t size);
    /** XDF's view of the floppy drives: 1 on, 0 off, -1 to ask; returns the old setting (D228). */
    int64_t        dos64_xdf(int setting);
    /**
     * Attaches the drive "X:" or the device "\\DEV\\name" to the remote file system driver @p fsd, giving it @p size
     * bytes of @p data, or detaches it, with DOS64_FS_ATTACH or DOS64_FS_DETACH, as OS/2's DosFSAttach (D392).
     */
    int64_t        dos64_fs_attach(const char *device, const char *fsd, const void *data, size_t size, int flag);
    /** What a drive or device is and which file system driver has it, by name or by ordinal (DOS64_FSAIL_*). */
    int64_t dos64_fs_query_attach(const char *device, unsigned ordinal, unsigned level, dos64_fs_attach_info *info);
    /**
     * Sends @p function to a file system driver, routed by @p method (DOS64_FSCTL_*): the open file @p handle, the
     * path @p route or the driver's name @p route, as OS/2's DosFSCtl. The lengths are the bytes given in, and the
     * bytes returned out; either may be NULL.
     */
    int64_t dos64_fs_ctl(void *data, uint32_t data_size, uint32_t *data_length, void *parameters,
                         uint32_t parameters_size, uint32_t *parameters_length, uint32_t function, const char *route,
                         int64_t handle, uint32_t method);
    /** Reads a UEFI variable; returns its size. */
    int64_t dos64_uefi_get_variable(const char *name, const dos64_guid *vendor, uint32_t *attributes, void *buffer,
                                    size_t size);
    /** Writes a UEFI variable; a size of 0 deletes it. */
    int64_t dos64_uefi_set_variable(const char *name, const dos64_guid *vendor, uint32_t attributes, const void *buffer,
                                    size_t size);
    /** Steps through the UEFI variables. */
    int64_t dos64_uefi_next_variable(char *name, size_t size, dos64_guid *vendor);
    /** Restarts the computer. */
    int64_t dos64_reboot(void);
    /** Turns the computer off. */
    int64_t dos64_power_off(void);
    /** How the kernel saves power while programs wait (DOS64_POWER_*), or with -1 only asks; returns the old one. */
    int64_t dos64_power_setting(int setting);
    /** The power setting, the processor's idle time, the AC adapter and the batteries. */
    int64_t dos64_get_power_status(dos64_power_status *status);
    /** The power timers: @p old gets them, and @p timers, when not NULL, replaces them; seconds, 0 for never. */
    int64_t dos64_set_power_timers(const dos64_power_timers *timers, dos64_power_timers *old);
    /** What CONFIG.SYS set, in as much of @p info as its size field, set by the caller, says. */
    int64_t dos64_get_config_info(dos64_config_info *info);
    /** The computer's name, CONFIG.SYS's HOSTNAME or DOS64, in @p name, of @p size bytes; returns its length. */
    int64_t dos64_get_host_name(char *name, size_t size);
    /** Loads a driver into the kernel, with @p arguments or none for NULL, as DEVICE= does; DEVLOAD uses it. */
    int64_t dos64_load_driver(const char *path, const char *arguments);
    /** Loads a program stopped at its entry, for debugging; its registers go to @p registers. Returns its PIB. */
    int64_t dos64_debug_load(const char *path, const char *command_line, dos64_debug_registers *registers);
    /** Runs the program being debugged until it stops or ends; returns the DOS64_DEBUG_EVENT_* in @p event. */
    int64_t dos64_debug_run(dos64_debug_registers *registers, uint64_t flags, dos64_debug_event *event);
    /** Reads memory of any program, as far as it is mapped; returns the bytes read. */
    int64_t dos64_debug_read(uint64_t address, void *buffer, uint64_t bytes);
    /** Writes memory of any program, read-only code included; returns the bytes written. */
    int64_t dos64_debug_write(uint64_t address, const void *buffer, uint64_t bytes);
    /** Ends the program being debugged. */
    int64_t dos64_debug_end(void);
    /** Reads (@p write 0) or writes an I/O port of 1, 2 or 4 bytes; returns the value read. */
    int64_t dos64_debug_port(uint16_t port, unsigned bytes, uint32_t value, int write);
    /** Sets watchpoint @p index (0 to 3) of the program being debugged to a DOS64_WATCH_* on @p bytes at @p address. */
    int64_t dos64_debug_watch(unsigned index, uint64_t address, unsigned bytes, unsigned kind);
    /** Module @p index of the program being debugged: the program, then its DLLs in the order they were loaded. */
    int64_t dos64_debug_module(uint64_t index, dos64_module_info *info);
    /** Reads (@p write 0) or writes the x87, SSE, AVX and AVX-512 registers of the program being debugged. */
    int64_t dos64_debug_vector_registers(dos64_debug_vectors *vectors, int write);
    /** How much memory there is, how much is free, and what uses the rest. */
    int64_t dos64_get_memory_info(dos64_memory_info *info);
    /** Region @p index of the firmware's memory map; DOS64_E_NO_MORE_FILES past the last. */
    int64_t dos64_get_memory_map(uint64_t index, dos64_memory_range *range);
    /** Run @p index of contiguous free memory; DOS64_E_NO_MORE_FILES past the last. */
    int64_t dos64_get_free_memory(uint64_t index, dos64_memory_range *range);
    /** Module @p index of what is loaded; DOS64_E_NO_MORE_FILES past the last. */
    int64_t dos64_get_module_info(uint64_t index, dos64_module_info *info);
    /** Block @p index of program memory; DOS64_E_NO_MORE_FILES past the last. */
    int64_t dos64_get_memory_block(uint64_t index, dos64_memory_block *block);
    /** The disk buffers: how many there are, their memory and what they hold. */
    int64_t dos64_get_buffer_info(dos64_buffer_info *info);
    /** Disk @p index and its sectors in the disk buffers; DOS64_E_NO_MORE_FILES past the last. */
    int64_t dos64_get_buffer_disk(uint64_t index, dos64_buffer_disk *disk);
    /** Changes the disk cache's settings that are set in @p settings, and gives them all back (D189). */
    int64_t dos64_set_buffers(dos64_buffer_settings *settings);
    /** How the cache keeps disk @p index's sectors, DOS64_CACHE_*, or -1 to ask; returns the old mode. */
    int64_t dos64_buffer_mode(uint64_t index, int mode);
    /**
     * Where an open file's data is on its drive: its runs of sectors from run @p first, from 0, at most @p max in
     * @p extents; returns how many, fewer than @p max when they end (D195).
     */
    int64_t dos64_get_file_extents(int64_t handle, uint64_t first, dos64_extent *extents, uint32_t max);
    /** Writes what waits to be written; with DOS64_BUFFER_EMPTY forgets every sector too. */
    int64_t dos64_commit_buffers(unsigned flags);
    /** Gives DOS64 what DOS programs get in the VDM, with @p count memory control blocks; the VDM calls it. */
    int64_t dos64_set_vdm_memory(const dos64_vdm_memory *memory, const dos64_vdm_block *blocks, uint64_t count);
    /** What the VDM last measured for MEM; DOS64_E_NOT_READY when it never did. */
    int64_t dos64_get_vdm_memory(dos64_vdm_memory *memory);
    /** Memory control block @p index the VDM last measured; DOS64_E_NO_MORE_FILES past the last. */
    int64_t dos64_get_vdm_memory_block(uint64_t index, dos64_vdm_block *block);
    /** Hooks a DOS64_HOOK_* event; returns a hook id. */
    int64_t dos64_hook(int event, void *callback, void *context);
    /** Removes a hook. */
    int64_t dos64_unhook(int64_t hook);
    /** Offers a multiplex service. */
    int64_t dos64_service_add(const char *name, void *callback, void *context);
    /** Withdraws a multiplex service. */
    int64_t dos64_service_remove(const char *name);
    /** Calls a multiplex service. */
    int64_t dos64_service_call(const char *name, uint64_t function, uint64_t argument);
    /** The current video mode. */
    int64_t dos64_video_get_mode(dos64_video_mode *mode);
    /** Sets a video mode; DOS64_VIDEO_KEEP keeps the screen. */
    int64_t dos64_video_set_mode(unsigned mode, unsigned flags);
    /** Describes a video mode. */
    int64_t dos64_video_mode_info(unsigned mode, dos64_video_mode *info);
    /** The next video mode there is, after -1 for the first. */
    int64_t dos64_video_next_mode(int64_t after);
    /** Rows of the 80-column text mode: 25, 43 or 50. */
    int64_t dos64_video_text_rows(unsigned rows);
    /** Moves the cursor of a page. */
    int64_t dos64_video_set_cursor(unsigned row, unsigned column, unsigned page);
    /** Sets the cursor's scan lines, or hides it. */
    int64_t dos64_video_cursor_shape(unsigned first, unsigned last, int hidden);
    /** Shows a page of the text mode. */
    int64_t dos64_video_set_page(unsigned page);
    /** Scrolls a window up, or down with negative lines; 0 clears it. */
    int64_t dos64_video_scroll(const dos64_rect *window, int lines, unsigned attribute);
    /** Reads characters and attributes. */
    int64_t dos64_video_read_cells(unsigned row, unsigned column, uint16_t *cells, size_t count);
    /** Writes characters and attributes. */
    int64_t dos64_video_write_cells(unsigned row, unsigned column, const uint16_t *cells, size_t count);
    /** Writes a character @p count times at the cursor; -1 keeps the attributes. */
    int64_t dos64_video_write_char(unsigned character, int attribute, size_t count);
    /** Writes a character and moves on, as the BIOS teletype did. */
    int64_t dos64_video_teletype(unsigned character, unsigned colour);
    /** Writes a string with DOS64_STRING_* flags. */
    int64_t dos64_video_write_string(unsigned row, unsigned column, const void *text, size_t length, unsigned attribute,
                                     unsigned flags);
    /** Sets a pixel; DOS64_PIXEL_XOR combines it. */
    int64_t dos64_video_set_pixel(unsigned x, unsigned y, uint32_t colour, unsigned flags);
    /** A pixel's colour. */
    int64_t dos64_video_get_pixel(unsigned x, unsigned y);
    /** Sets DAC entries. */
    int64_t dos64_video_set_dac(unsigned first, unsigned count, const dos64_rgb *colours);
    /** Reads DAC entries. */
    int64_t dos64_video_get_dac(unsigned first, unsigned count, dos64_rgb *colours);
    /** Sets the 16 palette registers and the border. */
    int64_t dos64_video_set_palette(const uint8_t registers[17]);
    /** Reads the 16 palette registers and the border. */
    int64_t dos64_video_get_palette(uint8_t registers[17]);
    /** The display's EDID, up to @p size bytes of it, as the firmware gave it; its whole size, 0 when there is none. */
    int64_t dos64_video_edid(uint8_t *buffer, size_t size);
    /** 1 for blinking text, 0 for bright backgrounds. */
    int64_t dos64_video_blink(int blink);
    /** Replaces characters of the text mode's font. */
    int64_t dos64_video_load_font(unsigned height, unsigned first, unsigned count, const uint8_t *bitmaps);
    /** Reads the 256 characters of the 8- or 16-line font. */
    int64_t dos64_video_get_font(unsigned height, uint8_t *bitmaps);
    /** Maps the screen's cells or pixels into the program. */
    int64_t dos64_video_map_screen(dos64_video_map *map);
    /** Shows what changed in mapped memory now. */
    int64_t dos64_video_present(const dos64_rect *area);
    /** Waits for the display's next frame. */
    int64_t dos64_video_wait_retrace(void);
    /** The display's refresh rate in millihertz; how it is known, DOS64_REFRESH_*, in @p source when not NULL. */
    int64_t dos64_video_refresh_rate(unsigned *source);
    /** Saves (1) or restores (0) the video state. */
    int64_t dos64_video_save_restore(dos64_video_state *state, int save);
    /** The cursor of a text page; also its shape, first scan line << 8 | last, when @p shape is not NULL. */
    int64_t dos64_video_get_cursor(unsigned page, unsigned *row, unsigned *column, unsigned *shape);

    /** Resets the mouse (INT 33h AX=0000h): its buttons, or 0 when there is no mouse. */
    int64_t dos64_mouse_reset(void);
    /** Resets the mouse driver's state as dos64_mouse_reset() does, without the hardware (INT 33h AX=0021h). */
    int64_t dos64_mouse_soft_reset(void);
    /** Shows the mouse cursor, once as many times as it was hidden. */
    int64_t dos64_mouse_show(void);
    /** Hides the mouse cursor. */
    int64_t dos64_mouse_hide(void);
    /** Where the pointer is, the buttons down, and the wheel's steps since the last call. */
    int64_t dos64_mouse_get_status(dos64_mouse_status *status);
    /** Moves the pointer. */
    int64_t dos64_mouse_set_position(int x, int y);
    /** A button's presses since the last call (0 left, 1 right, 2 middle, 3 and 4), or the wheel's steps for -1. */
    int64_t dos64_mouse_presses(int button, dos64_mouse_count *count);
    /** A button's releases since the last call. */
    int64_t dos64_mouse_releases(int button, dos64_mouse_count *count);
    /** Where the pointer may go across. */
    int64_t dos64_mouse_range_x(int minimum, int maximum);
    /** Where the pointer may go down. */
    int64_t dos64_mouse_range_y(int minimum, int maximum);
    /** The graphics cursor: its hot spot, and 16 rows of the screen mask then 16 of the cursor mask. */
    int64_t dos64_mouse_graphics_cursor(int hot_x, int hot_y, const uint16_t masks[32]);
    /** The text cursor: DOS64_MOUSE_SOFTWARE with its screen and cursor masks, or DOS64_MOUSE_HARDWARE's scan lines. */
    int64_t dos64_mouse_text_cursor(unsigned type, unsigned first, unsigned second);
    /** The mickeys moved since the last call. */
    int64_t dos64_mouse_mickeys(int32_t *x, int32_t *y);
    /** Calls @p handler for the DOS64_MOUSE_* conditions of @p mask; NULL removes it. */
    int64_t dos64_mouse_handler(unsigned mask, uint64_t (*handler)(void *, uint64_t, uint64_t, uint64_t),
                                void    *context);
    /** The mickeys for 8 pixels across and down. */
    int64_t dos64_mouse_ratio(int x, int y);
    /** An area that hides the cursor until it is shown again. */
    int64_t dos64_mouse_exclude(int left, int top, int right, int bottom);
    /** The speed in mickeys a second above which movement counts twice. */
    int64_t dos64_mouse_double_speed(unsigned threshold);
    /** The bytes dos64_mouse_save() needs. */
    int64_t dos64_mouse_state_size(void);
    /** Saves the mouse's state. */
    int64_t dos64_mouse_save(void *buffer);
    /** Puts back a state dos64_mouse_save() saved. */
    int64_t dos64_mouse_restore(const void *buffer);
    /** The sensitivity across, down and of the double speed threshold, 1 to 100, 50 normal. */
    int64_t dos64_mouse_set_sensitivity(unsigned x, unsigned y, unsigned threshold);
    /** Reads the sensitivity. */
    int64_t dos64_mouse_get_sensitivity(dos64_mouse_sensitivity *sensitivity);
    /** Stops (0) or starts again (1) following the mouse. */
    int64_t dos64_mouse_enable(int enabled);
    /** What the mouse is, and the virtual screen. */
    int64_t dos64_mouse_get_info(dos64_mouse_info *info);
    /** An alternate handler for the Shift, Ctrl and Alt keys of @p mask (DOS64_MOUSE_ALT_*), or none with NULL. */
    int64_t dos64_mouse_alt_handler(unsigned mask, uint64_t (*handler)(void *, uint64_t, uint64_t, uint64_t),
                                    void    *context);
    /** The alternate handler of @p mask's keys: 1, or 0 without one. */
    int64_t dos64_mouse_get_alt_handler(unsigned mask, dos64_mouse_alternate *handler);
    /** How often a PS/2 mouse reports: 0 none, 1 30, 2 50, 3 100, 4 200 a second, as INT 33h AX=001Ch. */
    int64_t dos64_mouse_rate(unsigned rate);
    /** The cursor's visibility counter and hot spot. */
    int64_t dos64_mouse_get_cursor(dos64_mouse_cursor *cursor);
    /** Where the pointer may go, and the virtual screen's most. */
    int64_t dos64_mouse_get_ranges(dos64_mouse_ranges *ranges);
    /** Loads the acceleration profiles, or DOS64's with NULL, and chooses one, 1 to 4 (D272). */
    int64_t dos64_mouse_set_profiles(const dos64_mouse_profiles *profiles, unsigned active);
    /** The acceleration profiles; returns the one in use. */
    int64_t dos64_mouse_get_profiles(dos64_mouse_profiles *profiles);
    /** Chooses acceleration profile 1 to 4, or with 0 only asks; returns the one in use. */
    int64_t dos64_mouse_profile(unsigned profile);

    /** A graphics tablet's pen's last report; returns how many tablets there are (D350). */
    int64_t dos64_pen_state(dos64_pen *pen);
    /** The pens' reports since the last call, oldest first, at most @p count; returns how many (D350). */
    int64_t dos64_pen_read(dos64_pen *pens, unsigned count);

    /** Network interface @p index, from 0 (D129). */
    int64_t dos64_net_interface_info(unsigned index, dos64_net_interface *info);
    /** Sends an ICMP echo request and waits for what answers it (D129). */
    int64_t dos64_net_ping(dos64_net_echo *echo);
    /** The IPv4 addresses of a host name, from DNS, or of a dotted address (D129). */
    int64_t dos64_net_resolve(const char *name, uint32_t *addresses, size_t count);
    /** Connects a share to a drive letter, disconnects one, and describes them (D131). */
    int64_t dos64_net_map(const dos64_net_use *use);
    int64_t dos64_net_unmap(unsigned drive, int force);
    int64_t dos64_net_mapping(unsigned index, dos64_net_use_info *info);
    /** Disconnects network printer @p printer, 1 for LPT1, which NET USE LPTn: connected (D266). */
    int64_t dos64_net_unmap_printer(unsigned printer);
    /** A network printer's print jobs, DOS64_PRINTER_*: @p printer 1 for LPT1, or 0 for all (D266). */
    int64_t dos64_net_printer(unsigned printer, unsigned operation, uint64_t value, uint64_t length);
    /** Logs on and off the network, tells who is logged on, and reads a server's clock (D131). */
    int64_t dos64_net_logon(const dos64_net_use *logon);
    int64_t dos64_net_logoff(int force);
    int64_t dos64_net_who(dos64_net_use *logon);
    int64_t dos64_net_server_time(const char *server, uint64_t *filetime);
    /** A server's shares, as NET VIEW lists them: how many it has. */
    int64_t dos64_net_view(const dos64_net_use *server, dos64_net_share *shares, size_t count);
    /** Changes a password on a server, as NET PASSWORD does. */
    int64_t dos64_net_change_password(const dos64_net_password *change);
    /** Gives an interface's DHCP lease back, or gets a new one (DOS64_DHCP_*). */
    int64_t dos64_net_dhcp(unsigned index, int action);

    /// Wi-Fi (D289, D290, D291): the wireless cards, each from index 0, apart from the network interfaces.
    /** Describes Wi-Fi interface @p index: DOS64_E_NO_MORE_FILES past the last. */
    int64_t dos64_wifi_interface_info(unsigned index, dos64_wifi_interface *info);
    /** Starts a scan of every channel of Wi-Fi interface @p index, and returns at once. */
    int64_t dos64_wifi_scan(unsigned index);
    /** 1 while Wi-Fi interface @p index scans, 0 when it does not. */
    int64_t dos64_wifi_scanning(unsigned index);
    /** The networks Wi-Fi interface @p index heard, the strongest first: how many there are. */
    int64_t dos64_wifi_networks(unsigned index, dos64_wifi_network *networks, size_t count);
    /** Joins a network with Wi-Fi interface @p index, and returns at once: dos64_wifi_state_info follows it. */
    int64_t dos64_wifi_join(unsigned index, const dos64_wifi_join_request *request);
    /** Leaves the network Wi-Fi interface @p index joined, or is joining. */
    int64_t dos64_wifi_leave(unsigned index);
    /** The state of Wi-Fi interface @p index's connection, and the network joined. */
    int64_t dos64_wifi_state_info(unsigned index, dos64_wifi_state *state);

    /// Joysticks and gamepads (D349): a negated DOS64_E_* code on failure, DOS64_E_NO_MORE_FILES past the last.
    /** What joystick @p index is: its axes, hats and buttons. */
    int64_t dos64_joystick_get_info(unsigned index, dos64_joystick_info *info);
    /** Joystick @p index's axes, calibrated and raw, hats and buttons. */
    int64_t dos64_joystick_get_state(unsigned index, dos64_joystick_state *state);
    /** The calibration joystick @p index uses. */
    int64_t dos64_joystick_get_calibration(unsigned index, dos64_joystick_calibration *calibration);
    /** Sets the calibration of every joystick of the calibration's vendor and product, until DOS64 restarts. */
    int64_t dos64_joystick_set_calibration(const dos64_joystick_calibration *calibration);

    /// Bluetooth (D358): the controllers, each from index 0; DOS64_E_NO_MORE_FILES past the last.
    /** Describes Bluetooth controller @p index. */
    int64_t dos64_bluetooth_controller_info(unsigned index, dos64_bluetooth_controller *info);
    /** Turns Bluetooth controller @p index on, @p on not 0, or off, and returns once it is done. */
    int64_t dos64_bluetooth_power(unsigned index, int on);
    /** Starts a scan of about @p seconds (0 for the default) with Bluetooth controller @p index; returns at once. */
    int64_t dos64_bluetooth_scan(unsigned index, unsigned seconds);
    /** 1 while Bluetooth controller @p index scans, 0 when it does not. */
    int64_t dos64_bluetooth_scanning(unsigned index);
    /**
     * The devices Bluetooth controller @p index heard, the strongest first, then those paired with it that it did not
     * hear: how many there are.
     */
    int64_t dos64_bluetooth_devices(unsigned index, dos64_bluetooth_device *devices, size_t count);
    /** Starts pairing @p device with Bluetooth controller @p index (DOS64_BLUETOOTH_PAIR_*); returns at once. */
    int64_t dos64_bluetooth_pair(unsigned index, const dos64_bluetooth_address *device, unsigned flags);
    /** The pairing's state on Bluetooth controller @p index, after taking the user's @p answer and @p passkey. */
    int64_t dos64_bluetooth_pairing_info(unsigned index, dos64_bluetooth_pairing *pairing, unsigned answer,
                                         uint32_t passkey);
    /** Forgets @p device, paired with Bluetooth controller @p index, and its keys. */
    int64_t dos64_bluetooth_forget(unsigned index, const dos64_bluetooth_address *device);
    /** Connects @p device, paired with Bluetooth controller @p index, encrypted with its keys; returns at once. */
    int64_t dos64_bluetooth_connect(unsigned index, const dos64_bluetooth_address *device);
    /** Disconnects @p device from Bluetooth controller @p index. */
    int64_t dos64_bluetooth_disconnect(unsigned index, const dos64_bluetooth_address *device);
    /**
     * Makes Bluetooth controller @p index visible for @p seconds, 0 ending it (DOS64_BLUETOOTH_PAIR_INTERACTIVE to
     * answer the pairings devices start); returns at once.
     */
    int64_t dos64_bluetooth_visible(unsigned index, unsigned seconds, unsigned flags);
    /** The seconds Bluetooth controller @p index stays visible, 0 when it is not. */
    int64_t dos64_bluetooth_visible_time(unsigned index);

    /// Sockets (D130): a negated DOS64_E_* code on failure, as every call.
    int64_t dos64_socket(int type);
    int64_t dos64_connect(int64_t socket, uint32_t address, uint16_t port);
    int64_t dos64_bind(int64_t socket, uint16_t port);
    int64_t dos64_listen(int64_t socket, unsigned backlog);
    int64_t dos64_accept(int64_t socket, dos64_net_peer *peer);
    int64_t dos64_send(int64_t socket, const void *buffer, size_t length);
    int64_t dos64_receive(int64_t socket, void *buffer, size_t length);
    int64_t dos64_peek(int64_t socket, void *buffer, size_t length);
    int64_t dos64_send_to(int64_t socket, const void *buffer, size_t length, uint32_t address, uint16_t port);
    int64_t dos64_receive_from(int64_t socket, void *buffer, size_t length, dos64_net_peer *from);
    int64_t dos64_shutdown(int64_t socket);
    int64_t dos64_close_socket(int64_t socket);
    int64_t dos64_set_socket_option(int64_t socket, int option, uint32_t value);
    int64_t dos64_poll(dos64_net_poll *sockets, size_t count, uint32_t milliseconds);
    int64_t dos64_socket_info(int64_t socket, dos64_net_socket_info *info);

    /** Packet channels (D132): raw Ethernet frames under an address of the channel's own. */
    int64_t dos64_packet_open(unsigned index, dos64_net_packet_info *info);
    int64_t dos64_packet_close(int64_t channel);
    int64_t dos64_packet_send(int64_t channel, const void *frame, size_t length);
    int64_t dos64_packet_receive(int64_t channel, void *buffer, size_t size);

    /// Audio (D163): devices, and the program's streams on them.
    int64_t dos64_audio_info(unsigned index, dos64_audio_device_info *info);
    /** Opens a stream on device @p device, -1 for the default one; returns its number. */
    int64_t dos64_audio_open(int device, const dos64_audio_format *format);
    int64_t dos64_audio_write(int64_t stream, const void *data, size_t bytes);
    int64_t dos64_audio_read(int64_t stream, void *buffer, size_t bytes);
    int64_t dos64_audio_get_status(int64_t stream, dos64_audio_status *status);
    int64_t dos64_audio_close(int64_t stream, unsigned flags);
    int64_t dos64_audio_set_option(int64_t stream, int option, uint32_t value);
    /** A volume control: left | right << 8, each 0 to 100. */
    int64_t dos64_audio_get_volume(unsigned device, unsigned control);
    int64_t dos64_audio_set_volume(unsigned device, unsigned control, unsigned left, unsigned right);
    /** The machine's hardware, each from index 0: DOS64_E_NO_MORE_FILES past the last (D174). */
    int64_t dos64_get_pci_function(unsigned index, dos64_pci_function *info);
    int64_t dos64_get_usb_device(unsigned index, dos64_usb_device_info *info);
    int64_t dos64_get_acpi_device(unsigned index, dos64_acpi_device_info *info);
    /** The SMBIOS entry point, and the structure table into @p table, as much as fits; returns the table's bytes. */
    int64_t dos64_get_smbios(dos64_smbios_info *info, void *table, size_t size);
    /** ACPI table @p index, and its bytes into @p table, as many as fit; returns its length. */
    int64_t dos64_get_acpi_table(unsigned index, dos64_acpi_table_info *info, void *table, size_t size);
    /** PCI function @p index's configuration space and BARs. */
    int64_t dos64_get_pci_config(unsigned index, dos64_pci_config *config);
    /** The default device to play or record on (DOS64_AUDIO_DEFAULT_*), and choosing it. */
    int64_t dos64_audio_get_default(unsigned which);
    int64_t dos64_audio_set_default(unsigned which, unsigned device);
    /** Sounds the PC speaker and the default device at @p hz for @p milliseconds, without waiting; 0 Hz silences. */
    int64_t dos64_beep(unsigned hz, unsigned milliseconds);

    /**
     * Country @p country's information and tables in code page @p codepage, 0 for the current country and for the
     * country's own code page; returns the country.
     */
    int64_t dos64_get_country(unsigned country, unsigned codepage, dos64_country_info *info);
    /** Makes @p country the current country; needs NLSFUNC. */
    int64_t dos64_set_country(unsigned country);
    /** The active code page; the system code page, COUNTRY='s, goes to @p system when not NULL. */
    int64_t dos64_get_codepage(unsigned *system);
    /** Makes @p codepage the active code page; needs NLSFUNC unless @p flags has DOS64_NLS_SELECT_DEVICE. */
    int64_t dos64_set_codepage(unsigned codepage, unsigned flags);
    /**
     * Installs NLSFUNC with a country file, or with COUNTRY='s for "", or only asks with NULL; returns 1 when it was
     * installed already.
     */
    int64_t dos64_nlsfunc(const char *country_file);
    /** The code pages the current country has data for, @p count of them at most; returns how many there are. */
    int64_t dos64_get_codepages(uint16_t *codepages, size_t count);
    /** Gives the console a font of @p height rows, 16 or 8, for @p codepage, or forgets its fonts with NULL. */
    int64_t dos64_prepare_font(unsigned codepage, unsigned height, const uint8_t *glyphs);
    /** The code pages the console has fonts for so far, @p count of them at most; returns how many there are. */
    int64_t dos64_get_font_codepages(uint16_t *codepages, size_t count);
    /** Installs a keyboard layout, a record of KEYBOARD.SYS, as KEYB does. */
    int64_t dos64_keyb_install(const void *layout, size_t bytes);
    /** The keyboard layout. */
    int64_t dos64_keyb_get_info(dos64_keyb_info *info);
    /** Uses the US layout with 0, or the installed one with 1, as Ctrl+Alt+F1 and Ctrl+Alt+F2 do. */
    int64_t dos64_keyb_select(int installed);
    /** The DBCS lead byte table of @p country in @p codepage, as INT 21h AX=6507h; returns its bytes. */
    int64_t dos64_get_dbcs_table(unsigned country, unsigned codepage, uint8_t *table, size_t size);

    /**
     * DOS64's version, major << 16 | minor << 8 | patch, as DOS64_RELEASE makes it; the DOS version programs see goes
     * to @p dos_version when not NULL.
     */
    int64_t dos64_version(unsigned *dos_version);

    /**
     * The errno value of a DOS64 error code, negated as syscalls return it or not: what the C++ library's std::errc
     * and ported programs that report errors through errno need (errors.c).
     */
    int dos64_to_errno(int64_t result);

    /// Names and paths, without a syscall (names.c).

    /**
     * Compares two strings without regard to case, as DOS compares names: ASCII letters are compared in upper case,
     * other bytes as they are. Returns less than, equal to or greater than 0, as strcmp() does.
     */
    int dos64_stricmp(const char *a, const char *b);
    /** dos64_stricmp() on at most @p count bytes. */
    int dos64_strnicmp(const char *a, const char *b, size_t count);

#define DOS64_DRIVE_MAX     3    ///< "C:", with its terminator.
#define DOS64_DIRECTORY_MAX 260  ///< The longest directory part, with its final separator and terminator.
#define DOS64_NAME_MAX      256  ///< The longest name or extension, with its terminator.

    /** A path's parts, as dos64_split_path() gives them and dos64_make_path() joins them; each may be empty. */
    typedef struct
    {
        char drive[DOS64_DRIVE_MAX];          ///< "C:".
        char directory[DOS64_DIRECTORY_MAX];  ///< "\\DOS64\\", with its final separator, or "" for the current one.
        char name[DOS64_NAME_MAX];            ///< "COMMAND".
        char extension[DOS64_NAME_MAX];       ///< ".COM", with its dot.
    } dos64_path_parts;

    /**
     * Splits @p path into its drive, directory, name and extension, as DOS compilers' fnsplit() and _splitpath() did.
     * '\\' and '/' both separate directories. The extension is the last dot of the last part and what follows it;
     * "." and ".." are names. Parts too long for their fields are cut short. Returns @p parts.
     */
    dos64_path_parts *dos64_split_path(const char *path, dos64_path_parts *parts);

    /**
     * Joins @p parts into @p buffer (@p size bytes), adding the ':', the final '\\' of the directory and the
     * extension's '.' when they are missing. Returns the path's length, or -DOS64_E_BUFFER_TOO_SMALL with @p buffer
     * left empty.
     */
    int64_t dos64_make_path(const dos64_path_parts *parts, char *buffer, size_t size);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SDK_DOS64_H
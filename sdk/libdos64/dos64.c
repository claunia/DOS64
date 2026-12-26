// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64.c
 * @brief libdos64: a typed wrapper for each DOS64 syscall.
 *
 * The wrappers are generated from one table, so that each passes its arguments in the order the kernel documents in
 * <dos64/syscalls.h>.
 */

#include <dos64.h>

_Noreturn void dos64_exit(int code)
{
    dos64_syscall(DOS64_SYS_EXIT, (uint64_t)(code), 0, 0, 0, 0, 0);
    __builtin_unreachable();
}

int64_t dos64_exec(const char *path, const char *command_line, const char *environment, uint64_t flags)
{
    return dos64_syscall(DOS64_SYS_EXEC, (uint64_t)(path), (uint64_t)(command_line), (uint64_t)(environment),
                         (uint64_t)(flags), 0, 0);
}

int64_t dos64_release_resident(void) { return dos64_syscall(DOS64_SYS_RELEASE_RESIDENT, 0, 0, 0, 0, 0, 0); }

_Noreturn void dos64_keep_resident(int code, uint64_t keep_bytes)
{
    dos64_syscall(DOS64_SYS_KEEP_RESIDENT, (uint64_t)(code), (uint64_t)(keep_bytes), 0, 0, 0, 0);
    __builtin_unreachable();
}

int64_t dos64_return_code(void) { return dos64_syscall(DOS64_SYS_RETURN_CODE, 0, 0, 0, 0, 0, 0); }

int64_t dos64_last_fault(dos64_fault *fault)
{ return dos64_syscall(DOS64_SYS_LAST_FAULT, (uint64_t)(fault), 0, 0, 0, 0, 0); }

int64_t dos64_parent_setenv(const char *name, const char *value)
{ return dos64_syscall(DOS64_SYS_PARENT_SETENV, (uint64_t)(name), (uint64_t)(value), 0, 0, 0, 0); }

int64_t dos64_environment_changes(char *buffer, size_t size)
{ return dos64_syscall(DOS64_SYS_ENVIRONMENT_CHANGES, (uint64_t)(buffer), (uint64_t)(size), 0, 0, 0, 0); }

dos64_pib *dos64_get_pib(void) { return (dos64_pib *)dos64_syscall(DOS64_SYS_GET_PIB, 0, 0, 0, 0, 0, 0); }

void *dos64_find_module(const void *address, size_t *size)
{
    dos64_result r = dos64_syscall2(DOS64_SYS_FIND_MODULE, (uint64_t)address, 0, 0, 0, 0, 0);

    if(size && r.value >= 0) *size = (size_t)r.second;

    return (void *)r.value;
}

int64_t dos64_log(const char *tag, const char *text)
{ return dos64_syscall(DOS64_SYS_LOG, (uint64_t)(tag), (uint64_t)(text), 0, 0, 0, 0); }

void *dos64_thread_storage_create(void) { return (void *)dos64_syscall(DOS64_SYS_TLS_CREATE, 0, 0, 0, 0, 0, 0); }

int64_t dos64_thread_storage_free(void *storage)
{ return dos64_syscall(DOS64_SYS_TLS_FREE, (uint64_t)(storage), 0, 0, 0, 0, 0); }

void *dos64_load_module(const char *path, void **entry)
{
    dos64_result r = dos64_syscall2(DOS64_SYS_LOAD_MODULE, (uint64_t)path, 0, 0, 0, 0, 0);

    if(entry && r.value >= 0) *entry = (void *)r.second;

    return (void *)r.value;
}

int64_t dos64_unload_module(void *base)
{ return dos64_syscall(DOS64_SYS_UNLOAD_MODULE, (uint64_t)base, 0, 0, 0, 0, 0); }

int64_t dos64_set_handler(int which, void *handler)
{ return dos64_syscall(DOS64_SYS_SET_HANDLER, (uint64_t)(which), (uint64_t)(handler), 0, 0, 0, 0); }

int64_t dos64_critical_ask(const dos64_critical_error *error)
{ return dos64_syscall(DOS64_SYS_CRITICAL_ASK, (uint64_t)(error), 0, 0, 0, 0, 0); }

int64_t dos64_set_break(int setting) { return dos64_syscall(DOS64_SYS_BREAK, (uint64_t)(setting), 0, 0, 0, 0, 0); }

int64_t dos64_console_read(unsigned flags)
{ return dos64_syscall(DOS64_SYS_CONSOLE_READ, (uint64_t)(flags), 0, 0, 0, 0, 0); }

int64_t dos64_console_status(void) { return dos64_syscall(DOS64_SYS_CONSOLE_STATUS, 0, 0, 0, 0, 0, 0); }

int64_t dos64_console_write(const void *buffer, size_t bytes)
{ return dos64_syscall(DOS64_SYS_CONSOLE_WRITE, (uint64_t)(buffer), (uint64_t)(bytes), 0, 0, 0, 0); }

int64_t dos64_console_line(char *buffer, size_t size)
{ return dos64_syscall(DOS64_SYS_CONSOLE_LINE, (uint64_t)(buffer), (uint64_t)(size), 0, 0, 0, 0); }

int64_t dos64_console_line_template(char *buffer, size_t size, const char *template_line)
{
    return dos64_syscall(DOS64_SYS_CONSOLE_LINE, (uint64_t)(buffer), (uint64_t)(size), (uint64_t)template_line, 0, 0,
                         0);
}

int64_t dos64_console_mode(unsigned mode)
{ return dos64_syscall(DOS64_SYS_CONSOLE_MODE, (uint64_t)(mode), 0, 0, 0, 0, 0); }

int64_t dos64_console_encoding(int encoding)
{ return dos64_syscall(DOS64_SYS_CONSOLE_ENCODING, (uint64_t)(int64_t)encoding, 0, 0, 0, 0, 0); }

int64_t dos64_console_ansi(void) { return dos64_syscall(DOS64_SYS_CONSOLE_ANSI, 0, 0, 0, 0, 0, 0); }

int64_t dos64_console_flush(void) { return dos64_syscall(DOS64_SYS_CONSOLE_FLUSH, 0, 0, 0, 0, 0, 0); }

int64_t dos64_keyboard_state(int locks)
{ return dos64_syscall(DOS64_SYS_KEYBOARD_STATE, (uint64_t)(int64_t)locks, 0, 0, 0, 0, 0); }

int64_t dos64_keyboard_stuff(unsigned key) { return dos64_syscall(DOS64_SYS_KEYBOARD_STUFF, key, 0, 0, 0, 0, 0); }

int64_t dos64_keyboard_raw(int mode)
{ return dos64_syscall(DOS64_SYS_KEYBOARD_RAW, (uint64_t)(int64_t)mode, 0, 0, 0, 0, 0); }

int64_t dos64_keyboard_events(uint16_t *events, size_t count)
{ return dos64_syscall(DOS64_SYS_KEYBOARD_EVENTS, (uint64_t)events, count, 0, 0, 0, 0); }

int64_t dos64_get_utc(void) { return dos64_syscall(DOS64_SYS_GET_UTC, 0, 0, 0, 0, 0, 0); }

int64_t dos64_set_utc(int64_t microseconds)
{ return dos64_syscall(DOS64_SYS_SET_UTC, (uint64_t)microseconds, 0, 0, 0, 0, 0); }

int64_t dos64_time_zone_info(dos64_time_zone *zone)
{ return dos64_syscall(DOS64_SYS_TIME_ZONE, (uint64_t)zone, 0, 0, 0, 0, 0); }

int64_t dos64_convert_time(dos64_zone_time *time, unsigned how)
{ return dos64_syscall(DOS64_SYS_CONVERT_TIME, (uint64_t)time, how, 0, 0, 0, 0); }

int64_t dos64_keyboard_keys(dos64_key_event *events, size_t count, uint64_t milliseconds)
{ return dos64_syscall(DOS64_SYS_KEYBOARD_KEYS, (uint64_t)events, count, milliseconds, 0, 0, 0); }

int64_t dos64_keyboard_read(void) { return dos64_syscall(DOS64_SYS_KEYBOARD_READ, 0, 0, 0, 0, 0, 0); }

int64_t dos64_keyboard_typematic(unsigned rate, unsigned delay)
{ return dos64_syscall(DOS64_SYS_KEYBOARD_TYPEMATIC, rate, delay, 0, 0, 0, 0); }

int64_t dos64_access_get(dos64_access_settings *settings, int defaults)
{
    settings->size = sizeof(*settings);
    return dos64_syscall(DOS64_SYS_ACCESS_GET, (uint64_t)settings, defaults != 0, 0, 0, 0, 0);
}

int64_t dos64_keyboard_secure(int on)
{ return dos64_syscall(DOS64_SYS_KEYBOARD_SECURE, (uint64_t)(int64_t)on, 0, 0, 0, 0, 0); }

int64_t dos64_keyboard_insert(const uint16_t *keys, size_t count)
{ return dos64_syscall(DOS64_SYS_KEYBOARD_INSERT, (uint64_t)keys, count, 0, 0, 0, 0); }

int64_t dos64_keyboard_key_shifts(void) { return dos64_syscall(DOS64_SYS_KEYBOARD_KEY_SHIFTS, 0, 0, 0, 0, 0, 0); }

int64_t dos64_console_overlay(unsigned overlay, unsigned column, unsigned row, const uint16_t *cells, unsigned count,
                              int cursor)
{
    return dos64_syscall(DOS64_SYS_CONSOLE_OVERLAY, overlay, column, row, (uint64_t)cells, count,
                         (uint64_t)(int64_t)cursor);
}

int64_t dos64_access_set(const dos64_access_settings *settings)
{ return dos64_syscall(DOS64_SYS_ACCESS_SET, (uint64_t)settings, 0, 0, 0, 0, 0); }

int64_t dos64_port_get(unsigned port, dos64_port_settings *settings)
{ return dos64_syscall(DOS64_SYS_PORT_GET, port, (uint64_t)settings, 0, 0, 0, 0); }

int64_t dos64_port_set(unsigned port, const dos64_port_settings *settings)
{ return dos64_syscall(DOS64_SYS_PORT_SET, port, (uint64_t)settings, 0, 0, 0, 0); }

int64_t dos64_port_break(unsigned port, unsigned milliseconds)
{ return dos64_syscall(DOS64_SYS_PORT_BREAK, port, milliseconds, 0, 0, 0, 0); }

int64_t dos64_console_attribute(int attribute)
{ return dos64_syscall(DOS64_SYS_CONSOLE_ATTRIBUTE, (uint64_t)(int64_t)attribute, 0, 0, 0, 0, 0); }

int64_t dos64_open(const char *path, unsigned flags, unsigned attributes)
{ return dos64_syscall(DOS64_SYS_OPEN, (uint64_t)(path), (uint64_t)(flags), (uint64_t)(attributes), 0, 0, 0); }

int64_t dos64_create(const char *path, unsigned attributes)
{ return dos64_syscall(DOS64_SYS_CREATE, (uint64_t)(path), (uint64_t)(attributes), 0, 0, 0, 0); }

int64_t dos64_close(int64_t handle) { return dos64_syscall(DOS64_SYS_CLOSE, (uint64_t)(handle), 0, 0, 0, 0, 0); }

int64_t dos64_read(int64_t handle, void *buffer, size_t bytes)
{ return dos64_syscall(DOS64_SYS_READ, (uint64_t)(handle), (uint64_t)(buffer), (uint64_t)(bytes), 0, 0, 0); }

int64_t dos64_write(int64_t handle, const void *buffer, size_t bytes)
{ return dos64_syscall(DOS64_SYS_WRITE, (uint64_t)(handle), (uint64_t)(buffer), (uint64_t)(bytes), 0, 0, 0); }

int64_t dos64_seek(int64_t handle, int64_t offset, int whence)
{ return dos64_syscall(DOS64_SYS_SEEK, (uint64_t)(handle), (uint64_t)(offset), (uint64_t)(whence), 0, 0, 0); }

int64_t dos64_duplicate(int64_t handle)
{ return dos64_syscall(DOS64_SYS_DUPLICATE, (uint64_t)(handle), 0, 0, 0, 0, 0); }

int64_t dos64_redirect(int64_t handle, int64_t target)
{ return dos64_syscall(DOS64_SYS_REDIRECT, (uint64_t)(handle), (uint64_t)(target), 0, 0, 0, 0); }

int64_t dos64_truncate(int64_t handle) { return dos64_syscall(DOS64_SYS_TRUNCATE, (uint64_t)(handle), 0, 0, 0, 0, 0); }

int64_t dos64_flush(int64_t handle) { return dos64_syscall(DOS64_SYS_FLUSH, (uint64_t)(handle), 0, 0, 0, 0, 0); }

int64_t dos64_handle_info(int64_t handle, dos64_file_info *info)
{ return dos64_syscall(DOS64_SYS_FILE_INFO, (uint64_t)(handle), (uint64_t)(info), 0, 0, 0, 0); }

int64_t dos64_set_file_times(int64_t handle, const dos64_time *created, const dos64_time *modified,
                             const dos64_time *accessed)
{
    return dos64_syscall(DOS64_SYS_SET_FILE_TIMES, (uint64_t)(handle), (uint64_t)(created), (uint64_t)(modified),
                         (uint64_t)(accessed), 0, 0);
}

int64_t dos64_sharing_retry(unsigned retries, unsigned pause)
{ return dos64_syscall(DOS64_SYS_SHARING_RETRY, (uint64_t)retries, (uint64_t)pause, 0, 0, 0, 0); }

int64_t dos64_lock(int64_t handle, uint64_t start, uint64_t length, int action)
{ return dos64_syscall(DOS64_SYS_LOCK, (uint64_t)handle, start, length, (uint64_t)(int64_t)action, 0, 0); }

int64_t dos64_find_first(const char *pattern, unsigned attributes, dos64_find_data *data)
{ return dos64_syscall(DOS64_SYS_FIND_FIRST, (uint64_t)(pattern), (uint64_t)(attributes), (uint64_t)(data), 0, 0, 0); }

int64_t dos64_find_next(int64_t search, dos64_find_data *data)
{ return dos64_syscall(DOS64_SYS_FIND_NEXT, (uint64_t)(search), (uint64_t)(data), 0, 0, 0, 0); }

int64_t dos64_find_close(int64_t search)
{ return dos64_syscall(DOS64_SYS_FIND_CLOSE, (uint64_t)(search), 0, 0, 0, 0, 0); }

int64_t dos64_mkdir(const char *path) { return dos64_syscall(DOS64_SYS_MKDIR, (uint64_t)(path), 0, 0, 0, 0, 0); }

int64_t dos64_rmdir(const char *path) { return dos64_syscall(DOS64_SYS_RMDIR, (uint64_t)(path), 0, 0, 0, 0, 0); }

int64_t dos64_chdir(const char *path) { return dos64_syscall(DOS64_SYS_CHDIR, (uint64_t)(path), 0, 0, 0, 0, 0); }

int64_t dos64_getcwd(int drive, char *buffer, size_t size)
{ return dos64_syscall(DOS64_SYS_GETCWD, (uint64_t)(drive), (uint64_t)(buffer), (uint64_t)(size), 0, 0, 0); }

int64_t dos64_rename(const char *from, const char *to)
{ return dos64_syscall(DOS64_SYS_RENAME, (uint64_t)(from), (uint64_t)(to), 0, 0, 0, 0); }

int64_t dos64_delete(const char *path) { return dos64_syscall(DOS64_SYS_DELETE, (uint64_t)(path), 0, 0, 0, 0, 0); }

int64_t dos64_get_attributes(const char *path)
{ return dos64_syscall(DOS64_SYS_GET_ATTRIBUTES, (uint64_t)(path), 0, 0, 0, 0, 0); }

int64_t dos64_set_attributes(const char *path, unsigned attributes)
{ return dos64_syscall(DOS64_SYS_SET_ATTRIBUTES, (uint64_t)(path), (uint64_t)(attributes), 0, 0, 0, 0); }

int64_t dos64_get_info(const char *path, dos64_file_info *info)
{ return dos64_syscall(DOS64_SYS_GET_INFO, (uint64_t)(path), (uint64_t)(info), 0, 0, 0, 0); }

int64_t dos64_set_times(const char *path, const dos64_time *created, const dos64_time *modified,
                        const dos64_time *accessed)
{
    return dos64_syscall(DOS64_SYS_SET_TIMES, (uint64_t)(path), (uint64_t)(created), (uint64_t)(modified),
                         (uint64_t)(accessed), 0, 0);
}

int64_t dos64_truename(const char *path, char *buffer, size_t size)
{ return dos64_syscall(DOS64_SYS_TRUENAME, (uint64_t)(path), (uint64_t)(buffer), (uint64_t)(size), 0, 0, 0); }

int64_t dos64_short_name(const char *path, char *buffer, size_t size)
{ return dos64_syscall(DOS64_SYS_SHORT_NAME, (uint64_t)(path), (uint64_t)(buffer), (uint64_t)(size), 0, 0, 0); }

int64_t dos64_match_name(const char *pattern, const char *name)
{ return dos64_syscall(DOS64_SYS_MATCH_NAME, (uint64_t)(pattern), (uint64_t)(name), 0, 0, 0, 0); }

void *dos64_allocate(size_t bytes, unsigned flags)
{ return (void *)dos64_syscall(DOS64_SYS_ALLOCATE, (uint64_t)(bytes), (uint64_t)(flags), 0, 0, 0, 0); }

int64_t dos64_free(void *block) { return dos64_syscall(DOS64_SYS_FREE, (uint64_t)(block), 0, 0, 0, 0, 0); }

int64_t dos64_resize(void *block, size_t bytes)
{ return dos64_syscall(DOS64_SYS_RESIZE, (uint64_t)(block), (uint64_t)(bytes), 0, 0, 0, 0); }

int64_t dos64_query(void *block) { return dos64_syscall(DOS64_SYS_QUERY, (uint64_t)(block), 0, 0, 0, 0, 0); }

int64_t dos64_map_low(void *block, uint64_t linear)
{ return dos64_syscall(DOS64_SYS_MAP_LOW, (uint64_t)(block), linear, 0, 0, 0, 0); }

int64_t dos64_unmap_low(uint64_t linear) { return dos64_syscall(DOS64_SYS_UNMAP_LOW, linear, 0, 0, 0, 0, 0); }

int64_t dos64_unmap_low_pages(uint64_t linear, uint64_t pages)
{ return dos64_syscall(DOS64_SYS_UNMAP_LOW_PAGES, linear, pages, 0, 0, 0, 0); }

int64_t dos64_map_low_pages(void *address, uint64_t linear, uint64_t pages)
{ return dos64_syscall(DOS64_SYS_MAP_LOW_PAGES, (uint64_t)(address), linear, pages, 0, 0, 0); }

int64_t dos64_dpmi_set_descriptor(unsigned index, uint64_t descriptor)
{ return dos64_syscall(DOS64_SYS_DPMI_SET_DESCRIPTOR, index, descriptor, 0, 0, 0, 0); }

int64_t dos64_dpmi_get_descriptor(unsigned index, uint64_t *descriptor)
{ return dos64_syscall(DOS64_SYS_DPMI_GET_DESCRIPTOR, index, (uint64_t)(descriptor), 0, 0, 0, 0); }

int64_t dos64_dpmi_run(dos64_dpmi_context *context)
{ return dos64_syscall(DOS64_SYS_DPMI_RUN, (uint64_t)(context), 0, 0, 0, 0, 0); }

int64_t dos64_get_time(dos64_time *time) { return dos64_syscall(DOS64_SYS_GET_TIME, (uint64_t)(time), 0, 0, 0, 0, 0); }

int64_t dos64_set_time(const dos64_time *time)
{ return dos64_syscall(DOS64_SYS_SET_TIME, (uint64_t)(time), 0, 0, 0, 0, 0); }

int64_t dos64_ticks(void) { return dos64_syscall(DOS64_SYS_TICKS, 0, 0, 0, 0, 0, 0); }

int64_t dos64_microseconds(void) { return dos64_syscall(DOS64_SYS_MICROSECONDS, 0, 0, 0, 0, 0, 0); }

int64_t dos64_sleep(uint64_t milliseconds)
{ return dos64_syscall(DOS64_SYS_SLEEP, (uint64_t)(milliseconds), 0, 0, 0, 0, 0); }

int64_t dos64_ioctl(int64_t handle, unsigned function, uint64_t argument)
{ return dos64_syscall(DOS64_SYS_IOCTL, (uint64_t)(handle), (uint64_t)(function), (uint64_t)(argument), 0, 0, 0); }

int dos64_is_console(int64_t handle)
{
    const int64_t info = dos64_ioctl(handle, DOS64_IOCTL_GET_INFO, 0);

    // For files the bits hold the drive number instead.
    return info >= 0 && (info & DOS64_DEVICE_CHAR) && (info & (DOS64_DEVICE_STDIN | DOS64_DEVICE_STDOUT));
}

int64_t dos64_get_drive(void) { return dos64_syscall(DOS64_SYS_GET_DRIVE, 0, 0, 0, 0, 0, 0); }

int64_t dos64_set_drive(int drive) { return dos64_syscall(DOS64_SYS_SET_DRIVE, (uint64_t)(drive), 0, 0, 0, 0, 0); }

int64_t dos64_get_drive_info(int drive, dos64_drive_info *info)
{ return dos64_syscall(DOS64_SYS_DRIVE_INFO, (uint64_t)(drive), (uint64_t)(info), 0, 0, 0, 0); }

int64_t dos64_set_label(int drive, const char *label)
{ return dos64_syscall(DOS64_SYS_SET_LABEL, (uint64_t)(drive), (uint64_t)(label), 0, 0, 0, 0); }

int64_t dos64_cd_get_toc(int drive, dos64_cd_toc *toc)
{ return dos64_syscall(DOS64_SYS_CD_AUDIO, (uint64_t)(int64_t)drive, DOS64_CD_TOC, (uint64_t)toc, 0, 0, 0); }

int64_t dos64_cd_play(int drive, uint32_t first, uint32_t sectors)
{ return dos64_syscall(DOS64_SYS_CD_AUDIO, (uint64_t)(int64_t)drive, DOS64_CD_PLAY, first, sectors, 0, 0); }

int64_t dos64_cd_stop(int drive)
{ return dos64_syscall(DOS64_SYS_CD_AUDIO, (uint64_t)(int64_t)drive, DOS64_CD_STOP, 0, 0, 0, 0); }

int64_t dos64_cd_pause(int drive)
{ return dos64_syscall(DOS64_SYS_CD_AUDIO, (uint64_t)(int64_t)drive, DOS64_CD_PAUSE, 0, 0, 0, 0); }

int64_t dos64_cd_resume(int drive)
{ return dos64_syscall(DOS64_SYS_CD_AUDIO, (uint64_t)(int64_t)drive, DOS64_CD_RESUME, 0, 0, 0, 0); }

int64_t dos64_cd_get_status(int drive, dos64_cd_audio_status *status)
{ return dos64_syscall(DOS64_SYS_CD_AUDIO, (uint64_t)(int64_t)drive, DOS64_CD_STATUS, (uint64_t)status, 0, 0, 0); }

int64_t dos64_cd_set_volume(int drive, unsigned left, unsigned right)
{
    return dos64_syscall(DOS64_SYS_CD_AUDIO, (uint64_t)(int64_t)drive, DOS64_CD_VOLUME,
                         (left & 0xFF) | (right & 0xFF) << 8, 0, 0, 0);
}

int64_t dos64_floppy_letter(unsigned letter) { return dos64_syscall(DOS64_SYS_FLOPPY_LETTER, letter, 0, 0, 0, 0, 0); }

int64_t dos64_wake(int operation, const char *name, dos64_time *time)
{ return dos64_syscall(DOS64_SYS_WAKE, (uint64_t)operation, (uint64_t)name, (uint64_t)time, 0, 0, 0); }

int64_t dos64_subst(int drive, const char *path)
{ return dos64_syscall(DOS64_SYS_SUBST, (uint64_t)(drive), (uint64_t)(path), 0, 0, 0, 0); }

int64_t dos64_unsubst(int drive) { return dos64_syscall(DOS64_SYS_UNSUBST, (uint64_t)(drive), 0, 0, 0, 0, 0); }

int64_t dos64_subst_path(int drive, char *buffer, size_t size)
{ return dos64_syscall(DOS64_SYS_SUBST_PATH, (uint64_t)(drive), (uint64_t)(buffer), (uint64_t)(size), 0, 0, 0); }

int64_t dos64_set_append(const char *directories, unsigned flags)
{ return dos64_syscall(DOS64_SYS_SET_APPEND, (uint64_t)(directories), flags, 0, 0, 0, 0); }

int64_t dos64_get_append(char *buffer, size_t size)
{ return dos64_syscall(DOS64_SYS_GET_APPEND, (uint64_t)(buffer), (uint64_t)(size), 0, 0, 0, 0); }

int64_t dos64_set_protection(int drive, const dos64_delete_protection *protection)
{ return dos64_syscall(DOS64_SYS_SET_PROTECTION, (uint64_t)drive, (uint64_t)protection, 0, 0, 0, 0); }

int64_t dos64_get_protection(int drive, dos64_delete_protection *protection)
{ return dos64_syscall(DOS64_SYS_GET_PROTECTION, (uint64_t)drive, (uint64_t)protection, 0, 0, 0, 0); }

int64_t dos64_purge_sentry(int drive) { return dos64_syscall(DOS64_SYS_PURGE_SENTRY, (uint64_t)drive, 0, 0, 0, 0, 0); }

int64_t dos64_password_get(const char *path)
{ return dos64_syscall(DOS64_SYS_PASSWORD_GET, (uint64_t)path, 0, 0, 0, 0, 0); }

int64_t dos64_password_set(const char *path, const char *password, unsigned level)
{ return dos64_syscall(DOS64_SYS_PASSWORD_SET, (uint64_t)path, (uint64_t)password, level, 0, 0, 0); }

int64_t dos64_security_get(dos64_security_info *info)
{ return dos64_syscall(DOS64_SYS_SECURITY_GET, (uint64_t)info, 0, 0, 0, 0, 0); }

int64_t dos64_security_key(const char *key)
{ return dos64_syscall(DOS64_SYS_SECURITY_KEY, (uint64_t)key, 0, 0, 0, 0, 0); }

int64_t dos64_security_directory(const char *path)
{ return dos64_syscall(DOS64_SYS_SECURITY_DIRECTORY, (uint64_t)path, 0, 0, 0, 0, 0); }

int64_t dos64_security_set(const char *master, const char *new_master, const char *new_user)
{ return dos64_syscall(DOS64_SYS_SECURITY_SET, (uint64_t)master, (uint64_t)new_master, (uint64_t)new_user, 0, 0, 0); }

int64_t dos64_loader_volume(dos64_loader_volume_info *volume)
{ return dos64_syscall(DOS64_SYS_LOADER_VOLUME, (uint64_t)volume, 0, 0, 0, 0, 0); }

int64_t dos64_password_global(const char *password)
{ return dos64_syscall(DOS64_SYS_PASSWORD_GLOBAL, (uint64_t)password, 0, 0, 0, 0, 0); }

int64_t dos64_assign(int drive, int to)
{ return dos64_syscall(DOS64_SYS_ASSIGN, (uint64_t)(drive), (uint64_t)(to), 0, 0, 0, 0); }

int64_t dos64_assigned(int drive) { return dos64_syscall(DOS64_SYS_ASSIGNED, (uint64_t)(drive), 0, 0, 0, 0, 0); }

int64_t dos64_join(int drive, const char *path)
{ return dos64_syscall(DOS64_SYS_JOIN, (uint64_t)(drive), (uint64_t)(path), 0, 0, 0, 0); }

int64_t dos64_unjoin(int drive) { return dos64_syscall(DOS64_SYS_UNJOIN, (uint64_t)(drive), 0, 0, 0, 0, 0); }

int64_t dos64_join_path(int drive, char *buffer, size_t size)
{ return dos64_syscall(DOS64_SYS_JOIN_PATH, (uint64_t)(drive), (uint64_t)(buffer), (uint64_t)(size), 0, 0, 0); }

int64_t dos64_xdf(int setting) { return dos64_syscall(DOS64_SYS_XDF, (uint64_t)(int64_t)(setting), 0, 0, 0, 0, 0); }

int64_t dos64_fs_attach(const char *device, const char *fsd, const void *data, size_t size, int flag)
{
    return dos64_syscall(DOS64_SYS_FS_ATTACH, (uint64_t)(device), (uint64_t)(fsd), (uint64_t)(data), (uint64_t)(size),
                         (uint64_t)(int64_t)(flag), 0);
}

int64_t dos64_fs_query_attach(const char *device, unsigned ordinal, unsigned level, dos64_fs_attach_info *info)
{
    return dos64_syscall(DOS64_SYS_FS_QUERY_ATTACH, (uint64_t)(device), (uint64_t)(ordinal), (uint64_t)(level),
                         (uint64_t)(info), 0, 0);
}

int64_t dos64_fs_ctl(void *data, uint32_t data_size, uint32_t *data_length, void *parameters, uint32_t parameters_size,
                     uint32_t *parameters_length, uint32_t function, const char *route, int64_t handle, uint32_t method)
{
    dos64_fs_ctl_request request = {.size              = sizeof(request),
                                    .function          = function,
                                    .method            = method,
                                    .handle            = handle,
                                    .route             = route,
                                    .parameters        = parameters,
                                    .parameters_size   = parameters_size,
                                    .parameters_length = parameters_length ? *parameters_length : 0,
                                    .data              = data,
                                    .data_size         = data_size,
                                    .data_length       = data_length ? *data_length : 0};
    int64_t              result  = dos64_syscall(DOS64_SYS_FS_CTL, (uint64_t)(&request), 0, 0, 0, 0, 0);

    if(parameters_length) *parameters_length = request.parameters_length;
    if(data_length) *data_length = request.data_length;

    return result;
}

int64_t dos64_uefi_get_variable(const char *name, const dos64_guid *vendor, uint32_t *attributes, void *buffer,
                                size_t size)
{
    // The call takes the buffer and its size; the variable's attributes come back in RDX.
    dos64_result result = dos64_syscall2(DOS64_SYS_UEFI_GET_VARIABLE, (uint64_t)(name), (uint64_t)(vendor),
                                         (uint64_t)(buffer), (uint64_t)(size), 0, 0);

    if(attributes && result.value >= 0) *attributes = (uint32_t)result.second;

    return result.value;
}

int64_t dos64_uefi_set_variable(const char *name, const dos64_guid *vendor, uint32_t attributes, const void *buffer,
                                size_t size)
{
    return dos64_syscall(DOS64_SYS_UEFI_SET_VARIABLE, (uint64_t)(name), (uint64_t)(vendor), (uint64_t)(attributes),
                         (uint64_t)(buffer), (uint64_t)(size), 0);
}

int64_t dos64_uefi_next_variable(char *name, size_t size, dos64_guid *vendor)
{ return dos64_syscall(DOS64_SYS_UEFI_NEXT_VARIABLE, (uint64_t)(name), (uint64_t)(size), (uint64_t)(vendor), 0, 0, 0); }

int64_t dos64_reboot(void) { return dos64_syscall(DOS64_SYS_REBOOT, 0, 0, 0, 0, 0, 0); }

int64_t dos64_power_off(void) { return dos64_syscall(DOS64_SYS_POWER_OFF, 0, 0, 0, 0, 0, 0); }

int64_t dos64_power_setting(int setting)
{ return dos64_syscall(DOS64_SYS_POWER_SETTING, (uint64_t)setting, 0, 0, 0, 0, 0); }

int64_t dos64_get_power_status(dos64_power_status *status)
{ return dos64_syscall(DOS64_SYS_POWER_STATUS, (uintptr_t)status, 0, 0, 0, 0, 0); }

int64_t dos64_set_power_timers(const dos64_power_timers *timers, dos64_power_timers *old)
{ return dos64_syscall(DOS64_SYS_POWER_TIMERS, (uintptr_t)timers, (uintptr_t)old, 0, 0, 0, 0); }

int64_t dos64_get_config_info(dos64_config_info *info)
{ return dos64_syscall(DOS64_SYS_CONFIG_INFO, (uintptr_t)info, 0, 0, 0, 0, 0); }

int64_t dos64_get_host_name(char *name, size_t size)
{ return dos64_syscall(DOS64_SYS_HOST_NAME, (uintptr_t)name, size, 0, 0, 0, 0); }

int64_t dos64_load_driver(const char *path, const char *arguments)
{ return dos64_syscall(DOS64_SYS_LOAD_DRIVER, (uintptr_t)path, (uintptr_t)arguments, 0, 0, 0, 0); }

int64_t dos64_debug_load(const char *path, const char *command_line, dos64_debug_registers *registers)
{ return dos64_syscall(DOS64_SYS_DEBUG_LOAD, (uint64_t)path, (uint64_t)command_line, (uint64_t)registers, 0, 0, 0); }

int64_t dos64_debug_run(dos64_debug_registers *registers, uint64_t flags, dos64_debug_event *event)
{ return dos64_syscall(DOS64_SYS_DEBUG_RUN, (uint64_t)registers, flags, (uint64_t)event, 0, 0, 0); }

int64_t dos64_debug_read(uint64_t address, void *buffer, uint64_t bytes)
{ return dos64_syscall(DOS64_SYS_DEBUG_READ, address, (uint64_t)buffer, bytes, 0, 0, 0); }

int64_t dos64_debug_write(uint64_t address, const void *buffer, uint64_t bytes)
{ return dos64_syscall(DOS64_SYS_DEBUG_WRITE, address, (uint64_t)buffer, bytes, 0, 0, 0); }

int64_t dos64_debug_end(void) { return dos64_syscall(DOS64_SYS_DEBUG_END, 0, 0, 0, 0, 0, 0); }

int64_t dos64_debug_port(uint16_t port, unsigned bytes, uint32_t value, int write)
{ return dos64_syscall(DOS64_SYS_DEBUG_PORT, port, bytes, value, (uint64_t)write, 0, 0); }

int64_t dos64_debug_watch(unsigned index, uint64_t address, unsigned bytes, unsigned kind)
{ return dos64_syscall(DOS64_SYS_DEBUG_WATCH, index, address, bytes, kind, 0, 0); }

int64_t dos64_debug_module(uint64_t index, dos64_module_info *info)
{ return dos64_syscall(DOS64_SYS_DEBUG_MODULE, index, (uint64_t)info, 0, 0, 0, 0); }

int64_t dos64_debug_vector_registers(dos64_debug_vectors *vectors, int write)
{ return dos64_syscall(DOS64_SYS_DEBUG_VECTORS, (uint64_t)vectors, (uint64_t)write, 0, 0, 0, 0); }

int64_t dos64_get_memory_info(dos64_memory_info *info)
{ return dos64_syscall(DOS64_SYS_MEMORY_INFO, (uint64_t)(info), 0, 0, 0, 0, 0); }

int64_t dos64_get_memory_map(uint64_t index, dos64_memory_range *range)
{ return dos64_syscall(DOS64_SYS_MEMORY_MAP, index, (uint64_t)(range), 0, 0, 0, 0); }

int64_t dos64_get_free_memory(uint64_t index, dos64_memory_range *range)
{ return dos64_syscall(DOS64_SYS_FREE_MEMORY, index, (uint64_t)(range), 0, 0, 0, 0); }

int64_t dos64_get_module_info(uint64_t index, dos64_module_info *info)
{ return dos64_syscall(DOS64_SYS_MODULE_INFO, index, (uint64_t)(info), 0, 0, 0, 0); }

int64_t dos64_get_memory_block(uint64_t index, dos64_memory_block *block)
{ return dos64_syscall(DOS64_SYS_MEMORY_BLOCK, index, (uint64_t)(block), 0, 0, 0, 0); }

int64_t dos64_get_buffer_info(dos64_buffer_info *info)
{ return dos64_syscall(DOS64_SYS_BUFFER_INFO, (uint64_t)(info), 0, 0, 0, 0, 0); }

int64_t dos64_get_buffer_disk(uint64_t index, dos64_buffer_disk *disk)
{ return dos64_syscall(DOS64_SYS_BUFFER_DISK, index, (uint64_t)(disk), 0, 0, 0, 0); }

int64_t dos64_set_buffers(dos64_buffer_settings *settings)
{ return dos64_syscall(DOS64_SYS_BUFFER_SET, (uint64_t)(settings), 0, 0, 0, 0, 0); }

int64_t dos64_buffer_mode(uint64_t index, int mode)
{ return dos64_syscall(DOS64_SYS_BUFFER_MODE, index, (uint64_t)(int64_t)mode, 0, 0, 0, 0); }

int64_t dos64_get_disk_model(int drive, char *model, size_t size)
{
    char    text[DOS64_DISK_MODEL_SIZE];
    int64_t status = dos64_ioctl(drive, DOS64_IOCTL_DISK_MODEL, (uint64_t)text);

    if(status < 0) return status;

    size_t length = 0;

    while(text[length]) length++;

    // As much as fits, always ended: the length tells a caller whether it was cut.
    for(size_t i = 0; i < size; i++) model[i] = i + 1 < size && i < length ? text[i] : '\0';

    return (int64_t)length;
}

int64_t dos64_get_file_extents(int64_t handle, uint64_t first, dos64_extent *extents, uint32_t max)
{
    dos64_file_extents request = {.first = first, .max = max, .extents = extents};
    int64_t            status  = dos64_ioctl(handle, DOS64_IOCTL_FILE_EXTENTS, (uint64_t)&request);

    return status < 0 ? status : (int64_t)request.count;
}

int64_t dos64_commit_buffers(unsigned flags) { return dos64_syscall(DOS64_SYS_BUFFER_COMMIT, flags, 0, 0, 0, 0, 0); }

int64_t dos64_set_vdm_memory(const dos64_vdm_memory *memory, const dos64_vdm_block *blocks, uint64_t count)
{ return dos64_syscall(DOS64_SYS_SET_VDM_MEMORY, (uint64_t)(memory), (uint64_t)(blocks), count, 0, 0, 0); }

int64_t dos64_get_vdm_memory(dos64_vdm_memory *memory)
{ return dos64_syscall(DOS64_SYS_VDM_MEMORY_INFO, (uint64_t)(memory), 0, 0, 0, 0, 0); }

int64_t dos64_get_vdm_memory_block(uint64_t index, dos64_vdm_block *block)
{ return dos64_syscall(DOS64_SYS_VDM_MEMORY_BLOCK, index, (uint64_t)(block), 0, 0, 0, 0); }

int64_t dos64_hook(int event, void *callback, void *context)
{ return dos64_syscall(DOS64_SYS_HOOK, (uint64_t)(event), (uint64_t)(callback), (uint64_t)(context), 0, 0, 0); }

int64_t dos64_unhook(int64_t hook) { return dos64_syscall(DOS64_SYS_UNHOOK, (uint64_t)(hook), 0, 0, 0, 0, 0); }

int64_t dos64_service_add(const char *name, void *callback, void *context)
{ return dos64_syscall(DOS64_SYS_SERVICE_ADD, (uint64_t)(name), (uint64_t)(callback), (uint64_t)(context), 0, 0, 0); }

int64_t dos64_service_remove(const char *name)
{ return dos64_syscall(DOS64_SYS_SERVICE_REMOVE, (uint64_t)(name), 0, 0, 0, 0, 0); }

int64_t dos64_service_call(const char *name, uint64_t function, uint64_t argument)
{ return dos64_syscall(DOS64_SYS_SERVICE_CALL, (uint64_t)(name), (uint64_t)(function), (uint64_t)(argument), 0, 0, 0); }

int64_t dos64_video_get_mode(dos64_video_mode *mode)
{ return dos64_syscall(DOS64_SYS_VIDEO_GET_MODE, (uint64_t)(mode), 0, 0, 0, 0, 0); }

int64_t dos64_video_set_mode(unsigned mode, unsigned flags)
{ return dos64_syscall(DOS64_SYS_VIDEO_SET_MODE, (uint64_t)(mode), (uint64_t)(flags), 0, 0, 0, 0); }

int64_t dos64_video_mode_info(unsigned mode, dos64_video_mode *info)
{ return dos64_syscall(DOS64_SYS_VIDEO_MODE_INFO, (uint64_t)(mode), (uint64_t)(info), 0, 0, 0, 0); }

int64_t dos64_video_next_mode(int64_t after)
{ return dos64_syscall(DOS64_SYS_VIDEO_NEXT_MODE, (uint64_t)(after), 0, 0, 0, 0, 0); }

int64_t dos64_video_text_rows(unsigned rows)
{ return dos64_syscall(DOS64_SYS_VIDEO_TEXT_ROWS, (uint64_t)(rows), 0, 0, 0, 0, 0); }

int64_t dos64_video_set_cursor(unsigned row, unsigned column, unsigned page)
{ return dos64_syscall(DOS64_SYS_VIDEO_SET_CURSOR, (uint64_t)(row), (uint64_t)(column), (uint64_t)(page), 0, 0, 0); }

int64_t dos64_video_cursor_shape(unsigned first, unsigned last, int hidden)
{
    return dos64_syscall(DOS64_SYS_VIDEO_CURSOR_SHAPE, (uint64_t)(first), (uint64_t)(last), (uint64_t)(hidden), 0, 0,
                         0);
}

int64_t dos64_video_set_page(unsigned page)
{ return dos64_syscall(DOS64_SYS_VIDEO_SET_PAGE, (uint64_t)(page), 0, 0, 0, 0, 0); }

int64_t dos64_video_scroll(const dos64_rect *window, int lines, unsigned attribute)
{ return dos64_syscall(DOS64_SYS_VIDEO_SCROLL, (uint64_t)(window), (uint64_t)(lines), (uint64_t)(attribute), 0, 0, 0); }

int64_t dos64_video_read_cells(unsigned row, unsigned column, uint16_t *cells, size_t count)
{
    return dos64_syscall(DOS64_SYS_VIDEO_READ_CELLS, (uint64_t)(row), (uint64_t)(column), (uint64_t)(cells),
                         (uint64_t)(count), 0, 0);
}

int64_t dos64_video_write_cells(unsigned row, unsigned column, const uint16_t *cells, size_t count)
{
    return dos64_syscall(DOS64_SYS_VIDEO_WRITE_CELLS, (uint64_t)(row), (uint64_t)(column), (uint64_t)(cells),
                         (uint64_t)(count), 0, 0);
}

int64_t dos64_video_write_char(unsigned character, int attribute, size_t count)
{
    return dos64_syscall(DOS64_SYS_VIDEO_WRITE_CHAR, (uint64_t)(character), (uint64_t)(attribute), (uint64_t)(count), 0,
                         0, 0);
}

int64_t dos64_video_teletype(unsigned character, unsigned colour)
{ return dos64_syscall(DOS64_SYS_VIDEO_TELETYPE, (uint64_t)(character), (uint64_t)(colour), 0, 0, 0, 0); }

int64_t dos64_video_write_string(unsigned row, unsigned column, const void *text, size_t length, unsigned attribute,
                                 unsigned flags)
{
    return dos64_syscall(DOS64_SYS_VIDEO_WRITE_STRING, (uint64_t)(row), (uint64_t)(column), (uint64_t)(text),
                         (uint64_t)(length), (uint64_t)(attribute), (uint64_t)(flags));
}

int64_t dos64_video_set_pixel(unsigned x, unsigned y, uint32_t colour, unsigned flags)
{
    return dos64_syscall(DOS64_SYS_VIDEO_SET_PIXEL, (uint64_t)(x), (uint64_t)(y), (uint64_t)(colour), (uint64_t)(flags),
                         0, 0);
}

int64_t dos64_video_get_pixel(unsigned x, unsigned y)
{ return dos64_syscall(DOS64_SYS_VIDEO_GET_PIXEL, (uint64_t)(x), (uint64_t)(y), 0, 0, 0, 0); }

int64_t dos64_video_set_dac(unsigned first, unsigned count, const dos64_rgb *colours)
{ return dos64_syscall(DOS64_SYS_VIDEO_SET_DAC, (uint64_t)(first), (uint64_t)(count), (uint64_t)(colours), 0, 0, 0); }

int64_t dos64_video_get_dac(unsigned first, unsigned count, dos64_rgb *colours)
{ return dos64_syscall(DOS64_SYS_VIDEO_GET_DAC, (uint64_t)(first), (uint64_t)(count), (uint64_t)(colours), 0, 0, 0); }

int64_t dos64_video_set_palette(const uint8_t registers[17])
{ return dos64_syscall(DOS64_SYS_VIDEO_SET_PALETTE, (uint64_t)(registers), 0, 0, 0, 0, 0); }

int64_t dos64_video_get_palette(uint8_t registers[17])
{ return dos64_syscall(DOS64_SYS_VIDEO_GET_PALETTE, (uint64_t)(registers), 0, 0, 0, 0, 0); }

int64_t dos64_video_edid(uint8_t *buffer, size_t size)
{ return dos64_syscall(DOS64_SYS_VIDEO_EDID, (uint64_t)(buffer), (uint64_t)(size), 0, 0, 0, 0); }

int64_t dos64_video_blink(int blink) { return dos64_syscall(DOS64_SYS_VIDEO_BLINK, (uint64_t)(blink), 0, 0, 0, 0, 0); }

int64_t dos64_video_load_font(unsigned height, unsigned first, unsigned count, const uint8_t *bitmaps)
{
    return dos64_syscall(DOS64_SYS_VIDEO_LOAD_FONT, (uint64_t)(height), (uint64_t)(first), (uint64_t)(count),
                         (uint64_t)(bitmaps), 0, 0);
}

int64_t dos64_video_get_font(unsigned height, uint8_t *bitmaps)
{ return dos64_syscall(DOS64_SYS_VIDEO_GET_FONT, (uint64_t)(height), (uint64_t)(bitmaps), 0, 0, 0, 0); }

int64_t dos64_video_map_screen(dos64_video_map *map)
{ return dos64_syscall(DOS64_SYS_VIDEO_MAP, (uint64_t)(map), 0, 0, 0, 0, 0); }

int64_t dos64_video_present(const dos64_rect *area)
{ return dos64_syscall(DOS64_SYS_VIDEO_PRESENT, (uint64_t)(area), 0, 0, 0, 0, 0); }

int64_t dos64_video_wait_retrace(void) { return dos64_syscall(DOS64_SYS_VIDEO_WAIT_RETRACE, 0, 0, 0, 0, 0, 0); }

int64_t dos64_video_refresh_rate(unsigned *source)
{
    dos64_result r = dos64_syscall2(DOS64_SYS_VIDEO_REFRESH, 0, 0, 0, 0, 0, 0);

    if(r.value >= 0 && source) *source = (unsigned)r.second;

    return r.value;
}

int64_t dos64_video_save_restore(dos64_video_state *state, int save)
{ return dos64_syscall(DOS64_SYS_VIDEO_STATE, (uint64_t)(state), (uint64_t)(save), 0, 0, 0, 0); }

int64_t dos64_video_get_cursor(unsigned page, unsigned *row, unsigned *column, unsigned *shape)
{
    dos64_result r = dos64_syscall2(DOS64_SYS_VIDEO_GET_CURSOR, page, 0, 0, 0, 0, 0);

    if(r.value < 0) return r.value;

    *row    = (unsigned)(r.value >> 8 & 0xFF);
    *column = (unsigned)(r.value & 0xFF);

    if(shape) *shape = (unsigned)r.second;

    return 0;
}

int64_t dos64_version(unsigned *dos_version)
{
    dos64_result r = dos64_syscall2(DOS64_SYS_VERSION, 0, 0, 0, 0, 0, 0);

    if(dos_version) *dos_version = (unsigned)r.second;

    return r.value;
}

int64_t dos64_get_country(unsigned country, unsigned codepage, dos64_country_info *info)
{ return dos64_syscall(DOS64_SYS_NLS_COUNTRY_INFO, country, codepage, (uint64_t)(info), 0, 0, 0); }

int64_t dos64_set_country(unsigned country) { return dos64_syscall(DOS64_SYS_NLS_SET_COUNTRY, country, 0, 0, 0, 0, 0); }

int64_t dos64_get_codepage(unsigned *system)
{
    dos64_result r = dos64_syscall2(DOS64_SYS_NLS_GET_CODEPAGE, 0, 0, 0, 0, 0, 0);

    if(system) *system = (unsigned)r.second;

    return r.value;
}

int64_t dos64_set_codepage(unsigned codepage, unsigned flags)
{ return dos64_syscall(DOS64_SYS_NLS_SET_CODEPAGE, codepage, flags, 0, 0, 0, 0); }

int64_t dos64_nlsfunc(const char *country_file)
{ return dos64_syscall(DOS64_SYS_NLS_INSTALL, (uint64_t)(country_file), 0, 0, 0, 0, 0); }

int64_t dos64_get_codepages(uint16_t *codepages, size_t count)
{ return dos64_syscall(DOS64_SYS_NLS_CODEPAGES, (uint64_t)(codepages), count, 0, 0, 0, 0); }

int64_t dos64_prepare_font(unsigned codepage, unsigned height, const uint8_t *glyphs)
{ return dos64_syscall(DOS64_SYS_NLS_PREPARE_FONT, codepage, height, (uint64_t)(glyphs), 0, 0, 0); }

int64_t dos64_get_font_codepages(uint16_t *codepages, size_t count)
{ return dos64_syscall(DOS64_SYS_NLS_FONT_CODEPAGES, (uint64_t)(codepages), count, 0, 0, 0, 0); }

int64_t dos64_keyb_install(const void *layout, size_t bytes)
{ return dos64_syscall(DOS64_SYS_KEYB_INSTALL, (uint64_t)(layout), bytes, 0, 0, 0, 0); }

int64_t dos64_keyb_get_info(dos64_keyb_info *info)
{ return dos64_syscall(DOS64_SYS_KEYB_INFO, (uint64_t)(info), 0, 0, 0, 0, 0); }

int64_t dos64_keyb_select(int installed)
{ return dos64_syscall(DOS64_SYS_KEYB_SELECT, (uint64_t)(installed != 0), 0, 0, 0, 0, 0); }

int64_t dos64_get_dbcs_table(unsigned country, unsigned codepage, uint8_t *table, size_t size)
{ return dos64_syscall(DOS64_SYS_NLS_DBCS, country, codepage, (uint64_t)(table), size, 0, 0); }

int64_t dos64_mouse_reset(void) { return dos64_syscall(DOS64_SYS_MOUSE_RESET, 0, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_soft_reset(void) { return dos64_syscall(DOS64_SYS_MOUSE_SOFT_RESET, 0, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_show(void) { return dos64_syscall(DOS64_SYS_MOUSE_SHOW, 0, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_hide(void) { return dos64_syscall(DOS64_SYS_MOUSE_HIDE, 0, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_get_status(dos64_mouse_status *status)
{ return dos64_syscall(DOS64_SYS_MOUSE_STATUS, (uint64_t)status, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_set_position(int x, int y)
{ return dos64_syscall(DOS64_SYS_MOUSE_SET_POSITION, (uint64_t)(int64_t)x, (uint64_t)(int64_t)y, 0, 0, 0, 0); }

int64_t dos64_mouse_presses(int button, dos64_mouse_count *count)
{ return dos64_syscall(DOS64_SYS_MOUSE_PRESSES, (uint64_t)(int64_t)button, (uint64_t)count, 0, 0, 0, 0); }

int64_t dos64_mouse_releases(int button, dos64_mouse_count *count)
{ return dos64_syscall(DOS64_SYS_MOUSE_RELEASES, (uint64_t)(int64_t)button, (uint64_t)count, 0, 0, 0, 0); }

int64_t dos64_mouse_range_x(int minimum, int maximum)
{ return dos64_syscall(DOS64_SYS_MOUSE_RANGE_X, (uint64_t)(int64_t)minimum, (uint64_t)(int64_t)maximum, 0, 0, 0, 0); }

int64_t dos64_mouse_range_y(int minimum, int maximum)
{ return dos64_syscall(DOS64_SYS_MOUSE_RANGE_Y, (uint64_t)(int64_t)minimum, (uint64_t)(int64_t)maximum, 0, 0, 0, 0); }

int64_t dos64_mouse_graphics_cursor(int hot_x, int hot_y, const uint16_t masks[32])
{
    return dos64_syscall(DOS64_SYS_MOUSE_GRAPHICS_CURSOR, (uint64_t)(int64_t)hot_x, (uint64_t)(int64_t)hot_y,
                         (uint64_t)masks, 0, 0, 0);
}

int64_t dos64_mouse_text_cursor(unsigned type, unsigned first, unsigned second)
{ return dos64_syscall(DOS64_SYS_MOUSE_TEXT_CURSOR, type, first, second, 0, 0, 0); }

int64_t dos64_mouse_mickeys(int32_t *x, int32_t *y)
{
    int32_t mickeys[2] = {0, 0};
    int64_t status     = dos64_syscall(DOS64_SYS_MOUSE_MICKEYS, (uint64_t)mickeys, 0, 0, 0, 0, 0);

    *x = mickeys[0];
    *y = mickeys[1];
    return status;
}

int64_t dos64_mouse_handler(unsigned mask, uint64_t (*handler)(void *, uint64_t, uint64_t, uint64_t), void *context)
{ return dos64_syscall(DOS64_SYS_MOUSE_HANDLER, mask, (uint64_t)handler, (uint64_t)context, 0, 0, 0); }

int64_t dos64_mouse_ratio(int x, int y)
{ return dos64_syscall(DOS64_SYS_MOUSE_RATIO, (uint64_t)(int64_t)x, (uint64_t)(int64_t)y, 0, 0, 0, 0); }

int64_t dos64_mouse_exclude(int left, int top, int right, int bottom)
{
    return dos64_syscall(DOS64_SYS_MOUSE_EXCLUDE, (uint64_t)(int64_t)left, (uint64_t)(int64_t)top,
                         (uint64_t)(int64_t)right, (uint64_t)(int64_t)bottom, 0, 0);
}

int64_t dos64_mouse_double_speed(unsigned threshold)
{ return dos64_syscall(DOS64_SYS_MOUSE_DOUBLE_SPEED, threshold, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_state_size(void) { return dos64_syscall(DOS64_SYS_MOUSE_STATE_SIZE, 0, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_save(void *buffer) { return dos64_syscall(DOS64_SYS_MOUSE_SAVE, (uint64_t)buffer, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_restore(const void *buffer)
{ return dos64_syscall(DOS64_SYS_MOUSE_RESTORE, (uint64_t)buffer, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_set_sensitivity(unsigned x, unsigned y, unsigned threshold)
{ return dos64_syscall(DOS64_SYS_MOUSE_SET_SENSITIVITY, x, y, threshold, 0, 0, 0); }

int64_t dos64_mouse_get_sensitivity(dos64_mouse_sensitivity *sensitivity)
{ return dos64_syscall(DOS64_SYS_MOUSE_GET_SENSITIVITY, (uint64_t)sensitivity, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_enable(int enabled)
{ return dos64_syscall(enabled ? DOS64_SYS_MOUSE_ENABLE : DOS64_SYS_MOUSE_DISABLE, 0, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_get_info(dos64_mouse_info *info)
{ return dos64_syscall(DOS64_SYS_MOUSE_INFO, (uint64_t)info, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_alt_handler(unsigned mask, uint64_t (*handler)(void *, uint64_t, uint64_t, uint64_t), void *context)
{ return dos64_syscall(DOS64_SYS_MOUSE_ALT_HANDLER, mask, (uint64_t)handler, (uint64_t)context, 0, 0, 0); }

int64_t dos64_mouse_get_alt_handler(unsigned mask, dos64_mouse_alternate *handler)
{ return dos64_syscall(DOS64_SYS_MOUSE_GET_ALT_HANDLER, mask, (uint64_t)handler, 0, 0, 0, 0); }

int64_t dos64_mouse_rate(unsigned rate) { return dos64_syscall(DOS64_SYS_MOUSE_RATE, rate, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_get_cursor(dos64_mouse_cursor *cursor)
{ return dos64_syscall(DOS64_SYS_MOUSE_CURSOR, (uint64_t)cursor, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_get_ranges(dos64_mouse_ranges *ranges)
{ return dos64_syscall(DOS64_SYS_MOUSE_RANGES, (uint64_t)ranges, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_set_profiles(const dos64_mouse_profiles *profiles, unsigned active)
{ return dos64_syscall(DOS64_SYS_MOUSE_SET_PROFILES, (uint64_t)profiles, active, 0, 0, 0, 0); }

int64_t dos64_mouse_get_profiles(dos64_mouse_profiles *profiles)
{ return dos64_syscall(DOS64_SYS_MOUSE_GET_PROFILES, (uint64_t)profiles, 0, 0, 0, 0, 0); }

int64_t dos64_mouse_profile(unsigned profile) { return dos64_syscall(DOS64_SYS_MOUSE_PROFILE, profile, 0, 0, 0, 0, 0); }

int64_t dos64_pen_state(dos64_pen *pen) { return dos64_syscall(DOS64_SYS_PEN_STATE, (uint64_t)pen, 0, 0, 0, 0, 0); }

int64_t dos64_pen_read(dos64_pen *pens, unsigned count)
{ return dos64_syscall(DOS64_SYS_PEN_READ, (uint64_t)pens, count, 0, 0, 0, 0); }

int64_t dos64_net_interface_info(unsigned index, dos64_net_interface *info)
{ return dos64_syscall(DOS64_SYS_NET_INTERFACE, index, (uint64_t)info, 0, 0, 0, 0); }

int64_t dos64_net_ping(dos64_net_echo *echo)
{ return dos64_syscall(DOS64_SYS_NET_ECHO, (uint64_t)echo, 0, 0, 0, 0, 0); }

int64_t dos64_net_resolve(const char *name, uint32_t *addresses, size_t count)
{ return dos64_syscall(DOS64_SYS_NET_RESOLVE, (uint64_t)name, (uint64_t)addresses, count, 0, 0, 0); }

int64_t dos64_net_map(const dos64_net_use *use)
{ return dos64_syscall(DOS64_SYS_NET_USE, (uint64_t)use, 0, 0, 0, 0, 0); }

int64_t dos64_net_unmap(unsigned drive, int force)
{ return dos64_syscall(DOS64_SYS_NET_UNUSE, drive, (uint64_t)force, 0, 0, 0, 0); }

int64_t dos64_net_unmap_printer(unsigned printer) { return dos64_syscall(DOS64_SYS_NET_UNUSE, 0, 0, printer, 0, 0, 0); }

int64_t dos64_net_printer(unsigned printer, unsigned operation, uint64_t value, uint64_t length)
{ return dos64_syscall(DOS64_SYS_NET_PRINTER, printer, operation, value, length, 0, 0); }

int64_t dos64_net_mapping(unsigned index, dos64_net_use_info *info)
{ return dos64_syscall(DOS64_SYS_NET_USE_INFO, index, (uint64_t)info, 0, 0, 0, 0); }

int64_t dos64_net_logon(const dos64_net_use *logon)
{ return dos64_syscall(DOS64_SYS_NET_LOGON, (uint64_t)logon, 0, 0, 0, 0, 0); }

int64_t dos64_net_logoff(int force) { return dos64_syscall(DOS64_SYS_NET_LOGOFF, (uint64_t)force, 0, 0, 0, 0, 0); }

int64_t dos64_net_who(dos64_net_use *logon) { return dos64_syscall(DOS64_SYS_NET_WHO, (uint64_t)logon, 0, 0, 0, 0, 0); }

int64_t dos64_net_server_time(const char *server, uint64_t *filetime)
{ return dos64_syscall(DOS64_SYS_NET_SERVER_TIME, (uint64_t)server, (uint64_t)filetime, 0, 0, 0, 0); }

int64_t dos64_net_view(const dos64_net_use *server, dos64_net_share *shares, size_t count)
{ return dos64_syscall(DOS64_SYS_NET_VIEW, (uint64_t)server, (uint64_t)shares, count, 0, 0, 0); }

int64_t dos64_net_change_password(const dos64_net_password *change)
{ return dos64_syscall(DOS64_SYS_NET_PASSWORD, (uint64_t)change, 0, 0, 0, 0, 0); }

int64_t dos64_net_dhcp(unsigned index, int action)
{ return dos64_syscall(DOS64_SYS_NET_DHCP, index, (uint64_t)action, 0, 0, 0, 0); }

int64_t dos64_wifi_interface_info(unsigned index, dos64_wifi_interface *info)
{ return dos64_syscall(DOS64_SYS_WIFI_INTERFACE, index, (uint64_t)info, 0, 0, 0, 0); }

int64_t dos64_wifi_scan(unsigned index) { return dos64_syscall(DOS64_SYS_WIFI_SCAN, index, 0, 0, 0, 0, 0); }

int64_t dos64_wifi_scanning(unsigned index) { return dos64_syscall(DOS64_SYS_WIFI_SCANNING, index, 0, 0, 0, 0, 0); }

int64_t dos64_wifi_networks(unsigned index, dos64_wifi_network *networks, size_t count)
{ return dos64_syscall(DOS64_SYS_WIFI_NETWORKS, index, (uint64_t)networks, count, 0, 0, 0); }

int64_t dos64_wifi_join(unsigned index, const dos64_wifi_join_request *request)
{ return dos64_syscall(DOS64_SYS_WIFI_JOIN, index, (uint64_t)request, 0, 0, 0, 0); }

int64_t dos64_wifi_leave(unsigned index) { return dos64_syscall(DOS64_SYS_WIFI_LEAVE, index, 0, 0, 0, 0, 0); }

int64_t dos64_wifi_state_info(unsigned index, dos64_wifi_state *state)
{ return dos64_syscall(DOS64_SYS_WIFI_STATE, index, (uint64_t)state, 0, 0, 0, 0); }

int64_t dos64_joystick_get_info(unsigned index, dos64_joystick_info *info)
{ return dos64_syscall(DOS64_SYS_JOYSTICK_INFO, index, (uint64_t)info, 0, 0, 0, 0); }

int64_t dos64_joystick_get_state(unsigned index, dos64_joystick_state *state)
{ return dos64_syscall(DOS64_SYS_JOYSTICK_STATE, index, (uint64_t)state, 0, 0, 0, 0); }

int64_t dos64_joystick_get_calibration(unsigned index, dos64_joystick_calibration *calibration)
{ return dos64_syscall(DOS64_SYS_JOYSTICK_GET_CALIBRATION, index, (uint64_t)calibration, 0, 0, 0, 0); }

int64_t dos64_joystick_set_calibration(const dos64_joystick_calibration *calibration)
{ return dos64_syscall(DOS64_SYS_JOYSTICK_SET_CALIBRATION, (uint64_t)calibration, 0, 0, 0, 0, 0); }

int64_t dos64_bluetooth_controller_info(unsigned index, dos64_bluetooth_controller *info)
{ return dos64_syscall(DOS64_SYS_BLUETOOTH_CONTROLLER, index, (uint64_t)info, 0, 0, 0, 0); }

int64_t dos64_bluetooth_power(unsigned index, int on)
{ return dos64_syscall(DOS64_SYS_BLUETOOTH_POWER, index, on ? 1 : 0, 0, 0, 0, 0); }

int64_t dos64_bluetooth_scan(unsigned index, unsigned seconds)
{ return dos64_syscall(DOS64_SYS_BLUETOOTH_SCAN, index, seconds, 0, 0, 0, 0); }

int64_t dos64_bluetooth_scanning(unsigned index)
{ return dos64_syscall(DOS64_SYS_BLUETOOTH_SCANNING, index, 0, 0, 0, 0, 0); }

int64_t dos64_bluetooth_devices(unsigned index, dos64_bluetooth_device *devices, size_t count)
{ return dos64_syscall(DOS64_SYS_BLUETOOTH_DEVICES, index, (uint64_t)devices, count, 0, 0, 0); }

int64_t dos64_bluetooth_pair(unsigned index, const dos64_bluetooth_address *device, unsigned flags)
{ return dos64_syscall(DOS64_SYS_BLUETOOTH_PAIR, index, (uint64_t)device, flags, 0, 0, 0); }

int64_t dos64_bluetooth_pairing_info(unsigned index, dos64_bluetooth_pairing *pairing, unsigned answer,
                                     uint32_t passkey)
{ return dos64_syscall(DOS64_SYS_BLUETOOTH_PAIRING, index, (uint64_t)pairing, answer, passkey, 0, 0); }

int64_t dos64_bluetooth_forget(unsigned index, const dos64_bluetooth_address *device)
{ return dos64_syscall(DOS64_SYS_BLUETOOTH_FORGET, index, (uint64_t)device, 0, 0, 0, 0); }

int64_t dos64_bluetooth_connect(unsigned index, const dos64_bluetooth_address *device)
{ return dos64_syscall(DOS64_SYS_BLUETOOTH_CONNECT, index, (uint64_t)device, 0, 0, 0, 0); }

int64_t dos64_bluetooth_disconnect(unsigned index, const dos64_bluetooth_address *device)
{ return dos64_syscall(DOS64_SYS_BLUETOOTH_DISCONNECT, index, (uint64_t)device, 0, 0, 0, 0); }

int64_t dos64_bluetooth_visible(unsigned index, unsigned seconds, unsigned flags)
{ return dos64_syscall(DOS64_SYS_BLUETOOTH_VISIBLE, index, seconds, flags, 0, 0, 0); }

int64_t dos64_bluetooth_visible_time(unsigned index)
{ return dos64_syscall(DOS64_SYS_BLUETOOTH_VISIBLE_TIME, index, 0, 0, 0, 0, 0); }

int64_t dos64_socket(int type) { return dos64_syscall(DOS64_SYS_NET_SOCKET, (uint64_t)type, 0, 0, 0, 0, 0); }

int64_t dos64_connect(int64_t socket, uint32_t address, uint16_t port)
{ return dos64_syscall(DOS64_SYS_NET_CONNECT, (uint64_t)socket, address, port, 0, 0, 0); }

int64_t dos64_bind(int64_t socket, uint16_t port)
{ return dos64_syscall(DOS64_SYS_NET_BIND, (uint64_t)socket, port, 0, 0, 0, 0); }

int64_t dos64_listen(int64_t socket, unsigned backlog)
{ return dos64_syscall(DOS64_SYS_NET_LISTEN, (uint64_t)socket, backlog, 0, 0, 0, 0); }

int64_t dos64_accept(int64_t socket, dos64_net_peer *peer)
{ return dos64_syscall(DOS64_SYS_NET_ACCEPT, (uint64_t)socket, (uint64_t)peer, 0, 0, 0, 0); }

int64_t dos64_send(int64_t socket, const void *buffer, size_t length)
{ return dos64_syscall(DOS64_SYS_NET_SEND, (uint64_t)socket, (uint64_t)buffer, length, 0, 0, 0); }

int64_t dos64_receive(int64_t socket, void *buffer, size_t length)
{ return dos64_syscall(DOS64_SYS_NET_RECEIVE, (uint64_t)socket, (uint64_t)buffer, length, 0, 0, 0); }

int64_t dos64_peek(int64_t socket, void *buffer, size_t length)
{ return dos64_syscall(DOS64_SYS_NET_PEEK, (uint64_t)socket, (uint64_t)buffer, length, 0, 0, 0); }

int64_t dos64_send_to(int64_t socket, const void *buffer, size_t length, uint32_t address, uint16_t port)
{ return dos64_syscall(DOS64_SYS_NET_SEND_TO, (uint64_t)socket, (uint64_t)buffer, length, address, port, 0); }

int64_t dos64_receive_from(int64_t socket, void *buffer, size_t length, dos64_net_peer *from)
{ return dos64_syscall(DOS64_SYS_NET_RECEIVE_FROM, (uint64_t)socket, (uint64_t)buffer, length, (uint64_t)from, 0, 0); }

int64_t dos64_shutdown(int64_t socket)
{ return dos64_syscall(DOS64_SYS_NET_SHUTDOWN, (uint64_t)socket, 0, 0, 0, 0, 0); }

int64_t dos64_close_socket(int64_t socket)
{ return dos64_syscall(DOS64_SYS_NET_CLOSE, (uint64_t)socket, 0, 0, 0, 0, 0); }

int64_t dos64_set_socket_option(int64_t socket, int option, uint32_t value)
{ return dos64_syscall(DOS64_SYS_NET_SET_OPTION, (uint64_t)socket, (uint64_t)option, value, 0, 0, 0); }

int64_t dos64_poll(dos64_net_poll *sockets, size_t count, uint32_t milliseconds)
{ return dos64_syscall(DOS64_SYS_NET_POLL, (uint64_t)sockets, count, milliseconds, 0, 0, 0); }

int64_t dos64_socket_info(int64_t socket, dos64_net_socket_info *info)
{ return dos64_syscall(DOS64_SYS_NET_SOCKET_INFO, (uint64_t)socket, (uint64_t)info, 0, 0, 0, 0); }

int64_t dos64_packet_open(unsigned index, dos64_net_packet_info *info)
{ return dos64_syscall(DOS64_SYS_NET_PACKET_OPEN, index, (uint64_t)info, 0, 0, 0, 0); }

int64_t dos64_packet_close(int64_t channel)
{ return dos64_syscall(DOS64_SYS_NET_PACKET_CLOSE, (uint64_t)channel, 0, 0, 0, 0, 0); }

int64_t dos64_packet_send(int64_t channel, const void *frame, size_t length)
{ return dos64_syscall(DOS64_SYS_NET_PACKET_SEND, (uint64_t)channel, (uint64_t)frame, length, 0, 0, 0); }

int64_t dos64_packet_receive(int64_t channel, void *buffer, size_t size)
{ return dos64_syscall(DOS64_SYS_NET_PACKET_RECEIVE, (uint64_t)channel, (uint64_t)buffer, size, 0, 0, 0); }

int64_t dos64_audio_info(unsigned index, dos64_audio_device_info *info)
{ return dos64_syscall(DOS64_SYS_AUDIO_DEVICE_INFO, index, (uint64_t)info, 0, 0, 0, 0); }

int64_t dos64_audio_open(int device, const dos64_audio_format *format)
{ return dos64_syscall(DOS64_SYS_AUDIO_OPEN, (uint64_t)(int64_t)device, (uint64_t)format, 0, 0, 0, 0); }

int64_t dos64_audio_write(int64_t stream, const void *data, size_t bytes)
{ return dos64_syscall(DOS64_SYS_AUDIO_WRITE, (uint64_t)stream, (uint64_t)data, bytes, 0, 0, 0); }

int64_t dos64_audio_read(int64_t stream, void *buffer, size_t bytes)
{ return dos64_syscall(DOS64_SYS_AUDIO_READ, (uint64_t)stream, (uint64_t)buffer, bytes, 0, 0, 0); }

int64_t dos64_audio_get_status(int64_t stream, dos64_audio_status *status)
{ return dos64_syscall(DOS64_SYS_AUDIO_STATUS, (uint64_t)stream, (uint64_t)status, 0, 0, 0, 0); }

int64_t dos64_audio_close(int64_t stream, unsigned flags)
{ return dos64_syscall(DOS64_SYS_AUDIO_CLOSE, (uint64_t)stream, flags, 0, 0, 0, 0); }

int64_t dos64_audio_set_option(int64_t stream, int option, uint32_t value)
{ return dos64_syscall(DOS64_SYS_AUDIO_SET_OPTION, (uint64_t)stream, (uint64_t)option, value, 0, 0, 0); }

int64_t dos64_audio_get_volume(unsigned device, unsigned control)
{ return dos64_syscall(DOS64_SYS_AUDIO_GET_VOLUME, device, control, 0, 0, 0, 0); }

int64_t dos64_audio_set_volume(unsigned device, unsigned control, unsigned left, unsigned right)
{ return dos64_syscall(DOS64_SYS_AUDIO_SET_VOLUME, device, control, (left & 0xFF) | (right & 0xFF) << 8, 0, 0, 0); }

int64_t dos64_get_pci_function(unsigned index, dos64_pci_function *info)
{ return dos64_syscall(DOS64_SYS_PCI_FUNCTION, index, (uintptr_t)info, 0, 0, 0, 0); }

int64_t dos64_get_usb_device(unsigned index, dos64_usb_device_info *info)
{ return dos64_syscall(DOS64_SYS_USB_DEVICE, index, (uintptr_t)info, 0, 0, 0, 0); }

int64_t dos64_get_acpi_device(unsigned index, dos64_acpi_device_info *info)
{ return dos64_syscall(DOS64_SYS_ACPI_DEVICE, index, (uintptr_t)info, 0, 0, 0, 0); }

int64_t dos64_get_smbios(dos64_smbios_info *info, void *table, size_t size)
{ return dos64_syscall(DOS64_SYS_SMBIOS, (uintptr_t)info, (uintptr_t)table, size, 0, 0, 0); }

int64_t dos64_get_acpi_table(unsigned index, dos64_acpi_table_info *info, void *table, size_t size)
{ return dos64_syscall(DOS64_SYS_ACPI_TABLE, index, (uintptr_t)info, (uintptr_t)table, size, 0, 0); }

int64_t dos64_get_pci_config(unsigned index, dos64_pci_config *config)
{ return dos64_syscall(DOS64_SYS_PCI_CONFIG, index, (uintptr_t)config, 0, 0, 0, 0); }

int64_t dos64_audio_get_default(unsigned which)
{ return dos64_syscall(DOS64_SYS_AUDIO_GET_DEFAULT, which, 0, 0, 0, 0, 0); }

int64_t dos64_audio_set_default(unsigned which, unsigned device)
{ return dos64_syscall(DOS64_SYS_AUDIO_SET_DEFAULT, which, device, 0, 0, 0, 0); }

int64_t dos64_beep(unsigned hz, unsigned milliseconds)
{ return dos64_syscall(DOS64_SYS_AUDIO_BEEP, hz, milliseconds, 0, 0, 0, 0); }
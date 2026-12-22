// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file io.h
 * @brief RBASIC's files and devices: OPEN and every statement and function on file numbers, as QBasic 1.1 does them
 *        (D325).
 *
 * The interpreter and compiled programs keep one rbio for the program: its table of file numbers (1 to 255), its
 * environment and its command line. Everything the system does goes through the callbacks of io/files.h. Each function
 * returns QBasic's error number (common/errors.h), RB_OK when it did not fail, and writes its result through a pointer,
 * as the rest of the runtime does (D321); a statement with several items (PRINT #, WRITE #, INPUT #) is a call for each
 * item, so that an error leaves the items before it done, as in QBasic.
 */

#ifndef RBASIC_IO_IO_H
#define RBASIC_IO_IO_H

#include "common/rbasic.h"
#include "io/files.h"
#include "runtime/format.h"
#include "runtime/number.h"
#include "runtime/string.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define RBIO_FILES_MAX 255  ///< The highest file number.

    /** OPEN's modes. */
    typedef enum
    {
        RBIO_INPUT = 1,
        RBIO_OUTPUT,
        RBIO_APPEND,
        RBIO_RANDOM,
        RBIO_BINARY,
    } rbio_mode;

    /** What a file number is open on. */
    typedef enum
    {
        RBIO_DEV_FILE,  ///< A file, or a device DOS names (CON, NUL, LPT1 without a colon).
        RBIO_DEV_SCRN,  ///< SCRN:
        RBIO_DEV_CONS,  ///< CONS:
        RBIO_DEV_KYBD,  ///< KYBD:
        RBIO_DEV_LPT,   ///< LPT1: to LPT3:
        RBIO_DEV_COM,   ///< COM1: and COM2:
    } rbio_device;

/* OPEN's ACCESS clause: none, or RBIO_ACCESS_READ, RBIO_ACCESS_WRITE or both (io/files.h). */
#define RBIO_ACCESS_DEFAULT 0u

/** A number a statement leaves out: OPEN's LEN, GET's and PUT's record or position, LOCK's first and last record. */
#define RBIO_NONE INT32_MIN

#define RBIO_CACHE 512  ///< The bytes a file keeps of what it reads or writes.

    /** An open file number. */
    typedef struct
    {
        rbio_mode        mode;
        rbio_device      device;
        int              port;        ///< LPTn: or COMn:'s n.
        void            *handle;      ///< The callbacks' handle.
        unsigned         access;      ///< What the handle allows: RBIO_ACCESS_*.
        char            *path;        ///< The file's full path, to find it open twice; NULL for a device.
        uint64_t         pos;         ///< The next byte, from 0, in a sequential or binary file.
        uint32_t         reclen;      ///< RANDOM's record length (128 unless LEN says otherwise).
        uint32_t         next;        ///< The record GET or PUT use when none is given; LOC is the one before it.
        bool             short_read;  ///< The last GET read past the end of the file: EOF of RANDOM and BINARY.
        uint8_t         *buffer;      ///< RANDOM's record buffer, which FIELD maps variables on.
        uint32_t         buffer_pos;  ///< Where PRINT #, WRITE # and INPUT # are in the record buffer.
        rbrt_str       **fields;      ///< The variables FIELD maps on the buffer, emptied by CLOSE.
        size_t           nfields;
        size_t           fields_size;
        uint16_t         width;    ///< WIDTH #: 255 for no limit.
        uint16_t         column;   ///< PRINT #'s column, from 0.
        int              peeked;   ///< A byte read ahead from a device, or -1.
        rbio_com_options com;      ///< COMn:'s settings.
        int              pending;  ///< An error a sink's write met, which the statement returns.
        void            *owner;    ///< The rbio the file belongs to, for its sink.
        /* What the file keeps of its bytes: cache_len of them, from byte cache_pos, changed when dirty. */
        uint8_t          cache[RBIO_CACHE];
        uint64_t         cache_pos;
        size_t           cache_len;
        bool             dirty;
        bool             after_cr;  ///< SCRN: wrote a carriage return last, which a line feed then only follows.

        /* FILEATTR(n, 2): the handle DOS would have given it, 0 for QBasic's own devices (D339) */
        uint16_t dos_handle;
    } rbio_file;

    /** An environment string: NAME=value. */
    typedef struct
    {
        char  *text;
        size_t len;
    } rbio_env;

    /** The runtime's files, environment and command line. */
    typedef struct
    {
        const rbio_host *host;
        void            *ctx;
        rbrt_heap       *heap;
        rbio_file       *files[RBIO_FILES_MAX + 1];
        rbio_env        *env;
        size_t           nenv;
        size_t           env_size;
        char            *command;  ///< COMMAND$

        /* ERDEV and ERDEV$: the last device error, 0 for none, and the device's name (D339) */
        int  erdev;
        char erdev_name[9];
    } rbio;

    /** Starts the runtime's files with the system's callbacks and the string space strings are made in. */
    void rbio_init(rbio *io, const rbio_host *host, void *ctx, rbrt_heap *heap);
    /** Closes every file and frees what the runtime holds. */
    void rbio_free(rbio *io);

    /* ---- OPEN, CLOSE, RESET, FREEFILE ---------------------------------------------------------------------------- */

    /**
     * OPEN name FOR mode [ACCESS access] [SHARED | LOCK ...] AS #n [LEN = reclen]: @p access is RBIO_ACCESS_DEFAULT
     * or RBIO_ACCESS_*, @p share the lock clause, @p reclen RBIO_NONE when LEN is not given.
     */
    int rbio_open(rbio *io, const rbrt_str *name, rbio_mode mode, unsigned access, rbio_share share, int number,
                  int reclen);
    /** OPEN mode$, #n, name [, reclen]: the old form, whose mode is the first letter of a string. */
    int rbio_open_old(rbio *io, const rbrt_str *mode, int number, const rbrt_str *name, int reclen);
    /** CLOSE #n; a number that is not open is no error. */
    int rbio_close(rbio *io, int number);
    /** CLOSE without numbers, RESET, END and the program's end: closes every file. */
    int rbio_close_all(rbio *io);
    /** FREEFILE: the lowest number not open. */
    int rbio_freefile(rbio *io, rb_integer *out);

    /* ---- Functions of an open file --------------------------------------------------------------------------- */

    int rbio_eof(rbio *io, int number, rb_integer *out);    ///< EOF(n): -1 or 0
    int rbio_lof(rbio *io, int number, rb_long *out);       ///< LOF(n)
    int rbio_loc(rbio *io, int number, rb_long *out);       ///< LOC(n)
    int rbio_seek_pos(rbio *io, int number, rb_long *out);  ///< SEEK(n)
    /** SEEK #n, position: a record in a RANDOM file, a byte (from 1) in the others. */
    int rbio_seek(rbio *io, int number, rb_long position);
    /** LOCK and UNLOCK #n [, [first] TO last]: first and last are RBIO_NONE when not given. */
    int rbio_lock(rbio *io, int number, rb_long first, rb_long last, bool lock);
    /** WIDTH #n, width: 255 for no limit. */
    int rbio_width(rbio *io, int number, int width);

    /* ---- PRINT # and WRITE # --------------------------------------------------------------------------------- */

    /** PRINT #'s string item, on a new line first when it would not fit the file's width. */
    int rbio_print_string(rbio *io, int number, const uint8_t *s, size_t len);
    /** PRINT #'s number: its STR$ and a space, as an item. */
    int rbio_print_number(rbio *io, int number, rbrt_num n);
    /** PRINT #'s comma: on to the next zone of 14 columns. */
    int rbio_print_comma(rbio *io, int number);
    /** TAB(column) in PRINT #. */
    int rbio_print_tab(rbio *io, int number, int column);
    /** SPC(count) in PRINT #. */
    int rbio_print_spc(rbio *io, int number, int count);
    /** The end of PRINT # without a ; or , at its end: CR LF. */
    int rbio_print_newline(rbio *io, int number);
    /**
     * A sink that writes to file number n, for PRINT # USING (rbrt_using_*): its errors are kept, and returned by
     * rbio_sink_end.
     */
    int rbio_sink_begin(rbio *io, int number, rbrt_sink *sink);
    int rbio_sink_end(rbio *io, int number);

    /** WRITE #'s items: a number as STR$ without its leading space, a string in quotes, then , or CR LF after the last.
     */
    int rbio_write_number(rbio *io, int number, rbrt_num n, bool last);
    int rbio_write_string(rbio *io, int number, const uint8_t *s, size_t len, bool last);
    /** WRITE # without items: CR LF. */
    int rbio_write_newline(rbio *io, int number);

    /* ---- INPUT #, LINE INPUT #, INPUT$ ----------------------------------------------------------------------- */

    /** One string item of INPUT #. */
    int rbio_input_string(rbio *io, int number, rbrt_str *out);
    /** One numeric item of INPUT #, read as VAL reads it and converted to the variable's type. */
    int rbio_input_number(rbio *io, int number, rb_type type, rbrt_num *out);
    /** LINE INPUT #. */
    int rbio_line_input(rbio *io, int number, rbrt_str *out);
    /** INPUT$(count, #n). */
    int rbio_input_chars(rbio *io, int number, int count, rbrt_str *out);

    /* ---- FIELD, GET, PUT ------------------------------------------------------------------------------------- */

    /** One variable of FIELD #n: the first at offset 0, each next one after it; Field overflow past the record. */
    int rbio_field(rbio *io, int number, uint32_t offset, int width, rbrt_str *var);
    /** GET #n [, record] and PUT #n [, record] of a RANDOM file's buffer: @p record is RBIO_NONE when not given. */
    int rbio_get_record(rbio *io, int number, rb_long record);
    int rbio_put_record(rbio *io, int number, rb_long record);
    /**
     * GET and PUT with a variable of a fixed size (a number, a fixed-length string, a record): its bytes, at a record
     * of a RANDOM file or a byte (from 1) of a BINARY file, @p position RBIO_NONE when not
     * given. GET past the end of the file
     * fills what it could not read with zeros.
     */
    int rbio_get_data(rbio *io, int number, rb_long position, void *data, size_t len);
    int rbio_put_data(rbio *io, int number, rb_long position, const void *data, size_t len);
    /**
     * GET and PUT with a variable-length string: in a RANDOM file its length in two bytes and its characters; in a
     * BINARY file its characters alone, as many as the string has when it is read.
     */
    int rbio_get_string(rbio *io, int number, rb_long position, rbrt_str *var);
    int rbio_put_string(rbio *io, int number, rb_long position, const rbrt_str *s);

    /* ---- Files and directories by name ----------------------------------------------------------------------- */

    int rbio_kill(rbio *io, const rbrt_str *pattern);                   ///< KILL, with wildcards
    int rbio_name(rbio *io, const rbrt_str *from, const rbrt_str *to);  ///< NAME from AS to
    int rbio_mkdir(rbio *io, const rbrt_str *path);
    int rbio_rmdir(rbio *io, const rbrt_str *path);
    int rbio_chdir(rbio *io, const rbrt_str *path);
    /**
     * FILES [pattern]: the drive's current directory, the entries that match, four to a line of 80 columns, and the
     * free space, written to @p out for a screen of @p width columns.
     */
    int rbio_files(rbio *io, const rbrt_str *pattern, int width, const rbrt_sink *out);
    /** SHELL [command]. */
    int rbio_shell(rbio *io, const rbrt_str *command);

    /* ---- ENVIRON, ENVIRON$, COMMAND$ ------------------------------------------------------------------------- */

    /** Sets the environment the program starts with: NUL-terminated NAME=value strings, a NULL last. */
    int rbio_env_init(rbio *io, const char *const *env);
    /** ENVIRON "NAME=value" (or "NAME value"): sets, changes or, with no value, removes a variable. */
    int rbio_environ(rbio *io, const rbrt_str *setting);
    /** ENVIRON$("NAME"): its value, empty when there is none. */
    int rbio_environ_name(rbio *io, const rbrt_str *name, rbrt_str *out);
    /** ENVIRON$(n): the n-th string, NAME=value, empty past the last. */
    int rbio_environ_index(rbio *io, int n, rbrt_str *out);
    /** Sets the command line COMMAND$ gives: what follows the program's name, its blanks before removed. */
    int rbio_set_command(rbio *io, const char *line);
    /** COMMAND$ */
    int rbio_command(rbio *io, rbrt_str *out);

    /**
     * FILEATTR(n, attribute): 1 gives the mode (1 INPUT, 2 OUTPUT, 4 RANDOM, 8 APPEND, 32 BINARY), 2 the handle DOS
     * would have given the file: the lowest from 5 that no other open file or printer holds, 0 for the screen, the
     * keyboard, CONS: and the serial ports, which QBasic drives itself. Bad file name or number when it is not open,
     * Illegal function call for another attribute.
     */
    int  rbio_fileattr(rbio *io, int number, int attribute, rb_long *out);
    /**
     * IOCTL #n and IOCTL$(n): QBasic 1.1 sends control strings only to drivers that take them, and none of the files
     * and devices it opens do: Illegal function call for an open number, Bad file name or number for another.
     */
    int  rbio_ioctl(rbio *io, int number);
    /** Notes a device error for ERDEV and ERDEV$: its code, and the device's name. */
    void rbio_device_error(rbio *io, int code, const char *name);

    /** Checks the options of "COMn:options" as OPEN does: Bad file name when one is wrong. */
    int rbio_com_parse(const uint8_t *options, size_t len, rbio_com_options *out);

#ifdef __cplusplus
}
#endif

#endif
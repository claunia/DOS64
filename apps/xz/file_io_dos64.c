// SPDX-License-Identifier: GPL-3.0-or-later
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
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
 * @file file_io_dos64.c
 * @brief XZ Utils' file_io.h on DOS64's handles, in place of upstream's file_io.c, which is POSIX's and Windows's.
 *
 * What upstream does is kept: the output is a new file, which takes the input's times and attributes when all went
 * well and is deleted when not, and the input is deleted unless it is kept. DOS64 has no owners, no modes and no
 * sparse files.
 */
#include "private.h"

/** True when the file system's error says why; prints it for @p name. */
static void io_error(const char *name, int64_t result)
{
    message_error(_("%s: %s"), tuklib_mask_nonprint(name), strerror(dos64_to_errno(result)));
}

extern void io_init(void) { }

extern void io_no_sparse(void) { }

/** Opens the source file. Returns false on success, true on error, after its message. */
static bool io_open_src_handle(file_pair *pair)
{
    // Standard input is read by its handle, whose bytes are as they are.
    if(pair->src_name == stdin_filename)
    {
        pair->src_fd = STDIN_FILENO;
        return false;
    }

    dos64_file_info info;
    int64_t         result = dos64_get_info(pair->src_name, &info);

    if(result >= 0 && (info.attributes & DOS64_ATTR_DIRECTORY) != 0)
    {
        message_warning(_("%s: Is a directory, skipping"), tuklib_mask_nonprint(pair->src_name));
        return true;
    }

    result = dos64_open(pair->src_name, DOS64_OPEN_READ, 0);

    if(result < 0)
    {
        io_error(pair->src_name, result);
        return true;
    }

    pair->src_fd = (int)result;
    result       = dos64_handle_info(pair->src_fd, &pair->src_st.info);

    // A device, such as CON, has no file's details: it is read only to standard output, as anything not a file is.
    if(result < 0 && !opt_stdout)
    {
        message_warning(_("%s: Not a regular file, skipping"), tuklib_mask_nonprint(pair->src_name));
        (void)dos64_close(pair->src_fd);
        return true;
    }

    pair->src_st.st_size = result < 0 ? 0 : (int64_t)pair->src_st.info.size;

    return false;
}

extern file_pair *io_open_src(const char *src_name)
{
    if(src_name[0] == '\0')
    {
        message_error(_("Empty filename, skipping"));
        return NULL;
    }

    // Only one file is open at a time.
    static file_pair pair;

    pair = (file_pair){.src_name = src_name, .src_fd = -1, .dest_fd = -1};

    return io_open_src_handle(&pair) ? NULL : &pair;
}

extern bool io_open_dest(file_pair *pair)
{
    if(opt_stdout || pair->src_name == stdin_filename)
    {
        pair->dest_name = (char *)"(stdout)";
        pair->dest_fd   = STDOUT_FILENO;
        return false;
    }

    pair->dest_name = suffix_get_dest_name(pair->src_name);

    if(pair->dest_name == NULL)
        return true;

    // With --force an existing file is deleted first; that there is none is no error.
    if(opt_force)
    {
        int64_t result = dos64_delete(pair->dest_name);

        if(result < 0 && result != -DOS64_E_FILE_NOT_FOUND)
        {
            message_error(_("%s: Cannot remove: %s"), tuklib_mask_nonprint(pair->dest_name),
                          strerror(dos64_to_errno(result)));
            free(pair->dest_name);
            return true;
        }
    }

    int64_t handle = dos64_open(pair->dest_name, DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_EXCLUSIVE, 0);

    if(handle < 0)
    {
        io_error(pair->dest_name, handle);
        free(pair->dest_name);
        return true;
    }

    pair->dest_fd = (int)handle;

    return false;
}

/** Deletes @p name, with a warning when it cannot. */
static void io_remove(const char *name)
{
    int64_t result = dos64_delete(name);

    if(result < 0)
        message_warning(_("%s: Cannot remove: %s"), tuklib_mask_nonprint(name), strerror(dos64_to_errno(result)));
}

/** Closes the destination, deleting it unless @p success. Returns true when it could not be closed. */
static bool io_close_dest(file_pair *pair, bool success)
{
    if(pair->dest_fd == -1 || pair->dest_fd == STDOUT_FILENO)
        return false;

    int64_t result = dos64_close(pair->dest_fd);

    if(result < 0)
    {
        message_error(_("%s: Closing the file failed: %s"), tuklib_mask_nonprint(pair->dest_name),
                      strerror(dos64_to_errno(result)));
        success = false;
    }

    if(!success)
        io_remove(pair->dest_name);
    else if(pair->src_fd != STDIN_FILENO)
    {
        // The attributes last: a file made read-only takes no new times.
        result = dos64_set_attributes(pair->dest_name,
                                      pair->src_st.info.attributes &
                                          (DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM |
                                           DOS64_ATTR_ARCHIVE));

        if(result < 0)
            message_warning(_("%s: Cannot set the file permissions: %s"), tuklib_mask_nonprint(pair->dest_name),
                            strerror(dos64_to_errno(result)));
    }

    free(pair->dest_name);

    return !success;
}

extern void io_close(file_pair *pair, bool success)
{
    if(success && pair->dest_fd != -1 && pair->dest_fd != STDOUT_FILENO)
    {
        // The times, through the handle, before it is closed. A failure is not one of the operation.
        if(pair->src_fd != STDIN_FILENO)
            (void)dos64_set_file_times(pair->dest_fd, NULL, &pair->src_st.info.modified,
                                       &pair->src_st.info.accessed);

        if(opt_synchronous)
        {
            int64_t result = dos64_flush(pair->dest_fd);

            if(result < 0)
            {
                message_error(_("%s: Synchronizing the file failed: %s"), tuklib_mask_nonprint(pair->dest_name),
                              strerror(dos64_to_errno(result)));
                success = false;
            }
        }
    }

    // The destination first: when it fails, the source must not be removed.
    if(io_close_dest(pair, success))
        success = false;

    if(pair->src_fd != STDIN_FILENO && pair->src_fd != -1)
    {
        (void)dos64_close(pair->src_fd);

        if(success && !opt_keep_original)
            io_remove(pair->src_name);
    }
}

extern void io_fix_src_pos(file_pair *pair, size_t rewind_size)
{
    assert(rewind_size <= IO_BUFFER_SIZE);

    // Ignored where it cannot seek, as in a pipe.
    if(rewind_size > 0)
        (void)dos64_seek(pair->src_fd, -(int64_t)rewind_size, DOS64_SEEK_CURRENT);
}

extern size_t io_read(file_pair *pair, io_buf *buf, size_t size)
{
    assert(size <= IO_BUFFER_SIZE);

    size_t pos = 0;

    while(pos < size)
    {
        const int64_t amount = dos64_read(pair->src_fd, buf->u8 + pos, size - pos);

        if(user_abort)
            return SIZE_MAX;

        if(amount == 0)
        {
            pair->src_eof = true;
            break;
        }

        if(amount < 0)
        {
            message_error(_("%s: Read error: %s"), tuklib_mask_nonprint(pair->src_name),
                          strerror(dos64_to_errno(amount)));
            return SIZE_MAX;
        }

        pos += (size_t)amount;

        if(!pair->src_has_seen_input)
        {
            pair->src_has_seen_input = true;
            mytime_set_flush_time();
        }
    }

    return pos;
}

extern bool io_seek_src(file_pair *pair, uint64_t pos)
{
    if(pos > (uint64_t)pair->src_st.st_size)
        message_bug();

    const int64_t result = dos64_seek(pair->src_fd, (int64_t)pos, DOS64_SEEK_SET);

    if(result < 0)
    {
        message_error(_("%s: Error seeking the file: %s"), tuklib_mask_nonprint(pair->src_name),
                      strerror(dos64_to_errno(result)));
        return true;
    }

    pair->src_eof = false;

    return false;
}

extern bool io_pread(file_pair *pair, io_buf *buf, size_t size, uint64_t pos)
{
    if(io_seek_src(pair, pos))
        return true;

    const size_t amount = io_read(pair, buf, size);

    if(amount == SIZE_MAX)
        return true;

    if(amount != size)
    {
        message_error(_("%s: Unexpected end of file"), tuklib_mask_nonprint(pair->src_name));
        return true;
    }

    return false;
}

extern bool io_write(file_pair *pair, const io_buf *buf, size_t size)
{
    assert(size <= IO_BUFFER_SIZE);

    const uint8_t *next = buf->u8;

    while(size > 0)
    {
        const int64_t amount = dos64_write(pair->dest_fd, next, size);

        if(user_abort)
            return true;

        // As DOS does, a write to a full disk writes less, with no error.
        if(amount <= 0)
        {
            message_error(_("%s: Write error: %s"), tuklib_mask_nonprint(pair->dest_name),
                          strerror(amount < 0 ? dos64_to_errno(amount) : ENOSPC));
            return true;
        }

        next += amount;
        size -= (size_t)amount;
    }

    return false;
}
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
 * @file fs_utils_dos64.cpp
 * @brief DOSBox Staging's host file functions on DOS64's API (D111), in place of its POSIX ones.
 *
 * What DOSBox does with a host's files, for drives a host directory stands for, through DOS64's calls rather than
 * POSIX's, as fs_utils_win32.cpp does through Win32's. DOS64's own drives reach DOS programs through drive.cpp; these
 * serve DOSBox's local drive code and its paths. DOS attributes are DOS64's file attributes, as they are: no
 * extended attributes stand in for them. DOSBox's stat(), which cross.h declares, is here too.
 */

#include "dos/dos.h"
#include "dos/dos_system.h"
#include "misc/cross.h"
#include "utils/fs_utils.h"

#include <dos64/dos64.h>

#include <cstring>
#include <ctime>
#include <deque>
#include <optional>
#include <string>

namespace
{

/** A drive's root, "C:\", which has no directory entry of its own. */
bool is_root(const char *path)
{
    char canonical[1024];

    if(dos64_truename(path, canonical, sizeof(canonical)) < 0) return false;

    return canonical[0] && canonical[1] == ':' && (canonical[2] == '\\' || canonical[2] == '/') && !canonical[3];
}

/** A DOS64 time as the C library's, which has no time zone. */
std::time_t to_time(const dos64_time &time)
{
    if(!time.year) return 0;

    struct tm datetime = {};

    datetime.tm_year  = time.year - 1900;
    datetime.tm_mon   = time.month - 1;
    datetime.tm_mday  = time.day;
    datetime.tm_hour  = time.hour;
    datetime.tm_min   = time.minute;
    datetime.tm_sec   = time.second;
    datetime.tm_isdst = -1;
    return std::mktime(&datetime);
}

/** The directory VDM.EXE is in: DOSBox's configuration and data are there. */
std_fs::path vdm_directory() { return std_fs::path(dos64_get_pib()->program).parent_path(); }

}  // namespace

int stat(const char *path, struct stat *status)
{
    dos64_file_info info;

    *status = {};

    if(dos64_get_info(path, &info) < 0)
    {
        if(!is_root(path)) return -1;

        status->st_mode = S_IFDIR;
        return 0;
    }

    status->st_mode  = (info.attributes & DOS64_ATTR_DIRECTORY) ? S_IFDIR : S_IFREG;
    status->st_size  = static_cast<int64_t>(info.size);
    status->st_mtime = to_time(info.modified);
    return 0;
}

std::string to_native_path(const std::string &path) noexcept
{
    // DOS64's names are case-insensitive, as DOS's: a path is native as it is, if it exists.
    return local_drive_path_exists(path.c_str()) ? path : "";
}

uint16_t local_drive_create_dir(const char *path) { return dos64_mkdir(path) < 0 ? DOSERR_ACCESS_DENIED : DOSERR_NONE; }

std_fs::path get_xdg_config_home() noexcept { return vdm_directory(); }

std_fs::path get_xdg_data_home() noexcept { return vdm_directory(); }

std::deque<std_fs::path> get_xdg_data_dirs() noexcept { return {}; }

uint16_t local_drive_get_attributes(const char *path, FatAttributeFlags &attributes)
{
    const int64_t result = dos64_get_attributes(path);

    attributes = {};

    if(result < 0)
    {
        if(!is_root(path)) return DOSERR_FILE_NOT_FOUND;

        attributes.directory = true;
        return DOSERR_NONE;
    }

    attributes._data = static_cast<uint8_t>(result);
    return DOSERR_NONE;
}

uint16_t local_drive_set_attributes(const char *path, const FatAttributeFlags attributes)
{
    if(!local_drive_path_exists(path)) return DOSERR_FILE_NOT_FOUND;

    // The directory and volume bits are not the program's to set.
    const unsigned settable = attributes._data & ~(DOS64_ATTR_DIRECTORY | DOS64_ATTR_VOLUME);

    return dos64_set_attributes(path, settable) < 0 ? DOSERR_ACCESS_DENIED : DOSERR_NONE;
}

NativeFileHandle open_native_file(const char *path, const bool write_access)
{
    const int64_t handle = dos64_open(path, write_access ? DOS64_OPEN_READ_WRITE : DOS64_OPEN_READ, 0);

    return handle < 0 ? InvalidNativeFileHandle : static_cast<NativeFileHandle>(handle);
}

NativeFileHandle create_native_file(const char *path, const std::optional<FatAttributeFlags> attributes)
{
    const unsigned file_attributes = attributes ? (attributes->_data & ~(DOS64_ATTR_DIRECTORY | DOS64_ATTR_VOLUME)) : 0;
    const int64_t  handle =
        dos64_open(path, DOS64_OPEN_READ_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE, file_attributes);

    return handle < 0 ? InvalidNativeFileHandle : static_cast<NativeFileHandle>(handle);
}

NativeIoResult read_native_file(const NativeFileHandle handle, uint8_t *buffer, const int64_t num_bytes_requested)
{
    NativeIoResult ret = {};

    while(ret.num_bytes < num_bytes_requested)
    {
        const int64_t got =
            dos64_read(handle, buffer + ret.num_bytes, static_cast<size_t>(num_bytes_requested - ret.num_bytes));

        if(got <= 0)
        {
            ret.error = got < 0;
            break;
        }

        ret.num_bytes += got;
    }

    return ret;
}

NativeIoResult write_native_file(const NativeFileHandle handle, const uint8_t *buffer,
                                 const int64_t num_bytes_requested)
{
    NativeIoResult ret = {};

    while(ret.num_bytes < num_bytes_requested)
    {
        const int64_t put =
            dos64_write(handle, buffer + ret.num_bytes, static_cast<size_t>(num_bytes_requested - ret.num_bytes));

        if(put <= 0)
        {
            ret.error = put < 0;
            break;
        }

        ret.num_bytes += put;
    }

    return ret;
}

int64_t seek_native_file(const NativeFileHandle handle, const int64_t offset, const NativeSeek type)
{
    int origin = DOS64_SEEK_SET;

    switch(type)
    {
        case NativeSeek::Set:
            origin = DOS64_SEEK_SET;
            break;
        case NativeSeek::Current:
            origin = DOS64_SEEK_CURRENT;
            break;
        case NativeSeek::End:
            origin = DOS64_SEEK_END;
            break;
        default:
            return NativeSeekFailed;
    }

    const int64_t position = dos64_seek(handle, offset, origin);

    return position < 0 ? NativeSeekFailed : position;
}

void close_native_file(const NativeFileHandle handle) { dos64_close(handle); }

// Sets the file size to be equal to the current file position.
bool truncate_native_file(const NativeFileHandle handle) { return dos64_truncate(handle) >= 0; }

DosDateTime get_dos_file_time(const NativeFileHandle handle)
{
    // Legal defaults if the file's time is unknown.
    DosDateTime     ret = {1, 1};
    dos64_file_info info;

    if(dos64_handle_info(handle, &info) < 0 || !info.modified.year) return ret;

    ret.time = DOS_PackTime(info.modified.hour, info.modified.minute, info.modified.second);
    ret.date = DOS_PackDate(info.modified.year, info.modified.month, info.modified.day);
    return ret;
}

void set_dos_file_time(const NativeFileHandle handle, const uint16_t date, const uint16_t time)
{
    dos64_time modified = {};

    modified.year   = static_cast<uint16_t>(1980 + (date >> 9));
    modified.month  = static_cast<uint8_t>((date >> 5) & 0x0F);
    modified.day    = static_cast<uint8_t>(date & 0x1F);
    modified.hour   = static_cast<uint8_t>(time >> 11);
    modified.minute = static_cast<uint8_t>((time >> 5) & 0x3F);
    modified.second = static_cast<uint8_t>((time & 0x1F) * 2);
    dos64_set_file_times(handle, nullptr, &modified, nullptr);
}

bool delete_native_file(const char *path)
{
    // A name, not a pattern: DOS64 would delete every match.
    return !std::strpbrk(path, "*?") && dos64_delete(path) >= 0;
}

bool local_drive_remove_dir(const char *path) { return dos64_rmdir(path) >= 0; }

bool local_drive_path_exists(const char *path) { return dos64_get_attributes(path) >= 0 || is_root(path); }

bool local_drive_rename_file_or_directory(const char *old_path, const char *new_path)
{ return dos64_rename(old_path, new_path) >= 0; }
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
 * @file lfn.cpp
 * @brief Long file names for DOS programs: INT 21h AX=71xxh.
 *
 * Windows 95's long name functions, on the VDM's DOS64 drives. Most go straight to DOS64's file API with the long
 * path, made whole from the emulated DOS's current drive and directory. Those that leave DOSBox's DOS something to
 * keep, an open file or a current directory, find the file's short name and let DOSBox's DOS do the rest, so handles
 * and directories are DOSBox's as for any other function. Names are in the DOS code page in the emulated machine and
 * in UTF-8 on DOS64; a long name the code page does not spell is given by its 8.3 alias, which the program can give
 * back, and not with ? for what the code page lacks (D392). Times on DOS64 are local, and FILETIMEs carry them as they
 * are.
 */

#include "lfn.h"

#include "drive.h"

#include "cpu/callback.h"
#include "cpu/registers.h"
#include "dos/dos.h"
#include "dos/dos_system.h"
#include "hardware/memory.h"
#include "misc/unicode.h"

#include <dos64.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <string>

namespace
{

constexpr size_t MAX_PATH = 260;

void succeed() { CALLBACK_SCF(false); }

void fail_with(uint16_t code)
{
    reg_ax = code;
    CALLBACK_SCF(true);
}

/** Fails with DOS64's error, which has DOS's numbers. */
void fail_native(int64_t result) { fail_with(static_cast<uint16_t>(-result)); }

std::string to_utf8(const std::string &dos) { return dos_to_utf8(dos, DosStringConvertMode::NoSpecialCharacters); }

std::string to_dos(const std::string &utf8)
{ return utf8_to_dos(utf8, DosStringConvertMode::NoSpecialCharacters, UnicodeFallback::Simple); }

/** A name in the code page, or empty when the code page does not spell every character of it. */
std::string to_dos_exactly(const std::string &utf8)
{ return utf8_to_dos(utf8, DosStringConvertMode::NoSpecialCharacters, UnicodeFallback::EmptyString); }

std::string read_string(PhysPt address)
{
    char buffer[MAX_PATH + 1];

    MEM_StrCopy(address, buffer, MAX_PATH);
    return buffer;
}

/** Writes a name of at most @p size bytes with its terminator, cut short when longer. */
void write_string(PhysPt address, const std::string &text, size_t size)
{
    const size_t length = std::min(text.size(), size - 1);

    MEM_BlockWrite(address, text.data(), length);
    mem_writeb(address + length, 0);
}

/** A DOS program's path as a whole DOS64 path in UTF-8; empty, with the error set, when it is not on DOS64's drives. */
std::string absolute(const std::string &dos_path)
{
    std::string path  = dos_path;
    uint8_t     drive = DOS_GetDefaultDrive();

    if(path.size() >= 2 && path[1] == ':')
    {
        drive = static_cast<uint8_t>(std::toupper(static_cast<unsigned char>(path[0])) - 'A');
        path.erase(0, 2);
    }

    if(!VDM_IsDos64Drive(drive))
    {
        fail_with(DOSERR_PATH_NOT_FOUND);
        return {};
    }

    std::replace(path.begin(), path.end(), '/', '\\');

    if(path.empty() || path[0] != '\\')
    {
        const std::string current = Drives.at(drive)->curdir;

        path = "\\" + current + (current.empty() ? "" : "\\") + path;
    }

    return std::string{static_cast<char>('A' + drive), ':'} + to_utf8(path);
}

uint64_t arg(const std::string &text) { return reinterpret_cast<uint64_t>(text.c_str()); }

/** A DOS64 path's other form: DOS64_SYS_TRUENAME for the long one, DOS64_SYS_SHORT_NAME for the short one. */
int64_t other_form(uint64_t function, const std::string &path, std::string &out)
{
    char    buffer[MAX_PATH * 4];
    int64_t result = dos64_syscall(function, arg(path), reinterpret_cast<uint64_t>(buffer), sizeof(buffer), 0, 0, 0);

    if(result >= 0) out = buffer;
    return result;
}

/**
 * A long DOS64 path in the code page: each of its names the code page does not spell given by its alias, from the
 * short form of @p path, of which @p long_path is the long one.
 */
std::string dos_path(const std::string &long_path, const std::string &path)
{
    std::string exact = to_dos_exactly(long_path), short_path;

    if(!exact.empty() || long_path.empty()) return exact;

    if(other_form(DOS64_SYS_SHORT_NAME, path, short_path) < 0) return to_dos(long_path);

    if(std::count(long_path.begin(), long_path.end(), '\\') != std::count(short_path.begin(), short_path.end(), '\\'))
        return to_dos(short_path);

    std::string out;
    size_t      long_at = 0, short_at = 0;

    for(;;)
    {
        const size_t      long_end  = std::min(long_path.find('\\', long_at), long_path.size());
        const size_t      short_end = std::min(short_path.find('\\', short_at), short_path.size());
        const std::string name      = to_dos_exactly(long_path.substr(long_at, long_end - long_at));

        out += long_end == long_at ? std::string{}
               : !name.empty()     ? name
                                   : to_dos(short_path.substr(short_at, short_end - short_at));

        if(long_end == long_path.size()) break;

        out += '\\';
        long_at  = long_end + 1;
        short_at = short_end + 1;
    }

    return out;
}

uint16_t packed_date(const dos64_time &t)
{ return t.year < 1980 ? 0x21 : static_cast<uint16_t>((t.year - 1980) << 9 | t.month << 5 | t.day); }

uint16_t packed_time(const dos64_time &t) { return static_cast<uint16_t>(t.hour << 11 | t.minute << 5 | t.second / 2); }

dos64_time from_packed(uint16_t date, uint16_t time, uint8_t centiseconds = 0)
{
    dos64_time t = {};

    t.year       = static_cast<uint16_t>(1980 + (date >> 9));
    t.month      = static_cast<uint8_t>(date >> 5 & 15);
    t.day        = static_cast<uint8_t>(date & 31);
    t.hour       = static_cast<uint8_t>(time >> 11);
    t.minute     = static_cast<uint8_t>(time >> 5 & 63);
    t.second     = static_cast<uint8_t>((time & 31) * 2 + centiseconds / 100);
    t.hundredths = static_cast<uint8_t>(centiseconds % 100);
    return t;
}

/** Days from 1601-01-01, FILETIME's epoch. */
int64_t days_from_1601(int64_t year, unsigned month, unsigned day)
{
    year -= month <= 2;
    const int64_t  era         = (year >= 0 ? year : year - 399) / 400;
    const unsigned year_of_era = static_cast<unsigned>(year - era * 400);
    const unsigned day_of_year = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const unsigned day_of_era  = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;

    return era * 146097 + day_of_era - 719468 + 134774;
}

uint64_t to_filetime(const dos64_time &t)
{
    if(!t.year) return 0;

    const int64_t seconds = days_from_1601(t.year, t.month, t.day) * 86400 + t.hour * 3600 + t.minute * 60 + t.second;

    return static_cast<uint64_t>(seconds) * 10000000ULL + t.hundredths * 100000ULL;
}

dos64_time from_filetime(uint64_t filetime)
{
    dos64_time t       = {};
    uint64_t   seconds = filetime / 10000000ULL;
    int64_t    days    = static_cast<int64_t>(seconds / 86400) - 134774 + 719468;

    t.hundredths = static_cast<uint8_t>(filetime / 100000ULL % 100);
    t.hour       = static_cast<uint8_t>(seconds % 86400 / 3600);
    t.minute     = static_cast<uint8_t>(seconds % 3600 / 60);
    t.second     = static_cast<uint8_t>(seconds % 60);

    const int64_t  era         = (days >= 0 ? days : days - 146096) / 146097;
    const unsigned day_of_era  = static_cast<unsigned>(days - era * 146097);
    const unsigned year_of_era = (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
    const unsigned day_of_year = day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    const unsigned mp          = (5 * day_of_year + 2) / 153;
    const unsigned month       = mp < 10 ? mp + 3 : mp - 9;

    t.day   = static_cast<uint8_t>(day_of_year - (153 * mp + 2) / 5 + 1);
    t.month = static_cast<uint8_t>(month);
    t.year  = static_cast<uint16_t>(static_cast<int64_t>(year_of_era) + era * 400 + (month <= 2));
    return t;
}

/** A time as the find functions give it: a FILETIME, or with format 1 the DOS time and date in its low dword. */
uint64_t find_time(const dos64_time &t, uint16_t format)
{ return format == 1 ? static_cast<uint64_t>(packed_date(t)) << 16 | packed_time(t) : to_filetime(t); }

void put32(uint8_t *at, uint32_t value) { std::memcpy(at, &value, 4); }

void put64(uint8_t *at, uint64_t value) { std::memcpy(at, &value, 8); }

/// Searches of AX=714Eh, until AX=71A1h ends them.
constexpr size_t              SEARCHES            = 32;
constexpr uint16_t            FIRST_SEARCH_HANDLE = 0x4000;
std::array<int64_t, SEARCHES> searches            = []
{
    std::array<int64_t, SEARCHES> a{};
    a.fill(-1);
    return a;
}();
std::array<uint8_t, SEARCHES> required;  ///< The attributes each search's matches must have.

/** The next match of a search that has the attributes it requires, as a WIN32_FIND_DATA at ES:DI. */
bool next_match(size_t slot, dos64_find_data &found, bool have_entry)
{
    for(;;)
    {
        if(!have_entry && dos64_syscall(DOS64_SYS_FIND_NEXT, static_cast<uint64_t>(searches[slot]),
                                        reinterpret_cast<uint64_t>(&found), 0, 0, 0, 0) < 0)
            return false;

        have_entry = false;

        if((found.info.attributes & required[slot]) == required[slot]) return true;
    }
}

void write_find_data(const dos64_find_data &found, uint16_t format)
{
    uint8_t data[318] = {};

    put32(data, found.info.attributes);
    put64(data + 0x04, find_time(found.info.created, format));
    put64(data + 0x0C, find_time(found.info.accessed, format));
    put64(data + 0x14, find_time(found.info.modified, format));
    put32(data + 0x1C, static_cast<uint32_t>(found.info.size >> 32));
    put32(data + 0x20, static_cast<uint32_t>(found.info.size));

    // A long name the code page does not spell is given by its alias, as both names, which the program can give back.
    const std::string alias = to_dos(found.short_name);
    std::string       name  = to_dos_exactly(found.name);

    if(name.empty()) name = alias.empty() ? to_dos(found.name) : alias;

    std::memcpy(data + 0x2C, name.data(), std::min<size_t>(name.size(), MAX_PATH - 1));

    // The short name only when it is not the long one.
    if(!alias.empty() && dos64_stricmp(alias.c_str(), name.c_str()) != 0)
        std::memcpy(data + 0x130, alias.data(), std::min<size_t>(alias.size(), 13));

    MEM_BlockWrite(SegPhys(es) + reg_di, data, sizeof(data));
}

void find_first()
{
    const std::string path = absolute(read_string(SegPhys(ds) + reg_dx));

    if(path.empty()) return;

    const auto slot = static_cast<size_t>(std::find(searches.begin(), searches.end(), -1) - searches.begin());

    if(slot == SEARCHES) return fail_with(DOSERR_TOO_MANY_OPEN_FILES);

    dos64_find_data found   = {};
    const uint8_t   allowed = reg_cl & (DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY);
    int64_t         handle =
        dos64_syscall(DOS64_SYS_FIND_FIRST, arg(path), allowed, reinterpret_cast<uint64_t>(&found), 0, 0, 0);

    if(handle < 0) return fail_native(handle == -DOS64_E_NO_MORE_FILES ? -DOS64_E_FILE_NOT_FOUND : handle);

    searches[slot] = handle;
    required[slot] = reg_ch;

    if(!next_match(slot, found, true))
    {
        dos64_syscall(DOS64_SYS_FIND_CLOSE, static_cast<uint64_t>(handle), 0, 0, 0, 0, 0);
        searches[slot] = -1;
        return fail_with(DOSERR_FILE_NOT_FOUND);
    }

    write_find_data(found, reg_si);
    reg_ax = static_cast<uint16_t>(FIRST_SEARCH_HANDLE + slot);
    reg_cx = 0;
    succeed();
}

/** The slot of a search handle in BX, or SEARCHES. */
size_t search_slot()
{
    const size_t slot = static_cast<size_t>(reg_bx - FIRST_SEARCH_HANDLE);

    return reg_bx >= FIRST_SEARCH_HANDLE && slot < SEARCHES && searches[slot] >= 0 ? slot : SEARCHES;
}

void find_next()
{
    const size_t    slot  = search_slot();
    dos64_find_data found = {};

    if(slot == SEARCHES) return fail_with(DOSERR_INVALID_HANDLE);
    if(!next_match(slot, found, false)) return fail_with(DOSERR_NO_MORE_FILES);

    write_find_data(found, reg_si);
    reg_cx = 0;
    succeed();
}

void find_close()
{
    const size_t slot = search_slot();

    if(slot == SEARCHES) return fail_with(DOSERR_INVALID_HANDLE);

    dos64_syscall(DOS64_SYS_FIND_CLOSE, static_cast<uint64_t>(searches[slot]), 0, 0, 0, 0, 0);
    searches[slot] = -1;
    succeed();
}

/** A function of one path at DS:DX. */
void path_call(uint64_t function)
{
    const std::string path = absolute(read_string(SegPhys(ds) + reg_dx));

    if(path.empty()) return;

    const int64_t result = dos64_syscall(function, arg(path), 0, 0, 0, 0, 0);

    if(result < 0) return fail_native(result);
    succeed();
}

void change_directory()
{
    const std::string path = absolute(read_string(SegPhys(ds) + reg_dx));
    std::string       short_path;

    if(path.empty()) return;

    const int64_t result = other_form(DOS64_SYS_SHORT_NAME, path, short_path);

    if(result < 0) return fail_native(result);
    if(!DOS_ChangeDir(to_dos(short_path).c_str())) return fail_with(dos.errorcode);
    succeed();
}

void delete_files()
{
    const std::string name = read_string(SegPhys(ds) + reg_dx);

    // SI=0 takes no wildcards.
    if(!reg_si && name.find_first_of("*?") != std::string::npos) return fail_with(DOSERR_FILE_NOT_FOUND);

    const std::string path = absolute(name);

    if(path.empty()) return;

    const int64_t result = dos64_syscall(DOS64_SYS_DELETE, arg(path), 0, 0, 0, 0, 0);

    if(result < 0) return fail_native(result);
    succeed();
}

void attributes_and_times()
{
    const std::string path = absolute(read_string(SegPhys(ds) + reg_dx));

    if(path.empty()) return;

    dos64_file_info info = {};
    int64_t         result;

    // The functions that set something.
    if(reg_bl == 1 || reg_bl == 3 || reg_bl == 5 || reg_bl == 7)
    {
        dos64_time time = from_packed(reg_di, reg_bl == 5 ? 0 : reg_cx, reg_bl == 7 ? static_cast<uint8_t>(reg_si) : 0);

        if(reg_bl == 1)
            result = dos64_syscall(DOS64_SYS_SET_ATTRIBUTES, arg(path), reg_cx & 0x27, 0, 0, 0, 0);
        else
            result = dos64_syscall(DOS64_SYS_SET_TIMES, arg(path), reg_bl == 7 ? reinterpret_cast<uint64_t>(&time) : 0,
                                   reg_bl == 3 ? reinterpret_cast<uint64_t>(&time) : 0,
                                   reg_bl == 5 ? reinterpret_cast<uint64_t>(&time) : 0, 0, 0);

        if(result < 0) return fail_native(result);
        return succeed();
    }

    if(reg_bl > 8) return fail_with(DOSERR_FUNCTION_NUMBER_INVALID);

    if((result = dos64_syscall(DOS64_SYS_GET_INFO, arg(path), reinterpret_cast<uint64_t>(&info), 0, 0, 0, 0)) < 0)
        return fail_native(result);

    switch(reg_bl)
    {
        case 0:
            reg_cx = info.attributes;
            break;
        case 2:
            reg_ax = static_cast<uint16_t>(info.size);
            reg_dx = static_cast<uint16_t>(info.size >> 16);
            break;
        case 4:
            reg_cx = packed_time(info.modified);
            reg_di = packed_date(info.modified);
            break;
        case 6:
            reg_di = packed_date(info.accessed);
            break;
        case 8:
            reg_cx = packed_time(info.created);
            reg_di = packed_date(info.created);
            reg_si = static_cast<uint16_t>(info.created.second % 2 * 100 + info.created.hundredths);
            break;
    }

    succeed();
}

void current_directory()
{
    const uint8_t drive = reg_dl ? static_cast<uint8_t>(reg_dl - 1) : DOS_GetDefaultDrive();

    if(!VDM_IsDos64Drive(drive)) return fail_with(DOSERR_INVALID_DRIVE);

    std::string long_path;
    std::string path = std::string{static_cast<char>('A' + drive), ':', '\\'} + to_utf8(Drives.at(drive)->curdir);

    if(other_form(DOS64_SYS_TRUENAME, path, long_path) < 0 || long_path.size() < 3) long_path = path;

    const std::string shown = dos_path(long_path, path);

    write_string(SegPhys(ds) + reg_si, shown.size() > 3 ? shown.substr(3) : std::string{}, MAX_PATH);
    succeed();
}

void rename_file()
{
    const std::string from = absolute(read_string(SegPhys(ds) + reg_dx));

    if(from.empty()) return;

    const std::string to = absolute(read_string(SegPhys(es) + reg_di));

    if(to.empty()) return;

    const int64_t result = dos64_syscall(DOS64_SYS_RENAME, arg(from), arg(to), 0, 0, 0, 0);

    if(result < 0) return fail_native(result);
    succeed();
}

void true_name()
{
    const std::string path = absolute(read_string(SegPhys(ds) + reg_si));
    std::string       out;

    if(path.empty()) return;

    if((reg_cl & 3) == 1)
    {
        const int64_t result = other_form(DOS64_SYS_SHORT_NAME, path, out);

        if(result < 0) return fail_native(result);
    }
    else if(other_form(DOS64_SYS_TRUENAME, path, out) < 0)
    {
        // The full path of a file that is not there yet is the path made whole.
        if((reg_cl & 3) == 2) return fail_with(DOSERR_FILE_NOT_FOUND);
        out = path;
    }

    // The short form is in the code page already; the long one by its aliases where the code page cannot spell it.
    write_string(SegPhys(es) + reg_di, (reg_cl & 3) == 1 ? to_dos(out) : dos_path(out, path), MAX_PATH + 1);
    succeed();
}

void open_or_create()
{
    const std::string path = absolute(read_string(SegPhys(ds) + reg_si));

    if(path.empty()) return;

    const uint16_t action     = reg_dx;
    int64_t        attributes = dos64_syscall(DOS64_SYS_GET_ATTRIBUTES, arg(path), 0, 0, 0, 0, 0);
    uint16_t       taken;

    if(attributes >= 0)
    {
        if(attributes & DOS64_ATTR_DIRECTORY) return fail_with(DOSERR_ACCESS_DENIED);
        if(!(action & 3)) return fail_with(DOSERR_FILE_ALREADY_EXISTS);

        taken = 1;

        if((action & 3) == 2)
        {
            int64_t handle =
                dos64_syscall(DOS64_SYS_OPEN, arg(path), DOS64_OPEN_WRITE | DOS64_OPEN_TRUNCATE, 0, 0, 0, 0);

            if(handle < 0) return fail_native(handle);

            dos64_syscall(DOS64_SYS_CLOSE, static_cast<uint64_t>(handle), 0, 0, 0, 0, 0);
            taken = 3;
        }
    }
    else
    {
        if(attributes != -DOS64_E_FILE_NOT_FOUND) return fail_native(attributes);
        if(!(action & 0x10)) return fail_with(DOSERR_FILE_NOT_FOUND);

        int64_t handle = dos64_syscall(DOS64_SYS_CREATE, arg(path), reg_cx & 0x27, 0, 0, 0, 0);

        if(handle < 0) return fail_native(handle);

        dos64_syscall(DOS64_SYS_CLOSE, static_cast<uint64_t>(handle), 0, 0, 0, 0, 0);
        taken = 2;
    }

    // DOSBox's DOS opens it by its short name, so the handle is like any other.
    std::string short_path;
    int64_t     result = other_form(DOS64_SYS_SHORT_NAME, path, short_path);
    uint16_t    entry  = 0;

    if(result < 0) return fail_native(result);
    if(!DOS_OpenFile(to_dos(short_path).c_str(), static_cast<uint8_t>(reg_bx), &entry)) return fail_with(dos.errorcode);

    reg_ax = entry;
    reg_cx = taken;
    succeed();
}

void volume_information()
{
    const std::string root  = read_string(SegPhys(ds) + reg_dx);
    const uint8_t     drive = root.size() >= 2 && root[1] == ':'
                                  ? static_cast<uint8_t>(std::toupper(static_cast<unsigned char>(root[0])) - 'A')
                                  : DOS_GetDefaultDrive();
    dos64_drive_info  info  = {};

    if(!VDM_IsDos64Drive(drive) ||
       dos64_syscall(DOS64_SYS_DRIVE_INFO, drive + 1ULL, reinterpret_cast<uint64_t>(&info), 0, 0, 0, 0) < 0)
        return fail_with(DOSERR_INVALID_DRIVE);

    // Windows 95 calls FAT12 and FAT16 both FAT.
    std::string name = info.filesystem;

    if(name == "FAT12" || name == "FAT16") name = "FAT";
    if(reg_cx) write_string(SegPhys(es) + reg_di, name, reg_cx);

    reg_bx = 0x4006;  // Case kept, names in Unicode on the disk, long name functions.
    reg_cx = 255;
    reg_dx = MAX_PATH;
    succeed();
}

void handle_information()
{
    const uint8_t real = RealHandle(reg_bx);

    if(real >= Files.size() || !Files[real]) return fail_with(DOSERR_INVALID_HANDLE);

    const int64_t   native = VDM_NativeHandle(*Files[real]);
    dos64_file_info info   = {};

    if(native < 0 || dos64_syscall(DOS64_SYS_FILE_INFO, static_cast<uint64_t>(native),
                                   reinterpret_cast<uint64_t>(&info), 0, 0, 0, 0) < 0)
        return fail_with(DOSERR_FUNCTION_NUMBER_INVALID);

    dos64_drive_info drive = {};

    dos64_syscall(DOS64_SYS_DRIVE_INFO, info.drive + 1ULL, reinterpret_cast<uint64_t>(&drive), 0, 0, 0, 0);

    uint8_t data[52] = {};

    put32(data, info.attributes);
    put64(data + 0x04, to_filetime(info.created));
    put64(data + 0x0C, to_filetime(info.accessed));
    put64(data + 0x14, to_filetime(info.modified));
    put32(data + 0x1C, drive.serial);
    put32(data + 0x20, static_cast<uint32_t>(info.size >> 32));
    put32(data + 0x24, static_cast<uint32_t>(info.size));
    put32(data + 0x28, 1);
    MEM_BlockWrite(SegPhys(ds) + reg_dx, data, sizeof(data));
    succeed();
}

void time_conversion()
{
    if(reg_bl == 0)
    {
        uint64_t filetime = 0;

        MEM_BlockRead(SegPhys(ds) + reg_si, &filetime, sizeof(filetime));

        const dos64_time t = from_filetime(filetime);

        reg_cx = packed_time(t);
        reg_dx = packed_date(t);
        reg_bh = static_cast<uint8_t>(t.second % 2 * 100 + t.hundredths);
        return succeed();
    }

    if(reg_bl != 1) return fail_with(DOSERR_FUNCTION_NUMBER_INVALID);

    const uint64_t filetime = to_filetime(from_packed(reg_dx, reg_cx, reg_bh));

    MEM_BlockWrite(SegPhys(es) + reg_di, &filetime, sizeof(filetime));
    succeed();
}

/** A short name made from a long one, as Windows 95 makes the first: NAME~1.EXT when it has to be cut. */
void generate_short_name()
{
    const std::string name = read_string(SegPhys(ds) + reg_si);
    const size_t      dot  = name.find_last_of('.');
    std::string       base, extension;
    bool              lossy = false;

    auto clean = [&lossy](const std::string &part)
    {
        std::string out;

        for(char c : part)
        {
            const auto u = static_cast<unsigned char>(c);

            if(c == ' ' || c == '.')
            {
                lossy = true;
                continue;
            }

            if(std::strchr("+,;=[]", c))
            {
                out += '_';
                lossy = true;
                continue;
            }

            out += static_cast<char>(std::toupper(u));
        }

        return out;
    };

    base      = clean(dot == std::string::npos || dot == 0 ? name : name.substr(0, dot));
    extension = dot == std::string::npos || dot == 0 ? std::string{} : clean(name.substr(dot + 1));

    if(base.size() > 8 || extension.size() > 3) lossy = true;
    if(extension.size() > 3) extension.resize(3);
    if(lossy) base = base.substr(0, std::min<size_t>(base.size(), 6)) + "~1";

    if(reg_dh == 0)
    {
        // The 11 characters of an FCB, padded with spaces.
        std::string fcb = base + std::string(8 - std::min<size_t>(base.size(), 8), ' ');

        fcb.resize(8);
        fcb += extension + std::string(3 - extension.size(), ' ');
        write_string(SegPhys(es) + reg_di, fcb, 12);
    }
    else
        write_string(SegPhys(es) + reg_di, extension.empty() ? base : base + "." + extension, 13);

    succeed();
}

}  // namespace

void VDM_LongNameFunction()
{
    switch(reg_al)
    {
        case 0x0D:  // Reset the drive: DOS64 writes what it caches itself.
            succeed();
            break;
        case 0x39:
            path_call(DOS64_SYS_MKDIR);
            break;
        case 0x3A:
            path_call(DOS64_SYS_RMDIR);
            break;
        case 0x3B:
            change_directory();
            break;
        case 0x41:
            delete_files();
            break;
        case 0x43:
            attributes_and_times();
            break;
        case 0x47:
            current_directory();
            break;
        case 0x4E:
            find_first();
            break;
        case 0x4F:
            find_next();
            break;
        case 0x56:
            rename_file();
            break;
        case 0x60:
            true_name();
            break;
        case 0x6C:
        case 0xA9:
            open_or_create();
            break;
        case 0xA0:
            volume_information();
            break;
        case 0xA1:
            find_close();
            break;
        case 0xA6:
            handle_information();
            break;
        case 0xA7:
            time_conversion();
            break;
        case 0xA8:
            generate_short_name();
            break;
        default:
            // As DOS without long names answers.
            fail_with(0x7100);
            break;
    }
}
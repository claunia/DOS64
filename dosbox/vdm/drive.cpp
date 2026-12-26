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
 * @file drive.cpp
 * @brief DOS64's drives under the same letters in the VDM.
 *
 * A DOSBox drive class that does everything through DOS64's file API rather than the C library's view of a host
 * directory: names are DOS64's own, so a short name a DOS program sees is the one the file system stores, and
 * attributes, times, labels and free space are the file system's. DOSBox gives the drive paths relative to its root
 * in 8.3 names, in the bytes of the code page, as DOS programs give them; DOS64 takes them in UTF-8, and gives back
 * names, labels and directories in UTF-8, which DOS programs see in the code page again.
 */

#include "drive.h"

#include "cdrom.h"
#include "critical.h"

#include "dos/dos.h"
#include "dos/dos_mscdex.h"
#include "dos/dos_system.h"
#include "hardware/memory.h"
#include "misc/cross.h"
#include "misc/logging.h"
#include "misc/unicode.h"

#include <dos64.h>
#include <ioctl.h>

#include <array>
#include <cstring>
#include <memory>
#include <string>

namespace
{

/** A DOS64 call for the DOS program: the critical errors it meets go to the program's INT 24h (D264). */
int64_t sys(uint64_t number, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f)
{ return VDM_CriticalCall(number, a, b, c, d, e, f, -DOS64_E_FAIL_ON_CRITICAL); }

/** Text of DOS programs, in the code page's bytes, in UTF-8 for DOS64. */
std::string to_utf8(const std::string &dos) { return dos_to_utf8(dos, DosStringConvertMode::NoSpecialCharacters); }

/** DOS64's UTF-8 in the code page, for DOS programs; 8.3 names and labels are made in it, so they are spelled. */
std::string to_dos(const std::string &utf8)
{ return utf8_to_dos(utf8, DosStringConvertMode::NoSpecialCharacters, UnicodeFallback::Simple); }

/** DOS64's error as DOSBox's DOS error; returns false for the caller to pass on. */
bool fail(int64_t result)
{
    DOS_SetError(static_cast<uint16_t>(-result));
    return false;
}

uint16_t packed_date(const dos64_time &t)
{ return t.year < 1980 ? 0x21 : static_cast<uint16_t>((t.year - 1980) << 9 | t.month << 5 | t.day); }

uint16_t packed_time(const dos64_time &t) { return static_cast<uint16_t>(t.hour << 11 | t.minute << 5 | t.second / 2); }

dos64_time unpacked(uint16_t date, uint16_t time)
{
    dos64_time t = {};

    t.year   = static_cast<uint16_t>(1980 + (date >> 9));
    t.month  = static_cast<uint8_t>(date >> 5 & 15);
    t.day    = static_cast<uint8_t>(date & 31);
    t.hour   = static_cast<uint8_t>(time >> 11);
    t.minute = static_cast<uint8_t>(time >> 5 & 63);
    t.second = static_cast<uint8_t>((time & 31) * 2);
    return t;
}

class Dos64File final : public DOS_File
{
public:
    Dos64File(const char *dos_name, int64_t handle_, uint8_t open_flags, const dos64_file_info &info) : handle(handle_)
    {
        SetName(dos_name);
        flags = open_flags;
        date  = packed_date(info.modified);
        time  = packed_time(info.modified);
        attr  = info.attributes;
    }

    bool Read(uint8_t *data, uint16_t *size) override
    {
        if((flags & 0xF) == OPEN_WRITE)
        {
            DOS_SetError(DOSERR_ACCESS_DENIED);
            return false;
        }

        // Ignore takes the read as done, as DOS took it.
        int64_t result = VDM_CriticalCall(DOS64_SYS_READ, static_cast<uint64_t>(handle),
                                          reinterpret_cast<uint64_t>(data), *size, 0, 0, 0, *size);

        if(result < 0) return fail(result);

        *size = static_cast<uint16_t>(result);
        return true;
    }

    bool Write(uint8_t *data, uint16_t *size) override
    {
        if((flags & 0xF) == OPEN_READ || (flags & 0xF) == OPEN_READ_NO_MOD)
        {
            DOS_SetError(DOSERR_ACCESS_DENIED);
            return false;
        }

        // Writing nothing sets the file's size to the position, as on DOS.
        int64_t result = *size ? VDM_CriticalCall(DOS64_SYS_WRITE, static_cast<uint64_t>(handle),
                                                  reinterpret_cast<uint64_t>(data), *size, 0, 0, 0, *size)
                               : sys(DOS64_SYS_TRUNCATE, static_cast<uint64_t>(handle), 0, 0, 0, 0, 0);

        if(result < 0) return fail(result);

        if(*size) *size = static_cast<uint16_t>(result);
        return true;
    }

    bool Seek(uint32_t *position, uint32_t type) override
    {
        // DOS offsets are 32-bit and wrap, a negative one from the current place or the end included.
        int64_t offset = type == DOS_SEEK_SET ? static_cast<int64_t>(*position)
                                              : static_cast<int64_t>(static_cast<int32_t>(*position));
        int64_t result =
            sys(DOS64_SYS_SEEK, static_cast<uint64_t>(handle), static_cast<uint64_t>(offset), type, 0, 0, 0);

        if(result < 0) return fail(result);

        *position = static_cast<uint32_t>(result);
        return true;
    }

    void Close() override
    {
        stamp();

        if(handle < 0) return;

        // Only the last reference closes the file; closing another, as a duplicated handle, commits it, as on DOS.
        if(refCtr == 1)
        {
            sys(DOS64_SYS_CLOSE, static_cast<uint64_t>(handle), 0, 0, 0, 0, 0);
            handle = -1;
        }
        else
            sys(DOS64_SYS_FLUSH, static_cast<uint64_t>(handle), 0, 0, 0, 0, 0);
    }

    /** INT 21h AH=68h: the file's directory entry, with the time a write or the program gave it, written now. */
    uint16_t Commit() override
    {
        stamp();

        int64_t result = sys(DOS64_SYS_FLUSH, static_cast<uint64_t>(handle), 0, 0, 0, 0, 0);

        return result < 0 ? static_cast<uint16_t>(-result) : 0;
    }

    uint16_t GetInformation() override { return 0; }

    /** The DOS64 handle, for the VDM's long name functions. */
    int64_t Native() const { return handle; }

    bool IsOnReadOnlyMedium() const override { return false; }

    /** INT 21h AH=5Ch through DOS64's record locking, so that every program sees the lock (D264). */
    uint16_t LockRegion(uint32_t position, uint32_t length, bool unlock) override
    {
        int64_t result = sys(DOS64_SYS_LOCK, static_cast<uint64_t>(handle), position, length,
                             unlock ? DOS64_UNLOCK_RANGE : DOS64_LOCK_RANGE, 0, 0);

        return result < 0 ? static_cast<uint16_t>(-result) : 0;
    }

private:
    /** Gives the file the time DOS gives it as it is closed or committed: the time it was written, or the one set. */
    void stamp()
    {
        if(flush_time_on_close == FlushTimeOnClose::NoUpdate || handle < 0) return;

        dos64_time modified = flush_time_on_close == FlushTimeOnClose::ManuallySet
                                  ? unpacked(date, time)
                                  : unpacked(DOS_GetBiosDatePacked(), DOS_GetBiosTimePacked());

        sys(DOS64_SYS_SET_FILE_TIMES, static_cast<uint64_t>(handle), 0, reinterpret_cast<uint64_t>(&modified), 0, 0, 0);
        flush_time_on_close = FlushTimeOnClose::NoUpdate;
    }

    int64_t handle;
};

/// Searches in progress: DOS programs may leave one unfinished, so the oldest is ended when the slots run out.
constexpr size_t SEARCHES = 64;

struct Search
{
    int64_t  handle = -1;
    uint16_t id     = 0;
};

std::array<Search, SEARCHES> searches;
uint16_t                     next_id = 1;

class Dos64Drive final : public DOS_Drive
{
public:
    explicit Dos64Drive(char letter_, const dos64_drive_info &drive_info) : letter(letter_), drive(drive_info)
    {
        type = drive.kind == DOS64_DRIVE_CDROM ? DosDriveType::Cdrom : DosDriveType::Local;
        std::snprintf(info, sizeof(info), "DOS64 %c:", letter);
    }

    std::unique_ptr<DOS_File> FileOpen(const char *name, uint8_t open_flags) override
    {
        uint64_t access = (open_flags & 0xF) == OPEN_WRITE       ? DOS64_OPEN_WRITE
                          : (open_flags & 0xF) == OPEN_READWRITE ? DOS64_OPEN_READ_WRITE
                                                                 : DOS64_OPEN_READ;

        // The sharing mode, in the same bits as DOS's (D264); a network FCB's, 70h, is compatibility mode.
        if((open_flags & DOS64_OPEN_SHARE) <= DOS64_OPEN_SHARE_DENY_NONE) access |= open_flags & DOS64_OPEN_SHARE;

        return open(name, sys(DOS64_SYS_OPEN, path(name), access, 0, 0, 0, 0), open_flags);
    }

    std::unique_ptr<DOS_File> FileCreate(const char *name, FatAttributeFlags attributes) override
    { return open(name, sys(DOS64_SYS_CREATE, path(name), attributes._data & 0x27, 0, 0, 0, 0), OPEN_READWRITE); }

    bool FileUnlink(const char *name) override { return call(DOS64_SYS_DELETE, name); }

    bool RemoveDir(const char *dir) override { return call(DOS64_SYS_RMDIR, dir); }

    bool MakeDir(const char *dir) override { return call(DOS64_SYS_MKDIR, dir); }

    bool TestDir(const char *dir) override
    {
        if(!*dir) return true;

        int64_t attributes = sys(DOS64_SYS_GET_ATTRIBUTES, path(dir), 0, 0, 0, 0, 0);

        return attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY);
    }

    bool FindFirst(const char *dir, DOS_DTA &dta, bool fcb_findfirst) override
    {
        FatAttributeFlags search_attr = {};
        char              pattern[DOS_NAMELENGTH_ASCII];

        dta.GetSearchParams(search_attr, pattern);

        // The volume label, alone or with the files of the root directory.
        if(search_attr == FatAttributeFlags::Volume || (search_attr.volume && !*dir && !fcb_findfirst))
        {
            const char *label = GetLabel();

            if(*label && wild_file_cmp(label, pattern))
            {
                dta.SetResult(label, 0, 0, 0, FatAttributeFlags::Volume);
                return true;
            }

            if(search_attr == FatAttributeFlags::Volume)
            {
                DOS_SetError(DOSERR_NO_MORE_FILES);
                return false;
            }
        }

        Search &slot = searches[next_id % SEARCHES];

        if(slot.handle >= 0) sys(DOS64_SYS_FIND_CLOSE, static_cast<uint64_t>(slot.handle), 0, 0, 0, 0, 0);

        std::string all = full(dir);

        if(all.back() != '\\') all += '\\';
        all += "*.*";

        slot.handle = sys(DOS64_SYS_FIND_FIRST, reinterpret_cast<uint64_t>(all.c_str()),
                          DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY,
                          reinterpret_cast<uint64_t>(&found), 0, 0, 0);
        slot.id     = next_id++;

        if(!next_id) next_id = 1;

        if(slot.handle < 0)
        {
            bool none = slot.handle == -DOS64_E_FILE_NOT_FOUND || slot.handle == -DOS64_E_NO_MORE_FILES;

            slot.handle = -1;
            DOS_SetError(none ? DOSERR_NO_MORE_FILES : DOSERR_PATH_NOT_FOUND);
            return false;
        }

        dta.SetDirID(slot.id);
        return match(dta, slot, true);
    }

    bool FindNext(DOS_DTA &dta) override
    {
        Search &slot = searches[dta.GetDirID() % SEARCHES];

        if(slot.id != dta.GetDirID() || slot.handle < 0)
        {
            DOS_SetError(DOSERR_NO_MORE_FILES);
            return false;
        }

        return match(dta, slot, false);
    }

    bool GetFileAttr(const char *name, FatAttributeFlags *attributes) override
    {
        int64_t result = sys(DOS64_SYS_GET_ATTRIBUTES, path(name), 0, 0, 0, 0, 0);

        if(result < 0) return fail(result);

        *attributes = static_cast<uint8_t>(result);
        return true;
    }

    bool SetFileAttr(const char *name, const FatAttributeFlags attributes) override
    {
        int64_t result = sys(DOS64_SYS_SET_ATTRIBUTES, path(name), attributes._data & 0x27, 0, 0, 0, 0);

        return result < 0 ? fail(result) : true;
    }

    bool Rename(const char *old_name, const char *new_name) override
    {
        std::string old_path = full(old_name), new_path = full(new_name);
        int64_t     result = sys(DOS64_SYS_RENAME, reinterpret_cast<uint64_t>(old_path.c_str()),
                                 reinterpret_cast<uint64_t>(new_path.c_str()), 0, 0, 0, 0);

        return result < 0 ? fail(result) : true;
    }

    bool AllocationInfo(uint16_t *bytes_sector, uint8_t *sectors_cluster, uint16_t *total_clusters,
                        uint16_t *free_clusters) override
    {
        dos64_drive_info now = {};

        VDM_FloppyLetter(static_cast<uint8_t>(letter - 'A'));

        if(sys(DOS64_SYS_DRIVE_INFO, static_cast<uint64_t>(letter - 'A' + 1), reinterpret_cast<uint64_t>(&now), 0, 0, 0,
               0) < 0)
            now = drive;

        // As MS-DOS 7 does for drives over 2 GB: the sizes are scaled to fit in 16 bits, and capped.
        uint64_t sector_count = now.cluster_size / 512 ? now.cluster_size / 512 : 1;
        uint64_t total = now.clusters, free = now.free_clusters;

        while(total > 0xFFFF && sector_count < 128)
        {
            sector_count *= 2;
            total /= 2;
            free /= 2;
        }

        *bytes_sector    = 512;
        *sectors_cluster = static_cast<uint8_t>(sector_count);
        *total_clusters  = static_cast<uint16_t>(total > 0xFFFF ? 0xFFFF : total);
        *free_clusters   = static_cast<uint16_t>(free > 0xFFFF ? 0xFFFF : free);
        return true;
    }

    bool FileExists(const char *name) override
    {
        int64_t attributes = sys(DOS64_SYS_GET_ATTRIBUTES, path(name), 0, 0, 0, 0, 0);

        return attributes >= 0 && !(attributes & DOS64_ATTR_DIRECTORY);
    }

    uint8_t GetMediaByte() override { return drive.kind == DOS64_DRIVE_FLOPPY ? 0xF0 : 0xF8; }

    // The volume's serial number and file system, as Get Media ID gives them, read again for a disk changed since.
    uint32_t GetSerialNumber() override
    {
        dos64_drive_info now;

        return dos64_get_drive_info(letter - 'A' + 1, &now) >= 0 ? now.serial : drive.serial;
    }

    const char *GetFileSystemName() override
    {
        dos64_drive_info now;

        if(dos64_get_drive_info(letter - 'A' + 1, &now) >= 0)
            std::snprintf(filesystem, sizeof(filesystem), "%s", now.filesystem);

        return filesystem;
    }

    void EmptyCache() override {}

    bool IsReadOnly() const override { return drive.kind == DOS64_DRIVE_CDROM; }

    bool IsRemote() override { return drive.kind == DOS64_DRIVE_CDROM; }

    bool IsRemovable() override { return drive.kind == DOS64_DRIVE_FLOPPY || drive.kind == DOS64_DRIVE_CDROM; }

    Bits UnMount() override { return 0; }

    const char *GetLabel() override
    {
        dos64_drive_info now = {};

        if(sys(DOS64_SYS_DRIVE_INFO, static_cast<uint64_t>(letter - 'A' + 1), reinterpret_cast<uint64_t>(&now), 0, 0, 0,
               0) >= 0)
            std::memcpy(drive.label, now.label, sizeof(drive.label));

        // DOS labels are 11 characters, in the code page, with a dot after the eighth as DOSBox keeps them.
        std::string name = to_dos(drive.label);

        if(name.size() > 8) name = name.substr(0, 8) + "." + name.substr(8, 3);

        std::snprintf(label, sizeof(label), "%s", name.c_str());
        return label;
    }

private:
    /** The DOS64 path, in UTF-8, of a path relative to the drive's root, in the code page. */
    std::string full(const char *relative) const
    {
        std::string out = {letter, ':', '\\'};

        // A single floppy drive's other letter asks for its diskette on the VDM's screen.
        VDM_FloppyLetter(static_cast<uint8_t>(letter - 'A'));

        out += to_utf8(relative);
        return out;
    }

    /** The same, kept until the next call, as a syscall argument. */
    uint64_t path(const char *relative)
    {
        scratch = full(relative);
        return reinterpret_cast<uint64_t>(scratch.c_str());
    }

    bool call(uint64_t number, const char *name)
    {
        int64_t result = sys(number, path(name), 0, 0, 0, 0, 0);

        return result < 0 ? fail(result) : true;
    }

    std::unique_ptr<DOS_File> open(const char *name, int64_t handle, uint8_t open_flags)
    {
        if(handle < 0)
        {
            fail(handle);
            return nullptr;
        }

        dos64_file_info file_info = {};

        sys(DOS64_SYS_FILE_INFO, static_cast<uint64_t>(handle), reinterpret_cast<uint64_t>(&file_info), 0, 0, 0, 0);

        auto file = std::make_unique<Dos64File>(name, handle, open_flags, file_info);

        file->SetDrive(static_cast<uint8_t>(letter - 'A'));
        return file;
    }

    /** Gives the DTA the next entry that matches its pattern and attributes. */
    bool match(DOS_DTA &dta, Search &slot, bool have_entry)
    {
        FatAttributeFlags search_attr = {};
        char              pattern[DOS_NAMELENGTH_ASCII];

        dta.GetSearchParams(search_attr, pattern);

        for(;;)
        {
            if(!have_entry && sys(DOS64_SYS_FIND_NEXT, static_cast<uint64_t>(slot.handle),
                                  reinterpret_cast<uint64_t>(&found), 0, 0, 0, 0) < 0)
            {
                sys(DOS64_SYS_FIND_CLOSE, static_cast<uint64_t>(slot.handle), 0, 0, 0, 0, 0);
                slot.handle = -1;
                DOS_SetError(DOSERR_NO_MORE_FILES);
                return false;
            }

            have_entry = false;

            // DOS programs see the short name, in the code page: its UTF-8 bytes were longer than the DTA's 13 for
            // characters above 7Fh, which left the entry out, or showed them as other characters. A long name without
            // one is left out.
            const std::string name = to_dos(*found.short_name ? found.short_name : found.name);

            if(name.size() >= DOS_NAMELENGTH_ASCII || !wild_file_cmp(name.c_str(), pattern)) continue;

            const uint8_t attributes = found.info.attributes;

            if(((attributes & DOS64_ATTR_DIRECTORY) && !search_attr.directory) ||
               ((attributes & DOS64_ATTR_HIDDEN) && !search_attr.hidden) ||
               ((attributes & DOS64_ATTR_SYSTEM) && !search_attr.system))
                continue;

            dta.SetResult(name.c_str(), static_cast<uint32_t>(found.info.size), packed_date(found.info.modified),
                          packed_time(found.info.modified), attributes);
            return true;
        }
    }

    char             letter;
    char             filesystem[16] = "";
    dos64_drive_info drive;
    std::string      scratch;
    dos64_find_data  found     = {};
    char             label[16] = {};
};

}  // namespace

int64_t VDM_NativeHandle(const DOS_File &file)
{
    const auto *ours = dynamic_cast<const Dos64File *>(&file);

    return ours ? ours->Native() : -1;
}

bool VDM_IsDos64Drive(uint8_t drive)
{ return drive < Drives.size() && dynamic_cast<const Dos64Drive *>(Drives.at(drive).get()) != nullptr; }

/**
 * A drive's current directory as DOSBox keeps it: 8.3 names in the code page, without the drive and the first
 * backslash.
 */
static void follow_directory(DOS_Drive &drive, char letter)
{
    char long_path[DOS_PATHLENGTH * 4], short_path[DOS_PATHLENGTH * 2];

    if(sys(DOS64_SYS_GETCWD, static_cast<uint64_t>(letter - 'A' + 1), reinterpret_cast<uint64_t>(long_path),
           sizeof(long_path), 0, 0, 0) < 0 ||
       sys(DOS64_SYS_SHORT_NAME, reinterpret_cast<uint64_t>(long_path), reinterpret_cast<uint64_t>(short_path),
           sizeof(short_path), 0, 0, 0) < 0 ||
       std::strlen(short_path) < 3)
        return;

    const std::string directory = to_dos(short_path + 3);

    if(directory.size() < DOS_PATHLENGTH) drive.SetDir(directory.c_str());
}

bool VDM_MountDrive(uint8_t drive)
{
    dos64_drive_info info = {};

    if(drive >= 'Z' - 'A' || sys(DOS64_SYS_DRIVE_INFO, drive + 1ULL, reinterpret_cast<uint64_t>(&info), 0, 0, 0, 0) < 0)
        return false;

    Drives.at(drive) = std::make_shared<Dos64Drive>(static_cast<char>('A' + drive), info);
    mem_writeb(RealToPhysical(dos.tables.mediaid) + drive * 9, Drives.at(drive)->GetMediaByte());
    return true;
}

void VDM_UnmountDrive(uint8_t drive)
{
    if(MSCDEX_HasDrive(static_cast<char>('A' + drive))) MSCDEX_RemoveDrive(static_cast<char>('A' + drive));

    if(VDM_IsDos64Drive(drive)) Drives.at(drive).reset();
}

void VDM_MountDrives()
{
    // The letter a single floppy drive is, where DOS kept it (D268).
    if(const int64_t floppy = dos64_floppy_letter(0); floppy > 0) mem_writeb(0x504, static_cast<uint8_t>(floppy - 1));

    for(char letter = 'A'; letter < 'Z'; letter++)
    {
        const auto       index = static_cast<uint8_t>(letter - 'A');
        dos64_drive_info info  = {};

        // The letter of a single floppy drive it is not now is mounted without asking for its diskette (D268).
        const int64_t floppy = index < 2 ? dos64_floppy_letter(0) : -1;
        int64_t result = floppy > 0 && floppy != index + 1
                             ? -DOS64_E_NOT_READY
                             : sys(DOS64_SYS_DRIVE_INFO, index + 1ULL, reinterpret_cast<uint64_t>(&info), 0, 0, 0, 0);

        // A drive without its medium is still there; so is one whose medium holds no file system, as a CD of music
        // alone, whose device says what it is.
        if(result < 0)
        {
            dos64_disk_info disk = {};

            if(result == -DOS64_E_NOT_READY)
                info.kind = letter < 'C' ? DOS64_DRIVE_FLOPPY : DOS64_DRIVE_CDROM;
            else if(dos64_ioctl(index + 1, DOS64_IOCTL_DISK_INFO, reinterpret_cast<uint64_t>(&disk)) >= 0)
                info.kind = disk.kind;
            else
                continue;
        }

        Drives.at(index) = std::make_shared<Dos64Drive>(letter, info);

        // A CD drive is MSCDEX's too: its audio and sectors go through DOS64's (D267).
        if(info.kind == DOS64_DRIVE_CDROM)
        {
            char    path[8];
            uint8_t sub_unit;

            VDM_CdromPath(letter, path);

            if(const int error = MSCDEX_AddDrive(letter, path, sub_unit); error)
                LOG_MSG("VDM: %c: is not MSCDEX's, error %d", letter, error);
        }

        if(result >= 0) follow_directory(*Drives.at(index), letter);
        mem_writeb(RealToPhysical(dos.tables.mediaid) + index * 9, Drives.at(index)->GetMediaByte());
    }
}
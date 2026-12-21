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
 * @file cdrom.cpp
 * @brief MSCDEX's CD drives on DOS64's: audio, sectors and the tray, for DOS programs (D267).
 *
 * DOSBox's MSCDEX answers INT 2Fh AX=15xxh and its device driver's requests through a CDROM_Interface for each drive.
 * The VDM gives each of DOS64's CD drives one on DOS64's calls: the table of contents, playing, pausing, resuming and
 * stopping, the Q channel and each channel's volume through DOS64_SYS_CD_AUDIO, which plays the audio on the sound
 * card or has the drive play it; sectors through DOS64_IOCTL_READ_SECTORS, 2048 bytes each (raw sectors are not
 * given); and the tray through DOS64_IOCTL_REMOVE_DISK and START STOP UNIT. MSCDEX asks for the table of contents a
 * track at a time, so it is kept for a second. Games that play their music from the disc play it, then, as the disc
 * spins in a drive DOS64 has, USB drives included.
 */

#include "cdrom.h"

#include "dos/cdrom.h"
#include "hardware/memory.h"

#include <dos64.h>
#include <ioctl.h>

#include <cstdio>
#include <cstring>
#include <vector>

namespace
{

constexpr uint64_t TOC_KEPT_MS = 1000;

class Dos64Cdrom final : public CDROM_Interface
{
public:
    bool SetDevice(const char *path) override
    {
        if(std::strncmp(path, "DOS64:", 6) || !path[6]) return false;

        drive = static_cast<unsigned>((path[6] | 0x20) - 'a' + 1);
        return drive >= 1 && drive <= 26;
    }

    bool GetUPC(unsigned char &attr, std::string &upc) override
    {
        attr = 0;
        upc.clear();
        return true;
    }

    bool GetAudioTracks(uint8_t &first, uint8_t &last, TMSF &lead_out) override
    {
        const dos64_cd_toc *t = table();

        if(!t) return false;

        first    = t->first;
        last     = t->last;
        lead_out = frames_to_msf(t->lead_out + REDBOOK_FRAME_PADDING);
        return true;
    }

    bool GetAudioTrackInfo(uint8_t track, TMSF &start, unsigned char &attr) override
    {
        const dos64_cd_toc *t = table();

        if(!t || track < t->first || track > t->last) return false;

        const dos64_cd_track &entry = t->tracks[track - t->first];

        start = frames_to_msf(entry.start + REDBOOK_FRAME_PADDING);
        attr  = static_cast<unsigned char>(entry.control << 4);
        return true;
    }

    bool GetAudioSub(unsigned char &attr, unsigned char &track, unsigned char &index, TMSF &relative,
                     TMSF &absolute) override
    {
        dos64_cd_audio_status s;

        if(!status(s)) return false;

        const dos64_cd_toc *t = table();

        attr     = t && s.track >= t->first && s.track <= t->last
                       ? static_cast<unsigned char>(t->tracks[s.track - t->first].control << 4)
                       : 0;
        track    = s.track;
        index    = s.index;
        relative = frames_to_msf(s.relative);
        absolute = frames_to_msf(s.position + REDBOOK_FRAME_PADDING);
        return true;
    }

    // Paused is playing too, as MSCDEX counts it.
    bool GetAudioStatus(bool &playing, bool &pause) override
    {
        dos64_cd_audio_status s;

        if(!status(s)) return false;

        playing = s.state != DOS64_CD_STOPPED;
        pause   = s.state == DOS64_CD_PAUSED;
        return true;
    }

    bool GetMediaTrayStatus(bool &present, bool &changed, bool &tray_open) override
    {
        dos64_drive_info info = {};

        present   = dos64_syscall(DOS64_SYS_DRIVE_INFO, drive, reinterpret_cast<uint64_t>(&info), 0, 0, 0, 0) >= 0;
        changed   = false;
        tray_open = !present;
        return true;
    }

    bool PlayAudioSector(const uint32_t start, uint32_t length) override
    { return call(DOS64_CD_PLAY, start, length) >= 0; }

    bool PauseAudio(bool resume) override { return call(resume ? DOS64_CD_RESUME : DOS64_CD_PAUSE, 0, 0) >= 0; }

    bool StopAudio() override { return call(DOS64_CD_STOP, 0, 0) >= 0; }

    // The volumes of the first two channels, as MSCDEX's programs set them: left and right.
    void ChannelControl(TCtrl control) override { call(DOS64_CD_VOLUME, control.vol[0] | control.vol[1] << 8u, 0); }

    bool ReadSector(uint8_t *buffer, const bool raw, const uint32_t sector) override
    { return ReadSectorsHost(buffer, raw, sector, 1); }

    bool ReadSectors(PhysPt buffer, const bool raw, const uint32_t sector, const uint16_t count) override
    {
        if(!count) return true;

        std::vector<uint8_t> data(count * 2048u);

        if(!ReadSectorsHost(data.data(), raw, sector, count)) return false;

        MEM_BlockWrite(buffer, data.data(), data.size());
        return true;
    }

    bool ReadSectorsHost(void *buffer, bool raw, unsigned long sector, unsigned long count) override
    {
        if(raw) return false;

        dos64_sector_request request = {};

        request.sector = sector;
        request.count  = static_cast<uint32_t>(count);
        request.buffer = buffer;
        return dos64_ioctl(drive, DOS64_IOCTL_READ_SECTORS, reinterpret_cast<uint64_t>(&request)) >= 0;
    }

    bool LoadUnloadMedia(bool unload) override
    {
        if(unload) return dos64_ioctl(drive, DOS64_IOCTL_REMOVE_DISK, 0) >= 0;

        // START STOP UNIT with LoEj and Start: the tray closes and the disc spins up.
        dos64_scsi_request request = {};

        request.cdb[0]     = 0x1B;
        request.cdb[4]     = 0x03;
        request.cdb_length = 12;
        request.direction  = DOS64_SCSI_NONE;
        return dos64_ioctl(drive, DOS64_IOCTL_SCSI, reinterpret_cast<uint64_t>(&request)) >= 0;
    }

    void InitNewMedia() override { toc_at = 0; }

    bool HasDataTrack() const override
    {
        if(!have_toc) return true;

        for(unsigned i = 0; i <= static_cast<unsigned>(toc.last - toc.first); i++)
            if(toc.tracks[i].control & DOS64_CD_TRACK_DATA) return true;

        return false;
    }

    bool HasFullMscdexSupport() override { return true; }

private:
    unsigned     drive    = 0;
    dos64_cd_toc toc      = {};
    bool         have_toc = false;
    uint64_t     toc_at   = 0;

    int64_t call(unsigned operation, uint64_t a, uint64_t b)
    { return dos64_syscall(DOS64_SYS_CD_AUDIO, drive, operation, a, b, 0, 0); }

    /** The table of contents, read again once it is a second old: NULL without a disc. */
    const dos64_cd_toc *table()
    {
        const uint64_t now = static_cast<uint64_t>(dos64_ticks());

        if(!have_toc || now - toc_at >= TOC_KEPT_MS)
        {
            toc.size = sizeof(toc);
            have_toc = call(DOS64_CD_TOC, reinterpret_cast<uint64_t>(&toc), 0) >= 0;
            toc_at   = now;
        }

        return have_toc ? &toc : nullptr;
    }

    bool status(dos64_cd_audio_status &s)
    {
        s      = {};
        s.size = sizeof(s);
        return call(DOS64_CD_STATUS, reinterpret_cast<uint64_t>(&s), 0) >= 0;
    }
};

}  // namespace

void VDM_CdromPath(char letter, char path[8]) { std::snprintf(path, 8, "DOS64:%c", letter); }

std::unique_ptr<CDROM_Interface> VDM_CdromInterface(const char *path)
{
    auto cdrom = std::make_unique<Dos64Cdrom>();

    if(!cdrom->SetDevice(path)) return {};

    return cdrom;
}
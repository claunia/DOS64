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
 * @file ifs.c
 * @brief The IFS manager's router: file system drivers, their volumes, and the calls to their FS_* entry points (D392).
 */

#include <base/string.h>
#include <nls/codepage.h>

#include "fs/ifs.h"

static ifs_fsd *fsds;  ///< In the order they were registered.
static ifs_vpb  vpbs[IFS_VPBS];
static bool     io_failed;  ///< FSH_DOVOLIO met a device's error during the FSD's call.
static uint16_t fsd_error;  ///< The last DOS error of an FSD that lib/fs has no status for, told as FS_IO_ERROR.

/** A place in FS_MOUNT's poll: an instance of an FSD, as an IFS= line or DEVLOAD made it. */
typedef struct
{
    ifs_fsd       *fsd;
    unsigned short instance;
    char           parms[IFS_PARMS];  ///< What it was made with, blanks around them taken away.
} poll_entry;

static poll_entry poll[IFS_INSTANCES];
static unsigned   poll_count;

/** Copies @p parms without the blanks around them. */
static void copy_parms(char *out, const char *parms)
{
    if(!parms) parms = "";

    while(*parms == ' ' || *parms == '\t') parms++;

    base_strlcpy(out, parms, IFS_PARMS);

    size_t length = base_strlen(out);

    while(length && (out[length - 1] == ' ' || out[length - 1] == '\t')) out[--length] = '\0';
}

bool ifs_poll_room(void) { return poll_count < IFS_INSTANCES; }

/** Puts an instance in the poll: after every other one, but before the built-in FSDs' unless it is one. */
static bool poll_add(ifs_fsd *fsd, unsigned short instance, const char *parms)
{
    if(!ifs_poll_room()) return false;

    unsigned at = poll_count;

    if(!fsd->builtin)
        while(at && poll[at - 1].fsd->builtin) at--;

    base_memmove(&poll[at + 1], &poll[at], (poll_count - at) * sizeof(poll[0]));
    poll[at].fsd      = fsd;
    poll[at].instance = instance;
    copy_parms(poll[at].parms, parms);
    poll_count++;
    return true;
}

bool ifs_register(ifs_fsd *fsd, const char *parms)
{
    if(!ifs_poll_room()) return false;

    ifs_fsd **link = &fsds;

    while(*link) link = &(*link)->next;

    fsd->next      = NULL;
    fsd->instances = 1;
    *link          = fsd;
    return poll_add(fsd, 0, parms);
}

int ifs_add_instance(ifs_fsd *fsd, const char *parms)
{
    if(!poll_add(fsd, fsd->instances, parms)) return -1;

    return fsd->instances++;
}

void ifs_unregister(ifs_fsd *fsd)
{
    for(ifs_fsd **link = &fsds; *link; link = &(*link)->next)
        if(*link == fsd)
        {
            *link = fsd->next;
            break;
        }

    unsigned kept = 0;

    for(unsigned i = 0; i < poll_count; i++)
        if(poll[i].fsd != fsd) poll[kept++] = poll[i];

    poll_count = kept;
}

void ifs_poll_requeue(ifs_fsd *fsd, const char *parms)
{
    char wanted[IFS_PARMS];

    copy_parms(wanted, parms);

    for(unsigned i = 0; i < poll_count; i++)
        if(poll[i].fsd == fsd && !base_strcmp(poll[i].parms, wanted))
        {
            poll_entry moved = poll[i];
            unsigned   at    = poll_count - 1;

            base_memmove(&poll[i], &poll[i + 1], (poll_count - i - 1) * sizeof(poll[0]));

            while(at && poll[at - 1].fsd->builtin) at--;

            base_memmove(&poll[at + 1], &poll[at], (poll_count - 1 - at) * sizeof(poll[0]));
            poll[at] = moved;
            return;
        }
}

bool ifs_has_instance(const ifs_fsd *fsd, const char *parms)
{
    char wanted[IFS_PARMS];

    copy_parms(wanted, parms);

    for(unsigned i = 0; i < poll_count; i++)
        if(poll[i].fsd == fsd && !base_strcmp(poll[i].parms, wanted)) return true;

    return false;
}

ifs_fsd *ifs_loaded_from(const char *path)
{
    for(ifs_fsd *f = fsds; f; f = f->next)
        if(f->path[0] && !base_strcasecmp(f->path, path)) return f;

    return NULL;
}

bool ifs_any_further_instances(void)
{
    for(const ifs_fsd *f = fsds; f; f = f->next)
        if(f->instances > 1) return true;

    return false;
}

const ifs_fsd *ifs_find_fsd(const char *name)
{
    // A mini driver, which its full driver of the same name replaces, is not found by its name.
    for(const ifs_fsd *f = fsds; f; f = f->next)
        if(!f->mini && !base_strcasecmp(f->name, name)) return f;

    return NULL;
}

const ifs_fsd *ifs_next_fsd(const ifs_fsd *fsd) { return fsd ? fsd->next : fsds; }

/** An entry point an FSD exports, and where the router keeps it. */
static const struct
{
    const char *name;
    size_t      offset;
    bool        optional;
} entry_points[] = {

#define ENTRY(export, field, optional) {export, __builtin_offsetof(ifs_fsd, field), optional}
    ENTRY("FS_ATTACH", attach, false),
    ENTRY("FS_CHDIR", chdir, false),
    ENTRY("FS_CHGFILEPTRL", chgfileptrl, false),
    ENTRY("FS_CLOSE", close, false),
    ENTRY("FS_COMMIT", commit, false),
    ENTRY("FS_COPY", copy, true),
    ENTRY("FS_DELETE", delete_file, false),
    ENTRY("FS_EXIT", exit, false),
    ENTRY("FS_FILEATTRIBUTE", fileattribute, false),
    ENTRY("FS_FILEINFO", fileinfo, false),
    ENTRY("FS_FILELOCKSL", filelocksl, false),
    ENTRY("FS_FINDCLOSE", findclose, false),
    ENTRY("FS_FINDFIRST", findfirst, false),
    ENTRY("FS_FINDFROMNAME", findfromname, false),
    ENTRY("FS_FINDNEXT", findnext, false),
    ENTRY("FS_FLUSHBUF", flushbuf, false),
    ENTRY("FS_FSCTL", fsctl, false),
    ENTRY("FS_FSINFO", fsinfo, false),
    ENTRY("FS_INIT", init, false),
    ENTRY("FS_IOCTL", ioctl, false),
    ENTRY("FS_MKDIR", mkdir, false),
    ENTRY("FS_MOUNT", mount, false),
    ENTRY("FS_MOVE", move, false),
    ENTRY("FS_NEWSIZEL", newsizel, false),
    ENTRY("FS_OPENCREATE", opencreate, false),
    ENTRY("FS_PATHINFO", pathinfo, false),
    ENTRY("FS_PROCESSNAME", processname, false),
    ENTRY("FS_READ", read, false),
    ENTRY("FS_RMDIR", rmdir, false),
    ENTRY("FS_SHUTDOWN", shutdown, false),
    ENTRY("FS_VERIFYUNCNAME", verifyuncname, false),
    ENTRY("FS_WRITE", write, false),
#undef ENTRY
};

/** FS_NAME and FS_ATTRIBUTE, checked: 0, or DOS64_E_BAD_FORMAT with why in @p why. */
static int name_and_attribute(ifs_fsd *fsd, ifs_export_lookup lookup, void *context, const char **why);

int ifs_fsd_from_exports(ifs_fsd *fsd, ifs_export_lookup lookup, void *context, const char **why)
{
    base_memset(fsd, 0, sizeof(*fsd));

    int error = name_and_attribute(fsd, lookup, context, why);

    if(error) return error;

    for(size_t i = 0; i < sizeof(entry_points) / sizeof(entry_points[0]); i++)
    {
        void *address = lookup(context, entry_points[i].name);

        if(!address && !entry_points[i].optional)
        {
            *why = entry_points[i].name;
            return DOS64_E_PROC_NOT_FOUND;
        }

        base_memcpy((char *)fsd + entry_points[i].offset, &address, sizeof(address));
    }

    return 0;
}

/** What a mini driver's entry points but its own answer: its arguments, whichever they are, are not looked at. */
static int mini_not_supported(void) { return ERROR_NOT_SUPPORTED; }

int ifs_mini_from_exports(ifs_fsd *fsd, ifs_export_lookup lookup, void *context, const char **why)
{
    static const char *const own[] = {"FS_INIT",        "FS_MOUNT", "FS_OPENCREATE", "FS_READ",
                                      "FS_CHGFILEPTRL", "FS_CLOSE", "FS_FILEINFO"};

    base_memset(fsd, 0, sizeof(*fsd));

    int error = name_and_attribute(fsd, lookup, context, why);

    if(error) return error;

    for(size_t i = 0; i < sizeof(entry_points) / sizeof(entry_points[0]); i++)
    {
        void *address = (void *)mini_not_supported;

        for(size_t j = 0; j < sizeof(own) / sizeof(own[0]); j++)
            if(!base_strcmp(entry_points[i].name, own[j]) && !(address = lookup(context, own[j])))
            {
                *why = own[j];
                return DOS64_E_PROC_NOT_FOUND;
            }

        base_memcpy((char *)fsd + entry_points[i].offset, &address, sizeof(address));
    }

    fsd->mini = true;
    return 0;
}

static int name_and_attribute(ifs_fsd *fsd, ifs_export_lookup lookup, void *context, const char **why)
{
    const char          *name      = lookup(context, "FS_NAME");
    const unsigned long *attribute = lookup(context, "FS_ATTRIBUTE");
    size_t               length    = 0;

    if(!name)
    {
        *why = "it exports no FS_NAME: it is not a file system driver";
        return DOS64_E_BAD_FORMAT;
    }

    for(; length <= 8 && name[length]; length++)
    {
        char c = name[length];

        if(!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) break;
    }

    if(!length || length > 8 || name[length])
    {
        *why = "its FS_NAME is not 1 to 8 letters and digits";
        return DOS64_E_BAD_FORMAT;
    }

    if(!attribute)
    {
        *why = "it exports no FS_ATTRIBUTE";
        return DOS64_E_BAD_FORMAT;
    }

    if(!(*attribute & FSA_LARGEFILE))
    {
        *why = "it does not set FSA_LARGEFILE: DOS64's sizes are 64-bit";
        return DOS64_E_BAD_FORMAT;
    }

    if((*attribute & FSA_VERSION_MASK) != FSA_VERSION(DOS64_IFS_VERSION) || (*attribute & FSA_ADDITIONAL))
    {
        *why = "it is built for another version of the installable file systems' interface";
        return DOS64_E_BAD_FORMAT;
    }

    base_memcpy(fsd->name, name, length);
    fsd->name[length] = '\0';
    fsd->attribute    = *attribute;
    return 0;
}

ifs_vpb *ifs_vpb_get(unsigned short hvpb)
{ return hvpb >= 1 && hvpb <= IFS_VPBS && vpbs[hvpb - 1].fsd ? &vpbs[hvpb - 1] : NULL; }

const ifs_fsd *ifs_fsd_of(unsigned short hvpb)
{
    ifs_vpb *v = ifs_vpb_get(hvpb);

    return v ? v->fsd : NULL;
}

void ifs_note_io_failure(void) { io_failed = true; }

/** Before each call of an FSD: no device's error met yet. */
static void begin(void) { io_failed = false; }

uint16_t ifs_error(void)
{
    uint16_t error = fsd_error;

    fsd_error = 0;
    return error;
}

void ifs_error_forget(void) { fsd_error = 0; }

/** An FSD's DOS error that lib/fs has no status for: kept for ifs_error(), and told as FS_IO_ERROR. */
static fs_status passed(uint16_t error)
{
    fsd_error = error;
    return FS_IO_ERROR;
}

fs_status ifs_status(int error)
{
    if(!error) return FS_OK;

    // The device failed under the FSD: the error is the device's, which the kernel noted.
    if(io_failed)
    {
        fsd_error = 0;
        return FS_IO_ERROR;
    }

    switch(error)
    {
        case ERROR_NO_MORE_FILES:
            return FS_END;
        case ERROR_FILE_NOT_FOUND:
            return FS_NOT_FOUND;
        case ERROR_PATH_NOT_FOUND:
            return FS_NOT_DIRECTORY;
        case ERROR_ACCESS_DENIED:
            return FS_LOCKED;
        case ERROR_FILE_EXISTS:
            return FS_EXISTS;
        case ERROR_DIR_NOT_EMPTY:
            return FS_NOT_EMPTY;
        case ERROR_DISK_FULL:
        case 112:  // OS/2's ERROR_DISK_FULL.
            return FS_NO_SPACE;
        case ERROR_WRITE_PROTECT:
            return FS_READ_ONLY;
        case ERROR_INVALID_NAME:
        case 206:  // OS/2's ERROR_FILENAME_EXCED_RANGE.
            return FS_NAME_INVALID;
        case ERROR_NOT_ENOUGH_MEMORY:
            return FS_NO_MEMORY;
        case ERROR_NOT_SUPPORTED:
        case ERROR_INVALID_FUNCTION:
        case ERROR_CANNOT_COPY:  // FS_COPY's, which the kernel answers by copying itself; never the program's.
            return FS_UNSUPPORTED;
        case ERROR_NOT_READY:
            return FS_NOT_READY;
        case ERROR_INVALID_PASSWORD:
            return FS_BAD_PASSWORD;
        case ERROR_SHARING_VIOLATION:
            return FS_SHARING_VIOLATION;
        case ERROR_LOCK_VIOLATION:
            return FS_LOCK_VIOLATION;
        case ERROR_VOLUME_NOT_MOUNTED:
            return FS_NOT_FS;
        case ERROR_GEN_FAILURE:
            return FS_CORRUPT;
        case ERROR_BUFFER_OVERFLOW:
            return passed(DOS64_E_BUFFER_TOO_SMALL);
        default:
            // Every other DOS error reaches the program as it is: "Write fault", "Not same device"... The kernel's
            // own codes from 0xEE00, and each FSD's from 0xEF00, are a general failure.
            return error > 0 && error < ERROR_VOLUME_NOT_MOUNTED ? passed((uint16_t)error) : FS_CORRUPT;
    }
}

/** A free VPB, made ready for @p fsd: 0 when none is. */
static unsigned short new_vpb(const ifs_fsd *fsd, int drive)
{
    for(unsigned short h = 1; h <= IFS_VPBS; h++)
        if(!vpbs[h - 1].fsd)
        {
            ifs_vpb *v = &vpbs[h - 1];

            base_memset(v, 0, sizeof(*v));
            v->fsd           = fsd;
            v->fsi.vpi_drive = (unsigned char)drive;
            return h;
        }

    return 0;
}

unsigned short ifs_vpb_new(const ifs_fsd *fsd, int drive) { return new_vpb(fsd, drive); }

/**
 * Offers a volume to one instance with MOUNT_MOUNT, on a new VPB: FS_OK with its handle, or why not, @p stop set when
 * no other instance is to be asked: no VPB is free, or the device failed.
 */
static fs_status try_mount(const ifs_fsd *f, unsigned short instance, void *device, uint32_t bsize, uint64_t sectors,
                           uint16_t flags, int drive, const void *boot, unsigned short *hvpb, bool *stop)
{
    unsigned short h = new_vpb(f, drive);

    *stop = !h;

    if(!h) return FS_NO_MEMORY;

    ifs_vpb *v          = &vpbs[h - 1];
    v->fsi.vpi_hDEV     = device;
    v->fsi.vpi_bsize    = bsize;
    v->fsi.vpi_totsec   = sectors;
    v->fsi.vpi_flags    = flags;
    v->fsi.vpi_instance = instance;

    begin();

    int error = f->mount(MOUNT_MOUNT, &v->fsi, &v->fsd_part, h, (char *)boot);

    if(!error)
    {
        *hvpb = h;
        return FS_OK;
    }

    v->fsd = NULL;

    // A device that failed is no volume of any FSD: the poll ends with its error.
    *stop = io_failed;

    if(io_failed) return FS_IO_ERROR;

    // Any other error is the FSD's refusal of the volume, as lib/fs's statuses tell it, never a DOS error of its own
    // for the program.
    fs_status status = ifs_status(error);

    if(status != FS_IO_ERROR) return status;

    fsd_error = 0;
    return FS_CORRUPT;
}

/** What the poll ends with when no instance took the volume. */
static fs_status none_took(fs_status result)
{ return result == FS_CORRUPT || result == FS_UNSUPPORTED ? FS_NOT_FS : result; }

fs_status ifs_mount(void *device, uint32_t bsize, uint64_t sectors, uint16_t flags, int drive, const void *boot,
                    unsigned short *hvpb)
{
    fs_status result = FS_NOT_FS;

    for(unsigned i = 0; i < poll_count; i++)
    {
        const ifs_fsd *f = poll[i].fsd;

        if((f->attribute & FSA_REMOTE) || !f->mount) continue;

        bool      stop;
        fs_status status = try_mount(f, poll[i].instance, device, bsize, sectors, flags, drive, boot, hvpb, &stop);

        if(status == FS_OK || stop) return status;

        if(status != FS_NOT_FS) result = status;
    }

    return none_took(result);
}

fs_status ifs_mount_instance(const ifs_fsd *fsd, unsigned short instance, void *device, uint32_t bsize,
                             uint64_t sectors, uint16_t flags, int drive, const void *boot, unsigned short *hvpb)
{
    if(!fsd || (fsd->attribute & FSA_REMOTE) || !fsd->mount || instance >= fsd->instances) return FS_NOT_FS;

    bool      stop;
    fs_status status = try_mount(fsd, instance, device, bsize, sectors, flags, drive, boot, hvpb, &stop);

    return status == FS_OK || stop ? status : none_took(status);
}

void ifs_volume_removed(unsigned short hvpb)
{
    ifs_vpb *v = ifs_vpb_get(hvpb);

    if(!v || v->removed) return;

    v->removed = true;
    begin();

    // A remote FSD's drive, detached with files open on it, hears of it only as it is released.
    if(v->fsd->mount && !(v->fsd->attribute & FSA_REMOTE))
        v->fsd->mount(MOUNT_VOL_REMOVED, &v->fsi, &v->fsd_part, hvpb, NULL);
}

void ifs_release(unsigned short hvpb)
{
    ifs_vpb *v = ifs_vpb_get(hvpb);

    if(!v) return;

    begin();

    // A remote FSD's drive was attached, never mounted: it is detached, as OS/2 has it.
    if(v->fsd->attribute & FSA_REMOTE)
    {
        struct cdfsd   cdfsd;
        unsigned short length = 0;

        base_memset(&cdfsd, 0, sizeof(cdfsd));

        if(v->fsd->attach && v->attached[0])
            v->fsd->attach(FSA_DETACH, v->attached, &v->fsd_part, &cdfsd, NULL, &length);
    }
    else if(v->fsd->mount)
        v->fsd->mount(MOUNT_RELEASE, &v->fsi, &v->fsd_part, hvpb, NULL);

    v->fsd = NULL;
}

int ifs_attach(const ifs_fsd *fsd, const char *name, int drive, void *data, unsigned short length, unsigned short *hvpb)
{
    if(!fsd || !(fsd->attribute & FSA_REMOTE) || !fsd->attach) return ERROR_NOT_SUPPORTED;

    if(base_strlen(name) >= IFS_ATTACHED) return ERROR_INVALID_NAME;

    unsigned short h = new_vpb(fsd, drive);

    if(!h) return ERROR_NOT_ENOUGH_MEMORY;

    ifs_vpb     *v = &vpbs[h - 1];
    struct cdfsd cdfsd;

    base_memset(&cdfsd, 0, sizeof(cdfsd));
    base_strlcpy(v->attached, name, sizeof(v->attached));
    begin();

    int error = fsd->attach(FSA_ATTACH, v->attached, &v->fsd_part, &cdfsd, data, &length);

    if(error)
    {
        v->fsd = NULL;
        return error;
    }

    *hvpb = h;
    return 0;
}

int ifs_attach_info(unsigned short hvpb, void *data, unsigned short *length)
{
    ifs_vpb     *v = ifs_vpb_get(hvpb);
    struct cdfsd cdfsd;

    if(!v || !v->attached[0] || !v->fsd->attach) return ERROR_INVALID_DRIVE;

    base_memset(&cdfsd, 0, sizeof(cdfsd));
    begin();
    return v->fsd->attach(FSA_ATTACH_INFO, v->attached, &v->fsd_part, &cdfsd, data, length);
}

const ifs_fsd *ifs_unc_fsd(const char *name)
{
    char copy[FS_PATH_MAX];

    for(unsigned short pass = VUN_PASS1; pass <= VUN_PASS2; pass++)
        for(const ifs_fsd *f = fsds; f; f = f->next)
        {
            if(!(f->attribute & FSA_UNC) || !f->verifyuncname) continue;

            // Each gets a copy, which it may not change for the next.
            base_strlcpy(copy, name, sizeof(copy));
            begin();

            if(f->verifyuncname(pass, copy) == 0) return f;
        }

    return NULL;
}

/** The length of a UNC name's "\\server\share", the share being the first name after the server; 0 for none. */
static size_t first_share(const char *name)
{
    if(name[0] != '\\' || name[1] != '\\') return 0;

    const char *server_end = base_strchr(name + 2, '\\');

    if(!server_end || server_end == name + 2 || !server_end[1]) return 0;

    const char *share_end = base_strchr(server_end + 1, '\\');

    return share_end ? (size_t)(share_end - name) : base_strlen(name);
}

size_t ifs_unc_share(const ifs_fsd *fsd, const char *name)
{
    size_t first = first_share(name), length = base_strlen(name);
    char   copy[FS_PATH_MAX + 1];

    if(!first || !fsd || !fsd->verifyuncname || length + 1 >= sizeof(copy)) return first;

    // The name with a backslash after it, so that every share's name is followed by one the FSD may end it with.
    base_memcpy(copy, name, length);
    copy[length]     = '\\';
    copy[length + 1] = '\0';
    begin();

    if(fsd->verifyuncname(VUN_PASS1, copy)) return first;

    size_t share = base_strlen(copy);

    // Only an end after the first name, at a name's end, of the name as it was given.
    if(share <= first || share > length || (name[share] && name[share] != '\\') || base_memcmp(copy, name, share))
        return first;

    return share;
}

int ifs_fsctl_fsd(const ifs_fsd *fsd, unsigned short function, void *parameters, unsigned long parameters_length,
                  void *data, unsigned long data_size, unsigned long *data_length)
{
    union argdat  arg;
    unsigned long io = parameters_length, returned = 0;

    if(!fsd || !fsd->fsctl) return ERROR_NOT_SUPPORTED;

    arg.fsdname.pName = (char *)fsd->name;
    begin();

    int error =
        fsd->fsctl(&arg, FSCTL_ARG_NULL, function, parameters, parameters_length, &io, data, data_size, &returned);

    // What it tells may be more than fits, as the bytes all of NET VIEW's shares take.
    if(data_length) *data_length = returned;

    return error;
}

bool ifs_same_volume(unsigned short a, unsigned short b)
{
    ifs_vpb *x = ifs_vpb_get(a), *y = ifs_vpb_get(b);

    return x && y && x->fsd == y->fsd && x->fsi.vpi_instance == y->fsi.vpi_instance &&
           x->fsi.vpi_vid == y->fsi.vpi_vid && !base_strcmp(x->fsi.vpi_text, y->fsi.vpi_text);
}

/** The FSD of a target's VPB, made ready to be called; NULL when the VPB is gone. */
static const ifs_fsd *fsd_of(unsigned short hvpb)
{
    ifs_vpb *v = ifs_vpb_get(hvpb);

    begin();
    return v ? v->fsd : NULL;
}

static fs_time time_in(const dos64_time *t)
{ return (fs_time){t->year, t->month, t->day, t->hour, t->minute, t->second, t->hundredths}; }

static dos64_time time_out(const fs_time *t)
{ return (dos64_time){t->year, t->month, t->day, t->hour, t->minute, t->second, t->hundredths}; }

/** An entry as a FIL_DOS64 record tells it, its id the file's. */
static void entry_of(const FILESTATUS_DOS64 *fs, const char *name, fs_entry *entry)
{
    base_memset(entry, 0, sizeof(*entry));
    base_strlcpy(entry->name, name, sizeof(entry->name));
    base_strlcpy(entry->short_name, fs->szShortName, sizeof(entry->short_name));
    entry->attributes   = (uint8_t)fs->attrFile;
    entry->size         = fs->cbFile;
    entry->created      = time_in(&fs->ftCreation);
    entry->modified     = time_in(&fs->ftLastWrite);
    entry->accessed     = time_in(&fs->ftLastAccess);
    entry->drdos_rights = fs->usDrDosRights;
    entry->drdos_hash   = fs->usDrDosHash;
    entry->id           = fs->ullFileId;
    entry->position     = fs->ullFileId;
}

/** The last name of a canonical path, or its root's "\". */
static const char *last_name(const char *name)
{
    const char *last = base_strrchr(name, '\\');

    return last && last[1] ? last + 1 : "\\";
}

fs_status ifs_info(ifs_target *t, fs_entry *entry)
{
    const ifs_fsd   *f = fsd_of(t->hvpb);
    FILESTATUS_DOS64 fs;

    if(!f || !f->pathinfo) return FS_NOT_FOUND;

    fs_status status = ifs_status(
        f->pathinfo(PI_RETRIEVE, &t->cdfsi, &t->cdfsd, t->name, t->cur_end, FIL_DOS64, (char *)&fs, sizeof(fs)));

    if(status == FS_OK) entry_of(&fs, last_name(t->name), entry);

    return status;
}

fs_status ifs_set_info(ifs_target *t, const fs_time *created, const fs_time *modified, const fs_time *accessed,
                       const uint8_t *attributes)
{
    const ifs_fsd   *f = fsd_of(t->hvpb);
    FILESTATUS_DOS64 fs;

    if(!f || !f->pathinfo) return FS_NOT_FOUND;

    // The attributes it has stay, unless they are given.
    fs_status status = ifs_status(
        f->pathinfo(PI_RETRIEVE, &t->cdfsi, &t->cdfsd, t->name, t->cur_end, FIL_DOS64, (char *)&fs, sizeof(fs)));

    if(status != FS_OK) return status;

    base_memset(&fs.ftCreation, 0, sizeof(fs.ftCreation));
    base_memset(&fs.ftLastWrite, 0, sizeof(fs.ftLastWrite));
    base_memset(&fs.ftLastAccess, 0, sizeof(fs.ftLastAccess));

    if(created) fs.ftCreation = time_out(created);
    if(modified) fs.ftLastWrite = time_out(modified);
    if(accessed) fs.ftLastAccess = time_out(accessed);
    if(attributes) fs.attrFile = *attributes;

    begin();
    return ifs_status(
        f->pathinfo(PI_SET, &t->cdfsi, &t->cdfsd, t->name, t->cur_end, FIL_DOS64, (char *)&fs, sizeof(fs)));
}

fs_status ifs_named(ifs_target *t, char *named, size_t size)
{
    const ifs_fsd *f = fsd_of(t->hvpb);

    if(!f || !f->pathinfo) return FS_NOT_FOUND;

    // An FSD that does not know the disk's case gives the name as it was written, once it is found.
    if(!(f->attribute & FSA_LVL7))
    {
        if(base_strlcpy(named, t->name, size) >= size) return FS_NAME_INVALID;

        FILESTATUS_DOS64 fs;

        return ifs_status(
            f->pathinfo(PI_RETRIEVE, &t->cdfsi, &t->cdfsd, t->name, t->cur_end, FIL_DOS64, (char *)&fs, sizeof(fs)));
    }

    return ifs_status(f->pathinfo(PI_RETRIEVE, &t->cdfsi, &t->cdfsd, t->name, t->cur_end, FIL_CASEPRESERVED, named,
                                  (unsigned short)(size > 0xFFFF ? 0xFFFF : size)));
}

/**
 * Whether @p name, @p length bytes, could be an 8.3 alias: a base of one to eight characters, and an extension of up
 * to three after a single dot, without the characters no short name holds. Characters, not bytes: an alias's are those
 * of the code page, in UTF-8.
 */
static bool could_be_alias(const char *name, size_t length)
{
    size_t base = 0, extension = 0;
    bool   dot = false;

    for(size_t i = 0; i < length; i++)
    {
        unsigned char c = (unsigned char)name[i];

        if((c & 0xC0) == 0x80) continue;

        if(c == '.' && !dot && i)
            dot = true;
        else if(c == '.' || c == ' ' || c == '+' || c == ',' || c == ';' || c == '=' || c == '[' || c == ']')
            return false;
        else if(dot)
            extension++;
        else
            base++;
    }

    return base && base <= 8 && extension <= 3;
}

fs_status ifs_long_names(ifs_target *t, fs_entry *entry, char *path, size_t size)
{
    // The names start after the root, which cdi_end tells: after "C:\", or after a share's "\\server\share\".
    size_t root = t->cdfsi.cdi_end;
    char  *name = root < base_strlen(path) && path[root] == '\\' ? path + root + 1 : NULL;

    while(name && *name)
    {
        char  *end    = base_strchr(name, '\\');
        size_t length = end ? (size_t)(end - name) : base_strlen(name);
        size_t at     = (size_t)(name - path);

        if(!could_be_alias(name, length) || at + length >= sizeof(t->name))
        {
            name = end ? end + 1 : NULL;
            continue;
        }

        // The entries the name matches as a pattern, without wildcards: by their long name or by their alias.
        char given[FS_NAME_MAX];

        base_memcpy(given, name, length);
        given[length] = '\0';
        base_memcpy(t->name, path, at + length);
        t->name[at + length] = '\0';
        t->cur_end           = 0xFFFF;

        ifs_search search;
        bool       long_name = false, alias = false;
        char       found[FS_NAME_MAX];
        fs_status status = ifs_find_first(t, FS_ATTR_HIDDEN | FS_ATTR_SYSTEM | FS_ATTR_DIRECTORY, &search, entry, NULL);

        // A long name wins over another entry's alias, as the FSDs find names.
        for(; status == FS_OK && !long_name; status = ifs_find_next(&search, entry, NULL))
        {
            if(!nls_utf8_casecmp(entry->name, given))
                long_name = true;
            else if(!alias && entry->short_name[0] && !nls_utf8_casecmp(entry->short_name, given))
                alias = base_strlcpy(found, entry->name, sizeof(found)) < sizeof(found);
        }

        ifs_find_close(&search);

        if(alias && !long_name)
        {
            size_t found_length = base_strlen(found);
            size_t rest         = end ? base_strlen(end) : 0;

            if(at + found_length + rest + 1 > size) return FS_NAME_INVALID;

            if(end) base_memmove(path + at + found_length, end, rest + 1);

            base_memcpy(path + at, found, found_length);
            path[at + found_length + rest] = '\0';
            end                            = end ? path + at + found_length : NULL;
        }

        name = end ? end + 1 : NULL;
    }

    return FS_OK;
}

fs_status ifs_chdir(ifs_target *t)
{
    const ifs_fsd *f = fsd_of(t->hvpb);

    if(!f || !f->chdir) return FS_NOT_DIRECTORY;

    return ifs_status(f->chdir(CD_EXPLICIT, &t->cdfsi, &t->cdfsd, t->name, t->cur_end));
}

/** FILE_NON83 when the last name of a path is not an 8.3 one. */
static unsigned short non83(const char *name)
{
    const char *last = last_name(name);
    size_t      base = 0, extension = 0;
    bool        dot = false;

    for(const char *p = last; *p; p++)
    {
        unsigned char c = (unsigned char)*p;

        if(c == '.' && !dot && p != last)
            dot = true;
        else if(c == '.' || c == ' ' || c >= 0x80 || c == '+' || c == ',' || c == ';' || c == '=' || c == '[' ||
                c == ']')
            return FILE_NON83;
        else if(dot)
            extension++;
        else
            base++;
    }

    return base > 8 || extension > 3 || !base ? FILE_NON83 : 0;
}

fs_status ifs_mkdir(ifs_target *t)
{
    const ifs_fsd *f = fsd_of(t->hvpb);

    if(!f || !f->mkdir) return FS_READ_ONLY;

    return ifs_status(f->mkdir(&t->cdfsi, &t->cdfsd, t->name, t->cur_end, NULL, non83(t->name)));
}

fs_status ifs_rmdir(ifs_target *t)
{
    const ifs_fsd *f = fsd_of(t->hvpb);

    if(!f || !f->rmdir) return FS_READ_ONLY;

    return ifs_status(f->rmdir(&t->cdfsi, &t->cdfsd, t->name, t->cur_end));
}

fs_status ifs_delete(ifs_target *t)
{
    const ifs_fsd *f = fsd_of(t->hvpb);

    if(!f || !f->delete_file) return FS_READ_ONLY;

    return ifs_status(f->delete_file(&t->cdfsi, &t->cdfsd, t->name, t->cur_end));
}

fs_status ifs_move(ifs_target *from, ifs_target *to)
{
    const ifs_fsd *f = fsd_of(from->hvpb);

    if(!f || !f->move) return FS_READ_ONLY;

    return ifs_status(
        f->move(&from->cdfsi, &from->cdfsd, from->name, from->cur_end, to->name, to->cur_end, non83(to->name)));
}

fs_status ifs_set_attributes(ifs_target *t, uint8_t attributes)
{
    const ifs_fsd *f    = fsd_of(t->hvpb);
    unsigned short attr = attributes;

    if(!f || !f->fileattribute) return FS_READ_ONLY;

    return ifs_status(f->fileattribute(FA_SET, &t->cdfsi, &t->cdfsd, t->name, t->cur_end, &attr));
}

fs_status ifs_fsctl_path(ifs_target *t, unsigned short function, void *parameters, unsigned long parameters_length,
                         void *data, unsigned long data_length, unsigned long *returned)
{
    const ifs_fsd *f = fsd_of(t->hvpb);
    union argdat   arg;
    unsigned long  parameters_io = parameters_length, data_io = 0;

    if(!f || !f->fsctl) return FS_UNSUPPORTED;

    arg.cd = (struct cd){&t->cdfsi, &t->cdfsd, t->name, t->cur_end};

    fs_status status = ifs_status(f->fsctl(&arg, FSCTL_ARG_CURNAME, function, parameters, parameters_length,
                                           &parameters_io, data, data_length, &data_io));

    if(returned) *returned = data_io;

    return status;
}

fs_status ifs_volume_info(unsigned short hvpb, fs_volume_info *info)
{
    const ifs_fsd *f = fsd_of(hvpb);
    FSINFO_DOS64   fs;

    if(!f || !f->fsinfo) return FS_UNSUPPORTED;

    fs_status status = ifs_status(f->fsinfo(INFO_RETRIEVE, hvpb, (char *)&fs, sizeof(fs), FSIL_DOS64));

    if(status != FS_OK) return status;

    base_memset(info, 0, sizeof(*info));
    base_strlcpy(info->type, fs.szFileSystem, sizeof(info->type));
    base_strlcpy(info->label, fs.szLabel, sizeof(info->label));
    info->serial        = (uint32_t)fs.ulSerial;
    info->cluster_size  = (uint32_t)fs.cbCluster;
    info->clusters      = fs.cClusters;
    info->free_clusters = fs.cClustersAvail;
    return FS_OK;
}

fs_status ifs_set_label(unsigned short hvpb, const char *label)
{
    const ifs_fsd *f = fsd_of(hvpb);
    FSINFO_DOS64   fs;

    if(!f || !f->fsinfo) return FS_READ_ONLY;

    base_memset(&fs, 0, sizeof(fs));
    base_strlcpy(fs.szLabel, label, sizeof(fs.szLabel));
    return ifs_status(f->fsinfo(INFO_SET, hvpb, (char *)&fs, sizeof(fs), FSIL_DOS64));
}

fs_status ifs_flush(unsigned short hvpb)
{
    const ifs_fsd *f = fsd_of(hvpb);
    ifs_vpb       *v = ifs_vpb_get(hvpb);

    if(!f || !f->flushbuf || v->removed) return FS_OK;

    return ifs_status(f->flushbuf(hvpb, FLUSH_RETAIN));
}

void ifs_fsctl_all(unsigned short function, void *parameters, unsigned long length)
{
    for(const ifs_fsd *f = fsds; f; f = f->next)
    {
        union argdat  arg;
        unsigned long io = length, data = 0;

        if(!f->fsctl) continue;

        arg.fsdname.pName = (char *)f->name;
        begin();
        f->fsctl(&arg, FSCTL_ARG_NULL, function, parameters, length, &io, NULL, 0, &data);
    }
}

fs_status ifs_open(ifs_target *t, uint32_t mode, unsigned short open_flag, uint8_t attributes, ifs_file *file,
                   unsigned short *action)
{
    const ifs_fsd *f = fsd_of(t->hvpb);

    base_memset(file, 0, sizeof(*file));

    if(!f || !f->opencreate) return FS_NOT_FOUND;

    file->hvpb         = t->hvpb;
    file->fsi.sfi_mode = mode & (DOS64_OPEN_ACCESS | DOS64_OPEN_SHARE | DOS64_OPEN_NO_INHERIT);
    file->fsi.sfi_hVPB = t->hvpb;

    unsigned short done = 0, gen = 0;
    fs_status      status = ifs_status(f->opencreate(&t->cdfsi, &t->cdfsd, t->name, t->cur_end, &file->fsi, &file->fsd,
                                                     file->fsi.sfi_mode, open_flag, &done, attributes, NULL, &gen));

    if(status == FS_OK) ifs_vpb_get(t->hvpb)->users++;

    if(action) *action = done;

    return status;
}

/// The most an FSD is asked to move in one FS_READ or FS_WRITE: 32 bits' worth, in whole sectors.
#define TRANSFER_MAX 0x80000000ul

fs_status ifs_read(ifs_file *file, void *buffer, size_t length, size_t *done)
{
    const ifs_fsd *f = fsd_of(file->hvpb);

    *done = 0;

    if(!f || !f->read) return FS_UNSUPPORTED;

    while(*done < length)
    {
        unsigned long part  = length - *done > TRANSFER_MAX ? TRANSFER_MAX : (unsigned long)(length - *done);
        unsigned long asked = part;

        begin();

        fs_status status = ifs_status(f->read(&file->fsi, &file->fsd, (char *)buffer + *done, &part, 0));

        *done += part;

        if(status != FS_OK) return status;

        if(part < asked) break;
    }

    return FS_OK;
}

fs_status ifs_write(ifs_file *file, const void *buffer, size_t length, size_t *done)
{
    const ifs_fsd *f = fsd_of(file->hvpb);

    *done = 0;

    if(!f || !f->write) return FS_READ_ONLY;

    do
    {
        unsigned long part  = length - *done > TRANSFER_MAX ? TRANSFER_MAX : (unsigned long)(length - *done);
        unsigned long asked = part;

        begin();

        fs_status status = ifs_status(f->write(&file->fsi, &file->fsd, (char *)buffer + *done, &part, 0));

        *done += part;

        if(status != FS_OK) return status;

        if(part < asked) break;
    } while(*done < length);

    return FS_OK;
}

fs_status ifs_new_size(ifs_file *file, uint64_t size)
{
    const ifs_fsd *f = fsd_of(file->hvpb);

    if(!f || !f->newsizel) return FS_READ_ONLY;

    return ifs_status(f->newsizel(&file->fsi, &file->fsd, size, 0));
}

fs_status ifs_commit(ifs_file *file)
{
    const ifs_fsd *f = fsd_of(file->hvpb);

    if(!f || !f->commit) return FS_OK;

    return ifs_status(f->commit(FS_COMMIT_ONE, 0, &file->fsi, &file->fsd));
}

fs_status ifs_file_info(ifs_file *file, fs_entry *entry)
{
    const ifs_fsd   *f = fsd_of(file->hvpb);
    FILESTATUS_DOS64 fs;

    if(!f || !f->fileinfo) return FS_UNSUPPORTED;

    fs_status status =
        ifs_status(f->fileinfo(FI_RETRIEVE, &file->fsi, &file->fsd, FIL_DOS64, (char *)&fs, sizeof(fs), 0));

    if(status == FS_OK) entry_of(&fs, "", entry);

    return status;
}

fs_status ifs_set_file_times(ifs_file *file, const fs_time *created, const fs_time *modified, const fs_time *accessed)
{
    const ifs_fsd   *f = fsd_of(file->hvpb);
    FILESTATUS_DOS64 fs;

    if(!f || !f->fileinfo) return FS_READ_ONLY;

    fs_status status =
        ifs_status(f->fileinfo(FI_RETRIEVE, &file->fsi, &file->fsd, FIL_DOS64, (char *)&fs, sizeof(fs), 0));

    if(status != FS_OK) return status;

    base_memset(&fs.ftCreation, 0, sizeof(fs.ftCreation));
    base_memset(&fs.ftLastWrite, 0, sizeof(fs.ftLastWrite));
    base_memset(&fs.ftLastAccess, 0, sizeof(fs.ftLastAccess));

    // The entry keeps them, which the FSD writes to the disk again as the file is closed, after it stamps it.
    if(created)
    {
        fs.ftCreation = file->fsi.sfi_ctime = time_out(created);
        file->fsi.sfi_tstamp                = (unsigned char)((file->fsi.sfi_tstamp | ST_PCREAT) & ~ST_SCREAT);
    }

    if(modified)
    {
        fs.ftLastWrite = file->fsi.sfi_mtime = time_out(modified);
        file->fsi.sfi_tstamp                 = (unsigned char)((file->fsi.sfi_tstamp | ST_PWRITE) & ~ST_SWRITE);
    }

    if(accessed)
    {
        fs.ftLastAccess = file->fsi.sfi_atime = time_out(accessed);
        file->fsi.sfi_tstamp                  = (unsigned char)((file->fsi.sfi_tstamp | ST_PREAD) & ~ST_SREAD);
    }

    begin();
    return ifs_status(f->fileinfo(FI_SET, &file->fsi, &file->fsd, FIL_DOS64, (char *)&fs, sizeof(fs), 0));
}

fs_status ifs_file_lock(ifs_file *file, uint64_t start, uint64_t length, bool lock)
{
    const ifs_fsd   *f     = fsd_of(file->hvpb);
    struct filelockl range = {(long long)start, (long long)length};

    if(!f || !f->filelocksl) return FS_UNSUPPORTED;

    return ifs_status(f->filelocksl(&file->fsi, &file->fsd, lock ? NULL : &range, lock ? &range : NULL, 0, 0));
}

fs_status ifs_file_ioctl(ifs_file *file, unsigned short category, unsigned short function, void *parameters,
                         unsigned long parameters_length, void *data, unsigned long data_length,
                         unsigned long *returned)
{
    const ifs_fsd *f             = fsd_of(file->hvpb);
    unsigned long  parameters_io = parameters_length, data_io = 0;

    if(!f || !f->ioctl) return FS_UNSUPPORTED;

    fs_status status = ifs_status(f->ioctl(&file->fsi, &file->fsd, category, function, parameters, parameters_length,
                                           &parameters_io, data, data_length, &data_io));

    if(returned) *returned = data_io;

    return status;
}

fs_status ifs_close(ifs_file *file, unsigned short type)
{
    const ifs_fsd *f      = fsd_of(file->hvpb);
    fs_status      status = f && f->close ? ifs_status(f->close(type, 0, &file->fsi, &file->fsd)) : FS_OK;

    if(type == FS_CL_FORSYS && ifs_vpb_get(file->hvpb) && ifs_vpb_get(file->hvpb)->users)
        ifs_vpb_get(file->hvpb)->users--;

    return status;
}

bool ifs_remote_shares(const ifs_file *file)
{
    const ifs_fsd *f = ifs_fsd_of(file->hvpb);

    return f && (f->attribute & FSA_REMOTE);
}

bool ifs_remote_locks(const ifs_file *file)
{
    const ifs_fsd *f = ifs_fsd_of(file->hvpb);

    return f && (f->attribute & FSA_LOCK);
}

/** A record big enough for any name, led by its position. */
typedef struct
{
    unsigned long long position;
    FINDBUF_DOS64      record;
} find_record;

static fs_status found(int error, unsigned short count, const find_record *r, fs_entry *entry, uint64_t *position)
{
    fs_status status = ifs_status(error);

    if(status == FS_OK && !count) status = FS_END;

    if(status != FS_OK) return status;

    entry_of(&r->record.fs, r->record.szName, entry);

    if(position) *position = r->position;

    return FS_OK;
}

/** The attributes an FSD is asked for: those given, and names that are not 8.3, which DOS64 always sees. */
static unsigned short search_attributes(unsigned short attributes) { return (unsigned short)(attributes | FILE_NON83); }

fs_status ifs_find_first(ifs_target *t, unsigned short attributes, ifs_search *search, fs_entry *entry,
                         uint64_t *position)
{
    const ifs_fsd *f = fsd_of(t->hvpb);
    find_record    r;
    unsigned short count = 1;

    base_memset(search, 0, sizeof(*search));

    if(!f || !f->findfirst) return FS_NOT_DIRECTORY;

    search->hvpb         = t->hvpb;
    search->fsi.fsi_hVPB = t->hvpb;

    int error = f->findfirst(&t->cdfsi, &t->cdfsd, t->name, t->cur_end, search_attributes(attributes), &search->fsi,
                             &search->fsd, (char *)&r, sizeof(r), &count, FIL_DOS64, FF_GETPOS);

    fs_status status = found(error, count, &r, entry, position);

    // A search that found nothing is still open, until it is closed, as OS/2's are.
    if(status == FS_OK || status == FS_END)
        ifs_vpb_get(t->hvpb)->users++;
    else
        search->hvpb = 0;

    return status;
}

fs_status ifs_find_next(ifs_search *search, fs_entry *entry, uint64_t *position)
{
    const ifs_fsd *f = fsd_of(search->hvpb);
    find_record    r;
    unsigned short count = 1;

    if(!f || !f->findnext) return FS_END;

    int error = f->findnext(&search->fsi, &search->fsd, (char *)&r, sizeof(r), &count, FIL_DOS64, FF_GETPOS);

    return found(error, count, &r, entry, position);
}

fs_status ifs_find_resume(ifs_target *t, unsigned short attributes, uint64_t position, const char *name,
                          ifs_search *search, fs_entry *entry, uint64_t *next_position)
{
    fs_status status = ifs_find_first(t, attributes, search, entry, next_position);

    if(status != FS_OK) return status;

    const ifs_fsd *f = fsd_of(search->hvpb);
    find_record    r;
    unsigned short count = 1;

    if(!f || !f->findfromname) return FS_END;

    int error = f->findfromname(&search->fsi, &search->fsd, (char *)&r, sizeof(r), &count, FIL_DOS64, position,
                                (char *)name, FF_GETPOS);

    return found(error, count, &r, entry, next_position);
}

void ifs_find_close(ifs_search *search)
{
    const ifs_fsd *f = fsd_of(search->hvpb);

    if(!search->hvpb) return;

    if(f && f->findclose) f->findclose(&search->fsi, &search->fsd);

    if(ifs_vpb_get(search->hvpb) && ifs_vpb_get(search->hvpb)->users) ifs_vpb_get(search->hvpb)->users--;

    search->hvpb = 0;
}

void ifs_exit(uint64_t pid)
{
    for(const ifs_fsd *f = fsds; f; f = f->next)
        if(f->exit)
        {
            begin();
            f->exit(0, pid, 0);
        }
}

void ifs_shutdown(void (*commit)(void))
{
    for(const ifs_fsd *f = fsds; f; f = f->next)
        if(f->shutdown) f->shutdown(SD_BEGIN, 0);

    if(commit) commit();

    for(unsigned short h = 1; h <= IFS_VPBS; h++)
        if(vpbs[h - 1].fsd) ifs_flush(h);

    for(const ifs_fsd *f = fsds; f; f = f->next)
        if(f->shutdown) f->shutdown(SD_COMPLETE, 0);
}
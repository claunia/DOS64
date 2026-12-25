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
 * @file ifs.h
 * @brief The IFS manager's router: file system drivers, their volumes, and the calls to their FS_* entry points (D392).
 *
 * FS_MOUNT polls the FSDs' instances, each the place of the IFS= line or DEVLOAD that made it, in the order they were
 * made, the FSDs built into DOS64.SYS after every one loaded. Each mounted volume and each attached drive has a VPB,
 * named by its handle from 1. The router calls the FSD of a VPB with the kernel's parts of its structures, and turns
 * its error codes into lib/fs's statuses, which the system calls turn into the program's DOS64_E_* codes: an error met
 * after FSH_DOVOLIO failed is the device's (FS_IO_ERROR), whatever the FSD returned, and a DOS error lib/fs has no
 * status for is FS_IO_ERROR too, kept for ifs_error() as the device's is for vfs_io_error(). Names reach it canonical,
 * with their drive, in an ifs_target that vfs.c makes; what a FIL_DOS64 record says of a file comes back as an
 * fs_entry, whose id, and position, is the file's id on its volume. The router keeps nothing of drives, devices or
 * processes, so that the host tests run it with a fake FSD.
 */

#ifndef DOS64_KERNEL_FS_IFS_H
#define DOS64_KERNEL_FS_IFS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64/ifs.h>
#include <fs/fs.h>
#include <fs/path.h>

#define IFS_VPBS      64   ///< Volumes and attached drives at once, those whose media went with files open included.
#define IFS_INSTANCES 32   ///< Places in FS_MOUNT's poll: the instances of every FSD together.
#define IFS_PARMS     256  ///< The longest parameters of an instance, its terminator included.
#define IFS_PATH      260  ///< The longest path of an FSD's file, its terminator included.
#define IFS_ATTACHED  260  ///< The longest name a drive, a device or a share is attached by, its terminator included.

/** A file system driver: its name, attributes and entry points, as its exports give them or as built in. */
typedef struct ifs_fsd
{
    char          name[9];    ///< FS_NAME.
    unsigned long attribute;  ///< FS_ATTRIBUTE.

    bool builtin;  ///< Built into DOS64.SYS: polled after every FSD loaded from a file.
    bool mini;     ///< A mini driver, which boots from the volume until its full driver is loaded.

    /** The boot volume's FSD, loaded before CONFIG.SYS: its IFS= line, when one comes, gives its place in the poll. */
    bool boot_line_pending;

    char           path[IFS_PATH];  ///< The file it was loaded from, canonical; "" for a built-in one.
    unsigned short instances;       ///< Its instances made so far, numbered from 0.

    __typeof__(FS_ATTACH)        *attach;
    __typeof__(FS_CHDIR)         *chdir;
    __typeof__(FS_CHGFILEPTRL)   *chgfileptrl;
    __typeof__(FS_CLOSE)         *close;
    __typeof__(FS_COMMIT)        *commit;
    __typeof__(FS_COPY)          *copy;
    __typeof__(FS_DELETE)        *delete_file;
    __typeof__(FS_EXIT)          *exit;
    __typeof__(FS_FILEATTRIBUTE) *fileattribute;
    __typeof__(FS_FILEINFO)      *fileinfo;
    __typeof__(FS_FILELOCKSL)    *filelocksl;
    __typeof__(FS_FINDCLOSE)     *findclose;
    __typeof__(FS_FINDFIRST)     *findfirst;
    __typeof__(FS_FINDFROMNAME)  *findfromname;
    __typeof__(FS_FINDNEXT)      *findnext;
    __typeof__(FS_FLUSHBUF)      *flushbuf;
    __typeof__(FS_FSCTL)         *fsctl;
    __typeof__(FS_FSINFO)        *fsinfo;
    __typeof__(FS_INIT)          *init;
    __typeof__(FS_IOCTL)         *ioctl;
    __typeof__(FS_MKDIR)         *mkdir;
    __typeof__(FS_MOUNT)         *mount;
    __typeof__(FS_MOVE)          *move;
    __typeof__(FS_NEWSIZEL)      *newsizel;
    __typeof__(FS_OPENCREATE)    *opencreate;
    __typeof__(FS_PATHINFO)      *pathinfo;
    __typeof__(FS_PROCESSNAME)   *processname;
    __typeof__(FS_READ)          *read;
    __typeof__(FS_RMDIR)         *rmdir;
    __typeof__(FS_SHUTDOWN)      *shutdown;
    __typeof__(FS_VERIFYUNCNAME) *verifyuncname;
    __typeof__(FS_WRITE)         *write;

    struct ifs_fsd *next;  ///< The next FSD, in the order they were registered.
} ifs_fsd;

/** A volume parameter block. */
typedef struct
{
    const ifs_fsd *fsd;  ///< NULL while the VPB is free.
    struct vpfsi   fsi;
    struct vpfsd   fsd_part;
    uint32_t       users;    ///< Open files and searches on it.
    bool           removed;  ///< Its medium went while files were open on it: it no longer reaches a disk.

    /** What a remote FSD attached it by, "X:" or a share's "\\server\share", which FSA_DETACH is given; "" else. */
    char attached[IFS_ATTACHED];
} ifs_vpb;

/** A name for an FSD: canonical, its drive's VPB, and the drive's current directory. */
typedef struct
{
    int            drive;  ///< 0 for A:.
    unsigned short hvpb;
    char           name[FS_PATH_MAX];  ///< "C:\DIR\FILE".
    unsigned short cur_end;            ///< iCurDirEnd: where the drive's current directory ends in @c name, or 0xFFFF.
    struct cdfsi   cdfsi;
    struct cdfsd   cdfsd;
} ifs_target;

/** An open file's part the router keeps: its VPB and both parts of its entry of the system file table. */
typedef struct
{
    unsigned short hvpb;
    struct sffsi   fsi;
    struct sffsd   fsd;
} ifs_file;

/** A search's part the router keeps. */
typedef struct
{
    unsigned short hvpb;
    struct fsfsi   fsi;
    struct fsfsd   fsd;
} ifs_search;

/**
 * Adds an FSD with its first instance, 0, made with @p parms: at the end of FS_MOUNT's poll, but before the built-in
 * FSDs when it is not one. False when the poll has no room.
 */
bool ifs_register(ifs_fsd *fsd, const char *parms);

/** Adds a further instance of a registered FSD, made with @p parms, at the same place: its number, or -1 for no room.
 */
int ifs_add_instance(ifs_fsd *fsd, const char *parms);

/** Takes an FSD, and its instances, out of the FSDs and the poll: a mini driver, at the hand-over. */
void ifs_unregister(ifs_fsd *fsd);

/**
 * Moves the instance of @p fsd made with @p parms to the end of the poll, before the built-in FSDs, as though it were
 * made now: the boot volume's FSD, when its IFS= line comes.
 */
void ifs_poll_requeue(ifs_fsd *fsd, const char *parms);

/** Whether the poll has room for another instance. */
bool ifs_poll_room(void);

/** Whether an instance of @p fsd was made with exactly these parameters, blanks around them aside. */
bool ifs_has_instance(const ifs_fsd *fsd, const char *parms);

/** The FSD loaded from the file @p path, compared without regard to case, or NULL. */
ifs_fsd *ifs_loaded_from(const char *path);

/** Whether any FSD has more than one instance. */
bool ifs_any_further_instances(void);

/** Looks up an export of an FSD's image by name: its address, or NULL. */
typedef void *(*ifs_export_lookup)(void *context, const char *name);

/**
 * Fills @p fsd from an image's exports: FS_NAME, 1 to 8 letters and digits, FS_ATTRIBUTE, with FSA_LARGEFILE and this
 * interface's version, and every FS_* entry point the kernel calls (FS_COPY may be left out). 0, or
 * DOS64_E_BAD_FORMAT with why the image is refused in @p why.
 */
int ifs_fsd_from_exports(ifs_fsd *fsd, ifs_export_lookup lookup, void *context, const char **why);

/**
 * Fills @p fsd from a mini driver's exports (D392): FS_NAME and FS_ATTRIBUTE as ifs_fsd_from_exports() checks them,
 * and FS_INIT, FS_MOUNT, FS_OPENCREATE, FS_READ, FS_CHGFILEPTRL, FS_CLOSE and FS_FILEINFO; every other entry point
 * answers ERROR_NOT_SUPPORTED, whether the mini driver exports it or not.
 */
int ifs_mini_from_exports(ifs_fsd *fsd, ifs_export_lookup lookup, void *context, const char **why);

/** The FSD of a name, compared without regard to case, or NULL. */
const ifs_fsd *ifs_find_fsd(const char *name);

/** The FSDs in their order: the first for NULL, the next after @p fsd, NULL after the last. */
const ifs_fsd *ifs_next_fsd(const ifs_fsd *fsd);

/** The VPB of a handle, or NULL. */
ifs_vpb *ifs_vpb_get(unsigned short hvpb);

/** The FSD of a VPB, or NULL. */
const ifs_fsd *ifs_fsd_of(unsigned short hvpb);

/**
 * Makes a VPB for a volume of @p sectors sectors of @p bsize bytes on @p device, and polls the local FSDs' instances
 * with MOUNT_MOUNT, @p boot its first sector, until one takes it, whose number is the VPB's vpi_instance. FS_NOT_FS
 * when none does.
 */
fs_status ifs_mount(void *device, uint32_t bsize, uint64_t sectors, uint16_t flags, int drive, const void *boot,
                    unsigned short *hvpb);

/** As ifs_mount(), polling instance @p instance of @p fsd alone. */
fs_status ifs_mount_instance(const ifs_fsd *fsd, unsigned short instance, void *device, uint32_t bsize,
                             uint64_t sectors, uint16_t flags, int drive, const void *boot, unsigned short *hvpb);

/** Makes a VPB that @p fsd has without mounting it, for a drive it is attached to: 0 when none is free. */
unsigned short ifs_vpb_new(const ifs_fsd *fsd, int drive);

/**
 * Attaches @p name, a drive "X:" or a share "\\server\share" without a letter, to the remote FSD @p fsd with FS_ATTACH,
 * on a new VPB of drive @p drive (-1 for none), passing it @p length bytes of @p data: 0 with the VPB's handle, or the
 * FSD's error code. The VPB's release detaches it (FSA_DETACH).
 */
int ifs_attach(const ifs_fsd *fsd, const char *name, int drive, void *data, unsigned short length,
               unsigned short *hvpb);

/** FSA_ATTACH_INFO of an attached VPB: what the FSD tells of it in @p data, up to @p *length bytes. */
int ifs_attach_info(unsigned short hvpb, void *data, unsigned short *length);

/**
 * Of the FSDs with FSA_UNC, the one that takes the UNC name @p name, "\\server" or "\\server\share": each is asked with
 * FS_VERIFYUNCNAME's VUN_PASS1 in their order, then with VUN_PASS2. NULL when none does.
 */
const ifs_fsd *ifs_unc_fsd(const char *name);

/**
 * The length of the share's part of the UNC name @p name, "\\server\share\...", as its server's FSD @p fsd tells it:
 * FS_VERIFYUNCNAME's VUN_PASS1 is given the name with a backslash after it, and the FSD may end it, with a NUL in
 * place of a backslash, where the name of its share ends, as an NFS export's path holds several names. Left whole, or
 * ended elsewhere than after the first name, the share is the first name after the server, as SMB's. 0 when the name
 * names no share.
 */
size_t ifs_unc_share(const ifs_fsd *fsd, const char *name);

/**
 * Sends FS_FSCTL routed by name to @p fsd: its error code, with @p *data_length the bytes it says it gave back in
 * @p data, which may be more than @p data_size when the function tells what all of its answer takes.
 */
int ifs_fsctl_fsd(const ifs_fsd *fsd, unsigned short function, void *parameters, unsigned long parameters_length,
                  void *data, unsigned long data_size, unsigned long *data_length);

/** Tells the FSD that the volume's medium went with files open on it (MOUNT_VOL_REMOVED). */
void ifs_volume_removed(unsigned short hvpb);

/** Lets a VPB go: MOUNT_RELEASE, or FSA_DETACH for one a remote FSD attached, and the VPB is free. */
void ifs_release(unsigned short hvpb);

/**
 * Of two VPBs of one drive, whether they are one volume, the same vpi_vid and vpi_text, as a diskette taken out and
 * put back is, mounted by the same instance of the same FSD.
 */
bool ifs_same_volume(unsigned short a, unsigned short b);

/** Notes that FSH_DOVOLIO met a device's error, which makes the error of the FSD's call FS_IO_ERROR. */
void ifs_note_io_failure(void);

/**
 * lib/fs's status for an FSD's error code. A DOS error that lib/fs has no status for, such as ERROR_WRITE_FAULT or
 * ERROR_NOT_SAME_DEVICE, is FS_IO_ERROR, and ifs_error() tells it, so that it reaches the program as the FSD gave it.
 */
fs_status ifs_status(int error);

/** The DOS error of the last FS_IO_ERROR that ifs_status() made of an FSD's own error, then forgotten; 0 for none. */
uint16_t ifs_error(void);

/** Forgets the FSD's error ifs_error() would tell: a device's error came after it, or a system call starts. */
void ifs_error_forget(void);

// Names.

fs_status ifs_info(ifs_target *t, fs_entry *entry);
fs_status ifs_set_info(ifs_target *t, const fs_time *created, const fs_time *modified, const fs_time *accessed,
                       const uint8_t *attributes);
fs_status ifs_named(ifs_target *t, char *named, size_t size);

/**
 * Writes each name of @p path ("C:\DIR\FILE", or a share's "\\server\share\DIR"), a path of @p t's volume, that is
 * an entry's 8.3 alias as that entry's long name, which no code page or clash in its directory changes (D392): the
 * name the path keeps naming the same entry for as long as the entry is there. Names that are long names already, and
 * names not found, stay as they are. A long name a DOS path cannot hold is its own alias, and stays. @p t is used for
 * the searches, and @p entry with it; FS_NAME_INVALID when the long names do not fit in @p size.
 */
fs_status ifs_long_names(ifs_target *t, fs_entry *entry, char *path, size_t size);

fs_status ifs_chdir(ifs_target *t);
fs_status ifs_mkdir(ifs_target *t);
fs_status ifs_rmdir(ifs_target *t);
fs_status ifs_delete(ifs_target *t);
fs_status ifs_move(ifs_target *from, ifs_target *to);
fs_status ifs_set_attributes(ifs_target *t, uint8_t attributes);
fs_status ifs_fsctl_path(ifs_target *t, unsigned short function, void *parameters, unsigned long parameters_length,
                         void *data, unsigned long data_length, unsigned long *returned);

// Volumes.

fs_status ifs_volume_info(unsigned short hvpb, fs_volume_info *info);
fs_status ifs_set_label(unsigned short hvpb, const char *label);
fs_status ifs_flush(unsigned short hvpb);

/** Sends an FS_FSCTL routed by name to every FSD. */
void ifs_fsctl_all(unsigned short function, void *parameters, unsigned long length);

// Open files.

/**
 * FS_OPENCREATE: @p mode DOS64_OPEN_*'s, @p open_flag OPEN_ACTION_*. The file's VPB gets a user, which ifs_close()'s
 * last close takes back.
 */
fs_status ifs_open(ifs_target *t, uint32_t mode, unsigned short open_flag, uint8_t attributes, ifs_file *file,
                   unsigned short *action);
fs_status ifs_read(ifs_file *file, void *buffer, size_t length, size_t *done);
fs_status ifs_write(ifs_file *file, const void *buffer, size_t length, size_t *done);
fs_status ifs_new_size(ifs_file *file, uint64_t size);
fs_status ifs_commit(ifs_file *file);
fs_status ifs_file_info(ifs_file *file, fs_entry *entry);
fs_status ifs_set_file_times(ifs_file *file, const fs_time *created, const fs_time *modified, const fs_time *accessed);
fs_status ifs_file_lock(ifs_file *file, uint64_t start, uint64_t length, bool lock);
fs_status ifs_file_ioctl(ifs_file *file, unsigned short category, unsigned short function, void *parameters,
                         unsigned long parameters_length, void *data, unsigned long data_length,
                         unsigned long *returned);

/**
 * FS_CLOSE of @p type; the last, FS_CL_FORSYS, takes the VPB's user back. The file is closed whatever the FSD answers,
 * which is what it could not do, as a write fault of what it had not yet written.
 */
fs_status ifs_close(ifs_file *file, unsigned short type);

/** Whether the FSD of an open file checks its sharing modes and locks itself, which the kernel then does not. */
bool ifs_remote_shares(const ifs_file *file);
bool ifs_remote_locks(const ifs_file *file);

// Searches.

/**
 * Starts a search for the pattern @p t names, returning its first match in @p entry and its position: FS_END when
 * nothing matches. The VPB gets a user until ifs_find_close().
 */
fs_status ifs_find_first(ifs_target *t, unsigned short attributes, ifs_search *search, fs_entry *entry,
                         uint64_t *position);
fs_status ifs_find_next(ifs_search *search, fs_entry *entry, uint64_t *position);

/** Starts a closed search again after the entry at @p position, named @p name. */
fs_status ifs_find_resume(ifs_target *t, unsigned short attributes, uint64_t position, const char *name,
                          ifs_search *search, fs_entry *entry, uint64_t *next_position);
void      ifs_find_close(ifs_search *search);

/** Calls every FSD's FS_EXIT for a process that ended. */
void ifs_exit(uint64_t pid);

/** FS_SHUTDOWN, FS_COMMIT_ALL for the open files @p commit gives, FS_FLUSHBUF for every volume, then SD_COMPLETE. */
void ifs_shutdown(void (*commit)(void));

#endif  // DOS64_KERNEL_FS_IFS_H
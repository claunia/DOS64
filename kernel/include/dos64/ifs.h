// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file ifs.h
 * @brief Installable file systems: OS/2's IFS interface, as DOS64 has it (D392).
 *
 * A file system driver (FSD) is an .IFS file: a PE32+ driver image that exports FS_NAME, FS_ATTRIBUTE and the FS_*
 * entry points below, by name, and imports the FSH_* helpers DOS64.SYS exports through dos64krnl.lib, besides the
 * dos64k_* functions of <dos64/driver.h>. The kernel calls FS_INIT, never DriverEntry: once for each IFS= line that
 * names the FSD, each an instance of it. Everything is kept as close to IBM's "Installable File Systems for OS/2
 * Version 3.0" as DOS64 allows: names, order of arguments, flags, levels and error codes. What changes: pointers are
 * 64-bit and the calling convention is the Microsoft x64 one of every DOS64 image; names are UTF-8, compared without
 * regard to case and kept in the case given; times are dos64_time; sizes and positions are 64-bit, through OS/2 4.5's
 * L entry points, which take the place of the 32-bit ones. Each structure is split into the kernel's part (the *fsi
 * ones), which an FSD reads and sometimes writes, and the FSD's own (the *fsd ones), which the kernel never reads. An
 * FSD keeps no pointer to either: the kernel may move them.
 *
 * A mini driver (.MFS) boots DOS64 from a volume of an installable file system: it exports MFS_INIT and MFS_TERM, and
 * FS_INIT, FS_MOUNT, FS_OPENCREATE, FS_READ, FS_CHGFILEPTRL, FS_CLOSE and FS_FILEINFO, enough to read one file: the
 * full driver, which takes its place before anything else is read.
 */

#ifndef DOS64_IFS_H
#define DOS64_IFS_H

#include <dos64/driver.h>

#ifdef __cplusplus
extern "C"
{
#endif

#ifdef DOS64_KERNEL_BUILD
#define DOS64_FSD_EXPORT
#else
/// What an FSD's FS_* entry points, FS_NAME and FS_ATTRIBUTE are declared with, to be exported by name.
#define DOS64_FSD_EXPORT __declspec(dllexport)
#endif

/// The version of this interface, in FS_ATTRIBUTE's bits 28 to 30.
#define DOS64_IFS_VERSION 1

    // FS_ATTRIBUTE.

#define FSA_REMOTE    0x00000001  ///< Attached with FS_ATTACH, never mounted: a redirector.
#define FSA_UNC       0x00000002  ///< Answers FS_VERIFYUNCNAME, for "\\server\share" names.
#define FSA_LOCK      0x00000004  ///< Does its own record locking, through FS_FILELOCKSL; the kernel checks none.
#define FSA_LVL7      0x00000008  ///< Answers FS_PATHINFO's level 7: the path with each name as the disk has it.
#define FSA_PSVR      0x00000010  ///< Remote named pipes, which DOS64 does not have: set by none.
#define FSA_LARGEFILE 0x00000020  ///< 64-bit sizes and positions (OS/2 4.5's); the kernel loads no FSD without it.

/// The FSD's version in FS_ATTRIBUTE, the version of this header it was built for.
#define FSA_VERSION(version) ((unsigned long)(version) << 28)
#define FSA_VERSION_MASK     0x70000000
#define FSA_ADDITIONAL       0x80000000  ///< OS/2's "additional attributes": always 0.

    // Error codes: DOS's, which DOS64_E_* are, by OS/2's names, and those DOS64 did not have. 0xEF00-0xFEFF are each
    // FSD's own.

#define ERROR_INVALID_FUNCTION          DOS64_E_INVALID_FUNCTION
#define ERROR_FILE_NOT_FOUND            DOS64_E_FILE_NOT_FOUND
#define ERROR_PATH_NOT_FOUND            DOS64_E_PATH_NOT_FOUND
#define ERROR_TOO_MANY_OPEN_FILES       DOS64_E_TOO_MANY_OPEN
#define ERROR_ACCESS_DENIED             DOS64_E_ACCESS_DENIED
#define ERROR_INVALID_HANDLE            DOS64_E_INVALID_HANDLE
#define ERROR_NOT_ENOUGH_MEMORY         DOS64_E_NO_MEMORY
#define ERROR_INVALID_ACCESS            DOS64_E_INVALID_ACCESS
#define ERROR_INVALID_DATA              DOS64_E_INVALID_DATA
#define ERROR_INVALID_DRIVE             DOS64_E_INVALID_DRIVE
#define ERROR_CURRENT_DIRECTORY         DOS64_E_CURRENT_DIRECTORY
#define ERROR_NOT_SAME_DEVICE           DOS64_E_NOT_SAME_DEVICE
#define ERROR_NO_MORE_FILES             DOS64_E_NO_MORE_FILES
#define ERROR_WRITE_PROTECT             DOS64_E_WRITE_PROTECT
#define ERROR_NOT_READY                 DOS64_E_NOT_READY
#define ERROR_SEEK                      DOS64_E_SEEK
#define ERROR_WRITE_FAULT               DOS64_E_WRITE_FAULT
#define ERROR_READ_FAULT                DOS64_E_READ_FAULT
#define ERROR_GEN_FAILURE               DOS64_E_GENERAL_FAILURE
#define ERROR_SHARING_VIOLATION         DOS64_E_SHARING_VIOLATION
#define ERROR_LOCK_VIOLATION            DOS64_E_LOCK_VIOLATION
#define ERROR_SHARING_BUFFER_EXCEEDED   DOS64_E_SHARING_BUFFER_FULL
#define ERROR_DISK_FULL                 DOS64_E_DISK_FULL  ///< DOS's 39, where OS/2's DosWrite gave 112.
#define ERROR_NOT_SUPPORTED             DOS64_E_NOT_SUPPORTED
#define ERROR_FILE_EXISTS               DOS64_E_FILE_EXISTS
#define ERROR_CANNOT_MAKE               DOS64_E_CANNOT_MAKE
#define ERROR_INVALID_PASSWORD          DOS64_E_INVALID_PASSWORD
#define ERROR_INVALID_PARAMETER         DOS64_E_INVALID_PARAMETER
#define ERROR_INVALID_NAME              DOS64_E_INVALID_NAME
#define ERROR_DIR_NOT_EMPTY             DOS64_E_DIRECTORY_NOT_EMPTY
#define ERROR_INVALID_ADDRESS           DOS64_E_BAD_POINTER  ///< Memory the program cannot use.
#define ERROR_BUFFER_OVERFLOW           111
#define ERROR_CANNOT_COPY               266     ///< FS_COPY: the kernel copies the file itself.
#define ERROR_VOLUME_NOT_MOUNTED        0xEE00  ///< FS_MOUNT: the FSD does not recognize the volume.
#define ERROR_UNCERTAIN_MEDIA           0xEE01  ///< FSH_DOVOLIO: the drive cannot tell whether its medium changed.
#define ERROR_VOLUME_CHANGED            0xEE02  ///< FSH_DOVOLIO: the volume's medium changed.
#define ERROR_NO_META_MATCH             0xEE03  ///< FSH_WILDMATCH: the name does not match the pattern.
#define ERROR_CHAR_NOT_FOUND            0xEE04  ///< FSH_FINDCHAR: none of the characters was found.
#define ERROR_ATOMIC_LOCK_NOT_SUPPORTED 0xEE05  ///< FS_FILELOCKSL: atomic locks are not supported.

/// The longest canonical path, in bytes of UTF-8 with its terminator, where OS/2's was 260.
#define CCHMAXPATH 512

    // The volume parameter block (VPB), one for each mounted volume and each attached drive.

#define VPI_REMOVABLE 0x0001  ///< vpi_flags: the medium can be taken out.
#define VPI_READONLY  0x0002  ///< vpi_flags: the device cannot be written.

    /** The kernel's part of a VPB. The FSD fills in vpi_vid and vpi_text in FS_MOUNT. */
    struct vpfsi
    {
        unsigned long      vpi_vid;       ///< The volume's serial number, or one the FSD makes for media without it.
        void              *vpi_hDEV;      ///< The kernel's device, for FSH_DOVOLIO2 and FSH_DEVIOCTL.
        unsigned long      vpi_bsize;     ///< Bytes of a sector, up to 4096.
        unsigned long long vpi_totsec;    ///< Sectors of the volume.
        unsigned short     vpi_trksec;    ///< Sectors of a track, 0 when the device has no geometry.
        unsigned short     vpi_nhead;     ///< Heads, 0 when the device has no geometry.
        char               vpi_text[64];  ///< The volume's label, UTF-8, at most 63 bytes.
        unsigned char      vpi_drive;     ///< The drive, 0 for A:.
        unsigned char      vpi_unit;      ///< The device's unit.
        unsigned short     vpi_flags;     ///< VPI_*.
        unsigned short     vpi_instance;  ///< The FSD's instance that mounted it, 0 for its first IFS= line.
    };

    /** The FSD's part of a VPB. */
    struct vpfsd
    { char vpi_work[64] __attribute__((aligned(8))); };

    // The current directory (CDS), one for each drive.

#define CDI_ISVALID   0x80  ///< cdi_flags: cdd_work is the FSD's, as it left it.
#define CDI_ISROOT    0x40  ///< cdi_flags: the current directory is the root.
#define CDI_ISCURRENT 0x20  ///< cdi_flags: cdi_curdir is current.

    /** The kernel's part of a current directory. */
    struct cdfsi
    {
        unsigned short cdi_hVPB;                ///< The volume, 0 for a UNC name.
        unsigned short cdi_end;                 ///< Where the root starts in cdi_curdir: 2 for "C:\".
        char           cdi_flags;               ///< CDI_*.
        char           cdi_curdir[CCHMAXPATH];  ///< The drive's current directory, canonical.
    };

    /** The FSD's part of a current directory. */
    struct cdfsd
    { char cdd_work[16] __attribute__((aligned(8))); };

    // The open file: an entry of the system file table (SFT).

#define ST_SCREAT 0x01  ///< sfi_tstamp: stamp the creation time.
#define ST_PCREAT 0x02  ///< sfi_tstamp: write the creation time to the disk.
#define ST_SWRITE 0x04  ///< sfi_tstamp: stamp the last write time.
#define ST_PWRITE 0x08  ///< sfi_tstamp: write the last write time to the disk.
#define ST_SREAD  0x10  ///< sfi_tstamp: stamp the last access time.
#define ST_PREAD  0x20  ///< sfi_tstamp: write the last access time to the disk.

#define STYPE_FILE   0  ///< sfi_type: a file.
#define STYPE_DEVICE 1  ///< sfi_type: a device an FSD attached.
#define STYPE_NMPIPE 2  ///< sfi_type: a named pipe, which DOS64 does not have.
#define STYPE_FCB    4  ///< sfi_type: an FCB's, never set: the VDM serves FCBs through handles.

    /** The kernel's part of an open file. */
    struct sffsi
    {
        unsigned long      sfi_mode;       ///< DosOpen's mode: DOS64_OPEN_*'s access, sharing and no-inherit bits.
        unsigned short     sfi_hVPB;       ///< The volume.
        dos64_time         sfi_ctime;      ///< Created.
        dos64_time         sfi_atime;      ///< Last accessed.
        dos64_time         sfi_mtime;      ///< Last written.
        long long          sfi_sizel;      ///< The file's size, as the FSD keeps it.
        long long          sfi_positionl;  ///< The position the next read or write starts at.
        unsigned long long sfi_PID;        ///< The process that opened it.
        unsigned long      sfi_selfsfn;    ///< The entry's number in the system file table.
        unsigned char      sfi_tstamp;     ///< ST_*.
        unsigned short     sfi_type;       ///< STYPE_*.
        unsigned char      sfi_DOSattr;    ///< The file's DOS attributes.
        unsigned long long sfi_fileid;     ///< What FS_OPENCREATE says the file is on its volume, for all its names.
    };

    /** The FSD's part of an open file. */
    struct sffsd
    { char sfd_work[64] __attribute__((aligned(8))); };

    // The search.

    /** The kernel's part of a search. */
    struct fsfsi
    { unsigned short fsi_hVPB; };

    /** The FSD's part of a search. */
    struct fsfsd
    { char fsd_work[64] __attribute__((aligned(8))); };

    // FS_FSCTL's arguments.

#define FSCTL_ARG_FILEINSTANCE 0x01  ///< pArgDat->sf: an open file.
#define FSCTL_ARG_CURNAME      0x02  ///< pArgDat->cd: a canonical path.
#define FSCTL_ARG_NULL         0x03  ///< pArgDat->fsdname: routed by the FSD's name.

    struct sf
    {
        struct sffsi *psffsi;
        struct sffsd *psffsd;
    };

    struct cd
    {
        struct cdfsi  *pcdfsi;
        struct cdfsd  *pcdfsd;
        char          *pPath;
        unsigned short iCurDirEnd;
    };

    struct fsdname
    { char *pName; };

    union argdat
    {
        struct sf      sf;
        struct cd      cd;
        struct fsdname fsdname;
    };

    /** A range of an open file for FS_FILELOCKSL. */
    struct filelockl
    {
        long long FileOffset;
        long long RangeLength;
    };

    // Flags of the entry points.

#define FSA_ATTACH      0x00  ///< FS_ATTACH: attach a drive or a device.
#define FSA_DETACH      0x01  ///< FS_ATTACH: detach it.
#define FSA_ATTACH_INFO 0x02  ///< FS_ATTACH: what was attached.

#define CD_EXPLICIT 0x00  ///< FS_CHDIR: change to the directory.
#define CD_VERIFY   0x01  ///< FS_CHDIR: the current directory may have changed with the medium.
#define CD_FREE     0x02  ///< FS_CHDIR: the kernel lets the current directory go.

#define FS_CL_ORDINARY 0x00  ///< FS_CLOSE: not the last close.
#define FS_CL_FORPROC  0x01  ///< FS_CLOSE: the process's last handle of the open.
#define FS_CL_FORSYS   0x02  ///< FS_CLOSE: the last of the system file table's entry.

#define FS_COMMIT_ONE 0x01  ///< FS_COMMIT: for one file.
#define FS_COMMIT_ALL 0x02  ///< FS_COMMIT: for every open file, as buffers are committed or at shutdown.

#define FA_RETRIEVE 0x00  ///< FS_FILEATTRIBUTE: get the attributes.
#define FA_SET      0x01  ///< FS_FILEATTRIBUTE: set them.

#define FI_RETRIEVE 0x00  ///< FS_FILEINFO: get the level's information.
#define FI_SET      0x01  ///< FS_FILEINFO: set it.

#define PI_RETRIEVE 0x00  ///< FS_PATHINFO: get the level's information.
#define PI_SET      0x01  ///< FS_PATHINFO: set it.

#define FF_NOPOS  0x00  ///< FS_FINDFIRST and its kin: records without positions.
#define FF_GETPOS 0x01  ///< FS_FINDFIRST and its kin: each record led by an unsigned long long position.

#define FILE_NON83 0x0040  ///< A name that is not an 8.3 one: FS_MKDIR, FS_MOVE, FS_COPY, FS_FINDFIRST's attributes.

#define FLUSH_RETAIN  0x00  ///< FS_FLUSHBUF: what is cached may stay.
#define FLUSH_DISCARD 0x01  ///< FS_FLUSHBUF: what is cached goes.

#define INFO_RETRIEVE 0x00  ///< FS_FSINFO: get the level's information.
#define INFO_SET      0x01  ///< FS_FSINFO: set it.

#define MOUNT_MOUNT       0x00  ///< FS_MOUNT: mount the volume, whose first sector is given.
#define MOUNT_VOL_REMOVED 0x01  ///< FS_MOUNT: the medium went away with files open on it.
#define MOUNT_RELEASE     0x02  ///< FS_MOUNT: the last reference to the volume went.
#define MOUNT_ACCEPT      0x03  ///< FS_MOUNT: accept the volume for formatting; never called.

#define OPEN_ACTION_FAIL_IF_EXISTS    0x0000  ///< FS_OPENCREATE's usOpenFlag, its low nibble.
#define OPEN_ACTION_OPEN_IF_EXISTS    0x0001
#define OPEN_ACTION_REPLACE_IF_EXISTS 0x0002
#define OPEN_ACTION_FAIL_IF_NEW       0x0000  ///< FS_OPENCREATE's usOpenFlag, its second nibble.
#define OPEN_ACTION_CREATE_IF_NEW     0x0010

#define OPEN_ACCESS_EXECUTE      0x0003  ///< FS_OPENCREATE's ulOpenMode: a program is loaded from the file.
#define OPEN_FLAGS_NO_CACHE      0x1000  ///< FS_OPENCREATE's ulOpenMode.
#define OPEN_FLAGS_WRITE_THROUGH 0x4000  ///< FS_OPENCREATE's ulOpenMode.
#define OPEN_FLAGS_DASD          0x8000  ///< Direct access: never reaches an FSD.

#define FILE_EXISTED   0x0001  ///< FS_OPENCREATE's *pusAction.
#define FILE_CREATED   0x0002
#define FILE_TRUNCATED 0x0003

#define IOFL_WRITETHRU 0x0010  ///< FS_READ's and FS_WRITE's IOflag.
#define IOFL_NOCACHE   0x0020

#define CFP_RELBEGIN 0x00  ///< FS_CHGFILEPTRL: from the start of the file.
#define CFP_RELCUR   0x01  ///< FS_CHGFILEPTRL: from the position.
#define CFP_RELEND   0x02  ///< FS_CHGFILEPTRL: from the end of the file.

#define SD_BEGIN    0x00  ///< FS_SHUTDOWN: shutdown begins.
#define SD_COMPLETE 0x01  ///< FS_SHUTDOWN: everything was committed and flushed.

#define VUN_PASS1 0x0000  ///< FS_VERIFYUNCNAME: from what the FSD knows.
#define VUN_PASS2 0x0001  ///< FS_VERIFYUNCNAME: asking the network.

    // Information levels.

#define FIL_STANDARD          1     ///< FILESTATUS3.
#define FIL_QUERYEASIZE       2     ///< FILESTATUS4.
#define FIL_QUERYEASFROMLIST  3     ///< Extended attributes, which DOS64 does not support.
#define FIL_QUERYALLEAS       4     ///< Extended attributes, which DOS64 does not support.
#define FIL_QUERYFULLNAME     5     ///< Never reaches an FSD.
#define FIL_CASEPRESERVED     7     ///< FS_PATHINFO: the path with each name as the disk has it, for FSA_LVL7.
#define FIL_STANDARDL         11    ///< FILESTATUS3L.
#define FIL_QUERYEASIZEL      12    ///< FILESTATUS4L.
#define FIL_QUERYEASFROMLISTL 13    ///< Extended attributes, which DOS64 does not support.
#define FIL_DOS64             0x40  ///< FILESTATUS_DOS64: the level the kernel asks.

#define FSIL_ALLOC  1     ///< FS_FSINFO: FSALLOCATE.
#define FSIL_VOLSER 2     ///< FS_FSINFO: FSINFO.
#define FSIL_DOS64  0x40  ///< FS_FSINFO: FSINFO_DOS64, the level the kernel asks and sets.

    /** OS/2's date and time of a file, packed in two words: years from 1980, and seconds in steps of two. */
    typedef unsigned short FDATE;
    typedef unsigned short FTIME;

#pragma pack(push, 1)

    /** FIL_STANDARD's information. */
    typedef struct
    {
        FDATE         fdateCreation;
        FTIME         ftimeCreation;
        FDATE         fdateLastAccess;
        FTIME         ftimeLastAccess;
        FDATE         fdateLastWrite;
        FTIME         ftimeLastWrite;
        unsigned long cbFile;
        unsigned long cbFileAlloc;
        unsigned long attrFile;
    } FILESTATUS3;

    /** FIL_QUERYEASIZE's information. */
    typedef struct
    {
        FDATE         fdateCreation;
        FTIME         ftimeCreation;
        FDATE         fdateLastAccess;
        FTIME         ftimeLastAccess;
        FDATE         fdateLastWrite;
        FTIME         ftimeLastWrite;
        unsigned long cbFile;
        unsigned long cbFileAlloc;
        unsigned long attrFile;
        unsigned long cbList;
    } FILESTATUS4;

    /** FIL_STANDARDL's information. */
    typedef struct
    {
        FDATE         fdateCreation;
        FTIME         ftimeCreation;
        FDATE         fdateLastAccess;
        FTIME         ftimeLastAccess;
        FDATE         fdateLastWrite;
        FTIME         ftimeLastWrite;
        long long     cbFile;
        long long     cbFileAlloc;
        unsigned long attrFile;
    } FILESTATUS3L;

    /** FIL_QUERYEASIZEL's information. */
    typedef struct
    {
        FDATE         fdateCreation;
        FTIME         ftimeCreation;
        FDATE         fdateLastAccess;
        FTIME         ftimeLastAccess;
        FDATE         fdateLastWrite;
        FTIME         ftimeLastWrite;
        long long     cbFile;
        long long     cbFileAlloc;
        unsigned long attrFile;
        unsigned long cbList;
    } FILESTATUS4L;

    /** FSIL_ALLOC's information. */
    typedef struct
    {
        unsigned long  idFileSystem;
        unsigned long  cSectorUnit;
        unsigned long  cUnit;
        unsigned long  cUnitAvail;
        unsigned short cbSector;
    } FSALLOCATE;

    /** A volume's label, as FSIL_VOLSER has it. */
    typedef struct
    {
        unsigned char cch;
        char          szVolLabel[12];
    } VOLUMELABEL;

    /** FSIL_VOLSER's information. */
    typedef struct
    {
        FDATE       fdateCreation;
        FTIME       ftimeCreation;
        VOLUMELABEL vol;
    } FSINFO;

#pragma pack(pop)

    /**
     * FIL_DOS64's information: what DOS64's programs get of a file. In FS_FINDFIRST's records it is followed by the
     * long name (FINDBUF_DOS64), led by an unsigned long long position with FF_GETPOS.
     */
    typedef struct
    {
        dos64_time         ftCreation;
        dos64_time         ftLastAccess;
        dos64_time         ftLastWrite;
        unsigned long long cbFile;
        unsigned long long cbFileAlloc;
        unsigned long long ullFileId;        ///< sfi_fileid's number: the same for each of the file's names.
        unsigned long      attrFile;         ///< DOS attributes, without the hidden one of DR-DOS's passwords.
        unsigned short     usDrDosRights;    ///< DR-DOS's rights word of FAT12 and FAT16, 0 without a password.
        unsigned short     usDrDosHash;      ///< DR-DOS's password hash.
        char               szShortName[78];  ///< The 8.3 alias, UTF-8; "" on file systems without them.
    } FILESTATUS_DOS64;

/// The longest long name of a FIL_DOS64 record, in bytes without its terminator.
#define CCHMAXNAME_DOS64 767

    /** A FIL_DOS64 record of FS_FINDFIRST and its kin, without the position that FF_GETPOS puts before it. */
    typedef struct
    {
        FILESTATUS_DOS64 fs;
        unsigned short   cbName;                        ///< Bytes of szName, without its terminator.
        char             szName[CCHMAXNAME_DOS64 + 1];  ///< The long name, UTF-8; only cbName + 1 bytes are given.
    } FINDBUF_DOS64;

/// The bytes a FIL_DOS64 record of FS_FINDFIRST takes for a name of @p cbName bytes, without its position.
#define FINDBUF_DOS64_SIZE(cbName) (__builtin_offsetof(FINDBUF_DOS64, szName) + (cbName) + 1)

    /** FSIL_DOS64's information: what DOS64's programs get of a volume. */
    typedef struct
    {
        char               szFileSystem[16];  ///< "FAT32", "exFAT", "ISO9660": the file system, not FS_NAME.
        char               szLabel[64];       ///< UTF-8; "" without a label. INFO_SET sets it.
        unsigned long      ulSerial;
        unsigned long      cbSector;
        unsigned long      cbCluster;
        unsigned long long cClusters;
        unsigned long long cClustersAvail;
    } FSINFO_DOS64;

    // FS_FSCTL's functions: 3 to 0x7FFF are each FSD's own, and 0x8000 to 0xFFFF DOS64's, which the kernel sends, but
    // for the network's, 0x8100 to 0x81FF, which programs may send too, by the FSD's name.

#define FSCTL_FUNC_NONE            0x0000
#define FSCTL_FUNC_NEW_INFO        0x0001  ///< The text of the FSD's error code in pParm: into pData.
#define FSCTL_FUNC_EASIZE          0x0002  ///< The largest EA and EA list: two unsigned shorts, 0 in DOS64.
#define FSCTL_FUNC_CODEPAGE        0x8000  ///< By name: pParm the new active code page, an unsigned short.
#define FSCTL_FUNC_RECODE          0x8001  ///< By path: pParm the path's code page, an unsigned short; pData the path.
#define FSCTL_FUNC_DRDOS_PASSWORD  0x8002  ///< By path: pParm FSCTL_DRDOS_PASSWORD; no path asks if the volume can.
#define FSCTL_FUNC_NET_VIEW        DOS64_FSCTL_FUNC_NET_VIEW         ///< By name: NET VIEW, as syscalls.h says.
#define FSCTL_FUNC_NET_PASSWORD    DOS64_FSCTL_FUNC_NET_PASSWORD     ///< By name: NET PASSWORD.
#define FSCTL_FUNC_NET_SERVER_TIME DOS64_FSCTL_FUNC_NET_SERVER_TIME  ///< By name: NET TIME, pParm without backslashes.

    /** FSCTL_FUNC_DRDOS_PASSWORD's parameters: DR-DOS's rights word and hash; rights 0 remove the password. */
    typedef struct
    {
        unsigned short usRights;
        unsigned short usHash;
    } FSCTL_DRDOS_PASSWORD;

#define IOCTL_CAT_DISK  0x08  ///< FSH_DOVOLIO2's and FSH_DEVIOCTL's category: a DOS64_IOCTL_* drive function.
#define IOCTL_CAT_DOS64 0x80  ///< FS_IOCTL's category: a DOS64_IOCTL_* file function, DOS64_IOCTL_FILE_EXTENTS.

    // The entry points of an FSD.

    /// The FSD's name: 1 to 8 letters and digits, its file <FS_NAME>.IFS.
    extern DOS64_FSD_EXPORT char          FS_NAME[];
    /// FSA_* and FSA_VERSION(DOS64_IFS_VERSION).
    extern DOS64_FSD_EXPORT unsigned long FS_ATTRIBUTE;

    DOS64_FSD_EXPORT int  FS_ATTACH(unsigned short flag, char *pDev, struct vpfsd *pvpfsd, struct cdfsd *pcdfsd,
                                    void *pParm, unsigned short *pLen);
    DOS64_FSD_EXPORT int  FS_CHDIR(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pDir,
                                   unsigned short iCurDirEnd);
    DOS64_FSD_EXPORT int  FS_CHGFILEPTRL(struct sffsi *psffsi, struct sffsd *psffsd, long long offset,
                                         unsigned short type, unsigned short IOflag);
    DOS64_FSD_EXPORT int  FS_CLOSE(unsigned short type, unsigned short IOflag, struct sffsi *psffsi,
                                   struct sffsd *psffsd);
    DOS64_FSD_EXPORT int  FS_COMMIT(unsigned short type, unsigned short IOflag, struct sffsi *psffsi,
                                    struct sffsd *psffsd);
    DOS64_FSD_EXPORT int  FS_COPY(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc,
                                  unsigned short iSrcCurDirEnd, char *pDst, unsigned short iDstCurDirEnd,
                                  unsigned short nameType);
    DOS64_FSD_EXPORT int  FS_DELETE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pFile, unsigned short iCurDirEnd);
    DOS64_FSD_EXPORT void FS_EXIT(unsigned short uid, unsigned long long pid, unsigned short pdb);
    DOS64_FSD_EXPORT int  FS_FILEATTRIBUTE(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                           unsigned short iCurDirEnd, unsigned short *pAttr);
    DOS64_FSD_EXPORT int  FS_FILEINFO(unsigned short flag, struct sffsi *psffsi, struct sffsd *psffsd,
                                      unsigned short level, char *pData, unsigned short cbData, unsigned short IOflag);
    DOS64_FSD_EXPORT int  FS_FILELOCKSL(struct sffsi *psffsi, struct sffsd *psffsd, struct filelockl *pUnLockRange,
                                        struct filelockl *pLockRange, unsigned long timeout, unsigned long flags);
    DOS64_FSD_EXPORT int  FS_FINDCLOSE(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd);
    DOS64_FSD_EXPORT int FS_FINDFIRST(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                      unsigned short iCurDirEnd, unsigned short attr, struct fsfsi *pfsfsi,
                                      struct fsfsd *pfsfsd, char *pData, unsigned short cbData, unsigned short *pcMatch,
                                      unsigned short level, unsigned short flags);
    DOS64_FSD_EXPORT int FS_FINDFROMNAME(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                                         unsigned short *pcMatch, unsigned short level, unsigned long long position,
                                         char *pName, unsigned short flags);
    DOS64_FSD_EXPORT int FS_FINDNEXT(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                                     unsigned short *pcMatch, unsigned short level, unsigned short flags);
    DOS64_FSD_EXPORT int FS_FLUSHBUF(unsigned short hVPB, unsigned short flag);
    DOS64_FSD_EXPORT int FS_FSCTL(union argdat *pArgDat, unsigned short iArgType, unsigned short func, char *pParm,
                                  unsigned long lenParm, unsigned long *plenParmIO, char *pData, unsigned long lenData,
                                  unsigned long *plenDataIO);
    DOS64_FSD_EXPORT int FS_FSINFO(unsigned short flag, unsigned short hVPB, char *pData, unsigned short cbData,
                                   unsigned short level);
    DOS64_FSD_EXPORT int FS_INIT(char *szParm, const dos64_driver_info *pInfo, void *pMiniFSD,
                                 unsigned short usInstance);
    DOS64_FSD_EXPORT int FS_IOCTL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned short cat, unsigned short func,
                                  char *pParm, unsigned long lenMaxParm, unsigned long *plenInOutParm, char *pData,
                                  unsigned long lenMaxData, unsigned long *plenInOutData);
    DOS64_FSD_EXPORT int FS_MKDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                                  char *pEABuf, unsigned short flags);
    DOS64_FSD_EXPORT int FS_MOUNT(unsigned short flag, struct vpfsi *pvpfsi, struct vpfsd *pvpfsd, unsigned short hVPB,
                                  char *pBoot);
    DOS64_FSD_EXPORT int FS_MOVE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc, unsigned short iSrcCurDirEnd,
                                 char *pDst, unsigned short iDstCurDirEnd, unsigned short flags);
    DOS64_FSD_EXPORT int FS_NEWSIZEL(struct sffsi *psffsi, struct sffsd *psffsd, unsigned long long len,
                                     unsigned short IOflag);
    DOS64_FSD_EXPORT int FS_OPENCREATE(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                       unsigned short iCurDirEnd, struct sffsi *psffsi, struct sffsd *psffsd,
                                       unsigned long ulOpenMode, unsigned short usOpenFlag, unsigned short *pusAction,
                                       unsigned short usAttr, char *pcEABuf, unsigned short *pfgenflag);
    DOS64_FSD_EXPORT int FS_PATHINFO(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                                     unsigned short iCurDirEnd, unsigned short level, char *pData,
                                     unsigned short cbData);
    DOS64_FSD_EXPORT int FS_PROCESSNAME(char *pNameBuf);
    DOS64_FSD_EXPORT int FS_READ(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                                 unsigned short IOflag);
    DOS64_FSD_EXPORT int FS_RMDIR(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd);
    DOS64_FSD_EXPORT int FS_SHUTDOWN(unsigned short type, unsigned long reserved);
    DOS64_FSD_EXPORT int FS_VERIFYUNCNAME(unsigned short flag, char *pName);
    DOS64_FSD_EXPORT int FS_WRITE(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen,
                                  unsigned short IOflag);

    // The entry points of a mini driver, besides its FS_* ones.

    DOS64_FSD_EXPORT int MFS_INIT(void *pBootData, char *pBoot, void **pMiniFSD);
    DOS64_FSD_EXPORT int MFS_TERM(void);

    // The helpers DOS64.SYS exports.

#define DVIO_OPREAD    0x0000  ///< FSH_DOVOLIO: read.
#define DVIO_OPWRITE   0x0001  ///< FSH_DOVOLIO: write.
#define DVIO_OPBYPASS  0x0002  ///< FSH_DOVOLIO: around the cache.
#define DVIO_OPVERIFY  0x0004  ///< FSH_DOVOLIO: read back what was written.
#define DVIO_OPHARDERR 0x0008  ///< FSH_DOVOLIO: a hard error is returned, never noted for the program.
#define DVIO_OPWRTHRU  0x0010  ///< FSH_DOVOLIO: write through the cache.
#define DVIO_OPNCACHE  0x0020  ///< FSH_DOVOLIO: do not fill the cache.

#define DVIO_ALLOWFAIL   0x01  ///< FSH_DOVOLIO's fAllowed.
#define DVIO_ALLOWABORT  0x02
#define DVIO_ALLOWRETRY  0x04
#define DVIO_ALLOWIGNORE 0x08

#define CE_ALLOWFAIL   0x0001  ///< FSH_CRITERROR's fAllowed.
#define CE_ALLOWABORT  0x0002
#define CE_ALLOWRETRY  0x0004
#define CE_ALLOWIGNORE 0x0008
#define CE_ALLOWACK    0x0010

#define CE_RETIGNORE 0x0000  ///< FSH_CRITERROR's answers.
#define CE_RETRETRY  0x0001
#define CE_RETFAIL   0x0003
#define CE_RETACK    0x0004

#define PB_OPREAD  0x0000  ///< FSH_PROBEBUF: the FSD reads the memory.
#define PB_OPWRITE 0x0001  ///< FSH_PROBEBUF: the FSD writes it.

#define QSI_SECSIZE  0x01  ///< FSH_QSYSINFO: the largest sector, an unsigned short.
#define QSI_PROCID   0x02  ///< FSH_QSYSINFO: QSI_PROCID_INFO.
#define QSI_THREADNO 0x03  ///< FSH_QSYSINFO: the thread, an unsigned short: 1.
#define QSI_VERIFY   0x04  ///< FSH_QSYSINFO: VERIFY's setting, an unsigned char.
#define QSI_CODEPAGE 0x80  ///< FSH_QSYSINFO: the active code page's number, an unsigned short.
#define QSI_DBCS     0x81  ///< FSH_QSYSINFO: a double-byte code page's characters of two bytes, QSI_DBCS_INFO.

    /** FSH_QSYSINFO's QSI_PROCID: the running process. */
    typedef struct
    {
        unsigned long long PID;
    } QSI_PROCID_INFO;

    /**
     * FSH_QSYSINFO's QSI_DBCS: the characters of two bytes of a double-byte code page (932, 936, 949 or 950), as the
     * kernel read them from DBCS.SYS, for the FSD to read and make short names with. @c usCodePage names the code page
     * on entry, 0 for the active one, and is the code page on return. The tables stay as long as DOS64 runs.
     */
    typedef struct
    {
        unsigned short        usCodePage;
        unsigned char         bLeadFirst, bLeadLast;    ///< The lead bytes the tables cover, first and last.
        unsigned char         bTrailFirst, bTrailLast;  ///< The trail bytes they cover, first and last.
        const unsigned short *pToUnicode;    ///< The character of each pair covered, lead by lead; U+FFFD for none.
        const unsigned short *pFromUnicode;  ///< Pairs of a character and its code (lead << 8 | trail), by character.
        unsigned long         cFromUnicode;  ///< The number of pairs @c pFromUnicode has.
    } QSI_DBCS_INFO;

    DOS64_KERNEL_API int  FSH_ADDSHARE(char *pName, unsigned short mode, unsigned short hVPB,
                                       unsigned long long *phShare);
    DOS64_KERNEL_API int  FSH_CANONICALIZE(char *pPathName, unsigned short cbPathBuf, char *pPathBuf,
                                           unsigned short *pFlags);
    DOS64_KERNEL_API int  FSH_CRITERROR(unsigned short cbMessage, char *pMessage, unsigned short nSubs, char *pSubs,
                                        unsigned short fAllowed);
    DOS64_KERNEL_API int  FSH_DEVIOCTL(unsigned short flag, void *hDev, unsigned long sfn, unsigned short cat,
                                       unsigned short func, void *pParm, unsigned long cbParm, void *pData,
                                       unsigned long cbData);
    DOS64_KERNEL_API int  FSH_DOVOLIO(unsigned short operation, unsigned short fAllowed, unsigned short hVPB,
                                      void *pData, unsigned long *pcSec, unsigned long long iSec);
    DOS64_KERNEL_API int  FSH_DOVOLIO2(void *hDev, unsigned long sfn, unsigned short cat, unsigned short func,
                                       void *pParm, unsigned long cbParm, void *pData, unsigned long cbData);
    DOS64_KERNEL_API int  FSH_FINDCHAR(unsigned short nChars, char *pChars, char **ppStr);
    DOS64_KERNEL_API int  FSH_FINDDUPHVPB(unsigned short hVPB, unsigned short *phVPB);
    DOS64_KERNEL_API int  FSH_GETVOLPARM(unsigned short hVPB, struct vpfsi **ppVPBfsi, struct vpfsd **ppVPBfsd);
    DOS64_KERNEL_API void FSH_INTERR(char *pMsg, unsigned short cbMsg);
    DOS64_KERNEL_API int  FSH_ISCURDIRPREFIX(char *pName);
    DOS64_KERNEL_API void FSH_LOADCHAR(char **ppStr, unsigned long *pChar);
    DOS64_KERNEL_API int  FSH_NAMEFROMSFN(unsigned long sfn, char *pName, unsigned short *pcbName);
    DOS64_KERNEL_API void FSH_PREVCHAR(char *pBeg, char **ppStr);
    DOS64_KERNEL_API int  FSH_PROBEBUF(unsigned short operation, void *pData, unsigned long cbData);
    DOS64_KERNEL_API int  FSH_QSYSINFO(unsigned short index, void *pData, unsigned short cbData);
    DOS64_KERNEL_API int  FSH_REMOVESHARE(unsigned long long hShare);
    DOS64_KERNEL_API int  FSH_SETVOLUME(unsigned short hVPB, unsigned short fControl);
    DOS64_KERNEL_API int  FSH_STACKSPACE(unsigned long long *pStackSpace);
    DOS64_KERNEL_API void FSH_STORECHAR(unsigned long ch, char **ppStr);
    DOS64_KERNEL_API int  FSH_UPPERCASE(char *szPathName, unsigned short cbPathBuf, char *pPathBuf);
    DOS64_KERNEL_API int  FSH_WILDMATCH(char *pPat, char *pStr);
    DOS64_KERNEL_API void FSH_YIELD(void);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_IFS_H
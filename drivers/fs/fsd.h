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
 * @file fsd.h
 * @brief The adapter from OS/2's FS_* entry points to lib/fs's file systems (D392).
 *
 * The functions take the FS_* entry points' arguments, in their order; only fsd_mount() is told which of lib/fs's
 * drivers to mount the volume with. Every other call finds its volume through FSH_GETVOLPARM, and the driver in it, so
 * one set of these functions serves every file system lib/fs reads: FAT's, exFAT's and CDs'. The kernel takes them as
 * its built-in FSDs until those become FAT.IFS, EXFAT.IFS and CDFS.IFS, which will define their FS_* exports with them.
 * The volume's data is in its VPB's vpfsd, an open file's in its sffsd and a search's in its fsfsd, each a pointer to
 * what the adapter allocates. Paths are walked from the root at each call, with fs_walk().
 */

#ifndef DOS64_DRIVERS_FS_FSD_H
#define DOS64_DRIVERS_FS_FSD_H

#include <dos64/ifs.h>
#include <fs/fs.h>

/** The error code of a lib/fs status, as an FSD returns it. */
int fsd_error(fs_status status);

/** FS_MOUNT, mounting with @p driver. */
int fsd_mount(const fs_driver *driver, unsigned short flag, struct vpfsi *pvpfsi, struct vpfsd *pvpfsd,
              unsigned short hVPB, char *pBoot);

/**
 * Takes a volume mounted elsewhere, as a network redirector's share is, for the VPB @p hVPB: its calls go to it as to a
 * volume fsd_mount() mounted, and MOUNT_RELEASE unmounts it.
 */
int fsd_adopt(fs_volume *volume, struct vpfsd *pvpfsd, unsigned short hVPB);

/** The lib/fs file of an open the adapter made, for an FSD's own calls on it: NULL for none. */
fs_file *fsd_file_of(struct sffsd *psffsd);

int  fsd_attach(unsigned short flag, char *pDev, struct vpfsd *pvpfsd, struct cdfsd *pcdfsd, void *pParm,
                unsigned short *pLen);
int  fsd_chdir(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pDir, unsigned short iCurDirEnd);
int  fsd_chgfileptrl(struct sffsi *psffsi, struct sffsd *psffsd, long long offset, unsigned short type,
                     unsigned short IOflag);
int  fsd_close(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd);
int  fsd_commit(unsigned short type, unsigned short IOflag, struct sffsi *psffsi, struct sffsd *psffsd);
int  fsd_copy(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc, unsigned short iSrcCurDirEnd,
              char *pDst, unsigned short iDstCurDirEnd, unsigned short nameType);
int  fsd_delete(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pFile, unsigned short iCurDirEnd);
void fsd_exit(unsigned short uid, unsigned long long pid, unsigned short pdb);
int  fsd_fileattribute(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                       unsigned short iCurDirEnd, unsigned short *pAttr);
int  fsd_fileinfo(unsigned short flag, struct sffsi *psffsi, struct sffsd *psffsd, unsigned short level, char *pData,
                  unsigned short cbData, unsigned short IOflag);
int  fsd_filelocksl(struct sffsi *psffsi, struct sffsd *psffsd, struct filelockl *pUnLockRange,
                    struct filelockl *pLockRange, unsigned long timeout, unsigned long flags);
int  fsd_findclose(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd);
int  fsd_findfirst(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                   unsigned short attr, struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                   unsigned short *pcMatch, unsigned short level, unsigned short flags);
int  fsd_findfromname(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                      unsigned short *pcMatch, unsigned short level, unsigned long long position, char *pName,
                      unsigned short flags);
int  fsd_findnext(struct fsfsi *pfsfsi, struct fsfsd *pfsfsd, char *pData, unsigned short cbData,
                  unsigned short *pcMatch, unsigned short level, unsigned short flags);
int  fsd_flushbuf(unsigned short hVPB, unsigned short flag);
int  fsd_fsctl(union argdat *pArgDat, unsigned short iArgType, unsigned short func, char *pParm, unsigned long lenParm,
               unsigned long *plenParmIO, char *pData, unsigned long lenData, unsigned long *plenDataIO);
int  fsd_fsinfo(unsigned short flag, unsigned short hVPB, char *pData, unsigned short cbData, unsigned short level);
int  fsd_init(char *szParm, const dos64_driver_info *pInfo, void *pMiniFSD, unsigned short usInstance);
int  fsd_ioctl(struct sffsi *psffsi, struct sffsd *psffsd, unsigned short cat, unsigned short func, char *pParm,
               unsigned long lenMaxParm, unsigned long *plenInOutParm, char *pData, unsigned long lenMaxData,
               unsigned long *plenInOutData);
int  fsd_mkdir(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd, char *pEABuf,
               unsigned short flags);
int  fsd_move(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pSrc, unsigned short iSrcCurDirEnd, char *pDst,
              unsigned short iDstCurDirEnd, unsigned short flags);
int  fsd_newsizel(struct sffsi *psffsi, struct sffsd *psffsd, unsigned long long len, unsigned short IOflag);
int  fsd_opencreate(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd,
                    struct sffsi *psffsi, struct sffsd *psffsd, unsigned long ulOpenMode, unsigned short usOpenFlag,
                    unsigned short *pusAction, unsigned short usAttr, char *pcEABuf, unsigned short *pfgenflag);
int  fsd_pathinfo(unsigned short flag, struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName,
                  unsigned short iCurDirEnd, unsigned short level, char *pData, unsigned short cbData);
int  fsd_processname(char *pNameBuf);
int  fsd_read(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen, unsigned short IOflag);
int  fsd_rmdir(struct cdfsi *pcdfsi, struct cdfsd *pcdfsd, char *pName, unsigned short iCurDirEnd);
int  fsd_shutdown(unsigned short type, unsigned long reserved);
int  fsd_verifyuncname(unsigned short flag, char *pName);
int  fsd_write(struct sffsi *psffsi, struct sffsd *psffsd, char *pData, unsigned long *pLen, unsigned short IOflag);

#endif  // DOS64_DRIVERS_FS_FSD_H
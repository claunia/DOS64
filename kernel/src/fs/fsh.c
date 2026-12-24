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
 * @file fsh.c
 * @brief The FSH_* helpers DOS64.SYS exports to file system drivers (D392).
 *
 * FSH_DOVOLIO reads and writes a volume through the block cache, which stays coherent: DVIO_OPBYPASS and DVIO_OPWRTHRU
 * write through it to the disk at once, and DVIO_OPNCACHE fills it all the same. A device's error is noted for the
 * system call that met it, whose critical error the program's handler is asked about when it returns; DVIO_OPHARDERR
 * only returns it. The device IOCTLs of FSH_DOVOLIO2 and FSH_DEVIOCTL are not answered yet.
 */

#include <base/string.h>
#include <fs/names.h>
#include <nls/codepage.h>

#include "arch/gdt.h"
#include "block/bcache.h"
#include "core/kernel.h"
#include "core/panic.h"
#include "core/syscall.h"
#include "core/work.h"
#include "fs/ifs.h"
#include "fs/vfs.h"
#include "proc/critical.h"
#include "proc/handles.h"
#include "proc/process.h"
#include "proc/sharing.h"

#define SHARES 64  ///< Names FSH_ADDSHARE keeps at once.

extern uint64_t *tss_rsp0;

static struct
{
    unsigned long long handle;  ///< 0 when free.
    unsigned short     hvpb;
    unsigned short     mode;
    char               name[FS_PATH_MAX];
} shares[SHARES];

static unsigned long long next_share = 1;

DOS64_KERNEL_API int FSH_ADDSHARE(char *pName, unsigned short mode, unsigned short hVPB, unsigned long long *phShare)
{
    int free = -1;

    if(!pName || !phShare || base_strlen(pName) >= FS_PATH_MAX) return ERROR_INVALID_PARAMETER;

    for(int i = 0; i < SHARES; i++)
    {
        if(!shares[i].handle)
        {
            if(free < 0) free = i;

            continue;
        }

        if(shares[i].hvpb == hVPB && !nls_utf8_casecmp(shares[i].name, pName) &&
           share_check(shares[i].mode, mode, false) != SHARE_ALLOWED)
            return ERROR_SHARING_VIOLATION;
    }

    if(free < 0) return ERROR_SHARING_BUFFER_EXCEEDED;

    shares[free].handle = next_share++;
    shares[free].hvpb   = hVPB;
    shares[free].mode   = mode;
    base_strlcpy(shares[free].name, pName, sizeof(shares[free].name));
    *phShare = shares[free].handle;
    return 0;
}

DOS64_KERNEL_API int FSH_REMOVESHARE(unsigned long long hShare)
{
    for(int i = 0; i < SHARES; i++)
        if(hShare && shares[i].handle == hShare)
        {
            shares[i].handle = 0;
            return 0;
        }

    return ERROR_INVALID_HANDLE;
}

/** Whether the last name of a canonical path is an 8.3 one. */
static bool short_name(const char *path)
{
    const char *last = base_strrchr(path, '\\');
    uint8_t     parsed[FS_SHORT_NAME];

    return !last || !last[1] || fs_short_name_parse(last + 1, vfs_codepage(), parsed);
}

DOS64_KERNEL_API int FSH_CANONICALIZE(char *pPathName, unsigned short cbPathBuf, char *pPathBuf, unsigned short *pFlags)
{
    char canonical[FS_PATH_MAX];
    int  drive;

    if(!pPathName || !pPathBuf) return ERROR_INVALID_PARAMETER;

    fs_status status = vfs_resolve(pPathName, &drive, canonical, sizeof(canonical));

    if(status != FS_OK) return status == FS_NOT_FOUND ? ERROR_INVALID_DRIVE : ERROR_INVALID_NAME;

    if(base_strlen(canonical) >= cbPathBuf) return ERROR_BUFFER_OVERFLOW;

    base_strlcpy(pPathBuf, canonical, cbPathBuf);

    if(pFlags) *pFlags = short_name(canonical) ? 0 : FILE_NON83;

    return 0;
}

DOS64_KERNEL_API int FSH_CRITERROR(unsigned short cbMessage, char *pMessage, unsigned short nSubs, char *pSubs,
                                   unsigned short fAllowed)
{
    (void)cbMessage, (void)pMessage, (void)nSubs, (void)pSubs, (void)fAllowed;

    // The program's handler is asked when the system call returns, and Retry runs it again.
    critical_note(vfs_current_drive(), NULL, false, 0);
    return CE_RETFAIL;
}

DOS64_KERNEL_API int FSH_DEVIOCTL(unsigned short flag, void *hDev, unsigned long sfn, unsigned short cat,
                                  unsigned short func, void *pParm, unsigned long cbParm, void *pData,
                                  unsigned long cbData)
{
    (void)flag, (void)hDev, (void)sfn, (void)cat, (void)func, (void)pParm, (void)cbParm, (void)pData, (void)cbData;

    return ERROR_NOT_SUPPORTED;
}

DOS64_KERNEL_API int FSH_DOVOLIO2(void *hDev, unsigned long sfn, unsigned short cat, unsigned short func, void *pParm,
                                  unsigned long cbParm, void *pData, unsigned long cbData)
{ return FSH_DEVIOCTL(0, hDev, sfn, cat, func, pParm, cbParm, pData, cbData); }

/** Reads back what was written, sector by sector, for DVIO_OPVERIFY. */
static block_status verify(block_device *device, unsigned long bsize, uint64_t first, uint32_t count,
                           const uint8_t *written)
{
    static uint8_t sector[4096];  // Kept off the kernel stack; one call runs at a time.
    block_status   status = BLOCK_OK;

    for(uint32_t i = 0; status == BLOCK_OK && i < count; i++)
    {
        status = bcache_read(device, first + i, 1, sector);

        if(status == BLOCK_OK && base_memcmp(sector, written + (size_t)i * bsize, bsize)) status = BLOCK_ERROR;
    }

    return status;
}

DOS64_KERNEL_API int FSH_DOVOLIO(unsigned short operation, unsigned short fAllowed, unsigned short hVPB, void *pData,
                                 unsigned long *pcSec, unsigned long long iSec)
{
    (void)fAllowed;

    ifs_vpb *v = ifs_vpb_get(hVPB);

    if(!v || !pcSec) return ERROR_INVALID_PARAMETER;

    block_device *device = v->fsi.vpi_hDEV;
    uint32_t      count  = (uint32_t)*pcSec;
    block_status  status;

    // A volume whose medium went is not the disk in the drive.
    if(v->removed || !device)
        status = BLOCK_NO_MEDIA;
    else if(iSec + count > v->fsi.vpi_totsec || iSec + count < iSec)
        status = BLOCK_OUT_OF_RANGE;
    else if(operation & DVIO_OPWRITE)
    {
        status = bcache_write(device, iSec, count, pData);

        if(status == BLOCK_OK && (operation & (DVIO_OPBYPASS | DVIO_OPWRTHRU))) status = bcache_flush(device);

        if(status == BLOCK_OK && (operation & DVIO_OPVERIFY) && v->fsi.vpi_bsize <= 4096)
            status = verify(device, v->fsi.vpi_bsize, iSec, count, pData);
    }
    else
        status = bcache_read(device, iSec, count, pData);

    if(status == BLOCK_OK) return 0;

    *pcSec = 0;
    vfs_io_failed(status);

    if(!(operation & DVIO_OPHARDERR)) ifs_note_io_failure();

    return block_status_error(status);
}

/** The bytes of the UTF-8 character at @p p: 1 for a byte that starts none. */
static size_t char_length(const char *p)
{
    uint32_t c;
    size_t   n = nls_utf8_decode(p, 4, &c);

    return n ? n : 1;
}

DOS64_KERNEL_API void FSH_LOADCHAR(char **ppStr, unsigned long *pChar)
{
    uint32_t c = (unsigned char)**ppStr;
    size_t   n = nls_utf8_decode(*ppStr, 4, &c);

    *pChar = n ? c : (unsigned char)**ppStr;
    *ppStr += n ? n : 1;
}

DOS64_KERNEL_API void FSH_STORECHAR(unsigned long ch, char **ppStr)
{
    size_t n = nls_utf8_encode((uint32_t)ch, *ppStr);

    if(!n)
    {
        **ppStr = '?';
        n       = 1;
    }

    *ppStr += n;
}

DOS64_KERNEL_API void FSH_PREVCHAR(char *pBeg, char **ppStr)
{
    char *p = *ppStr;

    if(p <= pBeg) return;

    p--;

    // Back over the continuation bytes to the character's first.
    while(p > pBeg && ((unsigned char)*p & 0xC0) == 0x80) p--;

    *ppStr = p;
}

DOS64_KERNEL_API int FSH_FINDCHAR(unsigned short nChars, char *pChars, char **ppStr)
{
    for(char *p = *ppStr; *p; p += char_length(p))
        for(char *c = pChars; c < pChars + nChars; c += char_length(c))
            if(char_length(c) == char_length(p) && !base_memcmp(c, p, char_length(p)))
            {
                *ppStr = p;
                return 0;
            }

    *ppStr += base_strlen(*ppStr);
    return ERROR_CHAR_NOT_FOUND;
}

DOS64_KERNEL_API int FSH_FINDDUPHVPB(unsigned short hVPB, unsigned short *phVPB)
{
    for(unsigned short h = 1; h <= IFS_VPBS; h++)
        if(h != hVPB && ifs_same_volume(h, hVPB))
        {
            *phVPB = h;
            return 0;
        }

    return ERROR_NO_MORE_FILES;
}

DOS64_KERNEL_API int FSH_GETVOLPARM(unsigned short hVPB, struct vpfsi **ppVPBfsi, struct vpfsd **ppVPBfsd)
{
    ifs_vpb *v = ifs_vpb_get(hVPB);

    if(!v) return ERROR_INVALID_PARAMETER;

    if(ppVPBfsi) *ppVPBfsi = &v->fsi;
    if(ppVPBfsd) *ppVPBfsd = &v->fsd_part;

    return 0;
}

DOS64_KERNEL_API void FSH_INTERR(char *pMsg, unsigned short cbMsg)
{
    char   message[256];
    size_t length = pMsg ? (cbMsg < sizeof(message) - 1 ? cbMsg : sizeof(message) - 1) : 0;

    if(length) base_memcpy(message, pMsg, length);

    message[length] = '\0';
    panic("file system driver: %s", message);
}

DOS64_KERNEL_API int FSH_ISCURDIRPREFIX(char *pName)
{ return pName && vfs_current_prefix(pName) ? ERROR_CURRENT_DIRECTORY : 0; }

DOS64_KERNEL_API int FSH_NAMEFROMSFN(unsigned long sfn, char *pName, unsigned short *pcbName)
{
    const open_file *f = sft_entry(sfn);

    if(!f || !f->is_file || !pName || !pcbName) return ERROR_INVALID_HANDLE;

    size_t length = base_strlen(f->name);

    if(length >= *pcbName) return ERROR_BUFFER_OVERFLOW;

    base_strlcpy(pName, f->name, *pcbName);
    *pcbName = (unsigned short)length;
    return 0;
}

DOS64_KERNEL_API int FSH_PROBEBUF(unsigned short operation, void *pData, unsigned long cbData)
{
    if(!cbData) return 0;

    return user_access(pData, cbData, operation == PB_OPWRITE) ? 0 : ERROR_INVALID_ADDRESS;
}

/** Copies @p bytes of @p value to @p pData, which holds @p cbData. */
static int give(void *pData, unsigned short cbData, const void *value, size_t bytes)
{
    if(cbData < bytes) return ERROR_BUFFER_OVERFLOW;

    base_memcpy(pData, value, bytes);
    return 0;
}

DOS64_KERNEL_API int FSH_QSYSINFO(unsigned short index, void *pData, unsigned short cbData)
{
    unsigned short  value;
    QSI_PROCID_INFO info;
    unsigned char   verify_on = 0;  // DOS64 reads nothing back that it wrote: VERIFY changes nothing.
    QSI_DBCS_INFO   dbcs;
    const nls_dbcs *pairs;

    switch(index)
    {
        case QSI_SECSIZE:
            value = 4096;
            return give(pData, cbData, &value, sizeof(value));
        case QSI_THREADNO:
            value = 1;
            return give(pData, cbData, &value, sizeof(value));
        case QSI_CODEPAGE:
            value = vfs_codepage()->number;
            return give(pData, cbData, &value, sizeof(value));
        case QSI_PROCID:
            info.PID = process_current() ? process_current()->id : 0;
            return give(pData, cbData, &info, sizeof(info));
        case QSI_VERIFY:
            return give(pData, cbData, &verify_on, sizeof(verify_on));
        case QSI_DBCS:
            // The pairs the kernel registered from DBCS.SYS, which it keeps once read (core/nls.c).
            if(cbData < sizeof(dbcs)) return ERROR_BUFFER_OVERFLOW;

            base_memcpy(&dbcs, pData, sizeof(dbcs.usCodePage));

            if(!dbcs.usCodePage) dbcs.usCodePage = vfs_codepage()->number;

            if(!(pairs = nls_dbcs_registered(dbcs.usCodePage))) return ERROR_NOT_SUPPORTED;

            dbcs = (QSI_DBCS_INFO){.usCodePage   = pairs->codepage,
                                   .bLeadFirst   = pairs->lead_first,
                                   .bLeadLast    = pairs->lead_last,
                                   .bTrailFirst  = pairs->trail_first,
                                   .bTrailLast   = pairs->trail_last,
                                   .pToUnicode   = pairs->to_unicode,
                                   .pFromUnicode = pairs->from_unicode,
                                   .cFromUnicode = pairs->from_count};

            return give(pData, cbData, &dbcs, sizeof(dbcs));
        default:
            return ERROR_INVALID_PARAMETER;
    }
}

DOS64_KERNEL_API int FSH_SETVOLUME(unsigned short hVPB, unsigned short fControl)
{
    (void)fControl;

    ifs_vpb       *v = ifs_vpb_get(hVPB);
    unsigned short now;

    if(!v) return ERROR_INVALID_PARAMETER;

    fs_status status = vfs_volume(v->fsi.vpi_drive, &now);

    if(status == FS_NOT_READY) return ERROR_NOT_READY;

    return status == FS_OK && (now == hVPB || ifs_same_volume(now, hVPB)) ? 0 : ERROR_VOLUME_CHANGED;
}

DOS64_KERNEL_API int FSH_STACKSPACE(unsigned long long *pStackSpace)
{
    uint64_t here = (uint64_t)__builtin_frame_address(0);
    uint64_t top  = *tss_rsp0;
    uint64_t used = top > here ? top - here : 0;

    *pStackSpace = used < boot_info->stack_size ? boot_info->stack_size - used : 0;
    return 0;
}

DOS64_KERNEL_API int FSH_UPPERCASE(char *szPathName, unsigned short cbPathBuf, char *pPathBuf)
{
    size_t out = 0;

    for(const char *p = szPathName; *p;)
    {
        uint32_t c;
        size_t   n = nls_utf8_decode(p, 4, &c);
        char     bytes[4];
        size_t   m;

        if(!n)
        {
            bytes[0] = *p;
            m = n = 1;
        }
        else
            m = nls_utf8_encode(nls_unicode_upper(c), bytes);

        if(out + m >= cbPathBuf) return ERROR_BUFFER_OVERFLOW;

        base_memcpy(pPathBuf + out, bytes, m);
        out += m;
        p += n;
    }

    if(out >= cbPathBuf) return ERROR_BUFFER_OVERFLOW;

    pPathBuf[out] = '\0';
    return 0;
}

DOS64_KERNEL_API int FSH_WILDMATCH(char *pPat, char *pStr)
{ return pPat && pStr && fs_wildcard_match(pPat, pStr) ? 0 : ERROR_NO_META_MATCH; }

DOS64_KERNEL_API void FSH_YIELD(void) { work_run_safe(); }
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos.h
 * @brief The DOS C library's <dos.h>, as Microsoft C, Watcom C and DJGPP have it, on DOS64's API (D221): the current
 * drive, DOS's version, the date and time, a drive's free space, files' attributes and times, and searches.
 *
 * Functions that return an unsigned return 0, or the DOS error code (DOS64_E_*) of what went wrong. Names are 8.3 in
 * a search, as DOS gave them; DOS64's own calls give long names.
 */

#ifndef DOS64_SDK_DOS_H
#define DOS64_SDK_DOS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Attributes of files and of searches.
#define _A_NORMAL 0x00
#define _A_RDONLY 0x01
#define _A_HIDDEN 0x02
#define _A_SYSTEM 0x04
#define _A_VOLID  0x08
#define _A_SUBDIR 0x10
#define _A_ARCH   0x20

    /** DOS's version, as programs see it: 7.10. */
    extern unsigned char _osmajor, _osminor;

    struct dosdate_t
    {
        unsigned char  day;        ///< 1 to 31.
        unsigned char  month;      ///< 1 to 12.
        unsigned short year;       ///< 1980 to 2099.
        unsigned char  dayofweek;  ///< 0 for Sunday.
    };

    struct dostime_t
    { unsigned char hour, minute, second, hsecond; };

    struct diskfree_t
    { unsigned total_clusters, avail_clusters, sectors_per_cluster, bytes_per_sector; };

    /** A search's match, as DOS's DTA holds it: reserved keeps the search going. */
    struct find_t
    {
        char           reserved[21];
        char           attrib;
        unsigned short wr_time;  ///< DOS's packed time.
        unsigned short wr_date;  ///< DOS's packed date.
        unsigned long  size;     ///< At most 4 GB - 1, as DOS's.
        char           name[13];
    };

    /** The current drive, 1 for A:. */
    void _dos_getdrive(unsigned *drive);
    /** Makes @p drive current, 1 for A:; @p total gets the number of drive letters. */
    void _dos_setdrive(unsigned drive, unsigned *total);

    void     _dos_getdate(struct dosdate_t *date);
    unsigned _dos_setdate(const struct dosdate_t *date);
    void     _dos_gettime(struct dostime_t *time);
    unsigned _dos_settime(const struct dostime_t *time);

    /** The free space of @p drive, 0 for the current one, 1 for A:. */
    unsigned _dos_getdiskfree(unsigned drive, struct diskfree_t *free);

    unsigned _dos_getfileattr(const char *path, unsigned *attributes);
    unsigned _dos_setfileattr(const char *path, unsigned attributes);
    /** The date and time an open file was last written, packed as DOS packs them. */
    unsigned _dos_getftime(int handle, unsigned *date, unsigned *time);
    unsigned _dos_setftime(int handle, unsigned date, unsigned time);

    /** The first file @p path matches with @p attributes; _dos_findnext() the next, which ends the search at its end.
     */
    unsigned _dos_findfirst(const char *path, unsigned attributes, struct find_t *found);
    unsigned _dos_findnext(struct find_t *found);
    /** Ends a search before its end, as Watcom C has it. */
    unsigned _dos_findclose(struct find_t *found);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SDK_DOS_H
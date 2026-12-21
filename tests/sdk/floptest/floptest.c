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
 * @file floptest.c
 * @brief FLOPTEST.EXE: a single floppy drive's letters, A: and B: (D268).
 *
 *     FLOPTEST [HOOK]
 *
 * Says which letter the drive is (DOS64_SYS_FLOPPY_LETTER; - before either is used), then reads HELLO.TXT through
 * B:, through A: and through B: again, each change of letter asking for the other diskette. With HOOK, a
 * DOS64_HOOK_FLOPPY hook asks for it instead, as a full-screen program would, saying "FLOPTEST: insert the diskette for
 * drive B: (it was A:)" and answering 1, so that the kernel's own line does not show. Then it makes the drive A: with
 * the call, which asks nothing, and says so.
 */

#include <stdio.h>
#include <string.h>

#include <dos64/dos64.h>

static uint64_t floppy_hook(void *context, uint64_t argument)
{
    (void)context;
    printf("FLOPTEST: insert the diskette for drive %c: (it was %c:)\n", (int)('A' + (argument & 0xFF)),
           (int)('A' + (argument >> 8 & 0xFF)));
    return 1;
}

static void read_through(char letter)
{
    char    path[] = "X:\\HELLO.TXT", data[32] = {0};
    int64_t handle;

    path[0] = letter;
    handle  = dos64_open(path, DOS64_OPEN_READ, 0);

    if(handle >= 0)
    {
        dos64_read(handle, data, sizeof(data) - 1);
        dos64_close(handle);
    }

    data[strcspn(data, "\r\n")] = 0;
    printf("FLOPTEST: %s: %s, now %c:\n", path, handle >= 0 ? data : "cannot open",
           (int)('A' + dos64_floppy_letter(0) - 1));
}

int main(int argc, char *argv[])
{
    if(argc > 1 && !dos64_stricmp(argv[1], "HOOK"))
        printf("FLOPTEST: hook %lld\n", (long long)dos64_hook(DOS64_HOOK_FLOPPY, (void *)floppy_hook, NULL));

    int64_t letter = dos64_floppy_letter(0);

    printf("FLOPTEST: the drive is %c:\n", letter > 0 ? (int)('A' + letter - 1) : '-');
    read_through('B');
    read_through('A');
    read_through('B');
    printf("FLOPTEST: set A: %lld, now %c:\n", (long long)dos64_floppy_letter(1),
           (int)('A' + dos64_floppy_letter(0) - 1));
    return 0;
}
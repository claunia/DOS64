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
 * @file dos64.c
 * @brief DOS64's layer of Regina: what it takes from POSIX, on DOS64's API (D220). Files and handles are DOS64's,
 * commands run through COMMAND.COM, Ctrl-C is SIGINT, and external queues reach rxstack over DOS64's sockets.
 */

#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <dos64/stdio.h>
#include <dos64/stdlib.h>

#include "dos64rexx.h"

/** -1 with errno set from a DOS64 call's negated result, or the result itself. */
static int64_t check(int64_t result)
{
    if(result >= 0) return result;

    switch(-result)
    {
        case DOS64_E_FILE_NOT_FOUND:
        case DOS64_E_PATH_NOT_FOUND:
        case DOS64_E_NO_MORE_FILES:
        case DOS64_E_INVALID_DRIVE:
            errno = ENOENT;
            break;
        case DOS64_E_ACCESS_DENIED:
        case DOS64_E_WRITE_PROTECT:
        case DOS64_E_SHARING_VIOLATION:
        case DOS64_E_LOCK_VIOLATION:
            errno = EACCES;
            break;
        case DOS64_E_INVALID_HANDLE:
            errno = EBADF;
            break;
        case DOS64_E_TOO_MANY_OPEN:
            errno = EMFILE;
            break;
        case DOS64_E_NO_MEMORY:
            errno = ENOMEM;
            break;
        case DOS64_E_DISK_FULL:
            errno = ENOSPC;
            break;
        case DOS64_E_CURRENT_DIRECTORY:
            errno = EBUSY;
            break;
        default:
            errno = EIO;
            break;
    }

    return -1;
}

// ----- Files

int open(const char *path, int flags, ...)
{
    // The flags are DOS64's, which O_* name; a new file is read-only when its mode has no write bit.
    unsigned attributes = 0;

    if(flags & O_CREAT)
    {
        va_list arguments;

        va_start(arguments, flags);
        attributes = (va_arg(arguments, unsigned) & S_IWUSR) ? 0 : DOS64_ATTR_READ_ONLY;
        va_end(arguments);
    }

    return (int)check(dos64_open(path, (unsigned)flags, attributes));
}

int close(int handle) { return (int)check(dos64_close(handle)) < 0 ? -1 : 0; }

ssize_t read(int handle, void *buffer, size_t bytes) { return check(dos64_read(handle, buffer, bytes)); }

ssize_t write(int handle, const void *buffer, size_t bytes) { return check(dos64_write(handle, buffer, bytes)); }

off_t lseek(int handle, off_t offset, int whence) { return check(dos64_seek(handle, offset, whence)); }

int dup(int handle) { return (int)check(dos64_duplicate(handle)); }

int dup2(int handle, int target) { return check(dos64_redirect(handle, target)) < 0 ? -1 : target; }

int ftruncate(int handle, off_t size)
{
    int64_t was = dos64_seek(handle, 0, DOS64_SEEK_CURRENT);

    if(check(was) < 0 || check(dos64_seek(handle, size, DOS64_SEEK_SET)) < 0) return -1;

    int64_t result = dos64_truncate(handle);

    dos64_seek(handle, was < size ? was : size, DOS64_SEEK_SET);
    return check(result) < 0 ? -1 : 0;
}

int unlink(const char *path) { return check(dos64_delete(path)) < 0 ? -1 : 0; }

int rmdir(const char *path) { return check(dos64_rmdir(path)) < 0 ? -1 : 0; }

int mkdir(const char *path, mode_t mode)
{
    (void)mode;
    return check(dos64_mkdir(path)) < 0 ? -1 : 0;
}

int access(const char *path, int mode)
{
    int64_t attributes = check(dos64_get_attributes(path));

    if(attributes < 0) return -1;

    if((mode & W_OK) && (attributes & DOS64_ATTR_READ_ONLY))
    {
        errno = EACCES;
        return -1;
    }

    return 0;
}

int isatty(int handle) { return dos64_is_console(handle); }

char *getcwd(char *buffer, size_t size) { return check(dos64_getcwd(0, buffer, size)) < 0 ? NULL : buffer; }

/** The full name of a file, which need not exist, as the DOS C libraries give it: DOS64's TRUENAME. */
char *_fullpath(char *buffer, const char *path, size_t size)
{ return check(dos64_truename(path, buffer, size)) < 0 ? NULL : buffer; }

void dos64_rexx_parent_setenv(const char *name, const char *value) { dos64_parent_setenv(name, value); }

int chdir(const char *path) { return check(dos64_chdir(path)) < 0 ? -1 : 0; }

/** The program's number: the address of its PIB, which differs between the programs that run at once. */
pid_t getpid(void) { return (pid_t)(((uintptr_t)dos64_get_pib() >> 12) & 0x7FFFFFFF); }

unsigned sleep(unsigned seconds)
{
    dos64_sleep((uint64_t)seconds * 1000);
    return 0;
}

int usleep(unsigned microseconds)
{
    dos64_sleep((microseconds + 999) / 1000);
    return 0;
}

int setmode(int handle, int mode)
{
    // DOS64's handles have no text mode: every mode is binary, as the C library's streams translate nothing.
    (void)handle;
    return mode;
}

int fileno(FILE *stream) { return dos64_fileno(stream); }

FILE *fdopen(int handle, const char *mode) { return dos64_fdopen(handle, mode); }

// ----- Status

/** The time_t of a DOS64 local time. */
static time_t time_of(const dos64_time *t)
{
    struct tm tm = {0};

    if(!t->year) return 0;

    tm.tm_year  = t->year - 1900;
    tm.tm_mon   = t->month - 1;
    tm.tm_mday  = t->day;
    tm.tm_hour  = t->hour;
    tm.tm_min   = t->minute;
    tm.tm_sec   = t->second;
    tm.tm_isdst = -1;
    return mktime(&tm);
}

static void status_of(const dos64_file_info *info, struct stat *status)
{
    memset(status, 0, sizeof(*status));
    status->st_nlink = 1;
    status->st_dev   = info->drive;
    status->st_size  = (off_t)info->size;
    status->st_mtime = time_of(&info->modified);
    status->st_atime = info->accessed.year ? time_of(&info->accessed) : status->st_mtime;
    status->st_ctime = info->created.year ? time_of(&info->created) : status->st_mtime;
    status->st_mode  = (info->attributes & DOS64_ATTR_DIRECTORY) ? S_IFDIR | S_IRUSR | S_IXUSR : S_IFREG | S_IRUSR;

    if(!(info->attributes & DOS64_ATTR_READ_ONLY)) status->st_mode |= S_IWUSR;
}

int stat(const char *path, struct stat *status)
{
    dos64_file_info info;

    if(check(dos64_get_info(path, &info)) < 0) return -1;

    status_of(&info, status);
    return 0;
}

int fstat(int handle, struct stat *status)
{
    dos64_file_info info;

    // The console and other devices are characters, as on POSIX.
    if(dos64_is_console(handle))
    {
        memset(status, 0, sizeof(*status));
        status->st_mode = S_IFCHR | S_IRUSR | S_IWUSR;
        return 0;
    }

    if(check(dos64_handle_info(handle, &info)) < 0) return -1;

    status_of(&info, status);
    return 0;
}

int chmod(const char *path, mode_t mode)
{
    int64_t attributes = check(dos64_get_attributes(path));

    if(attributes < 0) return -1;

    attributes = (mode & S_IWUSR) ? attributes & ~DOS64_ATTR_READ_ONLY : attributes | DOS64_ATTR_READ_ONLY;
    return check(dos64_set_attributes(path, (unsigned)(attributes & ~DOS64_ATTR_DIRECTORY))) < 0 ? -1 : 0;
}

// ----- The environment and commands

int setenv(const char *name, const char *value, int overwrite)
{
    if(!overwrite && getenv(name)) return 0;

    // DOS has no empty variable: an empty value takes the variable away.
    return dos64_setenv(name, value && *value ? value : NULL);
}

int unsetenv(const char *name) { return dos64_setenv(name, NULL); }

int putenv(char *setting)
{
    char  *equals = strchr(setting, '=');
    char   name[256];
    size_t length = equals ? (size_t)(equals - setting) : strlen(setting);

    if(length >= sizeof(name))
    {
        errno = EINVAL;
        return -1;
    }

    memcpy(name, setting, length);
    name[length] = '\0';
    return setenv(name, equals ? equals + 1 : NULL, 1);
}

int system(const char *command)
{
    const char *shell = getenv("COMSPEC");

    // Only whether there is a shell, as C asks.
    if(!command) return 1;

    if(!shell) shell = "C:\\COMMAND.COM";

    size_t length = strlen(command) + 4;
    char  *line   = malloc(length);

    if(!line)
    {
        errno = ENOMEM;
        return -1;
    }

    snprintf(line, length, "/C %s", command);
    fflush(stdout);
    fflush(stderr);

    int64_t result = dos64_exec(shell, line, NULL, 0);

    free(line);

    if(check(result) < 0) return -1;

    return (int)(result & 0xFF);
}

// ----- Signals: SIGINT is Ctrl-C, which goes on once the program's handler has seen it

static sighandler_t interrupt = SIG_DFL;

static int ctrl_c(void)
{
    if(interrupt != SIG_IGN && interrupt != SIG_DFL) interrupt(SIGINT);

    return 1;
}

sighandler_t signal(int number, sighandler_t handler)
{
    if(number != SIGINT) return SIG_DFL;

    sighandler_t was = interrupt;

    interrupt = handler;
    dos64_set_handler(DOS64_HANDLER_CTRL_C, handler == SIG_DFL ? NULL : (void *)ctrl_c);
    return was;
}

// ----- Sockets, for external queues: DOS64's addresses and ports are in host order, POSIX's in network order

uint16_t htons(uint16_t value) { return (uint16_t)(value << 8 | value >> 8); }

uint16_t ntohs(uint16_t value) { return htons(value); }

uint32_t htonl(uint32_t value) { return __builtin_bswap32(value); }

uint32_t ntohl(uint32_t value) { return __builtin_bswap32(value); }

int socket(int domain, int type, int protocol)
{
    (void)protocol;

    if(domain != AF_INET || type != SOCK_STREAM)
    {
        errno = EINVAL;
        return -1;
    }

    return (int)check(dos64_socket(DOS64_SOCKET_STREAM));
}

int connect(int socket, const struct sockaddr *address, socklen_t length)
{
    const struct sockaddr_in *in = (const struct sockaddr_in *)address;

    if(length < sizeof(*in) || in->sin_family != AF_INET)
    {
        errno = EINVAL;
        return -1;
    }

    return check(dos64_connect(socket, ntohl(in->sin_addr.s_addr), ntohs(in->sin_port))) < 0 ? -1 : 0;
}

ssize_t send(int socket, const void *buffer, size_t length, int flags)
{
    (void)flags;
    return check(dos64_send(socket, buffer, length));
}

ssize_t recv(int socket, void *buffer, size_t length, int flags)
{
    (void)flags;
    return check(dos64_receive(socket, buffer, length));
}

int closesocket(int socket) { return check(dos64_close_socket(socket)) < 0 ? -1 : 0; }

in_addr_t inet_addr(const char *text)
{
    unsigned parts[4];
    char     end;

    if(sscanf(text, "%u.%u.%u.%u%c", &parts[0], &parts[1], &parts[2], &parts[3], &end) != 4 || parts[0] > 255 ||
       parts[1] > 255 || parts[2] > 255 || parts[3] > 255)
        return INADDR_NONE;

    return htonl(parts[0] << 24 | parts[1] << 16 | parts[2] << 8 | parts[3]);
}

char *inet_ntoa(struct in_addr address)
{
    static char text[16];
    uint32_t    a = ntohl(address.s_addr);

    snprintf(text, sizeof(text), "%u.%u.%u.%u", a >> 24, a >> 16 & 255, a >> 8 & 255, a & 255);
    return text;
}

struct hostent *gethostbyname(const char *name)
{
    static struct in_addr address;
    static char          *addresses[2];
    static char           host[256];
    static struct hostent entry;
    uint32_t              found;

    if(dos64_net_resolve(name, &found, 1) != 1) return NULL;

    address.s_addr = htonl(found);
    addresses[0]   = (char *)&address;
    addresses[1]   = NULL;
    snprintf(host, sizeof(host), "%s", name);
    entry = (struct hostent){host, NULL, AF_INET, (int)sizeof(address), addresses};
    return &entry;
}
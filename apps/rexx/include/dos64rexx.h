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
 * @file dos64rexx.h
 * @brief What Regina takes from POSIX, on DOS64's API, which DOS64's layer, dos64.c, gives it (D220).
 */

#ifndef DOS64_REXX_LAYER_H
#define DOS64_REXX_LAYER_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include <llvm-libc-types/uid_t.h>

typedef uid_t gid_t;

typedef int64_t  off_t;
typedef int64_t  ssize_t;
typedef int      pid_t;
typedef unsigned mode_t;
typedef uint32_t in_addr_t;
typedef uint16_t in_port_t;
typedef unsigned socklen_t;

// Files, by DOS64's handles.
#define O_RDONLY    0x0000
#define O_WRONLY    0x0001
#define O_RDWR      0x0002
#define O_ACCMODE   0x0003
#define O_CREAT     0x0100
#define O_TRUNC     0x0200
#define O_EXCL      0x0400
#define O_APPEND    0x0800
#define O_BINARY    0
#define O_TEXT      0
#define O_NOINHERIT 0

int     open(const char *path, int flags, ...);
int     close(int handle);
ssize_t read(int handle, void *buffer, size_t bytes);
ssize_t write(int handle, const void *buffer, size_t bytes);
off_t   lseek(int handle, off_t offset, int whence);
int     dup(int handle);
int     dup2(int handle, int target);
int     ftruncate(int handle, off_t size);
int     unlink(const char *path);
int     rmdir(const char *path);
int     mkdir(const char *path, mode_t mode);
int     access(const char *path, int mode);
int     isatty(int handle);
char   *getcwd(char *buffer, size_t size);
char   *_fullpath(char *buffer, const char *path, size_t size);

/** Sets a variable in the shell's environment too, which VALUE()'s DOSENVIRONMENT does, as on PC-DOS 7 (D224). */
void     dos64_rexx_parent_setenv(const char *name, const char *value);
int      chdir(const char *path);
pid_t    getpid(void);
unsigned sleep(unsigned seconds);
int      usleep(unsigned microseconds);
int      setmode(int handle, int mode);
int      fileno(FILE *stream);
FILE    *fdopen(int handle, const char *mode);
int      putenv(char *setting);
int      setenv(const char *name, const char *value, int overwrite);
int      unsetenv(const char *name);
int      system(const char *command);

#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4

#define STDIN_FILENO  0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2

// File status.
struct stat
{
    unsigned st_dev, st_ino, st_nlink;
    mode_t   st_mode;
    uid_t    st_uid;
    gid_t    st_gid;
    off_t    st_size;
    time_t   st_atime, st_mtime, st_ctime;
};

#define S_IFMT     0170000
#define S_IFDIR    0040000
#define S_IFCHR    0020000
#define S_IFREG    0100000
#define S_IREAD    0400
#define S_IWRITE   0200
#define S_IEXEC    0100
#define S_IRUSR    S_IREAD
#define S_IWUSR    S_IWRITE
#define S_IXUSR    S_IEXEC
#define S_IRWXU    (S_IRUSR | S_IWUSR | S_IXUSR)
#define S_IRGRP    0040
#define S_IWGRP    0020
#define S_IXGRP    0010
#define S_IROTH    0004
#define S_IWOTH    0002
#define S_IXOTH    0001
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#define S_ISCHR(m) (((m) & S_IFMT) == S_IFCHR)

int stat(const char *path, struct stat *status);
int fstat(int handle, struct stat *status);
int chmod(const char *path, mode_t mode);

// Signals: SIGINT is Ctrl-C.
typedef void (*sighandler_t)(int);
sighandler_t signal(int number, sighandler_t handler);

// Sockets, by DOS64's: IPv4 and TCP, for external queues.
#define AF_INET     2
#define PF_INET     AF_INET
#define SOCK_STREAM 1
#define INADDR_NONE ((in_addr_t)0xFFFFFFFF)

struct in_addr
{ in_addr_t s_addr; };

struct sockaddr
{
    uint16_t sa_family;
    char     sa_data[14];
};

struct sockaddr_in
{
    uint16_t       sin_family;
    in_port_t      sin_port;
    struct in_addr sin_addr;
    char           sin_zero[8];
};

struct hostent
{
    char  *h_name;
    char **h_aliases;
    int    h_addrtype;
    int    h_length;
    char **h_addr_list;
};

#define h_addr h_addr_list[0]

int             socket(int domain, int type, int protocol);
int             connect(int socket, const struct sockaddr *address, socklen_t length);
ssize_t         send(int socket, const void *buffer, size_t length, int flags);
ssize_t         recv(int socket, void *buffer, size_t length, int flags);
int             closesocket(int socket);
in_addr_t       inet_addr(const char *text);
char           *inet_ntoa(struct in_addr address);
struct hostent *gethostbyname(const char *name);
uint16_t        htons(uint16_t value);
uint16_t        ntohs(uint16_t value);
uint32_t        htonl(uint32_t value);
uint32_t        ntohl(uint32_t value);

#endif
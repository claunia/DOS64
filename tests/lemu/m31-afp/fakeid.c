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
 * @file fakeid.c
 * @brief Pretend user and group changes for Netatalk run without root, preloaded into afpd and afppasswd.
 *
 * afpd starts as root, refuses root's logons, and becomes the user who logged on. In m31-afp's user namespace only
 * one user exists, the host's, so these calls only remember the ids asked for and report them back: afpd believes
 * it is root, then the user, while every file is still opened as the host's user. The host's builds only: never part
 * of DOS64.
 */

#define _GNU_SOURCE
#include <grp.h>
#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>

static uid_t ruid, euid, suid;
static gid_t rgid, egid, sgid;

uid_t getuid(void) { return ruid; }

uid_t geteuid(void) { return euid; }

gid_t getgid(void) { return rgid; }

gid_t getegid(void) { return egid; }

int getresuid(uid_t *r, uid_t *e, uid_t *s)
{
    *r = ruid;
    *e = euid;
    *s = suid;
    return 0;
}

int getresgid(gid_t *r, gid_t *e, gid_t *s)
{
    *r = rgid;
    *e = egid;
    *s = sgid;
    return 0;
}

int setuid(uid_t u)
{
    ruid = euid = suid = u;
    return 0;
}

int seteuid(uid_t u)
{
    euid = u;
    return 0;
}

int setreuid(uid_t r, uid_t e)
{
    if(r != (uid_t)-1) ruid = r;
    if(e != (uid_t)-1) euid = e;
    return 0;
}

int setresuid(uid_t r, uid_t e, uid_t s)
{
    if(r != (uid_t)-1) ruid = r;
    if(e != (uid_t)-1) euid = e;
    if(s != (uid_t)-1) suid = s;
    return 0;
}

int setgid(gid_t g)
{
    rgid = egid = sgid = g;
    return 0;
}

int setegid(gid_t g)
{
    egid = g;
    return 0;
}

int setregid(gid_t r, gid_t e)
{
    if(r != (gid_t)-1) rgid = r;
    if(e != (gid_t)-1) egid = e;
    return 0;
}

int setresgid(gid_t r, gid_t e, gid_t s)
{
    if(r != (gid_t)-1) rgid = r;
    if(e != (gid_t)-1) egid = e;
    if(s != (gid_t)-1) sgid = s;
    return 0;
}

int setgroups(size_t n, const gid_t *list)
{
    (void)n;
    (void)list;
    return 0;
}

int initgroups(const char *user, gid_t group)
{
    (void)user;
    (void)group;
    return 0;
}

// Files keep the host user's owner: a user namespace of one user cannot give them to another.
int chown(const char *path, uid_t owner, gid_t group)
{
    (void)path;
    (void)owner;
    (void)group;
    return 0;
}

int lchown(const char *path, uid_t owner, gid_t group)
{
    (void)path;
    (void)owner;
    (void)group;
    return 0;
}

int fchown(int fd, uid_t owner, gid_t group)
{
    (void)fd;
    (void)owner;
    (void)group;
    return 0;
}

int fchownat(int dirfd, const char *path, uid_t owner, gid_t group, int flags)
{
    (void)dirfd;
    (void)path;
    (void)owner;
    (void)group;
    (void)flags;
    return 0;
}
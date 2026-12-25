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
 * @file transfer.c
 * @brief FILELINK's requests: sending and taking files, listing them, and the slave that answers the master (D245).
 *
 * The sender of files sends its directory and pattern, then each file: its entry, which the receiver answers with 1
 * to take it or 0 to skip it, its data, a part at a time, and its end; the receiver answers each frame. The master
 * asks its user what the slave asks, and shows what the slave reports.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/listing.h>

#include "filelink.h"
#include "port.h"
#include "rules.h"

#define PASSWORD_TRIES  3
#define PAGE_LINES      24  ///< Lines of a directory DIRECTORY /P shows before it waits.
#define WIRE_PATH       0x44
#define KEPT_ATTRIBUTES (DOS64_ATTR_READ_ONLY | DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_ARCHIVE)

/** A file specification taken apart: its directory, on the disk and as DR DOS names it, and its last name. */
typedef struct
{
    char directory[FL_PATH_BYTES];  ///< The directory, in full.
    char wire[WIRE_PATH];           ///< The same in 8.3 names and lower case, "c:\dir".
    char name[FL_PATH_BYTES];       ///< The last name or pattern; empty for a directory.
    char password[16];              ///< What came after a ; in the last name.
    int  drive;                     ///< 0 for A:.
} place;

static uint8_t buffer[FL_DATA_MAX];

static void lower(char *text)
{
    for(; *text; text++) *text = (char)tolower((unsigned char)*text);
}

/** @p directory and @p name with a \ between them. */
static void join(char *out, size_t size, const char *directory, const char *name)
{
    size_t length = strlen(directory);
    bool   apart  = length && directory[length - 1] != '\\' && directory[length - 1] != ':' && *name;

    snprintf(out, size, "%s%s%s", directory, apart ? "\\" : "", name);
}

/** Closes and deletes what an abandoned request was writing. */
static void abandon(fl_session *s)
{
    if(s->file >= 0) dos64_close(s->file);

    s->file = -1;

    if(s->partial[0])
    {
        dos64_set_attributes(s->partial, 0);
        dos64_delete(s->partial);
        s->partial[0] = '\0';
    }
}

_Noreturn void fl_exit(fl_session *s, int code)
{
    abandon(s);
    fl_hang_up(&s->link);
    fl_port_close();
    exit(code);
}

/** The link failed: Ctrl-C ends FILELINK, three SYNs end the slave's request, and a master without a slave ends. */
static _Noreturn void link_failed(fl_session *s, fl_status status)
{
    abandon(s);

    if(status == FL_RESYNC) longjmp(s->loop, 1);

    if(status == FL_LOST) fl_show(s, FL_ERROR_FATAL, FL_FATAL_LINK, 0, "");

    fl_exit(s, 1);
}

void fl_put(fl_session *s, uint8_t command, const void *data, uint16_t length)
{
    fl_status status = fl_send(&s->link, command, data, length);

    if(status != FL_OK) link_failed(s, status);
}

void fl_reply(fl_session *s, uint16_t value)
{
    uint8_t bytes[2] = {(uint8_t)value, (uint8_t)(value >> 8)};

    fl_put(s, FL_REPLY, bytes, sizeof(bytes));
}

/** DOS's words for an error code. */
static const char *error_text(int error)
{
    switch(error)
    {
        case DOS64_E_FILE_NOT_FOUND:
            return "file not found";
        case DOS64_E_PATH_NOT_FOUND:
            return "path not found";
        case DOS64_E_TOO_MANY_OPEN:
            return "too many open files";
        case DOS64_E_ACCESS_DENIED:
            return "access denied";
        case DOS64_E_SHARING_VIOLATION:
            return "file already open";
        case DOS64_E_LOCK_VIOLATION:
            return "locking violation";
        case DOS64_E_NOT_READY:
            return "drive not ready";
        case DOS64_E_INVALID_DRIVE:
            return "invalid drive";
        case DOS64_E_INVALID_PASSWORD:
            return "invalid password";
        case DOS64_E_DISK_FULL:
            return "disk full";
        case DOS64_E_WRITE_PROTECT:
            return "disk write protected";
        default:
            return NULL;
    }
}

bool fl_show(const fl_session *s, unsigned kind, unsigned message, int error, const char *name)
{
    (void)s;

    if(kind == FL_ERROR_FATAL)
    {
        switch(message)
        {
            case FL_FATAL_MEMORY:
                puts("Not enough memory");
                break;
            case FL_FATAL_DEVICE:
                puts("Cannot transfer to or from a device");
                break;
            case FL_FATAL_PASSWORD:
                puts("Invalid password");
                break;
            case FL_FATAL_LINK:
                puts("Unable to maintain the link with the slave");
                break;
            default:
                printf("Error %u on the slave\n", message);
                break;
        }

        return true;
    }

    const char *text = error_text(error < 0 ? -error : error);
    char        why[48];

    if(text)
        snprintf(why, sizeof(why), "%s", text);
    else
        snprintf(why, sizeof(why), "error %d", error < 0 ? -error : error);

    switch(message)
    {
        case FL_MESSAGE_PATH:
            printf("Invalid path or path not found \"%s\"\n", name);
            break;
        case FL_MESSAGE_NAME:
            printf("Invalid file name \"%s\"\n", name);
            break;
        case FL_MESSAGE_NOT_FOUND:
            printf("\"%s\" ...file not found\n", name);
            break;
        case FL_MESSAGE_MKDIR:
            printf("Unable to create directory \"%s\" ...%s\n", name, why);
            break;
        case FL_MESSAGE_DRIVE:
            printf("Drive %c: not ready\n", name[0] ? toupper((unsigned char)name[0]) : '?');
            break;
        case FL_MESSAGE_SHORT:
            printf("%s ...unable to read all of the file\n", name);
            break;
        case FL_MESSAGE_DISK_FULL:
            printf("%s ...unable to write to disk\n", name);
            break;
        case FL_MESSAGE_NOT_ARCHIVED:
            printf("%s ...not yet archived, transfer skipped\n", name);
            break;
        case FL_MESSAGE_EXISTS:
            printf("%s ...exists on slave, not overwritten\n", name);
            break;
        case FL_MESSAGE_NEWER:
            printf("%s ...later version at the destination, not overwritten\n", name);
            break;
        default:
            printf("%s ...%s\n", name, why);
            break;
    }

    return message != FL_MESSAGE_SYSTEM_NOTE && message != FL_MESSAGE_NOT_ARCHIVED && message != FL_MESSAGE_EXISTS &&
           message != FL_MESSAGE_NEWER;
}

void fl_problem(fl_session *s, unsigned message, int64_t error, const char *name)
{
    // A local path as listings show it, names the code page does not spell by their aliases, here or on the master.
    char listed[FL_PATH_BYTES];

    name = shell_list_path(name, listed, sizeof(listed));

    if(!s->slave)
    {
        if(fl_show(s, FL_ERROR_FILE, message, (int)error, name)) fl_exit(s, 1);

        return;
    }

    fl_error report = {FL_ERROR_FILE, (int16_t)-error, (uint16_t)message, ""};
    uint8_t  bytes[FL_ERROR_SIZE];

    snprintf(report.name, sizeof(report.name), "%s", name);
    fl_put_error(&report, bytes);

    bool fatal = message != FL_MESSAGE_SYSTEM_NOTE && message != FL_MESSAGE_NOT_ARCHIVED &&
                 message != FL_MESSAGE_EXISTS && message != FL_MESSAGE_NEWER;

    if(fatal) abandon(s);

    fl_put(s, FL_ERROR, bytes, sizeof(bytes));

    if(fatal) longjmp(s->loop, 1);
}

_Noreturn void fl_fatal(fl_session *s, unsigned code)
{
    abandon(s);

    if(!s->slave)
    {
        fl_show(s, FL_ERROR_FATAL, code, 0, "");
        fl_exit(s, 1);
    }

    fl_error report = {FL_ERROR_FATAL, (int16_t)code, 0, ""};
    uint8_t  bytes[FL_ERROR_SIZE];

    fl_put_error(&report, bytes);
    fl_put(s, FL_ERROR, bytes, sizeof(bytes));
    longjmp(s->loop, 1);
}

bool fl_ask(const char *question, char yes, char no)
{
    fputs(question, stdout);
    fflush(stdout);

    for(;;)
    {
        int key = toupper((int)(dos64_console_read(0) & 0xFF));

        if(key == 3)
        {
            fl_port_break();
            putchar('\n');
            return false;
        }

        if(key == yes || key == no)
        {
            printf("%c\n", key);
            return key == yes;
        }
    }
}

void fl_read_password(const char *prompt, char *out, size_t size)
{
    size_t length = 1;

    fputs(prompt, stdout);
    fflush(stdout);
    out[0] = ';';

    for(;;)
    {
        int key = (int)(dos64_console_read(0) & 0xFF);

        if(key == '\r' || key == '\n') break;

        if(key == 3)
        {
            fl_port_break();
            break;
        }

        if(key == 8)
        {
            if(length > 1)
            {
                length--;
                fputs("\b \b", stdout);
            }
        }
        else if(key > ' ' && key != ';' && length < size - 1 && length <= 8)
        {
            out[length++] = (char)key;
            putchar('*');
        }

        fflush(stdout);
    }

    out[length] = '\0';
    putchar('\n');
}

/** The master answers a password the slave asks for; the slave asks the master. ";PASSWORD" in @p out. */
static void get_password(fl_session *s, bool directory, const char *name, char *out, size_t size)
{
    if(!s->slave)
    {
        char prompt[FL_PATH_BYTES + 32];

        snprintf(prompt, sizeof(prompt), "%s ...%s password ? ", name, directory ? "path" : "file");
        fl_read_password(prompt, out, size);
        return;
    }

    fl_put(s, directory ? FL_PATH_PASSWORD : FL_FILE_PASSWORD, name, (uint16_t)(strlen(name) + 1));
    fl_expect(s, FL_WANT(FL_PASSWORD));
    fl_get_string(s->link.data, s->link.length, 0, s->link.length, out, size);
}

uint8_t fl_expect(fl_session *s, uint32_t wanted)
{
    for(;;)
    {
        fl_status status = fl_receive(&s->link);

        if(status != FL_OK) link_failed(s, status);

        uint8_t command = s->link.command;

        if(wanted & FL_WANT(command)) return command;

        if(s->slave) fl_fatal(s, FL_FATAL_LINK);

        if(command == FL_FILE_PASSWORD || command == FL_PATH_PASSWORD)
        {
            char name[FL_PATH_BYTES], password[16];

            fl_get_string(s->link.data, s->link.length, 0, s->link.length, name, sizeof(name));

            if(command == FL_PATH_PASSWORD) putchar('\n');

            get_password(s, command == FL_PATH_PASSWORD, name, password, sizeof(password));
            fl_put(s, FL_PASSWORD, password, (uint16_t)(strlen(password) + 1));
        }
        else if(command == FL_ERROR)
        {
            fl_error error;

            fl_get_error(s->link.data, s->link.length, &error);

            if(fl_show(s, error.kind, error.kind == FL_ERROR_FATAL ? (unsigned)error.code : error.message, error.code,
                       error.name))
                fl_exit(s, 1);
        }
        else if(command == FL_QUESTION)
        {
            fl_path question;
            char    text[FL_PATH_BYTES + 96], path[FL_PATH_BYTES];

            fl_get_path(s->link.data, s->link.length, &question);

            if(question.number == FL_ASK_KIND)
            {
                snprintf(text, sizeof(text), "Is \"%s\" a File (F) or Directory (D) on the destination ? (F/D) ",
                         question.name);
                fl_reply(s, fl_ask(text, 'D', 'F') ? 1 : 0);
            }
            else
            {
                join(path, sizeof(path), question.path, question.name);
                snprintf(text, sizeof(text), "%s (Y/N)? ", path);
                fl_reply(s, fl_ask(text, 'Y', 'N') ? 0 : 1);
            }
        }
        else
        {
            abandon(s);
            fl_show(s, FL_ERROR_FATAL, FL_FATAL_LINK, 0, "");
            fl_exit(s, 1);
        }
    }
}

uint16_t fl_wait_reply(fl_session *s)
{
    fl_expect(s, FL_WANT(FL_REPLY));
    return (uint16_t)fl_get_number(s->link.data, s->link.length, 0, 2);
}

/** Whether @p path is a directory. */
static bool is_directory(const char *path)
{
    int64_t attributes = dos64_get_attributes(path);

    return attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY);
}

/** Takes @p spec apart. False when its directory cannot be found or named on the cable. */
static bool locate(const char *spec, place *p)
{
    char  copy[FL_PATH_BYTES], directory[FL_PATH_BYTES];
    char *last, *semicolon;

    snprintf(copy, sizeof(copy), "%s", spec);
    p->password[0] = '\0';

    last = strrchr(copy, '\\');
    last = last ? last + 1 : copy[0] && copy[1] == ':' ? copy + 2 : copy;

    // A password after the last name goes with each file opened, as FILE;PASSWORD.
    if((semicolon = strchr(last, ';')) != NULL)
    {
        snprintf(p->password, sizeof(p->password), "%s", semicolon + 1);
        *semicolon = '\0';
    }

    if(!*last || !strcmp(last, ".") || !strcmp(last, "..") || (!fl_wild(last) && is_directory(copy)))
    {
        snprintf(directory, sizeof(directory), "%s", copy[0] ? copy : ".");

        if(directory[1] == ':' && !directory[2]) snprintf(directory + 2, sizeof(directory) - 2, ".");

        p->name[0] = '\0';
    }
    else
    {
        snprintf(p->name, sizeof(p->name), "%s", last);
        *last = '\0';

        if(!copy[0])
            snprintf(directory, sizeof(directory), ".");
        else if(copy[1] == ':' && !copy[2])
            snprintf(directory, sizeof(directory), "%s.", copy);
        else
            snprintf(directory, sizeof(directory), "%s", copy);
    }

    if(dos64_truename(directory, p->directory, sizeof(p->directory)) < 0) return false;

    char wire[FL_PATH_BYTES];

    if(dos64_short_name(p->directory, wire, sizeof(wire)) < 0 || !wire[0])
        snprintf(wire, sizeof(wire), "%s", p->directory);

    // DR DOS names a directory without a \ at its end, but the root's.
    size_t length = strlen(wire);

    if(length > 3 && wire[length - 1] == '\\') wire[length - 1] = '\0';

    if(strlen(wire) >= sizeof(p->wire)) return false;

    snprintf(p->wire, sizeof(p->wire), "%s", wire);
    lower(p->wire);
    p->drive = toupper((unsigned char)p->directory[0]) - 'A';
    return true;
}

/** A file's 8.3 name, which DR DOS's FILELINK takes; false when it has none. */
static bool short_name(const dos64_find_data *data, char *out, size_t size)
{
    const char *name   = data->short_name[0] ? data->short_name : data->name;
    const char *dot    = strchr(name, '.');
    size_t      length = strlen(name);

    if(strcmp(name, ".") && strcmp(name, ".."))
    {
        size_t base = dot ? (size_t)(dot - name) : length;

        if(!base || base > 8 || (dot && (strchr(dot + 1, '.') || length - base - 1 > 3)) || length > 12) return false;
    }

    snprintf(out, size, "%s", name);

    for(char *c = out; *c; c++) *c = (char)toupper((unsigned char)*c);

    return true;
}

static uint16_t pack_date(const dos64_time *t) { return fl_pack_date(t->year, t->month, t->day); }

static uint16_t pack_time(const dos64_time *t) { return fl_pack_time(t->hour, t->minute, t->second); }

static void unpack(uint16_t date, uint16_t time, dos64_time *t)
{
    memset(t, 0, sizeof(*t));
    t->year   = (uint16_t)(1980 + (date >> 9));
    t->month  = (uint8_t)(date >> 5 & 15);
    t->day    = (uint8_t)(date & 31);
    t->hour   = (uint8_t)(time >> 11);
    t->minute = (uint8_t)(time >> 5 & 63);
    t->second = (uint8_t)((time & 31) * 2);
}

/** Whether the request's /A, /M and /D let a file through. */
static bool chosen(const fl_session *s, const fl_entry *entry)
{
    if((s->switches & (FL_SWITCH_A | FL_SWITCH_M)) && !(entry->attributes & DOS64_ATTR_ARCHIVE)) return false;

    if((s->switches & FL_SWITCH_D) && entry->date < s->date) return false;

    return true;
}

typedef void (*visit)(fl_session *s, const char *directory, const char *name, const fl_entry *entry, const place *p);

/**
 * Visits the files of @p directory (@p wire on the cable) that match @p pattern, and with /S those of its
 * subdirectories, after them. With @p directories, the directories that match are visited too.
 */
static void walk(fl_session *s, const char *directory, const char *wire, const char *pattern, bool directories,
                 visit each, const place *p)
{
    char            search[FL_PATH_BYTES];
    dos64_find_data data;
    unsigned        attributes = DOS64_ATTR_READ_ONLY | DOS64_ATTR_ARCHIVE | (directories ? DOS64_ATTR_DIRECTORY : 0);

    if(s->switches & FL_SWITCH_H) attributes |= DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM;

    join(search, sizeof(search), directory, pattern);

    int64_t handle = dos64_find_first(search, attributes, &data);

    if(handle >= 0)
    {
        do
        {
            bool is_directory = data.info.attributes & DOS64_ATTR_DIRECTORY;

            if(is_directory && !directories) continue;

            fl_entry entry = {0};

            if(!short_name(&data, entry.name, sizeof(entry.name)) || data.info.size > UINT32_MAX) continue;

            entry.attributes = data.info.attributes;
            entry.time       = pack_time(&data.info.modified);
            entry.date       = pack_date(&data.info.modified);
            entry.size       = (uint32_t)data.info.size;
            snprintf(entry.directory, sizeof(entry.directory), "%s", wire);

            if(chosen(s, &entry)) each(s, directory, data.name, &entry, p);
        } while(dos64_find_next(handle, &data) >= 0);

        dos64_find_close(handle);
    }

    if(!(s->switches & FL_SWITCH_S)) return;

    // The subdirectories' names first: the search is closed before going into them.
    size_t count = 0, capacity = 0;
    char (*names)[2][FL_PATH_BYTES / 4] = NULL;

    join(search, sizeof(search), directory, "*");
    handle = dos64_find_first(search, attributes | DOS64_ATTR_DIRECTORY, &data);

    if(handle >= 0)
    {
        do
        {
            char name[16];

            if(!(data.info.attributes & DOS64_ATTR_DIRECTORY) || !strcmp(data.name, ".") || !strcmp(data.name, "..") ||
               !short_name(&data, name, sizeof(name)))
                continue;

            if(count == capacity)
            {
                void *more = realloc(names, (capacity ? capacity * 2 : 16) * sizeof(*names));

                if(!more) break;

                names    = more;
                capacity = capacity ? capacity * 2 : 16;
            }

            snprintf(names[count][0], sizeof(names[count][0]), "%s", data.name);
            lower(name);
            snprintf(names[count][1], sizeof(names[count][1]), "%s", name);
            count++;
        } while(dos64_find_next(handle, &data) >= 0);

        dos64_find_close(handle);
    }

    for(size_t i = 0; i < count; i++)
    {
        char below[FL_PATH_BYTES], below_wire[FL_PATH_BYTES];

        join(below, sizeof(below), directory, names[i][0]);
        join(below_wire, sizeof(below_wire), wire, names[i][1]);

        // DR DOS cannot name a directory deeper than its field.
        if(strlen(below_wire) < WIRE_PATH) walk(s, below, below_wire, pattern, directories, each, p);
    }

    free(names);
}

/** How a file is shown: its directory and name, as DR DOS shows them. */
static void shown(const fl_entry *entry, char *out, size_t size)
{
    char name[16];

    snprintf(name, sizeof(name), "%s", entry->name);
    lower(name);
    join(out, size, entry->directory, name);
}

/** Opens a file to send, asking for its password three times at most; DOS64_E_INVALID_PASSWORD after them. */
static int64_t open_source(fl_session *s, const char *path, const char *password, const char *name)
{
    char    named[FL_PATH_BYTES + 16], given[16];
    int64_t handle;

    snprintf(named, sizeof(named), "%s%s%s", path, *password ? ";" : "", password);
    handle = dos64_open(named, DOS64_OPEN_READ, 0);

    for(int tries = 0; handle == -DOS64_E_INVALID_PASSWORD && tries < PASSWORD_TRIES; tries++)
    {
        get_password(s, false, name, given, sizeof(given));
        snprintf(named, sizeof(named), "%s%s", path, given);
        handle = dos64_open(named, DOS64_OPEN_READ, 0);
    }

    return handle;
}

static void send_one(fl_session *s, const char *directory, const char *name, const fl_entry *entry, const place *p)
{
    char path[FL_PATH_BYTES], show[FL_PATH_BYTES];

    join(path, sizeof(path), directory, name);
    shown(entry, show, sizeof(show));
    s->found++;

    if(s->switches & FL_SWITCH_P)
    {
        if(!s->slave)
        {
            char question[FL_PATH_BYTES + 16];

            snprintf(question, sizeof(question), "%s (Y/N)? ", show);

            if(!fl_ask(question, 'Y', 'N')) return;
        }
        else
        {
            fl_path ask = {FL_ASK_CONFIRM, "", ""};
            uint8_t bytes[FL_PATH_SIZE];

            snprintf(ask.path, sizeof(ask.path), "%s", entry->directory);
            snprintf(ask.name, sizeof(ask.name), "%s", entry->name);
            fl_put_path(&ask, bytes);
            fl_put(s, FL_QUESTION, bytes, sizeof(bytes));

            if(fl_wait_reply(s)) return;
        }
    }

    int64_t handle = open_source(s, path, p->password, show);

    if(handle == -DOS64_E_INVALID_PASSWORD) return;  // Three wrong passwords: the file is passed over.

    if(handle < 0) fl_problem(s, FL_MESSAGE_SYSTEM, -handle, show);

    uint8_t bytes[FL_ENTRY_SIZE];

    s->file = handle;
    fl_put_entry(entry, bytes);
    fl_put(s, FL_ENTRY, bytes, sizeof(bytes));

    if(fl_wait_reply(s))
    {
        if(!s->slave) puts(show);

        // As much as the entry says: DR DOS's receiver does not look for more.
        for(uint32_t left = entry->size; left;)
        {
            int64_t n = dos64_read(handle, buffer, left < FL_DATA_MAX ? left : FL_DATA_MAX);

            if(n <= 0) fl_problem(s, FL_MESSAGE_SHORT, 0, show);

            fl_put(s, FL_DATA, buffer, (uint16_t)n);
            fl_wait_reply(s);
            left -= (uint32_t)n;
        }

        fl_put(s, FL_END, NULL, 0);
        s->transferred++;

        // /M: the file is backed up, unless SLAVE /X keeps the slave's files as they are.
        if((s->switches & FL_SWITCH_M) && !(s->slave && s->keep))
            dos64_set_attributes(path, entry->attributes & KEPT_ATTRIBUTES & ~DOS64_ATTR_ARCHIVE);
    }

    dos64_close(handle);
    s->file = -1;
    fl_wait_reply(s);
}

void fl_send_files(fl_session *s, const char *spec)
{
    place   p;
    fl_path from = {0, "", ""};
    uint8_t bytes[FL_PATH_SIZE];

    if(!locate(spec, &p)) fl_problem(s, FL_MESSAGE_PATH, 0, spec);

    from.number = (uint16_t)p.drive;
    snprintf(from.path, sizeof(from.path), "%s", p.wire);
    snprintf(from.name, sizeof(from.name), "%s", p.name[0] ? p.name : "*.*");
    fl_put_path(&from, bytes);
    fl_put(s, FL_PATH, bytes, sizeof(bytes));
    fl_wait_reply(s);

    walk(s, p.directory, p.wire, from.name, false, send_one, &p);
    fl_put(s, FL_END, NULL, 0);
}

/** Makes @p path and the directories above it that are missing. */
static bool make_path(const char *path)
{
    char partial[FL_PATH_BYTES];

    if(is_directory(path)) return true;

    snprintf(partial, sizeof(partial), "%s", path);

    for(char *c = partial + (partial[0] && partial[1] == ':' ? 3 : 1); *c; c++)
        if(*c == '\\')
        {
            *c = '\0';

            if(!is_directory(partial)) dos64_mkdir(partial);

            *c = '\\';
        }

    if(!is_directory(partial)) dos64_mkdir(partial);

    return is_directory(path);
}

/** Creates the file a sender's file goes to, asking for its password and, with /R, taking a read-only one's place. */
static int64_t create_target(fl_session *s, const char *target, int64_t existing)
{
    unsigned flags  = DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE;
    int64_t  handle = dos64_open(target, flags, 0);
    char     named[FL_PATH_BYTES + 16], given[16];

    for(int tries = 0; handle == -DOS64_E_INVALID_PASSWORD; tries++)
    {
        if(tries == PASSWORD_TRIES) fl_fatal(s, FL_FATAL_PASSWORD);

        char listed[FL_PATH_BYTES];

        get_password(s, false, shell_list_path(target, listed, sizeof(listed)), given, sizeof(given));
        snprintf(named, sizeof(named), "%s%s", target, given);
        handle = dos64_open(named, flags, 0);
    }

    if(handle < 0 && (s->switches & FL_SWITCH_R) && existing >= 0 && (existing & DOS64_ATTR_READ_ONLY))
    {
        dos64_set_attributes(target, 0);
        handle = dos64_open(target, flags, 0);
    }

    if(handle < 0) fl_problem(s, FL_MESSAGE_SYSTEM, -handle, target);

    return handle;
}

void fl_receive_files(fl_session *s, const char *spec, bool list)
{
    fl_path from;
    place   p;

    fl_expect(s, FL_WANT(FL_PATH));
    fl_get_path(s->link.data, s->link.length, &from);

    if(!locate(spec, &p)) fl_problem(s, FL_MESSAGE_PATH, 0, spec);

    if(!make_path(p.directory)) fl_problem(s, FL_MESSAGE_MKDIR, DOS64_E_PATH_NOT_FOUND, p.directory);

    // A name that is not there: a directory when many files come, or when the user says so.
    if(p.name[0] && !fl_wild(p.name))
    {
        char named[FL_PATH_BYTES];

        join(named, sizeof(named), p.directory, p.name);

        bool directory = is_directory(named);

        if(!directory && dos64_get_attributes(named) < 0)
        {
            directory = fl_wild(from.name) || list;

            if(!directory && !s->slave)
            {
                char question[FL_PATH_BYTES + 96];

                snprintf(question, sizeof(question),
                         "Is \"%s\" a File (F) or Directory (D) on the destination ? (F/D) ", p.name);
                directory = fl_ask(question, 'D', 'F');
            }
            else if(!directory)
            {
                fl_path ask = {FL_ASK_KIND, "", ""};
                uint8_t bytes[FL_PATH_SIZE];

                snprintf(ask.name, sizeof(ask.name), "%s", p.name);
                fl_put_path(&ask, bytes);
                fl_put(s, FL_QUESTION, bytes, sizeof(bytes));
                directory = fl_wait_reply(s) == 1;
            }

            if(directory && dos64_mkdir(named) < 0) fl_problem(s, FL_MESSAGE_MKDIR, DOS64_E_ACCESS_DENIED, named);
        }

        if(directory)
        {
            snprintf(p.directory, sizeof(p.directory), "%s", named);
            p.name[0] = '\0';
        }
    }

    fl_reply(s, 1);

    while(fl_expect(s, FL_WANT(FL_ENTRY) | FL_WANT(FL_END)) == FL_ENTRY)
    {
        fl_entry        entry;
        char            directory[FL_PATH_BYTES], name[16], target[FL_PATH_BYTES], show[FL_PATH_BYTES];
        dos64_file_info info;

        fl_get_entry(s->link.data, s->link.length, &entry);
        shown(&entry, show, sizeof(show));
        s->found++;

        join(directory, sizeof(directory), p.directory, fl_below(from.path, entry.directory));

        if(!make_path(directory)) fl_problem(s, FL_MESSAGE_MKDIR, DOS64_E_PATH_NOT_FOUND, directory);

        fl_rename(p.name, entry.name, name, sizeof(name));
        join(target, sizeof(target), directory, name);

        int64_t  existing = dos64_get_attributes(target);
        unsigned skip     = 0;

        if(existing >= 0 && dos64_get_info(target, &info) >= 0)
        {
            if(s->slave && s->keep)
                skip = FL_MESSAGE_EXISTS;
            else if((s->switches & FL_SWITCH_M) && (info.attributes & DOS64_ATTR_ARCHIVE))
                skip = FL_MESSAGE_NOT_ARCHIVED;
            else if((s->switches & FL_SWITCH_U) &&
                    !fl_newer(entry.date, entry.time, pack_date(&info.modified), pack_time(&info.modified)))
                skip = FL_MESSAGE_NEWER;
        }

        if(skip)
        {
            fl_problem(s, skip, 0, target);
            fl_reply(s, 0);
            fl_reply(s, 1);
            continue;
        }

        int64_t handle = create_target(s, target, existing);

        s->file = handle;
        snprintf(s->partial, sizeof(s->partial), "%s", target);
        fl_reply(s, 1);

        if(!s->slave) puts(show);

        while(fl_expect(s, FL_WANT(FL_DATA) | FL_WANT(FL_END)) == FL_DATA)
        {
            if(dos64_write(handle, s->link.data, s->link.length) != s->link.length)
                fl_problem(s, FL_MESSAGE_DISK_FULL, 0, target);

            fl_reply(s, 1);
        }

        dos64_time modified;
        uint8_t    attributes = entry.attributes & KEPT_ATTRIBUTES;

        unpack(entry.date, entry.time, &modified);
        dos64_set_file_times(handle, NULL, &modified, NULL);
        dos64_close(handle);
        s->file       = -1;
        s->partial[0] = '\0';

        if(s->switches & FL_SWITCH_M) attributes &= (uint8_t)~DOS64_ATTR_ARCHIVE;

        dos64_set_attributes(target, attributes);
        s->transferred++;
        fl_reply(s, 1);
    }
}

void fl_format_date(const fl_session *s, uint16_t date, char *out, size_t size)
{
    unsigned year = (1980 + (date >> 9)) % 100, month = date >> 5 & 15, day = date & 31;
    char     c = s->date_separator;

    if(s->date_order == FL_DATE_DMY)
        snprintf(out, size, "%2u%c%02u%c%02u", day, c, month, c, year);
    else if(s->date_order == FL_DATE_YMD)
        snprintf(out, size, "%02u%c%02u%c%02u", year, c, month, c, day);
    else
        snprintf(out, size, "%2u%c%02u%c%02u", month, c, day, c, year);
}

void fl_format_time(const fl_session *s, uint16_t time, char *out, size_t size)
{
    unsigned hour = time >> 11, minute = time >> 5 & 63;

    if(s->clock24)
        snprintf(out, size, "%2u%c%02u ", hour, s->time_separator, minute);
    else
        snprintf(out, size, "%2u%c%02u%c", hour % 12 ? hour % 12 : 12, s->time_separator, minute,
                 hour < 12 ? 'a' : 'p');
}

static void list_one(fl_session *s, const char *directory, const char *name, const fl_entry *entry, const place *p)
{
    uint8_t bytes[FL_ENTRY_SIZE];

    (void)directory;
    (void)name;
    (void)p;
    fl_put_entry(entry, bytes);
    fl_put(s, FL_ENTRY, bytes, sizeof(bytes));
}

void fl_list_files(fl_session *s, const char *spec)
{
    place            p;
    fl_path          from = {0, "", ""};
    uint8_t          bytes[FL_PATH_SIZE];
    dos64_drive_info info;

    if(!locate(spec, &p)) fl_problem(s, FL_MESSAGE_PATH, 0, spec);

    from.number = (uint16_t)p.drive;
    snprintf(from.path, sizeof(from.path), "%s", p.wire);
    snprintf(from.name, sizeof(from.name), "%s", p.name[0] ? p.name : "*.*");
    fl_put_path(&from, bytes);
    fl_put(s, FL_PATH, bytes, sizeof(bytes));

    // Without /S the directories that match are listed too; with it, only the files of every one.
    walk(s, p.directory, p.wire, from.name, !(s->switches & FL_SWITCH_S), list_one, &p);
    fl_put(s, FL_END, NULL, 0);

    uint64_t free_bytes = UINT32_MAX;

    if(dos64_get_drive_info(p.drive + 1, &info) >= 0)
    {
        free_bytes = info.free_clusters * info.cluster_size;

        if(free_bytes > UINT32_MAX) free_bytes = UINT32_MAX;
    }

    uint8_t free_field[4];

    for(int i = 0; i < 4; i++) free_field[i] = (uint8_t)(free_bytes >> 8 * i);

    fl_put(s, FL_DISK_FREE, free_field, sizeof(free_field));
}

void fl_show_files(fl_session *s, const char *spec)
{
    fl_request request = {"", (uint16_t)(s->switches & ~FL_SWITCH_P), s->date};
    uint8_t    bytes[FL_REQUEST_SIZE];
    long       files = 0, lines = 0;
    uint64_t   total = 0;

    snprintf(request.path, sizeof(request.path), "%s", spec && *spec ? spec : "*.*");
    fl_put_request(&request, bytes);
    fl_put(s, FL_DIRECTORY, bytes, sizeof(bytes));
    fl_expect(s, FL_WANT(FL_PATH));
    putchar('\n');

    while(fl_expect(s, FL_WANT(FL_ENTRY) | FL_WANT(FL_END)) == FL_ENTRY)
    {
        fl_entry entry;
        char     date[16], time[16], show[FL_PATH_BYTES], size[32], kind[8] = "------";

        fl_get_entry(s->link.data, s->link.length, &entry);
        fl_format_date(s, entry.date, date, sizeof(date));
        fl_format_time(s, entry.time, time, sizeof(time));
        shown(&entry, show, sizeof(show));

        if(entry.attributes & DOS64_ATTR_DIRECTORY)
            printf("%-18s  %s  %s  %s\n", "DIRECTORY", date, time, show);
        else
        {
            if(entry.attributes & DOS64_ATTR_READ_ONLY) kind[0] = 'r';
            if(entry.attributes & DOS64_ATTR_SYSTEM) kind[1] = 's';
            if(entry.attributes & DOS64_ATTR_ARCHIVE) kind[2] = 'a';
            if(entry.attributes & DOS64_ATTR_HIDDEN) kind[4] = 'h';

            fl_thousands(entry.size, s->thousands, size, sizeof(size));
            printf("%s%12s  %s  %s  %s\n", kind, size, date, time, show);
        }

        files++;
        total += entry.size;

        if((s->switches & FL_SWITCH_P) && ++lines == PAGE_LINES)
        {
            lines = 0;
            fputs("Press [Enter] to continue...", stdout);
            fflush(stdout);

            for(int key = 0; key != '\r'; key = (int)(dos64_console_read(0) & 0xFF))
                if(key == 3)
                {
                    fl_port_break();
                    break;
                }

            putchar('\n');
        }
    }

    fl_expect(s, FL_WANT(FL_DISK_FREE));

    uint32_t free_bytes = fl_get_number(s->link.data, s->link.length, 0, 4);

    if(!files)
        puts("File not found");
    else
    {
        char total_text[32], free_text[32];

        fl_thousands(total, s->thousands, total_text, sizeof(total_text));
        fl_thousands(free_bytes, s->thousands, free_text, sizeof(free_text));
        printf("total files %ld  total bytes %s  disk free space %s\n", files, total_text, free_text);
    }
}

void fl_probe(fl_session *s)
{
    fl_hello mine = {FL_VERSION, 0}, theirs;
    uint8_t  bytes[FL_HELLO_SIZE];

    fl_put_hello(&mine, bytes);
    fl_put(s, FL_HELLO, bytes, sizeof(bytes));

    // DR DOS's slave does not know the command, and says so with an error; it waits for the next one.
    s->peer = 0;

    if(fl_expect(s, FL_WANT(FL_HELLO) | FL_WANT(FL_ERROR)) == FL_HELLO &&
       fl_get_hello(s->link.data, s->link.length, &theirs))
        s->peer = theirs.version;
}

_Noreturn void fl_serve(fl_session *s)
{
    if(s->keep) puts("X option active, files will not be overwritten");

    fputs("FILELINK in slave mode. Press Ctrl-C to exit. Waiting...[ ]\b\b", stdout);

    fflush(stdout);
    setjmp(s->loop);

    for(;;)
    {
        fl_request request;

        s->switches = 0;
        s->date     = 0;
        fl_port_spin(true);

        fl_status status = fl_receive(&s->link);

        fl_port_spin(false);

        if(status == FL_RESYNC) continue;

        if(status != FL_OK) link_failed(s, status);

        fl_get_request(s->link.data, s->link.length, &request);

        switch(s->link.command)
        {
            case FL_QUIT:
            {
                uint8_t ack = FL_ACK;

                s->link.io.write(s->link.io.context, &ack, 1);
                putchar('\n');
                fl_exit(s, 0);
            }
            case FL_HELLO:
            {
                fl_hello theirs, mine = {FL_VERSION, 0};
                uint8_t  bytes[FL_HELLO_SIZE];

                s->peer = fl_get_hello(s->link.data, s->link.length, &theirs) ? theirs.version : 0;
                fl_put_hello(&mine, bytes);
                fl_put(s, FL_HELLO, bytes, sizeof(bytes));
                break;
            }
            case FL_RECEIVE:
                s->switches = request.switches;
                s->date     = request.date;
                fl_send_files(s, request.path);
                break;
            case FL_DIRECTORY:
                s->switches = request.switches;
                s->date     = request.date;
                fl_list_files(s, request.path);
                break;
            case FL_TRANSMIT:
                s->switches = request.switches;
                s->date     = request.date;
                fl_receive_files(s, request.path, false);
                break;
            default:
                fl_fatal(s, FL_FATAL_LINK);
        }
    }
}
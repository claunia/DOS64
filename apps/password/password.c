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
 * @file password.c
 * @brief PASSWORD: gives files and directories passwords, changes their levels and removes them, as DR-DOS 6's did.
 *
 * PASSWORD [[@]filespec...] [/R|/W|/D|/P|/G[:password]] [/N] [/NP] [/NG] [/S]. /R, /W and /D protect files from
 * reading, writing or deleting, /P directories from any use, /G sets the global password; /N, /NP and /NG remove them.
 * A switch without a password changes the level of the password a file has, and "*" asks for the password without
 * showing it. Without a switch, PASSWORD lists the files' levels, rwd, -wd, --d or ---. The kernel keeps the passwords
 * (D239): a password a file has already is given after its name, FILE;OLD, or asked for, three times at most.
 */

#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <shell/listing.h>

#define PATH_BYTES     1024
#define PASSWORD_CHARS 8  ///< Characters of a password that count.
#define TRIES          3  ///< Times a password a file has is asked for.

#define LEVEL_DELETE 0x0111  ///< DR-DOS's rights words, which the kernel keeps (D238).
#define LEVEL_WRITE  0x0555
#define LEVEL_READ   0x0DDD

typedef struct
{
    char set;    ///< 'R', 'W', 'D', 'P' or 'G', or 0.
    bool given;  ///< The switch had a password.
    char password[PASSWORD_CHARS + 1];
    bool remove_files, remove_directories, remove_global;  ///< /N, /NP, /NG.
    bool recurse;                                          ///< /S.
    int  result;
} options;

static void usage(void)
{
    printf("Gives files and directories passwords, or shows or removes them.\n\n"
           "PASSWORD [[@][drive:][path]filename...] [/R|/W|/D|/P|/G[:password]]\n"
           "         [/N] [/NP] [/NG] [/S]\n\n"
           "  filename     The files, or with /P and /NP the directories; wildcards are\n"
           "               allowed. A password they have is given after a semicolon:\n"
           "               FILE.TXT;OLD. @ names a file that lists them, one a line.\n"
           "  /R:password  The password is needed to read, write or delete the files.\n"
           "  /W:password  The password is needed to write or delete them.\n"
           "  /D:password  The password is needed to delete or rename them, or to change\n"
           "               their attributes.\n"
           "  /P:password  The password is needed to use the directories at all.\n"
           "  /G:password  Sets the global password, tried for every file.\n"
           "               A switch without a password changes the level of the one\n"
           "               the files have; * asks for the password without showing it.\n"
           "  /N           Removes the files' passwords.\n"
           "  /NP          Removes the directories' passwords.\n"
           "  /NG          Removes the global password.\n"
           "  /S           Also the files or directories in the subdirectories.\n\n"
           "Without a switch, PASSWORD shows what each file's password protects:\n"
           "r reading, w writing and d deleting.\n");
}

/** Reads a password without showing it, a star for each character. Empty after Esc. */
static void read_hidden(char *out, size_t size)
{
    size_t length = 0;

    fflush(stdout);

    for(;;)
    {
        int key = (int)(dos64_console_read(0) & 0xFF);

        if(key == '\r' || key == '\n') break;

        if(key == 3) exit(1);

        if(key == 0)
        {
            dos64_console_read(0);
            continue;
        }

        if(key == 27)
        {
            for(; length; length--) fputs("\b \b", stdout);

            fflush(stdout);
            continue;
        }

        if(key == 8)
        {
            if(length)
            {
                length--;
                fputs("\b \b", stdout);
                fflush(stdout);
            }

            continue;
        }

        if(key >= ' ' && length + 1 < size)
        {
            out[length++] = (char)key;
            fputc('*', stdout);
            fflush(stdout);
        }
    }

    out[length] = '\0';
}

/** Whether @p password may be given after a name; says which character may not, as DR-DOS did. */
static bool valid_password(const char *password)
{
    for(const char *p = password; *p; p++)
        if((unsigned char)*p <= ' ' || strchr(";.,\\/:*?\"<>|+=[]", *p))
        {
            printf("Invalid character '%c' in password\n", *p);
            return false;
        }

    return true;
}

/** Asks for a new password twice, without showing it. False when the two differ or it is not valid. */
static bool ask_new_password(char *out, size_t size)
{
    char again[64];
    char typed[64];

    printf("Please enter required password: ");
    read_hidden(typed, sizeof(typed));
    printf("\n               Verify password: ");
    read_hidden(again, sizeof(again));
    printf("\n");

    if(strcmp(typed, again))
    {
        printf("The passwords are not the same\n");
        return false;
    }

    if(!*typed || !valid_password(typed)) return false;

    snprintf(out, size, "%.*s", PASSWORD_CHARS, typed);
    return true;
}

static const char *level_text(int64_t rights)
{
    static char text[4];

    text[0] = rights > 0 && (rights & 0x0888) ? 'r' : '-';
    text[1] = rights > 0 && (rights & 0x0444) ? 'w' : '-';
    text[2] = rights > 0 && (rights & 0x0111) ? 'd' : '-';
    text[3] = '\0';
    return text;
}

static const char *error_text(int64_t result)
{
    switch(-result)
    {
        case DOS64_E_FILE_NOT_FOUND:
            return "file not found";
        case DOS64_E_PATH_NOT_FOUND:
            return "path not found";
        case DOS64_E_INVALID_PASSWORD:
            return "invalid password";
        case DOS64_E_WRITE_PROTECT:
            return "write protected";
        case DOS64_E_INVALID_NAME:
            return "cannot have a password";
        default:
            return "access denied";
    }
}

/** The file's or directory's level, shown as DR-DOS showed it: "rwd  C:\DIR\FILE.TXT". */
static void show(const char *path, const char *shown)
{
    int64_t rights = dos64_password_get(path);

    if(rights < 0)
        printf("%s ...%s\n", shown, error_text(rights));
    else
        printf("%s  %s\n", level_text(rights), shown);
}

/** Does what the switches say to one file or directory, @p path (as typed, with its directories' passwords). */
static void apply(options *o, const char *path, const char *old, const char *shown, bool directory)
{
    unsigned level  = o->set == 'R' || o->set == 'P' ? LEVEL_READ : o->set == 'W' ? LEVEL_WRITE : LEVEL_DELETE;
    bool     remove = directory ? o->remove_directories : o->remove_files;
    char     with[PATH_BYTES], typed[64];

    if(!o->set && !remove)
    {
        show(path, shown);
        return;
    }

    snprintf(with, sizeof(with), "%s%s%s", path, old && *old ? ";" : "", old ? old : "");

    const char *password = remove ? NULL : o->given ? o->password : NULL;
    unsigned    wanted   = remove ? 0 : level;
    int64_t     result   = dos64_password_set(with, password, wanted);

    // The password it has is asked for, as often as DR-DOS asked.
    for(int tries = 0; result == -DOS64_E_INVALID_PASSWORD && tries < TRIES; tries++)
    {
        char full[PATH_BYTES], listed[PATH_BYTES];

        if(dos64_truename(path, full, sizeof(full)) < 0) snprintf(full, sizeof(full), "%s", path);

        printf("%s ...%s password? ", shell_list_path(full, listed, sizeof(listed)), directory ? "path" : "file");
        read_hidden(typed, sizeof(typed));

        snprintf(with, sizeof(with), "%s;%.*s", path, PASSWORD_CHARS, typed);
        result = dos64_password_set(with, password, wanted);

        if(result == -DOS64_E_INVALID_PASSWORD)
        {
            for(size_t i = strlen(typed); i; i--) fputs("\b \b", stdout);

            printf("<invalid password>");
        }

        printf("\n");
    }

    if(result == -DOS64_E_INVALID_DATA)
    {
        printf("%s ...protection level not changed: %s has no password\n", shown, directory ? "directory" : "file");
        return;
    }

    if(result < 0 && result != -DOS64_E_INVALID_PASSWORD)
    {
        printf("%s ...%s\n", shown, error_text(result));
        o->result = 1;
        return;
    }

    if(result < 0) o->result = 1;

    show(path, shown);
}

static bool dots(const char *name) { return !strcmp(name, ".") || !strcmp(name, ".."); }

/** Splits @p spec into its directory, with its final backslash or colon, and its name. */
static void split(const char *spec, char *directory, size_t size, const char **name)
{
    const char *last = NULL;

    for(const char *p = spec; *p; p++)
        if(*p == '\\' || *p == '/' || (*p == ':' && p == spec + 1)) last = p;

    size_t length = last ? (size_t)(last - spec) + 1 : 0;

    snprintf(directory, size, "%.*s", (int)length, spec);
    *name = spec + length;
}

/** @p path without the passwords after its names, to be shown. */
static void without_passwords(const char *path, char *out, size_t size)
{
    size_t length = 0;

    for(const char *p = path; *p && length + 1 < size; p++)
    {
        if(*p == ';')
        {
            while(p[1] && p[1] != '\\' && p[1] != '/') p++;

            continue;
        }

        out[length++] = *p;
    }

    out[length] = '\0';
}

/** Whether an entry has the name @p path ends with, a ';' and all, which the kernel would take for a password. */
static bool named_with_semicolon(const char *path)
{
    dos64_find_data data;
    const char     *name = strrchr(path, '\\') ? strrchr(path, '\\') + 1 : path;
    int64_t handle       = dos64_find_first(path, DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_DIRECTORY, &data);

    if(handle < 0) return false;

    dos64_find_close(handle);
    return !dos64_stricmp(data.name, name) || !dos64_stricmp(data.short_name, name);
}

/** Visits what @p pattern matches in @p directory, then with /S in its subdirectories; how many matched. */
static long each(options *o, const char *directory, const char *pattern, const char *old, bool directories)
{
    char            search[PATH_BYTES], path[PATH_BYTES], shown[PATH_BYTES];
    dos64_find_data data;
    long            count      = 0;
    unsigned        attributes = DOS64_ATTR_HIDDEN | DOS64_ATTR_SYSTEM | DOS64_ATTR_READ_ONLY;

    snprintf(search, sizeof(search), "%s%s", directory, pattern);

    int64_t handle = dos64_find_first(search, attributes | (directories ? DOS64_ATTR_DIRECTORY : 0), &data);

    if(handle >= 0)
    {
        do
        {
            bool is_directory = data.info.attributes & DOS64_ATTR_DIRECTORY;

            if(dots(data.name) || is_directory != directories) continue;

            snprintf(path, sizeof(path), "%s%s", directory, data.name);

            // Shown with its drive, as DR-DOS showed it: C:REPORT.TXT.
            char named[PATH_BYTES];

            if(isalpha((unsigned char)path[0]) && path[1] == ':')
                snprintf(named, sizeof(named), "%s", path);
            else
                snprintf(named, sizeof(named), "%c:%s", 'A' + (int)dos64_get_drive(), path);

            // Each name the code page does not spell by its alias, as DIR lists it.
            char bare[PATH_BYTES];

            without_passwords(named, bare, sizeof(bare));
            shell_list_path(bare, shown, sizeof(shown));
            apply(o, path, old, shown, directories);
            count++;
        } while(dos64_find_next(handle, &data) >= 0);

        dos64_find_close(handle);
    }

    if(!o->recurse) return count;

    snprintf(search, sizeof(search), "%s*", directory);
    handle = dos64_find_first(search, attributes | DOS64_ATTR_DIRECTORY, &data);

    if(handle < 0) return count;

    // The subdirectories' names first: the search is closed before going into them.
    size_t names_count = 0, capacity = 0;
    char **names = NULL;

    do
    {
        if(!(data.info.attributes & DOS64_ATTR_DIRECTORY) || dots(data.name)) continue;

        if(names_count == capacity)
        {
            capacity    = capacity ? capacity * 2 : 16;
            char **more = realloc(names, capacity * sizeof(*names));

            if(!more) break;

            names = more;
        }

        names[names_count++] = strdup(data.name);
    } while(dos64_find_next(handle, &data) >= 0);

    dos64_find_close(handle);

    for(size_t i = 0; i < names_count; i++)
    {
        char below[PATH_BYTES];

        if(names[i]) snprintf(below, sizeof(below), "%s%s\\", directory, names[i]);
        if(names[i]) count += each(o, below, pattern, old, directories);

        free(names[i]);
    }

    free(names);
    return count;
}

/** Does what the switches say to the files or directories one name gives. */
static void one_name(options *o, const char *spec)
{
    char        directory[PATH_BYTES], pattern[PATH_BYTES], old[64] = "", shown[PATH_BYTES];
    const char *name;
    bool        directories = o->set == 'P' || o->remove_directories;

    split(spec, directory, sizeof(directory), &name);
    snprintf(pattern, sizeof(pattern), "%s", name);

    // A password after the name, unless an entry is named with it.
    char *semicolon = strrchr(pattern, ';');

    if(semicolon && !named_with_semicolon(spec))
    {
        snprintf(old, sizeof(old), "%s", semicolon + 1);
        *semicolon = '\0';
    }

    // A directory named alone is itself with /P and /NP, and what is in it otherwise.
    char    whole[PATH_BYTES];
    int64_t attributes;

    snprintf(whole, sizeof(whole), "%s%s", directory, pattern);
    attributes = *pattern && !strpbrk(pattern, "*?") ? dos64_get_attributes(spec) : -1;

    if(attributes >= 0 && (attributes & DOS64_ATTR_DIRECTORY) && !directories)
    {
        snprintf(directory, sizeof(directory), "%s%s%s%s\\", whole, *old ? ";" : "", old, "");
        snprintf(pattern, sizeof(pattern), "*.*");
        old[0] = '\0';
    }
    else if(!*pattern)
        snprintf(pattern, sizeof(pattern), "*.*");

    if(!each(o, directory, pattern, old, directories))
    {
        without_passwords(spec, shown, sizeof(shown));
        printf("%s ...%s not found\n", shown, directories ? "directory" : "file");
        o->result = 1;
    }
}

/** Takes the names a file list holds, one a line. */
static void list_file(options *o, const char *path)
{
    FILE *file = fopen(path, "r");
    char  line[PATH_BYTES];

    if(!file)
    {
        printf("%s ...file not found\n", path);
        o->result = 1;
        return;
    }

    while(fgets(line, sizeof(line), file))
    {
        char *start = line, *end;

        while(*start == ' ' || *start == '\t') start++;

        for(end = start + strlen(start); end > start && isspace((unsigned char)end[-1]); end--) {}

        *end = '\0';

        if(*start) one_name(o, start);
    }

    fclose(file);
}

/** Takes one switch, upper-cased; false after saying why it is not valid. */
static bool take_switch(options *o, const char *text)
{
    char letter = (char)toupper((unsigned char)text[1]);

    if(letter == 'N')
    {
        char what = (char)toupper((unsigned char)text[2]);

        if(!what)
            o->remove_files = true;
        else if(what == 'P' && !text[3])
            o->remove_directories = true;
        else if(what == 'G' && !text[3])
            o->remove_global = true;
        else
            return false;

        return true;
    }

    if(letter == 'S' && !text[2])
    {
        o->recurse = true;
        return true;
    }

    if(!strchr("RWDPG", letter) || (text[2] && text[2] != ':')) return false;

    o->set   = letter;
    o->given = text[2] == ':' && text[3];

    if(o->given && strcmp(text + 3, "*"))
    {
        if(!valid_password(text + 3)) return false;

        snprintf(o->password, sizeof(o->password), "%.*s", PASSWORD_CHARS, text + 3);
    }
    else if(o->given && !ask_new_password(o->password, sizeof(o->password)))
        return false;

    return true;
}

int main(int argc, char **argv)
{
    options o = {0};

    for(int i = 1; i < argc; i++)
    {
        if(argv[i][0] != '/') continue;

        if(!strcmp(argv[i], "/?") || !dos64_stricmp(argv[i], "/H") || !dos64_stricmp(argv[i], "/HELP"))
        {
            usage();
            return 0;
        }

        if(!take_switch(&o, argv[i]))
        {
            if(!strstr(argv[i], ":") || !strchr("RWDPGrwdpg", argv[i][1])) printf("Invalid switch - %s\n", argv[i]);

            return 1;
        }
    }

    const char *removing = o.remove_files ? "/N" : o.remove_directories ? "/NP" : o.remove_global ? "/NG" : NULL;

    if(o.set && removing)
    {
        printf("Invalid attempt to both set %s protection level (with /%c option)\nand remove it with %s option.\n",
               o.set == 'P' ? "directory" : "file", o.set, removing);
        return 1;
    }

    // The global password is only set or removed.
    if(o.set == 'G' || o.remove_global)
    {
        if(o.set == 'G' && !o.given && !ask_new_password(o.password, sizeof(o.password))) return 1;

        dos64_password_global(o.remove_global ? NULL : o.password);
        return 0;
    }

    bool names = false;

    for(int i = 1; i < argc; i++)
    {
        if(argv[i][0] == '/') continue;

        names = true;

        if(argv[i][0] == '@')
            list_file(&o, argv[i] + 1);
        else
            one_name(&o, argv[i]);
    }

    // Without names, the files of the current directory.
    if(!names) one_name(&o, "*.*");

    return o.result;
}
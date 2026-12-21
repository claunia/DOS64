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
 * @file iphone.c
 * @brief IPHONE: lists the iPhones plugged in, and pairs this computer with one or forgets the pairing.
 *
 * IPHONE [PAIR [udid] | VALIDATE [udid] | UNPAIR [udid]], as libimobiledevice's idevicepair pairs, validates and
 * unpairs. IPHETH.SYS does the
 * work and answers through its device IPHETH$: the program writes a command, reads the answer, and writes the pairing
 * record the driver makes in \DOS64\LOCKDOWN, where the driver reads it each time the iPhone is plugged in (D288).
 */

#include <ctype.h>
#include <dos64/dos64.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DEVICE      "IPHETH$"
#define ANSWER_MAX  32768
#define WAIT_MS     500
#define WAIT_LIMIT  (5 * 60 * 1000 / WAIT_MS)  ///< Five minutes for the iPhone's user to answer.
#define IPHONES_MAX 4

/** An iPhone as LIST tells it. */
typedef struct
{
    char udid[48], state[16], version[16], name[64], error[96];
} iphone;

static char answer[ANSWER_MAX];

static void usage(void)
{
    puts("Lists the iPhones plugged in, and pairs this computer with one, or forgets it.\n"
         "\n"
         "IPHONE\n"
         "IPHONE PAIR [udid]\n"
         "IPHONE VALIDATE [udid]\n"
         "IPHONE UNPAIR [udid]\n"
         "\n"
         "  PAIR      Pairs this computer with the iPhone, which asks whether to trust\n"
         "            it, so that it shares its connection: Personal Hotspot by USB.\n"
         "  VALIDATE  Checks that the iPhone still trusts this computer.\n"
         "  UNPAIR    Forgets the pairing, on the iPhone and here.\n"
         "  udid      The iPhone's UDID, as IPHONE lists it; needed when several are\n"
         "            plugged in.\n"
         "\n"
         "IPHETH.SYS must be loaded.");
}

/** Sends @p command to IPHETH.SYS and reads its answer into answer: false when the driver is not loaded. */
static bool ask(const char *command)
{
    int64_t handle = dos64_open(DEVICE, DOS64_OPEN_READ_WRITE, 0);

    answer[0] = '\0';

    if(handle < 0) return false;

    size_t  length = 0;
    int64_t n      = dos64_write(handle, command, strlen(command));

    while(n >= 0 && length + 1 < sizeof(answer))
    {
        n = dos64_read(handle, answer + length, sizeof(answer) - 1 - length);

        if(n <= 0) break;

        length += (size_t)n;
    }

    answer[length] = '\0';
    dos64_close(handle);
    return true;
}

/** Splits LIST's answer: the iPhones' count. */
static int list(iphone *phones)
{
    int   count = 0;
    char *line  = answer;

    while(*line && count < IPHONES_MAX)
    {
        char *end = strstr(line, "\r\n");

        if(!end) break;

        *end = '\0';

        char *field[5] = {line, "", "", "", ""};
        int   n        = 1;

        for(char *tab = strchr(line, '\t'); tab && n < 5; tab = strchr(tab + 1, '\t'))
        {
            *tab       = '\0';
            field[n++] = tab + 1;
        }

        iphone *p = &phones[count++];

        snprintf(p->udid, sizeof(p->udid), "%s", field[0]);
        snprintf(p->state, sizeof(p->state), "%s", field[1]);
        snprintf(p->version, sizeof(p->version), "%s", field[2]);
        snprintf(p->name, sizeof(p->name), "%s", field[3]);
        snprintf(p->error, sizeof(p->error), "%s", field[4]);
        line = end + 2;
    }

    return count;
}

static int get_list(iphone *phones)
{
    if(!ask("LIST"))
    {
        puts("IPHETH.SYS is not loaded");
        exit(1);
    }

    return list(phones);
}

/** The drive DOS64 started from: COMSPEC's. */
static char boot_drive(void)
{
    const char *comspec = getenv("COMSPEC");

    return comspec && isalpha((unsigned char)comspec[0]) && comspec[1] == ':' ? (char)toupper((unsigned char)comspec[0])
                                                                              : 'C';
}

static void lockdown_path(char *out, size_t size, const char *file)
{ snprintf(out, size, "%c:\\DOS64\\LOCKDOWN%s%s", boot_drive(), file ? "\\" : "", file ? file : ""); }

static bool write_file(const char *path, const char *text)
{
    int64_t handle = dos64_create(path, 0);

    if(handle < 0) return false;

    size_t  length = strlen(text);
    int64_t n      = dos64_write(handle, text, length);

    dos64_close(handle);
    return n == (int64_t)length;
}

/** The text of @p key's string in the property list @p text, or "" when it has none. */
static void plist_string(const char *text, const char *key, char *out, size_t size)
{
    char tag[64];

    snprintf(tag, sizeof(tag), "<key>%s</key>", key);
    out[0] = '\0';

    const char *at   = strstr(text, tag);
    const char *from = at ? strstr(at, "<string>") : NULL;
    const char *to   = from ? strstr(from, "</string>") : NULL;

    if(from && to && (size_t)(to - from - 8) < size) snprintf(out, size, "%.*s", (int)(to - from - 8), from + 8);
}

/** Saves the pairing record IPHETH.SYS made, and the computer's SystemBUID when it has none yet. */
static bool save_record(const iphone *p)
{
    char path[128], buid[64], command[96];

    snprintf(command, sizeof(command), "RECORD %s", p->udid);

    if(!ask(command) || strncmp(answer, "<?xml", 5) != 0) return false;

    lockdown_path(path, sizeof(path), NULL);
    dos64_mkdir(path);

    char *record = strdup(answer);

    if(!record) return false;

    snprintf(path, sizeof(path), "%c:\\DOS64\\LOCKDOWN\\%s.PLIST", boot_drive(), p->udid);

    bool ok = write_file(path, record);

    plist_string(record, "SystemBUID", buid, sizeof(buid));
    lockdown_path(path, sizeof(path), "SYSTEM.PLIST");

    // The computer's SystemBUID, the same for every iPhone it pairs with.
    int64_t existing = dos64_open(path, DOS64_OPEN_READ, 0);

    if(existing >= 0)
        dos64_close(existing);
    else if(ok && buid[0])
    {
        char text[512];

        snprintf(text, sizeof(text),
                 "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
                 "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\">\n<dict>\n"
                 "\t<key>SystemBUID</key>\n\t<string>%s</string>\n</dict>\n</plist>\n",
                 buid);
        ok = write_file(path, text);
    }

    free(record);
    return ok;
}

/** The iPhone @p udid names, or the only one when @p udid is empty: NULL, said why, when there is none. */
static const iphone *choose(const iphone *phones, int count, const char *udid)
{
    if(!count)
    {
        puts("No iPhone is plugged in");
        return NULL;
    }

    if(!udid || !*udid)
    {
        if(count == 1) return &phones[0];

        puts("Several iPhones are plugged in: give the UDID of one, as IPHONE lists them");
        return NULL;
    }

    for(int i = 0; i < count; i++)
        if(!dos64_stricmp(phones[i].udid, udid)) return &phones[i];

    printf("No iPhone %s is plugged in\n", udid);
    return NULL;
}

/** The state of iPhone @p udid now, in @p p: false when it was unplugged. */
static bool refresh(const char *udid, iphone *p)
{
    iphone phones[IPHONES_MAX];
    int    count = get_list(phones);

    for(int i = 0; i < count; i++)
        if(!strcmp(phones[i].udid, udid))
        {
            *p = phones[i];
            return true;
        }

    return false;
}

static int pair(const iphone *chosen)
{
    char   command[96], said[16] = "";
    iphone p = *chosen;

    snprintf(command, sizeof(command), "PAIR %s", p.udid);

    if(!ask(command) || strncmp(answer, "OK", 2) != 0)
    {
        printf("%s", answer[0] ? answer + (strncmp(answer, "ERROR ", 6) ? 0 : 6) : "IPHETH.SYS did not answer\n");
        return 1;
    }

    for(int waited = 0; waited < WAIT_LIMIT; waited++)
    {
        dos64_sleep(WAIT_MS);

        if(!refresh(chosen->udid, &p))
        {
            puts("The iPhone was unplugged");
            return 1;
        }

        if(strcmp(p.state, said))
        {
            snprintf(said, sizeof(said), "%s", p.state);

            if(!strcmp(said, "pairing"))
                puts("Making this computer's keys, and asking the iPhone...");
            else if(!strcmp(said, "trust"))
                puts("On the iPhone, tap Trust, and type its passcode.");
            else if(!strcmp(said, "locked"))
                puts("Unlock the iPhone: it asks whether to trust this computer once unlocked.");
        }

        if(!strcmp(p.state, "save"))
        {
            if(!save_record(&p))
            {
                puts("The pairing record could not be written in \\DOS64\\LOCKDOWN");
                return 1;
            }

            snprintf(command, sizeof(command), "PAIRED %s", p.udid);
            ask(command);
            printf("Paired with %s\n", p.name);
            return 0;
        }

        if(!strcmp(p.state, "denied"))
        {
            puts("The iPhone was told not to trust this computer");
            return 1;
        }

        if(!strcmp(p.state, "failed"))
        {
            printf("Pairing failed: %s\n", p.error);
            return 1;
        }
    }

    puts("The iPhone did not answer");
    return 1;
}

static int unpair(const iphone *chosen)
{
    char   command[96], path[128];
    iphone p = *chosen;

    snprintf(command, sizeof(command), "UNPAIR %s", p.udid);

    if(!ask(command) || strncmp(answer, "OK", 2) != 0)
    {
        printf("%s", answer[0] ? answer + (strncmp(answer, "ERROR ", 6) ? 0 : 6) : "IPHETH.SYS did not answer\n");
        return 1;
    }

    for(int waited = 0; waited < 60; waited++)
    {
        dos64_sleep(WAIT_MS);

        if(!refresh(chosen->udid, &p))
        {
            puts("The iPhone was unplugged");
            return 1;
        }

        if(!strcmp(p.state, "failed"))
        {
            printf("Unpairing failed: %s\n", p.error);
            return 1;
        }

        if(!strcmp(p.state, "unpaired"))
        {
            snprintf(path, sizeof(path), "%c:\\DOS64\\LOCKDOWN\\%s.PLIST", boot_drive(), p.udid);
            dos64_delete(path);
            snprintf(command, sizeof(command), "PAIRED %s", p.udid);
            ask(command);
            printf("%s no longer trusts this computer\n", p.name);
            return 0;
        }
    }

    puts("The iPhone did not answer");
    return 1;
}

static int validate(const iphone *chosen)
{
    char   command[96];
    iphone p = *chosen;

    snprintf(command, sizeof(command), "VALIDATE %s", p.udid);

    if(!ask(command) || strncmp(answer, "OK", 2) != 0)
    {
        printf("%s", answer[0] ? answer + (strncmp(answer, "ERROR ", 6) ? 0 : 6) : "IPHETH.SYS did not answer\n");
        return 1;
    }

    for(int waited = 0; waited < 60; waited++)
    {
        dos64_sleep(WAIT_MS);

        if(!refresh(chosen->udid, &p))
        {
            puts("The iPhone was unplugged");
            return 1;
        }

        if(!strcmp(p.state, "validating")) continue;

        if(!strcmp(p.state, "failed"))
        {
            printf("Validating failed: %s\n", p.error);
            return 1;
        }

        if(!strcmp(p.state, "forgotten"))
        {
            printf("%s no longer trusts this computer: pair it again with IPHONE PAIR\n", p.name);
            return 1;
        }

        printf("%s trusts this computer\n", p.name);
        return 0;
    }

    puts("The iPhone did not answer");
    return 1;
}

static const char *describe(const char *state)
{
    static const char *const names[][2] = {
        {  "starting",            "Starting"},
        {  "unpaired",          "Not paired"},
        {    "paired",              "Paired"},
        {   "pairing",             "Pairing"},
        {     "trust",   "Waiting for Trust"},
        {    "locked",              "Locked"},
        {    "denied",         "Not trusted"},
        {      "save",   "Paired, not saved"},
        { "unpairing",           "Unpairing"},
        {    "failed",              "Failed"},
        {   "opening",          "Connecting"},
        {   "session",   "Paired, connected"},
        { "forgotten", "Forgotten by iPhone"},
        {"validating",          "Validating"},
    };

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if(!strcmp(names[i][0], state)) return names[i][1];

    return state;
}

int main(int argc, char **argv)
{
    if(argc > 1 && !strcmp(argv[1], "/?"))
    {
        usage();
        return 0;
    }

    if(argc > 3)
    {
        puts("Too many parameters");
        return 2;
    }

    iphone phones[IPHONES_MAX];
    int    count = get_list(phones);

    if(argc == 1)
    {
        if(!count)
        {
            puts("No iPhone is plugged in");
            return 0;
        }

        printf("%-25s  %-8s  %-19s  %s\n", "UDID", "iOS", "Pairing", "Name");

        for(int i = 0; i < count; i++)
            printf("%-25s  %-8s  %-19s  %s\n", phones[i].udid, phones[i].version, describe(phones[i].state),
                   phones[i].name);

        return 0;
    }

    const char *udid = argc == 3 ? argv[2] : NULL;

    if(!dos64_stricmp(argv[1], "PAIR") || !dos64_stricmp(argv[1], "UNPAIR") || !dos64_stricmp(argv[1], "VALIDATE"))
    {
        const iphone *p = choose(phones, count, udid);

        if(!p) return 1;

        return !dos64_stricmp(argv[1], "PAIR") ? pair(p) : !dos64_stricmp(argv[1], "UNPAIR") ? unpair(p) : validate(p);
    }

    printf("Invalid parameter - %s\n", argv[1]);
    return 2;
}
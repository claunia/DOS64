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
 * @file agent.c
 * @brief QEMUGA's protocol: QEMU's guest agent's requests read from a byte stream, carried out through the system's
 * calls, and answered (D401).
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "agent.h"

#define UNSUPPORTED "this feature or command is not currently supported"

/// The DOS64_E_* codes the answers name.
static const struct
{
    int64_t     code;
    const char *text;
} error_texts[] = {
    {  2,      "file not found"},
    {  3,      "path not found"},
    {  4, "too many open files"},
    {  5,       "access denied"},
    {  6,      "invalid handle"},
    {  8,   "not enough memory"},
    { 12,      "invalid access"},
    { 15,       "invalid drive"},
    { 19,     "write protected"},
    { 21,     "drive not ready"},
    { 25,          "seek error"},
    { 29,         "write fault"},
    { 30,          "read fault"},
    { 31,     "general failure"},
    { 32,   "sharing violation"},
    { 33,      "lock violation"},
    { 39,           "disk full"},
    { 50,       "not supported"},
    { 80,         "file exists"},
    { 82,         "cannot make"},
    { 87,   "invalid parameter"},
    {123,        "invalid name"},
};

static const char *error_text(int64_t error)
{
    for(size_t i = 0; i < sizeof(error_texts) / sizeof(error_texts[0]); i++)
        if(error_texts[i].code == -error) return error_texts[i].text;

    return "error";
}

// ----- Answers

/** What a command does with its request: its arguments, the answer it writes, its error. */
typedef struct
{
    qga              *agent;
    const json_value *arguments;
    json_writer      *w;
    const char       *error_class;
    char              error[160];
    bool              silent;  ///< No answer, as guest-shutdown's success.
    bool              delimited;
} call;

static void error(call *c, const char *class_name, const char *format, ...) __attribute__((format(printf, 3, 4)));

static void error(call *c, const char *class_name, const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    vsnprintf(c->error, sizeof(c->error), format, arguments);
    va_end(arguments);
    c->error_class = class_name;
}

static void generic(call *c, const char *what, int64_t code)
{ error(c, "GenericError", "%s: %s", what, error_text(code)); }

/// Arguments, checked as QMP checks them.

static const json_value *argument(call *c, const char *name) { return json_member(c->arguments, name); }

/** Integer argument @p name: false, with the error, when it is missing (and @p required) or not an integer. */
static bool integer_argument(call *c, const char *name, bool required, int64_t *value)
{
    const json_value *v = argument(c, name);

    if(!v)
    {
        if(required) error(c, "GenericError", "Parameter '%s' is missing", name);

        return false;
    }

    if(v->type != JSON_NUMBER || !v->integer)
    {
        error(c, "GenericError", "Invalid parameter type for '%s', expected: integer", name);
        return false;
    }

    *value = v->number;
    return true;
}

static const json_value *string_argument(call *c, const char *name, bool required)
{
    const json_value *v = argument(c, name);

    if(!v)
    {
        if(required) error(c, "GenericError", "Parameter '%s' is missing", name);

        return NULL;
    }

    if(v->type != JSON_STRING)
    {
        error(c, "GenericError", "Invalid parameter type for '%s', expected: string", name);
        return NULL;
    }

    return v;
}

// ----- The commands

static void cmd_ping(call *c)
{
    json_begin_object(c->w);
    json_end_object(c->w);
}

static void cmd_sync(call *c)
{
    int64_t id;

    if(integer_argument(c, "id", true, &id)) json_integer(c->w, id);
}

static void cmd_sync_delimited(call *c)
{
    c->delimited = true;
    cmd_sync(c);
}

static void cmd_info(call *c);

static void cmd_get_time(call *c) { json_integer(c->w, c->agent->system->utc(c->agent->system->context) * 1000); }

static void cmd_set_time(call *c)
{
    int64_t ns;

    if(!integer_argument(c, "time", false, &ns))
    {
        // Without a time, Linux's agent reads the RTC: DOS64's clock is always the RTC's, so only a time is taken.
        if(!c->error_class) error(c, "GenericError", UNSUPPORTED);

        return;
    }

    // Between 1980, DOS's first year, and 2107, its last.
    if(ns < 315532800LL * 1000000000LL || ns / 1000000000LL > 4354819199LL)
    {
        error(c, "GenericError", "Invalid parameter 'time'");
        return;
    }

    int64_t result = c->agent->system->set_utc(c->agent->system->context, ns / 1000);

    if(result < 0)
    {
        generic(c, "failed to set time", result);
        return;
    }

    json_begin_object(c->w);
    json_end_object(c->w);
}

static void cmd_shutdown(call *c)
{
    const json_value *mode = argument(c, "mode");
    int               power;

    if(mode && mode->type != JSON_STRING)
    {
        error(c, "GenericError", "Invalid parameter type for 'mode', expected: string");
        return;
    }

    // DOS64 has no halt that keeps the computer on: halt switches it off, as powerdown does.
    if(!mode || json_is(mode, "powerdown") || json_is(mode, "halt"))
        power = QGA_POWER_OFF;
    else if(json_is(mode, "reboot"))
        power = QGA_REBOOT;
    else
    {
        error(c, "GenericError", "Parameter 'mode' expects 'halt', 'powerdown', or 'reboot'");
        return;
    }

    c->agent->power = power;
    c->silent       = true;
}

/// Files.

static qga_file *find_file(call *c, bool required, int64_t *id)
{
    if(!integer_argument(c, "handle", required, id)) return NULL;

    for(unsigned i = 0; i < QGA_FILES; i++)
        if(c->agent->files[i].id && c->agent->files[i].id == *id) return &c->agent->files[i];

    error(c, "GenericError", "handle '%lld' has not been found", (long long)*id);
    return NULL;
}

static void cmd_file_open(call *c)
{
    const json_value *path = string_argument(c, "path", true);

    if(!path) return;

    const json_value *mode_value = argument(c, "mode");

    if(mode_value && mode_value->type != JSON_STRING)
    {
        error(c, "GenericError", "Invalid parameter type for 'mode', expected: string");
        return;
    }

    // fopen()'s modes, as the agent takes them: b changes nothing.
    char        mode[8] = "r";
    const char *given   = mode_value ? mode_value->string : "r";
    size_t      n       = 0;

    for(const char *m = given; *m && n < sizeof(mode) - 1; m++)
        if(*m != 'b') mode[n++] = *m;

    mode[n] = '\0';

    unsigned flags;

    if(!strcmp(mode, "r"))
        flags = QGA_OPEN_READ;
    else if(!strcmp(mode, "r+"))
        flags = QGA_OPEN_READ | QGA_OPEN_WRITE;
    else if(!strcmp(mode, "w"))
        flags = QGA_OPEN_WRITE | QGA_OPEN_CREATE | QGA_OPEN_TRUNCATE;
    else if(!strcmp(mode, "w+"))
        flags = QGA_OPEN_READ | QGA_OPEN_WRITE | QGA_OPEN_CREATE | QGA_OPEN_TRUNCATE;
    else if(!strcmp(mode, "a"))
        flags = QGA_OPEN_WRITE | QGA_OPEN_CREATE | QGA_OPEN_APPEND;
    else if(!strcmp(mode, "a+"))
        flags = QGA_OPEN_READ | QGA_OPEN_WRITE | QGA_OPEN_CREATE | QGA_OPEN_APPEND;
    else
    {
        error(c, "GenericError", "invalid file open mode '%s'", given);
        return;
    }

    qga_file *slot = NULL;

    for(unsigned i = 0; i < QGA_FILES && !slot; i++)
        if(!c->agent->files[i].id) slot = &c->agent->files[i];

    if(!slot)
    {
        error(c, "GenericError", "failed to open file '%s': too many open files", path->string);
        return;
    }

    const qga_system *s      = c->agent->system;
    int64_t           handle = s->open(s->context, path->string, flags);

    if(handle < 0)
    {
        error(c, "GenericError", "failed to open file '%s' (mode: '%s'): %s", path->string, given, error_text(handle));
        return;
    }

    slot->id     = c->agent->next_file++;
    slot->handle = handle;
    slot->append = (flags & QGA_OPEN_APPEND) != 0;
    json_integer(c->w, slot->id);
}

static void cmd_file_close(call *c)
{
    int64_t   id;
    qga_file *f = find_file(c, true, &id);

    if(!f) return;

    int64_t result = c->agent->system->close(c->agent->system->context, f->handle);

    f->id = 0;

    if(result < 0)
    {
        generic(c, "failed to close handle", result);
        return;
    }

    json_begin_object(c->w);
    json_end_object(c->w);
}

static void cmd_file_read(call *c)
{
    int64_t   id, count = 4096;
    qga_file *f = find_file(c, true, &id);

    if(!f) return;

    if(!integer_argument(c, "count", false, &count) && c->error_class) return;

    if(count < 0 || count > (int64_t)QGA_READ_MAX)
    {
        error(c, "GenericError", "value '%lld' is invalid for argument count", (long long)count);
        return;
    }

    const qga_system *s    = c->agent->system;
    size_t            done = 0;

    // A file gives fewer bytes only at its end; a device may give some at a time.
    while(done < (size_t)count)
    {
        int64_t n = s->read(s->context, f->handle, c->agent->data + done, (size_t)count - done);

        if(n < 0)
        {
            generic(c, "failed to read file", n);
            return;
        }

        if(n == 0) break;

        done += (size_t)n;
    }

    json_begin_object(c->w);
    json_key(c->w, "count");
    json_integer(c->w, (int64_t)done);
    json_key(c->w, "buf-b64");
    json_base64(c->w, c->agent->data, done);
    json_key(c->w, "eof");
    json_bool(c->w, done < (size_t)count);
    json_end_object(c->w);
}

static void cmd_file_write(call *c)
{
    int64_t           id, count;
    qga_file         *f    = find_file(c, true, &id);
    const json_value *data = f ? string_argument(c, "buf-b64", true) : NULL;

    if(!data) return;

    int64_t length = json_base64_decode(data->string, data->length, c->agent->data, sizeof(c->agent->data));

    if(length < 0)
    {
        error(c, "GenericError", "Invalid base64 data");
        return;
    }

    if(!integer_argument(c, "count", false, &count))
    {
        if(c->error_class) return;

        count = length;
    }

    if(count < 0 || count > length)
    {
        error(c, "GenericError", "value '%lld' is invalid for argument count", (long long)count);
        return;
    }

    const qga_system *s = c->agent->system;

    if(f->append) s->seek(s->context, f->handle, 0, 2);

    int64_t written = count ? s->write(s->context, f->handle, c->agent->data, (size_t)count) : 0;

    if(written < 0)
    {
        generic(c, "failed to write to file", written);
        return;
    }

    json_begin_object(c->w);
    json_key(c->w, "count");
    json_integer(c->w, written);
    json_key(c->w, "eof");
    json_bool(c->w, false);
    json_end_object(c->w);
}

static void cmd_file_seek(call *c)
{
    int64_t   id, offset, whence;
    qga_file *f = find_file(c, true, &id);

    if(!f || !integer_argument(c, "offset", true, &offset)) return;

    // An integer, 0 to 2 as SEEK_SET, SEEK_CUR and SEEK_END, or a name.
    const json_value *w = argument(c, "whence");

    if(!w)
    {
        error(c, "GenericError", "Parameter 'whence' is missing");
        return;
    }

    if(w->type == JSON_NUMBER && w->integer)
        whence = w->number;
    else if(json_is(w, "set"))
        whence = 0;
    else if(json_is(w, "cur"))
        whence = 1;
    else if(json_is(w, "end"))
        whence = 2;
    else
    {
        error(c, "GenericError", "Invalid parameter 'whence'");
        return;
    }

    if(whence < 0 || whence > 2)
    {
        error(c, "GenericError", "invalid whence code %lld", (long long)whence);
        return;
    }

    const qga_system *s        = c->agent->system;
    int64_t           position = s->seek(s->context, f->handle, offset, (int)whence);

    if(position < 0)
    {
        generic(c, "failed to seek file", position);
        return;
    }

    json_begin_object(c->w);
    json_key(c->w, "position");
    json_integer(c->w, position);
    json_key(c->w, "eof");
    json_bool(c->w, false);
    json_end_object(c->w);
}

static void cmd_file_flush(call *c)
{
    int64_t   id;
    qga_file *f = find_file(c, true, &id);

    if(!f) return;

    int64_t result = c->agent->system->flush(c->agent->system->context, f->handle);

    if(result < 0)
    {
        generic(c, "failed to flush file", result);
        return;
    }

    json_begin_object(c->w);
    json_end_object(c->w);
}

/// The system.

static void cmd_fsfreeze_status(call *c) { json_string(c->w, "thawed"); }

static void cmd_host_name(call *c)
{
    char name[80] = "";

    c->agent->system->host_name(c->agent->system->context, name, sizeof(name));
    json_begin_object(c->w);
    json_key(c->w, "host-name");
    json_string(c->w, name);
    json_end_object(c->w);
}

static void cmd_users(call *c)
{
    // DOS64 has no logons of users to the computer: the list is empty.
    json_begin_array(c->w);
    json_end_array(c->w);
}

static void cmd_timezone(call *c)
{
    char    zone[16] = "";
    int32_t offset   = 0;

    c->agent->system->time_zone(c->agent->system->context, zone, sizeof(zone), &offset);
    json_begin_object(c->w);

    if(zone[0])
    {
        json_key(c->w, "zone");
        json_string(c->w, zone);
    }

    json_key(c->w, "offset");
    json_integer(c->w, offset);
    json_end_object(c->w);
}

static void cmd_osinfo(call *c)
{
    char version[32] = "", pretty[48];

    c->agent->system->version(c->agent->system->context, version, sizeof(version));
    snprintf(pretty, sizeof(pretty), "DOS64 %s", version);

    json_begin_object(c->w);
    json_key(c->w, "kernel-release");
    json_string(c->w, version);
    json_key(c->w, "kernel-version");
    json_string(c->w, pretty);
    json_key(c->w, "machine");
    json_string(c->w, "x86_64");
    json_key(c->w, "id");
    json_string(c->w, "dos64");
    json_key(c->w, "name");
    json_string(c->w, "DOS64");
    json_key(c->w, "pretty-name");
    json_string(c->w, pretty);
    json_key(c->w, "version");
    json_string(c->w, version);
    json_key(c->w, "version-id");
    json_string(c->w, version);
    json_end_object(c->w);
}

static void cmd_fsinfo(call *c)
{
    const qga_system *s = c->agent->system;

    json_begin_array(c->w);

    for(unsigned d = 0; d < 26; d++)
    {
        qga_drive info;
        char      name[3] = {(char)('A' + d), ':', '\0'}, mount[4] = {(char)('A' + d), ':', '\\', '\0'};

        memset(&info, 0, sizeof(info));

        if(!s->drive(s->context, d, &info)) continue;

        json_begin_object(c->w);
        json_key(c->w, "name");
        json_string(c->w, name);
        json_key(c->w, "mountpoint");
        json_string(c->w, mount);
        json_key(c->w, "type");
        json_string(c->w, info.filesystem);
        json_key(c->w, "used-bytes");
        json_unsigned(c->w, info.total - info.free);
        json_key(c->w, "total-bytes");
        json_unsigned(c->w, info.total);
        json_key(c->w, "disk");
        json_begin_array(c->w);
        json_end_array(c->w);
        json_end_object(c->w);
    }

    json_end_array(c->w);
}

static void ip_text(uint32_t address, char text[16])
{ snprintf(text, 16, "%u.%u.%u.%u", address >> 24, address >> 16 & 255, address >> 8 & 255, address & 255); }

static void cmd_interfaces(call *c)
{
    const qga_system *s = c->agent->system;
    qga_interface     info;

    json_begin_array(c->w);

    for(unsigned i = 0; memset(&info, 0, sizeof(info)), s->interface(s->context, i, &info); i++)
    {
        char mac[18], ip[16];
        int  prefix = 0;

        snprintf(mac, sizeof(mac), "%02x:%02x:%02x:%02x:%02x:%02x", info.mac[0], info.mac[1], info.mac[2], info.mac[3],
                 info.mac[4], info.mac[5]);

        for(uint32_t m = info.netmask; m & 0x80000000u; m <<= 1) prefix++;

        json_begin_object(c->w);
        json_key(c->w, "name");
        json_string(c->w, info.name);
        json_key(c->w, "hardware-address");
        json_string(c->w, mac);
        json_key(c->w, "ip-addresses");
        json_begin_array(c->w);

        if(info.address)
        {
            ip_text(info.address, ip);
            json_begin_object(c->w);
            json_key(c->w, "ip-address-type");
            json_string(c->w, "ipv4");
            json_key(c->w, "ip-address");
            json_string(c->w, ip);
            json_key(c->w, "prefix");
            json_integer(c->w, prefix);
            json_end_object(c->w);
        }

        json_end_array(c->w);
        json_key(c->w, "statistics");
        json_begin_object(c->w);
        json_key(c->w, "rx-bytes");
        json_unsigned(c->w, info.rx_bytes);
        json_key(c->w, "rx-packets");
        json_unsigned(c->w, info.rx_packets);
        json_key(c->w, "rx-errs");
        json_unsigned(c->w, 0);
        json_key(c->w, "rx-dropped");
        json_unsigned(c->w, info.rx_dropped);
        json_key(c->w, "tx-bytes");
        json_unsigned(c->w, info.tx_bytes);
        json_key(c->w, "tx-packets");
        json_unsigned(c->w, info.tx_packets);
        json_key(c->w, "tx-errs");
        json_unsigned(c->w, info.tx_errors);
        json_key(c->w, "tx-dropped");
        json_unsigned(c->w, 0);
        json_end_object(c->w);
        json_end_object(c->w);
    }

    json_end_array(c->w);
}

/// Programs.

/** Appends @p text to the command line, in quotes when it has blanks; false when it does not fit. */
static bool append_word(char *line, size_t size, const char *text, bool first)
{
    size_t at     = strlen(line);
    bool   quote  = !*text || strpbrk(text, " \t;,=") != NULL;
    size_t needed = strlen(text) + (first ? 0 : 1) + (quote ? 2 : 0);

    if(at + needed >= size) return false;

    snprintf(line + at, size - at, "%s%s%s%s", first ? "" : " ", quote ? "\"" : "", text, quote ? "\"" : "");
    return true;
}

static void cmd_exec(call *c)
{
    qga              *a    = c->agent;
    const json_value *path = string_argument(c, "path", true);

    if(!path) return;

    const json_value *args = argument(c, "arg"), *env = argument(c, "env");

    if((args && args->type != JSON_ARRAY) || (env && env->type != JSON_ARRAY))
    {
        error(c, "GenericError", "Invalid parameter type for '%s', expected: array",
              args && args->type != JSON_ARRAY ? "arg" : "env");
        return;
    }

    qga_program *p = NULL;

    for(unsigned i = 0; i < QGA_EXECS && !p; i++)
        if(!a->programs[i].pid) p = &a->programs[i];

    if(!p)
    {
        error(c, "GenericError", "too many programs wait for guest-exec-status to be asked");
        return;
    }

    unsigned slot = (unsigned)(p - a->programs);

    memset(p, 0, sizeof(*p));

    bool fits = append_word(p->command, sizeof(p->command), path->string, true);

    for(const json_value *v = args ? args->child : NULL; v && fits; v = v->next)
    {
        if(v->type != JSON_STRING)
        {
            error(c, "GenericError", "Invalid parameter type for 'arg', expected: string");
            return;
        }

        fits = append_word(p->command, sizeof(p->command), v->string, false);
    }

    if(!fits)
    {
        error(c, "GenericError", "the command line is longer than %u characters", QGA_COMMAND_MAX - 1);
        return;
    }

    // The environment, NAME=value strings up to an empty one.
    if(env)
    {
        size_t at = 0;

        for(const json_value *v = env->child; v; v = v->next)
        {
            if(v->type != JSON_STRING || !v->length || at + v->length + 2 > sizeof(p->environment))
            {
                error(c, "GenericError", "Invalid parameter 'env'");
                return;
            }

            memcpy(p->environment + at, v->string, v->length + 1);
            at += v->length + 1;
        }

        p->environment[at] = '\0';
        p->has_environment = true;
    }

    // capture-output: a flag, true for both, or a mode.
    const json_value *capture = argument(c, "capture-output");
    bool              out = false, err = false, merge = false;

    if(capture && capture->type == JSON_TRUE)
        out = err = true;
    else if(!capture || capture->type == JSON_FALSE || json_is(capture, "none"))
        ;
    else if(json_is(capture, "stdout"))
        out = true;
    else if(json_is(capture, "stderr"))
        err = true;
    else if(json_is(capture, "separated"))
        out = err = true;
    else if(json_is(capture, "merged"))
        out = merge = true;
    else
    {
        error(c, "GenericError", "Invalid parameter 'capture-output'");
        return;
    }

    const json_value *input        = argument(c, "input-data");
    int64_t           input_length = 0;

    if(input)
    {
        if(input->type != JSON_STRING ||
           (input_length = json_base64_decode(input->string, input->length, a->data, sizeof(a->data))) < 0)
        {
            error(c, "GenericError", "Invalid parameter 'input-data'");
            return;
        }
    }

    p->pid              = a->next_pid++;
    p->run.command      = p->command;
    p->run.environment  = p->has_environment ? p->environment : NULL;
    p->run.input        = input ? a->data : NULL;
    p->run.input_length = (size_t)input_length;
    p->run.capture_out  = out;
    p->run.capture_err  = err;
    p->run.merge        = merge;
    p->run.out          = a->out[slot];
    p->run.err          = a->err[slot];
    a->waiting          = p;

    json_begin_object(c->w);
    json_key(c->w, "pid");
    json_integer(c->w, p->pid);
    json_end_object(c->w);
}

static void cmd_exec_status(call *c)
{
    int64_t pid;

    if(!integer_argument(c, "pid", true, &pid)) return;

    qga_program *p = NULL;

    for(unsigned i = 0; i < QGA_EXECS && !p; i++)
        if(c->agent->programs[i].pid && c->agent->programs[i].pid == pid) p = &c->agent->programs[i];

    if(!p)
    {
        error(c, "GenericError", "Invalid parameter 'pid'");
        return;
    }

    json_begin_object(c->w);
    json_key(c->w, "exited");
    json_bool(c->w, p->exited);

    if(p->exited)
    {
        json_key(c->w, "exitcode");
        json_integer(c->w, p->run.exit_code);

        if(p->run.capture_out)
        {
            json_key(c->w, "out-data");
            json_base64(c->w, p->run.out, p->run.out_length);

            if(p->run.out_truncated)
            {
                json_key(c->w, "out-truncated");
                json_bool(c->w, true);
            }
        }

        if(p->run.capture_err)
        {
            json_key(c->w, "err-data");
            json_base64(c->w, p->run.err, p->run.err_length);

            if(p->run.err_truncated)
            {
                json_key(c->w, "err-truncated");
                json_bool(c->w, true);
            }
        }

        // Asked once it ended, its status is forgotten, as qemu-ga forgets it.
        p->pid = 0;
    }

    json_end_object(c->w);
}

// ----- The command table

typedef void (*handler)(call *c);

static const struct
{
    const char *name;
    handler     run;  ///< NULL: a command of qemu-ga's that DOS64's agent has disabled.
    bool        success_response;
} commands[] = {
    {            "guest-sync-delimited",  cmd_sync_delimited,  true},
    {                      "guest-sync",            cmd_sync,  true},
    {                      "guest-ping",            cmd_ping,  true},
    {                  "guest-get-time",        cmd_get_time,  true},
    {                  "guest-set-time",        cmd_set_time,  true},
    {                      "guest-info",            cmd_info,  true},
    {                  "guest-shutdown",        cmd_shutdown, false},
    {                 "guest-file-open",       cmd_file_open,  true},
    {                "guest-file-close",      cmd_file_close,  true},
    {                 "guest-file-read",       cmd_file_read,  true},
    {                "guest-file-write",      cmd_file_write,  true},
    {                 "guest-file-seek",       cmd_file_seek,  true},
    {                "guest-file-flush",      cmd_file_flush,  true},
    {           "guest-fsfreeze-status", cmd_fsfreeze_status,  true},
    {           "guest-fsfreeze-freeze",                NULL,  true},
    {      "guest-fsfreeze-freeze-list",                NULL,  true},
    {             "guest-fsfreeze-thaw",                NULL,  true},
    {                    "guest-fstrim",                NULL,  true},
    {              "guest-suspend-disk",                NULL, false},
    {               "guest-suspend-ram",                NULL, false},
    {            "guest-suspend-hybrid",                NULL, false},
    {    "guest-network-get-interfaces",      cmd_interfaces,  true},
    {                 "guest-get-vcpus",                NULL,  true},
    {                 "guest-set-vcpus",                NULL,  true},
    {                 "guest-get-disks",                NULL,  true},
    {                "guest-get-fsinfo",          cmd_fsinfo,  true},
    {         "guest-set-user-password",                NULL,  true},
    {         "guest-get-memory-blocks",                NULL,  true},
    {         "guest-set-memory-blocks",                NULL,  true},
    {     "guest-get-memory-block-info",                NULL,  true},
    {               "guest-exec-status",     cmd_exec_status,  true},
    {                      "guest-exec",            cmd_exec,  true},
    {             "guest-get-host-name",       cmd_host_name,  true},
    {                 "guest-get-users",           cmd_users,  true},
    {              "guest-get-timezone",        cmd_timezone,  true},
    {                "guest-get-osinfo",          cmd_osinfo,  true},
    {               "guest-get-devices",                NULL,  true},
    {   "guest-ssh-get-authorized-keys",                NULL,  true},
    {   "guest-ssh-add-authorized-keys",                NULL,  true},
    {"guest-ssh-remove-authorized-keys",                NULL,  true},
    {             "guest-get-diskstats",                NULL,  true},
    {              "guest-get-cpustats",                NULL,  true},
    {                  "guest-get-load",                NULL,  true},
    {         "guest-network-get-route",                NULL,  true},
};

#define COMMANDS (sizeof(commands) / sizeof(commands[0]))

static void cmd_info(call *c)
{
    char version[32] = "";

    c->agent->system->version(c->agent->system->context, version, sizeof(version));
    json_begin_object(c->w);
    json_key(c->w, "version");
    json_string(c->w, version);
    json_key(c->w, "supported_commands");
    json_begin_array(c->w);

    for(size_t i = 0; i < COMMANDS; i++)
    {
        json_begin_object(c->w);
        json_key(c->w, "enabled");
        json_bool(c->w, commands[i].run != NULL);
        json_key(c->w, "name");
        json_string(c->w, commands[i].name);
        json_key(c->w, "success-response");
        json_bool(c->w, commands[i].success_response);
        json_end_object(c->w);
    }

    json_end_array(c->w);
    json_end_object(c->w);
}

// ----- Requests

void qga_init(qga *agent, const qga_system *system)
{
    memset(agent, 0, sizeof(*agent));
    agent->system    = system;
    agent->next_file = 1000;
    agent->next_pid  = 1;
    agent->power     = -1;
    json_document_init(&agent->document, agent->values, QGA_VALUES, agent->strings, sizeof(agent->strings));
}

static void send_error(qga *a, const json_value *id, const char *class_name, const char *text)
{
    json_writer w;

    json_writer_init(&w, a->reply, sizeof(a->reply));
    json_begin_object(&w);
    json_key(&w, "error");
    json_begin_object(&w);
    json_key(&w, "class");
    json_string(&w, class_name);
    json_key(&w, "desc");
    json_string(&w, text);
    json_end_object(&w);

    if(id)
    {
        json_key(&w, "id");
        json_value_write(&w, id);
    }

    json_end_object(&w);
    a->errors++;

    if(!w.overflow)
    {
        a->reply[w.length++] = '\n';
        a->system->send(a->system->context, a->reply, w.length);
    }
}

/** Carries out the request in a->request, of a->length bytes. */
static void handle(qga *a)
{
    const json_value *request = json_parse(&a->document, a->request, a->length);

    a->requests++;

    if(!request)
    {
        char text[96];

        snprintf(text, sizeof(text), "JSON parse error, %s", a->document.error ? a->document.error : "invalid input");
        send_error(a, NULL, "GenericError", text);
        return;
    }

    if(request->type != JSON_OBJECT)
    {
        send_error(a, NULL, "GenericError", "QMP input must be a JSON object");
        return;
    }

    const json_value *id = json_member(request, "id"), *execute = json_member(request, "execute");
    const json_value *arguments = json_member(request, "arguments");

    if(!execute)
    {
        send_error(a, id, "GenericError", "QMP input lacks member 'execute'");
        return;
    }

    if(execute->type != JSON_STRING)
    {
        send_error(a, id, "GenericError", "QMP input member 'execute' must be a string");
        return;
    }

    if(arguments && arguments->type != JSON_OBJECT)
    {
        send_error(a, id, "GenericError", "QMP input member 'arguments' must be an object");
        return;
    }

    snprintf(a->last, sizeof(a->last), "%s", execute->string);

    size_t i = 0;

    while(i < COMMANDS && !json_is(execute, commands[i].name)) i++;

    char text[160];

    if(i == COMMANDS)
    {
        snprintf(text, sizeof(text), "The command %s has not been found", execute->string);
        send_error(a, id, "CommandNotFound", text);
        return;
    }

    if(!commands[i].run)
    {
        snprintf(text, sizeof(text), "Command %s has been disabled", execute->string);
        send_error(a, id, "CommandNotFound", text);
        return;
    }

    json_writer w;
    call        c = {a, arguments, &w, NULL, "", false, false};

    json_writer_init(&w, a->reply, sizeof(a->reply));

    // guest-sync-delimited's answer starts with 0xFF, which the host waits for to know where its answer begins.
    if(json_is(execute, "guest-sync-delimited"))
    {
        a->reply[0] = (char)0xFF;
        w.length    = 1;
    }

    json_begin_object(&w);
    json_key(&w, "return");
    commands[i].run(&c);

    if(c.error_class)
    {
        a->waiting = NULL;

        if(c.delimited) a->system->send(a->system->context, "\xFF", 1);

        send_error(a, id, c.error_class, c.error);
        return;
    }

    if(c.silent) return;

    if(id)
    {
        json_key(&w, "id");
        json_value_write(&w, id);
    }

    json_end_object(&w);

    if(w.overflow || w.length + 1 > sizeof(a->reply))
    {
        send_error(a, id, "GenericError", "the answer is too large");
        return;
    }

    a->reply[w.length++] = '\n';
    a->system->send(a->system->context, a->reply, w.length);
}

/** After the answer: the program guest-exec waits to run, or guest-shutdown. */
static void after(qga *a)
{
    if(a->waiting)
    {
        qga_program *p = a->waiting;

        a->waiting = NULL;

        int64_t result = a->system->exec(a->system->context, &p->run);

        // A program that cannot be run ends as a shell's does that cannot find it.
        if(result < 0) p->run.exit_code = 1;

        p->exited = true;
    }

    if(a->power >= 0)
    {
        int mode = a->power;

        a->power = -1;
        qga_close_all(a);
        a->system->power(a->system->context, mode);
    }
}

void qga_receive(qga *agent, const uint8_t *data, size_t length)
{
    qga *a = agent;

    for(size_t i = 0; i < length; i++)
    {
        uint8_t byte = data[i];

        // 0xFF, which JSON never holds, throws away what came before: the host sends it to start afresh.
        if(byte == 0xFF)
        {
            a->length    = 0;
            a->depth     = 0;
            a->in_string = a->escape = a->scalar = a->too_long = false;
            continue;
        }

        bool outside = !a->length && !a->scalar;

        if(outside && (byte == ' ' || byte == '\t' || byte == '\r' || byte == '\n')) continue;

        if(a->length < sizeof(a->request))
            a->request[a->length++] = (char)byte;
        else
            a->too_long = true;

        bool complete = false;

        if(outside && byte != '{' && byte != '[')
            a->scalar = true;  // Not an object: read to the end of the line, then refused.

        if(a->scalar)
            complete = byte == '\n';
        else if(a->in_string)
        {
            if(a->escape)
                a->escape = false;
            else if(byte == '\\')
                a->escape = true;
            else if(byte == '"')
                a->in_string = false;
        }
        else if(byte == '"')
            a->in_string = true;
        else if(byte == '{' || byte == '[')
            a->depth++;
        else if(byte == '}' || byte == ']')
            complete = --a->depth == 0;

        if(!complete) continue;

        if(a->too_long)
            send_error(a, NULL, "GenericError", "JSON parse error, the request is too large");
        else
        {
            handle(a);
            after(a);
        }

        a->length    = 0;
        a->depth     = 0;
        a->in_string = a->escape = a->scalar = a->too_long = false;
    }
}

bool qga_reading(const qga *agent) { return agent->length > 0; }

void qga_close_all(qga *agent)
{
    for(unsigned i = 0; i < QGA_FILES; i++)
        if(agent->files[i].id)
        {
            agent->system->close(agent->system->context, agent->files[i].handle);
            agent->files[i].id = 0;
        }
}
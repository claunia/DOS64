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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file serial.c
 * @brief CPANEL's Serial ports category: each port's speed, framing, flow control and timeout, MODE COMn in
 * AUTOEXEC.BAT; and QEMU's guest agent, QEMUGA in AUTOEXEC.BAT (D409).
 *
 * A tab for each port the kernel finds, but COM1 while the kernel's log writes to it (D068, D262), which this
 * category reads from LOADER.INI itself, as the Loader category chooses it. A port's values come from its MODE
 * line, or without one from what the port is set to now; a MODE line is written only when they change, with the
 * switches this category does not ask for, as RETRY=, kept. QEMUGA answers on the virtio console port or on a
 * serial port, as its /COM:n switch names. OK validates only what it writes, and the old AUTOEXEC.BAT is kept as
 * AUTOEXEC.BAK.
 */

#include "serial.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <efiboot/efiboot.h>

cp_serial_state serial_state;

/** A port's settings from what the kernel has it set to now. */
static void from_port(cp_serial_state *state, unsigned n, const dos64_port_settings *p)
{
    static const char parity[] = "NOEMS";
    cp_port_settings *s        = &state->ports[n];

    snprintf(s->baud, sizeof(s->baud), "%u", (unsigned)p->baud);
    snprintf(s->parity, sizeof(s->parity), "%c", p->parity < 5 ? parity[p->parity] : 'N');
    snprintf(s->data, sizeof(s->data), "%u", p->data_bits);
    snprintf(s->stop, sizeof(s->stop), "%s", p->stop_halves == 3 ? "1.5" : p->stop_halves == 4 ? "2" : "1");
    snprintf(s->flow, sizeof(s->flow), "%s",
             p->flow & DOS64_FLOW_XON           ? "X"
             : p->rts == DOS64_SIGNAL_HANDSHAKE ? "H"
                                                : "N");

    if(p->timeout)
        snprintf(s->timeout, sizeof(s->timeout), "%u", p->timeout);
    else
        s->timeout[0] = 0;
}

/** Whether @p token is KEY=value: its value, or NULL. */
static const char *value_of(const char *token, const char *key)
{
    size_t length = strlen(key);

    return !dos64_strnicmp(token, key, length) && token[length] == '=' ? token + length + 1 : NULL;
}

/** A port's MODE line: its settings over what the port has, and the switches this category leaves alone. */
static void from_line(cp_serial_state *state, unsigned n, const char *line)
{
    cp_port_settings *s = &state->ports[n];
    char              copy[200];

    // MODE, then COMn or COMn:, then the settings.
    while(*line == ' ' || *line == '\t' || *line == '@') line++;

    line += strcspn(line, " \t");
    line += strspn(line, " \t");
    line += strcspn(line, " \t");
    snprintf(copy, sizeof(copy), "%s", line);

    for(char *token = strtok(copy, " \t"); token; token = strtok(NULL, " \t"))
    {
        const char *v;

        if((v = value_of(token, "BAUD")))
            snprintf(s->baud, sizeof(s->baud), "%s", v);
        else if((v = value_of(token, "PARITY")))
            snprintf(s->parity, sizeof(s->parity), "%c", toupper((unsigned char)*v));
        else if((v = value_of(token, "DATA")))
            snprintf(s->data, sizeof(s->data), "%s", v);
        else if((v = value_of(token, "STOP")))
            snprintf(s->stop, sizeof(s->stop), "%s", v);
        else if((v = value_of(token, "TO")))
            snprintf(s->timeout, sizeof(s->timeout), "%s", dos64_stricmp(v, "OFF") ? v : "");
        else if((v = value_of(token, "XON")))
            snprintf(s->flow, sizeof(s->flow), "%s", !dos64_stricmp(v, "ON") ? "X" : "N");
        else if((v = value_of(token, "RTS")) && !dos64_stricmp(v, "HS"))
            snprintf(s->flow, sizeof(s->flow), "H");
        else if(isdigit((unsigned char)*token) && !strchr(token, '='))
        {
            // The old form: baud,parity,data,stop,retry.
            char *fields[5] = {0};
            int   count     = 0;

            for(char *p = token; count < 5; count++)
            {
                fields[count] = p;
                p             = strchr(p, ',');

                if(!p) break;

                *p++ = 0;
            }

            if(fields[0] && *fields[0]) snprintf(s->baud, sizeof(s->baud), "%s", fields[0]);

            if(fields[1] && *fields[1])
                snprintf(s->parity, sizeof(s->parity), "%c", toupper((unsigned char)*fields[1]));

            if(fields[2] && *fields[2]) snprintf(s->data, sizeof(s->data), "%s", fields[2]);

            if(fields[3] && *fields[3]) snprintf(s->stop, sizeof(s->stop), "%s", fields[3]);

            if(fields[4] && *fields[4])
            {
                size_t used = strlen(state->rest[n]);

                snprintf(state->rest[n] + used, sizeof(state->rest[n]) - used, "%sRETRY=%s", used ? " " : "",
                         fields[4]);
            }
        }
        else if(!value_of(token, "OCTS") && !value_of(token, "RTS"))
        {
            size_t used = strlen(state->rest[n]);

            snprintf(state->rest[n] + used, sizeof(state->rest[n]) - used, "%s%s", used ? " " : "", token);
        }
    }

    // MODE takes 96 for 9600 and the like, the first two digits, and 115 for 115200, as MODE's own table has them.
    static const char *const speeds[] = {"110",  "150",  "300",   "600",   "1200",  "2400",
                                         "4800", "9600", "19200", "38400", "57600", "115200"};
    static const char *const short_forms[] = {"11", "15", "30", "60", "12", "24", "48", "96", "19", "38", "57", "115"};

    for(size_t i = 0; i < sizeof(speeds) / sizeof(speeds[0]); i++)
        if(!strcmp(short_forms[i], s->baud))
        {
            snprintf(s->baud, sizeof(s->baud), "%s", speeds[i]);
            break;
        }
}

/** Fills one field from its value; the field takes at most @p max characters, as its value holds. */
static void fill_field(sap_field *field, const char *value, int max)
{
    memset(field, 0, sizeof(*field));
    snprintf(field->text, sizeof(field->text), "%s", value);
    field->length = (int)strlen(field->text);
    field->cursor = field->length;
    field->max    = max;
}

/** The field @p i of port @p n's settings. */
static const char *value_at(const cp_port_settings *s, unsigned i)
{
    switch(i)
    {
        case 0:
            return s->baud;
        case 1:
            return s->parity;
        case 2:
            return s->data;
        case 3:
            return s->stop;
        case 4:
            return s->flow;
        default:
            return s->timeout;
    }
}

void cp_serial_read_settings(cp_serial_state *state)
{
    memset(state->present, 0, sizeof(state->present));
    memset(state->ports, 0, sizeof(state->ports));
    memset(state->rest, 0, sizeof(state->rest));
    state->agent = 0;

    for(unsigned n = 0; n < CP_SER_PORTS; n++)
    {
        dos64_port_settings port;
        char                name[8];

        state->present[n] = dos64_port_get(DOS64_PORT_COM1 + n, &port) >= 0 && port.present;

        if(!state->present[n]) continue;

        from_port(state, n, &port);
        snprintf(name, sizeof(name), "COM%u", n + 1);

        long line = config_find_command_for(&state->autoexec.original, "MODE", name);

        if(line >= 0) from_line(state, n, state->autoexec.original.lines[line]);

        state->was[n] = state->ports[n];
    }

    long agent = config_find_command(&state->autoexec.original, "QEMUGA");

    if(agent >= 0)
    {
        const char *line = state->autoexec.original.lines[agent];
        const char *com  = strstr(line, "/COM:");

        if(!com) com = strstr(line, "/com:");

        state->agent = com && com[5] >= '1' && com[5] <= '4' ? 2u + (unsigned)(com[5] - '1') : 1;
    }

    state->was_agent = state->agent;

    for(unsigned n = 0; n < CP_SER_PORTS; n++)
        for(unsigned i = 0; i < 6; i++) fill_field(&state->fields[n][i], value_at(&state->ports[n], i), 7);
}

void cp_serial_read_log(cp_serial_state *state, const void *data, size_t size)
{
    static const char *const log_values[] = {"serial", "screen", "both", "none"};

    config_text ini;
    char        value[32];

    // Without LOADER.INI, or without its log= key, the log goes to COM1.
    state->com1_log = true;

    if(!config_text_read(&ini, data ? (const char *)data : "", data ? size : 0)) return;

    if(config_ini_value(&ini, NULL, "log", value, sizeof(value)))
        for(unsigned i = 0; i < 4; i++)
            if(!dos64_stricmp(value, log_values[i])) state->com1_log = i == 0 || i == 2;

    config_text_free(&ini);
}

bool cp_serial_open_files(cp_serial_state *state, const char *autoexec, const char *autoexec_backup)
{
    cp_serial_close(state);

    return cp_settings_text_open(&state->autoexec, autoexec, autoexec_backup);
}

void cp_serial_close(cp_serial_state *state)
{
    cp_settings_text_close(&state->autoexec);
    memset(state, 0, sizeof(*state));
}

void cp_serial_open(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    char boot = 'C';

    const dos64_pib *pib     = dos64_get_pib();
    const char      *program = pib ? pib->program : NULL;

    if(program && isalpha((unsigned char)program[0]) && program[1] == ':') boot = program[0];

    char autoexec[300], autoexec_backup[300];

    snprintf(autoexec, sizeof(autoexec), "%c:\\AUTOEXEC.BAT", boot);
    snprintf(autoexec_backup, sizeof(autoexec_backup), "%c:\\AUTOEXEC.BAK", boot);

    if(!cp_serial_open_files(&serial_state, autoexec, autoexec_backup)) return;

    cp_serial_read_settings(&serial_state);

    // COM1 is offered only when the kernel's log does not write to it; LOADER.INI says where it goes.
    size_t   size = 0;
    uint8_t *data = efiboot_read_file(CP_LOADER_INI, &size);

    cp_serial_read_log(&serial_state, data, data ? size : 0);
    free(data);
}

/// The tabs.

static int build_note(sap_object *objs, int y, int note_id)
{
    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 460, 22, CP_STR(note_id), 0, 0);
    return 4;
}

static int build_port(cp_serial_state *state, unsigned n, sap_object *objs, int y)
{
    if(!state->present[n]) return build_note(objs, y, CP_STR_SER_NO_PORT);

    // COM1 is the kernel log's, which writes to it without the port's buffers (D068).
    if(n == 0 && state->com1_log) return build_note(objs, y, CP_STR_SER_COM1_LOG);

    static const int labels[] = {CP_STR_SER_SPEED, CP_STR_SER_PARITY, CP_STR_SER_DATA,
                                 CP_STR_SER_STOP,  CP_STR_SER_FLOW,   CP_STR_SER_TIMEOUT};

    for(int i = 0; i < 6; i++)
    {
        cpanel_set_object(&objs[3 + i * 2], SAP_OBJ_TEXT, 0, y + 64 + i * 30, 170, 22, CP_STR(labels[i]), 0, 0);
        cpanel_set_object(&objs[4 + i * 2], SAP_OBJ_FIELD, 180, y + 64 + i * 30, 260, 22, NULL,
                          (uintptr_t)&state->fields[n][i], SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);
    }

    return 15;
}

static int build_agent(cp_serial_state *state, sap_object *objs, int y)
{
    static const int labels[] = {CP_STR_SER_AGENT_NONE, CP_STR_SER_AGENT_VIRTIO, CP_STR_SER_AGENT_COM1,
                                 CP_STR_SER_AGENT_COM2, CP_STR_SER_AGENT_COM3,   CP_STR_SER_AGENT_COM4};

    cpanel_set_object(&objs[3], SAP_OBJ_TEXT, 0, y + 64, 440, 22, CP_STR(CP_STR_SER_AGENT_LABEL), 0, 0);

    for(int i = 0; i < 6; i++)
    {
        cpanel_set_object(&objs[4 + i], SAP_OBJ_RADIO, 0, y + 92 + i * 26, 440, 22, CP_STR(labels[i]), 0,
                          SAP_OBJ_FLAG_SELECTABLE | (i == 0 ? SAP_OBJ_FLAG_RADIO_GROUP : 0));

        if((unsigned)i == state->agent) objs[4 + i].state = SAP_OBJ_STATE_CHECKED;
    }

    return 10;
}

int cp_serial_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;

    if(cap < 15 || tab < CP_SER_TAB_COM1 || tab > CP_SER_TAB_AGENT) return -1;

    cp_serial_state *state = &serial_state;

    static const int lines[5][3] = {
        {      CP_STR_SER_LINE1,       CP_STR_SER_LINE2,       CP_STR_SER_LINE3},
        {      CP_STR_SER_LINE1,       CP_STR_SER_LINE2,       CP_STR_SER_LINE3},
        {      CP_STR_SER_LINE1,       CP_STR_SER_LINE2,       CP_STR_SER_LINE3},
        {      CP_STR_SER_LINE1,       CP_STR_SER_LINE2,       CP_STR_SER_LINE3},
        {CP_STR_SER_AGENT_LINE1, CP_STR_SER_AGENT_LINE2, CP_STR_SER_AGENT_LINE3},
    };
    int y = CP_BODY_Y(cat);

    for(int i = 0; i < 3; i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + i * 18, 460, 16, CP_STR(lines[tab][i]), 0, 0);

    if(tab == CP_SER_TAB_AGENT) return build_agent(state, objs, y);

    return build_port(state, (unsigned)tab, objs, y);
}

/** Copies a host-edited field into its value, when the tab shows the field. */
static void sync_field(const sap_object *objs, int count, const sap_field *field, char *value, size_t value_size)
{
    for(int i = 0; i < count; i++)
        if(objs[i].kind == SAP_OBJ_FIELD && objs[i].value == (uintptr_t)field)
        {
            snprintf(value, value_size, "%s", field->text);
            return;
        }
}

void cp_serial_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;

    cp_serial_state *state = &serial_state;

    if(tab == CP_SER_TAB_AGENT)
    {
        for(int i = 4; i < count && i < 10; i++)
            if(objs[i].kind == SAP_OBJ_RADIO && (objs[i].state & SAP_OBJ_STATE_CHECKED))
                state->agent = (unsigned)(i - 4);

        return;
    }

    unsigned n = (unsigned)tab;

    if(n >= CP_SER_PORTS) return;

    sync_field(objs, count, &state->fields[n][0], state->ports[n].baud, sizeof(state->ports[n].baud));
    sync_field(objs, count, &state->fields[n][1], state->ports[n].parity, sizeof(state->ports[n].parity));
    sync_field(objs, count, &state->fields[n][2], state->ports[n].data, sizeof(state->ports[n].data));
    sync_field(objs, count, &state->fields[n][3], state->ports[n].stop, sizeof(state->ports[n].stop));
    sync_field(objs, count, &state->fields[n][4], state->ports[n].flow, sizeof(state->ports[n].flow));
    sync_field(objs, count, &state->fields[n][5], state->ports[n].timeout, sizeof(state->ports[n].timeout));
}

/// Writing.

static bool same(const cp_port_settings *a, const cp_port_settings *b)
{
    return !strcmp(a->baud, b->baud) && !strcmp(a->parity, b->parity) && !strcmp(a->data, b->data) &&
           !strcmp(a->stop, b->stop) && !strcmp(a->flow, b->flow) && !strcmp(a->timeout, b->timeout);
}

/** A changed port's fields, as CONFIGURE's page validates them; the reason is left in @p state's alert. */
static bool valid_settings(cp_serial_state *state, cp_port_settings *s)
{
    static const char *const speeds[] = {"110",  "150",  "300",   "600",   "1200",  "2400",
                                         "4800", "9600", "19200", "38400", "57600", "115200"};
    bool                     speed    = false;

    for(size_t i = 0; i < sizeof(speeds) / sizeof(speeds[0]); i++)
        if(!strcmp(s->baud, speeds[i])) speed = true;

    long data = strtol(s->data, NULL, 10), timeout = strtol(s->timeout, NULL, 10);

    if(!speed)
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_SER_SPEED_INVALID));
    else if(strlen(s->parity) != 1 || !strchr("NEOMSneoms", s->parity[0]))
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_SER_PARITY_INVALID));
    else if(strlen(s->data) != 1 || data < 5 || data > 8)
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_SER_DATA_INVALID));
    else if(strcmp(s->stop, "1") && strcmp(s->stop, "1.5") && strcmp(s->stop, "2"))
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_SER_STOP_INVALID));
    else if(!strcmp(s->stop, "1.5") && data != 5)
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_SER_STOP_DATA_INVALID));
    else if(strlen(s->flow) != 1 || !strchr("NXHnxh", s->flow[0]))
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_SER_FLOW_INVALID));
    else if(s->timeout[0] && (timeout < 1 || timeout > 3600 || strspn(s->timeout, "0123456789") != strlen(s->timeout)))
        snprintf(state->alert, sizeof(state->alert), "%s", CP_STR(CP_STR_SER_TIMEOUT_INVALID));
    else
    {
        s->parity[0] = (char)toupper((unsigned char)s->parity[0]);
        s->flow[0]   = (char)toupper((unsigned char)s->flow[0]);
        return true;
    }

    return false;
}

static int fail(sap_handle *h, cp_serial_state *state)
{
    sap_dialog_alert(h, SAP_ICON_STOP, state->alert, CP_STR(CP_STR_BTN_OK), 0);
    state->alert[0] = 0;
    return 1;
}

/** QEMUGA's line, written or taken out when the choice changed. */
static void apply_agent(cp_serial_state *state)
{
    if(state->agent == state->was_agent) return;

    char line[40];

    if(!state->agent)
    {
        config_remove_command(&state->autoexec.text, "QEMUGA");
        return;
    }

    if(state->agent == 1)
        snprintf(line, sizeof(line), "QEMUGA /Q");
    else
        snprintf(line, sizeof(line), "QEMUGA /COM:%u /Q", state->agent - 1);

    config_set_command(&state->autoexec.text, "QEMUGA", line);
}

int cp_serial_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)cat;

    cp_serial_state *state = &serial_state;

    state->alert[0] = 0;

    // Only what is written is validated: an unchanged port's settings are not re-checked. A port whose tab shows
    // no fields, as COM1 with the log on it, cannot have changed.
    for(unsigned n = 0; n < CP_SER_PORTS; n++)
        if(state->present[n] && !same(&state->ports[n], &state->was[n]) && !valid_settings(state, &state->ports[n]))
            return fail(h, state);

    for(unsigned n = 0; n < CP_SER_PORTS; n++)
    {
        const cp_port_settings *s = &state->ports[n];
        char                    name[8], line[240];

        if(!state->present[n] || same(s, &state->was[n])) continue;

        snprintf(name, sizeof(name), "COM%u", n + 1);

        int length = snprintf(line, sizeof(line), "MODE %s BAUD=%s PARITY=%s DATA=%s STOP=%s", name, s->baud, s->parity,
                              s->data, s->stop);

        // Flow control: XON/XOFF, or RTS and CTS; N turns both off.
        if(s->flow[0] == 'X')
            length += snprintf(line + length, sizeof(line) - (size_t)length, " XON=ON OCTS=OFF RTS=ON");
        else if(s->flow[0] == 'H')
            length += snprintf(line + length, sizeof(line) - (size_t)length, " XON=OFF OCTS=ON RTS=HS");
        else
            length += snprintf(line + length, sizeof(line) - (size_t)length, " XON=OFF OCTS=OFF RTS=ON");

        length += snprintf(line + length, sizeof(line) - (size_t)length, " TO=%s", s->timeout[0] ? s->timeout : "OFF");

        if(state->rest[n][0]) snprintf(line + length, sizeof(line) - (size_t)length, " %s", state->rest[n]);

        if(!config_set_command_for(&state->autoexec.text, "MODE", name, line)) return -1;
    }

    apply_agent(state);

    if(!cp_settings_text_write(&state->autoexec)) return -1;

    return 0;
}
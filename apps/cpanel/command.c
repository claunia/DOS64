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
 * @file command.c
 * @brief CPANEL's COMMAND.COM category: the prompt, PROMPT in AUTOEXEC.BAT, typed with its $ codes and previewed
 *        as COMMAND.COM shows it, through lib/shell's own expansion of the codes; and every COMMAND.INI directive,
 *        from the table COMMAND.COM applies them with (D409).
 *
 * The preview takes the computer's present directory, date and time, and its country's date form, and leaves
 * escape sequences out, as the console does without ANSI.SYS: a dialog's text draws no colours. It follows the
 * field when the dialog is rebuilt — a code added, Refresh pressed, a tab chosen — not on each key, which the
 * host does not report. Variables are shown as typed: they are expanded only when COMMAND.COM shows the prompt,
 * and $U shows nothing here, Sapphire programs getting no environment. CONFIGURE finds COMMAND.INI through
 * COMSPEC; this finds the shell in CONFIG.SYS's SHELL= instead.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>

#include <shell/prompt.h>

#include "command.h"
#include "cpanel.h"
#include "settings.h"

cp_command_state command_state;

/** The prompt's $ codes, as their string ids, in the list's order. */
static const int code_ids[CP_CMD_CODES] = {
    CP_STR_CMD_CODE_DIR,       CP_STR_CMD_CODE_DIR_LOWER, CP_STR_CMD_CODE_DIR_SHORT,  CP_STR_CMD_CODE_DRIVE,
    CP_STR_CMD_CODE_GT,        CP_STR_CMD_CODE_LT,        CP_STR_CMD_CODE_BAR,        CP_STR_CMD_CODE_EQ,
    CP_STR_CMD_CODE_LPAREN,    CP_STR_CMD_CODE_RPAREN,    CP_STR_CMD_CODE_BLANK,      CP_STR_CMD_CODE_DOLLAR,
    CP_STR_CMD_CODE_NEWLINE,   CP_STR_CMD_CODE_DATE_LONG, CP_STR_CMD_CODE_DATE_SHORT, CP_STR_CMD_CODE_DATE_ISO,
    CP_STR_CMD_CODE_TIME_12,   CP_STR_CMD_CODE_TIME_24,   CP_STR_CMD_CODE_HHMM_12,    CP_STR_CMD_CODE_HHMM_24,
    CP_STR_CMD_CODE_EXIT_CODE, CP_STR_CMD_CODE_LOGINNAME, CP_STR_CMD_CODE_VERSION,    CP_STR_CMD_CODE_LEVEL,
    CP_STR_CMD_CODE_PUSHD,     CP_STR_CMD_CODE_XDRIVE,    CP_STR_CMD_CODE_BACKSPACE,  CP_STR_CMD_CODE_ESCAPE,
};

/** The line of AUTOEXEC.BAT that is SET PROMPT=, or -1. */
static long set_prompt(const config_text *text)
{
    for(size_t i = 0; i < text->count; i++)
    {
        const char *line = text->lines[i];

        while(*line == ' ' || *line == '\t' || *line == '@') line++;

        if(!dos64_strnicmp(line, "SET", 3) && (line[3] == ' ' || line[3] == '\t'))
        {
            line += 4;

            while(*line == ' ' || *line == '\t') line++;

            if(!dos64_strnicmp(line, "PROMPT", 6) && line[6] == '=') return (long)i;
        }
    }

    return -1;
}

/// The prompt.

static void fill_prompt_field(cp_command_state *state)
{
    snprintf(state->shown_prompt, sizeof(state->shown_prompt), "%.79s", state->prompt);

    sap_field *field = &state->prompt_field;

    memset(field, 0, sizeof(*field));
    snprintf(field->text, sizeof(field->text), "%s", state->shown_prompt);
    field->length = (int)strlen(field->text);
    field->cursor = field->length;
    field->max    = 79;  // sap_field's text holds 80 bytes; longer prompts keep their unedited value.
}

/** The day of the week, from 0 for Sunday, by Sakamoto's method. */
static unsigned weekday(unsigned year, unsigned month, unsigned day)
{
    static const unsigned offsets[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};

    if(month < 1 || month > 12) return 0;

    if(month < 3) year--;

    return (year + year / 4 - year / 100 + year / 400 + offsets[month - 1] + day) % 7;
}

static bool other_directory(void *context, int drive, char *out, size_t size)
{
    (void)context;

    if(dos64_getcwd(drive + 1, out, size) < 0) snprintf(out, size, "%c:\\", 'A' + drive);

    return true;
}

/** The short date in the country's form, as COMMAND.COM's $d shows it. */
static void short_date(const dos64_time *t, char *out, size_t size)
{
    dos64_country_info info;
    char               separator = '-';
    unsigned           form      = DOS64_DATE_MDY;

    if(dos64_get_country(0, 0, &info) >= 0)
    {
        form = info.info.date_format;

        if(info.info.date_separator[0]) separator = info.info.date_separator[0];
    }

    if(form == DOS64_DATE_YMD)
        snprintf(out, size, "%02u%c%02u%c%02u", t->year % 100, separator, t->month, separator, t->day);
    else if(form == DOS64_DATE_DMY)
        snprintf(out, size, "%2u%c%02u%c%02u", t->day, separator, t->month, separator, t->year % 100);
    else
        snprintf(out, size, "%2u%c%02u%c%02u", t->month, separator, t->day, separator, t->year % 100);
}

void cp_command_preview(cp_command_state *state)
{
    char        directory[260], date[16], shown[512], prompt[sizeof(state->prompt)];
    dos64_time  t       = {0};
    unsigned    version = 0;
    int         drive   = (int)dos64_get_drive();
    const char *typed   = state->prompt[0] ? state->prompt : drive < 2 ? "$n$g" : "$p$g";
    size_t      n       = 0;

    memset(state->preview, 0, sizeof(state->preview));
    state->preview_escaped = false;

    // Back quotes only keep variables for later.
    for(const char *p = typed; *p && n + 1 < sizeof(prompt); p++)
        if(*p != '`') prompt[n++] = *p;

    prompt[n] = 0;
    dos64_get_time(&t);
    dos64_version(&version);
    other_directory(NULL, drive, directory, sizeof(directory));
    short_date(&t, date, sizeof(date));

    shell_prompt_values v      = {.drive        = drive,
                                  .directory    = directory,
                                  .short_date   = date,
                                  .year         = t.year,
                                  .month        = t.month,
                                  .day          = t.day,
                                  .weekday      = weekday(t.year, t.month, t.day),
                                  .hour         = t.hour,
                                  .minute       = t.minute,
                                  .second       = t.second,
                                  .user         = NULL,  // Sapphire programs get no environment: $U shows nothing.
                                  .version      = version,
                                  .directory_of = other_directory};
    size_t              length = shell_prompt_format(prompt, &v, shown, sizeof(shown));

    // The preview as the console shows it without ANSI.SYS: escape sequences out, the cursor's place marked.
    int r = 0, x = 0;

    for(size_t i = 0; i < length && r < CP_CMD_PREVIEW_L; i++)
    {
        char ch = shown[i];

        if(ch == '\x1B' && i + 1 < length && shown[i + 1] == '[')
        {
            size_t end = i + 2;

            while(end < length && !(shown[end] >= '@' && shown[end] <= '~')) end++;

            state->preview_escaped = true;
            i                      = end;
        }
        else if(ch == '\n')
        {
            r++;
            x = 0;
        }
        else if(ch == '\r')
            x = 0;
        else if(ch == '\b')
            x = x ? x - 1 : 0;
        else if(x < CP_CMD_PREVIEW_W)
            state->preview[r][x++] = ch;
    }

    if(r < CP_CMD_PREVIEW_L && x < CP_CMD_PREVIEW_W) state->preview[r][x] = '_';
}

/// COMMAND.INI's directives.

static void label(cp_command_state *state, unsigned i)
{
    const shell_directive *d = state->directives[i];
    const char *shown = state->values[i][0] ? state->values[i] : d->default_value ? "" : CP_STR(CP_STR_CMD_ITS_OWN);

    snprintf(state->lines[i], sizeof(state->lines[0]), "%c %s = %s", state->sections[i] ? '*' : ' ', d->name, shown);
}

static void rebuild_list_text(cp_command_state *state)
{
    char *p = state->list_text;

    for(unsigned i = 0; i < state->count; i++)
    {
        size_t len = strlen(state->lines[i]);

        memcpy(p, state->lines[i], len);
        p += len;

        if(i + 1 < state->count) *p++ = '\n';
    }

    *p = 0;
}

static void read_directives(cp_command_state *state)
{
    // The global section: [COMMAND], 4DOS's [4DOS], or the lines before any section.
    static const char *const sections[] = {"COMMAND", "4DOS", ""};

    state->count = 0;

    for(size_t k = 0; k < shell_directive_count && state->count < CP_CMD_DIRECTIVES; k++)
    {
        const shell_directive *d = &shell_directives[k];
        unsigned               i = state->count;

        if(d->kind == SHELL_DIRECTIVE_IGNORED) continue;

        state->directives[state->count++] = d;
        state->sections[i]                = NULL;

        for(size_t s = 0; s < 3 && !state->sections[i]; s++)
            if(config_ini_value(&state->command_ini.original, sections[s], d->name, state->values[i],
                                sizeof(state->values[0])))
                state->sections[i] = sections[s];

        if(!state->sections[i])
            snprintf(state->values[i], sizeof(state->values[0]), "%s", d->default_value ? d->default_value : "");

        snprintf(state->was[i], sizeof(state->was[0]), "%s", state->values[i]);
        label(state, i);
    }

    rebuild_list_text(state);
}

void cp_command_read_settings(cp_command_state *state)
{
    const config_text *autoexec = &state->autoexec.original;
    long               line     = config_find_command(autoexec, "PROMPT");
    const char        *text     = NULL;

    state->prompt[0] = 0;

    // PROMPT text, or SET PROMPT=text: what follows.
    if(line >= 0)
    {
        text = autoexec->lines[line];

        while(*text == ' ' || *text == '\t' || *text == '@') text++;

        text += 6;

        if(*text == ' ' || *text == '\t') text++;
    }
    else if((line = set_prompt(autoexec)) >= 0)
        text = strchr(autoexec->lines[line], '=') + 1;

    if(text) snprintf(state->prompt, sizeof(state->prompt), "%s", text);

    snprintf(state->was_prompt, sizeof(state->was_prompt), "%s", state->prompt);

    fill_prompt_field(state);

    state->code_selected       = 0;
    state->codes_list.top      = 0;
    state->codes_list.selected = 0;

    read_directives(state);

    state->selected      = state->count ? 0 : -1;
    state->list.top      = 0;
    state->list.selected = state->selected;
}

/// The files.

bool cp_command_open_files(cp_command_state *state, const char *autoexec, const char *autoexec_backup,
                           const char *config, const char *config_backup, const char *directory)
{
    cp_command_close(state);

    snprintf(state->directory, sizeof(state->directory), "%s", directory);

    bool autoexec_ok = cp_settings_text_open(&state->autoexec, autoexec, autoexec_backup);
    bool config_ok   = cp_settings_text_open(&state->config, config, config_backup);

    return autoexec_ok && config_ok;
}

bool cp_command_open_ini(cp_command_state *state, const char *ini, const char *ini_backup)
{ return cp_settings_text_open(&state->command_ini, ini, ini_backup); }

void cp_command_ini_path(cp_command_state *state, char boot, char *path, size_t path_size, char *backup,
                         size_t backup_size)
{
    snprintf(path, path_size, "%c:\\COMMAND.INI", boot);
    snprintf(backup, backup_size, "%c:\\COMMAND.BAK", boot);

    // Beside the shell CONFIG.SYS starts, when COMMAND.INI is there, as CONFIGURE finds it through COMSPEC.
    char shell[256];

    if(!config_directive_value(&state->config.original, "SHELL", shell, sizeof(shell))) return;

    char *end = strpbrk(shell, " \t");

    if(end) *end = 0;

    char *slash = strrchr(shell, '\\');

    if(!slash) return;

    char beside[300];

    snprintf(beside, sizeof(beside), "%.*sCOMMAND.INI", (int)(slash - shell + 1), shell);

    if(dos64_get_info(beside, &(dos64_file_info){0}) >= 0)
    {
        snprintf(path, path_size, "%s", beside);
        snprintf(backup, backup_size, "%.*sCOMMAND.BAK", (int)(slash - shell + 1), shell);
    }
}

void cp_command_close(cp_command_state *state)
{
    cp_settings_text_close(&state->autoexec);
    cp_settings_text_close(&state->config);
    cp_settings_text_close(&state->command_ini);
    memset(state, 0, sizeof(*state));
}

void cp_command_open(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    char boot = 'C';

    const dos64_pib *pib     = dos64_get_pib();
    const char      *program = pib ? pib->program : NULL;

    if(program && isalpha((unsigned char)program[0]) && program[1] == ':') boot = program[0];

    char directory[300], autoexec[300], autoexec_backup[300], config[300], config_backup[300], ini[300],
        ini_backup[300];

    snprintf(directory, sizeof(directory), "%c:\\DOS64", boot);
    snprintf(autoexec, sizeof(autoexec), "%c:\\AUTOEXEC.BAT", boot);
    snprintf(autoexec_backup, sizeof(autoexec_backup), "%c:\\AUTOEXEC.BAK", boot);
    snprintf(config, sizeof(config), "%c:\\CONFIG.SYS", boot);
    snprintf(config_backup, sizeof(config_backup), "%c:\\CONFIG.BAK", boot);

    if(!cp_command_open_files(&command_state, autoexec, autoexec_backup, config, config_backup, directory)) return;

    cp_command_ini_path(&command_state, boot, ini, sizeof(ini), ini_backup, sizeof(ini_backup));

    if(!cp_command_open_ini(&command_state, ini, ini_backup)) return;

    cp_command_read_settings(&command_state);
}

/// The tabs.

int cp_command_build(sap_handle *h, const cpanel_category *cat, int tab, sap_object *objs, int cap)
{
    (void)h;

    cp_command_state *state = &command_state;
    int               y     = CP_BODY_Y(cat);

    if(tab == CP_CMD_TAB_PROMPT)
    {
        static const int lines[] = {CP_STR_CMD_LINE1, CP_STR_CMD_LINE2, CP_STR_CMD_LINE3, CP_STR_CMD_LINE4};

        if(cap < 15) return -1;

        for(unsigned i = 0; i < 4; i++)
            cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + (int)i * 18, 460, 16, CP_STR(lines[i]), 0, 0);

        cp_command_preview(state);
        fill_prompt_field(state);

        cpanel_set_object(&objs[4], SAP_OBJ_TEXT, 0, y + 76, 80, 22, CP_STR(CP_STR_CMD_PROMPT_LABEL), 0, 0);
        cpanel_set_object(&objs[5], SAP_OBJ_FIELD, 90, y + 74, 370, 24, NULL, (uintptr_t)&state->prompt_field,
                          SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);
        cpanel_set_object(&objs[6], SAP_OBJ_TEXT, 0, y + 104, 80, 22, CP_STR(CP_STR_CMD_PREVIEW_LABEL), 0, 0);

        for(int i = 0; i < CP_CMD_PREVIEW_L; i++)
            cpanel_set_object(&objs[7 + i], SAP_OBJ_TEXT, 90, y + 102 + i * 13, 370, 13, state->preview[i], 0, 0);

        cpanel_set_object(&objs[10], SAP_OBJ_TEXT, 90, y + 144, 370, 13,
                          state->preview_escaped ? CP_STR(CP_STR_CMD_PREVIEW_NOTE) : "", 0, 0);
        cpanel_set_object(&objs[11], SAP_OBJ_TEXT, 0, y + 162, 80, 22, CP_STR(CP_STR_CMD_CODES_LABEL), 0, 0);

        // The codes' texts, joined with \n for the list.
        char *p = state->codes_text;

        for(int i = 0; i < CP_CMD_CODES; i++)
        {
            const char *text = CP_STR(code_ids[i]);
            size_t      len  = strlen(text);

            memcpy(p, text, len);
            p += len;

            if(i + 1 < CP_CMD_CODES) *p++ = '\n';
        }

        *p = 0;

        cpanel_set_object(&objs[12], SAP_OBJ_LIST, 90, y + 160, 280, 94, state->codes_text,
                          (uintptr_t)&state->codes_list, SAP_OBJ_FLAG_SELECTABLE);
        /* "Add code" needs more than the standard width, and "Refresh" under it takes the same (D437). */
        cpanel_set_object(&objs[13], SAP_OBJ_BUTTON, 380, y + 160, CP_BUTTON_FIT(8), CP_BUTTON_H,
                          CP_STR(CP_STR_CMD_ADD_CODE), CP_CMD_BASE, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);
        cpanel_set_object(&objs[14], SAP_OBJ_BUTTON, 380, y + 186, CP_BUTTON_FIT(8), CP_BUTTON_H,
                          CP_STR(CP_STR_CMD_REFRESH), CP_CMD_BASE + 1, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);

        return 15;
    }

    static const int lines[] = {CP_STR_CMD_DIR_LINE1, CP_STR_CMD_DIR_LINE2, CP_STR_CMD_DIR_LINE3, CP_STR_CMD_DIR_LINE4};

    if(cap < 7) return -1;

    for(unsigned i = 0; i < 4; i++)
        cpanel_set_object(&objs[i], SAP_OBJ_TEXT, 0, y + (int)i * 18, 460, 16, CP_STR(lines[i]), 0, 0);

    cpanel_set_object(&objs[4], SAP_OBJ_TEXT, 0, y + 76, 200, 22, CP_STR(CP_STR_CMD_DIR_LABEL), 0, 0);
    cpanel_set_object(&objs[5], SAP_OBJ_BUTTON, 388, y + 76, CP_BUTTON_W, CP_BUTTON_H, CP_STR(CP_STR_BTN_CHANGE),
                      CP_CMD_BASE, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);
    /* The list ends 4 pixels above the button row, wherever the category's height puts it (D437). */
    cpanel_set_object(&objs[6], SAP_OBJ_LIST, 0, y + 102, 460, CP_BODY_BOTTOM(cat) - (y + 102), state->list_text,
                      (uintptr_t)&state->list, SAP_OBJ_FLAG_SELECTABLE);

    return 7;
}

void cp_command_sync(sap_handle *h, const cpanel_category *cat, int tab, const sap_object *objs, int count)
{
    (void)h;
    (void)cat;

    cp_command_state *state = &command_state;

    if(tab == CP_CMD_TAB_PROMPT)
    {
        for(int i = 0; i < count; i++)
        {
            if(objs[i].kind == SAP_OBJ_FIELD && objs[i].value == (uintptr_t)&state->prompt_field)
            {
                const sap_field *field = (const sap_field *)objs[i].value;

                // Only what was edited replaces the prompt: an untouched long one keeps its full value.
                if(strcmp(field->text, state->shown_prompt))
                {
                    snprintf(state->shown_prompt, sizeof(state->shown_prompt), "%s", field->text);
                    snprintf(state->prompt, sizeof(state->prompt), "%s", field->text);
                }

                break;
            }
        }

        state->code_selected = state->codes_list.selected;

        return;
    }

    state->selected = state->list.selected;
}

/// The directive change dialog.

/** The working value follows the editor: the choice list's selection or the field's text. */
static void change_sync(cp_command_state *state)
{
    const shell_directive *d = state->directives[state->editing];

    if(d->choice_count)
    {
        int sel = state->choice_list.selected;

        if(sel >= 0 && (unsigned)sel < d->choice_count && (unsigned)sel < CP_CMD_CHOICES)
            snprintf(state->edit, sizeof(state->edit), "%s", d->choices[sel].value);
    }
    else
        snprintf(state->edit, sizeof(state->edit), "%s", state->field.text);
}

bool cp_command_change_begin(cp_command_state *state, unsigned i)
{
    const shell_directive *d = state->directives[i];

    if(!d->choice_count && strlen(state->values[i]) >= sizeof(state->field.text)) return false;

    state->editing = i;

    snprintf(state->edit, sizeof(state->edit), "%s", state->values[i]);

    memset(&state->field, 0, sizeof(state->field));
    snprintf(state->field.text, sizeof(state->field.text), "%s", state->edit);
    state->field.length = (int)strlen(state->field.text);
    state->field.cursor = state->field.length;
    state->field.max    = (int)sizeof(state->field.text) - 1;

    if(d->choice_count)
    {
        unsigned n = d->choice_count < CP_CMD_CHOICES ? d->choice_count : CP_CMD_CHOICES;
        char    *p = state->choice_text;

        for(unsigned k = 0; k < n; k++)
        {
            snprintf(state->choice_lines[k], sizeof(state->choice_lines[0]), "%s", d->choices[k].value);

            size_t len = strlen(state->choice_lines[k]);

            memcpy(p, state->choice_lines[k], len);
            p += len;

            if(k + 1 < n) *p++ = '\n';
        }

        *p = 0;

        int chosen = 0;

        for(unsigned k = 0; k < n; k++)
            if(!dos64_stricmp(d->choices[k].value, state->values[i])) chosen = (int)k;

        state->choice_list.selected   = n ? chosen : -1;
        state->choice_list.top        = chosen > 2 ? chosen - 2 : 0;
        state->choice_list.paint      = NULL;
        state->choice_list.paint_data = NULL;
    }

    return true;
}

int cp_command_build_change(cp_command_state *state, sap_object *objs, int cap)
{
    const shell_directive *d = state->directives[state->editing];

    if(cap < 8) return -1;

    const char *default_text = d->default_value ? (*d->default_value ? d->default_value : CP_STR(CP_STR_NOTHING))
                                                : CP_STR(CP_STR_CMD_DEFAULT_THE_TEXT);

    /* The line is a label, whose & marks a letter: the default's own &, as ParameterChar's, is doubled to show. */
    char   escaped[128];
    size_t used = 0;

    for(const char *c = default_text; *c && used + 2 < sizeof(escaped); c++)
    {
        if(*c == '&') escaped[used++] = '&';
        escaped[used++] = *c;
    }

    escaped[used] = 0;

    snprintf(state->default_line, sizeof(state->default_line), CP_STR(CP_STR_DEFAULT_LINE), escaped);

    cpanel_set_object(&objs[0], SAP_OBJ_BOX, 0, 0, 480, 340, d->name, 0, 0);
    cpanel_set_object(&objs[1], SAP_OBJ_TEXT, 0, 8, 460, 18, state->default_line, 0, 0);
    cpanel_set_object(&objs[2], SAP_OBJ_TEXT, 0, 34, 80, 22, CP_STR(CP_STR_VALUE_LABEL), 0, 0);

    if(d->choice_count)
        cpanel_set_object(&objs[3], SAP_OBJ_LIST, 90, 32, 370, 240, state->choice_text, (uintptr_t)&state->choice_list,
                          SAP_OBJ_FLAG_SELECTABLE);
    else
        cpanel_set_object(&objs[3], SAP_OBJ_FIELD, 90, 32, 370, 24, NULL, (uintptr_t)&state->field,
                          SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EDITABLE);

    /* The button row sits at the bottom right as ViewMAX 2 puts a dialog's buttons (D433): Cancel
     *  before OK, the row ending with the value's control above it, at 460. The buttons have the
     *  standard size (D437), the first one the width its label needs. */
    cpanel_set_object(&objs[4], SAP_OBJ_BUTTON, 16, 284, CP_BUTTON_FIT(12), CP_BUTTON_H,
                      CP_STR(CP_STR_BTN_WHAT_IT_DOES), CP_DLG_WHAT, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);
    cpanel_set_object(&objs[5], SAP_OBJ_BUTTON, 16 + CP_BUTTON_FIT(12) + CP_BUTTON_GAP, 284, CP_BUTTON_W, CP_BUTTON_H,
                      CP_STR(CP_STR_BTN_DEFAULT), CP_DLG_DEFAULT, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);
    cpanel_set_object(&objs[6], SAP_OBJ_BUTTON, 460 - 2 * CP_BUTTON_W - CP_BUTTON_GAP, 284, CP_BUTTON_W, CP_BUTTON_H,
                      CP_STR(CP_STR_BTN_CANCEL), CP_DLG_CANCEL, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_EXIT);
    cpanel_set_object(&objs[7], SAP_OBJ_BUTTON, 460 - CP_BUTTON_W, 284, CP_BUTTON_W, CP_BUTTON_H, CP_STR(CP_STR_BTN_OK),
                      CP_DLG_OK, SAP_OBJ_FLAG_SELECTABLE | SAP_OBJ_FLAG_DEFAULT | SAP_OBJ_FLAG_EXIT);

    return 8;
}

void cp_command_change_default(cp_command_state *state)
{
    const shell_directive *d   = state->directives[state->editing];
    const char            *def = d->default_value ? d->default_value : "";

    snprintf(state->edit, sizeof(state->edit), "%s", def);

    if(d->choice_count)
    {
        state->choice_list.selected = -1;

        for(unsigned k = 0; k < d->choice_count && k < CP_CMD_CHOICES; k++)
            if(!dos64_stricmp(d->choices[k].value, def)) state->choice_list.selected = (int)k;

        if(state->choice_list.selected > 4)
            state->choice_list.top = state->choice_list.selected - 4;
        else if(state->choice_list.selected >= 0)
            state->choice_list.top = 0;
    }
    else
    {
        snprintf(state->field.text, sizeof(state->field.text), "%s", def);
        state->field.length = (int)strlen(state->field.text);
        state->field.cursor = state->field.length;
    }
}

void cp_command_change_commit(cp_command_state *state)
{
    snprintf(state->values[state->editing], sizeof(state->values[0]), "%s", state->edit);
    label(state, state->editing);
    rebuild_list_text(state);
}

bool cp_command_change_accept(cp_command_state *state)
{
    const shell_directive *d = state->directives[state->editing];

    // A choice comes from the list and is always one; a typed value is checked as the directive takes it.
    if(!d->choice_count)
    {
        shell_directive_value v;

        if(!shell_directive_parse(d, state->edit, &v))
        {
            if(d->kind == SHELL_DIRECTIVE_NUMBER)
                snprintf(state->alert, sizeof(state->alert), CP_STR(CP_STR_CMD_VALID_NUMBER), d->name, d->low, d->high);
            else if(d->kind == SHELL_DIRECTIVE_SEPARATOR)
                snprintf(state->alert, sizeof(state->alert), CP_STR(CP_STR_CMD_VALID_SEPARATOR), d->name);
            else
                snprintf(state->alert, sizeof(state->alert), CP_STR(CP_STR_CMD_VALID_CHAR), d->name);

            return false;
        }
    }

    cp_command_change_commit(state);

    return true;
}

void cp_command_help_text(cp_command_state *state)
{
    const shell_directive *d = state->directives[state->editing];

    snprintf(state->alert, sizeof(state->alert), "%s", d->help ? d->help : "");

    if(d->choice_count)
    {
        int sel = state->choice_list.selected;

        if(sel >= 0 && (unsigned)sel < d->choice_count && (unsigned)sel < CP_CMD_CHOICES && d->choices[sel].help &&
           *d->choices[sel].help)
        {
            size_t used = strlen(state->alert);

            snprintf(state->alert + used, sizeof(state->alert) - used, "\n\n%s", d->choices[sel].help);
        }
    }
}

/** The dialog that changes one directive: its choices or a field, What it does, Default, OK and Cancel. */
static void change_dialog(sap_handle *h, cp_command_state *state, unsigned i)
{
    if(!cp_command_change_begin(state, i))
    {
        sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_VALUE_TOO_LONG), CP_STR(CP_STR_BTN_OK), 0);
        return;
    }

    for(;;)
    {
        sap_object objs[8];
        int        n = cp_command_build_change(state, objs, 8);

        if(n < 0) return;

        cpanel_link_children(objs, n);

        int r = sap_dialog_run(h, &objs[0]);

        change_sync(state);

        if(r == CP_DLG_CANCEL || r == -1) return;

        if(r == CP_DLG_WHAT)
        {
            cp_command_help_text(state);
            sap_dialog_alert(h, SAP_ICON_READ, state->alert, CP_STR(CP_STR_BTN_OK), 0);
            continue;
        }

        if(r == CP_DLG_DEFAULT)
        {
            cp_command_change_default(state);
            cp_command_change_commit(state);
            return;
        }

        if(r == CP_DLG_OK)
        {
            if(cp_command_change_accept(state)) return;

            sap_dialog_alert(h, SAP_ICON_STOP, state->alert, CP_STR(CP_STR_BTN_OK), 0);
            continue;
        }

        return;
    }
}

void cp_command_command(sap_handle *h, const cpanel_category *cat, int tab, int command)
{
    (void)cat;

    cp_command_state *state = &command_state;

    if(tab == CP_CMD_TAB_PROMPT)
    {
        if(command == CP_CMD_BASE && state->code_selected >= 0 && state->code_selected < CP_CMD_CODES)
        {
            // The code, up to its first blank, appended to the prompt.
            const char *code   = CP_STR(code_ids[state->code_selected]);
            size_t      length = strcspn(code, " ");
            size_t      used   = strlen(state->prompt);

            if(used + length < sizeof(state->prompt))
                snprintf(state->prompt + used, sizeof(state->prompt) - used, "%.*s", (int)length, code);
        }

        return;  // Refresh needs nothing: the framework rebuilds, and the preview follows the field.
    }

    if(command != CP_CMD_BASE) return;

    if(state->selected < 0 || (unsigned)state->selected >= state->count)
    {
        sap_dialog_alert(h, SAP_ICON_STOP, CP_STR(CP_STR_CMD_NO_SELECTION), CP_STR(CP_STR_BTN_OK), 0);
        return;
    }

    change_dialog(h, state, (unsigned)state->selected);
}

/// Writing.

static void apply_directives(cp_command_state *state)
{
    for(unsigned i = 0; i < state->count; i++)
    {
        const shell_directive *d = state->directives[i];

        if(!strcmp(state->values[i], state->was[i])) continue;

        if(d->default_value ? !dos64_stricmp(state->values[i], d->default_value) : !state->values[i][0])
        {
            if(state->sections[i]) config_ini_remove(&state->command_ini.text, state->sections[i], d->name);
        }
        else
            config_ini_set(&state->command_ini.text, state->sections[i] ? state->sections[i] : "COMMAND", d->name,
                           state->values[i]);
    }
}

static void apply_prompt(cp_command_state *state)
{
    if(!strcmp(state->prompt, state->was_prompt)) return;

    config_text *autoexec = &state->autoexec.text;
    long         line     = set_prompt(autoexec);
    char         text[160];

    snprintf(text, sizeof(text), "PROMPT %s", state->prompt);

    // SET PROMPT= gives its place to PROMPT, when no PROMPT line has one.
    if(line >= 0 && state->prompt[0] && config_find_command(autoexec, "PROMPT") < 0)
        config_text_replace(autoexec, (size_t)line, text);

    while((line = set_prompt(autoexec)) >= 0) config_text_remove(autoexec, (size_t)line, (size_t)line + 1);

    if(!state->prompt[0])
        config_remove_command(autoexec, "PROMPT");
    else
        config_set_command(autoexec, "PROMPT", text);
}

int cp_command_apply(sap_handle *h, const cpanel_category *cat)
{
    (void)h;
    (void)cat;

    cp_command_state *state = &command_state;

    apply_directives(state);
    apply_prompt(state);

    if(!cp_settings_text_write(&state->command_ini)) return -1;
    if(!cp_settings_text_write(&state->autoexec)) return -1;

    return 0;
}
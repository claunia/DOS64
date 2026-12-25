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
 * @file command.h
 * @brief COMMAND.COM, the 4DOS-compatible shell of DOS64: what its parts share.
 *
 * Written for DOS64 from 4DOS's documentation and behaviour; the 4DOS sources are only read, for its commands and
 * switches (decision D032). The line parser, redirection and variable expansion are lib/shell's.
 */

#ifndef DOS64_COMMAND_COMMAND_H
#define DOS64_COMMAND_COMMAND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <dos64.h>
#include <shell/edit.h>
#include <shell/parse.h>
#include <shell/ranges.h>
#include <shell/select.h>

#define LINE_MAX_BYTES 4096
#define PATH_BYTES     260

/** EditMode: what each line starts in; the Init ones keep what the last line ended in. */
enum
{
    EDIT_OVERSTRIKE,
    EDIT_INSERT,
    EDIT_INIT_OVERSTRIKE,
    EDIT_INIT_INSERT
};

/** What the shell knows while it runs. */
typedef struct
{
    shell_syntax  syntax;
    int           exit_code;      ///< %?: of the last program.
    int           internal_code;  ///< %_?: of the last internal command.
    bool          exiting;        ///< EXIT was given.
    bool          permanent;      ///< /P: EXIT does not end this shell.
    unsigned      eval_min;       ///< The fewest decimals @EVAL shows.
    unsigned      eval_max;       ///< The most decimals @EVAL shows.
    int           ending;         ///< %??: how the last program ended (dos64_ending).
    int           system_error;   ///< %_syserr: the last error the system gave.
    char          boot_drive;     ///< %_boot.
    bool          in_pipe;        ///< Reading from a pipe.
    volatile bool interrupted;    ///< Ctrl-C or Ctrl-Break was pressed: what runs stops.
    volatile bool aborted;        ///< A critical error was answered Abort: the command stops, saying nothing more.
    char          start_directory[PATH_BYTES];   ///< %_startpath.
    char          command_line[LINE_MAX_BYTES];  ///< %_cmdline: the line being run.

    // COMMAND.INI's settings.
    char     ini_name[PATH_BYTES];                 ///< The COMMAND.INI read, for %_ininame.
    char     autoexec_path[PATH_BYTES];            ///< AutoExecPath, or /P:file.
    char     autoexec_parameters[LINE_MAX_BYTES];  ///< AutoExecParms.
    char     start_path[PATH_BYTES];               ///< 4StartPath: where COMSTART and COMEXIT are.
    char     color_dir[LINE_MAX_BYTES];            ///< ColorDir.
    char     description_name[64];                 ///< DescriptionName.
    bool     batch_echo;                           ///< BatchEcho: batch files echo until ECHO OFF.
    bool     no_clobber;                           ///< NoClobber: > does not overwrite.
    bool     critical_fail;                        ///< CritFail or /F: critical errors fail without asking.
    bool     critical_quiet;                       ///< A function asks about a drive: its errors fail unasked.
    bool     append_to_directories;                ///< AppendToDir: completion puts \ after directories.
    bool     complete_hidden;                      ///< CompleteHidden.
    bool     descriptions;                         ///< Descriptions: commands keep DESCRIPT.ION.
    bool     history_wrap, history_copy, history_move;
    bool     pause_on_error;     ///< PauseOnError: errors in COMMAND.INI wait for a key.
    bool     single_step;        ///< /Y: batch files ask before each line.
    bool     lfnfor;             ///< LFNFOR: FOR gives long names, or short ones when off.
    unsigned expansion_off;      ///< SETDOS /X: bit n set turns feature n (1 to 8) off.
    bool     line_input;         ///< SETDOS /L1: lines are read whole, as COMMAND.COM did, without editing.
    bool     upper_case;         ///< SETDOS /U1.
    bool     bright_background;  ///< SETDOS /B1.
    int      ansi;               ///< SETDOS /A: 0 find out, 1 there is ANSI, 2 there is not.
    int      verbose;            ///< SETDOS /V2: batch files echo every line.
    unsigned rows;               ///< SETDOS /R: the rows to page by, or 0 for the screen's.
    char     switch_char;        ///< SETDOS /W.
    bool     log_on, history_log_on, error_log_on;
    bool     error_raised;  ///< An error was reported since the batch file line started.
    char     log_name[PATH_BYTES], history_log_name[PATH_BYTES];
    char     history_duplicates;  ///< HistDups: 'O'ff, 'F'irst or 'L'ast.
    char     decimal_char, thousands_char;
    int      edit_mode;  ///< EditMode: EDIT_*.
    unsigned history_min, history_bytes, directory_history_bytes;
    unsigned beep_frequency, beep_length;
    unsigned cursor_insert, cursor_overstrike;  ///< CursorIns and CursorOver, in percent of the cell.
} shell_state;

extern shell_state shell;

/** COMMAND.INI: the defaults, reading the file (@p path, or where it is looked for), and one directive (//name=value).
 */
void settings_defaults(void);
bool settings_read(const char *path);
bool setting_apply(const char *name, const char *value, const char *file, unsigned line);

/** SETDOS /X's features: 1 aliases, 2 nested aliases, 3 variables, 4 nested variables, 5 compound commands,
 * 6 redirection, 7 quoting, 8 the escape character. */
static inline bool expansion_enabled(int feature) { return !(shell.expansion_off & (1u << feature)); }

/** Writes a line to a log, with the date and time before it unless it is the history log. */
void log_write(bool history, const char *text);

/** Takes Ctrl-C and Ctrl-Break for the shell, which stops what it runs rather than ending. */
void breaks_install(void);

/** Looks for a Ctrl-C typed while the shell runs without using the console; true when there was one. */
bool break_check(void);

// ----- Output: to standard output or error, with LF made CR LF, as DOS files have it.

void out_write(const char *text, size_t length);
void write_text(int handle, const char *text, size_t length);
void out_print(const char *format, ...) __attribute__((format(printf, 1, 2)));
void err_print(const char *format, ...) __attribute__((format(printf, 1, 2)));

// ----- The environment, which programs get a copy of.

void        env_init(char **envp);
const char *env_get(const char *name, size_t length);
bool        env_set(const char *name, size_t length, const char *value);
const char *env_block(void);
void        env_list(void);

/** The variables as NAME=value, by index; NULL past the last. */
int         env_count(void);
const char *env_entry(int index);

/** A copy of every variable, for SETLOCAL; env_restore puts it back and frees it. */
char **env_save(int *count);
void   env_restore(char **saved, int count);

// ----- Running commands.

/** An internal variable, with its _ (%_cwd is "_cwd"), or ? and ??; false when there is none of that name. */
bool internal_variable(const char *name, size_t length, char *out, size_t size);

/** Keeps a failed system call's error for %_SYSERR; @p result, as it was. */
int64_t system_result(int64_t result);

/** Runs a line: parses it and runs its tree. The exit code of what ran last. */
int run_line(const char *line);

/** Runs a line whose variables were already expanded, such as IF's command. */
int run_expanded(const char *line);

/** Expands a command's variables into @p out; false after saying why it could not. */
bool expand_text(const char *text, char *out, size_t size);

/** The program an executable extension names for @p path (SET .TXT=LIST), in @p handler; false when none. */
bool executable_extension(const char *path, char *handler, size_t size);

/** Finds a program as 4DOS does: as given, or in the current directory then along PATH, with .COM, .EXE, .BTM, .BAT. */
bool find_program(const char *name, char *path, size_t size);

/** The prompt, from PROMPT or $P$G. */
void show_prompt(void);

/** True when drive @p drive, 0 for A:, is there: false for a letter with no drive, as a USB disk's once pulled out. */
bool drive_there(int drive);

/** Reads a command line with 4DOS's editing keys and history; false when there is no more input. */
bool read_command_line(char *out, size_t size);

/** Measures wide characters as two cells while the console shows a double-byte code page, as it does then (D056). */
void follow_console_cells(void);

/** Reads a line for a command that asks, such as DESCRIBE or INPUT: editing keys, no history; it starts as @p initial.
 */
bool read_input_line(const char *initial, char *out, size_t size);

// ----- Histories

shell_history *command_history(void);

/** Records the current directory in the directory history, before it changes. */
void directory_leaving(void);

/**
 * The history windows: a line picked, to run or (@p edit) to edit. The directory window's line changes to the
 * directory, or is the directory itself to edit.
 */
bool history_window(const char *filter, char *out, size_t size, bool *edit);
bool directory_window(char *out, size_t size, bool *edit);

// ----- Popup windows

/** The text screen's size. */
void screen_size(unsigned *columns, unsigned *rows);

/** A framed area of the screen; top, left, width and height are inside the frame. */
typedef struct
{
    unsigned  top, left, width, height;
    uint8_t   attribute;
    uint16_t *saved;  ///< What was under it.
} popup;

/** Opens @p w, saving what is under it, with @p title on its top edge. False without memory. */
bool popup_open(popup *w, const char *title, unsigned top, unsigned left, unsigned height, unsigned width,
                uint8_t attribute);
void popup_close(popup *w);
void popup_put(unsigned row, unsigned column, char c, uint8_t attribute);

/**
 * Shows @p lines in @p w, from @p selected, and lets the user move about them and pick one with Enter, as 4DOS's
 * popup windows do. The line picked, or -1 for Esc.
 */
long popup_choose(popup *w, const char *const *lines, size_t count, long selected);

// ----- Internal commands.

/** An internal command: it gets what followed its name, without the blank after it. */
typedef int (*builtin_function)(const char *arguments);

typedef struct
{
    const char      *name;
    builtin_function run;
    bool             raw;        ///< Gets its arguments unexpanded and with their redirections, as FOR does.
    bool             delimiter;  ///< Gets the delimiter after its name too, blank or not, as ECHO does.
} builtin;

const builtin *builtin_find(const char *name, size_t length);

/** The names of the internal commands, in @p names (@p max of them). How many. */
size_t builtin_names(const char **names, size_t max);

extern const builtin system_builtins[];
extern const builtin text_builtins[];
extern const builtin misc_builtins[];
extern const builtin input_builtins[];
extern const builtin draw_builtins[];
extern const builtin config_builtins[];
extern const builtin wrap_builtins[];
extern const builtin ffind_builtins[];
extern const builtin list_builtins[];

/** Whether SETDOS /I- turned off the internal command @p name. */
bool builtin_disabled(const char *name);

/** The shell is in a batch file with ON ERROR, which takes errors without their messages. */
bool batch_errors_quiet(void);

/** User-defined functions: the definition of one, and calling one; false when there is none of that name. */
const char *user_function_find(const char *name, size_t length);
bool        user_function_call(const char *name, size_t length, const char *arguments, char *out, size_t size);
bool        user_function_define(const char *name, const char *value);

/** Runs the system's HELP about @p topic (empty for its contents): HELP, and /? after a command. */
int system_help(const char *topic);

/** Runs the program at @p path, found already, with @p arguments: what it returned, as for any command. */
int run_program(const char *path, const char *arguments);

/** @TIMER: stopwatch @p number's time, h:mm:ss.hh; false for one that is not 1, 2 or 3. */
bool timer_split(int number, char *out, size_t size);

// ----- The country: how dates, times and numbers are written (country.c)

/** The current country's information, read again from the kernel; it also sets the date order functions read. */
const dos64_country_info *country(void);

/** The decimal and thousands separators: DecimalChar and ThousandsChar, or the country's when they are Auto (0). */
char decimal_separator(void);
char thousands_separator(void);

/**
 * A line COMMAND.COM read as UTF-8, in place: as it is when it is valid UTF-8, or else taken as bytes of the active
 * code page (D057). Batch files, files of aliases, functions and names, command lines and redirected input are read
 * through it; @p size is the room in @p line.
 */
void line_to_utf8(char *line, size_t size);

/** A whole text read from a file, as line_to_utf8() reads each of its lines; frees @p text and returns the new one. */
char *text_to_utf8(char *text, size_t *length);

/**
 * The name a listing shows of an entry: its long name, or its 8.3 alias when the active code page does not spell the
 * long name, which would be shown with ? and could not be typed back, while the alias finds it (D392).
 */
const char *listed_name(const dos64_find_data *data);

/**
 * The full path of @p path as listings show it, in @p out: its truename, with each name the active code page does not
 * spell given by its 8.3 alias, as listed_name() gives them; @p path itself when it has no truename.
 */
const char *listed_path(const char *path, char *out, size_t size);

/** Room for a path as listings show it: 260 characters of up to four bytes each in UTF-8. */
#define LISTED_BYTES 1040

/**
 * @p path as messages show it, in @p out: as it was given, relative or not, with each name that is there and that the
 * active code page does not spell given by its 8.3 alias; what names nothing stays as it was typed.
 */
const char *listed_given_path(const char *path, char *out, size_t size);

/**
 * @p text, UTF-8, in the active code page's bytes, for what COMMAND.COM writes to the screen's cells itself (its popup
 * windows, LIST and SELECT) rather than through the console, which converts: ? for a character the code page lacks.
 * Text that is not UTF-8 is taken as code page bytes already. @return @p out.
 */
const char *screen_text(const char *text, char *out, size_t size);

/**
 * listed_path() for a path that may not be there yet, as a copy or a new name about to be made: each name not there by
 * the alias its file system will give it, unique in its directory where that directory is there.
 */
const char *listed_made_path(const char *path, char *out, size_t size);

/**
 * A date in the country's order and separator: 12-06-26 or 06.12.2026; @p blank pads the first number with a blank
 * rather than a zero, as DIR does.
 */
void format_date(unsigned year, unsigned month, unsigned day, bool four_digit_year, bool blank, char *out, size_t size);

/** A time with the country's separator, 24 hours: 17:05, or 17:05:09 when @p seconds is not negative. */
void format_time(unsigned hour, unsigned minute, int seconds, bool blank, char *out, size_t size);

/** The date DATE asks for: mm-dd-yy, dd.mm.yy or yy-mm-dd. */
void date_pattern(char *out, size_t size);

/** Reports an error of the country and code page system calls, for @p what ("code page") @p number. */
void nls_error(int64_t status, const char *what, unsigned number);

// ----- Batch files

/** Runs a batch file; without @p call, one run from another takes its place, as DOS does. */
int      batch_run(const char *path, const char *arguments, bool call);
bool     batch_active(void);
bool     batch_echo(void);
void     batch_set_echo(bool on);
bool     batch_parameter(unsigned n, char *out, size_t size);
unsigned batch_parameter_count(void);

/** How many batch files are running, one inside another. */
int batch_depth(void);

/** The running batch file's path and the number of the line it runs, from 1; NULL and 0 outside one. */
const char *batch_name(void);
long        batch_line(void);

bool batch_has_label(const char *name);

/** A variable of the running GOSUB, which masks the environment's; NULL when there is none. */
const char *batch_variable(const char *name, size_t length);

/** Counts GOTO, QUIT, CANCEL and RETURN: a loop stops when it changes under it. */
unsigned batch_jumps(void);

extern const builtin batch_builtins[];

// ----- Conditions

/** Evaluates an IF condition; false after saying why when it is not valid. @p used: where the rest starts. */
bool     conditional_evaluate(const char *text, bool *result, size_t *used);
bool     conditional_skipping(void);
bool     conditional_command(const char *text);
unsigned conditional_depth(void);
void     conditional_unwind(unsigned to);

extern const builtin conditional_builtins[];

// ----- File selection, switches and prompts

/** The switches of a command: their letters, upper case, and the values of /A: and /I. */
typedef struct
{
    char         letters[32];
    char         attributes[16];
    bool         has_attributes;
    char         description[128];
    bool         has_description;
    shell_ranges ranges;  ///< /[s...], /[d...], /[t...] and /[!...].
    bool         has_ranges;
} switches;

/** Splits a command's arguments, taking out its switches. The arguments that are left. */
int  command_line(const char *arguments, char *storage, size_t size, char **argv, int max, switches *found);
bool has_switch(const switches *found, char letter);

/** Which files a name selects. */
typedef struct
{
    shell_attributes    attributes;  ///< /A:'s selection, when selected.
    bool                selected;
    bool                hidden;       ///< Hidden and system files too, without /A:.
    bool                directories;  ///< Directories too, without /A:.
    bool                recurse;      ///< /S: in the subdirectories too.
    bool                contents;     ///< A directory named alone means the files in it.
    const char         *description;  ///< /I: only files whose description matches these wildcards.
    const shell_ranges *ranges;       ///< Only files in these ranges, or NULL.
} file_selection;

/**
 * Takes the ranges out of a command's text, into @p ranges (@p found set when there were any), leaving the rest in
 * @p out. False after saying why a range is not valid.
 */
bool ranges_strip(const char *text, char *out, size_t size, shell_ranges *ranges, bool *found);

/** Whether a file found is in the ranges. */
bool ranges_match(const shell_ranges *ranges, const dos64_find_data *data);

/** Fills in /A:'s selection; false after saying why when it is not valid. */
bool selection_from_switches(const switches *found, file_selection *selection);

/** Called for each match with its path; false stops. */
typedef bool (*file_visit)(void *context, const char *path, const dos64_find_data *data);

/**
 * Visits what @p spec selects. How many matched. A ';' separates the names of an include list, or follows a name with
 * its password, as on DR-DOS (D239): the paths visited are without the passwords, which file_passwords puts back.
 */
long files_each(const char *spec, const file_selection *selection, file_visit visit, void *context);

/**
 * @p path, a path files_each is visiting or one in the same directories, with the passwords its name was given put
 * back, for the system calls that use it; @p path itself outside files_each. The text lasts four calls.
 */
const char *file_passwords(const char *path);

/**
 * The next part of an include list, as files_each takes it, into @p part without the passwords given after its names,
 * which file_passwords puts back from now until file_passwords_end. False at the end of the list.
 */
bool file_part(const char **at, char *part, size_t size);
void file_passwords_end(void);

/** The text of system error @p code, as @ERRTEXT gives it, or NULL for one it does not know. */
const char *error_text(int code);

/** After a system call failed through system_result: says "Invalid password" for @p path when that is why. */
bool password_refused(const char *path);

/** Says that files_each found nothing for @p name: "File not found", or "Invalid password" when that is why. */
void file_not_found(const char *name);

/** Whether the name part of @p spec is wildcards only, such as *.*. */
bool only_wildcards(const char *spec);

/** Whether @p spec, without wildcards, names a directory. */
bool names_directory(const char *spec);

/** Asks @p question and waits for one of @p choices (upper case); 0 for Esc or Ctrl-C. */
char prompt_choice(const char *question, const char *choices);

/** Pauses output by pages: pager_line after each line; false when the user quits. */
typedef struct
{
    bool     enabled;
    unsigned rows;
    unsigned lines;
} pager;

bool pager_line(pager *p);

/** @p value with thousands separators, in @p out. */
/** COLORDIR: the colour of the files one entry names, by extension or kind. */
typedef struct
{
    char    names[256];  ///< Extensions and kinds, separated by blanks.
    uint8_t attribute;
} colour_entry;

typedef struct
{
    colour_entry entries[32];
    int          count;
    int          normal;  ///< The console's colours, put back after each coloured entry; -1 without colours.
} dir_colours;

/** Reads COLORDIR, or else ColorDir: ext ... :colour; ...; none when @p disabled or output is not the console. */
void dir_colours_read(dir_colours *colours, bool disabled);

/** The colour of @p data, or -1 for the console's. */
int dir_colour_of(const dir_colours *colours, const dos64_find_data *data);

/** Compares names with runs of digits as numbers, as 4DOS sorts, or as plain text with @p ascii. */
int compare_file_names(const char *a, const char *b, bool ascii);

/** /O: the order to sort files in. */
typedef struct
{
    char keys[16];  ///< d, e, g, i, n or s; upper case reverses one. Empty for unsorted.
    bool reverse_all;
    bool ascii;  ///< Digits compared as characters, not as numbers.
    char time;   ///< The time /T chose: 'w'rite, 'c'reation or 'a'ccess.
} file_order;

/** By name, with the last write time. */
void file_order_default(file_order *order);

/** Reads /O's argument at @p p, after the O; the text after it, or NULL with an error shown. */
const char *file_order_parse(const char *p, file_order *order);

/** The time of @p data that @p order compares and shows. */
const dos64_time *file_order_time(const file_order *order, const dos64_find_data *data);

int file_order_compare(const file_order *order, const dos64_find_data *a, const char *a_description,
                       const dos64_find_data *b, const char *b_description);

/** A whole file, from malloc, or NULL; its size in @p length. */
char *file_read_all(const char *path, size_t *length);

#define TEXT_LINE_MAX 511

/** One line of a text, without its end. */
typedef struct
{
    size_t start, length;
    long   number;  ///< From 1.
} text_line;

/** Splits @p data into lines, at LF when it has any, else at CR, and every 511 characters. From malloc. */
text_line *text_lines_split(const char *data, size_t length, size_t *count);

const char *grouped_number(unsigned long long value, char *out, size_t size);
unsigned    screen_rows(void);

/** SET's list, by pages. */
void env_list_paged(pager *page);

// ----- SETLOCAL

/** Ends the SETLOCALs of batch files nested @p level deep or more, as when they end. */
void locals_end(int level);

extern const builtin environment_builtins[];

// ----- File commands

extern const builtin copy_builtins[];
extern const builtin dir_builtins[];
extern const builtin file_builtins[];

// ----- Descriptions

/** The text of a directory's description file, from malloc, or NULL when it has none. */
char *descriptions_load(const char *directory, size_t *length);

/** A file's description; false, with it empty, when it has none. */
bool description_get(const char *path, char *out, size_t size);

/** Sets a file's description, or takes it out when @p description is NULL or empty. */
bool description_set(const char *path, const char *description);

/** What COPY, MOVE, REN, DEL and RD do to descriptions, unless Descriptions is off. */
void description_copy(const char *from, const char *to);
void description_move(const char *from, const char *to);
void description_remove(const char *path);

extern const builtin description_builtins[];

// ----- Directories

extern const builtin directory_builtins[];

/** How many directories PUSHD has saved, for $+ in the prompt. */
int directory_stack_depth(void);

// ----- Aliases

/** The value of the alias @p name answers to, or NULL. */
const char *alias_find(const char *name, size_t length);

/** A copy of every alias, for SETLOCAL; aliases_restore puts it back and frees it. */
void *aliases_save(void);
void  aliases_restore(void *saved);

/** The keystroke alias of a key (its 4DOS code), and whether it runs at once (@@key); NULL when there is none. */
const char *alias_for_key(unsigned code, bool *run);

/** Sets an alias, or removes it when @p value is empty. */
bool alias_define(const char *name, const char *value);

/** How many aliases there are, and alias @p i's name and value, for DOSKEY /MACROS. */
int  alias_count(void);
void alias_at(int i, const char **name, const char **value);

extern const builtin alias_builtins[];
/** Lists the command history, oldest first, as HISTORY does. */
void                 history_show(void);

extern const builtin history_builtins[];
extern const builtin doskey_builtins[];

// ----- Loops

/** A FOR variable, which masks the environment's; NULL when there is none. */
const char *loop_variable(const char *name, size_t length);

/** A one-letter FOR variable, which comes before longer names; NULL when there is none. */
const char *loop_single(char letter);

extern const builtin loop_builtins[];

// ----- Variable functions

bool function_call(const char *name, size_t length, const char *arguments, char *out, size_t size);

/** Splits arguments at blanks, quotes grouping, into @p argv (@p max of them), in @p storage. The count. */
int split_arguments(const char *text, char *storage, size_t size, char **argv, int max, bool strip_quotes);

#endif  // DOS64_COMMAND_COMMAND_H
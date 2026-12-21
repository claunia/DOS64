// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions;
 * see <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file tuisample.c
 * @brief The sample program of the Text-Mode User Interface Guide: a
 * to-do list kept in a text file.
 *
 * TUISAMPL [/B | /MONO] [file] shows the tasks of a file, TODO.TXT
 * unless another is named, in a table, and adds, changes, marks and
 * deletes them with a menu bar, dialogs, the keyboard and the mouse.
 * Each line of the file is a task: done (X or -), priority (H, N or
 * L), due date (YYYY-MM-DD or nothing), category and text, separated
 * by bars.
 */

// tag::includes[]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64/dos64.h>
#include <tui/dos64.h>
// end::includes[]

// tag::data[]
#define MAX_TASKS 200
#define TEXT_SIZE 61
#define DATE_SIZE 11
#define NAME_SIZE 80

typedef struct
{
    char text[TEXT_SIZE];  // What is to be done.
    char due[DATE_SIZE];   // YYYY-MM-DD, or empty.
    int  priority;         // 0 high, 1 normal, 2 low.
    int  category;         // An index of categories[].
    bool done;
} task;

static const char *const priorities[] = {"High", "Normal", "Low"};
static const char *const categories[] = {"Home", "Work", "Shopping",
                                         "Health", "Other"};

#define CATEGORIES 5

static task       tasks[MAX_TASKS];
static int        task_count;
static bool       modified;
static char       file_name[NAME_SIZE] = "TODO.TXT";
static tui_screen screen;
// end::data[]

// tag::menus[]
enum
{
    CMD_NEW = 1,
    CMD_OPEN,
    CMD_SAVE,
    CMD_EXIT,
    CMD_ADD,
    CMD_CHANGE,
    CMD_DELETE,
    CMD_DONE,
    CMD_SHOW_DONE,
    CMD_SORT,
    CMD_KEYS,
    CMD_ABOUT
};

static tui_menu_item file_items[] = {
    {    "&New", NULL,  CMD_NEW,                  0},
    {"&Open...", "F3", CMD_OPEN,                  0},
    {   "&Save", "F2", CMD_SAVE,                  0},
    {        "", NULL,        0, TUI_ITEM_SEPARATOR},
    {   "E&xit", NULL, CMD_EXIT,                  0},
};

static tui_menu_item edit_items[] = {
    {   "&Add...",   "Ins",    CMD_ADD,                  0},
    {"&Change...", "Enter", CMD_CHANGE,                  0},
    {   "&Delete",   "Del", CMD_DELETE,                  0},
    {          "",    NULL,          0, TUI_ITEM_SEPARATOR},
    {"&Mark Done", "Space",   CMD_DONE,                  0},
};

static tui_menu_item view_items[] = {
    { "Show &Done Tasks", NULL, CMD_SHOW_DONE, 0},
    {"&Sort by Due Date", NULL,      CMD_SORT, 0},
};

static tui_menu_item help_items[] = {
    {    "&Keys", "F1",  CMD_KEYS, 0},
    {"&About...", NULL, CMD_ABOUT, 0},
};

static tui_menu menus[] = {
    {"&File", file_items, 5},
    {"&Edit", edit_items, 5},
    {"&View", view_items, 2},
    {"&Help", help_items, 2},
};

static tui_menu_bar bar = {menus, 4, 0};
// end::menus[]

// tag::table[]
static bool show_done = true;    // View: Show Done Tasks.
static bool by_due;              // View: Sort by Due Date.
static int  shown[MAX_TASKS];    // The tasks in the table's order.
static char done_mark[3] = " ";  // The check mark of a done task.

static const tui_column columns[] = {
    {    "Done",  4, false},
    {"Priority",  8, false},
    {     "Due", 10, false},
    {"Category",  8, false},
    {    "Task",  0, false},
};

static const char *cell(void *context, unsigned row, unsigned column)
{
    const task *t = &tasks[shown[row]];

    (void)context;

    switch(column)
    {
        case 0:
            return t->done ? done_mark : "";
        case 1:
            return priorities[t->priority];
        case 2:
            return t->due;
        case 3:
            return categories[t->category];
        default:
            return t->text;
    }
}

static tui_table table = {.columns      = columns,
                          .column_count = 5,
                          .cell         = cell,
                          .headings     = true};
// end::table[]

// tag::order[]
/** Tasks with a date first, earliest first, then by priority. */
static int by_date(const void *a, const void *b)
{
    int         i = *(const int *)a, j = *(const int *)b;
    const task *x = &tasks[i], *y = &tasks[j];
    int         c;

    if(!x->due[0] != !y->due[0]) return x->due[0] ? -1 : 1;

    c = strcmp(x->due, y->due);

    if(!c) c = x->priority - y->priority;

    return c ? c : i - j;
}

/** Fills the table again, selecting task @p keep if it is shown. */
static void list_tasks(int keep)
{
    int rows = 0;

    for(int i = 0; i < task_count; i++)
        if(show_done || !tasks[i].done) shown[rows++] = i;

    if(by_due) qsort(shown, (size_t)rows, sizeof(int), by_date);

    table.rows = (unsigned)rows;

    for(int r = 0; r < rows; r++)
        if(shown[r] == keep) table.selected = r;
}

/** The task selected, or -1 when the table is empty. */
static int current(void)
{ return table.rows ? shown[table.selected] : -1; }

// end::order[]

// tag::draw[]
typedef struct
{
    const char *text;
    uint16_t    key;
} status_key;

static const status_key keys[] = {
    {     "F1=Help",     TUI_KEY_F1},
    {     "Ins=Add", TUI_KEY_INSERT},
    {"Enter=Change",           '\r'},
    {  "Del=Delete", TUI_KEY_DELETE},
    {  "Space=Done",            ' '},
    {     "F2=Save", TUI_KEY_F1 + 1},
    {   "Alt=Menus",    TUI_KEY_ALT},
};

#define STATUS_KEYS 7

/** Where the table goes: inside the window, under the menu bar. */
static tui_rect table_area(void)
{
    int rows = (int)screen.rows, columns = (int)screen.columns;

    return (tui_rect){2, 1, rows - 4, columns - 2};
}

static void draw(void)
{
    const tui_theme *t      = screen.theme;
    tui_rect         area   = table_area();
    tui_rect         window = {1, 0, area.rows + 2, area.columns + 2};
    const char      *title  = file_name[0] ? file_name : "Untitled";
    char             status[120] = "";

    tui_fill(&screen, window, ' ', t->list);
    tui_frame(&screen, window, t->list, false, title, t->list);
    tui_menu_bar_draw(&screen, &bar, -1, false);
    tui_table_draw(&screen, area, &table, true);

    if(!table.rows)
        tui_text(&screen, area.row + 2, area.column + 2, area.columns - 4,
                 "There are no tasks: press Ins to add one.", t->list,
                 false);

    for(int i = 0; i < STATUS_KEYS; i++)
    {
        if(i) strcat(status, "  ");

        strcat(status, keys[i].text);
    }

    tui_status(&screen, status);
}

// end::draw[]

// tag::progress[]
#define PACE 40  // Milliseconds a step, so that the window is seen.

static struct
{
    tui_control controls[2];
    tui_dialog  dialog;
    uint16_t   *saved;
} progress;

static void progress_open(const char *title, const char *text,
                          uint64_t maximum)
{
    progress.controls[0] = (tui_control){
        .kind = TUI_LABEL, .row = 1, .column = 2, .label = text};
    progress.controls[1] = (tui_control){.kind    = TUI_PROGRESS,
                                         .row     = 3,
                                         .column  = 2,
                                         .width   = 36,
                                         .maximum = maximum};
    progress.dialog      = (tui_dialog){.title    = title,
                                        .row      = -1,
                                        .column   = -1,
                                        .rows     = 7,
                                        .columns  = 42,
                                        .controls = progress.controls,
                                        .count    = 2,
                                        .focus    = -1};
    progress.saved       = tui_dialog_show(&screen, &progress.dialog);
}

static void progress_step(uint64_t value)
{
    progress.controls[1].value = value;
    tui_dialog_draw(&screen, &progress.dialog);
    tui_flush(&screen);
    dos64_sleep(PACE);
}

static void progress_close(void)
{ tui_dialog_hide(&screen, &progress.dialog, progress.saved); }

// end::progress[]

// tag::date[]
/** Whether @p s is a date of the calendar, written as YYYY-MM-DD. */
static bool valid_date(const char *s)
{
    static const int days[] = {31, 28, 31, 30, 31, 30,
                               31, 31, 30, 31, 30, 31};

    if(strlen(s) != 10) return false;

    for(int i = 0; i < 10; i++)
    {
        bool digit = s[i] >= '0' && s[i] <= '9';

        if(i == 4 || i == 7 ? s[i] != '-' : !digit) return false;
    }

    int  year = atoi(s), month = atoi(s + 5), day = atoi(s + 8);
    bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;

    if(month < 1 || month > 12 || day < 1) return false;

    return day <= days[month - 1] + (month == 2 && leap);
}

// end::date[]

// tag::load[]
/** Reads a line of the file into @p t; false when it is no task. */
static bool parse(char *line, task *t)
{
    char *field[5] = {line};

    line[strcspn(line, "\r\n")] = '\0';

    for(int i = 1; i < 5; i++)
    {
        char *bar = strchr(field[i - 1], '|');

        if(!bar) return false;

        *bar     = '\0';
        field[i] = bar + 1;
    }

    t->done     = field[0][0] == 'X';
    t->priority = field[1][0] == 'H' ? 0 : field[1][0] == 'L' ? 2 : 1;
    t->category = CATEGORIES - 1;

    for(int i = 0; i < CATEGORIES; i++)
        if(!dos64_stricmp(field[3], categories[i])) t->category = i;

    if(!valid_date(field[2])) field[2] = "";

    snprintf(t->due, sizeof(t->due), "%s", field[2]);
    snprintf(t->text, sizeof(t->text), "%s", field[4]);
    return t->text[0] != '\0';
}

static bool load(const char *name)
{
    FILE *f = fopen(name, "rb");
    long  size;
    char  line[160];

    if(!f) return false;

    size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : 0;
    rewind(f);
    progress_open("Open", "Reading the tasks...",
                  size > 0 ? (uint64_t)size : 0);
    task_count = 0;

    while(task_count < MAX_TASKS && fgets(line, sizeof(line), f))
    {
        if(parse(line, &tasks[task_count])) task_count++;

        progress_step((uint64_t)ftell(f));
    }

    fclose(f);
    progress_close();

    if(name != file_name)
        snprintf(file_name, sizeof(file_name), "%s", name);

    modified       = false;
    table.selected = 0;
    table.top      = 0;
    list_tasks(-1);
    return true;
}

// end::load[]

// tag::save[]
static bool save(void)
{
    FILE *f  = fopen(file_name, "wb");
    bool  ok = f != NULL;
    char  text[NAME_SIZE + 40];

    if(ok)
    {
        progress_open("Save", "Writing the tasks...",
                      (uint64_t)task_count);

        for(int i = 0; i < task_count && ok; i++)
        {
            const task *t = &tasks[i];

            ok = fprintf(f, "%c|%c|%s|%s|%s\r\n", t->done ? 'X' : '-',
                         priorities[t->priority][0], t->due,
                         categories[t->category], t->text) > 0;
            progress_step((uint64_t)i + 1);
        }

        if(fclose(f) != 0) ok = false;

        progress_close();
    }

    if(!ok)
    {
        snprintf(text, sizeof(text), "%s\ncannot be written.", file_name);
        tui_message(&screen, "Save", text, "OK", true);
        return false;
    }

    modified = false;
    return true;
}

// end::save[]

// tag::name[]
/** Asks for a file's name; false when the user cancels. */
static bool ask_name(const char *title, char *name)
{
    char        typed[NAME_SIZE];
    tui_control c[] = {
        {.kind   = TUI_LABEL,
         .row    = 1,
         .column = 2,
         .label  = "File &Name:"},
        {.kind       = TUI_FIELD,
         .row        = 1,
         .column     = 14,
         .width      = 30,
         .text       = typed,
         .size       = sizeof(typed),
         .select_all = true},
        {.kind       = TUI_BUTTON,
         .row        = 3,
         .column     = 12,
         .label      = "OK",
         .id         = 1,
         .is_default = true},
        {.kind      = TUI_BUTTON,
         .row       = 3,
         .column    = 22,
         .label     = "Cancel",
         .id        = 2,
         .is_cancel = true},
    };
    tui_dialog d = {.title    = title,
                    .row      = -1,
                    .column   = -1,
                    .rows     = 7,
                    .columns  = 48,
                    .controls = c,
                    .count    = 4,
                    .focus    = 1};

    snprintf(typed, sizeof(typed), "%s", name);

    for(;;)
    {
        if(tui_dialog_run(&screen, &d) != 1) return false;

        if(typed[0]) break;

        tui_message(&screen, title, "Type the name of a file.", "OK",
                    true);
        d.focus = 1;
    }

    snprintf(name, NAME_SIZE, "%s", typed);
    return true;
}

// end::name[]

// tag::ask_save[]
/** Saves the file, asking for a name if it has none. */
static bool save_file(void)
{
    if(!file_name[0] && !ask_name("Save As", file_name)) return false;

    return save();
}

/** Asks to save the changes; false when the user cancels. */
static bool keep_changes(void)
{
    char text[NAME_SIZE + 40];

    if(!modified) return true;

    snprintf(text, sizeof(text), "Save the changes to %s?",
             file_name[0] ? file_name : "the new list");

    switch(tui_message(&screen, "To-Do List", text, "&Yes|&No|Cancel",
                       false))
    {
        case 0:
            return save_file();
        case 1:
            return true;
        default:
            return false;
    }
}

// end::ask_save[]

// tag::dialog[]
enum
{
    F_TEXT = 1,
    F_DUE  = 3,
    F_DONE = 5,
    F_HIGH = 7,
    F_LIST = 10,
    F_OK   = 1,
};

/** Asks for a task's details; false when the user cancels. */
static bool edit_task(const char *title, task *t)
{
    char        text[TEXT_SIZE], due[DATE_SIZE];
    int         p   = t->priority;
    tui_control c[] = {
        {.kind = TUI_LABEL, .row = 1, .column = 2, .label = "&Task:"},
        {.kind   = TUI_FIELD,
         .row    = 1,
         .column = 9,
         .width  = 46,
         .text   = text,
         .size   = sizeof(text)},
        {.kind = TUI_LABEL, .row = 3, .column = 2, .label = "&Due:"},
        {.kind   = TUI_FIELD,
         .row    = 3,
         .column = 9,
         .width  = 11,
         .text   = due,
         .size   = sizeof(due)},
        {.kind   = TUI_LABEL,
         .row    = 3,
         .column = 21,
         .label  = "YYYY-MM-DD"},
        {.kind    = TUI_CHECK,
         .row     = 3,
         .column  = 36,
         .label   = "Don&e",
         .checked = t->done},
        {.kind = TUI_LABEL, .row = 5, .column = 2, .label = "Priority:"},
        {.kind    = TUI_RADIO,
         .row     = 6,
         .column  = 2,
         .label   = "&High",
         .checked = p == 0,
         .group   = 1},
        {.kind    = TUI_RADIO,
         .row     = 7,
         .column  = 2,
         .label   = "&Normal",
         .checked = p == 1,
         .group   = 1},
        {.kind    = TUI_RADIO,
         .row     = 8,
         .column  = 2,
         .label   = "&Low",
         .checked = p == 2,
         .group   = 1},
        {.kind     = TUI_LIST,
         .row      = 6,
         .column   = 21,
         .width    = 20,
         .height   = 7,
         .label    = "&Category:",
         .items    = categories,
         .count    = CATEGORIES,
         .selected = t->category},
        {.kind       = TUI_BUTTON,
         .row        = 14,
         .column     = 16,
         .label      = "OK",
         .id         = F_OK,
         .is_default = true},
        {.kind      = TUI_BUTTON,
         .row       = 14,
         .column    = 28,
         .label     = "Cancel",
         .id        = 2,
         .is_cancel = true},
    };
    tui_dialog d = {.title    = title,
                    .row      = -1,
                    .column   = -1,
                    .rows     = 17,
                    .columns  = 60,
                    .controls = c,
                    .count    = 13,
                    .focus    = F_TEXT};
    // end::dialog[]

    // tag::check[]
    snprintf(text, sizeof(text), "%s", t->text);
    snprintf(due, sizeof(due), "%s", t->due);
    c[F_TEXT].select_all = true;

    for(;;)
    {
        if(tui_dialog_run(&screen, &d) != F_OK) return false;

        if(!text[0])
        {
            tui_message(&screen, title, "Type what is to be done.", "OK",
                        true);
            d.focus = F_TEXT;
            continue;
        }

        if(due[0] && !valid_date(due))
        {
            tui_message(&screen, title,
                        "The due date must be a day of the\n"
                        "calendar, as 2027-01-31, or nothing.",
                        "OK", true);
            d.focus             = F_DUE;
            c[F_DUE].select_all = true;
            continue;
        }

        break;
    }

    snprintf(t->text, sizeof(t->text), "%s", text);
    snprintf(t->due, sizeof(t->due), "%s", due);
    t->done     = c[F_DONE].checked;
    t->priority = c[F_HIGH].checked ? 0 : c[F_HIGH + 1].checked ? 1 : 2;
    t->category = c[F_LIST].selected;
    return true;
}

// end::check[]

// tag::commands[]
static void add_task(void)
{
    task t = {.priority = 1};

    if(task_count == MAX_TASKS)
    {
        tui_message(&screen, "Add", "The list is full.", "OK", true);
        return;
    }

    if(!edit_task("Add a Task", &t)) return;

    tasks[task_count++] = t;
    modified            = true;
    list_tasks(task_count - 1);
}

static void change_task(int i)
{
    task t = tasks[i];

    if(!edit_task("Change the Task", &t)) return;

    tasks[i] = t;
    modified = true;
    list_tasks(i);
}

static void delete_task(int i)
{
    char text[TEXT_SIZE + 20];
    int  after = task_count - i - 1;

    snprintf(text, sizeof(text), "Delete \"%s\"?", tasks[i].text);

    if(tui_message(&screen, "Delete", text, "&Yes|&No", false) != 0)
        return;

    memmove(&tasks[i], &tasks[i + 1], (size_t)after * sizeof(task));
    task_count--;
    modified = true;
    list_tasks(-1);
}

// end::commands[]

// tag::help[]
static void show_keys(void)
{
    tui_message(&screen, "Keys",
                "Ins        Adds a task.              \n"
                "Enter      Changes the task selected.\n"
                "Del        Deletes the task selected.\n"
                "Space      Marks it done, or not.    \n"
                "F2         Saves the list.           \n"
                "F3         Opens another list.       \n"
                "Alt, F10   Opens the menus.          ",
                "OK", false);
}

// end::help[]

// tag::obey[]
/** Carries out a command; true when the program is to end. */
static bool obey(int command)
{
    int  i = current();
    char name[NAME_SIZE], text[NAME_SIZE + 40];

    switch(command)
    {
        case CMD_NEW:
            if(!keep_changes()) break;

            task_count   = 0;
            file_name[0] = '\0';
            modified     = false;
            list_tasks(-1);
            break;
        case CMD_OPEN:
            snprintf(name, sizeof(name), "%s", file_name);

            if(!keep_changes() || !ask_name("Open", name)) break;

            if(!load(name))
            {
                snprintf(text, sizeof(text), "%s\ncannot be opened.",
                         name);
                tui_message(&screen, "Open", text, "OK", true);
            }
            break;
        case CMD_SAVE:
            save_file();
            break;
        case CMD_EXIT:
            return keep_changes();
        case CMD_ADD:
            add_task();
            break;
        case CMD_CHANGE:
            if(i >= 0) change_task(i);
            break;
        case CMD_DELETE:
            if(i >= 0) delete_task(i);
            break;
        case CMD_DONE:
            if(i < 0) break;

            tasks[i].done = !tasks[i].done;
            modified      = true;
            list_tasks(i);
            break;
        case CMD_SHOW_DONE:
            show_done = !show_done;
            list_tasks(i);
            break;
        case CMD_SORT:
            by_due = !by_due;
            list_tasks(i);
            break;
        case CMD_KEYS:
            show_keys();
            break;
        case CMD_ABOUT:
            tui_message(&screen, "About",
                        "To-Do List\n\nThe sample program of the\n"
                        "Text-Mode User Interface Guide",
                        "OK", false);
            break;
        default:
            break;
    }

    return false;
}

// end::obey[]

// tag::shortcuts[]
/** The command of a key pressed outside the menus, or 0. */
static int shortcut(const tui_event *e)
{
    if(e->kind != TUI_EVENT_KEY) return 0;

    if(e->modifiers & (TUI_MOD_CTRL | TUI_MOD_ALT)) return 0;

    switch(e->key)
    {
        case TUI_KEY_F1:
            return CMD_KEYS;
        case TUI_KEY_F1 + 1:
            return CMD_SAVE;
        case TUI_KEY_F1 + 2:
            return CMD_OPEN;
        case TUI_KEY_INSERT:
            return CMD_ADD;
        case '\r':
            return CMD_CHANGE;
        case TUI_KEY_DELETE:
            return CMD_DELETE;
        case ' ':
            return CMD_DONE;
        default:
            return 0;
    }
}

// end::shortcuts[]

// tag::mouse[]
/** A click on a key of the status bar becomes that key. */
static void status_click(tui_event *e)
{
    if(e->kind != TUI_EVENT_MOUSE || !(e->pressed & TUI_MOUSE_LEFT))
        return;

    if(e->row != screen.rows - 1) return;

    for(int i = 0, at = 1; i < STATUS_KEYS; i++)
    {
        int width = (int)strlen(keys[i].text);

        if(e->column >= at && e->column < at + width)
        {
            *e = (tui_event){.kind = TUI_EVENT_KEY, .key = keys[i].key};
            return;
        }

        at += width + 2;
    }
}

/** Whether @p e is a double click on a task of the table. */
static bool on_task(const tui_event *e)
{
    tui_rect area = table_area();
    int      line = e->row - (area.row + 1) + table.top;

    if(e->kind != TUI_EVENT_MOUSE || !e->double_click) return false;

    if(e->column >= area.column + area.columns - 1) return false;

    return e->row > area.row && line == table.selected &&
           line < (int)table.rows;
}

// end::mouse[]

// tag::loop[]
static void update_menus(void)
{
    uint8_t none = table.rows ? 0 : TUI_ITEM_DISABLED;

    edit_items[1].flags = none;
    edit_items[2].flags = none;
    edit_items[4].flags = none;
    view_items[0].flags = show_done ? TUI_ITEM_CHECKED : 0;
    view_items[1].flags = by_due ? TUI_ITEM_CHECKED : 0;
}

static void run(void)
{
    for(bool done = false; !done;)
    {
        tui_event e;
        int       command = 0;

        update_menus();
        draw();

        if(!tui_event_next(&screen, &e, true)) break;

        status_click(&e);

        if(tui_menu_opens(&bar, &e))
            command = tui_menu_run(&screen, &bar, &e);
        else if(tui_table_event(&table, table_area(), &e, true))
            command = on_task(&e) ? CMD_CHANGE : 0;
        else
            command = shortcut(&e);

        done = obey(command);
    }
}

// end::loop[]

// tag::main[]
int main(int argc, char **argv)
{
    bool mono = false;

    // tag::switches[]
    for(int i = 1; i < argc; i++)
    {
        const char *a = argv[i];

        if(!dos64_stricmp(a, "/B") || !dos64_stricmp(a, "/MONO"))
            mono = true;
        else if(!strcmp(a, "/?"))
        {
            printf("Keeps a to-do list.\n\n"
                   "TUISAMPL [/B] [file]\n\n"
                   "  /B    Uses a monochrome screen.\n"
                   "  file  The list, TODO.TXT if none is named.\n");
            return 0;
        }
        else if(a[0] == '/')
        {
            printf("Invalid switch - %s\n", a);
            return 1;
        }
        else
            snprintf(file_name, sizeof(file_name), "%s", a);
    }
    // end::switches[]

    // tag::open[]
    if(!tui_dos64_open(&screen, mono ? &tui_theme_mono : NULL))
    {
        printf("The screen cannot be used.\n");
        return 1;
    }

    done_mark[1] = (char)tui_line(&screen, 0xFB);
    // end::open[]

    // tag::close[]
    // A list that is not there yet starts empty, under its name.
    load(file_name);
    run();
    tui_dos64_close(&screen);
    return 0;
    // end::close[]
}

// end::main[]
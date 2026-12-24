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
 * @file view.c
 * @brief DEBUG's full-screen view (.VIEW, D379), on lib/tui: the source or the instructions mixed with it, the
 * registers, the call stack, the locals, memory, the watched expressions and the output of DEBUG's command line.
 *
 * The view is a face of DEBUG's commands rather than a debugger of its own: its keys type them (F7 is .S, or T among
 * the instructions; F2 is .BP or .BC), and its command line runs any of them, through ctl_execute(), as the prompt
 * does. Their output goes to the output pane: while a command runs, DEBUG's standard output is a temporary file, which
 * the pane reads back; a program loaded meanwhile is given the console instead (view_debug_load()). The panes made of
 * DEBUG's own text (the stack, the locals, the watches) are written by its functions into another temporary file.
 *
 * The registers pane goes on, below the general registers and the flags, with the x87, SSE, AVX and AVX-512 ones, which
 * it scrolls to when it has the focus.
 *
 * While the program runs, its own screen is shown, as debuggers of DOS swap screens: the view is closed, putting back
 * what the screen showed, and opened again when the program stops. Commands that read lines of their own (A, E
 * without a list, R with a register) run at the prompt's screen the same way.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <tui/dos64.h>
#include <tui/tui.h>

#include "control.h"
#include "srcpos.h"
#include "view.h"
#include "viewlay.h"
#include "vregs.h"
#include "x86.h"

#define SOURCE_FILES 4
#define TEXT_SIZE    512
#define MAX_ROWS     4096  ///< Rows of the instructions mixed with the source.
#define CODE_BYTES   16384

/** A source file's lines, read when first shown. */
typedef struct
{
    char     path[SRC_PATH_SIZE];
    char   **lines;
    size_t   count;
    bool     missing;
    unsigned used;  ///< When it was last wanted, to forget the oldest.
} source_file;

/** A row of the instructions: an instruction, or the source line that starts before it. */
typedef struct
{
    uint64_t    address;
    const char *file;  ///< A source line's file, in the model.
    uint32_t    line;
    uint8_t     length;  ///< An instruction's.
    bool        source;
} code_row;

typedef struct
{
    tui_screen  screen;
    bool        open;
    view_layout layout;
    view_pane   focus, zoomed;
    view_edit   edit;

    view_log output, stack, locals, watches;
    size_t   output_top, stack_top, locals_top, watches_top;

    source_file sources[SOURCE_FILES];
    unsigned    clock;

    bool        mixed_forced;  ///< F3 asked for the instructions.
    const char *file;          ///< The source file shown, in the model, or NULL.
    size_t      cursor, top;   ///< Source: a line, from 0; instructions: a row.
    code_row   *rows;
    size_t      row_count;

    bool        stopped;     ///< A program is stopped, with frames.
    uint64_t    exec, here;  ///< Frame 0's address, and the chosen frame's.
    size_t      chosen;
    const char *exec_file, *frame_file;
    uint32_t    exec_line, frame_line;
    uint64_t    followed;  ///< The chosen frame's address the panes last followed.
    size_t      followed_frame;
    bool        followed_any;

    uint64_t              memory;
    bool                  memory_set;
    dos64_debug_registers previous;  ///< At the last stop: those that changed are marked.
    dos64_debug_registers now;
    dos64_debug_vectors   vectors, vectors_before;  ///< The x87, SSE, AVX and AVX-512 registers, now and then.
    bool                  have_vectors, had_vectors;
    size_t                registers_top;  ///< The pane's first line: the general registers, then the vector ones.

    char    pane_path[SRC_PATH_SIZE], output_path[SRC_PATH_SIZE];
    FILE   *pane_file;
    int64_t saved_output;  ///< The console, while DEBUG's output goes to the output file; else -1.
    int64_t capture;       ///< The output file, opened not to be inherited.
    bool    leave;
} view_state;

static view_state *v;

// ----- Attributes

static const tui_theme *theme(void) { return v->screen.theme; }

static uint8_t text_attr(void) { return theme()->desktop; }

static uint8_t exec_attr(void) { return theme()->menu_bar; }

static uint8_t cursor_attr(void) { return theme()->status; }

static uint8_t break_attr(void) { return theme()->error; }

static uint8_t changed_attr(void) { return (uint8_t)((theme()->desktop & 0xF0) | 0x0E); }

static uint8_t source_attr(void) { return (uint8_t)((theme()->desktop & 0xF0) | 0x0B); }

// ----- Temporary files

/** A temporary file's path, in TEMP or TMP, or the root of the current drive, as COMMAND.COM's pipes. */
static void temporary(char *path, size_t size, const char *name)
{
    const char *directory = getenv("TEMP");

    if(!directory || !*directory) directory = getenv("TMP");

    if(!directory || !*directory)
        snprintf(path, size, "\\%s", name);
    else
        snprintf(path, size, "%s%s%s", directory, directory[strlen(directory) - 1] == '\\' ? "" : "\\", name);
}

/** Writes DEBUG's text with @p write into @p log, through the pane file. */
static void pane_text(view_log *log, void (*write)(void *context, FILE *out), void *context)
{
    view_log_clear(log);

    if(!v->pane_file) return;

    rewind(v->pane_file);
    write(context, v->pane_file);
    fflush(v->pane_file);

    long end = ftell(v->pane_file);

    rewind(v->pane_file);

    char buffer[TEXT_SIZE];

    for(long left = end; left > 0;)
    {
        size_t n = fread(buffer, 1, left < (long)sizeof(buffer) ? (size_t)left : sizeof(buffer), v->pane_file);

        if(!n) break;

        view_log_add(log, buffer, n);
        left -= (long)n;
    }
}

/** DEBUG's output goes to the output file until output_end(). */
static void output_begin(void)
{
    fflush(stdout);
    v->saved_output = -1;
    v->capture      = dos64_open(v->output_path,
                                 DOS64_OPEN_WRITE | DOS64_OPEN_CREATE | DOS64_OPEN_TRUNCATE | DOS64_OPEN_NO_INHERIT, 0);

    if(v->capture < 0) return;

    v->saved_output = dos64_duplicate(1);

    if(v->saved_output < 0 || dos64_redirect(v->capture, 1) < 0)
    {
        if(v->saved_output >= 0) dos64_close(v->saved_output);

        dos64_close(v->capture);
        v->saved_output = -1;
        v->capture      = -1;
    }
}

/** DEBUG's output goes back to the console, and what it wrote to the output pane. */
static void output_end(void)
{
    fflush(stdout);

    if(v->saved_output < 0) return;

    dos64_redirect(v->saved_output, 1);
    dos64_close(v->saved_output);
    dos64_close(v->capture);
    v->saved_output = -1;
    v->capture      = -1;

    FILE  *file = fopen(v->output_path, "rb");
    char   buffer[TEXT_SIZE];
    size_t n;

    if(!file) return;

    while((n = fread(buffer, 1, sizeof(buffer), file)) > 0) view_log_add(&v->output, buffer, n);

    fclose(file);
}

int64_t view_debug_load(const char *path, const char *command_line, dos64_debug_registers *registers)
{
    if(!v || v->saved_output < 0) return dos64_debug_load(path, command_line, registers);

    // The program inherits DEBUG's handles as they are when it is loaded: the console, not the output file.
    fflush(stdout);
    dos64_redirect(v->saved_output, 1);

    int64_t result = dos64_debug_load(path, command_line, registers);

    dos64_redirect(v->capture, 1);
    return result;
}

// ----- Source files

static void source_free(source_file *f)
{
    for(size_t i = 0; i < f->count; i++) free(f->lines[i]);

    free(f->lines);
    memset(f, 0, sizeof(*f));
}

/** The lines of the source file @p path, read when first wanted; NULL when it cannot be found. */
static source_file *source_get(const char *path)
{
    if(!path) return NULL;

    source_file *oldest = &v->sources[0];

    for(unsigned i = 0; i < SOURCE_FILES; i++)
    {
        source_file *f = &v->sources[i];

        if(f->path[0] && !strcmp(f->path, path))
        {
            f->used = ++v->clock;
            return f->missing ? NULL : f;
        }

        if(f->used < oldest->used) oldest = f;
    }

    source_free(oldest);
    snprintf(oldest->path, sizeof(oldest->path), "%s", path);
    oldest->used = ++v->clock;

    FILE *file = src_open_source(ctl_session(), path);

    if(!file)
    {
        oldest->missing = true;
        return NULL;
    }

    char   text[TEXT_SIZE];
    size_t capacity = 0;
    bool   whole    = true;

    while(fgets(text, sizeof(text), file))
    {
        size_t length = strlen(text);
        bool   ends   = length && text[length - 1] == '\n';

        text[strcspn(text, "\r\n")] = '\0';

        // The rest of a line longer than the buffer is left out.
        if(whole)
        {
            if(oldest->count == capacity)
            {
                size_t new_capacity = capacity ? capacity * 2 : 256;
                char **lines        = realloc(oldest->lines, new_capacity * sizeof(*lines));

                if(!lines) break;

                oldest->lines = lines;
                capacity      = new_capacity;
            }

            oldest->lines[oldest->count] = strdup(text);

            if(!oldest->lines[oldest->count]) break;

            oldest->count++;
        }

        whole = ends;
    }

    fclose(file);
    return oldest;
}

static bool same_file(const char *a, const char *b) { return a == b || (a && b && !strcmp(a, b)); }

static const char *base_name(const char *path)
{
    const char *name = path;

    for(const char *c = path; *c; c++)
        if(*c == '/' || *c == '\\') name = c + 1;

    return name;
}

// ----- Where the program is

/** Whether the code pane shows the instructions: asked for, or there is no source to show. */
static bool mixed(void) { return v->mixed_forced || !v->file || !source_get(v->file); }

/** The image holding @p address with its lines, from DWARF or a PDB, or NULL. */
static const src_image *image_with_lines(uint64_t address)
{
    const src_image *image = src_image_at(ctl_session(), address);

    return image && (image->info.has_dwarf || image->info.has_pdb) ? image : NULL;
}

/** Adds a row; false when there is no room. */
static bool add_row(code_row row)
{
    if(v->row_count >= MAX_ROWS) return false;

    v->rows[v->row_count++] = row;
    return true;
}

/**
 * The instructions around @p around: from the start of the function holding it, or of its symbol, with the source
 * lines starting before them, to the function's end.
 */
static void build_rows(uint64_t around)
{
    const src_image *image = src_image_at(ctl_session(), around);
    uint64_t         start = around, end = around + 1024;

    v->row_count = 0;

    if(image && (image->info.has_dwarf || image->info.has_pdb))
    {
        const dbg_info     *info = &image->info;
        const dbg_function *f    = dbg_function_at(info, around - image->bias);

        while(f && f->inlined && f->parent != DBG_NONE) f = &info->functions[f->parent];

        for(uint32_t i = 0; f && i < f->range_count; i++)
        {
            const dbg_range *r = &info->ranges[f->first_range + i];

            if(around - image->bias >= r->low && around - image->bias < r->high)
            {
                start = r->low + image->bias;
                end   = r->high + image->bias;
            }
        }
    }
    else if(image)
    {
        const dbg_symbol *s = dbg_symbol_at(&image->info, around - image->bias);

        if(s && around - (s->address + image->bias) < 4096) start = s->address + image->bias;
    }

    if(end - start > CODE_BYTES) end = start + CODE_BYTES;
    if(around >= end) end = around + 1024;

    for(int attempt = 0; attempt < 2; attempt++)
    {
        uint8_t    *code   = malloc(CODE_BYTES + X86_MAX_LENGTH);
        size_t      have   = code ? ctl_read(start, code, (size_t)(end - start) + X86_MAX_LENGTH) : 0;
        const char *file   = NULL;
        uint32_t    line   = 0;
        bool        landed = false;

        v->row_count = 0;

        for(uint64_t address = start; address < end;)
        {
            const src_image *lines = image_with_lines(address);
            dbg_line         at;

            if(lines && dbg_line_at(&lines->info, address - lines->bias, &at) && at.address == address - lines->bias &&
               (at.flags & DBG_ROW_STMT) && at.line && (at.line != line || !same_file(at.file, file)))
            {
                file = at.file;
                line = at.line;

                if(!add_row((code_row){.address = address, .file = file, .line = line, .source = true})) break;
            }

            x86_instruction in;
            size_t          offset = (size_t)(address - start);

            if(offset < have)
                x86_decode(code + offset, have - offset, address, 64, &in);
            else
                in.length = 1;

            if(address == around) landed = true;

            if(!add_row((code_row){.address = address, .length = in.length})) break;

            address += in.length;
        }

        free(code);

        // Decoding from the symbol may go past the address in the middle of an instruction: it starts there instead.
        if(landed || start == around) break;

        start = around;
        end   = around + 1024;
    }
}

/** The row of the instructions holding @p address, or row_count. */
static size_t row_of(uint64_t address)
{
    for(size_t i = 0; i < v->row_count; i++)
        if(!v->rows[i].source && address >= v->rows[i].address && address < v->rows[i].address + v->rows[i].length)
            return i;

    return v->row_count;
}

static size_t code_visible(void)
{
    const view_box *b = &v->layout.panes[VIEW_PANE_CODE];

    return b->shown && b->rows > 1 ? (size_t)(b->rows - 1) : 1;
}

/** Puts the cursor on @p row, scrolled so that a few rows before it show. */
static void code_show(size_t row)
{
    size_t visible = code_visible();

    v->cursor = row;

    if(row < v->top || row >= v->top + visible) v->top = row > visible / 3 ? row - visible / 3 : 0;

    // Near the end, the rows before fill the pane rather than nothing after the last.
    source_file *f     = mixed() ? NULL : source_get(v->file);
    size_t       count = f ? f->count : mixed() ? v->row_count : 0;

    if(count > visible && v->top > count - visible) v->top = count - visible;
}

static void write_stack(void *stack, FILE *out) { stk_backtrace(stack, out); }

static void write_locals(void *stack, FILE *out) { stk_locals(stack, out); }

/** The panes follow the program: its frames, the chosen frame's place in the code, and the text panes. */
static void follow(void)
{
    dbg_inspect *inspect = ctl_inspect();
    dbg_stack   *stack   = &inspect->stack;
    size_t       frames  = stack->stopped ? stk_walk(stack) : 0;

    v->now          = *ctl_registers();
    v->have_vectors = ctl_loaded() && dos64_debug_vector_registers(&v->vectors, 0) >= 0;
    v->stopped      = frames > 0;
    v->exec         = v->now.rip;
    v->here         = v->exec;
    v->chosen       = stack->chosen;
    v->exec_file = v->frame_file = NULL;
    v->exec_line = v->frame_line = 0;

    if(v->stopped)
    {
        v->here = stack->frames[v->chosen < frames ? v->chosen : 0].frame.pc;
        stk_frame_position(stack, 0, &v->exec_file, &v->exec_line);

        if(v->chosen < frames) stk_frame_position(stack, v->chosen, &v->frame_file, &v->frame_line);
    }

    if(!v->memory_set && v->stopped)
    {
        v->memory     = v->now.rsp;
        v->memory_set = true;
    }

    // The code pane moves only when the place it follows changed, so that a command leaves where it was looked at.
    if(!v->followed_any || v->followed != v->here || v->followed_frame != v->chosen)
    {
        v->followed       = v->here;
        v->followed_frame = v->chosen;
        v->followed_any   = true;
        v->file           = v->frame_file;

        // A caller's address is the return address: its call is the instruction before it.
        uint64_t target = v->chosen ? v->here - 1 : v->here;

        build_rows(target);

        if(mixed())
            code_show(row_of(target) < v->row_count ? row_of(target) : 0);
        else
            code_show(v->frame_line ? v->frame_line - 1 : 0);
    }

    pane_text(&v->stack, write_stack, stack);

    for(unsigned i = 0; i < v->stack.count; i++)
        view_frame_brief(v->stack.lines[(v->stack.first + i) % VIEW_LOG_LINES]);
    pane_text(&v->locals, write_locals, stack);

    view_log_clear(&v->watches);

    for(unsigned i = 0; i < INSP_MAX_WATCHES; i++)
    {
        if(!inspect->watches[i][0]) continue;

        dbg_expr_env env;
        char         head[INSP_WATCH_SIZE + 16];

        stk_chosen_env(stack, &env);
        snprintf(head, sizeof(head), "%u %s = ", i, inspect->watches[i]);
        view_log_add(&v->watches, head, strlen(head));

        // The value, on the same line.
        if(!v->pane_file) continue;

        rewind(v->pane_file);
        dbg_expr_print(&env, inspect->watches[i], v->pane_file);
        fflush(v->pane_file);

        long   end = ftell(v->pane_file);
        char   text[VIEW_LOG_WIDTH];
        size_t n = end > 0 ? (size_t)end : 0;

        if(n >= sizeof(text)) n = sizeof(text) - 1;

        rewind(v->pane_file);
        n                           = fread(text, 1, n, v->pane_file);
        text[n]                     = '\0';
        text[strcspn(text, "\r\n")] = '\0';
        view_log_add(&v->watches, text, strlen(text));
        view_log_add(&v->watches, "\n", 1);
    }
}

// ----- Drawing

static const view_box *pane(view_pane p) { return &v->layout.panes[p]; }

/** A pane's title line: a line across, with its title, highlighted while the pane has the focus. */
static void draw_title(view_pane p, const char *title)
{
    const view_box *b      = pane(p);
    uint8_t         across = tui_line(&v->screen, 0xC4);

    for(int c = 0; c < b->columns; c++) tui_put(&v->screen, b->row, b->column + c, across, text_attr());

    char text[TEXT_SIZE];

    snprintf(text, sizeof(text), " %s ", title);
    tui_text(&v->screen, b->row, b->column + 1, b->columns - 2, text, p == v->focus ? exec_attr() : text_attr(), false);
}

/** Writes @p text on content row @p row of a pane, padded to its width. */
static void pane_line(view_pane p, int row, const char *text, uint8_t attribute)
{
    const view_box *b = pane(p);

    tui_text(&v->screen, b->row + 1 + row, b->column, b->columns, text, attribute, true);
}

static int pane_rows(view_pane p) { return pane(p)->rows - 1; }

/** A pane of text lines, from line @p top, wrapped or not. */
static void draw_log(view_pane p, const char *title, const view_log *log, size_t top, bool wrap)
{
    if(!pane(p)->shown) return;

    draw_title(p, title);

    char text[VIEW_LOG_WIDTH];

    for(int r = 0; r < pane_rows(p); r++)
    {
        if(!view_log_row(log, wrap ? pane(p)->columns : 0, top + (size_t)r, text, sizeof(text))) text[0] = '\0';

        pane_line(p, r, text, text_attr());
    }
}

/** The marks of the breakpoints at line @p line of @p file, or at @p address: 2 enabled, 1 disabled, 0 none. */
static int break_mark(const char *file, uint32_t line, uint64_t address)
{
    bp_table *table = ctl_breakpoints();
    int       mark  = 0;

    for(unsigned i = 0; i < BP_MAX; i++)
    {
        const breakpoint *b = &table->list[i];

        if(!b->number) continue;

        for(size_t a = 0; a < b->address_count; a++)
        {
            bool here = false;

            if(file)
            {
                src_position at;

                src_position_of(ctl_session(), b->addresses[a], &at);
                here = at.has_line && at.line.line == line && same_file(at.line.file, file);
            }
            else
                here = b->addresses[a] == address;

            if(here && (b->enabled ? 2 : 1) > mark) mark = b->enabled ? 2 : 1;
        }
    }

    return mark;
}

/** A code row's attribute: the cursor's in the focused pane, then the program's place, then a breakpoint's. */
static uint8_t row_attr(bool cursor, bool exec, int mark)
{
    if(cursor && v->focus == VIEW_PANE_CODE) return cursor_attr();
    if(exec) return exec_attr();
    if(mark == 2) return break_attr();

    return text_attr();
}

static void draw_source_text(char *out, size_t size, const char *file, uint32_t line)
{
    source_file *f    = source_get(file);
    const char  *text = f && line && line <= f->count ? f->lines[line - 1] : "";
    size_t       used = 0;

    // Tabs to the next multiple of 4, as editors show C.
    for(const char *c = text; *c && used + 1 < size; c++)
    {
        if(*c == '\t')
        {
            do out[used++] = ' ';
            while(used % 4 && used + 1 < size);
        }
        else
            out[used++] = *c;
    }

    out[used] = '\0';
}

static void draw_code(void)
{
    if(!pane(VIEW_PANE_CODE)->shown) return;

    char   title[TEXT_SIZE], text[TEXT_SIZE * 2], body[TEXT_SIZE];
    bool   instructions = mixed();
    size_t visible      = code_visible();

    if(instructions)
        snprintf(title, sizeof(title), "Instructions");
    else
        snprintf(title, sizeof(title), "Source  %s", base_name(v->file));

    draw_title(VIEW_PANE_CODE, title);

    for(size_t r = 0; r < visible; r++)
    {
        size_t  index  = v->top + r;
        bool    cursor = index == v->cursor;
        bool    exec = false, here = false;
        int     mark = 0;
        uint8_t marks[2];

        text[0] = '\0';

        if(!instructions)
        {
            source_file *f    = source_get(v->file);
            uint32_t     line = (uint32_t)index + 1;

            if(f && index < f->count)
            {
                exec = v->stopped && line == v->exec_line && same_file(v->file, v->exec_file);
                here = v->chosen && line == v->frame_line && same_file(v->file, v->frame_file);
                mark = break_mark(v->file, line, 0);
                draw_source_text(body, sizeof(body), v->file, line);
                snprintf(text, sizeof(text), "  %5u %s", (unsigned)line, body);
            }
            else
                cursor = cursor && f && index < f->count;
        }
        else if(index < v->row_count)
        {
            const code_row *row = &v->rows[index];

            if(row->source)
            {
                draw_source_text(body, sizeof(body), row->file, row->line);
                snprintf(text, sizeof(text), "  %5u %s", (unsigned)row->line, body);
            }
            else
            {
                uint8_t         code[X86_MAX_LENGTH];
                size_t          n = ctl_read(row->address, code, sizeof(code));
                x86_instruction in;

                exec = v->exec == row->address;
                here = v->chosen && v->here - 1 >= row->address && v->here - 1 < row->address + row->length;
                mark = break_mark(NULL, 0, row->address);

                if(n)
                {
                    char target[TEXT_SIZE] = "";

                    x86_decode(code, n, row->address, 64, &in);

                    // A call's or a jump's target by its name.
                    if(in.has_target && src_symbolize(ctl_session(), in.target, target + 2, sizeof(target) - 2))
                        memcpy(target, "  ", 2);

                    snprintf(text, sizeof(text), "  %016llX %s%s", (unsigned long long)row->address, in.text, target);
                }
                else
                    snprintf(text, sizeof(text), "  %016llX ??", (unsigned long long)row->address);
            }
        }

        uint8_t attribute = index < v->row_count && instructions && v->rows[index].source && !cursor
                                ? source_attr()
                                : row_attr(cursor, exec || here, mark);

        pane_line(VIEW_PANE_CODE, (int)r, text, attribute);

        // The gutter: the program's place, and the breakpoints.
        marks[0] = exec ? 0x10 : here ? 0xAF : ' ';
        marks[1] = mark == 2 ? 0xFE : mark == 1 ? 0x09 : ' ';

        const view_box *b = pane(VIEW_PANE_CODE);

        if(text[0])
        {
            tui_put(&v->screen, b->row + 1 + (int)r, b->column, tui_line(&v->screen, marks[0]), attribute);
            tui_put(&v->screen, b->row + 1 + (int)r, b->column + 1, tui_line(&v->screen, marks[1]), attribute);
        }
    }
}

/** The registers as they are, to mark those that change at the next stop. */
static void remember_registers(void)
{
    v->previous       = *ctl_registers();
    v->vectors_before = v->vectors;
    v->had_vectors    = v->have_vectors;
}

/** The registers pane's lines: the general registers, the flags, then the vector registers. */
static size_t register_lines(void) { return 19 + (v->have_vectors ? vr_lines(&v->vectors) : 0); }

static void draw_registers(void)
{
    if(!pane(VIEW_PANE_REGISTERS)->shown) return;

    static const char *const names[] = {"RAX", "RBX", "RCX", "RDX", "RSI", "RDI", "RBP", "RSP", "R8",
                                        "R9",  "R10", "R11", "R12", "R13", "R14", "R15", "RIP", "RFL"};
    const uint64_t          *now = &v->now.rax, *before = &v->previous.rax;
    char                     text[TEXT_SIZE], then[TEXT_SIZE];
    int                      rows = pane_rows(VIEW_PANE_REGISTERS);

    draw_title(VIEW_PANE_REGISTERS, "Registers");

    for(int r = 0; r < rows; r++)
    {
        size_t i       = v->registers_top + (size_t)r;
        bool   changed = false;

        if(i < 18)
        {
            snprintf(text, sizeof(text), " %-3s %016llX", names[i], (unsigned long long)now[i]);
            changed = now[i] != before[i];
        }
        else if(i == 18)
        {
            view_flags_text(v->now.rflags, text, sizeof(text));
            changed = v->now.rflags != v->previous.rflags;
        }
        else if(!v->have_vectors || !vr_line(&v->vectors, i - 19, text, sizeof(text)))
            text[0] = '\0';
        else if(v->had_vectors && vr_line(&v->vectors_before, i - 19, then, sizeof(then)))
            changed = strcmp(text, then) != 0;

        pane_line(VIEW_PANE_REGISTERS, r, text, changed ? changed_attr() : text_attr());
    }
}

static void draw_memory(void)
{
    if(!pane(VIEW_PANE_MEMORY)->shown) return;

    int      columns = pane(VIEW_PANE_MEMORY)->columns;
    unsigned per     = columns >= 16 + 2 + 48 + 1 + 16 ? 16 : 8;
    char     title[64], text[TEXT_SIZE];

    snprintf(title, sizeof(title), "Memory  %016llX", (unsigned long long)v->memory);
    draw_title(VIEW_PANE_MEMORY, title);

    for(int r = 0; r < pane_rows(VIEW_PANE_MEMORY); r++)
    {
        uint64_t address = v->memory + (uint64_t)r * per;
        uint8_t  bytes[16];
        size_t   n    = ctl_read(address, bytes, per);
        size_t   used = (size_t)snprintf(text, sizeof(text), "%016llX ", (unsigned long long)address);

        for(unsigned i = 0; i < per; i++)
            used += i < n ? (size_t)snprintf(text + used, sizeof(text) - used, " %02X", bytes[i])
                          : (size_t)snprintf(text + used, sizeof(text) - used, " ??");

        used += (size_t)snprintf(text + used, sizeof(text) - used, "  ");

        for(unsigned i = 0; i < per && used + 1 < sizeof(text); i++)
            text[used++] = i < n && bytes[i] >= 0x20 && bytes[i] < 0x7F ? (char)bytes[i] : '.';

        text[used] = '\0';
        pane_line(VIEW_PANE_MEMORY, r, text, text_attr());
    }
}

static void draw_title_bar(void)
{
    const src_session *session = ctl_session();
    char               left[TEXT_SIZE], right[TEXT_SIZE];
    int                columns = (int)v->screen.columns;

    tui_fill(&v->screen, (tui_rect){0, 0, 1, columns}, ' ', theme()->menu_bar);
    snprintf(left, sizeof(left), "DEBUG  %s",
             ctl_loaded() && session->count ? base_name(session->images[0].path) : "No program loaded");

    if(!ctl_loaded())
        right[0] = '\0';
    else if(v->exec_file)
        snprintf(right, sizeof(right), "%s:%u", base_name(v->exec_file), (unsigned)v->exec_line);
    else
        snprintf(right, sizeof(right), "%016llX", (unsigned long long)v->exec);

    tui_text(&v->screen, 0, 1, columns / 2, left, theme()->menu_bar, false);

    int width = (int)strlen(right);

    if(width > columns / 2 - 2) width = columns / 2 - 2;

    tui_text(&v->screen, 0, columns - width - 1, width, right, theme()->menu_bar, false);
}

static void draw_command(void)
{
    int    row     = v->layout.command_row;
    int    columns = (int)v->screen.columns;
    size_t first   = v->edit.cursor + 2 > (size_t)columns ? v->edit.cursor + 2 - (size_t)columns : 0;

    tui_fill(&v->screen, (tui_rect){row, 0, 1, columns}, ' ', theme()->field);
    tui_put(&v->screen, row, 0, '-', theme()->field);
    tui_text(&v->screen, row, 1, columns - 1, v->edit.text + first, theme()->field, true);
    tui_cursor(&v->screen, row, 1 + (int)(v->edit.cursor - first), true);
}

static void draw(void)
{
    tui_fill(&v->screen, (tui_rect){1, 0, (int)v->screen.rows - 1, (int)v->screen.columns}, ' ', text_attr());
    draw_title_bar();

    const view_layout *l    = &v->layout;
    uint8_t            down = tui_line(&v->screen, 0xB3);

    if(l->divider >= 0)
        for(int r = l->area_top; r <= l->area_bottom; r++) tui_put(&v->screen, r, l->divider, down, text_attr());

    draw_code();

    if(l->band_divider >= 0)
        for(int r = l->band_row; r < l->band_row + l->band_rows; r++)
            tui_put(&v->screen, r, l->band_divider, down, text_attr());

    draw_log(VIEW_PANE_STACK, "Call stack", &v->stack, v->stack_top, false);
    draw_log(VIEW_PANE_LOCALS, "Locals", &v->locals, v->locals_top, true);
    draw_memory();
    draw_log(VIEW_PANE_OUTPUT, "Output", &v->output, v->output_top, true);
    draw_registers();
    draw_log(VIEW_PANE_WATCHES, "Watches", &v->watches, v->watches_top, true);
    tui_status(&v->screen, "F1=Help  F2=Break  F4=Here  F7=Into  F8=Over  Alt+F8=Out  F9=Run  Alt+X=Leave");
    draw_command();
}

/** The output pane shows its last rows. */
static void output_to_end(void)
{
    const view_box *b    = pane(VIEW_PANE_OUTPUT);
    int             rows = b->shown ? b->rows - 1 : VIEW_MIN_ROWS;
    size_t          all  = view_log_rows(&v->output, b->shown ? b->columns : VIEW_MIN_COLUMNS);

    v->output_top = all > (size_t)rows ? all - (size_t)rows : 0;
}

// ----- The screen

static bool screen_open(void)
{
    tui_dos64_use_mouse(false);

    if(!tui_dos64_open(&v->screen, NULL)) return false;

    v->open = true;

    if(!view_layout_make(v->screen.columns, v->screen.rows, v->zoomed, &v->layout))
    {
        tui_dos64_close(&v->screen);
        v->open = false;
        return false;
    }

    return true;
}

static void screen_close(void)
{
    if(!v->open) return;

    tui_dos64_close(&v->screen);
    v->open = false;
}

// ----- Running commands

/** Runs a command line, its output to the output pane, and the panes follow what it did. */
static void run_line(const char *line)
{
    view_line_kind kind = view_line_classify(line);

    if(kind == VIEW_LINE_EMPTY) return;

    char echo[VIEW_LINE_SIZE + 2];

    snprintf(echo, sizeof(echo), "-%s\n", line);
    view_log_add(&v->output, echo, strlen(echo));

    if(kind == VIEW_LINE_VIEW)
    {
        output_to_end();
        return;
    }

    remember_registers();

    if(kind == VIEW_LINE_ASKS)
    {
        // At the prompt's screen, as the command reads lines of its own.
        screen_close();
        printf("-%s\n", line);
        ctl_execute(line);
        fflush(stdout);
    }
    else
    {
        // The program's screen shows while it runs.
        if(kind == VIEW_LINE_RUNS) screen_close();

        output_begin();
        ctl_execute(line);
        output_end();
    }

    if(ctl_quitting())
    {
        v->leave = true;
        return;
    }

    if(!v->open && !screen_open())
    {
        v->leave = true;
        return;
    }

    follow();
    output_to_end();
}

/** The addresses of line @p line of @p file, in any image; how many. */
static size_t line_addresses(const char *file, uint32_t line, uint64_t *out, size_t max)
{
    const src_session *session = ctl_session();

    for(size_t i = 0; i < session->count; i++)
    {
        const src_image *image = &session->images[i];
        uint32_t         found = 0;

        if(!image->info.has_dwarf && !image->info.has_pdb) continue;

        size_t n = dbg_line_addresses(&image->info, file, line, out, max, &found);

        for(size_t k = 0; k < n; k++) out[k] += image->bias;

        if(n) return n;
    }

    return 0;
}

/** The file, line and address of the code pane's cursor: false on no code. */
static bool cursor_place(const char **file, uint32_t *line, uint64_t *address)
{
    *file    = NULL;
    *line    = 0;
    *address = 0;

    if(!mixed())
    {
        source_file *f = source_get(v->file);

        if(!f || v->cursor >= f->count) return false;

        *file = v->file;
        *line = (uint32_t)v->cursor + 1;
        return true;
    }

    if(v->cursor >= v->row_count) return false;

    const code_row *row = &v->rows[v->cursor];

    if(row->source)
    {
        *file = row->file;
        *line = row->line;
    }
    else
        *address = row->address;

    return true;
}

/** F2: sets a breakpoint at the cursor, or clears the one there. */
static void toggle_breakpoint(void)
{
    const char *file;
    uint32_t    line;
    uint64_t    address, places[BP_PLACES];
    size_t      count = 0;
    char        command[VIEW_LINE_SIZE];

    if(!cursor_place(&file, &line, &address)) return;

    if(file)
        count = line_addresses(file, line, places, BP_PLACES);
    else
        places[count++] = address;

    bp_table *table = ctl_breakpoints();

    for(unsigned i = 0; i < BP_MAX; i++)
    {
        const breakpoint *b = &table->list[i];

        for(size_t a = 0; b->number && a < b->address_count; a++)
            for(size_t k = 0; k < count; k++)
                if(b->addresses[a] == places[k])
                {
                    snprintf(command, sizeof(command), ".BC %u", b->number);
                    run_line(command);
                    return;
                }
    }

    if(file)
        snprintf(command, sizeof(command), ".BP %s:%u", base_name(file), (unsigned)line);
    else
        snprintf(command, sizeof(command), ".BP 0x%llX", (unsigned long long)address);

    run_line(command);
}

/** F4: runs to the cursor. */
static void run_to_cursor(void)
{
    const char *file;
    uint32_t    line;
    uint64_t    address, places[BP_PLACES];
    size_t      count                   = 0;
    char        command[VIEW_LINE_SIZE] = "G";

    if(!cursor_place(&file, &line, &address)) return;

    if(file)
        count = line_addresses(file, line, places, BP_PLACES);
    else
        places[count++] = address;

    if(!count)
    {
        static const char none[] = "No code at the cursor\n";

        view_log_add(&v->output, none, sizeof(none) - 1);
        output_to_end();
        return;
    }

    for(size_t i = 0; i < count; i++)
        snprintf(command + strlen(command), sizeof(command) - strlen(command), " %llX", (unsigned long long)places[i]);

    run_line(command);
}

/** Chooses frame @p index of the call stack, as .F does. */
static void choose_frame(size_t index)
{
    char text[32];

    snprintf(text, sizeof(text), "%u", (unsigned)index);

    if(v->pane_file) rewind(v->pane_file);

    if(v->pane_file && stk_choose(&ctl_inspect()->stack, text, v->pane_file)) follow();
}

/** Ctrl+G: a place to show in the code or memory pane, by its name, file:line, address or expression. */
static void go_to(void)
{
    char        place[TEXT_SIZE] = "";
    tui_control controls[]       = {
        {.kind   = TUI_LABEL,
         .row    = 1,
         .column = 2,
         .label  = v->focus == VIEW_PANE_MEMORY ? "&Address, variable or register:" : "&Address, name or file:line:"},
        {.kind = TUI_FIELD, .row = 2, .column = 2, .width = 50, .text = place, .size = sizeof(place)},
        {.kind = TUI_BUTTON, .row = 4, .column = 14, .label = "OK", .id = 1, .is_default = true},
        {.kind = TUI_BUTTON, .row = 4, .column = 28, .label = "Cancel", .id = 2, .is_cancel = true},
    };
    tui_dialog dialog = {.title    = v->focus == VIEW_PANE_MEMORY ? "Show Memory" : "Show Code",
                         .row      = -1,
                         .column   = -1,
                         .rows     = 7,
                         .columns  = 56,
                         .controls = controls,
                         .count    = 4,
                         .focus    = 1};

    if(tui_dialog_run(&v->screen, &dialog) != 1 || !place[0]) return;

    uint64_t     address;
    char         error[TEXT_SIZE] = "";
    dbg_expr_env env;

    stk_chosen_env(&ctl_inspect()->stack, &env);

    if(!src_resolve(ctl_session(), place, strlen(place), &address) &&
       !dbg_expr_number(&env, place, &address, error, sizeof(error)))
    {
        tui_message(&v->screen, "Not Found", error[0] ? error : "Nothing has that name", "OK", true);
        return;
    }

    if(v->focus == VIEW_PANE_MEMORY)
    {
        v->memory     = address;
        v->memory_set = true;
        return;
    }

    src_position at;

    src_position_of(ctl_session(), address, &at);
    build_rows(address);

    if(!v->mixed_forced && at.has_line && source_get(at.line.file))
    {
        v->file = at.line.file;
        code_show(at.line.line - 1);
    }
    else
    {
        v->mixed_forced = !at.has_line ? true : v->mixed_forced;
        code_show(row_of(address) < v->row_count ? row_of(address) : 0);
    }
}

static void help(void)
{
    static const char *const lines[] = {
        "F7       Steps a line into calls (.S); among the instructions, T",
        "F8       Steps a line over calls (.N); among the instructions, P",
        "Alt+F8   Steps out of the function (.O)",
        "Alt+F7   Steps one instruction (T)",
        "F9       Runs the program (G)",
        "F4       Runs to the cursor's line or instruction",
        "F2       Sets or clears a breakpoint at the cursor",
        "F3       Shows the source, or the instructions mixed with it",
        "F5       Shows the pane alone, or all the panes again",
        "F6, Tab  Goes to the next pane; with Shift, the one before",
        "Ctrl+G   Shows an address, a name or a file:line in the pane",
        "Alt+F5   Shows the program's screen until a key is pressed",
        "Alt+X    Leaves the view for DEBUG's prompt",
        "",
        "Up, Down, PgUp and PgDn move in the pane; in the call stack,",
        "they choose the frame; the registers go on with the x87, SSE,",
        "AVX and AVX-512 ones. DEBUG's commands are typed on the line",
        "under the panes: Enter runs them, Esc empties the line.",
    };

    enum
    {
        COUNT = sizeof(lines) / sizeof(lines[0])
    };

    tui_control controls[COUNT + 1];

    memset(controls, 0, sizeof(controls));

    // Labels without an '&', which would mark a letter.
    for(unsigned i = 0; i < COUNT; i++)
        controls[i] = (tui_control){.kind = TUI_LABEL, .row = (int)i + 1, .column = 2, .label = lines[i]};

    controls[COUNT] = (tui_control){.kind       = TUI_BUTTON,
                                    .row        = COUNT + 2,
                                    .column     = 31,
                                    .label      = "OK",
                                    .id         = 1,
                                    .is_default = true,
                                    .is_cancel  = true};

    tui_dialog dialog = {.title    = "Keys of DEBUG's View",
                         .row      = -1,
                         .column   = -1,
                         .rows     = COUNT + 5,
                         .columns  = 72,
                         .controls = controls,
                         .count    = COUNT + 1,
                         .focus    = COUNT};

    tui_dialog_run(&v->screen, &dialog);
}

/** Alt+F5: the program's screen, until a key. */
static void program_screen(void)
{
    screen_close();

    while(dos64_console_status() <= 0) dos64_sleep(10);

    if(!(dos64_console_read(0) & 0xFF)) dos64_console_read(0);

    if(!screen_open()) v->leave = true;
}

static void next_pane(int direction)
{
    view_pane p = v->focus;

    do p = (view_pane)(((int)p + direction + VIEW_PANES) % VIEW_PANES);
    while(!pane(p)->shown && p != v->focus);

    v->focus = p;
}

/** Up, Down, PgUp and PgDn in the focused pane: @p by rows. */
static void move(long by)
{
    switch(v->focus)
    {
        case VIEW_PANE_CODE:
        {
            size_t count = mixed() ? v->row_count : (source_get(v->file) ? source_get(v->file)->count : 0);
            long   to    = (long)v->cursor + by;

            if(!count) return;
            if(to < 0) to = 0;
            if(to >= (long)count) to = (long)count - 1;

            v->cursor = (size_t)to;
            v->top    = view_scroll(v->top, v->cursor, code_visible());
            return;
        }
        case VIEW_PANE_STACK:
        {
            long to = (long)v->chosen + by;

            if(to >= 0 && v->stopped) choose_frame((size_t)to);

            return;
        }
        case VIEW_PANE_REGISTERS:
        {
            long last = (long)register_lines() - pane_rows(VIEW_PANE_REGISTERS);
            long to   = (long)v->registers_top + by;

            if(to > last) to = last;
            if(to < 0) to = 0;

            v->registers_top = (size_t)to;
            return;
        }
        case VIEW_PANE_MEMORY:
        {
            unsigned per = pane(VIEW_PANE_MEMORY)->columns >= 83 ? 16 : 8;

            v->memory += (uint64_t)(by * (long)per);
            return;
        }
        default:
        {
            size_t   *top = v->focus == VIEW_PANE_LOCALS    ? &v->locals_top
                            : v->focus == VIEW_PANE_WATCHES ? &v->watches_top
                                                            : &v->output_top;
            view_log *log = v->focus == VIEW_PANE_LOCALS    ? &v->locals
                            : v->focus == VIEW_PANE_WATCHES ? &v->watches
                                                            : &v->output;
            long      all = (long)view_log_rows(log, pane(v->focus)->columns);
            long      to  = (long)*top + by;

            if(to > all - pane_rows(v->focus)) to = all - pane_rows(v->focus);
            if(to < 0) to = 0;

            *top = (size_t)to;
            return;
        }
    }
}

/** Handles a key; false when it is none of the view's. */
static void key(const tui_event *e)
{
    bool alt = e->modifiers & TUI_MOD_ALT, ctrl = e->modifiers & TUI_MOD_CTRL;
    long page = pane(v->focus)->shown ? pane_rows(v->focus) - 1 : 1;

    if(page < 1) page = 1;

    switch(e->key)
    {
        case TUI_KEY_F1:
            help();
            return;
        case TUI_KEY_F1 + 1:
            toggle_breakpoint();
            return;
        case TUI_KEY_F1 + 2:
            v->mixed_forced = !v->mixed_forced;
            v->followed_any = false;
            follow();
            return;
        case TUI_KEY_F1 + 3:
            run_to_cursor();
            return;
        case TUI_KEY_F1 + 4:
            if(alt)
            {
                program_screen();
                return;
            }

            v->zoomed = v->zoomed == VIEW_PANES ? v->focus : VIEW_PANES;
            view_layout_make(v->screen.columns, v->screen.rows, v->zoomed, &v->layout);
            output_to_end();
            code_show(v->cursor);
            return;
        case TUI_KEY_F1 + 5:
            if(v->zoomed == VIEW_PANES) next_pane(e->modifiers & TUI_MOD_SHIFT ? -1 : 1);

            return;
        case TUI_KEY_F1 + 6:
            run_line(alt || mixed() ? "T" : ".S");
            return;
        case TUI_KEY_F1 + 7:
            run_line(alt ? ".O" : mixed() ? "P" : ".N");
            return;
        case TUI_KEY_F1 + 8:
            run_line("G");
            return;
        case '\t':
            if(v->zoomed == VIEW_PANES) next_pane(1);

            return;
        case TUI_KEY_BACKTAB:
            if(v->zoomed == VIEW_PANES) next_pane(-1);

            return;
        case TUI_KEY_UP:
            move(-1);
            return;
        case TUI_KEY_DOWN:
            move(1);
            return;
        case TUI_KEY_PAGE_UP:
            move(-page);
            return;
        case TUI_KEY_PAGE_DOWN:
            move(page);
            return;
        default:
            break;
    }

    if(alt && e->key == 'X')
    {
        v->leave = true;
        return;
    }

    // Ctrl+G is the character 7.
    if(e->key == 7 || (ctrl && (e->key == 'G' || e->key == 'g')))
    {
        if(v->focus == VIEW_PANE_CODE || v->focus == VIEW_PANE_MEMORY) go_to();

        return;
    }

    if(alt || ctrl) return;

    if(view_edit_key(&v->edit, e->key) == VIEW_EDIT_ENTER)
    {
        char line[VIEW_LINE_SIZE];

        snprintf(line, sizeof(line), "%s", v->edit.text);
        view_edit_clear(&v->edit);
        run_line(line);
    }
}

// ----- .VIEW

static void view_free(void)
{
    for(unsigned i = 0; i < SOURCE_FILES; i++) source_free(&v->sources[i]);

    if(v->pane_file) fclose(v->pane_file);

    remove(v->pane_path);
    remove(v->output_path);
    free(v->rows);
    free(v);
    v = NULL;
}

bool view_command(const char *args)
{
    while(*args == ' ' || *args == '\t') args++;

    if(*args) return false;

    v = calloc(1, sizeof(*v));

    if(!v || !(v->rows = malloc(MAX_ROWS * sizeof(*v->rows))))
    {
        free(v);
        v = NULL;
        printf("Insufficient memory\n");
        return true;
    }

    v->zoomed       = VIEW_PANES;
    v->focus        = VIEW_PANE_CODE;
    v->saved_output = -1;
    v->capture      = -1;
    remember_registers();
    temporary(v->pane_path, sizeof(v->pane_path), "DEBUGVW1.TMP");
    temporary(v->output_path, sizeof(v->output_path), "DEBUGVW2.TMP");
    v->pane_file = fopen(v->pane_path, "w+b");

    if(!screen_open())
    {
        dos64_video_mode mode;

        if(dos64_video_get_mode(&mode) >= 0 && (mode.columns < VIEW_MIN_COLUMNS || mode.rows < VIEW_MIN_ROWS))
            printf("The view needs a screen of %u columns and %u rows\n", VIEW_MIN_COLUMNS, VIEW_MIN_ROWS);
        else
            printf("Cannot show the view\n");

        view_free();
        return true;
    }

    follow();

    while(!v->leave)
    {
        tui_event e;

        draw();

        if(!tui_event_next(&v->screen, &e, true)) continue;

        if(e.kind == TUI_EVENT_KEY) key(&e);
    }

    screen_close();
    view_free();
    return true;
}
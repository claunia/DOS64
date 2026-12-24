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
 * @file stack.c
 * @brief The stopped program's call stack: walked with the images' call frame information, chosen, and shown.
 */

#include "stack.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define TEXT_SIZE 1024

// ----- The images' call frame information

static bool stack_read_memory(void *user, uint64_t address, void *buffer, size_t size)
{
    dbg_stack *stack = user;

    return stack->read_memory && stack->read_memory(stack->user, address, buffer, size);
}

/** Reads the CFI of image @p index: its .eh_frame from the program, its .debug_frame from its file. */
static stk_tables *tables_of(dbg_stack *stack, size_t index)
{
    stk_tables      *t     = &stack->tables[index];
    const src_image *image = &stack->session->images[index];

    if(t->made) return t;

    t->made = true;

    // .eh_frame as the program has it: the loader relocated its absolute pointers.
    const pefile_section *eh = pefile_find(&image->info.pe, ".eh_frame");

    if(eh && eh->virtual_size && (t->eh_bytes = malloc(eh->virtual_size)) != NULL)
    {
        uint64_t address = image->base + eh->virtual_address;

        if(stack_read_memory(stack, address, t->eh_bytes, eh->virtual_size))
        {
            t->eh             = (cfi_table){0};
            t->eh.data        = t->eh_bytes;
            t->eh.size        = eh->virtual_size;
            t->eh.eh          = true;
            t->eh.address     = address;
            t->eh.bias        = 0;
            t->eh.text_base   = image->base;
            t->eh.user        = stack;
            t->eh.read_memory = stack_read_memory;
            cfi_table_index(&t->eh);
            t->has_eh = true;
        }
        else
        {
            free(t->eh_bytes);
            t->eh_bytes = NULL;
        }
    }

    // .debug_frame is not loaded: the file's, moved by the image's bias.
    const uint8_t *bytes;
    size_t         size;

    if(pefile_section_bytes(&image->info.pe, ".debug_frame", &bytes, &size))
    {
        const pefile_section *section = pefile_find(&image->info.pe, ".debug_frame");

        t->debug             = (cfi_table){0};
        t->debug.data        = bytes;
        t->debug.size        = size;
        t->debug.eh          = false;
        t->debug.address     = image->info.image_base + section->virtual_address + image->bias;
        t->debug.bias        = image->bias;
        t->debug.text_base   = image->base;
        t->debug.user        = stack;
        t->debug.read_memory = stack_read_memory;
        cfi_table_index(&t->debug);
        t->has_debug = true;
    }

    return t;
}

static bool stack_find_fde(void *user, uint64_t pc, const cfi_table **table, cfi_fde *fde)
{
    dbg_stack       *stack = user;
    const src_image *image = src_image_at(stack->session, pc);

    if(!image) return false;

    stk_tables *t = tables_of(stack, (size_t)(image - stack->session->images));

    if(t->has_eh && cfi_find_fde(&t->eh, pc, fde) == CFI_OK)
    {
        *table = &t->eh;
        return true;
    }

    if(t->has_debug && cfi_find_fde(&t->debug, pc, fde) == CFI_OK)
    {
        *table = &t->debug;
        return true;
    }

    return false;
}

void stk_init(dbg_stack *stack, const src_session *session, void *user,
              bool (*read_memory)(void *user, uint64_t address, void *buffer, size_t size),
              bool (*write_memory)(void *user, uint64_t address, const void *buffer, size_t size),
              bool (*write_register)(void *user, unsigned reg, uint64_t value))
{
    memset(stack, 0, sizeof(*stack));
    stack->session        = session;
    stack->user           = user;
    stack->read_memory    = read_memory;
    stack->write_memory   = write_memory;
    stack->write_register = write_register;

    stack->unwinder.user        = stack;
    stack->unwinder.read_memory = stack_read_memory;
    stack->unwinder.find_fde    = stack_find_fde;
    stack->unwinder.preserved   = CFI_PRESERVED_DOS64;
}

void stk_forget(dbg_stack *stack)
{
    for(size_t i = 0; i < SRC_MAX_IMAGES; i++)
    {
        stk_tables *t = &stack->tables[i];

        if(t->has_eh) cfi_table_free(&t->eh);
        if(t->has_debug) cfi_table_free(&t->debug);

        free(t->eh_bytes);
        memset(t, 0, sizeof(*t));
    }

    stack->walked = false;
    stack->count  = 0;
    stack->chosen = 0;
}

void stk_stopped(dbg_stack *stack, const cfi_regs *registers)
{
    stack->registers = *registers;
    stack->stopped   = true;
    stack->walked    = false;
    stack->count     = 0;
    stack->chosen    = 0;
}

void stk_ended(dbg_stack *stack)
{
    stack->stopped = false;
    stack->walked  = false;
    stack->count   = 0;
    stack->chosen  = 0;
}

// ----- Walking

/** Adds the frames of one physical frame: the calls inlined at its address, innermost first, then its function. */
static void add_frames(dbg_stack *stack, const cfi_frame *frame, uint32_t physical)
{
    uint64_t            pc     = frame->pc - (frame->exact || !frame->pc ? 0 : 1);
    const src_image    *image  = src_image_at(stack->session, pc);
    uint64_t            linked = image ? pc - image->bias : pc;
    const dbg_function *f      = image ? dbg_function_at(&image->info, linked) : NULL;
    bool                inner  = true;

    do
    {
        if(stack->count == STK_MAX_FRAMES) return;

        stk_frame *s = &stack->frames[stack->count++];

        s->frame    = *frame;
        s->image    = image;
        s->function = f;
        s->physical = physical;
        s->inner    = inner;
        s->linked   = linked;
        inner       = false;

        f = f && f->inlined && f->parent != DBG_NONE ? &image->info.functions[f->parent] : NULL;
    } while(f);
}

size_t stk_walk(dbg_stack *stack)
{
    if(!stack->stopped) return 0;
    if(stack->walked) return stack->count;

    cfi_frame frame;

    stack->walked = true;
    stack->count  = 0;
    stack->end    = CFI_END;

    cfi_frame_start(&frame, &stack->registers);

    for(uint32_t physical = 0; stack->count < STK_MAX_FRAMES; physical++)
    {
        cfi_frame caller;

        add_frames(stack, &frame, physical);

        // The frame's CFA is kept with it, for DW_OP_call_frame_cfa.
        cfi_status status = cfi_step(&stack->unwinder, &frame, &caller);

        for(size_t i = stack->count; i-- > 0 && stack->frames[i].physical == physical;)
        {
            stack->frames[i].frame.cfa_known = frame.cfa_known;
            stack->frames[i].frame.cfa       = frame.cfa;
        }

        if(status != CFI_OK)
        {
            stack->end = status;
            break;
        }

        // A frame pointer that leads out of every image was no frame pointer: the code without CFI that called the
        // frame (a program's entry in the C library) kept something else in RBP.
        if(caller.kind == CFI_FRAME_FRAME_POINTER && !src_image_at(stack->session, caller.pc)) break;

        frame = caller;
    }

    return stack->count;
}

// ----- Envs

static bool stack_write_memory(void *user, uint64_t address, const void *buffer, size_t size)
{
    dbg_stack *stack = user;

    return stack->write_memory && stack->write_memory(stack->user, address, buffer, size);
}

static bool stack_write_register(void *user, unsigned reg, uint64_t value)
{
    dbg_stack *stack = user;

    if(!stack->write_register || !stack->write_register(stack->user, reg, value)) return false;

    // The stopped program's registers, and the frames of its stopped function.
    cfi_regs_set(&stack->registers, reg, value);

    for(size_t i = 0; i < stack->count && !stack->frames[i].physical; i++)
        cfi_regs_set(&stack->frames[i].frame.regs, reg, value);

    return true;
}

void stk_env(dbg_stack *stack, size_t index, dbg_expr_env *env)
{
    memset(env, 0, sizeof(*env));
    env->session      = stack->session;
    env->user         = stack;
    env->read_memory  = stack_read_memory;
    env->write_memory = stack_write_memory;
    env->unwinder     = &stack->unwinder;

    if(index >= stk_walk(stack)) return;

    stk_frame *f = &stack->frames[index];

    env->frame    = &f->frame;
    env->image    = f->image;
    env->function = f->function;

    // Registers are set in the stopped function only: a caller's are saved where its callees put them.
    if(!f->physical) env->write_register = stack_write_register;
}

void stk_chosen_env(dbg_stack *stack, dbg_expr_env *env) { stk_env(stack, stack->chosen, env); }

// ----- Showing

/** A function's name before its parameters: from the end, the parenthesis that opens them. */
static void short_name(const dbg_function *f, char *out, size_t size)
{
    const char *name  = f->display_name ? f->display_name : f->name ? f->name : "?";
    const char *close = strrchr(name, ')');
    int         depth = 0;

    snprintf(out, size, "%s", name);

    if(!close) return;

    for(size_t i = (size_t)(close - name) + 1; i-- > 0;)
    {
        if(name[i] == ')')
            depth++;
        else if(name[i] == '(' && !--depth)
        {
            if(i < size) out[i] = 0;
            return;
        }
    }
}

/** The file and line of frame @p index: where it stopped or calls, or for an inlined call's caller, the call. */
static bool frame_position(const dbg_stack *stack, size_t index, const char **file, uint32_t *line)
{
    const stk_frame *f = &stack->frames[index];

    if(!f->image) return false;

    if(f->inner)
    {
        dbg_line where;

        if(!dbg_line_at(&f->image->info, f->linked, &where)) return false;

        *file = where.file;
        *line = where.line;
        return true;
    }

    // The call inlined into this frame's function: the frame below.
    const dbg_function *callee = stack->frames[index - 1].function;

    if(!callee || callee->call_file == DBG_NONE) return false;

    *file = f->image->info.files[callee->call_file];
    *line = callee->call_line;
    return true;
}

/** The base name of a path. */
static const char *base_name(const char *path)
{
    const char *slash = strrchr(path, '\\');

    if(!slash) slash = strrchr(path, '/');

    return slash ? slash + 1 : path;
}

void stk_show_frame(dbg_stack *stack, size_t index, FILE *out)
{
    stk_frame *f = &stack->frames[index];
    char       text[TEXT_SIZE];

    fprintf(out, "%c%-2u %016llX  ", index == stack->chosen ? '>' : ' ', (unsigned)index,
            (unsigned long long)f->frame.pc);

    if(f->function)
    {
        dbg_expr_env env;
        uint32_t     fi    = dbg_function_index(&f->image->info, f->function);
        bool         first = true;

        short_name(f->function, text, sizeof(text));
        fprintf(out, "%s(", text);
        stk_env(stack, index, &env);

        for(size_t i = 0; i < f->image->info.variable_count; i++)
        {
            const dbg_variable *v = &f->image->info.variables[i];

            if(v->function != fi || v->kind != DBG_VARIABLE_ARGUMENT) continue;

            dbg_expr_variable_text(&env, f->image, v, true, text, sizeof(text));
            fprintf(out, "%s%s", first ? "" : ", ", text);
            first = false;
        }

        fprintf(out, ")%s", f->function->inlined ? " inlined" : "");

        const char *file;
        uint32_t    line;

        if(frame_position(stack, index, &file, &line)) fprintf(out, "  %s:%u", file ? file : "?", (unsigned)line);
    }
    else if(src_symbolize(stack->session, f->frame.pc, text, sizeof(text)))
        fprintf(out, "%s  %s", text, f->image ? base_name(f->image->path) : "");
    else if(f->image)
        fprintf(out, "%s+%llX", base_name(f->image->path), (unsigned long long)(f->frame.pc - f->image->base));
    else
        fprintf(out, "??");

    if(f->frame.kind == CFI_FRAME_FRAME_POINTER && f->inner) fprintf(out, "  (by the frame pointer)");

    fprintf(out, "\n");
}

void stk_backtrace(dbg_stack *stack, FILE *out)
{
    if(!stack->stopped)
    {
        fprintf(out, "No program is stopped\n");
        return;
    }

    size_t count = stk_walk(stack);

    for(size_t i = 0; i < count; i++) stk_show_frame(stack, i, out);

    if(count == STK_MAX_FRAMES)
        fprintf(out, "More frames follow\n");
    else if(stack->end != CFI_END)
        fprintf(out, "The stack cannot be followed further\n");
}

bool stk_choose(dbg_stack *stack, const char *args, FILE *out)
{
    while(*args == ' ' || *args == '\t') args++;

    if(!stack->stopped)
    {
        fprintf(out, "No program is stopped\n");
        return true;
    }

    size_t count = stk_walk(stack);

    if(*args)
    {
        char         *end;
        unsigned long n = strtoul(args, &end, 0);

        while(*end == ' ' || *end == '\t') end++;

        if(!isdigit((unsigned char)*args) || *end) return false;

        if(n >= count)
        {
            fprintf(out, "There are %u frames\n", (unsigned)count);
            return true;
        }

        stack->chosen = n;
    }

    if(count) stk_show_frame(stack, stack->chosen, out);

    return true;
}

void stk_locals(dbg_stack *stack, FILE *out)
{
    if(!stack->stopped)
    {
        fprintf(out, "No program is stopped\n");
        return;
    }

    if(stack->chosen >= stk_walk(stack) || !stack->frames[stack->chosen].function)
    {
        fprintf(out, "No debugging information for this frame\n");
        return;
    }

    stk_frame      *f    = &stack->frames[stack->chosen];
    const dbg_info *info = &f->image->info;
    uint32_t        fi   = dbg_function_index(info, f->function);
    dbg_expr_env    env;
    char            text[TEXT_SIZE * 4];
    bool            any = false;

    stk_env(stack, stack->chosen, &env);

    // The arguments, then the locals seen at the frame's address, then the function's statics.
    for(int pass = 0; pass < 3; pass++)
        for(size_t i = 0; i < info->variable_count; i++)
        {
            const dbg_variable *v    = &info->variables[i];
            dbg_variable_kind   want = pass == 0   ? DBG_VARIABLE_ARGUMENT
                                       : pass == 1 ? DBG_VARIABLE_LOCAL
                                                   : DBG_VARIABLE_STATIC;

            if(v->function != fi || v->kind != want || !dbg_expr_in_scope(info, v, f->linked)) continue;

            dbg_expr_variable_text(&env, f->image, v, false, text, sizeof(text));
            fprintf(out, "%s%s\n", pass == 2 ? "static " : "", text);
            any = true;
        }

    if(!any) fprintf(out, "No arguments or locals\n");
}
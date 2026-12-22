// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file parts.c
 * @brief The interpreter's runtime functions of the other parts: ERR and ERROR, the console, LPRINT, files, graphics
 *        and sound (D326).
 *
 * Each RT function of RBIR_RT_LIST_PARTS calls its part's function with the arguments converted, and returns its
 * error number. The variables DRAW's and PLAY's X and = name come from VARPTR$, whose three bytes are the variable's
 * type and VARPTR, as QBasic's, which the machine notes with the variable so that it finds it again.
 */

#include "interp/internal.h"

#include "common/errors.h"
#include "screen/text.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---- Helpers ---------------------------------------------------------------------------------------------------- */

static long int_at(rbi_machine *m, uint32_t pc, uint32_t i) { return (long)rbi_int_arg(m, pc, i); }

static int32_t long_at(rbi_machine *m, uint32_t pc, uint32_t i)
{
    rbrt_num n = rbi_num_arg(m, pc, i);
    return n.type == RB_LONG ? n.l : n.type == RB_INTEGER ? n.i : (int32_t)rbrt_value(n);
}

static bool given(int mask, int bit) { return (mask >> bit) & 1; }

static rbg_coord coord(rbi_machine *m, uint32_t pc, uint32_t i, bool step)
{
    rbg_coord c = {rbi_dbl_arg(m, pc, i), rbi_dbl_arg(m, pc, i + 1), step};
    return c;
}

static int set_string(rbi_machine *m, void *dst, const void *data, size_t len)
{ return rbrt_str_set(&m->heap, dst, data, len); }

/** The bytes from an array's element to the end of the array: GET's, PUT's and PALETTE USING's buffer. */
static int array_tail(rbi_machine *m, uint32_t pc, uint32_t i, uint8_t **data, size_t *len)
{
    rbir_array *a = rbi_obj(m, rbi_arg(m, pc, i)->a);
    if(!a->data) return RB_ERR_SUBSCRIPT_OUT_OF_RANGE;
    // The array named alone, without an element: from its first
    const rbir_insn *el  = rbi_arg(m, pc, i + 1);
    uint8_t         *e   = el->t == RBIR_ARR ? (uint8_t *)a->data : rbi_addr(m, el->a);
    uint8_t         *end = (uint8_t *)a->data + (size_t)a->count * a->esize;
    if(e < (uint8_t *)a->data || e >= end) return RB_ERR_SUBSCRIPT_OUT_OF_RANGE;
    *data = e;
    *len  = (size_t)(end - e);
    return RB_OK;
}

static void screen_sink(void *ctx, const uint8_t *data, size_t len)
{
    rbi_machine *m = ctx;
    // FILES ends its lines with CR LF: the CR starts a line on the screen, the LF would start another
    for(size_t i = 0; i < len; i++)
        if(data[i] != '\n') rbs_write(&m->con, data + i, 1);
}

/* ---- LPRINT ----------------------------------------------------------------------------------------------------- */

int rbi_lprint(rbi_machine *m, const uint8_t *text, size_t len)
{
    const rbio_host *h = m->io.host;
    if(!m->printer)
    {
        if(!h->printer_open || !h->printer_write) return RB_ERR_ADVANCED_FEATURE;
        int err = h->printer_open(m->io.ctx, 1, &m->printer);
        if(err == RB_ERR_DEVICE_UNAVAILABLE) rbio_device_error(&m->io, 1, "LPT1");
        if(err) return err;
    }
    for(size_t i = 0; i < len; i++) m->lpos = text[i] == '\r' || text[i] == '\n' ? 0 : m->lpos + 1;
    return len ? h->printer_write(m->io.ctx, m->printer, text, len) : RB_OK;
}

void rbi_lprint_sink(void *ctx, const uint8_t *text, size_t len) { rbi_lprint(ctx, text, len); }

static int lprint_spaces(rbi_machine *m, int n)
{
    static const uint8_t blanks[] = "                ";
    while(n > 0)
    {
        int k   = n > 16 ? 16 : n;
        int err = rbi_lprint(m, blanks, (size_t)k);
        if(err) return err;
        n -= k;
    }
    return RB_OK;
}

static int lprint_newline(rbi_machine *m) { return rbi_lprint(m, (const uint8_t *)"\r\n", 2); }

/** LPRINT's item: on a new line first when it would pass the printer's width, as PRINT does. */
static int lprint_item(rbi_machine *m, const uint8_t *text, size_t len)
{
    if(m->lpos > 0 && (size_t)m->lpos + len > (size_t)m->lwidth)
    {
        int err = lprint_newline(m);
        if(err) return err;
    }
    return rbi_lprint(m, text, len);
}

/* ---- WRITE ------------------------------------------------------------------------------------------------------ */

static int write_screen(rbi_machine *m, const uint8_t *text, size_t len, bool last)
{
    rbs_write(&m->con, text, len);
    if(last)
        rbs_print_end(&m->con);
    else
        rbs_write(&m->con, (const uint8_t *)",", 1);
    return RB_OK;
}

/* ---- VARPTR$ ---------------------------------------------------------------------------------------------------- */

/** QBasic's type byte of VARPTR$. */
static uint8_t varptr_type(rbir_type t)
{
    switch(t)
    {
        case RBIR_I16:
            return 2;
        case RBIR_I32:
            return 20;
        case RBIR_DBL:
            return 8;
        case RBIR_STR:
        case RBIR_FIX:
            return 3;
        default:
            return 4;
    }
}

static int varptr(rbi_machine *m, uint32_t pc, void *dst)
{
    const rbir_insn *a = rbi_arg(m, pc, 0);
    rbir_type        t = (rbir_type)a->t;
    void            *p = t == RBIR_FIX ? rbi_obj(m, a->a) : rbi_addr(m, a->a);
    uint16_t         offset;
    int              err = rbi_hw_varptr(m, a, &offset);
    if(err) return err;
    // The variable at that offset now, which DRAW's and PLAY's X and = read back: the last one VARPTR$ named there
    uint32_t i = 0;
    while(i < m->nrefs && m->refs[i].offset != offset) i++;
    if(i == m->nrefs)
    {
        if(m->nrefs == 65536) return RB_ERR_OUT_OF_MEMORY;
        if(m->nrefs == m->crefs)
        {
            uint32_t        cap = m->crefs ? m->crefs * 2 : 16;
            struct rbi_ref *n   = realloc(m->refs, cap * sizeof *n);
            if(!n) return RB_ERR_OUT_OF_MEMORY;
            m->refs  = n;
            m->crefs = cap;
        }
        m->nrefs++;
    }
    m->refs[i]       = (struct rbi_ref){p, (uint8_t)t, (uint32_t)a->c, offset};
    uint8_t bytes[3] = {varptr_type(t), (uint8_t)(offset & 0xFF), (uint8_t)(offset >> 8)};
    return set_string(m, dst, bytes, 3);
}

static const struct rbi_ref *ref_of(rbi_machine *m, const unsigned char ref[3])
{
    uint16_t offset = (uint16_t)(ref[1] | ref[2] << 8);
    for(uint32_t i = 0; i < m->nrefs; i++)
        if(m->refs[i].offset == offset && varptr_type((rbir_type)m->refs[i].type) == ref[0]) return &m->refs[i];
    return NULL;
}

static int ref_string(rbi_machine *m, const unsigned char ref[3], const uint8_t **text, size_t *len)
{
    const struct rbi_ref *r = ref_of(m, ref);
    if(!r || ref[0] != 3) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    if(r->type == RBIR_FIX)
    {
        *text = r->p;
        *len  = r->width;
        return RB_OK;
    }
    const rbrt_str *s = r->p;
    *text             = s->data;
    *len              = s->len;
    return RB_OK;
}

static int ref_number(rbi_machine *m, const unsigned char ref[3], double *value)
{
    const struct rbi_ref *r = ref_of(m, ref);
    if(!r || ref[0] == 3) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    switch((rbir_type)r->type)
    {
        case RBIR_I16:
        {
            int16_t v;
            memcpy(&v, r->p, sizeof v);
            *value = v;
            break;
        }
        case RBIR_I32:
        {
            int32_t v;
            memcpy(&v, r->p, sizeof v);
            *value = v;
            break;
        }
        case RBIR_F32:
        {
            float v;
            memcpy(&v, r->p, sizeof v);
            *value = v;
            break;
        }
        default:
            memcpy(value, r->p, sizeof *value);
            break;
    }
    return RB_OK;
}

static int draw_string(void *ctx, const unsigned char ref[3], const char **text, size_t *length)
{
    const uint8_t *t;
    int            err = ref_string(ctx, ref, &t, length);
    *text              = (const char *)t;
    return err;
}

static int draw_number(void *ctx, const unsigned char ref[3], double *value) { return ref_number(ctx, ref, value); }

static int play_resolve(void *ctx, const uint8_t ref[3], rbsnd_value *out)
{
    memset(out, 0, sizeof *out);
    if(ref[0] == 3)
    {
        out->is_string = true;
        return ref_string(ctx, ref, &out->s, &out->len);
    }
    return ref_number(ctx, ref, &out->number);
}

/* ---- RANDOMIZE -------------------------------------------------------------------------------------------------- */

/** RANDOMIZE alone asks for the seed, an INTEGER, and after a wrong answer asks again with "? " alone. */
static int randomize_ask(rbi_machine *m)
{
    static const char first[] = "Random-number seed (-32768 to 32767)? ";
    const char       *prompt  = first;
    for(;;)
    {
        const uint8_t *text;
        size_t         len;
        int            err = rbs_line_input(&m->con, (const uint8_t *)prompt, strlen(prompt), false, &text, &len);
        if(err) return err;
        rbrt_num n = rbrt_integer(0);
        size_t   i = 0;
        while(i < len && text[i] == ' ') i++;
        err = i == len ? RB_OK : rbrt_input_number(text, len, RB_INTEGER, &n);
        if(err == RB_OK)
        {
            // The INTEGER typed is the seed's middle bits itself, where RANDOMIZE n mixes a DOUBLE's (measured)
            m->rnd.seed = (m->rnd.seed & 0xFFu) | ((uint32_t)(uint16_t)n.i << 8);
            return RB_OK;
        }
        if(err != RBRT_REDO && err != RB_ERR_OVERFLOW) return err;
        rbs_print_end(&m->con);
        if(err == RB_ERR_OVERFLOW)
        {
            rbs_write(&m->con, (const uint8_t *)"Overflow", 8);
            rbs_print_end(&m->con);
        }
        rbs_write(&m->con, (const uint8_t *)"Redo from start", 15);
        rbs_print_end(&m->con);
        prompt = "? ";
    }
}

/* ---- Files ------------------------------------------------------------------------------------------------------ */

static int input_file(rbi_machine *m, uint32_t pc, bool line)
{
    int              n = rbi_int_arg(m, pc, 0);
    const rbir_insn *a = rbi_arg(m, pc, 1);
    if(a->t == RBIR_STR)
        return line ? rbio_line_input(&m->io, n, rbi_addr(m, a->a)) : rbio_input_string(&m->io, n, rbi_addr(m, a->a));
    if(a->t == RBIR_FIX)
    {
        rbrt_str tmp = {0};
        int      err = line ? rbio_line_input(&m->io, n, &tmp) : rbio_input_string(&m->io, n, &tmp);
        if(!err) rbrt_fixed_assign(rbi_obj(m, a->a), (size_t)a->c, &tmp);
        rbrt_str_free(&m->heap, &tmp);
        return err;
    }
    rbrt_num v;
    int      err = rbio_input_number(&m->io, n, rbi_basic_type((rbir_type)a->t), &v);
    return err ? err : rbi_assign_number(m, a, v);
}

static int get_put(rbi_machine *m, uint32_t pc, bool get)
{
    int              n   = rbi_int_arg(m, pc, 0);
    int32_t          pos = long_at(m, pc, 1);
    const rbir_insn *a   = rbi_arg(m, pc, 2);
    switch((rbir_type)a->t)
    {
        case RBIR_STR:
            return get ? rbio_get_string(&m->io, n, pos, rbi_addr(m, a->a))
                       : rbio_put_string(&m->io, n, pos, rbi_addr(m, a->a));
        case RBIR_FIX:
        case RBIR_REC:
            return get ? rbio_get_data(&m->io, n, pos, rbi_obj(m, a->a), (size_t)a->c)
                       : rbio_put_data(&m->io, n, pos, rbi_obj(m, a->a), (size_t)a->c);
        default:
        {
            size_t size = rbir_type_size((rbir_type)a->t);
            return get ? rbio_get_data(&m->io, n, pos, rbi_addr(m, a->a), size)
                       : rbio_put_data(&m->io, n, pos, rbi_addr(m, a->a), size);
        }
    }
}

/* ---- Graphics --------------------------------------------------------------------------------------------------- */

static int palette_using(rbi_machine *m, uint32_t pc)
{
    uint8_t *data;
    size_t   len;
    int      err = array_tail(m, pc, 0, &data, &len);
    if(err) return err;
    rbir_array *a     = rbi_obj(m, rbi_arg(m, pc, 0)->a);
    size_t      count = len / a->esize;
    int32_t    *c     = malloc((count ? count : 1) * sizeof *c);
    if(!c) return RB_ERR_OUT_OF_MEMORY;
    for(size_t i = 0; i < count; i++)
    {
        const uint8_t *e = data + i * a->esize;
        if(a->etype == RBIR_I16)
        {
            int16_t v;
            memcpy(&v, e, sizeof v);
            c[i] = v;
        }
        else if(a->etype == RBIR_I32)
            memcpy(&c[i], e, sizeof c[i]);
        else
        {
            free(c);
            return RB_ERR_TYPE_MISMATCH;
        }
    }
    err = rbg_palette_using(&m->gfx, c, count);
    free(c);
    return err;
}

/* ---- The functions ---------------------------------------------------------------------------------------------- */

int rbi_runtime_parts(rbi_machine *m, const rbir_insn *in, uint32_t pc, void *dst)
{
    rbs_console *c = &m->con;
    switch((rbir_rt)in->b)
    {
        /* Errors */
        case RBIR_RT_ERR:
            *(int16_t *)dst = (int16_t)m->err;
            return RB_OK;
        case RBIR_RT_ERL:
            *(int32_t *)dst = m->erl;
            return RB_OK;
        case RBIR_RT_ERROR:
            return rb_error_raised(rbi_int_arg(m, pc, 0));

        /* The console */
        case RBIR_RT_CLS:
            return rbs_cls(c, int_at(m, pc, 0));
        case RBIR_RT_SCREEN:
        {
            int mask = rbi_int_arg(m, pc, 0);
            return rbs_screen_switch(c, given(mask, 0) ? int_at(m, pc, 1) : -1, given(mask, 1) ? int_at(m, pc, 2) : -1,
                                     given(mask, 2) ? int_at(m, pc, 3) : -1, given(mask, 3) ? int_at(m, pc, 4) : -1);
        }
        case RBIR_RT_COLOR:
        {
            int mask = rbi_int_arg(m, pc, 0);
            return rbs_color(c, given(mask, 0), int_at(m, pc, 1), given(mask, 1), int_at(m, pc, 2), given(mask, 2),
                             int_at(m, pc, 3));
        }
        case RBIR_RT_LOCATE:
        {
            int mask = rbi_int_arg(m, pc, 0);
            return rbs_locate(c, given(mask, 0), int_at(m, pc, 1), given(mask, 1), int_at(m, pc, 2), given(mask, 2),
                              int_at(m, pc, 3), given(mask, 3), int_at(m, pc, 4), given(mask, 4), int_at(m, pc, 5));
        }
        case RBIR_RT_WIDTH:
        {
            int mask = rbi_int_arg(m, pc, 0);
            return rbs_width(c, given(mask, 0) ? int_at(m, pc, 1) : -1, given(mask, 1) ? int_at(m, pc, 2) : -1);
        }
        case RBIR_RT_WIDTH_FILE:
            return rbio_width(&m->io, rbi_int_arg(m, pc, 0), rbi_int_arg(m, pc, 1));
        case RBIR_RT_WIDTH_DEVICE:
        {
            rbrt_str *d = rbi_str_arg(m, pc, 0);
            int       w = rbi_int_arg(m, pc, 1);
            if(w < 1 || w > 255) return RB_ERR_ILLEGAL_FUNCTION_CALL;
            if(d->len == 5 && !memcmp(d->data, "SCRN:", 5)) return rbs_width(c, w, -1);
            if(d->len == 5 && !memcmp(d->data, "LPT1:", 5)) m->lwidth = w;
            return RB_OK;
        }
        case RBIR_RT_WIDTH_LPRINT:
        {
            int w = rbi_int_arg(m, pc, 0);
            if(w < 1 || w > 255) return RB_ERR_ILLEGAL_FUNCTION_CALL;
            m->lwidth = w;
            return RB_OK;
        }
        case RBIR_RT_VIEW_PRINT:
            return rbs_view_print(c, rbi_int_arg(m, pc, 0) != 0, int_at(m, pc, 1), int_at(m, pc, 2));
        case RBIR_RT_PCOPY:
            return rbs_pcopy(c, int_at(m, pc, 0), int_at(m, pc, 1));
        case RBIR_RT_CSRLIN:
            *(int16_t *)dst = (int16_t)rbs_csrlin(c);
            return RB_OK;
        case RBIR_RT_SCREEN_FN:
        case RBIR_RT_SCREEN_ATTR:
        {
            int r, err = rbs_screen_fn(c, int_at(m, pc, 0), int_at(m, pc, 1), in->b == RBIR_RT_SCREEN_ATTR,
                                       in->b == RBIR_RT_SCREEN_ATTR ? int_at(m, pc, 2) : 0, &r);
            if(!err) *(int16_t *)dst = (int16_t)r;
            return err;
        }
        case RBIR_RT_KEY_SET:
        {
            rbrt_str *s = rbi_str_arg(m, pc, 1);
            return rbs_key_set(c, int_at(m, pc, 0), s->data, s->len);
        }
        case RBIR_RT_KEY_LINE:
            rbs_key_line(c, rbi_int_arg(m, pc, 0) != 0);
            return RB_OK;
        case RBIR_RT_KEY_LIST:
            rbs_key_list(c);
            return RB_OK;
        case RBIR_RT_DATE:
        {
            char t[11];
            rbs_date(c, t);
            return set_string(m, dst, t, 10);
        }
        case RBIR_RT_TIME:
        {
            char t[9];
            rbs_time(c, t);
            return set_string(m, dst, t, 8);
        }
        case RBIR_RT_DATE_SET:
        case RBIR_RT_TIME_SET:
        {
            rbrt_str *s = rbi_str_arg(m, pc, 0);
            return in->b == RBIR_RT_DATE_SET ? rbs_set_date(c, s->data, s->len) : rbs_set_time(c, s->data, s->len);
        }
        case RBIR_RT_INPUT_CHARS:
        {
            long n = int_at(m, pc, 0);
            if(n < 1 || n > RB_STRING_MAX) return RB_ERR_ILLEGAL_FUNCTION_CALL;
            uint8_t *buf = malloc((size_t)n);
            if(!buf) return RB_ERR_OUT_OF_MEMORY;
            int err = rbs_input_chars(c, n, buf);
            if(!err) err = set_string(m, dst, buf, (size_t)n);
            free(buf);
            return err;
        }
        case RBIR_RT_INPUT_CHARS_FILE:
            return rbio_input_chars(&m->io, rbi_int_arg(m, pc, 1), rbi_int_arg(m, pc, 0), dst);
        case RBIR_RT_SLEEP:
            return rbi_sleep(m, rbi_int_arg(m, pc, 0) != 0, long_at(m, pc, 1));
        case RBIR_RT_RANDOMIZE_ASK:
            return randomize_ask(m);

        /* Sound */
        case RBIR_RT_BEEP:
        case RBIR_RT_SOUND:
        case RBIR_RT_PLAY:
        {
            int err;
            rbi_music_sync(m);
            if(in->b == RBIR_RT_BEEP)
                err = rbsnd_beep(&m->snd);
            else if(in->b == RBIR_RT_SOUND)
            {
                double f = rbi_dbl_arg(m, pc, 0);
                err      = f < -32768 || f > 32767 ? RB_ERR_OVERFLOW
                                                   : rbsnd_sound(&m->snd, (int)lrint(f), rbi_dbl_arg(m, pc, 1));
            }
            else
            {
                rbrt_str  *s    = rbi_str_arg(m, pc, 0);
                rbsnd_vars vars = {m, play_resolve};
                err             = rbsnd_play(&m->snd, s->data, s->len, &vars);
            }
            // The music's waits let the time pass: the clock starts from now
            m->music_last  = m->snd.playing || m->snd.count ? rbi_clock(m) : -1;
            m->music_ticks = 0;
            return err;
        }
        case RBIR_RT_PLAY_FN:
        {
            rbi_music_sync(m);
            return rbsnd_notes(&m->snd, rbi_int_arg(m, pc, 0), dst);
        }
        case RBIR_RT_DRAW:
        {
            rbrt_str    *s   = rbi_str_arg(m, pc, 0);
            rbg_draw_env env = {m, draw_string, draw_number};
            return rbg_draw(&m->gfx, (const char *)s->data, s->len, &env);
        }
        case RBIR_RT_VARPTR_STR:
            return varptr(m, pc, dst);

        /* LPRINT */
        case RBIR_RT_LPRINT_NUM:
        {
            char   text[RBRT_NUMBER_TEXT_MAX + 1];
            size_t len;
            int    err = rbrt_number_text(rbi_num_arg(m, pc, 0), text, &len);
            if(err) return err;
            text[len++] = ' ';
            return lprint_item(m, (const uint8_t *)text, len);
        }
        case RBIR_RT_LPRINT_STR:
        {
            rbrt_str *s = rbi_str_arg(m, pc, 0);
            return lprint_item(m, s->data, s->len);
        }
        case RBIR_RT_LPRINT_COMMA:
        {
            int next = (m->lpos / 14 + 1) * 14;
            return next + 14 > m->lwidth ? lprint_newline(m) : lprint_spaces(m, next - m->lpos);
        }
        case RBIR_RT_LPRINT_TAB:
        {
            long n = int_at(m, pc, 0);
            while(n > m->lwidth) n -= m->lwidth;
            if(n < 1) n = 1;
            if(m->lpos > n - 1)
            {
                int err = lprint_newline(m);
                if(err) return err;
            }
            return lprint_spaces(m, (int)n - 1 - m->lpos);
        }
        case RBIR_RT_LPRINT_SPC:
        {
            long n = int_at(m, pc, 0);
            if(n < 0) n = 0;
            return lprint_spaces(m, (int)(n % m->lwidth));
        }
        case RBIR_RT_LPRINT_END:
            return lprint_newline(m);
        case RBIR_RT_LPOS:
            *(int16_t *)dst = (int16_t)(m->lpos + 1);
            return RB_OK;
        case RBIR_RT_USING_TO:
            m->using_to = rbi_int_arg(m, pc, 0);
            return RB_OK;

        /* WRITE and PRINT # */
        case RBIR_RT_WRITE_NUM:
        {
            int  f    = rbi_int_arg(m, pc, 0);
            bool last = rbi_int_arg(m, pc, 2) != 0;
            if(f) return rbio_write_number(&m->io, f, rbi_num_arg(m, pc, 1), last);
            char   text[RBRT_NUMBER_TEXT_MAX + 1];
            size_t len;
            int    err = rbrt_number_text(rbi_num_arg(m, pc, 1), text, &len);
            if(err) return err;
            size_t skip = text[0] == ' ';
            return write_screen(m, (const uint8_t *)text + skip, len - skip, last);
        }
        case RBIR_RT_WRITE_STR:
        {
            int       f    = rbi_int_arg(m, pc, 0);
            bool      last = rbi_int_arg(m, pc, 2) != 0;
            rbrt_str *s    = rbi_str_arg(m, pc, 1);
            if(f) return rbio_write_string(&m->io, f, s->data, s->len, last);
            rbs_write(c, (const uint8_t *)"\"", 1);
            rbs_write(c, s->data, s->len);
            return write_screen(m, (const uint8_t *)"\"", 1, last);
        }
        case RBIR_RT_WRITE_END:
        {
            int f = rbi_int_arg(m, pc, 0);
            if(f) return rbio_write_newline(&m->io, f);
            rbs_print_end(c);
            return RB_OK;
        }
        case RBIR_RT_PRINTF_NUM:
            return rbio_print_number(&m->io, rbi_int_arg(m, pc, 0), rbi_num_arg(m, pc, 1));
        case RBIR_RT_PRINTF_STR:
        {
            rbrt_str *s = rbi_str_arg(m, pc, 1);
            return rbio_print_string(&m->io, rbi_int_arg(m, pc, 0), s->data, s->len);
        }
        case RBIR_RT_PRINTF_COMMA:
            return rbio_print_comma(&m->io, rbi_int_arg(m, pc, 0));
        case RBIR_RT_PRINTF_TAB:
            return rbio_print_tab(&m->io, rbi_int_arg(m, pc, 0), rbi_int_arg(m, pc, 1));
        case RBIR_RT_PRINTF_SPC:
            return rbio_print_spc(&m->io, rbi_int_arg(m, pc, 0), rbi_int_arg(m, pc, 1));
        case RBIR_RT_PRINTF_END:
            return rbio_print_newline(&m->io, rbi_int_arg(m, pc, 0));
        case RBIR_RT_INPUT_FILE:
            return input_file(m, pc, false);
        case RBIR_RT_LINE_INPUT_FILE:
            return input_file(m, pc, true);

        /* Files */
        case RBIR_RT_OPEN:
            return rbio_open(&m->io, rbi_str_arg(m, pc, 0), (rbio_mode)rbi_int_arg(m, pc, 1),
                             (unsigned)rbi_int_arg(m, pc, 2), (rbio_share)rbi_int_arg(m, pc, 3), rbi_int_arg(m, pc, 4),
                             long_at(m, pc, 5));
        case RBIR_RT_OPEN_OLD:
            return rbio_open_old(&m->io, rbi_str_arg(m, pc, 0), rbi_int_arg(m, pc, 1), rbi_str_arg(m, pc, 2),
                                 long_at(m, pc, 3));
        case RBIR_RT_CLOSE:
            return rbio_close(&m->io, rbi_int_arg(m, pc, 0));
        case RBIR_RT_CLOSE_ALL:
            return rbio_close_all(&m->io);
        case RBIR_RT_FREEFILE:
            return rbio_freefile(&m->io, dst);
        case RBIR_RT_EOF:
            return rbio_eof(&m->io, rbi_int_arg(m, pc, 0), dst);
        case RBIR_RT_LOF:
            return rbio_lof(&m->io, rbi_int_arg(m, pc, 0), dst);
        case RBIR_RT_LOC:
            return rbio_loc(&m->io, rbi_int_arg(m, pc, 0), dst);
        case RBIR_RT_SEEK_FN:
            return rbio_seek_pos(&m->io, rbi_int_arg(m, pc, 0), dst);
        case RBIR_RT_SEEK:
            return rbio_seek(&m->io, rbi_int_arg(m, pc, 0), long_at(m, pc, 1));
        case RBIR_RT_LOCK:
        case RBIR_RT_UNLOCK:
            return rbio_lock(&m->io, rbi_int_arg(m, pc, 0), long_at(m, pc, 1), long_at(m, pc, 2),
                             in->b == RBIR_RT_LOCK);
        case RBIR_RT_FIELD:
        {
            int n = rbi_int_arg(m, pc, 0), w = rbi_int_arg(m, pc, 1);
            if(rbi_int_arg(m, pc, 2)) m->field_offset = 0;
            m->fields_used = true;
            int err        = rbio_field(&m->io, n, m->field_offset, w, rbi_addr(m, rbi_arg(m, pc, 3)->a));
            if(!err) m->field_offset += (uint32_t)w;
            return err;
        }
        case RBIR_RT_GET_REC:
            return rbio_get_record(&m->io, rbi_int_arg(m, pc, 0), long_at(m, pc, 1));
        case RBIR_RT_PUT_REC:
            return rbio_put_record(&m->io, rbi_int_arg(m, pc, 0), long_at(m, pc, 1));
        case RBIR_RT_GET_VAR:
            return get_put(m, pc, true);
        case RBIR_RT_PUT_VAR:
            return get_put(m, pc, false);
        case RBIR_RT_KILL:
            return rbio_kill(&m->io, rbi_str_arg(m, pc, 0));
        case RBIR_RT_NAME:
            return rbio_name(&m->io, rbi_str_arg(m, pc, 0), rbi_str_arg(m, pc, 1));
        case RBIR_RT_MKDIR:
            return rbio_mkdir(&m->io, rbi_str_arg(m, pc, 0));
        case RBIR_RT_RMDIR:
            return rbio_rmdir(&m->io, rbi_str_arg(m, pc, 0));
        case RBIR_RT_CHDIR:
            return rbio_chdir(&m->io, rbi_str_arg(m, pc, 0));
        case RBIR_RT_FILES:
        {
            rbrt_str  none = {0};
            rbrt_sink sink = {screen_sink, m};
            return rbio_files(&m->io, rbi_int_arg(m, pc, 0) ? rbi_str_arg(m, pc, 1) : &none, c->cols, &sink);
        }
        case RBIR_RT_SHELL:
        {
            rbrt_str none = {0};
            return rbio_shell(&m->io, rbi_int_arg(m, pc, 0) ? rbi_str_arg(m, pc, 1) : &none);
        }
        case RBIR_RT_ENVIRON:
            return rbio_environ(&m->io, rbi_str_arg(m, pc, 0));
        case RBIR_RT_ENVIRON_NAME:
            return rbio_environ_name(&m->io, rbi_str_arg(m, pc, 0), dst);
        case RBIR_RT_ENVIRON_INDEX:
            return rbio_environ_index(&m->io, rbi_int_arg(m, pc, 0), dst);
        case RBIR_RT_COMMAND:
            return rbio_command(&m->io, dst);
        case RBIR_RT_IOCTL:
        case RBIR_RT_IOCTL_FN:
            return rbio_ioctl(&m->io, rbi_int_arg(m, pc, 0));
        case RBIR_RT_FILEATTR:
            return rbio_fileattr(&m->io, rbi_int_arg(m, pc, 0), rbi_int_arg(m, pc, 1), dst);
        case RBIR_RT_ERDEV:
            *(int16_t *)dst = (int16_t)m->io.erdev;
            return RB_OK;
        case RBIR_RT_ERDEV_STR:
            return rbrt_str_set(&m->heap, dst, (const uint8_t *)m->io.erdev_name, strlen(m->io.erdev_name));

        /* Graphics */
        case RBIR_RT_PSET:
        {
            int f = rbi_int_arg(m, pc, 0);
            return rbg_pset(&m->gfx, coord(m, pc, 1, f & RBIR_G_STEP), f & RBIR_G_COLOR, int_at(m, pc, 3),
                            f & RBIR_G_RESET);
        }
        case RBIR_RT_LINE:
        {
            int            f     = rbi_int_arg(m, pc, 0);
            rbg_coord      from  = coord(m, pc, 1, f & RBIR_G_STEP);
            rbg_line_shape shape = (f & RBIR_G_END) ? RBG_BOX_FILLED : (f & RBIR_G_START) ? RBG_BOX : RBG_LINE;
            return rbg_line(&m->gfx, (f & RBIR_G_FROM) ? &from : NULL, coord(m, pc, 3, f & RBIR_G_STEP2),
                            f & RBIR_G_COLOR, int_at(m, pc, 5), shape, f & RBIR_G_ASPECT, int_at(m, pc, 6));
        }
        case RBIR_RT_CIRCLE:
        {
            int f = rbi_int_arg(m, pc, 0);
            return rbg_circle(&m->gfx, coord(m, pc, 1, f & RBIR_G_STEP), rbi_dbl_arg(m, pc, 3), f & RBIR_G_COLOR,
                              int_at(m, pc, 4), f & RBIR_G_START, rbi_dbl_arg(m, pc, 5), f & RBIR_G_END,
                              rbi_dbl_arg(m, pc, 6), f & RBIR_G_ASPECT, rbi_dbl_arg(m, pc, 7));
        }
        case RBIR_RT_PAINT:
        {
            int       f    = rbi_int_arg(m, pc, 0);
            rbrt_str *tile = rbi_str_arg(m, pc, 4), *back = rbi_str_arg(m, pc, 6);
            return rbg_paint(&m->gfx, coord(m, pc, 1, f & RBIR_G_STEP), f & RBIR_G_COLOR, int_at(m, pc, 3),
                             (f & RBIR_G_TILE) ? (tile->data ? tile->data : (const uint8_t *)"") : NULL, tile->len,
                             f & RBIR_G_START, int_at(m, pc, 5),
                             (f & RBIR_G_END) ? (back->data ? back->data : (const uint8_t *)"") : NULL, back->len);
        }
        case RBIR_RT_VIEW:
        {
            int f = rbi_int_arg(m, pc, 0);
            return rbg_view(&m->gfx, f & RBIR_G_FROM, f & RBIR_G_RESET, rbi_dbl_arg(m, pc, 1), rbi_dbl_arg(m, pc, 2),
                            rbi_dbl_arg(m, pc, 3), rbi_dbl_arg(m, pc, 4), f & RBIR_G_COLOR, int_at(m, pc, 5),
                            f & RBIR_G_END, int_at(m, pc, 6));
        }
        case RBIR_RT_WINDOW:
        {
            int f = rbi_int_arg(m, pc, 0);
            return rbg_window(&m->gfx, f & RBIR_G_FROM, f & RBIR_G_RESET, rbi_dbl_arg(m, pc, 1), rbi_dbl_arg(m, pc, 2),
                              rbi_dbl_arg(m, pc, 3), rbi_dbl_arg(m, pc, 4));
        }
        case RBIR_RT_PALETTE:
            return rbg_palette(&m->gfx, int_at(m, pc, 0), long_at(m, pc, 1));
        case RBIR_RT_PALETTE_RESET:
            return rbg_palette_reset(&m->gfx);
        case RBIR_RT_PALETTE_USING:
            return palette_using(m, pc);
        case RBIR_RT_GGET:
        case RBIR_RT_GPUT:
        {
            int      f = rbi_int_arg(m, pc, 0);
            uint8_t *data;
            size_t   len;
            bool     get = in->b == RBIR_RT_GGET;
            int      err = array_tail(m, pc, get ? 5 : 4, &data, &len);
            if(err) return err;
            if(get)
                return rbg_get(&m->gfx, coord(m, pc, 1, f & RBIR_G_STEP), coord(m, pc, 3, f & RBIR_G_STEP2), data, len);
            return rbg_put(&m->gfx, coord(m, pc, 1, f & RBIR_G_STEP), data, len, (rbg_put_action)int_at(m, pc, 3));
        }
        case RBIR_RT_POINT:
        {
            long r;
            int  err = rbg_point(&m->gfx, rbi_dbl_arg(m, pc, 0), rbi_dbl_arg(m, pc, 1), &r);
            if(!err) *(int16_t *)dst = (int16_t)r;
            return err;
        }
        case RBIR_RT_POINT_CURSOR:
        case RBIR_RT_PMAP:
        {
            double r;
            int    err = in->b == RBIR_RT_PMAP ? rbg_pmap(&m->gfx, rbi_dbl_arg(m, pc, 0), int_at(m, pc, 1), &r)
                                               : rbg_point_cursor(&m->gfx, int_at(m, pc, 0), &r);
            if(err) return err;
            rb_single f;
            err = rbrt_to_single(r, &f);
            if(!err) *(double *)dst = f;
            return err;
        }
        default:
            return rbi_runtime_hw(m, in, pc, dst);
    }
}
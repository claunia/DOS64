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
 * @file lexer.c
 * @brief Splits a line of QBasic into tokens (D320).
 *
 * The lexer follows what QBasic 1.1 does to a typed line, as measured on it:
 *
 * - Names are letters, digits and periods after a letter, with a suffix (%, &, !, # or $); a name of more than 40
 *   characters is "Identifier too long". A name that starts with FN is a DEF FN function's; `FN name` with blanks
 *   between is joined into one name, and FN alone is "Invalid identifier". ENDIF is END IF.
 * - Numbers: digits with a point and an exponent (E for SINGLE, D for DOUBLE, a sign, digits), or &H, &O or & and
 *   digits, with a suffix. Without a suffix a number without a point or an exponent is an INTEGER up to 32767, a LONG
 *   up to 2147483647 and a DOUBLE beyond; with a point or an E exponent it is a SINGLE with 7 digits or fewer, else a
 *   DOUBLE. A suffix that does not fit the number is "Illegal number"; a value too large for its type, or &H without
 *   digits, is "Overflow". `1E` is the number 1 and the name E; `1E2#` is a SINGLE and a #.
 * - REM and ' take the rest of the line; DATA takes the rest of its statement, to a colon outside quotes, as typed.
 * - A string runs to its closing quote or to the end of the line.
 */

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "front/internal.h"

typedef struct
{
    rbf_names  *names;
    const char *text;
    size_t      len;
    size_t      pos;
    rbf_lexed  *out;
} lexer;

static bool same_word(const char *a, const char *upper, size_t len)
{
    for(size_t i = 0; i < len; i++)
        if(toupper((unsigned char)a[i]) != upper[i]) return false;
    return true;
}

static bool is_blank(char c) { return c == ' ' || c == '\t'; }

static bool is_name_char(char c) { return isalnum((unsigned char)c) || c == '.'; }

static rb_type suffix_type(char c)
{
    switch(c)
    {
        case '%':
            return RB_INTEGER;
        case '&':
            return RB_LONG;
        case '!':
            return RB_SINGLE;
        case '#':
            return RB_DOUBLE;
        case '$':
            return RB_STRING;
        default:
            return RB_TYPE_NONE;
    }
}

static rbf_token *push(lexer *lx, rbf_token_kind kind, size_t start, size_t gap)
{
    rbf_lexed *out = lx->out;
    if(out->ntokens == out->cap)
    {
        uint32_t   cap  = out->cap ? out->cap * 2 : 32;
        rbf_token *more = realloc(out->tokens, cap * sizeof(rbf_token));
        if(!more) return NULL;
        out->tokens = more;
        out->cap    = cap;
    }
    rbf_token *t = &out->tokens[out->ntokens++];
    memset(t, 0, sizeof(*t));
    t->kind = (uint8_t)kind;
    t->col  = (uint16_t)start;
    t->len  = (uint16_t)(lx->pos - start);
    t->gap  = (uint16_t)gap;
    t->name = RBF_NO_NAME;
    return t;
}

/** Copies @p len bytes into the pool; their offset, or UINT32_MAX if out of memory. */
static uint32_t pool_add(lexer *lx, const char *s, size_t len)
{
    rbf_lexed *out = lx->out;
    if(out->pool_len + len + 1 > out->pool_cap)
    {
        uint32_t cap = out->pool_cap ? out->pool_cap : 256;
        while(out->pool_len + len + 1 > cap) cap *= 2;
        char *more = realloc(out->pool, cap);
        if(!more) return UINT32_MAX;
        out->pool     = more;
        out->pool_cap = cap;
    }
    uint32_t off = out->pool_len;
    memcpy(out->pool + off, s, len);
    out->pool[off + len] = '\0';
    out->pool_len += (uint32_t)len + 1;
    return off;
}

static void lex_error(lexer *lx, rbf_msg msg, size_t col)
{
    if(lx->out->error == RBF_MSG_NONE)
    {
        lx->out->error     = msg;
        lx->out->error_col = (uint16_t)col;
    }
}

/** A text token (a string, a comment, DATA's items) whose text is @p len bytes at @p s. */
static bool push_text(lexer *lx, rbf_token_kind kind, size_t start, size_t gap, const char *s, size_t len)
{
    uint32_t off = pool_add(lx, s, len);
    if(off == UINT32_MAX) return false;
    rbf_token *t = push(lx, kind, start, gap);
    if(!t) return false;
    t->text    = off;
    t->textlen = (uint32_t)len;
    return true;
}

/** A comment's text, with a metacommand's word ($STATIC, $DYNAMIC) put in capitals as QBasic lists it. */
static bool push_comment(lexer *lx, rbf_token_kind kind, size_t start, size_t gap, size_t from)
{
    size_t len = lx->len - from;
    char   buf[RB_LINE_MAX + 1];
    char  *s = len <= RB_LINE_MAX ? buf : malloc(len);
    if(!s) return false;
    memcpy(s, lx->text + from, len);
    size_t i = 0;
    while(i < len && is_blank(s[i])) i++;
    if(i < len && s[i] == '$')
    {
        size_t j = i + 1;
        while(j < len && isalpha((unsigned char)s[j])) j++;
        rbf_keyword kw = rbf_keyword_find(s + i + 1, j - i - 1);
        if(kw == RBF_KW_STATIC || (j - i - 1 == 7 && same_word(s + i + 1, "DYNAMIC", 7)))
            for(size_t k = i + 1; k < j; k++) s[k] = (char)toupper((unsigned char)s[k]);
    }
    lx->pos = lx->len;
    bool ok = push_text(lx, kind, start, gap, s, len);
    if(s != buf) free(s);
    return ok;
}

static bool lex_number(lexer *lx, size_t start, size_t gap)
{
    const char *t      = lx->text;
    size_t      i      = lx->pos;
    size_t      digits = 0;  // significant digits: all the mantissa's, after its leading zeros
    bool        point = false, exp = false, dexp = false, lead = true;
    char        buf[RB_LINE_MAX + 8];
    size_t      n = 0;

    for(; i < lx->len; i++)
    {
        char c = t[i];
        if(isdigit((unsigned char)c))
        {
            if(c != '0') lead = false;
            if(!lead) digits++;
        }
        else if(c == '.' && !point)
            point = true;
        else
            break;
        if(n < RB_LINE_MAX) buf[n++] = c;
    }
    // An exponent needs digits after its letter and sign; else the letter starts a name.
    if(i < lx->len && strchr("EeDd", t[i]))
    {
        size_t j = i + 1;
        if(j < lx->len && (t[j] == '+' || t[j] == '-')) j++;
        if(j < lx->len && isdigit((unsigned char)t[j]))
        {
            exp  = true;
            dexp = t[i] == 'D' || t[i] == 'd';
            if(n < RB_LINE_MAX) buf[n++] = 'e';
            for(size_t k = i + 1; k < j; k++)
                if(n < RB_LINE_MAX) buf[n++] = t[k];
            for(i = j; i < lx->len && isdigit((unsigned char)t[i]); i++)
                if(n < RB_LINE_MAX) buf[n++] = t[i];
        }
    }
    buf[n] = '\0';

    rb_type suffix = RB_TYPE_NONE;
    if(i < lx->len)
    {
        suffix = suffix_type(t[i]);
        // A # after an exponent is not the number's: QBasic stops the number there.
        if(suffix == RB_STRING || (suffix == RB_DOUBLE && exp)) suffix = RB_TYPE_NONE;
        if(suffix != RB_TYPE_NONE) i++;
    }
    lx->pos = i;

    rbf_token *tok = push(lx, RBF_TK_NUMBER, start, gap);
    if(!tok) return false;
    tok->radix   = 10;
    double value = strtod(buf, NULL);
    bool   whole = !point && !exp;

    switch(suffix)
    {
        case RB_INTEGER:
        case RB_LONG:
            if(!whole || value > (suffix == RB_INTEGER ? 32767.0 : 2147483647.0))
            {
                lex_error(lx, RBF_MSG_ILLEGAL_NUMBER, start);
                value = 0;
            }
            tok->type  = (uint8_t)suffix;
            tok->num.i = (int32_t)value;
            return true;
        case RB_SINGLE:
            if(dexp) lex_error(lx, RBF_MSG_ILLEGAL_NUMBER, start);
            tok->type = RB_SINGLE;
            break;
        case RB_DOUBLE:
            tok->type = RB_DOUBLE;
            break;
        default:
            if(whole && value <= 32767.0)
            {
                tok->type  = RB_INTEGER;
                tok->num.i = (int32_t)value;
                return true;
            }
            if(whole && value <= 2147483647.0)
            {
                tok->type  = RB_LONG;
                tok->num.i = (int32_t)value;
                return true;
            }
            tok->type = (whole || dexp || digits > 7) ? RB_DOUBLE : RB_SINGLE;
            break;
    }
    if(tok->type == RB_SINGLE)
    {
        // Below the smallest SINGLE QBasic makes 0, where IEEE 754 would round up to it: 1E-45 lists as 0!, 1.5E-40
        // as 1.500006E-40.
        if(value < 1.401298464324817e-45) value = 0;
        if(value > FLT_MAX)
        {
            lex_error(lx, RBF_MSG_OVERFLOW, start);
            value = 0;
        }
        value = (double)(float)value;
    }
    else if(isinf(value))
    {
        lex_error(lx, RBF_MSG_OVERFLOW, start);
        value = 0;
    }
    tok->num.d = value;
    return true;
}

/** &H, &O or & with digits. */
static bool lex_radix(lexer *lx, size_t start, size_t gap)
{
    const char *t     = lx->text;
    size_t      i     = lx->pos + 1;
    unsigned    radix = 8;
    if(i < lx->len && (t[i] == 'H' || t[i] == 'h'))
    {
        radix = 16;
        i++;
    }
    else if(i < lx->len && (t[i] == 'O' || t[i] == 'o'))
        i++;
    uint64_t value = 0;
    size_t   ndig  = 0;
    bool     over  = false;
    for(; i < lx->len; i++)
    {
        int d;
        if(isdigit((unsigned char)t[i]))
            d = t[i] - '0';
        else if(radix == 16 && isxdigit((unsigned char)t[i]))
            d = toupper((unsigned char)t[i]) - 'A' + 10;
        else
            break;
        if(d >= (int)radix) break;
        value = value * radix + (uint64_t)d;
        if(value > 0xFFFFFFFFu) over = true;
        ndig++;
    }
    rb_type suffix = RB_TYPE_NONE;
    if(i < lx->len && (t[i] == '%' || t[i] == '&')) suffix = suffix_type(t[i++]);
    lx->pos        = i;
    rbf_token *tok = push(lx, RBF_TK_NUMBER, start, gap);
    if(!tok) return false;
    tok->radix = (uint8_t)radix;
    if(ndig == 0 || over || (suffix == RB_INTEGER && value > 0xFFFF))
    {
        lex_error(lx, RBF_MSG_OVERFLOW, start);
        value = 0;
    }
    if(suffix == RB_LONG || (suffix == RB_TYPE_NONE && value > 0xFFFF))
    {
        tok->type  = RB_LONG;
        tok->num.i = (int32_t)(uint32_t)value;
    }
    else
    {
        tok->type  = RB_INTEGER;
        tok->num.i = (int16_t)(uint16_t)value;
    }
    return true;
}

static bool push_name(lexer *lx, rbf_token_kind kind, size_t start, size_t gap, const char *s, size_t len,
                      rb_type suffix)
{
    if(len > RBF_NAME_MAX) lex_error(lx, RBF_MSG_IDENT_TOO_LONG, start);
    uint32_t id = rbf_names_intern(lx->names, s, len);
    if(id == RBF_NO_NAME) return false;
    rbf_token *tok = push(lx, kind, start, gap);
    if(!tok) return false;
    tok->name = id;
    tok->type = (uint8_t)suffix;
    return true;
}

static bool lex_word(lexer *lx, size_t start, size_t gap)
{
    const char *t = lx->text;
    size_t      i = lx->pos;
    while(i < lx->len && is_name_char(t[i])) i++;
    size_t      wlen = i - start;
    rbf_keyword kw   = RBF_KW_NONE;

    if(i < lx->len && t[i] == '$') kw = rbf_keyword_find(t + start, wlen + 1);
    if(kw != RBF_KW_NONE)
        i++;
    else if(i >= lx->len || t[i] != '$')  // A reserved word with a $ that makes no keyword is a name: name$, to$
        kw = rbf_keyword_find(t + start, wlen);

    if(kw != RBF_KW_NONE)
    {
        lx->pos        = i;
        rbf_token *tok = push(lx, RBF_TK_KEYWORD, start, gap);
        if(!tok) return false;
        tok->v = (uint16_t)kw;
        if(kw == RBF_KW_REM) return push_comment(lx, RBF_TK_REM, i, 0, i);
        if(kw == RBF_KW_DATA)
        {
            size_t end   = i;
            bool   quote = false;
            while(end < lx->len && (quote || t[end] != ':'))
            {
                if(t[end] == '"') quote = !quote;
                end++;
            }
            lx->pos = end;
            return push_text(lx, RBF_TK_DATA, i, 0, t + i, end - i);
        }
        return true;
    }

    if(wlen == 5 && same_word(t + start, "ENDIF", 5))
    {
        lx->pos        = i;
        rbf_token *end = push(lx, RBF_TK_KEYWORD, start, gap);
        if(!end) return false;
        end->v         = RBF_KW_END;
        end->flags     = RBF_TF_ENDIF;
        rbf_token *iff = push(lx, RBF_TK_KEYWORD, start, 0);
        if(!iff) return false;
        iff->v   = RBF_KW_IF;
        iff->len = 0;
        return true;
    }

    rb_type suffix = RB_TYPE_NONE;
    if(i < lx->len) suffix = suffix_type(t[i]);
    bool fn = wlen >= 2 && (t[start] == 'F' || t[start] == 'f') && (t[start + 1] == 'N' || t[start + 1] == 'n');

    if(fn && wlen == 2)
    {
        // FN and the name after it, with blanks between, are one name.
        size_t j = i;
        while(j < lx->len && is_blank(t[j])) j++;
        if(suffix != RB_TYPE_NONE || j >= lx->len || !isalpha((unsigned char)t[j]))
        {
            lx->pos = i + (suffix != RB_TYPE_NONE);
            lex_error(lx, RBF_MSG_INVALID_IDENT, start);
            return push_name(lx, RBF_TK_FNNAME, start, gap, t + start, wlen, suffix);
        }
        size_t k = j;
        while(k < lx->len && is_name_char(t[k])) k++;
        char joined[2 * RB_LINE_MAX + 2];
        memcpy(joined, t + start, 2);
        memcpy(joined + 2, t + j, k - j);
        suffix  = k < lx->len ? suffix_type(t[k]) : RB_TYPE_NONE;
        lx->pos = k + (suffix != RB_TYPE_NONE);
        return push_name(lx, RBF_TK_FNNAME, start, gap, joined, 2 + k - j, suffix);
    }

    lx->pos = i + (suffix != RB_TYPE_NONE);
    return push_name(lx, fn ? RBF_TK_FNNAME : RBF_TK_NAME, start, gap, t + start, wlen, suffix);
}

static bool lex_punct(lexer *lx, size_t start, size_t gap)
{
    const char *t    = lx->text;
    char        c    = t[lx->pos];
    char        next = lx->pos + 1 < lx->len ? t[lx->pos + 1] : '\0';
    rbf_punct   p    = RBF_P_NONE;
    size_t      n    = 1;
    switch(c)
    {
        case '(':
            p = RBF_P_LPAREN;
            break;
        case ')':
            p = RBF_P_RPAREN;
            break;
        case ',':
            p = RBF_P_COMMA;
            break;
        case ';':
            p = RBF_P_SEMI;
            break;
        case ':':
            p = RBF_P_COLON;
            break;
        case '#':
            p = RBF_P_HASH;
            break;
        case '.':
            p = RBF_P_DOT;
            break;
        case '+':
            p = RBF_P_PLUS;
            break;
        case '-':
            p = RBF_P_MINUS;
            break;
        case '*':
            p = RBF_P_MUL;
            break;
        case '/':
            p = RBF_P_DIV;
            break;
        case '\\':
            p = RBF_P_IDIV;
            break;
        case '^':
            p = RBF_P_POW;
            break;
        case '=':
            p = next == '<' ? RBF_P_LE : next == '>' ? RBF_P_GE : RBF_P_EQ;
            n = p == RBF_P_EQ ? 1 : 2;
            break;
        case '<':
            p = next == '=' ? RBF_P_LE : next == '>' ? RBF_P_NE : RBF_P_LT;
            n = p == RBF_P_LT ? 1 : 2;
            break;
        case '>':
            p = next == '=' ? RBF_P_GE : next == '<' ? RBF_P_NE : RBF_P_GT;
            n = p == RBF_P_GT ? 1 : 2;
            break;
        default:
            break;
    }
    lx->pos += n;
    rbf_token *tok = push(lx, p == RBF_P_NONE ? RBF_TK_BAD : RBF_TK_PUNCT, start, gap);
    if(!tok) return false;
    tok->v = (uint16_t)p;
    return true;
}

bool rbf_lex(rbf_names *names, const char *text, size_t len, rbf_lexed *out)
{
    memset(out, 0, sizeof(*out));
    lexer lx = {names, text, len, 0, out};

    while(true)
    {
        size_t gap = 0;
        while(lx.pos < len && is_blank(text[lx.pos]))
        {
            lx.pos++;
            gap++;
        }
        size_t start = lx.pos;
        if(lx.pos >= len)
        {
            rbf_token *end = push(&lx, RBF_TK_END, len, gap);
            return end != NULL;
        }
        char c = text[lx.pos];
        bool ok;
        if(isalpha((unsigned char)c))
            ok = lex_word(&lx, start, gap);
        else if(isdigit((unsigned char)c) || (c == '.' && lx.pos + 1 < len && isdigit((unsigned char)text[lx.pos + 1])))
            ok = lex_number(&lx, start, gap);
        else if(c == '&')
            ok = lex_radix(&lx, start, gap);
        else if(c == '"')
        {
            size_t end = lx.pos + 1;
            while(end < len && text[end] != '"') end++;
            lx.pos = end < len ? end + 1 : end;
            ok     = push_text(&lx, RBF_TK_STRING, start, gap, text + start + 1, end - start - 1);
        }
        else if(c == '\'')
        {
            lx.pos++;
            ok = push_comment(&lx, RBF_TK_QUOTE, start, gap, start + 1);
        }
        else if(c == '?')
        {
            lx.pos++;
            rbf_token *tok = push(&lx, RBF_TK_KEYWORD, start, gap);
            ok             = tok != NULL;
            if(ok)
            {
                tok->v     = RBF_KW_PRINT;
                tok->flags = RBF_TF_QMARK;
            }
        }
        else
            ok = lex_punct(&lx, start, gap);
        if(!ok) return false;
    }
}
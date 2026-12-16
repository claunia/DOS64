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
 * @file interp.c
 * @brief The AML term parser and evaluator, after the grammar of ACPI section 20.
 *
 * Terms are evaluated as they are parsed, by recursive descent over the AML bytes: there is no parse tree. A method
 * call parses as many arguments as the method declares, so a method must be defined before code that calls it runs,
 * which is always true at run time and usually true while a table loads. Loading a table is running its term list in
 * the root scope, where the named objects it creates stay; the ones a method creates are deleted when it returns.
 */

#include <base/string.h>

#include "internal.h"

typedef enum
{
    S_OK,
    S_BREAK,
    S_CONTINUE,
    S_RETURN,
    S_ERROR
} status;

typedef struct temp
{
    aml_node    *node;
    struct temp *next;
} temp;

typedef struct
{
    aml_namespace *ns;
    const uint8_t *p;    ///< The next byte to parse.
    const uint8_t *end;  ///< The end of the innermost package being parsed.
    const uint8_t *op;   ///< Where the opcode being evaluated starts, for error messages.
    aml_node      *scope;
    aml_node      *method;  ///< NULL while a table loads.
    aml_object    *locals[8];
    aml_object    *args[7];
    aml_object    *ret;
    temp          *temps;  ///< Named objects the method created, newest first.
    uint32_t       nest;
} frame;

typedef struct
{
    bool           root;
    uint8_t        parents;
    uint8_t        count;
    const uint8_t *segs;
} name;

enum
{
    T_NONE,
    T_LOCAL,
    T_ARG,
    T_NODE,
    T_DEBUG,
    T_REF
};

typedef struct
{
    uint8_t     kind;
    uint8_t     index;
    aml_node   *node;
    aml_object *ref;
} target;

static status term(frame *f, aml_object **out);

static status fail(frame *f, const char *what)
{
    char where[64];

    if(f->method)
        aml_path(f->method, where, sizeof(where));
    else
        base_strlcpy(where, "table load", sizeof(where));

    aml_log(f->ns, "AML error in %s: %s (opcode %02x)", where, what, f->op ? *f->op : 0);

    return S_ERROR;
}

static uint32_t seg_at(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static bool is_lead(uint8_t c) { return c == '_' || (c >= 'A' && c <= 'Z'); }

static bool name_start(uint8_t c) { return is_lead(c) || c == '\\' || c == '^' || c == 0x2E || c == 0x2F; }

static bool pkg_length(frame *f, uint32_t *value)
{
    if(f->p >= f->end) return false;

    uint8_t  lead  = *f->p++;
    uint32_t count = lead >> 6, v = lead & 0x3F;

    if(count)
    {
        if((uint32_t)(f->end - f->p) < count) return false;

        v = lead & 0x0F;

        for(uint32_t i = 0; i < count; i++) v |= (uint32_t)f->p[i] << (4 + 8 * i);

        f->p += count;
    }

    *value = v;

    return true;
}

/** Reads a PkgLength and gives the end of the package it starts. */
static bool package_end(frame *f, const uint8_t **end)
{
    const uint8_t *start = f->p;
    uint32_t       length;

    if(!pkg_length(f, &length) || length > (uint32_t)(f->end - start) || start + length < f->p) return false;

    *end = start + length;

    return true;
}

static bool parse_name(frame *f, name *n)
{
    *n = (name){0};

    if(f->p < f->end && *f->p == '\\')
    {
        n->root = true;
        f->p++;
    }
    else
        while(f->p < f->end && *f->p == '^')
        {
            n->parents++;
            f->p++;
        }

    if(f->p >= f->end) return false;

    if(*f->p == 0)
        f->p++;
    else if(*f->p == 0x2E)
    {
        f->p++;
        n->count = 2;
    }
    else if(*f->p == 0x2F)
    {
        if(++f->p >= f->end) return false;

        n->count = *f->p++;
    }
    else
        n->count = 1;

    if((size_t)(f->end - f->p) < 4u * n->count) return false;

    n->segs = f->p;
    f->p += 4u * n->count;

    return true;
}

static aml_node *resolve(frame *f, const name *n, bool search)
{
    aml_node *node = n->root ? &f->ns->root : f->scope;

    for(uint8_t i = 0; i < n->parents; i++)
        if(!(node = node->parent)) return NULL;

    if(search && !n->root && !n->parents && n->count == 1)
    {
        for(aml_node *s = node; s; s = s->parent)
        {
            aml_node *c = aml_node_child(s, seg_at(n->segs));

            if(c) return aml_node_target(c);
        }

        return NULL;
    }

    for(uint8_t i = 0; i < n->count && node; i++) node = aml_node_child(aml_node_target(node), seg_at(n->segs + 4 * i));

    return aml_node_target(node);
}

/** Creates the named object @p n with @p object, which it takes. Fails if the name exists. */
static aml_node *create(frame *f, const name *n, aml_object *object)
{
    name      parent = *n;
    aml_node *dir, *node = NULL;

    if(!object || !n->count) goto failed;

    parent.count--;
    dir = resolve(f, &parent, false);

    if(!dir || aml_node_child(dir, seg_at(n->segs + 4 * parent.count))) goto failed;

    node = aml_node_add(f->ns, dir, seg_at(n->segs + 4 * parent.count));

    if(!node) goto failed;

    node->object = object;

    if(f->method)
    {
        temp *t = aml_alloc(f->ns, sizeof(temp));

        if(!t)
        {
            aml_node_delete(f->ns, node);
            return NULL;
        }

        t->node  = node;
        t->next  = f->temps;
        f->temps = t;
    }

    return node;

failed:
    aml_unref(f->ns, object);

    return NULL;
}

/** A failed creation is an error in a method; while a table loads, the object is only left out. */
static status create_status(frame *f, aml_node *node)
{
    if(node) return S_OK;

    if(f->method) return fail(f, "cannot create object");

    fail(f, "object exists or no memory, skipped");

    return S_OK;
}

static status operand(frame *f, aml_object **out)
{
    status s = term(f, out);

    if(s == S_OK && !*out) return fail(f, "operand has no value");

    if(s != S_OK && s != S_ERROR)
    {
        aml_unref(f->ns, *out);
        *out = NULL;
        return fail(f, "control flow in operand");
    }

    return s;
}

static status integer_operand(frame *f, uint64_t *value)
{
    aml_object *o;
    status      s = operand(f, &o);

    if(s) return s;

    bool ok = aml_get_integer(f->ns, o, value);

    aml_unref(f->ns, o);

    return ok ? S_OK : fail(f, "operand is not an integer");
}

static aml_object *reference_to(frame *f, aml_node *node, aml_object *container, uint32_t index)
{
    aml_object *r = aml_new(f->ns, AML_REFERENCE);

    if(r)
    {
        r->reference.node      = node;
        r->reference.container = aml_ref(container);
        r->reference.index     = index;
    }

    return r;
}

static void release_target(frame *f, target *t) { aml_unref(f->ns, t->ref); }

/** Parses a SuperName, or a Target that may also be the NullName. */
static status parse_target(frame *f, target *t)
{
    *t = (target){0};

    if(f->p >= f->end) return fail(f, "missing target");

    uint8_t c = *f->p;

    if(c == 0)
    {
        f->p++;
        return S_OK;
    }

    if(c >= 0x60 && c <= 0x6E)
    {
        f->p++;
        t->kind  = c <= 0x67 ? T_LOCAL : T_ARG;
        t->index = c <= 0x67 ? c - 0x60 : c - 0x68;
        return S_OK;
    }

    if(c == 0x5B && f->p + 1 < f->end && f->p[1] == 0x31)
    {
        f->p += 2;
        t->kind = T_DEBUG;
        return S_OK;
    }

    if(name_start(c))
    {
        name n;

        if(!parse_name(f, &n)) return fail(f, "bad name");

        t->node = resolve(f, &n, true);
        t->kind = T_NODE;

        return t->node ? S_OK : fail(f, "undefined target");
    }

    aml_object *o;
    status      s;

    // DerefOf() as a target stands for what its operand refers to.
    if(c == 0x83)
    {
        f->op = f->p++;
        s     = operand(f, &o);
    }
    else
        s = operand(f, &o);

    if(s) return s;

    if(o->type != AML_REFERENCE)
    {
        aml_unref(f->ns, o);
        return fail(f, "target is not a reference");
    }

    t->kind = T_REF;
    t->ref  = o;

    return S_OK;
}

static void debug_print(frame *f, aml_object *value)
{
    aml_object *v = aml_value(f->ns, value);

    if(!v)
        aml_log(f->ns, "AML debug: (unreadable)");
    else if(v->type == AML_INTEGER)
        aml_log(f->ns, "AML debug: 0x%llx", (unsigned long long)v->integer);
    else if(v->type == AML_STRING)
        aml_log(f->ns, "AML debug: \"%s\"", v->string.data);
    else if(v->type == AML_BUFFER)
        aml_log(f->ns, "AML debug: buffer of %u bytes", v->buffer.length);
    else if(v->type == AML_PACKAGE)
        aml_log(f->ns, "AML debug: package of %u elements", v->package.count);
    else
        aml_log(f->ns, "AML debug: object of type %u", v->type);

    aml_unref(f->ns, v);
}

static status store_node(frame *f, aml_object *value, aml_node *node)
{
    aml_namespace *ns  = f->ns;
    aml_object    *old = node->object, *v = NULL;

    if(!old) return fail(f, "store into a scope");

    switch(old->type)
    {
        case AML_FIELD_UNIT:
            return aml_field_write(ns, old, value) ? S_OK : fail(f, "field write failed");
        case AML_BUFFER_FIELD:
            return aml_buffer_field_write(ns, old, value) ? S_OK : fail(f, "buffer field write failed");
        case AML_INTEGER:
        {
            uint64_t i;

            if(!aml_get_integer(ns, value, &i)) return fail(f, "cannot convert to integer");

            v = aml_integer(ns, i);
            break;
        }
        case AML_STRING:
        {
            aml_object *s = aml_get_string(ns, value, AML_CONVERT_IMPLICIT);

            v = aml_copy(ns, s);
            aml_unref(ns, s);
            break;
        }
        case AML_BUFFER:
        {
            // The buffer keeps its size, so that buffer fields over it stay valid.
            aml_object *b = aml_get_buffer(ns, value);

            if(!b) return fail(f, "cannot convert to buffer");

            uint32_t n = b->buffer.length < old->buffer.length ? b->buffer.length : old->buffer.length;

            base_memset(old->buffer.data, 0, old->buffer.length);
            base_memcpy(old->buffer.data, b->buffer.data, n);
            aml_unref(ns, b);
            return S_OK;
        }
        case AML_PACKAGE:
        case AML_UNINITIALIZED:
        case AML_REFERENCE:
        {
            aml_object *d = aml_value(ns, value);

            v = aml_copy(ns, d);
            aml_unref(ns, d);
            break;
        }
        default:
            return fail(f, "store into a non-data object");
    }

    if(!v) return fail(f, "store failed");

    aml_unref(ns, node->object);
    node->object = v;

    return S_OK;
}

static status store_reference(frame *f, aml_object *value, aml_object *ref)
{
    aml_object *c = ref->reference.container;
    uint32_t    i = ref->reference.index;
    uint64_t    byte;

    if(ref->reference.node) return store_node(f, value, aml_node_target(ref->reference.node));

    if(!c) return fail(f, "bad reference");

    if(c->type == AML_PACKAGE)
    {
        if(i >= c->package.count) return fail(f, "index out of range");

        aml_object *v = aml_copy(f->ns, value);

        if(!v) return fail(f, "no memory");

        aml_unref(f->ns, c->package.items[i]);
        c->package.items[i] = v;
        return S_OK;
    }

    if(!aml_get_integer(f->ns, value, &byte)) return fail(f, "cannot convert to integer");

    if(c->type == AML_BUFFER && i < c->buffer.length)
        c->buffer.data[i] = (uint8_t)byte;
    else if(c->type == AML_STRING && i < c->string.length && (uint8_t)byte)
        c->string.data[i] = (char)byte;
    else
        return fail(f, "index out of range");

    return S_OK;
}

/** Stores @p value, which the caller keeps, into @p t. */
static status store(frame *f, aml_object *value, target *t)
{
    aml_object **slot;

    switch(t->kind)
    {
        case T_NONE:
            return S_OK;
        case T_DEBUG:
            debug_print(f, value);
            return S_OK;
        case T_NODE:
            return store_node(f, value, t->node);
        case T_REF:
            return store_reference(f, value, t->ref);
        case T_ARG:
            slot = &f->args[t->index];

            // An argument holding a reference is written through.
            if(*slot && (*slot)->type == AML_REFERENCE) return store_reference(f, value, *slot);

            break;
        default:
            slot = &f->locals[t->index];
            break;
    }

    aml_object *v = aml_copy(f->ns, value);

    if(!v) return fail(f, "no memory");

    aml_unref(f->ns, *slot);
    *slot = v;

    return S_OK;
}

/** Stores @p value, which it takes, into @p t, which it releases, and returns it as the term's result. */
static status result(frame *f, aml_object *value, target *t, aml_object **out)
{
    status s = value ? store(f, value, t) : fail(f, "no memory");

    release_target(f, t);

    if(s)
    {
        aml_unref(f->ns, value);
        return s;
    }

    *out = value;

    return S_OK;
}

/** The current value of a SuperName, read but not evaluated: methods are not run. */
static aml_object *target_value(frame *f, const target *t)
{
    switch(t->kind)
    {
        case T_LOCAL:
            return aml_value(f->ns, f->locals[t->index]);
        case T_ARG:
            return aml_value(f->ns, f->args[t->index]);
        case T_NODE:
            return t->node->object ? aml_value(f->ns, t->node->object) : NULL;
        case T_REF:
            return aml_value(f->ns, t->ref);
        default:
            return NULL;
    }
}

static status call(frame *f, aml_node *node, aml_object **out)
{
    aml_object *args[7] = {0};
    uint32_t    count   = node->object->method.flags & 7;
    status      s       = S_OK;

    for(uint32_t i = 0; i < count && s == S_OK; i++) s = operand(f, &args[i]);

    if(s == S_OK)
    {
        if(aml_invoke(f->ns, node, args, count, out) != AML_OK)
            s = S_ERROR;
        else if(!*out && !(*out = aml_integer(f->ns, 0)))
            s = fail(f, "no memory");
    }

    for(uint32_t i = 0; i < count; i++) aml_unref(f->ns, args[i]);

    return s;
}

static aml_object *name_string(frame *f, const name *n)
{
    char     text[2 + 255 * 5];
    uint32_t length = 0;

    if(n->root) text[length++] = '\\';

    for(uint8_t i = 0; i < n->parents && length < 255; i++) text[length++] = '^';

    for(uint8_t i = 0; i < n->count; i++)
    {
        if(i) text[length++] = '.';

        base_memcpy(text + length, n->segs + 4 * i, 4);
        length += 4;
    }

    return aml_new_string(f->ns, text, length);
}

static status name_term(frame *f, aml_object **out)
{
    name      n;
    aml_node *node;

    if(!parse_name(f, &n)) return fail(f, "bad name");

    if(!(node = resolve(f, &n, true)))
    {
        aml_object *text = name_string(f, &n);

        aml_log(f->ns, "AML: undefined name %s", text ? text->string.data : "?");
        aml_unref(f->ns, text);
        return fail(f, "undefined name");
    }

    aml_object *o = node->object;

    if(!o)
        *out = reference_to(f, node, NULL, 0);
    else if(o->type == AML_METHOD)
        return call(f, node, out);
    else if(o->type == AML_FIELD_UNIT || o->type == AML_BUFFER_FIELD)
    {
        if(!(*out = aml_value(f->ns, o))) return fail(f, "field read failed");
    }
    else if(o->type <= AML_PACKAGE || o->type == AML_REFERENCE)
        *out = aml_ref(o);
    else
        *out = reference_to(f, node, NULL, 0);

    return *out ? S_OK : fail(f, "no memory");
}

/** Looks a name given as a string up from the current scope, as DerefOf() does. */
static aml_node *resolve_text(frame *f, const char *text)
{
    if(base_strchr(text, '.') || *text == '\\' || *text == '^') return aml_find(f->ns, f->scope, text);

    for(aml_node *s = f->scope; s; s = s->parent)
    {
        aml_node *n = aml_find(f->ns, s, text);

        if(n) return n;
    }

    return NULL;
}

static status integer_term(frame *f, uint64_t value, aml_object **out)
{
    *out = aml_integer(f->ns, value);

    return *out ? S_OK : fail(f, "no memory");
}

static status constant(frame *f, uint32_t bytes, aml_object **out)
{
    uint64_t v = 0;

    if((uint32_t)(f->end - f->p) < bytes) return fail(f, "truncated constant");

    for(uint32_t i = 0; i < bytes; i++) v |= (uint64_t)f->p[i] << (8 * i);

    f->p += bytes;

    return integer_term(f, v, out);
}

static status string_term(frame *f, aml_object **out)
{
    const uint8_t *zero = base_memchr(f->p, 0, (size_t)(f->end - f->p));

    if(!zero) return fail(f, "unterminated string");

    *out = aml_new_string(f->ns, (const char *)f->p, (uint32_t)(zero - f->p));
    f->p = zero + 1;

    return *out ? S_OK : fail(f, "no memory");
}

static status buffer_term(frame *f, aml_object **out)
{
    const uint8_t *end, *saved = f->end;
    uint64_t       size;
    status         s;

    if(!package_end(f, &end)) return fail(f, "bad package length");

    f->end = end;
    s      = integer_operand(f, &size);
    f->end = saved;

    if(s) return s;

    uint32_t initial = (uint32_t)(end - f->p);

    if(size > 0x1000000) return fail(f, "buffer too large");

    *out = aml_new_buffer(f->ns, NULL, size > initial ? (uint32_t)size : initial);

    if(!*out) return fail(f, "no memory");

    base_memcpy((*out)->buffer.data, f->p, initial);
    f->p = end;

    return S_OK;
}

static status package_term(frame *f, bool variable, aml_object **out)
{
    const uint8_t *end, *saved = f->end;
    uint64_t       count;
    status         s = S_OK;

    if(!package_end(f, &end)) return fail(f, "bad package length");

    f->end = end;

    if(variable)
        s = integer_operand(f, &count);
    else if(f->p < end)
        count = *f->p++;
    else
        s = fail(f, "truncated package");

    if(s == S_OK && count > 0x10000) s = fail(f, "package too large");

    aml_object *p = s == S_OK ? aml_new_package(f->ns, (uint32_t)count) : NULL;

    if(s == S_OK && !p) s = fail(f, "no memory");

    for(uint32_t i = 0; s == S_OK && f->p < end; i++)
    {
        aml_object *e = NULL;

        if(name_start(*f->p))
        {
            // Names in packages are not evaluated: data objects are taken, others referred to.
            name      n;
            aml_node *node;

            if(!parse_name(f, &n))
                s = fail(f, "bad name");
            else if(!(node = resolve(f, &n, true)))
                e = name_string(f, &n);
            else if(node->object && node->object->type <= AML_PACKAGE)
                e = aml_ref(node->object);
            else
                e = reference_to(f, node, NULL, 0);

            if(s == S_OK && !e) s = fail(f, "no memory");
        }
        else
            s = operand(f, &e);

        if(s == S_OK && i < p->package.count)
            p->package.items[i] = e;
        else
            aml_unref(f->ns, e);
    }

    f->end = saved;

    if(s)
    {
        aml_unref(f->ns, p);
        return s;
    }

    f->p = end;
    *out = p;

    return S_OK;
}

/** Runs the terms up to @p end. While a table loads, an error skips the rest of them instead. */
static status term_list(frame *f, const uint8_t *end)
{
    const uint8_t *saved = f->end;
    status         s     = S_OK;

    f->end = end;

    while(f->p < end && s == S_OK)
    {
        aml_object *r = NULL;

        s = term(f, &r);
        aml_unref(f->ns, r);

        if(s == S_ERROR && !f->method)
        {
            f->p = end;
            s    = S_OK;
        }
    }

    f->end = saved;

    return s;
}

/** Runs a Scope(), Device() or similar body with @p node as the scope. */
static status scope_body(frame *f, aml_node *node, const uint8_t *end)
{
    aml_node *saved = f->scope;
    status    s;

    f->scope = node;
    s        = term_list(f, end);
    f->scope = saved;
    f->p     = end;

    return s;
}

static status if_term(frame *f)
{
    const uint8_t *end, *saved = f->end;
    uint64_t       predicate;
    status         s;

    if(!package_end(f, &end)) return fail(f, "bad package length");

    f->end = end;
    s      = integer_operand(f, &predicate);
    f->end = saved;

    if(s) return s;

    if(predicate) s = term_list(f, end);

    f->p = end;

    if(s) return s;

    if(f->p < f->end && *f->p == 0xA1)
    {
        f->op = f->p++;

        if(!package_end(f, &end)) return fail(f, "bad package length");

        if(!predicate) s = term_list(f, end);

        f->p = end;
    }

    return s;
}

static status while_term(frame *f)
{
    const uint8_t *end, *start, *saved = f->end;
    uint64_t       predicate, began = f->ns->host.timer ? f->ns->host.timer(f->ns->host.context) : 0;
    status         s;

    if(!package_end(f, &end)) return fail(f, "bad package length");

    start = f->p;

    for(uint32_t loops = 0;; loops++)
    {
        f->p   = start;
        f->end = end;
        s      = integer_operand(f, &predicate);
        f->end = saved;

        if(s || !predicate) break;

        s = term_list(f, end);

        if(s == S_BREAK)
        {
            s = S_OK;
            break;
        }

        if(s == S_CONTINUE) s = S_OK;

        if(s) break;

        // A loop waiting for hardware that never answers is given 30 seconds.
        if(f->ns->host.timer ? f->ns->host.timer(f->ns->host.context) - began > 300000000ULL : loops > 10000000)
        {
            s = fail(f, "loop timed out");
            break;
        }
    }

    f->p = end;

    return s;
}

static status method_term(frame *f)
{
    const uint8_t *end;
    name           n;

    if(!package_end(f, &end)) return fail(f, "bad package length");

    const uint8_t *saved = f->end;

    f->end = end;

    bool ok = parse_name(f, &n) && f->p < end;

    f->end = saved;

    if(!ok) return fail(f, "bad method");

    aml_object *m = aml_new(f->ns, AML_METHOD);

    if(m)
    {
        m->method.flags  = *f->p++;
        m->method.code   = f->p;
        m->method.length = (uint32_t)(end - f->p);
    }

    f->p = end;

    return create_status(f, create(f, &n, m));
}

/** Device, Processor, PowerResource and ThermalZone: a named object with a body of terms. */
static status device_term(frame *f, uint8_t type)
{
    const uint8_t *end, *saved = f->end;
    name           n;
    aml_node      *node;
    aml_object    *o;
    uint32_t       fixed = type == AML_PROCESSOR ? 6 : type == AML_POWER_RESOURCE ? 3 : 0;

    if(!package_end(f, &end)) return fail(f, "bad package length");

    f->end = end;

    bool ok = parse_name(f, &n) && (uint32_t)(end - f->p) >= fixed;

    f->end = saved;

    if(!ok) return fail(f, "bad object");

    if(!(o = aml_new(f->ns, type))) return fail(f, "no memory");

    if(type == AML_PROCESSOR)
    {
        o->processor.id = f->p[0];
        base_memcpy(&o->processor.block, f->p + 1, 4);
        o->processor.block_length = f->p[5];
    }

    f->p += fixed;

    // A device defined twice, as in some tables, is reopened as a scope.
    if(!f->method && (node = resolve(f, &n, false)) && aml_node_type(node) == type)
        aml_unref(f->ns, o);
    else if(!(node = create(f, &n, o)))
    {
        f->p = end;
        return create_status(f, NULL);
    }

    return scope_body(f, node, end);
}

static status field_list(frame *f, const uint8_t *end, const aml_object *proto)
{
    uint32_t offset = 0;
    uint8_t  flags  = proto->field.flags;

    while(f->p < end)
    {
        uint8_t  c = *f->p;
        uint32_t length;

        if(c == 0x00)
        {
            f->p++;

            if(!pkg_length(f, &length)) return fail(f, "bad field");

            offset += length;
        }
        else if(c == 0x01 || c == 0x03)
        {
            uint32_t size = c == 0x01 ? 3 : 4;

            if((uint32_t)(end - f->p) < size) return fail(f, "bad field");

            flags = (uint8_t)((flags & 0xF0) | (f->p[1] & 0x0F));
            f->p += size;
        }
        else if(c == 0x02)
        {
            // Connection(): for serial buses and GPIO, which have no handler here.
            name n;

            f->p++;

            if(f->p < end && *f->p == 0x11)
            {
                const uint8_t *skip;

                f->p++;

                if(!package_end(f, &skip)) return fail(f, "bad field");

                f->p = skip;
            }
            else if(!parse_name(f, &n))
                return fail(f, "bad field");
        }
        else
        {
            if((uint32_t)(end - f->p) < 4) return fail(f, "bad field");

            name n = {.count = 1, .segs = f->p};

            f->p += 4;

            if(!pkg_length(f, &length)) return fail(f, "bad field");

            aml_object *field = aml_new(f->ns, AML_FIELD_UNIT);

            if(field)
            {
                field->field            = proto->field;
                field->field.flags      = flags;
                field->field.bit_offset = offset;
                field->field.bit_length = length;
            }

            status s = create_status(f, create(f, &n, field));

            if(s) return s;

            offset += length;
        }
    }

    return S_OK;
}

/** Field, IndexField and BankField. */
static status field_term(frame *f, uint8_t kind)
{
    const uint8_t *end, *saved = f->end;
    aml_object     proto = {.type = AML_FIELD_UNIT};
    name           first, second;
    status         s = S_OK;

    if(!package_end(f, &end)) return fail(f, "bad package length");

    f->end = end;

    if(!parse_name(f, &first) || (kind && !parse_name(f, &second)))
        s = fail(f, "bad field");
    else
    {
        aml_node *a = resolve(f, &first, true), *b = kind ? resolve(f, &second, true) : NULL;

        proto.field.kind = kind;

        if(!a || (kind && !b))
            s = fail(f, "field of an undefined object");
        else if(kind == 2)
        {
            // IndexField(index, data): accesses go through the data field.
            proto.field.selector = a;
            proto.field.region   = b;
        }
        else
        {
            proto.field.region   = a;
            proto.field.selector = b;
        }

        if(s == S_OK && kind == 1) s = integer_operand(f, &proto.field.bank);

        if(s == S_OK && f->p >= end) s = fail(f, "bad field");

        if(s == S_OK)
        {
            proto.field.flags = *f->p++;
            s                 = field_list(f, end, &proto);
        }
    }

    f->end = saved;
    f->p   = end;

    return s;
}

static status region_term(frame *f)
{
    name     n;
    uint64_t offset, length;
    status   s;

    if(!parse_name(f, &n) || f->p >= f->end) return fail(f, "bad region");

    uint8_t space = *f->p++;

    if((s = integer_operand(f, &offset)) || (s = integer_operand(f, &length))) return s;

    aml_object *r = aml_new(f->ns, AML_REGION);

    if(r)
    {
        r->region.space  = space;
        r->region.offset = offset;
        r->region.length = length;
    }

    return create_status(f, create(f, &n, r));
}

static status create_field_term(frame *f, uint32_t bits, aml_object **out)
{
    aml_object *source, *buffer;
    uint64_t    index, count = bits;
    name        n;
    status      s;

    (void)out;

    if((s = operand(f, &source))) return s;

    buffer = aml_value(f->ns, source);
    aml_unref(f->ns, source);

    if(!buffer || buffer->type != AML_BUFFER)
    {
        aml_unref(f->ns, buffer);
        return fail(f, "buffer field of a non-buffer");
    }

    s = integer_operand(f, &index);

    if(s == S_OK && !bits) s = integer_operand(f, &count);

    if(s == S_OK && !parse_name(f, &n)) s = fail(f, "bad name");

    // CreateBitField and CreateField count in bits, the others in bytes.
    if(bits > 1) index *= 8;

    if(s == S_OK && (index + count > (uint64_t)buffer->buffer.length * 8 || !count))
        s = fail(f, "buffer field out of range");

    if(s)
    {
        aml_unref(f->ns, buffer);
        return s;
    }

    aml_object *field = aml_new(f->ns, AML_BUFFER_FIELD);

    if(field)
    {
        field->buffer_field.buffer     = buffer;
        field->buffer_field.bit_offset = (uint32_t)index;
        field->buffer_field.bit_length = (uint32_t)count;
    }
    else
        aml_unref(f->ns, buffer);

    return create_status(f, create(f, &n, field));
}

static status binary_term(frame *f, uint8_t op, aml_object **out)
{
    uint64_t a, b, r = 0;
    target   t;
    status   s;

    if((s = integer_operand(f, &a)) || (s = integer_operand(f, &b)) || (s = parse_target(f, &t))) return s;

    switch(op)
    {
        case 0x72:
            r = a + b;
            break;
        case 0x74:
            r = a - b;
            break;
        case 0x77:
            r = a * b;
            break;
        case 0x79:
            r = b >= 64 ? 0 : a << b;
            break;
        case 0x7A:
            r = b >= 64 ? 0 : a >> b;
            break;
        case 0x7B:
            r = a & b;
            break;
        case 0x7C:
            r = ~(a & b);
            break;
        case 0x7D:
            r = a | b;
            break;
        case 0x7E:
            r = ~(a | b);
            break;
        case 0x7F:
            r = a ^ b;
            break;
        default:  // 0x85, Mod
            if(!b)
            {
                release_target(f, &t);
                return fail(f, "division by zero");
            }

            r = a % b;
            break;
    }

    return result(f, aml_integer(f->ns, r), &t, out);
}

static status unary_term(frame *f, uint8_t op, aml_object **out)
{
    uint64_t a, r = 0;
    target   t;
    status   s;

    if((s = integer_operand(f, &a)) || (s = parse_target(f, &t))) return s;

    a &= aml_ones(f->ns);

    switch(op)
    {
        case 0x80:  // Not
            r = ~a;
            break;
        case 0x81:  // FindSetLeftBit
            for(r = 64; r && !(a >> (r - 1) & 1); r--);
            break;
        case 0x82:  // FindSetRightBit
            if(a)
                for(r = 1; !(a & 1); a >>= 1) r++;
            break;
        case 0x28:  // FromBCD
            for(uint64_t scale = 1; a; a >>= 4, scale *= 10) r += (a & 15) * scale;
            break;
        default:  // 0x29, ToBCD
            for(int shift = 0; a && shift < 64; a /= 10, shift += 4) r |= (a % 10) << shift;
            break;
    }

    return result(f, aml_integer(f->ns, r), &t, out);
}

static status divide_term(frame *f, aml_object **out)
{
    uint64_t a, b;
    target   remainder, quotient;
    status   s;

    if((s = integer_operand(f, &a)) || (s = integer_operand(f, &b)) || (s = parse_target(f, &remainder))) return s;

    if((s = parse_target(f, &quotient)))
    {
        release_target(f, &remainder);
        return s;
    }

    if(!b)
    {
        release_target(f, &remainder);
        release_target(f, &quotient);
        return fail(f, "division by zero");
    }

    aml_object *r = aml_integer(f->ns, a % b);

    s = r ? store(f, r, &remainder) : fail(f, "no memory");
    aml_unref(f->ns, r);
    release_target(f, &remainder);

    if(s)
    {
        release_target(f, &quotient);
        return s;
    }

    return result(f, aml_integer(f->ns, a / b), &quotient, out);
}

/** Compares @p a with @p b converted to @p a's type: negative, zero or positive in @p order. */
static bool compare_objects(aml_namespace *ns, aml_object *a, aml_object *b, int *order)
{
    aml_object *va = aml_value(ns, a), *vb = NULL;
    bool        ok = false;

    if(!va) return false;

    if(va->type == AML_INTEGER)
    {
        uint64_t x = va->integer, y;

        if((ok = aml_get_integer(ns, b, &y))) *order = x < y ? -1 : x > y;
    }
    else if(va->type == AML_STRING || va->type == AML_BUFFER)
    {
        bool           text = va->type == AML_STRING;
        const uint8_t *pa   = text ? (const uint8_t *)va->string.data : va->buffer.data, *pb;
        uint32_t       la   = text ? va->string.length : va->buffer.length, lb;

        vb = text ? aml_get_string(ns, b, AML_CONVERT_IMPLICIT) : aml_get_buffer(ns, b);

        if(vb)
        {
            pb     = text ? (const uint8_t *)vb->string.data : vb->buffer.data;
            lb     = text ? vb->string.length : vb->buffer.length;
            int c  = base_memcmp(pa, pb, la < lb ? la : lb);
            *order = c ? c : la < lb ? -1 : la > lb;
            ok     = true;
        }
    }

    aml_unref(ns, va);
    aml_unref(ns, vb);

    return ok;
}

static status compare_term(frame *f, uint8_t op, aml_object **out)
{
    aml_object *a, *b;
    status      s;
    int         order;

    if((s = operand(f, &a))) return s;

    if((s = operand(f, &b)))
    {
        aml_unref(f->ns, a);
        return s;
    }

    bool ok = compare_objects(f->ns, a, b, &order);

    aml_unref(f->ns, a);
    aml_unref(f->ns, b);

    if(!ok) return fail(f, "objects cannot be compared");

    bool r = op == 0x93 ? order == 0 : op == 0x94 ? order > 0 : order < 0;

    return integer_term(f, r ? aml_ones(f->ns) : 0, out);
}

static aml_object *join(aml_namespace *ns, uint8_t type, const void *a, uint32_t la, const void *b, uint32_t lb)
{
    aml_object *o = type == AML_STRING ? aml_new_string(ns, NULL, la + lb) : aml_new_buffer(ns, NULL, la + lb);
    uint8_t    *d;

    if(!o) return NULL;

    d = type == AML_STRING ? (uint8_t *)o->string.data : o->buffer.data;
    base_memcpy(d, a, la);
    base_memcpy(d + la, b, lb);

    return o;
}

static status concatenate_term(frame *f, bool resources, aml_object **out)
{
    aml_object *a, *b, *va = NULL, *vb = NULL, *r = NULL;
    target      t;
    status      s;

    if((s = operand(f, &a))) return s;

    if((s = operand(f, &b)))
    {
        aml_unref(f->ns, a);
        return s;
    }

    if((s = parse_target(f, &t)))
    {
        aml_unref(f->ns, a);
        aml_unref(f->ns, b);
        return s;
    }

    va = aml_value(f->ns, a);

    if(resources)
    {
        // Two resource templates make one, with the first one's end tag dropped and a new one at the end.
        aml_object *ba = aml_get_buffer(f->ns, a);

        vb = aml_get_buffer(f->ns, b);

        if(ba && vb)
        {
            uint32_t la = ba->buffer.length >= 2 ? ba->buffer.length - 2 : 0;
            uint32_t lb = vb->buffer.length >= 2 ? vb->buffer.length - 2 : 0;

            if((r = join(f->ns, AML_BUFFER, ba->buffer.data, la, vb->buffer.data, lb + 2)))
            {
                r->buffer.data[la + lb]     = 0x79;
                r->buffer.data[la + lb + 1] = 0;
            }
        }

        aml_unref(f->ns, ba);
    }
    else if(va && va->type == AML_INTEGER)
    {
        uint64_t y;

        if(aml_get_integer(f->ns, b, &y))
        {
            uint8_t bytes[16];

            for(uint32_t i = 0; i < f->ns->int_bytes; i++)
            {
                bytes[i]                    = (uint8_t)(va->integer >> (8 * i));
                bytes[f->ns->int_bytes + i] = (uint8_t)(y >> (8 * i));
            }

            r = aml_new_buffer(f->ns, bytes, 2u * f->ns->int_bytes);
        }
    }
    else if(va && va->type == AML_STRING)
    {
        if((vb = aml_get_string(f->ns, b, AML_CONVERT_IMPLICIT)))
            r = join(f->ns, AML_STRING, va->string.data, va->string.length, vb->string.data, vb->string.length);
    }
    else if(va && va->type == AML_BUFFER)
    {
        if((vb = aml_get_buffer(f->ns, b)))
            r = join(f->ns, AML_BUFFER, va->buffer.data, va->buffer.length, vb->buffer.data, vb->buffer.length);
    }

    aml_unref(f->ns, a);
    aml_unref(f->ns, b);
    aml_unref(f->ns, va);
    aml_unref(f->ns, vb);

    if(!r)
    {
        release_target(f, &t);
        return fail(f, "cannot concatenate");
    }

    return result(f, r, &t, out);
}

static status index_term(frame *f, aml_object **out)
{
    aml_object *source, *container;
    uint64_t    index;
    target      t;
    status      s;

    if((s = operand(f, &source))) return s;

    container = aml_value(f->ns, source);
    aml_unref(f->ns, source);

    if(!container) return fail(f, "bad index source");

    if((s = integer_operand(f, &index)) || (s = parse_target(f, &t)))
    {
        aml_unref(f->ns, container);
        return s;
    }

    uint64_t size = container->type == AML_PACKAGE  ? container->package.count
                    : container->type == AML_BUFFER ? container->buffer.length
                    : container->type == AML_STRING ? container->string.length
                                                    : 0;

    if(index >= size)
    {
        aml_unref(f->ns, container);
        release_target(f, &t);
        return fail(f, "index out of range");
    }

    aml_object *r = reference_to(f, NULL, container, (uint32_t)index);

    aml_unref(f->ns, container);

    return result(f, r, &t, out);
}

static status match_term(frame *f, aml_object **out)
{
    aml_object *source, *package, *operands[2] = {0};
    uint8_t     ops[2];
    uint64_t    start, found = aml_ones(f->ns);
    status      s;

    if((s = operand(f, &source))) return s;

    package = aml_value(f->ns, source);
    aml_unref(f->ns, source);

    if(!package || package->type != AML_PACKAGE)
    {
        aml_unref(f->ns, package);
        return fail(f, "match in a non-package");
    }

    for(int i = 0; i < 2 && s == S_OK; i++)
    {
        if(f->p >= f->end)
            s = fail(f, "truncated match");
        else
        {
            ops[i] = *f->p++;
            s      = operand(f, &operands[i]);
        }
    }

    if(s == S_OK) s = integer_operand(f, &start);

    for(uint64_t i = start; s == S_OK && i < package->package.count; i++)
    {
        aml_object *e    = package->package.items[i];
        bool        both = true;

        for(int k = 0; k < 2 && both; k++)
        {
            int order;

            if(ops[k] == 0) continue;

            // The element is compared with the operand: MEQ, MLE, MLT, MGE, MGT.
            if(!e || !compare_objects(f->ns, e, operands[k], &order))
                both = false;
            else
                both = ops[k] == 1   ? order == 0
                       : ops[k] == 2 ? order <= 0
                       : ops[k] == 3 ? order < 0
                       : ops[k] == 4 ? order >= 0
                                     : order > 0;
        }

        if(both)
        {
            found = i;
            break;
        }
    }

    aml_unref(f->ns, package);
    aml_unref(f->ns, operands[0]);
    aml_unref(f->ns, operands[1]);

    return s ? s : integer_term(f, found, out);
}

/** ToBuffer, ToDecimalString, ToHexString, ToInteger: operand and target. */
static status convert_term(frame *f, uint8_t op, aml_object **out)
{
    aml_object *a, *r = NULL;
    target      t;
    status      s;

    if((s = operand(f, &a))) return s;

    if((s = parse_target(f, &t)))
    {
        aml_unref(f->ns, a);
        return s;
    }

    if(op == 0x96)
        r = aml_get_buffer(f->ns, a);
    else if(op == 0x97 || op == 0x98)
        r = aml_get_string(f->ns, a, op == 0x97 ? AML_CONVERT_DECIMAL : AML_CONVERT_HEX);
    else
    {
        aml_object *v = aml_value(f->ns, a);
        uint64_t    i;

        if(v && v->type == AML_STRING)
            r = aml_integer(f->ns, aml_parse_integer(v->string.data, true));
        else if(v && aml_to_integer(f->ns, v, &i))
            r = aml_integer(f->ns, i);

        aml_unref(f->ns, v);
    }

    aml_unref(f->ns, a);

    // A conversion returns a new object, which the target may change without changing the operand.
    if(r && r->refs > 1)
    {
        aml_object *c = aml_copy(f->ns, r);

        aml_unref(f->ns, r);
        r = c;
    }

    if(!r)
    {
        release_target(f, &t);
        return fail(f, "conversion failed");
    }

    return result(f, r, &t, out);
}

static status to_string_term(frame *f, aml_object **out)
{
    aml_object *a, *b;
    uint64_t    length;
    target      t;
    status      s;

    if((s = operand(f, &a))) return s;

    if((s = integer_operand(f, &length)) || (s = parse_target(f, &t)))
    {
        aml_unref(f->ns, a);
        return s;
    }

    b = aml_get_buffer(f->ns, a);
    aml_unref(f->ns, a);

    if(!b)
    {
        release_target(f, &t);
        return fail(f, "conversion failed");
    }

    uint32_t n = 0;

    while(n < b->buffer.length && n < length && b->buffer.data[n]) n++;

    aml_object *r = aml_new_string(f->ns, (const char *)b->buffer.data, n);

    aml_unref(f->ns, b);

    return result(f, r, &t, out);
}

static status mid_term(frame *f, aml_object **out)
{
    aml_object *a, *v, *r = NULL;
    uint64_t    index, length;
    target      t;
    status      s;

    if((s = operand(f, &a))) return s;

    if((s = integer_operand(f, &index)) || (s = integer_operand(f, &length)) || (s = parse_target(f, &t)))
    {
        aml_unref(f->ns, a);
        return s;
    }

    v = aml_value(f->ns, a);
    aml_unref(f->ns, a);

    if(v && (v->type == AML_STRING || v->type == AML_BUFFER))
    {
        bool           text = v->type == AML_STRING;
        const uint8_t *data = text ? (const uint8_t *)v->string.data : v->buffer.data;
        uint32_t       size = text ? v->string.length : v->buffer.length;

        if(index > size) index = size;

        if(length > size - index) length = size - index;

        r = join(f->ns, v->type, data + index, (uint32_t)length, NULL, 0);
    }

    aml_unref(f->ns, v);

    if(!r)
    {
        release_target(f, &t);
        return fail(f, "mid of a non-string");
    }

    return result(f, r, &t, out);
}

static status copy_object_term(frame *f, aml_object **out)
{
    aml_object *a, *v;
    target      t;
    status      s;

    if((s = operand(f, &a))) return s;

    if((s = parse_target(f, &t)))
    {
        aml_unref(f->ns, a);
        return s;
    }

    // CopyObject() replaces the target, whatever its type, with no conversion.
    v = aml_copy(f->ns, a);

    if(!v)
        s = fail(f, "no memory");
    else if(t.kind == T_NODE)
    {
        aml_unref(f->ns, t.node->object);
        t.node->object = aml_ref(v);
    }
    else if(t.kind == T_LOCAL || t.kind == T_ARG)
    {
        aml_object **slot = t.kind == T_LOCAL ? &f->locals[t.index] : &f->args[t.index];

        aml_unref(f->ns, *slot);
        *slot = aml_ref(v);
    }
    else
        s = store(f, v, &t);

    release_target(f, &t);
    aml_unref(f->ns, a);

    if(s)
    {
        aml_unref(f->ns, v);
        return s;
    }

    *out = v;

    return S_OK;
}

static status step_term(frame *f, bool up, aml_object **out)
{
    target   t;
    uint64_t v;
    status   s;

    if((s = parse_target(f, &t))) return s;

    aml_object *current = target_value(f, &t);
    bool        ok      = current && aml_get_integer(f->ns, current, &v);

    aml_unref(f->ns, current);

    if(!ok)
    {
        release_target(f, &t);
        return fail(f, "increment of a non-integer");
    }

    return result(f, aml_integer(f->ns, up ? v + 1 : v - 1), &t, out);
}

static status reference_term(frame *f, aml_object **out)
{
    target t;
    status s;

    if((s = parse_target(f, &t))) return s;

    if(t.kind == T_NODE)
        *out = reference_to(f, t.node, NULL, 0);
    else if(t.kind == T_REF)
        *out = aml_ref(t.ref);
    else
    {
        aml_object *slot = t.kind == T_LOCAL ? f->locals[t.index] : t.kind == T_ARG ? f->args[t.index] : NULL;

        if(!slot || slot->type != AML_REFERENCE)
        {
            release_target(f, &t);
            return fail(f, "reference to a local variable");
        }

        *out = aml_ref(slot);
    }

    release_target(f, &t);

    return *out ? S_OK : fail(f, "no memory");
}

static status cond_ref_term(frame *f, aml_object **out)
{
    aml_object *r = NULL;
    target      t;
    status      s = S_OK;

    if(f->p < f->end && name_start(*f->p))
    {
        // The object may not exist: that is what CondRefOf() asks.
        name      n;
        aml_node *node;

        if(!parse_name(f, &n)) return fail(f, "bad name");

        if((node = resolve(f, &n, true)) && !(r = reference_to(f, node, NULL, 0))) return fail(f, "no memory");
    }
    else if(!(s = parse_target(f, &t)))
    {
        aml_object *slot = t.kind == T_LOCAL ? f->locals[t.index] : t.kind == T_ARG ? f->args[t.index] : t.ref;

        r = aml_ref(slot);
        release_target(f, &t);
    }

    if(s == S_OK) s = parse_target(f, &t);

    if(s)
    {
        aml_unref(f->ns, r);
        return s;
    }

    if(r) s = store(f, r, &t);

    release_target(f, &t);
    aml_unref(f->ns, r);

    return s ? s : integer_term(f, r ? aml_ones(f->ns) : 0, out);
}

static status deref_term(frame *f, aml_object **out)
{
    aml_object *a;
    status      s;

    if((s = operand(f, &a))) return s;

    if(a->type == AML_STRING)
    {
        aml_node *node = resolve_text(f, a->string.data);

        aml_unref(f->ns, a);

        if(!node) return fail(f, "DerefOf() an undefined name");

        if(aml_node_type(node) == AML_METHOD) return fail(f, "DerefOf() a method");

        *out = node->object ? aml_value(f->ns, node->object) : NULL;
    }
    else
    {
        *out = a->type == AML_REFERENCE ? aml_value(f->ns, a) : NULL;
        aml_unref(f->ns, a);
    }

    return *out ? S_OK : fail(f, "bad DerefOf()");
}

static status type_term(frame *f, bool size, aml_object **out)
{
    target  t;
    status  s;
    uint8_t type = AML_UNINITIALIZED;

    if((s = parse_target(f, &t))) return s;

    if(size)
    {
        aml_object *v = target_value(f, &t);
        uint64_t    n = 0;

        if(v && v->type == AML_STRING)
            n = v->string.length;
        else if(v && v->type == AML_BUFFER)
            n = v->buffer.length;
        else if(v && v->type == AML_PACKAGE)
            n = v->package.count;
        else
            s = fail(f, "SizeOf() a non-data object");

        aml_unref(f->ns, v);
        release_target(f, &t);

        return s ? s : integer_term(f, n, out);
    }

    if(t.kind == T_DEBUG)
        type = AML_DEBUG;
    else if(t.kind == T_NODE)
        type = aml_node_type(t.node);
    else
    {
        aml_object *o = t.kind == T_LOCAL ? f->locals[t.index] : t.kind == T_ARG ? f->args[t.index] : t.ref;

        if(o && o->type == AML_REFERENCE && o->reference.node)
            type = aml_node_type(o->reference.node);
        else if(o && o->type == AML_REFERENCE)
        {
            aml_object *v = aml_value(f->ns, o);

            type = v ? v->type : AML_UNINITIALIZED;
            aml_unref(f->ns, v);
        }
        else if(o)
            type = o->type;
    }

    release_target(f, &t);

    return integer_term(f, type, out);
}

/** Opcodes that take a SuperName and do nothing here: Notify, Acquire, Release, Signal, Reset, Wait. */
static status sync_term(frame *f, uint8_t op, aml_object **out)
{
    target   t;
    uint64_t value = 0;
    status   s;

    if((s = parse_target(f, &t))) return s;

    release_target(f, &t);

    if(op == 0x23)
    {
        if((uint32_t)(f->end - f->p) < 2) return fail(f, "truncated acquire");

        f->p += 2;
        return integer_term(f, 0, out);  // Acquired: there is only one thread.
    }

    if(op == 0x86 || op == 0x25)
    {
        if((s = integer_operand(f, &value))) return s;

        if(op == 0x25) return integer_term(f, 0, out);  // The event is taken as signalled.
    }

    return S_OK;
}

static status ext_term(frame *f, aml_object **out)
{
    aml_namespace *ns = f->ns;
    name           n;
    uint64_t       value;
    status         s;

    if(f->p >= f->end) return fail(f, "truncated opcode");

    uint8_t op = *f->p++;

    switch(op)
    {
        case 0x01:  // Mutex
        case 0x02:  // Event
            if(!parse_name(f, &n) || (op == 0x01 && f->p >= f->end)) return fail(f, "bad name");

            if(op == 0x01) f->p++;

            return create_status(f, create(f, &n, aml_new(ns, op == 0x01 ? AML_MUTEX : AML_EVENT)));
        case 0x12:
            return cond_ref_term(f, out);
        case 0x13:
            return create_field_term(f, 0, out);
        case 0x21:  // Stall
        case 0x22:  // Sleep
            if((s = integer_operand(f, &value))) return s;

            if(op == 0x21 && ns->host.stall) ns->host.stall(ns->host.context, value);
            if(op == 0x22 && ns->host.sleep) ns->host.sleep(ns->host.context, value);

            return S_OK;
        case 0x23:
        case 0x24:
        case 0x25:
        case 0x26:
        case 0x27:
            return sync_term(f, op, out);
        case 0x28:
        case 0x29:
            return unary_term(f, op, out);
        case 0x30:
            return integer_term(f, 0x20261216, out);
        case 0x32:  // Fatal
            if((uint32_t)(f->end - f->p) < 5) return fail(f, "truncated fatal");

            f->p += 5;

            if((s = integer_operand(f, &value))) return s;

            return fail(f, "Fatal()");
        case 0x33:
            return integer_term(f, ns->host.timer ? ns->host.timer(ns->host.context) : 0, out);
        case 0x80:
            return region_term(f);
        case 0x81:
            return field_term(f, 0);
        case 0x82:
            return device_term(f, AML_DEVICE);
        case 0x83:
            return device_term(f, AML_PROCESSOR);
        case 0x84:
            return device_term(f, AML_POWER_RESOURCE);
        case 0x85:
            return device_term(f, AML_THERMAL_ZONE);
        case 0x86:
            return field_term(f, 2);
        case 0x87:
            return field_term(f, 1);
        case 0x88:  // DataTableRegion: a region with no handler, which fails when accessed.
        {
            if(!parse_name(f, &n)) return fail(f, "bad name");

            for(int i = 0; i < 3; i++)
            {
                aml_object *o;

                if((s = operand(f, &o))) return s;

                aml_unref(ns, o);
            }

            aml_object *r = aml_new(ns, AML_REGION);

            if(r) r->region.space = 0x7E;

            return create_status(f, create(f, &n, r));
        }
        default:
            return fail(f, "unsupported opcode");
    }
}

static status term_body(frame *f, aml_object **out)
{
    aml_namespace *ns = f->ns;
    name           n;
    status         s;

    if(f->p >= f->end) return fail(f, "unexpected end");

    f->op      = f->p;
    uint8_t op = *f->p++;

    switch(op)
    {
        case 0x00:
        case 0x01:
            return integer_term(f, op, out);
        case 0xFF:
            return integer_term(f, aml_ones(ns), out);
        case 0x0A:
            return constant(f, 1, out);
        case 0x0B:
            return constant(f, 2, out);
        case 0x0C:
            return constant(f, 4, out);
        case 0x0E:
            return constant(f, 8, out);
        case 0x0D:
            return string_term(f, out);
        case 0x06:  // Alias
        {
            name      alias;
            aml_node *source, *node;

            if(!parse_name(f, &n) || !parse_name(f, &alias)) return fail(f, "bad alias");

            if(!(source = resolve(f, &n, true))) return create_status(f, NULL);

            if((node = create(f, &alias, aml_new(ns, AML_UNINITIALIZED))))
            {
                aml_unref(ns, node->object);
                node->object = NULL;
                node->alias  = source;
            }

            return create_status(f, node);
        }
        case 0x08:  // Name
        {
            aml_object *value;

            if(!parse_name(f, &n)) return fail(f, "bad name");

            if((s = operand(f, &value))) return s;

            return create_status(f, create(f, &n, value));
        }
        case 0x10:  // Scope
        {
            const uint8_t *end, *saved = f->end;
            aml_node      *node;
            bool           ok;

            if(!package_end(f, &end)) return fail(f, "bad package length");

            f->end = end;
            ok     = parse_name(f, &n);
            f->end = saved;

            if(!ok) return fail(f, "bad name");

            if(!(node = resolve(f, &n, true)))
            {
                f->p = end;
                return f->method ? fail(f, "scope of an undefined object") : create_status(f, NULL);
            }

            return scope_body(f, node, end);
        }
        case 0x11:
            return buffer_term(f, out);
        case 0x12:
        case 0x13:
            return package_term(f, op == 0x13, out);
        case 0x14:
            return method_term(f);
        case 0x15:  // External
            if(!parse_name(f, &n) || (uint32_t)(f->end - f->p) < 2) return fail(f, "bad external");

            f->p += 2;
            return S_OK;
        case 0x5B:
            return ext_term(f, out);
        case 0x5C:
        case 0x5E:
        case 0x2E:
        case 0x2F:
        case '_':
            f->p--;
            return name_term(f, out);
        case 0x60:
        case 0x61:
        case 0x62:
        case 0x63:
        case 0x64:
        case 0x65:
        case 0x66:
        case 0x67:
        case 0x68:
        case 0x69:
        case 0x6A:
        case 0x6B:
        case 0x6C:
        case 0x6D:
        case 0x6E:
        {
            aml_object *o = op <= 0x67 ? f->locals[op - 0x60] : f->args[op - 0x68];

            if(!o) return fail(f, op <= 0x67 ? "uninitialized local" : "missing argument");

            *out = aml_ref(o);
            return S_OK;
        }
        case 0x70:  // Store
        {
            aml_object *value;
            target      t;

            if((s = operand(f, &value))) return s;

            if((s = parse_target(f, &t)))
            {
                aml_unref(ns, value);
                return s;
            }

            return result(f, value, &t, out);
        }
        case 0x71:
            return reference_term(f, out);
        case 0x72:
        case 0x74:
        case 0x77:
        case 0x79:
        case 0x7A:
        case 0x7B:
        case 0x7C:
        case 0x7D:
        case 0x7E:
        case 0x7F:
        case 0x85:
            return binary_term(f, op, out);
        case 0x73:
        case 0x84:
            return concatenate_term(f, op == 0x84, out);
        case 0x75:
        case 0x76:
            return step_term(f, op == 0x75, out);
        case 0x78:
            return divide_term(f, out);
        case 0x80:
        case 0x81:
        case 0x82:
            return unary_term(f, op, out);
        case 0x83:
            return deref_term(f, out);
        case 0x86:
            return sync_term(f, op, out);
        case 0x87:
        case 0x8E:
            return type_term(f, op == 0x87, out);
        case 0x88:
            return index_term(f, out);
        case 0x89:
            return match_term(f, out);
        case 0x8A:
            return create_field_term(f, 32, out);
        case 0x8B:
            return create_field_term(f, 16, out);
        case 0x8C:
            return create_field_term(f, 8, out);
        case 0x8D:
            return create_field_term(f, 1, out);
        case 0x8F:
            return create_field_term(f, 64, out);
        case 0x90:
        case 0x91:
        {
            uint64_t a, b;

            if((s = integer_operand(f, &a)) || (s = integer_operand(f, &b))) return s;

            return integer_term(f, (op == 0x90 ? a && b : a || b) ? aml_ones(ns) : 0, out);
        }
        case 0x92:
        {
            uint64_t a;

            if((s = integer_operand(f, &a))) return s;

            return integer_term(f, a ? 0 : aml_ones(ns), out);
        }
        case 0x93:
        case 0x94:
        case 0x95:
            return compare_term(f, op, out);
        case 0x96:
        case 0x97:
        case 0x98:
        case 0x99:
            return convert_term(f, op, out);
        case 0x9C:
            return to_string_term(f, out);
        case 0x9D:
            return copy_object_term(f, out);
        case 0x9E:
            return mid_term(f, out);
        case 0x9F:
            return S_CONTINUE;
        case 0xA0:
            return if_term(f);
        case 0xA1:  // An Else whose If was not taken has been consumed by the If; this one follows a skipped If.
        {
            const uint8_t *end;

            if(!package_end(f, &end)) return fail(f, "bad package length");

            f->p = end;
            return S_OK;
        }
        case 0xA2:
            return while_term(f);
        case 0xA3:
        case 0xCC:
            return S_OK;
        case 0xA4:  // Return
        {
            aml_object *value;

            if((s = operand(f, &value))) return s;

            aml_unref(ns, f->ret);
            f->ret = value;
            return S_RETURN;
        }
        case 0xA5:
            return S_BREAK;
        default:
            if(op >= 'A' && op <= 'Z')
            {
                f->p--;
                return name_term(f, out);
            }

            return fail(f, "unsupported opcode");
    }
}

static status term(frame *f, aml_object **out)
{
    status s;

    *out = NULL;

    if(f->nest >= AML_MAX_NEST) return fail(f, "nested too deeply");

    f->nest++;
    s = term_body(f, out);
    f->nest--;

    if(s != S_OK && *out)
    {
        aml_unref(f->ns, *out);
        *out = NULL;
    }

    return s;
}

int aml_invoke(aml_namespace *ns, aml_node *node, aml_object **args, uint32_t count, aml_object **out)
{
    aml_object *o;

    node = aml_node_target(node);
    *out = NULL;

    if(!node || !(o = node->object)) return AML_FAILED;

    if(o->type != AML_METHOD)
    {
        *out = aml_value(ns, o);
        return *out ? AML_OK : AML_FAILED;
    }

    if(o->method.native) return o->method.native(ns, args, count, out) ? AML_OK : AML_FAILED;

    if(ns->calls >= AML_MAX_CALLS)
    {
        aml_log(ns, "AML error: method calls nested too deeply");
        return AML_FAILED;
    }

    frame f = {.ns = ns, .p = o->method.code, .end = o->method.code + o->method.length, .scope = node, .method = node};

    for(uint32_t i = 0; i < count && i < 7; i++) f.args[i] = aml_ref(args[i]);

    ns->calls++;

    status s = term_list(&f, f.end);

    ns->calls--;

    for(int i = 0; i < 8; i++) aml_unref(ns, f.locals[i]);
    for(int i = 0; i < 7; i++) aml_unref(ns, f.args[i]);

    while(f.temps)
    {
        temp *t = f.temps;

        f.temps = t->next;
        aml_node_delete(ns, t->node);
        aml_free(ns, t);
    }

    if(s == S_RETURN)
        *out = f.ret;
    else
        aml_unref(ns, f.ret);

    return s == S_ERROR ? AML_FAILED : AML_OK;
}

bool aml_load_table(aml_namespace *ns, const void *table, size_t length)
{
    const uint8_t *t = table;
    uint32_t       size;

    if(length < 36 || (base_memcmp(t, "DSDT", 4) && base_memcmp(t, "SSDT", 4) && base_memcmp(t, "PSDT", 4)))
        return false;

    base_memcpy(&size, t + 4, 4);

    if(size < 36 || size > length) return false;

    if(!base_memcmp(t, "DSDT", 4))
    {
        ns->int_bytes = t[8] < 2 ? 4 : 8;
        ns->have_dsdt = true;
    }

    frame f = {.ns = ns, .p = t + 36, .end = t + size, .scope = &ns->root};

    term_list(&f, f.end);

    return true;
}
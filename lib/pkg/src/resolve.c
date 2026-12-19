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
 * @file resolve.c
 * @brief Resolving packages' dependencies and conflicts, to install and to remove.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <pkg/resolve.h>

pkg_info pkg_info_of(const pkg_manifest *manifest)
{
    pkg_info info;

    memset(&info, 0, sizeof(info));
    snprintf(info.name, sizeof(info.name), "%s", manifest->name);
    snprintf(info.version, sizeof(info.version), "%s", manifest->version);
    info.depends        = manifest->depends;
    info.depend_count   = manifest->depend_count;
    info.conflicts      = manifest->conflicts;
    info.conflict_count = manifest->conflict_count;
    return info;
}

typedef struct
{
    const pkg_info *available, *installed;
    uint32_t        available_count, installed_count;
    uint8_t        *state;  ///< Of each available package: 0 not chosen, 1 being visited, 2 chosen.
    uint32_t       *order, count;
    pkg_problem    *problem;
} resolver;

static void set_problem(pkg_problem *p, const char *package, const char *by, const pkg_dependency *need)
{
    memset(p, 0, sizeof(*p));
    snprintf(p->package, sizeof(p->package), "%s", package);

    if(by) snprintf(p->by, sizeof(p->by), "%s", by);

    if(need) p->need = *need;
}

static const pkg_info *installed_named(const resolver *r, const char *name)
{
    for(uint32_t i = 0; i < r->installed_count; i++)
        if(!pkg_name_compare(r->installed[i].name, name)) return &r->installed[i];

    return NULL;
}

/** The chosen package named @p name, or NULL. */
static const pkg_info *chosen_named(const resolver *r, const char *name)
{
    for(uint32_t i = 0; i < r->count; i++)
        if(!pkg_name_compare(r->available[r->order[i]].name, name)) return &r->available[r->order[i]];

    return NULL;
}

/** The newest available version of @p name that meets @p need (any, when NULL); -1 when there is none. */
static long newest(const resolver *r, const char *name, const pkg_dependency *need, bool *any_named)
{
    long best = -1;

    *any_named = false;

    for(uint32_t i = 0; i < r->available_count; i++)
    {
        const pkg_info *a = &r->available[i];

        if(pkg_name_compare(a->name, name)) continue;

        *any_named = true;

        if(need && !pkg_version_satisfies(a->version, need)) continue;

        if(best < 0 || pkg_version_compare(a->version, r->available[best].version) > 0) best = (long)i;
    }

    return best;
}

static pkg_resolve_status choose(resolver *r, uint32_t index);

/** Meets one need of @p by: installed already, chosen already, or chosen now. */
static pkg_resolve_status need(resolver *r, const pkg_info *by, const pkg_dependency *d)
{
    const pkg_info *chosen = chosen_named(r, d->name);

    if(chosen)
    {
        if(pkg_version_satisfies(chosen->version, d)) return PKG_RESOLVE_OK;

        set_problem(r->problem, d->name, by->name, d);
        return PKG_RESOLVE_VERSION;
    }

    // A package being visited is on the way to being chosen: a cycle, which its order cannot satisfy and needs not.
    for(uint32_t i = 0; i < r->available_count; i++)
        if(r->state[i] == 1 && !pkg_name_compare(r->available[i].name, d->name))
        {
            if(pkg_version_satisfies(r->available[i].version, d)) return PKG_RESOLVE_OK;

            set_problem(r->problem, d->name, by->name, d);
            return PKG_RESOLVE_VERSION;
        }

    const pkg_info *installed = installed_named(r, d->name);

    if(installed && pkg_version_satisfies(installed->version, d)) return PKG_RESOLVE_OK;

    bool any;
    long best = newest(r, d->name, d, &any);

    if(best < 0)
    {
        set_problem(r->problem, d->name, by->name, d);
        return any || installed ? PKG_RESOLVE_VERSION : PKG_RESOLVE_MISSING;
    }

    return choose(r, (uint32_t)best);
}

/** Chooses available package @p index, after what it needs. */
static pkg_resolve_status choose(resolver *r, uint32_t index)
{
    if(r->state[index]) return PKG_RESOLVE_OK;

    const pkg_info *p = &r->available[index];

    r->state[index] = 1;

    for(uint32_t i = 0; i < p->depend_count; i++)
    {
        pkg_resolve_status status = need(r, p, &p->depends[i]);

        if(status != PKG_RESOLVE_OK) return status;
    }

    r->state[index]      = 2;
    r->order[r->count++] = index;
    return PKG_RESOLVE_OK;
}

/** Whether @p a conflicts with @p b, either way. */
static bool conflicting(const pkg_info *a, const pkg_info *b)
{
    for(uint32_t i = 0; i < a->conflict_count; i++)
        if(!pkg_name_compare(a->conflicts[i].name, b->name) && pkg_version_satisfies(b->version, &a->conflicts[i]))
            return true;

    for(uint32_t i = 0; i < b->conflict_count; i++)
        if(!pkg_name_compare(b->conflicts[i].name, a->name) && pkg_version_satisfies(a->version, &b->conflicts[i]))
            return true;

    return false;
}

/** The checks on the whole: no conflicts, and the packages that stay keep what they need. */
static pkg_resolve_status check(resolver *r)
{
    for(uint32_t i = 0; i < r->count; i++)
    {
        const pkg_info *a = &r->available[r->order[i]];

        for(uint32_t j = i + 1; j < r->count; j++)
            if(conflicting(a, &r->available[r->order[j]]))
            {
                set_problem(r->problem, a->name, r->available[r->order[j]].name, NULL);
                return PKG_RESOLVE_CONFLICT;
            }

        for(uint32_t j = 0; j < r->installed_count; j++)
            if(pkg_name_compare(r->installed[j].name, a->name) && !chosen_named(r, r->installed[j].name) &&
               conflicting(a, &r->installed[j]))
            {
                set_problem(r->problem, a->name, r->installed[j].name, NULL);
                return PKG_RESOLVE_CONFLICT;
            }
    }

    // An installed package that stays, needing one that is upgraded, must still be content with it.
    for(uint32_t i = 0; i < r->installed_count; i++)
    {
        const pkg_info *staying = &r->installed[i];

        if(chosen_named(r, staying->name)) continue;

        for(uint32_t j = 0; j < staying->depend_count; j++)
        {
            const pkg_info *upgraded = chosen_named(r, staying->depends[j].name);

            if(upgraded && !pkg_version_satisfies(upgraded->version, &staying->depends[j]))
            {
                set_problem(r->problem, upgraded->name, staying->name, &staying->depends[j]);
                return PKG_RESOLVE_VERSION;
            }
        }
    }

    return PKG_RESOLVE_OK;
}

pkg_resolve_status pkg_resolve_install(const pkg_info *available, uint32_t available_count, const pkg_info *installed,
                                       uint32_t installed_count, const char *const *wanted, uint32_t wanted_count,
                                       uint32_t *order, uint32_t *order_count, pkg_problem *problem)
{
    resolver r = {available, installed, available_count, installed_count, calloc(available_count + 1, 1),
                  order,     0,         problem};

    memset(problem, 0, sizeof(*problem));
    *order_count = 0;

    if(!r.state) return PKG_RESOLVE_NO_MEMORY;

    pkg_resolve_status status = PKG_RESOLVE_OK;

    for(uint32_t i = 0; i < wanted_count && status == PKG_RESOLVE_OK; i++)
    {
        bool any;
        long best = newest(&r, wanted[i], NULL, &any);

        if(best < 0)
        {
            set_problem(problem, wanted[i], NULL, NULL);
            status = PKG_RESOLVE_MISSING;
        }
        else
            status = choose(&r, (uint32_t)best);
    }

    if(status == PKG_RESOLVE_OK) status = check(&r);

    free(r.state);
    *order_count = status == PKG_RESOLVE_OK ? r.count : 0;
    return status;
}

pkg_resolve_status pkg_resolve_remove(const pkg_info *installed, uint32_t installed_count, const char *name,
                                      pkg_problem *problem)
{
    memset(problem, 0, sizeof(*problem));
    set_problem(problem, name, NULL, NULL);

    if(!pkg_name_compare(name, PKG_SYSTEM)) return PKG_RESOLVE_PROTECTED;

    bool found = false;

    for(uint32_t i = 0; i < installed_count; i++) found = found || !pkg_name_compare(installed[i].name, name);

    if(!found) return PKG_RESOLVE_NOT_INSTALLED;

    for(uint32_t i = 0; i < installed_count; i++)
    {
        if(!pkg_name_compare(installed[i].name, name)) continue;

        for(uint32_t j = 0; j < installed[i].depend_count; j++)
            if(!pkg_name_compare(installed[i].depends[j].name, name))
            {
                set_problem(problem, name, installed[i].name, &installed[i].depends[j]);
                return PKG_RESOLVE_NEEDED;
            }
    }

    return PKG_RESOLVE_OK;
}

void pkg_resolve_message(pkg_resolve_status status, const pkg_problem *p, char *out, size_t size)
{
    char need[PKG_NAME_MAX + PKG_VERSION_MAX + 8] = "";

    if(p->need.relation != PKG_ANY) pkg_dependencies_format(&p->need, 1, need, sizeof(need));

    switch(status)
    {
        case PKG_RESOLVE_OK:
            snprintf(out, size, "No problem");
            break;
        case PKG_RESOLVE_MISSING:
            if(p->by[0])
                snprintf(out, size, "%s needs %s, which no repository has", p->by, p->package);
            else
                snprintf(out, size, "No repository has %s", p->package);
            break;
        case PKG_RESOLVE_VERSION:
            snprintf(out, size, "%s needs %s, which no repository has in that version", p->by[0] ? p->by : "A package",
                     need[0] ? need : p->package);
            break;
        case PKG_RESOLVE_CONFLICT:
            snprintf(out, size, "%s conflicts with %s", p->package, p->by);
            break;
        case PKG_RESOLVE_NEEDED:
            snprintf(out, size, "%s is needed by %s", p->package, p->by);
            break;
        case PKG_RESOLVE_PROTECTED:
            snprintf(out, size, "%s is DOS64 itself, which can be upgraded but not removed", p->package);
            break;
        case PKG_RESOLVE_NOT_INSTALLED:
            snprintf(out, size, "%s is not installed", p->package);
            break;
        default:
            snprintf(out, size, "There is not enough memory");
            break;
    }
}
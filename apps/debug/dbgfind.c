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
 * @file dbgfind.c
 * @brief Where DEBUG finds an image's debugging information (D379), matched by the image's GUID and age: DWARF, in the
 * image or a debug file, or CodeView in a PDB.
 */

#include "dbgfind.h"

#include <stdio.h>
#include <string.h>

#define PATH_SIZE 520

static bool is_separator(char c) { return c == '\\' || c == '/'; }

/** The image's file name, without its directory: "FORMAT.EXE". */
static const char *file_name(const char *path)
{
    const char *name = path;

    for(const char *p = path; *p; p++)
        if(is_separator(*p) || *p == ':') name = p + 1;

    return name;
}

/** @p path with its extension replaced by .DBG, in the same case as its name. */
static void debug_name(const char *path, char *out, size_t size)
{
    const char *name  = file_name(path);
    const char *dot   = strrchr(name, '.');
    size_t      stem  = dot ? (size_t)(dot - path) : strlen(path);
    bool        lower = false;

    for(const char *p = name; *p; p++)
        if(*p >= 'a' && *p <= 'z') lower = true;

    snprintf(out, size, "%.*s%s", (int)stem, path, lower ? ".dbg" : ".DBG");
}

/**
 * Joins @p directory, of @p length characters, and @p name with a backslash, or a slash when the directory has only
 * those, unless it ends in a separator already.
 */
static void join(char *out, size_t size, const char *directory, size_t length, const char *name)
{
    bool slash   = length && !is_separator(directory[length - 1]) && directory[length - 1] != ':';
    bool forward = memchr(directory, '/', length) && !memchr(directory, '\\', length);

    snprintf(out, size, "%.*s%s%s", (int)length, directory, slash ? (forward ? "/" : "\\") : "", name);
}

/** Loads @p path into @p info when it holds DWARF and the image's GUID and age. */
static bool try_file(dbg_info *info, const pefile *image, const char *path)
{
    dbg_info candidate;

    if(!dbg_info_load_file(&candidate, path)) return false;

    bool matches = candidate.has_dwarf && candidate.pe.has_codeview && image->has_codeview &&
                   candidate.pe.age == image->age && !memcmp(candidate.pe.guid, image->guid, sizeof(image->guid));

    if(!matches)
    {
        dbg_info_free(&candidate);
        return false;
    }

    *info = candidate;

    return true;
}

/**
 * The PDB beside the image at @p image_path that its debug directory names, by its file name alone: its path where it
 * was linked may be another computer's. Read into @p image, the image's model, when its GUID and age are the image's.
 */
static bool try_pdb(dbg_info *image, const char *image_path, char *path, size_t size)
{
    const char *pdb = image->pe.pdb_name;

    if(!image->pe.has_codeview || !pdb || !*pdb) return false;

    join(path, size, image_path, (size_t)(file_name(image_path) - image_path), file_name(pdb));

    return dbg_pdb_load_file(image, path);
}

/** A symbol tree at @p root, of @p length characters: root\FORMAT.EXE\<GUID><age>\FORMAT.DBG. */
static bool try_tree(dbg_info *info, const pefile *image, const char *image_path, const char *root, size_t length,
                     char *path, size_t size)
{
    char key[48], base[PATH_SIZE], level[PATH_SIZE];

    if(!pefile_symbol_key(image, key, sizeof(key))) return false;

    debug_name(file_name(image_path), base, sizeof(base));
    join(path, size, root, length, file_name(image_path));
    join(level, sizeof(level), path, strlen(path), key);
    join(path, size, level, strlen(level), base);

    return try_file(info, image, path);
}

bool dbg_find(dbg_info *info, const char *image_path, const char *tree, const char *search, dbg_found *found,
              char *used, size_t used_size)
{
    char      path[PATH_SIZE];
    dbg_found where = DBG_FOUND_NONE;

    if(!dbg_info_load_file(info, image_path)) return false;

    if(info->has_dwarf)
    {
        where = DBG_FOUND_IMAGE;
        snprintf(path, sizeof(path), "%s", image_path);
    }
    else
    {
        // The image stays loaded while the debug files are tried: its exports join theirs.
        dbg_info image = *info, debug;
        bool     have  = false;

        debug_name(image_path, path, sizeof(path));
        have = try_file(&debug, &image.pe, path);

        if(have) where = DBG_FOUND_BESIDE;

        // A PDB fills the image's own model, which has its sections, its frames and its exports.
        if(!have && try_pdb(&image, image_path, path, sizeof(path))) where = DBG_FOUND_PDB;

        *info = image;

        if(!have && where == DBG_FOUND_NONE && tree && *tree)
        {
            have = try_tree(&debug, &image.pe, image_path, tree, strlen(tree), path, sizeof(path));

            if(have) where = DBG_FOUND_TREE;
        }

        for(const char *s = search; !have && where == DBG_FOUND_NONE && s && *s;)
        {
            size_t length = strcspn(s, ";");

            if(length)
            {
                char name[PATH_SIZE];

                have = try_tree(&debug, &image.pe, image_path, s, length, path, sizeof(path));

                if(!have)
                {
                    debug_name(file_name(image_path), name, sizeof(name));
                    join(path, sizeof(path), s, length, name);
                    have = try_file(&debug, &image.pe, path);
                }

                if(have) where = DBG_FOUND_DBGPATH;
            }

            s += length;

            if(*s == ';') s++;
        }

        if(have)
        {
            dbg_info_add_exports(&debug, &image.pe);
            dbg_info_free(&image);
            *info = debug;
        }
    }

    if(found) *found = where;
    if(used && used_size) snprintf(used, used_size, "%s", where != DBG_FOUND_NONE ? path : "");

    return true;
}
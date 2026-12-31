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
 * @file cjsontest.c
 * @brief Runtime test of the SDK's cJSON: a document parsed, asked, changed and printed, numbers and text that come out
 * as they went in, a file written and read, what is wrong refused at its place, and a JSON Pointer, patch and merge
 * patch of cJSON_Utils.
 *
 * Prints "cjsontest: ok" when everything matches, else what failed; the exit code is the number of failures.
 */

#include <limits.h>
#include <stdio.h>
#include <string.h>

#include <cJSON.h>
#include <cJSON_Utils.h>

static int failures;

static void check(int ok, const char *what)
{
    if(ok) return;

    printf("cjsontest: failed: %s\n", what);
    failures++;
}

/** Whether a value prints, without spaces, as @p expected. */
static int prints(const cJSON *item, const char *expected)
{
    char *text = cJSON_PrintUnformatted(item);
    int   ok   = text && !strcmp(text, expected);

    if(!ok) printf("cjsontest: printed %s, not %s\n", text ? text : "nothing", expected);

    cJSON_free(text);
    return ok;
}

static void check_document(void)
{
    cJSON *disk = cJSON_Parse("{ \"label\": \"DOS64\", \"files\": [ 10, 32 ],\r\n  \"ready\": true, \"none\": null }");

    check(disk != NULL, "a document");

    if(!disk) return;

    const cJSON *label = cJSON_GetObjectItemCaseSensitive(disk, "label");
    cJSON       *files = cJSON_GetObjectItemCaseSensitive(disk, "files");

    check(cJSON_IsString(label) && !strcmp(label->valuestring, "DOS64"), "a member's text");
    check(cJSON_GetArraySize(files) == 2 && cJSON_GetArrayItem(files, 1)->valueint == 32, "an array");
    check(cJSON_IsTrue(cJSON_GetObjectItem(disk, "READY")) && cJSON_IsNull(cJSON_GetObjectItem(disk, "none")),
          "a name in either case");
    check(cJSON_AddItemToArray(files, cJSON_CreateNumber(64)) && cJSON_AddStringToObject(disk, "drive", "C:\\"),
          "additions");
    cJSON_DeleteItemFromObject(disk, "none");
    check(prints(disk, "{\"label\":\"DOS64\",\"files\":[10,32,64],\"ready\":true,\"drive\":\"C:\\\\\"}"),
          "printing");
    cJSON_Delete(disk);
}

static void check_values(void)
{
    static const char numbers[] = "[0.1,-2.5,1e+300,3.1415926535897931,2147483648,-7]";

    cJSON *item = cJSON_Parse(numbers);

    check(item && cJSON_GetArrayItem(item, 1)->valuedouble == -2.5 &&
              cJSON_GetArrayItem(item, 4)->valuedouble == 2147483648.0 &&
              cJSON_GetArrayItem(item, 4)->valueint == INT_MAX,
          "numbers");
    check(prints(item, numbers), "numbers as they were");
    cJSON_Delete(item);

    // Escapes become UTF-8, a pair of surrogates one character.
    item = cJSON_Parse("\"A\\u00f1o \\u20ac \\ud83d\\udcbe\\t\"");
    check(item && !strcmp(item->valuestring, "A\xC3\xB1o \xE2\x82\xAC \xF0\x9F\x92\xBE\t"), "escapes");
    check(prints(item, "\"A\xC3\xB1o \xE2\x82\xAC \xF0\x9F\x92\xBE\\t\""), "UTF-8 printed");
    cJSON_Delete(item);

    char minified[] = "{ \"a\" : /* a comment */ [ 1 , 2 ] }";

    cJSON_Minify(minified);
    check(!strcmp(minified, "{\"a\":[1,2]}"), "minifying");
}

static void check_file(void)
{
    enum
    {
        items = 5000
    };

    static const char name[] = "CJSONTST.JSN";
    static char       text[131072];
    cJSON            *list = cJSON_CreateArray();

    for(int i = 0; i < items; i++) cJSON_AddItemToArray(list, cJSON_CreateNumber(i));

    char *printed = cJSON_Print(list);
    FILE *file    = fopen(name, "w");
    int   ok      = file && printed && fputs(printed, file) >= 0;

    if(file) ok = !fclose(file) && ok;

    size_t got = 0;

    file = fopen(name, "r");

    if(file)
    {
        got = fread(text, 1, sizeof(text) - 1, file);
        fclose(file);
    }

    text[got]   = 0;
    cJSON *read = cJSON_Parse(text);

    check(ok && read && cJSON_Compare(list, read, 1), "a file");
    cJSON_Delete(read);
    cJSON_Delete(list);
    cJSON_free(printed);
    remove(name);
}

static void check_errors(void)
{
    static const char wrong[] = "{\"a\": [1, 2,, 3]}";
    const char       *end     = NULL;
    cJSON            *item    = cJSON_ParseWithOpts(wrong, &end, 1);

    check(!item && end == wrong + 12 && cJSON_GetErrorPtr() == wrong + 12, "an error at its place");
    cJSON_Delete(item);
    item = cJSON_ParseWithOpts("{} more", NULL, 1);
    check(!item, "text after a document");
    cJSON_Delete(item);
    item = cJSON_ParseWithLength("[1]garbage", 3);
    check(item != NULL, "a length");
    cJSON_Delete(item);
}

static void check_utils(void)
{
    cJSON *disk  = cJSON_Parse("{\"files\":[{\"size\":10}],\"a/b\":1}");
    cJSON *patch = cJSON_Parse("[{\"op\":\"replace\",\"path\":\"/files/0/size\",\"value\":32},"
                               "{\"op\":\"remove\",\"path\":\"/a~1b\"}]");
    cJSON *merge = cJSON_Parse("{\"files\":null,\"label\":\"DOS64\"}");

    check(disk && patch && merge, "documents to patch");

    const cJSON *size = cJSONUtils_GetPointer(disk, "/files/0/size");

    check(size && size->valueint == 10, "a JSON Pointer");
    check(cJSONUtils_ApplyPatchesCaseSensitive(disk, patch) == 0 && prints(disk, "{\"files\":[{\"size\":32}]}"),
          "a JSON Patch");
    disk = cJSONUtils_MergePatchCaseSensitive(disk, merge);
    check(prints(disk, "{\"label\":\"DOS64\"}"), "a JSON Merge Patch");
    cJSON_Delete(disk);
    cJSON_Delete(patch);
    cJSON_Delete(merge);
}

int main(void)
{
    check(!strcmp(cJSON_Version(), "1.7.19"), "the version");
    check_document();
    check_values();
    check_file();
    check_errors();
    check_utils();

    if(!failures) puts("cjsontest: ok");

    return failures;
}
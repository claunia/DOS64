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
 * @file exptest.c
 * @brief Runtime test of the SDK's Expat: a document read from a file whole and in pieces, its namespaces, entities and
 * encodings, code page 437 among them, reading stopped and gone on with, and what is wrong or made to do harm refused,
 * at its line and column.
 *
 * Prints "exptest: ok" when everything matches, else what failed; the exit code is the number of failures.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <expat.h>

/** What the handlers saw, as text. */
typedef struct seen
{
    char       text[1024];
    size_t     length;
    XML_Parser parser;
    int        stop_at_text;
} seen;

static int failures;

static void check(int ok, const char *what)
{
    if(ok) return;

    printf("exptest: failed: %s\n", what);
    failures++;
}

static void add(seen *s, const char *text, size_t length)
{
    if(length >= sizeof(s->text) - s->length) length = sizeof(s->text) - s->length - 1;

    memcpy(s->text + s->length, text, length);
    s->length += length;
    s->text[s->length] = 0;
}

static void XMLCALL on_start(void *data, const XML_Char *name, const XML_Char **attributes)
{
    seen *s = data;

    add(s, "<", 1);
    add(s, name, strlen(name));

    for(; *attributes; attributes += 2)
    {
        add(s, " ", 1);
        add(s, attributes[0], strlen(attributes[0]));
        add(s, "=", 1);
        add(s, attributes[1], strlen(attributes[1]));
    }

    add(s, ">", 1);
}

static void XMLCALL on_end(void *data, const XML_Char *name)
{
    (void)name;
    add(data, "</>", 3);
}

static void XMLCALL on_text(void *data, const XML_Char *text, int length)
{
    seen *s = data;

    add(s, text, (size_t)length);

    if(s->stop_at_text)
    {
        s->stop_at_text = 0;
        XML_StopParser(s->parser, XML_TRUE);
    }
}

static XML_Parser new_parser(seen *s, const char *encoding, int namespaces)
{
    XML_Parser parser = namespaces ? XML_ParserCreateNS(encoding, '|') : XML_ParserCreate(encoding);

    memset(s, 0, sizeof(*s));
    s->parser = parser;
    XML_SetUserData(parser, s);
    XML_SetElementHandler(parser, on_start, on_end);
    XML_SetCharacterDataHandler(parser, on_text);
    return parser;
}

/** Reads a document in pieces of @p step bytes, and compares what was in it. */
static void check_document(const char *what, const char *encoding, int namespaces, const char *document, size_t length,
                           size_t step, const char *expected)
{
    seen            s;
    XML_Parser      parser = new_parser(&s, encoding, namespaces);
    enum XML_Status status = XML_STATUS_OK;

    for(size_t at = 0; status == XML_STATUS_OK && at < length; at += step)
    {
        size_t size = length - at < step ? length - at : step;

        status = XML_Parse(parser, document + at, (int)size, at + size == length);
    }

    check(status == XML_STATUS_OK && !strcmp(s.text, expected), what);

    if(status != XML_STATUS_OK) printf("exptest: %s\n", XML_ErrorString(XML_GetErrorCode(parser)));

    XML_ParserFree(parser);
}

/** Code page 437's upper half, as far as the test needs it: n with tilde, and none for the others. */
static int XMLCALL on_encoding(void *data, const XML_Char *name, XML_Encoding *info)
{
    (void)data;

    if(strcmp(name, "IBM437")) return XML_STATUS_ERROR;

    for(int i = 0; i < 256; i++) info->map[i] = i < 128 ? i : -1;

    info->map[0xA4] = 0xF1;
    info->data      = NULL;
    info->convert   = NULL;
    info->release   = NULL;
    return XML_STATUS_OK;
}

static void check_reading(void)
{
    static const char document[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"
                                   "<!DOCTYPE disk [<!ENTITY os \"DOS64\"><!ATTLIST file kind CDATA \"text\">]>\r\n"
                                   "<disk label='&os;'><!-- none --><file>A&#241;o &lt;\xE2\x82\xAC&gt;\r\n</file>"
                                   "<![CDATA[<raw>&]]></disk>";
    static const char result[]   = "<disk label=DOS64><file kind=text>A\xC3\xB1o <\xE2\x82\xAC>\n</><raw>&</>";

    check_document("a document", NULL, 0, document, sizeof(document) - 1, sizeof(document), result);
    check_document("a document, a byte at a time", NULL, 0, document, sizeof(document) - 1, 1, result);

    static const char names[] = "<a xmlns='urn:x' xmlns:y='urn:y'><y:b y:c='1' d='2'/></a>";

    check_document("namespaces", NULL, 1, names, sizeof(names) - 1, 7, "<urn:x|a><urn:y|b urn:y|c=1 d=2></></>");

    static const char latin[] = "<?xml version='1.0' encoding='ISO-8859-1'?><a>\xF1</a>";

    check_document("ISO 8859-1", NULL, 0, latin, sizeof(latin) - 1, sizeof(latin), "<a>\xC3\xB1</>");

    // UTF-16 with its mark, both ways round: an emoji takes two units.
    static const unsigned short wide[] = {0xFEFF, '<', 'a', '>', 0xD83D, 0xDCBE, '<', '/', 'a', '>'};
    char                        swapped[sizeof(wide)];

    for(size_t i = 0; i < sizeof(wide); i++) swapped[i] = ((const char *)wide)[i ^ 1];

    check_document("UTF-16", NULL, 0, (const char *)wide, sizeof(wide), 3, "<a>\xF0\x9F\x92\xBE</>");
    check_document("UTF-16, the other way", NULL, 0, swapped, sizeof(swapped), 3, "<a>\xF0\x9F\x92\xBE</>");

    // An encoding that the program knows and Expat does not.
    static const char dos[] = "<?xml version='1.0' encoding='IBM437'?><a>a\xA4o</a>";
    seen              s;
    XML_Parser        parser = new_parser(&s, NULL, 0);

    XML_SetUnknownEncodingHandler(parser, on_encoding, NULL);
    check(XML_Parse(parser, dos, sizeof(dos) - 1, 1) == XML_STATUS_OK && !strcmp(s.text, "<a>a\xC3\xB1o</>"),
          "code page 437");
    XML_ParserFree(parser);

    // Stopped by a handler, and gone on with.
    parser         = new_parser(&s, NULL, 0);
    s.stop_at_text = 1;
    check(XML_Parse(parser, "<a>1<b/>2</a>", 13, 1) == XML_STATUS_SUSPENDED && !strcmp(s.text, "<a>1") &&
              XML_ResumeParser(parser) == XML_STATUS_OK && !strcmp(s.text, "<a>1<b></>2</>"),
          "going on after a stop");
    XML_ParserFree(parser);
}

/** Large, from a file, through the parser's own buffer. */
static void check_file(void)
{
    enum
    {
        lines = 100000
    };

    static const char name[] = "EXPTEST.XML";
    FILE             *file   = fopen(name, "wb");
    seen              s;
    XML_Parser        parser = new_parser(&s, NULL, 0);
    int               ok     = file != NULL;

    if(file)
    {
        fputs("<list>\n", file);

        for(int i = 0; i < lines; i++) fprintf(file, "<item number=\"%d\">%d</item>\n", i, i * 2);

        fputs("</list>", file);
        ok = !fclose(file);
    }

    int64_t handle = dos64_open(name, DOS64_OPEN_READ, 0), got = 1, size = 0;

    XML_SetElementHandler(parser, NULL, NULL);
    XML_SetCharacterDataHandler(parser, NULL);

    while(ok && got > 0)
    {
        void *buffer = XML_GetBuffer(parser, 65536);

        got = buffer ? dos64_read(handle, buffer, 65536) : -1;
        ok  = got >= 0 && XML_ParseBuffer(parser, (int)got, got == 0) == XML_STATUS_OK;
        size += got;
    }

    check(ok && XML_GetCurrentLineNumber64(parser) == lines + 2 && XML_GetCurrentByteIndex64(parser) == size,
          "a large file");

    if(handle >= 0) dos64_close(handle);

    XML_ParserFree(parser);
    dos64_delete(name);
}

static void check_refused(const char *what, const char *document, enum XML_Error error, uint64_t line, uint64_t column)
{
    seen       s;
    XML_Parser parser = new_parser(&s, NULL, 1);

    check(XML_Parse(parser, document, (int)strlen(document), 1) == XML_STATUS_ERROR &&
              XML_GetErrorCode(parser) == error && XML_GetCurrentLineNumber64(parser) == line &&
              XML_GetCurrentColumnNumber64(parser) == column,
          what);
    XML_ParserFree(parser);
}

static void check_errors(void)
{
    check_refused("an end that is another's", "<a>\r\n  <b></a>", XML_ERROR_TAG_MISMATCH, 2, 7);
    check_refused("an entity that is not there", "<a>&none;</a>", XML_ERROR_UNDEFINED_ENTITY, 1, 3);
    check_refused("wrong UTF-8", "<a>\xC3(</a>", XML_ERROR_INVALID_TOKEN, 1, 3);
    check_refused("half a document", "<a>", XML_ERROR_NO_ELEMENTS, 1, 3);
    check_refused("a prefix that is not there", "<x:a/>", XML_ERROR_UNBOUND_PREFIX, 1, 0);

    // A small document that says ten times ten times... the same, a thousand million times.
    char   bomb[2048];
    size_t length = (size_t)snprintf(bomb, sizeof(bomb), "<!DOCTYPE a [<!ENTITY e0 \"0123456789\">");

    for(int i = 1; i < 10; i++)
    {
        length += (size_t)snprintf(bomb + length, sizeof(bomb) - length, "<!ENTITY e%d \"", i);

        for(int j = 0; j < 10; j++) length += (size_t)snprintf(bomb + length, sizeof(bomb) - length, "&e%d;", i - 1);

        length += (size_t)snprintf(bomb + length, sizeof(bomb) - length, "\">");
    }

    length += (size_t)snprintf(bomb + length, sizeof(bomb) - length, "]><a>&e9;</a>");

    XML_Parser parser = XML_ParserCreate(NULL);

    check(XML_Parse(parser, bomb, (int)length, 1) == XML_STATUS_ERROR &&
              XML_GetErrorCode(parser) == XML_ERROR_AMPLIFICATION_LIMIT_BREACH,
          "a document that grows without end");
    XML_ParserFree(parser);
}

int main(void)
{
    XML_Expat_Version version = XML_ExpatVersionInfo();

    check(version.major == XML_MAJOR_VERSION && version.minor == XML_MINOR_VERSION &&
              version.micro == XML_MICRO_VERSION,
          "the version");
    check_reading();
    check_file();
    check_errors();

    if(!failures) puts("exptest: ok");

    return failures;
}
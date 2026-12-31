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
 * @file xml2test.c
 * @brief Runtime test of the SDK's libxml2: a document in files, with its DTD, an entity and an XInclude in others,
 * named with drives, backslashes and file URLs, read, validated, asked with XPath, changed, and written in several
 * encodings; schemas, HTML, the reader and the writer, a catalog, code page 437, errors at their lines and in the
 * thread that met them, and what is made to do harm refused.
 *
 * Prints "xml2test: ok" when everything matches, else what failed; the exit code is the number of failures.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <threads.h>

#include <dos64.h>

#include <libxml/catalog.h>
#include <libxml/HTMLparser.h>
#include <libxml/HTMLtree.h>
#include <libxml/parser.h>
#include <libxml/relaxng.h>
#include <libxml/tree.h>
#include <libxml/xinclude.h>
#include <libxml/xmlreader.h>
#include <libxml/xmlsave.h>
#include <libxml/xmlschemas.h>
#include <libxml/xmlwriter.h>
#include <libxml/xpath.h>
#include <libxml/xpathInternals.h>

static int failures;

static void check(int ok, const char *what)
{
    if(ok) return;

    const xmlError *error = xmlGetLastError();

    printf("xml2test: failed: %s%s%s\n", what, error && error->message ? ": " : "",
           error && error->message ? error->message : "");
    failures++;
}

static void quiet(void *data, const xmlError *error)
{
    (void)data;
    (void)error;
}

static int write_file(const char *name, const char *text)
{
    FILE *file = fopen(name, "wb");

    if(!file) return 0;

    size_t length = strlen(text);
    int    ok     = fwrite(text, 1, length, file) == length;

    return !fclose(file) && ok;
}

/** What an XPath expression gives as a string, compared. */
static int xpath_is(xmlDoc *document, const char *expression, const char *expected)
{
    xmlXPathContext *context = xmlXPathNewContext(document);

    xmlXPathRegisterNs(context, BAD_CAST "d", BAD_CAST "urn:disk");

    xmlXPathObject *object = xmlXPathEvalExpression(BAD_CAST expression, context);
    xmlChar        *text   = object ? xmlXPathCastToString(object) : NULL;
    int             ok     = text && !strcmp((char *)text, expected);

    if(!ok) printf("xml2test: %s is \"%s\", not \"%s\"\n", expression, text ? (char *)text : "", expected);

    xmlFree(text);
    xmlXPathFreeObject(object);
    xmlXPathFreeContext(context);
    return ok;
}

static void check_files(void)
{
    char here[300], path[400], url[400];

    // XML2TEST.DIR\DISK.XML has its DTD in a directory below, with an entity of another file beside the DTD.
    dos64_mkdir("XML2TEST.DIR");
    dos64_mkdir("XML2TEST.DIR\\DTD");
    check(write_file("XML2TEST.DIR\\DISK.XML", "<?xml version='1.0'?>\r\n<!DOCTYPE disk SYSTEM \"DTD/DISK.DTD\">\r\n"
                                               "<disk xmlns='urn:disk' xmlns:xi='http://www.w3.org/2001/XInclude'>\r\n"
                                               "<file size='10'>&label;</file>\r\n"
                                               "<file size='32'>A\xC3\xB1o \xE2\x82\xAC</file>\r\n"
                                               "</disk>") &&
              write_file("XML2TEST.DIR\\DTD\\DISK.DTD",
                         "<!ELEMENT disk (file)*>\r\n<!ATTLIST disk xmlns CDATA #IMPLIED "
                         "xmlns:xi CDATA #IMPLIED>\r\n<!ELEMENT file (#PCDATA)>\r\n"
                         "<!ATTLIST file size CDATA #REQUIRED kind CDATA \"text\">\r\n"
                         "<!ENTITY label SYSTEM \"LABEL.ENT\">") &&
              write_file("XML2TEST.DIR\\DTD\\LABEL.ENT", "DOS64") &&
              write_file("XML2TEST.DIR\\ALL.XML", "<all xmlns:xi='http://www.w3.org/2001/XInclude'>"
                                                  "<xi:include href='DTD/PART.XML'/>"
                                                  "<xi:include href='DTD/LABEL.ENT' parse='text'/></all>") &&
              write_file("XML2TEST.DIR\\DTD\\PART.XML", "<part/>"),
          "the files");

    dos64_getcwd(0, here, sizeof(here));

    if(here[strlen(here) - 1] == '\\') here[strlen(here) - 1] = 0;

    // The same document by its relative name, with either slash, by its full one, and by its URL.
    snprintf(path, sizeof(path), "%s\\XML2TEST.DIR\\DISK.XML", here);
    snprintf(url, sizeof(url), "file:///%s/XML2TEST.DIR/DISK.XML", here);

    for(char *at = url; *at; at++)
        if(*at == '\\') *at = '/';

    const char *const names[] = {"XML2TEST.DIR\\DISK.XML", "XML2TEST.DIR/DISK.XML", path, url, url + 7 + 1 + 2};
    const int         options = XML_PARSE_DTDLOAD | XML_PARSE_DTDATTR | XML_PARSE_NOENT | XML_PARSE_DTDVALID;

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
    {
        xmlDoc *document = xmlReadFile(names[i], NULL, options);

        check(document && xpath_is(document, "string(//d:file[1])", "DOS64") &&
                  xpath_is(document, "string(//d:file[2]/@kind)", "text") && xpath_is(document, "sum(//@size)", "42"),
              names[i]);
        xmlFreeDoc(document);
    }

    xmlDoc *document = xmlReadFile("XML2TEST.DIR\\ALL.XML", NULL, 0);

    check(document && xmlXIncludeProcess(document) == 2 && xpath_is(document, "count(/all/part)", "1") &&
              xpath_is(document, "string(/all)", "DOS64"),
          "XInclude");
    xmlFreeDoc(document);

    // Changed, and written as each encoding, which reads back the same.
    static const char *const encodings[] = {"UTF-8", "UTF-16", "ISO-8859-15", "windows-1252", "US-ASCII"};

    for(size_t i = 0; i < sizeof(encodings) / sizeof(encodings[0]); i++)
    {
        document = xmlReadFile("XML2TEST.DIR/DISK.XML", NULL, XML_PARSE_NOBLANKS | XML_PARSE_NOWARNING);

        xmlNode *root = document ? xmlDocGetRootElement(document) : NULL;
        xmlNode *file = root ? xmlNewTextChild(root, NULL, BAD_CAST "file", BAD_CAST "<&>") : NULL;

        check(file && xmlNewProp(file, BAD_CAST "size", BAD_CAST "1") &&
                  xmlSaveFormatFileEnc("XML2TEST.DIR\\NEW.XML", document, encodings[i], 1) > 0,
              "a document written");
        xmlFreeDoc(document);
        document = xmlReadFile("XML2TEST.DIR\\NEW.XML", NULL, XML_PARSE_NOWARNING);
        check(document && !strcmp((const char *)document->encoding, encodings[i]) &&
                  xpath_is(document, "string(//d:file[2])", "A\xC3\xB1o \xE2\x82\xAC") &&
                  xpath_is(document, "string(//d:file[3])", "<&>"),
              encodings[i]);
        xmlFreeDoc(document);
    }

    // From a handle, which stays open.
    int64_t handle = dos64_open("XML2TEST.DIR\\NEW.XML", DOS64_OPEN_READ, 0);

    document = xmlReadFd((int)handle, NULL, NULL, XML_PARSE_NOWARNING);
    check(document && xpath_is(document, "count(//d:file)", "3") && dos64_close(handle) >= 0, "a handle");
    xmlFreeDoc(document);

    check(!xmlReadFile("XML2TEST.DIR\\NONE.XML", NULL, XML_PARSE_NOERROR) && xmlGetLastError()->code == XML_IO_ENOENT,
          "a file that is not there");
    check(!xmlReadFile("http://localhost/DISK.XML", NULL, XML_PARSE_NOERROR), "a file of the network's");

    // The library's own callers and old programs use it, deprecated as it is.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    check(xmlCheckFilename("XML2TEST.DIR") == 2 && xmlCheckFilename("XML2TEST.DIR\\NEW.XML") == 1 &&
              xmlCheckFilename("XML2TEST.DIR\\NONE.XML") == 0,
          "what a name is");
#pragma clang diagnostic pop
}

static void check_catalog(void)
{
    check(write_file("XML2TEST.DIR\\CATALOG.XML",
                     "<catalog xmlns='urn:oasis:names:tc:entity:xmlns:xml:catalog'>"
                     "<system systemId='http://dos64.example/label.ent' uri='DTD/LABEL.ENT'/></catalog>") &&
              !xmlLoadCatalog("XML2TEST.DIR\\CATALOG.XML"),
          "a catalog");

    static const char text[]   = "<!DOCTYPE a [<!ENTITY l SYSTEM 'http://dos64.example/label.ent'>]><a>&l;</a>";
    xmlDoc           *document = xmlReadMemory(text, sizeof(text) - 1, NULL, NULL, XML_PARSE_NOENT);

    check(document && xpath_is(document, "string(/a)", "DOS64"), "a name from the catalog");
    xmlFreeDoc(document);
    xmlCatalogCleanup();
}

static void check_schemas(void)
{
    static const char schema[] = "<xs:schema xmlns:xs='http://www.w3.org/2001/XMLSchema'><xs:element name='size'>"
                                 "<xs:simpleType><xs:restriction base='xs:int'><xs:maxInclusive value='640'/>"
                                 "</xs:restriction></xs:simpleType></xs:element></xs:schema>";
    static const char relax[]  = "<element name='size' xmlns='http://relaxng.org/ns/structure/1.0'><choice>"
                                 "<value>360</value><value>640</value></choice></element>";

    xmlSchemaParserCtxt  *schema_parser = xmlSchemaNewMemParserCtxt(schema, sizeof(schema) - 1);
    xmlSchema            *rules         = xmlSchemaParse(schema_parser);
    xmlSchemaValidCtxt   *valid         = xmlSchemaNewValidCtxt(rules);
    xmlRelaxNGParserCtxt *relax_parser  = xmlRelaxNGNewMemParserCtxt(relax, sizeof(relax) - 1);
    xmlRelaxNG           *relax_rules   = xmlRelaxNGParse(relax_parser);
    xmlRelaxNGValidCtxt  *relax_valid   = xmlRelaxNGNewValidCtxt(relax_rules);
    xmlDoc               *good          = xmlReadDoc(BAD_CAST "<size>640</size>", NULL, NULL, 0);
    xmlDoc               *bad           = xmlReadDoc(BAD_CAST "<size>641</size>", NULL, NULL, 0);

    xmlSchemaSetValidStructuredErrors(valid, quiet, NULL);
    xmlRelaxNGSetValidStructuredErrors(relax_valid, quiet, NULL);
    check(!xmlSchemaValidateDoc(valid, good) && xmlSchemaValidateDoc(valid, bad) > 0, "an XML Schema");
    check(!xmlRelaxNGValidateDoc(relax_valid, good) && xmlRelaxNGValidateDoc(relax_valid, bad) > 0, "RELAX NG");
    xmlFreeDoc(good);
    xmlFreeDoc(bad);
    xmlSchemaFreeValidCtxt(valid);
    xmlSchemaFree(rules);
    xmlSchemaFreeParserCtxt(schema_parser);
    xmlRelaxNGFreeValidCtxt(relax_valid);
    xmlRelaxNGFree(relax_rules);
    xmlRelaxNGFreeParserCtxt(relax_parser);
}

static void check_html(void)
{
    static const char page[] = "<title>DOS64</title><p>One<br>two &eacute;<p class=x>three";
    xmlDoc  *document = htmlReadMemory(page, sizeof(page) - 1, NULL, NULL, HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING);
    xmlChar *text     = NULL;
    int      size     = 0;

    check(document && xpath_is(document, "count(/html/body/p)", "2") &&
              xpath_is(document, "string(//p[@class='x'])", "three"),
          "HTML");
    htmlDocDumpMemory(document, &text, &size);
    check(text && strstr((char *)text, "two &eacute;</p>"), "HTML written");
    xmlFree(text);
    xmlFreeDoc(document);
}

/** A large document, written and read piece by piece, never whole in memory. */
static void check_stream(void)
{
    enum
    {
        items = 50000
    };

    xmlTextWriter *writer = xmlNewTextWriterFilename("XML2TEST.DIR\\LIST.XML", 0);
    int            ok     = writer && xmlTextWriterStartDocument(writer, NULL, "UTF-8", NULL) >= 0 &&
                            xmlTextWriterStartElement(writer, BAD_CAST "list") >= 0;

    for(int i = 0; ok && i < items; i++) ok = xmlTextWriterWriteFormatElement(writer, BAD_CAST "item", "%d", i) >= 0;

    ok = ok && xmlTextWriterEndDocument(writer) >= 0;
    xmlFreeTextWriter(writer);
    check(ok, "the writer");

    xmlTextReader *reader = xmlReaderForFile("XML2TEST.DIR\\LIST.XML", NULL, 0);
    int            count  = 0, state;
    long long      sum    = 0;

    while((state = reader ? xmlTextReaderRead(reader) : -1) == 1)
        if(xmlTextReaderNodeType(reader) == XML_READER_TYPE_TEXT)
        {
            sum += atoi((const char *)xmlTextReaderConstValue(reader));
            count++;
        }

    check(state == 0 && count == items && sum == (long long)items * (items - 1) / 2, "the reader");
    xmlFreeTextReader(reader);
}

/** Code page 437, as far as the test needs it: n with tilde, and none of the others past ASCII. */
static xmlCharEncError from_437(void *data, unsigned char *out, int *out_size, const unsigned char *in, int *in_size,
                                int flush)
{
    int             read = 0, written = 0;
    xmlCharEncError result = XML_ENC_ERR_SUCCESS;

    (void)data;
    (void)flush;

    for(; read < *in_size; read++)
    {
        if(in[read] >= 0x80 && in[read] != 0xA4) result = XML_ENC_ERR_INPUT;

        if(*out_size - written < 2) result = XML_ENC_ERR_SPACE;

        if(result != XML_ENC_ERR_SUCCESS) break;

        if(in[read] == 0xA4)
        {
            out[written++] = 0xC3;
            out[written++] = 0xB1;
        }
        else
            out[written++] = in[read];
    }

    *in_size  = read;
    *out_size = written;
    return result;
}

static xmlParserErrors find_encoding(void *data, const char *name, xmlCharEncFlags flags, xmlCharEncodingHandler **out)
{
    (void)data;

    if(strcmp(name, "IBM437") || (flags & XML_ENC_OUTPUT)) return XML_ERR_UNSUPPORTED_ENCODING;

    return xmlCharEncNewCustomHandler(name, from_437, NULL, NULL, NULL, NULL, out);
}

static void check_code_page(void)
{
    static const char text[]   = "<?xml version='1.0' encoding='IBM437'?><a>a\xA4o</a>";
    xmlParserCtxt    *parser   = xmlNewParserCtxt();
    xmlDoc           *document = NULL;

    check(!xmlCtxtReadMemory(parser, text, sizeof(text) - 1, NULL, NULL, XML_PARSE_NOERROR),
          "an encoding that is not known");
    xmlCtxtSetCharEncConvImpl(parser, find_encoding, NULL);
    document = xmlCtxtReadMemory(parser, text, sizeof(text) - 1, NULL, NULL, 0);
    check(document && xpath_is(document, "string(/a)", "a\xC3\xB1o"), "code page 437");
    xmlFreeDoc(document);
    xmlFreeParserCtxt(parser);
}

/** Each thread has its own last error. */
static int read_wrong(void *data)
{
    const char *text = data;
    int         line = 0;

    for(const char *at = text; *at; at++) line += *at == '\n';

    for(int i = 0; i < 20; i++)
    {
        xmlDoc *document = xmlReadDoc(BAD_CAST text, NULL, NULL, XML_PARSE_NOERROR);

        thrd_yield();

        const xmlError *error = xmlGetLastError();

        if(document || !error || error->code != XML_ERR_TAG_NAME_MISMATCH || error->line != line + 1) return 1;
    }

    return 0;
}

static void check_errors(void)
{
    static char texts[3][20] = {"<a></b>", "<a>\n</b>", "<a>\n\n</b>"};
    thrd_t      threads[3];
    int         wrong = 0;

    for(int i = 0; i < 3; i++) wrong += thrd_create(&threads[i], read_wrong, texts[i]) != thrd_success;

    for(int i = 0; i < 3 && !wrong; i++)
    {
        int result = 1;

        thrd_join(threads[i], &result);
        wrong += result;
    }

    check(!wrong, "errors of three threads");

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
    check(!xmlReadMemory(bomb, (int)length, NULL, NULL, XML_PARSE_NOENT | XML_PARSE_NOERROR) &&
              xmlGetLastError()->code == XML_ERR_RESOURCE_LIMIT,
          "a document that grows without end");

    // Deeper than the stack would hold.
    enum
    {
        depth = 100000
    };

    char            *deep    = malloc(depth + 2);
    xmlDoc          *empty   = xmlReadDoc(BAD_CAST "<a/>", NULL, NULL, 0);
    xmlXPathContext *context = xmlXPathNewContext(empty);

    memset(deep, '(', depth);
    deep[depth]     = '1';
    deep[depth + 1] = 0;
    xmlXPathSetErrorHandler(context, quiet, NULL);
    check(!xmlXPathEvalExpression(BAD_CAST deep, context) &&
              context->lastError.code == XML_XPATH_EXPRESSION_OK + XPATH_RECURSION_LIMIT_EXCEEDED,
          "an expression too deep");
    xmlXPathFreeContext(context);
    xmlFreeDoc(empty);
    free(deep);
}

int main(void)
{
    LIBXML_TEST_VERSION

    check_files();
    check_catalog();
    check_schemas();
    check_html();
    check_stream();
    check_code_page();
    check_errors();

    dos64_delete("XML2TEST.DIR\\DTD\\*.*");
    dos64_delete("XML2TEST.DIR\\*.*");
    dos64_rmdir("XML2TEST.DIR\\DTD");
    dos64_rmdir("XML2TEST.DIR");
    xmlCleanupParser();

    if(!failures) puts("xml2test: ok");

    return failures;
}
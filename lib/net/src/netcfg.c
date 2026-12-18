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
 * @file netcfg.c
 * @brief NET.CFG, the network's configuration, as Novell's and Microsoft's DOS clients kept it.
 */

#include <base/string.h>
#include <net/addr.h>
#include <net/netcfg.h>

typedef enum
{
    SECTION_NONE,  ///< Before the first section.
    SECTION_SKIP,  ///< One that is not known: its options are left out.
    SECTION_LINK,
    SECTION_TCPIP,
} section;

typedef struct
{
    netcfg      *config;
    netcfg_error error;
    void        *context;
    unsigned     line;
    unsigned     errors;
    section      current;
} parser;

/** A piece of a line. */
typedef struct
{
    const char *text;
    size_t      length;
} word;

static void report(parser *p, const char *message)
{
    p->errors++;

    if(p->error) p->error(p->context, p->line, message);
}

static bool blank(char c) { return c == ' ' || c == '\t'; }

/** The next word of @p rest, which moves past it; a word ends at a blank, or at '=' when @p at_equals. */
static word next_word(word *rest, bool at_equals)
{
    while(rest->length && (blank(*rest->text) || *rest->text == '='))
    {
        rest->text++;
        rest->length--;
    }

    word w = {rest->text, 0};

    while(w.length < rest->length && !blank(w.text[w.length]) && !(at_equals && w.text[w.length] == '=')) w.length++;

    rest->text += w.length;
    rest->length -= w.length;
    return w;
}

/** What is left of @p rest, without the blanks or '=' around it. */
static word remainder(word rest)
{
    while(rest.length && (blank(*rest.text) || *rest.text == '='))
    {
        rest.text++;
        rest.length--;
    }

    while(rest.length && blank(rest.text[rest.length - 1])) rest.length--;

    return rest;
}

static bool is(word w, const char *keyword)
{ return w.length == base_strlen(keyword) && !base_strncasecmp(w.text, keyword, w.length); }

/** Copies @p w into @p field, in upper case when @p upper; false when it does not fit. */
static bool copy_word(word w, char *field, size_t size, bool upper)
{
    if(w.length == 0 || w.length >= size) return false;

    for(size_t i = 0; i < w.length; i++) field[i] = (char)(upper ? base_toupper(w.text[i]) : w.text[i]);

    field[w.length] = '\0';
    return true;
}

static bool number(word w, uint32_t *value)
{
    uint32_t result = 0;

    if(w.length == 0 || w.length > 9) return false;

    for(size_t i = 0; i < w.length; i++)
    {
        if(w.text[i] < '0' || w.text[i] > '9') return false;

        result = result * 10 + (uint32_t)(w.text[i] - '0');
    }

    *value = result;
    return true;
}

static void begin_section(parser *p, word rest)
{
    netcfg *config = p->config;
    word    first  = next_word(&rest, false);
    word    second = next_word(&rest, false);

    if(is(first, "LINK") && is(second, "DRIVER"))
    {
        word name = remainder(rest);

        if(config->link_count == NETCFG_MAX_LINKS)
            report(p, "Too many link drivers");
        else if(!copy_word(name, config->links[config->link_count].driver, NETCFG_NAME, true))
            report(p, "Link driver name missing or too long");
        else
        {
            config->link_count++;
            p->current = SECTION_LINK;
            return;
        }
    }
    else if(is(first, "PROTOCOL") && is(second, "TCPIP") && remainder(rest).length == 0)
    {
        config->has_tcpip = true;
        p->current        = SECTION_TCPIP;
        return;
    }
    else
        report(p, "Unknown section");

    p->current = SECTION_SKIP;
}

static void link_option(parser *p, word rest)
{
    netcfg_link *link = &p->config->links[p->config->link_count - 1];
    word         key  = next_word(&rest, true);
    uint32_t     value;

    if(is(key, "FRAME"))
    {
        if(!is(remainder(rest), "ETHERNET_II")) report(p, "Only Ethernet_II frames are supported");
    }
    else if(is(key, "NODE"))
    {
        word second = next_word(&rest, true);
        word mac    = remainder(rest);

        // A group address cannot be a card's own.
        if(!is(second, "ADDRESS"))
            report(p, "Unknown option");
        else if(!net_parse_mac(mac.text, mac.length, link->node_address) || (link->node_address[0] & 1))
        {
            link->node_address_set = false;
            report(p, "Invalid node address");
        }
        else
            link->node_address_set = true;
    }
    else if(is(key, "MTU"))
    {
        if(!number(remainder(rest), &value) || value < 576 || value > 9000)
            report(p, "MTU must be from 576 to 9000");
        else
            link->mtu = (uint16_t)value;
    }
    else
        report(p, "Unknown option");
}

/** An IPv4 address option's value into @p address; @p what names it in the error. */
static void address_option(parser *p, word value, uint32_t *address, const char *what)
{
    uint32_t result;

    if(!net_parse_ipv4(value.text, value.length, &result))
        report(p, what);
    else
        *address = result;
}

static void tcpip_option(parser *p, word rest)
{
    netcfg_tcpip *tcpip = &p->config->tcpip;
    word          key   = next_word(&rest, true);
    word          value = remainder(rest);
    uint32_t      address;

    if(is(key, "IP_ADDRESS"))
    {
        if(is(value, "DHCP"))
            tcpip->dhcp = true;
        else if(!net_parse_ipv4(value.text, value.length, &address) || address == 0 || address == 0xFFFFFFFF)
            report(p, "Invalid IP address");
        else
        {
            tcpip->dhcp    = false;
            tcpip->address = address;
        }
    }
    else if(is(key, "IP_NETMASK"))
    {
        if(!net_parse_ipv4(value.text, value.length, &address) || !net_netmask_valid(address) || address == 0)
            report(p, "Invalid netmask");
        else
            tcpip->netmask = address;
    }
    else if(is(key, "IP_ROUTER") || is(key, "IP_GATEWAY"))
        address_option(p, value, &tcpip->router, "Invalid router address");
    else if(is(key, "DNS_SERVER"))
    {
        if(tcpip->dns_count == NETCFG_MAX_DNS)
            report(p, "Too many DNS servers");
        else if(net_parse_ipv4(value.text, value.length, &address))
            tcpip->dns[tcpip->dns_count++] = address;
        else
            report(p, "Invalid DNS server address");
    }
    else if(is(key, "DOMAIN_NAME"))
    {
        if(!copy_word(value, tcpip->domain, NETCFG_TEXT, false)) report(p, "Domain name missing or too long");
    }
    else if(is(key, "HOST_NAME"))
    {
        if(!copy_word(value, tcpip->host_name, NETCFG_TEXT, false)) report(p, "Host name missing or too long");
    }
    else if(is(key, "BIND"))
    {
        if(!copy_word(value, tcpip->bind, NETCFG_NAME, true)) report(p, "Link driver name missing or too long");
    }
    else
        report(p, "Unknown option");
}

void netcfg_default(netcfg *config)
{
    base_memset(config, 0, sizeof(*config));
    config->has_tcpip  = true;
    config->tcpip.dhcp = true;
}

unsigned netcfg_parse(const char *text, size_t length, netcfg *config, netcfg_error error, void *context)
{
    parser p  = {config, error, context, 0, 0, SECTION_NONE};
    size_t at = 0;

    netcfg_default(config);

    while(at < length)
    {
        size_t end = at;

        while(end < length && text[end] != '\n') end++;

        word line = {text + at, end - at};

        p.line++;
        at = end + 1;

        // Comments, the carriage return and trailing blanks go.
        for(size_t i = 0; i < line.length; i++)
            if(line.text[i] == ';' || line.text[i] == '#')
            {
                line.length = i;
                break;
            }

        while(line.length && (blank(line.text[line.length - 1]) || line.text[line.length - 1] == '\r')) line.length--;

        if(line.length == 0) continue;

        if(!blank(line.text[0]))
        {
            begin_section(&p, line);
            continue;
        }

        switch(p.current)
        {
            case SECTION_NONE:
                report(&p, "Option outside a section");
                break;
            case SECTION_SKIP:
                break;
            case SECTION_LINK:
                link_option(&p, line);
                break;
            case SECTION_TCPIP:
                tcpip_option(&p, line);
                break;
        }
    }

    return p.errors;
}

const netcfg_link *netcfg_find_link(const netcfg *config, const char *driver)
{
    const netcfg_link *automatic = NULL;

    for(unsigned i = 0; i < config->link_count; i++)
    {
        if(!base_strcasecmp(config->links[i].driver, driver)) return &config->links[i];

        if(!automatic && !base_strcmp(config->links[i].driver, "AUTO")) automatic = &config->links[i];
    }

    return automatic;
}
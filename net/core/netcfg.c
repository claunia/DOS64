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
#include <wificfg/wificfg.h>

typedef enum
{
    SECTION_NONE,  ///< Before the first section.
    SECTION_SKIP,  ///< One that is not known: its options are left out.
    SECTION_LINK,
    SECTION_TCPIP,
    SECTION_WIFI,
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

    if(wificfg_is_section(first.text, first.length) && second.length == 0)
    {
        if(config->wifi_section_count == NETCFG_MAX_WIFI_SECTIONS)
            report(p, "Too many Wi-Fi sections");
        else
        {
            netcfg_wifi_section *wifi = &config->wifi_sections[config->wifi_section_count++];

            base_memset(wifi, 0, sizeof(*wifi));
            wifi->bind_number = 1;
            p->current        = SECTION_WIFI;
            return;
        }
    }
    else if(is(first, "LINK") && is(second, "DRIVER"))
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
        // The first section replaces the default, DHCP on every card.
        if(config->every_card)
        {
            config->every_card  = false;
            config->tcpip_count = 0;
        }

        if(config->tcpip_count == NETCFG_MAX_TCPIP)
            report(p, "Too many TCP/IP sections");
        else
        {
            netcfg_tcpip *tcpip = &config->tcpip[config->tcpip_count++];

            base_memset(tcpip, 0, sizeof(*tcpip));
            tcpip->dhcp        = true;
            tcpip->bind_number = 1;
            p->current         = SECTION_TCPIP;
            return;
        }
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
    netcfg_tcpip *tcpip = &p->config->tcpip[p->config->tcpip_count - 1];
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
        // BIND driver [#n], as Novell's NET.CFG tells two cards of a driver apart.
        word     driver = next_word(&rest, false);
        word     which  = remainder(rest);
        uint32_t n      = 1;

        if(which.length &&
           (which.text[0] != '#' || !number((word){which.text + 1, which.length - 1}, &n) || n < 1 || n > 255))
            report(p, "BIND's card number must be #1 to #255");
        else if(!copy_word(driver, tcpip->bind, NETCFG_NAME, true))
            report(p, "Link driver name missing or too long");
        else
            tcpip->bind_number = (uint8_t)n;
    }
    else
        report(p, "Unknown option");
}

/** A Wi-Fi section's option: a network to join, or the adapter it is for. */
static void wifi_option(parser *p, word rest)
{
    netcfg              *config  = p->config;
    uint8_t              current = (uint8_t)(config->wifi_section_count - 1);
    netcfg_wifi_section *section = &config->wifi_sections[current];
    const char          *wrong;

    if(wificfg_keyword(rest.text, rest.length, "NETWORK"))
    {
        wificfg_network network;

        if((wrong = wificfg_parse_network(rest.text, rest.length, &network)) != NULL)
            report(p, wrong);
        else if(config->wifi_count == NETCFG_MAX_WIFI)
            report(p, "Too many Wi-Fi networks");
        else
        {
            config->wifi[config->wifi_count].network   = network;
            config->wifi[config->wifi_count++].section = current;
        }

        base_memset(&network, 0, sizeof(network));
    }
    else if(wificfg_keyword(rest.text, rest.length, "BIND"))
    {
        if((wrong = wificfg_parse_bind(rest.text, rest.length, section->bind, &section->bind_number)) != NULL)
        {
            report(p, wrong);
            section->bind[0]     = '\0';
            section->bind_number = 1;
        }
    }
    else
        report(p, "Unknown option");
}

void netcfg_default(netcfg *config)
{
    base_memset(config, 0, sizeof(*config));
    config->every_card           = true;
    config->tcpip_count          = 1;
    config->tcpip[0].dhcp        = true;
    config->tcpip[0].bind_number = 1;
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

        // Comments, the carriage return and trailing blanks go. '#' starts a comment only as a line's first character
        // past its blanks: elsewhere it is BIND's card number; ';' within a Wi-Fi network's quotes is no comment.
        line.length = wificfg_content(line.text, line.length);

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
            case SECTION_WIFI:
                wifi_option(&p, line);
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

/** Which of its driver's cards @p card is, from 1. */
static unsigned card_number(const char *const *drivers, unsigned card)
{
    unsigned n = 1;

    for(unsigned i = 0; i < card; i++)
        if(drivers[i] && !base_strcasecmp(drivers[i], drivers[card])) n++;

    return n;
}

/** Whether some section's BIND names @p card. */
static bool named(const netcfg *config, const char *const *drivers, unsigned card)
{
    for(unsigned t = 0; t < config->tcpip_count; t++)
        if(config->tcpip[t].bind[0] && !base_strcasecmp(config->tcpip[t].bind, drivers[card]) &&
           config->tcpip[t].bind_number == card_number(drivers, card))
            return true;

    return false;
}

const netcfg_tcpip *netcfg_find_tcpip(const netcfg *config, const char *const *drivers, unsigned count, unsigned card)
{
    if(card >= count || !drivers[card]) return NULL;

    if(config->every_card) return &config->tcpip[0];

    unsigned number = card_number(drivers, card);

    for(unsigned t = 0; t < config->tcpip_count; t++)
        if(config->tcpip[t].bind[0] && !base_strcasecmp(config->tcpip[t].bind, drivers[card]) &&
           config->tcpip[t].bind_number == number)
            return &config->tcpip[t];

    if(named(config, drivers, card)) return NULL;

    // Sections without BIND take the cards no BIND names, in order: this card is the how-manyth of those.
    unsigned place = 0;

    for(unsigned i = 0; i < card; i++)
        if(drivers[i] && !named(config, drivers, i)) place++;

    for(unsigned t = 0; t < config->tcpip_count; t++)
        if(!config->tcpip[t].bind[0] && place-- == 0) return &config->tcpip[t];

    return NULL;
}

int netcfg_find_wifi(const netcfg *config, const char *driver, unsigned number)
{
    int general = -1;

    for(unsigned w = 0; w < config->wifi_section_count; w++)
    {
        const netcfg_wifi_section *section = &config->wifi_sections[w];

        if(!section->bind[0])
        {
            if(general < 0) general = (int)w;
        }
        else if(!base_strcasecmp(section->bind, driver) && section->bind_number == number)
            return (int)w;
    }

    return general;
}
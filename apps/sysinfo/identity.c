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
 * @file identity.c
 * @brief SYSINFO's disks as they say of themselves, from the ATA/ATAPI command set (ACS), the NVM Express base
 * specification and SCSI's primary commands (SPC).
 *
 * ATA's strings are words of two characters, the first in the high byte. SMART's data is the vendors' own, but for
 * the table of attributes most of them keep: 30 entries of 12 bytes from byte 2, each an ID, flags, the current and
 * worst values and six bytes of raw value, with a threshold for each ID in the thresholds' sector.
 */

#include "identity.h"

#include <stdio.h>
#include <string.h>

static uint16_t word(const uint8_t *d, unsigned w) { return (uint16_t)(d[w * 2] | d[w * 2 + 1] << 8); }

static uint32_t get32(const uint8_t *p)
{ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

/** An ATA string of @p words words from word @p first, its padding taken away. */
static void ata_string(const uint8_t *d, unsigned first, unsigned words, char *out)
{
    unsigned n = 0;

    for(unsigned i = 0; i < words; i++)
    {
        uint16_t w = word(d, first + i);

        out[n++] = (char)(w >> 8);
        out[n++] = (char)w;
    }

    out[n] = '\0';

    while(n && (out[n - 1] == ' ' || !out[n - 1])) out[--n] = '\0';

    char *start = out;

    while(*start == ' ') start++;

    memmove(out, start, strlen(start) + 1);
}

/** A string of bytes, as NVMe's and SCSI's are, its padding taken away. */
static void byte_string(const uint8_t *p, unsigned length, char *out)
{
    memcpy(out, p, length);
    out[length] = '\0';

    for(unsigned i = 0; i < length; i++)
        if((uint8_t)out[i] < ' ' || (uint8_t)out[i] > '~') out[i] = ' ';

    while(length && out[length - 1] == ' ') out[--length] = '\0';

    char *start = out;

    while(*start == ' ') start++;

    memmove(out, start, strlen(start) + 1);
}

void identity_model(int kind, const uint8_t *data, char *out, size_t size)
{
    char text[64];

    text[0] = '\0';

    if(kind == IDENTITY_ATA || kind == IDENTITY_ATAPI)
        ata_string(data, 27, 20, text);
    else if(kind == IDENTITY_NVME)
        byte_string(data + 24, 40, text);
    else if(kind == IDENTITY_SCSI)
    {
        char vendor[9], product[17];

        byte_string(data + 8, 8, vendor);
        byte_string(data + 16, 16, product);
        snprintf(text, sizeof(text), "%s%s%s", vendor, vendor[0] ? " " : "", product);
    }

    snprintf(out, size, "%s", text);
}

static const char *yes_no(bool value) { return value ? "Yes" : "No"; }

static void size_pair(doc *d, const char *name, uint64_t bytes)
{
    // Disks are sold in powers of ten.
    if(bytes >= 1000ULL * 1000 * 1000)
        doc_pair(d, name, "%llu.%llu GB (%llu bytes)", (unsigned long long)(bytes / 1000000000),
                 (unsigned long long)(bytes / 100000000 % 10), (unsigned long long)bytes);
    else
        doc_pair(d, name, "%llu MB (%llu bytes)", (unsigned long long)(bytes / 1000000), (unsigned long long)bytes);
}

// ----- ATA

/** The SMART attributes most drives have, by ID. */
static const char *attribute_name(uint8_t id)
{
    static const struct
    {
        uint8_t     id;
        const char *name;
    } names[] = {
        {  1,       "Raw read error rate"},
        {  2,    "Throughput performance"},
        {  3,              "Spin-up time"},
        {  4,          "Start/stop count"},
        {  5,       "Reallocated sectors"},
        {  7,           "Seek error rate"},
        {  8,     "Seek time performance"},
        {  9,            "Power-on hours"},
        { 10,          "Spin retry count"},
        { 11,       "Calibration retries"},
        { 12,              "Power cycles"},
        { 13,      "Soft read error rate"},
        {170,  "Available reserved space"},
        {171,        "Program fail count"},
        {172,          "Erase fail count"},
        {173,       "Wear leveling count"},
        {174,     "Unexpected power loss"},
        {175, "Program fail count (chip)"},
        {177,          "Wear range delta"},
        {179,      "Used reserved blocks"},
        {180,    "Unused reserved blocks"},
        {181,        "Program fail count"},
        {182,          "Erase fail count"},
        {183,        "Runtime bad blocks"},
        {184,         "End-to-end errors"},
        {187,    "Reported uncorrectable"},
        {188,          "Command timeouts"},
        {189,           "High fly writes"},
        {190,       "Airflow temperature"},
        {191,            "G-sense errors"},
        {192,        "Power-off retracts"},
        {193,               "Load cycles"},
        {194,               "Temperature"},
        {195,             "ECC recovered"},
        {196,       "Reallocation events"},
        {197,           "Pending sectors"},
        {198,     "Offline uncorrectable"},
        {199,           "UDMA CRC errors"},
        {200,          "Write error rate"},
        {202,  "Data address mark errors"},
        {220,                "Disk shift"},
        {222,              "Loaded hours"},
        {223,              "Load retries"},
        {224,             "Load friction"},
        {226,              "Load-in time"},
        {230,            "Head amplitude"},
        {231,                 "Life left"},
        {232,       "Endurance remaining"},
        {233,             "Media wearout"},
        {234,       "Average erase count"},
        {235,          "Good block count"},
        {240,         "Head flying hours"},
        {241,        "Total LBAs written"},
        {242,           "Total LBAs read"},
        {246,         "Total host writes"},
        {249,         "NAND writes (GiB)"},
        {250,        "Read error retries"},
        {254,      "Free fall protection"},
    };

    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if(names[i].id == id) return names[i].name;

    return "Vendor-specific";
}

static void ata_smart(doc *d, const uint8_t *smart, const uint8_t *thresholds)
{
    bool failing = false;

    doc_heading(d, "SMART attributes");
    doc_table(d, "ID\tAttribute\t>Value\t>Worst\t>Threshold\t>Raw\tStatus");

    for(unsigned i = 0; i < 30; i++)
    {
        const uint8_t *a = smart + 2 + i * 12;

        if(!a[0]) continue;

        uint8_t threshold = 0;

        for(unsigned t = 0; thresholds && t < 30; t++)
            if(thresholds[2 + t * 12] == a[0]) threshold = thresholds[2 + t * 12 + 1];

        uint64_t raw = (uint64_t)a[5] | (uint64_t)a[6] << 8 | (uint64_t)a[7] << 16 | (uint64_t)a[8] << 24 |
                       (uint64_t)a[9] << 32 | (uint64_t)a[10] << 40;

        // Temperatures keep the current one in the lowest byte, and the range above it.
        if(a[0] == 190 || a[0] == 194) raw &= 0xFF;

        bool bad = threshold && a[3] <= threshold;
        bool pre = a[1] & 1;  // Pre-failure, not just age.

        failing |= bad && pre;
        doc_row(d, "%u\t%s\t%u\t%u\t%u\t%llu\t%s", a[0], attribute_name(a[0]), a[3], a[4], threshold,
                (unsigned long long)raw, bad ? (pre ? "FAILING" : "Past threshold") : "OK");
    }

    doc_heading(d, "SMART status");
    doc_pair(d, "Health", "%s",
             failing ? "A pre-failure attribute is past its threshold: back up the disk" : "No attribute is failing");
}

static void ata(doc *d, const uint8_t *id, bool packet)
{
    char text[64];

    ata_string(id, 27, 20, text);
    doc_pair(d, "Model", "%s", text);
    ata_string(id, 10, 10, text);
    doc_pair(d, "Serial number", "%s", text);
    ata_string(id, 23, 4, text);
    doc_pair(d, "Firmware", "%s", text);

    if(packet)
    {
        static const char *const types[] = {
            "Direct access", "Sequential access", "Printer",        "Processor",      "Write once",
            "CD/DVD",        "Scanner",           "Optical memory", "Medium changer", "Communications"};
        unsigned type = (word(id, 0) >> 8) & 0x1F;

        doc_pair(d, "Device type", "%s", type < 10 ? types[type] : "Other");
        doc_pair(d, "Removable", "%s", yes_no(word(id, 0) & 0x80));
        return;
    }

    bool     lba48   = word(id, 83) & (1 << 10);
    uint64_t sectors = lba48 ? (uint64_t)word(id, 100) | (uint64_t)word(id, 101) << 16 | (uint64_t)word(id, 102) << 32 |
                                   (uint64_t)word(id, 103) << 48
                             : (uint64_t)word(id, 60) | (uint64_t)word(id, 61) << 16;
    uint32_t logical = 512, physical = 512;

    if((word(id, 106) & 0xC000) == 0x4000)
    {
        if(word(id, 106) & (1 << 12)) logical = (word(id, 117) | (uint32_t)word(id, 118) << 16) * 2;

        if(word(id, 106) & (1 << 13)) physical = logical << (word(id, 106) & 0xF);
    }

    size_pair(d, "Capacity", sectors * logical);
    doc_pair(d, "Sectors", "%llu of %u bytes, physical sectors of %u", (unsigned long long)sectors, logical, physical);

    // ATA's version: the highest major version bit.
    static const char *const versions[] = {NULL,          "ATA-1",       "ATA-2",       "ATA-3",    "ATA/ATAPI-4",
                                           "ATA/ATAPI-5", "ATA/ATAPI-6", "ATA/ATAPI-7", "ATA8-ACS", "ACS-2",
                                           "ACS-3",       "ACS-4",       "ACS-5"};
    uint16_t                 major      = word(id, 80);

    for(int v = 12; v > 0 && major != 0xFFFF; v--)
        if(major >> v & 1)
        {
            doc_pair(d, "Standard", "%s", versions[v]);
            break;
        }

    uint16_t rotation = word(id, 217);

    if(rotation == 1)
        doc_pair(d, "Medium", "Solid state");
    else if(rotation >= 0x401 && rotation <= 0xFFFE)
        doc_pair(d, "Medium", "Rotating, %u rpm", rotation);

    static const char *const forms[] = {NULL,    "5.25\"", "3.5\"",    "2.5\"", "1.8\"", "Smaller than 1.8\"",
                                        "mSATA", "M.2",    "MicroSSD", "CFast"};
    unsigned                 form    = word(id, 168) & 0xF;

    if(form && form < 10) doc_pair(d, "Form factor", "%s", forms[form]);

    // SATA's speeds, from word 76, and the current one from word 77.
    uint16_t sata = word(id, 76);

    if(sata && sata != 0xFFFF)
    {
        static const char *const speeds[] = {"?", "1.5 Gb/s", "3.0 Gb/s", "6.0 Gb/s"};
        unsigned                 current  = (word(id, 77) >> 1) & 7;
        char                     list[64] = "";

        for(int g = 1; g <= 3; g++)
            if(sata >> g & 1)
                snprintf(list + strlen(list), sizeof(list) - strlen(list), "%s%s", list[0] ? ", " : "", speeds[g]);

        if(list[0])
            doc_pair(d, "SATA", "%s%s%s", list, current && current <= 3 ? ", now " : "",
                     current && current <= 3 ? speeds[current] : "");
        doc_pair(d, "Native command queuing", "%s", sata & (1 << 8) ? "Yes" : "No");

        if(sata & (1 << 8)) doc_pair(d, "Queue depth", "%u", (word(id, 75) & 0x1F) + 1);
    }

    uint16_t udma = word(id, 88);

    for(int m = 6; m >= 0; m--)
        if(udma >> (m + 8) & 1)
        {
            doc_pair(d, "Transfer mode", "UDMA %d", m);
            break;
        }

    doc_pair(d, "48-bit addresses", "%s", yes_no(lba48));
    doc_pair(d, "TRIM", "%s", yes_no(word(id, 169) & 1));
    doc_pair(d, "SMART", "%s", word(id, 82) & 1 ? (word(id, 85) & 1 ? "Supported, on" : "Supported, off") : "No");
    doc_pair(d, "Write cache", "%s",
             word(id, 82) & (1 << 5) ? (word(id, 85) & (1 << 5) ? "Supported, on" : "Supported, off") : "No");
    doc_pair(d, "Read look-ahead", "%s", yes_no(word(id, 82) & (1 << 6)));
    doc_pair(d, "Power management (APM)", "%s", yes_no(word(id, 83) & (1 << 3)));

    if(word(id, 82) & 2)
    {
        uint16_t security = word(id, 128);

        doc_pair(d, "Security", "%s%s%s", security & 2 ? "Enabled" : "Disabled", security & 4 ? ", locked" : "",
                 security & 8 ? ", frozen" : "");
    }

    if(word(id, 87) & (1 << 8) && (word(id, 108) || word(id, 109)))
        doc_pair(d, "World wide name", "%04X%04X%04X%04X", word(id, 108), word(id, 109), word(id, 110), word(id, 111));
}

// ----- NVMe

static void nvme(doc *d, const uint8_t *id)
{
    char text[64];

    byte_string(id + 24, 40, text);
    doc_pair(d, "Model", "%s", text);
    byte_string(id + 4, 20, text);
    doc_pair(d, "Serial number", "%s", text);
    byte_string(id + 64, 8, text);
    doc_pair(d, "Firmware", "%s", text);
    doc_pair(d, "PCI vendor", "%04X, subsystem %04X", id[0] | id[1] << 8, id[2] | id[3] << 8);
    doc_pair(d, "IEEE OUI", "%02X%02X%02X", id[75], id[74], id[73]);

    uint32_t version = get32(id + 80);

    if(version) doc_pair(d, "NVMe version", "%u.%u.%u", version >> 16, (version >> 8) & 0xFF, version & 0xFF);

    doc_pair(d, "Namespaces", "%u", get32(id + 516));

    uint64_t total = get64(id + 280);

    if(total) size_pair(d, "Capacity", total);

    doc_pair(d, "Volatile write cache", "%s", yes_no(id[525] & 1));
    doc_pair(d, "Firmware slots", "%u", (id[260] >> 1) & 7);
    doc_pair(d, "Self-test", "%s", yes_no(id[256] & (1 << 4)));
    doc_pair(d, "Format NVM", "%s", yes_no(id[256] & 2));
    doc_pair(d, "Security send and receive", "%s", yes_no(id[256] & 1));
    doc_pair(d, "Dataset management (TRIM)", "%s", yes_no(id[520] & 4));
}

static void nvme_health(doc *d, const uint8_t *log)
{
    doc_heading(d, "SMART / health");

    uint8_t warning = log[0];

    if(!warning)
        doc_pair(d, "Critical warnings", "None");
    else
    {
        char text[160] = "";

        static const char *const warnings[] = {"Spare below threshold", "Temperature", "Reliability degraded",
                                               "Read-only", "Volatile memory backup failed"};

        for(int b = 0; b < 5; b++)
            if(warning >> b & 1)
                snprintf(text + strlen(text), sizeof(text) - strlen(text), "%s%s", text[0] ? ", " : "", warnings[b]);

        doc_pair(d, "Critical warnings", "%s", text);
    }

    unsigned kelvin = log[1] | log[2] << 8;

    if(kelvin) doc_pair(d, "Temperature", "%d C", (int)kelvin - 273);

    doc_pair(d, "Available spare", "%u%%, warns below %u%%", log[3], log[4]);
    doc_bar(d, "Endurance used", log[5] > 100 ? 100 : log[5], 100, "%u%%", log[5]);

    // Data units are thousands of 512-byte blocks; the counts are 128-bit, of which the low half is plenty.
    uint64_t read = get64(log + 32), written = get64(log + 48);

    doc_pair(d, "Data read", "%llu GB", (unsigned long long)(read * 512000 / 1000000000));
    doc_pair(d, "Data written", "%llu GB", (unsigned long long)(written * 512000 / 1000000000));
    doc_pair(d, "Power cycles", "%llu", (unsigned long long)get64(log + 112));
    doc_pair(d, "Power-on hours", "%llu", (unsigned long long)get64(log + 128));
    doc_pair(d, "Unsafe shutdowns", "%llu", (unsigned long long)get64(log + 144));
    doc_pair(d, "Media errors", "%llu", (unsigned long long)get64(log + 160));
    doc_pair(d, "Error log entries", "%llu", (unsigned long long)get64(log + 176));
}

// ----- SCSI

static void scsi(doc *d, const uint8_t *inquiry)
{
    static const char *const types[] = {"Direct access (disk)",
                                        "Sequential access (tape)",
                                        "Printer",
                                        "Processor",
                                        "Write once",
                                        "CD/DVD",
                                        "Scanner",
                                        "Optical memory",
                                        "Medium changer",
                                        "Communications",
                                        NULL,
                                        NULL,
                                        "Storage array",
                                        "Enclosure services",
                                        "Simplified direct access"};
    char                     vendor[9], product[17], revision[5];
    unsigned                 type = inquiry[0] & 0x1F;

    byte_string(inquiry + 8, 8, vendor);
    byte_string(inquiry + 16, 16, product);
    byte_string(inquiry + 32, 4, revision);
    doc_pair(d, "Vendor", "%s", vendor);
    doc_pair(d, "Product", "%s", product);
    doc_pair(d, "Revision", "%s", revision);
    doc_pair(d, "Device type", "%s", type < 15 && types[type] ? types[type] : "Other");
    doc_pair(d, "Removable", "%s", yes_no(inquiry[1] & 0x80));
    doc_pair(d, "SCSI version", "%s",
             inquiry[2] == 0 ? "None"
             : inquiry[2] >= 3 && inquiry[2] <= 7
                 ? (const char *[]){"SPC", "SPC-2", "SPC-3", "SPC-4", "SPC-5"}[inquiry[2] - 3]
                 : "SCSI-1 or -2");
}

void identity_decode(doc *d, int kind, const uint8_t *identify, const uint8_t *smart, const uint8_t *thresholds)
{
    switch(kind)
    {
        case IDENTITY_ATA:
            ata(d, identify, false);

            if(smart) ata_smart(d, smart, thresholds);

            break;
        case IDENTITY_ATAPI:
            ata(d, identify, true);
            break;
        case IDENTITY_NVME:
            nvme(d, identify);

            if(smart) nvme_health(d, smart);

            break;
        case IDENTITY_SCSI:
            scsi(d, identify);
            break;
        default:
            break;
    }
}
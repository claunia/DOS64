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
 * @file smbios.c
 * @brief SYSINFO's SMBIOS: the structure table walked, and its structures decoded, from DMTF's SMBIOS reference
 * specification (DSP0134).
 *
 * A field is read only when the structure is long enough to hold it, as older versions' structures are shorter.
 * Enumerations name their values as the specification does; a value the tables do not have is shown as a number.
 */

#include "smbios.h"

#include <stdio.h>
#include <string.h>

bool smbios_next(const smbios_table *t, smbios_structure *s, size_t *at)
{
    size_t p = *at;

    if(p + 4 > t->length) return false;

    const uint8_t *h = t->table + p;

    if(h[1] < 4 || p + h[1] > t->length) return false;

    // The strings follow, the last ending with two NULs; a structure without strings has the two NULs alone.
    size_t end = p + h[1];

    while(end + 1 < t->length && (t->table[end] || t->table[end + 1])) end++;

    end += 2;

    if(end > t->length) return false;

    s->type    = h[0];
    s->length  = h[1];
    s->handle  = (uint16_t)(h[2] | h[3] << 8);
    s->data    = h;
    s->strings = (const char *)h + h[1];
    s->size    = end - p;
    *at        = end;
    return s->type != 127;
}

const char *smbios_string(const smbios_structure *s, uint8_t number)
{
    const char *p   = s->strings;
    const char *end = (const char *)s->data + s->size;

    if(!number) return "";

    for(uint8_t i = 1; p < end && *p; i++)
    {
        if(i == number) return p;

        p += strlen(p) + 1;
    }

    return "";
}

bool smbios_find(const smbios_table *t, uint8_t type, smbios_structure *s)
{
    size_t at = 0;

    while(smbios_next(t, s, &at))
        if(s->type == type) return true;

    return false;
}

// ----- Fields

static bool has(const smbios_structure *s, unsigned offset, unsigned size) { return offset + size <= s->length; }

static uint8_t byte(const smbios_structure *s, unsigned o) { return s->data[o]; }

static uint16_t word(const smbios_structure *s, unsigned o) { return (uint16_t)(s->data[o] | s->data[o + 1] << 8); }

static uint32_t dword(const smbios_structure *s, unsigned o) { return word(s, o) | (uint32_t)word(s, o + 2) << 16; }

static uint64_t qword(const smbios_structure *s, unsigned o) { return dword(s, o) | (uint64_t)dword(s, o + 4) << 32; }

/** A string field, written when it is there and not empty. */
static void string_pair(doc *d, const smbios_structure *s, unsigned offset, const char *name)
{
    if(!has(s, offset, 1)) return;

    const char *value = smbios_string(s, byte(s, offset));

    if(value[0]) doc_pair(d, name, "%s", value);
}

/** A value from a table of names, from @p first; a number when it is not in it. */
static const char *named(const char *const *names, size_t count, unsigned first, unsigned value, char *buffer)
{
    if(value >= first && value - first < count && names[value - first]) return names[value - first];

    snprintf(buffer, 16, "%u (0x%X)", value, value);
    return buffer;
}

#define NAMED(names, first, value, buffer) named(names, sizeof(names) / sizeof(names[0]), first, value, buffer)

/** Bits set in @p value, by their names, separated by commas. */
static void flags(doc *d, const char *name, uint64_t value, const char *const *names, size_t count)
{
    char text[512] = "";

    for(size_t i = 0; i < count && i < 64; i++)
        if(names[i] && (value >> i & 1))
            snprintf(text + strlen(text), sizeof(text) - strlen(text), "%s%s", text[0] ? ", " : "", names[i]);

    if(text[0]) doc_pair(d, name, "%s", text);
}

#define FLAGS(d, name, value, names) flags(d, name, value, names, sizeof(names) / sizeof(names[0]))

static const char *size_text(uint64_t bytes, char *out)
{
    static const char *const units[] = {"bytes", "KB", "MB", "GB", "TB"};
    unsigned                 unit    = 0;

    while(bytes >= 1024 && !(bytes % 1024) && unit < 4)
    {
        bytes /= 1024;
        unit++;
    }

    snprintf(out, 32, "%llu %s", (unsigned long long)bytes, units[unit]);
    return out;
}

// ----- Names

static const char *const type_names[] = {
    "BIOS Information",
    "System Information",
    "Baseboard Information",
    "System Enclosure or Chassis",
    "Processor Information",
    "Memory Controller Information",
    "Memory Module Information",
    "Cache Information",
    "Port Connector Information",
    "System Slots",
    "On Board Devices Information",
    "OEM Strings",
    "System Configuration Options",
    "BIOS Language Information",
    "Group Associations",
    "System Event Log",
    "Physical Memory Array",
    "Memory Device",
    "32-Bit Memory Error Information",
    "Memory Array Mapped Address",
    "Memory Device Mapped Address",
    "Built-in Pointing Device",
    "Portable Battery",
    "System Reset",
    "Hardware Security",
    "System Power Controls",
    "Voltage Probe",
    "Cooling Device",
    "Temperature Probe",
    "Electrical Current Probe",
    "Out-of-Band Remote Access",
    "Boot Integrity Services Entry Point",
    "System Boot Information",
    "64-Bit Memory Error Information",
    "Management Device",
    "Management Device Component",
    "Management Device Threshold Data",
    "Memory Channel",
    "IPMI Device Information",
    "System Power Supply",
    "Additional Information",
    "Onboard Devices Extended Information",
    "Management Controller Host Interface",
    "TPM Device",
    "Processor Additional Information",
    "Firmware Inventory Information",
    "String Property",
};

const char *smbios_type_name(uint8_t type)
{
    if(type < sizeof(type_names) / sizeof(type_names[0])) return type_names[type];

    if(type == 126) return "Inactive";

    if(type == 127) return "End of Table";

    return type >= 128 ? "OEM-specific" : "Reserved";
}

static const char *const chassis_types[] = {
    "Other",
    "Unknown",
    "Desktop",
    "Low Profile Desktop",
    "Pizza Box",
    "Mini Tower",
    "Tower",
    "Portable",
    "Laptop",
    "Notebook",
    "Hand Held",
    "Docking Station",
    "All in One",
    "Sub Notebook",
    "Space-saving",
    "Lunch Box",
    "Main Server Chassis",
    "Expansion Chassis",
    "SubChassis",
    "Bus Expansion Chassis",
    "Peripheral Chassis",
    "RAID Chassis",
    "Rack Mount Chassis",
    "Sealed-case PC",
    "Multi-system chassis",
    "Compact PCI",
    "Advanced TCA",
    "Blade",
    "Blade Enclosure",
    "Tablet",
    "Convertible",
    "Detachable",
    "IoT Gateway",
    "Embedded PC",
    "Mini PC",
    "Stick PC",
};

static const char *const chassis_states[] = {"Other", "Unknown", "Safe", "Warning", "Critical", "Non-recoverable"};

static const char *const chassis_security[] = {"Other", "Unknown", "None", "External interface locked out",
                                               "External interface enabled"};

static const char *const wake_types[] = {"Reserved",   "Other",        "Unknown",  "APM Timer",        "Modem Ring",
                                         "LAN Remote", "Power Switch", "PCI PME#", "AC Power Restored"};

static const char *const board_types[] = {"Unknown",
                                          "Other",
                                          "Server Blade",
                                          "Connectivity Switch",
                                          "System Management Module",
                                          "Processor Module",
                                          "I/O Module",
                                          "Memory Module",
                                          "Daughter board",
                                          "Motherboard",
                                          "Processor/Memory Module",
                                          "Processor/IO Module",
                                          "Interconnect board"};

static const char *const board_features[] = {"Hosting board", "Requires a daughter board", "Removable", "Replaceable",
                                             "Hot swappable"};

static const char *const processor_types[] = {"Other",          "Unknown",       "Central Processor",
                                              "Math Processor", "DSP Processor", "Video Processor"};

static const char *const processor_upgrades[] = {
    "Other",          "Unknown",        "Daughter Board",   "ZIF Socket",       "Replaceable Piggy Back",
    "None",           "LIF Socket",     "Slot 1",           "Slot 2",           "370-pin socket",
    "Slot A",         "Slot M",         "Socket 423",       "Socket A (462)",   "Socket 478",
    "Socket 754",     "Socket 940",     "Socket 939",       "Socket mPGA604",   "Socket LGA771",
    "Socket LGA775",  "Socket S1",      "Socket AM2",       "Socket F (1207)",  "Socket LGA1366",
    "Socket G34",     "Socket AM3",     "Socket C32",       "Socket LGA1156",   "Socket LGA1567",
    "Socket PGA988A", "Socket BGA1288", "Socket rPGA988B",  "Socket BGA1023",   "Socket BGA1224",
    "Socket LGA1155", "Socket LGA1356", "Socket LGA2011",   "Socket FS1",       "Socket FS2",
    "Socket FM1",     "Socket FM2",     "Socket LGA2011-3", "Socket LGA1356-3", "Socket LGA1150",
    "Socket BGA1168", "Socket BGA1234", "Socket BGA1364",   "Socket AM4",       "Socket LGA1151",
    "Socket BGA1356", "Socket BGA1440", "Socket BGA1515",   "Socket LGA3647-1", "Socket SP3",
    "Socket SP3r2",   "Socket LGA2066", "Socket BGA1392",   "Socket BGA1510",   "Socket BGA1528",
    "Socket LGA4189", "Socket LGA1200", "Socket LGA4677",   "Socket LGA1700",   "Socket BGA1744",
    "Socket BGA1781", "Socket BGA1211", "Socket BGA2422",   "Socket LGA1211",   "Socket LGA2422",
    "Socket LGA5773", "Socket BGA5773", "Socket AM5",       "Socket SP5",       "Socket SP6",
    "Socket BGA883",  "Socket BGA1190", "Socket BGA4129",   "Socket LGA4710",   "Socket LGA7529",
};

static const char *const processor_statuses[] = {
    "Unknown", "Enabled", "Disabled by user", "Disabled by firmware", "Idle", NULL, NULL, "Other"};

static const char *const processor_characteristics[] = {NULL,
                                                        NULL,
                                                        "64-bit capable",
                                                        "Multi-core",
                                                        "Hardware thread",
                                                        "Execute protection",
                                                        "Enhanced virtualization",
                                                        "Power and performance control",
                                                        "128-bit capable",
                                                        "Arm64 SoC ID"};

/** The processor families most seen; others show their number. */
static const char *processor_family(unsigned family, char *buffer)
{
    static const struct
    {
        unsigned    value;
        const char *name;
    } families[] = {
        { 0x01,                         "Other"},
        { 0x02,                       "Unknown"},
        { 0x03,                          "8086"},
        { 0x04,                         "80286"},
        { 0x05,                      "Intel386"},
        { 0x06,                      "Intel486"},
        { 0x07,                          "8087"},
        { 0x08,                         "80287"},
        { 0x09,                         "80387"},
        { 0x0A,                         "80487"},
        { 0x0B,                       "Pentium"},
        { 0x0C,                   "Pentium Pro"},
        { 0x0D,                    "Pentium II"},
        { 0x0E,                   "Pentium MMX"},
        { 0x0F,                       "Celeron"},
        { 0x10,               "Pentium II Xeon"},
        { 0x11,                   "Pentium III"},
        { 0x12,                            "M1"},
        { 0x13,                            "M2"},
        { 0x14,                     "Celeron M"},
        { 0x15,                  "Pentium 4 HT"},
        { 0x18,                         "Duron"},
        { 0x19,                            "K5"},
        { 0x1A,                            "K6"},
        { 0x1B,                          "K6-2"},
        { 0x1C,                          "K6-3"},
        { 0x1D,                        "Athlon"},
        { 0x1E,                      "AMD29000"},
        { 0x1F,                         "K6-2+"},
        { 0x28,                      "Core Duo"},
        { 0x29,               "Core Duo mobile"},
        { 0x2A,              "Core Solo mobile"},
        { 0x2B,                          "Atom"},
        { 0x2C,                        "Core M"},
        { 0x2D,                       "Core m3"},
        { 0x2E,                       "Core m5"},
        { 0x2F,                       "Core m7"},
        { 0x38,               "Turion II Ultra"},
        { 0x39,                     "Turion II"},
        { 0x3A,                     "Athlon II"},
        { 0x3B,                  "Opteron 6100"},
        { 0x3C,                  "Opteron 4100"},
        { 0x3D,                  "Opteron 6200"},
        { 0x3E,                  "Opteron 4200"},
        { 0x3F,                            "FX"},
        { 0x46,                      "C-Series"},
        { 0x47,                      "E-Series"},
        { 0x48,                      "A-Series"},
        { 0x49,                      "G-Series"},
        { 0x4A,                      "Z-Series"},
        { 0x4B,                      "R-Series"},
        { 0x4C,                  "Opteron 4300"},
        { 0x4D,                  "Opteron 6300"},
        { 0x4E,                  "Opteron 3300"},
        { 0x4F,                       "FirePro"},
        { 0x6B,                           "Zen"},
        { 0x82,                       "Itanium"},
        { 0x83,                     "Athlon 64"},
        { 0x84,                       "Opteron"},
        { 0x85,                       "Sempron"},
        { 0x86,              "Turion 64 Mobile"},
        { 0x87,             "Dual-Core Opteron"},
        { 0x88,                  "Athlon 64 X2"},
        { 0x89,                  "Turion 64 X2"},
        { 0x8A,             "Quad-Core Opteron"},
        { 0x8B,      "Third-Generation Opteron"},
        { 0x8C,                     "Phenom FX"},
        { 0x8D,                     "Phenom X4"},
        { 0x8E,                     "Phenom X2"},
        { 0x8F,                     "Athlon X2"},
        { 0xA1,           "Quad-Core Xeon 3200"},
        { 0xA2,           "Dual-Core Xeon 3000"},
        { 0xA3,           "Quad-Core Xeon 5300"},
        { 0xA4,           "Dual-Core Xeon 5100"},
        { 0xA5,           "Dual-Core Xeon 5000"},
        { 0xA6,             "Dual-Core Xeon LV"},
        { 0xA7,            "Dual-Core Xeon ULV"},
        { 0xA8,           "Dual-Core Xeon 7100"},
        { 0xA9,           "Quad-Core Xeon 5400"},
        { 0xAA,                "Quad-Core Xeon"},
        { 0xAB,           "Dual-Core Xeon 5200"},
        { 0xAC,           "Dual-Core Xeon 7200"},
        { 0xAD,           "Quad-Core Xeon 7300"},
        { 0xAE,           "Quad-Core Xeon 7400"},
        { 0xAF,          "Multi-Core Xeon 7400"},
        { 0xB0,              "Pentium III Xeon"},
        { 0xB1,         "Pentium III SpeedStep"},
        { 0xB2,                     "Pentium 4"},
        { 0xB3,                          "Xeon"},
        { 0xB4,                         "AS400"},
        { 0xB5,                       "Xeon MP"},
        { 0xB6,                     "Athlon XP"},
        { 0xB7,                     "Athlon MP"},
        { 0xB8,                     "Itanium 2"},
        { 0xB9,                     "Pentium M"},
        { 0xBA,                     "Celeron D"},
        { 0xBB,                     "Pentium D"},
        { 0xBC,               "Pentium Extreme"},
        { 0xBD,                     "Core Solo"},
        { 0xBF,                    "Core 2 Duo"},
        { 0xC0,                   "Core 2 Solo"},
        { 0xC1,                "Core 2 Extreme"},
        { 0xC2,                   "Core 2 Quad"},
        { 0xC3,         "Core 2 Extreme mobile"},
        { 0xC4,             "Core 2 Duo mobile"},
        { 0xC5,            "Core 2 Solo mobile"},
        { 0xC6,                       "Core i7"},
        { 0xC7,             "Dual-Core Celeron"},
        { 0xC8,                        "IBM390"},
        { 0xCD,                       "Core i5"},
        { 0xCE,                       "Core i3"},
        { 0xCF,                       "Core i9"},
        { 0xD2,                          "C7-M"},
        { 0xD3,                          "C7-D"},
        { 0xD4,                            "C7"},
        { 0xD5,                          "Eden"},
        { 0xD6,               "Multi-Core Xeon"},
        { 0xD7,           "Dual-Core Xeon 3xxx"},
        { 0xD8,           "Quad-Core Xeon 3xxx"},
        { 0xD9,                          "Nano"},
        { 0xDA,           "Dual-Core Xeon 5xxx"},
        { 0xDB,           "Quad-Core Xeon 5xxx"},
        { 0xDD,           "Dual-Core Xeon 7xxx"},
        { 0xDE,           "Quad-Core Xeon 7xxx"},
        { 0xDF,          "Multi-Core Xeon 7xxx"},
        { 0xE0,          "Multi-Core Xeon 3400"},
        { 0xE4,                  "Opteron 3000"},
        { 0xE5,                    "Sempron II"},
        { 0xE6,    "Embedded Opteron Quad-Core"},
        { 0xE7,            "Phenom Triple-Core"},
        { 0xE8, "Turion Ultra Dual-Core mobile"},
        { 0xE9,       "Turion Dual-Core mobile"},
        { 0xEA,              "Athlon Dual-Core"},
        { 0xEB,                    "Sempron SI"},
        { 0xEC,                     "Phenom II"},
        { 0xED,                     "Athlon II"},
        { 0xEE,              "Six-Core Opteron"},
        { 0xEF,                     "Sempron M"},
        {0x100,                         "ARMv7"},
        {0x101,                         "ARMv8"},
        {0x102,                         "ARMv9"},
        {0x118,                           "ARM"},
        {0x119,                     "StrongARM"},
        {0x12C,                          "6x86"},
        {0x12D,                       "MediaGX"},
        {0x12E,                           "MII"},
        {0x140,                       "WinChip"},
        {0x15E,                           "DSP"},
        {0x1F4,               "Video Processor"},
        {0x200,                   "RISC-V RV32"},
        {0x201,                   "RISC-V RV64"},
        {0x202,                  "RISC-V RV128"},
        {0x258,                     "LoongArch"},
    };

    for(size_t i = 0; i < sizeof(families) / sizeof(families[0]); i++)
        if(families[i].value == family) return families[i].name;

    snprintf(buffer, 16, "%u (0x%X)", family, family);
    return buffer;
}

static const char *const array_locations[] = {
    "Other",           "Unknown",         "System board or motherboard", "ISA add-on card",         "EISA add-on card",
    "PCI add-on card", "MCA add-on card", "PCMCIA add-on card",          "Proprietary add-on card", "NuBus"};

static const char *const array_uses[] = {"Other",        "Unknown",          "System memory", "Video memory",
                                         "Flash memory", "Non-volatile RAM", "Cache memory"};

static const char *const error_corrections[] = {"Other",          "Unknown",       "None", "Parity",
                                                "Single-bit ECC", "Multi-bit ECC", "CRC"};

static const char *const form_factors[] = {
    "Other",        "Unknown", "SIMM",   "SIP",   "Chip",    "DIP", "ZIP", "Proprietary Card", "DIMM", "TSOP",
    "Row of chips", "RIMM",    "SODIMM", "SRIMM", "FB-DIMM", "Die", "CAMM"};

static const char *const memory_types[] = {
    "Other",
    "Unknown",
    "DRAM",
    "EDRAM",
    "VRAM",
    "SRAM",
    "RAM",
    "ROM",
    "Flash",
    "EEPROM",
    "FEPROM",
    "EPROM",
    "CDRAM",
    "3DRAM",
    "SDRAM",
    "SGRAM",
    "RDRAM",
    "DDR",
    "DDR2",
    "DDR2 FB-DIMM",
    NULL,
    NULL,
    NULL,
    "DDR3",
    "FBD2",
    "DDR4",
    "LPDDR",
    "LPDDR2",
    "LPDDR3",
    "LPDDR4",
    "Logical non-volatile",
    "HBM",
    "HBM2",
    "DDR5",
    "LPDDR5",
    "HBM3",
};

static const char *const memory_details[] = {NULL,
                                             NULL,
                                             "Other",
                                             "Unknown",
                                             "Fast-paged",
                                             "Static column",
                                             "Pseudo-static",
                                             "RAMBUS",
                                             "Synchronous",
                                             "CMOS",
                                             "EDO",
                                             "Window DRAM",
                                             "Cache DRAM",
                                             "Non-volatile",
                                             "Registered (buffered)",
                                             "Unbuffered (unregistered)",
                                             "LRDIMM"};

static const char *const cache_locations[] = {"Internal", "External", "Reserved", "Unknown"};

static const char *const cache_modes[] = {"Write through", "Write back", "Varies with memory address", "Unknown"};

static const char *const cache_kinds[] = {"Other", "Unknown", "Instruction", "Data", "Unified"};

static const char *const cache_associativity[] = {
    "Other",  "Unknown", "Direct mapped", "2-way",  "4-way", "Fully associative", "8-way", "16-way", "12-way",
    "24-way", "32-way",  "48-way",        "64-way", "20-way"};

static const char *const onboard_types[] = {
    "Other",           "Unknown",         "Video",          "SCSI controller", "Ethernet",  "Token Ring", "Sound",
    "PATA controller", "SATA controller", "SAS controller", "Wireless LAN",    "Bluetooth", "WWAN",       "eMMC",
    "NVMe controller", "UFS controller"};

static const char *const port_types[] = {
    "None",
    "Parallel XT/AT",
    "Parallel PS/2",
    "Parallel ECP",
    "Parallel EPP",
    "Parallel ECP/EPP",
    "Serial XT/AT",
    "Serial 16450",
    "Serial 16550",
    "Serial 16550A",
    "SCSI",
    "MIDI",
    "Joystick",
    "Keyboard",
    "Mouse",
    "SSA SCSI",
    "USB",
    "FireWire (IEEE 1394)",
    "PCMCIA Type I",
    "PCMCIA Type II",
    "PCMCIA Type III",
    "Cardbus",
    "Access Bus",
    "SCSI II",
    "SCSI Wide",
    NULL,
    NULL,
    NULL,
    "Video",
    "Audio",
    "Modem",
    "Network",
    "SATA",
    "SAS",
    "MFDP",
    "Thunderbolt",
};

static const char *const connector_types[] = {
    "None",
    "Centronics",
    "Mini Centronics",
    "Proprietary",
    "DB-25 pin male",
    "DB-25 pin female",
    "DB-15 pin male",
    "DB-15 pin female",
    "DB-9 pin male",
    "DB-9 pin female",
    "RJ-11",
    "RJ-45",
    "50-pin MiniSCSI",
    "Mini-DIN",
    "Micro-DIN",
    "PS/2",
    "Infrared",
    "HP-HIL",
    "Access Bus (USB)",
    "SSA SCSI",
    "Circular DIN-8 male",
    "Circular DIN-8 female",
    "On Board IDE",
    "On Board Floppy",
    "9-pin Dual Inline",
    "25-pin Dual Inline",
    "50-pin Dual Inline",
    "68-pin Dual Inline",
    "On Board Sound Input from CD-ROM",
    "Mini-Centronics Type-14",
    "Mini-Centronics Type-26",
    "Mini-jack (headphones)",
    "BNC",
    "1394",
    "SAS/SATA Plug Receptacle",
    "USB Type-C Receptacle",
};

static const char *const slot_usages[] = {"Other", "Unknown", "Available", "In use", "Unavailable"};

static const char *const slot_lengths[] = {
    "Other", "Unknown", "Short", "Long", "2.5\" drive form factor", "3.5\" drive form factor"};

static const char *const slot_widths[] = {"Other", "Unknown", "8 bit", "16 bit", "32 bit", "64 bit", "128 bit",
                                          "x1",    "x2",      "x4",    "x8",     "x12",    "x16",    "x32"};

static const char *slot_type(unsigned type, char *buffer)
{
    static const char *const low[]  = {"Other",
                                       "Unknown",
                                       "ISA",
                                       "MCA",
                                       "EISA",
                                       "PCI",
                                       "PC Card (PCMCIA)",
                                       "VL-VESA",
                                       "Proprietary",
                                       "Processor Card Slot",
                                       "Proprietary Memory Card Slot",
                                       "I/O Riser Card Slot",
                                       "NuBus",
                                       "PCI - 66MHz Capable",
                                       "AGP",
                                       "AGP 2X",
                                       "AGP 4X",
                                       "PCI-X",
                                       "AGP 8X",
                                       "M.2 Socket 1-DP",
                                       "M.2 Socket 1-SD",
                                       "M.2 Socket 2",
                                       "M.2 Socket 3",
                                       "MXM Type I",
                                       "MXM Type II",
                                       "MXM Type III",
                                       "MXM Type III-HE",
                                       "MXM Type IV",
                                       "MXM 3.0 Type A",
                                       "MXM 3.0 Type B",
                                       "PCI Express Gen 2 SFF-8639 (U.2)",
                                       "PCI Express Gen 3 SFF-8639 (U.2)",
                                       "PCI Express Mini 52-pin with bottom-side keep-outs",
                                       "PCI Express Mini 52-pin without bottom-side keep-outs",
                                       "PCI Express Mini 76-pin",
                                       "PCI Express Gen 4 SFF-8639 (U.2)",
                                       "PCI Express Gen 5 SFF-8639 (U.2)",
                                       "OCP NIC 3.0 Small Form Factor",
                                       "OCP NIC 3.0 Large Form Factor",
                                       "OCP NIC Prior to 3.0"};
    static const char *const high[] = {"CXL Flexbus 1.0",
                                       "PC-98/C20",
                                       "PC-98/C24",
                                       "PC-98/E",
                                       "PC-98/Local Bus",
                                       "PC-98/Card",
                                       "PCI Express",
                                       "PCI Express x1",
                                       "PCI Express x2",
                                       "PCI Express x4",
                                       "PCI Express x8",
                                       "PCI Express x16",
                                       "PCI Express Gen 2",
                                       "PCI Express Gen 2 x1",
                                       "PCI Express Gen 2 x2",
                                       "PCI Express Gen 2 x4",
                                       "PCI Express Gen 2 x8",
                                       "PCI Express Gen 2 x16",
                                       "PCI Express Gen 3",
                                       "PCI Express Gen 3 x1",
                                       "PCI Express Gen 3 x2",
                                       "PCI Express Gen 3 x4",
                                       "PCI Express Gen 3 x8",
                                       "PCI Express Gen 3 x16",
                                       NULL,
                                       "PCI Express Gen 4",
                                       "PCI Express Gen 4 x1",
                                       "PCI Express Gen 4 x2",
                                       "PCI Express Gen 4 x4",
                                       "PCI Express Gen 4 x8",
                                       "PCI Express Gen 4 x16",
                                       "PCI Express Gen 5",
                                       "PCI Express Gen 5 x1",
                                       "PCI Express Gen 5 x2",
                                       "PCI Express Gen 5 x4",
                                       "PCI Express Gen 5 x8",
                                       "PCI Express Gen 5 x16",
                                       "PCI Express Gen 6 and beyond",
                                       "EDSFF E1.S, E1.L",
                                       "EDSFF E3.S, E3.L"};

    if(type >= 0xA0) return NAMED(high, 0xA0, type, buffer);

    return NAMED(low, 1, type, buffer);
}

static const char *const battery_chemistries[] = {
    "Other",       "Unknown",  "Lead Acid",      "Nickel Cadmium", "Nickel metal hydride",
    "Lithium-ion", "Zinc air", "Lithium Polymer"};

static const char *const probe_locations[] = {"Other",
                                              "Unknown",
                                              "Processor",
                                              "Disk",
                                              "Peripheral Bay",
                                              "System Management Module",
                                              "Motherboard",
                                              "Memory Module",
                                              "Processor Module",
                                              "Power Unit",
                                              "Add-in Card",
                                              "Front Panel Board",
                                              "Back Panel Board",
                                              "Power System Board",
                                              "Drive Back Plane"};

static const char *const probe_statuses[] = {"Other", "Unknown", "OK", "Non-critical", "Critical", "Non-recoverable"};

/** A probe's or cooling device's status, its top three bits. */
static const char *probe_status(uint8_t value)
{
    unsigned status = value >> 5;

    return status >= 1 && status <= 6 ? probe_statuses[status - 1] : "Unknown";
}

static const char *const cooling_types[] = {"Other",
                                            "Unknown",
                                            "Fan",
                                            "Centrifugal Blower",
                                            "Chip Fan",
                                            "Cabinet Fan",
                                            "Power Supply Fan",
                                            "Heat Pipe",
                                            "Integrated Refrigeration",
                                            NULL,
                                            NULL,
                                            NULL,
                                            NULL,
                                            NULL,
                                            NULL,
                                            "Active Cooling",
                                            "Passive Cooling"};

static const char *const boot_statuses[] = {"No errors detected",
                                            "No bootable media",
                                            "Normal operating system failed to load",
                                            "Firmware-detected hardware failure",
                                            "Operating system-detected hardware failure",
                                            "User-requested boot",
                                            "System security violation",
                                            "Previously-requested image",
                                            "System watchdog timer expired"};

static const char *const ipmi_types[] = {"Unknown", "KCS (Keyboard Controller Style)",
                                         "SMIC (Server Management Interface Chip)", "BT (Block Transfer)",
                                         "SSIF (SMBus System Interface)"};

static const char *const bios_characteristics[] = {
    NULL,
    NULL,
    NULL,
    "Characteristics not supported",
    "ISA",
    "MCA",
    "EISA",
    "PCI",
    "PC Card (PCMCIA)",
    "Plug and Play",
    "APM",
    "Upgradeable (flash)",
    "Shadowing",
    "VL-VESA",
    "ESCD",
    "Boot from CD",
    "Selectable boot",
    "BIOS ROM socketed",
    "Boot from PC Card",
    "EDD",
    "NEC 9800 floppy",
    "Toshiba floppy",
    "5.25\" 360 KB floppy",
    "5.25\" 1.2 MB floppy",
    "3.5\" 720 KB floppy",
    "3.5\" 2.88 MB floppy",
    "Print screen (INT 5h)",
    "8042 keyboard (INT 9h)",
    "Serial (INT 14h)",
    "Printer (INT 17h)",
    "CGA/mono video (INT 10h)",
    "NEC PC-98",
};

static const char *const bios_extension1[] = {"ACPI",        "USB legacy",     "AGP",       "I2O boot",
                                              "LS-120 boot", "ATAPI ZIP boot", "1394 boot", "Smart battery"};

static const char *const bios_extension2[] = {
    "BIOS Boot Specification", "Function key network boot", "Targeted content distribution", "UEFI",
    "Virtual machine",         "Manufacturing mode",        "Manufacturing mode enabled"};

// ----- Decoding each type

static void bios(const smbios_structure *s, doc *d)
{
    string_pair(d, s, 4, "Vendor");
    string_pair(d, s, 5, "Version");
    string_pair(d, s, 8, "Release date");

    if(has(s, 6, 2) && word(s, 6)) doc_pair(d, "Address", "%04X0", word(s, 6));

    if(has(s, 9, 1))
    {
        char     size[32];
        uint64_t bytes = (uint64_t)(byte(s, 9) + 1) * 64 * 1024;

        // An extended size, in MB or GB, when the byte cannot hold it.
        if(byte(s, 9) == 0xFF && has(s, 0x18, 2))
            bytes = (uint64_t)(word(s, 0x18) & 0x3FFF) << ((word(s, 0x18) >> 14) == 1 ? 30 : 20);

        doc_pair(d, "ROM size", "%s", size_text(bytes, size));
    }

    if(has(s, 0x0A, 8)) FLAGS(d, "Supports", qword(s, 0x0A), bios_characteristics);

    if(has(s, 0x12, 1)) FLAGS(d, "Also", byte(s, 0x12), bios_extension1);

    if(has(s, 0x13, 1)) FLAGS(d, "And", byte(s, 0x13), bios_extension2);

    if(has(s, 0x15, 1) && byte(s, 0x14) != 0xFF) doc_pair(d, "Firmware release", "%u.%u", byte(s, 0x14), byte(s, 0x15));

    if(has(s, 0x17, 1) && byte(s, 0x16) != 0xFF)
        doc_pair(d, "Embedded controller", "%u.%u", byte(s, 0x16), byte(s, 0x17));
}

static void uuid(doc *d, const smbios_table *t, const uint8_t *u)
{
    bool none = true, unset = true;

    for(int i = 0; i < 16; i++)
    {
        none &= u[i] == 0xFF;
        unset &= u[i] == 0;
    }

    if(none || unset)
    {
        doc_pair(d, "UUID", "%s", none ? "Not present" : "Not set");
        return;
    }

    // Since 2.6, its first three fields are little-endian.
    bool little = t->major > 2 || (t->major == 2 && t->minor >= 6);

    if(little)
        doc_pair(d, "UUID", "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X", u[3], u[2], u[1],
                 u[0], u[5], u[4], u[7], u[6], u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
    else
        doc_pair(d, "UUID", "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X", u[0], u[1], u[2],
                 u[3], u[4], u[5], u[6], u[7], u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
}

static void system_info(const smbios_table *t, const smbios_structure *s, doc *d)
{
    char b[16];

    string_pair(d, s, 4, "Manufacturer");
    string_pair(d, s, 5, "Product");
    string_pair(d, s, 6, "Version");
    string_pair(d, s, 7, "Serial number");

    if(has(s, 8, 16)) uuid(d, t, s->data + 8);

    if(has(s, 0x18, 1)) doc_pair(d, "Wake-up", "%s", NAMED(wake_types, 0, byte(s, 0x18), b));

    string_pair(d, s, 0x19, "SKU");
    string_pair(d, s, 0x1A, "Family");
}

static void baseboard(const smbios_structure *s, doc *d)
{
    char b[16];

    string_pair(d, s, 4, "Manufacturer");
    string_pair(d, s, 5, "Product");
    string_pair(d, s, 6, "Version");
    string_pair(d, s, 7, "Serial number");
    string_pair(d, s, 8, "Asset tag");

    if(has(s, 9, 1)) FLAGS(d, "Features", byte(s, 9), board_features);

    string_pair(d, s, 0x0A, "Location in chassis");

    if(has(s, 0x0D, 1)) doc_pair(d, "Type", "%s", NAMED(board_types, 1, byte(s, 0x0D), b));
}

static void chassis(const smbios_structure *s, doc *d)
{
    char b[16];

    string_pair(d, s, 4, "Manufacturer");

    if(has(s, 5, 1))
        doc_pair(d, "Type", "%s%s", NAMED(chassis_types, 1, byte(s, 5) & 0x7F, b), byte(s, 5) & 0x80 ? ", locked" : "");

    string_pair(d, s, 6, "Version");
    string_pair(d, s, 7, "Serial number");
    string_pair(d, s, 8, "Asset tag");

    if(has(s, 9, 1)) doc_pair(d, "Boot-up state", "%s", NAMED(chassis_states, 1, byte(s, 9), b));

    if(has(s, 0x0A, 1)) doc_pair(d, "Power supply state", "%s", NAMED(chassis_states, 1, byte(s, 0x0A), b));

    if(has(s, 0x0B, 1)) doc_pair(d, "Thermal state", "%s", NAMED(chassis_states, 1, byte(s, 0x0B), b));

    if(has(s, 0x0C, 1)) doc_pair(d, "Security", "%s", NAMED(chassis_security, 1, byte(s, 0x0C), b));

    if(has(s, 0x11, 1) && byte(s, 0x11)) doc_pair(d, "Height", "%u U", byte(s, 0x11));

    if(has(s, 0x12, 1) && byte(s, 0x12)) doc_pair(d, "Power cords", "%u", byte(s, 0x12));
}

/** A count of the 2.5 structure, or its 3.0 word when the byte says 0xFF. */
static unsigned count_of(const smbios_structure *s, unsigned offset, unsigned wide)
{
    unsigned n = has(s, offset, 1) ? byte(s, offset) : 0;

    return n == 0xFF && has(s, wide, 2) ? word(s, wide) : n;
}

static void processor(const smbios_structure *s, doc *d)
{
    char b[16];

    string_pair(d, s, 4, "Socket");

    if(has(s, 5, 1)) doc_pair(d, "Type", "%s", NAMED(processor_types, 1, byte(s, 5), b));

    if(has(s, 6, 1))
    {
        unsigned family = byte(s, 6) == 0xFE && has(s, 0x28, 2) ? word(s, 0x28) : byte(s, 6);

        doc_pair(d, "Family", "%s", processor_family(family, b));
    }

    string_pair(d, s, 7, "Manufacturer");

    if(has(s, 8, 8)) doc_pair(d, "ID", "%08X %08X", dword(s, 8), dword(s, 12));

    string_pair(d, s, 0x10, "Version");

    if(has(s, 0x11, 1) && byte(s, 0x11))
    {
        uint8_t v = byte(s, 0x11);

        if(v & 0x80)
            doc_pair(d, "Voltage", "%u.%u V", (v & 0x7F) / 10, (v & 0x7F) % 10);
        else
            doc_pair(d, "Voltage", "%s%s%s", v & 1 ? "5 V " : "", v & 2 ? "3.3 V " : "", v & 4 ? "2.9 V" : "");
    }

    if(has(s, 0x12, 2) && word(s, 0x12)) doc_pair(d, "External clock", "%u MHz", word(s, 0x12));

    if(has(s, 0x14, 2) && word(s, 0x14)) doc_pair(d, "Maximum speed", "%u MHz", word(s, 0x14));

    if(has(s, 0x16, 2) && word(s, 0x16)) doc_pair(d, "Current speed", "%u MHz", word(s, 0x16));

    if(has(s, 0x18, 1))
        doc_pair(d, "Status", "%s, %s", byte(s, 0x18) & 0x40 ? "Populated" : "Empty",
                 NAMED(processor_statuses, 0, byte(s, 0x18) & 7, b));

    if(has(s, 0x19, 1)) doc_pair(d, "Upgrade", "%s", NAMED(processor_upgrades, 1, byte(s, 0x19), b));

    string_pair(d, s, 0x20, "Serial number");
    string_pair(d, s, 0x21, "Asset tag");
    string_pair(d, s, 0x22, "Part number");

    unsigned cores = count_of(s, 0x23, 0x2A), enabled = count_of(s, 0x24, 0x2C), threads = count_of(s, 0x25, 0x2E);

    if(cores) doc_pair(d, "Cores", "%u, %u enabled", cores, enabled);

    if(threads) doc_pair(d, "Threads", "%u", threads);

    if(has(s, 0x26, 2)) FLAGS(d, "Characteristics", word(s, 0x26), processor_characteristics);
}

static void cache(const smbios_structure *s, doc *d)
{
    char b[16], size[32];

    string_pair(d, s, 4, "Designation");

    if(has(s, 5, 2))
    {
        uint16_t c = word(s, 5);

        doc_pair(d, "Level", "L%u", (c & 7) + 1);
        doc_pair(d, "Configuration", "%s, %s, %s, %s", c & 0x80 ? "Enabled" : "Disabled",
                 c & 8 ? "Socketed" : "Not socketed", cache_locations[(c >> 5) & 3], cache_modes[(c >> 8) & 3]);
    }

    // Sizes in 1 KB or 64 KB units, or, from 3.1, in a double word when the word cannot hold them.
    for(int which = 0; which < 2; which++)
    {
        unsigned at = which ? 9 : 7, wide = which ? 0x17 : 0x13;

        if(!has(s, at, 2)) continue;

        uint16_t v     = word(s, at);
        uint64_t bytes = (uint64_t)(v & 0x7FFF) * (v & 0x8000 ? 64 : 1) * 1024;

        if(v == 0xFFFF && has(s, wide, 4))
        {
            uint32_t w = dword(s, wide);

            bytes = (uint64_t)(w & 0x7FFFFFFF) * (w & 0x80000000 ? 64 : 1) * 1024;
        }

        doc_pair(d, which ? "Installed size" : "Maximum size", "%s", size_text(bytes, size));
    }

    if(has(s, 0x0F, 1) && byte(s, 0x0F)) doc_pair(d, "Speed", "%u ns", byte(s, 0x0F));

    if(has(s, 0x10, 1)) doc_pair(d, "Error correction", "%s", NAMED(error_corrections, 1, byte(s, 0x10), b));

    if(has(s, 0x11, 1)) doc_pair(d, "Kind", "%s", NAMED(cache_kinds, 1, byte(s, 0x11), b));

    if(has(s, 0x12, 1)) doc_pair(d, "Associativity", "%s", NAMED(cache_associativity, 1, byte(s, 0x12), b));
}

static void port(const smbios_structure *s, doc *d)
{
    char b[16];

    string_pair(d, s, 4, "Internal reference");

    if(has(s, 5, 1) && byte(s, 5)) doc_pair(d, "Internal connector", "%s", NAMED(connector_types, 0, byte(s, 5), b));

    string_pair(d, s, 6, "External reference");

    if(has(s, 7, 1) && byte(s, 7)) doc_pair(d, "External connector", "%s", NAMED(connector_types, 0, byte(s, 7), b));

    if(has(s, 8, 1)) doc_pair(d, "Port", "%s", byte(s, 8) == 0xFF ? "Other" : NAMED(port_types, 0, byte(s, 8), b));
}

static void slot(const smbios_structure *s, doc *d)
{
    char b[16];

    string_pair(d, s, 4, "Designation");

    if(has(s, 5, 1)) doc_pair(d, "Type", "%s", slot_type(byte(s, 5), b));

    if(has(s, 6, 1)) doc_pair(d, "Width", "%s", NAMED(slot_widths, 1, byte(s, 6), b));

    if(has(s, 7, 1)) doc_pair(d, "Usage", "%s", NAMED(slot_usages, 1, byte(s, 7), b));

    if(has(s, 8, 1)) doc_pair(d, "Length", "%s", NAMED(slot_lengths, 1, byte(s, 8), b));

    if(has(s, 9, 2)) doc_pair(d, "ID", "%u", word(s, 9));

    if(has(s, 0x11, 1) && word(s, 0x0D) != 0xFFFF)
        doc_pair(d, "PCI address", "%04X:%02X:%02X.%u", word(s, 0x0D), byte(s, 0x0F), byte(s, 0x10) >> 3,
                 byte(s, 0x10) & 7);
}

static void onboard_old(const smbios_structure *s, doc *d)
{
    char b[16];

    for(unsigned i = 0; has(s, 4 + i * 2, 2); i++)
    {
        uint8_t type = byte(s, 4 + i * 2);

        doc_pair(d, smbios_string(s, byte(s, 5 + i * 2)), "%s, %s", NAMED(onboard_types, 1, type & 0x7F, b),
                 type & 0x80 ? "enabled" : "disabled");
    }
}

static void onboard(const smbios_structure *s, doc *d)
{
    char b[16];

    string_pair(d, s, 4, "Designation");

    if(has(s, 5, 1))
        doc_pair(d, "Type", "%s, %s", NAMED(onboard_types, 1, byte(s, 5) & 0x7F, b),
                 byte(s, 5) & 0x80 ? "enabled" : "disabled");

    if(has(s, 0x0B, 1) && word(s, 7) != 0xFFFF)
        doc_pair(d, "PCI address", "%04X:%02X:%02X.%u", word(s, 7), byte(s, 9), byte(s, 0x0A) >> 3, byte(s, 0x0A) & 7);
}

static void strings_only(const smbios_structure *s, unsigned count_at, doc *d, const char *name)
{
    unsigned count = has(s, count_at, 1) ? byte(s, count_at) : 0;

    for(unsigned i = 1; i <= count; i++)
    {
        char label[32];

        snprintf(label, sizeof(label), "%s %u", name, i);
        doc_pair(d, label, "%s", smbios_string(s, (uint8_t)i));
    }
}

static void memory_array(const smbios_structure *s, doc *d)
{
    char b[16], size[32];

    if(has(s, 4, 1)) doc_pair(d, "Location", "%s", NAMED(array_locations, 1, byte(s, 4), b));

    if(has(s, 5, 1)) doc_pair(d, "Use", "%s", NAMED(array_uses, 1, byte(s, 5), b));

    if(has(s, 6, 1)) doc_pair(d, "Error correction", "%s", NAMED(error_corrections, 1, byte(s, 6), b));

    if(has(s, 7, 4))
    {
        uint64_t bytes = dword(s, 7) == 0x80000000 && has(s, 0x0F, 8) ? qword(s, 0x0F) : (uint64_t)dword(s, 7) * 1024;

        doc_pair(d, "Maximum capacity", "%s", size_text(bytes, size));
    }

    if(has(s, 0x0D, 2)) doc_pair(d, "Devices", "%u", word(s, 0x0D));
}

static void memory_device(const smbios_structure *s, doc *d)
{
    char b[16], size[32];

    string_pair(d, s, 0x10, "Locator");
    string_pair(d, s, 0x11, "Bank");

    if(has(s, 0x0C, 2))
    {
        uint16_t v = word(s, 0x0C);

        if(!v)
            doc_pair(d, "Size", "No module installed");
        else if(v == 0xFFFF)
            doc_pair(d, "Size", "Unknown");
        else
        {
            uint64_t bytes = v == 0x7FFF && has(s, 0x1C, 4) ? (uint64_t)(dword(s, 0x1C) & 0x7FFFFFFF) << 20
                                                            : (uint64_t)(v & 0x7FFF) << (v & 0x8000 ? 10 : 20);

            doc_pair(d, "Size", "%s", size_text(bytes, size));
        }
    }

    if(has(s, 0x0E, 1)) doc_pair(d, "Form factor", "%s", NAMED(form_factors, 1, byte(s, 0x0E), b));

    if(has(s, 0x12, 1)) doc_pair(d, "Type", "%s", NAMED(memory_types, 1, byte(s, 0x12), b));

    if(has(s, 0x13, 2)) FLAGS(d, "Detail", word(s, 0x13), memory_details);

    if(has(s, 0x15, 2) && word(s, 0x15))
    {
        uint32_t speed = word(s, 0x15) == 0xFFFF && has(s, 0x54, 4) ? dword(s, 0x54) : word(s, 0x15);

        doc_pair(d, "Speed", "%u MT/s", speed);
    }

    if(has(s, 0x20, 2) && word(s, 0x20))
    {
        uint32_t speed = word(s, 0x20) == 0xFFFF && has(s, 0x58, 4) ? dword(s, 0x58) : word(s, 0x20);

        doc_pair(d, "Configured speed", "%u MT/s", speed);
    }

    if(has(s, 0x0A, 2) && word(s, 0x0A) != 0xFFFF && word(s, 0x0A))
        doc_pair(d, "Width", "%u bits, %u with error correction", word(s, 0x0A), word(s, 8));

    if(has(s, 0x1B, 1) && byte(s, 0x1B) & 0xF) doc_pair(d, "Ranks", "%u", byte(s, 0x1B) & 0xF);

    string_pair(d, s, 0x17, "Manufacturer");
    string_pair(d, s, 0x18, "Serial number");
    string_pair(d, s, 0x19, "Asset tag");
    string_pair(d, s, 0x1A, "Part number");

    if(has(s, 0x26, 2) && word(s, 0x26))
        doc_pair(d, "Voltage", "%u.%03u V (%u.%03u to %u.%03u)", word(s, 0x26) / 1000, word(s, 0x26) % 1000,
                 word(s, 0x22) / 1000, word(s, 0x22) % 1000, word(s, 0x24) / 1000, word(s, 0x24) % 1000);
}

static void mapped(const smbios_structure *s, doc *d, bool device)
{
    if(!has(s, 0x0C, 2)) return;

    uint64_t start = (uint64_t)dword(s, 4) * 1024, end = (uint64_t)dword(s, 8) * 1024 + 1023;
    unsigned wide = device ? 0x13 : 0x0F;

    if(dword(s, 4) == 0xFFFFFFFF && has(s, wide + 8, 8))
    {
        start = qword(s, wide);
        end   = qword(s, wide + 8);
    }

    char size[32];

    doc_pair(d, "Addresses", "%012llX to %012llX", (unsigned long long)start, (unsigned long long)end);
    doc_pair(d, "Size", "%s", size_text(end - start + 1, size));

    if(!device && has(s, 0x0E, 1))
        doc_pair(d, "Partition width", "%u device%s", byte(s, 0x0E), byte(s, 0x0E) == 1 ? "" : "s");
}

static void battery(const smbios_structure *s, doc *d)
{
    char b[16];

    string_pair(d, s, 4, "Location");
    string_pair(d, s, 5, "Manufacturer");
    string_pair(d, s, 6, "Manufactured");
    string_pair(d, s, 7, "Serial number");
    string_pair(d, s, 8, "Name");

    if(has(s, 9, 1)) doc_pair(d, "Chemistry", "%s", NAMED(battery_chemistries, 1, byte(s, 9), b));

    if(has(s, 0x0A, 2) && word(s, 0x0A))
    {
        unsigned multiplier = has(s, 0x15, 1) && byte(s, 0x15) ? byte(s, 0x15) : 1;

        doc_pair(d, "Design capacity", "%u mWh", word(s, 0x0A) * multiplier);
    }

    if(has(s, 0x0C, 2) && word(s, 0x0C)) doc_pair(d, "Design voltage", "%u mV", word(s, 0x0C));
}

static void probe(const smbios_structure *s, doc *d, const char *unit, unsigned divisor)
{
    char b[16];

    string_pair(d, s, 4, "Description");

    if(has(s, 5, 1))
        doc_pair(d, "Location", "%s, %s", NAMED(probe_locations, 1, byte(s, 5) & 0x1F, b), probe_status(byte(s, 5)));

    static const char *const names[] = {"Maximum", "Minimum", NULL, NULL, NULL, NULL, NULL, "Nominal"};

    for(unsigned i = 0; i < 8; i++)
    {
        unsigned at = i < 2 ? 6 + i * 2 : 0x14;

        if(!names[i] || !has(s, at, 2) || word(s, at) == 0x8000) continue;

        int16_t v = (int16_t)word(s, at);

        if(divisor == 10)
            doc_pair(d, names[i], "%d.%d %s", v / 10, (v < 0 ? -v : v) % 10, unit);
        else
            doc_pair(d, names[i], "%d %s", v, unit);
    }
}

static void cooling(const smbios_structure *s, doc *d)
{
    char b[16];

    if(has(s, 6, 1))
        doc_pair(d, "Type", "%s, %s", NAMED(cooling_types, 1, byte(s, 6) & 0x1F, b), probe_status(byte(s, 6)));

    if(has(s, 0x0C, 2) && word(s, 0x0C) != 0x8000) doc_pair(d, "Nominal speed", "%u rpm", word(s, 0x0C));

    string_pair(d, s, 0x0E, "Description");
}

static void decode_hex(const smbios_structure *s, doc *d)
{
    doc_table(d, "Offset\tBytes");

    for(unsigned at = 0; at < s->length; at += 16)
    {
        char line[64] = "";

        for(unsigned i = at; i < at + 16 && i < s->length; i++)
            snprintf(line + strlen(line), sizeof(line) - strlen(line), "%02X ", s->data[i]);

        doc_row(d, "%02X\t%s", at, line);
    }

    for(uint8_t i = 1; smbios_string(s, i)[0]; i++)
    {
        char name[16];

        snprintf(name, sizeof(name), "String %u", i);
        doc_pair(d, name, "%s", smbios_string(s, i));
    }
}

void smbios_decode(const smbios_table *t, const smbios_structure *s, doc *d)
{
    char heading[96], b[16];

    snprintf(heading, sizeof(heading), "%s (type %u, handle %04X)", smbios_type_name(s->type), s->type, s->handle);
    doc_heading(d, heading);

    switch(s->type)
    {
        case 0:
            bios(s, d);
            break;
        case 1:
            system_info(t, s, d);
            break;
        case 2:
            baseboard(s, d);
            break;
        case 3:
            chassis(s, d);
            break;
        case 4:
            processor(s, d);
            break;
        case 7:
            cache(s, d);
            break;
        case 8:
            port(s, d);
            break;
        case 9:
            slot(s, d);
            break;
        case 10:
            onboard_old(s, d);
            break;
        case 11:
            strings_only(s, 4, d, "String");
            break;
        case 12:
            strings_only(s, 4, d, "Option");
            break;
        case 13:
            if(has(s, 0x15, 1)) doc_pair(d, "Current", "%s", smbios_string(s, byte(s, 0x15)));

            strings_only(s, 4, d, "Language");
            break;
        case 16:
            memory_array(s, d);
            break;
        case 17:
            memory_device(s, d);
            break;
        case 19:
            mapped(s, d, false);
            break;
        case 20:
            mapped(s, d, true);
            break;
        case 22:
            battery(s, d);
            break;
        case 26:
            probe(s, d, "mV", 1);
            break;
        case 27:
            cooling(s, d);
            break;
        case 28:
            probe(s, d, "C", 10);
            break;
        case 29:
            probe(s, d, "mA", 1);
            break;
        case 32:
            if(has(s, 0x0A, 1)) doc_pair(d, "Status", "%s", NAMED(boot_statuses, 0, byte(s, 0x0A), b));

            break;
        case 38:
            if(has(s, 4, 1)) doc_pair(d, "Interface", "%s", NAMED(ipmi_types, 0, byte(s, 4), b));

            if(has(s, 5, 1)) doc_pair(d, "Specification", "%u.%u", byte(s, 5) >> 4, byte(s, 5) & 0xF);

            if(has(s, 8, 8)) doc_pair(d, "Base address", "%016llX", (unsigned long long)qword(s, 8));

            break;
        case 39:
            string_pair(d, s, 5, "Location");
            string_pair(d, s, 6, "Name");
            string_pair(d, s, 7, "Manufacturer");
            string_pair(d, s, 8, "Serial number");
            string_pair(d, s, 0x0A, "Model part number");
            string_pair(d, s, 0x0B, "Revision");

            if(has(s, 0x0C, 2) && word(s, 0x0C) != 0x8000) doc_pair(d, "Maximum power", "%u W", word(s, 0x0C));

            break;
        case 41:
            onboard(s, d);
            break;
        case 43:
            if(has(s, 0x13, 8))
            {
                doc_pair(d, "Vendor", "%.4s", (const char *)s->data + 4);
                doc_pair(d, "Specification", "%u.%u", byte(s, 8), byte(s, 9));
                string_pair(d, s, 0x12, "Description");
            }

            break;
        default:
            decode_hex(s, d);
            break;
    }
}
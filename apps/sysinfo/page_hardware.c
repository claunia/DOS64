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
 * @file page_hardware.c
 * @brief SYSINFO's pages of devices: storage, video, sound, network, ports, and the keyboard and mouse.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <dos64.h>
#include <ioctl.h>

#include "edid.h"
#include "identity.h"
#include "sysinfo.h"

/** The PCI functions of class @p class_code, named, under a heading. */
static void pci_class(doc *d, uint8_t class_code, const char *heading)
{
    dos64_pci_function f;
    bool               any = false;

    for(unsigned i = 0; dos64_get_pci_function(i, &f) >= 0; i++)
    {
        if(f.class_code != class_code) continue;

        if(!any)
        {
            doc_heading(d, heading);
            doc_table(d, "Address\tController");
            any = true;
        }

        const char *vendor = sysinfo_names ? ids_pci_vendor(sysinfo_names, f.vendor_id) : NULL;
        const char *device = sysinfo_names ? ids_pci_device(sysinfo_names, f.vendor_id, f.device_id) : NULL;

        doc_row(d, "%02X:%02X.%u\t%s%s%s (%04X:%04X)", f.bus, f.device, f.function, vendor ? vendor : "",
                vendor && device ? " " : "",
                device   ? device
                : vendor ? ""
                         : "Unknown",
                f.vendor_id, f.device_id);
    }
}

// ----- Storage

static const char *disk_kind(uint8_t kind)
{
    switch(kind)
    {
        case DOS64_DRIVE_FLOPPY:
            return "Diskette drive";
        case DOS64_DRIVE_FIXED:
            return "Disk";
        case DOS64_DRIVE_CDROM:
            return "CD/DVD drive";
        case DOS64_DRIVE_RAM:
            return "RAM disk";
        default:
            return "Other";
    }
}

void page_storage(doc *d)
{
    dos64_disk_identity *id     = malloc(sizeof(dos64_disk_identity));
    dos64_disk_smart    *health = malloc(sizeof(dos64_disk_smart));
    char                 size[32], model[64];
    unsigned             count = 0;

    doc_heading(d, "Disks");
    doc_table(d, "Disk\tType\t>Size\tModel");

    for(unsigned n = 0; n < 32; n++)
    {
        dos64_disk_info info;

        if(dos64_ioctl(DOS64_DISK_FIRST + n, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0) break;

        model[0] = '\0';

        if(id && dos64_ioctl(DOS64_DISK_FIRST + n, DOS64_IOCTL_IDENTIFY, (uint64_t)id) >= 0)
            identity_model(id->kind, id->identify, model, sizeof(model));

        doc_row(d, "%s\t%s%s\t%s\t%s", info.name, disk_kind(info.kind), info.removable ? ", removable" : "",
                info.media_present ? sysinfo_size(info.sectors * info.sector_size, size, sizeof(size)) : "No media",
                model[0] ? model : "-");
        count++;
    }

    for(unsigned n = 0; n < count; n++)
    {
        dos64_disk_info info;

        if(dos64_ioctl(DOS64_DISK_FIRST + n, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0) break;

        char heading[64];

        snprintf(heading, sizeof(heading), "%s, %s", info.name, disk_kind(info.kind));
        doc_heading(d, heading);

        if(info.media_present)
            doc_pair(d, "Size", "%s, %llu sectors of %u bytes", sysinfo_size(info.sectors * info.sector_size, size, 32),
                     (unsigned long long)info.sectors, info.sector_size);
        else
            doc_pair(d, "Media", "None in the drive");

        doc_pair(d, "Removable", "%s", info.removable ? "Yes" : "No");
        doc_pair(d, "Read only", "%s", info.read_only ? "Yes" : "No");

        if(!id || dos64_ioctl(DOS64_DISK_FIRST + n, DOS64_IOCTL_IDENTIFY, (uint64_t)id) < 0)
        {
            doc_pair(d, "Identity", "The device tells none");
            continue;
        }

        // The health, read from the device now, when it has SMART.
        bool smart = health && dos64_ioctl(DOS64_DISK_FIRST + n, DOS64_IOCTL_SMART, (uint64_t)health) >= 0;

        identity_decode(d, id->kind, id->identify, smart ? health->data : NULL,
                        smart && health->thresholds_valid ? health->thresholds : NULL);
    }

    // Which drives are on which disk.
    doc_heading(d, "Partitions with drive letters");
    doc_table(d, "Drive\tDevice\tPartition\tType\t>Start\t>Size");

    for(int drive = 1; drive <= 26; drive++)
    {
        dos64_disk_info info;

        if(dos64_ioctl(drive, DOS64_IOCTL_DISK_INFO, (uint64_t)&info) < 0) continue;

        char type[16] = "-";

        if(info.partition_number)
            snprintf(type, sizeof(type), info.partition_type == 0xEE ? "GPT" : "%02X", info.partition_type);

        doc_row(d, "%c:\t%s\t%u\t%s\t%llu\t%s", 'A' + drive - 1, info.name, info.partition_number, type,
                (unsigned long long)info.first_sector, sysinfo_size(info.sectors * info.sector_size, size, 32));
    }

    pci_class(d, 0x01, "Storage controllers");
    free(id);
    free(health);
}

// ----- Video

/** The display, as its EDID describes it, which the firmware's GOP gave DOS64. */
static void display(doc *d)
{
    uint8_t   edid[1024];
    int64_t   size = dos64_video_edid(edid, sizeof(edid));
    edid_info info;

    doc_heading(d, "Display");

    if(size <= 0)
    {
        doc_pair(d, "EDID", "None: the firmware gives none");
        return;
    }

    if(!edid_parse(edid, (size_t)(size < (int64_t)sizeof(edid) ? size : (int64_t)sizeof(edid)), &info))
    {
        doc_pair(d, "EDID", "%lld bytes, not an EDID", (long long)size);
        return;
    }

    if(info.name[0]) doc_pair(d, "Name", "%s", info.name);

    doc_pair(d, "Maker", "%s, product %04Xh", info.maker, info.product);

    if(info.serial_text[0])
        doc_pair(d, "Serial number", "%s", info.serial_text);
    else if(info.serial)
        doc_pair(d, "Serial number", "%u", info.serial);

    if(info.model_year)
        doc_pair(d, "Model year", "%u", info.year);
    else if(info.week)
        doc_pair(d, "Made", "week %u of %u", info.week, info.year);
    else
        doc_pair(d, "Made", "%u", info.year);

    doc_pair(d, "Input", "%s", info.digital ? "Digital" : "Analogue");

    if(info.width_cm && info.height_cm) doc_pair(d, "Size", "%u x %u cm", info.width_cm, info.height_cm);

    if(info.width)
        doc_pair(d, "Preferred mode", "%u x %u at %u.%02u Hz, %u.%03u MHz", info.width, info.height,
                 info.refresh_centihz / 100, info.refresh_centihz % 100, info.clock_khz / 1000, info.clock_khz % 1000);

    doc_pair(d, "EDID", "Version %u.%u, %lld bytes, %u extension%s%s", info.version, info.revision, (long long)size,
             info.extensions, info.extensions == 1 ? "" : "s", info.checksum_ok ? "" : ", checksum wrong");
}

void page_video(doc *d)
{
    dos64_video_mode mode;

    doc_heading(d, "Current mode");

    if(dos64_video_get_mode(&mode) >= 0)
    {
        doc_pair(d, "Mode", "%Xh, %s", mode.number, mode.graphics ? "graphics" : "text");
        doc_pair(d, "Size", mode.graphics ? "%u x %u pixels" : "%u columns, %u rows", mode.width, mode.height);
        doc_pair(d, "Cells", "%u x %u, font %u lines high", mode.columns, mode.rows, mode.font_height);
        doc_pair(d, "Colours", "%u", mode.colours);
        doc_pair(d, "Pages", "%u", mode.pages);
        doc_pair(d, "Native", "%s", mode.native ? "Yes, the display's own" : "No, scaled onto the display");
    }

    doc_heading(d, "Modes");
    doc_table(d, "Mode\tKind\tSize\t>Colours\tCells\tNative");

    for(int64_t m = dos64_video_next_mode(-1); m >= 0; m = dos64_video_next_mode(m))
    {
        dos64_video_mode info;

        if(dos64_video_mode_info((unsigned)m, &info) < 0) continue;

        doc_row(d, "%Xh\t%s\t%ux%u\t%u\t%ux%u\t%s", info.number, info.graphics ? "Graphics" : "Text", info.width,
                info.height, info.colours, info.columns, info.rows, info.native ? "Yes" : "");
    }

    display(d);
    pci_class(d, 0x03, "Display controllers");
}

// ----- Sound

void page_sound(doc *d)
{
    static const char *const controls[] = {"Master", "PCM", "Line", "Microphone", "CD"};
    dos64_audio_device_info  info;
    int64_t                  output = dos64_audio_get_default(DOS64_AUDIO_DEFAULT_OUTPUT);
    int64_t                  input  = dos64_audio_get_default(DOS64_AUDIO_DEFAULT_INPUT);
    unsigned                 count  = 0;

    for(unsigned i = 0; dos64_audio_info(i, &info) >= 0; i++, count++)
    {
        char heading[96], list[96] = "";

        snprintf(heading, sizeof(heading), "Device %u: %s", i, info.name);
        doc_heading(d, heading);
        doc_pair(d, "Rate", "%u Hz", info.rate);
        doc_pair(d, "Records", "%s", info.input ? "Yes" : "No");

        for(unsigned c = 0; c < 5; c++)
            if(info.volumes >> c & 1)
            {
                int64_t v = dos64_audio_get_volume(i, c);

                snprintf(list + strlen(list), sizeof(list) - strlen(list), "%s%s %lld/%lld", list[0] ? ", " : "",
                         controls[c], (long long)(v >= 0 ? v & 0xFF : 0), (long long)(v >= 0 ? (v >> 8) & 0xFF : 0));
            }

        if(list[0]) doc_pair(d, "Volumes", "%s", list);

        doc_pair(d, "Streams open", "%u", info.streams);
        doc_pair(d, "Default", "%s%s%s", output == (int64_t)i ? "Plays" : "",
                 output == (int64_t)i && input == (int64_t)i ? ", " : "",
                 input == (int64_t)i    ? "Records"
                 : output != (int64_t)i ? "No"
                                        : "");
    }

    if(!count)
    {
        doc_heading(d, "Sound");
        doc_text(d, "No sound device is driven: INSTALLHW finds the driver a card needs.");
    }

    pci_class(d, 0x04, "Multimedia controllers");
}

// ----- Network

static void ip(char *out, uint32_t address)
{
    // The first byte of the address is the high one, as the network stack keeps it.
    snprintf(out, 16, "%u.%u.%u.%u", address >> 24, (address >> 16) & 0xFF, (address >> 8) & 0xFF, address & 0xFF);
}

void page_network(doc *d)
{
    dos64_net_interface n     = {.size = sizeof(n)};
    unsigned            count = 0;
    char                a[16], b[16];

    for(unsigned i = 0; dos64_net_interface_info(i, &n) >= 0; i++, count++, n.size = sizeof(n))
    {
        char heading[48];

        snprintf(heading, sizeof(heading), "%s (%s)", n.name, n.driver);
        doc_heading(d, heading);
        doc_pair(d, "Hardware address", "%02X-%02X-%02X-%02X-%02X-%02X", n.mac[0], n.mac[1], n.mac[2], n.mac[3],
                 n.mac[4], n.mac[5]);
        doc_pair(d, "Link", "%s", n.link ? "Up" : "Down");
        doc_pair(d, "MTU", "%u", n.mtu);

        if(n.address)
        {
            ip(a, n.address);
            ip(b, n.netmask);
            doc_pair(d, "Address", "%s, mask %s%s", a, b, n.dhcp ? ", from DHCP" : "");
        }
        else
            doc_pair(d, "Address", "None");

        if(n.router)
        {
            ip(a, n.router);
            doc_pair(d, "Router", "%s", a);
        }

        for(int k = 0; k < 3 && n.dns[k]; k++)
        {
            ip(a, n.dns[k]);
            doc_pair(d, "Name server", "%s", a);
        }

        if(n.host_name[0]) doc_pair(d, "Host name", "%s", n.host_name);

        if(n.domain[0]) doc_pair(d, "Domain", "%s", n.domain);

        doc_pair(d, "Received", "%llu packets, %llu bytes, %llu dropped", (unsigned long long)n.rx_packets,
                 (unsigned long long)n.rx_bytes, (unsigned long long)n.rx_dropped);
        doc_pair(d, "Sent", "%llu packets, %llu bytes, %llu errors", (unsigned long long)n.tx_packets,
                 (unsigned long long)n.tx_bytes, (unsigned long long)n.tx_errors);
    }

    if(!count)
    {
        doc_heading(d, "Network");
        doc_text(d, "No network card is driven: INSTALLHW finds the driver a card needs, and NET.CFG sets it up.");
    }

    pci_class(d, 0x02, "Network controllers");
}

// ----- Ports

void page_ports(doc *d)
{
    static const char   parities[] = "NOEMS";
    dos64_port_settings p;

    doc_heading(d, "Serial ports");
    doc_table(d, "Port\tAddress\tIRQ\tSettings\tFlow\tLine status");

    for(unsigned i = 0; i < 4; i++)
    {
        if(dos64_port_get(DOS64_PORT_COM1 + i, &p) < 0 || !p.present)
        {
            doc_row(d, "COM%u\t-\t-\tNot present\t\t", i + 1);
            continue;
        }

        doc_row(d, "COM%u\t%Xh\t%s%u\t%u,%c,%u,%s\t%s%s%s\t%02X", i + 1, p.address, p.irq ? "" : "polled ", p.irq,
                p.baud, p.parity < 5 ? parities[p.parity] : '?', p.data_bits,
                p.stop_halves == 2   ? "1"
                : p.stop_halves == 3 ? "1.5"
                                     : "2",
                p.flow & DOS64_FLOW_XON ? "XON " : "", p.flow & DOS64_FLOW_OCTS ? "CTS " : "", p.flow ? "" : "None",
                p.status);
    }

    doc_heading(d, "Parallel ports");
    doc_table(d, "Port\tAddress\tStatus");

    for(unsigned i = 0; i < 3; i++)
    {
        if(dos64_port_get(DOS64_PORT_LPT1 + i, &p) < 0 || !p.present)
        {
            doc_row(d, "LPT%u\t-\tNot present", i + 1);
            continue;
        }

        doc_row(d, "LPT%u\t%Xh\t%s%s%s%s", i + 1, p.address,
                p.status & DOS64_PRINTER_SELECTED ? "Selected" : "Not selected",
                p.status & DOS64_PRINTER_PAPER_OUT ? ", paper out" : "",
                p.status & DOS64_PRINTER_IO_ERROR ? ", error" : "",
                p.status & DOS64_PRINTER_NOT_BUSY ? ", ready" : ", busy");
    }
}

// ----- Keyboard and mouse

void page_input(doc *d)
{
    int64_t            state = dos64_keyboard_state(-1);
    int64_t            rates = dos64_keyboard_typematic(0, 0);
    dos64_mouse_status mouse;

    doc_heading(d, "Keyboard");

    if(state >= 0)
        doc_pair(d, "Locks", "Num Lock %s, Caps Lock %s, Scroll Lock %s, Insert %s",
                 state & DOS64_KEY_NUM_LOCK ? "on" : "off", state & DOS64_KEY_CAPS_LOCK ? "on" : "off",
                 state & DOS64_KEY_SCROLL_LOCK ? "on" : "off", state & DOS64_KEY_INSERT ? "on" : "off");

    if(rates >= 0)
        doc_pair(d, "Repeat", "rate %lld, delay %lld (as MODE CON sets them)", (long long)(rates & 0xFF),
                 (long long)(rates >> 8));

    const char *layout = getenv("KEYB");

    if(layout) doc_pair(d, "Layout", "%s", layout);

    doc_heading(d, "Mouse");

    if(dos64_mouse_get_status(&mouse) >= 0)
        doc_pair(d, "Pointer", "At %d, %d, buttons %X", mouse.x, mouse.y, mouse.buttons);
    else
        doc_pair(d, "Pointer", "No mouse");

    // The devices that give input: ACPI's PS/2 ports, and USB's HID devices.
    dos64_acpi_device_info acpi;

    doc_heading(d, "Input devices");
    doc_table(d, "Device\tWhere");

    for(unsigned i = 0; dos64_get_acpi_device(i, &acpi) >= 0; i++)
        if(!strcmp(acpi.hid, "PNP0303") || !strcmp(acpi.hid, "PNP030B"))
            doc_row(d, "PS/2 keyboard\t%s", acpi.path);
        else if(!strcmp(acpi.hid, "PNP0F03") || !strcmp(acpi.hid, "PNP0F13"))
            doc_row(d, "PS/2 mouse\t%s", acpi.path);

    dos64_usb_device_info usb;

    for(unsigned i = 0; dos64_get_usb_device(i, &usb) >= 0; i++)
        for(unsigned k = 0; k < usb.interface_count && k < DOS64_USB_INTERFACES; k++)
            if(usb.interfaces[k].interface_class == 3)
            {
                const char *product =
                    sysinfo_names ? ids_usb_product(sysinfo_names, usb.vendor_id, usb.product_id) : NULL;

                doc_row(d, "USB %s (%s)\t%s",
                        usb.interfaces[k].protocol == 1   ? "keyboard"
                        : usb.interfaces[k].protocol == 2 ? "mouse"
                                                          : "HID device",
                        product ? product : "unnamed", usb.location);
            }
}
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
 * @file hwinfo.c
 * @brief The machine's hardware for programs: the PCI functions, the USB devices and ACPI's devices (D174), and the
 * SMBIOS and ACPI tables (D200).
 *
 * What INSTALLHW needs to find the drivers that fit the machine, and SYSINFO to tell all about it, as MEM's system
 * calls give what is in memory.
 */

#include <base/string.h>
#include <dos64/driver.h>
#include <dos64/syscalls.h>

#include "acpi/acpi.h"
#include "acpi/aml.h"
#include "bus/pci.h"
#include "core/hwinfo.h"
#include "core/kernel.h"
#include "core/syscall.h"
#include "mm/kheap.h"
#include "usb/core.h"

static int64_t sys_pci_function(syscall_frame *frame)
{
    dos64_pci_info info;

    if(SYSCALL_ARG0(frame) > UINT32_MAX || dos64k_pci_get((uint32_t)SYSCALL_ARG0(frame), &info) < 0)
        return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    dos64_pci_function out = {
        .segment             = info.segment,
        .bus                 = info.bus,
        .device              = info.device,
        .function            = info.function,
        .class_code          = info.class_code,
        .subclass            = info.subclass,
        .prog_if             = info.prog_if,
        .vendor_id           = info.vendor_id,
        .device_id           = info.device_id,
        .subsystem_vendor_id = info.subsystem_vendor_id,
        .subsystem_id        = info.subsystem_id,
        .revision            = info.revision,
        .claimed             = info.claimed,
    };

    return user_write((void *)SYSCALL_ARG1(frame), &out, sizeof(out));
}

static int64_t sys_usb_device(syscall_frame *frame)
{
    dos64_usb_device_info info;

    if(SYSCALL_ARG0(frame) > UINT32_MAX || !usb_describe((uint32_t)SYSCALL_ARG0(frame), &info))
        return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    return user_write((void *)SYSCALL_ARG1(frame), &info, sizeof(info));
}

/** Writes @p node's full name, as \\_SB.PCI0.LPCB, into @p out. */
static void node_path(const aml_node *node, char *out, size_t size)
{
    const aml_node *chain[16];
    unsigned        depth = 0;
    size_t          used  = 0;

    for(const aml_node *n = node; n && n->parent && depth < 16; n = n->parent) chain[depth++] = n;

    if(size) out[used++] = '\\';

    while(depth--)
    {
        if(used + 6 >= size) break;

        if(used > 1) out[used++] = '.';

        for(int c = 0; c < 4; c++)
        {
            char ch = (char)(chain[depth]->name >> (8 * c));

            // Trailing underscores pad the names, as _SB_ is _SB.
            if(ch == '_' && c > 0)
            {
                bool rest = true;

                for(int k = c; k < 4; k++) rest = rest && (char)(chain[depth]->name >> (8 * k)) == '_';

                if(rest) break;
            }

            out[used++] = ch;
        }
    }

    out[used < size ? used : size - 1] = '\0';
}

/** The identifiers of @p value, an integer EISA ID, a string or a package of them, into @p ids: their count. */
static uint32_t identifiers(const aml_object *value, char ids[][16], uint32_t max)
{
    uint32_t count = 0;

    if(!value) return 0;

    if(value->type == AML_PACKAGE)
    {
        for(uint32_t i = 0; i < value->package.count && count < max; i++)
            if(aml_id_string(value->package.items[i], ids[count], 16)) count++;
    }
    else if(max && aml_id_string(value, ids[0], 16))
        count = 1;

    return count;
}

static int64_t sys_acpi_device(syscall_frame *frame)
{
    aml_namespace *ns    = acpi_namespace();
    uint64_t       index = SYSCALL_ARG0(frame);

    if(!ns) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    for(aml_node *n = aml_next_node(aml_root(ns)); n; n = aml_next_node(n))
    {
        if(n->alias || aml_node_type(n) != AML_DEVICE || !aml_find(ns, n, "_HID")) continue;

        if(index--) continue;

        dos64_acpi_device_info out;
        aml_object            *value;
        char                   hid[1][16];

        base_memset(&out, 0, sizeof(out));
        node_path(n, out.path, sizeof(out.path));

        if(aml_evaluate(ns, n, "_HID", NULL, 0, &value) == AML_OK)
        {
            if(identifiers(value, hid, 1)) base_strlcpy(out.hid, hid[0], sizeof(out.hid));

            aml_unref(ns, value);
        }

        if(aml_find(ns, n, "_CID") && aml_evaluate(ns, n, "_CID", NULL, 0, &value) == AML_OK)
        {
            out.cid_count = identifiers(value, out.cids, DOS64_ACPI_CIDS);
            aml_unref(ns, value);
        }

        out.status = aml_device_status(ns, n);
        return user_write((void *)SYSCALL_ARG1(frame), &out, sizeof(out));
    }

    return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);
}

/** Copies @p length bytes of firmware memory at @p physical to the program, as many as @p size allows. */
static int64_t copy_out(void *to, uint64_t size, uint64_t physical, uint64_t length)
{
    uint64_t n = length < size ? length : size;

    if(!to || !n) return 0;

    const void *from = acpi_map_memory(physical, n);

    return from ? user_write(to, from, n) : SYSCALL_ERROR(DOS64_E_INVALID_DATA);
}

static uint16_t get16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }

static int64_t sys_smbios(syscall_frame *frame)
{
    dos64_smbios_info info;
    const uint8_t    *entry = NULL;

    base_memset(&info, 0, sizeof(info));

    // SMBIOS 3's 64-bit entry point, "_SM3_", or the 32-bit one, "_SM_".
    if(boot_info->smbios3 && (entry = acpi_map_memory(boot_info->smbios3, 24)) && !base_memcmp(entry, "_SM3_", 5))
    {
        info.major         = entry[7];
        info.minor         = entry[8];
        info.revision      = entry[9];
        info.entry_length  = entry[6] < 32 ? entry[6] : 32;
        info.table_length  = get32(entry + 12);
        info.table_address = get32(entry + 16) | (uint64_t)get32(entry + 20) << 32;
    }
    else if(boot_info->smbios && (entry = acpi_map_memory(boot_info->smbios, 31)) && !base_memcmp(entry, "_SM_", 4))
    {
        info.major         = entry[6];
        info.minor         = entry[7];
        info.entry_length  = entry[5] < 32 ? entry[5] : 32;
        info.table_length  = get16(entry + 0x16);
        info.table_address = get32(entry + 0x18);
        info.structures    = get16(entry + 0x1C);
    }
    else
        return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    base_memcpy(info.entry, entry, info.entry_length);

    int64_t status = user_write((void *)SYSCALL_ARG0(frame), &info, sizeof(info));

    if(status >= 0)
        status = copy_out((void *)SYSCALL_ARG1(frame), SYSCALL_ARG2(frame), info.table_address, info.table_length);

    return status < 0 ? status : info.table_length;
}

static int64_t sys_acpi_table(syscall_frame *frame)
{
    uint64_t       address = SYSCALL_ARG0(frame) > UINT32_MAX ? 0 : acpi_table_address((uint32_t)SYSCALL_ARG0(frame));
    const uint8_t *head;

    if(!address || !(head = acpi_map_memory(address, 8))) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    dos64_acpi_table_info info;

    base_memcpy(info.signature, head, 4);
    info.length  = get32(head + 4);
    info.address = address;

    int64_t status = user_write((void *)SYSCALL_ARG1(frame), &info, sizeof(info));

    if(status >= 0) status = copy_out((void *)SYSCALL_ARG2(frame), SYSCALL_ARG3(frame), address, info.length);

    return status < 0 ? status : info.length;
}

static int64_t sys_pci_config(syscall_frame *frame)
{
    const pci_device *d = SYSCALL_ARG0(frame) > UINT32_MAX ? NULL : pci_get((uint32_t)SYSCALL_ARG0(frame));

    if(!d) return SYSCALL_ERROR(DOS64_E_NO_MORE_FILES);

    dos64_pci_config *out = kmalloc(sizeof(dos64_pci_config));

    if(!out) return SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    base_memset(out, 0, sizeof(*out));
    out->config_size = pci_has_extended(d) ? 4096 : 256;

    for(uint32_t at = 0; at < out->config_size; at += 4)
    {
        uint32_t value = pci_read32(d, (uint16_t)at);

        base_memcpy(out->config + at, &value, 4);
    }

    for(uint32_t b = 0; b < 6; b++)
    {
        pci_bar bar;

        if(!pci_cached_bar((uint32_t)SYSCALL_ARG0(frame), b, &bar)) continue;

        out->bars[b] =
            (dos64_pci_bar){.address = bar.address, .size = bar.size, .io = bar.io, .prefetchable = bar.prefetchable};
    }

    int64_t status = user_write((void *)SYSCALL_ARG1(frame), out, sizeof(*out));

    kfree(out);
    return status;
}

void hwinfo_syscalls_init(void)
{
    syscall_register(DOS64_SYS_PCI_FUNCTION, sys_pci_function);
    syscall_register(DOS64_SYS_USB_DEVICE, sys_usb_device);
    syscall_register(DOS64_SYS_ACPI_DEVICE, sys_acpi_device);
    syscall_register(DOS64_SYS_SMBIOS, sys_smbios);
    syscall_register(DOS64_SYS_ACPI_TABLE, sys_acpi_table);
    syscall_register(DOS64_SYS_PCI_CONFIG, sys_pci_config);
}
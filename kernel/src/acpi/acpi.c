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
 * @file acpi.c
 * @brief ACPI table discovery.
 */

#include <base/string.h>

#include "acpi/acpi.h"
#include "core/kernel.h"
#include "core/log.h"
#include "mm/vmm.h"

typedef struct __attribute__((packed))
{
    char     signature[8];
    uint8_t  checksum;
    char     oem_id[6];
    uint8_t  revision;
    uint32_t rsdt_address;
    uint32_t length;
    uint64_t xsdt_address;
    uint8_t  extended_checksum;
    uint8_t  reserved[3];
} rsdp;

acpi_tables acpi_info;

static const acpi_header *root;
static bool               root_is_xsdt;
static uint64_t           root_address;  ///< The root table's physical address.
static uint64_t           facs_address;  ///< The FACS's, from the FADT, or 0.

/** Returns a readable address for ACPI memory: the direct map when it covers it, a device mapping otherwise. */
static const void *map(uint64_t physical, uint64_t length)
{
    if(physical + length <= boot_info->direct_map_size) return phys_to_virt(physical);

    return vmm_map_device(physical, length, 0);
}

static bool checksum_ok(const void *data, uint32_t length)
{
    const uint8_t *p   = data;
    uint8_t        sum = 0;

    for(uint32_t i = 0; i < length; i++) sum += p[i];

    return sum == 0;
}

const acpi_header *acpi_map_table(uint64_t physical)
{
    const acpi_header *header = map(physical, sizeof(acpi_header));

    if(!header || header->length < sizeof(acpi_header)) return NULL;

    header = map(physical, header->length);

    return header && checksum_ok(header, header->length) ? header : NULL;
}

const void *acpi_map_memory(uint64_t physical, uint64_t length) { return map(physical, length); }

uint64_t acpi_table_address(uint32_t index)
{
    if(!root) return 0;

    uint32_t entry_size = root_is_xsdt ? 8 : 4;
    uint32_t entries    = (root->length - sizeof(acpi_header)) / entry_size;

    if(index == 0) return root_address;

    if(index <= entries)
    {
        uint64_t physical = 0;

        base_memcpy(&physical, (const uint8_t *)(root + 1) + (index - 1) * entry_size, entry_size);
        return physical;
    }

    // Then the DSDT and the FACS, which the FADT names, those of them there are.
    uint64_t after[2] = {acpi_info.dsdt_address, facs_address};

    index -= entries + 1;

    for(int i = 0; i < 2; i++)
        if(after[i] && index-- == 0) return after[i];

    return 0;
}

const acpi_header *acpi_find_table(const char signature[4], uint32_t index)
{
    if(!root) return NULL;

    uint32_t       entry_size = root_is_xsdt ? 8 : 4;
    uint32_t       entries    = (root->length - sizeof(acpi_header)) / entry_size;
    const uint8_t *list       = (const uint8_t *)(root + 1);

    for(uint32_t i = 0; i < entries; i++)
    {
        uint64_t physical = 0;

        base_memcpy(&physical, list + i * entry_size, entry_size);

        const acpi_header *table = acpi_map_table(physical);

        if(table && !base_memcmp(table->signature, signature, 4) && index-- == 0) return table;
    }

    return NULL;
}

static void parse_madt(const acpi_header *madt)
{
    const uint8_t *p   = (const uint8_t *)madt + sizeof(acpi_header);
    const uint8_t *end = (const uint8_t *)madt + madt->length;
    uint32_t       lapic, flags;

    base_memcpy(&lapic, p, 4);
    base_memcpy(&flags, p + 4, 4);
    acpi_info.lapic_address = lapic;
    acpi_info.has_8259      = flags & 1;

    for(p += 8; p + 2 <= end && p[1] >= 2 && p + p[1] <= end; p += p[1])
    {
        switch(p[0])
        {
            case 0:  // Processor local APIC
            {
                uint32_t cpu_flags;

                base_memcpy(&cpu_flags, p + 4, 4);

                if(cpu_flags & 3) acpi_info.cpu_count++;  // Enabled or online capable
                break;
            }
            case 1:  // I/O APIC
                if(acpi_info.ioapic_count < ACPI_MAX_IOAPICS)
                {
                    acpi_ioapic *io = &acpi_info.ioapics[acpi_info.ioapic_count++];

                    io->id = p[2];
                    base_memcpy(&io->address, p + 4, 4);
                    base_memcpy(&io->gsi_base, p + 8, 4);
                }
                break;
            case 2:                                                             // Interrupt source override
                if(acpi_info.override_count < ACPI_MAX_OVERRIDES && p[2] == 0)  // ISA bus
                {
                    acpi_override *o = &acpi_info.overrides[acpi_info.override_count++];

                    o->irq = p[3];
                    base_memcpy(&o->gsi, p + 4, 4);
                    base_memcpy(&o->flags, p + 8, 2);
                }
                break;
            case 5:  // 64-bit local APIC address override
                base_memcpy(&acpi_info.lapic_address, p + 4, 8);
                break;
            default:
                break;
        }
    }

    acpi_info.has_madt = true;
}

static void parse_fadt(const acpi_header *fadt)
{
    const uint8_t *p = (const uint8_t *)fadt;

    acpi_info.has_fadt = true;

    if(fadt->length >= 44)
    {
        uint32_t dsdt;

        base_memcpy(&dsdt, p + 40, 4);
        acpi_info.dsdt_address = dsdt;
    }

    if(fadt->length >= 53)
    {
        base_memcpy(&acpi_info.smi_command, p + 48, 4);
        acpi_info.acpi_enable = p[52];
    }

    if(fadt->length >= 72)
    {
        uint32_t control[2];

        base_memcpy(control, p + 64, 8);
        acpi_info.pm1a_control = (acpi_address){.space = ACPI_SPACE_IO, .bit_width = 16, .address = control[0]};
        acpi_info.pm1b_control = (acpi_address){.space = ACPI_SPACE_IO, .bit_width = 16, .address = control[1]};
    }

    if(fadt->length >= 94)
    {
        uint32_t event[2], gpe[2];

        base_memcpy(event, p + 56, 8);
        base_memcpy(gpe, p + 80, 8);
        acpi_info.pm1a_event       = (acpi_address){.space = ACPI_SPACE_IO, .address = event[0]};
        acpi_info.pm1b_event       = (acpi_address){.space = ACPI_SPACE_IO, .address = event[1]};
        acpi_info.gpe_blocks[0]    = (acpi_address){.space = ACPI_SPACE_IO, .address = gpe[0]};
        acpi_info.gpe_blocks[1]    = (acpi_address){.space = ACPI_SPACE_IO, .address = gpe[1]};
        acpi_info.pm1_event_length = p[88];
        acpi_info.gpe_lengths[0]   = p[92];
        acpi_info.gpe_lengths[1]   = p[93];
    }

    // The 64-bit addresses of ACPI 2.0, when present, take precedence.
    if(fadt->length >= 40)
    {
        uint32_t facs;

        base_memcpy(&facs, p + 36, 4);
        facs_address = facs;
    }

    if(fadt->length >= 140)
    {
        uint64_t facs;

        base_memcpy(&facs, p + 132, 8);

        if(facs) facs_address = facs;
    }

    if(fadt->length >= 148)
    {
        uint64_t dsdt;

        base_memcpy(&dsdt, p + 140, 8);

        if(dsdt) acpi_info.dsdt_address = dsdt;
    }

    if(fadt->length >= 196)
    {
        acpi_address control;

        base_memcpy(&control, p + 172, sizeof(control));

        if(control.address) acpi_info.pm1a_control = control;

        base_memcpy(&control, p + 184, sizeof(control));

        if(control.address) acpi_info.pm1b_control = control;

        base_memcpy(&control, p + 148, sizeof(control));

        if(control.address) acpi_info.pm1a_event = control;

        base_memcpy(&control, p + 160, sizeof(control));

        if(control.address) acpi_info.pm1b_event = control;
    }

    if(fadt->length >= 244)
        for(int i = 0; i < 2; i++)
        {
            acpi_address block;

            base_memcpy(&block, p + 220 + 12 * i, sizeof(block));

            if(block.address) acpi_info.gpe_blocks[i] = block;
        }

    // Offsets from the ACPI specification's FADT layout; later fields exist only in longer tables.
    if(fadt->length > 107)
    {
        acpi_info.day_alarm   = p[106];
        acpi_info.month_alarm = p[107];
    }

    if(fadt->length > 108) acpi_info.century_register = p[108];
    if(fadt->length >= 111) base_memcpy(&acpi_info.boot_flags, p + 109, 2);

    if(fadt->length >= 129)
    {
        uint32_t flags;

        base_memcpy(&flags, p + 112, 4);
        base_memcpy(&acpi_info.reset_register, p + 116, sizeof(acpi_address));
        acpi_info.reset_value        = p[128];
        acpi_info.has_reset_register = (flags & (1U << 10)) && acpi_info.reset_register.address;
    }
}

static void parse_hpet(const acpi_header *hpet)
{
    acpi_address address;

    if(hpet->length < sizeof(acpi_header) + 4 + sizeof(acpi_address)) return;

    base_memcpy(&address, (const uint8_t *)hpet + sizeof(acpi_header) + 4, sizeof(address));

    if(address.space == ACPI_SPACE_MEMORY) acpi_info.hpet_address = address.address;
}

static void parse_mcfg(const acpi_header *mcfg)
{
    const uint8_t *p   = (const uint8_t *)mcfg + sizeof(acpi_header) + 8;
    const uint8_t *end = (const uint8_t *)mcfg + mcfg->length;

    for(; p + 16 <= end && acpi_info.ecam_count < ACPI_MAX_ECAM; p += 16)
    {
        acpi_ecam *e = &acpi_info.ecam[acpi_info.ecam_count++];

        base_memcpy(&e->base, p, 8);
        base_memcpy(&e->segment, p + 8, 2);
        e->bus_start = p[10];
        e->bus_end   = p[11];
    }
}

void acpi_init(void)
{
    if(!boot_info->acpi_rsdp)
    {
        klog("acpi", "no ACPI tables");
        return;
    }

    const rsdp *r = map(boot_info->acpi_rsdp, sizeof(rsdp));

    if(!r || base_memcmp(r->signature, "RSD PTR ", 8) || !checksum_ok(r, 20))
    {
        klog("acpi", "invalid RSDP at %llx", (unsigned long long)boot_info->acpi_rsdp);
        return;
    }

    if(r->revision >= 2 && r->xsdt_address && checksum_ok(r, r->length))
    {
        root         = acpi_map_table(r->xsdt_address);
        root_is_xsdt = root != NULL;
        root_address = r->xsdt_address;
    }

    if(!root)
    {
        root         = acpi_map_table(r->rsdt_address);
        root_address = r->rsdt_address;
    }

    if(!root)
    {
        klog("acpi", "invalid root table");
        return;
    }

    acpi_info.present = true;

    const acpi_header *table;

    if((table = acpi_find_table("APIC", 0))) parse_madt(table);
    if((table = acpi_find_table("FACP", 0))) parse_fadt(table);
    if((table = acpi_find_table("HPET", 0))) parse_hpet(table);
    if((table = acpi_find_table("MCFG", 0))) parse_mcfg(table);

    klog("acpi", "ACPI revision %u, %s, OEM %.6s", r->revision, root_is_xsdt ? "XSDT" : "RSDT", r->oem_id);
    klog("acpi", "%u CPUs, local APIC at %llx, %u I/O APICs, %u overrides%s", acpi_info.cpu_count,
         (unsigned long long)acpi_info.lapic_address, acpi_info.ioapic_count, acpi_info.override_count,
         acpi_info.has_8259 ? ", 8259 PICs present" : "");
    klog("acpi", "HPET at %llx, %u PCI ECAM ranges, reset register %s, boot flags %x",
         (unsigned long long)acpi_info.hpet_address, acpi_info.ecam_count,
         acpi_info.has_reset_register ? "present" : "absent", acpi_info.boot_flags);
}
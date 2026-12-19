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
 * @file ids.h
 * @brief SYSINFO's PCI and USB names, from \DOS64\SYSINFO.IDS, which tools/ids/mkids.py makes from pciids and usbids.
 */

#ifndef DOS64_SYSINFO_IDS_H
#define DOS64_SYSINFO_IDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    /** The database, read whole. */
    typedef struct ids ids;

    /** Reads the database: NULL when it is missing or not one. */
    ids *ids_open(const char *path);
    void ids_close(ids *db);

    /** The PCI database's version, then the USB one's, as "2026.11.25". */
    const char *ids_pci_version(const ids *db);
    const char *ids_usb_version(const ids *db);

    /** The copyright and license notice of the PCI database, or with @p usb the USB one's, kept with their data. */
    const char *ids_notice(const ids *db, bool usb);

    /** Names, or NULL when the database has none; they live as long as the database. */
    const char *ids_pci_vendor(const ids *db, uint16_t vendor);
    const char *ids_pci_device(const ids *db, uint16_t vendor, uint16_t device);
    const char *ids_pci_subsystem(const ids *db, uint16_t vendor, uint16_t device, uint16_t subsystem_vendor,
                                  uint16_t subsystem);

    /** A PCI class's name, its subclass's and its programming interface's, each NULL when it has none. */
    void ids_pci_class(const ids *db, uint8_t class_code, uint8_t subclass, uint8_t prog_if, const char **class_name,
                       const char **subclass_name, const char **interface_name);

    const char *ids_usb_vendor(const ids *db, uint16_t vendor);
    const char *ids_usb_product(const ids *db, uint16_t vendor, uint16_t product);

    /** A USB class's name, its subclass's and its protocol's, each NULL when it has none. */
    void ids_usb_class(const ids *db, uint8_t class_code, uint8_t subclass, uint8_t protocol, const char **class_name,
                       const char **subclass_name, const char **protocol_name);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SYSINFO_IDS_H
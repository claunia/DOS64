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
 * @file identity.h
 * @brief SYSINFO's disks as they say of themselves: ATA and ATAPI IDENTIFY data, ATA SMART, NVMe identify data and
 * health, and SCSI INQUIRY data, decoded into a document.
 */

#ifndef DOS64_SYSINFO_IDENTITY_H
#define DOS64_SYSINFO_IDENTITY_H

#include <stdint.h>

#include "doc.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** The data's kinds, as DOS64_IDENTITY_* numbers them. */
    enum
    {
        IDENTITY_ATA   = 1,
        IDENTITY_ATAPI = 2,
        IDENTITY_NVME  = 3,
        IDENTITY_SCSI  = 4,
    };

    /** The device's model, as its data gives it, into @p out: "" when it has none. */
    void identity_model(int kind, const uint8_t *data, char *out, size_t size);

    /**
     * Writes what the data says into the document: @p identify of @p kind, and when @p smart is not NULL, ATA's SMART
     * data with @p thresholds, or NVMe's SMART / health log.
     */
    void identity_decode(doc *d, int kind, const uint8_t *identify, const uint8_t *smart, const uint8_t *thresholds);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SYSINFO_IDENTITY_H
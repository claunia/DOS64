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
 * @file 3c905chip.c
 * @brief 3C905.SYS: the interrupt causes left enabled, decided from IntStatus, which the host's unit tests compile.
 */

#include "3c905.h"

uint16_t tc905_enables_after(uint16_t status, uint16_t enabled)
{
    if(status & TC905_INT_HOST_ERROR) enabled &= (uint16_t)~TC905_INT_HOST_ERROR;

    return enabled;
}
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
 * @file leaudio.h
 * @brief BTAUDIO.SYS's LE Audio headsets (D386), as btaudio.c sees them: the Bluetooth client's callbacks it hands
 * on, and the housekeeping it runs.
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_LEAUDIO_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_LEAUDIO_H

#include <dos64/driver.h>
#include <stdbool.h>
#include <stdint.h>

/** Sets the client's callbacks of LE Audio, and tries each controller's isochronous channels: from DriverEntry. */
void leaudio_init(dos64_bluetooth_client *client, bool quiet);

/** dos64_bluetooth_client.connected, for the connections LE Audio made: true when it was one of them. */
bool leaudio_connected(uint32_t link, int status);

/** dos64_bluetooth_client.link: LE connections made and gone. */
void leaudio_link(uint32_t link, bool up, uint8_t reason);

/** The housekeeping, every second: the paired LE devices looked at, timeouts, calls again. */
void leaudio_housekeeping(uint64_t now);

/** Whether any LE Audio headset is registered, for the message as the driver loads. */
bool leaudio_any(void);

#endif  // DOS64_DRIVERS_AUDIO_BTAUDIO_LEAUDIO_H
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
 * @file headset.h
 * @brief BTAUDIO.SYS's headsets: the "(headset)" device of the mixer for a headset's voice profile, HSP (D383), and
 * the hooks btaudio.c calls.
 */

#ifndef DOS64_DRIVERS_AUDIO_BTAUDIO_HEADSET_H
#define DOS64_DRIVERS_AUDIO_BTAUDIO_HEADSET_H

#include <dos64/driver.h>
#include <stdbool.h>
#include <stdint.h>

/** Starts the headsets' half: DOS64's gateway record and RFCOMM channel, its timer. 0, or a negated DOS64_E_* code. */
int headset_init(dos64_bluetooth_client *client);

/** A paired audio device's connection is made (@p link): its headset profile looked for. */
void headset_link_up(int controller, const uint8_t address[6], const char *name, uint32_t link);

/** A connection went. */
void headset_link_down(uint32_t link);

/** A device is no longer paired: its headset device unregistered. */
void headset_forget(int controller, const uint8_t address[6]);

/** btaudio.c's channel callbacks, for the headsets' SDP channels: true when the channel was one of theirs. */
bool headset_opened(uint32_t link, uint16_t cid);
bool headset_closed(uint32_t link, uint16_t cid);
bool headset_received(uint32_t link, uint16_t cid, const uint8_t *data, size_t length);

/** A device's button was pressed, its AVRCP PLAY or PAUSE: the headset's button, Space, as HSP's AT+CKPD gives it. */
void headset_button(int controller, const uint8_t address[6]);

/** btaudio.c's: holds the A2DP stream of a device suspended while its headset device has the voice link, or lets it go.
 */
void btaudio_hold(int controller, const uint8_t address[6], bool hold);

#endif  // DOS64_DRIVERS_AUDIO_BTAUDIO_HEADSET_H
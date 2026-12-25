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
 * @file security.h
 * @brief The Bluetooth layer's pairing, encryption and paired devices (D358, D374), as its other files see them.
 */

#ifndef DOS64_DRIVERS_BLUETOOTH_SECURITY_H
#define DOS64_DRIVERS_BLUETOOTH_SECURITY_H

#include <dos64/syscalls.h>

#include "controller.h"
#include "keys.h"

/** Sets the controller up for pairing as it starts, and has the keys read when they are not yet. */
void bt_security_start(controller *c);

/** Whether an event, from the interrupt, is one of pairing's or encryption's, for bt_security_event(). */
bool bt_security_wants(const uint8_t *event, size_t length);

/** Takes a pairing's or encryption's event, from deferred work. */
void bt_security_event(controller *c, const uint8_t *event, size_t length);

/** A connection made: a paired device's is encrypted with its keys. From deferred work. */
void bt_security_link_up(uint32_t link);

/** A connection gone, for @p reason. From deferred work. */
void bt_security_link_down(uint32_t link, uint8_t reason);

/** The flags DOS64_SYS_BLUETOOTH_DEVICES adds to a device heard: paired, connected, encrypted. */
uint16_t bt_security_flags(controller *c, const bt_device *device);

/**
 * A device heard that is paired and gave its identity address: that address, in HCI's order, and whether it is random.
 * A device that changes its address is known by its identity, as it was paired and as BLUETOOTH.INI keeps it. False
 * when it has none.
 */
bool bt_security_identity(controller *c, const bt_device *device, uint8_t address[6], bool *random);

/**
 * The devices paired with the controller that @p heard does not hold, as DOS64_SYS_BLUETOOTH_DEVICES gives them: at
 * most @p max of them into @p out, and their count.
 */
int bt_security_unheard(controller *c, const bt_table *heard, dos64_bluetooth_device *out, int max);

/**
 * The bonds of every controller, kept by this file: their count in @p count, and in @p changed, when not NULL, a number
 * that changes whenever they do. Valid until the next call that pairs or forgets; from deferred work and system calls.
 */
const bt_bond *bt_security_bonds(int *count, uint32_t *changed);

/** The bond of a device with controller @p c, found as bond_of() finds it: false when it is not paired. */
bool bt_security_bond(const controller *c, const uint8_t address[6], bt_bond *out);

/**
 * Keeps the battery level, 0 to 100 %, that a paired device told over a connection from @p address, its own or one its
 * IRK resolves, until DOS64 restarts or the device is forgotten. A device not paired, or a level above 100, is passed
 * over. From deferred work.
 */
void bt_security_set_battery(const controller *c, const uint8_t address[6], uint8_t level);

/** The last battery level a device paired with @p c told, into @p level: false when it told none. */
bool bt_security_battery(const controller *c, const uint8_t address[6], uint8_t *level);

/** Whether a pairing goes on over the connection @p link. */
bool bt_security_pairing_on(uint32_t link);

/** Whether a connection is encrypted. */
bool bt_security_encrypted(uint32_t link);

/**
 * Gives a paired device the name and kind it lacks, as a device paired with no scan before has none: what the device
 * told once connected (its remote name, its GATT Device Name, its class of device, its HID record or appearance). A
 * name or kind it has already is kept. Either may be NULL or DOS64_BLUETOOTH_KIND_UNKNOWN.
 */
void bt_security_describe(const controller *c, const uint8_t address[6], const char *name, uint8_t kind);

/** Reads BLUETOOTH.INI if it was not read yet, at a system call's start or another safe point. */
void bt_security_load(void);

/** Registers the pairing's system calls and SMP's fixed channel. */
void bt_security_init(void);

#endif  // DOS64_DRIVERS_BLUETOOTH_SECURITY_H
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
 * @file btintel.c
 * @brief BTINTEL.SYS: the setup of Intel's USB Bluetooth controllers of the TLV generation, such as the AX210's, which
 * load their firmware from linux-firmware's ibt-* files before they answer the standard commands (D377).
 *
 * A setup of the kernel's Bluetooth layer, run for each controller of its IDs before the layer starts it: Intel Read
 * Version's TLVs tell whether it runs its bootloader and name its files; in the bootloader, the .sfi goes through
 * Secure Send on the bulk endpoint, the controller tells it took it, Intel Reset boots the firmware at the address the
 * file gives, and once it has booted the .ddc's settings are written. Written from FreeBSD's iwmbtfw
 * (usr.sbin/bluetooth/iwmbtfw, BSD-2-Clause, Vladimir Kondratyev and Future Crew LLC), whose order of commands and
 * timeouts it follows; fw.c reads the files.
 */

#include <dos64/driver.h>
#include <dos64/hwids.h>
#include <dos64/syscalls.h>
#include <drvargs/drvargs.h>

#include "fw.h"

#define COMMAND_TIMEOUT 2000  ///< Milliseconds for a command's Command Complete.
#define LOADED_TIMEOUT  5000  ///< For the controller to tell it took the firmware.
#define BOOT_TIMEOUT    5000  ///< For the firmware to boot after Intel Reset.
#define FIRMWARE_MAX    (4u << 20)

/// The controllers of the TLV generation, by their USB IDs, as FreeBSD's ng_ubt_intel lists them.
static const dos64_bluetooth_id ids[] = {
    {0x8087, 0x0032}, // Wi-Fi 6E AX210 and AX211.
    {0x8087, 0x0033}, // Wi-Fi 6E AX211 of the 12th generation's chipsets.
    {0x8087, 0x0035}, // Wi-Fi 7 BE200 and its kin.
    {0x8087, 0x0036}, // Wi-Fi 7 BE201 and its kin.
};

/// The IDs go in the .SYS for INSTALLHW and CONFIGURE (D175).
DOS64_DRIVER_HWIDS(DOS64_HWIDS_USB_ID, ids);

static bool quiet;
static bool reload;  ///< /RELOAD: a controller running a firmware is reset to its bootloader, once, to load the file's.

typedef struct
{
    dos64_bluetooth_hci *hci;
    const char          *name;
    uint32_t             fragments;
} sending;

/** Sends a command and checks its status: 0, or a negated DOS64_E_* code. */
static int command(dos64_bluetooth_hci *hci, const char *name, uint32_t flags, uint16_t opcode, const void *parameters,
                   uint8_t length, uint8_t *reply, size_t size)
{
    uint8_t status[1];
    int     r = dos64k_bluetooth_hci_command(hci, flags, opcode, parameters, length, reply ? reply : status,
                                             reply ? size : sizeof(status), COMMAND_TIMEOUT);

    if(r < 0)
    {
        dos64k_log("BTINTEL.SYS: %s: command %04x had no answer (error %d)", name, opcode, -r);
        return r;
    }

    uint8_t answer = reply ? reply[0] : status[0];

    if(answer)
    {
        dos64k_log("BTINTEL.SYS: %s: command %04x failed: error %02x", name, opcode, answer);
        return -DOS64_E_NOT_READY;
    }

    return r;
}

static int fragment(void *context, uint8_t type, const uint8_t *data, uint8_t length)
{
    sending *s = context;
    uint8_t  parameters[1 + BTINTEL_FRAGMENT];

    parameters[0] = type;

    for(uint8_t i = 0; i < length; i++) parameters[1 + i] = data[i];

    s->fragments++;

    // The bootloader takes Secure Send on the bulk endpoint, and answers there.
    int r = command(s->hci, s->name, DOS64_BLUETOOTH_HCI_BULK, BTINTEL_SECURE_SEND, parameters, (uint8_t)(1 + length),
                    NULL, 0);

    return r < 0 ? r : 0;
}

static int record(void *context, const uint8_t *data, uint8_t length)
{
    sending *s = context;
    int      r = command(s->hci, s->name, 0, BTINTEL_WRITE_DDC, data, length, NULL, 0);

    return r < 0 ? r : 0;
}

/** Reads a file of \DOS64\FIRMWARE\intel: NULL, logged, when it cannot. */
static uint8_t *read_firmware(const char *name, const char *file, size_t *size)
{
    char path[64];
    int  error = 0;

    dos64k_format(path, sizeof(path), "FIRMWARE\\intel\\%s", file);

    uint8_t *data = dos64k_read_file(path, FIRMWARE_MAX, size, &error);

    if(!data) dos64k_print("BTINTEL.SYS: %s: \\DOS64\\%s could not be read (error %d)", name, path, -error);

    return data;
}

static int read_version(dos64_bluetooth_hci *hci, const char *name, btintel_version *version, bool *legacy)
{
    uint8_t reply[255], all = 0xFF;
    int     r = command(hci, name, 0, BTINTEL_READ_VERSION, &all, 1, reply, sizeof(reply));

    if(r < 0) return r;

    size_t length = (size_t)r < sizeof(reply) ? (size_t)r : sizeof(reply);

    *legacy = btintel_legacy_version(reply, length);

    if(*legacy) return 0;

    if(!btintel_parse_version(reply, length, version))
    {
        dos64k_log("BTINTEL.SYS: %s: Intel Read Version's TLVs could not be read", name);
        return -DOS64_E_INVALID_DATA;
    }

    return 0;
}

/** Waits for the vendor event @p subevent: its parameters after the subevent's code in @p out, or a negated code. */
static int vendor_event(dos64_bluetooth_hci *hci, uint8_t subevent, uint8_t *out, size_t size, uint32_t milliseconds)
{
    uint64_t until = dos64k_ticks() + milliseconds;
    uint8_t  event[255];

    for(uint64_t now = dos64k_ticks(); now < until; now = dos64k_ticks())
    {
        int r = dos64k_bluetooth_hci_event(hci, 0xFF, event, sizeof(event), (uint32_t)(until - now));

        if(r < 0) return r;
        if(r < 1 || event[0] != subevent) continue;

        for(int i = 1; i < r && (size_t)(i - 1) < size; i++) out[i - 1] = event[i];

        return r - 1;
    }

    return -DOS64_E_TIMED_OUT;
}

/** Writes the .ddc's settings to the firmware running, if there is a file for it: they are not needed to work. */
static void write_ddc(dos64_bluetooth_hci *hci, const char *name, const btintel_version *version)
{
    char   file[32];
    size_t size = 0;

    btintel_file_name(version, "ddc", file, sizeof(file));

    uint8_t *ddc = read_firmware(name, file, &size);

    if(!ddc) return;

    sending s = {.hci = hci, .name = name};
    int     r = btintel_send_ddc(ddc, size, record, &s);

    dos64k_free(ddc);

    if(r < 0)
        dos64k_log("BTINTEL.SYS: %s: %s's settings were not all written (error %d)", name, file, -r);
    else
        dos64k_log("BTINTEL.SYS: %s: %s's settings written", name, file);
}

/**
 * Resets a controller running a firmware to its bootloader, as Intel Reset's hard reset does: it leaves the USB bus and
 * comes back in its bootloader, a new controller of the layer, which loads the file's firmware then.
 */
static int to_bootloader(dos64_bluetooth_hci *hci, const char *name)
{
    // A hard reset, the patches and the settings loaded again, from the current image's start.
    static const uint8_t reset[8] = {0x01, 0x01, 0x01, 0x00, 0, 0, 0, 0};
    uint8_t              event[16];

    if(!quiet) dos64k_print("BTINTEL.SYS: %s: resetting it to its bootloader", name);

    int r =
        dos64k_bluetooth_hci_command(hci, DOS64_BLUETOOTH_HCI_NO_WAIT, BTINTEL_RESET, reset, sizeof(reset), NULL, 0, 0);

    // It goes away from the bus: the wait ends as it does.
    while(r >= 0) r = dos64k_bluetooth_hci_event(hci, 0xFF, event, sizeof(event), BOOT_TIMEOUT);

    if(r == -DOS64_E_NOT_READY) dos64k_log("BTINTEL.SYS: %s: reset to its bootloader: it comes back", name);

    return r;
}

static int setup(void *context, dos64_bluetooth_hci *hci, const dos64_bluetooth_hci_info *info)
{
    (void)context;

    const char     *name = info->name;
    btintel_version version;
    bool            legacy;
    int             r = read_version(hci, name, &version, &legacy);

    if(r < 0) return r;

    if(legacy)
    {
        dos64k_print("BTINTEL.SYS: %s: an Intel controller of before the TLVs, which BTINTEL.SYS does not load", name);
        return -DOS64_E_NOT_SUPPORTED;
    }

    if(version.image == BTINTEL_IMAGE_RUNNING && reload)
    {
        reload = false;
        return to_bootloader(hci, name);
    }

    if(version.image == BTINTEL_IMAGE_RUNNING)
    {
        dos64k_log("BTINTEL.SYS: %s: its firmware runs already (build %08x)", name, version.build_num);
        return 0;
    }

    if(version.image != BTINTEL_IMAGE_BOOT)
    {
        dos64k_print("BTINTEL.SYS: %s: runs an image of type %u, neither its bootloader nor its firmware", name,
                     version.image);
        return -DOS64_E_NOT_SUPPORTED;
    }

    // Each fragment answered by a Command Complete, and an RSA or ECDSA engine, as iwmbtfw requires.
    if(version.limited_cce || version.sbe_type > 1)
    {
        dos64k_print("BTINTEL.SYS: %s: a way of loading firmware BTINTEL.SYS does not know (%u, %u)", name,
                     version.limited_cce, version.sbe_type);
        return -DOS64_E_NOT_SUPPORTED;
    }

    char   file[32];
    size_t size = 0;

    btintel_file_name(&version, "sfi", file, sizeof(file));

    if(!quiet) dos64k_print("BTINTEL.SYS: %s: loading %s", name, file);

    uint8_t *sfi = read_firmware(name, file, &size);

    if(!sfi) return -DOS64_E_FILE_NOT_FOUND;

    sending  s          = {.hci = hci, .name = name};
    uint32_t boot_param = 0;
    uint64_t started    = dos64k_ticks();

    r = btintel_send_sfi(sfi, size, btintel_hw_variant(&version), version.sbe_type, fragment, &s, &boot_param);
    dos64k_free(sfi);

    if(r == BTINTEL_E_FORMAT)
    {
        dos64k_print("BTINTEL.SYS: %s: %s is not a firmware of this controller's layout", name, file);
        return -DOS64_E_INVALID_DATA;
    }

    if(r < 0)
    {
        dos64k_print("BTINTEL.SYS: %s: %s could not be sent (error %d)", name, file, -r);
        return r;
    }

    // The controller tells it took the firmware: its result, the command's opcode and status.
    uint8_t result[8] = {0};

    r = vendor_event(hci, BTINTEL_EVENT_LOADED, result, sizeof(result), LOADED_TIMEOUT);

    if(r < 0 || result[0] != 0)
    {
        dos64k_print("BTINTEL.SYS: %s: the controller did not take %s (%d, result %u)", name, file, r, result[0]);
        return r < 0 ? r : -DOS64_E_INVALID_DATA;
    }

    dos64k_log("BTINTEL.SYS: %s: %s sent in %u fragments, %u ms; boot address %08x", name, file, s.fragments,
               (unsigned)(dos64k_ticks() - started), boot_param);

    // Intel Reset boots the firmware from the boot address: no Command Complete comes, but the vendor's event.
    uint8_t reset[8] = {0x00,
                        0x00,
                        0x00,
                        0x01,
                        (uint8_t)boot_param,
                        (uint8_t)(boot_param >> 8),
                        (uint8_t)(boot_param >> 16),
                        (uint8_t)(boot_param >> 24)};

    r = dos64k_bluetooth_hci_command(hci, DOS64_BLUETOOTH_HCI_NO_WAIT, BTINTEL_RESET, reset, sizeof(reset), NULL, 0, 0);

    if(r >= 0) r = vendor_event(hci, BTINTEL_EVENT_BOOTED, result, sizeof(result), BOOT_TIMEOUT);

    if(r < 0)
    {
        dos64k_print("BTINTEL.SYS: %s: the firmware did not boot (error %d)", name, -r);
        return r;
    }

    // What runs now; from here on a failure leaves the firmware working.
    if(read_version(hci, name, &version, &legacy) == 0 && !legacy)
        dos64k_log("BTINTEL.SYS: %s: image type %u, build %08x, booted in %u ms", name, version.image,
                   version.build_num, (unsigned)(dos64k_ticks() - started));

    write_ddc(hci, name, &version);

    // Intel's events of debugging off but the few iwmbtfw keeps.
    static const uint8_t mask[8] = {0x87, 0x0C, 0, 0, 0, 0, 0, 0};

    command(hci, name, 0, BTINTEL_SET_EVENTS, mask, sizeof(mask), NULL, 0);

    if(!quiet) dos64k_print("BTINTEL.SYS: %s: firmware %s running", name, file);

    return 0;
}

static const dos64_bluetooth_setup btintel = {.size     = sizeof(dos64_bluetooth_setup),
                                              .name     = "BTINTEL",
                                              .ids      = ids,
                                              .id_count = sizeof(ids) / sizeof(ids[0]),
                                              .setup    = setup};

int DriverEntry(const dos64_driver_info *info)
{
    // A command line it does not take: it does not load, and says nothing, as the kernel tells the user (D279).
    const drvargs_switch switches[] = {
        {     "Q",  &quiet},
        {"RELOAD", &reload},
        {    NULL,    NULL}
    };

    if(!drvargs_switches(info->arguments, switches)) return -DOS64_E_INVALID_PARAMETER;

    if(!quiet) dos64k_print("BTINTEL.SYS: Intel Bluetooth firmware loader");

    return dos64k_bluetooth_setup_register(&btintel);
}
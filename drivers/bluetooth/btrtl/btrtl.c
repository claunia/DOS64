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
 * @file btrtl.c
 * @brief BTRTL.SYS: the setup of Realtek's USB Bluetooth controllers, whose ROM's code takes a patch from
 * linux-firmware's rtl_bt files before the layer starts them (D377).
 *
 * A setup of the kernel's Bluetooth layer, run for each controller of its IDs before the layer starts it: Read Local
 * Version Information names the chip; one still running its ROM's code has its ROM version read (and, for the second
 * format, its key ID), the patch for it cut from its file, its config file added, and the whole sent with Realtek's
 * download command in fragments of 252 bytes. Written from FreeBSD's rtlbtfw (usr.sbin/bluetooth/rtlbtfw,
 * BSD-2-Clause, Vladimir Kondratyev and Future Crew LLC), whose order of commands it follows; fw.c reads the files.
 * Untried on a Realtek controller.
 */

#include <dos64/driver.h>
#include <dos64/hwids.h>
#include <dos64/syscalls.h>
#include <drvargs/drvargs.h>

#include "fw.h"

#define COMMAND_TIMEOUT 2000
#define FIRMWARE_MAX    (1u << 20)
#define CONFIG_MAX      4096

/// Realtek's chips under Realtek's IDs and others', as FreeBSD's ng_ubt_rtl lists the others.
static const dos64_bluetooth_id ids[] = {
    // Realtek's own: the 8761BU dongles, and the Bluetooth of its Wi-Fi combinations.
    {0x0BDA,                      0x8771},
    {0x0BDA,                      0xA725},
    {0x0BDA,                      0xA728},
    {0x0BDA,                      0xB009},
    {0x0BDA,                      0xB00B},
    {0x0BDA,                      0xB00C},
    {0x0BDA,                      0xB82C},
    {0x0BDA,                      0xB85B},
    {0x0BDA,                      0xB85C},
    {0x0BDA,                      0xC123},
    {0x0BDA,                      0xC822},
    {0x0BDA,                      0xD723},
    {0x0BDA,                      0x4853},
    {0x0BDA,                      0x887B},
    {0x0BDA,                      0x8922},
    {0x0BDA, DOS64_BLUETOOTH_ANY_PRODUCT},
    // Others' IDs.
    {0x13D3,                      0x3529},
    {0x13D3,                      0x3600},
    {0x04C5,                      0x165C},
    {0x04CA,                      0x4006},
    {0x0CB8,                      0xC549},
    {0x04CA,                      0x4007},
    {0x04C5,                      0x1675},
    {0x0CB8,                      0xC558},
    {0x13D3,                      0x3587},
    {0x13D3,                      0x3586},
    {0x13D3,                      0x3592},
    {0x13D3,                      0x3612},
    {0x0489,                      0xE122},
    {0x0CB8,                      0xC559},
    {0x13D3,                      0x3570},
    {0x13D3,                      0x3571},
    {0x13D3,                      0x3572},
    {0x13D3,                      0x3591},
    {0x0489,                      0xE123},
    {0x0489,                      0xE125},
    {0x13D3,                      0x3617},
    {0x13D3,                      0x3616},
    {0x0489,                      0xE130},
    {0x0930,                      0x021D},
    {0x13D3,                      0x3394},
    {0x0489,                      0xE085},
    {0x0489,                      0xE08B},
    {0x04F2,                      0xB49F},
    {0x13D3,                      0x3410},
    {0x13D3,                      0x3416},
    {0x13D3,                      0x3459},
    {0x13D3,                      0x3494},
    {0x7392,                      0xA611},
    {0x2FF8,                      0xB011},
    {0x2C4E,                      0x0115},
    {0x2357,                      0x0604},
    {0x0B05,                      0x190E},
    {0x2550,                      0x8761},
    {0x6655,                      0x8771},
    {0x7392,                      0xC611},
    {0x2B89,                      0x8761},
    {0x0B05,                      0x17DC},
    {0x13D3,                      0x3414},
    {0x13D3,                      0x3458},
    {0x13D3,                      0x3461},
    {0x13D3,                      0x3462},
    {0x13D3,                      0x3526},
    {0x0B05,                      0x185C},
    {0x04CA,                      0x4005},
    {0x04C5,                      0x161F},
    {0x0B05,                      0x18EF},
    {0x13D3,                      0x3548},
    {0x13D3,                      0x3549},
    {0x13D3,                      0x3553},
    {0x13D3,                      0x3555},
    {0x2FF8,                      0x3051},
    {0x1358,                      0xC123},
    {0x0CB5,                      0xC547},
};

/// The IDs go in the .SYS for INSTALLHW and CONFIGURE (D175).
DOS64_DRIVER_HWIDS(DOS64_HWIDS_USB_ID, ids);

static bool quiet;

static int command(dos64_bluetooth_hci *hci, const char *name, uint16_t opcode, const void *parameters, uint8_t length,
                   uint8_t *reply, size_t size)
{
    int r = dos64k_bluetooth_hci_command(hci, 0, opcode, parameters, length, reply, size, COMMAND_TIMEOUT);

    if(r < 0)
    {
        dos64k_log("BTRTL.SYS: %s: command %04x had no answer (error %d)", name, opcode, -r);
        return r;
    }

    if(reply[0])
    {
        dos64k_log("BTRTL.SYS: %s: command %04x failed: error %02x", name, opcode, reply[0]);
        return -DOS64_E_NOT_READY;
    }

    return r;
}

static uint8_t *read_firmware(const char *file, size_t max, size_t extra, size_t *size, int *error)
{
    char path[64];

    dos64k_format(path, sizeof(path), "FIRMWARE\\rtl_bt\\%s", file);

    uint8_t *data = dos64k_read_file(path, max, size, error);

    if(!data || !extra) return data;

    // Room for the patch and the config file after it.
    uint8_t *bigger = dos64k_alloc(*size + extra);

    if(bigger)
        for(size_t i = 0; i < *size; i++) bigger[i] = data[i];
    else
        *error = -DOS64_E_NO_MEMORY;

    dos64k_free(data);
    return bigger;
}

/** Reads Read Local Version Information: false when it fails. */
static bool local_version(dos64_bluetooth_hci *hci, const char *name, uint16_t *lmp_subversion, uint16_t *hci_revision,
                          uint8_t *hci_version)
{
    uint8_t reply[16] = {0};

    if(command(hci, name, 0x1001, NULL, 0, reply, sizeof(reply)) < 9) return false;

    *hci_version    = reply[1];
    *hci_revision   = (uint16_t)(reply[2] | reply[3] << 8);
    *lmp_subversion = (uint16_t)(reply[7] | reply[8] << 8);
    return true;
}

static int download(dos64_bluetooth_hci *hci, const char *name, const uint8_t *patch, size_t length)
{
    uint8_t index, bytes, parameters[1 + BTRTL_FRAGMENT], reply[8];
    size_t  offset;

    for(size_t n = 0; btrtl_fragment(length, n, &index, &offset, &bytes); n++)
    {
        parameters[0] = index;

        for(uint8_t i = 0; i < bytes; i++) parameters[1 + i] = patch[offset + i];

        int r = command(hci, name, BTRTL_DOWNLOAD, parameters, (uint8_t)(1 + bytes), reply, sizeof(reply));

        if(r < 0) return r;
    }

    return 0;
}

static int setup(void *context, dos64_bluetooth_hci *hci, const dos64_bluetooth_hci_info *info)
{
    (void)context;

    const char *name = info->name;
    uint16_t    lmp_subversion, hci_revision;
    uint8_t     hci_version;

    if(!local_version(hci, name, &lmp_subversion, &hci_revision, &hci_version)) return -DOS64_E_NOT_READY;

    const btrtl_chip *chip = btrtl_find_chip(lmp_subversion, hci_revision, hci_version);

    if(!chip)
    {
        // A chip not known, or one patched already, whose LMP subversion is no ROM's any more.
        dos64k_log("BTRTL.SYS: %s: LMP subversion %04x, HCI revision %04x, version %u: nothing to load", name,
                   lmp_subversion, hci_revision, hci_version);
        return -DOS64_E_NOT_SUPPORTED;
    }

    char file[40];
    int  error = 0;

    dos64k_format(file, sizeof(file), "%s%s", chip->name, chip->suffix);

    if(!quiet) dos64k_print("BTRTL.SYS: %s: loading %s", name, file);

    size_t   size  = 0;
    uint8_t *patch = read_firmware(file, FIRMWARE_MAX, CONFIG_MAX, &size, &error);

    if(!patch)
    {
        dos64k_print("BTRTL.SYS: %s: \\DOS64\\FIRMWARE\\rtl_bt\\%s could not be read (error %d)", name, file, -error);
        return -DOS64_E_FILE_NOT_FOUND;
    }

    uint16_t     file_subversion = 0;
    btrtl_format format          = btrtl_file_format(patch, size, &file_subversion);
    int          r               = -DOS64_E_INVALID_DATA;
    uint8_t      reply[8]        = {0};

    if(format == BTRTL_FORMAT_UNKNOWN || file_subversion != lmp_subversion)
    {
        dos64k_print("BTRTL.SYS: %s: %s is not a patch for this chip", name, file);
        goto out;
    }

    if((r = command(hci, name, BTRTL_READ_ROM_VERSION, NULL, 0, reply, sizeof(reply))) < 2)
    {
        if(r >= 0) r = -DOS64_E_INVALID_DATA;

        goto out;
    }

    uint8_t rom_version = reply[1], key_id = 0;

    // The second format's security headers are chosen by the chip's key.
    if(format == BTRTL_FORMAT_V2)
    {
        static const uint8_t register_key[5] = {0x10, 0xA4, 0x0D, 0x00, 0xB0};

        if((r = command(hci, name, BTRTL_READ_REGISTER, register_key, sizeof(register_key), reply, sizeof(reply))) < 2)
        {
            if(r >= 0) r = -DOS64_E_INVALID_DATA;

            goto out;
        }

        key_id = reply[1];
    }

    // The patch goes where the file was read: it is never longer than the file.
    uint8_t *file_data = dos64k_alloc(size);

    if(!file_data)
    {
        r = -DOS64_E_NO_MEMORY;
        goto out;
    }

    for(size_t i = 0; i < size; i++) file_data[i] = patch[i];

    long length = btrtl_build_patch(file_data, size, format, rom_version, key_id, patch, size);

    dos64k_free(file_data);

    if(length < 0)
    {
        dos64k_print("BTRTL.SYS: %s: %s has no patch for ROM version %u", name, file, rom_version);
        r = -DOS64_E_INVALID_DATA;
        goto out;
    }

    // The config file follows the patch; some chips cannot do without.
    char   config[40];
    size_t config_size = 0;

    dos64k_format(config, sizeof(config), "%s_config.bin", chip->name);

    uint8_t *settings = read_firmware(config, CONFIG_MAX, 0, &config_size, &error);

    if(settings)
    {
        for(size_t i = 0; i < config_size; i++) patch[length + i] = settings[i];

        length += (long)config_size;
        dos64k_free(settings);
    }
    else if(chip->flags & BTRTL_CHIP_CONFIG)
    {
        dos64k_print("BTRTL.SYS: %s: \\DOS64\\FIRMWARE\\rtl_bt\\%s could not be read (error %d)", name, config, -error);
        r = -DOS64_E_FILE_NOT_FOUND;
        goto out;
    }

    if((r = download(hci, name, patch, (size_t)length)) < 0)
    {
        dos64k_print("BTRTL.SYS: %s: %s could not be sent (error %d)", name, file, -r);
        goto out;
    }

    if(local_version(hci, name, &lmp_subversion, &hci_revision, &hci_version))
        dos64k_log("BTRTL.SYS: %s: patched for ROM version %u, LMP subversion now %04x", name, rom_version,
                   lmp_subversion);

    if(!quiet) dos64k_print("BTRTL.SYS: %s: %s loaded", name, file);

    r = 0;

out:
    dos64k_free(patch);
    return r < 0 ? r : 0;
}

static const dos64_bluetooth_setup btrtl = {.size     = sizeof(dos64_bluetooth_setup),
                                            .name     = "BTRTL",
                                            .ids      = ids,
                                            .id_count = sizeof(ids) / sizeof(ids[0]),
                                            .setup    = setup};

int DriverEntry(const dos64_driver_info *info)
{
    // A command line it does not take: it does not load, and says nothing, as the kernel tells the user (D279).
    const drvargs_switch switches[] = {
        { "Q", &quiet},
        {NULL,   NULL}
    };

    if(!drvargs_switches(info->arguments, switches)) return -DOS64_E_INVALID_PARAMETER;

    if(!quiet) dos64k_print("BTRTL.SYS: Realtek Bluetooth firmware loader");

    return dos64k_bluetooth_setup_register(&btrtl);
}
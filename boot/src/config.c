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
 * @file config.c
 * @brief Reading the loader settings in \\EFI\\DOS64\\LOADER.INI.
 *
 * Supported settings:
 *   resolution=<width>x<height>  graphics mode to use, or the closest the firmware offers
 *   resolution=keep              keep the mode the firmware set, as is done without the setting
 *   log=screen                   the loader shows its progress, and the kernel its log, on the screen while they start,
 *                                for machines whose start-up stops before the console and that have no serial port;
 *                                after the boot services, a row of squares at the top counts the steps (D077)
 *   runtime=off                  no SetVirtualAddressMap: the kernel does without the firmware's runtime services
 *   edid=dump                    every EDID the firmware gives is written to \\EFI\\DOS64, as EDID<n>A.BIN and
 *                                EDID<n>D.BIN, to see what a machine's firmware gives
 *   logo=C:\\LOGO.SYS|off|<path>  the start-up logo: C:\\LOGO.SYS, the default; none; or another BMP file on C:, the
 *                                drive DOS64 starts from, where DOS64.SYS is found (D271)
 *   usb-storage.quirks=<list>    a user's own USB mass storage quirks, VID:PID:QUIRKS separated by commas, as Linux's
 *                                parameter of that name: passed to the kernel as written, which reads it (D346)
 */

#include <base/string.h>

#include "loader.h"
#include "log.h"

static bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r'; }

/** Parses a decimal number, advancing @p p past it. */
static uint32_t parse_number(const char **p, const char *end)
{
    uint32_t value = 0;

    while(*p < end && **p >= '0' && **p <= '9' && value < 100000) value = value * 10 + (uint32_t)(*(*p)++ - '0');

    return value;
}

static void apply(loader_config *config, const char *key, size_t key_length, const char *value, size_t value_length)
{
    if(key_length == 10 && !base_strncasecmp(key, "resolution", 10))
    {
        if(value_length == 4 && !base_strncasecmp(value, "keep", 4))
        {
            config->keep_mode = true;
            return;
        }

        const char *p      = value;
        const char *end    = value + value_length;
        uint32_t    width  = parse_number(&p, end);
        uint32_t    height = 0;

        if(p < end && (*p == 'x' || *p == 'X'))
        {
            p++;
            height = parse_number(&p, end);
        }

        if(p == end && width && height)
        {
            config->width  = width;
            config->height = height;
            return;
        }
    }

    // log=serial, the default, screen, both or none (D262).
    if(key_length == 3 && !base_strncasecmp(key, "log", 3))
    {
        static const struct
        {
            const char *name;
            uint32_t    flags;
        } logs[] = {
            {"serial",                                                0},
            {"screen", DOS64_BOOT_LOG_SCREEN | DOS64_BOOT_LOG_NO_SERIAL},
            {  "both",                            DOS64_BOOT_LOG_SCREEN},
            {  "none",                         DOS64_BOOT_LOG_NO_SERIAL},
        };

        for(size_t i = 0; i < sizeof(logs) / sizeof(logs[0]); i++)
            if(value_length == base_strlen(logs[i].name) && !base_strncasecmp(value, logs[i].name, value_length))
            {
                config->flags = (config->flags & ~(DOS64_BOOT_LOG_SCREEN | DOS64_BOOT_LOG_NO_SERIAL)) | logs[i].flags;
                return;
            }
    }

    if(key_length == 7 && !base_strncasecmp(key, "runtime", 7) && value_length == 3 &&
       !base_strncasecmp(value, "off", 3))
    {
        config->no_runtime = true;
        return;
    }

    if(key_length == 4 && !base_strncasecmp(key, "edid", 4) && value_length == 4 && !base_strncasecmp(value, "dump", 4))
    {
        config->dump_edid = true;
        return;
    }

    // logo=C:\LOGO.SYS, the default, off, or another BMP file on C:, the drive DOS64 starts from (D271).
    if(key_length == 4 && !base_strncasecmp(key, "logo", 4) && value_length)
    {
        config->no_logo = value_length == 3 && !base_strncasecmp(value, "off", 3);
        config->logo[0] = '\0';

        if(config->no_logo) return;

        // C: is where DOS64.SYS is: the only drive the loader knows.
        if(value_length >= 2 && value[1] == ':')
        {
            if((value[0] | 0x20) != 'c')
            {
                log_info("LOADER.INI: the logo can only be on C:, the drive DOS64 starts from");
                return;
            }

            value += 2;
            value_length -= 2;
        }

        if(value_length && value_length < sizeof(config->logo))
        {
            base_memcpy(config->logo, value, value_length);
            config->logo[value_length] = '\0';
            return;
        }
    }

    // usb-storage.quirks=, for the kernel, which reads it before it starts USB (D346).
    if(key_length == 18 && !base_strncasecmp(key, "usb-storage.quirks", 18))
    {
        if(value_length < sizeof(config->usb_storage_quirks))
        {
            base_memcpy(config->usb_storage_quirks, value, value_length);
            config->usb_storage_quirks[value_length] = '\0';
            return;
        }

        log_info("LOADER.INI: usb-storage.quirks= is longer than %u characters",
                 (unsigned)sizeof(config->usb_storage_quirks) - 1);
    }

    log_info("LOADER.INI: ignoring %.*s=%.*s", (int)key_length, key, (int)value_length, value);
}

void config_load(EFI_FILE_PROTOCOL *root, loader_config *config)
{
    char *text;
    UINTN size;

    base_memset(config, 0, sizeof(*config));

    EFI_STATUS status = file_read(root, u"\\EFI\\DOS64\\LOADER.INI", (void **)&text, &size);

    if(status == EFI_NOT_FOUND) return;

    if(EFI_ERROR(status))
    {
        log_info("cannot read LOADER.INI: %s", efi_status_text(status));
        return;
    }

    const char *p   = text;
    const char *end = text + size;

    while(p < end)
    {
        const char *line = p;

        while(p < end && *p != '\n') p++;

        const char *line_end = p;

        if(p < end) p++;

        while(line < line_end && is_space(*line)) line++;
        while(line_end > line && is_space(line_end[-1])) line_end--;

        if(line == line_end || *line == ';' || *line == '#' || *line == '[') continue;

        const char *equals = line;

        while(equals < line_end && *equals != '=') equals++;

        if(equals == line_end)
        {
            log_info("LOADER.INI: ignoring %.*s", (int)(line_end - line), line);
            continue;
        }

        const char *key_end = equals;
        const char *value   = equals + 1;

        while(key_end > line && is_space(key_end[-1])) key_end--;
        while(value < line_end && is_space(*value)) value++;

        apply(config, line, (size_t)(key_end - line), value, (size_t)(line_end - value));
    }

    BS->FreePool(text);
    log_info("LOADER.INI read");
}
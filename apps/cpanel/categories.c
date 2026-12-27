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
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */
/**
 * @file categories.c
 * @brief The control panel's categories, in the main window's order (D409).
 *
 * A category without a build function is still shown in the grid; choosing it gives the string table's
 * "not there yet" alert until its CONFIGURE pages are ported.
 */

#include "cpanel.h"
#include "cpanel_res.h"
#include "command.h"
#include "disks.h"
#include "display.h"
#include "energy.h"
#include "hardware.h"
#include "loader.h"
#include "mouse.h"
#include "network.h"
#include "regional.h"
#include "screen.h"
#include "serial.h"
#include "startup.h"
#include "system.h"
#include "theme.h"
#include "time.h"
#include "vdm.h"

#define CP_CATEGORY(name, icon) \
    {.name_id = (name), .icon_res = (icon), .tab_count = 1, .w = 420, .h = 240, .help_id = CP_STR_NO_HELP}

static const int regional_tabs[] = {CP_STR_TAB_COUNTRY, CP_STR_TAB_CODEPAGE, CP_STR_TAB_KEYBOARD};
static const int time_tabs[]     = {CP_STR_TAB_AREA, CP_STR_TAB_ZONE, CP_STR_TAB_CLOCK, CP_STR_TAB_SERVER,
                                CP_STR_TAB_DATETIME};
static const int screen_tabs[]   = {CP_STR_TAB_SCREEN, CP_STR_TAB_ANSI};
static const int system_tabs[]   = {CP_STR_TAB_BREAK, CP_STR_TAB_BUFFERS, CP_STR_TAB_FILES, CP_STR_TAB_HOSTNAME,
                                  CP_STR_TAB_LASTDRIVE, CP_STR_TAB_NUMLOCK, CP_STR_TAB_SHELL, CP_STR_TAB_SWITCHES,
                                  CP_STR_TAB_IGNORED};
static const int mouse_tabs[]    = {CP_STR_TAB_SPEED, CP_STR_TAB_ACCELERATION};
static const int loader_tabs[]   = {CP_STR_TAB_LOG, CP_STR_TAB_LOGO, CP_STR_TAB_PICTURE,
                                  CP_STR_TAB_RUNTIME, CP_STR_TAB_EDID, CP_STR_TAB_QUIRKS};
static const int hardware_tabs[] = {CP_STR_TAB_DRIVERS, CP_STR_TAB_NE2000, CP_STR_TAB_WD8003, CP_STR_TAB_TG3};
static const int network_tabs[]  = {CP_STR_TAB_CARD1, CP_STR_TAB_CARD2, CP_STR_TAB_CARD3, CP_STR_TAB_CARD4,
                                   CP_STR_TAB_WIFI, CP_STR_TAB_CLIENT, CP_STR_TAB_FILESERVER};
static const int serial_tabs[]   = {CP_STR_TAB_COM1, CP_STR_TAB_COM2, CP_STR_TAB_COM3, CP_STR_TAB_COM4,
                                   CP_STR_TAB_AGENT};
static const int disks_tabs[]    = {CP_STR_TAB_FSDS, CP_STR_TAB_PROTECT, CP_STR_TAB_MIRROR, CP_STR_TAB_XDF,
                                   CP_STR_TAB_SECURITY, CP_STR_TAB_MASTER, CP_STR_TAB_KEYS};
static const int command_tabs[]  = {CP_STR_TAB_PROMPT, CP_STR_TAB_COMMAND_INI};
static const int startup_tabs[]  = {CP_STR_TAB_VOLUMES, CP_STR_TAB_JOYSTICK, CP_STR_TAB_SAPPHIRE};
static const int theme_tabs[]    = {CP_STR_TAB_PRESET, CP_STR_TAB_TEXT, CP_STR_TAB_PARTS, CP_STR_TAB_LINES};
static const int display_tabs[]  = {CP_STR_TAB_SCALE, CP_STR_TAB_RESOLUTION};

const cpanel_category cpanel_categories[CP_CATEGORY_COUNT] = {
    [CP_CATEGORY_REGIONAL] =
        {
                             .name_id   = CP_STR_CATEGORY_REGIONAL,
                             .icon_res  = SAPP_DATA_1,
                             .tab_count = 3,
                             .tab_ids   = regional_tabs,
                             .w         = 480,
                             .h         = 340,
                             .help_id   = CP_STR_REGIONAL_HELP,
                             .ctx       = &regional_state,
                             .build     = cp_regional_build,
                             .sync      = cp_regional_sync,
                             .apply     = cp_regional_apply,
                             .open      = cp_regional_open,
                                },
    [CP_CATEGORY_TIME] =
        {
                             .name_id   = CP_STR_CATEGORY_TIME,
                             .icon_res  = SAPP_DATA_2,
                             .tab_count = 5,
                             .tab_ids   = time_tabs,
                             .w         = 480,
                             .h         = 340,
                             .help_id   = CP_STR_TIME_HELP,
                             .ctx       = &time_state,
                             .build     = cp_time_build,
                             .sync      = cp_time_sync,
                             .apply     = cp_time_apply,
                             .open      = cp_time_open,
                                },
    [CP_CATEGORY_SCREEN] =
        {
                             .name_id   = CP_STR_CATEGORY_SCREEN,
                             .icon_res  = SAPP_DATA_3,
                             .tab_count = 2,
                             .tab_ids   = screen_tabs,
                             .w         = 480,
                             .h         = 300,
                             .help_id   = CP_STR_SCREEN_HELP,
                             .ctx       = &screen_state,
                             .build     = cp_screen_build,
                             .sync      = cp_screen_sync,
                             .apply     = cp_screen_apply,
                             .open      = cp_screen_open,
                             },
    [CP_CATEGORY_SYSTEM] =
        {
                             .name_id   = CP_STR_CATEGORY_SYSTEM,
                             .icon_res  = SAPP_DATA_4,
                             .tab_count = 9,
                             .tab_rows  = 3,
                             .tab_ids   = system_tabs,
                             .w         = 480,
                             .h         = 380,
                             .help_id   = CP_STR_SYSTEM_HELP,
                             .ctx       = &system_state,
                             .build     = cp_system_build,
                             .sync      = cp_system_sync,
                             .apply     = cp_system_apply,
                             .open      = cp_system_open,
                                },
    [CP_CATEGORY_MOUSE] =
        {
                             .name_id   = CP_STR_CATEGORY_MOUSE,
                             .icon_res  = SAPP_DATA_15,
                             .tab_count = 2,
                             .tab_ids   = mouse_tabs,
                             .w         = 480,
                             .h         = 300,
                             .help_id   = CP_STR_MOUSE_HELP,
                             .ctx       = &mouse_state,
                             .build     = cp_mouse_build,
                             .sync      = cp_mouse_sync,
                             .apply     = cp_mouse_apply,
                             .open      = cp_mouse_open,
                                },
    [CP_CATEGORY_ENERGY] =
        {
                             .name_id   = CP_STR_CATEGORY_ENERGY,
                             .icon_res  = SAPP_DATA_16,
                             .tab_count = 1,
                             .w         = 480,
                             .h         = 300,
                             .help_id   = CP_STR_ENERGY_HELP,
                             .ctx       = &energy_state,
                             .build     = cp_energy_build,
                             .sync      = cp_energy_sync,
                             .apply     = cp_energy_apply,
                             .open      = cp_energy_open,
                                },
    [CP_CATEGORY_LOADER] =
        {
                             .name_id   = CP_STR_CATEGORY_LOADER,
                             .icon_res  = SAPP_DATA_5,
                             .tab_count = 6,
                             .tab_rows  = 2,
                             .tab_ids   = loader_tabs,
                             .w         = 480,
                             .h         = 300,
                             .help_id   = CP_STR_LOADER_HELP,
                             .ctx       = &loader_state,
                             .build     = cp_loader_build,
                             .sync      = cp_loader_sync,
                             .apply     = cp_loader_apply,
                             .open      = cp_loader_open,
                                },
    [CP_CATEGORY_HARDWARE] =
        {
                             .name_id   = CP_STR_CATEGORY_HARDWARE,
                             .icon_res  = SAPP_DATA_6,
                             .tab_count = 4,
                             .tab_ids   = hardware_tabs,
                             .w         = 480,
                             .h         = 300,
                             .help_id   = CP_STR_HW_HELP,
                             .ctx       = &hardware_state,
                             .build     = cp_hardware_build,
                             .sync      = cp_hardware_sync,
                             .apply     = cp_hardware_apply,
                             .open      = cp_hardware_open,
                             .command   = cp_hardware_command,
                                },
    [CP_CATEGORY_NETWORK] =
        {
                             .name_id   = CP_STR_CATEGORY_NETWORK,
                             .icon_res  = SAPP_DATA_7,
                             .tab_count = 7,
                             .tab_ids   = network_tabs,
                             .w         = 480,
                             .h         = 340,
                             .help_id   = CP_STR_NET_HELP,
                             .ctx       = &network_state,
                             .build     = cp_network_build,
                             .sync      = cp_network_sync,
                             .apply     = cp_network_apply,
                             .open      = cp_network_open,
                             .command   = cp_network_command,
                                },
    [CP_CATEGORY_SERIAL] =
        {
                             .name_id   = CP_STR_CATEGORY_SERIAL,
                             .icon_res  = SAPP_DATA_8,
                             .tab_count = 5,
                             .tab_ids   = serial_tabs,
                             .w         = 480,
                             .h         = 340,
                             .help_id   = CP_STR_SER_HELP,
                             .ctx       = &serial_state,
                             .build     = cp_serial_build,
                             .sync      = cp_serial_sync,
                             .apply     = cp_serial_apply,
                             .open      = cp_serial_open,
                                },
    [CP_CATEGORY_DISKS] =
        {
                             .name_id   = CP_STR_CATEGORY_DISKS,
                             .icon_res  = SAPP_DATA_9,
                             .tab_count = 7,
                             .tab_rows  = 2,
                             .tab_ids   = disks_tabs,
                             .w         = 480,
                             .h         = 340,
                             .help_id   = CP_STR_DISK_HELP,
                             .ctx       = &disks_state,
                             .build     = cp_disks_build,
                             .sync      = cp_disks_sync,
                             .apply     = cp_disks_apply,
                             .open      = cp_disks_open,
                             .command   = cp_disks_command,
                                },
    [CP_CATEGORY_VDM] =
        {
                             .name_id   = CP_STR_CATEGORY_VDM,
                             .icon_res  = SAPP_DATA_10,
                             .tab_count = 1,
                             .w         = 480,
                             .h         = 380,
                             .help_id   = CP_STR_VDM_HELP,
                             .ctx       = &vdm_state,
                             .build     = cp_vdm_build,
                             .sync      = cp_vdm_sync,
                             .apply     = cp_vdm_apply,
                             .open      = cp_vdm_open,
                             .command   = cp_vdm_command,
                                },
    [CP_CATEGORY_COMMAND] =
        {
                             .name_id   = CP_STR_CATEGORY_COMMAND,
                             .icon_res  = SAPP_DATA_11,
                             .tab_count = 2,
                             .tab_ids   = command_tabs,
                             .w         = 480,
                             .h         = 380,
                             .help_id   = CP_STR_CMD_HELP,
                             .ctx       = &command_state,
                             .build     = cp_command_build,
                             .sync      = cp_command_sync,
                             .apply     = cp_command_apply,
                             .open      = cp_command_open,
                             .command   = cp_command_command,
                                },
    [CP_CATEGORY_STARTUP] =
        {
                             .name_id   = CP_STR_CATEGORY_STARTUP,
                             .icon_res  = SAPP_DATA_12,
                             .tab_count = 3,
                             .tab_ids   = startup_tabs,
                             .w         = 480,
                             .h         = 340,
                             .help_id   = CP_STR_START_HELP,
                             .ctx       = &startup_state,
                             .build     = cp_startup_build,
                             .sync      = cp_startup_sync,
                             .apply     = cp_startup_apply,
                             .open      = cp_startup_open,
                                },
    [CP_CATEGORY_THEME] =
        {
                             .name_id   = CP_STR_CATEGORY_THEME,
                             .icon_res  = SAPP_DATA_13,
                             .tab_count = 4,
                             .tab_rows  = 2,
                             .tab_ids   = theme_tabs,
                             .w         = 480,
                             .h         = 300,
                             .help_id   = CP_STR_THEME_HELP,
                             .ctx       = &theme_state,
                             .build     = cp_theme_build,
                             .sync      = cp_theme_sync,
                             .apply     = cp_theme_apply,
                             .open      = cp_theme_open,
                                },
    [CP_CATEGORY_DISPLAY] =
        {
                             .name_id   = CP_STR_CATEGORY_DISPLAY,
                             .icon_res  = SAPP_DATA_14,
                             .tab_count = 2,
                             .tab_ids   = display_tabs,
                             .w         = 480,
                             .h         = 340,
                             .help_id   = CP_STR_DISPLAY_HELP,
                             .ctx       = &display_state,
                             .build     = cp_display_build,
                             .sync      = cp_display_sync,
                             .apply     = cp_display_apply,
                             .open      = cp_display_open,
                                },
};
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
 * @file launch.h
 * @brief The program the VDM runs, started as DOS64 started the VDM.
 */

#ifndef DOS64_VDM_LAUNCH_H
#define DOS64_VDM_LAUNCH_H

#include <string>
#include <vector>

/** The program's own configuration files, from the least to the most specific (DOSBox patch 0012). */
std::vector<std::string> VDM_ProgramConfigs();

/**
 * When the VDM's command line is /SETTINGS file, writes every setting the VDM has to the file and ends the VDM, with
 * exit code 0, or 1 when it cannot: CONFIGURE reads it. Returns false for any other command line.
 */
bool VDM_MaybeWriteSettings(const std::string &first, const std::string &path);

/** The autoexec's commands that start the program or batch file DOS64 gave the VDM (DOSBox patch 0010). */
std::vector<std::string> VDM_StartCommands(const std::string &program, bool batch_file);

/** Ends the VDM, once DOSBox has shut down, with the return code of the program it ran. */
[[noreturn]] void VDM_End();

#endif  // DOS64_VDM_LAUNCH_H
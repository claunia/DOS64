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
 * @file launch.cpp
 * @brief The program the VDM runs, started as DOS64 started the VDM.
 *
 * DOS64 starts the VDM with the DOS program's path and its command line after it. The program's own settings are
 * layered over VDM.INI (patch 0012): \DOS64\VDM\PROGRAMS\NAME.INI, then NAME.VDM beside the program, each where it
 * exists. DOSBox's autoexec (patch 0010) asks for the commands that start the program: DOS64's environment, its
 * current drive, whose directory the drives already follow (drive.cpp), and the program with its command line exactly
 * as it was given. Each starts with @, as an echoed line would make DOSBox's shell put a new line on the screen before
 * it, even with its prompt kept quiet. When DOSBox ends, the VDM ends with the program's return code, which DOS64 gives
 * the program that started it.
 */

#include "launch.h"

#include "memory.h"

#include "dos/dos.h"
#include "misc/unicode.h"

#include <dos64/dos64.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>

/** The program's path: the first word of the VDM's command line, which EXEC gives as its short path. */
static std::string program_path()
{
    const char *line = dos64_get_pib()->command_line;

    if(!line) return {};

    while(*line == ' ' || *line == '\t') line++;

    const char *end = line;

    while(*end && *end != ' ' && *end != '\t') end++;

    return {line, end};
}

/** The second word of the VDM's command line, or nothing. */
static std::string second_word()
{
    const char *line = dos64_get_pib()->command_line;

    if(!line) return {};

    line += strspn(line, " \t");
    line += strcspn(line, " \t");
    line += strspn(line, " \t");

    return {line, line + strcspn(line, " \t")};
}

std::vector<std::string> VDM_ProgramConfigs()
{
    // Every setting is known by now, and nothing has started: VDM /SETTINGS lists them and ends here.
    VDM_MaybeWriteSettings(program_path(), second_word());

    const std::filesystem::path program = program_path();
    std::vector<std::string>    configs;

    if(program.empty()) return configs;

    // \DOS64\VDM\PROGRAMS\NAME.INI beside VDM.EXE, then NAME.VDM beside the program, which overrides it, as a PIF did.
    const auto vdm_directory = std::filesystem::path(dos64_get_pib()->program).parent_path();
    const auto stem          = program.stem().string();

    for(const auto &candidate :
        {vdm_directory / "PROGRAMS" / (stem + ".INI"), std::filesystem::path(program).replace_extension(".VDM")})
    {
        std::error_code error;

        if(std::filesystem::is_regular_file(candidate, error)) configs.push_back(candidate.string());
    }

    return configs;
}

std::vector<std::string> VDM_StartCommands(const std::string &program, bool batch_file)
{
    const dos64_pib         *pib = dos64_get_pib();
    std::vector<std::string> lines;

    // MEM's measuring run (D110): its program goes on Z:, and nothing of DOS64's is needed to run it.
    if(VDM_MemoryProgram(program)) return {"@" + program};

    // The environment, but COMSPEC: the shell inside the VDM is DOSBox's.
    for(const char *entry = pib->environment; entry && *entry; entry += std::strlen(entry) + 1)
    {
        if(dos64_strnicmp(entry, "COMSPEC=", 8) == 0) continue;

        // The autoexec is a batch file: a % stays itself only doubled.
        std::string line = "@SET ";

        for(const char *c = entry; *c; c++) line += *c == '%' ? std::string("%%") : std::string(1, *c);

        lines.push_back(utf8_to_dos(line, DosStringConvertMode::NoSpecialCharacters, UnicodeFallback::Simple));
    }

    const int64_t drive = dos64_syscall(DOS64_SYS_GET_DRIVE, 0, 0, 0, 0, 0, 0);

    lines.push_back({'@', static_cast<char>('A' + (drive >= 0 && drive < 25 ? drive : 2)), ':'});

    // The command line after the program's path, as it was given: the VDM's own after its first word.
    const char *tail = pib->command_line ? pib->command_line : "";

    while(*tail == ' ' || *tail == '\t') tail++;

    if(*tail == '"')
    {
        tail = std::strchr(tail + 1, '"');
        tail = tail ? tail + 1 : "";
    }
    else
        while(*tail && *tail != ' ' && *tail != '\t') tail++;

    lines.push_back((batch_file ? "@CALL " : "@") + program +
                    utf8_to_dos(tail, DosStringConvertMode::NoSpecialCharacters, UnicodeFallback::Simple));
    return lines;
}

void VDM_End() { std::exit(dos.return_code); }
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
 * @file netctl.c
 * @brief DOS64's network FS_FSCTL functions, 0x8100 to 0x81FF, as the kernel passes them to a remote FSD (D392).
 *
 * NET VIEW, NET PASSWORD and NET TIME reach the server's FSD through here, from NET's own system calls, which find it
 * by FS_VERIFYUNCNAME, and from a program's DOS64_SYS_FS_CTL, which names it: their parameters are checked alike, given
 * NET LOGON's logon where they name no user, and wiped after the call, so that a program never reads the logon back.
 */

#include "core/netctl.h"

#include <base/string.h>
#include <dos64/ifs.h>
#include <dos64/syscalls.h>

#include "core/redirect.h"

/** NET VIEW: a dos64_net_use naming the server in its unc, the logon's user when it names none. */
static int view(const ifs_fsd *fsd, const void *parameters, unsigned long length, void *data, unsigned long data_size,
                unsigned long *data_length)
{
    dos64_net_use use;

    if(!parameters || length < sizeof(use)) return ERROR_INVALID_PARAMETER;

    base_memcpy(&use, parameters, sizeof(use));

    if(use.size < sizeof(use))
    {
        base_memset(&use, 0, sizeof(use));
        return ERROR_INVALID_PARAMETER;
    }

    use.unc[sizeof(use.unc) - 1]           = '\0';
    use.user[sizeof(use.user) - 1]         = '\0';
    use.password[sizeof(use.password) - 1] = '\0';
    use.domain[sizeof(use.domain) - 1]     = '\0';
    redirect_fill_logon(&use);

    int error = ifs_fsctl_fsd(fsd, FSCTL_FUNC_NET_VIEW, &use, sizeof(use), data, data_size, data_length);

    base_memset(&use, 0, sizeof(use));
    return error;
}

/** NET PASSWORD: a dos64_net_password, the logon's user's when it names none, whose new password the logon takes. */
static int password(const ifs_fsd *fsd, const void *parameters, unsigned long length)
{
    dos64_net_password change;

    if(!parameters || length < sizeof(change)) return ERROR_INVALID_PARAMETER;

    base_memcpy(&change, parameters, sizeof(change));

    if(change.size < sizeof(change))
    {
        base_memset(&change, 0, sizeof(change));
        return ERROR_INVALID_PARAMETER;
    }

    change.server[sizeof(change.server) - 1]             = '\0';
    change.user[sizeof(change.user) - 1]                 = '\0';
    change.domain[sizeof(change.domain) - 1]             = '\0';
    change.old_password[sizeof(change.old_password) - 1] = '\0';
    change.new_password[sizeof(change.new_password) - 1] = '\0';

    // The logon's user, whose password the logon then takes.
    bool own = !change.user[0] || redirect_is_logon_user(change.user);

    if(!change.user[0]) redirect_logon_user(change.user, change.domain);

    int error = change.user[0] ? ifs_fsctl_fsd(fsd, FSCTL_FUNC_NET_PASSWORD, &change, sizeof(change), NULL, 0, NULL)
                               : ERROR_INVALID_PARAMETER;

    if(!error && own) redirect_set_logon_password(change.new_password);

    base_memset(&change, 0, sizeof(change));
    return error;
}

/**
 * NET TIME: the server's name, ended, as "\\\\server" or "server", which the FSD gets without backslashes, or a URL, as
 * "afp://user@server:port", which it gets whole, as its user, method and port are AFP.IFS's to read.
 */
static int server_time(const ifs_fsd *fsd, const char *parameters, unsigned long length, void *data,
                       unsigned long data_size, unsigned long *data_length)
{
    char   name[256];
    size_t n = 0;

    if(!parameters || base_strnlen(parameters, length) >= length) return ERROR_INVALID_PARAMETER;

    bool url = false;

    for(size_t i = 0; parameters[i] && parameters[i] != '/' && parameters[i] != '\\'; i++)
        if(parameters[i] == ':' && parameters[i + 1] == '/' && parameters[i + 2] == '/') url = i > 0;

    if(url)
        n = base_strlen(parameters);
    else
    {
        while(*parameters == '\\' || *parameters == '/') parameters++;

        while(parameters[n] && parameters[n] != '\\' && parameters[n] != '/') n++;
    }

    if(!n || n >= sizeof(name)) return DOS64_E_BAD_NETWORK_PATH;

    base_memcpy(name, parameters, n);
    name[n] = '\0';

    unsigned long returned = 0;
    int           error    = ifs_fsctl_fsd(fsd, FSCTL_FUNC_NET_SERVER_TIME, name, n + 1, data, data_size, &returned);

    // The FSD gives a FILETIME, or did not reach the server.
    if(!error && returned != sizeof(uint64_t)) error = DOS64_E_BAD_NETWORK_PATH;

    if(data_length) *data_length = error ? 0 : returned;

    return error;
}

int netctl_send(const ifs_fsd *fsd, unsigned short type, unsigned short function, void *parameters,
                unsigned long parameters_length, void *data, unsigned long data_size, unsigned long *data_length)
{
    if(data_length) *data_length = 0;

    // The network's functions go to a remote FSD by its name, as they name the server themselves.
    if(type != FSCTL_ARG_NULL) return ERROR_INVALID_FUNCTION;

    if(!fsd || !(fsd->attribute & FSA_REMOTE)) return DOS64_E_NO_REDIRECTOR;

    switch(function)
    {
        case FSCTL_FUNC_NET_VIEW:
            return view(fsd, parameters, parameters_length, data, data_size, data_length);
        case FSCTL_FUNC_NET_PASSWORD:
            return password(fsd, parameters, parameters_length);
        case FSCTL_FUNC_NET_SERVER_TIME:
            return server_time(fsd, parameters, parameters_length, data, data_size, data_length);
        default:
            return ERROR_NOT_SUPPORTED;
    }
}
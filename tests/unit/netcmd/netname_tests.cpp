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
 * @file netname_tests.cpp
 * @brief Tests of the names of network drives NET takes: the six forms of NET USE for servers, VirtualBox's
 * vboxsf:// and VMware's .host:/, and the client each tells, smb:// made a UNC name, the full AFP URL, the forms
 * refused and why, NET VIEW's servers, and the messages.
 */

extern "C"
{
#include "netname.h"
}

#include <gtest/gtest.h>

#include <string>

namespace
{
struct parsed
{
    netname_status status;
    netname_client client;
    std::string    name;
};

parsed share(const char *text)
{
    netname        n;
    netname_status status = netname_parse(text, &n);

    return {status, n.client, n.name};
}

parsed server(const char *text)
{
    netname        n;
    netname_status status = netname_server(text, &n);

    return {status, n.client, n.name};
}

void expect_share(const char *text, netname_client client, const char *name)
{
    parsed p = share(text);

    EXPECT_EQ(p.status, NETNAME_OK) << text;
    EXPECT_EQ(p.client, client) << text;
    EXPECT_EQ(p.name, name) << text;
}

void expect_refused(const char *text, netname_status status)
{
    parsed p = share(text);

    EXPECT_EQ(p.status, status) << text;
    EXPECT_EQ(p.client, NETNAME_NONE) << text;
    EXPECT_EQ(p.name, "") << text;
}
}  // namespace

TEST(NetName, SmbUncNames)
{
    expect_share("\\\\FILESRV\\PUBLIC", NETNAME_SMB, "\\\\FILESRV\\PUBLIC");
    expect_share("\\\\10.0.2.2\\share\\dir\\sub", NETNAME_SMB, "\\\\10.0.2.2\\share\\dir\\sub");
    expect_share("\\\\files.example.com\\data", NETNAME_SMB, "\\\\files.example.com\\data");
    // A UNC name's server may have one letter: only the colon forms make one a drive.
    expect_share("\\\\A\\B", NETNAME_SMB, "\\\\A\\B");
}

TEST(NetName, SmbUrlsBecomeUncNames)
{
    expect_share("smb://server.domain/share", NETNAME_SMB, "\\\\server.domain\\share");
    expect_share("SMB://FILESRV/PUBLIC/", NETNAME_SMB, "\\\\FILESRV\\PUBLIC");
    expect_share("smb://10.0.2.2/share/dir/sub", NETNAME_SMB, "\\\\10.0.2.2\\share\\dir\\sub");
    expect_share("Smb://h/s//", NETNAME_SMB, "\\\\h\\s");
}

TEST(NetName, NfsNames)
{
    expect_share("server:/var/log", NETNAME_NFS, "server:/var/log");
    expect_share("10.0.2.100:/export", NETNAME_NFS, "10.0.2.100:/export");
    expect_share("nas:/", NETNAME_NFS, "nas:/");
    expect_share("[fe80::1]:/srv/nfs", NETNAME_NFS, "[fe80::1]:/srv/nfs");
    expect_share("nfs://server.domain/share", NETNAME_NFS, "nfs://server.domain/share");
    expect_share("NFS://nas.example.org/srv/nfs", NETNAME_NFS, "NFS://nas.example.org/srv/nfs");
    expect_share("nfs://[fe80::1]/srv", NETNAME_NFS, "nfs://[fe80::1]/srv");
}

TEST(NetName, AfpNames)
{
    expect_share("server:share", NETNAME_AFP, "server:share");
    expect_share("macsrv:Projects/2026", NETNAME_AFP, "macsrv:Projects/2026");
    expect_share("[fe80::1]:Public", NETNAME_AFP, "[fe80::1]:Public");
    expect_share("afp://server.domain/share", NETNAME_AFP, "afp://server.domain/share");
    expect_share("AFP://files.example.com/Projects/dir", NETNAME_AFP, "AFP://files.example.com/Projects/dir");
}

TEST(NetName, VmwareSharedFolders)
{
    expect_share(".host:/Shared", NETNAME_VMHGFS, ".host:/Shared");
    expect_share(".HOST:/My Documents/Letters", NETNAME_VMHGFS, ".HOST:/My Documents/Letters");
    expect_share(".host:/", NETNAME_VMHGFS, ".host:/");

    // VMware's guests name them with the slash: .host:share is no form, and .host: names no folder.
    expect_refused(".host:Shared", NETNAME_UNKNOWN);
    expect_refused(".host:", NETNAME_NO_SHARE);

    // VMware's URL form, as the user decided beside .host:/.
    expect_share("vmware://Shared", NETNAME_VMHGFS, "vmware://Shared");
    expect_share("VMware://My Documents/Letters", NETNAME_VMHGFS, "VMware://My Documents/Letters");
    expect_refused("vmware://", NETNAME_NO_SHARE);
    expect_refused("vmware://a\\b", NETNAME_UNKNOWN);

    // Another name of five characters is NFS's, as before.
    expect_share("xhost:/export", NETNAME_NFS, "xhost:/export");
}

TEST(NetName, AfpFullUrl)
{
    // Apple's AFP URL: the user, the method and the port, sent to AFP.IFS as typed.
    expect_share("afp://alice;AUTH=DHX2@files.example.com:548/Projects", NETNAME_AFP,
                 "afp://alice;AUTH=DHX2@files.example.com:548/Projects");
    expect_share("afp://alice;AUTH=2-Way%20Randnum%20exchange@files.example.com/Projects", NETNAME_AFP,
                 "afp://alice;AUTH=2-Way%20Randnum%20exchange@files.example.com/Projects");
    expect_share("afp://alice@10.0.2.2:10548/Vol%C3%BAmen", NETNAME_AFP, "afp://alice@10.0.2.2:10548/Vol%C3%BAmen");
    expect_share("afp://;AUTH=No%20User%20Authent@server/Public", NETNAME_AFP,
                 "afp://;AUTH=No%20User%20Authent@server/Public");
    expect_share("afp://[fe80::1]:548/Public", NETNAME_AFP, "afp://[fe80::1]:548/Public");
}

TEST(NetName, VboxsfNames)
{
    // A folder VirtualBox's host shares, a directory below it allowed, sent to VBOXSF.IFS as typed.
    expect_share("vboxsf://Projects", NETNAME_VBOXSF, "vboxsf://Projects");
    expect_share("VBOXSF://My Files/2026/notes", NETNAME_VBOXSF, "VBOXSF://My Files/2026/notes");
    expect_share("vboxsf://Fotos%20de%20Mam%C3%A1", NETNAME_VBOXSF, "vboxsf://Fotos%20de%20Mam%C3%A1");
    expect_refused("vboxsf://", NETNAME_NO_SHARE);
    expect_refused("vboxsf:///dir", NETNAME_NO_SHARE);
    expect_refused("vboxsf://Fold%2", NETNAME_BAD_ESCAPE);
    expect_refused("vboxsf://a\\b", NETNAME_UNKNOWN);

    // vboxsf:share, without the slashes, is an AFP server's volume.
    expect_share("vboxsf:share", NETNAME_AFP, "vboxsf:share");

    parsed p = server("vboxsf://");
    EXPECT_EQ(p.status, NETNAME_OK);
    EXPECT_EQ(p.client, NETNAME_VBOXSF);
    EXPECT_EQ(p.name, "vboxsf://");
    EXPECT_EQ(server("vboxsf:///").client, NETNAME_VBOXSF);
    EXPECT_EQ(server("vboxsf://Projects").status, NETNAME_SHARE);
}

TEST(NetName, AfpPasswordRefused)
{
    expect_refused("afp://alice:secret@files.example.com/Projects", NETNAME_PASSWORD);
    expect_refused("afp://alice:secret;AUTH=DHX2@files.example.com/Projects", NETNAME_PASSWORD);
    expect_refused("afp://alice;AUTH=DHX2:x@server:548/Projects", NETNAME_PASSWORD);
}

TEST(NetName, AfpBadEscapesAndPorts)
{
    expect_refused("afp://server/Vol%2", NETNAME_BAD_ESCAPE);
    expect_refused("afp://server/Vol%zz", NETNAME_BAD_ESCAPE);
    expect_refused("afp://al%g1ce@server/Vol", NETNAME_BAD_ESCAPE);
    expect_refused("afp://server:/Vol", NETNAME_PORT);
    expect_refused("afp://server:0/Vol", NETNAME_PORT);
    expect_refused("afp://server:65536/Vol", NETNAME_PORT);
    expect_refused("afp://server:54x/Vol", NETNAME_PORT);
    expect_share("afp://server:65535/Vol", NETNAME_AFP, "afp://server:65535/Vol");
}

TEST(NetName, SmbAndNfsUrlsTakeNoPortOrUser)
{
    expect_refused("smb://server:445/share", NETNAME_PORT);
    expect_refused("smb://anna@server/share", NETNAME_USER);
    expect_refused("smb://OFFICE;anna@server/share", NETNAME_USER);
    expect_refused("nfs://server:2049/export", NETNAME_PORT);
    expect_refused("nfs://root@server/export", NETNAME_USER);
    expect_refused("\\\\server:445\\share", NETNAME_PORT);
}

TEST(NetName, OneLetterServerIsADrive)
{
    expect_refused("C:share", NETNAME_DRIVE);
    expect_refused("C:/dir", NETNAME_DRIVE);
    expect_refused("x:volume", NETNAME_DRIVE);
    expect_refused("C:\\DOS64", NETNAME_DRIVE);
}

TEST(NetName, MissingParts)
{
    expect_refused("\\\\server", NETNAME_NO_SHARE);
    expect_refused("\\\\server\\", NETNAME_NO_SHARE);
    expect_refused("\\\\server\\\\share", NETNAME_NO_SHARE);
    expect_refused("\\\\\\share", NETNAME_NO_SERVER);
    expect_refused("smb://server", NETNAME_NO_SHARE);
    expect_refused("smb://server/", NETNAME_NO_SHARE);
    expect_refused("smb://server//share", NETNAME_NO_SHARE);
    expect_refused("smb:///share", NETNAME_NO_SERVER);
    expect_refused("nfs://server", NETNAME_NO_SHARE);
    expect_refused("afp://server/", NETNAME_NO_SHARE);
    expect_refused("afp://alice@/Vol", NETNAME_NO_SERVER);
    expect_refused("server:", NETNAME_NO_SHARE);
    expect_refused(":share", NETNAME_NO_SERVER);
    expect_refused(":/export", NETNAME_NO_SERVER);
}

TEST(NetName, OtherFormsRefused)
{
    expect_refused("", NETNAME_UNKNOWN);
    expect_refused("server", NETNAME_UNKNOWN);
    expect_refused("//server/share", NETNAME_UNKNOWN);
    expect_refused("\\server\\share", NETNAME_UNKNOWN);
    expect_refused("/export", NETNAME_UNKNOWN);
    expect_refused("ftp://server/share", NETNAME_UNKNOWN);
    expect_refused("http://server/share", NETNAME_UNKNOWN);
    expect_refused("cifs://server/share", NETNAME_UNKNOWN);
    expect_refused("server:\\share", NETNAME_UNKNOWN);
    expect_refused("dir\\x:share", NETNAME_UNKNOWN);
    expect_refused("a/b:share", NETNAME_UNKNOWN);
    expect_refused("[fe80::1:/export", NETNAME_UNKNOWN);
    expect_refused(std::string(300, 'a').append(":/x").c_str(), NETNAME_TOO_LONG);
}

TEST(NetName, Servers)
{
    parsed p = server("\\\\FILESRV");
    EXPECT_EQ(p.status, NETNAME_OK);
    EXPECT_EQ(p.client, NETNAME_SMB);
    EXPECT_EQ(p.name, "\\\\FILESRV");

    p = server("\\\\FILESRV\\");
    EXPECT_EQ(p.name, "\\\\FILESRV");

    p = server("smb://files.example.com/");
    EXPECT_EQ(p.status, NETNAME_OK);
    EXPECT_EQ(p.client, NETNAME_SMB);
    EXPECT_EQ(p.name, "\\\\files.example.com");

    p = server("nas:");
    EXPECT_EQ(p.client, NETNAME_NFS);
    EXPECT_EQ(p.name, "nas:");

    p = server("nas:/");
    EXPECT_EQ(p.client, NETNAME_NFS);

    p = server("nfs://nas.example.org");
    EXPECT_EQ(p.client, NETNAME_NFS);
    EXPECT_EQ(p.name, "nfs://nas.example.org");

    p = server("afp://alice;AUTH=DHX2@files.example.com:548");
    EXPECT_EQ(p.status, NETNAME_OK);
    EXPECT_EQ(p.client, NETNAME_AFP);
    EXPECT_EQ(p.name, "afp://alice;AUTH=DHX2@files.example.com:548");

    for(const char *host : {".host:", ".host:/", "vmware://", "vmware:///"})
    {
        p = server(host);
        EXPECT_EQ(p.status, NETNAME_OK) << host;
        EXPECT_EQ(p.client, NETNAME_VMHGFS) << host;
        EXPECT_EQ(p.name, host);
    }

    EXPECT_EQ(server(".host:/Shared").status, NETNAME_SHARE);
    EXPECT_EQ(server("vmware://Shared").status, NETNAME_SHARE);
    EXPECT_EQ(server("\\\\FILESRV\\PUBLIC").status, NETNAME_SHARE);
    EXPECT_EQ(server("smb://h/s").status, NETNAME_SHARE);
    EXPECT_EQ(server("nas:/export").status, NETNAME_SHARE);
    EXPECT_EQ(server("mac:Vol").status, NETNAME_SHARE);
    EXPECT_EQ(server("afp://h/Vol").status, NETNAME_SHARE);
    EXPECT_EQ(server("C:").status, NETNAME_DRIVE);
    EXPECT_EQ(server("FILESRV").status, NETNAME_UNKNOWN);
    EXPECT_EQ(server("afp://a:b@h").status, NETNAME_PASSWORD);
}

TEST(NetName, Drivers)
{
    EXPECT_STREQ(netname_fsd(NETNAME_SMB), "SMB");
    EXPECT_STREQ(netname_fsd(NETNAME_NFS), "NFS");
    EXPECT_STREQ(netname_fsd(NETNAME_AFP), "AFP");
    EXPECT_STREQ(netname_driver(NETNAME_SMB), "SMB.IFS");
    EXPECT_STREQ(netname_driver(NETNAME_NFS), "NFS.IFS");
    EXPECT_STREQ(netname_driver(NETNAME_AFP), "AFP.IFS");
    EXPECT_STREQ(netname_fsd(NETNAME_VBOXSF), "VBOXSF");
    EXPECT_STREQ(netname_driver(NETNAME_VBOXSF), "VBOXSF.IFS");
    EXPECT_STREQ(netname_fsd(NETNAME_VMHGFS), "VMHGFS");
    EXPECT_STREQ(netname_driver(NETNAME_VMHGFS), "VMHGFS.IFS");
}

TEST(NetName, Messages)
{
    char line[512];

    EXPECT_STREQ(netname_message(NETNAME_DRIVE, "C:share", false, line, sizeof(line)),
                 "Error: C:share is a path on a drive: a server's name has more than one letter.");
    EXPECT_STREQ(netname_message(NETNAME_PORT, "smb://h:445/s", false, line, sizeof(line)),
                 "Error: SMB.IFS connects to port 445 alone: an SMB name takes no port.");
    EXPECT_STREQ(netname_message(NETNAME_PORT, "nfs://h:2049/s", false, line, sizeof(line)),
                 "Error: an nfs:// name takes no port: NFS.INI's Port= gives it.");
    EXPECT_STREQ(netname_message(NETNAME_USER, "smb://a@h/s", false, line, sizeof(line)),
                 "Error: an smb:// name takes no user: give it with /USER:[domain\\]name.");

    std::string unknown = netname_message(NETNAME_UNKNOWN, "//h/s", false, line, sizeof(line));

    EXPECT_EQ(unknown.rfind("Error: //h/s is not a network name. NET USE takes \\\\server\\share or "
                            "smb://server/share for SMB, server:/export or nfs://server/export for NFS, "
                            "server:volume or afp://server/volume for AFP, vboxsf://folder for VirtualBox's "
                            "shared folders, and .host:/share or vmware://share for "
                            "VMware's.",
                            0),
              0u);

    std::string password = netname_message(NETNAME_PASSWORD, "afp://a:b@h/v", false, line, sizeof(line));

    EXPECT_EQ(password.find("a:b"), std::string::npos) << "the password is never shown";
    EXPECT_NE(std::string(netname_message(NETNAME_SHARE, "\\\\h\\s", true, line, sizeof(line))).find("afp://server"),
              std::string::npos);
}
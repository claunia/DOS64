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
 * @file network_tests.cpp
 * @brief Host tests of CPANEL's Network category: the cards' sections, the Wi-Fi networks, the client and the server.
 */

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <dos64.h>

#include "../../../apps/cpanel/network.h"

namespace
{
int alert_count = 0;
}  // namespace

extern "C"
{
    const char *cp_strings[CP_STR_COUNT] = {};

    dos64_pib *dos64_get_pib(void) { return NULL; }

    int dos64_stricmp(const char *a, const char *b)
    {
        while(*a && *b)
        {
            int ca = toupper((unsigned char)*a), cb = toupper((unsigned char)*b);

            if(ca != cb) return ca - cb;

            a++;
            b++;
        }

        return toupper((unsigned char)*a) - toupper((unsigned char)*b);
    }

    int dos64_strnicmp(const char *a, const char *b, size_t count)
    {
        for(size_t i = 0; i < count; i++)
        {
            int ca = toupper((unsigned char)a[i]), cb = toupper((unsigned char)b[i]);

            if(ca != cb || !a[i]) return ca - cb;
        }

        return 0;
    }

    int sap_dialog_alert(sap_handle *h, int icon, const char *text, const char *buttons, int default_button)
    {
        (void)h;
        (void)icon;
        (void)text;
        (void)buttons;
        (void)default_button;
        alert_count++;
        return 0;
    }

    void cpanel_set_object(sap_object *obj, int kind, int x, int y, int w, int h, const char *text, uintptr_t value,
                           int flags)
    {
        memset(obj, 0, sizeof(*obj));
        obj->kind  = kind;
        obj->flags = flags;
        obj->x     = x;
        obj->y     = y;
        obj->w     = w;
        obj->h     = h;
        obj->text  = text;
        obj->value = value;
    }
}

namespace
{
struct TempFiles
{
    char netcfg[80], netcfg_backup[80], config[80], config_backup[80], autoexec[80], autoexec_backup[80];

    TempFiles()
    {
        static int counter = 0;
        int        id      = counter++;

        snprintf(netcfg, sizeof(netcfg), "/tmp/dos64-cpanel-network-%d-%d-net.cfg", (int)getpid(), id);
        snprintf(netcfg_backup, sizeof(netcfg_backup), "%s.bak", netcfg);
        snprintf(config, sizeof(config), "/tmp/dos64-cpanel-network-%d-%d-config.sys", (int)getpid(), id);
        snprintf(config_backup, sizeof(config_backup), "%s.bak", config);
        snprintf(autoexec, sizeof(autoexec), "/tmp/dos64-cpanel-network-%d-%d-autoexec.bat", (int)getpid(), id);
        snprintf(autoexec_backup, sizeof(autoexec_backup), "%s.bak", autoexec);

        for(const char *path : {netcfg, netcfg_backup, config, config_backup, autoexec, autoexec_backup})
            std::remove(path);
    }

    ~TempFiles()
    {
        for(const char *path : {netcfg, netcfg_backup, config, config_backup, autoexec, autoexec_backup})
            std::remove(path);
    }

    static void write(const char *path, const std::string &content)
    {
        FILE *f = std::fopen(path, "wb");
        ASSERT_NE(f, nullptr);
        ASSERT_EQ(std::fwrite(content.data(), 1, content.size(), f), content.size());
        ASSERT_EQ(std::fclose(f), 0);
    }

    static std::string read(const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        EXPECT_NE(f, nullptr);
        if(!f) return "";

        std::string out;
        char        buffer[512];
        size_t      size;

        while((size = std::fread(buffer, 1, sizeof(buffer), f)) > 0) out.append(buffer, size);

        std::fclose(f);
        return out;
    }

    static bool exists(const char *path)
    {
        FILE *f = std::fopen(path, "rb");
        if(!f) return false;
        std::fclose(f);
        return true;
    }
};

class NetworkTest : public ::testing::Test
{
protected:
    TempFiles       files;
    cpanel_category cat;

    void SetUp() override
    {
        cp_network_close(&network_state);
        alert_count = 0;
        memset(&cat, 0, sizeof(cat));
        cat.tab_count = 7;
        cat.w         = 480;
        cat.h         = 340;

        cp_strings[CP_STR_NET_CARD_LINE1]        = "line";
        cp_strings[CP_STR_NET_CARD_LINE2]        = "line";
        cp_strings[CP_STR_NET_CARD_LINE3]        = "line";
        cp_strings[CP_STR_NET_WIFI_LINE1]        = "line";
        cp_strings[CP_STR_NET_WIFI_LINE2]        = "line";
        cp_strings[CP_STR_NET_WIFI_LINE3]        = "line";
        cp_strings[CP_STR_NET_CLIENT_LINE1]      = "line";
        cp_strings[CP_STR_NET_CLIENT_LINE2]      = "line";
        cp_strings[CP_STR_NET_CLIENT_LINE3]      = "line";
        cp_strings[CP_STR_NET_SERVER_LINE1]      = "line";
        cp_strings[CP_STR_NET_SERVER_LINE2]      = "line";
        cp_strings[CP_STR_NET_SERVER_LINE3]      = "line";
        cp_strings[CP_STR_NET_CARD_LABEL]        = "The address of %s.SYS's card:";
        cp_strings[CP_STR_NET_DHCP]              = "&DHCP: a server lends the address (the default)";
        cp_strings[CP_STR_NET_FIXED]             = "A &fixed address, typed in the fields below";
        cp_strings[CP_STR_NET_ADDRESS]           = "IP address:";
        cp_strings[CP_STR_NET_NETMASK]           = "Subnet mask:";
        cp_strings[CP_STR_NET_ROUTER]            = "Router (gateway):";
        cp_strings[CP_STR_NET_DNS]               = "DNS servers:";
        cp_strings[CP_STR_NET_NO_CARD]           = "No such card: load its driver with Hardware first.";
        cp_strings[CP_STR_NET_WIFI_LABEL]        = "Networks, tried in order:";
        cp_strings[CP_STR_NET_REMOVE]            = "&Remove";
        cp_strings[CP_STR_NET_UP]                = "&Up";
        cp_strings[CP_STR_NET_DOWN]              = "Do&wn";
        cp_strings[CP_STR_NET_WIFI_NAME]         = "Network name:";
        cp_strings[CP_STR_NET_WIFI_PASS]         = "Passphrase:";
        cp_strings[CP_STR_NET_ADD]               = "&Add";
        cp_strings[CP_STR_NET_NO_WIFI]           = "No Wi-Fi card: load its driver with Hardware first.";
        cp_strings[CP_STR_NET_WIFI_NAME_INVALID] = "The network's name has 1 to 32 characters,\nas NET SCAN shows it.";
        cp_strings[CP_STR_NET_WIFI_PASS_INVALID] = "The passphrase has up to 64 characters.";
        cp_strings[CP_STR_NET_WIFI_FULL]         = "NET.CFG keeps up to 16 Wi-Fi networks.";
        cp_strings[CP_STR_NET_PASSPHRASE]        = "passphrase";
        cp_strings[CP_STR_NET_OPEN]              = "open network";
        cp_strings[CP_STR_NET_CLIENT_LABEL]      = "Load the network client at start-up:";
        cp_strings[CP_STR_NET_NO]                = "&No";
        cp_strings[CP_STR_NET_CLIENT_YES]        = "&Yes: SMB.IFS in CONFIG.SYS";
        cp_strings[CP_STR_NET_SERVER_LABEL]      = "Start the file server at start-up:";
        cp_strings[CP_STR_NET_SERVER_YES]        = "&Yes: SERVER in AUTOEXEC.BAT";
        cp_strings[CP_STR_NET_ADDRESS_INVALID]   = "The address must be four numbers from 0 to 255.";
        cp_strings[CP_STR_NET_NETMASK_INVALID]   = "The subnet mask must be four numbers from 0 to 255.";
        cp_strings[CP_STR_NET_ROUTER_INVALID]    = "The router must be an address, or nothing for none.";
        cp_strings[CP_STR_NET_DNS_INVALID]       = "The DNS servers must be up to three addresses.";
        cp_strings[CP_STR_BTN_OK]                = "OK";
    }

    void TearDown() override
    {
        cp_network_close(&network_state);
        for(int i = 1; i < CP_STR_COUNT; i++) cp_strings[i] = nullptr;
    }

    /** Opens the three files with their contents and reads the settings. */
    void open(const std::string &netcfg, const std::string &config, const std::string &autoexec)
    {
        TempFiles::write(files.netcfg, netcfg);
        TempFiles::write(files.config, config);
        TempFiles::write(files.autoexec, autoexec);
        ASSERT_TRUE(cp_network_open_files(&network_state, files.netcfg, files.netcfg_backup, files.config,
                                          files.config_backup, files.autoexec, files.autoexec_backup, "C:\\DOS64"));
        cp_network_read_settings(&network_state);
    }

    int build(int tab, sap_object *objs, int cap = 20) { return cp_network_build(nullptr, &cat, tab, objs, cap); }
};

const char *const two_cards_config = "DEVICE=C:\\DOS64\\E1000E.SYS\r\nDEVICE=C:\\DOS64\\NE2000.SYS /IO:300 /IRQ:5\r\n";

const char *const two_sections_netcfg = "Protocol TCPIP\r\n"
                                        "    Bind E1000E\r\n"
                                        "    IP_Address 192.168.1.20\r\n"
                                        "    IP_Netmask 255.255.255.0\r\n"
                                        "    IP_Router 192.168.1.1\r\n"
                                        "    DNS_Server 192.168.1.1\r\n"
                                        "    DNS_Server 8.8.8.8\r\n"
                                        "    Host_Name dos64\r\n"
                                        "\r\n"
                                        "Protocol TCPIP\r\n"
                                        "    IP_Address DHCP\r\n";
}  // namespace

TEST_F(NetworkTest, ReadsCardsAsConfigureDoes)
{
    open(two_sections_netcfg, two_cards_config, "REM keep\r\n");

    // The drivers CONFIG.SYS loads, in NETDRIVERS' order: E1000E before NE2000.
    ASSERT_EQ(network_state.count, 2u);
    EXPECT_STREQ(network_state.names[0], "E1000E");
    EXPECT_STREQ(network_state.names[1], "NE2000");

    // The section Bind names, with its options this category does not ask for kept.
    EXPECT_EQ(network_state.cards[0].fixed, 1u);
    EXPECT_STREQ(network_state.cards[0].address, "192.168.1.20");
    EXPECT_STREQ(network_state.cards[0].netmask, "255.255.255.0");
    EXPECT_STREQ(network_state.cards[0].router, "192.168.1.1");
    EXPECT_STREQ(network_state.cards[0].dns, "192.168.1.1 8.8.8.8");
    ASSERT_EQ(network_state.extra_count[0], 1u);
    EXPECT_STREQ(network_state.extras[0][0], "Host_Name dos64");

    // The card no section names takes the first section without Bind.
    EXPECT_EQ(network_state.cards[1].fixed, 0u);
    EXPECT_STREQ(network_state.cards[1].address, "");

    EXPECT_FALSE(network_state.has_wifi);
    EXPECT_EQ(network_state.client, 0u);
    EXPECT_EQ(network_state.server, 0u);
}

TEST_F(NetworkTest, UnboundSectionsAreTakenInOrder)
{
    open("Protocol TCPIP\r\n    IP_Address 10.0.0.1\r\n    IP_Netmask 255.0.0.0\r\n\r\n"
         "Protocol TCPIP\r\n    IP_Address DHCP\r\n",
         two_cards_config, "REM keep\r\n");

    ASSERT_EQ(network_state.count, 2u);
    EXPECT_EQ(network_state.cards[0].fixed, 1u);
    EXPECT_STREQ(network_state.cards[0].address, "10.0.0.1");
    EXPECT_EQ(network_state.cards[1].fixed, 0u);
}

TEST_F(NetworkTest, DhcpWhenNetcfgHasNoSections)
{
    open("REM keep\r\n", "DEVICE=C:\\DOS64\\E1000E.SYS\r\n", "REM keep\r\n");

    ASSERT_EQ(network_state.count, 1u);
    EXPECT_EQ(network_state.cards[0].fixed, 0u);
    EXPECT_STREQ(network_state.cards[0].address, "");
    EXPECT_STREQ(network_state.cards[0].netmask, "");
}

TEST_F(NetworkTest, UnchangedApplyWritesNothing)
{
    open(two_sections_netcfg, two_cards_config, "REM keep\r\n");

    EXPECT_EQ(cp_network_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.netcfg), two_sections_netcfg);
    EXPECT_EQ(TempFiles::read(files.config), two_cards_config);
    EXPECT_FALSE(TempFiles::exists(files.netcfg_backup));
    EXPECT_FALSE(TempFiles::exists(files.config_backup));
    EXPECT_FALSE(TempFiles::exists(files.autoexec_backup));
    EXPECT_EQ(alert_count, 0);
}

TEST_F(NetworkTest, ApplyWritesEveryCardsSection)
{
    open(two_sections_netcfg, two_cards_config, "REM keep\r\n");

    // The second card changes: every card gets a section of its own, and the first one's extras are kept.
    network_state.cards[1].fixed = 1;
    strcpy(network_state.cards[1].address, "10.0.0.5");
    strcpy(network_state.cards[1].netmask, "255.0.0.0");
    strcpy(network_state.cards[1].dns, "10.0.0.1");

    ASSERT_EQ(cp_network_apply(nullptr, nullptr), 0);

    EXPECT_EQ(TempFiles::read(files.netcfg), "Protocol TCPIP\r\n"
                                             "    Bind E1000E\r\n"
                                             "    IP_Address 192.168.1.20\r\n"
                                             "    IP_Netmask 255.255.255.0\r\n"
                                             "    IP_Router 192.168.1.1\r\n"
                                             "    DNS_Server 192.168.1.1\r\n"
                                             "    DNS_Server 8.8.8.8\r\n"
                                             "    Host_Name dos64\r\n"
                                             "\r\n"
                                             "Protocol TCPIP\r\n"
                                             "    Bind NE2000\r\n"
                                             "    IP_Address 10.0.0.5\r\n"
                                             "    IP_Netmask 255.0.0.0\r\n"
                                             "    DNS_Server 10.0.0.1\r\n");
    EXPECT_EQ(TempFiles::read(files.netcfg_backup), two_sections_netcfg);
    EXPECT_EQ(alert_count, 0);
}

TEST_F(NetworkTest, AllDhcpAndNoExtrasNeedsNoSections)
{
    const std::string netcfg =
        "Protocol TCPIP\r\n    Bind E1000E\r\n    IP_Address 192.168.1.20\r\n    IP_Netmask 255.255.255.0\r\n";

    open(netcfg, "DEVICE=C:\\DOS64\\E1000E.SYS\r\n", "REM keep\r\n");

    ASSERT_EQ(network_state.count, 1u);
    ASSERT_EQ(network_state.cards[0].fixed, 1u);

    network_state.cards[0].fixed = 0;

    ASSERT_EQ(cp_network_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.netcfg), "");
    EXPECT_EQ(TempFiles::read(files.netcfg_backup), netcfg);
}

TEST_F(NetworkTest, BadCardSettingsWriteNothing)
{
    const std::string netcfg = "REM keep\r\n";
    const std::string config = "DEVICE=C:\\DOS64\\E1000E.SYS\r\n";

    open(netcfg, config, "REM keep\r\n");

    network_state.cards[0].fixed = 1;
    strcpy(network_state.cards[0].netmask, "255.255.255.0");

    strcpy(network_state.cards[0].address, "999.1.1.1");
    EXPECT_EQ(cp_network_apply(nullptr, nullptr), 1);

    strcpy(network_state.cards[0].address, "0.0.0.0");
    EXPECT_EQ(cp_network_apply(nullptr, nullptr), 1);

    strcpy(network_state.cards[0].address, "192.168.1.20");
    strcpy(network_state.cards[0].netmask, "255.255.255");
    EXPECT_EQ(cp_network_apply(nullptr, nullptr), 1);

    strcpy(network_state.cards[0].netmask, "255.255.255.0");
    strcpy(network_state.cards[0].router, "router");
    EXPECT_EQ(cp_network_apply(nullptr, nullptr), 1);

    strcpy(network_state.cards[0].router, "");
    strcpy(network_state.cards[0].dns, "1.1.1.1 2.2.2.2 3.3.3.3 4.4.4.4");
    EXPECT_EQ(cp_network_apply(nullptr, nullptr), 1);

    EXPECT_EQ(alert_count, 5);
    EXPECT_EQ(TempFiles::read(files.netcfg), netcfg);
    EXPECT_EQ(TempFiles::read(files.config), config);
    EXPECT_FALSE(TempFiles::exists(files.netcfg_backup));

    // A DHCP card's fields are not validated: they are not written.
    network_state.cards[0].fixed = 0;
    EXPECT_EQ(cp_network_apply(nullptr, nullptr), 0);
}

TEST_F(NetworkTest, ClientAndServerWriteTheirLines)
{
    open("REM keep\r\n", "DEVICE=C:\\DOS64\\E1000E.SYS\r\n", "REM keep\r\n");

    network_state.client = 1;
    network_state.server = 1;

    ASSERT_EQ(cp_network_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.config), "DEVICE=C:\\DOS64\\E1000E.SYS\r\nIFS=C:\\DOS64\\SMB.IFS\r\n");
    EXPECT_EQ(TempFiles::read(files.autoexec), "REM keep\r\nSERVER /Q\r\n");

    // Taking them out removes the lines, and NET START SERVER too.
    open("REM keep\r\n", "DEVICE=C:\\DOS64\\E1000E.SYS\r\nIFS=C:\\DOS64\\SMB.IFS\r\n",
         "REM keep\r\nSERVER /Q\r\nNET START SERVER\r\n");

    ASSERT_EQ(network_state.client, 1u);
    ASSERT_EQ(network_state.server, 1u);

    network_state.client = 0;
    network_state.server = 0;

    ASSERT_EQ(cp_network_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.config), "DEVICE=C:\\DOS64\\E1000E.SYS\r\n");
    EXPECT_EQ(TempFiles::read(files.autoexec), "REM keep\r\n");
}

TEST_F(NetworkTest, AnOldSmbSysDeviceLineBecomesAnIfsLine)
{
    open("REM keep\r\n", "DEVICE=C:\\DOS64\\E1000E.SYS\r\nDEVICE=C:\\DOS64\\SMB.SYS\r\n", "REM keep\r\n");

    // The old DEVICE= line already loads the client; OK replaces it with the IFS= line, as CONFIGURE does.
    ASSERT_EQ(network_state.client, 1u);
    ASSERT_EQ(cp_network_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.config), "DEVICE=C:\\DOS64\\E1000E.SYS\r\nIFS=C:\\DOS64\\SMB.IFS\r\n");
}

TEST_F(NetworkTest, WifiNetworksAreListedAndEdited)
{
    open("Wi-Fi\r\n    Network \"Claunia.com\" Passphrase \"correct horse\"\r\n    Network \"Cafe\"\r\n",
         "DEVICE=C:\\DOS64\\RTL8XXXU.SYS\r\n", "REM keep\r\n");

    ASSERT_TRUE(network_state.has_wifi);
    ASSERT_EQ(network_state.wifi_count, 2u);
    EXPECT_EQ(network_state.wifi[0].ssid_length, 11u);
    EXPECT_EQ(network_state.wifi[0].passphrase_length, 13u);
    EXPECT_EQ(network_state.wifi[1].passphrase_length, 0u);

    sap_object objs[20];

    ASSERT_EQ(build(CP_NET_TAB_WIFI, objs), 13);
    EXPECT_NE(strstr(network_state.wifi_list_text, "Claunia.com"), nullptr);
    EXPECT_NE(strstr(network_state.wifi_list_text, "passphrase"), nullptr);
    EXPECT_NE(strstr(network_state.wifi_list_text, "open network"), nullptr);
    EXPECT_TRUE(objs[11].flags & SAP_OBJ_FLAG_SECRET);   // The passphrase is never shown as typed (D431).
    EXPECT_FALSE(objs[9].flags & SAP_OBJ_FLAG_SECRET);   // The network name is not secret.

    // Add appends a network and clears the fields.
    strcpy(network_state.wifi_name, "Home");
    strcpy(network_state.wifi_pass, "secret");
    cp_network_command(nullptr, &cat, CP_NET_TAB_WIFI, CP_NET_CMD_ADD);

    ASSERT_EQ(network_state.wifi_count, 3u);
    EXPECT_EQ(network_state.wifi[2].ssid_length, 4u);
    EXPECT_STREQ(network_state.wifi[2].passphrase, "secret");
    EXPECT_TRUE(network_state.wifi_changed);
    EXPECT_STREQ(network_state.wifi_name, "");
    EXPECT_STREQ(network_state.wifi_pass, "");
    EXPECT_EQ(alert_count, 0);

    // Add of a name already there replaces it in its place.
    strcpy(network_state.wifi_name, "Cafe");
    strcpy(network_state.wifi_pass, "latte");
    cp_network_command(nullptr, &cat, CP_NET_TAB_WIFI, CP_NET_CMD_ADD);

    ASSERT_EQ(network_state.wifi_count, 3u);
    EXPECT_STREQ(network_state.wifi[1].passphrase, "latte");

    // Remove and the moves.
    network_state.wifi_selected = 0;
    cp_network_command(nullptr, &cat, CP_NET_TAB_WIFI, CP_NET_CMD_REMOVE);
    ASSERT_EQ(network_state.wifi_count, 2u);
    EXPECT_EQ(network_state.wifi[0].ssid_length, 4u);  // Cafe

    network_state.wifi_selected = 1;
    cp_network_command(nullptr, &cat, CP_NET_TAB_WIFI, CP_NET_CMD_UP);
    EXPECT_EQ(network_state.wifi_selected, 0);
    EXPECT_EQ(network_state.wifi[0].ssid_length, 4u);  // Home moved up

    // OK writes the networks back into NET.CFG's Wi-Fi section.
    ASSERT_EQ(cp_network_apply(nullptr, nullptr), 0);

    const std::string written = TempFiles::read(files.netcfg);

    EXPECT_NE(written.find("Network \"Home\" Passphrase \"secret\""), std::string::npos);
    EXPECT_NE(written.find("Network \"Cafe\" Passphrase \"latte\""), std::string::npos);
    EXPECT_EQ(written.find("Claunia.com"), std::string::npos);
}

TEST_F(NetworkTest, BadWifiNetworksAreRefused)
{
    open("REM keep\r\n", "DEVICE=C:\\DOS64\\RTL8XXXU.SYS\r\n", "REM keep\r\n");

    ASSERT_TRUE(network_state.has_wifi);
    ASSERT_EQ(network_state.wifi_count, 0u);

    cp_network_command(nullptr, &cat, CP_NET_TAB_WIFI, CP_NET_CMD_ADD);  // no name
    EXPECT_EQ(alert_count, 1);

    strcpy(network_state.wifi_name, "012345678901234567890123456789012");  // 33 characters
    cp_network_command(nullptr, &cat, CP_NET_TAB_WIFI, CP_NET_CMD_ADD);
    EXPECT_EQ(alert_count, 2);

    strcpy(network_state.wifi_name, "Home");
    strcpy(network_state.wifi_pass, "01234567890123456789012345678901234567890123456789012345678901234");  // 65
    cp_network_command(nullptr, &cat, CP_NET_TAB_WIFI, CP_NET_CMD_ADD);
    EXPECT_EQ(alert_count, 3);

    EXPECT_EQ(network_state.wifi_count, 0u);
    EXPECT_EQ(TempFiles::read(files.netcfg), "REM keep\r\n");
}

TEST_F(NetworkTest, SyncCopiesCardFieldsAndRadios)
{
    open("REM keep\r\n", "DEVICE=C:\\DOS64\\E1000E.SYS\r\n", "REM keep\r\n");

    ASSERT_EQ(network_state.count, 1u);

    sap_object objs[20];

    ASSERT_EQ(build(CP_NET_TAB_CARD1, objs), 14);
    EXPECT_EQ(objs[4].kind, SAP_OBJ_RADIO);
    EXPECT_TRUE(objs[4].state & SAP_OBJ_STATE_CHECKED);  // DHCP

    strcpy(network_state.fields[0][0].text, "10.1.2.3");
    objs[4].state = 0;
    objs[5].state = SAP_OBJ_STATE_CHECKED;
    cp_network_sync(nullptr, &cat, CP_NET_TAB_CARD1, objs, 14);

    EXPECT_STREQ(network_state.cards[0].address, "10.1.2.3");
    EXPECT_EQ(network_state.cards[0].fixed, 1u);

    // The mask's usual value appears when the fixed address is chosen.
    ASSERT_EQ(build(CP_NET_TAB_CARD1, objs), 14);
    EXPECT_STREQ(network_state.cards[0].netmask, "255.255.255.0");
    EXPECT_STREQ(network_state.fields[0][1].text, "255.255.255.0");
}

TEST_F(NetworkTest, TabsShowNotesWhenThereIsNoCard)
{
    open("REM keep\r\n", "REM keep\r\n", "REM keep\r\n");

    ASSERT_EQ(network_state.count, 0u);

    sap_object objs[20];

    EXPECT_EQ(build(CP_NET_TAB_CARD1, objs), 4);
    EXPECT_STREQ(objs[3].text, "No such card: load its driver with Hardware first.");
    EXPECT_EQ(build(CP_NET_TAB_CARD4, objs), 4);
    EXPECT_EQ(build(CP_NET_TAB_CLIENT, objs), 4);
    EXPECT_EQ(build(CP_NET_TAB_SERVER, objs), 4);
    EXPECT_EQ(build(CP_NET_TAB_WIFI, objs), 4);
    EXPECT_STREQ(objs[3].text, "No Wi-Fi card: load its driver with Hardware first.");
}
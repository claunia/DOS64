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
 * @file serial_tests.cpp
 * @brief Host tests of CPANEL's Serial ports category: the ports' MODE lines, the log's COM1 and QEMUGA.
 */

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include <dos64.h>

#include "../../../apps/cpanel/serial.h"

namespace
{
int alert_count = 0;

dos64_port_settings stub_ports[4];
bool                stub_present[4];
}  // namespace

extern "C"
{
    const char *cp_strings[CP_STR_COUNT] = {};

    dos64_pib *dos64_get_pib(void) { return NULL; }

    // efiboot.h has no extern "C" guards, so the stub is declared here with the C linkage serial.c calls it with.
    uint8_t *efiboot_read_file(const char *path, size_t *size);

    uint8_t *efiboot_read_file(const char *path, size_t *size)
    {
        (void)path;
        *size = 0;
        return NULL;
    }

    int64_t dos64_port_get(unsigned port, dos64_port_settings *settings)
    {
        if(port < DOS64_PORT_COM1 || port >= DOS64_PORT_COM1 + 4) return -1;

        unsigned n = port - DOS64_PORT_COM1;

        if(!stub_present[n]) return -1;

        *settings = stub_ports[n];
        return 0;
    }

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
    char autoexec[80], autoexec_backup[80];

    TempFiles()
    {
        static int counter = 0;
        int        id      = counter++;

        snprintf(autoexec, sizeof(autoexec), "/tmp/dos64-cpanel-serial-%d-%d-autoexec.bat", (int)getpid(), id);
        snprintf(autoexec_backup, sizeof(autoexec_backup), "%s.bak", autoexec);

        for(const char *path : {autoexec, autoexec_backup}) std::remove(path);
    }

    ~TempFiles()
    {
        for(const char *path : {autoexec, autoexec_backup}) std::remove(path);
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

/** Hands the stub a port the kernel finds, with its current settings. */
static void set_port(unsigned n, uint32_t baud, uint8_t parity, uint8_t data, uint8_t stop_halves, uint8_t flow,
                     uint8_t rts, uint16_t timeout)
{
    memset(&stub_ports[n], 0, sizeof(stub_ports[n]));
    stub_ports[n].present     = 1;
    stub_ports[n].baud        = baud;
    stub_ports[n].parity      = parity;
    stub_ports[n].data_bits   = data;
    stub_ports[n].stop_halves = stop_halves;
    stub_ports[n].flow        = flow;
    stub_ports[n].rts         = rts;
    stub_ports[n].timeout     = timeout;
    stub_present[n]           = true;
}

class SerialTest : public ::testing::Test
{
protected:
    TempFiles       files;
    cpanel_category cat;

    void SetUp() override
    {
        cp_serial_close(&serial_state);
        alert_count = 0;
        memset(stub_ports, 0, sizeof(stub_ports));
        memset(stub_present, 0, sizeof(stub_present));
        memset(&cat, 0, sizeof(cat));
        cat.tab_count = 5;
        cat.w         = 480;
        cat.h         = 340;

        cp_strings[CP_STR_SER_LINE1]             = "line";
        cp_strings[CP_STR_SER_LINE2]             = "line";
        cp_strings[CP_STR_SER_LINE3]             = "line";
        cp_strings[CP_STR_SER_AGENT_LINE1]       = "line";
        cp_strings[CP_STR_SER_AGENT_LINE2]       = "line";
        cp_strings[CP_STR_SER_AGENT_LINE3]       = "line";
        cp_strings[CP_STR_SER_SPEED]             = "Speed (baud):";
        cp_strings[CP_STR_SER_PARITY]            = "Parity (N,E,O,M,S):";
        cp_strings[CP_STR_SER_DATA]              = "Data bits (5-8):";
        cp_strings[CP_STR_SER_STOP]              = "Stop bits (1,1.5,2):";
        cp_strings[CP_STR_SER_FLOW]              = "Flow (N,X,H):";
        cp_strings[CP_STR_SER_TIMEOUT]           = "Timeout (seconds):";
        cp_strings[CP_STR_SER_NO_PORT]           = "The kernel finds no such port.";
        cp_strings[CP_STR_SER_COM1_LOG]          = "COM1 carries the kernel's log (Loader's Log tab).";
        cp_strings[CP_STR_SER_AGENT_LABEL]       = "QEMU's guest agent:";
        cp_strings[CP_STR_SER_AGENT_NONE]        = "&Do not answer the host";
        cp_strings[CP_STR_SER_AGENT_VIRTIO]      = "On the &virtio console port: QEMUGA /Q";
        cp_strings[CP_STR_SER_AGENT_COM1]        = "On COM&1: QEMUGA /COM:1 /Q";
        cp_strings[CP_STR_SER_AGENT_COM2]        = "On COM&2: QEMUGA /COM:2 /Q";
        cp_strings[CP_STR_SER_AGENT_COM3]        = "On COM&3: QEMUGA /COM:3 /Q";
        cp_strings[CP_STR_SER_AGENT_COM4]        = "On COM&4: QEMUGA /COM:4 /Q";
        cp_strings[CP_STR_SER_SPEED_INVALID]     = "The speed must be one of 110 ... 115200.";
        cp_strings[CP_STR_SER_PARITY_INVALID]    = "The parity must be N, E, O, M or S.";
        cp_strings[CP_STR_SER_DATA_INVALID]      = "The data bits must be 5, 6, 7 or 8.";
        cp_strings[CP_STR_SER_STOP_INVALID]      = "The stop bits must be 1, 1.5 or 2.";
        cp_strings[CP_STR_SER_STOP_DATA_INVALID] = "1.5 stop bits go with 5 data bits only.";
        cp_strings[CP_STR_SER_FLOW_INVALID]      = "The flow control must be N, X or H.";
        cp_strings[CP_STR_SER_TIMEOUT_INVALID]   = "The timeout must be from 1 to 3600 seconds, or nothing.";
        cp_strings[CP_STR_BTN_OK]                = "OK";
    }

    void TearDown() override
    {
        cp_serial_close(&serial_state);
        for(int i = 1; i < CP_STR_COUNT; i++) cp_strings[i] = nullptr;
    }

    /** Opens AUTOEXEC.BAT with @p content and reads the settings from the stub's ports. */
    void open(const std::string &autoexec)
    {
        TempFiles::write(files.autoexec, autoexec);
        ASSERT_TRUE(cp_serial_open_files(&serial_state, files.autoexec, files.autoexec_backup));
        cp_serial_read_settings(&serial_state);
    }

    /** Sets the log's destination from LOADER.INI's bytes. */
    void read_log(const char *bytes) { cp_serial_read_log(&serial_state, bytes, bytes ? strlen(bytes) : 0); }

    int build(int tab, sap_object *objs, int cap = 20) { return cp_serial_build(nullptr, &cat, tab, objs, cap); }
};
}  // namespace

TEST_F(SerialTest, ReadsPortsAsConfigureDoes)
{
    set_port(0, 9600, 0, 8, 2, 0, 0, 0);
    set_port(1, 2400, 0, 8, 2, 0, 0, 0);
    open("MODE COM2 BAUD=19200 PARITY=E DATA=7 STOP=2 XON=ON OCTS=OFF RTS=ON TO=5 RETRY=3\r\nQEMUGA /COM:2 /Q\r\n");

    ASSERT_TRUE(serial_state.present[0]);
    ASSERT_TRUE(serial_state.present[1]);
    EXPECT_FALSE(serial_state.present[2]);

    // COM1 has no MODE line: what the port is set to now.
    EXPECT_STREQ(serial_state.ports[0].baud, "9600");
    EXPECT_STREQ(serial_state.ports[0].parity, "N");
    EXPECT_STREQ(serial_state.ports[0].data, "8");
    EXPECT_STREQ(serial_state.ports[0].stop, "1");
    EXPECT_STREQ(serial_state.ports[0].flow, "N");
    EXPECT_STREQ(serial_state.ports[0].timeout, "");

    // COM2's MODE line over what the port has, and the switches left alone kept.
    EXPECT_STREQ(serial_state.ports[1].baud, "19200");
    EXPECT_STREQ(serial_state.ports[1].parity, "E");
    EXPECT_STREQ(serial_state.ports[1].data, "7");
    EXPECT_STREQ(serial_state.ports[1].stop, "2");
    EXPECT_STREQ(serial_state.ports[1].flow, "X");
    EXPECT_STREQ(serial_state.ports[1].timeout, "5");
    EXPECT_STREQ(serial_state.rest[1], "RETRY=3");

    EXPECT_EQ(serial_state.agent, 3u);  // /COM:2
    EXPECT_EQ(serial_state.was_agent, 3u);
    EXPECT_STREQ(serial_state.was[1].baud, "19200");
    EXPECT_STREQ(serial_state.was[1].flow, "X");
}

TEST_F(SerialTest, OldModeFormAndSpeedExpansion)
{
    set_port(0, 9600, 0, 8, 2, 0, 0, 0);
    open("MODE COM1 96,N,8,1,3\r\n");

    // The old baud,parity,data,stop,retry form, and 96 expanded to 9600.
    EXPECT_STREQ(serial_state.ports[0].baud, "9600");
    EXPECT_STREQ(serial_state.ports[0].parity, "N");
    EXPECT_STREQ(serial_state.ports[0].data, "8");
    EXPECT_STREQ(serial_state.ports[0].stop, "1");
    EXPECT_STREQ(serial_state.rest[0], "RETRY=3");
}

/* 11 is MODE's 110, not the start of 115200, and 115 is 115200's own short form. */
TEST_F(SerialTest, ShortSpeedsAreMODEs)
{
    set_port(0, 9600, 0, 8, 2, 0, 0, 0);
    set_port(1, 9600, 0, 8, 2, 0, 0, 0);
    open("MODE COM1 11,N,8,1\r\nMODE COM2 BAUD=115\r\n");

    EXPECT_STREQ(serial_state.ports[0].baud, "110");
    EXPECT_STREQ(serial_state.ports[1].baud, "115200");
}

TEST_F(SerialTest, Com1TabFollowsTheLog)
{
    set_port(0, 9600, 0, 8, 2, 0, 0, 0);
    open("REM keep\r\n");

    sap_object objs[20];

    // The log to COM1, the default: the tab shows where to send it elsewhere.
    read_log("log=serial\r\n");
    EXPECT_TRUE(serial_state.com1_log);
    EXPECT_EQ(build(CP_SER_TAB_COM1, objs), 4);
    EXPECT_STREQ(objs[3].text, "COM1 carries the kernel's log (Loader's Log tab).");

    read_log("log=both\r\n");
    EXPECT_TRUE(serial_state.com1_log);
    EXPECT_EQ(build(CP_SER_TAB_COM1, objs), 4);

    read_log("log=screen\r\n");
    EXPECT_FALSE(serial_state.com1_log);
    EXPECT_EQ(build(CP_SER_TAB_COM1, objs), 15);
    EXPECT_EQ(objs[4].kind, SAP_OBJ_FIELD);

    read_log("log=none\r\n");
    EXPECT_FALSE(serial_state.com1_log);

    read_log("resolution=1280x960\r\n");  // no log= key: the default
    EXPECT_TRUE(serial_state.com1_log);

    read_log(nullptr);  // no LOADER.INI: the default
    EXPECT_TRUE(serial_state.com1_log);
}

TEST_F(SerialTest, NoPortShowsANote)
{
    open("REM keep\r\n");

    sap_object objs[20];

    for(int tab = CP_SER_TAB_COM1; tab <= CP_SER_TAB_COM4; tab++)
    {
        EXPECT_EQ(build(tab, objs), 4);
        EXPECT_STREQ(objs[3].text, "The kernel finds no such port.");
    }
}

TEST_F(SerialTest, ApplyWritesTheModeLine)
{
    set_port(0, 9600, 0, 8, 2, 0, 0, 0);
    open("REM keep\r\n");
    read_log("log=screen\r\n");

    strcpy(serial_state.ports[0].baud, "19200");
    strcpy(serial_state.ports[0].flow, "H");
    strcpy(serial_state.ports[0].timeout, "5");

    ASSERT_EQ(cp_serial_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec),
              "REM keep\r\nMODE COM1 BAUD=19200 PARITY=N DATA=8 STOP=1 XON=OFF OCTS=ON RTS=HS TO=5\r\n");
    EXPECT_EQ(TempFiles::read(files.autoexec_backup), "REM keep\r\n");
    EXPECT_EQ(alert_count, 0);

    // The other flow choices, and an empty timeout.
    open("REM keep\r\n");
    read_log("log=screen\r\n");
    strcpy(serial_state.ports[0].baud, "38400");
    strcpy(serial_state.ports[0].flow, "X");

    ASSERT_EQ(cp_serial_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec),
              "REM keep\r\nMODE COM1 BAUD=38400 PARITY=N DATA=8 STOP=1 XON=ON OCTS=OFF RTS=ON TO=OFF\r\n");

    open("REM keep\r\n");
    read_log("log=screen\r\n");
    strcpy(serial_state.ports[0].baud, "57600");

    ASSERT_EQ(cp_serial_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec),
              "REM keep\r\nMODE COM1 BAUD=57600 PARITY=N DATA=8 STOP=1 XON=OFF OCTS=OFF RTS=ON TO=OFF\r\n");
}

TEST_F(SerialTest, ApplyKeepsTheOtherSwitches)
{
    set_port(0, 9600, 0, 8, 2, 0, 0, 0);
    open("MODE COM1 BAUD=9600 PARITY=N DATA=8 STOP=1 XON=OFF OCTS=OFF RTS=ON TO=OFF RETRY=3\r\n");
    read_log("log=screen\r\n");

    strcpy(serial_state.ports[0].baud, "19200");

    ASSERT_EQ(cp_serial_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec),
              "MODE COM1 BAUD=19200 PARITY=N DATA=8 STOP=1 XON=OFF OCTS=OFF RTS=ON TO=OFF RETRY=3\r\n");
}

TEST_F(SerialTest, UnchangedApplyWritesNothing)
{
    set_port(0, 9600, 0, 8, 2, 0, 0, 0);
    const std::string autoexec = "MODE COM1 BAUD=9600 PARITY=N DATA=8 STOP=1 XON=OFF OCTS=OFF RTS=ON TO=OFF\r\n";

    open(autoexec);

    EXPECT_EQ(cp_serial_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec), autoexec);
    EXPECT_FALSE(TempFiles::exists(files.autoexec_backup));
    EXPECT_EQ(alert_count, 0);
}

TEST_F(SerialTest, BadSettingsWriteNothing)
{
    set_port(0, 9600, 0, 8, 2, 0, 0, 0);
    open("REM keep\r\n");
    read_log("log=screen\r\n");

    strcpy(serial_state.ports[0].baud, "12345");
    EXPECT_EQ(cp_serial_apply(nullptr, nullptr), 1);

    strcpy(serial_state.ports[0].baud, "9600");
    strcpy(serial_state.ports[0].parity, "Q");
    EXPECT_EQ(cp_serial_apply(nullptr, nullptr), 1);

    strcpy(serial_state.ports[0].parity, "N");
    strcpy(serial_state.ports[0].data, "9");
    EXPECT_EQ(cp_serial_apply(nullptr, nullptr), 1);

    strcpy(serial_state.ports[0].data, "8");
    strcpy(serial_state.ports[0].stop, "3");
    EXPECT_EQ(cp_serial_apply(nullptr, nullptr), 1);

    strcpy(serial_state.ports[0].stop, "1.5");  // with 8 data bits
    EXPECT_EQ(cp_serial_apply(nullptr, nullptr), 1);

    strcpy(serial_state.ports[0].stop, "1");
    strcpy(serial_state.ports[0].flow, "Q");
    EXPECT_EQ(cp_serial_apply(nullptr, nullptr), 1);

    strcpy(serial_state.ports[0].flow, "N");
    strcpy(serial_state.ports[0].timeout, "0");
    EXPECT_EQ(cp_serial_apply(nullptr, nullptr), 1);

    strcpy(serial_state.ports[0].timeout, "3601");
    EXPECT_EQ(cp_serial_apply(nullptr, nullptr), 1);

    strcpy(serial_state.ports[0].timeout, "abc");
    EXPECT_EQ(cp_serial_apply(nullptr, nullptr), 1);

    EXPECT_EQ(alert_count, 9);
    EXPECT_EQ(TempFiles::read(files.autoexec), "REM keep\r\n");
    EXPECT_FALSE(TempFiles::exists(files.autoexec_backup));

    // A valid change writes.
    strcpy(serial_state.ports[0].baud, "19200");
    strcpy(serial_state.ports[0].timeout, "");
    EXPECT_EQ(cp_serial_apply(nullptr, nullptr), 0);
    EXPECT_NE(TempFiles::read(files.autoexec).find("MODE COM1 BAUD=19200"), std::string::npos);
}

TEST_F(SerialTest, AgentWritesAndRemovesItsLine)
{
    open("REM keep\r\n");

    EXPECT_EQ(serial_state.agent, 0u);

    serial_state.agent = 1;
    ASSERT_EQ(cp_serial_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec), "REM keep\r\nQEMUGA /Q\r\n");

    open("REM keep\r\nQEMUGA /Q\r\n");
    EXPECT_EQ(serial_state.agent, 1u);

    serial_state.agent = 3;  // COM2
    ASSERT_EQ(cp_serial_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec), "REM keep\r\nQEMUGA /COM:2 /Q\r\n");

    open("REM keep\r\nQEMUGA /COM:2 /Q\r\n");
    EXPECT_EQ(serial_state.agent, 3u);

    serial_state.agent = 0;
    ASSERT_EQ(cp_serial_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.autoexec), "REM keep\r\n");
}

TEST_F(SerialTest, SyncCopiesFieldsAndRadios)
{
    set_port(0, 9600, 0, 8, 2, 0, 0, 0);
    open("REM keep\r\n");
    read_log("log=screen\r\n");

    sap_object objs[20];

    ASSERT_EQ(build(CP_SER_TAB_COM1, objs), 15);
    strcpy(serial_state.fields[0][0].text, "38400");
    cp_serial_sync(nullptr, &cat, CP_SER_TAB_COM1, objs, 15);
    EXPECT_STREQ(serial_state.ports[0].baud, "38400");

    ASSERT_EQ(build(CP_SER_TAB_AGENT, objs), 10);
    EXPECT_TRUE(objs[4].state & SAP_OBJ_STATE_CHECKED);  // none, the default
    objs[4].state = 0;
    objs[6].state = SAP_OBJ_STATE_CHECKED;
    cp_serial_sync(nullptr, &cat, CP_SER_TAB_AGENT, objs, 10);
    EXPECT_EQ(serial_state.agent, 2u);  // COM1
}
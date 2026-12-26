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
 * @file hardware_tests.cpp
 * @brief Host tests of CPANEL's Hardware category: the driver list, the ISA cards' lines and the CONFIG.SYS edits.
 */

#include <cctype>
#include <cstdio>
#include <cstring>
#include <string>

#include <unistd.h>

#include <gtest/gtest.h>

#include "../../../apps/cpanel/hardware.h"

namespace
{
int alert_count = 0;
}  // namespace

extern "C"
{
    const char *cp_strings[CP_STR_COUNT] = {};

    dos64_pib *dos64_get_pib(void) { return NULL; }

    // The catalog's DOS64-only reader is never called by the tests, which hand the state its catalog.
    void hw_catalog_read(hw_catalog *catalog, const char *directory)
    {
        (void)catalog;
        (void)directory;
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
    char config[80], config_backup[80];

    TempFiles()
    {
        static int counter = 0;
        int        id      = counter++;

        snprintf(config, sizeof(config), "/tmp/dos64-cpanel-hardware-%d-%d-config.sys", (int)getpid(), id);
        snprintf(config_backup, sizeof(config_backup), "%s.bak", config);

        for(const char *path : {config, config_backup}) std::remove(path);
    }

    ~TempFiles()
    {
        for(const char *path : {config, config_backup}) std::remove(path);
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

/** Adds a driver that declares no hardware, so it fits nothing. */
static void add_driver(const char *name, bool usb = false)
{
    hw_driver *d = &hardware_state.catalog.drivers[hardware_state.catalog.driver_count++];

    snprintf(d->name, sizeof(d->name), "%s", name);
    d->first = hardware_state.catalog.match_count;
    d->count = 0;
    d->usb   = usb;
}

/** Adds a driver that fits one PCI network function of the machine, as hw_catalog_read() would list them. */
static void add_pci_driver(const char *name, uint16_t vendor, uint16_t device)
{
    dos64_pci_function *f = &hardware_state.catalog.pci[hardware_state.catalog.pci_count++];

    memset(f, 0, sizeof(*f));
    f->bus        = 0x00;
    f->device     = 0x1F;
    f->class_code = 0x02;  // network
    f->vendor_id  = vendor;
    f->device_id  = device;

    hw_driver *d = &hardware_state.catalog.drivers[hardware_state.catalog.driver_count++];

    snprintf(d->name, sizeof(d->name), "%s", name);
    d->first = hardware_state.catalog.match_count;
    d->count = 1;
    d->usb   = false;

    hw_match *m = &hardware_state.catalog.matches[hardware_state.catalog.match_count++];

    memset(m, 0, sizeof(*m));
    m->kind           = DOS64_HWIDS_PCI;
    m->pci.vendor     = vendor;
    m->pci.device     = device;
    m->pci.subvendor  = DOS64_HWIDS_ANY;
    m->pci.subdevice  = DOS64_HWIDS_ANY;
    m->pci.class_mask = 0;
}

class HardwareTest : public ::testing::Test
{
protected:
    TempFiles       files;
    cpanel_category cat;

    void SetUp() override
    {
        cp_hardware_close(&hardware_state);
        alert_count = 0;
        memset(&cat, 0, sizeof(cat));
        cat.tab_count = 4;
        cat.w         = 480;
        cat.h         = 300;

        cp_strings[CP_STR_HW_NO_HARDWARE]       = "no such hardware found";
        cp_strings[CP_STR_HW_USB_ABSENT]        = "its USB device is not plugged in now";
        cp_strings[CP_STR_HW_WD8003_LABEL]      = "an ISA card, by its port";
        cp_strings[CP_STR_HW_MARK_SET]          = "[X]";
        cp_strings[CP_STR_HW_MARK_CLEAR]        = "[ ]";
        cp_strings[CP_STR_HW_DRIVERS_LABEL]     = "Drivers to load:";
        cp_strings[CP_STR_HW_TOGGLE]            = "&Check / clear";
        cp_strings[CP_STR_HW_NE2000_PORT_LABEL] = "ISA card's I/O port, 100-3E0:";
        cp_strings[CP_STR_HW_IRQ_LABEL]         = "IRQ, 0-15, empty for none:";
        cp_strings[CP_STR_HW_WD8003_PORT_LABEL] = "Card's I/O port, 100-3E0:";
        cp_strings[CP_STR_HW_MEMORY_LABEL]      = "Shared memory, D000 or D0000:";
        cp_strings[CP_STR_HW_NE2000_NOTE]       = "Check NE2000.SYS on the Drivers tab first.";
        cp_strings[CP_STR_HW_WD8003_NOTE]       = "Check WD8003.SYS on the Drivers tab first.";
        cp_strings[CP_STR_HW_TG3_NOTE]          = "Check TG3.SYS on the Drivers tab first.";
        cp_strings[CP_STR_HW_TG3_LABEL]         = "TG3.SYS's cards interrupt by:";
        cp_strings[CP_STR_HW_TG3_MSI]           = "MSI, where the card has it";
        cp_strings[CP_STR_HW_TG3_NOMSI]         = "The card's interrupt line, without MSI (/NOMSI)";
        cp_strings[CP_STR_HW_PORT_REQUIRED]     = "The port must be a hexadecimal number from 100 to 3E0.";
        cp_strings[CP_STR_HW_PORT_OPTIONAL]     = "The port must be a hexadecimal number from 100 to 3E0,\nor nothing.";
        cp_strings[CP_STR_HW_IRQ_INVALID]       = "The IRQ must be a number from 0 to 15,\nor nothing for none.";
        cp_strings[CP_STR_HW_MEMORY_INVALID] =
            "The memory must be from 80000 to FE000, on an 8 KB\nboundary, as D000 or D0000.";
        cp_strings[CP_STR_BTN_OK] = "OK";
        for(int i = CP_STR_HW_DRIVERS_LINE1; i <= CP_STR_HW_TG3_LINE3; i++)
            if(!cp_strings[i]) cp_strings[i] = "line";
    }

    void TearDown() override
    {
        cp_hardware_close(&hardware_state);
        for(int i = 1; i < CP_STR_COUNT; i++) cp_strings[i] = nullptr;
    }

    /** Opens CONFIG.SYS with @p content, hands the state an empty catalog and reads the settings. */
    void open(const std::string &content)
    {
        TempFiles::write(files.config, content);
        ASSERT_TRUE(cp_hardware_open_files(&hardware_state, files.config, files.config_backup, "C:\\DOS64"));
        cp_hardware_read_settings(&hardware_state);
    }

    int build(int tab, sap_object *objs, int cap = 20) { return cp_hardware_build(nullptr, &cat, tab, objs, cap); }
};
}  // namespace

TEST_F(HardwareTest, ReadsDriversAsConfigureDoes)
{
    open("REM keep\r\nDEVICE=C:\\DOS64\\HDA.SYS\r\nDEVICE=C:\\DOS64\\NE2000.SYS /IO:300 /IRQ:5\r\n");
    add_driver("HDA.SYS");
    add_driver("NE2000.SYS");
    add_driver("E1000.SYS");
    cp_hardware_read_settings(&hardware_state);

    // The catalog's drivers, and WD8003.SYS added by hand, which declares no hardware.
    ASSERT_EQ(hardware_state.count, 4u);
    EXPECT_STREQ(hardware_state.names[0], "HDA.SYS");
    EXPECT_STREQ(hardware_state.names[1], "NE2000.SYS");
    EXPECT_STREQ(hardware_state.names[2], "E1000.SYS");
    EXPECT_STREQ(hardware_state.names[3], "WD8003.SYS");

    EXPECT_TRUE(hardware_state.checks[0]);   // loaded
    EXPECT_TRUE(hardware_state.checks[1]);   // loaded
    EXPECT_FALSE(hardware_state.checks[2]);  // not loaded
    EXPECT_FALSE(hardware_state.checks[3]);

    EXPECT_STREQ(hardware_state.labels[0], "HDA.SYS      no such hardware found");
    EXPECT_STREQ(hardware_state.labels[3], "WD8003.SYS   an ISA card, by its port");

    // The ISA card's switches are parsed from its line.
    EXPECT_STREQ(hardware_state.ne2000.port, "300");
    EXPECT_STREQ(hardware_state.ne2000.irq, "5");
    EXPECT_STREQ(hardware_state.ne2000.memory, "");
}

TEST_F(HardwareTest, AFittingDriverIsDescribedAndOfferedChecked)
{
    open("REM keep\r\n");
    add_pci_driver("E1000.SYS", 0x8086, 0x100E);
    add_driver("HDA.SYS");
    cp_hardware_read_settings(&hardware_state);

    ASSERT_EQ(hardware_state.count, 3u);  // the two, and WD8003.SYS
    EXPECT_TRUE(hardware_state.fits[0]);
    EXPECT_FALSE(hardware_state.fits[1]);
    EXPECT_STREQ(hardware_state.labels[0], "E1000.SYS    PCI 00:1F.0 8086:100E, network");
    EXPECT_FALSE(hardware_state.checks[0]);  // not loaded yet

    sap_object objs[20];

    // The first showing of the Drivers tab checks the drivers that fit; the next changes nothing.
    ASSERT_EQ(build(CP_HW_TAB_DRIVERS, objs), 6);
    EXPECT_TRUE(hardware_state.checks[0]);
    EXPECT_FALSE(hardware_state.checks[1]);
    EXPECT_TRUE(hardware_state.visited);

    hardware_state.checks[0] = false;
    ASSERT_EQ(build(CP_HW_TAB_DRIVERS, objs), 6);
    EXPECT_FALSE(hardware_state.checks[0]);

    // The list's lines carry their check marks.
    EXPECT_STREQ(hardware_state.list_text, "[ ] E1000.SYS    PCI 00:1F.0 8086:100E, network\n"
                                           "[ ] HDA.SYS      no such hardware found\n"
                                           "[ ] WD8003.SYS   an ISA card, by its port");
}

TEST_F(HardwareTest, TheCheckClearButtonFlipsTheSelectedDriver)
{
    open("REM keep\r\nDEVICE=C:\\DOS64\\HDA.SYS\r\n");
    add_driver("HDA.SYS");
    cp_hardware_read_settings(&hardware_state);

    sap_object objs[20];

    ASSERT_EQ(build(CP_HW_TAB_DRIVERS, objs), 6);
    EXPECT_TRUE(hardware_state.checks[0]);

    // The host selects the line in the list; sync records it and the button's command flips its check.
    hardware_state.list.selected = 0;
    cp_hardware_sync(nullptr, &cat, CP_HW_TAB_DRIVERS, objs, 6);
    EXPECT_EQ(hardware_state.selected, 0);

    cp_hardware_command(nullptr, &cat, CP_HW_TAB_DRIVERS, CP_CMD_BASE);
    EXPECT_FALSE(hardware_state.checks[0]);

    cp_hardware_command(nullptr, &cat, CP_HW_TAB_DRIVERS, CP_CMD_BASE);
    EXPECT_TRUE(hardware_state.checks[0]);

    // A command on another tab, or without a selection, changes nothing.
    cp_hardware_command(nullptr, &cat, CP_HW_TAB_NE2000, CP_CMD_BASE);
    EXPECT_TRUE(hardware_state.checks[0]);
}

TEST_F(HardwareTest, CardTabsShowTheirFieldsOnlyWhenTheDriverIsChecked)
{
    open("REM keep\r\n");
    add_driver("NE2000.SYS");
    add_driver("WD8003.SYS");
    add_driver("TG3.SYS");
    cp_hardware_read_settings(&hardware_state);

    sap_object objs[20];

    EXPECT_EQ(build(CP_HW_TAB_NE2000, objs), 4);
    EXPECT_STREQ(objs[3].text, "Check NE2000.SYS on the Drivers tab first.");
    EXPECT_EQ(build(CP_HW_TAB_WD8003, objs), 4);
    EXPECT_EQ(build(CP_HW_TAB_TG3, objs), 4);

    hardware_state.checks[0] = true;
    hardware_state.checks[1] = true;
    hardware_state.checks[2] = true;

    ASSERT_EQ(build(CP_HW_TAB_NE2000, objs), 7);
    EXPECT_EQ(objs[4].kind, SAP_OBJ_FIELD);
    EXPECT_EQ(objs[6].kind, SAP_OBJ_FIELD);

    ASSERT_EQ(build(CP_HW_TAB_WD8003, objs), 9);
    EXPECT_EQ(objs[8].kind, SAP_OBJ_FIELD);

    ASSERT_EQ(build(CP_HW_TAB_TG3, objs), 6);
    EXPECT_EQ(objs[4].kind, SAP_OBJ_RADIO);
    EXPECT_TRUE(objs[4].state & SAP_OBJ_STATE_CHECKED);  // MSI, the default
}

TEST_F(HardwareTest, SyncCopiesFieldsAndRadios)
{
    open("REM keep\r\nDEVICE=C:\\DOS64\\NE2000.SYS /IO:300 /IRQ:5\r\nDEVICE=C:\\DOS64\\TG3.SYS\r\n");
    add_driver("NE2000.SYS");
    add_driver("TG3.SYS");
    cp_hardware_read_settings(&hardware_state);

    sap_object objs[20];

    ASSERT_EQ(build(CP_HW_TAB_NE2000, objs), 7);
    strcpy(hardware_state.fields[0].text, "320");
    strcpy(hardware_state.fields[1].text, "10");
    cp_hardware_sync(nullptr, &cat, CP_HW_TAB_NE2000, objs, 7);
    EXPECT_STREQ(hardware_state.ne2000.port, "320");
    EXPECT_STREQ(hardware_state.ne2000.irq, "10");

    ASSERT_EQ(build(CP_HW_TAB_TG3, objs), 6);
    objs[4].state = 0;
    objs[5].state = SAP_OBJ_STATE_CHECKED;
    cp_hardware_sync(nullptr, &cat, CP_HW_TAB_TG3, objs, 6);
    EXPECT_EQ(hardware_state.tg3_no_msi, 1u);
}

TEST_F(HardwareTest, UnchangedApplyWritesNothing)
{
    const std::string config = "REM keep\r\nDEVICE=C:\\DOS64\\HDA.SYS\r\n";

    open(config);
    add_driver("HDA.SYS");
    cp_hardware_read_settings(&hardware_state);

    EXPECT_EQ(cp_hardware_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.config), config);
    EXPECT_FALSE(TempFiles::exists(files.config_backup));
    EXPECT_EQ(alert_count, 0);
}

TEST_F(HardwareTest, ApplyAddsAndRemovesDrivers)
{
    open("REM keep\r\nDEVICE=C:\\DOS64\\HDA.SYS\r\n");
    add_driver("HDA.SYS");
    add_driver("E1000.SYS");
    cp_hardware_read_settings(&hardware_state);

    hardware_state.checks[0] = false;  // HDA.SYS out
    hardware_state.checks[1] = true;   // E1000.SYS in

    ASSERT_EQ(cp_hardware_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.config), "REM keep\r\nDEVICE=C:\\DOS64\\E1000.SYS\r\n");
    EXPECT_EQ(TempFiles::read(files.config_backup), "REM keep\r\nDEVICE=C:\\DOS64\\HDA.SYS\r\n");
}

TEST_F(HardwareTest, ApplyWritesTheIsaCardsLines)
{
    open("REM keep\r\nDEVICE=C:\\DOS64\\NE2000.SYS /IO:300 /IRQ:5\r\nDEVICE=C:\\DOS64\\TG3.SYS /NOMSI\r\n");
    add_driver("NE2000.SYS");
    add_driver("TG3.SYS");
    cp_hardware_read_settings(&hardware_state);

    EXPECT_EQ(hardware_state.tg3_no_msi, 1u);

    strcpy(hardware_state.ne2000.port, "320");
    strcpy(hardware_state.ne2000.irq, "10");
    hardware_state.tg3_no_msi = 0;

    ASSERT_EQ(cp_hardware_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.config),
              "REM keep\r\nDEVICE=C:\\DOS64\\NE2000.SYS /IO:320 /IRQ:10\r\nDEVICE=C:\\DOS64\\TG3.SYS\r\n");
}

TEST_F(HardwareTest, ANewlyCheckedCardWritesItsLine)
{
    open("REM keep\r\n");
    add_driver("WD8003.SYS");
    cp_hardware_read_settings(&hardware_state);

    // WD8003.SYS is in the catalog here, so it is not added a second time.
    ASSERT_EQ(hardware_state.count, 1u);

    hardware_state.checks[0] = true;
    strcpy(hardware_state.wd8003.port, "280");
    strcpy(hardware_state.wd8003.memory, "D000");

    ASSERT_EQ(cp_hardware_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.config), "REM keep\r\nDEVICE=C:\\DOS64\\WD8003.SYS /IO:280 /MEM:D000\r\n");
}

TEST_F(HardwareTest, BadCardSettingsWriteNothing)
{
    const std::string config = "REM keep\r\n";

    open(config);
    add_driver("NE2000.SYS");
    add_driver("WD8003.SYS");
    cp_hardware_read_settings(&hardware_state);

    // WD8003's port is required when the driver is newly checked.
    hardware_state.checks[1] = true;
    EXPECT_EQ(cp_hardware_apply(nullptr, nullptr), 1);

    strcpy(hardware_state.wd8003.port, "XYZ");
    EXPECT_EQ(cp_hardware_apply(nullptr, nullptr), 1);

    strcpy(hardware_state.wd8003.port, "280");
    strcpy(hardware_state.wd8003.irq, "99");
    EXPECT_EQ(cp_hardware_apply(nullptr, nullptr), 1);

    strcpy(hardware_state.wd8003.irq, "5");
    strcpy(hardware_state.wd8003.memory, "1234");
    EXPECT_EQ(cp_hardware_apply(nullptr, nullptr), 1);

    // NE2000's port is optional, but not free-form.
    hardware_state.checks[1] = false;
    hardware_state.checks[0] = true;
    strcpy(hardware_state.ne2000.port, "20");
    EXPECT_EQ(cp_hardware_apply(nullptr, nullptr), 1);

    EXPECT_EQ(alert_count, 5);
    EXPECT_EQ(TempFiles::read(files.config), config);
    EXPECT_FALSE(TempFiles::exists(files.config_backup));

    // An unedited card is not re-checked: NE2000 alone, with no port, is valid.
    strcpy(hardware_state.ne2000.port, "");
    EXPECT_EQ(cp_hardware_apply(nullptr, nullptr), 0);
    EXPECT_EQ(TempFiles::read(files.config), "REM keep\r\nDEVICE=C:\\DOS64\\NE2000.SYS\r\n");
}
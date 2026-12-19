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
 * @file install_tests.cpp
 * @brief Tests of SETUP's installation: measuring the components, and installing them on a disk erased, and again
 * over what is there, from a source volume as DOS64's CD has it.
 */

#include <map>

#include <fs/format.h>

#include "cache.h"
#include "disk.h"

namespace
{
constexpr uint64_t MiB = 1024 * 1024;

std::string pattern(size_t size, int seed)
{
    std::string data(size, '\0');

    for(size_t i = 0; i < size; i++) data[i] = (char)((i * 7 + seed) % 253);

    return data;
}

fs_volume *mount_any(fs_device *device)
{
    fs_volume *volume = nullptr;

    EXPECT_EQ(fs_mount(device, (const fs_driver *const[]){&fs_fat_driver, &fs_exfat_driver, nullptr}, &volume), FS_OK);
    return volume;
}

bool put(fs_volume *v, const std::string &path, const std::string &data, uint8_t attributes = FS_ATTR_ARCHIVE)
{
    const fs_driver *d = v->driver;
    fs_entry         directory, entry;
    size_t           slash = path.rfind('\\'), done;

    if(d->root(v, &directory) != FS_OK) return false;

    // The directories on the way.
    for(size_t at = 0, next; slash != std::string::npos && at <= slash; at = next + 1)
    {
        next             = path.find('\\', at);
        std::string part = path.substr(at, next - at);

        if(fs_lookup(v, &directory, part.c_str(), &entry) != FS_OK &&
           d->create(v, &directory, part.c_str(), FS_ATTR_DIRECTORY, &entry) != FS_OK)
            return false;

        directory = entry;

        if(next == slash) break;
    }

    std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    fs_file    *file;

    if(fs_lookup(v, &directory, name.c_str(), &entry) != FS_OK &&
       d->create(v, &directory, name.c_str(), FS_ATTR_ARCHIVE, &entry) != FS_OK)
        return false;

    if(d->file_open(v, &entry, &file) != FS_OK) return false;

    bool ok = d->file_truncate(file, 0) == FS_OK && d->file_write(file, 0, data.data(), data.size(), &done) == FS_OK;

    d->file_close(file);

    fs_time when{2025, 6, 7, 8, 9, 10, 0};

    fs_lookup(v, &directory, name.c_str(), &entry);
    d->set_times(v, &entry, &when, &when, &when);
    d->set_attributes(v, &entry, attributes);
    return ok;
}

std::string get(fs_volume *v, const std::string &path, fs_entry *found = nullptr)
{
    fs_entry entry;
    fs_file *file;
    size_t   done;

    if(fs_walk(v, ("\\" + path).c_str(), &entry) != FS_OK) return "(missing)";

    if(found) *found = entry;

    std::string data(entry.size, '\0');

    if(v->driver->file_open(v, &entry, &file) != FS_OK) return "(unreadable)";

    v->driver->file_read(file, 0, data.data(), data.size(), &done);
    v->driver->file_close(file);
    return data;
}

/** A CD's files: the system, the demos, the SDK, the tests, and a file of the user's that SETUP leaves. */
struct Source
{
    Image                              image;
    fs_device                          device{};
    fs_volume                         *volume = nullptr;
    std::map<std::string, std::string> files;

    Source()
    {
        image.bytes.assign(48 * MiB, 0);
        device = image.device();

        fs_fat_format_options options{};

        options.type = 16;
        EXPECT_EQ(fs_fat_format(&device, &options), FS_OK);
        volume = mount_any(&device);

        files = {
            {                               "DOS64.SYS",  pattern(300000,  1)},
            {                             "COMMAND.COM",   pattern(90000,  2)},
            {                  "EFI\\BOOT\\BOOTX64.EFI",  pattern(120000,  3)},
            {                         "DOS64\\EDIT.EXE",   pattern(70000,  4)},
            {"DOS64\\Country data with a long name.SYS",    pattern(5000,  5)},
            {                "DOS64\\NLS\\KEYBOARD.SYS",       pattern(0,  6)},
            {               "DEMOS\\WOLF3D\\WOLF3D.EXE",  pattern(110000,  7)},
            {                     "DEV\\BIN\\CLANG.EXE", pattern(2500000,  8)},
            {                      "SAMPLES\\HELLO.EXE",    pattern(4000,  9)},
            {                        "TESTS\\FILES.EXE",    pattern(6000, 10)},
            {                                "USER.TXT",     pattern(100, 11)},
        };

        for(auto &[path, data] : files) EXPECT_TRUE(put(volume, path, data)) << path;

        // A hidden, read-only file keeps its attributes.
        EXPECT_TRUE(put(volume, "DOS64\\HIDDEN.DAT", pattern(10, 12), FS_ATTR_HIDDEN | FS_ATTR_READ_ONLY));
        files["DOS64\\HIDDEN.DAT"] = pattern(10, 12);
        volume->driver->flush(volume);
    }

    ~Source() { fs_unmount(volume); }
};

/** A disk DOS64 is installed on, with what SETUP does: the table, the formats, the copy, the loader. */
struct Installed
{
    Disk           disk;
    layout_plan    plan{};
    Window         system_window{}, esp_window{};
    fs_device      system_device{}, esp_device{};
    uint32_t       seed   = 7;
    install_status status = INSTALL_OK;

    Installed(uint64_t mib, layout_fs fs) : disk(mib)
    {
        layout_choice choice{LAYOUT_ERASE, PART_SCHEME_GPT, 0, 0, fs, 0};

        EXPECT_EQ(layout_make(disk.read(), &choice, test_random, &seed, &plan), LAYOUT_OK);
        disk.write(plan);

        system_window = Window{&disk.image, plan.system.first};
        esp_window    = Window{&disk.image, plan.esp.first};
        system_device = system_window.device(plan.system.sectors);
        esp_device    = esp_window.device(plan.esp.sectors);

        EXPECT_EQ(install_format(&system_device, fs, "DOS64", plan.system.first), FS_OK);
        EXPECT_EQ(install_format(&esp_device, LAYOUT_FAT16, "EFI", plan.esp.first), FS_OK);
    }

    install_status run(Source &source, install_component *components, install_progress progress = nullptr,
                       void *context = nullptr)
    {
        // Through a cache, as SETUP writes, small enough to be written many times on the way.
        VolumeSource from(source.volume);
        install_job  job{};
        write_cache *cache  = cache_open(Window::read, Window::write, &system_window, 512, 64 * 1024);
        fs_device    cached = system_device;

        cached.read    = cache_read;
        cached.write   = cache_write;
        cached.context = cache;

        fs_volume *system = mount_any(&cached);

        job.source   = &from.source;
        job.volume   = system;
        job.progress = progress;
        job.context  = context;

        install_status result = install_copy(&job, components);

        if(result == INSTALL_OK)
        {
            fs_volume *esp = mount_any(&esp_device);

            job.volume = esp;
            result     = install_file(&job, INSTALL_LOADER, INSTALL_LOADER);
            fs_unmount(esp);
        }

        fs_unmount(system);
        EXPECT_TRUE(cache_flush(cache));
        cache_close(cache);
        return result;
    }
};

bool chosen_only(install_component *components, std::initializer_list<install_component_id> ids)
{
    for(int i = 0; i < INSTALL_COMPONENTS; i++) components[i].chosen = false;

    for(auto id : ids) components[id].chosen = true;

    return true;
}
}  // namespace

TEST(SetupInstall, Components)
{
    Source            source;
    VolumeSource      from(source.volume);
    install_component components[INSTALL_COMPONENTS];

    install_components(components);
    EXPECT_TRUE(components[INSTALL_SYSTEM].required);
    EXPECT_TRUE(components[INSTALL_SDK].chosen);
    EXPECT_FALSE(components[INSTALL_TESTS].chosen);

    ASSERT_TRUE(install_measure(&from.source, components));

    // DOS64.SYS, COMMAND.COM, the loader, and \DOS64's four files.
    EXPECT_EQ(components[INSTALL_SYSTEM].files, 7u);
    EXPECT_EQ(components[INSTALL_SYSTEM].directories, 4u);  // EFI, EFI\BOOT, DOS64, DOS64\NLS.
    EXPECT_EQ(components[INSTALL_SDK].files, 2u);
    EXPECT_EQ(components[INSTALL_SDK].bytes, 2504000u);
    EXPECT_TRUE(components[INSTALL_TESTS].present);

    // The room: files rounded up to clusters, and directories a cluster each at least.
    EXPECT_GE(components[INSTALL_SDK].needed[3], 2504000u + 3 * 4096u);
    EXPECT_EQ(components[INSTALL_SDK].needed[0] % 512, 0u);

    uint64_t all = install_needed(components, 4096);

    components[INSTALL_SDK].chosen = false;
    EXPECT_EQ(install_needed(components, 4096), all - components[INSTALL_SDK].needed[3]);
    EXPECT_EQ(install_bytes(components), components[INSTALL_SYSTEM].bytes + components[INSTALL_DEMOS].bytes);
}

TEST(SetupInstall, ComponentsNotOnTheSource)
{
    Source source;

    // A CD made without the SDK.
    fs_entry entry;

    ASSERT_EQ(fs_walk(source.volume, "\\SAMPLES\\HELLO.EXE", &entry), FS_OK);
    ASSERT_EQ(source.volume->driver->remove(source.volume, &entry), FS_OK);
    ASSERT_EQ(fs_walk(source.volume, "\\SAMPLES", &entry), FS_OK);
    ASSERT_EQ(source.volume->driver->remove(source.volume, &entry), FS_OK);
    ASSERT_EQ(fs_walk(source.volume, "\\DEV\\BIN\\CLANG.EXE", &entry), FS_OK);
    ASSERT_EQ(source.volume->driver->remove(source.volume, &entry), FS_OK);
    ASSERT_EQ(fs_walk(source.volume, "\\DEV\\BIN", &entry), FS_OK);
    ASSERT_EQ(source.volume->driver->remove(source.volume, &entry), FS_OK);
    ASSERT_EQ(fs_walk(source.volume, "\\DEV", &entry), FS_OK);
    ASSERT_EQ(source.volume->driver->remove(source.volume, &entry), FS_OK);

    VolumeSource      from(source.volume);
    install_component components[INSTALL_COMPONENTS];

    install_components(components);
    ASSERT_TRUE(install_measure(&from.source, components));
    EXPECT_FALSE(components[INSTALL_SDK].present);
    EXPECT_FALSE(components[INSTALL_SDK].chosen);
    EXPECT_TRUE(components[INSTALL_DEMOS].chosen);
}

class SetupInstallOn : public ::testing::TestWithParam<layout_fs>
{
};

TEST_P(SetupInstallOn, Everything)
{
    Source            source;
    VolumeSource      from(source.volume);
    install_component components[INSTALL_COMPONENTS];

    install_components(components);
    ASSERT_TRUE(install_measure(&from.source, components));
    components[INSTALL_SDK].chosen = false;

    Installed disk(GetParam() == LAYOUT_FAT32 ? 80 : 40, GetParam());
    uint64_t  calls = 0, last = 0;
    auto      count = [](void *context, const char *, uint64_t done, uint64_t total)
    {
        auto *c = static_cast<uint64_t *>(context);

        EXPECT_LE(done, total);
        c[0]++;
        c[1] = done;
        return true;
    };
    uint64_t counters[2] = {0, 0};

    ASSERT_EQ(disk.run(source, components, count, counters), INSTALL_OK);
    calls = counters[0];
    last  = counters[1];
    EXPECT_GT(calls, 10u);
    EXPECT_EQ(last, install_bytes(components) + source.files["EFI\\BOOT\\BOOTX64.EFI"].size());

    // Every chosen file, with its data, name and attributes; the SDK and the user's file are not there.
    fs_volume *system = mount_any(&disk.system_device);

    for(auto &[path, data] : source.files)
    {
        bool expected =
            path.rfind("DEV\\", 0) && path.rfind("SAMPLES\\", 0) && path.rfind("TESTS\\", 0) && path != "USER.TXT";

        EXPECT_EQ(get(system, path), expected ? data : "(missing)") << path;
    }

    fs_entry entry;

    get(system, "DOS64\\HIDDEN.DAT", &entry);
    EXPECT_EQ(entry.attributes & (FS_ATTR_HIDDEN | FS_ATTR_READ_ONLY), FS_ATTR_HIDDEN | FS_ATTR_READ_ONLY);
    get(system, "DOS64\\EDIT.EXE", &entry);
    EXPECT_EQ(entry.modified.year, 2025);
    EXPECT_EQ(entry.modified.day, 7);
    ASSERT_EQ(fs_walk(system, "\\DOS64\\NLS", &entry), FS_OK);
    EXPECT_TRUE(entry.attributes & FS_ATTR_DIRECTORY);

    fs_volume_info info;

    system->driver->info(system, &info);
    EXPECT_STREQ(info.label, "DOS64");
    fs_unmount(system);

    // The loader on the EFI System partition.
    fs_volume *esp = mount_any(&disk.esp_device);

    EXPECT_EQ(get(esp, "EFI\\BOOT\\BOOTX64.EFI"), source.files["EFI\\BOOT\\BOOTX64.EFI"]);
    fs_unmount(esp);

    Image part = disk.disk.extract(disk.plan.system.first, disk.plan.system.sectors);

    EXPECT_TRUE(GetParam() == LAYOUT_EXFAT ? fsck_exfat_clean(part) : fsck_fat_clean(part));
    EXPECT_TRUE(fsck_fat_clean(disk.disk.extract(disk.plan.esp.first, disk.plan.esp.sectors)));
}

TEST_P(SetupInstallOn, OverAnInstallation)
{
    Source            source;
    VolumeSource      from(source.volume);
    install_component components[INSTALL_COMPONENTS];

    install_components(components);
    ASSERT_TRUE(install_measure(&from.source, components));
    chosen_only(components, {INSTALL_SYSTEM});

    Installed disk(GetParam() == LAYOUT_FAT32 ? 80 : 40, GetParam());

    ASSERT_EQ(disk.run(source, components), INSTALL_OK);

    // The user's own file stays; a newer, smaller DOS64 is written over the old.
    fs_volume *system = mount_any(&disk.system_device);

    ASSERT_TRUE(put(system, "AUTOEXEC.BAT", "@ECHO OFF\r\n"));
    fs_unmount(system);

    std::string newer = pattern(1000, 99);

    ASSERT_TRUE(put(source.volume, "DOS64\\EDIT.EXE", newer));
    ASSERT_TRUE(put(source.volume, "DOS64\\HIDDEN.DAT", "new", FS_ATTR_READ_ONLY));
    ASSERT_TRUE(install_measure(&from.source, components));
    ASSERT_EQ(disk.run(source, components), INSTALL_OK);

    system = mount_any(&disk.system_device);
    EXPECT_EQ(get(system, "DOS64\\EDIT.EXE"), newer);
    EXPECT_EQ(get(system, "DOS64\\HIDDEN.DAT"), "new");
    EXPECT_EQ(get(system, "AUTOEXEC.BAT"), "@ECHO OFF\r\n");
    EXPECT_EQ(get(system, "COMMAND.COM"), source.files["COMMAND.COM"]);
    fs_unmount(system);

    Image part = disk.disk.extract(disk.plan.system.first, disk.plan.system.sectors);

    EXPECT_TRUE(GetParam() == LAYOUT_EXFAT ? fsck_exfat_clean(part) : fsck_fat_clean(part));
}

INSTANTIATE_TEST_SUITE_P(FileSystems, SetupInstallOn, ::testing::Values(LAYOUT_FAT16, LAYOUT_FAT32, LAYOUT_EXFAT),
                         [](const auto &info)
                         {
                             return info.param == LAYOUT_FAT16   ? "FAT16"
                                    : info.param == LAYOUT_FAT32 ? "FAT32"
                                                                 : "exFAT";
                         });

TEST(SetupInstall, Stopped)
{
    Source            source;
    VolumeSource      from(source.volume);
    install_component components[INSTALL_COMPONENTS];

    install_components(components);
    ASSERT_TRUE(install_measure(&from.source, components));

    Installed disk(40, LAYOUT_FAT16);
    int       left = 3;
    auto      stop = [](void *context, const char *, uint64_t, uint64_t) { return --*static_cast<int *>(context) > 0; };

    EXPECT_EQ(disk.run(source, components, stop, &left), INSTALL_STOPPED);

    // What was written is whole.
    EXPECT_TRUE(fsck_fat_clean(disk.disk.extract(disk.plan.system.first, disk.plan.system.sectors)));
}

TEST(SetupInstall, Full)
{
    Source            source;
    VolumeSource      from(source.volume);
    install_component components[INSTALL_COMPONENTS];

    install_components(components);
    ASSERT_TRUE(install_measure(&from.source, components));

    // A 3 MiB volume holds DOS64 and the demos, not the SDK too.
    Image image;

    image.bytes.assign(3 * MiB, 0);

    fs_device device = image.device();

    ASSERT_EQ(install_format(&device, LAYOUT_FAT16, nullptr, 0), FS_OK);

    fs_volume     *volume = mount_any(&device);
    fs_volume_info info;

    volume->driver->info(volume, &info);
    EXPECT_GT(install_needed(components, info.cluster_size), info.free_clusters * info.cluster_size);

    install_job job{};

    job.source = &from.source;
    job.volume = volume;
    EXPECT_EQ(install_copy(&job, components), INSTALL_FULL);
    EXPECT_STREQ(job.failed, "DEV\\BIN\\CLANG.EXE");
    fs_unmount(volume);
}
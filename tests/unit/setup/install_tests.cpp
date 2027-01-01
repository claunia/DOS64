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
 * @brief Tests of SETUP's installation: reading the repository's packages and the room they take, and installing
 * them on a disk erased, and again over what is there, from a source volume as DOS64's CD has it.
 */

#include <cstring>
#include <map>
#include <memory>
#include <vector>

#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>

#include <fs/format.h>
#include <pkg/index.h>
#include <pkg/manifest.h>
#include <pkg/zip.h>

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

/** Bytes a ZIP is written to. */
struct Bytes
{
    std::vector<uint8_t> data;

    static bool write_at(void *context, uint64_t offset, const void *buffer, size_t size)
    {
        auto *b = static_cast<Bytes *>(context);

        if(b->data.size() < offset + size) b->data.resize(offset + size);

        std::memcpy(b->data.data() + offset, buffer, size);
        return true;
    }
};

struct Text
{
    std::string text;
    size_t      at = 0;

    static bool give(void *context, void *buffer, size_t size, size_t *done)
    {
        auto *t = static_cast<Text *>(context);

        *done = std::min(size, t->text.size() - t->at);
        std::memcpy(buffer, t->text.data() + t->at, *done);
        t->at += *done;
        return true;
    }
};

using Files = std::map<std::string, std::string>;

/** DOS64's package @p name, version @p version, holding @p files, needing DOS64 unless it is DOS64. */
std::string package(const char *name, const char *version, const Files &files)
{
    pkg_manifest m;

    pkg_manifest_init(&m);
    std::snprintf(m.name, sizeof(m.name), "%s", name);
    std::snprintf(m.version, sizeof(m.version), "%s", version);
    std::snprintf(m.title, sizeof(m.title), "Title of %s", name);

    for(auto &[path, data] : files)
    {
        uint8_t digest[32];

        pkg_sha256(data.data(), data.size(), digest);
        pkg_manifest_add_file(&m, path.c_str(), data.size(), digest, false);
    }

    char       *text     = pkg_manifest_format(&m);
    std::string manifest = text;

    std::free(text);
    pkg_manifest_free(&m);

    if(std::strcmp(name, "DOS64")) manifest.replace(manifest.find("[Package]") + 9, 0, "\r\nDepends=DOS64");

    Bytes          out;
    pkg_zip_writer w;
    pkg_zip_time   when{2026, 12, 19, 12, 0, 0};
    Text           t{manifest};

    EXPECT_EQ(pkg_zip_create(&w, Bytes::write_at, &out, 3), PKG_ZIP_OK);
    EXPECT_EQ(pkg_zip_add(&w, PKG_MANIFEST_FILE, 0x20, &when, Text::give, &t), PKG_ZIP_OK);

    for(auto &[path, data] : files)
    {
        Text d{data};

        EXPECT_EQ(pkg_zip_add(&w, path.c_str(), 0x20, &when, Text::give, &d), PKG_ZIP_OK);
    }

    EXPECT_EQ(pkg_zip_finish(&w, nullptr), PKG_ZIP_OK);
    return std::string(out.data.begin(), out.data.end());
}

/** A key pair, to sign a repository with. */
struct Key
{
    char *secret = nullptr, *pub = nullptr;

    Key()
    {
        mbedtls_entropy_context  entropy;
        mbedtls_ctr_drbg_context drbg;

        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&drbg);
        EXPECT_EQ(mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy, nullptr, 0), 0);
        EXPECT_TRUE(pkg_make_key(mbedtls_ctr_drbg_random, &drbg, &secret, &pub));
        mbedtls_ctr_drbg_free(&drbg);
        mbedtls_entropy_free(&entropy);
    }

    ~Key()
    {
        std::free(secret);
        std::free(pub);
    }

    std::string sign(const std::string &data) const
    {
        mbedtls_entropy_context  entropy;
        mbedtls_ctr_drbg_context drbg;
        uint8_t                  digest[32];
        char                    *signature = nullptr;

        mbedtls_entropy_init(&entropy);
        mbedtls_ctr_drbg_init(&drbg);
        EXPECT_EQ(mbedtls_ctr_drbg_seed(&drbg, mbedtls_entropy_func, &entropy, nullptr, 0), 0);
        pkg_sha256(data.data(), data.size(), digest);
        EXPECT_TRUE(pkg_sign_digest(digest, (const uint8_t *)secret, std::strlen(secret), mbedtls_ctr_drbg_random,
                                    &drbg, &signature));
        mbedtls_ctr_drbg_free(&drbg);
        mbedtls_entropy_free(&entropy);

        std::string text = signature ? signature : "";

        std::free(signature);
        return text;
    }
};

/** DOS64's CD: its loader, and the repository of DOS64, its demos, its SDK and its tests in \\PACKAGES. */
struct Source
{
    Image                              image;
    fs_device                          device{};
    fs_volume                         *volume = nullptr;
    std::map<std::string, Files>       packages;
    std::map<std::string, std::string> archives;
    std::string                        version = "1.0";
    std::string                        choices = "; What SETUP offers\r\n[Packages]\r\nDOS64=Required\r\n"
                                                 "DEMOS=Chosen\r\nSDK = chosen ; a comment\r\nTESTS=Offered\r\n";

    Source()
    {
        image.bytes.assign(48 * MiB, 0);
        device = image.device();

        fs_fat_format_options options{};

        options.type = 16;
        EXPECT_EQ(fs_fat_format(&device, &options), FS_OK);
        volume = mount_any(&device);

        packages = {
            {"DOS64",
             {{"DOS64.SYS", pattern(300000, 1)},
             {"COMMAND.COM", pattern(90000, 2)},
             {"EFI\\BOOT\\BOOTX64.EFI", pattern(120000, 3)},
             {"DOS64\\EDIT.EXE", pattern(70000, 4)},
             {"DOS64\\Country data with a long name.SYS", pattern(5000, 5)},
             {"DOS64\\NLS\\KEYBOARD.SYS", pattern(0, 6)}}                                                        },
            {"DEMOS",                                         {{"DEMOS\\WOLF3D\\WOLF3D.EXE", pattern(110000, 7)}}},
            {  "SDK",
             {{"DEV\\BIN\\CLANG.EXE", pattern(2500000, 8)}, {"DEV\\SAMPLES\\HELLO\\HELLO.EXE", pattern(4000, 9)}}},
            {"TESTS",                                                   {{"TESTS\\FILES.EXE", pattern(6000, 10)}}},
        };

        // The loader SETUP puts on the EFI System partition, as the CD has it.
        EXPECT_TRUE(put(volume, "EFI\\BOOT\\BOOTX64.EFI", packages["DOS64"]["EFI\\BOOT\\BOOTX64.EFI"]));
        publish();
    }

    ~Source() { fs_unmount(volume); }

    /** Writes the packages and their index, signed by @p key, and its public half in the keys, when given. */
    void publish(const Key *key = nullptr, const Key *trusted = nullptr)
    {
        pkg_index index;

        pkg_index_init(&index);

        for(auto &[name, files] : packages)
        {
            std::string     data = package(name.c_str(), version.c_str(), files);
            pkg_index_entry e{};

            archives[name] = data;
            std::snprintf(e.name, sizeof(e.name), "%s", name.c_str());
            std::snprintf(e.version, sizeof(e.version), "%s", version.c_str());
            std::snprintf(e.file, sizeof(e.file), "%s.PKG", name.c_str());
            std::snprintf(e.title, sizeof(e.title), "Title of %s", name.c_str());
            e.kind = PKG_KIND_DOS64;
            e.size = data.size();
            pkg_sha256(data.data(), data.size(), e.sha256);

            pkg_dependency dos64{};

            std::snprintf(dos64.name, sizeof(dos64.name), "DOS64");

            if(name != "DOS64")
            {
                e.depends      = &dos64;
                e.depend_count = 1;
            }

            EXPECT_TRUE(pkg_index_add(&index, &e));
            EXPECT_TRUE(put(volume, "PACKAGES\\" + name + ".PKG", data));

            if(key) EXPECT_TRUE(put(volume, "PACKAGES\\" + name + ".PKG.SIG", key->sign(data)));
        }

        char       *text = pkg_index_format(&index);
        std::string written(text);

        std::free(text);
        pkg_index_free(&index);
        EXPECT_TRUE(put(volume, "PACKAGES\\INDEX.INI", written));

        if(key) EXPECT_TRUE(put(volume, "PACKAGES\\INDEX.SIG", key->sign(written)));

        if(!choices.empty())
        {
            EXPECT_TRUE(put(volume, "PACKAGES\\SETUP.INI", choices));

            if(key) EXPECT_TRUE(put(volume, "PACKAGES\\SETUP.INI.SIG", key->sign(choices)));
        }

        if(trusted) EXPECT_TRUE(put(volume, "DOS64\\PKGKEYS\\TEST.PEM", trusted->pub));

        volume->driver->flush(volume);
    }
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

    install_status run(Source &source, const install_set *set, install_progress progress = nullptr,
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

        install_status result = install_packages(&job, set);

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

bool chosen_only(install_set *set, std::initializer_list<const char *> names)
{
    for(int i = 0; i < set->count; i++) set->components[i].chosen = false;

    for(auto name : names) install_find(set, name)->chosen = true;

    return true;
}

/** The repository of @p source, read. */
struct Read
{
    VolumeSource   from;
    install_set    set{};
    install_status status;
    char           failed[FS_PATH_MAX] = "";

    explicit Read(Source &source) : from(source.volume)
    { status = install_read(&from.source, &set, failed, sizeof(failed)); }

    ~Read() { install_set_free(&set); }
};
}  // namespace

TEST(SetupInstall, Packages)
{
    Source source;
    Read   read(source);

    ASSERT_EQ(read.status, INSTALL_OK) << read.failed;
    ASSERT_EQ(read.set.count, 4);
    EXPECT_FALSE(read.set.verified);

    install_component *dos64 = install_find(&read.set, "DOS64"), *sdk = install_find(&read.set, "SDK");

    ASSERT_NE(dos64, nullptr);
    ASSERT_NE(sdk, nullptr);
    EXPECT_TRUE(dos64->required);
    EXPECT_TRUE(sdk->chosen);
    EXPECT_TRUE(install_find(&read.set, "DEMOS")->chosen);
    EXPECT_FALSE(install_find(&read.set, "TESTS")->chosen);
    EXPECT_STREQ(sdk->entry->title, "Title of SDK");

    // What the manifests say: DOS64's six files in EFI, EFI\BOOT, DOS64 and DOS64\NLS, and its record.
    EXPECT_EQ(dos64->files, 6u);
    EXPECT_EQ(dos64->directories, 4u);
    EXPECT_EQ(sdk->files, 2u);
    EXPECT_GT(sdk->bytes, 2504000u);

    // The room: files rounded up to clusters, and directories a cluster each at least.
    EXPECT_GE(sdk->needed[3], 2504000u + 3 * 4096u);
    EXPECT_EQ(sdk->needed[0] % 512, 0u);

    uint64_t all = install_needed(&read.set, 4096);

    sdk->chosen = false;
    EXPECT_EQ(install_needed(&read.set, 4096), all - sdk->needed[3]);
    EXPECT_EQ(install_bytes(&read.set), dos64->bytes + install_find(&read.set, "DEMOS")->bytes);

    // DOS64, which the others need, is always installed.
    dos64->chosen = false;
    install_close(&read.set);
    EXPECT_TRUE(dos64->chosen);
}

TEST(SetupInstall, Choosing)
{
    // A library of the SDK, and another built with it, as the repository has them.
    pkg_dependency  on_dos64{}, on_sdk{}, on_library[2] = {};
    pkg_index_entry entries[5] = {};
    install_set     set{};
    const char     *names[] = {"DOS64", "SDK", "LIBPNG", "FREETYPE", "DEMOS"};

    std::strcpy(on_dos64.name, "DOS64");
    std::strcpy(on_sdk.name, "SDK");
    std::strcpy(on_library[0].name, "SDK");
    std::strcpy(on_library[1].name, "LIBPNG");

    pkg_dependency *depends[] = {nullptr, &on_dos64, &on_sdk, on_library, &on_dos64};

    for(int i = 0; i < 5; i++)
    {
        std::strcpy(entries[i].name, names[i]);
        entries[i].depends      = depends[i];
        entries[i].depend_count = i == 0 ? 0 : i == 3 ? 2 : 1;
        set.components[i].entry = &entries[i];
    }

    set.count = 5;
    install_choices(&set, "[Packages]\nSDK=Chosen\nLIBPNG=Chosen\nFREETYPE=Chosen\nDEMOS=Chosen\n");
    set.components[0].required = true;
    install_close(&set);

    auto chosen = [&]
    {
        std::string all;

        for(int i = 0; i < set.count; i++)
            if(set.components[i].chosen) all += std::string(all.empty() ? "" : " ") + set.components[i].entry->name;

        return all;
    };

    EXPECT_EQ(chosen(), "DOS64 SDK LIBPNG FREETYPE DEMOS");

    // The SDK left out takes its libraries with it, and only them.
    install_choose(&set, &set.components[1], false);
    EXPECT_EQ(chosen(), "DOS64 DEMOS");

    // A library chosen brings what it needs, and one left out takes what is built with it.
    install_choose(&set, &set.components[3], true);
    EXPECT_EQ(chosen(), "DOS64 SDK LIBPNG FREETYPE DEMOS");
    install_choose(&set, &set.components[2], false);
    EXPECT_EQ(chosen(), "DOS64 SDK DEMOS");

    // DOS64 stays, with what needs it.
    install_choose(&set, &set.components[0], false);
    EXPECT_EQ(chosen(), "DOS64 SDK DEMOS");

    // What a required package needs stays too.
    set.components[2].required = true;
    install_choose(&set, &set.components[1], false);
    EXPECT_EQ(chosen(), "DOS64 SDK LIBPNG DEMOS");
}

TEST(SetupInstall, Choices)
{
    {
        // Without SETUP.INI, DOS64 alone is chosen, and the rest offered.
        Source source;

        source.choices.clear();
        source.publish();

        fs_entry entry;

        ASSERT_EQ(fs_walk(source.volume, "\\PACKAGES\\SETUP.INI", &entry), FS_OK);
        ASSERT_EQ(source.volume->driver->remove(source.volume, &entry), FS_OK);

        Read read(source);

        ASSERT_EQ(read.status, INSTALL_OK) << read.failed;

        for(int i = 0; i < read.set.count; i++)
        {
            const install_component &c = read.set.components[i];

            EXPECT_EQ(c.chosen, !std::strcmp(c.entry->name, "DOS64")) << c.entry->name;
            EXPECT_EQ(c.required, c.chosen) << c.entry->name;
        }
    }

    {
        // Each value, without regard to case; DOS64 stays required, and other sections and unknown names are left.
        Source source;

        source.choices = "[Other]\nSDK=Required\n[packages]\nDOS64=Offered\nDEMOS=REQUIRED\nTESTS=Chosen\n"
                         "NOSUCH=Chosen\nSDK=Offered";
        source.publish();

        Read read(source);

        ASSERT_EQ(read.status, INSTALL_OK) << read.failed;

        install_component *dos64 = install_find(&read.set, "DOS64"), *demos = install_find(&read.set, "DEMOS");
        install_component *sdk = install_find(&read.set, "SDK"), *tests = install_find(&read.set, "TESTS");

        EXPECT_TRUE(dos64->required && dos64->chosen);
        EXPECT_TRUE(demos->required && demos->chosen);
        EXPECT_TRUE(!tests->required && tests->proposed && tests->chosen);
        EXPECT_TRUE(!sdk->required && !sdk->proposed && !sdk->chosen);
    }
}

TEST(SetupInstall, NoRepository)
{
    Source   source;
    fs_entry entry;

    ASSERT_EQ(fs_walk(source.volume, "\\PACKAGES\\INDEX.INI", &entry), FS_OK);
    ASSERT_EQ(source.volume->driver->remove(source.volume, &entry), FS_OK);

    Read read(source);

    EXPECT_EQ(read.status, INSTALL_NO_REPOSITORY);
}

TEST(SetupInstall, Signatures)
{
    Key good, other;

    {
        // Signed by a key the source has.
        Source source;

        source.publish(&good, &good);

        Read read(source);

        ASSERT_EQ(read.status, INSTALL_OK) << read.failed;
        EXPECT_TRUE(read.set.verified);
    }

    {
        // Signed by a key it has not.
        Source source;

        source.publish(&other, &good);

        Read read(source);

        EXPECT_EQ(read.status, INSTALL_UNTRUSTED);
        EXPECT_STREQ(read.failed, "PACKAGES\\INDEX.SIG");
    }

    {
        // The index signed, SETUP.INI's signature removed: what it says is not trusted.
        Source source;

        source.publish(&good, &good);

        fs_entry entry;

        ASSERT_EQ(fs_walk(source.volume, "\\PACKAGES\\SETUP.INI.SIG", &entry), FS_OK);
        ASSERT_EQ(source.volume->driver->remove(source.volume, &entry), FS_OK);

        Read read(source);

        EXPECT_EQ(read.status, INSTALL_UNTRUSTED);
        EXPECT_STREQ(read.failed, "PACKAGES\\SETUP.INI.SIG");
    }

    {
        // The index signed, a package's signature removed: it is not installed.
        Source source;

        source.publish(&good, &good);

        fs_entry entry;

        ASSERT_EQ(fs_walk(source.volume, "\\PACKAGES\\DEMOS.PKG.SIG", &entry), FS_OK);
        ASSERT_EQ(source.volume->driver->remove(source.volume, &entry), FS_OK);

        Read read(source);

        ASSERT_EQ(read.status, INSTALL_OK);

        Installed disk(40, LAYOUT_FAT16);

        chosen_only(&read.set, {"DOS64", "DEMOS"});
        EXPECT_EQ(disk.run(source, &read.set), INSTALL_UNTRUSTED);
    }
}

class SetupInstallOn : public ::testing::TestWithParam<layout_fs>
{
};

TEST_P(SetupInstallOn, Everything)
{
    Source source;
    Read   read(source);

    ASSERT_EQ(read.status, INSTALL_OK) << read.failed;
    install_find(&read.set, "SDK")->chosen = false;

    Installed disk(GetParam() == LAYOUT_FAT32 ? 80 : 40, GetParam());
    auto      count = [](void *context, const char *, uint64_t done, uint64_t total)
    {
        auto *c = static_cast<uint64_t *>(context);

        EXPECT_LE(done, total);
        c[0]++;
        c[1] = done;
        return true;
    };
    uint64_t counters[2] = {0, 0};

    ASSERT_EQ(disk.run(source, &read.set, count, counters), INSTALL_OK);
    EXPECT_GT(counters[0], 5u);
    EXPECT_EQ(counters[1], install_bytes(&read.set) + source.packages["DOS64"]["EFI\\BOOT\\BOOTX64.EFI"].size());

    // Every chosen package's files, with their data, and their records; the SDK and the tests are not there.
    fs_volume *system = mount_any(&disk.system_device);

    for(auto &[name, files] : source.packages)
    {
        bool expected = name == "DOS64" || name == "DEMOS";

        for(auto &[path, data] : files) EXPECT_EQ(get(system, path), expected ? data : "(missing)") << path;

        std::string record = get(system, "DOS64\\PACKAGES\\" + name + ".INI");

        EXPECT_EQ(record.find("Name=" + name) != std::string::npos, expected) << name;
    }

    fs_entry entry;

    ASSERT_EQ(fs_walk(system, "\\DOS64\\NLS", &entry), FS_OK);
    EXPECT_TRUE(entry.attributes & FS_ATTR_DIRECTORY);

    fs_volume_info info;

    system->driver->info(system, &info);
    EXPECT_STREQ(info.label, "DOS64");
    fs_unmount(system);

    // The loader on the EFI System partition.
    fs_volume *esp = mount_any(&disk.esp_device);

    EXPECT_EQ(get(esp, "EFI\\BOOT\\BOOTX64.EFI"), source.packages["DOS64"]["EFI\\BOOT\\BOOTX64.EFI"]);
    fs_unmount(esp);

    Image part = disk.disk.extract(disk.plan.system.first, disk.plan.system.sectors);

    EXPECT_TRUE(GetParam() == LAYOUT_EXFAT ? fsck_exfat_clean(part) : fsck_fat_clean(part));
    EXPECT_TRUE(fsck_fat_clean(disk.disk.extract(disk.plan.esp.first, disk.plan.esp.sectors)));
}

TEST_P(SetupInstallOn, OverAnInstallation)
{
    Source source;
    auto   read = std::make_unique<Read>(source);

    ASSERT_EQ(read->status, INSTALL_OK) << read->failed;
    chosen_only(&read->set, {"DOS64"});

    Installed disk(GetParam() == LAYOUT_FAT32 ? 80 : 40, GetParam());

    ASSERT_EQ(disk.run(source, &read->set), INSTALL_OK);

    // The user's own file stays; a newer DOS64, with a smaller EDIT and without the country file, takes the old's
    // place.
    fs_volume *system = mount_any(&disk.system_device);

    ASSERT_TRUE(put(system, "AUTOEXEC.BAT", "@ECHO OFF\r\n"));
    fs_unmount(system);

    std::string newer = pattern(1000, 99);

    source.version                              = "1.1";
    source.packages["DOS64"]["DOS64\\EDIT.EXE"] = newer;
    source.packages["DOS64"].erase("DOS64\\Country data with a long name.SYS");
    source.publish();
    read = std::make_unique<Read>(source);
    ASSERT_EQ(read->status, INSTALL_OK) << read->failed;
    chosen_only(&read->set, {"DOS64"});
    ASSERT_EQ(disk.run(source, &read->set), INSTALL_OK);

    system = mount_any(&disk.system_device);
    EXPECT_EQ(get(system, "DOS64\\EDIT.EXE"), newer);
    EXPECT_EQ(get(system, "DOS64\\Country data with a long name.SYS"), "(missing)");
    EXPECT_EQ(get(system, "AUTOEXEC.BAT"), "@ECHO OFF\r\n");
    EXPECT_EQ(get(system, "COMMAND.COM"), source.packages["DOS64"]["COMMAND.COM"]);
    EXPECT_NE(get(system, "DOS64\\PACKAGES\\DOS64.INI").find("Version=1.1"), std::string::npos);
    fs_unmount(system);

    Image part = disk.disk.extract(disk.plan.system.first, disk.plan.system.sectors);

    EXPECT_TRUE(GetParam() == LAYOUT_EXFAT ? fsck_exfat_clean(part) : fsck_fat_clean(part));
}

TEST_P(SetupInstallOn, FirstBootAddsAppsToThePath)
{
    Source source;
    Read   read(source);

    ASSERT_EQ(read.status, INSTALL_OK) << read.failed;
    chosen_only(&read.set, {"DOS64"});

    Installed disk(GetParam() == LAYOUT_FAT32 ? 80 : 40, GetParam());

    ASSERT_EQ(disk.run(source, &read.set), INSTALL_OK);

    VolumeSource from(source.volume);
    install_job  job{};
    fs_volume   *system = mount_any(&disk.system_device);

    job.source   = &from.source;
    job.volume   = system;
    job.apps_bin = true;

    ASSERT_EQ(install_first_boot(&job), INSTALL_OK);
    EXPECT_EQ(get(system, "AUTOEXEC.BAT"),
              "@ECHO OFF\r\nPATH %PATH%;C:\\APPS\\BIN\r\nIF EXIST C:\\1STBOOT CONFIGURE\r\n");

    // Once is enough, for both lines.
    ASSERT_EQ(install_first_boot(&job), INSTALL_OK);
    EXPECT_EQ(get(system, "AUTOEXEC.BAT"),
              "@ECHO OFF\r\nPATH %PATH%;C:\\APPS\\BIN\r\nIF EXIST C:\\1STBOOT CONFIGURE\r\n");
    fs_unmount(system);
}

TEST_P(SetupInstallOn, FirstBoot)
{
    Source source;
    Read   read(source);

    ASSERT_EQ(read.status, INSTALL_OK) << read.failed;
    chosen_only(&read.set, {"DOS64"});

    Installed disk(GetParam() == LAYOUT_FAT32 ? 80 : 40, GetParam());

    ASSERT_EQ(disk.run(source, &read.set), INSTALL_OK);

    VolumeSource from(source.volume);
    install_job  job{};
    fs_volume   *system = mount_any(&disk.system_device);

    job.source = &from.source;
    job.volume = system;

    // A new installation: AUTOEXEC.BAT made, with the line, and the marker.
    ASSERT_EQ(install_first_boot(&job), INSTALL_OK);
    EXPECT_EQ(get(system, "AUTOEXEC.BAT"), "@ECHO OFF\r\nIF EXIST C:\\1STBOOT CONFIGURE\r\n");
    EXPECT_NE(get(system, "1STBOOT"), "(missing)");

    // Once is enough.
    ASSERT_EQ(install_first_boot(&job), INSTALL_OK);
    EXPECT_EQ(get(system, "AUTOEXEC.BAT"), "@ECHO OFF\r\nIF EXIST C:\\1STBOOT CONFIGURE\r\n");

    // A drive that keeps its files keeps its AUTOEXEC.BAT's lines, the last one ended, and the line goes after them.
    ASSERT_TRUE(put(system, "AUTOEXEC.BAT", "@ECHO OFF\r\nPROMPT $P$G"));
    ASSERT_EQ(install_first_boot(&job), INSTALL_OK);
    EXPECT_EQ(get(system, "AUTOEXEC.BAT"), "@ECHO OFF\r\nPROMPT $P$G\r\nIF EXIST C:\\1STBOOT CONFIGURE\r\n");
    fs_unmount(system);

    Image part = disk.disk.extract(disk.plan.system.first, disk.plan.system.sectors);

    EXPECT_TRUE(GetParam() == LAYOUT_EXFAT ? fsck_exfat_clean(part) : fsck_fat_clean(part));
}

TEST_P(SetupInstallOn, FileSystems)
{
    Source source;
    Read   read(source);

    ASSERT_EQ(read.status, INSTALL_OK) << read.failed;
    chosen_only(&read.set, {"DOS64"});

    Installed disk(GetParam() == LAYOUT_FAT32 ? 80 : 40, GetParam());

    ASSERT_EQ(disk.run(source, &read.set), INSTALL_OK);

    VolumeSource from(source.volume);
    install_job  job{};
    fs_volume   *system = mount_any(&disk.system_device);

    job.source = &from.source;
    job.volume = system;

    // A new installation: CONFIG.SYS made with the four drivers, the drive's own file system's first, UDF's before
    // CDs'.
    std::string lines = GetParam() == LAYOUT_EXFAT ? "IFS=C:\\DOS64\\EXFAT.IFS\r\nIFS=C:\\DOS64\\FAT.IFS\r\n"
                                                   : "IFS=C:\\DOS64\\FAT.IFS\r\nIFS=C:\\DOS64\\EXFAT.IFS\r\n";

    lines += "IFS=C:\\DOS64\\UDF.IFS\r\nIFS=C:\\DOS64\\CDFS.IFS\r\n";

    ASSERT_EQ(install_file_systems(&job), INSTALL_OK);
    EXPECT_EQ(get(system, "CONFIG.SYS"), lines);

    // Once is enough.
    ASSERT_EQ(install_file_systems(&job), INSTALL_OK);
    EXPECT_EQ(get(system, "CONFIG.SYS"), lines);

    // A drive that keeps its files keeps its CONFIG.SYS, which gets only the lines it lacks, before its own; EXFAT.IFS
    // is not FAT.IFS.
    ASSERT_TRUE(put(system, "CONFIG.SYS", "FILES=40\r\nIFS=D:\\EXFAT.IFS\r\n"));
    ASSERT_EQ(install_file_systems(&job), INSTALL_OK);
    EXPECT_EQ(get(system, "CONFIG.SYS"),
              "IFS=C:\\DOS64\\FAT.IFS\r\nIFS=C:\\DOS64\\UDF.IFS\r\nIFS=C:\\DOS64\\CDFS.IFS\r\nFILES=40\r\n"
              "IFS=D:\\EXFAT.IFS\r\n");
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

TEST(SetupInstall, Damaged)
{
    Source source;
    Read   read(source);

    ASSERT_EQ(read.status, INSTALL_OK) << read.failed;

    // A package changed after its index was made.
    std::string changed = source.archives["DEMOS"];

    changed[changed.size() / 2] ^= 1;
    ASSERT_TRUE(put(source.volume, "PACKAGES\\DEMOS.PKG", changed));

    Installed disk(40, LAYOUT_FAT16);

    EXPECT_EQ(disk.run(source, &read.set), INSTALL_DAMAGED);
}

TEST(SetupInstall, Stopped)
{
    Source source;
    Read   read(source);

    ASSERT_EQ(read.status, INSTALL_OK) << read.failed;

    Installed disk(40, LAYOUT_FAT16);
    int       left = 3;
    auto      stop = [](void *context, const char *, uint64_t, uint64_t) { return --*static_cast<int *>(context) > 0; };

    EXPECT_EQ(disk.run(source, &read.set, stop, &left), INSTALL_STOPPED);

    // What was written is whole.
    EXPECT_TRUE(fsck_fat_clean(disk.disk.extract(disk.plan.system.first, disk.plan.system.sectors)));
}

TEST(SetupInstall, Full)
{
    Source source;
    Read   read(source);

    ASSERT_EQ(read.status, INSTALL_OK) << read.failed;

    // A 3 MiB volume holds DOS64 and the demos, not the SDK too.
    Image image;

    image.bytes.assign(3 * MiB, 0);

    fs_device device = image.device();

    ASSERT_EQ(install_format(&device, LAYOUT_FAT16, nullptr, 0), FS_OK);

    fs_volume     *volume = mount_any(&device);
    fs_volume_info info;

    volume->driver->info(volume, &info);
    EXPECT_GT(install_needed(&read.set, info.cluster_size), info.free_clusters * info.cluster_size);

    install_job job{};

    job.source = &read.from.source;
    job.volume = volume;
    EXPECT_EQ(install_packages(&job, &read.set), INSTALL_FULL);
    EXPECT_STREQ(job.failed, "DEV\\BIN\\CLANG.EXE");
    fs_unmount(volume);
}
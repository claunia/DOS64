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
 * @brief Tests of installed packages: installing, upgrading, removing and verifying DOS64's and FreeDOS's packages
 * on a directory of the host, with their records.
 */

#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <pkg/install.h>

namespace
{
/** A drive: a directory of the host, with backslashes turned to slashes. */
struct Drive
{
    std::string root;
    pkg_target  target{};

    Drive()
    {
        char name[] = "/tmp/dos64-install-XXXXXX";

        root           = mkdtemp(name) ? name : "";
        target.context = this;
        target.exists  = [](void *c, const char *p, bool *directory)
        {
            struct stat st;

            if(stat(static_cast<Drive *>(c)->host(p).c_str(), &st) != 0) return false;

            *directory = S_ISDIR(st.st_mode);
            return true;
        };
        target.make_directory = [](void *c, const char *p)
        { return mkdir(static_cast<Drive *>(c)->host(p).c_str(), 0755) == 0; };
        target.remove_directory = [](void *c, const char *p)
        { return rmdir(static_cast<Drive *>(c)->host(p).c_str()) == 0; };
        target.remove = [](void *c, const char *p) { return unlink(static_cast<Drive *>(c)->host(p).c_str()) == 0; };
        target.create = [](void *c, const char *p) -> void *
        { return std::fopen(static_cast<Drive *>(c)->host(p).c_str(), "wb"); };
        target.write = [](void *f, const void *d, size_t n)
        { return std::fwrite(d, 1, n, static_cast<FILE *>(f)) == n; };
        target.finish = [](void *f) { return std::fclose(static_cast<FILE *>(f)) == 0; };
        target.open   = [](void *c, const char *p) -> void *
        { return std::fopen(static_cast<Drive *>(c)->host(p).c_str(), "rb"); };
        target.read = [](void *f, void *b, size_t n, size_t *done)
        {
            *done = std::fread(b, 1, n, static_cast<FILE *>(f));
            return !std::ferror(static_cast<FILE *>(f));
        };
        target.close = [](void *f) { std::fclose(static_cast<FILE *>(f)); };
        target.list  = [](void *c, const char *p, bool (*found)(void *, const char *), void *a)
        {
            DIR *dir = opendir(static_cast<Drive *>(c)->host(p).c_str());

            if(!dir) return false;

            for(dirent *e; (e = readdir(dir));)
                if(e->d_type == DT_REG && !found(a, e->d_name)) break;

            closedir(dir);
            return true;
        };
    }

    ~Drive() { std::system(("rm -rf " + root).c_str()); }

    std::string host(const char *path) const
    {
        std::string p = root + "/" + path;

        for(char &c : p)
            if(c == '\\') c = '/';

        return p;
    }

    bool has(const char *path) const
    {
        struct stat st;

        return stat(host(path).c_str(), &st) == 0;
    }

    std::string read(const char *path) const
    {
        std::ifstream in(host(path), std::ios::binary);

        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }

    void write(const char *path, const std::string &data) const
    {
        std::string h = host(path);

        std::system(("mkdir -p \"$(dirname '" + h + "')\"").c_str());
        std::ofstream(h, std::ios::binary) << data;
    }

    void make_dir(const char *path) const { std::system(("mkdir -p \"" + host(path) + "\"").c_str()); }
};

/** A package in memory, from its files, as mkpkg makes one. */
struct Package
{
    std::vector<uint8_t> bytes;
    pkg_zip              zip{};

    struct Text
    {
        const std::string *text;
        size_t             at;

        static bool give(void *c, void *b, size_t n, size_t *done)
        {
            auto *t = static_cast<Text *>(c);

            *done = std::min(n, t->text->size() - t->at);
            std::memcpy(b, t->text->data() + t->at, *done);
            t->at += *done;
            return true;
        }
    };

    static bool write_at(void *c, uint64_t at, const void *d, size_t n)
    {
        auto *b = static_cast<std::vector<uint8_t> *>(c);

        if(at + n > b->size()) b->resize(at + n);

        std::memcpy(b->data() + at, d, n);
        return true;
    }

    static bool read_at(void *c, uint64_t at, void *d, size_t n)
    {
        auto *b = static_cast<std::vector<uint8_t> *>(c);

        if(at + n > b->size()) return false;

        std::memcpy(d, b->data() + at, n);
        return true;
    }

    /** A DOS64 package; files named in @p config are configuration files, and @p lie gives a file a wrong hash.
     *  @p groups holds extra [Groups] lines, "Shortcut=<group>|<label>|<command>" each with its CRLF. */
    Package(const char *name, const char *version, const std::map<std::string, std::string> &files,
            const std::set<std::string> &config = {}, const std::string &lie = "", const std::string &groups = "")
    {
        pkg_manifest m;

        pkg_manifest_init(&m);
        std::snprintf(m.name, sizeof(m.name), "%s", name);
        std::snprintf(m.version, sizeof(m.version), "%s", version);

        for(auto &[path, data] : files)
        {
            uint8_t digest[32];

            pkg_sha256((path == lie ? data + "!" : data).data(), data.size() + (path == lie), digest);
            pkg_manifest_add_file(&m, path.c_str(), data.size(), digest, config.count(path) > 0);
        }

        char       *text     = pkg_manifest_format(&m);
        std::string manifest = text;

        if(!groups.empty()) manifest += "\r\n[Groups]\r\n" + groups;

        std::free(text);
        pkg_manifest_free(&m);

        std::map<std::string, std::string> all = files;

        all[PKG_MANIFEST_FILE] = manifest;
        make(all);
    }

    /** A FreeDOS package, as it is: its files, the LSM among them. */
    explicit Package(const std::map<std::string, std::string> &files) { make(files); }

    void make(const std::map<std::string, std::string> &files)
    {
        pkg_zip_writer w;
        pkg_zip_time   when{2026, 12, 19, 12, 0, 0};

        EXPECT_EQ(pkg_zip_create(&w, write_at, &bytes, 3), PKG_ZIP_OK);

        for(auto &[path, data] : files)
        {
            Text t{&data, 0};

            EXPECT_EQ(pkg_zip_add(&w, path.c_str(), 0x20, &when, Text::give, &t), PKG_ZIP_OK);
        }

        EXPECT_EQ(pkg_zip_finish(&w, nullptr), PKG_ZIP_OK);
        EXPECT_EQ(pkg_zip_open(&zip, read_at, &bytes, bytes.size()), PKG_ZIP_OK);
    }

    ~Package() { pkg_zip_close(&zip); }
};

struct Installed
{
    Drive  drive;
    pkg_db db{};

    ~Installed() { pkg_db_free(&db); }

    pkg_status install(const Package &p, pkg_report *report, bool force = false, pkg_kind kind = PKG_KIND_DOS64,
                       const char *name = nullptr)
    {
        pkg_options options{};

        options.force = force;
        return pkg_install(&drive.target, &db, &p.zip, kind, name, &options, report);
    }

    /** The records as they are on the drive. */
    pkg_db reload()
    {
        pkg_db again;

        EXPECT_EQ(pkg_db_load(&drive.target, &again), PKG_OK);
        return again;
    }
};

std::vector<std::string> list(const pkg_paths &p) { return std::vector<std::string>(p.paths, p.paths + p.count); }
}  // namespace

TEST(PkgInstall, InstallVerifyRemove)
{
    Installed  i;
    pkg_report report;

    // A directory there before stays when the package goes.
    i.drive.write("DOS64\\USER.TXT", "mine");

    Package tools("TOOLS", "1.0",
                  {
                      {"DOS64\\TOOL.EXE", "MZ tool"},
                      {"DOS64\\TOOLS\\A.DAT", std::string(70000, 'a')},
                      {"DOS64\\TOOLS\\B.INI", "x=1\r\n"},
    },
                  {"DOS64\\TOOLS\\B.INI"});

    ASSERT_EQ(i.install(tools, &report), PKG_OK) << report.failed;
    EXPECT_EQ(i.drive.read("DOS64\\TOOLS\\A.DAT"), std::string(70000, 'a'));
    EXPECT_TRUE(i.drive.has("DOS64\\PACKAGES\\TOOLS.INI"));
    pkg_report_free(&report);

    // The record, read again from the drive.
    pkg_db db = i.reload();

    ASSERT_EQ(db.count, 1u);

    const pkg_record *r = pkg_db_find(&db, "tools");

    ASSERT_NE(r, nullptr);
    EXPECT_TRUE(r->complete);
    EXPECT_EQ(r->kind, PKG_KIND_DOS64);
    EXPECT_EQ(r->manifest.file_count, 3u);
    ASSERT_EQ(r->directory_count, 1u);  // DOS64 was there; DOS64\TOOLS is the package's.
    EXPECT_STREQ(r->directories[0], "DOS64\\TOOLS");
    EXPECT_EQ(pkg_db_owner(&db, "dos64\\tool.exe"), r);
    EXPECT_EQ(pkg_db_owner(&db, "DOS64\\USER.TXT"), nullptr);

    // Verifying: what changed or went is damaged.
    EXPECT_EQ(pkg_verify_files(&i.drive.target, r, &report), PKG_OK);
    EXPECT_EQ(report.damaged.count, 0u);
    pkg_report_free(&report);

    i.drive.write("DOS64\\TOOL.EXE", "changed");
    unlink(i.drive.host("DOS64\\TOOLS\\B.INI").c_str());
    EXPECT_EQ(pkg_verify_files(&i.drive.target, r, &report), PKG_OK);
    EXPECT_EQ(list(report.damaged), (std::vector<std::string>{"DOS64\\TOOL.EXE", "DOS64\\TOOLS\\B.INI"}));
    pkg_report_free(&report);
    pkg_db_free(&db);

    // Removing: the changed file stays, the rest goes, with the directory the package made.
    ASSERT_EQ(pkg_remove(&i.drive.target, &i.db, "TOOLS", nullptr, &report), PKG_OK) << report.failed;
    EXPECT_EQ(list(report.kept), std::vector<std::string>{"DOS64\\TOOL.EXE"});
    EXPECT_FALSE(i.drive.has("DOS64\\TOOLS"));
    EXPECT_TRUE(i.drive.has("DOS64\\TOOL.EXE"));
    EXPECT_TRUE(i.drive.has("DOS64\\USER.TXT"));
    EXPECT_FALSE(i.drive.has("DOS64\\PACKAGES\\TOOLS.INI"));
    EXPECT_EQ(i.db.count, 0u);
    EXPECT_EQ(pkg_remove(&i.drive.target, &i.db, "TOOLS", nullptr, &report), PKG_NOT_INSTALLED);
    pkg_report_free(&report);
}

TEST(PkgInstall, RemovingLeavesNoEmptyDirectories)
{
    Installed  i;
    pkg_report report;

    // The package's files were there already, as on a drive DOS64 was copied to before its packages: it takes them,
    // and its directories, which it did not make, go with it when they are left empty.
    i.drive.write("GAMES\\WOLF\\WOLF.EXE", "MZ wolf");
    i.drive.write("GAMES\\WOLF\\DATA\\MAP.DAT", "map");
    i.drive.write("GAMES\\MINE.TXT", "mine");

    Package games("GAMES", "1",
                  {
                      {     "GAMES\\WOLF\\WOLF.EXE", "MZ wolf"},
                      {"GAMES\\WOLF\\DATA\\MAP.DAT",     "map"}
    });

    ASSERT_EQ(i.install(games, &report), PKG_OK);
    pkg_report_free(&report);
    EXPECT_EQ(i.db.records[0].directory_count, 0u);

    ASSERT_EQ(pkg_remove(&i.drive.target, &i.db, "GAMES", nullptr, &report), PKG_OK);
    EXPECT_FALSE(i.drive.has("GAMES\\WOLF"));
    EXPECT_TRUE(i.drive.has("GAMES\\MINE.TXT"));  // Not empty: it stays.
    pkg_report_free(&report);
}

TEST(PkgInstall, Upgrade)
{
    Installed  i;
    pkg_report report;

    Package v1("TOOLS", "1.0",
               {
                   {    "DOS64\\TOOL.EXE",      "v1"},
                   {"DOS64\\TOOLS\\A.INI", "a=1\r\n"},
                   {"DOS64\\TOOLS\\B.INI", "b=1\r\n"},
                   {    "DOS64\\OLD1.TXT",     "old"},
                   {    "DOS64\\OLD2.TXT",     "old"},
    },
               {"DOS64\\TOOLS\\A.INI", "DOS64\\TOOLS\\B.INI"});

    ASSERT_EQ(i.install(v1, &report), PKG_OK);
    pkg_report_free(&report);

    // The user changes a configuration file and a file the new version drops.
    i.drive.write("DOS64\\TOOLS\\A.INI", "a=mine\r\n");
    i.drive.write("DOS64\\OLD2.TXT", "changed");

    Package v2("TOOLS", "2.0",
               {
                   {    "DOS64\\TOOL.EXE",      "v2"},
                   {"DOS64\\TOOLS\\A.INI", "a=2\r\n"},
                   {"DOS64\\TOOLS\\B.INI", "b=2\r\n"},
                   {     "DOS64\\NEW.TXT",     "new"},
    },
               {"DOS64\\TOOLS\\A.INI", "DOS64\\TOOLS\\B.INI"});

    ASSERT_EQ(i.install(v2, &report), PKG_OK) << report.failed;
    EXPECT_EQ(i.drive.read("DOS64\\TOOL.EXE"), "v2");
    EXPECT_EQ(i.drive.read("DOS64\\TOOLS\\A.INI"), "a=mine\r\n");
    EXPECT_EQ(i.drive.read("DOS64\\TOOLS\\A.INI.NEW"), "a=2\r\n");
    EXPECT_EQ(i.drive.read("DOS64\\TOOLS\\B.INI"), "b=2\r\n");  // Unchanged by the user: upgraded.
    EXPECT_FALSE(i.drive.has("DOS64\\TOOLS\\B.INI.NEW"));
    EXPECT_FALSE(i.drive.has("DOS64\\OLD1.TXT"));
    EXPECT_EQ(i.drive.read("DOS64\\OLD2.TXT"), "changed");
    EXPECT_EQ(list(report.renewed), std::vector<std::string>{"DOS64\\TOOLS\\A.INI"});
    EXPECT_EQ(list(report.kept), std::vector<std::string>{"DOS64\\OLD2.TXT"});
    pkg_report_free(&report);

    pkg_db db = i.reload();

    ASSERT_EQ(db.count, 1u);
    EXPECT_STREQ(db.records[0].manifest.version, "2.0");
    EXPECT_EQ(db.records[0].manifest.file_count, 4u);
    // The directory the first version made is still the package's.
    ASSERT_EQ(db.records[0].directory_count, 1u);
    pkg_db_free(&db);
}

TEST(PkgInstall, Conflicts)
{
    Installed  i;
    pkg_report report;

    Package a("A", "1",
              {
                  {"DOS64\\SHARED.DAT", "a"}
    });

    ASSERT_EQ(i.install(a, &report), PKG_OK);
    pkg_report_free(&report);

    // Another package's file.
    Package b("B", "1",
              {
                  {"DOS64\\SHARED.DAT", "b"},
                  {     "DOS64\\B.DAT", "b"}
    });

    EXPECT_EQ(i.install(b, &report), PKG_CONFLICT);
    EXPECT_EQ(list(report.conflicts), std::vector<std::string>{"DOS64\\SHARED.DAT"});
    EXPECT_FALSE(i.drive.has("DOS64\\B.DAT"));
    EXPECT_FALSE(i.drive.has("DOS64\\PACKAGES\\B.INI"));
    EXPECT_EQ(i.db.count, 1u);
    pkg_report_free(&report);

    // A file of no package that differs, which force writes over; one as the package has it is taken.
    i.drive.write("DOS64\\C.DAT", "user's");
    i.drive.write("DOS64\\SAME.DAT", "same");

    Package c("C", "1",
              {
                  {   "DOS64\\C.DAT",    "c"},
                  {"DOS64\\SAME.DAT", "same"}
    });

    EXPECT_EQ(i.install(c, &report), PKG_CONFLICT);
    EXPECT_EQ(list(report.conflicts), std::vector<std::string>{"DOS64\\C.DAT"});
    pkg_report_free(&report);
    EXPECT_EQ(i.install(c, &report, true), PKG_OK);
    EXPECT_EQ(i.drive.read("DOS64\\C.DAT"), "c");
    pkg_report_free(&report);
}

TEST(PkgInstall, FreeDos)
{
    Installed  i;
    pkg_report report;

    Package edlin({
        {    "APPINFO\\EDLIN.LSM", "Begin3\r\nTitle: EDLIN\r\nVersion: 2.24\r\nDescription: Line editor\r\nEnd\r\n"},
        {        "BIN\\EDLIN.EXE",                                                                       "MZ edlin"},
        {    "DOC\\EDLIN\\README",                                                                        "read me"},
        {"SOURCE\\EDLIN\\EDLIN.C",                                                                   "int main(){}"},
    });

    ASSERT_EQ(i.install(edlin, &report, false, PKG_KIND_FREEDOS, "EDLIN"), PKG_OK) << report.failed;
    EXPECT_EQ(i.drive.read("FREEDOS\\BIN\\EDLIN.EXE"), "MZ edlin");
    EXPECT_TRUE(i.drive.has("FREEDOS\\APPINFO\\EDLIN.LSM"));
    EXPECT_FALSE(i.drive.has("FREEDOS\\SOURCE"));  // Sources only when asked for.
    EXPECT_TRUE(i.drive.has("DOS64\\PACKAGES\\EDLIN.LSM"));
    pkg_report_free(&report);

    pkg_db db = i.reload();

    ASSERT_EQ(db.count, 1u);
    EXPECT_EQ(db.records[0].kind, PKG_KIND_FREEDOS);
    EXPECT_STREQ(db.records[0].manifest.version, "2.24");
    EXPECT_STREQ(db.records[0].manifest.description, "Line editor");

    // The hashes were learnt as the files were written.
    EXPECT_EQ(pkg_verify_files(&i.drive.target, &db.records[0], &report), PKG_OK);
    EXPECT_EQ(report.damaged.count, 0u);
    pkg_report_free(&report);
    pkg_db_free(&db);

    // Removed whole: \FREEDOS, which it made, goes with it.
    ASSERT_EQ(pkg_remove(&i.drive.target, &i.db, "EDLIN", nullptr, &report), PKG_OK);
    EXPECT_FALSE(i.drive.has("FREEDOS"));
    EXPECT_FALSE(i.drive.has("DOS64\\PACKAGES\\EDLIN.LSM"));
    pkg_report_free(&report);

    // Without its LSM it is no FreeDOS package.
    Package bare({
        {"BIN\\X.EXE", "MZ"}
    });

    EXPECT_EQ(i.install(bare, &report, false, PKG_KIND_FREEDOS, "X"), PKG_NOT_A_PACKAGE);
    pkg_report_free(&report);
}

TEST(PkgInstall, DamagedAndStopped)
{
    Installed  i;
    pkg_report report;

    // A file that is not what the manifest says: the install stops there, incomplete, and is removed whole.
    Package bad("BAD", "1",
                {
                    {"DOS64\\A.DAT", "a"},
                    {"DOS64\\B.DAT", "b"},
                    {"DOS64\\C.DAT", "c"}
    },
                {}, "DOS64\\B.DAT");

    EXPECT_EQ(i.install(bad, &report), PKG_CORRUPT);
    EXPECT_STREQ(report.failed, "DOS64\\B.DAT");
    pkg_report_free(&report);

    pkg_db db = i.reload();

    ASSERT_EQ(db.count, 1u);
    EXPECT_FALSE(db.records[0].complete);
    pkg_db_free(&db);

    ASSERT_EQ(pkg_remove(&i.drive.target, &i.db, "BAD", nullptr, &report), PKG_OK);
    EXPECT_FALSE(i.drive.has("DOS64\\A.DAT"));
    EXPECT_FALSE(i.drive.has("DOS64\\B.DAT"));
    pkg_report_free(&report);

    // Stopped half way: recorded as incomplete too.
    Package     big("BIG", "1",
                    {
                        {"DOS64\\1.DAT", std::string(200000, '1')},
                        {"DOS64\\2.DAT", "2"}
    });
    int         calls = 0;
    pkg_options options{};

    options.progress = [](void *c, const char *, uint64_t, uint64_t) { return ++*static_cast<int *>(c) < 3; };
    options.context  = &calls;
    EXPECT_EQ(pkg_install(&i.drive.target, &i.db, &big.zip, PKG_KIND_DOS64, nullptr, &options, &report), PKG_STOPPED);
    pkg_report_free(&report);

    db = i.reload();
    ASSERT_EQ(db.count, 1u);
    EXPECT_FALSE(db.records[0].complete);
    pkg_db_free(&db);
}

TEST(PkgInstall, Dos64StaysInstalled)
{
    Installed  i;
    pkg_report report;
    Package    dos64("DOS64", "0.1",
                     {
                         {"DOS64.SYS", "kernel"}
    });

    ASSERT_EQ(i.install(dos64, &report), PKG_OK);
    pkg_report_free(&report);
    EXPECT_EQ(pkg_remove(&i.drive.target, &i.db, "dos64", nullptr, &report), PKG_PROTECTED);
    EXPECT_TRUE(i.drive.has("DOS64.SYS"));
    pkg_report_free(&report);
}
TEST(PkgInstall, GroupShortcutsMergeIntoMaxviewIni)
{
    Installed  i;
    pkg_report report;

    // MAXVIEW.INI with Main and a user's own group, numbered with a gap.
    const std::string ini = "[Prefs]\r\n"
                            "ConfirmDeletes=1\r\n"
                            "\r\n"
                            "[Group1]\r\n"
                            "Name=Main\r\n"
                            "Shortcut1=Control Panel|C:\\DOS64\\SAPPHIRE\\CPANEL.APP\r\n"
                            "\r\n"
                            "[Group7]\r\n"
                            "Name=Mine\r\n"
                            "Shortcut1=My Tool|C:\\TOOLS\\MY.EXE\r\n";

    i.drive.write("DOS64\\SAPPHIRE\\MAXVIEW.INI", ini);

    Package paint("PAINT", "0.01", {{"APPS\\PAINT\\PAINT.APP", "MZ paint"}}, {}, "",
                  "Shortcut=Applications|Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP\r\n");

    ASSERT_EQ(i.install(paint, &report), PKG_OK) << report.failed;

    // The Applications group is created at the end, after the highest number, the rest kept byte for byte.
    const std::string merged = i.drive.read("DOS64\\SAPPHIRE\\MAXVIEW.INI");

    EXPECT_EQ(merged, ini + "\r\n[Group8]\r\nName=Applications\r\n"
                               "Shortcut1=Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP\r\n");
    pkg_report_free(&report);

    // An upgrade changes nothing: not renumbered, not moved, not duplicated.
    ASSERT_EQ(i.install(paint, &report, true), PKG_OK) << report.failed;
    EXPECT_EQ(i.drive.read("DOS64\\SAPPHIRE\\MAXVIEW.INI"), merged);
    pkg_report_free(&report);

    // Removing the package takes the shortcut out and the group it left empty with it.
    ASSERT_EQ(pkg_remove(&i.drive.target, &i.db, "PAINT", nullptr, &report), PKG_OK) << report.failed;
    EXPECT_EQ(i.drive.read("DOS64\\SAPPHIRE\\MAXVIEW.INI"), ini);
    pkg_report_free(&report);
}

TEST(PkgInstall, UpgradeDropsOnlyTheRemovedShortcuts)
{
    Installed  i;
    pkg_report report;

    i.drive.make_dir("DOS64\\SAPPHIRE");

    Package v1("PAINT", "0.01", {{"APPS\\PAINT\\PAINT.APP", "MZ paint"}}, {}, "",
               "Shortcut=Applications|Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP\r\n"
               "Shortcut=Applications|Paint 2|C:\\APPS\\PAINT\\PAINT2.APP\r\n");

    ASSERT_EQ(i.install(v1, &report), PKG_OK) << report.failed;
    pkg_report_free(&report);

    const std::string first = i.drive.read("DOS64\\SAPPHIRE\\MAXVIEW.INI");

    EXPECT_EQ(first, "[Group1]\r\nName=Applications\r\n"
                     "Shortcut1=Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP\r\n"
                     "Shortcut2=Paint 2|C:\\APPS\\PAINT\\PAINT2.APP\r\n");

    // v2 drops the second shortcut: it goes, and the first stays on its own line, in its own section.
    Package v2("PAINT", "0.02", {{"APPS\\PAINT\\PAINT.APP", "MZ paint"}}, {}, "",
               "Shortcut=Applications|Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP\r\n");

    ASSERT_EQ(i.install(v2, &report, true), PKG_OK) << report.failed;

    EXPECT_EQ(i.drive.read("DOS64\\SAPPHIRE\\MAXVIEW.INI"),
              "[Group1]\r\nName=Applications\r\nShortcut1=Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP\r\n");
    pkg_report_free(&report);
}

TEST(PkgInstall, GroupShortcutsCreateMaxviewIni)
{
    Installed  i;
    pkg_report report;

    i.drive.make_dir("DOS64\\SAPPHIRE"); /* MAXVIEW's directory, as its install leaves it */

    Package paint("PAINT", "0.01", {{"APPS\\PAINT\\PAINT.APP", "MZ paint"}}, {}, "",
                  "Shortcut=Applications|Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP\r\n");

    ASSERT_EQ(i.install(paint, &report), PKG_OK) << report.failed;
    EXPECT_EQ(i.drive.read("DOS64\\SAPPHIRE\\MAXVIEW.INI"),
              "[Group1]\r\nName=Applications\r\nShortcut1=Sapphire Paint|C:\\APPS\\PAINT\\PAINT.APP\r\n");
    pkg_report_free(&report);

    // Removing it empties the file, which goes away.
    ASSERT_EQ(pkg_remove(&i.drive.target, &i.db, "PAINT", nullptr, &report), PKG_OK) << report.failed;
    EXPECT_FALSE(i.drive.has("DOS64\\SAPPHIRE\\MAXVIEW.INI"));
    pkg_report_free(&report);
}
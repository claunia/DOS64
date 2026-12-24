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
 * @file passwords_tests.cpp
 * @brief Unit tests for the kernel's checks of passwords, as DR DOS 6 made them, on FAT16 and FAT32 images.
 */

#include <cstdlib>
#include <cstring>
#include <set>
#include <string>

#include <gtest/gtest.h>

#include "image.h"

extern "C"
{
#include <fs/path.h>

#include "fs/passwords.h"
}

namespace
{
/** Names that exist, for passwords_split. */
bool exists(void *context, const char *path) { return static_cast<std::set<std::string> *>(context)->count(path); }

struct Split
{
    std::string     clean;
    passwords_given given;
};

Split split(const char *path, std::set<std::string> names = {})
{
    Split result;
    char  clean[FS_PATH_MAX];

    EXPECT_TRUE(passwords_split(path, clean, sizeof(clean), &result.given, exists, &names));
    result.clean = clean;
    return result;
}
}  // namespace

TEST(Passwords, SplitTakesThePasswordsOut)
{
    Split s = split("C:\\T\\R.TXT");

    EXPECT_EQ(s.clean, "C:\\T\\R.TXT");
    EXPECT_STREQ(s.given.last, "");
    EXPECT_EQ(s.given.count, 0);

    s = split("r.txt;fpw");
    EXPECT_EQ(s.clean, "r.txt");
    EXPECT_STREQ(s.given.last, "fpw");

    s = split("\\p;dpw\\in.txt");
    EXPECT_EQ(s.clean, "\\p\\in.txt");
    EXPECT_STREQ(s.given.last, "");
    ASSERT_EQ(s.given.count, 1);
    EXPECT_STREQ(s.given.directories[0].name, "p");
    EXPECT_STREQ(s.given.directories[0].password, "dpw");

    s = split("C:\\A;one\\B;two\\*.TXT;three");
    EXPECT_EQ(s.clean, "C:\\A\\B\\*.TXT");
    EXPECT_STREQ(s.given.last, "three");
    ASSERT_EQ(s.given.count, 2);
    EXPECT_STREQ(s.given.directories[1].name, "B");
    EXPECT_STREQ(s.given.directories[1].password, "two");

    // Only the first eight characters count, as DR-DOS's do.
    s = split("x;0123456789");
    EXPECT_STREQ(s.given.last, "01234567");
}

TEST(Passwords, SplitKeepsNamesWithTheirOwnSemicolon)
{
    Split s = split("\\Notes;old\\a.txt;pw", {"\\Notes;old"});

    EXPECT_EQ(s.clean, "\\Notes;old\\a.txt");
    EXPECT_EQ(s.given.count, 0);
    EXPECT_STREQ(s.given.last, "pw");

    // A name with two: the password follows the last.
    s = split("a;b;pw");
    EXPECT_EQ(s.clean, "a;b");
    EXPECT_STREQ(s.given.last, "pw");

    // A name that is only a password is left alone.
    s = split(";pw");
    EXPECT_EQ(s.clean, ";pw");
}

namespace
{
/** The passwords' view of a lib/fs volume, as the kernel's is of a volume through its FSD. */
fs_status lookup(void *context, const char *path, fs_entry *entry)
{ return fs_walk(static_cast<fs_volume *>(context), path, entry); }

fs_status read_file(void *context, const char *path, uint8_t **data, size_t *size)
{
    auto    *v = static_cast<fs_volume *>(context);
    fs_entry entry;
    fs_file *file;
    size_t   done = 0;

    *data = nullptr;
    *size = 0;

    fs_status status = fs_walk(v, path, &entry);

    if(status != FS_OK) return status;

    *data = static_cast<uint8_t *>(malloc(entry.size ? entry.size : 1));

    if((status = v->driver->file_open(v, &entry, &file)) != FS_OK) return status;

    status = v->driver->file_read(file, 0, *data, entry.size, &done);
    v->driver->file_close(file);
    *size = done;
    return status;
}

fs_status write_file(void *context, const char *path, const uint8_t *data, size_t size)
{
    auto       *v = static_cast<fs_volume *>(context);
    fs_entry    entry, directory;
    std::string dir(path), name;
    size_t      slash = dir.rfind('\\');

    name = dir.substr(slash + 1);
    dir  = slash ? dir.substr(0, slash) : "\\";

    bool exists = fs_walk(v, path, &entry) == FS_OK;

    if(!size) return exists ? v->driver->remove(v, &entry) : FS_OK;

    if(!exists)
    {
        EXPECT_EQ(fs_walk(v, dir.c_str(), &directory), FS_OK);
        EXPECT_EQ(v->driver->create(v, &directory, name.c_str(), FS_ATTR_HIDDEN | FS_ATTR_SYSTEM, &entry), FS_OK);
    }

    fs_file *file;
    size_t   done = 0;

    EXPECT_EQ(v->driver->file_open(v, &entry, &file), FS_OK);
    v->driver->file_truncate(file, 0);

    fs_status status = v->driver->file_write(file, 0, data, size, &done);

    v->driver->file_close(file);
    return status;
}

fs_status set_drdos(void *context, const char *path, uint16_t hash, uint16_t rights)
{
    auto    *v = static_cast<fs_volume *>(context);
    fs_entry entry;

    fs_status status = fs_walk(v, path, &entry);

    return status == FS_OK ? v->driver->set_drdos_password(v, &entry, hash, rights) : status;
}

passwords_volume view(fs_volume *v)
{ return {v, fs_password_drdos_volume(v), lookup, read_file, write_file, set_drdos, malloc, free}; }

class Checks : public ::testing::TestWithParam<const char *>
{
protected:
    Image      image;
    fs_volume *volume = nullptr;
    fs_entry   root{};
    uint8_t    salt[FS_PASSWORD_SALT] = {1, 2, 3};

    void SetUp() override
    {
        std::string path = image_path(GetParam());

        if(path.empty()) GTEST_SKIP() << "test images were not built";

        ASSERT_TRUE(image.load(path));

        fs_device device = image.device();

        ASSERT_EQ(fs_fat_driver.mount(&device, &volume), FS_OK);
        ASSERT_EQ(volume->driver->root(volume, &root), FS_OK);

        // As C:\T and C:\P were on DR DOS 6.
        fs_entry t = make(root, "T", FS_ATTR_DIRECTORY), p = make(root, "P", FS_ATTR_DIRECTORY);

        protect(t, make(t, "R.TXT"), FS_DRDOS_LEVEL_READ, "fpw");
        protect(t, make(t, "W.TXT"), FS_DRDOS_LEVEL_WRITE, "fpw");
        protect(t, make(t, "D.TXT"), FS_DRDOS_LEVEL_DELETE, "fpw");
        make(t, "PLAIN.TXT");
        make(p, "Q");

        fs_entry sub = make(p, "SUB", FS_ATTR_DIRECTORY);

        make(sub, "IN.TXT");
        protect(root, p, FS_DRDOS_LEVEL_READ, "dpw");
    }

    void TearDown() override
    {
        if(volume) fs_unmount(volume);
    }

    fs_entry make(const fs_entry &directory, const char *name, uint8_t attributes = 0)
    {
        fs_entry made{};

        EXPECT_EQ(volume->driver->create(volume, &directory, name, attributes, &made), FS_OK) << name;
        return made;
    }

    void protect(const fs_entry &directory, const fs_entry &entry, uint16_t rights, const char *password)
    {
        fs_entry found;

        ASSERT_EQ(fs_lookup(volume, &directory, entry.name, &found), FS_OK);
        ASSERT_EQ(fs_password_set(volume, &directory, &found, rights, password, salt), FS_OK);
    }

    /** Checks a path as a program wrote it, from the root, with C:'s current directory and the global password. */
    fs_status check(const char *written, uint16_t needs, const char *current = "\\", const char *global = nullptr)
    {
        Split s = split(written);

        passwords_volume v = view(volume);

        return passwords_check(&v, s.clean.c_str(), current, needs, &s.given, s.given.last, global);
    }
};
}  // namespace

INSTANTIATE_TEST_SUITE_P(Images, Checks, ::testing::Values("fat16.img", "fat32.img"));

TEST_P(Checks, FilesNeedTheirPasswordForWhatTheirLevelProtects)
{
    // TYPE R.TXT, ECHO x>>W.TXT, DEL D.TXT and the rest, as DR DOS 6 answered them.
    EXPECT_EQ(check("\\T\\R.TXT", FS_DRDOS_NEEDS_READ), FS_BAD_PASSWORD);
    EXPECT_EQ(check("\\T\\R.TXT;fpw", FS_DRDOS_NEEDS_READ), FS_OK);
    EXPECT_EQ(check("\\T\\R.TXT;FPW", FS_DRDOS_NEEDS_READ), FS_OK);
    EXPECT_EQ(check("\\T\\R.TXT;bad", FS_DRDOS_NEEDS_READ), FS_BAD_PASSWORD);
    EXPECT_EQ(check("\\T\\R.TXT", FS_DRDOS_NEEDS_DELETE), FS_BAD_PASSWORD);

    EXPECT_EQ(check("\\T\\W.TXT", FS_DRDOS_NEEDS_READ), FS_OK);
    EXPECT_EQ(check("\\T\\W.TXT", FS_DRDOS_NEEDS_WRITE), FS_BAD_PASSWORD);
    EXPECT_EQ(check("\\T\\W.TXT", FS_DRDOS_NEEDS_READ | FS_DRDOS_NEEDS_WRITE), FS_BAD_PASSWORD);
    EXPECT_EQ(check("\\T\\W.TXT;fpw", FS_DRDOS_NEEDS_WRITE), FS_OK);

    EXPECT_EQ(check("\\T\\D.TXT", FS_DRDOS_NEEDS_WRITE), FS_OK);
    EXPECT_EQ(check("\\T\\D.TXT", FS_DRDOS_NEEDS_DELETE), FS_BAD_PASSWORD);
    EXPECT_EQ(check("\\T\\D.TXT;fpw", FS_DRDOS_NEEDS_DELETE), FS_OK);

    EXPECT_EQ(check("\\T\\PLAIN.TXT", FS_DRDOS_NEEDS_DELETE), FS_OK);
    EXPECT_EQ(check("\\T\\NEW.TXT", FS_DRDOS_NEEDS_WRITE), FS_OK) << "a name not there is the caller's";
    EXPECT_EQ(check("\\T\\R.TXT", 0), FS_OK) << "a name only looked at";
}

TEST_P(Checks, DirectoriesNeedTheirPasswordToBeGoneThrough)
{
    // TYPE \P\Q, \P;DPW\Q, \P\Q;DPW, CD \P and DIR \P;DPW on DR DOS 6.
    EXPECT_EQ(check("\\P\\Q", FS_DRDOS_NEEDS_READ), FS_BAD_PASSWORD);
    EXPECT_EQ(check("\\P;dpw\\Q", FS_DRDOS_NEEDS_READ), FS_OK);
    EXPECT_EQ(check("\\P\\Q;dpw", FS_DRDOS_NEEDS_READ), FS_BAD_PASSWORD) << "a file's password is not its directory's";
    EXPECT_EQ(check("\\P", FS_DRDOS_NEEDS_READ), FS_BAD_PASSWORD);
    EXPECT_EQ(check("\\P;dpw", FS_DRDOS_NEEDS_READ), FS_OK);
    EXPECT_EQ(check("\\P\\NEW.TXT", 0), FS_BAD_PASSWORD) << "making a file in it";
    EXPECT_EQ(check("\\P\\SUB\\IN.TXT", FS_DRDOS_NEEDS_READ), FS_BAD_PASSWORD);
    EXPECT_EQ(check("\\p;DPW\\sub\\in.txt", FS_DRDOS_NEEDS_READ), FS_OK);

    // Removing or renaming it.
    EXPECT_EQ(check("\\P", FS_DRDOS_NEEDS_DELETE), FS_BAD_PASSWORD);
    EXPECT_EQ(check("\\P;dpw", FS_DRDOS_NEEDS_DELETE), FS_OK);

    // The directory alone may be listed in its parent.
    EXPECT_EQ(check("\\P", 0), FS_OK);
}

TEST_P(Checks, TheCurrentDirectoryAndThoseAboveItNeedNone)
{
    // After CD \P;DPW, TYPE Q and TYPE \P\Q work; from C:\, \P\SUB\..\Q does not.
    EXPECT_EQ(check("\\P\\Q", FS_DRDOS_NEEDS_READ, "\\P"), FS_OK);
    EXPECT_EQ(check("\\P\\SUB\\IN.TXT", FS_DRDOS_NEEDS_READ, "\\P\\SUB"), FS_OK);
    EXPECT_EQ(check("\\P", FS_DRDOS_NEEDS_READ, "\\p\\sub"), FS_OK);
    EXPECT_EQ(check("\\P\\Q", FS_DRDOS_NEEDS_READ, "\\T"), FS_BAD_PASSWORD);

    // The current directory's files keep their own passwords, and removing it still needs its password.
    EXPECT_EQ(check("\\T\\R.TXT", FS_DRDOS_NEEDS_READ, "\\T"), FS_BAD_PASSWORD);
    EXPECT_EQ(check("\\P", FS_DRDOS_NEEDS_DELETE, "\\P"), FS_BAD_PASSWORD);
}

TEST_P(Checks, TheGlobalPasswordOpensEverythingItIs)
{
    // PASSWORD /G:FPW, then TYPE \T\R.TXT works and TYPE \P\Q does not.
    EXPECT_EQ(check("\\T\\R.TXT", FS_DRDOS_NEEDS_READ, "\\", "fpw"), FS_OK);
    EXPECT_EQ(check("\\T\\D.TXT", FS_DRDOS_NEEDS_DELETE, "\\", "FPW"), FS_OK);
    EXPECT_EQ(check("\\P\\Q", FS_DRDOS_NEEDS_READ, "\\", "fpw"), FS_BAD_PASSWORD);
    EXPECT_EQ(check("\\P\\Q", FS_DRDOS_NEEDS_READ, "\\", "dpw"), FS_OK);
    EXPECT_EQ(check("\\T\\R.TXT", FS_DRDOS_NEEDS_READ, "\\", ""), FS_BAD_PASSWORD);
}

TEST_P(Checks, PasswordsAreSetMovedAndForgottenThroughTheVolume)
{
    passwords_volume v = view(volume);
    fs_password      kept;

    // PASSWORD /W:NEW, then /R keeping it.
    ASSERT_EQ(passwords_set(&v, "\\T\\PLAIN.TXT", FS_DRDOS_LEVEL_WRITE, "new", salt), FS_OK);
    ASSERT_EQ(passwords_get(&v, "\\T\\PLAIN.TXT", &kept), FS_OK);
    EXPECT_EQ(kept.rights, FS_DRDOS_LEVEL_WRITE);
    EXPECT_TRUE(fs_password_matches(&kept, "new"));
    EXPECT_EQ(check("\\T\\PLAIN.TXT", FS_DRDOS_NEEDS_READ), FS_OK);
    EXPECT_EQ(passwords_set_level(&v, "\\T\\PLAIN.TXT", FS_DRDOS_LEVEL_READ), FS_OK);
    EXPECT_EQ(check("\\T\\PLAIN.TXT", FS_DRDOS_NEEDS_READ), FS_BAD_PASSWORD);
    EXPECT_EQ(check("\\T\\PLAIN.TXT;new", FS_DRDOS_NEEDS_READ), FS_OK);

    // lib/fs reads what the kernel wrote, as PASSWORD and the kernel share the volume.
    fs_entry t, plain;

    ASSERT_EQ(fs_walk(volume, "\\T", &t), FS_OK);
    ASSERT_EQ(fs_walk(volume, "\\T\\PLAIN.TXT", &plain), FS_OK);
    ASSERT_EQ(fs_password_get(volume, &t, &plain, &kept), FS_OK);
    EXPECT_EQ(kept.rights, FS_DRDOS_LEVEL_READ);

    // Moved to \P as MOVED.TXT, it keeps its password.
    fs_entry p, moved;

    ASSERT_EQ(fs_walk(volume, "\\P", &p), FS_OK);
    ASSERT_EQ(volume->driver->rename(volume, &plain, &p, "MOVED.TXT", &moved), FS_OK);
    ASSERT_EQ(passwords_move(&v, "\\T", "PLAIN.TXT", "\\P", "MOVED.TXT"), FS_OK);
    EXPECT_EQ(check("\\P;dpw\\MOVED.TXT", FS_DRDOS_NEEDS_READ), FS_BAD_PASSWORD);
    EXPECT_EQ(check("\\P;dpw\\MOVED.TXT;new", FS_DRDOS_NEEDS_READ), FS_OK);

    // Removed, its password goes; the root has none to give.
    ASSERT_EQ(passwords_set(&v, "\\P\\MOVED.TXT", 0, "", salt), FS_OK);
    ASSERT_EQ(passwords_get(&v, "\\P\\MOVED.TXT", &kept), FS_OK);
    EXPECT_EQ(kept.rights, 0);
    EXPECT_EQ(passwords_set(&v, "\\", FS_DRDOS_LEVEL_READ, "x", salt), FS_NAME_INVALID);
    EXPECT_EQ(passwords_set_level(&v, "\\T\\D.TXT", FS_DRDOS_LEVEL_READ), FS_OK);
}
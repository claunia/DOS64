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
 * @file sqlitetest.c
 * @brief Runtime test of the SDK's SQLite and of its DOS64 layer: queries, FTS5, R-trees and math functions, the file
 * locks between two connections, between two programs (this one run again, as "SQLITETEST CHILD what") and between
 * threads, a journal left by a program that ended in a transaction, and WAL, which takes an exclusive connection.
 *
 * Prints "sqlitetest: ok" when everything matches, else what failed; the exit code is the number of failures.
 */

#include <stdio.h>
#include <string.h>
#include <threads.h>

#include <dos64.h>
#include <sqlite3.h>

#define DATABASE "SQLTEST.DB"
#define THREADS  4
#define ROWS     25

static int failures;

static void check(int ok, const char *what)
{
    if(ok) return;

    printf("sqlitetest: failed: %s\n", what);
    failures++;
}

static int run(sqlite3 *db, const char *sql)
{
    return sqlite3_exec(db, sql, NULL, NULL, NULL);
}

/** The first column of @p sql's first row, or "" for none. */
static const char *value(sqlite3 *db, const char *sql)
{
    static char   result[256];
    sqlite3_stmt *statement = NULL;

    result[0] = '\0';

    if(sqlite3_prepare_v2(db, sql, -1, &statement, NULL) == SQLITE_OK && sqlite3_step(statement) == SQLITE_ROW &&
       sqlite3_column_text(statement, 0))
        snprintf(result, sizeof(result), "%s", (const char *)sqlite3_column_text(statement, 0));

    sqlite3_finalize(statement);
    return result;
}

static sqlite3 *open_database(void)
{
    sqlite3 *db = NULL;

    check(sqlite3_open(DATABASE, &db) == SQLITE_OK, "the database opens");
    return db;
}

static void queries(void)
{
    sqlite3 *db = open_database();

    check(run(db, "CREATE TABLE t(id INTEGER PRIMARY KEY, name TEXT);"
                  "INSERT INTO t(name) VALUES('DOS64'),('A\xC3\xB1o')") == SQLITE_OK,
          "a table");
    check(!strcmp(value(db, "SELECT group_concat(name,',') FROM t"), "DOS64,A\xC3\xB1o"), "its rows");
    check(run(db, "CREATE VIRTUAL TABLE f USING fts5(body); INSERT INTO f VALUES('the quick brown fox')") == SQLITE_OK &&
              !strcmp(value(db, "SELECT count(*) FROM f WHERE f MATCH 'quick'"), "1"),
          "FTS5");
    check(run(db, "CREATE VIRTUAL TABLE r USING rtree(id, x0, x1); INSERT INTO r VALUES(1, 0, 5)") == SQLITE_OK &&
              !strcmp(value(db, "SELECT count(*) FROM r WHERE x0<=3 AND x1>=3"), "1"),
          "an R-tree");
    check(!strcmp(value(db, "SELECT CAST(round(sqrt(16)+asinh(0)+acosh(1)+atanh(0)) AS INTEGER)"), "4"),
          "math functions");
    check(!strncmp(value(db, "SELECT datetime('now')"), "20", 2), "the time");
    check(strlen(value(db, "SELECT hex(randomblob(16))")) == 32, "random bytes");
    check(run(db, "BEGIN; DELETE FROM t; ROLLBACK") == SQLITE_OK && !strcmp(value(db, "SELECT count(*) FROM t"), "2"),
          "a rollback");
    check(!strcmp(value(db, "PRAGMA integrity_check"), "ok"), "the database's integrity");
    sqlite3_close(db);
}

static void connections(void)
{
    sqlite3 *a = open_database(), *b = open_database();

    check(run(a, "BEGIN IMMEDIATE; INSERT INTO t(name) VALUES('first')") == SQLITE_OK, "a write transaction");
    check(run(b, "BEGIN IMMEDIATE") == SQLITE_BUSY, "a second writer waits");
    check(run(b, "BEGIN") == SQLITE_OK && !strcmp(value(b, "SELECT count(*) FROM t"), "2"),
          "a reader sees what is committed");
    check(run(a, "COMMIT") == SQLITE_BUSY, "a commit waits for the reader");
    check(run(b, "COMMIT") == SQLITE_OK && run(a, "COMMIT") == SQLITE_OK, "the commit after the reader");
    check(!strcmp(value(b, "SELECT count(*) FROM t"), "3"), "the reader sees the commit");
    sqlite3_close(a);
    sqlite3_close(b);
}

/** What the program run again does, while its parent holds what @p what says; 0 when it saw what it should. */
static int child(const char *what)
{
    sqlite3 *db = open_database();

    if(!strcmp(what, "EXCLUSIVE"))
        check(sqlite3_exec(db, "SELECT count(*) FROM t", NULL, NULL, NULL) == SQLITE_BUSY,
              "another program cannot read under an exclusive lock");
    else if(!strcmp(what, "RESERVED"))
    {
        check(!strcmp(value(db, "SELECT count(*) FROM t"), "3"), "another program reads under a reserved lock");
        check(run(db, "INSERT INTO t(name) VALUES('child')") == SQLITE_BUSY, "another program cannot write");
    }
    else
    {
        // Enough to leave the journal on the disk, with pages of the database written: then the program ends.
        check(run(db, "PRAGMA cache_size=1; BEGIN; UPDATE t SET name='lost';"
                      "CREATE TABLE big(x); INSERT INTO big VALUES(zeroblob(200000))") == SQLITE_OK,
              "a transaction left open");
        dos64_exit(failures);
    }

    sqlite3_close(db);
    return failures;
}

static void programs(const char *self)
{
    sqlite3 *db = open_database();

    check(run(db, "BEGIN EXCLUSIVE") == SQLITE_OK, "an exclusive transaction");
    check((dos64_exec(self, "CHILD EXCLUSIVE", NULL, 0) & 0xFFFF) == 0, "the program run under it");
    check(run(db, "COMMIT; BEGIN IMMEDIATE") == SQLITE_OK, "a reserved transaction");
    check((dos64_exec(self, "CHILD RESERVED", NULL, 0) & 0xFFFF) == 0, "the program run under it too");
    check(run(db, "COMMIT") == SQLITE_OK, "its commit");

    check((dos64_exec(self, "CHILD ABANDON", NULL, 0) & 0xFFFF) == 0, "a program that ends in a transaction");
    check(dos64_get_attributes(DATABASE "-journal") >= 0, "it leaves its journal");
    check(!strcmp(value(db, "SELECT count(*) FROM t WHERE name='lost'"), "0"), "the journal rolls it back");
    check(!strcmp(value(db, "SELECT count(*) FROM sqlite_schema WHERE name='big'"), "0"), "its table too");
    check(!strcmp(value(db, "PRAGMA integrity_check"), "ok"), "the database's integrity after it");
    sqlite3_close(db);
}

static int writer(void *argument)
{
    sqlite3 *db = NULL;
    int      errors;

    (void)argument;
    errors = sqlite3_open(DATABASE, &db) != SQLITE_OK;
    sqlite3_busy_timeout(db, 60000);

    for(int i = 0; i < ROWS; i++)
    {
        errors += run(db, "BEGIN IMMEDIATE; INSERT INTO many VALUES(1)") != SQLITE_OK;
        // The other threads find the lock taken, and wait while this one sleeps.
        thrd_yield();
        errors += run(db, "COMMIT") != SQLITE_OK;
    }

    sqlite3_close(db);
    return errors;
}

static void threads(void)
{
    sqlite3 *db = open_database();
    thrd_t   thread[THREADS];
    int      errors = 0, result;

    check(sqlite3_threadsafe() == 1 && run(db, "CREATE TABLE many(x)") == SQLITE_OK, "a table for the threads");

    for(int i = 0; i < THREADS; i++) check(thrd_create(&thread[i], writer, NULL) == thrd_success, "a thread");

    for(int i = 0; i < THREADS; i++)
    {
        thrd_join(thread[i], &result);
        errors += result;
    }

    check(!errors, "the threads' transactions");
    check(!strcmp(value(db, "SELECT count(*) FROM many"), "100"), "the threads' rows");
    sqlite3_close(db);
}

static void wal(void)
{
    sqlite3 *db = open_database();

    check(!strcmp(value(db, "PRAGMA journal_mode=WAL"), "delete"), "no WAL without an exclusive connection");
    check(!strcmp(value(db, "PRAGMA locking_mode=EXCLUSIVE"), "exclusive") &&
              !strcmp(value(db, "PRAGMA journal_mode=WAL"), "wal") &&
              run(db, "INSERT INTO t(name) VALUES('wal')") == SQLITE_OK,
          "WAL in an exclusive connection");
    check(!strcmp(value(db, "PRAGMA journal_mode=DELETE"), "delete"), "back to a rollback journal");
    sqlite3_close(db);
}

int main(int argc, char **argv)
{
    if(argc == 3 && !strcmp(argv[1], "CHILD")) return child(argv[2]);

    remove(DATABASE);
    queries();
    connections();
    programs(argv[0]);
    threads();
    wal();
    check(remove(DATABASE) == 0, "the database is deleted");

    if(!failures) printf("sqlitetest: ok\n");

    return failures;
}
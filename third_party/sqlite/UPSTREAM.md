# SQLite

The SQL database in a single file, with its shell. The SDK's optional package LIBSQLITE is built from it, with DOS64's
VFS in `sdk/libraries/libsqlite`, and so is SQLITE3.EXE, in the package SQLITE.

| Item         | Value
|--------------|-------
| Package      | SQLite 3.55.0, `sqlite-amalgamation-3550000.zip` (SHA3-256
|              | `d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214`), and `test/speedtest1.c` of
|              | `sqlite-src-3550000.zip` (SHA3-256 `1f452f4ec87773effe57e6cb21a437383b90837d4ad68873de3cecca3c193f0f`)
| Origin       | https://www.sqlite.org/2026/
| Upstream     | https://www.sqlite.org/, whose sources are in Fossil
| Authors      | D. Richard Hipp and others
| License      | Public domain (https://www.sqlite.org/copyright.html; the blessing in each file's head)
| Distribution | A static library in a package of its own, and the shell, an additional program
| Imported     | 2027-01-01

The amalgamation and the speed test, unmodified.
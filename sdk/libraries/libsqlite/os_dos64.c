// SPDX-License-Identifier: blessing
/*
 * This file is part of DOS64.
 * Copyright (c) 2026-2027 Natalia Portillo.
 *
 * Licensed as SQLite is, as a part of it: in place of a legal notice, SQLite's blessing.
 *
 *    May you do good and not evil.
 *    May you find forgiveness for yourself and forgive others.
 *    May you share freely, never taking more than you give.
 */
/**
 * @file os_dos64.c
 * @brief SQLite on DOS64: its VFS and its mutexes, as os_unix.c, os_win.c, mutex_unix.c and mutex_w32.c are on theirs.
 *
 * It is one translation unit with the amalgamation, which it includes.
 *
 * **Locks.** DOS's record locks (INT 21h AH=5Ch) are exclusive: there is none that readers share. SQLite's scheme is
 * therefore the one it had on Windows 95, which had none either. The bytes are those of every SQLite system, past the
 * first gigabyte, in a page that holds no data:
 *
 * - a reader locks one byte, taken at random, of the SHARED range, holding PENDING while it does;
 * - the writer that intends to write locks RESERVED;
 * - the writer locks PENDING, so that no new reader comes, and then the whole SHARED range, which no reader may hold.
 *
 * A database is opened denying nothing, so that another program's lock is an error here and never DOS's critical error.
 * On a server's share the server holds the locks, so that its other clients meet them.
 *
 * There is no shared memory between programs, so the write-ahead log works only with `PRAGMA locking_mode=EXCLUSIVE`,
 * and no memory-mapped input and output.
 */

#include <math.h>

// The double forms of three functions of <math.h> that DOS64's library does not have, which SQLite's SQL functions of
// those names call: from log1p(), which keeps them exact near their zeros.
static double dos64_asinh(double x)
{
    const double a = fabs(x);

    // Past 2^28 the 1 under the root is lost, and the square would overflow.
    const double r = a > 0x1p28 ? log(a) + 0.69314718055994530942 : log1p(a + a * a / (1.0 + sqrt(a * a + 1.0)));

    return copysign(r, x);
}

static double dos64_acosh(double x)
{
    if(x > 0x1p28) return log(x) + 0.69314718055994530942;

    // Below 1 the root has no value, and neither has the result.
    return log1p(x - 1.0 + sqrt((x - 1.0) * (x + 1.0)));
}

static double dos64_atanh(double x)
{
    const double a = fabs(x);

    return copysign(0.5 * log1p(2.0 * a / (1.0 - a)), x);
}

#define asinh dos64_asinh
#define acosh dos64_acosh
#define atanh dos64_atanh

#include "sqlite3.c"

#include <threads.h>

#include <dos64.h>

/** The longest name, with its NUL. */
#define DOS_MAX_PATH 520

/** How many bytes of the SHARED range a reader tries before it is busy, as others may have taken them. */
#define DOS_SHARED_TRIES 8

/** How many times, a millisecond apart, a file another program has open is tried to be deleted. */
#define DOS_DELETE_TRIES 25

typedef struct dos64_database_file
{
    sqlite3_file base;
    int64_t      handle;
    int          lock;        ///< SQLite's *_LOCK level held.
    unsigned     shared_byte; ///< The byte of the SHARED range held at SHARED_LOCK and up to PENDING_LOCK.
    int          delete_name; ///< The file is deleted when it is closed, by @c name.
    int64_t      last_error;  ///< The last DOS64 error, negated.
    char         name[DOS_MAX_PATH];
} dos64_database_file;

/** Whether a DOS64 call's result is the error @p code. */
static int dos_is(int64_t result, int code) { return result == -(int64_t)code; }

static int dos_lock_range(dos64_database_file *file, uint64_t start, uint64_t length)
{
    const int64_t result = dos64_lock(file->handle, start, length, DOS64_LOCK_RANGE);

    if(result < 0) file->last_error = result;

    return result >= 0;
}

static void dos_unlock_range(dos64_database_file *file, uint64_t start, uint64_t length)
{
    const int64_t result = dos64_lock(file->handle, start, length, DOS64_UNLOCK_RANGE);

    if(result < 0) file->last_error = result;
}

/** What a lock that was not given means. */
static int dos_lock_failure(const dos64_database_file *file)
{
    if(dos_is(file->last_error, DOS64_E_LOCK_VIOLATION) || dos_is(file->last_error, DOS64_E_SHARING_VIOLATION))
        return SQLITE_BUSY;

    // A device, or a file system that has no locks.
    if(dos_is(file->last_error, DOS64_E_SHARING_BUFFER_FULL)) return SQLITE_IOERR_NOMEM;

    return SQLITE_IOERR_LOCK;
}

/** Locks a byte of the SHARED range, whose place goes to @c shared_byte. */
static int dos_lock_shared_byte(dos64_database_file *file)
{
    unsigned random = 0;

    sqlite3_randomness(sizeof(random), &random);

    for(int i = 0; i < DOS_SHARED_TRIES; i++)
    {
        const unsigned byte = (random % SHARED_SIZE + (unsigned)i * 67) % SHARED_SIZE;

        if(dos_lock_range(file, (uint64_t)SHARED_FIRST + byte, 1))
        {
            file->shared_byte = byte;
            return 1;
        }
    }

    return 0;
}

static int dos_lock(sqlite3_file *id, int level)
{
    dos64_database_file *file = (dos64_database_file *)id;

    if(file->lock >= level) return SQLITE_OK;

    // SHARED: PENDING is held while the byte is taken, so that no reader slips in front of a waiting writer.
    if(file->lock == NO_LOCK)
    {
        if(!dos_lock_range(file, (uint64_t)PENDING_BYTE, 1)) return dos_lock_failure(file);

        const int taken = dos_lock_shared_byte(file);
        const int code  = taken ? SQLITE_OK : dos_lock_failure(file);

        dos_unlock_range(file, (uint64_t)PENDING_BYTE, 1);

        if(!taken) return code;

        file->lock = SHARED_LOCK;

        if(level == SHARED_LOCK) return SQLITE_OK;
    }

    if(level == RESERVED_LOCK)
    {
        if(!dos_lock_range(file, (uint64_t)RESERVED_BYTE, 1)) return dos_lock_failure(file);

        file->lock = RESERVED_LOCK;
        return SQLITE_OK;
    }

    // EXCLUSIVE, by way of PENDING, which stays when the readers are not yet gone.
    if(file->lock < PENDING_LOCK)
    {
        if(!dos_lock_range(file, (uint64_t)PENDING_BYTE, 1)) return dos_lock_failure(file);

        file->lock = PENDING_LOCK;

        if(level == PENDING_LOCK) return SQLITE_OK;
    }

    // Ranges may not overlap, the program's own neither: its byte goes before the whole range is asked for.
    dos_unlock_range(file, (uint64_t)SHARED_FIRST + file->shared_byte, 1);

    if(!dos_lock_range(file, (uint64_t)SHARED_FIRST, SHARED_SIZE))
    {
        const int code = dos_lock_failure(file);

        // No other writer can be there, as PENDING is held: a byte is free, its own old one at least.
        if(!dos_lock_range(file, (uint64_t)SHARED_FIRST + file->shared_byte, 1)) return SQLITE_IOERR_LOCK;

        return code;
    }

    file->lock = EXCLUSIVE_LOCK;
    return SQLITE_OK;
}

static int dos_unlock(sqlite3_file *id, int level)
{
    dos64_database_file *file = (dos64_database_file *)id;
    int                  code = SQLITE_OK;

    if(file->lock <= level) return SQLITE_OK;

    if(file->lock == EXCLUSIVE_LOCK)
    {
        dos_unlock_range(file, (uint64_t)SHARED_FIRST, SHARED_SIZE);

        // PENDING is still held, so no writer can take the range first.
        if(level == SHARED_LOCK && !dos_lock_shared_byte(file)) code = SQLITE_IOERR_UNLOCK;
    }

    if(file->lock >= RESERVED_LOCK)
    {
        // Held from RESERVED on, unless EXCLUSIVE was reached from SHARED, as a hot journal's recovery does.
        dos_unlock_range(file, (uint64_t)RESERVED_BYTE, 1);
    }

    if(level == NO_LOCK && file->lock < EXCLUSIVE_LOCK)
        dos_unlock_range(file, (uint64_t)SHARED_FIRST + file->shared_byte, 1);

    if(file->lock >= PENDING_LOCK) dos_unlock_range(file, (uint64_t)PENDING_BYTE, 1);

    file->lock = level;
    return code;
}

static int dos_check_reserved_lock(sqlite3_file *id, int *reserved)
{
    dos64_database_file *file = (dos64_database_file *)id;

    *reserved = file->lock >= RESERVED_LOCK;

    if(*reserved) return SQLITE_OK;

    if(dos_lock_range(file, (uint64_t)RESERVED_BYTE, 1))
        dos_unlock_range(file, (uint64_t)RESERVED_BYTE, 1);
    else
        *reserved = 1;

    return SQLITE_OK;
}

static int dos_delete_name(const char *name)
{
    int64_t result = 0;

    for(int i = 0; i < DOS_DELETE_TRIES; i++)
    {
        result = dos64_delete(name);

        if(result >= 0) return SQLITE_OK;

        if(dos_is(result, DOS64_E_FILE_NOT_FOUND) || dos_is(result, DOS64_E_PATH_NOT_FOUND))
            return SQLITE_IOERR_DELETE_NOENT;

        // Another program has it open, for a moment.
        if(!dos_is(result, DOS64_E_SHARING_VIOLATION)) break;

        dos64_sleep(1);
    }

    return SQLITE_IOERR_DELETE;
}

static int dos_close(sqlite3_file *id)
{
    dos64_database_file *file = (dos64_database_file *)id;

    dos_unlock(id, NO_LOCK);

    if(dos64_close(file->handle) < 0) return SQLITE_IOERR_CLOSE;

    if(file->delete_name) dos_delete_name(file->name);

    return SQLITE_OK;
}

static int dos_read(sqlite3_file *id, void *buffer, int amount, sqlite3_int64 offset)
{
    dos64_database_file *file = (dos64_database_file *)id;
    int                  done = 0;

    if(dos64_seek(file->handle, offset, DOS64_SEEK_SET) < 0) return SQLITE_IOERR_SEEK;

    while(done < amount)
    {
        const int64_t got = dos64_read(file->handle, (char *)buffer + done, (size_t)(amount - done));

        if(got < 0)
        {
            file->last_error = got;
            return SQLITE_IOERR_READ;
        }

        if(!got) break;

        done += (int)got;
    }

    if(done == amount) return SQLITE_OK;

    memset((char *)buffer + done, 0, (size_t)(amount - done));
    return SQLITE_IOERR_SHORT_READ;
}

static int dos_write(sqlite3_file *id, const void *buffer, int amount, sqlite3_int64 offset)
{
    dos64_database_file *file = (dos64_database_file *)id;
    int                  done = 0;

    if(dos64_seek(file->handle, offset, DOS64_SEEK_SET) < 0) return SQLITE_IOERR_SEEK;

    while(done < amount)
    {
        const int64_t wrote = dos64_write(file->handle, (const char *)buffer + done, (size_t)(amount - done));

        // As DOS does, a full disk writes less than asked.
        if(!wrote || dos_is(wrote, DOS64_E_DISK_FULL)) return SQLITE_FULL;

        if(wrote < 0)
        {
            file->last_error = wrote;
            return SQLITE_IOERR_WRITE;
        }

        done += (int)wrote;
    }

    return SQLITE_OK;
}

static int dos_truncate(sqlite3_file *id, sqlite3_int64 size)
{
    dos64_database_file *file = (dos64_database_file *)id;

    if(dos64_seek(file->handle, size, DOS64_SEEK_SET) < 0 || dos64_truncate(file->handle) < 0)
        return SQLITE_IOERR_TRUNCATE;

    return SQLITE_OK;
}

static int dos_sync(sqlite3_file *id, int flags)
{
    (void)flags;

    return dos64_flush(((dos64_database_file *)id)->handle) < 0 ? SQLITE_IOERR_FSYNC : SQLITE_OK;
}

static int dos_file_size(sqlite3_file *id, sqlite3_int64 *size)
{
    dos64_file_info info;

    if(dos64_handle_info(((dos64_database_file *)id)->handle, &info) < 0) return SQLITE_IOERR_FSTAT;

    *size = (sqlite3_int64)info.size;
    return SQLITE_OK;
}

static int dos_file_control(sqlite3_file *id, int operation, void *argument)
{
    dos64_database_file *file = (dos64_database_file *)id;

    switch(operation)
    {
        case SQLITE_FCNTL_LOCKSTATE:
            *(int *)argument = file->lock;
            return SQLITE_OK;
        case SQLITE_FCNTL_LAST_ERRNO:
            *(int *)argument = (int)-file->last_error;
            return SQLITE_OK;
        case SQLITE_FCNTL_VFSNAME:
            *(char **)argument = sqlite3_mprintf("%s", "dos64");
            return SQLITE_OK;
        default:
            return SQLITE_NOTFOUND;
    }
}

static int dos_sector_size(sqlite3_file *id)
{
    (void)id;

    return SQLITE_DEFAULT_SECTOR_SIZE;
}

static int dos_device_characteristics(sqlite3_file *id)
{
    (void)id;

    // DOS64 deletes no file that is open.
    return SQLITE_IOCAP_UNDELETABLE_WHEN_OPEN | SQLITE_IOCAP_POWERSAFE_OVERWRITE;
}

static const sqlite3_io_methods dos_io = {
    1,             // No shared memory and no mapping.
    dos_close,     dos_read,   dos_write,  dos_truncate,    dos_sync,
    dos_file_size, dos_lock,   dos_unlock, dos_check_reserved_lock,
    dos_file_control, dos_sector_size, dos_device_characteristics,
    0,             0,          0,          0,               0,             0};

static int dos_random(void *buffer, int size)
{
    const int64_t device = dos64_open("RANDOM$", DOS64_OPEN_READ, 0);
    int           done   = 0;

    if(device < 0) return 0;

    while(done < size)
    {
        const int64_t got = dos64_read(device, (char *)buffer + done, (size_t)(size - done));

        if(got <= 0) break;

        done += (int)got;
    }

    dos64_close(device);
    return done;
}

/** A name for a temporary file, in sqlite3_temp_directory, %TEMP%, %TMP% or else the current directory. */
static int dos_temporary_name(char *name, int size)
{
    const char *directory = sqlite3_temp_directory;
    sqlite3_uint64 number = 0;

    if(!directory) directory = getenv("TEMP");
    if(!directory || !*directory) directory = getenv("TMP");
    if(!directory || !*directory) directory = ".";

    sqlite3_randomness(sizeof(number), &number);

    const size_t length    = strlen(directory);
    const char  *separator = directory[length - 1] == '\\' || directory[length - 1] == '/' ? "" : "\\";

    sqlite3_snprintf(size, name, "%s%setilqs_%016llx", directory, separator, number);
    return SQLITE_OK;
}

static int dos_open(sqlite3_vfs *vfs, sqlite3_filename name, sqlite3_file *id, int flags, int *out_flags)
{
    (void)vfs;

    dos64_database_file *file = (dos64_database_file *)id;
    char                 temporary[DOS_MAX_PATH];
    const char          *path = name;

    memset(file, 0, sizeof(*file));

    if(!path)
    {
        dos_temporary_name(temporary, sizeof(temporary));
        path = temporary;
    }

    unsigned open = DOS64_OPEN_SHARE_DENY_NONE | DOS64_OPEN_NO_INHERIT;

    open |= flags & SQLITE_OPEN_READWRITE ? DOS64_OPEN_READ_WRITE : DOS64_OPEN_READ;

    if(flags & SQLITE_OPEN_CREATE) open |= DOS64_OPEN_CREATE;
    if(flags & SQLITE_OPEN_EXCLUSIVE) open |= DOS64_OPEN_EXCLUSIVE;

    int64_t handle = dos64_open(path, open, 0);

    // A file that may only be read is opened to read.
    if(dos_is(handle, DOS64_E_ACCESS_DENIED) && (flags & SQLITE_OPEN_READWRITE) && !(flags & SQLITE_OPEN_EXCLUSIVE))
    {
        const int64_t attributes = dos64_get_attributes(path);

        if(attributes >= 0 && !(attributes & DOS64_ATTR_DIRECTORY))
        {
            handle = dos64_open(path, DOS64_OPEN_SHARE_DENY_NONE | DOS64_OPEN_NO_INHERIT | DOS64_OPEN_READ, 0);
            flags  = (flags & ~(SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE)) | SQLITE_OPEN_READONLY;
        }
    }

    if(handle < 0)
    {
        file->last_error = handle;
        return SQLITE_CANTOPEN;
    }

    file->handle = handle;

    if(flags & SQLITE_OPEN_DELETEONCLOSE)
    {
        file->delete_name = 1;
        sqlite3_snprintf(sizeof(file->name), file->name, "%s", path);
    }

    if(out_flags) *out_flags = flags;

    file->base.pMethods = &dos_io;
    return SQLITE_OK;
}

static int dos_delete(sqlite3_vfs *vfs, const char *name, int sync_directory)
{
    (void)vfs;
    (void)sync_directory;

    // DOS64 deletes every file that wildcards match.
    if(strpbrk(name, "*?")) return SQLITE_IOERR_DELETE;

    return dos_delete_name(name);
}

static int dos_access(sqlite3_vfs *vfs, const char *name, int flags, int *result)
{
    (void)vfs;

    dos64_file_info info;
    const int       there = dos64_get_info(name, &info) >= 0;

    if(flags == SQLITE_ACCESS_EXISTS)
        // An empty journal is none, as on Unix.
        *result = there && ((info.attributes & DOS64_ATTR_DIRECTORY) || info.size > 0);
    else if(flags == SQLITE_ACCESS_READWRITE)
        *result = there && !(info.attributes & DOS64_ATTR_READ_ONLY);
    else
        *result = there;

    return SQLITE_OK;
}

static int dos_full_pathname(sqlite3_vfs *vfs, const char *name, int size, char *full)
{
    (void)vfs;

    // "file:///C:/NAME" comes as "/C:/NAME".
    if((name[0] == '/' || name[0] == '\\') && sqlite3Isalpha(name[1]) && name[2] == ':') name++;

    return dos64_truename(name, full, (size_t)size) < 0 ? SQLITE_CANTOPEN : SQLITE_OK;
}

static int dos_randomness(sqlite3_vfs *vfs, int size, char *buffer)
{
    (void)vfs;

    return dos_random(buffer, size);
}

static int dos_sleep(sqlite3_vfs *vfs, int microseconds)
{
    (void)vfs;

    const int milliseconds = (microseconds + 999) / 1000;

    // C11's sleep lets the program's other threads run, which may be the ones that hold the lock waited for.
    const struct timespec time = {.tv_sec = milliseconds / 1000, .tv_nsec = (long)(milliseconds % 1000) * 1000000};

    thrd_sleep(&time, NULL);
    return milliseconds * 1000;
}

static int dos_current_time_int64(sqlite3_vfs *vfs, sqlite3_int64 *now)
{
    (void)vfs;

    // The Julian day of 1970-01-01 00:00, in milliseconds.
    *now = 210866760000000LL + dos64_get_utc() / 1000;
    return SQLITE_OK;
}

static int dos_current_time(sqlite3_vfs *vfs, double *now)
{
    sqlite3_int64 milliseconds = 0;

    dos_current_time_int64(vfs, &milliseconds);
    *now = (double)milliseconds / 86400000.0;
    return SQLITE_OK;
}

static int dos_get_last_error(sqlite3_vfs *vfs, int size, char *message)
{
    (void)vfs;
    (void)size;
    (void)message;

    return 0;
}

int sqlite3_os_init(void)
{
    static sqlite3_vfs dos_vfs = {2, sizeof(dos64_database_file), DOS_MAX_PATH, 0, "dos64", 0, dos_open, dos_delete,
                                  dos_access, dos_full_pathname,
                                  // No DLL can be loaded while a program runs.
                                  0, 0, 0, 0, dos_randomness, dos_sleep, dos_current_time, dos_get_last_error,
                                  dos_current_time_int64, 0, 0, 0};

    return sqlite3_vfs_register(&dos_vfs, 1);
}

int sqlite3_os_end(void) { return SQLITE_OK; }

// The mutexes, C11's. A program's threads are DOS64's cooperative fibers (D084), which still need them around calls
// that let another run, as a busy handler's sleep.
//
// SQLite has no switch for the mutexes of a system it does not know: they are given to it before main() runs, by which
// time nothing of it is initialized.

struct sqlite3_mutex
{
    mtx_t mutex;
};

static sqlite3_mutex dos_static_mutexes[SQLITE_MUTEX_STATIC_VFS3 - 1];
static once_flag     dos_mutexes_once = ONCE_FLAG_INIT;

static void dos_mutexes_make(void)
{
    for(size_t i = 0; i < sizeof(dos_static_mutexes) / sizeof(dos_static_mutexes[0]); i++)
        mtx_init(&dos_static_mutexes[i].mutex, mtx_plain);
}

static int dos_mutex_init(void)
{
    call_once(&dos_mutexes_once, dos_mutexes_make);
    return SQLITE_OK;
}

static int dos_mutex_end(void) { return SQLITE_OK; }

static sqlite3_mutex *dos_mutex_alloc(int type)
{
    if(type >= 2) return &dos_static_mutexes[type - 2];

    // Not sqlite3_malloc(), which initializes SQLite: this runs while it does.
    sqlite3_mutex *mutex = sqlite3Malloc(sizeof(*mutex));

    if(mutex && mtx_init(&mutex->mutex, type == SQLITE_MUTEX_RECURSIVE ? mtx_plain | mtx_recursive : mtx_plain) !=
                    thrd_success)
    {
        sqlite3_free(mutex);
        return NULL;
    }

    return mutex;
}

static void dos_mutex_free(sqlite3_mutex *mutex)
{
    mtx_destroy(&mutex->mutex);
    sqlite3_free(mutex);
}

static void dos_mutex_enter(sqlite3_mutex *mutex) { mtx_lock(&mutex->mutex); }

static int dos_mutex_try(sqlite3_mutex *mutex)
{ return mtx_trylock(&mutex->mutex) == thrd_success ? SQLITE_OK : SQLITE_BUSY; }

static void dos_mutex_leave(sqlite3_mutex *mutex) { mtx_unlock(&mutex->mutex); }

__attribute__((constructor)) static void dos_mutexes_give(void)
{
    static sqlite3_mutex_methods methods = {dos_mutex_init,  dos_mutex_end,   dos_mutex_alloc, dos_mutex_free,
                                            dos_mutex_enter, dos_mutex_try,   dos_mutex_leave, 0,
                                            0};

    sqlite3_config(SQLITE_CONFIG_MUTEX, &methods);
}
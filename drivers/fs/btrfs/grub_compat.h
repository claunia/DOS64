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
 * @file grub_compat.h
 * @brief What GRUB's btrfs driver and RAID 6 recovery need of GRUB, given by DOS64's btrfs reader.
 *
 * DOS64's patch to GRUB's btrfs.c and raid6_recover.c makes them include this header in place of GRUB's own: its
 * types, byte order, errors, memory, strings, disks and devices, file system registration, CRC32C, zlib and RAID 6
 * declarations, only as far as those two files use them. compat.c and reader.c define the functions: memory comes
 * from btrfs_allocate(), disks are the reader's devices, zlib is DOS64's own. Freestanding: no C library is needed
 * but for the compiler's own headers.
 */

#ifndef DOS64_BTRFS_GRUB_COMPAT_H
#define DOS64_BTRFS_GRUB_COMPAT_H

#include <stddef.h>
#include <stdint.h>

/* Types. */
typedef uint8_t   grub_uint8_t;
typedef uint16_t  grub_uint16_t;
typedef uint32_t  grub_uint32_t;
typedef uint64_t  grub_uint64_t;
typedef int64_t   grub_int64_t;
typedef size_t    grub_size_t;
typedef ptrdiff_t grub_ssize_t;
typedef uint64_t  grub_off_t;
typedef uint64_t  grub_disk_addr_t;

#define PRIxGRUB_UINT64_T "llx"
#define PRIuGRUB_UINT64_T "llu"
#define GRUB_PACKED       __attribute__((packed))
#define ARRAY_SIZE(array) (sizeof(array) / sizeof((array)[0]))
#define N_(text)          text

/* Byte order: btrfs is little endian, as DOS64's processors are. */
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "DOS64's btrfs reader assumes a little-endian processor"
#endif

#define grub_le_to_cpu16(x)              ((grub_uint16_t)(x))
#define grub_le_to_cpu32(x)              ((grub_uint32_t)(x))
#define grub_le_to_cpu64(x)              ((grub_uint64_t)(x))
#define grub_cpu_to_le64(x)              ((grub_uint64_t)(x))
#define grub_cpu_to_le64_compile_time(x) ((grub_uint64_t)(x))
#define grub_be_to_cpu16(x)              ((grub_uint16_t)__builtin_bswap16(x))

static inline grub_uint32_t grub_get_unaligned32(const void *pointer)
{
    grub_uint32_t value;
    __builtin_memcpy(&value, pointer, sizeof(value));
    return value;
}

/* Arithmetic. */
static inline grub_uint64_t grub_divmod64(grub_uint64_t n, grub_uint64_t d, grub_uint64_t *r)
{
    if(r) *r = n % d;
    return n / d;
}

#define grub_add(a, b, res) __builtin_add_overflow(a, b, res)
#define grub_sub(a, b, res) __builtin_sub_overflow(a, b, res)
#define grub_mul(a, b, res) __builtin_mul_overflow(a, b, res)

/* Errors: those GRUB's two files raise, with GRUB's names. The last one raised is kept in grub_errno. */
typedef enum
{
    GRUB_ERR_NONE = 0,
    GRUB_ERR_OUT_OF_MEMORY,
    GRUB_ERR_BAD_FILE_TYPE,
    GRUB_ERR_FILE_NOT_FOUND,
    GRUB_ERR_BAD_FS,
    GRUB_ERR_OUT_OF_RANGE,
    GRUB_ERR_READ_ERROR,
    GRUB_ERR_NOT_IMPLEMENTED_YET,
    GRUB_ERR_SYMLINK_LOOP,
    GRUB_ERR_BAD_COMPRESSED_DATA,
    GRUB_ERR_BUG
} grub_err_t;

extern grub_err_t grub_errno;

/** Raises @p error; the message is not kept. */
grub_err_t grub_error(grub_err_t error, const char *format, ...);
void       grub_print_error(void);

/** Debugging messages are dropped, but their arguments are still evaluated: btrfs.c counts copies in one. */
static inline void grub_dprintf(const char *condition, const char *format, ...)
{
    (void)condition;
    (void)format;
}

/* Memory, from btrfs_allocate(). */
void *grub_malloc(grub_size_t size);
void *grub_zalloc(grub_size_t size);
void *grub_calloc(grub_size_t count, grub_size_t size);
void *grub_realloc(void *pointer, grub_size_t size);
void  grub_free(void *pointer);

/* Strings. */
#define grub_memcmp(a, b, n)  __builtin_memcmp(a, b, n)
#define grub_memcpy(d, s, n)  __builtin_memcpy(d, s, n)
#define grub_memmove(d, s, n) __builtin_memmove(d, s, n)
#define grub_memset(d, c, n)  __builtin_memset(d, c, n)

grub_size_t grub_strlen(const char *string);
char       *grub_strchr(const char *string, int c);
char       *grub_strdup(const char *string);
char       *grub_strndup(const char *string, grub_size_t length);

/** Only GRUB's btrfs_uuid() calls it, which the reader does not: it fails with GRUB_ERR_NOT_IMPLEMENTED_YET. */
char *grub_xasprintf(const char *format, ...);

/* Checksums, compression and parity. */
grub_uint32_t grub_getcrc32c(grub_uint32_t crc, const void *buffer, int size);
grub_ssize_t  grub_zlib_decompress(char *input, grub_size_t input_size, grub_off_t offset, char *output,
                                   grub_size_t output_size);
void          grub_crypto_xor(void *out, const void *in1, const void *in2, grub_size_t size);

/* Disks and devices: the reader's devices, defined in reader.c. */
#define GRUB_DISK_SECTOR_SIZE 0x200
#define GRUB_DISK_SECTOR_BITS 9

struct grub_disk;
typedef struct grub_disk *grub_disk_t;

struct grub_device
{ grub_disk_t disk; };
typedef struct grub_device *grub_device_t;

typedef int (*grub_device_iterate_hook_t)(const char *name, void *data);

/** Reads @p size bytes at byte @p offset of 512-byte sector @p sector; GRUB_ERR_OUT_OF_RANGE past the device's end. */
grub_err_t grub_disk_read(grub_disk_t disk, grub_disk_addr_t sector, grub_off_t offset, grub_size_t size, void *buffer);
grub_device_t grub_device_open(const char *name);
void          grub_device_close(grub_device_t device);

/** Calls @p hook with the name of each device of the volume that btrfs.c is looking for a device of. */
int grub_device_iterate(grub_device_iterate_hook_t hook, void *data);

/* Files and file systems: only for GRUB's own entry points, which the reader does not use. */
typedef struct grub_dl *grub_dl_t;

struct grub_file
{
    grub_device_t device;
    void         *data;
    grub_off_t    offset;
    grub_off_t    size;
};
typedef struct grub_file *grub_file_t;

struct grub_dirhook_info
{
    unsigned     dir      : 1;
    unsigned     mtimeset : 1;
    grub_int64_t mtime;
};

typedef int (*grub_fs_dir_hook_t)(const char *filename, const struct grub_dirhook_info *info, void *data);

struct grub_fs
{
    const char *name;
    grub_err_t (*fs_dir)(grub_device_t device, const char *path, grub_fs_dir_hook_t hook, void *data);
    grub_err_t (*fs_open)(struct grub_file *file, const char *name);
    grub_ssize_t (*fs_read)(grub_file_t file, char *buffer, grub_size_t length);
    grub_err_t (*fs_close)(grub_file_t file);
    grub_err_t (*fs_uuid)(grub_device_t device, char **uuid);
    grub_err_t (*fs_label)(grub_device_t device, char **label);
    grub_dl_t mod;
};

#define grub_fs_register(fs)   ((void)(fs))
#define grub_fs_unregister(fs) ((void)(fs))

/* Modules: GRUB_MOD_INIT(name) becomes grub_mod_init_name(), which the reader calls when it mounts. */
#define GRUB_MOD_LICENSE(license) extern int grub_mod_license
#define GRUB_MOD_INIT(name)                   \
    void grub_mod_init_##name(grub_dl_t mod); \
    void grub_mod_init_##name(grub_dl_t mod __attribute__((unused)))
#define GRUB_MOD_FINI(name)          \
    void grub_mod_fini_##name(void); \
    void grub_mod_fini_##name(void)

void grub_mod_init_btrfs(grub_dl_t mod);
void grub_mod_init_raid6rec(grub_dl_t mod);

/* RAID 6 recovery: raid6_recover.c's, for btrfs.c. Its GRUB array entry point is kept but never called. */
enum
{
    GRUB_RAID_LAYOUT_MUL_FROM_POS = 4
};

struct grub_diskfilter_node
{ int unused; };

struct grub_diskfilter_segment
{
    unsigned                     node_count;
    int                          layout;
    struct grub_diskfilter_node *nodes;
};

typedef grub_err_t (*raid_recover_read_t)(void *data, int disk_nr, grub_uint64_t addr, void *dest, grub_size_t size);
typedef grub_err_t (*grub_raid6_recover_func_t)(struct grub_diskfilter_segment *array, int disknr, int p, char *buf,
                                                grub_disk_addr_t sector, grub_size_t size);

extern grub_raid6_recover_func_t grub_raid6_recover_func;

grub_err_t grub_raid6_recover_gen(void *data, grub_uint64_t nstripes, int disknr, int p, char *buf,
                                  grub_uint64_t sector, grub_size_t size, int layout, raid_recover_read_t read_func);
grub_err_t grub_diskfilter_read_node(const struct grub_diskfilter_node *node, grub_disk_addr_t sector, grub_size_t size,
                                     char *buf);

#endif  // DOS64_BTRFS_GRUB_COMPAT_H
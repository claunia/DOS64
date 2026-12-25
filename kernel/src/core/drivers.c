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
 * @file drivers.c
 * @brief Loadable drivers: the functions DOS64.SYS exports to them, and loading them.
 *
 * A driver is laid out in the driver area of the kernel's address space, relocated, bound to DOS64.SYS's exports, given
 * the protection each section asks for, and started at DriverEntry in ring 0. Its devices are wrapped in the kernel's
 * own structures, so that drivers see only <dos64/driver.h>, which can stay stable while the kernel changes.
 */

#include <base/format.h>
#include <base/string.h>
#include <dos64/driver.h>
#include <fs/path.h>
#include <pe/pe.h>

#include "block/block.h"
#include "console/con.h"
#include "console/keyboard.h"
#include "console/screen.h"
#include "core/drivers.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/syscall.h"
#include "dev/chardev.h"
#include "dev/timer.h"
#include "fs/drives.h"
#include "fs/ifs.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "proc/process.h"
#include "proc/syscalls.h"

#define DRIVER_AREA_BASE 0xFFFFFFFFA0000000ULL
#define DRIVER_AREA_SIZE (512ULL << 20)
#define DRIVER_MAX_BYTES (64ULL << 20)
#define PATH_BYTES       260
#define ARGUMENTS_BYTES  256

#define SECTION_HEADER_SIZE 40
#define SECTION_EXECUTE     0x20000000U
#define SECTION_WRITE       0x80000000U

extern const uint8_t __ImageBase[];

static uint64_t       area_next = DRIVER_AREA_BASE;
static loaded_driver *loaded, **loaded_end = &loaded;

/**
 * What the driver being started registered and has not taken back: devices, handlers, timers and the like, which
 * keep pointers into its image. Counted from the start of its DriverEntry(); a driver that fails with some left keeps
 * its image, as the kernel cannot take them back.
 */
static unsigned held;
static uint64_t starting_base, starting_end;  ///< The image of the driver being started, while it starts.
static unsigned loading;                      ///< Drivers being loaded: what dos64k_print() writes is shown (D362).

/** True when the function was called from the code of the driver being started, and not by another's, as its timer. */
#define MINE from_starting((uint64_t)__builtin_return_address(0))

static bool from_starting(uint64_t caller) { return caller >= starting_base && caller < starting_end; }

// ----- What DOS64.SYS exports -----

// The compiler calls memcpy, memmove, memset and memcmp by itself, and the C library's versions use the vector
// registers, which ring 0 code must leave alone: drivers get the kernel's, which lib/base defines.
__asm__(".section .drectve,\"yn\"\n"
        ".ascii \" -export:memcpy -export:memmove -export:memset -export:memcmp\"\n"
        ".text");

DOS64_KERNEL_API void dos64k_log(const char *format, ...)
{
    char    text[256];
    va_list arguments;

    va_start(arguments, format);
    base_vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);

    klog("driver", "%s", text);
}

DOS64_KERNEL_API int dos64k_format(char *buffer, size_t size, const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);

    int length = base_vsnprintf(buffer, size, format, arguments);

    va_end(arguments);
    return length;
}

DOS64_KERNEL_API int dos64k_vformat(char *buffer, size_t size, const char *format, va_list arguments)
{ return base_vsnprintf(buffer, size, format, arguments); }

DOS64_KERNEL_API void dos64k_print(const char *format, ...)
{
    char    text[256];
    va_list arguments;

    va_start(arguments, format);
    base_vsnprintf(text, sizeof(text), format, arguments);
    va_end(arguments);

    klog("driver", "%s", text);

    // The console has it only while a driver loads, or before the first program starts: afterwards, from a device
    // plugged in or a driver's timer, the screen is a program's, maybe in a graphics mode, and only the log has it.
    if(!loading && process_current()) return;

    // A line of its own, even when it comes in the middle of another.
    uint32_t column, row;

    screen_get_cursor(&column, &row);

    if(column) con_print("\r\n");

    con_print(text);
    con_print("\r\n");
}

DOS64_KERNEL_API void *dos64k_alloc(size_t bytes) { return kzalloc(bytes); }

DOS64_KERNEL_API void dos64k_free(void *block) { kfree(block); }

DOS64_KERNEL_API uint64_t dos64k_ticks(void) { return timer_ticks(); }

DOS64_KERNEL_API void dos64k_sleep(uint64_t milliseconds) { timer_sleep(milliseconds); }

DOS64_KERNEL_API void *dos64k_map_device(uint64_t physical, uint64_t bytes)
{ return vmm_map_device(physical, bytes, VMM_WRITE | VMM_UNCACHED); }

DOS64_KERNEL_API void *dos64k_read_file(const char *path, size_t max, size_t *size, int *error)
{
    char     full[FS_PATH_MAX];
    fs_entry entry;
    int      boot = drives_boot();

    *size = 0;

    // A relative path, without a drive or a leading backslash, is from the boot drive's \\DOS64.
    if(path[0] && path[1] != ':' && path[0] != '\\' && path[0] != '/')
    {
        if(boot < 0)
        {
            *error = -DOS64_E_PATH_NOT_FOUND;
            return NULL;
        }

        base_snprintf(full, sizeof(full), "%c:\\DOS64\\%s", 'A' + boot, path);
        path = full;
    }

    fs_status status = vfs_lookup(path, &entry);

    if(status != FS_OK || (entry.attributes & FS_ATTR_DIRECTORY))
    {
        *error = -DOS64_E_FILE_NOT_FOUND;
        return NULL;
    }

    if(entry.size > max)
    {
        *error = -DOS64_E_BAD_FORMAT;
        return NULL;
    }

    // One byte more, so that an empty file still has a block.
    uint8_t *data = kmalloc((size_t)entry.size + 1);

    if(!data)
    {
        *error = -DOS64_E_NO_MEMORY;
        return NULL;
    }

    if(vfs_read_file(path, data, (size_t)entry.size, size) != FS_OK || *size != entry.size)
    {
        kfree(data);
        *error = -DOS64_E_READ_FAULT;
        return NULL;
    }

    *error = 0;
    return data;
}

DOS64_KERNEL_API void dos64k_set_console_filter(dos64_console_filter filter) { con_set_filter(filter); }

DOS64_KERNEL_API void dos64k_screen_size(uint32_t *columns, uint32_t *rows)
{
    *columns = screen_columns();
    *rows    = screen_rows();
}

DOS64_KERNEL_API void dos64k_screen_cursor(uint32_t *column, uint32_t *row) { screen_get_cursor(column, row); }

DOS64_KERNEL_API void dos64k_screen_set_cursor(uint32_t column, uint32_t row) { screen_set_cursor(column, row); }

DOS64_KERNEL_API uint8_t dos64k_screen_attribute(void) { return screen_attribute(); }

DOS64_KERNEL_API void dos64k_screen_set_attribute(uint8_t attribute) { screen_set_attribute(attribute); }

DOS64_KERNEL_API void dos64k_screen_scroll(uint32_t left, uint32_t top, uint32_t right, uint32_t bottom, int lines,
                                           uint8_t attribute)
{ screen_scroll(left, top, right, bottom, lines, attribute); }

DOS64_KERNEL_API bool dos64k_keyboard_stuff(uint16_t word) { return keyboard_stuff(word); }

static int64_t char_read(const char_device *self, void *buffer, size_t length)
{
    const dos64_char_device *d = self->driver;

    return d->read ? d->read(d->context, buffer, length) : 0;
}

static int64_t char_write(const char_device *self, const void *buffer, size_t length)
{
    const dos64_char_device *d = self->driver;

    return d->write ? d->write(d->context, buffer, length) : (int64_t)length;
}

static bool char_ready(const char_device *self)
{
    const dos64_char_device *d = self->driver;

    return !d->input_ready || d->input_ready(d->context);
}

static int64_t char_open(const char_device *self)
{
    const dos64_char_device *d = self->driver;

    return d->open(d->context);
}

static void char_close(const char_device *self)
{
    const dos64_char_device *d = self->driver;

    d->close(d->context);
}

static int64_t char_ioctl(const char_device *self, unsigned function, void *buffer, size_t length)
{
    const dos64_char_device *d = self->driver;

    return d->ioctl(d->context, function, buffer, length);
}

/** Whether a device's structure of @p size bytes holds @p member, set. */
#define HAS(device, size, member) \
    ((size) >= offsetof(dos64_char_device, member) + sizeof((device)->member) && (device)->member)

DOS64_KERNEL_API int dos64k_add_char_device(const dos64_char_device *device)
{
    // A driver built before ABI 20 has a structure that ends after input_ready.
    return dos64k_add_char_device_size(device, offsetof(dos64_char_device, ioctl));
}

DOS64_KERNEL_API int dos64k_add_char_device_size(const dos64_char_device *device, size_t size)
{
    if(!device || size < offsetof(dos64_char_device, ioctl) || !device->name || !device->name[0] ||
       base_strlen(device->name) > 8)
        return -DOS64_E_INVALID_PARAMETER;

    // The name, in upper case as DOS's device names are, lives after the wrapper.
    char_device *wrapper = kzalloc(sizeof(*wrapper) + 9);

    if(!wrapper) return -DOS64_E_NO_MEMORY;

    char *name = (char *)(wrapper + 1);

    for(size_t i = 0; device->name[i]; i++) name[i] = (char)base_toupper((unsigned char)device->name[i]);

    wrapper->name        = name;
    wrapper->info        = DOS64_DEVICE_CHAR;
    wrapper->read        = char_read;
    wrapper->write       = char_write;
    wrapper->input_ready = char_ready;
    wrapper->driver      = device;

    // The functions of ABI 20 only where the driver's structure has them: an older one's ends before.
    if(HAS(device, size, ioctl))
    {
        wrapper->ioctl = char_ioctl;
        wrapper->info |= DOS64_DEVICE_IOCTL;
    }

    if(HAS(device, size, open)) wrapper->open = char_open;
    if(HAS(device, size, close)) wrapper->close = char_close;

    int64_t added = chardev_add(wrapper);

    if(added < 0)
    {
        kfree(wrapper);
        return (int)added;
    }

    held += MINE;
    klog("driver", "character device %s", name);

    return 0;
}

/**
 * A driver's result as the block layer's status: the DOS64_E_* codes it has a status for keep their meaning, so that
 * DOS's "Not ready" or "Write protect" error reaches the critical error handler and the program; any other is a
 * device error.
 */
static block_status from_driver(int result)
{
    if(result >= 0) return BLOCK_OK;

    switch(-result)
    {
        case DOS64_E_NOT_READY:
            return BLOCK_NO_MEDIA;
        case DOS64_E_WRITE_PROTECT:
            return BLOCK_WRITE_PROTECTED;
        case DOS64_E_SEEK:
            return BLOCK_OUT_OF_RANGE;
        case DOS64_E_TIMED_OUT:
            return BLOCK_TIMEOUT;
        case DOS64_E_NOT_SUPPORTED:
            return BLOCK_UNSUPPORTED;
        default:
            return BLOCK_ERROR;
    }
}

static block_status block_submit_driver(block_device *device, const block_request *request)
{
    const dos64_block_device *d = device->driver;

    switch(request->operation)
    {
        case BLOCK_READ:
            return from_driver(d->read(d->context, request->sector, request->count, request->buffer));
        case BLOCK_WRITE:
            if(d->read_only || !d->write) return BLOCK_WRITE_PROTECTED;

            return from_driver(d->write(d->context, request->sector, request->count, request->buffer));
        default:
            return BLOCK_OK;
    }
}

static const block_operations driver_block_operations = {block_submit_driver, NULL};

DOS64_KERNEL_API int dos64k_add_block_device(const dos64_block_device *device)
{
    // The block layer's names have BLOCK_NAME_MAX bytes: a longer one is refused, not cut to another disk's.
    if(!device || !device->read || !device->sector_size || !device->sectors || !device->name || !device->name[0] ||
       base_strlen(device->name) >= BLOCK_NAME_MAX)
        return -DOS64_E_INVALID_PARAMETER;

    if(block_find(device->name)) return -DOS64_E_FILE_EXISTS;

    block_device *wrapper = kzalloc(sizeof(*wrapper));

    if(!wrapper) return -DOS64_E_NO_MEMORY;

    base_strlcpy(wrapper->name, device->name, sizeof(wrapper->name));
    wrapper->kind          = device->removable ? BLOCK_FLOPPY : BLOCK_RAM;
    wrapper->sector_size   = device->sector_size;
    wrapper->sectors       = device->sectors;
    wrapper->removable     = device->removable;
    wrapper->read_only     = device->read_only;
    wrapper->media_present = true;
    wrapper->operations    = &driver_block_operations;
    wrapper->driver        = (void *)device;

    if(!block_register(wrapper))
    {
        kfree(wrapper);
        return -DOS64_E_TOO_MANY_OPEN;
    }

    // Nothing has used the device yet: without a letter, it goes as it came.
    int letter = drives_add(device->removable ? DRIVE_FLOPPY : DRIVE_RAM, wrapper, drive_last());

    if(letter < 0)
    {
        klog("driver", "no drive letter left for %s", device->name);
        block_unregister(wrapper);
        kfree(wrapper);
        return -DOS64_E_INVALID_DRIVE;
    }

    held += MINE;
    klog("driver", "block device %s is %c:", device->name, 'A' + letter);

    return letter;
}

// ----- What a driver registers -----

// A driver's imports of the functions that register something, or take it back, are bound to these, which count what
// the driver holds, so that a driver whose DriverEntry() fails is unmapped only when nothing of it is left.

static void taken(bool mine)
{
    if(mine && held) held--;
}

static int counted(bool mine, int result)
{
    held += mine && result >= 0;
    return result;
}

static int64_t counted64(bool mine, int64_t result)
{
    held += mine && result >= 0;
    return result;
}

static int count_pci_interrupt(uint32_t index, dos64_callback handler, void *context)
{ return counted(MINE, dos64k_pci_interrupt(index, handler, context)); }

static void count_pci_interrupt_free(uint32_t index)
{
    taken(MINE);
    dos64k_pci_interrupt_free(index);
}

static int count_isa_interrupt(uint32_t irq, dos64_callback handler, void *context)
{ return counted(MINE, dos64k_isa_interrupt(irq, handler, context)); }

static void count_isa_interrupt_free(uint32_t irq)
{
    taken(MINE);
    dos64k_isa_interrupt_free(irq);
}

static int count_vector_interrupt(dos64_callback handler, void *context)
{ return counted(MINE, dos64k_vector_interrupt(handler, context)); }

static void count_vector_interrupt_free(int vector)
{
    taken(MINE);
    dos64k_vector_interrupt_free(vector);
}

static int count_gsi_interrupt(uint32_t gsi, bool level, bool active_low, dos64_callback handler, void *context)
{ return counted(MINE, dos64k_gsi_interrupt(gsi, level, active_low, handler, context)); }

static void count_gsi_interrupt_free(uint32_t gsi)
{
    taken(MINE);
    dos64k_gsi_interrupt_free(gsi);
}

/** Work deferred is not taken back: it may still wait to run. */
static bool count_defer(dos64_callback function, void *context)
{
    bool queued = dos64k_defer(function, context);

    held += MINE && queued;
    return queued;
}

static int count_timer_add(uint32_t milliseconds, dos64_callback function, void *context)
{ return counted(MINE, dos64k_timer_add(milliseconds, function, context)); }

static void count_timer_remove(int timer)
{
    taken(MINE);
    dos64k_timer_remove(timer);
}

static int count_net_register(dos64_net_device *device) { return counted(MINE, dos64k_net_register(device)); }

static void count_net_unregister(dos64_net_device *device)
{
    taken(MINE);
    dos64k_net_unregister(device);
}

static int count_wifi_register(dos64_wifi_device *device) { return counted(MINE, dos64k_wifi_register(device)); }

static void count_wifi_unregister(dos64_wifi_device *device)
{
    taken(MINE);
    dos64k_wifi_unregister(device);
}

static int count_usb_register(const dos64_usb_driver *driver) { return counted(MINE, dos64k_usb_register(driver)); }

static void count_usb_unregister(const dos64_usb_driver *driver)
{
    taken(MINE);
    dos64k_usb_unregister(driver);
}

/** A listened endpoint is taken back only when its device goes. */
static bool count_usb_listen(dos64_usb_device *device, uint8_t endpoint, uint16_t length, dos64_usb_callback callback,
                             void *context)
{
    bool listening = dos64k_usb_listen(device, endpoint, length, callback, context);

    held += MINE && listening;
    return listening;
}

static int count_audio_register(dos64_audio_device *device) { return counted(MINE, dos64k_audio_register(device)); }

static void count_audio_unregister(dos64_audio_device *device)
{
    taken(MINE);
    dos64k_audio_unregister(device);
}

static int count_bluetooth_register(dos64_bluetooth_client *client)
{ return counted(MINE, dos64k_bluetooth_register(client)); }

static void count_bluetooth_unregister(dos64_bluetooth_client *client)
{
    taken(MINE);
    dos64k_bluetooth_unregister(client);
}

static bool console_filtered;  ///< The driver being started installed a console filter.

static void count_set_console_filter(dos64_console_filter filter)
{
    if(MINE)
    {
        if(filter && !console_filtered) held++;
        if(!filter && console_filtered) taken(true);

        console_filtered = filter != NULL;
    }

    dos64k_set_console_filter(filter);
}

/** An export, and what a driver's import of it is bound to. */
typedef struct
{
    uint64_t export, counter;
} counted_export;

#define COUNTED(name) {(uint64_t)dos64k_##name, (uint64_t)count_##name}

static const counted_export counted_exports[] = {
    COUNTED(pci_interrupt),      COUNTED(pci_interrupt_free),   COUNTED(isa_interrupt),
    COUNTED(isa_interrupt_free), COUNTED(vector_interrupt),     COUNTED(vector_interrupt_free),
    COUNTED(gsi_interrupt),      COUNTED(gsi_interrupt_free),   COUNTED(defer),
    COUNTED(timer_add),          COUNTED(timer_remove),         COUNTED(net_register),
    COUNTED(net_unregister),     COUNTED(usb_register),         COUNTED(usb_unregister),
    COUNTED(usb_listen),         COUNTED(audio_register),       COUNTED(audio_unregister),
    COUNTED(set_console_filter), COUNTED(wifi_register),        COUNTED(wifi_unregister),
    COUNTED(bluetooth_register), COUNTED(bluetooth_unregister),
};

/** What an import of the kernel's function at @p address is bound to: its counter, or the function itself. */
static uint64_t bound_to(uint64_t address)
{
    for(size_t i = 0; i < sizeof(counted_exports) / sizeof(counted_exports[0]); i++)
        if(counted_exports[i].export == address) return counted_exports[i].counter;

    return address;
}

// ----- Loading -----

/** Fills a pe_image with what is needed to look up the kernel's own exports. */
static void kernel_image(pe_image *image)
{
    const uint8_t *pe          = __ImageBase + *(const uint32_t *)(__ImageBase + 0x3C);
    const uint8_t *opt         = pe + 24;
    uint32_t       directories = *(const uint32_t *)(opt + 108);

    base_memset(image, 0, sizeof(*image));
    image->image_size = *(const uint32_t *)(opt + 56);

    for(uint32_t i = 0; i < directories && i < PE_DIRECTORIES; i++)
    {
        image->directory_rva[i]  = *(const uint32_t *)(opt + 112 + i * 8);
        image->directory_size[i] = *(const uint32_t *)(opt + 112 + i * 8 + 4);
    }
}

/**
 * What a mini file system driver may import (D392): the FSH_* helpers, dos64k_alloc(), dos64k_free() and dos64k_log(),
 * and the memory functions the compiler calls.
 */
static bool mini_may_import(const char *name)
{
    static const char *const allowed[] = {"dos64k_alloc", "dos64k_free", "dos64k_log", "memcpy",
                                          "memmove",      "memset",      "memcmp"};

    if(!name) return false;

    if(!base_strncmp(name, "FSH_", 4)) return true;

    for(size_t i = 0; i < sizeof(allowed) / sizeof(allowed[0]); i++)
        if(!base_strcmp(name, allowed[i])) return true;

    return false;
}

/** Binds the driver's imports, which may only name DOS64.SYS, and only what a mini driver may when @p mini. */
static int64_t bind(const pe_image *image, uint8_t *memory, const char *path, bool mini)
{
    pe_image         kernel;
    pe_import_module module;
    pe_status        status;

    kernel_image(&kernel);

    for(uint32_t i = 0; (status = pe_import_module_at(image, memory, i, &module)) == PE_OK; i++)
    {
        if(base_strcasecmp(module.dll, "DOS64.SYS"))
        {
            klog("driver", "%s imports from %s, which drivers cannot", path, module.dll);
            return -DOS64_E_BAD_FORMAT;
        }

        pe_import import;

        for(uint32_t j = 0; (status = pe_import_at(image, memory, &module, j, &import)) == PE_OK; j++)
        {
            uint32_t    rva;
            const char *forwarder;

            if(mini && !mini_may_import(import.name))
            {
                klog("driver", "%s imports %s, which a mini driver cannot", path, import.name ? import.name : "?");
                return -DOS64_E_BAD_FORMAT;
            }

            if(pe_find_export(&kernel, __ImageBase, import.name, import.hint, import.ordinal, &rva, &forwarder) !=
                   PE_OK ||
               forwarder)
            {
                // Said on the console, as a driver says why it did not start, in lines that fit the screen.
                const char *name = base_strrchr(path, '\\');

                name = name ? name + 1 : path;

                if(import.name)
                    dos64k_print("%s: needs %s(), which this DOS64 does not have.", name, import.name);
                else
                    dos64k_print("%s: needs function %u of DOS64.SYS, which this DOS64 does not have.", name,
                                 import.ordinal);

                dos64k_print("It is for a newer DOS64 than this one, of driver ABI %u.", DOS64_DRIVER_ABI);

                return -DOS64_E_PROC_NOT_FOUND;
            }

            *(uint64_t *)(memory + import.slot_rva) = bound_to((uint64_t)(__ImageBase + rva));
        }

        if(status != PE_END) break;
    }

    return status == PE_END ? 0 : -DOS64_E_BAD_FORMAT;
}

/** Gives each section of a loaded driver its protection: code not writable, data not executable. */
static void protect(const pe_image *image, uint64_t base, uint64_t pages)
{
    vmm_protect(base, pages, 0);

    for(uint16_t i = 0; i < image->section_count; i++)
    {
        const uint8_t *s               = image->file + image->section_table + (size_t)i * SECTION_HEADER_SIZE;
        uint32_t       virtual_size    = *(const uint32_t *)(s + 8);
        uint32_t       rva             = *(const uint32_t *)(s + 12);
        uint32_t       characteristics = *(const uint32_t *)(s + 36);
        uint64_t       first = rva / PAGE_SIZE, last = (rva + (uint64_t)virtual_size + PAGE_SIZE - 1) / PAGE_SIZE;
        unsigned       flags = characteristics & SECTION_WRITE     ? VMM_WRITE
                               : characteristics & SECTION_EXECUTE ? VMM_EXECUTE
                                                                   : 0;

        if(virtual_size && last > first && last <= pages) vmm_protect(base + first * PAGE_SIZE, last - first, flags);
    }
}

/** The file's name, without its directory, as the console's messages give it. */
static const char *file_name(const char *path)
{
    const char *name = base_strrchr(path, '\\');

    return name ? name + 1 : path;
}

/** The driver's information, copies it may keep: they stay until the next driver loads. */
static const dos64_driver_info *driver_info(const char *path, const char *arguments)
{
    static char              saved_path[PATH_BYTES];
    static char              saved_arguments[ARGUMENTS_BYTES];
    static dos64_driver_info info;

    base_snprintf(saved_path, sizeof(saved_path), "%s", path);
    base_snprintf(saved_arguments, sizeof(saved_arguments), "%s", arguments ? arguments : "");
    info = (dos64_driver_info){sizeof(info), DOS64_DRIVER_ABI, saved_path, saved_arguments};
    return &info;
}

static bool instance_added;  ///< A further instance of an FSD was made since the flag was last cleared.
static bool fsd_added;       ///< An FSD was loaded since the flag was last cleared.

/** An FSD's image laid out, whose exports are looked up. */
typedef struct
{
    const pe_image *image;
    uint8_t        *memory;
} fsd_image;

static void *fsd_export(void *context, const char *name)
{
    const fsd_image *f = context;
    uint32_t         rva;
    const char      *forwarder;

    if(pe_find_export(f->image, f->memory, name, 0, 0, &rva, &forwarder) != PE_OK || forwarder ||
       rva >= f->image->image_size)
        return NULL;

    return f->memory + rva;
}

/// What the boot volume's mini driver left for its full driver, which the hand-over loads (D392); NULL otherwise.
static void *boot_mini_data;

/// The FSD the hand-over loaded, which the kernel then marks as the boot volume's.
static ifs_fsd *boot_fsd_loaded;

/**
 * Calls FS_INIT for instance @p instance, with the line's parameters, in a copy the FSD may change; the first instance
 * of the boot volume's full driver is given what its mini driver left.
 */
static int fsd_init(const ifs_fsd *fsd, const char *path, const char *arguments, unsigned short instance)
{
    char parms[IFS_PARMS];

    base_snprintf(parms, sizeof(parms), "%s", arguments ? arguments : "");
    return fsd->init(parms, driver_info(path, arguments), instance == 0 ? boot_mini_data : NULL, instance);
}

/**
 * What the program that loaded a driver is told when FS_INIT returned @p error: DOS64_E_INVALID_PARAMETER when the
 * driver refused its command line, which says "Unknown or incorrect parameter in command line"; DOS64_E_DLL_INIT_FAILED
 * for any other code.
 */
static int64_t init_failed(int error)
{ return error == ERROR_INVALID_PARAMETER ? -DOS64_E_INVALID_PARAMETER : -DOS64_E_DLL_INIT_FAILED; }

/**
 * A further IFS= line, or DEVLOAD, naming the file of an FSD loaded: another instance, made by FS_INIT with its
 * parameters, the image not loaded again; a line the same as an earlier one makes none.
 */
static int64_t fsd_instance(ifs_fsd *fsd, const char *path, const char *arguments)
{
    if(ifs_has_instance(fsd, arguments))
    {
        klog("driver", "%s %s: an instance of %s made already", path, arguments ? arguments : "", fsd->name);

        // The boot volume's FSD, loaded before CONFIG.SYS was read, takes its IFS= line's place in the poll.
        if(fsd->boot_line_pending)
        {
            fsd->boot_line_pending = false;
            ifs_poll_requeue(fsd, arguments);
        }

        return 0;
    }

    if(!ifs_poll_room())
    {
        dos64k_print("%s: no room for another file system driver.", file_name(path));
        return -DOS64_E_NO_MEMORY;
    }

    unsigned short instance = fsd->instances;
    int            error    = fsd_init(fsd, path, arguments, instance);

    if(error)
    {
        klog("driver", "%s: FS_INIT of instance %u failed (%d)", path, instance, error);
        return init_failed(error);
    }

    ifs_add_instance(fsd, arguments);
    instance_added = true;
    klog("driver", "%s: instance %u of %s", path, instance, fsd->name);
    return 0;
}

/**
 * Starts the FSD whose image is laid out at @p base: its exports checked, its first instance made by FS_INIT, and the
 * FSD put in FS_MOUNT's poll. 0, or why not; @p started tells whether FS_INIT ran.
 */
static int64_t fsd_start(const pe_image *image, uint64_t base, uint64_t pages, const char *path, const char *arguments,
                         bool *started)
{
    fsd_image   context = {image, (uint8_t *)base};
    ifs_fsd    *fsd     = kzalloc(sizeof(*fsd));
    const char *why     = NULL;

    if(!fsd) return -DOS64_E_NO_MEMORY;

    int error = ifs_fsd_from_exports(fsd, fsd_export, &context, &why);

    if(error)
    {
        if(error == DOS64_E_PROC_NOT_FOUND)
            dos64k_print("%s: lacks %s, which every file system driver exports.", file_name(path), why);
        else
            dos64k_print("%s: %s.", file_name(path), why);

        // Not one this DOS64 lacks a function for: the file is no file system driver of this interface.
        kfree(fsd);
        return -DOS64_E_BAD_FORMAT;
    }

    if(ifs_find_fsd(fsd->name))
    {
        dos64k_print("%s: a file system driver named %s is loaded already.", file_name(path), fsd->name);
        kfree(fsd);
        return -DOS64_E_FILE_EXISTS;
    }

    if(!ifs_poll_room())
    {
        dos64k_print("%s: no room for another file system driver.", file_name(path));
        kfree(fsd);
        return -DOS64_E_NO_MEMORY;
    }

    base_strlcpy(fsd->path, path, sizeof(fsd->path));

    klog("driver", "%s at %p: file system driver %s", path, (void *)base, fsd->name);
    held             = 0;
    console_filtered = false;
    *started         = true;
    starting_base    = base;
    starting_end     = base + pages * PAGE_SIZE;
    error            = fsd_init(fsd, path, arguments, 0);
    starting_base = starting_end = 0;

    if(error)
    {
        klog("driver", "%s: FS_INIT failed (%d)", path, error);
        kfree(fsd);
        return init_failed(error);
    }

    ifs_register(fsd, arguments);
    fsd_added       = true;
    boot_fsd_loaded = fsd;
    return 0;
}

static int64_t load_image(const char *path, const char *arguments, driver_kind kind, uint8_t *file, size_t done);

static int64_t load(const char *path, const char *arguments, driver_kind kind)
{
    // A file an FSD was loaded from: another IFS= line of it.
    ifs_fsd *loaded_fsd = ifs_loaded_from(path);

    if(loaded_fsd)
    {
        if(kind == DRIVER_DEVICE)
        {
            dos64k_print("%s: a file system driver, which IFS= loads, not DEVICE=.", file_name(path));
            return -DOS64_E_BAD_FORMAT;
        }

        return fsd_instance(loaded_fsd, path, arguments);
    }

    fs_entry  entry;
    fs_status found = vfs_lookup(path, &entry);

    if(found != FS_OK) return syscall_fs_error(found);
    if(entry.size < 64 || entry.size > DRIVER_MAX_BYTES) return -DOS64_E_BAD_FORMAT;

    uint8_t *file = kmalloc((size_t)entry.size);
    size_t   done = 0;

    if(!file) return -DOS64_E_NO_MEMORY;

    if(vfs_read_file(path, file, (size_t)entry.size, &done) != FS_OK || done != entry.size)
    {
        kfree(file);
        return -DOS64_E_READ_FAULT;
    }

    return load_image(path, arguments, kind, file, done);
}

/** Lays out, binds and starts the driver whose file, @p done bytes at @p file from kmalloc(), it frees. */
static int64_t load_image(const char *path, const char *arguments, driver_kind kind, uint8_t *file, size_t done)
{
    pe_image image;
    int64_t  result  = -DOS64_E_BAD_FORMAT;
    bool     started = false;

    // Drivers are linked for the native subsystem; programs and DLLs, which would run in ring 0 here, are not.
    if(pe_parse(&image, file, done) != PE_OK || image.subsystem != PE_SUBSYSTEM_NATIVE)
    {
        klog("driver", "%s is not a DOS64 driver", path);
        kfree(file);
        return result;
    }

    uint64_t pages    = (image.image_size + PAGE_SIZE - 1) / PAGE_SIZE;
    uint64_t physical = pmm_alloc(pages);
    uint64_t base     = area_next;

    if(!physical || base + pages * PAGE_SIZE > DRIVER_AREA_BASE + DRIVER_AREA_SIZE ||
       !vmm_map(base, physical, pages, VMM_WRITE))
    {
        if(physical) pmm_free(physical, pages);

        kfree(file);
        return -DOS64_E_NO_MEMORY;
    }

    uint8_t  *memory = (uint8_t *)base;
    pe_status laid   = pe_load(&image, memory, pages * PAGE_SIZE);
    bool      fsd    = false;

    if(laid == PE_OK)
    {
        uint32_t    rva;
        const char *forwarder;

        // An FSD exports FS_NAME, and needs no entry point, which the kernel never calls (D392).
        fsd = pe_find_export(&image, memory, "FS_NAME", 0, 0, &rva, &forwarder) == PE_OK;

        if(!fsd && !image.entry_rva)
        {
            klog("driver", "%s is not a DOS64 driver", path);
            laid = PE_BAD_LAYOUT;
        }
        else if(fsd && kind == DRIVER_DEVICE)
        {
            dos64k_print("%s: a file system driver, which IFS= loads, not DEVICE=.", file_name(path));
            laid = PE_BAD_LAYOUT;
        }
        else if(!fsd && kind == DRIVER_FSD)
        {
            dos64k_print("%s: not a file system driver, which IFS= loads.", file_name(path));
            laid = PE_BAD_LAYOUT;
        }
    }

    if(laid == PE_OK) laid = pe_relocate(&image, memory, base);

    result = laid == PE_OK ? bind(&image, memory, path, false) : -DOS64_E_BAD_FORMAT;

    if(result == 0)
    {
        protect(&image, base, pages);

        if(fsd)
            result = fsd_start(&image, base, pages, path, arguments, &started);
        else
        {
            const dos64_driver_info *info = driver_info(path, arguments);

            int (*entry_point)(const dos64_driver_info *) =
                (int (*)(const dos64_driver_info *))(base + image.entry_rva);

            klog("driver", "%s at %p", path, (void *)base);
            held             = 0;
            console_filtered = false;
            started          = true;
            starting_base    = base;
            starting_end     = base + pages * PAGE_SIZE;
            result           = entry_point(info);
            starting_base = starting_end = 0;
        }
    }

    kfree(file);

    if(result != 0)
    {
        klog("driver", "%s did not load (%d)", path, (int)result);

        // The kernel's own reasons tell what is wrong with the file; a driver that refused to start said why itself,
        // but for its command line, which the program that loaded it is told of.
        if(started && result != -DOS64_E_INVALID_PARAMETER) result = -DOS64_E_DLL_INIT_FAILED;

        if(result == -DOS64_E_INVALID_PARAMETER)
            klog("driver", "%s: unknown or incorrect parameter in command line \"%s\"", path,
                 arguments ? arguments : "");

        // What it left registered would call into its image: it stays, as a driver that loaded does.
        if(!started || !held)
        {
            vmm_unmap(base, pages);
            pmm_free(physical, pages);
            return result;
        }

        klog("driver", "%s left %u registration%s behind, and stays in memory", path, held, held == 1 ? "" : "s");
    }

    area_next = base + (pages + 1) * PAGE_SIZE;  // A guard page between drivers.

    // MEM lists it; a driver that loaded, or that could not be taken away, stays for good.
    loaded_driver *record = kzalloc(sizeof(*record));

    if(record)
    {
        base_snprintf(record->name, sizeof(record->name), "%s", file_name(path));
        base_snprintf(record->path, sizeof(record->path), "%s", path);
        base_snprintf(record->arguments, sizeof(record->arguments), "%s", arguments ? arguments : "");
        record->base  = base;
        record->pages = pages;
        *loaded_end   = record;
        loaded_end    = &record->next;
    }

    return result;
}

int64_t driver_load(const char *path, const char *arguments, driver_kind kind)
{
    loading++;

    int64_t result = load(path, arguments, kind);

    loading--;
    return result;
}

ifs_fsd *driver_load_boot_fsd(const char *path, const char *arguments, const void *file, size_t size, void *mini,
                              int64_t *why)
{
    uint8_t *copy = size >= 64 && size <= DRIVER_MAX_BYTES ? kmalloc(size) : NULL;

    *why = copy ? 0 : -DOS64_E_NO_MEMORY;

    if(!copy) return NULL;

    base_memcpy(copy, file, size);
    loading++;
    boot_mini_data  = mini;
    boot_fsd_loaded = NULL;

    int64_t  result = load_image(path, arguments, DRIVER_FSD, copy, size);
    ifs_fsd *fsd    = result == 0 ? boot_fsd_loaded : NULL;

    *why = result;

    boot_mini_data = NULL;
    loading--;
    return fsd;
}

bool driver_load_mini(const void *file, size_t size, driver_mini *mini)
{
    pe_image image;

    base_memset(mini, 0, sizeof(*mini));

    if(pe_parse(&image, file, size) != PE_OK || image.subsystem != PE_SUBSYSTEM_NATIVE)
    {
        klog("driver", "the mini file system driver is not a DOS64 driver");
        return false;
    }

    uint64_t pages    = (image.image_size + PAGE_SIZE - 1) / PAGE_SIZE;
    uint64_t physical = pmm_alloc(pages);
    uint64_t base     = area_next;

    if(!physical || base + pages * PAGE_SIZE > DRIVER_AREA_BASE + DRIVER_AREA_SIZE ||
       !vmm_map(base, physical, pages, VMM_WRITE))
    {
        if(physical) pmm_free(physical, pages);

        return false;
    }

    uint8_t  *memory  = (uint8_t *)base;
    fsd_image context = {&image, memory};
    pe_status laid    = pe_load(&image, memory, pages * PAGE_SIZE);

    if(laid == PE_OK) laid = pe_relocate(&image, memory, base);

    const char *why   = NULL;
    bool        bound = laid == PE_OK && bind(&image, memory, "the mini file system driver", true) == 0;

    if(bound)
    {
        protect(&image, base, pages);
        mini->init = (__typeof__(mini->init))fsd_export(&context, "MFS_INIT");
        mini->term = (__typeof__(mini->term))fsd_export(&context, "MFS_TERM");
    }

    if(!bound || !mini->init || !mini->term || ifs_mini_from_exports(&mini->fsd, fsd_export, &context, &why))
    {
        klog("driver", "the mini file system driver cannot be used: %s",
             why     ? why
             : bound ? "it lacks MFS_INIT or MFS_TERM"
                     : "it does not load");
        vmm_unmap(base, pages);
        pmm_free(physical, pages);
        return false;
    }

    mini->base     = base;
    mini->physical = physical;
    mini->pages    = pages;
    area_next      = base + (pages + 1) * PAGE_SIZE;  // A guard page between drivers.
    klog("driver", "mini file system driver %s at %p", mini->fsd.name, (void *)base);
    return true;
}

void driver_unload_mini(driver_mini *mini)
{
    if(!mini->pages) return;

    vmm_unmap(mini->base, mini->pages);
    pmm_free(mini->physical, mini->pages);
    mini->pages = 0;
}

const loaded_driver *driver_at(unsigned index)
{
    const loaded_driver *d = loaded;

    while(d && index--) d = d->next;

    return d;
}

/** The loaded driver whose image holds @p address, or NULL. */
static const loaded_driver *image_owning(uint64_t address)
{
    for(const loaded_driver *d = loaded; d; d = d->next)
        if(address >= d->base && address < d->base + d->pages * PAGE_SIZE) return d;

    return NULL;
}

const loaded_driver *driver_owning(const void *address)
{
    const loaded_driver *owner = image_owning((uint64_t)address);

    if(owner || !address) return owner;

    // A device a driver added may be in memory it allocated: its functions are in the driver's image.
    const char_device *c;

    for(unsigned i = 0; (c = chardev_at(i)) != NULL; i++)
        if(c->driver == address && c->read == char_read)
        {
            const dos64_char_device *d = address;

            if((owner = image_owning((uint64_t)d->read)) || (owner = image_owning((uint64_t)d->write)) ||
               (owner = image_owning((uint64_t)d->input_ready)))
                return owner;

            // A device of only IOCTLs: its later functions, which the wrapper says the structure has.
            if(c->ioctl && (owner = image_owning((uint64_t)d->ioctl))) return owner;
            if(c->open && (owner = image_owning((uint64_t)d->open))) return owner;

            return c->close ? image_owning((uint64_t)d->close) : NULL;
        }

    for(uint32_t i = 0; i < block_count(); i++)
    {
        const block_device *b = block_get(i);

        if(b->driver != address || b->operations != &driver_block_operations) continue;

        const dos64_block_device *d = address;

        return (owner = image_owning((uint64_t)d->read)) ? owner : image_owning((uint64_t)d->write);
    }

    return NULL;
}

static int64_t sys_load_driver(syscall_frame *frame)
{
    char   *path      = kmalloc(PATH_BYTES);
    char   *arguments = kmalloc(ARGUMENTS_BYTES);
    int64_t result    = path && arguments ? 0 : SYSCALL_ERROR(DOS64_E_NO_MEMORY);

    if(result == 0) result = user_string(path, (const char *)SYSCALL_ARG0(frame), PATH_BYTES);

    if(result >= 0)
    {
        if(SYSCALL_ARG1(frame))
            result = user_string(arguments, (const char *)SYSCALL_ARG1(frame), ARGUMENTS_BYTES);
        else
            arguments[0] = '\0';
    }

    if(result >= 0)
    {
        char canonical[PATH_BYTES];
        int  drive;

        fs_status resolved = vfs_resolve(path, &drive, canonical, sizeof(canonical));

        instance_added = false;
        fsd_added      = false;
        result         = resolved == FS_OK ? driver_load(canonical, arguments, DRIVER_ANY) : syscall_fs_error(resolved);

        // A new FSD, or a further instance, is offered at once the partitions of other systems, and a further instance
        // is polled with the volumes its earlier ones took.
        if(result == 0 && (instance_added || fsd_added)) vfs_mount_other_systems(NULL);

        if(result == 0 && instance_added) vfs_mount_instances();
    }

    kfree(path);
    kfree(arguments);

    return result;
}

void drivers_init(void)
{
    syscall_register(DOS64_SYS_LOAD_DRIVER, sys_load_driver);

    // The kernel's other devices and those drivers add are names in every directory, as DOS's own are.
    fs_path_set_device_check(chardev_is_known);
}
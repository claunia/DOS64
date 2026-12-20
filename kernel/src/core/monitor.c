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
 * @file monitor.c
 * @brief Built-in debug monitor on COM1.
 *
 * A line-based command interpreter on the serial port, for developers and runtime tests. COM1 is polled every 10 ms
 * from deferred work. Type help for the commands.
 */

#include <base/format.h>
#include <base/string.h>

#include "acpi/acpi.h"
#include "arch/fpu.h"
#include "arch/user.h"
#include "block/bcache.h"
#include "console/keyboard.h"
#include "console/screen.h"
#include "core/kernel.h"
#include "core/log.h"
#include "core/monitor.h"
#include "core/panic.h"
#include "core/power.h"
#include "core/work.h"
#include "dev/rtc.h"
#include "dev/serial.h"
#include "dev/timer.h"
#include "fs/drives.h"
#include "fs/vfs.h"
#include "mm/kheap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "proc/exec.h"

#define POLL_INTERVAL 10  ///< Milliseconds between polls of COM1.
#define LINE_MAX      120

static char     line[LINE_MAX];
static uint32_t length;
static bool     poll_queued;

static void command_help(void)
{
    klog("monitor", "commands: help, mem, regions, peek <address> [bytes], phys <address> [bytes], acpi, keys,");
    klog("monitor", "          screen, drives, read <drive> <sector> [bytes], time, uptime, fault, panic, reboot,");
    klog("monitor", "          poweroff, dir [path], type <path>, vol [drive], cd [path], ring3,");
    klog("monitor", "          exec <program> [arguments]");
}

/** Parses a hexadecimal number, with or without 0x, advancing @p p past it and any spaces after. */
static bool parse_hex(const char **p, uint64_t *value)
{
    const char *s = *p;

    while(*s == ' ') s++;

    if(s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;

    const char *start = s;

    *value = 0;

    for(;; s++)
    {
        int digit;

        if(*s >= '0' && *s <= '9')
            digit = *s - '0';
        else if(*s >= 'a' && *s <= 'f')
            digit = *s - 'a' + 10;
        else if(*s >= 'A' && *s <= 'F')
            digit = *s - 'A' + 10;
        else
            break;

        *value = *value << 4 | (uint64_t)digit;
    }

    while(*s == ' ') s++;

    *p = s;

    return s != start;
}

/** Dumps memory 16 bytes a line, skipping pages that are not mapped. */
static void dump(uint64_t address, uint64_t bytes)
{
    if(bytes > 4096) bytes = 4096;

    for(uint64_t line = address & ~15ULL; line < address + bytes; line += 16)
    {
        uint64_t physical;

        if(!vmm_translate(line, &physical))
        {
            klog("monitor", "%016llx  not mapped", (unsigned long long)line);
            line = (line | 0xFFF) - 15;  // On to the next page
            continue;
        }

        const volatile uint8_t *p = (const volatile uint8_t *)line;
        char                    hex[16 * 3 + 1], text[17];

        for(int i = 0; i < 16; i++)
        {
            uint8_t b = p[i];

            hex[i * 3]     = "0123456789abcdef"[b >> 4];
            hex[i * 3 + 1] = "0123456789abcdef"[b & 15];
            hex[i * 3 + 2] = ' ';
            text[i]        = b >= ' ' && b < 127 ? (char)b : '.';
        }

        hex[48]  = '\0';
        text[16] = '\0';
        klog("monitor", "%016llx  %s %s", (unsigned long long)line, hex, text);
    }
}

static void command_peek(const char *arguments, bool physical)
{
    uint64_t address, bytes = 64;

    if(!parse_hex(&arguments, &address))
    {
        klog("monitor", "usage: %s <address> [bytes], in hexadecimal", physical ? "phys" : "peek");
        return;
    }

    parse_hex(&arguments, &bytes);

    if(physical)
    {
        if(address + bytes > boot_info->direct_map_size)
        {
            klog("monitor", "outside the direct map, which ends at %llx",
                 (unsigned long long)boot_info->direct_map_size);
            return;
        }

        address = (uint64_t)phys_to_virt(address);
    }

    dump(address, bytes);
}

static void command_drives(void)
{
    static const char *const kinds[] = {"none", "floppy", "fixed", "CD-ROM", "RAM disk", "SUBST", "network"};

    for(int i = 0; i < DRIVE_COUNT; i++)
    {
        const drive *d = drives_get(i);

        if(!d) continue;

        if(!d->device)
        {
            klog("monitor", "%c: %-8s %s", 'A' + i, kinds[d->kind], d->path);
            continue;
        }

        klog("monitor", "%c: %-8s %-8s %10llu sectors of %4u bytes%s", 'A' + i, d->device->name, kinds[d->kind],
             (unsigned long long)d->device->sectors, d->device->sector_size, i == drives_boot() ? "  boot" : "");
    }
}

/** read <drive or device> <sector> [bytes]: dumps the start of a sector, read through the cache. */
static void command_read(const char *arguments)
{
    char name[BLOCK_NAME_MAX];
    int  n = 0;

    while(*arguments == ' ') arguments++;

    while(*arguments && *arguments != ' ' && n < BLOCK_NAME_MAX - 1) name[n++] = *arguments++;

    name[n] = '\0';

    uint64_t      sector, bytes = 64;
    block_device *device = drives_parse(name);

    if(!device || !parse_hex(&arguments, &sector))
    {
        klog("monitor", "usage: read <drive or device> <sector> [bytes], numbers in hexadecimal");
        return;
    }

    parse_hex(&arguments, &bytes);

    uint8_t *buffer = kmalloc(device->sector_size);

    if(!buffer) return;

    block_status status = bcache_read(device, sector, 1, buffer);

    if(status != BLOCK_OK)
        klog("monitor", "%s sector %llx: %s", device->name, (unsigned long long)sector, block_status_text(status));
    else
        dump((uint64_t)buffer, bytes < device->sector_size ? bytes : device->sector_size);

    kfree(buffer);
}

static bool show_entry(void *context, const fs_entry *e)
{
    (void)context;

    char size[24];

    if(e->attributes & FS_ATTR_DIRECTORY)
        base_strlcpy(size, "<DIR>", sizeof(size));
    else
        base_snprintf(size, sizeof(size), "%llu", (unsigned long long)e->size);

    klog("monitor", "%-12s %12s %04u-%02u-%02u %02u:%02u  %s", e->short_name, size, e->modified.year, e->modified.month,
         e->modified.day, e->modified.hour, e->modified.minute, e->name);

    return true;
}

static void command_dir(const char *path)
{
    while(*path == ' ') path++;

    fs_status status = vfs_list(*path ? path : ".", show_entry, NULL);

    if(status != FS_OK) klog("monitor", "dir: %s", fs_status_text(status));
}

static void command_type(const char *path)
{
    static char buffer[4096];
    size_t      done;

    while(*path == ' ') path++;

    fs_status status = vfs_read_file(path, buffer, sizeof(buffer) - 1, &done);

    if(status != FS_OK)
    {
        klog("monitor", "type: %s", fs_status_text(status));
        return;
    }

    buffer[done] = '\0';

    for(char *line = buffer; *line;)
    {
        char *end = line;

        while(*end && *end != '\n') end++;

        char saved = *end;

        *end = '\0';

        if(end > line && end[-1] == '\r') end[-1] = '\0';

        klog("monitor", "| %s", line);
        line = saved ? end + 1 : end;
    }
}

static void command_vol(const char *argument)
{
    while(*argument == ' ') argument++;

    int drive = *argument ? base_toupper((unsigned char)*argument) - 'A' : vfs_current_drive();

    fs_volume     *volume;
    fs_volume_info info;
    fs_status      status = vfs_volume(drive, &volume);

    if(status == FS_OK) status = volume->driver->info(volume, &info);

    if(status != FS_OK)
    {
        klog("monitor", "vol: %s", fs_status_text(status));
        return;
    }

    klog("monitor", "%c: %s, label \"%s\", serial %04X-%04X, %llu of %llu clusters of %u bytes free", 'A' + drive,
         info.type, info.label, info.serial >> 16, info.serial & 0xFFFF, (unsigned long long)info.free_clusters,
         (unsigned long long)info.clusters, info.cluster_size);
}

static void command_cd(const char *path)
{
    while(*path == ' ') path++;

    if(!*path)
    {
        klog("monitor", "%c:%s", 'A' + vfs_current_drive(), vfs_current_directory(vfs_current_drive()));
        return;
    }

    // "D:" alone changes the current drive, as in DOS.
    if(path[1] == ':' && !path[2])
    {
        if(!vfs_set_current_drive(base_toupper((unsigned char)path[0]) - 'A')) klog("monitor", "cd: invalid drive");
        return;
    }

    fs_status status = vfs_change_directory(path);

    if(status != FS_OK) klog("monitor", "cd: %s", fs_status_text(status));
}

static void command_regions(void)
{
    static const char *const   names[] = {"?",          "usable",   "reclaimable",  "runtime code", "runtime data",
                                          "ACPI",       "ACPI NVS", "MMIO",         "reserved",     "unusable",
                                          "persistent", "kernel",   "kernel stack", "boot info",    "page tables"};
    const dos64_memory_region *map     = (const dos64_memory_region *)boot_info->memory_map_virtual;

    for(uint32_t i = 0; i < boot_info->memory_map_count; i++)
        klog("monitor", "%016llx-%016llx %s", (unsigned long long)map[i].base,
             (unsigned long long)(map[i].base + map[i].pages * 4096 - 1),
             map[i].type < sizeof(names) / sizeof(names[0]) ? names[map[i].type] : "?");
}

static void command_acpi(void)
{
    klog("monitor", "local APIC %llx, %u I/O APICs, %u overrides, HPET %llx, %u ECAM ranges, boot flags %x",
         (unsigned long long)acpi_info.lapic_address, acpi_info.ioapic_count, acpi_info.override_count,
         (unsigned long long)acpi_info.hpet_address, acpi_info.ecam_count, acpi_info.boot_flags);

    for(uint32_t i = 0; i < acpi_info.override_count; i++)
        klog("monitor", "IRQ %u -> GSI %u, flags %x", acpi_info.overrides[i].irq, acpi_info.overrides[i].gsi,
             acpi_info.overrides[i].flags);
}

static void command_keys(void)
{
    uint16_t word;
    bool     waiting = keyboard_peek(&word);

    klog("monitor", "shift flags %x, %s", keyboard_shift_flags(), waiting ? "a key is waiting" : "no key waiting");

    if(waiting) klog("monitor", "next key word %04x", word);
}

/** Prints the text screen, one line per row with trailing spaces removed, between markers tests can find. */
static void command_screen(void)
{
    char text[SCREEN_COLUMNS + 1];

    klog("monitor", "screen %ux%u begin", screen_columns(), screen_rows());

    for(uint32_t row = 0; row < screen_rows(); row++)
    {
        uint32_t end = 0;

        for(uint32_t column = 0; column < screen_columns(); column++)
        {
            uint8_t c    = screen_get(column, row) & 0xFF;
            text[column] = c >= ' ' && c < 127 ? (char)c : c ? '.' : ' ';

            if(text[column] != ' ') end = column + 1;
        }

        text[end] = '\0';
        klog("screen", "%s", text);
    }

    klog("monitor", "screen end");
}

static void command_mem(void)
{
    klog("monitor", "%llu MiB of RAM, %llu MiB free, %zu bytes of kernel heap in use",
         (unsigned long long)(pmm_total_pages() / 256), (unsigned long long)(pmm_free_pages() / 256),
         kheap_bytes_in_use());
}

static void command_time(void)
{
    rtc_time t;

    if(rtc_get(&t))
        klog("monitor", "%04u-%02u-%02u %02u:%02u:%02u", t.year, t.month, t.day, t.hour, t.minute, t.second);
    else
        klog("monitor", "the clock cannot be read");
}

static void command_uptime(void)
{
    uint64_t ms = timer_ticks();

    klog("monitor", "up %llu.%03llu s, %llu DOS ticks", (unsigned long long)(ms / 1000),
         (unsigned long long)(ms % 1000), (unsigned long long)timer_dos_ticks());
}

/**
 * Runs small programs in ring 3: one that spins while timer interrupts arrive, then exits with its argument; one that
 * reads kernel memory and must be ended by a page fault; and one that checks that a syscall keeps its registers.
 */
static void command_ring3(void)
{
    static const uint8_t spin[] = {
        0x48, 0x89, 0xC8,              // mov rax, rcx
        0xBA, 0x00, 0x00, 0x00, 0x02,  // mov edx, 0x2000000
        0x48, 0xFF, 0xCA,              // 1: dec rdx
        0x75, 0xFB,                    // jnz 1b
        0x48, 0x89, 0xC7,              // mov rdi, rax
        0xB8, 0x01, 0x00, 0x00, 0x00,  // mov eax, 1 (exit)
        0x0F, 0x05,                    // syscall
        0x0F, 0x0B,                    // ud2
    };
    static const uint8_t fault[] = {
        0x48, 0xA1, 0x00, 0x00, 0x00, 0x80, 0xFF, 0xFF, 0xFF, 0xFF,  // mov rax, [0xFFFFFFFF80000000]
        0x0F, 0x0B,                                                  // ud2
    };
    static const uint8_t registers[] = {
        0x48, 0xBB, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11,  // mov rbx, 0x1111111111111111
        0x49, 0xBC, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,  // mov r12, 0x2222222222222222
        0xB8, 0x77, 0x07, 0x00, 0x00,                                // mov eax, 0x0777 (no such function)
        0x0F, 0x05,                                                  // syscall
        0x48, 0x83, 0xF8, 0xFF,                                      // cmp rax, -1
        0x75, 0x25,                                                  // jne fail
        0x48, 0xB8, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11,  // mov rax, 0x1111111111111111
        0x48, 0x39, 0xC3,                                            // cmp rbx, rax
        0x75, 0x16,                                                  // jne fail
        0x48, 0xB8, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,  // mov rax, 0x2222222222222222
        0x49, 0x39, 0xC4,                                            // cmp r12, rax
        0x75, 0x07,                                                  // jne fail
        0xBF, 0x01, 0x00, 0x00, 0x00,                                // mov edi, 1
        0xEB, 0x05,                                                  // jmp exit
        0xBF, 0x02, 0x00, 0x00, 0x00,                                // fail: mov edi, 2
        0xB8, 0x01, 0x00, 0x00, 0x00,                                // exit: mov eax, 1
        0x0F, 0x05,                                                  // syscall
        0x0F, 0x0B,                                                  // ud2
    };

    static const uint8_t avx[] = {
        0xC5, 0xF5, 0x76, 0xC9,        // vpcmpeqd ymm1, ymm1, ymm1
        0xC5, 0xFC, 0x50, 0xC1,        // vmovmskps eax, ymm1
        0x89, 0xC7,                    // mov edi, eax
        0xB8, 0x01, 0x00, 0x00, 0x00,  // mov eax, 1 (exit)
        0x0F, 0x05,                    // syscall
    };
    static const uint8_t clean[] = {
        0xC5, 0xFC, 0x50, 0xC1,        // vmovmskps eax, ymm1
        0x89, 0xC7,                    // mov edi, eax
        0xB8, 0x01, 0x00, 0x00, 0x00,  // mov eax, 1 (exit)
        0x0F, 0x05,                    // syscall
    };
    static const uint8_t avx512[] = {
        0x62, 0xF1, 0x75, 0x48, 0x76, 0xC9,  // vpcmpeqd k1, zmm1, zmm1
        0xC5, 0xF8, 0x93, 0xC1,              // kmovw eax, k1
        0x89, 0xC7,                          // mov edi, eax
        0xB8, 0x01, 0x00, 0x00, 0x00,        // mov eax, 1 (exit)
        0x0F, 0x05,                          // syscall
    };

    static const struct
    {
        const char    *name;
        const uint8_t *code;
        size_t         size;
        unsigned       needs;
    } tests[] = {
        {                    "spin",      spin,      sizeof(spin),          0},
        {                   "fault",     fault,     sizeof(fault),          0},
        {               "registers", registers, sizeof(registers),          0},
        {      "AVX (255 expected)",       avx,       sizeof(avx),    FPU_AVX},
        { "clean YMM1 (0 expected)",     clean,     sizeof(clean),    FPU_AVX},
        {"AVX-512 (65535 expected)",    avx512,    sizeof(avx512), FPU_AVX512},
    };

    const uint64_t code_at = 0x100000000ULL, stack_at = 0x100010000ULL;
    uint64_t       code = pmm_alloc(1), stack = pmm_alloc(1);

    if(!code || !stack || !vmm_map(code_at, code, 1, VMM_USER | VMM_EXECUTE) ||
       !vmm_map(stack_at, stack, 1, VMM_USER | VMM_WRITE))
    {
        klog("monitor", "cannot map the test pages");
        return;
    }

    // The state of a program survives one that runs in between: set YMM1 here, save, clear, and restore it.
    if(fpu_features() & FPU_AVX)
    {
        void    *area = fpu_alloc_state();
        uint32_t mask = 0;

        __asm__ volatile("vpcmpeqd %%ymm1, %%ymm1, %%ymm1" : : : "memory");
        fpu_save(area);
        __asm__ volatile("vpxor %%ymm1, %%ymm1, %%ymm1" : : : "memory");
        fpu_restore(area);
        __asm__ volatile("vmovmskps %%ymm1, %0" : "=r"(mask));
        fpu_free_state(area);
        klog("monitor", "YMM1 after a save and a restore: mask %x (ff expected)", mask);
        __asm__ volatile("vpcmpeqd %%ymm1, %%ymm1, %%ymm1" : : : "memory");
    }

    for(size_t i = 0; i < sizeof(tests) / sizeof(tests[0]); i++)
    {
        user_context context = {0};

        if((fpu_features() & tests[i].needs) != tests[i].needs) continue;

        base_memset(phys_to_virt(code), 0xCC, PAGE_SIZE);
        base_memcpy(phys_to_virt(code), tests[i].code, tests[i].size);

        uint64_t start  = timer_ticks();
        uint64_t result = user_run(&context, code_at, stack_at + PAGE_SIZE, 42);

        klog("monitor", "ring 3 %s: %s, code %llu, %llu ms", tests[i].name,
             context.ending == USER_EXITED ? "exited" : exception_name(context.fault_vector),
             (unsigned long long)result, (unsigned long long)(timer_ticks() - start));
    }

    vmm_unmap(code_at, 1);
    vmm_unmap(stack_at, 1);
    pmm_free(code, 1);
    pmm_free(stack, 1);
}

/** Runs a program to its end, as the first program: "exec C:\\TESTS\\PIBTEST.EXE one two". */
static void command_exec(const char *arguments)
{
    char path[128];
    int  n = 0;

    while(*arguments == ' ') arguments++;

    while(*arguments && *arguments != ' ' && n < (int)sizeof(path) - 1) path[n++] = *arguments++;

    path[n] = '\0';

    if(*arguments == ' ') arguments++;

    uint64_t start  = timer_ticks();
    int64_t  result = exec_run(path, arguments, NULL);

    if(result < 0)
        klog("monitor", "%s did not run: error %lld", path, (long long)-result);
    else
        klog("monitor", "%s ended: code %lld, ending %lld, %llu ms", path, (long long)(result & 0xFF),
             (long long)(result >> 8), (unsigned long long)(timer_ticks() - start));
}

static void execute(void)
{
    line[length] = '\0';

    if(!length) return;

    if(!base_strcmp(line, "help"))
        command_help();
    else if(!base_strcmp(line, "regions"))
        command_regions();
    else if(!base_strncmp(line, "peek", 4) && (line[4] == ' ' || !line[4]))
        command_peek(line + 4, false);
    else if(!base_strncmp(line, "phys", 4) && (line[4] == ' ' || !line[4]))
        command_peek(line + 4, true);
    else if(!base_strcmp(line, "acpi"))
        command_acpi();
    else if(!base_strcmp(line, "keys"))
        command_keys();
    else if(!base_strcmp(line, "screen"))
        command_screen();
    else if(!base_strcmp(line, "drives"))
        command_drives();
    else if(!base_strncmp(line, "dir", 3) && (line[3] == ' ' || !line[3]))
        command_dir(line + 3);
    else if(!base_strncmp(line, "type ", 5))
        command_type(line + 5);
    else if(!base_strncmp(line, "vol", 3) && (line[3] == ' ' || !line[3]))
        command_vol(line + 3);
    else if(!base_strncmp(line, "cd", 2) && (line[2] == ' ' || !line[2]))
        command_cd(line + 2);
    else if(!base_strncmp(line, "read ", 5))
        command_read(line + 5);
    else if(!base_strcmp(line, "mem"))
        command_mem();
    else if(!base_strcmp(line, "time"))
        command_time();
    else if(!base_strcmp(line, "uptime"))
        command_uptime();
    else if(!base_strcmp(line, "fault"))
    {
        klog("monitor", "writing to an unmapped address");
        *(volatile uint64_t *)0xFFFF900000000000ULL = 0;
    }
    else if(!base_strncmp(line, "exec ", 5))
        command_exec(line + 5);
    else if(!base_strcmp(line, "ring3"))
        command_ring3();
    else if(!base_strcmp(line, "panic"))
        panic("panic requested from the monitor");
    else if(!base_strcmp(line, "reboot"))
        power_reboot();
    else if(!base_strcmp(line, "poweroff"))
        power_off();
    else
        klog("monitor", "unknown command '%s', type help", line);
}

static void poll(void *argument)
{
    static bool polling;
    int         c;

    (void)argument;
    poll_queued = false;

    // A command that waits for a device runs deferred work, which may include the next poll: that one must leave
    // the input to the command line being read.
    if(polling) return;

    polling = true;

    while((c = serial_getc()) >= 0)
    {
        if(c == '\r' || c == '\n')
        {
            serial_putc('\n');
            execute();
            length = 0;
        }
        else if((c == 8 || c == 127) && length)
        {
            length--;
            serial_putc('\b');
            serial_putc(' ');
            serial_putc('\b');
        }
        else if(c >= ' ' && c < 127 && length < LINE_MAX - 1)
        {
            line[length++] = (char)c;
            serial_putc((char)c);
        }
    }

    polling = false;
}

static void on_tick(uint64_t ticks)
{
    if(ticks % POLL_INTERVAL || poll_queued) return;

    poll_queued = work_defer(poll, NULL);
}

void monitor_init(void)
{
    // It reads COM1: without the log there, COM1 is the programs' (D262).
    if(!klog_on_serial()) return;

    timer_on_tick(on_tick);
    klog("monitor", "debug monitor on COM1, type help");
}
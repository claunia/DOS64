// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file sysconf.c
 * @brief The system a program runs on: DOS64's version and the DOS version it shows programs, the processor and its
 * extensions, the memory and what uses it, the drivers, devices, resident programs and programs loaded, and what
 * CONFIG.SYS set.
 *
 * SYSCONF [/D] lists the devices too with /D.
 */

#include <cpuid.h>
#include <stdio.h>
#include <string.h>

#include <dos64.h>

#define MB(bytes) ((unsigned long long)((bytes) >> 20))

/** The processor, by CPUID, which programs run themselves: its maker, its name and the extensions it has. */
static void show_processor(void)
{
    unsigned a, b, c, d;
    char     vendor[13], brand[49] = "";

    __get_cpuid(0, &a, &b, &c, &d);
    memcpy(vendor, &b, 4);
    memcpy(vendor + 4, &d, 4);
    memcpy(vendor + 8, &c, 4);
    vendor[12] = 0;

    // The name, 48 characters in leaves 80000002h to 80000004h, where the processor has them.
    if(__get_cpuid_max(0x80000000, NULL) >= 0x80000004)
    {
        for(unsigned leaf = 0; leaf < 3; leaf++)
        {
            unsigned r[4];

            __get_cpuid(0x80000002 + leaf, &r[0], &r[1], &r[2], &r[3]);
            memcpy(brand + leaf * 16, r, 16);
        }

        brand[48] = 0;
    }

    printf("Processor:  %s, %s\n", vendor, brand[0] ? brand : "no name given");

    // The extensions: leaf 1's ECX and EDX, leaf 7's EBX, ECX and EDX.
    unsigned ecx1 = 0, edx1 = 0, ebx7 = 0, ecx7 = 0;

    __get_cpuid(1, &a, &b, &ecx1, &edx1);
    printf("            family %u, model %u, stepping %u\n",
           (a >> 8 & 0xF) + (((a >> 8 & 0xF) == 0xF) ? (a >> 20 & 0xFF) : 0), (a >> 4 & 0xF) | (a >> 12 & 0xF0),
           a & 0xF);

    if(__get_cpuid_max(0, NULL) >= 7) __cpuid_count(7, 0, a, ebx7, ecx7, d);

    const struct
    {
        const char *name;
        unsigned   *reg;
        unsigned    bit;
    } extensions[] = {
        {     "SSE", &edx1, 25},
        {    "SSE2", &edx1, 26},
        {    "SSE3", &ecx1,  0},
        {   "SSSE3", &ecx1,  9},
        {  "SSE4.1", &ecx1, 19},
        {  "SSE4.2", &ecx1, 20},
        {  "POPCNT", &ecx1, 23},
        {     "AES", &ecx1, 25},
        {     "AVX", &ecx1, 28},
        {    "F16C", &ecx1, 29},
        {  "RDRAND", &ecx1, 30},
        {     "FMA", &ecx1, 12},
        {    "AVX2", &ebx7,  5},
        {    "BMI1", &ebx7,  3},
        {    "BMI2", &ebx7,  8},
        {"AVX-512F", &ebx7, 16},
        {     "SHA", &ebx7, 29},
        {    "VAES", &ecx7,  9},
        {    "GFNI", &ecx7,  8},
        {   "RDPID", &ecx7, 22},
    };

    printf("            ");

    for(size_t i = 0; i < sizeof(extensions) / sizeof(extensions[0]); i++)
        if(*extensions[i].reg >> extensions[i].bit & 1) printf("%s ", extensions[i].name);

    printf("\n");
}

static void show_memory(void)
{
    // The structure may grow: its size says how much of it the program knows.
    dos64_memory_info memory = {.size = sizeof(memory)};

    if(dos64_get_memory_info(&memory) < 0) return;

    printf("\nMemory:     %llu MB installed, %llu MB managed by DOS64, %llu MB free\n", MB(memory.installed),
           MB(memory.total), MB(memory.free));
    printf("            kernel %llu KB, drivers %llu KB, programs %llu KB, resident %llu KB, firmware %llu MB\n",
           (unsigned long long)(memory.kernel >> 10), (unsigned long long)(memory.drivers >> 10),
           (unsigned long long)(memory.programs >> 10), (unsigned long long)(memory.resident >> 10),
           MB(memory.firmware));
}

/** What is loaded, in DOS64's order: the kernel, the drivers, the devices, the TSRs, then the programs running. */
static void show_modules(int devices)
{
    static const char *const kinds[] = {"?", "Kernel", "Driver", "Device", "Resident", "Program", "DLL"};
    dos64_module_info        module;

    printf("\nKind     Name                 KB  Arguments or path\n");

    for(uint64_t index = 0; dos64_get_module_info(index, &module) >= 0; index++)
    {
        if(module.kind == DOS64_MODULE_DEVICE && !devices) continue;

        const char *kind = module.kind < sizeof(kinds) / sizeof(kinds[0]) ? kinds[module.kind] : kinds[0];
        const char *more = module.kind == DOS64_MODULE_DEVICE ? module.path
                           : module.kind == DOS64_MODULE_DRIVER || module.kind == DOS64_MODULE_PROGRAM
                               ? module.arguments
                               : module.path;

        printf("%-8s %-16s %6llu  %s%s\n", kind, module.name, (unsigned long long)(module.bytes >> 10), more,
               module.flags & DOS64_MODULE_CALLER ? " (this program)" : "");
    }
}

static void show_config(void)
{
    // As for the memory, the size says how much of the structure the program knows.
    dos64_config_info config = {.size = sizeof(config)};

    if(dos64_get_config_info(&config) < 0) return;

    printf("\nCONFIG.SYS: FILES=%u BUFFERS=%u LASTDRIVE=%c BREAK=%s\n", config.files, config.buffers,
           'A' + config.last_drive - 1, config.break_on ? "ON" : "OFF");
    printf("            COUNTRY=%u,%u,%s\n", config.country, config.code_page,
           config.country_file[0] ? config.country_file : "(built in)");
    printf("            SHELL=%s\n", config.shell[0] ? config.shell : "(the default)");

    if(config.time_zone[0]) printf("            TZ=%s\n", config.time_zone);

    if(config.config[0]) printf("            the menu's choice, %%CONFIG%%, is %s\n", config.config);

    printf("            NUMLOCK=%s\n", config.numlock == 0xFF ? "(left as it was)" : config.numlock ? "ON" : "OFF");
}

int main(int argc, char **argv)
{
    unsigned dos;
    int64_t  version = dos64_version(&dos);
    char     name[64];

    // DOS64's own version, and the DOS version it tells DOS programs, major in the high byte.
    printf("DOS64 %lld.%lld.%lld, showing programs DOS %u.%02u\n", (long long)(version >> 16),
           (long long)(version >> 8 & 0xFF), (long long)(version & 0xFF), dos >> 8, dos & 0xFF);

    if(dos64_get_host_name(name, sizeof(name)) >= 0) printf("Computer:   %s\n", name);

    show_processor();
    show_memory();
    show_modules(argc > 1 && !dos64_stricmp(argv[1], "/D"));
    show_config();

    return 0;
}
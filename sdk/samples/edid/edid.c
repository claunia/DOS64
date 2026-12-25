// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file edid.c
 * @brief The monitor's EDID decoded: its maker, model, name and serial number, when it was made, its size, the
 * resolutions and refresh rates it takes, and the one it prefers.
 *
 * A monitor describes itself in an EDID, 128-byte blocks that the firmware reads through the video cable and DOS64
 * keeps, as VBE's DDC gave them to DOS programs. The first block has the maker's code, the established and standard
 * timings, and four descriptors: detailed timings, the first of them the monitor's preferred mode, or text such as its
 * name. EDID /D adds the bytes themselves.
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <dos64.h>

/** Text from a display descriptor: up to 13 characters, ended by a line feed. */
static void descriptor_text(const uint8_t *descriptor, char *text)
{
    int length = 0;

    while(length < 13 && descriptor[5 + length] != '\n') length++;

    memcpy(text, descriptor + 5, (size_t)length);

    while(length > 0 && text[length - 1] == ' ') length--;

    text[length] = 0;
}

/** A detailed timing descriptor: the resolution, its refresh rate and pixel clock. */
static void detailed_timing(const uint8_t *d, int preferred)
{
    unsigned clock = (unsigned)(d[0] | d[1] << 8);  // In units of 10 kHz.
    unsigned width = (unsigned)(d[2] | (d[4] & 0xF0) << 4), hblank = (unsigned)(d[3] | (d[4] & 0x0F) << 8);
    unsigned height = (unsigned)(d[5] | (d[7] & 0xF0) << 4), vblank = (unsigned)(d[6] | (d[7] & 0x0F) << 8);
    unsigned width_mm = (unsigned)(d[12] | (d[14] & 0xF0) << 4), height_mm = (unsigned)(d[13] | (d[14] & 0x0F) << 8);
    double   refresh = clock * 10000.0 / ((width + hblank) * (double)(height + vblank));

    printf("  %ux%u%s at %.2f Hz, pixel clock %u.%02u MHz, %ux%u mm%s\n", width, height, d[17] & 0x80 ? "i" : "",
           refresh, clock / 100, clock % 100, width_mm, height_mm, preferred ? "  (preferred)" : "");
}

int main(int argc, char **argv)
{
    uint8_t edid[256 * 4];
    int64_t size = dos64_video_edid(edid, sizeof(edid));

    if(size <= 0)
    {
        printf("The display gave no EDID.\n");
        return 1;
    }

    if((size_t)size > sizeof(edid)) size = sizeof(edid);

    static const uint8_t header[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
    uint8_t              sum       = 0;

    for(int i = 0; i < 128; i++) sum += edid[i];

    if(size < 128 || memcmp(edid, header, sizeof(header)))
    {
        printf("The display's EDID is not one.\n");
        return 1;
    }

    // The maker: three letters, 5 bits each from 'A', in a big-endian word; then the product code and serial number.
    unsigned maker = (unsigned)(edid[8] << 8 | edid[9]);
    char     id[4] = {(char)('@' + (maker >> 10 & 31)), (char)('@' + (maker >> 5 & 31)), (char)('@' + (maker & 31)), 0};

    printf("EDID version %u.%u, %lld bytes, %u extension blocks, checksum %s\n", edid[18], edid[19], (long long)size,
           edid[126], sum ? "wrong" : "right");
    printf("Maker:          %s, product %04X, serial number %u\n", id, edid[10] | edid[11] << 8,
           (unsigned)(edid[12] | edid[13] << 8 | edid[14] << 16 | (unsigned)edid[15] << 24));

    if(edid[16] == 0xFF)
        printf("Model year:     %u\n", 1990 + edid[17]);
    else if(edid[16])
        printf("Made:           week %u of %u\n", edid[16], 1990 + edid[17]);
    else
        printf("Made:           %u\n", 1990 + edid[17]);

    printf("Input:          %s\n", edid[20] & 0x80 ? "digital" : "analogue");

    if(edid[21] && edid[22])
    {
        // The image's width and height in centimetres; its diagonal in inches, 2.54 cm each.
        double inches = sqrt(edid[21] * edid[21] + edid[22] * edid[22]) / 2.54;

        printf("Size:           %u by %u cm, %.0f\" across\n", edid[21], edid[22], inches);
    }

    if(edid[23] != 0xFF) printf("Gamma:          %.2f\n", (edid[23] + 100) / 100.0);

    // The established timings: a bit each for the modes of the IBM PC's and Macintosh's displays.
    static const char *const established[17] = {
        "720x400 at 70 Hz",  "720x400 at 88 Hz",  "640x480 at 60 Hz",  "640x480 at 67 Hz",
        "640x480 at 72 Hz",  "640x480 at 75 Hz",  "800x600 at 56 Hz",  "800x600 at 60 Hz",
        "800x600 at 72 Hz",  "800x600 at 75 Hz",  "832x624 at 75 Hz",  "1024x768 at 87 Hz interlaced",
        "1024x768 at 60 Hz", "1024x768 at 70 Hz", "1024x768 at 75 Hz", "1280x1024 at 75 Hz",
        "1152x870 at 75 Hz",
    };
    unsigned bits = (unsigned)(edid[35] << 16 | edid[36] << 8 | edid[37]);

    printf("Established timings:\n");

    for(int i = 0; i < 17; i++)
        if(bits & 1u << (23 - i)) printf("  %s\n", established[i]);

    // The standard timings: a width, an aspect ratio and a refresh rate in two bytes each; 01 01 is none.
    printf("Standard timings:\n");

    for(int i = 0; i < 8; i++)
    {
        const uint8_t *t = edid + 38 + i * 2;

        if(t[0] == 0x01 && t[1] == 0x01) continue;

        unsigned width = (t[0] + 31u) * 8, height;

        switch(t[1] >> 6)
        {
            case 0:
                height = edid[19] >= 3 ? width * 10 / 16 : width;
                break;
            case 1:
                height = width * 3 / 4;
                break;
            case 2:
                height = width * 4 / 5;
                break;
            default:
                height = width * 9 / 16;
                break;
        }

        printf("  %ux%u at %u Hz\n", width, height, (t[1] & 63) + 60u);
    }

    // The four descriptors: a detailed timing when its pixel clock is not zero, otherwise text or the ranges.
    printf("Detailed timings and descriptors:\n");

    for(int i = 0; i < 4; i++)
    {
        const uint8_t *d = edid + 54 + i * 18;
        char           text[14];

        if(d[0] || d[1])
        {
            detailed_timing(d, i == 0 && (edid[24] & 0x02));
            continue;
        }

        switch(d[3])
        {
            case 0xFC:
                descriptor_text(d, text);
                printf("  Name:          %s\n", text);
                break;
            case 0xFF:
                descriptor_text(d, text);
                printf("  Serial number: %s\n", text);
                break;
            case 0xFE:
                descriptor_text(d, text);
                printf("  Text:          %s\n", text);
                break;
            case 0xFD:
            {
                // EDID 1.4 adds 255 to a maximum whose bit of byte 4 is set, and to its minimum too with the next.
                unsigned v_min = d[5] + (d[4] & 0x03) / 3 * 255u, v_max = d[6] + (d[4] & 0x02) / 2 * 255u;
                unsigned h_min = d[7] + (d[4] & 0x0C) / 12 * 255u, h_max = d[8] + (d[4] & 0x08) / 8 * 255u;

                printf("  Ranges:        %u to %u Hz vertically, %u to %u kHz horizontally, up to %u MHz\n", v_min,
                       v_max, h_min, h_max, d[9] * 10u);
                break;
            }
            default:
                break;
        }
    }

    // EDID /D: the bytes, 16 a line.
    if(argc > 1 && !dos64_stricmp(argv[1], "/D"))
        for(int64_t i = 0; i < size; i += 16)
        {
            printf("%04llX ", (long long)i);

            for(int j = 0; j < 16 && i + j < size; j++) printf(" %02X", edid[i + j]);

            printf("\n");
        }

    return 0;
}
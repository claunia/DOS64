// SPDX-License-Identifier: Watcom-1.0
/****************************************************************************
 *
 *                            Open Watcom Project
 *
 *    Portions Copyright (c) 1983-2002 Sybase, Inc. All Rights Reserved.
 *
 *  ========================================================================
 *
 *    This file contains Original Code and/or Modifications of Original
 *    Code as defined in and that are subject to the Sybase Open Watcom
 *    Public License version 1.0 (the 'License'). You may not use this file
 *    except in compliance with the License. BY USING THIS FILE YOU AGREE TO
 *    ALL TERMS AND CONDITIONS OF THE LICENSE. A copy of the License is
 *    provided with the Original Code and Modifications, and is also
 *    available at www.sybase.com/developer/opensource.
 *
 *    The Original Code and all software distributed under the License are
 *    distributed on an 'AS IS' basis, WITHOUT WARRANTY OF ANY KIND, EITHER
 *    EXPRESS OR IMPLIED, AND SYBASE AND ALL CONTRIBUTORS HEREBY DISCLAIM
 *    ALL SUCH WARRANTIES, INCLUDING WITHOUT LIMITATION, ANY WARRANTIES OF
 *    MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE, QUIET ENJOYMENT OR
 *    NON-INFRINGEMENT. Please see the License for the specific language
 *    governing rights and limitations under the License.
 *
 *  ========================================================================
 *
 * Description:  DOS EXE to binary conversion utility.
 *
 ****************************************************************************/

/*
 * this small utility just strips off the header of a dos-type exe-file and
 * performs any necessary relocations. if there are embedded relocations an
 * additional command-line argument "-l=seg" is mandatory, indicating the
 * address the image is supposed to be loaded at.
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "watcom.h" /* unsigned_16, ..., endian-macros, ...*/

#include "exedos.h" /* dos_exe_header, ...*/

#ifdef __TURBOC__
#include <dir.h>
#define _makepath  fnmerge
#define _splitpath fnsplit
#define _MAX_PATH  MAXPATH
#define _MAX_PATH2 MAXPATH + 3
#endif

#ifndef _MAX_PATH
#define _MAX_PATH 260 /* a DOS64 path, long names included */
#endif

#define BUF_SIZE 0x1000 /* buffer size for file-ops (has to be >1)*/

#define ERR_NONE    0x00 /* error-types used by parse_cmdline,*/
#define ERR_USAGE   0x01 /* copy_bindata*/
#define ERR_RESTRIC 0x02
#define ERR_ALLOC   0x03
#define ERR_READ    0x04
#define ERR_WRITE   0x05
#define ERR_HELP    0x06

typedef struct reloc_table
{
    unsigned_16 num;     /* number of relocations in reloc-table*/
    unsigned_16 lseg;    /* load-address of exe-program (segment)*/
    unsigned_32 reloc[]; /* array  of relocations in reloc-table*/
} reloc_table;

typedef struct reloc_offset
{ /* a single reloc-entry as found in an exe*/
    unsigned_16 offset;
    unsigned_16 segment;
} reloc_offset;

typedef struct arguments
{
    FILE *ifile;
    FILE *ofile;

    struct
    {
        unsigned    be_ext   : 1; /* option 'x'*/
        unsigned    be_quiet : 1; /* option 'q'*/
        unsigned    disp_h   : 1; /* option 'h'*/
        unsigned    disp_r   : 1; /* option 'r'*/
        unsigned    have_l   : 1; /* option 'l'*/
        unsigned_16 lseg;         /* arg to 'l'*/
    } opt;

    char iname[_MAX_PATH];
    char oname[_MAX_PATH];
} arguments;

/*
 * skip over istream's header and copy the binary-data (i.e. everything but
 * the header) to ostream. while doing so, apply any relocations
 */

int copy_bindata(FILE *istream, FILE *ostream, unsigned_32 bin_size, unsigned_32 num_skip, reloc_table *reltab)
{

    unsigned_16 addr;      /* orig. addr of bin_data to patch*/
    unsigned_8 *buffer;    /* buffer of len BUF_SIZE for file-i/o*/
    unsigned_8 *bptr;      /* ptr into buffer to (part of) reloc*/
    unsigned_16 carry;     /* carry from lo-part; 0x0100 or 0x0000*/
    unsigned_16 cur_reloc; /* idx of current reloc to deal with*/
    unsigned_16 num_read;  /* bytes to read; in (0, BUF_SIZE]*/
    unsigned_32 tot_read;  /* total bytes read so far*/

    if(fseek(istream, num_skip, SEEK_SET)) { return (ERR_READ); }

    if((buffer = malloc(BUF_SIZE)) == NULL) { return (ERR_ALLOC); }

    tot_read  = 0;
    cur_reloc = 0;
    carry     = 0;

    while(bin_size)
    {
        num_read = (bin_size > BUF_SIZE) ? BUF_SIZE : bin_size;

        if(!fread(buffer, num_read, 1, istream))
        {
            free(buffer);
            return (ERR_READ);
        }

        /*
         * the application of relocations is a bit tricky, cause we read the
         * binary data in chunks of BUF_SIZE bytes; i.e. it is possible that
         * the reloc-addend (the load segment) has to be applied in two parts,
         * first the "lo"-part at the last byte of one buffer (actually a
         * window into istream), then the "hi"-part at the beginning of the
         * next window. In this case the x86 little-endian architecture comes
         * in very handy: We do the addition of the lower 8 bits, keep the
         * possible carry, write the buffer, fill the buffer with the next
         * data and add the upper 8 bits, taking care of the carry.
         */

        if(cur_reloc < reltab->num)
        { /* still relocs to apply?*/

            /* is there a "hi"-part of a reloc to apply?*/
            if(reltab->reloc[cur_reloc] == tot_read - 1)
            {
                bptr = buffer;
                addr = *bptr << 8;
                addr += (reltab->lseg & 0xFF00) + carry;
                *bptr = (unsigned_8)((addr & 0xFF00) >> 8);

                cur_reloc++;
            }

            /* apply all relocs fitting in the buffer as a whole*/
            while(cur_reloc < reltab->num && reltab->reloc[cur_reloc] < tot_read + BUF_SIZE - 1)
            {
                bptr = buffer + reltab->reloc[cur_reloc] - tot_read;
                addr = GET_LE_16(*((unsigned_16 *)bptr));
                addr += reltab->lseg;
                *((unsigned_16 *)bptr) = GET_LE_16(addr);

                cur_reloc++;
            }

            /* is there a "lo"-part of a reloc to apply?*/
            if(cur_reloc < reltab->num && reltab->reloc[cur_reloc] == tot_read + BUF_SIZE - 1)
            {
                bptr = buffer + BUF_SIZE - 1;
                addr = *bptr;
                addr += (reltab->lseg & 0x00FF);
                *bptr = (unsigned_8)(addr & 0x00FF);

                carry = (addr & 0xFF00) ? 0x0100 : 0x0000;
            }
        }

        if(!fwrite(buffer, num_read, 1, ostream))
        {
            free(buffer);
            return (ERR_WRITE);
        }

        tot_read += num_read;
        bin_size -= num_read;
    }

    free(buffer);

    return (ERR_NONE);
}

/* display the passed exe-header to stdout*/

void disp_header(dos_exe_header *header)
{
    printf("Signature                      %04X\n", header->signature);
    printf("Size mod 512       (bytes)     %04X\n", header->mod_size);
    printf("Number of pages                %04X\n", header->file_size);
    printf("Number of relocations          %04X\n", header->num_relocs);
    printf("Size of header     (paras)     %04X\n", header->hdr_size);
    printf("Minimum allocation (paras)     %04X\n", header->min_16);
    printf("Maximum allocation (paras)     %04X\n", header->max_16);
    printf("Initial ss:sp             %04X:%04X\n", header->SS_offset, header->SP);
    printf("Checksum                       %04X\n", header->chk_sum);
    printf("Initial cs:ip             %04X:%04X\n", header->CS_offset, header->IP);
    printf("Relocation-table at            %04X\n", header->reloc_offset);
    printf("Overlay number                 %04X\n\n", header->overlay_num);
}

/* display the passed relocation-table to stdout*/

void disp_reltab(reloc_table *reltab)
{
    int i;

    printf("There are ");
    reltab->num ? printf("%u", reltab->num) : printf("no");
    printf(" relocations in the exe-file.");

    for(i = 0; i < reltab->num; i++)
    {
        if(i % 6 == 0) { printf("\n"); }
        printf("0x%08X  ", (unsigned)reltab->reloc[i]);
    }
    printf("\n");
}

/*
 * allocate an exe-header for stream and convert the header-entries to match
 * the local endianess. the caller owns the returned memory.
 */

dos_exe_header *get_header(FILE *stream)
{
    unsigned_16    *hdr_val;
    dos_exe_header *header;
    size_t          i;

    header = malloc(sizeof(dos_exe_header));
    if(header)
    {
        if(!fread(header, sizeof(dos_exe_header), 1, stream))
        {
            free(header);
            header = NULL;
        }
        else
        {
            /*
             * this is really crude, cause we assume the exe-header consists
             * solely of packed, unsigned_16's; otoh it does, and this will
             * not change in the future ...
             */
            hdr_val = (unsigned_16 *)header;
            for(i = 0; i < (sizeof(dos_exe_header) >> 1); i++)
            {
                CONV_LE_16(*hdr_val);
                hdr_val++;
            }
            (void)hdr_val; /* CONV_LE_16 does nothing on a little-endian machine */
        }
    }

    return (header);
}

/*
 * allocate a relocation-table for the exe-file stream making use of the
 * passed header. populate the table using the local endianess. the caller
 * owns the returned memory.
 */

reloc_table *get_reltab(FILE *stream, dos_exe_header *header)
{
    unsigned_16  rel_num;
    reloc_offset rel_off;
    reloc_table *reltab;
    int          i;

    rel_num = header->num_relocs;
    reltab  = malloc(sizeof(reloc_table) + rel_num * sizeof(unsigned_32));
    if(reltab)
    {
        reltab->num = rel_num;
        if(fseek(stream, header->reloc_offset, SEEK_SET))
        {
            free(reltab);
            reltab = NULL;
        }
        else
        {
            for(i = 0; i < rel_num; i++)
            {
                if(!fread(&rel_off, sizeof(reloc_offset), 1, stream))
                {
                    free(reltab);
                    reltab = NULL;
                    break;
                }
                else
                {
                    reltab->reloc[i] = (GET_LE_16(rel_off.segment) << 4) + GET_LE_16(rel_off.offset);
                }
            }
        }
    }

    return (reltab);
}

/*
 * copy name to out with extension ext: in place of its own with replace, or only when it has none. In place of
 * _splitpath and _makepath, which only some C libraries have.
 */

static void with_extension(char *out, const char *name, const char *ext, int replace)
{
    const char *base = name, *p, *dot;

    for(p = name; *p; p++)
        if(*p == '\\' || *p == '/' || *p == ':') base = p + 1;
    dot = strrchr(base, '.');
    if(dot && !replace)
        snprintf(out, _MAX_PATH, "%s", name);
    else
        snprintf(out, _MAX_PATH, "%.*s%s", (int)(dot ? (size_t)(dot - name) : strlen(name)), name, ext);
}

/*
 * parse the command-line and initialize/populate the argument-structure arg: the options, in either case and
 * anywhere on the line, and up to two file names.
 */

int parse_cmdline(arguments *arg, int argc, char *argv[])
{
    int i, names = 0;

    arg->iname[0]     = '\0';
    arg->opt.be_ext   = 0;
    arg->opt.be_quiet = 0;
    arg->opt.disp_h   = 0;
    arg->opt.disp_r   = 0;
    arg->opt.have_l   = 0;
    arg->opt.lseg     = 0;

    for(i = 1; i < argc; i++)
    {
        if(*argv[i] == '/' || *argv[i] == '-')
        {
            switch(tolower((unsigned char)argv[i][1]))
            {
                case '?':
                    return (ERR_HELP);
                case 'q':
                    arg->opt.be_quiet = 1;
                    break;
                case 'h':
                    arg->opt.disp_h = 1;
                    break;
                case 'r':
                    arg->opt.disp_r = 1;
                    break;
                case 'l':
                    if(argv[i][2] != '=') { return (ERR_USAGE); }
                    arg->opt.lseg   = (unsigned_16)strtol(argv[i] + 3, NULL, 0);
                    arg->opt.have_l = 1;
                    break;
                case 'x':
                    arg->opt.be_ext = 1;
                    break;
                default:
                    return (ERR_USAGE);
            }
            continue;
        }
        /* the input's name with .exe when it has no extension, the output's with .bin in its place */
        if(names == 0)
            with_extension(arg->iname, argv[i], ".exe", 0);
        else if(names == 1)
        {
            strncpy(arg->oname, argv[i], _MAX_PATH - 1);
            arg->oname[_MAX_PATH - 1] = '\0';
        }
        else
            return (ERR_USAGE);
        names++;
    }
    if(names == 0) { return (ERR_USAGE); }
    if(names == 1) { with_extension(arg->oname, arg->iname, ".bin", 1); }

    return (ERR_NONE);
}

/* MS-DOS's question for the segment a binary file with relocations is to be loaded at: false when none is typed */

static int ask_segment(unsigned_16 *segment)
{
    char          line[32];
    char         *end;
    unsigned long value;

    printf("Fix-ups needed - base segment (hex): ");
    fflush(stdout);
    if(!fgets(line, sizeof(line), stdin)) { return (0); }
    value = strtoul(line, &end, 16);
    if(end == line || value > 0xFFFF) { return (0); }
    *segment = (unsigned_16)value;
    return (1);
}

/* the relocations in the order of the places they patch, which copy_bindata goes through once */

static int by_place(const void *a, const void *b)
{
    unsigned_32 x = *(const unsigned_32 *)a, y = *(const unsigned_32 *)b;

    return (x > y) - (x < y);
}

int main(int argc, char *argv[])
{
    arguments       arg;
    dos_exe_header *header;
    reloc_table    *reltab;
    unsigned_32     bin_size;
    unsigned_32     tot_skip;
    int             result;

    /* As MS-DOS's EXE2BIN, nothing is said when all goes well: Open Watcom's banner is not shown. */
    result = parse_cmdline(&arg, argc, argv);
    if(result)
    {
        if(result != ERR_HELP) { puts(arg.iname[0] ? "Invalid parameter" : "Required parameter missing"); }
        puts("Converts .EXE (executable) files to binary format.\n\n"
             "EXE2BIN [drive1:][path1]input-file [[drive2:][path2]output-file]\n"
             "        [/Q] [/H] [/R] [/L=seg] [/X]\n\n"
             "  input-file   The .EXE file to convert.\n"
             "  output-file  The binary file to make, input-file with .BIN by default.\n"
             "  /Q           Says nothing but errors.\n"
             "  /H           Shows the .EXE header.\n"
             "  /R           Shows the relocations.\n"
             "  /L=seg       Relocates the file to segment seg, without asking for it.\n"
             "  /X           Converts what MS-DOS's could not, such as files over 64 KB.");
        return (result == ERR_HELP ? EXIT_SUCCESS : EXIT_FAILURE);
    }

    if((arg.ifile = fopen(arg.iname, "rb")) == NULL)
    {
        printf("File not found\n");
        return (EXIT_FAILURE);
    }

    if((header = get_header(arg.ifile)) == NULL || (header->signature != DOS_SIGNATURE))
    {
        printf("File cannot be converted\n");
        return (EXIT_FAILURE);
    }

    if((reltab = get_reltab(arg.ifile, header)) == NULL)
    {
        printf("Insufficient memory\n");
        free(header);
        return (EXIT_FAILURE);
    }
    qsort(reltab->reloc, reltab->num, sizeof(reltab->reloc[0]), by_place);
    reltab->lseg = arg.opt.lseg;

    if(arg.opt.disp_h)
    {
        printf("Header of %s (all numbers in hex)\n", arg.iname);
        disp_header(header);
    }

    if(arg.opt.disp_r) { disp_reltab(reltab); }

    tot_skip = header->hdr_size << 4;
    bin_size = header->mod_size + ((header->file_size - 1) << 9) - tot_skip;
    bin_size += header->mod_size ? 0 : 512;

    /*
     * if we do not operate in extended mode check the various restrictions
     * of the original exe2bin. For com-files skip another 0x100 bytes.
     */
    if(!arg.opt.be_ext)
    {
        result = ERR_NONE;
        if(bin_size > 0x10000)
        {
            printf("Error: Binary part exceeds 64 KBytes.\n");
            result = ERR_RESTRIC;
        }
        if(header->SS_offset || header->SP)
        {
            printf("Error: Stack segment defined.\n");
            result = ERR_RESTRIC;
        }
        if(header->CS_offset || (header->IP != 0x0000 && header->IP != 0x0100))
        {
            printf("Error: CS:IP neither 0x0000:0x0000 nor 0x0000:0x0100.\n");
            result = ERR_RESTRIC;
        }
        if(header->IP == 0x0100 && reltab->num != 0)
        {
            printf("Error: com-file must not have relocations.\n");
            result = ERR_RESTRIC;
        }
        if(result != ERR_NONE)
        {
            printf("File cannot be converted\n");
            free(header);
            free(reltab);
            return (EXIT_FAILURE);
        }
        if(header->IP == 0x0100)
        {
            tot_skip += 0x100;
            bin_size -= 0x100;
        }
    }

    /* a binary file with relocations is made for the segment given with /L, or asked for as MS-DOS's EXE2BIN did */
    if(reltab->num && !arg.opt.have_l && !ask_segment(&reltab->lseg))
    {
        printf("File cannot be converted\n");
        free(header);
        free(reltab);
        return (EXIT_FAILURE);
    }

    if((arg.ofile = fopen(arg.oname, "wb")) == NULL)
    {
        printf("File creation error\n");
        free(header);
        free(reltab);
        return (EXIT_FAILURE);
    }

    if((result = copy_bindata(arg.ifile, arg.ofile, bin_size, tot_skip, reltab)) != 0)
    {
        switch(result)
        {
            case ERR_ALLOC:
                printf("Insufficient memory\n");
                break;
            case ERR_READ:
                printf("WARNING - Read error in EXE file.\n          Amount read less than size in header.\n");
                break;
            case ERR_WRITE:
                printf("Insufficient disk space\n");
                break;
        }
        free(header);
        free(reltab);
        fclose(arg.ofile);
        remove(arg.oname);
        return (EXIT_FAILURE);
    }

    free(header);
    free(reltab);
    fclose(arg.ifile);
    if(fclose(arg.ofile))
    {
        printf("Insufficient disk space\n");
        remove(arg.oname);
        return (EXIT_FAILURE);
    }

    return (EXIT_SUCCESS);
}
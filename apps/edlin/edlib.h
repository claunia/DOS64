// SPDX-License-Identifier: GPL-2.0-or-later
/* edlib.h -- block manipulation routines for edlin

  AUTHOR: Gregory Pietsch <gpietsch@comcast.net>

  DESCRIPTION:

  This file contains block manipulation routines for edlin, an
  edlin-style line editor.

  COPYRIGHT NOTICE AND DISCLAIMER:

  Copyright (C) 2003 Gregory Pietsch

  This program is free software; you can redistribute it and/or
  modify it under the terms of the GNU General Public License
  as published by the Free Software Foundation; either version 2
  of the License, or (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License along
  with this program; if not, write to the Free Software Foundation, Inc.,
  51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA.
*/

#ifndef EDLIB_H
#define EDLIB_H

/* includes */
#if defined(__STDC__) || defined(HAVE_STDDEF_H)
#include <stddef.h>
#elif defined(HAVE_SYS_TYPES_H)
#include <sys/types.h>
#endif

/* typedefs */

/* static variables */

/* functions */

/* commands */

/* does a file exist or not? */
int file_exists(char *);

/* initialize the buffer */
void create_buffer(void);

/* destroy the buffer */
void destroy_buffer(void);

/* transfer_file - merges the contents of a file on disk with a file in memory
 */
size_t transfer_file(unsigned long before_line, char *filename, int binary);

/* write X number of lines to a file */
void write_file(unsigned long lines, char *filename);

/* MS-DOS's W and E: lines written out of memory, and the file saved with a .BAK of the old one */
void write_out(unsigned long lines);
int  save_file(char *filename);

/* copy a block of lines elsewhere in the buffer */
void copy_block(unsigned long line1, unsigned long line2, unsigned long line3, size_t count);

/* delete a block from line1 to line2 */
void delete_block(unsigned long line1, unsigned long line2);

/* move the block from line1 to line2 to immediately before line3 */
void move_block(unsigned long line1, unsigned long line2, unsigned long line3);

/* read a line from stdin */
char *read_line(char *prompt);
char *read_line_template(char *prompt, const char *template_line);
void  catch_breaks(void);
int   line_cancelled(void);

/* display a block of text */
void display_block(unsigned long first_line, unsigned long last_line, unsigned long current_line, size_t page_size);
void display_block_of(unsigned long line, const char *text);

/* modify_line - modify a line in the buffer */
void modify_line(unsigned long line);

/* search_buffer - search a buffer for a string */
unsigned long search_buffer(unsigned long current_line, unsigned long line1, unsigned long line2, int verify,
                            struct STRING_T *s);

/* replace_buffer - search a buffer for a string, then replace */
unsigned long replace_buffer(unsigned long current_line, unsigned long line1, unsigned long line2, int verify,
                             struct STRING_T *s, struct STRING_T *r);

/* typed_text - a line as typed, Ctrl+V making the next character a control character */
struct STRING_T *typed_text(const char *s);

/* insert_block - go into insert mode */
unsigned long insert_block(unsigned long line);

/* get the last line in the buffer */
unsigned long get_last_line(void);

/* are we really quitting the program? */
int quitting(void);

#endif

/* END OF FILE */
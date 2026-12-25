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
 * @file dirlist.S
 * @brief Lists the entries a pattern matches as a DOS program sees them, and opens each file by the name it was given.
 *
 * DIRLIST [/L] [pattern]: each entry INT 21h AH=4Eh and 4Fh find (with /L, AX=714Eh and 714Fh, the long name and
 * the short one after it), its name's bytes written as they are, in the code page, then " <DIR>", or ": " and the
 * first line of the file, opened with AH=3Dh by the name found (with /L, AX=716Ch by the long one). The pattern is *.*
 * when none is given. So names DOS64 gives in UTF-8 are shown in the code page, and the names given back find the
 * files (D392).
 *
 * Exit code: 0 when entries were found, 1 when none were, 2 when a file found could not be opened.
 */

    .code16
    .text
    .globl _start
_start:
    cld
    mov     $0x81, %si
    mov     $pattern, %di

// The switch /L, then the pattern, from the command tail.
skip:
    lodsb
    cmp     $' ', %al
    je      skip
    cmp     $'/', %al
    jne     copy
    lodsb
    or      $0x20, %al
    cmp     $'l', %al
    jne     copy_done
    movb    $1, long_names
    jmp     skip
copy:
    cmp     $0x0D, %al
    je      copy_done
    stosb
    lodsb
    cmp     $' ', %al
    jne     copy
copy_done:
    cmp     $pattern, %di
    jne     terminate
    mov     $0x2E2A, %ax               // "*."
    stosw
    mov     $'*', %al
    stosb
terminate:
    movb    $0, (%di)

    // The directory part of the pattern, up to its last \ or :, before each name opened.
    mov     $pattern, %si
    mov     %si, directory_end
find_end:
    lodsb
    test    %al, %al
    jz      found_end
    cmp     $'\\', %al
    je      mark
    cmp     $':', %al
    jne     find_end
mark:
    mov     %si, directory_end
    jmp     find_end
found_end:

    cmpb    $0, long_names
    jne     long_first

    mov     $0x1A, %ah                 // The DTA.
    mov     $dta, %dx
    int     $0x21
    mov     $0x4E, %ah
    mov     $0x16, %cx
    mov     $pattern, %dx
    int     $0x21
    jc      none

classic_entry:
    movb    $1, found_any
    mov     $dta + 0x1E, %si
    call    say_asciz
    mov     dta + 0x15, %al
    mov     $dta + 0x1E, %si
    mov     $0x3D00, %bx
    call    show_contents
    mov     $0x4F, %ah
    int     $0x21
    jnc     classic_entry
    jmp     done

long_first:
    mov     $0x714E, %ax
    mov     $0x16, %cx
    mov     $1, %si                    // DOS times.
    mov     $pattern, %dx
    push    %ds
    pop     %es
    mov     $finddata, %di
    stc
    int     $0x21
    jc      none
    mov     %ax, search

long_entry:
    movb    $1, found_any
    mov     $finddata + 0x2C, %si
    call    say_asciz
    cmpb    $0, finddata + 0x130
    je      no_short
    mov     $' ', %dl
    mov     $0x02, %ah
    int     $0x21
    mov     $'(', %dl
    int     $0x21
    mov     $finddata + 0x130, %si
    call    say_asciz
    mov     $')', %dl
    mov     $0x02, %ah
    int     $0x21
no_short:
    mov     finddata, %al
    mov     $finddata + 0x2C, %si
    mov     $0x716C, %bx
    call    show_contents
    mov     $0x714F, %ax
    mov     search, %bx
    mov     $1, %si
    push    %ds
    pop     %es
    mov     $finddata, %di
    stc
    int     $0x21
    jnc     long_entry
    mov     $0x71A1, %ax
    mov     search, %bx
    int     $0x21
    jmp     done

none:
    mov     $nothing, %dx
    mov     $0x09, %ah
    int     $0x21

done:
    mov     exit_code, %al
    cmpb    $0, found_any
    jne     leave
    mov     $1, %al
leave:
    mov     $0x4C, %ah
    int     $0x21

// Writes the ASCIZ text at SI, its bytes as they are.
say_asciz:
    lodsb
    test    %al, %al
    jz      said
    mov     %al, %dl
    mov     $0x02, %ah
    int     $0x21
    jmp     say_asciz
said:
    ret

// Ends the entry's line: " <DIR>" when AL's attributes have 10h, else ": " and the first line of the file named at SI,
// opened with the function in BX (3D00h or 716Ch), the pattern's directory before the name.
show_contents:
    test    $0x10, %al
    jz      a_file
    mov     $is_directory, %dx
    mov     $0x09, %ah
    int     $0x21
    ret
a_file:
    push    %si
    mov     $pattern, %si
    mov     $path, %di
copy_directory:
    cmp     directory_end, %si
    je      copy_name
    movsb
    jmp     copy_directory
copy_name:
    pop     %si
copy_name_byte:
    lodsb
    stosb
    test    %al, %al
    jnz     copy_name_byte

    cmp     $0x716C, %bx
    je      open_long
    mov     $0x3D00, %ax
    mov     $path, %dx
    int     $0x21
    jmp     opened
open_long:
    mov     $0x716C, %ax
    xor     %bx, %bx                   // Read only.
    xor     %cx, %cx
    mov     $1, %dx                    // Open an existing file.
    mov     $path, %si
    int     $0x21
opened:
    jc      cannot_open
    mov     %ax, %bx
    mov     $0x3F, %ah
    mov     $40, %cx
    mov     $contents, %dx
    int     $0x21
    jc      close
    mov     %ax, %cx
    mov     $separator, %dx
    push    %cx
    mov     $0x09, %ah
    int     $0x21
    pop     %cx
    mov     $contents, %si
contents_byte:
    jcxz    close
    lodsb
    dec     %cx
    cmp     $0x0D, %al
    je      close
    cmp     $0x0A, %al
    je      close
    mov     %al, %dl
    mov     $0x02, %ah
    int     $0x21
    jmp     contents_byte
close:
    mov     $0x3E, %ah
    int     $0x21
    mov     $line_end, %dx
    mov     $0x09, %ah
    int     $0x21
    ret
cannot_open:
    movb    $2, exit_code
    mov     $not_opened, %dx
    mov     $0x09, %ah
    int     $0x21
    ret

nothing:        .ascii "No entries found\r\n$"
is_directory:   .ascii " <DIR>\r\n$"
separator:      .ascii ": $"
line_end:       .ascii "\r\n$"
not_opened:     .ascii ": cannot be opened\r\n$"
long_names:     .byte 0
found_any:      .byte 0
exit_code:      .byte 0
search:         .word 0
directory_end:  .word 0

pattern:        .space 128
path:           .space 400
contents:       .space 40
dta:            .space 128
finddata:       .space 320
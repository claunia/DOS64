; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
;
; This file is part of DOS64.
; Copyright (c) 2026 Natalia Portillo.
;
; Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
; <https://llvm.org/LICENSE.txt> for the license and its exceptions.
;
; DOS64's API for programs written in assembly with NASM (D265): <dos64/syscalls.h>'s constants and structures, from
; dos64/syscalls.inc, and macros for a program's entry, its system calls and its end.
;
; A program that does without the C library starts at dos64_start, which dos64_entry declares with the program's
; header. The process info block, dos64_pib, is in RCX there; RSP is as a function's after a call with the Microsoft
; x64 convention, 8 bytes below a multiple of 16 with 32 bytes of shadow space above, but nothing returns from it: the
; program ends with dos64_exit. It is assembled with NASM -f win64 and linked with CLANG -nostdlib, which keeps the
; entry point and leaves the C library out:
;
;   nasm -f win64 HELLOASM.ASM -o HELLOASM.OBJ
;   clang -nostdlib HELLOASM.OBJ -o HELLOASM.EXE
;
; A system call takes its number in RAX and up to six arguments in RDI, RSI, RDX, R10, R8 and R9, and gives its result
; in RAX: a negative one is an error, DOS64_E_* negated. RCX and R11 are lost; every other register is kept. A program
; that calls libdos64's or the C library's functions instead, linked without -nostdlib and starting at main, calls them
; with the Microsoft x64 convention.

%ifndef DOS64_INC
%define DOS64_INC

%include "dos64/syscalls.inc"

; dos64_entry: the program's header, which the C library's start-up code gives a C program, in its .dos64 section, and
; its entry point, dos64_start, made global and placed in .text. DOS64 runs only programs with the header: Windows'
; programs are PE32+ files too.
%macro dos64_entry 0
        section .dos64 rdata align=8
        db      DOS64_PROGRAM_MAGIC
        dw      DOS64_ABI_MAJOR, DOS64_ABI_MINOR
        dd      0
        dq      0, 0

        section .text
        global  dos64_start
dos64_start:
%endmacro

; dos64_call number [, a [, b [, c [, d [, e [, f]]]]]]: makes a system call. Each argument is moved to its register
; unless it is that register already, in their order, so a register given as an argument must not be one an earlier
; argument's register overwrites: give an address with LEA in the register beforehand.
%macro dos64_call 1-7
%if %0 >= 2
%ifnidni %2, rdi
        mov     rdi, %2
%endif
%endif
%if %0 >= 3
%ifnidni %3, rsi
        mov     rsi, %3
%endif
%endif
%if %0 >= 4
%ifnidni %4, rdx
        mov     rdx, %4
%endif
%endif
%if %0 >= 5
%ifnidni %5, r10
        mov     r10, %5
%endif
%endif
%if %0 >= 6
%ifnidni %6, r8
        mov     r8, %6
%endif
%endif
%if %0 >= 7
%ifnidni %7, r9
        mov     r9, %7
%endif
%endif
%ifnidni %1, rax
        mov     rax, %1
%endif
        syscall
%endmacro

; dos64_exit [code]: ends the program with an exit code, 0 when none is given.
%macro dos64_exit 0-1 0
        dos64_call DOS64_SYS_EXIT, %1
%endmacro

%endif
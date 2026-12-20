; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
;
; This file is part of DOS64.
; Copyright (c) 2026 Natalia Portillo.
;
; Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
; <https://llvm.org/LICENSE.txt> for the license and its exceptions.
;
; The assembly sample (D265): a program in x86-64 assembly for NASM that calls DOS64 itself, without the C library.
; It writes its greeting and the command line it was given to standard output, then ends. NASM -f win64 HELLOASM.ASM
; makes HELLOASM.OBJ, and CLANG -nostdlib HELLOASM.OBJ -o HELLOASM.EXE links it.

        default rel

%include "dos64/dos64.inc"

        section .text

        dos64_entry
        mov     rbx, rcx                ; The process info block: RBX is kept across system calls.

        lea     rsi, [greeting]
        dos64_call DOS64_SYS_WRITE, DOS64_STDOUT, rsi, greeting_length

        ; The command line, as the PIB gives it: a string ending with a zero byte, whose length is counted here.
        lea     rsi, [arguments]
        dos64_call DOS64_SYS_WRITE, DOS64_STDOUT, rsi, arguments_length

        mov     rsi, [rbx + dos64_pib.command_line]
        xor     edx, edx
.count: cmp     byte [rsi + rdx], 0
        je      .counted
        inc     rdx
        jmp     .count
.counted:
        dos64_call DOS64_SYS_WRITE, DOS64_STDOUT, rsi, rdx

        lea     rsi, [line_end]
        dos64_call DOS64_SYS_WRITE, DOS64_STDOUT, rsi, 2

        dos64_exit 0

        section .rdata

greeting:
        db      "Hello from x86-64 assembly on DOS64!", 13, 10
greeting_length equ $ - greeting

arguments:
        db      "Command line: "
arguments_length equ $ - arguments

line_end:
        db      13, 10
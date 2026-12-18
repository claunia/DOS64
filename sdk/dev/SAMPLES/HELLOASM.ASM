; SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
;
; This file is part of DOS64.
; Copyright (c) 2026 Natalia Portillo.
;
; Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
; <https://llvm.org/LICENSE.txt> for the license and its exceptions.
;
; The assembly sample: main, in NASM's syntax, calls the C library with the Microsoft x64 convention DOS64's programs
; use. NASM -f win64 HELLOASM.ASM makes HELLOASM.OBJ, which CLANG HELLOASM.OBJ -o HELLOASM.EXE links with the C
; library; MAKE HELLOASM.EXE does both.

        default rel
        global  main
        extern  puts
        extern  printf

        section .text

; int main(int argc, char **argv)
main:
        push    rbx
        sub     rsp, 32                 ; The callees' shadow space; with RBX pushed, RSP is aligned to 16 bytes.
        mov     ebx, ecx                ; argc

        lea     rcx, [greeting]
        call    puts

        lea     rcx, [count]
        mov     edx, ebx
        call    printf

        xor     eax, eax
        add     rsp, 32
        pop     rbx
        ret

        section .rdata

greeting:
        db      "Hello from NASM on DOS64!", 0
count:
        db      "main was given %d arguments, its name included.", 10, 0
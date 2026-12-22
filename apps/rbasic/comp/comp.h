// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file comp.h
 * @brief RBASIC's compiler: a checked program's IR turned into x86-64 code, and an executable made of it and the
 *        runtime, RBRT.OVL (D319, D331).
 *
 * rbx_compile() translates the IR (ir/ir.h) of a checked program into a program section: the machine code of every
 * procedure, the IR the runtime reads the slots, the statements and the runtime functions' arguments from, the
 * offset of each instruction's code, and the names that a run-time error's message gives. rbx_make_exe() copies
 * RBRT.OVL and adds that section to it; rbx_make_exe_file() does it all from files, for RBASIC's command line and
 * the IDE's Make EXE File. The code calls the runtime only through the table it is given at its entry (comp/crt.h).
 */

#ifndef RBASIC_COMP_COMP_H
#define RBASIC_COMP_COMP_H

#include "front/program.h"
#include "ir/ir.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /** What a program is compiled with: QuickBASIC's options that apply. */
    typedef struct
    {
        /**
         * /D: overflow of INTEGER and LONG arithmetic and subscripts out of range are errors, and Ctrl+Break stops the
         * program at any statement. Without it they are not checked, as in QuickBASIC's programs without /D.
         */
        bool checks;
        /** A call of the runtime at every statement, which counts them: for tests that stop a program that loops. */
        bool count;
        /** /MBF: the program's MKS$, MKD$, CVS and CVD use Microsoft Binary Format, as the runtime is told. */
        bool mbf;
    } rbx_options;

    /**
     * Compiles @p ir, checked from @p src, into a program section from malloc() in @p section, @p size bytes. @p name
     * is the source file's name, which run-time errors give. False if out of memory.
     */
    bool rbx_compile(const rbir_program *ir, const rbf_program *src, const char *name, const rbx_options *options,
                     uint8_t **section, size_t *size);

    /**
     * Makes an executable: @p runtime, the bytes of RBRT.OVL, with @p section added after its last section. The image
     * from malloc() in @p exe, @p exe_size bytes. False if RBRT.OVL is not one it can add to, or out of memory.
     */
    bool rbx_make_exe(const uint8_t *runtime, size_t runtime_size, const uint8_t *section, size_t size, uint8_t **exe,
                      size_t *exe_size);

    /** Why rbx_make_exe_file() failed. */
    typedef enum
    {
        RBX_MADE,          ///< The executable was written.
        RBX_NO_MEMORY,     ///< Out of memory.
        RBX_NO_RUNTIME,    ///< RBRT.OVL could not be read.
        RBX_BAD_RUNTIME,   ///< RBRT.OVL is not RBASIC's runtime, or already holds a program.
        RBX_CANNOT_WRITE,  ///< The executable could not be written.
    } rbx_result;

    /**
     * Make EXE File: compiles @p ir, checked from @p src, whose source file is @p name, and writes the executable to
     * @p exe_path, a copy of the runtime at @p runtime_path with the program in it. The IDE calls this, as RBASIC's
     * /EXE switch does.
     */
    rbx_result rbx_make_exe_file(const rbir_program *ir, const rbf_program *src, const char *name,
                                 const rbx_options *options, const char *runtime_path, const char *exe_path);

    /** Words for a result of rbx_make_exe_file(). */
    const char *rbx_result_text(rbx_result result);

#ifdef __cplusplus
}
#endif

#endif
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
 * @file errors.h
 * @brief QBasic's run-time error numbers and their messages, which every part of RBASIC reports (D321).
 *
 * The numbers are those ERR returns and ERROR raises. The messages are what QBasic 1.1 shows for each number, read
 * from its screen for every number from 0 to 255 (`ERROR n`): a number with no message of its own shows "Unprintable
 * error", and ERROR with a number outside 1 to 255 raises Illegal function call instead.
 *
 * Every function of the runtime that can fail returns one of these numbers, RB_OK (0) when it did not fail; none
 * jumps out of the runtime, so the interpreter can go to an ON ERROR handler and compiled code can do the same.
 */

#ifndef RBASIC_COMMON_ERRORS_H
#define RBASIC_COMMON_ERRORS_H

#ifdef __cplusplus
extern "C"
{
#endif

    /** QBasic's run-time error numbers. */
    typedef enum
    {
        RB_OK                          = 0,   ///< No error.
        RB_ERR_NEXT_WITHOUT_FOR        = 1,   ///< NEXT without FOR.
        RB_ERR_SYNTAX                  = 2,   ///< Syntax error.
        RB_ERR_RETURN_WITHOUT_GOSUB    = 3,   ///< RETURN without GOSUB.
        RB_ERR_OUT_OF_DATA             = 4,   ///< Out of DATA.
        RB_ERR_ILLEGAL_FUNCTION_CALL   = 5,   ///< Illegal function call.
        RB_ERR_OVERFLOW                = 6,   ///< Overflow.
        RB_ERR_OUT_OF_MEMORY           = 7,   ///< Out of memory.
        RB_ERR_LABEL_NOT_DEFINED       = 8,   ///< Label not defined.
        RB_ERR_SUBSCRIPT_OUT_OF_RANGE  = 9,   ///< Subscript out of range.
        RB_ERR_DUPLICATE_DEFINITION    = 10,  ///< Duplicate definition.
        RB_ERR_DIVISION_BY_ZERO        = 11,  ///< Division by zero.
        RB_ERR_ILLEGAL_IN_DIRECT_MODE  = 12,  ///< Illegal in direct mode.
        RB_ERR_TYPE_MISMATCH           = 13,  ///< Type mismatch.
        RB_ERR_OUT_OF_STRING_SPACE     = 14,  ///< Out of string space.
        RB_ERR_STRING_TOO_COMPLEX      = 16,  ///< String formula too complex.
        RB_ERR_CANNOT_CONTINUE         = 17,  ///< Cannot continue.
        RB_ERR_FUNCTION_NOT_DEFINED    = 18,  ///< Function not defined.
        RB_ERR_NO_RESUME               = 19,  ///< No RESUME.
        RB_ERR_RESUME_WITHOUT_ERROR    = 20,  ///< RESUME without error.
        RB_ERR_DEVICE_TIMEOUT          = 24,  ///< Device timeout.
        RB_ERR_DEVICE_FAULT            = 25,  ///< Device fault.
        RB_ERR_FOR_WITHOUT_NEXT        = 26,  ///< FOR without NEXT.
        RB_ERR_OUT_OF_PAPER            = 27,  ///< Out of paper.
        RB_ERR_WHILE_WITHOUT_WEND      = 29,  ///< WHILE without WEND.
        RB_ERR_WEND_WITHOUT_WHILE      = 30,  ///< WEND without WHILE.
        RB_ERR_DUPLICATE_LABEL         = 33,  ///< Duplicate label.
        RB_ERR_SUBPROGRAM_NOT_DEFINED  = 35,  ///< Subprogram not defined.
        RB_ERR_ARGUMENT_COUNT          = 37,  ///< Argument-count mismatch.
        RB_ERR_ARRAY_NOT_DEFINED       = 38,  ///< Array not defined.
        RB_ERR_CASE_ELSE_EXPECTED      = 39,  ///< CASE ELSE expected.
        RB_ERR_VARIABLE_REQUIRED       = 40,  ///< Variable required.
        RB_ERR_FIELD_OVERFLOW          = 50,  ///< FIELD overflow.
        RB_ERR_INTERNAL                = 51,  ///< Internal error.
        RB_ERR_BAD_FILE_NAME_OR_NUMBER = 52,  ///< Bad file name or number.
        RB_ERR_FILE_NOT_FOUND          = 53,  ///< File not found.
        RB_ERR_BAD_FILE_MODE           = 54,  ///< Bad file mode.
        RB_ERR_FILE_ALREADY_OPEN       = 55,  ///< File already open.
        RB_ERR_FIELD_STATEMENT_ACTIVE  = 56,  ///< FIELD statement active.
        RB_ERR_DEVICE_IO               = 57,  ///< Device I/O error.
        RB_ERR_FILE_ALREADY_EXISTS     = 58,  ///< File already exists.
        RB_ERR_BAD_RECORD_LENGTH       = 59,  ///< Bad record length.
        RB_ERR_DISK_FULL               = 61,  ///< Disk full.
        RB_ERR_INPUT_PAST_END          = 62,  ///< Input past end of file.
        RB_ERR_BAD_RECORD_NUMBER       = 63,  ///< Bad record number.
        RB_ERR_BAD_FILE_NAME           = 64,  ///< Bad file name.
        RB_ERR_TOO_MANY_FILES          = 67,  ///< Too many files.
        RB_ERR_DEVICE_UNAVAILABLE      = 68,  ///< Device unavailable.
        RB_ERR_COMM_BUFFER_OVERFLOW    = 69,  ///< Communication-buffer overflow.
        RB_ERR_PERMISSION_DENIED       = 70,  ///< Permission denied.
        RB_ERR_DISK_NOT_READY          = 71,  ///< Disk not ready.
        RB_ERR_DISK_MEDIA              = 72,  ///< Disk-media error.
        RB_ERR_ADVANCED_FEATURE        = 73,  ///< Advanced feature unavailable.
        RB_ERR_RENAME_ACROSS_DISKS     = 74,  ///< Rename across disks.
        RB_ERR_PATH_FILE_ACCESS        = 75,  ///< Path/File access error.
        RB_ERR_PATH_NOT_FOUND          = 76,  ///< Path not found.
    } rb_error;

    /**
     * The message QBasic shows for a run-time error number: "Unprintable error" for a number from 1 to 255 without a
     * message of its own, and for any other number.
     */
    const char *rb_error_message(int number);

    /**
     * What ERROR n raises: n itself when it is from 1 to 255, Illegal function call otherwise, as QBasic does (a
     * number that is not an INTEGER is the conversion's Overflow, which the caller raises before this).
     */
    int rb_error_raised(int number);

#ifdef __cplusplus
}
#endif

#endif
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
 * @file errors.c
 * @brief QBasic's run-time error messages, by number (D321).
 */

#include "common/errors.h"

#include <stddef.h>

static const char *const messages[] = {
    [RB_ERR_NEXT_WITHOUT_FOR]        = "NEXT without FOR",
    [RB_ERR_SYNTAX]                  = "Syntax error",
    [RB_ERR_RETURN_WITHOUT_GOSUB]    = "RETURN without GOSUB",
    [RB_ERR_OUT_OF_DATA]             = "Out of DATA",
    [RB_ERR_ILLEGAL_FUNCTION_CALL]   = "Illegal function call",
    [RB_ERR_OVERFLOW]                = "Overflow",
    [RB_ERR_OUT_OF_MEMORY]           = "Out of memory",
    [RB_ERR_LABEL_NOT_DEFINED]       = "Label not defined",
    [RB_ERR_SUBSCRIPT_OUT_OF_RANGE]  = "Subscript out of range",
    [RB_ERR_DUPLICATE_DEFINITION]    = "Duplicate definition",
    [RB_ERR_DIVISION_BY_ZERO]        = "Division by zero",
    [RB_ERR_ILLEGAL_IN_DIRECT_MODE]  = "Illegal in direct mode",
    [RB_ERR_TYPE_MISMATCH]           = "Type mismatch",
    [RB_ERR_OUT_OF_STRING_SPACE]     = "Out of string space",
    [RB_ERR_STRING_TOO_COMPLEX]      = "String formula too complex",
    [RB_ERR_CANNOT_CONTINUE]         = "Cannot continue",
    [RB_ERR_FUNCTION_NOT_DEFINED]    = "Function not defined",
    [RB_ERR_NO_RESUME]               = "No RESUME",
    [RB_ERR_RESUME_WITHOUT_ERROR]    = "RESUME without error",
    [RB_ERR_DEVICE_TIMEOUT]          = "Device timeout",
    [RB_ERR_DEVICE_FAULT]            = "Device fault",
    [RB_ERR_FOR_WITHOUT_NEXT]        = "FOR without NEXT",
    [RB_ERR_OUT_OF_PAPER]            = "Out of paper",
    [RB_ERR_WHILE_WITHOUT_WEND]      = "WHILE without WEND",
    [RB_ERR_WEND_WITHOUT_WHILE]      = "WEND without WHILE",
    [RB_ERR_DUPLICATE_LABEL]         = "Duplicate label",
    [RB_ERR_SUBPROGRAM_NOT_DEFINED]  = "Subprogram not defined",
    [RB_ERR_ARGUMENT_COUNT]          = "Argument-count mismatch",
    [RB_ERR_ARRAY_NOT_DEFINED]       = "Array not defined",
    [RB_ERR_CASE_ELSE_EXPECTED]      = "CASE ELSE expected",
    [RB_ERR_VARIABLE_REQUIRED]       = "Variable required",
    [RB_ERR_FIELD_OVERFLOW]          = "FIELD overflow",
    [RB_ERR_INTERNAL]                = "Internal error",
    [RB_ERR_BAD_FILE_NAME_OR_NUMBER] = "Bad file name or number",
    [RB_ERR_FILE_NOT_FOUND]          = "File not found",
    [RB_ERR_BAD_FILE_MODE]           = "Bad file mode",
    [RB_ERR_FILE_ALREADY_OPEN]       = "File already open",
    [RB_ERR_FIELD_STATEMENT_ACTIVE]  = "FIELD statement active",
    [RB_ERR_DEVICE_IO]               = "Device I/O error",
    [RB_ERR_FILE_ALREADY_EXISTS]     = "File already exists",
    [RB_ERR_BAD_RECORD_LENGTH]       = "Bad record length",
    [RB_ERR_DISK_FULL]               = "Disk full",
    [RB_ERR_INPUT_PAST_END]          = "Input past end of file",
    [RB_ERR_BAD_RECORD_NUMBER]       = "Bad record number",
    [RB_ERR_BAD_FILE_NAME]           = "Bad file name",
    [RB_ERR_TOO_MANY_FILES]          = "Too many files",
    [RB_ERR_DEVICE_UNAVAILABLE]      = "Device unavailable",
    [RB_ERR_COMM_BUFFER_OVERFLOW]    = "Communication-buffer overflow",
    [RB_ERR_PERMISSION_DENIED]       = "Permission denied",
    [RB_ERR_DISK_NOT_READY]          = "Disk not ready",
    [RB_ERR_DISK_MEDIA]              = "Disk-media error",
    [RB_ERR_ADVANCED_FEATURE]        = "Advanced feature unavailable",
    [RB_ERR_RENAME_ACROSS_DISKS]     = "Rename across disks",
    [RB_ERR_PATH_FILE_ACCESS]        = "Path/File access error",
    [RB_ERR_PATH_NOT_FOUND]          = "Path not found",
};

const char *rb_error_message(int number)
{
    if(number > 0 && (size_t)number < sizeof(messages) / sizeof(messages[0]) && messages[number] != NULL)
        return messages[number];
    return "Unprintable error";
}

int rb_error_raised(int number)
{
    if(number < 1 || number > 255) return RB_ERR_ILLEGAL_FUNCTION_CALL;
    return number;
}
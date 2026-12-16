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
 * @file internal.h
 * @brief Declarations shared by the parts of the AML interpreter.
 */

#ifndef DOS64_ACPI_INTERNAL_H
#define DOS64_ACPI_INTERNAL_H

#include <acpi/aml.h>

/// Deepest nesting of method calls, and of expressions within one method; both use the C stack.
#define AML_MAX_CALLS 32
#define AML_MAX_NEST  64

struct aml_namespace
{
    aml_host host;
    aml_node root;
    uint8_t  int_bytes;  ///< 4 or 8: integers are 32 bits wide when the DSDT's revision is below 2.
    bool     have_dsdt;
    uint32_t calls;  ///< Method calls in progress.
};

/** All the bits of an integer, Ones. */
static inline uint64_t aml_ones(const aml_namespace *ns) { return ns->int_bytes == 8 ? ~0ULL : 0xFFFFFFFFULL; }

void *aml_alloc(aml_namespace *ns, size_t size);
void  aml_free(aml_namespace *ns, void *pointer);
void  aml_log(aml_namespace *ns, const char *format, ...) __attribute__((format(printf, 2, 3)));

aml_object *aml_new(aml_namespace *ns, uint8_t type);
aml_object *aml_new_string(aml_namespace *ns, const char *text, uint32_t length);
aml_object *aml_new_buffer(aml_namespace *ns, const uint8_t *data, uint32_t length);
aml_object *aml_new_package(aml_namespace *ns, uint32_t count);

/** A copy that can be changed without changing @p object: strings, buffers and packages are duplicated. */
aml_object *aml_copy(aml_namespace *ns, aml_object *object);

/**
 * The data an object stands for: what a reference points to and the value a field or buffer field holds, read now.
 * Other objects are returned as they are. Returns a new reference, or NULL on failure.
 */
aml_object *aml_value(aml_namespace *ns, aml_object *object);

/// String conversions.
#define AML_CONVERT_IMPLICIT 0  ///< Integers in hex, buffers as "12 34".
#define AML_CONVERT_HEX      1  ///< ToHexString(): buffers as "0x12,0x34".
#define AML_CONVERT_DECIMAL  2  ///< ToDecimalString().

bool        aml_get_integer(aml_namespace *ns, aml_object *object, uint64_t *value);
aml_object *aml_get_buffer(aml_namespace *ns, aml_object *object);
aml_object *aml_get_string(aml_namespace *ns, aml_object *object, int mode);

/** Parses a string as ToInteger() does: "0x" then hex digits, or decimal digits; implicitly, hex digits. */
uint64_t aml_parse_integer(const char *text, bool explicit_conversion);

/// Namespace nodes.
aml_node *aml_node_child(const aml_node *parent, uint32_t name);
aml_node *aml_node_add(aml_namespace *ns, aml_node *parent, uint32_t name);
void      aml_node_delete(aml_namespace *ns, aml_node *node);
aml_node *aml_node_target(aml_node *node);  ///< Follows aliases.

/** The object type of a node, AML_UNINITIALIZED for plain scopes. */
uint8_t aml_node_type(aml_node *node);

/** Runs a method with arguments, or returns the object of any other node (reading fields). */
int aml_invoke(aml_namespace *ns, aml_node *node, aml_object **args, uint32_t count, aml_object **result);

/// Fields and buffer fields.
bool aml_field_read(aml_namespace *ns, aml_object *field, aml_object **out);
bool aml_field_write(aml_namespace *ns, aml_object *field, aml_object *value);
bool aml_buffer_field_read(aml_namespace *ns, aml_object *field, aml_object **out);
bool aml_buffer_field_write(aml_namespace *ns, aml_object *field, aml_object *value);

/** Creates the predefined scopes and objects of an empty namespace. */
void aml_install_predefined(aml_namespace *ns);

#endif
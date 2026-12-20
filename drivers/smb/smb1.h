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
 * @file smb1.h
 * @brief The SMB1 half of the SMB client, which smb2.c's functions hand a connection to when it negotiated SMB1.
 */

#ifndef DOS64_SMB_SMB1_H
#define DOS64_SMB_SMB1_H

#include "smb2.h"

/**
 * Sends SMB1's NEGOTIATE with NT LM 0.12 and SMB2's wildcard: a server that speaks SMB2 answers in SMB2, and
 * @p smb2 says so, the client then to negotiate SMB2 as message 1; one that speaks only SMB1 picks NT LM 0.12.
 */
smb_status smb1_negotiate(smb_client *client, bool *smb2);

smb_status smb1_session_setup(smb_client *client, const char *user, const char *domain, const char *password,
                              const char *workstation);
void       smb1_disconnect(smb_client *client);
smb_status smb1_tree_connect(smb_client *client, const char *unc, uint8_t kind, uint32_t *tree);
void       smb1_tree_disconnect(smb_client *client, uint32_t tree);
smb_status smb1_create(smb_client *client, uint32_t tree, const char *path, uint32_t access, uint32_t share,
                       uint32_t attributes, uint32_t disposition, uint32_t options, smb_fid *fid, smb_file_info *info);
smb_status smb1_lock(smb_client *client, uint32_t tree, smb_fid fid, uint64_t start, uint64_t length, bool lock);
smb_status smb1_close(smb_client *client, uint32_t tree, smb_fid fid);
smb_status smb1_read(smb_client *client, uint32_t tree, smb_fid fid, uint64_t offset, void *buffer, size_t length,
                     size_t *done);
smb_status smb1_write(smb_client *client, uint32_t tree, smb_fid fid, uint64_t offset, const void *buffer,
                      size_t length, size_t *done);
smb_status smb1_flush(smb_client *client, uint32_t tree, smb_fid fid);
smb_status smb1_list(smb_client *client, uint32_t tree, smb_fid fid, const char *pattern, smb_entry_visitor visit,
                     void *context);
smb_status smb1_query(smb_client *client, uint32_t tree, smb_fid fid, smb_file_info *info);
smb_status smb1_set_basic(smb_client *client, uint32_t tree, smb_fid fid, uint64_t created, uint64_t accessed,
                          uint64_t written, uint32_t attributes);
smb_status smb1_set_size(smb_client *client, uint32_t tree, smb_fid fid, uint64_t size);
smb_status smb1_rename(smb_client *client, uint32_t tree, smb_fid fid, const char *path, bool replace);
smb_status smb1_set_delete(smb_client *client, uint32_t tree, smb_fid fid);
smb_status smb1_fs_query(smb_client *client, uint32_t tree, smb_fs_info *info);

#endif
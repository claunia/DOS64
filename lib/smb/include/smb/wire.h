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
 * @file wire.h
 * @brief SMB2's numbers on the wire (MS-SMB2, MS-FSCC, MS-ERREF), which SMB.SYS's client and SERVER.EXE share.
 */

#ifndef DOS64_SMB_WIRE_H
#define DOS64_SMB_WIRE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef uint32_t smb_status;  ///< An NTSTATUS.

#define SMB_STATUS_SUCCESS                  0x00000000u
#define SMB_STATUS_PENDING                  0x00000103u
#define SMB_STATUS_NO_MORE_FILES            0x80000006u
#define SMB_STATUS_INVALID_PARAMETER        0xC000000Du
#define SMB_STATUS_NO_SUCH_FILE             0xC000000Fu
#define SMB_STATUS_END_OF_FILE              0xC0000011u
#define SMB_STATUS_MORE_PROCESSING_REQUIRED 0xC0000016u
#define SMB_STATUS_ACCESS_DENIED            0xC0000022u
#define SMB_STATUS_OBJECT_NAME_INVALID      0xC0000033u
#define SMB_STATUS_OBJECT_NAME_NOT_FOUND    0xC0000034u
#define SMB_STATUS_OBJECT_NAME_COLLISION    0xC0000035u
#define SMB_STATUS_OBJECT_PATH_NOT_FOUND    0xC000003Au
#define SMB_STATUS_SHARING_VIOLATION        0xC0000043u
#define SMB_STATUS_DELETE_PENDING           0xC0000056u
#define SMB_STATUS_LOGON_FAILURE            0xC000006Du
#define SMB_STATUS_DISK_FULL                0xC000007Fu
#define SMB_STATUS_FILE_IS_A_DIRECTORY      0xC00000BAu
#define SMB_STATUS_NOT_SUPPORTED            0xC00000BBu
#define SMB_STATUS_BAD_NETWORK_NAME         0xC00000CCu
#define SMB_STATUS_DIRECTORY_NOT_EMPTY      0xC0000101u
#define SMB_STATUS_NOT_A_DIRECTORY          0xC0000103u
#define SMB_STATUS_NETWORK_NAME_DELETED     0xC00000C9u
#define SMB_STATUS_USER_SESSION_DELETED     0xC0000203u
#define SMB_STATUS_CONNECTION_FAILED        0xC000023Cu  ///< Also what the transport failing gives.

/// Windows' file attributes.
#define SMB_ATTR_READONLY  0x00000001u
#define SMB_ATTR_HIDDEN    0x00000002u
#define SMB_ATTR_SYSTEM    0x00000004u
#define SMB_ATTR_DIRECTORY 0x00000010u
#define SMB_ATTR_ARCHIVE   0x00000020u
#define SMB_ATTR_NORMAL    0x00000080u

/// CREATE's dispositions.
#define SMB_FILE_OPEN         1
#define SMB_FILE_CREATE       2
#define SMB_FILE_OPEN_IF      3
#define SMB_FILE_OVERWRITE_IF 5

/// CREATE's options.
#define SMB_FILE_DIRECTORY_FILE     0x00000001u
#define SMB_FILE_NON_DIRECTORY_FILE 0x00000040u
#define SMB_FILE_DELETE_ON_CLOSE    0x00001000u

/// Access masks.
#define SMB_ACCESS_READ       0x00120089u  ///< FILE_GENERIC_READ.
#define SMB_ACCESS_WRITE      0x00120116u  ///< FILE_GENERIC_WRITE.
#define SMB_ACCESS_DELETE     0x00010000u
#define SMB_ACCESS_ATTRIBUTES 0x00000180u  ///< FILE_READ_ATTRIBUTES and FILE_WRITE_ATTRIBUTES.

/// SMB2's commands.
#define SMB2_NEGOTIATE       0x0000
#define SMB2_SESSION_SETUP   0x0001
#define SMB2_LOGOFF          0x0002
#define SMB2_TREE_CONNECT    0x0003
#define SMB2_TREE_DISCONNECT 0x0004
#define SMB2_CREATE          0x0005
#define SMB2_CLOSE           0x0006
#define SMB2_FLUSH           0x0007
#define SMB2_READ            0x0008
#define SMB2_WRITE           0x0009
#define SMB2_LOCK            0x000A
#define SMB2_IOCTL           0x000B
#define SMB2_CANCEL          0x000C
#define SMB2_ECHO            0x000D
#define SMB2_QUERY_DIRECTORY 0x000E
#define SMB2_CHANGE_NOTIFY   0x000F
#define SMB2_QUERY_INFO      0x0010
#define SMB2_SET_INFO        0x0011
#define SMB2_OPLOCK_BREAK    0x0012

/// The header's flags.
#define SMB2_FLAGS_RESPONSE   0x00000001u
#define SMB2_FLAGS_ASYNC      0x00000002u
#define SMB2_FLAGS_RELATED    0x00000004u
#define SMB2_FLAGS_SIGNED     0x00000008u
#define SMB2_HEADER_SIZE      64
#define SMB2_SIGNATURE_OFFSET 48
#define SMB2_TRANSFORM_SIZE   52

/// Dialects.
#define SMB2_DIALECT_202 0x0202
#define SMB2_DIALECT_210 0x0210
#define SMB2_DIALECT_300 0x0300
#define SMB2_DIALECT_302 0x0302
#define SMB2_DIALECT_311 0x0311
#define SMB2_DIALECT_ANY 0x02FF  ///< The wildcard answer to SMB1's NEGOTIATE.

/// NEGOTIATE's security modes and capabilities.
#define SMB2_SIGNING_ENABLED  0x0001
#define SMB2_SIGNING_REQUIRED 0x0002
#define SMB2_CAP_DFS          0x00000001u
#define SMB2_CAP_LEASING      0x00000002u
#define SMB2_CAP_LARGE_MTU    0x00000004u
#define SMB2_CAP_ENCRYPTION   0x00000040u

/// SMB 3.1.1's negotiate contexts.
#define SMB2_PREAUTH_INTEGRITY_CAPABILITIES 0x0001
#define SMB2_ENCRYPTION_CAPABILITIES        0x0002
#define SMB2_PREAUTH_SHA512                 0x0001
#define SMB2_CIPHER_AES128_CCM              0x0001
#define SMB2_CIPHER_AES128_GCM              0x0002

/// SESSION_SETUP's and TREE_CONNECT's flags.
#define SMB2_SESSION_FLAG_IS_GUEST     0x0001
#define SMB2_SESSION_FLAG_ENCRYPT_DATA 0x0004
#define SMB2_SHARE_TYPE_DISK           0x01
#define SMB2_SHARE_TYPE_PIPE           0x02
#define SMB2_SHAREFLAG_ENCRYPT_DATA    0x00008000u

/// QUERY_INFO's and SET_INFO's kinds, and their classes (MS-FSCC 2.4 and 2.5).
#define SMB2_INFO_FILE                     1
#define SMB2_INFO_FILESYSTEM               2
#define SMB2_INFO_SECURITY                 3
#define SMB2_FILE_DIRECTORY_INFORMATION    1
#define SMB2_FILE_FULL_DIRECTORY_INFO      2
#define SMB2_FILE_BOTH_DIRECTORY_INFO      3
#define SMB2_FILE_BASIC_INFORMATION        4
#define SMB2_FILE_STANDARD_INFORMATION     5
#define SMB2_FILE_INTERNAL_INFORMATION     6
#define SMB2_FILE_EA_INFORMATION           7
#define SMB2_FILE_ACCESS_INFORMATION       8
#define SMB2_FILE_NAME_INFORMATION         9
#define SMB2_FILE_RENAME_INFORMATION       10
#define SMB2_FILE_NAMES_INFORMATION        12
#define SMB2_FILE_DISPOSITION_INFORMATION  13
#define SMB2_FILE_POSITION_INFORMATION     14
#define SMB2_FILE_MODE_INFORMATION         16
#define SMB2_FILE_ALIGNMENT_INFORMATION    17
#define SMB2_FILE_ALL_INFORMATION          18
#define SMB2_FILE_ALLOCATION_INFORMATION   19
#define SMB2_FILE_END_OF_FILE_INFORMATION  20
#define SMB2_FILE_ALTERNATE_NAME_INFO      21
#define SMB2_FILE_STREAM_INFORMATION       22
#define SMB2_FILE_COMPRESSION_INFORMATION  28
#define SMB2_FILE_NETWORK_OPEN_INFORMATION 34
#define SMB2_FILE_ATTRIBUTE_TAG_INFO       35
#define SMB2_FILE_ID_BOTH_DIRECTORY_INFO   37
#define SMB2_FILE_ID_FULL_DIRECTORY_INFO   38
#define SMB2_FILE_DISPOSITION_INFO_EX      64
#define SMB2_FS_VOLUME_INFORMATION         1
#define SMB2_FS_SIZE_INFORMATION           3
#define SMB2_FS_DEVICE_INFORMATION         4
#define SMB2_FS_ATTRIBUTE_INFORMATION      5
#define SMB2_FS_FULL_SIZE_INFORMATION      7
#define SMB2_FS_SECTOR_SIZE_INFORMATION    11

/// More statuses a server answers with.
#define SMB_STATUS_BUFFER_OVERFLOW        0x80000005u
#define SMB_STATUS_NOT_IMPLEMENTED        0xC0000002u
#define SMB_STATUS_INVALID_INFO_CLASS     0xC0000003u
#define SMB_STATUS_INFO_LENGTH_MISMATCH   0xC0000004u
#define SMB_STATUS_INVALID_HANDLE         0xC0000008u
#define SMB_STATUS_INVALID_DEVICE_REQUEST 0xC0000010u
#define SMB_STATUS_BUFFER_TOO_SMALL       0xC0000023u
#define SMB_STATUS_FILE_CLOSED            0xC0000128u
#define SMB_STATUS_NOT_FOUND              0xC0000225u
#define SMB_STATUS_FS_DRIVER_REQUIRED     0xC000019Cu
#define SMB_STATUS_CANNOT_DELETE          0xC0000121u
#define SMB_STATUS_REQUEST_NOT_ACCEPTED   0xC00000D0u
#define SMB_STATUS_MEDIA_WRITE_PROTECTED  0xC00000A2u
#define SMB_STATUS_NO_SUCH_DEVICE         0xC000000Eu
#define SMB_STATUS_FILE_LOCK_CONFLICT     0xC0000054u  ///< Reading or writing bytes another open locked.
#define SMB_STATUS_LOCK_NOT_GRANTED       0xC0000055u
#define SMB_STATUS_RANGE_NOT_LOCKED       0xC000007Eu
#define SMB_STATUS_INSUFFICIENT_RESOURCES 0xC000009Au
#define SMB_STATUS_INVALID_LOCK_RANGE     0xC00001A1u

/// More of CREATE's dispositions and options, and actions.
#define SMB_FILE_SUPERSEDE        0
#define SMB_FILE_OVERWRITE        4
#define SMB_FILE_SUPERSEDED       0
#define SMB_FILE_OPENED           1
#define SMB_FILE_CREATED          2
#define SMB_FILE_OVERWRITTEN      3
#define SMB_FILE_READ_DATA        0x00000001u
#define SMB_FILE_WRITE_DATA       0x00000002u
#define SMB_FILE_APPEND_DATA      0x00000004u
#define SMB_FILE_EXECUTE          0x00000020u
#define SMB_FILE_WRITE_ATTRIBUTES 0x00000100u
#define SMB_FILE_MAXIMUM_ALLOWED  0x02000000u
#define SMB_GENERIC_ALL           0x10000000u
#define SMB_GENERIC_EXECUTE       0x20000000u
#define SMB_GENERIC_WRITE         0x40000000u
#define SMB_GENERIC_READ          0x80000000u

/// CREATE's ShareAccess: what other opens of the file may do.
#define SMB_FILE_SHARE_READ   0x00000001u
#define SMB_FILE_SHARE_WRITE  0x00000002u
#define SMB_FILE_SHARE_DELETE 0x00000004u

/// LOCK's elements' flags.
#define SMB2_LOCKFLAG_SHARED           0x00000001u
#define SMB2_LOCKFLAG_EXCLUSIVE        0x00000002u
#define SMB2_LOCKFLAG_UNLOCK           0x00000004u
#define SMB2_LOCKFLAG_FAIL_IMMEDIATELY 0x00000010u

#ifdef __cplusplus
}
#endif

#endif  // DOS64_SMB_WIRE_H
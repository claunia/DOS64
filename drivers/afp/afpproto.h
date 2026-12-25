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
 * @file afpproto.h
 * @brief AFP's numbers, as Apple's AFP Reference gives them: commands, result codes, the server's flags (D398).
 */

#ifndef DOS64_AFP_AFPPROTO_H
#define DOS64_AFP_AFPPROTO_H

/// Commands.
#define AFP_BYTE_RANGE_LOCK        1
#define AFP_CLOSE_VOL              2
#define AFP_CLOSE_FORK             4
#define AFP_COPY_FILE              5
#define AFP_CREATE_DIR             6
#define AFP_CREATE_FILE            7
#define AFP_DELETE                 8
#define AFP_ENUMERATE              9
#define AFP_FLUSH                  10
#define AFP_FLUSH_FORK             11
#define AFP_GET_FORK_PARMS         14
#define AFP_GET_SRVR_INFO          15
#define AFP_GET_SRVR_PARMS         16
#define AFP_GET_VOL_PARMS          17
#define AFP_LOGIN                  18
#define AFP_LOGIN_CONT             19
#define AFP_LOGOUT                 20
#define AFP_MAP_ID                 21
#define AFP_MAP_NAME               22
#define AFP_MOVE_AND_RENAME        23
#define AFP_OPEN_VOL               24
#define AFP_OPEN_DIR               25
#define AFP_OPEN_FORK              26
#define AFP_READ                   27
#define AFP_RENAME                 28
#define AFP_SET_DIR_PARMS          29
#define AFP_SET_FILE_PARMS         30
#define AFP_SET_FORK_PARMS         31
#define AFP_SET_VOL_PARMS          32
#define AFP_WRITE                  33
#define AFP_GET_FILE_DIR_PARMS     34
#define AFP_SET_FILE_DIR_PARMS     35
#define AFP_CHANGE_PASSWORD        36
#define AFP_GET_USER_INFO          37
#define AFP_GET_SRVR_MSG           38
#define AFP_BYTE_RANGE_LOCK_EXT    59
#define AFP_READ_EXT               60
#define AFP_WRITE_EXT              61
#define AFP_GET_AUTH_METHODS       62
#define AFP_LOGIN_EXT              63
#define AFP_GET_SESSION_TOKEN      64
#define AFP_DISCONNECT_OLD_SESSION 65
#define AFP_ENUMERATE_EXT          66
#define AFP_ENUMERATE_EXT2         68

/// Result codes.
#define AFP_NO_ERR               0
#define AFP_ASP_SESS_CLOSED      (-1072)
#define AFP_NO_MORE_SESSIONS     (-1068)
#define AFP_ACCESS_DENIED        (-5000)
#define AFP_AUTH_CONTINUE        (-5001)
#define AFP_BAD_UAM              (-5002)
#define AFP_BAD_VERS_NUM         (-5003)
#define AFP_BITMAP_ERR           (-5004)
#define AFP_CANT_MOVE            (-5005)
#define AFP_DENY_CONFLICT        (-5006)
#define AFP_DIR_NOT_EMPTY        (-5007)
#define AFP_DISK_FULL            (-5008)
#define AFP_EOF_ERR              (-5009)
#define AFP_FILE_BUSY            (-5010)
#define AFP_FLAT_VOL             (-5011)
#define AFP_ITEM_NOT_FOUND       (-5012)
#define AFP_LOCK_ERR             (-5013)
#define AFP_MISC_ERR             (-5014)
#define AFP_NO_MORE_LOCKS        (-5015)
#define AFP_NO_SERVER            (-5016)
#define AFP_OBJECT_EXISTS        (-5017)
#define AFP_OBJECT_NOT_FOUND     (-5018)
#define AFP_PARAM_ERR            (-5019)
#define AFP_RANGE_NOT_LOCKED     (-5020)
#define AFP_RANGE_OVERLAP        (-5021)
#define AFP_SESS_CLOSED          (-5022)
#define AFP_USER_NOT_AUTH        (-5023)
#define AFP_CALL_NOT_SUPPORTED   (-5024)
#define AFP_OBJECT_TYPE_ERR      (-5025)
#define AFP_TOO_MANY_FILES_OPEN  (-5026)
#define AFP_SERVER_GOING_DOWN    (-5027)
#define AFP_CANT_RENAME          (-5028)
#define AFP_DIR_NOT_FOUND        (-5029)
#define AFP_ICON_TYPE_ERROR      (-5030)
#define AFP_VOL_LOCKED           (-5031)
#define AFP_OBJECT_LOCKED        (-5032)
#define AFP_CONTAINS_SHARED_ERR  (-5033)
#define AFP_ID_NOT_FOUND         (-5034)
#define AFP_ID_EXISTS            (-5035)
#define AFP_DIFF_VOL_ERR         (-5036)
#define AFP_CATALOG_CHANGED      (-5037)
#define AFP_SAME_OBJECT_ERR      (-5038)
#define AFP_BAD_ID_ERR           (-5039)
#define AFP_PWD_SAME_ERR         (-5040)
#define AFP_PWD_TOO_SHORT_ERR    (-5041)
#define AFP_PWD_EXPIRED_ERR      (-5042)
#define AFP_INSIDE_SHARED_ERR    (-5043)
#define AFP_INSIDE_TRASH_ERR     (-5044)
#define AFP_PWD_NEEDS_CHANGE_ERR (-5045)
#define AFP_PWD_POLICY_ERR       (-5046)
#define AFP_DISK_QUOTA_EXCEEDED  (-5047)

/// The server's flags, in FPGetSrvrInfo's reply.
#define AFP_SRVR_COPYFILE         0x0001
#define AFP_SRVR_CHANGE_PASSWORD  0x0002
#define AFP_SRVR_NO_SAVE_PASSWORD 0x0004
#define AFP_SRVR_MESSAGES         0x0008
#define AFP_SRVR_SIGNATURE        0x0010
#define AFP_SRVR_TCP              0x0020
#define AFP_SRVR_NOTIFY           0x0040
#define AFP_SRVR_RECONNECT        0x0080
#define AFP_SRVR_DIRECTORY        0x0100
#define AFP_SRVR_UTF8_NAME        0x0200
#define AFP_SRVR_UUIDS            0x0400
#define AFP_SRVR_EXT_SLEEP        0x0800
#define AFP_SRVR_SUPER_CLIENT     0x8000

/// DSIAttention's codes (AFPUserBytes).
#define AFP_ATTENTION_SHUTDOWN       0x8000
#define AFP_ATTENTION_CRASH          0x4000
#define AFP_ATTENTION_MESSAGE        0x2000
#define AFP_ATTENTION_DONT_RECONNECT 0x1000
#define AFP_ATTENTION_MINUTES        0x0FFF

/// Name types (path types).
#define AFP_SHORT_NAME 1
#define AFP_LONG_NAME  2
#define AFP_UTF8_NAME  3

// FPGetSrvrParms' volume flags.
#define AFP_SRVR_VOLUME_HAS_CONFIG   0x01  ///< An Apple II configuration file, which AFP.IFS ignores.
#define AFP_SRVR_VOLUME_HAS_PASSWORD 0x80  ///< The volume has a password of its own (FPOpenVol's).

// Volume bitmap: the parameters FPOpenVol and FPGetVolParms give.
#define AFP_VOL_ATTRIBUTES      0x0001
#define AFP_VOL_SIGNATURE       0x0002
#define AFP_VOL_CREATE_DATE     0x0004
#define AFP_VOL_MOD_DATE        0x0008
#define AFP_VOL_BACKUP_DATE     0x0010
#define AFP_VOL_ID              0x0020
#define AFP_VOL_BYTES_FREE      0x0040
#define AFP_VOL_BYTES_TOTAL     0x0080
#define AFP_VOL_NAME            0x0100
#define AFP_VOL_EXT_BYTES_FREE  0x0200  ///< AFP 2.2 and later.
#define AFP_VOL_EXT_BYTES_TOTAL 0x0400  ///< AFP 2.2 and later.
#define AFP_VOL_BLOCK_SIZE      0x0800

// Volume attributes.
#define AFP_VOL_READ_ONLY           0x0001
#define AFP_VOL_HAS_PASSWORD        0x0002
#define AFP_VOL_SUPPORTS_FILE_IDS   0x0004
#define AFP_VOL_SUPPORTS_CAT_SEARCH 0x0008
#define AFP_VOL_BLANK_ACCESS_PRIVS  0x0010
#define AFP_VOL_SUPPORTS_UNIX_PRIVS 0x0020
#define AFP_VOL_SUPPORTS_UTF8_NAMES 0x0040
#define AFP_VOL_NO_NETWORK_USER_IDS 0x0080
#define AFP_VOL_CASE_SENSITIVE      0x1000

// Volume signatures.
#define AFP_VOL_FLAT           1
#define AFP_VOL_FIXED_DIRID    2
#define AFP_VOL_VARIABLE_DIRID 3

// File and directory bitmap.
#define AFP_FD_ATTRIBUTES          0x0001
#define AFP_FD_PARENT_DIR_ID       0x0002
#define AFP_FD_CREATE_DATE         0x0004
#define AFP_FD_MOD_DATE            0x0008
#define AFP_FD_BACKUP_DATE         0x0010
#define AFP_FD_FINDER_INFO         0x0020
#define AFP_FD_LONG_NAME           0x0040
#define AFP_FD_SHORT_NAME          0x0080
#define AFP_FD_NODE_ID             0x0100
#define AFP_FD_UTF8_NAME           0x2000  ///< AFP 3; AFP 2's ProDOS information.
#define AFP_FD_UNIX_PRIVS          0x8000  ///< AFP 3.
#define AFP_DIR_OFFSPRING_COUNT    0x0200
#define AFP_DIR_OWNER_ID           0x0400
#define AFP_DIR_GROUP_ID           0x0800
#define AFP_DIR_ACCESS_RIGHTS      0x1000
#define AFP_FILE_DATA_FORK_LEN     0x0200
#define AFP_FILE_RSRC_FORK_LEN     0x0400
#define AFP_FILE_EXT_DATA_FORK_LEN 0x0800  ///< AFP 3.
#define AFP_FILE_LAUNCH_LIMIT      0x1000
#define AFP_FILE_EXT_RSRC_FORK_LEN 0x4000  ///< AFP 3.

// File and directory attributes.
#define AFP_ATTR_INVISIBLE      0x0001
#define AFP_ATTR_MULTI_USER     0x0002
#define AFP_ATTR_SYSTEM         0x0004
#define AFP_ATTR_D_ALREADY_OPEN 0x0008
#define AFP_ATTR_R_ALREADY_OPEN 0x0010
#define AFP_ATTR_WRITE_INHIBIT  0x0020
#define AFP_ATTR_BACKUP_NEEDED  0x0040
#define AFP_ATTR_RENAME_INHIBIT 0x0080
#define AFP_ATTR_DELETE_INHIBIT 0x0100
#define AFP_ATTR_COPY_PROTECT   0x0400
#define AFP_ATTR_SET_CLEAR      0x8000  ///< Set: the bits given are set; clear: they are cleared.

// FPOpenFork's access modes.
#define AFP_ACCESS_READ       0x0001
#define AFP_ACCESS_WRITE      0x0002
#define AFP_ACCESS_DENY_READ  0x0010
#define AFP_ACCESS_DENY_WRITE 0x0020

#define AFP_FORK_RESOURCE  0x80  ///< FPOpenFork's flag: the resource fork.
#define AFP_CREATE_HARD    0x80  ///< FPCreateFile's flag: replace a file of the same name.
#define AFP_WRITE_FROM_END 0x80  ///< FPWrite's flag: the offset counts from the fork's end.
#define AFP_LOCK_UNLOCK    0x01  ///< FPByteRangeLock's flags: unlock the range,
#define AFP_LOCK_FROM_END  0x80  ///< and count the offset from the fork's end.

#define AFP_ROOT_PARENT_ID 1  ///< The root directory's parent.
#define AFP_ROOT_DIR_ID    2  ///< The root directory, on a volume of fixed directory IDs.

// FPGetUserInfo's flag and bitmap.
#define AFP_USER_INFO_THIS_USER 0x01
#define AFP_USER_INFO_USER_ID   0x0001

// FPGetSessionToken's types.
#define AFP_TOKEN_LOGIN_WITHOUT_ID   0
#define AFP_TOKEN_LOGIN_WITH_TIME_ID 3

// FPGetSrvrMsg's types and bitmap.
#define AFP_MESSAGE_LOGIN  0
#define AFP_MESSAGE_SERVER 1
#define AFP_MESSAGE_GET    0x0001
#define AFP_MESSAGE_UTF8   0x0002

#define AFP_TIME_NEVER ((int32_t)0x80000000)  ///< A date that was never set.

#endif  // DOS64_AFP_AFPPROTO_H
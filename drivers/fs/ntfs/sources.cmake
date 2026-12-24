# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2026 Natalia Portillo.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
# General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program. If not, see <https://www.gnu.org/licenses/>.
#
# The NTFS reader's sources: Linux's NTFS driver from third_party/linux-ntfs, the compatibility layer that stands for
# the Linux kernel, and the reader's interface. Included by what builds the reader: NTFS.IFS and the unit tests.
#
#   dos64_ntfs_reader(<target>) adds the sources to <target>, a static library or object library, with the options
#   and the generated <linux/...> headers the driver needs.

set(DOS64_NTFS_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(DOS64_NTFS_LINUX_DIR "${CMAKE_CURRENT_LIST_DIR}/../../../third_party/linux-ntfs")
cmake_path(NORMAL_PATH DOS64_NTFS_LINUX_DIR)

# The files of Linux's driver the reader builds. Its aops.c, iomap.c, bdev-io.c, file.c, namei.c, named_stream.c and
# sysctl.c are Linux's VFS side, which compat/kglue.c stands for.
set(DOS64_NTFS_LINUX_SOURCES
    attrib.c attrlist.c bitmap.c collate.c compress.c debug.c dir.c ea.c index.c inode.c lcnalloc.c logfile.c mft.c
    mst.c object_id.c reparse.c runlist.c super.c unistr.c upcase.c wof.c
    lib/decompress_common.c lib/lzx_decompress.c lib/xpress_decompress.c)
list(TRANSFORM DOS64_NTFS_LINUX_SOURCES PREPEND "${DOS64_NTFS_LINUX_DIR}/")

set(DOS64_NTFS_SOURCES
    "${DOS64_NTFS_DIR}/compat/kcompat.c"
    "${DOS64_NTFS_DIR}/compat/kglue.c"
    "${DOS64_NTFS_DIR}/ntfsread.c")

# The Linux headers the driver includes, each generated as one line that includes compat/kcompat.h.
set(DOS64_NTFS_LINUX_HEADERS
    asm/byteorder.h asm/div64.h linux/array_size.h linux/backing-dev.h linux/bio.h linux/bitops.h linux/bits.h
    linux/blkdev.h linux/blk_types.h linux/compat.h linux/compiler.h linux/completion.h linux/errseq.h
    linux/exportfs.h linux/falloc.h linux/fileattr.h linux/file.h linux/filelock.h linux/fs_context.h linux/fs.h
    linux/fs_parser.h linux/fs_struct.h linux/hex.h linux/highmem.h linux/iomap.h linux/iversion.h linux/kernel.h
    linux/list.h linux/math64.h linux/mm.h linux/module.h linux/namei.h linux/nls.h linux/overflow.h linux/pagemap.h
    linux/posix_acl.h linux/posix_acl_xattr.h linux/proc_fs.h linux/ratelimit.h linux/rwsem.h linux/sched.h
    linux/sched/mm.h linux/security.h linux/seq_file.h linux/slab.h linux/smp.h linux/sort.h linux/stddef.h
    linux/string_choices.h linux/string.h linux/swap.h linux/sysctl.h linux/time.h linux/types.h linux/uidgid.h
    linux/uio.h linux/unaligned.h linux/vfs.h linux/vmalloc.h linux/wait.h linux/workqueue.h linux/writeback.h
    linux/xattr.h)

function(dos64_ntfs_reader target)
    set(include "${CMAKE_CURRENT_BINARY_DIR}/ntfs-linux-include")
    foreach(header IN LISTS DOS64_NTFS_LINUX_HEADERS)
        file(CONFIGURE OUTPUT "${include}/${header}" CONTENT "#include \"kcompat.h\"\n")
    endforeach()

    target_sources(${target} PRIVATE ${DOS64_NTFS_LINUX_SOURCES} ${DOS64_NTFS_SOURCES})
    target_include_directories(${target} PRIVATE "${include}" "${DOS64_NTFS_DIR}/compat" "${DOS64_NTFS_LINUX_DIR}"
                                                 "${DOS64_NTFS_LINUX_DIR}/lib")
    target_include_directories(${target} PUBLIC "${DOS64_NTFS_DIR}")
    target_compile_definitions(${target} PRIVATE CONFIG_NTFS_FS_WOF_COMPRESSION)
    # The options Linux builds its code with, which the driver relies on, and no C library headers: the reader is
    # freestanding wherever it runs.
    target_compile_options(${target} PRIVATE -ffreestanding -fno-builtin -funsigned-char -fno-strict-aliasing
                                             -fno-strict-overflow -fno-delete-null-pointer-checks -fno-stack-protector
                                             -Wno-pointer-sign -Wno-address-of-packed-member -Wno-gnu
                                             -Wno-unused-function)
    # The C library's few functions it calls and lib/base's: dos64_base's on the host, built into the driver itself.
    if(TARGET dos64_base)
        target_link_libraries(${target} PRIVATE dos64_base)
    endif()
endfunction()
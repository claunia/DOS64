// SPDX-License-Identifier: BSD-2-Clause
/*
 * This file is part of DOS64.
 * Copyright (c) 2027 Natalia Portillo.
 *
 * Licensed under the terms of dav1d's license, as what it configures: see third_party/dav1d/COPYING.
 */
/**
 * @file config.h
 * @brief What dav1d's Meson build would find on DOS64.
 */

#ifndef DOS64_DAV1D_CONFIG_H
#define DOS64_DAV1D_CONFIG_H

#define CONFIG_8BPC 1
#define CONFIG_16BPC 1
#define HAVE_ASM 1
#define CONFIG_ASM_DEBUG 0
#define TRIM_DSP_FUNCTIONS 1
#define CONFIG_LOG 1
#define HAVE_CLOCK_GETTIME 0
#define HAVE_SIGACTION 0
#define HAVE_POSIX_MEMALIGN 0
#define HAVE_MEMALIGN 0
#define HAVE_ALIGNED_ALLOC 1
#define HAVE_DLSYM 0
#define HAVE_SYS_TYPES_H 0
#define HAVE_UNISTD_H 0
#define HAVE_IO_H 0
#define HAVE_PTHREAD_NP_H 0
#define HAVE_GETAUXVAL 0
#define HAVE_ELF_AUX_INFO 0
#define HAVE_PTHREAD_GETAFFINITY_NP 0
#define HAVE_PTHREAD_SETAFFINITY_NP 0
#define HAVE_PTHREAD_SETNAME_NP 0
#define HAVE_PTHREAD_SET_NAME_NP 0
#define HAVE_C11_GENERIC 1
#define ENDIANNESS_BIG 0
#define ARCH_AARCH64 0
#define ARCH_ARM 0
#define ARCH_LOONGARCH 0
#define ARCH_RISCV 0
#define ARCH_PPC64LE 0
#define ARCH_X86 1
#define ARCH_X86_64 1
#define ARCH_X86_32 0
#define HAVE_AS_FUNC 0
#define HAVE_AS_ARCH_DIRECTIVE 0
#define HAVE_AS_ARCHEXT_DOTPROD_DIRECTIVE 0
#define HAVE_AS_ARCHEXT_I8MM_DIRECTIVE 0
#define HAVE_AS_ARCHEXT_SVE_DIRECTIVE 0
#define HAVE_AS_ARCHEXT_SVE2_DIRECTIVE 0
#define HAVE_DOTPROD 0
#define HAVE_I8MM 0
#define HAVE_SVE 0
#define HAVE_SVE2 0
#define ARCH_LOONGARCH64 0
#define ARCH_LOONGARCH32 0

/* The command-line program's: the C library has no fseeko(), so that it reads files of up to 2 GiB, and it is built
   without the xxhash muxer, as it is without xxhash. */
#define fseeko fseek
#define ftello ftell
#define DAV1D_VERSION "1.6.0"
#define HAVE_XXHASH_H 0

#endif
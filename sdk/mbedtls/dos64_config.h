// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file dos64_config.h
 * @brief What DOS64 changes in mbedTLS's default configuration, appended to it to make the SDK's mbedtls_config.h.
 *
 * DOS64 is not POSIX: mbedTLS's own sockets (net_sockets.c), timers (timing.c) and file reading, which lists
 * directories with dirent, are left out; programs give mbedTLS their DOS64 sockets through mbedtls_ssl_set_bio() and
 * read certificate files themselves, or use the SDK's TLS interface, <dos64/tls.h>, which does both. PSA's persistent
 * key storage, which needs files, is left out with them. Entropy comes from the processor (RDSEED, else RDRAND),
 * through mbedtls_hardware_poll() in libdos64; DOS64 has no /dev/urandom for the platform source. Milliseconds come
 * from dos64_ticks(), through mbedtls_ms_time() in libdos64, as DOS64 has no clock_gettime().
 */

#undef MBEDTLS_NET_C
#undef MBEDTLS_TIMING_C
#undef MBEDTLS_FS_IO
#undef MBEDTLS_PSA_CRYPTO_STORAGE_C
#undef MBEDTLS_PSA_ITS_FILE_C

#define MBEDTLS_NO_PLATFORM_ENTROPY
#define MBEDTLS_ENTROPY_HARDWARE_ALT
#define MBEDTLS_PLATFORM_MS_TIME_ALT
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
/*
 * This file is part of DOS64.
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Licensed under the Apache License, Version 2.0 with LLVM Exceptions; see
 * <https://llvm.org/LICENSE.txt> for the license and its exceptions.
 */
/**
 * @file inet.h
 * @brief Byte order conversions, from the SDK's POSIX shim: network order is big-endian, the processor's little.
 */

#ifndef DOS64_ARPA_INET_H
#define DOS64_ARPA_INET_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

    typedef uint32_t in_addr_t;
    typedef uint16_t in_port_t;

    static inline uint32_t htonl(uint32_t host) { return __builtin_bswap32(host); }

    static inline uint16_t htons(uint16_t host) { return __builtin_bswap16(host); }

    static inline uint32_t ntohl(uint32_t network) { return __builtin_bswap32(network); }

    static inline uint16_t ntohs(uint16_t network) { return __builtin_bswap16(network); }

#ifdef __cplusplus
}
#endif

#endif  // DOS64_ARPA_INET_H
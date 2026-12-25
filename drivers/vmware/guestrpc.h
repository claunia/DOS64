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
 * @file guestrpc.h
 * @brief VMware's backdoor and its guest RPC channel (RPCI): the messages a guest sends the virtual machine (D399).
 *
 * The backdoor is VMware's I/O port 5658h: an IN of a doubleword with EAX holding the magic number 564D5868h ('VMXh'),
 * ECX the command and the other registers its arguments, which the virtual machine answers in the same registers.
 * Command 30 (MESSAGE) carries a channel of messages: opened for a protocol (RPCI's is 49435052h, 'RPCI'), a message
 * sent by its size then its bytes, four at a time in EBX, and its answer received the same way, each step with the
 * channel's number and its two cookies. Where the virtual machine offers it (MESSAGE_STATUS_HB), the bytes go in one
 * REP OUTSB or REP INSB on the high-bandwidth port 5659h instead. A guest RPC is an RPCI message, a command and its
 * arguments, whose answer begins "1 " when it succeeded and "0 " when not.
 *
 * The port's three instructions are behind guestrpc_port, so that the host's tests answer them with a fake virtual
 * machine; the driver gives the real ones.
 */

#ifndef DOS64_VMWARE_GUESTRPC_H
#define DOS64_VMWARE_GUESTRPC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define GUESTRPC_MAGIC   0x564D5868u  ///< 'VMXh', in EAX.
#define GUESTRPC_PORT    0x5658       ///< The backdoor's port, in DX.
#define GUESTRPC_HB_PORT 0x5659       ///< The high-bandwidth port.
#define GUESTRPC_RPCI    0x49435052u  ///< 'RPCI', the guest RPC protocol.
#define GUESTRPC_COOKIE  0x80000000u  ///< MESSAGE_TYPE_OPEN's flag asking for cookies.
#define GUESTRPC_CMD_VER 10           ///< GETVERSION: EBX gets the magic number back in VMware.
#define GUESTRPC_CMD_MSG 30           ///< MESSAGE, its type in ECX's high half.
#define GUESTRPC_HB_MSG  0            ///< The high-bandwidth port's MESSAGE, in BX.

/// MESSAGE's types, in ECX's high half.
#define GUESTRPC_OPEN        0
#define GUESTRPC_SENDSIZE    1
#define GUESTRPC_SENDPAYLOAD 2
#define GUESTRPC_RECVSIZE    3
#define GUESTRPC_RECVPAYLOAD 4
#define GUESTRPC_RECVSTATUS  5
#define GUESTRPC_CLOSE       6

/// MESSAGE's statuses, in ECX's high half of the answer.
#define GUESTRPC_SUCCESS 0x0001
#define GUESTRPC_DORECV  0x0002  ///< A message waits to be received.
#define GUESTRPC_CLOSED  0x0004
#define GUESTRPC_UNSENT  0x0008
#define GUESTRPC_CPT     0x0010  ///< A checkpoint happened: the step is done again from the start.
#define GUESTRPC_HB      0x0080  ///< The high-bandwidth port carries the bytes.

    /** The registers of a backdoor's instruction, given and answered. */
    typedef struct
    {
        uint64_t ax, bx, cx, dx, si, di, bp;
    } guestrpc_regs;

    /** The port's instructions. */
    typedef struct
    {
        /** IN EAX, DX on port 5658h, with every register given. */
        void (*in)(void *context, guestrpc_regs *regs);
        /** REP OUTSB to port 5659h: RCX bytes from RSI. */
        void (*hb_out)(void *context, guestrpc_regs *regs);
        /** REP INSB from port 5659h: RCX bytes to RDI. */
        void (*hb_in)(void *context, guestrpc_regs *regs);
        void *context;
    } guestrpc_port;

    /** An open channel. */
    typedef struct
    {
        const guestrpc_port *port;
        uint16_t             id;
        uint32_t             cookie_high, cookie_low;
        bool                 open;
    } guestrpc_channel;

    /** Whether the backdoor answers: GETVERSION gives the magic number back in EBX inside VMware. */
    bool guestrpc_present(const guestrpc_port *port);

    /** Opens a channel of @p protocol (GUESTRPC_RPCI): false when the virtual machine has none to give. */
    bool guestrpc_open(const guestrpc_port *port, uint32_t protocol, guestrpc_channel *channel);

    /** Closes the channel. */
    void guestrpc_close(guestrpc_channel *channel);

    /** Sends a message of @p length bytes. */
    bool guestrpc_send(guestrpc_channel *channel, const void *data, size_t length);

    /**
     * Receives the answer into @p buffer, @p size bytes: false when there is none, or it does not fit, which is then
     * refused. @p length gets its bytes.
     */
    bool guestrpc_receive(guestrpc_channel *channel, void *buffer, size_t size, size_t *length);

    /**
     * Sends the guest RPC @p request and receives its answer into @p reply: true when it came and begins "1 ", which
     * is taken away; @p length gets the bytes after it.
     */
    bool guestrpc_call(guestrpc_channel *channel, const void *request, size_t request_length, void *reply, size_t size,
                       size_t *length);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_VMWARE_GUESTRPC_H
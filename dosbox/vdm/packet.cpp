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
 * @file packet.cpp
 * @brief The VDM's Ethernet on DOS64's packet channels (D132): the NE2000's connection, and a packet driver.
 *
 * Each opens a packet channel on DOS64's first card, with an address of its own, which the DOS program's TCP/IP stack
 * uses as its card's. The NE2000 takes the channel's address in place of its macaddr setting.
 *
 * The packet driver follows FTP Software's Packet Driver Specification 1.11: basic functions, with the extended ones
 * that make sense on a channel (parameters, receive modes, statistics). Its INT handler begins with the "PKT DRVR"
 * signature programs look for. Frames are taken from the channel on each emulated millisecond, and given to the
 * programs' receivers from IRQ 10's handler, as a card's driver gives them from its interrupt: the receiver is called
 * once for a buffer (AX=0) and once with the frame copied into it (AX=1).
 */

#include "config/setup.h"
#include "cpu/callback.h"
#include "cpu/registers.h"
#include "dos/dos.h"
#include "hardware/memory.h"
#include "hardware/pic.h"
#include "hardware/port.h"
#include "hardware/timer.h"
#include "misc/support.h"
#include "network/ethernet.h"

#include <dos64/dos64.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <vector>

namespace
{

constexpr size_t FRAME_MAX = 1514;  ///< An Ethernet frame without its checksum, as DOS programs know it.

/** Opens a channel on the first card: its number, or -1. */
int64_t open_channel(dos64_net_packet_info &info)
{
    info      = {};
    info.size = sizeof(info);

    int64_t channel = dos64_packet_open(0, &info);

    if(channel < 0)
        LOG_WARNING("VDM: no packet channel on DOS64's first network card, error %lld", (long long)-channel);

    return channel < 0 ? -1 : channel;
}

/** The NE2000's frames, through a channel. */
class Dos64EthernetConnection final : public EthernetConnection
{
public:
    bool Initialize(Section *config) override
    {
        if((channel = open_channel(info)) < 0) return false;

        // The card answers to the channel's address, which DOS64 gives the frames it sends.
        char mac[18];

        std::snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", info.mac[0], info.mac[1], info.mac[2],
                      info.mac[3], info.mac[4], info.mac[5]);

        if(config) set_section_property_value("ethernet", "macaddr", mac);

        LOG_MSG("NE2000: on DOS64's first network card, as %s", mac);
        return true;
    }

    ~Dos64EthernetConnection() override
    {
        if(channel >= 0) dos64_packet_close(channel);
    }

    void SendPacket(const uint8_t *packet, int size) override
    {
        if(size > 0) dos64_packet_send(channel, packet, static_cast<size_t>(size));
    }

    void GetPackets(std::function<int(const uint8_t *, int)> callback) override
    {
        uint8_t frame[1536];
        int64_t length;

        while((length = dos64_packet_receive(channel, frame, sizeof(frame))) > 0)
            callback(frame, static_cast<int>(length));
    }

private:
    int64_t               channel = -1;
    dos64_net_packet_info info    = {};
};

// The packet driver.

enum : uint8_t
{
    BAD_HANDLE     = 1,
    NO_CLASS       = 2,
    NO_TYPE        = 3,
    NO_NUMBER      = 4,
    BAD_TYPE       = 5,
    CANT_TERMINATE = 7,
    BAD_MODE       = 8,
    NO_SPACE       = 9,
    TYPE_INUSE     = 10,
    BAD_COMMAND    = 11,
    CANT_SEND      = 12,
    CANT_SET       = 13,
};

constexpr uint8_t  CLASS_ETHERNET = 1;  ///< DIX Ethernet.
constexpr uint16_t TYPE_ANY       = 0xFFFF;
constexpr uint16_t DRIVER_TYPE    = 1;
constexpr uint8_t  IRQ            = 10;
constexpr unsigned HANDLES        = 8;
constexpr size_t   QUEUE_MAX      = 32;

// The driver's memory in DOS: its code, name, parameters and statistics.
constexpr uint16_t AT_ENTRY      = 0x00;
constexpr uint16_t AT_ISR        = 0x20;
constexpr uint16_t AT_NAME       = 0x40;
constexpr uint16_t AT_PARAMETERS = 0x60;
constexpr uint16_t AT_STATISTICS = 0x70;
constexpr uint16_t PARAGRAPHS    = 10;

struct Handle
{
    bool    used = false;
    uint8_t type[8];
    uint8_t type_length;
    RealPt  receiver;
};

#pragma pack(push, 1)

/** What get_parameters gives, little-endian as DOS reads it. */
struct Parameters
{
    uint8_t  major, minor;
    uint8_t  length, address_length;
    uint16_t mtu;
    uint16_t multicast_addresses;
    uint16_t receive_buffers, send_buffers;
    uint16_t interrupt;
};

#pragma pack(pop)

struct Statistics
{ uint32_t packets_in, packets_out, bytes_in, bytes_out, errors_in, errors_out, packets_lost; };

class PacketDriver
{
public:
    explicit PacketDriver(SectionProp &section)
    {
        vector = static_cast<uint8_t>(section.GetHex("pktdrvint"));

        if(vector < 0x60 || vector > 0x80) vector = 0x60;

        dos64_net_interface card = {};

        card.size = sizeof(card);

        if(dos64_net_interface_info(0, &card) < 0)
        {
            LOG_MSG("VDM: no network card for the packet driver");
            return;
        }

        if(!segment) segment = DOS_GetMemory(PARAGRAPHS);  // DOS keeps it, as it does IPX's.

        entry_callback.Allocate(&PacketDriver::entry, "Packet driver");
        isr_callback.Allocate(&PacketDriver::isr, "Packet driver IRQ");

        // The INT handler: a jump over the signature, then the call into the VDM.
        static const uint8_t signature[] = {0xEB, 0x0A, 0x90, 'P', 'K', 'T', ' ', 'D', 'R', 'V', 'R', 0};

        MEM_BlockWrite(at(AT_ENTRY), signature, sizeof(signature));
        write_callback(at(AT_ENTRY + 12), entry_callback.Get_callback());
        phys_writeb(at(AT_ENTRY + 16), 0xCF);  // IRET

        // IRQ 10's handler: the receivers may change any register.
        static const uint8_t save[]    = {0xFA, 0x60, 0x1E, 0x06, 0x0F, 0xA0, 0x0F, 0xA8};  // CLI PUSHA DS ES FS GS
        static const uint8_t restore[] = {0x0F, 0xA9, 0x0F, 0xA1, 0x07, 0x1F, 0x61, 0xCF};  // POP GS FS ES DS POPA IRET

        MEM_BlockWrite(at(AT_ISR), save, sizeof(save));
        write_callback(at(AT_ISR + 8), isr_callback.Get_callback());
        MEM_BlockWrite(at(AT_ISR + 12), restore, sizeof(restore));

        static const char name[] = "DOS64 VDM";

        MEM_BlockWrite(at(AT_NAME), name, sizeof(name));

        // Version 1.11's parameters: an Ethernet address and frame size, no multicast list, one frame sent at a time.
        const Parameters parameters = {1, 11, sizeof(Parameters), 6, FRAME_MAX, 0, QUEUE_MAX, 1, vector};

        MEM_BlockWrite(at(AT_PARAMETERS), &parameters, sizeof(parameters));

        RealSetVec(vector, RealMake(segment, AT_ENTRY), old_vector);
        RealSetVec(0x70 + IRQ - 8, RealMake(segment, AT_ISR), old_irq_vector);
        IO_WriteB(0xA1, IO_ReadB(0xA1) & ~(1 << (IRQ - 8)));
        TIMER_AddTickHandler(&PacketDriver::poll);

        installed = true;
        LOG_MSG("VDM: packet driver on INT %02Xh", vector);
    }

    ~PacketDriver()
    {
        if(!installed) return;

        TIMER_DelTickHandler(&PacketDriver::poll);
        IO_WriteB(0xA1, IO_ReadB(0xA1) | (1 << (IRQ - 8)));
        RealSetVec(vector, old_vector);
        RealSetVec(0x70 + IRQ - 8, old_irq_vector);

        if(channel >= 0) dos64_packet_close(channel);

        channel = -1;
        queue.clear();

        for(auto &h : handles) h.used = false;
    }

private:
    static PhysPt at(uint16_t offset) { return PhysicalMake(segment, offset); }

    static void write_callback(PhysPt where, uint16_t number)
    {
        phys_writeb(where, 0xFE);  // The callback instruction, GRP 4 /7.
        phys_writeb(where + 1, 0x38);
        phys_writew(where + 2, number);
    }

    static bool fail(uint8_t error)
    {
        reg_dh = error;
        CALLBACK_SCF(true);
        return false;
    }

    static bool succeed()
    {
        CALLBACK_SCF(false);
        return true;
    }

    /** Opens the channel on first use, so that the card is promiscuous only for programs on the network. */
    static bool channel_open() { return channel >= 0 || (channel = open_channel(info)) >= 0; }

    static Handle *handle_of(uint16_t number)
    { return number >= 1 && number <= HANDLES && handles[number - 1].used ? &handles[number - 1] : nullptr; }

    static Bitu entry()
    {
        switch(reg_ah)
        {
            case 1:  // driver_info
                reg_bx = 1;
                reg_ch = CLASS_ETHERNET;
                reg_dx = DRIVER_TYPE;
                reg_cl = 0;
                reg_al = 2;  // Basic and extended functions.
                SegSet16(ds, segment);
                reg_si = AT_NAME;
                succeed();
                break;
            case 2:
                access_type();
                break;
            case 3:  // release_type
                if(Handle *h = handle_of(reg_bx))
                {
                    h->used = false;
                    succeed();
                }
                else
                    fail(BAD_HANDLE);
                break;
            case 4:
                send();
                break;
            case 5:  // terminate: the driver is the VDM's.
                fail(handle_of(reg_bx) ? CANT_TERMINATE : BAD_HANDLE);
                break;
            case 6:  // get_address
                if(!handle_of(reg_bx))
                    fail(BAD_HANDLE);
                else if(reg_cx < 6)
                    fail(NO_SPACE);
                else
                {
                    MEM_BlockWrite(PhysicalMake(SegValue(es), reg_di), info.mac, 6);
                    reg_cx = 6;
                    succeed();
                }
                break;
            case 7:  // reset_interface
                handle_of(reg_bx) ? succeed() : fail(BAD_HANDLE);
                break;
            case 10:  // get_parameters
                SegSet16(es, segment);
                reg_di = AT_PARAMETERS;
                succeed();
                break;
            case 20:  // set_rcv_mode
                if(!handle_of(reg_bx))
                    fail(BAD_HANDLE);
                else if(reg_cx < 1 || reg_cx > 6)
                    fail(BAD_MODE);
                else
                {
                    mode = reg_cx;
                    succeed();
                }
                break;
            case 21:  // get_rcv_mode
                if(handle_of(reg_bx))
                {
                    reg_ax = mode;
                    succeed();
                }
                else
                    fail(BAD_HANDLE);
                break;
            case 22:  // set_multicast_list: every multicast is received in modes 4 and up.
                succeed();
                break;
            case 23:  // get_multicast_list
                SegSet16(es, segment);
                reg_di = AT_STATISTICS;
                reg_cx = 0;
                succeed();
                break;
            case 24:  // get_statistics
                MEM_BlockWrite(at(AT_STATISTICS), &statistics, sizeof(statistics));
                SegSet16(ds, segment);
                reg_si = AT_STATISTICS;
                succeed();
                break;
            case 25:  // set_address: the channel's is DOS64's to give.
                fail(CANT_SET);
                break;
            default:
                fail(BAD_COMMAND);
                break;
        }

        return CBRET_NONE;
    }

    static void access_type()
    {
        if(reg_al != CLASS_ETHERNET) return (void)fail(NO_CLASS);

        if(reg_bx != TYPE_ANY && reg_bx != DRIVER_TYPE) return (void)fail(NO_TYPE);

        if(reg_dl != 0) return (void)fail(NO_NUMBER);

        if(reg_cx > 8) return (void)fail(BAD_TYPE);

        Handle wanted = {};

        wanted.used        = true;
        wanted.type_length = static_cast<uint8_t>(reg_cx);
        wanted.receiver    = RealMake(SegValue(es), reg_di);
        MEM_BlockRead(PhysicalMake(SegValue(ds), reg_si), wanted.type, wanted.type_length);

        unsigned free = HANDLES;

        for(unsigned i = 0; i < HANDLES; i++)
        {
            if(!handles[i].used)
            {
                if(free == HANDLES) free = i;
                continue;
            }

            // Two handles cannot take the same frames: one type may not begin the other's.
            size_t common = std::min(handles[i].type_length, wanted.type_length);

            if(!std::memcmp(handles[i].type, wanted.type, common)) return (void)fail(TYPE_INUSE);
        }

        if(free == HANDLES) return (void)fail(NO_SPACE);

        if(!channel_open()) return (void)fail(NO_NUMBER);

        handles[free] = wanted;
        reg_ax        = static_cast<uint16_t>(free + 1);
        succeed();
    }

    static void send()
    {
        uint16_t length = reg_cx;

        if(length < 14 || length > FRAME_MAX || !channel_open())
        {
            statistics.errors_out++;
            return (void)fail(CANT_SEND);
        }

        // Short frames are padded to Ethernet's least, 60 bytes without the checksum.
        uint8_t frame[FRAME_MAX] = {};

        MEM_BlockRead(PhysicalMake(SegValue(ds), reg_si), frame, length);

        if(dos64_packet_send(channel, frame, std::max<size_t>(length, 60)) < 0)
        {
            statistics.errors_out++;
            return (void)fail(CANT_SEND);
        }

        statistics.packets_out++;
        statistics.bytes_out += length;
        succeed();
    }

    /** Whether the receive mode takes a frame for this destination. */
    static bool wanted_by_mode(const uint8_t *frame)
    {
        static const uint8_t broadcast[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};

        if(!std::memcmp(frame, broadcast, 6)) return mode >= 3;

        if(frame[0] & 1) return mode >= 4;

        return mode >= 2;
    }

    /** Each millisecond: takes what the channel received, and raises the IRQ for it. */
    static void poll()
    {
        if(channel < 0) return;

        uint8_t frame[1536];
        int64_t length;

        while(queue.size() < QUEUE_MAX && (length = dos64_packet_receive(channel, frame, sizeof(frame))) > 0)
        {
            if(length > static_cast<int64_t>(FRAME_MAX) || !wanted_by_mode(frame)) continue;

            queue.emplace_back(frame, frame + length);
        }

        if(!queue.empty()) PIC_ActivateIRQ(IRQ);
    }

    static Handle *receiver_of(const std::vector<uint8_t> &frame)
    {
        for(auto &h : handles)
            if(h.used && frame.size() >= 12u + h.type_length && !std::memcmp(&frame[12], h.type, h.type_length))
                return &h;

        return nullptr;
    }

    /** IRQ 10: gives the frames to their receivers. */
    static Bitu isr()
    {
        while(!queue.empty())
        {
            std::vector<uint8_t> frame = std::move(queue.front());

            queue.pop_front();

            Handle *h = receiver_of(frame);

            if(!h)
            {
                statistics.packets_lost++;
                continue;
            }

            const auto number = static_cast<uint16_t>(h - handles + 1);
            const auto length = static_cast<uint16_t>(frame.size());

            reg_ax = 0;
            reg_bx = number;
            reg_cx = length;
            CALLBACK_RunRealFar(RealSegment(h->receiver), RealOffset(h->receiver));

            const uint16_t buffer_segment = SegValue(es), buffer_offset = reg_di;

            // A null buffer: the program does not want the frame.
            if(!buffer_segment && !buffer_offset)
            {
                statistics.packets_lost++;
                continue;
            }

            MEM_BlockWrite(PhysicalMake(buffer_segment, buffer_offset), frame.data(), frame.size());

            reg_ax = 1;
            reg_bx = number;
            reg_cx = length;
            SegSet16(ds, buffer_segment);
            reg_si = buffer_offset;
            CALLBACK_RunRealFar(RealSegment(h->receiver), RealOffset(h->receiver));

            statistics.packets_in++;
            statistics.bytes_in += length;
        }

        IO_WriteB(0xA0, 0x20);
        IO_WriteB(0x20, 0x20);
        return CBRET_NONE;
    }

    static inline uint16_t                         segment = 0;
    static inline int64_t                          channel = -1;
    static inline dos64_net_packet_info            info    = {};
    static inline Handle                           handles[HANDLES];
    static inline uint16_t                         mode       = 3;  // The driver's own, and broadcasts.
    static inline Statistics                       statistics = {};
    static inline std::deque<std::vector<uint8_t>> queue;

    CALLBACK_HandlerObject entry_callback = {};
    CALLBACK_HandlerObject isr_callback   = {};
    uint8_t                vector         = 0x60;
    RealPt                 old_vector     = 0;
    RealPt                 old_irq_vector = 0;
    bool                   installed      = false;
};

std::unique_ptr<PacketDriver> packet_driver;

}  // namespace

EthernetConnection *VDM_OpenEthernetConnection() { return new Dos64EthernetConnection; }

void VDM_PacketDriverInit(SectionProp &section)
{ packet_driver = section.GetBool("packetdriver") ? std::make_unique<PacketDriver>(section) : nullptr; }

void VDM_PacketDriverDestroy() { packet_driver = nullptr; }
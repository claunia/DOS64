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
 * @file serial.c
 * @brief 16550 UART driver for COM1 to COM4, which also carries the kernel log on COM1.
 *
 * Each port has a receive and a transmit ring buffer. The interrupt handler, or the timer tick for polled ports, takes
 * everything the UART received into the receive ring, applying flow control, and refills the transmit FIFO from the
 * transmit ring while flow control lets output go. Reads and writes only touch the rings, with interrupts off, and
 * wait in kernel_wait() for the handler to make progress. Ports sharing an IRQ are served together until none of them
 * has an interrupt pending, so the edge-triggered ISA line falls again; the timer tick also looks at every port now and
 * then, so a lost edge only delays a port.
 */

#include <base/string.h>

#include "dev/uart.h"

#include "acpi/acpi.h"
#include "arch/cpu.h"
#include "arch/irq.h"
#include "bus/pci.h"
#include "console/con.h"
#include "core/log.h"
#include "core/work.h"
#include "dev/serial.h"
#include "dev/timer.h"

#define REG_DATA         0
#define REG_INTERRUPTS   1
#define REG_FIFO         2  ///< Written: FIFO control.
#define REG_IDENT        2  ///< Read: interrupt identification.
#define REG_LINE         3
#define REG_MODEM        4
#define REG_LINE_STATUS  5
#define REG_MODEM_STATUS 6
#define REG_SCRATCH      7

#define LSR_DATA_READY 0x01
#define LSR_OVERRUN    0x02
#define LSR_PARITY     0x04
#define LSR_FRAMING    0x08
#define LSR_BREAK      0x10
#define LSR_ERRORS     0x1E
#define LSR_THR_EMPTY  0x20
#define LSR_IDLE       0x40  ///< The transmitter's shift register is empty too.

#define IIR_NONE  0x01  ///< No interrupt pending.
#define IIR_FIFOS 0xC0  ///< Both set on a 16550A with its FIFOs on.

#define IER_ALL      0x0F  ///< Received data, transmitter empty, line status and modem status.
#define IER_RECEIVED 0x01  ///< Received data.
#define MCR_OUT2     0x08  ///< Lets the UART's interrupt reach the interrupt controller.
#define LCR_BREAK    0x40
#define LCR_DLAB     0x80

#define FCR_ON       0x07  ///< FIFOs on, both cleared.
#define FCR_TRIGGER8 0x80  ///< Receive interrupt at 8 bytes, which leaves room for 8 more at 115200 baud.

#define FIFO_SIZE 16

#define RECEIVE_SIZE  4096
#define TRANSMIT_SIZE 2048

/// Polls before giving up on the UART, so a missing or stuck one cannot hang the kernel.
#define POLLS 100000

/// How long a write waits for the port to take more when MODE gives no timeout, and how long the monitor leaves COM1
/// alone after a program read from it, in milliseconds.
#define WRITE_WAIT   1000
#define PROGRAM_HOLD 2000

/// How often, in timer ticks, interrupt-driven ports are looked at in case an edge was lost.
#define CHECK_INTERVAL 16

typedef struct
{
    uint16_t          io;   ///< I/O base.
    uint8_t           irq;  ///< 0 when polled from the timer.
    bool              present;
    bool              started;  ///< Served by the interrupt handler or the timer, with its rings in use.
    bool              fifo;     ///< A 16550A with working FIFOs.
    volatile bool     breaking;
    uint8_t           lcr;
    volatile uint8_t  msr;
    uint8_t           line_errors;  ///< Error bits of the line status since the last serial_get().
    uint8_t           retry;        ///< DOS64_RETRY_*.
    uint16_t          timeout;      ///< Seconds; 0 for the standard waits.
    uint32_t          baud;
    volatile uint32_t sent;     ///< Bytes moved to the UART, so writers see progress.
    unsigned          readers;  ///< Programs waiting in serial_read().
    uint64_t          read_at;  ///< When a program last read; COM1 only, for the monitor.
    bool              read_once;
    bool              held;  ///< The ring is full: what arrives waits in the UART, its received data interrupt off.
    uart_flow         flow;
    serial_listener   listener;  ///< The kernel part that takes what arrives, or NULL for the ring.
    void             *listener_context;
    uart_ring         received;
    uart_ring         to_send;
    uint32_t          errors[DOS64_PORT_ERRORS];
    uint8_t           received_data[RECEIVE_SIZE];
    uint8_t           to_send_data[TRANSMIT_SIZE];
} port;

static const uint16_t standard_io[SERIAL_PORTS]  = {0x3F8, 0x2F8, 0x3E8, 0x2E8};
static const uint8_t  standard_irq[SERIAL_PORTS] = {4, 3, 4, 3};

/// COM1 is usable from serial_init(), before the others are looked for.
static port ports[SERIAL_PORTS] = {
    {.io = 0x3F8, .lcr = 0x03, .baud = 115200}
};

static uint8_t get(const port *p, unsigned reg) { return inb((uint16_t)(p->io + reg)); }

static void set(const port *p, unsigned reg, uint8_t value) { outb((uint16_t)(p->io + reg), value); }

/** Programs the speed and framing; interrupts must be off, as the divisor latch hides the data register. */
static void program_line(const port *p)
{
    uint16_t divisor = (uint16_t)((UART_BASE_BAUD + p->baud / 2) / p->baud);

    set(p, REG_LINE, LCR_DLAB);
    set(p, REG_DATA, (uint8_t)divisor);
    set(p, REG_INTERRUPTS, (uint8_t)(divisor >> 8));
    set(p, REG_LINE, (uint8_t)(p->lcr | (p->breaking ? LCR_BREAK : 0)));
}

static void program_modem(const port *p)
{ set(p, REG_MODEM, (uint8_t)(uart_flow_modem_control(&p->flow) | (p->irq ? MCR_OUT2 : 0))); }

/** True when a 16450 or later answers: its scratch register keeps what is written to it. */
static bool probe(const port *p)
{
    set(p, REG_SCRATCH, 0x5A);

    if(get(p, REG_SCRATCH) != 0x5A) return false;

    set(p, REG_SCRATCH, 0xA5);

    return get(p, REG_SCRATCH) == 0xA5;
}

void serial_init(void)
{
    port *p = &ports[0];

    // Without a UART at 3F8h, each byte of the log would wait for a transmitter that is not there: on machines whose
    // missing port reads as zeros, a tenth of a second a byte, which looks like a hang.
    p->present = probe(p);

    if(!p->present) return;

    set(p, REG_INTERRUPTS, 0x00);
    program_line(p);
    set(p, REG_FIFO, FCR_ON | FCR_TRIGGER8);
    set(p, REG_MODEM, UART_MCR_DTR | UART_MCR_RTS);
}

/** Writes a byte once the transmitter has room, without the rings or flow control. */
static void put_polled(const port *p, uint8_t byte)
{
    for(int i = 0; i < POLLS && !(get(p, REG_LINE_STATUS) & LSR_THR_EMPTY); i++) cpu_pause();

    set(p, REG_DATA, byte);
}

/** Sends what flow control lets go: a waiting XON or XOFF first, then as much of the ring as the FIFO takes. */
static void transmit(port *p)
{
    if(p->breaking) return;

    int room    = p->fifo ? FIFO_SIZE : 1;
    int control = uart_flow_next_control(&p->flow);

    if(control >= 0)
    {
        set(p, REG_DATA, (uint8_t)control);
        room--;
    }

    if(!uart_flow_may_send(&p->flow, p->msr)) return;

    for(int c; room > 0 && (c = uart_ring_get(&p->to_send)) >= 0; room--)
    {
        set(p, REG_DATA, (uint8_t)c);
        p->sent++;
    }
}

/** Starts sending when the transmitter is idle; with interrupts off. */
static void kick(port *p)
{
    if(get(p, REG_LINE_STATUS) & LSR_THR_EMPTY) transmit(p);
}

/** Follows the receive ring's level with the flow control signals. */
static void follow_input(port *p)
{
    bool was = p->flow.input_throttled;

    uart_flow_input_level(&p->flow, uart_ring_count(&p->received), RECEIVE_SIZE);

    if(was != p->flow.input_throttled) program_modem(p);
}

static void receive(port *p, uint8_t byte, uint8_t lsr)
{
    // A break comes with a null byte that was never sent.
    if(lsr & LSR_BREAK) return;

    // A kernel part that listens takes every byte as it comes, with its errors, and programs see none of them.
    if(p->listener)
    {
        p->listener(p->listener_context, byte, lsr & (LSR_PARITY | LSR_FRAMING | LSR_OVERRUN));
        return;
    }

    if(!uart_flow_receive(&p->flow, byte, p->msr)) return;

    if(!uart_ring_put(&p->received, byte)) p->errors[DOS64_PORT_ERROR_LOST]++;

    follow_input(p);
}

/** Takes what the UART received, notes errors and modem changes, and sends what may go; with interrupts off. */
static void service(port *p)
{
    p->msr = get(p, REG_MODEM_STATUS);

    for(int i = 0; i < 4 * FIFO_SIZE; i++)
    {
        uint8_t lsr = get(p, REG_LINE_STATUS);

        // A UART that went away reads as all ones.
        if(lsr == 0xFF) return;

        if(lsr & LSR_ERRORS)
        {
            p->line_errors |= lsr & LSR_ERRORS;

            if(lsr & LSR_OVERRUN) p->errors[DOS64_PORT_ERROR_OVERRUN]++;

            if(lsr & LSR_BREAK)
                p->errors[DOS64_PORT_ERROR_BREAK]++;
            else
            {
                if(lsr & LSR_PARITY) p->errors[DOS64_PORT_ERROR_PARITY]++;

                if(lsr & LSR_FRAMING) p->errors[DOS64_PORT_ERROR_FRAMING]++;
            }
        }

        if(!(lsr & LSR_DATA_READY)) break;

        // A full ring leaves what came in the UART until a reader makes room. A real UART overruns then, losing what
        // the ring could not have kept either; an emulated one, as a virtual machine's, holds its sender back.
        if(!p->listener && uart_ring_count(&p->received) >= RECEIVE_SIZE)
        {
            if(!p->held && p->irq) set(p, REG_INTERRUPTS, IER_ALL & ~IER_RECEIVED);

            p->held = true;
            break;
        }

        receive(p, get(p, REG_DATA), lsr);
    }

    kick(p);
}

/** Takes what waited in the UART once a reader has emptied half the ring; with interrupts off. */
static void release(port *p)
{
    if(!p->held || uart_ring_count(&p->received) > RECEIVE_SIZE / 2) return;

    p->held = false;

    if(p->irq) set(p, REG_INTERRUPTS, IER_ALL);

    service(p);
}

/** Serves every port on @p irq until none of them has an interrupt pending. */
static void serve_irq(uint8_t irq)
{
    for(int pass = 0; pass < 8; pass++)
    {
        bool busy = false;

        for(unsigned i = 0; i < SERIAL_PORTS; i++)
        {
            port *p = &ports[i];

            if(!p->started || p->irq != irq || (get(p, REG_IDENT) & IIR_NONE)) continue;

            busy = true;
            service(p);
        }

        if(!busy) return;
    }
}

static void interrupt(interrupt_frame *frame) { serve_irq((uint8_t)(frame->vector - IRQ_ISA_BASE)); }

static void tick(uint64_t ticks)
{
    for(unsigned i = 0; i < SERIAL_PORTS; i++)
    {
        port *p = &ports[i];

        if(!p->started) continue;

        if(!p->irq)
            service(p);
        else if(!(ticks % CHECK_INTERVAL) && !(get(p, REG_IDENT) & IIR_NONE))
            service(p);
    }
}

/** Sets a port that answered up: FIFOs when they work, the rings, flow control, and its interrupts when it has one. */
static void setup(port *p)
{
    // Clearing the FIFOs must not cut off what the log is sending.
    for(int i = 0; i < POLLS && !(get(p, REG_LINE_STATUS) & LSR_IDLE); i++) cpu_pause();

    uint64_t flags = cpu_save_flags_and_disable();

    set(p, REG_INTERRUPTS, 0x00);

    // A 16550 without the A has FIFOs that lose bytes: only the 16550A says both FIFO bits are on.
    set(p, REG_FIFO, FCR_ON | FCR_TRIGGER8);
    p->fifo = (get(p, REG_IDENT) & IIR_FIFOS) == IIR_FIFOS;

    if(!p->fifo) set(p, REG_FIFO, 0x00);

    program_line(p);
    uart_ring_init(&p->received, p->received_data, RECEIVE_SIZE);
    uart_ring_init(&p->to_send, p->to_send_data, TRANSMIT_SIZE);
    uart_flow_configure(&p->flow, 0, UART_SIGNAL_ON, UART_SIGNAL_ON);
    program_modem(p);

    // What arrived before the port was set up belongs to nobody.
    for(int i = 0; i < 4 * FIFO_SIZE && (get(p, REG_LINE_STATUS) & LSR_DATA_READY); i++) get(p, REG_DATA);

    p->msr     = get(p, REG_MODEM_STATUS);
    p->started = true;

    if(p->irq) set(p, REG_INTERRUPTS, IER_ALL);

    cpu_restore_flags(flags);
}

/** The first COM number without a port, or SERIAL_PORTS. COM1 is 3F8h's alone, as the log writes there. */
static unsigned free_number(void)
{
    unsigned i = 1;

    while(i < SERIAL_PORTS && ports[i].present) i++;

    return i;
}

/** Gives PCI UARTs with I/O registers the COM numbers left, eight registers a port. */
static void find_pci(void)
{
    const pci_device *device;

    for(uint32_t n = 0; (device = pci_find_class(0x07, 0x00, 0xFF, n)) != NULL; n++)
    {
        pci_bar bar;

        if(!pci_read_bar(device, 0, &bar) || !bar.io)
        {
            klog("serial", "PCI UART %04x:%04x has no I/O registers, left alone", device->vendor_id, device->device_id);
            continue;
        }

        pci_enable(device);

        // Its legacy interrupt cannot be routed: it is polled, and the line is kept quiet.
        pci_write16(device, PCI_COMMAND, (uint16_t)(pci_read16(device, PCI_COMMAND) | PCI_COMMAND_NO_INTERRUPTS));

        for(uint64_t offset = 0; offset + 8 <= bar.size && offset < 8 * SERIAL_PORTS; offset += 8)
        {
            unsigned i = free_number();

            if(i == SERIAL_PORTS)
            {
                klog("serial", "no COM number left for PCI UART %04x:%04x", device->vendor_id, device->device_id);
                return;
            }

            port *p = &ports[i];

            p->io = (uint16_t)(bar.address + offset);

            if(!probe(p)) continue;

            p->present = true;
            p->irq     = 0;
            p->baud    = 9600;
            p->lcr     = 0x03;
            setup(p);
            klog("serial", "COM%u at %Xh, PCI %04x:%04x, polled, %s", i + 1, p->io, device->vendor_id,
                 device->device_id, p->fifo ? "16550A" : "16450");
        }
    }
}

/** Takes COM number @p index for a UART at @p io interrupting on @p irq (0 to poll it), when one answers there. */
static bool claim(unsigned index, uint16_t io, uint8_t irq)
{
    port *p = &ports[index];

    p->io  = io;
    p->irq = irq;

    // A missing UART may read as all ones or as zeros: only one whose scratch register keeps a value is there.
    p->present = probe(p);

    if(p->present && index)
    {
        p->baud = 9600;
        p->lcr  = 0x03;
    }

    return p->present;
}

/// Serial ports ACPI describes: their addresses and IRQs, and numbers from _UID.
#define ACPI_PORTS 8

static aml_serial acpi_ports[ACPI_PORTS];
static unsigned   acpi_count;

static void find_acpi(void)
{
    aml_namespace *ns = acpi_namespace();

    while(ns && acpi_count < ACPI_PORTS && aml_serial_find(ns, acpi_count, &acpi_ports[acpi_count])) acpi_count++;
}

/** The IRQ ACPI gives the port at @p io, or @p standard when it describes none there. */
static uint8_t acpi_irq(uint16_t io, uint8_t standard)
{
    for(unsigned i = 0; i < acpi_count; i++)
        if(acpi_ports[i].base == io) return acpi_ports[i].irq < 16 ? acpi_ports[i].irq : 0;

    return standard;
}

static bool is_standard(uint16_t io)
{
    for(unsigned i = 0; i < SERIAL_PORTS; i++)
        if(standard_io[i] == io) return true;

    return false;
}

/** Ports ACPI places elsewhere get the numbers left, the one their _UID says when it is free. */
static void claim_acpi(void)
{
    for(unsigned i = 0; i < acpi_count; i++)
    {
        const aml_serial *a = &acpi_ports[i];

        if(!a->base || is_standard(a->base)) continue;

        unsigned number =
            a->uid >= 2 && a->uid <= SERIAL_PORTS && !ports[a->uid - 1].present ? (unsigned)a->uid - 1 : free_number();

        if(number == SERIAL_PORTS)
            klog("serial", "no COM number left for the port at %Xh", a->base);
        else if(!claim(number, a->base, a->irq < 16 ? a->irq : 0))
            klog("serial", "no UART answers at %Xh, where ACPI puts one", a->base);
    }
}

void serial_start(void)
{
    find_acpi();

    for(unsigned i = 0; i < SERIAL_PORTS; i++) claim(i, standard_io[i], acpi_irq(standard_io[i], standard_irq[i]));

    claim_acpi();

    // The handlers come first, so an interrupt raised by setting a port up finds one. Ports whose IRQ cannot be had
    // are polled.
    uint16_t wanted = 0, installed = 0;

    for(unsigned i = 0; i < SERIAL_PORTS; i++)
        if(ports[i].present && ports[i].irq) wanted |= (uint16_t)(1u << ports[i].irq);

    for(uint8_t irq = 1; irq < 16; irq++)
        if((wanted & 1u << irq) && irq_install_isa(irq, interrupt)) installed |= (uint16_t)(1u << irq);

    for(unsigned i = 0; i < SERIAL_PORTS; i++)
    {
        port *p = &ports[i];

        if(!p->present) continue;

        if(!(installed & 1u << p->irq)) p->irq = 0;

        setup(p);

        if(p->irq)
            klog("serial", "COM%u at %Xh, IRQ %u, %s", i + 1, p->io, p->irq, p->fifo ? "16550A" : "16450");
        else
            klog("serial", "COM%u at %Xh, polled, %s", i + 1, p->io, p->fifo ? "16550A" : "16450");
    }

    find_pci();
    timer_on_tick(tick);
}

void serial_putc(char c)
{
    if(c == '\n') serial_putc('\r');

    port *p = &ports[0];

    if(!p->present) return;

    uint64_t flags = cpu_save_flags_and_disable();

    // What programs wrote before goes out first, so the log does not cut into it.
    if(p->started)
        for(int c2; (c2 = uart_ring_get(&p->to_send)) >= 0; p->sent++) put_polled(p, (uint8_t)c2);

    put_polled(p, (uint8_t)c);
    cpu_restore_flags(flags);
}

/** Takes a received byte, letting the other end go on when the ring has drained; with interrupts off. */
static int take(port *p)
{
    int c = uart_ring_get(&p->received);

    if(c >= 0 && p->flow.input_throttled)
    {
        follow_input(p);
        kick(p);
    }

    if(c >= 0) release(p);

    return c;
}

int serial_getc(void)
{
    port *p = &ports[0];

    if(!p->started)
    {
        uint8_t status = get(p, REG_LINE_STATUS);

        return status == 0xFF || !(status & LSR_DATA_READY) ? -1 : get(p, REG_DATA);
    }

    if(p->readers || (p->read_once && timer_ticks() - p->read_at < PROGRAM_HOLD)) return -1;

    uint64_t flags = cpu_save_flags_and_disable();
    int      c     = take(p);

    cpu_restore_flags(flags);

    return c;
}

static port *started(unsigned index) { return index < SERIAL_PORTS && ports[index].started ? &ports[index] : NULL; }

bool serial_present(unsigned index) { return started(index) != NULL; }

bool serial_listen(unsigned index, serial_listener listener, void *context)
{
    port *p = started(index);

    if(!p) return false;

    uint64_t flags = cpu_save_flags_and_disable();

    p->listener         = listener;
    p->listener_context = context;
    cpu_restore_flags(flags);

    return true;
}

/** Whether Ctrl-C or Ctrl-Break was pressed, leaving it for the break check after the syscall. */
static bool break_seen(void)
{
    if(con_break_pending()) return true;

    if(!con_check_break()) return false;

    con_stuff_break();

    return true;
}

int64_t serial_read(unsigned index, void *buffer, size_t length)
{
    port    *p   = started(index);
    uint8_t *out = buffer;
    int64_t  result;

    if(!p) return -(int64_t)DOS64_E_NOT_READY;

    if(!length) return 0;

    uint64_t since = timer_ticks();

    p->readers++;

    for(;;)
    {
        size_t   n     = 0;
        uint64_t flags = cpu_save_flags_and_disable();

        for(int c; n < length && (c = take(p)) >= 0;) out[n++] = (uint8_t)c;

        cpu_restore_flags(flags);

        if(n)
        {
            result = (int64_t)n;
            break;
        }

        // Nothing read: the break check after the syscall takes it.
        if(break_seen())
        {
            result = 0;
            break;
        }

        if(p->timeout && p->retry != DOS64_RETRY_CONTINUOUS && timer_ticks() - since >= p->timeout * 1000ull)
        {
            result = p->retry == DOS64_RETRY_READY ? 0 : -(int64_t)DOS64_E_NOT_READY;
            break;
        }

        kernel_wait();
    }

    p->readers--;
    p->read_at   = timer_ticks();
    p->read_once = true;

    return result;
}

int64_t serial_write(unsigned index, const void *buffer, size_t length)
{
    port          *p    = started(index);
    const uint8_t *in   = buffer;
    size_t         done = 0;

    if(!p) return -(int64_t)DOS64_E_NOT_READY;

    uint64_t since = timer_ticks();
    uint32_t sent  = p->sent;
    uint64_t wait  = p->timeout ? p->timeout * 1000ull : WRITE_WAIT;

    for(;;)
    {
        uint64_t flags = cpu_save_flags_and_disable();

        while(done < length && uart_ring_put(&p->to_send, in[done])) done++;

        kick(p);
        cpu_restore_flags(flags);

        if(done == length) return (int64_t)length;

        // The ring is full: wait while the port takes bytes, and until RETRY= says otherwise when it stops taking them.
        if(p->sent != sent)
        {
            sent  = p->sent;
            since = timer_ticks();
        }

        if(p->retry == DOS64_RETRY_CONTINUOUS)
        {
            if(break_seen()) return done ? (int64_t)done : -(int64_t)DOS64_E_NOT_READY;
        }
        else if(timer_ticks() - since >= wait)
        {
            if(p->retry == DOS64_RETRY_READY) return (int64_t)length;

            return done ? (int64_t)done : -(int64_t)DOS64_E_NOT_READY;
        }

        kernel_wait();
    }
}

bool serial_input_ready(unsigned index)
{
    port *p = started(index);

    return p && uart_ring_count(&p->received);
}

/** Waits up to @p milliseconds for everything written to have left the UART. */
static void drain(port *p, uint64_t milliseconds)
{
    uint64_t since = timer_ticks();

    while(timer_ticks() - since < milliseconds)
    {
        uint64_t flags = cpu_save_flags_and_disable();
        bool     empty = !uart_ring_count(&p->to_send) && (get(p, REG_LINE_STATUS) & LSR_IDLE);

        cpu_restore_flags(flags);

        if(empty) return;

        kernel_wait();
    }
}

int64_t serial_get(unsigned index, dos64_port_settings *out)
{
    if(index >= SERIAL_PORTS) return -(int64_t)DOS64_E_INVALID_PARAMETER;

    port     *p = &ports[index];
    uart_line line;

    uart_line_decode(p->started ? p->lcr : 0x03, &line);
    out->present     = p->started;
    out->address     = p->started ? p->io : standard_io[index];
    out->baud        = p->started ? p->baud : 9600;
    out->data_bits   = line.data_bits;
    out->stop_halves = line.stop_halves;
    out->parity      = line.parity;
    out->retry       = p->retry;

    if(!p->started) return 0;

    uint64_t flags = cpu_save_flags_and_disable();

    out->status       = (uint8_t)(get(p, REG_LINE_STATUS) | p->line_errors);
    out->modem_status = get(p, REG_MODEM_STATUS);
    out->flow         = p->flow.flags;
    out->rts          = p->flow.rts;
    out->dtr          = p->flow.dtr;
    out->irq          = p->irq;
    out->timeout      = p->timeout;
    out->unread       = (uint16_t)uart_ring_count(&p->received);
    out->unsent       = (uint16_t)uart_ring_count(&p->to_send);
    base_memcpy(out->errors, p->errors, sizeof(out->errors));
    p->line_errors = 0;
    cpu_restore_flags(flags);

    return 0;
}

int64_t serial_set(unsigned index, const dos64_port_settings *in)
{
    if(index >= SERIAL_PORTS) return -(int64_t)DOS64_E_INVALID_PARAMETER;

    port     *p    = &ports[index];
    uart_line line = {in->baud, in->data_bits, in->stop_halves, in->parity};
    uint16_t  divisor;
    uint8_t   lcr;

    if(in->retry > DOS64_RETRY_READY || in->flow & ~0x0F || in->rts > DOS64_SIGNAL_HANDSHAKE ||
       in->dtr > DOS64_SIGNAL_HANDSHAKE || in->timeout > 3600 || !uart_line_encode(&line, &divisor, &lcr))
        return -(int64_t)DOS64_E_INVALID_PARAMETER;

    if(!p->started) return -(int64_t)DOS64_E_NOT_READY;

    // What is on its way goes out as it was meant to.
    if(in->baud != p->baud || lcr != p->lcr) drain(p, 2000);

    uint64_t flags = cpu_save_flags_and_disable();

    p->baud    = in->baud;
    p->lcr     = lcr;
    p->retry   = in->retry;
    p->timeout = in->timeout;
    program_line(p);
    uart_flow_configure(&p->flow, in->flow, in->rts, in->dtr);
    follow_input(p);
    program_modem(p);
    p->msr = get(p, REG_MODEM_STATUS);
    kick(p);
    cpu_restore_flags(flags);

    return 0;
}

int64_t serial_break(unsigned index, unsigned milliseconds)
{
    port *p = started(index);

    if(!milliseconds || milliseconds > 10000) return -(int64_t)DOS64_E_INVALID_PARAMETER;

    if(!p) return -(int64_t)DOS64_E_NOT_READY;

    drain(p, 2000 + milliseconds);

    uint64_t flags = cpu_save_flags_and_disable();

    p->breaking = true;
    set(p, REG_LINE, (uint8_t)(p->lcr | LCR_BREAK));
    cpu_restore_flags(flags);
    timer_sleep(milliseconds);
    flags       = cpu_save_flags_and_disable();
    p->breaking = false;
    set(p, REG_LINE, p->lcr);
    kick(p);
    cpu_restore_flags(flags);

    return 0;
}
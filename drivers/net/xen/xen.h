// SPDX-License-Identifier: ISC
/*
 * This file is part of DOS64.
 * Copyright (c) 2015, 2016, 2017 Mike Belopuhov
 * Copyright (c) 2026 Natalia Portillo.
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
/**
 * @file xen.h
 * @brief XENNET.SYS's interface to Xen: hypercalls, event channels, grant references and the XenStore.
 *
 * What xen.c, ported from OpenBSD's xen(4) and its XenStore client (xen.c, xenstore.c and xenvar.h, ISC license, by
 * Mike Belopuhov), gives the netfront in xennet.c. There is one Xen, so its state is xen.c's own.
 */

#ifndef DOS64_XEN_H
#define DOS64_XEN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "xen_public.h"

/**
 * Finds Xen through CPUID, installs the hypercall page and maps the XenStore's page: false, with a log line saying
 * why, when the machine is not a Xen HVM guest or Xen does not answer.
 */
bool xen_init(void);

/** Sets the grant table up, after xen_init(): false when it cannot. */
bool xen_grant_table_init(void);

/**
 * Takes Xen's events by interrupt: maps the shared info page and has Xen call a vector of the driver's own for each
 * event, after xen_init(). False, with a log line, when it cannot.
 */
bool xen_events_init(void);

/** Calls @p handler, in the interrupt, for each event on @p port, which it unmasks: false when there is no room. */
bool xen_evtchn_bind(evtchn_port_t port, void (*handler)(void *context), void *context);

/** Lets domain @p domid read, and unless @p readonly write, the page at @p physical: its reference, or -1. */
int64_t xen_grant(uint64_t physical, domid_t domid, bool readonly);

/** An event channel to domain @p remote, for it to bind to: its port, or -1. */
int64_t xen_evtchn_alloc_unbound(domid_t remote);

/** Signals the other end of event channel @p port. */
void xen_evtchn_send(evtchn_port_t port);

/** Closes event channel @p port. */
void xen_evtchn_close(evtchn_port_t port);

/** Reads the XenStore node @p path into @p value, NUL-terminated: false when it is not there. */
bool xs_read(const char *path, char *value, size_t size);

/** Reads the XenStore node @p path as a decimal number: false when it is not there or not a number. */
bool xs_read_number(const char *path, uint64_t *value);

/** Writes @p value to the XenStore node @p path: false when it cannot. */
bool xs_write(const char *path, const char *value);

/** Writes @p value, in decimal, to the XenStore node @p path. */
bool xs_write_number(const char *path, uint64_t value);

/**
 * Lists the XenStore directory @p path into @p list, its entries one after another, each NUL-terminated: their count,
 * or -1 when it is not there.
 */
int xs_directory(const char *path, char *list, size_t size);

/**
 * Waits up to @p milliseconds for the XenStore node @p path to hold one of the XenBus states in @p states, a bit for
 * each: the state it ends at, or -1 when it cannot be read.
 */
int xs_wait_state(const char *path, unsigned states, unsigned milliseconds);

#endif
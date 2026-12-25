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
 * @file hgcm.c
 * @brief VirtualBox's VMM device and its HGCM calls: requests built in DMA memory and handed to the device (D400).
 *
 * An HGCM call's buffers are page lists (VirtualBox 3.0 and later), never linear addresses, so that the host reads
 * them by their physical pages whatever the guest's paging is: each buffer is copied into the device memory after the
 * request area, aligned to eight bytes, and its pages listed after the parameters. The host may answer an HGCM request
 * with VINF_HGCM_ASYNC_EXECUTE and finish it later, from another of its threads; its header's VMMDEV_HGCM_DONE then
 * tells it is over, which this file waits for, as the device raises no interrupt the guest has not asked for.
 */

#include "hgcm.h"

#include <base/string.h>

#define ALIGN8(x) (((x) + 7u) & ~(size_t)7u)

size_t hgcm_capacity(const vmmdev_link *link)
{ return link->size > VMMDEV_REQUEST_AREA ? link->size - VMMDEV_REQUEST_AREA : 0; }

static void header_init(vmmdev_header *header, uint32_t size, uint32_t type)
{
    header->size      = size;
    header->version   = VMMDEV_REQUEST_VERSION;
    header->type      = type;
    header->rc        = VERR_GENERAL_FAILURE;
    header->reserved  = 0;
    header->requestor = 0;
}

static uint32_t flags_of(const vmmdev_hgcm_header *header) { return __atomic_load_n(&header->flags, __ATOMIC_ACQUIRE); }

/** Hands the request at the start of the memory to the device and, for HGCM's, waits until the host finished it. */
static int32_t perform(vmmdev_link *link, bool hgcm)
{
    vmmdev_header *header = (vmmdev_header *)link->memory;

    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    link->submit(link->context, link->physical);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);

    int32_t rc = __atomic_load_n(&header->rc, __ATOMIC_ACQUIRE);

    if(!hgcm || rc != VINF_HGCM_ASYNC_EXECUTE) return rc;

    vmmdev_hgcm_header *h = (vmmdev_hgcm_header *)link->memory;

    while(!(flags_of(h) & VMMDEV_HGCM_DONE))
        if(link->pause) link->pause(link->context);

    return VINF_SUCCESS;
}

int32_t vmmdev_report_guest(vmmdev_link *link)
{
    vmmdev_guest_info *request = (vmmdev_guest_info *)link->memory;

    base_memset(request, 0, sizeof(*request));
    header_init(&request->header, sizeof(*request), VMMDEV_REPORT_GUEST_INFO);
    request->interface_version = VMMDEV_VERSION;
    request->os_type           = VMMDEV_OS_DOS;
    return perform(link, false);
}

int32_t vmmdev_get_host_version(vmmdev_link *link, vmmdev_host_version *out)
{
    vmmdev_host_version *request = (vmmdev_host_version *)link->memory;

    base_memset(request, 0, sizeof(*request));
    header_init(&request->header, sizeof(*request), VMMDEV_GET_HOST_VERSION);

    int32_t rc = perform(link, false);

    if(rc >= 0) base_memcpy(out, request, sizeof(*out));

    return rc;
}

int32_t hgcm_connect(vmmdev_link *link, const char *service, uint32_t *client)
{
    vmmdev_hgcm_connect *request = (vmmdev_hgcm_connect *)link->memory;

    base_memset(request, 0, sizeof(*request));
    header_init(&request->header.header, sizeof(*request), VMMDEV_HGCM_CONNECT);
    request->location = VMMDEV_HGCM_LOCATION_HOST;
    base_strlcpy(request->service, service, sizeof(request->service));

    int32_t rc = perform(link, true);

    if(rc < 0) return rc;

    rc = request->header.result;

    if(rc >= 0) *client = request->client;

    return rc;
}

int32_t hgcm_disconnect(vmmdev_link *link, uint32_t client)
{
    vmmdev_hgcm_disconnect *request = (vmmdev_hgcm_disconnect *)link->memory;

    base_memset(request, 0, sizeof(*request));
    header_init(&request->header.header, sizeof(*request), VMMDEV_HGCM_DISCONNECT);
    request->client = client;

    int32_t rc = perform(link, true);

    return rc < 0 ? rc : request->header.result;
}

static bool is_buffer(hgcm_kind kind) { return kind == HGCM_IN || kind == HGCM_OUT || kind == HGCM_IN_OUT; }

int32_t hgcm_call(vmmdev_link *link, uint32_t client, uint32_t function, hgcm_parm *parms, uint32_t count)
{
    if(count > HGCM_PARAMETERS_MAX) return VERR_INVALID_PARAMETER;

    vmmdev_hgcm_call *request    = (vmmdev_hgcm_call *)link->memory;
    hgcm_parameter   *parameters = (hgcm_parameter *)(request + 1);
    size_t            lists      = sizeof(*request) + count * sizeof(hgcm_parameter);  // Where page lists go.
    size_t            data       = 0;                                                  // Into the data area.
    size_t            capacity   = hgcm_capacity(link);
    size_t            places[HGCM_PARAMETERS_MAX];

    // The buffers must fit the data area, and their page lists the request area.
    for(uint32_t i = 0; i < count; i++)
    {
        places[i] = data;

        if(!is_buffer(parms[i].kind)) continue;

        if(data > capacity || parms[i].size > capacity - data) return VERR_BUFFER_OVERFLOW;

        uint64_t start = link->physical + VMMDEV_REQUEST_AREA + data;
        uint32_t pages =
            (uint32_t)(((start & (VMMDEV_PAGE_SIZE - 1)) + parms[i].size + VMMDEV_PAGE_SIZE - 1) / VMMDEV_PAGE_SIZE);

        if(!pages) pages = 1;

        lists += sizeof(hgcm_page_list) + pages * sizeof(uint64_t);
        data = ALIGN8(data + parms[i].size);

        if(lists > VMMDEV_REQUEST_AREA) return VERR_BUFFER_OVERFLOW;
    }

    base_memset(request, 0, sizeof(*request) + count * sizeof(hgcm_parameter));
    request->client   = client;
    request->function = function;
    request->count    = count;

    size_t at = sizeof(*request) + count * sizeof(hgcm_parameter);

    for(uint32_t i = 0; i < count; i++)
    {
        hgcm_parameter *p = &parameters[i];

        switch(parms[i].kind)
        {
            case HGCM_U32:
                p->type      = HGCM_PARAMETER_32BIT;
                p->u.value32 = parms[i].value32;
                break;
            case HGCM_U64:
                p->type      = HGCM_PARAMETER_64BIT;
                p->u.value64 = parms[i].value64;
                break;
            case HGCM_NONE:
                // No buffer: a linear address of 0 bytes at 0, which the host takes as none, as it refuses an empty
                // page list.
                p->type = HGCM_PARAMETER_LINADDR;
                break;
            default:
            {
                uint8_t        *copy  = link->memory + VMMDEV_REQUEST_AREA + places[i];
                uint64_t        start = link->physical + VMMDEV_REQUEST_AREA + places[i];
                hgcm_page_list *list  = (hgcm_page_list *)(link->memory + at);
                uint32_t        first = (uint32_t)(start & (VMMDEV_PAGE_SIZE - 1));
                uint32_t        pages = (first + parms[i].size + VMMDEV_PAGE_SIZE - 1) / VMMDEV_PAGE_SIZE;

                if(!pages) pages = 1;

                if(parms[i].kind == HGCM_OUT)
                    base_memset(copy, 0, parms[i].size);
                else if(parms[i].size)
                    base_memcpy(copy, parms[i].data, parms[i].size);

                list->flags        = parms[i].kind == HGCM_IN    ? HGCM_TO_HOST
                                     : parms[i].kind == HGCM_OUT ? HGCM_FROM_HOST
                                                                 : HGCM_TO_HOST | HGCM_FROM_HOST;
                list->first_offset = (uint16_t)first;
                list->count        = (uint16_t)pages;

                for(uint32_t page = 0; page < pages; page++)
                    list->pages[page] = (start & ~(uint64_t)(VMMDEV_PAGE_SIZE - 1)) + (uint64_t)page * VMMDEV_PAGE_SIZE;

                p->type               = HGCM_PARAMETER_PAGE_LIST;
                p->u.page_list.size   = parms[i].size;
                p->u.page_list.offset = (uint32_t)at;
                at += sizeof(hgcm_page_list) + pages * sizeof(uint64_t);
                break;
            }
        }
    }

    header_init(&request->header.header, (uint32_t)at, VMMDEV_HGCM_CALL64);

    int32_t rc = perform(link, true);

    if(rc < 0) return rc;

    // What the host gives back: values, the sizes it used, and the buffers it wrote.
    for(uint32_t i = 0; i < count; i++)
    {
        const hgcm_parameter *p = &parameters[i];

        switch(parms[i].kind)
        {
            case HGCM_U32:
                parms[i].value32 = p->u.value32;
                break;
            case HGCM_U64:
                parms[i].value64 = p->u.value64;
                break;
            case HGCM_NONE:
                break;
            default:
            {
                uint32_t used = p->u.page_list.size < parms[i].size ? p->u.page_list.size : parms[i].size;

                if(parms[i].kind != HGCM_IN && parms[i].size)
                    base_memcpy(parms[i].data, link->memory + VMMDEV_REQUEST_AREA + places[i], parms[i].size);

                parms[i].size = used;
                break;
            }
        }
    }

    return request->header.result;
}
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
 * @file usb.h
 * @brief USB descriptors and requests, and walking a configuration descriptor.
 */

#ifndef DOS64_USB_USB_H
#define DOS64_USB_USB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/// Descriptor types.
#define USB_DESCRIPTOR_DEVICE        1
#define USB_DESCRIPTOR_CONFIGURATION 2
#define USB_DESCRIPTOR_STRING        3
#define USB_DESCRIPTOR_INTERFACE     4
#define USB_DESCRIPTOR_ENDPOINT      5
#define USB_DESCRIPTOR_HID           0x21
#define USB_DESCRIPTOR_REPORT        0x22
#define USB_DESCRIPTOR_HUB           0x29
#define USB_DESCRIPTOR_SS_HUB        0x2A
#define USB_DESCRIPTOR_SS_COMPANION  0x30
#define USB_DESCRIPTOR_PIPE_USAGE    0x24  ///< UAS's pipe usage descriptor, after each of its endpoints.

/// Standard requests.
#define USB_REQUEST_GET_STATUS        0
#define USB_REQUEST_CLEAR_FEATURE     1
#define USB_REQUEST_SET_FEATURE       3
#define USB_REQUEST_SET_ADDRESS       5
#define USB_REQUEST_GET_DESCRIPTOR    6
#define USB_REQUEST_SET_CONFIGURATION 9
#define USB_REQUEST_SET_INTERFACE     11

/// bmRequestType.
#define USB_TYPE_IN        0x80
#define USB_TYPE_CLASS     0x20
#define USB_TYPE_INTERFACE 0x01
#define USB_TYPE_ENDPOINT  0x02
#define USB_TYPE_OTHER     0x03

/// Classes.
#define USB_CLASS_HID     0x03
#define USB_CLASS_STORAGE 0x08
#define USB_CLASS_HUB     0x09

/// Endpoint attributes' transfer types.
#define USB_ENDPOINT_CONTROL     0
#define USB_ENDPOINT_ISOCHRONOUS 1
#define USB_ENDPOINT_BULK        2
#define USB_ENDPOINT_INTERRUPT   3

    /** A SETUP packet. */
    typedef struct __attribute__((packed))
    {
        uint8_t  request_type;
        uint8_t  request;
        uint16_t value;
        uint16_t index;
        uint16_t length;
    } usb_setup;

    typedef struct __attribute__((packed))
    {
        uint8_t  length;
        uint8_t  type;
        uint16_t usb;
        uint8_t  device_class;
        uint8_t  device_subclass;
        uint8_t  device_protocol;
        uint8_t  max_packet0;
        uint16_t vendor;
        uint16_t product;
        uint16_t release;
        uint8_t  manufacturer;
        uint8_t  product_string;
        uint8_t  serial;
        uint8_t  configurations;
    } usb_device_descriptor;

    typedef struct __attribute__((packed))
    {
        uint8_t  length;
        uint8_t  type;
        uint16_t total_length;
        uint8_t  interfaces;
        uint8_t  value;
        uint8_t  string;
        uint8_t  attributes;
        uint8_t  max_power;
    } usb_config_descriptor;

    /** An endpoint, as the configuration describes it. */
    typedef struct
    {
        uint8_t  address;  ///< Number, and 0x80 for IN.
        uint8_t  type;     ///< USB_ENDPOINT_*.
        uint16_t max_packet;
        uint8_t  interval;
        uint8_t  max_burst;    ///< SuperSpeed companion's bMaxBurst.
        uint8_t  max_streams;  ///< SuperSpeed companion's MaxStreams, for bulk: 2^n streams, 0 for none.
        uint8_t  pipe;         ///< Mass storage: UAS's pipe ID from its pipe usage descriptor, 0 without one.
        uint16_t streams;      ///< Set by a driver before configuring it: the streams it wants, 0 for none.
    } usb_endpoint;

    /** An interface of a configuration, with its endpoints and class descriptor. */
    typedef struct
    {
        uint8_t      number;
        uint8_t      alternate;
        uint8_t      interface_class;
        uint8_t      subclass;
        uint8_t      protocol;
        uint8_t      endpoint_count;
        usb_endpoint endpoints[8];
        uint16_t     report_length;  ///< HID: the report descriptor's length, 0 otherwise.
    } usb_interface;

    /**
     * The @p index-th interface (counting alternate settings 0 only) of a configuration descriptor of @p length bytes.
     * False when there are no more.
     */
    bool usb_config_interface(const uint8_t *config, size_t length, unsigned index, usb_interface *out);

    /**
     * Alternate setting @p alternate of interface @p number in a configuration descriptor of @p length bytes. False
     * when the interface has no such setting.
     */
    bool usb_config_setting(const uint8_t *config, size_t length, uint8_t number, uint8_t alternate,
                            usb_interface *out);

#ifdef __cplusplus
}
#endif

#endif  // DOS64_USB_USB_H
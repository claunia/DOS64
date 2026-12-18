#!/usr/bin/env bash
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
# Makes a USB network device for USBNET.SYS on the host, to pass through to the VM: a Linux USB gadget (CDC-NCM, or
# CDC-ECM or RNDIS with FUNCTION=ecm or rndis) on dummy_hcd, whose host end is usb0 at 192.168.77.1 with a DHCP server
# (dnsmasq) giving 192.168.77.50 to .60. Run as root: usb-gadget.sh up, then start the VM with
#   EXTRA="-device qemu-xhci,id=xhci -device usb-host,bus=xhci.0,vendorid=0x1d6b,productid=0x0104"
# after making the gadget's /dev/bus/usb node readable by the user running QEMU; usb-gadget.sh unplug and plug take the
# device away and bring it back; usb-gadget.sh down removes it all.

set -euo pipefail

gadget=/sys/kernel/config/usb_gadget/dos64net
function="${FUNCTION:-ncm}"
pidfile=/run/dos64-usb-gadget.pid

case "${1:-}" in
    up)
        modprobe libcomposite
        modprobe dummy_hcd
        mountpoint -q /sys/kernel/config || mount -t configfs none /sys/kernel/config
        mkdir -p "$gadget/strings/0x409" "$gadget/functions/$function.usb0" "$gadget/configs/c.1/strings/0x409"
        cd "$gadget"
        echo 0x1d6b > idVendor
        echo 0x0104 > idProduct
        echo 0x0200 > bcdUSB
        echo DOS64NET1 > strings/0x409/serialnumber
        echo DOS64 > strings/0x409/manufacturer
        echo "USBNET test gadget" > strings/0x409/product
        echo 02:00:00:77:00:02 > "functions/$function.usb0/host_addr"
        echo 02:00:00:77:00:01 > "functions/$function.usb0/dev_addr"
        echo "$function" > configs/c.1/strings/0x409/configuration
        ln -sf "$gadget/functions/$function.usb0" configs/c.1/
        ls /sys/class/udc | head -n 1 > UDC
        interface="$(cat "functions/$function.usb0/ifname")"
        ip addr add 192.168.77.1/24 dev "$interface" 2> /dev/null || true
        ip link set "$interface" up
        dnsmasq --conf-file=/dev/null --interface="$interface" --bind-interfaces --except-interface=lo --port=0 \
            --dhcp-range=192.168.77.50,192.168.77.60,1h --pid-file="$pidfile"
        sleep 1
        echo "usb-gadget.sh: $function gadget on $interface, 192.168.77.1; its node: $(lsusb -d 1d6b:0104)"
        ;;
    unplug)
        echo "" > "$gadget/UDC"
        ;;
    plug)
        ls /sys/class/udc | head -n 1 > "$gadget/UDC"
        interface="$(cat "$gadget/functions/$function.usb0/ifname")"
        ip addr add 192.168.77.1/24 dev "$interface" 2> /dev/null || true
        ip link set "$interface" up
        ;;
    down)
        [ -f "$pidfile" ] && kill "$(cat "$pidfile")" 2> /dev/null || true
        rm -f "$pidfile"
        if [ -d "$gadget" ]; then
            echo "" > "$gadget/UDC" 2> /dev/null || true
            rm -f "$gadget/configs/c.1/$function.usb0"
            rmdir "$gadget/configs/c.1/strings/0x409" "$gadget/configs/c.1" "$gadget/functions/$function.usb0" \
                "$gadget/strings/0x409" "$gadget"
        fi
        rmmod "usb_f_$function" dummy_hcd 2> /dev/null || true
        ;;
    *)
        echo "usage: usb-gadget.sh up|unplug|plug|down" >&2
        exit 1
        ;;
esac
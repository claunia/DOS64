#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of DOS64.
# Copyright (c) 2027 Natalia Portillo.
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
# Runs NETTEST MULTICAST on DOS64 with each network card QEMU and LEMU emulate, its driver loaded by CONFIG.SYS: the
# card is on a hub with QEMU's user network, for DHCP, and with multicast-peer.py, which is the other host. Each card
# passes when DOS64 receives the peer's datagram to the group, and the peer DOS64's datagram and its IGMP report and
# leave.
#
# Usage: tests/lemu/m15-network/multicast.sh [card...]
#
# Environment:
#   PRESET  build preset whose packages to use (default: uefi-debug)
#   QEMU    LEMU's qemu-system-x86_64, which has cards QEMU does not

set -uo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
preset="${PRESET:-uefi-debug}"
qemu="${QEMU:-$HOME/Development/lemu/build-x86_64/qemu-system-x86_64}"
state="$root/build/$preset/lemu"
base="$state/multicast.img"

# Each card, and CONFIG.SYS's line for its driver.
declare -A drivers=(
    [3c905c]=3C905 [bcm5701]=TG3 [bcm5704]=TG3
    [e1000]=E1000 [e1000-82543gc]=E1000 [e1000-82544gc]=E1000 [e1000-82545em]=E1000 [e1000e]=E1000E
    [i82550]=EEPRO100 [i82551]=EEPRO100 [i82557a]=EEPRO100 [i82557b]=EEPRO100 [i82557c]=EEPRO100
    [i82558a]=EEPRO100 [i82558b]=EEPRO100 [i82559a]=EEPRO100 [i82559b]=EEPRO100 [i82559c]=EEPRO100
    [i82559er]=EEPRO100 [i82562]=EEPRO100 [i82801]=EEPRO100
    [igb]=IGB [ne2k_pci]=NE2000 [ne2k_isa]="NE2000 /IO:300 /IRQ:9" [pcnet]=PCNET [rocker]=ROCKER [rtl8139]=RTL8139
    [tulip]=TULIP [tulip-21041]=TULIP [usb-net]=USBNET [via-rhine]=RHINE
    [virtio-net-pci]=VIRTIO [virtio-net-pci-transitional]=VIRTIO [virtio-net-pci-non-transitional]=VIRTIO
    [vmxnet3]=VMXNET3 [wd8003]="WD8003 /IO:280 /IRQ:3 /MEM:D000" [xen-net-device]=XENNET
)

cards=("$@")
[ ${#cards[@]} -gt 0 ] || mapfile -t cards < <(printf '%s\n' "${!drivers[@]}" | sort)

if [ -r /dev/kvm ] && [ -w /dev/kvm ]; then
    accel=(-accel kvm -cpu host)
else
    accel=(-accel tcg)
fi

mkdir -p "$state"
PRESET="$preset" "$root/tests/lemu/vms/make-disk.sh" "$base" >/dev/null || exit 1
failures=0

for card in "${cards[@]}"; do
    driver="${drivers[$card]:-}"

    if [ -z "$driver" ]; then
        echo "Unknown card $card; one of: ${!drivers[*]}" >&2
        exit 2
    fi

    disk="$state/multicast-run.img"
    log="$state/multicast-$card.log"
    peer_log="$state/multicast-$card-peer.log"
    cp "$base" "$disk"
    cp "${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}" "$state/multicast-vars.fd"
    read -r module settings <<<"$driver"
    printf 'DEVICE=C:\\DOS64\\%s.SYS %s\r\n' "$module" "$settings" >"$state/multicast-config.sys"
    printf '%s\r\n' '@ECHO OFF' 'PATH C:\DOS64' 'IPCONFIG /RENEW >& AUX' 'IPCONFIG >& AUX' \
        'C:\TESTS\NETTEST MULTICAST >& AUX' 'REBOOT /P' >"$state/multicast-autoexec.bat"
    mcopy -o -i "$disk@@1M" "$state/multicast-config.sys" ::/CONFIG.SYS || exit 1
    mcopy -o -i "$disk@@1M" "$state/multicast-autoexec.bat" ::/AUTOEXEC.BAT || exit 1

    python3 -I -u "$root/tests/lemu/m15-network/multicast-peer.py" >"$peer_log" &
    peer=$!

    machine=(-machine q35)
    extra=()
    device="$card,netdev=h2"

    case $card in
        ne2k_isa) device="ne2k_isa,netdev=h2,iobase=0x300,irq=9" ;;
        wd8003) device="wd8003,netdev=h2,iobase=0x280,irq=3" ;;
        rocker) device='{"driver":"rocker","name":"sw1","ports":["h2"]}' ;;
        usb-net)
            extra=(-device qemu-xhci)
            device="usb-net,netdev=h2"
            ;;
        xen-net-device) accel=(-accel "kvm,xen-version=0x4000a,kernel-irqchip=split" -cpu host) ;;
    esac

    timeout "${TIMEOUT:-90}" "$qemu" -name "dos64-multicast" "${machine[@]}" "${accel[@]}" -m 1024 -display none \
        -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}" \
        -drive "if=pflash,format=raw,file=$state/multicast-vars.fd" -serial "file:$log" -device ahci,id=ahci \
        -drive "if=none,id=boot,format=raw,file=$disk" -device ide-hd,drive=boot,bus=ahci.0,bootindex=0 \
        -netdev user,id=user -netdev socket,id=wire,udp=127.0.0.1:5310,localaddr=127.0.0.1:5311 \
        -netdev hubport,hubid=0,id=h0,netdev=user -netdev hubport,hubid=0,id=h1,netdev=wire \
        -netdev hubport,hubid=0,id=h2 "${extra[@]}" -device "$device"
    kill "$peer" 2>/dev/null
    wait "$peer" 2>/dev/null

    if grep -q '^NETTEST: passed' "$log" && grep -q '^"hello" to the group' "$peer_log" &&
        grep -q '^IGMP report for 239.1.2.3' "$peer_log" && grep -q '^IGMP leave for 239.1.2.3' "$peer_log"; then
        echo "ok   $card"
    else
        echo "FAIL $card (see $log and $peer_log)"
        failures=$((failures + 1))
    fi
done

rm -f "$base" "$state/multicast-run.img"
[ "$failures" -eq 0 ] && echo PASS || echo "$failures FAILED"
exit "$failures"
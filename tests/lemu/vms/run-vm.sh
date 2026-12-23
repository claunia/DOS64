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
# Starts a DOS64 test VM under LEMU, so that the LEMU MCP tools can drive it.
#
# Usage: tests/lemu/vms/run-vm.sh <variant> [extra QEMU arguments...]
#
# Variants:
#   disk     boots build/<preset>/images/dos64-usb.img, or DISK_IMAGE, from an AHCI hard disk
#   cdrom    boots build/<preset>/images/dos64-dvd.iso from an AHCI CD-ROM drive
#   storage  boots the disk like disk, with the M4 test disks (see tests/lemu/m4-storage) and dos64-dvd.iso on the
#            same AHCI controller
#   usb      boots the disk like disk, without PS/2, with an xHCI controller, a USB keyboard, a hub with another
#            keyboard, a mouse and a tablet, and a flash drive, build/<preset>/lemu/usb-stick.img (64 MiB, one FAT
#            partition), made when missing (see tests/lemu/m11-hardware)
#   usb-boot boots the disk from a USB flash drive, without PS/2 and with no AHCI disk
#   ohci     boots the disk like disk, without PS/2, with an OHCI controller, a USB keyboard and a hub with another
#            keyboard (see tests/lemu/m11-hardware)
#   uhci     boots the disk like disk, without PS/2, with a PIIX3 UHCI controller, a USB keyboard, and a hub with
#            another keyboard, a mouse and a flash drive, build/<preset>/lemu/uhci-stick.img (8 MiB, FAT without a
#            partition table, with HELLO.TXT and a 1 MiB BIG.BIN), made when missing (see tests/lemu/m11-hardware)
#   ehci     boots the disk like disk, without PS/2, with an ICH9 EHCI controller and its two UHCI companions, a
#            high speed USB keyboard and a full speed hub (see tests/lemu/m11-hardware)
#   uas      boots the disk like disk, with a USB Attached SCSI disk on xHCI (USB 3, with streams) and another on
#            EHCI (USB 2, without), each with two units, one FAT and one exFAT partition, build/<preset>/lemu/uas*.img,
#            made when missing (see tests/lemu/m27-usb)
#   install-usb
#            boots the disk from a USB flash drive on xHCI, with a blank 2 GiB disk on AHCI,
#            build/<preset>/lemu/install.img, made when missing, to install DOS64 on with SETUP; delete it for a
#            fresh one
#   install-dvd
#            boots dos64-dvd.iso from an AHCI CD-ROM drive, with the same blank disk, install.img
#   installed
#            boots install.img, once SETUP has installed DOS64 on it
#   m5-floppy, m5-fat16, m5-fat32, m5-exfat, m5-cdrom
#            boot the M5 filesystem images (see tests/lemu/m5-filesystems); m5-floppy also attaches a copy of the
#            floppy as an AHCI disk, as the kernel has no USB driver yet
#   blank    boots the disk like disk, with a blank 1 GiB second disk, build/<preset>/lemu/blank.img, made when
#            missing; delete it for a fresh one (see tests/lemu/m10-utilities)
#   software boots the disk like disk, with the games the tester supplies as a second disk (D:),
#            build/<preset>/lemu/m12-software.img, made by tests/lemu/m12-vdm/make-software.sh
#   matrix   boots the disk like disk, with the DPMI test matrix's programs as a second disk (D:),
#            build/<preset>/lemu/m13-matrix.img, made by tests/lemu/m13-dpmi/make-matrix.sh
#   shell    boots build/<preset>/lemu/shell.img, which runs the shell test suite and powers off (see
#            tests/lemu/shell)
#   nvme     boots the disk from an NVMe drive, with no AHCI disk, and adds a second NVMe controller with two
#            namespaces: build/<preset>/lemu/nvme-ns1.img (256 MiB, 512-byte sectors) and nvme-ns2.img (64 MiB,
#            4096-byte sectors), each with one unformatted FAT partition, made when missing; delete them for fresh ones
#   nvme-shell
#            boots shell.img from an NVMe drive, like shell
#   net      boots the disk like disk, with a network card on QEMU's user network (NIC_MODEL, virtio-net-pci by
#            default) whose 10.0.2.100 port 445 reaches the host's port SMB_PORT, where
#            tests/lemu/m15-network/start-samba.sh serves a share (see tests/lemu/m15-network)
#
# Environment:
#   DISK_IMAGE  the disk the variants boot, as a copy that a test has changed, or a disk made by make-disk.sh
#               (default: build/<preset>/images/dos64-usb.img, the USB image, whose start-up menu starts it live
#               after ten seconds, or at once with Enter)
#   DVD_IMAGE   the DVD the variants use (default: build/<preset>/images/dos64-dvd.iso)
#   LEMU_QEMU   LEMU's qemu-system-x86_64 (default: qemu-system-x86_64 from PATH; a stock QEMU runs the VM, but the
#               LEMU MCP tools will not see it)
#   PRESET      build preset whose images to use (default: uefi-debug)
#   OVMF_CODE   OVMF firmware code (default: /usr/share/edk2/x64/OVMF_CODE.4m.fd)
#   OVMF_VARS   OVMF variable store template (default: /usr/share/edk2/x64/OVMF_VARS.4m.fd)
#   DISPLAY_UI  QEMU display, such as sdl or gtk (default: none; LEMU screenshots work without a window)
#   NIC_MODEL   net variant: QEMU's card, such as e1000, e1000e, rtl8139 or rocker (a switch, one port; default:
#               virtio-net-pci)
#   SMB_PORT    net variant: the host's port the guest's 10.0.2.100:445 reaches (default: 4445)
#   NET_HOSTFWD net variant: a host forward, such as tcp:127.0.0.1:4450-:445, to reach a server in the guest
#   AUDIO       sound for any variant, one or more of: hda (Intel HDA with a duplex codec), ac97, pcspk (the PC
#               speaker) and usb (QEMU's usb-audio, a USB Audio Class 1 speaker, on the variant's USB controller:
#               xHCI, OHCI, UHCI or EHCI, or an xHCI controller of its own), separated by blanks; what they play goes
#               to AUDIO_WAV (default: build/<preset>/lemu/audio.wav), which LEMU's sound tool or a script can check
#   USB_AUDIO_BUS
#               AUDIO=usb: the QEMU bus to plug usb-audio into, such as uhci.0 or hub.0 (default: the variant's
#               controller); with USB_AUDIO_BUS=none it is left out, to be plugged in later with QMP's device_add
#   AUDIO_DRIVER QEMU's audio backend for it: wav (default), which keeps what it plays but records nothing, or none,
#               which records silence, for recording tests
#   BAD_SECTORS blank variant: sectors of the second disk that fail to read, separated by blanks, for SCANDISK's
#               surface scan (default: none)
#   COM2        any variant: QEMU's character device for COM2, such as tcp:127.0.0.1:5102,nodelay=on to join it to
#               another computer's serial port, for FILELINK (default: the file <variant>-com2.log)
#   USB_HOST    any variant: the host's USB devices to pass through, as vendor:product in hexadecimal (lsusb's ID),
#               separated by blanks, on an xHCI controller of their own, such as a USB CD drive with an audio CD.
#               The user running the VM needs to write the device's /dev/bus/usb node: as root, setfacl -m
#               u:<user>:rw /dev/bus/usb/<bus>/<device>, until it is unplugged; and QEMU needs libusb, which a LEMU
#               build has after meson configure -Dlibusb=enabled in its build directory (default: none)
#   KVM         any variant: 1 runs the VM with KVM and the host's CPU (-accel kvm -cpu host), 0 with QEMU's own CPU,
#               which LEMU's debugging tools step and stop best in; without KVM, programs run about ten times slower
#               and the VDM's sound has gaps (default: 1 when /dev/kvm can be opened, else 0)
#
# The VM is named dos64-<variant>. COM1 is also logged to build/<preset>/lemu/<variant>-serial.log, COM2 goes to
# <variant>-com2.log for the tests of the COMn devices, and each variant
# keeps its own copy of the UEFI variables in build/<preset>/lemu/<variant>-vars.fd.
# The disks the variants make stay there too, as the scenarios' do, until tests/lemu/vms/clean.sh deletes them: with
# their names once a scenario has passed, or everything with --all.

set -euo pipefail

root="$(git -C "$(dirname "$0")" rev-parse --show-toplevel)"
variant="${1:-}"

if [ -z "$variant" ]; then
    sed -n '20,112p' "$0"
    exit 2
fi

shift

qemu="${LEMU_QEMU:-qemu-system-x86_64}"
preset="${PRESET:-uefi-debug}"
ovmf_code="${OVMF_CODE:-/usr/share/edk2/x64/OVMF_CODE.4m.fd}"
ovmf_vars="${OVMF_VARS:-/usr/share/edk2/x64/OVMF_VARS.4m.fd}"
images="$root/build/$preset/images"
disk="${DISK_IMAGE:-$images/dos64-usb.img}"
dvd="${DVD_IMAGE:-$images/dos64-dvd.iso}"
state="$root/build/$preset/lemu"

mkdir -p "$state"

vars="$state/$variant-vars.fd"
[ -f "$vars" ] || cp "$ovmf_vars" "$vars"

args=(
    -name "dos64-$variant"
    -machine q35
    -m 512
    -display "${DISPLAY_UI:-none}"
    -drive "if=pflash,format=raw,readonly=on,file=$ovmf_code"
    -drive "if=pflash,format=raw,file=$vars"
    -serial "file:$state/$variant-serial.log"
    -serial "${COM2:-file:$state/$variant-com2.log}"
    -device ahci,id=ahci
)

# KVM when it is there: the host's CPU, at its speed.
if [ "${KVM:-$([ -r /dev/kvm ] && [ -w /dev/kvm ] && echo 1 || echo 0)}" = 1 ]; then
    args+=(-accel kvm -cpu host)
fi

case "$variant" in
    disk)
        args+=(-drive "if=none,id=disk0,format=raw,file=$disk"
            -device ide-hd,drive=disk0,bus=ahci.0)
        ;;
    usb)
        # No PS/2: an xHCI controller with a keyboard, and a hub with another (see tests/lemu/m11-hardware).
        args+=(-machine q35,i8042=off
            -drive "if=none,id=disk0,format=raw,file=$disk"
            -device ide-hd,drive=disk0,bus=ahci.0
            -device qemu-xhci,id=xhci -device usb-kbd,bus=xhci.0,port=1
            -device usb-hub,bus=xhci.0,port=2,id=hub -device usb-kbd,bus=xhci.0,port=2.1
            -device usb-mouse,bus=xhci.0,port=2.2,id=mouse -device usb-tablet,bus=xhci.0,port=2.4,id=tablet)

        # A flash drive: one FAT partition with HELLO.TXT.
        if [ ! -f "$state/usb-stick.img" ]; then
            truncate -s 64M "$state/usb-stick.img"
            echo 'start=2048, type=6' | sfdisk -q "$state/usb-stick.img"
            mformat -i "$state/usb-stick.img@@1M" -T 129024 -h 16 -s 63 -v STICK ::
            printf 'Hello from the USB stick\r\n' | mcopy -i "$state/usb-stick.img@@1M" - ::/HELLO.TXT
        fi

        args+=(-drive "if=none,id=stick,format=raw,file=$state/usb-stick.img"
            -device usb-storage,bus=xhci.0,port=3,drive=stick,id=stick)
        ;;
    usb-boot)
        # Started from a USB flash drive, with no disk on AHCI.
        args+=(-machine q35,i8042=off
            -drive "if=none,id=disk0,format=raw,file=$disk"
            -device qemu-xhci,id=xhci -device usb-kbd,bus=xhci.0
            -device usb-storage,bus=xhci.0,drive=disk0,bootindex=0)
        ;;
    ohci)
        # No PS/2: an OHCI controller with a keyboard, and a hub with another (see tests/lemu/m11-hardware).
        args+=(-machine q35,i8042=off
            -drive "if=none,id=disk0,format=raw,file=$disk"
            -device ide-hd,drive=disk0,bus=ahci.0
            -device pci-ohci,id=ohci -device usb-kbd,bus=ohci.0,port=1,id=k1
            -device usb-hub,bus=ohci.0,port=2,id=hub -device usb-kbd,bus=ohci.0,port=2.1)
        ;;
    uhci)
        # No PS/2: a UHCI controller with a keyboard, and a hub with another, a mouse and a flash drive (see
        # tests/lemu/m11-hardware).
        if [ ! -f "$state/uhci-stick.img" ]; then
            truncate -s 8M "$state/uhci-stick.img"
            mformat -i "$state/uhci-stick.img" -v USTICK ::
            printf 'Hello from UHCI\r\n' | mcopy -i "$state/uhci-stick.img" - ::/HELLO.TXT
            head -c 1048576 /dev/urandom | mcopy -i "$state/uhci-stick.img" - ::/BIG.BIN
        fi

        args+=(-machine q35,i8042=off
            -drive "if=none,id=disk0,format=raw,file=$disk"
            -device ide-hd,drive=disk0,bus=ahci.0
            -device piix3-usb-uhci,id=uhci -device usb-kbd,bus=uhci.0,port=1,id=k1
            -device usb-hub,bus=uhci.0,port=2,id=hub -device usb-kbd,bus=uhci.0,port=2.1
            -device usb-mouse,bus=uhci.0,port=2.3,id=mouse
            -drive "if=none,id=stick,format=raw,file=$state/uhci-stick.img"
            -device usb-storage,bus=uhci.0,port=2.2,drive=stick,id=stick)
        ;;
    ehci)
        # No PS/2: an EHCI controller with a keyboard, and a full speed hub that goes to a UHCI companion.
        args+=(-machine q35,i8042=off
            -drive "if=none,id=disk0,format=raw,file=$disk"
            -device ide-hd,drive=disk0,bus=ahci.0
            -device ich9-usb-ehci1,id=ehci,addr=1d.7,multifunction=on
            -device ich9-usb-uhci1,masterbus=ehci.0,firstport=0,addr=1d.0,multifunction=on
            -device ich9-usb-uhci2,masterbus=ehci.0,firstport=2,addr=1d.1
            -device usb-kbd,bus=ehci.0,port=1 -device usb-hub,bus=ehci.0,port=2,id=hub)
        ;;
    uas)
        # Two UAS disks (usb-uas, a SCSI bus of its own) with two units each: FAT32 and exFAT on USB 3, FAT16 and
        # exFAT on USB 2 (see tests/lemu/m27-usb).
        "$root/tests/lemu/m27-usb/make-disks.sh" "$state"

        args+=(-drive "if=none,id=disk0,format=raw,file=$disk"
            -device ide-hd,drive=disk0,bus=ahci.0
            -device qemu-xhci,id=xhci -device usb-uas,bus=xhci.0,id=uas3
            -drive "if=none,id=u3a,format=raw,file=$state/uas3-fat.img"
            -device scsi-hd,bus=uas3.0,scsi-id=0,lun=0,drive=u3a
            -drive "if=none,id=u3b,format=raw,file=$state/uas3-exfat.img"
            -device scsi-hd,bus=uas3.0,scsi-id=0,lun=1,drive=u3b
            -device usb-ehci,id=ehci -device usb-uas,bus=ehci.0,id=uas2
            -drive "if=none,id=u2a,format=raw,file=$state/uas2-fat.img"
            -device scsi-hd,bus=uas2.0,scsi-id=0,lun=0,drive=u2a
            -drive "if=none,id=u2b,format=raw,file=$state/uas2-exfat.img"
            -device scsi-hd,bus=uas2.0,scsi-id=0,lun=1,drive=u2b)
        ;;
    install-usb)
        [ -f "$state/install.img" ] || truncate -s 2G "$state/install.img"
        args+=(-drive "if=none,id=stick,format=raw,file=$disk"
            -device qemu-xhci,id=xhci -device usb-storage,bus=xhci.0,drive=stick,bootindex=0
            -drive "if=none,id=disk1,format=raw,file=$state/install.img" -device ide-hd,drive=disk1,bus=ahci.1)
        ;;
    install-dvd)
        [ -f "$state/install.img" ] || truncate -s 2G "$state/install.img"
        args+=(-drive "if=none,id=cd0,format=raw,media=cdrom,readonly=on,file=$dvd"
            -device ide-cd,drive=cd0,bus=ahci.0,bootindex=0
            -drive "if=none,id=disk1,format=raw,file=$state/install.img" -device ide-hd,drive=disk1,bus=ahci.1)
        ;;
    installed)
        args+=(-drive "if=none,id=disk1,format=raw,file=$state/install.img" -device ide-hd,drive=disk1,bus=ahci.0)
        ;;
    cdrom)
        args+=(-drive "if=none,id=cd0,format=raw,media=cdrom,readonly=on,file=$dvd"
            -device ide-cd,drive=cd0,bus=ahci.0)
        ;;
    storage)
        for extra in m4-mbr.img m4-gpt.img; do
            if [ ! -f "$state/$extra" ]; then
                echo "run-vm.sh: $state/$extra is missing; run tests/lemu/m4-storage/make-disks.sh first" >&2
                exit 1
            fi
        done

        args+=(-drive "if=none,id=disk0,format=raw,file=$disk"
            -device ide-hd,drive=disk0,bus=ahci.0,bootindex=0
            -drive "if=none,id=disk1,format=raw,file=$state/m4-mbr.img" -device ide-hd,drive=disk1,bus=ahci.1
            -drive "if=none,id=disk2,format=raw,file=$state/m4-gpt.img" -device ide-hd,drive=disk2,bus=ahci.2
            -drive "if=none,id=cd0,format=raw,media=cdrom,readonly=on,file=$dvd"
            -device ide-cd,drive=cd0,bus=ahci.3)
        ;;
    software)
        if [ ! -f "$state/m12-software.img" ]; then
            echo "No $state/m12-software.img: run tests/lemu/m12-vdm/make-software.sh first" >&2
            exit 1
        fi

        args+=(-drive "if=none,id=disk0,format=raw,file=$disk"
            -device ide-hd,drive=disk0,bus=ahci.0
            -drive "if=none,id=software,format=raw,file=$state/m12-software.img"
            -device ide-hd,drive=software,bus=ahci.1)
        ;;
    matrix)
        if [ ! -f "$state/m13-matrix.img" ]; then
            echo "No $state/m13-matrix.img: run tests/lemu/m13-dpmi/make-matrix.sh first" >&2
            exit 1
        fi

        args+=(-drive "if=none,id=disk0,format=raw,file=$disk"
            -device ide-hd,drive=disk0,bus=ahci.0
            -drive "if=none,id=matrix,format=raw,file=$state/m13-matrix.img"
            -device ide-hd,drive=matrix,bus=ahci.1)
        ;;
    blank)
        [ -f "$state/blank.img" ] || truncate -s 1G "$state/blank.img"
        second="$state/blank.img"

        # Sectors of the second disk that cannot be read, through QEMU's blkdebug.
        if [ -n "${BAD_SECTORS:-}" ]; then
            config="$state/bad-sectors.cfg"
            : >"$config"

            for sector in $BAD_SECTORS; do
                printf '[inject-error]\nevent = "read_aio"\nerrno = "5"\nsector = "%s"\nonce = "off"\n\n' \
                    "$sector" >>"$config"
            done

            second="blkdebug:$config:$second"
        fi

        args+=(-drive "if=none,id=disk0,format=raw,file=$disk"
            -device ide-hd,drive=disk0,bus=ahci.0,bootindex=0
            -drive "if=none,id=disk1,format=raw,file=$second" -device ide-hd,drive=disk1,bus=ahci.1)
        ;;
    shell)
        if [ ! -f "$state/shell.img" ]; then
            echo "run-vm.sh: $state/shell.img is missing; run tests/lemu/shell/make-image.sh first" >&2
            exit 1
        fi
        args+=(-drive "if=none,id=disk0,format=raw,file=$state/shell.img" -device ide-hd,drive=disk0,bus=ahci.0)
        ;;
    nvme)
        # One partition of type 0Ch on the first namespace, of type 06h on the second, both from their first MiB.
        [ -f "$state/nvme-ns1.img" ] || { truncate -s 256M "$state/nvme-ns1.img" &&
            echo 'start=2048, type=0c' | sfdisk -q "$state/nvme-ns1.img"; }
        [ -f "$state/nvme-ns2.img" ] || { truncate -s 64M "$state/nvme-ns2.img" &&
            echo 'start=256, type=06' | sfdisk -q --sector-size 4096 "$state/nvme-ns2.img"; }

        args+=(-drive "if=none,id=nvme0,format=raw,file=$disk"
            -device nvme,drive=nvme0,serial=DOS64BOOT,bootindex=0
            -device nvme,id=nvme1,serial=DOS64SECOND
            -drive "if=none,id=ns1,format=raw,file=$state/nvme-ns1.img" -device nvme-ns,drive=ns1,bus=nvme1,nsid=1
            -drive "if=none,id=ns2,format=raw,file=$state/nvme-ns2.img"
            -device nvme-ns,drive=ns2,bus=nvme1,nsid=2,logical_block_size=4096,physical_block_size=4096)
        ;;
    net)
        # Each connection the guest opens to 10.0.2.100:445 gets its own netcat to the host's Samba. The card is a
        # -device of its own: one -nic makes has no MSI-X (QEMU gives a -nic virtio card no vectors).
        # NET_HOSTFWD, such as tcp:127.0.0.1:4450-:445, lets the host reach a server in the guest.
        forward="guestfwd=tcp:10.0.2.100:445-cmd:nc 127.0.0.1 ${SMB_PORT:-4445}${NET_HOSTFWD:+,hostfwd=$NET_HOSTFWD}"
        # QEMU's rocker takes its front-panel ports as a list, which only -device's JSON form can give: one port.
        nic="${NIC_MODEL:-virtio-net-pci},netdev=net0"
        [ "${NIC_MODEL:-}" = rocker ] && nic='{"driver":"rocker","name":"sw1","ports":["net0"]}'
        args+=(-drive "if=none,id=disk0,format=raw,file=$disk" -device ide-hd,drive=disk0,bus=ahci.0
            -netdev "user,id=net0,$forward" -device "$nic")
        ;;
    nvme-shell)
        if [ ! -f "$state/shell.img" ]; then
            echo "run-vm.sh: $state/shell.img is missing; run tests/lemu/shell/make-image.sh first" >&2
            exit 1
        fi
        args+=(-drive "if=none,id=nvme0,format=raw,file=$state/shell.img" -device nvme,drive=nvme0,serial=DOS64SHELL)
        ;;
    m5-*)
        image="$state/$variant.img"
        [ "$variant" = m5-cdrom ] && image="$state/m5.iso"

        if [ ! -f "$image" ]; then
            echo "run-vm.sh: $image is missing; run tests/lemu/m5-filesystems/make-images.sh first" >&2
            exit 1
        fi

        case "$variant" in
            m5-cdrom)
                args+=(-drive "if=none,id=cd0,format=raw,media=cdrom,readonly=on,file=$image"
                    -device ide-cd,drive=cd0,bus=ahci.0)
                ;;
            m5-floppy)
                cp "$image" "$state/m5-floppy-copy.img"
                args+=(-drive "if=none,id=fd0,format=raw,file=$image"
                    -device qemu-xhci,id=xhci -device usb-storage,drive=fd0,bus=xhci.0,bootindex=0
                    -drive "if=none,id=disk0,format=raw,file=$state/m5-floppy-copy.img"
                    -device ide-hd,drive=disk0,bus=ahci.0)
                ;;
            *)
                args+=(-drive "if=none,id=disk0,format=raw,file=$image" -device ide-hd,drive=disk0,bus=ahci.0)
                ;;
        esac
        ;;
    *)
        echo "run-vm.sh: unknown variant '$variant'" >&2
        exit 2
        ;;
esac

# A sound card, whatever the variant: QEMU's wav backend keeps what it plays.
case "${AUDIO_DRIVER:-wav}" in
    wav) audiodev="wav,id=snd0,path=${AUDIO_WAV:-$state/audio.wav}" ;;
    *) audiodev="${AUDIO_DRIVER},id=snd0" ;;
esac

[ -n "${AUDIO:-}" ] && args+=(-audiodev "$audiodev")

# The host's USB devices, passed through on a controller of their own.
if [ -n "${USB_HOST:-}" ]; then
    args+=(-device qemu-xhci,id=hostxhci)

    for id in $USB_HOST; do
        args+=(-device "usb-host,bus=hostxhci.0,vendorid=0x${id%%:*},productid=0x${id##*:}")
    done
fi

for card in ${AUDIO:-}; do
    case "$card" in
        hda) args+=(-device intel-hda -device hda-duplex,audiodev=snd0) ;;
        ac97) args+=(-device AC97,audiodev=snd0) ;;
        pcspk) args+=(-machine pcspk-audiodev=snd0) ;;
        usb)
            case "$variant" in
                usb | usb-boot | install-usb | uas) bus=xhci.0 ;;
                ohci) bus=ohci.0 ;;
                uhci) bus=uhci.0 ;;
                ehci) bus=ehci.0 ;;
                *)
                    args+=(-device qemu-xhci,id=audioxhci)
                    bus=audioxhci.0
                    ;;
            esac

            bus="${USB_AUDIO_BUS:-$bus}"
            [ "$bus" = none ] || args+=(-device "usb-audio,id=usbaudio,audiodev=snd0,bus=$bus")
            ;;
        *)
            echo "run-vm.sh: unknown AUDIO '$card'" >&2
            exit 2
            ;;
    esac
done

exec "$qemu" "${args[@]}" "$@"
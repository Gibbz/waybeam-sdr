#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Back from sdr-up.sh to Wi-Fi: the chip off and on again, the system's own driver and firmware. Root.
set -u
here=$(cd "$(dirname "$0")" && pwd)
. "$here/chip.sh"
chip_off || exit 1
modprobe brcmfmac
chip_on
for _ in $(seq 20); do
	d=$(ls -d /sys/bus/sdio/drivers/brcmfmac/*/net/* 2>/dev/null | head -1)
	[ -n "$d" ] && break
	sleep .3
done
[ -n "$d" ] || { echo "no Wi-Fi interface came back: restart the machine"; exit 1; }
command -v nmcli > /dev/null && nmcli dev set "$(basename "$d")" managed yes
echo "Wi-Fi again: $(basename "$d")"

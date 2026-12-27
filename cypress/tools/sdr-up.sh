#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Switches a CYW43439 on SDIO (M5Stack Cardputer Zero) from Wi-Fi to SDR: the driver of ../driver, and a copy of the installed
# firmware that runs the chip at 164 MHz. Root. The Wi-Fi is off until sdr-down.sh or a restart; nothing installed is changed.
#   sdr-up.sh [MODULES]      where brcmfmac.ko and brcmfmac-cyw.ko are (default: beside this script, then ../driver/build)
set -eu
here=$(cd "$(dirname "$0")" && pwd)
mods=${1:-$here}
[ -e "$mods/brcmfmac.ko" ] || mods=$here/../driver/build
B=/sys/bus/platform/drivers/mmc-bcm2835 HOST=3f300000.mmcnr
FW=/sys/module/firmware_class/parameters/path
dev() { for f in /sys/kernel/debug/ieee80211/phy*/wsdr_ops; do [ -e "$f" ] && ls "/sys/class/ieee80211/$(basename "$(dirname "$f")")/device/net" 2>/dev/null | head -1 && return; done; true; }

for ko in brcmfmac brcmfmac-cyw; do
	have=$(modinfo -F vermagic "$mods/$ko.ko" 2>/dev/null | cut -d' ' -f1)
	[ "$have" = "$(uname -r)" ] || { echo "$mods/$ko.ko is for '$have', this is $(uname -r): build it (driver/build.sh)"; exit 1; }
done
[ -e "$B/$HOST" ] || [ -e "$B" ] || { echo "no SDIO host $HOST: this script knows the Raspberry Pi CM0 only"; exit 1; }
[ -z "$(cat $FW)" ] || { echo "firmware_class has a path already ($(cat $FW)): not touched"; exit 1; }

T=$(mktemp -d /run/wsdr-fw.XXXXXX)
trap 'printf "\n" > $FW; rm -rf "$T"' EXIT
python3 "$here/patch_fw.py" "$T"
modprobe brcmutil cfg80211 2>/dev/null || modprobe -a brcmutil cfg80211

# The PLL and the radio keep their state over a new start of the driver: a full reset of the chip, by its own watchdog
reset_chip() {
	[ -n "$(dev)" ] || return 0
	python3 - <<-'P'
	import glob, struct
	try:
	    with open(glob.glob("/sys/kernel/debug/ieee80211/phy*/wsdr_ops")[0], "r+b", 0) as f:
	        f.write(struct.pack("<III", 3, 0x18000634, 32))
	except OSError:
	    pass
	P
	sleep .2
}
load() { # $1: take the SDIO host away and back, which also makes it look for the chip again
	rmmod brcmfmac_cyw 2>/dev/null || true
	rmmod brcmfmac 2>/dev/null || true
	if [ "$1" = again ]; then
		echo $HOST > $B/unbind; sleep .5; echo $HOST > $B/bind; sleep 1.2
		rmmod brcmfmac_cyw 2>/dev/null || true
		rmmod brcmfmac 2>/dev/null || true
	fi
	insmod "$mods/brcmfmac.ko" && insmod "$mods/brcmfmac-cyw.ko"
	for _ in $(seq 15); do [ -n "$(dev)" ] && return 0; sleep .3; done
	return 1
}
load once || load again || load again || { echo "the driver does not find the chip"; exit 1; }
reset_chip
printf %s "$T" > $FW
load again || load again || { echo "the chip does not start with the changed firmware"; exit 1; }
sleep .5
d=$(dev)
command -v nmcli > /dev/null && nmcli dev set "$d" managed no || true
ip link set "$d" up
iw dev "$d" set power_save off
echo "SDR up: $d"

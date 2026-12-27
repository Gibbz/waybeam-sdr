#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Back from sdr-up.sh to Wi-Fi: a full reset of the chip, the system's own driver and firmware. Root.
set -u
B=/sys/bus/platform/drivers/mmc-bcm2835 HOST=3f300000.mmcnr
python3 - <<'P'
import glob, struct
for p in glob.glob("/sys/kernel/debug/ieee80211/phy*/wsdr_ops"):
    try:
        with open(p, "r+b", 0) as f:
            f.write(struct.pack("<III", 3, 0x18000634, 32))  # its watchdog
    except OSError:
        pass
P
sleep .2
rmmod brcmfmac_cyw brcmfmac 2>/dev/null
echo $HOST > $B/unbind; sleep .5; echo $HOST > $B/bind; sleep 1.5
rmmod brcmfmac_cyw brcmfmac 2>/dev/null # (the wrong ones, if they came by themselves)
modprobe brcmfmac
for _ in $(seq 20); do
	d=$(ls -d /sys/bus/sdio/drivers/brcmfmac/*/net/* 2>/dev/null | head -1)
	[ -n "$d" ] && break
	sleep .3
done
[ -n "$d" ] || { echo "no Wi-Fi interface came back: restart the machine"; exit 1; }
command -v nmcli > /dev/null && nmcli dev set "$(basename "$d")" managed yes
echo "Wi-Fi again: $(basename "$d")"

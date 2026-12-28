#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""An ExpressLRS transmitter with live sticks, 50 Hz, from the board's own Wi-Fi chip. Root, after tools/sdr-up.sh.

  live.py PHRASE_FILE [--stdin] [--kbd DEVICE] [--ahead N] [--dry] [--stages N] [--hot C]

PHRASE_FILE  its first line is the binding phrase (a file, so that it is in nobody's process list)
--stdin      the sticks are lines "CH1 CH2 CH3 CH4 AUX" on the input, 0..1023 each, AUX: bit 0 AUX1 .. bit 7 AUX8; at least 3 a second.
             Nothing is sent until AUX1 is off, and until it has been off once on the air too, what is sent says disarmed
--kbd        the keyboard, /dev/input/eventN; if not said the Cardputer's own. Nobody else gets its keys meanwhile
--ahead      packets made before their time, 2 (if not said) or more: each is 20 ms more delay, and as much more time for a busy board
--dry, --stages, --hot: as send.py

  W S  throttle up, down: it stays          A D  yaw        I K  pitch forward, back        J L  roll
  Shift with them: the whole way, else half of it (the throttle: fast)
  Enter for a second, throttle at 0: ARMED         Space: disarmed, throttle 0, at once
  2 3 4  AUX2 AUX3 AUX4 on, off                    Esc or Q: disarmed, and the end

What ends it: Esc, Ctrl-C, no more input for half a second, the keyboard gone, too hot. The receiver then has its failsafe: set it up and try
it before anything can turn. A bench tool: no telemetry, so nobody tells you that the link is bad."""
import argparse
import fcntl
import glob
import json
import os
import select
import signal
import struct
import subprocess
import sys
import tempfile
import time

import send

MIDDLE, TOP = 512, 1023
W, S, A, D, I, J, K, L, SPACE, ENTER, ESC, Q, SHIFTS, AUX = 17, 31, 30, 32, 23, 36, 37, 38, 57, 28, 1, 16, (42, 54), {3: 2, 4: 4, 5: 8}


class Gone(Exception):
    pass


class Keys:
    """Sticks from a keyboard. The keys that are down are asked for, not counted: a lost event cannot leave a stick where it is"""

    def __init__(self, dev=None):
        dev = dev or next((e for e in sorted(glob.glob("/dev/input/event*")) if open(f"/sys/class/input/{os.path.basename(e)}/device/name").read().startswith("tca8418")), None)
        if not dev:
            sys.exit("no keyboard: --kbd")
        self.fd = os.open(dev, os.O_RDONLY | os.O_NONBLOCK)
        fcntl.ioctl(self.fd, 0x40044590, 1)  # EVIOCGRAB
        self.yaw = self.pitch = self.roll = self.throttle = 0.0
        self.aux, self.enter, self.t, self.quit, self.down = 0, None, time.monotonic(), False, self.state()

    def state(self):
        return fcntl.ioctl(self.fd, 0x80604518, bytes(96))  # EVIOCGKEY

    def get(self):
        now = time.monotonic()
        dt, self.t = min(now - self.t, 0.1), now
        try:
            pressed = set()
            while select.select([self.fd], [], [], 0)[0]:
                pressed |= {e[3] for e in struct.iter_unpack("<qqHHi", os.read(self.fd, 24 * 64)) if e[2] == 1 and e[4] == 1}
            down = self.state()  # (this throws away the key events that came since: those presses are seen as a change of the state)
        except OSError as e:
            raise Gone("the keyboard is gone") from e
        held = lambda k: down[k >> 3] >> (k & 7) & 1
        pressed |= {k for k in (SPACE, ENTER, ESC, Q, *AUX) if held(k) and not self.down[k >> 3] >> (k & 7) & 1}
        self.down = down
        fast = any(held(k) for k in SHIFTS)
        for name, plus, minus in (("yaw", D, A), ("pitch", I, K), ("roll", L, J)):  # to where the keys say, within some 0.1 s
            to, at = (held(plus) - held(minus)) * (1 if fast else 0.5), getattr(self, name)
            setattr(self, name, max(to, at - 8 * dt) if to < at else min(to, at + 8 * dt))
        self.throttle = min(1.0, max(0.0, self.throttle + (held(W) - held(S)) * (1.0 if fast else 0.3) * dt))
        for k in pressed:
            self.aux ^= AUX.get(k, 0)
            if k == ENTER:
                self.enter = now
        if not held(ENTER) or self.throttle > 0:
            self.enter = None
        elif self.enter is not None and now - self.enter >= 1:
            self.aux |= 1
        if SPACE in pressed or held(SPACE):
            self.aux &= ~1
            self.throttle, self.enter = 0.0, None
        self.quit |= ESC in pressed or Q in pressed
        at = lambda v: round(MIDDLE + v * (TOP - MIDDLE))
        return at(self.roll), at(self.pitch), round(self.throttle * TOP), at(self.yaw), self.aux


class Lines:
    def __init__(self):
        os.set_blocking(0, False)
        self.rest, self.last, self.t, self.quit = b"", None, time.monotonic() + 5, False  # (5 s for the first one)

    def get(self):
        while select.select([0], [], [], 0)[0]:
            b = os.read(0, 65536)
            if not b:
                self.quit = True
                break
            *whole, self.rest = (self.rest + b).split(b"\n")
            if whole:
                try:
                    v = [int(x) for x in whole[-1].split()]
                except ValueError:
                    v = []
                if len(v) != 5 or not all(0 <= x <= TOP for x in v[:4]) or not 0 <= v[4] <= 255:
                    raise Gone("the input is not CH1 CH2 CH3 CH4 AUX")
                self.last, self.t = v, time.monotonic()
        if time.monotonic() - self.t > 0.5:
            raise Gone("no input")
        return self.last or (MIDDLE, MIDDLE, 0, MIDDLE, 0)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("phrase")
    a.add_argument("--stdin", action="store_true")
    a.add_argument("--kbd")
    a.add_argument("--ahead", type=int, default=2)
    send.options(a)
    a = a.parse_args()
    if not 2 <= a.ahead <= 50:
        sys.exit("--ahead: 2 to 50")
    phrase = open(a.phrase, encoding="utf-8").readline().rstrip("\r\n")
    here = os.path.dirname(os.path.abspath(__file__))
    os.sched_setscheduler(0, os.SCHED_FIFO, os.sched_param(10))  # (and what it starts)
    with tempfile.TemporaryDirectory(dir="/run") as tmp:
        maker = subprocess.Popen([os.path.join(here, "packets"), "--live", tmp + "/live"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, start_new_session=True)
        maker.stdin.write(phrase.encode() + b"\n")
        maker.stdin.flush()
        if maker.stdout.readline() != b"ready\n":
            sys.exit("no packets from " + os.path.join(here, "packets"))
        job = json.load(open(tmp + "/live.json"))
        lib, pick = (open(f"{tmp}/live.{e}", "rb").read() for e in ("lib", "pick"))

    def packet(k, v):
        maker.stdin.write(b"%d %d %d %d %d %d\n" % (k, *v))
        maker.stdin.flush()
        w = maker.stdout.read(256)
        if len(w) != 256:
            raise Gone("the packet maker is gone")
        return w

    rest = (MIDDLE, MIDDLE, 0, MIDDLE, 0)
    source = Lines() if a.stdin else None
    said = False
    while source and (not source.last or source.last[4] & 1):
        try:
            source.get()
        except Gone as e:
            sys.exit(f"{e}: nothing was sent")
        if source.quit:
            sys.exit("the end of the input: nothing was sent")
        if source.last and source.last[4] & 1 and not said:
            print("waiting for AUX1 off (disarmed)", file=sys.stderr, flush=True)
            said = True
        time.sleep(0.004)
    c = send.Chip()
    ring = send.start(c, job, lib, pick, b"".join(packet(k, rest) for k in range(a.ahead)), a)

    def stop(*_):
        raise KeyboardInterrupt

    for s in (signal.SIGTERM, signal.SIGHUP):
        signal.signal(s, stop)
    queued, t0, asked, told, why, last, safe = a.ahead, time.time(), time.time(), 0, "", None, False
    try:
        source = source or Keys(a.kbd)
        while True:
            time.sleep(0.004)
            slot, ended, warm = c.get(send.CTL + 4 * 33, send.MBOX + 28, send.CTL + 4 * 17)
            if ended:
                break
            v = source.get()
            safe |= not v[4] & 1  # (AUX1 can have gone on while the chip started: the first the receiver hears must not be armed)
            if not safe:
                v = rest
            if not slot:
                if time.time() - t0 > 2:
                    raise RuntimeError("the program on the chip did not start")
                if time.time() - asked > 0.5:
                    c.poke()
                    asked = time.time()
            if source.quit:  # some packets that say disarmed, then the end
                last = last or queued + 15
                v = rest
                if slot >= last:
                    break
            queued = max(queued, slot + 1)  # (slots that went by empty are gone)
            while queued < (min(last, slot + a.ahead) if last else slot + a.ahead):
                ring.put(queued, packet(queued, v))
                queued += 1
            if slot >= told + 10:
                told = slot
                show = f"{'ARMED   ' if v[4] & 1 else 'disarmed'}  throttle {v[2] * 100 // TOP:3d}%  roll {v[0] - MIDDLE:+4d}  pitch {v[1] - MIDDLE:+4d}  yaw {v[3] - MIDDLE:+4d}  aux {v[4] >> 1:03b}  chip {warm} C"
                if sys.stderr.isatty():
                    print("\r" + show + " ", end="", file=sys.stderr, flush=True)
                elif slot % 50 < 10:
                    print(show, file=sys.stderr, flush=True)
    except KeyboardInterrupt:
        why = "stopped; "
    except Gone as e:
        why = f"{e}: stopped; "
    finally:
        signal.signal(signal.SIGINT, signal.SIG_IGN)
        s = send.finish(c)
        maker.kill()
    print(file=sys.stderr)
    send.report(s, a, why)
    return 1 if s[7] == 0x500 or why or s[9] or s[11] or s[21] or s[28] or s[30] else 0


if __name__ == "__main__":
    sys.exit(main())

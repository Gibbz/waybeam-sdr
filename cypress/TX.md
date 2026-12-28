# CYW43439 as an ExpressLRS transmitter

**It sends ExpressLRS 3.x at 50 Hz, hopping over the whole band, and a real receiver connects to it.** `tx/` holds it: a bench transmitter with made
stick values, or with live ones from the board's keys. No telemetry, no other rate.

```sh
tx/build.sh ~/fpvNOW                                    # on the PC; fpvNOW has the packet code (src/elrs_follow.*)
tx/build/packets job 60 "a phrase of its own"           # 60 s of packets: job.json .lib .pick .pkt
# to the board: tx/send.py, tx/build/*.bin, job.*; there, after tools/sdr-up.sh:
sudo python3 send.py job --dry                          # everything but the transmitter
sudo python3 send.py job
```

**Take a phrase of its own.** What is bound to a real one answers to this: the sticks are in the middle, the throttle at the bottom and it is disarmed, but it is a link.
Which rules apply to sending is for you to know.

## Live sticks

```sh
BOARD_CXX="aarch64-linux-gnu-g++ ..." tx/build.sh ~/fpvNOW     # also tx/build/board/packets, which makes the packets on the board
# to the board, into one folder: tx/live.py, tx/send.py, tx/build/*.bin, tx/build/board/packets
sudo python3 live.py phrase.txt                         # the keys: live.py --help. --stdin: from another program
```

- W S throttle, A D yaw, I K pitch, J L roll. **Enter held for a second with the throttle at 0 arms, Space disarms and cuts the throttle at once.** Esc: disarmed, and the end.
- It is made for the bench. A key is on or off, there is no telemetry, and the range is short. **Set up the receiver's failsafe and try it before anything can turn:** when the program ends in
  any other way than by Esc, that is what comes.
- With `--stdin` it waits until the input says disarmed (AUX1 off) before it goes on the air, and once more after the chip has started.

## How a packet is made

The chip plays I/Q from its sample memory at 40 MS/s. The memory holds 0.2 ms, a packet is 10.8 ms, and no way into the memory is a quarter as fast as would be needed. But a LoRa packet is one
chirp after another, and a chirp can be put together from short tones:

- the memory holds 32 tones over 812.5 kHz. Where in a tone a piece begins sets its phase, in 128 steps;
- each microsecond the PSM (`tx/seq.psm`) names the next piece of 40 samples: the tone by the chirp's frequency, the start by a phase counter;
- where the chirp folds or a symbol begins, the piece gets that microsecond's mean frequency: the phase goes on without a step;
- the CPU (`tx/tx.c`) keeps the 20 ms slots, hops, and switches the amplifier on 50 us before a packet and off after it;
- `tx/send.py` keeps 64 packets in store. When the host was late and slots went by empty, the places it then skips are filled with a packet that the chip leaves out: they still hold those of
  64 slots ago, which once were sent again.

## Measured

With an RTL8812BU at 40 MS/s and fpvNOW's decoder.

| | |
|---|---|
| Hopping, 3 s, in three parts of the band | 210 of 212 packets right, read at their known time; one of the others lay on the recording's own centre, one on Wi-Fi channel 1 |
| **A real ExpressLRS receiver**, three runs of 20 s, read at its CRSF output (and two of a minute, below) | connected each time and held to the last packet; 634 of 636, 986 of 991 and, with all eight stages, 991 of 991 stick packets, every value as sent |
| Its RSSI | -85 dBm with two stages, -73 with eight: the 12 dB that were worked out |
| **Live sticks**, that receiver, some 65 s in three runs | each key (pressed by a program, not by hand) as it should be; not armed with the throttle up; no slot empty but the last |
| From an input line to the receiver's output, 47 steps each | 52 ms (39 to 62) with 2 packets ahead, 72 ms (59 to 90) with 3 |
| The board's four CPUs and its disk kept busy for 14 s, transmitter off | no slot empty, with 2 ahead and with 3 |
| By ExpressLRS 3.6.4's own packet code (compiled, not a receiver) | 3000 of 3000: channel, CRC, sync packet |
| Phrases whose UID ends in an even byte (all chirps mirrored) | 73 of 74 right, hopping |
| Each symbol against an ideal one, in one phase | 0.97 of the power; the weakest of a packet 0.5 dB down |
| 1 MHz beside the channel | under -36 dBc (measured -31, with the recording's own noise at -32); simulated -35.5, and -45 at 2 MHz |
| The carrier's rest / the image, corrected | -34 to -50 dBc / -42 to -64 dBc at 18 frequencies from 2402 to 2478 MHz; without: some -12 to -18 / -37 to -52 |
| Slots for a minute, transmitter off | 3000, none late, 2.4 ms to spare |
| A minute on the air, all eight stages | that receiver: 2978 of 2979 stick packets, RSSI -76 dBm |
| The chip's temperature in it, by its own sensor | 40 degrees C before, 57 after 5 s, 59 after 20 s, 61 at most: it settles |
| The same minute, two stages | 2964 of 2979, RSSI -87 dBm; 41 degrees C before, 50 at most |

**The carrier and the image** need one setting for the whole band, (-8, 70) and (14, 6) on this board. Another board will want its own; so may another temperature.
The carrier's rest does not fall with the samples' amplitude: full amplitude and fewer stages of the amplifier are better than the other way round.

**Power:** two of the amplifier's eight stages by default. On one channel, at one receiver, a packet is 32 dB below the board's own Wi-Fi at 72 Mbit/s. If that is sent with the
13 dBm its settings file allows, the default is some -18 dBm, and all eight stages some -6. An estimate: no power meter has seen it. (The -9 and 3 dBm that stood here were worked out from cyw43-fun's figures.)
The shared antenna is with the Wi-Fi already: cyw43-fun's switch for it (0x6b4, 0x6b8) changes nothing here (84.0, 84.2, 84.0, 83.6 dB without, with, without, with).

## What had to be found out

- **The firmware's power control has the last word** on gain and corrections, until it is switched off as the ROM does it: seven registers, not only 0x4a4. Before that the corrections did nothing, and
  neither did the digital gain.
- **The player stops at the old end address** until the new one is written. A piece that holds the last word of the one before it is cut there. So pieces come from a tone's two copies in turn.
- **`jand` and `jnand`** are the wrong way round in cyw43-fun's assembler.
- **fpvNOW's decoder forgives what a receiver may not.** It adds a symbol's two halves without their phase. The first version read well with it and had symbols 5 dB down; it also had the wrong rate and switch mode
  in its sync packet, and the chirps of half of all phrases the wrong way.
- **The temperature sensor is read through the way samples come in.** With bit 1 of 0x492 off, as it has to be while the tones are written, no measurement ends (0x4d0 bit 5 stays) and the
  registers hold an old one or nonsense: 96 or 144 degrees for 41. With the bit on for the 0.15 ms it takes, it is right, and the tones stay as they are. The firmware's own
  `phy_tempsense`, asked before and after through the driver, says the same within 2 degrees.
- **After 26.3 s the firmware takes the CPU away**, and the driver lets the bus sleep: FINDINGS "What ends a program that stays".

## What keeps it off the air

- Nothing is sent when the oscillator has not locked, outside 2398 to 2480 MHz (the carrier), or late.
- It stops when the chip is at 85 degrees C (`--hot`), or its sensor does not answer. It looks before the first packet and every half second.
- Without the host it ends after a second (tried: `send.py` and `live.py` killed while they ran).
- `live.py` ends when its input has been silent for half a second or the keyboard is gone.
- The chip's watchdog resets it half a second after the last slot was begun. After that the driver has lost the chip: `tools/sdr-down.sh`, or the switch.

## Open

- **More real receivers.** One has connected, five times of five, with a phrase whose chirps are the usual way round; a mirrored one was only read by our own decoder. A receiver looks for up to 13 s until it is on 50 Hz.
- Telemetry: the sample memory is the receiver's too. At 50 Hz there is time to load it anew between packets, at 150 Hz and up it would have to be shared.
- 150, 250 and 500 Hz: the PSM's program takes them by its step, `packets` and the times do not yet.
- Sticks from a radio or a gamepad (`live.py --stdin` takes them), and the binding mode.
- I/Q of any kind as a stream: not at 40 MS/s. A stream of frequencies, one a microsecond, looks possible: LoRa of any kind, slow FSK, sweeps.

The way onto the air, the correction registers and the PSM's assembler are from [cyw43-fun](https://github.com/MakerClassCZ/cyw43-fun) (MIT, `firmware/LICENSE.cyw43-fun`).

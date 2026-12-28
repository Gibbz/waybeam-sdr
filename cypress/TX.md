# CYW43439: could it transmit?

On paper yes, an ExpressLRS packet included. **Nothing has been transmitted here, and there is no code for it.** What follows is from cyw43-fun's
source and documentation and from a simulation.

**What the chip can do** (cyw43-fun, measured there on the Pico W's CYW43439): play I/Q out of its sample memory at 40 MS/s, some -4 to 10 dBm, 2400 to 2483 MHz.
The memory holds 8192 samples, 0.2 ms, and is the one the receiver's ring uses, so it sends or receives. Pieces of 1 us follow each other without a gap when the
PSM names the next one in time; cyw43-fun sends 802.15.4 frames that way.

**What does not fit:** any I/Q as a stream. 40 MS/s of 32 bits is 160 MB/s; SDIO carries 16.6. A packet of 50 Hz is 434,000 samples, 53 times the memory.

**What does:** a LoRa packet is one chirp after another, and a chirp can be put together from short tones. Simulated with the chip's limits:

- a library of 78 tones over 812.5 kHz, 104 samples each: 8112 words. Which sample a piece begins at sets its phase;
- each microsecond a 16-bit phase counter picks tone and start, so that the phase goes on without a step;
- the packet lies 2.4 MHz beside the carrier, away from the carrier's leak.

| Packets of 40 read by fpvNOW's decoder at this SNR (in 812.5 kHz) | from tones | ideal |
|---|---|---|
| 50 Hz at -8 / -10 / -12 dB | 38 / 20 / 0 | 38 / 23 / 0 |
| 150 Hz at -5 / -7 / -9 dB | 39 / 23 / 0 | 38 / 20 / 1 |
| 250 Hz at -3 / -5 / -7 dB | 34 / 11 / 0 | 35 / 7 / 0 |

No difference that 40 packets could show. Beside the channel: -31 dBc within 1.5 MHz, -43 dBc or less in any 1 MHz farther away. At 500 Hz the test's levels were too low to tell.

**Open:**
- whether the PSM does it in its 163 cycles a microsecond. It looks like less than half of them, by counting; not written;
- the pace: 163.6 cycles are not a whole number, so the PSM has to keep count of the rest, or the pieces slip;
- starting the transmitter under the Wi-Fi firmware's settings, at what power, and what else then goes out;
- turning round between sending and the telemetry slot;
- the protocol's sending side: sync packets, packet counter, hops. The follower already has the hop order, the decoder the packets and their CRC.

10 dBm is little beside an ExpressLRS module's 100 mW and more: a bench transmitter or a short-range one.

**Before any of it goes on the air:** `lab/allowed_channels.txt` allows channels 36, 48 and 161, none of them in 2.4 GHz, and this chip has nothing else. And a link with a real
phrase can arm what is bound to it: tests want a phrase of their own.

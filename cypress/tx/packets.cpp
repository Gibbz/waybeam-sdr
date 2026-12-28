// SPDX-License-Identifier: GPL-2.0-only
// ExpressLRS 3.x packets at 50 Hz for send.py, with fpvNOW's own packet code (build.sh takes it from a checkout):
//   packets NAME SECONDS PHRASE [CHANNEL]     NAME.json .lib .pick .pkt, and .truth: what is in each packet
// Sticks in the middle, throttle at the bottom, disarmed, the first stick slowly moving; no telemetry; a sync packet at each pass of the sync channel.
// CHANNEL: all on that one (0 .. 79), no hops and no sync packet.
//   packets --live NAME                       for live.py: the phrase is the first line of the input; NAME.json .lib .pick, and then for
//                                             each line "NUMBER CH1 CH2 CH3 CH4 AUX" the 256 bytes of that packet on the output
// CH1 .. CH4: 0 .. 1023. AUX: bit 0 AUX1 (armed), bit 1 AUX2 .. bit 7 AUX8; each low or high.
// Take a phrase of its own for tests: what is bound to a real one will answer to this.
#include "elrs.h"
#include "elrs_follow.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <string>
namespace studio { std::mutex &fftw_plan_mutex() { static std::mutex m; return m; } }
using namespace studio::elrs;
static void file(const std::string &n, const void *p, size_t b) { FILE *f = fopen(n.c_str(), "wb"); fwrite(p, 1, b, f); fclose(f); }
struct Sticks { int ch[4]; unsigned aux; };
class Maker {
public:
  Maker(const std::string &phrase, int fixed) : _m(*mode_for(50)), _uid(uid_of_phrase(phrase)), _seed(uint16_t(((_uid[4] << 8 | _uid[5]) ^ 3) & 0x3FFF)), _seq(hop_sequence(_uid)), _fixed(fixed) {}
  const Mode &mode() const { return _m; }
  uint16_t seed() const { return _seed; }
  bool mirrored() const { return !(_uid[5] & 1); }
  int channel(int k) const { return _fixed >= 0 ? _fixed : _seq[size_t(k / _m.hop_every % kHopLength)]; }
  int lo(int ch) { // the place of a channel's frequency in the list
    if (!_los.count(ch)) _los[ch] = int(order.size()), order.push_back(2398 + ch);
    return _los[ch];
  }
  // packet number k: its bytes, and its 64 words for the chip. Returns its symbols
  int packet(int k, const Sticks &s, uint8_t b[kBytes], uint32_t *p) {
    const int index = k / _m.hop_every, ch = channel(k);
    std::fill(b, b + kBytes, uint8_t(0));
    if (_fixed < 0 && ch == kSyncChannel && k % _m.hop_every == 0) { const uint8_t y[kBytes] = {kSync, uint8_t(index % kHopLength), uint8_t(k), 9 << 4 | 0 << 1 | 1, _uid[3], _uid[4], _uid[5], 0}; std::copy(y, y + kBytes, b); }
    else {
      const uint64_t w = uint64_t(s.ch[0]) | uint64_t(s.ch[1]) << 10 | uint64_t(s.ch[2]) << 20 | uint64_t(s.ch[3]) << 30; for (int j = 0; j < 5; j++) b[1 + j] = uint8_t(w >> (8 * j));
      // "hybrid" switches: AUX1 in every packet, AUX2 to AUX8 in turn; the last has 16 places, the others 6
      const int turn = k % 7; b[6] = uint8_t((s.aux & 1) << 7 | turn << 3 | (s.aux >> (turn + 1) & 1 ? turn == 6 ? 15 : 5 : 0));
    }
    set_crc(b, _seed);
    std::vector<int> sy; symbols_from_bytes(b, _m, sy);
    std::fill(p, p + 64, 0u); int n = 0; const auto put = [&](int val, unsigned fl) { p[4 + n++] = uint32_t(val << (16 - _m.sf)) | fl << 16; };
    for (int i = 0; i < _m.preamble; i++) put(0, 0);
    put(8, 0), put(16, 0), put(0, 1), put(0, 1), put(64, 3);
    for (int i = 0; i < _m.fine_syms; i++) put(1, 0);
    for (int v : sy) put(v, 0);
    // a UID that ends in an even byte has every chirp mirrored ("InvertIQ" is its last bit)
    if (mirrored())
      for (int i = 0; i < n; i++) p[4 + i] ^= 1u << 16;
    // the frequency's jump at the border before each symbol, in chips: the PSM corrects the phase by it
    for (int i = 0, last = 0; i < n; i++) {
      const int S = 1 << _m.sf, val = int((p[4 + i] & 0xffff) >> (16 - _m.sf)), fl = int(p[4 + i] >> 16), len = fl & 2 ? S / 4 : S, from = fl & 2 ? (val - S / 4 + S) % S : val;
      const int first = fl & 1 ? S - from : from; int end = from + len; if (end > S) end -= S;
      if (i) p[4 + i] |= uint32_t(uint16_t((first - last) * 4)) << 16;
      last = fl & 1 ? S - end : end;
    }
    p[0] = uint32_t(lo(ch)), p[1] = uint32_t(n), p[2] = 208u | 314u << 16, p[3] = 0;
    return n;
  }
  std::vector<int> order; // the oscillator's frequencies, MHz

private:
  const Mode &_m; const Uid _uid; const uint16_t _seed; const std::array<uint8_t, kHopLength> _seq; const int _fixed;
  std::map<int, int> _los;
};
static void tones(const std::string &name) {
  std::vector<uint32_t> lib; std::vector<uint8_t> pick;
  // 32 tones of 256 words: twice the same 128, 89 starts and a piece's rest. The PSM takes the two in turn: a piece must not contain the
  // last word of the one before it, which the player still stops at until the PSM has written the new one.
  const int kAmp = 900; // (950 is the most that is not cut)
  for (int r = 0; r < 32; r++) {
    const double f = 2.4e6 + (r - 15.5) * kBw / 32;
    for (int n = 0; n < 256; n++) { const double p = 2 * M_PI * f * (n & 127) / 40e6; lib.push_back(uint32_t(std::lround(kAmp * std::cos(p))) << 16 | (uint32_t(std::lround(kAmp * std::sin(p))) & 0xffff)); }
    for (int b = 0; b < 128; b++) { double e = 9; int best = 0; for (int n = 0; n < 89; n++) { double d = std::fmod(f * n / 40e6 - (b + .5) / 128 + 8, 1.0); d = std::min(d, 1 - d); if (d < e) e = d, best = n; } pick.push_back(uint8_t(best)); }
  }
  lib.resize(8192), pick.resize(4992);
  file(name + ".lib", lib.data(), 4 * lib.size()), file(name + ".pick", pick.data(), pick.size());
}
static void job(const std::string &name, const Maker &m, int packets) {
  FILE *f = fopen((name + ".json").c_str(), "w"); fprintf(f, "{\"los\":["); for (size_t i = 0; i < m.order.size(); i++) fprintf(f, "%s%d", i ? "," : "", m.order[i]);
  fprintf(f, "],\"packets\":%d,\"slot_us\":%d}\n", packets, m.mode().slot_us); fclose(f);
}
static int live(const std::string &name) {
  std::string l; if (!std::getline(std::cin, l) || l.empty()) return fputs("no phrase\n", stderr), 2;
  Maker m(l, -1); for (int k = 0; k < kHopLength; k++) m.lo(m.channel(k * m.mode().hop_every));
  if (m.order.size() > 80) return 1;
  tones(name), job(name, m, 0);
  uint8_t b[kBytes]; uint32_t w[64]; int k; Sticks s;
  puts("ready"), fflush(stdout);
  while (std::getline(std::cin, l)) {
    if (sscanf(l.c_str(), "%d %d %d %d %d %u", &k, &s.ch[0], &s.ch[1], &s.ch[2], &s.ch[3], &s.aux) != 6 || k < 0) return fputs("not a packet's line\n", stderr), 2;
    for (int &c : s.ch) c = std::clamp(c, 0, 1023);
    m.packet(k, s, b, w), fwrite(w, 4, 64, stdout), fflush(stdout);
  }
  return 0;
}
int main(int argc, char **v) {
  if (argc == 3 && v[1] == std::string("--live")) return live(v[2]);
  if (argc < 4) return puts("packets NAME SECONDS PHRASE [CHANNEL]\npackets --live NAME"), 2;
  const std::string name = v[1]; const int N = int(atof(v[2]) * 50), fixed = argc > 4 ? atoi(v[4]) : -1;
  Maker m(v[3], fixed);
  std::vector<uint32_t> pkt(size_t(64 * N)); std::string truth;
  for (int k = 0; k < N; k++) {
    uint8_t b[kBytes]; const int n = m.packet(k, {{(k * 16 + 5) & 1023, 512, 0, 512}, 0}, b, &pkt[size_t(64 * k)]); // the first stick moves, to tell packets apart
    char t[80]; snprintf(t, sizeof t, "%d %.1f ", k, 2400.4 + m.channel(k)); truth += t; for (int j = 0; j < kBytes; j++) snprintf(t, sizeof t, "%02x", b[j]), truth += t; truth += "\n";
    if (!k) printf("%d symbols, %.3f ms, seed %04x, chirps %s\n", n, m.mode().burst_s() * 1e3, m.seed(), m.mirrored() ? "mirrored" : "as usual");
  }
  if (m.order.size() > 80) return puts("too many channels"), 1;
  tones(name), job(name, m, N), file(name + ".pkt", pkt.data(), 4 * pkt.size()), file(name + ".truth", truth.data(), truth.size());
}

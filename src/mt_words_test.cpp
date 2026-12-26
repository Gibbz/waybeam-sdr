// SPDX-License-Identifier: GPL-2.0-only
// Offline check of mt_unpack (mt_words.h) against the plain way, a word at a time: the same banks, and full() called at the
// same words, whatever the reads' lengths and wherever a run or a piece begins. Exit 0 = all pass.
#include "mt_words.h"

#include <cstdio>
#include <random>

namespace {
constexpr size_t kBank = 64; // (short: many ends of a bank)

struct Rx {
  bool odd = false, skip_b = false;
  uint32_t half = 0;
  std::vector<uint64_t> bank = std::vector<uint64_t>(kBank), out; // out: every full bank, and what full() was told
  size_t fill = 0;
  void full(size_t left) {
    out.insert(out.end(), bank.begin(), bank.end());
    out.push_back(left);
    fill = 0;
  }
  // (half only while its pair is open: after that nothing reads it)
  bool operator==(const Rx &r) const {
    return out == r.out && bank == r.bank && fill == r.fill && odd == r.odd && skip_b == r.skip_b && (!odd || skip_b || half == r.half);
  }
};

void plain(Rx &r, const uint32_t *buf, size_t words, bool both) {
  for (size_t i = 0; i < words; i++) {
    const uint32_t w = buf[i];
    const uint64_t iq = ((w >> 18) & 0xfff) | static_cast<uint64_t>((w >> 2) & 0xfff) << 12;
    if (both) {
      r.odd = !r.odd;
      if (r.skip_b) {
        r.skip_b = false;
        continue;
      }
      if (r.odd) {
        r.half = w;
        continue;
      }
      r.bank[r.fill++] = ((r.half >> 18) & 0xfff) | static_cast<uint64_t>((r.half >> 2) & 0xfff) << 12 | iq << 24;
    } else {
      r.bank[r.fill++] = iq;
    }
    if (r.fill == kBank)
      r.full(words - 1 - i);
  }
}
} // namespace

int main() {
  std::mt19937 rnd(1);
  int bad = 0;
  for (int run = 0; run < 20000; run++) {
    const bool both = run & 1;
    Rx a, b;
    a.odd = rnd() & 1; // a retune leaves the stream on either chain's word
    a.skip_b = both && a.odd;
    b = a;
    for (int read = 0; read < 12; read++) {
      const size_t words = rnd() % (rnd() % 3 ? 5 : 5 * kBank);
      std::vector<uint32_t> buf(words); // (its own size, for a sanitizer)
      for (uint32_t &w : buf)
        w = static_cast<uint32_t>(rnd());
      if (rnd() % 8 == 0) // gapped: another piece, so a new bank
        a.fill = b.fill = 0;
      plain(a, buf.data(), words, both);
      wsdr::mt_unpack(buf.data(), words, both, b.odd, b.skip_b, b.half, b.bank, b.fill, [&](size_t left) { b.full(left); });
      if (a != b) {
        if (!bad++)
          std::printf("FAIL run %d (%s), read %d of %zu words\n", run, both ? "both chains" : "one chain", read, words);
        break;
      }
    }
  }
  std::printf(bad ? "%d runs differ\n" : "ok\n", bad);
  return bad != 0;
}

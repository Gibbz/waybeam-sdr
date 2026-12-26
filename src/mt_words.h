// SPDX-License-Identifier: GPL-2.0-only
// The words an MT7922 or MT7921 sends, as reads bring them, into banks of 8822B LA words. 80 million a second at 40 MS/s
// with both chains: whole pairs, up to the end of the bank, go through loops the compiler makes vector code of.
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wsdr {

// One card word: I [29:16], Q [13:0], 14-bit two's complement, bits 1:0 zero -> the 12-bit fields.
inline uint64_t mt_iq12(uint32_t w) { return ((w >> 18) & 0xfffu) | (static_cast<uint64_t>((w >> 2) & 0xfffu) << 12); }

// The words of one read into bank, from fill on. full(left): the bank is full, and left words of the read follow its last one;
// it must set fill back to 0. Both chains, whose words alternate (a read may begin and end on either):
//   odd: the next word is chain 1's;
//   skip_b: ... and its chain 0 word was not for this run, so it is dropped;
//   half: else that chain 0 word, from the read before.
// One chain: the three are left alone.
template <class Full>
void mt_unpack(const uint32_t *buf, size_t words, bool both, bool &odd, bool &skip_b, uint32_t &half, std::vector<uint64_t> &bank, size_t &fill, Full &&full) {
  size_t i = 0;
  if (both && odd && words) { // the second word of a pair
    const uint32_t w = buf[i++];
    odd = false;
    if (!skip_b) {
      bank[fill++] = mt_iq12(half) | (mt_iq12(w) << 24);
      if (fill == bank.size())
        full(words - i);
    }
    skip_b = false;
  }
  const size_t per = both ? 2 : 1; // words a sample
  while (words - i >= per) {
    const size_t m = std::min((words - i) / per, bank.size() - fill);
    const uint32_t *__restrict from = buf + i;
    uint64_t *__restrict to = bank.data() + fill;
    if (both)
      for (size_t k = 0; k < m; k++)
        to[k] = mt_iq12(from[2 * k]) | (mt_iq12(from[2 * k + 1]) << 24);
    else
      for (size_t k = 0; k < m; k++)
        to[k] = mt_iq12(from[k]);
    i += per * m;
    fill += m;
    if (fill == bank.size())
      full(words - i);
  }
  if (i < words) { // the first word of a pair
    half = buf[i];
    odd = true;
  }
}

} // namespace wsdr

// SPDX-License-Identifier: GPL-3.0-or-later
#include "inflate.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace cleanpc {
namespace {

constexpr unsigned kFastBits = 10;

uint64_t little64(const uint8_t* b) {
  uint64_t v = 0;
  if constexpr (std::endian::native == std::endian::little)
    std::memcpy(&v, b, 8);
  else
    for (int i = 0; i < 8; i++) v |= uint64_t(b[i]) << (8 * i);
  return v;
}

class Huffman {
 public:
  // False when the lengths do not describe a usable code.
  bool build(std::span<const uint8_t> lengths) {
    count_.fill(0);
    fast_.fill(0);
    for (uint8_t l : lengths) count_[l]++;
    count_[0] = 0;
    int left = 1;
    for (size_t l = 1; l < count_.size(); l++) {
      left = left * 2 - count_[l];
      if (left < 0) return false;
    }
    std::array<uint16_t, 16> place{}, code{};
    for (size_t l = 1; l < 15; l++) {
      place[l + 1] = uint16_t(place[l] + count_[l]);
      code[l + 1] = uint16_t((code[l] + count_[l]) << 1);
    }
    const size_t used = size_t(place[15] + count_[15]);
    for (size_t s = 0; s < lengths.size(); s++) {
      const unsigned l = lengths[s];
      if (!l) continue;
      symbol_[place[l]++] = uint16_t(s);
      const unsigned c = code[l]++;
      if (l > kFastBits) continue;
      unsigned reversed = 0;
      for (unsigned b = 0; b < l; b++) reversed |= ((c >> b) & 1) << (l - 1 - b);
      for (unsigned i = reversed; i < fast_.size(); i += 1u << l) fast_[i] = uint16_t(s << 4 | l);
    }
    // only a code with a single symbol may leave bit patterns unused
    return left == 0 || used <= 1;
  }

  // The next 15 bits in, the symbol and its length out. Length 0 means no such code.
  unsigned decode(uint32_t bits, unsigned& length) const {
    if (const uint16_t f = fast_[bits & (fast_.size() - 1)]) {
      length = f & 15;
      return f >> 4;
    }
    int code = 0, first = 0, index = 0;
    for (unsigned l = 1; l < 16; l++) {
      code |= int(bits & 1);
      bits >>= 1;
      const int n = count_[l];
      if (code - n < first) {
        length = l;
        return symbol_[size_t(index + code - first)];
      }
      index += n;
      first = (first + n) << 1;
      code <<= 1;
    }
    length = 0;
    return 0;
  }

 private:
  std::array<uint16_t, 16> count_{};
  std::array<uint16_t, 288> symbol_{};
  std::array<uint16_t, 1u << kFastBits> fast_{};  // symbol << 4 | length
};

class Inflater {
 public:
  Inflater(std::span<const uint8_t> in, std::span<uint8_t> out, bool deflate64, size_t before) : in_(in), out_(out), wide_(deflate64), at_(before) {}

  Inflated run() {
    bool last = false, good = true;
    while (good && !last) {
      last = bits(1);
      switch (bits(2)) {
        case 0: good = stored(); break;
        case 1: good = fixed(); break;
        case 2: good = dynamic() && block(codes_, distances_); break;
        default: good = false;
      }
      good = good && !past_;
    }
    return {at_, good && at_ == out_.size()};
  }

 private:
  void fill() {
    if (in_.size() - next_ >= 8) {
      // Bits that do not count yet can stay in hold_, because the same ones are added again later.
      hold_ |= little64(in_.data() + next_) << have_;
      const unsigned bytes = (63 - have_) / 8;
      next_ += bytes;
      have_ += bytes * 8;
      return;
    }
    while (have_ <= 56) {
      if (next_ < in_.size()) {
        hold_ |= uint64_t(in_[next_++]) << have_;
      } else {
        padding_ += 8;  // zeros after the end, noticed when they are used
      }
      have_ += 8;
    }
  }

  void drop(unsigned n) {
    hold_ >>= n;
    have_ -= n;
    if (have_ < padding_) past_ = true;
  }

  uint32_t bits(unsigned n) {
    if (have_ < n) fill();
    const uint32_t v = uint32_t(hold_ & ((uint64_t(1) << n) - 1));
    drop(n);
    return v;
  }

  // 0xFFFF for a code that does not exist
  unsigned symbol(const Huffman& h) {
    if (have_ < 15) fill();
    unsigned length;
    const unsigned s = h.decode(uint32_t(hold_ & 0x7FFF), length);
    if (!length) return 0xFFFF;
    drop(length);
    return s;
  }

  bool stored() {
    drop(have_ % 8);
    const uint32_t size = bits(16), check = bits(16);
    if (past_ || size != (check ^ 0xFFFF)) return false;
    for (uint32_t i = 0; i < size; i++) {
      if (at_ == out_.size()) return false;
      out_[at_] = uint8_t(bits(8));
      if (past_) return false;
      at_++;
    }
    return true;
  }

  // The codes that every block of this type has. They are made once, because a block can be as short as ten bits.
  struct Fixed {
    Huffman codes, distances;
    Fixed() {
      std::array<uint8_t, 288> l;
      std::fill(l.begin(), l.begin() + 144, uint8_t(8));
      std::fill(l.begin() + 144, l.begin() + 256, uint8_t(9));
      std::fill(l.begin() + 256, l.begin() + 280, uint8_t(7));
      std::fill(l.begin() + 280, l.end(), uint8_t(8));
      std::array<uint8_t, 32> d;
      d.fill(5);
      codes.build(l), distances.build(d);
    }
  };

  bool fixed() {
    static const Fixed same;
    return block(same.codes, same.distances);
  }

  bool dynamic() {
    const unsigned codes = bits(5) + 257, distances = bits(5) + 1, lengths = bits(4) + 4;
    if (codes > 286 || (distances > 30 && !wide_)) return false;
    static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    std::array<uint8_t, 19> first{};
    for (unsigned i = 0; i < lengths; i++) first[kOrder[i]] = uint8_t(bits(3));
    if (!codes_.build(first)) return false;
    std::array<uint8_t, 318> l{};
    for (unsigned i = 0; i < codes + distances;) {
      const unsigned s = symbol(codes_);
      if (s < 16) {
        l[i++] = uint8_t(s);
        continue;
      }
      if (s > 18 || (s == 16 && !i)) return false;
      const uint8_t value = s == 16 ? l[i - 1] : uint8_t(0);
      const unsigned times = s == 16 ? 3 + bits(2) : s == 17 ? 3 + bits(3) : 11 + bits(7);
      if (i + times > codes + distances) return false;
      for (unsigned t = 0; t < times; t++) l[i++] = value;
    }
    if (!l[256]) return false;  // the block could never end
    const std::span<const uint8_t> all(l);
    return codes_.build(all.first(codes)) && distances_.build(all.subspan(codes, distances));
  }

  bool block(const Huffman& codes, const Huffman& distances) {
    static constexpr uint16_t kLength[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static constexpr uint8_t kLengthBits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    // the last two only exist in Deflate64
    static constexpr uint16_t kDistance[32] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577, 32769, 49153};
    while (!past_) {
      const unsigned s = symbol(codes);
      if (s == 256) return true;
      if (s < 256) {
        if (at_ == out_.size() || past_) return false;
        out_[at_++] = uint8_t(s);
        continue;
      }
      if (s > 285) return false;
      // Deflate64 can repeat up to 65,538 bytes with this one
      size_t length = wide_ && s == 285 ? 3 + bits(16) : kLength[s - 257] + bits(kLengthBits[s - 257]);
      const unsigned d = symbol(distances);
      if (d > (wide_ ? 31u : 29u)) return false;
      const size_t distance = kDistance[d] + bits(d < 4 ? 0 : d / 2 - 1);
      if (distance > at_ || past_) return false;
      const bool fits = length <= out_.size() - at_;
      if (!fits) length = out_.size() - at_;
      if (distance >= length) {
        if (length) std::memcpy(&out_[at_], &out_[at_ - distance], length);
        at_ += length;
      } else {
        for (; length; length--, at_++) out_[at_] = out_[at_ - distance];
      }
      if (!fits) return false;
    }
    return false;
  }

  std::span<const uint8_t> in_;
  std::span<uint8_t> out_;
  const bool wide_;
  size_t at_, next_ = 0;
  uint64_t hold_ = 0;
  unsigned have_ = 0, padding_ = 0;
  bool past_ = false;
  Huffman codes_, distances_;
};

}  // namespace

Inflated inflate(std::span<const uint8_t> in, std::span<uint8_t> out, bool deflate64, size_t before) { return Inflater(in, out, deflate64, before).run(); }

uint32_t crc32(std::span<const uint8_t> b) {
  // tables[n][v] is what the byte v does to the checksum when n more bytes follow it, so eight bytes can be done at once
  static const auto tables = [] {
    std::array<std::array<uint32_t, 256>, 8> t{};
    for (uint32_t i = 0; i < 256; i++) {
      t[0][i] = i;
      for (int k = 0; k < 8; k++) t[0][i] = t[0][i] & 1 ? t[0][i] >> 1 ^ 0xEDB88320 : t[0][i] >> 1;
    }
    for (size_t n = 1; n < 8; n++)
      for (size_t i = 0; i < 256; i++) t[n][i] = t[n - 1][i] >> 8 ^ t[0][t[n - 1][i] & 0xFF];
    return t;
  }();
  uint32_t c = 0xFFFFFFFF;
  for (; b.size() >= 8; b = b.subspan(8)) {
    const uint64_t v = little64(b.data()) ^ c;
    c = 0;
    for (size_t n = 0; n < 8; n++) c ^= tables[7 - n][v >> (8 * n) & 0xFF];
  }
  for (uint8_t v : b) c = tables[0][(c ^ v) & 0xFF] ^ c >> 8;
  return ~c;
}

}  // namespace cleanpc

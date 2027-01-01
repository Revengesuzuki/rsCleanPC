// Formats: https://learn.microsoft.com/previous-versions/bb417343(v=msdn.10) for cabinets and MSZIP, and [MS-PATCH] for LZX
// SPDX-License-Identifier: GPL-3.0-or-later
#include "cab.hpp"

#include "inflate.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <vector>

namespace cleanpc {
namespace {

using Bytes = std::span<const uint8_t>;
constexpr size_t kFrame = 32768;  // what one block of data unpacks to, except for the last one

[[noreturn]] void damaged() { throw std::runtime_error("the cabinet in the installer is damaged"); }

uint32_t number(Bytes b, size_t at, unsigned size) {
  if (at > b.size() || size > b.size() - at) damaged();
  uint32_t v = 0;
  for (unsigned i = 0; i < size; i++) v |= uint32_t(b[at + i]) << (8 * i);
  return v;
}

std::string text(Bytes b, size_t& at) {
  std::string s;
  while (number(b, at, 1)) s += char(b[at++]);
  at++;
  return s;
}

// Words of 16 bits, the highest bit first. After the end there are zeros, which is noticed when they are used.
class Bits {
 public:
  explicit Bits(Bytes b) : b_(b) {}
  uint32_t peek16() {
    while (have_ < 16) {
      hold_ = hold_ << 16 | (next_ + 1 < b_.size() ? uint32_t(b_[next_] | b_[next_ + 1] << 8) : 0);
      next_ += 2;
      have_ += 16;
    }
    return uint32_t(hold_ >> (have_ - 16)) & 0xFFFF;
  }
  void drop(unsigned n) { have_ -= n; }
  uint32_t get(unsigned n) {
    if (!n) return 0;
    if (n > 16) {
      const uint32_t high = get(n - 16);
      return high << 16 | get(16);
    }
    const uint32_t v = peek16() >> (16 - n);
    drop(n);
    return v;
  }
  void align() { have_ -= have_ % 16; }
  // the place of the next byte, after which plain bytes can be read
  size_t bytes() {
    if (have_ % 16) align();
    else get(16);
    const size_t at = next_ - have_ / 8;
    return at;
  }
  void jump(size_t at) { next_ = at, have_ = 0, hold_ = 0; }
  bool past() const { return next_ - have_ / 8 > b_.size() + 1; }

 private:
  Bytes b_;
  size_t next_ = 0;
  uint64_t hold_ = 0;
  unsigned have_ = 0;
};

template <size_t kSymbols>
class Code {
 public:
  bool build(std::span<const uint8_t> lengths) {
    std::array<uint32_t, 18> place{};
    count_.fill(0), fast_.fill(0);
    for (uint8_t l : lengths) count_[l]++;
    count_[0] = 0;
    uint32_t code = 0;
    for (size_t l = 1; l <= 16; l++) {
      place[l + 1] = place[l] + count_[l];
      first_[l] = code, start_[l] = place[l];
      code = (code + count_[l]) << 1;
      if (code > 2u << l) return false;
    }
    for (size_t s = 0; s < lengths.size(); s++)
      if (lengths[s]) symbol_[place[lengths[s]]++] = uint16_t(s);
    for (size_t l = 1; l <= kFast; l++)
      for (uint32_t i = 0; i < count_[l]; i++)
        std::fill_n(&fast_[(first_[l] + i) << (kFast - l)], size_t(1) << (kFast - l), uint16_t(symbol_[start_[l] + i] * 16u + l));
    return true;
  }
  // kSymbols when there is no such code
  unsigned next(Bits& in) const {
    const uint32_t v = in.peek16();
    if (const uint16_t f = fast_[v >> (16 - kFast)]) return in.drop(f & 15), f >> 4;
    for (unsigned l = kFast + 1; l <= 16; l++) {
      const uint32_t code = v >> (16 - l);
      if (code >= first_[l] && code - first_[l] < count_[l]) return in.drop(l), symbol_[start_[l] + code - first_[l]];
    }
    return kSymbols;
  }

 private:
  static constexpr size_t kFast = 10;
  std::array<uint32_t, 17> count_{}, first_{}, start_{};
  std::array<uint16_t, kSymbols> symbol_{};
  std::array<uint16_t, 1 << kFast> fast_{};
};

class Lzx {
 public:
  Lzx(Bytes in, std::span<uint8_t> out, unsigned window) : in_(in), all_(in), out_(out) {
    static constexpr unsigned kSlots[] = {30, 32, 34, 36, 38, 42, 50};
    slots_ = kSlots[window - 15];
    for (unsigned s = 1; s < base_.size(); s++) base_[s] = base_[s - 1] + (1u << extra(s - 1));
  }

  bool run() {
    if (in_.get(1)) calls_ = in_.get(32);
    while (at_ < out_.size()) {
      const size_t stop = std::min(out_.size(), at_ + kFrame);
      while (at_ < stop) {
        if (!left_ && !block()) return false;
        const size_t end = std::min(stop, at_ + left_), before = at_;
        if (!(type_ == 3 ? copy(end) : repeat(end)) || in_.past()) return false;
        left_ -= at_ - before;
      }
      if (type_ != 3) in_.align();
    }
    if (calls_) translate();
    return true;
  }

 private:
  static unsigned extra(unsigned slot) { return slot < 4 ? 0 : std::min(slot / 2 - 1, 17u); }

  bool block() {
    if (type_ == 3 && odd_) in_.jump(plain_ + 1);
    type_ = in_.get(3);
    left_ = in_.get(24);
    odd_ = false;
    if (!left_ || in_.past()) return false;
    if (type_ == 3) {
      plain_ = in_.bytes();
      if (plain_ + 12 > all_.size()) return false;
      for (uint32_t& r : recent_) r = number(all_, plain_, 4), plain_ += 4;
      odd_ = left_ % 2;
      return true;
    }
    if (type_ != 1 && type_ != 2) return false;
    if (type_ == 2) {
      std::array<uint8_t, 8> l;
      for (uint8_t& v : l) v = uint8_t(in_.get(3));
      if (!aligned_.build(l)) return false;
    }
    const std::span<uint8_t> main = std::span(main_).first(256 + 8 * slots_);
    return lengths(main.first(256)) && lengths(main.subspan(256)) && mainCode_.build(main) && lengths(length_) && lengthCode_.build(length_);
  }

  bool lengths(std::span<uint8_t> to) {
    std::array<uint8_t, 20> l;
    for (uint8_t& v : l) v = uint8_t(in_.get(4));
    Code<20> code;
    if (!code.build(l)) return false;
    for (size_t i = 0; i < to.size();) {
      unsigned s = code.next(in_);
      size_t times = 1;
      if (s == 20 || in_.past()) return false;
      if (s == 17) times = 4 + in_.get(4);
      if (s == 18) times = 20 + in_.get(5);
      if (s == 19) {
        times = 4 + in_.get(1);
        if ((s = code.next(in_)) > 16) return false;
      }
      if (times > to.size() - i) return false;
      const uint8_t v = s > 16 ? uint8_t(0) : uint8_t((to[i] + 17 - s) % 17);
      for (; times; times--) to[i++] = v;
    }
    return true;
  }

  bool copy(size_t end) {
    if (end - at_ > all_.size() - plain_) return false;
    std::copy_n(all_.begin() + ptrdiff_t(plain_), end - at_, out_.begin() + ptrdiff_t(at_));
    plain_ += end - at_, at_ = end;
    in_.jump(plain_);
    return true;
  }

  bool repeat(size_t end) {
    while (at_ < end) {
      unsigned s = mainCode_.next(in_);
      if (s < 256) {
        out_[at_++] = uint8_t(s);
        continue;
      }
      if (s >= 256 + 8 * slots_) return false;
      s -= 256;
      size_t length = (s & 7) + 2;
      if (length == 9) {
        const unsigned more = lengthCode_.next(in_);
        if (more == 249) return false;
        length += more;
      }
      const unsigned slot = s >> 3;
      if (slot > 2) {
        const unsigned bits = extra(slot);
        uint32_t offset = base_[slot] - 2;
        if (type_ == 2 && bits >= 3) {
          offset += in_.get(bits - 3) << 3;
          const unsigned low = aligned_.next(in_);
          if (low == 8) return false;
          offset += low;
        } else {
          offset += in_.get(bits);
        }
        recent_ = {offset, recent_[0], recent_[1]};
      } else {
        std::swap(recent_[0], recent_[slot]);
      }
      if (!recent_[0] || recent_[0] > at_ || length > end - at_ || in_.past()) return false;
      for (; length; length--, at_++) out_[at_] = out_[at_ - recent_[0]];
    }
    return true;
  }

  // The compressor makes the targets of the x86 instruction "call" absolute, because then they repeat more often.
  void translate() {
    for (size_t frame = 0; frame < out_.size() && frame < kFrame * kFrame; frame += kFrame) {
      const size_t size = std::min(kFrame, out_.size() - frame);
      for (size_t i = 0; i + 10 < size; i++) {
        if (out_[frame + i] != 0xE8) continue;
        const int64_t here = int64_t(frame + i), target = int32_t(number(out_, frame + i + 1, 4));
        if (target >= -here && target < int64_t(calls_)) {
          const uint32_t v = uint32_t(target >= 0 ? target - here : target + int64_t(calls_));
          for (unsigned k = 0; k < 4; k++) out_[frame + i + 1 + k] = uint8_t(v >> (8 * k));
        }
        i += 4;
      }
    }
  }

  Bits in_;
  Bytes all_;
  std::span<uint8_t> out_;
  unsigned slots_ = 0, type_ = 0;
  uint32_t calls_ = 0;
  size_t at_ = 0, left_ = 0, plain_ = 0;
  bool odd_ = false;
  std::array<uint32_t, 3> recent_{1, 1, 1};
  std::array<uint32_t, 51> base_{};
  std::array<uint8_t, 656> main_{};
  std::array<uint8_t, 249> length_{};
  Code<656> mainCode_;
  Code<249> lengthCode_;
  Code<8> aligned_;
};

// Of a block of data. The last one to three bytes count in the other direction.
uint32_t checksum(Bytes b, uint32_t sum) {
  size_t at = 0;
  for (; b.size() - at >= 4; at += 4) sum ^= number(b, at, 4);
  uint32_t rest = 0;
  for (; at < b.size(); at++) rest = rest << 8 | b[at];
  return sum ^ rest;
}

struct Folder {
  uint32_t data, blocks, method;
};

// Returns why it could not be unpacked, or nothing.
const char* unpack(Bytes cab, const Folder& f, unsigned reserved, size_t size, size_t& effort, size_t& seen, std::vector<uint8_t>& out) {
  constexpr const char* kDamaged = "the cabinet in the installer is damaged there";
  const unsigned method = f.method & 15, window = f.method >> 8 & 31;
  if (method == 2 || method > 3 || (method == 3 && (window < 15 || window > 21))) return "it uses a compression that is not supported";
  size_t at = f.data, whole = 0, packed = 0;
  struct Block {
    Bytes in;
    size_t to;
    uint32_t sum, sizes;
  };
  std::vector<Block> blocks;
  for (uint32_t i = 0; i < f.blocks; i++) {
    const size_t in = number(cab, at + 4, 2), to = number(cab, at + 6, 2);
    if (to > kFrame || (to != kFrame && i + 1 != f.blocks) || in > cab.size() - at || cab.size() - at - in < 8 + reserved) return kDamaged;
    blocks.push_back({cab.subspan(at + 8 + reserved, in), to, number(cab, at, 4), number(cab, at + 4, 4)});
    at += 8 + reserved + in, whole += to, packed += in;
  }
  if (whole < size) return kDamaged;
  seen += packed;
  // many folders can share the same data
  const size_t more = seen > cab.size() ? whole + packed : whole > 20 * packed ? whole - 20 * packed : 0;
  if (more > effort) return "the installer has too much in it to look at this file as well";
  effort -= more;
  // 0 stands for no checksum, and with more in the header it is not clear what it covers
  for (const Block& b : blocks)
    if (b.sum && !reserved && (checksum(b.in, 0) ^ b.sizes) != b.sum) return kDamaged;
  out.assign(whole, 0);
  if (method == 3) {
    std::vector<uint8_t> all;
    for (const Block& b : blocks) all.insert(all.end(), b.in.begin(), b.in.end());
    return unpackLzx(all, out, window) ? nullptr : kDamaged;
  }
  size_t done = 0;
  for (const auto& [in, to, sum, sizes] : blocks) {
    if (method == 0) {
      if (in.size() != to) return kDamaged;
      std::copy(in.begin(), in.end(), out.begin() + ptrdiff_t(done));
    } else {
      const size_t before = std::min(done, kFrame);
      if (in.size() < 2 || in[0] != 'C' || in[1] != 'K' || !inflate(in.subspan(2), std::span(out).subspan(done - before, before + to), false, before).complete) return kDamaged;
    }
    done += to;
  }
  return nullptr;
}

}  // namespace

bool unpackLzx(Bytes in, std::span<uint8_t> out, unsigned window) { return Lzx(in, out, window).run(); }

void readCab(Bytes cab, size_t& effort, const CabFile& found) {
  if (number(cab, 0, 4) != 0x4643534D) damaged();
  const uint32_t folderCount = number(cab, 26, 2), fileCount = number(cab, 28, 2), flags = number(cab, 30, 2);
  size_t at = 36, ofFolder = 0, ofData = 0;
  if (flags & 4) {
    ofFolder = number(cab, 38, 1), ofData = number(cab, 39, 1);
    at = 40 + number(cab, 36, 2);
  }
  for (int i = 0; i < (flags & 1 ? 2 : 0) + (flags & 2 ? 2 : 0); i++) text(cab, at);
  std::vector<Folder> folders;
  for (uint32_t i = 0; i < folderCount; i++, at += 8 + ofFolder) folders.push_back({number(cab, at, 4), number(cab, at + 4, 2), number(cab, at + 6, 2)});
  struct File {
    std::string name;
    size_t size, start;
    uint32_t folder;
  };
  std::vector<File> files;
  at = number(cab, 16, 4);
  for (uint32_t i = 0; i < fileCount; i++) {
    File f{"", number(cab, at, 4), number(cab, at + 4, 4), number(cab, at + 8, 2)};
    at += 16;
    f.name = text(cab, at);
    files.push_back(std::move(f));
  }
  std::stable_sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.folder < b.folder; });
  std::vector<uint8_t> bytes;
  size_t seen = 0;
  for (size_t i = 0; i < files.size();) {
    size_t end = i, size = 0;
    for (; end < files.size() && files[end].folder == files[i].folder; end++) size = std::max(size, files[end].start + files[end].size);
    const char* why = "it is in another cabinet";
    if (files[i].folder < folders.size()) try {
        why = unpack(cab, folders[files[i].folder], unsigned(ofData), size, effort, seen, bytes);
      } catch (const std::runtime_error&) {
        why = "the cabinet in the installer is damaged there";
      }
    for (; i < end; i++) found(files[i].name, why ? Bytes{} : Bytes(bytes).subspan(files[i].start, files[i].size), why);
  }
}

}  // namespace cleanpc

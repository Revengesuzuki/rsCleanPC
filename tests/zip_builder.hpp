// Makes zip files in memory, so the tests can damage them in known places.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pe_builder.hpp"

#include <cstdint>
#include <string>
#include <vector>

struct ZipBuilder {
  struct Entry {
    std::string name;
    std::vector<uint8_t> content;
    std::vector<uint8_t> packed;  // empty: stored as it is
    int method = 0, flags = 0;
    int wide = 0;  // numbers that are in the zip64 field: 1 for the size, 2 for the packed size, 4 for the offset
    bool again = false;  // uses the data of the entry before instead of its own
    std::string localExtra = {}, extra = {}, comment = {};
  };
  std::vector<Entry> entries;
  std::string before, comment;
  bool wideEnd = false;

  std::vector<uint8_t> build() const {
    std::vector<uint8_t> f(before.begin(), before.end()), list;
    auto put = [](std::vector<uint8_t>& to, uint64_t v, int size) {
      for (int i = 0; i < size; i++) to.push_back(uint8_t(v >> (8 * i)));
    };
    size_t offset = 0;
    for (const Entry& e : entries) {
      const std::vector<uint8_t>& data = e.packed.empty() ? e.content : e.packed;
      if (!e.again) {
        offset = f.size() - before.size();
        put(f, 0x04034B50, 4), put(f, 20, 2), put(f, uint64_t(e.flags), 2), put(f, uint64_t(e.method), 2), put(f, 0, 4), put(f, crc(e.content), 4);
        put(f, data.size(), 4), put(f, e.content.size(), 4), put(f, e.name.size(), 2), put(f, e.localExtra.size(), 2);
        f.insert(f.end(), e.name.begin(), e.name.end());
        f.insert(f.end(), e.localExtra.begin(), e.localExtra.end());
        f.insert(f.end(), data.begin(), data.end());
      }

      put(list, 0x02014B50, 4), put(list, 20, 2), put(list, 20, 2), put(list, uint64_t(e.flags), 2), put(list, uint64_t(e.method), 2), put(list, 0, 4), put(list, crc(e.content), 4);
      std::vector<uint8_t> extra(e.extra.begin(), e.extra.end());
      const uint64_t numbers[] = {e.content.size(), data.size(), offset};
      if (e.wide) put(extra, 1, 2), put(extra, 0, 2);
      const size_t field = extra.size();
      auto low = [&](int i) { return e.wide >> i & 1 ? 0xFFFFFFFF : numbers[i]; };
      for (int i = 0; i < 3; i++)
        if (e.wide >> i & 1) put(extra, numbers[i], 8);
      if (e.wide) extra[field - 2] = uint8_t(extra.size() - field);
      put(list, low(1), 4), put(list, low(0), 4), put(list, e.name.size(), 2), put(list, extra.size(), 2), put(list, e.comment.size(), 2), put(list, 0, 8), put(list, low(2), 4);
      list.insert(list.end(), e.name.begin(), e.name.end());
      list.insert(list.end(), extra.begin(), extra.end());
      list.insert(list.end(), e.comment.begin(), e.comment.end());
    }
    const uint64_t start = f.size() - before.size(), count = entries.size();
    f.insert(f.end(), list.begin(), list.end());
    if (wideEnd) {
      const uint64_t here = f.size();
      put(f, 0x06064B50, 4), put(f, 44, 8), put(f, 45, 2), put(f, 45, 2), put(f, 0, 8), put(f, count, 8), put(f, count, 8), put(f, list.size(), 8), put(f, start, 8);
      put(f, 0x07064B50, 4), put(f, 0, 4), put(f, here, 8), put(f, 1, 4);
    }
    put(f, 0x06054B50, 4), put(f, 0, 4), put(f, wideEnd ? 0xFFFF : count, 2), put(f, wideEnd ? 0xFFFF : count, 2), put(f, wideEnd ? 0xFFFFFFFF : list.size(), 4);
    put(f, wideEnd ? 0xFFFFFFFF : start, 4), put(f, comment.size(), 2);
    f.insert(f.end(), comment.begin(), comment.end());
    return f;
  }

  static uint32_t crc(const std::vector<uint8_t>& b) {
    uint32_t c = 0xFFFFFFFF;
    for (uint8_t v : b) {
      c ^= v;
      for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xEDB88320 : c >> 1;
    }
    return ~c;
  }

  // deflate has a block type that only copies
  static std::vector<uint8_t> copyBlock(const std::vector<uint8_t>& b) {
    const uint16_t n = uint16_t(b.size()), m = uint16_t(~n);
    std::vector<uint8_t> r{1, uint8_t(n), uint8_t(n >> 8), uint8_t(m), uint8_t(m >> 8)};
    r.insert(r.end(), b.begin(), b.end());
    return r;
  }
};

// A text and what zlib makes of it: one block with its own Huffman codes.
inline std::vector<uint8_t> plainText() {
  std::string s = "MZ";
  for (int i = 0; i < 60; i++) s += "line " + std::to_string(i * i % 97) + " of " + std::to_string(i) + "\n";
  return {s.begin(), s.end()};
}

inline const std::vector<uint8_t> kDeflatedText{
    0x55, 0xD2, 0xCB, 0x6D, 0x03, 0x31, 0x0C, 0x04, 0xD0, 0xBB, 0xAB, 0xD8, 0x12, 0x56, 0xFC, 0xE8, 0x53, 0x84, 0x1B, 0xF0, 0xDD, 0x01, 0x02, 0x04,
    0x49, 0xFF, 0xB7, 0x40, 0x33, 0x23, 0x80, 0xBE, 0x91, 0x10, 0x29, 0x3E, 0x6A, 0xF7, 0xF9, 0xFA, 0xF9, 0xFE, 0x7D, 0x5F, 0xF7, 0xF5, 0xF7, 0x75,
    0xDD, 0x0F, 0xC4, 0x6D, 0xC7, 0x8D, 0x71, 0xEC, 0xD8, 0x18, 0xAF, 0x1D, 0xBB, 0x6A, 0xFA, 0x4E, 0x82, 0x89, 0xE5, 0x4E, 0x92, 0x89, 0xE3, 0xA4,
    0xAB, 0x1D, 0x3D, 0x83, 0x49, 0xC7, 0x65, 0x93, 0xC9, 0xC4, 0x94, 0xA5, 0x1E, 0x4C, 0xD4, 0x78, 0x43, 0x59, 0x3B, 0x80, 0x81, 0x4C, 0x84, 0x61,
    0xC8, 0x84, 0x60, 0x22, 0x84, 0x93, 0x2D, 0x45, 0xE7, 0x99, 0x18, 0x0B, 0xC0, 0x26, 0x87, 0x73, 0x9C, 0x20, 0x03, 0xAB, 0x37, 0x49, 0x1A, 0xFA,
    0x4C, 0x94, 0x44, 0xA5, 0x89, 0xB2, 0xB0, 0x99, 0x89, 0x12, 0x7C, 0x1A, 0x51, 0x16, 0xA6, 0x9B, 0x2C, 0xC1, 0x3E, 0x59, 0x16, 0x2B, 0x65, 0x49,
    0xCC, 0x33, 0x59, 0x26, 0x12, 0x51, 0x3A, 0x98, 0x26, 0x8A, 0x61, 0x73, 0x17, 0x65, 0xA2, 0xD2, 0x45, 0x49, 0x5C, 0xE9, 0xA2, 0x18, 0xD0, 0x2E,
    0xCA, 0xE4, 0x77, 0x12, 0xA5, 0x03, 0xE6, 0xE7, 0xE3, 0x60, 0x82, 0x8B, 0xD2, 0x78, 0x76, 0x28, 0x58, 0xCF, 0x8F, 0x85, 0x99, 0x2C, 0x81, 0xE9,
    0x21, 0x8B, 0x63, 0x5E, 0xC8, 0xD2, 0x78, 0x26, 0x0B, 0xFF, 0x8B, 0xF3, 0x2A, 0x78, 0x87, 0x10, 0x65, 0x62, 0x78, 0x88, 0x32, 0xC0, 0x0C, 0x51,
    0x06, 0xCF, 0x44, 0x19, 0xEC, 0x9B, 0x1F, 0xD9, 0xAA, 0x95, 0x79, 0xD7, 0x5B, 0xB2, 0xD5, 0x09, 0x69, 0x75, 0x7A, 0x7A, 0x81, 0x65, 0x54, 0x73,
    0x66, 0xDD, 0x27, 0x7B, 0xDD, 0x35, 0x47, 0x7D, 0x87, 0x9C, 0xF5, 0x8D, 0x72, 0x3D, 0xFE, 0x01,
};

// Makes cabinets and .msi files in memory, so the tests can damage them in known places.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "zip_builder.hpp"

#include <algorithm>
#include <map>
#include <string>
#include <utility>
#include <vector>

using Buffer = std::vector<uint8_t>;

inline void put(Buffer& to, uint64_t v, int size) {
  for (int i = 0; i < size; i++) to.push_back(i < 8 ? uint8_t(v >> (8 * i)) : uint8_t(0));
}

// Writes LZX with codes that all have the same length, so that a code is the number of its symbol.
struct LzxWriter {
  Buffer out;
  uint32_t hold = 0;
  unsigned have = 0;

  void bits(uint32_t v, unsigned n) {
    while (n--) {
      hold = hold << 1 | (v >> n & 1);
      if (++have == 16) put(out, hold & 0xFFFF, 2), have = 0, hold = 0;
    }
  }
  void align() {
    while (have) bits(0, 1);
  }
  // Lengths that are 0 so far become the same for all: 17 - length is the difference that is written, once for each symbol.
  void lengths(size_t count, unsigned length) {
    for (unsigned s = 0; s < 20; s++) bits(s == 0 || s == 17 - length ? 1 : 0, 4);
    for (size_t i = 0; i < count; i++) bits(17 - length ? 1 : 0, 1);
  }
  // kind 1 is the plain one, and 2 has a code of its own for the low bits of an offset. For the first block of a file with a window of 32 KB.
  void begin(unsigned kind, uint32_t size) {
    bits(kind, 3), bits(size, 24);
    if (kind == 2)
      for (int i = 0; i < 8; i++) bits(3, 3);
    lengths(256, 9), lengths(8 * 30, 9), lengths(249, 8);
  }
  void letter(uint8_t c) { bits(c, 9); }
  // slot and extra say how far back, see the table of positions in [MS-PATCH]
  void repeat(unsigned slot, size_t length) {
    bits(256 + slot * 8 + unsigned(std::min<size_t>(length - 2, 7)), 9);
    if (length >= 9) bits(uint32_t(length - 9), 8);
  }
};

struct CabBuilder {
  struct Block {
    Buffer packed;
    size_t size;
  };
  struct Folder {
    std::vector<Block> blocks;
    int method = 0;  // 1 is MSZIP, and 0x0F03 is LZX with a window of 32 KB
  };
  struct File {
    std::string name;
    size_t size, start = 0;
    int folder = 0;
  };
  std::vector<Folder> folders;
  std::vector<File> files;
  int reserved = 0;  // bytes of room in the header, each folder and each block

  // One folder in which everything is stored as it is, or in the blocks of deflate that only copy.
  void add(const std::string& name, const Buffer& content, int method = 1) {
    constexpr size_t kBlock = 32768;
    Folder f{{}, method};
    for (size_t at = 0; at < content.size(); at += kBlock) {
      const Buffer part(content.begin() + ptrdiff_t(at), content.begin() + ptrdiff_t(std::min(at + kBlock, content.size())));
      Buffer packed = part;
      if (method == 1) {
        packed = {'C', 'K'};
        const Buffer copied = ZipBuilder::copyBlock(part);
        packed.insert(packed.end(), copied.begin(), copied.end());
      }
      f.blocks.push_back({packed, part.size()});
    }
    files.push_back({name, content.size(), 0, int(folders.size())});
    folders.push_back(f);
  }

  Buffer build() const {
    Buffer head, list, data;
    size_t names = 0;
    for (const File& f : files) names += 16 + f.name.size() + 1;
    const size_t start = 36 + (reserved ? 4 + size_t(reserved) : 0) + folders.size() * size_t(8 + reserved);
    for (const File& f : files) {
      put(list, f.size, 4), put(list, f.start, 4), put(list, uint64_t(f.folder), 2), put(list, 0, 6);
      list.insert(list.end(), f.name.begin(), f.name.end());
      list.push_back(0);
    }
    Buffer places;
    for (const Folder& f : folders) {
      put(places, start + names + data.size(), 4), put(places, f.blocks.size(), 2), put(places, uint64_t(f.method), 2);
      places.insert(places.end(), size_t(reserved), 0xAA);
      for (const Block& b : f.blocks) {
        put(data, 0, 4), put(data, b.packed.size(), 2), put(data, b.size, 2);
        data.insert(data.end(), size_t(reserved), 0xAA);
        data.insert(data.end(), b.packed.begin(), b.packed.end());
      }
    }
    put(head, 0x4643534D, 4), put(head, 0, 4), put(head, start + names + data.size(), 4), put(head, 0, 4), put(head, start, 4), put(head, 0, 4);
    put(head, 0x0103, 2), put(head, folders.size(), 2), put(head, files.size(), 2), put(head, reserved ? 4 : 0, 2), put(head, 0, 4);
    if (reserved) put(head, uint64_t(reserved), 2), put(head, uint64_t(reserved), 1), put(head, uint64_t(reserved), 1), head.insert(head.end(), size_t(reserved), 0xAA);
    for (const Buffer* b : {&places, &list, &data}) head.insert(head.end(), b->begin(), b->end());
    return head;
  }
};

struct MsiBuilder {
  struct Column {
    std::string name;
    int type;  // 0xD48 for a text that is a key, 0xD00 for another one, 0x502 and 0x104 for numbers of two and four bytes
  };
  struct Table {
    std::vector<Column> columns;
    std::vector<std::vector<std::string>> rows;
  };
  std::map<std::string, Table> tables{
      {"Directory", {{{"Directory", 0xD48}, {"Directory_Parent", 0xD00}, {"DefaultDir", 0xD00}}, {{"TARGETDIR", "", "SourceDir"}, {"INSTALLDIR", "TARGETDIR", "APP~1|My App"}, {"SystemFolder", "TARGETDIR", "."}}}},
      {"Component", {{{"Component", 0xD48}, {"Directory_", 0xD00}}, {{"app", "INSTALLDIR"}, {"system", "SystemFolder"}}}},
      {"File", {{{"File", 0xD48}, {"Component_", 0xD00}, {"FileName", 0xD00}, {"FileSize", 0x104}, {"Sequence", 0x502}}, {}}},
      {"Media", {{{"DiskId", 0x502}, {"LastSequence", 0x502}, {"Cabinet", 0xD00}}, {}}},
  };
  std::map<std::string, Buffer> streams;  // the ones that are no tables

  // Everything in one cabinet that is inside.
  void add(const std::string& component, const std::string& name, const Buffer& content) {
    const std::string key = "file" + std::to_string(cab.files.size() + 1);
    cab.add(key, content);
    tables["File"].rows.push_back({key, component, name, std::to_string(content.size()), std::to_string(cab.files.size())});
  }
  CabBuilder cab;
  std::map<std::string, std::string> longer;  // texts that are written in place of a short one, so that the test needs no copy for each row

  Buffer build() const {
    std::map<std::string, Buffer> all;
    MsiBuilder m = *this;
    if (!cab.files.empty()) {
      m.tables["Media"].rows.push_back({"1", std::to_string(cab.files.size()), "#one.cab"});
      m.streams.emplace("one.cab", cab.build());
    }
    std::vector<std::string> texts{""};
    const auto number = [&](const std::string& s) {
      const size_t at = size_t(std::find(texts.begin(), texts.end(), s) - texts.begin());
      if (at == texts.size()) texts.push_back(s);
      return at;
    };
    Buffer names, counts, titles, types;
    for (const auto& [name, t] : m.tables) {
      int n = 0;
      Buffer data;
      for (size_t c = 0; c < t.columns.size(); c++) {
        const int type = t.columns[c].type;
        put(names, number(name), 2), put(counts, uint64_t(++n) | 0x8000, 2), put(titles, number(t.columns[c].name), 2), put(types, uint64_t(type) | 0x8000, 2);
        for (const auto& row : t.rows) {
          if (type & 0x800) put(data, number(row[c]), 2);
          else if (type & 4) put(data, row[c].empty() ? 0 : uint64_t(std::stoll(row[c])) + 0x80000000u, 4);
          else put(data, row[c].empty() ? 0 : uint64_t(std::stoll(row[c]) + 0x8000), 2);
        }
      }
      if (!data.empty()) all["!" + name] = data;
    }
    for (const Buffer* b : {&counts, &titles, &types}) names.insert(names.end(), b->begin(), b->end());
    all["!_Columns"] = names;
    for (std::string& t : texts)
      if (const auto it = longer.find(t); it != longer.end()) t = it->second;
    Buffer pool, data;
    put(pool, 1252, 4);
    for (size_t i = 1; i < texts.size(); i++) {
      if (texts[i].size() > 0xFFFF) put(pool, 0, 2), put(pool, 1, 2), put(pool, texts[i].size(), 4);
      else put(pool, texts[i].size(), 2), put(pool, 1, 2);
      data.insert(data.end(), texts[i].begin(), texts[i].end());
    }
    all["!_StringPool"] = pool, all["!_StringData"] = data;
    for (const auto& [name, b] : m.streams) all[name] = b;
    return compound(all);
  }

  // [MS-CFB] with sectors of 512 bytes
  static Buffer compound(const std::map<std::string, Buffer>& streams) {
    constexpr uint32_t kEnd = 0xFFFFFFFE, kNone = 0xFFFFFFFF;
    Buffer body, small, list;
    std::vector<uint32_t> next, nextSmall;
    const auto store = [&](Buffer b) -> uint32_t {
      if (b.empty()) return kEnd;
      const uint32_t first = uint32_t(next.size());
      b.resize((b.size() + 511) / 512 * 512);
      for (size_t i = 0; i < b.size() / 512; i++) next.push_back(uint32_t(next.size()) + 1);
      next.back() = kEnd;
      body.insert(body.end(), b.begin(), b.end());
      return first;
    };
    const auto entry = [&](const std::string& name, int type, uint32_t start, size_t size) {
      Buffer e;
      for (uint32_t c : packed(name)) put(e, c, 2);
      const size_t length = e.size() + 2;
      e.resize(64);
      put(e, length, 2), put(e, uint64_t(type), 1), put(e, 1, 1), put(e, kNone, 4), put(e, kNone, 4), put(e, kNone, 4);
      e.resize(116);
      put(e, start, 4), put(e, size, 8);
      list.insert(list.end(), e.begin(), e.end());
    };
    entry("Root Entry", 5, 0, 0);
    for (const auto& [name, b] : streams) {
      uint32_t start = kEnd;
      if (b.size() >= 4096) {
        start = store(b);
      } else if (!b.empty()) {
        start = uint32_t(nextSmall.size());
        for (size_t i = 0; i < (b.size() + 63) / 64; i++) nextSmall.push_back(uint32_t(nextSmall.size()) + 1);
        nextSmall.back() = kEnd;
        small.insert(small.end(), b.begin(), b.end());
        small.resize((small.size() + 63) / 64 * 64);
      }
      entry(name, 2, start, b.size());
    }
    const uint32_t root = store(small);
    for (int i = 0; i < 4; i++) list[size_t(116 + i)] = uint8_t(root >> (8 * i)), list[size_t(120 + i)] = uint8_t(small.size() >> (8 * i));
    Buffer smallTable;
    for (uint32_t n : nextSmall) put(smallTable, n, 4);
    while (smallTable.size() % 512) put(smallTable, kNone, 4);
    const uint32_t directory = store(list), smallStart = store(smallTable);
    uint32_t count = 1;
    while ((next.size() + count) * 4 > count * 512) count++;
    const uint32_t tableStart = uint32_t(next.size());
    for (uint32_t i = 0; i < count; i++) next.push_back(0xFFFFFFFD);
    next.resize(count * 128, kNone);
    Buffer f{0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1};
    f.resize(24);
    put(f, 0x3E, 2), put(f, 3, 2), put(f, 0xFFFE, 2), put(f, 9, 2), put(f, 6, 2), put(f, 0, 10), put(f, count, 4), put(f, directory, 4), put(f, 0, 4), put(f, 4096, 4);
    put(f, smallStart, 4), put(f, smallTable.size() / 512, 4), put(f, kEnd, 4), put(f, 0, 4);
    for (uint32_t i = 0; i < 109; i++) put(f, i < count ? tableStart + i : kNone, 4);
    f.insert(f.end(), body.begin(), body.end());
    for (uint32_t n : next) put(f, n, 4);
    return f;
  }

  static std::vector<uint32_t> packed(const std::string& name) {
    static const std::string kLetters = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._";
    std::vector<uint32_t> r;
    for (size_t i = 0; i < name.size(); i++) {
      const size_t a = kLetters.find(name[i]), b = i + 1 < name.size() ? kLetters.find(name[i + 1]) : std::string::npos;
      if (name[i] == '!') r.push_back(0x4840);
      else if (a == std::string::npos) r.push_back(uint8_t(name[i]));
      else if (b == std::string::npos) r.push_back(uint32_t(0x4800 + a));
      else r.push_back(uint32_t(0x3800 + a + (b << 6))), i++;
    }
    return r;
  }
};

inline Buffer bytesOf(const std::string& s) { return {s.begin(), s.end()}; }

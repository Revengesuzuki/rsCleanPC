// Reads the programs and DLLs of a zip file in memory. Nothing is written to disk.
// Format: https://pkware.cachefly.net/webdocs/casestudies/APPNOTE.TXT
// SPDX-License-Identifier: GPL-3.0-or-later
#include "inflate.hpp"
#include "package.hpp"
#include "windows_list.hpp"

#include <algorithm>
#include <stdexcept>

namespace cleanpc {
namespace {

using Bytes = std::span<const uint8_t>;

constexpr uint64_t kMaxRatio = 1032;              // deflate cannot shrink anything further
constexpr uint64_t kMaxRatio64 = 29129;           // Deflate64: 65,538 bytes from 18 bits

uint64_t number(Bytes b, uint64_t at, unsigned size) {
  if (at > b.size() || size > b.size() - at) throw std::runtime_error("the zip file is damaged");
  uint64_t v = 0;
  for (unsigned i = 0; i < size; i++) v |= uint64_t(b[size_t(at) + i]) << (8 * i);
  return v;
}

Bytes part(Bytes b, uint64_t at, uint64_t size) {
  if (at > b.size() || size > b.size() - at) throw std::runtime_error("the zip file is damaged");
  return b.subspan(size_t(at), size_t(size));
}

struct Entry {
  std::string name;
  unsigned flags = 0, method = 0;
  uint32_t crc = 0;
  uint64_t packed = 0, size = 0, offset = 0;
};

struct Directory {
  std::vector<Entry> entries;
  uint64_t before = 0;  // bytes in front of the zip, as in self-extracting files
};

Directory readDirectory(Bytes zip) {
  // the end record is the last thing in the file, followed only by a comment
  uint64_t end = 0;
  bool found = false;
  for (uint64_t back = 22; back <= zip.size() && back <= 22 + 0xFFFF && !found; back++) {
    end = zip.size() - back;
    found = number(zip, end, 4) == 0x06054B50 && number(zip, end + 20, 2) <= back - 22;
  }
  if (!found) throw std::runtime_error("this is neither a complete zip file nor an .msi. A single program can only be checked together with its folder");
  uint64_t disk = number(zip, end + 4, 2), count = number(zip, end + 10, 2), size = number(zip, end + 12, 4), offset = number(zip, end + 16, 4);
  uint64_t stop = end;
  if (end >= 20 && number(zip, end - 20, 4) == 0x07064B50 && (count == 0xFFFF || size == 0xFFFFFFFF || offset == 0xFFFFFFFF)) {
    stop = number(zip, end - 12, 8);
    if (stop > zip.size() || number(zip, stop, 4) != 0x06064B50) throw std::runtime_error("the zip file is damaged");
    disk = number(zip, stop + 16, 4), count = number(zip, stop + 32, 8), size = number(zip, stop + 40, 8), offset = number(zip, stop + 48, 8);
  }
  if (disk) throw std::runtime_error("this is one part of a split zip file");
  if (size > stop || offset > stop - size) throw std::runtime_error("the zip file is damaged");

  Directory d;
  uint64_t packed = 0;
  d.before = stop - size - offset;
  const Bytes list = part(zip, stop - size, size);
  uint64_t at = 0;
  // Not up to the count, because some programs write one with only 16 bits for a zip with more files.
  while (at < list.size() && number(list, at, 4) == 0x02014B50) {
    Entry e;
    e.flags = unsigned(number(list, at + 8, 2));
    e.method = unsigned(number(list, at + 10, 2));
    e.crc = uint32_t(number(list, at + 16, 4));
    e.packed = number(list, at + 20, 4);
    e.size = number(list, at + 24, 4);
    const uint64_t nameSize = number(list, at + 28, 2), extraSize = number(list, at + 30, 2), commentSize = number(list, at + 32, 2);
    e.offset = number(list, at + 42, 4);
    const Bytes extra = part(list, at + 46 + nameSize, extraSize);
    Bytes name = part(list, at + 46, nameSize), unicode;
    for (uint64_t x = 0; x + 4 <= extra.size();) {
      const uint64_t id = number(extra, x, 2), length = number(extra, x + 2, 2);
      if (id == 1) {  // sizes that need 64 bits
        const Bytes wide = part(extra, x + 4, length);
        uint64_t w = 0;
        for (uint64_t* v : {&e.size, &e.packed, &e.offset})
          if (*v == 0xFFFFFFFF) *v = number(wide, w, 8), w += 8;
      } else if (id == 0x7075 && unicode.empty() && length > 5 && length <= extra.size() - x - 4 && extra[x + 4] == 1) {
        unicode = part(extra, x + 5, length - 1);
      }
      x += 4 + length;
    }
    // Names without the UTF-8 flag can be in any code page. Some tools add the name in UTF-8, and the checksum of the one that it stands for.
    if (!unicode.empty() && number(unicode, 0, 4) == crc32(name)) name = unicode.subspan(4);
    e.name.assign(name.begin(), name.end());
    std::replace(e.name.begin(), e.name.end(), '\\', '/');  // written by old Windows tools
    size_t start = 0;
    while (e.name.compare(start, 2, "./") == 0) start += 2;
    e.name.erase(0, start);
    at += 46 + nameSize + extraSize + commentSize;
    // a small zip could otherwise hold the same large file thousands of times
    if (e.packed <= zip.size()) packed += e.packed;  // a wrong size is noticed later, for that file alone
    if (packed > zip.size()) throw std::runtime_error("files in the zip file overlap");
    d.entries.push_back(std::move(e));
  }
  if ((d.entries.size() ^ count) & 0xFFFF || (at != list.size() && number(list, at, 4) != 0x05054B50)) throw std::runtime_error("the zip file is damaged");  // the last one is a signature
  return d;
}

// Returns why the file could not be read, or nothing.
std::string addEntry(Bytes zip, uint64_t before, const Entry& e, Package& package) {
  if (e.flags & 1) return "it is encrypted";
  const bool deflate64 = e.method == 9;
  if (e.method != 0 && e.method != 8 && !deflate64) return "it uses compression method " + std::to_string(e.method) + ", which is not supported";
  const uint64_t limit = zip.size() - before;
  if (e.offset > limit) return "the zip file is damaged there";
  const uint64_t header = before + e.offset;
  // What stands in front of the file has to agree with the list. With flag 8 some of it is only written behind the file.
  const auto agrees = [&](uint64_t at, uint64_t listed) {
    const uint64_t v = number(zip, header + at, 4);
    return v == listed || v == 0xFFFFFFFF;  // then the size stands in a zip64 field
  };
  if (number(zip, header, 4) != 0x04034B50 || number(zip, header + 8, 2) != e.method) return "the zip file is damaged there";
  if (!(number(zip, header + 6, 2) & 8) && (number(zip, header + 14, 4) != e.crc || !agrees(18, e.packed) || !agrees(22, e.size))) return "the zip file is damaged there";
  const Bytes packed = part(zip, header + 30 + number(zip, header + 26, 2) + number(zip, header + 28, 2), e.packed);

  if (e.method == 0 && e.size != e.packed) return "the zip file is damaged there";
  uint8_t start[2] = {};
  const size_t known = size_t(std::min<uint64_t>(e.size, 2));
  if (e.method == 0) std::copy_n(packed.begin(), known, start);
  if (e.method != 0 && inflate(packed, std::span(start, known), deflate64).written < known) return "the zip file is damaged there";
  const std::string name = lower(e.name);
  if ((start[0] != 'M' || start[1] != 'Z') && !isSettings(name) && !name.ends_with(".exe") && !name.ends_with(".dll")) {
    package.add(e.name, {}, start);
    return {};
  }
  if (e.size > kMaxFile) return kTooLarge;
  if (e.size / (deflate64 ? kMaxRatio64 : kMaxRatio) > e.packed) return "the zip file is damaged there";
  // a small zip can hold hundreds of times its size, and all of that is searched
  constexpr uint64_t kUsualRatio = 20, kStepsForByte = 4;
  if (const uint64_t usual = kUsualRatio * e.packed; e.size > usual) {
    const uint64_t steps = (e.size - usual) * kStepsForByte;
    if (steps > package.effort) return kFull;
    package.effort -= size_t(steps);
  }
  std::vector<uint8_t> unpacked;
  Bytes bytes = packed;
  if (e.method != 0) {
    unpacked.resize(size_t(e.size));
    if (!inflate(packed, unpacked, deflate64).complete) return "the zip file is damaged there";
    bytes = unpacked;
  }
  if (crc32(bytes) != e.crc) return "the zip file is damaged there";
  package.add(e.name, bytes, start);
  return {};
}

}  // namespace

Package readZip(Bytes zip) {
  Directory d = readDirectory(zip);
  std::sort(d.entries.begin(), d.entries.end(), [](const Entry& a, const Entry& b) { return a.name < b.name; });
  Package package;
  for (const Entry& e : d.entries) {
    if (e.name.empty() || e.name.ends_with('/')) continue;
    std::string why;
    try {
      why = addEntry(zip, d.before, e, package);
    } catch (const std::runtime_error&) {
      why = "the zip file is damaged there";
    }
    if (!why.empty()) package.unread.push_back({printable(e.name), why});
  }
  return package;
}

}  // namespace cleanpc

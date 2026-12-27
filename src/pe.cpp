// SPDX-License-Identifier: GPL-3.0-or-later
#include "pe.hpp"

#include "dotnet.hpp"

#include <algorithm>
#include <cstdio>

namespace cleanpc {
namespace {

constexpr uint64_t kNowhere = UINT64_MAX;

// Limits for damaged files. The largest real file seen while testing stays far below.
constexpr size_t kMaxDlls = 8192;
constexpr size_t kMaxFunctions = 1 << 20;
constexpr size_t kMaxDllName = 260;
constexpr size_t kMaxSymbolName = 1 << 16;
constexpr size_t kMaxNameBytes = 256u << 20;
constexpr size_t kMaxManifest = 1 << 20;
constexpr size_t kMaxMixedSections = 1000;

enum Directory { kExport = 0, kImport = 1, kResource = 2, kSettings = 10, kDelay = 13, kDotNet = 14 };

struct Section {
  uint32_t address, virtualSize, rawOffset, rawSize, flags;
};

class Reader {
 public:
  explicit Reader(std::span<const uint8_t> bytes) : b_(bytes) {}

  PeResult read() {
    uint16_t mz = 0;
    if (!at(0, mz) || mz != 0x5A4D) return {};
    uint32_t pe = 0, signature = 0;
    // DOS programs also start with MZ and are not our business
    if (!at(0x3C, pe) || !at(pe, signature) || (signature & 0xFFFF) != 0x4550) return {};
    if (signature != 0x4550 || !headers(uint64_t(pe) + 4)) return {PeStatus::damaged, {}};
    imports();
    delayedImports();
    exports();
    dotNet();
    resources();
    hybrid();
    return {PeStatus::ok, std::move(f_)};
  }

 private:
  template <class T>
  bool at(uint64_t offset, T& value) const {
    if (offset > b_.size() || b_.size() - offset < sizeof(T)) return false;
    value = 0;
    for (size_t i = 0; i < sizeof(T); i++) value = T(value | T(T(b_[offset + i]) << (8 * i)));
    return true;
  }

  // Turns an address in the loaded program into an offset in the file.
  uint64_t offset(uint64_t rva) const {
    auto s = sections_.begin();
    if (inOrder_) {
      s = std::upper_bound(s, sections_.end(), rva, [](uint64_t a, const Section& x) { return a < x.address; });
      if (s != sections_.begin()) s--;
    }
    for (; s != sections_.end(); s++) {
      if (rva >= s->address && rva - s->address < span(*s)) {
        const uint64_t into = rva - s->address;
        return into < s->rawSize ? s->rawOffset + into : kNowhere;
      }
      if (inOrder_) break;
    }
    return rva < headerSize_ ? rva : kNowhere;
  }

  // Windows maps whole pages, and nothing after the last one. Godot puts its data into a section that claims 8 bytes,
  // and its other sections begin at addresses that the rest of that data would cover.
  uint64_t span(const Section& s) const {
    const uint64_t page = std::max(alignment_, 1u);
    return s.virtualSize ? (s.virtualSize + page - 1) / page * page : s.rawSize;
  }

  template <class T>
  bool atRva(uint64_t rva, T& value) const {
    const uint64_t o = offset(rva);
    return o != kNowhere && at(o, value);
  }

  // Reads a zero-terminated string; false when it runs off the file or is too long.
  bool text(uint64_t rva, size_t limit, std::string& out) {
    out.clear();
    uint64_t o = offset(rva);
    if (o == kNowhere) return false;
    for (; o < b_.size() && out.size() <= limit; o++) {
      if (!b_[o]) {
        nameBytes_ += out.size();
        return nameBytes_ <= kMaxNameBytes;
      }
      // no real name has control characters, and in a log they could do harm
      out += b_[o] < 32 || b_[o] == 127 ? '?' : char(b_[o]);
    }
    return false;
  }

  void problem(std::string what) {
    if (f_.problems.size() < 50 && std::find(f_.problems.begin(), f_.problems.end(), what) == f_.problems.end()) f_.problems.push_back(std::move(what));
  }

  bool headers(uint64_t o) {
    uint16_t sectionCount, optionalSize, flags, magic;
    if (!at(o, f_.machine) || !at(o + 2, sectionCount) || !at(o + 16, optionalSize) || !at(o + 18, flags)) return false;
    f_.isDll = flags & 0x2000;
    const uint64_t opt = o + 20;
    if (!at(opt, magic) || (magic != 0x10B && magic != 0x20B)) return false;
    is64_ = magic == 0x20B;
    uint8_t major, minor;
    if (!at(opt + 2, major) || !at(opt + 3, minor) || !at(opt + 32, alignment_) || !at(opt + 60, headerSize_) || !at(opt + 68, f_.subsystem)) return false;
    uint32_t code, start;
    if (!at(opt + 4, code) || !at(opt + 16, start)) return false;
    f_.hasCode = code || start;
    f_.linkerMajor = major;
    f_.linkerMinor = minor;
    if (!is64_ && !at(opt + 28, imageBase_)) return false;
    const uint64_t table = opt + (is64_ ? 112 : 96);
    uint32_t count;
    if (!at(table - 4, count)) return false;
    for (uint32_t i = 0; i < std::min<uint32_t>(count, 16); i++) {
      if (table + i * 8 + 8 > opt + optionalSize) break;
      if (!at(table + i * 8, dirs_[i].rva) || !at(table + i * 8 + 4, dirs_[i].size)) return false;
    }
    for (uint32_t i = 0; i < sectionCount; i++) {
      const uint64_t s = opt + optionalSize + i * 40ull;
      Section x;
      if (!at(s + 8, x.virtualSize) || !at(s + 12, x.address) || !at(s + 16, x.rawSize) || !at(s + 20, x.rawOffset) || !at(s + 36, x.flags)) return false;
      if (alignment_ >= 0x1000) x.rawOffset &= ~0x1FFu;  // the loader rounds down as well, but not for sections smaller than a page
      inOrder_ = inOrder_ && (sections_.empty() || x.address >= sections_.back().address + span(sections_.back()));
      sections_.push_back(x);
      // Windows refuses a file that ends before its last section does, also when the tables are intact.
      const uint32_t needed = x.virtualSize ? std::min(x.rawSize, x.virtualSize) : x.rawSize;
      if (uint64_t(x.rawOffset) + needed > b_.size()) problem("the end of the file is missing");
    }
    // Every address would have to be compared with all of them. Compilers write them in order, and a real file has far fewer.
    if (!inOrder_ && sections_.size() > kMaxMixedSections) {
      problem("its sections are not in order");
      sections_.clear();
      std::fill(std::begin(dirs_), std::end(dirs_), Place{});
    }
    return true;
  }

  bool functions(uint64_t rva, ImportedDll& dll, uint64_t base) {
    const uint64_t step = is64_ ? 8 : 4, byNumber = 1ull << (is64_ ? 63 : 31);
    for (;; rva += step) {
      uint64_t v = 0;
      if (is64_) {
        if (!atRva(rva, v)) return false;
      } else {
        uint32_t w;
        if (!atRva(rva, w)) return false;
        v = w;
      }
      if (!v) return true;
      if (++functionCount_ > kMaxFunctions) return false;
      ImportedFunction fn;
      if (v & byNumber) {
        fn.ordinal = uint16_t(v);
      } else if (!text(v - base + 2, kMaxSymbolName, fn.name) || fn.name.empty()) {
        return false;
      }
      dll.functions.push_back(std::move(fn));
    }
  }

  // base is what all addresses of this DLL already include
  void addDll(uint64_t name, uint64_t table, bool delayed, uint64_t base) {
    ImportedDll dll;
    dll.delayed = delayed;
    if (!text(name - base, kMaxDllName, dll.name) || dll.name.empty()) return problem("an imported DLL has no readable name");
    for (char& c : dll.name)
      if (c >= 'A' && c <= 'Z') c = char(c + 32);
    if (!functions(table - base, dll, base)) problem("the functions imported from " + printable(dll.name) + " cannot all be read");
    f_.imports.push_back(std::move(dll));
  }

  void imports() {
    if (!dirs_[kImport].rva) return;
    for (uint64_t i = 0, d = dirs_[kImport].rva;; i++, d += 20) {
      uint32_t lookup, name, addresses;
      if (i > kMaxDlls || !atRva(d, lookup) || !atRva(d + 12, name) || !atRva(d + 16, addresses)) return problem("the import table cannot be read to its end");
      if (!name || !addresses) return;  // Windows stops here too
      addDll(name, lookup ? lookup : addresses, false, 0);
    }
  }

  // Whether the program can write its own code there, as packers do.
  bool isUnpackedLater(uint64_t rva) const {
    constexpr uint32_t kExecute = 0x20000000, kWrite = 0x80000000;
    return std::any_of(sections_.begin(), sections_.end(), [&](const Section& s) { return rva >= s.address && rva - s.address < span(s) && (s.flags & kExecute) && (s.flags & kWrite); });
  }

  // Not Windows but the program itself reads this table, when it first needs one of these DLLs. UPX packs it and leaves its old
  // address behind, where there is something else until the program runs.
  void delayedImports() {
    const size_t imports = f_.imports.size(), nameBytes = nameBytes_, functionCount = functionCount_;
    std::vector<std::string> others;
    others.swap(f_.problems);
    readDelayedImports();
    others.swap(f_.problems);
    if (!others.empty() && isUnpackedLater(dirs_[kDelay].rva)) {
      f_.imports.resize(imports);
      nameBytes_ = nameBytes, functionCount_ = functionCount;
      return;
    }
    for (std::string& p : others) problem(std::move(p));
  }

  void readDelayedImports() {
    if (!dirs_[kDelay].rva) return;
    for (uint64_t i = 0, d = dirs_[kDelay].rva;; i++, d += 32) {
      uint32_t attributes, name, table;
      if (i > kMaxDlls || !atRva(d, attributes) || !atRva(d + 4, name) || !atRva(d + 16, table)) return problem("the delay-load table cannot be read to its end");
      if (!name) return;
      // Visual C++ 6 stored full addresses, also in the list of functions. There was no 64-bit version of it.
      const bool full = !(attributes & 1);
      const uint32_t base = full ? imageBase_ : 0;
      if (name < base || table < base || (full && is64_)) {
        problem("the delay-load table has a wrong address");
        continue;
      }
      addDll(name, table, true, base);
    }
  }

  // UPX packs the exports of an exe and leaves their old address behind. Windows only reads them for files that import from it,
  // so such an exe starts all the same (tried in windows.yml).
  void exportProblem(const char* what) {
    f_.exportsKnown = false;
    if (f_.isDll) problem(what);
  }

  void exports() {
    const auto [rva, size] = dirs_[kExport];
    if (!rva) return;
    uint32_t base, functionCount, nameCount, functionTable, nameTable, ordinalTable;
    if (!atRva(rva + 16ull, base) || !atRva(rva + 20ull, functionCount) || !atRva(rva + 24ull, nameCount) || !atRva(rva + 28ull, functionTable) || !atRva(rva + 32ull, nameTable) ||
        !atRva(rva + 36ull, ordinalTable))
      return exportProblem("the export table cannot be read");
    if (functionCount > kMaxFunctions || nameCount > kMaxFunctions) return exportProblem("the export table is too large to be real");
    auto add = [&](std::string name, uint32_t index) {
      uint32_t target;
      if (index >= functionCount || !atRva(functionTable + index * 4ull, target)) return false;
      if (!target) return name.empty();  // an unused number
      Export e{std::move(name), base + index, {}};
      if (target >= rva && target - rva < size && !text(target, kMaxSymbolName, e.forwardedTo)) return false;
      f_.exports.push_back(std::move(e));
      return true;
    };
    bool good = true;
    std::vector<bool> named(functionCount);
    for (uint32_t i = 0; i < nameCount && good; i++) {
      uint32_t name;
      uint16_t index = 0;
      std::string s;
      good = atRva(nameTable + i * 4ull, name) && atRva(ordinalTable + i * 2ull, index) && text(name, kMaxSymbolName, s) && add(std::move(s), index);
      if (good) named[index] = true;
    }
    for (uint32_t i = 0; i < functionCount && good; i++)
      if (!named[i]) good = add({}, i);
    if (!good) exportProblem("the export table cannot be read to its end");
  }

  void dotNet() {
    if (!dirs_[kDotNet].rva) return;
    f_.isDotNet = true;
    uint32_t flags;
    if (!atRva(dirs_[kDotNet].rva + 16ull, flags)) return problem("the .NET header cannot be read");
    f_.isPureDotNet = flags & 1;
    uint32_t metadata;
    if (!atRva(dirs_[kDotNet].rva + 8ull, metadata) || !text(metadata + 16ull, 255, f_.dotNetVersion)) return problem("the .NET header cannot be read");
    const uint64_t o = offset(metadata);
    if (o >= b_.size()) return;
    DotNetNames names = dotNetNames(b_.subspan(size_t(o)));
    f_.dotNetBringsDlls = !f_.isDll && bringsDlls(b_, names);
    f_.dotNetCalls = std::move(names.calls);
    f_.dotNetReferences = std::move(names.references);
  }

  // CHPEMetadataPointer in the load configuration. Older files have a shorter one.
  void hybrid() {
    uint32_t size;
    uint64_t metadata;
    f_.isHybrid = is64_ && dirs_[kSettings].rva && atRva(dirs_[kSettings].rva, size) && size >= 0xD0 && atRva(dirs_[kSettings].rva + 0xC8ull, metadata) && metadata;
  }

  // Resources are a tree of type, name and language. Only the first version block and manifest matter.
  void resources() {
    const uint64_t root = dirs_[kResource].rva;
    if (!root) return;
    for (uint32_t type : {16u, 24u}) {
      uint32_t node = 0;
      bool found = child(root, node, type, node) && child(root, node, 0, node) && child(root, node, 0, node);
      uint32_t data, size;
      if (!found) continue;
      if (!atRva(root + node, data) || !atRva(root + node + 4ull, size)) {
        problem("the resources cannot be read");
        continue;
      }
      if (type == 16) {
        versionBlock(data, size);
      } else {
        const uint64_t o = offset(data);
        if (o == kNowhere || o > b_.size() || size > b_.size() - o || size > kMaxManifest)
          problem("the manifest cannot be read");
        else
          f_.manifest.assign(b_.begin() + ptrdiff_t(o), b_.begin() + ptrdiff_t(o + size));
      }
    }
  }

  // id 0 takes the first entry
  bool child(uint64_t root, uint32_t node, uint32_t id, uint32_t& out) {
    uint16_t names, ids;
    if (!atRva(root + node + 12, names) || !atRva(root + node + 14, ids)) return problem("the resources cannot be read"), false;
    for (uint32_t i = 0; i < uint32_t(names) + ids; i++) {
      uint32_t key, value;
      if (!atRva(root + node + 16 + i * 8ull, key) || !atRva(root + node + 20 + i * 8ull, value)) return problem("the resources cannot be read"), false;
      if (id && key != id) continue;
      out = value & 0x7FFFFFFF;
      return true;
    }
    return false;
  }

  void versionBlock(uint32_t rva, uint32_t size) {
    // fixed part: three 16-bit fields and "VS_VERSION_INFO", padded to 40 bytes
    uint32_t signature, high, low;
    if (size < 40 + 16 || !atRva(rva + 40ull, signature) || signature != 0xFEEF04BD || !atRva(rva + 48ull, high) || !atRva(rva + 52ull, low)) {
      f_.versionDamaged = true;
      return;
    }
    f_.version = FileVersion{uint16_t(high >> 16), uint16_t(high), uint16_t(low >> 16), uint16_t(low)};
  }

  static std::string printable(const std::string& s) {
    std::string r;
    for (char c : s) r += c >= 32 && c < 127 ? c : '?';
    return r;
  }

  std::span<const uint8_t> b_;
  PeFile f_;
  bool is64_ = false;
  uint32_t imageBase_ = 0;  // only read for 32-bit files
  uint32_t headerSize_ = 0, alignment_ = 0;
  std::vector<Section> sections_;
  bool inOrder_ = true;  // and no section reaches into the next one
  struct Place {
    uint32_t rva = 0, size = 0;
  } dirs_[16];
  size_t functionCount_ = 0, nameBytes_ = 0;
};

}  // namespace

PeResult readPe(std::span<const uint8_t> bytes) { return Reader(bytes).read(); }

std::string machineName(uint16_t machine) {
  switch (machine) {
    case 0x14C: return "x86";
    case 0x8664: return "x64";
    case 0xAA64: return "arm64";
  }
  char s[8];
  snprintf(s, sizeof s, "0x%04x", machine);
  return s;
}

}  // namespace cleanpc

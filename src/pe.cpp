// SPDX-License-Identifier: GPL-3.0-or-later
#include "pe.hpp"

#include "dotnet.hpp"

#include <algorithm>
#include <bit>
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
constexpr size_t kStepsForFunction = 64;  // it takes as long as that many letters
constexpr size_t kStepsForEntry = 16;     // the same for an entry of the resources

enum Directory { kExport = 0, kImport = 1, kResource = 2, kSignature = 4, kRelocations = 5, kSettings = 10, kDelay = 13, kDotNet = 14 };

struct Section {
  uint32_t address, virtualSize, rawOffset, rawSize, flags;
};

class Reader {
 public:
  explicit Reader(std::span<const uint8_t> bytes) : b_(bytes) {}

  PeResult read() {
    if (const PeStatus s = start(); s != PeStatus::ok) return {s, {}};
    imports();
    delayedImports();
    exports();
    dotNet();
    resources();
    hybrid();
    relocations();
    entryPoint();
    hole();
    f_.steps += nameBytes_;
    return {PeStatus::ok, std::move(f_)};
  }

  // Only signed files, because many others have a wrong checksum.
  bool isChangedSinceSigning() {
    if (start() != PeStatus::ok || !dirs_[kSignature].rva) return false;
    // the one directory entry with a place in the file and not in memory
    return uint64_t(dirs_[kSignature].rva) + dirs_[kSignature].size > b_.size() || hasWrongChecksum();
  }

 private:
  // Everything up to the list of sections.
  PeStatus start() {
    uint16_t mz = 0;
    if (!at(0, mz) || mz != 0x5A4D) return PeStatus::notPe;
    uint32_t pe = 0, signature = 0;
    // DOS programs also start with MZ and are not our business
    if (!at(0x3C, pe) || !at(pe, signature) || (signature & 0xFFFF) != 0x4550) return isForDos(uint16_t(signature)) ? PeStatus::notPe : PeStatus::damaged;
    return signature != 0x4550 || pe % 4 || !headers(uint64_t(pe) + 4) ? PeStatus::damaged : PeStatus::ok;
  }

  // False when it has none.
  bool hasWrongChecksum() const {
    uint32_t pe = 0, checksum = 0;
    if (!at(0x3C, pe)) return false;
    const uint64_t place = uint64_t(pe) + 24 + 64;
    if (!at(place, checksum) || !checksum) return false;
    uint64_t sum = 0;
    for (size_t i = 0; i < b_.size(); i += 2)
      if (i < place || i >= place + 4) sum += b_[i] | (i + 1 < b_.size() ? uint64_t(b_[i + 1]) << 8 : 0);
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return uint32_t(sum + b_.size()) != checksum;
  }

  // Or for 16-bit Windows or OS/2, where another signature stands in the same place.
  bool isForDos(uint16_t signature) const {
    if (signature == 0x454E || signature == 0x454C || signature == 0x584C) return true;  // NE, LE and LX
    // Nearly every program for Windows begins with a small one for DOS that says one of these. The rest of it is missing here.
    const std::string_view start(reinterpret_cast<const char*>(b_.data()), std::min(b_.size(), size_t(512)));
    for (std::string_view says : {"program cannot be run in DOS mode", "program must be run under Win"})
      if (start.find(says) != std::string_view::npos) return false;
    uint16_t last, pages;  // how large the file is, in pages of 512 bytes
    return at(2, last) && at(4, pages) && uint64_t(pages) * 512 <= b_.size() + (last ? 512u - last % 512 : 0);
  }

  template <class T>
  bool at(uint64_t offset, T& value) const {
    if (offset > b_.size() || b_.size() - offset < sizeof(T)) return false;
    value = 0;
    for (size_t i = 0; i < sizeof(T); i++) value = T(value | T(T(b_[offset + i]) << (8 * i)));
    return true;
  }

  // Turns an address in the loaded program into an offset in the file.
  uint64_t offset(uint64_t rva) const {
    auto s = std::upper_bound(sections_.begin(), sections_.end(), rva, [](uint64_t a, const Section& x) { return a < x.address; });
    if (s != sections_.begin() && rva - (--s)->address < span(*s)) {
      const uint64_t into = rva - s->address;
      return into < s->rawSize ? s->rawOffset + into : kNowhere;
    }
    return rva < headerSize_ ? rva : kNowhere;
  }

  // Windows maps whole pages, and nothing after the last one. Godot puts its data into a section that claims 8 bytes,
  // and its other sections begin at addresses that the rest of that data would cover.
  uint64_t span(const Section& s) const {
    return s.virtualSize ? aligned(s.virtualSize) : s.rawSize;
  }

  uint64_t aligned(uint64_t size) const { return (size + alignment_ - 1) / alignment_ * alignment_; }

  template <class T>
  bool atRva(uint64_t rva, T& value) const {
    const uint64_t o = offset(rva);
    return o != kNowhere && at(o, value);
  }

  // Reads a zero-terminated string; false when it runs off the file or is too long.
  bool text(uint64_t rva, size_t limit, std::string& out) {
    out.clear();
    uint64_t o = offset(rva);
    if (o == kNowhere || nameBytes_ > kMaxNameBytes) return false;
    for (; o < b_.size() && out.size() <= limit; o++, nameBytes_++) {
      if (!b_[o]) return true;
      // no real name has control characters, and in a log they could do harm
      out += b_[o] < 32 || b_[o] == 127 ? '?' : char(b_[o]);
    }
    return false;
  }

  void problem(std::string what) {
    if (f_.problems.size() < 50 && std::find(f_.problems.begin(), f_.problems.end(), what) == f_.problems.end()) f_.problems.push_back(std::move(what));
  }

  // Returns false for headers with which Windows does not start a program or load a DLL (tried in windows.yml, except for sections that
  // are smaller than a page). None of 16,830 programs and DLLs from 1,298 releases has any of them.
  bool headers(uint64_t o) {
    uint16_t sectionCount, optionalSize, flags, magic, system;
    if (!at(o, f_.machine) || !at(o + 2, sectionCount) || !at(o + 16, optionalSize) || !at(o + 18, flags)) return false;
    f_.isDll = flags & 0x2000;
    const uint64_t opt = o + 20;
    if (!at(opt, magic) || (magic != 0x10B && magic != 0x20B)) return false;
    is64_ = magic == 0x20B;
    if (!(flags & 2) || !sectionCount || (is64_ ? f_.machine == 0x14C : f_.machine == 0x8664 || f_.machine == 0xAA64)) return false;
    uint8_t major, minor;
    if (!at(opt + 2, major) || !at(opt + 3, minor) || !at(opt + 32, alignment_) || !at(opt + 60, headerSize_) || !at(opt + 68, f_.subsystem)) return false;
    uint32_t code, fileAlignment;
    if (!at(opt + 4, code) || !at(opt + 16, start_) || !at(opt + 36, fileAlignment) || !at(opt + 48, system) || !at(opt + 56, imageSize_)) return false;
    if (!std::has_single_bit(fileAlignment) || fileAlignment > alignment_ || (fileAlignment < 0x200 && fileAlignment != alignment_)) return false;
    if (headerSize_ > b_.size() || start_ >= imageSize_) return false;
    if (!f_.isDll && (!f_.subsystem || f_.subsystem > 16 || system > 10)) return false;  // a DLL is loaded all the same
    f_.hasCode = code || start_;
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
    const bool pages = alignment_ >= 0x1000;
    uint64_t next = pages ? aligned(headerSize_) : 0;
    for (uint32_t i = 0; i < sectionCount; i++) {
      const uint64_t s = opt + optionalSize + i * 40ull;
      Section x;
      if (!at(s + 8, x.virtualSize) || !at(s + 12, x.address) || !at(s + 16, x.rawSize) || !at(s + 20, x.rawOffset) || !at(s + 36, x.flags)) return false;
      if (pages) x.rawOffset &= ~0x1FFu;  // the loader rounds down as well, but not for sections smaller than a page
      if (pages ? x.address != next : x.address < next) return false;  // one after the other, without a gap
      next = pages ? aligned(x.address + span(x)) : x.address + span(x);
      sections_.push_back(x);
      // Windows refuses a file that ends before its last section does, also when the tables are intact.
      const uint32_t needed = x.virtualSize ? std::min(x.rawSize, x.virtualSize) : x.rawSize;
      if (uint64_t(x.rawOffset) + needed > b_.size()) problem("the end of the file is missing");
    }
    return !pages || next <= aligned(imageSize_);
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
      f_.steps += kStepsForFunction;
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
    f_.steps += kStepsForFunction;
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
    const size_t imports = f_.imports.size();
    std::vector<std::string> others;
    others.swap(f_.problems);
    readDelayedImports();
    others.swap(f_.problems);
    if (!others.empty() && isUnpackedLater(dirs_[kDelay].rva)) {
      f_.imports.resize(imports);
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
      f_.steps += kStepsForFunction;
      if (index >= functionCount || !atRva(functionTable + index * 4ull, target)) return false;
      if (!target) return name.empty();  // an unused number
      Export e{std::move(name), base + index, {}};
      if (target >= rva && target - rva < size && (!text(target, kMaxSymbolName, e.forwardedTo) || e.forwardedTo.rfind('.') + 1 > kMaxDllName + 1)) return false;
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
    uint32_t metadata, signature;
    if (!atRva(dirs_[kDotNet].rva + 8ull, metadata) || !atRva(metadata, signature) || signature != 0x424A5342 || !text(metadata + 16ull, 255, f_.dotNetVersion)) return problem("the .NET header cannot be read");
    const uint64_t o = offset(metadata);
    if (o >= b_.size()) return;
    DotNetNames names = dotNetNames(b_.subspan(size_t(o)));
    f_.dotNetBringsDlls = !f_.isDll && bringsDlls(b_, names);
    f_.steps += names.steps;
    f_.dotNetCalls = std::move(names.calls);
    f_.dotNetReferences = std::move(names.references);
  }

  // CHPEMetadataPointer in the load configuration. Older files have a shorter one.
  void hybrid() {
    uint32_t size;
    uint64_t metadata;
    f_.isHybrid = is64_ && dirs_[kSettings].rva && atRva(dirs_[kSettings].rva, size) && size >= 0xD0 && atRva(dirs_[kSettings].rva + 0xC8ull, metadata) && metadata;
  }

  // A download that was cut short can have its full size and only zeros at the end. What Windows needs first is often intact then,
  // but this table and the resources are nearly always behind it.
  void relocations() {
    const auto [rva, size] = dirs_[kRelocations];
    // sections can all show the same part of a file, and then a small one could have a table of 4 GB
    if (rva && size > b_.size()) return problem("the relocation table cannot be read to its end");
    for (uint64_t at = 0; rva && at + 8 <= size;) {
      uint32_t page, length;
      if (!atRva(rva + at, page) || !atRva(rva + at + 4, length) || length < 8 || length % 2 || length > size - at || page >= imageSize_) {
        // The table has a section of its own. Tools that change the icons of a program can move that and leave the old address in the header.
        // Windows starts such a program all the same, but not when there is no section at that address (tried in damaged.ps1).
        if (!f_.isDll && !at && offset(rva) != kNowhere && std::none_of(sections_.begin(), sections_.end(), [&](const Section& s) { return s.address == rva; })) return;
        return problem("the relocation table cannot be read to its end");
      }
      at += length;
    }
  }

  void entryPoint() {
    const uint64_t o = start_ ? offset(start_) : kNowhere;
    if (o < b_.size() && b_.size() - o >= 16 && std::all_of(b_.begin() + ptrdiff_t(o), b_.begin() + ptrdiff_t(o + 16), [](uint8_t b) { return !b; })) problem("there are only zeros where it starts");
  }

  // A part that was never written, in whole blocks of a disk. Windows starts the program all the same, until the code there runs.
  // Some tools leave such blocks in good files, and others change a file without a new checksum, so neither says anything alone.
  void hole() {
    constexpr uint64_t kBlock = 4096;
    auto s = std::find_if(sections_.begin(), sections_.end(), [&](const Section& x) { return start_ >= x.address && start_ - x.address < span(x); });
    if (s == sections_.end()) return;
    const uint64_t end = std::min<uint64_t>(b_.size(), uint64_t(s->rawOffset) + (s->virtualSize ? std::min(s->rawSize, s->virtualSize) : s->rawSize));
    for (uint64_t o = (uint64_t(s->rawOffset) + kBlock - 1) / kBlock * kBlock; o + kBlock <= end; o += kBlock)
      if (std::all_of(b_.begin() + ptrdiff_t(o), b_.begin() + ptrdiff_t(o + kBlock), [](uint8_t b) { return !b; })) {
        if (hasWrongChecksum()) problem("there is a hole in its code, and its checksum is wrong");
        return;
      }
  }

  // Resources are a tree of type, name and language. Only the first version block and manifest matter.
  void resources() {
    const uint64_t root = dirs_[kResource].rva;
    if (!root) return;
    uint32_t entries;
    if (dirs_[kResource].size && atRva(root + 12, entries) && !entries) return problem("the resources cannot be read");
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
      f_.steps += kStepsForEntry;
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
  uint32_t headerSize_ = 0, alignment_ = 0, imageSize_ = 0, start_ = 0;
  std::vector<Section> sections_;  // in the order of their addresses, and none reaches into the next one
  struct Place {
    uint32_t rva = 0, size = 0;
  } dirs_[16];
  size_t functionCount_ = 0, nameBytes_ = 0;
};

}  // namespace

PeResult readPe(std::span<const uint8_t> bytes) { return Reader(bytes).read(); }

bool isChangedSinceSigning(std::span<const uint8_t> bytes) { return Reader(bytes).isChangedSinceSigning(); }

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

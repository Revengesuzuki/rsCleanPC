// Reads what an .msi would install, in memory. Nothing is run or written to disk.
// Formats: [MS-CFB] for the file itself. The tables are described in the source of Wine (dlls/msi) and in https://learn.microsoft.com/windows/win32/msi/database-tables
// SPDX-License-Identifier: GPL-3.0-or-later
#include "cab.hpp"
#include "package.hpp"
#include "windows_list.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace cleanpc {
namespace {

using Bytes = std::span<const uint8_t>;

[[noreturn]] void damaged() { throw std::runtime_error("the installer is damaged"); }

uint32_t number(Bytes b, uint64_t at, unsigned size) {
  if (at > b.size() || size > b.size() - at) damaged();
  uint32_t v = 0;
  for (unsigned i = 0; i < size; i++) v |= uint32_t(b[size_t(at) + i]) << (8 * i);
  return v;
}

// A file with streams in it, like a small disk.
class Compound {
 public:
  explicit Compound(Bytes b) : b_(b) {
    if (!isMsi(b) || b.size() < 512) damaged();
    shift_ = number(b, 30, 2);
    if ((shift_ != 9 && shift_ != 12) || number(b, 32, 2) != 6) damaged();
    const uint32_t entries = 1u << (shift_ - 2);
    std::vector<uint32_t> tables;
    for (uint32_t i = 0; i < 109; i++) tables.push_back(number(b, 76 + 4 * i, 4));
    size_t most = b.size() >> shift_;
    for (uint32_t s = number(b, 68, 4); s < kSpecial; s = number(b, place(s) + 4 * (entries - 1), 4)) {
      if (!most--) damaged();
      for (uint32_t i = 0; i + 1 < entries; i++) tables.push_back(number(b, place(s) + 4 * i, 4));
    }
    std::erase_if(tables, [](uint32_t t) { return t >= kSpecial; });
    if (tables.size() > (b.size() >> shift_)) damaged();
    for (uint32_t t : tables)
      for (uint32_t i = 0; i < entries; i++) next_.push_back(number(b, place(t) + 4 * i, 4));
    const std::vector<uint8_t> list = chain(number(b, 48, 4), UINT64_MAX);
    const std::vector<uint8_t> small = chain(number(b, 60, 4), UINT64_MAX);
    for (size_t i = 0; i + 4 <= small.size(); i += 4) nextSmall_.push_back(number(small, i, 4));
    for (size_t at = 0; at + 128 <= list.size(); at += 128) {
      const uint32_t type = list[at + 66], start = number(list, at + 116, 4), size = number(list, at + 120, 4);
      if (type == 5 && small_.empty()) small_ = chain(start, size);
      if (type == 2) streams_.try_emplace(nameOf(Bytes(list).subspan(at, 66)), start, size);
    }
    cutoff_ = number(b, 56, 4);
  }

  bool has(const std::string& name) const { return streams_.contains(name); }

  std::vector<uint8_t> read(const std::string& name) const {
    const auto it = streams_.find(name);
    if (it == streams_.end()) damaged();
    const auto [start, size] = it->second;
    if (size >= cutoff_) {
      std::vector<uint8_t> all = chain(start, size);
      if (all.size() != size) damaged();
      return all;
    }
    std::vector<uint8_t> all;
    for (uint32_t s = start; all.size() < size; s = nextSmall_[s]) {
      if (s >= nextSmall_.size() || (s + 1ull) * 64 > small_.size() + 63) damaged();
      const size_t at = size_t(s) * 64;
      if (at >= small_.size()) damaged();
      all.insert(all.end(), small_.begin() + ptrdiff_t(at), small_.begin() + ptrdiff_t(std::min(at + 64, small_.size())));
      if (all.size() > small_.size()) damaged();
    }
    all.resize(size);
    return all;
  }

 private:
  static constexpr uint32_t kSpecial = 0xFFFFFFFA;  // marks and not places

  uint64_t place(uint32_t sector) const { return (uint64_t(sector) + 1) << shift_; }

  std::vector<uint8_t> chain(uint32_t s, uint64_t size) const {
    std::vector<uint8_t> all;
    for (; s < kSpecial && all.size() < size; s = next_[s]) {
      const uint64_t at = place(s);
      if (s >= next_.size() || at >= b_.size() || all.size() > b_.size()) damaged();
      const uint64_t length = std::min<uint64_t>({uint64_t(1) << shift_, b_.size() - at, size - all.size()});
      all.insert(all.end(), b_.begin() + ptrdiff_t(at), b_.begin() + ptrdiff_t(at + length));
    }
    return all;
  }

  // Two letters of the usual ones are packed into one character. "!" stands in front of a table.
  static std::string nameOf(Bytes entry) {
    static constexpr std::string_view kLetters = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._";
    std::string s;
    for (size_t i = 0; i < 64; i += 2) {
      const uint32_t c = number(entry, i, 2);
      if (!c) break;
      if (c >= 0x3800 && c < 0x4800) s += kLetters[c & 63], s += kLetters[(c - 0x3800) >> 6 & 63];
      else if (c >= 0x4800 && c < 0x4840) s += kLetters[c - 0x4800];
      else if (c == 0x4840) s += '!';
      else s += c < 128 ? char(c) : '?';
    }
    return s;
  }

  Bytes b_;
  unsigned shift_ = 9;
  uint32_t cutoff_ = 4096;
  std::vector<uint32_t> next_, nextSmall_;
  std::vector<uint8_t> small_;
  std::map<std::string, std::pair<uint32_t, uint32_t>> streams_;
};

class Database {
 public:
  using Row = std::map<std::string, std::string>;

  explicit Database(const Compound& file) : file_(file) {
    const std::vector<uint8_t> pool = file.read("!_StringPool"), data = file.read("!_StringData");
    wide_ = number(pool, 2, 2) & 0x8000 ? 3 : 2;
    texts_.emplace_back();
    size_t from = 0;
    for (size_t at = 4; at + 4 <= pool.size(); at += 4) {
      uint64_t size = number(pool, at, 2);
      if (!size && number(pool, at + 2, 2)) {  // too long for 16 bits
        at += 4;
        size = number(pool, at, 4);
        size = uint64_t(number(pool, at + 2, 2)) << 16 | number(pool, at, 2);
      }
      if (size > data.size() - from) damaged();
      texts_.emplace_back(data.begin() + ptrdiff_t(from), data.begin() + ptrdiff_t(from + size));
      from += size_t(size);
    }
    const std::vector<uint8_t> all = file.read("!_Columns");
    const size_t row = 2 * wide_ + 4, rows = all.size() / row;
    for (size_t i = 0; i < rows; i++)
      columns_[text(number(all, i * wide_, wide_))].push_back({text(number(all, rows * (wide_ + 2) + i * wide_, wide_)), number(all, rows * (2 * wide_ + 2) + i * 2, 2) ^ 0x8000});
  }

  // Numbers are texts here too. An empty list for a table that the installer does not have.
  std::vector<Row> table(const std::string& name) {
    std::vector<Row> rows;
    const auto it = columns_.find(name);
    if (it == columns_.end() || !file_.has("!" + name)) return rows;
    const std::vector<uint8_t> all = file_.read("!" + name);
    size_t width = 0;
    for (const Column& c : it->second) width += c.width(wide_);
    if (!width) damaged();
    constexpr size_t kCell = 100;
    use(all.size() / width * it->second.size() * kCell);
    rows.resize(all.size() / width);
    size_t at = 0;
    for (const Column& c : it->second) {
      const unsigned w = c.width(wide_);
      for (Row& r : rows) {
        const uint32_t v = number(all, at, w);
        at += w;
        if (c.isText()) use(text(v).size());
        r[c.name] = c.isText() ? text(v) : v ? std::to_string(int64_t(v) - (w == 4 ? 0x80000000ll : 0x8000)) : "";
      }
    }
    return rows;
  }

  // Every row can have the same long text, so what is kept of them is counted.
  void use(size_t bytes) {
    if (bytes > room_) throw std::runtime_error("the installer has too much in its tables");
    room_ -= bytes;
  }

 private:
  struct Column {
    std::string name;
    uint32_t type;
    bool isText() const { return (type & 0x800) && (type & 0xEFFF) != 0x900; }
    unsigned width(unsigned wide) const { return isText() ? wide : (type & 0x800) || (type & 0xFF) <= 2 ? 2 : 4; }
  };

  const std::string& text(uint32_t i) const {
    if (i >= texts_.size()) damaged();
    return texts_[i];
  }

  const Compound& file_;
  unsigned wide_ = 2;
  size_t room_ = size_t(1) << 29;
  std::vector<std::string> texts_;
  std::map<std::string, std::vector<Column>> columns_;
};

constexpr size_t kMaxPath = 32767;  // of Windows

// "SHORT~1|A longer name" and "target:source"
std::string longName(std::string s, bool folder) {
  if (folder) s = s.substr(0, s.find(':'));
  const size_t bar = s.find('|');
  if (bar != std::string::npos) s = s.substr(bar + 1);
  std::replace(s.begin(), s.end(), '\\', '/');
  if (s.size() > kMaxPath) damaged();
  return s;
}

// What the installer calls a folder that every Windows has, or nothing. The name in the table says little about these, and two of them can
// have the same one. Merge modules add a dot and a number.
std::string windowsFolder(const std::string& key) {
  static const std::map<std::string, std::string> kNames{
      {"programfilesfolder", "Program Files (x86)"}, {"programfiles64folder", "Program Files"}, {"programfiles6432folder", "Program Files"},
      {"commonfilesfolder", "Program Files (x86)/Common Files"}, {"commonfiles64folder", "Program Files/Common Files"}, {"commonfiles6432folder", "Program Files/Common Files"},
      {"windowsfolder", "Windows"}, {"fontsfolder", "Windows/Fonts"}, {"localappdatafolder", "AppData/Local"}, {"appdatafolder", "AppData/Roaming"}, {"commonappdatafolder", "ProgramData"},
      {"desktopfolder", "Desktop"}, {"personalfolder", "Documents"}, {"tempfolder", "Temp"}, {"startmenufolder", "Start Menu"}, {"programmenufolder", "Start Menu/Programs"}, {"startupfolder", "Start Menu/Programs/Startup"}};
  const std::string low = lower(key);
  for (const char* system : {"system64folder", "systemfolder", "system16folder"})
    if (low.starts_with(system)) return system[6] == '6' ? "System64Folder" : "SystemFolder";
  const auto it = kNames.find(low.substr(0, low.find('.')));
  return it == kNames.end() ? "" : it->second;
}

std::string wide(std::string_view s) {
  std::string w;
  for (char c : s) w += c, w += '\0';
  return w;
}

// The installer of the Visual C++ runtime can be in the table Binary, from which it is started while the rest is installed.
void addRuntimeInstaller(const std::string& name, Bytes b, Package& package) {
  if (b.size() < 2 || b[0] != 'M' || b[1] != 'Z') return;
  const std::string_view all(reinterpret_cast<const char*>(b.data()), b.size());
  const auto has = [&](const std::string& s) { return std::search(all.begin(), all.end(), std::boyer_moore_horspool_searcher(s.begin(), s.end())) != all.end(); };
  if (!has(wide("Microsoft Visual C++")) || !has(wide("Redistributable (x"))) return;
  const PeResult r = readPe(b);
  package.runtimeInstallers.push_back({printable(name) + " in the table Binary", r.file.version ? r.file.version->major * 10 : 0, uint16_t(has(wide("Redistributable (x64)")) ? 0x8664 : 0x14C), false});
}

}  // namespace

bool isMsi(Bytes b) {
  static constexpr uint8_t kStart[] = {0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1};
  return b.size() >= sizeof kStart && std::equal(std::begin(kStart), std::end(kStart), b.begin());
}

Package readMsi(Bytes msi) {
  const Compound file(msi);
  if (!file.has("!_StringPool") || !file.has("!_StringData") || !file.has("!_Columns")) throw std::runtime_error("this is not an installer for Windows");
  Database data(file);
  Package package;

  std::map<std::string, std::pair<std::string, std::string>> folders;  // by key: the one above, and the name
  for (Database::Row& r : data.table("Directory")) folders[r["Directory"]] = {r["Directory_Parent"], longName(r["DefaultDir"], true)};
  std::map<std::string, std::string> paths;
  const auto pathOf = [&](const std::string& key) {
    if (const auto known = paths.find(key); known != paths.end()) return known->second;
    std::string path;
    std::string at = key;
    constexpr int kMaxDepth = 100;
    for (int n = 0; n < kMaxDepth; n++) {
      const auto it = folders.find(at);
      if (it == folders.end()) break;
      const std::string known = windowsFolder(at);
      if (known.empty() && (it->second.first.empty() || it->second.first == at)) break;  // the last one is where everything goes
      const std::string name = known.empty() ? it->second.second : known;
      if (name != ".") path = name + (path.empty() ? "" : "/" + path);
      if (path.size() > kMaxPath) damaged();
      if (!known.empty()) break;
      at = it->second.first;
    }
    data.use(path.size());
    return paths[key] = path;
  };

  std::map<std::string, std::string> folderOfComponent;
  for (Database::Row& r : data.table("Component")) folderOfComponent[r["Component"]] = r["Directory_"];
  // These go into WinSxS, where every program finds them that names them in its manifest. The folder in the table says nothing then.
  // With a file in File_Application they stay next to that one.
  constexpr const char* kSideBySide = "Windows/WinSxS";
  std::set<std::string> sideBySide;
  for (Database::Row& r : data.table("MsiAssembly"))
    if (r["Attributes"] == "1" && r["File_Application"].empty()) sideBySide.insert(r["Component_"]);
  struct File {
    std::string path;
    int sequence;
  };
  std::map<std::string, File> files;  // by key, which is the name in the cabinet
  for (Database::Row& r : data.table("File")) {
    const std::string folder = sideBySide.contains(r["Component_"]) ? kSideBySide : pathOf(folderOfComponent[r["Component_"]]);
    data.use(2 * folder.size());
    files[r["File"]] = {(folder.empty() ? "" : folder + "/") + longName(r["FileName"], false), atoi(r["Sequence"].c_str())};
  }

  struct Read {
    std::string path;
    std::vector<uint8_t> bytes;
    const char* why;
  };
  std::map<std::string, bool> done;
  uint64_t kept = 0;
  std::vector<Database::Row> media = data.table("Media");
  const auto lastOf = [](const Database::Row& r) {
    const auto it = r.find("LastSequence");
    return it == r.end() ? 0 : atoi(it->second.c_str());
  };
  std::stable_sort(media.begin(), media.end(), [&](const auto& a, const auto& b) { return lastOf(a) < lastOf(b); });
  std::set<std::string> cabinets;
  std::vector<Read> all;  // the report must not depend on the order in the cabinets
  int first = 0;
  for (Database::Row& m : media) {
    const std::string cabinet = m["Cabinet"];
    const int last = lastOf(m);
    const char* why = nullptr;
    if (!cabinet.starts_with('#')) why = "the installer does not have it inside, but next to it";
    else if (!file.has(cabinet.substr(1))) why = "the installer is damaged there";
    if (!why && cabinets.insert(cabinet).second) try {
        const std::vector<uint8_t> cab = file.read(cabinet.substr(1));
        readCab(cab, package.effort, [&](const std::string& name, Bytes bytes, const char* reason) {
          const auto it = files.find(name);
          if (it == files.end() || std::exchange(done[name], true)) return;
          if (reason) return all.push_back({it->second.path, {}, reason});
          const std::string low = lower(it->second.path);
          const bool needed = (bytes.size() >= 2 && bytes[0] == 'M' && bytes[1] == 'Z') || isSettings(low);
          kept += needed ? bytes.size() : 2;
          if (kept > kMaxFile) return all.push_back({it->second.path, {}, kFull});
          all.push_back({it->second.path, {bytes.begin(), needed ? bytes.end() : bytes.begin() + ptrdiff_t(std::min<size_t>(bytes.size(), 2))}, nullptr});
        });
      } catch (const std::runtime_error&) {
        why = "the installer is damaged there";
      }
    if (why)
      for (const auto& [key, f] : files)
        if (f.sequence > first && f.sequence <= last && !std::exchange(done[key], true)) all.push_back({f.path, {}, why});
    first = last;
  }
  for (const auto& [key, f] : files)
    if (!done[key]) all.push_back({f.path, {}, "the installer does not have it"});
  std::stable_sort(all.begin(), all.end(), [](const Read& a, const Read& b) { return a.path < b.path; });
  for (Read& r : all) {
    const std::string low = lower(r.path);
    if (r.why) {
      package.unread.push_back({printable(r.path), r.why});
      continue;
    }
    if (const std::string folder = folderOf(low); folder == "systemfolder" || folder == "system64folder" || folder == "windows/system32" || folder == "windows/syswow64" || folder == lower(kSideBySide)) package.systemFolders.insert(folder);
    uint8_t start[2] = {};
    std::copy_n(r.bytes.begin(), std::min<size_t>(r.bytes.size(), 2), start);
    const bool program = r.bytes.size() >= 2 && start[0] == 'M' && start[1] == 'Z';
    package.add(r.path, program || isSettings(low) ? Bytes(r.bytes) : Bytes{}, start);
    r.bytes = {};
  }
  for (Database::Row& r : data.table("Binary"))
    if (const std::string stream = "Binary." + r["Name"]; file.has(stream) && cabinets.insert(stream).second) addRuntimeInstaller(r["Name"], file.read(stream), package);
  return package;
}

}  // namespace cleanpc

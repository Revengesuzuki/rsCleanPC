// SPDX-License-Identifier: GPL-3.0-or-later
#include "package.hpp"

#include "dotnet.hpp"
#include "inflate.hpp"
#include "runtime_names.hpp"
#include "windows_list.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <functional>

namespace fs = std::filesystem;

namespace cleanpc {
namespace {

constexpr std::string_view kManifestEnding = ".exe.manifest";

// Looks for texts such as Engine\\Extras\\Redist\\en-us\\vc_redist.x64.exe, in one or two bytes for each character.
std::vector<std::string> installersNamedIn(std::span<const uint8_t> b) {
  constexpr size_t kMaxPath = 260, kMaxNames = 1000;
  std::vector<std::string> found;
  std::set<std::string> known;
  for (size_t step : {size_t(1), size_t(2)}) {
    // the plain character at this place in lower case, or 0
    auto at = [&](size_t i) { return i + step <= b.size() && (step == 1 || !b[i + 1]) && b[i] >= 32 && b[i] < 127 ? char(b[i] >= 'A' && b[i] <= 'Z' ? b[i] + 32 : b[i]) : '\0'; };
    const uint8_t* const begin = b.data();
    size_t before = 0;  // where the last such ending stops, because a file can have nothing but these
    for (size_t i = 0; i < b.size(); i++) {
      const void* dot = std::memchr(begin + i, '.', b.size() - i);
      if (!dot) break;
      i = size_t(static_cast<const uint8_t*>(dot) - begin);
      if (i + 4 * step > b.size() || (at(i + step) != 'e' && at(i + step) != 'm')) continue;
      const std::string ending{'.', at(i + step), at(i + 2 * step), at(i + 3 * step)};
      if (!at(i) || (ending != ".exe" && ending != ".msi")) continue;
      std::string text;
      for (size_t o = i; o >= before + step && text.size() < kMaxPath; o -= step) {
        const char c = at(o - step);
        if (!c || std::string_view("\"'<>|*?%$={},;").find(c) != std::string_view::npos) break;
        text += c == '\\' ? '/' : c;
      }
      before = i + 4 * step;
      std::reverse(text.begin(), text.end());
      text += ending;
      if (text.find("://") != std::string::npos) continue;  // a download
      const size_t slash = text.rfind('/');
      const std::string file = slash == std::string::npos ? text : text.substr(slash + 1);
      const std::string name(runtimeInstallerIn(file));
      if (name.empty()) continue;
      // in "start /wait vc_redist.x64.exe" the slash is no folder
      std::string one = name == file ? text : name;
      if (known.insert(one).second) found.push_back(std::move(one));
      if (found.size() == kMaxNames) return found;
    }
  }
  return found;
}

// Roughly how much memory it takes to keep what was read from a file.
size_t weight(const PackagedFile& f) {
  size_t n = 1000 + f.pe.manifest.size();
  for (const ImportedDll& d : f.pe.imports) {
    n += 100 + d.functions.size() * 100;
    for (const ImportedFunction& fn : d.functions) n += fn.name.size();
  }
  for (const Export& e : f.pe.exports) n += 200 + 2 * e.name.size() + e.forwardedTo.size();
  for (const auto* list : {&f.pe.dotNetReferences, &f.pe.dotNetCalls, &f.runtimeInstallers})
    for (const std::string& s : *list) n += 50 + s.size();
  for (const std::string& s : f.packedDlls) n += 100 + s.size();
  return n;
}

std::string utf8(const fs::path& p) {
  const auto s = p.generic_u8string();
  return std::string(s.begin(), s.end());
}

bool isContainer(std::string_view name) {
  static constexpr std::string_view kEndings[] = {".zip", ".7z", ".rar", ".msi", ".msix", ".msixbundle", ".appx", ".appxbundle", ".cab", ".nupkg", ".tar", ".tar.gz", ".tgz", ".tar.xz", ".tar.bz2", ".tar.zst"};
  return std::any_of(std::begin(kEndings), std::end(kEndings), [&](std::string_view e) { return name.ends_with(e); });
}

// Some packages have small texts with such a name. A tar file starts with the name of its first file, which can be anything.
bool canBeContainer(std::string_view name, std::span<const uint8_t> start) {
  if (start.size() < 2 || name.ends_with(".tar")) return true;
  static constexpr std::string_view kStarts[] = {"PK", "7z", "Ra", "\xD0\xCF", "MS", "IS", "\x1F\x8B", "\xFD\x37", "BZ", "\x28\xB5"};  // MS and IS are cab files
  return std::any_of(std::begin(kStarts), std::end(kStarts), [&](std::string_view s) { return uint8_t(s[0]) == start[0] && uint8_t(s[1]) == start[1]; });
}

bool contains(std::span<const uint8_t> b, std::string_view text) {
  const std::string_view all(reinterpret_cast<const char*>(b.data()), b.size());
  return std::search(all.begin(), all.end(), std::boyer_moore_horspool_searcher(text.begin(), text.end())) != all.end();
}

// PyInstaller puts an archive with the Python files behind its own program, which looks for eight bytes near the end.
// It has one of these texts for the case that they are not there: the second one in 4.10 to 6.0, the first one in 6.10. Version 3.6 has
// the eight bytes in the program itself, so nothing can be said about that.
bool lacksPythonArchive(std::span<const uint8_t> exe) {
  return (contains(exe, "embedded PKG archive") || contains(exe, "Cannot open PyInstaller archive")) && !contains(exe, "MEI\x0C\x0B\x0A\x0B\x0E");
}

// Inno Setup and NSIS put the installed files behind the program, and write down how large the whole thing is.
// NSIS adds a checksum and refuses to run when it is wrong. Returns false when something is missing or changed.
bool isWholeInstaller(std::span<const uint8_t> b, bool inno) {
  const auto number = [&](size_t at, int bytes) {
    uint64_t v = 0;
    for (int i = bytes; i-- > 0;) v = v << 8 | (at + size_t(i) < b.size() ? b[at + size_t(i)] : 0);
    return v;
  };
  if (inno) {
    static constexpr uint8_t kMark[] = {'r', 'D', 'l', 'P', 't', 'S', 0xCD, 0xE6, 0xD7, 0x7B, 0x0B, 0x2A};
    const auto it = std::search(b.begin(), b.end(), std::begin(kMark), std::end(kMark));
    if (it == b.end()) return true;  // an older version
    const size_t at = size_t(it - b.begin()) + sizeof kMark;
    return number(at + 4, number(at, 4) == 1 ? 4 : 8) <= b.size();
  }
  static constexpr uint8_t kMark[] = {0xEF, 0xBE, 0xAD, 0xDE, 'N', 'u', 'l', 'l', 's', 'o', 'f', 't', 'I', 'n', 's', 't'};
  for (size_t at = 512; at < b.size(); at += 512)
    if (b.size() - at >= 28 && std::equal(std::begin(kMark), std::end(kMark), b.begin() + ptrdiff_t(at) + 4)) {
      const uint64_t size = number(at + 24, 4);
      if (size > b.size() - at || size < 32) return false;
      const size_t end = at + size_t(size) - 4;
      return number(at, 4) & 4 || crc32(b.subspan(512, end - 512)) == number(end, 4);  // the flag for an installer without a checksum
    }
  return false;
}

// Settings as plain text. Windows and .NET also take UTF-16, and a mark in front. Everything that is looked for in them is ASCII.
std::string settingsText(std::span<const uint8_t> b) {
  std::string s(b.begin(), b.end());
  if (s.starts_with("\xFF\xFE") || s.starts_with("\xFE\xFF")) {
    s.erase(0, 2);
    std::erase(s, '\0');
  } else if (s.starts_with("\xEF\xBB\xBF")) {
    s.erase(0, 3);
  }
  return s;
}

}  // namespace

bool isSettings(std::string_view name) { return isDotNetSettings(name) || name.ends_with(kManifestEnding); }

std::string utf8Only(std::string_view text) {
  std::string s;
  s.reserve(text.size());
  for (size_t at = 0; at < text.size();) {
    const uint8_t c = uint8_t(text[at]);
    const size_t length = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
    uint32_t v = length > 1 ? c & (0x7Fu >> length) : c;
    bool good = length && length <= text.size() - at;
    for (size_t i = 1; good && i < length; i++) {
      const uint8_t next = uint8_t(text[at + i]);
      good = (next & 0xC0) == 0x80;
      v = v << 6 | (next & 0x3F);
    }
    good = good && (length < 3 || v >= (length == 3 ? 0x800u : 0x10000u)) && v <= 0x10FFFF && (v < 0xD800 || v > 0xDFFF);
    if (good && (v < 0x80 || v > 0x9F))
      s += text.substr(at, length);
    else
      s += '?';
    at += good ? length : 1;
  }
  return s;
}

std::string printable(std::string name) {
  name = utf8Only(name);
  for (char& c : name)
    if ((c >= 0 && c < 32) || c == 127) c = '?';
  return name;
}

void Package::add(const std::string& rawPath, std::span<const uint8_t> bytes, std::span<const uint8_t> start) {
  const std::string path = printable(rawPath);
  const std::string low = lower(path);
  const size_t slash = low.rfind('/');
  PackagedFile f;
  f.path = path;
  f.name = slash == std::string::npos ? low : low.substr(slash + 1);
  f.folder = slash == std::string::npos ? "" : low.substr(0, slash);
  // macOS puts these next to the files that it copies to other disks
  if (f.name.starts_with("._")) return;
  const auto unreadable = [&](const char* why) { unread.push_back({path, why, true}); };
  const std::span<const uint8_t> first = bytes.size() >= 2 ? bytes : start;
  const bool isExe = f.name.ends_with(".exe"), isDll = f.name.ends_with(".dll"), zeros = first.size() >= 2 && !first[0] && !first[1];
  if (zeros && (isExe || isDll || (isContainer(f.name) && !f.name.ends_with(".tar")))) return unreadable("it is empty or begins with zeros");
  if (isExe && first.size() >= 2 && (first[0] != 'M' || first[1] != 'Z')) return unreadable("it is not a program for Windows");
  const bool installer = isRuntimeInstaller(f.name);
  if (installer && f.name.ends_with(".msi") && !canBeContainer(f.name, first)) return unreadable("it is not an installer");
  if ((installer || visualCppRuntime(f.name)) && isChangedSinceSigning(bytes)) {
    unread.push_back({path, "it was cut off, damaged or changed after it was signed"});
    if (installer) return;
  }
  if (installer) {
    const auto has = [&](const char* s) { return f.name.find(s) != std::string::npos; };
    const bool unreal = isUnrealInstaller(f.name);
    runtimeInstallers.push_back({path, 0, uint16_t(unreal ? 0 : has("arm64") ? 0xAA64 : has("x64") ? 0x8664 : has("x86") ? 0x14C : 0), unreal});
  } else if (isContainer(f.name) && canBeContainer(f.name, first)) {
    containers.push_back(path);
  }
  if (isSettings(f.name)) {
    if (bytes.size() > std::min(kMaxSettings, room)) return unread.push_back({path, bytes.size() > kMaxSettings ? "it is larger than 16 MB" : kFull});
    room -= bytes.size();
  }
  const std::string settings = isSettings(f.name) ? settingsText(bytes) : "";
  if (!bytes.empty() || first.size() >= 2)
    if (isSettings(f.name) && !(f.name.ends_with(".json") ? isCompleteJson : isCompleteXml)(settings)) unread.push_back({path, "its text is damaged or incomplete"});
  if (f.name.ends_with(".pkg")) pythonArchives.insert(low);
  if (isDotNetSettings(f.name)) dotNetSettings[low] = {path, settings};
  if (low.ends_with(kManifestEnding)) manifests[low.substr(0, low.size() - (kManifestEnding.size() - 4))] = settings;
  if (!effort && bytes.size() >= 2) return unread.push_back({path, kFull});
  PeResult r = readPe(bytes);
  if (const size_t steps = r.file.steps; steps > bytes.size()) effort -= std::min(effort, steps - bytes.size());
  if (r.status == PeStatus::notPe) {
    if (isExe || isDll) notPrograms.push_back(path);
    return;
  }
  if (r.status == PeStatus::damaged) {
    unread.push_back({path, "the file is damaged"});
    return;
  }
  for (const std::string& p : r.file.problems) {
    const size_t needs = 4 * (path.size() + p.size() + 100);  // the report has a copy
    if (needs > room && !unread.empty()) break;
    room -= std::min(room, needs);
    unread.push_back({path, p});
  }
  if (isExe && r.file.isDll) unread.push_back({path, "it is marked as a DLL, and Windows does not start it"});
  if (r.file.versionDamaged && visualCppRuntime(f.name)) unread.push_back({path, "the version block cannot be read"});
  f.pe = std::move(r.file);
  if (!f.pe.isDll && !f.pe.isDotNet) f.separateDotNet = separateRuntime(bundledRuntimeConfig(bytes));
  if (!f.pe.isDll && lacksBundle(bytes)) unread.push_back({path, "the end of the file is missing"});
  f.lacksArchive = !f.pe.isDll && lacksPythonArchive(bytes);
  if (f.pe.isDotNet) f.packedDlls = dllsPackedByCostura(bytes);
  if (!f.pe.isDll && !f.pe.isDotNet && f.name.ends_with(".exe")) f.startsDotNet = isDotNetHost(bytes, f.name.substr(0, f.name.size() - 4) + ".dll");
  if (!f.pe.isDll && !isRuntimeInstaller(f.name)) f.runtimeInstallers = installersNamedIn(bytes);
  // the version of Unreal's installer is not that of the runtime
  if (!runtimeInstallers.empty() && runtimeInstallers.back().path == path && f.pe.version && f.name.starts_with('v')) runtimeInstallers.back().version = f.pe.version->major * 10;
  // Inno Setup and NSIS name themselves in the manifest
  const std::string manifest = lower(f.pe.manifest);
  const bool inno = manifest.find("jr.inno.setup") != std::string::npos;
  if (inno || manifest.find("nullsoft.nsis") != std::string::npos) {
    containers.push_back(path);
    if (isExe && !isWholeInstaller(bytes, inno)) unread.push_back({path, "it is an installer, and a part of it is missing or damaged"});
  }
  const size_t needs = weight(f);
  if (needs > room) return unread.push_back({path, kFull});
  room -= needs;
  files.push_back(std::move(f));
}

Package readFolder(const fs::path& folder) {
  std::map<std::string, fs::path> paths;  // by name, so that every system and a zip file give the same report
  for (const fs::directory_entry& e : fs::recursive_directory_iterator(folder)) {
    std::error_code error;
    const bool regular = e.is_regular_file(error);
    const bool leadsNowhere = error == std::errc::no_such_file_or_directory || error == std::errc::too_many_symbolic_link_levels;
    if (regular || (error && !leadsNowhere)) paths.emplace(utf8(e.path().lexically_relative(folder)), e.path());
  }

  Package package;
  std::set<fs::path> targets;
  for (const auto& [name, p] : paths) {
    std::ifstream in(p, std::ios::binary);
    char start[2] = {};
    if (!in) {
      package.unread.push_back({printable(name), "the file cannot be opened"});
      continue;
    }
    in.read(start, 2);
    if (in.gcount() < 2 || ((start[0] != 'M' || start[1] != 'Z') && !isSettings(lower(name)))) {
      if (in.bad()) package.unread.push_back({printable(name), "the file cannot be read"});
      package.add(name, {}, std::span(reinterpret_cast<const uint8_t*>(start), 2));
      continue;
    }
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    in.seekg(0);
    if (size > std::streamoff(kMaxFile)) {
      package.unread.push_back({printable(name), kTooLarge});
      continue;
    }
    // thousands of links can lead to one large file
    std::error_code error;
    if (fs::is_symlink(p, error) && !targets.insert(fs::canonical(p, error)).second) {
      if (uint64_t(size) * 4 > package.effort) {
        package.unread.push_back({printable(name), kFull});
        continue;
      }
      package.effort -= size_t(size) * 4;
    }
    std::vector<uint8_t> bytes(size > 0 ? size_t(size) : 0);
    in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()));
    if (!in || bytes.empty()) {
      package.unread.push_back({printable(name), "the file cannot be read"});
      continue;
    }
    package.add(name, bytes);
  }
  return package;
}

std::string folderOf(const std::string& path) {
  const size_t slash = path.rfind('/');
  return slash == std::string::npos ? "" : path.substr(0, slash);
}

}  // namespace cleanpc

// SPDX-License-Identifier: GPL-3.0-or-later
#include "package.hpp"

#include "dotnet.hpp"
#include "runtime_names.hpp"
#include "windows_list.hpp"

#include <algorithm>
#include <fstream>

namespace fs = std::filesystem;

namespace cleanpc {
namespace {

constexpr std::string_view kManifestEnding = ".exe.manifest";

// Looks for texts such as Engine\\Extras\\Redist\\en-us\\vc_redist.x64.exe, in one or two bytes for each character.
std::vector<std::string> installersNamedIn(std::span<const uint8_t> b) {
  constexpr size_t kMaxPath = 260, kMaxNames = 1000;
  std::vector<std::string> found;
  for (size_t step : {size_t(1), size_t(2)}) {
    // the plain character at this place in lower case, or 0
    auto at = [&](size_t i) { return i + step <= b.size() && (step == 1 || !b[i + 1]) && b[i] >= 32 && b[i] < 127 ? char(b[i] >= 'A' && b[i] <= 'Z' ? b[i] + 32 : b[i]) : '\0'; };
    for (size_t i = 0; i + 4 * step <= b.size(); i++) {
      if (b[i] != '.' || (at(i + step) != 'e' && at(i + step) != 'm')) continue;
      const std::string ending{'.', at(i + step), at(i + 2 * step), at(i + 3 * step)};
      if (!at(i) || (ending != ".exe" && ending != ".msi")) continue;
      std::string text;
      for (size_t o = i; o >= step && text.size() < kMaxPath; o -= step) {
        const char c = at(o - step);
        if (!c || std::string_view("\"'<>|*?%$={},;").find(c) != std::string_view::npos) break;
        text += c == '\\' ? '/' : c;
      }
      std::reverse(text.begin(), text.end());
      text += ending;
      if (text.find("://") != std::string::npos) continue;  // a download
      const size_t slash = text.rfind('/');
      const std::string file = slash == std::string::npos ? text : text.substr(slash + 1);
      const std::string name(runtimeInstallerIn(file));
      if (name.empty()) continue;
      // in "start /wait vc_redist.x64.exe" the slash is no folder
      std::string one = name == file ? text : name;
      if (std::find(found.begin(), found.end(), one) == found.end()) found.push_back(std::move(one));
      if (found.size() == kMaxNames) return found;
    }
  }
  return found;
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
  if (isRuntimeInstaller(f.name)) {
    const auto has = [&](const char* s) { return f.name.find(s) != std::string::npos; };
    const bool unreal = isUnrealInstaller(f.name);
    runtimeInstallers.push_back({path, 0, uint16_t(unreal ? 0 : has("arm64") ? 0xAA64 : has("x64") ? 0x8664 : has("x86") ? 0x14C : 0), unreal});
  } else if (isContainer(f.name) && canBeContainer(f.name, start)) {
    containers.push_back(path);
  }
  if (isDotNetSettings(f.name)) dotNetSettings[low] = {path, std::string(bytes.begin(), bytes.end())};
  if (low.ends_with(kManifestEnding)) manifests[low.substr(0, low.size() - (kManifestEnding.size() - 4))] = std::string(bytes.begin(), bytes.end());
  PeResult r = readPe(bytes);
  if (r.status == PeStatus::notPe) {
    if (f.name.ends_with(".exe") || f.name.ends_with(".dll")) notPrograms.push_back(path);
    return;
  }
  if (r.status == PeStatus::damaged) {
    unread.push_back({path, "the file is damaged"});
    return;
  }
  for (const std::string& p : r.file.problems) unread.push_back({path, p});
  if (r.file.versionDamaged && visualCppRuntime(f.name)) unread.push_back({path, "the version block cannot be read"});
  f.pe = std::move(r.file);
  if (!f.pe.isDll && !f.pe.isDotNet) f.separateDotNet = separateRuntime(bundledRuntimeConfig(bytes));
  if (f.pe.isDotNet) f.packedDlls = dllsPackedByCostura(bytes);
  if (!f.pe.isDll && !f.pe.isDotNet && f.name.ends_with(".exe")) f.startsDotNet = isDotNetHost(bytes, f.name.substr(0, f.name.size() - 4) + ".dll");
  if (!f.pe.isDll && !isRuntimeInstaller(f.name)) f.runtimeInstallers = installersNamedIn(bytes);
  // the version of Unreal's installer is not that of the runtime
  if (!runtimeInstallers.empty() && runtimeInstallers.back().path == path && f.pe.version && f.name.starts_with('v')) runtimeInstallers.back().version = f.pe.version->major * 10;
  // Inno Setup and NSIS name themselves in the manifest
  const std::string manifest = lower(f.pe.manifest);
  if (manifest.find("jr.inno.setup") != std::string::npos || manifest.find("nullsoft.nsis") != std::string::npos) containers.push_back(path);
  files.push_back(std::move(f));
}

Package readFolder(const fs::path& folder) {
  std::map<std::string, fs::path> paths;  // by name, so that every system and a zip file give the same report
  for (const fs::directory_entry& e : fs::recursive_directory_iterator(folder))
    if (e.is_regular_file()) paths.emplace(utf8(e.path().lexically_relative(folder)), e.path());

  Package package;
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

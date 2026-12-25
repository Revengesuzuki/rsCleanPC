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

std::string utf8(const fs::path& p) {
  const auto s = p.generic_u8string();
  return std::string(s.begin(), s.end());
}

bool isContainer(std::string_view name) {
  static constexpr std::string_view kEndings[] = {".zip", ".7z", ".rar", ".msi", ".msix", ".msixbundle", ".appx", ".appxbundle", ".cab", ".nupkg"};
  return std::any_of(std::begin(kEndings), std::end(kEndings), [&](std::string_view e) { return name.ends_with(e); });
}

}  // namespace

std::string printable(std::string name) {
  for (char& c : name)
    if ((c >= 0 && c < 32) || c == 127) c = '?';
  return name;
}

void Package::add(const std::string& rawPath, std::span<const uint8_t> bytes) {
  const std::string path = printable(rawPath);
  const std::string low = lower(path);
  const size_t slash = low.rfind('/');
  PackagedFile f;
  f.path = path;
  f.name = slash == std::string::npos ? low : low.substr(slash + 1);
  f.folder = slash == std::string::npos ? "" : low.substr(0, slash);
  if (isRuntimeInstaller(f.name)) {
    const auto has = [&](const char* s) { return f.name.find(s) != std::string::npos; };
    runtimeInstallers.push_back({path, 0, uint16_t(has("arm64") ? 0xAA64 : has("x64") ? 0x8664 : has("x86") ? 0x14C : 0)});
  } else if (isContainer(f.name)) {
    containers.push_back(path);
  }
  if (isDotNetSettings(f.name)) dotNetSettings[low] = {path, std::string(bytes.begin(), bytes.end())};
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
  f.pe = std::move(r.file);
  if (!f.pe.isDll && !f.pe.isDotNet) f.separateDotNet = separateRuntime(bundledRuntimeConfig(bytes));
  if (!runtimeInstallers.empty() && runtimeInstallers.back().path == path && f.pe.version) runtimeInstallers.back().version = f.pe.version->major * 10;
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
    if (in.gcount() < 2 || ((start[0] != 'M' || start[1] != 'Z') && !isDotNetSettings(lower(name)))) {
      if (in.bad()) package.unread.push_back({printable(name), "the file cannot be read"});
      package.add(name, {});
      continue;
    }
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    in.seekg(0);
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

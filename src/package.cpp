// SPDX-License-Identifier: GPL-3.0-or-later
#include "package.hpp"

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

}  // namespace

void Package::add(const std::string& path, std::span<const uint8_t> bytes) {
  const std::string low = lower(path);
  const size_t slash = low.rfind('/');
  PackagedFile f;
  f.path = path;
  f.name = slash == std::string::npos ? low : low.substr(slash + 1);
  f.folder = slash == std::string::npos ? "" : low.substr(0, slash);
  if (isRuntimeInstaller(f.name)) runtimeInstallers.push_back(path);
  PeResult r = readPe(bytes);
  if (r.status == PeStatus::notPe) return;
  if (r.status == PeStatus::damaged) {
    unread.push_back({path, "the file is damaged"});
    return;
  }
  for (const std::string& p : r.file.problems) unread.push_back({path, p});
  f.pe = std::move(r.file);
  files.push_back(std::move(f));
}

Package readFolder(const fs::path& folder) {
  std::vector<fs::path> paths;
  for (const fs::directory_entry& e : fs::recursive_directory_iterator(folder))
    if (e.is_regular_file()) paths.push_back(e.path());
  std::sort(paths.begin(), paths.end());  // same report on every system

  Package package;
  for (const fs::path& p : paths) {
    const std::string name = utf8(p.lexically_relative(folder));
    std::ifstream in(p, std::ios::binary);
    char start[2] = {};
    if (!in) {
      package.unread.push_back({name, "the file cannot be opened"});
      continue;
    }
    in.read(start, 2);
    if (in.gcount() < 2 || start[0] != 'M' || start[1] != 'Z') {
      if (in.bad()) package.unread.push_back({name, "the file cannot be read"});
      continue;
    }
    in.seekg(0, std::ios::end);
    const std::streamoff size = in.tellg();
    in.seekg(0);
    std::vector<uint8_t> bytes(size > 0 ? size_t(size) : 0);
    in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()));
    if (!in || bytes.empty()) {
      package.unread.push_back({name, "the file cannot be read"});
      continue;
    }
    package.add(name, bytes);
  }
  return package;
}

}  // namespace cleanpc

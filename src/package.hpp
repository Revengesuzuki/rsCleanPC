// The files of a release that Windows could load.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pe.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace cleanpc {

struct PackagedFile {
  std::string path;    // as in the package, with forward slashes
  std::string name;    // lower case, no folder
  std::string folder;  // lower case, empty for the top folder
  PeFile pe;
};

struct UnreadFile {
  std::string path, why;
};

struct Package {
  std::vector<PackagedFile> files;
  std::vector<UnreadFile> unread;
  std::vector<std::string> runtimeInstallers;

  // Adds a file if it is a Windows program or DLL.
  void add(const std::string& path, std::span<const uint8_t> bytes);
};

// Throws std::filesystem::filesystem_error when the folder itself cannot be read.
Package readFolder(const std::filesystem::path& folder);

}  // namespace cleanpc

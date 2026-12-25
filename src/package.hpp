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
  std::vector<std::string> containers;  // installers and archives, whose content is not read

  // Call it for every file. Only Windows programs and DLLs need their bytes, the others can be empty.
  void add(const std::string& rawPath, std::span<const uint8_t> bytes);
};

// Throws std::filesystem::filesystem_error when the folder itself cannot be read.
Package readFolder(const std::filesystem::path& folder);

// Throws std::runtime_error when this is not a zip file or its list of files is damaged.
Package readZip(std::span<const uint8_t> zip);

// Names come out of files, so they must not be able to control a terminal or add lines to a log.
std::string printable(std::string name);

}  // namespace cleanpc

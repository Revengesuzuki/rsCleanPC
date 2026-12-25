// The files of a release that Windows could load.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pe.hpp"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace cleanpc {

struct PackagedFile {
  std::string path;    // as in the package, with forward slashes
  std::string name;    // lower case, no folder
  std::string folder;  // lower case, empty for the top folder
  PeFile pe;
  std::string separateDotNet;  // the .NET runtime that a program packed into a single file needs and does not have
};

struct UnreadFile {
  std::string path, why;
};

struct RuntimeInstaller {
  std::string path;
  int version = 0;       // 140 or 120 and so on, 0 when unknown
  uint16_t machine = 0;  // what it installs for, 0 when the name does not say
};

struct Package {
  std::vector<PackagedFile> files;
  std::vector<UnreadFile> unread;
  std::vector<RuntimeInstaller> runtimeInstallers;
  std::vector<std::string> containers;   // installers and archives, whose content is not read
  std::vector<std::string> notPrograms;  // named .exe or .dll, but nothing that 64-bit Windows could load
  std::map<std::string, std::pair<std::string, std::string>> dotNetSettings;  // by lower-case path: the path and the text

  // Call it for every file. Only Windows programs, DLLs and .NET settings need their bytes, the others can be empty.
  void add(const std::string& rawPath, std::span<const uint8_t> bytes);
};

// Throws std::filesystem::filesystem_error when the folder itself cannot be read.
Package readFolder(const std::filesystem::path& folder);

// Throws std::runtime_error when this is not a zip file or its list of files is damaged.
Package readZip(std::span<const uint8_t> zip);

// Names come out of files, so they must not be able to control a terminal or add lines to a log.
std::string printable(std::string name);

// "" for a file in the top folder
std::string folderOf(const std::string& path);

}  // namespace cleanpc

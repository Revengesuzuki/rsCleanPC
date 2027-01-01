// The files of a release that Windows could load.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pe.hpp"

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace cleanpc {

struct PackagedFile {
  std::string path;    // as in the package, with forward slashes
  std::string name;    // lower case, no folder
  std::string folder;  // lower case, empty for the top folder
  PeFile pe;
  std::vector<std::string> runtimeInstallers;  // the ones that a program names in its text, lower case, with the folder if it says one
  bool startsDotNet = false;   // the small exe of a .NET program, which starts the DLL of the same name
  std::set<std::string> packedDlls;  // DLLs that Costura has put into this .NET file, lower case
  bool lacksArchive = false;  // made with PyInstaller, and the Python files are not behind the program. They can be in a .pkg file next to it.
  std::string separateDotNet;  // the .NET runtime that a program packed into a single file needs and does not have
};

constexpr uint64_t kMaxFile = uint64_t(1) << 31;  // Windows cannot load a larger exe or DLL
constexpr const char* kTooLarge = "it is larger than 2 GB";
constexpr const char* kFull = "the package has too much in it to look at this file as well";

constexpr size_t kMaxSettings = 16 << 20;  // the largest one in 1,350 releases has 0.14 MB

struct UnreadFile {
  std::string path, why;
  bool noProgram = false;  // Windows cannot load anything like it, so for a program that needs this DLL it is missing
};

struct RuntimeInstaller {
  std::string path;
  int version = 0;       // 140 or 120 and so on, 0 when unknown
  uint16_t machine = 0;  // what it installs for, 0 when the name does not say
  bool directX = false;  // it brings parts of the old DirectX as well
};

struct Package {
  std::vector<PackagedFile> files;
  std::vector<UnreadFile> unread;
  std::vector<RuntimeInstaller> runtimeInstallers;
  std::vector<std::string> containers;   // installers and archives, whose content is not read
  std::set<std::string> pythonArchives;  // files that end in .pkg, lower case
  std::vector<std::string> notPrograms;  // named .exe or .dll, but nothing that 64-bit Windows could load
  std::map<std::string, std::pair<std::string, std::string>> dotNetSettings;  // by lower-case path: the path and the text

  std::map<std::string, std::string> manifests;  // files like app.exe.manifest: the text by the lower-case path of the exe

  // Where an installer puts DLLs for every program of the PC, lower case. Windows finds them there.
  std::set<std::string> systemFolders;

  size_t room = size_t(1) << 30;  // for everything that is kept about the files. The most that a real release needed is far below.

  size_t effort = size_t(1) << 31;  // for what takes longer than the size of the files explains, in letters that are read. Real releases need hardly any.

  // Call it for every file. Only Windows programs, DLLs and the files that isSettings names need their bytes, the others can be empty.
  // The first two bytes say whether a file with the name of an archive is one. Without them the name counts.
  void add(const std::string& rawPath, std::span<const uint8_t> bytes, std::span<const uint8_t> start = {});
};

// Text files next to a program that change how it starts. Takes a lower-case name.
bool isSettings(std::string_view name);

// Throws std::filesystem::filesystem_error when the folder itself cannot be read.
Package readFolder(const std::filesystem::path& folder);

// Throws std::runtime_error when this is not a zip file or its list of files is damaged.
Package readZip(std::span<const uint8_t> zip);

// What an .msi would install. Throws std::runtime_error when its tables are damaged.
Package readMsi(std::span<const uint8_t> msi);

// Whether a file begins like one.
bool isMsi(std::span<const uint8_t> file);

// Names come out of files, so they must not be able to control a terminal or add lines to a log.
std::string printable(std::string name);

// The same for a whole report, which may have line breaks. Replaces what is not UTF-8, and U+0080 to U+009F,
// which some terminals take for commands.
std::string utf8Only(std::string_view text);

// "" for a file in the top folder
std::string folderOf(const std::string& path);

}  // namespace cleanpc

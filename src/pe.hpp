// Reads the parts of an exe or DLL that decide whether Windows can start it.
// Never runs or loads the file.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cleanpc {

struct ImportedFunction {
  std::string name;      // empty when imported by number
  uint16_t ordinal = 0;  // only valid when name is empty
};

struct ImportedDll {
  std::string name;  // lower case
  bool delayed = false;
  std::vector<ImportedFunction> functions;
};

struct Export {
  std::string name;  // empty when exported by number only
  uint32_t ordinal = 0;
  std::string forwardedTo;  // "OTHER.Function", empty for real code
};

struct FileVersion {
  uint16_t major = 0, minor = 0, build = 0, revision = 0;
  auto operator<=>(const FileVersion&) const = default;
};

struct PeFile {
  uint16_t machine = 0;
  uint16_t subsystem = 0;  // 1 is a driver, 10 to 13 are boot programs
  bool isDll = false;
  bool hasCode = false;       // or else it only holds data, icons and the like
  bool isDotNet = false;
  bool isPureDotNet = false;  // no native code
  bool isHybrid = false;      // arm64 and x64 in one file, or x64 code that works together with arm64
  std::string dotNetVersion;  // the runtime it was built for, such as "v4.0.30319"
  std::vector<std::string> dotNetReferences;  // the .NET DLLs that a .NET file uses, without ending
  std::vector<std::string> dotNetCalls;       // the native DLLs that it calls, as written there
  bool dotNetBringsDlls = false;              // this program seems to have DLLs packed inside and handles the event that asks for them
  int linkerMajor = 0, linkerMinor = 0;
  std::optional<FileVersion> version;
  bool versionDamaged = false;  // only matters for a file whose version is needed, Windows does not look at it
  std::vector<ImportedDll> imports;
  std::vector<Export> exports;
  bool exportsKnown = true;  // false when the table cannot be read
  std::string manifest;

  size_t steps = 0;  // roughly how much was read, because a small file can say that the same names are used millions of times

  // What could not be read. A file with problems must not be reported as fine.
  std::vector<std::string> problems;
};

enum class PeStatus {
  ok,       // see PeFile::problems for damaged parts
  notPe,    // some other kind of file
  damaged,  // starts like an exe but the headers cannot be read
};

struct PeResult {
  PeStatus status = PeStatus::notPe;
  PeFile file;
};

PeResult readPe(std::span<const uint8_t> bytes);

// Whether a program has a signature and was cut off, damaged or changed after it was signed. Harmless changes are found as well,
// such as those that tools for Qt make in its DLLs, so this is only for files that nobody changes.
bool isChangedSinceSigning(std::span<const uint8_t> bytes);

// "x86", "x64", "arm64", or the number in hex
std::string machineName(uint16_t machine);

}  // namespace cleanpc

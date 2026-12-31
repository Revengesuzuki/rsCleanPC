// Which .NET a program asks for, and which one Windows has.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cleanpc {

// Files next to a program that say which .NET it needs: app.exe.config, app.runtimeconfig.json and app.deps.json.
// Takes a lower-case name.
bool isDotNetSettings(std::string_view name);

// Whether the text of such a file, or of a manifest, has its end. A program does not start when it is damaged.
bool isCompleteJson(std::string_view text);
bool isCompleteXml(std::string_view text);

// From the text of a runtimeconfig.json: the runtime that has to be installed, such as ".NET 8.0 Desktop Runtime".
// Empty when the program brings its own.
std::string separateRuntime(std::string_view runtimeConfig);

// The runtimeconfig.json inside a .NET program that was packed into a single file. Empty for every other file.
std::string_view bundledRuntimeConfig(std::span<const uint8_t> exe);

// Whether such a program was cut off, so that what was packed into it is missing.
bool lacksBundle(std::span<const uint8_t> exe);

// Whether this is the small exe that "dotnet publish" makes to start a DLL of the given lower-case name.
// False when the program and .NET are packed into it.
bool isDotNetHost(std::span<const uint8_t> exe, std::string_view dll);

// Costura is a widely used tool that puts the DLLs of a .NET program into it as resources. Returns their lower-case names.
std::set<std::string> dllsPackedByCostura(std::span<const uint8_t> file);

// Whether a runtimeconfig.json says that the package brings its own runtime.
bool bringsRuntime(std::string_view runtimeConfig);

// The names of the DLLs that a .deps.json lists for a Windows program, in lower case and without folders.
// Translations are left out. rid is win-x64 or win-x86.
std::set<std::string> filesInDeps(std::string_view depsJson, std::string_view rid);

// The version of .NET Framework that is turned on in a new Windows, such as "4.8".
std::string_view frameworkInWindows(int build);

// The version of .NET Framework that a program needs and this Windows does not have turned on: "3.5", "4.8.1" or nothing.
// builtFor is the runtime named in the program, such as "v4.0.30319". settings is the text of its .exe.config, if any.
std::string missingFramework(std::string_view builtFor, std::string_view settings, int build);

struct DotNetNames {
  std::vector<std::string> references;  // the .NET DLLs that this file uses, without ending
  std::vector<std::string> calls;       // the native DLLs that it calls, as written there
  std::vector<std::string> resources;   // the files packed into it
  size_t steps = 0;                     // roughly how many letters were read, many rows can have the same name
  bool resolvesDlls = false;            // it names AssemblyResolve, the event for a DLL that .NET does not find
};

// Reads them from the metadata of a .NET file (ECMA-335, part II). Empty when the tables are damaged or scrambled on purpose.
DotNetNames dotNetNames(std::span<const uint8_t> metadata);

// Whether the program seems to have DLLs inside that it hands to .NET on its own, as Costura does.
bool bringsDlls(std::span<const uint8_t> exe, const DotNetNames& names);

// Whether .NET Framework 4 or something else in a new Windows has this DLL. Takes a lower-case name without ending.
bool inFramework(std::string_view name);

}  // namespace cleanpc

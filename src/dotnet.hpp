// Which .NET a program asks for, and which one Windows has.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace cleanpc {

// Files next to a program that say which .NET it needs: app.exe.config and app.runtimeconfig.json.
// Takes a lower-case name.
bool isDotNetSettings(std::string_view name);

// From the text of a runtimeconfig.json: the runtime that has to be installed, such as ".NET 8.0 Desktop Runtime".
// Empty when the program brings its own.
std::string separateRuntime(std::string_view runtimeConfig);

// The runtimeconfig.json inside a .NET program that was packed into a single file. Empty for every other file.
std::string_view bundledRuntimeConfig(std::span<const uint8_t> exe);

// The version of .NET Framework that is turned on in a new Windows, such as "4.8".
std::string_view frameworkInWindows(int build);

// The version of .NET Framework that a program needs and this Windows does not have turned on: "3.5", "4.8.1" or nothing.
// builtFor is the runtime named in the program, such as "v4.0.30319". settings is the text of its .exe.config, if any.
std::string missingFramework(std::string_view builtFor, std::string_view settings, int build);

}  // namespace cleanpc

// Where Windows would find a DLL when a program starts.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "windows_list.hpp"

#include <set>
#include <string>

namespace cleanpc {

enum class Source {
  apiSet,         // a name that Windows resolves by itself
  package,        // next to the program
  windows,        // on every Windows build from oldestBuild on
  windowsPartly,  // only on some of them
  nowhere,
};

// besideExe holds the lower-case names of the files next to the exe.
Source locate(std::string_view dll, const std::set<std::string>& besideExe, Arch arch, int oldestBuild = kDefaultBuild);

}  // namespace cleanpc

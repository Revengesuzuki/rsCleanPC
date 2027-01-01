// What is different for users between two releases of the same program.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "check.hpp"

#include <string>
#include <vector>

namespace cleanpc {

struct Comparison {
  std::string with;                 // the earlier release, as the user named it
  std::vector<std::string> worse;   // what some users did not need or lack before, one sentence each
  std::vector<std::string> better;
  bool nothingChecked = false;      // in the earlier release
  bool incomplete = false;          // a file in one of them could not be read, so a difference can be missing or wrong
};

// Both reports have to be made with the same options.
Comparison compare(const Package& before, const Report& old, const Package& now, const Report& report, const std::string& with);

}  // namespace cleanpc

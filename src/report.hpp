// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "check.hpp"
#include "compare.hpp"

#include <string>

namespace cleanpc {

// What the user asked about: which program does not start, and because of which file.
std::string headline(const Finding& finding, bool library);

// The comparison is left out when there is none.
std::string textReport(const Report& report, const Options& options, bool warningsFail, const Comparison* comparison = nullptr);

// The same as lines that GitHub Actions shows on the page of the workflow run.
// token is a word that nobody can guess, so that no file name can give the runner orders.
std::string githubReport(const Report& report, const Options& options, bool warningsFail, const std::string& token, const Comparison* comparison = nullptr);

}  // namespace cleanpc

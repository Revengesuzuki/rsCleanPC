// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "check.hpp"

#include <string>

namespace cleanpc {

std::string textReport(const Report& report, const Options& options, bool warningsFail);

// The same as lines that GitHub Actions shows on the page of the workflow run.
// token is a word that nobody can guess, so that no file name can give the runner orders.
std::string githubReport(const Report& report, const Options& options, bool warningsFail, const std::string& token);

}  // namespace cleanpc

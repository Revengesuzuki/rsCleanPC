// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "check.hpp"

#include <string>

namespace cleanpc {

std::string textReport(const Report& report, const Options& options, bool warningsFail);

}  // namespace cleanpc

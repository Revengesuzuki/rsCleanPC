// Names of the Visual C++ and MinGW runtime DLLs.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>
#include <string_view>

namespace cleanpc {

// All take lower-case names.

// The version number in a Visual C++ runtime name: 140 for "msvcp140_1.dll".
// 0 when it is not one. Debug versions count too.
int visualCppRuntime(std::string_view dll);

// Debug runtimes may not be given to users and are only installed with Visual Studio.
bool isDebugRuntime(std::string_view dll);

// the C runtime of Visual C++ 2005 and 2008, which lives in WinSxS
bool isSideBySideRuntime(std::string_view dll);
bool isMinGwRuntime(std::string_view dll);

// vc_redist.x64.exe and older names
bool isRuntimeInstaller(std::string_view file);

}  // namespace cleanpc

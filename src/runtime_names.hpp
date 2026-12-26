// Names of the Visual C++ and MinGW runtime DLLs, and of DLLs that other installers bring.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace cleanpc {

// All take lower-case names.

// The version number in a Visual C++ runtime name: 140 for "msvcp140_1.dll".
// 0 when it is not one. Debug versions count too.
int visualCppRuntime(std::string_view dll);

// Debug runtimes may not be given to users and are only installed with Visual Studio.
bool isDebugRuntime(std::string_view dll);

// OpenMP, C++ AMP, C++/CX and the runtime for C++/CLI. The others can also be linked into the program with /MT.
bool hasNoStaticVersion(std::string_view dll);

// Visual C++ 2005 and 2008 have their runtime in folders with a manifest: Microsoft.VC90.CRT for msvcr90.dll. Empty for all others.
std::string sideBySideAssembly(std::string_view dll);

// the C runtime of Visual C++ 2005 and 2008, which lives in WinSxS
bool isSideBySideRuntime(std::string_view dll);

// The minor version of the runtime that Visual Studio has for a toolset: 38 for 14.39.
int runtimeForToolset(int minor);

// Functions that the compiler's own startup code calls in every DLL, even one that only carries icons.
bool isStartupFunction(std::string_view function);

// Who brings a DLL that is not part of every Windows, such as "a graphics driver". Empty when it is not known.
struct Installer {
  std::string_view who;
  bool mayShip = false;  // a copy in the package can work as well
  std::string_view package = {};  // the NuGet package with a copy that may be shipped
};
Installer installedBy(std::string_view dll);

bool isMinGwRuntime(std::string_view dll);

// The DLLs of the same runtime that this one needs itself, so that a copy of it alone is no help. machine is that of the PE header.
std::vector<std::string> runtimeNeeds(std::string_view dll, uint16_t machine);

// What a program built with /openmp:llvm needs. It lies in a folder of Visual Studio named debug_nonredist.
bool isLlvmOpenMp(std::string_view dll);

// The installer of Unreal Engine 4 and 5. It has Visual C++ for x64 and x86, and the parts of the old DirectX for which the second one says yes.
bool isUnrealInstaller(std::string_view file);
bool isInUnrealInstaller(std::string_view dll);

// vc_redist.x64.exe and older names
bool isRuntimeInstaller(std::string_view file);

// The name of such an installer at the end of a text, or nothing.
std::string_view runtimeInstallerIn(std::string_view text);

}  // namespace cleanpc

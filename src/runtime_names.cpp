// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime_names.hpp"

#include <algorithm>
#include <iterator>

namespace cleanpc {
namespace {

constexpr std::string_view kFamilies[] = {"vcruntime", "msvcp", "msvcr", "msvcm", "concrt", "vccorlib", "vcomp", "vcamp", "mfcm", "mfc", "atl"};

bool isDigit(char c) { return c >= '0' && c <= '9'; }

// Splits "msvcp140d_atomic_wait.dll" into 140 and "d_atomic_wait".
int split(std::string_view dll, std::string_view& rest) {
  if (!dll.ends_with(".dll")) return 0;
  dll.remove_suffix(4);
  for (std::string_view family : kFamilies) {
    if (!dll.starts_with(family)) continue;
    std::string_view s = dll.substr(family.size());
    size_t n = 0;
    int version = 0;
    while (n < s.size() && n < 4 && isDigit(s[n])) version = version * 10 + (s[n++] - '0');
    // 70, 71, 80, 90, 100, 110, 120, 140. msvcp60 and mfc42 are part of Windows.
    if (version < 70 || version > 199) return 0;
    rest = s.substr(n);
    return version;
  }
  return 0;
}

}  // namespace

int visualCppRuntime(std::string_view dll) {
  std::string_view rest;
  const int version = split(dll, rest);
  return rest.ends_with("_clr0400") ? 0 : version;  // comes with .NET, which is part of Windows
}

bool isDebugRuntime(std::string_view dll) {
  if (dll == "ucrtbased.dll" || dll == "msvcrtd.dll" || dll == "msvcp60d.dll" || dll.starts_with("libomp140d.")) return true;
  std::string_view rest;
  if (!split(dll, rest)) return false;
  // vcruntime140d, msvcp140d_atomic_wait, mfc140ud, vcruntime140_1d, vcruntime140_threadsd, vcruntime140d_app
  static constexpr std::string_view kEndings[] = {"d", "ud", "d_atomic_wait", "d_codecvt_ids", "_1d", "_2d", "_threadsd", "d_app", "_1d_app", "_2d_app"};
  return std::find(std::begin(kEndings), std::end(kEndings), rest) != std::end(kEndings);
}

bool hasNoStaticVersion(std::string_view dll) {
  // learn.microsoft.com: "OpenMP Library Reference", "Deploying apps built with C++ AMP" and "Library Support for Mixed (Native and Managed) Assemblies". vccorlib is for C++/CX, where the compiler refuses /MT.
  static constexpr std::string_view kStarts[] = {"vcomp", "vcamp", "msvcm", "mfcm", "vccorlib"};
  return visualCppRuntime(dll) && std::any_of(std::begin(kStarts), std::end(kStarts), [&](std::string_view start) { return dll.starts_with(start); });
}

std::string sideBySideAssembly(std::string_view dll) {
  std::string_view rest;
  const int version = split(dll, rest);
  if (version != 80 && version != 90) return {};
  // learn.microsoft.com/previous-versions/ms235624(v=vs.100), "Visual C++ Libraries as Shared Side-by-Side Assemblies"
  const char* part = "CRT";
  if (dll.starts_with("atl")) part = "ATL";
  if (dll.starts_with("vcomp")) part = "OpenMP";
  if (dll.starts_with("mfc")) part = rest.size() == 3 ? "MFCLOC" : "MFC";  // mfc90deu.dll has the German texts
  return "Microsoft.VC" + std::to_string(version) + "." + part;
}

bool isSideBySideRuntime(std::string_view dll) {
  static constexpr std::string_view kNames[] = {"msvcr80.dll", "msvcp80.dll", "msvcm80.dll", "msvcr90.dll", "msvcp90.dll", "msvcm90.dll"};
  return std::find(std::begin(kNames), std::end(kNames), dll) != std::end(kNames);
}

int runtimeForToolset(int minor) {
  // Visual Studio 17.3, 17.5, 17.7, 17.9, 17.11 and 17.13 have a new compiler and the runtime of the version before.
  // Taken from the history of conda-forge/vc-feedstock, which lists both numbers for each of them.
  return minor >= 33 && minor <= 43 && minor % 2 ? minor - 1 : minor;
}

bool isStartupFunction(std::string_view function) {
  // Visual Studio 2017 and later, x86 and x64. Nearly every small DLL of the two samples has the x64 names.
  static constexpr std::string_view kNames[] = {
      "DisableThreadLibraryCalls", "GetCurrentProcess", "GetCurrentProcessId", "GetCurrentThreadId", "GetSystemTimeAsFileTime", "InitializeSListHead", "IsDebuggerPresent",
      "IsProcessorFeaturePresent", "QueryPerformanceCounter", "RtlCaptureContext", "RtlLookupFunctionEntry", "RtlVirtualUnwind", "SetUnhandledExceptionFilter",
      "TerminateProcess", "UnhandledExceptionFilter", "__C_specific_handler", "__std_type_info_destroy_list", "_cexit", "_configure_narrow_argv",
      "_except_handler4_common", "_execute_onexit_table", "_initialize_narrow_environment", "_initialize_onexit_table", "_initterm", "_initterm_e",
      "_seh_filter_dll", "memcpy", "memset"};
  return std::binary_search(std::begin(kNames), std::end(kNames), function);
}

Installer installedBy(std::string_view dll) {
  if (!dll.ends_with(".dll")) return {};
  dll.remove_suffix(4);
  if (dll == "vulkan-1" || dll == "opencl") return {"a graphics driver"};
  for (std::string_view name : {"nvcuda", "nvcuvid", "nvencodeapi", "nvencodeapi64", "nvml", "nvofapi", "nvofapi64"})
    if (dll == name) return {"an NVIDIA graphics driver"};
  if (dll.starts_with("amdhip64")) return {"an AMD graphics driver"};
  if (dll == "jvm") return {"Java"};
  if (dll == "wpcap" || dll == "packet") return {"Npcap"};
  if (dll == "microsoft.windowsappruntime") return {"the Windows App Runtime", true};
  // python3.dll, python312.dll
  if (dll.starts_with("python3") && std::all_of(dll.begin() + 6, dll.end(), isDigit)) return {"Python", true};
  if (dll.starts_with("libomp140.")) return {"Visual Studio"};
  if (dll == "directml") return {"", true, "Microsoft.AI.DirectML"};
  // The optional parts of old DirectX SDKs. XInput 1.4, XAudio 2.8 and D3DCompiler_47 and later belong to Windows.
  // learn.microsoft.com/gaming/gdk/docs/features/common/packaging/packaging-framework-packages has the names.
  constexpr std::string_view kDirectX = "the DirectX End-User Runtime (June 2010)";
  if (dll == "d3dx9_43" || dll == "d3dx10_43" || dll == "d3dx11_43" || dll == "d3dcompiler_43") return {kDirectX, true, "Microsoft.DXSDK.D3DX"};
  for (std::string_view family : {"d3dx9_", "d3dx10_", "d3dx11_", "d3dcsx_", "x3daudio1_", "xapofx1_"})
    if (dll.starts_with(family)) return {kDirectX};
  if (dll == "d3dx10" || dll == "xinput1_1" || dll == "xinput1_2" || dll == "xinput1_3" || (dll.size() == 9 && dll.starts_with("xaudio2_") && dll[8] <= '7')) return {kDirectX};
  if (dll.size() == 14 && dll.starts_with("d3dcompiler_") && dll.substr(12) >= "33" && dll.substr(12) <= "42") return {kDirectX};
  return {};
}

bool isMinGwRuntime(std::string_view dll) {
  return dll.starts_with("libgcc_s_") || dll.starts_with("libgfortran-") || dll == "libquadmath-0.dll" || dll == "libssp-0.dll" || dll == "libatomic-1.dll" || dll == "libstdc++-6.dll" || dll == "libwinpthread-1.dll" || dll == "libc++.dll" || dll == "libunwind.dll" || dll == "libgomp-1.dll";
}

std::vector<std::string> runtimeNeeds(std::string_view dll, uint16_t machine) {
  std::vector<std::string> needs;
  const bool x64 = machine == 0x8664;
  // read from the DLLs of MSYS2 with GCC 16.2. Other builds of MinGW may need fewer.
  if (dll == "libstdc++-6.dll" || dll == "libquadmath-0.dll" || dll.starts_with("libgfortran-")) needs.push_back(x64 ? "libgcc_s_seh-1.dll" : "libgcc_s_dw2-1.dll");
  if (dll.starts_with("libgfortran-")) needs.push_back("libquadmath-0.dll");
  if (isMinGwRuntime(dll) && dll != "libwinpthread-1.dll" && dll != "libssp-0.dll" && !dll.starts_with("libc++") && dll != "libunwind.dll") needs.push_back("libwinpthread-1.dll");
  std::string_view rest;
  const int version = split(dll, rest);
  if (dll.starts_with("mfc") && rest.size() == 3) return needs;  // mfc140deu.dll has only texts
  if (version < 100 || dll.starts_with("vcomp") || dll.starts_with("atl")) return needs;
  // read from Microsoft's installers for 2010, 2012, 2013 and 2022 (14.44)
  const std::string end = std::to_string(version) + ".dll";
  const bool mfc = dll.starts_with("mfc");
  if (version < 140) {
    if (!dll.starts_with("msvcr")) needs.push_back("msvcr" + end);
    if (dll.starts_with("vc")) needs.push_back("msvcp" + end);
  } else if (dll != "vcruntime140.dll") {
    needs.push_back("vcruntime140.dll");
    if (!mfc && dll != "msvcp140.dll" && dll != "msvcp140_codecvt_ids.dll" && !dll.starts_with("vcruntime")) needs.push_back("msvcp140.dll");
    if (x64 && dll != "msvcp140_1.dll" && dll != "msvcp140_codecvt_ids.dll" && !dll.starts_with("vcruntime")) needs.push_back("vcruntime140_1.dll");
  }
  if (dll.starts_with("vcamp") && version == 140) needs.push_back("concrt140.dll");
  if (dll.starts_with("mfcm")) needs.push_back("mfc" + std::string(dll.substr(4)));
  return needs;
}

bool isLlvmOpenMp(std::string_view dll) { return dll.starts_with("libomp140."); }

std::string_view runtimeInstallerIn(std::string_view text) {
  if (!text.ends_with(".exe") && !text.ends_with(".msi")) return {};
  // the last two come with Unreal Engine 5 and 4
  for (std::string_view start : {"vc_redist", "vcredist", "vc_runtime", "ueprereqsetup", "ue4prereqsetup"})
    if (const size_t at = text.rfind(start); at != std::string_view::npos) return text.substr(at);
  return {};
}

bool isUnrealInstaller(std::string_view file) { return file.starts_with("ueprereqsetup") || file.starts_with("ue4prereqsetup"); }

// read from the installers of eight games, see "Is the reason right?" and "The installer of Unreal Engine 5" in PLAN.md
bool isInUnrealInstaller(std::string_view dll) {
  static constexpr std::string_view kNames[] = {"d3dcompiler_43.dll", "d3dcsx_43.dll", "d3dx10_43.dll", "d3dx11_43.dll", "d3dx9_43.dll", "x3daudio1_7.dll", "xapofx1_5.dll", "xaudio2_7.dll", "xinput1_3.dll"};
  return std::binary_search(std::begin(kNames), std::end(kNames), dll);
}

bool isRuntimeInstaller(std::string_view file) { return !file.empty() && runtimeInstallerIn(file) == file; }

}  // namespace cleanpc

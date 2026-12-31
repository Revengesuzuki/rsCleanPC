// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/windows_list.hpp"
#include "check.hpp"

using namespace cleanpc;

static Presence state(const char* dll, Arch arch = Arch::x64, int build = kDefaultBuild) { return inWindows(dll, arch, build).state; }

// A list that started at Windows 7 called these missing.
static void newerThanWindows7() {
  for (Arch arch : {Arch::x64, Arch::x86})
    for (const char* dll : {"combase.dll", "d3d12.dll", "dcomp.dll", "shcore.dll", "coremessaging.dll", "d3dcompiler_47.dll", "gdiplus.dll", "icuuc.dll", "msvcp_win.dll", "ucrtbase.dll"}) {
      if (state(dll, arch) == Presence::always) continue;
      fprintf(stderr, "%s should be part of Windows\n", dll);
      failures++;
    }
}

// Part of Windows, but absent from the list used in the trial.
static void missedInTheTrial() {
  for (Arch arch : {Arch::x64, Arch::x86}) {
    CHECK(state("icu.dll", arch) == Presence::always);
    CHECK(state("BTHPROPS.CPL", arch) == Presence::always);
    CHECK(state("winspool.drv", arch) == Presence::always);
  }
  CHECK(state("icu.dll", Arch::x64, 17763) == Presence::partly);  // came with 1903
}

static void apiSets() {
  CHECK(isApiSet("API-MS-Win-Crt-Heap-l1-1-0.dll") && isApiSet("ext-ms-win-ntuser-window-l1-1-0.dll") && !isApiSet("kernel32.dll"));
  CHECK(isKnownApiSet("api-ms-win-crt-heap-l1-1-0.dll"));
  CHECK(isKnownApiSet("api-ms-win-core-file-l1-2-9.dll"));  // the last number does not matter
  CHECK(!isKnownApiSet("api-ms-win-made-up-l1-1-0.dll"));
}

static Known known(const std::optional<InEachBuild>& all, int build) {
  if (!all) return failures++, Known::unknown;
  for (size_t i = 0; i < kWindowsBuilds.size(); i++)
    if (kWindowsBuilds[i].build == build) return (*all)[i];
  return failures++, Known::unknown;
}

// The dates are from Microsoft's documentation, except for the second one. It says 1607, but there only kernelbase.dll has it.
static void functions() {
  for (Arch arch : {Arch::x64, Arch::x86}) {
    const auto console = functionInEachBuild("KERNEL32.dll", "CreatePseudoConsole", arch), name = functionInEachBuild("kernel32.dll", "SetThreadDescription", arch), temp = functionInEachBuild("kernel32.dll", "GetTempPath2W", arch);
    for (int build : {14393, 15063, 16299, 17134}) CHECK(known(console, build) == Known::missing);
    for (int build : {17763, 18362, 19045, 22000, 22631, 26100, 26200}) CHECK(known(console, build) == Known::there);
    CHECK(known(console, 10240) == Known::unknown && known(console, 10586) == Known::unknown);  // no image is that old
    CHECK(known(name, 14393) == Known::missing && known(name, 16299) == Known::unknown && known(name, 17134) == Known::there);
    // came with Windows 11 21H2, and with updates to older ones
    for (int build : {17134, 18363, 19041, 19045}) CHECK(known(temp, build) == Known::unknown);
    CHECK(known(temp, 17763) == Known::there && known(temp, 22000) == Known::there);
    CHECK(!functionInEachBuild("kernel32.dll", "Sleep", arch) && !functionInEachBuild("kernel32.dll", "MadeUp", arch) && !functionInEachBuild("own.dll", "CreatePseudoConsole", arch));
  }
  CHECK(!functionInEachBuild("kernel32.dll", "CreatePseudoConsole", Arch::arm64));  // no image
  CHECK(known(functionInEachBuild("kernelbase.dll", "TryCreatePackageDependency", Arch::x64), 19045) == Known::missing);
  CHECK(known(functionInEachBuild("kernelbase.dll", "TryCreatePackageDependency", Arch::x64), 22621) == Known::unknown);
  CHECK(known(dllInEachBuild("icu.dll", Arch::x64), 17763) == Known::missing && known(dllInEachBuild("icu.dll", Arch::x64), 18362) == Known::there && known(dllInEachBuild("own.dll", Arch::x64), 18362) == Known::missing);
  CHECK(known(apiSetInEachBuild("api-ms-win-core-console-l1-2-0.dll"), 14393) == Known::missing && known(apiSetInEachBuild("api-ms-win-core-console-l1-2-0.dll"), 17134) == Known::there);
  CHECK(known(apiSetInEachBuild("API-MS-Win-Crt-Heap-l1-1-0.dll"), 14393) == Known::there && behindApiSet("api-ms-win-crt-heap-l1-1-0.dll") == "ucrtbase.dll");
  CHECK(behindApiSet("api-ms-win-core-heap-obsolete-l1-1-0.dll").empty());  // moved with 24H2
}

static void notPartOfWindows() {
  for (Arch arch : {Arch::x64, Arch::x86})
    for (const char* dll : {"vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll", "msvcp140_1.dll", "concrt140.dll", "vcomp140.dll", "mfc140u.dll", "msvcr100.dll", "msvcr120.dll",
                            "vcruntime140d.dll", "ucrtbased.dll", "xinput1_3.dll", "d3dx9_43.dll"}) {
      if (state(dll, arch) == Presence::never) continue;
      fprintf(stderr, "%s should not be part of Windows\n", dll);
      failures++;
    }
}

static void onlySomeBuilds() {
  const DllPresence v = inWindows("vulkan-1.dll", Arch::x64);
  CHECK(v.state == Presence::partly);
  CHECK(v.where == "Windows 11 24H2, Windows 11 25H2");
  // these two only exist for x64
  CHECK(state("d3d8thk.dll") == Presence::always && state("d3d8thk.dll", Arch::arm64) == Presence::never);
  CHECK(state("ntvdm64.dll") == Presence::always && state("ntvdm64.dll", Arch::arm64) == Presence::never);
  CHECK(state("kernel32.dll", Arch::arm64) == Presence::always && state("mscoree.dll", Arch::arm64) == Presence::always && state("vcruntime140.dll", Arch::arm64) == Presence::never);
  CHECK(state("vulkan-1.dll", Arch::x64, 26100) == Presence::always);
  CHECK(state("msvbvm60.dll", Arch::x86) == Presence::always);
  CHECK(state("msvbvm60.dll", Arch::x64) == Presence::never);
}

int main() {
  newerThanWindows7();
  missedInTheTrial();
  apiSets();
  functions();
  notPartOfWindows();
  onlySomeBuilds();
  return failures != 0;
}

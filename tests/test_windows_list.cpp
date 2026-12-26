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
  notPartOfWindows();
  onlySomeBuilds();
  return failures != 0;
}

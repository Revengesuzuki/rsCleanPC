// Random programs that import from the DLLs of Windows. The oldest Windows and the warnings are compared with a plain calculation
// that puts all states next to each other.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/check.hpp"
#include "../src/runtime_names.hpp"
#include "check.hpp"
#include "pe_builder.hpp"

#include <algorithm>
#include <iterator>
#include <map>
#include <random>
#include <string>
#include <vector>

using namespace cleanpc;

namespace {

struct FunctionRow {
  std::string_view dll, name;
  uint32_t x64, x86;
};
constexpr FunctionRow kFunctions[] = {
#include "../src/windows_functions.inc"
};
struct SetRow {
  std::string_view name;
  uint32_t images;
  std::string_view dll;
};
constexpr SetRow kSets[] = {
#include "../src/api_sets.inc"
};
struct DllRow {
  std::string_view name;
  uint32_t x64, x86;
};
constexpr DllRow kDlls[] = {
#include "../src/windows_dlls.inc"
};

std::mt19937 numbers(20270107);

size_t below(size_t n) { return numbers() % n; }

// Only what is looked up in the lists. The other DLLs have rules of their own.
bool isPlain(std::string_view dll, Arch arch) {
  const InEachBuild all = dllInEachBuild(dll, arch);
  return dll.ends_with(".dll") && !isApiSet(dll) && !isDebugRuntime(dll) && !visualCppRuntime(dll) && installedBy(dll).who.empty() && std::count(all.begin(), all.end(), Known::there);
}

void add(std::map<std::string, std::vector<std::string>>& imports, Arch arch) {
  const size_t kind = below(4);
  if (kind < 2) {
    const FunctionRow& f = kFunctions[below(std::size(kFunctions))];
    if (isPlain(f.dll, arch)) imports[std::string(f.dll)].emplace_back(f.name);
  } else if (kind == 2) {
    const SetRow& s = kSets[below(std::size(kSets))];
    if (s.name.starts_with("ext-")) return;
    std::string name = "Nothing";
    const auto [first, last] = std::equal_range(std::begin(kFunctions), std::end(kFunctions), FunctionRow{s.dll, {}, 0, 0}, [](const FunctionRow& a, const FunctionRow& b) { return a.dll < b.dll; });
    if (first != last && below(2)) name = first[ptrdiff_t(below(size_t(last - first)))].name;
    imports[std::string(s.name) + "-0.dll"].push_back(name);
  } else {
    const DllRow& d = kDlls[below(std::size(kDlls))];
    if (isPlain(d.name, arch)) imports[std::string(d.name)].emplace_back("Nothing");
  }
}

}  // namespace

int main() {
  constexpr size_t kFirst = 2;  // 1607
  size_t warnings = 0, programs = 0;
  for (int i = 0; i < 20000 && failures < 5; i++) {
    PeBuilder b;
    b.is64 = below(2);
    const Arch arch = b.is64 ? Arch::x64 : Arch::x86;
    std::map<std::string, std::vector<std::string>> imports;
    for (size_t n = 1 + below(4); n; n--) add(imports, arch);
    if (imports.empty()) continue;
    std::vector<InEachBuild> needs;
    for (const auto& [dll, functions] : imports) {
      b.dlls.push_back({dll, functions});
      const bool set = isApiSet(dll);
      needs.push_back(set ? apiSetInEachBuild(dll) : dllInEachBuild(dll, arch));
      for (const std::string& f : functions)
        if (const auto there = functionInEachBuild(set ? behindApiSet(dll) : dll, f, arch)) needs.push_back(*there);
    }
    const auto any = [&](size_t build, Known k) { return std::any_of(needs.begin(), needs.end(), [&](const InEachBuild& n) { return n[build] == k; }); };
    size_t good = kFirst;
    for (size_t w = kFirst; w < kWindowsBuilds.size(); w++)
      if (any(w, Known::missing)) good = w + 1;
    for (size_t w = good; w < kWindowsBuilds.size(); w++)
      if (any(w, Known::unknown)) good = w + 1;

    Package p;
    p.add("app.exe", b.build());
    Options o;
    const size_t oldest = below(kWindowsBuilds.size());
    o.oldestBuild = kWindowsBuilds[oldest].build;
    const Report r = check(p, o);
    bool lacks = false;
    for (size_t w = oldest; w < kWindowsBuilds.size(); w++) lacks = lacks || any(w, Known::missing);
    CHECK(r.unread.empty() && r.findings.empty() != lacks);
    // a DLL that none of the supported versions has is an error, and nothing more is said about it
    if (!r.errors()) CHECK(r.oldest.looked && r.oldest.name == (good < kWindowsBuilds.size() ? kWindowsBuilds[good].name : ""));
    warnings += lacks, programs++;
  }
  CHECK(programs > 15000 && warnings > 5000 && warnings < programs);
  return failures != 0;
}

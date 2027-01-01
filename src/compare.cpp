// SPDX-License-Identifier: GPL-3.0-or-later
#include "compare.hpp"

#include "report.hpp"
#include "runtime_names.hpp"
#include "windows_list.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace cleanpc {
namespace {

// "libcrypto-3.dll" for libcrypto-4.dll as well: a library with a new number is the same library.
std::string withoutVersion(const std::string& dll) {
  const std::string name = dll.substr(0, dll.rfind('.'));
  const size_t end = name.find_last_not_of("0123456789.");
  return end == std::string::npos || end + 1 == name.size() || name[end] != '-' ? dll : name.substr(0, end);
}

// What a finding is about, without the paths, because the top folder often has the version in its name. A finding can be about several things.
std::set<std::string> subjects(const Finding& f, const std::map<std::string_view, uint16_t>& machines) {
  std::set<std::string> all;
  const std::string rule = std::to_string(int(f.rule)) + (f.error ? " error " : " warning ");
  switch (f.rule) {
    case Rule::missingRuntime:  // one installer brings all of them, but there is one for each processor
      for (const std::string& path : f.neededBy)
        if (const auto it = machines.find(path); it != machines.end()) all.insert(rule + std::to_string(visualCppRuntime(f.dlls.front())) + " " + machineName(it->second));
      return all;
    case Rule::dotNet: return {rule + f.detail};
    case Rule::olderRuntime:
    case Rule::qtPlugin:
    case Rule::newerWindows: return {rule};  // the line about the oldest Windows says more about the last one
    default: break;
  }
  for (const std::string& dll : f.dlls) all.insert(rule + withoutVersion(dll));
  return all;
}

// The same finding with only those of its DLLs that it does not have in the other release.
Finding onlyTheOthers(Finding f, const std::set<std::string>& other, const std::map<std::string_view, uint16_t>& machines) {
  std::vector<std::string> dlls;
  for (const std::string& dll : std::exchange(f.dlls, {})) {
    Finding one = f;
    one.dlls = {dll};
    const std::set<std::string> all = subjects(one, machines);
    if (!std::all_of(all.begin(), all.end(), [&](const std::string& s) { return other.contains(s); })) dlls.push_back(dll);
  }
  f.dlls = dlls;
  return f;
}

std::string processorNames(const std::set<uint16_t>& machines) {
  std::string s;
  for (uint16_t m : machines) s += (s.empty() ? "" : m == *machines.rbegin() ? " and " : ", ") + machineName(m);
  return s;
}

struct Side {
  std::set<std::string> subjects;
  std::map<std::string, std::set<uint16_t>> programs;  // by lower-case name: the processors it is there for, 0 for a .NET program that runs on any
  std::map<std::string, std::string> dlls;  // what is in the package, by lower-case name
  std::map<std::string, std::string> laterRuntime;  // DLLs that only newer installers of the runtime bring, each with a program that needs it

  Side(const Package& p, const Report& r) {
    std::map<std::string_view, uint16_t> machines;
    for (const PackagedFile& f : p.files) {
      machines.emplace(f.path, f.pe.machine);
      if (f.pe.isDll) dlls.emplace(f.name, f.path);
      else if (std::none_of(r.skipped.begin(), r.skipped.end(), [&](const auto& s) { return matches(f.path, s.first); })) programs[f.name].insert(f.pe.isPureDotNet ? 0 : f.pe.machine);
    }
    for (const Finding& f : r.findings) {
      if (f.isOnlyListed(!r.programs)) continue;
      subjects.merge(cleanpc::subjects(f, machines));
      if (f.rule == Rule::missingRuntime)
        for (const std::string& dll : f.dlls)
          if (isNewInRuntime(dll)) laterRuntime.emplace(dll, f.chain.front());
    }
  }

  // The first runtime with this number, of Visual Studio 2015, did not have them.
  static bool isNewInRuntime(const std::string& dll) { return visualCppRuntime(dll) == 140 && (dll.starts_with("vcruntime140_") || dll.starts_with("msvcp140_")); }
};

constexpr uint16_t kX86 = 0x14C, kX64 = 0x8664, kArm64 = 0xAA64;

// Windows for x64 also runs x86 programs, and Windows 11 for arm64 runs all three.
bool runsWhere(uint16_t processor, const std::set<uint16_t>& programs) {
  return programs.contains(0) || programs.contains(processor) || programs.contains(kX86) || (processor == kArm64 && programs.contains(kX64));
}

int placeOf(const std::string& windows) {
  for (size_t i = 0; i < kWindowsBuilds.size(); i++)
    if (windows == kWindowsBuilds[i].name) return int(i);
  return -1;
}

}  // namespace

Comparison compare(const Package& before, const Report& old, const Package& now, const Report& report, const std::string& with) {
  Comparison c;
  c.with = with;
  c.nothingChecked = !old.checked;
  c.incomplete = !old.unread.empty() || !report.unread.empty();
  if (!old.checked || !report.checked) return c;
  const Side a(before, old), b(now, report);

  const auto differences = [&](const Package& p, const Report& r, const Side& other, std::vector<std::string>& to, bool isNew) {
    std::map<std::string_view, uint16_t> machines;
    for (const PackagedFile& f : p.files) machines.emplace(f.path, f.pe.machine);
    for (const Finding& f : r.findings) {
      if (f.isOnlyListed(!r.programs)) continue;
      const std::set<std::string> all = subjects(f, machines);
      if (std::all_of(all.begin(), all.end(), [&](const std::string& s) { return other.subjects.contains(s); })) continue;
      if (f.rule == Rule::missingRuntime && std::any_of(all.begin(), all.end(), [&](const std::string& s) { return other.subjects.contains(s); })) {
        for (const std::string& s : all)
          if (!other.subjects.contains(s)) to.push_back((isNew ? "new: the Visual C++ runtime is missing for " : "no longer: the Visual C++ runtime is missing for ") + s.substr(s.rfind(' ') + 1) + " as well");
        continue;
      }
      const Finding others = onlyTheOthers(f, other.subjects, machines);
      std::string line = (isNew ? "new: " : "no longer: ") + headline(others, !r.programs);
      if (isNew)
        for (const std::string& dll : others.dlls)
          if (const auto it = other.dlls.find(dll); it != other.dlls.end() && !b.dlls.contains(dll)) {
            line += ". The earlier release has it as " + it->second;
            break;
          }
      to.push_back(line);
    }
  };
  differences(now, report, a, c.worse, true);
  differences(before, old, b, c.better, false);

  // users who installed the runtime for the earlier release can have one that is too old
  if (std::any_of(old.findings.begin(), old.findings.end(), [](const Finding& f) { return f.rule == Rule::missingRuntime && visualCppRuntime(f.dlls.front()) == 140; }))
    for (const auto& [dll, program] : b.laterRuntime)
      if (!a.laterRuntime.contains(dll)) c.worse.push_back("new: " + program + " needs " + dll + " too, which older versions of the Visual C++ runtime do not have");

  const int was = old.oldest.looked ? placeOf(old.oldest.name) : -1, is = report.oldest.looked ? placeOf(report.oldest.name) : -1;
  if (was >= 0 && is >= 0 && was != is)
    (is > was ? c.worse : c.better).push_back("oldest Windows: " + report.oldest.name + ", and " + old.oldest.name + " for the earlier release");

  for (const auto& [name, processors] : a.programs) {
    const auto it = b.programs.find(name);
    if (it == b.programs.end()) continue;
    for (uint16_t processor : {kX86, kX64, kArm64})
      if ((processors.contains(processor) || processors.contains(0)) && !runsWhere(processor, it->second)) {
        c.worse.push_back(name + " does not run on " + machineName(processor) + " any more, only on " + processorNames(it->second));
        break;
      }
  }
  return c;
}

}  // namespace cleanpc

// SPDX-License-Identifier: GPL-3.0-or-later
#include "check.hpp"

#include "dotnet.hpp"
#include "runtime_names.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <tuple>
#include <utility>

namespace cleanpc {
namespace {

// Without it no Qt program can open a window. Qt looks for it by name while it starts.
constexpr const char* kQtPlugin = "qwindows.dll";

// Ends the group of a warning about DLLs that nothing needs at start, when there may be a warning about those that are needed.
const std::string kLater = " later";

// Python's setuptools copies these launchers when it installs another package. They are programs, but nobody starts them where they are.
bool isLauncherTemplate(const PackagedFile& f) {
  static constexpr std::string_view kNames[] = {"cli-32.exe", "cli-64.exe", "cli-arm64.exe", "cli.exe", "gui-32.exe", "gui-64.exe", "gui-arm64.exe", "gui.exe"};
  return ("/" + f.folder).ends_with("/setuptools") && std::binary_search(std::begin(kNames), std::end(kNames), f.name);
}

// Visual Studio up to 2015 put these next to a .NET program for its debugger. Microsoft says that they are not to be shipped or started:
// https://learn.microsoft.com/previous-versions/visualstudio/visual-studio-2015/ide/hosting-process-vshost-exe
bool isForDebugger(const PackagedFile& f) {
  return f.name.ends_with(".vshost.exe") && std::any_of(f.pe.dotNetReferences.begin(), f.pe.dotNetReferences.end(), [](const std::string& r) { return r.starts_with("Microsoft.VisualStudio.HostingProcess."); });
}

// Up to Python 3.9 its distutils has programs that "setup.py bdist_wininst" puts in front of an installer.
bool isInstallerTemplate(const PackagedFile& f) {
  const std::string folder = "/" + f.folder;
  return (folder.ends_with("/distutils/command") || folder.ends_with("/_distutils/command")) && f.name.starts_with("wininst-") && f.name.ends_with(".exe");
}

using Folders = std::vector<std::string>;
using FindingKey = std::tuple<Rule, bool, std::string>;  // the rule, whether it is an error, and what belongs together

struct Exports {
  std::map<std::string, const Export*> byName;
  std::map<uint32_t, const Export*> byNumber;
};

enum class Place { windows, someWindows, package, otherFolder, wrongProcessor, nowhere };

// How a DLL is reached: over the files that lead to this one, and then over these names. Every imported DLL has
// such a way, but it is only written out for the ones that are reported.
struct Way {
  size_t file;
  const std::string& name;      // empty when there is only the file
  const Way* before = nullptr;  // the names in front of this one
  size_t names = 1;
};

struct Found {
  Place place = Place::nowhere;
  size_t file = 0;     // for package, otherFolder and wrongProcessor
  std::string detail;  // for someWindows the versions, for nowhere the only processor the package has it for
};

class Checker {
 public:
  Checker(const Package& p, const Options& o) : p_(p), o_(o) {}

  Report run() {
    for (const std::string& s : o_.skipped) r_.skipped.emplace_back(s, 0);
    std::set<std::string> named, skipped;  // a file can have several problems, and a zip two files with one name
    const auto skips = [&](const std::string& path) {
      if (named.insert(path).second && skip(path)) skipped.insert(path);
      return skipped.contains(path);
    };
    for (const UnreadFile& u : p_.unread)
      if (!skips(u.path)) r_.unread.push_back(u);
    std::vector<size_t> programs, dlls, dotNetPrograms;
    size_t drivers = 0, dotNet = 0, others = 0, templates = 0, installerTemplates = 0, forDebugger = 0;
    for (size_t i = 0; i < p_.files.size(); i++) {
      const PeFile& pe = p_.files[i].pe;
      byName_[p_.files[i].name].push_back(i);
      byPlace_[p_.files[i].name][p_.files[i].folder].push_back(i);
      const bool leftOut = skips(p_.files[i].path);
      if (!pe.isDll && isRuntimeInstaller(p_.files[i].name)) continue;  // Microsoft's, not a program of this package
      if (pe.subsystem == 1 || (pe.subsystem >= 10 && pe.subsystem <= 13)) {
        drivers++;
        continue;
      }
      // a .NET program without native code can run as any of them
      if (!pe.isDll) exeFolders_[p_.files[i].folder].insert(pe.isPureDotNet ? 0 : pe.machine);
      if (leftOut) continue;
      const std::string& path = p_.files[i].path;
      const bool pyInstaller = ("/" + p_.files[i].folder).find("/pyinstaller/bootloader/") != std::string::npos;  // PyInstaller itself
      if (p_.files[i].lacksArchive && !pyInstaller && !p_.pythonArchives.contains(lower(path.substr(0, path.rfind('.'))) + ".pkg")) r_.unread.push_back({path, "the end of the file is missing"});
      if (isLauncherTemplate(p_.files[i])) {
        templates++;
        continue;
      }
      if (isInstallerTemplate(p_.files[i])) {
        installerTemplates++;
        continue;
      }
      if (isForDebugger(p_.files[i])) {
        forDebugger++;
        continue;
      }
      if (pe.isDotNet) dotNet++;
      if (pe.isPureDotNet) {
        if (!pe.isDll && isSupported(pe.machine)) dotNetPrograms.push_back(i);
      } else if (!isSupported(pe.machine)) {
        others++;
      } else {
        (pe.isDll ? dlls : programs).push_back(i);
      }
    }
    std::vector<std::string> containers, notPrograms;
    std::copy_if(p_.containers.begin(), p_.containers.end(), std::back_inserter(containers), std::not_fn(skips));
    std::copy_if(p_.notPrograms.begin(), p_.notPrograms.end(), std::back_inserter(notPrograms), std::not_fn(skips));
    for (const std::string& c : p_.containers)
      if (lower(c).ends_with("/library.zip")) libraryZips_.insert(lower(folderOf(c)));
    for (const auto& s : p_.dotNetSettings) settingsNames_.insert(s.first.substr(s.first.rfind('/') + 1));
    std::set<std::string_view> read;
    for (const PackagedFile& f : p_.files) read.insert(f.path);
    for (const UnreadFile& u : p_.unread) {
      if (read.contains(u.path)) continue;  // only a part of it could not be read
      const std::string low = lower(u.path), folder = folderOf(low), name = low.substr(folder.empty() ? 0 : folder.size() + 1);
      if (!u.noProgram) unreadNames_[name].insert(folder);
      if (isProgramName(name) && !isRuntimeInstaller(name)) exeFolders_[folder].insert(0);
    }
    for (const auto& f : exeFolders_) {
      exeMachines_.insert(f.second.begin(), f.second.end());
      stepsForExeFolders_ += 10 + f.first.size() / 16;
    }
    r_.programs = programs.size() + dotNetPrograms.size();
    r_.checked = r_.programs + dlls.size();
    r_.onlyDotNetDlls = !r_.checked && dotNet && !drivers && !others;

    // A plugin or library has no program of its own, so each DLL is a starting point.
    const bool library = exeFolders_.empty();
    for (size_t i : library ? dlls : programs) {
      if (hasNoCode(i)) continue;
      start(i);
      if (tooMany(i)) break;
    }
    root_.reset();
    // the first one is the example in the report, so those that a program of the package can load come first
    std::stable_partition(dlls.begin(), dlls.end(), [&](size_t i) { return canBeLoaded(i); });
    for (size_t i : dlls) {
      if (!started_.contains(i)) later(i);
      if (tooMany(i)) break;
    }
    programs.insert(programs.end(), dlls.begin(), dlls.end());
    for (size_t i : programs) {
      delayed(i);
      if (tooMany(i)) break;
    }
    programs.resize(programs.size() - dlls.size());
    olderRuntimes();
    dotNetPrograms.insert(dotNetPrograms.end(), programs.begin(), programs.end());
    for (const PackagedFile& f : p_.files)  // also a skipped one, whose DLLs still belong to it
      if (f.startsDotNet) dotNetFolders_.insert(f.folder);
    for (const UnreadFile& u : p_.unread) {  // also one that is damaged, when its settings are there
      const std::string low = lower(u.path);
      if (!low.ends_with(".exe")) continue;
      const std::string stem = low.substr(0, low.size() - 4);
      if (p_.dotNetSettings.contains(stem + ".runtimeconfig.json") || p_.dotNetSettings.contains(stem + ".deps.json")) dotNetFolders_.insert(folderOf(low));
    }
    for (size_t i : dotNetPrograms) {
      dotNetRuntime(i);
      dotNetFiles(i);
      dotNetReferences(i);
      if (tooMany(i)) break;
    }
    if (const size_t n = usedByLibraries_.size()) {
      const std::string &dll = usedByLibraries_.begin()->first, &user = file(usedByLibraries_.begin()->second).path;
      r_.notChecked.push_back("whether " + (n > 1 ? std::to_string(n) + " DLLs are needed, for example " + dll : dll + " is needed") + ". " + user + " refers to it. " + (n > 1 ? "They are" : "It is") +
                              " neither in the package nor part of .NET Framework");
    }

    if (const size_t n = onlyData_.size())
      r_.notChecked.push_back((n > 1 ? std::to_string(n) + " DLLs in which nothing can be called, so they probably only hold data such as icons or texts, for example " : "a DLL in which nothing can be called, so it probably only holds data such as icons or texts: ") + onlyData_.begin()->first +
                              ". Reading that data works without " + onlyData_.begin()->second + ", which is missing. Loading the DLL like a normal one does not.");
    for (const auto& [path, dll] : unused_) r_.notChecked.push_back("whether " + path + " is needed. No file in the package uses it, and it lacks " + dll);
    note(dotNet, ".NET file: rscleanpc does not look at the native DLLs it calls", ".NET files: rscleanpc does not look at the native DLLs they call");
    note(drivers, "driver or boot program: it does not start like a normal program", "drivers or boot programs: they do not start like normal programs");
    if (const auto& all = containers; !all.empty())
      note(all.size(), "installer or archive: what is inside it is not read: " + all[0], "installers or archives: what is inside them is not read, for example " + all[0]);
    note(templates, "launcher template of Python's setuptools, which nobody starts from here", "launcher templates of Python's setuptools, which nobody starts from here");
    note(installerTemplates, "installer template of Python's distutils, which nobody starts from here", "installer templates of Python's distutils, which nobody starts from here");
    note(forDebugger, "file of the debugger of Visual Studio, which nobody starts from here", "files of the debugger of Visual Studio, which nobody starts from here");
    note(others, "file for another processor: only x86, x64 and arm64 are supported", "files for another processor: only x86, x64 and arm64 are supported");
    note(fromOtherFolders_.size(), "DLL: it uses DLLs from other folders of the package, which only works if the program loads those first",
         "DLLs: they use DLLs from other folders of the package, which only works if the program loads those first");
    if (const auto& all = notPrograms; !all.empty())
      note(all.size(), "file is named like a program or DLL but is not a 32-bit or 64-bit Windows file: " + all[0],
           "files are named like programs or DLLs but are not 32-bit or 64-bit Windows files, for example " + all[0]);
    for (const auto& [low, settings] : p_.dotNetSettings) {
      const std::string runtime = low.ends_with(".runtimeconfig.json") && !bringsDotNet() && !usedSettings_.contains(low) ? separateRuntime(settings.second) : "";
      if (runtime.empty() || allowed("dotnet")) continue;
      r_.notChecked.push_back(settings.first + " asks for the " + runtime + ", which is not in the package and not part of Windows");
      break;
    }
    for (const auto& [files, brings] : installerStarters_)
      r_.notChecked.push_back("whether users get " + std::string(brings.first ? "the Visual C++ runtime" : "") + (brings.first && brings.second ? " and " : "") + (brings.second ? "the old DirectX" : "") + ". The package only has " + (brings.first && brings.second ? "their" : "its") +
                              " installer, " + files.second + ", and " + files.first + " names that file and probably runs it");
    for (const std::string& host : hosts_) r_.notChecked.push_back("whether the plugins fit " + host + ", which loads them and is not in the package");
    if (!unknownApiSets_.empty()) {
      std::string s = "API set names this version does not know:";
      for (const std::string& n : unknownApiSets_) s += " " + n;
      r_.notChecked.push_back(s);
    }
    oldestWindows();
    collect();
    return std::move(r_);
  }

 private:
  const PackagedFile& file(size_t i) const { return p_.files[i]; }

  static bool isUnder(const std::string& folder, const std::string& top) {
    return top.empty() || (folder.starts_with(top) && (folder.size() == top.size() || folder[top.size()] == '/'));
  }

  bool skip(const std::string& path) {
    bool any = false;
    for (auto& [pattern, n] : r_.skipped)
      if (matches(path, pattern)) any = true, n++;
    return any;
  }

  // Remembers the names that were asked for, because the report lists the others as having no effect.
  bool allowed(const std::string& name) {
    if (!o_.allowed.contains(name)) return false;
    r_.allowed.insert(name);
    return true;
  }

  // For a text that is searched again for each file that it belongs to.
  static size_t stepsFor(const std::string& text) { return text.size() / 4; }

  // For looking at the folder of a file, whose name can have thousands of letters.
  size_t stepsForFolder(size_t i) const { return 1 + file(i).folder.size() / 64; }

  void note(size_t n, const std::string& one, const std::string& many) {
    if (n) r_.notChecked.push_back(std::to_string(n) + " " + (n > 1 ? many : one));
  }

  // a package that brings its own .NET runtime has this DLL
  bool bringsDotNet() const { return inPackage("hostfxr.dll"); }

  // in any folder, and also when the file is damaged
  bool inPackage(const std::string& name) const { return byName_.contains(name) || unreadNames_.contains(name); }

  // Windows has .NET Framework 4 and no other .NET. The user gets a message about what to install, so this is a warning.
  void dotNetRuntime(size_t i) {
    const PackagedFile& f = file(i);
    const std::string low = lower(f.path);
    std::string need, has;
    if (f.pe.isDotNet) {
      // some libraries are built like programs, such as MonoMod.RuntimeDetour.HookGen.dll, and what loads them has its .NET already
      if (low.ends_with(".dll")) return;
      auto it = p_.dotNetSettings.find(low + ".config");
      if (it != p_.dotNetSettings.end()) steps_ += stepsFor(it->second.second);
      need = missingFramework(f.pe.dotNetVersion, it == p_.dotNetSettings.end() ? "" : it->second.second, o_.oldestBuild);
      has = frameworkInWindows(o_.oldestBuild);
      if (!need.empty()) need = ".NET Framework " + need;
    } else if (!bringsDotNet()) {
      need = f.separateDotNet;
      auto it = low.ends_with(".exe") ? p_.dotNetSettings.find(low.substr(0, low.size() - 4) + ".runtimeconfig.json") : p_.dotNetSettings.end();
      if (it != p_.dotNetSettings.end()) {
        steps_ += stepsFor(it->second.second);
        if (need.empty()) need = separateRuntime(it->second.second);
        usedSettings_.insert(it->first);
      }
    }
    if (need.empty()) return;
    if (allowed("dotnet")) return;
    Finding& found = report(Rule::dotNet, false, need, "dotnet", need, {i, {}}, i);
    found.has = has;
    if (found.wants.empty()) found.wants = machineName(f.pe.machine);
    found.programs.insert(f.path);
  }

  // A program with another ending can only be started by one that knows it, and it may as well be data.
  bool canBeStarted(size_t i) const { return file(i).pe.isDll || hasProgramName(i); }

  bool hasProgramName(size_t i) const { return isProgramName(file(i).name); }

  static bool isProgramName(const std::string& n) { return n.ends_with(".exe") || n.ends_with(".scr") || n.ends_with(".com"); }

  // What "dotnet publish" puts next to the exe. Each kind was taken away from a real program, see windows.yml and PLAN.md.
  void dotNetFiles(size_t i) {
    const PackagedFile& f = file(i);
    if (!f.startsDotNet) return;
    const std::string path = lower(f.path), stem = path.substr(0, path.size() - 4), name = f.name.substr(0, f.name.size() - 4);
    // a program can be changed so that it looks in another folder, but not in that of another .NET program
    auto has = [&](const std::string& dll) {
      const auto theirs = [&](const std::string& folder) { return folder != f.folder && dotNetFolders_.contains(folder); };
      if (const auto unread = unreadNames_.find(dll); unread != unreadNames_.end()) {
        steps_ += unread->second.size() * stepsForFolder(i);
        if (!std::all_of(unread->second.begin(), unread->second.end(), theirs)) return true;
      }
      const auto all = byName_.find(dll);
      return all != byName_.end() && std::any_of(all->second.begin(), all->second.end(), [&](size_t o) {
               steps_ += stepsForFolder(o);
               return !theirs(file(o).folder);
             });
    };
    auto missing = [&](const std::string& dll) { return !has(dll) && !allowed(dll); };
    auto add = [&](bool error, const std::string& dll, const std::string& why) {
      Finding& found = report(Rule::dotNetFile, error, path + " " + why, dll, why, {i, {}}, i);
      found.programs.insert(f.path);
    };
    if (missing(name + ".dll")) add(true, name + ".dll", "program");

    static constexpr const char* kRuntime[] = {"clrjit.dll", "coreclr.dll", "hostfxr.dll", "hostpolicy.dll", "system.private.corelib.dll"};
    const auto config = p_.dotNetSettings.find(stem + ".runtimeconfig.json"), deps = p_.dotNetSettings.find(stem + ".deps.json");
    std::set<std::string> files;
    if (config != p_.dotNetSettings.end()) steps_ += stepsFor(config->second.second);
    if (deps != p_.dotNetSettings.end()) steps_ += stepsFor(deps->second.second);
    if (deps != p_.dotNetSettings.end()) files = filesInDeps(deps->second.second, "win-" + machineName(f.pe.machine));
    steps_ += 10 * files.size();
    const bool own = std::any_of(std::begin(kRuntime), std::end(kRuntime), [&](std::string_view dll) { return dll != "hostfxr.dll" && (has(std::string(dll)) || files.contains(std::string(dll))); }) ||
                     (config != p_.dotNetSettings.end() && bringsRuntime(config->second.second));
    // a program with its own runtime starts without this file
    const bool elsewhere = unreadNames_.contains(name + ".runtimeconfig.json") || settingsNames_.contains(name + ".runtimeconfig.json");
    if (!own && !elsewhere) add(true, name + ".runtimeconfig.json", "settings");
    std::set<std::string> known{name + ".dll"};
    if (own)
      for (const char* dll : kRuntime) {
        known.insert(dll);
        if (missing(dll)) add(true, dll, "runtime");
      }
    if (const auto program = byName_.find(name + ".dll"); program != byName_.end())
      for (size_t p : program->second) {
        if (steps_ > o_.maxSteps) break;
        steps_ += 1 + 4 * file(p).packedDlls.size();
        known.insert(file(p).packedDlls.begin(), file(p).packedDlls.end());
      }
    std::vector<std::string> unused;
    for (const std::string& dll : files) {
      if (steps_ > o_.maxSteps) break;
      if (known.contains(dll) || !missing(dll)) continue;
      if (usedByDotNet().contains(dll))
        add(false, dll, deps->second.first);
      else
        unused.push_back(dll);
    }
    if (const size_t n = unused.size())
      r_.notChecked.push_back("whether " + (n > 1 ? std::to_string(n) + " DLLs are needed, for example " + unused[0] + ". " : unused[0] + " is needed. ") + deps->second.first + " lists " + (n > 1 ? "them, but they are" : "it, but it is") +
                              " not in the package, and no .NET file there refers to " + (n > 1 ? "them" : "it"));
  }

  // Every DLL that a .NET file of the package refers to or calls. .deps.json also lists those that nothing uses.
  const std::set<std::string>& usedByDotNet() {
    if (!usedByDotNet_) {
      usedByDotNet_.emplace();
      for (const PackagedFile& f : p_.files) {
        for (const std::string& s : f.pe.dotNetReferences) usedByDotNet_->insert(lower(s) + ".dll");
        for (const std::string& s : f.pe.dotNetCalls) usedByDotNet_->insert(lower(s).ends_with(".dll") ? lower(s) : lower(s) + ".dll");
      }
    }
    return *usedByDotNet_;
  }

  // A program for .NET Framework has no .deps.json, but the compiler lists the DLLs that the code uses.
  // Libraries do the same, and there it is often something that this program never touches, so that is only a note.
  void dotNetReferences(size_t root) {
    const PackagedFile& program = file(root);
    const auto isMscorlib = [](const std::string& r) { return lower(r) == "mscorlib"; };  // newer versions of .NET do not have it
    if (!program.pe.isDotNet || program.pe.dotNetBringsDlls || !hasProgramName(root) || std::none_of(program.pe.dotNetReferences.begin(), program.pe.dotNetReferences.end(), isMscorlib)) return;
    std::set<std::string> seen;
    std::vector<size_t> queue{root};
    for (size_t at = 0; at < queue.size() && steps_ <= o_.maxSteps; at++) {
      const PackagedFile& f = file(queue[at]);
      steps_ += 10 + 5 * f.pe.dotNetReferences.size();
      for (const std::string& r : f.pe.dotNetReferences) {
        const std::string name = lower(r), dll = name + ".dll";
        if (name.empty() || inFramework(name) || !seen.insert(name).second) continue;
        if (const auto shipped = byName_.find(dll); shipped != byName_.end()) {
          // a package can have the same program for several versions of .NET, each in a folder of its own
          const size_t before = queue.size();
          for (size_t i : shipped->second) {
            steps_ += stepsForFolder(i);
            if (isUnder(file(i).folder, program.folder)) queue.push_back(i);
          }
          if (queue.size() == before) queue.insert(queue.end(), shipped->second.begin(), shipped->second.end());
        }
        if (inPackage(dll) || inPackage(name + ".exe")) continue;
        if (allowed(dll)) continue;
        if (at)
          usedByLibraries_.emplace(dll, queue[at]);
        else
          report(Rule::dotNetReference, false, lower(f.path), dll, "", {root, {}}, root).programs.insert(f.path);
      }
    }
  }

  // Stops at a package that is made to take hours, and says so.
  bool tooMany(size_t i) {
    if (steps_ <= o_.maxSteps) return false;
    if (!std::exchange(stopped_, true)) r_.unread.push_back({file(i).path, "the files of this package load each other too often to follow all of them"});
    return true;
  }

  // Everything that Windows loads before the program runs its first line.
  void start(size_t root) {
    root_ = root;
    oldestIsKnown_ = oldestIsKnown_ || countsForOldest(root);
    parents_ = {{root, {root, 1}}};
    const Folders folders = searchFolders({file(root).folder}, root);
    std::vector<size_t> queue{root};
    // the file that loads the next one is not always the one that is looked at, because functions can be passed on
    const auto follow = [&](size_t from, size_t next) {
      if (parents_.try_emplace(next, from, parents_.at(from).second + 1).second) queue.push_back(next);
    };
    for (size_t at = 0; at < queue.size() && steps_ <= o_.maxSteps; at++) {
      const size_t i = queue[at];
      started_.insert(i);
      if (!file(i).pe.problems.empty()) startNeedsUnread();
      for (const ImportedDll& d : file(i).pe.imports)
        if (!d.delayed) resolve(i, d, folders, true, {i, withExtension(d.name)}, follow);
    }
    parents_.clear();
  }

  // Nothing leads to a file that start() is not looking at.
  size_t lengthOf(const Way& way) const {
    const auto it = parents_.find(way.file);
    return (it == parents_.end() ? 1 : it->second.second) + way.names;
  }

  std::vector<std::string> chainOf(const Way& way) const {
    std::vector<std::string> chain{file(way.file).path};
    for (auto it = parents_.find(way.file); it != parents_.end() && it->second.first != it->first; it = parents_.find(it->second.first)) chain.push_back(file(it->second.first).path);
    std::reverse(chain.begin(), chain.end());
    const size_t files = chain.size();
    for (const Way* w = &way; w; w = w->before)
      if (!w->name.empty()) chain.push_back(w->name);
    std::reverse(chain.begin() + ptrdiff_t(files), chain.end());
    return chain;
  }

  // Whether the package has a program for the same processor.
  bool canBeLoaded(size_t dll) const {
    return exeMachines_.contains(0) || exeMachines_.contains(file(dll).pe.machine);
  }

  // The folders in which a DLL finds others when a program loads it later: its own and that of the program.
  // With several programs, one in a folder above the DLL comes first, because the DLL most likely belongs to that one.
  Folders laterFolders(size_t i) {
    steps_ += stepsForExeFolders_;
    const std::string own = file(i).folder + "/";
    Folders where{file(i).folder};
    for (const auto& [folder, machines] : exeFolders_)
      if (machines.contains(0) || machines.contains(file(i).pe.machine)) where.push_back(folder);
    const auto above = [&](const std::string& folder) { return own.starts_with(folder + "/") ? folder.size() + 1 : 0; };
    std::stable_sort(where.begin(), where.end(), [&](const std::string& a, const std::string& b) { return above(a) > above(b); });
    return searchFolders(where, i);
  }

  // Nobody can call it, and it does nothing by itself. What is left are icons, texts and the like.
  bool hasNoCode(size_t i) const {
    const PeFile& pe = file(i).pe;
    if (!pe.isDll || pe.isDotNet || !pe.exports.empty() || !pe.problems.empty()) return false;
    for (const ImportedDll& d : pe.imports)
      for (const ImportedFunction& fn : d.functions)
        if (!isStartupFunction(fn.name)) return false;
    return true;
  }

  // Packages made with Unreal Engine have boost_python311-mt-x64.dll without Python, and nothing in them uses it. Whatever uses this library
  // was built with it and imports it, so it is no plugin that somebody loads by name.
  bool isUnusedBoostPython(size_t i) {
    const std::string kStart = "boost_python";
    if (!file(i).name.starts_with(kStart)) return false;
    if (!usedBoost_) {
      usedBoost_.emplace();
      for (const PackagedFile& f : p_.files)
        for (const ImportedDll& d : f.pe.imports)
          if (d.name.starts_with(kStart)) usedBoost_->insert(withExtension(d.name));
    }
    return !usedBoost_->contains(file(i).name);
  }

  // A DLL no program needs at start. The program may load it from its own folder or from the DLL's.
  void later(size_t i) {
    const Folders where = laterFolders(i);
    if (hasNoCode(i)) {
      for (const ImportedDll& d : file(i).pe.imports) {
        if (steps_ > o_.maxSteps) return;
        const std::string dll = withExtension(d.name);
        if (!isApiSet(dll) && find(dll, where, i).place == Place::nowhere && !unreadNames_.contains(dll) && !allowed(dll)) onlyData_.try_emplace(file(i).path, dll);
      }
      return;
    }
    const bool unused = isUnusedBoostPython(i);
    for (const ImportedDll& d : file(i).pe.imports) {
      if (d.delayed || steps_ > o_.maxSteps) continue;
      const std::string dll = withExtension(d.name);
      if (unused && dll.starts_with("python") && find(dll, where, i).place == Place::nowhere && !unreadNames_.contains(dll)) {
        if (!allowed(dll)) unused_.try_emplace(file(i).path, dll);
        continue;
      }
      resolve(i, d, where, false, {i, dll}, [](size_t, size_t) {});
    }
  }

  void delayed(size_t i) {
    if (std::none_of(file(i).pe.imports.begin(), file(i).pe.imports.end(), [](const ImportedDll& d) { return d.delayed; })) return;
    const Folders where = laterFolders(i);
    for (const ImportedDll& d : file(i).pe.imports) {
      // Node.js and similar modules delay-load the program that hosts them
      if (!d.delayed || d.name.ends_with(".exe")) continue;
      // older msvcp140.dll files name concrt140.dll for a few rarely used functions
      if (visualCppRuntime(file(i).name) && visualCppRuntime(withExtension(d.name))) continue;
      resolve(i, d, where, false, {i, withExtension(d.name)}, [](size_t, size_t) {});
    }
  }

  template <class Follow>
  void resolve(size_t from, const ImportedDll& d, const Folders& folders, bool atStart, const Way& way, Follow follow) {
    if (steps_ > o_.maxSteps) return;
    const std::string dll = withExtension(d.name);
    steps_ += 10 + d.functions.size();
    for (const ImportedFunction& fn : d.functions) steps_ += fn.name.size() / 64;
    if (isApiSet(dll)) {
      if (atStart && (unreadNames_.contains(dll) || isMissingInTheList(dll)) && !allowed(dll)) startNeedsUnread();
      if (!isKnownApiSet(dll)) unknownApiSets_.insert(dll);
      else if (atStart && !allowed(dll)) apiSet(from, d, dll, way);
      return;
    }
    const Found f = find(dll, folders, from);
    // users may have it, but Windows takes a copy that lies next to the program, with everything that this one needs
    if (f.place != Place::package && allowed(dll)) return;
    if (atStart && f.place != Place::package && unreadNames_.contains(dll)) startNeedsUnread();
    // nothing is known about a damaged file, except that it is there
    if (f.place != Place::package && f.place != Place::windows && unreadNames_.contains(dll)) return;
    if (isDebugRuntime(dll)) {
      const bool shipped = f.place == Place::package;
      if (!shipped || !allowed(dll)) report(Rule::debugRuntime, atStart && !shipped, shipped ? "shipped" : "", dll, shipped ? "shipped" : "", way, from);
      if (!shipped) return;
    }
    switch (f.place) {
      case Place::windows:
        if (atStart) fromWindows(from, d, dll, way);
        return;
      case Place::package:
        if (root_ && !file(*root_).pe.isDll && (dll == "qt5gui.dll" || dll == "qt6gui.dll") && !inPackage(std::string(kQtPlugin)) && !allowed(kQtPlugin))
          report(Rule::qtPlugin, false, "", std::string(kQtPlugin), "", way, *root_);
        break;
      case Place::someWindows:
        if (atStart) fromWindows(from, d, dll, way);
        report(Rule::someWindows, false, dll, dll, f.detail, way, from);
        return;
      case Place::otherFolder:
        // A plugin finds a DLL that is already loaded, wherever it came from. Only the program knows.
        if (!atStart) {
          fromOtherFolders_.insert(file(from).path);
          return;
        }
        report(Rule::otherFolder, !mayStillStart(f.file), dll + " " + file(f.file).path, dll, file(f.file).path, way, from);
        return;
      case Place::wrongProcessor: {
        Finding& w = report(Rule::wrongProcessor, atStart, dll + " " + file(f.file).path, dll, file(f.file).path, way, from);
        w.wants = machineName(file(from).pe.machine);
        w.has = machineName(file(f.file).pe.machine);
        return;
      }
      case Place::nowhere:
        // a version that is older than the supported ones can have it, and then this is about Windows as well
        if (atStart && !file(*root_).pe.isDll) fromWindows(from, d, dll, way);
        if (const int v = visualCppRuntime(dll)) {
          if (isSideBySideRuntime(dll) && wantsSideBySide(from, v)) {
            howToShip(report(Rule::sideBySide, false, std::to_string(v), dll, "", way, from), dll, folders, from);
            return;
          }
          // the installer may put it there, but nothing shows that it runs
          const auto [found, starter] = installerFor(v, file(from).pe.machine);
          if (starter) {
            installerStarters_[{starter->path, found->path}].first = true;
            return;
          }
          const std::string group = std::to_string(v) + (found ? " " + found->path + (atStart ? "" : kLater) : "");
          howToShip(report(Rule::missingRuntime, atStart && !found, group, dll, found ? found->path : "", way, from, f.detail), dll, folders, from);
          return;
        }
        if (isInUnrealInstaller(dll))
          if (const auto [found, starter] = installerFor(0, 0); starter) {
            installerStarters_[{starter->path, found->path}].second = true;
            return;
          }
        if (dll.ends_with(".exe") && file(from).pe.isDll) {
          hosts_.insert(dll);  // a plugin that uses functions of its program
          return;
        }
        // the program that loads a plugin nearly always brings what the plugin lacks, except for a runtime of its compiler
        howToShip(report(Rule::missingDll, atStart && (!file(*root_).pe.isDll || isMinGwRuntime(dll)), dll, dll, "", way, from, f.detail), dll, folders, from);
        return;
    }
    // a runtime next to some other program says nothing about this file
    if (visualCppRuntime(dll) && !isDebugRuntime(dll) && (atStart || file(f.file).folder == file(from).folder)) runtimeUsers_[f.file].insert(from);
    follow(from, f.file);
    if (atStart && (dll == "qt5gui.dll" || dll == "qt6gui.dll") && !file(*root_).pe.isDll) windowsForQtPlugin(f.file);
    functions(from, d, f.file, folders, atStart, way, follow);
  }

  // The plugin of a Qt program belongs to its start as well, but only what it and its DLLs need from Windows is looked at here.
  void windowsForQtPlugin(size_t qt) {
    const auto all = byName_.find(kQtPlugin);
    if (unreadNames_.contains(kQtPlugin)) startNeedsUnread();
    if (all == byName_.end() || !qtLookedAt_.insert(*root_).second) return;
    // Another program further down can have its own. Real ones are at most five folders below their program.
    constexpr int kMaxDepth = 8;
    std::optional<size_t> plugin;
    const std::string& top = file(*root_).folder;
    for (size_t i : all->second) {
      steps_ += kMaxDepth * stepsForFolder(i);
      if (steps_ > o_.maxSteps) return;
      if (!isUnder(file(i).folder, top) || !fits(qt, i)) continue;
      std::string folder = file(i).folder;
      for (int n = 0; n < kMaxDepth && folder != top && !exeFolders_.contains(folder); n++) folder = folderOf(folder);
      if (folder == top && (!plugin || file(i).folder.size() < file(*plugin).folder.size())) plugin = i;
    }
    if (!plugin) return;
    // What the plugin loads is followed here, and what is already loaded has been looked at.
    std::vector<size_t> queue;
    const auto follow = [&](size_t before, size_t next) {
      if (parents_.try_emplace(next, before, parents_.at(before).second + 1).second) queue.push_back(next);
    };
    follow(qt, *plugin);
    const Folders folders = searchFolders({top, file(*plugin).folder}, *plugin);
    for (size_t at = 0; at < queue.size() && steps_ <= o_.maxSteps; at++) {
      const size_t i = queue[at];
      if (!file(i).pe.problems.empty()) startNeedsUnread();
      for (const ImportedDll& d : file(i).pe.imports)
        if (!d.delayed) forQtPlugin(i, d, folders, {i, withExtension(d.name)}, follow);
    }
    // the program can still come to one of them in the usual way
    for (size_t i : queue) parents_.erase(i);
  }

  // Like resolve(), but what the plugin lacks is not reported here.
  template <class Follow>
  void forQtPlugin(size_t from, const ImportedDll& d, const Folders& folders, const Way& way, Follow follow) {
    const std::string dll = withExtension(d.name);
    steps_ += 10 + d.functions.size();
    if (steps_ > o_.maxSteps) return;
    if (!isApiSet(dll))
      if (const Found f = find(dll, folders, from); f.place == Place::package) {
        follow(from, f.file);
        for (const auto& [name, next] : passedOn(d, f.file, way)) forQtPlugin(f.file, next, folders, {f.file, withExtension(name), nullptr, way.names + 1}, follow);
        return;
      }
    if (allowed(dll)) return;
    if (unreadNames_.contains(dll) || isMissingInTheList(dll)) startNeedsUnread();
    fromWindows(from, d, dll, way);
  }

  void fromWindows(size_t from, const ImportedDll& d, const std::string& dll, const Way& way) {
    if (isApiSet(dll)) {
      if (isKnownApiSet(dll)) apiSet(from, d, dll, way);
      return;
    }
    const InEachBuild there = dllInEachBuild(dll, arch(file(from).pe.machine));
    if (std::find(there.begin(), there.end(), Known::there) == there.end()) return;
    neededFromWindows(there, from, dll, "");
    functionsOfWindows(from, d, dll, dll, there, way);
  }

  // An API set that this Windows does not know is looked for like any other DLL. Those that begin with ext- can be missing by design.
  void apiSet(size_t from, const ImportedDll& d, const std::string& dll, const Way& way) {
    if (dll.starts_with("ext-") || arch(file(from).pe.machine) == Arch::arm64) return;
    const InEachBuild there = apiSetInEachBuild(dll);
    const bool shipped = inPackage(dll);
    if (!shipped) {
      neededFromWindows(there, from, dll, "");
      newerWindows(there, "", dll, way, from);
    }
    if (const std::string_view behind = behindApiSet(dll); !behind.empty()) functionsOfWindows(from, d, dll, std::string(behind), there, way, shipped);
  }

  // Only when one of the versions that the program has to start on lacks them.
  void newerWindows(const InEachBuild& there, const std::string& functions, const std::string& dll, const Way& way, size_t from) {
    const WindowsBuild *missing = nullptr, *last = nullptr, *since = nullptr;
    for (size_t i = 0; i < there.size(); i++) {
      if (kWindowsBuilds[i].build < o_.oldestBuild) continue;
      if (there[i] == Known::missing) missing = missing ? missing : &kWindowsBuilds[i], last = &kWindowsBuilds[i], since = nullptr;
      if (there[i] == Known::there && !since) since = &kWindowsBuilds[i];
    }
    if (!missing) return;
    const std::string has(since ? since->name : ""), without(since ? "" : last->name);  // both can be another version for x64 than for x86
    Finding& f = report(Rule::newerWindows, false, dll + " " + std::to_string(missing->build) + " " + has + " " + functions + " " + without, dll, functions, way, from);
    f.wants = missing->name, f.has = has, f.lastWithout = without;
    f.notKnown.clear();
    for (size_t i = 0; i < there.size(); i++)
      if (there[i] == Known::unknown && kWindowsBuilds[i].build >= missing->build) f.notKnown.emplace_back(kWindowsBuilds[i].name);
  }

  // Windows does not start a program when a function is missing, even if the program would never call it. Where the whole DLL or API set
  // is missing, that has its own warning.
  void functionsOfWindows(size_t from, const ImportedDll& d, const std::string& dll, const std::string& behind, const InEachBuild& whole, const Way& way, bool shipped = false) {
    steps_ += 2 * d.functions.size();  // each one is looked up in a long list
    std::map<InEachBuild, std::set<std::string_view>> groups;
    for (const ImportedFunction& fn : d.functions) {
      auto there = fn.name.empty() ? std::nullopt : functionInEachBuild(behind, fn.name, arch(file(from).pe.machine));
      if (!there) continue;
      // where Windows does not know the API set, it takes the copy in the package
      for (size_t i = 0; shipped && i < whole.size(); i++)
        if (whole[i] == Known::missing) (*there)[i] = Known::there;
      neededFromWindows(*there, from, dll, fn.name);
      for (size_t i = 0; i < whole.size(); i++)
        if (whole[i] == Known::missing && !shipped) (*there)[i] = Known::unknown;
      groups[*there].insert(fn.name);
    }
    for (const auto& [there, names] : groups) {
      std::string all;
      size_t shown = 0;
      for (std::string_view n : names)
        if (++shown <= 3) all += (shown > 1 ? ", " : "") + std::string(n);
      if (names.size() > 3) all += " and " + std::to_string(names.size() - 3) + " more";
      newerWindows(there, all, dll, way, from);
    }
  }

  // Remembers for each Windows the first thing that it lacks, whatever --windows says.
  void neededFromWindows(const InEachBuild& there, size_t from, const std::string& dll, const std::string& function) {
    // a graphics driver for example brings its DLL to any Windows
    if ((function.empty() && !installedBy(dll).who.empty()) || !countsForOldest(*root_) || arch(file(from).pe.machine) == Arch::arm64) return;
    for (size_t i = 0; i < there.size(); i++) {
      if (there[i] == Known::unknown) notKnown_[i] = true;
      if (there[i] == Known::missing && !lacking_[i]) lacking_[i] = {file(*root_).path, function, dll};
    }
  }

  // Nothing is known about arm64, and a program with another ending need not start.
  bool countsForOldest(size_t root) const { return canBeStarted(root) && arch(file(root).pe.machine) != Arch::arm64; }

  // The report names such an API set, but not since when Windows has it.
  bool isMissingInTheList(const std::string& dll) const { return isApiSet(dll) && !isKnownApiSet(dll) && !dll.starts_with("ext-") && !inPackage(dll); }

  // For a file that is needed at start and could not be read, or something else of which nothing is known. The user can have left
  // the file out of the report with --skip.
  void startNeedsUnread() { oldestIsUnsure_ = oldestIsUnsure_ || countsForOldest(*root_); }

  void oldestWindows() {
    OldestWindows& o = r_.oldest;
    o.looked = oldestIsKnown_ && !oldestIsUnsure_ && r_.unread.empty();
    if (!o.looked) return;
    size_t first = kFirstWithFunctions;
    for (size_t i = first; i < lacking_.size(); i++)
      if (lacking_[i]) {
        first = i + 1;
        o.lacks = kWindowsBuilds[i].name;
        std::tie(o.program, o.needs, o.dll) = *lacking_[i];
      }
    size_t good = first;
    for (size_t i = first; i < notKnown_.size(); i++)
      if (notKnown_[i]) o.notKnown.emplace_back(kWindowsBuilds[i].name), good = i + 1;
    if (good < kWindowsBuilds.size()) o.name = kWindowsBuilds[good].name;
  }

  // What the advice depends on: whether the runtime can be linked into the files that need it, and what else has to be shipped with it.
  void howToShip(Finding& f, const std::string& dll, const Folders& folders, size_t from) {
    if (hasNoStaticVersion(dll)) f.onlyAsDll.insert(dll);
    else if (visualCppRuntime(dll) && file(from).pe.isDotNet) f.onlyAsDll.insert(file(from).path);
    for (const std::string& n : runtimeNeeds(dll, file(from).pe.machine))
      if (const Place at = find(n, folders, from).place; at != Place::package && at != Place::windows && !unreadNames_.contains(n) && !allowed(n)) f.together.emplace(n, dll);
  }

  // Nothing when the DLL does not have it.
  const Export* exported(size_t dll, const ImportedFunction& fn) {
    const Exports& known = exportsOf(dll);
    if (fn.name.empty()) {
      const auto it = known.byNumber.find(fn.ordinal);
      return it == known.byNumber.end() ? nullptr : it->second;
    }
    const auto it = known.byName.find(fn.name);
    return it == known.byName.end() ? nullptr : it->second;
  }

  // The functions that a packaged DLL does not have itself, but gets from yet another DLL, which can pass them on as well. By the name of that DLL.
  std::map<std::string, ImportedDll> passedOn(const ImportedDll& d, size_t to, const Way& way) {
    std::map<std::string, ImportedDll> all;
    const PeFile& pe = file(to).pe;
    constexpr size_t kMaxPassedOn = 30;  // only two DLLs that pass it to each other get this far
    if (way.names >= kMaxPassedOn || !pe.problems.empty() || !pe.exportsKnown) return all;
    std::set<const Export*> forwarded;
    for (const ImportedFunction& fn : d.functions) {
      const Export* e = exported(to, fn);
      // the same one can be imported a million times, and every DLL on the way keeps a copy of the name
      if (!e || e->forwardedTo.empty() || !forwarded.insert(e).second) continue;
      steps_ += 1 + e->forwardedTo.size() / 4;
      const size_t dot = e->forwardedTo.rfind('.');
      if (dot == std::string::npos) continue;
      ImportedDll& next = all[lower(e->forwardedTo.substr(0, dot))];
      const std::string function = e->forwardedTo.substr(dot + 1);
      if (function.starts_with('#'))
        next.functions.push_back({"", uint16_t(strtoul(function.c_str() + 1, nullptr, 10))});
      else
        next.functions.push_back({function});
    }
    for (auto& [name, next] : all) {
      next.name = name;
      // several functions can end up at the same one
      const auto key = [](const ImportedFunction& fn) { return std::tie(fn.name, fn.ordinal); };
      std::sort(next.functions.begin(), next.functions.end(), [&](const auto& a, const auto& b) { return key(a) < key(b); });
      next.functions.erase(std::unique(next.functions.begin(), next.functions.end(), [&](const auto& a, const auto& b) { return key(a) == key(b); }), next.functions.end());
    }
    return all;
  }

  // Every imported function has to exist in the packaged DLL, or Windows refuses to start the program.
  template <class Follow>
  void functions(size_t from, const ImportedDll& d, size_t to, const Folders& folders, bool atStart, const Way& way, Follow follow) {
    const PackagedFile& target = file(to);
    if (!target.pe.problems.empty() || !target.pe.exportsKnown) return;  // a DLL like this is already reported as unread
    constexpr size_t kMaxShown = 1000;  // letters of a function's name in the report
    std::string missing;
    size_t count = 0;
    for (const ImportedFunction& fn : d.functions) {
      if (exported(to, fn)) continue;
      if (++count <= 3) missing += (missing.empty() ? "" : ", ") + (fn.name.empty() ? "number " + std::to_string(fn.ordinal) : fn.name.size() > kMaxShown ? fn.name.substr(0, kMaxShown) + "..." : fn.name);
    }
    for (const auto& [name, next] : passedOn(d, to, way)) {
      const Way here{way.file, target.path, way.before, way.names};
      const std::string dll = withExtension(name);
      resolve(to, next, folders, atStart, {way.file, dll, &here, way.names + 1}, follow);
    }
    if (!count || allowed(target.name)) return;
    if (count > 3) missing += " and " + std::to_string(count - 3) + " more";
    // Windows prefers its own copy of some DLLs, and that copy may well have the function
    const bool alsoWindows = inWindows(target.name, arch(target.pe.machine), o_.oldestBuild).state == Presence::always;
    report(Rule::missingFunction, atStart && !alsoWindows, target.name + " " + missing, target.name, missing, way, from, alsoWindows ? "Windows" : "");
  }

  // Windows also searches the current folder and PATH. A program can start a helper from another folder
  // that way, and only the program that loads a plugin knows where it looks.
  bool mayStillStart(size_t dll) const {
    const std::string& folder = file(dll).folder;
    if (file(*root_).pe.isDll || exeFolders_.contains(folder)) return true;
    // A PyInstaller program calls SetDllDirectory for its _internal folder, and cx_Freeze puts its lib folder into PATH
    // (initscripts/__startup__.py in 6.6 to 8.3). The programs they start inherit that.
    const size_t slash = folder.rfind('/');
    const std::string program = slash == std::string::npos ? "" : folder.substr(0, slash), name = folder.substr(slash + 1);
    if (name != "_internal" && (name != "lib" || !libraryZips_.contains(folder))) return false;
    return exeFolders_.contains(program) && file(*root_).folder.starts_with(folder + "/");
  }

  // The installer of a runtime, and the program that seems to run it, if there is one. Version 0 stands for the old DirectX.
  std::pair<const RuntimeInstaller*, const PackagedFile*> installerFor(int version, uint16_t machine) {
    const auto [known, fresh] = installers_.try_emplace({version, machine});
    if (!fresh) {
      // whoever asks makes a text of the paths, each time
      const auto [found, starter] = known->second;
      steps_ += ((found ? found->path.size() : 0) + (starter ? starter->path.size() : 0)) / 64;
      return known->second;
    }
    for (const RuntimeInstaller& r : p_.runtimeInstallers) {
      if (steps_ > o_.maxSteps) break;
      steps_++;
      if (version ? (r.version && r.version != version) || (r.machine && r.machine != machine) : !r.directX) continue;
      if (const PackagedFile* starter = startsInstaller(r.path)) return known->second = {&r, starter};
      if (!known->second.first) known->second.first = &r;
    }
    return known->second;
  }

  // A program that can start without the runtime and knows where the installer is, like the small exe at the top of an Unreal package.
  const PackagedFile* startsInstaller(const std::string& installer) {
    const auto [known, fresh] = starters_.try_emplace(installer, nullptr);
    return fresh ? known->second = findStarter(installer) : known->second;
  }

  const PackagedFile* findStarter(const std::string& installer) {
    const std::string path = lower(installer), name = path.substr(folderOf(path).empty() ? 0 : folderOf(path).size() + 1);
    if (!canStartInstallers_) {
      canStartInstallers_.emplace();
      for (const PackagedFile& f : p_.files)
        if (!f.runtimeInstallers.empty() && std::none_of(f.pe.imports.begin(), f.pe.imports.end(), [](const ImportedDll& d) { return visualCppRuntime(d.name) != 0; })) canStartInstallers_->push_back(&f);
    }
    for (const PackagedFile* one : *canStartInstallers_) {
      const PackagedFile& f = *one;
      if (steps_ > o_.maxSteps) break;
      steps_ += 1 + f.runtimeInstallers.size() / 4 + f.folder.size() / 64;
      const std::string from = f.folder.empty() ? "" : f.folder + "/";
      const std::string_view rest = path.starts_with(from) ? std::string_view(path).substr(from.size()) : std::string_view{};
      for (const std::string& named : f.runtimeInstallers)
        if (named == name || (!rest.empty() && named.find('/') != std::string::npos && named.ends_with(rest))) return &f;
    }
    return nullptr;
  }

  // A manifest can also be a file next to the program. Windows only reads that when the exe has none of its own.
  std::string manifestOf(size_t i) {
    const PackagedFile& f = file(i);
    steps_ += stepsFor(f.pe.manifest);
    if (!f.pe.manifest.empty() || f.pe.isDll) return lower(f.pe.manifest);
    const auto it = p_.manifests.find(lower(f.path));
    if (it == p_.manifests.end()) return {};
    steps_ += stepsFor(it->second);
    return lower(it->second);
  }

  // Programs from Visual C++ 2005 and 2008 name the runtime in their manifest and get it from WinSxS.
  bool wantsSideBySide(size_t from, int version) {
    const auto names = [&](size_t i) {
      const auto [known, fresh] = sideBySide_.try_emplace({i, version}, false);
      if (fresh) known->second = manifestOf(i).find("microsoft.vc" + std::to_string(version) + ".crt") != std::string::npos;
      return known->second;
    };
    return names(from) || (root_ && names(*root_));
  }

  // An x64 DLL with a hybrid part belongs to arm64, and there it can use DLLs that are made for both.
  // https://learn.microsoft.com/windows/arm/arm64x-pe
  // A DLL that has only data can also be for another processor, like older versions of icudt.dll. What was tried is x86 in a program
  // for x64, see advice.ps1, and both in one for arm64, see windows.yml.
  bool fits(size_t from, size_t dll) const {
    const PeFile &a = file(from).pe, &b = file(dll).pe;
    const bool onlyData = b.isDll && !b.hasCode && b.imports.empty();
    if (onlyData && ((b.machine == 0x14C && a.machine != 0x14C) || (b.machine == 0x8664 && a.machine == 0xAA64))) return true;
    return a.machine == b.machine || (a.isHybrid && b.isHybrid && a.machine == 0x8664 && b.machine == 0xAA64);
  }

  Found find(const std::string& dll, const Folders& folders, size_t from) {
    const uint16_t machine = file(from).pe.machine;
    // Windows 10 always uses its own copy of this one
    const DllPresence w = inWindows(dll, arch(machine), o_.oldestBuild);
    if (dll == "ucrtbase.dll" && w.state == Presence::always) return {Place::windows, 0, ""};
    std::optional<size_t> elsewhere, wrong;
    if (auto it = byName_.find(dll); it != byName_.end()) {
      const auto& places = byPlace_.at(dll);
      for (const std::string& folder : folders) {
        steps_ += 1 + folder.size() / 64;
        if (auto here = places.find(folder); here != places.end())
          for (size_t i : here->second) {
            steps_++;
            if (fits(from, i)) return {Place::package, i, ""};
            if (!wrong) wrong = i;
          }
      }
      for (const std::string& folder : p_.systemFolders)
        if (auto here = places.find(folder); here != places.end())
          for (size_t i : here->second)
            if (steps_++; fits(from, i)) return {Place::package, i, ""};
      for (size_t i : it->second) {
        steps_ += 2 + stepsForFolder(i);
        if (fits(from, i) && (!elsewhere || (root_ && !mayStillStart(*elsewhere) && mayStillStart(i)))) elsewhere = i;
        if (elsewhere && (!root_ || mayStillStart(*elsewhere))) break;
      }
    }
    if (w.state == Presence::always) return {Place::windows, 0, ""};
    if (w.state == Presence::partly) return {Place::someWindows, 0, w.where};
    if (elsewhere) return {Place::otherFolder, *elsewhere, ""};
    if (wrong) return {Place::wrongProcessor, *wrong, ""};
    if (auto it = byName_.find(dll); it != byName_.end()) return {Place::nowhere, 0, machineName(file(it->second.front()).pe.machine)};
    return {};
  }

  // A manifest can name a private assembly, which may sit in a folder of that name.
  Folders searchFolders(Folders folders, size_t from) {
    std::string manifest = manifestOf(from);
    for (char& c : manifest)
      if (c == '\t' || c == '\r' || c == '\n') c = ' ';
    constexpr size_t kMaxFolder = 260;
    std::set<std::string> known;
    const size_t own = folders.size();
    for (size_t at = 0, end; (at = manifest.find("<dependentassembly", at)) != std::string::npos && (end = manifest.find("</dependentassembly", at)) != std::string::npos; at = end) {
      const std::string_view element = std::string_view(manifest).substr(at, end - at);
      const size_t name = element.find(" name=");
      if (name == std::string_view::npos || name + 7 > element.size()) continue;
      const char quote = element[name + 6];
      const size_t stop = element.find(quote, name + 7);
      if ((quote != '"' && quote != '\'') || stop == std::string_view::npos) continue;
      const std::string assembly(element.substr(name + 7, stop - name - 7));
      if (assembly.size() > kMaxFolder || !known.insert(assembly).second) continue;
      for (size_t i = 0; i < own && steps_ <= o_.maxSteps; i++) {
        folders.push_back(folders[i].empty() ? assembly : folders[i] + "/" + assembly);
        steps_ += 20 + folders.back().size() / 4;
      }
    }
    return folders;
  }

  // Since toolset 14.40 a std::mutex starts out as zeros, and only newer runtimes can lock that.
  // Tried with Microsoft's DLLs: 14.16 to 14.34 crash, 14.38 and later work. In between, the source
  // of 14.35 to 14.37 (microsoft/STL, stl/src/mutex.cpp) has the same virtual call that crashes.
  // A file that still prepares its mutexes with _Mtx_init_in_situ was built in the old way.
  bool crashesOnLock(size_t runtime, const PackagedFile& user) const {
    if (file(runtime).name != "msvcp140.dll" || file(runtime).pe.version->minor > 37) return false;
    if (user.pe.linkerMajor != 14 || user.pe.linkerMinor < 40) return false;
    bool locks = false;
    for (const ImportedDll& d : user.pe.imports)
      for (const ImportedFunction& fn : d.functions) {
        if (fn.name == "_Mtx_init_in_situ") return false;
        locks = locks || fn.name == "_Mtx_lock";
      }
    return locks;
  }

  // Microsoft only supports a runtime at least as new as the tools that built the files using it,
  // or the one that came with those tools.
  void olderRuntimes() {
    std::set<std::string> crashFolders;
    for (const auto& [runtime, users] : runtimeUsers_) {
      const std::optional<FileVersion>& v = file(runtime).pe.version;
      if (!v || v->major != 14) continue;
      const PackagedFile* newest = nullptr;
      std::set<std::string> newer;
      const std::string folder = file(runtime).folder;
      for (size_t i : users) {
        if (tooMany(i)) break;
        const PackagedFile& u = file(i);
        steps_ += 10 + u.path.size() / 2;  // the path is kept up to twice for each runtime
        // some linkers always write 14.0, so that says nothing
        if (u.pe.linkerMajor != 14 || runtimeForToolset(u.pe.linkerMinor) <= v->minor) continue;
        if (allowed(file(runtime).name)) break;
        if (crashesOnLock(runtime, u)) {
          const bool atStart = started_.contains(i);
          Finding& f = findings_[{Rule::mutexCrash, atStart, folder}];
          f.rule = Rule::mutexCrash;
          f.error = atStart;
          f.dlls = {file(runtime).name};
          f.detail = "14." + std::to_string(v->minor);
          if (f.chain.empty()) f.chain = {u.path, file(runtime).path};
          f.neededBy.insert(u.path);
          crashFolders.insert(folder);
        }
        newer.insert(u.path);
        if (!newest || u.pe.linkerMinor > newest->pe.linkerMinor) newest = &u;
      }
      if (!newest) continue;
      const std::string enough = "14." + std::to_string(runtimeForToolset(newest->pe.linkerMinor));
      for (bool atStart : {false, true})
        if (const auto crash = findings_.find({Rule::mutexCrash, atStart, folder}); crash != findings_.end()) crash->second.wants = enough;
      const std::string detail = "14." + std::to_string(v->minor) + " but 14." + std::to_string(newest->pe.linkerMinor);
      // one finding for all runtime DLLs of the same version in a folder
      Finding& f = findings_[{Rule::olderRuntime, false, folder + " " + detail}];
      f.rule = Rule::olderRuntime;
      f.dlls.push_back(file(runtime).name);
      f.detail = detail;
      f.wants = enough;
      if (f.chain.empty()) f.chain = {newest->path, file(runtime).path};
      f.neededBy.insert(newer.begin(), newer.end());
    }
    // a crash says it all
    std::erase_if(findings_, [&](const auto& f) { return std::get<0>(f.first) == Rule::olderRuntime && crashFolders.contains(lower(folderOf(f.second.chain.back()))); });
  }

  Finding& report(Rule rule, bool error, const std::string& group, const std::string& dll, const std::string& detail, const Way& way, size_t from, const std::string& onlyFor = "") {
    if (root_ && !canBeStarted(*root_)) error = false;
    const auto [place, fresh] = findings_.try_emplace({rule, error, group});
    Finding& f = place->second;
    // The report repeats a path up to eight times for each problem, so a long one costs more than to keep it.
    if (fresh) steps_ += 400 + 4 * (group.size() + detail.size());
    if (f.chain.empty() || f.chain.size() > lengthOf(way)) {
      f.chain = chainOf(way);
      for (const std::string& s : f.chain) steps_ += 20 + 8 * s.size();
      f.twoFolders = !root_ && !exeFolders_.contains(file(from).folder) && canBeLoaded(from);
    }
    f.rule = rule;
    f.error = error;
    f.detail = detail;
    if (named_.try_emplace({&f, dll}, from).second) {
      f.dlls.push_back(dll);
      if (!error && (rule == Rule::missingRuntime || rule == Rule::debugRuntime)) steps_ += 4 * file(from).path.size();  // see Finding::later
    }
    // only worth saying when it is true for all of them
    f.has = f.dlls.size() == 1 || f.has == onlyFor ? onlyFor : "";
    const auto keep = [&](std::set<std::string>& where, const std::string& path) { steps_ += path.size() / 64 + (where.insert(path).second ? 20 + path.size() / 4 : 0); };
    keep(f.neededBy, file(from).path);
    if (file(from).pe.isDll) keep(f.dllUsers, file(from).path);
    if (root_) keep(f.programs, file(*root_).path);
    return f;
  }

  // A file needs a DLL that it imports, and one that it passes a function on to.
  bool needsOneOf(const std::string& path, const std::set<std::string>& dlls) {
    if (needs_.empty())
      for (const PackagedFile& f : p_.files) {
        const auto [known, fresh] = needs_.try_emplace(f.path);
        if (!fresh) continue;  // the first of several with the same name
        for (const ImportedDll& d : f.pe.imports) known->second.insert(withExtension(d.name));
        for (const Export& e : f.pe.exports)
          if (!e.forwardedTo.empty()) known->second.insert(withExtension(lower(e.forwardedTo.substr(0, e.forwardedTo.rfind('.')))));
      }
    const std::set<std::string>& needed = needs_.at(path);
    const bool fewer = dlls.size() < needed.size();
    const std::set<std::string>&few = fewer ? dlls : needed, &many = fewer ? needed : dlls;
    return std::any_of(few.begin(), few.end(), [&](const std::string& dll) { return many.contains(dll); });
  }

  // Where a DLL lies in another folder, the warnings are about programs that may start all the same.
  auto sameAtStart(const FindingKey& key) {
    const auto& [rule, error, group] = key;
    // in other groups the word can be the name of a function or a folder
    const bool later = rule == Rule::missingRuntime && group.ends_with(kLater);
    return rule == Rule::otherFolder ? findings_.end() : findings_.find({rule, !later, later ? group.substr(0, group.size() - kLater.size()) : group});
  }

  void collect() {
    for (auto& [key, f] : findings_) {
      const auto& [rule, error, group] = key;
      if (!error) {
        // the same problem at start already says it all
        if (const auto same = sameAtStart(key); same != findings_.end()) {
          Finding& e = same->second;
          const std::set<std::string> dlls(e.dlls.begin(), e.dlls.end());
          for (const std::string& path : f.neededBy)
            if (e.neededBy.insert(path).second && !needsOneOf(path, dlls)) e.needLater.insert(path);
          e.dllUsers.insert(f.dllUsers.begin(), f.dllUsers.end());
          e.together.insert(f.together.begin(), f.together.end());
          e.programs.insert(f.programs.begin(), f.programs.end());
          e.onlyAsDll.insert(f.onlyAsDll.begin(), f.onlyAsDll.end());
          for (const std::string& d : f.dlls)
            if (!dlls.contains(d)) e.later.emplace_back(d, file(named_.at({&f, d})).path);
          std::sort(e.later.begin(), e.later.end());
          continue;
        }
      }
    }
    std::map<std::tuple<Rule, bool, size_t, std::string>, std::vector<size_t>> groups;  // places in r_.findings
    const auto hashOf = [](const std::set<std::string>& all) {
      size_t h = all.size();
      for (const std::string& s : all) h = h * 1000003 + std::hash<std::string>{}(s);
      return h;
    };
    for (auto& [key, f] : findings_) {
      const auto& [rule, error, group] = key;
      if (!error && sameAtStart(key) != findings_.end()) continue;
      // a Release build gets rid of these too
      if (rule == Rule::debugRuntime && group == "shipped" && findings_.contains({rule, true, ""})) continue;
      std::sort(f.dlls.begin(), f.dlls.end());
      // one folder where the same programs do not look is one problem, and so are the DLLs that a plugin wants from its program
      Finding* same = nullptr;
      if (rule == Rule::otherFolder || (rule == Rule::missingDll && !f.isOnlyListed(!r_.programs))) {
        // only those that are alike in the first of these have to be compared
        std::vector<size_t>& alike = groups[{rule, error, hashOf(f.programs) + (rule == Rule::otherFolder ? 0 : 31 * hashOf(f.neededBy)), rule == Rule::otherFolder ? folderOf(f.detail) : *f.neededBy.begin() + "/" + f.chain[f.chain.size() - 2]}];
        for (size_t i : alike) {
          Finding& o = r_.findings[i];
          if ((rule == Rule::otherFolder || sameWayAndFix(o, f)) && o.programs == f.programs) {
            same = &o;
            break;
          }
        }
        // there can be a hundred thousand that are only nearly the same
        if (!same && alike.size() < 100) alike.push_back(r_.findings.size());
      }
      if (!same) {
        r_.findings.push_back(std::move(f));
      } else {
        same->dlls.push_back(f.dlls.front());
        same->neededBy.insert(f.neededBy.begin(), f.neededBy.end());
        same->together.insert(f.together.begin(), f.together.end());
      }
    }
    // what is named as missing anyway need not be named again
    std::set<std::string> named;
    for (const Finding& f : r_.findings) named.insert(f.dlls.begin(), f.dlls.end());
    for (Finding& f : r_.findings) std::erase_if(f.together, [&](const auto& t) { return named.contains(t.first); });
    std::stable_partition(r_.findings.begin(), r_.findings.end(), [](const Finding& f) { return f.error; });
  }

  // Whether everything that the report says about one missing DLL is true for the other one as well.
  static bool sameWayAndFix(const Finding& a, const Finding& b) {
    const std::string &x = a.dlls.front(), &y = b.dlls.front();
    return a.has == b.has && a.neededBy == b.neededBy && std::equal(a.chain.begin(), a.chain.end() - 1, b.chain.begin(), b.chain.end() - 1) && installedBy(x).who == installedBy(y).who && installedBy(x).package == installedBy(y).package &&
           isMinGwRuntime(x) == isMinGwRuntime(y);
  }

  const Exports& exportsOf(size_t i) {
    auto [it, fresh] = exports_.try_emplace(i);
    if (fresh)
      for (const Export& e : file(i).pe.exports) {
        if (!e.name.empty()) it->second.byName.emplace(e.name, &e);
        it->second.byNumber.emplace(e.ordinal, &e);
      }
    return it->second;
  }

  static bool isSupported(uint16_t machine) { return machine == 0x8664 || machine == 0x14C || machine == 0xAA64; }

  static Arch arch(uint16_t machine) { return machine == 0x14C ? Arch::x86 : machine == 0xAA64 ? Arch::arm64 : Arch::x64; }

  static std::string withExtension(const std::string& name) { return name.find('.') == std::string::npos ? name + ".dll" : name; }

  const Package& p_;
  const Options& o_;
  Report r_;
  static constexpr size_t kFirstWithFunctions = 2;  // 1607, nothing is known about the functions of older ones
  std::array<std::optional<std::tuple<std::string, std::string, std::string>>, kWindowsBuilds.size()> lacking_;  // by Windows: a program, and the function and DLL that it does not get there
  std::array<bool, kWindowsBuilds.size()> notKnown_{};
  std::set<size_t> qtLookedAt_;  // the programs whose Qt plugin was looked at
  bool oldestIsKnown_ = false;  // there is a program for which the two lists above were filled
  bool oldestIsUnsure_ = false;  // but it needs a file that could not be read, or an API set that is not in the list
  size_t steps_ = 0;  // roughly, one for each function and ten for each DLL and each folder with programs
  bool stopped_ = false;
  std::optional<std::vector<const PackagedFile*>> canStartInstallers_;  // programs that name one and start without the runtime
  std::map<std::string, const PackagedFile*> starters_;  // by installer: the program that seems to run it
  std::map<std::pair<int, uint16_t>, std::pair<const RuntimeInstaller*, const PackagedFile*>> installers_;  // see installerFor
  std::map<std::pair<size_t, int>, bool> sideBySide_;    // whether the manifest of a file names the runtime of that version
  std::optional<size_t> root_;  // the program or library that start() is looking at
  std::map<size_t, std::pair<size_t, size_t>> parents_;  // for start(): the file that leads to each one, and how many files that way has
  std::map<std::string, std::vector<size_t>> byName_;
  std::map<std::string, std::map<std::string, std::vector<size_t>>> byPlace_;  // by name and folder
  std::map<std::string, std::set<std::string>> unreadNames_;  // files that are not in byName_, because they are damaged, with their folders
  std::map<std::string, std::set<uint16_t>> exeFolders_;  // with the processors of the programs in it, 0 for any
  std::set<uint16_t> exeMachines_;                        // all processors in exeFolders_
  size_t stepsForExeFolders_ = 0;                         // to copy and sort all of them
  std::map<std::pair<std::string, std::string>, std::pair<bool, bool>> installerStarters_;  // programs that seem to run an installer, and that installer. Do users need its Visual C++ runtime, and its DirectX?
  std::map<std::string, std::string> onlyData_;           // DLLs without code, and one that is missing for each
  std::map<std::string, std::string> unused_;             // DLLs that nothing in the package uses, each with one that it lacks
  std::optional<std::set<std::string>> usedBoost_;        // the DLLs with such a name that a file in the package imports
  std::map<std::string, std::set<std::string>> needs_;    // by path: the DLLs that a file imports or passes functions on to
  std::set<std::string> libraryZips_;                     // the folders with a library.zip, lower case
  std::set<std::string> settingsNames_;                   // the names of all .runtimeconfig.json files, lower case
  std::set<size_t> started_;
  std::map<std::string, size_t> usedByLibraries_;  // DLLs that only another DLL refers to, and that DLL
  std::optional<std::set<std::string>> usedByDotNet_;
  std::set<std::string> dotNetFolders_;  // where the published .NET programs are
  std::map<size_t, Exports> exports_;
  std::map<size_t, std::set<size_t>> runtimeUsers_;
  std::set<std::string> unknownApiSets_, fromOtherFolders_, hosts_, usedSettings_;
  std::map<FindingKey, Finding> findings_;
  std::map<std::pair<const Finding*, std::string>, size_t> named_;  // the DLLs of each finding, and the first file that needs each one
};

}  // namespace

size_t Report::errors() const {
  return size_t(std::count_if(findings.begin(), findings.end(), [](const Finding& f) { return f.error; }));
}

int Report::exitCode(bool warningsFail) const {
  if (errors() || (warningsFail && !findings.empty())) return 1;
  if (!unread.empty() || !checked) return 2;
  return 0;
}

bool matches(std::string_view path, std::string_view pattern) {
  const std::string text = lower(path), want = lower(pattern);
  size_t t = 0, w = 0, star = std::string::npos, from = 0;
  while (t < text.size()) {
    if (w < want.size() && want[w] == '*') {
      star = w++;
      from = t;
    } else if (w < want.size() && want[w] == text[t]) {
      t++, w++;
    } else if (star != std::string::npos) {
      w = star + 1;
      t = ++from;
    } else {
      return false;
    }
  }
  while (w < want.size() && want[w] == '*') w++;
  return w == want.size();
}

Report check(const Package& package, const Options& options) { return Checker(package, options).run(); }

}  // namespace cleanpc

// SPDX-License-Identifier: GPL-3.0-or-later
#include "locate.hpp"

namespace cleanpc {

Source locate(std::string_view dll, const std::set<std::string>& besideExe, Arch arch, int oldestBuild) {
  std::string name = lower(dll);
  if (name.find('.') == std::string::npos) name += ".dll";
  if (isApiSet(name)) return Source::apiSet;  // a copy next to the program is ignored
  if (besideExe.contains(name)) return Source::package;
  switch (inWindows(name, arch, oldestBuild).state) {
    case Presence::always: return Source::windows;
    case Presence::partly: return Source::windowsPartly;
    case Presence::never: break;
  }
  return Source::nowhere;
}

}  // namespace cleanpc

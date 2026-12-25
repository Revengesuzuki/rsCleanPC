// Prints what the PE reader sees, one fact per line. Used to compare it with llvm-readobj.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/pe.hpp"

#include <cstdio>
#include <fstream>
#include <iterator>

using namespace cleanpc;

int main(int argc, char** argv) {
  int rc = 0;
  for (int i = 1; i < argc; i++) {
    std::ifstream in(argv[i], std::ios::binary);
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), {});
    PeResult r = readPe(bytes);
    if (r.status != PeStatus::ok) {
      printf("%s\n", r.status == PeStatus::notPe ? "not a PE file" : "damaged");
      rc = 1;
      continue;
    }
    const PeFile& f = r.file;
    printf("machine %s\nlinker %d.%d\n", machineName(f.machine).c_str(), f.linkerMajor, f.linkerMinor);
    if (f.version) printf("version %d.%d.%d.%d\n", f.version->major, f.version->minor, f.version->build, f.version->revision);
    for (auto& d : f.imports) {
      printf("%s %s\n", d.delayed ? "delay" : "import", d.name.c_str());
      for (auto& fn : d.functions) fn.name.empty() ? printf("  #%u\n", fn.ordinal) : printf("  %s\n", fn.name.c_str());
    }
    for (auto& e : f.exports) printf("export %u %s%s%s\n", e.ordinal, e.name.c_str(), e.forwardedTo.empty() ? "" : " -> ", e.forwardedTo.c_str());
    for (auto& p : f.problems) printf("problem %s\n", p.c_str());
  }
  return rc;
}

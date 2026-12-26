// Feeds damaged files to the PE reader. It must never crash, hang or read outside the file.
// With clang: -DRSCLEANPC_FUZZ=ON builds a libFuzzer program. Otherwise a fixed set of damaged files runs as a test.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "../src/pe.hpp"

#include <cstddef>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
  // an exact copy, so the sanitizer sees every read past the end
  const std::vector<uint8_t> exact(data, data + size);
  const cleanpc::PeResult r = cleanpc::readPe(exact);
  size_t used = r.file.problems.size();
  for (auto& d : r.file.imports) used += d.functions.size();
  for (auto& n : r.file.dotNetReferences) used += n.size();
  return used == SIZE_MAX;
}

#ifndef RSCLEANPC_FUZZ
#include "pe_builder.hpp"

#include <random>

int main() {
  PeBuilder b;
  b.dotNet = true;
  b.references = {"mscorlib", "Lib"};
  b.packedFiles = {"lib.dll"};
  b.event = "AssemblyResolve";
  b.dlls = {{"kernel32.dll", {"Sleep", "#7"}, false}, {"extra.dll", {"open", "#300"}, true}};
  b.exports = {{"first", ""}, {"second", "OTHER.target"}};
  b.version = {1, 2, 3, 4};
  b.manifest = "<assembly/>";
  std::mt19937 random(20261225);
  for (bool is64 : {true, false}) {
    b.is64 = is64;
    const std::vector<uint8_t> good = b.build();
    // the empty space between the headers and the content is not worth hitting
    std::vector<size_t> places;
    for (size_t i = 0; i < good.size(); i++)
      if (i < 0x1B0 || i >= PeBuilder::kRaw) places.push_back(i);
    for (int round = 0; round < 100000; round++) {
      std::vector<uint8_t> f = good;
      for (unsigned n = random() % 4 + 1; n; n--) {
        const size_t at = places[random() % places.size()];
        static constexpr uint8_t kEdges[] = {0, 1, 0x7F, 0x80, 0xFF};
        f[at] = random() % 2 ? uint8_t(random()) : kEdges[random() % 5];
      }
      if (random() % 8 == 0) f.resize(random() % f.size());
      LLVMFuzzerTestOneInput(f.data(), f.size());
    }
  }
}
#endif

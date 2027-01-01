// Writes two small releases into a folder, one that starts on a clean PC and one that does not.
// The tests and the workflow check them with the finished program.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "msi_builder.hpp"

#include <filesystem>
#include <fstream>

static void write(const std::filesystem::path& path, const std::vector<uint8_t>& bytes) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
}

int main(int argc, char** argv) {
  if (argc != 2) return 1;
  const std::filesystem::path out = argv[1];
  PeBuilder app, dll;
  app.dlls = {{"KERNEL32.dll", {"Sleep"}}, {"own.dll", {"run"}}};
  dll.isDll = true;
  dll.exports = {{"run", ""}};
  write(out / "good/app.exe", app.build());
  write(out / "good/own.dll", dll.build());
  MsiBuilder msi;
  msi.add("app", "app.exe", app.build());
  msi.add("app", "own.dll", dll.build());
  write(out / "good.msi", msi.build());
  dll.dlls = {{"VCRUNTIME140.dll", {"memcpy"}}};
  write(out / "bad/app.exe", app.build());
  write(out / "bad/own.dll", dll.build());
}

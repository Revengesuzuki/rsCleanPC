// SPDX-License-Identifier: GPL-3.0-or-later
#include <iostream>
#include <stdexcept>
#include <string>

#ifdef USE_LIB
__declspec(dllimport) int first();
__declspec(dllimport) int second();
#endif

int main(int argc, char**) {
  try {
    std::string s(size_t(argc) + 40, 'x');
    if (argc > 5) throw std::runtime_error(s);
    std::cout << "started\n";
#ifdef USE_LIB
    if (argc > 4) return first() + second();
#endif
  } catch (const std::exception& e) {
    std::cout << e.what();
    return 5;
  }
  return 0;
}

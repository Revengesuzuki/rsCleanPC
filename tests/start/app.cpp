// SPDX-License-Identifier: GPL-3.0-or-later
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>

#ifdef USE_LIB
__declspec(dllimport) int first();
__declspec(dllimport) int second();
#endif

#ifdef USE_MSVCR90
extern "C" __declspec(dllimport) void* _encoded_null();
#endif

int main(int argc, char**) {
  try {
    std::string s(size_t(argc) + 40, 'x');
    if (argc > 5) throw std::runtime_error(s);
#ifdef USE_MUTEX
    static std::mutex mutex;
    std::lock_guard<std::mutex> lock(mutex);
#endif
#ifdef USE_MSVCR90
    if (!_encoded_null()) return 6;
#endif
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

// SPDX-License-Identifier: GPL-3.0-or-later
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <string>

#if defined(USE_DATA) || defined(USE_VERSION)
#include <windows.h>
#endif

#ifdef USE_LIB
__declspec(dllimport) int first();
__declspec(dllimport) int second();
#endif

#ifdef USE_MSVCR90
extern "C" __declspec(dllimport) void* _encoded_null();
#endif

#ifdef USE_VALUE
extern "C" __declspec(dllimport) const int value;
#endif

#ifdef USE_FUNCTION
extern "C" __declspec(dllimport) void USE_FUNCTION();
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
#ifdef USE_DATA
    // Without the runtime, data.dll can be read but not loaded.
    SetErrorMode(SEM_FAILCRITICALERRORS);
    if (!LoadLibraryExW(L"data.dll", nullptr, LOAD_LIBRARY_AS_DATAFILE)) return 7;
    if (LoadLibraryW(L"data.dll")) return 8;
#endif
#ifdef USE_VALUE
    if (value != 7) return 10;
#endif
#ifdef USE_VERSION
    if (!GetFileVersionInfoSizeW(L"kernel32.dll", nullptr)) return 9;
#endif
    std::cout << "started\n";
#ifdef USE_FUNCTION
    if (argc > 4) USE_FUNCTION();
#endif
#ifdef USE_LIB
    if (argc > 4) return first() + second();
#endif
  } catch (const std::exception& e) {
    std::cout << e.what();
    return 5;
  }
  return 0;
}

// Programs for advice.ps1, one for each DLL that a report has special advice for.
// SPDX-License-Identifier: GPL-3.0-or-later
#if defined(USE_OPENMP)
#include <omp.h>
int main() {
  int threads = 0;
#pragma omp parallel reduction(+ : threads)
  threads++;
  return threads == omp_get_max_threads() ? 0 : 5;
}

#elif defined(USE_CLI)
#include <string>
int main(array<System::String ^> ^) {
  const std::string native(40, 'x');
  System::Console::WriteLine(gcnew System::String(native.c_str()));
  return 0;
}

#elif defined(USE_CX)
int main() {
  Platform::String ^ text = "started";
  return text->Length() == 7 ? 0 : 5;
}

#elif defined(USE_P2P)
#include <windows.h>
extern "C" __declspec(dllimport) HRESULT __stdcall PeerGroupStartup(WORD version, void* data);
int main() {
#ifdef DELAYED
  if (!LoadLibraryExW(L"p2p.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) return 0;
#endif
  WORD data[2];
  PeerGroupStartup(0x0101, data);
  return 0;
}

#elif defined(USE_JVM)
#include <jni.h>
int main() {
  JavaVMInitArgs args{};
  args.version = JNI_VERSION_1_8;
  return JNI_GetDefaultJavaVMInitArgs(&args) == JNI_OK ? 0 : 5;
}

#elif defined(USE_CPP)
// /d2FH4- keeps vcruntime140_1.dll out of the program, but not out of msvcp140.dll
#include <iostream>
int main() {
  std::cout << "started" << std::endl;
  return 0;
}

#elif defined(USE_PLUGIN)
#include <windows.h>
#include <string>
int main() {
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  std::wstring plugin = path;
  plugin = plugin.substr(0, plugin.rfind(L'\\')) + L"\\plugins\\plugin.dll";
#ifdef ALTERED
  const DWORD flags = LOAD_WITH_ALTERED_SEARCH_PATH;
#else
  const DWORD flags = 0;
#endif
  return LoadLibraryExW(plugin.c_str(), nullptr, flags) ? 0 : int(GetLastError());
}

#elif defined(USE_DATA)
extern "C" __declspec(dllimport) const int value;
int main() { return value == 7 ? 0 : 5; }

#elif defined(DATA)
extern "C" __declspec(dllexport) const int value = 7;
#ifdef CODE
extern "C" int start() { return 1; }
#endif

#elif defined(PLUGIN)
#include <vcruntime_string.h>
extern "C" __declspec(dllexport) int run(const char* a, const char* b) { return memcmp(a, b, 100); }
#endif

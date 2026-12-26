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
int main(Platform::Array<Platform::String ^> ^) {
  Platform::String ^ text = "started";
  return text->Length() == 7 ? 0 : 5;
}

#elif defined(USE_P2P)
#include <winsock2.h>
#include <p2p.h>
int main() {
#ifdef DELAYED
  if (!LoadLibraryExW(L"p2p.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) return 0;
#endif
  PEER_VERSION_DATA version;
  PeerGroupStartup(PEER_GROUP_VERSION, &version);
  return 0;
}

#elif defined(USE_JVM)
#include <jni.h>
int main() {
  JavaVMInitArgs args{};
  args.version = JNI_VERSION_1_8;
  return JNI_GetDefaultJavaVMInitArgs(&args) == JNI_OK ? 0 : 5;
}
#endif

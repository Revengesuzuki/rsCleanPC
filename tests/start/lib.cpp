// SPDX-License-Identifier: GPL-3.0-or-later
__declspec(dllexport) int first() { return 1; }
#ifdef WITH_SECOND
__declspec(dllexport) int second() { return 2; }
#endif

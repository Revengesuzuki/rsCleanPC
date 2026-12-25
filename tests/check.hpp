// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdio>

inline int failures = 0;

#define CHECK(x)                                              \
  do {                                                        \
    if (!(x)) {                                               \
      failures++;                                             \
      fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); \
    }                                                         \
  } while (0)

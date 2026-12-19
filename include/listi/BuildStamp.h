// SPDX-License-Identifier: MIT
#pragma once

// Package resolution cannot identify loose images in non-packaged directories.
// A candidate always supplies a new set ID before compiling any translation unit.
#define LISTI_BUILD_VERSION "0.39.0-8746"
#if __has_include("../../build/ListiSet.h")
#include "../../build/ListiSet.h"
#else
#define LISTI_SET_ID "development"
#endif
#define LISTI_BUILD_SET LISTI_BUILD_VERSION "/" LISTI_SET_ID
#define LISTI_STAMP(symbol, role) \
  extern "C" __attribute__((used, visibility("default"))) const char symbol[] = \
      "ListiBinary/" role "/" LISTI_BUILD_SET

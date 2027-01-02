//===- DispatchFakeLib.cpp - A library of the other check mode --*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A library for DispatchTest that offers a dispatch table and defines
// FAKE_MODE_SYMBOL, the guard symbol of the check mode that this client's
// headers do not have.

#include <cstdio>

#ifdef _WIN32
#define FAKE_API __declspec(dllexport)
#else
#define FAKE_API __attribute__((visibility("default")))
#endif

static void Fake() {}

using FnPtrTy = void (*)();

extern "C" {
// Says so, for the test to see that a refused library is not asked.
FAKE_API FnPtrTy CppGetProcAddress(const char* /*Name*/) {
  std::fputs("fake entry looked up\n", stderr);
  return &Fake;
}
FAKE_API extern const int FAKE_MODE_SYMBOL;
const int FAKE_MODE_SYMBOL = 1;
}

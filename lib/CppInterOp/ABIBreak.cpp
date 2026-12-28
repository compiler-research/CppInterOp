//===- ABIBreak.cpp - The ABI-breaking checks guard symbol ------*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

// Defines the ABI-breaking checks guard symbol of CppInterOp/Error.h,
// cppinterop_abi_breaking_checks_on or _off, which every client references
// (see Result.h): the first inclusion of Error.h in this file.
#define CPPINTEROP_DEFINE_ABI_BREAKING_CHECKS
#include "CppInterOp/Error.h" // IWYU pragma: keep

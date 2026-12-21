//===- DiagnosticTest.cpp - Tests for captured diagnostics -----*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "CppInterOp/CppInterOp.h"

#include "Utils.h"

#include "gtest/gtest.h"

TYPED_TEST(CPPINTEROP_TEST_MODE, Consumer_SilentDeclareSurvivesFailedCodegen) {
  TestFixture::CreateInterpreter();

  EXPECT_EQ(0, Cpp::Declare(R"(
    namespace SilentCodegen {
    struct Event { int num; union Shared { double a; int b; } shrd; };
    })"));

  // compiling bad code
  EXPECT_NE(0, Cpp::Declare(R"(
    namespace SilentCodegen {
    void init(Shared** self, const double& a = 0, const int& b = 0) {
      *self = new Shared{a, b};
    }
    })",
                            /*silent=*/true));

  // The interpreter is still usable afterwards.
  EXPECT_EQ(0, Cpp::Declare("int after_failed_probe = 42;"));
  EXPECT_TRUE(Cpp::GetNamed("after_failed_probe"));
}

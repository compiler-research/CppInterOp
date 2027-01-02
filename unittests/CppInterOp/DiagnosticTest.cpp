//===- DiagnosticTest.cpp - Tests for captured diagnostics ------*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "CppInterOp/CppInterOp.h"

#include "Utils.h"

#include "gtest/gtest.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>

// ActivateInterpreter reorders the interpreters; each interpreter's
// diagnostics must still reach its own capture.
TYPED_TEST(CPPINTEROP_TEST_MODE, Consumer_FollowsItsInterpreterWhenActivated) {
  Cpp::InterpRef I1 = TestFixture::CreateInterpreter();
  Cpp::InterpRef I2 = TestFixture::CreateInterpreter();
  ASSERT_TRUE(I1 && I2);
  ASSERT_TRUE(Cpp::ActivateInterpreter(I1).ok());
  ASSERT_TRUE(Cpp::Declare("int only_in_i1() { return 1; }").ok());

  testing::internal::CaptureStderr();
  auto R = Cpp::InstantiateTemplateFunctionFromString("no_such_function()");
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(R.getAs<Cpp::CompileError>()) << R.message();
  EXPECT_TRUE(Cpp::InstantiateTemplateFunctionFromString("only_in_i1").ok());

  // Each interpreter compiles in its own AST: I2 has no only_in_i1.
  ASSERT_TRUE(Cpp::ActivateInterpreter(I2).ok());
  testing::internal::CaptureStderr();
  auto R2 = Cpp::InstantiateTemplateFunctionFromString("only_in_i1");
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(R2.getAs<Cpp::CompileError>()) << R2.message();
  EXPECT_NE(R2.message().find("only_in_i1"), std::string::npos) << R2.message();

  // Either order works, also out of process: an executor inherits no
  // descriptor of an earlier one (see ErrorKinds_DeleteMiddleInterpreter).
  EXPECT_TRUE(Cpp::DeleteInterpreter(I2).ok());
  EXPECT_TRUE(Cpp::DeleteInterpreter(I1).ok());
}

TYPED_TEST(CPPINTEROP_TEST_MODE, Consumer_SilentDeclareSurvivesFailedCodegen) {
  TestFixture::CreateInterpreter();

  EXPECT_TRUE(Cpp::Declare(R"(
    namespace SilentCodegen {
    struct Event { int num; union Shared { double a; int b; } shrd; };
    })")
                  .ok());

  // compiling bad code
  // A silent input that does not compile is a CompileError without the
  // diagnostics, which it did not ask for.
  auto R = Cpp::Declare(R"(
    namespace SilentCodegen {
    void init(Shared** self, const double& a = 0, const int& b = 0) {
      *self = new Shared{a, b};
    }
    })",
                        /*silent=*/true);
  const auto* E = R.getAs<Cpp::CompileError>();
  ASSERT_TRUE(E) << R.message();
  EXPECT_TRUE(E->Diagnostics.empty());

  // The interpreter is still usable afterwards.
  EXPECT_TRUE(Cpp::Declare("int after_failed_probe = 42;").ok());
  EXPECT_TRUE(Cpp::GetNamed("after_failed_probe"));
}

static std::atomic<bool> AIn, BIn, ADone, BDone, ASawB, BSawADone;
/// Waits for \p F. Gives up after about 10 s, so that a broken interleave
/// fails rather than hangs.
static bool WaitFor(const std::atomic<bool>& F) {
  for (int I = 0; I < 10000 && !F; ++I)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  return F;
}
static std::string Call(int (*F)()) {
  return "((int(*)())" +
         std::to_string(TestUtils::BitCastFn<std::uintptr_t>(F)) + "ULL)()";
}

// Two threads use one interpreter in turn, as under Python's GIL: A waits in
// code that its call runs, B calls in meanwhile and waits in its own, A
// returns first. Each thread's captures end in order; the interpreter's do
// not. A plain TEST, in process only: the executor cannot call a function of
// the test.
TEST(DiagnosticTest, Consumer_ThreadsReturnOutOfOrder) {
#ifdef __EMSCRIPTEN__
  GTEST_SKIP() << "no threads";
#endif
  ASSERT_TRUE(Cpp::CreateInterpreter({}, {}).ok());
  ASSERT_TRUE(Cpp::Declare("template <int N> int thr_f() { return N; }").ok());
  AIn = BIn = ADone = ASawB = BSawADone = false;
  int (*CbA)() = [] {
    AIn = true;
    ASawB = WaitFor(BIn);
    return 0;
  };
  int (*CbB)() = [] {
    BIn = true;
    BSawADone = WaitFor(ADone);
    return 0;
  };
  bool BDeleted = true;
  bool BDeclared = false;
  testing::internal::CaptureStderr();
  // An InstantiateTemplateFunctionFromString input runs, so it can call back.
  std::thread A([&] {
    auto R = Cpp::InstantiateTemplateFunctionFromString(
        ("(" + Call(CbA) + ", thr_f<1>)").c_str());
    // The value of the input is not a function.
    EXPECT_TRUE(R.reason() == Cpp::UsageError::InvalidArgument) << R.message();
    ADone = true;
  });
  std::thread B([&] {
    if (!WaitFor(AIn))
      return;
    // A's call, which captures, has not returned.
    BDeleted = Cpp::DeleteInterpreter().ok();
    // No call of this thread captures: the warning is printed now, before
    // the mark, not taken by A's capture, which would print it when A's call
    // returns.
    BDeclared = Cpp::Declare("#warning thr_bw\nint thr_bp = 0;").ok();
    std::fputs("thr_b_mark\n", stderr);
    auto R = Cpp::InstantiateTemplateFunctionFromString(
        ("(" + Call(CbB) + ", thr_f<2>)").c_str());
    EXPECT_TRUE(R.reason() == Cpp::UsageError::InvalidArgument) << R.message();
  });
  A.join();
  B.join();
  std::string Err = testing::internal::GetCapturedStderr();
  // A in, B in, A returns, B returns.
  EXPECT_TRUE(ASawB && BSawADone);
  EXPECT_FALSE(BDeleted);
  EXPECT_TRUE(BDeclared);
  const size_t Warning = Err.find("thr_bw");
  const size_t Mark = Err.find("thr_b_mark");
  ASSERT_NE(Warning, std::string::npos) << Err;
  ASSERT_NE(Mark, std::string::npos) << Err;
  EXPECT_LT(Warning, Mark) << Err;

  // B's input does not compile while A waits: B's call gets the error, and
  // A's call does not.
  AIn = BDone = ASawB = false;
  int (*CbA2)() = [] {
    AIn = true;
    ASawB = WaitFor(BDone);
    return 0;
  };
  testing::internal::CaptureStderr();
  std::thread A2([&] {
    auto R = Cpp::InstantiateTemplateFunctionFromString(
        ("(" + Call(CbA2) + ", thr_f<1>)").c_str());
    EXPECT_TRUE(R.reason() == Cpp::UsageError::InvalidArgument) << R.message();
  });
  std::thread B2([&] {
    if (!WaitFor(AIn))
      return;
    auto R = Cpp::InstantiateTemplateFunctionFromString("thr_nope<2>");
    EXPECT_TRUE(R.getAs<Cpp::CompileError>()) << R.message();
    EXPECT_NE(R.message().find("thr_nope"), std::string::npos) << R.message();
    BDone = true;
  });
  A2.join();
  B2.join();
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(ASawB);

  // No call captures: the warning is printed. A #warning, which every backend
  // reports as a warning: cling on Windows turns deprecation warnings off.
  testing::internal::CaptureStderr();
  EXPECT_TRUE(Cpp::Declare("#warning thr_w\nint thr_wp = 0;").ok());
  EXPECT_NE(testing::internal::GetCapturedStderr().find("thr_w"),
            std::string::npos);
  testing::internal::CaptureStderr();
  auto R = Cpp::InstantiateTemplateFunctionFromString("thr_nope<1>");
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(R.getAs<Cpp::CompileError>()) << R.message();
  EXPECT_TRUE(Cpp::InstantiateTemplateFunctionFromString("thr_f<3>").ok());
  // A capture of a thread that has returned does not keep the interpreter in
  // use.
  EXPECT_TRUE(Cpp::DeleteInterpreter().ok());
}

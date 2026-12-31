#include "BenchSupport.h"
#include "Utils.h"

#include "CppInterOp/CppInterOp.h"
#include "CppInterOp/CppInterOpTypes.h"

#include "llvm/Support/raw_ostream.h"

#include "gtest/gtest.h"

#include <cstdint>
#include <string>

using namespace TestUtils;

static int printf_jit(const char* format, ...) {
  llvm::errs() << "printf_jit called!\n";
  return 0;
}

// Two definitions of labs, which the measured replacements of the JIT's
// labs alternate, so that JIT'd code that calls it still gets labs.
static long LabsA(long X) { return X < 0 ? -X : X; }
static long LabsB(long X) { return X >= 0 ? X : -X; }

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Jit_InsertOrReplaceJitSymbol) {
#ifdef _WIN32
  GTEST_SKIP() << "Disabled on Windows. Needs fixing.";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";
  std::vector<Decl*> Decls;
  std::string code = R"(
    extern "C" int printf(const char*,...);
    )";

  GetAllTopLevelDecls(code, Decls);

#ifdef __EMSCRIPTEN__
  // The Wasm executor has no LLJIT to define the symbol in.
  testing::internal::CaptureStderr();
  auto NoJit = Cpp::InsertOrReplaceJitSymbol("printf", (uint64_t)&printf_jit);
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(NoJit.reason() == Cpp::UsageError::Unsupported)
      << NoJit.message();
  return;
#endif
  EXPECT_TRUE(
      Cpp::InsertOrReplaceJitSymbol("printf", (uint64_t)&printf_jit).ok());

  testing::internal::CaptureStderr();
  ASSERT_TRUE(Cpp::Process("printf(\"Blah\");").ok());
  std::string cerrs = testing::internal::GetCapturedStderr();
  EXPECT_STREQ(cerrs.c_str(), "printf_jit called!\n");

  EXPECT_TRUE(MEASURE_N(InsertOrReplaceJitSymbol,
                        "E InsertOrReplaceJitSymbol(missing)",
                        50)("non_existent", (uint64_t)&printf_jit)
                  .reason() == Cpp::LinkError::Undefined);
  // It already has that address: nothing to do.
  EXPECT_TRUE(
      Cpp::InsertOrReplaceJitSymbol("printf", (uint64_t)&printf_jit).ok());
  // A symbol that is there, its address alternating so that each call
  // replaces it.
  long Seq = 0;
  CPPINTEROP_MEASURE(InsertOrReplaceJitSymbol, "InsertOrReplaceJitSymbol", 50) {
    measured.pause();
    ++Seq;
    measured.resume();
    bench::got(Cpp::InsertOrReplaceJitSymbol(
        "labs", static_cast<std::uint64_t>(TestUtils::BitCastFn<std::uintptr_t>(
                    Seq & 1 ? &LabsB : &LabsA))));
  }
  EXPECT_TRUE(bench::gotSet());
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Jit_StreamRedirect) {
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";
  TestFixture::CreateInterpreter();
  // printf and etc are fine here.
  // NOLINTBEGIN(cppcoreguidelines-pro-type-vararg)
  Cpp::BeginStdStreamCapture(Cpp::kStdOut);
  Cpp::BeginStdStreamCapture(Cpp::kStdErr);
  printf("StdOut is captured\n");
  fprintf(stderr, "StdErr is captured\n");
  std::cout << "Out captured"
            << "\n";
  std::cerr << "Err captured"
            << "\n";
  std::string CapturedStringErr = Cpp::EndStdStreamCapture();
  std::string CapturedStringOut = Cpp::EndStdStreamCapture();
  EXPECT_STREQ(CapturedStringOut.c_str(), "StdOut is captured\nOut captured\n");
  EXPECT_STREQ(CapturedStringErr.c_str(), "StdErr is captured\nErr captured\n");

  testing::internal::CaptureStdout();
  std::cout << "Out"
            << "\n";
  printf("StdOut\n");
  std::string outs = testing::internal::GetCapturedStdout();
  EXPECT_STREQ(outs.c_str(), "Out\nStdOut\n");

  testing::internal::CaptureStderr();
  std::cerr << "Err"
            << "\n";
  fprintf(stderr, "StdErr\n");
  std::string cerrs = testing::internal::GetCapturedStderr();
  EXPECT_STREQ(cerrs.c_str(), "Err\nStdErr\n");
  // NOLINTEND(cppcoreguidelines-pro-type-vararg)

  CPPINTEROP_MEASURE_SCENARIO(Generation,
                              "BeginStdStreamCapture+EndStdStreamCapture", 20) {
    Cpp::BeginStdStreamCapture(Cpp::kStdOut);
    bench::got(Cpp::EndStdStreamCapture());
  }
  EXPECT_FALSE(bench::gotSet());
  CPPINTEROP_MEASURE(BeginStdStreamCapture, "BeginStdStreamCapture", 20) {
    Cpp::BeginStdStreamCapture(Cpp::kStdOut);
    measured.pause();
    // What the capture took: the output after it began.
    llvm::outs() << "captured";
    llvm::outs().flush();
    bench::got(Cpp::EndStdStreamCapture());
    measured.resume();
  }
  EXPECT_TRUE(bench::gotSet());
  CPPINTEROP_MEASURE(EndStdStreamCapture, "EndStdStreamCapture", 20) {
    measured.pause();
    Cpp::BeginStdStreamCapture(Cpp::kStdOut);
    measured.resume();
    bench::got(Cpp::EndStdStreamCapture());
  }
  EXPECT_FALSE(bench::gotSet());
}

TYPED_TEST(CPPINTEROP_TEST_MODE, Jit_StreamRedirectJIT) {
#ifdef _WIN32
  GTEST_SKIP() << "Disabled on Windows. Needs fixing.";
#endif
#ifdef CPPINTEROP_USE_CLING
  GTEST_SKIP() << "Test fails for cling builds";
#endif
  TestFixture::CreateInterpreter();
  Interp->process(R"(
    #include <stdio.h>
    printf("%s\n", "Hello World");
    fprintf(stderr, "%s\n", "Hello Err");
    fflush(nullptr);
  )");

  Cpp::BeginStdStreamCapture(Cpp::kStdOut);
  Cpp::BeginStdStreamCapture(Cpp::kStdErr);
  Interp->process(R"(
    #include <stdio.h>
    printf("%s\n", "Hello World");
    fprintf(stderr, "%s\n", "Hello Err");
    fflush(nullptr);
    )");
  std::string CapturedStringErr = Cpp::EndStdStreamCapture();
  std::string CapturedStringOut = Cpp::EndStdStreamCapture();

  EXPECT_STREQ(CapturedStringOut.c_str(), "Hello World\n");
  EXPECT_STREQ(CapturedStringErr.c_str(), "Hello Err\n");
}

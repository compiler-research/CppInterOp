
#include "BenchSupport.h"
#include "Utils.h"

#include "../../lib/CppInterOp/Compatibility.h"
#include "../../lib/CppInterOp/CompatibilityGLIBC.h"
#include "../../lib/CppInterOp/InterpreterInfo.h"
#include "../../lib/CppInterOp/Unwrap.h"

#include "CppInterOp/Box.h"
#include "CppInterOp/CppInterOp.h"
#include "CppInterOp/CppInterOpTypes.h"

#ifdef CPPINTEROP_USE_CLING
#include "cling/Interpreter/Interpreter.h"
#endif // CPPINTEROP_USE_CLING

#ifndef CPPINTEROP_USE_CLING
#include "clang/Interpreter/Interpreter.h"
#include "llvm/ExecutionEngine/Orc/LLJIT.h"
#endif // CPPINTEROP_USE_REPL

#include "clang/Basic/Diagnostic.h"
#include "clang/Basic/Version.h"
#include "clang/Frontend/CompilerInstance.h"

#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/Config/llvm-config.h"
#include "llvm/Support/BuryPointer.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/Path.h"

#include <gmock/gmock.h>
#include "gtest/gtest.h"

#include <algorithm>
#include <array>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#ifdef CPPINTEROP_USE_CLING
#include <tuple>
#endif

#ifndef _WIN32
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
// For OutOfProcessWriteOnlyStdout; emscripten's <sys/poll.h> warns.
#if !defined(_WIN32) && !defined(CPPINTEROP_OOP_DISABLED)
#include <sys/poll.h>
#endif

using ::testing::StartsWith;

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_Version) {
  EXPECT_THAT(MEASURE(GetVersion)(), StartsWith("CppInterOp version"));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_BuildInfo) {
  // Pin the headline labels so a future template edit cannot silently
  // drop a field.
  std::string Info = MEASURE(GetBuildInfo)();
  EXPECT_THAT(Info, ::testing::HasSubstr("build type:"));
  EXPECT_THAT(Info, ::testing::HasSubstr("compiler:"));
  EXPECT_THAT(Info, ::testing::HasSubstr("llvm:"));
  EXPECT_THAT(Info, ::testing::HasSubstr("target:"));
  EXPECT_THAT(Info, ::testing::HasSubstr("cmake-line:"));
}

#ifndef LLVM_ENABLE_ASSERTIONS
TYPED_TEST(CPPINTEROP_TEST_MODE, DISABLED_Interpreter_DebugFlag) {
#else
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_DebugFlag) {
#endif // LLVM_ENABLE_ASSERTIONS
  TestFixture::CreateInterpreter();
  EXPECT_FALSE(Cpp::IsDebugOutputEnabled());
  std::string cerrs;
  testing::internal::CaptureStderr();
  ASSERT_TRUE(Cpp::Process("int a = 12;").ok());
  cerrs = testing::internal::GetCapturedStderr();
  EXPECT_STREQ(cerrs.c_str(), "");
  Cpp::EnableDebugOutput(true);
  EXPECT_TRUE(Cpp::IsDebugOutputEnabled());
  testing::internal::CaptureStderr();
  ASSERT_TRUE(Cpp::Process("int b = 12;").ok());
  cerrs = testing::internal::GetCapturedStderr();
  EXPECT_STRNE(cerrs.c_str(), "");

  Cpp::EnableDebugOutput(false);
  EXPECT_FALSE(Cpp::IsDebugOutputEnabled());
  testing::internal::CaptureStderr();
  ASSERT_TRUE(Cpp::Process("int c = 12;").ok());
  cerrs = testing::internal::GetCapturedStderr();
  EXPECT_STREQ(cerrs.c_str(), "");
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_Evaluate) {
#ifdef __EMSCRIPTEN__
  GTEST_SKIP() << "Test fails for Emscipten builds";
#endif
#ifdef _WIN32
  GTEST_SKIP() << "Disabled on Windows. Needs fixing.";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";
  //  EXPECT_TRUE(Cpp::Evaluate(I, "") == 0);
  //EXPECT_TRUE(Cpp::Evaluate(I, "__cplusplus;") == 201402);
  // Due to a deficiency in the clang-repl implementation to get the value we
  // always must omit the ;
  TestFixture::CreateInterpreter();
  EXPECT_EQ(VALUE_OF(MEASURE_N(Evaluate, "Evaluate", 10)("__cplusplus"))
                .template unbox<long>(),
            201402L);

  // An input that does not compile is an error, not a Box.
  auto Bad = MEASURE_N(Evaluate, "E Evaluate(compile error)", 10)("#error");
  EXPECT_TRUE(Bad.template getAs<Cpp::CompileError>());
  // for llvm < 19 this tests different overloads of
  // __clang_Interpreter_SetValueNoAlloc
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("int i = 11; ++i")).unbox<int>(), 12);
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("double a = 12.; a")).unbox<double>(), 12.);
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("float b = 13.; b")).unbox<float>(), 13.F);
  EXPECT_EQ(
      VALUE_OF(Cpp::Evaluate("long double c = 14.; c")).unbox<long double>(),
      14.L);
  EXPECT_EQ(
      VALUE_OF(Cpp::Evaluate("long double d = 15.; d")).unbox<long double>(),
      15.L);
  EXPECT_EQ(Cpp::Evaluate("unsigned long long e = 16; e")
                ->unbox<unsigned long long>(),
            16ULL);
  // Object payload: K_PtrOrObj carries an owned pointer to the JIT-managed
  // instance; lifetime ends with the Value going out of scope.
  Cpp::Box sV = VALUE_OF(Cpp::Evaluate("struct S{} s; s"));
  EXPECT_EQ(sV.getKind(), Cpp::Box::K_PtrOrObj);
  EXPECT_NE(sV.getObjectPtr(), nullptr);
}

// Copy semantics mirror clang::Value: fundamentals POD-copy; K_PtrOrObj is
// refcounted-shallow (retain bumps a ref, dtor releases). The test exercises
// both: fundamentals copy independently, K_PtrOrObj copy shares the payload
// pointer and survives the original going out of scope.
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_Evaluate_Copy) {
#ifdef __EMSCRIPTEN__
  GTEST_SKIP() << "Test fails for Emscipten builds";
#endif
#ifdef _WIN32
  GTEST_SKIP() << "Disabled on Windows. Needs fixing.";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";
  TestFixture::CreateInterpreter();

  // Fundamentals: POD copy; original and copy hold equal data, independent.
  Cpp::Box i = VALUE_OF(Cpp::Evaluate("int x = 42; x"));
  Cpp::Box ic = i;
  EXPECT_EQ(ic.getKind(), Cpp::Box::K_Int);
  EXPECT_EQ(ic.unbox<int>(), 42);
  EXPECT_EQ(i.unbox<int>(), 42); // original survives copy

  // K_PtrOrObj: shallow + refcounted. Copy shares the payload pointer; the
  // payload survives the original going out of scope. Refcount reaches 0
  // only when both Values destruct (no double-free, no use-after-free under
  // ASan).
  void* sharedPtr = nullptr;
  {
    Cpp::Box sV =
        VALUE_OF(Cpp::Evaluate("struct CopyT { int v = 7; }; CopyT{}"));
    ASSERT_EQ(sV.getKind(), Cpp::Box::K_PtrOrObj);
    Cpp::Box sC = sV;
    EXPECT_EQ(sC.getKind(), Cpp::Box::K_PtrOrObj);
    EXPECT_EQ(sC.getObjectPtr(), sV.getObjectPtr())
        << "copy shares payload (refcount, not deep copy)";
    sharedPtr = sV.getObjectPtr();
    // sV goes out of inner scope here -- refcount drops to 1; sC still owns.
  }
  EXPECT_NE(sharedPtr, nullptr);

  // Non-trivial destructor: ValueStorage::Release runs the dtor via its
  // function pointer when the last ref drops. ASan would flag a leak of
  // the inner `int` if the refcounted copy fired the dtor twice (or not
  // at all). Types are declared via Cpp::Declare (TU scope) so cling's
  // destructor-thunk -- emitted in a later input_line -- can still
  // resolve the name; declaring the struct inline inside Evaluate would
  // make it a local struct on cling and break cross-TU lookup.
  ASSERT_TRUE(
      Cpp::Declare("struct DtorT { int* p; DtorT() { p = new int(13); } "
                   "~DtorT() { delete p; } };")
          .ok());
  {
    Cpp::Box dV = VALUE_OF(Cpp::Evaluate("DtorT{}"));
    ASSERT_EQ(dV.getKind(), Cpp::Box::K_PtrOrObj);
    { Cpp::Box dC = dV; } // copy then drop -- refcount 2 -> 1; no dtor
    // dV still owns; dtor fires when this scope ends.
  }

  // Class with a static member: the payload's per-instance heap path
  // must not double-count the static, and the dtor pointer fires only
  // for the instance. (Statics live in module data, not the payload.)
  // TU-scope declaration is required: cling wraps Evaluate snippets in
  // a function, and C++ forbids static data members in local types.
  ASSERT_TRUE(Cpp::Declare("int StatT_freed = 0; "
                           "struct StatT { static int counter; int* p; "
                           "StatT() { p = new int(++counter); } "
                           "~StatT() { delete p; ++StatT_freed; } }; "
                           "int StatT::counter = 0;")
                  .ok());
  {
    Cpp::Box sV = VALUE_OF(Cpp::Evaluate("StatT{}"));
    ASSERT_EQ(sV.getKind(), Cpp::Box::K_PtrOrObj);
    { Cpp::Box sC = sV; } // refcounted copy; no dtor on drop
  }
  // After the box drops, exactly one dtor fired (no spurious second
  // delete from the now-released copy).
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("StatT_freed")).unbox<int>(), 1);

  // Move semantics: src is reset to K_Unspecified so its dtor does not
  // release the storage the destination now owns. A regression here
  // would double-release the K_PtrOrObj payload (ASan-detectable).
  ASSERT_TRUE(Cpp::Declare("struct MoveT { int v = 1; };").ok());
  Cpp::Box src = VALUE_OF(Cpp::Evaluate("MoveT{}"));
  ASSERT_EQ(src.getKind(), Cpp::Box::K_PtrOrObj);
  void* origPtr = src.getObjectPtr();
  Cpp::Box dst = std::move(src);
  EXPECT_EQ(src.getKind(), Cpp::Box::K_Unspecified);
  EXPECT_EQ(dst.getObjectPtr(), origPtr);
}

// visit() dispatches over Kind to the matching typed slot. Test in two
// shapes: (a) Kind known statically -- the AOT-fold path that catalog
// thunks ride, where Create<T>().visit(v) constant-folds to v(x);
// (b) Kind known only at runtime -- the GenericExecutor pattern, where
// the visitor must accept every fundamental T.
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_Evaluate_VisitDispatch) {
#ifdef __EMSCRIPTEN__
  GTEST_SKIP() << "Test fails for Emscipten builds";
#endif
#ifdef _WIN32
  GTEST_SKIP() << "Disabled on Windows. Needs fixing.";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";
  TestFixture::CreateInterpreter();

  // (a) AOT fold: Kind is K_Int by construction. The visitor receives an
  // int and routes through the K_Int case only.
  auto toll = [](auto x) -> long long { return static_cast<long long>(x); };
  EXPECT_EQ(Cpp::Box::Create<int>(42).visit(toll), 42LL);
  EXPECT_EQ(Cpp::Box::Create<double>(3.5).visit(toll), 3LL); // trunc to ll
  EXPECT_EQ(Cpp::Box::Create<bool>(true).visit(toll), 1LL);

  // (b) Runtime: Kind is data, set by Evaluate. visit dispatches on the
  // runtime tag; the same visitor handles every fundamental.
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("int i = 11; ++i")).visit(toll), 12LL);
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("double a = 12.5; a")).visit(toll), 12LL);
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("unsigned long long u = 16; u")).visit(toll),
            16LL);

  // convertTo<T> is the public "I don't know the Kind, give me T" path.
  // Internally it visit()s and static_casts -- so the same dispatch
  // covers fundamentals safely without the Kind-mismatch UB of as<T>.
  // Distinct decl names keep each Evaluate from being a redeclaration
  // of the previous, for which Evaluate would return a CompileError.
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("int cv_a = 7; cv_a")).convertTo<long>(),
            7L);
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("int cv_b = 7; cv_b")).convertTo<double>(),
            7.0);
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("double cv_c = 4.5; cv_c")).convertTo<int>(),
            4);
}

// Covers every BuiltinType::Kind arm of the QualType classifier in
// Evaluate. Each line exercises a distinct branch of the switch in
// CppInterOp.cpp's classifyByQualType.
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_Evaluate_AllFundamentals) {
#ifdef __EMSCRIPTEN__
  GTEST_SKIP() << "Test fails for Emscipten builds";
#endif
#ifdef _WIN32
  GTEST_SKIP() << "Disabled on Windows. Needs fixing.";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";
  TestFixture::CreateInterpreter();

  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("bool b = true; b")).unbox<bool>(), true);
  EXPECT_EQ(
      VALUE_OF(Cpp::Evaluate("signed char sc = -3; sc")).unbox<signed char>(),
      -3);
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("unsigned char uc = 7; uc"))
                .unbox<unsigned char>(),
            7);
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("short sh = -9; sh")).unbox<short>(), -9);
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("unsigned short us = 11; us"))
                .unbox<unsigned short>(),
            11);
  EXPECT_EQ(
      VALUE_OF(Cpp::Evaluate("unsigned int ui = 13; ui")).unbox<unsigned int>(),
      13U);
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("unsigned long ul = 17; ul"))
                .unbox<unsigned long>(),
            17UL);
  EXPECT_EQ(
      VALUE_OF(Cpp::Evaluate("long long ll = -21; ll")).unbox<long long>(),
      -21LL);

  // Plain `char` resolves to Char_S on platforms where char is signed
  // by default (x86_64 Linux/macOS, MSVC) and Char_U on platforms where
  // it is unsigned (Linux/aarch64, PowerPC); the classifier folds the
  // latter into K_UChar so the Box::Create<T> X-macro stays single-
  // valued per C++ type.
  Cpp::Box c = VALUE_OF(Cpp::Evaluate("char ch = 'a'; ch"));
  EXPECT_TRUE(c.getKind() == Cpp::Box::K_Char_S ||
              c.getKind() == Cpp::Box::K_UChar);
  EXPECT_EQ(c.convertTo<int>(), 'a');
}

// Regression (cppyy test12): no-Value-after-success used to abort in
// convertTo. A pure class decl is no-Value across all clang-repl
// versions; `int x = 5;` is bound on newer ones.
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_Evaluate_NonValueStatement) {
#ifdef _WIN32
  GTEST_SKIP() << "Disabled on Windows. Needs fixing.";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";
  TestFixture::CreateInterpreter();

  EXPECT_EQ(
      VALUE_OF(Cpp::Evaluate("class EvalRegression_NoValue {};")).getKind(),
      Cpp::Box::K_Unspecified);
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_DeleteInterpreter) {
  auto I1 = TestFixture::CreateInterpreter();
  auto I2 = TestFixture::CreateInterpreter();
  auto I3 = TestFixture::CreateInterpreter();
  EXPECT_TRUE(I1 && I2 && I3) << "Failed to create interpreters";

  EXPECT_EQ(I3, MEASURE(GetInterpreter)()) << "I3 is not active";

  EXPECT_TRUE(Cpp::DeleteInterpreter(/*I=*/nullptr).ok());
  EXPECT_EQ(I2, Cpp::GetInterpreter());

  Cpp::InterpRef I4{reinterpret_cast<void*>(static_cast<std::uintptr_t>(~0U))};
  EXPECT_TRUE(MEASURE(DeleteInterpreter, "E DeleteInterpreter(untracked)")(I4)
                  .reason() == Cpp::UsageError::InvalidArgument);

  EXPECT_TRUE(Cpp::DeleteInterpreter(I1).ok());
  EXPECT_EQ(I2, Cpp::GetInterpreter()) << "I2 is not active";
  CPPINTEROP_MEASURE(DeleteInterpreter, "DeleteInterpreter", 3) {
    measured.pause();
    Cpp::InterpRef I = VALUE_OF(Cpp::CreateInterpreter({"-std=c++17"}));
    measured.resume();
    bench::got(Cpp::DeleteInterpreter(I));
  }
  EXPECT_TRUE(bench::gotSet());
}

// With no free descriptor, the out-of-process redirection files cannot be
// created; interpreter creation must report it instead of crashing.
TEST(InterpreterTest, OutOfProcessTempFileFailure) {
#if LLVM_VERSION_MAJOR > 21 && !defined(_WIN32) &&                             \
    !defined(CPPINTEROP_OOP_DISABLED)
  // dup() returns the lowest free descriptor: a limit equal to it makes the
  // next open() (and so tmpfile()) fail with EMFILE.
  int Lowest = dup(STDERR_FILENO);
  ASSERT_NE(Lowest, -1);
  close(Lowest);
  struct rlimit Old;
  ASSERT_EQ(getrlimit(RLIMIT_NOFILE, &Old), 0);
  struct rlimit Low = Old;
  Low.rlim_cur = Lowest;
  ASSERT_EQ(setrlimit(RLIMIT_NOFILE, &Low), 0);
  auto I = Cpp::CreateInterpreter({"--use-oop-jit"});
  ASSERT_EQ(setrlimit(RLIMIT_NOFILE, &Old), 0);
  EXPECT_FALSE(I.ok());
#else
  GTEST_SKIP() << "Needs out-of-process JIT support";
#endif
}

TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_StaticDtorsRunOnDelete) {
#ifdef __EMSCRIPTEN__
  GTEST_SKIP() << "Test fails for Emscripten builds";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";

  auto I = TestFixture::CreateInterpreter();
  ASSERT_TRUE(I);

  // Host-side flag the JIT writes to; survives the interpreter deletion
  // that frees JIT memory. Reset explicitly for --gtest_repeat.
  static int HostFlag;
  HostFlag = 0;
  std::string Inject = "extern \"C\" void* dtor_sink = (void*)" +
                       std::to_string(reinterpret_cast<uintptr_t>(&HostFlag)) +
                       ";";
  ASSERT_TRUE(Cpp::Declare(Inject.c_str()).ok());
  ASSERT_TRUE(Cpp::Declare(R"(
    struct DtorNotify { ~DtorNotify() { *static_cast<int*>(dtor_sink) = 1; } };
  )")
                  .ok());
  ASSERT_TRUE(Cpp::Process("static DtorNotify notify;").ok());

  EXPECT_EQ(HostFlag, 0);
  ASSERT_TRUE(Cpp::DeleteInterpreter(I).ok());
  EXPECT_EQ(HostFlag, 1) << "JIT static dtor did not run on DeleteInterpreter";
}

// Mirrors clang/unittests/Interpreter/InterpreterTest.cpp's
// ShutdownDoesNotMaterializeAgainstDestroyedGlobals at the CppInterOp
// wrapper level: two interpreters each register a static with a
// non-trivial dtor, then std::exit drives the C++ static-dtor phase.
// On LLVM 24+ our InterpreterShutdown calls llvm_shutdown which fires
// ~InterpreterInfo -> ~Interpreter -> JIT deinit; the deinit lookup
// skips lazy materialization (Platform::lookupResolvedInitSymbols,
// llvm/llvm-project#196874) and the process exits cleanly.
//
// Skipped on older LLVM: InterpreterShutdown's llvm_shutdown call is
// gated out (we leak instead of risking the JIT cleanUp crash), and
// driving the chain manually from the test deadlocks rather than
// crashing cleanly through the compat layer. The crash contract is
// pinned upstream by clang's
// ShutdownDoesNotMaterializeAgainstDestroyedGlobals test.
TYPED_TEST(CPPINTEROP_TEST_MODE,
           Interpreter_ShutdownDoesNotMaterializeAgainstDestroyedGlobals) {
#ifdef __EMSCRIPTEN__
  GTEST_SKIP() << "Not applicable on Emscripten: checks ORC's shutdown order";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";
#if LLVM_VERSION_MAJOR <= 23
  GTEST_SKIP() << "Requires LLVM 24+ (lookupResolvedInitSymbols)";
#else
  EXPECT_EXIT(
      {
        auto I1 = TestFixture::CreateInterpreter();
        auto I2 = TestFixture::CreateInterpreter();
        // A failure in the child exits with its own code: an ASSERT there
        // would return from the statement, as if it did not exit.
        if (!Cpp::ActivateInterpreter(I1).ok() ||
            !Cpp::Process("struct S1 { S1() {} ~S1() {} }; static S1 s1;").ok())
          std::_Exit(1);
        if (!Cpp::ActivateInterpreter(I2).ok() ||
            !Cpp::Process("struct S2 { S2() {} ~S2() {} }; static S2 s2;").ok())
          std::_Exit(2);
        std::exit(0);
      },
      ::testing::ExitedWithCode(0), "");
#endif
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_ActivateInterpreter) {
#ifdef EMSCRIPTEN_STATIC_LIBRARY
  GTEST_SKIP() << "Test fails for Emscipten static library build";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";
  EXPECT_TRUE(
      MEASURE(ActivateInterpreter, "E ActivateInterpreter(null)")(nullptr)
          .reason() == Cpp::UsageError::InvalidArgument);
  auto Cpp14 = TestFixture::CreateInterpreter({"-std=c++14"});
  auto Cpp17 = TestFixture::CreateInterpreter({"-std=c++17"});
  auto Cpp20 = TestFixture::CreateInterpreter({"-std=c++20"});

  EXPECT_TRUE(Cpp14 && Cpp17 && Cpp20);
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("__cplusplus")).unbox<long>(), 202002L)
      << "Failed to activate C++20";

  Cpp::InterpRef UntrackedI{
      reinterpret_cast<void*>(static_cast<std::uintptr_t>(~0U))};
  EXPECT_TRUE(Cpp::ActivateInterpreter(UntrackedI).reason() ==
              Cpp::UsageError::InvalidArgument);

  EXPECT_TRUE(MEASURE(ActivateInterpreter)(Cpp14).ok());
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("__cplusplus")).unbox<long>(), 201402L);

  EXPECT_TRUE(Cpp::DeleteInterpreter(Cpp14).ok());
  EXPECT_EQ(Cpp::GetInterpreter(), Cpp20);

  EXPECT_TRUE(Cpp::ActivateInterpreter(Cpp17).ok());
  EXPECT_EQ(VALUE_OF(Cpp::Evaluate("__cplusplus")).unbox<long>(), 201703L);
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_Process) {
#ifdef EMSCRIPTEN_STATIC_LIBRARY
  GTEST_SKIP() << "Test fails for Emscipten static library build";
#endif
#ifdef _WIN32
  GTEST_SKIP() << "Disabled on Windows. Needs fixing.";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";
  std::vector<const char*> interpreter_args = { "-include", "new", "-Xclang", "-iwithsysroot/include/compat" };
  TestFixture::CreateInterpreter(interpreter_args);
  EXPECT_TRUE(Cpp::Process("").ok());
  EXPECT_TRUE(Cpp::Process("int a = 12;").ok());
  // A new declaration each call, before the errors below.
  long Seq = 0;
  std::string Buf;
  CPPINTEROP_MEASURE(Process, "Process", 10) {
    measured.pause();
    Buf = "int proc_" + std::to_string(++Seq) + " = 1;";
    measured.resume();
    bench::got(Cpp::Process(Buf.c_str()));
  }
  EXPECT_TRUE(bench::gotSet());
  EXPECT_FALSE(
      MEASURE_N(Process, "E Process(compile error)", 10)("error_here;").ok());
  // Linker/JIT error.
  EXPECT_FALSE(Cpp::Process("int f(); int res = f();").ok());
#ifndef CPPINTEROP_USE_CLING
  // Failed static initializer of a raw declaration. Cling reports it only
  // with root-project/root#23610.
  EXPECT_FALSE(Cpp::Process("extern \"C\" int unresolved_fn();"
                            "int unresolved_r = unresolved_fn();")
                   .ok());
#endif
}

// libc_nonshared.a symbols are per-module and invisible to dlsym; jitted
// calls resolve to this library's copy (pure code) or to the JIT-side
// registration shims (at_quick_exit, pthread_atfork).
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_GlibcNonsharedSymbols) {
#ifndef __GLIBC__
  GTEST_SKIP() << "the libc_nonshared.a fallback targets glibc";
#else
#ifdef CPPINTEROP_USE_CLING
  GTEST_SKIP() << "the fallback generator is wired into the clang-repl "
                  "CppInternal::Interpreter path, not cling's interpreter";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "the libc_nonshared.a fallback is in-process only";

  ASSERT_TRUE(TestFixture::CreateInterpreter());

  // The registration must execute, not just materialize. The handler fires
  // only at quick_exit or this interpreter's teardown.
  // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)
  ASSERT_TRUE(Cpp::Process(R"(
    extern "C" int at_quick_exit(void (*)(void));
    extern "C" void __stack_chk_fail_local();
    extern "C" void glibc_nonshared_probe_handler() {}
    extern "C" int glibc_nonshared_probe_register() {
      return at_quick_exit(&glibc_nonshared_probe_handler);
    }
    extern "C" void* glibc_nonshared_probe_sibling() {
      return reinterpret_cast<void*>(&__stack_chk_fail_local);
    }
  )")
                  .ok());

  auto* Register = reinterpret_cast<int (*)()>(
      VALUE_OF(Cpp::GetFunctionAddress("glibc_nonshared_probe_register")));
  ASSERT_NE(Register, nullptr);
  EXPECT_EQ(Register(), 0);

  auto* Sibling = reinterpret_cast<void* (*)()>(
      VALUE_OF(Cpp::GetFunctionAddress("glibc_nonshared_probe_sibling")));
  ASSERT_NE(Sibling, nullptr);
  EXPECT_NE(Sibling(), nullptr);
  // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
#endif
}

// Jitted at_quick_exit handlers live in a host-side registry scoped to the
// interpreter; DeleteInterpreter runs them exactly once while the JIT can
// still execute them.
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_JitAtQuickExitRunsBeforeTeardown) {
#ifndef __GLIBC__
  GTEST_SKIP() << "the libc_nonshared.a fallback targets glibc";
#else
#ifdef CPPINTEROP_USE_CLING
  GTEST_SKIP() << "the fallback generator is wired into the clang-repl "
                  "CppInternal::Interpreter path, not cling's interpreter";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "the libc_nonshared.a fallback is in-process only";

  auto I = TestFixture::CreateInterpreter();
  ASSERT_TRUE(I);

  // Host-side counter the JIT writes to; survives the interpreter deletion.
  // Reset explicitly for --gtest_repeat.
  static int HostCount;
  HostCount = 0;
  // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)
  std::string Inject = R"(
    extern "C" void* qe_sink = (void*)@SINK@;
  )";
  const std::string SinkTok = "@SINK@";
  Inject.replace(Inject.find(SinkTok), SinkTok.size(),
                 std::to_string(reinterpret_cast<uintptr_t>(&HostCount)));
  // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
  ASSERT_TRUE(Cpp::Declare(Inject.c_str()).ok());
  ASSERT_TRUE(Cpp::Process(R"(
    extern "C" int at_quick_exit(void (*)(void));
    extern "C" void qe_handler() { ++*static_cast<int*>(qe_sink); }
    static int qe_reg = at_quick_exit(&qe_handler);
  )")
                  .ok());

  EXPECT_EQ(HostCount, 0);
  ASSERT_TRUE(Cpp::DeleteInterpreter(I).ok());
  EXPECT_EQ(HostCount, 1)
      << "jitted at_quick_exit handler must run exactly once, pre-teardown";
#endif
}

// A real quick_exit after DeleteInterpreter runs no jitted handlers: the
// teardown flush removed them from every host-visible list, so the process
// exits cleanly instead of calling freed JIT memory.
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_JitAtQuickExitSafeAfterTeardown) {
#ifndef __GLIBC__
  GTEST_SKIP() << "the libc_nonshared.a fallback targets glibc";
#else
#ifdef CPPINTEROP_USE_CLING
  GTEST_SKIP() << "the fallback generator is wired into the clang-repl "
                  "CppInternal::Interpreter path, not cling's interpreter";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "the libc_nonshared.a fallback is in-process only";

  EXPECT_EXIT(
      {
        auto I = TestFixture::CreateInterpreter();
        // A failure in the child exits with its own code (see
        // Interpreter_ShutdownDoesNotMaterializeAgainstDestroyedGlobals).
        if (!Cpp::Process(R"(
          extern "C" int at_quick_exit(void (*)(void));
          extern "C" void qe_noop_handler() {}
          static int qe_reg = at_quick_exit(&qe_noop_handler);
        )")
                 .ok())
          std::_Exit(1);
        if (!Cpp::DeleteInterpreter(I).ok())
          std::_Exit(2);
        std::quick_exit(0);
      },
      ::testing::ExitedWithCode(0), "");
#endif
}

// The hook glibc calls on quick_exit drains every live handler exactly
// once; interpreter teardown then has nothing left to run.
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_JitAtQuickExitHookDrainsOnce) {
#ifndef __GLIBC__
  GTEST_SKIP() << "the libc_nonshared.a fallback targets glibc";
#else
// The body is excluded, not skipped at run time: it names a compat helper
// that exists only on the clang-repl path.
#ifdef CPPINTEROP_USE_CLING
  GTEST_SKIP() << "the fallback generator is wired into the clang-repl "
                  "CppInternal::Interpreter path, not cling's interpreter";
#else
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "the libc_nonshared.a fallback is in-process only";

  auto I = TestFixture::CreateInterpreter();
  ASSERT_TRUE(I);

  // Reset explicitly for --gtest_repeat.
  static int HostCount;
  HostCount = 0;
  std::string Inject = R"(
    extern "C" void* hook_sink = (void*)@SINK@;
  )";
  const std::string SinkTok = "@SINK@";
  // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)
  Inject.replace(Inject.find(SinkTok), SinkTok.size(),
                 std::to_string(reinterpret_cast<uintptr_t>(&HostCount)));
  // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
  ASSERT_TRUE(Cpp::Declare(Inject.c_str()).ok());
  ASSERT_TRUE(Cpp::Process(R"(
    extern "C" int at_quick_exit(void (*)(void));
    extern "C" void hook_handler() { ++*static_cast<int*>(hook_sink); }
    static int hook_reg = at_quick_exit(&hook_handler);
  )")
                  .ok());

  EXPECT_EQ(HostCount, 0);
  // Drive the registered quick_exit hook directly; a real quick_exit would
  // end the test process.
  compat::JitGlibcHandlerRegistry::runAllQuickExitHandlers();
  EXPECT_EQ(HostCount, 1);
  ASSERT_TRUE(Cpp::DeleteInterpreter(I).ok());
  EXPECT_EQ(HostCount, 1) << "drained handlers must not run again at teardown";
#endif
#endif
}

// Jitted pthread_atfork handlers dispatch through host-resident hooks:
// prepare/parent run in this process on fork, child runs in the child, and
// DeleteInterpreter drops the entries.
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_JitPthreadAtforkHandlers) {
#ifndef __GLIBC__
  GTEST_SKIP() << "the libc_nonshared.a fallback targets glibc";
#else
#ifdef CPPINTEROP_USE_CLING
  GTEST_SKIP() << "the fallback generator is wired into the clang-repl "
                  "CppInternal::Interpreter path, not cling's interpreter";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "the libc_nonshared.a fallback is in-process only";

  auto I = TestFixture::CreateInterpreter();
  ASSERT_TRUE(I);

  // Reset explicitly for --gtest_repeat.
  static int PrepareCount;
  static int ParentCount;
  static int ChildCount;
  PrepareCount = ParentCount = ChildCount = 0;
  std::string Inject = R"(
    extern "C" void* prep_sink = (void*)@PREP@;
    extern "C" void* parent_sink = (void*)@PARENT@;
    extern "C" void* child_sink = (void*)@CHILD@;
  )";
  // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)
  auto ReplaceTok = [&Inject](const std::string& Tok, int* Addr) {
    Inject.replace(Inject.find(Tok), Tok.size(),
                   std::to_string(reinterpret_cast<uintptr_t>(Addr)));
  };
  ReplaceTok("@PREP@", &PrepareCount);
  ReplaceTok("@PARENT@", &ParentCount);
  ReplaceTok("@CHILD@", &ChildCount);
  // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
  ASSERT_TRUE(Cpp::Declare(Inject.c_str()).ok());
  ASSERT_TRUE(Cpp::Process(R"(
    extern "C" int pthread_atfork(void (*)(void), void (*)(void),
                                  void (*)(void));
    extern "C" void fork_prep() { ++*static_cast<int*>(prep_sink); }
    extern "C" void fork_parent() { ++*static_cast<int*>(parent_sink); }
    extern "C" void fork_child() { ++*static_cast<int*>(child_sink); }
    static int fork_reg = pthread_atfork(&fork_prep, &fork_parent,
                                         &fork_child);
  )")
                  .ok());

  const int Child = fork(); // pid_t is int on every glibc target
  ASSERT_GE(Child, 0);
  if (Child == 0) {
    // The child hook ran here; report through the exit code. exit() (not
    // _exit) also flushes coverage counters.
    std::exit(ChildCount == 1 ? 0 : 7);
  }
  int Status = -1;
  ASSERT_EQ(waitpid(Child, &Status, 0), Child);
  // 0 == clean exit with code 0 == the jitted child hook ran in the child.
  EXPECT_EQ(Status, 0);
  EXPECT_EQ(PrepareCount, 1);
  EXPECT_EQ(ParentCount, 1);

  ASSERT_TRUE(Cpp::DeleteInterpreter(I).ok());
  EXPECT_EQ(PrepareCount, 1);
  EXPECT_EQ(ParentCount, 1);
#endif
}

// A fork after DeleteInterpreter runs no jitted atfork handlers: the entries
// are dropped at teardown, so the fork completes instead of calling freed
// JIT memory.
TYPED_TEST(CPPINTEROP_TEST_MODE,
           Interpreter_JitPthreadAtforkSafeAfterTeardown) {
#ifndef __GLIBC__
  GTEST_SKIP() << "the libc_nonshared.a fallback targets glibc";
#else
#ifdef CPPINTEROP_USE_CLING
  GTEST_SKIP() << "the fallback generator is wired into the clang-repl "
                  "CppInternal::Interpreter path, not cling's interpreter";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "the libc_nonshared.a fallback is in-process only";

  static int HostCount;
  HostCount = 0;
  EXPECT_EXIT(
      {
        auto I = TestFixture::CreateInterpreter();
        std::string Inject = R"(
          extern "C" void* fork_sink = (void*)@SINK@;
        )";
        const std::string SinkTok = "@SINK@";
        // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)
        Inject.replace(Inject.find(SinkTok), SinkTok.size(),
                       std::to_string(reinterpret_cast<uintptr_t>(&HostCount)));
        // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
        // A failure in the child exits with its own code (see
        // Interpreter_ShutdownDoesNotMaterializeAgainstDestroyedGlobals).
        if (!Cpp::Declare(Inject.c_str()).ok())
          std::_Exit(1);
        if (!Cpp::Process(R"(
          extern "C" int pthread_atfork(void (*)(void), void (*)(void),
                                        void (*)(void));
          extern "C" void fork_prep() { ++*static_cast<int*>(fork_sink); }
          static int fork_reg = pthread_atfork(&fork_prep, nullptr, nullptr);
        )")
                 .ok())
          std::_Exit(2);

        if (!Cpp::DeleteInterpreter(I).ok())
          std::_Exit(3);
        const int Child = fork();
        if (Child == 0)
          _exit(0);
        waitpid(Child, nullptr, 0);
        std::_Exit(HostCount == 0 ? 0 : 5);
      },
      ::testing::ExitedWithCode(0), "");
#endif
}

// ObjToString prints what Evaluate returns, also a reference, a record and an
// enumerator, and a view of an object that it does not own. clang-repl has no
// printer for it yet.
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_ObjToString) {
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "The objects are in the process of the JIT";
#ifdef __EMSCRIPTEN__
  GTEST_SKIP() << "Emscripten's loader cannot load the module of an input "
                  "that evaluates these (\"resolved is not a function\")";
#endif
  TestFixture::CreateInterpreter();
  // Values that an address does not hold by chance.
  ASSERT_TRUE(Cpp::Declare("struct OTS { int a = 5; }; OTS ots;"
                           "int oti = 7351; int& otr = oti;"
                           "enum OTE : char { OTA = 3 };"
                           "int* otp = &oti; int ota[3] = {4141, 4242, 4343};"
                           "enum OTE16 : short { OTB = 1601 };"
                           "enum OTE32 : int { OTC = 3201 };"
                           "enum OTE64 : long long { OTD = 6401 };"
                           "namespace OTN { struct OTS { int b = 9; }; }"
                           "OTN::OTS otn;")
                  .ok());
  const Cpp::Box Int = VALUE_OF(Cpp::Evaluate("oti"));
  const Cpp::Box Ref = VALUE_OF(Cpp::Evaluate("otr"));
  const Cpp::Box Rec = VALUE_OF(Cpp::Evaluate("ots"));
  const Cpp::Box Enum = VALUE_OF(Cpp::Evaluate("OTA"));
  const Cpp::Box Ptr = VALUE_OF(Cpp::Evaluate("otp"));
#if defined(CPPINTEROP_USE_CLING) || CLANG_VERSION_MAJOR > 21
  // clang-repl 21 and older fail to evaluate an array: they copy it into the
  // value with a placement operator new[] that their runtime does not declare.
  const Cpp::Box Arr = VALUE_OF(Cpp::Evaluate("ota"));
#endif
  const Cpp::Box Enum16 = VALUE_OF(Cpp::Evaluate("OTB"));
  const Cpp::Box Enum32 = VALUE_OF(Cpp::Evaluate("OTC"));
  const Cpp::Box Enum64 = VALUE_OF(Cpp::Evaluate("OTD"));
  const Cpp::Box Bool = VALUE_OF(Cpp::Evaluate("1 == 1"));
  Cpp::DeclRef OTS = VALUE_OF(Cpp::GetNamed("OTS"));
  // NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)
  auto* Obj = reinterpret_cast<void*>(
      VALUE_OF(Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("ots")))));
  Cpp::Box View = Cpp::Box::AdoptObject(Obj, /*ops=*/nullptr,
                                        Cpp::GetTypeFromScope(OTS).data);
  // A namespaced class, by the name that cling must parse.
  Cpp::DeclRef OTN =
      VALUE_OF(Cpp::GetScope("OTS", VALUE_OF(Cpp::GetScope("OTN"))));
  auto* NObj = reinterpret_cast<void*>(
      VALUE_OF(Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("otn")))));
  // NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)
  Cpp::Box NView = Cpp::Box::AdoptObject(NObj, /*ops=*/nullptr,
                                         Cpp::GetTypeFromScope(OTN).data);
  // What ObjToString cannot print as its type: an int that says it is a
  // double, or a float, of its size, and a view of no object. clang-repl
  // prints nothing, and does not look.
  const Cpp::Box IntAsDouble =
      Cpp::Box::Create(7, VALUE_OF(Cpp::GetType("double")).data);
  const Cpp::Box IntAsFloat =
      Cpp::Box::Create(7, VALUE_OF(Cpp::GetType("float")).data);
  const Cpp::Box NullView = Cpp::Box::AdoptObject(
      nullptr, /*ops=*/nullptr, Cpp::GetTypeFromScope(OTS).data);
#ifdef CPPINTEROP_USE_CLING
  const auto Invalid = Cpp::UsageError::InvalidArgument;
  EXPECT_TRUE(Cpp::ObjToString(IntAsDouble).reason() == Invalid);
  EXPECT_TRUE(Cpp::ObjToString(IntAsFloat).reason() == Invalid);
  EXPECT_TRUE(Cpp::ObjToString(NullView).reason() == Invalid);
  EXPECT_NE(VALUE_OF(Cpp::ObjToString(Int)).find("7351"), std::string::npos);
  EXPECT_NE(VALUE_OF(Cpp::ObjToString(Ref)).find("7351"), std::string::npos);
  // A class prints with its type, as it has no printValue.
  EXPECT_NE(VALUE_OF(Cpp::ObjToString(Rec)).find("OTS"), std::string::npos);
  std::string E = VALUE_OF(Cpp::ObjToString(Enum));
  EXPECT_TRUE(E.find("OTA") != std::string::npos ||
              E.find('3') != std::string::npos)
      << E;
  // A view of a class without a printValue prints the address of the object.
  char ObjAddr[32];
  std::snprintf(
      ObjAddr, sizeof(ObjAddr), "%llx",
      static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(Obj)));
  EXPECT_NE(VALUE_OF(Cpp::ObjToString(View)).find(ObjAddr), std::string::npos);
  std::snprintf(
      ObjAddr, sizeof(ObjAddr), "%llx",
      static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(NObj)));
  EXPECT_NE(VALUE_OF(Cpp::ObjToString(NView)).find(ObjAddr), std::string::npos);
  // bool as C++ spells it, not _Bool.
  EXPECT_EQ(VALUE_OF(Cpp::ObjToString(Bool)), "true");
  // A pointer prints as the address it holds, that of oti.
  char Addr[32];
  std::snprintf(Addr, sizeof(Addr), "%llx",
                static_cast<unsigned long long>(VALUE_OF(
                    Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("oti"))))));
  std::string P = VALUE_OF(Cpp::ObjToString(Ptr));
  EXPECT_NE(P.find(Addr), std::string::npos) << P << " " << Addr;
  // An array prints its elements.
  std::string A = VALUE_OF(Cpp::ObjToString(Arr));
  EXPECT_NE(A.find("4242"), std::string::npos) << A;
  EXPECT_NE(A.find("4343"), std::string::npos) << A;
  // An enumerator of each width prints its name or its value.
  for (auto [B, Name, Value] : {std::make_tuple(&Enum16, "OTB", "1601"),
                                std::make_tuple(&Enum32, "OTC", "3201"),
                                std::make_tuple(&Enum64, "OTD", "6401")}) {
    std::string S = VALUE_OF(Cpp::ObjToString(*B));
    EXPECT_TRUE(S.find(Name) != std::string::npos ||
                S.find(Value) != std::string::npos)
        << S;
  }
#else
  for (const Cpp::Box* B : std::initializer_list<const Cpp::Box*>{
           &Int, &Ref, &Rec, &Enum, &Ptr, &Enum16, &Enum32, &Enum64, &View,
           &NView, &Bool, &IntAsDouble, &IntAsFloat, &NullView})
    EXPECT_TRUE(Cpp::ObjToString(*B).reason() == Cpp::UsageError::Unsupported);
#if CLANG_VERSION_MAJOR > 21
  EXPECT_TRUE(Cpp::ObjToString(Arr).reason() == Cpp::UsageError::Unsupported);
#endif
#endif
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_DeclareSilent) {
#if CLANG_VERSION_MAJOR == 22
  GTEST_SKIP() << "clang 22 crashes emitting the invalid top-level statement";
#endif
  TestFixture::CreateInterpreter();

  // Valid code with silent=true should succeed.
  EXPECT_TRUE(Cpp::Declare("int x = 42;", /*silent=*/true).ok());

  // Invalid code with silent=true should still report failure.
  EXPECT_FALSE(Cpp::Declare("invalid_syntax!!!;", /*silent=*/true).ok());

  // The interpreter should remain usable after a silent failure.
  EXPECT_TRUE(Cpp::Declare("int y = 123;", /*silent=*/false).ok());

  // A new declaration each call.
  long Seq = 0;
  std::string Buf;
  CPPINTEROP_MEASURE(Declare, "Declare(silent)", 10) {
    measured.pause();
    Buf = "int decls_" + std::to_string(++Seq) + " = 1;";
    measured.resume();
    bench::got(Cpp::Declare(Buf.c_str(), /*silent=*/true));
  }
  EXPECT_TRUE(bench::gotSet());
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE,
                    Interpreter_DeclareReportsParseErrors) {
#ifdef _WIN32
  // The non-silent parse-error case emits an `error: expected expression`
  // diagnostic to stderr, which MSBuild's check-cppinterop custom-build
  // rule scans and treats as a build failure regardless of the gtest
  // result.
  GTEST_SKIP()
      << "non-silent diagnostic trips MSBuild error scanning on Windows";
#endif
  TestFixture::CreateInterpreter();

  // Valid input still returns 0.
  EXPECT_TRUE(Cpp::Declare("int z = 7;", /*silent=*/false).ok());

  // Parse error -> rc != 0 (Parse-recovered case the trap catches).
  EXPECT_FALSE(MEASURE_N(Declare, "E Declare(compile error)",
                         10)("int err = ;", /*silent=*/false)
                   .ok());

  // Warning-only diagnostics must not trip the trap.
  EXPECT_TRUE(Cpp::Declare("int __attribute__((deprecated)) v = 0;",
                           /*silent=*/false)
                  .ok());

  // A new declaration each call.
  long Seq = 0;
  std::string Buf;
  CPPINTEROP_MEASURE(Declare, "Declare", 10) {
    measured.pause();
    Buf = "int decl_" + std::to_string(++Seq) + " = 1;";
    measured.resume();
    bench::got(Cpp::Declare(Buf.c_str()));
  }
  EXPECT_TRUE(bench::gotSet());
}

TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_EmscriptenExceptionHandling) {
#ifndef __EMSCRIPTEN__
  GTEST_SKIP() << "This test is intended to check exception handling for Emscripten builds.";
#endif
    std::vector<const char*> Args = {
    "-std=c++20",
    "-v",
    "-fwasm-exceptions",
    "-mllvm","-wasm-enable-sjlj"
  };

    ASSERT_TRUE(Cpp::CreateInterpreter(Args, {}).ok());

    const char* tryCatchCode = R"(
    try {
      throw 1;
    } catch (...) {
      0;
    }
  )";

    EXPECT_TRUE(Cpp::Process(tryCatchCode).ok());
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_CreateInterpreter) {
  auto I = TestFixture::CreateInterpreter();
  EXPECT_TRUE(I);
  // Check if the default standard is c++14

  ASSERT_TRUE(Cpp::Declare("#if __cplusplus==201402L\n"
                           "int cpp14() { return 2014; }\n"
                           "#else\n"
                           "void cppUnknown() {}\n"
                           "#endif")
                  .ok());
  EXPECT_TRUE(VALUE_OF(Cpp::GetNamed("cpp14")));
  EXPECT_TRUE(Cpp::GetNamed("cppUnknown").reason() ==
              Cpp::LookupError::NotFound);

  I = TestFixture::CreateInterpreter({"-std=c++17"});
  ASSERT_TRUE(Cpp::Declare("#if __cplusplus==201703L\n"
                           "int cpp17() { return 2017; }\n"
                           "#else\n"
                           "void cppUnknown() {}\n"
                           "#endif")
                  .ok());
  EXPECT_TRUE(VALUE_OF(Cpp::GetNamed("cpp17")));
  EXPECT_TRUE(Cpp::GetNamed("cppUnknown").reason() ==
              Cpp::LookupError::NotFound);
  CPPINTEROP_MEASURE(CreateInterpreter, "CreateInterpreter", 3) {
    auto I = Cpp::CreateInterpreter({"-std=c++17"});
    bench::got(I.ok());
    measured.pause();
    if (I.ok())
      (void)Cpp::DeleteInterpreter(*I);
    measured.resume();
  }
  EXPECT_TRUE(bench::gotSet());
}

#ifndef CPPINTEROP_USE_CLING
#if LLVM_VERSION_MAJOR > 21 && !defined(_WIN32) &&                             \
    !defined(CPPINTEROP_OOP_DISABLED)
// The executor's stdout may be any descriptor the embedder writes to, such
// as the write end of a pipe; fdopen(fd, "w+") on it fails in the forked
// child.
TEST(InterpreterTest, OutOfProcessWriteOnlyStdout) {
  if (!TestUtils::HasOutOfProcessRuntime())
    GTEST_SKIP() << "Out-of-process JIT runtime not found";
  std::array<int, 2> In{};
  std::array<int, 2> Out{};
  ASSERT_EQ(pipe(In.data()), 0);
  ASSERT_EQ(pipe(Out.data()), 0);
  std::vector<const char*> Args = {"--use-oop-jit"};
  auto Created =
      compat::createClangInterpreter(Args, In[0], Out[1], STDERR_FILENO);
  close(In[0]);
  close(Out[1]);
  ASSERT_TRUE(bool(Created)) << llvm::toString(Created.takeError());
  std::unique_ptr<clang::Interpreter> I = std::move(*Created);
  EXPECT_FALSE(bool(I->ParseAndExecute(
      "extern \"C\" long write(int, const void*, unsigned long);"
      "write(1, \"oop-out\", 7);")));
  pollfd P = {Out[0], POLLIN, 0};
  ASSERT_EQ(poll(&P, 1, /*timeout=*/10000), 1);
  std::array<char, 16> Buf{};
  EXPECT_EQ(read(Out[0], Buf.data(), Buf.size() - 1), 7);
  EXPECT_STREQ(Buf.data(), "oop-out");
  close(Out[0]);
  close(In[1]);
}
#endif
#endif

#ifdef LLVM_BINARY_DIR
MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_DetectResourceDir) {
#ifdef __EMSCRIPTEN__
  GTEST_SKIP() << "Not applicable on Emscripten: no host clang to run";
#endif
#else
MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE,
                    Interpreter_DISABLED_DetectResourceDir) {
#endif // LLVM_BINARY_DIR
#ifdef _WIN32
  GTEST_SKIP() << "Disabled on Windows. Needs fixing.";
#endif
  TestFixture::CreateInterpreter();
  // The clang on PATH yields either nothing or a resource dir of this
  // library's clang major version. That dir may be the interpreter's own
  // (same clang, or CreateInterpreter fell back to this detection), so the
  // two cannot be required to differ.
  std::string Detected = Cpp::DetectResourceDir().value_or("");
  if (!Detected.empty()) {
    EXPECT_STREQ(llvm::sys::path::filename(Detected).str().c_str(),
                 CLANG_VERSION_MAJOR_STRING);
  }
  EXPECT_FALSE(MEASURE_N(DetectResourceDir, "E DetectResourceDir(miss)",
                         3)("/nonexistent/cppinterop-bench-clang")
                   .ok());
  EXPECT_NE(MEASURE(GetResourceDir)(), nullptr);
  llvm::SmallString<256> Clang(LLVM_BINARY_DIR);
  llvm::sys::path::append(Clang, "bin", "clang");

  if (!llvm::sys::fs::exists(llvm::Twine(Clang.str().str())))
    GTEST_SKIP() << "Test not run (Clang binary does not exist)";

  auto DetectedPath = VALUE_OF(MEASURE_N(DetectResourceDir, "DetectResourceDir",
                                         3)(Clang.str().str().c_str()));
  llvm::SmallString<256> absPath(Cpp::GetResourceDir());
  EXPECT_TRUE(!llvm::sys::fs::make_absolute(absPath));
  llvm::SmallString<256> realPath;
  EXPECT_TRUE(!llvm::sys::fs::real_path(absPath, realPath));
  EXPECT_STREQ(DetectedPath.c_str(), realPath.str().str().c_str());
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE,
                    Interpreter_DetectSystemCompilerIncludePaths) {
#ifdef __EMSCRIPTEN__
  GTEST_SKIP() << "Not applicable on Emscripten: no host compiler to run";
#endif
#ifdef _WIN32
  GTEST_SKIP() << "Disabled on Windows. Needs fixing.";
#endif
  std::vector<std::string> includes;
  auto Detected =
      MEASURE_N(DetectSystemCompilerIncludePaths,
                "DetectSystemCompilerIncludePaths", 3)(bench::out(includes));
  ASSERT_TRUE(Detected.ok()) << Detected.message();
  EXPECT_FALSE(includes.empty());
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_IncludePaths) {
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";
  TestFixture::CreateInterpreter();
  std::vector<std::string> includes;
  MEASURE(GetIncludePaths)(bench::out(includes));
  EXPECT_FALSE(includes.empty());

  size_t len = includes.size();
  includes.clear();
  Cpp::GetIncludePaths(includes, true, false);
  EXPECT_FALSE(includes.empty());
  EXPECT_TRUE(includes.size() >= len);

  len = includes.size();
  includes.clear();
  Cpp::GetIncludePaths(includes, true, true);
  EXPECT_FALSE(includes.empty());
  EXPECT_TRUE(includes.size() >= len);

  len = includes.size();
  Cpp::AddIncludePath("/non/existent/");
  Cpp::GetIncludePaths(includes);
  EXPECT_NE(std::find(includes.begin(), includes.end(), "/non/existent/"),
             std::end(includes));
  // A path that is there is not added again.
  MEASURE_N(AddIncludePath, "AddIncludePath(present)", 50)("/non/existent/");
  includes.clear();
  Cpp::GetIncludePaths(includes);
  EXPECT_EQ(llvm::count(includes, "/non/existent/"), 1);
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_CodeCompletion) {
#ifdef _WIN32
  GTEST_SKIP() << "Disabled on Windows. Needs fixing.";
#endif
  TestFixture::CreateInterpreter();
  std::vector<std::string> cc;
  ASSERT_TRUE(Cpp::Declare("int foo = 12;").ok());
  EXPECT_TRUE(
      MEASURE_N(CodeComplete, "CodeComplete", 5)(bench::out(cc), "f", 1, 2)
          .ok());
  // We check only for 'float' and 'foo', because they
  // must be present in the result. Other hints may appear
  // there, depending on the implementation, but these two
  // are required to say that the test is working.
  size_t cnt = 0;
  for (auto& r : cc)
    if (r == "float" || r == "foo")
      cnt++;
  EXPECT_EQ(2U, cnt); // float and foo
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_GetLanguageCpp) {
  // Default interpreter (C++14)
  TestFixture::CreateInterpreter();
  EXPECT_EQ(MEASURE(GetLanguage)(nullptr), Cpp::InterpreterLanguage::CPlusPlus);
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_GetLanguageStandardCpp) {
  // Other C++ standards
  TestFixture::CreateInterpreter({"-std=c++14"});
  EXPECT_EQ(MEASURE(GetLanguageStandard)(nullptr),
            Cpp::InterpreterLanguageStandard::cxx14);

  TestFixture::CreateInterpreter({"-std=c++17"});
  EXPECT_EQ(Cpp::GetLanguageStandard(nullptr),
            Cpp::InterpreterLanguageStandard::cxx17);

  TestFixture::CreateInterpreter({"-std=c++20"});
  EXPECT_EQ(Cpp::GetLanguageStandard(nullptr),
            Cpp::InterpreterLanguageStandard::cxx20);

  TestFixture::CreateInterpreter({"-std=c++23"});
  EXPECT_EQ(Cpp::GetLanguageStandard(nullptr),
            Cpp::InterpreterLanguageStandard::cxx23);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_GetLanguageC) {
  TestFixture::CreateInterpreter({"-xc", "-std=c99"});
  EXPECT_EQ(Cpp::GetLanguage(nullptr), Cpp::InterpreterLanguage::C);
  EXPECT_EQ(Cpp::GetLanguageStandard(nullptr),
            Cpp::InterpreterLanguageStandard::c99);
}
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_GetLanguageStandardC) {
  TestFixture::CreateInterpreter({"-xc", "-std=c89"});
  EXPECT_EQ(Cpp::GetLanguageStandard(nullptr),
            Cpp::InterpreterLanguageStandard::c89);

  TestFixture::CreateInterpreter({"-xc", "-std=c11"});
  EXPECT_EQ(Cpp::GetLanguageStandard(nullptr),
            Cpp::InterpreterLanguageStandard::c11);

  TestFixture::CreateInterpreter({"-xc", "-std=c17"});
  EXPECT_EQ(Cpp::GetLanguageStandard(nullptr),
            Cpp::InterpreterLanguageStandard::c17);

  TestFixture::CreateInterpreter({"-xc", "-std=c23"});
  EXPECT_EQ(Cpp::GetLanguageStandard(nullptr),
            Cpp::InterpreterLanguageStandard::c23);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_GetLanguageStandardGNU) {
  TestFixture::CreateInterpreter({"-std=gnu++14"});
  EXPECT_EQ(Cpp::GetLanguageStandard(nullptr),
            Cpp::InterpreterLanguageStandard::gnucxx14);

  TestFixture::CreateInterpreter({"-std=gnu++17"});
  EXPECT_EQ(Cpp::GetLanguageStandard(nullptr),
            Cpp::InterpreterLanguageStandard::gnucxx17);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_ExternalInterpreter) {
  // UseExternalInterpreter must refuse while an interpreter is registered.
  TestFixture::CreateInterpreter();

#ifndef CPPINTEROP_USE_CLING
  llvm::ExitOnError ExitOnErr;
  clang::IncrementalCompilerBuilder CB;
  CB.SetCompilerArgs({"-std=c++20"});

  // Create the incremental compiler instance.
  std::unique_ptr<clang::CompilerInstance> CI;
  CI = ExitOnErr(CB.CreateCpp());

  // Create the interpreter instance.
  std::unique_ptr<clang::Interpreter> I =
      ExitOnErr(clang::Interpreter::create(std::move(CI)));
  auto ExtInterp = I.get();
#endif // CPPINTEROP_USE_REPL

#ifdef CPPINTEROP_USE_CLING
    std::string MainExecutableName = sys::fs::getMainExecutable(nullptr, nullptr);
    llvm::SmallString<128> P(LLVM_BINARY_DIR);
    llvm::sys::path::append(P, CLANG_INSTALL_LIBDIR_BASENAME, "clang",
                            CLANG_VERSION_MAJOR_STRING);
    std::string ResourceDir = std::string(P.str());
    std::vector<const char *> ClingArgv = {"-resource-dir", ResourceDir.c_str(),
                                           "-std=c++14"};
    ClingArgv.insert(ClingArgv.begin(), MainExecutableName.c_str());
    auto *ExtInterp = new compat::Interpreter(ClingArgv.size(), &ClingArgv[0]);
#endif

  EXPECT_NE(ExtInterp, nullptr);

  EXPECT_TRUE(Cpp::UseExternalInterpreter(ExtInterp).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::UseExternalInterpreter(nullptr).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::GetInterpreter()) << "External Interpreter not set";

  // Once there is no other interpreter, the host's is the one in use.
  while (Cpp::GetInterpreter())
    ASSERT_TRUE(Cpp::DeleteInterpreter().ok());
  // With none left, there is nothing to delete.
  EXPECT_TRUE(Cpp::DeleteInterpreter().reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::UseExternalInterpreter(ExtInterp).ok());
  EXPECT_TRUE(Cpp::GetInterpreter());
  EXPECT_TRUE(Cpp::DeleteInterpreter(ExtInterp).ok());

#ifndef CPPINTEROP_USE_CLING
  // Skip Interpreter destruction: the teardown-order bug tracked in
  // CppInterOp#887 makes it unsafe. BuryPointer is used instead of
  // release() so LSan sees the graph as reachable rather than leaked.
  llvm::BuryPointer(std::move(I));
#endif

#ifdef CPPINTEROP_USE_CLING
  delete ExtInterp;
#endif
}

namespace {
// Counts errors itself: cling clear()s its consumer's counts after each
// transaction.
class ErrorCountingConsumer : public clang::DiagnosticConsumer {
public:
  unsigned Errors = 0;
  void HandleDiagnostic(clang::DiagnosticsEngine::Level Level,
                        const clang::Diagnostic& Info) override {
    if (Level >= clang::DiagnosticsEngine::Error)
      ++Errors;
    clang::DiagnosticConsumer::HandleDiagnostic(Level, Info);
  }
};
} // namespace

// A host may keep its interpreter after CppInterOp lets go of it, as ROOT
// keeps its cling::Interpreter.
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_ExternalGetsItsDiagConsumerBack) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "The external interpreter runs in-process";
  // UseExternalInterpreter needs an empty registry, and under ASan the
  // interpreters of earlier tests are not deleted when they end.
  while (Cpp::DeleteInterpreter().ok())
    ;
  // An interpreter that CppInterOp lets go of and the test keeps, as a host
  // keeps its own.
  Cpp::InterpRef Ref = TestFixture::CreateInterpreter();
  std::unique_ptr<compat::Interpreter> Kept(
      Cpp::unwrap<compat::Interpreter>(Ref));
  compat::Interpreter* I = Kept.get();
  Cpp::GetInterpInfo(Ref)->isOwned = false;
  ASSERT_TRUE(Cpp::DeleteInterpreter(Ref).ok());
#ifdef CPPINTEROP_USE_CLING
  compat::Interpreter* HostInterp = I;
#else
  // With clang-repl a host holds the clang::Interpreter itself.
  clang::Interpreter* HostInterp = &static_cast<clang::Interpreter&>(*I);
#endif
  clang::DiagnosticsEngine& Diag = I->getCI()->getDiagnostics();
  std::unique_ptr<clang::DiagnosticConsumer> PrevOwned = Diag.takeClient();
  clang::DiagnosticConsumer* Prev = Diag.getClient();

  // UseExternalInterpreter also sets SkipShutDown, file-static in
  // CppInterOp, for the rest of this binary.
  // An engine may also own the host's consumer.
  for (bool EngineOwns : {false, true}) {
    SCOPED_TRACE(EngineOwns ? "engine owns the consumer" : "host owns it");
    auto HostOwned = std::make_unique<ErrorCountingConsumer>();
    ErrorCountingConsumer* Host = HostOwned.get();
    Diag.setClient(EngineOwns ? HostOwned.release() : Host, EngineOwns);

    ASSERT_TRUE(Cpp::UseExternalInterpreter(HostInterp).ok());
    EXPECT_NE(Diag.getClient(), Host);
    EXPECT_TRUE(Cpp::DeleteInterpreter(HostInterp).ok());
    EXPECT_EQ(Diag.getClient(), Host);
    EXPECT_EQ(Diag.ownsClient(), EngineOwns);
    EXPECT_NE(I->declare("int err = ;"), compat::Interpreter::kSuccess);
    EXPECT_GT(Host->Errors, 0U);
    Diag.setClient(Prev, /*ShouldOwnClient=*/false);
  }
  if (PrevOwned)
    Diag.setClient(PrevOwned.release(), /*ShouldOwnClient=*/true);
}

// A host that keeps the interpreter gets back the consumer ours chained to.
// If it replaced ours, which frees ours, its own consumer stays.
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_KeptGetsItsDiagConsumerBack) {
  for (bool Replaced : {false, true}) {
    SCOPED_TRACE(Replaced ? "host replaced ours" : "engine has ours");
    Cpp::InterpRef Ref = TestFixture::CreateInterpreter();
    ASSERT_TRUE(Ref);
    auto* I = Cpp::unwrap<compat::Interpreter>(Ref);
    clang::DiagnosticsEngine& Diag = I->getCI()->getDiagnostics();
    clang::IgnoringDiagConsumer Host;
    if (Replaced)
      Diag.setClient(&Host, /*ShouldOwnClient=*/false);
    const clang::DiagnosticConsumer* Before = Diag.getClient();
    // Keep the interpreter past DeleteInterpreter, as such a host does.
    Cpp::GetInterpInfo(Ref)->isOwned = false;
    EXPECT_TRUE(Cpp::DeleteInterpreter(Ref).ok());
    // Ours now; destroyed before Host, which the engine may still hold.
    std::unique_ptr<compat::Interpreter> Kept(I);
    // Not on Emscripten: its loader checks every unresolved data symbol again
    // at each later module load, so one that is missing makes every later
    // interpreter fail to load its modules.
#ifndef __EMSCRIPTEN__
    // Nor where a failed link may hang (FailedLinkMayHang() in Utils.h).
    if (!TestFixture::FailedLinkMayHang()) {
      // Code that misses a symbol still fails, and is reported.
      testing::internal::CaptureStderr();
      const auto Ran =
          I->process("extern int kept_missing; int kept_use = kept_missing;");
      const std::string Err = testing::internal::GetCapturedStderr();
      EXPECT_NE(Ran, compat::Interpreter::kSuccess);
#ifndef CPPINTEROP_USE_CLING
      // With clang-repl: CppInterOp's reporter outlives the registration; with
      // no call that links, it prints what code misses, with ORC's prefix.
      // cling names what fails to materialize, not the missing symbol.
      EXPECT_NE(Err.find("kept_missing"), std::string::npos) << Err;
      // process() prints "Failed to process:" once, also when the input parses
      // but does not link.
      size_t Prefixes = 0;
      for (size_t At = Err.find("Failed to process:"); At != std::string::npos;
           At = Err.find("Failed to process:", At + 1))
        ++Prefixes;
      EXPECT_EQ(Prefixes, 1U) << Err;
#else
      (void)Err;
#endif
    }
#endif
    if (Replaced)
      EXPECT_EQ(Diag.getClient(), &Host);
    else
      EXPECT_NE(Diag.getClient(), Before);
  }
}

#ifndef CPPINTEROP_USE_CLING
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_UseExternalClangInterpreter) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "The external interpreter runs in-process";
  // UseExternalInterpreter needs an empty registry, and under ASan the
  // interpreters of earlier tests are not deleted when they end.
  while (Cpp::DeleteInterpreter().ok())
    ;
  llvm::ExitOnError ExitOnErr;
  clang::IncrementalCompilerBuilder CB;
  CB.SetCompilerArgs({"-std=c++17"});
  std::unique_ptr<clang::Interpreter> I =
      ExitOnErr(clang::Interpreter::create(ExitOnErr(CB.CreateCpp())));
  clang::DiagnosticsEngine& Diag = I->getCompilerInstance()->getDiagnostics();
  std::unique_ptr<clang::DiagnosticConsumer> PrevOwned = Diag.takeClient();
  clang::DiagnosticConsumer* Prev = Diag.getClient();
  ErrorCountingConsumer Host;
  Diag.setClient(&Host, /*ShouldOwnClient=*/false);
#ifndef __EMSCRIPTEN__ // whose JIT is not ORC's
  // The JIT session of the host's interpreter keeps the host's reporter.
  // Static: the session outlives the test (BuryPointer below).
  static unsigned HostReports;
  HostReports = 0;
  compat::getExecutionEngine(*I)->getExecutionSession().setErrorReporter(
      [](llvm::Error E) {
        ++HostReports;
        llvm::consumeError(std::move(E));
      });
#endif

  // Pass the interpreter as the host created it: a clang::Interpreter, not
  // CppInterOp's wrapper around one. This also sets SkipShutDown, file-static
  // in CppInterOp, for the rest of this binary.
  ASSERT_TRUE(Cpp::UseExternalInterpreter(I.get()).ok());
  EXPECT_NE(Diag.getClient(), &Host);
  Cpp::InterpRef Registered = Cpp::GetInterpreter();
  ASSERT_TRUE(Registered);
  EXPECT_TRUE(
      Cpp::Declare("namespace ext { int answer() { return 42; } }").ok());
  Cpp::DeclRef Ext = VALUE_OF(Cpp::GetNamed("ext"));
  ASSERT_TRUE(Ext);
  EXPECT_TRUE(Cpp::GetNamed("answer", Ext).ok());
  EXPECT_TRUE(Cpp::Process("int ext_x = ext::answer();").ok());
  EXPECT_TRUE(Cpp::ActivateInterpreter(I.get()).ok());

  // Unregistering leaves the interpreter, what it compiled and its consumer
  // to the host.
  EXPECT_TRUE(Cpp::DeleteInterpreter(I.get()).ok());
  EXPECT_FALSE(Cpp::GetInterpreter());
  EXPECT_FALSE(llvm::errorToBool(I->ParseAndExecute("ext_x = ext::answer();")));
#ifndef __EMSCRIPTEN__
  // A symbol that code which runs does not find goes to the host's reporter,
  // and the call fails with a SystemError, not a LinkError. Last: the input
  // that fails to link stays, and fails what the host runs after it.
  ASSERT_TRUE(Cpp::UseExternalInterpreter(I.get()).ok());
  EXPECT_TRUE(Cpp::Declare("int ext_undefined();").ok());
  auto Missing = Cpp::InstantiateTemplateFunctionFromString("ext_undefined()");
  EXPECT_TRUE(Missing.getAs<Cpp::SystemError>()) << Missing.message();
  EXPECT_GT(HostReports, 0U);
  EXPECT_TRUE(Cpp::DeleteInterpreter(I.get()).ok());
  // The host's reporter stays after DeleteInterpreter.
  const unsigned ReportsBefore = HostReports;
  EXPECT_TRUE(llvm::errorToBool(I->ParseAndExecute("ext_undefined();")));
  EXPECT_GT(HostReports, ReportsBefore);
#endif
  EXPECT_EQ(Diag.getClient(), &Host);
  EXPECT_TRUE(llvm::errorToBool(I->ParseAndExecute("int err = ;")));
  EXPECT_GT(Host.Errors, 0U);

  if (PrevOwned)
    Diag.setClient(PrevOwned.release(), /*ShouldOwnClient=*/true);
  else
    Diag.setClient(Prev, /*ShouldOwnClient=*/false);
  // See Interpreter_ExternalInterpreter for why I is not destroyed.
  llvm::BuryPointer(std::move(I));
}
#endif // !CPPINTEROP_USE_CLING

// Verify the basic crash banner and Active Interpreter reporting
#ifdef GTEST_HAS_DEATH_TEST
TYPED_TEST(CPPINTEROP_TEST_MODE, SignalHandler_BasicBanner) {
  // Ensure a clean registry for each JIT configuration

  // FIXME: Uncomment after resolving compiler-research/CppInterOp#887

  // while (Cpp::GetInterpreter())
  //   Cpp::DeleteInterpreter(/*I=*/nullptr);

  // EXPECT_FALSE(Cpp::GetInterpreter()) << "Failed to delete all interpreters";

  // // Create an interpreter (this calls RegisterInterpreter internally)
  // InterpRef I = TestFixture::CreateInterpreter();
  // ASSERT_NE(I, nullptr);

  // We expect the banner to appear in stderr when the process dies
  std::string ExpectedMsg = "CppInterOp CRASH DETECTED";
#ifdef _WIN32
  // FIXME: Windows says 'Actual msg:' without maybe capturing the message.
  ExpectedMsg = "";
#endif //_WIN32

  EXPECT_DEATH(
      {
        // Trigger a synchronous signal
        raise(SIGABRT);
      },
      ExpectedMsg);
}
#endif // GTEST_HAS_DEATH_TEST

// Verify that the handler correctly lists multiple interpreters
#ifdef GTEST_HAS_DEATH_TEST
TYPED_TEST(CPPINTEROP_TEST_MODE, SignalHandler_MultipleInterpreters) {
  ASSERT_TRUE(TestFixture::CreateInterpreter());
  ASSERT_TRUE(TestFixture::CreateInterpreter());

  // The handler iterates through the deque and prints the pointers

  // We check for the "Active Interpreters:" header and the list format
  std::string ExpectedMsg = "Active Interpreters:.*- 0x";
#ifdef _WIN32
  // FIXME: Windows says 'Actual msg:' without maybe capturing the message.
  ExpectedMsg = "";
#endif //_WIN32

  EXPECT_DEATH({ raise(SIGSEGV); }, ExpectedMsg);
}
#endif // GTEST_HAS_DEATH_TEST

#ifndef __EMSCRIPTEN__
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_WrapperCacheIsPerInterpreter) {
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";

  // Create first interpreter: add(a,b) returns a + b.
  auto I1 = TestFixture::CreateInterpreter();
  ASSERT_TRUE(I1);
  EXPECT_TRUE(Cpp::ActivateInterpreter(I1).ok());
  ASSERT_TRUE(Cpp::Declare("int add(int a, int b) { return a + b; }").ok());
  auto AddDecl1 = VALUE_OF(Cpp::GetNamed("add"));
  ASSERT_TRUE(AddDecl1);

  ASSERT_TRUE(Cpp::Declare("#include <new>").ok()); // Needed by JitCall
  auto JC1 = VALUE_OF(Cpp::MakeFunctionCallable(Cpp::FuncRef{AddDecl1.data}));
  ASSERT_TRUE(JC1.isValid());

  int a1 = 3, b1 = 4, r1 = 0;
  void* args1[] = {&a1, &b1};
  JC1.Invoke(&r1, {args1, 2});
  EXPECT_EQ(r1, 7);

  // Create second interpreter: add(a,b) returns a * b.
  auto I2 = TestFixture::CreateInterpreter();
  ASSERT_TRUE(I2);
  EXPECT_TRUE(Cpp::ActivateInterpreter(I2).ok());
  ASSERT_TRUE(Cpp::Declare("int add(int a, int b) { return a * b; }").ok());
  auto AddDecl2 = VALUE_OF(Cpp::GetNamed("add"));
  ASSERT_TRUE(AddDecl2);

  ASSERT_TRUE(Cpp::Declare("#include <new>").ok()); // Needed by JitCall
  auto JC2 = VALUE_OF(Cpp::MakeFunctionCallable(Cpp::FuncRef{AddDecl2.data}));
  ASSERT_TRUE(JC2.isValid());

  // Delete the first interpreter.
  EXPECT_TRUE(Cpp::DeleteInterpreter(I1).ok());

  // The second interpreter's wrapper must still work and must use its own
  // implementation (multiply), not a stale cache entry from deleted I1.
  int a2 = 3, b2 = 4, r2 = 0;
  void* args2[] = {&a2, &b2};
  JC2.Invoke(&r2, {args2, 2});
  EXPECT_EQ(r2, 12) << "Wrapper should use I2's implementation (multiply), "
                       "not a stale cache from deleted I1";
}

// MakeFunctionCallable instantiates the body in the interpreter it is given,
// not in the one that is active.
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_WrapperOfAnInactiveInterpreter) {
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "A JitCall calls its wrapper in this process, not in the "
                    "executor";
  // The wrapper returns through placement new, which <new> declares.
  auto I1 = TestFixture::CreateInterpreter({"-include", "new"});
  ASSERT_TRUE(I1);
  ASSERT_TRUE(
      Cpp::Declare("template <class T> T twice(T x) { return 2 * x; }").ok());
  std::vector<Cpp::FuncRef> Twice;
  Cpp::GetClassTemplatedMethods("twice", Cpp::GetGlobalScope(), Twice);
  ASSERT_EQ(Twice.size(), 1U);
  std::vector<Cpp::TemplateArgInfo> Int = {VALUE_OF(Cpp::GetType("int")).data};
  Cpp::DeclRef Spec = VALUE_OF(Cpp::InstantiateTemplate(
      Cpp::DeclRef(Twice[0].data), Int, /*instantiate_body=*/false));

  auto I2 = TestFixture::CreateInterpreter();
  ASSERT_TRUE(I2);
  ASSERT_EQ(Cpp::GetInterpreter().data, I2.data);
  Cpp::JitCall JC =
      VALUE_OF(Cpp::MakeFunctionCallable(I1, Cpp::FuncRef{Spec.data}));
  int x = 21;
  int r = 0;
  void* args[] = {&x};
  JC.Invoke(&r, {args, 1});
  EXPECT_EQ(r, 42);
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_DLMIsPerInterpreter) {
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Test fails for OOP JIT builds";
#ifdef _WIN32
  GTEST_SKIP() << "Disabled on Windows: DLM symbol-table walk crashes "
                  "(RVA 0x0 in export table).";
#endif

#ifdef __APPLE__
  static constexpr const char* kSym = "_ret_zero";
#else
  static constexpr const char* kSym = "ret_zero";
#endif

  std::string BinaryPath =
      llvm::sys::fs::getMainExecutable(/*Argv0=*/nullptr, /*MainAddr=*/nullptr);
  ASSERT_FALSE(BinaryPath.empty());
  llvm::StringRef BinDir = llvm::sys::path::parent_path(BinaryPath);

  // Baseline: what a pristine interpreter (no user-added search path) sees.
  // Every DLM defaults to searching "." (the cwd); when the binary's cwd
  // contains TestSharedLib.so (e.g. under a runfiles-style layout) a fresh
  // interpreter already resolves kSym, and when it doesn't (e.g. cwd is a
  // separate build dir) it resolves nothing. Capturing this makes the test
  // assert about path *leakage*, not about the cwd-dependent default scan.
  auto I0 = TestFixture::CreateInterpreter();
  ASSERT_TRUE(I0);
  EXPECT_TRUE(Cpp::ActivateInterpreter(I0).ok());
  std::string R0 =
      Cpp::SearchLibrariesForSymbol(kSym, /*system_search=*/false).value_or("");
  EXPECT_TRUE(Cpp::DeleteInterpreter(I0).ok());

  auto I1 = TestFixture::CreateInterpreter();
  ASSERT_TRUE(I1);
  EXPECT_TRUE(Cpp::ActivateInterpreter(I1).ok());
  Cpp::AddSearchPath(BinDir.str().c_str());
  // A path that is there is not added again.
  MEASURE_N(AddSearchPath, "AddSearchPath(present)", 50)(BinDir.str().c_str());

  auto R1 = MEASURE_N(SearchLibrariesForSymbol, "SearchLibrariesForSymbol",
                      10)(kSym, /*system_search=*/false);
  EXPECT_TRUE(MEASURE_N(SearchLibrariesForSymbol,
                        "E SearchLibrariesForSymbol(miss)",
                        10)("no_such_bench_sym", /*system_search=*/false)
                  .reason() == Cpp::LookupError::NotFound);
  if (R1.reason() == Cpp::LookupError::NotFound)
    GTEST_SKIP() << "TestSharedLib not found — cannot test DLM isolation";
  ASSERT_TRUE(R1.ok()) << R1.message();

  // A fresh I2 has its own DLM and must NOT inherit the path added on I1.
  // With a single shared DLM, I2 would also see BinDir and so differ from the
  // pristine baseline I0; per-interpreter DLM means I2 behaves like I0.
  auto I2 = TestFixture::CreateInterpreter();
  ASSERT_TRUE(I2);
  EXPECT_TRUE(Cpp::ActivateInterpreter(I2).ok());

  std::string R2 =
      Cpp::SearchLibrariesForSymbol(kSym, /*system_search=*/false).value_or("");
  EXPECT_EQ(R2, R0) << "I2 must behave like a pristine interpreter; the search "
                       "path added on I1 must not leak. I2 found: '"
                    << R2 << "', pristine baseline: '" << R0 << "'";
}
#endif // !EMSCRIPTEN

// An interpreter that cannot start with the arguments is none to return,
// with either backend.
TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_CannotStart) {
  // Clang prints why, "error: ...", which MSBuild would take for an error of
  // the step that runs the tests: captured.
  testing::internal::CaptureStderr();
  // clang-repl refuses the unknown argument before it looks for the target,
  // as LLVM 23 leaks a buffer when it finds no target (fixed in
  // llvm/llvm-project#243830); cling goes on without the argument.
  auto R = Cpp::CreateInterpreter(
      {"--target=cppinterop-nosuch-none", "-Xclang", "-cppinterop-nosuch"});
  const std::string Err = testing::internal::GetCapturedStderr();
  EXPECT_TRUE(R.getAs<Cpp::SystemError>()) << R.message() << Err;
}

// A null string is no code, no name and no path.
MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_NullString) {
  TestFixture::CreateInterpreter();
  std::vector<std::string> Paths;
  const auto Invalid = Cpp::UsageError::InvalidArgument;
  EXPECT_TRUE(MEASURE(Declare, "E Declare(null)")(nullptr).reason() == Invalid);
  EXPECT_TRUE(MEASURE(Process, "E Process(null)")(nullptr).reason() == Invalid);
  EXPECT_TRUE(Cpp::Evaluate(nullptr).reason() == Invalid);
  EXPECT_TRUE(MEASURE(DetectResourceDir, "E DetectResourceDir(null)")(nullptr)
                  .reason() == Invalid);
  EXPECT_TRUE(MEASURE(DetectSystemCompilerIncludePaths,
                      "E DetectSystemCompilerIncludePaths(null)")(
                  bench::out(Paths), nullptr)
                  .reason() == Invalid);
  EXPECT_TRUE(Paths.empty());
  std::vector<std::string> Completions;
  EXPECT_TRUE(MEASURE(CodeComplete,
                      "E CodeComplete(null)")(bench::out(Completions), nullptr)
                  .reason() == Invalid);
  // GpuArgs that do not start with --cuda: refused before an interpreter is
  // made.
  const std::vector<const char*> NoArgs;
  const std::vector<const char*> NotCuda = {"-x"};
  EXPECT_TRUE(MEASURE(CreateInterpreter,
                      "E CreateInterpreter(gpu args)")(NoArgs, NotCuda)
                  .reason() == Invalid);
  EXPECT_TRUE(
      Cpp::GetFunctionAddress(static_cast<const char*>(nullptr)).reason() ==
      Invalid);
  EXPECT_TRUE(MEASURE(InsertOrReplaceJitSymbol,
                      "E InsertOrReplaceJitSymbol(null)")(nullptr, 0)
                  .reason() == Invalid);
  EXPECT_TRUE(Cpp::InstantiateTemplateFunctionFromString(nullptr).reason() ==
              Invalid);
  EXPECT_TRUE(Cpp::LoadLibrary(nullptr, /*lookup=*/true).reason() == Invalid);
  // Nor is an empty one a library, whether looked up or not, on either
  // backend.
  EXPECT_TRUE(Cpp::LoadLibrary("", /*lookup=*/true).reason() == Invalid);
  EXPECT_TRUE(Cpp::LoadLibrary("", /*lookup=*/false).reason() == Invalid);
  EXPECT_TRUE(
      MEASURE(ObjToString, "E ObjToString(null)")(Cpp::Box{}).reason() ==
      Invalid);
  EXPECT_TRUE(Cpp::SearchLibrariesForSymbol(nullptr).reason() == Invalid);
  EXPECT_TRUE(Cpp::LookupLibrary(nullptr).reason() == Invalid);
  EXPECT_TRUE(Cpp::UnloadLibrary(nullptr).reason() == Invalid);
  EXPECT_TRUE(Cpp::Declare("int after_null = 1;").ok());
}

// The calls that no enabled test of CppInterOpTests makes: the debug output's
// (Interpreter_DebugFlag is disabled), and a library's load and unload
// (DynamicLibraryManagerTests is another binary).
MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, Interpreter_MeasuredCalls) {
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "the regions are measured in-process";
  TestFixture::CreateInterpreter({"-std=c++17"});
  EXPECT_FALSE(MEASURE(IsDebugOutputEnabled)());
  MEASURE(EnableDebugOutput)(false);
  EXPECT_FALSE(Cpp::IsDebugOutputEnabled());

#ifdef CPPINTEROP_BENCH_LIBDIR
  Cpp::AddSearchPath(CPPINTEROP_BENCH_LIBDIR);
  EXPECT_NE(VALUE_OF(MEASURE_N(LookupLibrary, "LookupLibrary",
                               50)("libTestSharedLib")),
            "");
  EXPECT_TRUE(MEASURE_N(LookupLibrary, "E LookupLibrary(miss)",
                        50)("libno-such-benchlib")
                  .reason() == Cpp::LookupError::NotFound);
  CPPINTEROP_MEASURE(LoadLibrary, "LoadLibrary", 20) {
    measured.pause();
    (void)Cpp::UnloadLibrary("libTestSharedLib").ok();
    measured.resume();
    bench::got(Cpp::LoadLibrary("libTestSharedLib"));
  }
  EXPECT_TRUE(bench::gotSet());
  EXPECT_TRUE(
      MEASURE_N(LoadLibrary, "LoadLibrary(loaded)", 50)("libTestSharedLib")
          .ok());
  EXPECT_TRUE(
      MEASURE_N(LoadLibrary, "E LoadLibrary(miss)", 50)("libno-such-benchlib")
          .reason() == Cpp::LookupError::NotFound);
  CPPINTEROP_MEASURE(UnloadLibrary, "UnloadLibrary", 20) {
    measured.pause();
    bench::sink(Cpp::LoadLibrary("libTestSharedLib"));
    measured.resume();
    bench::got(Cpp::UnloadLibrary("libTestSharedLib"));
  }
  EXPECT_TRUE(bench::gotSet());
  EXPECT_FALSE(MEASURE_N(UnloadLibrary, "E UnloadLibrary(miss)",
                         50)("libno-such-benchlib")
                   .ok());
#endif
}

//===- ErrorTest.cpp - What the functions that can fail return --*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// One test for each kind of error of CppInterOp/Error.h, then one for each
// reason of an OverloadError. The parts between the [markers] are the examples
// in docs/ErrorHandling.rst.
//
//===----------------------------------------------------------------------===//

#include "Utils.h"

#include "../../lib/CppInterOp/Compatibility.h"
#include "../../lib/CppInterOp/Unwrap.h"

#include "CppInterOp/CppInterOp.h"
#include "CppInterOp/CppInterOpTypes.h"
#include "CppInterOp/Error.h"

#include "clang/Basic/Diagnostic.h"
#include "clang/Frontend/CompilerInstance.h"

#include "llvm/ExecutionEngine/Orc/Core.h"
#include "llvm/ExecutionEngine/Orc/LLJIT.h"
#include "llvm/Support/Error.h"

#include "gtest/gtest.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// The kinds and reasons of CppInterOp.td are those of Error.h: this does not
// compile otherwise. CMake generates the file and builds this one with
// -Werror=switch (not with MSVC); Bazel does not generate it.
#ifdef CPPINTEROP_HAVE_ERROR_KINDS_CHECK
#include "ErrorKindsCheck.inc"
#endif

// No larger than what LLVM returns for the same; a Result<void, Error> has a
// flag next to its error with the checks.
static_assert(sizeof(Cpp::Error) == sizeof(void*),
              "Error must be a single pointer");
static_assert(sizeof(Cpp::Result<void>) <= sizeof(llvm::Error) * 2,
              "Result<void> should not exceed two llvm::Error");
static_assert(sizeof(Cpp::Result<void, Cpp::Error>) <= sizeof(llvm::Error) * 2,
              "Result<void, Error> should not exceed two llvm::Error");
static_assert(sizeof(Cpp::Result<Cpp::DeclRef, Cpp::Error>) <=
                  sizeof(llvm::Expected<void*>),
              "Result<DeclRef, Error> must not exceed llvm::Expected<void*>");
static_assert(sizeof(Cpp::Result<Cpp::DeclRef>) <=
                  sizeof(llvm::Expected<void*>),
              "Result<DeclRef> must not exceed llvm::Expected<void*>");
static_assert(sizeof(Cpp::Result<int>) <= sizeof(llvm::Expected<int>),
              "Result<int> must not exceed llvm::Expected<int>");

// The interpreter of the ErrorKinds tests, and the type int. A low depth, as
// the stack of WebAssembly does not reach Clang's 1024.
#define ERROR_KINDS_SETUP()                                                    \
  ASSERT_TRUE(                                                                 \
      TestFixture::CreateInterpreter({"-std=c++20", "-ftemplate-depth=64"}));  \
  void* Int = Cpp::GetType("int").data;                                        \
  (void)Int

/// The first function template with that name in the global scope.
static Cpp::DeclRef Template(const char* Name) {
  std::vector<Cpp::FuncRef> Found;
  Cpp::GetClassTemplatedMethods(Name, Cpp::GetGlobalScope(), Found);
  EXPECT_FALSE(Found.empty()) << Name;
  return Found.empty() ? Cpp::DeclRef(nullptr) : Cpp::DeclRef(Found[0].data);
}

namespace {
/// Captures stderr until take(), or the end of the scope: an ASSERT that
/// returns early must not leave the capture on, which the next test's
/// capture would abort on.
class StderrCapture {
  bool Taken = false;

public:
  StderrCapture() { testing::internal::CaptureStderr(); }
  StderrCapture(const StderrCapture&) = delete;
  StderrCapture& operator=(const StderrCapture&) = delete;
  StderrCapture(StderrCapture&&) = delete;
  StderrCapture& operator=(StderrCapture&&) = delete;
  ~StderrCapture() {
    if (!Taken)
      (void)testing::internal::GetCapturedStderr();
  }
  std::string take() {
    Taken = true;
    return testing::internal::GetCapturedStderr();
  }
};
} // namespace

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Lookup) {
  ERROR_KINDS_SETUP();
  ASSERT_EQ(Cpp::Declare("struct U { union { int in_union; }; };"), 0);
  // A member of an anonymous union is not a field of the class.
  EXPECT_TRUE(Cpp::LookupDatamember("in_union", Cpp::GetNamed("U")).reason() ==
              Cpp::LookupError::WrongKind);
  ASSERT_EQ(Cpp::Declare("struct S { int x; int f(); };"), 0);
  Cpp::DeclRef S = Cpp::GetNamed("S");
  // [lookup]
  // struct S { int x; int f(); };
  EXPECT_TRUE(Cpp::LookupDatamember("x", S).ok());
  EXPECT_TRUE(Cpp::LookupDatamember("nope", S).reason() ==
              Cpp::LookupError::NotFound);
  // [lookup]
  // A typedef names its class.
  ASSERT_EQ(Cpp::Declare("typedef S TS;"), 0);
  EXPECT_EQ(VALUE_OF(Cpp::LookupDatamember("x", Cpp::GetNamed("TS"))),
            VALUE_OF(Cpp::LookupDatamember("x", S)));
  // Not its bases: the lookup is one for a redeclaration.
  ASSERT_EQ(Cpp::Declare("struct D : S {};"), 0);
  EXPECT_TRUE(Cpp::LookupDatamember("x", Cpp::GetNamed("D")).reason() ==
              Cpp::LookupError::NotFound);
  ASSERT_EQ(Cpp::Declare("namespace NA { int v; } namespace NB { int v; }"
                         "using namespace NA; using namespace NB;"),
            0);
  StderrCapture Stderr;
  auto Amb = Cpp::LookupDatamember("v", nullptr);
  EXPECT_EQ(Stderr.take(), "");
  EXPECT_TRUE(Amb.reason() == Cpp::LookupError::Ambiguous) << Amb.message();
  EXPECT_EQ(Cpp::Declare("int after_ambiguous;"), 0);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_LookupOfKind) {
  ERROR_KINDS_SETUP();
  ASSERT_EQ(Cpp::Declare("struct S { void method(); void method(int); };"), 0);
  Cpp::DeclRef S = Cpp::GetNamed("S");
  // [lookup-kind]
  // struct S { void method(); void method(int); };
  EXPECT_TRUE(Cpp::LookupDatamember("method", S).reason() ==
              Cpp::LookupError::WrongKind);
  // [lookup-kind]
  // An unresolved using-declaration, in the pattern of a class template,
  // names no declaration yet.
  ASSERT_EQ(Cpp::Declare("template <class T> struct DU : T { using T::x; };"),
            0);
  Cpp::DeclRef DU = Cpp::GetTemplatedDecl(Cpp::GetNamed("DU"));
  ASSERT_TRUE(DU);
  EXPECT_TRUE(Cpp::LookupDatamember("x", DU).reason() ==
              Cpp::LookupError::WrongKind);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Compile) {
  ERROR_KINDS_SETUP();
  ASSERT_EQ(Cpp::Declare("template <class T> T twice(T x) { return x + x; }"
                         "int plain_variable = 1;"),
            0);
  StderrCapture Stderr;
  // [compile]
  auto R = Cpp::InstantiateTemplateFunctionFromString("twice<nope>");
  const auto* E = R.getAs<Cpp::CompileError>();
  ASSERT_TRUE(E);
  ASSERT_EQ(E->Diagnostics.size(), 1U);
  EXPECT_STREQ(E->Diagnostics.at(0)->Message,
               "use of undeclared identifier 'nope'");
  // [compile]
  EXPECT_EQ(Stderr.take(), "");
  EXPECT_NE(R.message().find("error: use of undeclared identifier 'nope'"),
            std::string::npos)
      << R.message();
  EXPECT_TRUE(
      Cpp::InstantiateTemplateFunctionFromString("plain_variable").reason() ==
      Cpp::UsageError::InvalidArgument);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Instantiation) {
  ERROR_KINDS_SETUP();
  ASSERT_EQ(
      Cpp::Declare("template <class T> struct Bad { typename T::type x; };"
                   "template <class T> struct Fwd;"
                   "template <class T> requires (sizeof(T) > 100) struct "
                   "Large {};"),
      0);
  StderrCapture Stderr;
  // [instantiation]
  // template <class T> struct Bad { typename T::type x; };
  // void* Int = Cpp::GetType("int").data;
  auto R = Cpp::InstantiateTemplate(Cpp::GetNamed("Bad"), {Int});
  const auto* E = R.getAs<Cpp::InstantiationError>();
  ASSERT_TRUE(E);
  ASSERT_GE(E->Diagnostics.size(), 1U);
  EXPECT_EQ(Cpp::GetCompleteName(E->Specialization), "Bad<int>");
  EXPECT_NE(std::string(E->Diagnostics.at(0)->Message).find("no members"),
            std::string::npos);
  // [instantiation]
  EXPECT_EQ(Stderr.take(), "");
  StderrCapture Later;
  // The function of the API that returned it; a reason has no box for it.
  EXPECT_STREQ(R.error().producer(), "InstantiateTemplate");
  auto Null = Cpp::InsertOrReplaceJitSymbol(nullptr, 0);
  ASSERT_FALSE(Null.ok());
  EXPECT_FALSE(Null.error().producer());

  // Clang reports it once; then it is an error without diagnostics, and other
  // inputs still work. cling undoes the input that failed, so it instantiates
  // and reports again.
  auto Again = Cpp::InstantiateTemplate(Cpp::GetNamed("Bad"), {Int});
  ASSERT_TRUE(Again.getAs<Cpp::InstantiationError>()) << Again.message();
#ifndef CPPINTEROP_USE_CLING
  EXPECT_EQ(Again.getAs<Cpp::InstantiationError>()->Specialization,
            E->Specialization);
  EXPECT_EQ(Again.message(), "the template does not instantiate");
#endif
  EXPECT_EQ(Cpp::Declare("int after;"), 0);

  // A class without a definition is not an error: the specialization is
  // incomplete.
  Cpp::DeclRef Fwd =
      VALUE_OF(Cpp::InstantiateTemplate(Cpp::GetNamed("Fwd"), {Int}));
  ASSERT_TRUE(Fwd);
  EXPECT_EQ(Cpp::GetQualifiedCompleteName(Fwd), "Fwd<int>");
  EXPECT_FALSE(Cpp::IsComplete(Fwd));

  // Rejected arguments have no specialization.
  auto Large = Cpp::InstantiateTemplate(Cpp::GetNamed("Large"), {Int});
  ASSERT_TRUE(Large.getAs<Cpp::InstantiationError>());
  EXPECT_FALSE(Large.getAs<Cpp::InstantiationError>()->Specialization);
  // Not even the notes of an error that a call drops, such as one that the
  // end of the input of cling reports again.
  EXPECT_EQ(Later.take(), "");
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_InstantiationOfBody) {
  ERROR_KINDS_SETUP();
  ASSERT_EQ(
      Cpp::Declare("template <class T> int member(T t) { return t.nope(); }"),
      0);
  Cpp::DeclRef Member = Template("member");
  StderrCapture Stderr;
  auto WithBody =
      Cpp::InstantiateTemplate(Member, {Int}, /*instantiate_body=*/true);
  EXPECT_TRUE(WithBody.getAs<Cpp::InstantiationError>()) << WithBody.message();
  // A function whose body does not compile is invalid: also without the body.
  auto Without = Cpp::InstantiateTemplate(Member, {Int});
  EXPECT_TRUE(Without.getAs<Cpp::InstantiationError>()) << Without.message();
  // Also a body that Clang recovers from, whose function Clang leaves valid.
  ASSERT_EQ(Cpp::Declare("template <class T> int rec(T t) { T* p = t; "
                         "return 0; }"),
            0);
  Cpp::DeclRef Rec = Template("rec");
  auto First = Cpp::InstantiateTemplate(Rec, {Int}, /*instantiate_body=*/true);
  EXPECT_TRUE(First.getAs<Cpp::InstantiationError>()) << First.message();
  // Again: Clang left the function valid; the first call made it invalid, so
  // the second does not take it for one that instantiated.
  auto Second = Cpp::InstantiateTemplate(Rec, {Int}, /*instantiate_body=*/true);
  EXPECT_TRUE(Second.getAs<Cpp::InstantiationError>()) << Second.message();
  // Without the body there is a function.
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(Member, {Cpp::GetType("double").data}).ok());
  EXPECT_EQ(Stderr.take(), "");
}

// What Clang instantiates when the transaction of the call ends, such as the
// static data member that a default argument uses, is part of the call.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_InstantiationWhileDeducing) {
  ERROR_KINDS_SETUP();
  ASSERT_EQ(
      Cpp::Declare(
          "template <int N> struct Deep { static constexpr int v = "
          "Deep<N + 1>::v; };"
          "template <class T, int N = Deep<sizeof(T)>::v> int too_deep(T);"),
      0);
  StderrCapture Stderr;
  auto R = Cpp::InstantiateTemplate(Template("too_deep"), {Int});
  EXPECT_EQ(Stderr.take(), "");
  const auto* E = R.getAs<Cpp::InstantiationError>();
  ASSERT_TRUE(E) << R.message();
  EXPECT_NE(R.message().find("maximum depth"), std::string::npos)
      << R.message();
}

// Arguments that a variable template rejects have no specialization.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_InstantiationOfVariable) {
  ERROR_KINDS_SETUP();
  ASSERT_EQ(Cpp::Declare("template <class T, int N> int vt = N;"), 0);
  StderrCapture Stderr;
  auto R = Cpp::InstantiateTemplate(Cpp::GetNamed("vt"), {Int});
  EXPECT_EQ(Stderr.take(), "");
  const auto* E = R.getAs<Cpp::InstantiationError>();
  ASSERT_TRUE(E) << R.message();
  EXPECT_FALSE(E->Specialization);
  EXPECT_NE(R.message().find("too few template arguments"), std::string::npos)
      << R.message();
}

// An error in a class that a default argument instantiates is not a failure of
// deduction.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_InstantiationInDeduction) {
  ERROR_KINDS_SETUP();
  ASSERT_EQ(Cpp::Declare("template <class T> struct Hard { typename T::type x; "
                         "  using type = int; };"
                         "template <class T, class = typename Hard<T>::type> "
                         "int hard(T);"),
            0);
  StderrCapture Stderr;
  auto R = Cpp::InstantiateTemplate(Template("hard"), {Int});
  EXPECT_EQ(Stderr.take(), "");
  EXPECT_TRUE(R.getAs<Cpp::InstantiationError>()) << R.message();
  EXPECT_NE(R.message().find("Hard<int>"), std::string::npos) << R.message();
}

// The warnings of a template that instantiates are printed.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_InstantiationWarnings) {
  ERROR_KINDS_SETUP();
  ASSERT_EQ(
      Cpp::Declare("template <class T> T past() { T a[2] = {}; return a[2]; }"),
      0);
  clang::DiagnosticsEngine& Diags =
      Cpp::unwrap<compat::Interpreter>(Cpp::GetInterpreter())
          ->getCI()
          ->getDiagnostics();
  const unsigned Warnings = Diags.getNumWarnings();
  StderrCapture Stderr;
  EXPECT_TRUE(Cpp::InstantiateTemplate(Template("past"), {Int},
                                       /*instantiate_body=*/true)
                  .ok());
  const std::string Err = Stderr.take();
  EXPECT_NE(Err.find("past the end"), std::string::npos) << Err;
  // Reported again after the call, but counted once. cling resets the counts
  // after each input.
#ifndef CPPINTEROP_USE_CLING
  EXPECT_EQ(Diags.getNumWarnings(), Warnings + 1);
#else
  (void)Warnings;
#endif
}

// Death tests that need an interpreter do not run on Windows, as those of
// InterpreterTest.cpp, where the child "seems to fail to die"; those without
// one do (unittests/Result).
#if CPPINTEROP_ENABLE_ABI_BREAKING_CHECKS && GTEST_HAS_DEATH_TEST &&           \
    !defined(_WIN32)
// An error that nobody looks at aborts, also one that the function looked at
// before it returned it. The threadsafe style runs the test again in a child,
// which dies; the style is put back for later tests.
TEST(ErrorKindsDeathTest, UncheckedAborts) {
  struct StyleSaver {
    std::string Saved = ::testing::FLAGS_gtest_death_test_style;
    StyleSaver() { ::testing::FLAGS_gtest_death_test_style = "threadsafe"; }
    StyleSaver(const StyleSaver&) = delete;
    StyleSaver& operator=(const StyleSaver&) = delete;
    StyleSaver(StyleSaver&&) = delete;
    StyleSaver& operator=(StyleSaver&&) = delete;
    ~StyleSaver() { ::testing::FLAGS_gtest_death_test_style = Saved; }
  } Style;
  // Not GetInterpreterArgs: a plain TEST has no mode of its own.
  Cpp::InterpRef I = Cpp::CreateInterpreter({"-std=c++20"});
  ASSERT_TRUE(I);
  void* Int = Cpp::GetType("int").data;
  ASSERT_EQ(Cpp::Declare("template <class T, class U> T unchecked(T, U);"), 0);
  Cpp::DeclRef Tmpl = Template("unchecked");
  EXPECT_DEATH(
      { (void)Cpp::InstantiateTemplate(Tmpl, {Int}); },
      "destroyed without a check");
  EXPECT_TRUE(Cpp::DeleteInterpreter(I));
}
#endif

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Deduction) {
  ERROR_KINDS_SETUP();
  ASSERT_EQ(Cpp::Declare("template <class T, class U> T two(T, U);"), 0);
  // [deduction]
  // template <class T, class U> T two(T, U);
  auto R = Cpp::InstantiateTemplate(Template("two"), {Int});
  const auto* E = R.getAs<Cpp::DeductionError>();
  ASSERT_TRUE(E);
  EXPECT_EQ(E->Why, Cpp::DeductionError::Incomplete);
  EXPECT_STREQ(E->ParamName, "U");
  // [deduction]
}

// Not on Emscripten, where InsertOrReplaceJitSymbol is unsupported and a link
// failure is a SystemError (see LinkError).
#ifndef __EMSCRIPTEN__
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Link) {
  ERROR_KINDS_SETUP();
  StderrCapture Stderr;
  // [link]
  auto R = Cpp::InsertOrReplaceJitSymbol("cppinterop_no_such_symbol", 1);
  const auto* E = R.getAs<Cpp::LinkError>();
  ASSERT_TRUE(E);
  EXPECT_EQ(E->Why, Cpp::LinkError::Undefined);
  ASSERT_EQ(E->Symbols.size(), 1U);
  EXPECT_EQ(*E->Symbols.at(0), std::string("cppinterop_no_such_symbol"));
  // [link]
  EXPECT_EQ(R.message(), "undefined symbol: cppinterop_no_such_symbol");
  // Also with a null address: a symbol that is not there is not defined.
  EXPECT_TRUE(
      Cpp::InsertOrReplaceJitSymbol("cppinterop_no_such_symbol", 0).reason() ==
      Cpp::LinkError::Undefined);
  // A C++ name: the user-label prefix of the target is taken off once, which
  // only a target with a prefix, such as Mach-O, tells apart.
  auto Mangled =
      Cpp::InsertOrReplaceJitSymbol("_Z24cppinterop_no_such_funcv", 1);
  const auto* M = Mangled.getAs<Cpp::LinkError>();
  ASSERT_TRUE(M) << Mangled.message();
  ASSERT_EQ(M->Symbols.size(), 1U);
  EXPECT_EQ(*M->Symbols.at(0), std::string("_Z24cppinterop_no_such_funcv"));
  // A symbol that code which the JIT compiled defines is not one to replace.
  ASSERT_EQ(Cpp::Process("extern \"C\" int cppinterop_jit_defined() "
                         "{ return 1; } int cppinterop_jit_use = "
                         "cppinterop_jit_defined();"),
            0);
  EXPECT_TRUE(
      Cpp::InsertOrReplaceJitSymbol("cppinterop_jit_defined", 1).reason() ==
      Cpp::LinkError::Undefined);
  // With a null address it is defined again where the process's symbols are,
  // which the code that the JIT compiled does not see.
  auto JitNull = Cpp::InsertOrReplaceJitSymbol("cppinterop_jit_defined", 0);
  EXPECT_TRUE(JitNull.ok()) << JitNull.message();
  EXPECT_EQ(Stderr.take(), "");
// Not on Windows, whose UCRT defines printf inline in its headers: the JIT
// need not have a symbol printf to define twice.
#ifndef _WIN32
  // Address 0 defines the symbol again instead of replacing it.
  StderrCapture Stderr2;
  auto Twice = Cpp::InsertOrReplaceJitSymbol("printf", 0);
  EXPECT_EQ(Stderr2.take(), "");
  EXPECT_TRUE(Twice.reason() == Cpp::LinkError::Duplicate) << Twice.message();
  EXPECT_EQ(Twice.message(), "duplicate symbol: printf");
#endif
}
#endif

// Not on Emscripten (see Link), nor with cling, whose JIT session keeps its
// own reporter: InstallSessionReporter() is for clang-repl.
#if !defined(__EMSCRIPTEN__) && !defined(CPPINTEROP_USE_CLING)
// What the JIT cannot link is a LinkError also where the session, not the call,
// reports it, as out of process, where the executor's dlupdate links the input
// and returns only that it failed. Out of process this runs on Mach-O hosts
// only: FailedLinkMayHang skips it on ELF, where LinkDlupdateFailed covers the
// branch in process.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_LinkWhileRunning) {
  if (TestFixture::FailedLinkMayHang())
    GTEST_SKIP() << TestFixture::FailedLinkMayHangReason;
  ERROR_KINDS_SETUP();
  ASSERT_EQ(Cpp::Declare("int undefined_g();"), 0);
  StderrCapture Stderr;
  auto R = Cpp::InstantiateTemplateFunctionFromString("undefined_g()");
  EXPECT_EQ(Stderr.take(), "");
  const auto* E = R.getAs<Cpp::LinkError>();
  ASSERT_TRUE(E) << R.message();
  EXPECT_EQ(E->Why, Cpp::LinkError::Undefined);

  // The warnings of code that compiles but does not link are printed.
  StderrCapture Stderr2;
  auto W =
      Cpp::InstantiateTemplateFunctionFromString("undefined_g() + (1 << 40)");
  EXPECT_NE(Stderr2.take().find("shift count"), std::string::npos);
  EXPECT_TRUE(W.getAs<Cpp::LinkError>()) << W.message();
}
#endif

// Not on Emscripten, whose libraries are files that it preloads, see
// DynamicLibraryManager_BasicSymbolLookup.
#ifndef __EMSCRIPTEN__
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_LoadLibrary) {
  ERROR_KINDS_SETUP();
  // [load]
  auto R = Cpp::LoadLibrary("no-such-cppinterop-lib");
  EXPECT_TRUE(R.reason() == Cpp::LookupError::NotFound);
  // [load]
  // A file that is not a library: see DynamicLibraryManager_LoadFailureReason.
}
#endif

// Deleting an interpreter between two others leaves each of them reporting
// to its own capture. Also out of process, where an executor inherits no
// descriptor of an earlier one (CustomizeFork in Compatibility.h), so
// deleting the middle one does not wait on the last one's executor.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_DeleteMiddleInterpreter) {
  ERROR_KINDS_SETUP();
  Cpp::InterpRef First = Cpp::GetInterpreter();
  Cpp::InterpRef Middle = TestFixture::CreateInterpreter();
  Cpp::InterpRef Last = TestFixture::CreateInterpreter();
  ASSERT_TRUE(Middle && Last);
  EXPECT_TRUE(Cpp::DeleteInterpreter(Middle));
  for (Cpp::InterpRef I : {Last, First}) {
    ASSERT_TRUE(Cpp::ActivateInterpreter(I));
    StderrCapture Stderr;
    auto R = Cpp::InstantiateTemplateFunctionFromString("no_such_function()");
    EXPECT_EQ(Stderr.take(), "");
    const auto* E = R.getAs<Cpp::CompileError>();
    ASSERT_TRUE(E) << R.message();
    EXPECT_NE(R.message().find("no_such_function"), std::string::npos)
        << R.message();
  }
  EXPECT_TRUE(Cpp::DeleteInterpreter(Last));
}

// As LinkWhileRunning.
#if !defined(__EMSCRIPTEN__) && !defined(CPPINTEROP_USE_CLING)
// Each function that an input calls is linked on its own; what they miss is
// one error.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_LinkErrorsOfOneInput) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "Out of process, ORC links the two functions on its own "
                    "threads: only the failure that the call waits for is "
                    "reported before the call returns; the other comes later "
                    "and is printed";
  ERROR_KINDS_SETUP();
  ASSERT_EQ(
      Cpp::Declare(
          "extern \"C\" int undefined_a(); extern \"C\" int undefined_b();"),
      0);
  ASSERT_EQ(Cpp::Declare("int calls_a() { return undefined_a(); }"), 0);
  ASSERT_EQ(Cpp::Declare("int calls_b() { return undefined_b(); }"), 0);
  StderrCapture Stderr;
  auto R = Cpp::InstantiateTemplateFunctionFromString("calls_a() + calls_b()");
  EXPECT_EQ(Stderr.take(), "");
  const auto* E = R.getAs<Cpp::LinkError>();
  ASSERT_TRUE(E) << R.message();
  EXPECT_EQ(E->Why, Cpp::LinkError::Undefined);
  std::set<std::string> Symbols;
  for (const char* const* S : E->Symbols)
    Symbols.insert(*S);
  // In the order in which the JIT links them, which may vary.
  EXPECT_EQ(Symbols, (std::set<std::string>{"undefined_a", "undefined_b"}))
      << R.message();
}
#endif

// The tests below run code that calls a function of the test, which
// InsertOrReplaceJitSymbol puts in place of a function that the code declares.
// InsertOrReplaceJitSymbol is unsupported on Emscripten, and
// Jit_InsertOrReplaceJitSymbol, the test of that, is skipped on Windows, where
// it does not work yet.
#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
static Cpp::DeclRef PastTemplate;
static void* PastArg = nullptr;
static bool HookInstantiated = false;
// Runs inside the input of InstantiateTemplateFunctionFromString.
static int InstantiateFromJit() {
  auto R = Cpp::InstantiateTemplate(PastTemplate, {PastArg},
                                    /*instantiate_body=*/true);
  HookInstantiated = R.ok();
  return 0;
}

// Code that a call runs may call CppInterOp again. What the inner call does not
// take, such as its warnings, goes to the outer one, which reports them in
// order at its end.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_NestedCapture) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "The executor cannot call a function of the test";
  ERROR_KINDS_SETUP();
  ASSERT_EQ(
      Cpp::Declare("template <class T> T past() { T a[2] = {}; return a[2]; }"
                   "extern \"C\" int rand();"),
      0);
  PastTemplate = Template("past");
  PastArg = Int;
  HookInstantiated = false; // also when the test repeats
  ASSERT_TRUE(
      Cpp::InsertOrReplaceJitSymbol(
          "rand", static_cast<uint64_t>(TestUtils::BitCastFn<std::uintptr_t>(
                      &InstantiateFromJit)))
          .ok());
  StderrCapture Stderr;
  auto R = Cpp::InstantiateTemplateFunctionFromString("rand() + (1 << 40)");
  const std::string Err = Stderr.take();
  EXPECT_TRUE(HookInstantiated);
  // The value of the input is not a function.
  EXPECT_TRUE(R.reason() == Cpp::UsageError::InvalidArgument) << R.message();
  const size_t Shift = Err.find("shift count");
  const size_t Past = Err.find("past the end");
  ASSERT_NE(Shift, std::string::npos) << Err;
  ASSERT_NE(Past, std::string::npos) << Err;
  EXPECT_LT(Shift, Past) << Err;
  EXPECT_EQ(Err.find("past the end", Past + 1), std::string::npos) << Err;
}

static Cpp::InterpRef OuterInterp, InnerInterp;
static bool DeclaredInInner = false;
static bool OuterDeleted = true;
// Runs inside the input of InstantiateTemplateFunctionFromString on
// OuterInterp, and calls into InnerInterp.
static int InstantiateInAnotherInterpreter() {
  Cpp::ActivateInterpreter(InnerInterp);
  auto R = Cpp::InstantiateTemplate(PastTemplate, {PastArg},
                                    /*instantiate_body=*/true);
  HookInstantiated = R.ok();
  DeclaredInInner = Cpp::Declare("#warning nest_w") == 0;
  OuterDeleted = Cpp::DeleteInterpreter(OuterInterp);
  Cpp::ActivateInterpreter(OuterInterp);
  return 0;
}

// Code that a call runs may call into another interpreter. The capture of
// that call nests in the outer one, on this thread, but is of another
// interpreter: what it does not take is printed when it ends, not handed to
// the outer capture, and what the other interpreter reports outside a call
// that captures is printed at once. The outer interpreter is still in use.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_NestedCaptureOfAnotherInterpreter) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "The executor cannot call a function of the test";
  ERROR_KINDS_SETUP();
  OuterInterp = Cpp::GetInterpreter();
  ASSERT_EQ(Cpp::Declare("extern \"C\" int rand();"), 0);
  ASSERT_TRUE(
      Cpp::InsertOrReplaceJitSymbol(
          "rand", static_cast<uint64_t>(TestUtils::BitCastFn<std::uintptr_t>(
                      &InstantiateInAnotherInterpreter)))
          .ok());
  InnerInterp = TestFixture::CreateInterpreter({"-std=c++20"});
  ASSERT_TRUE(InnerInterp);
  ASSERT_EQ(
      Cpp::Declare("template <class T> T past() { T a[2] = {}; return a[2]; }"),
      0);
  PastTemplate = Template("past");
  PastArg = Cpp::GetType("int").data;
  ASSERT_TRUE(Cpp::ActivateInterpreter(OuterInterp));
  // Also when the test repeats.
  HookInstantiated = DeclaredInInner = false;
  OuterDeleted = true;
  StderrCapture Stderr;
  auto R = Cpp::InstantiateTemplateFunctionFromString("rand() + (1 << 40)");
  const std::string Err = Stderr.take();
  EXPECT_TRUE(HookInstantiated);
  EXPECT_TRUE(DeclaredInInner);
  EXPECT_FALSE(OuterDeleted);
  // The value of the input is not a function.
  EXPECT_TRUE(R.reason() == Cpp::UsageError::InvalidArgument) << R.message();
  const size_t Past = Err.find("past the end");
  const size_t Warned = Err.find("nest_w");
  const size_t Shift = Err.find("shift count");
  ASSERT_NE(Past, std::string::npos) << Err;
  ASSERT_NE(Warned, std::string::npos) << Err;
  ASSERT_NE(Shift, std::string::npos) << Err;
  EXPECT_LT(Past, Warned) << Err;
  EXPECT_LT(Warned, Shift) << Err;
  EXPECT_EQ(Err.find("past the end", Past + 1), std::string::npos) << Err;
  EXPECT_EQ(Err.find("shift count", Shift + 1), std::string::npos) << Err;
  EXPECT_TRUE(Cpp::DeleteInterpreter(InnerInterp));
}

static bool DeletedFromJit = true;
// Runs inside the input of InstantiateTemplateFunctionFromString, which
// captures what its interpreter reports.
static int DeleteFromJit() {
  DeletedFromJit = Cpp::DeleteInterpreter();
  return 0;
}

// Code that a call runs cannot delete the interpreter of the call: the
// capture of the call refers to it.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_DeleteWhileCapturing) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "The executor cannot call a function of the test";
  ERROR_KINDS_SETUP();
  ASSERT_EQ(Cpp::Declare("extern \"C\" int rand();"), 0);
  Cpp::InterpRef I = Cpp::GetInterpreter();
  DeletedFromJit = true;
  ASSERT_TRUE(
      Cpp::InsertOrReplaceJitSymbol(
          "rand", static_cast<uint64_t>(
                      TestUtils::BitCastFn<std::uintptr_t>(&DeleteFromJit)))
          .ok());
  auto R = Cpp::InstantiateTemplateFunctionFromString("rand()");
  EXPECT_FALSE(DeletedFromJit);
  EXPECT_TRUE(R.reason() == Cpp::UsageError::InvalidArgument) << R.message();
  EXPECT_EQ(Cpp::GetInterpreter().data, I.data);
}

namespace {
/// Counts what reaches it.
class CountingConsumer : public clang::DiagnosticConsumer {
public:
  unsigned* Count;
  explicit CountingConsumer(unsigned* Count) : Count(Count) {}
  void HandleDiagnostic(clang::DiagnosticsEngine::Level Level,
                        const clang::Diagnostic& Info) override {
    clang::DiagnosticConsumer::HandleDiagnostic(Level, Info);
    ++*Count;
  }
};
} // namespace

static unsigned ReachedHost = 0;
// Runs inside the input of InstantiateTemplateFunctionFromString: a host
// replaces the client of the engine, which frees CppInterOp's consumer, then
// tries to delete the interpreter.
static int ReplaceClientFromJit() {
  Cpp::unwrap<compat::Interpreter>(Cpp::GetInterpreter())
      ->getCI()
      ->getDiagnostics()
      .setClient(std::make_unique<CountingConsumer>(&ReachedHost).release(),
                 /*ShouldOwnClient=*/true);
  DeletedFromJit = Cpp::DeleteInterpreter();
  return 0;
}

// A host may replace the consumer of the engine in code that a call runs. The
// capture of the call refers to it no more: what it took before is dropped,
// not reported through the freed consumer. The interpreter is still in use.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_ReplaceConsumerWhileCapturing) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "The executor cannot call a function of the test";
  ERROR_KINDS_SETUP();
  ASSERT_EQ(Cpp::Declare("extern \"C\" int rand();"), 0);
  Cpp::InterpRef I = Cpp::GetInterpreter();
  ReachedHost = 0;
  DeletedFromJit = true;
  ASSERT_TRUE(
      Cpp::InsertOrReplaceJitSymbol(
          "rand", static_cast<uint64_t>(TestUtils::BitCastFn<std::uintptr_t>(
                      &ReplaceClientFromJit)))
          .ok());
  StderrCapture Stderr;
  // The warning is captured before the input runs.
  auto R = Cpp::InstantiateTemplateFunctionFromString("rand() + (1 << 40)");
  EXPECT_EQ(Stderr.take().find("shift count"), std::string::npos);
  EXPECT_TRUE(R.reason() == Cpp::UsageError::InvalidArgument) << R.message();
  EXPECT_EQ(ReachedHost, 0U);
  EXPECT_FALSE(DeletedFromJit);
  EXPECT_EQ(Cpp::GetInterpreter().data, I.data);
  // Later calls report to the host's consumer.
  EXPECT_NE(Cpp::Declare("int replaced = no_such_name;"), 0);
  EXPECT_GT(ReachedHost, 0U);
}

// cling's JIT session keeps its own reporter (see LinkWhileRunning). The
// tests of the reports below share these helpers. LinkReportedWhileCompiling
// needs no InsertOrReplaceJitSymbol, but has not been tried on Windows.
#ifndef CPPINTEROP_USE_CLING
static llvm::orc::LLJIT& TheJit() {
  return *compat::getExecutionEngine(
      *Cpp::unwrap<compat::Interpreter>(Cpp::GetInterpreter()));
}
/// \p Name as the JIT session names it.
static std::string Mangled(const char* Name) {
  std::string M(Name);
  if (const char Prefix = TheJit().getDataLayout().getGlobalPrefix())
    M.insert(0, 1, Prefix);
  return M;
}
/// Reports to \p ES, as ORC does out of process, that the JIT misses \p Name.
static void Report(llvm::orc::ExecutionSession& ES, const std::string& Name) {
  ES.reportError(llvm::make_error<llvm::orc::SymbolsNotFound>(
      ES.getSymbolStringPool(), llvm::orc::SymbolNameVector{ES.intern(Name)}));
}
/// Reports from another thread that the JIT misses \p Name.
static std::thread ReportMissing(const char* Name) {
  return std::thread(Report, std::ref(TheJit().getExecutionSession()),
                     Mangled(Name));
}
static bool InstantiatedWhileReported = false;
static bool LinksWhileReported = false;
static std::vector<std::string> NestedSymbols;
// Runs inside the input of InstantiateTemplateFunctionFromString, which links.
// The markers on stderr tell when the report is printed.
static int ReportFromJit() {
  ReportMissing("cppinterop_reported_during").join();
  std::fputs("joined\n", stderr);
  // A call that does not link neither takes nor prints it.
  InstantiatedWhileReported =
      Cpp::InstantiateTemplate(PastTemplate, {PastArg}).ok();
  std::fputs("instantiated\n", stderr);
  if (LinksWhileReported) {
    // A call that links and starts now prints it, as it was reported before
    // the call began, and fails with its own error only.
    auto Own = Cpp::InsertOrReplaceJitSymbol("cppinterop_no_such_symbol", 1);
    if (const auto* E = Own.getAs<Cpp::LinkError>())
      for (const char* const* S : E->Symbols)
        NestedSymbols.emplace_back(*S);
    std::fputs("linked\n", stderr);
  }
  return 0;
}

namespace {
/// Forwards to the consumer of the interpreter, and has the JIT session report
/// a missing symbol from another thread when Clang reports the first error.
class ReportOnError : public clang::DiagnosticConsumer {
  clang::DiagnosticConsumer* Next;
  bool Reported = false;

public:
  explicit ReportOnError(clang::DiagnosticConsumer& Next) : Next(&Next) {}
  [[nodiscard]] bool reported() const { return Reported; }
  void BeginSourceFile(const clang::LangOptions& LO,
                       const clang::Preprocessor* PP) override {
    Next->BeginSourceFile(LO, PP);
  }
  void EndSourceFile() override { Next->EndSourceFile(); }
  void clear() override {
    clang::DiagnosticConsumer::clear();
    Next->clear();
  }
  void HandleDiagnostic(clang::DiagnosticsEngine::Level Level,
                        const clang::Diagnostic& Info) override {
    if (Level >= clang::DiagnosticsEngine::Error && !Reported) {
      Reported = true;
      ReportMissing("cppinterop_reported_while_compiling").join();
    }
    clang::DiagnosticConsumer::HandleDiagnostic(Level, Info);
    Next->HandleDiagnostic(Level, Info);
  }
};
} // namespace

// What the JIT session reports on another thread goes to no call that does
// not link. While a call that links runs, it is printed when the call ends,
// as it may be of another call, or when a call that links starts nested in
// it; while none runs, it is printed at once. Taking it when the call fails
// to link: see LinkWhileRunning and LinkErrorsOfOneInput, where the session
// reports on the calling thread.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_LinkReportedOnAnotherThread) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "The executor cannot call a function of the test";
  ERROR_KINDS_SETUP();
  ASSERT_EQ(Cpp::Declare("template <class T> T ident(T t) { return t; }"
                         "extern \"C\" int rand();"),
            0);
  PastTemplate = Template("ident");
  PastArg = Int;
  InstantiatedWhileReported = false;
  LinksWhileReported = false;
  ASSERT_TRUE(
      Cpp::InsertOrReplaceJitSymbol(
          "rand", static_cast<uint64_t>(
                      TestUtils::BitCastFn<std::uintptr_t>(&ReportFromJit)))
          .ok());
  StderrCapture During;
  auto R = Cpp::InstantiateTemplateFunctionFromString("rand()");
  EXPECT_EQ(During.take(), "joined\ninstantiated\nJIT session error: "
                           "undefined symbol: cppinterop_reported_during\n");
  EXPECT_TRUE(InstantiatedWhileReported);
  // The value of the input is not a function; the report is not its error.
  EXPECT_TRUE(R.reason() == Cpp::UsageError::InvalidArgument) << R.message();

  LinksWhileReported = true;
  NestedSymbols.clear();
  StderrCapture Nested;
  auto N = Cpp::InstantiateTemplateFunctionFromString("rand()");
  LinksWhileReported = false;
  EXPECT_EQ(Nested.take(),
            "joined\ninstantiated\nJIT session error: undefined symbol: "
            "cppinterop_reported_during\nlinked\n");
  EXPECT_EQ(NestedSymbols,
            std::vector<std::string>{"cppinterop_no_such_symbol"});
  EXPECT_TRUE(N.reason() == Cpp::UsageError::InvalidArgument) << N.message();

  StderrCapture After;
  ReportMissing("cppinterop_reported_after").join();
  EXPECT_EQ(After.take(), "JIT session error: undefined symbol: "
                          "cppinterop_reported_after\n");
  // Nothing is left for a later call.
  StderrCapture Later;
  auto Ident = Cpp::InstantiateTemplateFunctionFromString("ident<int>");
  EXPECT_EQ(Later.take(), "");
  EXPECT_TRUE(Ident.ok()) << Ident.message();
}

// Code that does not compile links nothing: what the session reports while
// Clang compiles it is not its error, and is printed.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_LinkReportedWhileCompiling) {
  ERROR_KINDS_SETUP();
  clang::DiagnosticsEngine& Diag =
      Cpp::unwrap<compat::Interpreter>(Cpp::GetInterpreter())
          ->getCI()
          ->getDiagnostics();
  std::unique_ptr<clang::DiagnosticConsumer> Owned = Diag.takeClient();
  clang::DiagnosticConsumer* Ours = Diag.getClient();
  ReportOnError Reporting(*Ours);
  Diag.setClient(&Reporting, /*ShouldOwnClient=*/false);
  StderrCapture Stderr;
  auto R =
      Cpp::InstantiateTemplateFunctionFromString("cppinterop_undeclared()");
  const std::string Err = Stderr.take();
  if (Owned)
    Diag.setClient(Owned.release(), /*ShouldOwnClient=*/true);
  else
    Diag.setClient(Ours, /*ShouldOwnClient=*/false);
  EXPECT_TRUE(Reporting.reported());
  EXPECT_EQ(Err, "JIT session error: undefined symbol: "
                 "cppinterop_reported_while_compiling\n");
  const auto* E = R.getAs<Cpp::CompileError>();
  ASSERT_TRUE(E) << R.message();
  EXPECT_NE(R.message().find("cppinterop_undeclared"), std::string::npos)
      << R.message();
}

namespace {
/// Fails the lookup of \p Name with a missing symbol joined with another
/// error, as ORC may join the errors of one lookup.
class JoinedLookupError : public llvm::orc::DefinitionGenerator {
  std::string Name;

public:
  explicit JoinedLookupError(std::string Name) : Name(std::move(Name)) {}
  llvm::Error tryToGenerate(llvm::orc::LookupState&, llvm::orc::LookupKind,
                            llvm::orc::JITDylib& JD,
                            llvm::orc::JITDylibLookupFlags,
                            const llvm::orc::SymbolLookupSet& Set) override {
    for (const auto& KV : Set) {
      if (*KV.first != Name)
        continue;
      llvm::orc::ExecutionSession& ES = JD.getExecutionSession();
      return llvm::joinErrors(
          llvm::make_error<llvm::orc::SymbolsNotFound>(
              ES.getSymbolStringPool(), llvm::orc::SymbolNameVector{KV.first}),
          llvm::make_error<llvm::StringError>("not of the link",
                                              llvm::inconvertibleErrorCode()));
    }
    return llvm::Error::success();
  }
};
} // namespace

// A failed link joined with another error is still a failed link.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_LinkJoinedWithAnotherError) {
  ERROR_KINDS_SETUP();
  llvm::orc::JITDylib& Main = TheJit().getMainJITDylib();
  auto& G = Main.addGenerator(
      std::make_unique<JoinedLookupError>(Mangled("cppinterop_joined")));
  StderrCapture Stderr;
  auto R = Cpp::InsertOrReplaceJitSymbol("cppinterop_joined", 1);
  // The other error of the join is not of the link: it is dropped, not
  // printed.
  EXPECT_EQ(Stderr.take(), "");
  Main.removeGenerator(G);
  const auto* E = R.getAs<Cpp::LinkError>();
  ASSERT_TRUE(E) << R.message();
  EXPECT_TRUE(R.reason() == Cpp::LinkError::Undefined);
  std::vector<std::string> Symbols;
  for (const char* const* S : E->Symbols)
    Symbols.emplace_back(*S);
  EXPECT_EQ(Symbols, std::vector<std::string>{"cppinterop_joined"});
}

namespace {
/// Fails the lookup of \p Name as the executor's dlupdate does out of
/// process: the session reports what is missing, and the lookup returns only
/// that it failed.
class DlupdateFailed : public llvm::orc::DefinitionGenerator {
  std::string Name;
  std::string Missing;

public:
  DlupdateFailed(std::string Name, std::string Missing)
      : Name(std::move(Name)), Missing(std::move(Missing)) {}
  llvm::Error tryToGenerate(llvm::orc::LookupState&, llvm::orc::LookupKind,
                            llvm::orc::JITDylib& JD,
                            llvm::orc::JITDylibLookupFlags,
                            const llvm::orc::SymbolLookupSet& Set) override {
    for (const auto& KV : Set) {
      if (*KV.first != Name)
        continue;
      Report(JD.getExecutionSession(), Missing);
      return llvm::make_error<llvm::StringError>(
          "dlupdate failed", llvm::inconvertibleErrorCode());
    }
    return llvm::Error::success();
  }
};
} // namespace

// The branch of ErrorKinds_LinkWhileRunning out of process, in process: a link
// that fails as "dlupdate failed" is a LinkError of what the session reported.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_LinkDlupdateFailed) {
  ERROR_KINDS_SETUP();
  llvm::orc::JITDylib& Main = TheJit().getMainJITDylib();
  auto& G = Main.addGenerator(std::make_unique<DlupdateFailed>(
      Mangled("cppinterop_dlupdate"), Mangled("cppinterop_dlupdate_missing")));
  auto R = Cpp::InsertOrReplaceJitSymbol("cppinterop_dlupdate", 1);
  Main.removeGenerator(G);
  const auto* E = R.getAs<Cpp::LinkError>();
  ASSERT_TRUE(E) << R.message();
  EXPECT_TRUE(R.reason() == Cpp::LinkError::Undefined);
  std::vector<std::string> Symbols;
  for (const char* const* S : E->Symbols)
    Symbols.emplace_back(*S);
  EXPECT_EQ(Symbols, std::vector<std::string>{"cppinterop_dlupdate_missing"});
}

// The session reports on its own threads while the calling thread makes and
// ends calls that link, as out of process: each report is printed once,
// whichever of them prints it. With the lock of the reports removed, this
// test failed: reports were lost. It has not been run under TSan.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_LinkReportedWhileCallsLink) {
  ERROR_KINDS_SETUP();
  ASSERT_EQ(Cpp::Process("extern \"C\" int cppinterop_race_target() "
                         "{ return 0; } int cppinterop_race_use = "
                         "cppinterop_race_target();"),
            0);
  // Replacing a symbol with the address that it has links nothing: a cheap
  // call that links.
  auto Target = TheJit().lookup("cppinterop_race_target");
  ASSERT_TRUE(!!Target) << llvm::toString(Target.takeError());
  const uint64_t Addr = Target->getValue();
  constexpr int Count = 500;
  std::vector<std::string> Names;
  std::vector<std::string> Reported;
  for (int I = 0; I < Count; ++I) {
    const std::string Number = std::to_string(I);
    Names.push_back("cppinterop_race_" + std::string(3 - Number.size(), '0') +
                    Number);
    Reported.push_back(Mangled(Names.back().c_str()));
  }
  llvm::orc::ExecutionSession& ES = TheJit().getExecutionSession();
  StderrCapture Stderr;
  std::thread Session([&] {
    for (const std::string& Name : Reported)
      Report(ES, Name);
  });
  int Failed = 0;
  for (int I = 0; I < Count; ++I)
    Failed +=
        !Cpp::InsertOrReplaceJitSymbol("cppinterop_race_target", Addr).ok();
  Session.join();
  const std::string Err = Stderr.take();
  EXPECT_EQ(Failed, 0);
  for (const std::string& Name : Names) {
    size_t Times = 0;
    for (size_t At = Err.find(Name); At != std::string::npos;
         At = Err.find(Name, At + 1))
      ++Times;
    EXPECT_EQ(Times, 1U) << Name;
  }
}
#endif // CPPINTEROP_USE_CLING
#endif // !__EMSCRIPTEN__ && !_WIN32

// Result.h tells code that the interpreter compiles by one of these macros:
// such code references no checks symbol (see Result.h).
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_InterpreterMacro) {
  ERROR_KINDS_SETUP();
  EXPECT_EQ(Cpp::Declare("#if !defined(__CLANG_REPL__) && !defined(__CLING__)\n"
                         "#error neither __CLANG_REPL__ nor __CLING__\n"
                         "#endif\n"
                         "int interpreter_macro_ok;"),
            0);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Usage) {
  ERROR_KINDS_SETUP();
  ASSERT_EQ(Cpp::Declare("int variable;"), 0);
  // [usage]
  EXPECT_TRUE(Cpp::InstantiateTemplate(nullptr, {Int}).reason() ==
              Cpp::UsageError::InvalidArgument);
  // [usage]
  Cpp::DeclRef Var = Cpp::GetNamed("variable");
  // A parent that is not a scope.
  EXPECT_TRUE(Cpp::LookupDatamember("variable", Var).reason() ==
              Cpp::UsageError::InvalidArgument);
}

// Template arguments are checked before they reach Clang.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_TemplateArguments) {
  ERROR_KINDS_SETUP();
  ASSERT_EQ(Cpp::Declare("template <class T, int N = 1> struct TP { T t; };"
                         "template <class T> using Ptr = T*;"
                         "template <class T> T id(T t) { return t; }"
                         "struct K {};"
                         "enum class Color { Red, Green };"
                         "template <Color C> struct TC {};"
                         "template <bool B> struct TB {};"
                         "template <unsigned U> struct TU {};"
                         "template <signed char S> struct TS {};"
                         "enum EB : bool {};"
                         "template <EB B> struct TEB {};"
                         "typedef _BitInt(3) BI3;"
                         "template <BI3 V> struct TBI {};"),
            0);
  const auto Invalid = Cpp::UsageError::InvalidArgument;
  Cpp::DeclRef TP = Cpp::GetNamed("TP");
  void* K = Cpp::GetType("K").data;
  using Args = std::vector<Cpp::TemplateArgInfo>;
  EXPECT_TRUE(Cpp::InstantiateTemplate(TP, Args{Cpp::TemplateArgInfo(nullptr)})
                  .reason() == Invalid);
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(TP, Args{Int, Cpp::TemplateArgInfo(Int, "two")})
          .reason() == Invalid);
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(TP, Args{Int, Cpp::TemplateArgInfo(K, "2")})
          .reason() == Invalid);
  // Only an optionally negative decimal integer.
  for (const char* Value : {"-", "", "0x2"})
    EXPECT_TRUE(Cpp::InstantiateTemplate(
                    TP, Args{Int, Cpp::TemplateArgInfo(Int, Value)})
                    .reason() == Invalid)
        << '"' << Value << '"';
  // That the type holds, not truncated.
  EXPECT_TRUE(Cpp::InstantiateTemplate(
                  TP, Args{Int, Cpp::TemplateArgInfo(Int, "2147483648")})
                  .reason() == Invalid);
  EXPECT_TRUE(Cpp::InstantiateTemplate(
                  TP, Args{Int, Cpp::TemplateArgInfo(Int, "-2147483648")})
                  .ok());
  // Of an unsigned type: no negative value but zero.
  void* Unsigned = Cpp::GetType("unsigned int").data;
  for (const char* Value : {"-1", "4294967296"})
    EXPECT_TRUE(
        Cpp::InstantiateTemplate(Cpp::GetNamed("TU"),
                                 Args{Cpp::TemplateArgInfo(Unsigned, Value)})
            .reason() == Invalid)
        << Value;
  for (const char* Value : {"-0", "4294967295"})
    EXPECT_TRUE(
        Cpp::InstantiateTemplate(Cpp::GetNamed("TU"),
                                 Args{Cpp::TemplateArgInfo(Unsigned, Value)})
            .ok())
        << Value;
  // Of a type of 8 bits, past the values of 7 bits that any builtin holds.
  void* SChar = Cpp::GetType("signed char").data;
  EXPECT_TRUE(Cpp::InstantiateTemplate(Cpp::GetNamed("TS"),
                                       Args{Cpp::TemplateArgInfo(SChar, "128")})
                  .reason() == Invalid);
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(Cpp::GetNamed("TS"),
                               Args{Cpp::TemplateArgInfo(SChar, "-128")})
          .ok());
#ifdef __SIZEOF_INT128__
  // Past 64 bits, where the digits are parsed into an APInt.
  ASSERT_EQ(Cpp::Declare("template <__int128 W> struct TW {};"), 0);
  void* Int128 = Cpp::GetType("__int128").data;
  for (const char* Value :
       {"18446744073709551616", "-170141183460469231731687303715884105728"})
    EXPECT_TRUE(
        Cpp::InstantiateTemplate(Cpp::GetNamed("TW"),
                                 Args{Cpp::TemplateArgInfo(Int128, Value)})
            .ok())
        << Value;
  for (const char* Value : {"170141183460469231731687303715884105728",
                            "-170141183460469231731687303715884105729"})
    EXPECT_TRUE(
        Cpp::InstantiateTemplate(Cpp::GetNamed("TW"),
                                 Args{Cpp::TemplateArgInfo(Int128, Value)})
            .reason() == Invalid)
        << Value;
#endif
  // The digits of a builtin other than bool are not enough: an enumeration
  // may be of bool, and a _BitInt narrower than 7 bits.
  EXPECT_TRUE(Cpp::InstantiateTemplate(
                  Cpp::GetNamed("TEB"),
                  Args{Cpp::TemplateArgInfo(Cpp::GetType("EB").data, "2")})
                  .reason() == Invalid);
  EXPECT_TRUE(Cpp::InstantiateTemplate(
                  Cpp::GetNamed("TEB"),
                  Args{Cpp::TemplateArgInfo(Cpp::GetType("EB").data, "1")})
                  .ok());
  EXPECT_TRUE(Cpp::InstantiateTemplate(
                  Cpp::GetNamed("TBI"),
                  Args{Cpp::TemplateArgInfo(Cpp::GetType("BI3").data, "5")})
                  .reason() == Invalid);
  EXPECT_TRUE(Cpp::InstantiateTemplate(
                  Cpp::GetNamed("TBI"),
                  Args{Cpp::TemplateArgInfo(Cpp::GetType("BI3").data, "3")})
                  .ok());
  void* Bool = Cpp::GetType("bool").data;
  EXPECT_TRUE(Cpp::InstantiateTemplate(Cpp::GetNamed("TB"),
                                       Args{Cpp::TemplateArgInfo(Bool, "2")})
                  .reason() == Invalid);
  EXPECT_TRUE(Cpp::InstantiateTemplate(Cpp::GetNamed("TB"),
                                       Args{Cpp::TemplateArgInfo(Bool, "1")})
                  .ok());
  // Of an integral or an enumeration type.
  EXPECT_TRUE(Cpp::InstantiateTemplate(
                  Cpp::GetNamed("TC"),
                  Args{Cpp::TemplateArgInfo(Cpp::GetType("Color").data, "1")})
                  .ok());
  // The deprecated overload takes them as a pointer, which may be null.
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#elif defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
  EXPECT_TRUE(Cpp::InstantiateTemplate(TP, nullptr, 1).reason() == Invalid);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#elif defined(_MSC_VER)
#pragma warning(pop)
#endif
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(TP, Args{Int, Cpp::TemplateArgInfo(Int, "-2")})
          .ok());
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(Cpp::GetNamed("Ptr"), Args{Int}).reason() ==
      Cpp::UsageError::InvalidArgument);
  std::vector<Cpp::FuncRef> Id;
  Cpp::GetClassTemplatedMethods("id", Cpp::GetGlobalScope(), Id);
  EXPECT_TRUE(Cpp::BestOverloadFunctionMatch(
                  Id, Args{Cpp::TemplateArgInfo(Int, "x")}, Args{Int})
                  .reason() == Invalid);
  // An argument without a type.
  EXPECT_TRUE(Cpp::BestOverloadFunctionMatch(
                  Id, {}, Args{Cpp::TemplateArgInfo(nullptr)})
                  .reason() == Invalid);
}

TEST(ErrorKindsDescribeTest, KnownReasons) {
  EXPECT_EQ(Cpp::describe(Cpp::LookupError::NotFound), "name not found");
  EXPECT_EQ(Cpp::describe(Cpp::LookupError::Ambiguous), "ambiguous name");
  EXPECT_EQ(Cpp::describe(Cpp::LookupError::WrongKind),
            "name of another kind of entity");
  EXPECT_EQ(Cpp::describe(Cpp::UsageError::InvalidArgument),
            "invalid argument");
  EXPECT_EQ(Cpp::describe(Cpp::UsageError::Unsupported), "not supported");
}

// A reason that a later library added, which this client does not know, is
// described as unknown, with its number, and not as one of the known ones.
TEST(ErrorKindsDescribeTest, UnknownReason) {
  // Far from the last reason of each, so that a new reason does not make
  // them known.
  // Out of the range of the enums on purpose.
  // NOLINTBEGIN(clang-analyzer-optin.core.EnumCastOutOfRange)
  EXPECT_EQ(Cpp::describe(static_cast<Cpp::LookupError>(200)),
            "unknown lookup error reason (200)");
  EXPECT_EQ(Cpp::describe(static_cast<Cpp::UsageError>(201)),
            "unknown usage error reason (201)");
  // The same text for the Error that carries it.
  EXPECT_EQ(Cpp::Error(static_cast<Cpp::LookupError>(200)).message(),
            "unknown lookup error reason (200)");
  // NOLINTEND(clang-analyzer-optin.core.EnumCastOutOfRange)
}

//===----------------------------------------------------------------------===//
// Overload resolution and deduction
//===----------------------------------------------------------------------===//

using Cpp::DeductionError;
using Cpp::OverloadError;
using Candidate = Cpp::OverloadError::Candidate;

using Args = std::vector<Cpp::TemplateArgInfo>;

/// The functions and function templates with that name.
static std::vector<Cpp::FuncRef> Find(const char* Name,
                                      Cpp::DeclRef Scope = nullptr) {
  if (!Scope)
    Scope = Cpp::GetGlobalScope();
  std::vector<Cpp::FuncRef> Found;
  Cpp::GetClassTemplatedMethods(Name, Scope, Found);
  if (Found.empty())
    Found = Cpp::GetFunctionsUsingName(Scope, Name);
  return Found;
}

/// Any type, by how it is spelled.
static void* TypeNamed(const std::string& Spelling) {
  static unsigned Counter = 0;
  const std::string Name = "Type" + std::to_string(Counter++);
  EXPECT_EQ(Cpp::Declare(("using " + Name + " = " + Spelling + ";").c_str()),
            0);
  return Cpp::GetCanonicalType(Cpp::GetTypeFromScope(Cpp::GetNamed(Name))).data;
}

/// Why the only candidate, a template, has no arguments.
static const DeductionError*
Deduction(const Cpp::Result<Cpp::FuncRef, Cpp::Error>& Match) {
  const auto* E = Match.getAs<OverloadError>();
  if (!E || E->Why != OverloadError::NoViable || E->Candidates.size() != 1 ||
      E->Candidates.at(0)->Why != Candidate::Deduction ||
      E->Candidates.at(0)->Deduced.size() != 1)
    return nullptr;
  return E->Candidates.at(0)->Deduced.at(0);
}

// The interpreter of the OverloadError tests.
#define OVERLOAD_SETUP()                                                       \
  ASSERT_TRUE(TestFixture::CreateInterpreter({"-std=c++20"}))

// The message is made from the AST, which goes with the interpreter: after
// it, the message says so, also when a new interpreter is at its address.
TYPED_TEST(CPPINTEROP_TEST_MODE,
           OverloadError_MessageAfterTheInterpreterIsDeleted) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare("template <class T> T same(T a, T b);"
                         "template <class T, class U> T two(T, U);"),
            0);
  auto Match = Cpp::BestOverloadFunctionMatch(
      Find("same"), {}, {TypeNamed("int"), TypeNamed("double")});
  ASSERT_FALSE(Match.ok());
  // A client keeps a copy.
  // NOLINTNEXTLINE(performance-unnecessary-copy-initialization)
  const Cpp::Error E = Match.error();
  auto Inst = Cpp::InstantiateTemplate(Template("two"), {TypeNamed("int")});
  ASSERT_TRUE(Inst.getAs<Cpp::DeductionError>()) << Inst.message();
  // Also a copy that the client keeps.
  // NOLINTNEXTLINE(performance-unnecessary-copy-initialization)
  const Cpp::Error D = Inst.error();
  ASSERT_TRUE(Cpp::DeleteInterpreter());
  const char* Deleted = "the interpreter of this error was deleted";
  EXPECT_EQ(E.message(), Deleted);
  EXPECT_EQ(D.message(), Deleted);
  // The allocator may give the new one the address of the deleted one, which
  // the serial of the registration tells apart; whether it does depends on
  // the allocator.
  ASSERT_TRUE(TestFixture::CreateInterpreter({"-std=c++20"}));
  EXPECT_EQ(E.message(), Deleted);
  EXPECT_EQ(D.message(), Deleted);
}

// The template arguments cannot be deduced, or do not fit.
TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_Conflicting) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare("template <class T> T same(T a, T b);"), 0);
  void* Int = TypeNamed("int");
  void* Double = TypeNamed("double");
  // [conflicting]
  const auto Same = Find("same"); // template <class T> T same(T a, T b);
  auto Match = Cpp::BestOverloadFunctionMatch(Same, {}, {Int, Double});
  ASSERT_TRUE(Match.getAs<OverloadError>()) << Match.message();
  const DeductionError* D = Deduction(Match);
  ASSERT_TRUE(D) << Match.message();
  EXPECT_EQ(D->Why, DeductionError::Conflicting);
  EXPECT_STREQ(D->ParamName, "T");
  EXPECT_EQ(D->First.m_Type, Int);
  EXPECT_EQ(D->Second.m_Type, Double);

  // The caller decides for the second one, and tries again.
  auto Again = Cpp::BestOverloadFunctionMatch(Same, {D->Second}, {Int, Double});
  EXPECT_EQ(Cpp::GetFunctionSignature(VALUE_OF(std::move(Again))),
            "template<> double same<double>(double a, double b)");
  // [conflicting]
  EXPECT_EQ(Deduction(Match), D);
  EXPECT_EQ(D->ParamIndex, 0U);
  EXPECT_EQ(D->Template.data, Same[0].data);
  EXPECT_EQ(Match.message(), "no matching function\n  same(T, T): conflicting "
                             "deductions for T: 'int' vs. 'double'");
}

// A parameter need not be a type.
TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_ConflictingIntegers) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare("template <int N> struct Num {};"
                         "template <int N> int num(Num<N>, Num<N>);"),
            0);
  auto Match = Cpp::BestOverloadFunctionMatch(
      Find("num"), {}, {TypeNamed("Num<-1>"), TypeNamed("Num<2>")});
  const DeductionError* D = Deduction(Match);
  ASSERT_TRUE(D);
  EXPECT_EQ(D->Why, DeductionError::Conflicting);
  EXPECT_STREQ(D->First.m_IntegralValue, "-1");
  EXPECT_STREQ(D->Second.m_IntegralValue, "2");
  EXPECT_EQ(Match.message(), "no matching function\n  num(Num<N>, Num<N>): "
                             "conflicting deductions for N: '-1' vs. '2'");
}

// First and Second cannot hold a pack, but there is the text.
TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_ConflictingPacks) {
  OVERLOAD_SETUP();
  ASSERT_EQ(
      Cpp::Declare("template <class... Ts> struct Tup {};"
                   "template <class... Ts> int tup(Tup<Ts...>, Tup<Ts...>);"),
      0);
  auto Packs = Cpp::BestOverloadFunctionMatch(
      Find("tup"), {}, {TypeNamed("Tup<int, int>"), TypeNamed("Tup<int>")});
  const DeductionError* D = Deduction(Packs);
  ASSERT_TRUE(D);
  EXPECT_EQ(D->Why, DeductionError::Conflicting);
  EXPECT_STREQ(D->ParamName, "Ts");
  EXPECT_FALSE(D->First.m_Type);
  EXPECT_STREQ(D->Detail, "'<int, int>' vs. '<int>'");
}

TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_Incomplete) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare("template <class T, class U> T conv(U u);"), 0);
  void* Int = TypeNamed("int");
  void* Double = TypeNamed("double");
  // [incomplete]
  const auto Conv = Find("conv"); // template <class T, class U> T conv(U u);
  auto Match = Cpp::BestOverloadFunctionMatch(Conv, {}, {Int});
  ASSERT_TRUE(Match.getAs<OverloadError>()) << Match.message();
  const DeductionError* D = Deduction(Match);
  ASSERT_TRUE(D) << Match.message();
  EXPECT_EQ(D->Why, DeductionError::Incomplete);
  EXPECT_STREQ(D->ParamName, "T");
  // How many arguments to give: all up to this one.
  EXPECT_EQ(D->ParamIndex, 0U);

  auto Again = Cpp::BestOverloadFunctionMatch(Conv, {Double}, {Int});
  EXPECT_TRUE(Again.ok());
  // [incomplete]
  EXPECT_EQ(Deduction(Match), D);
  EXPECT_EQ(Match.message().rfind(
                "no matching function\n  conv(U): cannot deduce T", 0),
            0U);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_Mismatch) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare("template <class T> struct Box {};"
                         "template <class T> int unbox(Box<T>);"),
            0);
  void* Int = TypeNamed("int");
  // [mismatch]
  // template <class T> int unbox(Box<T>);
  auto Match = Cpp::BestOverloadFunctionMatch(Find("unbox"), {}, {Int});
  ASSERT_TRUE(Match.getAs<OverloadError>()) << Match.message();
  const DeductionError* D = Deduction(Match);
  ASSERT_TRUE(D) << Match.message();
  EXPECT_EQ(D->Why, DeductionError::Mismatch);
  EXPECT_EQ(Cpp::GetTypeAsString(D->First.m_Type), "Box<T>"); // expected
  EXPECT_EQ(D->Second.m_Type, Int);                           // given
  // [mismatch]
  EXPECT_EQ(Deduction(Match), D);
  EXPECT_EQ(D->ParamIndex, DeductionError::NoIndex);
  EXPECT_STREQ(D->ParamName, "");
  EXPECT_EQ(Match.message(), "no matching function\n  unbox(Box<T>): argument "
                             "does not match: 'Box<T>' vs. 'int'");
}

// ArgIndex counts the entries of arg_types, where the object comes first.
TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_MismatchTellsTheArgument) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare(
                "struct S { template <class T> int m(int, const T**);"
                "           template <class T> static int s(int, const T**); };"
                "template <class T> int f(int, const T**);"),
            0);
  Cpp::DeclRef S = Cpp::GetNamed("S");
  void* Int = TypeNamed("int");
  void* IntPP = TypeNamed("int**");
  auto ExpectArgIndex = [&](const std::vector<Cpp::FuncRef>& Candidates,
                            const Args& A) {
    auto Match = Cpp::BestOverloadFunctionMatch(Candidates, {}, A);
    const DeductionError* D = Deduction(Match);
    ASSERT_TRUE(D) << Match.message();
    EXPECT_EQ(D->Why, DeductionError::Mismatch);
    EXPECT_EQ(D->ArgIndex, A.size() - 1);
    EXPECT_EQ(D->Second.m_Type, IntPP);
  };
  ExpectArgIndex(Find("f"), {Int, IntPP});
  ExpectArgIndex(Find("m", S), {TypeNamed("S"), Int, IntPP});
  ExpectArgIndex(Find("s", S), {Int, IntPP});
}

TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_InvalidExplicitArg) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare("template <class T, int N> int arr(T);"), 0);
  void* Int = TypeNamed("int");
  // [invalid-explicit-arg]
  // template <class T, int N> int arr(T); called as arr<int, int>(1)
  auto Match = Cpp::BestOverloadFunctionMatch(Find("arr"), {Int, Int}, {Int});
  ASSERT_TRUE(Match.getAs<OverloadError>()) << Match.message();
  const DeductionError* D = Deduction(Match);
  ASSERT_TRUE(D) << Match.message();
  EXPECT_EQ(D->Why, DeductionError::InvalidExplicitArg);
  EXPECT_STREQ(D->ParamName, "N");
  EXPECT_EQ(D->ParamIndex, 1U);
  // [invalid-explicit-arg]
  EXPECT_EQ(Deduction(Match), D);

  ASSERT_EQ(Cpp::Declare("template <int> int unnamed();"), 0);
  auto Unnamed = Cpp::BestOverloadFunctionMatch(Find("unnamed"),
                                                {TypeNamed("double")}, {});
  ASSERT_TRUE(Deduction(Unnamed));
  EXPECT_STREQ(Deduction(Unnamed)->ParamName, "");
  EXPECT_EQ(
      Unnamed.message().rfind("no matching function\n  unnamed(): invalid "
                              "template argument for template parameter 1",
                              0),
      0U)
      << Unnamed.message();
}

TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_Substitution) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare("template <class T> int nested(T, typename T::type);"),
            0);
  void* Int = TypeNamed("int");
  // [substitution]
  // template <class T> int nested(T, typename T::type);
  auto Match = Cpp::BestOverloadFunctionMatch(Find("nested"), {}, {Int, Int});
  ASSERT_TRUE(Match.getAs<OverloadError>()) << Match.message();
  const DeductionError* D = Deduction(Match);
  ASSERT_TRUE(D) << Match.message();
  EXPECT_EQ(D->Why, DeductionError::Substitution);
  ASSERT_EQ(D->Deduced.size(), 1U);
  EXPECT_EQ(D->Deduced.at(0)->m_Type, Int); // with T = int ...
  EXPECT_NE(std::string(D->Detail).find("no members"), std::string::npos);
  // [substitution]
  EXPECT_EQ(Deduction(Match), D);
  EXPECT_EQ(Match.message(),
            "no matching function\n  nested(T, typename T::type): "
            "substitution failed with <int>: type 'int' cannot be used prior "
            "to '::' because it has no members");
}

TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_Constraint) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare(
                "template <class T> requires (sizeof(T) > 100) int large(T);"),
            0);
  void* Int = TypeNamed("int");
  // [constraint]
  // template <class T> requires (sizeof(T) > 100) int large(T);
  auto Match = Cpp::BestOverloadFunctionMatch(Find("large"), {}, {Int});
  ASSERT_TRUE(Match.getAs<OverloadError>()) << Match.message();
  const DeductionError* D = Deduction(Match);
  ASSERT_TRUE(D) << Match.message();
  EXPECT_EQ(D->Why, DeductionError::Constraint);
  ASSERT_EQ(D->Deduced.size(), 1U);
  EXPECT_EQ(D->Deduced.at(0)->m_Type, Int);
  // [constraint]
  EXPECT_EQ(Deduction(Match), D);
  EXPECT_EQ(Match.message(), "no matching function\n  large(T): constraints "
                             "not satisfied with <int>");
}

//
// The candidate does not fit the call.

TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_NumberOfArguments) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare("int two(int, int); template <class T> int one(T);"),
            0);
  void* Int = TypeNamed("int");
  // [number-of-arguments]
  // int two(int, int);
  auto Match = Cpp::BestOverloadFunctionMatch(Find("two"), {}, {Int});
  ASSERT_TRUE(Match.getAs<OverloadError>()) << Match.message();
  ASSERT_EQ(Match.getAs<OverloadError>()->Candidates.size(), 1U);
  EXPECT_EQ(Match.getAs<OverloadError>()->Candidates.at(0)->Why,
            Candidate::TooFewArgs);
  // template <class T> int one(T);
  auto TooMany = Cpp::BestOverloadFunctionMatch(Find("one"), {}, {Int, Int});
  ASSERT_TRUE(TooMany.getAs<OverloadError>()) << TooMany.message();
  ASSERT_EQ(TooMany.getAs<OverloadError>()->Candidates.size(), 1U);
  EXPECT_EQ(TooMany.getAs<OverloadError>()->Candidates.at(0)->Why,
            Candidate::TooManyArgs);
  // [number-of-arguments]
  EXPECT_EQ(TooMany.getAs<OverloadError>()->Candidates.at(0)->Deduced.size(),
            0U);
  EXPECT_EQ(Match.getAs<OverloadError>()->Candidates.at(0)->ArgIndex,
            OverloadError::Candidate::NoIndex);
  EXPECT_EQ(Match.message(),
            "no matching function\n  two(int, int): too few arguments");
  EXPECT_EQ(TooMany.message(),
            "no matching function\n  one(T): too many arguments");
  // And the other way round.
  auto Many = Cpp::BestOverloadFunctionMatch(Find("two"), {}, {Int, Int, Int});
  EXPECT_EQ(Many.message(),
            "no matching function\n  two(int, int): too many arguments");
  auto Few = Cpp::BestOverloadFunctionMatch(Find("one"), {}, {});
  EXPECT_EQ(Few.message(), "no matching function\n  one(T): too few arguments");
}

TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_NoConversion) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare("struct X {}; struct S { int method(int, X);"
                         "  static int stat(int, X); };"),
            0);
  Cpp::DeclRef S = Cpp::GetNamed("S");
  void* STy = TypeNamed("S");
  void* Int = TypeNamed("int");
  // [no-conversion]
  // struct S { int method(int, X); };
  auto Match =
      Cpp::BestOverloadFunctionMatch(Find("method", S), {}, {STy, Int, Int});
  ASSERT_TRUE(Match.getAs<OverloadError>()) << Match.message();
  ASSERT_EQ(Match.getAs<OverloadError>()->Candidates.size(), 1U);
  const Candidate* C = Match.getAs<OverloadError>()->Candidates.at(0);
  EXPECT_EQ(C->Why, Candidate::NoConversion);
  EXPECT_EQ(C->ArgIndex, 2U); // the object is the first argument
  EXPECT_EQ(Cpp::GetTypeAsString(C->From), "int");
  EXPECT_EQ(Cpp::GetTypeAsString(C->To), "X");
  // [no-conversion]
  EXPECT_EQ(Match.message(), "no matching function\n  S::method(int, X): no "
                             "conversion from 'int' to 'X'");

  auto Static = Cpp::BestOverloadFunctionMatch(Find("stat", S), {}, {Int, Int});
  ASSERT_TRUE(Static.getAs<OverloadError>());
  ASSERT_EQ(Static.getAs<OverloadError>()->Candidates.size(), 1U);
  EXPECT_EQ(Static.getAs<OverloadError>()->Candidates.at(0)->ArgIndex, 1U);
}

// A constraint of a function that is not itself a template.
TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_ConstraintOfMember) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare("template <class T> struct G {"
                         "  int member(int) requires (sizeof(T) > 100); };"),
            0);
  Cpp::DeclRef G = VALUE_OF(
      Cpp::InstantiateTemplate(Cpp::GetNamed("G"), {TypeNamed("int")}));
  auto Match = Cpp::BestOverloadFunctionMatch(
      Find("member", G), {}, {Cpp::GetTypeFromScope(G).data, TypeNamed("int")});
  const auto* E = Match.getAs<OverloadError>();
  ASSERT_TRUE(E);
  ASSERT_EQ(E->Candidates.size(), 1U);
  EXPECT_EQ(E->Candidates.at(0)->Why, Candidate::Constraint);
  EXPECT_EQ(Match.message(), "no matching function\n  G<int>::member(int): "
                             "constraints not satisfied");
}

// A C variadic candidate shows its ellipsis.
TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_Variadic) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare("struct X {}; int v(X, ...);"), 0);
  auto Match =
      Cpp::BestOverloadFunctionMatch(Find("v"), {}, {TypeNamed("int")});
  EXPECT_EQ(Match.message(), "no matching function\n  v(X, ...): no "
                             "conversion from 'int' to 'X'");
}

// What has no reason of its own, here an attribute, is still an error.
TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_Other) {
  OVERLOAD_SETUP();
  ASSERT_EQ(
      Cpp::Declare(
          "int pos(int x) __attribute__((enable_if(x > 0, \"positive\")));"),
      0);
  auto Match =
      Cpp::BestOverloadFunctionMatch(Find("pos"), {}, {TypeNamed("int")});
  const auto* E = Match.getAs<OverloadError>();
  ASSERT_TRUE(E);
  ASSERT_EQ(E->Candidates.size(), 1U);
  EXPECT_EQ(E->Candidates.at(0)->Why, Candidate::Other);
  EXPECT_EQ(Match.message(), "no matching function\n  pos(int): not viable");
}

//
// The call as a whole.

TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_NoViable) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare("struct X {}; int f(X); int f(bool, bool);"), 0);
  void* Int = TypeNamed("int");
  // [no-viable]
  // int f(X); int f(bool, bool);
  auto Match = Cpp::BestOverloadFunctionMatch(Find("f"), {}, {Int});
  EXPECT_TRUE(Match.reason() == OverloadError::NoViable);
  EXPECT_EQ(Match.message(), "no matching function\n"
                             "  f(X): no conversion from 'int' to 'X'\n"
                             "  f(bool, bool): too few arguments");
  // [no-viable]
  auto Nothing = Cpp::BestOverloadFunctionMatch({}, {}, {Int});
  EXPECT_TRUE(Nothing.reason() == OverloadError::NoViable);
  EXPECT_EQ(Nothing.message(), "no matching function");
}

TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_Ambiguous) {
  OVERLOAD_SETUP();
  ASSERT_EQ(
      Cpp::Declare(
          "struct X {}; int f(int, double); int f(double, int); int f(X);"),
      0);
  void* Int = TypeNamed("int");
  // [ambiguous]
  // int f(int, double); int f(double, int); int f(X);
  auto Match = Cpp::BestOverloadFunctionMatch(Find("f"), {}, {Int, Int});
  EXPECT_TRUE(Match.reason() == OverloadError::Ambiguous);
  // Only the ones that are equally good.
  ASSERT_TRUE(Match.getAs<OverloadError>()) << Match.message();
  ASSERT_EQ(Match.getAs<OverloadError>()->Candidates.size(), 2U);
  // [ambiguous]
  const Candidate* First = Match.getAs<OverloadError>()->Candidates.at(0);
  EXPECT_EQ(First->Why, Candidate::Viable);
  EXPECT_EQ(First->Func, Find("f").at(0));
  EXPECT_EQ(Match.message(),
            "ambiguous call\n  f(int, double)\n  f(double, int)");
}

TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_Deleted) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare("int gone(int) = delete; int gone(double);"), 0);
  void* Int = TypeNamed("int");
  // [deleted]
  // int gone(int) = delete; int gone(double);
  auto Match = Cpp::BestOverloadFunctionMatch(Find("gone"), {}, {Int});
  EXPECT_TRUE(Match.reason() == OverloadError::Deleted);
  EXPECT_EQ(Match.message(), "call to a deleted function\n  gone(int)");
  // [deleted]
  ASSERT_TRUE(Match.getAs<OverloadError>()) << Match.message();
  ASSERT_EQ(Match.getAs<OverloadError>()->Candidates.size(), 1U);
  EXPECT_TRUE(Cpp::IsFunctionDeleted(
      Match.getAs<OverloadError>()->Candidates.at(0)->Func));
}

// A template template parameter is named; a template argument that is neither
// a type nor an integer is printed as "?".
TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_TemplateTemplateParameter) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare(
                "template <class> struct TA {}; template <class> struct TB {};"
                "template <template <class> class TT> int tt(TT<int>, TT<int>);"
                "template <template <class> class TT>"
                "typename TT<int>::type ttsub(TT<int>);"),
            0);
  auto Match = Cpp::BestOverloadFunctionMatch(
      Find("tt"), {}, {TypeNamed("TA<int>"), TypeNamed("TB<int>")});
  const DeductionError* D = Deduction(Match);
  ASSERT_TRUE(D) << Match.message();
  EXPECT_EQ(D->Why, DeductionError::Conflicting);
  EXPECT_STREQ(D->ParamName, "TT");
  EXPECT_EQ(D->ParamIndex, 0U);
  EXPECT_EQ(Match.message(),
            "no matching function\n  tt(TT<int>, TT<int>): conflicting "
            "deductions for TT: 'TA' vs. 'TB'");

  auto Sub =
      Cpp::BestOverloadFunctionMatch(Find("ttsub"), {}, {TypeNamed("TA<int>")});
  const DeductionError* S = Deduction(Sub);
  ASSERT_TRUE(S) << Sub.message();
  EXPECT_EQ(S->Why, DeductionError::Substitution);
  ASSERT_EQ(S->Deduced.size(), 1U);
  EXPECT_FALSE(S->Deduced.at(0)->m_Type);
  EXPECT_EQ(Sub.message(), "no matching function\n  ttsub(TT<int>): "
                           "substitution failed with <?>: no type named "
                           "'type' in 'TA<int>'");
}

// A template found through a using-declaration.
TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_ThroughUsingDeclaration) {
  OVERLOAD_SETUP();
  ASSERT_EQ(Cpp::Declare(
                "struct UBase { template <class T> static T same(T a, T b); };"
                "struct UDerived : UBase { using UBase::same; };"),
            0);
  std::vector<Cpp::FuncRef> Same;
  Cpp::GetFunctionTemplatedDecls(Cpp::GetNamed("UDerived"), Same);
  ASSERT_EQ(Same.size(), 1U);
  std::vector<Cpp::FuncRef> Target;
  Cpp::GetFunctionTemplatedDecls(Cpp::GetNamed("UBase"), Target);
  ASSERT_EQ(Target.size(), 1U);
  ASSERT_NE(Same[0].data, Target[0].data); // the using-declaration
  auto Match = Cpp::BestOverloadFunctionMatch(
      Same, {}, {TypeNamed("int"), TypeNamed("double")});
  const DeductionError* D = Deduction(Match);
  ASSERT_TRUE(D) << Match.message();
  EXPECT_EQ(D->Template.data, Target[0].data);
  EXPECT_EQ(Match.message(), "no matching function\n  UBase::same(T, T): "
                             "conflicting deductions for T: 'int' vs. "
                             "'double'");
}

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
// of the error reference that cppinterop-tblgen makes from CppInterOp.td, and
// of docs/ErrorHandling.rst.
//
//===----------------------------------------------------------------------===//

#include "Utils.h"

#include "../../lib/CppInterOp/Compatibility.h"
#include "../../lib/CppInterOp/Unwrap.h"

#include "CppInterOp/CppInterOp.h"
#include "CppInterOp/CppInterOpTypes.h"
#include "CppInterOp/Error.h"

#include "clang/AST/DeclTemplate.h"
#include "clang/Basic/Diagnostic.h"
#include "clang/Basic/Specifiers.h"
#include "clang/Frontend/CompilerInstance.h"
#ifndef CPPINTEROP_USE_CLING
#include "clang/Interpreter/Interpreter.h"
#endif

#include "llvm/ExecutionEngine/Orc/Core.h"
#include "llvm/ExecutionEngine/Orc/LLJIT.h"
#include "llvm/Support/Casting.h"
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
  void* Int = VALUE_OF(Cpp::GetType("int")).data;                              \
  (void)Int
// As above, for a test whose Construct makes a wrapper of JitCall, which
// constructs through placement new, which <new> declares.
#define ERROR_KINDS_WRAPPER_SETUP()                                            \
  ASSERT_TRUE(TestFixture::CreateInterpreter(                                  \
      {"-std=c++20", "-ftemplate-depth=64", "-include", "new"}));              \
  void* Int = VALUE_OF(Cpp::GetType("int")).data;                              \
  (void)Int

/// The first function with that name in the global scope.
static Cpp::FuncRef FunctionNamed(const char* Name) {
  std::vector<Cpp::FuncRef> Found =
      Cpp::GetFunctionsUsingName(Cpp::GetGlobalScope(), Name);
  EXPECT_FALSE(Found.empty()) << Name;
  return Found.empty() ? Cpp::FuncRef(nullptr) : Found[0];
}

/// The declaration with that name, which the test declared.
static Cpp::DeclRef DeclNamed(const char* Name) {
  return VALUE_OF(Cpp::GetNamed(Name));
}

/// The type that the variable \p Var points to.
Cpp::TypeRef PointeeType(const char* Var) {
  return Cpp::GetPointeeType(
      Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed(Var))));
}

/// The class that the variable \p Var points to.
static Cpp::DeclRef PointeeScope(const char* Var) {
  return Cpp::GetScopeFromType(
      Cpp::GetPointeeType(Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed(Var)))));
}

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
  ASSERT_TRUE(Cpp::Declare("struct U { union { int in_union; }; };").ok());
  // A member of an anonymous union is not a field of the class.
  EXPECT_TRUE(Cpp::LookupDatamember("in_union", VALUE_OF(Cpp::GetNamed("U")))
                  .reason() == Cpp::LookupError::WrongKind);
  ASSERT_TRUE(Cpp::Declare("struct S { int x; int f(); };").ok());
  Cpp::DeclRef S = VALUE_OF(Cpp::GetNamed("S"));
  // [lookup]
  // struct S { int x; int f(); };
  EXPECT_TRUE(Cpp::LookupDatamember("x", S).ok());
  EXPECT_TRUE(Cpp::LookupDatamember("nope", S).reason() ==
              Cpp::LookupError::NotFound);
  // [lookup]
  // A typedef names its class.
  ASSERT_TRUE(Cpp::Declare("typedef S TS;").ok());
  EXPECT_EQ(VALUE_OF(Cpp::LookupDatamember("x", VALUE_OF(Cpp::GetNamed("TS")))),
            VALUE_OF(Cpp::LookupDatamember("x", S)));
  // Not its bases: the lookup is one for a redeclaration.
  ASSERT_TRUE(Cpp::Declare("struct D : S {};").ok());
  EXPECT_TRUE(
      Cpp::LookupDatamember("x", VALUE_OF(Cpp::GetNamed("D"))).reason() ==
      Cpp::LookupError::NotFound);
  ASSERT_TRUE(Cpp::Declare("namespace NA { int v; } namespace NB { int v; }"
                           "using namespace NA; using namespace NB;")
                  .ok());
  StderrCapture Stderr;
  auto Amb = Cpp::LookupDatamember("v", nullptr);
  EXPECT_EQ(Stderr.take(), "");
  EXPECT_TRUE(Amb.reason() == Cpp::LookupError::Ambiguous) << Amb.message();
  EXPECT_TRUE(Cpp::Declare("int after_ambiguous;").ok());
  // A set of functions is no one declaration.
  // [overloaded]
  // void gn_f(int); void gn_f(double);
  ASSERT_TRUE(Cpp::Declare("void gn_f(int); void gn_f(double);").ok());
  EXPECT_TRUE(Cpp::GetNamed("gn_f").reason() == Cpp::LookupError::Overloaded);
  // [overloaded]
  // FIXME: at global scope GetNamed does not tell an ambiguous name from a
  // set of functions (GetNamedIn): v, ambiguous above, is Overloaded.
  EXPECT_TRUE(Cpp::GetNamed("v").reason() == Cpp::LookupError::Overloaded);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_LookupOfKind) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("struct S { void method(); void method(int); };").ok());
  Cpp::DeclRef S = VALUE_OF(Cpp::GetNamed("S"));
  // [lookup-kind]
  // struct S { void method(); void method(int); };
  EXPECT_TRUE(Cpp::LookupDatamember("method", S).reason() ==
              Cpp::LookupError::WrongKind);
  // [lookup-kind]
  // An unresolved using-declaration, in the pattern of a class template,
  // names no declaration yet.
  ASSERT_TRUE(
      Cpp::Declare("template <class T> struct DU : T { using T::x; };").ok());
  Cpp::DeclRef DU = Cpp::GetTemplatedDecl(VALUE_OF(Cpp::GetNamed("DU")));
  ASSERT_TRUE(DU);
  EXPECT_TRUE(Cpp::LookupDatamember("x", DU).reason() ==
              Cpp::LookupError::WrongKind);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Compile) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("template <class T> T twice(T x) { return x + x; }"
                           "int plain_variable = 1;")
                  .ok());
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
  ASSERT_TRUE(
      Cpp::Declare("template <class T> struct Bad { typename T::type x; };"
                   "template <class T> struct Fwd;"
                   "template <class T> requires (sizeof(T) > 100) struct "
                   "Large {};")
          .ok());
  StderrCapture Stderr;
  // [instantiation]
  // template <class T> struct Bad { typename T::type x; };
  // void* Int = Cpp::GetType("int").value_or(nullptr).data;
  auto R = Cpp::InstantiateTemplate(VALUE_OF(Cpp::GetNamed("Bad")), {Int});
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

  // Clang reports it once; the first error, with its diagnostics, is kept,
  // and other inputs still work. cling undoes the input that failed, so it
  // instantiates and reports again.
  auto Again = Cpp::InstantiateTemplate(VALUE_OF(Cpp::GetNamed("Bad")), {Int});
  ASSERT_TRUE(Again.getAs<Cpp::InstantiationError>()) << Again.message();
#ifndef CPPINTEROP_USE_CLING
  EXPECT_EQ(Again.getAs<Cpp::InstantiationError>()->Specialization,
            E->Specialization);
  EXPECT_EQ(Again.message(), R.message());
  // The kept error, returned by another function, which is its producer.
  auto Size = Cpp::SizeOf(E->Specialization);
  EXPECT_EQ(Size.message(), R.message());
  EXPECT_STREQ(Size.error().producer(), "SizeOf");
#endif
  EXPECT_TRUE(Cpp::Declare("int after;").ok());

  // A class without a definition is not an error: the specialization is
  // incomplete.
  Cpp::DeclRef Fwd =
      VALUE_OF(Cpp::InstantiateTemplate(VALUE_OF(Cpp::GetNamed("Fwd")), {Int}));
  ASSERT_TRUE(Fwd);
  EXPECT_EQ(Cpp::GetQualifiedCompleteName(Fwd), "Fwd<int>");
  EXPECT_FALSE(Cpp::IsComplete(Fwd));

  // Rejected arguments have no specialization.
  auto Large =
      Cpp::InstantiateTemplate(VALUE_OF(Cpp::GetNamed("Large")), {Int});
  ASSERT_TRUE(Large.getAs<Cpp::InstantiationError>());
  EXPECT_FALSE(Large.getAs<Cpp::InstantiationError>()->Specialization);
  // Not even the notes of an error that a call drops, such as one that the
  // end of the input of cling reports again.
  EXPECT_EQ(Later.take(), "");
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_InstantiationOfBody) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("template <class T> int member(T t) { return t.nope(); }")
          .ok());
  Cpp::DeclRef Member = Template("member");
  StderrCapture Stderr;
  auto WithBody =
      Cpp::InstantiateTemplate(Member, {Int}, /*instantiate_body=*/true);
  EXPECT_TRUE(WithBody.getAs<Cpp::InstantiationError>()) << WithBody.message();
  // A function whose body does not compile is invalid: also without the body.
  auto Without = Cpp::InstantiateTemplate(Member, {Int});
  EXPECT_TRUE(Without.getAs<Cpp::InstantiationError>()) << Without.message();
  // Also a body that Clang recovers from, whose function Clang leaves valid.
  ASSERT_TRUE(Cpp::Declare("template <class T> int rec(T t) { T* p = t; "
                           "return 0; }")
                  .ok());
  Cpp::DeclRef Rec = Template("rec");
  auto First = Cpp::InstantiateTemplate(Rec, {Int}, /*instantiate_body=*/true);
  EXPECT_TRUE(First.getAs<Cpp::InstantiationError>()) << First.message();
  // Again: Clang left the function valid; the first call made it invalid, so
  // the second does not take it for one that instantiated.
  auto Second = Cpp::InstantiateTemplate(Rec, {Int}, /*instantiate_body=*/true);
  EXPECT_TRUE(Second.getAs<Cpp::InstantiationError>()) << Second.message();
  // Without the body there is a function.
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(Member, {VALUE_OF(Cpp::GetType("double")).data})
          .ok());
  EXPECT_EQ(Stderr.take(), "");
}

// What Clang instantiates when the transaction of the call ends, such as the
// static data member that a default argument uses, is part of the call.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_InstantiationWhileDeducing) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare(
          "template <int N> struct Deep { static constexpr int v = "
          "Deep<N + 1>::v; };"
          "template <class T, int N = Deep<sizeof(T)>::v> int too_deep(T);")
          .ok());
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
  ASSERT_TRUE(Cpp::Declare("template <class T, int N> int vt = N;").ok());
  StderrCapture Stderr;
  auto R = Cpp::InstantiateTemplate(VALUE_OF(Cpp::GetNamed("vt")), {Int});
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
  ASSERT_TRUE(
      Cpp::Declare("template <class T> struct Hard { typename T::type x; "
                   "  using type = int; };"
                   "template <class T, class = typename Hard<T>::type> "
                   "int hard(T);")
          .ok());
  StderrCapture Stderr;
  auto R = Cpp::InstantiateTemplate(Template("hard"), {Int});
  EXPECT_EQ(Stderr.take(), "");
  EXPECT_TRUE(R.getAs<Cpp::InstantiationError>()) << R.message();
  EXPECT_NE(R.message().find("Hard<int>"), std::string::npos) << R.message();
}

// The warnings of a template that instantiates are printed.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_InstantiationWarnings) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("template <class T> T past() { T a[2] = {}; return a[2]; }")
          .ok());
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
  Cpp::InterpRef I = VALUE_OF(Cpp::CreateInterpreter({"-std=c++20"}));
  ASSERT_TRUE(I);
  void* Int = VALUE_OF(Cpp::GetType("int")).data;
  ASSERT_TRUE(
      Cpp::Declare("template <class T, class U> T unchecked(T, U);").ok());
  Cpp::DeclRef Tmpl = Template("unchecked");
  EXPECT_DEATH(
      { (void)Cpp::InstantiateTemplate(Tmpl, {Int}); },
      "destroyed without a check");
  EXPECT_TRUE(Cpp::DeleteInterpreter(I).ok());
}
#endif

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Deduction) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("template <class T, class U> T two(T, U);").ok());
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
  ASSERT_TRUE(Cpp::Process("extern \"C\" int cppinterop_jit_defined() "
                           "{ return 1; } int cppinterop_jit_use = "
                           "cppinterop_jit_defined();")
                  .ok());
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
  ASSERT_TRUE(Cpp::Declare("int undefined_g();").ok());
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
  EXPECT_TRUE(Cpp::DeleteInterpreter(Middle).ok());
  for (Cpp::InterpRef I : {Last, First}) {
    ASSERT_TRUE(Cpp::ActivateInterpreter(I).ok());
    StderrCapture Stderr;
    auto R = Cpp::InstantiateTemplateFunctionFromString("no_such_function()");
    EXPECT_EQ(Stderr.take(), "");
    const auto* E = R.getAs<Cpp::CompileError>();
    ASSERT_TRUE(E) << R.message();
    EXPECT_NE(R.message().find("no_such_function"), std::string::npos)
        << R.message();
  }
  EXPECT_TRUE(Cpp::DeleteInterpreter(Last).ok());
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
  ASSERT_TRUE(
      Cpp::Declare(
          "extern \"C\" int undefined_a(); extern \"C\" int undefined_b();")
          .ok());
  ASSERT_TRUE(Cpp::Declare("int calls_a() { return undefined_a(); }").ok());
  ASSERT_TRUE(Cpp::Declare("int calls_b() { return undefined_b(); }").ok());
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
  ASSERT_TRUE(
      Cpp::Declare("template <class T> T past() { T a[2] = {}; return a[2]; }"
                   "extern \"C\" int rand();")
          .ok());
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
  EXPECT_TRUE(Cpp::ActivateInterpreter(InnerInterp).ok());
  auto R = Cpp::InstantiateTemplate(PastTemplate, {PastArg},
                                    /*instantiate_body=*/true);
  HookInstantiated = R.ok();
  DeclaredInInner = Cpp::Declare("#warning nest_w").ok();
  OuterDeleted = Cpp::DeleteInterpreter(OuterInterp).ok();
  EXPECT_TRUE(Cpp::ActivateInterpreter(OuterInterp).ok());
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
  ASSERT_TRUE(Cpp::Declare("extern \"C\" int rand();").ok());
  ASSERT_TRUE(
      Cpp::InsertOrReplaceJitSymbol(
          "rand", static_cast<uint64_t>(TestUtils::BitCastFn<std::uintptr_t>(
                      &InstantiateInAnotherInterpreter)))
          .ok());
  InnerInterp = TestFixture::CreateInterpreter({"-std=c++20"});
  ASSERT_TRUE(InnerInterp);
  ASSERT_TRUE(
      Cpp::Declare("template <class T> T past() { T a[2] = {}; return a[2]; }")
          .ok());
  PastTemplate = Template("past");
  PastArg = VALUE_OF(Cpp::GetType("int")).data;
  ASSERT_TRUE(Cpp::ActivateInterpreter(OuterInterp).ok());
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
  EXPECT_TRUE(Cpp::DeleteInterpreter(InnerInterp).ok());
}

static bool DeletedFromJit = true;
static bool RefusedFromJit = false;
// Runs inside the input of a call, which captures what its interpreter
// reports.
static int DeleteFromJit() {
  auto R = Cpp::DeleteInterpreter();
  DeletedFromJit = R.ok();
  RefusedFromJit = R.reason() == Cpp::UsageError::InvalidArgument;
  return 0;
}

// Code that a call runs cannot delete the interpreter of the call: the
// capture of the call refers to it.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_DeleteWhileCapturing) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "The executor cannot call a function of the test";
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("extern \"C\" int rand();").ok());
  Cpp::InterpRef I = Cpp::GetInterpreter();
  DeletedFromJit = true;
  RefusedFromJit = false;
  ASSERT_TRUE(
      Cpp::InsertOrReplaceJitSymbol(
          "rand", static_cast<uint64_t>(
                      TestUtils::BitCastFn<std::uintptr_t>(&DeleteFromJit)))
          .ok());
  auto R = Cpp::InstantiateTemplateFunctionFromString("rand()");
  EXPECT_FALSE(DeletedFromJit);
  EXPECT_TRUE(RefusedFromJit);
  EXPECT_TRUE(R.reason() == Cpp::UsageError::InvalidArgument) << R.message();
  EXPECT_EQ(Cpp::GetInterpreter().data, I.data);
  // Nor can code that another such call runs, such as Process.
  DeletedFromJit = true;
  RefusedFromJit = false;
  EXPECT_TRUE(Cpp::Process("rand();").ok());
  EXPECT_FALSE(DeletedFromJit);
  EXPECT_TRUE(RefusedFromJit);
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
  DeletedFromJit = Cpp::DeleteInterpreter().ok();
  return 0;
}

// A host may replace the consumer of the engine in code that a call runs. The
// capture of the call refers to it no more: what it took before is dropped,
// not reported through the freed consumer. The interpreter is still in use.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_ReplaceConsumerWhileCapturing) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "The executor cannot call a function of the test";
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("extern \"C\" int rand();").ok());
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
  EXPECT_FALSE(Cpp::Declare("int replaced = no_such_name;").ok());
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
  ASSERT_TRUE(Cpp::Declare("template <class T> T ident(T t) { return t; }"
                           "extern \"C\" int rand();")
                  .ok());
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
  ASSERT_TRUE(Cpp::Process("extern \"C\" int cppinterop_race_target() "
                           "{ return 0; } int cppinterop_race_use = "
                           "cppinterop_race_target();")
                  .ok());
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
  EXPECT_TRUE(
      Cpp::Declare("#if !defined(__CLANG_REPL__) && !defined(__CLING__)\n"
                   "#error neither __CLANG_REPL__ nor __CLING__\n"
                   "#endif\n"
                   "int interpreter_macro_ok;")
          .ok());
}

// The producer of an error is the function of the API that returned it, not
// one that the library calls on the way.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_ProducerOfAnInnerCall) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("template <class T> struct BadCtor {"
                           "  BadCtor() { typename T::type x; } };")
                  .ok());
  Cpp::DeclRef C = VALUE_OF(
      Cpp::InstantiateTemplate(VALUE_OF(Cpp::GetNamed("BadCtor")), {Int}));
  testing::internal::CaptureStderr();
  auto R = Cpp::Construct(C);
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  ASSERT_TRUE(R.getAs<Cpp::InstantiationError>()) << R.message();
  EXPECT_STREQ(R.error().producer(), "Construct");

  // So of GetSizeOfType and Allocate, which size the class through SizeOf's.
  ASSERT_TRUE(Cpp::Declare("template <class T> struct BadSz {"
                           "  typename T::type x; };"
                           "BadSz<int>* bad_sz_i; BadSz<long>* bad_sz_l;")
                  .ok());
  const auto Class = &PointeeType;
  auto Size = Cpp::GetSizeOfType(Class("bad_sz_i"));
  ASSERT_TRUE(Size.getAs<Cpp::InstantiationError>()) << Size.message();
  EXPECT_STREQ(Size.error().producer(), "GetSizeOfType");
  auto Mem = Cpp::Allocate(Cpp::GetScopeFromType(Class("bad_sz_l")));
  ASSERT_TRUE(Mem.getAs<Cpp::InstantiationError>()) << Mem.message();
  EXPECT_STREQ(Mem.error().producer(), "Allocate");
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Usage) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("int variable;").ok());
  // [usage]
  EXPECT_TRUE(Cpp::InstantiateTemplate(nullptr, {Int}).reason() ==
              Cpp::UsageError::InvalidArgument);
  // [usage]
  Cpp::DeclRef Var = VALUE_OF(Cpp::GetNamed("variable"));
  // A parent that is not a scope.
  EXPECT_TRUE(Cpp::LookupDatamember("variable", Var).reason() ==
              Cpp::UsageError::InvalidArgument);
}

// Template arguments are checked before they reach Clang.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_TemplateArguments) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("template <class T, int N = 1> struct TP { T t; };"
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
                           "template <BI3 V> struct TBI {};")
                  .ok());
  const auto Invalid = Cpp::UsageError::InvalidArgument;
  Cpp::DeclRef TP = VALUE_OF(Cpp::GetNamed("TP"));
  void* K = VALUE_OF(Cpp::GetType("K")).data;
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
  void* Unsigned = VALUE_OF(Cpp::GetType("unsigned int")).data;
  Cpp::DeclRef TU = VALUE_OF(Cpp::GetNamed("TU"));
  for (const char* Value : {"-1", "4294967296"})
    EXPECT_TRUE(Cpp::InstantiateTemplate(
                    TU, Args{Cpp::TemplateArgInfo(Unsigned, Value)})
                    .reason() == Invalid)
        << Value;
  for (const char* Value : {"-0", "4294967295"})
    EXPECT_TRUE(Cpp::InstantiateTemplate(
                    TU, Args{Cpp::TemplateArgInfo(Unsigned, Value)})
                    .ok())
        << Value;
  // Of a type of 8 bits, past the values of 7 bits that any builtin holds.
  void* SChar = VALUE_OF(Cpp::GetType("signed char")).data;
  Cpp::DeclRef TS = VALUE_OF(Cpp::GetNamed("TS"));
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(TS, Args{Cpp::TemplateArgInfo(SChar, "128")})
          .reason() == Invalid);
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(TS, Args{Cpp::TemplateArgInfo(SChar, "-128")})
          .ok());
#ifdef __SIZEOF_INT128__
  // Past 64 bits, where the digits are parsed into an APInt.
  ASSERT_TRUE(Cpp::Declare("template <__int128 W> struct TW {};").ok());
  void* Int128 = VALUE_OF(Cpp::GetType("__int128")).data;
  Cpp::DeclRef TW = VALUE_OF(Cpp::GetNamed("TW"));
  for (const char* Value :
       {"18446744073709551616", "-170141183460469231731687303715884105728"})
    EXPECT_TRUE(
        Cpp::InstantiateTemplate(TW, Args{Cpp::TemplateArgInfo(Int128, Value)})
            .ok())
        << Value;
  for (const char* Value : {"170141183460469231731687303715884105728",
                            "-170141183460469231731687303715884105729"})
    EXPECT_TRUE(
        Cpp::InstantiateTemplate(TW, Args{Cpp::TemplateArgInfo(Int128, Value)})
            .reason() == Invalid)
        << Value;
#endif
  // The digits of a builtin other than bool are not enough: an enumeration
  // may be of bool, and a _BitInt narrower than 7 bits.
  Cpp::DeclRef TEB = VALUE_OF(Cpp::GetNamed("TEB"));
  void* EB = VALUE_OF(Cpp::GetType("EB")).data;
  EXPECT_TRUE(Cpp::InstantiateTemplate(TEB, Args{Cpp::TemplateArgInfo(EB, "2")})
                  .reason() == Invalid);
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(TEB, Args{Cpp::TemplateArgInfo(EB, "1")}).ok());
  Cpp::DeclRef TBI = VALUE_OF(Cpp::GetNamed("TBI"));
  void* BI3 = VALUE_OF(Cpp::GetType("BI3")).data;
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(TBI, Args{Cpp::TemplateArgInfo(BI3, "5")})
          .reason() == Invalid);
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(TBI, Args{Cpp::TemplateArgInfo(BI3, "3")}).ok());
  void* Bool = VALUE_OF(Cpp::GetType("bool")).data;
  Cpp::DeclRef TB = VALUE_OF(Cpp::GetNamed("TB"));
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(TB, Args{Cpp::TemplateArgInfo(Bool, "2")})
          .reason() == Invalid);
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(TB, Args{Cpp::TemplateArgInfo(Bool, "1")}).ok());
  // Of an integral or an enumeration type.
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(
          VALUE_OF(Cpp::GetNamed("TC")),
          Args{Cpp::TemplateArgInfo(VALUE_OF(Cpp::GetType("Color")).data, "1")})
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
      Cpp::InstantiateTemplate(VALUE_OF(Cpp::GetNamed("Ptr")), Args{Int})
          .reason() == Cpp::UsageError::InvalidArgument);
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
  EXPECT_EQ(Cpp::describe(Cpp::LookupError::Overloaded),
            "name of several declarations");
  EXPECT_EQ(Cpp::describe(Cpp::UsageError::Deleted), "deleted function");
  EXPECT_EQ(Cpp::describe(Cpp::UsageError::Incomplete), "no definition");
  EXPECT_EQ(Cpp::describe(Cpp::UsageError::Abstract), "abstract class");
}

// The function of a template is not a function that can be called.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_MakeFunctionCallableOfATemplate) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("struct K { template <class T> T tf(T t) { return t; } };")
          .ok());
  std::vector<Cpp::FuncRef> Templates;
  Cpp::GetFunctionTemplatedDecls(VALUE_OF(Cpp::GetNamed("K")), Templates);
  ASSERT_EQ(Templates.size(), 1U);
  Cpp::DeclRef Pattern = Cpp::GetTemplatedDecl(Templates[0].data);
  ASSERT_TRUE(Pattern);
  testing::internal::CaptureStderr();
  auto R = Cpp::MakeFunctionCallable(Cpp::ConstFuncRef(Pattern.data));
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(R.reason() == Cpp::UsageError::InvalidArgument) << R.message();
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_SizeOf) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("struct Fwd; struct Fine { int x = 3; };"
                   "template <class T> struct BadSize { typename T::type x; };"
                   "BadSize<int>* bad_size; template <class T> struct Never;"
                   "Never<int>* never;")
          .ok());
  const auto Pointee = &PointeeScope;
  // struct Fwd; template <class T> struct BadSize { typename T::type x; };
  EXPECT_EQ(VALUE_OF(Cpp::SizeOf(VALUE_OF(Cpp::GetNamed("Fine")))),
            sizeof(int));
  EXPECT_TRUE(Cpp::SizeOf(VALUE_OF(Cpp::GetNamed("Fwd"))).reason() ==
              Cpp::UsageError::Incomplete);
  auto Bad = Cpp::SizeOf(Pointee("bad_size"));
  const auto* E = Bad.getAs<Cpp::InstantiationError>();
  ASSERT_TRUE(E) << Bad.message();
  EXPECT_STREQ(E->Diagnostics.at(0)->Message,
               "type 'int' cannot be used prior to '::' because it has no "
               "members");
  // Clang reports it once; the error stays.
  auto Again = Cpp::SizeOf(Pointee("bad_size"));
  EXPECT_TRUE(Again.getAs<Cpp::InstantiationError>());
  EXPECT_TRUE(Cpp::SizeOf(Pointee("never")).reason() ==
              Cpp::UsageError::Incomplete);
  EXPECT_TRUE(Cpp::SizeOf(nullptr).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::SizeOf(Cpp::GetGlobalScope()).reason() ==
              Cpp::UsageError::InvalidArgument);
}

// A class whose definition is invalid has no layout, also through the
// declaration before it, which GetNamed returns: Clang marks only the
// definition invalid, here for a field of an incomplete type. A silent input
// that fails is not rolled back, and keeps both; a definition that fails in a
// later input than the declaration is not found through it, silent or not.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_SizeOfThroughAForwardDeclaration) {
  ERROR_KINDS_SETUP();
  EXPECT_FALSE(Cpp::Declare("struct FwdBad; struct FwdInc;"
                            "struct FwdBad { FwdInc x; };",
                            /*silent=*/true)
                   .ok());
  Cpp::DeclRef Fwd = VALUE_OF(Cpp::GetNamed("FwdBad"));
  EXPECT_TRUE(Cpp::SizeOf(Fwd).reason() == Cpp::UsageError::InvalidArgument);
}

// A function has no size, nor has an incomplete type, nor an array of
// variable length, which has one only at run time; an array of 0 elements
// has size 0.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_SizeOfTypeWithoutSize) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("using sz_fn = void(int); using sz_unbound = int[];"
                           "using sz_zero = int[0];"
                           "void sz_vla(int n, int (*p)[n]);")
                  .ok());
  EXPECT_TRUE(Cpp::GetSizeOfType(VALUE_OF(Cpp::GetType("sz_fn"))).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::GetSizeOfType(VALUE_OF(Cpp::GetType("void"))).reason() ==
              Cpp::UsageError::Incomplete);
  EXPECT_TRUE(
      Cpp::GetSizeOfType(VALUE_OF(Cpp::GetType("sz_unbound"))).reason() ==
      Cpp::UsageError::Incomplete);
  Cpp::TypeRef Vla =
      Cpp::GetPointeeType(Cpp::GetFunctionArgType(FunctionNamed("sz_vla"), 1));
  ASSERT_TRUE(Vla);
  EXPECT_TRUE(Cpp::GetSizeOfType(Vla).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_EQ(VALUE_OF(Cpp::GetSizeOfType(VALUE_OF(Cpp::GetType("sz_zero")))),
            0U);
  EXPECT_EQ(VALUE_OF(Cpp::GetSizeOfType(VALUE_OF(Cpp::GetType("int")))),
            sizeof(int));
}

// A class that depends on template parameters, such as the pattern of a
// template, has no layout.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_SizeOfDependent) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("template <class T> struct SD { T t; struct In { T i; }; };")
          .ok());
  Cpp::DeclRef Pattern = Cpp::GetTemplatedDecl(VALUE_OF(Cpp::GetNamed("SD")));
  ASSERT_TRUE(Pattern);
  EXPECT_TRUE(Cpp::SizeOf(Pattern).reason() ==
              Cpp::UsageError::InvalidArgument);
  // Nor does a class in it.
  EXPECT_TRUE(Cpp::SizeOf(VALUE_OF(Cpp::GetNamed("In", Pattern))).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::GetSizeOfType(Cpp::GetTypeFromScope(Pattern)).reason() ==
              Cpp::UsageError::InvalidArgument);
  // Nor a template parameter, which is no class.
  Cpp::TypeRef T = Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("t", Pattern)));
  ASSERT_TRUE(T);
  EXPECT_TRUE(Cpp::GetSizeOfType(T).reason() ==
              Cpp::UsageError::InvalidArgument);
  // Nor does a type that is not deduced yet.
  ASSERT_TRUE(Cpp::Declare("auto sd_undeduced();").ok());
  Cpp::TypeRef Auto =
      VALUE_OF(Cpp::GetFunctionReturnType(FunctionNamed("sd_undeduced")));
  EXPECT_TRUE(Cpp::GetSizeOfType(Auto).reason() ==
              Cpp::UsageError::InvalidArgument);
  // Nor one that holds such a type.
  ASSERT_TRUE(Cpp::Declare("auto* sd_undeduced_ptr();").ok());
  Cpp::TypeRef AutoPtr =
      VALUE_OF(Cpp::GetFunctionReturnType(FunctionNamed("sd_undeduced_ptr")));
  EXPECT_TRUE(Cpp::GetSizeOfType(AutoPtr).reason() ==
              Cpp::UsageError::InvalidArgument);
  // A class template name as a placeholder is not deduced only where it
  // depends on template parameters, as the type of a template parameter.
  ASSERT_TRUE(Cpp::Declare("template <class T> struct SDC { constexpr SDC(T) "
                           "{} }; template <SDC V> struct SDN { decltype(V) "
                           "v; };")
                  .ok());
  Cpp::DeclRef SDN = Cpp::GetTemplatedDecl(VALUE_OF(Cpp::GetNamed("SDN")));
  Cpp::TypeRef Ctad = Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("v", SDN)));
  ASSERT_TRUE(Ctad);
  EXPECT_TRUE(Cpp::GetSizeOfType(Ctad).reason() ==
              Cpp::UsageError::InvalidArgument);
  // Nor has such a class the layout that an offset comes from.
  ASSERT_TRUE(Cpp::Declare("struct SDB {};"
                           "template <class T> struct SDD : SDB { T t; };")
                  .ok());
  Cpp::DeclRef SDD = Cpp::GetTemplatedDecl(VALUE_OF(Cpp::GetNamed("SDD")));
  EXPECT_TRUE(
      Cpp::GetBaseClassOffset(SDD, VALUE_OF(Cpp::GetNamed("SDB"))).reason() ==
      Cpp::UsageError::InvalidArgument);
  // But a class is at offset 0 in itself, whatever its layout.
  EXPECT_EQ(VALUE_OF(Cpp::GetBaseClassOffset(SDD, SDD)), 0);
  EXPECT_TRUE(
      Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("t", Pattern))).reason() ==
      Cpp::UsageError::InvalidArgument);
  // Nor has a static data member of a pattern an address, whose initializer
  // depends on template parameters.
  ASSERT_TRUE(Cpp::Declare("template <class T> struct SDS {"
                           "  static inline int s = sizeof(T); };")
                  .ok());
  Cpp::DeclRef SDS = Cpp::GetTemplatedDecl(VALUE_OF(Cpp::GetNamed("SDS")));
  EXPECT_TRUE(
      Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("s", SDS))).reason() ==
      Cpp::UsageError::InvalidArgument);
}

// A field of an anonymous union in an invalid class has no offset: the class
// has no layout.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_OffsetInAnInvalidClass) {
  ERROR_KINDS_SETUP();
  // A silent input that fails is kept.
  EXPECT_FALSE(Cpp::Declare("struct BadOuter { union { int a; }; nope b; };",
                            /*silent=*/true)
                   .ok());
  auto Outer = Cpp::GetNamed("BadOuter");
  ASSERT_TRUE(Outer.ok()) << Outer.message();
  // valueOf takes an rvalue.
  // NOLINTNEXTLINE(performance-move-const-arg)
  auto A = Cpp::GetNamed("a", VALUE_OF(std::move(Outer)));
  ASSERT_TRUE(A.ok()) << A.message();
  // NOLINTNEXTLINE(performance-move-const-arg)
  EXPECT_TRUE(Cpp::GetVariableOffset(VALUE_OF(std::move(A))).reason() ==
              Cpp::UsageError::InvalidArgument);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Construct) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "Construct uses memory of this process, which the executor "
                    "does not see";
  ERROR_KINDS_WRAPPER_SETUP();
  ASSERT_TRUE(
      Cpp::Declare(
          "struct Fwd; struct Abs { virtual void f() = 0; };"
          "struct NoDefault { NoDefault(int); };"
          "struct Gone { Gone() = delete; }; struct Fine { int x = 3; };")
          .ok());
  // [construct]
  // struct Fwd; struct Abs { virtual void f() = 0; };
  // struct Gone { Gone() = delete; };
  EXPECT_TRUE(Cpp::Construct(VALUE_OF(Cpp::GetNamed("Fwd"))).reason() ==
              Cpp::UsageError::Incomplete);
  EXPECT_TRUE(Cpp::Construct(VALUE_OF(Cpp::GetNamed("Abs"))).reason() ==
              Cpp::UsageError::Abstract);
  EXPECT_TRUE(Cpp::Construct(VALUE_OF(Cpp::GetNamed("Gone"))).reason() ==
              Cpp::UsageError::Deleted);
  // [construct]
  EXPECT_TRUE(Cpp::Construct(VALUE_OF(Cpp::GetNamed("NoDefault"))).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::Construct(nullptr).reason() ==
              Cpp::UsageError::InvalidArgument);
  Cpp::DeclRef Fine = VALUE_OF(Cpp::GetNamed("Fine"));
  auto Obj = VALUE_OF(Cpp::Construct(Fine));
  EXPECT_EQ(*static_cast<int*>(Obj.data), 3);
  EXPECT_TRUE(Cpp::Destruct(Obj, Fine).ok());
}

// With and without silent, an error is in the result and nowhere else.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Evaluate) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "Evaluate returns no value out of process, as for "
                    "Interpreter_Evaluate";
  ERROR_KINDS_SETUP();
  auto R = VALUE_OF(Cpp::Evaluate("1 + 2"));
  EXPECT_EQ(R.unbox<int>(), 3);
  auto Bad = Cpp::Evaluate("1 +");
  EXPECT_TRUE(Bad.getAs<Cpp::CompileError>());
  // An input without a value is not an error.
  auto NoValue = VALUE_OF(Cpp::Evaluate("struct EvalNoValue {};"));
  EXPECT_EQ(NoValue.getKind(), Cpp::Box::K_Unspecified);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_EvaluateKeepsNamespaces) {
#ifndef CPPINTEROP_USE_CLING
  GTEST_SKIP() << "clang-repl's IncrementalParser::CleanUpPTU drops a "
                  "namespace that a failed input reopens (#1174)";
#endif
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("namespace EvalNS { int a = 1; }").ok());
  EXPECT_FALSE(Cpp::Evaluate("namespace EvalNS { int b = nope; }").ok());
  auto A = VALUE_OF(Cpp::Evaluate("EvalNS::a"));
  EXPECT_EQ(A.unbox<int>(), 1);
}

// A silent input that fails is kept, as before: the namespace it reopens is
// still there. Inputs that are not silent are rolled back, see above.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_SilentDeclareKeepsNamespaces) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("namespace SilentNS { struct Obj {}; }").ok());
  auto R =
      Cpp::Declare("namespace SilentNS { int b = nope; }", /*silent=*/true);
  ASSERT_TRUE(R.getAs<Cpp::CompileError>()) << R.message();
  EXPECT_EQ(R.message(), "the code does not compile");
  EXPECT_TRUE(Cpp::Declare("namespace SilentNS { Obj* still_there(); }").ok());
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_CompileDoesNotPrint) {
  ERROR_KINDS_SETUP();
  testing::internal::CaptureStderr();
  auto R = Cpp::Declare("int a = nope;");
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_NE(R.message().find("int a = nope;"), std::string::npos);
  testing::internal::CaptureStderr();
  EXPECT_FALSE(Cpp::Declare("int a = nope;", /*silent=*/true).ok());
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  testing::internal::CaptureStderr();
  EXPECT_TRUE(Cpp::Declare("#warning careful\n", /*silent=*/false).ok());
  EXPECT_NE(testing::internal::GetCapturedStderr().find("careful"),
            std::string::npos);
  testing::internal::CaptureStderr();
  EXPECT_TRUE(Cpp::Declare("#warning careful\n", /*silent=*/true).ok());
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
}

// Not on Emscripten, whose JIT reports a link failure as a SystemError (see
// LinkError).
#if !defined(CPPINTEROP_USE_CLING) && !defined(__EMSCRIPTEN__)
// FIXME: cling prints what does not link and fails the input; the error does
// not say what is missing.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_EvaluateLink) {
  // As FunctionReflection_GetFunctionAddress_Unlinked: the failure to link
  // makes the remote dlupdate fail.
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "A failed dlupdate wedges the out-of-process session";
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("int eval_missing();").ok());
  auto R = Cpp::Evaluate("eval_missing()");
  EXPECT_TRUE(R.reason() == Cpp::LinkError::Undefined) << R.message();
}
#endif

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Address) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "the test reads variables through their addresses, which "
                    "are in the executor";
#ifdef __EMSCRIPTEN__
  GTEST_SKIP() << "Emscripten's JIT reports a link failure as a SystemError "
                  "(see LinkError)";
#endif
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("int defined_fn() { return 1; } int undefined_fn();"
                   "extern int undefined_var; int defined_var = 5;"
                   "struct F { int first; int second; F(); }; struct Other {};")
          .ok());
  // int undefined_fn(); extern int undefined_var;
  // struct F { int first; int second; };
  auto Fn = Cpp::GetFunctionAddress(FunctionNamed("undefined_fn"));
  EXPECT_TRUE(Fn.reason() == Cpp::LinkError::Undefined) << Fn.message();
  auto Var = Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("undefined_var")));
  EXPECT_TRUE(Var.reason() == Cpp::LinkError::Undefined) << Var.message();
  // Offset 0 is the place of a first field, not an error.
  Cpp::DeclRef F = VALUE_OF(Cpp::GetNamed("F"));
  auto First =
      VALUE_OF(Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("first", F))));
  EXPECT_EQ(First, 0);
  EXPECT_EQ(
      VALUE_OF(Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("second", F)))),
      (intptr_t)sizeof(int));
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
  auto* DefinedVar = reinterpret_cast<int*>(
      VALUE_OF(Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("defined_var")))));
  ASSERT_NE(DefinedVar, nullptr);
  EXPECT_EQ(*DefinedVar, 5);
  EXPECT_TRUE(Cpp::GetFunctionAddress(FunctionNamed("defined_fn")).ok());
  EXPECT_TRUE(Cpp::GetFunctionAddress("no_such_symbol").reason() ==
              Cpp::LookupError::NotFound);
}

// Not on Emscripten, whose JIT reports a link failure as a SystemError (see
// LinkError).
#if !defined(CPPINTEROP_USE_CLING) && !defined(__EMSCRIPTEN__)
// FIXME: cling prints what does not link and fails the input; the error does
// not say what is missing.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_AddressOfDeferredVariable) {
  // As FunctionReflection_GetFunctionAddress_Unlinked: the failure to link
  // makes the remote dlupdate fail.
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "A failed dlupdate wedges the out-of-process session";
  ERROR_KINDS_SETUP();
  // The first lookup of an address in the process makes the JIT, which runs
  // what is pending and prints its errors (issue #1265): made before the
  // failure, as in VariableReflection_GetVariableOffset_Unlinked.
  ASSERT_TRUE(Cpp::Declare("int deferred_ready = 1;").ok());
  ASSERT_TRUE(
      Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("deferred_ready"))).ok());
  // Emitted only when its address is asked for, and needs what is missing.
  ASSERT_TRUE(Cpp::Declare("int deferred_missing();"
                           "template <class T> struct D {"
                           "  static inline int v = deferred_missing(); };")
                  .ok());
  Cpp::DeclRef Spec = VALUE_OF(Cpp::InstantiateTemplate(
      VALUE_OF(Cpp::GetNamed("D")), {Cpp::TemplateArgInfo(Int)}));
  ASSERT_TRUE(Cpp::IsComplete(Spec));
  testing::internal::CaptureStderr();
  auto Var = Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("v", Spec)));
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  const auto* E = Var.getAs<Cpp::LinkError>();
  ASSERT_TRUE(E) << Var.message();
  ASSERT_EQ(E->Symbols.size(), 1U);
  // As the target mangles it: deferred_missing() or, on Windows,
  // int __cdecl deferred_missing(void).
  EXPECT_NE(VALUE_OF(Cpp::Demangle(*E->Symbols.at(0))).find("deferred_missing"),
            std::string::npos);
}

// What a deferred function needs and is missing, as for a variable above.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_AddressOfDeferredFunction) {
  // As FunctionReflection_GetFunctionAddress_Unlinked: the failure to link
  // makes the remote dlupdate fail.
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "A failed dlupdate wedges the out-of-process session";
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("int deferred_ready = 1;").ok());
  ASSERT_TRUE(
      Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("deferred_ready"))).ok());
  ASSERT_TRUE(
      Cpp::Declare("int deferred_missing();"
                   "inline int deferred_fn() { return deferred_missing(); }")
          .ok());
  testing::internal::CaptureStderr();
  auto Fn = Cpp::GetFunctionAddress(FunctionNamed("deferred_fn"));
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(Fn.reason() == Cpp::LinkError::Undefined) << Fn.message();
}
#endif

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_AddressUsage) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("struct G { int x; G(); }; struct H {}; int g_var;"
                           "void g_gone() = delete;")
                  .ok());
  Cpp::DeclRef G = VALUE_OF(Cpp::GetNamed("G"));
  EXPECT_TRUE(Cpp::GetFunctionAddress(Cpp::FuncRef()).reason() ==
              Cpp::UsageError::InvalidArgument);
  // A deleted function has no code.
  EXPECT_TRUE(Cpp::GetFunctionAddress(FunctionNamed("g_gone")).reason() ==
              Cpp::UsageError::Deleted);
  EXPECT_TRUE(Cpp::GetFunctionAddress(
                  Cpp::FuncRef(VALUE_OF(Cpp::GetNamed("g_var")).data))
                  .reason() == Cpp::UsageError::InvalidArgument);
  // A constructor has no one address.
  EXPECT_TRUE(Cpp::GetFunctionAddress(VALUE_OF(Cpp::GetDefaultConstructor(G)))
                  .reason() == Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::GetVariableOffset(nullptr).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::GetVariableOffset(G).reason() ==
              Cpp::UsageError::InvalidArgument);
  // H does not derive from G.
  EXPECT_TRUE(Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("x", G)),
                                     VALUE_OF(Cpp::GetNamed("H")))
                  .reason() == Cpp::UsageError::InvalidArgument);
  // A field of a base: of one subobject, of several, of a virtual one.
  ASSERT_TRUE(Cpp::Declare("struct OB { int ox; }; struct OP { int pad; };"
                           "struct OL : OP, OB {}; struct OR : OB {};"
                           "struct OD : OL, OR {}; struct OV : virtual OB {};")
                  .ok());
  Cpp::DeclRef OX =
      VALUE_OF(Cpp::GetNamed("ox", VALUE_OF(Cpp::GetNamed("OB"))));
  EXPECT_EQ(VALUE_OF(Cpp::GetVariableOffset(OX, VALUE_OF(Cpp::GetNamed("OL")))),
            static_cast<intptr_t>(sizeof(int)));
  EXPECT_TRUE(
      Cpp::GetVariableOffset(OX, VALUE_OF(Cpp::GetNamed("OD"))).reason() ==
      Cpp::LookupError::Ambiguous);
  EXPECT_TRUE(
      Cpp::GetVariableOffset(OX, VALUE_OF(Cpp::GetNamed("OV"))).reason() ==
      Cpp::UsageError::Unsupported);
}

// Not on Emscripten, whose JIT reports a link failure as a SystemError (see
// LinkError).
#if !defined(CPPINTEROP_USE_CLING) && !defined(__EMSCRIPTEN__)
// FIXME: cling prints what does not link and fails the input; the error does
// not say what is missing.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_ConstructLink) {
  // As FunctionReflection_GetFunctionAddress_Unlinked: the failure to link
  // makes the remote dlupdate fail.
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "A failed dlupdate wedges the out-of-process session";
  ERROR_KINDS_WRAPPER_SETUP();
  ASSERT_TRUE(Cpp::Declare("struct Undef { Undef(); };").ok());
  auto R = Cpp::Construct(VALUE_OF(Cpp::GetNamed("Undef")));
  EXPECT_TRUE(R.reason() == Cpp::LinkError::Undefined) << R.message();
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_LinkDuplicate) {
  // As FunctionReflection_GetFunctionAddress_Unlinked: the failure to link
  // makes the remote dlupdate fail.
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "A failed dlupdate wedges the out-of-process session";
  ERROR_KINDS_SETUP();
  EXPECT_TRUE(
      Cpp::Declare("int a() asm(\"twice\"); int a() { return 1; }").ok());
  auto R = Cpp::Declare("int b() asm(\"twice\"); int b() { return 2; }");
  EXPECT_TRUE(R.reason() == Cpp::LinkError::Duplicate) << R.message();
}
#endif

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_AllocateAndDestruct) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "Construct uses memory of this process, which the executor "
                    "does not see";
  ERROR_KINDS_WRAPPER_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("struct Unmade; struct Made { int x = 7; };"
                   "struct Kept { ~Kept() = delete; };"
                   "struct Undestroyable { ~Undestroyable(); };"
                   "template <class T> struct NoAlloc { typename T::type x; };"
                   "NoAlloc<int>* no_alloc;")
          .ok());
  Cpp::DeclRef Made = VALUE_OF(Cpp::GetNamed("Made"));
  EXPECT_TRUE(Cpp::Allocate(VALUE_OF(Cpp::GetNamed("Unmade"))).reason() ==
              Cpp::UsageError::Incomplete);
  Cpp::DeclRef NoAlloc = Cpp::GetScopeFromType(Cpp::GetPointeeType(
      Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("no_alloc")))));
  ASSERT_TRUE(NoAlloc);
  auto Broken = Cpp::Allocate(NoAlloc);
  EXPECT_TRUE(Broken.getAs<Cpp::InstantiationError>()) << Broken.message();
  EXPECT_TRUE(Cpp::Allocate(nullptr).reason() ==
              Cpp::UsageError::InvalidArgument);
  auto Memory = VALUE_OF(Cpp::Allocate(Made));
  Cpp::Deallocate(Made, Memory);

  auto Obj = VALUE_OF(Cpp::Construct(Made));
  EXPECT_TRUE(Cpp::Destruct(Obj, Made).ok());
  int Storage = 0;
  Cpp::ObjectRef Somewhere(&Storage);
  EXPECT_TRUE(Cpp::Destruct(nullptr, Made).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(
      Cpp::Destruct(Somewhere, VALUE_OF(Cpp::GetNamed("Unmade"))).reason() ==
      Cpp::UsageError::Incomplete);
  EXPECT_TRUE(Cpp::Destruct(Somewhere, VALUE_OF(Cpp::GetNamed("Kept")), false)
                  .reason() == Cpp::UsageError::Deleted);
  // A specialization that does not instantiate has no destructor to call.
  auto NoDtor = Cpp::Destruct(Somewhere, NoAlloc, /*withFree=*/false);
  EXPECT_TRUE(NoDtor.getAs<Cpp::InstantiationError>()) << NoDtor.message();
  // The destructor is declared but defined nowhere: the wrapper does not link,
  // so nothing is called.
  // Not on Emscripten, whose JIT reports a link failure as a SystemError.
#if !defined(CPPINTEROP_USE_CLING) && !defined(__EMSCRIPTEN__)
  // FIXME: cling prints what does not link; the error does not say it.
  auto Unlinked =
      Cpp::Destruct(Somewhere, VALUE_OF(Cpp::GetNamed("Undestroyable")), false);
  EXPECT_TRUE(Unlinked.reason() == Cpp::LinkError::Undefined)
      << Unlinked.message();
#endif
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_LookupByCompleteNameAndDatamember) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("namespace Outer { namespace Inner {"
                   "  struct Rec { int field; static int shared; void method();"
                   "    void over(); void over(int); };"
                   "} }"
                   "struct LA { int x; }; struct LB { int x; };"
                   "struct LC : LA, LB {};")
          .ok());
  auto Rec = VALUE_OF(Cpp::GetScopeFromCompleteName("Outer::Inner::Rec"));
  EXPECT_TRUE(Cpp::GetScopeFromCompleteName("Outer::Nope::Rec").reason() ==
              Cpp::LookupError::NotFound);
  // A part that names no scope, here a typedef of int.
  ASSERT_TRUE(Cpp::Declare("typedef int LInt;").ok());
  EXPECT_TRUE(Cpp::GetScopeFromCompleteName("LInt::x").reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::LookupDatamember("field", Rec).ok());
  EXPECT_TRUE(Cpp::LookupDatamember("nope", Rec).reason() ==
              Cpp::LookupError::NotFound);
  EXPECT_TRUE(Cpp::LookupDatamember("method", Rec).reason() ==
              Cpp::LookupError::WrongKind);
  // A static data member is a variable, not a field.
  EXPECT_TRUE(Cpp::LookupDatamember("shared", Rec).reason() ==
              Cpp::LookupError::WrongKind);
  // Several functions are not a data member either.
  EXPECT_TRUE(Cpp::LookupDatamember("over", Rec).reason() ==
              Cpp::LookupError::WrongKind);
  // Only the class itself is searched, not its bases.
  EXPECT_TRUE(
      Cpp::LookupDatamember("x", VALUE_OF(Cpp::GetNamed("LC"))).reason() ==
      Cpp::LookupError::NotFound);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_BaseClassOffset) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare(
          "struct Fwd; struct Root { int r; };"
          "struct Left : Root { int l; }; struct Right : Root { int r2; };"
          "struct Diamond : Left, Right {};"
          "struct VLeft : virtual Root { int l; };"
          "struct VRight : virtual Root { int r2; };"
          "struct VDiamond : VLeft, VRight {};")
          .ok());
  const auto Named = &DeclNamed;
  EXPECT_TRUE(Cpp::GetBaseClassOffset(Named("Fwd"), Named("Root")).reason() ==
              Cpp::UsageError::Incomplete);
  // Two Root subobjects: there is no single offset.
  EXPECT_TRUE(
      Cpp::GetBaseClassOffset(Named("Diamond"), Named("Root")).reason() ==
      Cpp::LookupError::Ambiguous);
  EXPECT_TRUE(Cpp::GetBaseClassOffset(Named("Diamond"), Named("Right")).ok());
  // One shared virtual Root.
  EXPECT_TRUE(Cpp::GetBaseClassOffset(Named("VDiamond"), Named("Root")).ok());
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Libraries) {
#ifdef __EMSCRIPTEN__
  GTEST_SKIP() << "Emscripten's libraries are files that it preloads, see "
                  "DynamicLibraryManager_BasicSymbolLookup; LookupLibrary of "
                  "another name traps there";
#endif
  ERROR_KINDS_SETUP();
  EXPECT_TRUE(Cpp::LookupLibrary("cppinterop-no-such-library").reason() ==
              Cpp::LookupError::NotFound);
  EXPECT_TRUE(Cpp::UnloadLibrary("cppinterop-no-such-library").reason() ==
              Cpp::LookupError::NotFound);
  EXPECT_TRUE(Cpp::SearchLibrariesForSymbol("cppinterop_no_such_symbol",
                                            /*search_system=*/false)
                  .reason() == Cpp::LookupError::NotFound);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_TemplateFunctionFromString) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("template <class T> T twice(T x) { return x + x; }"
                           "int plain_variable = 1;")
                  .ok());
  auto Fn = VALUE_OF(Cpp::InstantiateTemplateFunctionFromString("twice<int>"));
  EXPECT_EQ(Cpp::GetFunctionNumArgs(Fn), 1U);
  auto Bad = Cpp::InstantiateTemplateFunctionFromString("twice<nope>");
  EXPECT_TRUE(Bad.getAs<Cpp::CompileError>()) << Bad.message();
  EXPECT_TRUE(
      Cpp::InstantiateTemplateFunctionFromString("plain_variable").reason() ==
      Cpp::UsageError::InvalidArgument);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_DefinitionsAndSpecialMembers) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare(
          "struct Fwd; struct Full {};"
          "template <class T> struct Breaks { static_assert(sizeof(T) == 0); };"
          "Breaks<int>* breaks_ptr;"
          "struct NoDefault { NoDefault(int); };"
          "struct GoneCtor { GoneCtor() = delete; };"
          "struct GoneDtor { ~GoneDtor() = delete; };"
          "struct Base {}; struct Derived : Base {};"
          "int declared_only(); namespace Space {}"
          "template <class T> T no_body(T);"
          "template <class T> struct NBase {};"
          "template <class T> struct NDerived : NBase<T> {};"
          "NDerived<int>* nd_ptr;")
          .ok());
  const auto Named = &DeclNamed;

  // GetOrForceDefinition
  EXPECT_TRUE(Cpp::GetOrForceDefinition(Named("Full")).ok());
  EXPECT_TRUE(Cpp::GetOrForceDefinition(Named("Fwd")).reason() ==
              Cpp::UsageError::Incomplete);
  EXPECT_TRUE(
      Cpp::GetOrForceDefinition(FunctionNamed("declared_only").data).reason() ==
      Cpp::UsageError::Incomplete);
  EXPECT_TRUE(Cpp::GetOrForceDefinition(Named("Space")).reason() ==
              Cpp::UsageError::InvalidArgument);
  // A specialization of a template without a body has nothing to
  // instantiate, and stays valid for later calls.
  Cpp::DeclRef NoBody = VALUE_OF(Cpp::InstantiateTemplate(
      Template("no_body"), {Cpp::TemplateArgInfo(Int)}));
  EXPECT_TRUE(Cpp::GetOrForceDefinition(NoBody).reason() ==
              Cpp::UsageError::Incomplete);
  EXPECT_FALSE(Cpp::unwrap<clang::Decl>(NoBody)->isInvalidDecl());
  EXPECT_TRUE(Cpp::GetOrForceDefinition(nullptr).reason() ==
              Cpp::UsageError::InvalidArgument);
  Cpp::DeclRef Specialization = Cpp::GetScopeFromType(
      Cpp::GetPointeeType(Cpp::GetVariableType(Named("breaks_ptr"))));
  ASSERT_TRUE(Specialization);
  auto Broken = Cpp::GetOrForceDefinition(Specialization);
  EXPECT_TRUE(Broken.getAs<Cpp::InstantiationError>()) << Broken.message();
  // The class queries return why it does not instantiate, or, without room
  // for an Error, that its definition is invalid.
  const auto Kept = [](const auto& R) {
    return R.template getAs<Cpp::InstantiationError>() != nullptr;
  };
  EXPECT_TRUE(Kept(Cpp::GetDefaultConstructor(Specialization)));
  EXPECT_TRUE(Kept(Cpp::GetDestructor(Specialization)));
  EXPECT_TRUE(Kept(Cpp::GetBaseClassOffset(Specialization, Named("Base"))));
  const auto Invalid = Cpp::UsageError::InvalidArgument;
  EXPECT_TRUE(Cpp::GetBaseClass(Specialization, 0).reason() == Invalid);
  // Nothing is visible in it, not even its own name.
  EXPECT_FALSE(Cpp::IsVisibleName("Breaks", Specialization));
  EXPECT_TRUE(Cpp::IsVisibleName("Full", Named("Full")));
  // GetNumBases instantiates a specialization as SizeOf does, implicitly: an
  // explicit instantiation definition would instantiate every member too.
  Cpp::DeclRef Derived = PointeeScope("nd_ptr");
  EXPECT_EQ(Cpp::GetNumBases(Derived), 1U);
  EXPECT_EQ(llvm::cast<clang::ClassTemplateSpecializationDecl>(
                Cpp::unwrap<clang::Decl>(Derived))
                ->getSpecializationKind(),
            clang::TSK_ImplicitInstantiation);
  EXPECT_TRUE(Cpp::GetNamed("x", Specialization).reason() == Invalid);
  EXPECT_TRUE(Cpp::GetBaseClassOffset(nullptr, Named("Base")).reason() ==
              Cpp::UsageError::InvalidArgument);

  // GetDefaultConstructor: a class without one gives nothing.
  EXPECT_TRUE(VALUE_OF(Cpp::GetDefaultConstructor(Named("Full"))));
  auto None = VALUE_OF(Cpp::GetDefaultConstructor(Named("NoDefault")));
  EXPECT_FALSE(None);
  // A deleted one is returned, as is: calling it is what fails.
  Cpp::FuncRef GoneCtor =
      VALUE_OF(Cpp::GetDefaultConstructor(Named("GoneCtor")));
  EXPECT_TRUE(GoneCtor);
  EXPECT_TRUE(Cpp::IsFunctionDeleted(GoneCtor));
  EXPECT_TRUE(Cpp::MakeFunctionCallable(GoneCtor).reason() ==
              Cpp::UsageError::Deleted);
  EXPECT_TRUE(Cpp::GetDefaultConstructor(Named("Space")).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::GetDefaultConstructor(Named("Fwd")).reason() ==
              Cpp::UsageError::Incomplete);

  // GetDestructor: as SizeOf, a class without a definition is incomplete.
  EXPECT_TRUE(VALUE_OF(Cpp::GetDestructor(Named("Full"))));
  EXPECT_TRUE(Cpp::GetDestructor(Named("Fwd")).reason() ==
              Cpp::UsageError::Incomplete);
  EXPECT_TRUE(Cpp::SizeOf(Named("Fwd")).reason() ==
              Cpp::UsageError::Incomplete);
  Cpp::FuncRef GoneDtor = VALUE_OF(Cpp::GetDestructor(Named("GoneDtor")));
  EXPECT_TRUE(GoneDtor);
  EXPECT_TRUE(Cpp::IsFunctionDeleted(GoneDtor));
  EXPECT_TRUE(
      Cpp::GetDestructor(FunctionNamed("declared_only").data).reason() ==
      Cpp::UsageError::InvalidArgument);

  // GetBaseClass
  EXPECT_EQ(VALUE_OF(Cpp::GetBaseClass(Named("Derived"), 0)), Named("Base"));
  EXPECT_TRUE(Cpp::GetBaseClass(Named("Derived"), 1).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::GetBaseClass(Named("Fwd"), 0).reason() ==
              Cpp::UsageError::Incomplete);
  EXPECT_TRUE(Cpp::GetBaseClass(Named("Space"), 0).reason() ==
              Cpp::UsageError::InvalidArgument);
}

// Where there is no class: a null handle is an invalid argument.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_NoClass) {
  ERROR_KINDS_SETUP();
  const auto Invalid = Cpp::UsageError::InvalidArgument;
  EXPECT_EQ(Cpp::GetNumBases(nullptr), 0U);
  EXPECT_TRUE(Cpp::GetBaseClass(nullptr, 0).reason() == Invalid);
  EXPECT_TRUE(Cpp::GetDefaultConstructor(nullptr).reason() == Invalid);
  EXPECT_TRUE(Cpp::GetDestructor(nullptr).reason() == Invalid);
  EXPECT_TRUE(Cpp::GetFunctionReturnType(nullptr).reason() == Invalid);
  ASSERT_TRUE(Cpp::Declare("namespace NcSpace {}").ok());
  // A name of something that is no type.
  EXPECT_TRUE(Cpp::GetType("NcSpace").reason() == Cpp::LookupError::WrongKind);
  // A name of something that has a type, such as a function.
  ASSERT_TRUE(Cpp::Declare("int nc_fn(double);").ok());
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("nc_fn"))),
            "int (double)");
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_InterpreterManagement) {
  ERROR_KINDS_SETUP();
  Cpp::InterpRef Current = Cpp::GetInterpreter();
  int NotAnInterpreter = 0;
  Cpp::InterpRef Untracked{static_cast<void*>(&NotAnInterpreter)};
  EXPECT_TRUE(Cpp::ActivateInterpreter(Current).ok());
  EXPECT_TRUE(Cpp::ActivateInterpreter(nullptr).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::ActivateInterpreter(Untracked).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::DeleteInterpreter(Untracked).reason() ==
              Cpp::UsageError::InvalidArgument);
  // Not while another interpreter is registered. What a host passes is its
  // own interpreter: with clang-repl a clang::Interpreter, here the one that
  // the current interpreter wraps.
#ifdef CPPINTEROP_USE_CLING
  Cpp::InterpRef Host = Current;
#else
  clang::Interpreter& Inner = *static_cast<compat::Interpreter*>(Current.data);
  Cpp::InterpRef Host{static_cast<void*>(&Inner)};
#endif
  EXPECT_TRUE(Cpp::UseExternalInterpreter(Host).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_TRUE(Cpp::UseExternalInterpreter(nullptr).reason() ==
              Cpp::UsageError::InvalidArgument);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_SystemCompiler) {
  ERROR_KINDS_SETUP();
  testing::internal::CaptureStderr(); // what the shell says of the compiler
  EXPECT_TRUE(Cpp::DetectResourceDir(nullptr).reason() ==
              Cpp::UsageError::InvalidArgument);
  auto NoClang = Cpp::DetectResourceDir("cppinterop-no-such-compiler");
  EXPECT_TRUE(NoClang.getAs<Cpp::SystemError>()) << NoClang.message();

  std::vector<std::string> Paths;
  EXPECT_TRUE(Cpp::DetectSystemCompilerIncludePaths(Paths, "").reason() ==
              Cpp::UsageError::InvalidArgument);
  auto NoCompiler = Cpp::DetectSystemCompilerIncludePaths(
      Paths, "cppinterop-no-such-compiler");
#if defined(_WIN32) || defined(__EMSCRIPTEN__)
  EXPECT_TRUE(NoCompiler.reason() == Cpp::UsageError::Unsupported);
#else
  EXPECT_TRUE(NoCompiler.getAs<Cpp::SystemError>()) << NoCompiler.message();
#endif
  EXPECT_TRUE(Paths.empty());
  testing::internal::GetCapturedStderr();
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_Strings) {
  ERROR_KINDS_SETUP();
  // A name as the target mangles it, of Microsoft on Windows and of Itanium
  // elsewhere: void cppinterop_demangled(int).
#ifdef _WIN32
  const char* Mangled = "?cppinterop_demangled@@YAXH@Z";
#else
  const char* Mangled = "_Z20cppinterop_demangledi";
#endif
  const std::string Demangled = VALUE_OF(Cpp::Demangle(Mangled));
  EXPECT_NE(Demangled.find("cppinterop_demangled"), std::string::npos)
      << Demangled;
  EXPECT_TRUE(Cpp::Demangle("not a mangled name").reason() ==
              Cpp::UsageError::InvalidArgument);

  EXPECT_TRUE(Cpp::ObjToString(Cpp::Box{}).reason() ==
              Cpp::UsageError::InvalidArgument);
  // A value without its type.
  EXPECT_TRUE(Cpp::ObjToString(Cpp::Box::Create(42)).reason() ==
              Cpp::UsageError::InvalidArgument);
  // An object behind ops of the caller, whose pointer need not be the object.
  static const Cpp::Box::ObjectOps ForeignOps = {[](void*) noexcept {},
                                                 [](void*) noexcept {}};
  static int ForeignObj = 42;
  EXPECT_TRUE(
      Cpp::ObjToString(Cpp::Box::AdoptObject(&ForeignObj, &ForeignOps, Int))
          .reason() == Cpp::UsageError::InvalidArgument);
#ifndef CPPINTEROP_USE_CLING
  // clang-repl has no value printer for an object of a given type.
  EXPECT_TRUE(Cpp::ObjToString(Cpp::Box::Create(42, Int)).reason() ==
              Cpp::UsageError::Unsupported);
#endif

  std::vector<std::string> Completions;
  EXPECT_TRUE(Cpp::CodeComplete(Completions, nullptr).reason() ==
              Cpp::UsageError::InvalidArgument);
}

// A specialization whose body does not compile is why it gets no wrapper,
// the second time too, when Clang no longer reports it.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_MakeFunctionCallableOfABadBody) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("template <class T> int bad_body(T t) { return t.nope; }")
          .ok());
  auto Spec = VALUE_OF(Cpp::InstantiateTemplate(Template("bad_body"),
                                                {Cpp::TemplateArgInfo(Int)}));
  testing::internal::CaptureStderr();
  auto First = Cpp::MakeFunctionCallable(Cpp::ConstFuncRef(Spec.data));
  auto Again = Cpp::MakeFunctionCallable(Cpp::ConstFuncRef(Spec.data));
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(First.getAs<Cpp::InstantiationError>()) << First.message();
  EXPECT_TRUE(Again.getAs<Cpp::InstantiationError>()) << Again.message();
#ifndef CPPINTEROP_USE_CLING
  // The first error, with Clang's diagnostics. FIXME: cling keeps none.
  EXPECT_EQ(Again.message(), First.message());
#endif
}

// A predicate that instantiates first: the diagnostics that Clang reports
// then are not lost to the call that returns the error.
TYPED_TEST(CPPINTEROP_TEST_MODE,
           ErrorKinds_InstantiationErrorKeepsDiagnostics) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("template <class T> struct KD {"
                           "  typename T::nope x; }; KD<int>* kd;")
                  .ok());
  Cpp::DeclRef Spec = Cpp::GetScopeFromType(
      Cpp::GetPointeeType(Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("kd")))));
  testing::internal::CaptureStderr();
  EXPECT_FALSE(Cpp::IsComplete(Spec));
  auto Size = Cpp::SizeOf(Spec);
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  ASSERT_TRUE(Size.getAs<Cpp::InstantiationError>()) << Size.message();
#ifndef CPPINTEROP_USE_CLING
  // FIXME: with cling, the error has no diagnostics.
  EXPECT_NE(Size.message().find("cannot be used prior to '::'"),
            std::string::npos)
      << Size.message();
#endif
}

// As above, for a member class of a specialization, which SizeOf instantiates
// as it does a specialization.
TYPED_TEST(CPPINTEROP_TEST_MODE,
           ErrorKinds_MemberClassInstantiationErrorKeepsDiagnostics) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("template <class T> struct MO {"
                           "  struct In { typename T::nope x; }; };"
                           "MO<int>::In* mi;")
                  .ok());
  Cpp::DeclRef In = Cpp::GetScopeFromType(
      Cpp::GetPointeeType(Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("mi")))));
  testing::internal::CaptureStderr();
  EXPECT_EQ(Cpp::GetNumBases(In), 0U);
  auto Size = Cpp::SizeOf(In);
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  ASSERT_TRUE(Size.getAs<Cpp::InstantiationError>()) << Size.message();
#ifndef CPPINTEROP_USE_CLING
  // FIXME: with cling, the error has no diagnostics.
  EXPECT_NE(Size.message().find("cannot be used prior to '::'"),
            std::string::npos)
      << Size.message();
#endif
}

// A member class of a specialization that compiles is complete, and has its
// members, before anything instantiated it.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_MemberClassQueries) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("template <class T> struct MQ {"
                           "  struct In { T x; void m(); }; };"
                           "MQ<int>::In* mq;")
                  .ok());
  Cpp::DeclRef In = Cpp::GetScopeFromType(
      Cpp::GetPointeeType(Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("mq")))));
  ASSERT_TRUE(In);
  EXPECT_TRUE(Cpp::IsComplete(In));
  std::vector<Cpp::FuncRef> Methods;
  Cpp::GetClassMethods(In, Methods);
  EXPECT_FALSE(Methods.empty());
  EXPECT_TRUE(Cpp::SizeOf(In).ok());
}

// As above, when IsTypeDerivedFrom instantiates the member class first.
TYPED_TEST(CPPINTEROP_TEST_MODE,
           ErrorKinds_DerivedFromKeepsInstantiationError) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("struct DB {};"
                           "template <class T> struct DO {"
                           "  struct In { typename T::nope x; }; };"
                           "DO<int>::In* di;")
                  .ok());
  Cpp::DeclRef In = Cpp::GetScopeFromType(
      Cpp::GetPointeeType(Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("di")))));
  Cpp::TypeRef Base = Cpp::GetTypeFromScope(VALUE_OF(Cpp::GetNamed("DB")));
  testing::internal::CaptureStderr();
  EXPECT_FALSE(Cpp::IsTypeDerivedFrom(Cpp::GetTypeFromScope(In), Base));
  auto Size = Cpp::SizeOf(In);
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  ASSERT_TRUE(Size.getAs<Cpp::InstantiationError>()) << Size.message();
#ifndef CPPINTEROP_USE_CLING
  // FIXME: with cling, the error has no diagnostics.
  EXPECT_NE(Size.message().find("cannot be used prior to '::'"),
            std::string::npos)
      << Size.message();
#endif
}

// A function template specialization whose body failed: InstantiateTemplate
// returns its first error again, with Clang's diagnostics, although
// deduction now fails on the invalid specialization.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_InstantiateTemplateOfAFailedBody) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("template <class T> int bad_body(T) { return T::nope; }")
          .ok());
  Cpp::DeclRef Tmpl = Template("bad_body");
  auto First = Cpp::InstantiateTemplate(Tmpl, {Int}, /*instantiate_body=*/true);
  ASSERT_TRUE(First.getAs<Cpp::InstantiationError>()) << First.message();
  auto Again = Cpp::InstantiateTemplate(Tmpl, {Int}, /*instantiate_body=*/true);
  ASSERT_TRUE(Again.getAs<Cpp::InstantiationError>()) << Again.message();
#ifndef CPPINTEROP_USE_CLING
  // cling undoes the failed input, and instantiates and reports again.
  EXPECT_EQ(Again.message(), First.message());
#endif
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_InstantiationErrorIsKept) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("template <class T> struct Bad { typename T::nope x; };"
                   "Bad<int>* b1; Bad<char>* b2; Bad<long>* b3;"
                   "template <class T> struct Outer {"
                   "  struct In { typename T::nope x; }; };"
                   "Outer<int>::In* in;")
          .ok());
  const auto Spec = &PointeeScope;
  testing::internal::CaptureStderr();
  EXPECT_FALSE(Cpp::IsComplete(Spec("b1")));
  EXPECT_FALSE(Cpp::IsComplete(Spec("b1")));
  auto Size1 = Cpp::SizeOf(Spec("b1"));
  EXPECT_TRUE(Size1.getAs<Cpp::InstantiationError>()) << Size1.message();
  EXPECT_EQ(Cpp::GetNumBases(Spec("b2")), 0U);
  auto Size2 = Cpp::SizeOf(Spec("b2"));
  EXPECT_TRUE(Size2.getAs<Cpp::InstantiationError>()) << Size2.message();
  std::vector<Cpp::FuncRef> Methods;
  Cpp::GetClassMethods(Spec("b3"), Methods);
  EXPECT_TRUE(Methods.empty());
  auto Size3 = Cpp::SizeOf(Spec("b3"));
  EXPECT_TRUE(Size3.getAs<Cpp::InstantiationError>()) << Size3.message();
  // A member class of a specialization is instantiated too, and says why it
  // does not on every call.
  auto In = Cpp::GetOrForceDefinition(Spec("in"));
  EXPECT_TRUE(In.getAs<Cpp::InstantiationError>()) << In.message();
  EXPECT_EQ(Cpp::GetNumBases(Spec("in")), 0U);
  auto InAgain = Cpp::GetOrForceDefinition(Spec("in"));
  EXPECT_TRUE(InAgain.getAs<Cpp::InstantiationError>()) << InAgain.message();
  EXPECT_FALSE(Cpp::IsComplete(Spec("in")));
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(Cpp::Declare("int after_bad = 1;").ok());
}

// A typedef of a class is a parent that names the class, as for GetNamed.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_FunctionTemplateOfATypedef) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("struct TdC { template <class T> void tdft(T); };"
                           "typedef TdC TdTC;")
                  .ok());
  EXPECT_TRUE(
      Cpp::ExistsFunctionTemplate("tdft", VALUE_OF(Cpp::GetNamed("TdC"))));
  EXPECT_TRUE(
      Cpp::ExistsFunctionTemplate("tdft", VALUE_OF(Cpp::GetNamed("TdTC"))));
}

// A parent that is not a scope has no members, as for GetNamed; a class
// named by another of its declarations is the same class.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_ParentKinds) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("int gv; int a; template <class T> void ft(T);"
                           "struct F; struct F { int y; };")
                  .ok());
  Cpp::DeclRef Var = VALUE_OF(Cpp::GetNamed("gv"));
  EXPECT_TRUE(Cpp::ExistsFunctionTemplate("ft"));
  EXPECT_FALSE(Cpp::ExistsFunctionTemplate("ft", Var));
  EXPECT_TRUE(Cpp::LookupDatamember("a", Var).reason() ==
              Cpp::UsageError::InvalidArgument);
  Cpp::DeclRef FirstF = VALUE_OF(Cpp::GetNamed("F"));
  Cpp::DeclRef DefF = VALUE_OF(Cpp::GetOrForceDefinition(FirstF));
  ASSERT_NE(FirstF.data, DefF.data);
  EXPECT_TRUE(Cpp::IsSubclass(FirstF, DefF));
  EXPECT_FALSE(Cpp::IsSubclass(nullptr, nullptr));
  EXPECT_FALSE(Cpp::IsSubclass(Var, Var));
  Cpp::DeclRef Y = VALUE_OF(Cpp::LookupDatamember("y", DefF));
  ASSERT_TRUE(Cpp::Declare("typedef F TF;").ok());
  // A typedef of a class names the class.
  EXPECT_TRUE(Cpp::IsSubclass(VALUE_OF(Cpp::GetNamed("TF")),
                              VALUE_OF(Cpp::GetNamed("TF"))));
  EXPECT_TRUE(Cpp::IsSubclass(VALUE_OF(Cpp::GetNamed("TF")), FirstF));
  EXPECT_EQ(VALUE_OF(Cpp::LookupDatamember("y", VALUE_OF(Cpp::GetNamed("TF")))),
            Y);
  EXPECT_EQ(VALUE_OF(Cpp::GetVariableOffset(Y, DefF)), 0);
  EXPECT_EQ(VALUE_OF(Cpp::GetVariableOffset(Y, VALUE_OF(Cpp::GetNamed("TF")))),
            0);
  EXPECT_TRUE(Cpp::GetVariableOffset(Y, Var).reason() ==
              Cpp::UsageError::InvalidArgument);
  // Of a variable, the parent is the scope it was found in.
  EXPECT_TRUE(Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("a")),
                                     Cpp::GetGlobalScope())
                  .ok());
}

// The address of a function whose body does not instantiate is its
// InstantiationError, not a missing symbol.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_AddressOfUninstantiable) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("template <class T> int fb(T t) { return t.nope; }").ok());
  std::vector<Cpp::FuncRef> Fb;
  Cpp::GetClassTemplatedMethods("fb", Cpp::GetGlobalScope(), Fb);
  ASSERT_EQ(Fb.size(), 1U);
  std::vector<Cpp::TemplateArgInfo> IntArgs = {
      VALUE_OF(Cpp::GetType("int")).data};
  auto Spec =
      VALUE_OF(Cpp::InstantiateTemplate(Cpp::DeclRef(Fb[0].data), IntArgs,
                                        /*instantiate_body=*/false));
  auto Address = Cpp::GetFunctionAddress(Cpp::FuncRef(Spec.data));
  EXPECT_TRUE(Address.getAs<Cpp::InstantiationError>()) << Address.message();
}

#ifdef __linux__
// A specialization of a template without a body here can be defined
// elsewhere, as in a library: its address is that symbol's, and nothing is
// instantiated. The asm label gives a function lib_fn<int>'s Itanium name.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_AddressOfBodilessTemplate) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(
      Cpp::Declare("template <class T> int lib_fn(T);"
                   "int lib_fn_impl(int x) __asm__(\"_Z6lib_fnIiEiT_\");"
                   "int lib_fn_impl(int x) { return x + 1; }")
          .ok());
  std::vector<Cpp::FuncRef> Fn;
  Cpp::GetClassTemplatedMethods("lib_fn", Cpp::GetGlobalScope(), Fn);
  ASSERT_EQ(Fn.size(), 1U);
  std::vector<Cpp::TemplateArgInfo> IntArgs = {
      VALUE_OF(Cpp::GetType("int")).data};
  auto Spec =
      VALUE_OF(Cpp::InstantiateTemplate(Cpp::DeclRef(Fn[0].data), IntArgs,
                                        /*instantiate_body=*/false));
  void* Impl = VALUE_OF(Cpp::GetFunctionAddress(
      Cpp::FuncRef(VALUE_OF(Cpp::GetNamed("lib_fn_impl")).data)));
  for (int Call = 0; Call < 2; ++Call) {
    auto* Address = VALUE_OF(Cpp::GetFunctionAddress(Cpp::FuncRef(Spec.data)));
    EXPECT_EQ(Address, Impl);
  }
}

// So is that of a member function of a class template specialization, as
// from a library, whose body would not compile: it is not instantiated.
TYPED_TEST(CPPINTEROP_TEST_MODE,
           ErrorKinds_AddressOfLinkedMemberSpecialization) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("template <class T> struct LibMS {"
                           "  int f() { return T::nope; } };"
                           "LibMS<int> lib_ms;"
                           "int lib_ms_impl() __asm__(\"_ZN5LibMSIiE1fEv\");"
                           "int lib_ms_impl() { return 7; }")
                  .ok());
  Cpp::DeclRef Class = Cpp::GetScopeFromType(
      Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("lib_ms"))));
  ASSERT_TRUE(Class);
  void* Impl = VALUE_OF(Cpp::GetFunctionAddress(
      Cpp::FuncRef(VALUE_OF(Cpp::GetNamed("lib_ms_impl")).data)));
  auto Address = Cpp::GetFunctionAddress(
      Cpp::FuncRef(VALUE_OF(Cpp::GetNamed("f", Class)).data));
  ASSERT_TRUE(Address.ok()) << Address.message();
  EXPECT_EQ(VALUE_OF(std::move(Address)), Impl);
}
#endif

// A constructor is refused before its body is instantiated, here a body that
// does not compile.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_AddressOfConstructor) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("template <class T> struct BadCtor {"
                           "  BadCtor() { T::nope(); } };"
                           "BadCtor<int>* bad_ctor;")
                  .ok());
  Cpp::DeclRef Spec = Cpp::GetScopeFromType(Cpp::GetPointeeType(
      Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("bad_ctor")))));
  ASSERT_TRUE(Spec);
  auto Ctor = VALUE_OF(Cpp::GetDefaultConstructor(Spec));
  ASSERT_TRUE(Ctor);
  testing::internal::CaptureStderr();
  auto Address = Cpp::GetFunctionAddress(Ctor);
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(Address.reason() == Cpp::UsageError::InvalidArgument)
      << Address.message();
  // And a destructor.
  auto Dtor = VALUE_OF(Cpp::GetDestructor(Spec));
  ASSERT_TRUE(Dtor);
  EXPECT_TRUE(Cpp::GetFunctionAddress(Dtor).reason() ==
              Cpp::UsageError::InvalidArgument);
}

// Construct calls a constructor without arguments.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_ConstructArguments) {
  if (TestFixture::IsOutOfProcess())
    GTEST_SKIP() << "Construct uses memory of this process, which the executor "
                    "does not see";
  ERROR_KINDS_WRAPPER_SETUP();
  ASSERT_TRUE(Cpp::Declare("struct NeedsArg { NeedsArg(int); };"
                           "struct Plain {};"
                           "struct Abs { Abs(); virtual void f() = 0; };")
                  .ok());
  auto CtorOf = [](const char* Class) {
    std::vector<Cpp::FuncRef> Methods;
    Cpp::GetClassMethods(VALUE_OF(Cpp::GetNamed(Class)), Methods);
    for (Cpp::FuncRef M : Methods)
      if (Cpp::IsConstructor(M))
        return Cpp::DeclRef(M.data);
    return Cpp::DeclRef(nullptr);
  };
  const auto Invalid = Cpp::UsageError::InvalidArgument;
  EXPECT_TRUE(Cpp::Construct(CtorOf("NeedsArg")).reason() == Invalid);
  EXPECT_TRUE(
      Cpp::Construct(VALUE_OF(Cpp::GetNamed("Plain")), nullptr, 0).reason() ==
      Invalid);
  EXPECT_TRUE(Cpp::Construct(CtorOf("Abs")).reason() ==
              Cpp::UsageError::Abstract);
  // A default constructor, given as such, makes an array.
  ASSERT_TRUE(Cpp::Declare("struct DefC { DefC() {} };").ok());
  auto Array = VALUE_OF(Cpp::Construct(CtorOf("DefC"), nullptr, 2));
  EXPECT_TRUE(
      Cpp::Destruct(Array, VALUE_OF(Cpp::GetNamed("DefC")), true, 2).ok());

  // The constructor that InhD inherits from InhB(int = 1) takes no argument,
  // but is no default constructor: an array would be made by InhD().
  ASSERT_TRUE(Cpp::Declare("struct InhB { InhB(int = 1) {} };"
                           "struct InhD : InhB { using InhB::InhB; };")
                  .ok());
  Cpp::DeclRef Inheriting = nullptr;
  std::vector<Cpp::FuncRef> Methods;
  Cpp::GetClassMethods(VALUE_OF(Cpp::GetNamed("InhD")), Methods);
  for (Cpp::FuncRef M : Methods)
    if (Cpp::IsConstructor(M) && Cpp::GetFunctionNumArgs(M) == 1 &&
        Cpp::GetTypeAsString(Cpp::GetFunctionArgType(M, 0)) == "int")
      Inheriting = Cpp::DeclRef(M.data);
  ASSERT_TRUE(Inheriting);
  EXPECT_TRUE(Cpp::Construct(Inheriting, nullptr, 2).reason() == Invalid);
  // Called without arguments, it would be a default constructor of InhD,
  // which a using-declaration does not make: its wrapper constructed nothing,
  // also into memory of the caller.
  alignas(alignof(long double)) char Arena[64] = {};
  EXPECT_TRUE(Cpp::Construct(Inheriting, Arena).reason() == Invalid);
}

// What Clang reports while it looks for a base is not printed, does not fail
// the next input, and leaves SizeOf the error of the specialization.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_SemaDiagnosticsOutsideInputs) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("template <class T> struct BadBase : T::nope {};"
                           "BadBase<int>* bb; struct X {};")
                  .ok());
  testing::internal::CaptureStderr();
  Cpp::TypeRef BB =
      Cpp::GetPointeeType(Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("bb"))));
  Cpp::TypeRef X = VALUE_OF(Cpp::GetType("X"));
  EXPECT_FALSE(Cpp::IsTypeDerivedFrom(BB, X));
  EXPECT_FALSE(
      Cpp::IsSubclass(Cpp::GetScopeFromType(BB), VALUE_OF(Cpp::GetNamed("X"))));
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  auto Size = Cpp::SizeOf(Cpp::GetScopeFromType(BB));
  EXPECT_TRUE(Size.getAs<Cpp::InstantiationError>()) << Size.message();
  EXPECT_TRUE(Cpp::Declare("int after_sema = 1;").ok());
}

// The code that destroys an object, or gives the address of a variable, says
// why it does not compile, instead of printing it.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_CompileErrorsOfGeneratedCode) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("template <class T> struct BadDtor {"
                           "  ~BadDtor() { T::nope(); } };"
                           "BadDtor<int>* bd;"
                           "template <class T> struct VH {"
                           "  static constexpr int v = T::nope; };"
                           "VH<int>* vh;")
                  .ok());
  const auto Scope = &PointeeScope;
  Cpp::DeclRef BadDtor = Scope("bd");
  auto Memory = VALUE_OF(Cpp::Allocate(BadDtor));
  testing::internal::CaptureStderr();
  auto Destroyed = Cpp::Destruct(Memory, BadDtor, /*withFree=*/false);
  auto Offset =
      Cpp::GetVariableOffset(VALUE_OF(Cpp::GetNamed("v", Scope("vh"))));
  std::string Err = testing::internal::GetCapturedStderr();
  // The body of the destructor first, as for MakeFunctionCallable.
  EXPECT_TRUE(Destroyed.getAs<Cpp::InstantiationError>())
      << Destroyed.message();
  EXPECT_TRUE(Offset.getAs<Cpp::InstantiationError>()) << Offset.message();
  EXPECT_EQ(Err, "");
  Cpp::Deallocate(BadDtor, Memory);
}

TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_DumpAndDeallocate) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("struct Fwd; struct Small { int x; };").ok());
  testing::internal::CaptureStderr();
  Cpp::DumpScope(VALUE_OF(Cpp::GetNamed("Small")));
  EXPECT_FALSE(testing::internal::GetCapturedStderr().empty());

  Cpp::DeclRef Small = VALUE_OF(Cpp::GetNamed("Small"));
  auto Memory = VALUE_OF(Cpp::Allocate(Small));
  Cpp::Deallocate(Small, Memory);
}

#ifndef CPPINTEROP_USE_CLING
TEST(ErrorKindsCreateTest, CreateInterpreter) {
  testing::internal::CaptureStderr(); // what Clang says of the bad argument
  auto Gpu = Cpp::CreateInterpreter({}, {"-not-cuda"});
  EXPECT_TRUE(Gpu.reason() == Cpp::UsageError::InvalidArgument);
  // Clang prints why: invalid value 'c++123' in '-std=c++123'
  auto Bad = Cpp::CreateInterpreter({"-std=c++123"});
  EXPECT_TRUE(Bad.getAs<Cpp::SystemError>()) << Bad.message();
  testing::internal::GetCapturedStderr();
  auto Good = VALUE_OF(Cpp::CreateInterpreter({"-std=c++20"}));
  EXPECT_EQ(Good, Cpp::GetInterpreter());
  ASSERT_TRUE(Cpp::DeleteInterpreter().ok());
}
#endif

// A predicate drops what Clang reports, as a member class that does not
// instantiate: it is neither printed nor kept.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_PredicateDropsDiagnostics) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("struct DBase {}; template <class T> struct DOuter {"
                           "  struct In : T::nope {}; }; DOuter<int>::In* din;")
                  .ok());
  Cpp::TypeRef In =
      Cpp::GetPointeeType(Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("din"))));
  testing::internal::CaptureStderr();
  EXPECT_FALSE(Cpp::IsTypeDerivedFrom(
      In, Cpp::GetTypeFromScope(VALUE_OF(Cpp::GetNamed("DBase")))));
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
}

// A constraint that does not compile, rather than one that is not
// satisfied, is why the return type is not deduced.
TYPED_TEST(CPPINTEROP_TEST_MODE, ErrorKinds_ReturnTypeOfABrokenConstraint) {
  ERROR_KINDS_SETUP();
  ASSERT_TRUE(Cpp::Declare("template <class U> constexpr bool rtc() {"
                           "  return U::nope; }"
                           "template <class T> struct RTS {"
                           "  auto f() requires(rtc<T>()) { return 1; } };"
                           "RTS<int>* rts;")
                  .ok());
  Cpp::DeclRef S = Cpp::GetScopeFromType(Cpp::GetPointeeType(
      Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("rts")))));
  ASSERT_TRUE(Cpp::GetOrForceDefinition(S).ok());
  std::vector<Cpp::FuncRef> F = Cpp::GetFunctionsUsingName(S, "f");
  ASSERT_EQ(F.size(), 1U);
  testing::internal::CaptureStderr();
  auto R = Cpp::GetFunctionReturnType(F[0]);
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(R.getAs<Cpp::CompileError>()) << R.message();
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
  EXPECT_TRUE(
      Cpp::Declare(("using " + Name + " = " + Spelling + ";").c_str()).ok());
  return Cpp::GetCanonicalType(
             Cpp::GetTypeFromScope(VALUE_OF(Cpp::GetNamed(Name))))
      .data;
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
  ASSERT_TRUE(Cpp::Declare("template <class T> T same(T a, T b);"
                           "template <class T, class U> T two(T, U);")
                  .ok());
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
  ASSERT_TRUE(Cpp::DeleteInterpreter().ok());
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
  ASSERT_TRUE(Cpp::Declare("template <class T> T same(T a, T b);").ok());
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
  ASSERT_TRUE(Cpp::Declare("template <int N> struct Num {};"
                           "template <int N> int num(Num<N>, Num<N>);")
                  .ok());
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
  ASSERT_TRUE(
      Cpp::Declare("template <class... Ts> struct Tup {};"
                   "template <class... Ts> int tup(Tup<Ts...>, Tup<Ts...>);")
          .ok());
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
  ASSERT_TRUE(Cpp::Declare("template <class T, class U> T conv(U u);").ok());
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
  ASSERT_TRUE(Cpp::Declare("template <class T> struct Box {};"
                           "template <class T> int unbox(Box<T>);")
                  .ok());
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
  ASSERT_TRUE(
      Cpp::Declare(
          "struct S { template <class T> int m(int, const T**);"
          "           template <class T> static int s(int, const T**); };"
          "template <class T> int f(int, const T**);")
          .ok());
  Cpp::DeclRef S = VALUE_OF(Cpp::GetNamed("S"));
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
  ASSERT_TRUE(Cpp::Declare("template <class T, int N> int arr(T);").ok());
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

  ASSERT_TRUE(Cpp::Declare("template <int> int unnamed();").ok());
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
  ASSERT_TRUE(
      Cpp::Declare("template <class T> int nested(T, typename T::type);").ok());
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
  ASSERT_TRUE(Cpp::Declare(
                  "template <class T> requires (sizeof(T) > 100) int large(T);")
                  .ok());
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
  ASSERT_TRUE(
      Cpp::Declare("int two(int, int); template <class T> int one(T);").ok());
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
  ASSERT_TRUE(Cpp::Declare("struct X {}; struct S { int method(int, X);"
                           "  static int stat(int, X); };")
                  .ok());
  Cpp::DeclRef S = VALUE_OF(Cpp::GetNamed("S"));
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
  ASSERT_TRUE(Cpp::Declare("template <class T> struct G {"
                           "  int member(int) requires (sizeof(T) > 100); };")
                  .ok());
  Cpp::DeclRef G = VALUE_OF(Cpp::InstantiateTemplate(
      VALUE_OF(Cpp::GetNamed("G")), {TypeNamed("int")}));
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
  ASSERT_TRUE(Cpp::Declare("struct X {}; int v(X, ...);").ok());
  auto Match =
      Cpp::BestOverloadFunctionMatch(Find("v"), {}, {TypeNamed("int")});
  EXPECT_EQ(Match.message(), "no matching function\n  v(X, ...): no "
                             "conversion from 'int' to 'X'");
}

// What has no reason of its own, here an attribute, is still an error.
TYPED_TEST(CPPINTEROP_TEST_MODE, OverloadError_Other) {
  OVERLOAD_SETUP();
  ASSERT_TRUE(
      Cpp::Declare(
          "int pos(int x) __attribute__((enable_if(x > 0, \"positive\")));")
          .ok());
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
  ASSERT_TRUE(Cpp::Declare("struct X {}; int f(X); int f(bool, bool);").ok());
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
  ASSERT_TRUE(
      Cpp::Declare(
          "struct X {}; int f(int, double); int f(double, int); int f(X);")
          .ok());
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
  ASSERT_TRUE(Cpp::Declare("int gone(int) = delete; int gone(double);").ok());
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
  ASSERT_TRUE(
      Cpp::Declare(
          "template <class> struct TA {}; template <class> struct TB {};"
          "template <template <class> class TT> int tt(TT<int>, TT<int>);"
          "template <template <class> class TT>"
          "typename TT<int>::type ttsub(TT<int>);")
          .ok());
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
  ASSERT_TRUE(
      Cpp::Declare(
          "struct UBase { template <class T> static T same(T a, T b); };"
          "struct UDerived : UBase { using UBase::same; };")
          .ok());
  std::vector<Cpp::FuncRef> Same;
  Cpp::GetFunctionTemplatedDecls(VALUE_OF(Cpp::GetNamed("UDerived")), Same);
  ASSERT_EQ(Same.size(), 1U);
  std::vector<Cpp::FuncRef> Target;
  Cpp::GetFunctionTemplatedDecls(VALUE_OF(Cpp::GetNamed("UBase")), Target);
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

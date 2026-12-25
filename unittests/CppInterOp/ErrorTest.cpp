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

#include "llvm/Support/Error.h"

#include "gtest/gtest.h"

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

// The kinds and reasons of CppInterOp.td are those of Error.h: this does not
// compile otherwise. CMake generates the file and builds this one with
// -Werror=switch; Bazel does not generate it.
#ifdef CPPINTEROP_HAVE_ERROR_KINDS_CHECK
#include "ErrorKindsCheck.inc"
#endif

// No larger than what LLVM returns for the same.
static_assert(sizeof(Cpp::Error) == sizeof(void*),
              "Error must be a single pointer");
static_assert(sizeof(Cpp::Result<void>) <= sizeof(llvm::Error) * 2,
              "Result<void> should not exceed llvm::Error layout");
static_assert(sizeof(Cpp::Result<Cpp::DeclRef>) <=
                  sizeof(llvm::Expected<void*>),
              "Result<DeclRef> must not exceed llvm::Expected<void*>");
static_assert(sizeof(Cpp::Result<int>) <= sizeof(llvm::Expected<int>),
              "Result<int> must not exceed llvm::Expected<int>");

namespace {
class ErrorKindsTest : public ::testing::Test {
protected:
  void SetUp() override {
    // A low depth, as the stack of WebAssembly does not reach Clang's 1024.
    ASSERT_TRUE(Cpp::CreateInterpreter({"-std=c++20", "-ftemplate-depth=64"}));
    Int = Cpp::GetType("int").data;
  }
  void TearDown() override { Cpp::DeleteInterpreter(); }

  static Cpp::DeclRef Template(const char* Name) {
    std::vector<Cpp::FuncRef> Found;
    Cpp::GetClassTemplatedMethods(Name, Cpp::GetGlobalScope(), Found);
    return Found.at(0).data;
  }
  void* Int = nullptr;
};
} // namespace

TEST_F(ErrorKindsTest, Lookup) {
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
  EXPECT_EQ(Cpp::LookupDatamember("x", Cpp::GetNamed("TS")).value_or(nullptr),
            Cpp::LookupDatamember("x", S).value_or(nullptr));
  // Not its bases: the lookup is one for a redeclaration.
  ASSERT_EQ(Cpp::Declare("struct D : S {};"), 0);
  EXPECT_TRUE(Cpp::LookupDatamember("x", Cpp::GetNamed("D")).reason() ==
              Cpp::LookupError::NotFound);
  ASSERT_EQ(Cpp::Declare("namespace NA { int v; } namespace NB { int v; }"
                         "using namespace NA; using namespace NB;"),
            0);
  testing::internal::CaptureStderr();
  auto Amb = Cpp::LookupDatamember("v", nullptr);
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(Amb.reason() == Cpp::LookupError::Ambiguous) << Amb.message();
  EXPECT_EQ(Cpp::Declare("int after_ambiguous;"), 0);
}

#ifndef CPPINTEROP_USE_CLING
TEST_F(ErrorKindsTest, LookupOfKind) {
  ASSERT_EQ(Cpp::Declare("struct S { void method(); void method(int); };"), 0);
  Cpp::DeclRef S = Cpp::GetNamed("S");
  // [lookup-kind]
  // struct S { void method(); void method(int); };
  EXPECT_TRUE(Cpp::LookupDatamember("method", S).reason() ==
              Cpp::LookupError::WrongKind);
  // [lookup-kind]
}
#endif

TEST_F(ErrorKindsTest, Compile) {
  ASSERT_EQ(Cpp::Declare("template <class T> T twice(T x) { return x + x; }"
                         "int plain_variable = 1;"),
            0);
  testing::internal::CaptureStderr();
  // [compile]
  auto R = Cpp::InstantiateTemplateFunctionFromString("twice<nope>");
  const auto* E = R.getAs<Cpp::CompileError>();
  ASSERT_TRUE(E);
  ASSERT_EQ(E->Diagnostics.size(), 1U);
  EXPECT_STREQ(E->Diagnostics.at(0)->Message,
               "use of undeclared identifier 'nope'");
  // [compile]
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_NE(R.message().find("error: use of undeclared identifier 'nope'"),
            std::string::npos)
      << R.message();
  EXPECT_TRUE(
      Cpp::InstantiateTemplateFunctionFromString("plain_variable").reason() ==
      Cpp::UsageError::InvalidArgument);
}

TEST_F(ErrorKindsTest, Instantiation) {
  ASSERT_EQ(
      Cpp::Declare("template <class T> struct Bad { typename T::type x; };"
                   "template <class T> struct Fwd;"
                   "template <class T> requires (sizeof(T) > 100) struct "
                   "Large {};"),
      0);
  testing::internal::CaptureStderr();
  // [instantiation]
  // template <class T> struct Bad { typename T::type x; };
  auto R = Cpp::InstantiateTemplate(Cpp::GetNamed("Bad"), {Int});
  const auto* E = R.getAs<Cpp::InstantiationError>();
  ASSERT_TRUE(E);
  EXPECT_EQ(Cpp::GetCompleteName(E->Specialization), "Bad<int>");
  EXPECT_NE(std::string(E->Diagnostics.at(0)->Message).find("no members"),
            std::string::npos);
  // [instantiation]
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  // The function of the API that returned it; a reason has no box for it.
  EXPECT_STREQ(R.error().producer(), "InstantiateTemplate");
  EXPECT_FALSE(Cpp::InsertOrReplaceJitSymbol(nullptr, 0).error().producer());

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

  // A class without a definition is not an error.
  EXPECT_TRUE(Cpp::InstantiateTemplate(Cpp::GetNamed("Fwd"), {Int}).ok());

  // Rejected arguments have no specialization.
  auto Large = Cpp::InstantiateTemplate(Cpp::GetNamed("Large"), {Int});
  ASSERT_TRUE(Large.getAs<Cpp::InstantiationError>());
  EXPECT_FALSE(Large.getAs<Cpp::InstantiationError>()->Specialization);
}

TEST_F(ErrorKindsTest, InstantiationOfBody) {
  ASSERT_EQ(
      Cpp::Declare("template <class T> int member(T t) { return t.nope(); }"),
      0);
  Cpp::DeclRef Member = Template("member");
  auto WithBody =
      Cpp::InstantiateTemplate(Member, {Int}, /*instantiate_body=*/true);
  EXPECT_TRUE(WithBody.getAs<Cpp::InstantiationError>()) << WithBody.message();
  // A function whose body does not compile is invalid: also without the body.
  EXPECT_FALSE(Cpp::InstantiateTemplate(Member, {Int}).ok());
  // Also a body that Clang recovers from, whose function Clang leaves valid.
  ASSERT_EQ(Cpp::Declare("template <class T> int rec(T t) { T* p = t; "
                         "return 0; }"),
            0);
  Cpp::DeclRef Rec = Template("rec");
  EXPECT_FALSE(Cpp::InstantiateTemplate(Rec, {Int}, true).ok());
  EXPECT_FALSE(Cpp::InstantiateTemplate(Rec, {Int}, true).ok());
  // Without the body there is a function.
  EXPECT_TRUE(
      Cpp::InstantiateTemplate(Member, {Cpp::GetType("double").data}).ok());
}

// What Clang instantiates when the transaction of the call ends, such as the
// static data member that a default argument uses, is part of the call.
TEST_F(ErrorKindsTest, InstantiationWhileDeducing) {
  ASSERT_EQ(
      Cpp::Declare(
          "template <int N> struct Deep { static constexpr int v = "
          "Deep<N + 1>::v; };"
          "template <class T, int N = Deep<sizeof(T)>::v> int too_deep(T);"),
      0);
  testing::internal::CaptureStderr();
  auto R = Cpp::InstantiateTemplate(Template("too_deep"), {Int});
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  const auto* E = R.getAs<Cpp::InstantiationError>();
  ASSERT_TRUE(E) << R.message();
  EXPECT_NE(R.message().find("maximum depth"), std::string::npos)
      << R.message();
}

// Arguments that a variable template rejects have no specialization.
TEST_F(ErrorKindsTest, InstantiationOfVariable) {
  ASSERT_EQ(Cpp::Declare("template <class T, int N> int vt = N;"), 0);
  testing::internal::CaptureStderr();
  auto R = Cpp::InstantiateTemplate(Cpp::GetNamed("vt"), {Int});
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  const auto* E = R.getAs<Cpp::InstantiationError>();
  ASSERT_TRUE(E) << R.message();
  EXPECT_FALSE(E->Specialization);
  EXPECT_NE(R.message().find("too few template arguments"), std::string::npos)
      << R.message();
}

// An error in a class that a default argument instantiates is not a failure of
// deduction.
TEST_F(ErrorKindsTest, InstantiationInDeduction) {
  ASSERT_EQ(Cpp::Declare("template <class T> struct Hard { typename T::type x; "
                         "  using type = int; };"
                         "template <class T, class = typename Hard<T>::type> "
                         "int hard(T);"),
            0);
  testing::internal::CaptureStderr();
  auto R = Cpp::InstantiateTemplate(Template("hard"), {Int});
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(R.getAs<Cpp::InstantiationError>()) << R.message();
  EXPECT_NE(R.message().find("Hard<int>"), std::string::npos) << R.message();
}

// The warnings of a template that instantiates are printed.
TEST_F(ErrorKindsTest, InstantiationWarnings) {
  ASSERT_EQ(
      Cpp::Declare("template <class T> T past() { T a[2] = {}; return a[2]; }"),
      0);
  clang::DiagnosticsEngine& Diags =
      Cpp::unwrap<compat::Interpreter>(Cpp::GetInterpreter())
          ->getCI()
          ->getDiagnostics();
  const unsigned Warnings = Diags.getNumWarnings();
  testing::internal::CaptureStderr();
  EXPECT_TRUE(Cpp::InstantiateTemplate(Template("past"), {Int},
                                       /*instantiate_body=*/true)
                  .ok());
  const std::string Err = testing::internal::GetCapturedStderr();
  EXPECT_NE(Err.find("past the end"), std::string::npos) << Err;
  // Reported again after the call, but counted once. cling resets the counts
  // after each input.
#ifndef CPPINTEROP_USE_CLING
  EXPECT_EQ(Diags.getNumWarnings(), Warnings + 1);
#else
  (void)Warnings;
#endif
}

#if CPPINTEROP_ENABLE_ABI_BREAKING_CHECKS && !defined(_WIN32) &&               \
    !defined(__EMSCRIPTEN__)
// An error that nobody looks at aborts, also one that the function looked at
// before it returned it.
TEST_F(ErrorKindsTest, UncheckedAborts) {
  ASSERT_EQ(Cpp::Declare("template <class T, class U> T unchecked(T, U);"), 0);
  Cpp::DeclRef Tmpl = Template("unchecked");
  EXPECT_DEATH(
      { (void)Cpp::InstantiateTemplate(Tmpl, {Int}); },
      "destroyed without a check");
}
#endif

TEST_F(ErrorKindsTest, Deduction) {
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

#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
TEST_F(ErrorKindsTest, Link) {
  testing::internal::CaptureStderr();
  // [link]
  auto R = Cpp::InsertOrReplaceJitSymbol("cppinterop_no_such_symbol", 1);
  const auto* E = R.getAs<Cpp::LinkError>();
  ASSERT_TRUE(E);
  EXPECT_EQ(E->Why, Cpp::LinkError::Undefined);
  EXPECT_EQ(*E->Symbols.at(0), std::string("cppinterop_no_such_symbol"));
  // [link]
  EXPECT_EQ(R.message(), "undefined symbol: cppinterop_no_such_symbol");
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  // Address 0 defines the symbol again instead of replacing it.
  testing::internal::CaptureStderr();
  auto Twice = Cpp::InsertOrReplaceJitSymbol("printf", 0);
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(Twice.reason() == Cpp::LinkError::Duplicate) << Twice.message();
  EXPECT_EQ(Twice.message(), "duplicate symbol: printf");
}
#endif

#if !defined(__EMSCRIPTEN__) && !defined(CPPINTEROP_USE_CLING)
// What the JIT cannot link is a LinkError also where the session, not the call,
// reports it.
TEST_F(ErrorKindsTest, LinkWhileRunning) {
  ASSERT_EQ(Cpp::Declare("int undefined_g();"), 0);
  testing::internal::CaptureStderr();
  auto R = Cpp::InstantiateTemplateFunctionFromString("undefined_g()");
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  const auto* E = R.getAs<Cpp::LinkError>();
  ASSERT_TRUE(E) << R.message();
  EXPECT_EQ(E->Why, Cpp::LinkError::Undefined);

  // The warnings of code that compiles but does not link are printed.
  testing::internal::CaptureStderr();
  auto W =
      Cpp::InstantiateTemplateFunctionFromString("undefined_g() + (1 << 40)");
  EXPECT_NE(testing::internal::GetCapturedStderr().find("shift count"),
            std::string::npos);
  EXPECT_TRUE(W.getAs<Cpp::LinkError>()) << W.message();
}
#endif

#if !defined(__EMSCRIPTEN__) && !defined(CPPINTEROP_USE_CLING)
TEST_F(ErrorKindsTest, LoadLibrary) {
  // [load]
  auto R = Cpp::LoadLibrary("no-such-cppinterop-lib");
  EXPECT_TRUE(R.reason() == Cpp::LookupError::NotFound);
  // [load]
  // A file that is not a library: see DynamicLibraryManager_LoadFailureReason.
}
#endif

// What an interpreter reports reaches its capture also after another
// interpreter was made and the first one activated again.
TEST_F(ErrorKindsTest, CaptureAfterActivate) {
  Cpp::InterpRef First = Cpp::GetInterpreter();
  Cpp::InterpRef Second = Cpp::CreateInterpreter();
  ASSERT_TRUE(Cpp::ActivateInterpreter(First));
  testing::internal::CaptureStderr();
  auto R = Cpp::InstantiateTemplateFunctionFromString("no_such_function()");
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
  EXPECT_TRUE(R.getAs<Cpp::CompileError>()) << R.message();
  Cpp::DeleteInterpreter(Second);
}

// Deleting an interpreter between two others moves the last one into its
// place, which keeps reporting to its own capture.
TEST_F(ErrorKindsTest, DeleteMiddleInterpreter) {
  Cpp::InterpRef First = Cpp::GetInterpreter();
  Cpp::InterpRef Middle = Cpp::CreateInterpreter();
  Cpp::InterpRef Last = Cpp::CreateInterpreter();
  ASSERT_TRUE(Middle && Last);
  EXPECT_TRUE(Cpp::DeleteInterpreter(Middle));
  for (Cpp::InterpRef I : {Last, First}) {
    ASSERT_TRUE(Cpp::ActivateInterpreter(I));
    testing::internal::CaptureStderr();
    auto R = Cpp::InstantiateTemplateFunctionFromString("no_such_function()");
    EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
    const auto* E = R.getAs<Cpp::CompileError>();
    ASSERT_TRUE(E) << R.message();
    EXPECT_NE(R.message().find("no_such_function"), std::string::npos)
        << R.message();
  }
  EXPECT_TRUE(Cpp::DeleteInterpreter(Last));
}

#if !defined(__EMSCRIPTEN__) && !defined(CPPINTEROP_USE_CLING)
// Each function that an input calls is linked on its own; what they miss is
// one error.
TEST_F(ErrorKindsTest, LinkErrorsOfOneInput) {
  ASSERT_EQ(
      Cpp::Declare(
          "extern \"C\" int undefined_a(); extern \"C\" int undefined_b();"),
      0);
  ASSERT_EQ(Cpp::Declare("int calls_a() { return undefined_a(); }"), 0);
  ASSERT_EQ(Cpp::Declare("int calls_b() { return undefined_b(); }"), 0);
  testing::internal::CaptureStderr();
  auto R = Cpp::InstantiateTemplateFunctionFromString("calls_a() + calls_b()");
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");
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

#if !defined(__EMSCRIPTEN__) && !defined(CPPINTEROP_USE_CLING) &&              \
    !defined(_WIN32)
namespace {
Cpp::DeclRef PastTemplate;
void* PastArg = nullptr;
bool HookInstantiated = false;
// Runs inside the input of InstantiateTemplateFunctionFromString.
int InstantiateFromJit() {
  auto R = Cpp::InstantiateTemplate(PastTemplate, {PastArg},
                                    /*instantiate_body=*/true);
  HookInstantiated = R.ok();
  return 0;
}
} // namespace

// Code that a call runs may call CppInterOp again. What the inner call does not
// take, such as its warnings, goes to the outer one, which reports them in
// order at its end.
TEST_F(ErrorKindsTest, NestedCapture) {
  ASSERT_EQ(
      Cpp::Declare("template <class T> T past() { T a[2] = {}; return a[2]; }"
                   "extern \"C\" int rand();"),
      0);
  PastTemplate = Template("past");
  PastArg = Int;
  ASSERT_TRUE(Cpp::InsertOrReplaceJitSymbol(
                  "rand", reinterpret_cast<uint64_t>(&InstantiateFromJit))
                  .ok());
  testing::internal::CaptureStderr();
  auto R = Cpp::InstantiateTemplateFunctionFromString("rand() + (1 << 40)");
  const std::string Err = testing::internal::GetCapturedStderr();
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
#endif

TEST_F(ErrorKindsTest, Usage) {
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
TEST_F(ErrorKindsTest, TemplateArguments) {
  ASSERT_EQ(Cpp::Declare("template <class T, int N = 1> struct TP { T t; };"
                         "template <class T> using Ptr = T*;"
                         "template <class T> T id(T t) { return t; }"
                         "struct K {};"),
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
      Cpp::UsageError::Unsupported);
  std::vector<Cpp::FuncRef> Id;
  Cpp::GetClassTemplatedMethods("id", Cpp::GetGlobalScope(), Id);
  EXPECT_TRUE(Cpp::BestOverloadFunctionMatch(
                  Id, Args{Cpp::TemplateArgInfo(Int, "x")}, Args{Int})
                  .reason() == Invalid);
}

TEST(ErrorKindsDescribeTest, KnownReasons) {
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
  EXPECT_EQ(Cpp::describe(Cpp::LookupError::NotFound), "name not found");
  EXPECT_EQ(Cpp::describe(static_cast<Cpp::LookupError>(5)),
            "unknown lookup error reason (5)");
  EXPECT_EQ(Cpp::describe(static_cast<Cpp::UsageError>(6)),
            "unknown usage error reason (6)");
  // The same text for the Error that carries it.
  EXPECT_EQ(Cpp::Error(static_cast<Cpp::LookupError>(200)).message(),
            "unknown lookup error reason (200)");
}

//===----------------------------------------------------------------------===//
// Overload resolution and deduction
//===----------------------------------------------------------------------===//

using Cpp::DeductionError;
using Cpp::OverloadError;
using Candidate = Cpp::OverloadError::Candidate;

namespace {
using Args = std::vector<Cpp::TemplateArgInfo>;

class OverloadErrorTest : public ::testing::Test {
protected:
  void SetUp() override { ASSERT_TRUE(Cpp::CreateInterpreter({"-std=c++20"})); }
  void TearDown() override { Cpp::DeleteInterpreter(); }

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
  static void* Type(const std::string& Spelling) {
    static unsigned Counter = 0;
    const std::string Name = "Type" + std::to_string(Counter++);
    EXPECT_EQ(Cpp::Declare(("using " + Name + " = " + Spelling + ";").c_str()),
              0);
    return Cpp::GetCanonicalType(Cpp::GetTypeFromScope(Cpp::GetNamed(Name)))
        .data;
  }

  /// Why the only candidate, a template, has no arguments.
  static const DeductionError*
  Deduction(const Cpp::Result<Cpp::FuncRef, Cpp::Error>& Match) {
    const auto* E = Match.getAs<OverloadError>();
    if (!E || E->Why != OverloadError::NoViable || E->Candidates.size() != 1 ||
        E->Candidates.at(0)->Why != Candidate::Deduction)
      return nullptr;
    return E->Candidates.at(0)->Deduced.at(0);
  }
};
} // namespace

#if !defined(NDEBUG) && !defined(_WIN32) && !defined(__EMSCRIPTEN__)
// The message is made from the AST, which goes with the interpreter.
TEST_F(OverloadErrorTest, MessageAfterTheInterpreterAborts) {
  Cpp::Declare("template <class T> T same(T a, T b);");
  auto Match = Cpp::BestOverloadFunctionMatch(Find("same"), {},
                                              {Type("int"), Type("double")});
  const Cpp::Error E = Match.error();
  Cpp::DeleteInterpreter();
  EXPECT_DEATH((void)E.message(), "interpreter was deleted");
}
#endif

// The template arguments cannot be deduced, or do not fit.
TEST_F(OverloadErrorTest, Conflicting) {
  Cpp::Declare("template <class T> T same(T a, T b);");
  void* Int = Type("int");
  void* Double = Type("double");
  // [conflicting]
  const auto Same = Find("same"); // template <class T> T same(T a, T b);
  auto Match = Cpp::BestOverloadFunctionMatch(Same, {}, {Int, Double});
  const DeductionError* D =
      Match.getAs<OverloadError>()->Candidates.at(0)->Deduced.at(0);
  EXPECT_EQ(D->Why, DeductionError::Conflicting);
  EXPECT_STREQ(D->ParamName, "T");
  EXPECT_EQ(D->First.m_Type, Int);
  EXPECT_EQ(D->Second.m_Type, Double);

  // The caller decides for the second one, and tries again.
  auto Again = Cpp::BestOverloadFunctionMatch(Same, {D->Second}, {Int, Double});
  EXPECT_EQ(Cpp::GetFunctionSignature(*Again),
            "template<> double same<double>(double a, double b)");
  // [conflicting]
  EXPECT_EQ(Deduction(Match), D);
  EXPECT_EQ(D->ParamIndex, 0U);
  EXPECT_EQ(D->Template.data, Same[0].data);
  EXPECT_EQ(Match.message(), "no matching function\n  same(T, T): conflicting "
                             "deductions for T: 'int' vs. 'double'");
}

// A parameter need not be a type.
TEST_F(OverloadErrorTest, ConflictingIntegers) {
  Cpp::Declare("template <int N> struct Num {};"
               "template <int N> int num(Num<N>, Num<N>);");
  auto Match = Cpp::BestOverloadFunctionMatch(
      Find("num"), {}, {Type("Num<-1>"), Type("Num<2>")});
  const DeductionError* D = Deduction(Match);
  ASSERT_TRUE(D);
  EXPECT_EQ(D->Why, DeductionError::Conflicting);
  EXPECT_STREQ(D->First.m_IntegralValue, "-1");
  EXPECT_STREQ(D->Second.m_IntegralValue, "2");
  EXPECT_EQ(Match.message(), "no matching function\n  num(Num<N>, Num<N>): "
                             "conflicting deductions for N: '-1' vs. '2'");
}

// First and Second cannot hold a pack, but there is the text.
TEST_F(OverloadErrorTest, ConflictingPacks) {
  Cpp::Declare("template <class... Ts> struct Tup {};"
               "template <class... Ts> int tup(Tup<Ts...>, Tup<Ts...>);");
  auto Packs = Cpp::BestOverloadFunctionMatch(
      Find("tup"), {}, {Type("Tup<int, int>"), Type("Tup<int>")});
  const DeductionError* D = Deduction(Packs);
  ASSERT_TRUE(D);
  EXPECT_EQ(D->Why, DeductionError::Conflicting);
  EXPECT_STREQ(D->ParamName, "Ts");
  EXPECT_FALSE(D->First.m_Type);
  EXPECT_STREQ(D->Detail, "'<int, int>' vs. '<int>'");
}

TEST_F(OverloadErrorTest, Incomplete) {
  Cpp::Declare("template <class T, class U> T conv(U u);");
  void* Int = Type("int");
  void* Double = Type("double");
  // [incomplete]
  const auto Conv = Find("conv"); // template <class T, class U> T conv(U u);
  auto Match = Cpp::BestOverloadFunctionMatch(Conv, {}, {Int});
  const DeductionError* D =
      Match.getAs<OverloadError>()->Candidates.at(0)->Deduced.at(0);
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

TEST_F(OverloadErrorTest, Mismatch) {
  Cpp::Declare("template <class T> struct Box {};"
               "template <class T> int unbox(Box<T>);");
  void* Int = Type("int");
  // [mismatch]
  // template <class T> int unbox(Box<T>);
  auto Match = Cpp::BestOverloadFunctionMatch(Find("unbox"), {}, {Int});
  const DeductionError* D =
      Match.getAs<OverloadError>()->Candidates.at(0)->Deduced.at(0);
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
TEST_F(OverloadErrorTest, MismatchTellsTheArgument) {
  Cpp::Declare("struct S { template <class T> int m(int, const T**);"
               "           template <class T> static int s(int, const T**); };"
               "template <class T> int f(int, const T**);");
  Cpp::DeclRef S = Cpp::GetNamed("S");
  void* Int = Type("int");
  void* IntPP = Type("int**");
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
  ExpectArgIndex(Find("m", S), {Type("S"), Int, IntPP});
  ExpectArgIndex(Find("s", S), {Int, IntPP});
}

TEST_F(OverloadErrorTest, InvalidExplicitArg) {
  Cpp::Declare("template <class T, int N> int arr(T);");
  void* Int = Type("int");
  // [invalid-explicit-arg]
  // template <class T, int N> int arr(T); called as arr<int, int>(1)
  auto Match = Cpp::BestOverloadFunctionMatch(Find("arr"), {Int, Int}, {Int});
  const DeductionError* D =
      Match.getAs<OverloadError>()->Candidates.at(0)->Deduced.at(0);
  EXPECT_EQ(D->Why, DeductionError::InvalidExplicitArg);
  EXPECT_STREQ(D->ParamName, "N");
  EXPECT_EQ(D->ParamIndex, 1U);
  // [invalid-explicit-arg]
  EXPECT_EQ(Deduction(Match), D);

  Cpp::Declare("template <int> int unnamed();");
  auto Unnamed =
      Cpp::BestOverloadFunctionMatch(Find("unnamed"), {Type("double")}, {});
  ASSERT_TRUE(Deduction(Unnamed));
  EXPECT_STREQ(Deduction(Unnamed)->ParamName, "");
  EXPECT_EQ(
      Unnamed.message().rfind("no matching function\n  unnamed(): invalid "
                              "template argument for template parameter 1",
                              0),
      0U)
      << Unnamed.message();
}

TEST_F(OverloadErrorTest, Substitution) {
  Cpp::Declare("template <class T> int nested(T, typename T::type);");
  void* Int = Type("int");
  // [substitution]
  // template <class T> int nested(T, typename T::type);
  auto Match = Cpp::BestOverloadFunctionMatch(Find("nested"), {}, {Int, Int});
  const DeductionError* D =
      Match.getAs<OverloadError>()->Candidates.at(0)->Deduced.at(0);
  EXPECT_EQ(D->Why, DeductionError::Substitution);
  EXPECT_EQ(D->Deduced.at(0)->m_Type, Int); // with T = int ...
  EXPECT_NE(std::string(D->Detail).find("no members"), std::string::npos);
  // [substitution]
  EXPECT_EQ(Deduction(Match), D);
  EXPECT_EQ(D->Deduced.size(), 1U);
  EXPECT_EQ(Match.message(),
            "no matching function\n  nested(T, typename T::type): "
            "substitution failed with <int>: type 'int' cannot be used prior "
            "to '::' because it has no members");
}

TEST_F(OverloadErrorTest, Constraint) {
  Cpp::Declare("template <class T> requires (sizeof(T) > 100) int large(T);");
  void* Int = Type("int");
  // [constraint]
  // template <class T> requires (sizeof(T) > 100) int large(T);
  auto Match = Cpp::BestOverloadFunctionMatch(Find("large"), {}, {Int});
  const DeductionError* D =
      Match.getAs<OverloadError>()->Candidates.at(0)->Deduced.at(0);
  EXPECT_EQ(D->Why, DeductionError::Constraint);
  EXPECT_EQ(D->Deduced.at(0)->m_Type, Int);
  // [constraint]
  EXPECT_EQ(Deduction(Match), D);
  EXPECT_EQ(Match.message(), "no matching function\n  large(T): constraints "
                             "not satisfied with <int>");
}

//
// The candidate does not fit the call.

TEST_F(OverloadErrorTest, NumberOfArguments) {
  Cpp::Declare("int two(int, int); template <class T> int one(T);");
  void* Int = Type("int");
  // [number-of-arguments]
  // int two(int, int);
  auto Match = Cpp::BestOverloadFunctionMatch(Find("two"), {}, {Int});
  EXPECT_EQ(Match.getAs<OverloadError>()->Candidates.at(0)->Why,
            Candidate::TooFewArgs);
  // template <class T> int one(T);
  auto Template = Cpp::BestOverloadFunctionMatch(Find("one"), {}, {Int, Int});
  EXPECT_EQ(Template.getAs<OverloadError>()->Candidates.at(0)->Why,
            Candidate::TooManyArgs);
  // [number-of-arguments]
  EXPECT_EQ(Template.getAs<OverloadError>()->Candidates.at(0)->Deduced.size(),
            0U);
  EXPECT_EQ(Match.getAs<OverloadError>()->Candidates.at(0)->ArgIndex,
            OverloadError::NoIndex);
  EXPECT_EQ(Match.message(),
            "no matching function\n  two(int, int): too few arguments");
  EXPECT_EQ(Template.message(),
            "no matching function\n  one(T): too many arguments");
  // And the other way round.
  auto Many = Cpp::BestOverloadFunctionMatch(Find("two"), {}, {Int, Int, Int});
  EXPECT_EQ(Many.message(),
            "no matching function\n  two(int, int): too many arguments");
  auto Few = Cpp::BestOverloadFunctionMatch(Find("one"), {}, {});
  EXPECT_EQ(Few.message(), "no matching function\n  one(T): too few arguments");
}

TEST_F(OverloadErrorTest, NoConversion) {
  Cpp::Declare("struct X {}; struct S { int method(int, X);"
               "  static int stat(int, X); };");
  Cpp::DeclRef S = Cpp::GetNamed("S");
  void* STy = Type("S");
  void* Int = Type("int");
  // [no-conversion]
  // struct S { int method(int, X); };
  auto Match =
      Cpp::BestOverloadFunctionMatch(Find("method", S), {}, {STy, Int, Int});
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
  EXPECT_EQ(Static.getAs<OverloadError>()->Candidates.at(0)->ArgIndex, 1U);
}

// A constraint of a function that is not itself a template.
TEST_F(OverloadErrorTest, ConstraintOfMember) {
  Cpp::Declare("template <class T> struct G {"
               "  int member(int) requires (sizeof(T) > 100); };");
  Cpp::DeclRef G =
      VALUE_OF(Cpp::InstantiateTemplate(Cpp::GetNamed("G"), {Type("int")}));
  auto Match = Cpp::BestOverloadFunctionMatch(
      Find("member", G), {}, {Cpp::GetTypeFromScope(G).data, Type("int")});
  const auto* E = Match.getAs<OverloadError>();
  ASSERT_TRUE(E);
  EXPECT_EQ(E->Candidates.at(0)->Why, Candidate::Constraint);
  EXPECT_EQ(Match.message(), "no matching function\n  G<int>::member(int): "
                             "constraints not satisfied");
}

// A C variadic candidate shows its ellipsis.
TEST_F(OverloadErrorTest, Variadic) {
  Cpp::Declare("struct X {}; int v(X, ...);");
  auto Match = Cpp::BestOverloadFunctionMatch(Find("v"), {}, {Type("int")});
  EXPECT_EQ(Match.message(), "no matching function\n  v(X, ...): no "
                             "conversion from 'int' to 'X'");
}

// What has no reason of its own, here an attribute, is still an error.
TEST_F(OverloadErrorTest, Other) {
  Cpp::Declare(
      "int pos(int x) __attribute__((enable_if(x > 0, \"positive\")));");
  auto Match = Cpp::BestOverloadFunctionMatch(Find("pos"), {}, {Type("int")});
  const auto* E = Match.getAs<OverloadError>();
  ASSERT_TRUE(E);
  EXPECT_EQ(E->Candidates.at(0)->Why, Candidate::Other);
  EXPECT_EQ(Match.message(), "no matching function\n  pos(int): not viable");
}

//
// The call as a whole.

TEST_F(OverloadErrorTest, NoViable) {
  Cpp::Declare("struct X {}; int f(X); int f(bool, bool);");
  void* Int = Type("int");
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

TEST_F(OverloadErrorTest, Ambiguous) {
  Cpp::Declare(
      "struct X {}; int f(int, double); int f(double, int); int f(X);");
  void* Int = Type("int");
  // [ambiguous]
  // int f(int, double); int f(double, int); int f(X);
  auto Match = Cpp::BestOverloadFunctionMatch(Find("f"), {}, {Int, Int});
  EXPECT_TRUE(Match.reason() == OverloadError::Ambiguous);
  // Only the ones that are equally good.
  EXPECT_EQ(Match.getAs<OverloadError>()->Candidates.size(), 2U);
  // [ambiguous]
  const Candidate* First = Match.getAs<OverloadError>()->Candidates.at(0);
  EXPECT_EQ(First->Why, Candidate::Viable);
  EXPECT_EQ(First->Func, Find("f").at(0));
  EXPECT_EQ(Match.message(),
            "ambiguous call\n  f(int, double)\n  f(double, int)");
}

TEST_F(OverloadErrorTest, Deleted) {
  Cpp::Declare("int gone(int) = delete; int gone(double);");
  void* Int = Type("int");
  // [deleted]
  // int gone(int) = delete; int gone(double);
  auto Match = Cpp::BestOverloadFunctionMatch(Find("gone"), {}, {Int});
  EXPECT_TRUE(Match.reason() == OverloadError::Deleted);
  EXPECT_EQ(Match.message(), "call to a deleted function\n  gone(int)");
  // [deleted]
  ASSERT_EQ(Match.getAs<OverloadError>()->Candidates.size(), 1U);
  EXPECT_TRUE(Cpp::IsFunctionDeleted(
      Match.getAs<OverloadError>()->Candidates.at(0)->Func));
}

// A template template parameter is named; a template argument that is neither
// a type nor an integer is printed as "?".
TEST_F(OverloadErrorTest, TemplateTemplateParameter) {
  Cpp::Declare("template <class> struct TA {}; template <class> struct TB {};"
               "template <template <class> class TT> int tt(TT<int>, TT<int>);"
               "template <template <class> class TT>"
               "typename TT<int>::type ttsub(TT<int>);");
  auto Match = Cpp::BestOverloadFunctionMatch(
      Find("tt"), {}, {Type("TA<int>"), Type("TB<int>")});
  const DeductionError* D = Deduction(Match);
  ASSERT_TRUE(D) << Match.message();
  EXPECT_EQ(D->Why, DeductionError::Conflicting);
  EXPECT_STREQ(D->ParamName, "TT");
  EXPECT_EQ(D->ParamIndex, 0U);
  EXPECT_EQ(Match.message(),
            "no matching function\n  tt(TT<int>, TT<int>): conflicting "
            "deductions for TT: 'TA' vs. 'TB'");

  auto Sub =
      Cpp::BestOverloadFunctionMatch(Find("ttsub"), {}, {Type("TA<int>")});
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
TEST_F(OverloadErrorTest, ThroughUsingDeclaration) {
  Cpp::Declare("struct UBase { template <class T> static T same(T a, T b); };"
               "struct UDerived : UBase { using UBase::same; };");
  std::vector<Cpp::FuncRef> Same;
  Cpp::GetFunctionTemplatedDecls(Cpp::GetNamed("UDerived"), Same);
  ASSERT_EQ(Same.size(), 1U);
  std::vector<Cpp::FuncRef> Target;
  Cpp::GetFunctionTemplatedDecls(Cpp::GetNamed("UBase"), Target);
  ASSERT_EQ(Target.size(), 1U);
  ASSERT_NE(Same[0].data, Target[0].data); // the using-declaration
  auto Match =
      Cpp::BestOverloadFunctionMatch(Same, {}, {Type("int"), Type("double")});
  const DeductionError* D = Deduction(Match);
  ASSERT_TRUE(D) << Match.message();
  EXPECT_EQ(D->Template.data, Target[0].data);
  EXPECT_EQ(Match.message(), "no matching function\n  UBase::same(T, T): "
                             "conflicting deductions for T: 'int' vs. "
                             "'double'");
}

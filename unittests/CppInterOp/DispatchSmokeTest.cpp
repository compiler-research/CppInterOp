#include "TestPaths.h"
#include "CppInterOp/CppInterOpTypes.h"
#include "CppInterOp/Dispatch.h"

#include "gtest/gtest.h"

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// Smoke tests that verify the dispatch wrappers forward correctly for
// representative API functions across all categories. The full test
// suite runs against the direct API; these confirm the dispatch layer
// doesn't introduce regressions.

// --- Interpreter ---

TEST(DispatchSmokeTest, CreateAndDeleteInterpreter) {
  auto I = Cpp::CreateInterpreter({}).value_or(nullptr);
  EXPECT_TRUE(I);
  EXPECT_TRUE(Cpp::DeleteInterpreter().ok());
}

TEST(DispatchSmokeTest, DeclareAndProcess) {
  ASSERT_TRUE(Cpp::CreateInterpreter({}).ok());
  EXPECT_TRUE(Cpp::Declare("int dispatch_x = 42;").ok());
  EXPECT_TRUE(Cpp::Process("dispatch_x++;").ok());
}

// --- Scope queries ---

TEST(DispatchSmokeTest, ScopeLookup) {
  ASSERT_TRUE(Cpp::CreateInterpreter({}).ok());
  ASSERT_TRUE(Cpp::Declare("namespace DispNS { class Foo {}; }").ok());

  auto global = Cpp::GetGlobalScope();
  EXPECT_TRUE(global);

  auto ns = Cpp::GetNamed("DispNS").value_or(nullptr);
  EXPECT_TRUE(ns);
  EXPECT_TRUE(Cpp::IsNamespace(ns));

  auto foo = Cpp::GetScope("Foo", ns).value_or(nullptr);
  EXPECT_TRUE(foo);
  EXPECT_TRUE(Cpp::IsClass(foo));
  EXPECT_FALSE(Cpp::IsNamespace(foo));
}

// --- Type queries ---

TEST(DispatchSmokeTest, TypeReflection) {
  ASSERT_TRUE(Cpp::CreateInterpreter({}).ok());
  ASSERT_TRUE(Cpp::Declare("class DispType { int x; };").ok());

  auto scope = Cpp::GetNamed("DispType").value_or(nullptr);
  auto type = Cpp::GetTypeFromScope(scope);
  EXPECT_TRUE(type);

  auto scope_back = Cpp::GetScopeFromType(type);
  EXPECT_EQ(scope, scope_back);

  EXPECT_GT(Cpp::SizeOf(scope).value_or(0), 0U);
  EXPECT_FALSE(Cpp::IsPointerType(type));
  EXPECT_FALSE(Cpp::IsEnumType(type));
}

// --- Function reflection ---

TEST(DispatchSmokeTest, FunctionReflection) {
  ASSERT_TRUE(Cpp::CreateInterpreter({}).ok());
  ASSERT_TRUE(
      Cpp::Declare("namespace DispFn { int add(int a, int b) { return a+b; } }")
          .ok());

  auto ns = Cpp::GetNamed("DispFn").value_or(nullptr);
  auto fns = Cpp::GetFunctionsUsingName(ns, "add");
  EXPECT_EQ(fns.size(), 1U);

  EXPECT_EQ(Cpp::GetFunctionNumArgs(fns[0]), 2U);
  EXPECT_EQ(Cpp::GetName(Cpp::DeclRef{fns[0].data}), "add");
}

// JitCall checks the arguments of a call without the library, so a Dispatch.h
// client built with assertions links, invokes, and has a call with too few
// arguments refused.
TEST(DispatchSmokeTest, JitCallInvoke) {
  ASSERT_TRUE(Cpp::CreateInterpreter({}).ok());
  // The wrapper of the call returns through placement new, from <new>.
  ASSERT_TRUE(Cpp::Declare("#include <new>").ok());
  ASSERT_TRUE(Cpp::Declare("int dispatch_twice(int x) { return 2 * x; }").ok());
  auto Callable = Cpp::MakeFunctionCallable(
      Cpp::FuncRef{Cpp::GetNamed("dispatch_twice").value_or(nullptr).data});
  ASSERT_TRUE(Callable.ok()) << Callable.message();
  Cpp::JitCall JC = *Callable;
  ASSERT_TRUE(JC.isValid());
  int Arg = 21;
  int Result = 0;
  void* ArgP = &Arg;
  JC.Invoke(&Result, {&ArgP, 1});
  EXPECT_EQ(Result, 42);
#if !defined(NDEBUG) && GTEST_HAS_DEATH_TEST
  ::testing::FLAGS_gtest_death_test_style = "threadsafe";
  EXPECT_DEATH(JC.Invoke(&Result, {}),
               "Must pass at least the minimal number of args!");
#endif
}

// --- Variable reflection ---

TEST(DispatchSmokeTest, VariableReflection) {
  ASSERT_TRUE(Cpp::CreateInterpreter({}).ok());
  ASSERT_TRUE(Cpp::Declare("namespace DispVar { int gval = 99; }").ok());

  auto ns = Cpp::GetNamed("DispVar").value_or(nullptr);
  // GetNamed finds variables inside a namespace scope.
  auto var = Cpp::GetNamed("gval", ns).value_or(nullptr);
  EXPECT_TRUE(var);
  EXPECT_TRUE(Cpp::IsVariable(var));
}

// --- Templates ---

TEST(DispatchSmokeTest, TemplateInstantiation) {
  ASSERT_TRUE(Cpp::CreateInterpreter({}).ok());
  ASSERT_TRUE(
      Cpp::Declare("template<typename T> struct DispTmpl { T val; };").ok());

  auto tmpl = Cpp::GetNamed("DispTmpl").value_or(nullptr);
  EXPECT_TRUE(Cpp::IsTemplate(tmpl));
}

// --- Construct / Destruct ---

TEST(DispatchSmokeTest, ConstructDestruct) {
  ASSERT_TRUE(Cpp::CreateInterpreter({"-include", "new"}).ok());
  ASSERT_TRUE(Cpp::Declare("struct DispObj { int x = 7; };").ok());

  auto scope = Cpp::GetNamed("DispObj").value_or(nullptr);
  EXPECT_TRUE(Cpp::IsComplete(scope));

  auto obj = Cpp::Construct(scope).value_or(nullptr);
  EXPECT_TRUE(obj);
  ASSERT_TRUE(Cpp::Destruct(obj, scope, /*withFree=*/true).ok());
}

// --- Enum ---

TEST(DispatchSmokeTest, EnumReflection) {
  ASSERT_TRUE(Cpp::CreateInterpreter({}).ok());
  ASSERT_TRUE(Cpp::Declare("enum DispEnum { A, B, C };").ok());

  auto e = Cpp::GetNamed("DispEnum").value_or(nullptr);
  EXPECT_TRUE(Cpp::IsEnumScope(e));

  auto constants = Cpp::GetEnumConstants(e);
  EXPECT_EQ(constants.size(), 3U);
}

// --- Demangle ---

TEST(DispatchSmokeTest, Demangle) {
  ASSERT_TRUE(Cpp::CreateInterpreter({}).ok());
  // _Z3foov is the mangled name for "foo()"
  auto result = Cpp::Demangle("_Z3foov");
  EXPECT_EQ(result.value_or(""), "foo()");
}

// --- Version ---

TEST(DispatchSmokeTest, GetVersion) {
  auto ver = Cpp::GetVersion();
  EXPECT_FALSE(ver.empty());
}

// --- C API through dlsym ---
// The cppinterop_* functions are extern "C" symbols exported from
// libCppInterOp. A real C consumer would dlopen the library and
// dlsym them directly — that is what these tests verify. They open a
// separate handle (RTLD_LOCAL) to prove the symbols are accessible
// without linking the library.

// NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)

namespace {
/// RAII wrapper for a dlopen handle used by the C API dispatch tests.
class DlHandle {
  void* H = nullptr;

public:
  DlHandle(const DlHandle&) = delete;
  DlHandle& operator=(const DlHandle&) = delete;
  explicit DlHandle(const char* path) {
#ifndef _WIN32
    H = dlopen(path, RTLD_LOCAL | RTLD_NOW);
#endif
  }
  ~DlHandle() {
#ifndef _WIN32
    if (H)
      dlclose(H);
#endif
  }
  void* sym(const char* name) const {
#ifndef _WIN32
    return H ? dlsym(H, name) : nullptr;
#else
    return nullptr;
#endif
  }
  explicit operator bool() const { return H != nullptr; }
};
} // namespace

TEST(DispatchSmokeTest, CAPI_ScalarFunctions) {
  ASSERT_TRUE(Cpp::CreateInterpreter({}).ok());
  ASSERT_TRUE(
      Cpp::Declare("namespace DispCAPI { class Cls {}; int var = 1; }").ok());

  std::string libPath = TestUtils::GetCppInterOpLibPath();
  ASSERT_FALSE(libPath.empty())
      << "Set CPPINTEROP_BIN_DIR to the CppInterOp artifacts prefix";
  DlHandle lib(libPath.c_str());
  ASSERT_TRUE(lib) << "Failed to dlopen " << libPath;

  using IsClassFn = bool (*)(void*);
  using GetNameFn = char* (*)(void*);
  using GetNamedFn = void* (*)(const char*, void*);

  auto* isClass = reinterpret_cast<IsClassFn>(lib.sym("cppinterop_IsClass"));
  auto* getName = reinterpret_cast<GetNameFn>(lib.sym("cppinterop_GetName"));
  // GetNamed returns a Result; its C wrapper is written by hand.
  auto* getNamed = reinterpret_cast<GetNamedFn>(lib.sym("cppinterop_GetNamed"));
  ASSERT_NE(isClass, nullptr);
  ASSERT_NE(getName, nullptr);
  ASSERT_NE(getNamed, nullptr);

  void* ns = getNamed("DispCAPI", nullptr);
  ASSERT_NE(ns, nullptr);
  EXPECT_FALSE(isClass(ns)); // namespace, not class

  void* inner = getNamed("Cls", ns);
  ASSERT_NE(inner, nullptr);
  EXPECT_TRUE(isClass(inner));
  EXPECT_EQ(getNamed("DispCAPIMissing", ns), nullptr);

  char* name = getName(inner);
  EXPECT_STREQ(name, "Cls");
  free(name); // NOLINT
}

TEST(DispatchSmokeTest, CAPI_CollectionFunctions) {
  ASSERT_TRUE(Cpp::CreateInterpreter({}).ok());
  ASSERT_TRUE(Cpp::Declare("enum DispCAPIEnum { DA, DB, DC };").ok());

  std::string libPath = TestUtils::GetCppInterOpLibPath();
  ASSERT_FALSE(libPath.empty())
      << "Set CPPINTEROP_BIN_DIR to the CppInterOp artifacts prefix";
  DlHandle lib(libPath.c_str());
  ASSERT_TRUE(lib) << "Failed to dlopen " << libPath;

  using GetEnumConstantsFn = Cpp::CppInterOpArray (*)(void*);
  using DisposeArrayFn = void (*)(Cpp::CppInterOpArray);

  auto* getEnumConstants = reinterpret_cast<GetEnumConstantsFn>(
      lib.sym("cppinterop_GetEnumConstants"));
  auto* disposeArray =
      reinterpret_cast<DisposeArrayFn>(lib.sym("cppinterop_DisposeArray"));
  ASSERT_NE(getEnumConstants, nullptr);
  ASSERT_NE(disposeArray, nullptr);

  void* e = Cpp::GetNamed("DispCAPIEnum").value_or(nullptr).data;
  auto arr = getEnumConstants(e);
  EXPECT_EQ(arr.size, 3U);
  EXPECT_NE(arr.data, nullptr);
  disposeArray(arr);
}

// NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)

// Tests for the generated C API wrappers (cppinterop_* functions).
// Each test verifies the C wrapper forwards correctly to Cpp::.

#include "Utils.h"

#include "CppInterOp/CXCppInterOp.h"
#include "CppInterOp/CppInterOpTypes.h"

#include "gtest/gtest.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#ifndef _WIN32
#include <dlfcn.h>
#endif

using namespace TestUtils;

// The tests look up with the C++ API, which says why a lookup fails; the C API
// has no form of GetScope, which returns a Result.
static Cpp::DeclRef Named(const char* Name, Cpp::DeclRef Parent = nullptr) {
  return VALUE_OF(Cpp::GetNamed(Name, Parent));
}
static Cpp::DeclRef ScopeOf(const char* Name, Cpp::DeclRef Parent = nullptr) {
  return VALUE_OF(Cpp::GetScope(Name, Parent));
}

#ifndef _WIN32
// A function that returns a Result has no generated C wrapper until the C API
// can return its error: one that returned an empty value would hide the error.
// CreateInterpreter, Declare and GetNamed have wrappers written by hand.
TEST(CAPITest, NoWrapperDropsAnError) {
  for (const char* Name :
       {"cppinterop_Process", "cppinterop_GetScope", "cppinterop_SizeOf",
        "cppinterop_Construct", "cppinterop_Destruct",
        "cppinterop_DeleteInterpreter", "cppinterop_Demangle",
        "cppinterop_InsertOrReplaceJitSymbol", "cppinterop_GetSizeOfType",
        "cppinterop_GetBaseClassOffset"})
    EXPECT_FALSE(dlsym(RTLD_DEFAULT, Name)) << Name;
  // A function that cannot fail keeps its wrapper.
  EXPECT_TRUE(dlsym(RTLD_DEFAULT, "cppinterop_IsClass"));
  EXPECT_TRUE(dlsym(RTLD_DEFAULT, "cppinterop_AddIncludePath"));
}
#endif

TYPED_TEST(CppInterOpTest, CAPI_LoadLibrary) {
  TestFixture::CreateInterpreter();
  // The hand-written two-argument wrapper still exists and forwards, and
  // prints why it fails, as C has no error to look at.
  testing::internal::CaptureStderr();
  const bool Loaded = cppinterop_LoadLibrary("no-such-cppinterop-lib", true);
  const std::string Err = testing::internal::GetCapturedStderr();
  EXPECT_FALSE(Loaded);
#ifdef __EMSCRIPTEN__
  // A library that does not load is a SystemError there, see LoadLibrary.
  EXPECT_NE(Err.find("no-such-cppinterop-lib: "), std::string::npos) << Err;
#else
  EXPECT_NE(Err.find("no-such-cppinterop-lib: library not found"),
            std::string::npos)
      << Err;
#endif
  testing::internal::CaptureStderr();
  EXPECT_FALSE(cppinterop_LoadLibrary("", true));
  EXPECT_EQ(testing::internal::GetCapturedStderr(),
            "LoadLibrary: no library name\n");
}

// Defined in CAPITestC.c, which is compiled as C.
extern "C" int capi_c_set_up(const char** Args, size_t NumArgs,
                             CppInterpRef* Made);

// A client in pure C makes an interpreter, declares and looks up through the
// hand-written C wrappers of CreateInterpreter, Declare and GetNamed, which
// return null or nonzero when they fail.
TYPED_TEST(CppInterOpTest, CAPI_SetUpFromC) {
  std::vector<const char*> Args = GetInterpreterArgs({});
  CppInterpRef I = {};
  testing::internal::CaptureStderr();
  const int FailedCheck = capi_c_set_up(Args.data(), Args.size(), &I);
  const std::string Err = testing::internal::GetCapturedStderr();
  EXPECT_EQ(FailedCheck, 0) << Err;
  // The refused CreateInterpreter and Declare say why, as C has no error to
  // look at; the silent Declare and GetNamed print nothing.
  EXPECT_EQ(Err, "CreateInterpreter: invalid argument\n"
                 "Declare: invalid argument\n");
  if (I.data) {
    EXPECT_TRUE(Cpp::DeleteInterpreter(I).ok());
  }
}

TYPED_TEST(CppInterOpTest, CAPI_ScopeQueries) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare("namespace CAPINs { class Foo {}; }").ok());

  Cpp::DeclRef global = cppinterop_GetGlobalScope();
  EXPECT_NE(global, nullptr);

  Cpp::DeclRef ns = ScopeOf("CAPINs", nullptr);
  EXPECT_NE(ns, nullptr);
  EXPECT_TRUE(cppinterop_IsNamespace(ns));
  EXPECT_FALSE(cppinterop_IsClass(ns));

  Cpp::DeclRef foo = ScopeOf("Foo", ns);
  EXPECT_NE(foo, nullptr);
  EXPECT_TRUE(cppinterop_IsClass(foo));
  EXPECT_TRUE(cppinterop_IsComplete(foo));

  Cpp::DeclRef parent = cppinterop_GetParentScope(foo);
  EXPECT_EQ(parent, ns);

  char* name = cppinterop_GetName(foo);
  EXPECT_STREQ(name, "Foo");
  free(name); // NOLINT
}

extern "C" int capi_c_scope_queries(void);

// Scope queries from C (CAPITestC.c), with GetNamed, which has a C form: a C
// caller sees the handles as plain structs and expects them back the C way.
TYPED_TEST(CppInterOpTest, CAPI_ScopeQueriesFromC) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare("namespace CAPICNs { class Foo {}; }").ok());
  EXPECT_EQ(capi_c_scope_queries(), 1);
}

TYPED_TEST(CppInterOpTest, CAPI_TypeQueries) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare("class CAPIType { int x; };").ok());

  Cpp::DeclRef scope = Named("CAPIType", nullptr);
  Cpp::TypeRef type = cppinterop_GetTypeFromScope(scope);
  EXPECT_NE(type, nullptr);

  Cpp::DeclRef back = cppinterop_GetScopeFromType(type);
  EXPECT_EQ(back, scope);

  EXPECT_FALSE(cppinterop_IsPointerType(type));
  EXPECT_FALSE(cppinterop_IsReferenceType(type));
  EXPECT_FALSE(cppinterop_IsEnumScope(scope));
  EXPECT_FALSE(cppinterop_IsBuiltin(type));
  EXPECT_FALSE(cppinterop_IsAbstract(scope));
  EXPECT_TRUE(cppinterop_IsPODType(type));
}

TYPED_TEST(CppInterOpTest, CAPI_FunctionQueries) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(
      Cpp::Declare("int capi_add(int a, int b) { return a + b; }").ok());

  Cpp::DeclRef fn = Named("capi_add", nullptr);
  EXPECT_NE(fn, nullptr);
  EXPECT_TRUE(cppinterop_IsFunction(fn));
  // Cross-kind narrowing is explicit via struct-init from .data, same as
  // on the C++ side.
  CppConstFuncRef fnAsFunc{fn.data};
  EXPECT_FALSE(cppinterop_IsMethod(fnAsFunc));
  EXPECT_EQ(cppinterop_GetFunctionNumArgs(fnAsFunc), 2U);
  EXPECT_EQ(cppinterop_GetFunctionRequiredArgs(fnAsFunc), 2U);

  // GetFunctionReturnType returns a Result, which has no C form yet.
  Cpp::TypeRef arg = cppinterop_GetFunctionArgType(fnAsFunc, 0);
  EXPECT_NE(arg, nullptr);

  char* sig = cppinterop_GetFunctionSignature(fnAsFunc);
  EXPECT_NE(sig, nullptr);
  EXPECT_TRUE(strstr(sig, "capi_add") != nullptr);
  free(sig); // NOLINT
}

TYPED_TEST(CppInterOpTest, CAPI_VariableQueries) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare("namespace CAPIVarNs { int gvar = 99; }").ok());

  Cpp::DeclRef ns = Named("CAPIVarNs", nullptr);
  Cpp::DeclRef var = Named("gvar", ns);
  EXPECT_NE(var, nullptr);
  EXPECT_TRUE(cppinterop_IsVariable(var));
}

TYPED_TEST(CppInterOpTest, CAPI_EnumQueries) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare("enum CAPIEnum { A, B, C };").ok());

  Cpp::DeclRef e = Named("CAPIEnum", nullptr);
  EXPECT_TRUE(cppinterop_IsEnumScope(e));
}

TYPED_TEST(CppInterOpTest, CAPI_TemplateQueries) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(
      Cpp::Declare("template<typename T> struct CAPITmpl { T val; };").ok());

  Cpp::DeclRef tmpl = Named("CAPITmpl", nullptr);
  EXPECT_TRUE(cppinterop_IsTemplate(tmpl));
  EXPECT_FALSE(cppinterop_IsTemplateSpecialization(tmpl));
}

TYPED_TEST(CppInterOpTest, CAPI_ClassMemberQueries) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare(R"(
    class CAPICls {
    public:
      int pub_var;
      void pub_fn() {}
      virtual void virt_fn() {}
      static void static_fn() {}
    };
  )")
                  .ok());

  Cpp::DeclRef cls = Named("CAPICls", nullptr);
  EXPECT_TRUE(cppinterop_HasDefaultConstructor(cls));
  EXPECT_TRUE(cppinterop_IsClassPolymorphic(cls));
}

TYPED_TEST(CppInterOpTest, CAPI_EnumFunctions) {
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Evaluate not supported in OOP JIT";
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare("const int ci = 42;").ok());

  Cpp::DeclRef scope = Named("ci", nullptr);
  Cpp::TypeRef type = cppinterop_GetVariableType(scope);

  // HasTypeQualifier takes QualKind (unsigned in C).
  // QualKind::kConst == 1U
  EXPECT_TRUE(cppinterop_HasTypeQualifier(type, /*kConst=*/1U));
  EXPECT_FALSE(cppinterop_HasTypeQualifier(type, /*kVolatile=*/2U));

  // RemoveTypeQualifier returns the unqualified type.
  Cpp::TypeRef unqual = cppinterop_RemoveTypeQualifier(type, /*kConst=*/1U);
  EXPECT_FALSE(cppinterop_HasTypeQualifier(unqual, /*kConst=*/1U));

  // HasAttribute takes AttrKind (unsigned in C).
  // AttrKind::None == 0U, AttrKind::Any == 1U << 0
  EXPECT_TRUE(cppinterop_HasAttribute(scope, /*None=*/0U));
  EXPECT_FALSE(cppinterop_HasAttribute(scope, /*Any=*/1U));

  // GetLanguage returns an InterpreterLanguage enum as unsigned char.
  // CXX == 5 (Unknown=0, Asm=1, CIR=2, LLVM_IR=3, C=4, CXX=5)
  EXPECT_EQ(cppinterop_GetLanguage({}), 5);
}

// Exercises the hand-written cppinterop_Evaluate C bridge. The C++ overload
// returning Cpp::Box has no C wrapper (NoCWrapper); C clients use this form.
TYPED_TEST(CppInterOpTest, CAPI_Evaluate) {
#ifdef EMSCRIPTEN_STATIC_LIBRARY
  GTEST_SKIP() << "Test fails for Emscipten static library build";
#endif
  if (TypeParam::isOutOfProcess)
    GTEST_SKIP() << "Evaluate not supported in OOP JIT";
  TestFixture::CreateInterpreter();

  bool had_error = true; // ensure success path clears it
  EXPECT_EQ(cppinterop_Evaluate("42", &had_error), 42);
  EXPECT_FALSE(had_error);

  // Null HadError pointer is documented as supported.
  EXPECT_EQ(cppinterop_Evaluate("7 * 6", nullptr), 42);

  // A pointer, as the address that it holds.
  ASSERT_TRUE(Cpp::Declare("int capi_eval_g = 5;").ok());
  had_error = true;
  EXPECT_EQ(cppinterop_Evaluate("&capi_eval_g", &had_error),
            static_cast<intptr_t>(VALUE_OF(Cpp::GetVariableOffset(
                VALUE_OF(Cpp::GetNamed("capi_eval_g"))))));
  EXPECT_FALSE(had_error);

  // Error path: function writes true to HadError and returns -1, all bits
  // of intptr_t set also where long has 32 bits (LLP64), for code that has
  // no value.
  had_error = false;
  EXPECT_EQ(cppinterop_Evaluate("class CAPIEvalNoValue {};", &had_error), -1);
  EXPECT_TRUE(had_error);

  // And for code that fails, whose error it prints. Captured: MSBuild's
  // error-regex takes Clang's diagnostics on stderr for a compile failure.
  had_error = false;
  testing::internal::CaptureStderr();
  EXPECT_EQ(cppinterop_Evaluate("capi_eval_undeclared", &had_error), -1);
  std::string Err = testing::internal::GetCapturedStderr();
  EXPECT_TRUE(had_error);
  EXPECT_NE(Err.find("capi_eval_undeclared"), std::string::npos) << Err;
}

TYPED_TEST(CppInterOpTest, CAPI_CollectionReturn) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare("enum CAPIColEnum { X, Y, Z };").ok());

  Cpp::DeclRef e = Named("CAPIColEnum", nullptr);
  Cpp::CppInterOpArray constants = cppinterop_GetEnumConstants(e);
  EXPECT_EQ(constants.size, 3U);
  EXPECT_NE(constants.data, nullptr);
  cppinterop_DisposeArray(constants);
}

TYPED_TEST(CppInterOpTest, CAPI_CollectionOutParam) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare(R"(
    struct CAPIMembers {
      int a;
      double b;
      static int c;
    };
  )")
                  .ok());

  Cpp::DeclRef cls = Named("CAPIMembers", nullptr);
  Cpp::CppInterOpArray members = cppinterop_GetDatamembers(cls);
  EXPECT_EQ(members.size, 2U); // a and b (not static c)
  cppinterop_DisposeArray(members);

  Cpp::CppInterOpArray statics = cppinterop_GetStaticDatamembers(cls);
  EXPECT_EQ(statics.size, 1U); // only c
  cppinterop_DisposeArray(statics);
}

TYPED_TEST(CppInterOpTest, CAPI_StringCollectionOutParam) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(
      Cpp::Declare("namespace CAPIStrNs { enum E1 { P, Q }; enum E2 { R }; }")
          .ok());

  Cpp::DeclRef ns = Named("CAPIStrNs", nullptr);
  Cpp::CppInterOpStringArray enums = cppinterop_GetEnums(ns);
  EXPECT_EQ(enums.size, 2U);
  // Verify the enum names are present (order may vary).
  bool foundE1 = false, foundE2 = false;
  for (size_t i = 0; i < enums.size; ++i) {
    if (strcmp(enums.data[i], "E1") == 0)
      foundE1 = true;
    if (strcmp(enums.data[i], "E2") == 0)
      foundE2 = true;
  }
  EXPECT_TRUE(foundE1);
  EXPECT_TRUE(foundE2);
  cppinterop_DisposeStringArray(enums);

  // Disposing an empty array should not crash.
  Cpp::CppInterOpArray empty = {nullptr, 0};
  cppinterop_DisposeArray(empty);
}

TYPED_TEST(CppInterOpTest, CAPI_GetClassTemplatedMethods) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare(R"(
    struct CAPITmplMethods {
      template<typename T> T get() { return T{}; }
      template<typename T> void set(T) {}
      void plain() {}
    };
  )")
                  .ok());

  Cpp::DeclRef cls = Named("CAPITmplMethods", nullptr);
  ASSERT_NE(cls, nullptr);

  // "get" has templated methods.
  Cpp::CppInterOpArray gets = cppinterop_GetClassTemplatedMethods("get", cls);
  EXPECT_EQ(gets.size, 1U);
  cppinterop_DisposeArray(gets);

  // "set" has templated methods.
  Cpp::CppInterOpArray sets = cppinterop_GetClassTemplatedMethods("set", cls);
  EXPECT_EQ(sets.size, 1U);
  cppinterop_DisposeArray(sets);

  // "plain" is not templated — should return empty.
  Cpp::CppInterOpArray plains =
      cppinterop_GetClassTemplatedMethods("plain", cls);
  EXPECT_EQ(plains.size, 0U);
  cppinterop_DisposeArray(plains);

  // Non-existent method — should return empty.
  Cpp::CppInterOpArray none =
      cppinterop_GetClassTemplatedMethods("nonexistent", cls);
  EXPECT_EQ(none.size, 0U);
  cppinterop_DisposeArray(none);
}

TYPED_TEST(CppInterOpTest, CAPI_StringFunctions) {
  TestFixture::CreateInterpreter();

  char* version = cppinterop_GetVersion();
  EXPECT_NE(version, nullptr);
  EXPECT_NE(version[0], '\0');
  free(version); // NOLINT
}

// --- Handle tagging death tests ---
// Verify that passing the wrong kind of handle (e.g. a Type where a
// Scope is expected) triggers an assertion. These only fire in debug
// builds with assertions enabled.

TYPED_TEST(CppInterOpTest, CAPI_OpaqueHandleTypes) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare("class HandleTest { int x; };").ok());

  // wrap/unwrap round-trip through the C++ API.
  auto raw = VALUE_OF(Cpp::GetNamed("HandleTest"));
  Cpp::DeclRef decl = Cpp::wrap<Cpp::DeclRef>(raw.data);
  EXPECT_EQ(Cpp::unwrap<void>(decl), raw.data);

  auto rawType = Cpp::GetTypeFromScope(raw);
  Cpp::TypeRef type = Cpp::wrap<Cpp::TypeRef>(rawType.data);
  EXPECT_EQ(Cpp::unwrap<void>(type), rawType.data);

  // DeclRef and TypeRef are distinct types:
  // Cpp::unwrap<void>(type) compiles — correct kind
  // Cpp::unwrap<void>(decl) compiles — correct kind
  // But passing TypeRef where DeclRef is expected would not compile
  // once the API signatures use the typed handles.
}

#include "BenchSupport.h"
#include "Utils.h"

#include "CppInterOp/CppInterOp.h"
#include "CppInterOp/CppInterOpTypes.h"

#include "clang/AST/ASTContext.h"
#include "clang/Basic/Version.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Sema/Sema.h"

#include "gtest/gtest.h"

#include <cstdint>

using namespace TestUtils;
using namespace llvm;
using namespace clang;

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_GetTypeAsString) {
  std::vector<Decl *> Decls;
  std::string code = R"(
    namespace N {
    class C {};
    struct S {};
    }

    N::C c;

    N::S s;

    int i;

    char ch = 'c';
    char & ch_r = ch;
    const char *ch_cp = "Hello!";
    char ch_arr[4];

  )";

  GetAllTopLevelDecls(code, Decls);
  QualType QT1 = llvm::dyn_cast<VarDecl>(Decls[1])->getType();
  QualType QT2 = llvm::dyn_cast<VarDecl>(Decls[2])->getType();
  QualType QT3 = llvm::dyn_cast<VarDecl>(Decls[3])->getType();
  QualType QT4 = llvm::dyn_cast<VarDecl>(Decls[4])->getType();
  QualType QT5 = llvm::dyn_cast<VarDecl>(Decls[5])->getType();
  QualType QT6 = llvm::dyn_cast<VarDecl>(Decls[6])->getType();
  QualType QT7 = llvm::dyn_cast<VarDecl>(Decls[7])->getType();
  EXPECT_EQ(MEASURE(GetTypeAsString)(QT1.getAsOpaquePtr()), "N::C");
  EXPECT_EQ(Cpp::GetTypeAsString(QT2.getAsOpaquePtr()),
          "N::S");
  EXPECT_EQ(Cpp::GetTypeAsString(QT3.getAsOpaquePtr()), "int");
  EXPECT_EQ(Cpp::GetTypeAsString(QT4.getAsOpaquePtr()), "char");
  EXPECT_EQ(Cpp::GetTypeAsString(QT5.getAsOpaquePtr()), "char &");
  EXPECT_EQ(Cpp::GetTypeAsString(QT6.getAsOpaquePtr()), "const char *");
  EXPECT_EQ(Cpp::GetTypeAsString(QT7.getAsOpaquePtr()), "char[4]");
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_GetSizeOfType) {
  std::vector<Decl *> Decls;
  std::string code =  R"(
    struct S {
      int a;
      double b;
    };

    char ch;
    int n;
    double d;
    S s;
    struct FwdDecl;
    FwdDecl *f;
    )";

  GetAllTopLevelDecls(code, Decls);

  EXPECT_EQ(VALUE_OF(Cpp::GetSizeOfType(Cpp::GetVariableType(Decls[1]))), 1);
  EXPECT_EQ(VALUE_OF(MEASURE(GetSizeOfType, "GetSizeOfType(builtin)")(
                Cpp::GetVariableType(Decls[2]))),
            4);
  EXPECT_EQ(VALUE_OF(MEASURE(GetSizeOfType, "GetSizeOfType(pointer)")(
                Cpp::GetVariableType(Decls[3]))),
            8);
  struct B {int a; double b;};
  EXPECT_EQ(VALUE_OF(MEASURE(GetSizeOfType)(Cpp::GetVariableType(Decls[4]))),
            sizeof(B));
  // FwdDecl has no definition.
  EXPECT_TRUE(Cpp::GetSizeOfType(Cpp::GetTypeFromScope(Decls[5])).reason() ==
              Cpp::UsageError::Incomplete);
  EXPECT_TRUE(Cpp::GetSizeOfType(nullptr).reason() ==
              Cpp::UsageError::InvalidArgument);
  EXPECT_EQ(VALUE_OF(Cpp::GetSizeOfType(Cpp::GetVariableType(Decls[6]))),
            sizeof(intptr_t));
}

TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_GetSizeOfTypeClassArray) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare(R"(
    struct Fwd;
    extern Fwd fwds[2][3];
    extern Fwd unk[];
    struct Empty {};
    extern Empty empties[3];
    template <typename T> struct W { T t; };
    extern W<int> ws[2];
  )")
                  .ok());
  auto SizeOfVar = [](const char* Name) {
    return Cpp::GetSizeOfType(
        Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed(Name))));
  };
  // An array of an incomplete class has no layout to measure.
  EXPECT_TRUE(SizeOfVar("fwds").reason() == Cpp::UsageError::Incomplete);
  EXPECT_TRUE(SizeOfVar("unk").reason() == Cpp::UsageError::Incomplete);
  EXPECT_EQ(VALUE_OF(SizeOfVar("empties")), 3U);
  EXPECT_EQ(VALUE_OF(SizeOfVar("ws")), 2 * sizeof(int));
}

TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_GetSizeOfTypeEnum) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare(R"(
    enum E { e };
    enum E8 : long long { e8 };
    enum class E1 : char { e1 };
  )")
                  .ok());
  auto SizeOfEnum = [](const char* Name) {
    return VALUE_OF(Cpp::GetSizeOfType(
        Cpp::GetTypeFromScope(VALUE_OF(Cpp::GetNamed(Name)))));
  };
  EXPECT_EQ(SizeOfEnum("E"), sizeof(int));
  EXPECT_EQ(SizeOfEnum("E8"), sizeof(long long));
  EXPECT_EQ(SizeOfEnum("E1"), sizeof(char));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_GetCanonicalType) {
  std::vector<Decl *> Decls;
  std::string code =  R"(
    typedef int I;
    typedef double D;

    I n;
    D d;
    )";

  GetAllTopLevelDecls(code, Decls);

  auto D2 = Cpp::GetVariableType(Decls[2]);
  auto D3 = Cpp::GetVariableType(Decls[3]);
  auto D4 = nullptr;

  EXPECT_EQ(Cpp::GetTypeAsString(D2), "I");
  EXPECT_EQ(Cpp::GetTypeAsString(MEASURE(GetCanonicalType)(D2)), "int");
  EXPECT_EQ(Cpp::GetTypeAsString(D3), "D");
  EXPECT_EQ(Cpp::GetTypeAsString(Cpp::GetCanonicalType(D3)), "double");
  EXPECT_EQ(Cpp::GetTypeAsString(
                MEASURE(GetCanonicalType, "E GetCanonicalType(null)")(D4)),
            "NULL TYPE");
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_GetType) {
  TestFixture::CreateInterpreter();

  std::string code =  R"(
    class A {};
    )";

  Interp->declare(code);

  EXPECT_EQ(Cpp::GetTypeAsString(
                VALUE_OF(MEASURE(GetType, "GetType(builtin)")("int"))),
            "int");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("double"))), "double");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(MEASURE(GetType)("A"))), "A");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("unsigned char"))),
            "unsigned char");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("signed char"))),
            "signed char");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("unsigned short"))),
            "unsigned short");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("unsigned int"))),
            "unsigned int");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("unsigned long"))),
            "unsigned long");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("unsigned long long"))),
            "unsigned long long");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("signed short"))),
            "short");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("signed int"))), "int");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("signed long"))),
            "long");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("signed long long"))),
            "long long");
  EXPECT_TRUE(Cpp::GetType("struct").reason() == Cpp::LookupError::NotFound);
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_GetTypeWithParent) {
  TestFixture::CreateInterpreter();

  Interp->declare(R"(
    namespace NS {
      struct Test {};
      using testptr = Test*;       // alias whose target is Test*, not Test
      using testref = Test&;       // alias whose target is a reference
      typedef Test testtd;         // classic typedef to a class
      class Member {};
    }
  )");

  Cpp::DeclRef ns = VALUE_OF(Cpp::GetNamed("NS"));
  ASSERT_TRUE(ns);

  // Builtin fast-path is independent of a scope parent: `int` resolves
  // identically with and without a scope.
  EXPECT_EQ(VALUE_OF(Cpp::GetType("int")), VALUE_OF(Cpp::GetType("int", ns)));
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(
                MEASURE(GetType, "GetType(builtin, parent)")("int", ns))),
            "int");

  // Direct-member lookup via parent.
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("Test", ns))),
            "NS::Test");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("Member", ns))),
            "NS::Member");

  // The motivating case: a type alias whose underlying QualType carries
  // a pointer must round-trip with the pointer intact. GetTypeFromScope
  // routes TypeAliasDecl through TND->getUnderlyingType(), preserving
  // pointer / reference / cv qualifiers.
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("testptr", ns))),
            "NS::Test *");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("testref", ns))),
            "NS::Test &");
  EXPECT_EQ(Cpp::GetTypeAsString(VALUE_OF(Cpp::GetType("testtd", ns))),
            "NS::Test");

  // TU-only lookup (no parent) does NOT see members of NS.
  EXPECT_TRUE(MEASURE(GetType, "E GetType(miss)")("testptr").reason() ==
              Cpp::LookupError::NotFound)
      << "GetType(name) without a parent must not reach NS members";

  // Negative: a name not declared in the parent scope is not found.
  EXPECT_TRUE(Cpp::GetType("nope", ns).reason() == Cpp::LookupError::NotFound);

  // parent==nullptr is the historical behavior: TU-scope lookup,
  // builtins still resolved.
  EXPECT_EQ(Cpp::GetType("int", nullptr).value_or(nullptr),
            VALUE_OF(Cpp::GetType("int")));
  EXPECT_TRUE(Cpp::GetType("testptr", nullptr).reason() ==
              Cpp::LookupError::NotFound);
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_IsRecordType) {
  std::vector<Decl *> Decls;

  std::string code = R"(
    const int var0 = 0;
    const int &var1 = var0;
    const int *var2 = &var1;
    const int *&var3 = var2;
    const int var4[] = {};
    const int *var5[] = {var2};
    int var6 = 0;
    int &var7 = var6;
    int *var8 = &var7;
    int *&var9 = var8;
    int var10[] = {};
    int *var11[] = {var8};

    class C {
      public:
        int i;
    };
    const C cvar0{0};
    const C &cvar1 = cvar0;
    const C *cvar2 = &cvar1;
    const C *&cvar3 = cvar2;
    const C cvar4[] = {};
    const C *cvar5[] = {cvar2};
    C cvar6;
    C &cvar7 = cvar6;
    C *cvar8 = &cvar7;
    C *&cvar9 = cvar8;
    C cvar10[] = {};
    C *cvar11[] = {cvar8};
    )";
  GetAllTopLevelDecls(code, Decls);

  auto is_var_of_record_ty = [] (Decl *D) {
    return Cpp::IsRecordType(Cpp::GetVariableType(D));
  };

  EXPECT_FALSE(is_var_of_record_ty(Decls[0]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[1]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[2]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[3]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[4]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[5]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[6]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[7]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[8]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[9]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[10]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[11]));

  EXPECT_TRUE(MEASURE(IsRecordType)(Cpp::GetVariableType(Decls[13])));
  EXPECT_FALSE(is_var_of_record_ty(Decls[14]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[15]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[16]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[17]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[18]));
  EXPECT_TRUE(is_var_of_record_ty(Decls[19]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[20]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[21]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[22]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[23]));
  EXPECT_FALSE(is_var_of_record_ty(Decls[24]));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_GetUnderlyingType) {
  std::vector<Decl *> Decls;

  std::string code = R"(
    const int var0 = 0;
    const int &var1 = var0;
    const int *var2 = &var1;
    const int *&var3 = var2;
    const int var4[] = {};
    const int *var5[] = {var2};
    int var6 = 0;
    int &var7 = var6;
    int *var8 = &var7;
    int *&var9 = var8;
    int var10[] = {};
    int *var11[] = {var8};
    int var12[2][5];
    int ***var13;

    class C {
      public:
        int i;
    };
    const C cvar0{0};
    const C &cvar1 = cvar0;
    const C *cvar2 = &cvar1;
    const C *&cvar3 = cvar2;
    const C cvar4[] = {};
    const C *cvar5[] = {cvar2};
    C cvar6;
    C &cvar7 = cvar6;
    C *cvar8 = &cvar7;
    C *&cvar9 = cvar8;
    C cvar10[] = {};
    C *cvar11[] = {cvar8};
    C cvar12[2][5];
    C ***cvar13;

    enum E { e1, e2 };
    E evar0 = e1;
    )";
  GetAllTopLevelDecls(code, Decls);
  auto get_underly_var_type_as_str = [] (Decl *D) {
    return Cpp::GetTypeAsString(Cpp::GetUnderlyingType(Cpp::GetVariableType(D)));
  };
  EXPECT_EQ(get_underly_var_type_as_str(Decls[0]), "int");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[1]), "int");
  EXPECT_EQ(Cpp::GetTypeAsString(
                MEASURE(GetUnderlyingType)(Cpp::GetVariableType(Decls[2]))),
            "int");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[3]), "int");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[4]), "int");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[5]), "int");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[6]), "int");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[7]), "int");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[8]), "int");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[9]), "int");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[10]), "int");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[11]), "int");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[12]), "int");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[13]), "int");

  EXPECT_EQ(get_underly_var_type_as_str(Decls[15]), "C");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[16]), "C");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[17]), "C");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[18]), "C");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[19]), "C");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[20]), "C");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[21]), "C");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[22]), "C");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[23]), "C");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[24]), "C");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[25]), "C");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[26]), "C");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[27]), "C");
  EXPECT_EQ(get_underly_var_type_as_str(Decls[28]), "C");

  EXPECT_EQ(get_underly_var_type_as_str(Decls[30]), "E");
}

TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_IsUnderlyingTypeRecordType) {
  std::vector<Decl *> Decls;

  std::string code = R"(
    const int var0 = 0;
    const int &var1 = var0;
    const int *var2 = &var1;
    const int *&var3 = var2;
    const int var4[] = {};
    const int *var5[] = {var2};
    int var6 = 0;
    int &var7 = var6;
    int *var8 = &var7;
    int *&var9 = var8;
    int var10[] = {};
    int *var11[] = {var8};

    class C {
      public:
        int i;
    };
    const C cvar0{0};
    const C &cvar1 = cvar0;
    const C *cvar2 = &cvar1;
    const C *&cvar3 = cvar2;
    const C cvar4[] = {};
    const C *cvar5[] = {cvar2};
    C cvar6;
    C &cvar7 = cvar6;
    C *cvar8 = &cvar7;
    C *&cvar9 = cvar8;
    C cvar10[] = {};
    C *cvar11[] = {cvar8};
    )";
  GetAllTopLevelDecls(code, Decls);

  auto is_var_of_underly_record_ty = [] (Decl *D) {
    return Cpp::IsRecordType(Cpp::GetUnderlyingType(Cpp::GetVariableType(D)));
  };

  EXPECT_FALSE(is_var_of_underly_record_ty(Decls[0]));
  EXPECT_FALSE(is_var_of_underly_record_ty(Decls[1]));
  EXPECT_FALSE(is_var_of_underly_record_ty(Decls[2]));
  EXPECT_FALSE(is_var_of_underly_record_ty(Decls[3]));
  EXPECT_FALSE(is_var_of_underly_record_ty(Decls[4]));
  EXPECT_FALSE(is_var_of_underly_record_ty(Decls[5]));
  EXPECT_FALSE(is_var_of_underly_record_ty(Decls[6]));
  EXPECT_FALSE(is_var_of_underly_record_ty(Decls[7]));
  EXPECT_FALSE(is_var_of_underly_record_ty(Decls[8]));
  EXPECT_FALSE(is_var_of_underly_record_ty(Decls[9]));
  EXPECT_FALSE(is_var_of_underly_record_ty(Decls[10]));
  EXPECT_FALSE(is_var_of_underly_record_ty(Decls[11]));

  EXPECT_TRUE(is_var_of_underly_record_ty(Decls[13]));
  EXPECT_TRUE(is_var_of_underly_record_ty(Decls[14]));
  EXPECT_TRUE(is_var_of_underly_record_ty(Decls[15]));
  EXPECT_TRUE(is_var_of_underly_record_ty(Decls[16]));
  EXPECT_TRUE(is_var_of_underly_record_ty(Decls[17]));
  EXPECT_TRUE(is_var_of_underly_record_ty(Decls[18]));
  EXPECT_TRUE(is_var_of_underly_record_ty(Decls[19]));
  EXPECT_TRUE(is_var_of_underly_record_ty(Decls[20]));
  EXPECT_TRUE(is_var_of_underly_record_ty(Decls[21]));
  EXPECT_TRUE(is_var_of_underly_record_ty(Decls[22]));
  EXPECT_TRUE(is_var_of_underly_record_ty(Decls[23]));
  EXPECT_TRUE(is_var_of_underly_record_ty(Decls[24]));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_GetComplexType) {
  TestFixture::CreateInterpreter();

  auto get_complex_type_as_string = [&](const std::string& element_type) {
    auto ElementQT = VALUE_OF(Cpp::GetType(element_type));
    auto ComplexQT = Cpp::GetComplexType(ElementQT);
    return Cpp::GetTypeAsString(Cpp::GetCanonicalType(ComplexQT));
  };

  EXPECT_EQ(get_complex_type_as_string("int"), "_Complex int");
  EXPECT_EQ(get_complex_type_as_string("float"), "_Complex float");
  EXPECT_EQ(Cpp::GetTypeAsString(Cpp::GetCanonicalType(
                MEASURE(GetComplexType)(VALUE_OF(Cpp::GetType("double"))))),
            "_Complex double");
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_GetTypeFromScope) {
  std::vector<Decl*> Decls, SubDecls;

  std::string code = R"(
  namespace N {
    class C {};
    struct S {};
    int a = 10;
  }
    )";

  GetAllTopLevelDecls(code, Decls);
  EXPECT_EQ(Cpp::GetTypeAsString(Cpp::GetTypeFromScope(Decls[0])), "NULL TYPE");

  GetAllSubDecls(Decls[0], SubDecls);
  EXPECT_EQ(Cpp::GetTypeAsString(MEASURE(GetTypeFromScope)(SubDecls[0])),
            "N::C");
  EXPECT_EQ(Cpp::GetTypeAsString(Cpp::GetTypeFromScope(SubDecls[1])), "N::S");
  EXPECT_EQ(Cpp::GetTypeAsString(Cpp::GetTypeFromScope(SubDecls[2])), "int");
  EXPECT_EQ(Cpp::GetTypeAsString(Cpp::GetTypeFromScope(nullptr)), "NULL TYPE");
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_IsTypeDerivedFrom) {
  std::vector<Decl *> Decls;

  std::string code = R"(
      class A {};
      class B : A {};
      class C {};
      class D : B {};
      class E : A {};

      A a;
      B b;
      C c;
      D d;
      E e;
    )";

  GetAllTopLevelDecls(code, Decls);

  Cpp::TypeRef type_A = Cpp::GetVariableType(Decls[5]);
  Cpp::TypeRef type_B = Cpp::GetVariableType(Decls[6]);
  Cpp::TypeRef type_C = Cpp::GetVariableType(Decls[7]);
  Cpp::TypeRef type_D = Cpp::GetVariableType(Decls[8]);
  Cpp::TypeRef type_E = Cpp::GetVariableType(Decls[9]);

  EXPECT_TRUE(MEASURE(IsTypeDerivedFrom)(type_B, type_A));
  EXPECT_TRUE(Cpp::IsTypeDerivedFrom(type_D, type_B));
  EXPECT_TRUE(Cpp::IsTypeDerivedFrom(type_D, type_A));
  EXPECT_TRUE(Cpp::IsTypeDerivedFrom(type_E, type_A));

  EXPECT_FALSE(Cpp::IsTypeDerivedFrom(type_A, type_B));
  EXPECT_FALSE(Cpp::IsTypeDerivedFrom(type_C, type_A));
  EXPECT_FALSE(Cpp::IsTypeDerivedFrom(type_D, type_C));
  EXPECT_FALSE(Cpp::IsTypeDerivedFrom(type_B, type_D));
  EXPECT_FALSE(Cpp::IsTypeDerivedFrom(type_A, type_E));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_GetDimensions) {
  std::vector<Decl *> Decls, SubDecls;

  std::string code = R"(
      int a;
      int b[1];
      int c[1][2];
      int d[1][2][3];

      struct S1 {
        char ch[];
      };


      struct S2 {
        char ch[][3][4];
      };

      template <typename T>
      struct S3 {
        typedef T type;
      };
      S3<int[6]>::type arr;
    )";

  GetAllTopLevelDecls(code, Decls);

  std::vector<long int> dims, truth_dims;

  // Variable a
  dims = Cpp::GetDimensions(Cpp::GetVariableType(Decls[0]));
  truth_dims = std::vector<long int>({});
  EXPECT_EQ(dims.size(), truth_dims.size());
  for (unsigned i = 0; i < truth_dims.size() && i < dims.size(); i++)
  {
    EXPECT_EQ(dims[i], truth_dims[i]);
  }

  // Variable b
  dims = Cpp::GetDimensions(Cpp::GetVariableType(Decls[1]));
  truth_dims = std::vector<long int>({1});
  EXPECT_EQ(dims.size(), truth_dims.size());
  for (unsigned i = 0; i < truth_dims.size() && i < dims.size(); i++)
  {
    EXPECT_EQ(dims[i], truth_dims[i]);
  }

  // Variable c
  dims = MEASURE(GetDimensions)(Cpp::GetVariableType(Decls[2]));
  truth_dims = std::vector<long int>({1, 2});
  EXPECT_EQ(dims.size(), truth_dims.size());
  for (unsigned i = 0; i < truth_dims.size() && i < dims.size(); i++)
  {
    EXPECT_EQ(dims[i], truth_dims[i]);
  }

  // Variable d
  dims = Cpp::GetDimensions(Cpp::GetVariableType(Decls[3]));
  truth_dims = std::vector<long int>({1, 2, 3});
  EXPECT_EQ(dims.size(), truth_dims.size());
  for (unsigned i = 0; i < truth_dims.size() && i < dims.size(); i++)
  {
    EXPECT_EQ(dims[i], truth_dims[i]);
  }

  // Field S1::ch
  GetAllSubDecls(Decls[4], SubDecls);
  dims = Cpp::GetDimensions(Cpp::GetVariableType(SubDecls[1]));
  truth_dims = std::vector<long int>({Cpp::DimensionValue::UNKNOWN_SIZE});
  EXPECT_EQ(dims.size(), truth_dims.size());
  for (unsigned i = 0; i < truth_dims.size() && i < dims.size(); i++)
  {
    EXPECT_EQ(dims[i], truth_dims[i]);
  }

  // Field S2::ch
  GetAllSubDecls(Decls[5], SubDecls);
  dims = Cpp::GetDimensions(Cpp::GetVariableType(SubDecls[3]));
  truth_dims = std::vector<long int>({Cpp::DimensionValue::UNKNOWN_SIZE, 3, 4});
  EXPECT_EQ(dims.size(), truth_dims.size());
  for (unsigned i = 0; i < truth_dims.size() && i < dims.size(); i++)
  {
    EXPECT_EQ(dims[i], truth_dims[i]);
  }

  // Variable arr
  dims = Cpp::GetDimensions(Cpp::GetVariableType(Decls[7]));
  truth_dims = std::vector<long int>({6});
  EXPECT_EQ(dims.size(), truth_dims.size());
  for (unsigned i = 0; i < truth_dims.size() && i < dims.size(); i++)
  {
    EXPECT_EQ(dims[i], truth_dims[i]);
  }
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_IsPODType) {
  std::vector<Decl *> Decls;

  std::string code = R"(
    struct A {};
    struct B {
      int x;

     private:
      int y;
    };

    A a;
    B b;
    )";

  GetAllTopLevelDecls(code, Decls);
  EXPECT_TRUE(MEASURE(IsPODType)(Cpp::GetVariableType(Decls[2])));
  EXPECT_FALSE(Cpp::IsPODType(Cpp::GetVariableType(Decls[3])));
  EXPECT_FALSE(MEASURE(IsPODType, "E IsPODType(null)")(nullptr));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_IsTemplateParmType) {
  std::vector<Decl*> Decls;

  std::string code = R"(
    template <typename T> void f(T t, const T& r, int i) {}
    )";

  GetAllTopLevelDecls(code, Decls);

  EXPECT_TRUE(
      MEASURE(IsTemplateParmType)(Cpp::GetFunctionArgType(Decls[0], 0)));
  EXPECT_FALSE(Cpp::IsTemplateParmType(Cpp::GetFunctionArgType(Decls[0], 1)));
  EXPECT_FALSE(Cpp::IsTemplateParmType(Cpp::GetFunctionArgType(Decls[0], 2)));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_IsPackExpansionType) {
  std::vector<Decl*> Decls;

  std::string code = R"(
    template <typename T, typename... Ts> void f(T t, Ts... ts) {}
    template <typename... Ts> void g(const Ts&... ts) {}
    )";

  GetAllTopLevelDecls(code, Decls);

  EXPECT_FALSE(Cpp::IsPackExpansionType(Cpp::GetFunctionArgType(Decls[0], 0)));
  EXPECT_TRUE(
      MEASURE(IsPackExpansionType)(Cpp::GetFunctionArgType(Decls[0], 1)));
  EXPECT_TRUE(Cpp::IsPackExpansionType(Cpp::GetFunctionArgType(Decls[1], 0)));
  EXPECT_FALSE(Cpp::IsPackExpansionType(VALUE_OF(Cpp::GetType("int"))));
  EXPECT_FALSE(Cpp::IsPackExpansionType(nullptr));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_IsSmartPtrType) {
  std::vector<const char*> interpreter_args = {"-include", "new"};
  TestFixture::CreateInterpreter(interpreter_args);

  Interp->declare(R"(
    #include <memory>

    template<typename T>
    class derived_shared_ptr : public std::shared_ptr<T> {};
    template<typename T>
    class derived_unique_ptr : public std::unique_ptr<T> {};

    class C {};

    // std::auto_ptr<C> smart_ptr1; // Deprecated but passes the checks.
    std::shared_ptr<C> smart_ptr2;
    std::unique_ptr<C> smart_ptr3;
    std::weak_ptr<C> smart_ptr4;
    derived_shared_ptr<C> smart_ptr5;
    derived_unique_ptr<C> smart_ptr6;

    C *raw_ptr;
    C object();
  )");

  auto get_type_from_varname = [&](const std::string& varname) {
    return Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed(varname)));
  };

  //EXPECT_TRUE(Cpp::IsSmartPtrType(get_type_from_varname("smart_ptr1")));
  EXPECT_TRUE(Cpp::IsSmartPtrType(get_type_from_varname("smart_ptr2")));
  EXPECT_TRUE(MEASURE(IsSmartPtrType)(get_type_from_varname("smart_ptr3")));
  EXPECT_TRUE(Cpp::IsSmartPtrType(get_type_from_varname("smart_ptr4")));
  EXPECT_TRUE(Cpp::IsSmartPtrType(get_type_from_varname("smart_ptr5")));
  EXPECT_TRUE(Cpp::IsSmartPtrType(get_type_from_varname("smart_ptr6")));
  EXPECT_FALSE(Cpp::IsSmartPtrType(get_type_from_varname("raw_ptr")));
  EXPECT_FALSE(Cpp::IsSmartPtrType(get_type_from_varname("object")));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE,
                    TypeReflection_IsFunctionPointerType) {
  std::vector<const char*> interpreter_args = {"-include", "new"};
  TestFixture::CreateInterpreter(interpreter_args);

  Interp->declare(R"(
    typedef int (*int_func)(int, int);
    int sum(int x, int y) { return x + y; }
    int_func f = sum;
    int i = 2;
  )");

  EXPECT_TRUE(MEASURE(IsFunctionPointerType)(
      Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("f")))));
  EXPECT_FALSE(Cpp::IsFunctionPointerType(
      Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("i")))));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_IsFunctionConversion) {
  TestFixture::CreateInterpreter({"-std=c++17"});
  ASSERT_TRUE(Cpp::Declare(R"(
    int (*fp)(int);
    int (*nfp)(int) noexcept;
    long (*lfp)(int);
    int f(int) noexcept;
    struct S { int m(int) const noexcept; };
  )")
                  .ok());

  Cpp::TypeRef fp = Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("fp")));
  Cpp::TypeRef nfp = Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("nfp")));
  Cpp::TypeRef lfp = Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("lfp")));
  Cpp::TypeRef f = Cpp::GetTypeFromScope(VALUE_OF(Cpp::GetNamed("f")));
  Cpp::TypeRef m = Cpp::GetTypeFromScope(
      VALUE_OF(Cpp::GetNamed("m", VALUE_OF(Cpp::GetNamed("S")))));

  EXPECT_TRUE(MEASURE(IsFunctionConversion)(nfp, fp));
  EXPECT_FALSE(Cpp::IsFunctionConversion(fp, nfp));
  EXPECT_FALSE(Cpp::IsFunctionConversion(fp, fp));
  EXPECT_FALSE(Cpp::IsFunctionConversion(lfp, fp));

  EXPECT_TRUE(Cpp::IsFunctionConversion(f, Cpp::GetPointeeType(fp)));
  EXPECT_FALSE(Cpp::IsFunctionConversion(f, fp));
  EXPECT_FALSE(Cpp::IsFunctionConversion(m, Cpp::GetPointeeType(fp)));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_OperatorSpelling) {
  EXPECT_EQ(Cpp::GetSpellingFromOperator(Cpp::OP_Less), "<");
  EXPECT_EQ(MEASURE(GetSpellingFromOperator)(Cpp::OP_Plus), "+");
  EXPECT_EQ(MEASURE(GetOperatorFromSpelling)("->"), Cpp::OP_Arrow);
  EXPECT_EQ(Cpp::GetOperatorFromSpelling("()"), Cpp::OP_Call);
  EXPECT_EQ(MEASURE(GetOperatorFromSpelling,
                    "E GetOperatorFromSpelling(miss)")("invalid"),
            Cpp::OP_None);
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_TypeQualifiers) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare(R"(
    int *a;
    int *__restrict__ b;
    int *const c = 0;
    int *volatile d;
    int *const volatile e = nullptr;
    int *__restrict__ const f = nullptr;
    int *__restrict__ volatile g;
    int *__restrict__ const volatile h = nullptr;
  )")
                  .ok());

  Cpp::TypeRef a = Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("a")));
  Cpp::TypeRef b = Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("b")));
  Cpp::TypeRef c = Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("c")));
  Cpp::TypeRef d = Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("d")));
  Cpp::TypeRef e = Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("e")));
  Cpp::TypeRef f = Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("f")));
  Cpp::TypeRef g = Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("g")));
  Cpp::TypeRef h = Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("h")));

  EXPECT_FALSE(MEASURE(HasTypeQualifier, "E HasTypeQualifier(null)")(
      nullptr, Cpp::QualKind::Const));
  EXPECT_FALSE(MEASURE(RemoveTypeQualifier, "E RemoveTypeQualifier(null)")(
      nullptr, Cpp::QualKind::Const));
  EXPECT_FALSE(MEASURE(AddTypeQualifier, "E AddTypeQualifier(null)")(
      nullptr, Cpp::QualKind::Const));

  EXPECT_FALSE(Cpp::HasTypeQualifier(a, Cpp::QualKind::Const));
  EXPECT_FALSE(Cpp::HasTypeQualifier(a, Cpp::QualKind::Volatile));
  EXPECT_FALSE(Cpp::HasTypeQualifier(a, Cpp::QualKind::Restrict));
  EXPECT_TRUE(Cpp::HasTypeQualifier(b, Cpp::QualKind::Restrict));
  EXPECT_TRUE(MEASURE(HasTypeQualifier)(c, Cpp::QualKind::Const));
  EXPECT_TRUE(Cpp::HasTypeQualifier(d, Cpp::QualKind::Volatile));
  EXPECT_TRUE(
      Cpp::HasTypeQualifier(e, Cpp::QualKind::Const | Cpp::QualKind::Volatile));
  EXPECT_TRUE(
      Cpp::HasTypeQualifier(f, Cpp::QualKind::Const | Cpp::QualKind::Restrict));
  EXPECT_TRUE(Cpp::HasTypeQualifier(g, Cpp::QualKind::Volatile |
                                           Cpp::QualKind::Restrict));
  EXPECT_TRUE(Cpp::HasTypeQualifier(h, Cpp::QualKind::Const |
                                           Cpp::QualKind::Volatile |
                                           Cpp::QualKind::Restrict));

  EXPECT_EQ(a, Cpp::RemoveTypeQualifier(b, Cpp::QualKind::Restrict));
  EXPECT_EQ(a, MEASURE(RemoveTypeQualifier)(c, Cpp::QualKind::Const));
  EXPECT_EQ(a, Cpp::RemoveTypeQualifier(d, Cpp::QualKind::Volatile));
  EXPECT_EQ(a, Cpp::RemoveTypeQualifier(e, Cpp::QualKind::Const |
                                               Cpp::QualKind::Volatile));
  EXPECT_EQ(a, Cpp::RemoveTypeQualifier(f, Cpp::QualKind::Const |
                                               Cpp::QualKind::Restrict));
  EXPECT_EQ(a, Cpp::RemoveTypeQualifier(g, Cpp::QualKind::Volatile |
                                               Cpp::QualKind::Restrict));
  EXPECT_EQ(a, Cpp::RemoveTypeQualifier(h, Cpp::QualKind::Const |
                                               Cpp::QualKind::Volatile |
                                               Cpp::QualKind::Restrict));
  EXPECT_EQ(e, Cpp::RemoveTypeQualifier(h, Cpp::QualKind::Restrict));
  EXPECT_EQ(b, Cpp::RemoveTypeQualifier(h, Cpp::QualKind::Const |
                                               Cpp::QualKind::Volatile));

  // QualKind::All removes all qualifiers at once
  EXPECT_EQ(a, Cpp::RemoveTypeQualifier(h, Cpp::QualKind::All));
  EXPECT_EQ(a, Cpp::RemoveTypeQualifier(e, Cpp::QualKind::All));
  EXPECT_EQ(a, Cpp::RemoveTypeQualifier(b, Cpp::QualKind::All));
  // Already unqualified type is unchanged
  EXPECT_EQ(a, Cpp::RemoveTypeQualifier(a, Cpp::QualKind::All));

  EXPECT_EQ(c, MEASURE(AddTypeQualifier)(a, Cpp::QualKind::Const));
  EXPECT_EQ(d, Cpp::AddTypeQualifier(a, Cpp::QualKind::Volatile));
  EXPECT_EQ(b, Cpp::AddTypeQualifier(a, Cpp::QualKind::Restrict));
  EXPECT_EQ(h, Cpp::AddTypeQualifier(a, Cpp::QualKind::Const |
                                            Cpp::QualKind::Volatile |
                                            Cpp::QualKind::Restrict));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_IsIntegerType) {
  std::vector<Decl*> Decls;
  std::string code = R"(
    int a;
    int *b;
    double c;
    enum A { x, y };
    A evar = x;
    char k;
    long int l;
    unsigned int m;
    unsigned long n;
  )";

  GetAllTopLevelDecls(code, Decls);

  Cpp::Signedness sign;
  EXPECT_TRUE(Cpp::IsIntegerType(Cpp::GetVariableType(Decls[0])));
  EXPECT_FALSE(Cpp::IsIntegerType(Cpp::GetVariableType(Decls[1])));
  EXPECT_FALSE(Cpp::IsIntegerType(Cpp::GetVariableType(Decls[2])));
  EXPECT_TRUE(Cpp::IsIntegerType(Cpp::GetVariableType(Decls[4])));
  EXPECT_TRUE(Cpp::IsIntegerType(Cpp::GetVariableType(Decls[5])));
  EXPECT_TRUE(Cpp::IsIntegerType(Cpp::GetVariableType(Decls[6])));

  // Check signedness via out parameter
  EXPECT_TRUE(MEASURE(IsIntegerType)(Cpp::GetVariableType(Decls[0]), &sign));
  EXPECT_EQ(sign, Cpp::Signedness::kSigned); // int
  EXPECT_TRUE(Cpp::IsIntegerType(Cpp::GetVariableType(Decls[7]), &sign));
  EXPECT_EQ(sign, Cpp::Signedness::kUnsigned); // unsigned int
  EXPECT_TRUE(Cpp::IsIntegerType(Cpp::GetVariableType(Decls[8]), &sign));
  EXPECT_EQ(sign, Cpp::Signedness::kUnsigned); // unsigned long
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_IsFloatingType) {
  std::vector<Decl*> Decls;
  std::string code = R"(
    float a;
    double b;
    long double c;
    int d;
    char e;
  )";

  GetAllTopLevelDecls(code, Decls);

  EXPECT_TRUE(Cpp::IsFloatingType(Cpp::GetVariableType(Decls[0])));
  EXPECT_TRUE(MEASURE(IsFloatingType)(Cpp::GetVariableType(Decls[1])));
  EXPECT_TRUE(Cpp::IsFloatingType(Cpp::GetVariableType(Decls[2])));
  EXPECT_FALSE(Cpp::IsFloatingType(Cpp::GetVariableType(Decls[3])));
  EXPECT_FALSE(Cpp::IsFloatingType(Cpp::GetVariableType(Decls[4])));
  EXPECT_FALSE(Cpp::IsFloatingType(nullptr));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_IsVoidPointerType) {
  std::vector<Decl*> Decls;
  std::string code = R"(
    class A {};
    using VoidPtrType = void*;
    VoidPtrType a = nullptr;
    void * b = nullptr;
    A *pa = nullptr;
  )";

  GetAllTopLevelDecls(code, Decls);

  EXPECT_EQ(Cpp::GetTypeAsString(Cpp::GetVariableType(Decls[2])),
            "VoidPtrType");
  EXPECT_TRUE(MEASURE(IsVoidPointerType)(Cpp::GetVariableType(Decls[2])));
  EXPECT_TRUE(Cpp::IsVoidPointerType(Cpp::GetVariableType(Decls[3])));
  EXPECT_FALSE(Cpp::IsVoidPointerType(Cpp::GetVariableType(Decls[4])));
}

MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_IsSameType) {
  std::vector<Decl*> Decls;

  std::string code = R"(
    #include <cstdarg>

    typedef std::va_list VaListAlias;
    std::va_list va1;
    VaListAlias va2;
    const int ci = 0;
    int const ic = 0;
    signed int si1 = 0;
    int si2 = 0;
    void *x;
  )";

  GetAllTopLevelDecls(code, Decls);
  ASTContext& Ctxt = Interp->getCI()->getASTContext();
  Decls.assign(Decls.end() - 8, Decls.end());

  EXPECT_TRUE(MEASURE(IsSameType)(VALUE_OF(Cpp::GetType("bool")),
                                  Ctxt.BoolTy.getAsOpaquePtr()));
  EXPECT_TRUE(Cpp::IsSameType(VALUE_OF(Cpp::GetType("float")),
                              Ctxt.FloatTy.getAsOpaquePtr()));
  EXPECT_TRUE(Cpp::IsSameType(VALUE_OF(Cpp::GetType("long")),
                              Ctxt.LongTy.getAsOpaquePtr()));
  EXPECT_TRUE(Cpp::IsSameType(VALUE_OF(Cpp::GetType("long long")),
                              Ctxt.LongLongTy.getAsOpaquePtr()));
  EXPECT_TRUE(Cpp::IsSameType(VALUE_OF(Cpp::GetType("short")),
                              Ctxt.ShortTy.getAsOpaquePtr()));
  EXPECT_TRUE(Cpp::IsSameType(VALUE_OF(Cpp::GetType("char")),
                              Ctxt.CharTy.getAsOpaquePtr()));
  EXPECT_TRUE(Cpp::IsSameType(VALUE_OF(Cpp::GetType("unsigned char")),
                              Ctxt.UnsignedCharTy.getAsOpaquePtr()));
  EXPECT_TRUE(Cpp::IsSameType(VALUE_OF(Cpp::GetType("unsigned int")),
                              Ctxt.UnsignedIntTy.getAsOpaquePtr()));

  EXPECT_TRUE(Cpp::IsSameType(Cpp::GetVariableType(Decls[7]),
                              Ctxt.VoidPtrTy.getAsOpaquePtr()));

  // Expect the typedef to std::va_list to be the same type
  EXPECT_TRUE(Cpp::IsSameType(Cpp::GetVariableType(Decls[1]),
                              Cpp::GetVariableType(Decls[2])));
  EXPECT_TRUE(Cpp::IsSameType(Cpp::GetVariableType(Decls[3]),
                              Cpp::GetVariableType(Decls[4])));
  EXPECT_TRUE(Cpp::IsSameType(Cpp::GetVariableType(Decls[5]),
                              Cpp::GetVariableType(Decls[6])));
}

// The placeholder type of an expression, such as of an overload set, has no
// size.
TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_GetSizeOfPlaceholderType) {
  TestFixture::CreateInterpreter();
  ASTContext& C = Interp->getCI()->getASTContext();
  EXPECT_TRUE(Cpp::GetSizeOfType(C.OverloadTy.getAsOpaquePtr()).reason() ==
              Cpp::UsageError::InvalidArgument);
}

// Nothing derives from what is no class: the derived class is not even
// instantiated to find out.
TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_IsTypeDerivedFromNoClass) {
  TestFixture::CreateInterpreter();
  ASSERT_TRUE(Cpp::Declare("template <class T> struct NC { T t; };"
                           "NC<int>* nc_ptr;")
                  .ok());
  Cpp::TypeRef Spec = Cpp::GetPointeeType(
      Cpp::GetVariableType(VALUE_OF(Cpp::GetNamed("nc_ptr"))));
  Cpp::TypeRef Int = VALUE_OF(Cpp::GetType("int"));
  EXPECT_FALSE(Cpp::IsTypeDerivedFrom(Spec, Int));
  const auto* RD = QualType::getFromOpaquePtr(Spec.data)->getAsCXXRecordDecl();
  ASSERT_TRUE(RD);
  EXPECT_FALSE(RD->hasDefinition());
}

// A null type is of no kind and has no related type.
MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, TypeReflection_NullType) {
  TestFixture::CreateInterpreter();
  Cpp::TypeRef Null = nullptr;
  Cpp::TypeRef Int = VALUE_OF(Cpp::GetType("int"));
  EXPECT_FALSE(MEASURE(IsPointerType, "E IsPointerType(null)")(Null));
  EXPECT_FALSE(MEASURE(IsReferenceType, "E IsReferenceType(null)")(Null));
  EXPECT_FALSE(MEASURE(IsRecordType, "E IsRecordType(null)")(Null));
  EXPECT_FALSE(MEASURE(IsEnumType, "E IsEnumType(null)")(Null));
  EXPECT_FALSE(MEASURE(IsSmartPtrType, "E IsSmartPtrType(null)")(Null));
  EXPECT_FALSE(
      MEASURE(IsFunctionPointerType, "E IsFunctionPointerType(null)")(Null));
  EXPECT_FALSE(
      MEASURE(IsFunctionProtoType, "E IsFunctionProtoType(null)")(Null));
  EXPECT_FALSE(MEASURE(IsLambdaClass, "E IsLambdaClass(null)")(Null));
  EXPECT_FALSE(MEASURE(IsTemplateParmType, "E IsTemplateParmType(null)")(Null));
  EXPECT_FALSE(MEASURE(IsBuiltin, "E IsBuiltin(null)")(Null));
  EXPECT_FALSE(
      MEASURE(IsTypeDerivedFrom, "E IsTypeDerivedFrom(null)")(Null, Int));
  EXPECT_FALSE(Cpp::IsTypeDerivedFrom(Int, Null));
  EXPECT_FALSE(
      MEASURE(IsFunctionConversion, "E IsFunctionConversion(null)")(Null, Int));
  EXPECT_FALSE(Cpp::IsFunctionConversion(Int, Null));
  EXPECT_EQ(MEASURE(GetValueKind, "E GetValueKind(null)")(Null),
            Cpp::ValueKind::None);
  EXPECT_FALSE(MEASURE(GetPointerType, "E GetPointerType(null)")(Null));
  EXPECT_FALSE(MEASURE(GetReferencedType, "E GetReferencedType(null)")(Null));
  EXPECT_FALSE(MEASURE(GetComplexType, "E GetComplexType(null)")(Null));
  EXPECT_FALSE(MEASURE(GetScopeFromType, "E GetScopeFromType(null)")(Null));
  EXPECT_TRUE(MEASURE(GetSizeOfType, "E GetSizeOfType(null)")(Null).reason() ==
              Cpp::UsageError::InvalidArgument);
  std::vector<Cpp::TypeRef> sig;
  MEASURE(GetFnTypeSignature, "E GetFnTypeSignature(null)")
  (Null, bench::out(sig));
  EXPECT_TRUE(sig.empty());
  // Measured error cases that the checks above do not make.
  EXPECT_FALSE(
      MEASURE(GetNonReferenceType, "E GetNonReferenceType(null)")(Null));
  EXPECT_FALSE(MEASURE(GetPointeeType, "E GetPointeeType(null)")(Null));
  EXPECT_EQ(MEASURE(GetTypeAsString, "E GetTypeAsString(null)")(Null),
            "NULL TYPE");
  EXPECT_FALSE(MEASURE(GetUnderlyingType, "E GetUnderlyingType(null)")(Null));
  EXPECT_TRUE(MEASURE(GetDimensions, "E GetDimensions(null)")(Null).empty());
  EXPECT_FALSE(MEASURE(GetIntegerTypeFromEnumType,
                       "E GetIntegerTypeFromEnumType(null)")(Null));
  EXPECT_FALSE(
      MEASURE(IsPackExpansionType, "E IsPackExpansionType(null)")(Null));
  EXPECT_FALSE(MEASURE(IsIntegerType, "E IsIntegerType(null)")(Null));
  EXPECT_FALSE(MEASURE(IsFloatingType, "E IsFloatingType(null)")(Null));
  EXPECT_FALSE(MEASURE(IsSameType, "E IsSameType(null)")(Null, Int));
  EXPECT_FALSE(MEASURE(IsVoidPointerType, "E IsVoidPointerType(null)")(Null));
}

#include "CppInterOp/Dispatch.h"
#include "TestPaths.h"
#include "CppInterOp/CppInterOpTypes.h"

#include "gtest/gtest.h"

#include <string>

// These tests verify the dispatch mechanism itself (dlGetProcAddress,
// LoadDispatchAPI, UnloadDispatchAPI). They must NOT link against
// libCppInterOp to ensure true RTLD_LOCAL isolation.

// NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)

TEST(DispatchTest, DlGetProcAddress_Basic) {
  Cpp::CreateInterpreter({});
  Cpp::Declare("namespace N {} class C{}; int I;");

  using IsClassFn_t = bool (*)(Cpp::DeclRef);
  auto* IsClassFn = reinterpret_cast<IsClassFn_t>(dlGetProcAddress("IsClass"));
  EXPECT_NE(IsClassFn, nullptr) << "Failed to obtain API function pointer";

  auto ns = Cpp::GetNamed("N");
  auto cls = Cpp::GetNamed("C");
  auto var = Cpp::GetNamed("I");

  EXPECT_FALSE(IsClassFn(ns));
  EXPECT_TRUE(IsClassFn(cls));
  EXPECT_FALSE(IsClassFn(var));
}

TEST(DispatchTest, DlGetProcAddress_Unimplemented) {
  // dlGetProcAddress finds the library, dlsym's CppGetProcAddress, and calls
  // it with the unknown name. CppGetProcAddress returns nullptr and prints
  // a diagnostic to stderr.
  testing::internal::CaptureStderr();
  void* ptr = dlGetProcAddress("NonExistentFunction");
  std::string err = testing::internal::GetCapturedStderr();
  EXPECT_FALSE(err.empty());
  EXPECT_EQ(ptr, nullptr);
}

namespace {
void* FakeGetProc(const char* /*Name*/) { return nullptr; }
unsigned OtherVersion() { return CPPINTEROP_DISPATCH_ABI_VERSION + 1; }
unsigned ThisVersion() { return CPPINTEROP_DISPATCH_ABI_VERSION; }

// The symbols of a library with CppGetProcAddress and, if Version is not
// null, CppGetDispatchABIVersion.
auto FakeLib(unsigned (*Version)()) {
  return [Version](const char* Name) -> void* {
    if (std::string(Name) == "CppGetProcAddress")
      return reinterpret_cast<void*>(&FakeGetProc);
    if (std::string(Name) == "CppGetDispatchABIVersion")
      return reinterpret_cast<void*>(Version);
    return nullptr;
  };
}
} // namespace

// CheckedGetProc returns the CppGetProcAddress of a library of this version
// and, quietly, null for one without CppGetProcAddress. A library without
// CppGetDispatchABIVersion has version 1, the version of this client.
TEST(DispatchTest, CheckedGetProc) {
  using CppInternal::CheckedGetProc;
  testing::internal::CaptureStderr();
  EXPECT_EQ(CheckedGetProc([](const char*) -> void* { return nullptr; }, "L"),
            nullptr);
  EXPECT_EQ(CheckedGetProc(FakeLib(ThisVersion), "L"), &FakeGetProc);
  EXPECT_EQ(CheckedGetProc(FakeLib(nullptr), "L"), &FakeGetProc);
  EXPECT_EQ(testing::internal::GetCapturedStderr(), "");

  testing::internal::CaptureStderr();
  EXPECT_EQ(CheckedGetProc(FakeLib(OtherVersion), "L"), nullptr);
  const std::string Err = testing::internal::GetCapturedStderr();
  EXPECT_NE(
      Err.find("L has dispatch ABI version " + std::to_string(OtherVersion())),
      std::string::npos)
      << Err;
}

// A library with another version of the dispatch table is refused, instead
// of being called with the wrong signatures.
TEST(DispatchTest, RefusesOtherABIVersion) {
  Cpp::UnloadDispatchAPI();
  testing::internal::CaptureStderr();
  EXPECT_FALSE(Cpp::LoadDispatchAPI(DISPATCH_FAKE_LIB));
  const std::string Err = testing::internal::GetCapturedStderr();
  EXPECT_NE(Err.find(DISPATCH_FAKE_LIB " has dispatch ABI version 99"),
            std::string::npos)
      << Err;
  Cpp::UnloadDispatchAPI();
  EXPECT_TRUE(Cpp::LoadDispatchAPI(TestUtils::GetCppInterOpLibPath().c_str()));
}

TEST(DispatchTest, LoadUnloadCycle) {
  std::string libPath = TestUtils::GetCppInterOpLibPath();
  ASSERT_FALSE(libPath.empty())
      << "Set CPPINTEROP_BIN_DIR to the CppInterOp artifacts prefix";

  Cpp::UnloadDispatchAPI(); // make sure we're not loaded already...
  EXPECT_FALSE(Cpp::LoadDispatchAPI("some/random/invalid/directory.so"));

  Cpp::UnloadDispatchAPI(); // should reset for next load to be successful
  EXPECT_TRUE(Cpp::LoadDispatchAPI(libPath.c_str()));

  Cpp::UnloadDispatchAPI(); // should reset for next load to fail
  EXPECT_FALSE(Cpp::LoadDispatchAPI("some/other/random/invalid/directory.so"));

  // NOTE: minimize side-effects: reload assuming the static set is still
  // and other test may depend on this being loaded
  EXPECT_TRUE(Cpp::LoadDispatchAPI(libPath.c_str()));
}

// NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)

#include "CppInterOp/Dispatch.h"
#include "CppInterOp/Config.h"

#include "TestPaths.h"

#include "gtest/gtest.h"

#include <cstddef>
#include <string>
#include <vector>

#ifndef _WIN32
#include <dlfcn.h>
#endif

// These tests verify the dispatch mechanism itself (dlGetProcAddress,
// LoadDispatchAPI, UnloadDispatchAPI). They must NOT link against
// libCppInterOp to ensure true RTLD_LOCAL isolation.

// NOLINTBEGIN(cppcoreguidelines-pro-type-reinterpret-cast)

TEST(DispatchTest, DlGetProcAddress_Basic) {
  ASSERT_TRUE(Cpp::CreateInterpreter({}).ok());
  ASSERT_TRUE(Cpp::Declare("namespace N {} class C{}; int I;").ok());

  using IsClassFn_t = bool (*)(Cpp::DeclRef);
  auto* IsClassFn = reinterpret_cast<IsClassFn_t>(dlGetProcAddress("IsClass"));
  EXPECT_NE(IsClassFn, nullptr) << "Failed to obtain API function pointer";

  auto ns = Cpp::GetNamed("N").value_or(nullptr);
  auto cls = Cpp::GetNamed("C").value_or(nullptr);
  auto var = Cpp::GetNamed("I").value_or(nullptr);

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

#ifdef DISPATCH_FAKE_MODE // only the CMake build makes the library
// A library whose Results have the other check mode is refused, with a
// message that names the guard symbol of this client's mode.
TEST(DispatchTest, RefusesOtherCheckMode) {
#if CPPINTEROP_ENABLE_ABI_BREAKING_CHECKS
  const std::string Expected =
      "does not define cppinterop_abi_breaking_checks_on";
#else
  const std::string Expected =
      "does not define cppinterop_abi_breaking_checks_off";
#endif
  Cpp::UnloadDispatchAPI();
  testing::internal::CaptureStderr();
  EXPECT_FALSE(Cpp::LoadDispatchAPI(DISPATCH_FAKE_MODE));
  const std::string Err = testing::internal::GetCapturedStderr();
  // Once, before the entries of the table are looked up.
  size_t Count = 0;
  for (size_t At = Err.find(Expected); At != std::string::npos;
       At = Err.find(Expected, At + 1))
    ++Count;
  EXPECT_EQ(Count, 1U) << Err;
  EXPECT_EQ(Err.find("fake entry looked up"), std::string::npos) << Err;
  Cpp::UnloadDispatchAPI();
  EXPECT_TRUE(Cpp::LoadDispatchAPI(TestUtils::GetCppInterOpLibPath().c_str()));
}
#endif // DISPATCH_FAKE_MODE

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

#ifndef _WIN32
// The API slots of a Dispatch.h client are its own. If the library defined
// one too, a client in a process that has the library loaded globally would
// bind its slot to the library's. Nor does the library export the switch of
// JitCall tracing.
TEST(DispatchTest, LibraryDefinesNoClientSymbol) {
  std::string LibPath = TestUtils::GetCppInterOpLibPath();
  void* Lib = dlopen(LibPath.c_str(), RTLD_LAZY | RTLD_LOCAL);
  ASSERT_NE(Lib, nullptr) << dlerror();
  std::vector<std::string> Exported;
  auto Check = [&](const std::string& Symbol) {
    if (dlsym(Lib, Symbol.c_str()))
      Exported.push_back(Symbol);
  };
  // CppInternal::DispatchRaw::<DN>, mangled.
#define CPPINTEROP_API_FUNC(DN, CN, Ret, DeclArgs, CallArgs, RawTypes)         \
  Check("_ZN11CppInternal11DispatchRaw" + std::to_string(sizeof(#DN) - 1) +    \
        #DN "E");
#include "CppInterOp/CppInterOpAPI.inc"
  Check("_ZN3Cpp20EnableJitCallTracingEv");
  dlclose(Lib);
  std::string List;
  for (const std::string& Symbol : Exported)
    List += " " + Symbol;
  EXPECT_TRUE(Exported.empty()) << "exported:" << List;
}
#endif

// NOLINTEND(cppcoreguidelines-pro-type-reinterpret-cast)

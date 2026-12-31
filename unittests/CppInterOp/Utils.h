#ifndef CPPINTEROP_UNITTESTS_LIBCPPINTEROP_UTILS_H
#define CPPINTEROP_UNITTESTS_LIBCPPINTEROP_UTILS_H

#include "../../lib/CppInterOp/Compatibility.h"
#ifndef CPPINTEROP_USE_CLING
#include "../../lib/CppInterOp/CppInterOpInterpreter.h"
#endif
#include "../../lib/CppInterOp/Unwrap.h"

#include "CppInterOp/CppInterOp.h"
#include "CppInterOp/CppInterOpTypes.h"
#define CPPINTEROP_TEST_MODE CppInterOpTest

#include "gtest/gtest.h"

#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace clang;
using namespace llvm;

namespace clang {
class Decl;
}
#define Interp (Cpp::unwrap<compat::Interpreter>(Cpp::GetInterpreter()))
namespace TestUtils {

// Function-pointer / void* round-trip for vtable test/bench code, mirroring
// the lib-side VTableOverlay::BitCastFn. Sidesteps the conditionally-
// supported reinterpret_cast between fn and data pointers per
// [expr.reinterpret.cast]/6; memcpy is well-defined on every platform
// CppInterOp targets.
template <class To, class From> inline To BitCastFn(From f) noexcept {
  static_assert(sizeof(To) == sizeof(From));
  To to;
  std::memcpy(&to, &f, sizeof(to));
  return to;
}

struct TestConfig {
    std::string name;
    bool use_oop_jit;

    TestConfig(bool oop_jit, const std::string& n) 
        : name(std::move(n)), use_oop_jit(oop_jit) {}

    TestConfig() 
        : name("InProcessJIT"), use_oop_jit(false) {}
};

extern TestConfig current_config;

// Helper to get interpreter args with current config
std::vector<const char*>
GetInterpreterArgs(const std::vector<const char*>& base_args = {});

void GetAllTopLevelDecls(const std::string& code,
                         std::vector<clang::Decl*>& Decls,
                         bool filter_implicitGenerated = false,
                         const std::vector<const char*>& interpreter_args = {});
void GetAllSubDecls(clang::Decl* D, std::vector<clang::Decl*>& SubDecls,
                    bool filter_implicitGenerated = false);

// Whether the current interpreter can be restarted with -fmodules. cling
// mounts its runtime modulemaps (std.modulemap, ...) from the directory that
// holds cling/Interpreter/RuntimeUniverse.h; a build without them (e.g. ROOT
// with runtime_cxxmodules=OFF) aborts on -fmodules. Always true for
// clang-repl. Needs a running interpreter.
bool HasRuntimeModulemaps();

// Whether the ORC runtime and executor that --use-oop-jit needs can be
// found, probing like interpreter creation does. Without them, creation
// falls back to in-process JIT.
bool HasOutOfProcessRuntime();

// The first method of `scope` called `name` (taking `nargs` arguments, if
// given), or a null FuncRef. Inline, so that test binaries that do not link
// Utils.cpp can use it.
inline Cpp::FuncRef FindMethod(Cpp::DeclRef scope, const std::string& name,
                               int nargs = -1) {
  std::vector<Cpp::FuncRef> methods;
  Cpp::GetClassMethods(scope, methods);
  for (auto m : methods)
    if (Cpp::GetName(Cpp::DeclRef{m.data}) == name &&
        (nargs < 0 || Cpp::GetFunctionNumArgs(m) == size_t(nargs)))
      return m;
  return nullptr;
}

// The value of \p R. If \p R has an error, fails the test at \p File and
// \p Line with its message and returns a default T (a handle's is null; the
// test goes on without a value), or, for a T without one, aborts the test
// binary. Use VALUE_OF.
template <typename T, typename E>
T valueOf(cppinterop_result::Result<T, E>&& R, const char* File, int Line) {
  if (!R.ok()) {
    ADD_FAILURE_AT(File, Line) << "unexpected error: " << R.message();
    // A T that cannot be made empty, such as a JitCall, aborts the binary.
    if constexpr (std::is_default_constructible_v<T>)
      return T();
    else
      std::abort();
  }
  return std::move(R).value();
}
} // end namespace TestUtils

// The value of a Result that the test expects to succeed; an error fails the
// test where VALUE_OF is used.
#define VALUE_OF(...) TestUtils::valueOf((__VA_ARGS__), __FILE__, __LINE__)

bool IsTargetX86();

// OOP-JIT is incompatible with three configurations and is excluded
// from the typed-test matrix wholesale (rather than per-test) when
// any applies:
//   * Any sanitizer (ASan/MSan/TSan): upstream LLVM ORC trips
//     `Resolving symbol with incorrect flags`
//     (`llvm/lib/ExecutionEngine/Orc/Core.cpp`, the JITSymbolFlags
//     compare under `OL_notifyResolved`) because
//     sanitizer-instrumented common symbols carry flags the host
//     process didn't declare; the EPC boundary surfaces the
//     mismatch. In-process JIT is unaffected.
//   * Emscripten: the OOP path requires fork/exec + a separate
//     executor binary, which the wasm runtime doesn't provide.
//   * Cling: the backend has no out-of-process executor and does not
//     know `--use-oop-jit`; the flag reaches cling as an unknown
//     argument and the variant runs in-process, repeating every
//     InProcessJIT test under the other name.
#if defined(__has_feature)
#  if __has_feature(address_sanitizer) ||                                      \
      __has_feature(memory_sanitizer) ||                                       \
      __has_feature(thread_sanitizer)
#    define CPPINTEROP_OOP_DISABLED 1
#  endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#  define CPPINTEROP_OOP_DISABLED 1
#endif
#if defined(__EMSCRIPTEN__)
#  define CPPINTEROP_OOP_DISABLED 1
#endif
#if defined(CPPINTEROP_USE_CLING)
#  define CPPINTEROP_OOP_DISABLED 1
#endif

// Address-sanitized build (gcc spells it __SANITIZE_ADDRESS__, clang
// __has_feature).
#if defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define CPPINTEROP_ASAN_BUILD 1
#  endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#  define CPPINTEROP_ASAN_BUILD 1
#endif

// Define type tags for each configuration
struct InProcessJITConfig {
  static constexpr bool isOutOfProcess = false;
  static constexpr const char* name = "InProcessJIT";
};

#if LLVM_VERSION_MAJOR > 21 && !defined(_WIN32) &&                             \
    !defined(CPPINTEROP_OOP_DISABLED)
struct OutOfProcessJITConfig {
  static constexpr bool isOutOfProcess = true;
  static constexpr const char* name = "OutOfProcessJIT";
};
#endif

// Define typed test fixture
template <typename Config> class CPPINTEROP_TEST_MODE : public ::testing::Test {
protected:
  void SetUp() override {
    TestUtils::current_config =
        TestUtils::TestConfig{Config::isOutOfProcess, Config::name};
    // The fallback would run every InProcessJIT test again under this name,
    // and report OOP-only failures as passing.
    if (Config::isOutOfProcess && !TestUtils::HasOutOfProcessRuntime())
      GTEST_SKIP() << "Out-of-process JIT runtime not found";
  }

public:
  static Cpp::InterpRef
  CreateInterpreter(const std::vector<const char*>& Args = {},
                    const std::vector<const char*>& GpuArgs = {}) {
    auto mergedArgs = TestUtils::GetInterpreterArgs(Args);
    auto I = Cpp::CreateInterpreter(mergedArgs, GpuArgs);
    // A null interpreter fails the test where it is used; why is here.
    if (!I.ok())
      ADD_FAILURE() << "CreateInterpreter: " << I.message();
    return std::move(I).value_or(nullptr);
  }

  bool IsOutOfProcess() {
    return Config::isOutOfProcess;
  }

  /// Whether a link that fails can hang: out of process on ELF, where ORC's
  /// ELFDebugObjectPlugin can deadlock, see FailedLinkMayHangReason. Only an
  /// ELF target has that plugin.
  static bool FailedLinkMayHang() {
#ifdef __ELF__
    return Config::isOutOfProcess;
#else
    return false;
#endif
  }
  static constexpr const char* FailedLinkMayHangReason =
      "Out of process, ORC's ELFDebugObjectPlugin can deadlock on a failed "
      "link: notifyFailed holds PendingObjsLock while it waits on "
      "FinalizeFuture, which the finalize callback fulfils after taking that "
      "lock";
};

struct JITConfigNameGenerator {
  template <typename T>
  static std::string GetName(int) {
    return T::name;
  }
};

#if LLVM_VERSION_MAJOR > 21 && !defined(_WIN32) &&                             \
    !defined(CPPINTEROP_OOP_DISABLED)
using CppInterOpTestTypes = ::testing::Types<InProcessJITConfig, OutOfProcessJITConfig>;
#else
using CppInterOpTestTypes = ::testing::Types<InProcessJITConfig>;
#endif

TYPED_TEST_SUITE(CPPINTEROP_TEST_MODE, CppInterOpTestTypes,
                 JITConfigNameGenerator);

#endif // CPPINTEROP_UNITTESTS_LIBCPPINTEROP_UTILS_H

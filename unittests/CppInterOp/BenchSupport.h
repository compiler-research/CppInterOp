//===--- BenchSupport.h - Measured regions in the unit tests ----*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A unit test measures an API function (a def of CppInterOp.td) by making
// one of its calls a region with a row name; see benchmarks/README.md:
//
//   MEASURED_TYPED_TEST(CPPINTEROP_TEST_MODE, ScopeReflection_GetNamed) {
//     ...
//     Cpp::DeclRef cl_C = MEASURE(GetNamed)("C", ns_N2);
//
// MEASURE(API)(args...) is the call Cpp::API(args...), its row named API
// (MEASURE(API, "row") names it otherwise), its arguments evaluated once,
// outside the region; their conversions to the parameter types (a
// std::string from a literal) are in each call. In a test run, a
// region runs its call or block twice and fails if the two outcomes differ
// (isSet() and keep() below say what an outcome is); the test's assertions
// check the outcome. Under `CppInterOpTests --bench`, which runs the tests
// with regions alone and in-process, it calls it 3 times, then N times (200
// by default, MEASURE_N for others; BENCH_OPS replaces it) between
// bench_region_begin and bench_region_end, which ci-workflows'
// benchmark-measure counts in on Linux (ELF); elsewhere nothing counts them.
// A row name is the region's row in the comparison of a pull request with
// its base: keep it. A build without the measured tests (CPPINTEROP_MEASURED
// unset: Windows, WebAssembly, in-tree) runs each region once.
//
//===----------------------------------------------------------------------===//

// Why the NOLINT: llvm-header-guard derives the guard from the absolute
// path outside include/ and lib/, as for TestPaths.h.
#ifndef CPPINTEROP_UNITTESTS_BENCHSUPPORT_H // NOLINT(llvm-header-guard)
#define CPPINTEROP_UNITTESTS_BENCHSUPPORT_H

#include "CppInterOp/CppInterOp.h"

#include "gtest/gtest.h"

#include "llvm/Support/Compiler.h"

#include <type_traits>
#include <utility>

#ifdef CPPINTEROP_MEASURED
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "CppInterOp/CppInterOp.h"

/// Each def of CppInterOp.td as a function of its own, by dispatch name:
/// Cpp::BenchDef::GetFunctionAddress_fn calls the def's overload of
/// Cpp::GetFunctionAddress, with the def's default arguments. A region
/// calls it, so that it measures the def's overload and no other.
namespace Cpp::BenchDef {
// Why: a deprecated def's overload is named here, as it is measured.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
// Types and CallArgs are parenthesized lists, Ret a type: parentheses
// around them would not compile.
// NOLINTBEGIN(bugprone-macro-parentheses)
#define CPPINTEROP_API_FUNC(Name, CppName, Ret, DeclArgs, CallArgs, Types)     \
  __attribute__((always_inline)) inline Ret Name DeclArgs {                    \
    return static_cast<Ret(*) Types>(&Cpp::CppName) CallArgs;                  \
  }
// NOLINTEND(bugprone-macro-parentheses)
#include "CppInterOp/CppInterOpAPI.inc"
#pragma GCC diagnostic pop
} // namespace Cpp::BenchDef
#endif

namespace bench {

#ifdef CPPINTEROP_MEASURED
/// The defs of CppInterOp.td, by dispatch name.
// NOLINTNEXTLINE(performance-enum-size): it grows with the API.
enum class BenchAPI {
#define CPPINTEROP_BENCH_API(Name, CppName, Class, Hot, ErrorCase,             \
                             NotBenchmarked)                                   \
  Name,
#include "CppInterOpBench.inc"
};

/// The classes of CppInterOpAPI.td.
enum class APIClass : std::uint8_t {
#define CPPINTEROP_BENCH_CLASS(Name, Shown) Name,
#include "CppInterOpBench.inc"
};

/// What the .td says of a def.
struct APIInfo {
  const char* Name;
  std::string_view CppName;
  APIClass Class;
  bool Hot;
  bool ErrorCase;
  const char* NotBenchmarked;
};
inline constexpr std::array APIs = {
#define CPPINTEROP_BENCH_API(Name, CppName, Class, Hot, ErrorCase,             \
                             NotBenchmarked)                                   \
  APIInfo{#Name, #CppName, APIClass::Class, Hot, ErrorCase, NotBenchmarked},
#include "CppInterOpBench.inc"
};
constexpr const APIInfo& info(BenchAPI API) {
  return APIs.at(static_cast<size_t>(API));
}
/// Whether \p Fn, as MEASURE_CALL spells it, is Cpp::<CppName> of \p API.
constexpr bool callsAPI(BenchAPI API, std::string_view Fn) {
  return Fn.substr(0, 5) == "Cpp::" && Fn.substr(5) == info(API).CppName;
}
#define CPPINTEROP_BENCH_CHECK_FN(API, Fn)                                     \
  static_assert(bench::callsAPI(bench::BenchAPI::API, #Fn),                    \
                #Fn " is not the function of " #API);
#define CPPINTEROP_BENCH_CALLEE(API, Fn) Cpp::BenchDef::API

/// What the region loop does: run the body (a test run, and every region
/// that --bench does not measure), measure it, or list it.
enum class Mode : std::uint8_t { Test, Measure, Hot, List };
extern Mode RunMode;
/// The iterations of every region (BENCH_OPS) or 0; with --hot=S, S.
extern long Ops, HotScale;

/// A measured region of the calls in its body; see the top. \p Name is
/// its row; \p API its function, or a scenario's class (\p Scenario).
class Region {
public:
  /// \p File and \p Line: where the region is, which tells a region that
  /// runs again (a loop, --gtest_repeat, the out-of-process run) from a
  /// second region of its row. Within a test, its runs have one outcome.
  Region(BenchAPI API, const char* Name, long N,
         const char* File = __builtin_FILE(), int Line = __builtin_LINE());
  Region(APIClass Class, const char* Name, long N,
         const char* File = __builtin_FILE(), int Line = __builtin_LINE());
  Region(const Region&) = delete;
  Region& operator=(const Region&) = delete;
  Region(Region&&) = delete;
  Region& operator=(Region&&) = delete;
  ~Region() = default;
  /// Whether the body runs once more. Inline: in a measured region, this
  /// is the loop's only cost besides the body's.
  bool next() {
    if (Left > 0) {
      --Left;
      return true;
    }
    return step();
  }
  /// Set-up or tear-down per call, outside the region.
  void pause() const;
  void resume() const;
  /// MEASURE's region: opens it; its N.
  long open();
  /// Closes it.
  void close() const;
  /// Whether the body runs between the region's begin and end.
  [[nodiscard]] bool measuring() const { return Measuring; }

private:
  void add(BenchAPI API, APIClass Class, bool Scenario, const char* File,
           int Line);
  /// The next phase: a test's runs, or a measured region's warm-up and
  /// calls; whether the body runs once more.
  bool step();
  enum class Phase : std::uint8_t { Start, Run, Again, Warm, In, Done };
  const char* Name;
  /// Its row's index in the rows.
  size_t RowIndex = 0;
  long Left = 0;
  long N = 0;
  Phase At = Phase::Start;
  bool Measuring = false;
  /// The first test run's outcome, for the second's to repeat.
  bool WasSet = false;
  long long WasValue = 0;
};

#define CPPINTEROP_BENCH_REGION(API, Name, N)                                  \
  bench::Region(bench::BenchAPI::API, Name, N)
#define CPPINTEROP_BENCH_SCENARIO(Class, Name, N)                              \
  bench::Region(bench::APIClass::Class, Name, N)

/// Registers the test Suite.Name (\p Test: TEST or TYPED_TEST) as one that
/// has regions, of a Hot function if \p Hot; 0.
int addTest(const char* Test, const char* Suite, const char* Name, bool Hot);

#define CPPINTEROP_BENCH_STR(X) CPPINTEROP_BENCH_STR_(X)
#define CPPINTEROP_BENCH_STR_(X) #X
#define CPPINTEROP_BENCH_TEST(Test, Suite, Name, Hot)                          \
  [[maybe_unused]] static const int Suite##_##Name##_Measured =                \
      bench::addTest(#Test, CPPINTEROP_BENCH_STR(Suite), #Name, Hot);          \
  Test(Suite, Name)

#else

/// Without the measured tests, a region runs its body once.
class Region {
public:
  bool next() { return !std::exchange(Ran, true); }
  void pause() const {}
  void resume() const {}
  [[nodiscard]] static bool measuring() { return false; }
  static long open() { return 0; }
  void close() const {}

private:
  bool Ran = false;
};

#define CPPINTEROP_BENCH_REGION(API, Name, N) bench::Region()
#define CPPINTEROP_BENCH_CHECK_FN(API, Fn)
#define CPPINTEROP_BENCH_CALLEE(API, Fn) Fn
#define CPPINTEROP_BENCH_SCENARIO(Class, Name, N) bench::Region()
#define CPPINTEROP_BENCH_TEST(Test, Suite, Name, Hot) Test(Suite, Name)

#endif // CPPINTEROP_MEASURED

#if defined(__GNUC__) || defined(__clang__)
/// Keeps \p V from being optimized away: Google Benchmark's DoNotOptimize.
template <class T> inline void doNotOptimize(T& V) {
  // Why the NOLINT: the branches' asm constraints differ.
  // NOLINTNEXTLINE(bugprone-branch-clone)
  if constexpr (std::is_trivially_copyable_v<T> && sizeof(T) <= sizeof(T*)) {
#ifdef __clang__
    asm volatile("" : "+r,m"(V) : : "memory");
#else
    asm volatile("" : "+m,r"(V) : : "memory");
#endif
  } else {
    asm volatile("" : "+m"(V) : : "memory");
  }
}
#else
/// MSVC has no GNU asm, and its builds measure nothing.
template <class T> inline void doNotOptimize(T& /*V*/) {}
#endif

template <class T, class = void> struct IsHandle : std::false_type {};
template <class T>
struct IsHandle<T, std::void_t<decltype(std::declval<T>().data)>>
    : std::true_type {};
template <class T, class = void> struct IsValue : std::false_type {};
template <class T>
struct IsValue<T, std::void_t<decltype(T::K_Unspecified),
                              decltype(std::declval<T>().getKind())>>
    : std::true_type {};
template <class T, class = void> struct IsSized : std::false_type {};
template <class T>
struct IsSized<T, std::void_t<decltype(std::declval<T>().size())>>
    : std::true_type {};

/// Keeps a call's result from being optimized away: a handle's pointer, a
/// value's (Cpp::Box) kind, a string's or a container's size, or the value
/// itself; a Cpp::Result has the overload below. A function that comes to
/// return another kind of value needs an overload here.
template <class T> void sink(const T& Got) {
  if constexpr (IsHandle<T>::value) {
    auto Data = Got.data;
    doNotOptimize(Data);
  } else if constexpr (IsValue<T>::value) {
    auto Kind = Got.getKind();
    doNotOptimize(Kind);
  } else if constexpr (IsSized<T>::value) {
    auto Size = Got.size();
    doNotOptimize(Size);
  } else {
    auto Value = Got;
    doNotOptimize(Value);
  }
}

/// A Cpp::Result: whether it holds a value, and the value; it is checked.
template <class T, class E> void sink(const Cpp::Result<T, E>& Got) {
  bool Ok = Got.ok();
  doNotOptimize(Ok);
  if constexpr (!std::is_void_v<T>)
    if (Ok)
      sink(*Got);
}

/// A result's outcome, as a test run compares it between two runs: whether
/// a handle or pointer is set, a value has one, a bool or number is nonzero,
/// a string or container non-empty; and which handle or pointer, a number's
/// value, a value's kind, or a string's or a container's size.
template <class T> bool isSet(const T& Got) {
  if constexpr (IsHandle<T>::value)
    return Got.data != nullptr;
  else if constexpr (IsValue<T>::value)
    return Got.getKind() != T::K_Unspecified;
  else if constexpr (IsSized<T>::value)
    return !Got.empty();
  else if constexpr (std::is_enum_v<T>)
    return static_cast<long long>(Got) != 0;
  else
    return static_cast<bool>(Got);
}

/// ... of a Cpp::Result: whether it holds a value (it is checked).
template <class T, class E> bool isSet(const Cpp::Result<T, E>& Got) {
  return Got.ok();
}
/// The outcome of the last call got() saw: a CPPINTEROP_MEASURE block's
/// measured call, for the assertion after it.
inline bool GotSet = false;
inline long long GotValue = 0;
inline bool gotSet() { return GotSet; }
template <class T> void keep(const T& Got) {
  GotSet = isSet(Got);
  if constexpr (std::is_arithmetic_v<T> || std::is_enum_v<T>)
    GotValue = static_cast<long long>(Got);
  else if constexpr (IsHandle<T>::value)
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    GotValue = reinterpret_cast<long long>(Got.data);
  else if constexpr (std::is_pointer_v<T>)
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    GotValue = reinterpret_cast<long long>(Got);
  else if constexpr (IsValue<T>::value)
    GotValue = Got.getKind();
  else if constexpr (IsSized<T>::value)
    GotValue = static_cast<long long>(Got.size());
}
/// ... of a Cpp::Result: whether it holds a value, and the value's.
template <class T, class E> void keep(const Cpp::Result<T, E>& Got) {
  if constexpr (!std::is_void_v<T>)
    if (Got.ok())
      keep(*Got);
  GotSet = Got.ok();
}
/// Sinks a block's measured result and keeps its outcome.
template <class T> void got(const T& Got) {
  sink(Got);
  keep(Got);
}

/// An output container of a measured call: emptied before each call, as
/// the call adds to it. MEASURE(...)(..., bench::out(V)).
// FIXME: Drop once the API functions return their lists by value
// (Cpp::SmallVec) instead of appending to an output parameter.
template <class T> struct Out {
  T* V;
};
template <class T> Out<T> out(T& V) { return {&V}; }
/// An input of a measured call, which the call cannot change: an output
/// that is not bench::out(V) does not compile, as its calls would add up.
/// MEASURE passes it lvalues only: a temporary's reference would dangle.
template <class T> const T& arg(const T& A LLVM_LIFETIME_BOUND) { return A; }
template <class T> void arg(const T&&) = delete;
template <class T> T& arg(Out<T>& O) {
  O.V->clear();
  return *O.V;
}

/// Calls \p F; sinks its result, if any.
template <class Fn> void callSunk(Fn& F) {
  if constexpr (std::is_void_v<decltype(F())>)
    F();
  else
    sink(F());
}

// GCC's -Wmaybe-uninitialized false-positives on the move assignment of a
// Result<Box, Error> (Evaluate's) below, in a build without the checks: it
// does not see that only the member of the union that is set is read.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
/// MEASURE's work: \p Fn's result, of its last call.
template <class Fn> auto measured(Region Rg, Fn F) {
  using T = decltype(F());
  if (Rg.measuring()) {
    // Why not Rg.next(): a counter of its own, as Google Benchmark's, so
    // that the loop costs the same in every region.
    for (int I = 0; I < 3; ++I)
      callSunk(F);
    for (long I = Rg.open(); I > 0; --I)
      callSunk(F);
    Rg.close();
    // For the test's assertions, after the region.
    return F();
  }
  if constexpr (std::is_void_v<T>) {
    while (Rg.next())
      F();
  } else {
    // Why not T Got{}: some results have no zero value (OperatorArity).
    // A region runs its body at least once.
    Rg.next();
    T Got = F();
    keep(Got);
    while (Rg.next()) {
      Got = F();
      keep(Got);
    }
    return Got;
  }
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

} // namespace bench

/// Why: a call that is not inlined adds its own call and return to each
/// iteration, about 4 instructions, which the rows of the predicates feel.
#if defined(__GNUC__) || defined(__clang__)
#define CPPINTEROP_BENCH_INLINE __attribute__((always_inline))
#else
#define CPPINTEROP_BENCH_INLINE
#endif
/// The call \p Fn(args...) of \p API, measured as row \p Name, N times;
/// its result. \p Fn is Cpp::<CppName> of \p API, and in a measured build
/// the call is the def's own overload (Cpp::BenchDef), so other arguments
/// do not compile.
#define MEASURE_CALL(API, Fn, Name, N)                                         \
  [](auto&&... Args) {                                                         \
    CPPINTEROP_BENCH_CHECK_FN(API, Fn)                                         \
    return bench::measured(                                                    \
        CPPINTEROP_BENCH_REGION(API, Name, N), [&]() CPPINTEROP_BENCH_INLINE { \
          return CPPINTEROP_BENCH_CALLEE(API, Fn)(bench::arg(Args)...);        \
        });                                                                    \
  }
#define MEASURE_N(API, Name, N) MEASURE_CALL(API, Cpp::API, Name, N)
/// MEASURE(API) is MEASURE(API, "API"); more arguments are an error that
/// names MEASURE_takes_1_or_2_arguments.
#define MEASURE(...)                                                           \
  CPPINTEROP_BENCH_PICK(__VA_ARGS__, MEASURE_takes_1_or_2_arguments,           \
                        CPPINTEROP_BENCH_MEASURE2,                             \
                        CPPINTEROP_BENCH_MEASURE1, )                           \
  (__VA_ARGS__)
#define CPPINTEROP_BENCH_MEASURE1(API) MEASURE_N(API, #API, 200)
#define CPPINTEROP_BENCH_MEASURE2(API, Name) MEASURE_N(API, Name, 200)
#define CPPINTEROP_BENCH_PICK(A1, A2, A3, M, ...) M
/// A region of a block of statements (set-up per call between
/// measured.pause() and measured.resume()); the body runs twice in a test.
#define CPPINTEROP_MEASURE(API, Name, N)                                       \
  for (auto&& measured = CPPINTEROP_BENCH_REGION(API, Name, N);                \
       measured.next();)
/// ... of more than one function, of class \p Class.
#define CPPINTEROP_MEASURE_SCENARIO(Class, Name, N)                            \
  for (auto&& measured = CPPINTEROP_BENCH_SCENARIO(Class, Name, N);            \
       measured.next();)

/// TEST and TYPED_TEST of a test that has regions, which --bench runs;
/// HOT_... if one is of a Hot function, which --bench --hot runs.
#define MEASURED_TEST(Suite, Name)                                             \
  CPPINTEROP_BENCH_TEST(TEST, Suite, Name, false)
#define MEASURED_TYPED_TEST(Suite, Name)                                       \
  CPPINTEROP_BENCH_TEST(TYPED_TEST, Suite, Name, false)
#define HOT_MEASURED_TYPED_TEST(Suite, Name)                                   \
  CPPINTEROP_BENCH_TEST(TYPED_TEST, Suite, Name, true)

#endif // CPPINTEROP_UNITTESTS_BENCHSUPPORT_H

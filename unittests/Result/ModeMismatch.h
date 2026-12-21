/* A configuration whose check mode the including file chooses, with
 * MISMATCH_CHECKS: ModeLib.cpp is built without the checks and defines
 * mismatch_abi_breaking_checks_off; a translation unit with the checks
 * references mismatch_abi_breaking_checks_on and does not link or load next to
 * it. */

/* NOLINTNEXTLINE(llvm-header-guard) */
#ifndef CPPINTEROP_UNITTESTS_RESULT_MODEMISMATCH_H
#define CPPINTEROP_UNITTESTS_RESULT_MODEMISMATCH_H

#ifdef MISMATCH_DEFINE_ABI_BREAKING_CHECKS
#define RESULT_H_DEFINE_CHECKS_SYMBOL
#endif
#define RESULT_H_ENABLE_CHECKS MISMATCH_CHECKS
#define RESULT_H_PREFIX mismatch
#define RESULT_H_NAMESPACE mismatch_result
#include "CppInterOp/Result.h"

#include <cstdint>
#include <string>

namespace mismatch {
enum class Failure : uint8_t { Bad = 1 };
inline std::string describe(Failure /*F*/) { return "bad"; }
struct Errors {
  using Kinds = mismatch_result::Kinds<Failure>;
};
using Error = mismatch_result::Error<Errors>;
// The owning Result, which has the check of the mode.
template <typename T> using Result = mismatch_result::Result<T, Error>;

/// In ModeLib.cpp: a Result made by the library, read by the program.
__attribute__((visibility("default"))) Result<int> half(int I);
} // namespace mismatch

#endif // CPPINTEROP_UNITTESTS_RESULT_MODEMISMATCH_H

/* Configures Result.h for the project of these tests, sample, as
 * Error.h does for CppInterOp: its C names start with sample_
 * (sample_error), and its C++ templates are in the namespace
 * sample_result. Also a small list of kinds.
 *
 * The tests of Result.h use this header rather than Error.h:
 * Result.h is C++14 and later, in an extern "C" block too, but the C++ part
 * of Error.h is CppInterOp's, which needs C++17.
 * unittests/CppInterOp/ErrorHeaderCheck.c compiles Error.h where CppInterOp
 * is valid.
 */

/* NOLINTNEXTLINE(llvm-header-guard) */
#ifndef CPPINTEROP_UNITTESTS_RESULT_SAMPLEERRORS_H
#define CPPINTEROP_UNITTESTS_RESULT_SAMPLEERRORS_H

/* The check mode of sample, as a project's build would set it; the tests run
 * with the checks whatever NDEBUG. ResultHeaderMaker defines
 * SAMPLE_DEFINE_ABI_BREAKING_CHECKS, and so sample_abi_breaking_checks_on. */
#ifndef SAMPLE_ENABLE_ABI_BREAKING_CHECKS
#define SAMPLE_ENABLE_ABI_BREAKING_CHECKS 1
#endif
/* [configure] */
#ifdef RESULT_H_DEFINE_CHECKS_SYMBOL
#error "define SAMPLE_DEFINE_ABI_BREAKING_CHECKS instead"
#endif
#ifdef SAMPLE_DEFINE_ABI_BREAKING_CHECKS
#define RESULT_H_DEFINE_CHECKS_SYMBOL
#endif
#define RESULT_H_ENABLE_CHECKS SAMPLE_ENABLE_ABI_BREAKING_CHECKS
#define RESULT_H_PREFIX sample
#define RESULT_H_NAMESPACE sample_result
#include "CppInterOp/Result.h" // IWYU pragma: export

#ifdef __cplusplus
/* Also where this file is included in an extern "C" block, as Result.h is. */
extern "C++" {
#include <cstdint>
#include <string>

namespace sample {
/* A kind that is only a reason. */
enum class LookupError : uint8_t { NotFound = 1, Ambiguous };
inline std::string describe(LookupError E) {
  return E == LookupError::Ambiguous ? "ambiguous" : "not found";
}

/* A kind with a payload, which has a list of structs and one of ints. */
struct Item {
  int Rank;
};
struct ParseError {
  enum Reason : uint8_t { Eof = 1 } Why;
  int Line;
  sample_result::ListView<Item> Items;
  sample_result::ListView<int> Ids;
};
inline std::string describe(const ParseError& /*E*/) { return "parse"; }

struct Errors {
  using Kinds = sample_result::Kinds<LookupError, ParseError>;
};
using Error = sample_result::Error<Errors>;
using Reason = sample_result::Reason<Errors>;
template <typename T, typename E = Reason>
using Result = sample_result::Result<T, E>;
} // namespace sample
/* [configure] */
} // extern "C++"
#endif /* __cplusplus */

#endif /* CPPINTEROP_UNITTESTS_RESULT_SAMPLEERRORS_H */

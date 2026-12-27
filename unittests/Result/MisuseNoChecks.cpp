// Without the checks, a Result<T, Error> made from Error::success(), a
// misuse, holds the misuse reason of the configuration, for any T: never a
// T, and whether or not T can be made at all.

#define RESULT_H_ENABLE_CHECKS 0
#define RESULT_H_DEFINE_CHECKS_SYMBOL
#define RESULT_H_PREFIX misuse
#define RESULT_H_NAMESPACE misuse_result
#include "CppInterOp/Result.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace misuse {
enum class Usage : uint8_t { Invalid = 1 };
inline std::string describe(Usage /*U*/) { return "invalid"; }
struct Errors {
  using Kinds = misuse_result::Kinds<Usage>;
  static constexpr Usage Misuse = Usage::Invalid;
};
using Error = misuse_result::Error<Errors>;
template <typename T> using Result = misuse_result::Result<T, Error>;

// A configuration that names no misuse reason.
struct BareErrors {
  using Kinds = misuse_result::Kinds<Usage>;
};
using BareError = misuse_result::Error<BareErrors>;

// No default constructor, and one that must never run.
struct NoDefault {
  explicit NoDefault(int /*I*/) { std::abort(); }
};
} // namespace misuse

template <typename T> static bool holdsMisuse(const char* Name) {
  const misuse::Result<T> R(misuse::Error::success());
  if (!R.ok() && R.reason() == misuse::Usage::Invalid)
    return true;
  std::fprintf(stderr, "Result<%s> from Error::success(): no misuse\n", Name);
  return false;
}

// Without a misuse reason, a failure that is no reason: an unknown error.
static bool holdsUnknown() {
  const misuse_result::Result<int, misuse::BareError> R(
      misuse::BareError::success());
  if (!R.ok() && !(R.reason() == misuse::Usage::Invalid) &&
      R.message() == "unknown error")
    return true;
  std::fprintf(stderr, "Result<int> without Misuse: %s\n",
               R.ok() ? "ok" : R.message().c_str());
  return false;
}

int main() {
  int Failed = 0;
  Failed += !holdsUnknown();
  Failed += !holdsMisuse<int>("int");
  Failed += !holdsMisuse<std::string>("std::string");
  Failed += !holdsMisuse<misuse::NoDefault>("NoDefault");
  return Failed;
}

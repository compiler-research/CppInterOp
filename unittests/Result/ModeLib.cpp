// The library of the configuration mismatch, built without the checks: it
// defines mismatch_abi_breaking_checks_off.

// NOLINTNEXTLINE(*-macro-to-enum): Result.h tests it in #if.
#define MISMATCH_CHECKS 0
#define MISMATCH_DEFINE_ABI_BREAKING_CHECKS
#include "ModeMismatch.h"

// Without the checks, a Result<void> is its Error.
static_assert(sizeof(mismatch::Result<void>) == sizeof(mismatch::Error),
              "a Result without checks has no flag");

mismatch::Result<int> mismatch::half(int I) {
  if (I % 2 != 0)
    return Failure::Bad;
  return I / 2;
}

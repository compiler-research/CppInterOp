// What a Result<T> and a Reason must not compile. Built with CASE=0 (what
// compiles, without the checks: CHECKS=0) and, with the checks, 1 (an Error
// made with a payload into a Result<T>), 2 (a payload into a Result<T>), 3 (a
// Result<T, Error> into a Result<T>), 4 (the reason() of a Result<T, Error>
// into a Result<T>), 5 (getAs() of a Reason), 6 (an error type that is
// neither), 7 (an Error assigned to a Result<T>), 8 (the reason() of a
// Result<T, Error> into an Error), 9 (the comparison of a reason with a
// number), 10 (reasonAs() of a payload kind, not of its Why), 11 and 12 (an
// Error and a Reason made directly from the reason() of a Result<T, Error>),
// 13 (that reason() into a Result<T, Error>) and 14 (that reason() assigned
// through a reference to the base of a Reason). 1-4, 7, 11 and 12 say that an
// Error is not a Reason.

#define SAMPLE_ENABLE_ABI_BREAKING_CHECKS CHECKS
#include "SampleErrors.h"

#include "Kinds.h"

#include <type_traits>

namespace check {
using project::Error;
using project::LookupError;
// NOLINTNEXTLINE(misc-unused-using-decls): in the cases that do not compile.
using project::ParseError;
using project::Reason;
using project::Result;

#if CASE == 0
// Plain data in either mode.
static_assert(std::is_trivially_copyable<Result<int*>>::value &&
                  std::is_trivially_destructible<Result<int*>>::value &&
                  sizeof(Result<int*>) == 2 * sizeof(void*),
              "");
static_assert(std::is_trivially_copyable<Result<void>>::value &&
                  sizeof(Result<void>) == sizeof(void*),
              "");
static_assert(std::is_trivially_copyable<Reason>::value &&
                  sizeof(Reason) == sizeof(void*),
              "");
Result<int> f() { return LookupError::NotFound; }
Result<int, Error> g() { return f(); }
Error h() { return f().error(); }
// The reason() of a Result<T, Error> is kept by copy, and compares; a Reason
// assigns.
bool k(const Result<int, Error>& R) {
  const auto Copy = R.reason();
  Reason S = LookupError::NotFound;
  S = Reason(LookupError::Ambiguous);
  return Copy == LookupError::NotFound && S == LookupError::Ambiguous;
}
#elif CASE == 1
Result<int> f() { return Error::make(ParseError{ParseError::Eof, "eof"}); }
#elif CASE == 2
Result<int> f() { return ParseError{ParseError::Eof, "eof"}; }
#elif CASE == 3
Result<int> f(const Result<int, Error>& R) { return R; }
#elif CASE == 4
Result<int> f(const Result<int, Error>& R) { return R.reason(); }
#elif CASE == 5
const ParseError* f(const Reason& R) { return R.getAs<ParseError>(); }
#elif CASE == 6
Result<int, int> f() { return 1; }
#elif CASE == 7
void f(const Error& E) { const Reason R = E; }
#elif CASE == 8
void f(const Result<int, Error>& R) { const Error E = R.reason(); }
#elif CASE == 9
bool f(const Result<int>& R) { return R.reason() == 1; }
#elif CASE == 10
bool f(const Result<int, Error>& R) {
  return static_cast<bool>(R.reasonAs<ParseError>());
}
#elif CASE == 11
void f(const Result<int, Error>& R) { const Error E(R.reason()); }
#elif CASE == 12
void f(const Result<int, Error>& R) { const Reason X(R.reason()); }
#elif CASE == 13
void f(const Result<int, Error>& R) { const Result<int, Error> X = R.reason(); }
#elif CASE == 14
void f(Reason& S, const Result<int, Error>& R) {
  using View = decltype(R.reason());
  View& B = S;
  B = R.reason();
}
#endif
} // namespace check

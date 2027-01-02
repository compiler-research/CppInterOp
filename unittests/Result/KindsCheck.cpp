// A list of kinds that breaks a rule of Result.h must not compile. Built with
// CASE=0 (a good list, must compile), 1 (a Why that is not an enum), 2 (a Why
// wider than one byte), 3 (a reason of two payloads), 4 (an enum kind that
// is also the reason of a payload), 5 (a Result of a reference), 6 (an
// enum kind wider than one byte), 7 (an Error that is the reason of a
// payload, without the payload), and 8-14 (no error or reason that is not
// spelled success(): `return {};` or E() of an Error, a Result<void, E>, a
// Result<int, E>, a Result<int>, a Result<void> and R() of a Reason), 15 (a
// kind listed twice), 16 (getAs() of an enum) and 17 (make() of an enum).

#include "SampleErrors.h"

#include <cstdint>
#include <string>

namespace check {
enum class Lookup : uint8_t { NotFound = 1 };
std::string describe(Lookup /*L*/) { return "lookup"; }
enum Reason : uint8_t { Eof = 1 };
enum Wide : uint16_t { WideEof = 1 }; // NOLINT(performance-enum-size): wide.
enum class WideLookup : uint16_t { NotFound = 1, Far = 256 };
std::string describe(WideLookup /*L*/) { return "wide"; }

struct Good {
  Reason Why;
};
struct NotEnum {
  uint8_t Why;
};
struct WideWhy {
  Wide Why;
};
struct SameReason {
  Reason Why;
};
struct LookupWhy {
  Lookup Why;
};
struct NoReason {};
struct NoReasonEither {};

#if CASE == 0
// Kinds without reasons may repeat the absence of one.
using List = sample_result::Kinds<Lookup, Good, NoReason, NoReasonEither>;
#elif CASE == 1
using List = sample_result::Kinds<Lookup, NotEnum>;
#elif CASE == 2
using List = sample_result::Kinds<Lookup, WideWhy>;
#elif CASE == 3
using List = sample_result::Kinds<Good, Lookup, SameReason>;
#elif CASE == 4
using List = sample_result::Kinds<Lookup, LookupWhy>;
#elif CASE == 5
using List = sample_result::Kinds<Lookup>;
#elif CASE == 6
using List = sample_result::Kinds<Lookup, WideLookup>;
#elif CASE == 15
using List = sample_result::Kinds<Lookup, NoReason, NoReason>;
#elif CASE >= 7
using List = sample_result::Kinds<Lookup, Good>;
#endif

struct Errors {
  using Kinds = List;
};
// The first use of the list checks it.
static_assert(sizeof(sample_result::Error<Errors>) == sizeof(void*), "");
#if CASE == 5
static_assert(
    sizeof(sample_result::Result<int&, sample_result::Reason<Errors>>) != 0,
    "");
#endif
#if CASE == 0 || CASE == 7
// The reason of a payload compares, but is not an error on its own.
inline bool isEof(const sample_result::Error<Errors>& E) {
  return E.reason() == Eof;
}
#endif
#if CASE == 7
inline sample_result::Error<Errors> eof() { return Eof; }
#endif
// No error is spelled success(); `return {};` and Error() do not compile.
using E = sample_result::Error<Errors>;
using R = sample_result::Reason<Errors>;
#if CASE == 0
inline E none() { return E::success(); }
inline sample_result::Result<void, E> done() { return E::success(); }
inline sample_result::Result<void, R> checked() { return R::success(); }
#elif CASE == 8
inline E none() { return {}; }
#elif CASE == 9
inline E none() { return E(); }
#elif CASE == 10
inline sample_result::Result<void, E> done() { return {}; }
#elif CASE == 11
inline sample_result::Result<int, E> value() { return {}; }
#elif CASE == 12
inline sample_result::Result<int, R> value() { return {}; }
#elif CASE == 13
inline sample_result::Result<void, R> checked() { return {}; }
#elif CASE == 14
inline R reason() { return R(); }
#elif CASE == 16
// The reason of a payload is no payload.
inline const Reason* why(const E& Err) { return Err.getAs<Reason>(); }
#elif CASE == 17
// Nor is an enum kind: it is made by Error(Lookup).
inline E boxed() { return E::make(Lookup::NotFound); }
#endif
} // namespace check

/* Compiled by the result-Header ctests in C++14 and C++17, in C for a
 * 32-bit target, and in Objective-C and Objective-C++. Uses each part of the
 * header once, configured for two prefixes side by side, sample
 * (SampleErrors.h) and otherlib. With CHECK_EXTERN_C, in C++, the headers are
 * included in an extern "C" block. CppInterOp's Error.h is checked by
 * unittests/CppInterOp/ErrorHeaderCheck.c, in the modes that CppInterOp
 * supports.
 */

#if defined(__cplusplus) && defined(CHECK_EXTERN_C)
extern "C" {
#endif
#include "OtherLib.h"
#include "SampleErrors.h"
#if defined(__cplusplus) && defined(CHECK_EXTERN_C)
}
#endif

#ifndef __cplusplus
/* What crosses libraries is plain C, for the C API that follows: compiled as
   C for another target, for the frozen layout of the header with its
   pointers. */
int check_c(const sample_error_header* h, otherlib_error o);
int check_c(const sample_error_header* h, otherlib_error o) {
  return h->kind + (int)o.bits;
}
#else
// C++ sees the C part in the namespace of the configuration, not at global
// scope: this would conflict with it.
struct sample_error {
  char unrelated;
};

// The kinds of SampleErrors.h, whose C++ part is in every mode too.
namespace check {
using sample::Error;
using sample::Result;
using Lookup = sample::LookupError;
using Parse = sample::ParseError;
// The C form of an Error.
using Access = sample_result::detail::Access;

Result<int, Error> f(int I) {
  if (I == 0)
    return Lookup::NotFound;
  if (I == 1)
    return Error::make(Parse{Parse::Eof, 3, {}, {}});
  return I;
}

int use(int I) {
  const Result<int, Error> R = f(I);
  if (R)
    return *R;
  if (R.reason() == Lookup::NotFound)
    return -1;
  if (const auto* P = R.getAs<Parse>())
    return P->Line +
           (P->Items.size() && P->Items.at(0) ? P->Items.at(0)->Rank : 0) +
           (P->Ids.empty() ? 0 : *P->Ids.at(0));
  const Error E = Access::adopt<Error>(Access::release(f(I).error()));
  if (sample_result::detail::sample_error_kind(Access::get(E)) == 0)
    return -2;
  return static_cast<int>(R.message().size());
}
} // namespace check
#endif

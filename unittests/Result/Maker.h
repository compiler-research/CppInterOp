/* What the library of the Result.h tests exports: errors made in this
 * library, as the word that crosses libraries, which the tests in another
 * binary adopt.
 */

/* NOLINTNEXTLINE(llvm-header-guard) */
#ifndef CPPINTEROP_UNITTESTS_RESULT_MAKER_H
#define CPPINTEROP_UNITTESTS_RESULT_MAKER_H

#include "SampleErrors.h"

#ifdef _WIN32
#ifdef RESULT_TEST_BUILDING_MAKER
#define RESULT_TEST_MAKER_API __declspec(dllexport)
#else
#define RESULT_TEST_MAKER_API __declspec(dllimport)
#endif
#else
#define RESULT_TEST_MAKER_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
/* The C form, which C++ sees in the namespace of the configuration. */
using sample_result::detail::sample_error;
extern "C" {
#endif

/* The numbers of the kinds, their place in the lists of Kinds.h. C gives an
 * enum no smaller type. */
/* NOLINTNEXTLINE(performance-enum-size) */
enum {
  TEST_KIND_LOOKUP = 1,
  TEST_KIND_PARSE = 2,
  TEST_KIND_OTHER = 3,
  TEST_KIND_OVERLOAD = 4,
  TEST_KIND_ADDED_REASON = 5, /* only in the newer list */
  TEST_KIND_ADDED = 6         /* only in the newer list */
};
/* Reasons; C gives an enum no smaller type. */
/* NOLINTNEXTLINE(performance-enum-size) */
enum { TEST_LOOKUP_AMBIGUOUS = 2, TEST_LOOKUP_HIDDEN = 3 };
/* Reasons; C gives an enum no smaller type. */
/* NOLINTNEXTLINE(performance-enum-size) */
enum { TEST_PARSE_EOF = 1, TEST_PARSE_TOKEN = 2 };

/* A parse error, which owns a copy of text. */
RESULT_TEST_MAKER_API sample_error test_make_parse(unsigned reason,
                                                   const char* text);
/* A parse error whose payload grew a line. */
RESULT_TEST_MAKER_API sample_error test_make_parse_v2(unsigned reason,
                                                      const char* text,
                                                      unsigned line);
/* A reason that only the newer list has: TEST_LOOKUP_HIDDEN. */
RESULT_TEST_MAKER_API sample_error test_make_new_reason(void);
/* An overload error with two candidates of ranks 1 and 2, or if newer of a
   grown candidate that also has extra 10 and 20. */
RESULT_TEST_MAKER_API sample_error test_make_overload(int newer);
/* Of a kind that only the newer list has, which is only a reason. */
RESULT_TEST_MAKER_API sample_error test_make_added_reason(void);

/* How many boxed errors that this library made are alive. */
RESULT_TEST_MAKER_API int test_live_errors(void);

/* Does nothing, in another library, so the compiler keeps every store to *p
   made before the call, also one in a destructor, which would otherwise be
   dead. */
RESULT_TEST_MAKER_API void test_keep(const void* p);

#ifdef __cplusplus
}
#endif

#endif /* CPPINTEROP_UNITTESTS_RESULT_MAKER_H */

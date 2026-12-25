/* Configures Result.h for another project, otherlib, next to sample
 * (SampleErrors.h) in the same translation unit.
 */

/* NOLINTNEXTLINE(llvm-header-guard) */
#ifndef CPPINTEROP_UNITTESTS_RESULT_OTHERLIB_H
#define CPPINTEROP_UNITTESTS_RESULT_OTHERLIB_H

#ifdef OTHERLIB_DEFINE_ABI_BREAKING_CHECKS
#define RESULT_H_DEFINE_CHECKS_SYMBOL
#endif
#define RESULT_H_PREFIX otherlib
#define RESULT_H_NAMESPACE otherlib_result
#include "CppInterOp/Result.h"

#endif /* CPPINTEROP_UNITTESTS_RESULT_OTHERLIB_H */

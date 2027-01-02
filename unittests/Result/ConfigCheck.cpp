// How Result.h is configured. Built with CASE=1 (one prefix configured twice),
// 2 (Result.h without a configuration), 3 (after another version of Result.h),
// 4 (without the standard headers: -nostdinc++), 5 (the guard symbol
// requested for the wrong configuration) and 6 (a check mode that is neither
// 0 nor 1); none compiles, 4 with one error. Two prefixes in one translation
// unit: HeaderCheck.c.

#if CASE == 1
#define RESULT_H_PREFIX sample
#define RESULT_H_NAMESPACE sample_result
#include "CppInterOp/Result.h"
#define RESULT_H_PREFIX sample
#define RESULT_H_NAMESPACE sample_result
#include "CppInterOp/Result.h"
#elif CASE == 2
#include "CppInterOp/Result.h"
#elif CASE == 3
// What another version of Result.h, included first, leaves defined.
#define RESULT_H_LAYOUT_VERSION 99u
#include "SampleErrors.h"
#elif CASE == 4
#define RESULT_H_PREFIX sample
#define RESULT_H_NAMESPACE sample_result
#include "CppInterOp/Result.h"
#elif CASE == 5
// Meant for another configuration, it would define sample's symbol here.
#define RESULT_H_DEFINE_CHECKS_SYMBOL
#include "SampleErrors.h"
#elif CASE == 6
#define RESULT_H_PREFIX sample
#define RESULT_H_NAMESPACE sample_result
#define RESULT_H_ENABLE_CHECKS 2
#include "CppInterOp/Result.h"
#endif

int config_check();
int config_check() { return 0; }

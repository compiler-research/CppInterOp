//===- CXCppInterOp.h - C API for the CppInterOp library --------*- C -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Public C API for CppInterOp. Wraps the tablegen-generated declarations
// in CXCppInterOpDecl.inc and adds the hand-written extras that cannot
// be emitted by the generator (NoCWrapper return types, mixed return +
// out-param shapes).
//
//===----------------------------------------------------------------------===//

#ifndef CPPINTEROP_CXCPPINTEROP_H
#define CPPINTEROP_CXCPPINTEROP_H

#include "CppInterOp/CppInterOpTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

#include "CppInterOp/CXCppInterOpDecl.inc"

// --- Hand-written wrappers (see lib/CppInterOp/CXCppInterOp.cpp) ---

/// C-ABI overload of Cpp::Evaluate. Returns the execution result as
/// a raw \c intptr_t bit pattern; on parse error or no-value-after-
/// success writes \c true to \c *HadError (if non-null) and returns
/// \c -1 (all bits set). The Box-returning C++ overload is marked NoCWrapper.
CPPINTEROP_API intptr_t cppinterop_Evaluate(const char* code, bool* HadError);

/// Returns the templated method scopes inside \c parent matching
/// \c name. The bool-return-with-vector-outparam shape is not
/// expressible by the tablegen wrapper emitter; callers check
/// \c arr.size > 0 to detect "no matches".
CPPINTEROP_API CppInterOpArray
cppinterop_GetClassTemplatedMethods(const char* name, CppConstDeclRef parent);

/// C-ABI bridge for \c Cpp::LoadLibrary: \returns true on success and prints
/// the error otherwise (with cling, cling prints why a library does not load,
/// and this function prints the other errors); written by hand, as no wrapper
/// is generated for a \c Result<void, Error>.
CPPINTEROP_API bool cppinterop_LoadLibrary(const char* lib_stem, bool lookup);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // CPPINTEROP_CXCPPINTEROP_H

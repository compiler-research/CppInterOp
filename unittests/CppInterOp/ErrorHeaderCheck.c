/* Compiled, not run, by the cppinterop-ErrorHeader-* ctests in the modes that
 * CppInterOp supports: C and C++17, and with Clang each also as
 * Objective-C(++). The payloads of Error.h are valid C, for the C API that
 * follows, and both parts include CppInterOpTypes.h; the C++ part needs C++17.
 * With CHECK_EXTERN_C, in C++, it is included in an extern "C" block.
 */

#if defined(__cplusplus) && defined(CHECK_EXTERN_C)
extern "C" {
#endif
#include "CppInterOp/Error.h"
#if defined(__cplusplus) && defined(CHECK_EXTERN_C)
}
#endif

#ifndef __cplusplus
/* NOLINTBEGIN(misc-include-cleaner): Error.h alone is what this checks. */
/* The payloads have one definition for C and C++: each with its C name and a
   field of each kind of C type. */
int check_payloads(const CppInterOpDiagnostic* D,
                   const CppInterOpCompileError* C,
                   const CppInterOpSystemError* S,
                   const CppInterOpDeductionError* De,
                   const CppInterOpOverloadErrorCandidate* Oc,
                   const CppInterOpOverloadError* O,
                   const CppInterOpInstantiationError* I,
                   const CppInterOpLinkError* L);
int check_payloads(const CppInterOpDiagnostic* D,
                   const CppInterOpCompileError* C,
                   const CppInterOpSystemError* S,
                   const CppInterOpDeductionError* De,
                   const CppInterOpOverloadErrorCandidate* Oc,
                   const CppInterOpOverloadError* O,
                   const CppInterOpInstantiationError* I,
                   const CppInterOpLinkError* L) {
  const uint8_t why =
      (uint8_t)(D->Severity + De->Why + Oc->Why + O->Why + L->Why);
  const cppinterop_error_list lists[] = {C->Diagnostics, De->Deduced,
                                         Oc->Deduced,    O->Candidates,
                                         I->Diagnostics, L->Symbols};
  const CppDeclRef decls[] = {De->Template, I->Specialization};
  const CppFuncRef func = Oc->Func;
  const CppTypeRef type = Oc->From;
  const TemplateArgInfo arg = De->First;
  return why + (int)lists[0].size + (decls[0].data != NULL) +
         (func.data != NULL) + (type.data != NULL) + (arg.m_Type != NULL) +
         (S->Message != NULL);
}
/* NOLINTEND(misc-include-cleaner) */
#else
#include <type_traits>

// C++ sees the C part of Error.h in cppinterop_result, not at global scope:
// this would conflict with it.
struct cppinterop_error {
  char unrelated;
};

// Error.h makes this Cpp::Result<int>.
using CppResult =
    cppinterop_result::Result<int, cppinterop_result::Reason<Cpp::Errors>>;
static_assert(std::is_same<CppResult, Cpp::Result<int>>::value,
              "Error.h makes this Cpp::Result<int>");

CppResult cppinterop_lookup(int I);
CppResult cppinterop_lookup(int I) {
  if (I == 0)
    return Cpp::LookupError::NotFound;
  return I;
}

int use_cppinterop(int I);
int use_cppinterop(int I) {
  const CppResult R = cppinterop_lookup(I);
  if (R)
    return *R;
  return R.reason() == Cpp::LookupError::NotFound ? -1 : -2;
}
#endif

/* Pure C test of the cppinterop_* C API.
 * This file verifies that CXCppInterOp.h, with CppInterOpTypes.h, ALL
 * generated function declarations in CXCppInterOpDecl.inc and the
 * hand-written ones, is valid C. If any signature uses a C++-only type,
 * this file will fail to compile. capi_c_set_up runs as a C client;
 * capi_c_scope_queries also calls wrappers from C at run time.
 */

/* Pull in ALL C declarations. Every function signature is compiled as C
 * here — this is the primary check.
 */
#include "CppInterOp/CXCppInterOp.h"
#include "CppInterOp/CppInterOpTypes.h"

#include <stddef.h>

/* Verify the C-compatible structs work without the 'struct' keyword
 * (thanks to the typedef).
 */
static void test_types(void) {
  CppInterOpArray arr;
  arr.data = (void**)0;
  arr.size = 0;
  (void)arr;

  CppInterOpStringArray sarr;
  sarr.data = (char**)0;
  sarr.size = 0;
  (void)sarr;

  TemplateArgInfo tai;
  tai.m_Type = (void*)0;
  tai.m_IntegralValue = (const char*)0;
  (void)tai;
}

/* Take the address of representative C API functions to verify they
 * are valid C symbols. The full set is already compiled above; these
 * confirm linkability at the object level.
 */
int capi_c_test_main(void) {
  test_types();
  (void)&cppinterop_IsClass;
  (void)&cppinterop_GetName;
  (void)&cppinterop_GetEnumConstants;
  (void)&cppinterop_DisposeArray;
  (void)&cppinterop_GetEnums;
  (void)&cppinterop_DisposeStringArray;
  (void)&cppinterop_HasAttribute;
  (void)&cppinterop_HasTypeQualifier;
  (void)&cppinterop_GetLanguage;
  return 0;
}

/* A client in pure C sets up: makes an interpreter from Args, declares code
 * and looks names up, through the C wrappers of CreateInterpreter, Declare
 * and GetNamed. Returns 0, or the number of the first check that fails;
 * *Interp is the interpreter made, which the caller deletes. Prints only
 * what cppinterop_Declare prints of code (null here) that it refuses.
 */
int capi_c_set_up(const char** Args, size_t NumArgs, CppInterpRef* Interp) {
  /* GpuArgs must start with --cuda: no interpreter. */
  const char* NotCuda[] = {"-std=c++17"};
  CppConstDeclRef Global = {0};
  CppConstDeclRef Parent;
  CppConstDeclRef Found;
  CppDeclRef NS;
  CppDeclRef S;

  Interp->data = 0;
  if (cppinterop_CreateInterpreter(Args, NumArgs, NotCuda, 1).data)
    return 1;
  *Interp = cppinterop_CreateInterpreter(Args, NumArgs, 0, 0);
  if (!Interp->data)
    return 2;

  if (cppinterop_Declare("namespace capi_c { struct S {}; }", false) != 0)
    return 3;
  /* Code that does not compile, silently; a null code, which is printed. */
  if (cppinterop_Declare("capi_c_undeclared x;", true) == 0)
    return 4;
  if (cppinterop_Declare(0, false) == 0)
    return 5;

  NS = cppinterop_GetNamed("capi_c", Global);
  Parent.data = NS.data;
  if (!NS.data || !cppinterop_IsNamespace(Parent))
    return 6;
  S = cppinterop_GetNamed("S", Parent);
  Found.data = S.data;
  if (!S.data || !cppinterop_IsClass(Found))
    return 7;
  /* Not found; a null name. */
  if (cppinterop_GetNamed("capi_c_missing", Parent).data)
    return 8;
  if (cppinterop_GetNamed(0, Global).data)
    return 9;
  return 0;
}

/* Called by CAPI_ScopeQueriesFromC after it declares
 * `namespace CAPICNs { class Foo {}; }`. Handles cross the boundary as
 * arguments and as return values, compiled as C: a wrapper whose C++
 * definition returns its handle differently from what a C caller
 * expects (on MSVC x64, a return type with a constructor comes back
 * through a hidden pointer, not RAX) crashes or fails here. Returns 1
 * if every answer is right.
 */
int capi_c_scope_queries(void) {
  CppDeclRef global = cppinterop_GetGlobalScope();
  CppConstDeclRef parent;
  CppDeclRef ns;
  CppDeclRef foo;
  CppDeclRef back;

  parent.data = global.data;
  ns = cppinterop_GetNamed("CAPICNs", parent);
  if (!global.data || !ns.data)
    return 0;
  parent.data = ns.data;
  if (!cppinterop_IsNamespace(parent))
    return 0;
  foo = cppinterop_GetNamed("Foo", parent);
  parent.data = foo.data;
  if (!foo.data || !cppinterop_IsClass(parent))
    return 0;
  back = cppinterop_GetParentScope(parent);
  return back.data == ns.data;
}

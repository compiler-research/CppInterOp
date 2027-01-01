/* Pure C compilation test for the generated cppinterop_* C API.
 * This file verifies that CppInterOpTypes.h and ALL generated function
 * declarations in CXCppInterOp.inc are valid C. If any generated
 * signature uses a C++-only type, this file will fail to compile.
 * capi_c_scope_queries also calls wrappers from C at run time.
 */

#include "CppInterOp/CppInterOpTypes.h"

/* Pull in ALL generated C declarations. Every generated function
 * signature is compiled as C here — this is the primary check.
 */
#include "CppInterOp/CXCppInterOpDecl.inc"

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
  (void)&cppinterop_CreateInterpreter;
  (void)&cppinterop_Declare;
  (void)&cppinterop_Process;
  (void)&cppinterop_IsClass;
  (void)&cppinterop_GetName;
  (void)&cppinterop_GetEnumConstants;
  (void)&cppinterop_DisposeArray;
  (void)&cppinterop_GetEnums;
  (void)&cppinterop_DisposeStringArray;
  (void)&cppinterop_InstantiateTemplate;
  (void)&cppinterop_HasAttribute;
  (void)&cppinterop_HasTypeQualifier;
  (void)&cppinterop_GetLanguage;
  (void)&cppinterop_GetBaseClassOffset;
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
  ns = cppinterop_GetScope("CAPICNs", parent);
  if (!global.data || !ns.data)
    return 0;
  parent.data = ns.data;
  if (!cppinterop_IsNamespace(parent))
    return 0;
  foo = cppinterop_GetScope("Foo", parent);
  parent.data = foo.data;
  if (!foo.data || !cppinterop_IsClass(parent))
    return 0;
  back = cppinterop_GetParentScope(parent);
  return back.data == ns.data;
}

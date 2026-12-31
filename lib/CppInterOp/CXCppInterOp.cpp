// Hand-written C API wrappers for functions the TableGen emitter
// cannot generate mechanically, plus C-ABI-shaped overloads of Cpp::
// APIs whose primary form (in CppInterOp.cpp) cannot cross the C
// boundary. Public declarations of these symbols live in
// include/CppInterOp/CXCppInterOp.h; generated wrappers live in
// CXCppInterOpGenerated.cpp.

#include "CppInterOp/CXCppInterOp.h"
#include "Unwrap.h"
#include "CppInterOp/CppInterOp.h"

#include "Compatibility.h"
#ifndef CPPINTEROP_USE_CLING
#include "CppInterOpInterpreter.h"
#endif

#include "llvm/ADT/StringRef.h"
#include "llvm/Support/raw_ostream.h"

#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(__has_feature)
#if __has_feature(memory_sanitizer)
#include <sanitizer/msan_interface.h>
#define CPPINTEROP_MSAN_UNPOISON_VALUE(v) __msan_unpoison(&(v), sizeof(v))
#else
#define CPPINTEROP_MSAN_UNPOISON_VALUE(v) ((void)0)
#endif
#else
#define CPPINTEROP_MSAN_UNPOISON_VALUE(v) ((void)0)
#endif

namespace Cpp {

// Legacy C-ABI overload of Cpp::Evaluate. The Box-returning overload in
// CppInterOp.cpp cannot cross the C boundary; bindings that go through
// the generated cppinterop_Evaluate_intptr wrapper (e.g. cppyy) land
// here instead.
intptr_t Evaluate(const char* code, bool* HadError) {
  auto* I = unwrap<compat::Interpreter>(GetInterpreter());
  compat::Value V;

  if (HadError)
    *HadError = false;

  auto res = I->evaluate(code, V);
  CPPINTEROP_MSAN_UNPOISON_VALUE(V);
  if (res != 0 || !V.hasValue()) {
    if (HadError)
      *HadError = true;
    // FIXME: Make this return llvm::Expected.
    // All bits set: ~0UL has only 32 of them on LLP64 (Win64).
    return ~intptr_t{0};
  }

  return compat::convertTo<intptr_t>(V);
}

} // namespace Cpp

extern "C" {

// C-ABI bridge for the intptr_t Cpp::Evaluate overload above. The Box-
// returning overload generated from CppInterOp.td is C++-only.
CPPINTEROP_API intptr_t cppinterop_Evaluate(const char* code, bool* HadError) {
  return Cpp::Evaluate(code, HadError);
}

// True on success, as before Cpp::LoadLibrary returned a Result.
CPPINTEROP_API bool cppinterop_LoadLibrary(const char* lib_stem, bool lookup) {
  // The C function keeps its interface, and prints why, with the library.
  const Cpp::Result<void, Cpp::Error> R = Cpp::LoadLibrary(lib_stem, lookup);
  if (R.ok())
    return true;
#ifdef CPPINTEROP_USE_CLING
  // cling prints why a library does not load, not that it found none, nor
  // that an argument is wrong.
  if (R.getAs<Cpp::SystemError>())
    return false;
#endif
  // The text of a reason alone, "name not found" or "invalid argument", would
  // not say what.
  std::string Msg;
  if (!lib_stem || !*lib_stem)
    Msg = "LoadLibrary: no library name";
  else if (R.reason() == Cpp::LookupError::NotFound)
    Msg = "library not found";
  else
    Msg = R.message();
  if (lib_stem && !llvm::StringRef(Msg).contains(lib_stem))
    llvm::errs() << lib_stem << ": ";
  llvm::errs() << Msg << '\n';
  return false;
}

// The C forms of the calls that a client in pure C needs to set up. Each
// looks at its Result once and turns it into what C can return.
CPPINTEROP_API CppInterpRef
cppinterop_CreateInterpreter(const char** Args_data, size_t Args_size,
                             const char** GpuArgs_data, size_t GpuArgs_size) {
  const auto R =
      Cpp::CreateInterpreter({Args_data, Args_data + Args_size},
                             {GpuArgs_data, GpuArgs_data + GpuArgs_size});
  if (R.ok())
    return *R;
  llvm::errs() << "CreateInterpreter: " << R.message() << '\n';
  return {};
}

CPPINTEROP_API int cppinterop_Declare(const char* code, bool silent) {
  const Cpp::Result<void, Cpp::Error> R = Cpp::Declare(code, silent);
  if (R.ok())
    return 0;
  if (!silent)
    llvm::errs() << "Declare: " << R.message() << '\n';
  return 1;
}

CPPINTEROP_API CppDeclRef cppinterop_GetNamed(const char* name,
                                              CppConstDeclRef parent) {
  if (!name)
    return {};
  const auto R = Cpp::GetNamed(name, parent);
  if (!R.ok())
    return {};
  return *R;
}

// GetClassTemplatedMethods returns bool AND fills a vector out-param.
// The C wrapper drops the bool (caller checks arr.size > 0 instead).
CPPINTEROP_API Cpp::CppInterOpArray
cppinterop_GetClassTemplatedMethods(const char* name, CppConstDeclRef parent) {
  std::vector<Cpp::FuncRef> out;
  Cpp::GetClassTemplatedMethods(std::string(name), parent, out);
  Cpp::CppInterOpArray arr = {nullptr, out.size()};
  if (arr.size) {
    arr.data = static_cast<void**>(malloc(arr.size * sizeof(void*)));
    memcpy(arr.data, out.data(), arr.size * sizeof(void*));
  }
  return arr;
}

} // extern "C"

// Links libCppInterOp, so CppGetProcAddress is already in the process and
// LoadDispatchAPI takes it from there instead of opening the given library.

#include "CppInterOp/Dispatch.h"

#include <iostream>

using namespace Cpp;
// NOLINTBEGIN(bugprone-macro-parentheses)
#define CPPINTEROP_API_FUNC(DN, CN, Ret, DeclArgs, CallArgs, RawTypes)         \
  Ret(*CppInternal::DispatchRaw::DN) RawTypes = nullptr;
#include "CppInterOp/CppInterOpAPI.inc"
// NOLINTEND(bugprone-macro-parentheses)

int main() {
  if (!Cpp::LoadDispatchAPI("not/a/library.so")) {
    std::cerr << "LoadDispatchAPI did not find the process's API\n";
    return 1;
  }
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
  auto* Linked = reinterpret_cast<void*>(CppGetProcAddress("GetInterpreter"));
  if (dlGetProcAddress("GetInterpreter") != Linked) {
    std::cerr << "dispatch did not use the linked library\n";
    return 2;
  }
  return 0;
}

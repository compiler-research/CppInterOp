//===--- InterpreterInfo.h - Per-interpreter impl state ---------*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Impl-only header centralising the per-interpreter state struct used by
// CppInterOp.cpp and Error.cpp. Not part of the public API; never
// included from include/CppInterOp/.
//
//===----------------------------------------------------------------------===//

#ifndef CPPINTEROP_LIB_INTERPRETERINFO_H
#define CPPINTEROP_LIB_INTERPRETERINFO_H

#include "Compatibility.h"
#include "ErrorInternal.h"

#include "clang/AST/Decl.h"
#include "clang/AST/DeclBase.h"
#include "clang/AST/Type.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/StringMap.h"

#include <cstdint>
#include <deque>
#include <string>
#include <utility>
#include <vector>

#ifndef CPPINTEROP_USE_CLING
// Deleting the interpreter needs its definition.
#include "CppInterOpInterpreter.h" // IWYU pragma: keep
#endif

namespace clang {
class DiagnosticConsumer;
} // namespace clang

namespace Cpp {

struct InterpreterInfo {
  compat::Interpreter* Interpreter = nullptr;
  bool isOwned = true;
  // Store the list of builtin types.
  llvm::StringMap<clang::QualType> BuiltinMap;
  // Per-interpreter wrapper caches. Keyed on AST nodes that belong to this
  // interpreter, so the caches must be destroyed together with it.
  llvm::DenseMap<const clang::FunctionDecl*, void*> WrapperStore;
  llvm::DenseMap<const clang::Decl*, void*> DtorWrapperStore;
  // Constant-array initializers materialized by GetVariableOffset, keyed on
  // the AST node so each variable is laid out once (stable address per
  // query, no bump-allocator growth). A 0 entry records a deterministic
  // materialization failure.
  llvm::DenseMap<const clang::VarDecl*, intptr_t> ConstArrayValueStore;
  // A deque keeps element addresses stable so DiagnosticRef::data
  // survives push_back.
  std::deque<StoredDiagView> StoredDiags;
  // Owns the string arguments passed to clang during creation, since the
  // interpreter keeps the raw argv pointers for its whole lifetime
  std::vector<std::string> ArgvStorage;
  // Names the synthesized odr-use anchors (EmitVariableViaOdrUse);
  // per-interpreter so a fresh interpreter's AST does not depend on
  // sibling interpreters' query history.
  unsigned OdrUseCounter = 0;
  // Definitions successfully emitted before GetVariableOffset's first lookup.
  // Clear on undo so a removed JIT definition can be materialized again.
  llvm::DenseSet<const clang::VarDecl*> MaterializedODRVariables;
  // What InstallDiagConsumer installed; the engine owns it.
  clang::DiagnosticConsumer* DiagConsumer = nullptr;

  InterpreterInfo(compat::Interpreter* I, bool Owned,
                  std::vector<std::string> ArgvStrs = {})
      : Interpreter(I), isOwned(Owned), ArgvStorage(std::move(ArgvStrs)) {}

  ~InterpreterInfo() {
    if (isOwned)
      delete Interpreter;
  }

  // Not movable: the diagnostic consumer and callers keep pointers into it.
  InterpreterInfo(const InterpreterInfo&) = delete;
  InterpreterInfo& operator=(const InterpreterInfo&) = delete;
};

/// Resolve an InterpRef to the impl-side struct. When I is null,
/// returns the active (last-activated) interpreter.
CPPINTEROP_API InterpreterInfo* GetInterpInfo(InterpRef I = nullptr);

/// Wire CppInterOp's DiagnosticConsumer into the interpreter's
/// DiagnosticsEngine so parser/sema diagnostics flow into II->StoredDiags
/// and continue forwarding to whatever consumer Clang already had.
CPPINTEROP_API void InstallDiagConsumer(InterpreterInfo* II);

/// Give the engine back the consumer that InstallDiagConsumer chained to, if
/// the engine still has ours. If the host has replaced or wrapped ours, the
/// engine is left alone, and the host must send ours no more diagnostics.
void UninstallDiagConsumer(InterpreterInfo& II);

} // namespace Cpp

#endif // CPPINTEROP_LIB_INTERPRETERINFO_H

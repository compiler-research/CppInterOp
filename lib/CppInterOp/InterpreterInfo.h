//===--- InterpreterInfo.h - Per-interpreter impl state ---------*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Impl-only header centralising the per-interpreter state struct used by
// CppInterOp.cpp and ErrorImpl.cpp. Not part of the public API; never
// included from include/CppInterOp/.
//
//===----------------------------------------------------------------------===//

#ifndef CPPINTEROP_LIB_INTERPRETERINFO_H
#define CPPINTEROP_LIB_INTERPRETERINFO_H

#include "Compatibility.h"

#include "CppInterOp/CppInterOpTypes.h"

#include "clang/AST/Decl.h"
#include "clang/AST/DeclBase.h"
#include "clang/AST/Type.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/StringMap.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace Cpp {

class CaptureConsumer;

/// Gives the JIT session of \p I a reporter that prints, as the one that
/// InstallSessionReporter() installs refers to the compiler of \p I, which may
/// be deleted before the session. Defined in ErrorImpl.cpp.
void ResetSessionReporter(compat::Interpreter& I);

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
  // The consumer of the interpreter's diagnostics, which owns it.
  CaptureConsumer* Consumer = nullptr;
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

  InterpreterInfo(compat::Interpreter* I, bool Owned,
                  std::vector<std::string> ArgvStrs = {})
      : Interpreter(I), isOwned(Owned), ArgvStorage(std::move(ArgvStrs)) {}

  InterpreterInfo(InterpreterInfo&& Other) noexcept
      : Interpreter(Other.Interpreter), isOwned(Other.isOwned),
        Consumer(Other.Consumer), ArgvStorage(std::move(Other.ArgvStorage)),
        OdrUseCounter(Other.OdrUseCounter),
        MaterializedODRVariables(std::move(Other.MaterializedODRVariables)) {
    Other.Interpreter = nullptr;
    Other.isOwned = false;
  }
  InterpreterInfo& operator=(InterpreterInfo&& Other) noexcept {
    if (this != &Other) {
      if (isOwned) {
        ResetSessionReporter(*Interpreter);
        delete Interpreter;
      }
      Interpreter = Other.Interpreter;
      isOwned = Other.isOwned;
      Consumer = Other.Consumer;
      ArgvStorage = std::move(Other.ArgvStorage);
      OdrUseCounter = Other.OdrUseCounter;
      MaterializedODRVariables = std::move(Other.MaterializedODRVariables);
      Other.Interpreter = nullptr;
      Other.isOwned = false;
    }
    return *this;
  }

  ~InterpreterInfo() {
    if (isOwned) {
      ResetSessionReporter(*Interpreter);
      delete Interpreter;
    }
  }

  InterpreterInfo(const InterpreterInfo&) = delete;
  InterpreterInfo& operator=(const InterpreterInfo&) = delete;
};

/// Resolve an InterpRef to the impl-side struct. When I is null,
/// returns the active (last-created) interpreter.
CPPINTEROP_API InterpreterInfo* GetInterpInfo(InterpRef I = nullptr);

/// Whether \p I is an interpreter that CppInterOp knows, that is, not deleted.
bool IsRegisteredInterpreter(const compat::Interpreter* I);

} // namespace Cpp

#endif // CPPINTEROP_LIB_INTERPRETERINFO_H

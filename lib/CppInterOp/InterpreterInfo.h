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
#include "CppInterOp/Error.h"

#include "clang/AST/Decl.h"
#include "clang/AST/DeclBase.h"
#include "clang/AST/Type.h"

#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/DenseSet.h"
#include "llvm/ADT/StringMap.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifndef CPPINTEROP_USE_CLING
// Deleting the interpreter needs its definition.
#include "CppInterOpInterpreter.h" // IWYU pragma: keep
#endif

namespace Cpp {

class CaptureConsumer;
class LLVMErrorCapture;

/// Whether CppInterOp gives the JIT session of \p I its reporter: not to one
/// that borrows a host's interpreter, and not in -fsyntax-only mode, where
/// there is no session. Defined in ErrorImpl.cpp.
bool HasOwnSessionReporter(const compat::Interpreter& I);

/// What the JIT could not link.
struct StoredLinkError {
  LinkError::Reason Why;
  std::vector<std::string> Symbols;
};

/// What the JIT session of an interpreter reports for its captures of calls
/// that link (InstallSessionReporter()); each thread keeps its own innermost
/// capture (LLVMErrorCapture). The reporter outlives the registration if a
/// host keeps the interpreter, and out of process ORC calls it on the threads
/// of its task dispatcher, so this is shared and Guard guards what the
/// reporter reads and writes.
struct CaptureChain {
  /// A test-and-test-and-set lock: as cheap as an atomic exchange when no one
  /// holds it, which is almost always, as only a capture of a call that links
  /// and the reporter take it. A std::mutex made InsertOrReplaceJitSymbol
  /// 2.8% slower (callgrind, Release LLVM 23: about 60 instructions per lock
  /// and unlock). Not recursive. The holder calls neither ORC nor Clang and
  /// holds it only to move vectors, which the reporter may grow (an
  /// allocation): no one waits on it for long.
  class SpinLock {
    std::atomic<bool> Held{false};

  public:
    void lock() {
      // Waits on a plain load, which keeps the cache line shared, and tries
      // again once the lock looks free.
      while (Held.exchange(true, std::memory_order_acquire))
        while (Held.load(std::memory_order_relaxed))
          std::this_thread::yield();
    }
    void unlock() { Held.store(false, std::memory_order_release); }
  };
  /// How many captures are active, of any thread: while one is, a call into
  /// the interpreter has not returned, and it must not be deleted. A capture
  /// drops it last, with release, and IsCapturing() reads it with acquire, so
  /// a DeleteInterpreter that sees zero sees every capture done with the
  /// interpreter. Atomic, so that two calls that take turns lose no change.
  std::atomic<unsigned> Active{0};
  /// Guards Linking, Pending and Unmaterialized.
  SpinLock Guard;
  /// How many captures of calls that link are active, of any thread.
  unsigned Linking = 0;
  /// What the session reported while a call that links was active, for that
  /// call to take if it fails to link. What is left when the last such call
  /// ends, when one fails for another reason, or when another starts while
  /// one is active (nested in it, or in another thread's turn), is not known
  /// to be theirs, and is printed.
  std::vector<StoredLinkError> Pending;
  /// What the session reported as failing to materialize while a call that
  /// links was active. A symbol that another one needs and that is missing
  /// makes it fail: when the call returns the LinkError of the missing one,
  /// these follow from it and are dropped; else they are printed as Pending.
  std::vector<std::string> Unmaterialized;

  /// Whether the session kept anything. Under Guard.
  [[nodiscard]] bool keepsAny() const {
    return !Pending.empty() || !Unmaterialized.empty();
  }
};

struct InterpreterInfo {
  compat::Interpreter* Interpreter = nullptr;
  bool isOwned = true;
  // Store the list of builtin types.
  llvm::StringMap<clang::QualType> BuiltinMap;
  // Per-interpreter wrapper caches. Keyed on AST nodes that belong to this
  // interpreter, so the caches must be destroyed together with it. A
  // function's wrapper is kept as the JitCall that MakeFunctionCallable
  // returns, under the function or, for a constructor inherited through a
  // using-declaration, under that declaration; Undo drops them, as it may
  // drop the code of the wrappers.
  llvm::DenseMap<const clang::Decl*, JitCall> WrapperStore;
  llvm::DenseMap<const clang::Decl*, void*> DtorWrapperStore;
  // Constant-array initializers materialized by GetVariableOffset, keyed on
  // the AST node so each variable is laid out once (stable address per
  // query, no bump-allocator growth). A 0 entry records a deterministic
  // materialization failure.
  llvm::DenseMap<const clang::VarDecl*, intptr_t> ConstArrayValueStore;
  // The consumer of the interpreter's diagnostics, or null once it is freed.
  // The engine owns it until UninstallCaptureConsumer() takes it back and
  // frees it; a host that replaces it on the engine frees it too.
  CaptureConsumer* Consumer = nullptr;
  // What the JIT session reports for the active captures; its reporter
  // shares it.
  std::shared_ptr<CaptureChain> Captures = std::make_shared<CaptureChain>();
  // Owns the string arguments passed to clang during creation, since the
  // interpreter keeps the raw argv pointers for its whole lifetime
  std::vector<std::string> ArgvStorage;
  // Names the synthesized odr-use anchors (EmitVariableViaOdrUse);
  // per-interpreter so a fresh interpreter's AST does not depend on
  // sibling interpreters' query history.
  unsigned OdrUseCounter = 0;
  // Which registration this is: an interpreter made at the address of a
  // deleted one has another. An Error that refers to declarations keeps it.
  uint64_t Serial = 0;
  // Definitions successfully emitted before GetVariableOffset's first lookup.
  // Clear on undo so a removed JIT definition can be materialized again.
  llvm::DenseSet<const clang::VarDecl*> MaterializedODRVariables;
#ifndef CPPINTEROP_USE_CLING
  // The first InstantiationError of each specialization that failed, with
  // the diagnostics: Clang reports them only once, and the specialization
  // stays invalid.
  // The table can go once clang-repl undoes the input of a failed
  // instantiation, as cling does, so that the next request instantiates
  // again and Clang reports again. Undo leaves it: a specialization that
  // survives Undo stays invalid, and the AST memory of one that does not is
  // not reused.
  llvm::DenseMap<const clang::Decl*, Error> FailedInstantiations;
#endif

  InterpreterInfo(compat::Interpreter* I, bool Owned,
                  std::vector<std::string> ArgvStrs = {})
      : Interpreter(I), isOwned(Owned), ArgvStorage(std::move(ArgvStrs)) {}

  ~InterpreterInfo() {
    if (isOwned)
      delete Interpreter;
  }

  // Not movable: callers keep pointers into it.
  InterpreterInfo(const InterpreterInfo&) = delete;
  InterpreterInfo& operator=(const InterpreterInfo&) = delete;
};

/// Resolve an InterpRef to the impl-side struct. When I is null,
/// returns the active (last-activated) interpreter.
CPPINTEROP_API InterpreterInfo* GetInterpInfo(InterpRef I = nullptr);

/// The info of \p I if CppInterOp knows it, that is, it is not deleted.
InterpreterInfo* FindInterpreterInfo(const compat::Interpreter* I);

/// Whether \p I is registered still as the registration \p Serial, so that
/// what it compiled then is still there.
bool IsSameRegistration(const compat::Interpreter* I, uint64_t Serial);

/// Give the engine back the consumer that InstallCaptureConsumer() chained to,
/// if the engine still has ours. If the host has replaced or wrapped ours, the
/// engine is left alone, and ours, detached from \p II, only forwards what it
/// is sent. Defined in ErrorImpl.cpp.
void UninstallCaptureConsumer(InterpreterInfo& II);

/// Whether a call of any thread into \p II's interpreter is capturing what it
/// reports, whatever the engine's consumer is now: then the interpreter is in
/// use. Defined in ErrorImpl.cpp.
bool IsCapturing(const InterpreterInfo& II);

} // namespace Cpp

#endif // CPPINTEROP_LIB_INTERPRETERINFO_H

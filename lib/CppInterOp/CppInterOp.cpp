//--------------------------------------------------------------------*- C++ -*-
// CLING - the C++ LLVM-based InterpreterG :)
// author:  Vassil Vassilev <vvasilev@cern.ch>
//
// This file is dual-licensed: you can choose to license it under the University
// of Illinois Open Source License or the GNU Lesser General Public License. See
// LICENSE.TXT for details.
//------------------------------------------------------------------------------

#include "CppInterOp/CppInterOp.h"
#include "Unwrap.h"
#include "CppInterOp/Box.h"
#include "CppInterOp/CppInterOpTypes.h"
#include "CppInterOp/Error.h"

// Generated at configure time; defines CPPINTEROP_BAKED_INTERPRETER_ARGS
// and CPPINTEROP_CLANG_RESOURCE_DIR when the build baked them in.
#include "BakedArgs.h"
#include "Compatibility.h"
#include "ErrorImpl.h"
#include "InterpreterInfo.h"
#include "Sins.h" // for access to private members
#include "Tracing.h"

#ifndef CPPINTEROP_USE_CLING
#include "CppInterOpInterpreter.h"
#endif

// MSan workaround for clang-repl <= 23: __clang_Interpreter_SetValueNoAlloc
// receives JIT-emitted values through varargs, and MSan cannot track shadow
// across that JIT/native boundary -- the returned Value carries correct bits
// but an uninit shadow, which trips downstream reads (convertTo, ~Value).
// Waiting for llvm/llvm-project#196894; unpoison locally until it lands.
#if defined(__has_feature)
#if __has_feature(memory_sanitizer) && LLVM_VERSION_MAJOR <= 23
#include <sanitizer/msan_interface.h>
#define CPPINTEROP_MSAN_UNPOISON_VALUE(v) __msan_unpoison(&(v), sizeof(v))
#else
#define CPPINTEROP_MSAN_UNPOISON_VALUE(v) ((void)0)
#endif
#else
#define CPPINTEROP_MSAN_UNPOISON_VALUE(v) ((void)0)
#endif

#include "clang/AST/AttrIterator.h"
#include "clang/AST/Attrs.inc"
#include "clang/AST/CXXInheritance.h"
#include "clang/AST/Comment.h"
#include "clang/AST/Decl.h"
#include "clang/AST/DeclAccessPair.h"
#include "clang/AST/DeclBase.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/DeclarationName.h"
#include "clang/AST/Expr.h"
#include "clang/AST/ExprCXX.h"
#include "clang/AST/GlobalDecl.h"
#include "clang/AST/Mangle.h"
#include "clang/AST/NestedNameSpecifier.h"
#include "clang/AST/OperationKinds.h"
#include "clang/AST/QualTypeNames.h"
#include "clang/AST/RawCommentList.h"
#include "clang/AST/RecordLayout.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/AST/Stmt.h"
#include "clang/AST/Type.h"
#include "clang/AST/VTableBuilder.h"
#include "clang/Basic/Builtins.h"
#include "clang/Basic/CharInfo.h"
#include "clang/Basic/Diagnostic.h"
#include "clang/Basic/DiagnosticSema.h"
#include "clang/Basic/LLVM.h"
#include "clang/Basic/LangStandard.h"
#include "clang/Basic/Linkage.h"
#include "clang/Basic/OperatorKinds.h"
#include "clang/Basic/SourceLocation.h"
#include "clang/Basic/SourceManager.h"
#include "clang/Basic/Specifiers.h"
#include "clang/Basic/Version.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Interpreter/Interpreter.h"
#include "clang/Sema/Lookup.h"
#include "clang/Sema/Overload.h"
#include "clang/Sema/Ownership.h"
#include "clang/Sema/Redeclaration.h"
#include "clang/Sema/Sema.h"
#include "clang/Sema/TemplateDeduction.h"

#include "llvm/ADT/APInt.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/STLFunctionalExtras.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/ADT/iterator_range.h"
#include "llvm/Config/llvm-config.h"
#include "llvm/Demangle/Demangle.h"
#include "llvm/ExecutionEngine/JITSymbol.h"
#include "llvm/ExecutionEngine/Orc/AbsoluteSymbols.h"
#include "llvm/ExecutionEngine/Orc/Core.h"
#include "llvm/ExecutionEngine/Orc/CoreContainers.h"
#include "llvm/ExecutionEngine/Orc/Shared/ExecutorAddress.h"
#include "llvm/IR/GlobalValue.h"
#include "llvm/Support/Casting.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/Debug.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/ManagedStatic.h"
#include "llvm/Support/MathExtras.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/Process.h"
#include "llvm/Support/Signals.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/TargetParser/Host.h"
#include "llvm/TargetParser/Triple.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <iterator>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stack>
#include <string>
#include <sys/types.h>
#ifndef _WIN32
#include <unistd.h>
#endif
#include <unordered_map>
#include <utility>
// Stream redirect.
#ifdef _WIN32
#include <io.h>
#ifndef STDOUT_FILENO
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
// For exec().
#include <stdio.h>
#define popen(x, y) (_popen(x, y))
#define pclose (_pclose)
#endif
#else
#include <dlfcn.h>
#include <unistd.h>
#endif // WIN32
#include <vector>

//  Runtime symbols required if the library using JIT (Cpp::Evaluate) does
//  not link to llvm
#if !defined(CPPINTEROP_USE_CLING) && !defined(EMSCRIPTEN)
struct __clang_Interpreter_NewTag {
} __ci_newtag;
#if CLANG_VERSION_MAJOR > 21
extern "C" void* __clang_Interpreter_SetValueWithAlloc(void* This, void* OutVal,
                                                       void* OpaqueType);
#else
void* __clang_Interpreter_SetValueWithAlloc(void* This, void* OutVal,
                                            void* OpaqueType);
#endif

extern "C" void __clang_Interpreter_SetValueNoAlloc(void* This, void* OutVal,
                                                    void* OpaqueType, ...);
#endif // CPPINTEROP_USE_CLING

// LSan ships as part of ASan only on Linux and macOS. MSVC and
// Emscripten set the ASan feature macros but do not provide
// __lsan_ignore_object, so emitting the hook there would fail to
// JIT-link the wrapper.
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) &&                            \
    (defined(__SANITIZE_ADDRESS__) ||                                          \
     (defined(__has_feature) && __has_feature(address_sanitizer)))
#define CPPINTEROP_ASAN_BUILD 1
#endif

namespace Cpp {

using namespace clang;
using namespace llvm;

static void DefaultProcessCrashHandler(void*);

/// Set by UseExternalInterpreter to suppress llvm_shutdown at process exit
/// -- the client owns LLVM in that case.
static bool SkipShutDown = false;

/// RAII guard whose dtor calls llvm_shutdown for the owned-interpreter case.
/// Constructed as a function-local static AFTER sInterpreters, so its dtor
/// fires FIRST (reverse-of-construction); llvm_shutdown then drains the
/// ManagedStatic registry, including sInterpreters, deterministically.
/// The llvm_shutdown call itself is gated on LLVM 24+. Waiting for
/// Platform::lookupResolvedInitSymbols (llvm/llvm-project#196874) which makes
/// ~Interpreter's JIT deinit skip lazy materialization. On older LLVM
/// the same chain SEGFAULTs in cleanUp against destroyed function-local
/// statics, so the dtor is a no-op and sInterpreters leaks instead.
struct InterpreterShutdown {
  ~InterpreterShutdown() {
    if (!SkipShutDown) {
#if LLVM_VERSION_MAJOR > 23
      llvm::llvm_shutdown();
#endif
    }
  }
};

// Function-static storage for interpreters
static std::list<InterpreterInfo>&
GetInterpreters(bool SetCrashHandler = true) {
  static llvm::ManagedStatic<std::list<InterpreterInfo>> sInterpreters;
  // Once per process. Every call of the API comes here, some several times:
  // on later calls the guard of a local static is a load, where call_once
  // sets thread-locals and calls pthread_once.
  static const bool ProcessInitialized = [SetCrashHandler]() {
    if (SetCrashHandler)
      llvm::sys::PrintStackTraceOnErrorSignal("CppInterOp");

    if (getenv("CPPINTEROP_LOG") != nullptr)
      CppInterOp::Tracing::InitTracing();

    // Initialize all targets (required for device offloading)
    llvm::InitializeAllTargetInfos();
    llvm::InitializeAllTargets();
    llvm::InitializeAllTargetMCs();
    llvm::InitializeAllAsmParsers();
    llvm::InitializeAllAsmPrinters();

    // Pipe / OOM / crash handlers replicate what InitLLVM did before it was
    // dropped. Skipped when the host owns LLVM -- they're its decision.
    if (SetCrashHandler) {
      llvm::sys::SetOneShotPipeSignalFunction(
          llvm::sys::DefaultOneShotPipeSignalHandler);
      llvm::sys::AddSignalHandler(DefaultProcessCrashHandler,
                                  /*Cookie=*/nullptr);
      llvm::install_out_of_memory_new_handler();
    }
    return true;
  }();
  (void)ProcessInitialized;

  // Constructed after sInterpreters above, so its dtor fires first at
  // process exit; see InterpreterShutdown.
  static InterpreterShutdown Shutdown;

  return *sInterpreters;
}

// Global crash handler for the entire process
static void DefaultProcessCrashHandler(void*) {
  // Access the static list via the getter
  std::list<InterpreterInfo>& Interps = GetInterpreters();

  llvm::errs() << "\n**************************************************\n";
  llvm::errs() << "  CppInterOp CRASH DETECTED\n";
  if (CppInterOp::Tracing::TheTraceInfo) {
    std::string Path = CppInterOp::Tracing::TheTraceInfo->writeToFile();
    if (!Path.empty())
      llvm::errs() << "  Reproducer saved to: " << Path << "\n";
    else
      llvm::errs() << "  Failed to write reproducer file.\n";
  } else {
    llvm::errs() << "  Re-run with CPPINTEROP_LOG=1 for a crash reproducer\n";
  }

  if (!Interps.empty()) {
    llvm::errs() << "  Active Interpreters:\n";
    for (const auto& Info : Interps) {
      if (Info.Interpreter)
        llvm::errs() << "    - " << Info.Interpreter << "\n";
    }
  }

  llvm::errs() << "**************************************************\n";
  llvm::errs().flush();

  // Print backtrace (includes JIT symbols if registered)
  llvm::sys::PrintStackTrace(llvm::errs());

  llvm::errs() << "**************************************************\n";
  llvm::errs().flush();

  // The process must actually terminate for EXPECT_DEATH to pass.
  // We use _exit to avoid calling atexit() handlers which might be corrupted.
  llvm::sys::Process::Exit(/*RetCode=*/1, /*NoCleanup=*/false);
}

/// \p Owned: CppInterOp deletes \p I. \p SetCrashHandler: CppInterOp, not
/// a host, owns the process's signal handlers.
static void RegisterInterpreter(compat::Interpreter* I, bool Owned,
                                bool SetCrashHandler,
                                std::vector<std::string> ArgvStorage = {}) {
  std::list<InterpreterInfo>& Interps = GetInterpreters(SetCrashHandler);
  Interps.emplace_back(I, Owned, std::move(ArgvStorage));
  static uint64_t LastSerial = 0;
  Interps.back().Serial = ++LastSerial;
  Interps.back().Consumer = InstallCaptureConsumer(*I->getCI(), Interps.back());
#if !defined(CPPINTEROP_USE_CLING) && !defined(__EMSCRIPTEN__)
  // The symbols that code which runs misses go to the JIT session, not to
  // the call that runs it: the session keeps them for the calls that link.
  // Installed once, here, before any call can fail to link: the inputs that
  // creation runs have linked and completed, and ORC does not synchronize
  // setErrorReporter with the threads that call the reporter. It needs the
  // executor, which running code needs anyway. Every clang-repl
  // registration is owned: one that UseExternalInterpreter wraps borrows the
  // host's interpreter, which keeps its reporter.
  assert(Owned && "clang-repl registers the wrappers that it owns");
  if (HasOwnSessionReporter(*I))
    InstallSessionReporter(Interps.back());
#endif
}

InterpreterInfo* FindInterpreterInfo(const compat::Interpreter* I) {
  for (InterpreterInfo& Info : GetInterpreters())
    if (Info.Interpreter == I)
      return &Info;
  return nullptr;
}

bool IsSameRegistration(const compat::Interpreter* I, uint64_t Serial) {
  const InterpreterInfo* Info = FindInterpreterInfo(I);
  return Info && Info->Serial == Serial;
}

// getInterp and getInterpInfo are a few instructions on the path of every
// call; inlined always, so that the inliner's budget in a large caller does
// not leave them out of line there.
LLVM_ATTRIBUTE_ALWAYS_INLINE static InterpreterInfo&
getInterpInfo(compat::Interpreter* I = nullptr) {
  auto& Interps = GetInterpreters();
  assert(!Interps.empty() &&
         "Interpreter instance must be set before calling this!");
  if (I) {
    for (auto& Info : Interps)
      if (Info.Interpreter == I)
        return Info;
  }
  return Interps.back();
}

LLVM_ATTRIBUTE_ALWAYS_INLINE static compat::Interpreter&
getInterp(InterpRef I = nullptr) {
  if (I)
    return *unwrap<compat::Interpreter>(I);
  return *getInterpInfo().Interpreter;
}

CPPINTEROP_API InterpreterInfo* GetInterpInfo(InterpRef I) {
  return &getInterpInfo(I ? unwrap<compat::Interpreter>(I) : nullptr);
}

InterpRef GetInterpreter() {
  INTEROP_TRACE();
  std::list<InterpreterInfo>& Interps = GetInterpreters();
  if (Interps.empty())
    return INTEROP_RETURN(nullptr);
  return INTEROP_RETURN(Interps.back().Interpreter);
}

Result<void> UseExternalInterpreter(InterpRef I) {
  INTEROP_TRACE(I);
  // Not while another interpreter is registered.
  if (!I || !GetInterpreters(false).empty())
    return INTEROP_RETURN(UsageError::InvalidArgument);
  SkipShutDown = true;
#ifdef CPPINTEROP_USE_CLING
  RegisterInterpreter(unwrap<compat::Interpreter>(I), /*Owned=*/false,
                      /*SetCrashHandler=*/false);
#else
  // I is the host's clang::Interpreter, not our wrapper around one. Own a
  // wrapper that borrows it; deleting the wrapper leaves I alone. The
  // registry owns the wrapper.
  // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
  RegisterInterpreter(new compat::Interpreter(*unwrap<clang::Interpreter>(I)),
                      /*Owned=*/true, /*SetCrashHandler=*/false);
#endif
  return INTEROP_RETURN(Result<void>());
}

/// Whether \p Info is \p I: CppInterOp's handle or, with clang-repl, the
/// host's interpreter that UseExternalInterpreter was given.
static bool IsInterpreter(const InterpreterInfo& Info, InterpRef I) {
  if (Info.Interpreter == unwrap<compat::Interpreter>(I))
    return true;
#ifndef CPPINTEROP_USE_CLING
  const clang::Interpreter& Inner = *Info.Interpreter;
  return &Inner == unwrap<clang::Interpreter>(I);
#else
  return false;
#endif
}

Result<void> ActivateInterpreter(InterpRef I) {
  INTEROP_TRACE(I);
  if (!I)
    return INTEROP_RETURN(UsageError::InvalidArgument);

  std::list<InterpreterInfo>& Interps = GetInterpreters();
  auto found = llvm::find_if(Interps, [I](const InterpreterInfo& Info) {
    return IsInterpreter(Info, I);
  });
  if (found == Interps.end())
    return INTEROP_RETURN(UsageError::InvalidArgument);

  // Relinks the node: the info, and pointers into it, stay where they are.
  Interps.splice(Interps.end(), Interps, found);

  return INTEROP_RETURN(Result<void>());
}

/// Erase \p It, giving a host that keeps the interpreter its consumer back
/// first, while the interpreter is still alive.
static void UnregisterInterpreter(std::list<InterpreterInfo>& Interps,
                                  std::list<InterpreterInfo>::iterator It) {
  UninstallCaptureConsumer(*It);
  Interps.erase(It); // Triggers ~InterpreterInfo() and potential delete
}

Result<void> DeleteInterpreter(InterpRef I /*=nullptr*/) {
  INTEROP_TRACE(I);
  std::list<InterpreterInfo>& Interps = GetInterpreters();
  if (Interps.empty())
    return INTEROP_RETURN(UsageError::InvalidArgument);

  auto found = std::prev(Interps.end());
  if (I) {
    found = llvm::find_if(Interps, [I](const InterpreterInfo& Info) {
      return IsInterpreter(Info, I);
    });
    if (found == Interps.end())
      return INTEROP_RETURN(UsageError::InvalidArgument);
  }
  // A call of any thread that still captures, such as one that waits in code
  // that the interpreter runs.
  if (IsCapturing(*found))
    return INTEROP_RETURN(UsageError::InvalidArgument);

  UnregisterInterpreter(Interps, found);
  return INTEROP_RETURN(Result<void>());
}

static clang::Sema& getSema() { return getInterp().getCI()->getSema(); }
static clang::ASTContext& getASTContext() { return getSema().getASTContext(); }

/// Emits \p D, which CodeGen deferred. With clang-repl, fails if it does not
/// compile or link, which the caller reports; cling reports its own errors.
static llvm::Error ForceCodeGen(Decl* D, compat::Interpreter& I) {
  // The decl was deferred by CodeGen. Force its emission.
  // FIXME: In ASTContext::DeclMustBeEmitted we should check if the
  // Decl::isUsed is set or we should be able to access CodeGen's
  // addCompilerUsedGlobal.
  ASTContext& C = I.getSema().getASTContext();

  D->addAttr(UsedAttr::CreateImplicit(C));
#ifdef CPPINTEROP_USE_CLING
  cling::Interpreter::PushTransactionRAII RAII(&I);
  I.getCI()->getASTConsumer().HandleTopLevelDecl(DeclGroupRef(D));
  return llvm::Error::success();
#else // CLANG_REPL
  I.getCI()->getASTConsumer().HandleTopLevelDecl(DeclGroupRef(D));
  // Take the newest llvm::Module produced by CodeGen and send it to JIT.
  auto GeneratedPTU = I.Parse("");
  if (!GeneratedPTU)
    return GeneratedPTU.takeError();

  // From cling's BackendPasses.cpp
  // FIXME: We need to upstream this code in IncrementalExecutor::addModule
  for (auto& GV : GeneratedPTU->TheModule->globals()) {
    llvm::GlobalValue::LinkageTypes LT = GV.getLinkage();
    if (GV.isDeclaration() || !GV.hasName() ||
        GV.getName().starts_with(".str") ||
        !llvm::GlobalVariable::isDiscardableIfUnused(LT) ||
        LT != llvm::GlobalValue::InternalLinkage)
      continue; // nothing to do
    GV.setLinkage(llvm::GlobalValue::WeakAnyLinkage);
  }
  return I.Execute(*GeneratedPTU);
#endif
}

// Force emission of a variable's definition by synthesizing an odr-use of
// it, instead of ForceCodeGen's UsedAttr route. The UsedAttr route records
// the emitted global in codegen's llvm.used list as a weak handle; the
// handle can go null (global deleted) before a later incremental PTU's
// emitUsed runs, and release-built clang dereferences it without checking —
// a process crash that accumulates with interpreter state rather than
// tracing to any one declaration. The odr-use anchor is a dummy global
// initialized with the variable's address, built directly through Sema (the
// AST that parsing "&var" would produce — no source-text round-trip), so
// the definition flows through the regular deferred-decl path and leaves no
// used-list residue. Returns false when the odr-use cannot be built — the
// caller falls back to ForceCodeGen.
// FIXME: Remove the synthesized-anchor mechanism once clang grows a direct
// interpreter emission API for a GlobalDecl (the emitUsed hardening it
// depends on landed via llvm/llvm-project#210959):
#if CLANG_VERSION_MAJOR >= 24
#warning "Revisit EmitVariableViaOdrUse: a direct-emission API may exist now"
#endif
static bool EmitVariableViaOdrUse(compat::Interpreter& I, VarDecl* VD) {
  // A reference cannot conjure a definition that does not exist: the dummy
  // would carry an unresolvable symbol into the JIT (Emscripten's dynamic
  // loader rejects the whole module over it, and the stale entry then
  // breaks every later load in the process). The UsedAttr fallback defers
  // harmlessly for definition-less declarations.
  VarDecl* Def = VD->getDefinition();
  if (!Def)
    return false;

  Sema& S = I.getCI()->getSema();
  ASTContext& C = S.getASTContext();

  // Open the synthesizing region before ANY Sema work: odr-use marking in
  // BuildDeclRefExpr can trigger an immediate static-member instantiation,
  // and cling's DeclCollector aborts on instantiation callbacks that arrive
  // outside an active transaction. (Inert under clang-repl — TODO destructor
  // in Compatibility.h.)
  compat::SynthesizingCodeRAII RAII(&I);

  // Build '&VD' the way the parser would; the address-of marks Def
  // odr-used, which is what schedules the deferred definition.
  ExprResult Ref = S.BuildDeclRefExpr(Def, Def->getType().getNonReferenceType(),
                                      VK_LValue, SourceLocation());
  if (Ref.isInvalid())
    return false;
  ExprResult AddrOf =
      S.CreateBuiltinUnaryOp(SourceLocation(), UO_AddrOf, Ref.get());
  if (AddrOf.isInvalid())
    return false;

  // Anchor the odr-use in an external-linkage dummy the JIT must emit; the
  // initializer's implicit conversion to 'const void*' is Sema-checked, so
  // exotic types fail over to the fallback instead of asserting.
  // FIXME: The synthesized nodes are parked in the TU for the rest of the
  // session; move them under a scratch area whose AST nodes get deallocated
  // after emission.
  std::string DummyName = "__cppinterop_odr_use_v" +
                          std::to_string(getInterpInfo(&I).OdrUseCounter++);
  QualType Ty = C.getPointerType(C.VoidTy.withConst());
  TranslationUnitDecl* TU = C.getTranslationUnitDecl();
  VarDecl* Dummy = VarDecl::Create(C, TU, SourceLocation(), SourceLocation(),
                                   &C.Idents.get(DummyName), Ty,
                                   C.getTrivialTypeSourceInfo(Ty), SC_None);
  S.AddInitializerToDecl(Dummy, AddrOf.get(), /*DirectInit=*/false);
  if (Dummy->isInvalidDecl())
    return false;
  TU->addDecl(Dummy);

  // Under cling the RAII's transaction commit (at scope exit) triggers
  // emission of everything collected above plus this dummy.
  I.getCI()->getASTConsumer().HandleTopLevelDecl(DeclGroupRef(Dummy));
#ifndef CPPINTEROP_USE_CLING
  // FIXME: Parsing an empty string is the only way to flush incremental
  // CodeGen for a decl handed straight to the consumer — the state-reset
  // bug SynthesizingCodeRAII's clang-repl destructor should eventually
  // own. Drop this when it does.
  auto GeneratedPTU = I.Parse("");
  if (llvm::Error Err =
          !GeneratedPTU ? GeneratedPTU.takeError() : I.Execute(*GeneratedPTU)) {
    llvm::consumeError(std::move(Err));
    return false;
  }
#endif
  return true;
}

#define DEBUG_TYPE "jitcall"
// Trace-hook impls reached through JitCall::TraceHooks from JitCall's inline
// body. Off-trace the hooks are null and these never run.
static void CppInterOpTraceJitCallInvokeImpl(ConstFuncRef Func, void* result,
                                             void** args, std::size_t nargs,
                                             void* self) {
  auto* TI = CppInterOp::Tracing::TheTraceInfo;
  if (!TI)
    return;
  std::string Name;
  llvm::raw_string_ostream OS(Name);
  const auto* FD = unwrap<FunctionDecl>(Func);
  FD->getNameForDiagnostic(OS, FD->getASTContext().getPrintingPolicy(),
                           /*Qualified=*/true);
  LLVM_DEBUG(dbgs() << "Run '" << Name << "' with result at: " << result
                    << " , args at: " << args << " , arg count: " << nargs
                    << " , self at: " << self << "\n";);
  std::string SelfPart = self ? TI->lookupHandle(self) : "";
  TI->appendToLog(llvm::formatv("  // JitCall::Invoke {0}(nargs={1}, self={2})",
                                Name, nargs,
                                SelfPart.empty() ? "nullptr" : SelfPart));
}

static void CppInterOpTraceJitCallInvokeDestructorImpl(ConstFuncRef Func,
                                                       void* object,
                                                       unsigned long nary,
                                                       int withFree) {
  auto* TI = CppInterOp::Tracing::TheTraceInfo;
  if (!TI)
    return;
  std::string Name;
  llvm::raw_string_ostream OS(Name);
  const auto* FD = unwrap<FunctionDecl>(Func);
  FD->getNameForDiagnostic(OS, FD->getASTContext().getPrintingPolicy(),
                           /*Qualified=*/true);
  LLVM_DEBUG(dbgs() << "Finish '" << Name << "'");
  std::string ObjPart = object ? TI->lookupHandle(object) : "nullptr";
  TI->appendToLog(
      llvm::formatv("  // JitCall::InvokeDestructor {0}(object={1}, nary={2}, "
                    "withFree={3})",
                    Name, ObjPart, nary, withFree));
}

// Post-invoke trace hook. Constructors and
// pointer/reference returns deposit a fresh T* at *result; registering
// it as vN lets later trace lines render the name instead of
// `nullptr /*unknown*/`. No-op for value or void returns.
static void CppInterOpTraceJitCallInvokeReturnImpl(ConstFuncRef Func,
                                                   void* result) {
  auto* TI = CppInterOp::Tracing::TheTraceInfo;
  if (!TI || !result)
    return;
  const auto* FD = unwrap<FunctionDecl>(Func);
  bool RegisterPtr = isa<CXXConstructorDecl>(FD);
  if (!RegisterPtr) {
    QualType RT = FD->getReturnType();
    RegisterPtr = RT->isPointerType() || RT->isReferenceType();
  }
  if (!RegisterPtr)
    return;
  if (void* p = *static_cast<void* const*>(result))
    TI->getOrRegisterHandle(p);
}

// What every JitCall points to: the hooks, or null until tracing starts.
static JitCall::ActiveTraceHooks& activeTraceHooks() {
  static JitCall::ActiveTraceHooks Active{nullptr};
  return Active;
}

LLVM_LIBRARY_VISIBILITY void EnableJitCallTracing() {
  static constexpr JitCall::TraceHooks Hooks = {
      &CppInterOpTraceJitCallInvokeImpl,
      &CppInterOpTraceJitCallInvokeDestructorImpl,
      &CppInterOpTraceJitCallInvokeReturnImpl};
  activeTraceHooks().store(&Hooks, std::memory_order_relaxed);
}

#undef DEBUG_TYPE

std::string GetVersion() {
  INTEROP_TRACE();
  const char* const VERSION = CPPINTEROP_VERSION;
  std::string fullVersion = "CppInterOp version";
  fullVersion += VERSION;
  fullVersion += "\n (based on "
#ifdef CPPINTEROP_USE_CLING
                 "cling ";
#else
                 "clang-repl";
#endif // CPPINTEROP_USE_CLING
  return INTEROP_RETURN(fullVersion + "[" + clang::getClangFullVersion() +
                        "])\n");
}

std::string GetBuildInfo() {
  INTEROP_TRACE();
  // The right-hand side is a raw-string literal expression generated from
  // BuildInfo.inc.in via configure_file at CMake-configure time; it carries
  // the filtered CACHE_VARIABLES snapshot. Kept out of the INTEROP_RETURN
  // macro call so the preprocessor is not asked to expand a directive
  // inside macro arguments.
  std::string Info =
#include "CppInterOp/BuildInfo.inc"
      ;
  return INTEROP_RETURN(Info);
}

Result<std::string> Demangle(const std::string& mangled_name) {
  INTEROP_TRACE(mangled_name);
  // Both itaniumDemangle and microsoftDemangle return a malloc'd buffer
  // that the caller owns; the implicit std::string conversion copies the
  // bytes but never frees the original. See llvm/Demangle/Demangle.h.
#ifdef _WIN32
  char* Raw = microsoftDemangle(mangled_name, nullptr, nullptr);
#else
  char* Raw = llvm::itaniumDemangle(mangled_name);
#endif
  if (!Raw)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  std::string demangle = Raw;
  std::free(Raw);
  return INTEROP_RETURN(std::move(demangle));
}

void EnableDebugOutput(bool value /* =true*/) {
  INTEROP_TRACE(value);
  llvm::DebugFlag = value;
  return INTEROP_VOID_RETURN();
}

bool IsDebugOutputEnabled() {
  INTEROP_TRACE();
  return INTEROP_RETURN(llvm::DebugFlag);
}

static void InstantiateFunctionDefinition(compat::Interpreter& I, Decl* D) {
  compat::SynthesizingCodeRAII RAII(&I);
  if (auto* FD = llvm::dyn_cast_or_null<FunctionDecl>(D)) {
    Sema& S = I.getCI()->getSema();
    S.InstantiateFunctionDefinition(SourceLocation(), FD,
                                    /*Recursive=*/true,
                                    /*DefinitionRequired=*/true);
    compat::DiagnosticsEngineRAII diagsRAII(S.getDiagnostics(),
                                            !FD->isDefined());
  }
}

static void InstantiateFunctionDefinition(Decl* D) {
  InstantiateFunctionDefinition(getInterp(), D);
}

bool IsAggregate(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<Decl>(DRef);

  // Aggregates are only arrays or tag decls.
  if (const auto* ValD = dyn_cast_or_null<ValueDecl>(D))
    if (ValD->getType()->isArrayType())
      return INTEROP_RETURN(true);

  // struct, class, union; only a definition knows whether it is one.
  if (const auto* CXXRD = dyn_cast_or_null<CXXRecordDecl>(D)) {
    CXXRD = CXXRD->getDefinition();
    return INTEROP_RETURN(CXXRD && CXXRD->isAggregate());
  }

  return INTEROP_RETURN(false);
}

bool IsNamespace(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<Decl>(DRef);
  return INTEROP_RETURN(isa_and_nonnull<NamespaceDecl>(D));
}

bool IsClass(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<Decl>(DRef);
  return INTEROP_RETURN(isa_and_nonnull<CXXRecordDecl>(D));
}

bool IsFunction(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<Decl>(DRef);
  return INTEROP_RETURN(isa_and_nonnull<FunctionDecl>(D));
}

bool HasAttribute(ConstDeclRef DRef, AttrKind kind) {
  INTEROP_TRACE(DRef, kind);
  if (!DRef)
    return INTEROP_RETURN(false);

  const auto* D = unwrap<Decl>(DRef);
  // Every other kind is above None and Any.
  if (kind <= AttrKind::Any)
    return INTEROP_RETURN(D->hasAttrs() == (kind == AttrKind::Any));

  AttrKind Attrs = AttrKind::None;
  if (D->hasAttr<CUDAGlobalAttr>())
    Attrs = Attrs | AttrKind::CUDAGlobal;
  if (D->hasAttr<CUDADeviceAttr>())
    Attrs = Attrs | AttrKind::CUDADevice;
  if (D->hasAttr<CUDAHostAttr>())
    Attrs = Attrs | AttrKind::CUDAHost;
  if (D->hasAttr<CUDAConstantAttr>())
    Attrs = Attrs | AttrKind::CUDAConstant;
  if (D->hasAttr<CUDASharedAttr>())
    Attrs = Attrs | AttrKind::CUDAShared;
  // Bits no attribute stands for are ignored.
  const AttrKind Wanted =
      kind & (AttrKind::CUDAGlobal | AttrKind::CUDADevice | AttrKind::CUDAHost |
              AttrKind::CUDAConstant | AttrKind::CUDAShared);
  return INTEROP_RETURN((Attrs & Wanted) == Wanted);
}

bool IsFunctionPointerType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(false);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(QT->isFunctionPointerType());
}

bool IsClassPolymorphic(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<Decl>(DRef);
  if (const auto* CXXRD = llvm::dyn_cast_or_null<CXXRecordDecl>(D))
    if (const auto* CXXRDD = CXXRD->getDefinition())
      return INTEROP_RETURN(CXXRDD->isPolymorphic());
  return INTEROP_RETURN(false);
}

static SourceLocation GetValidSLoc(Sema& semaRef) {
  auto& SM = semaRef.getSourceManager();
  return SM.getLocForStartOfFile(SM.getMainFileID());
}

namespace {
class clangSilent {
public:
  clangSilent(clang::DiagnosticsEngine& diag)
#if LLVM_VERSION_MAJOR < 23
      : fDiagEngine(diag),
        fOldDiagValue(fDiagEngine.getSuppressAllDiagnostics()) {
#else
      : fDiagEngine(diag), fOldClient(diag.getClient()),
        fOldOwnedClient(diag.takeClient()) {
#endif
#if LLVM_VERSION_MAJOR < 23
    fDiagEngine.setSuppressAllDiagnostics(true);
#else
    fDiagEngine.setClient(&fIgnoringClient, /*ShouldOwnClient=*/false);
#endif
  }

  ~clangSilent() {
#if LLVM_VERSION_MAJOR < 23
    fDiagEngine.setSuppressAllDiagnostics(fOldDiagValue);
#else
    if (fOldOwnedClient)
      fDiagEngine.setClient(fOldOwnedClient.release(),
                            /*ShouldOwnClient=*/true);
    else
      fDiagEngine.setClient(fOldClient, /*ShouldOwnClient=*/false);
#endif
  }

protected:
  clang::DiagnosticsEngine& fDiagEngine;
#if LLVM_VERSION_MAJOR < 23
  bool fOldDiagValue;
#else
  clang::DiagnosticConsumer* fOldClient;
  std::unique_ptr<clang::DiagnosticConsumer> fOldOwnedClient;
  clang::IgnoringDiagConsumer fIgnoringClient;
#endif
};
} // namespace

static Error InstantiateOnce(const Decl* Specialization,
                             llvm::function_ref<void()> Work,
                             InterpreterInfo* II = nullptr);
static Error RequireDefinitionSlow(const RecordDecl* RD);

/// The definition of \p RD, or null. CXXRecordDecl::getDefinition reads the
/// definition data that all declarations of a class share, where
/// TagDecl::getDefinition walks the redeclarations.
static inline const RecordDecl* GetRecordDefinition(const RecordDecl* RD) {
  if (const auto* CXXRD = dyn_cast<CXXRecordDecl>(RD))
    return CXXRD->getDefinition();
  return RD->getDefinition();
}

/// Whether \p RD has a valid definition with nothing to instantiate: it is
/// one, or another declaration, such as the first, forward, one, of a class
/// that has one.
static inline bool HasValidDefinition(const RecordDecl* RD) {
  if (LLVM_LIKELY(RD->isCompleteDefinition() && !RD->isInvalidDecl()))
    return true;
  const RecordDecl* Def = GetRecordDefinition(RD);
  return Def && !RD->isInvalidDecl() && !Def->isInvalidDecl();
}

static inline Error RequireDefinition(const RecordDecl* RD);

// See TClingClassInfo::IsLoaded
bool IsComplete(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  if (!DRef)
    return INTEROP_RETURN(false);

  const auto* D = unwrap<Decl>(DRef);

  // A class is complete if RequireDefinition finds a valid definition: a
  // specialization, or a member class of one, is instantiated. Why one does
  // not instantiate is not printed; with clang-repl it is kept, and a later
  // SizeOf returns that InstantiationError, with Clang's diagnostics.
  if (const auto* RD = dyn_cast<RecordDecl>(D)) {
    if (LLVM_LIKELY(RD->isCompleteDefinition() && !RD->isInvalidDecl()))
      return INTEROP_RETURN(true);
    // The definition is looked up once: a forward declaration walks the
    // redeclarations to find none.
    const RecordDecl* Def = GetRecordDefinition(RD);
    // A class that is neither a specialization nor a member class of one
    // has nothing to instantiate: RequireDefinition only asks whether its
    // definition is valid, as this does without making an error.
    const auto* CXXRD = dyn_cast<CXXRecordDecl>(RD);
    if (!CXXRD || !(isa<ClassTemplateSpecializationDecl>(CXXRD) ||
                    CXXRD->getInstantiatedFromMemberClass()))
      return INTEROP_RETURN(Def && !Def->isInvalidDecl());
    if (Def && !RD->isInvalidDecl() && !Def->isInvalidDecl())
      return INTEROP_RETURN(true);
    return INTEROP_RETURN(!RequireDefinitionSlow(RD));
  }
  if (const auto* TD = dyn_cast<TagDecl>(D))
    return INTEROP_RETURN(TD->getDefinition() != nullptr);

  // Everything else is considered complete.
  return INTEROP_RETURN(true);
}

static Result<Decl*, Error> ForceDefinition(Decl* D) {
  if (auto* TD = dyn_cast<TagDecl>(D)) {
    // A valid class or enum that is its own definition, the common case, is
    // complete: it has nothing to instantiate and no error to keep.
    if (LLVM_LIKELY(TD->isCompleteDefinition() && !TD->isInvalidDecl()))
      return Result<Decl*, Error>(TD);
    // A specialization, or a member class of one, that does not compile says
    // why, also on a later call. Another class may be completed later, such
    // as by loading a library, so why it is not now is not kept.
    const auto* CXXRD = dyn_cast<CXXRecordDecl>(TD);
    if (CXXRD && (isa<ClassTemplateSpecializationDecl>(CXXRD) ||
                  CXXRD->getInstantiatedFromMemberClass())) {
      if (Error E = RequireDefinition(CXXRD))
        return E;
    } else if (!TD->getDefinition()) {
      clang::Sema& S = getSema();
      QualType QT = compat::GetTypeFromDecl(TD);
      compat::DiagnosticsEngineRAII DiagsRAII(S.getDiagnostics());
      compat::SynthesizingCodeRAII RAII(&getInterp());
      LLVMErrorCapture Capture(getInterpInfo());
      (void)S.isCompleteType(GetValidSLoc(S), QT);
      if (Capture.hasErrors())
        return Capture.takeCompileError();
    }
    if (TagDecl* Def = TD->getDefinition())
      return Def->isInvalidDecl()
                 ? Result<Decl*, Error>(UsageError::InvalidArgument)
                 : Result<Decl*, Error>(Def);
    return UsageError::Incomplete;
  }

  if (auto* FD = dyn_cast<FunctionDecl>(D)) {
    // Without a body in its template, there is nothing to instantiate: Sema
    // would report it, and make FD invalid for later calls.
    const FunctionDecl* Pattern = FD->getTemplateInstantiationPattern();
    if (!FD->getDefinition() && Pattern && Pattern->hasBody()) {
      compat::DiagnosticsEngineRAII DiagsRAII(getSema().getDiagnostics());
      if (Error E =
              InstantiateOnce(FD, [&] { InstantiateFunctionDefinition(D); }))
        return E;
    }
    if (FunctionDecl* Def = FD->getDefinition())
      return Result<Decl*, Error>(Def);
    return UsageError::Incomplete;
  }

  if (auto* VD = dyn_cast<VarDecl>(D)) {
    if (VarDecl* Def = VD->getDefinition())
      return Result<Decl*, Error>(Def);
    return UsageError::Incomplete;
  }

  return UsageError::InvalidArgument;
}

Result<DeclRef, Error> GetOrForceDefinition(DeclRef DRef) {
  INTEROP_TRACE(DRef);
  if (!DRef)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  Decl* D = unwrap<Decl>(DRef);
  // As in ForceDefinition, without a call: a valid class or enum that is its
  // own definition, the common case.
  if (const auto* TD = dyn_cast<TagDecl>(D);
      LLVM_LIKELY(TD && TD->isCompleteDefinition() && !TD->isInvalidDecl()))
    return INTEROP_RETURN(DRef);
  Result<Decl*, Error> Def = ForceDefinition(D);
  if (!Def)
    return INTEROP_RETURN(std::move(Def).error());
  return INTEROP_RETURN(DeclRef(*Def));
}

// The definition of D if D is a class, forced into the AST if only a
// declaration is loaded (e.g. an autoload-annotated forward declaration
// injected by a runtime ROOT dictionary, which hasDefinition() does not
// complete). const_cast: completing the definition mutates the AST, but the
// definition is logically a read-only property of the class. Taking a mutable
// DeclRef in the public API would make unqualified calls in downstream
// wrappers ambiguous via ADL.
static inline CXXRecordDecl* GetCXXRecordDefinition(const Decl* D) {
  const auto* RD = dyn_cast_or_null<CXXRecordDecl>(D);
  if (!RD)
    return nullptr;
  // A valid class that is its own definition, the common case, is what
  // ForceDefinition returns for it.
  if (LLVM_LIKELY(RD->isCompleteDefinition() && !RD->isInvalidDecl()))
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
    return const_cast<CXXRecordDecl*>(RD);
  return cast_or_null<CXXRecordDecl>(
      // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
      ForceDefinition(const_cast<CXXRecordDecl*>(RD)).value_or(nullptr));
}

/// Success if \p RD has a valid definition, after instantiating it if needed.
/// Inline for the common case, a valid class that \p RD itself defines.
static inline Error RequireDefinition(const RecordDecl* RD) {
  if (LLVM_LIKELY(RD->isCompleteDefinition() && !RD->isInvalidDecl()))
    return Error::success();
  return RequireDefinitionSlow(RD);
}

static Error RequireDefinitionSlow(const RecordDecl* RD) {
  if (HasValidDefinition(RD))
    return Error::success();
  const RecordDecl* Def = RD->getDefinition();
  // A specialization, or a member class of one, is instantiated. An
  // instantiation that failed is invalid; with clang-repl, InstantiateOnce
  // returns the InstantiationError it kept (cling instantiates again).
  const auto* CXXRD = dyn_cast<CXXRecordDecl>(RD);
  const bool Instantiated =
      CXXRD && (isa<ClassTemplateSpecializationDecl>(CXXRD) ||
                CXXRD->getInstantiatedFromMemberClass());
  if (Instantiated && (!Def || RD->isInvalidDecl())) {
    Sema& S = getSema();
    // Errors from Sema calls outside an input would fail the next one.
    compat::DiagnosticsEngineRAII DiagsRAII(S.getDiagnostics());
    compat::SynthesizingCodeRAII RAII(&getInterp());
    QualType QT = compat::GetTypeFromDecl(RD);
    // A template without a definition gives an incomplete class, below.
    if (Error E = InstantiateOnce(
            RD, [&] { (void)S.isCompleteType(GetValidSLoc(S), QT); }))
      return E;
    Def = RD->getDefinition();
  }
  if (!Def)
    return Error(UsageError::Incomplete);
  // Clang marks the definition invalid, not the declarations before it.
  if (Def->isInvalidDecl())
    return Error(UsageError::InvalidArgument);
  return Error::success();
}

LLVM_ATTRIBUTE_ALWAYS_INLINE static Result<size_t, Error>
SizeOfRecord(const RecordDecl* RD) {
  // A class that depends on template parameters, such as the pattern of a
  // class template, has no layout.
  if (RD->isDependentType())
    return UsageError::InvalidArgument;
  if (Error E = RequireDefinition(RD))
    return E;
  ASTContext& Context = RD->getASTContext();
  compat::SynthesizingCodeRAII RAII(&getInterp());
  const ASTRecordLayout& Layout =
      Context.getASTRecordLayout(RD->getDefinition());
  return static_cast<size_t>(Layout.getSize().getQuantity());
}

LLVM_ATTRIBUTE_ALWAYS_INLINE static Result<size_t, Error>
SizeOfImpl(ConstDeclRef DRef) {
  if (!DRef)
    return UsageError::InvalidArgument;
  const auto* RD = dyn_cast<RecordDecl>(unwrap<Decl>(DRef));
  if (!RD)
    return UsageError::InvalidArgument;
  return SizeOfRecord(RD);
}

Result<size_t, Error> SizeOf(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  return INTEROP_RETURN(SizeOfImpl(DRef));
}

bool IsBuiltin(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(false);
  QualType Ty = QualType::getFromOpaquePtr(TyRef.data);
  if (Ty->isBuiltinType() || Ty->isAnyComplexType())
    return INTEROP_RETURN(true);
  // Check for std::complex<T> specializations.
  if (const auto* RD = Ty->getAsCXXRecordDecl()) {
    if (const auto* CTSD = dyn_cast<ClassTemplateSpecializationDecl>(RD)) {
      IdentifierInfo* II = CTSD->getSpecializedTemplate()->getIdentifier();
      if (II && II->isStr("complex") &&
          CTSD->getDeclContext()->isStdNamespace())
        return INTEROP_RETURN(true);
    }
  }
  return INTEROP_RETURN(false);
}

bool IsTemplate(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<clang::Decl>(DRef);
  return INTEROP_RETURN(llvm::isa_and_nonnull<clang::TemplateDecl>(D));
}

bool IsTemplateSpecialization(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<clang::Decl>(DRef);
  return INTEROP_RETURN(
      llvm::isa_and_nonnull<clang::ClassTemplateSpecializationDecl>(D));
}

bool IsTypedefed(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<clang::Decl>(DRef);
  return INTEROP_RETURN(llvm::isa_and_nonnull<clang::TypedefNameDecl>(D));
}

bool IsAbstract(DeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* Def = GetCXXRecordDefinition(unwrap<clang::Decl>(DRef));
  return INTEROP_RETURN(Def && Def->isAbstract());
}

bool IsEnumScope(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<clang::Decl>(DRef);
  return INTEROP_RETURN(llvm::isa_and_nonnull<clang::EnumDecl>(D));
}

bool IsEnumConstant(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<clang::Decl>(DRef);
  return INTEROP_RETURN(llvm::isa_and_nonnull<clang::EnumConstantDecl>(D));
}

bool IsEnumType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(false);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(QT->isEnumeralType());
}

static bool isSmartPointer(const RecordType* RT) {
  auto IsUseCountPresent = [](const RecordDecl* Record) {
    ASTContext& C = Record->getASTContext();
    return !Record->lookup(&C.Idents.get("use_count")).empty();
  };
  auto IsOverloadedOperatorPresent = [](const RecordDecl* Record,
                                        OverloadedOperatorKind Op) {
    ASTContext& C = Record->getASTContext();
    DeclContextLookupResult Result =
        Record->lookup(C.DeclarationNames.getCXXOperatorName(Op));
    return !Result.empty();
  };

  const RecordDecl* Record = RT->getDecl();
  if (IsUseCountPresent(Record))
    return true;

  bool foundStarOperator = IsOverloadedOperatorPresent(Record, OO_Star);
  bool foundArrowOperator = IsOverloadedOperatorPresent(Record, OO_Arrow);
  if (foundStarOperator && foundArrowOperator)
    return true;

  const auto* CXXRecord = dyn_cast<CXXRecordDecl>(Record);
  if (!CXXRecord)
    return false;

  auto FindOverloadedOperators = [&](const CXXRecordDecl* Base) {
    // If we find use_count, we are done.
    if (IsUseCountPresent(Base))
      return false; // success.
    if (!foundStarOperator)
      foundStarOperator = IsOverloadedOperatorPresent(Base, OO_Star);
    if (!foundArrowOperator)
      foundArrowOperator = IsOverloadedOperatorPresent(Base, OO_Arrow);
    if (foundStarOperator && foundArrowOperator)
      return false; // success.
    return true;
  };

  return !CXXRecord->forallBases(FindOverloadedOperators);
}

bool IsSmartPtrType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(false);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  if (const RecordType* RT = QT->getAs<RecordType>()) {
    // Add quick checks for the std smart prts to cover most of the cases.
    std::string typeString = GetTypeAsString(TyRef);
    llvm::StringRef tsRef(typeString);
    if (tsRef.starts_with("std::unique_ptr") ||
        tsRef.starts_with("std::shared_ptr") ||
        tsRef.starts_with("std::weak_ptr"))
      return INTEROP_RETURN(true);
    return INTEROP_RETURN(isSmartPointer(RT));
  }
  return INTEROP_RETURN(false);
}

TypeRef GetIntegerTypeFromEnumScope(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<clang::Decl>(DRef);
  if (const auto* ED = llvm::dyn_cast_or_null<clang::EnumDecl>(D)) {
    return INTEROP_RETURN(ED->getIntegerType().getAsOpaquePtr());
  }

  return INTEROP_RETURN(nullptr);
}

TypeRef GetIntegerTypeFromEnumType(ConstTypeRef enum_type) {
  INTEROP_TRACE(enum_type);
  if (!enum_type)
    return INTEROP_RETURN(nullptr);

  QualType QT = QualType::getFromOpaquePtr(enum_type.data);
  if (const auto* ET = QT->getAs<EnumType>())
    return INTEROP_RETURN(ET->getDecl()->getIntegerType().getAsOpaquePtr());

  return INTEROP_RETURN(nullptr);
}

std::vector<DeclRef> GetEnumConstants(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<clang::Decl>(DRef);

  if (const auto* ED = llvm::dyn_cast_or_null<clang::EnumDecl>(D)) {
    std::vector<DeclRef> enum_constants;
    for (auto* ECD : ED->enumerators()) {
      enum_constants.push_back(ECD);
    }

    return INTEROP_RETURN(enum_constants);
  }

  return INTEROP_RETURN(std::vector<DeclRef>{});
}

TypeRef GetEnumConstantType(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  if (!DRef)
    return INTEROP_RETURN(nullptr);

  const auto* D = unwrap<clang::Decl>(DRef);
  if (const auto* ECD = llvm::dyn_cast<clang::EnumConstantDecl>(D))
    return INTEROP_RETURN(ECD->getType().getAsOpaquePtr());

  return INTEROP_RETURN(nullptr);
}

int64_t GetEnumConstantValue(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<clang::Decl>(DRef);
  if (const auto* ECD = llvm::dyn_cast_or_null<clang::EnumConstantDecl>(D)) {
    const llvm::APSInt& Val = ECD->getInitVal();
    if (Val.isRepresentableByInt64())
      return INTEROP_RETURN(Val.getExtValue());
    // Do not round-trip through a string and std::stoul: unsigned long is
    // 32 bit on LLP64/ILP32 and throws out_of_range for these values.
    return INTEROP_RETURN((int64_t)Val.getZExtValue());
  }
  return INTEROP_RETURN(0);
}

Result<size_t, Error> GetSizeOfType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  // Each QualType::operator-> is a call when LLVM has assertions.
  const clang::Type* Ty = QT.getTypePtr();
  // A built-in type, the common case, has a layout unless it is dependent or
  // a placeholder.
  if (!Ty->isBuiltinType() || Ty->isDependentType() ||
      Ty->isPlaceholderType()) {
    // A type that depends on template parameters, or that holds a
    // placeholder (auto, or a class template name) not deduced yet, has no
    // layout, nor has a placeholder of an expression, such as of an overload
    // set.
    if (Ty->isDependentType() || Ty->isUndeducedType() ||
        Ty->isPlaceholderType())
      return INTEROP_RETURN(UsageError::InvalidArgument);
    // A class, or a member class of one, or an array of either, is
    // instantiated first, with its errors: an array has a layout only if its
    // class has one.
    if (const auto* TT = Ty->getBaseElementTypeUnsafe()->getAs<TagType>())
      if (const auto* RD = dyn_cast<RecordDecl>(TT->getDecl())) {
        Result<size_t, Error> Size = SizeOfRecord(RD);
        if (!Size || !Ty->isArrayType())
          return INTEROP_RETURN(std::move(Size));
      }
  }

  auto TI = getASTContext().getTypeInfo(Ty);
  size_t TypeSize = TI.Width;
  // A function has no size, nor has void or an array of unknown bound, which
  // are incomplete (a class is above), nor an array of variable length, whose
  // size is known only at run time: Clang gives them 0, as it does an array
  // of 0 elements. Asked only then, off the path of the other types.
  if (LLVM_UNLIKELY(!TypeSize)) {
    if (Ty->isFunctionType() || Ty->isVariablyModifiedType())
      return INTEROP_RETURN(UsageError::InvalidArgument);
    if (Ty->isVoidType() || Ty->isIncompleteArrayType())
      return INTEROP_RETURN(UsageError::Incomplete);
  }
  return INTEROP_RETURN(TypeSize / 8);
}

bool IsVariable(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<clang::Decl>(DRef);
  return INTEROP_RETURN(llvm::isa_and_nonnull<clang::VarDecl>(D));
}

std::string GetName(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<clang::NamedDecl>(DRef);

  if (llvm::isa_and_nonnull<TranslationUnitDecl>(D)) {
    return INTEROP_RETURN("");
  }

  if (const auto* ND = llvm::dyn_cast_or_null<NamedDecl>(D)) {
    return INTEROP_RETURN(ND->getNameAsString());
  }

  return INTEROP_RETURN("<unnamed>");
}

static std::string GetCompleteNameImpl(ConstDeclRef DRef, bool qualified) {
  auto& C = getSema().getASTContext();
  const auto* D = unwrap<Decl>(DRef);

  if (const auto* ND = llvm::dyn_cast_or_null<NamedDecl>(D)) {
    PrintingPolicy Policy = C.getPrintingPolicy();
    Policy.SuppressUnwrittenScope = true;
    if (qualified) {
      Policy.FullyQualifiedName = true;
      Policy.Suppress_Elab = true;
    } else {
      Policy.SuppressScope = true;
      compat::SuppressAnonymousTagLocations(Policy);
      Policy.SuppressTemplateArgsInCXXConstructors = false;
      Policy.SuppressDefaultTemplateArgs = false;
      Policy.AlwaysIncludeTypeForTemplateArgument = true;
    }

    if (const auto* TD = llvm::dyn_cast<TagDecl>(ND)) {
      std::string type_name;
      QualType QT = compat::GetTypeFromDecl(TD);
      QT.getAsStringInternal(type_name, Policy);
      return type_name;
    }
    if (const auto* FD = llvm::dyn_cast<FunctionDecl>(ND)) {
      std::string func_name;
      llvm::raw_string_ostream name_stream(func_name);
      FD->getNameForDiagnostic(name_stream, Policy, qualified);
      name_stream.flush();
      return func_name;
    }

    return qualified ? ND->getQualifiedNameAsString() : ND->getNameAsString();
  }

  if (llvm::isa_and_nonnull<TranslationUnitDecl>(D)) {
    return "";
  }

  return "<unnamed>";
}

std::string GetCompleteName(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  return INTEROP_RETURN(GetCompleteNameImpl(DRef, /*qualified=*/false));
}

std::string GetQualifiedName(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<Decl>(DRef);
  if (const auto* ND = llvm::dyn_cast_or_null<NamedDecl>(D)) {
    return INTEROP_RETURN(ND->getQualifiedNameAsString());
  }

  if (llvm::isa_and_nonnull<TranslationUnitDecl>(D)) {
    return INTEROP_RETURN("");
  }

  return INTEROP_RETURN("<unnamed>");
}

std::string GetQualifiedCompleteName(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  return INTEROP_RETURN(GetCompleteNameImpl(DRef, /*qualified=*/true));
}

std::string GetDoxygenComment(ConstDeclRef DRef, bool strip_comment_markers) {
  INTEROP_TRACE(DRef, strip_comment_markers);
  const auto* D = unwrap<Decl>(DRef);
  if (!D)
    return INTEROP_RETURN("");

  D = D->getCanonicalDecl();
  ASTContext& C = D->getASTContext();

  const RawComment* RC = C.getRawCommentForAnyRedecl(D);
  if (!RC)
    return INTEROP_RETURN("");

  (void)C.getCommentForDecl(D, /*PP=*/nullptr);

  const SourceManager& SM = C.getSourceManager();

  if (!strip_comment_markers)
    return INTEROP_RETURN(RC->getRawText(SM).str());

  return INTEROP_RETURN(RC->getFormattedText(SM, C.getDiagnostics()));
}

std::vector<DeclRef> GetUsingNamespaces(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<clang::Decl>(DRef);

  if (const auto* DC = llvm::dyn_cast_or_null<clang::DeclContext>(D)) {
    std::vector<DeclRef> namespaces;
    for (auto UD : DC->using_directives()) {
      namespaces.push_back(UD->getNominatedNamespace());
    }
    return INTEROP_RETURN(namespaces);
  }

  return INTEROP_RETURN(std::vector<DeclRef>{});
}

DeclRef GetGlobalScope() {
  INTEROP_TRACE();
  return INTEROP_RETURN(
      getSema().getASTContext().getTranslationUnitDecl()->getFirstDecl());
}

static Decl* GetScopeFromType(QualType QT) {
  if (auto* Type = QT.getCanonicalType().getTypePtrOrNull()) {
    Type = Type->getPointeeOrArrayElementType();
    Type = Type->getUnqualifiedDesugaredType();
    // getDecl() and getAsCXXRecordDecl() walk the redecl chain, which may
    // deserialize it.
    compat::SynthesizingCodeRAII RAII(&getInterp());
    if (auto* ET = llvm::dyn_cast<EnumType>(Type))
      return ET->getDecl();
    CXXRecordDecl* CXXRD = Type->getAsCXXRecordDecl();
    if (CXXRD)
      return CXXRD->getCanonicalDecl();
  }
  return 0;
}

DeclRef GetScopeFromType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(nullptr);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(GetScopeFromType(QT));
}

static const clang::Decl* GetUnderlyingScopeImpl(const clang::Decl* D) {
  if (const auto* TND = dyn_cast_or_null<TypedefNameDecl>(D)) {
    if (auto* Scope = GetScopeFromType(TND->getUnderlyingType()))
      D = Scope;
  } else if (const auto* USS = dyn_cast_or_null<UsingShadowDecl>(D)) {
    if (const auto* Scope = USS->getTargetDecl())
      D = Scope;
  }

  return D->getCanonicalDecl();
}

// If D is a UsingShadowDecl whose target is a function-like decl,
// return that target; otherwise return D unchanged. The using-shadow
// is the only carrier of the "effective access" introduced into the
// derived class, so callers that need access info should consult D
// before unwrapping. DeclT is Decl or const Decl.
template <typename DeclT> static DeclT* UnwrapUsingShadowToFunction(DeclT* D) {
  if (const auto* USD = dyn_cast_or_null<UsingShadowDecl>(D))
    if (auto* Target = USD->getTargetDecl())
      if (isa<FunctionDecl, FunctionTemplateDecl>(Target))
        return Target;
  return D;
}

// Resolves the FunctionDecl a decl names, looking through a using-shadow and
// a template pattern. Null when the decl does not name a function.
static const clang::FunctionDecl* UnwrapToFunctionDecl(const clang::Decl* D) {
  D = UnwrapUsingShadowToFunction(D);
  if (const auto* FTD = dyn_cast_or_null<FunctionTemplateDecl>(D))
    D = FTD->getTemplatedDecl();
  return dyn_cast_or_null<FunctionDecl>(D);
}

DeclRef GetUnderlyingScope(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  if (!DRef)
    return INTEROP_RETURN(nullptr);
  // Strip const at the API boundary: GetUnderlyingScope is a CONST
  // operation but returns a mutable DRef (callers may use the result
  // for further operations).
  return INTEROP_RETURN(const_cast<clang::Decl*>(
      GetUnderlyingScopeImpl(unwrap<clang::Decl>(DRef))));
}

DeclRef GetTemplatedDecl(DeclRef DRef) {
  INTEROP_TRACE(DRef);
  auto* D = unwrap<clang::Decl>(DRef);
  if (auto* CTSD =
          llvm::dyn_cast_or_null<clang::ClassTemplateSpecializationDecl>(D))
    return INTEROP_RETURN(
        CTSD->getSpecializedTemplate()->getTemplatedDecl()->getCanonicalDecl());
  if (auto* CTD = llvm::dyn_cast_or_null<clang::ClassTemplateDecl>(D))
    return INTEROP_RETURN(CTD->getTemplatedDecl()->getCanonicalDecl());
  if (auto* FTD = llvm::dyn_cast_or_null<clang::FunctionTemplateDecl>(D))
    return INTEROP_RETURN(FTD->getTemplatedDecl()->getCanonicalDecl());
  return INTEROP_RETURN(DRef);
}

static Result<DeclRef> GetNamedImpl(const std::string& name,
                                    ConstDeclRef parent);

static Result<DeclRef> GetScopeImpl(const std::string& name,
                                    ConstDeclRef parent) {
  // FIXME: GetScope should be replaced by a general purpose lookup
  // and filter function. The function should be like GetNamed but
  // also take in a filter parameter which determines which results
  // to pass back
  if (name == "")
    return DeclRef(
        getSema().getASTContext().getTranslationUnitDecl()->getFirstDecl());

  Result<DeclRef> Named = GetNamedImpl(name, parent);
  if (!Named)
    return Named;
  auto* ND = unwrap<NamedDecl>(*Named);
  if (llvm::isa<NamespaceDecl>(ND) || llvm::isa<RecordDecl>(ND) ||
      llvm::isa<ClassTemplateDecl>(ND) || llvm::isa<TypedefNameDecl>(ND) ||
      llvm::isa<TypeAliasTemplateDecl>(ND) || llvm::isa<TypeAliasDecl>(ND))
    return Named; // Canonical, as GetNamed's.

  return LookupError::WrongKind;
}

Result<DeclRef> GetScope(const std::string& name, ConstDeclRef parent) {
  INTEROP_TRACE(name, parent);
  return INTEROP_RETURN(GetScopeImpl(name, parent));
}

Result<DeclRef> GetScopeFromCompleteName(const std::string& name) {
  INTEROP_TRACE(name);
  if (name.empty() || name == "::")
    return INTEROP_RETURN(GetScopeImpl("", nullptr));
  std::string delim = "::";
  size_t start = 0;
  size_t end = name.find(delim);
  DeclRef curr_scope = nullptr;
  while (true) {
    std::string part = name.substr(start, end - start);
    // GetScope("") is the global scope, which only a leading "::" names.
    if (part.empty() && start != 0)
      return INTEROP_RETURN(LookupError::NotFound);
    Result<DeclRef> Scope = GetScopeImpl(part, curr_scope);
    // GetScope fails for a missing part: stop there.
    if (!Scope || end == std::string::npos)
      // INTEROP_RETURN takes a named Result by rvalue.
      // NOLINTNEXTLINE(performance-move-const-arg)
      return INTEROP_RETURN(std::move(Scope));
    curr_scope = *Scope;
    start = end + delim.length();
    end = name.find(delim, start);
  }
}

// Sema::CurScope is private, but we need to reseat it briefly to drive
// Sema::LookupName at a synthesized point inside `Within`. The
// ALLOW_ACCESS/ACCESS pair from Sins.h gets us there without patching
// clang.
ALLOW_ACCESS(clang::Sema, CurScope, clang::Scope*);

namespace {
// Mirror DC's enclosing namespace nesting as a chain of clang::Scope*
// rooted at S.TUScope, each Scope's entity set to the matching
// DeclContext. Sema::CppLookupName walks this chain via getParent() and
// reads using-directives off each entity's NamespaceDecl, so this is
// enough to make unqualified lookup honour `using namespace ...;`
// declared inside DC.
clang::Scope* BuildSyntheticScopeChain(clang::Sema& S, clang::DeclContext* DC) {
  if (!DC || DC->isTranslationUnit())
    return S.TUScope;
  auto* Parent = BuildSyntheticScopeChain(S, DC->getParent());
  auto* Mine = new clang::Scope(Parent, clang::Scope::DeclScope, S.Diags);
  Mine->setEntity(DC);
  return Mine;
}

// RAII: build a synthetic DRef chain for `Within`, install it as
// Sema::CurScope, restore + delete on destruction. CppLookupName is
// read-only on Scope/Sema state (only getParent/getEntity/
// getLookupEntity/isDeclScope reads, plus a stack-local
// UnqualUsingDirectiveSet); freeing the synthetic scopes is the
// entire teardown — no ActOnPopScope needed because we never pushed
// any decl onto these scopes.
class SyntheticScopeChain {
public:
  SyntheticScopeChain(clang::Sema& Sema, clang::DeclContext* Within)
      : S(Sema), Innermost(BuildSyntheticScopeChain(Sema, Within)),
        Saved(ACCESS(Sema, CurScope)) {
    ACCESS(S, CurScope) = Innermost;
  }
  ~SyntheticScopeChain() {
    ACCESS(S, CurScope) = Saved;
    while (Innermost && Innermost != S.TUScope) {
      auto* Next = Innermost->getParent();
      delete Innermost;
      Innermost = Next;
    }
  }
  SyntheticScopeChain(const SyntheticScopeChain&) = delete;
  SyntheticScopeChain& operator=(const SyntheticScopeChain&) = delete;

  clang::Scope* get() const { return Innermost; }

private:
  clang::Sema& S;
  clang::Scope* Innermost;
  clang::Scope* Saved;
};

// Unqualified lookup of `Name` from a synthesized point inside `Within`
// ([basic.lookup.unqual]). Unlike the qualified lookup in GetNamed, it
// also searches the scopes enclosing Within and the using-directives
// reachable from them.
clang::NamedDecl* LookupUnqualified(clang::Sema& S,
                                    const clang::DeclarationName& Name,
                                    clang::DeclContext* Within) {
  SyntheticScopeChain Chain(S, Within);
  // NotForRedeclaration: ForVisibleRedeclaration causes Sema::CppLookupName
  // to return as soon as the innermost namespace doesn't directly contain
  // the name (SemaLookup.cpp:1545), which prevents using-directives from
  // an enclosing common-ancestor namespace from firing. We're doing
  // ordinary name lookup, not collecting redeclarations.
  clang::LookupResult R(S, Name, clang::SourceLocation(),
                        clang::Sema::LookupOrdinaryName,
                        RedeclarationKind::NotForRedeclaration);
  R.suppressDiagnostics();
  S.LookupName(R, Chain.get());
  // Match LookupResult2Decl from CppInterOpInterpreter.h (clang-repl-only
  // header, not included in CPPINTEROP_USE_CLING builds). Empty -> null;
  // single -> found decl; multi -> (D*)-1 sentinel, which IsVisibleName
  // still counts as visible.
  if (R.empty())
    return nullptr;
  R.resolveKind();
  if (R.isSingleResult())
    return llvm::dyn_cast<clang::NamedDecl>(R.getFoundDecl());
  return (clang::NamedDecl*)-1;
}
} // namespace

/// Sets \p Within to the scope that \p parent names, or to null for the
/// global scope. False for a parent that is not a scope, such as a
/// variable: searching the global scope instead would find what the caller
/// did not ask for.
static bool LookupScopeOf(ConstDeclRef parent, clang::DeclContext*& Within) {
  Within = nullptr;
  if (!parent)
    return true;
  // The lookups build their tables lazily, logically const.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
  auto* D = const_cast<clang::Decl*>(
      GetUnderlyingScopeImpl(unwrap<clang::Decl>(parent)));
  Within = llvm::dyn_cast<clang::DeclContext>(D);
  return Within != nullptr;
}

/// Why \p RD, which has no valid definition after GetCXXRecordDefinition,
/// cannot be looked into: its definition is invalid, or it has none.
static UsageError NoValidDefinition(const CXXRecordDecl* RD) {
  return RD->getDefinition() ? UsageError::InvalidArgument
                             : UsageError::Incomplete;
}

/// GetNamed of \p name, not empty, in \p Within, the global scope if null.
static Result<DeclRef> GetNamedIn(const std::string& name,
                                  clang::DeclContext* Within) {
  assert(!name.empty() && "the callers refuse an empty name first");
  const auto Found = [](NamedDecl* ND) {
    return Result<DeclRef>(ND->getCanonicalDecl());
  };
  // FIXME: Outside a class with a definition or a namespace, such as at
  // global scope (also given as a handle), the lookups below do not tell an
  // ambiguous name from a set of functions: any name with several
  // declarations is Overloaded.
  const auto NotSingle = [](NamedDecl* ND) {
    return Result<DeclRef>(ND ? LookupError::Overloaded
                              : LookupError::NotFound);
  };
  compat::SynthesizingCodeRAII RAII(&getInterp());
  if (Within)
    Within->getPrimaryContext()->buildLookup();

  // Fast path: redeclaration-style qualified lookup, which resolves every
  // name declared in `Within` itself. Lookup::Named falls back to
  // LookupName(R, TUScope) when Within is null, so TU-level
  // using-directives are already handled there.
  auto* ND = CppInternal::utils::Lookup::Named(&getSema(), name, Within);
  if (ND && ND != (clang::NamedDecl*)-1)
    return Found(ND);

  // Redeclaration-style lookup stops at `Within` itself. Qualified name
  // lookup also searches the bases of a class ([class.qual]) and the
  // namespaces nominated by the using-directives of a namespace
  // ([namespace.qual]). Retry accordingly. The scopes enclosing `Within`
  // are not searched: N::x must not find a global x.
  //
  // The retry also runs when the fast path found several declarations.
  // Unlike qualified lookup, it finds hidden friends, so a function with
  // a hidden friend of the same name looks like an overload set to it.
  if (Within) {
    clang::DeclContext* LookupCtx = nullptr;
    if (auto* RD = llvm::dyn_cast<clang::CXXRecordDecl>(Within)) {
      LookupCtx = GetCXXRecordDefinition(RD);
      // A class without a valid definition has no members to look up.
      if (!LookupCtx)
        return NoValidDefinition(RD);
    } else if (llvm::isa<clang::NamespaceDecl>(Within)) {
      LookupCtx = Within->getPrimaryContext();
    }
    if (!LookupCtx)
      return NotSingle(ND);
    auto& S = getSema();
    clang::DeclarationName DName = &S.Context.Idents.get(name);
    clang::LookupResult R(S, DName, clang::SourceLocation(),
                          clang::Sema::LookupOrdinaryName,
                          RedeclarationKind::NotForRedeclaration);
    R.suppressDiagnostics();
    S.LookupQualifiedName(R, LookupCtx);
    if (R.empty())
      return LookupError::NotFound;
    R.resolveKind();
    if (R.isAmbiguous())
      return LookupError::Ambiguous;
    if (!R.isSingleResult())
      return LookupError::Overloaded;
    return Found(R.getFoundDecl());
  }

  return NotSingle(ND);
}

static Result<DeclRef> GetNamedImpl(const std::string& name,
                                    ConstDeclRef parent) {
  // Lookup finds nothing by an empty name: do not complete the parent.
  if (name.empty())
    return Result<DeclRef>(LookupError::NotFound);
  clang::DeclContext* Within;
  if (!LookupScopeOf(parent, Within))
    return Result<DeclRef>(UsageError::InvalidArgument);
  return GetNamedIn(name, Within);
}

Result<DeclRef> GetNamed(const std::string& name,
                         ConstDeclRef parent /*= nullptr*/) {
  INTEROP_TRACE(name, parent);
  return INTEROP_RETURN(GetNamedImpl(name, parent));
}

bool IsVisibleName(const std::string& name, ConstDeclRef parent /*= nullptr*/) {
  INTEROP_TRACE(name, parent);
  // Lookup finds nothing by an empty name: do not complete the parent.
  if (name.empty())
    return INTEROP_RETURN(false);
  clang::DeclContext* Within;
  // Nothing is visible from a parent that is not a scope.
  if (!LookupScopeOf(parent, Within))
    return INTEROP_RETURN(false);
  // Lookup in a class or an enumeration needs its definition. Complete
  // the class, instantiating it if needed, as GetNamed does. Why one has
  // no valid definition is not reported: nothing is visible from it.
  if (auto* TD = llvm::dyn_cast_or_null<clang::TagDecl>(Within)) {
    Within = llvm::dyn_cast_or_null<clang::DeclContext>(
        ForceDefinition(TD).value_or(nullptr));
    if (!Within)
      return INTEROP_RETURN(false);
  }
  compat::SynthesizingCodeRAII RAII(&getInterp());
  if (Within)
    Within->getPrimaryContext()->buildLookup();

  // LookupUnqualified returns the (D*)-1 sentinel for overload sets and
  // ambiguous results, which still means the name exists.
  clang::DeclarationName DName = &getSema().Context.Idents.get(name);
  return INTEROP_RETURN(LookupUnqualified(getSema(), DName, Within) != nullptr);
}

DeclRef GetParentScope(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  // const_cast: the returned DeclRef is a mutable DRef, so the caller may
  // mutate the AST. Walking parents is logically const, but the return TyRef
  // is the mutable DRef.
  auto* D = const_cast<Decl*>(unwrap<clang::Decl>(DRef));

  if (!D || llvm::isa<TranslationUnitDecl>(D)) {
    return INTEROP_RETURN(nullptr);
  }
  // For a method handle that is a using-shadow, the parent must be the
  // target's declaring class, not the class holding the using-declaration:
  // callers (e.g. CPyCppyy) use it to adjust `this` to the declaring base's
  // subobject, and the wrapper calls the target through that base type.
  D = UnwrapUsingShadowToFunction(D);
  auto* ParentDC = D->getDeclContext();

  // A linkage spec (`extern "C++" { ... }`) or C++20 `export` block is not a
  // scope, skip to the enclosing scope. E.g. on Windows the canonical
  // declaration of namespace std comes from an `extern "C++"` block in the
  // MSVC CRT headers, which would otherwise become an "<unnamed>" parent of
  // std.
  while (ParentDC && (llvm::isa<LinkageSpecDecl>(ParentDC) ||
                      llvm::isa<ExportDecl>(ParentDC)))
    ParentDC = ParentDC->getParent();

  if (!ParentDC)
    return INTEROP_RETURN(nullptr);

  auto* P = clang::Decl::castFromDeclContext(ParentDC)->getCanonicalDecl();

  if (auto* TU = llvm::dyn_cast_or_null<TranslationUnitDecl>(P))
    return INTEROP_RETURN(TU->getFirstDecl());

  return INTEROP_RETURN(P);
}

size_t GetNumBases(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  if (!DRef)
    return INTEROP_RETURN(0);
  const auto* D = unwrap<Decl>(DRef);
  if (!isa<CXXRecordDecl>(D))
    return INTEROP_RETURN(0);

  // getNumBases() may deserialize the redecl chain. GetCXXRecordDefinition
  // instantiates a specialization; with clang-repl, why one does not
  // instantiate is kept, as for IsComplete.
  compat::SynthesizingCodeRAII RAII(&getInterp());
  const auto* Def = GetCXXRecordDefinition(D);
  return INTEROP_RETURN(Def ? Def->getNumBases() : 0);
}

Result<DeclRef> GetBaseClass(ConstDeclRef DRef, size_t ibase) {
  INTEROP_TRACE(DRef, ibase);
  if (!DRef)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  const auto* D = unwrap<Decl>(DRef);
  if (!isa<CXXRecordDecl>(D))
    return INTEROP_RETURN(UsageError::InvalidArgument);
  compat::SynthesizingCodeRAII RAII(&getInterp());
  const auto* CXXRD = GetCXXRecordDefinition(D);
  if (!CXXRD)
    return INTEROP_RETURN(NoValidDefinition(cast<CXXRecordDecl>(D)));
  if (CXXRD->getNumBases() <= ibase)
    return INTEROP_RETURN(UsageError::InvalidArgument);

  auto TyRef = (CXXRD->bases_begin() + ibase)->getType();
  if (const auto* RT = TyRef->getAs<RecordType>())
    return INTEROP_RETURN(Result<DeclRef>(RT->getDecl()->getCanonicalDecl()));
  // A dependent base, such as T, is a class only in an instantiation.
  return INTEROP_RETURN(LookupError::WrongKind);
}

// Paths to a base that also find ambiguities. GCC's -Wmaybe-uninitialized
// false-positives on its construction only under ASan:
// -fsanitize=address keeps the SmallDenseMap's union storage live across
// poison/unpoison calls and blocks the SROA pass that normally folds away
// the LargeRep read on the Small==true branch. The load survives into the
// IR the uninit pass sees, and it can no longer prove the `Small` guard.
// Clang's analyzer does not false-positive here; plain-O2 GCC does not
// either. Narrow the suppression to GCC + ASan.
#if defined(__GNUC__) && !defined(__clang__) && defined(__SANITIZE_ADDRESS__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
static CXXBasePaths MakeBasePaths() {
  return CXXBasePaths(/*FindAmbiguities=*/true, /*RecordPaths=*/true,
                      /*DetectVirtual=*/false);
}
#if defined(__GNUC__) && !defined(__clang__) && defined(__SANITIZE_ADDRESS__)
#pragma GCC diagnostic pop
#endif

static bool IsDerivedFromImpl(const CXXRecordDecl* Derived,
                              const CXXRecordDecl* Base);

// FIXME: Consider dropping this interface as it seems the same as
// IsTypeDerivedFrom.
bool IsSubclass(ConstDeclRef derived, ConstDeclRef base,
                bool check_access /*=false*/) {
  INTEROP_TRACE(derived, base, check_access);
  if (!derived || !base)
    return INTEROP_RETURN(false);
  const auto* Derived = dyn_cast<CXXRecordDecl>(unwrap<clang::Decl>(derived));
  // The same handle, the common case of a conversion that changes nothing:
  // a class is a subclass of itself.
  if (derived == base && Derived)
    return INTEROP_RETURN(true);
  const auto* Base = dyn_cast<CXXRecordDecl>(unwrap<clang::Decl>(base));
  // A typedef of a class, which a binding may hold, names the class, as does
  // a using-declaration of one.
  const auto ClassOf = [](ConstDeclRef DRef) {
    return dyn_cast<CXXRecordDecl>(
        GetUnderlyingScopeImpl(unwrap<clang::Decl>(DRef)));
  };
  if (!Derived)
    Derived = ClassOf(derived);
  if (!Base)
    Base = ClassOf(base);
  if (!Derived || !Base)
    return INTEROP_RETURN(false);
  // Another declaration of the same class.
  if (Derived->getCanonicalDecl() == Base->getCanonicalDecl())
    return INTEROP_RETURN(true);
  if (check_access) {
    // Outside the class and its friends a derived-to-base conversion needs a
    // public path, and one base subobject [conv.ptr]p3. Of several paths to
    // the base the most accessible counts.
    auto& S = getSema();
    CXXBasePaths Paths = MakeBasePaths();
    compat::SynthesizingCodeRAII RAII(&getInterp());
    QualType BaseTy = QualType::getFromOpaquePtr(GetTypeFromScope(Base).data);
    if (!S.IsDerivedFrom(
            GetValidSLoc(S),
            QualType::getFromOpaquePtr(GetTypeFromScope(Derived).data), BaseTy,
            Paths) ||
        Paths.isAmbiguous(S.getASTContext().getCanonicalType(BaseTy)))
      return INTEROP_RETURN(false);
    return INTEROP_RETURN(llvm::any_of(Paths, [](const CXXBasePath& Path) {
      return Path.Access == AS_public;
    }));
  }
  return INTEROP_RETURN(IsDerivedFromImpl(Derived, Base));
}

// Copied from VTableBuilder.cpp
// This is an internal helper function for the CppInterOp library (as evident
// by the 'static' declaration), while the similar GetBaseClassOffset()
// function below is exposed to library users.
static int64_t ComputeBaseOffset(ASTContext& Context,
                                 const CXXRecordDecl* DerivedRD,
                                 const CXXBasePath& Path, const void* address) {
  CharUnits NonVirtualOffset = CharUnits::Zero();

  unsigned NonVirtualStart = 0;
  const CXXRecordDecl* VirtualBase = nullptr;

  // First, look for the virtual base class.
  for (int I = Path.size(), E = 0; I != E; --I) {
    const CXXBasePathElement& Element = Path[I - 1];

    if (Element.Base->isVirtual()) {
      NonVirtualStart = I;
      QualType VBaseType = Element.Base->getType();
      VirtualBase = VBaseType->getAsCXXRecordDecl();
      break;
    }
  }

  // Now compute the non-virtual offset.
  for (unsigned I = NonVirtualStart, E = Path.size(); I != E; ++I) {
    const CXXBasePathElement& Element = Path[I];

    // Check the base class offset.
    const ASTRecordLayout& Layout = Context.getASTRecordLayout(Element.Class);

    const CXXRecordDecl* Base = Element.Base->getType()->getAsCXXRecordDecl();

    NonVirtualOffset += Layout.getBaseClassOffset(Base);
  }

  // FIXME: This should probably use CharUnits or something. Maybe we should
  // even change the base offsets in ASTRecordLayout to be specified in
  // CharUnits.
  // return BaseOffset(DerivedRD, VirtuaBose, aBlnVirtualOffset);
  if (VirtualBase) {
    CharUnits VirtualOffset;

    if (address) {
      const char* Object = static_cast<const char*>(address);
      if (Context.getTargetInfo().getCXXABI().isMicrosoft()) {
        const ASTRecordLayout& Layout = Context.getASTRecordLayout(DerivedRD);
        CharUnits VBPtrOffset = Layout.getVBPtrOffset();
        auto& VTContext =
            *cast<MicrosoftVTableContext>(Context.getVTableContext());
        unsigned VBTableIndex =
            VTContext.getVBTableIndex(DerivedRD, VirtualBase);
        const char* VBTable = nullptr;
        std::memcpy(static_cast<void*>(&VBTable),
                    Object + VBPtrOffset.getQuantity(), sizeof(VBTable));
        int32_t Offset = 0;
        std::memcpy(&Offset, VBTable + (VBTableIndex * sizeof(Offset)),
                    sizeof(Offset));

        // Microsoft vbtable entries are relative to the vbptr, not the object.
        VirtualOffset = VBPtrOffset + CharUnits::fromQuantity(Offset);
      } else {
        auto& VTContext =
            *cast<ItaniumVTableContext>(Context.getVTableContext());
        CharUnits VBaseOffsetOffset =
            VTContext.getVirtualBaseOffsetOffset(DerivedRD, VirtualBase);
        const char* VTable = nullptr;
        std::memcpy(static_cast<void*>(&VTable), Object, sizeof(VTable));

        // Itanium virtual base offsets are relative to this subobject. The
        // slot is relative to the vtable address point and can follow vcall
        // offsets, so obtain it from the vtable context.
        ptrdiff_t Offset = 0;
        std::memcpy(&Offset, VTable + VBaseOffsetOffset.getQuantity(),
                    sizeof(Offset));
        VirtualOffset = CharUnits::fromQuantity(Offset);
      }
    } else {
      const ASTRecordLayout& Layout = Context.getASTRecordLayout(DerivedRD);
      VirtualOffset = Layout.getVBaseClassOffset(VirtualBase);
    }

    return (NonVirtualOffset + VirtualOffset).getQuantity();
  }
  return NonVirtualOffset.getQuantity();
}

/// The offset of \p BCXXRD in \p DCXXRD, another class. Out of line, with
/// the paths that it keeps on its stack, so that GetBaseClassOffset of the
/// same class takes none of that.
LLVM_ATTRIBUTE_NOINLINE static Result<int64_t, Error>
BaseClassOffset(const CXXRecordDecl* DCXXRD, const CXXRecordDecl* BCXXRD,
                const void* address) {
  // A class that depends on template parameters has no layout.
  if (DCXXRD->isDependentContext())
    return UsageError::InvalidArgument;
  if (Error E = RequireDefinition(DCXXRD))
    return std::move(E);
  compat::SynthesizingCodeRAII RAII(&getInterp());
  CXXBasePaths Paths = MakeBasePaths();
  // Not a base: there is no path to take the offset of.
  if (!DCXXRD->isDerivedFrom(BCXXRD, Paths))
    return UsageError::InvalidArgument;
  // Several subobjects of that base, as in a diamond without virtual bases:
  // there is no single offset.
  ASTContext& Ctx = getSema().getASTContext();
  // getCanonicalType(QualType) is static only from LLVM 22.
  // NOLINTNEXTLINE(readability-static-accessed-through-instance)
  if (Paths.isAmbiguous(Ctx.getCanonicalType(compat::GetTypeFromDecl(BCXXRD))))
    return LookupError::Ambiguous;

  // FIXME: We might want to cache these requests as they seem expensive.
  return ComputeBaseOffset(Ctx, DCXXRD, Paths.front(), address);
}

Result<int64_t, Error> GetBaseClassOffset(ConstDeclRef derived,
                                          ConstDeclRef base,
                                          const void* address) {
  INTEROP_TRACE(derived, base, address);
  if (!derived || !base)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  const auto* DCXXRD = dyn_cast<CXXRecordDecl>(unwrap<Decl>(derived));
  // The same class, at offset 0 also if it depends on template parameters:
  // the same handle, the common case, asks no more of the other handle.
  if (derived == base && DCXXRD)
    return INTEROP_RETURN(int64_t{0});
  const auto* BCXXRD = dyn_cast<CXXRecordDecl>(unwrap<Decl>(base));
  if (!DCXXRD || !BCXXRD)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  // Another of its declarations.
  if (DCXXRD->getCanonicalDecl() == BCXXRD->getCanonicalDecl())
    return INTEROP_RETURN(int64_t{0});
  return INTEROP_RETURN(BaseClassOffset(DCXXRD, BCXXRD, address));
}

template <typename DeclType, typename HandleType>
static void GetClassDecls(ConstDeclRef DRef, std::vector<HandleType>& methods) {
  if (!DRef)
    return;

  // Unwrap to mutable: ForceDeclarationOfImplicitMembers is a lazy-init
  // operation on the AST, logically const for the caller.
  Decl* D = const_cast<Decl*>(unwrap<clang::Decl>(DRef));

  if (auto* TD = dyn_cast<TypedefNameDecl>(D)) {
    DeclRef Scope = GetScopeFromType(TD->getUnderlyingType());
    D = unwrap<clang::Decl>(Scope);
  }

  if (!D || !isa<CXXRecordDecl>(D))
    return;

  compat::SynthesizingCodeRAII RAII(&getInterp());
  // The definition, completed as by the other class queries. A
  // specialization, or a member class of one, that does not instantiate has
  // none; with clang-repl, why is kept, as for IsComplete.
  CXXRecordDecl* CXXRD = GetCXXRecordDefinition(D);
  if (!CXXRD)
    return;
  getSema().ForceDeclarationOfImplicitMembers(CXXRD);
  for (Decl* DI : CXXRD->decls()) {
    if (auto* MD = dyn_cast<DeclType>(DI))
      methods.push_back(MD);
    else if (auto* USD = dyn_cast<UsingShadowDecl>(DI)) {
      auto* MD = dyn_cast<DeclType>(USD->getTargetDecl());
      if (!MD)
        continue;

      auto* CUSD = dyn_cast<ConstructorUsingShadowDecl>(DI);
      if (!CUSD) {
        // Push the using-shadow rather than the target so that the
        // effective access (USD->getAccess()) reachable from the
        // introducing class is preserved for downstream consumers.
        methods.push_back(USD);
        continue;
      }

      auto* CXXCD = dyn_cast_or_null<CXXConstructorDecl>(CUSD->getTargetDecl());
      if (!CXXCD) {
        methods.push_back(MD);
        continue;
      }
      if (CXXCD->isDeleted())
        continue;
      // The derived class declares its own default constructor whenever it
      // inherits one, and inherited copy and move constructors are never
      // candidates ([over.match.funcs]). Base(int = 0) and Base(...) stay.
      if ((CXXCD->getNumParams() == 0 && !CXXCD->isVariadic()) ||
          CXXCD->isCopyOrMoveConstructor())
        continue;

      // Result is appended to the decls, i.e. CXXRD, iterator
      // non-shadowed decl will be push_back later
      // methods.push_back(Result);
      getSema().findInheritingConstructor(SourceLocation(), CXXCD, CUSD);
    }
  }
}

void GetClassMethods(ConstDeclRef DRef, std::vector<FuncRef>& methods) {
  INTEROP_TRACE(DRef, INTEROP_OUT(methods));
  GetClassDecls<CXXMethodDecl>(DRef, methods);
  return INTEROP_VOID_RETURN();
}

void GetFunctionTemplatedDecls(ConstDeclRef DRef,
                               std::vector<FuncRef>& methods) {
  INTEROP_TRACE(DRef, INTEROP_OUT(methods));
  GetClassDecls<FunctionTemplateDecl>(DRef, methods);
  return INTEROP_VOID_RETURN();
}

bool HasDefaultConstructor(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  const auto* D = unwrap<clang::Decl>(DRef);

  if (const auto* CXXRD = llvm::dyn_cast_or_null<CXXRecordDecl>(D))
    if (CXXRD->hasDefinition())
      return INTEROP_RETURN(CXXRD->hasDefaultConstructor());

  return INTEROP_RETURN(false);
}

static Result<FuncRef, Error> GetDefaultConstructor(compat::Interpreter& interp,
                                                    DeclRef DRef) {
  auto* CXXRD = dyn_cast<CXXRecordDecl>(unwrap<clang::Decl>(DRef));
  if (!CXXRD)
    return UsageError::InvalidArgument;
  // A class template's pattern, a member of one, or a partial
  // specialization: Sema declares no special member in a dependent context,
  // and LookupDefaultConstructor asserts there.
  if (CXXRD->isDependentContext())
    return UsageError::InvalidArgument;
  if (Error E = RequireDefinition(CXXRD))
    return E;
  // A class without a default constructor, such as one with only S(int):
  // null, not an error.
  if (!CXXRD->hasDefaultConstructor())
    return FuncRef(nullptr);
  compat::SynthesizingCodeRAII RAII(&interp);
  Sema& S = interp.getCI()->getSema();
  // What Clang reports while it declares an implicit one is the error, and
  // is not left to fail the next input.
  compat::DiagnosticsEngineRAII DiagsRAII(S.getDiagnostics());
  LLVMErrorCapture Capture(getInterpInfo(&interp));
  // A deleted one too: whether it is deleted is a property of the handle,
  // and what would call it reports UsageError::Deleted.
  FuncRef Ctor = S.LookupDefaultConstructor(CXXRD);
  if (Capture.hasErrors())
    return Capture.takeCompileError();
  return Ctor;
}

Result<FuncRef, Error> GetDefaultConstructor(DeclRef DRef) {
  INTEROP_TRACE(DRef);
  if (!DRef)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  return INTEROP_RETURN(GetDefaultConstructor(getInterp(), DRef));
}

/// Whether Sema::ForceDeclarationOfImplicitMembers would declare a member
/// of \p RD: it checks these, and declares nothing once all are clear.
static bool HasUndeclaredImplicitMembers(const CXXRecordDecl* RD) {
  return RD->needsImplicitDefaultConstructor() ||
         RD->needsImplicitCopyConstructor() ||
         RD->needsImplicitCopyAssignment() ||
         RD->needsImplicitMoveConstructor() ||
         RD->needsImplicitMoveAssignment() || RD->needsImplicitDestructor();
}

Result<FuncRef, Error> GetDestructor(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  if (!DRef)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  // ForceDeclarationOfImplicitMembers is a lazy-init operation.
  auto* CXXRD =
      // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
      dyn_cast<CXXRecordDecl>(const_cast<Decl*>(unwrap<clang::Decl>(DRef)));
  if (!CXXRD)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  if (Error E = RequireDefinition(CXXRD))
    return INTEROP_RETURN(std::move(E));
  // The implicit members go into the definition, not into a forward
  // declaration that DRef may name.
  CXXRecordDecl* Def = CXXRD->getDefinition();
  // Sema declares them once: with none left to declare, nothing is
  // reported, and the common repeated call sets up no capture.
  if (!HasUndeclaredImplicitMembers(Def))
    return INTEROP_RETURN(FuncRef(Def->getDestructor()));
  compat::SynthesizingCodeRAII RAII(&getInterp());
  // As for GetDefaultConstructor.
  compat::DiagnosticsEngineRAII DiagsRAII(getSema().getDiagnostics());
  LLVMErrorCapture Capture(getInterpInfo());
  getSema().ForceDeclarationOfImplicitMembers(Def);
  if (Capture.hasErrors())
    return INTEROP_RETURN(Capture.takeCompileError());
  // A deleted one too, as for GetDefaultConstructor.
  return INTEROP_RETURN(FuncRef(Def->getDestructor()));
}

void DumpScope(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  if (const auto* D = unwrap<clang::Decl>(DRef))
    D->dump();
  return INTEROP_VOID_RETURN();
}

// Map an operator spelling (e.g. "operator==") to the CXXOperatorName its
// overloads are stored under, since identifier lookup never matches them.
// Returns an empty DeclarationName for non-operators (e.g. "operators_count"),
// leaving the caller on the identifier path. We can't use LookupOperatorName
// for this: it ignores class members, which this entry point must also find.
static DeclarationName getCXXOperatorDeclName(ASTContext& Ctx,
                                              llvm::StringRef name) {
  static constexpr llvm::StringRef OperatorPrefix("operator");
  if (!name.consume_front(OperatorPrefix) || name.empty() ||
      clang::isAsciiIdentifierContinue(
          static_cast<unsigned char>(name.front())))
    return DeclarationName();

  llvm::StringRef Spelling = name.trim();
#define OVERLOADED_OPERATOR(OpName, OpSpelling, Token, Unary, Binary,          \
                            MemberOnly)                                        \
  if (Spelling == (OpSpelling))                                                \
    return Ctx.DeclarationNames.getCXXOperatorName(clang::OO_##OpName);
#include "clang/Basic/OperatorKinds.def"
#undef OVERLOADED_OPERATOR
  return DeclarationName();
}

std::vector<FuncRef> GetFunctionsUsingName(ConstDeclRef DRef,
                                           const std::string& name) {
  INTEROP_TRACE(DRef, name);

  if (!DRef || name.empty())
    return INTEROP_RETURN(std::vector<FuncRef>{});

  const auto* D = GetUnderlyingScopeImpl(unwrap<Decl>(DRef));
  if (!isa_and_nonnull<DeclContext>(D))
    return INTEROP_RETURN(std::vector<FuncRef>{});

  std::vector<FuncRef> funcs;
  auto& S = getSema();
  auto& Ctx = getASTContext();

  DeclarationName DName = getCXXOperatorDeclName(Ctx, name);
  if (!DName)
    DName = &Ctx.Idents.get(name);

  clang::LookupResult R(S, DName, SourceLocation(), Sema::LookupOrdinaryName,
                        RedeclarationKind::ForVisibleRedeclaration);

  compat::SynthesizingCodeRAII RAII(&getInterp());
  CppInternal::utils::Lookup::Named(&S, R, Decl::castToDeclContext(D));

  if (R.empty())
    return INTEROP_RETURN(funcs);

  R.resolveKind();

  for (auto* Found : R) {
    if (llvm::isa<FunctionDecl>(Found))
      funcs.push_back(Found);
    else if (auto* USD = llvm::dyn_cast<UsingShadowDecl>(Found)) {
      if (auto* FTD = llvm::dyn_cast<FunctionDecl>(USD->getTargetDecl()))
        funcs.push_back(FTD);
    }
  }

  return INTEROP_RETURN(funcs);
}

namespace {
bool IsTemplateInstantiationOrSpecialization(const Decl* D);
} // namespace

Result<TypeRef, Error> GetFunctionReturnType(ConstFuncRef func) {
  INTEROP_TRACE(func);
  if (!func)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<clang::Decl>(func));
  if (const auto* FD = llvm::dyn_cast<clang::FunctionDecl>(D)) {
    QualType Type = FD->getReturnType();
    if (Type->isUndeducedAutoType()) {
      bool needInstantiation =
          IsTemplateInstantiationOrSpecialization(FD) && !FD->isDefined();
      if (const auto* MD = llvm::dyn_cast<clang::CXXMethodDecl>(FD)) {
        if (isa<ClassTemplateSpecializationDecl>(MD->getParent()))
          needInstantiation = true;
      }

      if (needInstantiation && FD->getTrailingRequiresClause()) {
        compat::SynthesizingCodeRAII RAII(&getInterp());
        // Constraints that cannot be checked are the error; unsatisfied ones
        // leave the type undeduced.
        compat::DiagnosticsEngineRAII DiagsRAII(getSema().getDiagnostics());
        LLVMErrorCapture Capture(getInterpInfo());
        clang::ConstraintSatisfaction Satisfaction;
        const bool Failed =
            getSema().CheckFunctionConstraints(FD, Satisfaction);
        if (Capture.hasErrors())
          return INTEROP_RETURN(Capture.takeCompileError());
        if (Failed || !Satisfaction.IsSatisfied)
          needInstantiation = false;
      }

      if (needInstantiation) {
        // Lazy AST instantiation — logically const for the caller. A body
        // that does not instantiate leaves the type undeduced: its error.
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
        auto* Mutable = const_cast<Decl*>(static_cast<const Decl*>(FD));
        // A body instantiated with errors that Clang recovers from would
        // otherwise fail the next input.
        compat::DiagnosticsEngineRAII DiagsRAII(getSema().getDiagnostics());
        if (Error E = InstantiateOnce(
                FD, [&] { InstantiateFunctionDefinition(Mutable); }))
          return INTEROP_RETURN(std::move(E));
      }
      Type = FD->getReturnType();
    }
    return INTEROP_RETURN(Result<TypeRef, Error>(Type.getAsOpaquePtr()));
  }

  if (const auto* FD = llvm::dyn_cast<clang::FunctionTemplateDecl>(D))
    return INTEROP_RETURN(Result<TypeRef, Error>(
        (FD->getTemplatedDecl())->getReturnType().getAsOpaquePtr()));

  return INTEROP_RETURN(UsageError::InvalidArgument);
}

OwnershipBehaviour GetOwnershipBehaviour(ConstFuncRef Fn) {
  INTEROP_TRACE(Fn);
  if (!Fn)
    return INTEROP_RETURN(OwnershipBehaviour::Unknown);
  const auto* FD = UnwrapToFunctionDecl(unwrap<clang::Decl>(Fn));
  if (!FD)
    return INTEROP_RETURN(OwnershipBehaviour::Unknown);

  OwnershipBehaviour result = OwnershipBehaviour::Unknown;
  for (const auto* FDA : FD->specific_attrs<OwnershipAttr>()) {
    switch (FDA->getOwnKind()) {
    case OwnershipAttr::Returns:
      result = result | OwnershipBehaviour::OwnershipReturns;
      break;
    case OwnershipAttr::Takes:
      result = result | OwnershipBehaviour::OwnershipTakes;
      break;
    case OwnershipAttr::Holds:
      result = result | OwnershipBehaviour::OwnershipHolds;
      break;
    }
  }
  return INTEROP_RETURN(result);
}

uint64_t GetDeallocationIndexes(ConstFuncRef Fn) {
  INTEROP_TRACE(Fn);
  if (!Fn)
    return INTEROP_RETURN(uint64_t{0});
  const auto* FD = UnwrapToFunctionDecl(unwrap<clang::Decl>(Fn));
  if (!FD)
    return INTEROP_RETURN(uint64_t{0});
  uint64_t result = 0;
  for (const auto* attr : FD->specific_attrs<OwnershipAttr>()) {
    if (attr->getOwnKind() == OwnershipAttr::Returns)
      continue;
    for (const auto& Idx : attr->args()) {
      unsigned index = Idx.getASTIndex();
      if (index < 64)
        result |= (uint64_t{1} << index);
    }
  }
  return INTEROP_RETURN(result);
}

int GetAllocationSizeParamIndex(ConstFuncRef Fn) {
  INTEROP_TRACE(Fn);
  if (!Fn)
    return INTEROP_RETURN(-1);
  const auto* FD = UnwrapToFunctionDecl(unwrap<clang::Decl>(Fn));
  if (!FD || !FD->hasAttrs())
    return INTEROP_RETURN(-1);
  // The attributes looked up once: specific_attrs() looks them up for its
  // begin and its end.
  const AttrVec& Attrs = FD->getAttrs();
  for (const auto* attr :
       llvm::make_range(specific_attr_begin<OwnershipAttr>(Attrs),
                        specific_attr_end<OwnershipAttr>(Attrs))) {
    if (attr->getOwnKind() != OwnershipAttr::Returns || attr->args().empty())
      continue;
    return INTEROP_RETURN(static_cast<int>(attr->args_begin()->getASTIndex()));
  }
  return INTEROP_RETURN(-1);
}

AllocType IsAllocator(ConstFuncRef Fn) {
  INTEROP_TRACE(Fn);
  if (!Fn)
    return INTEROP_RETURN(AllocType::Unknown);
  if (const auto* FD = UnwrapToFunctionDecl(unwrap<clang::Decl>(Fn))) {
    if (FD->getBuiltinID() == Builtin::ID::BImalloc)
      return INTEROP_RETURN(AllocType::Malloc);
    if (const auto* FDA = FD->getAttr<RestrictAttr>()) {
      if (FDA->getSemanticSpelling() != RestrictAttr::Declspec_restrict)
        return INTEROP_RETURN(AllocType::Malloc);
    }

    if (const auto* FDA = FD->getAttr<OwnershipAttr>()) {
      if (FDA->getOwnKind() == OwnershipAttr::Returns)
        return INTEROP_RETURN(AllocType::Malloc);
    }

    if (FD->hasAttr<CFReturnsRetainedAttr>() ||
        FD->hasAttr<NSReturnsRetainedAttr>() ||
        FD->hasAttr<OSReturnsRetainedAttr>())
      return INTEROP_RETURN(AllocType::Malloc);

    for (const auto* attr : FD->attrs()) {
      llvm::StringRef attrName;
      if (const auto* swiftAttr = dyn_cast<clang::SwiftAttrAttr>(attr))
        attrName = swiftAttr->getAttribute();
      else if (const auto* annotateAttr = dyn_cast<clang::AnnotateAttr>(attr))
        attrName = annotateAttr->getAnnotation();
      else
        continue;
      attrName.consume_front("returns_");
      if (attrName == "cppAllocNone")
        return INTEROP_RETURN(AllocType::None);
      if (attrName == "cppAllocNew")
        return INTEROP_RETURN(AllocType::New);
      if (attrName == "cppAllocNewArr")
        return INTEROP_RETURN(AllocType::NewArr);
      if (attrName == "cppAllocMalloc")
        return INTEROP_RETURN(AllocType::Malloc);
      if (attrName == "cppAllocOperatorNew")
        return INTEROP_RETURN(AllocType::OperatorNew);
      if (attrName == "cppAllocOperatorNewArr")
        return INTEROP_RETURN(AllocType::OperatorNewArr);
    }
  }

  return INTEROP_RETURN(AllocType::Unknown);
}

// We follow Clang's convention for ownership attributes, parameters are 1
// indexed. Therefore if a function has an implicit this, you should use
// cppDeallocDelete_2 to labeling first actual parameter, also it is not allowed
// to label implicit `this`.
// Function appends a DeallocType to the vector taken, for every argument in
// the function including implicit this. If an argument does not have an
// deallocation ownership, Opaque value is added.
bool IsDeallocator(ConstFuncRef Fn, std::vector<DeallocType>& VPP) {
  INTEROP_TRACE(Fn, INTEROP_OUT(VPP));
  const auto* FD = UnwrapToFunctionDecl(unwrap<clang::Decl>(Fn));
  if (!FD)
    return INTEROP_RETURN(false);
  const auto* MD = dyn_cast<CXXMethodDecl>(FD);
  const bool hasImplicitThis = MD && MD->isImplicitObjectMemberFunction();
  const unsigned numParam = FD->getNumParams();
  std::vector<DeallocType> newVPP(numParam + hasImplicitThis,
                                  DeallocType::Opaque);
  if (FD->getBuiltinID() == Builtin::ID::BIfree) {
    VPP.push_back(DeallocType::Free);
    return INTEROP_RETURN(true);
  }
  for (const auto* FDA : FD->specific_attrs<OwnershipAttr>()) {
    // If it does not return, either holds or takes
    if (FDA->getOwnKind() == OwnershipAttr::Returns)
      continue;
    // If GCC's ownership attrs are used, it is assumed to be free
    for (const ParamIdx index : FDA->args())
      // Self can not be attributed with ownership_attr
      newVPP[index.getLLVMIndex()] = DeallocType::Free;
  }
  // Traverse annotate_attrs
  for (const auto* FDA : FD->specific_attrs<AnnotateAttr>()) {
    llvm::StringRef attrName = FDA->getAnnotation();
    DeallocType kind;
    if (attrName == "cppDeallocFree")
      kind = DeallocType::Free;
    else if (attrName == "cppDeallocDelete")
      kind = DeallocType::Delete;
    else if (attrName == "cppDeallocDeleteArr")
      kind = DeallocType::DeleteArr;
    else if (attrName == "cppDeallocNone")
      kind = DeallocType::None;
    // If annotate_attr is any other thing continue
    else
      continue;
    // If attribute has no argument, it is assumed to attribute
    // for first index (after implicit this)
    if (FDA->args_size() == 0) {
      if (numParam >= 1)
        newVPP[hasImplicitThis] = kind;
      continue;
    }
    // Traverse all args of annotate_attr
    for (const auto* E : FDA->args()) {
      // Since we support FTDs, we must do that check
      if (E->isValueDependent())
        continue;
      Expr::EvalResult evalRes;
      // Not int
      if (!E->EvaluateAsInt(evalRes, FD->getASTContext()))
        continue;
      const int64_t index = evalRes.Val.getInt().getSExtValue();
      if (index < 1 || (uint64_t)index > newVPP.size() ||
          (index == 1 && hasImplicitThis))
        continue;
      newVPP[index - 1] = kind;
    }
  }
  // Traverse APINotes attrs
  for (const auto* FDA : FD->specific_attrs<SwiftAttrAttr>()) {
    llvm::StringRef attrName = FDA->getAttribute();
    attrName.consume_front("returns_");
    llvm::SmallVector<llvm::StringRef, 8> tokens;
    attrName.split(tokens, ' ', -1, false);
    for (llvm::StringRef token : tokens) {
      DeallocType kind;
      if (token.consume_front("cppDeallocDeleteArr"))
        kind = DeallocType::DeleteArr;
      else if (token.consume_front("cppDeallocDelete"))
        kind = DeallocType::Delete;
      else if (token.consume_front("cppDeallocFree"))
        kind = DeallocType::Free;
      else if (token.consume_front("cppDeallocNone"))
        kind = DeallocType::None;
      else
        continue;
      // If attribute is cppDealloc`DeallocType` without index,
      // it is assumed to be attribute for first index (after implicit this)
      if (token.empty()) {
        if (numParam >= 1)
          newVPP[hasImplicitThis] = kind;
        continue;
      }
      unsigned index;
      if (!token.consume_front("_") || token.getAsInteger(10, index) ||
          index < 1 || index > newVPP.size() || (hasImplicitThis && index == 1))
        continue;
      newVPP[index - 1] = kind;
    }
  }
  VPP.insert(VPP.end(), newVPP.begin(), newVPP.end());
  return INTEROP_RETURN(true);
}

bool IsFunctionProtoType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(false);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  const auto* T = QT.getTypePtr();
  return INTEROP_RETURN(llvm::isa_and_nonnull<clang::FunctionProtoType>(T));
}

static std::optional<AllocType>
AnalyzeAllocType(const clang::FunctionDecl* Fn,
                 std::unordered_map<const clang::FunctionDecl*,
                                    std::optional<AllocType>>& visitedFuncs);

namespace {
struct AllocationTraverser : RecursiveASTVisitor<AllocationTraverser> {
  std::unordered_map<const clang::VarDecl*, std::optional<AllocType>> varMap;
  std::unordered_map<const clang::FunctionDecl*, std::optional<AllocType>>&
      visitedFuncs;
  // Result var keeps the combination all possible values of previous return
  // statements
  std::optional<AllocType> result;
  // A map every branch writes the previous value of overwriten variables
  std::unordered_map<const clang::VarDecl*, std::optional<AllocType>>* undoLog =
      nullptr;

  AllocationTraverser(std::unordered_map<const clang::FunctionDecl*,
                                         std::optional<AllocType>>& cache)
      : visitedFuncs(cache) {}

  // Do not analyze lambda functions' bodies.
  bool TraverseLambdaExpr(clang::LambdaExpr*) { return true; }

  // Do not analyze inside of TagDecls(structs/unions/class)
  bool TraverseDecl(clang::Decl* D) {
    if (llvm::isa_and_nonnull<clang::TagDecl>(D))
      return true;
    return RecursiveASTVisitor::TraverseDecl(D);
  }

  std::optional<AllocType> join(std::optional<AllocType> a,
                                std::optional<AllocType> b) {
    if (a == AllocType::Null)
      return b;

    if (b == AllocType::Null)
      return a;

    if (a == b)
      return a;
    return AllocType::Unknown;
  }
  void undoOnVarMap() {
    for (auto& [VD, oldVal] : *undoLog)
      varMap[VD] = oldVal;
  }

  bool TraverseIfStmt(clang::IfStmt* IS) {
    TraverseStmt(IS->getConditionVariableDeclStmt());
    TraverseStmt(IS->getCond());
    auto* undoLogCopy = undoLog;
    std::unordered_map<const clang::VarDecl*, std::optional<AllocType>>
        undoLogThen;
    undoLog = &undoLogThen;
    TraverseStmt(IS->getThen());
    auto* elseBranch = IS->getElse();
    // There is no else
    if (!elseBranch) {
      for (auto& [VD, val] : undoLogThen) {
        // Overwrite varMap with join of overwriten and previous value
        varMap[VD] = join(val, varMap[VD]);
        // If branch is nested, inform upper branch about your changes
        if (undoLogCopy)
          undoLogCopy->try_emplace(VD, val);
      }
      undoLog = undoLogCopy;
      return true;
    }

    // Save overwriten values in if branch to join
    std::unordered_map<const clang::VarDecl*, std::optional<AllocType>>
        valuesInIfBranch;
    for (auto& [VD, val] : undoLogThen)
      valuesInIfBranch[VD] = varMap[VD];

    // Take changes on varMap back before going to else branch
    undoOnVarMap();

    std::unordered_map<const clang::VarDecl*, std::optional<AllocType>>
        undoLogElse;
    undoLog = &undoLogElse;
    TraverseStmt(elseBranch);

    for (auto& [VD, val] : undoLogElse) {
      auto it2 = valuesInIfBranch.find(VD);
      // If var is just changed in else branch
      if (it2 == valuesInIfBranch.end()) {
        varMap[VD] = join(val, varMap[VD]);
        continue;
      }
      // If var is changed in both
      varMap[VD] = join(varMap[VD], it2->second);
    }

    for (auto& [VD, val] : valuesInIfBranch)
      // If var is changed in both, varMap carries new value from ELSE, if it is
      // just changed in THEN, varMap carries old value, so both situation
      // yields to same
      varMap[VD] = join(val, varMap[VD]);

    // Inform upper branch about changes done for both inner if and else branch
    if (undoLogCopy) {
      for (auto& [VD, val] : undoLogThen)
        undoLogCopy->try_emplace(VD, val);
      for (auto& [VD, val] : undoLogElse)
        undoLogCopy->try_emplace(VD, val);
    }

    undoLog = undoLogCopy;
    return true;
  }

  bool VisitVarDecl(VarDecl* VD) {
    Expr* expr = VD->getInit();
    if (expr)
      varMap[VD] = handleExpr(expr);
    else
      varMap[VD] = AllocType::None;
    return true;
  }

  bool VisitBinaryOperator(clang::BinaryOperator* BO) {
    Expr* LHS = BO->getLHS();
    LHS = LHS->IgnoreParenCasts();
    auto* DRE = dyn_cast<DeclRefExpr>(LHS);
    if (!DRE)
      return true;

    auto* VD = dyn_cast<VarDecl>(DRE->getDecl());
    // FIXME: BindingDecls are not handled
    if (!VD)
      return true;

    if (BO->getOpcode() == BO_Assign) {
      if (undoLog)
        undoLog->try_emplace(VD, varMap[VD]);
      Expr* RHS = BO->getRHS();
      varMap[VD] = handleExpr(RHS);
      return true;
    }
    if (BO->isCompoundAssignmentOp()) {
      if (undoLog)
        undoLog->try_emplace(VD, varMap[VD]);
      varMap[VD] = AllocType::Unknown;
      return true;
    }
    return true;
  }

  bool VisitReturnStmt(ReturnStmt* RS) {
    const clang::Expr* retExpr = RS->getRetValue();
    // Tmp is current return statement's AllocType value, result is combination
    // of previous return statements
    std::optional<AllocType> tmp = handleExpr(retExpr);
    if (!tmp.has_value())
      return true;
    if (!result.has_value()) {
      result = tmp;
      return true;
    }
    // If function's allocation behaviour differs between different cases,
    // analyzer returns unknown.
    result = join(result, tmp);
    if (result == AllocType::Unknown)
      return false;
    return true;
  }

  std::optional<AllocType> handleCall(const clang::CallExpr* CE) {
    if (const auto* FD = CE->getDirectCallee()) {
      if (FD->getBuiltinID() == Builtin::ID::BImalloc)
        return AllocType::Malloc;
      if (FD->getBuiltinID() == Builtin::ID::BI__builtin_operator_new)
        return AllocType::OperatorNew;
      // Detects operator new/new[]/delete/delete[]
      if (FD->isReplaceableGlobalAllocationFunction()) {
        switch (FD->getOverloadedOperator()) {
        case OO_New:
          return AllocType::OperatorNew;
        case OO_Array_New:
          return AllocType::OperatorNewArr;
        // Unreachable code
        default:
          break; // OO_Delete/OO_Array_Delete
        }
      }
      auto it = visitedFuncs.find(FD);
      if (it == visitedFuncs.end()) {
        auto storedResult = IsAllocator(wrap<ConstFuncRef>(FD));
        visitedFuncs[FD] = storedResult;
        if (storedResult != AllocType::Unknown)
          return storedResult;
        return AnalyzeAllocType(FD, visitedFuncs);
      }
      return it->second;
    }
    // Function pointer calle
    return AllocType::Unknown;
  }

  static AllocType handleNew(const clang::CXXNewExpr* CNE) {
    if (CNE->getNumPlacementArgs() > 0) {
      /*
      Non-allocating placement allocation functions
      void* operator new  ( std::size_t count, void* ptr );
      void* operator new[]( std::size_t count, void* ptr );
      */
      const clang::FunctionDecl* OpNew = CNE->getOperatorNew();
      if (OpNew && OpNew->isReservedGlobalPlacementOperator())
        return AllocType::None;
    }
    if (CNE->isArray())
      return AllocType::NewArr;
    return AllocType::New;
  }

  std::optional<AllocType> handleExpr(const clang::Expr* expr) {
    const clang::Expr* finExpr = expr->IgnoreParenCasts();
    // Case: return new __type__
    if (const auto* CNE = dyn_cast<CXXNewExpr>(finExpr))
      return handleNew(CNE);

    // Case: returns a variable
    if (const auto* DRE = dyn_cast<DeclRefExpr>(finExpr)) {
      if (const auto* VD = dyn_cast<VarDecl>(DRE->getDecl())) {
        auto it = varMap.find(VD);
        if (it != varMap.end())
          return it->second;
      }
      // FIXME: BindingDecl, NonTypeTemplateParmDecl are not handled
      if (isa<BindingDecl>(DRE->getDecl()) ||
          isa<NonTypeTemplateParmDecl>(DRE->getDecl()))
        return AllocType::Unknown;
      return AllocType::None;
    }

    // Case: malloc or another func call
    if (const auto* CE = dyn_cast<CallExpr>(finExpr))
      return handleCall(CE);

    // Case: NULL, nullptr or (int*)(__integerLiteral__)
    const clang::Expr* parExpr = expr->IgnoreParens();
    while (const auto* CE = dyn_cast<CastExpr>(parExpr)) {
      if (CE->getCastKind() == CK_NullToPointer)
        return AllocType::Null;
      parExpr = CE->getSubExpr();
    }

    return AllocType::None;
  }
};
} // namespace

static std::optional<AllocType>
AnalyzeAllocType(const clang::FunctionDecl* Fn,
                 std::unordered_map<const clang::FunctionDecl*,
                                    std::optional<AllocType>>& visitedFuncs) {
  const clang::QualType QT = Fn->getReturnType();
  if (!QT->isPointerType())
    return AllocType::None;
  const Stmt* fnBody = Fn->getBody();
  if (!fnBody)
    return AllocType::Unknown;
  const auto* CmpStmt = dyn_cast<clang::CompoundStmt>(fnBody);
  // FIXME:: try catch blocks are not CompoundStmt, only edge case
  if (!CmpStmt)
    return AllocType::Unknown;
  AllocationTraverser Traverser(visitedFuncs);
  for (auto* parm : Fn->parameters())
    Traverser.VisitVarDecl(parm);
  Traverser.TraverseStmt(const_cast<clang::CompoundStmt*>(CmpStmt));
  auto res = Traverser.result;
  visitedFuncs[Fn] = res;
  return res;
}

AllocType GetAllocType(ConstFuncRef Fn) {
  INTEROP_TRACE(Fn);
  if (Fn) {
    const auto* D = unwrap<Decl>(Fn);
    if (const auto* FD = dyn_cast<FunctionDecl>(D)) {
      std::unordered_map<const clang::FunctionDecl*, std::optional<AllocType>>
          visitedFuncs;
      visitedFuncs[FD] = std::nullopt;
      return INTEROP_RETURN(
          AnalyzeAllocType(FD, visitedFuncs).value_or(AllocType::None));
    }
  }
  return INTEROP_RETURN(AllocType::None);
}

static bool AnalyzeDeallocType(
    const clang::FunctionDecl* FD, std::vector<DeallocType>& valPerParam,
    std::unordered_map<const FunctionDecl*,
                       std::optional<std::vector<DeallocType>>>& visitedFuncs);
namespace {
struct DeallocationTraverser : RecursiveASTVisitor<DeallocationTraverser> {
  std::unordered_map<const clang::VarDecl*, const clang::ParmVarDecl*> aliasMap;
  std::set<const clang::ParmVarDecl*> overwritenParms;
  std::vector<DeallocType>& valPerParam;
  std::unordered_map<const FunctionDecl*,
                     std::optional<std::vector<DeallocType>>>& visitedFuncs;
  DeallocationTraverser(
      std::vector<DeallocType>& v,
      std::unordered_map<const FunctionDecl*,
                         std::optional<std::vector<DeallocType>>>& cache)
      : valPerParam(v), visitedFuncs(cache) {}

  // Do not analyze lambda functions' bodies.
  bool TraverseLambdaExpr(clang::LambdaExpr*) { return true; }

  // Do not analyze inside of TagDecls(structs/unions/class)
  bool TraverseDecl(clang::Decl* D) {
    if (llvm::isa_and_nonnull<clang::TagDecl>(D))
      return true;
    return RecursiveASTVisitor::TraverseDecl(D);
  }

  // recursiveVec is VPP of callee
  void joinVectors(std::vector<DeallocType>& recursiveVec,
                   clang::CallExpr* CE) {
    for (unsigned i = 0; i < recursiveVec.size() && i < CE->getNumArgs(); i++) {
      if (recursiveVec[i] == DeallocType::None)
        continue;
      const clang::ParmVarDecl* PVD = resolveParam(CE->getArg(i));
      if (!PVD)
        continue;
      updateVPP(PVD->getFunctionScopeIndex(), recursiveVec[i]);
    }
  }

  bool VisitVarDecl(clang::VarDecl* VD) {
    if (llvm::isa<clang::ParmVarDecl>(VD) ||
        (!VD->getType()->isPointerType() && !VD->getType()->isRecordType()))
      return true;
    const clang::Expr* E = VD->getInit();
    updateMap(VD, E);
    return true;
  }

  bool VisitBinaryOperator(clang::BinaryOperator* BO) {
    if (BO->getOpcode() != BO_Assign)
      return true;
    const auto* VD = resolveExpr(BO->getLHS());
    updateMap(VD, BO->getRHS());
    return true;
  }

  bool VisitCXXDeleteExpr(clang::CXXDeleteExpr* CDE) {
    const clang::Expr* E = CDE->getArgument();
    const auto* PVR = resolveParam(E);
    if (!PVR)
      return true;
    if (CDE->isArrayForm()) {
      updateVPP(PVR->getFunctionScopeIndex(), DeallocType::DeleteArr);
      return true;
    }
    updateVPP(PVR->getFunctionScopeIndex(), DeallocType::Delete);
    return true;
  }

  bool VisitCallExpr(clang::CallExpr* CE) {
    // FIXME: for some operators, arg and parameter match may not match because
    // of hidden __this__ parameter
    if (llvm::isa<clang::CXXOperatorCallExpr>(CE))
      return true;
    const clang::FunctionDecl* FD = CE->getDirectCallee();
    if (!FD)
      return true;
    if (FD->getBuiltinID() == Builtin::ID::BIfree) {
      handleFree(CE);
      return true;
    }

    // FIXME: Recursive Case
    auto it = visitedFuncs.find(FD);
    if (it != visitedFuncs.end()) {
      // Function calls itself, or a cycle recursion
      if (it->second == std::nullopt)
        return true;
      joinVectors(*(it->second), CE);
      return true;
    }
    std::vector<DeallocType> calleeVec;
    visitedFuncs[FD] = std::nullopt;
    AnalyzeDeallocType(FD, calleeVec, visitedFuncs);
    joinVectors(calleeVec, CE);
    return true;
  }

  const clang::ParmVarDecl* resolveParam(const clang::Expr* E) {
    const auto* VD = resolveExpr(E);
    if (!VD)
      return nullptr;
    if (const auto* PVD = dyn_cast<clang::ParmVarDecl>(VD)) {
      if (overwritenParms.count(PVD))
        return nullptr;
      return PVD;
    }
    auto it = aliasMap.find(VD);
    if (it != aliasMap.end() && it->second != nullptr) {
      return it->second;
    }
    return nullptr;
  }

  void updateMap(const clang::VarDecl* VD, const clang::Expr* E) {
    if (!VD)
      return;
    if (!VD->getType()->isPointerType() && !VD->getType()->isRecordType())
      return;
    if (const auto* PVD = dyn_cast<clang::ParmVarDecl>(VD)) {
      overwritenParms.insert(PVD);
      return;
    }
    const auto* rhsVD = resolveExpr(E);

    if (!rhsVD) {
      aliasMap[VD] = nullptr;
      return;
    }

    if (const auto* rhsPVD = dyn_cast<clang::ParmVarDecl>(rhsVD)) {
      if (overwritenParms.count(rhsPVD)) {
        aliasMap[VD] = nullptr;
        return;
      }
      aliasMap[VD] = rhsPVD;
      // FIXME: does not handle situation where one param is assigned to
      // another param
      return;
    }

    auto it = aliasMap.find(rhsVD);
    if (it != aliasMap.end()) {
      aliasMap[VD] = it->second;
      return;
    }
    aliasMap[VD] = nullptr;
  }

  void updateVPP(unsigned index, DeallocType DT) {
    if (valPerParam[index] == DeallocType::Unknown)
      return;
    // If new value from callee is Opaque, it is best to make parameter Unknown
    // since we can not know what is going inside no-body functions
    if ((valPerParam[index] != DeallocType::None && valPerParam[index] != DT) ||
        DT == DeallocType::Opaque) {
      valPerParam[index] = DeallocType::Unknown;
      return;
    }
    valPerParam[index] = DT;
  }

  void handleFree(clang::CallExpr* CE) {
    const clang::Expr* paramExpr = CE->getArg(0);
    const auto* PVR = resolveParam(paramExpr);
    if (!PVR)
      return;
    updateVPP(PVR->getFunctionScopeIndex(), DeallocType::Free);
  }

  const clang::VarDecl* resolveExpr(const clang::Expr* E) {
    if (!E)
      return nullptr;
    E = E->IgnoreParenCasts();
    const auto* DRE = dyn_cast<clang::DeclRefExpr>(E);
    if (!DRE)
      return nullptr;
    const auto* VD = dyn_cast<clang::VarDecl>(DRE->getDecl());
    return VD;
  }
};
} // namespace

static bool AnalyzeDeallocType(
    const clang::FunctionDecl* FD, std::vector<DeallocType>& valPerParam,
    std::unordered_map<const FunctionDecl*,
                       std::optional<std::vector<DeallocType>>>& visitedFuncs) {
  const unsigned int numParam = FD->getNumParams();
  const auto* S = FD->getBody();
  if (!S) {
    valPerParam.assign(numParam, DeallocType::Opaque);
    visitedFuncs[FD] = valPerParam;
    return false;
  }
  const auto* CmpStmt = dyn_cast<CompoundStmt>(S);
  if (!CmpStmt) {
    // FIXME: try catch block are not handled
    valPerParam.assign(numParam, DeallocType::Opaque);
    visitedFuncs[FD] = valPerParam;
    return false;
  }
  valPerParam.assign(numParam, DeallocType::None);
  DeallocationTraverser Traverser(valPerParam, visitedFuncs);
  Traverser.TraverseStmt(const_cast<CompoundStmt*>(CmpStmt));
  visitedFuncs[FD] = valPerParam;
  return true;
}

bool GetDeallocType(ConstFuncRef Fn, std::vector<DeallocType>& valPerParam) {
  INTEROP_TRACE(Fn, INTEROP_OUT(valPerParam));
  if (!Fn)
    return INTEROP_RETURN(false);

  const auto* D = unwrap<clang::Decl>(Fn);
  const auto* FD = dyn_cast<clang::FunctionDecl>(D);
  if (!FD)
    return INTEROP_RETURN(false);
  std::unordered_map<const FunctionDecl*,
                     std::optional<std::vector<DeallocType>>>
      visitedFuncs;
  visitedFuncs[FD] = std::nullopt;
  return INTEROP_RETURN(AnalyzeDeallocType(FD, valPerParam, visitedFuncs));
}

void GetFnTypeSignature(ConstTypeRef fn_type, std::vector<TypeRef>& sig) {
  INTEROP_TRACE(fn_type, INTEROP_OUT(sig));
  if (!fn_type)
    return INTEROP_VOID_RETURN();
  QualType QT = QualType::getFromOpaquePtr(fn_type.data);
  const auto* FPT = QT->getAs<clang::FunctionProtoType>();
  if (!FPT)
    return INTEROP_VOID_RETURN();
  sig.push_back(FPT->getReturnType().getAsOpaquePtr());
  for (size_t i = 0; i < FPT->getNumParams(); i++)
    sig.push_back(FPT->getParamType(i).getAsOpaquePtr());
  return INTEROP_VOID_RETURN();
}

// A C++23 explicit object parameter (the `this Self self` of a "deducing this"
// member function) is a real ParmVarDecl, but it binds to the object the method
// is invoked on rather than being callee-supplied. Clang's getNumParams() /
// getMinRequiredArguments() count it; the *NonObject* / *Explicit* variants
// exclude it, which is what callers introspecting the argument list want.
size_t GetFunctionNumArgs(ConstFuncRef func) {
  INTEROP_TRACE(func);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<clang::Decl>(func));
  if (const auto* FD = llvm::dyn_cast_or_null<FunctionDecl>(D))
    return INTEROP_RETURN(FD->getNumNonObjectParams());

  if (const auto* FD = llvm::dyn_cast_or_null<clang::FunctionTemplateDecl>(D))
    return INTEROP_RETURN(FD->getTemplatedDecl()->getNumNonObjectParams());

  return INTEROP_RETURN(0);
}

size_t GetFunctionRequiredArgs(ConstFuncRef func) {
  INTEROP_TRACE(func);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<clang::Decl>(func));
  if (const auto* FD = llvm::dyn_cast_or_null<FunctionDecl>(D))
    return INTEROP_RETURN(FD->getMinRequiredExplicitArguments());

  if (const auto* FD = llvm::dyn_cast_or_null<clang::FunctionTemplateDecl>(D))
    return INTEROP_RETURN(
        FD->getTemplatedDecl()->getMinRequiredExplicitArguments());

  return INTEROP_RETURN(0);
}

TypeRef GetFunctionArgType(ConstFuncRef func, size_t iarg) {
  INTEROP_TRACE(func, iarg);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<clang::Decl>(func));

  if (const auto* FTD = llvm::dyn_cast_or_null<clang::FunctionTemplateDecl>(D))
    D = FTD->getTemplatedDecl();

  if (const auto* FD = llvm::dyn_cast_or_null<clang::FunctionDecl>(D)) {
    if (iarg < FD->getNumNonObjectParams()) {
      const auto* PVD = FD->getNonObjectParameter(iarg);
      return INTEROP_RETURN(PVD->getOriginalType().getAsOpaquePtr());
    }
  }

  return INTEROP_RETURN(nullptr);
}

bool IsTemplateParmType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(false);
  clang::QualType QT = clang::QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(QT->isTemplateTypeParmType());
}

bool IsPackExpansionType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  clang::QualType QT = clang::QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(
      llvm::isa_and_nonnull<clang::PackExpansionType>(QT.getTypePtrOrNull()));
}

std::string GetFunctionSignature(ConstFuncRef func) {
  INTEROP_TRACE(func);
  if (!func)
    return INTEROP_RETURN("<unknown>");

  const auto* D = UnwrapUsingShadowToFunction(unwrap<clang::Decl>(func));
  const clang::FunctionDecl* FD;

  if (llvm::dyn_cast<FunctionDecl>(D))
    FD = llvm::dyn_cast<FunctionDecl>(D);
  else if (const auto* FTD = llvm::dyn_cast<clang::FunctionTemplateDecl>(D))
    FD = FTD->getTemplatedDecl();
  else
    return INTEROP_RETURN("<unknown>");

  std::string Signature;
  raw_string_ostream SS(Signature);
  PrintingPolicy Policy = getASTContext().getPrintingPolicy();
  // Skip printing the body
  Policy.TerseOutput = true;
  Policy.FullyQualifiedName = true;
  Policy.SuppressDefaultTemplateArgs = false;
  FD->print(SS, Policy);
  SS.flush();
  return INTEROP_RETURN(Signature);
}

// Internal functions that are not needed outside the library are
// encompassed in an anonymous namespace as follows.
namespace {
bool IsTemplatedFunction(const Decl* D) {
  return llvm::isa_and_nonnull<FunctionTemplateDecl>(D);
}

bool IsTemplateInstantiationOrSpecialization(const Decl* D) {
  if (const auto* FD = llvm::dyn_cast_or_null<FunctionDecl>(D)) {
    auto TK = FD->getTemplatedKind();
    return TK ==
               FunctionDecl::TemplatedKind::TK_FunctionTemplateSpecialization ||
           TK == FunctionDecl::TemplatedKind::
                     TK_DependentFunctionTemplateSpecialization ||
           TK == FunctionDecl::TemplatedKind::TK_FunctionTemplate;
  }

  return false;
}
} // namespace

bool IsFunctionDeleted(ConstFuncRef function) {
  INTEROP_TRACE(function);
  const auto* FD = dyn_cast_or_null<FunctionDecl>(
      UnwrapUsingShadowToFunction(unwrap<clang::Decl>(function)));
  return INTEROP_RETURN(FD && FD->isDeleted());
}

bool IsTemplatedFunction(ConstFuncRef func) {
  INTEROP_TRACE(func);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<Decl>(func));
  return INTEROP_RETURN(IsTemplatedFunction(D) ||
                        IsTemplateInstantiationOrSpecialization(D));
}

// FIXME: This lookup is broken, and should no longer be used in favour of
// `GetClassTemplatedMethods` If the candidate set returned is =1, that means
// the template function exists and >1 means overloads
bool ExistsFunctionTemplate(const std::string& name, ConstDeclRef parent) {
  INTEROP_TRACE(name, parent);
  DeclContext* Within;
  // As for GetNamed: nothing is declared in a parent that is not a scope.
  if (!LookupScopeOf(parent, Within))
    return INTEROP_RETURN(false);

  compat::SynthesizingCodeRAII RAII(&getInterp());
  auto* ND = CppInternal::utils::Lookup::Named(&getSema(), name, Within);

  if ((intptr_t)ND == (intptr_t)0)
    return INTEROP_RETURN(false);

  if ((intptr_t)ND != (intptr_t)-1)
    return INTEROP_RETURN(IsTemplatedFunction(ND) ||
                          IsTemplateInstantiationOrSpecialization(ND));

  // The name is ambiguous, i.e. an overload set: cycle through the found
  // decls and check if any of them is a templated function. Blindly
  // returning true here would present any function with two or more
  // non-template overloads as a template.
  auto& S = getSema();
  auto& Ctx = getASTContext();
  clang::LookupResult R(S, &Ctx.Idents.get(name), SourceLocation(),
                        Sema::LookupOrdinaryName,
                        RedeclarationKind::ForVisibleRedeclaration);
  CppInternal::utils::Lookup::Named(&S, R, Within);
  for (const NamedDecl* Found : R) {
    const Decl* D = Found;
    if (const auto* USD = llvm::dyn_cast<UsingShadowDecl>(Found))
      D = USD->getTargetDecl();
    if (IsTemplatedFunction(D) || IsTemplateInstantiationOrSpecialization(D))
      return INTEROP_RETURN(true);
  }
  return INTEROP_RETURN(false);
}

static void LookupConstructorsImpl(const std::string& name, ConstDeclRef parent,
                                   std::vector<FuncRef>& funcs) {
  // ForceDeclarationOfImplicitMembers / LookupConstructors are lazy-init ops.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
  auto* D = const_cast<Decl*>(unwrap<Decl>(parent));

  if (auto* CXXRD = llvm::dyn_cast_or_null<CXXRecordDecl>(D)) {
    // Both calls below declare implicit members lazily and can deserialize
    // decls from an AST file, which must happen within a transaction.
    compat::SynthesizingCodeRAII RAII(&getInterp());
    getSema().ForceDeclarationOfImplicitMembers(CXXRD);
    DeclContextLookupResult Result = getSema().LookupConstructors(CXXRD);
    // Obtaining all constructors when we intend to lookup a method under a
    // DRef can lead to crashes. We avoid that by accumulating constructors
    // only if the Decl matches the lookup name.
    for (auto* i : Result)
      if (cast<NamedDecl>(i)->getNameAsString() == name)
        funcs.push_back(i);
  }
}

// Looks up all constructors in the current DeclContext
void LookupConstructors(const std::string& name, ConstDeclRef parent,
                        std::vector<FuncRef>& funcs) {
  INTEROP_TRACE(name, parent, INTEROP_OUT(funcs));
  LookupConstructorsImpl(name, parent, funcs);
  return INTEROP_VOID_RETURN();
}

bool GetClassTemplatedMethods(const std::string& name, ConstDeclRef parent,
                              std::vector<FuncRef>& funcs) {
  INTEROP_TRACE(name, parent, INTEROP_OUT(funcs));
  const auto* D = unwrap<Decl>(parent);
  if (!D && name.empty())
    return INTEROP_RETURN(false);

  // Accumulate constructors
  LookupConstructorsImpl(name, parent, funcs);
  auto& S = getSema();
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
  auto* DU = D ? const_cast<Decl*>(GetUnderlyingScopeImpl(D)) : nullptr;
  llvm::StringRef Name(name);
  DeclarationName DName = &getASTContext().Idents.get(name);
  clang::LookupResult R(S, DName, SourceLocation(), Sema::LookupOrdinaryName,
                        RedeclarationKind::ForVisibleRedeclaration);
  auto* DC = dyn_cast_or_null<DeclContext>(DU);
  if (!DC)
    return INTEROP_RETURN(!funcs.empty());

  compat::SynthesizingCodeRAII RAII(&getInterp());
  CppInternal::utils::Lookup::Named(&S, R, DC);

  if (R.getResultKind() == clang::LookupResultKind::NotFound && funcs.empty())
    return INTEROP_RETURN(false);

  // Distinct match, single Decl
  else if (R.getResultKind() == clang::LookupResultKind::Found) {
    if (IsTemplatedFunction(R.getFoundDecl()))
      funcs.push_back(R.getFoundDecl());
  }
  // Loop over overload set
  else if (R.getResultKind() == clang::LookupResultKind::FoundOverloaded) {
    for (auto* Found : R) {
      if (IsTemplatedFunction(Found))
        funcs.push_back(Found);
      else if (auto* USD = llvm::dyn_cast<UsingShadowDecl>(Found)) {
        if (auto* FTD =
                llvm::dyn_cast<FunctionTemplateDecl>(USD->getTargetDecl()))
          funcs.push_back(FTD);
      }
    }
  }

  // TODO: Handle ambiguously found LookupResult
  // else if (R.getResultKind() == clang::LookupResult::Ambiguous) {
  //  auto kind = R.getAmbiguityKind();
  //  ...
  //  Produce a diagnostic describing the ambiguity that resulted
  //  from name lookup as done in Sema::DiagnoseAmbiguousLookup
  //
  return INTEROP_RETURN(!funcs.empty());
}

/// Whether \p A is a template argument: a type, and for a value, the decimal
/// digits of a value that its integral or enumeration type holds.
static bool IsTemplateArgument(const TemplateArgInfo& A, const ASTContext& C) {
  if (!A.m_Type)
    return false;
  if (!A.m_IntegralValue)
    return true;
  llvm::StringRef Digits(A.m_IntegralValue);
  const bool Negative = Digits.consume_front("-");
  const QualType T = QualType::getFromOpaquePtr(A.m_Type);
  if (!T->isIntegralOrEnumerationType())
    return false;
  // A builtin type other than bool holds 7 bits, so two digits; an
  // enumeration may be of bool, and a _BitInt narrower.
  const auto* BT = T->getAs<BuiltinType>();
  const bool Holds7Bits = BT && BT->getKind() != BuiltinType::Bool;
  if (Holds7Bits && !Negative && !Digits.empty() && Digits.size() <= 2 &&
      llvm::all_of(Digits, llvm::isDigit))
    return true;
  // Parsed into an APInt only past 64 bits: its arithmetic costs a call per
  // digit.
  llvm::APInt Magnitude;
  if (uint64_t Small = 0; !Digits.getAsInteger(10, Small))
    Magnitude = llvm::APInt(64, Small);
  else if (Digits.getAsInteger(10, Magnitude))
    return false;
  // Not truncated, as the callers make the value of the type: the magnitude
  // fits the bits of the value, or is the least value of a signed type.
  const unsigned Bits = Magnitude.getActiveBits();
  if (!Negative && Bits < 8 && Holds7Bits)
    return true;
  const unsigned Width = C.getIntWidth(T);
  if (T->isUnsignedIntegerOrEnumerationType())
    return Negative ? Magnitude.isZero() : Bits <= Width;
  return Bits < Width || (Negative && Magnitude.isPowerOf2() &&
                          Magnitude.logBase2() == Width - 1);
}

/// Makes each viable candidate of \p Set whose template arguments contain an
/// error a substitution failure, as Clang 23 does. Clang 22 and older keep it
/// viable: a default template argument whose substitution reports a hard
/// error, such as exceeding -ftemplate-depth, is deduced as an expression
/// that contains errors.
static void RejectErroneousSpecializations(OverloadCandidateSet& Set,
                                           ASTContext& C) {
  for (OverloadCandidate& OC : Set) {
    FunctionTemplateDecl* Template =
        OC.Viable && OC.Function ? OC.Function->getPrimaryTemplate() : nullptr;
    if (!Template)
      continue;
    llvm::ArrayRef<TemplateArgument> All =
        OC.Function->getTemplateSpecializationArgs()->asArray();
    const auto* Bad = llvm::find_if(All, [](const TemplateArgument& A) {
      return A.getKind() == TemplateArgument::Expression &&
             A.getAsExpr()->containsErrors();
    });
    if (Bad == All.end())
      continue;
    // A candidate whose deduction failed has the pattern as its function.
    OC.Function = Template->getTemplatedDecl();
    OC.Viable = false;
    OC.FailureKind = ovl_fail_bad_deduction;
    // NOLINTBEGIN(cppcoreguidelines-pro-type-union-access): FailureKind
    // selects DeductionFailure. As Clang 23 records it: the arguments before
    // the one that failed, and no diagnostic.
    OC.DeductionFailure.Result =
        static_cast<unsigned>(TemplateDeductionResult::SubstitutionFailure);
    OC.DeductionFailure.HasDiagnostic = false;
    OC.DeductionFailure.Data =
        TemplateArgumentList::CreateCopy(C, All.take_front(Bad - All.begin()));
    // NOLINTEND(cppcoreguidelines-pro-type-union-access)
  }
}

// Adapted from inner workings of Sema::BuildCallExpr
Result<FuncRef, Error>
BestOverloadFunctionMatch(const std::vector<FuncRef>& candidates,
                          const std::vector<TemplateArgInfo>& explicit_types,
                          const std::vector<TemplateArgInfo>& arg_types,
                          bool is_operator /*= false*/) {
  INTEROP_TRACE(candidates, explicit_types, arg_types, is_operator);
  // Every argument has a type; a template argument has one, also a value.
  auto& S = getSema();
  auto& C = S.getASTContext();
  for (const auto& Types : {&explicit_types, &arg_types})
    for (const TemplateArgInfo& T : *Types)
      if (!IsTemplateArgument(T, C))
        return INTEROP_RETURN(UsageError::InvalidArgument);

  compat::SynthesizingCodeRAII RAII(&getInterp());
  // Errors from Sema calls outside an input would fail the next one; reset
  // them before the synthesized code is committed.
  compat::DiagnosticsEngineRAII DiagsRAII(S.getDiagnostics());

  // The overload resolution interfaces in Sema require a list of expressions.
  // However, unlike handwritten C++, we do not always have a expression.
  // Here we synthesize a placeholder expression to be able to use
  // Sema::AddOverloadCandidate. Made up expressions are fine because the
  // interface uses the list size and the expression types.
  struct WrapperExpr : public OpaqueValueExpr {
    WrapperExpr() : OpaqueValueExpr(clang::Stmt::EmptyShell()) {}
  };
  auto* Exprs = new WrapperExpr[arg_types.size()];
  llvm::SmallVector<Expr*> Args;

  Args.reserve(arg_types.size());
  size_t idx = 0;
  for (auto i : arg_types) {
    QualType Type = QualType::getFromOpaquePtr(i.m_Type);
    // XValue is an object that can be "moved" whereas PRValue is temporary
    // value. This enables overloads that require the object to be moved
    ExprValueKind ExprKind = ExprValueKind::VK_XValue;
    if (Type->isLValueReferenceType())
      ExprKind = ExprValueKind::VK_LValue;

    new (&Exprs[idx]) OpaqueValueExpr(SourceLocation::getFromRawEncoding(1),
                                      Type.getNonReferenceType(), ExprKind);
    Args.push_back(&Exprs[idx]);
    ++idx;
  }

  // Create a list of template arguments.
  llvm::SmallVector<TemplateArgument> TemplateArgs;
  TemplateArgs.reserve(explicit_types.size());
  for (auto explicit_type : explicit_types) {
    QualType ArgTy = QualType::getFromOpaquePtr(explicit_type.m_Type);
    if (explicit_type.m_IntegralValue) {
      // We have a non-TyRef template parameter. Create an integral value from
      // the string representation.
      auto Res = llvm::APSInt(explicit_type.m_IntegralValue);
      Res = Res.extOrTrunc(C.getIntWidth(ArgTy));
      TemplateArgs.push_back(TemplateArgument(C, Res, ArgTy));
    } else {
      TemplateArgs.push_back(ArgTy);
    }
  }

  TemplateArgumentListInfo ExplicitTemplateArgs{};
  for (auto TA : TemplateArgs)
    ExplicitTemplateArgs.addArgument(
        S.getTrivialTemplateArgumentLoc(TA, QualType(), SourceLocation()));

  // ensure valid point of instantiation, SFINAE trap keeps any failure soft
  SourceLocation Loc = SourceLocation::getFromRawEncoding(1);
  Sema::SFINAETrap Trap(S, /*ForValidityCheck=*/true);

  OverloadCandidateSet Overloads(
      Loc, is_operator ? OverloadCandidateSet::CandidateSetKind::CSK_Operator
                       : OverloadCandidateSet::CandidateSetKind::CSK_Normal);

  // check if this function requires the this/self argument
  auto IsCalledOnObject = [&Args](const CXXMethodDecl* CXXMD) {
    return CXXMD && !isa<CXXConstructorDecl>(CXXMD) && !CXXMD->isStatic() &&
           !Args.empty();
  };

  // Unlike Sema's lookups, DeclContext::lookup on a namespace (as used by
  // GetOperator) also returns the friend functions declared only inside its
  // classes (hidden friends), e.g. the operator== of every
  // std::allocator<T> specialization. C++ finds them only through ADL, when
  // the class declaring them is an associated class of an argument
  // ([basic.lookup.argdep]); skip the others, since checking the conversions
  // to all of them is expensive. The associated classes are only computed if
  // there is a hidden friend.
  std::optional<llvm::SmallPtrSet<const CXXRecordDecl*, 16>> AssociatedClasses;
  auto IsHiddenFriendFoundByADL = [&](const Decl* D) {
    if (D->getFriendObjectKind() != Decl::FOK_Undeclared)
      return true;
    if (!AssociatedClasses) {
      // Namespaces is required by the Sema API but unused.
      Sema::AssociatedNamespaceSet Namespaces;
      Sema::AssociatedClassSet Classes;
      S.FindAssociatedClassesAndNamespaces(Loc, Args, Namespaces, Classes);
      AssociatedClasses.emplace();
      for (const auto* RD : Classes)
        AssociatedClasses->insert(RD->getCanonicalDecl());
    }
    for (const Decl* R = D->getMostRecentDecl(); R; R = R->getPreviousDecl()) {
      if (R->getFriendObjectKind() != Decl::FOK_Undeclared)
        return true;
      const auto* RD = dyn_cast<CXXRecordDecl>(R->getLexicalDeclContext());
      if (!RD || AssociatedClasses->count(RD->getCanonicalDecl()))
        return true;
    }
    return false;
  };

  for (auto i : candidates) {
    auto* Found = unwrap<Decl>(i);
    if (!Found || !IsHiddenFriendFoundByADL(Found))
      continue;
    auto FoundDeclAccessPair =
        DeclAccessPair::make(cast<NamedDecl>(Found), Found->getAccess());
    auto* D = UnwrapUsingShadowToFunction(Found);
    // Sema calls a method only on an object of class type.
    if (IsCalledOnObject(
            dyn_cast_or_null<CXXMethodDecl>(UnwrapToFunctionDecl(D))) &&
        !Args.front()->getType()->isRecordType())
      continue;
    if (auto* CXXMD = dyn_cast<CXXMethodDecl>(D); IsCalledOnObject(CXXMD)) {
      S.AddMethodCandidate(FoundDeclAccessPair, Args.front()->getType(),
                           Args.front()->Classify(C),
                           llvm::ArrayRef<Expr*>(Args).slice(1), Overloads);
    } else if (auto* FD = dyn_cast<FunctionDecl>(D)) {
      S.AddOverloadCandidate(FD, FoundDeclAccessPair, Args, Overloads);
    } else if (auto* FTD = dyn_cast<FunctionTemplateDecl>(D)) {
      if (auto* CXXMD = dyn_cast<CXXMethodDecl>(FTD->getTemplatedDecl());
          IsCalledOnObject(CXXMD)) {
        S.AddMethodTemplateCandidate(
            FTD, FoundDeclAccessPair,
            Args.front()->getType()->getAsCXXRecordDecl(),
            &ExplicitTemplateArgs, Args.front()->getType(),
            Args.front()->Classify(C), llvm::ArrayRef<Expr*>(Args).slice(1),
            Overloads);
      } else {
        // AddTemplateOverloadCandidate is causing a memory leak
        // It is a known bug at clang
        // call stack: AddTemplateOverloadCandidate -> MakeDeductionFailureInfo
        // source:
        // https://github.com/llvm/llvm-project/blob/release/19.x/clang/lib/Sema/SemaOverload.cpp#L731-L756
        S.AddTemplateOverloadCandidate(FTD, FoundDeclAccessPair,
                                       &ExplicitTemplateArgs, Args, Overloads);
      }
    }
  }

  // Sees every candidate as deduced: with explicit template arguments, which
  // the calls above always pass, Clang 21 and later deduce when a candidate
  // is added, not after this.
  RejectErroneousSpecializations(Overloads, C);
  OverloadCandidateSet::iterator Best;
  auto res = Overloads.BestViableFunction(S, Loc, Best);
  Result<FuncRef, Error> Ret =
      res == clang::OR_Success
          ? Result<FuncRef, Error>(Best->Function)
          : MakeOverloadError(S, Overloads, res, Best, &getInterp());

  delete[] Exprs;
  return INTEROP_RETURN(std::move(Ret));
}

// Gets the AccessSpecifier of the function and checks if it is equal to
// the provided AccessSpecifier.
bool CheckMethodAccess(ConstFuncRef method, AccessSpecifier AS) {
  const auto* D = unwrap<Decl>(method);
  // Must NOT unwrap here: the using-shadow is the only carrier of the effective
  // access (e.g. `public` in the derived class), while the target only knows
  // its base access (e.g. `protected`).
  if (const auto* USD = llvm::dyn_cast_or_null<UsingShadowDecl>(D)) {
    if (llvm::isa_and_nonnull<CXXMethodDecl>(USD->getTargetDecl()))
      return USD->getAccess() == AS;
  }
  if (const auto* CXXMD = llvm::dyn_cast_or_null<CXXMethodDecl>(D)) {
    return CXXMD->getAccess() == AS;
  }

  return false;
}

bool IsMethod(ConstFuncRef method) {
  INTEROP_TRACE(method);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<clang::Decl>(method));
  if (const auto* FTD = dyn_cast_or_null<FunctionTemplateDecl>(D))
    D = FTD->getTemplatedDecl();
  return INTEROP_RETURN(dyn_cast_or_null<CXXMethodDecl>(D));
}

bool IsPublicMethod(ConstFuncRef method) {
  INTEROP_TRACE(method);
  return INTEROP_RETURN(CheckMethodAccess(method, AccessSpecifier::AS_public));
}

bool IsProtectedMethod(ConstFuncRef method) {
  INTEROP_TRACE(method);
  return INTEROP_RETURN(
      CheckMethodAccess(method, AccessSpecifier::AS_protected));
}

bool IsPrivateMethod(ConstFuncRef method) {
  INTEROP_TRACE(method);
  return INTEROP_RETURN(CheckMethodAccess(method, AccessSpecifier::AS_private));
}

bool IsConstructor(ConstFuncRef method) {
  INTEROP_TRACE(method);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<Decl>(method));
  if (const auto* FTD = dyn_cast_or_null<FunctionTemplateDecl>(D))
    return INTEROP_RETURN(IsConstructor(FTD->getTemplatedDecl()));
  return INTEROP_RETURN(llvm::isa_and_nonnull<CXXConstructorDecl>(D));
}

bool IsDestructor(ConstFuncRef method) {
  INTEROP_TRACE(method);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<Decl>(method));
  return INTEROP_RETURN(llvm::isa_and_nonnull<CXXDestructorDecl>(D));
}

bool IsStaticMethod(ConstFuncRef method) {
  INTEROP_TRACE(method);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<Decl>(method));
  if (const auto* FTD = llvm::dyn_cast_or_null<FunctionTemplateDecl>(D))
    D = FTD->getTemplatedDecl();

  if (const auto* CXXMD = llvm::dyn_cast_or_null<CXXMethodDecl>(D)) {
    return INTEROP_RETURN(CXXMD->isStatic());
  }

  return INTEROP_RETURN(false);
}

bool IsExplicit(ConstFuncRef method) {
  INTEROP_TRACE(method);
  if (!method)
    return INTEROP_RETURN(false);

  const auto* D = UnwrapUsingShadowToFunction(unwrap<Decl>(method));

  if (const auto* FTD = llvm::dyn_cast_or_null<FunctionTemplateDecl>(D))
    D = FTD->getTemplatedDecl();

  if (const auto* CD = llvm::dyn_cast_or_null<CXXConstructorDecl>(D))
    return INTEROP_RETURN(CD->isExplicit());

  if (const auto* CD = llvm::dyn_cast_or_null<CXXConversionDecl>(D))
    return INTEROP_RETURN(CD->isExplicit());

  if (const auto* DGD = llvm::dyn_cast_or_null<CXXDeductionGuideDecl>(D))
    return INTEROP_RETURN(DGD->isExplicit());

  return INTEROP_RETURN(false);
}

bool IsOperator(ConstFuncRef func) {
  INTEROP_TRACE(func);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<Decl>(func));
  if (const auto* FTD = llvm::dyn_cast_or_null<FunctionTemplateDecl>(D))
    D = FTD->getTemplatedDecl();
  if (const auto* FD = llvm::dyn_cast_or_null<FunctionDecl>(D))
    return INTEROP_RETURN(FD->isOverloadedOperator());
  return INTEROP_RETURN(false);
}

bool IsConversionOperator(ConstFuncRef func) {
  INTEROP_TRACE(func);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<Decl>(func));
  if (const auto* FTD = llvm::dyn_cast_or_null<FunctionTemplateDecl>(D))
    D = FTD->getTemplatedDecl();
  return INTEROP_RETURN(llvm::isa_and_nonnull<CXXConversionDecl>(D));
}

static Error InstantiateBody(InterpreterInfo& II, const FunctionDecl* FD,
                             void** Resolved = nullptr);

/// The name of FD's symbol; not for a constructor or a destructor, which have
/// one per kind of object.
static std::string MangledName(const FunctionDecl* FD) {
  assert(!isa<CXXConstructorDecl>(FD) && !isa<CXXDestructorDecl>(FD) &&
         "a constructor or a destructor has several symbols");
  std::string Mangled;
  compat::maybeMangleDeclName(GlobalDecl(FD), Mangled);
  return Mangled;
}

/// The address of the symbol Name in I. A symbol that is not there is
/// LookupError::NotFound with \p MissingIsNotFound, as for a name that a
/// caller asks about; else a LinkError, as for the code of a function.
static Result<void*, Error> AddressOfSymbol(compat::Interpreter& I,
                                            llvm::StringRef Name,
                                            bool MissingIsNotFound) {
  LLVMErrorCapture Capture(getInterpInfo(&I), LLVMErrorCapture::Links);
  auto AddrOrErr = compat::getSymbolAddress(I, Name);
  if (AddrOrErr)
    return llvm::jitTargetAddressToPointer<void*>(*AddrOrErr);
  llvm::Error Err = AddrOrErr.takeError();
#ifndef __EMSCRIPTEN__
  // What fails to materialize is reported to the session, in the capture.
  if (MissingIsNotFound && !Capture.hasErrors() &&
      Err.isA<llvm::orc::SymbolsNotFound>()) {
    llvm::consumeError(std::move(Err));
    return LookupError::NotFound;
  }
#else
  // The wasm executor reports a missing symbol as a plain string error.
  (void)MissingIsNotFound;
#endif
  return Capture.take(std::move(Err));
}

/// The address of the symbol of FD if the JIT of I resolves it, else null.
/// The lookup may compile the module that defines it; why that fails is
/// dropped.
static void* ResolvedSymbol(compat::Interpreter& I, const FunctionDecl* FD) {
  if (isa<CXXConstructorDecl, CXXDestructorDecl>(FD))
    return nullptr;
  return AddressOfSymbol(I, MangledName(FD), /*MissingIsNotFound=*/false)
      .value_or(nullptr);
}

/// Whether the JIT of I resolves the symbol of FD, as ResolvedSymbol().
static bool HasSymbol(compat::Interpreter& I, const FunctionDecl* FD) {
  return ResolvedSymbol(I, FD) != nullptr;
}

Result<void*, Error> GetFunctionAddress(const char* mangled_name) {
  INTEROP_TRACE(mangled_name);
  if (!mangled_name)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  return INTEROP_RETURN(
      AddressOfSymbol(getInterp(), mangled_name, /*MissingIsNotFound=*/true));
}

Result<void*, Error> GetFunctionAddress(FuncRef method) {
  INTEROP_TRACE(method);
  if (!method)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  auto* D = UnwrapUsingShadowToFunction(unwrap<Decl>(method));
  if (auto* FD = llvm::dyn_cast<FunctionDecl>(D)) {
    // A constructor or a destructor has several, for complete and base
    // objects: rejected before anything is instantiated or emitted.
    if (isa<CXXConstructorDecl, CXXDestructorDecl>(FD))
      return INTEROP_RETURN(UsageError::InvalidArgument);
    // A deleted function has no code, nor its symbol.
    if (FD->isDeleted())
      return INTEROP_RETURN(UsageError::Deleted);
    // A body that does not instantiate says why. Without the body of its
    // template, the symbol can still be there, such as from a library. The
    // JIT can resolve the symbol of an instantiation without a body here:
    // its address is the answer, with nothing to emit or look up again.
    void* Resolved = nullptr;
    if (Error E = InstantiateBody(getInterpInfo(), FD, &Resolved))
      return INTEROP_RETURN(std::move(E));
    if (Resolved)
      return INTEROP_RETURN(Resolved);
    ASTContext& C = getASTContext();
    Error CodeGenErr = Error::success();
    if (isDiscardableGVALinkage(C.GetGVALinkageForFunction(FD))) {
      LLVMErrorCapture Capture(getInterpInfo(), LLVMErrorCapture::Links);
      if (llvm::Error Err = ForceCodeGen(FD, getInterp()))
        CodeGenErr = Capture.take(std::move(Err));
    }
    // The emission also fails for what earlier input left behind; the
    // function can still be there.
    Result<void*, Error> Address = AddressOfSymbol(getInterp(), MangledName(FD),
                                                   /*MissingIsNotFound=*/false);
    if (!Address && CodeGenErr)
      return INTEROP_RETURN(std::move(CodeGenErr));
    // Unless both failed, a failed emission was of earlier input and the
    // function is there. That failure can still have kept the initializers
    // of its module from running; it is not reported.
    return INTEROP_RETURN(std::move(Address));
  }
  return INTEROP_RETURN(UsageError::InvalidArgument);
}

bool IsVirtualMethod(ConstFuncRef method) {
  INTEROP_TRACE(method);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<Decl>(method));
  if (const auto* CXXMD = llvm::dyn_cast_or_null<CXXMethodDecl>(D)) {
    return INTEROP_RETURN(CXXMD->isVirtual());
  }

  return INTEROP_RETURN(false);
}

// Whether Parent is RD or a base that shares RD's vptr (a primary base),
// whose virtual methods have their slots in the vtable that it points to.
static bool sharesVPtr(const CXXRecordDecl* Parent, const CXXRecordDecl* RD,
                       const ASTContext& C) {
  const CXXRecordDecl* Canonical = Parent->getCanonicalDecl();
  for (const CXXRecordDecl* R = RD; R;
       R = C.getASTRecordLayout(R).getPrimaryBase())
    if (R->getCanonicalDecl() == Canonical)
      return true;
  return false;
}

/// What virtualMethodSlot() returns for a method with a slot whose calls
/// also reach another slot, through a thunk.
constexpr int kSlotBehindAThunk = -2;

/// Slot of \p MD, a virtual method of a class that shares RD's vptr, in the
/// vtable that it points to, in the target ABI's layout; -1 if its slot is in
/// a vtable behind another vptr.
static int slotInPrimaryVTable(const CXXMethodDecl* MD, ASTContext& C) {
  if (C.getTargetInfo().getCXXABI().isMicrosoft()) {
    auto* VTC = llvm::cast<MicrosoftVTableContext>(C.getVTableContext());
    const MethodVFTableLocation& Loc =
        VTC->getMethodVFTableLocation(GlobalDecl(MD));
    // An override of a method of a base behind another vfptr has its slot in
    // that base's vftable only, unlike in the Itanium ABI.
    if (Loc.VBase || !Loc.VFPtrOffset.isZero())
      return -1;
    return static_cast<int>(Loc.Index);
  }
  return static_cast<int>(llvm::cast<ItaniumVTableContext>(C.getVTableContext())
                              ->getMethodVTableIndex(GlobalDecl(MD)));
}

/// Whether \p MD, of RD or of one of its primary bases, overrides a method
/// of a class that shares RD's vptr in a slot other than \p Slot.
static bool overridesThroughAnotherSlot(const CXXMethodDecl* MD,
                                        const CXXRecordDecl* RD, int Slot,
                                        ASTContext& C) {
  for (const CXXMethodDecl* O : MD->overridden_methods())
    if (sharesVPtr(O->getParent(), RD, C) &&
        (slotInPrimaryVTable(O, C) != Slot ||
         overridesThroughAnotherSlot(O, RD, Slot, C)))
      return true;
  return false;
}

// Slot index of a virtual method of RD, or of one of its primary bases, in
// the vtable that RD's vptr points to, in the target ABI's layout; -1 for
// anything else: what is not a virtual method, the destructor, a method of a
// base behind another vptr, or of a derived class. Clang's VTableContext
// yields the right index for both Itanium (after the destructor pair, when
// the destructor is virtual) and Microsoft (single deleting-dtor slot).
static int virtualMethodSlot(ConstFuncRef method, const CXXRecordDecl* RD,
                             ASTContext& C) {
  const auto* MD = llvm::dyn_cast_or_null<CXXMethodDecl>(
      UnwrapUsingShadowToFunction(unwrap<Decl>(method)));
  // The destructor has a slot per kind of destruction; the overlay hooks it
  // through on_destroy.
  if (!MD || !MD->isVirtual() || isa<CXXDestructorDecl>(MD) ||
      !sharesVPtr(MD->getParent(), RD, C))
    return -1;
  const int Slot = slotInPrimaryVTable(MD, C);
  if (Slot < 0)
    return -1;
  // A covariant override whose return type needs an adjustment has a slot of
  // its own, in the Itanium C++ ABI (2.5.2) and in the Microsoft one; the
  // slot of the method that it overrides, in the same vtable, calls it
  // through a thunk. Calls through RD reach the first slot, calls through
  // the base the second, and an overlay of either would leave the other
  // alone: neither the override nor a method whose final overrider in RD is
  // such an override is overlaid. Only a method that returns a pointer or a
  // reference can be one: the overrides of the others are not looked up.
  const clang::Type* Ret = MD->getReturnType().getTypePtr();
  if (Ret->isPointerType() || Ret->isReferenceType()) {
    if (overridesThroughAnotherSlot(MD, RD, Slot, C))
      return kSlotBehindAThunk;
    const CXXMethodDecl* Final = MD->getCorrespondingMethodInClass(RD);
    if (Final && Final != MD && slotInPrimaryVTable(Final, C) != Slot)
      return kSlotBehindAThunk;
  }
  return Slot;
}

// Number of vtable slots from the address point onward for the definition of
// a polymorphic class (the count applyVTableOverlay copies): destructor slots
// plus every virtual.
static int vtableMethodSlotCount(const CXXRecordDecl* RD, ASTContext& C) {
  if (C.getTargetInfo().getCXXABI().isMicrosoft()) {
    auto* VTC = llvm::cast<MicrosoftVTableContext>(C.getVTableContext());
    const VTableLayout& L = VTC->getVFTableLayout(RD, CharUnits::Zero());
    return (int)L.vtable_components().size();
  }
  auto* VTC = llvm::cast<ItaniumVTableContext>(C.getVTableContext());
  const VTableLayout& L = VTC->getVTableLayout(RD);
  unsigned AddrPoint = L.getAddressPointIndices()[0];
  return (int)(L.vtable_components().size() - AddrPoint);
}

// True if \c RD's vtable layout is beyond the single-vptr overlay model:
//  * any virtual base -> the primary vtable has vbase-offset entries
//    before the address point, and the virtual-base subobject carries a
//    vtable-in-derived with virtual thunks that the overlay does not
//    retarget;
//  * more than one vptr, also through the bases of a base -> the
//    subobjects behind the others have vtables that the overlay does not
//    touch, so dispatch through a pointer to one of them would silently hit
//    the original method, in either ABI.
// Returns true so MakeVTableOverlay can refuse instead of quietly
// mis-overlaying. The virtual bases are tested first: on MSVC,
// getVFTableLayout(RD, offset 0) asserts for a class without a VFTable there.
static bool hasComplexVTableLayout(const CXXRecordDecl* RD, ASTContext& C) {
  if (RD->getNumVBases() > 0)
    return true;
  if (C.getTargetInfo().getCXXABI().isMicrosoft())
    return llvm::cast<MicrosoftVTableContext>(C.getVTableContext())
               ->getVFPtrOffsets(RD)
               .size() > 1;
  return llvm::cast<ItaniumVTableContext>(C.getVTableContext())
             ->getVTableLayout(RD)
             .getNumVTables() > 1;
}

// ABI-only prefix size (excludes the hidden self-pointer slot CppInterOp
// interposes for dtor-hook routing). Itanium has 2 slots (offset-to-top,
// type_info); MSVC has 1 (complete-object-locator).
#ifdef _WIN32
constexpr int kABIPrefixSize = 1;
#else
constexpr int kABIPrefixSize = 2;
#endif
static_assert(detail::kVTableOverlayPrefixSize == kABIPrefixSize + 1,
              "public prefix size must equal ABI prefix + 1 hidden slot");

// Vtable slots hold member functions: on 32-bit MSVC that means __thiscall,
// which a free function cannot be declared as (C3865). Use a member of a
// base-less class instead; `this` is the object being destroyed. MSVC's
// deleting dtor takes (this, int flags), Itanium's D0 only `this`.
struct VTableOverlayDtorHost {
#ifdef _WIN32
  void Wrapper(int flags);
#else
  void Wrapper();
#endif
};
#ifdef _WIN32
using VTableOverlayDtorSlotFn = void (VTableOverlayDtorHost::*)(int);
#else
using VTableOverlayDtorSlotFn = void (VTableOverlayDtorHost::*)();
#endif

// A non-virtual mfp of a base-less class keeps the entry point in its first
// pointer-sized word on every ABI we target (MSVC: just the address;
// Itanium: {fnptr, adj} with adj = 0).
static VTableOverlayDtorSlotFn SlotToDtorFn(void* slot) {
  static_assert(sizeof(VTableOverlayDtorSlotFn) >= sizeof(void*));
  VTableOverlayDtorSlotFn fn{};
  std::memcpy(&fn, static_cast<void*>(&slot), sizeof(slot));
  return fn;
}
static void* DtorFnToSlot(VTableOverlayDtorSlotFn fn) {
  void* slot;
  std::memcpy(static_cast<void*>(&slot), &fn, sizeof(slot));
  return slot;
}

// Single locus for vptr reads/writes and slot arithmetic in this file;
// the public header's VTableOverlayExtraSlot covers the symmetric pun
// thunks need on the read side. The owned block layout is:
//
//   [ user extras (N) ] [ hidden self-ptr ] [ ABI prefix ] [ methods ]
//                                          ^               ^
//                            address_point - kVTableOverlayPrefixSize
//                                                          address_point
//
// The wrapper at the deleting-dtor slot recovers its VTableOverlay from
// the hidden self-ptr slot via a fixed-offset load from `this`'s vptr.
struct VTableOverlay {
  void** block;         // owned, freed in ~VTableOverlay
  void** original_vptr; // restored on caller-driven teardown
  void* inst;           // object whose vptr was replaced
  std::size_t n_extra_prefix_slots;
  bool dtor_fired = false; // wrapper started -- skip vptr restore
  // Dtor-hook fields. orig_dtor stays null when the caller passed
  // on_destroy = nullptr; the wrapper is then not installed at all.
  VTableOverlayDtorSlotFn orig_dtor = nullptr;
  VTableOverlayDtorHook cleanup = nullptr;
  void* cleanup_data = nullptr;

  VTableOverlay(void** block, void** orig_vptr, void* inst,
                std::size_t n_extra)
      : block(block), original_vptr(orig_vptr), inst(inst),
        n_extra_prefix_slots(n_extra) {
    // Stash self-pointer in the hidden slot before publishing the vptr;
    // the wrapper reads it at fire time via a fixed offset from vptr.
    *hidden_slot() = this;
    WriteVPtr(inst, address_point());
  }
  ~VTableOverlay() {
    if (!dtor_fired)
      WriteVPtr(inst, original_vptr);
    delete[] block;
  }
  VTableOverlay(const VTableOverlay&) = delete;
  VTableOverlay& operator=(const VTableOverlay&) = delete;

  void** address_point() const {
    return block + n_extra_prefix_slots + detail::kVTableOverlayPrefixSize;
  }
  VTableOverlay** hidden_slot() const {
    return reinterpret_cast<VTableOverlay**>(block + n_extra_prefix_slots);
  }

  // reinterpret_cast between function and void* is only conditionally
  // supported per [expr.reinterpret.cast]/6; memcpy is the well-defined
  // alternative on every platform CppInterOp targets.
  template <class To, class From> static To BitCastFn(From f) noexcept {
    static_assert(sizeof(To) == sizeof(From));
    To to;
    std::memcpy(&to, &f, sizeof(to));
    return to;
  }

  static void** ReadVPtr(void* inst) {
    return *reinterpret_cast<void***>(inst);
  }
  static void WriteVPtr(void* inst, void** new_vptr) {
    *reinterpret_cast<void***>(inst) = new_vptr;
  }
};

// Wrapper installed in the deleting-dtor slot when MakeVTableOverlay was
// called with a non-null on_destroy. Recovers the owning VTableOverlay
// from `this`'s vptr (hidden-slot fixed-offset load) and runs the
// callback BEFORE the original destructor: the object is alive at that
// point so the callback can inspect it, and after the original
// deleting-destructor returns memory has been freed.
#ifdef _WIN32
void VTableOverlayDtorHost::Wrapper(int flags) {
#else
void VTableOverlayDtorHost::Wrapper() {
#endif
  void** vptr = VTableOverlay::ReadVPtr(this);
  VTableOverlay* ov = *reinterpret_cast<VTableOverlay**>(
      vptr - detail::kVTableOverlayPrefixSize);
  // Snapshot orig_dtor before user code runs: a misbehaving callback
  // that destroys the overlay must not strand the C++ destructor.
  auto orig_dtor = ov->orig_dtor;
  ov->dtor_fired = true;
  if (ov->cleanup)
    ov->cleanup(this, ov->cleanup_data);
#ifdef _WIN32
  (this->*orig_dtor)(flags);
#else
  (this->*orig_dtor)();
#endif
}

// Minimum slot count from the address point that the overlay takes, also
// without on_destroy: as many as the destructor of a class with a virtual
// one has, Itanium's pair (D1 + D0), 2 slots, or Microsoft's single deleting
// destructor. The overlay was made for such classes; a smaller vtable, as of
// a class whose only virtual function is not its destructor (Itanium), is
// refused, untried.
#ifdef _WIN32
constexpr int kMinVTableMethodSlots = 1;
#else
constexpr int kMinVTableMethodSlots = 2;
#endif

// Reflection-free pointer surgery: copy inst's vtable, overwrite slots with
// fns, install the copy and return a DRef owning it. The slot indices and
// count are resolved from reflection by the caller (MakeVTableOverlay).
// n_extra_prefix_slots prepends nullptr-initialized void* slots before the
// ABI prefix; the caller stashes per-instance data there and thunks read it
// via vptr[-(kPrefix + 1 + i)].
static VTableOverlay* applyVTableOverlay(void* inst, int total_method_slots,
                                         const int* slots, void* const* fns,
                                         std::size_t n,
                                         std::size_t n_extra_prefix_slots) {
  if (!inst || total_method_slots < kMinVTableMethodSlots)
    return nullptr;
  for (std::size_t i = 0; i < n; ++i) {
    if (slots[i] < 0 || slots[i] >= total_method_slots)
      return nullptr;
  }

  // Total block size = N user extras + 1 hidden self-ptr + ABI prefix
  // + total_method_slots. The published vtable's address point is at
  // block + n_extra_prefix_slots + detail::kVTableOverlayPrefixSize.
  constexpr int kPrefix = detail::kVTableOverlayPrefixSize;
  const std::size_t total = n_extra_prefix_slots + kPrefix + total_method_slots;

  void** orig_vptr = VTableOverlay::ReadVPtr(inst);
  // Zero-init so user-extra slots are nullptr (callers will populate).
  // The hidden slot at block[n_extra_prefix_slots] is filled by the
  // VTableOverlay ctor below. The memcpy then copies the original ABI
  // prefix + methods into the remaining region.
  void** block = new void*[total]();
  std::memcpy(block + n_extra_prefix_slots + 1, orig_vptr - kABIPrefixSize,
              (kABIPrefixSize + total_method_slots) * sizeof(void*));

  for (std::size_t i = 0; i < n; ++i)
    block[n_extra_prefix_slots + kPrefix + slots[i]] = fns[i];

  // Per-instance install: the new vptr is written into *this* object only.
  // Other live and future instances of the same TyRef continue to use the
  // class's original vtable; ~VTableOverlay restores `inst`'s vptr.
  return new VTableOverlay(block, orig_vptr, inst, n_extra_prefix_slots);
}

// Itanium emits the destructor pair (D1, D0) at slots 0 and 1; the
// deleting-dtor (D0) at slot 1 is the path operator-delete takes for
// heap-allocated objects -- the relevant hook for cppyy / binding proxies
// whose Python wrapper drop triggers `delete cppobj`. MSVC emits a single
// deleting dtor at slot 0.
#ifdef _WIN32
constexpr int kDeletingDtorSlot = 0;
#else
constexpr int kDeletingDtorSlot = 1;
#endif

// True if kDeletingDtorSlot, which on_destroy patches, holds RD's deleting
// destructor. It holds a user method if the destructor is not virtual, and
// another entry if a virtual function is declared before the destructor.
static bool hasDeletingDtorAtFixedSlot(const CXXRecordDecl* RD, ASTContext& C) {
  ArrayRef<VTableComponent> Slots;
  if (C.getTargetInfo().getCXXABI().isMicrosoft()) {
    auto* VTC = llvm::cast<MicrosoftVTableContext>(C.getVTableContext());
    Slots = VTC->getVFTableLayout(RD, CharUnits::Zero()).vtable_components();
    // The vftable points past its RTTI entry, which leads the layout.
    if (!Slots.empty() && Slots.front().isRTTIKind())
      Slots = Slots.drop_front();
  } else {
    auto* VTC = llvm::cast<ItaniumVTableContext>(C.getVTableContext());
    const VTableLayout& L = VTC->getVTableLayout(RD);
    Slots = L.vtable_components().drop_front(L.getAddressPointIndices()[0]);
  }
  return Slots.size() > kDeletingDtorSlot &&
         Slots[kDeletingDtorSlot].getKind() ==
             VTableComponent::CK_DeletingDtorPointer;
}

Result<VTableOverlay*>
MakeVTableOverlay(void* inst, ConstDeclRef base, const ConstFuncRef* methods,
                  void* const* overlay_fns, std::size_t n_overlays,
                  std::size_t n_extra_prefix_slots,
                  VTableOverlayDtorHook on_destroy, void* cleanup_data) {
  INTEROP_TRACE(inst, base, methods, overlay_fns, n_overlays,
                n_extra_prefix_slots, on_destroy, cleanup_data);
  if (!inst || !base || (n_overlays && (!methods || !overlay_fns)))
    return INTEROP_RETURN(UsageError::InvalidArgument);
  // A null function would crash the next virtual call through its slot.
  if (llvm::is_contained(llvm::ArrayRef<void*>(overlay_fns, n_overlays),
                         nullptr))
    return INTEROP_RETURN(UsageError::InvalidArgument);
  const auto* RD = llvm::dyn_cast<CXXRecordDecl>(unwrap<Decl>(base));
  if (!RD)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  RD = RD->getDefinition();
  if (!RD)
    return INTEROP_RETURN(UsageError::Incomplete);
  if (!RD->isPolymorphic())
    return INTEROP_RETURN(UsageError::InvalidArgument);
  // Of the class, which need not be of the active interpreter.
  ASTContext& C = RD->getASTContext();
  // Refuse layouts the single-primary-vptr overlay cannot fully express,
  // so the caller cannot silently produce mis-dispatching objects. Must run
  // before vtableMethodSlotCount: on MSVC, getVFTableLayout(RD, offset 0)
  // asserts when a virtual-inheritance class has no VFTable at that offset.
  if (hasComplexVTableLayout(RD, C))
    return INTEROP_RETURN(UsageError::Unsupported);
  if (on_destroy && !hasDeletingDtorAtFixedSlot(RD, C))
    return INTEROP_RETURN(UsageError::Unsupported);

  // A vtable smaller than the slots of a virtual destructor is refused, also
  // without on_destroy (kMinVTableMethodSlots).
  int total_method_slots = vtableMethodSlotCount(RD, C);
  if (total_method_slots < kMinVTableMethodSlots)
    return INTEROP_RETURN(UsageError::Unsupported);

  llvm::SmallVector<int, 8> slots;
  slots.reserve(n_overlays);
  for (std::size_t i = 0; i < n_overlays; ++i) {
    int slot = virtualMethodSlot(methods[i], RD, C);
    if (slot == kSlotBehindAThunk)
      return INTEROP_RETURN(UsageError::Unsupported);
    // Null, or no slot of the primary vtable (see virtualMethodSlot): not
    // virtual, the destructor, behind another vptr, or of a derived class.
    if (slot < 0)
      return INTEROP_RETURN(UsageError::InvalidArgument);
    slots.push_back(slot);
  }
  auto* ov = applyVTableOverlay(inst, total_method_slots, slots.data(),
                                overlay_fns, n_overlays,
                                n_extra_prefix_slots);
  assert(ov && "inst, the slot count and every slot were checked");

  // Optional dtor hook: capture the original D0 (already copied into
  // the block), wire the hook fields on the overlay, then publish the
  // wrapper at the deleting-dtor slot. Ordering matters -- the fields
  // must be set before the wrapper is reachable, otherwise a concurrent
  // destruction could fire the wrapper with stale state.
  if (on_destroy) {
    void** vptr = ov->address_point();
    ov->orig_dtor = SlotToDtorFn(vptr[kDeletingDtorSlot]);
    ov->cleanup = on_destroy;
    ov->cleanup_data = cleanup_data;
    vptr[kDeletingDtorSlot] = DtorFnToSlot(&VTableOverlayDtorHost::Wrapper);
  }

  return INTEROP_RETURN(ov);
}

void DestroyVTableOverlay(VTableOverlay* overlay) {
  INTEROP_TRACE(overlay);
  delete overlay; // ~VTableOverlay restores vptr if dtor hasn't fired.
  return INTEROP_VOID_RETURN();
}

void GetDatamembers(DeclRef DRef, std::vector<DeclRef>& datamembers) {
  INTEROP_TRACE(DRef, INTEROP_OUT(datamembers));
  auto* D = unwrap<Decl>(DRef);

  if (auto* CXXRD = llvm::dyn_cast_or_null<CXXRecordDecl>(D)) {
    getSema().ForceDeclarationOfImplicitMembers(CXXRD);
    if (CXXRD->hasDefinition())
      CXXRD = CXXRD->getDefinition();

    llvm::SmallVector<RecordDecl::decl_iterator, 2> stack_begin;
    llvm::SmallVector<RecordDecl::decl_iterator, 2> stack_end;
    stack_begin.push_back(CXXRD->decls_begin());
    stack_end.push_back(CXXRD->decls_end());
    while (!stack_begin.empty()) {
      if (stack_begin.back() == stack_end.back()) {
        stack_begin.pop_back();
        stack_end.pop_back();
        continue;
      }
      Decl* D = *(stack_begin.back());
      if (auto* FD = llvm::dyn_cast<FieldDecl>(D)) {
        if (FD->isAnonymousStructOrUnion()) {
          if (const auto* RT = FD->getType()->getAs<RecordType>()) {
            if (auto* CXXRD = llvm::dyn_cast<CXXRecordDecl>(RT->getDecl())) {
              stack_begin.back()++;
              stack_begin.push_back(CXXRD->decls_begin());
              stack_end.push_back(CXXRD->decls_end());
              continue;
            }
          }
        }
        datamembers.push_back(D);

      } else if (auto* USD = llvm::dyn_cast<UsingShadowDecl>(D)) {
        if (llvm::isa<FieldDecl>(USD->getTargetDecl()))
          datamembers.push_back(USD);
      }
      stack_begin.back()++;
    }
  }
  return INTEROP_VOID_RETURN();
}

void GetStaticDatamembers(ConstDeclRef DRef,
                          std::vector<DeclRef>& datamembers) {
  INTEROP_TRACE(DRef, INTEROP_OUT(datamembers));
  GetClassDecls<VarDecl>(DRef, datamembers);
  return INTEROP_VOID_RETURN();
}

void GetEnumConstantDatamembers(ConstDeclRef DRef,
                                std::vector<DeclRef>& datamembers,
                                bool include_enum_class) {
  INTEROP_TRACE(DRef, INTEROP_OUT(datamembers), include_enum_class);
  std::vector<DeclRef> EDs;
  GetClassDecls<EnumDecl>(DRef, EDs);
  // enumerator_begin() loads the enumerators, which may deserialize them.
  compat::SynthesizingCodeRAII RAII(&getInterp());
  for (DeclRef i : EDs) {
    auto* ED = unwrap<EnumDecl>(i);

    bool is_class_tagged = ED->isScopedUsingClassTag();
    if (is_class_tagged && !include_enum_class)
      continue;

    std::copy(ED->enumerator_begin(), ED->enumerator_end(),
              std::back_inserter(datamembers));
  }
  return INTEROP_VOID_RETURN();
}

Result<DeclRef> LookupDatamember(const std::string& name, ConstDeclRef parent) {
  INTEROP_TRACE(name, parent);
  clang::DeclContext* Within;
  // As for GetNamed: not a scope, such as a variable.
  if (!LookupScopeOf(parent, Within))
    return INTEROP_RETURN(UsageError::InvalidArgument);

  compat::SynthesizingCodeRAII RAII(&getInterp());
  Sema& S = getSema();
  clang::LookupResult R(S, &S.Context.Idents.get(name), SourceLocation(),
                        Sema::LookupOrdinaryName,
                        RedeclarationKind::ForVisibleRedeclaration);
  CppInternal::utils::Lookup::Named(&S, R, Within);
  if (R.empty())
    return INTEROP_RETURN(LookupError::NotFound);
  R.resolveKind();
  // A set of functions is not a data member, as a single function is not.
  if (R.isOverloadedResult())
    return INTEROP_RETURN(LookupError::WrongKind);
  if (R.isAmbiguous())
    return INTEROP_RETURN(LookupError::Ambiguous);
  // getFoundDecl() needs a single result. Not one: an unresolved
  // using-declaration of a member of a dependent base, in the pattern of a
  // class template (GetTemplatedDecl), names no declaration yet.
  if (!R.isSingleResult())
    return INTEROP_RETURN(LookupError::WrongKind);
  auto* FD = llvm::dyn_cast<clang::FieldDecl>(R.getFoundDecl());
  if (!FD)
    return INTEROP_RETURN(LookupError::WrongKind);
  return INTEROP_RETURN(DeclRef(FD));
}

bool IsLambdaClass(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(false);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  compat::SynthesizingCodeRAII RAII(&getInterp());
  if (auto* CXXRD = QT->getAsCXXRecordDecl()) {
    return INTEROP_RETURN(CXXRD->isLambda());
  }
  return INTEROP_RETURN(false);
}

TypeRef GetVariableType(ConstDeclRef var) {
  INTEROP_TRACE(var);
  const auto* D = unwrap<Decl>(var);

  if (const auto* DD = llvm::dyn_cast_or_null<DeclaratorDecl>(D)) {
    QualType QT = DD->getType();

    // For an array of unknown bound (e.g. `extern std::string arr[];`),
    // prefer the defining declaration's complete type, which carries the
    // actual dimension.
    if (QT->isIncompleteArrayType()) {
      if (const auto* VD = llvm::dyn_cast<VarDecl>(DD)) {
        if (const VarDecl* Def = VD->getDefinition())
          QT = Def->getType();
      }
    }

    // Check if the TyRef is a typedef TyRef
    if (QT->isTypedefNameType()) {
      return INTEROP_RETURN(QT.getAsOpaquePtr());
    }

    // Else, return the canonical TyRef
    QT = QT.getCanonicalType();
    return INTEROP_RETURN(QT.getAsOpaquePtr());
  }

  if (const auto* ECD = llvm::dyn_cast_or_null<EnumConstantDecl>(D))
    return INTEROP_RETURN(ECD->getType().getAsOpaquePtr());

  return INTEROP_RETURN(nullptr);
}

// Lay an evaluated constant array initializer out contiguously in
// ASTContext-owned memory (stable for the interpreter's lifetime) and return
// its address. Integral element types only; anything else returns 0 so the
// caller falls back to the regular JIT lookup/codegen path. Cache is the
// per-interpreter ConstArrayValueStore, so repeated queries return the same
// address instead of re-evaluating and re-allocating on every call.
static intptr_t
MaterializeConstArrayValue(ASTContext& C, const VarDecl* VD, const APValue& Val,
                           llvm::DenseMap<const VarDecl*, intptr_t>& Cache) {
  const clang::ArrayType* AT =
      Val.isArray() ? C.getAsArrayType(VD->getType()) : nullptr;
  const uint64_t EltBytes =
      AT ? C.getTypeSizeInChars(AT->getElementType()).getQuantity() : 0;
  const size_t Count = AT ? Val.getArraySize() : 0;
  if (!EltBytes || !Count ||
      Count > std::numeric_limits<uint32_t>::max() / EltBytes)
    return 0;
  QualType EltTy = AT->getElementType();

  // The buffer lives in the ASTContext bump allocator for the interpreter's
  // lifetime, so re-laying out on every call would hand out unstable
  // addresses (unlike the scalar path, which returns the cached APValue
  // storage) and grow the allocator unboundedly.
  auto [It, Inserted] = Cache.try_emplace(VD->getCanonicalDecl(), 0);
  if (!Inserted)
    return It->second;

  uint8_t* Buf = static_cast<uint8_t*>(C.Allocate(
      EltBytes * Count, (unsigned)C.getTypeAlignInChars(EltTy).getQuantity()));
  for (size_t I = 0; I < Count; ++I) {
    const APValue* Elt = nullptr;
    if (I < Val.getArrayInitializedElts())
      Elt = &Val.getArrayInitializedElt(I);
    else if (Val.hasArrayFiller())
      Elt = &Val.getArrayFiller();
    if (!Elt || !Elt->isInt())
      return 0; // cached 0: not fully evaluable, fall back to the JIT path
    const llvm::APInt& Int = Elt->getInt();
    // The raw layout only works if the APInt fills the element exactly;
    // padded storage like _BitInt(24) (4-byte storage, 3-byte APInt) would
    // trip StoreIntToMemory's width assert in assertions-enabled builds.
    if (Int.getBitWidth() != EltBytes * 8)
      return 0;
    llvm::StoreIntToMemory(Int, Buf + (I * EltBytes), (unsigned)EltBytes);
  }
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
  It->second = reinterpret_cast<intptr_t>(Buf);
  return It->second;
}

static Result<intptr_t, Error>
GetVariableOffset(compat::Interpreter& I, Decl* D, CXXRecordDecl* BaseCXXRD) {
  assert(D && (isa<FieldDecl, IndirectFieldDecl, VarDecl>(D)) &&
         "checked by caller");
  // A member of what depends on template parameters, such as of the pattern
  // of a class template, has no layout and no address: also a static data
  // member, whose initializer can be value-dependent. Namespace scope never
  // is.
  const DeclContext* DC = D->getDeclContext();
  if (!DC->isFileContext() && DC->isDependentContext())
    return UsageError::InvalidArgument;
  // Compared with the canonical declarations of the classes below.
  if (BaseCXXRD)
    BaseCXXRD = BaseCXXRD->getCanonicalDecl();

  auto& C = I.getSema().getASTContext();

  // A member of an anonymous struct or union, as lookup finds it. At
  // namespace scope the anonymous union is a variable: add the offsets of
  // the fields that lead to the member to its address. In a class, the walk
  // below adds the offsets of the anonymous objects that hold the field.
  if (auto* IFD = llvm::dyn_cast<IndirectFieldDecl>(D)) {
    if (VarDecl* VD = IFD->getVarDecl()) {
      Result<intptr_t, Error> Var = GetVariableOffset(I, VD, nullptr);
      if (!Var)
        return Var;
      intptr_t Addr = *Var;
      for (NamedDecl* ND : llvm::drop_begin(IFD->chain()))
        Addr +=
            C.toCharUnitsFromBits(C.getFieldOffset(llvm::cast<FieldDecl>(ND)))
                .getQuantity();
      return Addr;
    }
    D = IFD->getAnonField();
  }

  if (auto* FD = llvm::dyn_cast<FieldDecl>(D)) {
    clang::RecordDecl* FieldParentRecordDecl = FD->getParent();
    // An invalid class has no layout (one that depends on template
    // parameters is refused above).
    if (FieldParentRecordDecl->isInvalidDecl())
      return UsageError::InvalidArgument;
    compat::SynthesizingCodeRAII RAII(&getInterp());
    intptr_t offset = C.toCharUnitsFromBits(C.getFieldOffset(FD)).getQuantity();
    while (FieldParentRecordDecl->isAnonymousStructOrUnion()) {
      clang::RecordDecl* anon = FieldParentRecordDecl;
      FieldParentRecordDecl = llvm::dyn_cast<RecordDecl>(anon->getParent());
      // An anonymous union at namespace scope is a variable, not a field:
      // its members are found as such (IndirectFieldDecl).
      if (!FieldParentRecordDecl)
        return UsageError::InvalidArgument;
      // Nor has an invalid class that holds the anonymous one a layout.
      if (FieldParentRecordDecl->isInvalidDecl())
        return UsageError::InvalidArgument;
      for (auto F = FieldParentRecordDecl->field_begin();
           F != FieldParentRecordDecl->field_end(); ++F) {
        const auto* RT = F->getType()->getAs<RecordType>();
        if (!RT)
          continue;
        if (anon == RT->getDecl()) {
          FD = *F;
          break;
        }
      }
      offset += C.toCharUnitsFromBits(C.getFieldOffset(FD)).getQuantity();
    }
    if (BaseCXXRD && BaseCXXRD != FieldParentRecordDecl->getCanonicalDecl()) {
      // FD belongs to some class C, and BaseCXXRD must derive from C: the
      // offset of the C subobject in it is added, along the one path there.
      // A parent that depends on template parameters has no layout either.
      if (BaseCXXRD->isDependentContext())
        return UsageError::InvalidArgument;
      const auto* FieldClass = dyn_cast<CXXRecordDecl>(FieldParentRecordDecl);
      const CXXRecordDecl* Derived = GetCXXRecordDefinition(BaseCXXRD);
      if (!FieldClass || !Derived)
        return UsageError::InvalidArgument;
#if defined(__GNUC__) && !defined(__clang__) && defined(__SANITIZE_ADDRESS__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#endif
      // As in GetBaseClassOffset.
      CXXBasePaths Paths(/*FindAmbiguities=*/true, /*RecordPaths=*/true,
                         /*DetectVirtual=*/true);
#if defined(__GNUC__) && !defined(__clang__) && defined(__SANITIZE_ADDRESS__)
#pragma GCC diagnostic pop
#endif
      if (!Derived->isDerivedFrom(FieldClass, Paths))
        return UsageError::InvalidArgument;
      // Several C subobjects have no one offset, as for GetBaseClassOffset.
      // getCanonicalType(QualType) is static only from LLVM 22.
      const QualType FieldClassTy = compat::GetTypeFromDecl(FieldClass);
      // NOLINTNEXTLINE(readability-static-accessed-through-instance)
      if (Paths.isAmbiguous(C.getCanonicalType(FieldClassTy)))
        return LookupError::Ambiguous;
      // The offset of a virtual base, also one on the way to C, depends on
      // the most derived object.
      if (Paths.getDetectedVirtual())
        return UsageError::Unsupported;
      for (const CXXBasePathElement& Step : Paths.front())
        offset +=
            C.getASTRecordLayout(Step.Class)
                .getBaseClassOffset(Step.Base->getType()->getAsCXXRecordDecl())
                .getQuantity();
    }
    return offset;
  }

  if (auto* VD = llvm::dyn_cast<VarDecl>(D)) {
    InterpreterInfo& II = getInterpInfo(&I);
    auto GD = GlobalDecl(VD);
    std::string mangledName;
    // No loaded binary defines a variable without external linkage. A symbol
    // of the same spelling that one exports is not this variable.
    void* address = nullptr;
    if (VD->hasExternalFormalLinkage()) {
      compat::maybeMangleDeclName(GD, mangledName);
      address = llvm::sys::DynamicLibrary::SearchForAddressOfSymbol(
          mangledName.c_str());
    }

    // Instantiate an available inline definition before a lookup falls back
    // to the heavier library symbol resolution. Leave externally supplied
    // template variables on the normal lookup path, including explicit
    // instantiation declarations. This address request odr-uses this member,
    // not the other member definitions.
    if (!address && !VD->hasInit()) {
      if (VarDecl* Def = VD->getDefinition(); Def && Def->hasInit()) {
        VD = Def;
      } else if (VarDecl* Pattern = VD->getTemplateInstantiationPattern()) {
        const VarDecl* PatternDef = Pattern->getDefinition();
        if (PatternDef &&
            (PatternDef->isInline() || PatternDef->isConstexpr()) &&
            VD->getTemplateSpecializationKindForInstantiation() !=
                TSK_ExplicitInstantiationDeclaration) {
          {
            compat::SynthesizingCodeRAII RAII(&I);
            // A definition that does not instantiate says why.
            compat::DiagnosticsEngineRAII DiagsRAII(
                I.getSema().getDiagnostics());
            if (Error E = InstantiateOnce(VD, [&] {
                  I.getSema().InstantiateVariableDefinition(SourceLocation(),
                                                            VD);
                }))
              return E;
          }
          if (VarDecl* Def = VD->getDefinition())
            VD = Def;
        }
      }
    }

    // A const variable whose constant initializer is in the AST: serve the
    // evaluated value before the JIT lookup. This must stay *after* the
    // search in the loaded binaries above: a symbol that a binary does
    // export keeps its real address. A missed lookup falls through to the
    // symbol autoloader, which scans and parses every library on the
    // search path, even for members that can be resolved from the AST.
    if (!address) {
      const VarDecl* InitVD = VD->hasInit() ? VD : VD->getDefinition();
      if (InitVD && InitVD->hasInit() &&
          !InitVD->getType().isVolatileQualified() &&
          (InitVD->isConstexpr() || InitVD->getType().isConstQualified())) {
        if (const APValue* val = InitVD->evaluateValue()) {
          if (InitVD->getType()->isIntegralOrEnumerationType())
            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
            return reinterpret_cast<intptr_t>(val->getInt().getRawData());
          if (intptr_t ArrAddr = MaterializeConstArrayValue(
                  C, InitVD, *val, II.ConstArrayValueStore))
            return ArrAddr;
        }
      }
    }

    // Non-integral constexpr members (e.g. std::string_view) need real
    // storage. Emit an available discardable-ODR definition before asking
    // the JIT for its address, rather than searching libraries for a symbol
    // whose definition is still deferred. The helper's transaction must
    // commit before the lookup below.
    // What fails to compile or link from here on is the error, also in the
    // emission of a deferred definition.
    LLVMErrorCapture Capture(II, LLVMErrorCapture::Links);
    bool EmittedBeforeLookup = false;
    if (!address && VD->getDefinition() &&
        !II.MaterializedODRVariables.contains(VD->getCanonicalDecl()) &&
        C.GetGVALinkageForVariable(VD) == GVA_DiscardableODR)
      EmittedBeforeLookup = EmitVariableViaOdrUse(I, VD);

    // Leave the emitted definition to the final lookup below: inside an open
    // transaction (e.g. ROOT's) it is not committed yet, so looking it up
    // here would miss and invoke the autoloader.
    if (!address && !EmittedBeforeLookup)
      address = I.getAddressOfGlobal(GD);
    if (!address) {
      if (!VD->hasInit()) {
        // The initializer feeding the constexpr fast path below may live on
        // an already-parsed out-of-line definition (a non-template class's
        // static data member, e.g. std::partial_ordering::less): prefer it,
        // with no Sema work at all. Only a variable instantiated from a
        // template can need Sema::InstantiateVariableDefinition — and
        // without an instantiation pattern that call dereferences a null
        // VarDecl in release builds.
        if (VarDecl* Def = VD->getDefinition()) {
          VD = Def;
        } else if (VD->getTemplateInstantiationPattern()) {
          compat::SynthesizingCodeRAII RAII(&I);
          // As above: a definition that does not instantiate says why.
          compat::DiagnosticsEngineRAII DiagsRAII(I.getSema().getDiagnostics());
          if (Error E = InstantiateOnce(VD, [&] {
                I.getSema().InstantiateVariableDefinition(SourceLocation(), VD);
              }))
            return E;
          if (VarDecl* Inst = VD->getDefinition())
            VD = Inst;
        }
      }
      if (VD->hasInit() &&
          (VD->isConstexpr() || VD->getType().isConstQualified())) {
        if (const APValue* val = VD->evaluateValue()) {
          if (VD->getType()->isIntegralOrEnumerationType()) {
            return (intptr_t)val->getInt().getRawData();
          }
        }
      }
    }
    llvm::Error CodeGenErr = [&]() -> llvm::Error {
      if (address || EmittedBeforeLookup)
        return llvm::Error::success();
      auto Linkage = C.GetGVALinkageForVariable(VD);
      // Odr-use emission only for discardable-ODR entities (inline/constexpr
      // statics) — the class the used-list crash traced to. Internal-linkage
      // variables cannot be odr-used from a later PTU (module-local symbol:
      // the reference duplicates or misses the entity), and an
      // available-externally definition would not be emitted by a mere
      // reference; both stay on the stock UsedAttr path.
      if (isDiscardableGVALinkage(Linkage) &&
          (Linkage != GVA_DiscardableODR || !EmitVariableViaOdrUse(I, VD)))
        return ForceCodeGen(VD, I);
      return llvm::Error::success();
    }();
    if (mangledName.empty())
      compat::maybeMangleDeclName(GD, mangledName);
    // The emission also fails for what earlier input left behind; the
    // variable can still be there.
    auto VDAorErr = compat::getSymbolAddress(I, StringRef(mangledName));
    if (!VDAorErr) {
      // Why the emission failed says more than the lookup.
      if (CodeGenErr) {
        llvm::consumeError(VDAorErr.takeError());
        return Capture.take(std::move(CodeGenErr));
      }
      return Capture.take(VDAorErr.takeError());
    }
    // Found, so a failed emission was of earlier input: the variable is
    // there. That failure can still have kept the initializers of its
    // module, and so the variable's own initialization, from running. It is
    // not returned, and what Clang reported for it is not printed; what the
    // session reported is not known to be of this call (drop()).
    if (CodeGenErr) {
      llvm::consumeError(std::move(CodeGenErr));
      Capture.drop();
    }
    if (EmittedBeforeLookup)
      II.MaterializedODRVariables.insert(VD->getCanonicalDecl());
    return (intptr_t)jitTargetAddressToPointer<void*>(VDAorErr.get());
  }

  llvm_unreachable("a field or a variable");
}

Result<intptr_t, Error> GetVariableOffset(ConstDeclRef var,
                                          ConstDeclRef parent) {
  INTEROP_TRACE(var, parent);
  if (!var)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  // The internal overload may trigger JIT materialization — logically const.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
  auto* D = const_cast<Decl*>(unwrap<Decl>(var));
  if (!isa<FieldDecl, IndirectFieldDecl, VarDecl>(D))
    return INTEROP_RETURN(UsageError::InvalidArgument);
  // A class, also through a typedef.
  CXXRecordDecl* RD = nullptr;
  if (parent)
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
    RD = const_cast<CXXRecordDecl*>(llvm::dyn_cast<CXXRecordDecl>(
        GetUnderlyingScopeImpl(unwrap<Decl>(parent))));
  // The parent of a field, also of one that lookup finds in an anonymous
  // union of a class, is a class; for any other variable it is only the
  // scope it was found in.
  const auto* IFD = dyn_cast<IndirectFieldDecl>(D);
  if (parent && !RD && (isa<FieldDecl>(D) || (IFD && !IFD->getVarDecl())))
    return INTEROP_RETURN(UsageError::InvalidArgument);
  return INTEROP_RETURN(GetVariableOffset(getInterp(), D, RD));
}

// Check if the Access Specifier of the variable matches the provided value.
bool CheckVariableAccess(ConstDeclRef var, AccessSpecifier AS) {
  const auto* D = unwrap<Decl>(var);
  return D && D->getAccess() == AS;
}

bool IsPublicVariable(ConstDeclRef var) {
  INTEROP_TRACE(var);
  return INTEROP_RETURN(CheckVariableAccess(var, AccessSpecifier::AS_public));
}

bool IsProtectedVariable(ConstDeclRef var) {
  INTEROP_TRACE(var);
  return INTEROP_RETURN(
      CheckVariableAccess(var, AccessSpecifier::AS_protected));
}

bool IsPrivateVariable(ConstDeclRef var) {
  INTEROP_TRACE(var);
  return INTEROP_RETURN(CheckVariableAccess(var, AccessSpecifier::AS_private));
}

bool IsStaticVariable(ConstDeclRef var) {
  INTEROP_TRACE(var);
  const auto* D = unwrap<Decl>(var);
  if (llvm::isa_and_nonnull<VarDecl>(D)) {
    return INTEROP_RETURN(true);
  }

  return INTEROP_RETURN(false);
}

bool IsConstVariable(ConstDeclRef var) {
  INTEROP_TRACE(var);
  const auto* D = unwrap<clang::Decl>(var);

  if (const auto* VD = llvm::dyn_cast_or_null<ValueDecl>(D)) {
    return INTEROP_RETURN(VD->getType().isConstQualified());
  }

  return INTEROP_RETURN(false);
}

bool IsRecordType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(false);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(QT->isRecordType());
}

bool IsPODType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);

  if (QT.isNull())
    return INTEROP_RETURN(false);

  return INTEROP_RETURN(QT.isPODType(getASTContext()));
}

bool IsIntegerType(ConstTypeRef TyRef, Signedness* s) {
  INTEROP_TRACE(TyRef, s);
  if (!TyRef)
    return INTEROP_RETURN(false);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  if (!QT->hasIntegerRepresentation())
    return INTEROP_RETURN(false);
  if (s) {
    *s = QT->hasSignedIntegerRepresentation() ? Signedness::kSigned
                                              : Signedness::kUnsigned;
  }
  return INTEROP_RETURN(true);
}

bool IsFloatingType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(false);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(QT->hasFloatingRepresentation());
}

bool IsSameType(ConstTypeRef type_a, ConstTypeRef type_b) {
  INTEROP_TRACE(type_a, type_b);
  if (!type_a || !type_b)
    return INTEROP_RETURN(false);
  QualType QT1 = QualType::getFromOpaquePtr(type_a.data);
  QualType QT2 = QualType::getFromOpaquePtr(type_b.data);
  return INTEROP_RETURN(getASTContext().hasSameType(QT1, QT2));
}

bool IsFunctionConversion(ConstTypeRef from, ConstTypeRef to) {
  INTEROP_TRACE(from, to);
  if (!from || !to)
    return INTEROP_RETURN(false);
  QualType From = QualType::getFromOpaquePtr(from.data);
  QualType To = QualType::getFromOpaquePtr(to.data);
  return INTEROP_RETURN(getSema().IsFunctionConversion(From, To));
}

bool IsPointerType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(false);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(QT->isPointerType());
}

bool IsVoidPointerType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(false);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(QT->isVoidPointerType());
}

TypeRef GetPointeeType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!IsPointerType(TyRef))
    return INTEROP_RETURN(nullptr);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(QT->getPointeeType().getAsOpaquePtr());
}

bool IsReferenceType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(false);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(QT->isReferenceType());
}

ValueKind GetValueKind(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(ValueKind::None);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  if (QT->isRValueReferenceType())
    return INTEROP_RETURN(ValueKind::RValue);
  if (QT->isLValueReferenceType())
    return INTEROP_RETURN(ValueKind::LValue);
  return INTEROP_RETURN(ValueKind::None);
}

TypeRef GetPointerType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(nullptr);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(getASTContext().getPointerType(QT).getAsOpaquePtr());
}

TypeRef GetReferencedType(ConstTypeRef TyRef, bool rvalue) {
  INTEROP_TRACE(TyRef, rvalue);
  if (!TyRef)
    return INTEROP_RETURN(nullptr);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  if (rvalue)
    return INTEROP_RETURN(
        getASTContext().getRValueReferenceType(QT).getAsOpaquePtr());
  return INTEROP_RETURN(
      getASTContext().getLValueReferenceType(QT).getAsOpaquePtr());
}

TypeRef GetNonReferenceType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!IsReferenceType(TyRef))
    return INTEROP_RETURN(nullptr);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(QT.getNonReferenceType().getAsOpaquePtr());
}

TypeRef GetUnderlyingType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(nullptr);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  QT = QT->getCanonicalTypeUnqualified();

  // Recursively remove array dimensions
  while (QT->isArrayType())
    QT = QualType(QT->getArrayElementTypeNoTypeQual(), 0);

  // Recursively reduce pointer depth till we are left with a pointerless
  // TyRef.
  for (auto PT = QT->getPointeeType(); !PT.isNull();
       PT = QT->getPointeeType()) {
    QT = PT;
  }
  QT = QT->getCanonicalTypeUnqualified();
  return INTEROP_RETURN(QT.getAsOpaquePtr());
}

/// The name of \p QT as C++ spells it, fully qualified.
static std::string TypeAsString(QualType QT) {
  PrintingPolicy Policy(getASTContext().getPrintingPolicy());
  Policy.Bool = true;               // Print bool instead of _Bool.
  Policy.SuppressTagKeyword = true; // Do not print `class std::string`.
  Policy.Suppress_Elab = true;
  Policy.FullyQualifiedName = true;
  return QT.getAsString(Policy);
}

std::string GetTypeAsString(ConstTypeRef var) {
  INTEROP_TRACE(var);
  return INTEROP_RETURN(TypeAsString(QualType::getFromOpaquePtr(var.data)));
}

TypeRef GetCanonicalType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(nullptr);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  return INTEROP_RETURN(QT.getCanonicalType().getAsOpaquePtr());
}

bool HasTypeQualifier(ConstTypeRef TyRef, QualKind qual) {
  INTEROP_TRACE(TyRef, qual);
  if (!TyRef)
    return INTEROP_RETURN(false);

  QualType QT = QualType::getFromOpaquePtr(TyRef.data);
  if (qual & QualKind::Const) {
    if (!QT.isConstQualified())
      return INTEROP_RETURN(false);
  }
  if (qual & QualKind::Volatile) {
    if (!QT.isVolatileQualified())
      return INTEROP_RETURN(false);
  }
  if (qual & QualKind::Restrict) {
    if (!QT.isRestrictQualified())
      return INTEROP_RETURN(false);
  }
  return INTEROP_RETURN(true);
}

TypeRef RemoveTypeQualifier(ConstTypeRef TyRef, QualKind qual) {
  INTEROP_TRACE(TyRef, qual);
  if (!TyRef)
    return INTEROP_RETURN(nullptr);

  auto QT = QualType(QualType::getFromOpaquePtr(TyRef.data));
  if (qual & QualKind::Const)
    QT.removeLocalConst();
  if (qual & QualKind::Volatile)
    QT.removeLocalVolatile();
  if (qual & QualKind::Restrict)
    QT.removeLocalRestrict();
  return INTEROP_RETURN(QT.getAsOpaquePtr());
}

TypeRef AddTypeQualifier(ConstTypeRef TyRef, QualKind qual) {
  INTEROP_TRACE(TyRef, qual);
  if (!TyRef)
    return INTEROP_RETURN(nullptr);

  auto QT = QualType(QualType::getFromOpaquePtr(TyRef.data));
  if (qual & QualKind::Const) {
    if (!QT.isConstQualified())
      QT.addConst();
  }
  if (qual & QualKind::Volatile) {
    if (!QT.isVolatileQualified())
      QT.addVolatile();
  }
  if (qual & QualKind::Restrict) {
    if (!QT.isRestrictQualified())
      QT.addRestrict();
  }
  return INTEROP_RETURN(QT.getAsOpaquePtr());
}

// Registers all permutations of a word set
static void RegisterPerms(llvm::StringMap<QualType>& Map, QualType QT,
                          llvm::SmallVectorImpl<llvm::StringRef>& Words) {
  std::sort(Words.begin(), Words.end());
  do {
    std::string Key;
    for (size_t i = 0; i < Words.size(); ++i) {
      if (i > 0)
        Key += ' ';
      Key += Words[i].str();
    }
    Map[Key] = QT;
  } while (std::next_permutation(Words.begin(), Words.end()));
}
ALLOW_ACCESS(ASTContext, Types, llvm::SmallVector<clang::Type*, 0>);
static void PopulateBuiltinMap(ASTContext& Context) {
  const PrintingPolicy Policy(Context.getLangOpts());
  auto& BuiltinMap = GetInterpreters().back().BuiltinMap;
  const auto& Types = ACCESS(Context, Types);

  for (clang::Type* T : Types) {
    auto* BT = llvm::dyn_cast<BuiltinType>(T);
    if (!BT || BT->isPlaceholderType())
      continue;

    QualType QT(BT, 0);
    std::string Name = QT.getAsString(Policy);
    if (Name.empty() || Name[0] == '<')
      continue;

    // Initial entry (e.g., "int", "unsigned long")
    BuiltinMap[Name] = QT;

    llvm::SmallVector<llvm::StringRef, 4> Words;
    llvm::StringRef(Name).split(Words, ' ', -1, false);

    bool hasInt = false;
    bool hasSigned = false;
    bool hasUnsigned = false;
    bool hasChar = false;
    bool isModifiable = false;

    for (auto W : Words) {
      if (W == "int")
        hasInt = true;
      else if (W == "signed")
        hasSigned = true;
      else if (W == "unsigned")
        hasUnsigned = true;
      else if (W == "char")
        hasChar = true;

      if (W == "long" || W == "short" || hasInt)
        isModifiable = true;
    }

    // Skip things like 'float' or 'double' that aren't combined
    if (!isModifiable && !hasUnsigned && !hasSigned)
      continue;

    // Register base permutations (e.g., "long long" or "unsigned int")
    if (Words.size() > 1)
      RegisterPerms(BuiltinMap, QT, Words);

    // Expansion: Add "int" suffix where missing (e.g., "short" -> "short int")
    if (!hasInt && !hasChar) {
      auto WithInt = Words;
      WithInt.push_back("int");
      RegisterPerms(BuiltinMap, QT, WithInt);

      // If we are adding 'int', we should also try adding 'signed'
      // to cover cases like "short" -> "signed short int"
      if (!hasSigned && !hasUnsigned) {
        auto WithBoth = WithInt;
        WithBoth.push_back("signed");
        RegisterPerms(BuiltinMap, QT, WithBoth);
      }
    }

    // Expansion: Add "signed" prefix
    // (e.g., "int" -> "signed int", "long" -> "signed long")
    if (!hasSigned && !hasUnsigned) {
      auto WithSigned = Words;
      WithSigned.push_back("signed");
      RegisterPerms(BuiltinMap, QT, WithSigned);
    }
  }

  // Explicit global synonym
  BuiltinMap["signed"] = Context.IntTy;
  BuiltinMap["unsigned"] = Context.UnsignedIntTy;
}
static QualType findBuiltinType(llvm::StringRef typeName) {
  llvm::StringMap<QualType>& BuiltinMap = GetInterpreters().back().BuiltinMap;
  // The context is needed only the first time.
  if (BuiltinMap.empty())
    PopulateBuiltinMap(getASTContext());

  // Fast Lookup
  auto It = BuiltinMap.find(typeName);
  if (It != BuiltinMap.end())
    return It->second;

  return QualType(); // Return null if not a builtin
}
static std::optional<QualType> GetTypeInternal(const Decl* D) {
  if (!D)
    return {};
  // Even though typedefs derive from TypeDecl, their getTypeForDecl()
  // returns a nullptr.
  if (const auto* TND = llvm::dyn_cast_or_null<TypedefNameDecl>(D))
    return TND->getUnderlyingType();

  if (const auto* VD = dyn_cast<ValueDecl>(D))
    return VD->getType();

  if (const auto* TD = llvm::dyn_cast_or_null<TypeDecl>(D))
    return compat::GetTypeFromDecl(TD);

  return {};
}

Result<TypeRef> GetType(const std::string& name,
                        ConstDeclRef parent /*= nullptr*/) {
  INTEROP_TRACE(name, parent);
  // As for GetNamed: an empty name names nothing, whatever the parent.
  if (name.empty())
    return INTEROP_RETURN(LookupError::NotFound);
  // As for GetNamed, also for a built-in name: a parent that is not a scope
  // has none.
  clang::DeclContext* Within;
  if (!LookupScopeOf(parent, Within))
    return INTEROP_RETURN(UsageError::InvalidArgument);
  QualType builtin = findBuiltinType(name);
  if (!builtin.isNull())
    return INTEROP_RETURN(TypeRef(builtin.getAsOpaquePtr()));

  Result<DeclRef> Named = GetNamedIn(name, Within);
  if (!Named)
    return INTEROP_RETURN(Named.error());
  std::optional<QualType> QT = GetTypeInternal(unwrap<Decl>(*Named));
  if (QT && !QT->isNull())
    return INTEROP_RETURN(TypeRef(QT->getAsOpaquePtr()));
  return INTEROP_RETURN(LookupError::WrongKind);
}

TypeRef GetComplexType(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  if (!TyRef)
    return INTEROP_RETURN(nullptr);
  QualType QT = QualType::getFromOpaquePtr(TyRef.data);

  return INTEROP_RETURN(getASTContext().getComplexType(QT).getAsOpaquePtr());
}

TypeRef GetTypeFromScope(ConstDeclRef DRef) {
  INTEROP_TRACE(DRef);
  if (!DRef)
    return INTEROP_RETURN(nullptr);

  if (auto QT = GetTypeInternal(unwrap<Decl>(DRef)))
    return INTEROP_RETURN(QT->getAsOpaquePtr());

  return INTEROP_RETURN(nullptr);
}

// Internal functions that are not needed outside the library are
// encompassed in an anonymous namespace as follows.
namespace {
static unsigned long long gWrapperSerial = 0LL;

enum EReferenceType { kNotReference, kLValueReference, kRValueReference };

// Start of JitCall Helper Functions

#define DEBUG_TYPE "jitcall"

// FIXME: Use that routine throughout CallFunc's port in places such as
// make_narg_call.
inline void indent(std::ostringstream& buf, int indent_level) {
  static const std::string kIndentString("   ");
  for (int i = 0; i < indent_level; ++i)
    buf << kIndentString;
}

/// \p Err, a checked success on entry, is why the code does not compile,
/// where the interpreter says; a null return with no \p Err is explained by
/// the active capture.
void* compile_wrapper(compat::Interpreter& I, const std::string& wrapper_name,
                      const std::string& wrapper, bool withAccessControl,
                      llvm::Error& Err) {
  LLVM_DEBUG(dbgs() << "Compiling '" << wrapper_name << "'\n");
#ifdef CPPINTEROP_USE_CLING
  // cling says nothing more than what the capture has.
  (void)Err;
  return I.compileFunction(wrapper_name, wrapper, false /*ifUnique*/,
                           withAccessControl);
#else
  return I.compileFunction(wrapper_name, wrapper, false /*ifUnique*/,
                           withAccessControl, Err);
#endif
}

void get_type_as_string(QualType QT, std::string& type_name, ASTContext& C,
                        PrintingPolicy Policy) {
  // TODO: Implement cling desugaring from utils::AST
  //       cling::utils::Transform::GetPartiallyDesugaredType()
  // Desugar template type alias specializations (e.g. std::enable_if_t,
  // std::remove_cvref_t). Their printed form can carry expression-level
  // template arguments (variable-template references, SFINAE predicates)
  // that PrintingPolicy::FullyQualifiedName does not propagate into, so the
  // emitted text may reference identifiers like `is_constructible_v` without
  // the `std::` qualifier and fail to compile in the wrapper. Regular
  // typedefs (e.g. std::string) keep their sugared name.
  while (const auto* TST = QT->getAs<TemplateSpecializationType>()) {
    if (!TST->isTypeAlias())
      break;
    QT = TST->desugar();
  }
  if (!QT->isTypedefNameType() || QT->isBuiltinType())
    QT = QT.getDesugaredType(C);
  Policy.Suppress_Elab = true;
  Policy.SuppressTagKeyword = !QT->isEnumeralType();
  Policy.FullyQualifiedName = true;
  Policy.UsePreferredNames = false;
  QT.getAsStringInternal(type_name, Policy);
}

static void GetDeclName(const clang::Decl* D, ASTContext& Context,
                        std::string& name) {
  // Helper to extract a fully qualified name from a Decl
  PrintingPolicy Policy(Context.getPrintingPolicy());
  Policy.SuppressTagKeyword = true;
  Policy.SuppressUnwrittenScope = true;
  Policy.PrintAsCanonical = true;
  if (const auto* TD = dyn_cast<TypeDecl>(D)) {
    // This is a class, struct, or union member.
    QualType QT;
    if (const auto* Typedef = dyn_cast<const TypedefDecl>(TD)) {
      // Handle the typedefs to anonymous types.
      QT = Typedef->getTypeSourceInfo()->getType();
    } else
      QT = compat::GetTypeFromDecl(TD);
    get_type_as_string(QT, name, Context, Policy);
  } else if (const auto* ND = dyn_cast<NamedDecl>(D)) {
    // This is a namespace member.
    raw_string_ostream stream(name);
    ND->getNameForDiagnostic(stream, Policy, /*Qualified=*/true);
    stream.flush();
  }
}

void collect_type_info(const FunctionDecl* FD, QualType& QT,
                       std::ostringstream& typedefbuf,
                       std::ostringstream& callbuf, std::string& type_name,
                       EReferenceType& refType, bool& isPointer,
                       int indent_level, bool forArgument) {
  //
  //  Collect information about the TyRef of a function parameter
  //  needed for building the wrapper function.
  //
  ASTContext& C = FD->getASTContext();
  PrintingPolicy Policy(C.getPrintingPolicy());
  Policy.Suppress_Elab = true;
  refType = kNotReference;
  if (QT->isRecordType()) {
    if (forArgument) {
      get_type_as_string(QT, type_name, C, Policy);
      return;
    }
    if (auto* CXXRD = QT->getAsCXXRecordDecl()) {
      if (CXXRD->isLambda()) {
        std::string fn_name;
        llvm::raw_string_ostream stream(fn_name);
        Policy.FullyQualifiedName = true;
        Policy.SuppressUnwrittenScope = true;
        FD->getNameForDiagnostic(stream, Policy,
                                 /*Qualified=*/false);
        type_name = "__internal_CppInterOp::function<decltype(" + fn_name +
                    ")>::result_type";
        return;
      }
    }
  }
  if (QT.getNonReferenceType()->isFunctionPointerType() ||
      QT.getNonReferenceType()->isFunctionProtoType()) {
    clang::QualType NRQT = QT.getNonReferenceType();
    std::string fp_typedef_name;
    {
      std::ostringstream nm;
      nm << "FP" << gWrapperSerial++;
      type_name = nm.str();
      raw_string_ostream OS(fp_typedef_name);
      NRQT.print(OS, Policy, type_name);
      OS.flush();
    }

    indent(typedefbuf, indent_level);

    typedefbuf << "typedef " << fp_typedef_name << ";\n";

    if (QT->isRValueReferenceType())
      refType = kRValueReference;
    else
      refType = kLValueReference;
    return;
  } else if (QT->isMemberPointerType()) {
    std::string mp_typedef_name;
    {
      std::ostringstream nm;
      nm << "MP" << gWrapperSerial++;
      type_name = nm.str();
      raw_string_ostream OS(mp_typedef_name);
      QT.print(OS, Policy, type_name);
      OS.flush();
    }

    indent(typedefbuf, indent_level);

    typedefbuf << "typedef " << mp_typedef_name << ";\n";
    return;
  } else if (QT->isPointerType()) {
    isPointer = true;
    QT = cast<clang::PointerType>(QT.getCanonicalType())->getPointeeType();
  } else if (QT->isReferenceType()) {
    if (QT->isRValueReferenceType())
      refType = kRValueReference;
    else
      refType = kLValueReference;
    QT = cast<ReferenceType>(QT.getCanonicalType())->getPointeeType();
  }
  // Fall through for the array TyRef to deal with reference/pointer ro array
  // TyRef.
  if (QT->isArrayType()) {
    std::string ar_typedef_name;
    {
      std::ostringstream ar;
      ar << "AR" << gWrapperSerial++;
      type_name = ar.str();
      raw_string_ostream OS(ar_typedef_name);
      QT.print(OS, Policy, type_name);
      OS.flush();
    }
    indent(typedefbuf, indent_level);
    typedefbuf << "typedef " << ar_typedef_name << ";\n";
    return;
  }
  get_type_as_string(QT, type_name, C, Policy);
}

bool IsCopyConstructorDeleted(QualType QT) {
  CXXRecordDecl* RD = QT->getAsCXXRecordDecl();
  if (!RD) {
    // For types that are not C++ records (such as PODs), we assume that they
    // are copyable, ie their copy constructor is not deleted.
    return false;
  }

  RD = GetCXXRecordDefinition(RD);
  if (!RD)
    return false;

  if (RD->hasSimpleCopyConstructor())
    return false;

  for (auto* Ctor : RD->ctors())
    if (Ctor->isCopyConstructor())
      return Ctor->isDeleted();

  // The return value is somewhat arbitrary: we did not see a deleted copy
  // ctor. The user will be told if the generated code doesn't compile.
  return false;
}

void make_narg_ctor(const FunctionDecl* FD, const unsigned N,
                    std::ostringstream& typedefbuf, std::ostringstream& callbuf,
                    const std::string& class_name, int indent_level,
                    bool array = false) {
  // Make a code string that follows this pattern:
  //
  // ClassName(args...)
  //    OR
  // ClassName[nary] // array of objects
  //

  if (array)
    callbuf << class_name << "[nary]";
  else
    callbuf << class_name;

  // We cannot pass initialization parameters if we call array new
  if (N && !array) {
    callbuf << "(";
    for (unsigned i = 0U; i < N; ++i) {
      const ParmVarDecl* PVD = FD->getParamDecl(i);
      QualType Ty = PVD->getType();
      QualType QT = Ty.getCanonicalType();
      std::string type_name;
      EReferenceType refType = kNotReference;
      bool isPointer = false;
      collect_type_info(FD, QT, typedefbuf, callbuf, type_name, refType,
                        isPointer, indent_level, true);
      if (i) {
        callbuf << ',';
        if (i % 2) {
          callbuf << ' ';
        } else {
          callbuf << "\n";
          indent(callbuf, indent_level);
        }
      }
      if (refType != kNotReference) {
        callbuf << "(" << type_name.c_str()
                << (refType == kLValueReference ? "&" : "&&") << ")*("
                << type_name.c_str() << "*)args[" << i << "]";
      } else if (isPointer) {
        callbuf << "*(" << type_name.c_str() << "**)args[" << i << "]";
      } else {
        // By-value construction: Figure out if the type can be
        // copy-constructed. This is tricky and cannot be done in a fully
        // reliable way, also because std::vector<T> always defines a copy
        // constructor, even if the type T is only moveable. As a heuristic, we
        // only check if the copy constructor is deleted, or would be if
        // implicit.
        bool Move = IsCopyConstructorDeleted(QT);
        if (Move)
          callbuf << "static_cast<" << type_name << "&&>(";
        callbuf << "*(" << type_name.c_str() << "*)args[" << i << "]";
        if (Move)
          callbuf << ")";
      }
    }
    callbuf << ")";
  }
  // This can be zero or default-initialized
  else if (const auto* CD = dyn_cast<CXXConstructorDecl>(FD);
           CD && CD->isDefaultConstructor() && !array) {
    callbuf << "()";
  }
}

const DeclContext* get_non_transparent_decl_context(const FunctionDecl* FD) {
  const auto* DC = FD->getDeclContext();
  while (DC->isTransparentContext()) {
    DC = DC->getParent();
    assert(DC && "All transparent contexts should have a parent!");
  }
  return DC;
}

void make_narg_call(const FunctionDecl* FD, const std::string& return_type,
                    const unsigned N, std::ostringstream& typedefbuf,
                    std::ostringstream& callbuf, const std::string& class_name,
                    int indent_level) {
  //
  // Make a code string that follows this pattern:
  //
  // ((<class>*)obj)-><method>(*(<arg-i-TyRef>*)args[i], ...)
  //

  // Sometimes it's necessary that we cast the function we want to call
  // first to its explicit function TyRef before calling it. This is supposed
  // to prevent that we accidentally ending up in a function that is not
  // the one we're supposed to call here (e.g. because the C++ function
  // lookup decides to take another function that better fits). This method
  // has some problems, e.g. when we call a function with default arguments
  // and we don't provide all arguments, we would fail with this pattern.
  // Same applies with member methods which seem to cause parse failures
  // even when we supply the object parameter. Therefore we only use it in
  // cases where we know it works and set this variable to true when we do.

  // true if not a overloaded operators or the overloaded operator is call
  // operator
  bool op_flag = !FD->isOverloadedOperator() ||
                 FD->getOverloadedOperator() == clang::OO_Call;

  bool ShouldCastFunction = !isa<CXXMethodDecl>(FD) &&
                            N == FD->getNumParams() && op_flag &&
                            !FD->isTemplateInstantiation();
  if (ShouldCastFunction) {
    callbuf << "(";
    callbuf << "(";
    callbuf << return_type << " (&)";
    {
      callbuf << "(";
      for (unsigned i = 0U; i < N; ++i) {
        if (i) {
          callbuf << ',';
          if (i % 2) {
            callbuf << ' ';
          } else {
            callbuf << "\n";
            indent(callbuf, indent_level + 1);
          }
        }
        const ParmVarDecl* PVD = FD->getNonObjectParameter(i);
        QualType Ty = PVD->getType();
        QualType QT = Ty.getCanonicalType();
        std::string arg_type;
        ASTContext& C = FD->getASTContext();
        get_type_as_string(QT, arg_type, C, C.getPrintingPolicy());
        callbuf << arg_type;
      }
      if (FD->isVariadic())
        callbuf << ", ...";
      callbuf << ")";
    }

    callbuf << ")";
  }

  if (const auto* MD = dyn_cast<CXXMethodDecl>(FD)) {
    // This is a class, struct, or union member.
    // An rvalue-ref-qualified method must be called on an rvalue: bind the
    // receiver with static_cast<T&&>. Covers `f() &&` and `this T&&` (the
    // latter leaves getRefQualifier() == RQ_None).
    bool rvalue_ref = MD->getRefQualifier() == clang::RQ_RValue ||
                      (MD->hasCXXExplicitFunctionObjectParameter() &&
                       MD->getParamDecl(0)->getType()->isRValueReferenceType());
    if (rvalue_ref)
      callbuf << "static_cast<" << class_name << "&&>(*(" << class_name
              << "*)obj).";
    else if (MD->isConst())
      callbuf << "((const " << class_name << "*)obj)->";
    else
      callbuf << "((" << class_name << "*)obj)->";

    if (op_flag)
      callbuf << class_name << "::";
  } else if (isa<NamedDecl>(get_non_transparent_decl_context(FD))) {
    // This is a namespace member.
    if (op_flag || N <= 1)
      callbuf << class_name << "::";
  }
  //   callbuf << fMethod->Name() << "(";
  {
    std::string name;
    {
      std::string complete_name;
      llvm::raw_string_ostream stream(complete_name);
      PrintingPolicy PP = FD->getASTContext().getPrintingPolicy();
      PP.FullyQualifiedName = true;
      PP.SuppressUnwrittenScope = true;
      PP.Suppress_Elab = true;
      FD->getNameForDiagnostic(stream, PP,
                               /*Qualified=*/false);
      name = complete_name;

      // A template parameter pack that is not the last template parameter
      // greedily consumes every explicit template argument, so a
      // specialization of such a template cannot be named with its full
      // argument list: the arguments meant for the parameters after the pack
      // (consecutive packs, or defaulted SFINAE parameters such as
      // `template <typename... Args, typename V = T,
      //            enable_if_t<..., bool> = false>`) would end up in the pack
      // and the call would fail to compile. Spell only the arguments up to and
      // including the pack, and leave the parameters after it to deduction
      // from the casted wrapper arguments and to their defaults.
      std::string simple_name = FD->getNameAsString();
      if (FD->isTemplateInstantiation() && FD->getPrimaryTemplate()) {
        const auto* FTDecl =
            llvm::dyn_cast<FunctionTemplateDecl>(FD->getPrimaryTemplate());
        const TemplateArgumentList* TAL = FD->getTemplateSpecializationArgs();
        if (FTDecl && TAL) {
          auto* templateParms = FTDecl->getTemplateParameters();
          for (size_t iParam = 0, nParams = templateParms->size();
               iParam + 1 < nParams && iParam < TAL->size(); ++iParam) {
            if (!templateParms->getParam(iParam)->isTemplateParameterPack())
              continue;
            std::string truncated_name = simple_name;
            llvm::raw_string_ostream truncated_stream(truncated_name);
            clang::printTemplateArgumentList(
                truncated_stream, TAL->asArray().slice(0, iParam + 1), PP);
            name = truncated_stream.str();
            break;
          }
        }
      }
      if (FD->isOverloadedOperator())
        name = simple_name;
    }
    if (op_flag || N <= 1)
      callbuf << name;
  }
  if (ShouldCastFunction)
    callbuf << ")";

  callbuf << "(";
  for (unsigned i = 0U; i < N; ++i) {
    const ParmVarDecl* PVD = FD->getNonObjectParameter(i);
    QualType Ty = PVD->getType();
    QualType QT = Ty.getCanonicalType();
    std::string type_name;
    EReferenceType refType = kNotReference;
    bool isPointer = false;
    collect_type_info(FD, QT, typedefbuf, callbuf, type_name, refType,
                      isPointer, indent_level, true);

    if (i) {
      if (op_flag) {
        callbuf << ", ";
      } else {
        callbuf << ' '
                << clang::getOperatorSpelling(FD->getOverloadedOperator())
                << ' ';
      }
    }

    CXXRecordDecl* rtdecl = QT->getAsCXXRecordDecl();
    if (refType != kNotReference) {
      callbuf << "(" << type_name.c_str()
              << (refType == kLValueReference ? "&" : "&&") << ")*("
              << type_name.c_str() << "*)args[" << i << "]";
    } else if (isPointer) {
      callbuf << "*(" << type_name.c_str() << "**)args[" << i << "]";
    } else if (rtdecl && IsCopyConstructorDeleted(QT)) {
      // By-value construction; this may either copy or move, but there is no
      // information here in terms of intent. Thus, simply assume that the
      // intent is to move if there is no viable copy constructor (ie. if the
      // code would otherwise fail to even compile).

      // Move construction as needed for classes (note that this is
      // implicit). Emit `std::move`'s expansion directly rather than the
      // name: a cast to T&& is the definition of std::move for
      // non-reference T ([utility.swap]), and this avoids pulling
      // <utility> into the user's TU just to obtain the name. It also
      // sidesteps the `getSema().getStdNamespace()->lookup(...)` call,
      // which dereferences a nullptr when no `std::` has been parsed
      // yet in this interpreter's TU.
      callbuf << "static_cast<" << type_name.c_str() << "&&>(*("
              << type_name.c_str() << "*)args[" << i << "])";
    } else {
      // pointer falls back to non-pointer case; the argument preserves
      // the "pointerness" (i.e. doesn't reference the value).
      callbuf << "*(" << type_name.c_str() << "*)args[" << i << "]";
    }
  }
  callbuf << ")";
}

void make_narg_ctor_with_return(const FunctionDecl* FD, const unsigned N,
                                const std::string& class_name,
                                std::ostringstream& buf, int indent_level) {
  // Make a code string that follows this pattern:
  //
  // Array new if nary has been passed, and nargs is 0 (must be default ctor)
  // if (nary) {
  //    (*(ClassName**)ret) = (obj) ? new (*(ClassName**)ret) ClassName[nary] :
  //    new ClassName[nary];
  //   }
  // else {
  //    (*(ClassName**)ret) = (obj) ? new (*(ClassName**)ret) ClassName(args...)
  //    : new ClassName(args...);
  //   }
  {
    std::ostringstream typedefbuf;
    std::ostringstream callbuf;
    //
    //  Write the return value assignment part.
    //
    indent(callbuf, indent_level);
    const auto* CD = dyn_cast<CXXConstructorDecl>(FD);

    // Activate this block only if array new is possible
    // if (nary) {
    //    (*(ClassName**)ret) = (obj) ? new (*(ClassName**)ret) ClassName[nary]
    //    : new ClassName[nary];
    //   }
    // else {
    if (CD->isDefaultConstructor()) {
      callbuf << "if (nary > 1) {\n";
      indent(callbuf, indent_level);
      callbuf << "(*(" << class_name << "**)ret) = ";
      // Use ::new to construct in the arena: a class-scope operator new
      // (e.g. a custom allocator with no matching placement form) would
      // otherwise hide the global placement operator new.
      callbuf << "(is_arena) ? ::new (*(" << class_name << "**)ret) ";
      make_narg_ctor(FD, N, typedefbuf, callbuf, class_name, indent_level,
                     true);

      callbuf << ": new ";
      //
      //  Write the actual expression.
      //
      make_narg_ctor(FD, N, typedefbuf, callbuf, class_name, indent_level,
                     true);
      //
      //  End the new expression statement.
      //
      callbuf << ";\n";
      indent(callbuf, indent_level);
      callbuf << "}\n";
      callbuf << "else {\n";
    }

    // Standard branch:
    // (*(ClassName**)ret) = (obj) ? new (*(ClassName**)ret) ClassName(args...)
    // : new ClassName(args...);
    indent(callbuf, indent_level);
    callbuf << "(*(" << class_name << "**)ret) = ";
    // ::new for the same reason as in the array branch above.
    callbuf << "(is_arena) ? ::new (*(" << class_name << "**)ret) ";
    make_narg_ctor(FD, N, typedefbuf, callbuf, class_name, indent_level);

    callbuf << ": new ";
    //
    //  Write the actual expression.
    //
    make_narg_ctor(FD, N, typedefbuf, callbuf, class_name, indent_level);
    //
    //  End the new expression statement.
    //
    callbuf << ";\n";
    indent(callbuf, --indent_level);
    if (CD->isDefaultConstructor())
      callbuf << "}\n";
#if __has_feature(memory_sanitizer)
    // Outside the if/else so the array-new (nary > 1) and single-new
    // branches are both covered.
    indent(callbuf, indent_level);
    callbuf << "__msan_unpoison(*(void**)ret, sizeof(" << class_name
            << ") * (nary > 1 ? nary : 1));\n";
#endif

    //
    //  Output the whole new expression and return statement.
    //
    buf << typedefbuf.str() << callbuf.str();
  }
}

// A wrapper can only name a type whose spelling is reachable from file
// scope: the head of the sugared name and every record enclosing it must be
// public, and decltype/typeof sugar is spelled as its expression, whose
// names may only resolve in the declaring scope. Builtins and compound types
// keep the status quo.
bool isWrapperSpellable(QualType QT) {
  for (const clang::Type* T = QT.getTypePtr();;) {
    if (isa<DecltypeType, TypeOfExprType>(T))
      return false;
    if (isa<TypedefType, RecordType>(T))
      break;
    QualType Next = T->getLocallyUnqualifiedSingleStepDesugaredType();
    if (Next.getTypePtr() == T)
      break;
    T = Next.getTypePtr();
  }
  const NamedDecl* D = nullptr;
  if (const auto* TT = QT->getAs<TypedefType>())
    D = TT->getDecl();
  else if (const auto* RD = QT->getAsRecordDecl())
    D = RD;
  while (D) {
    if (D->getAccess() != AS_public && D->getAccess() != AS_none)
      return false;
    D = llvm::dyn_cast<NamedDecl>(D->getDeclContext());
  }
  return true;
}

// The type the wrapper spells for QT: the first reachable spelling when
// desugaring QT one step at a time, or QT unchanged when there is none. A
// typedef nested in a private helper class desugars to the type it names;
// a public typedef of a private class is reachable as written and stays,
// and its canonical type could not be spelled at all.
QualType getWrapperSpellableType(QualType QT) {
  const ASTContext& C = getASTContext();
  for (QualType T = QT;;) {
    if (isWrapperSpellable(T))
      return T;
    QualType Next = T.getSingleStepDesugaredType(C);
    if (Next == T)
      return QT;
    T = Next;
  }
}

void make_narg_call_with_return(compat::Interpreter& I, const FunctionDecl* FD,
                                const unsigned N, const std::string& class_name,
                                std::ostringstream& buf, int indent_level) {
  // Make a code string that follows this pattern:
  //
  // if (ret) {
  //    new (ret) (return_type) ((class_name*)obj)->func(args...);
  // }
  // else {
  //    (void)(((class_name*)obj)->func(args...));
  // }
  //
  if (const auto* CD = dyn_cast<CXXConstructorDecl>(FD)) {
    if (N <= 1 && CD->isInheritingConstructor()) {
      auto SpecMemKind = I.getCI()->getSema().getSpecialMember(
          CD->getInheritedConstructor().getConstructor());
      if ((N == 0 && SpecMemKind == CXXSpecialMemberKind::DefaultConstructor) ||
          (N == 1 && (SpecMemKind == CXXSpecialMemberKind::CopyConstructor ||
                      SpecMemKind == CXXSpecialMemberKind::MoveConstructor))) {
        // Using declarations cannot inject special members; do not call
        // them as such. This might happen by using `Base(Base&, int = 12)`,
        // which is fine to be called as `Derived d(someBase, 42)` but not
        // as copy constructor of `Derived`.
        return;
      }
    }
    make_narg_ctor_with_return(FD, N, class_name, buf, indent_level);
    return;
  }
  QualType QT = getWrapperSpellableType(FD->getReturnType());
  if (QT->isVoidType()) {
    std::ostringstream typedefbuf;
    std::ostringstream callbuf;
    indent(callbuf, indent_level);
    make_narg_call(FD, "void", N, typedefbuf, callbuf, class_name,
                   indent_level);
    callbuf << ";\n";
    indent(callbuf, indent_level);
    callbuf << "return;\n";
    buf << typedefbuf.str() << callbuf.str();
  } else {
    indent(buf, indent_level);

    std::string type_name;
    EReferenceType refType = kNotReference;
    bool isPointer = false;

    std::ostringstream typedefbuf;
    std::ostringstream callbuf;

    collect_type_info(FD, QT, typedefbuf, callbuf, type_name, refType,
                      isPointer, indent_level, false);

    buf << typedefbuf.str();

    buf << "if (ret) {\n";
    ++indent_level;
    {
      //
      //  Write the placement part of the placement new.
      //
      indent(callbuf, indent_level);
      // ::new so that a class-scope operator new cannot hide the global
      // placement form used to construct the return value in `ret`.
      callbuf << "::new (ret) ";
      //
      //  Write the TyRef part of the placement new.
      //
      callbuf << "(" << type_name.c_str();
      if (refType != kNotReference) {
        callbuf << "*) (&";
        type_name += "&";
      } else if (isPointer) {
        callbuf << "*) (";
        type_name += "*";
      } else {
        callbuf << ") (";
      }
      //
      //  Write the actual function call.
      //
      make_narg_call(FD, type_name, N, typedefbuf, callbuf, class_name,
                     indent_level);
      //
      //  End the placement new.
      //
      callbuf << ");\n";
#if __has_feature(memory_sanitizer)
      indent(callbuf, indent_level);
      callbuf << "__msan_unpoison(ret, sizeof(" << type_name << "));\n";
#endif
      indent(callbuf, indent_level);
      callbuf << "return;\n";
      //
      //  Output the whole placement new expression and return statement.
      //
      buf << typedefbuf.str() << callbuf.str();
    }
    --indent_level;
    indent(buf, indent_level);
    buf << "}\n";
    indent(buf, indent_level);
    buf << "else {\n";
    ++indent_level;
    {
      std::ostringstream typedefbuf;
      std::ostringstream callbuf;
      indent(callbuf, indent_level);
      callbuf << "(void)(";
      make_narg_call(FD, type_name, N, typedefbuf, callbuf, class_name,
                     indent_level);
      callbuf << ");\n";
      indent(callbuf, indent_level);
      callbuf << "return;\n";
      buf << typedefbuf.str() << callbuf.str();
    }
    --indent_level;
    indent(buf, indent_level);
    buf << "}\n";
  }
}

// The number of arguments a wrapper of FD takes, at least and at most. A
// C++23 explicit object parameter is bound via the `obj->` receiver of the
// emitted member call, not from the args[] array (see make_narg_call). Clang
// synthesizes an inheriting constructor without default arguments; calls
// through it use those of the inherited constructor. The checks of a JitCall
// count the same way.
std::pair<unsigned, unsigned> getWrapperArity(const FunctionDecl* FD) {
  unsigned MinArgs = FD->getMinRequiredExplicitArguments();
  const auto* CD = dyn_cast<CXXConstructorDecl>(FD);
  if (CD && CD->isInheritingConstructor())
    MinArgs = CD->getInheritedConstructor()
                  .getConstructor()
                  ->getMinRequiredArguments();
  return {MinArgs, FD->getNumNonObjectParams()};
}

} // namespace

/// Success, or why \p FD cannot be wrapped.
static Error get_wrapper_code(compat::Interpreter& I, const FunctionDecl* FD,
                              std::string& wrapper_name, std::string& wrapper) {
  assert(FD && "generate_wrapper called without a function decl!");
  ASTContext& Context = FD->getASTContext();
  //
  //  Get the class or namespace name.
  //
  std::string class_name;
  const clang::DeclContext* DC = get_non_transparent_decl_context(FD);
  GetDeclName(cast<Decl>(DC), Context, class_name);
  //
  //  Check to make sure that we can
  //  instantiate and codegen this function.
  //
  const FunctionDecl* Definition = 0;
  compat::SynthesizingCodeRAII RAII(&I);
  if (!FD->isDefined(Definition)) {
    FunctionDecl::TemplatedKind TK = FD->getTemplatedKind();
    switch (TK) {
    case FunctionDecl::TK_NonTemplate:
      // Ordinary function, not a template specialization. This might be ok:
      // the body might be defined in a library, and all we have seen is the
      // header file.
      break;
    case FunctionDecl::TK_FunctionTemplate:
      // This decl is actually a function template, not a function at all.
      return UsageError::InvalidArgument;
    case FunctionDecl::TK_MemberSpecialization:
      // Instantiation of an ordinary member function of a class template (or
      // of a class member of one), or specialization of a member function
      // template of either.
    case FunctionDecl::TK_FunctionTemplateSpecialization:
      // Instantiation, or possibly explicit specialization, of a function
      // template. Could be a namespace scope function or a member function.
    case FunctionDecl::TK_DependentFunctionTemplateSpecialization: {
      // Like the above, where at least some part of the function is
      // dependent on a template argument.
      if (!FD->isTemplateInstantiation()) {
        // We are either TSK_Undeclared or TSK_ExplicitSpecialization. This
        // might be ok: the body might be defined in a library, and all we
        // have seen is the header file.
        break;
      }
      const FunctionDecl* Pattern = FD->getTemplateInstantiationPattern();
      if (!Pattern) {
        return UsageError::Incomplete;
      }
      FunctionDecl::TemplatedKind PTK = Pattern->getTemplatedKind();
      TemplateSpecializationKind PTSK =
          Pattern->getTemplateSpecializationKind();
      if (
          // The pattern is an ordinary member function.
          (PTK == FunctionDecl::TK_NonTemplate) ||
          // The pattern is an explicit specialization, and
          // so is not a template.
          ((PTK != FunctionDecl::TK_FunctionTemplate) &&
           ((PTSK == TSK_Undeclared) ||
            (PTSK == TSK_ExplicitSpecialization)))) {
        // Note: This might be ok, the body might be defined
        //       in a library, and all we have seen is the
        //       header file.
        break;
      }
      if (!Pattern->hasBody()) {
        // A function template specialization whose symbol the JIT already
        // resolves needs no body.
        if (TK == FunctionDecl::TK_FunctionTemplateSpecialization &&
            HasSymbol(I, FD))
          break;
        return UsageError::Incomplete;
      }
      // WrapOrExplain instantiated the body with InstantiateBody, unless the
      // JIT resolves the symbol of a function template specialization.
      if (TK != FunctionDecl::TK_FunctionTemplateSpecialization &&
          FD->isImplicitlyInstantiable())
        return UsageError::Incomplete;
    } break;
    default:
      // Will only happen if clang implementation changes.
      // Protect ourselves in case that happens.
      return UsageError::Unsupported;
    }
  }
  if (Definition) {
    switch (Definition->getTemplatedKind()) {
    case FunctionDecl::TK_NonTemplate:
      // Ordinary function, not a template specialization.
    case FunctionDecl::TK_MemberSpecialization:
      // Instantiation of an ordinary member function of a class template or
      // of a member class of a class template.
    case FunctionDecl::TK_FunctionTemplateSpecialization:
    case FunctionDecl::TK_DependentFunctionTemplateSpecialization:
      break;
    case FunctionDecl::TK_FunctionTemplate:
      // This decl is actually a function template, not a function at all.
      return UsageError::InvalidArgument;
    default:
      // Will only happen if clang implementation changes.
      // Protect ourselves in case that happens.
      return UsageError::Unsupported;
    }
    // A defaulted function might have no body, but we can still use it.
    if (Definition->isDeleted())
      return UsageError::Deleted;
    if (Definition->isLateTemplateParsed())
      return UsageError::Unsupported;
  }
  auto [min_args, num_params] = getWrapperArity(FD);
  //
  //  Make the wrapper name.
  //
  {
    std::ostringstream buf;
    buf << "__jc";
    // const auto* ND = dyn_cast<NamedDecl>(FD);
    // std::string mn;
    // fInterp->maybeMangleDeclName(ND, mn);
    // buf << '_' << mn;
    buf << '_' << gWrapperSerial++;
    wrapper_name = buf.str();
  }
  //
  //  Write the wrapper code.
  // FIXME: this should be synthesized into the AST!
  //
  int indent_level = 0;
  std::ostringstream buf;
  buf << "#pragma clang diagnostic push\n"
         "#pragma clang diagnostic ignored \"-Wformat-security\"\n";
#if __has_feature(memory_sanitizer)
  // Declared (not #include'd) so the wrapper compiles with no need
  // for sanitizer headers in the JIT search path.
  buf << "extern \"C\" void __msan_unpoison(const volatile void*, "
         "unsigned long);\n";
#endif
  buf << "__attribute__((used)) "
         "__attribute__((annotate(\"__cling__ptrcheck(off)\")))\n"
         "extern \"C\" void ";
  buf << wrapper_name;
  if (isa<CXXConstructorDecl>(FD)) {
    buf << "(void* ret, __SIZE_TYPE__ nary, __SIZE_TYPE__ nargs, void** args, "
           "void* is_arena)\n"
           "{\n";
  } else
    buf << "(void* obj, __SIZE_TYPE__ nargs, void** args, void* ret)\n"
           "{\n";

  ++indent_level;
  if (min_args == num_params) {
    // No parameters with defaults.
    make_narg_call_with_return(I, FD, num_params, class_name, buf,
                               indent_level);
  } else {
    // We need one function call clause compiled for every
    // possible number of arguments per call.
    for (unsigned N = min_args; N <= num_params; ++N) {
      indent(buf, indent_level);
      buf << "if (nargs == " << N << ") {\n";
      ++indent_level;
      make_narg_call_with_return(I, FD, N, class_name, buf, indent_level);
      --indent_level;
      indent(buf, indent_level);
      buf << "}\n";
    }
  }
  --indent_level;
  buf << "}\n"
         "#pragma clang diagnostic pop";
  wrapper = buf.str();
  return Error::success();
}

namespace {
/// \p Why is why \p FD cannot be wrapped, \p Err why its wrapper does not
/// compile. MakeCallable keeps the wrapper with its JitCall.
JitCall::GenericCall make_wrapper(compat::Interpreter& I,
                                  const FunctionDecl* FD,
                                  bool relaxAccessControl, llvm::Error& Err,
                                  Error& Why) {
  std::string wrapper_name;
  std::string wrapper_code;

  Why = get_wrapper_code(I, FD, wrapper_name, wrapper_code);
  if (Why)
    return nullptr;

  // Log the wrapper source for the crash reproducer.
  if (auto* TI = CppInterOp::Tracing::TheTraceInfo) {
    std::string FuncName;
    llvm::raw_string_ostream FNS(FuncName);
    FD->getNameForDiagnostic(FNS, FD->getASTContext().getPrintingPolicy(),
                             /*Qualified=*/true);
    TI->appendToLog("  // === Wrapper for " + FuncName + " ===");
    // Emit each line of the wrapper source as a comment.
    llvm::StringRef WC(wrapper_code);
    while (!WC.empty()) {
      auto [Line, Rest] = WC.split('\n');
      if (!Line.empty())
        TI->appendToLog(("  // " + Line).str());
      WC = Rest;
    }
    TI->appendToLog("  // === End wrapper ===");
  }

  //
  //   Compile the wrapper code.
  //
  bool withAccessControl = true;
  // We should be able to call private default constructors.
  if (auto Ctor = dyn_cast<CXXConstructorDecl>(FD))
    withAccessControl = !Ctor->isDefaultConstructor();
  // Members introduced into a derived class with a public using-declaration
  // are reachable through the derived class, but the generated wrapper still
  // calls the target through its original (e.g. protected) qualified name.
  // Disable access control for this specific case so the wrapper compiles.
  if (relaxAccessControl)
    withAccessControl = false;
  // What does not compile is in Err, or in the captured diagnostics.
  void* wrapper =
      compile_wrapper(I, wrapper_name, wrapper_code, withAccessControl, Err);
  LLVM_DEBUG(dbgs() << "Compiled '" << (wrapper ? "" : "un")
                    << "successfully:\n"
                    << wrapper_code << "'\n");
  return (JitCall::GenericCall)wrapper;
}

// FIXME: Sink in the code duplication from get_wrapper_code.
static std::string PrepareStructorWrapper(const Decl* D,
                                          const char* wrapper_prefix,
                                          std::string& class_name) {
  ASTContext& Context = D->getASTContext();
  GetDeclName(D, Context, class_name);

  //
  //  Make the wrapper name.
  //
  std::string wrapper_name;
  {
    std::ostringstream buf;
    buf << wrapper_prefix;
    // const auto* ND = dyn_cast<NamedDecl>(FD);
    // string mn;
    // fInterp->maybeMangleDeclName(ND, mn);
    // buf << '_dtor_' << mn;
    buf << '_' << gWrapperSerial++;
    wrapper_name = buf.str();
  }

  return wrapper_name;
}

static JitCall::DestructorCall make_dtor_wrapper(compat::Interpreter& interp,
                                                 const Decl* D,
                                                 llvm::Error& Err) {
  // Make a code string that follows this pattern:
  //
  // void
  // unique_wrapper_ddd(void* obj, __SIZE_TYPE__ nary, int withFree)
  // {
  //    if (withFree) {
  //       if (!nary) {
  //          delete (ClassName*) obj;
  //       }
  //       else {
  //          delete[] (ClassName*) obj;
  //       }
  //    }
  //    else {
  //       typedef ClassName DtorName;
  //       if (!nary) {
  //          ((ClassName*)obj)->~DtorName();
  //       }
  //       else {
  //          for (unsigned long i = nary - 1; i > -1; --i) {
  //             (((ClassName*)obj)+i)->~DtorName();
  //          }
  //       }
  //    }
  // }
  //
  //--

  auto& DtorWrapperStore = getInterpInfo(&interp).DtorWrapperStore;

  auto I = DtorWrapperStore.find(D);
  if (I != DtorWrapperStore.end())
    return (JitCall::DestructorCall)I->second;

  //
  //  Make the wrapper name.
  //
  std::string class_name;
  std::string wrapper_name = PrepareStructorWrapper(D, "__dtor", class_name);
  //
  //  Write the wrapper code.
  //
  int indent_level = 0;
  std::ostringstream buf;
#if CPPINTEROP_ASAN_BUILD
  // ASan-only: the ORC JIT's resolution of the delete-expression below
  // does not always route through libasan's operator-delete interposer
  // (observed for classes with an out-of-line destructor), leaving the
  // matching operator-new allocation live in LSan's shadow after the
  // real free. Call __lsan_ignore_object on the object first so LSan
  // treats the allocation as intentional. Real user-side leaks never
  // reach this wrapper and stay fully visible. Exercised by
  // FunctionReflection_GetFunctionCallWrapper in the unit tests;
  // removing this block makes that test report a leak under LSan CI.
  buf << "extern \"C\" void __lsan_ignore_object(const void*);\n";
#endif
  buf << "__attribute__((used)) ";
  buf << "extern \"C\" void ";
  buf << wrapper_name;
  buf << "(void* obj, __SIZE_TYPE__ nary, int withFree)\n";
  buf << "{\n";
  //    if (withFree) {
  //       __lsan_ignore_object(obj);          // ASan builds only
  //       if (!nary) {
  //          delete (ClassName*) obj;
  //       }
  //       else {
  //          delete[] (ClassName*) obj;
  //       }
  //    }
  ++indent_level;
  indent(buf, indent_level);
  buf << "if (withFree) {\n";
  ++indent_level;
#if CPPINTEROP_ASAN_BUILD
  indent(buf, indent_level);
  buf << "__lsan_ignore_object(obj);\n";
#endif
  indent(buf, indent_level);
  buf << "if (!nary) {\n";
  ++indent_level;
  indent(buf, indent_level);
  buf << "delete (" << class_name << "*) obj;\n";
  --indent_level;
  indent(buf, indent_level);
  buf << "}\n";
  indent(buf, indent_level);
  buf << "else {\n";
  ++indent_level;
  indent(buf, indent_level);
  buf << "delete[] (" << class_name << "*) obj;\n";
  --indent_level;
  indent(buf, indent_level);
  buf << "}\n";
  --indent_level;
  indent(buf, indent_level);
  buf << "}\n";
  //    else {
  //       typedef ClassName Nm;
  //       if (!nary) {
  //          ((Nm*)obj)->~Nm();
  //       }
  //       else {
  //          for (unsigned long i = nary - 1; i > -1; --i) {
  //             (((Nm*)obj)+i)->~Nm();
  //          }
  //       }
  //    }
  indent(buf, indent_level);
  buf << "else {\n";
  ++indent_level;
  indent(buf, indent_level);
  buf << "typedef " << class_name << " Nm;\n";
  buf << "if (!nary) {\n";
  ++indent_level;
  indent(buf, indent_level);
  buf << "((Nm*)obj)->~Nm();\n";
  --indent_level;
  indent(buf, indent_level);
  buf << "}\n";
  indent(buf, indent_level);
  buf << "else {\n";
  ++indent_level;
  indent(buf, indent_level);
  buf << "do {\n";
  ++indent_level;
  indent(buf, indent_level);
  buf << "(((Nm*)obj)+(--nary))->~Nm();\n";
  --indent_level;
  indent(buf, indent_level);
  buf << "} while (nary);\n";
  --indent_level;
  indent(buf, indent_level);
  buf << "}\n";
  --indent_level;
  indent(buf, indent_level);
  buf << "}\n";
  // End wrapper.
  --indent_level;
  buf << "}\n";
  // Done.
  std::string wrapper(buf.str());
  // fprintf(stderr, "%s\n", wrapper.c_str());
  //
  //   Compile the wrapper code.
  //
  // Err is why the wrapper does not compile, where the interpreter says; the
  // capture of the caller has the rest.
  void* F = compile_wrapper(interp, wrapper_name, wrapper,
                            /*withAccessControl=*/false, Err);
  if (F)
    DtorWrapperStore.insert(std::make_pair(D, F));
  LLVM_DEBUG(dbgs() << "Compiled '" << (F ? "" : "un") << "successfully:\n"
                    << wrapper << "'\n");
  return (JitCall::DestructorCall)F;
}
#undef DEBUG_TYPE
} // namespace
  // End of JitCall Helper Functions

struct JitCallBuilder {
  // The JitCall of Wrapper, if there is one, which reports FD, with what the
  // inline checks of a call need to know about Called, the function Wrapper
  // calls: FD itself, unless FD is a constructor inherited into Called's
  // class.
  template <typename WrapperT>
  static JitCall make(JitCall::Kind K, WrapperT Wrapper, const FunctionDecl* FD,
                      const FunctionDecl* Called = nullptr) {
    if (!Wrapper)
      return JitCall();
    JitCall JC(K, Wrapper, wrap<ConstFuncRef>(FD), &activeTraceHooks());
    if (!Called)
      Called = FD;
    auto [MinArgs, NumParams] = getWrapperArity(Called);
    if (NumParams > UINT8_MAX) {
      JC.m_Flags |= JitCall::kCountsUnknown;
    } else {
      JC.m_NumParams = NumParams;
      JC.m_MinArgs = MinArgs;
    }
    const auto* MD = dyn_cast<CXXMethodDecl>(Called);
    const auto* CD = dyn_cast<CXXConstructorDecl>(Called);
    if (MD && !MD->isStatic() && !CD && !isa<CXXDestructorDecl>(MD))
      JC.m_Flags |= JitCall::kNeedsSelf;
    if (!CD && !Called->getReturnType()->isVoidType())
      JC.m_Flags |= JitCall::kReturnsValue;
    if (CD && CD->isDefaultConstructor())
      JC.m_Flags |= JitCall::kArrayNew;
    return JC;
  }
};

/// Instantiates, in the interpreter of \p II, the body of FD if it is an
/// instantiation without one, before its code is called or wrapped: a body
/// that does not compile is FD's InstantiationError, which later calls return
/// too. A function template specialization whose symbol the JIT resolves
/// needs no body, nor does one whose template has none. With \p Resolved,
/// for GetFunctionAddress, neither does any other instantiation whose symbol
/// the JIT resolves, such as a member function of a class template
/// specialization from a library, and *Resolved is set to its address; a
/// wrapper's code instantiates those.
static Error InstantiateBody(InterpreterInfo& II, const FunctionDecl* FD,
                             void** Resolved /*=nullptr*/) {
  if (!FD->isTemplateInstantiation())
    return Error::success();
  const FunctionDecl* Pattern = FD->getTemplateInstantiationPattern();
  if (!Pattern || !Pattern->hasBody())
    return Error::success();
  compat::Interpreter& I = *II.Interpreter;
  if (!FD->isInvalidDecl()) {
    if (FD->isDefined() || !FD->isImplicitlyInstantiable())
      return Error::success();
    if (Resolved || FD->getTemplatedKind() ==
                        FunctionDecl::TK_FunctionTemplateSpecialization)
      if (void* Address = ResolvedSymbol(I, FD)) {
        if (Resolved)
          *Resolved = Address;
        return Error::success();
      }
  }
  compat::DiagnosticsEngineRAII DiagsRAII(
      I.getCI()->getSema().getDiagnostics());
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
  auto* Mutable = const_cast<FunctionDecl*>(FD);
  return InstantiateOnce(
      FD, [&] { InstantiateFunctionDefinition(I, Mutable); }, &II);
}

/// The wrapper, if \p Make returns one, or why there is none.
static Result<JitCall, Error>
WrapOrExplain(InterpreterInfo* II, const FunctionDecl* FD,
              llvm::function_ref<JitCall(llvm::Error&, Error&)> Make) {
  if (FD->isDeleted())
    return UsageError::Deleted;
  if (Error E = InstantiateBody(*II, FD))
    return E;

  LLVMErrorCapture Capture(*II, LLVMErrorCapture::Links);
  llvm::Error Err = llvm::Error::success();
  (void)!Err; // set by Make
  Error Why = Error::success();
  JitCall JC = Make(Err, Why);
  if (JC.isValid()) {
    llvm::consumeError(std::move(Err));
    return JC;
  }
  // Why there is no wrapper to compile. What Clang reported in the attempt
  // follows from it, and is dropped rather than printed.
  if (Why) {
    Capture.drop();
    llvm::consumeError(std::move(Err));
    return Why;
  }
  // What is left is why the wrapper does not compile or link, which a
  // failure takes from the session too; FD stays valid.
  if (!Err)
    Err = llvm::createStringError("the function cannot be wrapped");
  return Capture.take(std::move(Err));
}

static Result<JitCall, Error> MakeCallable(InterpRef I, ConstFuncRef func) {
  if (!I || !func)
    return UsageError::InvalidArgument;
  const auto* InputD = unwrap<clang::Decl>(func);
  // If the caller passed a using-shadow, unwrap to the target function but
  // remember the fact: the generated wrapper still references the target's
  // original (e.g. protected) name, so it needs access control relaxed.
  const bool isUsingShadow = isa<UsingShadowDecl>(InputD);
  const auto* FD = dyn_cast<FunctionDecl>(UnwrapUsingShadowToFunction(InputD));
  if (!FD)
    return UsageError::InvalidArgument;

  auto* interp = unwrap<compat::Interpreter>(I);
  InterpreterInfo* II = &getInterpInfo(interp);

  // Every call of a binding comes through here, so first what is known. A
  // constructor inherited through a using-declaration is kept under that
  // declaration: its JitCall reports the base's constructor, unlike that of
  // the inheriting constructor itself.
  const auto* CUSD = dyn_cast<ConstructorUsingShadowDecl>(InputD);
  const Decl* Key = CUSD ? static_cast<const Decl*>(CUSD) : FD;
  auto Known = II->WrapperStore.find(Key);
  if (Known != II->WrapperStore.end())
    return Known->second;
  // A wrapper is stored with its JitCall, which is built once, here.
  auto Keep = [II, Key](Result<JitCall, Error> JC) {
    if (JC)
      II->WrapperStore.try_emplace(Key, *JC);
    return JC;
  };

  // FIXME: Unify with make_wrapper.
  if (const auto* Dtor = dyn_cast<CXXDestructorDecl>(FD)) {
    return Keep(WrapOrExplain(II, Dtor, [&](llvm::Error& Err, Error&) {
      return JitCallBuilder::make(
          JitCall::kDestructorCall,
          make_dtor_wrapper(*interp, Dtor->getParent(), Err), Dtor);
    }));
  }

  if (const auto* Ctor = dyn_cast<CXXConstructorDecl>(FD)) {
    // A constructor inherited with `using Base::Base` constructs the class
    // that holds the using-declaration, so wrap that class's inheriting
    // constructor, which Clang marks deleted if it cannot be.
    const FunctionDecl* WrapFD = Ctor;
    if (CUSD && !Ctor->isDeleted()) {
      compat::SynthesizingCodeRAII RAII(interp);
      WrapFD = interp->getCI()->getSema().findInheritingConstructor(
          SourceLocation(), const_cast<CXXConstructorDecl*>(Ctor),
          const_cast<ConstructorUsingShadowDecl*>(CUSD));
      assert(WrapFD && "Clang makes one, deleted if it cannot");
    }
    return Keep(WrapOrExplain(II, WrapFD, [&](llvm::Error& Err, Error& Why) {
      // A constructor has the signature of a generic call.
      return JitCallBuilder::make(
          JitCall::kConstructorCall,
          make_wrapper(*interp, WrapFD, isUsingShadow, Err, Why), Ctor, WrapFD);
    }));
  }

  return Keep(WrapOrExplain(II, FD, [&](llvm::Error& Err, Error& Why) {
    return JitCallBuilder::make(
        JitCall::kGenericCall,
        make_wrapper(*interp, FD, isUsingShadow, Err, Why), FD);
  }));
}

CPPINTEROP_API Result<JitCall, Error> MakeFunctionCallable(InterpRef I,
                                                           ConstFuncRef func) {
  INTEROP_TRACE(I, func);
  if (!I || !func) // Here too, without a call, as before MakeCallable.
    return INTEROP_RETURN(UsageError::InvalidArgument);
  return INTEROP_RETURN(MakeCallable(I, func));
}

CPPINTEROP_API Result<JitCall, Error> MakeFunctionCallable(ConstFuncRef func) {
  INTEROP_TRACE(func);
  return INTEROP_RETURN(MakeCallable(&getInterp(), func));
}

namespace {
#if !defined(CPPINTEROP_USE_CLING) && !defined(__EMSCRIPTEN__)
bool DefineAbsoluteSymbol(compat::Interpreter& I, const char* unmangled_name,
                          uint64_t address) {
  using namespace llvm;
  using namespace llvm::orc;

  llvm::orc::LLJIT& Jit = *compat::getExecutionEngine(I);
  JITDylib& DyLib = *Jit.getProcessSymbolsJITDylib().get();

  // mangleAndIntern applies the target DataLayout's symbol prefix
  // (leading `_` on Mach-O, no-op on ELF) so the registered key
  // matches what the JIT computes when it lowers an IR symbol
  // reference for lookup. Plain ES.intern() bypasses the prefix and
  // silently breaks lookup on Mach-O.
  llvm::orc::SymbolMap InjectedSymbols{
      {Jit.mangleAndIntern(unmangled_name),
       ExecutorSymbolDef(ExecutorAddr(address), JITSymbolFlags::Exported)}};

  if (llvm::Error Err = DyLib.define(absoluteSymbols(InjectedSymbols))) {
    logAllUnhandledErrors(std::move(Err), errs(),
                          "DefineAbsoluteSymbol error: ");
    return true;
  }
  return false;
}
#endif

static std::string MakeResourcesPath() {
#ifdef CPPINTEROP_CLANG_RESOURCE_DIR
  // Recorded at configure time from the clang this library links against;
  // the LLVM_BINARY_DIR derivation below misses whenever clang's headers
  // are installed under a different prefix than LLVM's libraries.
  if (sys::fs::is_directory(CPPINTEROP_CLANG_RESOURCE_DIR))
    return CPPINTEROP_CLANG_RESOURCE_DIR;
#endif
  StringRef Dir;
#ifdef LLVM_BINARY_DIR
  Dir = LLVM_BINARY_DIR;
#else
  // Dir is bin/ or lib/, depending on where BinaryPath is.
  void* MainAddr = (void*)(intptr_t)GetExecutablePath;
  std::string BinaryPath = GetExecutablePath(/*Argv0=*/nullptr, MainAddr);

  // build/tools/clang/unittests/Interpreter/Executable -> build/
  StringRef Dir = sys::path::parent_path(BinaryPath);

  Dir = sys::path::parent_path(Dir);
  Dir = sys::path::parent_path(Dir);
  Dir = sys::path::parent_path(Dir);
  Dir = sys::path::parent_path(Dir);
  // Dir = sys::path::parent_path(Dir);
#endif // LLVM_BINARY_DIR
  llvm::SmallString<128> P(Dir);
  llvm::sys::path::append(P, CLANG_INSTALL_LIBDIR_BASENAME, "clang",
                          CLANG_VERSION_MAJOR_STRING);
  return std::string(P.str());
}

void AddLibrarySearchPaths(const std::string& ResourceDir,
                           compat::Interpreter* I) {
  // the resource-dir can be of the form
  // /prefix/lib/clang/XX or /prefix/lib/llvm-XX/lib/clang/XX
  // where XX represents version
  // the corresponing path we want to add are
  // /prefix/lib/clang/XX/lib, /prefix/lib/, and
  // /prefix/lib/llvm-XX/lib/clang/XX/lib, /prefix/lib/llvm-XX/lib/,
  // /prefix/lib/
  std::string path1 = ResourceDir + "/lib";
  I->getDynamicLibraryManager()->addSearchPath(path1, false, false);
  size_t pos = ResourceDir.rfind("/llvm-");
  if (pos != std::string::npos) {
    I->getDynamicLibraryManager()->addSearchPath(ResourceDir.substr(0, pos),
                                                 false, false);
  }
  pos = ResourceDir.rfind("/clang");
  if (pos != std::string::npos) {
    I->getDynamicLibraryManager()->addSearchPath(ResourceDir.substr(0, pos),
                                                 false, false);
  }
}
std::string ExtractArgument(const std::vector<const char*>& Args,
                            const std::string& Arg) {
  size_t I = 0;
  for (auto i = Args.begin(); i != Args.end(); i++)
    if ((++I < Args.size()) && (*i == Arg))
      return *(++i);
  return "";
}
} // namespace

///\returns 0 on success.
static bool exec(const char* cmd, std::vector<std::string>& outputs) {
#define DEBUG_TYPE "exec"

  std::array<char, 256> buffer;
  struct file_deleter {
    void operator()(FILE* fp) { pclose(fp); }
  };
  std::unique_ptr<FILE, file_deleter> pipe{popen(cmd, "r")};
  LLVM_DEBUG(dbgs() << "Executing command '" << cmd << "'\n");

  if (!pipe) {
    LLVM_DEBUG(dbgs() << "Execute failed!\n");
    perror("exec: ");
    return false;
  }

  LLVM_DEBUG(dbgs() << "Execute returned:\n");
  while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe.get())) {
    LLVM_DEBUG(dbgs() << buffer.data());
    llvm::StringRef trimmed = buffer.data();
    outputs.push_back(trimmed.trim().str());
  }

#undef DEBUG_TYPE

  return true;
}

static InterpreterLanguage LanguageOf(compat::Interpreter& I);
static Result<std::string, Error>
DetectResourceDirImpl(const char* ClangBinaryName);

Result<InterpRef, Error>
CreateInterpreter(const std::vector<const char*>& Args /*={}*/,
                  const std::vector<const char*>& GpuArgs /*={}*/) {
  INTEROP_TRACE(Args, GpuArgs);
  // --cuda has to be the first of the GpuArgs.
  if (!GpuArgs.empty() &&
      llvm::StringRef(GpuArgs[0]).trim().ltrim('-') != "cuda")
    return INTEROP_RETURN(UsageError::InvalidArgument);
  // cling keeps the raw argv pointers for its whole lifetime (e.g. in
  // CompilerOptions::Remaining), so the strings must outlive it: keep owned
  // copies and move them into the interpreter's InterpreterInfo entry.
  std::vector<std::string> ArgvStorage;
  ArgvStorage.push_back(sys::fs::getMainExecutable(nullptr, nullptr));
  // Arguments compiled in at configure time, e.g. a packager recording the
  // toolchain header paths the in-process clang cannot probe for. They
  // precede the embedder's arguments so they act as defaults: conflicts in
  // the clang invocation are resolved later-wins, and the embedder's
  // -resource-dir stays ahead of the baked one (ExtractArgument below).
  // CPPINTEROP_EXTRA_INTERPRETER_ARGS from the environment follows both.
  std::vector<const char*> AllArgs;
#ifdef CPPINTEROP_BAKED_INTERPRETER_ARGS
  // Storage for the split arguments; must outlive the pointers in AllArgs.
  SmallVector<StringRef, 8> BakedParts;
  StringRef(CPPINTEROP_BAKED_INTERPRETER_ARGS)
      .split(BakedParts, ' ', /*MaxSplit=*/-1, /*KeepEmpty=*/false);
  std::vector<std::string> BakedStorage(BakedParts.begin(), BakedParts.end());
  for (const std::string& Arg : BakedStorage)
    AllArgs.push_back(Arg.c_str());
#endif
  AllArgs.insert(AllArgs.end(), Args.begin(), Args.end());
  // In some systems, CppInterOp cannot manually detect the correct resource.
  // Then the -resource-dir passed by the user is assumed to be the correct
  // location. Prioritising it over detecting it within CppInterOp. Extracting
  // the resource-dir from the arguments is required because we set the
  // necessary library search location explicitly below. Because by default,
  // linker flags are ignored in repl (issue #748)
  // The embedder's -resource-dir wins over any baked one.
  std::string ResourceDir = ExtractArgument(Args, "-resource-dir");
  if (ResourceDir.empty())
    ResourceDir = ExtractArgument(AllArgs, "-resource-dir");
  if (ResourceDir.empty())
    ResourceDir = MakeResourcesPath();
  llvm::Triple T(llvm::sys::getProcessTriple());
  if ((!sys::fs::is_directory(ResourceDir)) &&
      (T.isOSDarwin() || T.isOSLinux()))
    ResourceDir = DetectResourceDirImpl("clang").value_or("");

  if (!ResourceDir.empty()) {
    ArgvStorage.push_back("-resource-dir");
    ArgvStorage.push_back(ResourceDir);
  }
  ArgvStorage.push_back("-std=c++14");
#ifdef _WIN32
  // FIXME : Workaround Sema::PushDeclContext assert on windows
  ArgvStorage.push_back("-fno-delayed-template-parsing");
#endif
#if __has_feature(memory_sanitizer)
  // Match the host stdlib (msan setup is libc++ end to end; the
  // in-process clang otherwise defaults to libstdc++ on Linux and
  // JIT'd `std::__cxx11::*` won't resolve against the host's
  // `std::__1::*`). User Args appended below can override.
  ArgvStorage.push_back("-stdlib=libc++");
  // -stdlib=libc++ alone misses <install>/include/c++/v1: in-process
  // clang derives Driver::Dir from /proc/self/exe (= host binary),
  // not argv[0], so the force-include of `<new>` SIGSEGVs in
  // GenModule. Derive the include from -resource-dir, which IS the
  // cell. Gating on memory_sanitizer (not _LIBCPP_VERSION) keeps
  // this away from generic libc++ builds where the cell-derived
  // path may not be the libc++ the host actually uses.
  if (!ResourceDir.empty()) {
    SmallString<256> P(ResourceDir);
    sys::path::remove_filename(P);
    sys::path::remove_filename(P);
    sys::path::remove_filename(P);
    sys::path::append(P, "include", "c++", "v1");
    if (sys::fs::is_directory(P)) {
      ArgvStorage.push_back("-cxx-isystem");
      ArgvStorage.push_back(P.str().str());
    }
  }
#endif
  ArgvStorage.insert(ArgvStorage.end(), AllArgs.begin(), AllArgs.end());
  // To keep the Interpreter creation interface between cling and clang-repl
  // to some extent compatible we should put Args and GpuArgs together. On the
  // receiving end we should check for -xcuda to know.
  ArgvStorage.insert(ArgvStorage.end(), GpuArgs.begin(), GpuArgs.end());

  // Process externally passed arguments if present.
  auto EnvOpt = llvm::sys::Process::GetEnv("CPPINTEROP_EXTRA_INTERPRETER_ARGS");
  if (EnvOpt) {
    StringRef Env(*EnvOpt);
    while (!Env.empty()) {
      StringRef Arg;
      std::tie(Arg, Env) = Env.split(' ');
      ArgvStorage.push_back(Arg.str());
    }
  }

  std::vector<const char*> ClingArgv;
  ClingArgv.reserve(ArgvStorage.size());
  for (const std::string& Arg : ArgvStorage)
    ClingArgv.push_back(Arg.c_str());

  // Figure out the right SDK path for MacOS. Mirrors the clang driver's
  // resolution (Darwin::AddDeploymentTarget): try an explicit -isysroot,
  // else a valid SDKROOT. Only when neither is usable fall back to
  // `xcrun --show-sdk-path` (same query xcrun performs to set SDKROOT)
  // This way a packaged (pip/conda) interpreter finds the active
  // with no env config, relocatably across Xcode updates.
  std::string MacOSSDK;
  if (T.isOSDarwin()) {
    const bool HasSysroot = llvm::any_of(ClingArgv, [](const char* A) {
      return llvm::StringRef(A) == "-isysroot";
    });
    auto SDKRootEnv = llvm::sys::Process::GetEnv("SDKROOT");
    const bool ValidSDKRoot = SDKRootEnv &&
                              llvm::sys::path::is_absolute(*SDKRootEnv) &&
                              llvm::sys::fs::exists(*SDKRootEnv) &&
                              llvm::StringRef(*SDKRootEnv) != "/";
    if (!HasSysroot && !ValidSDKRoot) {
      std::vector<std::string> Out;
      if (exec("xcrun --sdk macosx --show-sdk-path", Out) && !Out.empty())
        MacOSSDK = Out.back();
      if (!MacOSSDK.empty() && llvm::sys::fs::is_directory(MacOSSDK)) {
        ClingArgv.push_back("-isysroot");
        ClingArgv.push_back(MacOSSDK.c_str());
      }
    }
  }

  // Force global process initialization.
  (void)GetInterpreters();

#ifdef CPPINTEROP_USE_CLING
  auto I = new compat::Interpreter(ClingArgv.size(), &ClingArgv[0]);
  // Arguments it does not take leave it unusable.
  if (!I->isValid()) {
    delete I;
    return INTEROP_RETURN(toError(
        llvm::createStringError("cling cannot start with these arguments")));
  }
#else
  auto Interp =
      compat::Interpreter::create(static_cast<int>(ClingArgv.size()),
                                  ClingArgv.data(), nullptr, {}, nullptr, true);
  if (!Interp)
    return INTEROP_RETURN(toError(Interp.takeError()));
  auto* I = Interp->release();
#endif

  if (!T.isWasm())
    AddLibrarySearchPaths(ResourceDir, I);

  if (LanguageOf(*I) != InterpreterLanguage::C) {
    I->declare(R"(
    namespace __internal_CppInterOp {
    template <typename Signature>
    struct function;
    template <typename Res, typename... ArgTypes>
    struct function<Res(ArgTypes...)> {
      typedef Res result_type;
    };
    }  // namespace __internal_CppInterOp
  )");
  }

  RegisterInterpreter(I, /*Owned=*/true, /*SetCrashHandler=*/true,
                      std::move(ArgvStorage));

// Define runtime symbols in the JIT dylib for clang-repl
#if !defined(CPPINTEROP_USE_CLING) && !defined(__EMSCRIPTEN__)
  DefineAbsoluteSymbol(*I, "__ci_newtag",
                       reinterpret_cast<uint64_t>(&__ci_newtag));
  // A C symbol since LLVM 21, so it needs no mangling.
  DefineAbsoluteSymbol(
      *I, "__clang_Interpreter_SetValueWithAlloc",
      reinterpret_cast<uint64_t>(&__clang_Interpreter_SetValueWithAlloc));

  DefineAbsoluteSymbol(
      *I, "__clang_Interpreter_SetValueNoAlloc",
      reinterpret_cast<uint64_t>(&__clang_Interpreter_SetValueNoAlloc));
#endif

#ifdef CPPINTEROP_ENABLE_CLAD
  // clad is linked in statically and attaches to the frontend via its
  // AddAfterMainAction plugin registration; its runtime headers are staged
  // in the build tree (plugins/clad/include), not on any default path.
  I->AddIncludePath(CLAD_INCLUDE_DIRS);
#endif
  return INTEROP_RETURN(InterpRef(I));
}

static InterpreterLanguage LanguageOf(compat::Interpreter& I) {
  const auto& LO = I.getCI()->getLangOpts();

  // CUDA and HIP reuse C++ language standards, so LangStd alone reports CXX.
  if (LO.CUDA)
    return InterpreterLanguage::CUDA;
  if (LO.HIP)
    return InterpreterLanguage::HIP;

  auto standard = clang::LangStandard::getLangStandardForKind(LO.LangStd);
  auto lang = static_cast<InterpreterLanguage>(standard.getLanguage());
  assert(lang != InterpreterLanguage::Unknown && "Unknown language");
  assert(static_cast<unsigned char>(lang) <=
             static_cast<unsigned char>(InterpreterLanguage::HLSL) &&
         "Unhandled Language");
  return lang;
}

InterpreterLanguage GetLanguage(InterpRef I /*=nullptr*/) {
  INTEROP_TRACE(I);
  return INTEROP_RETURN(LanguageOf(getInterp(I)));
}

InterpreterLanguageStandard GetLanguageStandard(InterpRef I /*=nullptr*/) {
  INTEROP_TRACE(I);
  compat::Interpreter* interp = &getInterp(I);
  const auto& LO = interp->getCI()->getLangOpts();
  auto langStandard = static_cast<InterpreterLanguageStandard>(LO.LangStd);
  assert(langStandard != InterpreterLanguageStandard::lang_unspecified &&
         "Unspecified language standard");
  assert(static_cast<unsigned char>(langStandard) <=
             static_cast<unsigned char>(
                 InterpreterLanguageStandard::lang_unspecified) &&
         "Unhandled language standard.");
  return INTEROP_RETURN(langStandard);
}

void AddSearchPath(const char* dir, bool isUser, bool prepend) {
  INTEROP_TRACE(dir, isUser, prepend);
  getInterp().getDynamicLibraryManager()->addSearchPath(dir, isUser, prepend);
  return INTEROP_VOID_RETURN();
}

const char* GetResourceDir() {
  INTEROP_TRACE();
  return INTEROP_RETURN(
      getInterp().getCI()->getHeaderSearchOpts().ResourceDir.c_str());
}

static Result<std::string, Error>
DetectResourceDirImpl(const char* ClangBinaryName) {
  if (!ClangBinaryName || !*ClangBinaryName)
    return UsageError::InvalidArgument;
  std::string cmd = std::string(ClangBinaryName) + " -print-resource-dir";
  std::vector<std::string> outs;
  exec(cmd.c_str(), outs);
  if (outs.size() != 1)
    return MakeSystemError("'" + cmd + "' did not print one directory");

  std::string detected_resource_dir = outs.back();

  std::string version = CLANG_VERSION_MAJOR_STRING;
  // We need to check if the detected resource directory is compatible.
  if (llvm::sys::path::filename(detected_resource_dir) != version)
    return MakeSystemError(detected_resource_dir +
                           " is not the resource directory of Clang " +
                           version);

  return std::move(detected_resource_dir);
}

Result<std::string, Error>
DetectResourceDir(const char* ClangBinaryName /* = clang */) {
  INTEROP_TRACE(ClangBinaryName);
  return INTEROP_RETURN(DetectResourceDirImpl(ClangBinaryName));
}

Result<void, Error>
DetectSystemCompilerIncludePaths(std::vector<std::string>& Paths,
                                 const char* CompilerName /*= "c++"*/) {
  INTEROP_TRACE(INTEROP_OUT(Paths), CompilerName);
  if (!CompilerName || !*CompilerName)
    return INTEROP_RETURN(UsageError::InvalidArgument);
#if defined(_WIN32) || defined(__EMSCRIPTEN__)
  // The command below needs a POSIX shell, sed and /dev/null, and a process
  // to run them in.
  return INTEROP_RETURN(UsageError::Unsupported);
#else
  const size_t Before = Paths.size();
  std::string cmd = "LC_ALL=C ";
  cmd += CompilerName;
  cmd += " -xc++ -E -v /dev/null 2>&1 | sed -n -e '/^.include/,${' -e '/^ "
         "\\/.*/p' -e '}'";
  exec(cmd.c_str(), Paths);
  if (Paths.size() == Before)
    return INTEROP_RETURN(toError(llvm::createStringError(
        std::string(CompilerName) + " reported no include paths")));
  return INTEROP_RETURN(Result<void, Error>());
#endif
}

void AddIncludePath(const char* dir) {
  INTEROP_TRACE(dir);
  getInterp().AddIncludePath(dir);
  return INTEROP_VOID_RETURN();
}

void GetIncludePaths(std::vector<std::string>& IncludePaths, bool withSystem,
                     bool withFlags) {
  INTEROP_TRACE(INTEROP_OUT(IncludePaths), withSystem, withFlags);
  llvm::SmallVector<std::string> paths(1);
  getInterp().GetIncludePaths(paths, withSystem, withFlags);
  for (auto& i : paths)
    IncludePaths.push_back(i);
  return INTEROP_VOID_RETURN();
}

/// Runs \p code as Declare does if \p IsDeclaration, else as Process does.
/// The two differ only for cling, whose process() also runs statements and
/// prints the value of an expression without a trailing semicolon.
static Result<void, Error> RunInput(const char* code, bool silent,
                                    bool IsDeclaration) {
  if (!code)
    return UsageError::InvalidArgument;
  LLVMErrorCapture Capture(getInterpInfo(), LLVMErrorCapture::Links);
  clang::DiagnosticsEngine& Diags = getSema().getDiagnostics();
  // Counts the errors that are suppressed, too.
  const clang::DiagnosticErrorTrap Trap(Diags);
  // Silent inputs suppress their diagnostics instead of capturing them. Then
  // clang-repl does not see the error and keeps the input. A failed input
  // that is rolled back takes away the names it redeclares, also the
  // namespaces that it reopens (#1174).
  std::optional<clangSilent> Silence;
  if (silent)
    Silence.emplace(Diags);
  // Whether the code did not compile, also where the trap does not count it:
  // clang-repl 23 resets the counts of an input that it cleans up.
  bool ParseFailed = false;
#ifdef CPPINTEROP_USE_CLING
  const compat::Interpreter::CompilationResult R =
      IsDeclaration ? getInterp().declare(code) : getInterp().process(code);
  // Assigning over an Error that nobody checked aborts with assertions.
  llvm::Error Err = R == compat::Interpreter::kSuccess
                        ? llvm::Error::success()
                        : llvm::createStringError("the input failed");
#else
  (void)IsDeclaration;
  llvm::Error Err =
      getInterp().processOrError(code, /*PTU=*/nullptr, &ParseFailed);
#endif
  Silence.reset();
  if (silent && (Trap.hasErrorOccurred() || ParseFailed) &&
      !Capture.hasErrors()) {
    llvm::consumeError(std::move(Err));
    return MakeCompileError();
  }
  // What is left, such as warnings, the capture reports as Clang would have.
  return Capture.take(std::move(Err));
}

Result<void, Error> Declare(const char* code, bool silent) {
  INTEROP_TRACE(code, silent);
  if (!code) // Here too, without a call: as Declare did before RunInput.
    return INTEROP_RETURN(UsageError::InvalidArgument);
  return INTEROP_RETURN(RunInput(code, silent, /*IsDeclaration=*/true));
}

Result<void, Error> Process(const char* code) {
  INTEROP_TRACE(code);
  if (!code) // As in Declare.
    return INTEROP_RETURN(UsageError::InvalidArgument);
  return INTEROP_RETURN(RunInput(code, /*silent=*/false,
                                 /*IsDeclaration=*/false));
}

/// The kind of Box that holds a value of the built-in type \p BT, or
/// K_Unspecified for a type that no Box holds, such as __int128, wchar_t or
/// a placeholder.
static Cpp::Box::Kind boxKindOf(const clang::BuiltinType& BT) {
  switch (BT.getKind()) {
  case clang::BuiltinType::Bool:
    return Cpp::Box::K_Bool;
  case clang::BuiltinType::Char_S:
    return Cpp::Box::K_Char_S;
  case clang::BuiltinType::Char_U:
    // Platform-`unsigned`-char alias; share UChar storage so the
    // X-macro doesn't need a duplicate Box::Create<T> specialization.
    return Cpp::Box::K_UChar;
  case clang::BuiltinType::SChar:
    return Cpp::Box::K_SChar;
  case clang::BuiltinType::UChar:
    return Cpp::Box::K_UChar;
  case clang::BuiltinType::Short:
    return Cpp::Box::K_Short;
  case clang::BuiltinType::UShort:
    return Cpp::Box::K_UShort;
  case clang::BuiltinType::Int:
    return Cpp::Box::K_Int;
  case clang::BuiltinType::UInt:
    return Cpp::Box::K_UInt;
  case clang::BuiltinType::Long:
    return Cpp::Box::K_Long;
  case clang::BuiltinType::ULong:
    return Cpp::Box::K_ULong;
  case clang::BuiltinType::LongLong:
    return Cpp::Box::K_LongLong;
  case clang::BuiltinType::ULongLong:
    return Cpp::Box::K_ULongLong;
  case clang::BuiltinType::Float:
    return Cpp::Box::K_Float;
  case clang::BuiltinType::Double:
    return Cpp::Box::K_Double;
  case clang::BuiltinType::LongDouble:
    return Cpp::Box::K_LongDouble;
  default:
    return Cpp::Box::K_Unspecified;
  }
}

// Classify the QualType of a successfully-evaluated value into a
// Box::Kind. clang::Value's own ctor asserts on builtins the X-macro
// doesn't list (`__int128`, `_BitInt`, `_Float16`, ...), so by the time
// we get here QT is non-null and BT->getKind() is one of the enumerated
// arms. Records, pointers and references fall through to K_PtrOrObj.
// Supporting the wider types needs clang::Value to cover them upstream.
static Cpp::Box::Kind classifyByQualType(clang::QualType QT) {
  if (const auto* BT = QT->getAs<clang::BuiltinType>()) {
    const Cpp::Box::Kind K = boxKindOf(*BT);
    if (K == Cpp::Box::K_Unspecified)
      llvm_unreachable(
          "clang::Value asserts on builtins outside the X-macro set");
    return K;
  }
  return Cpp::Box::K_PtrOrObj;
}

Result<Box, Error> Evaluate(const char* code) {
  INTEROP_TRACE(code);
  if (!code)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  LLVMErrorCapture Capture(getInterpInfo(), LLVMErrorCapture::Links);
  compat::Value V;
#ifdef CPPINTEROP_USE_CLING
  llvm::Error Err =
      getInterp().evaluate(code, V) == compat::Interpreter::kSuccess
          ? llvm::Error::success()
          : llvm::createStringError("the input failed");
#else
  llvm::Error Err = getInterp().evaluateOrError(code, V);
#endif
  CPPINTEROP_MSAN_UNPOISON_VALUE(V);
  if (Error E = Capture.take(std::move(Err)))
    return INTEROP_RETURN(std::move(E));
  if (!V.hasValue())
    return INTEROP_RETURN(Box{});

  clang::QualType QT = V.getType();
  void* qt = QT.getAsOpaquePtr();
  switch (classifyByQualType(QT)) {
#define X(TyRef, name)                                                         \
  case Cpp::Box::K_##name:                                                     \
    return INTEROP_RETURN(                                                     \
        Cpp::Box::Create<TyRef>(compat::convertTo<TyRef>(V), qt));
    CPP_BOX_BUILTIN_TYPES
#undef X
  case Cpp::Box::K_PtrOrObj:
    return INTEROP_RETURN(compat::MakeValueBox(V, qt));
  case Cpp::Box::K_Char_U:
  case Cpp::Box::K_Void:
  case Cpp::Box::K_Unspecified:
    // classifyByQualType never produces these (Char_U folds to UChar;
    // Void/Unspecified can't reach a hasValue=true path).
    llvm_unreachable("Box::Kind not produced by classifyByQualType");
  }
  llvm_unreachable("classifyByQualType returned an unhandled Kind");
}

Result<std::string> LookupLibrary(const char* lib_name) {
  INTEROP_TRACE(lib_name);
  if (!lib_name)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  std::string Path =
      getInterp().getDynamicLibraryManager()->lookupLibrary(lib_name);
  if (Path.empty())
    return INTEROP_RETURN(LookupError::NotFound);
  return INTEROP_RETURN(std::move(Path));
}

Result<void, Error> LoadLibrary(const char* lib_stem, bool lookup) {
  INTEROP_TRACE(lib_stem, lookup);
  if (!lib_stem || !*lib_stem)
    return INTEROP_RETURN(UsageError::InvalidArgument);
#ifdef CPPINTEROP_USE_CLING
  // cling::Interpreter::loadLibrary has no reason channel; report what the
  // lookup alone can tell.
  if (getInterp().loadLibrary(lib_stem, lookup) ==
      compat::Interpreter::kSuccess)
    return INTEROP_RETURN(Error::success());
  if (lookup &&
      getInterp().getDynamicLibraryManager()->lookupLibrary(lib_stem).empty())
    return INTEROP_RETURN(LookupError::NotFound);
  std::string Msg = std::string(lib_stem) + ": failed to load";
#else
  std::string Msg;
  switch (getInterp().loadLibrary(lib_stem, lookup, &Msg)) {
  case compat::Interpreter::kSuccess:
    return INTEROP_RETURN(Error::success());
  // The lookup found nothing, see compat::Interpreter::loadLibrary.
  case compat::Interpreter::kMoreInputExpected:
    return INTEROP_RETURN(LookupError::NotFound);
  default:
    break;
  }
  if (Msg.empty())
    Msg = std::string(lib_stem) + ": failed to load";
#endif
  return INTEROP_RETURN(toError(llvm::createStringError(Msg)));
}

Result<void> UnloadLibrary(const char* lib_stem) {
  INTEROP_TRACE(lib_stem);
  if (!lib_stem)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  auto* DLM = getInterp().getDynamicLibraryManager();
  std::string Path = DLM->lookupLibrary(lib_stem);
  if (Path.empty() || !DLM->isLibraryLoaded(Path))
    return INTEROP_RETURN(LookupError::NotFound);
  DLM->unloadLibrary(Path);
  return INTEROP_RETURN(Result<void>());
}

Result<std::string> SearchLibrariesForSymbol(const char* mangled_name,
                                             bool search_system /*true*/) {
  INTEROP_TRACE(mangled_name, search_system);
  if (!mangled_name)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  auto* DLM = getInterp().getDynamicLibraryManager();
  std::string Path = DLM->searchLibrariesForSymbol(mangled_name, search_system);
  if (Path.empty())
    return INTEROP_RETURN(LookupError::NotFound);
  return INTEROP_RETURN(std::move(Path));
}

static Result<void, Error>
InsertOrReplaceJitSymbol(compat::Interpreter& I,
                         const char* linker_mangled_name, uint64_t address) {
  // FIXME: This approach is problematic since we could replace a symbol
  // whose address was already taken by clients.
  //
  // A safer approach would be to define our symbol replacements early in the
  // bootstrap process like:
  // auto J = LLJITBuilder().create();
  // if (!J)
  //   return Err;
  //
  // if (Jupyter) {
  //   llvm::orc::SymbolMap Overrides;
  //   Overrides[J->mangleAndIntern("printf")] =
  //     { ExecutorAddr::fromPtr(&printf), JITSymbolFlags::Exported };
  //   Overrides[...] =
  //     { ... };
  //   if (auto Err =
  //   J->getProcessSymbolsJITDylib().define(absoluteSymbols(std::move(Overrides)))
  //     return Err;
  // }

  // FIXME: If we still want to do symbol replacement we should use the
  // ReplacementManager which is available in llvm 18.
  using namespace llvm;
  using namespace llvm::orc;

  // On Emscripten, clang-repl's Wasm executor runs the code: there is no
  // LLJIT to define the symbol in. No coverage lane runs Emscripten.
  llvm::orc::LLJIT* JitPtr = compat::getExecutionEngine(I);
  if (!JitPtr)
    return UsageError::Unsupported; // LCOV_EXCL_LINE
  llvm::orc::LLJIT& Jit = *JitPtr;
  // The lookup may materialize, and so link, what defines the symbol.
  LLVMErrorCapture Capture(getInterpInfo(&I), LLVMErrorCapture::Links);
  auto Symbol = compat::getSymbolAddress(I, linker_mangled_name);
  llvm::orc::ExecutionSession& ES = Jit.getExecutionSession();
  JITDylib& DyLib = *Jit.getProcessSymbolsJITDylib().get();

  // Only a symbol that exists is replaced: a missing one is a LinkError.
  if (llvm::Error Err = Symbol.takeError())
    return Capture.take(std::move(Err));

  // Nothing to define: the symbol already has this address.
  if (*Symbol && *Symbol == address)
    return Error::success();

  // Let's inject it.
  llvm::orc::SymbolMap InjectedSymbols;
  auto& DL = Jit.getDataLayout();
  char GlobalPrefix = DL.getGlobalPrefix();
  std::string tmp(linker_mangled_name);
  if (GlobalPrefix != '\0') {
    tmp = std::string(1, GlobalPrefix) + tmp;
  }
  auto Name = ES.intern(tmp);
  InjectedSymbols[Name] =
      ExecutorSymbolDef(ExecutorAddr(address), JITSymbolFlags::Exported);

  // We want to replace a symbol with a custom provided one.
  if (Symbol && address)
    // The symbol be in the DyLib or in-process.
    if (auto Err = DyLib.remove({Name}))
      return Capture.take(std::move(Err));

  if (llvm::Error Err = DyLib.define(absoluteSymbols(InjectedSymbols)))
    return Capture.take(std::move(Err));

  return Error::success();
}

Result<void, Error> InsertOrReplaceJitSymbol(const char* linker_mangled_name,
                                             uint64_t address) {
  INTEROP_TRACE(linker_mangled_name, address);
  if (!linker_mangled_name)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  return INTEROP_RETURN(
      InsertOrReplaceJitSymbol(getInterp(), linker_mangled_name, address));
}

Result<std::string> ObjToString(const Box& V) {
  INTEROP_TRACE(V);
  // An object behind ops that the library does not know need not be at the
  // address the Box holds: only a Box that Evaluate made or a view prints.
  // K_Char_U, which no Box that the API makes has, has no value to visit.
  if (!V.getType() || V.getKind() == Box::K_Unspecified ||
      V.getKind() == Box::K_Void || V.getKind() == Box::K_Char_U ||
      BoxPayload::isForeign(V))
    return INTEROP_RETURN(UsageError::InvalidArgument);
#ifdef CPPINTEROP_USE_CLING
  QualType QT = QualType::getFromOpaquePtr(V.getType());
  if (V.getKind() == Box::K_PtrOrObj) {
    // A view prints the object at its address.
    if (!BoxPayload::valueOf(V) && !V.getObjectPtr())
      return INTEROP_RETURN(UsageError::InvalidArgument);
  } else {
    // A fundamental prints as an object of its type: a built-in that a Box
    // of its kind holds, or an enumeration whose integer type is one.
    QualType Canon = QT.getCanonicalType();
    if (const auto* ET = Canon->getAs<EnumType>();
        ET && !Canon->isDependentType())
      Canon = ET->getDecl()->getIntegerType().getCanonicalType();
    const auto* BT = Canon.isNull() ? nullptr : Canon->getAs<BuiltinType>();
    if (!BT || boxKindOf(*BT) != V.getKind())
      return INTEROP_RETURN(UsageError::InvalidArgument);
  }
  // As C++ spells it, which cling parses: not _Bool, and fully qualified.
  const std::string Name = TypeAsString(QT);
  if (V.getKind() != Box::K_PtrOrObj)
    return INTEROP_RETURN(V.visit(
        [&](auto X) { return getInterp().toString(Name.c_str(), &X); }));
  // A Box that Evaluate made holds a value, which prints itself with its
  // type, as cling shows it: Interpreter::toString would take an enumerator,
  // a pointer or an array for the address of an object.
  if (const compat::Value* Payload = BoxPayload::valueOf(V)) {
    std::string Printed;
    llvm::raw_string_ostream OS(Printed);
    Payload->print(OS);
    OS.flush();
    if (!Printed.empty() && Printed.back() == '\n')
      Printed.pop_back();
    return INTEROP_RETURN(std::move(Printed));
  }
  // A view: the object of type QT is at the address the Box holds.
  void* Obj = V.getObjectPtr();
  return INTEROP_RETURN(getInterp().toString(Name.c_str(), Obj));
#else
  // clang-repl has no value printer for an object of a given type yet, so
  // the value in the Box is not read.
  return INTEROP_RETURN(UsageError::Unsupported);
#endif
}

/// The InstantiationError of Specialization, which is not null and failed.
/// Clang reports why only once, so the first one, with the diagnostics, is
/// kept for the calls after it; cling undoes the input that failed, and
/// reports again.
static Error KeepInstantiationError(LLVMErrorCapture& Capture,
                                    Decl* Specialization) {
#ifdef CPPINTEROP_USE_CLING
  return Capture.takeInstantiationError(Specialization);
#else
  auto [Kept, New] = Capture.info().FailedInstantiations.try_emplace(
      Specialization->getCanonicalDecl(), Error::success());
  if (!New) {
    // The kept error has what Clang reported the first time. What this call
    // captured, such as the end of its transaction failing again, says no
    // more: dropped, so that it is not printed when the capture ends.
    Capture.drop();
    return RenewInstantiationError(Kept->second);
  }
  Kept->second = Capture.takeInstantiationError(Specialization);
  return Kept->second;
#endif
}

static Error Instantiate(LLVMErrorCapture& Capture, Decl* Specialization,
                         llvm::function_ref<void()> Work) {
#ifndef CPPINTEROP_USE_CLING
  const auto& Failed = Capture.info().FailedInstantiations;
  if (auto Kept = Failed.find(Specialization->getCanonicalDecl());
      Kept != Failed.end())
    return RenewInstantiationError(Kept->second);
#endif
  Work();
  // Before the transaction ends and emits a function (cling; clang-repl emits
  // it with the next input): one whose body recovered from an error becomes
  // invalid first.
  if (!Capture.hasErrorDiags() && !Specialization->isInvalidDecl())
    return Error::success();
  return KeepInstantiationError(Capture, Specialization);
}

/// Instantiates \p Specialization with \p Work, in a capture of its own.
/// const_cast: instantiating is a lazy completion, and the handle stays
/// logically const, as in GetCXXRecordDefinition.
static Error InstantiateOnce(const Decl* Specialization,
                             llvm::function_ref<void()> Work,
                             InterpreterInfo* II /*=nullptr*/) {
  LLVMErrorCapture Capture(II ? *II : getInterpInfo());
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
  return Instantiate(Capture, const_cast<Decl*>(Specialization), Work);
}

static Result<DeclRef, Error>
InstantiateTemplate(TemplateDecl* TemplateD, TemplateArgumentListInfo& TLI,
                    Sema& S, bool instantiate_body, LLVMErrorCapture& Capture,
                    const compat::Interpreter& I) {
  // This is not right but we don't have a lot of options to choose from as a
  // template instantiation requires a valid source location.
  SourceLocation fakeLoc = GetValidSLoc(S);
  if (auto* FunctionTemplate = dyn_cast<FunctionTemplateDecl>(TemplateD)) {
    FunctionDecl* Specialization = nullptr;
    clang::sema::TemplateDeductionInfo Info(fakeLoc);
    TemplateDeductionResult Result =
        S.DeduceTemplateArguments(FunctionTemplate, &TLI, Specialization, Info,
                                  /*IsAddressOfFunction*/ true);
    // An error outside of what deduction may ignore, such as in a class that
    // a default argument instantiates, is reported, not deduced.
    if (Result != TemplateDeductionResult::Success && Capture.hasErrorDiags())
      return Capture.takeInstantiationError(nullptr);
    // A specialization whose body failed before is invalid, and deduction
    // fails on it: it is the instantiation that failed, whose first error is
    // kept.
    if (Result != TemplateDeductionResult::Success && Specialization &&
        Specialization->isInvalidDecl())
      return KeepInstantiationError(Capture, Specialization);
    if (Result != TemplateDeductionResult::Success)
      return MakeDeductionError(S, Result, Info, FunctionTemplate, &I);
    if (instantiate_body)
      if (Error E = Instantiate(Capture, Specialization, [&] {
            InstantiateFunctionDefinition(Specialization);
          }))
        return E;
    return DeclRef(Specialization);
  }

  if (auto* VarTemplate = dyn_cast<VarTemplateDecl>(TemplateD)) {
#if CLANG_VERSION_MAJOR < 22
    DeclResult R = S.CheckVarTemplateId(VarTemplate, fakeLoc, fakeLoc, TLI);
#else
    DeclResult R = S.CheckVarTemplateId(VarTemplate, fakeLoc, fakeLoc, TLI,
                                        /*SetWrittenArgs=*/true);
#endif
    if (R.isInvalid() || !R.get())
      return Capture.takeInstantiationError(nullptr);
    return DeclRef(R.get());
  }

  // This will instantiate tape<T> TyRef and return it.
  SourceLocation noLoc;
#if CLANG_VERSION_MAJOR < 22
  QualType TT = S.CheckTemplateIdType(TemplateName(TemplateD), noLoc, TLI);
#else
  QualType TT = S.CheckTemplateIdType(
      ElaboratedTypeKeyword::None, TemplateName(TemplateD), noLoc, TLI,
      /*Scope=*/nullptr, /*ForNestedNameSpecifier=*/false);
#endif
  if (TT.isNull())
    return Capture.takeInstantiationError(nullptr);

  // A template without a definition gives an incomplete class, which is fine.
  DeclRef Specialization = GetScopeFromType(TT);
  // Such as an alias template of a pointer type: a type without a declaration,
  // with any backend.
  if (!Specialization)
    return UsageError::InvalidArgument;
  if (Error E = Instantiate(Capture, unwrap<Decl>(Specialization),
                            [&] { (void)S.isCompleteType(fakeLoc, TT); }))
    return E;
  return Specialization;
}

static Result<DeclRef, Error>
InstantiateTemplate(compat::Interpreter& I, DeclRef tmpl,
                    const TemplateArgInfo* template_args,
                    size_t template_args_size, bool instantiate_body) {
  if (template_args_size && !template_args)
    return UsageError::InvalidArgument;
  auto* TmplD = dyn_cast_or_null<TemplateDecl>(unwrap<Decl>(tmpl));
  if (!TmplD)
    return UsageError::InvalidArgument;
  auto& S = I.getSema();
  auto& C = S.getASTContext();
  for (size_t i = 0; i < template_args_size; ++i)
    if (!IsTemplateArgument(template_args[i], C))
      return UsageError::InvalidArgument;

  TemplateArgumentListInfo TLI{};
  for (size_t i = 0; i < template_args_size; ++i) {
    QualType ArgTy = QualType::getFromOpaquePtr(template_args[i].m_Type);
    TemplateArgument TA(ArgTy);
    if (template_args[i].m_IntegralValue) {
      // We have a non-TyRef template parameter. Create an integral value from
      // the string representation.
      auto Res = llvm::APSInt(template_args[i].m_IntegralValue);
      Res = Res.extOrTrunc(C.getIntWidth(ArgTy));
      TA = TemplateArgument(C, Res, ArgTy);
    }
    TLI.addArgument(
        S.getTrivialTemplateArgumentLoc(TA, QualType(), SourceLocation()));
  }

  LLVMErrorCapture Capture(getInterpInfo(&I));
  Result<DeclRef, Error> R = [&] {
    // Errors from Sema calls outside an input would fail the next one, also
    // those of the end of the transaction, which instantiates more (cling;
    // clang-repl does that with the next input). cling undoes a transaction
    // that ends with errors: the next call instantiates the specialization
    // again.
    compat::DiagnosticsEngineRAII DiagsRAII(S.getDiagnostics());
    // We will create a new decl, push a transaction.
    compat::SynthesizingCodeRAII RAII(&I);
    return InstantiateTemplate(TmplD, TLI, S, instantiate_body, Capture, I);
  }();
  // A new Result: looking at R counts as its check. What the end of the
  // transaction then reports (cling) follows from that error.
  if (!R.ok()) {
    Capture.dropErrors();
    return std::move(R).error();
  }
  // What the end of the transaction instantiates (cling), such as the
  // definition of a static data member, can fail too.
  if (Capture.hasErrorDiags() || unwrap<Decl>(*R)->isInvalidDecl())
    return KeepInstantiationError(Capture, unwrap<Decl>(*R));
  return R;
}

Result<DeclRef, Error> InstantiateTemplate(DeclRef tmpl,
                                           const TemplateArgInfo* template_args,
                                           size_t template_args_size,
                                           bool instantiate_body) {
  INTEROP_TRACE(tmpl, template_args, template_args_size, instantiate_body);
  return INTEROP_RETURN(InstantiateTemplate(
      getInterp(), tmpl, template_args, template_args_size, instantiate_body));
}

Result<DeclRef, Error>
InstantiateTemplate(DeclRef tmpl,
                    const std::vector<TemplateArgInfo>& template_args,
                    bool instantiate_body) {
  INTEROP_TRACE(tmpl, template_args, instantiate_body);
  // Forward to the static helper directly (not the deprecated public
  // overload) to avoid a nested INTEROP_TRACE.
  return INTEROP_RETURN(
      InstantiateTemplate(getInterp(), tmpl, template_args.data(),
                          template_args.size(), instantiate_body));
}

void GetClassTemplateArgs(ConstDeclRef templ_instance,
                          std::vector<TemplateArgInfo>& args) {
  INTEROP_TRACE(templ_instance, INTEROP_OUT(args));
  const auto* CTSD = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      unwrap<Decl>(templ_instance));
  if (!CTSD)
    return INTEROP_VOID_RETURN();
  for (const auto& TA : CTSD->getTemplateArgs().asArray()) {
    // FIXME: Support cases with m_IntegralValue.
    args.push_back({TA.getAsType().getAsOpaquePtr()});
  }
  return INTEROP_VOID_RETURN();
}

void GetClassTemplateInstantiationArgs(ConstDeclRef templ_instance,
                                       std::vector<TemplateArgInfo>& args) {
  INTEROP_TRACE(templ_instance, INTEROP_OUT(args));
  const auto* CTSD = llvm::dyn_cast_or_null<ClassTemplateSpecializationDecl>(
      unwrap<Decl>(templ_instance));
  if (!CTSD)
    return INTEROP_VOID_RETURN();
  for (const auto& TA : CTSD->getTemplateInstantiationArgs().asArray()) {
    switch (TA.getKind()) {
    default:
      assert(0 && "Not yet supported!");
      break;
    case TemplateArgument::Pack:
      for (auto SubTA : TA.pack_elements())
        args.push_back({SubTA.getAsType().getAsOpaquePtr()});
      break;
    case TemplateArgument::Integral:
      // FIXME: Support this case where the problem is where we provide the
      // storage for the m_IntegralValue.
      // llvm::APSInt Val = TA.getAsIntegral();
      // args.push_back({TA.getIntegralType(), TA.getAsIntegral()})
      // break;
    case TemplateArgument::Type:
      args.push_back({TA.getAsType().getAsOpaquePtr()});
    }
  }
  return INTEROP_VOID_RETURN();
}

Result<FuncRef, Error>
InstantiateTemplateFunctionFromString(const char* function_template) {
  INTEROP_TRACE(function_template);
  if (!function_template)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  // FIXME: Drop this interface and replace it with the proper overload
  // resolution handling and template instantiation selection.

  // Try to force template instantiation and overload resolution.
  static unsigned long long var_count = 0;
  std::string id = "__Cppyy_GetMethTmpl_" + std::to_string(var_count++);
  std::string instance = "auto " + id + " = " + function_template + ";\n";

  // The input runs, so it links.
  InterpreterInfo& Info = getInterpInfo();
  LLVMErrorCapture Capture(Info, LLVMErrorCapture::Links);
#ifdef CPPINTEROP_USE_CLING
  // cling succeeds for an input that it recovered from. The capture sees the
  // errors of this thread's call; the trap counts those of the engine, also
  // of another thread's call while this one waits, so it decides only where
  // a host replaced the consumer, as in Declare.
  clang::DiagnosticsEngine& Diag = getSema().getDiagnostics();
  clang::DiagnosticErrorTrap Trap(Diag);
  const bool Compiled =
      getInterp().declare(instance) == compat::Interpreter::kSuccess;
  const bool Ours = Info.Consumer && Diag.getClient() == Info.Consumer;
  // Made once: assigning over an Error that was not checked aborts.
  llvm::Error Err =
      Compiled && !(Ours ? Capture.hasErrorDiags() : Trap.hasErrorOccurred())
          ? llvm::Error::success()
          : llvm::createStringError("the input failed");
#else
  llvm::Error Err = getInterp().processOrError(instance);
#endif
  if (Error E = Capture.take(std::move(Err)))
    return INTEROP_RETURN(std::move(E));
  // Not the traced GetNamed: the trace of this call has no inner call.
  NamedDecl* ND = nullptr;
  {
    compat::SynthesizingCodeRAII RAII(&getInterp());
    ND = CppInternal::utils::Lookup::Named(&getSema(), id);
  }
  // The sentinel of a lookup that finds more than one declaration
  // (LookupResult2Decl).
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast,performance-no-int-to-ptr)
  auto* VD = ND != reinterpret_cast<NamedDecl*>(-1)
                 ? dyn_cast_or_null<VarDecl>(ND)
                 : nullptr;
  // Not a function, such as a variable or an object. Without an initializer
  // only if the input was in error and the capture did not see it, as when a
  // host replaced its consumer.
  Expr* Init = VD ? VD->getInit() : nullptr;
  auto* DRE = Init ? dyn_cast<DeclRefExpr>(Init->IgnoreImpCasts()) : nullptr;
  if (!DRE || !isa<FunctionDecl>(DRE->getDecl()))
    return INTEROP_RETURN(UsageError::InvalidArgument);
  return INTEROP_RETURN(FuncRef(DRE->getDecl()));
}

void GetAllCppNames(ConstDeclRef DRef, std::set<std::string>& names) {
  INTEROP_TRACE(DRef, INTEROP_OUT(names));
  const auto* D = unwrap<clang::Decl>(DRef);
  clang::DeclContext* DC;
  clang::DeclContext::decl_iterator decl;

  compat::SynthesizingCodeRAII RAII(&getInterp());

  if (const auto* TD = dyn_cast_or_null<TagDecl>(D)) {
    DC = clang::TagDecl::castToDeclContext(TD);
    decl = DC->decls_begin();
    decl++;
  } else if (const auto* ND = dyn_cast_or_null<NamespaceDecl>(D)) {
    DC = clang::NamespaceDecl::castToDeclContext(ND);
    decl = DC->decls_begin();
  } else if (const auto* TUD = dyn_cast_or_null<TranslationUnitDecl>(D)) {
    DC = clang::TranslationUnitDecl::castToDeclContext(TUD);
    decl = DC->decls_begin();
  } else {
    return INTEROP_VOID_RETURN();
  }

  for (/* decl set above */; decl != DC->decls_end(); decl++) {
    if (const auto* ND = llvm::dyn_cast_or_null<NamedDecl>(*decl)) {
      names.insert(ND->getNameAsString());
    }
  }
  return INTEROP_VOID_RETURN();
}

void GetEnums(ConstDeclRef DRef, std::vector<std::string>& Result) {
  INTEROP_TRACE(DRef, INTEROP_OUT(Result));
  // collectAllContexts is non-const but logically read-only here.
  auto* D = const_cast<clang::Decl*>(unwrap<clang::Decl>(DRef));

  if (!llvm::isa_and_nonnull<clang::DeclContext>(D))
    return INTEROP_VOID_RETURN();

  auto* DC = llvm::dyn_cast<clang::DeclContext>(D);

  llvm::SmallVector<clang::DeclContext*, 4> DCs;
  DC->collectAllContexts(DCs);

  // FIXME: We should use a lookup based approach instead of brute force
  for (auto* DC : DCs) {
    for (auto decl = DC->decls_begin(); decl != DC->decls_end(); decl++) {
      if (auto* ND = llvm::dyn_cast_or_null<EnumDecl>(*decl)) {
        Result.push_back(ND->getNameAsString());
      }
    }
  }
  return INTEROP_VOID_RETURN();
}

// FIXME: On the CPyCppyy side the receiver is of TyRef
//        vector<long int> instead of vector<size_t>
std::vector<long int> GetDimensions(ConstTypeRef TyRef) {
  INTEROP_TRACE(TyRef);
  QualType Qual = QualType::getFromOpaquePtr(TyRef.data);
  if (Qual.isNull())
    return INTEROP_RETURN(std::vector<long int>{});
  Qual = Qual.getCanonicalType();
  std::vector<long int> dims;
  if (Qual->isArrayType()) {
    const auto* ArrayType = dyn_cast<clang::ArrayType>(Qual.getTypePtr());
    while (ArrayType) {
      if (const auto* CAT = dyn_cast_or_null<ConstantArrayType>(ArrayType)) {
        llvm::APSInt Size(CAT->getSize());
        long int ArraySize = Size.getLimitedValue();
        dims.push_back(ArraySize);
      } else /* VariableArrayType, DependentSizedArrayType, IncompleteArrayType
              */
      {
        dims.push_back(DimensionValue::UNKNOWN_SIZE);
      }
      ArrayType = ArrayType->getElementType()->getAsArrayTypeUnsafe();
    }
    return INTEROP_RETURN(dims);
  }
  return INTEROP_RETURN(dims);
}

static bool IsDerivedFromImpl(const CXXRecordDecl* Derived,
                              const CXXRecordDecl* Base) {
  // A class is completed or instantiated as for SizeOf; with clang-repl, why
  // a specialization or a member class of one does not instantiate is kept,
  // as for IsComplete.
  CXXRecordDecl* Def = GetCXXRecordDefinition(Derived);
  if (!Def)
    return false;
  compat::SynthesizingCodeRAII RAII(&getInterp());
  auto& S = getSema();
  // Def is complete, or still being defined (IsTypeDerivedFrom called while
  // its class is parsed or instantiated): Sema completes neither, and so
  // reports nothing. Sema does not change Base.
  return S.IsDerivedFrom(
      GetValidSLoc(S), Def,
      // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
      const_cast<CXXRecordDecl*>(Base));
}

static bool IsTypeDerivedFromImpl(ConstTypeRef derived, ConstTypeRef base) {
  if (!derived || !base)
    return false;
  auto derivedType = clang::QualType::getFromOpaquePtr(derived.data);
  auto baseType = clang::QualType::getFromOpaquePtr(base.data);
  // What is no class derives from nothing, and nothing derives from it.
  auto* DerivedRD = derivedType->getAsCXXRecordDecl();
  auto* BaseRD = baseType->getAsCXXRecordDecl();
  if (!DerivedRD || !BaseRD)
    return false;

  return IsDerivedFromImpl(DerivedRD, BaseRD);
}

bool IsTypeDerivedFrom(ConstTypeRef derived, ConstTypeRef base) {
  INTEROP_TRACE(derived, base);
  return INTEROP_RETURN(IsTypeDerivedFromImpl(derived, base));
}

std::string GetFunctionArgDefault(ConstFuncRef func, size_t param_index) {
  INTEROP_TRACE(func, param_index);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<clang::Decl>(func));
  const clang::ParmVarDecl* PI = nullptr;

  if (const auto* FD = llvm::dyn_cast_or_null<clang::FunctionDecl>(D))
    PI = FD->getNonObjectParameter(param_index);

  else if (const auto* FD =
               llvm::dyn_cast_or_null<clang::FunctionTemplateDecl>(D))
    PI = (FD->getTemplatedDecl())->getNonObjectParameter(param_index);

  if (PI && PI->hasDefaultArg()) {
    // Print the AST with ConstantsAsWritten and the interpreter's ASTContext:
    // literal leaves with valid source ranges then render from source text
    // ("3.14", not the representation-precision "3.1400000000000001"). The
    // previous std::stod normalization terminated the exception-free build on
    // symbolic defaults such as `double ratio = kDefaultRatio`.
    std::string Result;
    llvm::raw_string_ostream OS(Result);
    const Expr* DefaultArgExpr = nullptr;
    compat::SynthesizingCodeRAII RAII(&getInterp());
    if (PI->hasUninstantiatedDefaultArg())
      DefaultArgExpr = PI->getUninstantiatedDefaultArg();
    else
      DefaultArgExpr = PI->getDefaultArg();
    ASTContext& Ctx = getASTContext();
    PrintingPolicy Policy(Ctx.getLangOpts());
    Policy.ConstantsAsWritten = true;
    DefaultArgExpr->printPretty(OS, nullptr, Policy, /*Indentation=*/0,
                                /*NewlineSymbol=*/"\n", &Ctx);

    // CPyCppyy evaluates numeric defaults in Python after stripping
    // uppercase literal suffixes, so print the suffix in its canonical
    // uppercase form ("5.f" -> "5.F"). The per-kind alphabets keep hex
    // digits safe: 'f' in 0x1f is a digit of an IntegerLiteral, whose
    // suffix alphabet has no 'f'.
    const Expr* Leaf = DefaultArgExpr->IgnoreImpCasts();
    if (const auto* UO = llvm::dyn_cast<clang::UnaryOperator>(Leaf))
      Leaf = UO->getSubExpr()->IgnoreImpCasts();
    const char* SuffixAlphabet = nullptr;
    if (llvm::isa<IntegerLiteral>(Leaf))
      SuffixAlphabet = "uUlLzZ";
    else if (llvm::isa<FloatingLiteral>(Leaf))
      SuffixAlphabet = "fFlL";
    if (SuffixAlphabet)
      for (size_t I = Result.find_last_not_of(SuffixAlphabet) + 1;
           I < Result.size(); ++I)
        Result[I] = llvm::toUpper(Result[I]);

    return INTEROP_RETURN(Result);
  }
  return INTEROP_RETURN("");
}

bool IsConstMethod(ConstFuncRef method) {
  INTEROP_TRACE(method);
  if (!method)
    return INTEROP_RETURN(false);

  const auto* D = UnwrapUsingShadowToFunction(unwrap<clang::Decl>(method));
  if (const auto* func = dyn_cast<CXXMethodDecl>(D))
    return INTEROP_RETURN(func->getMethodQualifiers().hasConst());

  return INTEROP_RETURN(false);
}

std::string GetFunctionArgName(ConstFuncRef func, size_t param_index) {
  INTEROP_TRACE(func, param_index);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<clang::Decl>(func));
  const clang::ParmVarDecl* PI = nullptr;

  if (const auto* FD = llvm::dyn_cast_or_null<clang::FunctionDecl>(D))
    PI = FD->getNonObjectParameter(param_index);
  else if (const auto* FD =
               llvm::dyn_cast_or_null<clang::FunctionTemplateDecl>(D))
    PI = (FD->getTemplatedDecl())->getNonObjectParameter(param_index);

  return INTEROP_RETURN(PI ? PI->getNameAsString() : "");
}

std::string GetSpellingFromOperator(Operator Operator) {
  INTEROP_TRACE(Operator);
  return INTEROP_RETURN(
      clang::getOperatorSpelling((clang::OverloadedOperatorKind)Operator));
}

Operator GetOperatorFromSpelling(const std::string& op) {
  INTEROP_TRACE(op);
#define OVERLOADED_OPERATOR(Name, Spelling, Token, Unary, Binary, MemberOnly)  \
  if ((Spelling) == op) {                                                      \
    return INTEROP_RETURN((Operator)OO_##Name);                                \
  }
#include "clang/Basic/OperatorKinds.def"
  return INTEROP_RETURN(Operator::OP_None);
}

OperatorArity GetOperatorArity(ConstFuncRef op) {
  INTEROP_TRACE(op);
  const auto* D = UnwrapUsingShadowToFunction(unwrap<Decl>(op));
  if (const auto* FD = llvm::dyn_cast_or_null<FunctionDecl>(D)) {
    if (FD->isOverloadedOperator()) {
      switch (FD->getOverloadedOperator()) {
#define OVERLOADED_OPERATOR(Name, Spelling, Token, Unary, Binary, MemberOnly)  \
  case OO_##Name:                                                              \
    if ((Unary) && (Binary))                                                   \
      return INTEROP_RETURN(kBoth);                                            \
    if (Unary)                                                                 \
      return INTEROP_RETURN(kUnary);                                           \
    if (Binary)                                                                \
      return INTEROP_RETURN(kBinary);                                          \
    break;
#include "clang/Basic/OperatorKinds.def"
      default:
        break;
      }
    }
  }
  return INTEROP_RETURN((OperatorArity)~0U);
}

void GetOperator(ConstDeclRef DRef, Operator op,
                 std::vector<FuncRef>& operators, OperatorArity kind) {
  INTEROP_TRACE(DRef, op, INTEROP_OUT(operators), kind);
  const auto* D = unwrap<Decl>(DRef);
  compat::SynthesizingCodeRAII RAII(&getInterp());
  if (const auto* CXXRD = llvm::dyn_cast_or_null<CXXRecordDecl>(D)) {
    auto fn = [&operators, kind, op](const RecordDecl* RD) {
      ASTContext& C = RD->getASTContext();
      DeclContextLookupResult Result =
          RD->lookup(C.DeclarationNames.getCXXOperatorName(
              (clang::OverloadedOperatorKind)op));
      for (auto* i : Result) {
        if (kind & GetOperatorArity(i))
          operators.push_back(i);
      }
      return true;
    };
    fn(CXXRD);
    CXXRD->forallBases(fn);
  } else if (const auto* DC = llvm::dyn_cast_or_null<DeclContext>(D)) {
    ASTContext& C = getSema().getASTContext();
    DeclContextLookupResult Result =
        DC->lookup(C.DeclarationNames.getCXXOperatorName(
            (clang::OverloadedOperatorKind)op));

    for (auto* i : Result) {
      if (kind & GetOperatorArity(i))
        operators.push_back(i);
    }
  }
  return INTEROP_VOID_RETURN();
}

Result<ObjectRef, Error> Allocate(DeclRef DRef, size_t count) {
  INTEROP_TRACE(DRef, count);
  Result<size_t, Error> Size = SizeOfImpl(DRef);
  if (!Size)
    return INTEROP_RETURN(Size.error());
  // A product that wraps would allocate less than count objects need.
  bool Overflowed = false;
  size_t Bytes = llvm::SaturatingMultiply(*Size, count, &Overflowed);
  if (Overflowed)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  return INTEROP_RETURN((ObjectRef)::operator new(Bytes));
}

void Deallocate(DeclRef DRef, ObjectRef address, size_t count) {
  INTEROP_TRACE(DRef, address, count);
  // Allocate uses the unsized operator new. The sized operator delete exists
  // only with sized deallocation, which Clang before 19 does not enable.
  ::operator delete(address.data);
  return INTEROP_VOID_RETURN();
}

// FIXME: Add optional arguments to the operator new.
static Result<ObjectRef, Error> Construct(compat::Interpreter& interp,
                                          DeclRef DRef, void* arena,
                                          size_t count) {
  // DRef may be either a class or a specific constructor declaration.
  const auto* D = unwrap<Decl>(DRef);
  FuncRef ctor;
  if (const auto* CD =
          dyn_cast<CXXConstructorDecl>(UnwrapUsingShadowToFunction(D))) {
    // It is called without arguments, as a default constructor for an array.
    // The wrapper of an inherited one constructs one object only. One that a
    // using-declaration names is refused below for any count, as it would be
    // a default constructor: the test here only comes first.
    if (getWrapperArity(CD).first ||
        (count > 1 &&
         (!CD->isDefaultConstructor() || isa<ConstructorUsingShadowDecl>(D))))
      return UsageError::InvalidArgument;
    // One that a using-declaration inherits constructs the class of the
    // using-declaration.
    const CXXRecordDecl* Class = CD->getParent();
    if (const auto* CUSD = dyn_cast<ConstructorUsingShadowDecl>(D))
      Class = CUSD->getParent();
    if (Class->isAbstract())
      return UsageError::Abstract;
    // Called without arguments, an inherited constructor would be a default
    // constructor of the class, which a using-declaration does not make: its
    // wrapper constructs nothing (make_narg_call_with_return).
    const CXXConstructorDecl* Inherited = nullptr;
    if (isa<ConstructorUsingShadowDecl>(D))
      Inherited = CD;
    else if (CD->isInheritingConstructor())
      Inherited = CD->getInheritedConstructor().getConstructor();
    if (Inherited && Inherited->isDefaultConstructor())
      return UsageError::InvalidArgument;
    ctor = wrap<FuncRef>(DRef.data);
  } else {
    const auto* RD = dyn_cast<CXXRecordDecl>(D);
    if (!RD)
      return UsageError::InvalidArgument;
    if (Error E = RequireDefinition(RD))
      return E;
    RD = RD->getDefinition();
    if (RD->isAbstract())
      return UsageError::Abstract;
    if (!RD->hasDefaultConstructor())
      return UsageError::InvalidArgument;
    Result<FuncRef, Error> Default = GetDefaultConstructor(interp, DRef);
    if (!Default)
      return Default.error();
    ctor = *Default;
  }

  Result<JitCall, Error> JC = MakeCallable(&interp, ctor);
  if (!JC)
    return JC.error();
  // Invoke the constructor in one shot: placement new into a non-null
  // arena, else new.
  void* result = arena;
  JC->InvokeConstructor(static_cast<void*>(&result), count, /*args=*/{}, arena);
  // No object is no success.
  if (!result)
    return toError(llvm::createStringError("the constructor made no object"));
  return ObjectRef(result);
}

Result<ObjectRef, Error> Construct(DeclRef DRef, void* arena /*=nullptr*/,
                                   size_t count /*=1UL*/) {
  INTEROP_TRACE(DRef, arena, count);
  if (!DRef || !count)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  return INTEROP_RETURN(Construct(getInterp(), DRef, arena, count));
}

static Result<void, Error> Destruct(compat::Interpreter& interp, ObjectRef This,
                                    const Decl* Class, bool withFree,
                                    size_t nary) {
  // The class, also through a typedef; the wrapper is made for Class itself.
  const auto* RD = dyn_cast<CXXRecordDecl>(Class);
  if (const auto* TD = dyn_cast<TypedefNameDecl>(Class))
    RD = TD->getUnderlyingType()->getAsCXXRecordDecl();
  if (!RD)
    return UsageError::InvalidArgument;
  InterpreterInfo& II = getInterpInfo(&interp);
  // A wrapper is stored only for a class that passed the checks below.
  auto Known = II.DtorWrapperStore.find(Class);
  if (Known != II.DtorWrapperStore.end()) {
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    reinterpret_cast<JitCall::DestructorCall>(Known->second)(This.data, nary,
                                                             withFree);
    return Error::success();
  }
  if (Error E = RequireDefinition(RD))
    return E;
  if (const CXXDestructorDecl* Dtor = RD->getDefinition()->getDestructor()) {
    if (Dtor->isDeleted())
      return UsageError::Deleted;
    // As for MakeFunctionCallable: the body first, then the wrapper.
    if (Error E = InstantiateBody(II, Dtor))
      return E;
  }

  LLVMErrorCapture Capture(II, LLVMErrorCapture::Links);
  llvm::Error Err = llvm::Error::success();
  (void)!Err; // set by make_dtor_wrapper
  JitCall::DestructorCall Wrapper = make_dtor_wrapper(interp, Class, Err);
  if (!Wrapper) {
    // A failure takes what the session reported too.
    if (!Err)
      Err = llvm::createStringError("the class cannot be destroyed");
    return Capture.take(std::move(Err));
  }
  llvm::consumeError(std::move(Err));
  (*Wrapper)(This.data, nary, withFree);
  return Error::success();
}

Result<void, Error> Destruct(ObjectRef This, DeclRef DRef,
                             bool withFree /*=true*/, size_t count /*=0UL*/) {
  INTEROP_TRACE(This, DRef, withFree, count);
  if (!This || !DRef)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  return INTEROP_RETURN(
      Destruct(getInterp(), This, unwrap<Decl>(DRef), withFree, count));
}

class StreamCaptureInfo {
  FILE* m_TempFile = nullptr;
  int m_FD = -1;
  int m_DupFD = -1;
  bool m_OwnsFile = true;

public:
#ifdef _MSC_VER
  StreamCaptureInfo(int FD)
      : m_TempFile{[]() {
          FILE* stream = nullptr;
          errno_t err;
          err = tmpfile_s(&stream);
          if (err)
            printf("Cannot create temporary file!\n");
          return stream;
        }()},
        m_FD(FD) {
#else
  StreamCaptureInfo(int FD) : m_FD(FD) {
#if !defined(CPPINTEROP_USE_CLING) && !defined(_WIN32)
    auto& I = getInterp();
    if (I.isOutOfProcess()) {
      // Use interpreter-managed redirection file for out-of-process
      // redirection. Since, we are using custom pipes instead of stdout, sterr,
      // it is kind of necessary to have this complication in StreamCaptureInfo.

      // TODO(issues/733): Refactor the stream redirection
      FILE* redirected = I.getRedirectionFileForOutOfProcess(FD);
      if (redirected) {
        m_TempFile = redirected;
        m_OwnsFile = false;
        if (ftruncate(fileno(m_TempFile), 0) != 0)
          perror("ftruncate");
        if (lseek(fileno(m_TempFile), 0, SEEK_SET) == -1)
          perror("lseek");
      }
    } else {
      m_TempFile = tmpfile();
    }
#else
    m_TempFile = tmpfile();
#endif
#endif

    if (!m_TempFile) {
      perror("StreamCaptureInfo: Unable to create temp file");
      return;
    }

    m_DupFD = dup(FD);

    // Flush now or can drop the buffer when dup2 is called with Fd later.
    // This seems only necessary when piping stdout or stderr, but do it
    // for ttys to avoid over complicated code for minimal benefit.
    ::fflush(FD == STDOUT_FILENO ? stdout : stderr);
    if (dup2(fileno(m_TempFile), FD) < 0)
      perror("StreamCaptureInfo:");
  }
  StreamCaptureInfo(const StreamCaptureInfo&) = delete;
  StreamCaptureInfo& operator=(const StreamCaptureInfo&) = delete;
  StreamCaptureInfo(StreamCaptureInfo&&) = delete;
  StreamCaptureInfo& operator=(StreamCaptureInfo&&) = delete;

  ~StreamCaptureInfo() {
    assert(m_DupFD == -1 && "Captured output not used?");
    // Only close the temp file if we own it
    if (m_OwnsFile && m_TempFile)
      fclose(m_TempFile);
  }

  std::string GetCapturedString() {
    assert(m_DupFD != -1 && "Multiple calls to GetCapturedString");

    fflush(nullptr);
    if (dup2(m_DupFD, m_FD) < 0)
      perror("StreamCaptureInfo:");
    // Go to the end of the file.
    if (fseek(m_TempFile, 0L, SEEK_END) != 0)
      perror("StreamCaptureInfo:");

    // Get the size of the file.
    long bufsize = ftell(m_TempFile);
    if (bufsize == -1) {
      perror("StreamCaptureInfo:");
      close(m_DupFD);
      m_DupFD = -1;
      return "";
    }

    // Allocate our buffer to that size.
    std::unique_ptr<char[]> content(new char[bufsize + 1]);

    // Go back to the start of the file.
    if (fseek(m_TempFile, 0L, SEEK_SET) != 0)
      perror("StreamCaptureInfo:");

    // Read the entire file into memory.
    size_t newLen = fread(content.get(), sizeof(char), bufsize, m_TempFile);
    if (ferror(m_TempFile) != 0)
      fputs("Error reading file", stderr);
    else
      content[newLen++] = '\0'; // Just to be safe.

    std::string result = content.get();
    close(m_DupFD);
    m_DupFD = -1;
#if !defined(_WIN32) && !defined(CPPINTEROP_USE_CLING)
    auto& I = getInterp();
    if (I.isOutOfProcess()) {
      int fd = fileno(m_TempFile);
      if (ftruncate(fd, 0) != 0)
        perror("ftruncate");
      if (lseek(fd, 0, SEEK_SET) == -1)
        perror("lseek");
    }
#endif
    return result;
  }
};

static std::stack<StreamCaptureInfo>& GetRedirectionStack() {
  static std::stack<StreamCaptureInfo> sRedirectionStack;
  return sRedirectionStack;
}

void BeginStdStreamCapture(CaptureStreamKind fd_kind) {
  INTEROP_TRACE(fd_kind);
  GetRedirectionStack().emplace((int)fd_kind);
  return INTEROP_VOID_RETURN();
}

std::string EndStdStreamCapture() {
  INTEROP_TRACE();
  assert(GetRedirectionStack().size());
  StreamCaptureInfo& SCI = GetRedirectionStack().top();
  std::string result = SCI.GetCapturedString();
  GetRedirectionStack().pop();
  return INTEROP_RETURN(result);
}

Result<void, Error> CodeComplete(std::vector<std::string>& Results,
                                 const char* code,
                                 unsigned complete_line /* = 1U */,
                                 unsigned complete_column /* = 1U */) {
  INTEROP_TRACE(INTEROP_OUT(Results), code, complete_line, complete_column);
  if (!code)
    return INTEROP_RETURN(UsageError::InvalidArgument);
  return INTEROP_RETURN(toError(compat::codeComplete(
      Results, getInterp(), code, complete_line, complete_column)));
}

Result<void, Error> Undo(unsigned N) {
  INTEROP_TRACE(N);
  compat::SynthesizingCodeRAII RAII(&getInterp());
  InterpreterInfo& II = getInterpInfo();
  II.MaterializedODRVariables.clear();
  // The code of a wrapper may be in the input that is undone.
  II.WrapperStore.clear();
  II.DtorWrapperStore.clear();
#ifdef CPPINTEROP_USE_CLING
  getInterp().unload(N);
  return INTEROP_RETURN(Result<void, Error>());
#else
  return INTEROP_RETURN(toError(getInterp().Undo(N)));
#endif
}

} // namespace Cpp

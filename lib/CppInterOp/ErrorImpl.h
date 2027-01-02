//===--- ErrorImpl.h - The implementation of Error.h ------------*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// The implementation side of CppInterOp/Error.h: the text of each payload
// kind, capturing what Clang and the JIT report (the diagnostics of the code
// that CppInterOp compiles and the llvm::Error of its JIT) instead of printing
// it, and the errors made from Sema's overload resolution and deduction.
//
//===----------------------------------------------------------------------===//

#ifndef CPPINTEROP_LIB_ERRORIMPL_H // NOLINT(llvm-header-guard): as lib/*.h
#define CPPINTEROP_LIB_ERRORIMPL_H

#include "Compatibility.h"
#include "InterpreterInfo.h"

#include "CppInterOp/CppInterOpTypes.h"
#include "CppInterOp/Error.h"

#include "clang/AST/DeclTemplate.h"
#include "clang/Basic/Diagnostic.h"
#include "clang/Sema/Overload.h"
#include "clang/Sema/Sema.h"
#include "clang/Sema/TemplateDeduction.h"

#include "llvm/Support/Compiler.h"
#include "llvm/Support/Error.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace clang {
class CompilerInstance;
class LangOptions;
class Preprocessor;
} // namespace clang

namespace Cpp {

class LLVMErrorCapture;

/// The strings of one diagnostic in an error.
struct DiagnosticText {
  std::string Message;
  std::string File;
  unsigned Line = 0;
  unsigned Column = 0;
  std::string Rendered;
  DiagnosticSeverity Sev = DiagnosticSeverity::Error;
};

/// A diagnostic as Clang reported it, to report again, and its text, made
/// when it is reported: cling frees the source of a declaration that fails.
struct CapturedDiagnostic {
  clang::StoredDiagnostic Stored;
  DiagnosticText Text;
};

/// The interpreter's DiagnosticConsumer, which the DiagnosticsEngine owns.
/// While a capture of its interpreter is active it stores what Clang reports
/// there; otherwise it forwards to the consumer that was installed before it.
/// InterpreterInfo::Consumer refers to it while it lives: it is freed by
/// UninstallCaptureConsumer() (InterpreterInfo.h), or by a host that replaces
/// the engine's client, maybe in a call that captures.
class CaptureConsumer : public clang::DiagnosticConsumer {
public:
  CaptureConsumer(const clang::CompilerInstance& CI, InterpreterInfo& Info,
                  std::unique_ptr<clang::DiagnosticConsumer> Owned,
                  clang::DiagnosticConsumer* Raw)
      : CI(CI), Registration(&Info), Owned(std::move(Owned)), Raw(Raw) {}
  /// The captures then replay nothing more: what they took is dropped.
  ~CaptureConsumer() override;
  CaptureConsumer(const CaptureConsumer&) = delete;
  CaptureConsumer& operator=(const CaptureConsumer&) = delete;
  CaptureConsumer(CaptureConsumer&&) = delete;
  CaptureConsumer& operator=(CaptureConsumer&&) = delete;

  void BeginSourceFile(const clang::LangOptions& LO,
                       const clang::Preprocessor* PP) override;
  void EndSourceFile() override;
  void clear() override;
  void HandleDiagnostic(clang::DiagnosticsEngine::Level Level,
                        const clang::Diagnostic& Info) override;
  /// What is reported again was counted when it was reported first.
  [[nodiscard]] bool IncludeInDiagnosticCounts() const override {
    return !Replaying;
  }

  /// Hand the chained consumer back to \p Diag, with the ownership that the
  /// engine had of it.
  void restoreChained(clang::DiagnosticsEngine& Diag) {
    if (Owned)
      Diag.setClient(Owned.release(), /*ShouldOwnClient=*/true);
    else
      Diag.setClient(Raw, /*ShouldOwnClient=*/false);
  }

  /// Forget the registration, which ends while a host's consumer still wraps
  /// this one: from then on it only forwards.
  void detach() { Registration = nullptr; }

private:
  friend class LLVMErrorCapture;
  // NOLINTNEXTLINE(cppcoreguidelines-avoid-const-or-ref-data-members)
  const clang::CompilerInstance& CI; // owns the engine, which owns this
  /// The registration whose captures take what Clang reports, or null.
  InterpreterInfo* Registration;
  std::unique_ptr<clang::DiagnosticConsumer> Owned;
  clang::DiagnosticConsumer* Raw;
  /// While the outermost capture reports again what it did not take.
  bool Replaying = false;
};

/// Collects what Clang reports while it lives, instead of printing it, and,
/// for a call that links, takes what the JIT session kept for it (see
/// Threads). Nests, as when code that a function runs calls back into
/// CppInterOp: what one does not take goes to the enclosing one, and the
/// outermost reports it as Clang would have. While one lives, of any thread,
/// the interpreter is in use (IsCapturing() in InterpreterInfo.h).
///
/// Threads: a capture is made, used and destroyed on the thread that calls
/// CppInterOp, and so are its diagnostics. Each thread has its own innermost
/// capture, so threads that use an interpreter in turn may return in any
/// order. Link errors are not of a thread: the JIT session reports them, and
/// out of process ORC runs on the threads of its task dispatcher, also after
/// the call that linked has returned. So the session gives them to no
/// capture: InstallSessionReporter() keeps them in the CaptureChain while a
/// capture of a call that links (Links) is active, and only such a capture
/// takes them, when its call fails. One that does not link, such as of
/// InstantiateTemplate, never sees them, nor takes the lock.
///
/// Exceptions: a C++ exception that code which the interpreter runs throws
/// must not leave the call, as it must not cross LLVM's or Clang's frames,
/// which are built without exceptions: this destructor would not run, and
/// the thread's innermost capture, CaptureChain::Active (and, for Links,
/// Linking) would be left stale, as would Clang's own state. The caller
/// catches them in the code that it runs.
///
/// Hidden, so that Innermost stays of this library: with default visibility
/// GCC makes it a unique global (STB_GNU_UNIQUE), which two copies of the
/// library in one process would share, also when loaded RTLD_LOCAL.
class LLVM_LIBRARY_VISIBILITY LLVMErrorCapture {
  // NOLINTNEXTLINE(cppcoreguidelines-avoid-const-or-ref-data-members)
  InterpreterInfo& II; // in use while this lives: see CaptureChain::Active
  /// The capture that this one nests in on this thread, of any interpreter.
  LLVMErrorCapture* Prev = Innermost;
  /// Whether this is of a call that links.
  bool Linking;
  std::vector<CapturedDiagnostic> Diags;
  friend class CaptureConsumer;
  /// The innermost active capture of this thread, of any interpreter. Each
  /// thread has its own: the captures of a thread end in the reverse order of
  /// their start, which is not so for the captures of two threads that use
  /// one interpreter in turn, as when one waits in code that the interpreter
  /// runs and another calls in meanwhile. Stale if an exception leaves a
  /// call, which is not supported (see above). In the header, so that the
  /// constructor and destructor of a capture are inline: most calls capture
  /// nothing, and out of line a call to each cost about 40 instructions
  /// (callgrind, Release, measured when they were made inline).
  static inline thread_local LLVMErrorCapture* Innermost = nullptr;
  /// The scan of a non-empty Diags; hasErrorDiags() inlines the empty test.
  [[nodiscard]] bool hasErrorDiagsSlow() const;
  /// Whether the session kept a missing symbol while a call that links is
  /// active: of this call, or of another one that links (see take()).
  [[nodiscard]] bool hasPendingLinkErrors() const;
  /// The rest of the constructor of a capture of a call that links.
  void startLinking();
  /// The rest of the destructor, when there is something to hand on, or the
  /// call links.
  void finish();

public:
  /// Of a call that only compiles, or also links, such as by running code or
  /// by looking a symbol up in the JIT.
  enum Kind : std::uint8_t { Compiles, Links };

  explicit LLVMErrorCapture(InterpreterInfo& Info, Kind K = Compiles)
      : II(Info), Linking(K == Links) {
    Innermost = this;
    II.Captures->Active.fetch_add(1, std::memory_order_relaxed);
    if (Linking)
      startLinking();
  }
  ~LLVMErrorCapture() {
    Innermost = Prev;
    if (Linking || !Diags.empty())
      finish();
    // Last, as finish() still uses II: another thread's DeleteInterpreter
    // sees the count drop (acquire) only after it.
    II.Captures->Active.fetch_sub(1, std::memory_order_release);
  }
  LLVMErrorCapture(const LLVMErrorCapture&) = delete;
  LLVMErrorCapture& operator=(const LLVMErrorCapture&) = delete;
  LLVMErrorCapture(LLVMErrorCapture&&) = delete;
  LLVMErrorCapture& operator=(LLVMErrorCapture&&) = delete;

  /// The innermost of \p C and the captures it nests in that is of \p Info,
  /// or null.
  static LLVMErrorCapture* of(LLVMErrorCapture* C, const InterpreterInfo& Info);

  /// Whether Clang reported an error. Inline: most calls capture nothing.
  [[nodiscard]] bool hasErrorDiags() const {
    return !Diags.empty() && hasErrorDiagsSlow();
  }
  /// Whether Clang reported an error, or, for a capture of Links, the session
  /// reported a symbol that is missing while a call that links is active.
  /// Inline, as hasErrorDiags().
  [[nodiscard]] bool hasErrors() const {
    return hasErrorDiags() || (Linking && hasPendingLinkErrors());
  }
  /// Forgets the errors of Clang and their notes, keeping the warnings and
  /// theirs: the errors follow from an error that the call returns already,
  /// and are not printed.
  void dropErrors();
  /// Forgets what Clang reported to this capture, which then is not reported
  /// either: for a call whose own error, or a success that makes it moot,
  /// says more. What the session kept while a call that links is active
  /// stays: it may be of another call, nested in this one or of another
  /// thread, and the last capture of Links to end prints it (finish()).
  void drop() { Diags.clear(); }
  /// The interpreter whose diagnostics are captured.
  [[nodiscard]] InterpreterInfo& info() const { return II; }
  /// What went wrong, or success, for a capture of Links. \p E is what the
  /// call returned. What Clang reported at error level comes first: code that
  /// does not compile links nothing. Then, if \p E is a link failure, one
  /// link error, from \p E and from what the session reported while this
  /// lived; a duplicate definition comes before what is missing, which is
  /// printed. Otherwise \p E, as toError() makes it. What the session
  /// reported and the call does not return is not known to be of this call:
  /// a failure prints it, and a success leaves it to be printed.
  Error take(llvm::Error E);
  /// What Clang reported at error level, as a CompileError, or success: for
  /// a capture of a call that only compiles, such as one that completes a
  /// class.
  Error takeCompileError();
  /// What went wrong in instantiating \p Specialization, or the arguments of
  /// a template if it is null. A function becomes invalid, as Clang reports
  /// a failure once: later calls see it.
  Error takeInstantiationError(DeclRef Specialization);
};

/// Success, or a SystemError with what \p E logs.
Error toError(llvm::Error E);

/// A new error with the payload of the InstantiationError \p Kept, which it
/// holds: the function that returns it records itself as its producer.
Error RenewInstantiationError(const Error& Kept);

/// A CompileError without diagnostics, for code whose diagnostics were
/// suppressed.
Error MakeCompileError();

/// A SystemError that says \p Msg; as toError() of a StringError, without
/// making one to log it.
Error MakeSystemError(std::string Msg);

/// Puts a CaptureConsumer for \p II in front of the consumer of \p CI.
CaptureConsumer* InstallCaptureConsumer(const clang::CompilerInstance& CI,
                                        InterpreterInfo& II);

/// Has the JIT session of the interpreter of \p II keep the symbols that it
/// misses in II.Captures while a capture of Links is active, and print them
/// otherwise, and print the rest, as ORC does. Out of process, ORC calls it on
/// the threads of its task dispatcher, so it takes the lock of II.Captures,
/// which it shares. Installed once, at registration: ORC's
/// ExecutionSession::setErrorReporter is not synchronized with the threads that
/// call the reporter, and the inputs that creation runs before it have linked
/// and completed, so none is in flight.
///
/// A symbol that a link misses is reported before the link fails, and so
/// before the call that waits for it returns (ORC's JITLinkCtx::notifyFailed
/// in LinkGraphLinkingLayer.cpp reports, then fails the materialization): the
/// call takes it. Out of process, one reported later, such as for a second
/// graph of the same input, is printed after the call returns, or taken by a
/// later call that fails to link while it is reported. A call that links and
/// nests in or overlaps another, such as in code that the other runs or in
/// another thread's turn, prints what is kept when it starts, and may take
/// what the session reports while it runs: in process, if it nests, that is
/// of the inner call, as the outer one has linked what it runs. It prints on
/// ORC's thread, as ORC's own reporter does, each error with one fwrite to
/// stderr, which does not interleave with what other threads print there with
/// stdio.
void InstallSessionReporter(InterpreterInfo& II);

/// Why no candidate of \p Set is the best function for the call: \p R is
/// what overload resolution returned, and \p Best its best candidate, of the
/// registered interpreter \p I. Its text reads the declarations of \p I
/// while that registration lasts; after DeleteInterpreter it says so.
Error MakeOverloadError(clang::Sema& S, clang::OverloadCandidateSet& Set,
                        clang::OverloadingResult R,
                        clang::OverloadCandidateSet::iterator Best,
                        const compat::Interpreter* I);

/// Why \p Template cannot be instantiated with explicit arguments only. As
/// MakeOverloadError for \p I.
Error MakeDeductionError(clang::Sema& S, clang::TemplateDeductionResult R,
                         clang::sema::TemplateDeductionInfo& Info,
                         clang::FunctionTemplateDecl* Template,
                         const compat::Interpreter* I);

} // namespace Cpp

#endif // CPPINTEROP_LIB_ERRORIMPL_H

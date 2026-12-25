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

#include "CppInterOp/CppInterOpTypes.h"
#include "CppInterOp/Error.h"

#include "clang/AST/DeclTemplate.h"
#include "clang/Basic/Diagnostic.h"
#include "clang/Sema/Overload.h"
#include "clang/Sema/Sema.h"
#include "clang/Sema/TemplateDeduction.h"

#include "llvm/Support/Error.h"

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

struct InterpreterInfo; // defined in InterpreterInfo.h

/// What the JIT could not link.
struct StoredLinkError {
  LinkError::Reason Why;
  std::vector<std::string> Symbols;
};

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

/// The interpreter's DiagnosticConsumer, which the DiagnosticsEngine owns, so
/// that it lives as long as the interpreter at one address. While a capture
/// is active it stores what Clang reports there; otherwise it forwards to the
/// consumer that was installed before it.
class CaptureConsumer : public clang::DiagnosticConsumer {
public:
  CaptureConsumer(const clang::CompilerInstance& CI,
                  std::unique_ptr<clang::DiagnosticConsumer> Owned,
                  clang::DiagnosticConsumer* Raw)
      : CI(CI), Owned(std::move(Owned)), Raw(Raw) {}

  void BeginSourceFile(const clang::LangOptions& LO,
                       const clang::Preprocessor* PP) override;
  void EndSourceFile() override;
  void HandleDiagnostic(clang::DiagnosticsEngine::Level Level,
                        const clang::Diagnostic& Info) override;
  /// What is reported again was counted when it was reported first.
  [[nodiscard]] bool IncludeInDiagnosticCounts() const override {
    return !Replaying;
  }

private:
  friend class LLVMErrorCapture;
  friend void InstallSessionReporter(compat::Interpreter& I,
                                     CaptureConsumer& C);
  // NOLINTNEXTLINE(cppcoreguidelines-avoid-const-or-ref-data-members)
  const clang::CompilerInstance& CI; // owns the engine, which owns this
  std::unique_ptr<clang::DiagnosticConsumer> Owned;
  clang::DiagnosticConsumer* Raw;
  /// The innermost capture, or null.
  LLVMErrorCapture* Active = nullptr;
  /// While the outermost capture reports again what it did not take.
  bool Replaying = false;
};

/// Collects what Clang and the JIT report while it lives, instead of printing
/// it. Nests, as when code that a function runs calls back into CppInterOp:
/// what one does not take goes to the enclosing one, and the outermost
/// reports it as Clang would have.
class LLVMErrorCapture {
  CaptureConsumer& Consumer;
  LLVMErrorCapture* Prev;
  std::vector<CapturedDiagnostic> Diags;
  std::vector<StoredLinkError> Links;
  friend class CaptureConsumer;

public:
  explicit LLVMErrorCapture(InterpreterInfo* II);
  ~LLVMErrorCapture();
  LLVMErrorCapture(const LLVMErrorCapture&) = delete;
  LLVMErrorCapture& operator=(const LLVMErrorCapture&) = delete;
  LLVMErrorCapture(LLVMErrorCapture&&) = delete;
  LLVMErrorCapture& operator=(LLVMErrorCapture&&) = delete;

  void addLinkError(StoredLinkError L);

  [[nodiscard]] bool hasErrors() const;
  /// What went wrong, or success. \p E is what the failed call returned. A
  /// link error, of which there is one per call, or what Clang reported at
  /// error level is returned, and \p E is dropped; otherwise \p E, as
  /// toError() makes it.
  Error take(llvm::Error E);
  /// What went wrong in instantiating \p Specialization, or the arguments of
  /// a template if it is null. A function becomes invalid, as Clang reports
  /// a failure once: later calls see it.
  Error takeInstantiationError(DeclRef Specialization);
};

/// Success, or a SystemError with what \p E logs.
Error toError(llvm::Error E);

/// Puts a CaptureConsumer in front of the consumer of \p CI.
CaptureConsumer* InstallCaptureConsumer(const clang::CompilerInstance& CI);

/// Has the JIT session of \p I give the symbols it misses to the active
/// capture of \p C, and print the rest as ORC does. Assumes one thread, as
/// the captures do. ResetSessionReporter() (InterpreterInfo.h) removes it.
void InstallSessionReporter(compat::Interpreter& I, CaptureConsumer& C);

/// Why no candidate of \p Set is the best function for the call: \p R is
/// what overload resolution returned, and \p Best its best candidate. Its
/// text reads the declarations of \p I, which must still exist then.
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

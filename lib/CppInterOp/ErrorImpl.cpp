//===- ErrorImpl.cpp - The implementation of Error.h ------------*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "ErrorImpl.h"

#include "Compatibility.h"
#include "InterpreterInfo.h"
#include "Unwrap.h"

#include "CppInterOp/CppInterOpTypes.h"
#include "CppInterOp/Error.h"

#include "clang/AST/Decl.h"
#include "clang/AST/DeclBase.h"
#include "clang/AST/DeclCXX.h"
#include "clang/AST/DeclTemplate.h"
#include "clang/AST/PrettyPrinter.h"
#include "clang/AST/TemplateBase.h"
#include "clang/AST/Type.h"
#include "clang/Basic/Diagnostic.h"
#include "clang/Basic/DiagnosticOptions.h"
#include "clang/Basic/LLVM.h"
#include "clang/Basic/LangOptions.h"
#include "clang/Basic/PartialDiagnostic.h"
#include "clang/Basic/SourceLocation.h"
#include "clang/Basic/TargetInfo.h"
#include "clang/Basic/Version.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/TextDiagnostic.h"
#include "clang/Sema/Overload.h"
#include "clang/Sema/Sema.h"
#include "clang/Sema/TemplateDeduction.h"

#include "llvm/ADT/ArrayRef.h"
#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/Demangle/Demangle.h"
#include "llvm/ExecutionEngine/Orc/Core.h"
#include "llvm/ExecutionEngine/Orc/LLJIT.h"
#include "llvm/ExecutionEngine/Orc/Shared/OrcError.h"
#include "llvm/Support/Allocator.h"
#include "llvm/Support/AllocatorBase.h"
#include "llvm/Support/Casting.h"
#include "llvm/Support/Compiler.h"
#include "llvm/Support/Error.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/raw_ostream.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

using namespace clang;

namespace Cpp {

// The text of each kind of error with a payload, which Error::make below finds.

static std::string RenderAll(ListView<Diagnostic> Diagnostics) {
  std::string Msg;
  for (const Diagnostic* D : Diagnostics)
    Msg += D->Rendered;
  if (!Msg.empty() && Msg.back() == '\n')
    Msg.pop_back();
  return Msg;
}

static std::string describe(const CompileError& E) {
  std::string Msg = RenderAll(E.Diagnostics);
  // LLVMErrorCapture::take() makes a CompileError only with an error.
  if (Msg.empty())
    return "the code does not compile"; // LCOV_EXCL_LINE
  return Msg;
}

static std::string describe(const SystemError& E) { return E.Message; }

static std::string describe(const InstantiationError& E) {
  std::string Msg = RenderAll(E.Diagnostics);
  if (Msg.empty())
    return "the template does not instantiate";
  return Msg;
}

static std::string describe(const LinkError& E) {
  std::string Msg =
      E.Why == LinkError::Duplicate ? "duplicate symbol" : "undefined symbol";
  const char* Sep = ": ";
  for (const char* const* S : E.Symbols) {
    Msg += Sep + llvm::demangle(*S);
    Sep = ", ";
  }
  return Msg;
}

static void Print(llvm::raw_ostream& OS, const TemplateArgInfo& A,
                  const clang::PrintingPolicy& Policy) {
  if (A.m_IntegralValue)
    OS << A.m_IntegralValue;
  else if (A.m_Type)
    OS << clang::QualType::getFromOpaquePtr(A.m_Type).getAsString(Policy);
  else
    OS << "?";
}

static void Print(llvm::raw_ostream& OS, const DeductionError& D,
                  const clang::PrintingPolicy& Policy) {
  std::string Param = D.ParamName;
  if (Param.empty() && D.ParamIndex != DeductionError::NoIndex)
    Param = "template parameter " + std::to_string(D.ParamIndex + 1);
  // " T", or nothing when the parameter is not known.
  const std::string For = Param.empty() ? "" : " " + Param;
  const bool HasArgs = D.First.m_Type && D.Second.m_Type;
  switch (D.Why) {
  case DeductionError::Incomplete:
    OS << "cannot deduce" << For;
    break;
  case DeductionError::Conflicting:
    OS << "conflicting deductions" << (Param.empty() ? "" : " for") << For;
    break;
  case DeductionError::Mismatch:
    OS << "argument does not match";
    break;
  case DeductionError::InvalidExplicitArg:
    OS << "invalid template argument" << (Param.empty() ? "" : " for") << For;
    break;
  case DeductionError::Substitution:
    OS << "substitution failed";
    break;
  case DeductionError::Constraint:
    OS << "constraints not satisfied";
    break;
  case DeductionError::Other:
    OS << "template argument deduction failed";
    break;
  }
  if (HasArgs) {
    OS << ": '";
    Print(OS, D.First, Policy);
    OS << "' vs. '";
    Print(OS, D.Second, Policy);
    OS << "'";
  }
  if (!D.Deduced.empty()) {
    OS << " with <";
    llvm::interleaveComma(D.Deduced, OS, [&](const TemplateArgInfo* A) {
      Print(OS, *A, Policy);
    });
    OS << ">";
  }
  if (*D.Detail)
    OS << ": " << D.Detail;
}

static void Print(llvm::raw_ostream& OS, const OverloadError::Candidate& C,
                  const clang::PrintingPolicy& Policy) {
  const clang::Decl* D = unwrap<clang::Decl>(C.Func);
  if (const auto* USD = llvm::dyn_cast<clang::UsingShadowDecl>(D))
    D = USD->getTargetDecl();
  const clang::FunctionDecl* FD = D->getAsFunction();
  if (!FD) {
    OS << "?";
    return;
  }
  FD->getNameForDiagnostic(OS, Policy, /*Qualified=*/true);
  OS << "(";
  llvm::interleaveComma(FD->parameters(), OS, [&](const auto* P) {
    OS << P->getType().getAsString(Policy);
  });
  if (!FD->isVariadic())
    OS << ")";
  else
    OS << (FD->param_empty() ? "...)" : ", ...)");

  switch (C.Why) {
  case OverloadError::Candidate::Viable:
    break;
  case OverloadError::Candidate::TooFewArgs:
    OS << ": too few arguments";
    break;
  case OverloadError::Candidate::TooManyArgs:
    OS << ": too many arguments";
    break;
  case OverloadError::Candidate::NoConversion:
    OS << ": no conversion from '"
       << clang::QualType::getFromOpaquePtr(C.From.data).getAsString(Policy)
       << "' to '"
       << clang::QualType::getFromOpaquePtr(C.To.data).getAsString(Policy)
       << "'";
    break;
  case OverloadError::Candidate::Deduction:
    if (const DeductionError* D = C.Deduced.at(0)) {
      OS << ": ";
      Print(OS, *D, Policy);
    }
    break;
  case OverloadError::Candidate::Constraint:
    OS << ": constraints not satisfied";
    break;
  case OverloadError::Candidate::Other:
    OS << ": not viable";
    break;
  }
}

static clang::PrintingPolicy GetPolicy() {
  clang::LangOptions LO;
  // Without them bool would print as _Bool and nullptr_t as its C name.
  LO.CPlusPlus = LO.CPlusPlus11 = LO.Bool = true;
  return clang::PrintingPolicy(LO);
}

namespace {
/// What an error made from Sema owns: the storage of its payload, and the
/// interpreter whose declarations and types the payload refers to.
struct SemaErrorOwner {
  // Nothing in it needs a destructor. Small slabs, because an error that a
  // client keeps has few and short entries.
  llvm::BumpPtrAllocatorImpl<llvm::MallocAllocator, 512, 512> Arena;
  const compat::Interpreter* Interp;
  // The registration of Interp: a new interpreter at its address after
  // DeleteInterpreter is another one.
  uint64_t Serial;
};
} // namespace

/// The text reads the AST, which goes with the interpreter: without it, also
/// when a new interpreter is at the address of the deleted one, a text that
/// says so.
static const char* const DeletedInterpreter =
    "the interpreter of this error was deleted";

static std::string describe(const DeductionError& E, const SemaErrorOwner& O) {
  if (!IsSameRegistration(O.Interp, O.Serial))
    return DeletedInterpreter;
  std::string Msg;
  llvm::raw_string_ostream OS(Msg);
  Print(OS, E, GetPolicy());
  return Msg;
}

static std::string describe(const OverloadError& E, const SemaErrorOwner& O) {
  if (!IsSameRegistration(O.Interp, O.Serial))
    return DeletedInterpreter;
  std::string Msg;
  llvm::raw_string_ostream OS(Msg);
  switch (E.Why) {
  case OverloadError::NoViable:
    OS << "no matching function";
    break;
  case OverloadError::Ambiguous:
    OS << "ambiguous call";
    break;
  case OverloadError::Deleted:
    OS << "call to a deleted function";
    break;
  }
  const clang::PrintingPolicy Policy = GetPolicy();
  for (const OverloadError::Candidate* C : E.Candidates) {
    OS << "\n  ";
    Print(OS, *C, Policy);
  }
  return Msg;
}

// What Clang reports and the JIT returns.

static DiagnosticSeverity MapClangSeverity(clang::DiagnosticsEngine::Level L) {
  switch (L) {
  case clang::DiagnosticsEngine::Ignored:
  case clang::DiagnosticsEngine::Note:
  case clang::DiagnosticsEngine::Remark:
    return DiagnosticSeverity::Note;
  case clang::DiagnosticsEngine::Warning:
    return DiagnosticSeverity::Warning;
  case clang::DiagnosticsEngine::Error:
    return DiagnosticSeverity::Error;
  case clang::DiagnosticsEngine::Fatal:
    return DiagnosticSeverity::Fatal;
  }
  llvm_unreachable("a Level without a case"); // LCOV_EXCL_LINE
}

namespace {
/// A raw_string_ostream whose writes go through a buffer on the stack, which
/// it flushes into the string: unbuffered, as raw_string_ostream is, each
/// write appends to the string, and a buffer that SetBuffered() makes is
/// allocated for each stream.
class StackBufferedStringStream : public llvm::raw_string_ostream {
  std::array<char, 512> Buffer;

public:
  explicit StackBufferedStringStream(std::string& S) : raw_string_ostream(S) {
    SetBuffer(Buffer.data(), Buffer.size());
  }
  StackBufferedStringStream(const StackBufferedStringStream&) = delete;
  StackBufferedStringStream&
  operator=(const StackBufferedStringStream&) = delete;
  StackBufferedStringStream(StackBufferedStringStream&&) = delete;
  StackBufferedStringStream& operator=(StackBufferedStringStream&&) = delete;
  ~StackBufferedStringStream() override { flush(); }
};
} // namespace

static DiagnosticText Render(const clang::StoredDiagnostic& D,
                             const clang::CompilerInstance& CI) {
  DiagnosticText T;
  T.Message = D.getMessage().str();
  T.Sev = MapClangSeverity(D.getLevel());
  const clang::FullSourceLoc& Loc = D.getLocation();
  if (Loc.isValid()) {
    clang::PresumedLoc PLoc = Loc.getPresumedLoc();
    if (PLoc.isValid()) {
      if (const char* F = PLoc.getFilename())
        T.File = F;
      T.Line = PLoc.getLine();
      T.Column = PLoc.getColumn();
    }
  }
  // The printer writes a few characters at a time: through a buffer on the
  // stack, not into a string that grows with each write.
  StackBufferedStringStream OS(T.Rendered);
  // The text of an error is not for a terminal.
  clang::DiagnosticOptions Opts = CI.getDiagnostics().getDiagnosticOptions();
#if CLANG_VERSION_MAJOR >= 23
  Opts.setShowColors(clang::ShowColorsKind::Off);
#else
  Opts.ShowColors = false;
#endif
  clang::TextDiagnostic Printer(OS, CI.getLangOpts(), Opts);
  Printer.emitDiagnostic(Loc, D.getLevel(), D.getMessage(), D.getRanges(),
                         D.getFixIts());
  OS.flush();
  return T;
}

namespace {
// What the payload points to. The pointers are taken after the last insertion;
// later the vectors are only moved, which keeps their buffers, so the strings
// do not move either.
struct DiagnosticOwner {
  std::vector<DiagnosticText> Stored;
  std::vector<Diagnostic> Diags;

  explicit DiagnosticOwner(std::vector<CapturedDiagnostic>& From) {
    Stored.reserve(From.size());
    for (CapturedDiagnostic& D : From)
      Stored.push_back(std::move(D.Text));
    From.clear();
    Diags.reserve(Stored.size());
    for (const DiagnosticText& D : Stored)
      Diags.push_back({D.Sev, D.Line, D.Column, D.File.c_str(),
                       D.Message.c_str(), D.Rendered.c_str()});
  }
  [[nodiscard]] ListView<Diagnostic> view() const {
    return ListView<Diagnostic>::of(Diags.data(), Diags.size());
  }
};
} // namespace

static Error MakeLinkError(StoredLinkError L);

// Emscripten's JIT reports a link failure as a SystemError (see LinkError).
#ifndef __EMSCRIPTEN__
/// Adds \p L to \p Into, where one link error has the symbols of each reason,
/// once.
static void mergeLinkError(std::vector<StoredLinkError>& Into,
                           StoredLinkError L) {
  for (StoredLinkError& Other : Into)
    if (Other.Why == L.Why) {
      for (std::string& S : L.Symbols)
        if (llvm::find(Other.Symbols, S) == Other.Symbols.end())
          Other.Symbols.push_back(std::move(S));
      return;
    }
  Into.push_back(std::move(L));
}

/// \p Names as written, without the user-label prefix of the target, such as
/// the _ of Mach-O, once: as the JIT gives them.
static StoredLinkError linkError(LinkError::Reason Why,
                                 std::vector<std::string> Names,
                                 llvm::StringRef Prefix) {
  if (!Prefix.empty())
    for (std::string& S : Names)
      if (llvm::StringRef(S).starts_with(Prefix))
        S.erase(0, Prefix.size());
  return {Why, std::move(Names)};
}

static StoredLinkError undefinedSymbols(const llvm::orc::SymbolsNotFound& N,
                                        llvm::StringRef Prefix) {
  std::vector<std::string> Names;
  for (const auto& S : N.getSymbols())
    Names.push_back((*S).str());
  return linkError(LinkError::Undefined, std::move(Names), Prefix);
}
#endif

/// Prints what no call takes, as the JIT session would. Each line with one
/// fwrite, which locks stderr: the lines of two threads do not interleave.
static void printLinkErrors(std::vector<StoredLinkError>& Links) {
  for (StoredLinkError& L : Links) {
    const std::string Line =
        "JIT session error: " + MakeLinkError(std::move(L)).message() + "\n";
    std::fwrite(Line.data(), 1, Line.size(), stderr);
  }
}

/// Prints the messages of what failed to materialize that no call takes, as
/// printLinkErrors() does.
static void printUnmaterialized(const std::vector<std::string>& Messages) {
  for (const std::string& Msg : Messages) {
    const std::string Line = "JIT session error: " + Msg + "\n";
    std::fwrite(Line.data(), 1, Line.size(), stderr);
  }
}

LLVMErrorCapture* LLVMErrorCapture::of(LLVMErrorCapture* C,
                                       const InterpreterInfo& Info) {
  // Mostly the first: a capture nests in one of another interpreter only if
  // code that an interpreter runs calls into another.
  while (C && &C->II != &Info)
    C = C->Prev;
  return C;
}

/// Prints what \p Chain keeps, not known to be of the call that takes \p Lock:
/// moved out under the lock, printed after it. Out of line, as mostly nothing
/// is kept: the common path of a capture of Links makes no vectors.
LLVM_ATTRIBUTE_NOINLINE static void
printKept(CaptureChain& Chain, std::unique_lock<CaptureChain::SpinLock>& Lock) {
  std::vector<StoredLinkError> Links;
  std::vector<std::string> Materializations;
  Links.swap(Chain.Pending);
  Materializations.swap(Chain.Unmaterialized);
  Lock.unlock();
  printLinkErrors(Links);
  printUnmaterialized(Materializations);
}

void LLVMErrorCapture::startLinking() {
  CaptureChain& Chain = *II.Captures;
  std::unique_lock<CaptureChain::SpinLock> Lock(Chain.Guard);
  // Something is kept only while a call that links runs, so only if this
  // one nests in or overlaps such a call (in another thread's turn).
  // Reported before this call began, so not of this call, and the other
  // call can no longer tell its own from this call's.
  if (Chain.Linking++ != 0 && Chain.keepsAny())
    printKept(Chain, Lock);
}

CaptureConsumer::~CaptureConsumer() {
  // The captures replay through the engine's client while this lives.
  if (Registration)
    Registration->Consumer = nullptr;
}

void LLVMErrorCapture::finish() {
  if (Diags.empty()) {
    // Nothing to hand on.
  } else if (LLVMErrorCapture* Enclosing = of(Prev, II)) {
    // What was not taken, such as the warnings of code that compiles, goes to
    // the enclosing capture of this interpreter; the outermost one reports it
    // as Clang would have.
    std::move(Diags.begin(), Diags.end(), std::back_inserter(Enclosing->Diags));
  } else if (CaptureConsumer* Consumer = II.Consumer) {
    // Null if a host replaced the consumer, which freed it: what this took
    // goes nowhere then.
    clang::DiagnosticsEngine& Engine = Consumer->CI.getDiagnostics();
    Consumer->Replaying = true;
    for (const CapturedDiagnostic& D : Diags)
      Engine.Report(D.Stored);
    Consumer->Replaying = false;
  }
  // Last: what the session kept is printed after what Clang reported.
  if (Linking) {
    CaptureChain& Chain = *II.Captures;
    std::unique_lock<CaptureChain::SpinLock> Lock(Chain.Guard);
    // An enclosing call that links may still take them. Mostly there are
    // none.
    if (--Chain.Linking == 0 && Chain.keepsAny())
      printKept(Chain, Lock);
  }
}

bool LLVMErrorCapture::hasErrorDiagsSlow() const {
  return llvm::any_of(Diags, [](const CapturedDiagnostic& D) {
    return D.Stored.getLevel() >= clang::DiagnosticsEngine::Error;
  });
}

bool LLVMErrorCapture::hasPendingLinkErrors() const {
  const std::scoped_lock<CaptureChain::SpinLock> Lock(II.Captures->Guard);
  return !II.Captures->Pending.empty();
}

void LLVMErrorCapture::dropErrors() {
  // An error with the notes that follow it, which belong to it: in order.
  bool OfError = false;
  auto Kept = Diags.begin();
  for (CapturedDiagnostic& D : Diags) {
    const clang::DiagnosticsEngine::Level L = D.Stored.getLevel();
    if (L != clang::DiagnosticsEngine::Note)
      OfError = L >= clang::DiagnosticsEngine::Error;
    if (OfError)
      continue;
    if (&*Kept != &D)
      *Kept = std::move(D);
    ++Kept;
  }
  Diags.erase(Kept, Diags.end());
}

Error LLVMErrorCapture::takeInstantiationError(DeclRef Specialization) {
  // Clang leaves a function whose body recovered from an error valid; a class
  // whose definition failed is invalid already, and a complete one must not
  // become so.
  if (auto* FD = llvm::dyn_cast_or_null<clang::FunctionDecl>(
          unwrap<clang::Decl>(Specialization)))
    FD->setInvalidDecl();
  DiagnosticOwner O(Diags);
  const InstantiationError E{Specialization, O.view()};
  return Error::make(E, std::move(O));
}

static Error MakeLinkError(StoredLinkError L) {
  struct Owner {
    std::vector<std::string> Symbols;
    std::vector<const char*> Refs;
  } O{std::move(L.Symbols), {}};
  for (const std::string& S : O.Symbols)
    O.Refs.push_back(S.c_str());
  const LinkError E{L.Why,
                    ListView<const char*>::of(O.Refs.data(), O.Refs.size())};
  return Error::make(E, std::move(O));
}

Error LLVMErrorCapture::takeCompileError() {
  if (!hasErrorDiags())
    return Error::success();
  DiagnosticOwner O(Diags);
  const CompileError C{O.view()};
  return Error::make(C, std::move(O));
}

Error LLVMErrorCapture::take(llvm::Error E) {
  assert(Linking && "only a call that links takes link errors");
  // A success leaves what the session reported, which may be of another call
  // (see InstallSessionReporter()), to be printed.
  std::vector<StoredLinkError> Reported;
  if (E) {
    const std::scoped_lock<CaptureChain::SpinLock> Lock(II.Captures->Guard);
    Reported.swap(II.Captures->Pending);
  }
  if (hasErrorDiags()) {
    // Code that does not compile links nothing: what the session reported is
    // of another call.
    llvm::consumeError(std::move(E));
    printLinkErrors(Reported);
    DiagnosticOwner O(Diags);
    const CompileError C{O.view()};
    return Error::make(C, std::move(O));
  }
  bool FailedToLink = false;
#ifndef __EMSCRIPTEN__
  // The session reports what is missing. What is defined twice is only in E.
  const llvm::StringRef Prefix =
      II.Interpreter->getCI()->getTarget().getUserLabelPrefix();
  E = llvm::handleErrors(
      std::move(E),
      [&](const llvm::orc::DuplicateDefinition& D) {
        FailedToLink = true;
        mergeLinkError(Reported, linkError(LinkError::Duplicate,
                                           {D.getSymbolName()}, Prefix));
      },
      // A lookup returns what it did not find.
      [&](const llvm::orc::SymbolsNotFound& N) {
        FailedToLink = true;
        mergeLinkError(Reported, undefinedSymbols(N, Prefix));
      },
      // Why is what the session reported.
      [&](std::unique_ptr<llvm::orc::FailedToMaterialize> F) {
        FailedToLink = true;
        return llvm::Error(std::move(F));
      },
      // Also when the executor linked: out of process, ORC's runtime runs
      // the initializers of the input, and so links it, in the executor's
      // dlupdate, which returns only that it failed
      // (ORCPlatformSupport::initialize in LLJIT.cpp).
      [&](std::unique_ptr<llvm::StringError> S) {
        // Not FailedToLink = ...: E may join this with a failed link.
        if (S->getMessage() == "dlupdate failed")
          FailedToLink = true;
        return llvm::Error(std::move(S));
      });
#endif
  if (!FailedToLink || Reported.empty()) {
    // Failed for another reason, such as an error of the executor: what the
    // session reported is not known to be of this call.
    printLinkErrors(Reported);
    return toError(std::move(E));
  }
  llvm::consumeError(std::move(E));
  // One error: a duplicate definition is why the link failed. What is then
  // missing follows from it, and is printed.
  auto L = llvm::find_if(Reported, [](const StoredLinkError& Link) {
    return Link.Why == LinkError::Duplicate;
  });
  if (L == Reported.end())
    L = Reported.begin();
  StoredLinkError Own = std::move(*L);
  Reported.erase(L);
  printLinkErrors(Reported);
  {
    // What failed to materialize follows from it: for want of a missing
    // symbol, or as the module of a duplicate definition does not link.
    const std::scoped_lock<CaptureChain::SpinLock> Lock(II.Captures->Guard);
    II.Captures->Unmaterialized.clear();
  }
  // The warnings of the code that compiled stay, to be reported.
  return MakeLinkError(std::move(Own));
}

Error MakeCompileError() { return Error::make(CompileError{{}}); }

Error toError(llvm::Error E) {
  if (!E)
    return Error::success();
  return MakeSystemError(llvm::toString(std::move(E)));
}

Error MakeSystemError(std::string Msg) {
  auto Owned = std::make_unique<std::string>(std::move(Msg));
  const SystemError F{Owned->c_str()};
  return Error::make(F, std::move(Owned));
}

Error RenewInstantiationError(const Error& Kept) {
  const auto* Payload = Kept.getAs<InstantiationError>();
  assert(Payload && "only an InstantiationError is kept");
  return Error::make(*Payload, Kept);
}

// LCOV_EXCL_START -- installed once the interpreter has begun its one source
// file; forwards for a host that begins another.
void CaptureConsumer::BeginSourceFile(const clang::LangOptions& LO,
                                      const clang::Preprocessor* PP) {
  if (Raw)
    Raw->BeginSourceFile(LO, PP);
}
// LCOV_EXCL_STOP

void CaptureConsumer::EndSourceFile() {
  if (Raw)
    Raw->EndSourceFile();
}

void CaptureConsumer::clear() {
  clang::DiagnosticConsumer::clear();
  if (Raw)
    Raw->clear();
}

void CaptureConsumer::HandleDiagnostic(clang::DiagnosticsEngine::Level Level,
                                       const clang::Diagnostic& Info) {
  if (Replaying) {
    if (Raw)
      Raw->HandleDiagnostic(Level, Info);
    return;
  }
  // Count it in the consumer's own NumErrors and NumWarnings, as the
  // consumer it forwards to would, for callers that ask the consumer.
  clang::DiagnosticConsumer::HandleDiagnostic(Level, Info);
  // Clang reports on the thread that calls CppInterOp, which makes and
  // destroys the captures of that call.
  LLVMErrorCapture* Active =
      Registration
          ? LLVMErrorCapture::of(LLVMErrorCapture::Innermost, *Registration)
          : nullptr;
  if (!Active) {
    if (Raw)
      Raw->HandleDiagnostic(Level, Info);
    return;
  }
  clang::StoredDiagnostic D(Level, Info);
  DiagnosticText Text = Render(D, CI);
  Active->Diags.push_back({std::move(D), std::move(Text)});
}

CaptureConsumer* InstallCaptureConsumer(const clang::CompilerInstance& CI,
                                        InterpreterInfo& II) {
  // Chain to whatever consumer Clang already installed, so that what no
  // capture takes still goes there. takeClient transfers ownership when
  // the engine owns it (clang-REPL); cling installs its consumer with
  // ShouldOwnClient=false, so takeClient returns null there and we
  // forward through the raw pointer instead. getClient still returns
  // the original between takeClient and setClient.
  clang::DiagnosticsEngine& Diag = CI.getDiagnostics();
  std::unique_ptr<clang::DiagnosticConsumer> PrevOwned = Diag.takeClient();
  clang::DiagnosticConsumer* PrevRaw = Diag.getClient();
  auto* New = new CaptureConsumer(CI, II, std::move(PrevOwned), PrevRaw);
  Diag.setClient(New, /*ShouldOwnClient=*/true);
  return New;
}

bool IsCapturing(const InterpreterInfo& II) {
  return II.Captures->Active.load(std::memory_order_acquire) != 0;
}

void UninstallCaptureConsumer(InterpreterInfo& II) {
  // An active capture refers to II: no call into the interpreter may delete
  // it while one runs.
  assert(!IsCapturing(II) && "deleting an interpreter during a call into it");
  // Null if a host replaced it, which freed it.
  CaptureConsumer* Ours = II.Consumer;
  if (!Ours)
    return;
  clang::DiagnosticsEngine& Diag = II.Interpreter->getCI()->getDiagnostics();
  if (Diag.getClient() != Ours) {
    // A host's consumer wraps ours and may outlive II.
    Ours->detach();
    II.Consumer = nullptr;
    return;
  }
  // Frees ours, which clears II.Consumer.
  std::unique_ptr<clang::DiagnosticConsumer> Taken = Diag.takeClient();
  Ours->restoreChained(Diag);
}

void InstallSessionReporter(InterpreterInfo& II) {
#if !defined(CPPINTEROP_USE_CLING) && !defined(__EMSCRIPTEN__)
  // The error that a failed link returns has only what depends on the missing
  // symbols. The symbols themselves go to the session.
  auto& ES = compat::getExecutionEngine(*II.Interpreter)->getExecutionSession();
  // Shared, not looked up: the reporter outlives the registration if a host
  // keeps the interpreter.
  ES.setErrorReporter(
      [Chain = II.Captures,
       Prefix = std::string(
           II.Interpreter->getCI()->getTarget().getUserLabelPrefix())](
          llvm::Error E) {
        std::vector<StoredLinkError> Missing;
        std::vector<std::string> Unmaterialized;
        E = llvm::handleErrors(
            std::move(E),
            [&](const llvm::orc::SymbolsNotFound& N) {
              Missing.push_back(undefinedSymbols(N, Prefix));
            },
            // Kept until it is known whether a missing symbol is the error.
            [&](const llvm::orc::FailedToMaterialize& F) {
              Unmaterialized.push_back(F.message());
            });
        if (!Missing.empty() || !Unmaterialized.empty()) {
          const std::scoped_lock<CaptureChain::SpinLock> Lock(Chain->Guard);
          if (Chain->Linking) {
            for (StoredLinkError& L : Missing)
              mergeLinkError(Chain->Pending, std::move(L));
            Missing.clear();
            std::move(Unmaterialized.begin(), Unmaterialized.end(),
                      std::back_inserter(Chain->Unmaterialized));
            Unmaterialized.clear();
          }
        }
        // What no call may take is printed, as ORC's own reporter does.
        printLinkErrors(Missing);
        printUnmaterialized(Unmaterialized);
        if (E) {
          // The text of logAllUnhandledErrors, in one write.
          const std::string Line =
              "JIT session error: " + llvm::toString(std::move(E)) + "\n";
          std::fwrite(Line.data(), 1, Line.size(), stderr);
        }
      });
#else
  (void)II;
#endif
}

bool HasOwnSessionReporter(const compat::Interpreter& I) {
#if !defined(CPPINTEROP_USE_CLING) && !defined(__EMSCRIPTEN__)
  // The host's interpreter keeps its own, and one in -fsyntax-only mode has
  // no executor.
  return !I.isBorrowed() && !I.isInSyntaxOnlyMode();
#else
  (void)I;
  return false;
#endif
}

// What Sema records about overload resolution and deduction.

/// The serial of \p I, which the callers have registered.
static uint64_t RegisteredSerial(const compat::Interpreter* I) {
  const InterpreterInfo* II = FindInterpreterInfo(I);
  assert(II && "an error of an interpreter that is not registered");
  return II->Serial;
}

namespace {
/// Copies what Sema knows about a failed overload resolution into an error. The
/// candidate set is gone when the caller gets to see the error.
class OverloadErrorBuilder {
  // NOLINTNEXTLINE(cppcoreguidelines-avoid-const-or-ref-data-members)
  Sema& S; // lives within one call
  SemaErrorOwner Owner;

  template <typename T> T* make(T Init) {
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): the arena owns it
    return new (static_cast<void*>(Owner.Arena.Allocate<T>())) T(Init);
  }

  template <typename T> ListView<T> copy(llvm::ArrayRef<T> From) {
    T* To = Owner.Arena.Allocate<T>(From.size());
    std::uninitialized_copy(From.begin(), From.end(), To);
    return ListView<T>::of(To, From.size());
  }

  const char* copy(llvm::StringRef Str) {
    char* To = Owner.Arena.Allocate<char>(Str.size() + 1);
    *llvm::copy(Str, To) = '\0';
    return To;
  }

  TemplateArgInfo convert(const TemplateArgument* A) {
    if (A && A->getKind() == TemplateArgument::Type)
      return {A->getAsType().getAsOpaquePtr()};
    if (A && A->getKind() == TemplateArgument::Integral)
      return {A->getIntegralType().getAsOpaquePtr(),
              copy(llvm::toString(A->getAsIntegral(), /*Radix=*/10))};
    return {nullptr};
  }

  static DeductionError::Reason classify(TemplateDeductionResult R) {
    switch (R) {
    case TemplateDeductionResult::Incomplete:
    case TemplateDeductionResult::IncompletePack:
      return DeductionError::Incomplete;
    case TemplateDeductionResult::Inconsistent:
      return DeductionError::Conflicting;
    case TemplateDeductionResult::Underqualified:
    case TemplateDeductionResult::DeducedMismatch:
    case TemplateDeductionResult::DeducedMismatchNested:
    case TemplateDeductionResult::NonDeducedMismatch:
      return DeductionError::Mismatch;
    case TemplateDeductionResult::InvalidExplicitArguments:
      return DeductionError::InvalidExplicitArg;
    case TemplateDeductionResult::SubstitutionFailure:
      return DeductionError::Substitution;
    case TemplateDeductionResult::ConstraintsNotSatisfied:
      return DeductionError::Constraint;
    default:
      return DeductionError::Other;
    }
  }

  const DeductionError* convert(DeductionFailureInfo& Info, NamedDecl* Template,
                                bool HasObject) {
    DeductionError D{classify(Info.getResult()),
                     Template,
                     DeductionError::NoIndex,
                     "",
                     DeductionError::NoIndex,
                     convert(Info.getFirstArg()),
                     convert(Info.getSecondArg()),
                     {},
                     ""};
    if (TemplateParameter P = Info.getTemplateParameter()) {
      auto SetParam = [&](const auto* Param) {
        D.ParamIndex = Param->getIndex();
        D.ParamName = copy(Param->getName());
      };
      if (const auto* TTP = dyn_cast<TemplateTypeParmDecl*>(P))
        SetParam(TTP);
      else if (const auto* NTTP = dyn_cast<NonTypeTemplateParmDecl*>(P))
        SetParam(NTTP);
      else
        SetParam(cast<TemplateTemplateParmDecl*>(P));
    }
    // Clang does not count the object, which is the first of arg_types.
    if (auto Idx = Info.getCallArgIndex())
      D.ArgIndex = *Idx + HasObject;
    if (const TemplateArgumentList* Args = Info.getTemplateArgumentList()) {
      llvm::SmallVector<TemplateArgInfo, 4> Deduced;
      // The arguments follow *Args, which is not null: the analyzer also
      // takes the null branch of the cast to the TrailingObjects base.
      // NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
      for (const TemplateArgument& A : Args->asArray())
        Deduced.push_back(convert(&A));
      D.Deduced = copy<TemplateArgInfo>(Deduced);
    }
    llvm::SmallString<128> Detail;
    if (PartialDiagnosticAt* Diag = Info.getSFINAEDiagnostic())
      Diag->second.EmitToString(S.getDiagnostics(), Detail);
    // Neither a type nor an integer, such as a pack. Give at least the text,
    // after Clang's if there is one.
    const TemplateArgument* First = Info.getFirstArg();
    const TemplateArgument* Second = Info.getSecondArg();
    if (First && Second && !First->isNull() && !Second->isNull() &&
        (!D.First.m_Type || !D.Second.m_Type)) {
      llvm::raw_svector_ostream OS(Detail);
      if (!Detail.empty())
        OS << "; ";
      OS << "'";
      First->print(S.getPrintingPolicy(), OS, /*IncludeType=*/false);
      OS << "' vs. '";
      Second->print(S.getPrintingPolicy(), OS, /*IncludeType=*/false);
      OS << "'";
    }
    if (!Detail.empty())
      D.Detail = copy(Detail);
    return make(D);
  }

  OverloadError::Candidate convert(OverloadCandidate& OC) {
    using Candidate = OverloadError::Candidate;
    // Only the candidates passed in are added, never a built-in operator.
    assert(OC.Function && "a candidate without a function");
    Candidate C{Candidate::Other, OC.Function, Candidate::NoIndex,
                nullptr,          nullptr,     {}};
    if (OC.Viable) {
      C.Why = Candidate::Viable;
      return C;
    }
    // Function is the pattern here if its template could not be specialized.
    if (OC.Function->getDescribedFunctionTemplate())
      C.Func = OC.FoundDecl.getDecl();

    // NOLINTBEGIN(cppcoreguidelines-pro-type-union-access): Clang keeps what
    // went wrong in unions, which FailureKind and isBad() select.
    switch (OC.FailureKind) {
    case ovl_fail_too_few_arguments:
      C.Why = Candidate::TooFewArgs;
      break;
    case ovl_fail_too_many_arguments:
      C.Why = Candidate::TooManyArgs;
      break;
    case ovl_fail_constraints_not_satisfied:
      C.Why = Candidate::Constraint;
      break;
    case ovl_fail_bad_deduction: {
      TemplateDeductionResult R = OC.DeductionFailure.getResult();
      if (R == TemplateDeductionResult::TooFewArguments) {
        C.Why = Candidate::TooFewArgs;
      } else if (R == TemplateDeductionResult::TooManyArguments) {
        C.Why = Candidate::TooManyArgs;
      } else {
        C.Why = Candidate::Deduction;
        // The object is an argument unless the method is static; Clang 21
        // does not set IgnoreObjectArgument for a static method template.
        const auto* MD = dyn_cast<CXXMethodDecl>(OC.Function);
        const bool HasObject = MD && !MD->isStatic() &&
                               !isa<CXXConstructorDecl>(MD) &&
                               !OC.IgnoreObjectArgument;
        // The template as it was found, also through a using-declaration.
        NamedDecl* Found = OC.FoundDecl.getDecl();
        if (auto* USD = dyn_cast<UsingShadowDecl>(Found))
          Found = USD->getTargetDecl();
        const DeductionError* D =
            convert(OC.DeductionFailure, Found, HasObject);
        C.Deduced = ListView<DeductionError>::of(D, 1);
      }
      break;
    }
    case ovl_fail_bad_conversion:
      // A static method has a conversion for the object, but no argument.
      for (unsigned I = OC.IgnoreObjectArgument; I < OC.Conversions.size(); ++I)
        if (OC.Conversions[I].isInitialized() && OC.Conversions[I].isBad()) {
          C.Why = Candidate::NoConversion;
          C.ArgIndex = I - OC.IgnoreObjectArgument;
          C.From = OC.Conversions[I].Bad.getFromType().getAsOpaquePtr();
          C.To = OC.Conversions[I].Bad.getToType().getAsOpaquePtr();
          break;
        }
      break;
    default:
      break;
    }
    // NOLINTEND(cppcoreguidelines-pro-type-union-access)
    return C;
  }

public:
  OverloadErrorBuilder(Sema& S, const compat::Interpreter* I)
      : S(S), Owner{{}, I, RegisteredSerial(I)} {}

  /// Why a template cannot be instantiated with explicit arguments only.
  Cpp::Error build(TemplateDeductionResult R, sema::TemplateDeductionInfo& Info,
                   FunctionTemplateDecl* Template) {
    if (R == TemplateDeductionResult::AlreadyDiagnosed ||
        R == TemplateDeductionResult::NonDependentConversionFailure)
      R = TemplateDeductionResult::MiscellaneousDeductionFailure;
    DeductionFailureInfo Failure =
        MakeDeductionFailureInfo(S.getASTContext(), R, Info);
    const DeductionError E = *convert(Failure, Template, /*HasObject=*/false);
    Failure.Destroy();
    return Cpp::Error::make(E, std::move(Owner));
  }

  Cpp::Error build(OverloadCandidateSet& Set, OverloadingResult R,
                   OverloadCandidateSet::iterator Best) {
    llvm::SmallVector<OverloadError::Candidate, 4> Candidates;
    OverloadError::Reason Why = OverloadError::NoViable;
    if (R == OR_Deleted) {
      Why = OverloadError::Deleted;
      Candidates.push_back(convert(*Best));
    } else {
      if (R == OR_Ambiguous)
        Why = OverloadError::Ambiguous;
      for (OverloadCandidate& OC : Set)
        if (R != OR_Ambiguous || OC.Best)
          Candidates.push_back(convert(OC));
    }
    const OverloadError E{Why, copy<OverloadError::Candidate>(Candidates)};
    return Cpp::Error::make(E, std::move(Owner));
  }
};
} // namespace

Error MakeOverloadError(Sema& S, OverloadCandidateSet& Set, OverloadingResult R,
                        OverloadCandidateSet::iterator Best,
                        const compat::Interpreter* I) {
  return OverloadErrorBuilder(S, I).build(Set, R, Best);
}

Error MakeDeductionError(Sema& S, TemplateDeductionResult R,
                         sema::TemplateDeductionInfo& Info,
                         FunctionTemplateDecl* Template,
                         const compat::Interpreter* I) {
  return OverloadErrorBuilder(S, I).build(R, Info, Template);
}

} // namespace Cpp

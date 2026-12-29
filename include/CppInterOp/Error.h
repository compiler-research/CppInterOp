//===--- Error.h - What can go wrong in CppInterOp --------------*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Configures Result.h for CppInterOp: its C names start with cppinterop_
// (cppinterop_error), and its C++ templates are in the namespace
// cppinterop_result, where C++ also sees the C names. Include this header,
// never Result.h. Valid C and C++: the payloads have one definition for both,
// whose layout the C API that follows can use.
//
// It also lists what can go wrong in CppInterOp, and what each kind of error
// and each of its reasons means; Cpp::Error and Cpp::Result are Result.h's
// Error and Result over this list. The errors are classified by the
// step that failed, because that decides what an error can tell and what the
// caller can do about it. Result.h has the rules to extend the list: kinds and
// reasons only go to the end, and payloads only grow at their end.
//
// The handles and strings in a payload live as long as the error, and the
// declarations and types they refer to as long as the interpreter. message()
// is made from them on first use: ask for it while the interpreter lives, and
// before an Undo that removes them. Making it reads the interpreter, so call it
// as CppInterOp's other functions, one thread at a time.
//
//===----------------------------------------------------------------------===//

#ifndef CPPINTEROP_ERROR_H
#define CPPINTEROP_ERROR_H

/* CPPINTEROP_ENABLE_ABI_BREAKING_CHECKS, from the build of CppInterOp. */
#include "CppInterOp/Config.h" // IWYU pragma: export

/* CppInterOp defines the guard symbol, cppinterop_abi_breaking_checks_on or
   _off (ABIBreak.cpp), which a client that links it references (not with
   MSVC; see Result.h); one that loads it through Dispatch.h
   (CPPINTEROP_DISPATCH_CLIENT) has LoadDispatchAPI() look it up. Only this
   header sets RESULT_H_DEFINE_CHECKS_SYMBOL, so that a definition meant for
   another configuration never defines CppInterOp's. */
#ifdef RESULT_H_DEFINE_CHECKS_SYMBOL
#error "define CPPINTEROP_DEFINE_ABI_BREAKING_CHECKS instead"
#endif
#ifdef CPPINTEROP_DEFINE_ABI_BREAKING_CHECKS
#define RESULT_H_DEFINE_CHECKS_SYMBOL
#elif defined(CPPINTEROP_DISPATCH_CLIENT)
#define RESULT_H_NO_CHECKS_REFERENCE
#endif
#define RESULT_H_ENABLE_CHECKS CPPINTEROP_ENABLE_ABI_BREAKING_CHECKS
#define RESULT_H_PREFIX cppinterop
#define RESULT_H_NAMESPACE cppinterop_result
#include "CppInterOp/Result.h" // IWYU pragma: export

#ifdef __cplusplus
// Also where this file is included in an extern "C" block, as Result.h is;
// the headers are included in it on purpose, as in Result.h. Closed at the end
// of this file, after the payloads, which C++ sees in namespace Cpp.
extern "C++" {
#include "CppInterOp/CppInterOpTypes.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace Cpp {

using cppinterop_result::ListView;

/// No single entity for a name. Often a normal answer, which a caller asks
/// about with reason() == LookupError::NotFound. Also a library that
/// LoadLibrary does not find.
enum class LookupError : uint8_t {
  NotFound = 1, ///< nothing has the name
  Ambiguous,    ///< several entities have it, and none hides the others
  WrongKind,    ///< not what was asked for, such as a variable for a scope
  Overloaded,   ///< several declarations, such as functions; ask by name
};
/// The text of \p E; a reason that a later version added reads as unknown, with
/// its number, never as a known one.
inline std::string describe(LookupError E) {
  switch (E) {
  case LookupError::NotFound:
    return "name not found";
  case LookupError::Ambiguous:
    return "ambiguous name";
  case LookupError::WrongKind:
    return "name of another kind of entity";
  case LookupError::Overloaded:
    return "name of several declarations";
  }
  return "unknown lookup error reason (" +
         std::to_string(static_cast<unsigned>(E)) + ")";
}

/// The request makes no sense, and the caller has to change it: trying again
/// with the same arguments fails again.
enum class UsageError : uint8_t {
  InvalidArgument = 1, ///< such as a null handle, or a handle of another kind
  Unsupported,         ///< not available with this build, backend or platform
  Deleted,             ///< a deleted function
  Incomplete,          ///< a class, function or variable without a
                       ///< definition, or another incomplete type, such as
                       ///< void or an array of unknown bound
  Abstract,            ///< a class with a pure virtual function
};
/// The text of \p E; a reason that a later version added reads as unknown, with
/// its number, never as a known one.
inline std::string describe(UsageError E) {
  switch (E) {
  case UsageError::InvalidArgument:
    return "invalid argument";
  case UsageError::Unsupported:
    return "not supported";
  case UsageError::Deleted:
    return "deleted function";
  case UsageError::Incomplete:
    return "no definition";
  case UsageError::Abstract:
    return "abstract class";
  }
  return "unknown usage error reason (" +
         std::to_string(static_cast<unsigned>(E)) + ")";
}

#else
#include "CppInterOp/CppInterOpTypes.h"
#endif // __cplusplus

/* The payloads, one definition for C and C++ with the same layout. C++ spells
   them as Cpp::LinkError and so on, with the reasons as their nested enum
   Reason; C as CppInterOpLinkError, with the reasons as uint8_t, the lists as
   the list of Result.h and the handles as CppDeclRef and so on. C gets the
   struct layouts only, for the C API that follows: not the values of the
   reasons, NoIndex or the numbers of the kinds. The Why of a payload is the
   reason that reason() returns for it.
   FIXME: these could be generated from CppInterOp.td, fields and docs, which
   would remove these macros; it would also have to emit those values for C. */
#ifdef __cplusplus
#define CPPINTEROP_ERROR_H_PAYLOAD(Name) Name
#define CPPINTEROP_ERROR_H_ENUM(Type) Type
#define CPPINTEROP_ERROR_H_LIST(T) ListView<T>
#define CPPINTEROP_ERROR_H_HANDLE(H) H
#else
#define CPPINTEROP_ERROR_H_PAYLOAD(Name) CppInterOp##Name
#define CPPINTEROP_ERROR_H_ENUM(Type) uint8_t
#define CPPINTEROP_ERROR_H_LIST(T) cppinterop_error_list
#define CPPINTEROP_ERROR_H_HANDLE(H) Cpp##H
#endif

// The typedefs name the structs in C too, and the layout checks are C.
// NOLINTBEGIN(modernize-use-using,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,cppcoreguidelines-pro-type-cstyle-cast,modernize-use-nullptr)
#ifdef __cplusplus
/// How serious a Diagnostic is, as Clang ranks it.
enum class DiagnosticSeverity : uint8_t { Note, Warning, Error, Fatal };
#endif

/// What Clang reported. The strings are never null.
typedef struct CPPINTEROP_ERROR_H_PAYLOAD(Diagnostic) {
  CPPINTEROP_ERROR_H_ENUM(DiagnosticSeverity) Severity; ///< note to fatal
  uint32_t Line;        ///< 0 if there is no location
  uint32_t Column;      ///< 0 if there is no location
  const char* File;     ///< "" if there is no location
  const char* Message;  ///< the text alone
  const char* Rendered; ///< as Clang prints it, with the source line
} CPPINTEROP_ERROR_H_PAYLOAD(Diagnostic);

/// The given code does not compile. Diagnostics has the errors, and the notes
/// and warnings that came with them, in the order Clang reported them.
typedef struct CPPINTEROP_ERROR_H_PAYLOAD(CompileError) {
  CPPINTEROP_ERROR_H_LIST(Diagnostic) Diagnostics; ///< in Clang's order
} CPPINTEROP_ERROR_H_PAYLOAD(CompileError);
/// Something outside of C++: a file, a library that does not load, an option,
/// an interpreter that cannot be made. Also what has no kind of its own.
typedef struct CPPINTEROP_ERROR_H_PAYLOAD(SystemError) {
  const char* Message; ///< what the system or LLVM said
} CPPINTEROP_ERROR_H_PAYLOAD(SystemError);
/// Why the arguments of a template could not be deduced, or do not fit. Has
/// what is needed to choose the arguments and to instantiate again. Returned
/// alone by InstantiateTemplate for a function template, and is part of a
/// candidate of an OverloadError.
typedef struct CPPINTEROP_ERROR_H_PAYLOAD(DeductionError) {
#ifdef __cplusplus
  /// Why the arguments do not fit.
  enum Reason : uint8_t {
    Other = 1,          ///< Clang has nothing more specific
    Incomplete,         ///< nothing determines the parameter
    Conflicting,        ///< the parameter was deduced as First and as Second
    Mismatch,           ///< First is expected, the call argument has Second
    InvalidExplicitArg, ///< the argument given for the parameter does not fit
    Substitution,       ///< the declaration is ill-formed with Deduced
    Constraint,         ///< Deduced does not satisfy the constraints
  };
  /// An index that does not apply.
  enum : uint32_t { NoIndex = ~0U };
#endif

  CPPINTEROP_ERROR_H_ENUM(Reason) Why;         ///< why the arguments do not fit
  CPPINTEROP_ERROR_H_HANDLE(DeclRef) Template; ///< the template that was tried
  /// The template parameter at fault, or NoIndex and "".
  uint32_t ParamIndex;
  const char* ParamName; ///< the name of ParamIndex, or ""
  /// The entry of arg_types of BestOverloadFunctionMatch at fault, or NoIndex.
  uint32_t ArgIndex;
  /// Null where Clang has nothing, or neither a type nor an integer.
  TemplateArgInfo First;
  TemplateArgInfo Second; ///< see Reason
  /// The arguments by parameter, as far as Clang knows them.
  CPPINTEROP_ERROR_H_LIST(TemplateArgInfo) Deduced;
  /// What Clang says about it, or the two arguments if First and Second cannot
  /// hold them, or "".
  const char* Detail;
} CPPINTEROP_ERROR_H_PAYLOAD(DeductionError);
/// One of the functions that were tried for a call, and why it does not fit:
/// OverloadError::Candidate in C++.
typedef struct CPPINTEROP_ERROR_H_PAYLOAD(OverloadErrorCandidate) {
#ifdef __cplusplus
  /// Why it does not fit. Not the reason of a payload, so it starts at 0.
  enum Reason : uint8_t {
    Other,        ///< Clang has nothing more specific
    Viable,       ///< it fits; for Ambiguous and Deleted
    TooFewArgs,   ///< of the call
    TooManyArgs,  ///< of the call
    NoConversion, ///< of entry ArgIndex of arg_types, From a type To another
    Deduction,    ///< see Deduced
    Constraint,   ///< the constraints are not satisfied
  };
  /// An index that does not apply.
  enum : uint32_t { NoIndex = ~0U };
#endif
  CPPINTEROP_ERROR_H_ENUM(Reason) Why; ///< why it does not fit
  /// The function; for a template, the candidate as it was passed in, or the
  /// specialization if its template arguments could be deduced; for another
  /// function passed as a using-declaration, the function that it names.
  CPPINTEROP_ERROR_H_HANDLE(FuncRef) Func;
  /// For NoConversion, else NoIndex and null.
  uint32_t ArgIndex;
  CPPINTEROP_ERROR_H_HANDLE(TypeRef) From; ///< the type of the argument
  CPPINTEROP_ERROR_H_HANDLE(TypeRef) To;   ///< the type of the parameter
  /// For Deduction one element, else none. A list, as DeductionError may
  /// grow.
  CPPINTEROP_ERROR_H_LIST(DeductionError) Deduced;
} CPPINTEROP_ERROR_H_PAYLOAD(OverloadErrorCandidate);
/// Why there is no best function for a call.
typedef struct CPPINTEROP_ERROR_H_PAYLOAD(OverloadError) {
#ifdef __cplusplus
  /// Why there is no best function.
  enum Reason : uint8_t {
    NoViable = 1, ///< Candidates has all that overload resolution considered
    Ambiguous,    ///< Candidates has those that are equally good
    Deleted,      ///< Candidates has the best one, which is deleted
  };
  using Candidate = OverloadErrorCandidate;
#endif

  CPPINTEROP_ERROR_H_ENUM(Reason) Why; ///< why there is no best one
  CPPINTEROP_ERROR_H_LIST(OverloadErrorCandidate) Candidates; ///< see Reason
} CPPINTEROP_ERROR_H_PAYLOAD(OverloadError);
/// The template arguments are known, but the template does not compile with
/// them. The specialization becomes invalid: with clang-repl, later calls for
/// it return the first InstantiationError again, with its diagnostics. With
/// cling the input that failed is undone, and a later call instantiates and
/// reports again; Specialization then names a declaration that was undone,
/// good for its name.
typedef struct CPPINTEROP_ERROR_H_PAYLOAD(InstantiationError) {
  /// Null when the arguments do not fit the template.
  CPPINTEROP_ERROR_H_HANDLE(DeclRef) Specialization;
  CPPINTEROP_ERROR_H_LIST(Diagnostic) Diagnostics; ///< reported for it
} CPPINTEROP_ERROR_H_PAYLOAD(InstantiationError);
/// The code compiles, but the JIT cannot link it. The same call can succeed
/// after a library with the symbol was loaded. A symbol that code which runs
/// does not find is a SystemError instead with cling and in an interpreter
/// that a host made (see UseExternalInterpreter), and so is every link failure
/// on Emscripten. Out of process, the JIT may report a missing symbol after
/// the call returned (see docs/ErrorHandling.rst): it is part of the LinkError
/// of another call that fails meanwhile because a symbol is missing, or is
/// printed.
typedef struct CPPINTEROP_ERROR_H_PAYLOAD(LinkError) {
#ifdef __cplusplus
  /// What went wrong.
  enum Reason : uint8_t {
    Undefined = 1, ///< a symbol is missing
    Duplicate,     ///< a symbol is defined twice
  };
#endif
  CPPINTEROP_ERROR_H_ENUM(Reason) Why;          ///< missing or duplicate
  CPPINTEROP_ERROR_H_LIST(const char*) Symbols; ///< as the linker knows them
} CPPINTEROP_ERROR_H_PAYLOAD(LinkError);
// The payloads cross libraries of other versions: their layout is frozen, and
// a field only goes at the end (see Result.h). C and C++ check the same table,
// in words of a pointer; a reason is one byte in both.
// clang-format off
#define CPPINTEROP_ERROR_H_AT(T, F, Words)                                     \
  (offsetof(CPPINTEROP_ERROR_H_PAYLOAD(T), F) == (Words) * sizeof(void*))
#define CPPINTEROP_ERROR_H_SIZE(T, Words)                                      \
  (sizeof(CPPINTEROP_ERROR_H_PAYLOAD(T)) == (Words) * sizeof(void*))
#define CPPINTEROP_ERROR_H_BYTE(T, F)                                          \
  (sizeof(((CPPINTEROP_ERROR_H_PAYLOAD(T)*)0)->F) == 1)
#ifdef __cplusplus
#define CPPINTEROP_ERROR_H_FROZEN(T, Cond) static_assert(Cond, #T " is frozen");
#else
#define CPPINTEROP_ERROR_H_FROZEN(T, Cond)                                     \
  typedef char CppInterOpFrozen##T[(Cond) ? 1 : -1];
#endif
CPPINTEROP_ERROR_H_FROZEN(Diagnostic,
    sizeof(void*) == sizeof(size_t) &&
    CPPINTEROP_ERROR_H_BYTE(Diagnostic, Severity) &&
    offsetof(CPPINTEROP_ERROR_H_PAYLOAD(Diagnostic), Line) == 4 &&
    offsetof(CPPINTEROP_ERROR_H_PAYLOAD(Diagnostic), Column) == 8 &&
    CPPINTEROP_ERROR_H_AT(Diagnostic, File, sizeof(void*) == 8 ? 2 : 3) &&
    CPPINTEROP_ERROR_H_AT(Diagnostic, Rendered, sizeof(void*) == 8 ? 4 : 5) &&
    CPPINTEROP_ERROR_H_SIZE(Diagnostic, sizeof(void*) == 8 ? 5 : 6))
CPPINTEROP_ERROR_H_FROZEN(CompileError,
    CPPINTEROP_ERROR_H_SIZE(CompileError, 3))
CPPINTEROP_ERROR_H_FROZEN(SystemError, CPPINTEROP_ERROR_H_SIZE(SystemError, 1))
CPPINTEROP_ERROR_H_FROZEN(DeductionError,
    CPPINTEROP_ERROR_H_BYTE(DeductionError, Why) &&
    CPPINTEROP_ERROR_H_AT(DeductionError, Template, 1) &&
    CPPINTEROP_ERROR_H_AT(DeductionError, ParamIndex, 2) &&
    CPPINTEROP_ERROR_H_AT(DeductionError, ParamName, 3) &&
    CPPINTEROP_ERROR_H_AT(DeductionError, ArgIndex, 4) &&
    CPPINTEROP_ERROR_H_AT(DeductionError, First, 5) &&
    CPPINTEROP_ERROR_H_AT(DeductionError, Second, 7) &&
    CPPINTEROP_ERROR_H_AT(DeductionError, Deduced, 9) &&
    CPPINTEROP_ERROR_H_AT(DeductionError, Detail, 12) &&
    CPPINTEROP_ERROR_H_SIZE(DeductionError, 13))
CPPINTEROP_ERROR_H_FROZEN(OverloadErrorCandidate,
    CPPINTEROP_ERROR_H_BYTE(OverloadErrorCandidate, Why) &&
    CPPINTEROP_ERROR_H_AT(OverloadErrorCandidate, Func, 1) &&
    CPPINTEROP_ERROR_H_AT(OverloadErrorCandidate, ArgIndex, 2) &&
    CPPINTEROP_ERROR_H_AT(OverloadErrorCandidate, From, 3) &&
    CPPINTEROP_ERROR_H_AT(OverloadErrorCandidate, To, 4) &&
    CPPINTEROP_ERROR_H_AT(OverloadErrorCandidate, Deduced, 5) &&
    CPPINTEROP_ERROR_H_SIZE(OverloadErrorCandidate, 8))
CPPINTEROP_ERROR_H_FROZEN(OverloadError,
    CPPINTEROP_ERROR_H_BYTE(OverloadError, Why) &&
    CPPINTEROP_ERROR_H_AT(OverloadError, Candidates, 1) &&
    CPPINTEROP_ERROR_H_SIZE(OverloadError, 4))
CPPINTEROP_ERROR_H_FROZEN(InstantiationError,
    CPPINTEROP_ERROR_H_AT(InstantiationError, Diagnostics, 1) &&
    CPPINTEROP_ERROR_H_SIZE(InstantiationError, 4))
CPPINTEROP_ERROR_H_FROZEN(LinkError,
    CPPINTEROP_ERROR_H_BYTE(LinkError, Why) &&
    CPPINTEROP_ERROR_H_AT(LinkError, Symbols, 1) &&
    CPPINTEROP_ERROR_H_SIZE(LinkError, 4))
// clang-format on
#undef CPPINTEROP_ERROR_H_AT
#undef CPPINTEROP_ERROR_H_SIZE
#undef CPPINTEROP_ERROR_H_BYTE
#undef CPPINTEROP_ERROR_H_FROZEN
// NOLINTEND(modernize-use-using,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,cppcoreguidelines-pro-type-cstyle-cast,modernize-use-nullptr)

#undef CPPINTEROP_ERROR_H_PAYLOAD
#undef CPPINTEROP_ERROR_H_ENUM
#undef CPPINTEROP_ERROR_H_LIST
#undef CPPINTEROP_ERROR_H_HANDLE

#ifdef __cplusplus

/// What can go wrong in CppInterOp. Append only: the number of a kind is its
/// place in the list.
struct Errors {
  /// The kinds, in the order that gives their numbers.
  using Kinds =
      cppinterop_result::Kinds<LookupError, UsageError, CompileError,
                               SystemError, OverloadError, DeductionError,
                               InstantiationError, LinkError>;
  /// What a Result<T, Error> made from Error::success() holds without the
  /// checks, which abort there instead.
  static constexpr UsageError Misuse = UsageError::InvalidArgument;
};

/// What went wrong in CppInterOp, or nothing: one of the kinds of Errors.
/// Copies as a shared_ptr.
using Error = cppinterop_result::Error<Errors>;
/// An error of LookupError or UsageError, which are only reasons: plain data,
/// which widens to an Error.
using Reason = cppinterop_result::Reason<Errors>;
/// A T, or the error E that says why there is none. Result<T> fails only with
/// a Reason and is plain data; Result<T, Error> fails with any Error. With the
/// ABI-breaking checks of the build of CppInterOp
/// (CPPINTEROP_ABI_BREAKING_CHECKS), a Result<T, Error> whose error nobody
/// looked at aborts when it is destroyed.
template <typename T, typename E = Reason>
using Result = cppinterop_result::Result<T, E>;

} // namespace Cpp
} // extern "C++"
#endif // __cplusplus

#endif /* CPPINTEROP_ERROR_H */

# Introduction

This document contains the release notes for the language interoperability
library CppInterOp, release 2.1.0. CppInterOp is built on top of
[Clang](http://clang.llvm.org) and [LLVM](http://llvm.org%3E) compiler
infrastructure. Here we describe the status of CppInterOp in some detail,
including major improvements from the previous release and new feature work.
Note that if you are reading this file from a git checkout, this document
applies to the *next* release, not the current one.

CppInterOp exposes API from Clang and LLVM in a backward compatibe way. The API
support downstream tools that utilize interactive C++ by using the compiler as
a service. That is, embed Clang and LLVM as a libraries in their codebases. The
API are designed to be minimalistic and aid non-trivial tasks such as language
interoperability on the fly. In such scenarios CppInterOp can be used to provide
the necessary introspection information to the other side helping the language
cross talk.

## What's New in CppInterOp 2.1.0?

Some of the major new features and improvements to CppInterOp are listed here.
Generic improvements to CppInterOp as a whole or to its underlying
infrastructure are described first.

## External Dependencies

- CppInterOp v2.1.0 supports llvm 21-23

## Breaking changes: errors as `Cpp::Result`

Functions that can fail start to return a `Cpp::Result` instead of a null
handle, a `bool` or text on stderr, without compatibility shims; so far
`LookupDatamember`, `LoadLibrary`, `InstantiateTemplate`,
`BestOverloadFunctionMatch`, `InstantiateTemplateFunctionFromString` and
`InsertOrReplaceJitSymbol`. The documentation of each function and the error
reference list what it may return; see `docs/ErrorHandling.rst`. With
`CPPINTEROP_ABI_BREAKING_CHECKS` (`WITH_ASSERTS` by default, as
`LLVM_ABI_BREAKING_CHECKS`), a `Result<T, Error>` whose error nobody looked at
aborts.

- `InsertOrReplaceJitSymbol` returned `true` on failure; it now returns a
  `Result<void, Error>`, which does not convert to `bool`: a caller that
  tested the `bool` no longer compiles, and tests `.ok()`. A second insert of
  the same address succeeds.
- `BestOverloadFunctionMatch` loses its `ambiguous_candidates` argument: the
  candidates are in `OverloadError::Candidates`.
- `LoadLibrary` loses its `reason` argument: the error says why.
- `LookupDatamember` accepts a typedef of its parent, and refuses a parent that
  is not a scope.
- `InstantiateTemplate` and `BestOverloadFunctionMatch` refuse a template
  argument without a type, or with a value that is not an optionally
  negative decimal integer that its integral or enumeration type holds, as
  `UsageError::InvalidArgument`; a value was truncated before.
- `InstantiateTemplate` of a class template without a definition returns the
  incomplete specialization, and no longer prints an error.
- A function template specialization whose body does not instantiate is
  marked invalid: a later call for it returns the `InstantiationError`
  again, without the diagnostics, which Clang reports once. With cling the
  failed input is undone, and a later call instantiates and reports again.
- `DeleteInterpreter` returns `false` while a call of `InstantiateTemplate`,
  `InstantiateTemplateFunctionFromString` or `InsertOrReplaceJitSymbol` on
  that interpreter has not returned, of any thread, as when code that the
  interpreter runs calls it.
- The `Status`, `ErrorRef`, `DiagnosticRef` and `CapturedError` API of
  `Error.h` (with `GetStatus`, `GetDiagnostics`, the `GetDiagnostic*`
  functions, `GetPendingDiagnosticCount`, `GetPendingDiagnostic`,
  `ClearPendingDiagnostics` and `RetainErrorRef`/`ReleaseErrorRef`), which
  nothing returned, is removed.
- The generated C wrappers `cppinterop_InsertOrReplaceJitSymbol`,
  `cppinterop_InstantiateTemplate`, `cppinterop_InstantiateTemplateVec`,
  `cppinterop_InstantiateTemplateFunctionFromString` and
  `cppinterop_LookupDatamember` are removed until the C API returns errors;
  the hand-written `cppinterop_LoadLibrary` stays. It now prints why it fails
  on stderr, also `<library>: library not found` for a library that the lookup
  does not find, which it did not print before.
- `CppInterOp.h` and `Dispatch.h` include `Error.h`, `Result.h` and the
  generated `Config.h`, which an installation or a project that embeds
  CppInterOp must provide. A project that embeds CppInterOp and defines
  `NDEBUG` other than in `CMAKE_CXX_FLAGS[_<CONFIG>]` sets
  `CPPINTEROP_ABI_BREAKING_CHECKS` (`FORCE_OFF` for a release build), as
  `WITH_ASSERTS` does not see it.
- `Dispatch.h` refuses a library of the other check mode. A client that
  includes `Error.h` in some sources and `Dispatch.h` in others defines
  `CPPINTEROP_DISPATCH_CLIENT` in all of them. `LoadDispatchAPI()` without a
  path probes the library once and fails early, instead of filling the table
  with null entries.
- With clang-repl (not with cling or on Emscripten), a JIT link failure that
  no function returns, also of `Process`, `Declare` and `Evaluate`, prints
  `JIT session error: undefined symbol: <names>`, demangled and separated by
  commas, in every interpreter that CppInterOp creates, instead of ORC's
  `JIT session error: Symbols not found: [ ... ]` with mangled names.
- With clang-repl, an input that `Process` or `Declare` cannot parse or run
  prints one `Failed to process: ` prefix, instead of
  `Failed to parse via ::process:` or `Failed to execute via ::process:`.

## Introspection

-

## Just-in-Time Compilation

-

## Incremental C++

-

## Misc

- The library is now called `libCppInterOp` and its CMake target `CppInterOp`;
  they were `libclangCppInterOp` and `clangCppInterOp`. Update the names you
  link against, `dlopen`, or pass to `LoadDispatchAPI`.
- Removed the deprecated forwarding header `clang/Interpreter/CppInterOp.h`. Use
  `CppInterOp/CppInterOp.h`.
- CppInterOp is not thread-safe: one thread at a time may call into it,
  including the first `Error::message()` of an `OverloadError` or
  `DeductionError`. Threads may take turns, also while one waits in code that
  an interpreter runs, and their calls may return in any order, except while a
  `Declare` with `silent` set runs: it silences the calls of other threads,
  and such calls must return in the order they began. `Declare` and `Process`
  count the errors of the whole interpreter, also those of other threads'
  calls while they wait. No thread may delete an interpreter while a call of
  another thread into it has not returned.
- Known limitation: `BestOverloadFunctionMatch` still prints what Clang reports
  outside its SFINAE trap during a match, such as a template that is nested too
  deep.

## Fixed Bugs

[XXX](https://github.com/compiler-research/CppInterOp/issues/XXX)

<!---Get release bugs
 git log v2.0.0..main | grep 'Fixes|Closes'
 --->

## Special Kudos

This release wouldn't have happened without the efforts of our contributors,
listed in the form of Firstname Lastname (#contributions):

FirstName LastName (#commits)

A B (N)

<!---Find contributor list for this release
 git log --pretty=format:"%an"  v2.0.0...main | sort | uniq -c | sort -rn |\
   sed -E 's,^ *([0-9]+) (.*)$,\2 \(\1\),'
--->

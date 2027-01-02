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

Functions that can fail return a `Cpp::Result` instead of a null handle, a
`bool` or text on stderr, without compatibility shims. The documentation of
each function and the error reference list what it may return; see
`docs/ErrorHandling.rst`. With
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
  marked invalid: with clang-repl, a later call for it returns the first
  `InstantiationError` again, with its diagnostics. With cling the failed
  input is undone, and a later call instantiates and reports again.
- `DeleteInterpreter` refuses, with `UsageError::InvalidArgument`, while a
  call on that interpreter that compiles, instantiates, links or runs code,
  such as `Declare`, `Process`, `Evaluate`, `InstantiateTemplate` or
  `GetFunctionAddress`, has not returned, of any thread, as when code that
  the interpreter runs calls it.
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

`Declare`, `Process` and `Undo` return a `Result<void, Error>` instead of an
`int`, and `Evaluate` an error instead of an empty `Box`; the interpreter
management functions, such as `ActivateInterpreter` and
`UseExternalInterpreter`, return a `Result<void>` instead of a `bool`. The new
reasons are `LookupError::Overloaded`, for a name of several declarations,
such as functions, where one is wanted, `UsageError::Deleted`, for a deleted
function that a call cannot call or take the address of, and
`UsageError::Incomplete`, for a class, function or variable without a
definition, or another incomplete type, such as void or an array of unknown
bound. Lookups (`GetNamed`, `GetScope`, `GetType`) tell a name that is
not found from one with several declarations (`Overloaded`); within a class
or namespace, they also tell an ambiguous name (`Ambiguous`) from a set of
functions.
`ObjToString` takes a `Cpp::Box`: the value `Evaluate` returns, or a view of
an object, `Box::AdoptObject(obj, nullptr, type)`.

Errors are no longer printed, except what Clang reports during
`BestOverloadFunctionMatch`, what cling prints of what does not link, the
errors of `cppinterop_Evaluate`, `cppinterop_LoadLibrary`,
`cppinterop_CreateInterpreter` and `cppinterop_Declare`, which return none, a
symbol that `CreateInterpreter` fails to define in the JIT, and, once per
process, what the first lookup of an address finds wrong in earlier input when
it makes the JIT (issue #1265); warnings of code that compiles still are. Other
changes that a caller sees:

- The C API loses the generated wrappers of the 33 functions that now return
  a `Result`, until the C layer returns errors.
- `cppinterop_CreateInterpreter`, `cppinterop_Declare` and
  `cppinterop_GetNamed` keep their C signatures, written by hand, so that a
  client in pure C can still set up. On failure, `cppinterop_CreateInterpreter`
  returns null and prints why to stderr, `cppinterop_Declare` returns 1 and
  prints the error unless `silent` is set, and `cppinterop_GetNamed` returns
  null, also for a name with several declarations, and prints nothing.
- `MakeFunctionCallable` returns why there is no wrapper instead of printing
  it: an instantiation whose body does not compile is an
  `InstantiationError`, a wrapper that does not compile a `CompileError`.
- `UseExternalInterpreter` refuses a second interpreter.
- `Construct` refuses, with `UsageError::InvalidArgument`, a `count` of 0, a
  constructor that needs arguments, and an inherited constructor that would
  be called as a default constructor, which constructed nothing; an abstract
  class with the new `UsageError::Abstract`.
- `GetFunctionAddress` refuses constructors and destructors before it
  instantiates or emits anything; a name of no symbol is
  `LookupError::NotFound`.
- `IsComplete` instantiates a class template specialization, as `SizeOf`
  does; one that does not instantiate is not complete. `GetNumBases` and
  `GetBaseClass` instantiate one the same way, implicitly, instead of as an
  explicit instantiation definition, which also instantiated and emitted
  every member.
- `IsVisibleName` is false for a class whose definition is invalid.
- `GetBaseClass`, and `GetNamed`, `GetScope` and `GetType` in a class, return
  `UsageError::InvalidArgument` for a class whose definition is invalid, and
  `UsageError::Incomplete` for one without a definition, where `GetNamed`
  returned `LookupError::NotFound`.
- `UnloadLibrary` returns `LookupError::NotFound` for a library that is not
  loaded; `LookupLibrary` and `SearchLibrariesForSymbol` return `NotFound`
  instead of an empty string. The three refuse a null name.
- `Demangle` returns `UsageError::InvalidArgument` for a name that does not
  demangle, instead of an empty string.
- `ObjToString` returns `UsageError::Unsupported` with clang-repl, which has
  no value printer for an object of a given type, instead of asserting.
- `MakeVTableOverlay` returns why it refuses, instead of a null overlay:
  `UsageError::InvalidArgument`, `Incomplete` or `Unsupported`.
- `GetFunctionReturnType` of an instantiation whose return type is `auto`
  deduces it: a body that does not instantiate is an `InstantiationError`,
  and a constraint that does not compile a `CompileError`, where it returned
  `auto`.
- `GetFunctionAddress` of an instantiation whose symbol the JIT already
  resolves, such as one from a library, returns that address, without
  instantiating the body; it refuses a deleted function with
  `UsageError::Deleted`.
- `GetOrForceDefinition` of a specialization of a function template without
  a body returns `UsageError::Incomplete`, and leaves it valid.
- On Emscripten, whose JIT reports a link failure as a string, what does not
  link is a `SystemError`, not a `LinkError`.
- `GetFunctionReturnType` refuses a handle that is not a function.
- `GetVariableOffset` of a field refuses a `parent` that is not a class (or a
  typedef of one), which it ignored.
- `GetBaseClass` of a dependent base, such as a template parameter, returns
  `LookupError::WrongKind` instead of a null class.
- `CreateInterpreter` with cling fails when cling cannot start with the
  arguments.
- `IsComplete` is false for a class whose definition is invalid, and
  instantiates a member class of a class template specialization, as `SizeOf`
  does; `GetClassMethods` and the other queries of the members of a class
  force its definition, as for an autoload declaration, and instantiate such
  a member class, and list nothing of a class whose definition is invalid.
- `DetectSystemCompilerIncludePaths` returns a `Result<void, Error>`, and a
  `SystemError` when the compiler reports no include paths;
  `UsageError::Unsupported` on Windows and under Emscripten.
- `IsTypeDerivedFrom` instantiates a member class of a class template
  specialization as `SizeOf` does, with clang-repl keeping its first error,
  and refuses a base that is not a class before it instantiates anything.
- `MakeVTableOverlay` refuses the destructor, a method of a base behind
  another vptr and an override in a class derived from `base`, which have no
  slot of their own in the vtable it overlays, and a class with more than
  one vptr, also through the bases of a base, in either ABI; it accepts a
  method that a using-declaration names. A covariant override with a slot
  of its own, which calls through a base do not reach, and a method whose
  final overrider in `base` is one, whose slot calls through the class do
  not reach, are `UsageError::Unsupported`.
- `GetVariableOffset` of a field refuses a `parent` that does not derive from
  the class of the field, where it aborted, and returns
  `LookupError::Ambiguous` for a `parent` with several subobjects of that
  class, where it picked one.
- `IsSubclass` takes two declarations of a class for the same class, a
  typedef or a using-declaration of a class for the class, and what is not
  a class, such as a variable or a null handle, for no subclass.
- `ExistsFunctionTemplate` looks in the class that a typedef `parent` names,
  and finds nothing in a `parent` that is not a scope.
- `GetType` refuses a `parent` that is not a scope also for the name of a
  built-in type.
- `SizeOf` and `GetSizeOfType` refuse a type that depends on template
  parameters, such as the pattern of a class template, or that is not
  deduced, which has no size; `GetBaseClassOffset` and `GetVariableOffset`
  of a field refuse such a class, which has no layout.
- `GetSizeOfType` refuses a function type and an array of variable length,
  as `UsageError::InvalidArgument`, and void or an array of unknown bound, as
  `UsageError::Incomplete`, which it sized 0.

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

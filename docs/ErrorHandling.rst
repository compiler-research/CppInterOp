Error Handling
==============

A CppInterOp function that can fail returns a ``Cpp::Result``: the value, or
an error that says what went wrong. Nothing is thrown, and an error that a
function returns is not printed; the caller decides what to do with it.
Warnings of code that compiles still reach the interpreter's diagnostic
consumer (stderr by default). Failures that no function returns, for example
of code that runs later, go to stderr, as does the reason that
``cppinterop_LoadLibrary``, ``cppinterop_CreateInterpreter`` or
``cppinterop_Declare`` (unless ``silent``) of the C API, which return no
error, fails.
``BestOverloadFunctionMatch`` returns why no candidate fits, but a hard error
that Clang reports while it matches, such as a template that is nested too
deep, goes to the consumer too. With cling, and in an interpreter that
CppInterOp did not create, whose JIT session keeps its own reporter, a symbol
that code which runs does not find is reported as a ``SystemError``, not a
``LinkError``, as is every link failure on Emscripten. With an out-of-process
executor, the JIT may report a symbol that a link misses after the call that
linked has returned, such as for a second function of the same input. It is
part of the ``LinkError`` of another call that fails meanwhile because a
symbol is missing; otherwise it is printed to stderr, prefixed with
``JIT session error:``.
A host must not replace the diagnostic consumer of an interpreter that
CppInterOp knows; one that does during a call that captures drops what that
call captured. A C++ exception must not leave a CppInterOp function that runs
code through the interpreter, such as ``Process``, ``Declare``, ``Evaluate``
or ``InstantiateTemplateFunctionFromString``, because it would cross LLVM's
frames, which are built without exceptions: the code that throws must catch
it. ``JitCall`` calls compiled code directly, and an exception may pass
through it.
CppInterOp is not thread-safe: one thread at a time may call into it,
including the first ``Error::message()`` of an ``OverloadError`` or
``DeductionError``. Its state is process-wide, such as the active
interpreter, so this holds also for threads that use different interpreters.
Threads may take turns, also while one waits in code that an interpreter
runs, such as a callback that releases Python's GIL: then the calls that
capture, which are those that compile, instantiate, link or run code (such
as ``Declare``, ``Process``, ``InstantiateTemplate`` and
``GetFunctionAddress``), get the diagnostics of their own thread, and the
calls may return in any order, with these exceptions:

- While a call of ``Declare`` with ``silent`` set runs, also while it waits,
  the calls of other threads report no diagnostics: their errors carry none.
  Such calls must return in the order they began.
- ``Declare`` and ``Process`` count the errors of the whole interpreter: an
  error of another thread's call while they wait makes them fail.
- What the JIT reports about missing symbols is of the interpreter, not of a
  thread: if a call that links starts while another thread's call that links
  waits, it may be printed, or be part of the ``LinkError`` of the other
  call.
- Tracing counts a call that another thread makes while one waits as nested
  in the waiting call, and leaves it out of the reproducer.

No thread may delete an interpreter while a call of another thread into it
has not returned, whether that call captures or not. ``DeleteInterpreter``
refuses only while a call that captures has not returned.

.. code-block:: cpp

   auto Spec = Cpp::InstantiateTemplate(Tmpl, {Int});
   if (!Spec) {
     std::cerr << Spec.message() << '\n'; // Clang's diagnostics, as text
     return;
   }
   use(*Spec);

:doc:`ErrorReference` lists what each function returns.

Two kinds of results
--------------------

``Result<T>``
  Where failure is an expected answer that a reason says all about, such as a
  lookup that misses. Its error is a *reason*, such as
  ``LookupError::NotFound``: one word, never allocated, about as cheap as a
  null return.

``Result<T, Error>``
  Where failure means that something went wrong, with a payload to tell: a
  function that compiles, instantiates, links or loads. Its error may carry
  the diagnostics of the code that did not compile or the candidates of a
  failed overload match.

A function that cannot fail for valid arguments returns its value as is.

A ``Result<T>`` converts to a ``Result<T, Error>`` where one is expected; the
other way does not compile. A function returns its value or the error; a
``Result<void, Error>`` returns ``Error::success()`` on success, and a
``Result<void>`` ``Reason::success()``, as ``return {};`` does not compile
for any ``Result``. A ``Result<T>`` made from ``Reason::success()`` is a
success that holds ``T()``; a ``Result<T, Error>`` made from
``Error::success()`` is a bug, and aborts in a checking build.

Looking at a result
-------------------

.. code-block:: cpp

   if (R)                                  // or R.ok(), the only test of a
                                           // Result<void, ...>
     use(*R);
   else if (R.reason() == Cpp::LookupError::NotFound)
     ...                                   // one reason
   else if (const auto* E = R.getAs<Cpp::OverloadError>())
     explain(E->Candidates);               // the payload of one kind
   else
     print(R.message());                   // any error, also a newer one

``R.reason()`` is the reason of the error, whose kind and number must both
match: ``LookupError::NotFound`` and ``UsageError::InvalidArgument`` differ
although both are 1. On success it equals no reason. For a payload it is the
payload's ``Why``; a payload without a ``Why`` equals no reason. The
``reason()`` of a ``Result<T, Error>`` or of an ``Error`` is only for
comparing: it converts to nothing, so that the payload is not lost by
accident. To keep the reason, keep the ``Error``.

To switch over the reasons of one kind, ``reasonAs<K>()`` gives the reason if
it is of kind ``K``, and none otherwise or on success. For a payload, ``K`` is
the enum of its ``Why``, such as ``Cpp::OverloadError::Reason``;
``reasonAs<Cpp::OverloadError>()`` does not compile. A reason that a newer
CppInterOp added matches no case: handle it after the switch, rather than in a
``default:``, so that ``-Wswitch`` still reports a case that is missing:

.. code-block:: cpp

   if (auto Why = R.reasonAs<Cpp::LookupError>()) {
     switch (*Why) {
     case Cpp::LookupError::NotFound: return ...;
     case Cpp::LookupError::Ambiguous: return ...;
     case Cpp::LookupError::WrongKind: return ...;
     case Cpp::LookupError::Overloaded: return ...;
     }
     print(R.message());                   // a reason from a newer CppInterOp
   }

- ``value_or(V)`` takes the value or ``V``.
- ``return R.error();`` passes the error on to your caller.
- ``R.error().producer()``, of a ``Result<T, Error>``, names the CppInterOp
  function that returned an error with a payload; one that is only a reason
  has none.
- ``R.ignore()`` drops an error on purpose.

``message()`` is made on first use from the declarations and types that the
error refers to: ask for it while the interpreter lives, and before an
``Undo`` that removes them. Making it reads the interpreter, so it is a call
into CppInterOp (see the threads above).

Rules
-----

1. Look at every ``Result<T, Error>``, or ``ignore()`` it. In a checking
   build (see below), one that nobody looked at aborts the program when it is
   destroyed, so an error is never lost silently. A ``Result<T>`` has no such
   check: an expected answer may be ignored.
2. A copy of an unchecked result is checked separately: looking at one copy
   does not count for the other.
3. ``R = f();`` destroys the old ``R``, with its check: look at it
   before reusing the variable.

An ``Error`` copies like a ``shared_ptr``: copies share the payload, and the
last one frees it. There is nothing to release by hand.

Checks
------

``CPPINTEROP_ABI_BREAKING_CHECKS`` is ``WITH_ASSERTS`` (the default: checks on
when CppInterOp has assertions), ``FORCE_ON`` or ``FORCE_OFF``, as LLVM's
``LLVM_ABI_BREAKING_CHECKS``. With a multi-config generator, such as Visual
Studio or Xcode, and no ``CMAKE_BUILD_TYPE``, ``WITH_ASSERTS`` is on for every
configuration: choose ``FORCE_OFF`` for a release build there. Nor does
``WITH_ASSERTS`` see ``NDEBUG`` that a project which embeds CppInterOp defines
other than in ``CMAKE_CXX_FLAGS`` or ``CMAKE_CXX_FLAGS_<CONFIG>``, such as by
``add_compile_definitions``: such a project sets
``CPPINTEROP_ABI_BREAKING_CHECKS`` itself, ``FORCE_OFF`` for a release build.
The mode is built into the installed headers. Code compiled for the other mode
does not link with CppInterOp (with MSVC, code that passes or returns a
``Result``; see the top of ``Result.h``), and ``Dispatch.h`` refuses to load
it, rather than misbehave. A client that includes ``Dispatch.h`` in some
sources and ``Error.h`` in others defines ``CPPINTEROP_DISPATCH_CLIENT`` for all
of them.

Examples
--------

These come from the tests, so they compile and run.

.. literalinclude:: ../unittests/CppInterOp/ErrorTest.cpp
   :language: cpp
   :start-after: // [lookup]
   :end-before: // [lookup]
   :dedent:

.. literalinclude:: ../unittests/CppInterOp/ErrorTest.cpp
   :language: cpp
   :start-after: // [instantiation]
   :end-before: // [instantiation]
   :dedent:

.. literalinclude:: ../unittests/CppInterOp/ErrorTest.cpp
   :language: cpp
   :start-after: // [no-viable]
   :end-before: // [no-viable]
   :dedent:

Using Result.h in another project
---------------------------------

``CppInterOp/Result.h`` does not depend on CppInterOp. A project includes it
through a header of its own, as CppInterOp does with ``CppInterOp/Error.h``.
This one, from the tests of ``Result.h``, names the C prefix and the C++
namespace, sets the check mode and lists two kinds, one with a payload:

.. literalinclude:: ../unittests/Result/SampleErrors.h
   :language: cpp
   :start-after: /* [configure] */
   :end-before: /* [configure] */

The check mode is that of the project's own library, from a header that its
build generates, as CppInterOp generates ``CppInterOp/Config.h`` from:

.. literalinclude:: ../include/CppInterOp/Config.h.cmake
   :language: c
   :start-after: /* [mode] */
   :end-before: /* [mode] */

with the mode chosen as ``LLVM_ABI_BREAKING_CHECKS`` chooses it:

.. literalinclude:: ../CMakeLists.txt
   :language: cmake
   :start-after: # [mode]
   :end-before: # [mode]

One source of the project's library defines
``SAMPLE_DEFINE_ABI_BREAKING_CHECKS`` (its own macro, never
``RESULT_H_DEFINE_CHECKS_SYMBOL`` directly, which another configuration
included first would take) before it includes the configuring header; that
defines the guard symbol of the check mode. A project that only uses
CppInterOp's errors needs none of this: it gets CppInterOp's mode with
``CppInterOp/Error.h``. cppjit does both. The top of ``Result.h`` has the rules
for extending the list.

Why it is this way
------------------

Read this before proposing a different model; each choice was measured.
Numbers are from aarch64, GCC 13 and Clang 18, Release, unless noted.

Why not exceptions?
  CppInterOp is built as LLVM is, without exceptions, and its errors cross
  shared libraries and code that Clang JIT-compiles, and later C. The design
  and its measurements target ``-fno-exceptions``; clients may still use
  exceptions.

Why two kinds of results?
  Most failures are expected answers, such as a lookup that misses. A
  ``Result<T*>`` lookup costs about a null check: 9 instructions at the
  caller, as many as for a raw pointer (it tests the other register of the
  pair), and 2.26 / 1.91 ns for a hit / miss against 1.90 / 1.93 ns with a
  null pointer (GCC 13 -O2, median of 7), so a hit costs some 19% more in
  that micro-benchmark, a miss the same. Only the long operations (compile,
  instantiate, link, load) need an owning error, and there its cost does not
  matter.

Why not ``std::expected``?
  Same code for a lookup, but with ``E = shared_ptr`` a failure is 90
  instructions per level against 52 for an ``Error`` in the same benchmark
  (the 57-60 below are of CppInterOp's functions, which do more). The error
  word of ``Result`` has a frozen layout that does not depend on the standard
  library (JIT code, mixed toolchains) and is plain C; ``Result`` works in
  C++14, has the check mode, and errors that describe themselves. It has the
  shape of ``std::expected`` so that a later move is easy.

Why is ``Error`` copyable rather than move-only like ``llvm::Error``?
  Move-only needs rules users get wrong (``takeError()``, ``share()``), and
  once lookups return a reason, an owning error only appears on slow paths. In
  a client ported both ways the copyable one was as fast and about as large.

Why not a trivial ``Error`` with an explicit ``consume()``?
  Deferred. Less code where an error is passed on, but 9 rules instead of 3,
  and leaks in release builds where the tools do not reach (JIT code,
  containers): 112 bytes per dropped failure.

Why are the kinds not part of the type, as in ``Result<T, LookupError>``?
  Every new reason would change the type, and a kind gaining a payload would
  turn a trivial type into a non-trivial one: an ABI break that the Itanium
  mangling does not show. The type only says whether the error can own
  something.

Why are the bits of a reason from bit 16 up reserved?
  For a later tag of its kind, so that a reason of another project is not
  taken for one's own: kinds of different projects share numbers. The bits are
  0 now, and a reason with any of them set is unknown to this version, so tags
  can come without a layout break.

Why not ``[[clang::trivial_abi]]``?
  Only Clang honours it. CppInterOp is built with GCC and called from code that
  Clang JITs; the two would disagree on the calling convention and corrupt
  memory silently.

Why abort in checking builds?
  An ignored error is a bug that otherwise shows up far away. The check costs
  nothing in builds without it, and the mode is guarded at link and load time
  (with MSVC, less: see the top of ``Result.h``) so that mixed builds fail
  loudly.

What does it cost?
  ``Result<T*>``: two words in registers where the ABI returns a two-word
  struct in registers (x86-64 SysV, AArch64; i386, wasm32 and MSVC x64 return
  it through memory), the code of a null check plus one register, no
  destructor. ``Result<T, Error>``: returned through memory, so callers get a
  stack protector check; a test is 22-27 instructions more than a null check,
  passing an error on 57-60 per level in CppInterOp's functions, about 66
  bytes of ``.text`` per call that passes an error on (GCC ``-O2``). Errors
  are built in cold, out-of-line functions, so the success path stays small;
  each library keeps one copy of the abort path.

Deferred
  Errors that wrap errors of another project, reasons that cross between
  projects, and messages known at compile time are designed but not built:
  nothing uses them yet. The C API follows: the layouts of what crosses
  libraries (the error word, the header of a boxed error, the lists) and of
  the payloads of ``Error.h`` are already plain C structs, for it; the values
  of the reasons and the numbers of the kinds are not yet.

Not part of the error model
  Invalid handles (a predicate stays ``bool``) and crashes inside Clang are
  handled separately.

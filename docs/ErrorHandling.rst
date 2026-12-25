Error Handling
==============

A CppInterOp function that can fail returns a ``Cpp::Result``: the value, or
an error that says what went wrong. Nothing is thrown, and an error that a
function returns is not printed; the caller decides what to do with it.
Warnings of code that compiles still go to stderr, as do the failures that no
function returns, such as of code that runs later, and why
``cppinterop_LoadLibrary`` of the C API, which returns a ``bool``, fails.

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
  ``LookupError::NotFound``: one word, never allocated, as cheap as a null
  return.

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
for any ``Result``.

Looking at a result
-------------------

.. code-block:: cpp

   if (R)                                  // or R.ok()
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
     }
     print(R.message());                   // a reason from a newer CppInterOp
   }

- ``value_or(V)`` takes the value or ``V``.
- ``return R.error();`` passes the error on to your caller.
- ``R.error().producer()`` names the CppInterOp function that returned an
  error with a payload; one that is only a reason has none.
- ``R.ignore()`` drops an error on purpose.

``message()`` is made on first use from the declarations and types that the
error refers to: ask for it while the interpreter lives, and before an
``Undo`` that removes them.

Rules
-----

1. Look at every ``Result<T, Error>``, or ``ignore()`` it. In a checking
   build (see below), one that nobody looked at aborts the program when it is
   destroyed, so an error is never lost silently. A ``Result<T>`` has no such
   check: an expected answer may be ignored.
2. A copy of an unchecked result is checked separately: looking at one copy
   does not count for the other.
3. ``R = f();`` destroys the old ``R`` first, with its check: look at it
   before reusing the variable.

An ``Error`` copies like a ``shared_ptr``: copies share the payload, and the
last one frees it. There is nothing to release by hand.

Checks
------

``CPPINTEROP_ABI_BREAKING_CHECKS`` is ``WITH_ASSERTS`` (the default: checks on
when CppInterOp has assertions), ``FORCE_ON`` or ``FORCE_OFF``, as LLVM's
``LLVM_ABI_BREAKING_CHECKS``. With a multi-config generator, such as Visual
Studio or Xcode, and no ``CMAKE_BUILD_TYPE``, ``WITH_ASSERTS`` is on for every
configuration: choose ``FORCE_OFF`` for a release build there. The mode is
built into the installed headers. Code compiled for the other mode does not
link with CppInterOp, and ``Dispatch.h`` refuses to load it, rather than
misbehave. A client that includes ``Dispatch.h`` in some sources and
``Error.h`` in others defines ``CPPINTEROP_DISPATCH_CLIENT`` for all of them.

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
defines the guard symbol of the check mode. A project that
only uses CppInterOp's errors needs none of this: it gets CppInterOp's mode
with ``CppInterOp/Error.h``. cppjit does both. The top of ``Result.h`` has
the rules for extending the list.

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
  ``Result<T*>`` lookup costs what a null check costs: 9 instructions at the
  caller, 4.63 / 3.97 ns for a hit / miss against 3.98 / 3.96 ns with a null
  pointer. Only the long operations (compile, instantiate, link, load) need an
  owning error, and there its cost does not matter.

Why not ``std::expected``?
  Same code for a lookup, but with ``E = shared_ptr`` a failure is 90
  instructions per level against 52. The error word of ``Result`` has a frozen
  layout that does not depend on the standard library (JIT code, mixed
  toolchains) and is plain C; ``Result`` works in C++14, has the check mode,
  and errors that describe themselves. It has the shape of ``std::expected``
  so that a later move is easy.

Why is ``Error`` copyable rather than move-only like ``llvm::Error``?
  Move-only needs rules users get wrong (``takeError()``, ``share()``), and
  once lookups return a reason, an owning error only appears on slow paths. In
  a client ported both ways the copyable one was as fast and about as large.

Why not a trivial ``Error`` with an explicit ``consume()``?
  Deferred. Less code where an error is passed on, but 9 rules instead of 3,
  and leaks in release builds where the tools do not reach (JIT code,
  containers): 112 bytes per dropped failure.

Why are the kinds not part of the type, as in ``Result<T, LookupError, UsageError>``?
  Every new reason would change the type, and a kind gaining a payload would
  turn a trivial type into a non-trivial one: an ABI break that the Itanium
  mangling does not show. The type only says whether the error can own
  something.

Why does a reason reserve 16 bits?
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
  so that mixed builds fail loudly.

What does it cost?
  ``Result<T>``: two words in registers, the code of a null check plus one
  register, no destructor. ``Result<T, Error>``: returned through memory, so
  callers get a stack protector check; a test is 22-27 instructions more than a
  null check, passing an error on 57-60 per level, about 66 bytes of ``.text``
  per call that passes an error on (GCC ``-O2``). Errors are built in cold,
  out-of-line functions, so the success path stays small; each library keeps
  one copy of the abort path.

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

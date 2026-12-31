// NOLINT(llvm-header-guard): included once per configuration, see below.
//===--- Result.h - Errors that cross libraries -----------------*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Errors in the spirit of llvm::Error and llvm::Expected that cross shared
// libraries. Needs C++14 and its standard library, and nothing else. What
// crosses, the error word, the header of a boxed error and the lists in a
// payload, is declared as plain C structs, whose layout the C API that follows
// can use; C gets only these layouts, as C99. docs/ErrorHandling.rst of
// CppInterOp explains how to use it and why it is designed this way.
//
// Configuring. This file is used as it is: a project includes it only through
// a header of its own, as CppInterOp does with Error.h. MyLib/Error.h would be:
//
//   #include "MyLib/Config.h" // MYLIB_ENABLE_ABI_BREAKING_CHECKS, 0 or 1
//   #ifdef RESULT_H_DEFINE_CHECKS_SYMBOL
//   #error "define MYLIB_DEFINE_ABI_BREAKING_CHECKS instead"
//   #endif
//   #ifdef MYLIB_DEFINE_ABI_BREAKING_CHECKS // in one source of the library
//   #define RESULT_H_DEFINE_CHECKS_SYMBOL
//   #endif
//   #define RESULT_H_ENABLE_CHECKS MYLIB_ENABLE_ABI_BREAKING_CHECKS
//   #define RESULT_H_PREFIX mylib           // C names: mylib_error, ...
//   #define RESULT_H_NAMESPACE mylib_result // C++: mylib_result::Error
//   #include "CppInterOp/Result.h"
//   ... the kinds of the project ...
//   struct Errors {
//     using Kinds = mylib_result::Kinds<LookupError, ParseError>;
//   };
//
// This file undefines the configuration macros at its end. A prefix is
// configured once per translation unit, whatever the namespace or mode
// (enforced where the checks symbol is referenced, see result_h_configured);
// different prefixes live side by side.
// An enum kind is an error that is only a reason; a struct kind is an error
// with a payload, whose optional reason is a member Why. Enum values and
// reasons are of a one-byte enum and start at 1, which C++14 cannot check:
// a reason 0 would make an error without a reason; a reason belongs to one
// kind.
//
// Checks. With RESULT_H_ENABLE_CHECKS 1, a Result<T, Error> whose error nobody
// looked at aborts when it is destroyed or replaced, and has room for that
// check. When RESULT_H_ENABLE_CHECKS is not defined, it follows NDEBUG. The
// mode is that of the build of the project, as its ABI-breaking checks, for its
// library and every client: the library defines <prefix>_abi_breaking_checks_on
// or _off in one of its sources, where it defines a macro of its own that the
// configuring header turns into RESULT_H_DEFINE_CHECKS_SYMBOL right before it
// includes this file (never RESULT_H_DEFINE_CHECKS_SYMBOL itself, which another
// configuration included first would take); and, outside MSVC, every C++
// translation unit references the one of its mode, so that a mix of modes does
// not link. With MSVC, #pragma detect_mismatch refuses a mix within one image
// only. The C++ templates are also in an inline namespace of the mode,
// checks_on or checks_off, so that a function that takes a Result of the other
// mode does not link, and with MSVC, which mangles return types, one that
// returns one, also across a DLL. A client that loads the library at run time
// defines RESULT_H_NO_CHECKS_REFERENCE and looks the symbol up. Code that cling
// or clang-repl compile (__CLING__ or __CLANG_REPL__) references none and does
// not abort for an error nobody looked at, but has the layout of the mode.
//
// Growth. Code built separately from the library it talks to copes with an
// older or a newer side:
//  - Kinds and reasons keep their numbers, so new ones go to the end. A kind
//    or reason that a side does not know still shows its number: reason()
//    equals no reason that the side knows, and getAs() is null for it;
//    reasonAs() returns an unknown reason of a known kind as it is, for the
//    default of a switch. describe() of an enum kind returns a text for a
//    value that it does not name, and never asserts.
//  - A payload is plain data and only grows at its end; getAs() gives a newer
//    reader of a smaller payload null. A list in a payload is a ListView,
//    which records the size of its elements, so that they can grow too.
//  - The header of a boxed error only grows at its end: a field of version N
//    is read only if h->version >= N.
//  - Messages cross as C strings.
//
// The bits of an error, <prefix>_error:
//  - 0: no error.
//  - Bit 0 set: an error that is only a reason, the number of its kind in bits
//    1-7 and the reason in bits 8-15. Bits 16 and up are reserved: 0, and a
//    reason with any of them set is one that this side does not know. Nothing
//    is allocated.
//  - Else: a pointer to a boxed error, which starts with <prefix>_error_header.
//    Its functions belong to the library that made it, which counts the
//    references and frees it. Its producer is the function of the API that
//    returned it, set once by the library, or null.
//
// C++ sees the C part in the namespace of the configuration, so that its
// names are not at global scope there.
//
// Libraries. A boxed error must not outlive the library that made it. One
// thread looks at a Result; copies of an Error may be used from several, but
// making the message of a payload may read the project's state, which may
// allow one thread at a time. Each library keeps its own copy of the code that
// makes and frees boxes (hidden with GCC and Clang outside Windows); build the
// libraries of a project with -fvisibility-inlines-hidden or hidden
// visibility, so that libraries of different versions do not call each
// other's. A client may include this file under #pragma GCC visibility
// push(hidden); the client then includes other system headers, and the
// project's headers that pull them in, outside the push: see the standard
// headers below.
//
//===----------------------------------------------------------------------===//

// No include guard: the file is included once per configuration.

/* Parsed on its own, as tools such as clang-tidy and clangd parse a header:
   a configuration of its own, so that the whole file is parsed. */
#if !defined(RESULT_H_PREFIX) && !defined(RESULT_H_NAMESPACE) &&               \
    defined(__INCLUDE_LEVEL__) && __INCLUDE_LEVEL__ == 0
#define RESULT_H_PREFIX result_h_alone
#define RESULT_H_NAMESPACE result_h_alone
#endif

#if !defined(RESULT_H_PREFIX) || !defined(RESULT_H_NAMESPACE)
#error "include Result.h through the header of your project that configures it"
#else

/* Without the standard headers that this file includes, as with -nostdinc or
   a freestanding C library, stop at one error rather than at many. This also
   avoids one known assertion of clang-repl, for this file only: clang-repl
   asserts on a statement at file scope in a linkage specification,
   extern "C++" { int x; x = 1; }, and the recovery from the errors in the
   C++ part below makes such statements. Other code that does, in a header or
   typed in, still asserts; see llvm/llvm-project#254411. */
#ifdef __has_include
#if !__has_include(<stddef.h>) || !__has_include(<stdint.h>) ||                \
    (defined(__cplusplus) &&                                                   \
     (!__has_include(<atomic>) || !__has_include(<cstddef>) ||                 \
      !__has_include(<cstdio>) || !__has_include(<cstdlib>) ||                 \
      !__has_include(<cstring>) || !__has_include(<memory>) ||                 \
      !__has_include(<new>) ||                                                 \
      !__has_include(<string>) || !__has_include(<type_traits>) ||             \
      !__has_include(<utility>)))
#define RESULT_H_NO_STANDARD_HEADERS
#endif
#endif
#ifdef RESULT_H_NO_STANDARD_HEADERS
#undef RESULT_H_NO_STANDARD_HEADERS
#error "Result.h needs the standard headers of C, and in C++ those of C++"
#else

// NOLINTBEGIN(modernize-deprecated-headers,modernize-use-using,modernize-use-nullptr,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,cppcoreguidelines-pro-type-reinterpret-cast)
// Up to the C++ part: C, which C++ compiles too.
#include <stddef.h>
#include <stdint.h>
#ifdef _MSC_VER
#include <sal.h>
#endif

/* The macro that stays defined after this file: the version of the layout of
   <prefix>_error_header that this file makes, which a second, different
   version of this file in the same translation unit checks. */
#ifndef RESULT_H_LAYOUT_VERSION
#define RESULT_H_LAYOUT_VERSION 1U
#endif

/* The helpers below are defined for each configuration and undefined at the
   end of this file. */

/* <prefix>_N, the C name N of the configuration. */
#define RESULT_H_PASTE_(P, N) P##_##N
#define RESULT_H_PASTE(P, N) RESULT_H_PASTE_(P, N)
#define RESULT_H_NAME(N) RESULT_H_PASTE(RESULT_H_PREFIX, N)

/* For the symbol that the link-time guard of the check mode references. */
#define RESULT_H_STR_(X) #X
#define RESULT_H_STR(X) RESULT_H_STR_(X)

/* For the out-of-line functions that only the paths of an error run: never
   inlined, laid out away from the code that succeeds, and not cloned, so that
   the linker keeps one copy in a library rather than a local one per
   translation unit; Clang has no noclone. */
#if defined(__GNUC__) && !defined(__clang__)
#define RESULT_H_COLD __attribute__((noinline, noclone, cold))
#elif defined(__clang__)
#define RESULT_H_COLD __attribute__((noinline, cold))
#elif defined(_MSC_VER)
#define RESULT_H_COLD __declspec(noinline)
#else
#define RESULT_H_COLD
#endif

/* For a template that every translation unit instantiates: GCC would make a
   local clone of it in each, which the linker keeps also where it drops the
   copy of the caller. */
#if defined(__GNUC__) && !defined(__clang__)
#define RESULT_H_NOCLONE __attribute__((noclone))
#else
#define RESULT_H_NOCLONE
#endif

/* Where GCC's visibility attributes and pragma apply. */
#if (defined(__GNUC__) || defined(__clang__)) && !defined(_WIN32) &&           \
    !defined(__CYGWIN__)
#define RESULT_H_GNU_VISIBILITY 1
#else
#define RESULT_H_GNU_VISIBILITY 0
#endif

/* For what each library keeps a copy of: see Libraries at the top. */
#if RESULT_H_GNU_VISIBILITY
#define RESULT_H_HIDDEN __attribute__((visibility("hidden")))
#else
#define RESULT_H_HIDDEN
#endif

#ifdef __cplusplus
/* A function whose result must be used. */
#if __cplusplus >= 201703L || (defined(_MSVC_LANG) && _MSVC_LANG >= 201703L)
#define RESULT_H_NODISCARD [[nodiscard]]
#elif defined(__GNUC__) || defined(__clang__)
#define RESULT_H_NODISCARD __attribute__((warn_unused_result))
#elif defined(_MSC_VER)
#define RESULT_H_NODISCARD _Check_return_
#else
#define RESULT_H_NODISCARD
#endif
#if __cplusplus >= 201703L || (defined(_MSVC_LANG) && _MSVC_LANG >= 201703L)
#define RESULT_H_NODISCARD_TYPE [[nodiscard]]
#elif defined(__clang__)
#define RESULT_H_NODISCARD_TYPE [[clang::warn_unused_result]]
#else
#define RESULT_H_NODISCARD_TYPE
#endif
/* A type whose unused variables the compiler reports, as it does those of
   plain data: Reason and Result<T>, which have no check of the mode. */
#if defined(__GNUC__) || defined(__clang__)
/* The [[]] spelling: GCC 12 takes one kind of attribute in a class head. */
#define RESULT_H_WARN_UNUSED [[gnu::warn_unused]]
#else
#define RESULT_H_WARN_UNUSED
#endif
#endif

/* Another version of this file was included first in this translation unit:
   its boxes would carry the version of the first and the layout of the second.
 */
#if RESULT_H_LAYOUT_VERSION != 1U
#error "two versions of Result.h in one translation unit"
#endif

//===----------------------------------------------------------------------===//
// C part: what crosses libraries, as plain C, and what the C++ part uses of it.
//===----------------------------------------------------------------------===//

/* The check mode of this configuration, see the top of this file. */
#ifndef RESULT_H_ENABLE_CHECKS
#ifdef NDEBUG
#define RESULT_H_ENABLE_CHECKS 0
#else
#define RESULT_H_ENABLE_CHECKS 1
#endif
#endif
/* 0 or 1. The preprocessor reads a name that nobody defines as 0: the
   configuration defines the macro that it names. */
#if RESULT_H_ENABLE_CHECKS != 0 && RESULT_H_ENABLE_CHECKS != 1
#error "RESULT_H_ENABLE_CHECKS is 0 or 1"
#endif

#ifdef __cplusplus
/* C++ sees the C part in the namespace of the configuration, not at global
   scope, in the inline namespace of the check mode, see the top of this file.
 */
#if RESULT_H_ENABLE_CHECKS
#define RESULT_H_MODE_NAMESPACE checks_on
#else
#define RESULT_H_MODE_NAMESPACE checks_off
#endif
extern "C++" {
namespace RESULT_H_NAMESPACE {
inline namespace RESULT_H_MODE_NAMESPACE {
namespace detail {
#endif

/* Configures a prefix once per translation unit: a second configuration of
   the same prefix redefines this in the same namespace and mode, or in C
   before C23. In another namespace or mode, where the checks symbol is
   referenced (not with MSVC, RESULT_H_NO_CHECKS_REFERENCE or in an
   interpreter), the same mode redefines the reference and the other mode does
   not link; otherwise, in the same namespace, the first use of a name is
   ambiguous between the two mode namespaces. */
struct RESULT_H_NAME(result_h_configured) {
  int unused;
};

/* What went wrong, or 0. See the top of this file for its bits. */
typedef struct RESULT_H_NAME(error) {
  uintptr_t bits;
} RESULT_H_NAME(error);

/* The start of a boxed error. Frozen: never reordered, only grows at its end,
   and version says which fields are there. A field added in version N is
   read as h->version >= N ? h->field : its default. */
typedef struct RESULT_H_NAME(error_header) {
  uint32_t version;      /* of this layout, RESULT_H_LAYOUT_VERSION */
  uint8_t kind;          /* number in the list of the project that made it */
  uint8_t reason;        /* 0 if the kind has none */
  uint16_t payload_size; /* in bytes */
  const void* payload;
  void (*retain)(const struct RESULT_H_NAME(error_header) *);
  void (*release)(const struct RESULT_H_NAME(error_header) *);
  /* Valid while the error lives; may be several lines. */
  const char* (*message)(const struct RESULT_H_NAME(error_header) *);
  /* The function of the API that returned it, in static storage, or NULL. */
  const char* producer;
} RESULT_H_NAME(error_header);

/* Fails to compile where the layout differs from the frozen one. */
// clang-format off
typedef char RESULT_H_NAME(error_header_is_frozen)
    [offsetof(RESULT_H_NAME(error_header), payload) == 8 &&
     offsetof(RESULT_H_NAME(error_header), message) == 8 + (3 * sizeof(void*)) &&
     offsetof(RESULT_H_NAME(error_header), producer) == 8 + (4 * sizeof(void*)) &&
     sizeof(RESULT_H_NAME(error_header)) == 8 + (5 * sizeof(void*)) ? 1 : -1];
// clang-format on

/* A list in a payload: its elements one after the other, each element_size
   bytes as the library that made them knows them, so that they can grow. */
typedef struct RESULT_H_NAME(error_list) {
  const void* data;
  size_t size;
  size_t element_size;
} RESULT_H_NAME(error_list);

#ifdef __cplusplus
/* The header of a boxed error, null for no error or one that is only a
   reason. */
inline const RESULT_H_NAME(error_header) *
    RESULT_H_NAME(error_header_of)(RESULT_H_NAME(error) e) {
  if (e.bits & 1U)
    return nullptr;
  // NOLINTNEXTLINE(performance-no-int-to-ptr)
  return reinterpret_cast<const RESULT_H_NAME(error_header)*>(e.bits);
}

/* The number of its kind: 0 for no error, or for an error of no known kind;
   for a reason, whatever its reserved bits, which make it an error that this
   side does not know. */
inline unsigned RESULT_H_NAME(error_kind)(RESULT_H_NAME(error) e) {
  const RESULT_H_NAME(error_header)* h = RESULT_H_NAME(error_header_of)(e);
  return h ? h->kind : static_cast<unsigned>((e.bits >> 1) & 0x7FU);
}

using Word = RESULT_H_NAME(error);
using Header = RESULT_H_NAME(error_header);
using List = RESULT_H_NAME(error_list);
} // namespace detail
} // namespace RESULT_H_MODE_NAMESPACE
} // namespace RESULT_H_NAMESPACE
} // extern "C++"
#endif

// NOLINTEND(modernize-deprecated-headers,modernize-use-using,modernize-use-nullptr,cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays,cppcoreguidelines-pro-type-reinterpret-cast)

//===----------------------------------------------------------------------===//
// C++ part
//===----------------------------------------------------------------------===//

#ifdef __cplusplus
// Also where this file is included in an extern "C" block. The standard
// headers are included in it on purpose: outside it they would be in the
// includer's extern "C". Not what [using.headers]p3 allows, but every standard
// library we build with accepts it.
extern "C++" {
// NOLINTBEGIN(modernize-type-traits): C++14, without the _v traits of C++17.

// Default visibility for the standard headers that this file is the first to
// include: under #pragma GCC visibility push(hidden), the C library's stderr,
// fprintf and abort would be declared hidden, and the abort paths below, out
// of line where not optimized away, would not link to them. This covers the
// headers that Result.h includes; a client includes other system headers, and
// the project's headers that pull them in, outside such a push, or under
// push(default) as the GCC manual advises for system headers (Code Gen
// Options, -fvisibility).
#if RESULT_H_GNU_VISIBILITY
#pragma GCC visibility push(default)
#endif
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory> // std::addressof
#include <new>    // IWYU pragma: keep: placement new
#include <string>
#include <type_traits>
#include <utility>
#if RESULT_H_GNU_VISIBILITY
#pragma GCC visibility pop
#endif

// The link-time guard of the check mode, see the top of this file.
#if RESULT_H_ENABLE_CHECKS
#define RESULT_H_CHECKS_SYMBOL RESULT_H_NAME(abi_breaking_checks_on)
#define RESULT_H_CHECKS_REF RESULT_H_NAME(abi_breaking_checks_on_ref)
#else
#define RESULT_H_CHECKS_SYMBOL RESULT_H_NAME(abi_breaking_checks_off)
#define RESULT_H_CHECKS_REF RESULT_H_NAME(abi_breaking_checks_off_ref)
#endif
// Code that cling or clang-repl compiles references no guard symbol: the
// library may be loaded locally (cppyy loads CppInterOp with RTLD_LOCAL), so
// that a reference from that code would not resolve when it is materialized.
// It has the layout of the mode of the headers it finds.
#if defined(RESULT_H_DEFINE_CHECKS_SYMBOL) && !defined(__CLANG_REPL__) &&      \
    !defined(__CLING__)
// Defined once, in the library of the project, and exported, so that a client
// that loads the library at run time can look it up.
#if defined(_WIN32) || defined(__CYGWIN__)
extern "C" __declspec(dllexport) const int RESULT_H_CHECKS_SYMBOL;
#else
extern "C" __attribute__((visibility("default")))
const int RESULT_H_CHECKS_SYMBOL;
#endif
// Only where opted in. NOLINTNEXTLINE(misc-definitions-in-headers)
extern "C" const int RESULT_H_CHECKS_SYMBOL = RESULT_H_ENABLE_CHECKS;
#endif
#if defined(_MSC_VER) && !defined(__CLANG_REPL__) && !defined(__CLING__)
#pragma detect_mismatch(RESULT_H_STR(RESULT_H_NAME(abi_breaking_checks)),      \
                        RESULT_H_STR(RESULT_H_ENABLE_CHECKS))
#elif RESULT_H_GNU_VISIBILITY && !defined(__CLANG_REPL__) &&                   \
    !defined(__CLING__) &&                                                     \
    (defined(RESULT_H_DEFINE_CHECKS_SYMBOL) ||                                 \
     !defined(RESULT_H_NO_CHECKS_REFERENCE))
extern "C" {
#ifndef RESULT_H_DEFINE_CHECKS_SYMBOL
// Default visibility, as the definition: a client that includes this under
// #pragma GCC visibility push(hidden) still links to the library's symbol, and
// to the C library where this file is the first to include it, see above.
extern __attribute__((visibility("default"))) const int RESULT_H_CHECKS_SYMBOL;
#endif
// One per shared library, as the linker keeps one of the weak definitions:
// the reference that fails to link or load.
// NOLINTBEGIN(misc-definitions-in-headers)
// For retain below; it also covers the other attributes of the reference,
// which do not depend on the configuration.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wattributes"
#endif
// Only on ELF. GCC knows the attribute also where it cannot keep a section (an
// assembler without SHF_GNU_RETAIN, before binutils 2.36), and ignores it
// there with a warning, which -Werror would make an error in every client:
// the reference then only loses its protection from --gc-sections.
#if defined(__ELF__) && defined(__has_attribute)
#if __has_attribute(retain)
__attribute__((retain))
#endif
#endif
extern const int* const RESULT_H_CHECKS_REF
    __attribute__((weak, used, visibility("hidden"))) = &RESULT_H_CHECKS_SYMBOL;
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
// NOLINTEND(misc-definitions-in-headers)
}
#elif (defined(__GNUC__) || defined(__clang__)) && !defined(__CLANG_REPL__) && \
    !defined(__CLING__) &&                                                     \
    (defined(RESULT_H_DEFINE_CHECKS_SYMBOL) ||                                 \
     !defined(RESULT_H_NO_CHECKS_REFERENCE))
// MinGW and Cygwin: auto-import resolves the reference also in a DLL.
#ifndef RESULT_H_DEFINE_CHECKS_SYMBOL
extern "C" const int RESULT_H_CHECKS_SYMBOL;
#endif
// NOLINTNEXTLINE(misc-definitions-in-headers)
__attribute__((used)) static const int* const RESULT_H_CHECKS_REF =
    &RESULT_H_CHECKS_SYMBOL;
#endif
#undef RESULT_H_CHECKS_SYMBOL
#undef RESULT_H_CHECKS_REF

namespace RESULT_H_NAMESPACE {
// The mode is in the mangled name of every type, see the top of this file.
inline namespace RESULT_H_MODE_NAMESPACE {

/// A list in a payload: elements one after the other, each the size that the
/// library that made them knows, so that an element can grow at its end. A
/// reader of a larger element than the list has gets null from at() and sees
/// no elements when iterating; size() still says how many there are.
template <typename T> class ListView {
  detail::List L{nullptr, 0, sizeof(T)};

public:
  /// Iterates over the elements, as pointers, for a range-for; it is no
  /// standard iterator, for the algorithms.
  class iterator {
    const ListView* V;
    size_t I;

  public:
    iterator(const ListView* View, size_t Index) : V(View), I(Index) {}
    const T* operator*() const { return V->at(I); }
    iterator& operator++() {
      ++I;
      return *this;
    }
    bool operator==(const iterator& O) const { return I == O.I; }
    bool operator!=(const iterator& O) const { return I != O.I; }
  };

  /// What the payload of an error stores; \p Data lives as long as the error.
  static ListView of(const T* Data, size_t Size) {
    ListView V;
    V.L.data = Data;
    V.L.size = Size;
    return V;
  }
  RESULT_H_NODISCARD size_t size() const { return L.size; }
  RESULT_H_NODISCARD bool empty() const { return L.size == 0; }
  /// Element \p I, or null if there is none or the list has smaller elements.
  const T* at(size_t I) const {
    if (I >= L.size || L.element_size < sizeof(T))
      return nullptr;
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): to C.
    return reinterpret_cast<const T*>(static_cast<const char*>(L.data) +
                                      (I * L.element_size));
  }
  iterator begin() const { return {this, 0}; }
  iterator end() const {
    return {this, L.element_size < sizeof(T) ? 0 : L.size};
  }
};

namespace detail {
/// Whether \p Bits is a boxed error: not 0, and not only a reason. Without a
/// branch, so that the static analyzer can inline it at any call depth: the
/// result of a call that it does not inline is unknown, and with it the
/// analyzer reported a null Header in releaseBox.
inline bool isBox(uintptr_t Bits) noexcept {
  return (Bits != 0) & ((Bits & 1U) == 0);
}
/// Takes and drops one reference to the boxed error \p Bits. Out of line and
/// cold, so that the copies and destructors of Error and Result, which are
/// inlined everywhere, only test the word and call these on the path of an
/// error, rather than call through the header there.
RESULT_H_COLD inline void retainBox(uintptr_t Bits) noexcept {
  // NOLINTNEXTLINE(performance-no-int-to-ptr,cppcoreguidelines-pro-type-reinterpret-cast)
  const auto* H = reinterpret_cast<const Header*>(Bits);
  H->retain(H);
}
RESULT_H_COLD inline void releaseBox(uintptr_t Bits) noexcept {
  // NOLINTNEXTLINE(performance-no-int-to-ptr,cppcoreguidelines-pro-type-reinterpret-cast)
  const auto* H = reinterpret_cast<const Header*>(Bits);
  H->release(H);
}
/// One more reference to the error \p Bits; returns \p Bits.
inline uintptr_t retain(uintptr_t Bits) noexcept {
  if (isBox(Bits))
    retainBox(Bits);
  return Bits;
}
/// Drops one reference to the error \p Bits.
inline void release(uintptr_t Bits) noexcept {
  if (isBox(Bits))
    releaseBox(Bits);
}
} // namespace detail

namespace detail {
/// The message of an error that this side cannot describe.
inline const char* unknownMessage() noexcept { return "unknown error"; }

template <typename T, typename = void> struct ReasonOf {
  using type = void;
};
template <typename T>
struct ReasonOf<T, decltype(static_cast<void>(std::declval<T>().Why))> {
  using type = std::decay_t<decltype(std::declval<T>().Why)>;
};

template <bool...> struct Bools {};
template <bool... Bs>
using AllOf = std::is_same<Bools<true, Bs...>, Bools<Bs..., true>>;

template <typename R>
struct IsByteEnum
    : std::integral_constant<bool, std::is_enum<R>::value && sizeof(R) == 1> {};
template <> struct IsByteEnum<void> : std::true_type {};

/// An enum kind is stored in one byte; a payload kind is not an enum.
template <typename T>
struct IsByteEnumIfEnum
    : std::integral_constant<bool, !std::is_enum<T>::value || sizeof(T) == 1> {
};

/// The enum that holds the reasons of a kind: the kind itself, or the Why of
/// a payload; void if it has none.
template <typename T>
using ReasonsOf =
    std::conditional_t<std::is_enum<T>::value, T, typename ReasonOf<T>::type>;

template <typename R, typename... Rs>
using Occurs =
    std::integral_constant<bool, !AllOf<!std::is_same<R, Rs>::value...>::value>;
template <typename... Rs> struct Distinct : std::true_type {};
template <typename R, typename... Rs>
struct Distinct<R, Rs...>
    : std::integral_constant<bool, (std::is_void<R>::value ||
                                    !Occurs<R, Rs...>::value) &&
                                       Distinct<Rs...>::value> {};
/// As Distinct, also for void: no type is listed twice.
template <typename... Ts> struct AllDistinct : std::true_type {};
template <typename T, typename... Ts>
struct AllDistinct<T, Ts...>
    : std::integral_constant<bool, !Occurs<T, Ts...>::value &&
                                       AllDistinct<Ts...>::value> {};

} // namespace detail

/// The list of the errors of a project, see above.
template <typename... Ts> struct Kinds {
  static_assert(sizeof...(Ts) < 128,
                "the number of a kind has 7 bits, and 0 means no error");
  static_assert(
      detail::AllOf<detail::IsByteEnum<
          typename detail::ReasonOf<Ts>::type>::value...>::value,
      "the Why of a payload is an enum whose underlying type is one byte");
  static_assert(detail::AllOf<detail::IsByteEnumIfEnum<Ts>::value...>::value,
                "an enum kind has an underlying type of one byte");
  static_assert(detail::Distinct<detail::ReasonsOf<Ts>...>::value,
                "a reason belongs to one kind only");
  static_assert(detail::AllDistinct<Ts...>::value, "a kind is listed once");
};

template <typename ErrorsT> class Error;
template <typename ErrorsT> class Reason;
namespace detail {
template <typename ErrorsT> class ReasonView;
} // namespace detail
/// A T, or the error E that explains why there is none: a Reason, see
/// Result<T, Reason<ErrorsT>>, or an Error, see Result<T, Error<ErrorsT>>.
template <typename T, typename E> class Result;

template <typename R> class Maybe;
namespace detail {
template <typename ErrorsT, typename R>
Maybe<R> reasonAsOf(uintptr_t Bits) noexcept;
} // namespace detail

/// A reason R, or none: what reasonAs<R>() returns. One byte, as R, since a
/// reason starts at 1 and 0 is none; the same type in every standard, as
/// C++14 has no std::optional.
template <typename R> class Maybe {
  static_assert(std::is_enum<R>::value, "a Maybe holds a reason");
  template <typename ErrorsT, typename T>
  friend Maybe<T> detail::reasonAsOf(uintptr_t Bits) noexcept;

  R V{};
  explicit Maybe(R X) noexcept : V(X) {}

public:
  Maybe() = default;
  explicit operator bool() const noexcept { return V != R{}; }
  /// The reason; R() if there is none.
  R operator*() const noexcept { return V; }
};

namespace detail {

/// Whether T is kind First, or the reason of its payload.
template <typename T, typename First>
using IsKindOrItsReason = std::integral_constant<
    bool, std::is_same<T, First>::value ||
              std::is_same<T, typename ReasonOf<First>::type>::value>;
/// The place in the list of T, or of the payload that has T as its reason.
/// Starts at 1; 0 if there is none.
template <typename T, typename KindsT> struct PlaceOf;
template <typename T>
struct PlaceOf<T, Kinds<>> : std::integral_constant<uint8_t, 0> {};
/// The place of T in a list after one more kind: 0 stays 0.
constexpr uint8_t placeAfterOneMore(uint8_t Place) {
  return Place != 0 ? static_cast<uint8_t>(Place + 1) : 0;
}
template <typename T, typename First, typename... Rest>
struct PlaceOf<T, Kinds<First, Rest...>>
    : std::integral_constant<
          uint8_t, IsKindOrItsReason<T, First>::value
                       ? 1
                       : placeAfterOneMore(PlaceOf<T, Kinds<Rest...>>::value)> {
};
/// The number of kind T, or of the kind whose reason T is, in KindsT: its
/// place; 0 if there is none.
template <typename T, typename KindsT> using NumberOf = PlaceOf<T, KindsT>;

template <typename T, typename ErrorsT>
using EnableIfReason =
    std::enable_if_t<std::is_enum<T>::value &&
                         NumberOf<T, typename ErrorsT::Kinds>::value != 0,
                     int>;

// The text for an error without a payload.
template <typename T>
std::enable_if_t<std::is_enum<T>::value, std::string> describeAs(uint8_t R) {
  return describe(static_cast<T>(R));
}
template <typename T>
std::enable_if_t<!std::is_enum<T>::value, std::string> describeAs(uint8_t) {
  return unknownMessage();
}
inline std::string describeReason(Kinds<> /*L*/, unsigned /*Number*/,
                                  uint8_t /*R*/) {
  return unknownMessage();
}
template <typename First, typename... Rest>
RESULT_H_NOCLONE std::string describeReason(Kinds<First, Rest...> /*L*/,
                                            unsigned Number, uint8_t R) {
  return Number == 1 ? describeAs<First>(R)
                     : describeReason(Kinds<Rest...>(), Number - 1, R);
}

struct NoOwner {};

template <typename T> struct DependentFalse : std::false_type {};

/// Whether T is one of the kinds of KindsT, rather than the reason of one;
/// false for the list of another configuration.
template <typename T, typename KindsT> struct IsKindIn : std::false_type {};
template <typename T, typename... Ts>
struct IsKindIn<T, Kinds<Ts...>> : Occurs<T, Ts...> {};

// A word is the one uintptr_t that an Error, a Reason or the error of a
// Result holds, and that crosses libraries as <prefix>_error (Word); 0 is
// success. Its bits, as at the top of this file:
//  - bit 0 set: a reason without a box. Bits 1-7 are the number of its kind,
//    its place in ErrorsT::Kinds counted from 1; bits 8-15 the reason; the
//    bits above are reserved: 0, or set in a word that no reason decodes
//    from, such as MisuseWord's.
//  - bit 0 clear, not 0: an aligned pointer to the Header of a boxed payload.
// reasonWord makes the word of a reason, wordOf reads the word out of a
// Reason, and toWord wraps a word in the C struct, Word.

/// The word of the reason \p R; its reserved bits are 0.
template <typename ErrorsT, typename ReasonT>
constexpr uintptr_t reasonWord(ReasonT R) noexcept {
  return (static_cast<uintptr_t>(static_cast<uint8_t>(R)) << 8) |
         (static_cast<uintptr_t>(
              NumberOf<ReasonT, typename ErrorsT::Kinds>::value)
          << 1) |
         1U;
}

/// The reason R in the word \p Bits of a Reason; none if the word is of
/// another kind, has no reason, or is success.
template <typename ErrorsT, typename R>
Maybe<R> reasonAsOf(uintptr_t Bits) noexcept {
  // A reason that a newer library added is out of the range of R, whose
  // underlying type is fixed and holds it.
  // NOLINTBEGIN(clang-analyzer-optin.core.EnumCastOutOfRange)
  return (Bits & ~uintptr_t{0xFF00}) == reasonWord<ErrorsT>(R{})
             ? Maybe<R>(static_cast<R>(Bits >> 8))
             : Maybe<R>();
  // NOLINTEND(clang-analyzer-optin.core.EnumCastOutOfRange)
}

/// The word that a Result<T, Error> holds for Error::success(), a misuse:
/// the reason ErrorsT::Misuse if the configuration names one, else a word
/// with a reserved bit set, whose text is that of an unknown error. No
/// reason decodes from it: reasonWord sets bits 0 to 15 only, reasonAsOf
/// compares every bit but the reason's, and describeWord takes any bit
/// above 15 for an unknown error.
template <typename ErrorsT, typename = void> struct MisuseWord {
  static constexpr uintptr_t value = (uintptr_t{1} << 16) | 1U;
};
template <typename ErrorsT>
struct MisuseWord<ErrorsT, decltype(void(ErrorsT::Misuse))> {
  static constexpr uintptr_t value = reasonWord<ErrorsT>(ErrorsT::Misuse);
};

/// The word of the Reason \p R: one word of plain data.
template <typename ReasonT> uintptr_t wordOf(const ReasonT& R) noexcept {
  static_assert(std::is_trivially_copyable<ReasonT>::value &&
                    sizeof(ReasonT) == sizeof(uintptr_t),
                "a Reason is one word of plain data");
  uintptr_t Bits = 0;
  std::memcpy(&Bits, &R, sizeof(Bits));
  return Bits;
}
/// The text of the reason \p Bits: of the kind of its number in ErrorsT, or
/// unknown if a reserved bit is set.
template <typename ErrorsT>
RESULT_H_NOCLONE std::string describeWord(uintptr_t Bits) {
  if ((Bits >> 16) != 0)
    return unknownMessage();
  return describeReason(typename ErrorsT::Kinds(),
                        static_cast<unsigned>((Bits >> 1) & 0x7FU),
                        static_cast<uint8_t>(Bits >> 8));
}

/// Whether E is an error that may have a payload, of ErrorsT: an Error, a
/// Result<T, Error>, a payload kind or the reason() of one of those. A Reason
/// is never made from one implicitly, to say why it does not compile; nor
/// from the reason of a payload kind, see Reason(ReasonT).
template <typename E, typename ErrorsT> struct IsWide {
  static constexpr bool value =
      std::is_same<E, Error<ErrorsT>>::value ||
      std::is_same<E, ReasonView<ErrorsT>>::value ||
      (std::is_class<E>::value && !std::is_same<E, Reason<ErrorsT>>::value &&
       IsKindIn<E, typename ErrorsT::Kinds>::value);
};
template <typename T, typename ErrorsT>
struct IsWide<Result<T, Error<ErrorsT>>, ErrorsT> {
  static constexpr bool value = true;
};
template <typename E, typename ErrorsT>
using EnableIfWide =
    std::enable_if_t<IsWide<std::decay_t<E>, ErrorsT>::value, int>;

inline Word toWord(uintptr_t Bits) {
  Word E;
  E.bits = Bits;
  return E;
}

/// The text of a payload: describe(P, O), where the project gives the owner
/// O of its storage too, as to check that what P refers to still exists; else
/// describe(P).
template <typename PayloadT, typename OwnerT>
auto describeBox(const PayloadT& P, const OwnerT& O,
                 int) -> decltype(describe(P, O)) {
  return describe(P, O);
}
template <typename PayloadT, typename OwnerT>
std::string describeBox(const PayloadT& P, const OwnerT& /*O*/, long) {
  return describe(P);
}

// NOLINTBEGIN(cppcoreguidelines-owning-memory): the text that a box keeps.
/// The string in \p Slot, made by \p Make on first use. Threads that race
/// each make it; one wins, the rest drop theirs.
template <typename F>
const char* cachedText(std::atomic<std::string*>& Slot, F Make) {
  std::string* S = Slot.load(std::memory_order_acquire);
  if (!S) {
    auto* New = new std::string(Make());
    if (Slot.compare_exchange_strong(S, New, std::memory_order_acq_rel,
                                     std::memory_order_acquire))
      S = New;
    else
      delete New;
  }
  return S->c_str();
}
// NOLINTEND(cppcoreguidelines-owning-memory)

/// A boxed error. The header comes first, so that a Header* is a Box*: the
/// first member, at offset 0, as no ABI pads before it; with an OwnerT that
/// is not standard-layout the standard does not promise it. Its
/// constructor puts its functions into the header: those of the library that
/// makes it, which is why it is hidden.
// NOLINTBEGIN(cppcoreguidelines-owning-memory,cppcoreguidelines-pro-type-reinterpret-cast)
// The box counts its references and frees itself.
template <typename PayloadT, typename OwnerT> struct RESULT_H_HIDDEN Box {
  Header H;
  PayloadT Payload;
  OwnerT Owner;
  mutable std::atomic<uint32_t> Refs{1U};
  // Made on first use: describe() may be costly, and an error is often only
  // tested for its kind.
  mutable std::atomic<std::string*> Message{nullptr};

  Box(const PayloadT& P, OwnerT O, uint8_t Number, uint8_t Reason)
      : H(), Payload(P), Owner(std::move(O)) {
    H.version = RESULT_H_LAYOUT_VERSION;
    H.kind = Number;
    H.reason = Reason;
    H.payload_size = static_cast<uint16_t>(sizeof(PayloadT));
    H.payload = &Payload;
    H.retain = &retain;
    H.release = &release;
    H.message = &message;
  }
  Box(const Box&) = delete;
  Box(Box&&) = delete;
  Box& operator=(const Box&) = delete;
  Box& operator=(Box&&) = delete;
  ~Box() { delete Message.load(std::memory_order_acquire); }

  static const Box* get(const Header* H) {
    return reinterpret_cast<const Box*>(H);
  }
  static void retain(const Header* H) {
    get(H)->Refs.fetch_add(1, std::memory_order_relaxed);
  }
  static void release(const Header* H) {
    if (get(H)->Refs.fetch_sub(1, std::memory_order_acq_rel) == 1)
      delete get(H);
  }
  static const char* message(const Header* H) {
    const Box* B = get(H);
    return cachedText(B->Message,
                      [B] { return describeBox(B->Payload, B->Owner, 0); });
  }
};
// NOLINTEND(cppcoreguidelines-owning-memory,cppcoreguidelines-pro-type-reinterpret-cast)

template <typename T>
auto getReason(const T& P, int) -> decltype(static_cast<uint8_t>(P.Why)) {
  return static_cast<uint8_t>(P.Why);
}
template <typename T> uint8_t getReason(const T&, long) { return 0; }

/// Hands an Error to its word and back, for tests, and the C API that
/// follows; see Error and Reason.
struct Access;
/// Access::adopt(), for a template that is defined before Access is.
template <typename ErrorT> ErrorT adoptWord(Word W) noexcept;
} // namespace detail

/// What went wrong, or nothing. One word, the same as <prefix>_error. Copies
/// as a shared_ptr: a copy is another reference to the same box.
template <typename ErrorsT> class RESULT_H_NODISCARD_TYPE Error {
  using KindsT = typename ErrorsT::Kinds;
  using Header = detail::Header;
  friend struct detail::Access;
  static_assert(sizeof(KindsT) != 0, "checks the list of kinds");

  uintptr_t Bits = 0;
  static_assert(alignof(Header) > 1, "bit 0 of a pointer is free");

  RESULT_H_NODISCARD const Header* header() const {
    return detail::RESULT_H_NAME(error_header_of)(detail::toWord(Bits));
  }
  template <typename ReasonT> static uintptr_t encode(ReasonT R) noexcept {
    return detail::reasonWord<ErrorsT>(R);
  }
  // The functions of a box are those of the library that makes it.
  template <typename PayloadT, typename OwnerT>
  RESULT_H_HIDDEN static Error box(const PayloadT& Payload, OwnerT Owner) {
    static_assert(!std::is_enum<PayloadT>::value,
                  "an enum kind is only a reason: make the Error from it; "
                  "the Why of a payload goes in the payload");
    static_assert(std::is_trivially_copyable<PayloadT>::value &&
                      std::is_standard_layout<PayloadT>::value &&
                      sizeof(PayloadT) <= UINT16_MAX,
                  "a payload is plain data");
    using BoxT = detail::Box<PayloadT, OwnerT>;
    // C++14 new does not align beyond max_align_t, also for the owner.
    static_assert(alignof(BoxT) <= alignof(std::max_align_t),
                  "a payload and its owner are not over-aligned");
    // NOLINTBEGIN(cppcoreguidelines-owning-memory,cppcoreguidelines-pro-type-reinterpret-cast)
    // The box frees itself, see Box; the word of a box is its address.
    auto* B = new BoxT(Payload, std::move(Owner), numberOf<PayloadT>(),
                       detail::getReason(Payload, 0));
    Error E;
    E.Bits = reinterpret_cast<uintptr_t>(&B->H);
    // NOLINTEND(cppcoreguidelines-owning-memory,cppcoreguidelines-pro-type-reinterpret-cast)
    return E;
  }

  // The C form, see detail::Access. adopt() takes over the reference that
  // \p E holds; release() hands its own over, and the error is empty
  // afterwards; get() lends it.
  static Error adopt(detail::Word E) noexcept {
    Error R;
    R.Bits = E.bits;
    return R;
  }
  RESULT_H_NODISCARD detail::Word release() noexcept {
    return detail::toWord(std::exchange(Bits, 0));
  }
  RESULT_H_NODISCARD detail::Word get() const { return detail::toWord(Bits); }

  // No error is spelled success(), so that `return {};` does not read as one.
  Error() = default;

public:
  /// The number of a kind, which detail::<prefix>_error_kind() gives.
  template <typename T> static constexpr uint8_t numberOf() {
    static_assert(detail::NumberOf<T, KindsT>::value != 0,
                  "T is not in the Kinds of this project");
    return detail::NumberOf<T, KindsT>::value;
  }

  /// No error, as llvm::Error::success().
  static Error success() noexcept { return Error(); }

  /// An error that is only a reason, of an enum kind.
  template <typename ReasonT, detail::EnableIfReason<ReasonT, ErrorsT> = 0>
  Error(ReasonT R) noexcept : Bits(encode(R)) {
    static_assert(detail::IsKindIn<ReasonT, KindsT>::value,
                  "the reason of a kind with a payload is not an error: make "
                  "the payload");
  }

  /// Widens a Reason: the same word.
  Error(Reason<ErrorsT> R) noexcept : Bits(detail::wordOf(R)) {}

  /// An error with a payload. \p Owner lives as long as the error, for what the
  /// payload points to, and is moved into the box after \p Payload is made:
  /// what it points to must not move with it, as heap storage does not.
  template <typename PayloadT, typename OwnerT = detail::NoOwner>
  RESULT_H_HIDDEN static Error make(const PayloadT& Payload,
                                    OwnerT Owner = {}) {
    return box(Payload, std::move(Owner));
  }

  /// Another reference to the same error.
  Error(const Error& O) noexcept : Bits(detail::retain(O.Bits)) {}
  Error(Error&& O) noexcept : Bits(std::exchange(O.Bits, 0)) {}
  Error& operator=(const Error& O) noexcept {
    const uintptr_t Old = std::exchange(Bits, detail::retain(O.Bits));
    detail::release(Old);
    return *this;
  }
  Error& operator=(Error&& O) noexcept {
    if (this != &O)
      detail::release(std::exchange(Bits, std::exchange(O.Bits, 0)));
    return *this;
  }
  ~Error() { detail::release(Bits); }

  /// True if there is an error, like llvm::Error.
  explicit operator bool() const noexcept { return Bits != 0; }

  /// The reason, of an error with or without a payload, to compare with one:
  /// E.reason() == LookupError::NotFound. Of a payload, its Why, or no reason
  /// of its kind if it has none; none for no error. It is not a Reason: to
  /// keep the reason, keep the Error.
  RESULT_H_NODISCARD detail::ReasonView<ErrorsT> reason() const noexcept {
    if ((Bits & 1U) != 0)
      return detail::ReasonView<ErrorsT>(Bits);
    const Header* H = header();
    if (!H)
      return detail::ReasonView<ErrorsT>(0);
    // A kind that a word cannot hold, from a foreign producer: a reserved
    // bit, so that it equals no reason.
    if (H->kind > 0x7FU)
      return detail::ReasonView<ErrorsT>(uintptr_t{1} << 16 | 1U);
    return detail::ReasonView<ErrorsT>(
        (static_cast<uintptr_t>(H->reason) << 8) |
        (static_cast<uintptr_t>(H->kind) << 1) | 1U);
  }
  /// The reason if it is of kind R, see Reason::reasonAs().
  template <typename R, detail::EnableIfReason<R, ErrorsT> = 0>
  RESULT_H_NODISCARD Maybe<R> reasonAs() const noexcept {
    return reason().template reasonAs<R>();
  }

  /// The payload if it is one of this type, else null. Lives as long as the
  /// error.
  template <typename PayloadT> const PayloadT* getAs() const& {
    static_assert(!std::is_enum<PayloadT>::value,
                  "getAs() takes a payload kind; reasonAs() takes a reason");
    const Header* H = header();
    if (!H || H->kind != numberOf<PayloadT>() ||
        H->payload_size < sizeof(PayloadT))
      return nullptr;
    return static_cast<const PayloadT*>(H->payload);
  }
  template <typename PayloadT> const PayloadT* getAs() const&& = delete;

  /// The function of the API that returned it, in static storage; null for
  /// no error and for one that is only a reason, which has no box.
  RESULT_H_NODISCARD const char* producer() const {
    const Header* H = header();
    return H ? H->producer : nullptr;
  }

  /// The error as text for a user; may have several lines.
  RESULT_H_NODISCARD std::string message() const {
    if (Bits == 0)
      return std::string();
    if (const Header* H = header()) {
      const char* M = H->message ? H->message(H) : nullptr;
      return M ? M : detail::unknownMessage();
    }
    return detail::describeWord<ErrorsT>(Bits);
  }
};

namespace detail {
/// What error() lends for a Result without an error. Hidden, so that GCC does
/// not make Value a unique symbol.
template <typename ErrorT> struct RESULT_H_HIDDEN NoError {
  static const ErrorT Value;
};
template <typename ErrorT>
const ErrorT NoError<ErrorT>::Value = ErrorT::success();

/// Prints \p Msg and the message of \p E, and aborts. Out of line and cold,
/// as retainBox(), so that value() and the checks only test for an error, and
/// the text of an error that is only a reason, describe() of every kind, is
/// made in one copy per library rather than in each caller.
template <typename ErrorsT>
[[noreturn]] RESULT_H_COLD RESULT_H_HIDDEN void abortOn(const Error<ErrorsT>& E,
                                                        const char* Msg) {
  const char* P = E.producer();
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): no <iostream> here.
  std::fprintf(stderr, "%s%s%s%s: %s\n", Msg, P ? " (returned by " : "",
               P ? P : "", P ? ")" : "", E.message().c_str());
  std::abort();
}

/// Aborts: a Result<T, Error> made from Error::success() has no value.
[[noreturn]] RESULT_H_COLD RESULT_H_HIDDEN inline void abortOnSuccess() {
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): as abortOn().
  std::fprintf(stderr, "A Result<T, Error> made from Error::success() has "
                       "no value\n");
  std::abort();
}

/// What Result<T, Error> and Result<void, Error> have in common. With the
/// checks of the configuration, an error that nobody looked at aborts the
/// program, and a Result has a flag for that; without, it has none.
template <typename Derived, typename ErrorsT> class ResultBase {
  using ErrorT = Error<ErrorsT>;

#if RESULT_H_ENABLE_CHECKS
  mutable bool Unchecked = true;
#endif

protected:
#if RESULT_H_ENABLE_CHECKS
  // A copy has to be looked at as its source; the obligation of a moved one
  // moves on.
  ResultBase(const ResultBase&) noexcept = default;
  ResultBase(ResultBase&& O) noexcept : Unchecked(O.Unchecked) {
    O.Unchecked = false;
  }
  void markChecked() const noexcept { Unchecked = false; }
#else
  ResultBase(const ResultBase&) noexcept = default;
  ResultBase(ResultBase&& /*O*/) noexcept {}
  void markChecked() const noexcept {}
#endif
  ResultBase() = default;
  ~ResultBase() = default;

  /// Null on success.
  const ErrorT* look() const noexcept {
    markChecked();
    return static_cast<const Derived*>(this)->getError();
  }
  void expectLookedAt() const noexcept {
#if RESULT_H_ENABLE_CHECKS && !defined(__CLANG_REPL__) && !defined(__CLING__)
    if (!Unchecked)
      return;
    if (const ErrorT* E = look())
      abortOn(*E, "Result destroyed without a check for its error, which "
                  "ignore() would allow");
#endif
  }

public:
  ResultBase& operator=(const ResultBase&) = delete;
  ResultBase& operator=(ResultBase&&) = delete;

  RESULT_H_NODISCARD bool ok() const noexcept { return look() == nullptr; }
  void ignore() const noexcept { markChecked(); }

  /// The error; empty on success. return R.error(); passes it on.
  const ErrorT& error() const& noexcept {
    const ErrorT* E = look();
    return E ? *E : NoError<ErrorT>::Value;
  }
  /// The error of a temporary, moved out of it: f().error().
  ErrorT error() && noexcept {
    auto* E = const_cast<ErrorT*>(look());
    return E ? std::move(*E) : ErrorT::success();
  }

  // As in Error.
  RESULT_H_NODISCARD ReasonView<ErrorsT> reason() const noexcept {
    const ErrorT* E = look();
    return E ? E->reason() : ReasonView<ErrorsT>();
  }
  template <typename R, EnableIfReason<R, ErrorsT> = 0>
  RESULT_H_NODISCARD Maybe<R> reasonAs() const noexcept {
    return reason().template reasonAs<R>();
  }
  template <typename PayloadT> const PayloadT* getAs() const& {
    const ErrorT* E = look();
    return E ? E->template getAs<PayloadT>() : nullptr;
  }
  template <typename PayloadT> const PayloadT* getAs() const&& = delete;
  RESULT_H_NODISCARD std::string message() const { return error().message(); }
};
} // namespace detail

// NOLINTBEGIN(cppcoreguidelines-pro-type-union-access): the union is the
// storage of the value or the error, as in a variant.
/// A T, or the Error that explains why there is none. T is not a reference:
/// a Result of a reference is a Result of a pointer.
template <typename T, typename ErrorsT>
class RESULT_H_NODISCARD_TYPE Result<T, Error<ErrorsT>> final
    : public detail::ResultBase<Result<T, Error<ErrorsT>>, ErrorsT> {
  static_assert(!std::is_reference<T>::value,
                "Result<T&> is not supported: use Result<T*>");
  // operator= destroys and re-creates the value in place.
  static_assert(!std::is_const<T>::value,
                "Result<const T> is not supported: use const Result<T>");
  using Base = detail::ResultBase<Result<T, Error<ErrorsT>>, ErrorsT>;
  using ErrorT = Error<ErrorsT>;
  friend Base;

  bool HasError = false;
  union {
    T Value;
    ErrorT Err;
  };

  const ErrorT* getError() const noexcept { return HasError ? &Err : nullptr; }
  void expectValue() const {
    if (const ErrorT* E = this->look())
      detail::abortOn(*E, "No value in a Result that has an error");
  }

public:
  /// A success that holds T(); explicit, so that `return {};` does not
  /// compile.
  explicit Result() noexcept(std::is_nothrow_default_constructible<T>::value)
      : Value() {}
  Result(T V) noexcept(std::is_nothrow_move_constructible<T>::value)
      : Value(std::move(V)) {}
  /// An error. Error::success() here is a misuse, as for any T: it aborts
  /// with the checks; without them, the Result holds the misuse reason of the
  /// configuration (see MisuseWord), never a T.
  Result(ErrorT E) noexcept : HasError(true) {
    if (static_cast<bool>(E)) {
      new (&Err) ErrorT(std::move(E));
      return;
    }
#if RESULT_H_ENABLE_CHECKS
    detail::abortOnSuccess();
#endif
    new (&Err) ErrorT(detail::adoptWord<ErrorT>(
        detail::toWord(detail::MisuseWord<ErrorsT>::value)));
  }
  template <typename ReasonT, detail::EnableIfReason<ReasonT, ErrorsT> = 0>
  Result(ReasonT R) noexcept : HasError(true), Err(R) {}
  /// Widens a Reason; success() is a misuse, as for Error::success().
  Result(Reason<ErrorsT> R) noexcept : Result(ErrorT(R)) {}
  /// Widens a Result<T>.
  Result(Result<T, Reason<ErrorsT>> N) noexcept(
      std::is_nothrow_move_constructible<T>::value)
      : HasError(!N.ok()) {
    if (HasError)
      new (&Err) ErrorT(N.error());
    else
      new (&Value) T(std::move(N).value());
  }

  Result(const Result& O) noexcept(std::is_nothrow_copy_constructible<T>::value)
      : Base(O), HasError(O.HasError) {
    if (HasError)
      new (&Err) ErrorT(O.Err);
    else
      new (&Value) T(O.Value);
  }
  // Takes the error over: O keeps no value and no error, and does not turn
  // into a success.
  Result(Result&& O) noexcept(std::is_nothrow_move_constructible<T>::value)
      : Base(std::move(O)), HasError(O.HasError) {
    if (HasError)
      new (&Err) ErrorT(std::move(O.Err));
    else
      new (&Value) T(std::move(O.Value));
  }
  ~Result() {
    this->expectLookedAt();
    if (HasError)
      Err.~ErrorT();
    else
      Value.~T();
  }
  /// Replaces the result, to retry: R = f(); O is moved out first, as *this
  /// may own it (R = std::move(R.value()->Next)); then the old result is
  /// destroyed, with the check of its destructor. A move or a copy of T that
  /// throws would leave *this destroyed, so it terminates instead.
  Result& operator=(Result&& O) noexcept {
    if (this != &O) {
      Result Taken(std::move(O));
      this->~Result();
      new (this) Result(std::move(Taken));
    }
    return *this;
  }
  Result& operator=(const Result& O) noexcept {
    if (this != &O)
      *this = Result(O);
    return *this;
  }

  /// True on success, like llvm::Expected.
  explicit operator bool() const noexcept { return this->ok(); }

  /// The value. Aborts with the message if there is an error.
  const T& value() const& {
    expectValue();
    return Value;
  }
  T value() && {
    expectValue();
    return std::move(Value);
  }
  const T& operator*() const& { return value(); }
  T operator*() && { return std::move(*this).value(); }
  const T* operator->() const { return std::addressof(value()); }

  T value_or(T Fallback) const& {
    if (this->look())
      return Fallback;
    return Value;
  }
  /// Of a temporary, f().value_or(x): moves the value out, not copies it.
  T value_or(T Fallback) && {
    if (this->look())
      return Fallback;
    return std::move(Value);
  }
};
// NOLINTEND(cppcoreguidelines-pro-type-union-access)

/// Success, or the error that explains why not. Has only ok() and no conversion
/// to bool: in code that had a status where 0 is success, if (!run()) would
/// still compile and mean the opposite.
template <typename ErrorsT>
class RESULT_H_NODISCARD_TYPE Result<void, Error<ErrorsT>> final
    : public detail::ResultBase<Result<void, Error<ErrorsT>>, ErrorsT> {
  using Base = detail::ResultBase<Result<void, Error<ErrorsT>>, ErrorsT>;
  using ErrorT = Error<ErrorsT>;
  friend Base;

  ErrorT Err;

  const ErrorT* getError() const noexcept { return Err ? &Err : nullptr; }

public:
  /// Success; written Error::success() where a Result is returned, as
  /// `return {};` does not compile.
  explicit Result() noexcept : Err(ErrorT::success()) {}
  Result(ErrorT E) noexcept : Err(std::move(E)) {}
  template <typename ReasonT, detail::EnableIfReason<ReasonT, ErrorsT> = 0>
  Result(ReasonT R) noexcept : Err(R) {}
  /// Widens a Reason; Reason::success() is a success.
  Result(Reason<ErrorsT> R) noexcept : Err(R) {}
  Result(Result<void, Reason<ErrorsT>> N) noexcept : Err(N.error()) {}
  Result(const Result& O) noexcept : Base(O), Err(O.Err) {}
  // Takes the error over; O is empty, as a moved-from llvm::Error, and so
  // reads as a success, unlike a moved-from Result<T, Error>.
  Result(Result&& O) noexcept : Base(std::move(O)), Err(std::move(O.Err)) {}
  Result& operator=(const Result& O) noexcept {
    if (this != &O)
      *this = Result(O);
    return *this;
  }
  ~Result() { this->expectLookedAt(); }
  /// As for Result<T, Error>.
  Result& operator=(Result&& O) noexcept {
    if (this != &O) {
      Result Taken(std::move(O));
      this->~Result();
      new (this) Result(std::move(Taken));
    }
    return *this;
  }
};

/// Neither a Reason nor an Error: says so.
template <typename T, typename E> class Result {
  static_assert(detail::DependentFalse<E>::value,
                "the error of a Result is the Reason or the Error of a "
                "project");
};

namespace detail {
/// The reason of an error, or none, to compare with one: what reason()
/// returns on the side of Error, and the base of Reason. Compare it; to keep
/// a reason, keep the Error: it converts to nothing, so that a Result<T> is
/// not made from the reason of an error that has a payload.
template <typename ErrorsT> class ReasonView {
  friend class Error<ErrorsT>;
  friend class Reason<ErrorsT>;
  uintptr_t Bits = 0;

protected:
  explicit ReasonView(uintptr_t W) noexcept : Bits(W) {}
  // Only a Reason assigns, so that a ReasonView& that names a Reason does not
  // take the reason of an error with a payload.
  ReasonView& operator=(const ReasonView&) = default;
  ReasonView& operator=(ReasonView&&) = default;

public:
  /// None.
  ReasonView() = default;
  ReasonView(const ReasonView&) = default;
  // Declared for the rule of five; all stay trivial, so a Result that holds
  // one is still returned in registers.
  ReasonView(ReasonView&&) = default;
  ~ReasonView() = default;

  /// True if there is an error.
  explicit operator bool() const noexcept { return Bits != 0; }
  /// The reason if it is of R, a kind or the Why of a payload kind; none
  /// otherwise and on success. For a switch over the reasons of one kind:
  ///   if (auto Why = R.reasonAs<LookupError>()) switch (*Why) { ... }
  template <typename R, EnableIfReason<R, ErrorsT> = 0>
  RESULT_H_NODISCARD Maybe<R> reasonAs() const noexcept {
    return reasonAsOf<ErrorsT, R>(Bits);
  }
  /// Whether this is the reason \p X, of an enum kind or of a payload: both
  /// its kind and its number. None is no reason.
  template <typename R, EnableIfReason<R, ErrorsT> = 0>
  friend bool operator==(ReasonView L, R X) noexcept {
    return L.Bits == reasonWord<ErrorsT>(X);
  }
  template <typename R, EnableIfReason<R, ErrorsT> = 0>
  friend bool operator==(R X, ReasonView L) noexcept {
    return L == X;
  }
  template <typename R, EnableIfReason<R, ErrorsT> = 0>
  friend bool operator!=(ReasonView L, R X) noexcept {
    return !(L == X);
  }
  template <typename R, EnableIfReason<R, ErrorsT> = 0>
  friend bool operator!=(R X, ReasonView L) noexcept {
    return !(L == X);
  }
};
} // namespace detail

/// An error that is only a reason, of an enum kind of this project, or
/// nothing: never a box, so plain data, one word in the encoding of Error, to
/// which it widens by copying the word. What a Result<T> fails with. Never
/// the reason of a kind with a payload: it is made from none.
template <typename ErrorsT>
class RESULT_H_NODISCARD_TYPE RESULT_H_WARN_UNUSED Reason
    : public detail::ReasonView<ErrorsT> {
  using KindsT = typename ErrorsT::Kinds;
  using ErrorT = Error<ErrorsT>;
  using Base = detail::ReasonView<ErrorsT>;
  static_assert(sizeof(KindsT) != 0, "checks the list of kinds");

  // As Error: no reason is spelled success().
  Reason() = default;

public:
  /// No reason.
  static Reason success() noexcept { return Reason(); }

  /// A reason of an enum kind.
  template <typename ReasonT, detail::EnableIfReason<ReasonT, ErrorsT> = 0>
  Reason(ReasonT R) noexcept : Base(detail::reasonWord<ErrorsT>(R)) {
    static_assert(detail::IsKindIn<ReasonT, KindsT>::value,
                  "an Error is not a Reason: return a Result<T, Error>");
  }
  /// An Error, a Result<T, Error>, a payload or the reason() of one of them
  /// may have a payload. Viable, to say why it does not compile, so that
  /// std::is_constructible says true for them.
  template <typename E, detail::EnableIfWide<E, ErrorsT> = 0>
  Reason(E&& /*Wide*/) noexcept {
    static_assert(detail::DependentFalse<E>::value,
                  "an Error is not a Reason: return a Result<T, Error>");
  }

  /// Itself, for code that takes a Reason or a Result<T>.
  RESULT_H_NODISCARD Reason reason() const noexcept { return *this; }
  template <typename PayloadT> const PayloadT* getAs() const {
    static_assert(detail::DependentFalse<PayloadT>::value,
                  "a Reason has no payload: see Result<T, Error>");
    return nullptr;
  }
  /// As in Error; the same text, made by the same function.
  RESULT_H_NODISCARD std::string message() const {
    return this->Bits == 0 ? std::string()
                           : detail::describeWord<ErrorsT>(this->Bits);
  }
};

namespace detail {
struct Access {
  /// The word of \p E, still owned by it.
  template <typename ErrorsT>
  static Word get(const Error<ErrorsT>& E) noexcept {
    return E.get();
  }
  template <typename ErrorsT>
  static Word get(const Reason<ErrorsT>& R) noexcept {
    return toWord(wordOf(R));
  }
  /// Hands the reference of \p E over to the word.
  template <typename ErrorsT> static Word release(Error<ErrorsT> E) noexcept {
    return E.release();
  }
  /// Takes over the reference that \p W holds.
  template <typename ErrorT> static ErrorT adopt(Word W) noexcept {
    return ErrorT::adopt(W);
  }
  /// Records \p Producer, a function of the API, as the one that returned \p E
  /// unless one already did. Only the library that made the box, before it
  /// shares the error.
  template <typename ErrorsT>
  static void setProducer(const Error<ErrorsT>& E,
                          const char* Producer) noexcept {
    if (const Header* H = E.header())
      if (!H->producer)
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast): see above.
        const_cast<Header*>(H)->producer = Producer;
  }
};

/// Prints \p Msg and the message of the reason \p Bits, and aborts. As
/// abortOn(), for a Result<T>, which has its word in a register.
template <typename ErrorsT>
[[noreturn]] RESULT_H_COLD RESULT_H_HIDDEN void abortOnReason(uintptr_t Bits,
                                                              const char* Msg) {
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): as abortOn().
  std::fprintf(stderr, "%s: %s\n", Msg, describeWord<ErrorsT>(Bits).c_str());
  std::abort();
}
template <typename ErrorT> ErrorT adoptWord(Word W) noexcept {
  return Access::adopt<ErrorT>(W);
}

/// The members of a Result<T, ReasonT>. The implicit assignment assigns them
/// in this order. The assignment of a T that owns resources may free the
/// Result that it is assigned from, as in R = std::move(R.value()->Next): Err
/// goes first then, so that it is read before the assignment of Value frees
/// it. The assignment of a trivially copyable T runs no code, and Value goes
/// first, so that where a two-word struct is returned in registers (x86-64
/// SysV, AArch64), a Result<T*> returns the value in the register of a
/// pointer: a caller that tests and passes it on has the code of a null check.
template <typename T, typename ReasonT,
          bool ValueFirst = std::is_trivially_copyable<T>::value>
struct ReasonResultStorage {
  T Value;
  ReasonT Err;
  explicit ReasonResultStorage(ReasonT E) : Value(), Err(E) {}
  ReasonResultStorage(ReasonT E, T&& V) : Value(std::move(V)), Err(E) {}
  ReasonResultStorage(ReasonT E, const T& V) : Value(V), Err(E) {}
};
template <typename T, typename ReasonT>
struct ReasonResultStorage<T, ReasonT, false> {
  ReasonT Err;
  T Value;
  explicit ReasonResultStorage(ReasonT E) : Err(E), Value() {}
  ReasonResultStorage(ReasonT E, T&& V) : Err(E), Value(std::move(V)) {}
  ReasonResultStorage(ReasonT E, const T& V) : Err(E), Value(V) {}
};
} // namespace detail

/// A T, or the Reason that explains why there is none: plain data where T is.
/// Copies as T does, and has no check in either mode. A function whose error
/// may have a payload returns a Result<T, Error>. An error holds T(), so T
/// has a default constructor.
template <typename T, typename ErrorsT>
class RESULT_H_NODISCARD_TYPE RESULT_H_WARN_UNUSED Result<T, Reason<ErrorsT>>
    final : detail::ReasonResultStorage<T, Reason<ErrorsT>> {
  static_assert(!std::is_reference<T>::value,
                "Result<T&> is not supported: use Result<T*>");
  using ReasonT = Reason<ErrorsT>;
  using Storage = detail::ReasonResultStorage<T, ReasonT>;
  using Storage::Err;
  using Storage::Value;

  void expectValue() const {
    if (Err)
      detail::abortOnReason<ErrorsT>(detail::wordOf(Err),
                                     "No value in a Result that has an error");
  }

public:
  /// As Result<T, Error>.
  explicit Result() noexcept(std::is_nothrow_default_constructible<T>::value)
      : Storage(ReasonT::success()) {}
  /// By value for what copies as plain data; else by reference, so that a
  /// string or a vector moves into the Result once, not twice.
  template <typename U = T,
            std::enable_if_t<std::is_trivially_copyable<U>::value, int> = 0>
  Result(T V) noexcept : Storage(ReasonT::success(), std::move(V)) {}
  template <typename U = T,
            std::enable_if_t<!std::is_trivially_copyable<U>::value, int> = 0>
  Result(T&& V) noexcept(std::is_nothrow_move_constructible<T>::value)
      : Storage(ReasonT::success(), std::move(V)) {}
  template <typename U = T,
            std::enable_if_t<!std::is_trivially_copyable<U>::value, int> = 0>
  Result(const T& V) noexcept(std::is_nothrow_copy_constructible<T>::value)
      : Storage(ReasonT::success(), V) {}
  /// A reason of an enum kind.
  template <typename R, detail::EnableIfReason<R, ErrorsT> = 0>
  Result(R Why) noexcept(std::is_nothrow_default_constructible<T>::value)
      : Storage(ReasonT(Why)) {}
  /// Holds T() if \p E is success(): a Result<T> has no checks.
  Result(ReasonT E) noexcept(std::is_nothrow_default_constructible<T>::value)
      : Storage(E) {}
  /// As Reason, which an Error, a Result<T, Error> or a payload is not.
  template <typename E, detail::EnableIfWide<E, ErrorsT> = 0>
  Result(E&& /*Wide*/) noexcept : Storage(ReasonT::success()) {
    static_assert(detail::DependentFalse<E>::value,
                  "an Error is not a Reason: return a Result<T, Error>");
  }

  RESULT_H_NODISCARD bool ok() const noexcept { return !Err; }
  /// True on success, like llvm::Expected.
  explicit operator bool() const noexcept { return ok(); }
  /// The spelling of Result<T, Error>; there is no check to satisfy.
  void ignore() const noexcept {}

  /// The error; empty on success.
  const ReasonT& error() const& noexcept { return Err; }
  ReasonT error() && noexcept { return Err; }

  // As in Reason.
  RESULT_H_NODISCARD ReasonT reason() const noexcept { return Err; }
  template <typename R, detail::EnableIfReason<R, ErrorsT> = 0>
  RESULT_H_NODISCARD Maybe<R> reasonAs() const noexcept {
    return Err.template reasonAs<R>();
  }
  template <typename PayloadT> const PayloadT* getAs() const {
    return Err.template getAs<PayloadT>();
  }
  RESULT_H_NODISCARD std::string message() const { return Err.message(); }

  /// The value. Aborts with the message if there is an error.
  const T& value() const& {
    expectValue();
    return Value;
  }
  T value() && {
    expectValue();
    return std::move(Value);
  }
  const T& operator*() const& { return value(); }
  T operator*() && { return std::move(*this).value(); }
  const T* operator->() const { return std::addressof(value()); }

  T value_or(T Fallback) const& {
    if (Err)
      return Fallback;
    return Value;
  }
  /// As Result<T, Error>.
  T value_or(T Fallback) && {
    if (Err)
      return Fallback;
    return std::move(Value);
  }
};

/// Success, or the Reason that explains why not; one word. As
/// Result<void, Error>, it has only ok() and no conversion to bool.
template <typename ErrorsT>
class RESULT_H_NODISCARD_TYPE RESULT_H_WARN_UNUSED Result<void, Reason<ErrorsT>>
    final {
  using ReasonT = Reason<ErrorsT>;

  ReasonT Err;

public:
  /// Success; written Reason::success() where a Result is returned, as for
  /// Result<void, Error>.
  explicit Result() noexcept : Err(ReasonT::success()) {}
  template <typename R, detail::EnableIfReason<R, ErrorsT> = 0>
  Result(R Why) noexcept : Err(Why) {}
  Result(ReasonT E) noexcept : Err(E) {}
  template <typename E, detail::EnableIfWide<E, ErrorsT> = 0>
  Result(E&& /*Wide*/) noexcept : Err(ReasonT::success()) {
    static_assert(detail::DependentFalse<E>::value,
                  "an Error is not a Reason: return a Result<void, Error>");
  }

  RESULT_H_NODISCARD bool ok() const noexcept { return !Err; }
  void ignore() const noexcept {}
  const ReasonT& error() const& noexcept { return Err; }
  ReasonT error() && noexcept { return Err; }
  RESULT_H_NODISCARD ReasonT reason() const noexcept { return Err; }
  template <typename R, detail::EnableIfReason<R, ErrorsT> = 0>
  RESULT_H_NODISCARD Maybe<R> reasonAs() const noexcept {
    return Err.template reasonAs<R>();
  }
  template <typename PayloadT> const PayloadT* getAs() const {
    return Err.template getAs<PayloadT>();
  }
  RESULT_H_NODISCARD std::string message() const { return Err.message(); }
};

} // namespace RESULT_H_MODE_NAMESPACE
} // namespace RESULT_H_NAMESPACE

// NOLINTEND(modernize-type-traits)
} // extern "C++"
#endif // __cplusplus
#endif // RESULT_H_NO_STANDARD_HEADERS

// The helpers; RESULT_H_LAYOUT_VERSION stays, see above.
#undef RESULT_H_PASTE_
#undef RESULT_H_PASTE
#undef RESULT_H_NAME
#undef RESULT_H_STR_
#undef RESULT_H_STR
#undef RESULT_H_COLD
#undef RESULT_H_NOCLONE
#undef RESULT_H_HIDDEN
#undef RESULT_H_GNU_VISIBILITY
#undef RESULT_H_NODISCARD
#undef RESULT_H_NODISCARD_TYPE
#undef RESULT_H_WARN_UNUSED
#undef RESULT_H_MODE_NAMESPACE
// The configuration.
#undef RESULT_H_PREFIX
#undef RESULT_H_NAMESPACE
#undef RESULT_H_ENABLE_CHECKS
#undef RESULT_H_DEFINE_CHECKS_SYMBOL
#undef RESULT_H_NO_CHECKS_REFERENCE
#endif // RESULT_H_PREFIX && RESULT_H_NAMESPACE

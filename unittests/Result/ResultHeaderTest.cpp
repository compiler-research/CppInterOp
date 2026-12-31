//===- ResultHeaderTest.cpp - Tests for CppInterOp/Result.h -----*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Tests of Result.h on its own: Error and Result<T> in C++, their C form, and
// errors that cross shared libraries, languages, versions of a project's list
// of errors, configurations for two prefixes, and versions of the header.
// Errors made by another library come from Maker.cpp.
//
//===----------------------------------------------------------------------===//

#include "SampleErrors.h" // first: needs nothing before it

#include "Kinds.h"
#include "Maker.h"

#include "gtest/gtest.h"

#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

using project::Error;
using project::LookupError;
using project::OtherError;
using project::ParseError;
// The C form of an Error, which only the C API of a project and tests use.
using Access = sample_result::detail::Access;
// The C form, which C++ sees in the namespace of the configuration.
using sample_result::detail::sample_error_header;
using sample_result::detail::sample_error_header_of;
using sample_result::detail::sample_error_kind;
// The tests below are of the Result that owns its error; ReasonTest.cpp has
// those of the Result of reasons.
template <typename T> using Result = project::Result<T, Error>;

static_assert(sizeof(Error) == sizeof(void*) &&
                  sizeof(Error) == sizeof(sample_error),
              "an error is one word, its C form");
static_assert(sizeof(Result<void>) <= 2 * sizeof(void*),
              "Result<void> is the error and a flag");
static_assert(sizeof(Result<int>) <= 2 * sizeof(void*), "");
// if (!run()) on a Result<void, Error> would read as the opposite of a
// status: a caller of a function that returned a bool no longer compiles.
static_assert(!std::is_constructible<bool, project::Result<void, Error>>::value,
              "Result<void, Error> does not convert to bool");

// The numbers are what separately built code agrees on.
static_assert(Error::numberOf<LookupError>() == TEST_KIND_LOOKUP, "");
static_assert(Error::numberOf<ParseError>() == TEST_KIND_PARSE, "");
static_assert(Error::numberOf<ParseError::Reason>() == TEST_KIND_PARSE, "");
static_assert(Error::numberOf<OtherError>() == TEST_KIND_OTHER, "");
static_assert(Error::numberOf<project::OverloadError>() == TEST_KIND_OVERLOAD,
              "");
static_assert(newer::Error::numberOf<newer::AddedError>() == TEST_KIND_ADDED,
              "");

static Error MakeParseError(std::shared_ptr<int> Owner = nullptr) {
  return Error::make(ParseError{ParseError::Token, "unexpected token"},
                     std::move(Owner));
}

namespace {
// Counts live objects, so a destructor run on a T that was never constructed
// shows up without a sanitizer.
struct Tracked {
  static int Live;
  int Value = 42;
  Tracked() { ++Live; }
  Tracked(const Tracked& O) : Value(O.Value) { ++Live; }
  Tracked(Tracked&& O) noexcept : Value(O.Value) { ++Live; }
  Tracked& operator=(const Tracked&) = default;
  Tracked& operator=(Tracked&&) = default;
  ~Tracked() { --Live; }
};
int Tracked::Live = 0;
} // namespace

//===----------------------------------------------------------------------===//
// Result<T>
//===----------------------------------------------------------------------===//

TEST(ResultHeaderTest, Result_Success) {
  Result<int> R{42};
  EXPECT_TRUE(R.ok());
  EXPECT_TRUE(static_cast<bool>(R));
  EXPECT_EQ(R.value(), 42);
  EXPECT_EQ(Result<int>().value(), 0);
  const Result<std::string> S = std::string("abc");
  EXPECT_EQ(*S, "abc");
  EXPECT_EQ(S->size(), 3U);
}

// What asks for the error of a success finds none.
TEST(ResultHeaderTest, Result_SuccessHasNoError) {
  Result<int> R{42};
  EXPECT_FALSE(R.error());
  EXPECT_FALSE(R.reason() == LookupError::NotFound);
  EXPECT_FALSE(R.getAs<ParseError>());
}

TEST(ResultHeaderTest, Result_FromReasonIsError) {
  Result<int> R = LookupError::NotFound;
  EXPECT_FALSE(R.ok());
  EXPECT_FALSE(static_cast<bool>(R));
  EXPECT_TRUE(R.error());
  EXPECT_TRUE(R.reason() == LookupError::NotFound);
  EXPECT_EQ(R.value_or(-1), -1);
  EXPECT_EQ(Result<int>(7).value_or(-1), 7);
}

#if SAMPLE_ENABLE_ABI_BREAKING_CHECKS
// Error::success() is not an error: a Result made from it is a bug, which
// aborts with the checks.
TEST(ResultHeaderDeathTest, Result_FromEmptyErrorAborts) {
  ::testing::FLAGS_gtest_death_test_style = "threadsafe";
  EXPECT_DEATH(
      { (void)Result<int>(Error::success()); },
      "made from Error::success\\(\\) has no value");
}
#endif // SAMPLE_ENABLE_ABI_BREAKING_CHECKS

namespace {
struct NoDefault {
  explicit NoDefault(int V) : V(V) {}
  int V;
};
} // namespace

// An error needs no T: a T without a default constructor is fine.
TEST(ResultHeaderTest, Result_ErrorOfATypeWithoutDefault) {
  const Result<NoDefault> R{LookupError::NotFound};
  EXPECT_TRUE(R.reason() == LookupError::NotFound);
  const Result<NoDefault> W{Error(LookupError::Ambiguous)};
  EXPECT_TRUE(W.reason() == LookupError::Ambiguous);
  EXPECT_EQ(Result<NoDefault>(NoDefault(3)).value().V, 3);
}

// A move-only T is moved in, moved along, and moved out of a temporary.
TEST(ResultHeaderTest, Result_MoveOnlyValue) {
  Result<std::unique_ptr<int>> A{std::make_unique<int>(3)};
  Result<std::unique_ptr<int>> B{std::move(A)};
  const std::unique_ptr<int> P = std::move(B).value();
  ASSERT_TRUE(P);
  EXPECT_EQ(*P, 3);
  const std::unique_ptr<int> Q =
      Result<std::unique_ptr<int>>(std::make_unique<int>(4)).value_or(nullptr);
  ASSERT_TRUE(Q);
  EXPECT_EQ(*Q, 4);
}

// Error and Result copy, as shared_ptr: a copy is another reference.
static_assert(std::is_nothrow_copy_constructible<Error>::value,
              "an Error copies and moves");
static_assert(std::is_nothrow_copy_assignable<Error>::value,
              "an Error copies and moves");
static_assert(std::is_nothrow_move_constructible<Error>::value,
              "an Error copies and moves");
static_assert(std::is_nothrow_move_assignable<Error>::value,
              "an Error copies and moves");
static_assert(std::is_copy_constructible<Result<int>>::value,
              "a Result copies and moves");
static_assert(std::is_copy_constructible<Result<void>>::value,
              "a Result copies and moves");
static_assert(std::is_nothrow_move_constructible<Result<int>>::value,
              "a Result copies and moves");
static_assert(std::is_nothrow_move_constructible<Result<void>>::value,
              "a Result copies and moves");
static_assert(std::is_copy_assignable<Result<int>>::value,
              "a Result copies and moves");
static_assert(std::is_move_assignable<Result<int>>::value,
              "a Result copies and moves");
static_assert(std::is_move_assignable<Result<void>>::value,
              "a Result copies and moves");

// With the checks, A would abort at its end if the obligation to look at the
// error stayed with it.
TEST(ResultHeaderTest, Result_MoveTakesOverTheCheck) {
  Result<void> A{LookupError::NotFound};
  const Result<void> B{std::move(A)};
  EXPECT_TRUE(B.reason() == LookupError::NotFound);
}

// A moved-from Result<T> gives its error away but keeps that it has none, so
// it cannot turn into a success, and holds no T to destroy.
TEST(ResultHeaderTest, Result_MoveOfErrorTakesIt) {
  Tracked::Live = 0;
  {
    Result<Tracked> A{LookupError::NotFound};
    Result<Tracked> B{std::move(A)};
    EXPECT_TRUE(B.reason() == LookupError::NotFound);
    // NOLINTBEGIN(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
    EXPECT_FALSE(A.ok());
    EXPECT_FALSE(A.error());
    // NOLINTEND(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  }
  EXPECT_EQ(Tracked::Live, 0);
}

// Unlike that, a moved-from Result<void> has no error, as a moved-from
// llvm::Error: it reads as a success.
TEST(ResultHeaderTest, Result_VoidMoveOfErrorTakesIt) {
  Result<void> A{LookupError::NotFound};
  Result<void> B{std::move(A)};
  EXPECT_TRUE(B.reason() == LookupError::NotFound);
  // NOLINTNEXTLINE(bugprone-use-after-move,clang-analyzer-cplusplus.Move)
  EXPECT_TRUE(A.ok());
}

// error() lends the error, and a copy of it is another reference; the box
// goes with the last one.
TEST(ResultHeaderTest, Result_ErrorLendsCopiesShare) {
  const auto Owner = std::make_shared<int>(0);
  Result<int> R{MakeParseError(Owner)};
  const Error& Lent = R.error();
  EXPECT_TRUE(Lent.getAs<ParseError>());
  EXPECT_EQ(&Lent, &R.error());
  EXPECT_EQ(Owner.use_count(), 2);
  Result<int> R2 = R;
  EXPECT_EQ(Access::get(R2.error()).bits, Access::get(Lent).bits);
  R = Result<int>(1);
  EXPECT_TRUE(R2.getAs<ParseError>());
  R2 = R;
  EXPECT_EQ(Owner.use_count(), 1);
}

// The idiom to retry: R = f(); replaces the result; the old one is destroyed,
// with the check of its destructor.
TEST(ResultHeaderTest, Result_MoveAssignReplaces) {
  Tracked::Live = 0;
  {
    Result<Tracked> R{LookupError::NotFound};
    EXPECT_FALSE(R);
    R = Result<Tracked>(Tracked());
    ASSERT_TRUE(R);
    EXPECT_EQ(R->Value, 42);
    EXPECT_EQ(Tracked::Live, 1);
    R = Result<Tracked>(LookupError::Ambiguous);
    EXPECT_TRUE(R.reason() == LookupError::Ambiguous);
    EXPECT_EQ(Tracked::Live, 0);
  }
  EXPECT_EQ(Tracked::Live, 0);

  Result<void> V{LookupError::NotFound};
  EXPECT_FALSE(V.ok());
  V = Result<void>();
  EXPECT_TRUE(V.ok());
}

namespace {
struct Node {
  int Value;
  Result<std::unique_ptr<Node>> Next;
  Node(int V, Result<std::unique_ptr<Node>> N) : Value(V), Next(std::move(N)) {}
  Node(const Node&) = delete;
  Node& operator=(const Node&) = delete;
  Node(Node&&) = delete;
  Node& operator=(Node&&) = delete;
  // Poisons Next: an assignment that reads it after the Node is destroyed
  // reads freed memory, which the poison or the allocator's reuse makes fail
  // also without a sanitizer.
  ~Node() {
    Next = Result<std::unique_ptr<Node>>(LookupError::Ambiguous);
    Next.ignore();
    test_keep(&Next);
  }
};

/// Owns a Result<void, Error> from the box of an error.
struct Holder {
  Result<void> Inner;
  explicit Holder(Result<void> R) : Inner(std::move(R)) {}
  Holder(const Holder&) = delete;
  Holder& operator=(const Holder&) = delete;
  Holder(Holder&&) = delete;
  Holder& operator=(Holder&&) = delete;
  ~Holder() {
    Inner = Result<void>(LookupError::Ambiguous);
    Inner.ignore();
    test_keep(&Inner);
  }
};
} // namespace

// The result that replaces another may be owned by it, as in walking a list.
TEST(ResultHeaderTest, Result_MoveAssignFromWhatItOwns) {
  Result<std::unique_ptr<Node>> R{std::make_unique<Node>(
      1, std::make_unique<Node>(2, LookupError::NotFound))};
  ASSERT_TRUE(R);
  R = std::move(R.value()->Next);
  ASSERT_TRUE(R);
  EXPECT_EQ(R.value()->Value, 2);
  R = std::move(R.value()->Next);
  EXPECT_TRUE(R.reason() == LookupError::NotFound);
}

// The same for a Result<void, Error>, whose error can own it through its box.
TEST(ResultHeaderTest, Result_VoidMoveAssignFromWhatItOwns) {
  auto Owner = std::make_unique<Holder>(LookupError::NotFound);
  Holder* H = Owner.get();
  Result<void> V =
      Error::make(ParseError{ParseError::Token, "held"}, std::move(Owner));
  ASSERT_FALSE(V.ok());
  V = std::move(H->Inner);
  EXPECT_TRUE(V.reason() == LookupError::NotFound);
}

TEST(ResultHeaderTest, Result_VoidHasSuccessOrError) {
  const Result<void> R;
  EXPECT_TRUE(R.ok());
  EXPECT_FALSE(R.error());
  const Result<void> E = LookupError::NotFound;
  EXPECT_FALSE(E.ok());
  EXPECT_TRUE(E.reason() == LookupError::NotFound);
}

// With the checks, these would abort; see the death tests.
TEST(ResultHeaderTest, Result_IgnoreAllowsDroppingAnError) {
  Result<int>(LookupError::NotFound).ignore();
  Result<void>(LookupError::NotFound).ignore();
}

// The check mode is the configuration's (SampleErrors.h), whatever NDEBUG of
// this file; with it, a Result has room for the check.
static_assert(SAMPLE_ENABLE_ABI_BREAKING_CHECKS == 0 ||
                  sizeof(Result<void>) > sizeof(Error),
              "with checks, a Result<void> has a flag next to its error");

#if SAMPLE_ENABLE_ABI_BREAKING_CHECKS
TEST(ResultHeaderDeathTest, Result_DroppedErrorAborts) {
  ::testing::FLAGS_gtest_death_test_style = "threadsafe";
  EXPECT_DEATH(
      { (void)Result<int>(LookupError::NotFound); },
      ".*destroyed without a check.*lookup 1.*");
}

// Replacing a Result destroys the old one, with the check of its destructor.
TEST(ResultHeaderDeathTest, Result_AssignOverUnreadErrorAborts) {
  ::testing::FLAGS_gtest_death_test_style = "threadsafe";
  EXPECT_DEATH(
      {
        Result<int> R{LookupError::NotFound};
        R = Result<int>(1);
        R.ignore();
      },
      ".*destroyed without a check.*");
}

// A copy of a Result that nobody looked at is a Result of its own: looking
// at one of the two does not count for the other.
TEST(ResultHeaderDeathTest, Result_UnreadCopyAborts) {
  ::testing::FLAGS_gtest_death_test_style = "threadsafe";
  EXPECT_DEATH(
      {
        Result<int> R{LookupError::NotFound};
        Result<int> Copy(0);
        Copy = R;
        R.ignore();
      },
      ".*destroyed without a check.*");
  EXPECT_DEATH(
      {
        Result<int> R{LookupError::NotFound};
        Result<int> Copy(0);
        Copy = R;
        Copy.ignore();
      },
      ".*destroyed without a check.*");
  EXPECT_DEATH(
      {
        Result<void> R{LookupError::NotFound};
        Result<void> Copy;
        Copy = R;
        Copy.ignore();
      },
      ".*destroyed without a check.*");
}
#endif // SAMPLE_ENABLE_ABI_BREAKING_CHECKS

// A copy of a Result that was looked at needs no look of its own.
TEST(ResultHeaderTest, Result_CopyOfReadResultIsRead) {
  Result<int> R{LookupError::NotFound};
  EXPECT_FALSE(R.ok());
  Result<int> Copy(0);
  Copy = R;
  Result<void> V{LookupError::NotFound};
  EXPECT_FALSE(V.ok());
  Result<void> CopyV;
  CopyV = V;
}

// R = R; does nothing, also to a Result that nobody looked at.
TEST(ResultHeaderTest, Result_SelfAssignKeepsIt) {
  Result<int> R{LookupError::NotFound};
  const Result<int>& Same = R;
  R = Same;
  EXPECT_TRUE(R.reason() == LookupError::NotFound);
  Result<void> V{LookupError::NotFound};
  const Result<void>& SameV = V;
  V = SameV;
  EXPECT_TRUE(V.reason() == LookupError::NotFound);
}

namespace {
// Has no move constructor, and a copy that may throw.
// NOLINTNEXTLINE(cppcoreguidelines-special-member-functions): on purpose.
struct ThrowsOnCopy {
  ThrowsOnCopy() = default;
  // NOLINTNEXTLINE(modernize-use-equals-default): not trivial, not noexcept.
  ThrowsOnCopy(const ThrowsOnCopy& /*unused*/) {}
};
} // namespace
// The old value is destroyed before the new one is moved in, so a throwing
// move would leave *this destroyed: the assignment is noexcept instead.
static_assert(std::is_nothrow_move_assignable<Result<ThrowsOnCopy>>::value,
              "replacing a Result does not throw");

// value() on an error always aborts, debug or release.
TEST(ResultHeaderDeathTest, Result_ValueOfErrorAborts) {
  ::testing::FLAGS_gtest_death_test_style = "threadsafe";
  EXPECT_DEATH(
      { (void)Result<int>(LookupError::NotFound).value(); },
      ".*No value in a Result that has an error.*lookup 1.*");
}

//===----------------------------------------------------------------------===//
// Error
//===----------------------------------------------------------------------===//

TEST(ResultHeaderTest, Error_SuccessIsNoError) {
  const Error E = Error::success();
  EXPECT_FALSE(E);
  EXPECT_EQ(Access::get(E).bits, 0U);
  EXPECT_FALSE(E.reason() == LookupError::NotFound);
  EXPECT_EQ(E.message(), "");
}

// Nothing allocated: the word holds the kind and the reason, and its reserved
// bits are 0, see the top of Result.h.
TEST(ResultHeaderTest, Error_FromReasonIsTheWord) {
  const Error E = LookupError::Ambiguous;
  EXPECT_EQ(Access::get(E).bits,
            (TEST_LOOKUP_AMBIGUOUS << 8U) | (TEST_KIND_LOOKUP << 1U) | 1U);
  EXPECT_FALSE(sample_error_header_of(Access::get(E)));
}

// A reason with a reserved bit set, as a later version may make, is unknown.
TEST(ResultHeaderTest, Error_ReservedBitsMakeAnUnknownReason) {
  sample_error W;
  W.bits = (1U << 16U) | (TEST_LOOKUP_AMBIGUOUS << 8U) |
           (TEST_KIND_LOOKUP << 1U) | 1U;
  const auto E = Access::adopt<Error>(W);
  EXPECT_TRUE(E);
  EXPECT_FALSE(E.reason() == LookupError::Ambiguous);
  EXPECT_FALSE(E.reasonAs<LookupError>());
  EXPECT_EQ(E.message(), "unknown error");
}

TEST(ResultHeaderTest, Error_ReasonComparesKindAndReason) {
  const Error E = LookupError::Ambiguous;
  EXPECT_TRUE(E.reason() == LookupError::Ambiguous);
  EXPECT_FALSE(E.reason() == LookupError::NotFound);
  // The same number, 2, but the reason of another kind.
  EXPECT_FALSE(E.reason() == ParseError::Token);
}

// The word of a payload kind without a payload, which neither an Error nor a
// Reason of this side holds (see KindsCheck.cpp), is read without one.
TEST(ResultHeaderTest, Error_ReasonOfPayloadKindHasNoPayload) {
  sample_error W;
  W.bits = (TEST_PARSE_EOF << 8U) | (TEST_KIND_PARSE << 1U) | 1U;
  const auto E = Access::adopt<Error>(W);
  EXPECT_EQ(sample_error_kind(Access::get(E)), TEST_KIND_PARSE);
  EXPECT_TRUE(E.reason() == ParseError::Eof);
  EXPECT_FALSE(E.getAs<ParseError>());
  EXPECT_EQ(E.message(), "unknown error");
}

TEST(ResultHeaderTest, Error_WithPayload) {
  const Error E = MakeParseError();
  EXPECT_EQ(sample_error_kind(Access::get(E)), TEST_KIND_PARSE);
  EXPECT_TRUE(E.reason() == ParseError::Token);
  EXPECT_FALSE(E.reason() == ParseError::Eof);
  ASSERT_TRUE(E.getAs<ParseError>());
  EXPECT_STREQ(E.getAs<ParseError>()->Text, "unexpected token");
  EXPECT_FALSE(E.getAs<OtherError>());
  EXPECT_EQ(E.message(), "unexpected token");
}

// The reason of a payload is its Why, of the kind of the payload.
TEST(ResultHeaderTest, Error_ReasonOfPayload) {
  const Error E = MakeParseError();
  const auto R = E.reason();
  EXPECT_TRUE(R == ParseError::Token);
  EXPECT_TRUE(ParseError::Token == R);
  EXPECT_TRUE(R != ParseError::Eof);
  EXPECT_TRUE(ParseError::Eof != R);
  // The same number, 2, but the reason of another kind.
  static_assert(static_cast<int>(ParseError::Token) ==
                    static_cast<int>(LookupError::Ambiguous),
                "");
  EXPECT_FALSE(R == LookupError::Ambiguous);
  EXPECT_FALSE(LookupError::Ambiguous == R);
  EXPECT_TRUE(R != LookupError::Ambiguous);
  EXPECT_TRUE(LookupError::Ambiguous != R);
  const auto Why = E.reasonAs<ParseError::Reason>();
  ASSERT_TRUE(Why);
  EXPECT_TRUE(*Why == ParseError::Token);
  EXPECT_FALSE(E.reasonAs<LookupError>());
}

// A payload without a Why is an error of its kind with no reason.
TEST(ResultHeaderTest, Error_PayloadWithoutWhyHasNoReason) {
  const Error E = Error::make(OtherError{});
  EXPECT_TRUE(E.reason());
  EXPECT_FALSE(E.reason() == LookupError::NotFound);
  EXPECT_FALSE(E.reason() == ParseError::Eof);
  EXPECT_FALSE(E.reasonAs<LookupError>());
  EXPECT_FALSE(E.reasonAs<ParseError::Reason>());
}

TEST(ResultHeaderTest, Result_ReasonOfErrorAndOfSuccess) {
  const Result<int> Ok = 1;
  EXPECT_FALSE(Ok.reason());
  EXPECT_FALSE(Ok.reason() == LookupError::NotFound);
  EXPECT_TRUE(Ok.reason() != LookupError::NotFound);
  EXPECT_FALSE(Ok.reasonAs<LookupError>());
  const Result<void> Done = Error::success();
  EXPECT_FALSE(Done.reason());
  EXPECT_FALSE(Done.reasonAs<LookupError>());
  const Result<int> Miss = Error(LookupError::Ambiguous);
  EXPECT_TRUE(Miss.reason() == LookupError::Ambiguous);
  EXPECT_TRUE(*Miss.reasonAs<LookupError>() == LookupError::Ambiguous);
  EXPECT_FALSE(Miss.reasonAs<ParseError::Reason>());
  const Result<void> Failed = MakeParseError();
  EXPECT_TRUE(Failed.reason() == ParseError::Token);
  EXPECT_TRUE(*Failed.reasonAs<ParseError::Reason>() == ParseError::Token);
}

TEST(ResultHeaderTest, Error_BoxHeader) {
  const Error E = MakeParseError();
  const sample_error_header* H = sample_error_header_of(Access::get(E));
  ASSERT_TRUE(H);
  EXPECT_EQ(H->version, RESULT_H_LAYOUT_VERSION);
  EXPECT_EQ(H->kind, TEST_KIND_PARSE);
  EXPECT_EQ(H->reason, TEST_PARSE_TOKEN);
  EXPECT_EQ(H->payload_size, sizeof(ParseError));
  EXPECT_EQ(H->payload, E.getAs<ParseError>());
  // Set once, by the library that made it.
  EXPECT_FALSE(E.producer());
  Access::setProducer(E, "f");
  Access::setProducer(E, "g");
  EXPECT_STREQ(E.producer(), "f");
  EXPECT_FALSE(Error(LookupError::NotFound).producer());
}

// Copies hold one box; the owner goes with the last of them.
TEST(ResultHeaderTest, Error_CopiesHoldTheOwner) {
  const auto Owner = std::make_shared<int>(0);
  Error Copy = Error::success();
  {
    const Error E = MakeParseError(Owner);
    Copy = E;
    EXPECT_EQ(Access::get(Copy).bits, Access::get(E).bits);
    EXPECT_EQ(Owner.use_count(), 2);
  }
  EXPECT_EQ(Owner.use_count(), 2);
  Copy = Error::success();
  EXPECT_EQ(Owner.use_count(), 1);
}

TEST(ResultHeaderTest, Error_MoveEmptiesTheSource) {
  Error A = MakeParseError();
  const Error B = std::move(A);
  EXPECT_FALSE(A); // NOLINT(bugprone-use-after-move)
  EXPECT_TRUE(B.reason() == ParseError::Token);
}

namespace {
// describe() is found by ADL, in the namespace of the payloads, which is
// anonymous as the payloads' classes are.
// NOLINTBEGIN(llvm-prefer-static-over-anonymous-namespace)
namespace counting {
int Calls = 0;
struct Counted {};
std::string describe(const Counted& /*C*/) {
  ++Calls;
  return "counted";
}
// A payload whose text also gets the owner of its storage.
struct Owned {};
struct Owner {
  const char* Text;
};
std::string describe(const Owned& /*O*/) { return "without the owner"; }
std::string describe(const Owned& /*O*/, const Owner& W) { return W.Text; }
struct Errors {
  using Kinds = sample_result::Kinds<Counted, Owned>;
};
using Error = sample_result::Error<Errors>;
} // namespace counting
// NOLINTEND(llvm-prefer-static-over-anonymous-namespace)
} // namespace

// The message is made on first use, once, with the owner where the project
// takes it.
TEST(ResultHeaderTest, Error_MessageIsMadeOnFirstUse) {
  counting::Calls = 0; // also when the test repeats
  const counting::Error E = counting::Error::make(counting::Counted{});
  EXPECT_EQ(counting::Calls, 0);
  EXPECT_EQ(E.message(), "counted");
  EXPECT_EQ(E.message(), "counted");
  EXPECT_EQ(counting::Calls, 1);
  EXPECT_EQ(counting::Error::make(counting::Owned{}, counting::Owner{"owner"})
                .message(),
            "owner");
  // Not the describe() without the owner, which the project also has.
  EXPECT_EQ(describe(counting::Owned{}), "without the owner");
}

//===----------------------------------------------------------------------===//
// The C form
//===----------------------------------------------------------------------===//

// kind has 7 bits and reason 8.
TEST(ResultHeaderTest, Word_KindAndReasonAtTheirLimits) {
  // Kind 127 is the largest that a word holds.
  sample_error E;
  E.bits = (255U << 8U) | (127U << 1U) | 1U;
  EXPECT_EQ(sample_error_kind(E), 127U);
  EXPECT_FALSE(sample_error_header_of(E));
  // The reason does not spill into the kind, nor the kind into the reason.
  sample_error W;
  W.bits = (255U << 8U) | (static_cast<unsigned>(TEST_KIND_LOOKUP) << 1U) | 1U;
  const auto Max = Access::adopt<Error>(W);
  EXPECT_EQ(sample_error_kind(Access::get(Max)), TEST_KIND_LOOKUP);
  const auto Why = Max.reasonAs<LookupError>();
  ASSERT_TRUE(Why);
  EXPECT_EQ(static_cast<int>(*Why), 255);
}

// A box with a kind that a word cannot hold, as a foreign producer could
// make, equals no reason.
TEST(ResultHeaderTest, Error_KindAboveAWordEqualsNoReason) {
  const Error E = MakeParseError();
  const sample_error_header* Box = sample_error_header_of(Access::get(E));
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
  auto* H = const_cast<sample_error_header*>(Box);
  ASSERT_TRUE(H);
  const uint8_t Kind = H->kind;
  H->kind = 0x80U | TEST_KIND_LOOKUP;
  EXPECT_FALSE(E.reason() == LookupError::NotFound);
  EXPECT_FALSE(E.reason() == LookupError::Ambiguous);
  EXPECT_FALSE(E.reasonAs<LookupError>());
  H->kind = Kind;
}

TEST(ResultHeaderTest, Error_ReleaseHandsOverTheReference) {
  const auto Owner = std::make_shared<int>(0);
  Error E = MakeParseError(Owner);
  const sample_error Word = Access::release(std::move(E));
  EXPECT_FALSE(E); // NOLINT(bugprone-use-after-move)
  EXPECT_EQ(Owner.use_count(), 2);
  { const auto Back = Access::adopt<Error>(Word); }
  EXPECT_EQ(Owner.use_count(), 1);
}

TEST(ResultHeaderTest, Error_AdoptTakesOverTheReference) {
  const auto Owner = std::make_shared<int>(0);
  {
    const auto E = Access::adopt<Error>(Access::release(MakeParseError(Owner)));
    EXPECT_TRUE(E.reason() == ParseError::Token);
  }
  EXPECT_EQ(Owner.use_count(), 1);
}

//===----------------------------------------------------------------------===//
// Views in payloads
//===----------------------------------------------------------------------===//

TEST(ResultHeaderTest, ListView_IteratesInBounds) {
  const int Items[] = {1, 2, 3};
  const auto V = sample_result::ListView<int>::of(Items, 3);
  EXPECT_FALSE(V.empty());
  EXPECT_EQ(V.size(), 3U);
  ASSERT_TRUE(V.at(2));
  EXPECT_EQ(*V.at(2), 3);
  EXPECT_FALSE(V.at(3));
  int Sum = 0;
  for (const int* I : V)
    Sum += *I;
  EXPECT_EQ(Sum, 6);
  EXPECT_TRUE(sample_result::ListView<int>().empty());
}

// A library newer than its reader, whose element grew: the reader gets the old
// fields of each element.
TEST(ResultHeaderTest, ListView_OlderReaderReadsGrownElements) {
  const auto E = Access::adopt<Error>(test_make_overload(/*newer=*/1));
  const auto* P = E.getAs<project::OverloadError>();
  ASSERT_TRUE(P);
  ASSERT_EQ(P->Candidates.size(), 2U);
  // At the stride of the grown element.
  ASSERT_TRUE(P->Candidates.at(1));
  EXPECT_EQ(P->Candidates.at(1)->Rank, 2);
  EXPECT_FALSE(P->Candidates.at(2));
}

// A library older than its reader: the reader gets null for an element that
// lacks its new fields.
TEST(ResultHeaderTest, ListView_NewerReaderGetsNullForSmallerElements) {
  const auto Old = Access::adopt<newer::Error>(test_make_overload(0));
  const auto* P = Old.getAs<newer::OverloadError>();
  ASSERT_TRUE(P);
  EXPECT_EQ(P->Candidates.size(), 2U);
  EXPECT_FALSE(P->Candidates.at(0));
  EXPECT_FALSE(P->Candidates.begin() != P->Candidates.end());
}

//===----------------------------------------------------------------------===//
// Versions and prefixes, with errors made by Maker.cpp
//===----------------------------------------------------------------------===//

// A library newer than its reader, whose payload grew.
TEST(ResultHeaderTest, Newer_GrownPayloadReadByOlder) {
  const auto E =
      Access::adopt<Error>(test_make_parse_v2(TEST_PARSE_EOF, "eof", 7));
  EXPECT_TRUE(E.reason() == ParseError::Eof);
  ASSERT_TRUE(E.getAs<ParseError>());
  EXPECT_STREQ(E.getAs<ParseError>()->Text, "eof");
}

TEST(ResultHeaderTest, Newer_UnknownReason) {
  const auto E = Access::adopt<Error>(test_make_new_reason());
  EXPECT_EQ(sample_error_kind(Access::get(E)), TEST_KIND_LOOKUP);
  EXPECT_FALSE(E.reason() == LookupError::NotFound);
  EXPECT_FALSE(E.reason() == LookupError::Ambiguous);
  // As it is, for the default of a switch.
  const auto Why = E.reasonAs<LookupError>();
  ASSERT_TRUE(Why);
  EXPECT_EQ(static_cast<int>(*Why), TEST_LOOKUP_HIDDEN);
  EXPECT_EQ(E.message(), "lookup " + std::to_string(TEST_LOOKUP_HIDDEN));
}

// An unknown kind is still an error; only a reason, it has no text.
TEST(ResultHeaderTest, Newer_UnknownKindWithoutPayload) {
  const auto E = Access::adopt<Error>(test_make_added_reason());
  EXPECT_EQ(sample_error_kind(Access::get(E)), TEST_KIND_ADDED_REASON);
  EXPECT_TRUE(E.reason());
  EXPECT_FALSE(E.reason() == LookupError::NotFound);
  EXPECT_FALSE(E.reasonAs<LookupError>());
  EXPECT_FALSE(E.reasonAs<ParseError::Reason>());
  EXPECT_EQ(E.message(), "unknown error");
}

// A box made in another library is freed there, when the last reference, in
// this binary, goes.
TEST(ResultHeaderTest, Error_FreedByTheLibraryThatMadeIt) {
  const int Live = test_live_errors();
  {
    const auto E = Access::adopt<Error>(test_make_parse(TEST_PARSE_EOF, "eof"));
    // Another reference to the box, not another box.
    // NOLINTNEXTLINE(performance-unnecessary-copy-initialization)
    const Error Copy = E;
    EXPECT_EQ(test_live_errors(), Live + 1);
  }
  EXPECT_EQ(test_live_errors(), Live);
}

// A library older than its reader, whose payload has grown since.
TEST(ResultHeaderTest, Older_PayloadTooSmallIsNull) {
  const auto E = Access::adopt<newer::Error>(
      test_make_parse(TEST_PARSE_TOKEN, "unexpected token"));
  EXPECT_FALSE(E.getAs<newer::ParseError>());
}

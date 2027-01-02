//===- ReasonTest.cpp - Tests of Reason and Result<T> -----------*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Tests of the Result whose error is only a reason, Result<T>, and of its
// error, Reason: plain data, widened to Error and Result<T, Error> for
// free, and their layout. ReasonCheck.cpp has what must not compile.
//
//===----------------------------------------------------------------------===//

#include "SampleErrors.h" // first: needs nothing before it

#include "Kinds.h"
#include "Maker.h"

#include "gtest/gtest.h"

#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

using project::Error;
using project::LookupError;
using project::ParseError;
using project::Reason;
using project::Result;
// The C form, which only the C API of a project and tests use.
using Access = sample_result::detail::Access;

static int Found = 7;

static Result<int*> find(int Key) {
  if (Key == 0)
    return LookupError::NotFound;
  if (Key < 0)
    return LookupError::Ambiguous;
  return &Found;
}

// A Result<T> passes its error on to another, or widens it.
static Result<int> findValue(int Key) {
  Result<int*> R = find(Key);
  if (!R)
    return R.error();
  return **R;
}
static Result<int, Error> parse(int Key) {
  Result<int*> R = find(Key);
  if (!R)
    return R.error();
  return **R;
}
static Result<int, Error> widen(int Key) {
  return find(Key) ? 1 : findValue(Key);
}
static Result<void> check(int Key) {
  if (Key == 0)
    return LookupError::NotFound;
  return Reason::success();
}
static Result<void, Error> checkWide(int Key) { return check(Key); }

// The same in either check mode, which this file does not depend on.
static_assert(std::is_trivially_copyable<Reason>::value,
              "a Reason is plain data");
static_assert(std::is_trivially_destructible<Reason>::value,
              "a Reason is plain data");
static_assert(sizeof(Reason) == sizeof(void*), "a Reason is one word");
static_assert(std::is_trivially_copyable<Result<int*>>::value,
              "a Result<T*> is plain data");
static_assert(std::is_trivially_destructible<Result<int*>>::value,
              "a Result<T*> is plain data");
static_assert(std::is_standard_layout<Result<int*>>::value &&
                  sizeof(Result<int*>) == 2 * sizeof(void*),
              "a Result<T*> is the value and the word");
static_assert(
    !std::is_trivially_copyable<Result<std::unique_ptr<int>>>::value &&
        sizeof(Result<std::unique_ptr<int>>) == 2 * sizeof(void*),
    "a Result of a value that owns is the word and the value");
static_assert(std::is_trivially_copyable<Result<void>>::value &&
                  sizeof(Result<void>) == sizeof(void*),
              "a Result<void> is its Reason");
static_assert(std::is_convertible<Reason, Error>::value,
              "widening is implicit");
static_assert(std::is_convertible<Result<int>, Result<int, Error>>::value,
              "widening is implicit");

TEST(ReasonTest, Result_ValueAndReason) {
  const Result<int*> Hit = find(1);
  ASSERT_TRUE(Hit);
  EXPECT_EQ(*Hit, &Found);
  EXPECT_FALSE(Hit.error());
  EXPECT_EQ(Hit.value_or(nullptr), &Found);
  const Result<int*> Miss = find(0);
  ASSERT_FALSE(Miss);
  EXPECT_TRUE(Miss.reason() == LookupError::NotFound);
  EXPECT_FALSE(Miss.reason() == LookupError::Ambiguous);
  EXPECT_EQ(Miss.value_or(nullptr), nullptr);
  EXPECT_EQ(Miss.message(), "lookup 1");
  // A trivially copyable value first, then the word of the reason: see
  // ReasonResultStorage in Result.h.
  uintptr_t Words[2];
  std::memcpy(Words, &Miss, sizeof(Words));
  EXPECT_EQ(Words[1], Access::get(Miss.error()).bits);
  std::memcpy(Words, &Hit, sizeof(Words));
  int* Stored = nullptr;
  std::memcpy(&Stored, &Words[0], sizeof(Stored));
  EXPECT_EQ(Stored, &Found);
  // A value that owns comes after the reason: see
  // Result_AssignFromWhatItOwns.
  const Result<std::unique_ptr<int>> Owning(std::make_unique<int>(1));
  ASSERT_TRUE(Owning);
  const void* ReasonAt = &Owning.error();
  const void* ValueAt = &Owning.value();
  EXPECT_TRUE(std::less<>()(ReasonAt, ValueAt));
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
    Next = LookupError::Ambiguous;
    test_keep(&Next);
  }
};
} // namespace

// The result that replaces another may be owned by it, as in walking a list:
// the implicit assignment takes the reason before the value frees it.
TEST(ReasonTest, Result_AssignFromWhatItOwns) {
  Result<std::unique_ptr<Node>> R{std::make_unique<Node>(
      1, std::make_unique<Node>(2, LookupError::NotFound))};
  ASSERT_TRUE(R);
  R = std::move(R.value()->Next);
  ASSERT_TRUE(R);
  EXPECT_EQ(R.value()->Value, 2);
  R = std::move(R.value()->Next);
  EXPECT_TRUE(R.reason() == LookupError::NotFound);
}

namespace {
// Counts its copies and moves.
struct Counted {
  static int Copies;
  static int Moves;
  int V = 0;
  Counted() = default;
  explicit Counted(int V) : V(V) {}
  Counted(const Counted& O) : V(O.V) { ++Copies; }
  Counted(Counted&& O) noexcept : V(O.V) { ++Moves; }
  Counted& operator=(const Counted&) = default;
  Counted& operator=(Counted&&) = default;
  ~Counted() = default;
  static void reset() { Copies = Moves = 0; }
};
int Counted::Copies = 0;
int Counted::Moves = 0;
} // namespace

// A value that is not plain data is moved or copied into a Result once, and
// value_or() of a temporary moves it out.
TEST(ReasonTest, Result_ValueThatOwnsMovesOnce) {
  const Counted C(1);
  Counted::reset();
  const Result<Counted> Moved(Counted(1));
  EXPECT_EQ(Moved->V, 1);
  EXPECT_EQ(Counted::Moves, 1);
  EXPECT_EQ(Counted::Copies, 0);
  Counted::reset();
  const Result<Counted> Copied(C);
  EXPECT_EQ(Counted::Copies, 1);
  EXPECT_EQ(Counted::Moves, 0);
  // Of a Result that is not a temporary, value_or() copies.
  Counted::reset();
  EXPECT_EQ(Copied.value_or(Counted(0)).V, 1);
  EXPECT_EQ(Counted::Copies, 1);
  // Of a temporary, it moves: once in, once out.
  Counted::reset();
  const Counted Out = Result<Counted>(Counted(2)).value_or(Counted(0));
  EXPECT_EQ(Out.V, 2);
  EXPECT_EQ(Counted::Moves, 2);
  EXPECT_EQ(Counted::Copies, 0);
  Counted::reset();
  const Counted Fallback =
      Result<Counted>(LookupError::NotFound).value_or(Counted(3));
  EXPECT_EQ(Fallback.V, 3);
  EXPECT_EQ(Counted::Copies, 0);
  // A value that only moves.
  const std::unique_ptr<int> P =
      Result<std::unique_ptr<int>>(std::make_unique<int>(4)).value_or(nullptr);
  ASSERT_TRUE(P);
  EXPECT_EQ(*P, 4);
}

TEST(ReasonTest, Result_PassesTheReasonOn) {
  EXPECT_EQ(*findValue(1), 7);
  EXPECT_TRUE(findValue(0).reason() == LookupError::NotFound);
  EXPECT_TRUE(check(0).reason() == LookupError::NotFound);
  EXPECT_TRUE(check(1).ok());
}

TEST(ReasonTest, Widen_ReasonToError) {
  const Reason R = LookupError::Ambiguous;
  const Error E = R;
  EXPECT_TRUE(E.reason() == LookupError::Ambiguous);
  EXPECT_EQ(Access::get(E).bits, Access::get(R).bits);
  EXPECT_EQ(E.message(), R.message());
  EXPECT_EQ(E.getAs<ParseError>(), nullptr);
}

TEST(ReasonTest, Widen_ResultToResultOfPayload) {
  Result<int, Error> Ok = widen(1);
  ASSERT_TRUE(Ok);
  EXPECT_EQ(*Ok, 1);
  Result<int, Error> Miss = widen(0);
  EXPECT_TRUE(Miss.reason() == LookupError::NotFound);
  EXPECT_TRUE(parse(0).reason() == LookupError::NotFound);
  EXPECT_TRUE(checkWide(0).reason() == LookupError::NotFound);
  EXPECT_TRUE(checkWide(1).ok());
}

TEST(ReasonTest, Reason_EqualsInBothOrders) {
  const Reason R = LookupError::Ambiguous;
  EXPECT_TRUE(R == LookupError::Ambiguous);
  EXPECT_TRUE(LookupError::Ambiguous == R);
  EXPECT_FALSE(R != LookupError::Ambiguous);
  EXPECT_FALSE(LookupError::Ambiguous != R);
  EXPECT_FALSE(R == LookupError::NotFound);
  EXPECT_FALSE(LookupError::NotFound == R);
  EXPECT_TRUE(R != LookupError::NotFound);
  EXPECT_TRUE(LookupError::NotFound != R);
}

// The kind and the number must both match.
TEST(ReasonTest, Reason_OtherKindSameNumberDiffers) {
  static_assert(static_cast<int>(ParseError::Eof) ==
                    static_cast<int>(LookupError::NotFound),
                "");
  const Reason R = LookupError::NotFound;
  EXPECT_FALSE(R == ParseError::Eof);
  EXPECT_FALSE(ParseError::Eof == R);
  EXPECT_TRUE(R != ParseError::Eof);
  EXPECT_TRUE(ParseError::Eof != R);
  EXPECT_FALSE(R.reasonAs<ParseError::Reason>());
}

TEST(ReasonTest, Reason_SuccessEqualsNothing) {
  const Reason S = Reason::success();
  EXPECT_FALSE(S == LookupError::NotFound);
  EXPECT_FALSE(LookupError::NotFound == S);
  EXPECT_TRUE(S != LookupError::NotFound);
  EXPECT_TRUE(LookupError::NotFound != S);
  EXPECT_FALSE(S == ParseError::Eof);
  EXPECT_TRUE(ParseError::Eof != S);
  EXPECT_FALSE(S.reasonAs<LookupError>());
  EXPECT_FALSE(find(1).reason() == LookupError::NotFound);
  EXPECT_TRUE(find(1).reason() != LookupError::NotFound);
  EXPECT_FALSE(check(1).reason() == LookupError::NotFound);
}

TEST(ReasonTest, Reason_ReasonIsItself) {
  const Reason R = LookupError::NotFound;
  EXPECT_EQ(Access::get(R.reason()).bits, Access::get(R).bits);
  EXPECT_TRUE(R.reason() == LookupError::NotFound);
  EXPECT_EQ(Access::get(Reason::success().reason()).bits, 0U);
}

TEST(ReasonTest, ReasonAs_OfKindWrongKindAndSuccess) {
  const auto Why = find(-1).reasonAs<LookupError>();
  ASSERT_TRUE(Why);
  EXPECT_TRUE(*Why == LookupError::Ambiguous);
  EXPECT_FALSE(find(-1).reasonAs<ParseError::Reason>());
  const auto None = find(1).reasonAs<LookupError>();
  EXPECT_FALSE(None);
  // An empty Maybe gives R().
  EXPECT_EQ(static_cast<int>(*None), 0);
  EXPECT_TRUE(*check(0).reasonAs<LookupError>() == LookupError::NotFound);
  EXPECT_FALSE(check(1).reasonAs<LookupError>());
  static_assert(sizeof(sample_result::Maybe<LookupError>) == 1,
                "a Maybe is its reason");
}

// The guarded switch over the reasons of one kind.
static int whichLookup(int Key) {
  if (auto Why = find(Key).reasonAs<LookupError>())
    switch (*Why) {
    case LookupError::NotFound:
      return 1;
    case LookupError::Ambiguous:
      return 2;
    }
  return 0;
}

TEST(ReasonTest, ReasonAs_GuardedSwitch) {
  EXPECT_EQ(whichLookup(0), 1);
  EXPECT_EQ(whichLookup(-1), 2);
  EXPECT_EQ(whichLookup(1), 0);
}

TEST(ReasonDeathTest, Result_ValueOfReasonAborts) {
  ::testing::FLAGS_gtest_death_test_style = "threadsafe";
  EXPECT_DEATH(
      { (void)find(0).value(); },
      ".*No value in a Result that has an error.*lookup 1.*");
}

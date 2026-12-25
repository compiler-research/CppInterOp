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

#include "gtest/gtest.h"

#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>

using project::Error;
using project::LookupError;
using project::ParseError;
using project::Reason;
using project::Result;
// The C form, which only the C API of a project and tests use.
using Access = sample_result::detail::Access;

namespace {
int Found = 7;

Result<int*> find(int Key) {
  if (Key == 0)
    return LookupError::NotFound;
  if (Key < 0)
    return LookupError::Ambiguous;
  return &Found;
}

// A Result<T> passes its error on to another, or widens it.
Result<int> findValue(int Key) {
  Result<int*> R = find(Key);
  if (!R)
    return R.error();
  return **R;
}
Result<int, Error> parse(int Key) {
  Result<int*> R = find(Key);
  if (!R)
    return R.error();
  return **R;
}
Result<int, Error> widen(int Key) { return find(Key) ? 1 : findValue(Key); }
Result<void> check(int Key) {
  if (Key == 0)
    return LookupError::NotFound;
  return Reason::success();
}
Result<void, Error> checkWide(int Key) { return check(Key); }
} // namespace

// The same in either check mode, which this file does not depend on.
static_assert(std::is_trivially_copyable<Reason>::value &&
                  std::is_trivially_destructible<Reason>::value,
              "a Reason is plain data");
static_assert(sizeof(Reason) == sizeof(void*), "a Reason is one word");
static_assert(std::is_trivially_copyable<Result<int*>>::value &&
                  std::is_trivially_destructible<Result<int*>>::value,
              "a Result<T*> is plain data");
static_assert(std::is_standard_layout<Result<int*>>::value &&
                  sizeof(Result<int*>) == 2 * sizeof(void*),
              "a Result<T*> is the value and the word");
static_assert(std::is_trivially_copyable<Result<void>>::value &&
                  sizeof(Result<void>) == sizeof(void*),
              "a Result<void> is its Reason");
static_assert(std::is_convertible<Reason, Error>::value &&
                  std::is_convertible<Result<int>, Result<int, Error>>::value,
              "widening is implicit");

TEST(ReasonTest, Result_ValueAndReason) {
  const Result<int*> Hit = find(1);
  ASSERT_TRUE(Hit);
  EXPECT_EQ(*Hit, &Found);
  EXPECT_FALSE(Hit.error());
  const Result<int*> Miss = find(0);
  ASSERT_FALSE(Miss);
  EXPECT_TRUE(Miss.reason() == LookupError::NotFound);
  EXPECT_FALSE(Miss.reason() == LookupError::Ambiguous);
  EXPECT_EQ(Miss.value_or(nullptr), nullptr);
  EXPECT_EQ(Miss.message(), "lookup 1");
  // The value first, then the word of the reason.
  uintptr_t Words[2];
  std::memcpy(Words, &Miss, sizeof(Words));
  EXPECT_EQ(Words[1], Access::get(Miss.error()).bits);
  std::memcpy(Words, &Hit, sizeof(Words));
  EXPECT_EQ(Words[0], reinterpret_cast<uintptr_t>(&Found));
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

namespace {
// The guarded switch over the reasons of one kind.
int whichLookup(int Key) {
  if (auto Why = find(Key).reasonAs<LookupError>())
    switch (*Why) {
    case LookupError::NotFound:
      return 1;
    case LookupError::Ambiguous:
      return 2;
    }
  return 0;
}
} // namespace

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

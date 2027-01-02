//===- Maker.cpp - Errors made in C++ for the Result.h tests ----*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// A shared library, built as C++14, that makes errors and hands them, as the
// word that crosses libraries, to the tests in another binary.
// It also configures Result.h for another project, otherlib.
//
//===----------------------------------------------------------------------===//

// This library defines the symbols of the check modes of sample and
// otherlib, which the tests reference (see Result.h).
#define SAMPLE_DEFINE_ABI_BREAKING_CHECKS
#define OTHERLIB_DEFINE_ABI_BREAKING_CHECKS
#include "Maker.h"

#include "Kinds.h"
#include "OtherLib.h" // IWYU pragma: keep: defines its guard symbol
#include "SampleErrors.h"

#include <atomic>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// The C form of an Error, for the functions below.
using sample_result::detail::Access;

namespace {
std::atomic<int> Live{0};

// Lives as long as the box that holds it, and keeps the text of a payload.
struct Counted {
  std::unique_ptr<std::string> Text;
  explicit Counted(std::string T = std::string())
      : Text(new std::string(std::move(T))) {
    ++Live;
  }
  Counted(Counted&& O) noexcept : Text(std::move(O.Text)) { ++Live; }
  Counted(const Counted&) = delete;
  Counted& operator=(const Counted&) = delete;
  Counted& operator=(Counted&&) = delete;
  ~Counted() { --Live; }
};
} // namespace

static project::Error makeParse(unsigned Reason, const char* Text) {
  Counted Owner(Text);
  const project::ParseError P{static_cast<project::ParseError::Reason>(Reason),
                              Owner.Text->c_str()};
  return project::Error::make(P, std::move(Owner));
}

namespace {
// Owns the candidates of an overload error.
template <typename CandidateT> struct Candidates {
  Counted Alive;
  std::vector<CandidateT> Items;
};
} // namespace

template <typename ErrorT, typename PayloadT, typename CandidateT>
static ErrorT makeOverload(std::vector<CandidateT> Made) {
  Candidates<CandidateT> Owner{Counted(), std::move(Made)};
  PayloadT P;
  P.Candidates = sample_result::ListView<CandidateT>::of(Owner.Items.data(),
                                                         Owner.Items.size());
  return ErrorT::make(P, std::move(Owner));
}

extern "C" {
sample_error test_make_parse(unsigned Reason, const char* Text) {
  return Access::release(makeParse(Reason, Text));
}

sample_error test_make_parse_v2(unsigned Reason, const char* Text,
                                unsigned Line) {
  Counted Owner(Text);
  const newer::ParseError P{static_cast<project::ParseError::Reason>(Reason),
                            Owner.Text->c_str(), Line};
  return Access::release(newer::Error::make(P, std::move(Owner)));
}

sample_error test_make_new_reason() {
  return Access::release(newer::Error(newer::LookupError::Hidden));
}

sample_error test_make_overload(int Newer) {
  if (Newer)
    return Access::release(makeOverload<newer::Error, newer::OverloadError>(
        std::vector<newer::Candidate>{{1, 10}, {2, 20}}));
  return Access::release(makeOverload<project::Error, project::OverloadError>(
      std::vector<project::Candidate>{{1}, {2}}));
}

sample_error test_make_added_reason() {
  return Access::release(newer::Error(newer::AddedReason::A));
}

int test_live_errors() { return Live.load(); }

void test_keep(const void* /*p*/) {}
}

//===- Kinds.h - The errors of the Result.h tests ---------------*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// What a project writes to use Result.h, in two versions: project, and newer,
// which added a reason, grew a payload and the struct in a list of another
// one, and added two kinds.
//
//===----------------------------------------------------------------------===//

#ifndef CPPINTEROP_UNITTESTS_RESULT_KINDS_H // NOLINT(llvm-header-guard)
#define CPPINTEROP_UNITTESTS_RESULT_KINDS_H

// C++ only: empty where a tool takes this header for C.
#ifdef __cplusplus

#include "SampleErrors.h"

#include <cstdint>
#include <string>

namespace project {
enum class LookupError : uint8_t { NotFound = 1, Ambiguous };
inline std::string describe(LookupError E) {
  return "lookup " + std::to_string(static_cast<int>(E));
}

struct ParseError {
  enum Reason : uint8_t { Eof = 1, Token } Why;
  const char* Text;
};
inline std::string describe(const ParseError& E) { return E.Text; }

// Another kind with a payload.
struct OtherError {};
inline std::string describe(const OtherError& /*E*/) { return "other"; }

struct Candidate {
  int Rank;
};
struct OverloadError {
  sample_result::ListView<Candidate> Candidates;
};
inline std::string describe(const OverloadError& /*E*/) { return "overload"; }

struct Errors {
  using Kinds =
      sample_result::Kinds<LookupError, ParseError, OtherError, OverloadError>;
};
using Error = sample_result::Error<Errors>;
using Reason = sample_result::Reason<Errors>;
template <typename T, typename E = Reason>
using Result = sample_result::Result<T, E>;
} // namespace project

namespace newer {
enum class LookupError : uint8_t { NotFound = 1, Ambiguous, Hidden };
inline std::string describe(LookupError E) {
  return "lookup " + std::to_string(static_cast<int>(E));
}
struct ParseError {
  project::ParseError::Reason Why;
  const char* Text;
  unsigned Line;
};
inline std::string describe(const ParseError& E) { return E.Text; }
struct Candidate {
  int Rank;
  int Extra;
};
struct OverloadError {
  sample_result::ListView<Candidate> Candidates;
};
inline std::string describe(const OverloadError& /*E*/) { return "overload"; }
enum class AddedReason : uint8_t { A = 1 };
inline std::string describe(AddedReason /*E*/) { return "added"; }
struct AddedError {};
inline std::string describe(const AddedError& /*E*/) { return "added payload"; }
struct Errors {
  using Kinds =
      sample_result::Kinds<LookupError, ParseError, project::OtherError,
                           OverloadError, AddedReason, AddedError>;
};
using Error = sample_result::Error<Errors>;
} // namespace newer

#endif // __cplusplus

#endif // CPPINTEROP_UNITTESTS_RESULT_KINDS_H

//===--- BenchMain.cpp - CppInterOpTests' main, and its --bench mode ------===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// CppInterOpTests runs the unit tests, and then checks that their measured
// regions cover CppInterOp.td. With --bench, it runs the tests with regions
// alone, in-process, their regions measured; see BenchSupport.h and
// benchmarks/README.md:
//
//   --bench                 every region, N calls each
//   --bench --hot=S         the regions of the Hot functions, S times N
//   --bench --list          each region's row, N, function (- for a
//                           scenario), class and whether it is Hot (1),
//                           tab-separated
//   --bench --list-watch    bench-watch.json: the hot functions and their
//                           rows, and each row's class
//   --bench --startup       creates an interpreter alone
//
// BENCH_OPS, if set, is every region's N.
//
//===----------------------------------------------------------------------===//

#include "BenchSupport.h"
#include "Utils.h"

#include "llvm/ADT/STLExtras.h"

#include "gtest/gtest.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include <stdlib.h> // setenv; NOLINT(modernize-deprecated-headers)

#ifdef __ELF__
extern "C" void bench_region_begin(const char*) __attribute__((weak));
extern "C" void bench_region_end(long) __attribute__((weak));
#else
// Only ELF platforms have benchmark-measure's preload.
static void (*const bench_region_begin)(const char*) = nullptr;
static void (*const bench_region_end)(long) = nullptr;
#endif

namespace bench {

Mode RunMode = Mode::Test;
long Ops = 0;
long HotScale = 1;

namespace {
struct Row {
  std::string Name;
  long N;
  bool Scenario;
  BenchAPI API;
  APIClass Class;
  std::string File;
  int Line;
  /// The outcome of its last test run, and the test run's number.
  bool Set = false;
  long long Value = 0;
  long Run = 0;
};
} // namespace

/// The number of the test that runs; a test's --gtest_repeat and its
/// out-of-process run are others.
static long TestRun = 0;
namespace {
struct CountRuns : ::testing::EmptyTestEventListener {
  void OnTestStart(const ::testing::TestInfo& /*Info*/) override { ++TestRun; }
};
} // namespace

/// The regions, in the order they first ran.
static std::vector<Row>& rows() {
  static std::vector<Row> All;
  return All;
}
namespace {
struct Test {
  std::string Name; // Suite.Name; a typed test's in-process run
  std::string Suite;
  std::string Short;
  bool Hot;
  bool HasHot = false;
};
} // namespace

/// The tests that have regions.
static std::vector<Test>& tests() {
  static std::vector<Test> All;
  return All;
}

int addTest(const char* Test, const char* Suite, const char* Name, bool Hot) {
  const std::string Run = std::string_view(Test) == "TYPED_TEST"
                              ? std::string("/") + InProcessJITConfig::name
                              : "";
  tests().push_back({std::string(Suite) + Run + "." + Name, Suite, Name, Hot});
  return 0;
}

/// The registered test that is running, or null.
static Test* current() {
  const ::testing::TestInfo* T =
      ::testing::UnitTest::GetInstance()->current_test_info();
  if (!T)
    return nullptr;
  const std::string_view Suite = T->test_suite_name();
  for (Test& X : tests())
    if (X.Short == T->name() && Suite.substr(0, Suite.find('/')) == X.Suite)
      return &X;
  return nullptr;
}

// The rows' rules of ci-workflows' run records (bench_record.NAME).
static bool validName(std::string_view N) {
  return !N.empty() && N.size() <= 200 && N.front() != ' ' &&
         llvm::all_of(N, [](char C) { return C >= 0x20 && C <= 0x7e; });
}

void Region::add(BenchAPI API, APIClass Class, bool Scenario, const char* File,
                 int Line) {
  Test* T = current();
  EXPECT_TRUE(T) << "row \"" << Name << "\" is in a test that is not a "
                 << "MEASURED_..., which --bench does not run";
  if (T && !Scenario && info(API).Hot) {
    T->HasHot = true;
    EXPECT_TRUE(T->Hot) << "row \"" << Name << "\" is of a Hot function: "
                        << "its test is a HOT_MEASURED_TYPED_TEST";
  }
  for (size_t I = 0; I < rows().size(); ++I)
    if (const Row& R = rows()[I]; R.Name == Name) {
      EXPECT_TRUE(R.File == File && R.Line == Line)
          << "row \"" << Name << "\" is two regions, at " << R.File << ":"
          << R.Line << " and " << File << ":" << Line;
      RowIndex = I;
      return;
    }
  RowIndex = rows().size();
  EXPECT_TRUE(validName(Name))
      << "row \"" << Name
      << "\": a row is 1-200 printable ASCII characters, not starting with "
         "a space";
  rows().push_back({Name, N, Scenario, API, Class, File, Line});
}

Region::Region(BenchAPI API, const char* Name, long N, const char* File,
               int Line)
    : Name(Name), N(N), Measuring(RunMode == Mode::Measure ||
                                  (RunMode == Mode::Hot && info(API).Hot)) {
  add(API, info(API).Class, false, File, Line);
}

Region::Region(APIClass Class, const char* Name, long N, const char* File,
               int Line)
    : Name(Name), N(N), Measuring(RunMode == Mode::Measure) {
  add(BenchAPI{}, Class, true, File, Line);
}

bool Region::step() {
  switch (At) {
  case Phase::Start:
    // A test runs the body twice, to see that it repeats; another mode
    // that does not measure it, once. A measured region warms up with
    // three calls, so that first-call caches are warm, then counts N.
    GotSet = false;
    GotValue = 0;
    if (Measuring) {
      At = Phase::Warm;
      Left = 3;
    } else {
      At = Phase::Run;
      Left = 1;
    }
    break;
  case Phase::Run:
    if (RunMode != Mode::Test) {
      At = Phase::Done;
      return false;
    }
    At = Phase::Again;
    Left = 1;
    WasSet = GotSet;
    WasValue = GotValue;
    break;
  case Phase::Again: {
    // Why: a call whose outcome changes from one run to the next measures
    // another path than the test checks.
    EXPECT_TRUE(GotSet == WasSet && GotValue == WasValue)
        << "row \"" << Name << "\": the second run's outcome differs";
    // Why: nor may a loop that feeds the row other inputs.
    Row& R = rows().at(RowIndex);
    EXPECT_TRUE(R.Run != TestRun || (R.Set == GotSet && R.Value == GotValue))
        << "row \"" << Name << "\" runs again in its test with another "
        << "outcome";
    R.Set = GotSet;
    R.Value = GotValue;
    R.Run = TestRun;
    At = Phase::Done;
    return false;
  }
  case Phase::Warm:
    At = Phase::In;
    N = Ops > 0 ? Ops : N * (RunMode == Mode::Hot ? HotScale : 1);
    Left = N;
    if (bench_region_begin)
      bench_region_begin(Name);
    break;
  case Phase::In:
    if (bench_region_end)
      bench_region_end(N);
    At = Phase::Done;
    return false;
  case Phase::Done:
    return false;
  }
  return next();
}

// A region's calls with one name add up, so a pause closes it, adding no
// calls, and a resume opens it again.
long Region::open() {
  At = Phase::In;
  N = Ops > 0 ? Ops : N * (RunMode == Mode::Hot ? HotScale : 1);
  if (bench_region_begin)
    bench_region_begin(Name);
  return N;
}

void Region::close() const {
  if (bench_region_end)
    bench_region_end(N);
}

void Region::pause() const {
  if (At == Phase::In && bench_region_end)
    bench_region_end(0);
}

void Region::resume() const {
  if (At == Phase::In && bench_region_begin)
    bench_region_begin(Name);
}

/// The coverage of CppInterOp.td, once every test with regions ran: each def
/// has a region or a NotBenchmarked reason, and one that has an error case
/// has a region of it, a row "E ...".
class Coverage : public ::testing::Environment {
public:
  void TearDown() override {
    const ::testing::UnitTest& U = *::testing::UnitTest::GetInstance();
    size_t Ran = 0;
    for (int I = 0; I < U.total_test_suite_count(); ++I) {
      const ::testing::TestSuite& S = *U.GetTestSuite(I);
      for (int J = 0; J < S.total_test_count(); ++J)
        Ran += S.GetTestInfo(J)->should_run() &&
               llvm::any_of(tests(), [&](const Test& T) {
                 return T.Name ==
                        std::string(S.name()) + "." + S.GetTestInfo(J)->name();
               });
    }
    if (Ran != tests().size())
      return;
    std::vector<int> Rows(APIs.size());
    std::vector<int> Errors(APIs.size());
    for (const Row& R : rows())
      if (!R.Scenario) {
        ++Rows.at(static_cast<size_t>(R.API));
        Errors.at(static_cast<size_t>(R.API)) += R.Name.rfind("E ", 0) == 0;
      }
    for (size_t I = 0; I < APIs.size(); ++I) {
      const APIInfo& X = APIs.at(I);
      if (!Rows.at(I) && !*X.NotBenchmarked)
        ADD_FAILURE() << X.Name
                      << " has no measured region; make one of its calls in "
                         "a test a region (BenchSupport.h), or set "
                         "NotBenchmarked in lib/CppInterOp/CppInterOp.td";
      if (Rows.at(I) && *X.NotBenchmarked)
        ADD_FAILURE() << X.Name << " has a measured region; drop its "
                      << "NotBenchmarked";
      if (X.ErrorCase && Rows.at(I) && !Errors.at(I))
        ADD_FAILURE() << X.Name << " has no region of an error case (a row "
                      << "\"E ...\"); add one, or set ErrorCase = false in "
                      << "lib/CppInterOp/CppInterOp.td";
      if (!X.ErrorCase && Errors.at(I))
        ADD_FAILURE() << X.Name << " has a region of an error case; drop "
                      << "its ErrorCase = false";
      if (X.Hot && *X.NotBenchmarked)
        ADD_FAILURE() << X.Name << " is Hot but NotBenchmarked";
    }
    for (const Test& T : tests())
      if (T.Hot && !T.HasHot)
        ADD_FAILURE() << T.Name << " has no region of a Hot function; drop "
                      << "its HOT_";
  }
};

/// \p S as a JSON string; the names are printable ASCII.
static std::string json(const std::string& S) {
  std::string Out = "\"";
  for (char C : S) {
    if (C == '"' || C == '\\')
      Out += '\\';
    Out += C;
  }
  return Out + "\"";
}

/// bench-watch.json, as ci-workflows' docs/benchmarks.md describes it:
/// cppinterop-tblgen's parts with the rows.
static void listWatch() {
  std::string Out = R"({"version": 1, "watch": [)";
  const char* Sep = "";
  auto Rows = [](auto Keep) {
    std::string Names;
    for (const Row& R : rows())
      if (Keep(R))
        Names += (Names.empty() ? "" : ", ") + json(R.Name);
    return Names;
  };
#define CPPINTEROP_BENCH_HOT(Name, Json)                                       \
  Out += Sep + std::string("\n ") + (Json) + Rows([](const Row& R) {           \
           return !R.Scenario && R.API == BenchAPI::Name;                      \
         }) +                                                                  \
         "]}";                                                                 \
  Sep = ",";
#include "CppInterOpBench.inc"
  Out += "],\n \"categories\": {";
  Sep = "";
#define CPPINTEROP_BENCH_CLASS(Name, Shown)                                    \
  Out += Sep + std::string("\n  ") + json(Shown) + ": [" +                     \
         Rows([](const Row& R) { return R.Class == APIClass::Name; }) + "]";   \
  Sep = ",";
#include "CppInterOpBench.inc"
  std::fputs((Out + "}}\n").c_str(), stdout);
}

/// The classes' names, as CppInterOpAPI.td's defs.
static constexpr std::array ClassNames = {
#define CPPINTEROP_BENCH_CLASS(Name, Shown) #Name,
#include "CppInterOpBench.inc"
};

/// \p S as a positive number; 0 if it is not one.
static long positive(const char* S) {
  char* End = nullptr;
  const long N = std::strtol(S, &End, 10);
  return End != S && !*End && N > 0 ? N : 0;
}

} // namespace bench

int main(int argc, char** argv) {
  using namespace bench;
  std::vector<char*> Args(argv, argv + argc);
  bool Bench = false;
  bool Startup = false;
  bool ListWatch = false;
  for (auto It = Args.begin() + 1; It != Args.end();) {
    const std::string_view Arg = *It;
    if (Arg == "--bench") {
      Bench = true;
    } else if (Arg == "--startup") {
      Startup = true;
    } else if (Arg == "--list") {
      RunMode = Mode::List;
    } else if (Arg == "--list-watch") {
      RunMode = Mode::List;
      ListWatch = true;
    } else if (Arg.substr(0, 6) == "--hot=") {
      RunMode = Mode::Hot;
      HotScale = positive(*It + 6);
      if (!HotScale) {
        std::fputs("CppInterOpTests: --hot=S takes a positive S\n", stderr);
        return 2;
      }
    } else {
      ++It;
      continue;
    }
    It = Args.erase(It);
  }
  if ((Startup || RunMode != Mode::Test) && !Bench) {
    std::fputs("CppInterOpTests: --startup, --list, --list-watch and --hot "
               "go with --bench\n",
               stderr);
    return 2;
  }
  if (Startup) {
    // Why the region: benchmark-measure records a process (its time and
    // peak RSS) only if it recorded a region.
    if (bench_region_begin)
      bench_region_begin("startup");
    Cpp::CreateInterpreter({"-std=c++17"});
    if (bench_region_end)
      bench_region_end(1);
    return 0;
  }
  std::string Filter;
  if (Bench) {
    if (RunMode == Mode::Test)
      RunMode = Mode::Measure;
    if (const char* E = std::getenv("BENCH_OPS"))
      Ops = positive(E);
    // The tests with regions, in-process; with --hot, those of the Hot
    // functions.
    Filter = "--gtest_filter=";
    for (const Test& T : tests())
      if (RunMode != Mode::Hot || T.Hot)
        Filter += (Filter.back() == '=' ? "" : ":") + T.Name;
    Args.push_back(Filter.data());
    // OutputCheck.cpp's capture of what each test prints: not measured.
    ::setenv("CPPINTEROP_TEST_OUTPUT", "off", 1);
  }
  int Argc = static_cast<int>(Args.size());
  ::testing::InitGoogleTest(&Argc, Args.data());
  if (Bench) {
    // Only what the mode prints goes to stdout.
    ::testing::TestEventListeners& L =
        ::testing::UnitTest::GetInstance()->listeners();
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): gtest's ownership.
    delete L.Release(L.default_result_printer());
  } else {
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): gtest takes it.
    ::testing::AddGlobalTestEnvironment(new Coverage);
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): gtest takes it.
    ::testing::UnitTest::GetInstance()->listeners().Append(new CountRuns);
  }
  const int Failed = RUN_ALL_TESTS();
  if (RunMode == Mode::List && !ListWatch)
    for (const Row& R : rows()) {
      const bool Hot = !R.Scenario && info(R.API).Hot;
      std::fputs((R.Name + "\t" + std::to_string(R.N) + "\t" +
                  (R.Scenario ? "-" : info(R.API).Name) + "\t" +
                  ClassNames.at(static_cast<size_t>(R.Class)) + "\t" +
                  (Hot ? "1" : "0") + "\n")
                     .c_str(),
                 stdout);
    }
  if (ListWatch)
    listWatch();
  return Failed;
}

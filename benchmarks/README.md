# CppInterOp's API benchmarks

Each benchmark is a call of an API function (a def of
`lib/CppInterOp/CppInterOp.td`) inside a unit test, marked as a measured
region with a row name; the test's assertions check its result. Most
regions mark a call that the test already made; the others add a call
next to the ones it makes. A *row* is the name a region's numbers are
reported under: one line of the comparison, keyed by that name. On a
pull request, the `benchmarks` job measures every row for the pull
request and its base, and the status comment's Perf line shows the
difference ([reading the Perf line](https://github.com/compiler-research/ci-workflows/blob/main/docs/benchmarks.md#reading-the-perf-line)).

Regions are measured on Linux only, where the benchmarks job preloads
the counters into the test binary. macOS builds and runs them as tests,
unmeasured. Windows, Emscripten and builds inside another project (LLVM,
ROOT) have no regions: each region's call runs once, as an ordinary
test (unittests/CppInterOp/CMakeLists.txt says why).

## Running them locally

The preset needs CMake 3.21 or later, the first to read
CMakePresets.json's schema version 3, and Ninja; CppInterOp's own
minimum, CMake 3.13, is for configuring without the preset. Set
`LLVM_DIR` and `Clang_DIR` to the directories of LLVMConfig.cmake and
ClangConfig.cmake, then:

```
cmake --preset benchmarks && cmake --build --preset benchmarks
build-benchmarks/unittests/CppInterOp/bin/Release/CppInterOpTests --bench
build-benchmarks/unittests/CppInterOp/bin/Release/CppInterOpTests --bench --list
```

The preset also writes build-benchmarks/bench-watch.json. It turns
`CPPINTEROP_ABI_BREAKING_CHECKS` off: the benchmarks measure the build
that users get, and both sides of a comparison must have the same check
mode, also with an LLVM that has assertions on.

## Writing a measurement

N is the number of calls `--bench` counts for a row, after 3 warm-up
calls; a test run makes 2 calls, whatever N is. `MEASURE` uses N = 200.
Give a smaller N to a slow call: the forms below that take N take it
after the row name.

| form | use |
|---|---|
| `MEASURE(API)(args...)` | the call `Cpp::API(args...)`, row `API`: `MEASURE(GetNamed)("C", ns)` |
| `MEASURE(API, "row")(args...)` | the same, another row name: `MEASURE(GetType, "E GetType(miss)")("testptr")` |
| `MEASURE_N(API, "row", N)(args...)` | as `MEASURE(API, "row")`, but N calls instead of 200 (for a slow call): `MEASURE_N(LoadLibrary, "LoadLibrary(loaded)", 50)("libTestSharedLib")` |
| `MEASURE_CALL(API, Cpp::Fn, "row", N)(args...)` | a def whose name is not its `Cpp::` function's, as an overload's def (`GetFunctionAddress_str` is `Cpp::GetFunctionAddress(const char*)`): `MEASURE_CALL(GetFunctionAddress_str, Cpp::GetFunctionAddress, "GetFunctionAddress_str", 200)("_Z2f1i")` |
| `CPPINTEROP_MEASURE(API, "row", N) { ... }` | a block, for a call that cannot repeat (a new name, an object to free): the set-up goes between `measured.pause()` and `measured.resume()`, the call in `bench::got(call)`; after the block, assert `bench::gotSet()` |
| `CPPINTEROP_MEASURE_SCENARIO(Class, "row", N) { ... }` | a block of more than one function, of class `Class` |
| `bench::out(V)` | an output container argument; it is emptied before each call, and an output argument without it does not compile |

The arguments are evaluated once, before the region; their conversions
to the parameter types are part of each call. A region calls its def's
own overload, so arguments of another overload do not compile. A test
with regions is a `MEASURED_TEST` or `MEASURED_TYPED_TEST`, or a
`HOT_MEASURED_TYPED_TEST` if it has a region of a Hot function (see
Hot functions).

## What the test run checks

`CppInterOpTests` (without `--bench`) runs each region twice and fails:

- if the outcome differs between the two runs, or when the row runs
  again in its test (a loop) with another outcome. The outcome is
  whether a handle or pointer is set (and which), a number's value, or a
  string's or container's size; a void call has none;
- if a row name is used by two regions, or is not 1-200 printable ASCII
  characters (not starting with a space);
- if a row is in a test that is not `MEASURED_...`, or a Hot function's
  row is in one that is not `HOT_MEASURED_...`;

and, once every test with regions has run, if a def breaks a rule of
"A new function" below, if a Hot def is `NotBenchmarked` (see the same
rules), or if a `HOT_` test has no region of a Hot function.

Some calls do their work only the first time (a cache fill, a library
load); later calls find it done, with the same outcome, so the test run
cannot tell them apart. A `MEASURE` row of such a call measures the
later calls: say so in its name (`LoadLibrary(loaded)`). To measure the
first call, use a `CPPINTEROP_MEASURE` block that sets up a fresh input
per call (`LoadLibrary`, `MakeFunctionCallable(first)`).

## Adding, changing and removing a region

- **A row name** keys the comparison, the accepted rows and the history:
  the function's name for a success, `E <Function>(<case>)` for a failure.
- **A new function:** add its def and a measured region in one of its
  tests, or `let NotBenchmarked = "<why>";` in the def. If the function
  can fail, also measure a failing call, in a region named
  `E <Function>(<case>)`. If it has no failing input worth measuring,
  say so with `let ErrorCase = false;` in the def instead; a function
  that returns a `Cpp::Result` has one, and cppinterop-tblgen refuses
  its `ErrorCase = false`. The test run checks the rest once every test
  with regions has run.
- **A changed signature:** its regions stop compiling; fix them in the
  same pull request. Each side of the comparison builds its own tests.
- **A removed function:** remove its def and its regions.
- **A renamed row or function:** rename it, and add `"Old": "New"` to
  `.github/benchmarks/renames.json` (create it if absent).
- **A row that measures something else** (another call or input), gets a
  new name. **Retuning N** changes the row's numbers: do it in a pull
  request of its own. **Deprecated functions** are measured until removed.

## Classes and thresholds

Each def has a `Class`, by the error model's rule: reflection is bare
metal, generation and execution are long, and a mix takes the class of
its worst case. Review checks it; the test run does not.

| class | what | thresholds (`.github/benchmarks/thresholds.json`) |
|---|---|---|
| `Reflection` | predicates, getters, list lookups that do not change the AST | instructions 1%, any further allocation 🔴 |
| `Lookup` | lookups by name that can miss | as Reflection |
| `ASTMutation` | reflection that completes a class, instantiates, declares implicit members or forces a definition | instructions 2% |
| `Generation` | compiles, JITs, links, loads, constructs, destroys, calls, evaluates; the interpreter's lifetime, paths, streams | instructions 2% |

The thresholds apply to the difference between the two sides. Both
sides build against an assertions-on LLVM 23, so an added assertion
shows as a cost.

## Hot functions

`let Hot = true;` in a def makes its rows hot: instructions beyond 1% or
any further allocation per call 🔴, growing retained bytes ⚠, and time
per call measured (`--bench --hot=50`, 15 interleaved runs a side, ⚠
beyond 5% when the runs do not overlap). The Perf line's "Watched
functions" shows `Cpp::<function>`'s own and inclusive instructions per
call. `let Watch = [...]` adds functions as callgrind names them (an
inlined one has no entry: watch its caller), and implies Hot.

| function | why |
|---|---|
| `GetFunctionAddress_str`, `GetFunctionAddress_fn` | every function a binding calls is resolved through them |
| `MakeFunctionCallable`, `MakeFunctionCallable_interp` | the wrapper of every call from a binding (JitCall); `make_wrapper` watched |
| `BestOverloadFunctionMatch` | overload resolution of overloaded and templated calls |
| `IsSubclass` | asked for each argument a binding converts to a base class |

## Layout-sensitive rows

Some rows count a different number of instructions when the heap or
the stack starts elsewhere: a hash of pointers probes another number of
times, the allocator walks other bins. Such a row can move by tens of
percent between two builds of one commit. `BENCH_LAYOUT=<seed>`, 1 to 64
(any other value exits with status 2), changes the layout: before the
tests, it allocates and keeps blocks whose number and sizes depend on
the seed, and before each test, blocks that depend on the seed and the
test's name, half of them freed again. The process's own environment,
which the stack starts after, is the runner's to pad.

A caller of ci-workflows' benchmarks workflow can opt in to re-measure
the tests of each 🔴 instructions row under a few seeds, base and head,
`BENCH_FILTER` naming the tests; a row whose change depends on the
layout is reported as layout-sensitive instead of 🔴 ([layout-sensitive
rows](https://github.com/compiler-research/ci-workflows/blob/main/docs/benchmarks.md#layout-sensitive-rows)).
bench-watch.json's `"tests"` gives each test's rows, by the test's gtest
name.

## Command-line reference

| command | does |
|---|---|
| `CppInterOpTests --bench` | runs the tests with regions in-process: each region's call 3 times, then N times between `bench_region_begin` and `bench_region_end`, which ci-workflows' benchmark-measure counts (instructions, allocations, retained bytes, time) |
| `--bench --list` | lists the rows, tab-separated: row, N, function (`-` for a scenario), class, 1 if Hot |
| `--bench --list-watch` | prints bench-watch.json: the hot functions, their rows, each row's class and each test's rows |
| `--bench --hot=S` | runs the `HOT_MEASURED_...` tests alone and measures only their Hot functions' regions, S×N calls each |
| `--bench --startup` | creates an interpreter alone (the start-up's time and RSS) |
| `BENCH_OPS=N` | replaces every region's N (also with `--hot`) |
| `BENCH_FILTER=T1:T2` | `--bench` runs the tests named (gtest names, as bench-watch.json's `"tests"` has them) alone; fails if it names none |
| `BENCH_LAYOUT=<seed>` | `--bench` runs on another heap layout ([layout-sensitive rows](#layout-sensitive-rows)) |

if (EMSCRIPTEN)
  # Build a .html shell alongside the .js main module.
  set(CMAKE_EXECUTABLE_SUFFIX ".html")

  string(REPLACE "@" "@@" ESCAPED_SYSROOT_PATH "${SYSROOT_PATH}")
  # Explanation of Emscripten-specific link flags for CppInterOp tests:
  #
  # MAIN_MODULE=1:
  # Enables the test binary as the main WebAssembly module, allowing dynamic
  # linking of side modules (TestSharedLib).
  #
  # ALLOW_MEMORY_GROWTH=1:
  # Lets the WebAssembly linear memory grow at runtime. Without it we hit
  # abortOnCannotGrowMemory during the tests.
  #
  # STACK_SIZE=32mb / INITIAL_MEMORY=64mb:
  # Chosen to match xeus-cpp-lite
  # (https://github.com/jupyter-xeus/xeus/blob/main/cmake/WasmBuildOptions.cmake#L35-L36).
  # Smaller values trigger out-of-bounds memory accesses while running the tests.
  #
  # --preload-file ${SYSROOT_PATH}/include@/include:
  # Preloads the system include directory into the Emscripten VFS so headers
  # are available at runtime.
  #
  # --emrun:
  # Makes emrun drive the .html shell and pipe stdout back to the terminal.
  #
  # --pre-js emrun_sync_output.js:
  # Sends that output to emrun in batches of lines, with synchronous requests.
  # emrun's own asynchronous request per line piles up in the browser while
  # the tests hold the main thread, until headless Chromium runs out of
  # resources; see the file. It takes effect only if preRun runs after emrun's
  # --post-js, which holds without MODULARIZE and with asynchronous
  # compilation; otherwise it prints a warning before main.
  set(CPPINTEROP_COMMON_WASM_TEST_COMPILE_FLAGS
    "SHELL:${CPPINTEROP_EXTRA_WASM_FLAGS}"
  )
  set(CPPINTEROP_COMMON_WASM_TEST_LINK_FLAGS
    "SHELL:${CPPINTEROP_EXTRA_WASM_FLAGS}"
    "SHELL:-s MAIN_MODULE=1"
    "SHELL:-s ALLOW_MEMORY_GROWTH=1"
    "SHELL:-s STACK_SIZE=32mb"
    "SHELL:-s INITIAL_MEMORY=64mb"
    "SHELL:--preload-file ${ESCAPED_SYSROOT_PATH}/include@/include"
    "SHELL:--emrun"
    "SHELL:--pre-js ${CMAKE_CURRENT_SOURCE_DIR}/emrun_sync_output.js"
  )
  set(CPPINTEROP_COMMON_WASM_TEST_LINK_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/emrun_sync_output.js"
  )
endif()

add_cppinterop_unittest(CppInterOpTests
  CAPITest.cpp
  CommentReflectionTest.cpp
  CppInterOpThunksTest.cpp
  DiagnosticTest.cpp
  EnumReflectionTest.cpp
  ErrorTest.cpp
  FunctionReflectionTest.cpp
  HandleTypesTest.cpp
  InterpreterTest.cpp
  JitTest.cpp
  ScopeReflectionTest.cpp
  TypeReflectionTest.cpp
  Utils.cpp
  VariableReflectionTest.cpp
)
# The same tests with tracing on (CPPINTEROP_LOG), which is when a traced
# function checks that it returns through INTEROP_RETURN: the run above has it
# off. The check prints in every build and asserts only with assertions. The
# reproducers that tracing writes go to a directory of the build, not the
# temporary directory (TMPDIR, or TEMP and TMP on Windows). Not on Emscripten,
# whose tests run in a browser through emrun, which the ENVIRONMENT of the
# test (CPPINTEROP_LOG) does not reach.
if(NOT EMSCRIPTEN)
  set(TRACED_TMPDIR ${CMAKE_CURRENT_BINARY_DIR}/traced-tmp)
  file(MAKE_DIRECTORY ${TRACED_TMPDIR})
  add_test(NAME cppinterop-TracedCppInterOpTests COMMAND CppInterOpTests)
  set_tests_properties(cppinterop-TracedCppInterOpTests PROPERTIES
    TIMEOUT "${TIMEOUT_VALUE}"
    ENVIRONMENT
      "CPLUS_INCLUDE_PATH=${CMAKE_BINARY_DIR}/etc;CPPINTEROP_LOG=1;TMPDIR=${TRACED_TMPDIR};TEMP=${TRACED_TMPDIR};TMP=${TRACED_TMPDIR}"
    FAIL_REGULAR_EXPRESSION "exited without calling INTEROP_RETURN")
endif()

if (NOT EMSCRIPTEN)
  # Emscripten has no GPU; CUDA tests are native-only. The VTableOverlay
  # tests need Cpp::Construct, whose placement-new JIT wrapper does not
  # compile under the Emscripten clang-repl (see FunctionReflection_Construct,
  # likewise skipped there).
  target_sources(CppInterOpTests PRIVATE CUDATest.cpp VTableOverlayTest.cpp)
endif()
if (CPPINTEROP_ENABLE_CLAD)
  target_sources(CppInterOpTests PRIVATE CladTest.cpp)
endif()

if(NOT WIN32)
  set_source_files_properties(VariableReflectionTest.cpp PROPERTIES COMPILE_FLAGS
    "-Wno-pedantic"
  )
endif()

# CAPITestC.c is C: it must compile as C, and the tests call its functions
# to use the C API as a C client does. Build it as a separate object
# library so it does not inherit C++-only flags (-Wno-deprecated-copy,
# -fno-rtti) that GCC's C frontend rejects under -Werror.
add_library(CAPITestC OBJECT CAPITestC.c)
target_compile_options(CAPITestC PRIVATE
  $<$<NOT:$<C_COMPILER_ID:MSVC>>:-Werror -Wall -Wno-unused-command-line-argument>
  $<$<C_COMPILER_ID:MSVC>:/WX /W3>)
target_include_directories(CAPITestC PRIVATE
  ${CMAKE_SOURCE_DIR}/include ${CMAKE_BINARY_DIR}/include)
if(TARGET CppInterOpTableGen)
  add_dependencies(CAPITestC CppInterOpTableGen)
endif()
target_link_libraries(CppInterOpTests PRIVATE CAPITestC)
# The tests pass the headers in APINotes/ to the interpreter by path. On
# Emscripten the interpreter reads them from the virtual file system, so
# preload them there at a fixed path, which also holds on Windows hosts.
# Only APINotes/ is mounted under /CppInterOp on Emscripten.
if (EMSCRIPTEN)
  set(CPPINTEROP_TEST_SRC_DIR "/CppInterOp")
  string(REPLACE "@" "@@" ESCAPED_APINOTES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/APINotes")
  target_link_options(CppInterOpTests PRIVATE
    "SHELL:--preload-file ${ESCAPED_APINOTES_DIR}@${CPPINTEROP_TEST_SRC_DIR}/unittests/CppInterOp/APINotes"
  )
else()
  set(CPPINTEROP_TEST_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
endif()
target_compile_definitions(CppInterOpTests PRIVATE
  "CPPINTEROP_SRC_DIR=\"${CPPINTEROP_TEST_SRC_DIR}\""
)

# cling reads its runtime modulemaps from the directory that holds
# cling/Interpreter/RuntimeUniverse.h. A test that runs with -fmodules
# passes this prefix as an include path.
if (CPPINTEROP_USE_CLING)
  target_compile_definitions(CppInterOpTests PRIVATE
    "CPPINTEROP_CLING_INCLUDE_DIR=\"${CLING_INSTALL_PREFIX}/include\""
  )
endif()

set_source_files_properties(InterpreterTest.cpp PROPERTIES COMPILE_DEFINITIONS
  "LLVM_BINARY_DIR=\"${LLVM_BINARY_DIR}\""
)

add_cppinterop_unittest(DynamicLibraryManagerTests
  DynamicLibraryManagerTest.cpp
  Utils.cpp
)
if(EMSCRIPTEN)
  set(TEST_SHARED_LIBRARY_PATH "${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>/")
  string(REPLACE "@" "@@" ESCAPED_TEST_SHARED_LIBRARY_PATH "${TEST_SHARED_LIBRARY_PATH}")
  target_link_options(DynamicLibraryManagerTests PRIVATE
    "SHELL:--preload-file ${ESCAPED_TEST_SHARED_LIBRARY_PATH}/libTestSharedLib.so@/libTestSharedLib.so"
  )
endif()

add_cppinterop_unittest(TracingTests
  TracingTests.cpp
  Utils.cpp
)
# Derive both prefixes from this directory: CMAKE_BINARY_DIR is the top
# project's build dir when CppInterOp is a subproject. The CPPINTEROP_BIN_DIR
# environment variable overrides the artifacts prefix at run time (TestPaths.h).
target_compile_definitions(TracingTests PRIVATE
  "CPPINTEROP_SRC_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/../..\""
  "CPPINTEROP_BIN_DIR=\"${CMAKE_CURRENT_BINARY_DIR}/../..\""
)
# GCC 12 and (less often) 13/14 emit a -Wmaybe-uninitialized false positive
# inside libstdc++'s <regex> headers when the std::function subobject of
# std::__detail::_State is move-constructed. The analysis only fails once the
# inliner is perturbed, so sanitizer builds (which insert shadow-memory
# barriers and inline less) are where this reliably surfaces. Clang and newer
# GCCs are fine. See gcc bug 105562 and friends.
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  set_source_files_properties(TracingTests.cpp
    PROPERTIES COMPILE_FLAGS "-Wno-maybe-uninitialized")
endif()

# Checks that the kinds and reasons of CppInterOp.td are those of Error.h.
if(TARGET CppInterOpErrorChecks)
  add_dependencies(CppInterOpTests CppInterOpErrorChecks)
  set_property(SOURCE ErrorTest.cpp APPEND PROPERTY INCLUDE_DIRECTORIES
    ${CPPINTEROP_BINARY_DIR}/unittests-gen)
  set_property(SOURCE ErrorTest.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    CPPINTEROP_HAVE_ERROR_KINDS_CHECK)
  if(NOT MSVC)
    set_property(SOURCE ErrorTest.cpp APPEND PROPERTY COMPILE_OPTIONS
      -Werror=switch)
  endif()
endif()

add_subdirectory(TestSharedLib)
add_dependencies(DynamicLibraryManagerTests TestSharedLib)

# The measured regions of the *Test.cpp files (BenchSupport.h,
# benchmarks/README.md), which `CppInterOpTests --bench` measures. Only
# Linux measures them: ci-workflows' benchmark-measure preloads the
# bench_region_begin/end hooks that BenchMain.cpp declares weak on ELF.
# macOS builds and runs them unmeasured. Elsewhere a region runs its call
# once, as an ordinary test:
# - Windows: BenchSupport.h and BenchMain.cpp use GNU attributes and
#   pragmas and POSIX setenv, which MSVC lacks;
# - Emscripten: its tests have their own main() (main.cpp), and its
#   cppinterop-tblgen is a .js file that runs under Node;
# - in-tree builds: only the standalone benchmarks preset builds them, so
#   an embedding build (LLVM, ROOT) gets no extra generated header and no
#   bench-watch.json in its top build directory.
if(CPPINTEROP_BUILT_STANDALONE AND NOT EMSCRIPTEN AND UNIX)
  set(_td_dir ${CppInterOp_SOURCE_DIR}/lib/CppInterOp)
  # As lib/CppInterOp's .inc files, less Emscripten's.
  if(CPPINTEROP_TABLEGEN_EXE)
    set(_tblgen ${CPPINTEROP_TABLEGEN_EXE})
    set(_tblgen_deps)
  else()
    set(_tblgen $<TARGET_FILE:cppinterop-tblgen>)
    set(_tblgen_deps cppinterop-tblgen)
  endif()
  add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/CppInterOpBench.inc
    COMMAND ${_tblgen} -I${_td_dir} -gen-cppinterop-bench
      ${_td_dir}/CppInterOp.td -o ${CMAKE_CURRENT_BINARY_DIR}/CppInterOpBench.inc
    DEPENDS ${_tblgen_deps} ${_td_dir}/CppInterOp.td ${_td_dir}/CppInterOpAPI.td
    COMMENT "Generating CppInterOpBench.inc...")
  # Also for tools that read the sources without building them
  # (clang-tidy-review).
  add_custom_target(CppInterOpBenchInc
    DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/CppInterOpBench.inc)
  # BenchMain.cpp's main() takes the place of gtest_main's.
  target_sources(CppInterOpTests PRIVATE BenchMain.cpp)
  target_include_directories(CppInterOpTests PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR})
  target_compile_definitions(CppInterOpTests PRIVATE CPPINTEROP_MEASURED
    "CPPINTEROP_BENCH_LIBDIR=\"$<TARGET_FILE_DIR:TestSharedLib>\"")
  add_dependencies(CppInterOpTests CppInterOpBenchInc TestSharedLib)
  # bench-watch.json, the hot functions and every row's class, for the
  # benchmarks preset's build (CMakePresets.json). The run's diagnostics,
  # of the error cases, go to bench-watch.log.
  add_custom_command(
    OUTPUT ${CMAKE_BINARY_DIR}/bench-watch.json
    COMMAND CppInterOpTests --bench --list-watch
      > ${CMAKE_BINARY_DIR}/bench-watch.json
      2> ${CMAKE_BINARY_DIR}/bench-watch.log
    DEPENDS CppInterOpTests
    COMMENT "Generating bench-watch.json..."
    VERBATIM)
  add_custom_target(cppinterop-bench-watch
    DEPENDS ${CMAKE_BINARY_DIR}/bench-watch.json)
  # BENCH_FILTER runs the tests it names alone, which bench-watch.json's
  # "tests" lists with their rows; BENCH_LAYOUT changes nothing else.
  set(_doxygen_null CppInterOpTest/InProcessJIT.CommentReflection_DoxygenNullPtr)
  add_test(NAME cppinterop-BenchFilter
    COMMAND CppInterOpTests --bench --list-watch)
  set_tests_properties(cppinterop-BenchFilter PROPERTIES
    ENVIRONMENT "BENCH_FILTER=${_doxygen_null}:NoSuch.Test;BENCH_LAYOUT=3"
    PASS_REGULAR_EXPRESSION
      "\"tests\": {\n  \"${_doxygen_null}\": \\[\"E GetDoxygenComment\\(null\\)\"\\]}}"
    FAIL_REGULAR_EXPRESSION "\"GetDoxygenComment\"")
  add_test(NAME cppinterop-BenchFilterNone
    COMMAND CppInterOpTests --bench --list)
  set_tests_properties(cppinterop-BenchFilterNone PROPERTIES
    ENVIRONMENT BENCH_FILTER=NoSuch.Test
    PASS_REGULAR_EXPRESSION "BENCH_FILTER names no test")
else()
  # No regions to list: the benchmarks preset builds the tests alone.
  add_custom_target(cppinterop-bench-watch)
endif()

# The shared library carries CppInterOp's version in its SONAME, so that a
# client built against another release does not load it.
if(BUILD_SHARED_LIBS AND CPPINTEROP_SHARED_LIBRARY_VERSIONING AND UNIX
   AND NOT APPLE AND NOT EMSCRIPTEN AND CMAKE_READELF)
  add_test(NAME cppinterop-Soname
    COMMAND ${CMAKE_READELF} -d $<TARGET_FILE:CppInterOp>)
  string(REPLACE "." "\\." _soname_version
    "${CPPINTEROP_VERSION_MAJOR}.${CPPINTEROP_VERSION_MINOR}")
  set_tests_properties(cppinterop-Soname PROPERTIES PASS_REGULAR_EXPRESSION
    "soname: \\[libCppInterOp\\.so\\.${_soname_version}\\]")
endif()

# CppInterOp's configuration of Result.h, Error.h, compiles as C, and as C++17
# in an extern "C" block; every other test includes it in C++ outside one.
# Result.h itself is tested in unittests/Result.
if(CPPINTEROP_COMPILE_TESTS AND NOT EMSCRIPTEN)
  set(_error_header_flags -fsyntax-only -Wall -Wextra -pedantic -Werror
    -I${CMAKE_CURRENT_SOURCE_DIR}/../../include -I${CPPINTEROP_BINARY_DIR}/include)
  add_test(NAME cppinterop-ErrorHeader-c
    COMMAND ${CPPINTEROP_TEST_CC} -x c -std=c11 ${_error_header_flags}
      ${CMAKE_CURRENT_SOURCE_DIR}/ErrorHeaderCheck.c)
  add_test(NAME cppinterop-ErrorHeader-c++17-extern-c
    COMMAND ${CPPINTEROP_TEST_CXX} -x c++ -std=c++17 -DCHECK_EXTERN_C
      ${_error_header_flags} ${CMAKE_CURRENT_SOURCE_DIR}/ErrorHeaderCheck.c)
  # And in Objective-C and Objective-C++, with the names of <objc/objc.h>
  # (unittests/Result/ObjCNames.h). Clang only.
  set(_error_header_objc -fobjc-arc -fobjc-runtime=macosx-10.15
    -include ${CMAKE_CURRENT_SOURCE_DIR}/../Result/ObjCNames.h
    ${_error_header_flags} ${CMAKE_CURRENT_SOURCE_DIR}/ErrorHeaderCheck.c)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    add_test(NAME cppinterop-ErrorHeader-objective-c
      COMMAND ${CPPINTEROP_TEST_CC} -x objective-c -std=c11
        ${_error_header_objc})
  endif()
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_test(NAME cppinterop-ErrorHeader-objective-c++
      COMMAND ${CPPINTEROP_TEST_CXX} -x objective-c++ -std=c++17
        ${_error_header_objc})
  endif()
  # Only Error.h requests CppInterOp's guard symbol.
  add_test(NAME cppinterop-ErrorHeader-stray-guard
    COMMAND ${CPPINTEROP_TEST_CC} -x c -std=c11 -DRESULT_H_DEFINE_CHECKS_SYMBOL
      ${_error_header_flags} ${CMAKE_CURRENT_SOURCE_DIR}/ErrorHeaderCheck.c)
  set_tests_properties(cppinterop-ErrorHeader-stray-guard PROPERTIES
    PASS_REGULAR_EXPRESSION "define CPPINTEROP_DEFINE_ABI_BREAKING_CHECKS instead")
endif()

# Downstream-DSO dlopen check that mirrors libcppyy-backend's contract:
# a SHARED lib using <CppInterOp/Dispatch.h> without linking against
# CppInterOp, dlopen'd by a standalone exec that also doesn't link.
# Any inline-header UND ref that the host lib can't satisfy at runtime
# trips here before the cppyy integration job.
if(NOT EMSCRIPTEN AND BUILD_SHARED_LIBS)
  add_subdirectory(TestDownstreamLib)

  set(_downstream_lib_path
    "${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>/${CMAKE_SHARED_LIBRARY_PREFIX}TestDownstreamLib${CMAKE_SHARED_LIBRARY_SUFFIX}")

  add_executable(TestDownstreamLoader EXCLUDE_FROM_ALL TestDownstreamLoader.cpp)
  add_dependencies(CppInterOpUnitTests TestDownstreamLoader TestDownstreamLib)
  target_compile_definitions(TestDownstreamLoader PRIVATE
    TEST_DOWNSTREAM_LIB_PATH="${_downstream_lib_path}")
  if(UNIX AND NOT APPLE)
    target_link_libraries(TestDownstreamLoader PRIVATE dl)
  endif()
  set_output_directory(TestDownstreamLoader
    BINARY_DIR ${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>/
    LIBRARY_DIR ${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>/
  )
  add_test(NAME cppinterop-DownstreamLoaderTest
    COMMAND TestDownstreamLoader $<TARGET_FILE:CppInterOp>)
  set_tests_properties(cppinterop-DownstreamLoaderTest PROPERTIES
    TIMEOUT "${TIMEOUT_VALUE}")
endif()

# Dispatch Tests.
# Load libCppInterOp via dlopen(RTLD_LOCAL) and must NOT link against it
# directly, to verify true symbol isolation.
if(NOT EMSCRIPTEN AND BUILD_SHARED_LIBS)
  add_executable(DispatchTests EXCLUDE_FROM_ALL
    DispatchInit.cpp
    DispatchTest.cpp
    DispatchSmokeTest.cpp
    OutputCheck.cpp
  )
  add_dependencies(CppInterOpUnitTests DispatchTests)
  if(TARGET CppInterOpTableGen)
    add_dependencies(DispatchTests CppInterOpTableGen)
  endif()
  target_include_directories(DispatchTests PRIVATE
    ${CMAKE_CURRENT_BINARY_DIR} ${GTEST_INCLUDE_DIR})
  target_link_libraries(DispatchTests PRIVATE ${gtest_libs} ${link_pthreads_lib})
  # A library whose Results have the other check mode, which LoadDispatchAPI
  # refuses.
  if(CPPINTEROP_ENABLE_ABI_BREAKING_CHECKS)
    set(_other_mode cppinterop_abi_breaking_checks_off)
  else()
    set(_other_mode cppinterop_abi_breaking_checks_on)
  endif()
  add_library(DispatchFakeMode SHARED EXCLUDE_FROM_ALL DispatchFakeLib.cpp)
  target_compile_definitions(DispatchFakeMode PRIVATE
    FAKE_MODE_SYMBOL=${_other_mode})
  set_output_directory(DispatchFakeMode
    BINARY_DIR ${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>/
    LIBRARY_DIR ${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>/)
  add_dependencies(DispatchTests DispatchFakeMode)
  target_compile_definitions(DispatchTests PRIVATE
    DISPATCH_FAKE_MODE="$<TARGET_FILE:DispatchFakeMode>")
  # Deliberately no target_link_libraries(... CppInterOp).
  # CMAKE_BINARY_DIR, not this directory: the shared library goes to the
  # top-level lib/.
  target_compile_definitions(DispatchTests PRIVATE
    CPPINTEROP_BIN_DIR="${CMAKE_BINARY_DIR}"
  )
  set_output_directory(DispatchTests
    BINARY_DIR ${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>/
    LIBRARY_DIR ${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>/
  )
  add_test(NAME cppinterop-DispatchTests COMMAND DispatchTests)
  set_tests_properties(cppinterop-DispatchTests PROPERTIES
    TIMEOUT "${TIMEOUT_VALUE}"
    ENVIRONMENT "CPLUS_INCLUDE_PATH=${CMAKE_BINARY_DIR}/etc")
  # Verify the binary is NOT linked against libCppInterOp. If this
  # check fails, the dispatch tests are not truly testing RTLD_LOCAL.
  if(UNIX AND NOT APPLE)
    add_test(NAME cppinterop-DispatchTests-isolation
      COMMAND sh -c "! ldd $<TARGET_FILE:DispatchTests> | grep -q $<TARGET_FILE_NAME:CppInterOp>"
    )
  elseif(APPLE)
    add_test(NAME cppinterop-DispatchTests-isolation
      COMMAND sh -c "! otool -L $<TARGET_FILE:DispatchTests> | grep -q $<TARGET_FILE_NAME:CppInterOp>"
    )
  endif()
endif()

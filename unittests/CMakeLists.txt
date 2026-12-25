set(CTEST_BUILD_NAME
  ${CMAKE_SYSTEM_NAME}-${CMAKE_HOST_SYSTEM_PROCESSOR}-${CMAKE_BUILD_TYPE})
enable_testing()

# LLVM builds (not installed llvm) provides gtest.
if (NOT TARGET GTest::gtest AND NOT TARGET gtest)
  include(GoogleTest)
endif()

# Google Benchmark backs the perf-as-validity tests. Fetch it the same way
# as gtest when the build doesn't already provide it. Standalone-only: when
# CppInterOp is embedded (e.g. in ROOT) we must not pull an extra
# ExternalProject into the host build. Skipped on WASM (unsupported there).
if (CPPINTEROP_BUILT_STANDALONE AND NOT EMSCRIPTEN
    AND NOT TARGET benchmark::benchmark AND NOT TARGET benchmark)
  include(GoogleBenchmark)
endif()

if(EMSCRIPTEN)
  if (TARGET GTest::gtest)
    # Target names in CMake >= v3.23
    set(gtest_libs GTest::gtest GTest::gmock)
  else()
    set(gtest_libs gtest gmock)
  endif()
else()
  if (TARGET GTest::gtest)
    # Target names in CMake >= v3.23
    set(gtest_libs GTest::gtest GTest::gmock GTest::gtest_main)
  else()
    set(gtest_libs gtest gtest_main gmock)
  endif()
  set(link_pthreads_lib pthread)
endif()

add_custom_target(CppInterOpUnitTests)
set_target_properties(CppInterOpUnitTests PROPERTIES FOLDER "CppInterOp tests")
add_dependencies(CppInterOpUnitTests CppInterOp)

set (TIMEOUT_VALUE 2400)
set(CPPINTEROP_UNITTESTS_DIR ${CMAKE_CURRENT_SOURCE_DIR})
function(add_cppinterop_unittest name)
  if(EMSCRIPTEN)
    add_executable(${name} EXCLUDE_FROM_ALL ${ARGN} main.cpp)
  else()
    # OutputCheck.cpp shows what each test prints.
    add_executable(${name} EXCLUDE_FROM_ALL ${ARGN}
      ${CPPINTEROP_UNITTESTS_DIR}/CppInterOp/OutputCheck.cpp)
  endif()
  if(NOT LLVM_ENABLE_RTTI)
    if(MSVC)
      target_compile_options(${name} PRIVATE "/GR-")
    else()
      target_compile_options(${name} PRIVATE "-fno-rtti")
    endif()
  endif()
  add_dependencies(CppInterOpUnitTests ${name})
  # Ensure .inc files are generated before test compilation starts.
  if(TARGET CppInterOpTableGen)
    add_dependencies(${name} CppInterOpTableGen)
  endif()
  target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${GTEST_INCLUDE_DIR})
  set_property(TARGET ${name} PROPERTY RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
  export_executable_symbols(${name})

  if(WIN32)
    target_link_libraries(${name} PRIVATE ${gtest_libs})
    set_property(TARGET ${name} APPEND_STRING PROPERTY LINK_FLAGS "${MSVC_EXPORTS}")
  else()
    target_link_libraries(${name} PRIVATE ${gtest_libs} ${link_pthreads_lib})
  endif()
  target_link_libraries(${name} PRIVATE CppInterOp)
  if(EMSCRIPTEN)
    if (BUILD_SHARED_LIBS)
      target_compile_definitions(${name} PRIVATE "EMSCRIPTEN_SHARED_LIBRARY")
    else()
      target_compile_definitions(${name} PRIVATE "EMSCRIPTEN_STATIC_LIBRARY")
    endif()
    target_compile_options(${name} PRIVATE ${CPPINTEROP_COMMON_WASM_TEST_COMPILE_FLAGS})
    target_link_options(${name} PRIVATE ${CPPINTEROP_COMMON_WASM_TEST_LINK_FLAGS})
    # Without this cmake will try and get node to run the html file.
    # This guarantees that it runs the js file, and uses emsdks node.
    add_test(NAME cppinterop-${name} COMMAND $ENV{EMSDK_NODE} ${name}.js)
  else()
    add_test(NAME cppinterop-${name} COMMAND ${name})
    set(EXTRA_PATH_TEST_BINARIES /bin/$<CONFIG>/)
  endif()
  set_output_directory(${name}
    BINARY_DIR ${CMAKE_CURRENT_BINARY_DIR}/${EXTRA_PATH_TEST_BINARIES}
    LIBRARY_DIR ${CMAKE_CURRENT_BINARY_DIR}/${EXTRA_PATH_TEST_BINARIES}
  )

  set_tests_properties(cppinterop-${name} PROPERTIES
                        TIMEOUT "${TIMEOUT_VALUE}"
                        ENVIRONMENT "CPLUS_INCLUDE_PATH=${CMAKE_BINARY_DIR}/etc")
endfunction()

# The compilers that the compile-only tests run, with the toolchain flags that
# CMake gives the rest of the build. Not with clang-cl, which takes MSVC flags.
set(CPPINTEROP_COMPILE_TESTS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND
   CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
  set(CPPINTEROP_COMPILE_TESTS ON)
  set(_toolchain_flags)
  if(CMAKE_SYSROOT)
    list(APPEND _toolchain_flags --sysroot=${CMAKE_SYSROOT})
  endif()
  if(APPLE AND CMAKE_OSX_SYSROOT)
    list(APPEND _toolchain_flags -isysroot ${CMAKE_OSX_SYSROOT})
  endif()
  set(CPPINTEROP_TEST_CXX ${CMAKE_CXX_COMPILER} ${CMAKE_CXX_COMPILER_ARG1}
    ${_toolchain_flags})
  set(CPPINTEROP_TEST_CC ${CMAKE_C_COMPILER} ${CMAKE_C_COMPILER_ARG1}
    ${_toolchain_flags})
  if(CMAKE_CXX_COMPILER_TARGET)
    list(APPEND CPPINTEROP_TEST_CXX --target=${CMAKE_CXX_COMPILER_TARGET})
  endif()
  if(CMAKE_C_COMPILER_TARGET)
    list(APPEND CPPINTEROP_TEST_CC --target=${CMAKE_C_COMPILER_TARGET})
  endif()
endif()

add_subdirectory(CppInterOp)
# Result.h on its own, across shared libraries: it links neither
# CppInterOp nor LLVM.
if(NOT EMSCRIPTEN)
  add_subdirectory(Result)
endif()

add_custom_target(check-cppinterop COMMAND ${CMAKE_CTEST_COMMAND} -V --build-config $<CONFIG>
  DEPENDS CppInterOpUnitTests WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})

set_target_properties(check-cppinterop PROPERTIES FOLDER "CppInterOp tests")

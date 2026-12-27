# Tests of include/CppInterOp/Result.h on its own. They use only that header,
# the C++ standard library and gtest: nothing here links CppInterOp or LLVM.
# SampleErrors.h configures Result.h for them, for a project whose C++ is
# C++14, as Error.h does for CppInterOp.
#
# ResultHeaderMaker (C++14, shared) makes errors, which ResultHeaderTests
# (C++, gtest) looks at from another library. The compile-only ctests below
# check the rules of the header and compile it in the language modes.

set(_result_include ${CMAKE_CURRENT_SOURCE_DIR}/../../include)
set(_result_bin ${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>/)

add_library(ResultHeaderMaker SHARED EXCLUDE_FROM_ALL Maker.cpp)
set_target_properties(ResultHeaderMaker PROPERTIES
  CXX_STANDARD 14 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_compile_definitions(ResultHeaderMaker PRIVATE RESULT_TEST_BUILDING_MAKER)
target_include_directories(ResultHeaderMaker PRIVATE ${_result_include})
set_output_directory(ResultHeaderMaker
  BINARY_DIR ${_result_bin} LIBRARY_DIR ${_result_bin})

add_executable(ResultHeaderTests EXCLUDE_FROM_ALL
  ResultHeaderTest.cpp
  ReasonTest.cpp
)
target_include_directories(ResultHeaderTests PRIVATE
  ${_result_include} ${GTEST_INCLUDE_DIR})
target_link_libraries(ResultHeaderTests PRIVATE
  ResultHeaderMaker
  ${gtest_libs} $<$<NOT:$<BOOL:${WIN32}>>:${link_pthreads_lib}>)
set_output_directory(ResultHeaderTests
  BINARY_DIR ${_result_bin} LIBRARY_DIR ${_result_bin})
add_dependencies(CppInterOpUnitTests ResultHeaderTests)
add_test(NAME result-Tests COMMAND ResultHeaderTests)
set_tests_properties(result-Tests PROPERTIES
  TIMEOUT "${TIMEOUT_VALUE}")

# Without the checks, a Result<T, Error> made from Error::success() holds the
# misuse reason of the configuration, for any T.
add_executable(ResultHeaderMisuse EXCLUDE_FROM_ALL MisuseNoChecks.cpp)
set_target_properties(ResultHeaderMisuse PROPERTIES
  CXX_STANDARD 14 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
target_include_directories(ResultHeaderMisuse PRIVATE ${_result_include})
set_output_directory(ResultHeaderMisuse
  BINARY_DIR ${_result_bin} LIBRARY_DIR ${_result_bin})
add_dependencies(CppInterOpUnitTests ResultHeaderMisuse)
add_test(NAME result-MisuseNoChecks COMMAND ResultHeaderMisuse)
set_tests_properties(result-MisuseNoChecks PROPERTIES
  TIMEOUT "${TIMEOUT_VALUE}")

# A list of kinds that breaks a rule of Result.h must fail to compile, with the
# message of the rule; a good list must compile.
if(CPPINTEROP_COMPILE_TESTS)
  foreach(_case RANGE 17)
    add_test(NAME result-Kinds-${_case}
      COMMAND ${CPPINTEROP_TEST_CXX} -std=c++14 -fsyntax-only -DCASE=${_case}
        -I${_result_include} ${CMAKE_CURRENT_SOURCE_DIR}/KindsCheck.cpp)
  endforeach()
  set_tests_properties(result-Kinds-1
    result-Kinds-2 PROPERTIES PASS_REGULAR_EXPRESSION
    "the Why of a payload is an enum whose underlying type is one byte")
  set_tests_properties(result-Kinds-3
    result-Kinds-4 PROPERTIES PASS_REGULAR_EXPRESSION
    "a reason belongs to one kind only")
  set_tests_properties(result-Kinds-5 PROPERTIES
    PASS_REGULAR_EXPRESSION "Result<T&> is not supported")
  set_tests_properties(result-Kinds-6 PROPERTIES
    PASS_REGULAR_EXPRESSION "an enum kind has an underlying type of one byte")
  set_tests_properties(result-Kinds-7 PROPERTIES PASS_REGULAR_EXPRESSION
    "the reason of a kind with a payload is not an error")
  # GCC says "is private within this context", Clang "calling a private
  # constructor".
  set_tests_properties(result-Kinds-8 result-Kinds-9 result-Kinds-14
    PROPERTIES PASS_REGULAR_EXPRESSION "private (within|constructor)")
  # GCC says "would use explicit constructor", Clang "constructor is explicit".
  set_tests_properties(result-Kinds-10 result-Kinds-11 result-Kinds-12
    result-Kinds-13 PROPERTIES PASS_REGULAR_EXPRESSION
    "explicit constructor|constructor is explicit")
  set_tests_properties(result-Kinds-15 PROPERTIES
    PASS_REGULAR_EXPRESSION "a kind is listed once")
  set_tests_properties(result-Kinds-16 PROPERTIES
    PASS_REGULAR_EXPRESSION "getAs\\(\\) takes a payload kind")
  set_tests_properties(result-Kinds-17 PROPERTIES
    PASS_REGULAR_EXPRESSION "an enum kind is only a reason")
endif()

# What a Result<T> and a Reason must not compile, with the message of the
# rule, and what must compile.
if(CPPINTEROP_COMPILE_TESTS)
  # Case 0 compiles in both modes. The rules of the others do not depend on
  # the mode; they are compiled with the checks.
  foreach(_checks 0 1)
    add_test(NAME result-Reason-0-${_checks}
      COMMAND ${CPPINTEROP_TEST_CXX} -std=c++14 -fsyntax-only -DCASE=0
        -DCHECKS=${_checks} -I${_result_include} -I${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/ReasonCheck.cpp)
  endforeach()
  foreach(_case RANGE 1 14)
    add_test(NAME result-Reason-${_case}-1
      COMMAND ${CPPINTEROP_TEST_CXX} -std=c++14 -fsyntax-only -DCASE=${_case}
        -DCHECKS=1 -I${_result_include} -I${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/ReasonCheck.cpp)
  endforeach()
  foreach(_case 1 2 3 4 7 11 12)
    set_tests_properties(result-Reason-${_case}-1 PROPERTIES
      PASS_REGULAR_EXPRESSION
      "an Error is not a Reason: return a Result<T, Error>")
  endforeach()
  # Matches the wording of Clang and of GCC.
  set_tests_properties(result-Reason-8-1 result-Reason-13-1 PROPERTIES
    PASS_REGULAR_EXPRESSION "conversion from [^ ]*ReasonView<")
  set_tests_properties(result-Reason-9-1 PROPERTIES
    PASS_REGULAR_EXPRESSION "(invalid operands|no match for).*Reason<")
  set_tests_properties(result-Reason-10-1 PROPERTIES
    PASS_REGULAR_EXPRESSION "no matching.*reasonAs")
  string(CONCAT _protected "ReasonView.*operator=.* protected|"
    "operator=.* protected member of [^ ]*ReasonView")
  set_tests_properties(result-Reason-14-1 PROPERTIES PASS_REGULAR_EXPRESSION
    "${_protected}")
  set_tests_properties(result-Reason-5-1 PROPERTIES
    PASS_REGULAR_EXPRESSION "a Reason has no payload")
  set_tests_properties(result-Reason-6-1 PROPERTIES
    PASS_REGULAR_EXPRESSION
    "the error of a Result is the Reason or the Error of a project")
endif()

# Result.h is configured through a header of the project, once per prefix.
if(CPPINTEROP_COMPILE_TESTS)
  foreach(_case 1 2 3 5 6)
    add_test(NAME result-Config-${_case}
      COMMAND ${CPPINTEROP_TEST_CXX} -x c++ -fsyntax-only -DCASE=${_case}
        -I${_result_include} -I${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/ConfigCheck.cpp)
  endforeach()
  set_tests_properties(result-Config-1 PROPERTIES
    PASS_REGULAR_EXPRESSION "result_h_configured")
  set_tests_properties(result-Config-2 PROPERTIES
    PASS_REGULAR_EXPRESSION
    "include Result.h through the header of your project that configures it")
  set_tests_properties(result-Config-3 PROPERTIES
    PASS_REGULAR_EXPRESSION "two versions of Result.h in one translation unit")
  set_tests_properties(result-Config-5 PROPERTIES
    PASS_REGULAR_EXPRESSION "define SAMPLE_DEFINE_ABI_BREAKING_CHECKS instead")
  set_tests_properties(result-Config-6 PROPERTIES
    PASS_REGULAR_EXPRESSION "RESULT_H_ENABLE_CHECKS is 0 or 1")
  # Without the standard headers: one error, which says so, and no other.
  add_test(NAME result-Config-4
    COMMAND ${CPPINTEROP_TEST_CXX} -x c++ -fsyntax-only -DCASE=4 -nostdinc++
      -I${_result_include} -I${CMAKE_CURRENT_SOURCE_DIR}
      ${CMAKE_CURRENT_SOURCE_DIR}/ConfigCheck.cpp)
  set_tests_properties(result-Config-4 PROPERTIES
    PASS_REGULAR_EXPRESSION "Result.h needs the standard headers"
    FAIL_REGULAR_EXPRESSION "not found|No such file|unknown type name")
endif()

# The check mode belongs to a configuration (see Result.h): a library of one
# configuration in the other mode does not load into a program.
if(UNIX AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  add_library(ResultHeaderModeLib SHARED EXCLUDE_FROM_ALL ModeLib.cpp)
  add_library(ResultHeaderModePlugin MODULE EXCLUDE_FROM_ALL ModePlugin.cpp)
  add_executable(ResultHeaderModeLoad EXCLUDE_FROM_ALL ModeLoad.cpp)
  target_link_libraries(ResultHeaderModeLoad PRIVATE ResultHeaderModeLib
    ${CMAKE_DL_LIBS})
  foreach(_t ResultHeaderModeLib ResultHeaderModePlugin ResultHeaderModeLoad)
    set_target_properties(${_t} PROPERTIES
      CXX_STANDARD 14 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
    target_include_directories(${_t} PRIVATE ${_result_include})
    set_output_directory(${_t}
      BINARY_DIR ${_result_bin} LIBRARY_DIR ${_result_bin})
  endforeach()
  add_dependencies(CppInterOpUnitTests
    ResultHeaderModePlugin ResultHeaderModeLoad)
  add_test(NAME result-ModeMismatchLoad
    COMMAND ResultHeaderModeLoad $<TARGET_FILE:ResultHeaderModePlugin>)
  # A client that includes the header under #pragma GCC visibility
  # push(hidden) links to the check symbol of the library that defines it,
  # and to the C library, which the header is the first to include there.
  # -fvisibility=hidden does not hide a declaration, so it would not tell. At
  # -O0, in every build type, as a Debug build of a client: its abort paths are
  # out of line then. Without _FORTIFY_SOURCE, which glibc warns about at -O0.
  add_executable(ResultHeaderHiddenClient EXCLUDE_FROM_ALL HiddenClient.cpp)
  target_link_libraries(ResultHeaderHiddenClient PRIVATE ResultHeaderMaker)
  target_compile_options(ResultHeaderHiddenClient PRIVATE -O0
    -U_FORTIFY_SOURCE)
  set_target_properties(ResultHeaderHiddenClient PROPERTIES
    CXX_STANDARD 14 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
  target_include_directories(ResultHeaderHiddenClient PRIVATE
    ${_result_include})
  set_output_directory(ResultHeaderHiddenClient
    BINARY_DIR ${_result_bin} LIBRARY_DIR ${_result_bin})
  add_dependencies(CppInterOpUnitTests ResultHeaderHiddenClient)
  add_test(NAME result-HiddenClient COMMAND ResultHeaderHiddenClient)
endif()

# Result.h, configured by SampleErrors.h (HeaderCheck.c), in C++14 and C++17,
# also in an extern "C" block; its C part in C99 for a 32-bit target, for the
# frozen layout (clang only; freestanding, as there may be no C library for
# it); and in C++17 that an ignored Result<T> does not compile with -Werror,
# for -Wunused-result, while the same file that uses it does. Those two compile
# an object file, so that a compiler that warns only when it generates code is
# covered too.
if(CPPINTEROP_COMPILE_TESTS)
  set(_result_warn -Wall -Wextra -pedantic -Werror)
  set(_result_header_check ${CPPINTEROP_TEST_CXX} -x c++ -fsyntax-only
    ${_result_warn} -I${_result_include} -I${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/HeaderCheck.c)
  add_test(NAME result-Header-c++14 COMMAND ${_result_header_check} -std=c++14)
  add_test(NAME result-Header-c++14-extern-c
    COMMAND ${_result_header_check} -std=c++14 -DCHECK_EXTERN_C)
  add_test(NAME result-Header-c++17 COMMAND ${_result_header_check} -std=c++17)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    add_test(NAME result-Header-c99-i386
      COMMAND ${CPPINTEROP_TEST_CC} -x c -std=c99 --target=i386-linux-gnu
        -ffreestanding -fsyntax-only ${_result_warn} -I${_result_include}
        -I${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/HeaderCheck.c)
  endif()
  # Objective-C(++) has names of its own, id, Class and SEL, and with
  # <objc/objc.h> BOOL, IMP, YES, NO, nil and Nil: Result.h must not use them
  # (ObjCNames.h). C and C++ passing does not say so. Clang only.
  set(_result_objc -fobjc-arc -fobjc-runtime=macosx-10.15 -fsyntax-only
    ${_result_warn} -include ${CMAKE_CURRENT_SOURCE_DIR}/ObjCNames.h
    -I${_result_include} -I${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/HeaderCheck.c)
  if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    add_test(NAME result-Header-objective-c
      COMMAND ${CPPINTEROP_TEST_CC} -x objective-c -std=c99 ${_result_objc})
  endif()
  if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_test(NAME result-Header-objective-c++
      COMMAND ${CPPINTEROP_TEST_CXX} -x objective-c++ -std=c++17
        ${_result_objc})
  endif()
  set(_result_nodiscard ${CPPINTEROP_TEST_CXX} -x c++ -std=c++17
    ${_result_warn} -I${_result_include} -I${CMAKE_CURRENT_SOURCE_DIR}
    -c ${CMAKE_CURRENT_SOURCE_DIR}/NoDiscard.cpp)
  add_test(NAME result-NoDiscard-control
    COMMAND ${_result_nodiscard} -DIGNORE=0
      -o ${CMAKE_CURRENT_BINARY_DIR}/NoDiscard-control.o)
  add_test(NAME result-NoDiscard-ignored
    COMMAND ${_result_nodiscard} -DIGNORE=1
      -o ${CMAKE_CURRENT_BINARY_DIR}/NoDiscard-ignored.o)
  # The control compiles the same source, so dropping the result is why this
  # fails.
  set_tests_properties(result-NoDiscard-ignored PROPERTIES WILL_FAIL TRUE)
endif()

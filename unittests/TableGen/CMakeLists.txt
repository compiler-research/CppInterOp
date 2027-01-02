# cppinterop-tblgen refuses a .td that breaks a rule of the error kinds, with
# the message of the rule (ErrorRules.td), and makes the error reference of the
# docs, which otherwise only the docs build asks for.

set(_tblgen $<TARGET_FILE:cppinterop-tblgen>
  -I${CMAKE_CURRENT_SOURCE_DIR}/../../lib/CppInterOp)

# A test that reads ErrorRules.td with the macros after the message, runs the
# generator, and passes when tblgen refuses it with the message (Refuses.cmake).
function(add_tblgen_test name gen message)
  string(REPLACE ";" "|" _defines "${ARGN}")
  add_test(NAME tblgen-${name}
    COMMAND ${CMAKE_COMMAND} -DTBLGEN=$<TARGET_FILE:cppinterop-tblgen>
      -DINCLUDE=${CMAKE_CURRENT_SOURCE_DIR}/../../lib/CppInterOp
      -DDEFINES=${_defines} -DGEN=${gen}
      -DTD=${CMAKE_CURRENT_SOURCE_DIR}/ErrorRules.td "-DMESSAGE=${message}"
      -P ${CMAKE_CURRENT_SOURCE_DIR}/Refuses.cmake)
endfunction()

add_tblgen_test(KindRange api
  "the Number of an ErrorKind is 1-63" KIND_RANGE)
add_tblgen_test(KindZero api
  "the Number of an ErrorKind is 1-63" KIND_ZERO)
add_tblgen_test(KindTwice api
  "two ErrorKinds have Number 1" KIND_TWICE)
add_tblgen_test(KindGap api
  "the Numbers of the ErrorKinds are 1\\.\\.n, without gaps" KIND_GAP)
add_tblgen_test(ListsTwice api
  "F lists LookupError twice" API API_LISTS_TWICE)
add_tblgen_test(Qualified api
  "F: spell the ReturnType Result<\\.\\.\\.>, unqualified" API API_QUALIFIED)
add_tblgen_test(QualifiedError api
  "F: spell the ReturnType Result<\\.\\.\\.>, unqualified" API
  API_QUALIFIED_ERROR)
add_tblgen_test(NoErrors api
  "F returns a Result: list its Errors" API API_NO_ERRORS)
add_tblgen_test(NoResult api
  "F lists Errors but does not return a Result" API API_NO_RESULT)
add_tblgen_test(NoErrorCase api
  "F returns a Result: measure an error case; drop its ErrorCase = false" API
  API_NO_ERROR_CASE)
add_tblgen_test(ErrorNoSystem api
  "F returns a Result<T, Error>: list SystemError" API API_ERROR_NO_SYSTEM)
add_tblgen_test(ReasonSystem api
  "F returns a Result<T>, which holds no SystemError" API API_REASON_SYSTEM)
add_tblgen_test(InAContainer api
  "F: spell the ReturnType Result<\\.\\.\\.>, unqualified" API API_IN_A_CONTAINER)
add_tblgen_test(Unbalanced api "F returns a type whose <> do not match" API
  API_UNBALANCED)
add_tblgen_test(ResultCWrapper api
  "ErrorRules\\.td.*error: F returns a Result: set NoCWrapper = true"
  API API_RESULT_C_WRAPPER)
# A test that runs the generator on \p td, in this directory, with the
# DEFINES, and passes when tblgen accepts it and writes the regular
# expression \p match, and not NO_MATCH (Generates.cmake). A regular
# expression has no ';', which would make it a list of two.
function(add_tblgen_output_test name gen td match)
  cmake_parse_arguments(_t "" "NO_MATCH" "DEFINES" ${ARGN})
  string(REPLACE ";" "|" _defines "${_t_DEFINES}")
  set(_no_match)
  if(DEFINED _t_NO_MATCH)
    set(_no_match "-DNO_MATCH=${_t_NO_MATCH}")
  endif()
  add_test(NAME tblgen-${name}
    COMMAND ${CMAKE_COMMAND} -DTBLGEN=$<TARGET_FILE:cppinterop-tblgen>
      -DINCLUDE=${CMAKE_CURRENT_SOURCE_DIR}/../../lib/CppInterOp
      -DDEFINES=${_defines} -DGEN=${gen}
      -DTD=${CMAKE_CURRENT_SOURCE_DIR}/${td} "-DMATCH=${match}" ${_no_match}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/Generates.cmake)
endfunction()

# Overloads share the name by which INTEROP_TRACE checks the kinds of an
# error, and each lists its own Errors. The error reference gives the When of
# each overload, in the order of the records, once, also one that starts
# the When listed before it.
add_tblgen_output_test(OverloadsOfAName api Overloads.td
  "ERRORS\\(ProbeOverload, 0x6ULL\\)")
add_tblgen_output_test(OverloadsOfAHandle api Overloads.td
  "ERRORS\\(ProbeOverload, 0x4ULL\\)")
# The '.' after "handle" stands for the ';' that joins the two Whens.
add_tblgen_output_test(OverloadsWhen error-docs Overloads.td
  "- ``ProbeOverload``: InvalidArgument for a null handle. InvalidArgument for a null\n")

# The \returns of a function that returns a Result, generated unless its Doc
# has one.
add_tblgen_output_test(Returns decl Returns.td
  "returns the Probe, or the error. see Errors")
add_tblgen_output_test(ReturnsVoid decl Returns.td
  "returns success, or why not. see Errors" DEFINES RESULT_VOID)
add_tblgen_output_test(ReturnsReason decl Returns.td
  "returns the Probe, or the reason there is none. see Errors"
  DEFINES REASON_ONLY)
add_tblgen_output_test(ReturnsHandwritten decl Returns.td "@return the probe"
  NO_MATCH "the Probe, or the error" DEFINES HANDWRITTEN)

add_tblgen_test(ExampleForm error-docs
  "example 'ErrorTest\\.cpp' is not File:marker" EXAMPLE_FORM)
add_tblgen_test(ExampleFile error-docs
  "example 'JitTest\\.cpp:jit': add the file to the DEPENDS" EXAMPLE_FILE)
add_tblgen_test(ExampleMarker error-docs
  "ErrorTest\\.cpp does not have the two lines // \\[no-such-marker\\]"
  EXAMPLE_MARKER)

# The reference of a kind that no function returns, and of a function that
# says not when it returns its kind.
add_test(NAME tblgen-DocsNotReturned
  COMMAND ${_tblgen} -DAPI -DDOCS -gen-cppinterop-error-docs
    ${CMAKE_CURRENT_SOURCE_DIR}/ErrorRules.td -o -)
set_tests_properties(tblgen-DocsNotReturned PROPERTIES PASS_REGULAR_EXPRESSION
  "own\n     - \\(none yet\\)\n\n.*LookupError\n-+\n\na kind\n\nReturned by:\n\n- ``F``\n\n\\.\\. _error-kind-SystemError:\n\nSystemError\n-+\n\nwhat has no kind of its own\n\n$")
# The error reference of CppInterOp.td, to its last example, read from
# ErrorTest.cpp.
add_test(NAME tblgen-ErrorDocs
  COMMAND ${_tblgen} -gen-cppinterop-error-docs
    ${CMAKE_CURRENT_SOURCE_DIR}/../../lib/CppInterOp/CppInterOp.td -o -)
set_tests_properties(tblgen-ErrorDocs PROPERTIES PASS_REGULAR_EXPRESSION
  "\\.\\. _error-kind-LinkError:.*:start-after: // \\[link\\]\n   :end-before: // \\[link\\]\n   :dedent:\n\n$")

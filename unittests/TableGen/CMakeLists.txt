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
add_tblgen_test(Overloads api
  "the overloads of F list different Errors" API API_OVERLOADS)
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

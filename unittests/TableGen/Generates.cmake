# Runs cppinterop-tblgen on a .td that it must accept, and passes when it
# succeeds with output that matches MATCH: a PASS_REGULAR_EXPRESSION alone
# would pass a run that fails after it printed the match.
#
# cmake -DTBLGEN=... -DINCLUDE=... -DGEN=api -DTD=... -DMATCH=<regex>
#       -P Generates.cmake
execute_process(
  COMMAND "${TBLGEN}" "-I${INCLUDE}" -gen-cppinterop-${GEN}
          "${TD}" -o -
  RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "cppinterop-tblgen refused the .td:\n${_err}")
endif()
if(NOT _out MATCHES "${MATCH}")
  message(FATAL_ERROR "cppinterop-tblgen did not write \"${MATCH}\":\n${_out}")
endif()

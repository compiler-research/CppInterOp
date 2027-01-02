# Runs cppinterop-tblgen on a .td that it must accept, and passes when it
# succeeds with output that matches MATCH and, if given, not NO_MATCH: a
# PASS_REGULAR_EXPRESSION alone would pass a run that fails after it printed
# the match.
#
# cmake -DTBLGEN=... -DINCLUDE=... -DDEFINES=A|B -DGEN=api -DTD=...
#       -DMATCH=<regex> [-DNO_MATCH=<regex>] -P Generates.cmake
string(REPLACE "|" ";" _defines "${DEFINES}")
set(_args)
foreach(_macro IN LISTS _defines)
  list(APPEND _args -D${_macro})
endforeach()
execute_process(
  COMMAND "${TBLGEN}" "-I${INCLUDE}" ${_args} -gen-cppinterop-${GEN}
          "${TD}" -o -
  RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err)
if(NOT _rc EQUAL 0)
  message(FATAL_ERROR "cppinterop-tblgen refused the .td:\n${_err}")
endif()
if(NOT _out MATCHES "${MATCH}")
  message(FATAL_ERROR "cppinterop-tblgen did not write \"${MATCH}\":\n${_out}")
endif()
if(DEFINED NO_MATCH AND _out MATCHES "${NO_MATCH}")
  message(FATAL_ERROR "cppinterop-tblgen wrote \"${NO_MATCH}\":\n${_out}")
endif()

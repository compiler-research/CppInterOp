# Runs cppinterop-tblgen on a .td that it must refuse, and passes when it
# fails with MESSAGE. Silent then: the refusal has the form of a compiler
# error, "file(line,col): error ...", which MSBuild takes for a failure of
# the step that prints it, also when the test passes.
#
# cmake -DTBLGEN=... -DINCLUDE=... -DDEFINES=A|B -DGEN=api -DTD=...
#       -DMESSAGE=<regex> -P Refuses.cmake
string(REPLACE "|" ";" _defines "${DEFINES}")
set(_args)
foreach(_macro IN LISTS _defines)
  list(APPEND _args -D${_macro})
endforeach()
execute_process(
  COMMAND "${TBLGEN}" "-I${INCLUDE}" ${_args} -gen-cppinterop-${GEN}
          "${TD}" -o -
  RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _out)
if(_rc EQUAL 0)
  message(FATAL_ERROR "cppinterop-tblgen accepted the .td")
endif()
if(NOT _out MATCHES "${MESSAGE}")
  message(FATAL_ERROR "cppinterop-tblgen did not say \"${MESSAGE}\":\n${_out}")
endif()

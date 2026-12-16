set(LLVM_LINK_COMPONENTS Support TableGen)

add_tablegen(cppinterop-tblgen CPPINTEROP
  CppInterOpEmitter.cpp
  TableGen.cpp
)
# Emscripten runs this under node; NODERAWFS lets it read the .td files and
# write its output on the host, through the same paths a native build uses.
if(EMSCRIPTEN)
  target_link_options(cppinterop-tblgen PRIVATE "-sNODERAWFS=1")
endif()

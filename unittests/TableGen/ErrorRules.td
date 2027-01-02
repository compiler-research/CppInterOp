// A .td that breaks a rule of the error kinds must be refused by
// cppinterop-tblgen, with the message of the rule. One rule is broken per
// macro, which CMakeLists.txt defines with -D.
//
// The examples of the docs are read from ../../unittests/CppInterOp, from the
// directory of the .td: this file is two directories deep, as
// lib/CppInterOp/CppInterOp.td is.

include "CppInterOpAPI.td"

#ifdef KIND_RANGE
def Big : ErrorKind<64, "a Number that does not fit the masks">;
#endif

#ifdef KIND_ZERO
def Zero : ErrorKind<0, "a Number below the first bit">;
#endif

#ifdef KIND_TWICE
def First : ErrorKind<1, "one">;
def Second : ErrorKind<1, "the same Number">;
#endif

#ifdef KIND_GAP
def First : ErrorKind<1, "one">;
def Third : ErrorKind<3, "no kind has 2">;
#endif

#ifdef API
def LookupError : ErrorKind<1, "a kind">;
def SystemError : ErrorKind<2, "what has no kind of its own">;
#endif

#ifdef DOCS
def F : CppInterOpAPI {
  let ReturnType = "Result<int>";
  let Errors = [Returns<LookupError>];
  let NoCWrapper = true;
}
#endif

#ifdef API_LISTS_TWICE
def F : CppInterOpAPI {
  let ReturnType = "Result<int>";
  let Errors = [Returns<LookupError>, Returns<LookupError, "again">];
}
#endif

#ifdef API_QUALIFIED
def F : CppInterOpAPI {
  let ReturnType = "Cpp::Result<int>";
  let Errors = [Returns<LookupError>];
}
#endif

#ifdef API_QUALIFIED_ERROR
def F : CppInterOpAPI {
  let ReturnType = "Result<int, Cpp::Error>";
  let Errors = [Returns<LookupError>, Returns<SystemError>];
}
#endif

#ifdef API_NO_ERRORS
def F : CppInterOpAPI { let ReturnType = "Result<int>"; }
#endif

#ifdef API_NO_RESULT
def F : CppInterOpAPI {
  let ReturnType = "int";
  let Errors = [Returns<LookupError>];
}
#endif

#ifdef API_NO_ERROR_CASE
def F : CppInterOpAPI {
  let ReturnType = "Result<int>";
  let Errors = [Returns<LookupError>];
  let ErrorCase = false;
}
#endif

#ifdef API_ERROR_NO_SYSTEM
def F : CppInterOpAPI {
  let ReturnType = "Result<std::pair<int, int>, Error>";
  let Errors = [Returns<LookupError>];
}
#endif

#ifdef API_REASON_SYSTEM
def F : CppInterOpAPI {
  let ReturnType = "Result<int>";
  let Errors = [Returns<LookupError>, Returns<SystemError>];
}
#endif

#ifdef API_IN_A_CONTAINER
def F : CppInterOpAPI {
  let ReturnType = "std::vector<Result<int, Error>>";
  let Errors = [Returns<LookupError>, Returns<SystemError>];
  let NoCWrapper = true;
}
#endif

#ifdef API_UNBALANCED
def F : CppInterOpAPI {
  let ReturnType = "Result<int>, Error>";
  let Errors = [Returns<LookupError>];
  let NoCWrapper = true;
}
#endif

#ifdef API_RESULT_C_WRAPPER
def F : CppInterOpAPI {
  let ReturnType = "Result<int>";
  let Errors = [Returns<LookupError>];
}
#endif

#ifdef EXAMPLE_FORM
def NoMarker : ErrorKind<1, "an Example without a marker", [], "ErrorTest.cpp">;
#endif

#ifdef EXAMPLE_FILE
def OtherFile : ErrorKind<1, "an Example from another test", [],
                          "JitTest.cpp:jit">;
#endif

#ifdef EXAMPLE_MARKER
def NoSuchMarker : ErrorKind<1, "an Example whose marker is not in the test",
    [ErrorReasons<"Cpp::NoSuchMarker", [
      ErrorReason<"Missing", "the marker is not there",
                  "ErrorTest.cpp:no-such-marker">]>]>;
#endif

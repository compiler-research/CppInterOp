// The \returns that cppinterop-tblgen generates for a Result: see
// CMakeLists.txt.

include "CppInterOp.td"

// A Result<T, Error> lists SystemError; a Result<T> does not.
#ifdef RESULT_VOID
#define REASONS_ONLY
#endif
#ifdef REASON_ONLY
#define REASONS_ONLY
#endif

def ReturnsProbe : CppInterOpAPI {
#ifdef HANDWRITTEN
  let Doc = [{A function that documents its own.
\return the probe.}];
#else
  let Doc = [{A function that documents no \c returns of its own.}];
#endif
#ifdef REASONS_ONLY
  let Errors = [Returns<UsageError, "InvalidArgument for a null probe">];
#else
  let Errors = [Returns<UsageError, "InvalidArgument for a null probe">,
                Returns<SystemError, "for a failure of no other kind">];
#endif
#ifdef RESULT_VOID
  let ReturnType = "Result<void>";
#else
#ifdef REASON_ONLY
  let ReturnType = "Result<Probe>";
#else
  let ReturnType = "Result<Probe, Error>";
#endif
#endif
  let NoCWrapper = true;
}

#ifdef HANDWRITTEN
def ReturnsProbeAt : CppInterOpAPI {
  let Doc = [{A function that documents its own.
@return the probe.}];
  let Errors = [Returns<UsageError, "InvalidArgument for a null probe">,
                Returns<SystemError, "for a failure of no other kind">];
  let ReturnType = "Result<Probe, Error>";
  let NoCWrapper = true;
}
#endif

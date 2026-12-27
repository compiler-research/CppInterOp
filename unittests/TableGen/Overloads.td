// Overloads that list different Errors, one of whose When starts another's:
// see CMakeLists.txt.

include "CppInterOp.td"

def ProbeOverload_str : CppInterOpAPI {
  let CppName = "ProbeOverload";
  let Errors = [Returns<UsageError, "InvalidArgument for a null">,
                Returns<LookupError, "NotFound for the name">];
  let ReturnType = "Result<Probe>";
  let NoCWrapper = true;
  let Args = [Arg<"const char*", "name">];
}

def ProbeOverload_ref : CppInterOpAPI {
  let CppName = "ProbeOverload";
  let Errors = [Returns<UsageError, "InvalidArgument for a null handle">];
  let ReturnType = "Result<Probe>";
  let NoCWrapper = true;
  let Args = [Arg<"ProbeRef", "probe">];
}

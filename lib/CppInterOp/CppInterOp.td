//===- CppInterOp.td - CppInterOp API definitions --------------*- td -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// TableGen definitions for the CppInterOp public API. Each def corresponds
// to one function in include/CppInterOp/CppInterOp.h and drives generation
// of the dispatch table, inline wrappers, and (future) C API wrappers.
//
//===----------------------------------------------------------------------===//

include "CppInterOpAPI.td"

// --- Errors: the kinds of Cpp::Errors, in its order ---

def LookupError : ErrorKind<1,
    "No single entity has the name, or it is of another kind than asked for.",
    [ErrorReasons<"Cpp::LookupError", [
      ErrorReason<"NotFound", "nothing has the name",
                  "ErrorTest.cpp:lookup">,
      ErrorReason<"Ambiguous",
                  "several entities have it, and none hides the others">,
      ErrorReason<"WrongKind",
                  "not what was asked for, such as a variable for a scope or "
                  "a function for a field",
                  "ErrorTest.cpp:lookup-kind">,
      ErrorReason<"Overloaded",
                  "several declarations, such as functions; ask for those by "
                  "name instead",
                  "ErrorTest.cpp:overloaded">]>],
    "ErrorTest.cpp:load">;
def UsageError : ErrorKind<2,
    "The request makes no sense: the same arguments fail again.",
    [ErrorReasons<"Cpp::UsageError", [
      ErrorReason<"InvalidArgument",
                  "such as a null handle, or a handle of another kind",
                  "ErrorTest.cpp:usage">,
      ErrorReason<"Unsupported",
                  "not available with this build, backend or platform">,
      ErrorReason<"Deleted", "a deleted function",
                  "ErrorTest.cpp:construct">,
      ErrorReason<"Incomplete",
                  "a class, function or variable without a definition, or "
                  "another incomplete type, such as void or an array of "
                  "unknown bound",
                  "ErrorTest.cpp:construct">,
      ErrorReason<"Abstract", "a class with a pure virtual function",
                  "ErrorTest.cpp:construct">]>]>;
def CompileError : ErrorKind<3,
    "The code does not compile; Diagnostics has what Clang reported.", [],
    "ErrorTest.cpp:compile">;
def SystemError : ErrorKind<4,
    "Something outside of C++, such as a library that does not load. Every "
    "function that returns a Result<T, Error> lists it.">;
def OverloadError : ErrorKind<5,
    "No best function for the call; Candidates tells why for each.",
    [ErrorReasons<"Cpp::OverloadError::Reason", [
      ErrorReason<"NoViable", "no candidate fits; Candidates has every one "
                  "that overload resolution considered",
                  "ErrorTest.cpp:no-viable">,
      ErrorReason<"Ambiguous", "several candidates are equally good",
                  "ErrorTest.cpp:ambiguous">,
      ErrorReason<"Deleted", "the best candidate is deleted",
                  "ErrorTest.cpp:deleted">]>,
     ErrorReasons<"Cpp::OverloadError::Candidate::Reason", [
      ErrorReason<"Other", "Clang has nothing more specific">,
      ErrorReason<"Viable", "it fits; for Ambiguous and Deleted">,
      ErrorReason<"TooFewArgs", "too few arguments for the call",
                  "ErrorTest.cpp:number-of-arguments">,
      ErrorReason<"TooManyArgs", "too many arguments for the call">,
      ErrorReason<"NoConversion",
                  "entry ArgIndex of arg_types does not convert From a type To "
                  "that of the parameter",
                  "ErrorTest.cpp:no-conversion">,
      ErrorReason<"Deduction",
                  "its template arguments do not fit; Deduced has a "
                  "DeductionError">,
      ErrorReason<"Constraint", "the constraints are not satisfied">], 0>]>;
def DeductionError : ErrorKind<6,
    "The arguments of a template cannot be deduced, or do not fit.",
    [ErrorReasons<"Cpp::DeductionError::Reason", [
      ErrorReason<"Other", "Clang has nothing more specific">,
      ErrorReason<"Incomplete",
                  "nothing determines ParamName; give the arguments up to it",
                  "ErrorTest.cpp:incomplete">,
      ErrorReason<"Conflicting",
                  "ParamName was deduced as First and as Second",
                  "ErrorTest.cpp:conflicting">,
      ErrorReason<"Mismatch",
                  "the parameter expects First, the argument has Second",
                  "ErrorTest.cpp:mismatch">,
      ErrorReason<"InvalidExplicitArg",
                  "an explicitly given template argument does not fit its "
                  "parameter",
                  "ErrorTest.cpp:invalid-explicit-arg">,
      ErrorReason<"Substitution",
                  "the declaration is ill-formed with Deduced; Detail is what "
                  "Clang says",
                  "ErrorTest.cpp:substitution">,
      ErrorReason<"Constraint",
                  "Deduced does not satisfy a requires clause or a concept",
                  "ErrorTest.cpp:constraint">]>],
    "ErrorTest.cpp:deduction">;
def InstantiationError : ErrorKind<7,
    "The template does not compile with its arguments; the specialization "
    "becomes invalid, and later calls for it fail too (with cling, which "
    "undoes the input that failed, later calls instantiate and report "
    "again). Specialization is null when the arguments do not fit the "
    "template, as Diagnostics say.", [],
    "ErrorTest.cpp:instantiation">;
def LinkError : ErrorKind<8,
    "The code compiles, but the JIT cannot link it. A symbol that code which "
    "runs does not find is a SystemError instead with cling, and in an "
    "interpreter that CppInterOp did not create, whose JIT session keeps its "
    "own reporter; so is every link failure on Emscripten. Out of process, "
    "the JIT may report a missing symbol after the call returned: it is "
    "part of the LinkError of another call that fails meanwhile because a "
    "symbol is missing, or is printed.",
    [ErrorReasons<"Cpp::LinkError::Reason", [
      ErrorReason<"Undefined", "a symbol is missing", "ErrorTest.cpp:link">,
      ErrorReason<"Duplicate", "a symbol is defined twice">]>]>;

// --- Interpreter management ---

def CreateInterpreter : CppInterOpAPI {
  let Doc = [{Creates an owned instance of the interpreter we need for the various interop
services and pushes it onto a stack.
\param[in] Args - the list of arguments for interpreter constructor.
\param[in] GpuArgs - the arguments for CUDA; the first must be --cuda.
\param[in] CPPINTEROP_EXTRA_INTERPRETER_ARGS - an env variable, if defined,
          adds additional arguments to the interpreter.
Clang prints the diagnostics of bad arguments.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if GpuArgs do not start with --cuda">,
    Returns<SystemError, "with what went wrong">];

  let ReturnType = "Result<InterpRef, Error>";
  let NoCWrapper = true;
  let Args = [
    Arg<"const std::vector<const char*>&", "Args", "{}">,
    Arg<"const std::vector<const char*>&", "GpuArgs", "{}">
  ];
  let Class = Generation;
}

def GetInterpreter : CppInterOpAPI {
  let Doc = [{\returns the current interpreter instance, if any.}];

  let ReturnType = "InterpRef";
  let Class = Reflection;
  let ErrorCase = false;
}

def DeleteInterpreter : CppInterOpAPI {
  let Doc = [{Deletes an instance of an interpreter.
\param[in] I - the interpreter to be deleted, if nullptr, deletes the last.
Also accepts the interpreter given to UseExternalInterpreter. No thread may
delete \c I while a call of another thread into it, of any function, has not
returned.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if there is no interpreter, I is not "
                        "tracked in the stack, or while a call on I that "
                        "compiles, instantiates, links or runs code, such as "
                        "Declare, Process, InstantiateTemplate or "
                        "GetFunctionAddress, has not returned, of any thread, "
                        "as when code that I runs calls it">];
  let ReturnType = "Result<void>";
  let NoCWrapper = true;
  let Args = [Arg<"InterpRef", "I", "nullptr">];
  let Class = Generation;
}

def Process : CppInterOpAPI {
  let Doc = [{Declares and executes a code snippet in \c code. An error is not
printed; warnings are.}];
  let Errors = [
    Returns<CompileError, "of the code">,
    Returns<LinkError, "of running it">,
    Returns<SystemError, "for a failure that Clang does not describe">,
    Returns<UsageError, "InvalidArgument for a null code">];

  let ReturnType = "Result<void, Error>";
  let NoCWrapper = true;
  let Args = [Arg<"const char*", "code">];
  let Class = Generation;
}

def Declare : CppInterOpAPI {
  let Doc = [{Declares a code snippet in \c code. With cling, statements are not
run; clang-repl runs the code as Process does.
An error is not printed. Warnings are, unless \c silent is set. With
\c silent the diagnostics are suppressed, not captured: a CompileError has
none, and a failed input is not rolled back.}];
  let Errors = [
    Returns<CompileError, "of the code">,
    Returns<LinkError, "of linking it">,
    Returns<SystemError, "for a failure that Clang does not describe">,
    Returns<UsageError, "InvalidArgument for a null code">];

  let ReturnType = "Result<void, Error>";
  let NoCWrapper = true;
  let Args = [
    Arg<"const char*", "code">,
    Arg<"bool", "silent", "false">
  ];
  let Class = Generation;
}

def Evaluate : CppInterOpAPI {
  let Doc = [{Declares, executes and returns the execution result as a typed
\c Cpp::Box carrying the Kind tag and the source QualType (when available).
\c getKind() returns \c K_Unspecified if the input has no value.
\param[in] code - the snippet to declare and execute.
\returns a \c Cpp::Box. An error is not printed. Use \c unbox<T>() to extract a
         fundamental (assert-checked: \c T must match the runtime Kind) or
         \c getObjectPtr() for object payloads. For unknown-Kind extraction
         dispatch on \c getKind() / \c KindOf<T>() first, or use \c visit().}];
  let Errors = [
    Returns<CompileError, "of the code">,
    Returns<LinkError, "of running it">,
    Returns<SystemError, "for a failure that Clang does not describe">,
    Returns<UsageError, "InvalidArgument for a null code">];
  // A Result, and Box has non-trivial copy/dtor and cannot cross the C ABI;
  // no generated C wrapper.
  let NoCWrapper = true;
  let ReturnType = "Result<Box, Error>";
  let Args = [
    Arg<"const char*", "code">
  ];
  let Class = Generation;
}

// NOTE: cppinterop_Evaluate, which returns an integer for C, lives
// hand-written in CXCppInterOp.cpp: a Box cannot cross the C boundary.

// --- Scope / type queries ---

def GetScope : CppInterOpAPI {
  let Doc = [{Gets the namespace, class, class template, or typedef or alias
named \c name, in the global scope if \c parent is not passed; an empty name
is the global scope, whatever \c parent is.}];
  let Errors = [
    Returns<LookupError, "as GetNamed; WrongKind if the name is not that of "
                         "one of these">,
    Returns<UsageError, "as GetNamed">];

  let ReturnType = "Result<DeclRef>";
  let NoCWrapper = true;
  let Args = [
    Arg<"const std::string&", "name">,
    Arg<"ConstDeclRef", "parent", "nullptr">
  ];
  let Class = Lookup;
}

def GetNamed : CppInterOpAPI {
  let Doc = [{This function performs a lookup within the specified parent,
a specific named entity (functions, enums, etcetera).}];
  let Errors = [
    Returns<LookupError, "NotFound; Overloaded for a set of functions, and "
                         "for any name with several declarations at global "
                         "scope or in a scope that is neither a class nor a "
                         "namespace; Ambiguous within a class or namespace">,
    Returns<UsageError, "InvalidArgument if parent is not a scope, or a class "
                        "whose definition is invalid; Incomplete for a class "
                        "without a definition">];

  let ReturnType = "Result<DeclRef>";
  let NoCWrapper = true;
  let Args = [
    Arg<"const std::string&", "name">,
    Arg<"ConstDeclRef", "parent", "nullptr">
  ];
  let Class = Lookup;
}

def IsVisibleName : CppInterOpAPI {
  let Doc = [{Checks whether unqualified name lookup of \c name from within
\c parent (the global scope if null) finds any declaration, including
overload sets and declarations made visible by using-directives. A class
\c parent is completed first, which instantiates a class template
specialization; nothing is visible from a class or an enumeration without
a valid definition, nor from a \c parent that is not a scope.}];

  let ReturnType = "bool";
  let Args = [
    Arg<"const std::string&", "name">,
    Arg<"ConstDeclRef", "parent", "nullptr">
  ];
  let Class = ASTMutation;
}

def GetGlobalScope : CppInterOpAPI {
  let Doc = "Gets the global scope of the whole C++  instance.";

  let ReturnType = "DeclRef";
  let Class = Reflection;
  let ErrorCase = false;
}

def IsNamespace : CppInterOpAPI {
  let Doc = "Checks if the scope is a namespace or not.";

  let ReturnType = "bool";
  let Args = [Arg<"ConstDeclRef", "DRef">];
  let Class = Reflection;
}

def IsClass : CppInterOpAPI {
  let Doc = "Checks if the scope is a class or not.";

  let ReturnType = "bool";
  let Args = [Arg<"ConstDeclRef", "DRef">];
  let Class = Reflection;
}

def GetType : CppInterOpAPI {
  let Doc = [{Used to either get the built-in type of the provided string, or
use the name to lookup the actual type. When `parent` is non-null, scoped
lookup honours using-directives and type aliases declared inside it; passing
`nullptr` (the default) limits lookup to TU scope.
\returns the type; for a variable, function, field or enumerator, its type;
for a typedef, the type it names.}];
  let Errors = [
    Returns<LookupError, "as GetNamed; WrongKind if the name has no type, "
                         "such as that of a namespace">,
    Returns<UsageError, "InvalidArgument if parent is not a scope; otherwise "
                        "as GetNamed, unless name is that of a built-in "
                        "type">];

  let ReturnType = "Result<TypeRef>";
  let NoCWrapper = true;
  let Args = [Arg<"const std::string&", "name">,
              Arg<"ConstDeclRef", "parent", "nullptr">];
  let Class = Lookup;
}

def GetTypeFromScope : CppInterOpAPI {
  let Doc = [{This will convert a class into its type, so for example, you can
use it to declare variables in it.}];

  let ReturnType = "TypeRef";
  let Args = [Arg<"ConstDeclRef", "DRef">];
  let Class = Reflection;
}

def GetScopeFromType : CppInterOpAPI {
  let Doc = "Gets the scope of the type that is passed as a parameter.";

  let ReturnType = "DeclRef";
  let Args = [Arg<"ConstTypeRef", "TyRef">];
  let Class = Reflection;
}

def SizeOf : CppInterOpAPI {
  let Doc = [{Gets the size in bytes of the class \c DRef.}];
  let Errors = [
    Returns<UsageError, "Incomplete if it has no definition; InvalidArgument "
                        "if DRef is not a class, or one that depends on "
                        "template parameters, or its definition is invalid">,
    Returns<InstantiationError, "if it is a specialization, or a member "
                                "class of one, that does not compile">,
    Returns<SystemError, "for a failure that has no kind of its own">];
  let ReturnType = "Result<size_t, Error>";
  let NoCWrapper = true;
  let Args = [Arg<"ConstDeclRef", "DRef">];
  let Class = ASTMutation;
}

// --- Functions with overloads ---

def GetFunctionAddress_str : CppInterOpAPI {
  let Doc = [{\returns the address of the symbol, such as a function, given its
potentially mangled name.}];
  let Errors = [
    Returns<LookupError, "NotFound if no symbol has the name (a SystemError "
                         "on Emscripten)">,
    Returns<LinkError, "if the symbol does not materialize">,
    Returns<UsageError, "InvalidArgument for a null name">,
    Returns<SystemError, "for a failure that the JIT does not describe">];
  let CppName = "GetFunctionAddress";
  let ReturnType = "Result<void*, Error>";
  let NoCWrapper = true;
  let Args = [Arg<"const char*", "mangled_name">];
  let Hot = true;
  let Class = Generation;
}

def GetFunctionAddress_fn : CppInterOpAPI {
  let Doc = [{\returns the address of the function given its function declaration.
A template instantiation whose symbol the JIT already resolves, such as from a
library, is not instantiated: its address is that symbol's.}];
  let Errors = [
    Returns<LinkError, "if the code of the function is not there, or does "
                       "not materialize">,
    Returns<UsageError, "InvalidArgument if method is not a function or is a "
                        "constructor or a destructor, which have no one "
                        "address; Deleted for a deleted function">,
    Returns<InstantiationError, "of a body that does not instantiate">,
    Returns<CompileError, "if the code of the function does not compile">,
    Returns<SystemError, "for a failure that the JIT does not describe">];
  let CppName = "GetFunctionAddress";
  let ReturnType = "Result<void*, Error>";
  let NoCWrapper = true;
  let Args = [Arg<"FuncRef", "method">];
  let Hot = true;
  let Class = Generation;
}

// --- Construction / destruction ---

def Construct : CppInterOpAPI {
  let Doc = [{Creates one or more objects of class \c scope by calling its default
constructor.
\param[in] DRef Class to construct, or its constructor
\param[in] arena If set, this API uses placement new to construct at this
address.
\param[in] count The number of objects to construct.
\returns a pointer to the constructed object, which is arena if placement
new is used.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if DRef is null, or neither a "
                        "class nor a constructor; Incomplete for a class "
                        "without a definition; Abstract for an abstract one; "
                        "InvalidArgument for one without a default "
                        "constructor, a count of 0, a "
                        "constructor that needs arguments, an inherited one "
                        "that takes no argument, which would be a default "
                        "constructor that a using-declaration does not make, "
                        "or a count above 1 "
                        "with a constructor that is not a default "
                        "constructor or that a using-declaration inherits; "
                        "as GetDefaultConstructor and MakeFunctionCallable">,
    Returns<InstantiationError, "as GetDefaultConstructor and "
                                "MakeFunctionCallable">,
    Returns<CompileError, "as MakeFunctionCallable">,
    Returns<LinkError, "as MakeFunctionCallable">,
    Returns<SystemError, "as MakeFunctionCallable, and when the constructor "
                         "makes no object">];

  let ReturnType = "Result<ObjectRef, Error>";
  let NoCWrapper = true;
  let Args = [
    Arg<"DeclRef", "DRef">,
    Arg<"void*", "arena", "nullptr">,
    Arg<"size_t", "count", "1UL">
  ];
  let Class = Generation;
}

def Destruct : CppInterOpAPI {
  let Doc = [{Destroys one or more objects of a class
\param[in] This this pointer of the object to destruct. Can also be the
starting address of an array of objects
\param[in] DRef Class to destruct
\param[in] withFree if true, we call operator delete/free, else just the
destructor
\param[in] count indicate the number of objects to destruct, if \c This
points to an array of objects}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if This is null or DRef is not a "
                        "class; Incomplete if the class has no definition; "
                        "Deleted if its destructor is deleted">,
    Returns<InstantiationError, "of a class template specialization that does "
                                "not instantiate, or of a destructor whose body "
                                "does not">,
    Returns<CompileError, "of the wrapper that calls the destructor">,
    Returns<LinkError, "that kept the destructor from being linked">,
    Returns<SystemError, "for a failure that the compiler does not describe">];
  let ReturnType = "Result<void, Error>";
  let NoCWrapper = true;
  let Args = [
    Arg<"ObjectRef", "This">,
    Arg<"DeclRef", "DRef">,
    Arg<"bool", "withFree", "true">,
    Arg<"size_t", "count", "0UL">
  ];
  let Class = Generation;
}

// --- Auto-generated remaining dispatch entries ---

def GetResourceDir : CppInterOpAPI {
  let Doc = "Returns the resource-dir path (for headers).";

  let ReturnType = "const char*";
  let Class = Generation;
  let ErrorCase = false;
}

def AddIncludePath : CppInterOpAPI {
  let Doc = [{Secondary search path for headers, if not found using the
GetResourceDir() function.}];

  let ReturnType = "void";
  let Args = [
    Arg<"const char*", "dir">
  ];
  let Class = Generation;
  let ErrorCase = false;
}

def LoadLibrary : CppInterOpAPI {
  let Doc = [{Finds \c lib_stem considering the list of search paths and loads it by
calling dlopen.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument for a null or empty lib_stem">,
    Returns<LookupError, "NotFound if lookup does not find the library, not "
            "on Emscripten">,
    Returns<SystemError, "with the dlerror() text if it does not load, also "
            "if it is not there on Emscripten; with cling a generic message, "
            "and cling prints its own">];

  // The C wrapper returns true on success; CXCppInterOp.cpp keeps it by hand.
  let NoCWrapper = true;
  let ReturnType = "Result<void, Error>";
  let Args = [
    Arg<"const char*", "lib_stem">,
    Arg<"bool", "lookup", "true">
  ];
  let Class = Generation;
}

def ObjToString : CppInterOpAPI {
  let Doc = [{Prints \c V as the interpreter would show it. A view of an object
that is not owned is \c Box::AdoptObject(obj, nullptr, type).
\returns the text.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if V holds no value, has no type, "
                        "or holds an object that is neither a value of "
                        "Evaluate nor a view, and with cling if it holds a "
                        "fundamental whose type is not a built-in or "
                        "enumeration type of its size, or a view of a null "
                        "address; Unsupported with clang-repl, which has no "
                        "printer for it yet">];
  let ReturnType = "Result<std::string>";
  let NoCWrapper = true;
  let Args = [Arg<"const Box&", "V">];
  let Class = Generation;
}

def GetValueKind : CppInterOpAPI {
  let Doc = "Get if lvalue or rvalue reference";

  let ReturnType = "ValueKind";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def GetNonReferenceType : CppInterOpAPI {
  let Doc = "Get the type that the reference refers to";

  let ReturnType = "TypeRef";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def IsEnumType : CppInterOpAPI {
  let Doc = "Checks if the passed value is an enum type or not.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def GetLanguage : CppInterOpAPI {
  let Doc = "Returns the programming language of the interpreter.";

  let ReturnType = "InterpreterLanguage";
  let Args = [
    Arg<"InterpRef", "I", "nullptr">
  ];
  let Class = Reflection;
  let ErrorCase = false;
}

def GetLanguageStandard : CppInterOpAPI {
  let Doc = "Returns the language standard of the interpreter.";

  let ReturnType = "InterpreterLanguageStandard";
  let Args = [
    Arg<"InterpRef", "I", "nullptr">
  ];
  let Class = Reflection;
  let ErrorCase = false;
}

def GetReferencedType : CppInterOpAPI {
  let Doc = "Get lvalue referenced type, or rvalue if rvalue is true";

  let ReturnType = "TypeRef";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">,
    Arg<"bool", "rvalue", "false">
  ];
  let Class = Reflection;
}

def IsPointerType : CppInterOpAPI {
  let Doc = "Checks if type is a pointer";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def GetPointeeType : CppInterOpAPI {
  let Doc = "Get the underlying pointee type";

  let ReturnType = "TypeRef";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def GetPointerType : CppInterOpAPI {
  let Doc = "Get the pointer to type";

  let ReturnType = "TypeRef";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def IsReferenceType : CppInterOpAPI {
  let Doc = "Checks if type is a reference";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def GetTypeAsString : CppInterOpAPI {
  let Doc = "Gets the Type (passed as a parameter) as a String value.";

  let ReturnType = "std::string";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def GetCanonicalType : CppInterOpAPI {
  let Doc = [{Gets the Canonical Type string from the std string. A canonical type
is the type with any typedef names, syntactic sugars or modifiers stripped
out of it.}];

  let ReturnType = "TypeRef";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def HasTypeQualifier : CppInterOpAPI {
  let Doc = [{Checks if the passed type has qual Qualifiers
qual can be ORed value of enum QualKind}];

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">,
    Arg<"QualKind", "qual">
  ];
  let Class = Reflection;
}

def RemoveTypeQualifier : CppInterOpAPI {
  let Doc = [{Returns type with the qual Qualifiers removed
qual can be ORed value of enum QualKind}];

  let ReturnType = "TypeRef";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">,
    Arg<"QualKind", "qual">
  ];
  let Class = Reflection;
}

def GetUnderlyingType : CppInterOpAPI {
  let Doc = "Gets the pure, Underlying Type (as opposed to the Using Type).";

  let ReturnType = "TypeRef";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def IsRecordType : CppInterOpAPI {
  let Doc = "Checks if the provided parameter is a Record (struct).";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def GetVariableType : CppInterOpAPI {
  let Doc = "Gets the type of the variable that is passed as a parameter.";

  let ReturnType = "TypeRef";
  let Args = [
    Arg<"ConstDeclRef", "var">
  ];
  let Class = Reflection;
}

def GetComplexType : CppInterOpAPI {
  let Doc = "\\returns the complex of the provided type.";

  let ReturnType = "TypeRef";
  let Args = [
    Arg<"ConstTypeRef", "element_type">
  ];
  let Class = Reflection;
}

def GetUnderlyingScope : CppInterOpAPI {
  let Doc = [{\returns the canonical declaration of what \c DRef names: through
a typedef, the class or enum it names; through a using-declaration, its
target; else \c DRef itself; null for null.}];

  let ReturnType = "DeclRef";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def GetTemplatedDecl : CppInterOpAPI {
  let Doc = [{Returns the templated (pattern) declaration of a class or
function template, or of the class template that a specialization
specializes (canonical); any other declaration, such as a variable or alias
template, comes back unchanged.}];

  let ReturnType = "DeclRef";
  let Args = [
    Arg<"DeclRef", "DRef">
  ];
  let Class = Reflection;
}

defvar InstantiateTemplateErrors = [
  Returns<UsageError, "InvalidArgument if tmpl is not a template or is an "
          "alias template that does not name a class, or an argument has no "
          "type, or a value that is not an optionally negative decimal "
          "integer that its type, integral or an enumeration, holds, or "
          "template_args is null with a non-zero template_args_size">,
  Returns<DeductionError, "of a function template whose arguments do not fit">,
  Returns<InstantiationError, "of a template that does not compile with them">,
  Returns<SystemError, "for a failure that has no kind of its own">];

def InstantiateTemplate : CppInterOpAPI {
  let Doc = [{Builds a template instantiation for a given templated declaration.
Offers a single interface for instantiation of class, function and
variable templates

\param[in] tmpl - Uninstantiated template class/function
\param[in] template_args - Pointer to vector of template arguments stored
          in the \c TemplateArgInfo struct
\param[in] template_args_size - Size of the vector of template arguments
          passed as \c template_args
\param[in] instantiate_body - also instantiate/define the body

\returns the instantiated class, function or variable.

A specialization that fails to instantiate becomes invalid: with clang-repl,
later calls for it return the first InstantiationError again, with its
diagnostics; with cling, which undoes the input that failed, later calls
instantiate and report again. A class
template without a definition gives an incomplete class, not an error.}];
  let Errors = InstantiateTemplateErrors;
  let ReturnType = "Result<DeclRef, Error>";
  let NoCWrapper = true;
  let Args = [
    Arg<"DeclRef", "tmpl">,
    Arg<"const TemplateArgInfo*", "template_args">,
    Arg<"size_t", "template_args_size">,
    Arg<"bool", "instantiate_body", "false">
  ];
  let Deprecated = "use the const std::vector<TemplateArgInfo>& overload";
  let Class = Generation;
}

def InstantiateTemplateVec : CppInterOpAPI {
  let Doc = [{Convenience overload of \c InstantiateTemplate that takes the
template argument list by const reference. Equivalent to calling the
pointer+size overload with \c template_args.data() and
\c template_args.size().}];
  let Errors = InstantiateTemplateErrors;
  let CppName = "InstantiateTemplate";
  let ReturnType = "Result<DeclRef, Error>";
  let NoCWrapper = true;
  let Args = [
    Arg<"DeclRef", "tmpl">,
    Arg<"const std::vector<TemplateArgInfo>&", "template_args">,
    Arg<"bool", "instantiate_body", "false">
  ];
  let Class = Generation;
}

def GetParentScope : CppInterOpAPI {
  let Doc = "Gets the parent of the scope that is passed as a parameter.";

  let ReturnType = "DeclRef";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def IsTemplate : CppInterOpAPI {
  let Doc = "Checks if it is a templated class.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def IsTypedefed : CppInterOpAPI {
  let Doc = "Checks if \\c DRef introduces a typedef name via \\c typedef or \\c using.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def IsClassPolymorphic : CppInterOpAPI {
  let Doc = [{Checks if the klass polymorphic.
which means that the class contains or inherits a virtual function}];

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def Demangle : CppInterOpAPI {
  let Doc = [{\returns the demangled representation of \c mangled_name.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if it is not a mangled name">];
  let ReturnType = "Result<std::string>";
  let NoCWrapper = true;
  let Args = [
    Arg<"const std::string&", "mangled_name">
  ];
  let Class = Lookup;
}

def GetSizeOfType : CppInterOpAPI {
  let Doc = [{\returns the size in bytes of the type.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument for a null type, a function type, an "
                        "array of variable length, or one that depends on "
                        "template parameters, is not deduced, or is the "
                        "placeholder type of an expression, such as of an "
                        "overload set; Incomplete for void or an array of "
                        "unknown bound; for a class or an array of one, as "
                        "SizeOf">,
    Returns<InstantiationError, "for a class or an array of one, as SizeOf">,
    Returns<SystemError, "for a failure that has no kind of its own">];

  let ReturnType = "Result<size_t, Error>";
  let NoCWrapper = true;
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = ASTMutation;
}

def IsBuiltin : CppInterOpAPI {
  let Doc = "Checks if it is a \"built-in\" or a \"complex\" type.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def IsComplete : CppInterOpAPI {
  let Doc = [{Checks if the class definition is present, or not. A class template
specialization, or a member class of one, is instantiated if necessary; one
that does not instantiate is not complete, nor is a class whose definition is
invalid.}];

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = ASTMutation;
}

def GetOrForceDefinition : CppInterOpAPI {
  let Doc = [{Returns the definition of the entity referenced by \p DRef,
forcing it into the AST if only a declaration is currently loaded. Dispatches
on the entity kind using its getDefinition() accessor: a tag (class/struct/
union/enum) is completed through Sema, which drives on-demand header parsing
and template instantiation; a function has its body instantiated; a variable
resolves to its defining declaration.}];
  let Errors = [
    Returns<UsageError, "Incomplete when the entity has none available, such "
                        "as a forward declaration whose header is absent; "
                        "InvalidArgument for a null DRef, an entity without a "
                        "definition concept, or an invalid definition">,
    Returns<InstantiationError, "for a specialization, or a member class of "
                                "one, that does not compile">,
    Returns<CompileError, "of the definition of a class that Clang completes">,
    Returns<SystemError, "for a failure that has no kind of its own">];
  let ReturnType = "Result<DeclRef, Error>";
  let NoCWrapper = true;
  let Args = [
    Arg<"DeclRef", "DRef">
  ];
  let Class = ASTMutation;
}

def Allocate : CppInterOpAPI {
  let Doc = [{Allocates memory required by an object of a given class
\param[in] DRef Given class for which to allocate memory for
\param[in] count The number of objects to allocate for.}];
  let Errors = [
    Returns<UsageError, "as SizeOf; InvalidArgument if count times the size "
                        "of the class overflows size_t">,
    Returns<InstantiationError, "as SizeOf">,
    Returns<SystemError, "for a failure that has no kind of its own">];
  let ReturnType = "Result<ObjectRef, Error>";
  let NoCWrapper = true;
  let Args = [
    Arg<"DeclRef", "DRef">,
    Arg<"size_t", "count", "1UL">
  ];
  let Class = Generation;
}

def Deallocate : CppInterOpAPI {
  let Doc = [{Deallocates memory for a given class.
\param[in] scope Class to indicate size of memory to deallocate
\param[in] count is used to indicate the number of objects to dallocate for}];

  let ReturnType = "void";
  let Args = [
    Arg<"DeclRef", "DRef">,
    Arg<"ObjectRef", "address">,
    Arg<"size_t", "count", "1UL">
  ];
  let Class = Generation;
  let ErrorCase = false;
}

def IsAbstract : CppInterOpAPI {
  let Doc = [{Checks if a class is abstract. Abstractness is a property of the
class definition: if only a declaration is loaded, the definition is first
forced into the AST (see GetOrForceDefinition).}];

  let ReturnType = "bool";
  let Args = [
    Arg<"DeclRef", "DRef">
  ];
  let Class = ASTMutation;
}

def IsEnumScope : CppInterOpAPI {
  let Doc = "Checks if it is an enum name (EnumDecl represents an enum name).";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def IsEnumConstant : CppInterOpAPI {
  let Doc = [{Checks if it is an enum's value (EnumConstantDecl represents
each enum constant that is defined).}];

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def IsAggregate : CppInterOpAPI {
  let Doc = [{\returns true if \c DRef is an aggregate class
([dcl.init.aggr]), or a variable or field of array type; false for a class
that is only declared.}];

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def IsVariable : CppInterOpAPI {
  let Doc = "Checks if the passed value is a variable.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def GetAllCppNames : CppInterOpAPI {
  let ReturnType = "void";
  let Args = [
    Arg<"ConstDeclRef", "DRef">,
    OutArg<"std::set<std::string>&", "names">
  ];
  let Class = Reflection;
}

def GetUsingNamespaces : CppInterOpAPI {
  let Doc = "Gets the list of namespaces utilized in the supplied scope.";

  let ReturnType = "std::vector<DeclRef>";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def GetCompleteName : CppInterOpAPI {
  let Doc = [{This is similar to GetName() function, but besides
the name, it also gets the template arguments.}];

  let ReturnType = "std::string";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def GetDestructor : CppInterOpAPI {
  let Doc = [{\returns the class destructor, also a deleted one (see
IsFunctionDeleted), null for the pattern of a class template that declares
none.}];
  let Errors = [
    Returns<UsageError, "Incomplete for a class without a definition; "
                        "InvalidArgument if DRef is not a class or its "
                        "definition is invalid">,
    Returns<InstantiationError, "of a class template specialization that does "
                                "not instantiate">,
    Returns<CompileError, "of what Clang reports while it declares an implicit "
                          "one">,
    Returns<SystemError, "for a failure that has no kind of its own">];
  let ReturnType = "Result<FuncRef, Error>";
  let NoCWrapper = true;
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = ASTMutation;
}

def IsVirtualMethod : CppInterOpAPI {
  let Doc = "Checks if the provided parameter is a 'Virtual' method.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstFuncRef", "method">
  ];
  let Class = Reflection;
}

def GetNumBases : CppInterOpAPI {
  let Doc = [{Gets the number of Base Classes for the Derived Class that
is passed as a parameter. Bases are a property of the class definition: if
only a declaration is loaded, the definition is first forced into the AST
(see GetOrForceDefinition).
\returns the number of bases, 0 if DRef is not a class with a definition; with
clang-repl, why a specialization does not instantiate is kept for SizeOf.}];

  let ReturnType = "size_t";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = ASTMutation;
}

def GetName : CppInterOpAPI {
  let Doc = [{Gets the name of any named decl (a class,
namespace, variable, or a function).}];

  let ReturnType = "std::string";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def GetBaseClass : CppInterOpAPI {
  let Doc = [{Gets a specific Base Class using its index. Typically GetNumBases()
is used to get the number of Base Classes, and then that number
can be used to iterate through the index value to get each specific
base class. As for GetNumBases(), the definition is forced into the AST if
only a declaration is loaded.
\returns the base class.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument for an index out of range, if DRef "
                        "is not a class, or if its definition is invalid, as "
                        "that of a specialization that does not instantiate "
                        "is, for which SizeOf returns why; "
                        "Incomplete for a class without a definition">,
    Returns<LookupError, "WrongKind for a dependent base, such as a template "
                         "parameter, which is a class only in an "
                         "instantiation">];
  let ReturnType = "Result<DeclRef>";
  let NoCWrapper = true;
  let Args = [
    Arg<"ConstDeclRef", "DRef">,
    Arg<"size_t", "ibase">
  ];
  let Class = Lookup;
}

def IsSubclass : CppInterOpAPI {
  let Doc = [{Checks if the supplied Derived Class is a sub-class of the
provided Base Class. A class is a sub-class of itself, by any of its
declarations; what is not a class is a sub-class of nothing.
\param[in] check_access if true, the base must also be reachable through a
public path and not be ambiguous, as a derived-to-base conversion outside the
class and its friends requires. Access is ignored by default.}];

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "derived">,
    Arg<"ConstDeclRef", "base">,
    Arg<"bool", "check_access", "false">
  ];
  let Hot = true;
  let Class = Reflection;
}

def GetOperator : CppInterOpAPI {
  let Doc = "\\returns list of operator overloads";

  let ReturnType = "void";
  let Args = [
    Arg<"ConstDeclRef", "DRef">,
    Arg<"Operator", "op">,
    OutArg<"std::vector<FuncRef>&", "operators">,
    Arg<"OperatorArity", "kind", "kBoth">
  ];
  let Class = Reflection;
}

def GetBaseClassOffset : CppInterOpAPI {
  let Doc = [{Returns the byte offset from derived to base. Without an address,
the offset comes from the record layout of a complete derived object. If address
points to a live derived object or subobject and the path to base contains a
virtual base, the offset is read from its vtable/vbtable. This also works when
the complete object's dynamic type is unknown to the interpreter.
\returns the offset, 0 if derived and base are the same class.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if either is null or not a class, "
                        "base is not a base of derived, derived depends on "
                        "template parameters or its definition is invalid; "
                        "Incomplete if derived has no definition">,
    Returns<LookupError, "Ambiguous if derived has several subobjects of base "
                         "(a non-virtual diamond)">,
    Returns<InstantiationError, "of derived, a class template specialization "
                                "that does not instantiate">,
    Returns<SystemError, "for a failure that has no kind of its own">];

  let ReturnType = "Result<int64_t, Error>";
  let NoCWrapper = true;
  let Args = [
    Arg<"ConstDeclRef", "derived">,
    Arg<"ConstDeclRef", "base">,
    Arg<"const void*", "address", "nullptr">
  ];
  let Class = ASTMutation;
}

def GetClassMethods : CppInterOpAPI {
  let Doc = [{Sets a list of all the Methods that are in the Class that is
supplied as a parameter.
\param[in] klass - Pointer to the scope/class under which the methods have
          to be retrieved
\param[out] methods - Vector of methods in the class}];

  let ReturnType = "void";
  let Args = [
    Arg<"ConstDeclRef", "DRef">,
    OutArg<"std::vector<FuncRef>&", "methods">
  ];
  let Class = ASTMutation;
}

def IsFunctionProtoType : CppInterOpAPI {
  let Doc = "Check if given type is FunctionProtoType.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def GetOwnershipBehaviour : CppInterOpAPI {
  let Doc = [{Returns the ownership behaviour the function declares, as a
bitmask of OwnershipBehaviour flags read off its ownership_returns,
ownership_takes and ownership_holds attributes.}];

  let ReturnType = "OwnershipBehaviour";
  let Args = [
    Arg<"ConstFuncRef", "func">
  ];
  let Class = Reflection;
}

def GetDeallocationIndexes : CppInterOpAPI {
  let Doc = [{Returns a bitmask of the parameters whose ownership the function
takes or holds, as annotated by ownership_takes/ownership_holds: The mask is meaningful only when
GetOwnershipBehaviour reports OwnershipTakes or OwnershipHolds.}];

  let ReturnType = "uint64_t";
  let Args = [
    Arg<"ConstFuncRef", "func">
  ];
  let Class = Reflection;
}

def GetAllocationSizeParamIndex : CppInterOpAPI {
  let Doc = [{Returns the 0-based index of the parameter carrying the allocation
size for a function annotated with ownership_returns, or -1 if the function is
not so annotated or the size argument was omitted.}];

  let ReturnType = "int";
  let Args = [
    Arg<"ConstFuncRef", "func">
  ];
  let Class = Reflection;
}

def GetAllocType: CppInterOpAPI {
  let Doc = "Analyzes function's body to detect memory allocation behaviour";

  let ReturnType = "AllocType";
  let Args = [
    Arg<"ConstFuncRef", "Fn">
  ];
  let Class = Reflection;
}

def GetDeallocType : CppInterOpAPI {
  let Doc = "Analyzes function's body to detect memory deallocation behaviour";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstFuncRef", "Fn">,
    OutArg<"std::vector<DeallocType>&", "valPerParam">
  ];
  let Class = Reflection;
}

def GetFnTypeSignature : CppInterOpAPI {
  let Doc = [{Pushed the signature type of the given function type,
  where the first item is the return type.}];

  let ReturnType = "void";
  let Args = [
    Arg<"ConstTypeRef", "fn_type">,
    OutArg<"std::vector<TypeRef>&", "sig">
  ];
  let Class = Reflection;
}

def GetFunctionNumArgs : CppInterOpAPI {
  let Doc = "Gets the number of Arguments for the provided function.";

  let ReturnType = "size_t";
  let Args = [
    Arg<"ConstFuncRef", "func">
  ];
  let Class = Reflection;
}

def GetFunctionArgName : CppInterOpAPI {
  let Doc = "\\returns the argument name of function as string.";

  let ReturnType = "std::string";
  let Args = [
    Arg<"ConstFuncRef", "func">,
    Arg<"size_t", "param_index">
  ];
  let Class = Reflection;
}

def GetFunctionArgType : CppInterOpAPI {
  let Doc = [{For each Argument of a function, you can get the Argument Type
by providing the Argument Index, based on the number of arguments
from the GetFunctionNumArgs() function.}];

  let ReturnType = "TypeRef";
  let Args = [
    Arg<"ConstFuncRef", "func">,
    Arg<"size_t", "iarg">
  ];
  let Class = Reflection;
}

def IsConstMethod : CppInterOpAPI {
  let Doc = "Checks if a function declared is of const type or not.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstFuncRef", "method">
  ];
  let Class = Reflection;
}

def IsTemplatedFunction : CppInterOpAPI {
  let ReturnType = "bool";
  let Args = [
    Arg<"ConstFuncRef", "func">
  ];
  let Class = Reflection;
}

def IsStaticMethod : CppInterOpAPI {
  let Doc = "Checks if the provided parameter is a 'Static' method.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstFuncRef", "method">
  ];
  let Class = Reflection;
}

def IsFunctionDeleted : CppInterOpAPI {
  let Doc = "\\returns if a function was marked as \\c =delete.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstFuncRef", "function">
  ];
  let Class = Reflection;
}

def IsPublicMethod : CppInterOpAPI {
  let Doc = "Checks if the provided parameter is a 'Public' method.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstFuncRef", "method">
  ];
  let Class = Reflection;
}

def IsProtectedMethod : CppInterOpAPI {
  let Doc = "Checks if the provided parameter is a 'Protected' method.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstFuncRef", "method">
  ];
  let Class = Reflection;
}

def IsPrivateMethod : CppInterOpAPI {
  let Doc = "Checks if the provided parameter is a 'Private' method.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstFuncRef", "method">
  ];
  let Class = Reflection;
}

def IsConstructor : CppInterOpAPI {
  let Doc = "Checks if the provided parameter is a Constructor.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstFuncRef", "method">
  ];
  let Class = Reflection;
}

def IsDestructor : CppInterOpAPI {
  let Doc = "Checks if the provided parameter is a Destructor.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstFuncRef", "method">
  ];
  let Class = Reflection;
}

def GetDatamembers : CppInterOpAPI {
  let Doc = "Gets all the Fields/Data Members of a Class";

  let ReturnType = "void";
  let Args = [
    Arg<"DeclRef", "DRef">,
    OutArg<"std::vector<DeclRef>&", "datamembers">
  ];
  let Class = ASTMutation;
}

def GetStaticDatamembers : CppInterOpAPI {
  let Doc = [{Gets all the Static Fields/Data Members of a Class
\param[in] scope - class
\param[out] funcs - vector of static data members}];

  let ReturnType = "void";
  let Args = [
    Arg<"ConstDeclRef", "DRef">,
    OutArg<"std::vector<DeclRef>&", "datamembers">
  ];
  let Class = ASTMutation;
}

def LookupDatamember : CppInterOpAPI {
  let Doc = [{This is a Lookup function to be used specifically for data members.
Only \c parent itself is searched, not its bases; a null \c parent is an
unqualified lookup at global scope, which may be ambiguous through
using-directives.
\returns the data member.}];
  let Errors = [
    Returns<LookupError, "NotFound or Ambiguous for the name; WrongKind if it "
            "is not a field of parent, also for static data members, member "
            "functions and a member of an anonymous union">,
    Returns<UsageError, "InvalidArgument if parent is not a scope">];
  let ReturnType = "Result<DeclRef>";
  let NoCWrapper = true;
  let Args = [
    Arg<"const std::string&", "name">,
    Arg<"ConstDeclRef", "parent">
  ];
  let Class = Lookup;
}

def IsLambdaClass : CppInterOpAPI {
  let Doc = "Check if the given type is a lamda class";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def GetQualifiedName : CppInterOpAPI {
  let Doc = [{Gets the "qualified" name (including the namespace) of any
named decl (a class, namespace, variable, or a function).}];

  let ReturnType = "std::string";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def GetVariableOffset : CppInterOpAPI {
  let Doc = [{Gets the address of the variable, you can use it to get the
value stored in the variable. For a field, the offset in \c parent, or in its
class.}];
  let Errors = [
    Returns<InstantiationError, "of a definition that does not instantiate">,
    Returns<CompileError, "if it does not compile">,
    Returns<LinkError, "if the variable is not defined">,
    Returns<UsageError, "InvalidArgument if var is not a variable, or for a "
                        "field, parent is not a class (or a typedef of one) "
                        "or does not derive from the class of the field, or "
                        "parent or that class depends on template parameters "
                        "or is invalid, or var is a field of an anonymous "
                        "union that is a variable; Unsupported if the path "
                        "from parent to that class goes through a virtual "
                        "base, whose offset depends on the object">,
    Returns<LookupError, "Ambiguous if parent has several subobjects of the "
                         "class of the field, as GetBaseClassOffset">,
    Returns<SystemError, "for a failure that the JIT does not describe">];

  let ReturnType = "Result<intptr_t, Error>";
  let NoCWrapper = true;
  let Args = [
    Arg<"ConstDeclRef", "var">,
    Arg<"ConstDeclRef", "parent", "nullptr">
  ];
  let Class = ASTMutation;
}

def IsPublicVariable : CppInterOpAPI {
  let Doc = "Checks if the provided variable is a 'Public' variable.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "var">
  ];
  let Class = Reflection;
}

def IsProtectedVariable : CppInterOpAPI {
  let Doc = "Checks if the provided variable is a 'Protected' variable.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "var">
  ];
  let Class = Reflection;
}

def IsPrivateVariable : CppInterOpAPI {
  let Doc = "Checks if the provided variable is a 'Private' variable.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "var">
  ];
  let Class = Reflection;
}

def IsStaticVariable : CppInterOpAPI {
  let Doc = "Checks if the provided variable is a 'Static' variable.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "var">
  ];
  let Class = Reflection;
}

def IsConstVariable : CppInterOpAPI {
  let Doc = "Checks if the provided variable is a 'Constant' variable.";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "var">
  ];
  let Class = Reflection;
}

def GetDimensions : CppInterOpAPI {
  let Doc = "Gets the size/dimensions of a multi-dimension array.";
  // FIXME: Rework to use a C-compatible array type.
  let NoCWrapper = true;
  let ReturnType = "std::vector<long int>";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def GetEnumConstants : CppInterOpAPI {
  let Doc = "Gets a list of all the enum constants for an enum.";

  let ReturnType = "std::vector<DeclRef>";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def GetEnumConstantType : CppInterOpAPI {
  let Doc = "Gets the type of the enum constant that was passed.";

  let ReturnType = "TypeRef";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def GetEnumConstantValue : CppInterOpAPI {
  let Doc = [{Gets the value of the enum constant that was passed into this
function, as its 64-bit bit pattern (values above INT64_MAX come back as
their two's complement representation).}];

  let ReturnType = "int64_t";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Reflection;
}

def DumpScope : CppInterOpAPI {
  let ReturnType = "void";
  let Args = [
    Arg<"ConstDeclRef", "DRef">
  ];
  let Class = Lookup;
}

def AddSearchPath : CppInterOpAPI {
  let Doc = "Adds a Search Path for the Interpreter to get the libraries.";

  let ReturnType = "void";
  let Args = [
    Arg<"const char*", "dir">,
    Arg<"bool", "isUser", "true">,
    Arg<"bool", "prepend", "false">
  ];
  let Class = Generation;
  let ErrorCase = false;
}

def IsDebugOutputEnabled : CppInterOpAPI {
  let Doc = "\\returns true if the debugging printouts on stderr are enabled.";

  let ReturnType = "bool";
  let Class = Reflection;
  let ErrorCase = false;
}

def EnableDebugOutput : CppInterOpAPI {
  let Doc = [{Enables or disables the debugging printouts on stderr.
Debugging output can be enabled also by the environment variable
CPPINTEROP_EXTRA_INTERPRETER_ARGS. For example,
CPPINTEROP_EXTRA_INTERPRETER_ARGS="-mllvm -debug-only=jitcall" to produce
only debug output for jitcall events.}];

  let ReturnType = "void";
  let Args = [
    Arg<"bool", "value", "true">
  ];
  let Class = Reflection;
  let ErrorCase = false;
}

def GetDoxygenComment : CppInterOpAPI {
  let Doc = [{Retrieves the Doxygen documentation comment for a declaration.
\param[in] scope -- The declaration to get the comment for.
\param[in] strip_comment_markers -- If true, removes comment markers (///,
/**, etc.).
\returns The documentation comment, or empty string if none exists.}];

  let ReturnType = "std::string";
  let Args = [
    Arg<"ConstDeclRef", "DRef">,
    Arg<"bool", "strip_comment_markers", "true">
  ];
  let Class = Reflection;
}

def IsExplicit : CppInterOpAPI {
  let Doc = "Checks if the provided constructor or conversion operator is explicit";

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstFuncRef", "method">
  ];
  let Class = Reflection;
}


// --- Functions not previously in the dispatch table ---

def ActivateInterpreter : CppInterOpAPI {
  let Doc = [{Activates an instance of an interpreter to DRef subsequent API
requests. Also accepts the interpreter given to UseExternalInterpreter.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if I is null or not tracked in the "
                        "stack">];
  let ReturnType = "Result<void>";
  let NoCWrapper = true;
  let Args = [Arg<"InterpRef", "I">];
  let Class = Generation;
}

def AddTypeQualifier : CppInterOpAPI {
  let Doc = [{Returns type with the qual Qualifiers added.
qual can be ORed value of enum QualKind.}];
  let ReturnType = "TypeRef";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">,
    Arg<"QualKind", "qual">
  ];
  let Class = Reflection;
}

def BeginStdStreamCapture : CppInterOpAPI {
  let Doc = [{Begins recording the given standard stream.
\param[in] fd_kind The stream to be captured.}];
  let ReturnType = "void";
  let Args = [Arg<"CaptureStreamKind", "fd_kind">];
  let Class = Generation;
  let ErrorCase = false;
}

def BestOverloadFunctionMatch : CppInterOpAPI {
  let Doc = [{Finds the best overload match among \c candidates based on the
explicit template arguments (if any) and the argument types.

For a non-static member function candidate, the first entry of \c arg_types
is the type of the object the function is called on, and the remaining
entries are the call arguments. With \c is_operator set, the call is
resolved as an operator call.

For any call, as with argument-dependent lookup, a friend function declared
only inside a class (a hidden friend, which \c GetOperator returns for a
namespace) is only considered if that class is an associated class of one of
the types in \c arg_types, including the type of the object for a member
function call.

Overload resolution does not consider, and an error does not list, a null
candidate, one that is not a function or a function template, a hidden friend
that argument-dependent lookup of \c arg_types would not find, or a non-static
member function when the first entry of \c arg_types is not of a class type.

A hard error that Clang reports while it matches, such as of a template nested
too deep, is not captured: it goes to the diagnostic consumer, and the
candidate does not fit.

\returns the best match.}];
  let Errors = [
    Returns<OverloadError, "that tells for each candidate why it was not "
            "chosen">,
    Returns<UsageError, "InvalidArgument for an argument or a template "
            "argument without a type, or with a value that is not an "
            "optionally negative decimal integer that its type, integral or "
            "an enumeration, holds">,
    Returns<SystemError, "for a failure that has no kind of its own">];
  let NoCWrapper = true;
  let ReturnType = "Result<FuncRef, Error>";
  let Args = [
    Arg<"const std::vector<FuncRef>&", "candidates">,
    Arg<"const std::vector<TemplateArgInfo>&", "explicit_types">,
    Arg<"const std::vector<TemplateArgInfo>&", "arg_types">,
    Arg<"bool", "is_operator", "false">
  ];
  let Hot = true;
  let Class = ASTMutation;
}

def CodeComplete : CppInterOpAPI {
  let Doc = [{Append all code completion suggestions to Results.
\param[out] Results CC suggestions for code fragment (appended).
\param[in] code Code fragment to complete.
\param[in] complete_line Position (line) in code for suggestion.
\param[in] complete_column Position (column) in code for suggestion.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if code is null">,
    Returns<SystemError, "if the completion cannot be computed">];
  let ReturnType = "Result<void, Error>";
  let NoCWrapper = true;
  let Args = [
    OutArg<"std::vector<std::string>&", "Results">,
    Arg<"const char*", "code">,
    Arg<"unsigned", "complete_line", "1U">,
    Arg<"unsigned", "complete_column", "1U">
  ];
  let Class = Generation;
}

def DetectResourceDir : CppInterOpAPI {
  let Doc = [{Uses the underlying clang compiler to detect the resource directory.
In essence it asks clang to print its resource-dir and returns the path.
\param[in] ClangBinaryName The name or full path of the compiler to ask.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if ClangBinaryName is null or empty">,
    Returns<SystemError, "if the compiler does not print one directory or it "
                         "is not the resource directory of this Clang version">];
  let ReturnType = "Result<std::string, Error>";
  let NoCWrapper = true;
  let Args = [Arg<"const char*", "ClangBinaryName", "\"clang\"">];
  let Class = Generation;
}

def DetectSystemCompilerIncludePaths : CppInterOpAPI {
  let Doc = [{Asks the system compiler for its default include paths.
\param[out] Paths The list of include paths (appended).
\param[in] CompilerName The name or full path of the compiler binary.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if CompilerName is null or empty; "
                        "Unsupported on Windows, which has no POSIX shell to "
                        "run the compiler with, and under Emscripten, which "
                        "runs no process">,
    Returns<SystemError, "if the compiler reports no include paths">];
  let ReturnType = "Result<void, Error>";
  let NoCWrapper = true;
  let Args = [
    OutArg<"std::vector<std::string>&", "Paths">,
    Arg<"const char*", "CompilerName", "\"c++\"">
  ];
  let Class = Generation;
}

def EndStdStreamCapture : CppInterOpAPI {
  let Doc = "Ends recording the standard stream and returns the result as a string.";
  let ReturnType = "std::string";
  let Class = Generation;
  let ErrorCase = false;
}

def ExistsFunctionTemplate : CppInterOpAPI {
  let Doc = [{This function performs a lookup to check if there is a
templated function of that type within the parent scope. A parent that is a
typedef of a class looks in the class; one that is not a scope has none.}];
  let ReturnType = "bool";
  let Args = [
    Arg<"const std::string&", "name">,
    Arg<"ConstDeclRef", "parent", "nullptr">
  ];
  let Class = Reflection;
}

def GetClassTemplateArgs : CppInterOpAPI {
  let Doc = [{Sets the class template arguments of \c templ_instance.
\param[in] templ_instance Pointer to the template instance.
\param[out] args Vector of instantiation arguments.}];
  let ReturnType = "void";
  let Args = [
    Arg<"ConstDeclRef", "templ_instance">,
    OutArg<"std::vector<TemplateArgInfo>&", "args">
  ];
  let Class = Reflection;
}

def GetClassTemplateInstantiationArgs : CppInterOpAPI {
  let Doc = [{Sets the class template instantiation arguments of \c templ_instance.
\param[in] templ_instance Pointer to the template instance.
\param[out] args Vector of instantiation arguments.}];
  // FIXME: Needs a dedicated array type — TemplateArgInfo is not pointer-sized.
  let NoCWrapper = true;
  let ReturnType = "void";
  let Args = [
    Arg<"ConstDeclRef", "templ_instance">,
    OutArg<"std::vector<TemplateArgInfo>&", "args">
  ];
  let Class = Reflection;
}

def GetClassTemplatedMethods : CppInterOpAPI {
  let Doc = [{Sets a list of all the Templated Methods that are in the Class
that is supplied as a parameter.}];
  // Hand-written C wrapper: bool return dropped, caller checks arr.size.
  let NoCWrapper = true;
  let ReturnType = "bool";
  let Args = [
    Arg<"const std::string&", "name">,
    Arg<"ConstDeclRef", "parent">,
    OutArg<"std::vector<FuncRef>&", "funcs">
  ];
  let Class = ASTMutation;
}

def GetDefaultConstructor : CppInterOpAPI {
  let Doc = [{\returns the default constructor of a class, also a deleted one
(see IsFunctionDeleted), null if it has none or Clang finds none (such as of
two ambiguous ones).}];
  let Errors = [
    Returns<UsageError, "Incomplete for a class without a definition; "
                        "InvalidArgument if DRef is not a class, its "
                        "definition is invalid, or it is in a dependent "
                        "context (a class template's pattern, a member of "
                        "one, or a partial specialization), whose members "
                        "depend on template parameters">,
    Returns<InstantiationError, "of a class template specialization that does "
                                "not instantiate">,
    Returns<CompileError, "of what Clang reports while it declares an implicit "
                          "one">,
    Returns<SystemError, "for a failure that has no kind of its own">];
  let ReturnType = "Result<FuncRef, Error>";
  let NoCWrapper = true;
  let Args = [Arg<"DeclRef", "DRef">];
  let Class = ASTMutation;
}

def GetEnumConstantDatamembers : CppInterOpAPI {
  let Doc = [{Gets all enum constant data members of a class.
\param[in] scope Class to query.
\param[out] datamembers Vector of enum constant members.
\param[in] include_enum_class Whether to include enum class members.}];
  let ReturnType = "void";
  let Args = [
    Arg<"ConstDeclRef", "DRef">,
    OutArg<"std::vector<DeclRef>&", "datamembers">,
    Arg<"bool", "include_enum_class", "true">
  ];
  let Class = ASTMutation;
}

def GetEnums : CppInterOpAPI {
  let Doc = "Extracts enum declarations from a specified scope and stores them in a vector.";
  let ReturnType = "void";
  let Args = [
    Arg<"ConstDeclRef", "DRef">,
    OutArg<"std::vector<std::string>&", "Result">
  ];
  let Class = Reflection;
}

def GetFunctionArgDefault : CppInterOpAPI {
  let Doc = "\\returns the default argument value as string.";
  let ReturnType = "std::string";
  let Args = [
    Arg<"ConstFuncRef", "func">,
    Arg<"size_t", "param_index">
  ];
  let Class = Reflection;
}

def GetFunctionRequiredArgs : CppInterOpAPI {
  let Doc = "Gets the number of Required Arguments for the provided function.";
  let ReturnType = "size_t";
  let Args = [Arg<"ConstFuncRef", "func">];
  let Class = Reflection;
}

def GetFunctionReturnType : CppInterOpAPI {
  let Doc = [{Gets the return type of the provided function or function
template. An \c auto return type of an instantiation is deduced by
instantiating the body of the function; it stays an undeduced \c auto if the
constraints are not satisfied or the template has no body.}];
  let Errors = [
    Returns<InstantiationError, "of a body that does not instantiate, whose "
                                "return type stays undeduced">,
    Returns<UsageError, "InvalidArgument for a handle that is not a function">,
    Returns<CompileError, "of constraints that do not compile">,
    Returns<SystemError, "for a failure that has no kind of its own">];
  let ReturnType = "Result<TypeRef, Error>";
  let NoCWrapper = true;
  let Args = [Arg<"ConstFuncRef", "func">];
  let Class = ASTMutation;
}

def IsAllocator : CppInterOpAPI {
  let Doc = "Checks if the provided function is an allocator function";
  let ReturnType = "AllocType";
  let Args = [
    Arg<"ConstFuncRef", "func">
  ];
  let Class = Reflection;
}

def IsDeallocator : CppInterOpAPI {
  let Doc = [{Records the memory deallocation behaviour of each parameter of
  the given function, as declared by its attributes. Appends one entry per
  parameter to VPP, preceded by one entry for the object parameter if the
  function has an implicit this; whatever VPP already holds is left
  untouched. A parameter labelled cppDeallocNone is reported as None, while
  one carrying no deallocation attribute is reported as Opaque. Labelling
  the object parameter is not supported and is ignored. Returns false if
  func is not a function, in which case VPP is not modified.}];
  let ReturnType = "bool";
  let Args = [
    Arg<"ConstFuncRef", "func">,
    OutArg<"std::vector<DeallocType>&", "VPP">
  ];
  let Class = Reflection;
}

def GetFunctionSignature : CppInterOpAPI {
  let Doc = [{\\returns a stringified version of a given function signature in the
form: void N::f(int i, double d, long l = 0, char ch = 'a').}];
  let ReturnType = "std::string";
  let Args = [Arg<"ConstFuncRef", "func">];
  let Class = Reflection;
}

def GetFunctionTemplatedDecls : CppInterOpAPI {
  let Doc = [{Template function pointer list to add proxies for
un-instantiated/non-overloaded templated methods.}];
  let ReturnType = "void";
  let Args = [
    Arg<"ConstDeclRef", "DRef">,
    OutArg<"std::vector<FuncRef>&", "methods">
  ];
  let Class = ASTMutation;
}

def GetFunctionsUsingName : CppInterOpAPI {
  let Doc = [{Looks up all the functions that have the name that is
passed as a parameter in this function.}];
  let ReturnType = "std::vector<FuncRef>";
  let Args = [
    Arg<"ConstDeclRef", "DRef">,
    Arg<"const std::string&", "name">
  ];
  let Class = Reflection;
}

def GetIncludePaths : CppInterOpAPI {
  let Doc = [{\\param[out] IncludePaths The list of include paths.
\\param[in] withSystem Include system paths.
\\param[in] withFlags Include flag-based paths.}];
  let ReturnType = "void";
  let Args = [
    OutArg<"std::vector<std::string>&", "IncludePaths">,
    Arg<"bool", "withSystem", "false">,
    Arg<"bool", "withFlags", "false">
  ];
  let Class = Reflection;
  let ErrorCase = false;
}

def GetIntegerTypeFromEnumScope : CppInterOpAPI {
  let Doc = [{For the given "class", get the integer type that the enum
represents, so that you can store it properly in a box.}];
  let ReturnType = "TypeRef";
  let Args = [Arg<"ConstDeclRef", "DRef">];
  let Class = Reflection;
}

def GetIntegerTypeFromEnumType : CppInterOpAPI {
  let Doc = [{For the given "type", this function gets the integer type that
the enum represents.}];
  let ReturnType = "TypeRef";
  let Args = [Arg<"ConstTypeRef", "DRef">];
  let Class = Reflection;
}

def GetOperatorArity : CppInterOpAPI {
  let Doc = "\\returns arity of the operator or kNone.";
  let ReturnType = "OperatorArity";
  let Args = [Arg<"ConstFuncRef", "op">];
  let Class = Reflection;
}

def GetOperatorFromSpelling : CppInterOpAPI {
  let Doc = "\\returns operator representing the string.";
  let ReturnType = "Operator";
  let Args = [Arg<"const std::string&", "op">];
  let Class = Reflection;
}

def GetQualifiedCompleteName : CppInterOpAPI {
  let Doc = [{This is similar to GetQualifiedName() function, but besides
the "qualified" name, it also gets the template arguments.}];
  let ReturnType = "std::string";
  let Args = [Arg<"ConstDeclRef", "DRef">];
  let Class = Reflection;
}

def GetScopeFromCompleteName : CppInterOpAPI {
  let Doc = [{Gets the scope that a qualified name such as \c A::B::C
names, as GetScope of each part in the scope that the part before it names.
A leading \c :: names the global scope, as do \c :: and an empty name
alone.}];
  let Errors = [
    Returns<LookupError, "as GetScope for the first part of name that it does "
                         "not give; NotFound for a part after the first that "
                         "is empty">,
    Returns<UsageError, "as GetScope">];
  let ReturnType = "Result<DeclRef>";
  let NoCWrapper = true;
  let Args = [Arg<"const std::string&", "name">];
  let Class = Lookup;
}

def GetSpellingFromOperator : CppInterOpAPI {
  let Doc = "\\returns string representation of the operator.";
  let ReturnType = "std::string";
  let Args = [Arg<"Operator", "op">];
  let Class = Reflection;
  let ErrorCase = false;
}

def GetVersion : CppInterOpAPI {
  let Doc = "\\returns the version string information of the library.";
  let ReturnType = "std::string";
  let Class = Reflection;
  let ErrorCase = false;
}

def GetBuildInfo : CppInterOpAPI {
  let Doc = [{\returns a multi-line snapshot of the CppInterOp configure-
time build context (build type, compiler, LLVM version, target, the
filtered cmake cache flags). Embedded in trace reproducers and bug
reports so a reviewer can compare their build to the reporter's.}];

  let ReturnType = "std::string";
  let Class = Reflection;
  let ErrorCase = false;
}

def HasDefaultConstructor : CppInterOpAPI {
  let Doc = "\\returns if a class has a default constructor.";
  let ReturnType = "bool";
  let Args = [Arg<"ConstDeclRef", "DRef">];
  let Class = Reflection;
}

def InsertOrReplaceJitSymbol : CppInterOpAPI {
  let Doc = [{Replaces the address of a symbol of the process or of a loaded
library that the JIT can already resolve with \c address. A null
address removes nothing: the symbol is defined with it among the symbols of the
process, which fails where it is defined there already. For a symbol that code
which the JIT compiled defines, that succeeds and changes nothing that the code
sees.}];
  let Errors = [
    Returns<LinkError, "Undefined if there is no such symbol to replace, "
            "also, with a non-null address, for a symbol that code which the "
            "JIT compiled defines; "
            "Duplicate if, with a null address, it is defined among the "
            "symbols of the process already">,
    Returns<UsageError, "InvalidArgument if the name is null; Unsupported on "
            "Emscripten, whose Wasm executor has no LLJIT to define it in">,
    Returns<SystemError, "if the JIT does not take it">];
  let ReturnType = "Result<void, Error>";
  let NoCWrapper = true;
  let Args = [
    Arg<"const char*", "linker_mangled_name">,
    Arg<"uint64_t", "address">
  ];
  let Class = Generation;
}

def InstantiateTemplateFunctionFromString : CppInterOpAPI {
  let Doc = [{Instantiates a function template from a given string representation.
This function parses and instantiates a template function.
\returns the function.}];
  let Errors = [
    Returns<CompileError, "of the code">,
    Returns<LinkError, "of running it, not with cling">,
    Returns<SystemError, "of running it, or of the code when a host replaced "
            "the diagnostic consumer">,
    Returns<UsageError, "InvalidArgument if it is null or does not name a "
            "function">];
  let ReturnType = "Result<FuncRef, Error>";
  let NoCWrapper = true;
  let Args = [Arg<"const char*", "function_template">];
  let Class = Generation;
}

def IsTemplateParmType : CppInterOpAPI {
  let Doc = "Checks if the given type is a template parameter type.";
  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def IsPackExpansionType : CppInterOpAPI {
  let Doc = "Checks if the given type is a pack expansion type (e.g. `Ts...`).";
  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">
  ];
  let Class = Reflection;
}

def IsFunction : CppInterOpAPI {
  let Doc = "Checks if the scope is a function.";
  let ReturnType = "bool";
  let Args = [Arg<"ConstDeclRef", "DRef">];
  let Class = Reflection;
}

def HasAttribute : CppInterOpAPI {
  let Doc = [{Checks if the declaration carries every attribute in kind.
kind can be an ORed value of enum AttrKind, bits no attribute stands for are
ignored. AttrKind::Any checks that the declaration has an attribute of any
kind, AttrKind::None that it has none.}];

  let ReturnType = "bool";
  let Args = [
    Arg<"ConstDeclRef", "DRef">,
    Arg<"AttrKind", "kind">
  ];
  let Class = Reflection;
}

def IsFunctionPointerType : CppInterOpAPI {
  let Doc = "Checks if the type is a function pointer.";
  let ReturnType = "bool";
  let Args = [Arg<"ConstTypeRef", "TyRef">];
  let Class = Reflection;
}

def IsMethod : CppInterOpAPI {
  let Doc = "Checks if the provided parameter is a method.";
  let ReturnType = "bool";
  let Args = [Arg<"ConstFuncRef", "method">];
  let Class = Reflection;
}

def IsOperator : CppInterOpAPI {
  let Doc = [{Checks if the provided function (or function template) is an
overloaded operator.}];
  let ReturnType = "bool";
  let Args = [Arg<"ConstFuncRef", "func">];
  let Class = Reflection;
}

def IsConversionOperator : CppInterOpAPI {
  let Doc = [{Checks if the provided function (or function template) is a
conversion operator, e.g. `operator int()`.}];
  let ReturnType = "bool";
  let Args = [Arg<"ConstFuncRef", "func">];
  let Class = Reflection;
}

def IsPODType : CppInterOpAPI {
  let Doc = "Checks if the provided parameter is a Plain Old Data Type (POD).";
  let ReturnType = "bool";
  let Args = [Arg<"ConstTypeRef", "TyRef">];
  let Class = Reflection;
}

def IsSmartPtrType : CppInterOpAPI {
  let Doc = [{We assume that smart pointer types define both operator* and
operator->.}];
  let ReturnType = "bool";
  let Args = [Arg<"ConstTypeRef", "TyRef">];
  let Class = Reflection;
}

def IsTemplateSpecialization : CppInterOpAPI {
  let Doc = "Checks if it is a class template specialization class.";
  let ReturnType = "bool";
  let Args = [Arg<"ConstDeclRef", "DRef">];
  let Class = Reflection;
}

def IsTypeDerivedFrom : CppInterOpAPI {
  let Doc = [{Checks if a C++ type derives from another. A class is completed
first, as by GetOrForceDefinition: a specialization, or a member class of
one, is instantiated. A base that is not a class is no base.}];
  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "derived">,
    Arg<"ConstTypeRef", "base">
  ];
  let Class = Reflection;
}

def LookupConstructors : CppInterOpAPI {
  let Doc = [{Sets a list of all the constructor for a scope/class that is
supplied as a parameter.}];
  let ReturnType = "void";
  let Args = [
    Arg<"const std::string&", "name">,
    Arg<"ConstDeclRef", "parent">,
    OutArg<"std::vector<FuncRef>&", "funcs">
  ];
  let Class = ASTMutation;
}

def LookupLibrary : CppInterOpAPI {
  let Doc = [{Looks up the library on the search paths.
\returns the path to the library.}];
  let Errors = [
    Returns<LookupError, "NotFound">,
    Returns<UsageError, "InvalidArgument for a null name">];
  let ReturnType = "Result<std::string>";
  let NoCWrapper = true;
  let Args = [Arg<"const char*", "lib_name">];
  let Class = Lookup;
}

def MakeFunctionCallable_interp : CppInterOpAPI {
  let CppName = "MakeFunctionCallable";
  let Doc = [{Creates a trampoline function using a specific interpreter and returns
a uniform interface to call it from compiled code. Fails as
MakeFunctionCallable(func) does.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if I or func is null or func is "
                        "not a function (also the function of a template); "
                        "Deleted for a deleted function; Incomplete for an "
                        "instantiation whose template has no body; "
                        "Unsupported for a late-parsed template or a kind "
                        "of declaration it does not handle, such as a "
                        "function declared in the body of a template">,
    Returns<InstantiationError, "of a template that does not instantiate">,
    Returns<CompileError, "that kept the wrapper from being made">,
    Returns<LinkError, "that kept the wrapper from being made">,
    Returns<SystemError, "for a failure that the compiler does not describe">];
  // JitCall is a C++ class; no mechanical C mapping.
  let NoCWrapper = true;
  let ReturnType = "Result<JitCall, Error>";
  let Args = [
    Arg<"InterpRef", "I">,
    Arg<"ConstFuncRef", "func">
  ];
  let Hot = true;
  let Watch = ["Cpp::(anonymous namespace)::make_wrapper"];
  let Class = Generation;
}

def SearchLibrariesForSymbol : CppInterOpAPI {
  let Doc = [{Scans all libraries on the library search path for a given
potentially mangled symbol name.}];
  let Errors = [
    Returns<LookupError, "NotFound">,
    Returns<UsageError, "InvalidArgument for a null mangled_name">];
  let ReturnType = "Result<std::string>";
  let NoCWrapper = true;
  let Args = [
    Arg<"const char*", "mangled_name">,
    Arg<"bool", "search_system", "true">
  ];
  let Class = Lookup;
}

def Undo : CppInterOpAPI {
  let Doc = [{Reverts the last N operations performed by the interpreter.
\param[in] N The number of operations to undo. Defaults to 1.}];
  let Errors = [
    Returns<SystemError, "with what the interpreter reports, such as that "
                         "there are not that many inputs, which the Cling "
                         "backend does not report">];
  let ReturnType = "Result<void, Error>";
  let NoCWrapper = true;
  let Args = [Arg<"unsigned", "N", "1">];
  let Class = Generation;
}

def UnloadLibrary : CppInterOpAPI {
  let Doc = [{Finds \c lib_stem considering the list of search paths and unloads it
by calling dlclose.}];
  let Errors = [
    Returns<LookupError, "NotFound if it is not loaded">,
    Returns<UsageError, "InvalidArgument for a null name">];
  let ReturnType = "Result<void>";
  let NoCWrapper = true;
  let Args = [Arg<"const char*", "lib_stem">];
  let Class = Generation;
}

def UseExternalInterpreter : CppInterOpAPI {
  let Doc = [{Sets the Interpreter instance with an external interpreter,
meant to be called before any other API calls. \c I is the interpreter the
caller created: a \c clang::Interpreter* with clang-repl, a
\c cling::Interpreter* with cling. The caller keeps owning it and must keep
it alive while it is registered. While registered, \c I's diagnostics pass
through CppInterOp's consumer first. Call DeleteInterpreter before destroying
\c I; it gives \c I's DiagnosticsEngine back the consumer it had, and leaves
\c I alive. With clang-repl, CppInterOp registers its own handle that
borrows \c I: ActivateInterpreter and DeleteInterpreter take either, every
other API only the handle that GetInterpreter() returns. It runs in-process,
without the setup that CreateInterpreter adds (among others output
redirection, out-of-process execution, device compilation and the runtime
declarations).}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if I is null or there is already an "
                        "interpreter">];
  let ReturnType = "Result<void>";
  let NoCWrapper = true;
  let Args = [Arg<"InterpRef", "I">];
  let Class = Generation;
}

def MakeFunctionCallable : CppInterOpAPI {
  let Doc = [{Creates a trampoline function by using the interpreter and returns a
uniform interface to call it from compiled code. The body of an implicit
instantiation is instantiated first. Until an Undo, the same function gives
the same JitCall.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if func is null or not a function "
                        "(also the function of a template); Deleted for a "
                        "deleted function; Incomplete for an instantiation "
                        "whose template has no body; Unsupported for a "
                        "late-parsed template or a kind of declaration it "
                        "does not handle, such as a function declared in the "
                        "body of a template">,
    Returns<InstantiationError, "of a template that does not instantiate">,
    Returns<CompileError, "that kept the wrapper from being made">,
    Returns<LinkError, "that kept the wrapper from being made">,
    Returns<SystemError, "for a failure that the compiler does not describe">];
  // JitCall is a C++ class; no mechanical C mapping.
  let NoCWrapper = true;
  let ReturnType = "Result<JitCall, Error>";
  let Args = [Arg<"ConstFuncRef", "func">];
  let Hot = true;
  let Class = Generation;
}

// --- Runtime vtable overlay: replace virtual slots on a live object ---

def MakeVTableOverlay : CppInterOpAPI {
  let Doc = [{Copy the vtable of \c inst, replace the slots of the listed
virtual \c methods with the given function pointers, and install the copy on
\c inst. The returned overlay owns the copy and remembers the original vptr;
DestroyVTableOverlay undoes the install. All non-overlaid slots and the
ABI prefix (offset-to-top + type_info on Itanium) are preserved, so the
destructor, RTTI and unrelated virtuals keep dispatching normally. Slot
indices and the vtable size are derived from \c base via Clang's
VTableContext, so the caller works in reflected methods, not ABI-specific
indices, and the result is correct for both Itanium and Microsoft ABIs.

The install is per-instance: \c inst's vptr is the only pointer rewritten,
so other live or future instances of the same type continue to use the
class's original vtable. The rewrite covers only the primary vptr (offset
0 of \c inst); a class with more than one vptr, also through the bases of
a base, or with any virtual base would have additional vptrs / vbase-offset
entries the overlay does not touch and is rejected outright -- see Errors.
\param[in] inst Object whose vptr is read and replaced.
\param[in] base Polymorphic class supplying \c inst's vtable layout.
\param[in] methods Virtual methods of \c base whose slots are replaced.
\param[in] overlay_fns Function pointers to install at those slots.
\param[in] n_overlays Length of \c methods and \c overlay_fns.
\param[in] n_extra_prefix_slots Optional \c void* slots prepended *before* the
           ABI prefix in the owned block, initialized to nullptr. Bindings use
           them to stash per-instance data adjacent to the vtable -- a thunk
           reads its slot via \c VTableOverlayExtraSlot(self, i) with a single
           fixed-offset load, avoiding a runtime registry lookup.
\param[in] on_destroy Optional callback invoked on the operator-delete path
           (D0 on Itanium, the single deleting dtor on MSVC). Bindings use
           it to release per-instance state tied to the object's lifetime
           (Python handles, closures). Ordering is callback first, then the
           original deleting destructor; the callback runs while \c inst is
           still alive and may inspect its state. After the original dtor
           returns, the object's memory has been freed -- the callback
           cannot defer the read. The callback receives \c inst and
           \c cleanup_data verbatim, runs inside a C++ destructor, and must
           not throw -- an escaping exception is undefined behavior. The
           callback also must not destroy this overlay (the original dtor
           still has to run after it returns). Stack-only destruction (D1)
           does not trigger the callback. Pass nullptr to skip the dtor
           hook entirely (zero per-call overhead, slot not patched). A
           non-null \c on_destroy needs \c base's vtable to start with
           its virtual destructor: the first virtual function declared in
           the root of its primary-base chain.
\param[in] cleanup_data Opaque pointer passed back to \c on_destroy.}];
  let Errors = [
    Returns<UsageError, "InvalidArgument if inst is null, methods or "
                        "overlay_fns is null while n_overlays is not 0, any "
                        "method is null, not virtual, a destructor, or not a "
                        "method of base or of a base that shares its vptr, "
                        "any of overlay_fns is null, or base is null or not "
                        "a polymorphic class; Incomplete if base has no "
                        "definition; Unsupported if base has more than one "
                        "vptr, also through the bases of a base, or any "
                        "virtual base, if on_destroy is not null and base's "
                        "vtable does not start with its virtual destructor, "
                        "if base's vtable has fewer slots than a virtual "
                        "destructor takes, also without on_destroy, as (on "
                        "Itanium) with one virtual function and a destructor "
                        "that is not virtual, which is untried, or if a "
                        "method is a covariant override with a slot of its "
                        "own, or a method whose final overrider in base is "
                        "one, as calls reach both slots, one of them through "
                        "a thunk">];
  let NoCWrapper = true;
  let ReturnType = "Result<VTableOverlay*>";
  let Args = [
    Arg<"void*", "inst">,
    Arg<"ConstDeclRef", "base">,
    Arg<"const ConstFuncRef*", "methods">,
    Arg<"void* const*", "overlay_fns">,
    Arg<"std::size_t", "n_overlays">,
    Arg<"std::size_t", "n_extra_prefix_slots", "0">,
    Arg<"VTableOverlayDtorHook", "on_destroy", "nullptr">,
    Arg<"void*", "cleanup_data", "nullptr">
  ];
  let Class = Generation;
}

def DestroyVTableOverlay : CppInterOpAPI {
  let Doc = [{Restore the original vptr on the overlaid instance and free the
overlay. Null-safe.}];
  let NoCWrapper = true;
  let ReturnType = "void";
  let Args = [Arg<"VTableOverlay*", "overlay">];
  let Class = Generation;
}

def IsIntegerType : CppInterOpAPI {
  let Doc = [{Checks if type has an integer representation.
If \p s is non-null, it is set to the signedness of the type.}];
  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "TyRef">,
    Arg<"Signedness*", "s", "nullptr">
  ];
  let Class = Reflection;
}

def IsFloatingType : CppInterOpAPI {
  let Doc = "Checks if type has a floating representation.";
  let ReturnType = "bool";
  let Args = [Arg<"ConstTypeRef", "TyRef">];
  let Class = Reflection;
}

def IsSameType : CppInterOpAPI {
  let Doc = [{Checks if two types are the equivalent,
i.e. have the same canonical type.}];
  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "type_a">,
    Arg<"ConstTypeRef", "type_b">
  ];
  let Class = Reflection;
}

def IsFunctionConversion : CppInterOpAPI {
  let Doc = [{Checks if \c from converts to \c to by a function pointer
conversion, which drops `noexcept` or `noreturn` ([conv.fctptr]). Both are
function types, or pointers or member pointers to function types.
\returns false if the two types are the same.}];
  let ReturnType = "bool";
  let Args = [
    Arg<"ConstTypeRef", "from">,
    Arg<"ConstTypeRef", "to">
  ];
  let Class = Reflection;
}

def IsVoidPointerType : CppInterOpAPI {
  let Doc = "Checks if type is a void pointer.";
  let ReturnType = "bool";
  let Args = [Arg<"ConstTypeRef", "TyRef">];
  let Class = Reflection;
}

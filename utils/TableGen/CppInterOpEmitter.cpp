//===- CppInterOpEmitter.cpp - Emit X-macro .inc from .td records ---------===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// Emits a single CppInterOpAPI.inc file. Each API function becomes one
// CPPINTEROP_API_FUNC invocation that consumers expand with their own macro
// definition.
//
//   CPPINTEROP_API_FUNC(DispatchName, CppName, ReturnType,
//                       DeclArgs, CallArgs, RawArgTypes, Defaults)
//
// where:
//   DispatchName  — name in the dispatch table (unique, even for overloads)
//   CppName       — name in Cpp:: namespace (may be shared by overloads)
//   ReturnType    — C++ return type string
//   DeclArgs      — "(Type1 name1, Type2 name2, ...)" with defaults
//   CallArgs      — "(name1, name2, ...)" for forwarding
//   RawArgTypes   — "(Type1, Type2, ...)" for function pointer declarations
//
//===----------------------------------------------------------------------===//

#include "CppInterOpEmitter.h"

#include "llvm/ADT/STLExtras.h"
#include "llvm/ADT/SmallString.h"
#include "llvm/ADT/SmallVector.h"
#include "llvm/ADT/StringExtras.h"
#include "llvm/ADT/StringMap.h"
#include "llvm/ADT/StringRef.h"
#include "llvm/ADT/Twine.h"
#include "llvm/Support/Format.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/TableGen/Error.h"
#include "llvm/TableGen/Record.h"

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

using namespace llvm;

namespace {

struct ArgInfo {
  StringRef Type;
  StringRef Name;
  StringRef Default;
  bool IsOut = false;
};

/// That a function may return an error of a kind, and when.
struct ErrorUse {
  StringRef Kind; ///< the C++ name in Cpp::, also the def name
  int64_t Number; ///< its place in Cpp::Errors::Kinds
  StringRef When;
};

struct APIRecord {
  StringRef Name;
  StringRef CppName;
  StringRef DispatchName;
  StringRef ReturnType;
  StringRef Doc;
  StringRef Deprecated;
  bool NoCWrapper = false;
  /// ReturnType is a Result<T> or a Result<T, Error>.
  bool ReturnsResult = false;
  /// ReturnType is a Result<T, Error>, which may hold a SystemError.
  bool ReturnsError = false;
  std::vector<ArgInfo> Args;
  std::vector<ErrorUse> Errors;
};

/// C type mapping entry, read from CTypeMap records in the .td file.
struct CTypeMapEntry {
  std::string CType;
  std::string ArgConversion;  // "$name" placeholder for the arg name
  std::string RetConversion;  // "$result" placeholder for the return expr
  std::string CollectionKind; // "return", "outparam", "inparam", or ""
  std::string ElementCType;   // C element type for collections
};
} // end anonymous namespace

/// The kinds, in the order of their numbers, which are 1..n: a Number is the
/// place of the kind in Cpp::Errors::Kinds, which Error::numberOf() gives, and
/// fits the masks of CPPINTEROP_API_ERRORS.
static std::vector<const Record*> kindsByNumber(const RecordKeeper& Records) {
  auto Kinds = Records.getAllDerivedDefinitions("ErrorKind");
  std::vector<const Record*> Sorted(Kinds.begin(), Kinds.end());
  llvm::sort(Sorted, [](const Record* A, const Record* B) {
    return A->getValueAsInt("Number") < B->getValueAsInt("Number");
  });
  for (size_t I = 0; I < Sorted.size(); ++I) {
    const int64_t N = Sorted[I]->getValueAsInt("Number");
    if (N < 1 || N > 63)
      PrintFatalError(Sorted[I]->getLoc(),
                      "the Number of an ErrorKind is 1-63");
    if (I && Sorted[I - 1]->getValueAsInt("Number") == N)
      PrintFatalError(Sorted[I]->getLoc(),
                      "two ErrorKinds have Number " + Twine(N));
    if (N != static_cast<int64_t>(I) + 1)
      PrintFatalError(Sorted[I]->getLoc(),
                      "the Numbers of the ErrorKinds are 1..n, without gaps");
  }
  return Sorted;
}

/// The second template argument of the Result<...> \p ReturnType, at the top
/// level of the angle brackets, as Error in Result<T, Error>; empty if there
/// is none.
static StringRef resultErrorArg(StringRef ReturnType) {
  if (!ReturnType.consume_front("Result<") || !ReturnType.consume_back(">"))
    return {};
  int Depth = 0;
  for (size_t I = 0; I < ReturnType.size(); ++I) {
    const char C = ReturnType[I];
    if (C == '<' || C == '(')
      ++Depth;
    else if (C == '>' || C == ')')
      --Depth;
    else if (C == ',' && Depth == 0)
      return ReturnType.drop_front(I + 1).trim();
  }
  return {};
}

/// Whether every '>' of \p Type closes a '<' before it, and every '<' is
/// closed.
static bool hasBalancedAngles(StringRef Type) {
  unsigned Depth = 0;
  for (char C : Type) {
    if (C == '<')
      ++Depth;
    else if (C == '>' && !Depth--)
      return false;
  }
  return !Depth;
}

namespace {
std::vector<APIRecord> collectAPIs(const RecordKeeper& Records) {
  (void)kindsByNumber(Records); // checks the numbers
  std::vector<APIRecord> APIs;
  for (const auto* Rec : Records.getAllDerivedDefinitions("CppInterOpAPI")) {
    APIRecord R;
    R.Name = Rec->getName();
    R.CppName = Rec->getValueAsString("CppName");
    R.DispatchName = Rec->getValueAsString("DispatchName");
    R.ReturnType = Rec->getValueAsString("ReturnType");
    R.Doc = Rec->getValueAsString("Doc");
    R.Deprecated = Rec->getValueAsString("Deprecated");
    R.NoCWrapper = Rec->getValueAsBit("NoCWrapper");
    for (const auto* ArgRec : Rec->getValueAsListOfDefs("Args")) {
      ArgInfo A;
      A.Type = ArgRec->getValueAsString("Type");
      A.Name = ArgRec->getValueAsString("Name");
      A.Default = ArgRec->getValueAsString("Default");
      A.IsOut = ArgRec->getValueAsBit("IsOut");
      R.Args.push_back(A);
    }
    for (const auto* Use : Rec->getValueAsListOfDefs("Errors")) {
      const Record* Kind = Use->getValueAsDef("Kind");
      for (const auto& E : R.Errors)
        if (E.Kind == Kind->getName())
          PrintFatalError(Rec->getLoc(),
                          R.CppName + " lists " + Kind->getName() + " twice");
      R.Errors.push_back({Kind->getName(), Kind->getValueAsInt("Number"),
                          Use->getValueAsString("When")});
    }
    // A function that returns a Result says what it may return, so that the
    // docs and the check of checking builds cannot miss it.
    R.ReturnsResult =
        R.ReturnType.starts_with("Result<") && R.ReturnType.ends_with(">");
    const StringRef ErrorArg = resultErrorArg(R.ReturnType);
    if ((!R.ReturnsResult && R.ReturnType.contains("Result<")) ||
        ErrorArg.ends_with("::Error"))
      PrintFatalError(Rec->getLoc(),
                      R.CppName + ": spell the ReturnType Result<...>, "
                                  "unqualified, as the emitter reads it");
    R.ReturnsError = ErrorArg == "Error";
    if (R.ReturnsResult && R.Errors.empty())
      PrintFatalError(Rec->getLoc(),
                      R.CppName + " returns a Result: list its Errors");
    if (!R.ReturnsResult && !R.Errors.empty())
      PrintFatalError(Rec->getLoc(), R.CppName +
                                         " lists Errors but does not return a "
                                         "Result");
    // A function that returns a Result can fail: a region of its tests
    // measures a failing call (benchmarks/README.md).
    if (R.ReturnsResult && !Rec->getValueAsBit("ErrorCase"))
      PrintFatalError(Rec->getLoc(), R.CppName +
                                         " returns a Result: measure an error "
                                         "case; drop its ErrorCase = false");
    if (R.ReturnsResult && !hasBalancedAngles(R.ReturnType))
      PrintFatalError(Rec->getLoc(),
                      R.CppName + " returns a type whose <> do not match");
    // A Result<T, Error> may hold a SystemError, for what has no kind of its
    // own; a Result<T> holds only reasons, and a SystemError is not one.
    const bool ListsSystemError = llvm::any_of(
        R.Errors, [](const ErrorUse& E) { return E.Kind == "SystemError"; });
    if (R.ReturnsError && !ListsSystemError)
      PrintFatalError(Rec->getLoc(), R.CppName +
                                         " returns a Result<T, Error>: list "
                                         "SystemError in its Errors");
    if (R.ReturnsResult && !R.ReturnsError && ListsSystemError)
      PrintFatalError(Rec->getLoc(), R.CppName +
                                         " returns a Result<T>, which holds "
                                         "no SystemError");
    // A Result has no C type until the C layer returns errors: no C wrapper
    // can return it, by construction rather than by a warning.
    if (R.ReturnsResult && !R.NoCWrapper)
      PrintFatalError(Rec->getLoc(),
                      R.CppName + " returns a Result: set NoCWrapper = true");
    APIs.push_back(std::move(R));
  }
  return APIs;
}

/// Build the C++ → C type map from CTypeMap records in the .td file.
StringMap<CTypeMapEntry> collectCTypeMaps(const RecordKeeper& Records) {
  StringMap<CTypeMapEntry> Map;
  for (const auto* Rec : Records.getAllDerivedDefinitions("CTypeMap")) {
    CTypeMapEntry E;
    StringRef TypeRef = Rec->getValueAsString("TypeRef");
    E.CType = Rec->getValueAsString("CType").str();
    E.ArgConversion = Rec->getValueAsString("ArgConversion").str();
    E.RetConversion = Rec->getValueAsString("RetConversion").str();
    E.CollectionKind = Rec->getValueAsString("CollectionKind").str();
    E.ElementCType = Rec->getValueAsString("ElementCType").str();
    Map[TypeRef] = std::move(E);
  }
  return Map;
}

} // end anonymous namespace

void EmitCppInterOpAPI(const RecordKeeper& Records, raw_ostream& OS) {
  OS << "// Auto-generated by cppinterop-tblgen. Do not edit.\n";
  OS << "//\n";
  OS << "// CPPINTEROP_API_FUNC(DispatchName, CppName, ReturnType, DeclArgs,\n";
  OS << "//                     CallArgs, RawArgTypes)\n";
  OS << "// CPPINTEROP_API_OUT(CppName, OutMask)\n";
  OS << "//   OutMask: bit i set iff arg i is an OUT parameter (declared as\n";
  OS << "//   OutArg<...> in the .td). CPPINTEROP_API_OUT defaults to a\n";
  OS << "//   no-op so consumers that only care about the function shape can\n";
  OS << "//   ignore it.\n";
  OS << "// CPPINTEROP_API_ERRORS(CppName, KindMask)\n";
  OS << "//   KindMask: bit N set iff the function may return an error of "
        "the\n";
  OS << "//   kind numbered N in Cpp::Errors::Kinds. Defaults to a no-op.\n";
  OS << "// CPPINTEROP_API_COMMA\n";
  OS << "//   The comma of a return type such as Result<T, Error>, which "
        "would\n";
  OS << "//   split a macro argument: do not stringize ReturnType or pass it "
        "to\n";
  OS << "//   another macro.\n";
  OS << "\n";
  OS << "#ifndef CPPINTEROP_API_FUNC\n";
  OS << "#error \"Define CPPINTEROP_API_FUNC before including "
        "CppInterOpAPI.inc\"\n";
  OS << "#endif\n";
  OS << "#ifndef CPPINTEROP_API_OUT\n";
  OS << "#define CPPINTEROP_API_OUT(CppName, OutMask)\n";
  OS << "#define CPPINTEROP_API_OUT_DEFINED_LOCALLY\n";
  OS << "#endif\n";
  // CPPINTEROP_API_ERRORS(CppName, KindMask): bit N set iff the function may
  // return an error of the kind numbered N in Cpp::Errors::Kinds.
  OS << "#ifndef CPPINTEROP_API_ERRORS\n";
  OS << "#define CPPINTEROP_API_ERRORS(CppName, KindMask)\n";
  OS << "#define CPPINTEROP_API_ERRORS_DEFINED_LOCALLY\n";
  OS << "#endif\n\n";

  // A return type such as Result<T, Error> has a comma, which would split the
  // macro argument; CPPINTEROP_API_COMMA becomes the comma after the split. So
  // a consumer does not stringize ReturnType.
  OS << "#ifndef CPPINTEROP_API_COMMA\n";
  OS << "#define CPPINTEROP_API_COMMA ,\n";
  OS << "#define CPPINTEROP_API_COMMA_DEFINED_LOCALLY\n";
  OS << "#endif\n\n";

  for (const auto& R : collectAPIs(Records)) {
    std::string Ret = R.ReturnType.str();
    for (size_t Pos = Ret.find(','); Pos != std::string::npos;
         Pos = Ret.find(',', Pos))
      Ret.replace(Pos, 1, " CPPINTEROP_API_COMMA");
    OS << "CPPINTEROP_API_FUNC(" << R.DispatchName << ", " << R.CppName << ", "
       << Ret << ", ";

    // DeclArgs: (Type name = default, ...)
    OS << "(";
    for (size_t I = 0; I < R.Args.size(); ++I) {
      if (I)
        OS << ", ";
      OS << R.Args[I].Type << " " << R.Args[I].Name;
      if (!R.Args[I].Default.empty())
        OS << " = " << R.Args[I].Default;
    }
    OS << "), ";

    // CallArgs: (name, ...)
    OS << "(";
    for (size_t I = 0; I < R.Args.size(); ++I) {
      if (I)
        OS << ", ";
      OS << R.Args[I].Name;
    }
    OS << "), ";

    // RawArgTypes: (Type, ...)
    OS << "(";
    for (size_t I = 0; I < R.Args.size(); ++I) {
      if (I)
        OS << ", ";
      OS << R.Args[I].Type;
    }
    OS << "))\n";

    // OUT bitmask -- separate macro so dispatcher consumers can ignore it.
    uint64_t Mask = 0;
    for (size_t I = 0; I < R.Args.size() && I < 64; ++I)
      if (R.Args[I].IsOut)
        Mask |= (uint64_t{1} << I);
    OS << "CPPINTEROP_API_OUT(" << R.CppName << ", 0x"
       << format_hex_no_prefix(Mask, 1) << "ULL)\n";

    if (!R.Errors.empty()) {
      uint64_t Kinds = 0;
      for (const auto& E : R.Errors)
        Kinds |= uint64_t{1} << E.Number;
      OS << "CPPINTEROP_API_ERRORS(" << R.CppName << ", 0x"
         << format_hex_no_prefix(Kinds, 1) << "ULL)\n";
    }
  }

  OS << "\n#undef CPPINTEROP_API_FUNC\n";
  OS << "#ifdef CPPINTEROP_API_COMMA_DEFINED_LOCALLY\n";
  OS << "#undef CPPINTEROP_API_COMMA\n";
  OS << "#undef CPPINTEROP_API_COMMA_DEFINED_LOCALLY\n";
  OS << "#endif\n";
  OS << "#ifdef CPPINTEROP_API_OUT_DEFINED_LOCALLY\n";
  OS << "#undef CPPINTEROP_API_OUT\n";
  OS << "#undef CPPINTEROP_API_OUT_DEFINED_LOCALLY\n";
  OS << "#endif\n";
  OS << "#ifdef CPPINTEROP_API_ERRORS_DEFINED_LOCALLY\n";
  OS << "#undef CPPINTEROP_API_ERRORS\n";
  OS << "#undef CPPINTEROP_API_ERRORS_DEFINED_LOCALLY\n";
  OS << "#endif\n";
}

/// The \\returns of a function that returns \p ReturnType, a Result, and
/// documents nothing more of what it returns.
static std::string returnsOfResult(StringRef ReturnType) {
  // Result<...>: collectAPIs() refuses any other type with Errors.
  StringRef Args = ReturnType;
  Args.consume_front("Result<");
  Args.consume_back(">");
  // The value type and, after the last top-level comma, the error type.
  StringRef T = Args;
  StringRef E;
  unsigned Depth = 0;
  for (size_t I = 0; I < Args.size(); ++I) {
    if (Args[I] == '<') {
      ++Depth;
    } else if (Args[I] == '>' && Depth) {
      --Depth;
    } else if (Args[I] == ',' && !Depth) {
      T = Args.take_front(I).trim();
      E = Args.drop_front(I + 1).trim();
    }
  }
  if (T == "void")
    return "\\returns success, or why not; see Errors.";
  if (E.empty() || E == "Reason")
    return ("\\returns the " + T + ", or the reason there is none; see Errors.")
        .str();
  return ("\\returns the " + T + ", or the error; see Errors.").str();
}

void EmitCppInterOpDecl(const RecordKeeper& Records, raw_ostream& OS) {
  OS << "// Auto-generated by cppinterop-tblgen. Do not edit.\n";
  OS << "// Function declarations for the CppInterOp public API.\n\n";

  for (const auto& R : collectAPIs(Records)) {
    // Emit doxygen comment if present.
    if (!R.Doc.empty()) {
      // Split multi-line doc strings and prefix each with ///.
      SmallVector<StringRef, 4> Lines;
      R.Doc.split(Lines, '\n');
      for (const auto& Line : Lines) {
        StringRef Trimmed = Line.ltrim();
        if (Trimmed.empty())
          OS << "///\n";
        else
          OS << "/// " << Trimmed << "\n";
      }
    }
    // \returns, \return, @returns or @return.
    if (!R.Errors.empty() && !R.Doc.contains("\\return") &&
        !R.Doc.contains("@return"))
      OS << "///\n/// " << returnsOfResult(R.ReturnType) << "\n";
    if (!R.Errors.empty()) {
      OS << "///\n/// \\par Errors\n";
      for (const auto& E : R.Errors) {
        OS << "/// - Cpp::" << E.Kind;
        if (!E.When.empty())
          OS << ": " << E.When;
        OS << "\n";
      }
    }

    // Emit the declaration. CPPINTEROP_DEPRECATED expands to the
    // vendor-specific deprecation attribute -- older Clang (Cling)
    // mis-parses C++11 [[deprecated]] near the return type.
    OS << "CPPINTEROP_API ";
    if (!R.Deprecated.empty())
      OS << "CPPINTEROP_DEPRECATED(\"" << R.Deprecated << "\") ";
    OS << R.ReturnType << " " << R.CppName << "(";
    for (size_t I = 0; I < R.Args.size(); ++I) {
      if (I)
        OS << ", ";
      OS << R.Args[I].Type << " " << R.Args[I].Name;
      if (!R.Args[I].Default.empty())
        OS << " = " << R.Args[I].Default;
    }
    OS << ");\n\n";
  }
}

/// \p S as the body of a JSON string.
static std::string jsonEscaped(StringRef S) {
  std::string Out;
  for (char C : S) {
    if (C == '"' || C == '\\')
      Out += '\\';
    if (static_cast<unsigned char>(C) < 0x20)
      Out +=
          ("\\u00" + Twine(hexdigit(C >> 4)) + Twine(hexdigit(C & 15))).str();
    else
      Out += C;
  }
  return Out;
}

void EmitCppInterOpBench(const RecordKeeper& Records, raw_ostream& OS) {
  OS << "// Auto-generated by cppinterop-tblgen. Do not edit.\n";
  OS << "// How each API function is measured (benchmarks/README.md).\n";
  OS << "//\n";
  OS << "// CPPINTEROP_BENCH_CLASS(Name, Shown): each class, in .td order.\n";
  OS << "// CPPINTEROP_BENCH_API(DispatchName, CppName, Class, Hot,\n";
  OS << "//                      ErrorCase, NotBenchmarked)\n";
  OS << "// CPPINTEROP_BENCH_HOT(DispatchName, Json): a hot function's entry\n";
  OS << "//   of bench-watch.json up to its rows, which the harness adds.\n";
  OS << "// Each defaults to nothing.\n\n";
  for (const char* M : {"CPPINTEROP_BENCH_CLASS(Name, Shown)",
                        "CPPINTEROP_BENCH_API(Name, CppName, Class, Hot, "
                        "ErrorCase, NotBenchmarked)",
                        "CPPINTEROP_BENCH_HOT(Name, Json)"}) {
    StringRef Macro = StringRef(M).take_until([](char C) { return C == '('; });
    OS << "#ifndef " << Macro << "\n#define " << M << "\n#endif\n";
  }
  OS << "\n";
  std::vector<const Record*> Classes(
      Records.getAllDerivedDefinitions("APIClass"));
  llvm::sort(Classes, [](const Record* L, const Record* R) {
    return L->getID() < R->getID();
  });
  for (const Record* C : Classes) {
    OS << "CPPINTEROP_BENCH_CLASS(" << C->getName() << ", \"";
    OS.write_escaped(C->getValueAsString("Shown")) << "\")\n";
  }
  for (const auto* Rec : Records.getAllDerivedDefinitions("CppInterOpAPI")) {
    std::vector<StringRef> Watch = Rec->getValueAsListOfStrings("Watch");
    StringRef Name = Rec->getValueAsString("DispatchName");
    bool Hot = Rec->getValueAsBit("Hot") || !Watch.empty();
    const Record* Class = Rec->getValueAsOptionalDef("Class");
    if (!Class)
      PrintFatalError(Rec->getLoc(),
                      "no Class: set Reflection, Lookup, ASTMutation or "
                      "Generation (CppInterOpAPI.td)");
    OS << "CPPINTEROP_BENCH_API(" << Name << ", "
       << Rec->getValueAsString("CppName") << ", " << Class->getName() << ", "
       << (Hot ? 1 : 0) << ", " << (Rec->getValueAsBit("ErrorCase") ? 1 : 0)
       << ", \"";
    OS.write_escaped(Rec->getValueAsString("NotBenchmarked")) << "\")\n";
    if (!Hot)
      continue;
    std::string Json = R"({"id": ")" + jsonEscaped(Name) +
                       R"(", "symbols": ["Cpp::)" +
                       jsonEscaped(Rec->getValueAsString("CppName")) + "\"";
    for (StringRef W : Watch)
      Json += ", \"" + jsonEscaped(W) + "\"";
    Json += "], \"cases\": [";
    OS << "CPPINTEROP_BENCH_HOT(" << Name << ", \"";
    OS.write_escaped(Json) << "\")\n";
  }
  OS << "\n#undef CPPINTEROP_BENCH_CLASS\n";
  OS << "#undef CPPINTEROP_BENCH_API\n";
  OS << "#undef CPPINTEROP_BENCH_HOT\n";
}

// The prefix for all generated C API functions. Change here to rename the
// entire C API surface (e.g. "cppinterop_" -> "CppInterOp_").
static constexpr const char* CAPIPrefix = "cppinterop_";

/// Replace all occurrences of \p Placeholder with \p Value in \p Pattern.
static std::string substPlaceholder(StringRef Pattern, StringRef Placeholder,
                                    StringRef Value) {
  std::string Result;
  size_t Pos = 0;
  while (true) {
    size_t Found = Pattern.find(Placeholder, Pos);
    if (Found == StringRef::npos) {
      Result += Pattern.substr(Pos);
      break;
    }
    Result += Pattern.substr(Pos, Found - Pos);
    Result += Value;
    Pos = Found + Placeholder.size();
  }
  return Result;
}

/// Returns true if all types in the function are in the CTypeMap. If not,
/// and the function is not marked NoCWrapper, writes a warning to
/// \p Warnings. A function that returns a Result is marked (collectAPIs).
static bool canGenerateCWrapper(const APIRecord& R,
                                const StringMap<CTypeMapEntry>& TypeMap,
                                raw_ostream& Warnings) {
  if (R.NoCWrapper)
    return false;

  bool Mappable = true;
  if (!TypeMap.count(R.ReturnType)) {
    Warnings << "// WARNING: " << R.CppName
             << " has no C wrapper — unmappable return type: " << R.ReturnType
             << ". Add a CTypeMap record or set NoCWrapper = true.\n";
    Mappable = false;
  }
  for (const auto& A : R.Args) {
    if (!TypeMap.count(A.Type)) {
      Warnings << "// WARNING: " << R.CppName
               << " has no C wrapper — unmappable arg type: " << A.Type << " "
               << A.Name
               << ". Add a CTypeMap record or set NoCWrapper = true.\n";
      Mappable = false;
      break;
    }
  }
  return Mappable;
}

/// Emit the doxygen comment block for a function.
static void emitDoxygen(const APIRecord& R, raw_ostream& OS) {
  if (R.Doc.empty())
    return;
  SmallVector<StringRef, 4> Lines;
  R.Doc.split(Lines, '\n');
  OS << "/**\n";
  for (const auto& Line : Lines) {
    StringRef Trimmed = Line.ltrim();
    if (Trimmed.empty())
      OS << " *\n";
    else
      OS << " * " << Trimmed << "\n";
  }
  OS << " */\n";
}

/// Determine the C++ container type for a tmp variable from the CTypeMap
/// TypeRef string. Strips trailing '&' from out-param types.
/// E.g. "std::vector<DeclRef>&" → "std::vector<DeclRef>".
static std::string getCppTmpType(StringRef TypeRef, StringRef /*ElemCType*/) {
  // Strip trailing '&' for out-params; the resulting type is used directly
  // as the C++ temporary.
  return TypeRef.rtrim('&').rtrim().str();
}

/// Emit code to convert a C++ collection (vector or set) into a
/// CppInterOpArray or CppInterOpStringArray. \p VarName is the C++ variable
/// holding the collection, \p Entry is the CTypeMap entry.
static void emitCollectionToArray(StringRef VarName, const CTypeMapEntry& Entry,
                                  raw_ostream& OS) {
  StringRef ElemC = Entry.ElementCType;
  OS << "  " << Entry.CType << " _arr = {nullptr, " << VarName << ".size()};\n";
  OS << "  if (_arr.size) {\n";
  if (ElemC == "char*") {
    // String elements: strdup each.
    OS << "    _arr.data = static_cast<char**>(malloc(_arr.size * "
          "sizeof(char*)));\n";
    OS << "    size_t _i = 0;\n";
    OS << "    for (const auto& _s : " << VarName << ")\n";
    OS << "      _arr.data[_i++] = strdup(_s.c_str());\n";
  } else {
    // POD elements: memcpy from contiguous storage (vectors only).
    OS << "    _arr.data = static_cast<void**>(malloc(_arr.size * sizeof("
       << ElemC << ")));\n";
    OS << "    memcpy(_arr.data, " << VarName << ".data(), _arr.size * sizeof("
       << ElemC << "));\n";
  }
  OS << "  }\n";
}

/// Shared analysis: determine C return type, C decl args, and C++ call args
/// for a single API function. Returns false if the function should be skipped.
static bool
analyzeCWrapper(const APIRecord& R, const StringMap<CTypeMapEntry>& TypeMap,
                std::string& CRetStr, std::string& CFuncName,
                std::string& CDeclArgs, std::string& CCallArgs,
                const CTypeMapEntry*& OutParamEntry, int& OutParamIdx,
                const CTypeMapEntry*& RetCollEntry, raw_ostream& Warnings) {
  OutParamEntry = nullptr;
  RetCollEntry = nullptr;
  OutParamIdx = -1;

  // Check return type for collection.
  auto RetIt = TypeMap.find(R.ReturnType);
  if (RetIt != TypeMap.end() && RetIt->second.CollectionKind == "return")
    RetCollEntry = &RetIt->second;

  // Check args for collection types.
  for (size_t I = 0; I < R.Args.size(); ++I) {
    auto It = TypeMap.find(R.Args[I].Type);
    if (It == TypeMap.end() || It->second.CollectionKind.empty())
      continue;
    if (It->second.CollectionKind == "outparam") {
      OutParamEntry = &It->second;
      OutParamIdx = static_cast<int>(I);
    }
  }

  // Skip functions with both a non-void return AND an outparam collection.
  if (OutParamEntry && R.ReturnType != "void") {
    Warnings << "// WARNING: " << R.CppName
             << " has no C wrapper — has both return value and collection "
                "outparam. Needs manual wrapping.\n";
    return false;
  }

  // Determine C return type.
  if (OutParamEntry)
    CRetStr = OutParamEntry->CType;
  else if (RetCollEntry)
    CRetStr = RetCollEntry->CType;
  else
    CRetStr = TypeMap.find(R.ReturnType)->second.CType;

  CFuncName = (llvm::Twine(CAPIPrefix) + R.DispatchName).str();

  // Build C declaration args and C++ call args.
  llvm::raw_string_ostream DA(CDeclArgs);
  llvm::raw_string_ostream CA(CCallArgs);
  bool FirstDA = true;
  bool FirstCA = true;

  for (size_t I = 0; I < R.Args.size(); ++I) {
    const auto& ArgEntry = TypeMap.find(R.Args[I].Type)->second;

    if (ArgEntry.CollectionKind == "outparam") {
      if (!FirstCA)
        CA << ", ";
      FirstCA = false;
      CA << "_out";
      continue;
    }

    if (ArgEntry.CollectionKind == "inparam") {
      if (!FirstDA)
        DA << ", ";
      FirstDA = false;
      DA << ArgEntry.CType << " " << R.Args[I].Name << "_data, size_t "
         << R.Args[I].Name << "_size";
      if (!FirstCA)
        CA << ", ";
      FirstCA = false;
      CA << "{" << R.Args[I].Name << "_data, " << R.Args[I].Name << "_data + "
         << R.Args[I].Name << "_size}";
      continue;
    }

    if (!FirstDA)
      DA << ", ";
    FirstDA = false;
    DA << ArgEntry.CType << " " << R.Args[I].Name;
    if (!FirstCA)
      CA << ", ";
    FirstCA = false;
    if (!ArgEntry.ArgConversion.empty())
      CA << substPlaceholder(ArgEntry.ArgConversion, "$name", R.Args[I].Name);
    else
      CA << R.Args[I].Name;
  }

  return true;
}

void EmitCXCppInterOpDecl(const RecordKeeper& Records, raw_ostream& OS) {
  OS << "// Auto-generated by cppinterop-tblgen. Do not edit.\n";
  OS << "// C API declarations that forward to the Cpp:: C++ API.\n";
  OS << "// Prefix: " << CAPIPrefix << "\n\n";

  auto TypeMap = collectCTypeMaps(Records);
  std::string WarningStr;
  llvm::raw_string_ostream Warnings(WarningStr);

  for (const auto& R : collectAPIs(Records)) {
    if (!canGenerateCWrapper(R, TypeMap, Warnings))
      continue;

    std::string CRetStr, CFuncName, CDeclArgs, CCallArgs;
    const CTypeMapEntry *OutParamEntry, *RetCollEntry;
    int OutParamIdx;
    if (!analyzeCWrapper(R, TypeMap, CRetStr, CFuncName, CDeclArgs, CCallArgs,
                         OutParamEntry, OutParamIdx, RetCollEntry, Warnings))
      continue;

    emitDoxygen(R, OS);
    OS << "CPPINTEROP_API " << CRetStr << " " << CFuncName << "(" << CDeclArgs
       << ");\n\n";
  }

  // Dispose functions.
  OS << "/// Free a CppInterOpArray returned by a C API wrapper.\n";
  OS << "CPPINTEROP_API void " << CAPIPrefix
     << "DisposeArray(CppInterOpArray arr);\n";
  OS << "/// Free a CppInterOpStringArray and all its strings.\n";
  OS << "CPPINTEROP_API void " << CAPIPrefix
     << "DisposeStringArray(CppInterOpStringArray arr);\n";

  if (!WarningStr.empty()) {
    OS << "\n// === Functions without C wrappers (unmappable types) ===\n";
    OS << WarningStr;
  }
}

void EmitCXCppInterOpImpl(const RecordKeeper& Records, raw_ostream& OS) {
  OS << "// Auto-generated by cppinterop-tblgen. Do not edit.\n";
  OS << "// C API implementations that forward to the Cpp:: C++ API.\n";
  OS << "// Prefix: " << CAPIPrefix << "\n\n";

  auto TypeMap = collectCTypeMaps(Records);
  std::string WarningStr;
  llvm::raw_string_ostream Warnings(WarningStr);

  for (const auto& R : collectAPIs(Records)) {
    if (!canGenerateCWrapper(R, TypeMap, Warnings))
      continue;

    std::string CRetStr, CFuncName, CDeclArgs, CCallArgs;
    const CTypeMapEntry *OutParamEntry, *RetCollEntry;
    int OutParamIdx;
    if (!analyzeCWrapper(R, TypeMap, CRetStr, CFuncName, CDeclArgs, CCallArgs,
                         OutParamEntry, OutParamIdx, RetCollEntry, Warnings))
      continue;

    OS << "CPPINTEROP_API " << CRetStr << " " << CFuncName << "(" << CDeclArgs
       << ") {\n";

    if (OutParamEntry) {
      std::string TmpType =
          getCppTmpType(R.Args[OutParamIdx].Type, OutParamEntry->ElementCType);
      OS << "  " << TmpType << " _out;\n";
      OS << "  Cpp::" << R.CppName << "(" << CCallArgs << ");\n";
      emitCollectionToArray("_out", *OutParamEntry, OS);
      OS << "  return _arr;\n";
    } else if (RetCollEntry) {
      OS << "  auto _out = Cpp::" << R.CppName << "(" << CCallArgs << ");\n";
      emitCollectionToArray("_out", *RetCollEntry, OS);
      OS << "  return _arr;\n";
    } else {
      const auto& RetEntry = TypeMap.find(R.ReturnType)->second;
      bool HasRetConv = !RetEntry.RetConversion.empty();

      if (R.ReturnType == "void") {
        OS << "  Cpp::" << R.CppName << "(" << CCallArgs << ");\n";
      } else if (HasRetConv) {
        std::string CallExpr =
            ("Cpp::" + R.CppName + "(" + CCallArgs + ")").str();
        OS << "  return "
           << substPlaceholder(RetEntry.RetConversion, "$result", CallExpr)
           << ";\n";
      } else {
        OS << "  return Cpp::" << R.CppName << "(" << CCallArgs << ");\n";
      }
    }

    OS << "}\n\n";
  }

  // Dispose functions.
  OS << "CPPINTEROP_API void " << CAPIPrefix
     << "DisposeArray(CppInterOpArray arr) {\n";
  OS << "  free(arr.data);\n";
  OS << "}\n\n";
  OS << "CPPINTEROP_API void " << CAPIPrefix
     << "DisposeStringArray(CppInterOpStringArray arr) {\n";
  OS << "  for (size_t _i = 0; _i < arr.size; ++_i)\n";
  OS << "    free(arr.data[_i]);\n";
  OS << "  free(arr.data);\n";
  OS << "}\n";
}

/// Writes \p Example ("File.cpp:marker") as a literalinclude of the code
/// between the two "// [marker]" comments of a test, in a path from the top
/// of the docs, as the generated file is included by another one.
static void emitExample(StringRef Example, raw_ostream& OS) {
  auto [File, Marker] = Example.split(':');
  if (File.empty() || Marker.empty())
    PrintFatalError(Twine("example '") + Example + "' is not File:marker");
  // The docs are made again when the file changes.
  if (File != "ErrorTest.cpp")
    PrintFatalError(Twine("example '") + Example +
                    "': add the file to the DEPENDS of ErrorReference.rst.inc "
                    "(lib/CppInterOp/CMakeLists.txt) and here");
  // The test is next to the .td: lib/CppInterOp/../../unittests/CppInterOp.
  SmallString<256> Path(
      SrcMgr.getMemoryBuffer(SrcMgr.getMainFileID())->getBufferIdentifier());
  sys::path::remove_filename(Path);
  sys::path::append(Path, "..", "..", "unittests");
  sys::path::append(Path, "CppInterOp", File);
  auto Test = MemoryBuffer::getFile(Path);
  const std::string Line = ("// [" + Marker + "]").str();
  if (!Test || (*Test)->getBuffer().count(Line) != 2)
    PrintFatalError(Twine("example '") + Example + "': " + Path +
                    " does not have the two lines " + Line);
  OS << ".. literalinclude:: /../unittests/CppInterOp/" << File << "\n"
     << "   :language: cpp\n"
     << "   :start-after: // [" << Marker << "]\n"
     << "   :end-before: // [" << Marker << "]\n"
     << "   :dedent:\n\n";
}

/// Code for a unittest that fails to compile where the kinds and reasons of
/// the .td differ from those of Error.h: a kind with another number, or an
/// enumerator that is missing (-Werror=switch) or misspelled. Written to a
/// directory that is not a system one, so that the warning is not suppressed.
void EmitCppInterOpErrorChecks(const RecordKeeper& Records, raw_ostream& OS) {
  OS << "// Auto-generated by cppinterop-tblgen. Do not edit.\n\n";
  const auto Kinds = kindsByNumber(Records);
  // The whole list: no kind missing on either side, none in another place.
  OS << "static_assert(std::is_same<Cpp::Errors::Kinds, "
        "cppinterop_result::Kinds<";
  for (size_t I = 0; I < Kinds.size(); ++I)
    OS << (I ? ", " : "") << "Cpp::" << Kinds[I]->getName();
  OS << ">>::value,\n              \"Cpp::Errors::Kinds is not the list of "
        "ErrorKinds of CppInterOp.td, in the order of their numbers\");\n";
  unsigned EnumIndex = 0;
  for (const auto* Kind : Kinds) {
    for (const auto* Set : Kind->getValueAsListOfDefs("Reasons")) {
      StringRef Enum = Set->getValueAsString("Enum");
      const auto Reasons = Set->getValueAsListOfDefs("Reasons");
      OS << "inline void cppinterop_check_reasons_" << EnumIndex++ << "("
         << Enum << " R) {\n";
      // Before the switch: between its labels, they would be statements that
      // fall through.
      int64_t Value = Set->getValueAsInt("First");
      for (const auto* Reason : Reasons) {
        StringRef Name = Reason->getValueAsString("Name");
        OS << "  static_assert(static_cast<unsigned>(" << Enum << "::" << Name
           << ") == " << Value++ << ", \"" << Enum << "::" << Name
           << " has another value in Error.h\");\n";
      }
      OS << "  switch (R) {\n";
      for (const auto* Reason : Reasons)
        OS << "  case " << Enum << "::" << Reason->getValueAsString("Name")
           << ":\n";
      OS << "    break;\n  }\n}\n";
    }
  }
}

void EmitCppInterOpErrorDocs(const RecordKeeper& Records, raw_ostream& OS) {
  const std::vector<APIRecord> APIs = collectAPIs(Records);
  // The functions that may return Kind, once each, with when: the Whens of
  // overloads that list it, each once.
  auto ReturnedBy = [&](StringRef Kind) {
    std::vector<std::pair<StringRef, std::vector<StringRef>>> Whens;
    for (const auto& R : APIs)
      for (const auto& E : R.Errors) {
        if (E.Kind != Kind)
          continue;
        auto U = llvm::find_if(
            Whens, [&](const auto& U) { return U.first == R.CppName; });
        if (U == Whens.end())
          U = Whens.insert(Whens.end(), {R.CppName, {}});
        if (!E.When.empty() && !llvm::is_contained(U->second, E.When))
          U->second.push_back(E.When);
      }
    std::vector<std::pair<StringRef, std::string>> Uses;
    Uses.reserve(Whens.size());
    for (const auto& [Fn, Of] : Whens)
      Uses.emplace_back(Fn, llvm::join(Of, "; "));
    return Uses;
  };

  OS << ".. Generated by cppinterop-tblgen from lib/CppInterOp/CppInterOp.td."
        " Do not edit.\n\n";
  OS << ".. list-table::\n   :header-rows: 1\n\n"
     << "   * - Error\n     - Meaning\n     - Returned by\n";
  const auto Kinds = kindsByNumber(Records);
  for (const auto* Kind : Kinds) {
    OS << "   * - :ref:`" << Kind->getName() << " <error-kind-"
       << Kind->getName() << ">`\n     - " << Kind->getValueAsString("Meaning")
       << "\n     - ";
    const auto Uses = ReturnedBy(Kind->getName());
    if (Uses.empty())
      OS << "(none yet)";
    for (size_t I = 0; I < Uses.size(); ++I)
      OS << (I ? ", " : "") << "``" << Uses[I].first << "``";
    OS << "\n";
  }
  OS << "\n";

  for (const auto* Kind : Kinds) {
    StringRef Name = Kind->getName();
    OS << ".. _error-kind-" << Name << ":\n\n"
       << Name << "\n"
       << std::string(Name.size(), '-') << "\n\n"
       << Kind->getValueAsString("Meaning") << "\n\n";
    const auto Uses = ReturnedBy(Name);
    if (!Uses.empty()) {
      OS << "Returned by:\n\n";
      for (const auto& [Fn, When] : Uses) {
        OS << "- ``" << Fn << "``";
        if (!When.empty())
          OS << ": " << When;
        OS << "\n";
      }
      OS << "\n";
    }
    if (StringRef Example = Kind->getValueAsString("Example"); !Example.empty())
      emitExample(Example, OS);
    for (const auto* Set : Kind->getValueAsListOfDefs("Reasons")) {
      OS << "``" << Set->getValueAsString("Enum") << "``:\n\n";
      for (const auto* Reason : Set->getValueAsListOfDefs("Reasons"))
        OS << "- ``" << Reason->getValueAsString("Name")
           << "``: " << Reason->getValueAsString("Meaning") << "\n";
      OS << "\n";
      for (const auto* Reason : Set->getValueAsListOfDefs("Reasons")) {
        StringRef Example = Reason->getValueAsString("Example");
        if (Example.empty())
          continue;
        OS << "``" << Reason->getValueAsString("Name") << "``:\n\n";
        emitExample(Example, OS);
      }
    }
  }
}

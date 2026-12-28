//===- CppInterOpEmitter.h - The backends of cppinterop-tblgen -*- C++ -*-===//
//
// Part of the compiler-research project, under the Apache License v2.0 with
// LLVM Exceptions.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

// NOLINTNEXTLINE(llvm-header-guard): it would spell the path of the checkout.
#ifndef CPPINTEROP_UTILS_TABLEGEN_CPPINTEROPEMITTER_H
#define CPPINTEROP_UTILS_TABLEGEN_CPPINTEROPEMITTER_H

namespace llvm {
class RecordKeeper;
class raw_ostream;
} // namespace llvm

void EmitCppInterOpAPI(const llvm::RecordKeeper& Records,
                       llvm::raw_ostream& OS);
void EmitCppInterOpDecl(const llvm::RecordKeeper& Records,
                        llvm::raw_ostream& OS);
void EmitCXCppInterOpDecl(const llvm::RecordKeeper& Records,
                          llvm::raw_ostream& OS);
void EmitCXCppInterOpImpl(const llvm::RecordKeeper& Records,
                          llvm::raw_ostream& OS);
void EmitCppInterOpBench(const llvm::RecordKeeper& Records,
                         llvm::raw_ostream& OS);
void EmitCppInterOpErrorDocs(const llvm::RecordKeeper& Records,
                             llvm::raw_ostream& OS);
void EmitCppInterOpErrorChecks(const llvm::RecordKeeper& Records,
                               llvm::raw_ostream& OS);

#endif // CPPINTEROP_UTILS_TABLEGEN_CPPINTEROPEMITTER_H

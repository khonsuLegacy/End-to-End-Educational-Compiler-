// =============================================================================
//  vm.hpp -- A virtual machine for the EduMachine target code.
//
//  EDUCATIONAL NOTE
//  ----------------
//  Generated assembly that is never executed is generated assembly nobody can
//  trust. This VM closes the loop: it runs the target code and reports the same
//  two things the TAC interpreter reports -- printed output and final variable
//  values -- so the three stages can be cross-checked against each other:
//
//      source --> TAC ------------> interpreter --> output A
//              \-> optimized TAC -> interpreter --> output B
//                                \> target code -> VM --------> output C
//
//  The test suite requires A == B == C for every valid example program. That is
//  what verifies the optimizer AND the register allocator at the same time: a
//  mis-assigned register shows up immediately as a wrong answer.
//
//  THE MACHINE
//    * N general-purpose registers R1..RN holding typed values
//    * a flat, name-addressed memory (variables and spilled temporaries)
//    * one flag register, set by CMP and read by the conditional jumps
//    * a program counter
//  The full instruction set is documented in docs/architecture.md.
// =============================================================================
#pragma once

#include "compiler/codegen.hpp"
#include "compiler/runtime.hpp"
#include "compiler/symbol_table.hpp"

namespace educ {

struct VmOptions {
    int registerCount = 4;
    long long stepLimit = 2000000;  // bounds a runaway loop
};

// Executes the target program. `symbols` is optional; supplying it makes every
// declared variable appear in the result (defaulting to zero), which is what
// lets the output be compared element-by-element with the interpreter's.
ExecutionResult run_target(const TargetProgram& program, const SymbolTable* symbols = nullptr,
                           const VmOptions& options = {});

}  // namespace educ

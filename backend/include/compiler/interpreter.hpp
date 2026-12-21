// =============================================================================
//  interpreter.hpp -- A direct interpreter for three-address code.
//
//  EDUCATIONAL NOTE
//  ----------------
//  This is the project's correctness oracle, not a product feature.
//
//  An optimizer is only trustworthy if it preserves meaning, and "preserves
//  meaning" is hard to argue about on paper. It is easy to TEST, though: run
//  the unoptimized TAC, run the optimized TAC, and require that both produce
//  the same printed output and the same final variable values. Every valid
//  example program in this project is checked that way (see tests/), which is
//  what turns the five optimization passes from "looks right" into "verified".
//
//  The same comparison is later extended to the generated target code, by
//  running it on the virtual machine in vm.hpp and requiring a third matching
//  answer. Three independent executions agreeing is strong evidence that the
//  IR, the optimizer and the code generator all agree about what the program
//  means.
//
//  The interpreter is deliberately simple: a program counter, a map from name
//  to value, and a switch. It is not fast and does not need to be.
// =============================================================================
#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "compiler/runtime.hpp"
#include "compiler/symbol_table.hpp"
#include "compiler/tac.hpp"

namespace educ {

// Executes `instructions`. `symbols` is optional; when supplied, every declared
// variable appears in `variables` (defaulting to zero if never written), which
// is what makes the optimized/unoptimized comparison complete rather than
// dependent on which variables each version happens to touch.
//
// `stepLimit` bounds execution so a program with an infinite loop fails the
// test suite instead of hanging the server.
ExecutionResult interpret(const InstructionList& instructions,
                          const SymbolTable* symbols = nullptr,
                          long long stepLimit = 2000000);

}  // namespace educ

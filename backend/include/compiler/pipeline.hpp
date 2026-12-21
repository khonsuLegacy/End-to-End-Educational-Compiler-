// =============================================================================
//  pipeline.hpp -- Runs every phase and collects one result object.
//
//  EDUCATIONAL NOTE
//  ----------------
//  This is the only place that knows the phase ORDER, and the only place that
//  decides how far to carry on after an error. Those two policies are the whole
//  content of this file; each phase itself knows nothing about the others.
//
//  THE ERROR POLICY (documented in docs/grammar.md section 4.3)
//    lexical errors   -> stop before parsing, but return the token list, so the
//                        GUI's Tokens tab still works. A token stream that
//                        contains invalid tokens only produces parser noise.
//    syntax errors    -> stop before semantic analysis, but return the partial
//                        AST the parser managed to build.
//    semantic errors  -> stop before IR generation, but return tokens, AST and
//                        the symbol table.
//    no errors        -> IR, optimization, code generation and, on request,
//                        execution.
//
//  Warnings never stop anything.
//
//  Every phase is timed, which is what drives the GUI's progress bar: the
//  stages up to `stageReached` are green, the failing one is red, the rest grey.
// =============================================================================
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "compiler/ast.hpp"
#include "compiler/cfg.hpp"
#include "compiler/codegen.hpp"
#include "compiler/common.hpp"
#include "compiler/interpreter.hpp"
#include "compiler/optimizer.hpp"
#include "compiler/symbol_table.hpp"
#include "compiler/tac.hpp"
#include "compiler/token.hpp"

namespace educ {

struct CompileOptions {
    bool optimize = true;
    OptimizationOptions optimizationOptions;

    bool runProgram = false;
    int registers = 4;
    bool fuseComparisons = true;

    // Guards against pathological input reaching the server.
    std::size_t maxSourceBytes = 100 * 1024;
    long long executionStepLimit = 2000000;
};

struct PhaseTiming {
    std::string phase;
    double milliseconds = 0.0;
    bool ran = false;
    bool ok = true;
};

struct CompileResult {
    bool success = false;
    Stage stageReached = Stage::None;

    TokenList tokens;
    ProgramPtr ast;  // may be partial, or null if lexing failed
    SymbolTable symbols;

    InstructionList tac;
    std::vector<Quadruple> quadruples;
    std::vector<Triple> triples;
    ControlFlowGraph cfg;

    InstructionList optimizedTac;
    std::vector<OptimizationChange> optimizationLog;
    OptimizationStats optimizationStats;
    std::vector<std::string> appliedPasses;
    ControlFlowGraph optimizedCfg;

    CodegenResult target;

    bool executed = false;
    ExecutionResult execution;        // the target code on the VM
    ExecutionResult tacExecution;     // the TAC interpreter, for cross-checking
    bool executionsAgree = true;      // did the two agree? (always checked when run)

    Diagnostics diagnostics;
    std::vector<PhaseTiming> timings;

    // CompileResult owns a unique_ptr, so it is move-only. That is intentional:
    // the AST is large and there is never a reason to copy it.
    CompileResult() = default;
    CompileResult(CompileResult&&) = default;
    CompileResult& operator=(CompileResult&&) = default;
    CompileResult(const CompileResult&) = delete;
    CompileResult& operator=(const CompileResult&) = delete;
};

CompileResult compile(const std::string& source, const CompileOptions& options = {});

}  // namespace educ

#include "compiler/pipeline.hpp"

#include <chrono>
#include <utility>

#include "compiler/irgen.hpp"
#include "compiler/lexer.hpp"
#include "compiler/parser.hpp"
#include "compiler/semantic.hpp"
#include "compiler/vm.hpp"

namespace educ {
namespace {

using Clock = std::chrono::steady_clock;

double millisecondsSince(Clock::time_point start) {
    const auto elapsed = Clock::now() - start;
    return std::chrono::duration<double, std::milli>(elapsed).count();
}

}  // namespace

CompileResult compile(const std::string& source, const CompileOptions& options) {
    CompileResult result;

    auto addTiming = [&result](const char* phase, double ms, bool ok) {
        PhaseTiming t;
        t.phase = phase;
        t.milliseconds = ms;
        t.ran = true;
        t.ok = ok;
        result.timings.push_back(std::move(t));
    };

    // --- guard: oversized input -------------------------------------------
    if (source.size() > options.maxSourceBytes) {
        result.diagnostics.error(
            ErrorKind::Internal,
            "Source is too large (" + std::to_string(source.size()) + " bytes, limit " +
                std::to_string(options.maxSourceBytes) + ")",
            SourceLocation(1, 1), "Split the program into smaller pieces.");
        result.success = false;
        result.stageReached = Stage::None;
        return result;
    }

    // --- phase 1: lexical analysis ----------------------------------------
    {
        const auto start = Clock::now();
        Lexer lexer(source, result.diagnostics);
        result.tokens = lexer.tokenize();
        addTiming("lexer", millisecondsSince(start),
                  !result.diagnostics.hasErrorsOfKind(ErrorKind::Lexical));
    }
    result.stageReached = Stage::Lexing;

    if (result.diagnostics.hasErrorsOfKind(ErrorKind::Lexical)) {
        // Policy: stop here, but the token list is still returned.
        result.diagnostics.sortByLocation();
        return result;
    }

    // --- phase 2: parsing --------------------------------------------------
    {
        const auto start = Clock::now();
        Parser parser(result.tokens, result.diagnostics);
        result.ast = parser.parse();
        addTiming("parser", millisecondsSince(start),
                  !result.diagnostics.hasErrorsOfKind(ErrorKind::Syntax));
    }
    result.stageReached = Stage::Parsing;

    if (result.diagnostics.hasErrorsOfKind(ErrorKind::Syntax)) {
        result.diagnostics.sortByLocation();
        return result;  // the partial AST goes back with it
    }

    // --- phase 3: semantic analysis ---------------------------------------
    {
        const auto start = Clock::now();
        SemanticAnalyzer analyzer(result.diagnostics);
        analyzer.analyze(*result.ast);
        result.symbols = analyzer.symbolTable();
        addTiming("semantic", millisecondsSince(start),
                  !result.diagnostics.hasErrorsOfKind(ErrorKind::Semantic));
    }
    result.stageReached = Stage::SemanticAnalysis;

    if (result.diagnostics.hasErrors()) {
        result.diagnostics.sortByLocation();
        return result;
    }

    // --- phase 4: intermediate code ---------------------------------------
    {
        const auto start = Clock::now();
        IrGenerator generator(result.symbols);
        result.tac = generator.generate(*result.ast);
        result.quadruples = to_quadruples(result.tac);
        result.triples = to_triples(result.tac);
        result.cfg = build_cfg(result.tac);
        addTiming("ir", millisecondsSince(start), true);
    }
    result.stageReached = Stage::IrGeneration;

    // --- phase 5: optimization --------------------------------------------
    {
        const auto start = Clock::now();
        if (options.optimize) {
            OptimizationResult opt = optimize(result.tac, options.optimizationOptions);
            result.optimizedTac = std::move(opt.optimized);
            result.optimizationLog = std::move(opt.log);
            result.optimizationStats = opt.stats;
            result.appliedPasses = std::move(opt.appliedPasses);
        } else {
            // With optimization off the "optimized" listing is the original, so
            // the GUI's side-by-side view still has two columns to show.
            result.optimizedTac = result.tac;
            result.optimizationStats.instructionsBefore = static_cast<int>(result.tac.size());
            result.optimizationStats.instructionsAfter = static_cast<int>(result.tac.size());
        }
        result.optimizedCfg = build_cfg(result.optimizedTac);
        addTiming("optimizer", millisecondsSince(start), true);
    }
    result.stageReached = Stage::Optimization;

    // --- phase 6: target code ---------------------------------------------
    {
        const auto start = Clock::now();
        CodegenOptions codegenOptions;
        codegenOptions.registerCount = options.registers < 1 ? 1 : options.registers;
        codegenOptions.fuseComparisons = options.fuseComparisons;
        result.target = generate_target(result.optimizedTac, result.symbols, codegenOptions);
        addTiming("codegen", millisecondsSince(start), true);
    }
    result.stageReached = Stage::CodeGeneration;

    // --- phase 7: execution (optional) ------------------------------------
    if (options.runProgram) {
        const auto start = Clock::now();

        VmOptions vmOptions;
        vmOptions.registerCount = options.registers < 1 ? 1 : options.registers;
        vmOptions.stepLimit = options.executionStepLimit;
        result.execution = run_target(result.target.instructions, &result.symbols, vmOptions);

        // Cross-check: the same program, run as unoptimized three-address code.
        // Disagreement means the optimizer or the code generator has a bug, and
        // saying so plainly is more useful to a student than hiding it.
        result.tacExecution = interpret(result.tac, &result.symbols, options.executionStepLimit);
        result.executionsAgree = (result.execution.ok == result.tacExecution.ok) &&
                                 (result.execution.output == result.tacExecution.output);

        result.executed = true;
        addTiming("execution", millisecondsSince(start), result.execution.ok);

        if (!result.execution.ok) {
            result.diagnostics.error(ErrorKind::Internal, result.execution.error,
                                     SourceLocation(1, 1),
                                     "The program compiled, but failed while running.");
        } else if (!result.executionsAgree) {
            result.diagnostics.warning(
                ErrorKind::Internal,
                "The generated code and the unoptimized intermediate code produced different "
                "results",
                SourceLocation(1, 1),
                "This indicates a compiler bug, not a mistake in the program.");
        }
        result.stageReached = Stage::Execution;
    }

    result.diagnostics.sortByLocation();
    result.success = !result.diagnostics.hasErrors();
    if (result.success) {
        result.stageReached = Stage::Complete;
    }
    return result;
}

}  // namespace educ

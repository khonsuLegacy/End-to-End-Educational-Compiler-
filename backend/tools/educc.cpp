// =============================================================================
//  educc -- the command-line driver for the educational compiler.
//
//  The GUI is the main way to use this project, but a CLI is invaluable while
//  developing it: it shows any single phase's output for a file in one command,
//  with no server and no browser involved.
//
//      educc --tokens program.edu
//      educc --tac --target program.edu
//      educc --run program.edu
//      educc --json program.edu > result.json
// =============================================================================
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "compiler/examples.hpp"
#include "compiler/pipeline.hpp"
#include "compiler/serialize.hpp"

namespace {

struct Selection {
    bool tokens = false;
    bool ast = false;
    bool symbols = false;
    bool tac = false;
    bool quadruples = false;
    bool triples = false;
    bool cfg = false;
    bool optimized = false;
    bool target = false;
    bool run = false;
    bool jsonOutput = false;
    bool timings = false;

    bool any() const {
        return tokens || ast || symbols || tac || quadruples || triples || cfg || optimized ||
               target || run || jsonOutput || timings;
    }

    void selectAll() {
        tokens = ast = symbols = tac = quadruples = triples = cfg = optimized = target = true;
        timings = true;
    }
};

void printUsage() {
    std::cout << R"(educc -- EduLang educational compiler

Usage:
  educc [options] <file.edu>
  educc --example <id>            compile a built-in example instead of a file
  educc --list-examples           list the built-in examples

Phase selectors (default: all of them except --run):
  --tokens        the token stream
  --ast           the abstract syntax tree
  --symbols       the symbol table, including closed scopes
  --tac           three-address code
  --quads         quadruples
  --triples       triples
  --cfg           basic blocks and the control-flow graph
  --opt           optimized TAC, the change log and statistics
  --target        generated target code
  --run           execute the generated code and show its output
  --timings       per-phase timings
  --json          the complete result as JSON (what the REST API returns)

Options:
  --no-optimize       skip the optimizer
  --registers N       size of the register pool (default 4)
  --no-fuse           do not fuse comparisons into conditional jumps
  -h, --help          this message
)";
}

void printTokens(const educ::CompileResult& result) {
    std::cout << "=== TOKENS ===\n";
    std::printf("%-5s %-16s %-16s %-6s %-6s\n", "#", "CATEGORY", "LEXEME", "LINE", "COL");
    int index = 0;
    for (const auto& t : result.tokens) {
        std::printf("%-5d %-16s %-16s %-6d %-6d\n", index++,
                    educ::category_label(educ::category_of(t.type)), t.lexeme.c_str(), t.line,
                    t.column);
    }
    std::cout << "\n";
}

void printSymbols(const educ::CompileResult& result) {
    std::cout << "=== SYMBOL TABLE ===\n";
    std::printf("%-4s %-14s %-8s %-6s %-6s %-6s %-6s %-5s\n", "ID", "NAME", "TYPE", "SCOPE",
                "LEVEL", "LINE", "OFFSET", "INIT");
    for (const auto& s : result.symbols.symbols()) {
        std::printf("%-4d %-14s %-8s %-6d %-6d %-6d %-6d %-5s\n", s.id, s.name.c_str(),
                    educ::type_name(s.type), s.scopeId, s.scopeLevel, s.declaredAt.line, s.offset,
                    s.initialized ? "yes" : "no");
    }
    std::cout << "\n=== SCOPES ===\n";
    for (const auto& scope : result.symbols.scopes()) {
        std::printf("scope %-3d level %-3d parent %-3d  %s (line %d)\n", scope.id, scope.level,
                    scope.parentId, scope.description.c_str(), scope.openedAt.line);
    }
    std::cout << "\n";
}

void printDiagnostics(const educ::CompileResult& result) {
    if (result.diagnostics.empty()) {
        return;
    }
    std::cout << "=== DIAGNOSTICS ===\n";
    for (const auto& d : result.diagnostics.all()) {
        std::cout << d.location.line << ":" << d.location.column << ": " << to_string(d.severity)
                  << " [" << to_string(d.kind) << "] " << d.message << "\n";
        if (!d.hint.empty()) {
            std::cout << "    hint: " << d.hint << "\n";
        }
    }
    std::cout << "\n";
}

}  // namespace

int main(int argc, char** argv) {
    Selection selection;
    educ::CompileOptions options;
    std::string path;
    std::string exampleId;
    bool listExamples = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            printUsage();
            return 0;
        } else if (arg == "--tokens") {
            selection.tokens = true;
        } else if (arg == "--ast") {
            selection.ast = true;
        } else if (arg == "--symbols") {
            selection.symbols = true;
        } else if (arg == "--tac") {
            selection.tac = true;
        } else if (arg == "--quads") {
            selection.quadruples = true;
        } else if (arg == "--triples") {
            selection.triples = true;
        } else if (arg == "--cfg") {
            selection.cfg = true;
        } else if (arg == "--opt") {
            selection.optimized = true;
        } else if (arg == "--target") {
            selection.target = true;
        } else if (arg == "--run") {
            selection.run = true;
            options.runProgram = true;
        } else if (arg == "--timings") {
            selection.timings = true;
        } else if (arg == "--json") {
            selection.jsonOutput = true;
        } else if (arg == "--no-optimize") {
            options.optimize = false;
        } else if (arg == "--no-fuse") {
            options.fuseComparisons = false;
        } else if (arg == "--registers") {
            if (i + 1 >= argc) {
                std::cerr << "educc: --registers needs a number\n";
                return 2;
            }
            options.registers = std::atoi(argv[++i]);
            if (options.registers < 1) {
                options.registers = 1;
            }
        } else if (arg == "--example") {
            if (i + 1 >= argc) {
                std::cerr << "educc: --example needs an id\n";
                return 2;
            }
            exampleId = argv[++i];
        } else if (arg == "--list-examples") {
            listExamples = true;
        } else if (!arg.empty() && arg[0] == '-') {
            std::cerr << "educc: unknown option '" << arg << "'\n";
            printUsage();
            return 2;
        } else {
            path = arg;
        }
    }

    if (listExamples) {
        for (const auto& e : educ::builtin_examples()) {
            std::printf("%-32s %s\n", e.id.c_str(), e.title.c_str());
        }
        return 0;
    }

    // --- read the program --------------------------------------------------
    std::string source;
    if (!exampleId.empty()) {
        const educ::Example* example = educ::find_example(exampleId);
        if (example == nullptr) {
            std::cerr << "educc: no example with id '" << exampleId
                      << "'. Try --list-examples.\n";
            return 2;
        }
        source = example->source;
    } else if (!path.empty()) {
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            std::cerr << "educc: cannot open '" << path << "'\n";
            return 2;
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        source = buffer.str();
    } else {
        printUsage();
        return 2;
    }

    if (!selection.any()) {
        selection.selectAll();
    }

    const educ::CompileResult result = educ::compile(source, options);

    if (selection.jsonOutput) {
        std::cout << educ::to_json(result).dump(2) << "\n";
        return result.success ? 0 : 1;
    }

    if (selection.tokens) {
        printTokens(result);
    }
    if (selection.ast && result.ast) {
        std::cout << "=== AST ===\n" << educ::ast_to_text(*result.ast) << "\n";
    }
    if (selection.symbols && result.stageReached >= educ::Stage::SemanticAnalysis) {
        printSymbols(result);
    }

    printDiagnostics(result);

    if (selection.tac && !result.tac.empty()) {
        std::cout << "=== THREE-ADDRESS CODE ===\n"
                  << educ::instructions_to_text(result.tac) << "\n";
    }
    if (selection.quadruples && !result.quadruples.empty()) {
        std::cout << "=== QUADRUPLES ===\n";
        std::printf("%-5s %-10s %-12s %-12s %-12s\n", "#", "OP", "ARG1", "ARG2", "RESULT");
        for (const auto& q : result.quadruples) {
            std::printf("%-5d %-10s %-12s %-12s %-12s\n", q.index, q.op.c_str(), q.arg1.c_str(),
                        q.arg2.c_str(), q.result.c_str());
        }
        std::cout << "\n";
    }
    if (selection.triples && !result.triples.empty()) {
        std::cout << "=== TRIPLES ===\n";
        std::printf("%-5s %-14s %-14s %-14s\n", "#", "OP", "ARG1", "ARG2");
        for (const auto& t : result.triples) {
            std::printf("(%-3d) %-14s %-14s %-14s\n", t.index, t.op.c_str(), t.arg1.c_str(),
                        t.arg2.c_str());
        }
        std::cout << "\n";
    }
    if (selection.cfg && !result.cfg.empty()) {
        std::cout << "=== CONTROL-FLOW GRAPH ===\n"
                  << educ::cfg_to_text(result.cfg, result.tac) << "\n";
    }
    if (selection.optimized && !result.optimizedTac.empty()) {
        std::cout << "=== OPTIMIZED TAC ===\n"
                  << educ::instructions_to_text(result.optimizedTac);
        std::printf("\ninstructions: %d -> %d  (%.1f%% fewer), %d sweep(s)\n",
                    result.optimizationStats.instructionsBefore,
                    result.optimizationStats.instructionsAfter,
                    result.optimizationStats.reductionPercent,
                    result.optimizationStats.iterations);
        if (!result.appliedPasses.empty()) {
            std::cout << "passes applied:";
            for (const auto& p : result.appliedPasses) {
                std::cout << " " << p;
            }
            std::cout << "\n";
        }
        if (!result.optimizationLog.empty()) {
            std::cout << "\n--- change log ---\n";
            for (const auto& c : result.optimizationLog) {
                std::cout << "[" << c.passDisplay << " #" << c.iteration << "] " << c.before
                          << (c.removed ? "   (removed)" : "   ->   " + c.after) << "\n      "
                          << c.explanation << "\n";
            }
        }
        std::cout << "\n";
    }
    if (selection.target && !result.target.instructions.empty()) {
        std::cout << "=== TARGET CODE ===\n"
                  << educ::target_to_text(result.target.instructions, true);
        std::printf("\nregisters used: %d, spills: %d, loads: %d, stores: %d\n",
                    result.target.registersUsed, result.target.spillCount,
                    result.target.loadCount, result.target.storeCount);
        std::cout << "\n";
    }
    if (selection.run && result.executed) {
        std::cout << "=== PROGRAM OUTPUT ===\n";
        for (const auto& line : result.execution.output) {
            std::cout << line << "\n";
        }
        if (!result.execution.ok) {
            std::cout << "runtime error: " << result.execution.error << "\n";
        }
        std::cout << "\n=== FINAL VARIABLES ===\n";
        for (const auto& v : result.execution.variables) {
            std::printf("%-16s %-8s %s\n", v.name.c_str(), v.type.c_str(), v.value.c_str());
        }
        if (!result.executionsAgree) {
            std::cout << "\nWARNING: the VM and the TAC interpreter disagree. "
                         "This is a compiler bug.\n";
        }
        std::cout << "\n";
    }
    if (selection.timings) {
        std::cout << "=== TIMINGS ===\n";
        for (const auto& t : result.timings) {
            std::printf("%-12s %8.3f ms  %s\n", t.phase.c_str(), t.milliseconds,
                        t.ok ? "ok" : "failed");
        }
        std::cout << "\n";
    }

    std::cout << (result.success ? "compilation succeeded" : "compilation failed")
              << " (stage reached: " << to_string(result.stageReached) << ")\n";
    return result.success ? 0 : 1;
}

// Robustness and fuzz tests.
//
// The compiler runs behind a public HTTP endpoint, so "never crash and never
// hang on any input" is a hard requirement, not a nicety. These tests feed it
// random bytes, truncated programs and adversarial shapes, each under a wall
// clock budget.
#include <gtest/gtest.h>

#include <chrono>
#include <random>
#include <string>
#include <vector>

#include "compiler/examples.hpp"
#include "compiler/pipeline.hpp"
#include "test_support.hpp"

using namespace educ;
using namespace educ::test;

namespace {

constexpr int kBudgetMs = 3000;

// Compiles `source` and fails the test if it takes too long. Any outcome is
// acceptable -- success, errors, warnings -- as long as it terminates.
void expectTerminates(const std::string& source, const char* label) {
    CompileOptions options;
    options.runProgram = true;
    options.executionStepLimit = 50000;  // a fuzz input must not run for long

    const auto start = std::chrono::steady_clock::now();
    const CompileResult result = compile(source, options);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();

    EXPECT_LT(ms, kBudgetMs) << label << " took " << ms << " ms";
    // A result object always comes back, whatever happened.
    EXPECT_GE(static_cast<int>(result.stageReached), static_cast<int>(Stage::None));
}

}  // namespace

// =============================================================================
//  Random input
// =============================================================================

TEST(Robustness, RandomPrintableBytes) {
    std::mt19937 rng(20240101);
    std::uniform_int_distribution<int> length(0, 400);
    std::uniform_int_distribution<int> byte(32, 126);

    for (int trial = 0; trial < 300; ++trial) {
        std::string source;
        const int n = length(rng);
        source.reserve(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i) {
            source.push_back(static_cast<char>(byte(rng)));
        }
        expectTerminates(source, "random printable bytes");
    }
}

TEST(Robustness, RandomBytesIncludingControlCharacters) {
    std::mt19937 rng(987654321);
    std::uniform_int_distribution<int> length(0, 200);
    std::uniform_int_distribution<int> byte(0, 255);

    for (int trial = 0; trial < 200; ++trial) {
        std::string source;
        const int n = length(rng);
        for (int i = 0; i < n; ++i) {
            source.push_back(static_cast<char>(byte(rng)));
        }
        expectTerminates(source, "random bytes");
    }
}

// Random sequences of real tokens are far more likely to reach deep parser
// paths than random characters are.
TEST(Robustness, RandomTokenSoup) {
    const char* tokens[] = {"int",  "float", "char", "bool",  "if",   "else", "while", "for",
                           "print", "true",  "false", "a",    "b",    "x",    "1",     "2",
                           "3.5",  "'c'",   "+",    "-",     "*",    "/",    "%",     "=",
                           "==",   "!=",    "<",    "<=",    ">",    ">=",   "&&",    "||",
                           "!",    "(",     ")",    "{",     "}",    ";",    ",",     "@"};
    const std::size_t count = sizeof(tokens) / sizeof(tokens[0]);

    std::mt19937 rng(42);
    std::uniform_int_distribution<std::size_t> pick(0, count - 1);
    std::uniform_int_distribution<int> length(1, 60);

    for (int trial = 0; trial < 400; ++trial) {
        std::string source;
        const int n = length(rng);
        for (int i = 0; i < n; ++i) {
            source += tokens[pick(rng)];
            source.push_back(' ');
        }
        expectTerminates(source, "token soup");
    }
}

// =============================================================================
//  Truncation -- every prefix of a valid program must behave
// =============================================================================

TEST(Robustness, EveryPrefixOfEveryExample) {
    for (const auto& example : builtin_examples()) {
        SCOPED_TRACE(example.id);
        const std::string& full = example.source;
        // Step through prefixes rather than testing all of them: the examples
        // are long enough that every byte would make the suite slow without
        // finding anything a coarser sweep misses.
        for (std::size_t n = 0; n <= full.size(); n += 7) {
            expectTerminates(full.substr(0, n), "truncated example");
        }
    }
}

// =============================================================================
//  Adversarial shapes
// =============================================================================

TEST(Robustness, PathologicalNesting) {
    const struct {
        const char* label;
        std::string source;
    } cases[] = {
        {"deep parens", std::string(2000, '(') + "1" + std::string(2000, ')') + ";"},
        {"unbalanced open parens", std::string(2000, '(')},
        {"unbalanced close parens", std::string(2000, ')')},
        {"deep braces", std::string(2000, '{') + std::string(2000, '}')},
        {"unbalanced open braces", std::string(2000, '{')},
        {"unbalanced close braces", std::string(2000, '}')},
        {"deep unary", std::string(2000, '!') + "true;"},
        {"deep negation", std::string(2000, '-') + "1;"},
        {"many semicolons", std::string(5000, ';')},
        {"long identifier", "int " + std::string(5000, 'a') + " = 1;"},
        {"long number", std::string(5000, '9') + ";"},
        {"long comment", "/*" + std::string(20000, 'x') + "*/ print(1);"},
        {"unterminated comment", "/*" + std::string(20000, 'x')},
        {"long string", "\"" + std::string(20000, 'x') + "\";"},
        {"many operators", std::string(2000, '+')},
        {"nested ifs", [] {
             std::string s;
             for (int i = 0; i < 300; ++i) {
                 s += "if (true) ";
             }
             s += "print(1);";
             return s;
         }()},
        {"nested blocks with content", [] {
             std::string s;
             for (int i = 0; i < 300; ++i) {
                 s += "{ int a" + std::to_string(i) + " = 1; ";
             }
             for (int i = 0; i < 300; ++i) {
                 s += "}";
             }
             return s;
         }()},
        {"long expression", [] {
             std::string s = "int a = 1";
             for (int i = 0; i < 2000; ++i) {
                 s += " + 1";
             }
             s += ";";
             return s;
         }()},
    };

    for (const auto& k : cases) {
        SCOPED_TRACE(k.label);
        expectTerminates(k.source, k.label);
    }
}

TEST(Robustness, ManyErrorsAreBoundedByTheDiagnosticLimit) {
    // 20 000 bad characters must not produce 20 000 diagnostics: the limit is
    // what keeps a single pasted binary file from exhausting memory.
    const std::string source(20000, '@');
    const CompileResult result = compile(source);
    EXPECT_LE(result.diagnostics.size(), 250u);
    EXPECT_FALSE(result.success);
}

TEST(Robustness, OversizedInputIsRejectedCleanly) {
    CompileOptions options;
    options.maxSourceBytes = 1024;
    const CompileResult result = compile(std::string(100000, 'a'), options);
    EXPECT_FALSE(result.success);
    EXPECT_TRUE(hasMessageContaining(result.diagnostics, "too large"));
    // Rejection happens before any phase runs, so nothing was parsed.
    EXPECT_TRUE(result.tokens.empty());
}

TEST(Robustness, LoopsAlwaysTerminateUnderTheStepLimit) {
    const char* loops[] = {
        "while (true) print(1);",
        "for (;;) print(1);",
        "int i = 0; while (i >= 0) { i = i + 1; }",
        "int i = 0; for (; i >= 0; ) { i = i + 1; }",
        "while (true) { while (true) { print(1); } }",
    };
    for (const char* source : loops) {
        SCOPED_TRACE(source);
        CompileOptions options;
        options.runProgram = true;
        options.executionStepLimit = 20000;

        const auto start = std::chrono::steady_clock::now();
        const CompileResult result = compile(source, options);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - start)
                            .count();
        EXPECT_LT(ms, kBudgetMs);
        EXPECT_TRUE(result.executed);
        EXPECT_FALSE(result.execution.ok);
        EXPECT_TRUE(result.execution.stepLimitExceeded);
    }
}

TEST(Robustness, EveryRegisterBudgetHandlesEveryExample) {
    for (const auto& example : builtin_examples()) {
        if (example.id.find("error") != std::string::npos) {
            continue;
        }
        for (const int registers : {1, 2, 3, 4, 8}) {
            SCOPED_TRACE(example.id + " with " + std::to_string(registers) + " registers");
            CompileOptions options;
            options.runProgram = true;
            options.registers = registers;
            const CompileResult result = compile(example.source, options);
            ASSERT_TRUE(result.success) << allMessages(result.diagnostics);
            EXPECT_TRUE(result.execution.ok) << result.execution.error;
            EXPECT_TRUE(result.executionsAgree)
                << "register budget " << registers << " changed the program's meaning";
        }
    }
}

TEST(Robustness, OptimizationPreservesExampleOutputAtEveryPassCombination) {
    // All 32 subsets of the five passes, on each valid example, each checked
    // against the unoptimized interpreter result.
    const PassKind kinds[] = {PassKind::ConstantFolding, PassKind::ConstantPropagation,
                              PassKind::AlgebraicSimplification,
                              PassKind::CommonSubexpressionElimination,
                              PassKind::DeadCodeElimination};

    for (const auto& example : builtin_examples()) {
        if (example.id.find("error") != std::string::npos) {
            continue;
        }
        CompileOptions reference;
        reference.optimize = false;
        reference.runProgram = true;
        const CompileResult baseline = compile(example.source, reference);
        ASSERT_TRUE(baseline.success) << example.id << "\n" << allMessages(baseline.diagnostics);
        ASSERT_TRUE(baseline.execution.ok) << baseline.execution.error;

        for (unsigned mask = 0; mask < 32u; ++mask) {
            SCOPED_TRACE(example.id + " mask " + std::to_string(mask));
            CompileOptions options;
            options.runProgram = true;
            options.optimizationOptions.disableAll();
            for (unsigned bit = 0; bit < 5u; ++bit) {
                if ((mask & (1u << bit)) != 0u) {
                    options.optimizationOptions.setEnabled(kinds[bit], true);
                }
            }
            const CompileResult result = compile(example.source, options);
            ASSERT_TRUE(result.success) << allMessages(result.diagnostics);
            ASSERT_TRUE(result.execution.ok) << result.execution.error;
            EXPECT_EQ(baseline.execution.output, result.execution.output);
            ASSERT_EQ(baseline.execution.variables.size(), result.execution.variables.size());
            for (std::size_t i = 0; i < baseline.execution.variables.size(); ++i) {
                EXPECT_EQ(baseline.execution.variables[i].value,
                          result.execution.variables[i].value)
                    << "variable '" << baseline.execution.variables[i].name << "'";
            }
        }
    }
}

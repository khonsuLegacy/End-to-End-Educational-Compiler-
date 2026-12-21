// Tests for the pipeline driver: the error policy (how far compilation gets
// after each class of error), timings, and the compile options.
#include <gtest/gtest.h>

#include <string>
#include <utility>

#include "compiler/examples.hpp"
#include "compiler/pipeline.hpp"
#include "test_support.hpp"

using namespace educ;
using namespace educ::test;

namespace {

bool hasPhase(const CompileResult& result, const std::string& phase) {
    for (const auto& t : result.timings) {
        if (t.phase == phase) {
            return true;
        }
    }
    return false;
}

}  // namespace

// =============================================================================
//  The error policy (docs/grammar.md section 4.3)
// =============================================================================

TEST(Pipeline, CleanProgramReachesCompletion) {
    const CompileResult r = compile("int a = 1; print(a);");
    EXPECT_TRUE(r.success) << allMessages(r.diagnostics);
    EXPECT_EQ(r.stageReached, Stage::Complete);
    EXPECT_FALSE(r.tokens.empty());
    EXPECT_NE(r.ast, nullptr);
    EXPECT_FALSE(r.tac.empty());
    EXPECT_FALSE(r.target.instructions.empty());
}

TEST(Pipeline, LexicalErrorStopsBeforeParsingButReturnsTokens) {
    const CompileResult r = compile("int a = @;");
    EXPECT_FALSE(r.success);
    EXPECT_EQ(r.stageReached, Stage::Lexing);
    EXPECT_FALSE(r.tokens.empty()) << "the Tokens tab must still have something to show";
    EXPECT_EQ(r.ast, nullptr);
    EXPECT_TRUE(r.tac.empty());
    EXPECT_TRUE(hasPhase(r, "lexer"));
    EXPECT_FALSE(hasPhase(r, "parser"));
}

TEST(Pipeline, SyntaxErrorStopsBeforeSemanticsButReturnsPartialAst) {
    const CompileResult r = compile("int a = 1\nint b = 2;");
    EXPECT_FALSE(r.success);
    EXPECT_EQ(r.stageReached, Stage::Parsing);
    EXPECT_FALSE(r.tokens.empty());
    EXPECT_NE(r.ast, nullptr) << "the partial tree is returned so the GUI can show progress";
    EXPECT_TRUE(r.tac.empty());
    EXPECT_TRUE(hasPhase(r, "parser"));
    EXPECT_FALSE(hasPhase(r, "semantic"));
}

TEST(Pipeline, SemanticErrorStopsBeforeIrButReturnsTheSymbolTable) {
    const CompileResult r = compile("int a = 1; print(ghost);");
    EXPECT_FALSE(r.success);
    EXPECT_EQ(r.stageReached, Stage::SemanticAnalysis);
    EXPECT_NE(r.ast, nullptr);
    EXPECT_FALSE(r.symbols.symbols().empty());
    EXPECT_TRUE(r.tac.empty());
    EXPECT_TRUE(hasPhase(r, "semantic"));
    EXPECT_FALSE(hasPhase(r, "ir"));
}

TEST(Pipeline, WarningsDoNotStopAnything) {
    const CompileResult r = compile("int a; print(a);");
    EXPECT_TRUE(r.success) << allMessages(r.diagnostics);
    EXPECT_EQ(r.stageReached, Stage::Complete);
    EXPECT_EQ(r.diagnostics.countWarnings(), 1u);
    EXPECT_FALSE(r.target.instructions.empty());
}

TEST(Pipeline, DiagnosticsAreSortedBySourcePosition) {
    const CompileResult r = compile("int x = 1;\nprint(zzz);\nprint(aaa);");
    ASSERT_GE(r.diagnostics.all().size(), 2u);
    for (std::size_t i = 1; i < r.diagnostics.all().size(); ++i) {
        const auto& previous = r.diagnostics.all()[i - 1].location;
        const auto& current = r.diagnostics.all()[i].location;
        EXPECT_TRUE(previous < current || previous == current)
            << "diagnostics must read top-to-bottom";
    }
}

// =============================================================================
//  Phases and timings
// =============================================================================

TEST(Pipeline, RecordsATimingForEveryPhaseThatRan) {
    const CompileResult r = compile("int a = 1; print(a);");
    for (const char* phase : {"lexer", "parser", "semantic", "ir", "optimizer", "codegen"}) {
        EXPECT_TRUE(hasPhase(r, phase)) << phase;
    }
    for (const auto& t : r.timings) {
        EXPECT_TRUE(t.ran);
        EXPECT_GE(t.milliseconds, 0.0);
    }
}

TEST(Pipeline, DerivedViewsAreAlwaysPopulatedTogether) {
    const CompileResult r = compile("int a; int b = 1; int c = 2; int d = 3; a = b + c * d;");
    ASSERT_TRUE(r.success) << allMessages(r.diagnostics);
    EXPECT_EQ(r.quadruples.size(), r.tac.size());
    EXPECT_EQ(r.triples.size(), r.tac.size());
    EXPECT_FALSE(r.cfg.empty());
    EXPECT_FALSE(r.optimizedCfg.empty());
}

// =============================================================================
//  Options
// =============================================================================

TEST(Pipeline, OptimizationCanBeDisabled) {
    CompileOptions options;
    options.optimize = false;
    const CompileResult r = compile("int a; a = 2 * 3;", options);
    ASSERT_TRUE(r.success) << allMessages(r.diagnostics);
    // With the optimizer off, the "optimized" listing is the original, so the
    // GUI's side-by-side view still has two columns.
    EXPECT_EQ(r.optimizedTac.size(), r.tac.size());
    EXPECT_TRUE(r.optimizationLog.empty());
    EXPECT_TRUE(r.appliedPasses.empty());
}

TEST(Pipeline, SelectedPassesOnly) {
    CompileOptions options;
    options.optimizationOptions.disableAll();
    options.optimizationOptions.setEnabled(PassKind::ConstantFolding, true);
    const CompileResult r = compile("int x = 3; int r; r = x * 1; int f; f = 2 * 3;", options);
    ASSERT_TRUE(r.success) << allMessages(r.diagnostics);
    for (const auto& change : r.optimizationLog) {
        EXPECT_EQ(change.pass, "constant-folding");
    }
}

TEST(Pipeline, RegisterCountIsRespectedAndClamped) {
    CompileOptions options;
    options.registers = 0;  // clamped up to 1
    const CompileResult r = compile("int a; int b; int c; a = b + c; print(a);", options);
    ASSERT_TRUE(r.success) << allMessages(r.diagnostics);
    EXPECT_LE(r.target.registersUsed, 1);
}

TEST(Pipeline, RunProgramExecutesAndCrossChecks) {
    CompileOptions options;
    options.runProgram = true;
    const CompileResult r = compile("int s = 0; for (int i = 1; i <= 4; i = i + 1) s = s + i;"
                                    "print(s);",
                                    options);
    ASSERT_TRUE(r.success) << allMessages(r.diagnostics);
    EXPECT_TRUE(r.executed);
    ASSERT_TRUE(r.execution.ok) << r.execution.error;
    EXPECT_EQ(r.execution.joinedOutput(), "10");
    // The pipeline also runs the unoptimized TAC and compares. Agreement is the
    // project's main correctness claim.
    EXPECT_TRUE(r.executionsAgree);
    EXPECT_EQ(r.execution.output, r.tacExecution.output);
}

TEST(Pipeline, RunProgramIsOffByDefault) {
    const CompileResult r = compile("print(1);");
    EXPECT_FALSE(r.executed);
}

TEST(Pipeline, RuntimeErrorIsReportedAsADiagnostic) {
    CompileOptions options;
    options.runProgram = true;
    const CompileResult r = compile("int z = 0; int n = 10; print(n / z);", options);
    EXPECT_FALSE(r.execution.ok);
    EXPECT_FALSE(r.success) << "a failed run must not report success";
    EXPECT_TRUE(hasMessageContaining(r.diagnostics, "division by zero"));
}

TEST(Pipeline, InfiniteLoopIsStoppedByTheStepLimit) {
    CompileOptions options;
    options.runProgram = true;
    options.executionStepLimit = 5000;
    const CompileResult r = compile("while (true) print(1);", options);
    EXPECT_TRUE(r.executed);
    EXPECT_FALSE(r.execution.ok);
    EXPECT_TRUE(r.execution.stepLimitExceeded);
}

// =============================================================================
//  Input guards
// =============================================================================

TEST(Pipeline, RejectsOversizedSource) {
    CompileOptions options;
    options.maxSourceBytes = 64;
    const CompileResult r = compile(std::string(1000, ' ') + "print(1);", options);
    EXPECT_FALSE(r.success);
    EXPECT_EQ(r.stageReached, Stage::None);
    EXPECT_TRUE(hasMessageContaining(r.diagnostics, "too large"));
}

TEST(Pipeline, EmptySourceCompilesToAnEmptyProgram) {
    const CompileResult r = compile("");
    EXPECT_TRUE(r.success) << allMessages(r.diagnostics);
    EXPECT_EQ(r.stageReached, Stage::Complete);
    EXPECT_TRUE(r.tac.empty());
    // Even an empty program gets a HALT, so the Target Code tab is never blank.
    ASSERT_FALSE(r.target.instructions.empty());
}

TEST(Pipeline, CommentOnlySourceCompiles) {
    const CompileResult r = compile("// nothing to do\n/* really */\n");
    EXPECT_TRUE(r.success) << allMessages(r.diagnostics);
}

// =============================================================================
//  Every built-in example behaves as its name promises
// =============================================================================

TEST(Pipeline, BuiltInExamplesAreNonEmptyAndWellFormed) {
    ASSERT_GE(builtin_examples().size(), 15u) << "the specification asks for at least 15";
    for (const auto& e : builtin_examples()) {
        SCOPED_TRACE(e.id);
        EXPECT_FALSE(e.id.empty());
        EXPECT_FALSE(e.title.empty()) << "missing a '// title:' header line";
        EXPECT_FALSE(e.description.empty()) << "missing a '// description:' header line";
        EXPECT_FALSE(e.source.empty());
    }
}

TEST(Pipeline, ExamplesNamedErrorFailAndTheRestSucceed) {
    for (const auto& e : builtin_examples()) {
        SCOPED_TRACE(e.id);
        CompileOptions options;
        options.runProgram = e.id.find("error") == std::string::npos;
        const CompileResult r = compile(e.source, options);

        if (e.id.find("error") != std::string::npos) {
            EXPECT_FALSE(r.success) << "an example named '...error...' must not compile";
            EXPECT_TRUE(r.diagnostics.hasErrors());
            for (const auto& d : r.diagnostics.all()) {
                EXPECT_FALSE(d.message.empty());
                EXPECT_GT(d.location.line, 0);
                EXPECT_GT(d.location.column, 0);
            }
        } else {
            EXPECT_TRUE(r.success) << allMessages(r.diagnostics);
            EXPECT_EQ(r.stageReached, Stage::Complete);
            EXPECT_TRUE(r.execution.ok) << r.execution.error;
            EXPECT_TRUE(r.executionsAgree)
                << "the VM and the TAC interpreter disagree on this example";
        }
    }
}

TEST(Pipeline, OptimizationExamplesActuallyTriggerTheirPass) {
    // Each of these examples exists to demonstrate one technique, so each must
    // actually apply it -- otherwise the GUI would show an empty change log.
    const std::pair<const char*, const char*> expectations[] = {
        {"08-constant-folding", "constant-folding"},
        {"09-constant-propagation", "constant-propagation"},
        {"10-common-subexpression", "common-subexpression-elimination"},
        {"11-dead-code", "dead-code-elimination"},
        {"12-algebraic-identities", "algebraic-simplification"},
    };

    for (const auto& expectation : expectations) {
        SCOPED_TRACE(expectation.first);
        const Example* example = find_example(expectation.first);
        ASSERT_NE(example, nullptr);
        const CompileResult r = compile(example->source);
        ASSERT_TRUE(r.success) << allMessages(r.diagnostics);

        bool found = false;
        for (const auto& pass : r.appliedPasses) {
            if (pass == expectation.second) {
                found = true;
            }
        }
        EXPECT_TRUE(found) << "expected " << expectation.second << " to fire";
        EXPECT_FALSE(r.optimizationLog.empty());
    }
}

TEST(Pipeline, AllFiveOptimizationsFireOnTheCombinedExample) {
    const Example* example = find_example("18-everything");
    ASSERT_NE(example, nullptr);
    const CompileResult r = compile(example->source);
    ASSERT_TRUE(r.success) << allMessages(r.diagnostics);

    for (const char* pass : {"constant-folding", "constant-propagation",
                             "algebraic-simplification", "common-subexpression-elimination",
                             "dead-code-elimination"}) {
        bool found = false;
        for (const auto& applied : r.appliedPasses) {
            if (applied == pass) {
                found = true;
            }
        }
        EXPECT_TRUE(found) << pass << " did not fire on 18-everything";
    }
}

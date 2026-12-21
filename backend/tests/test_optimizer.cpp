// Unit tests for the five optimization passes: each pass alone, the passes
// combined, and -- most importantly -- semantic preservation, checked by
// running the unoptimized and optimized IR through the interpreter.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "compiler/interpreter.hpp"
#include "compiler/irgen.hpp"
#include "compiler/optimizer.hpp"
#include "compiler/semantic.hpp"
#include "test_support.hpp"

using namespace educ;
using namespace educ::test;

namespace {

struct Compiled {
    Diagnostics diag;
    ProgramPtr program;
    SymbolTable table;
    InstructionList ir;
};

Compiled compileIr(const std::string& source) {
    Compiled c{Diagnostics{}, nullptr, SymbolTable{}, {}};
    c.program = parseSource(source, c.diag);
    SemanticAnalyzer analyzer(c.diag);
    analyzer.analyze(*c.program);
    EXPECT_FALSE(c.diag.hasErrors()) << allMessages(c.diag);
    c.table = analyzer.symbolTable();
    IrGenerator generator(analyzer.symbolTable());
    c.ir = generator.generate(*c.program);
    return c;
}

// Options with exactly one pass enabled, so a test can attribute a rewrite.
OptimizationOptions only(PassKind kind) {
    OptimizationOptions options;
    options.disableAll();
    options.setEnabled(kind, true);
    return options;
}

bool logMentions(const OptimizationResult& r, const std::string& needle) {
    for (const auto& c : r.log) {
        if (c.before.find(needle) != std::string::npos ||
            c.after.find(needle) != std::string::npos ||
            c.explanation.find(needle) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool applied(const OptimizationResult& r, PassKind kind) {
    const std::string name = pass_name(kind);
    for (const auto& p : r.appliedPasses) {
        if (p == name) {
            return true;
        }
    }
    return false;
}

std::string irText(const InstructionList& ir) { return instructions_to_text(ir); }

// The project's central guarantee, as an assertion.
void expectSemanticsPreserved(const std::string& source) {
    Compiled c = compileIr(source);
    const OptimizationResult r = optimize(c.ir, OptimizationOptions{});

    const ExecutionResult before = interpret(c.ir, &c.table);
    const ExecutionResult after = interpret(r.optimized, &c.table);

    ASSERT_TRUE(before.ok) << "unoptimized run failed: " << before.error;
    ASSERT_TRUE(after.ok) << "optimized run failed: " << after.error << "\n"
                          << irText(r.optimized);

    EXPECT_EQ(before.output, after.output)
        << "printed output differs after optimization\n--- before ---\n"
        << irText(c.ir) << "--- after ---\n"
        << irText(r.optimized);

    ASSERT_EQ(before.variables.size(), after.variables.size());
    for (std::size_t i = 0; i < before.variables.size(); ++i) {
        EXPECT_EQ(before.variables[i].name, after.variables[i].name);
        EXPECT_EQ(before.variables[i].value, after.variables[i].value)
            << "variable '" << before.variables[i].name << "' differs\n--- before ---\n"
            << irText(c.ir) << "--- after ---\n"
            << irText(r.optimized);
    }
}

}  // namespace

// =============================================================================
//  Pass 1 -- constant folding
// =============================================================================

TEST(ConstantFolding, FoldsArithmeticOnConstants) {
    Compiled c = compileIr("int a; a = 2 * 3;");
    const OptimizationResult r = optimize(c.ir, only(PassKind::ConstantFolding));
    EXPECT_TRUE(applied(r, PassKind::ConstantFolding));
    EXPECT_NE(irText(r.optimized).find("t1 = 6"), std::string::npos) << irText(r.optimized);
}

TEST(ConstantFolding, FoldsEachArithmeticOperator) {
    struct Case {
        const char* source;
        const char* expected;
    };
    const Case cases[] = {
        {"int a; a = 2 + 3;", "t1 = 5"},  {"int a; a = 7 - 2;", "t1 = 5"},
        {"int a; a = 4 * 5;", "t1 = 20"}, {"int a; a = 9 / 3;", "t1 = 3"},
        {"int a; a = 9 % 4;", "t1 = 1"},
    };
    for (const Case& k : cases) {
        Compiled c = compileIr(k.source);
        const OptimizationResult r = optimize(c.ir, only(PassKind::ConstantFolding));
        EXPECT_NE(irText(r.optimized).find(k.expected), std::string::npos)
            << k.source << "\n" << irText(r.optimized);
    }
}

TEST(ConstantFolding, FoldsFloatArithmetic) {
    Compiled c = compileIr("float x; x = 1.5 * 2.0;");
    const OptimizationResult r = optimize(c.ir, only(PassKind::ConstantFolding));
    EXPECT_NE(irText(r.optimized).find("t1 = 3.0"), std::string::npos) << irText(r.optimized);
}

TEST(ConstantFolding, FoldsRelationalAndEqualityOperators) {
    Compiled c = compileIr("bool a; bool b; a = 2 < 3; b = 2 == 3;");
    const OptimizationResult r = optimize(c.ir, only(PassKind::ConstantFolding));
    const std::string text = irText(r.optimized);
    EXPECT_NE(text.find("= true"), std::string::npos) << text;
    EXPECT_NE(text.find("= false"), std::string::npos) << text;
}

TEST(ConstantFolding, FoldsUnaryOperators) {
    Compiled c = compileIr("int a; bool b; a = -(5); b = !(true);");
    const OptimizationResult r = optimize(c.ir, only(PassKind::ConstantFolding));
    const std::string text = irText(r.optimized);
    EXPECT_NE(text.find("= -5"), std::string::npos) << text;
    EXPECT_NE(text.find("= false"), std::string::npos) << text;
}

// The specification's explicit requirement, and a genuine correctness trap.
TEST(ConstantFolding, RefusesToFoldDivisionByZero) {
    // The semantic analyzer never sees this zero: constant propagation creates
    // it. If the folder evaluated it, the compiler would have to invent an
    // answer for an undefined operation.
    Compiled c = compileIr("int z = 0; int n = 10; int q; q = n / z;");
    OptimizationOptions options;  // all passes, so propagation really does run
    const OptimizationResult r = optimize(c.ir, options);
    const std::string text = irText(r.optimized);
    EXPECT_NE(text.find("/ 0"), std::string::npos)
        << "the division must survive to run time\n" << text;
}

TEST(ConstantFolding, RefusesToFoldModuloByZero) {
    Compiled c = compileIr("int z = 0; int n = 10; int q; q = n % z;");
    const OptimizationResult r = optimize(c.ir, OptimizationOptions{});
    EXPECT_NE(irText(r.optimized).find("% 0"), std::string::npos) << irText(r.optimized);
}

TEST(ConstantFolding, LogsAnExplanation) {
    Compiled c = compileIr("int a; a = 2 * 3;");
    const OptimizationResult r = optimize(c.ir, only(PassKind::ConstantFolding));
    ASSERT_FALSE(r.log.empty());
    EXPECT_EQ(r.log[0].pass, "constant-folding");
    EXPECT_EQ(r.log[0].before, "t1 = 2 * 3");
    EXPECT_EQ(r.log[0].after, "t1 = 6");
    EXPECT_FALSE(r.log[0].explanation.empty());
}

// =============================================================================
//  Pass 2 -- constant propagation
// =============================================================================

TEST(ConstantPropagation, SubstitutesAKnownConstant) {
    Compiled c = compileIr("int x = 5; int y; y = x + 1;");
    const OptimizationResult r = optimize(c.ir, only(PassKind::ConstantPropagation));
    EXPECT_TRUE(applied(r, PassKind::ConstantPropagation));
    EXPECT_NE(irText(r.optimized).find("t1 = 5 + 1"), std::string::npos) << irText(r.optimized);
}

TEST(ConstantPropagation, StopsAtBasicBlockBoundaries) {
    // The whole point of (a) in the header: after the label, control may have
    // arrived from the branch, so x is not known to be 1.
    Compiled c = compileIr(R"(
int x = 1;
bool c = true;
if (c) { x = 2; }
int y;
y = x + 1;
)");
    const OptimizationResult r = optimize(c.ir, only(PassKind::ConstantPropagation));
    const std::string text = irText(r.optimized);
    EXPECT_EQ(text.find("t1 = 1 + 1"), std::string::npos)
        << "x must NOT be propagated across the join point\n" << text;
    EXPECT_NE(text.find("x + 1"), std::string::npos) << text;
}

TEST(ConstantPropagation, InvalidatesOnRedefinition) {
    Compiled c = compileIr("int x = 1; int y; x = 2; y = x;");
    const OptimizationResult r = optimize(c.ir, only(PassKind::ConstantPropagation));
    const std::string text = irText(r.optimized);
    EXPECT_NE(text.find("y = 2"), std::string::npos) << text;
    EXPECT_EQ(text.find("y = 1"), std::string::npos) << text;
}

TEST(ConstantPropagation, NeverRewritesAJumpTarget) {
    Compiled c = compileIr("int n = 3; while (n > 0) n = n - 1;");
    const OptimizationResult r = optimize(c.ir, only(PassKind::ConstantPropagation));
    for (const auto& in : r.optimized) {
        if (in.op == TacOp::Goto) {
            EXPECT_EQ(in.arg1.kind, Addr::Kind::Label);
        }
        if (in.op == TacOp::IfGoto || in.op == TacOp::IfFalseGoto) {
            EXPECT_EQ(in.arg2.kind, Addr::Kind::Label);
        }
    }
}

// =============================================================================
//  Pass 3 -- algebraic simplification
// =============================================================================

TEST(AlgebraicSimplification, EachIdentity) {
    struct Case {
        const char* source;
        const char* expectedFragment;
        const char* label;
    };
    const Case cases[] = {
        {"int x = 3; int r; r = x * 1;", "t1 = x", "x * 1 = x"},
        {"int x = 3; int r; r = 1 * x;", "t1 = x", "1 * x = x"},
        {"int x = 3; int r; r = x + 0;", "t1 = x", "x + 0 = x"},
        {"int x = 3; int r; r = 0 + x;", "t1 = x", "0 + x = x"},
        {"int x = 3; int r; r = x - 0;", "t1 = x", "x - 0 = x"},
        {"int x = 3; int r; r = x * 0;", "t1 = 0", "x * 0 = 0"},
        {"int x = 3; int r; r = x / 1;", "t1 = x", "x / 1 = x"},
        {"int x = 3; int r; r = x - x;", "t1 = 0", "x - x = 0"},
        {"int x = 3; int r; r = x % 1;", "t1 = 0", "x % 1 = 0"},
    };
    for (const Case& k : cases) {
        Compiled c = compileIr(k.source);
        const OptimizationResult r = optimize(c.ir, only(PassKind::AlgebraicSimplification));
        EXPECT_NE(irText(r.optimized).find(k.expectedFragment), std::string::npos)
            << k.label << "\n" << irText(r.optimized);
        EXPECT_TRUE(applied(r, PassKind::AlgebraicSimplification)) << k.label;
    }
}

// x / x is unsafe when x is zero, so it must be left alone.
TEST(AlgebraicSimplification, DoesNotSimplifyXDividedByX) {
    Compiled c = compileIr("int x = 0; int r; r = x / x;");
    const OptimizationResult r = optimize(c.ir, only(PassKind::AlgebraicSimplification));
    EXPECT_NE(irText(r.optimized).find("x / x"), std::string::npos) << irText(r.optimized);
}

TEST(AlgebraicSimplification, DoesNotTouchComparisons) {
    Compiled c = compileIr("int x = 3; bool b; b = x > 0;");
    const OptimizationResult r = optimize(c.ir, only(PassKind::AlgebraicSimplification));
    EXPECT_NE(irText(r.optimized).find("x > 0"), std::string::npos) << irText(r.optimized);
}

TEST(StrengthReduction, IsOptInAndRewritesMultiplicationByTwo) {
    Compiled c = compileIr("int x = 3; int r; r = x * 2;");

    const OptimizationResult off = optimize(c.ir, only(PassKind::AlgebraicSimplification));
    EXPECT_NE(irText(off.optimized).find("x * 2"), std::string::npos)
        << "strength reduction must be off by default";

    const OptimizationResult on = optimize(c.ir, only(PassKind::StrengthReduction));
    EXPECT_NE(irText(on.optimized).find("x + x"), std::string::npos) << irText(on.optimized);
}

// =============================================================================
//  Pass 4 -- common subexpression elimination
// =============================================================================

TEST(Cse, ReusesARepeatedExpression) {
    Compiled c = compileIr("int b = 2; int c = 3; int x; int y; x = b * c; y = b * c;");
    const OptimizationResult r = optimize(c.ir, only(PassKind::CommonSubexpressionElimination));
    EXPECT_TRUE(applied(r, PassKind::CommonSubexpressionElimination));
    // The second multiplication becomes a copy of the first result.
    const std::string text = irText(r.optimized);
    int multiplications = 0;
    for (const auto& in : r.optimized) {
        if (in.op == TacOp::Mul) {
            ++multiplications;
        }
    }
    EXPECT_EQ(multiplications, 1) << text;
}

TEST(Cse, InvalidatesWhenAnOperandIsRedefined) {
    // After `b = 9`, `b * c` is a different expression and must be recomputed.
    Compiled c = compileIr("int b = 2; int c = 3; int x; int y; x = b * c; b = 9; y = b * c;");
    const OptimizationResult r = optimize(c.ir, only(PassKind::CommonSubexpressionElimination));
    int multiplications = 0;
    for (const auto& in : r.optimized) {
        if (in.op == TacOp::Mul) {
            ++multiplications;
        }
    }
    EXPECT_EQ(multiplications, 2) << irText(r.optimized);
}

TEST(Cse, DoesNotReachAcrossBasicBlocks) {
    Compiled c = compileIr(R"(
int b = 2;
int c = 3;
int x;
int y;
x = b * c;
if (b > 0) { y = b * c; }
)");
    const OptimizationResult r = optimize(c.ir, only(PassKind::CommonSubexpressionElimination));
    int multiplications = 0;
    for (const auto& in : r.optimized) {
        if (in.op == TacOp::Mul) {
            ++multiplications;
        }
    }
    EXPECT_EQ(multiplications, 2)
        << "CSE is local to a basic block\n" << irText(r.optimized);
}

TEST(Cse, LeavesDivisionAlone) {
    // Division can trap, so it is excluded from the available-expression table.
    Compiled c = compileIr("int b = 6; int c = 3; int x; int y; x = b / c; y = b / c;");
    const OptimizationResult r = optimize(c.ir, only(PassKind::CommonSubexpressionElimination));
    int divisions = 0;
    for (const auto& in : r.optimized) {
        if (in.op == TacOp::Div) {
            ++divisions;
        }
    }
    EXPECT_EQ(divisions, 2) << irText(r.optimized);
}

// =============================================================================
//  Pass 5 -- dead code elimination
// =============================================================================

TEST(Dce, RemovesAnUnusedTemporary) {
    InstructionList ir;
    Instruction dead;
    dead.op = TacOp::Add;
    dead.result = Addr::temp("t1", Type::Int);
    dead.arg1 = Addr::constInt(1);
    dead.arg2 = Addr::constInt(2);
    dead.type = Type::Int;
    ir.push_back(dead);

    Instruction keep;
    keep.op = TacOp::Print;
    keep.arg1 = Addr::constInt(9);
    keep.type = Type::Int;
    ir.push_back(keep);
    renumber(ir);

    const OptimizationResult r = optimize(ir, only(PassKind::DeadCodeElimination));
    EXPECT_TRUE(applied(r, PassKind::DeadCodeElimination));
    ASSERT_EQ(r.optimized.size(), 1u);
    EXPECT_EQ(r.optimized[0].op, TacOp::Print);
}

TEST(Dce, KeepsPrint) {
    Compiled c = compileIr("print(1); print(2);");
    const OptimizationResult r = optimize(c.ir, OptimizationOptions{});
    int prints = 0;
    for (const auto& in : r.optimized) {
        if (in.op == TacOp::Print) {
            ++prints;
        }
    }
    EXPECT_EQ(prints, 2);
}

// (c) from the header: a store to a declared variable is never removed.
TEST(Dce, NeverRemovesAStoreToADeclaredVariable) {
    Compiled c = compileIr("int unused; unused = 42; print(1);");
    const OptimizationResult r = optimize(c.ir, OptimizationOptions{});
    EXPECT_NE(irText(r.optimized).find("unused = 42"), std::string::npos)
        << "user variables are live at program exit\n" << irText(r.optimized);
}

TEST(Dce, RemovesUnreachableCodeAfterAnUnconditionalJump) {
    InstructionList ir;
    Instruction jump;
    jump.op = TacOp::Goto;
    jump.arg1 = Addr::label("L1");
    ir.push_back(jump);

    Instruction unreachable;
    unreachable.op = TacOp::Print;
    unreachable.arg1 = Addr::constInt(99);
    unreachable.type = Type::Int;
    ir.push_back(unreachable);

    Instruction label;
    label.op = TacOp::Label;
    label.arg1 = Addr::label("L1");
    ir.push_back(label);

    Instruction after;
    after.op = TacOp::Print;
    after.arg1 = Addr::constInt(1);
    after.type = Type::Int;
    ir.push_back(after);
    renumber(ir);

    const OptimizationResult r = optimize(ir, only(PassKind::DeadCodeElimination));
    EXPECT_EQ(irText(r.optimized).find("print 99"), std::string::npos) << irText(r.optimized);
    EXPECT_NE(irText(r.optimized).find("print 1"), std::string::npos) << irText(r.optimized);
}

TEST(Dce, RemovesAJumpToTheNextInstruction) {
    Compiled c = compileIr("bool p = true; bool q = false; bool r = p && q;");
    const OptimizationResult r = optimize(c.ir, only(PassKind::DeadCodeElimination));
    // The short-circuit sequence contains `goto L2` immediately before `L2:`
    // only in some shapes; what must hold universally is that no such pair
    // survives.
    for (std::size_t i = 0; i + 1 < r.optimized.size(); ++i) {
        if (r.optimized[i].op == TacOp::Goto && r.optimized[i + 1].op == TacOp::Label) {
            EXPECT_NE(r.optimized[i].arg1.name, r.optimized[i + 1].arg1.name)
                << irText(r.optimized);
        }
    }
}

TEST(Dce, KeepsADivisionEvenWhenItsResultIsUnused) {
    InstructionList ir;
    Instruction div;
    div.op = TacOp::Div;
    div.result = Addr::temp("t1", Type::Int);
    div.arg1 = Addr::var("n", Type::Int, 0);
    div.arg2 = Addr::var("z", Type::Int, 1);
    div.type = Type::Int;
    ir.push_back(div);
    renumber(ir);

    const OptimizationResult r = optimize(ir, only(PassKind::DeadCodeElimination));
    EXPECT_EQ(r.optimized.size(), 1u)
        << "a division may fault, so it must survive even unused";
}

// =============================================================================
//  The passes working together
// =============================================================================

TEST(Optimizer, PassesFeedEachOtherToAFixedPoint) {
    // Propagation makes folding possible, which makes more propagation
    // possible, and dead-code elimination then clears the leftovers.
    Compiled c = compileIr("int x = 2; int y; int z; y = x * 3; z = y + 4; print(z);");
    const OptimizationResult r = optimize(c.ir, OptimizationOptions{});
    const ExecutionResult run = interpret(r.optimized, &c.table);
    ASSERT_TRUE(run.ok) << run.error;
    EXPECT_EQ(run.joinedOutput(), "10");
    EXPECT_NE(irText(r.optimized).find("print 10"), std::string::npos) << irText(r.optimized);
    EXPECT_GT(r.stats.iterations, 1);
}

TEST(Optimizer, ReportsStatistics) {
    Compiled c = compileIr("int a; a = 2 * 3 + 4 * 5;");
    const OptimizationResult r = optimize(c.ir, OptimizationOptions{});
    EXPECT_GT(r.stats.instructionsBefore, 0);
    EXPECT_LE(r.stats.instructionsAfter, r.stats.instructionsBefore);
    EXPECT_GE(r.stats.reductionPercent, 0.0);
    EXPECT_FALSE(r.stats.iterationLimitReached);
}

// The specification is explicit about this one.
TEST(Optimizer, ReportsOnlyPassesThatActuallyChangedSomething) {
    // Nothing here is foldable, simplifiable or redundant.
    Compiled c = compileIr("int a = 1; int b = 2; print(a + b);");
    const OptimizationResult r = optimize(c.ir, OptimizationOptions{});
    for (const std::string& p : r.appliedPasses) {
        EXPECT_GT(r.stats.changesPerPass.at(p), 0) << p;
    }
    EXPECT_EQ(std::count(r.appliedPasses.begin(), r.appliedPasses.end(),
                         std::string("algebraic-simplification")),
              0);
}

TEST(Optimizer, DisabledPassesDoNothing) {
    Compiled c = compileIr("int a; a = 2 * 3;");
    OptimizationOptions options;
    options.disableAll();
    const OptimizationResult r = optimize(c.ir, options);
    EXPECT_EQ(r.optimized.size(), c.ir.size());
    EXPECT_TRUE(r.log.empty());
    EXPECT_TRUE(r.appliedPasses.empty());
}

TEST(Optimizer, PassNamesRoundTrip) {
    const PassKind kinds[] = {PassKind::ConstantFolding,
                              PassKind::ConstantPropagation,
                              PassKind::AlgebraicSimplification,
                              PassKind::CommonSubexpressionElimination,
                              PassKind::DeadCodeElimination,
                              PassKind::StrengthReduction};
    for (PassKind k : kinds) {
        PassKind parsed{};
        ASSERT_TRUE(pass_kind_from_name(pass_name(k), parsed)) << pass_name(k);
        EXPECT_EQ(parsed, k);
    }
    PassKind ignored{};
    EXPECT_FALSE(pass_kind_from_name("not-a-pass", ignored));
}

TEST(Optimizer, HandlesEmptyInput) {
    const OptimizationResult r = optimize({}, OptimizationOptions{});
    EXPECT_TRUE(r.optimized.empty());
    EXPECT_EQ(r.stats.instructionsBefore, 0);
    EXPECT_EQ(r.stats.reductionPercent, 0.0);
}

// =============================================================================
//  Semantic preservation -- the guarantee the whole optimizer rests on
// =============================================================================

TEST(SemanticPreservation, AcrossRepresentativePrograms) {
    const char* programs[] = {
        // arithmetic and precedence
        "int a; int b = 2; int c = 3; int d = 4; a = b + c * d; print(a);",
        // constant-heavy, maximally foldable
        "int a; a = 2 * 3 + 4 * 5 - 6 / 2; print(a);",
        // propagation chains
        "int x = 2; int y; int z; y = x * 3; z = y + 4; print(z);",
        // algebraic identities
        "int x = 7; int r; r = x * 1 + 0 - 0; print(r);",
        // common subexpressions
        "int b = 2; int c = 3; int x; int y; x = b * c; y = b * c; print(x + y);",
        // dead temporaries
        "int a = 1; int unused; unused = a + a + a; print(a);",
        // if / else
        "int n = 5; if (n > 3) { print(1); } else { print(2); }",
        // while
        "int n = 5; int s = 0; while (n > 0) { s = s + n; n = n - 1; } print(s);",
        // for
        "int s = 0; for (int i = 1; i <= 5; i = i + 1) { s = s + i; } print(s);",
        // nested loops and branches
        "int t = 0; for (int i = 1; i <= 3; i = i + 1) { for (int j = 1; j <= 3; j = j + 1) {"
        " if (i == j) { t = t + 10; } else { t = t + 1; } } } print(t);",
        // short-circuit logic
        "int z = 0; if (z > 0 && 10 / z > 1) { print(1); } else { print(2); }",
        "int z = 0; if (z == 0 || 10 / z > 1) { print(1); } else { print(2); }",
        // mixed types and widening
        "int i = 3; float f = 1.5; float r = i + f; print(r);",
        // char and bool
        "char c = 'A'; bool b = c == 'A'; if (b) { print(c); } else { print('x'); }",
        // shadowing
        "int x = 1; { int x = 2; print(x); } print(x);",
        // gcd
        "int a = 48; int b = 18; while (b != 0) { int t = b; b = a % b; a = t; } print(a);",
        // a branch that folding proves is never taken
        "if (2 > 3) { print(1); } else { print(2); }",
        // everything at once
        "int a = 4; int b = 0; int c; c = a * 1 + b * 0; int d; d = a * a; int e; e = a * a;"
        " print(c + d + e);",
    };

    for (const char* source : programs) {
        SCOPED_TRACE(source);
        expectSemanticsPreserved(source);
    }
}

TEST(SemanticPreservation, EachPassInIsolation) {
    const PassKind kinds[] = {PassKind::ConstantFolding,
                              PassKind::ConstantPropagation,
                              PassKind::AlgebraicSimplification,
                              PassKind::CommonSubexpressionElimination,
                              PassKind::DeadCodeElimination,
                              PassKind::StrengthReduction};
    const char* source =
        "int a = 4; int b = 2; int c; c = a * b + a * b; int d; d = c * 1 - 0;"
        " for (int i = 0; i < 3; i = i + 1) { print(i + d); } print(c);";

    for (PassKind k : kinds) {
        SCOPED_TRACE(pass_name(k));
        Compiled c = compileIr(source);
        const OptimizationResult r = optimize(c.ir, only(k));
        const ExecutionResult before = interpret(c.ir, &c.table);
        const ExecutionResult after = interpret(r.optimized, &c.table);
        ASSERT_TRUE(before.ok) << before.error;
        ASSERT_TRUE(after.ok) << after.error << "\n" << irText(r.optimized);
        EXPECT_EQ(before.output, after.output) << irText(r.optimized);
    }
}

TEST(SemanticPreservation, OptimizationNeverIntroducesARuntimeError) {
    const char* programs[] = {
        "int z = 0; int n = 10; int q; q = n / z; print(1);",
        "int z = 0; int n = 10; print(n % 1);",
    };
    for (const char* source : programs) {
        SCOPED_TRACE(source);
        Compiled c = compileIr(source);
        const OptimizationResult r = optimize(c.ir, OptimizationOptions{});
        const ExecutionResult before = interpret(c.ir, &c.table);
        const ExecutionResult after = interpret(r.optimized, &c.table);
        EXPECT_EQ(before.ok, after.ok) << irText(r.optimized);
        EXPECT_EQ(before.output, after.output);
    }
}

TEST(Optimizer, LogEntriesAreWellFormed) {
    Compiled c = compileIr("int x = 2; int y; y = x * 3 + 0; print(y);");
    const OptimizationResult r = optimize(c.ir, OptimizationOptions{});
    ASSERT_FALSE(r.log.empty());
    for (const auto& change : r.log) {
        EXPECT_FALSE(change.pass.empty());
        EXPECT_FALSE(change.passDisplay.empty());
        EXPECT_FALSE(change.before.empty());
        EXPECT_FALSE(change.explanation.empty());
        EXPECT_GE(change.iteration, 1);
        if (change.removed) {
            EXPECT_TRUE(change.after.empty());
        }
    }
    EXPECT_TRUE(logMentions(r, "constant"));
}

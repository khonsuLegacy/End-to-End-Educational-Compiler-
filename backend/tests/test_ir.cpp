// Unit tests for IR generation, the derived quadruple/triple views, the
// control-flow graph, and the TAC interpreter that acts as the project's
// correctness oracle.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "compiler/cfg.hpp"
#include "compiler/interpreter.hpp"
#include "compiler/irgen.hpp"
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

// The TAC as a vector of rendered lines, which is what golden tests compare.
std::vector<std::string> lines(const InstructionList& ir) {
    std::vector<std::string> out;
    out.reserve(ir.size());
    for (const auto& in : ir) {
        out.push_back(in.text());
    }
    return out;
}

}  // namespace

// =============================================================================
//  The canonical translation required by the project specification
// =============================================================================

TEST(Ir, CanonicalThreeAddressFormForNestedArithmetic) {
    // This is the specification's acceptance example, and it only comes out
    // right because leaf identifiers never get a temporary of their own.
    Compiled c = compileIr("int a; int b = 1; int c = 2; int d = 3; a = b + c * d;");

    // Drop the three initializer copies and keep the statement under test.
    std::vector<std::string> tail;
    for (const auto& in : c.ir) {
        if (in.result.name == "a" || in.result.isTemp()) {
            tail.push_back(in.text());
        }
    }
    EXPECT_EQ(tail, (std::vector<std::string>{"t1 = c * d", "t2 = b + t1", "a = t2"}));
}

TEST(Ir, LeafOperandsDoNotGetTemporaries) {
    Compiled c = compileIr("int a; int b = 1; a = b;");
    // `a = b` is one Copy, not "t1 = b; a = t1".
    int copies = 0;
    for (const auto& in : c.ir) {
        if (in.result.name == "a") {
            ++copies;
            EXPECT_EQ(in.op, TacOp::Copy);
            EXPECT_TRUE(in.arg1.isVar());
        }
    }
    EXPECT_EQ(copies, 1);
}

TEST(Ir, ConstantOperandsStayInline) {
    Compiled c = compileIr("int a; a = 2 + 3;");
    bool found = false;
    for (const auto& in : c.ir) {
        if (in.op == TacOp::Add) {
            found = true;
            EXPECT_TRUE(in.arg1.isConstant());
            EXPECT_TRUE(in.arg2.isConstant());
        }
    }
    EXPECT_TRUE(found);
}

TEST(Ir, TemporariesAreNumberedFromOne) {
    Compiled c = compileIr("int a; int b = 1; int c = 2; a = b * c;");
    bool sawT1 = false;
    for (const auto& in : c.ir) {
        if (in.result.isTemp() && in.result.name == "t1") {
            sawT1 = true;
        }
    }
    EXPECT_TRUE(sawT1);
}

// =============================================================================
//  Type conversion
// =============================================================================

TEST(Ir, InsertsWideningCastForMixedArithmetic) {
    Compiled c = compileIr("int i = 2; float f = 1.5; float r = i + f;");
    bool sawCast = false;
    for (const auto& in : c.ir) {
        if (in.op == TacOp::Cast) {
            sawCast = true;
            EXPECT_EQ(in.type, Type::Float);
            EXPECT_EQ(in.arg1.name, "i");
            EXPECT_NE(in.text().find("= (float) i"), std::string::npos) << in.text();
        }
    }
    EXPECT_TRUE(sawCast) << instructions_to_text(c.ir);
}

TEST(Ir, FoldsCastOfALiteralInsteadOfEmittingOne) {
    Compiled c = compileIr("float f = 5;");
    for (const auto& in : c.ir) {
        EXPECT_NE(in.op, TacOp::Cast) << "a literal int should widen at compile time";
    }
    ASSERT_EQ(c.ir.size(), 1u);
    EXPECT_EQ(c.ir[0].text(), "f = 5.0");
}

TEST(Ir, NoCastWhenBothOperandsAreInt) {
    Compiled c = compileIr("int a = 1; int b = 2; int r = a + b;");
    for (const auto& in : c.ir) {
        EXPECT_NE(in.op, TacOp::Cast);
    }
}

TEST(Ir, ComparisonOfMixedTypesWidensOperands) {
    Compiled c = compileIr("int i = 1; float f = 2.0; bool r = i < f;");
    bool sawCast = false;
    for (const auto& in : c.ir) {
        if (in.op == TacOp::Cast) {
            sawCast = true;
        }
    }
    EXPECT_TRUE(sawCast) << instructions_to_text(c.ir);
}

// =============================================================================
//  Control flow
// =============================================================================

TEST(Ir, IfWithoutElse) {
    Compiled c = compileIr("int a = 1; if (a > 0) print(a);");
    const std::vector<std::string> got = lines(c.ir);
    EXPECT_EQ(got, (std::vector<std::string>{
                       "a = 1",
                       "t1 = a > 0",
                       "ifFalse t1 goto L1",
                       "print a",
                       "L1:",
                   }));
}

TEST(Ir, IfElse) {
    Compiled c = compileIr("int a = 1; if (a > 0) print(1); else print(2);");
    const std::vector<std::string> got = lines(c.ir);
    EXPECT_EQ(got, (std::vector<std::string>{
                       "a = 1",
                       "t1 = a > 0",
                       "ifFalse t1 goto L1",
                       "print 1",
                       "goto L2",
                       "L1:",
                       "print 2",
                       "L2:",
                   }));
}

TEST(Ir, WhileLoop) {
    Compiled c = compileIr("int n = 3; while (n > 0) n = n - 1;");
    const std::vector<std::string> got = lines(c.ir);
    EXPECT_EQ(got, (std::vector<std::string>{
                       "n = 3",
                       "L1:",
                       "t1 = n > 0",
                       "ifFalse t1 goto L2",
                       "t2 = n - 1",
                       "n = t2",
                       "goto L1",
                       "L2:",
                   }));
}

TEST(Ir, ForLoop) {
    Compiled c = compileIr("for (int i = 0; i < 2; i = i + 1) print(i);");
    const std::vector<std::string> got = lines(c.ir);
    EXPECT_EQ(got, (std::vector<std::string>{
                       "i = 0",
                       "L1:",
                       "t1 = i < 2",
                       "ifFalse t1 goto L2",
                       "print i",
                       "t2 = i + 1",
                       "i = t2",
                       "goto L1",
                       "L2:",
                   }));
}

TEST(Ir, ForWithNoConditionEmitsNoBranch) {
    Compiled c = compileIr("for (;;) print(1);");
    int branches = 0;
    for (const auto& in : c.ir) {
        if (in.op == TacOp::IfFalseGoto || in.op == TacOp::IfGoto) {
            ++branches;
        }
    }
    EXPECT_EQ(branches, 0);
}

// =============================================================================
//  Short-circuit evaluation -- real jumps, not a single instruction
// =============================================================================

TEST(Ir, LogicalAndShortCircuits) {
    Compiled c = compileIr("bool p = true; bool q = false; bool r = p && q;");
    const std::vector<std::string> got = lines(c.ir);
    EXPECT_EQ(got, (std::vector<std::string>{
                       "p = true",
                       "q = false",
                       "ifFalse p goto L1",
                       "t1 = q",
                       "goto L2",
                       "L1:",
                       "t1 = false",
                       "L2:",
                       "r = t1",
                   }));
}

TEST(Ir, LogicalOrShortCircuits) {
    Compiled c = compileIr("bool p = true; bool q = false; bool r = p || q;");
    const std::vector<std::string> got = lines(c.ir);
    EXPECT_EQ(got, (std::vector<std::string>{
                       "p = true",
                       "q = false",
                       "if p goto L1",
                       "t1 = q",
                       "goto L2",
                       "L1:",
                       "t1 = true",
                       "L2:",
                       "r = t1",
                   }));
}

TEST(Ir, ShortCircuitReallySkipsTheRightOperand) {
    // If '&&' did not short-circuit, the division by zero on the right would
    // raise a runtime error. It must not even be evaluated.
    Compiled c = compileIr(R"(
int z = 0;
bool r = false;
if (z > 0 && 10 / z > 1) { print(1); } else { print(2); }
)");
    const ExecutionResult run = interpret(c.ir, &c.table);
    EXPECT_TRUE(run.ok) << run.error;
    EXPECT_EQ(run.joinedOutput(), "2");
}

TEST(Ir, OrShortCircuitSkipsTheRightOperand) {
    Compiled c = compileIr(R"(
int z = 0;
if (z == 0 || 10 / z > 1) { print(1); } else { print(2); }
)");
    const ExecutionResult run = interpret(c.ir, &c.table);
    EXPECT_TRUE(run.ok) << run.error;
    EXPECT_EQ(run.joinedOutput(), "1");
}

TEST(Ir, UnaryOperators) {
    Compiled c = compileIr("int a = 1; bool b = true; int n = -a; bool m = !b;");
    bool sawNeg = false;
    bool sawNot = false;
    for (const auto& in : c.ir) {
        if (in.op == TacOp::Neg) {
            sawNeg = true;
            EXPECT_EQ(in.text(), "t1 = -a");
        }
        if (in.op == TacOp::Not) {
            sawNot = true;
        }
    }
    EXPECT_TRUE(sawNeg);
    EXPECT_TRUE(sawNot);
}

// =============================================================================
//  Quadruples and triples are DERIVED, so they cannot disagree
// =============================================================================

TEST(Ir, QuadrupleCountMatchesInstructionCount) {
    Compiled c = compileIr("int a; int b = 1; int c = 2; int d = 3; a = b + c * d;");
    const auto quads = to_quadruples(c.ir);
    const auto triples = to_triples(c.ir);
    EXPECT_EQ(quads.size(), c.ir.size());
    EXPECT_EQ(triples.size(), c.ir.size());
    for (std::size_t i = 0; i < quads.size(); ++i) {
        EXPECT_EQ(quads[i].index, static_cast<int>(i));
        EXPECT_EQ(triples[i].index, static_cast<int>(i));
    }
}

TEST(Ir, QuadruplesForTheCanonicalExample) {
    Compiled c = compileIr("int a; int b = 1; int c = 2; int d = 3; a = b + c * d;");
    const auto quads = to_quadruples(c.ir);
    ASSERT_EQ(quads.size(), 6u);

    EXPECT_EQ(quads[3].op, "*");
    EXPECT_EQ(quads[3].arg1, "c");
    EXPECT_EQ(quads[3].arg2, "d");
    EXPECT_EQ(quads[3].result, "t1");

    EXPECT_EQ(quads[4].op, "+");
    EXPECT_EQ(quads[4].arg1, "b");
    EXPECT_EQ(quads[4].arg2, "t1");
    EXPECT_EQ(quads[4].result, "t2");

    EXPECT_EQ(quads[5].op, "=");
    EXPECT_EQ(quads[5].arg1, "t2");
    EXPECT_EQ(quads[5].result, "a");
}

TEST(Ir, TriplesReferenceEarlierResultsByIndex) {
    Compiled c = compileIr("int a; int b = 1; int c = 2; int d = 3; a = b + c * d;");
    const auto triples = to_triples(c.ir);
    ASSERT_EQ(triples.size(), 6u);

    // (3) is  * c d
    EXPECT_EQ(triples[3].op, "*");
    EXPECT_EQ(triples[3].arg1, "c");
    EXPECT_EQ(triples[3].arg2, "d");

    // (4) is  + b (3)   -- the reference to t1 became the index of its triple
    EXPECT_EQ(triples[4].op, "+");
    EXPECT_EQ(triples[4].arg1, "b");
    EXPECT_EQ(triples[4].arg2, "(3)");

    // (5) is  = a (4)
    EXPECT_EQ(triples[5].op, "=");
    EXPECT_EQ(triples[5].arg1, "a");
    EXPECT_EQ(triples[5].arg2, "(4)");
}

TEST(Ir, TriplesKeepLabelsAndJumpsReadable) {
    Compiled c = compileIr("int a = 1; if (a > 0) print(a);");
    const auto triples = to_triples(c.ir);
    bool sawLabel = false;
    bool sawBranch = false;
    for (const auto& t : triples) {
        if (t.op == "label") {
            sawLabel = true;
            EXPECT_EQ(t.arg1, "L1");
        }
        if (t.op == "ifFalse") {
            sawBranch = true;
            EXPECT_EQ(t.arg2, "L1") << "a jump target must stay a label, not become an index";
        }
    }
    EXPECT_TRUE(sawLabel);
    EXPECT_TRUE(sawBranch);
}

// =============================================================================
//  Control-flow graph
// =============================================================================

TEST(Cfg, StraightLineCodeIsOneBlock) {
    Compiled c = compileIr("int a = 1; int b = 2; print(a + b);");
    const ControlFlowGraph cfg = build_cfg(c.ir);
    ASSERT_EQ(cfg.blocks.size(), 1u);
    EXPECT_EQ(cfg.blocks[0].first, 0);
    EXPECT_EQ(cfg.blocks[0].last, static_cast<int>(c.ir.size()) - 1);
    EXPECT_TRUE(cfg.blocks[0].successors.empty());
}

TEST(Cfg, EmptyProgramHasNoBlocks) {
    const ControlFlowGraph cfg = build_cfg({});
    EXPECT_TRUE(cfg.empty());
}

TEST(Cfg, IfElseProducesFourBlocks) {
    Compiled c = compileIr("int a = 1; if (a > 0) print(1); else print(2);");
    const ControlFlowGraph cfg = build_cfg(c.ir);
    //  B0: a=1; t1=a>0; ifFalse -> B1 (then) or B2 (else)
    //  B1: print 1; goto L2
    //  B2: L1: print 2
    //  B3: L2:
    ASSERT_EQ(cfg.blocks.size(), 4u);
    EXPECT_EQ(cfg.blocks[0].successors.size(), 2u);
    EXPECT_EQ(cfg.blocks[1].successors.size(), 1u);
}

TEST(Cfg, LoopHasABackEdge) {
    Compiled c = compileIr("int n = 3; while (n > 0) n = n - 1;");
    const ControlFlowGraph cfg = build_cfg(c.ir);
    ASSERT_GE(cfg.blocks.size(), 3u);
    // Some block must jump backwards to the condition block.
    bool sawBackEdge = false;
    for (const auto& b : cfg.blocks) {
        for (const int s : b.successors) {
            if (s < b.id) {
                sawBackEdge = true;
            }
        }
    }
    EXPECT_TRUE(sawBackEdge) << cfg_to_text(cfg, c.ir);
}

TEST(Cfg, UnconditionalJumpHasNoFallthrough) {
    Compiled c = compileIr("int a = 1; if (a > 0) print(1); else print(2);");
    const ControlFlowGraph cfg = build_cfg(c.ir);
    // B1 ends in `goto L2`, so its only successor is the block holding L2 --
    // never the immediately following block.
    ASSERT_GE(cfg.blocks.size(), 3u);
    const auto& b1 = cfg.blocks[1];
    ASSERT_EQ(b1.successors.size(), 1u);
    EXPECT_NE(b1.successors[0], 2);
}

TEST(Cfg, RecordsPredecessors) {
    Compiled c = compileIr("int a = 1; if (a > 0) print(1); else print(2); print(a);");
    const ControlFlowGraph cfg = build_cfg(c.ir);
    // The join block after if/else has two predecessors.
    bool sawJoin = false;
    for (const auto& b : cfg.blocks) {
        if (b.predecessors.size() >= 2) {
            sawJoin = true;
        }
    }
    EXPECT_TRUE(sawJoin) << cfg_to_text(cfg, c.ir);
}

TEST(Cfg, DetectsUnreachableBlocks) {
    // Hand-built TAC: the instruction after an unconditional goto is dead.
    InstructionList ir;
    Instruction g;
    g.op = TacOp::Goto;
    g.arg1 = Addr::label("L1");
    ir.push_back(g);

    Instruction dead;
    dead.op = TacOp::Print;
    dead.arg1 = Addr::constInt(99);
    dead.type = Type::Int;
    ir.push_back(dead);

    Instruction lab;
    lab.op = TacOp::Label;
    lab.arg1 = Addr::label("L1");
    ir.push_back(lab);
    renumber(ir);

    const ControlFlowGraph cfg = build_cfg(ir);
    const std::vector<bool> reachable = cfg.reachableBlocks();
    ASSERT_EQ(cfg.blocks.size(), 3u);
    EXPECT_TRUE(reachable[0]);
    EXPECT_FALSE(reachable[1]) << cfg_to_text(cfg, ir);
    EXPECT_TRUE(reachable[2]);
}

// =============================================================================
//  The interpreter -- the correctness oracle
// =============================================================================

TEST(Interpreter, RunsArithmetic) {
    Compiled c = compileIr("int a = 2; int b = 3; print(a + b * 4);");
    const ExecutionResult r = interpret(c.ir, &c.table);
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(r.joinedOutput(), "14");
}

TEST(Interpreter, RespectsIntegerDivision) {
    Compiled c = compileIr("print(7 / 2);");
    const ExecutionResult r = interpret(c.ir, &c.table);
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(r.joinedOutput(), "3");
}

TEST(Interpreter, FloatDivisionKeepsTheFraction) {
    Compiled c = compileIr("float x = 7.0; print(x / 2.0);");
    const ExecutionResult r = interpret(c.ir, &c.table);
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(r.joinedOutput(), "3.5");
}

TEST(Interpreter, PrintsEachType) {
    Compiled c = compileIr("int i = 7; float f = 2.5; char ch = 'Z'; bool b = true;"
                           "print(i); print(f); print(ch); print(b);");
    const ExecutionResult r = interpret(c.ir, &c.table);
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(r.output, (std::vector<std::string>{"7", "2.5", "Z", "true"}));
}

TEST(Interpreter, RunsAWhileLoop) {
    Compiled c = compileIr(R"(
int a = 48;
int b = 18;
while (b != 0) {
    int t = b;
    b = a % b;
    a = t;
}
print(a);
)");
    const ExecutionResult r = interpret(c.ir, &c.table);
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(r.joinedOutput(), "6") << "gcd(48, 18) is 6";
}

TEST(Interpreter, RunsAForLoop) {
    Compiled c = compileIr("int sum = 0; for (int i = 1; i <= 5; i = i + 1) sum = sum + i;"
                           "print(sum);");
    const ExecutionResult r = interpret(c.ir, &c.table);
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(r.joinedOutput(), "15");
}

TEST(Interpreter, ReportsFinalVariableValues) {
    Compiled c = compileIr("int a = 1; int b = 2; a = a + b;");
    const ExecutionResult r = interpret(c.ir, &c.table);
    ASSERT_TRUE(r.ok) << r.error;
    ASSERT_EQ(r.variables.size(), 2u);
    EXPECT_EQ(r.variables[0].name, "a");
    EXPECT_EQ(r.variables[0].value, "3");
    EXPECT_EQ(r.variables[1].name, "b");
    EXPECT_EQ(r.variables[1].value, "2");
}

TEST(Interpreter, DeclaredButUnwrittenVariablesDefaultToZero) {
    Compiled c = compileIr("int a; float f; bool b; char c; print(1);");
    const ExecutionResult r = interpret(c.ir, &c.table);
    ASSERT_TRUE(r.ok) << r.error;
    ASSERT_EQ(r.variables.size(), 4u);
    EXPECT_EQ(r.variables[0].value, "0");
    EXPECT_EQ(r.variables[1].value, "0.0");
    EXPECT_EQ(r.variables[2].value, "false");
}

TEST(Interpreter, ShadowedVariablesAreIndependent) {
    Compiled c = compileIr(R"(
int x = 1;
{
    int x = 2;
    print(x);
}
print(x);
)");
    const ExecutionResult r = interpret(c.ir, &c.table);
    ASSERT_TRUE(r.ok) << r.error;
    // The inner 'x' is renamed in the IR, so the two variables get separate
    // storage and the outer one survives the block unchanged.
    EXPECT_EQ(r.output, (std::vector<std::string>{"2", "1"}));
}

TEST(Ir, ShadowingRenamesTheInnerVariable) {
    Compiled c = compileIr("int x = 1; { int x = 2; print(x); }");
    const std::string text = instructions_to_text(c.ir);
    EXPECT_NE(text.find("x.1 = 2"), std::string::npos) << text;
    EXPECT_NE(text.find("x = 1"), std::string::npos) << text;
}

TEST(Interpreter, StopsOnDivisionByZeroAtRuntime) {
    // The semantic analyzer only catches a *literal* zero, so this reaches the
    // interpreter and must fail cleanly rather than crash.
    Compiled c = compileIr("int z = 0; int n = 10; print(n / z);");
    const ExecutionResult r = interpret(c.ir, &c.table);
    EXPECT_FALSE(r.ok);
    EXPECT_NE(r.error.find("division by zero"), std::string::npos) << r.error;
}

TEST(Interpreter, StopsOnModuloByZeroAtRuntime) {
    Compiled c = compileIr("int z = 0; int n = 10; print(n % z);");
    const ExecutionResult r = interpret(c.ir, &c.table);
    EXPECT_FALSE(r.ok);
    EXPECT_NE(r.error.find("modulo by zero"), std::string::npos) << r.error;
}

TEST(Interpreter, StepLimitStopsAnInfiniteLoop) {
    Compiled c = compileIr("while (true) print(1);");
    const ExecutionResult r = interpret(c.ir, &c.table, 1000);
    EXPECT_FALSE(r.ok);
    EXPECT_TRUE(r.stepLimitExceeded);
    EXPECT_LE(r.steps, 1001);
}

TEST(Interpreter, NestedControlFlow) {
    Compiled c = compileIr(R"(
int total = 0;
for (int i = 1; i <= 3; i = i + 1) {
    for (int j = 1; j <= 3; j = j + 1) {
        if (i == j) { total = total + 10; } else { total = total + 1; }
    }
}
print(total);
)");
    const ExecutionResult r = interpret(c.ir, &c.table);
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(r.joinedOutput(), "36") << "3 matches at 10 plus 6 mismatches at 1";
}

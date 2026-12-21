// Unit tests for target code generation and the virtual machine, including the
// specification's exact acceptance example and the three-way equivalence
// between the TAC interpreter, the optimized TAC and the generated code.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "compiler/codegen.hpp"
#include "compiler/interpreter.hpp"
#include "compiler/irgen.hpp"
#include "compiler/optimizer.hpp"
#include "compiler/semantic.hpp"
#include "compiler/vm.hpp"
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

// Target instructions as plain text, without the trailing TAC comments.
std::vector<std::string> lines(const TargetProgram& program) {
    std::vector<std::string> out;
    out.reserve(program.size());
    for (const auto& in : program) {
        if (in.op == TargetOp::Halt) {
            continue;  // every program ends with HALT; not interesting here
        }
        std::string text = in.text();
        // Collapse the alignment padding so tests can compare readable strings.
        std::string collapsed;
        bool previousSpace = false;
        for (const char ch : text) {
            if (ch == ' ') {
                if (!previousSpace) {
                    collapsed.push_back(' ');
                }
                previousSpace = true;
            } else {
                collapsed.push_back(ch);
                previousSpace = false;
            }
        }
        out.push_back(collapsed);
    }
    return out;
}

}  // namespace

// =============================================================================
//  The specification's acceptance example, exactly
// =============================================================================

TEST(Codegen, CanonicalFourInstructionSequence) {
    // "a = b + c * d;  (assuming declared variables)" must produce
    //     LOAD R1, c ; MUL R1, d ; ADD R1, b ; STORE a, R1
    // Getting four instructions rather than six depends on the allocator
    // noticing that t1 already lives in R1, that it dies at the '+', and that
    // '+' commutes so the operands can be swapped.
    Compiled c = compileIr("int a; int b; int c; int d; a = b + c * d;");
    const CodegenResult r = generate_target(c.ir, c.table);

    EXPECT_EQ(lines(r.instructions), (std::vector<std::string>{
                                         "LOAD R1, c",
                                         "MUL R1, d",
                                         "ADD R1, b",
                                         "STORE a, R1",
                                     }));
    EXPECT_EQ(r.registersUsed, 1);
    EXPECT_EQ(r.spillCount, 0);
}

TEST(Codegen, EveryInstructionCarriesItsSourceTac) {
    Compiled c = compileIr("int a; int b; int c; int d; a = b + c * d;");
    const CodegenResult r = generate_target(c.ir, c.table);
    for (const auto& in : r.instructions) {
        if (in.op == TargetOp::Halt) {
            continue;
        }
        EXPECT_GE(in.tacIndex, 0) << in.text();
        EXPECT_FALSE(in.comment.empty()) << in.text();
    }
    // The comment really is the TAC line it came from.
    EXPECT_EQ(r.instructions[0].comment, "t1 = c * d");
    EXPECT_EQ(r.instructions[3].comment, "a = t2");
}

TEST(Codegen, CommentsCanBeTurnedOff) {
    Compiled c = compileIr("int a; int b; a = b;");
    CodegenOptions options;
    options.emitComments = false;
    const CodegenResult r = generate_target(c.ir, c.table, options);
    for (const auto& in : r.instructions) {
        EXPECT_TRUE(in.comment.empty());
    }
}

// =============================================================================
//  Instruction selection
// =============================================================================

TEST(Codegen, ImmediateOperands) {
    Compiled c = compileIr("int a; a = 5;");
    const CodegenResult r = generate_target(c.ir, c.table);
    const auto got = lines(r.instructions);
    ASSERT_GE(got.size(), 2u);
    EXPECT_EQ(got[0], "LOADI R1, #5");
    EXPECT_EQ(got[1], "STORE a, R1");
}

TEST(Codegen, MemoryOperandForTheSecondArgument) {
    // The EduMachine ALU reads one memory operand, so `t = b * c` needs only a
    // single LOAD rather than two.
    Compiled c = compileIr("int t; int b; int c; t = b * c;");
    const CodegenResult r = generate_target(c.ir, c.table);
    int loads = 0;
    for (const auto& in : r.instructions) {
        if (in.op == TargetOp::Load) {
            ++loads;
        }
    }
    EXPECT_EQ(loads, 1) << target_to_text(r.instructions);
}

TEST(Codegen, EachArithmeticOpcode) {
    struct Case {
        const char* source;
        const char* opcode;
    };
    const Case cases[] = {
        {"int a; int b; int c; a = b + c;", "ADD"}, {"int a; int b; int c; a = b - c;", "SUB"},
        {"int a; int b; int c; a = b * c;", "MUL"}, {"int a; int b; int c; a = b / c;", "DIV"},
        {"int a; int b; int c; a = b % c;", "MOD"},
    };
    for (const Case& k : cases) {
        Compiled c = compileIr(k.source);
        const CodegenResult r = generate_target(c.ir, c.table);
        bool found = false;
        for (const auto& in : r.instructions) {
            if (std::string(target_op_name(in.op)) == k.opcode) {
                found = true;
            }
        }
        EXPECT_TRUE(found) << k.source << "\n" << target_to_text(r.instructions);
    }
}

TEST(Codegen, UnaryOperators) {
    Compiled c = compileIr("int a; int b; bool p; bool q; a = -b; p = !q;");
    const CodegenResult r = generate_target(c.ir, c.table);
    const std::string text = target_to_text(r.instructions);
    EXPECT_NE(text.find("NEG"), std::string::npos) << text;
    EXPECT_NE(text.find("NOT"), std::string::npos) << text;
}

TEST(Codegen, WideningCastBecomesCvtf) {
    Compiled c = compileIr("int i = 2; float f = 1.5; float r = i + f;");
    const CodegenResult r = generate_target(c.ir, c.table);
    EXPECT_NE(target_to_text(r.instructions).find("CVTF"), std::string::npos)
        << target_to_text(r.instructions);
}

TEST(Codegen, EveryProgramEndsWithHalt) {
    Compiled c = compileIr("print(1);");
    const CodegenResult r = generate_target(c.ir, c.table);
    ASSERT_FALSE(r.instructions.empty());
    EXPECT_EQ(r.instructions.back().op, TargetOp::Halt);
}

TEST(Codegen, EmptyProgramStillProducesHalt) {
    const SymbolTable empty;
    const CodegenResult r = generate_target({}, empty);
    ASSERT_EQ(r.instructions.size(), 1u);
    EXPECT_EQ(r.instructions[0].op, TargetOp::Halt);
}

// =============================================================================
//  The comparison peephole
// =============================================================================

TEST(Codegen, FusesAComparisonIntoAConditionalJump) {
    Compiled c = compileIr("int a = 1; if (a > 0) print(1);");
    const CodegenResult r = generate_target(c.ir, c.table);
    const std::string text = target_to_text(r.instructions);
    EXPECT_NE(text.find("CMP"), std::string::npos) << text;
    // `ifFalse (a > 0)` becomes "jump when a <= 0", i.e. JLE.
    EXPECT_NE(text.find("JLE"), std::string::npos) << text;
    EXPECT_EQ(text.find("SETGT"), std::string::npos) << "the boolean need not be materialized";
}

TEST(Codegen, FusionCanBeDisabled) {
    Compiled c = compileIr("int a = 1; if (a > 0) print(1);");
    CodegenOptions options;
    options.fuseComparisons = false;
    const CodegenResult r = generate_target(c.ir, c.table, options);
    const std::string text = target_to_text(r.instructions);
    EXPECT_NE(text.find("SETGT"), std::string::npos) << text;
    EXPECT_NE(text.find("JZ"), std::string::npos) << text;
}

TEST(Codegen, DoesNotFuseWhenTheBooleanIsAlsoStored) {
    // Here the comparison's value is kept in a variable, so it must be
    // materialized with SETcc as well as branched on.
    Compiled c = compileIr("int a = 1; bool b; b = a > 0; if (b) print(1);");
    const CodegenResult r = generate_target(c.ir, c.table);
    EXPECT_NE(target_to_text(r.instructions).find("SETGT"), std::string::npos)
        << target_to_text(r.instructions);
}

TEST(Codegen, AllSixFusedJumpsAreReachable) {
    struct Case {
        const char* op;
        const char* expectedJump;  // the jump for `ifFalse`
    };
    const Case cases[] = {{"<", "JGE"}, {"<=", "JGT"}, {">", "JLE"},
                          {">=", "JLT"}, {"==", "JNE"}, {"!=", "JEQ"}};
    for (const Case& k : cases) {
        const std::string source =
            std::string("int a = 1; if (a ") + k.op + " 0) print(1);";
        Compiled c = compileIr(source);
        const CodegenResult r = generate_target(c.ir, c.table);
        EXPECT_NE(target_to_text(r.instructions).find(k.expectedJump), std::string::npos)
            << source << "\n" << target_to_text(r.instructions);
    }
}

// =============================================================================
//  Register allocation and spilling
// =============================================================================

TEST(Codegen, SpillsWhenRegistersRunOut) {
    // A deep expression needs more simultaneous live values than there are
    // registers, which forces the allocator down to case 4 (spill).
    const char* source =
        "int a;int b;int c;int d;int e;int f;int g;int h;"
        "a = (b * c) + (d * e) + (f * g) + (h * b) + (c * d) + (e * f);";
    Compiled c = compileIr(source);
    CodegenOptions options;
    options.registerCount = 2;
    const CodegenResult r = generate_target(c.ir, c.table, options);
    EXPECT_LE(r.registersUsed, 2);
    // With only two registers the generated code must still be correct, which
    // the equivalence test below checks; here we only assert it is plausible.
    EXPECT_FALSE(r.instructions.empty());
}

TEST(Codegen, RespectsTheRegisterBudget) {
    const char* source =
        "int a;int b;int c;int d;int e;int f;a = (b*c)+(d*e)+(f*b)+(c*d);";
    for (int budget = 1; budget <= 8; ++budget) {
        Compiled c = compileIr(source);
        CodegenOptions options;
        options.registerCount = budget;
        const CodegenResult r = generate_target(c.ir, c.table, options);
        for (const auto& in : r.instructions) {
            if (in.dst.kind == TargetOperand::Kind::Register) {
                EXPECT_LT(in.dst.reg, budget) << "budget " << budget;
            }
            if (in.src.kind == TargetOperand::Kind::Register) {
                EXPECT_LT(in.src.reg, budget) << "budget " << budget;
            }
        }
    }
}

// Regression: storing a temporary into a variable used to relabel the register
// as that variable, which lost the temporary -- even though it was still live
// and had never been written to memory.
TEST(Codegen, StoringATemporaryIntoAVariableKeepsTheTemporaryLive) {
    InstructionList ir;

    Instruction compute;                 // t1 = b * c
    compute.op = TacOp::Mul;
    compute.result = Addr::temp("t1", Type::Int);
    compute.arg1 = Addr::var("b", Type::Int, 0);
    compute.arg2 = Addr::var("c", Type::Int, 1);
    compute.type = Type::Int;
    ir.push_back(compute);

    Instruction store;                   // x = t1
    store.op = TacOp::Copy;
    store.result = Addr::var("x", Type::Int, 2);
    store.arg1 = Addr::temp("t1", Type::Int);
    store.type = Type::Int;
    ir.push_back(store);

    Instruction reuse;                   // y = t1   <- t1 must still be reachable
    reuse.op = TacOp::Copy;
    reuse.result = Addr::var("y", Type::Int, 3);
    reuse.arg1 = Addr::temp("t1", Type::Int);
    reuse.type = Type::Int;
    ir.push_back(reuse);

    Instruction show;                    // print t1
    show.op = TacOp::Print;
    show.arg1 = Addr::temp("t1", Type::Int);
    show.type = Type::Int;
    ir.push_back(show);
    renumber(ir);

    Compiled seed = compileIr("int b = 6; int c = 7; int x; int y;");
    const CodegenResult code = generate_target(ir, seed.table);
    const ExecutionResult expected = interpret(ir, &seed.table);
    const ExecutionResult got = run_target(code.instructions, &seed.table);

    ASSERT_TRUE(expected.ok) << expected.error;
    ASSERT_TRUE(got.ok) << got.error << "\n" << target_to_text(code.instructions);
    EXPECT_EQ(expected.output, got.output) << target_to_text(code.instructions);
    ASSERT_EQ(expected.variables.size(), got.variables.size());
    for (std::size_t i = 0; i < expected.variables.size(); ++i) {
        EXPECT_EQ(expected.variables[i].value, got.variables[i].value)
            << "variable '" << expected.variables[i].name << "'\n"
            << target_to_text(code.instructions);
    }
}

TEST(Codegen, ReusedSubexpressionResultSurvivesCodeGeneration) {
    // The shape common-subexpression elimination produces: one computation
    // feeding several variables.
    const char* source =
        "int b = 6; int c = 7; int x; int y; int z;"
        "x = b * c; y = b * c; z = b * c + b * c; print(x + y + z);";

    Compiled c = compileIr(source);
    OptimizationOptions options;
    options.disableAll();
    options.setEnabled(PassKind::CommonSubexpressionElimination, true);
    const OptimizationResult opt = optimize(c.ir, options);

    const CodegenResult code = generate_target(opt.optimized, c.table);
    const ExecutionResult expected = interpret(c.ir, &c.table);
    const ExecutionResult got = run_target(code.instructions, &c.table);

    ASSERT_TRUE(expected.ok) << expected.error;
    ASSERT_TRUE(got.ok) << got.error << "\n" << target_to_text(code.instructions);
    EXPECT_EQ(expected.output, got.output)
        << instructions_to_text(opt.optimized) << "\n" << target_to_text(code.instructions);
}

TEST(Codegen, StoresVariablesBeforeLeavingABasicBlock) {
    Compiled c = compileIr("int n = 3; while (n > 0) { n = n - 1; } print(n);");
    const CodegenResult r = generate_target(c.ir, c.table);
    const ExecutionResult run = run_target(r.instructions, &c.table);
    ASSERT_TRUE(run.ok) << run.error << "\n" << target_to_text(r.instructions);
    EXPECT_EQ(run.joinedOutput(), "0");
}

// =============================================================================
//  The virtual machine
// =============================================================================

TEST(Vm, RunsArithmetic) {
    Compiled c = compileIr("int a = 2; int b = 3; print(a + b * 4);");
    const CodegenResult r = generate_target(c.ir, c.table);
    const ExecutionResult run = run_target(r.instructions, &c.table);
    ASSERT_TRUE(run.ok) << run.error << "\n" << target_to_text(r.instructions);
    EXPECT_EQ(run.joinedOutput(), "14");
}

TEST(Vm, PrintsEachType) {
    Compiled c = compileIr("int i = 7; float f = 2.5; char ch = 'Z'; bool b = true;"
                           "print(i); print(f); print(ch); print(b);");
    const CodegenResult r = generate_target(c.ir, c.table);
    const ExecutionResult run = run_target(r.instructions, &c.table);
    ASSERT_TRUE(run.ok) << run.error << "\n" << target_to_text(r.instructions);
    EXPECT_EQ(run.output, (std::vector<std::string>{"7", "2.5", "Z", "true"}));
}

TEST(Vm, ReportsFinalVariableValues) {
    Compiled c = compileIr("int a = 1; int b = 2; a = a + b;");
    const CodegenResult r = generate_target(c.ir, c.table);
    const ExecutionResult run = run_target(r.instructions, &c.table);
    ASSERT_TRUE(run.ok) << run.error;
    ASSERT_EQ(run.variables.size(), 2u);
    EXPECT_EQ(run.variables[0].name, "a");
    EXPECT_EQ(run.variables[0].value, "3");
}

TEST(Vm, SpilledTemporariesAreNotReportedAsVariables) {
    Compiled c = compileIr("bool p = true; bool q = false; bool r = p && q; print(r);");
    const CodegenResult cg = generate_target(c.ir, c.table);
    const ExecutionResult run = run_target(cg.instructions, &c.table);
    ASSERT_TRUE(run.ok) << run.error;
    for (const auto& v : run.variables) {
        EXPECT_EQ(v.name.find('t'), std::string::npos)
            << "temporary '" << v.name << "' leaked into the variable listing";
    }
}

TEST(Vm, StopsOnDivisionByZero) {
    Compiled c = compileIr("int z = 0; int n = 10; print(n / z);");
    const CodegenResult r = generate_target(c.ir, c.table);
    const ExecutionResult run = run_target(r.instructions, &c.table);
    EXPECT_FALSE(run.ok);
    EXPECT_NE(run.error.find("division by zero"), std::string::npos) << run.error;
}

TEST(Vm, StepLimitStopsAnInfiniteLoop) {
    Compiled c = compileIr("while (true) print(1);");
    const CodegenResult r = generate_target(c.ir, c.table);
    VmOptions options;
    options.stepLimit = 500;
    const ExecutionResult run = run_target(r.instructions, &c.table, options);
    EXPECT_FALSE(run.ok);
    EXPECT_TRUE(run.stepLimitExceeded);
}

// =============================================================================
//  Three-way equivalence: TAC, optimized TAC and target code must agree
// =============================================================================

TEST(Equivalence, AcrossRepresentativePrograms) {
    const char* programs[] = {
        "int a; int b = 2; int c = 3; int d = 4; a = b + c * d; print(a);",
        "int a; a = 2 * 3 + 4 * 5 - 6 / 2; print(a);",
        "int x = 2; int y; int z; y = x * 3; z = y + 4; print(z);",
        "int x = 7; int r; r = x * 1 + 0 - 0; print(r);",
        "int b = 2; int c = 3; int x; int y; x = b * c; y = b * c; print(x + y);",
        "int n = 5; if (n > 3) { print(1); } else { print(2); }",
        "int n = 5; int s = 0; while (n > 0) { s = s + n; n = n - 1; } print(s);",
        "int s = 0; for (int i = 1; i <= 5; i = i + 1) { s = s + i; } print(s);",
        "int t = 0; for (int i = 1; i <= 3; i = i + 1) { for (int j = 1; j <= 3; j = j + 1) {"
        " if (i == j) { t = t + 10; } else { t = t + 1; } } } print(t);",
        "int z = 0; if (z > 0 && 10 / z > 1) { print(1); } else { print(2); }",
        "int z = 0; if (z == 0 || 10 / z > 1) { print(1); } else { print(2); }",
        "int i = 3; float f = 1.5; float r = i + f; print(r);",
        "char c = 'A'; bool b = c == 'A'; if (b) { print(c); } else { print('x'); }",
        "int x = 1; { int x = 2; print(x); } print(x);",
        "int a = 48; int b = 18; while (b != 0) { int t = b; b = a % b; a = t; } print(a);",
        "if (2 > 3) { print(1); } else { print(2); }",
        "bool p = true; bool q = false; print(p && q); print(p || q); print(!p);",
        "float x = 7.0; print(x / 2.0); print(x * 0.5);",
        "int a = 4; int b = 0; int c; c = a * 1 + b * 0; int d; d = a * a; print(c + d);",
    };

    for (const char* source : programs) {
        SCOPED_TRACE(source);
        Compiled c = compileIr(source);

        const OptimizationResult opt = optimize(c.ir, OptimizationOptions{});
        const CodegenResult plainCode = generate_target(c.ir, c.table);
        const CodegenResult optCode = generate_target(opt.optimized, c.table);

        const ExecutionResult a = interpret(c.ir, &c.table);
        const ExecutionResult b = interpret(opt.optimized, &c.table);
        const ExecutionResult d = run_target(plainCode.instructions, &c.table);
        const ExecutionResult e = run_target(optCode.instructions, &c.table);

        ASSERT_TRUE(a.ok) << "TAC interpreter: " << a.error;
        ASSERT_TRUE(b.ok) << "optimized TAC: " << b.error;
        ASSERT_TRUE(d.ok) << "VM: " << d.error << "\n" << target_to_text(plainCode.instructions);
        ASSERT_TRUE(e.ok) << "VM (optimized): " << e.error << "\n"
                          << target_to_text(optCode.instructions);

        EXPECT_EQ(a.output, b.output) << "optimization changed the output";
        EXPECT_EQ(a.output, d.output) << "code generation changed the output\n"
                                      << target_to_text(plainCode.instructions);
        EXPECT_EQ(a.output, e.output) << "optimized code generation changed the output\n"
                                      << target_to_text(optCode.instructions);

        ASSERT_EQ(a.variables.size(), d.variables.size());
        for (std::size_t k = 0; k < a.variables.size(); ++k) {
            EXPECT_EQ(a.variables[k].name, d.variables[k].name);
            EXPECT_EQ(a.variables[k].value, d.variables[k].value)
                << "variable '" << a.variables[k].name << "' differs between the interpreter and "
                << "the VM\n"
                << target_to_text(plainCode.instructions);
        }
    }
}

TEST(Equivalence, HoldsUnderEveryRegisterBudget) {
    // A tight register budget exercises spilling, which is the part of the
    // allocator most likely to be wrong.
    const char* source =
        "int a;int b=2;int c=3;int d=4;int e=5;int f=6;"
        "a = (b*c)+(d*e)+(f*b)+(c*d)+(e*f); print(a);"
        "int s = 0; for (int i = 1; i <= 4; i = i + 1) { s = s + i * b; } print(s);";

    Compiled reference = compileIr(source);
    const ExecutionResult expected = interpret(reference.ir, &reference.table);
    ASSERT_TRUE(expected.ok) << expected.error;

    for (int budget = 1; budget <= 8; ++budget) {
        SCOPED_TRACE("registers = " + std::to_string(budget));
        Compiled c = compileIr(source);
        CodegenOptions options;
        options.registerCount = budget;
        const CodegenResult code = generate_target(c.ir, c.table, options);

        VmOptions vmOptions;
        vmOptions.registerCount = budget;
        const ExecutionResult got = run_target(code.instructions, &c.table, vmOptions);

        ASSERT_TRUE(got.ok) << got.error << "\n" << target_to_text(code.instructions);
        EXPECT_EQ(expected.output, got.output) << target_to_text(code.instructions);
    }
}

TEST(Equivalence, HoldsWithFusionDisabled) {
    const char* source =
        "int n = 5; int s = 0; while (n > 0) { if (n == 3) { s = s + 100; } s = s + n;"
        " n = n - 1; } print(s);";
    Compiled c = compileIr(source);
    const ExecutionResult expected = interpret(c.ir, &c.table);
    ASSERT_TRUE(expected.ok) << expected.error;

    for (const bool fuse : {true, false}) {
        CodegenOptions options;
        options.fuseComparisons = fuse;
        const CodegenResult code = generate_target(c.ir, c.table, options);
        const ExecutionResult got = run_target(code.instructions, &c.table);
        ASSERT_TRUE(got.ok) << got.error << "\n" << target_to_text(code.instructions);
        EXPECT_EQ(expected.output, got.output) << "fusion=" << fuse << "\n"
                                               << target_to_text(code.instructions);
    }
}

// Unit tests for scope resolution and type checking: one test per semantic
// error and warning in docs/grammar.md section 4.5, plus the scoping rules.
#include <gtest/gtest.h>

#include "compiler/semantic.hpp"
#include "test_support.hpp"

using namespace educ;
using namespace educ::test;

namespace {

struct Analyzed {
    Diagnostics diag;
    ProgramPtr program;
    SymbolTable table;
};

Analyzed run(const std::string& source) {
    Analyzed a{Diagnostics{}, nullptr, SymbolTable{}};
    a.program = parseSource(source, a.diag);
    EXPECT_FALSE(a.diag.hasErrorsOfKind(ErrorKind::Syntax))
        << "test program should parse cleanly:\n"
        << allMessages(a.diag);
    SemanticAnalyzer analyzer(a.diag);
    analyzer.analyze(*a.program);
    a.table = analyzer.symbolTable();
    return a;
}

// Asserts the program analyzes with no errors at all (warnings allowed).
Analyzed runClean(const std::string& source) {
    Analyzed a = run(source);
    EXPECT_FALSE(a.diag.hasErrors()) << allMessages(a.diag);
    return a;
}

const Symbol* findSymbol(const SymbolTable& table, const std::string& name, int occurrence = 0) {
    int seen = 0;
    for (const auto& s : table.symbols()) {
        if (s.name == name) {
            if (seen == occurrence) {
                return &s;
            }
            ++seen;
        }
    }
    return nullptr;
}

}  // namespace

// =============================================================================
//  Valid programs
// =============================================================================

TEST(Semantic, SimpleProgramAnalyzesCleanly) {
    runClean("int a = 1; int b = 2; print(a + b);");
}

TEST(Semantic, AllTypesDeclareAndInitialize) {
    runClean("int a = 1; float b = 2.5; char c = 'x'; bool d = true; print(a);");
}

TEST(Semantic, IntWidensToFloatOnInitialization) {
    Analyzed a = runClean("float x = 5;");
    const Symbol* x = findSymbol(a.table, "x");
    ASSERT_NE(x, nullptr);
    EXPECT_EQ(x->type, Type::Float);
}

TEST(Semantic, IntWidensToFloatOnAssignment) {
    runClean("float x = 0.0; int n = 3; x = n;");
}

TEST(Semantic, IntWidensInMixedArithmetic) {
    Analyzed a = runClean("int i = 2; float f = 1.5; float r = i + f;");
    const Symbol* r = findSymbol(a.table, "r");
    ASSERT_NE(r, nullptr);
    EXPECT_EQ(r->type, Type::Float);
}

TEST(Semantic, ComparisonYieldsBool) {
    runClean("int a = 1; bool b = a < 2;");
}

TEST(Semantic, LogicalOperatorsOnBools) {
    runClean("bool p = true; bool q = false; bool r = p && q || !p;");
}

TEST(Semantic, CharAndBoolEquality) {
    runClean("char c = 'a'; bool e = c == 'b'; bool f = true == false;");
}

TEST(Semantic, ControlFlowWithBoolConditions) {
    runClean(R"(
int n = 5;
if (n > 0) { print(n); } else { print(0); }
while (n > 0) { n = n - 1; }
for (int i = 0; i < 3; i = i + 1) { print(i); }
)");
}

TEST(Semantic, ForWithNoConditionIsAllowed) {
    runClean("for (;;) print(1);");
}

// =============================================================================
//  Type annotation -- later phases depend on this
// =============================================================================

TEST(Semantic, AnnotatesExpressionTypes) {
    Analyzed a = run("int i = 1; float f = 2.0; float r = i + f;");
    // Find the VarDecl for 'r' and inspect its initializer's annotated type.
    ASSERT_EQ(a.program->statements.size(), 3u);
    const auto* decl = static_cast<const VarDecl*>(a.program->statements[2].get());
    ASSERT_EQ(decl->declarators.size(), 1u);
    ASSERT_NE(decl->declarators[0].init, nullptr);
    EXPECT_EQ(decl->declarators[0].init->type, Type::Float)
        << "int + float must be annotated float so irgen can insert the widening cast";
}

TEST(Semantic, AnnotatesIdentifierSymbolIds) {
    Analyzed a = run("int a = 1; print(a);");
    const auto* print = static_cast<const PrintStmt*>(a.program->statements[1].get());
    ASSERT_EQ(print->value->kind, NodeKind::Identifier);
    EXPECT_GE(static_cast<const Identifier*>(print->value.get())->symbolId, 0);
}

// =============================================================================
//  Symbol table contents -- what the GUI panel shows
// =============================================================================

TEST(Semantic, RecordsDeclarationDetails) {
    Analyzed a = runClean("int counter = 7;");
    const Symbol* s = findSymbol(a.table, "counter");
    ASSERT_NE(s, nullptr);
    EXPECT_EQ(s->type, Type::Int);
    EXPECT_EQ(s->scopeLevel, 0);
    EXPECT_EQ(s->declaredAt.line, 1);
    EXPECT_EQ(s->declaredAt.column, 5);
    EXPECT_TRUE(s->initialized);
    EXPECT_EQ(s->size, 4);
}

TEST(Semantic, AssignsDistinctOffsets) {
    Analyzed a = runClean("int a; float b; char c; bool d;");
    const Symbol* sa = findSymbol(a.table, "a");
    const Symbol* sb = findSymbol(a.table, "b");
    const Symbol* sc = findSymbol(a.table, "c");
    const Symbol* sd = findSymbol(a.table, "d");
    ASSERT_NE(sa, nullptr);
    ASSERT_NE(sb, nullptr);
    ASSERT_NE(sc, nullptr);
    ASSERT_NE(sd, nullptr);
    EXPECT_NE(sa->offset, sb->offset);
    EXPECT_NE(sb->offset, sc->offset);
    EXPECT_NE(sc->offset, sd->offset);
    // float must be 8-byte aligned.
    EXPECT_EQ(sb->offset % 8, 0);
}

// The GUI must be able to show variables from scopes that have already closed.
TEST(Semantic, KeepsClosedScopesInTheHistory) {
    Analyzed a = runClean(R"(
int outer = 1;
{
    int inner = 2;
    print(inner);
}
print(outer);
)");
    EXPECT_NE(findSymbol(a.table, "inner"), nullptr)
        << "a closed scope's symbols must remain visible to the GUI";
    EXPECT_GE(a.table.scopes().size(), 2u);
    const Symbol* inner = findSymbol(a.table, "inner");
    ASSERT_NE(inner, nullptr);
    EXPECT_EQ(inner->scopeLevel, 1);
}

TEST(Semantic, CountsUses) {
    Analyzed a = runClean("int a = 1; print(a); print(a);");
    const Symbol* s = findSymbol(a.table, "a");
    ASSERT_NE(s, nullptr);
    EXPECT_EQ(s->useCount, 2);
}

// =============================================================================
//  Scoping
// =============================================================================

TEST(Semantic, ShadowingInInnerScopeIsAllowed) {
    Analyzed a = runClean(R"(
int x = 1;
{
    int x = 2;
    print(x);
}
print(x);
)");
    // Two distinct symbols named x, at two different scope levels.
    const Symbol* outer = findSymbol(a.table, "x", 0);
    const Symbol* inner = findSymbol(a.table, "x", 1);
    ASSERT_NE(outer, nullptr);
    ASSERT_NE(inner, nullptr);
    EXPECT_NE(outer->id, inner->id);
    EXPECT_EQ(outer->scopeLevel, 0);
    EXPECT_EQ(inner->scopeLevel, 1);
}

TEST(Semantic, InnerScopeResolvesToTheInnerDeclaration) {
    Analyzed a = run(R"(
int x = 1;
{
    int x = 2;
    print(x);
}
)");
    const Symbol* inner = findSymbol(a.table, "x", 1);
    ASSERT_NE(inner, nullptr);
    const auto* block = static_cast<const Block*>(a.program->statements[1].get());
    const auto* print = static_cast<const PrintStmt*>(block->statements[1].get());
    ASSERT_EQ(print->value->kind, NodeKind::Identifier);
    EXPECT_EQ(static_cast<const Identifier*>(print->value.get())->symbolId, inner->id);
}

TEST(Semantic, BlockVariableDoesNotEscapeItsScope) {
    Analyzed a = run("{ int inner = 1; } print(inner);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Undeclared variable 'inner'"));
}

TEST(Semantic, ForLoopVariableDoesNotEscape) {
    Analyzed a = run("for (int i = 0; i < 3; i = i + 1) print(i);\nprint(i);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Undeclared variable 'i'"));
}

TEST(Semantic, SiblingBlocksMayReuseAName) {
    runClean("{ int t = 1; print(t); } { int t = 2; print(t); }");
}

// =============================================================================
//  Semantic errors -- one test per rule
// =============================================================================

TEST(Semantic, UndeclaredVariableRead) {
    Analyzed a = run("print(ghost);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Undeclared variable 'ghost'"));
    ASSERT_FALSE(a.diag.all().empty());
    EXPECT_EQ(a.diag.all()[0].kind, ErrorKind::Semantic);
    EXPECT_EQ(a.diag.all()[0].location.line, 1);
    EXPECT_EQ(a.diag.all()[0].location.column, 7);
    EXPECT_FALSE(a.diag.all()[0].hint.empty());
}

TEST(Semantic, UndeclaredVariableWrite) {
    Analyzed a = run("ghost = 1;");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Undeclared variable 'ghost'"));
}

TEST(Semantic, VariableUsedInItsOwnInitializerIsUndeclared) {
    Analyzed a = run("int a = a;");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Undeclared variable 'a'"));
}

TEST(Semantic, DuplicateDeclarationInSameScope) {
    Analyzed a = run("int a; int a;");
    EXPECT_TRUE(hasMessageContaining(a.diag, "already declared in this scope"));
    // The hint points the student at the first declaration.
    EXPECT_TRUE(hasHintContaining(a.diag, "line 1"));
}

TEST(Semantic, DuplicateDeclarationAcrossDeclarators) {
    Analyzed a = run("int a, a;");
    EXPECT_TRUE(hasMessageContaining(a.diag, "already declared in this scope"));
}

TEST(Semantic, TypeMismatchFloatToInt) {
    Analyzed a = run("int a; float f = 1.5; a = f;");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Cannot assign float to int variable 'a'"));
}

TEST(Semantic, TypeMismatchOnInitialization) {
    Analyzed a = run("int a = 1.5;");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Cannot initialize int variable 'a' with float"));
}

TEST(Semantic, TypeMismatchBoolToInt) {
    Analyzed a = run("int a = true;");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Cannot initialize int variable 'a' with bool"));
}

TEST(Semantic, TypeMismatchCharToInt) {
    Analyzed a = run("int a = 'x';");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Cannot initialize int variable 'a' with char"));
}

TEST(Semantic, ArithmeticOnBoolIsInvalid) {
    Analyzed a = run("bool b = true; int n = 1; print(b + n);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Operator '+' cannot be applied to bool and int"));
}

TEST(Semantic, ArithmeticOnCharIsInvalid) {
    Analyzed a = run("char c = 'a'; print(c + 1);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "cannot be applied to char and int"));
}

TEST(Semantic, LogicalOperatorsRequireBool) {
    Analyzed a = run("int a = 1; int b = 2; print(a && b);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "'&&' cannot be applied to int and int"));
}

TEST(Semantic, NotRequiresBool) {
    Analyzed a = run("int a = 1; print(!a);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "'!' cannot be applied to int"));
}

TEST(Semantic, UnaryMinusRejectsBool) {
    Analyzed a = run("bool b = true; print(-b);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "'-' cannot be applied to bool"));
}

TEST(Semantic, ModuloRequiresInts) {
    Analyzed a = run("float f = 1.5; print(f % 2);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "'%' cannot be applied to float and int"));
}

TEST(Semantic, ComparisonOfBoolAndIntIsInvalid) {
    Analyzed a = run("bool b = true; print(b < 1);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "'<' cannot be applied to bool and int"));
}

TEST(Semantic, NonBoolConditionIf) {
    Analyzed a = run("int n = 1; if (n) print(1);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Condition of 'if' must be bool, found int"));
    EXPECT_TRUE(hasMessageContaining(a.diag, "Condition of 'if'"));
}

TEST(Semantic, NonBoolConditionWhile) {
    Analyzed a = run("int n = 1; while (n) print(1);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Condition of 'while' must be bool, found int"));
}

TEST(Semantic, NonBoolConditionFor) {
    Analyzed a = run("for (int i = 0; i; i = i + 1) print(i);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Condition of 'for' must be bool, found int"));
}

TEST(Semantic, DivisionByLiteralZero) {
    Analyzed a = run("int a = 10; print(a / 0);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Division by zero"));
}

TEST(Semantic, ModuloByLiteralZero) {
    Analyzed a = run("int a = 10; print(a % 0);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Modulo by zero"));
}

TEST(Semantic, FloatDivisionByZeroLiteral) {
    Analyzed a = run("float f = 1.0; print(f / 0.0);");
    EXPECT_TRUE(hasMessageContaining(a.diag, "Division by zero"));
}

// =============================================================================
//  Warnings
// =============================================================================

TEST(Semantic, UninitializedUseIsAWarningNotAnError) {
    Analyzed a = run("int a; print(a);");
    EXPECT_FALSE(a.diag.hasErrors()) << allMessages(a.diag);
    EXPECT_EQ(a.diag.countWarnings(), 1u);
    EXPECT_TRUE(hasMessageContaining(a.diag, "may be used before it is initialized"));
    EXPECT_EQ(a.diag.all()[0].severity, Severity::Warning);
}

TEST(Semantic, AssignmentClearsTheUninitializedWarning) {
    Analyzed a = run("int a; a = 1; print(a);");
    EXPECT_EQ(a.diag.countWarnings(), 0u) << allMessages(a.diag);
}

TEST(Semantic, UninitializedWarningIsReportedOnlyOncePerVariable) {
    Analyzed a = run("int a; print(a); print(a); print(a);");
    EXPECT_EQ(a.diag.countWarnings(), 1u) << allMessages(a.diag);
}

// =============================================================================
//  Error cascades -- the poison type at work
// =============================================================================

TEST(Semantic, OneUndeclaredNameProducesExactlyOneError) {
    Analyzed a = run("print(ghost + 1 > 2.0);");
    EXPECT_EQ(a.diag.countErrors(), 1u) << allMessages(a.diag);
}

TEST(Semantic, BadOperandDoesNotCascadeUpTheTree) {
    Analyzed a = run("bool b = true; print(b + 1 + 2 + 3);");
    EXPECT_EQ(a.diag.countErrors(), 1u) << allMessages(a.diag);
}

TEST(Semantic, SeveralIndependentErrorsAreAllReported) {
    Analyzed a = run(R"(
int a = 1.5;
print(ghost);
int a;
bool b = 1;
)");
    EXPECT_GE(a.diag.countErrors(), 4u) << allMessages(a.diag);
}

TEST(Semantic, EveryErrorCarriesAHint) {
    Analyzed a = run(R"(
int a = 1.5;
print(ghost);
int n = 1; if (n) print(1);
bool b = true; print(b + 1);
print(n / 0);
)");
    ASSERT_FALSE(a.diag.all().empty());
    for (const auto& e : a.diag.all()) {
        EXPECT_FALSE(e.hint.empty()) << "no hint for: " << e.message;
    }
}

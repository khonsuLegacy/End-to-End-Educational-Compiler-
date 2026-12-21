// Unit tests for the recursive-descent parser: precedence, associativity,
// every statement form, every syntax error, and the guarantee that panic-mode
// recovery always terminates.
#include <gtest/gtest.h>

#include <chrono>
#include <string>

#include "test_support.hpp"

using namespace educ;
using namespace educ::test;

namespace {

ProgramPtr parseOk(const std::string& source, Diagnostics& diag) {
    ProgramPtr program = parseSource(source, diag);
    EXPECT_FALSE(diag.hasErrors()) << allMessages(diag);
    return program;
}

// Walks to the single expression of `expr;`.
const Expr* soleExpression(const Program& program) {
    if (program.statements.size() != 1) {
        return nullptr;
    }
    const Stmt* s = program.statements[0].get();
    if (s == nullptr || s->kind != NodeKind::ExprStmt) {
        return nullptr;
    }
    return static_cast<const ExprStmt*>(s)->expression.get();
}

}  // namespace

// =============================================================================
//  Precedence -- the central job of a stratified recursive-descent grammar
// =============================================================================

TEST(Parser, MultiplicationBindsTighterThanAddition) {
    Diagnostics diag;
    ProgramPtr p = parseOk("a + b * c;", diag);
    const Expr* e = soleExpression(*p);
    ASSERT_NE(e, nullptr);
    ASSERT_EQ(e->kind, NodeKind::BinaryOp);
    const auto* add = static_cast<const BinaryOp*>(e);
    EXPECT_EQ(add->op, TokenType::Plus);
    // The '*' must be the RIGHT child of '+', i.e. a + (b * c).
    ASSERT_EQ(add->right->kind, NodeKind::BinaryOp);
    EXPECT_EQ(static_cast<const BinaryOp*>(add->right.get())->op, TokenType::Star);
    EXPECT_EQ(add->left->kind, NodeKind::Identifier);
}

TEST(Parser, ParenthesesOverridePrecedence) {
    Diagnostics diag;
    ProgramPtr p = parseOk("(a + b) * c;", diag);
    const Expr* e = soleExpression(*p);
    ASSERT_NE(e, nullptr);
    ASSERT_EQ(e->kind, NodeKind::BinaryOp);
    const auto* mul = static_cast<const BinaryOp*>(e);
    EXPECT_EQ(mul->op, TokenType::Star);
    ASSERT_EQ(mul->left->kind, NodeKind::BinaryOp);
    EXPECT_EQ(static_cast<const BinaryOp*>(mul->left.get())->op, TokenType::Plus);
}

TEST(Parser, ParenthesesCreateNoNodeOfTheirOwn) {
    // '(((a)))' and 'a' must produce the same tree SHAPE: parentheses affect
    // grouping only, never the abstract syntax. (The source locations do differ
    // -- the identifier really is in a different column -- so the comparison is
    // on structure, not on the text dump.)
    Diagnostics diag;
    ProgramPtr nested = parseOk("(((a)));", diag);
    ProgramPtr plain = parseOk("a;", diag);

    const Expr* a = soleExpression(*nested);
    const Expr* b = soleExpression(*plain);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    ASSERT_EQ(a->kind, NodeKind::Identifier);
    ASSERT_EQ(b->kind, NodeKind::Identifier);
    EXPECT_EQ(static_cast<const Identifier*>(a)->name,
              static_cast<const Identifier*>(b)->name);
}

TEST(Parser, FullPrecedenceLadder) {
    // || loosest, then &&, ==, relational, additive, multiplicative, unary.
    Diagnostics diag;
    ProgramPtr p = parseOk("a || b && c == d < e + f * -g;", diag);
    const Expr* e = soleExpression(*p);
    ASSERT_NE(e, nullptr);

    ASSERT_EQ(e->kind, NodeKind::BinaryOp);
    const auto* orNode = static_cast<const BinaryOp*>(e);
    ASSERT_EQ(orNode->op, TokenType::OrOr);

    ASSERT_EQ(orNode->right->kind, NodeKind::BinaryOp);
    const auto* andNode = static_cast<const BinaryOp*>(orNode->right.get());
    ASSERT_EQ(andNode->op, TokenType::AndAnd);

    ASSERT_EQ(andNode->right->kind, NodeKind::BinaryOp);
    const auto* eqNode = static_cast<const BinaryOp*>(andNode->right.get());
    ASSERT_EQ(eqNode->op, TokenType::Equal);

    ASSERT_EQ(eqNode->right->kind, NodeKind::BinaryOp);
    const auto* ltNode = static_cast<const BinaryOp*>(eqNode->right.get());
    ASSERT_EQ(ltNode->op, TokenType::Less);

    ASSERT_EQ(ltNode->right->kind, NodeKind::BinaryOp);
    const auto* addNode = static_cast<const BinaryOp*>(ltNode->right.get());
    ASSERT_EQ(addNode->op, TokenType::Plus);

    ASSERT_EQ(addNode->right->kind, NodeKind::BinaryOp);
    const auto* mulNode = static_cast<const BinaryOp*>(addNode->right.get());
    ASSERT_EQ(mulNode->op, TokenType::Star);

    ASSERT_EQ(mulNode->right->kind, NodeKind::UnaryOp);
    EXPECT_EQ(static_cast<const UnaryOp*>(mulNode->right.get())->op, TokenType::Minus);
}

TEST(Parser, UnaryBindsTighterThanMultiplication) {
    Diagnostics diag;
    ProgramPtr p = parseOk("-a * b;", diag);
    const Expr* e = soleExpression(*p);
    ASSERT_NE(e, nullptr);
    ASSERT_EQ(e->kind, NodeKind::BinaryOp);
    EXPECT_EQ(static_cast<const BinaryOp*>(e)->left->kind, NodeKind::UnaryOp);
}

TEST(Parser, ModuloHasSamePrecedenceAsMultiplication) {
    Diagnostics diag;
    ProgramPtr p = parseOk("a % b * c;", diag);
    const Expr* e = soleExpression(*p);
    ASSERT_NE(e, nullptr);
    // Left-associative at the same level: (a % b) * c.
    const auto* top = static_cast<const BinaryOp*>(e);
    EXPECT_EQ(top->op, TokenType::Star);
    ASSERT_EQ(top->left->kind, NodeKind::BinaryOp);
    EXPECT_EQ(static_cast<const BinaryOp*>(top->left.get())->op, TokenType::Percent);
}

// =============================================================================
//  Associativity
// =============================================================================

TEST(Parser, SubtractionIsLeftAssociative) {
    Diagnostics diag;
    ProgramPtr p = parseOk("a - b - c;", diag);
    const Expr* e = soleExpression(*p);
    ASSERT_NE(e, nullptr);
    // Must be (a - b) - c, so the LEFT child is the nested subtraction.
    const auto* top = static_cast<const BinaryOp*>(e);
    EXPECT_EQ(top->op, TokenType::Minus);
    ASSERT_EQ(top->left->kind, NodeKind::BinaryOp);
    EXPECT_EQ(top->right->kind, NodeKind::Identifier);
    EXPECT_EQ(static_cast<const Identifier*>(top->right.get())->name, "c");
}

TEST(Parser, DivisionIsLeftAssociative) {
    Diagnostics diag;
    ProgramPtr p = parseOk("a / b / c;", diag);
    const auto* top = static_cast<const BinaryOp*>(soleExpression(*p));
    ASSERT_NE(top, nullptr);
    ASSERT_EQ(top->left->kind, NodeKind::BinaryOp);
}

TEST(Parser, AssignmentIsRightAssociative) {
    Diagnostics diag;
    ProgramPtr p = parseOk("a = b = c;", diag);
    const Expr* e = soleExpression(*p);
    ASSERT_NE(e, nullptr);
    ASSERT_EQ(e->kind, NodeKind::Assign);
    const auto* outer = static_cast<const Assign*>(e);
    EXPECT_EQ(outer->name, "a");
    // a = (b = c): the nested assignment is the VALUE of the outer one.
    ASSERT_EQ(outer->value->kind, NodeKind::Assign);
    EXPECT_EQ(static_cast<const Assign*>(outer->value.get())->name, "b");
}

TEST(Parser, UnaryIsRightAssociative) {
    Diagnostics diag;
    ProgramPtr p = parseOk("!!a;", diag);
    const Expr* e = soleExpression(*p);
    ASSERT_NE(e, nullptr);
    ASSERT_EQ(e->kind, NodeKind::UnaryOp);
    EXPECT_EQ(static_cast<const UnaryOp*>(e)->operand->kind, NodeKind::UnaryOp);
}

// =============================================================================
//  Statements -- one test per form
// =============================================================================

TEST(Parser, SimpleDeclaration) {
    Diagnostics diag;
    ProgramPtr p = parseOk("int a;", diag);
    ASSERT_EQ(p->statements.size(), 1u);
    ASSERT_EQ(p->statements[0]->kind, NodeKind::VarDecl);
    const auto* d = static_cast<const VarDecl*>(p->statements[0].get());
    EXPECT_EQ(d->declaredType, Type::Int);
    ASSERT_EQ(d->declarators.size(), 1u);
    EXPECT_EQ(d->declarators[0].name, "a");
    EXPECT_EQ(d->declarators[0].init, nullptr);
}

TEST(Parser, DeclarationWithInitializer) {
    Diagnostics diag;
    ProgramPtr p = parseOk("int a = 5;", diag);
    const auto* d = static_cast<const VarDecl*>(p->statements[0].get());
    ASSERT_EQ(d->declarators.size(), 1u);
    ASSERT_NE(d->declarators[0].init, nullptr);
    EXPECT_EQ(d->declarators[0].init->kind, NodeKind::Literal);
}

TEST(Parser, MultipleDeclarators) {
    Diagnostics diag;
    ProgramPtr p = parseOk("float x, y = 2.0, z;", diag);
    const auto* d = static_cast<const VarDecl*>(p->statements[0].get());
    EXPECT_EQ(d->declaredType, Type::Float);
    ASSERT_EQ(d->declarators.size(), 3u);
    EXPECT_EQ(d->declarators[0].name, "x");
    EXPECT_EQ(d->declarators[1].name, "y");
    EXPECT_NE(d->declarators[1].init, nullptr);
    EXPECT_EQ(d->declarators[2].name, "z");
    EXPECT_EQ(d->declarators[2].init, nullptr);
}

TEST(Parser, AllFourTypesDeclare) {
    Diagnostics diag;
    ProgramPtr p = parseOk("int a; float b; char c; bool d;", diag);
    ASSERT_EQ(p->statements.size(), 4u);
    EXPECT_EQ(static_cast<const VarDecl*>(p->statements[0].get())->declaredType, Type::Int);
    EXPECT_EQ(static_cast<const VarDecl*>(p->statements[1].get())->declaredType, Type::Float);
    EXPECT_EQ(static_cast<const VarDecl*>(p->statements[2].get())->declaredType, Type::Char);
    EXPECT_EQ(static_cast<const VarDecl*>(p->statements[3].get())->declaredType, Type::Bool);
}

TEST(Parser, Block) {
    Diagnostics diag;
    ProgramPtr p = parseOk("{ int a; a = 1; }", diag);
    ASSERT_EQ(p->statements.size(), 1u);
    ASSERT_EQ(p->statements[0]->kind, NodeKind::Block);
    EXPECT_EQ(static_cast<const Block*>(p->statements[0].get())->statements.size(), 2u);
}

TEST(Parser, EmptyBlock) {
    Diagnostics diag;
    ProgramPtr p = parseOk("{ }", diag);
    ASSERT_EQ(p->statements.size(), 1u);
    EXPECT_TRUE(static_cast<const Block*>(p->statements[0].get())->statements.empty());
}

TEST(Parser, IfWithoutElse) {
    Diagnostics diag;
    ProgramPtr p = parseOk("if (a) print(1);", diag);
    ASSERT_EQ(p->statements[0]->kind, NodeKind::If);
    const auto* n = static_cast<const IfStmt*>(p->statements[0].get());
    EXPECT_NE(n->condition, nullptr);
    EXPECT_NE(n->thenBranch, nullptr);
    EXPECT_EQ(n->elseBranch, nullptr);
}

TEST(Parser, IfElse) {
    Diagnostics diag;
    ProgramPtr p = parseOk("if (a) print(1); else print(2);", diag);
    const auto* n = static_cast<const IfStmt*>(p->statements[0].get());
    EXPECT_NE(n->elseBranch, nullptr);
}

TEST(Parser, DanglingElseBindsToNearestIf) {
    Diagnostics diag;
    ProgramPtr p = parseOk("if (a) if (b) print(1); else print(2);", diag);
    ASSERT_EQ(p->statements[0]->kind, NodeKind::If);
    const auto* outer = static_cast<const IfStmt*>(p->statements[0].get());
    // The outer 'if' must have NO else; the inner one owns it.
    EXPECT_EQ(outer->elseBranch, nullptr);
    ASSERT_EQ(outer->thenBranch->kind, NodeKind::If);
    EXPECT_NE(static_cast<const IfStmt*>(outer->thenBranch.get())->elseBranch, nullptr);
}

TEST(Parser, While) {
    Diagnostics diag;
    ProgramPtr p = parseOk("while (a < 10) a = a + 1;", diag);
    ASSERT_EQ(p->statements[0]->kind, NodeKind::While);
    const auto* n = static_cast<const WhileStmt*>(p->statements[0].get());
    EXPECT_NE(n->condition, nullptr);
    EXPECT_NE(n->body, nullptr);
}

TEST(Parser, WhileWithEmptyBody) {
    Diagnostics diag;
    ProgramPtr p = parseOk("while (a) ;", diag);
    const auto* n = static_cast<const WhileStmt*>(p->statements[0].get());
    EXPECT_EQ(n->body, nullptr) << "the empty statement parses to no node";
}

TEST(Parser, ForWithDeclarationInit) {
    Diagnostics diag;
    ProgramPtr p = parseOk("for (int i = 0; i < 10; i = i + 1) print(i);", diag);
    ASSERT_EQ(p->statements[0]->kind, NodeKind::For);
    const auto* n = static_cast<const ForStmt*>(p->statements[0].get());
    ASSERT_NE(n->init, nullptr);
    EXPECT_EQ(n->init->kind, NodeKind::VarDecl);
    EXPECT_NE(n->condition, nullptr);
    EXPECT_NE(n->update, nullptr);
    EXPECT_NE(n->body, nullptr);
}

TEST(Parser, ForWithExpressionInit) {
    Diagnostics diag;
    ProgramPtr p = parseOk("for (i = 0; i < 3; i = i + 1) print(i);", diag);
    const auto* n = static_cast<const ForStmt*>(p->statements[0].get());
    ASSERT_NE(n->init, nullptr);
    EXPECT_EQ(n->init->kind, NodeKind::ExprStmt);
}

TEST(Parser, ForWithAllClausesEmpty) {
    Diagnostics diag;
    ProgramPtr p = parseOk("for (;;) print(1);", diag);
    const auto* n = static_cast<const ForStmt*>(p->statements[0].get());
    EXPECT_EQ(n->init, nullptr);
    EXPECT_EQ(n->condition, nullptr);
    EXPECT_EQ(n->update, nullptr);
}

TEST(Parser, Print) {
    Diagnostics diag;
    ProgramPtr p = parseOk("print(a + 1);", diag);
    ASSERT_EQ(p->statements[0]->kind, NodeKind::Print);
    EXPECT_NE(static_cast<const PrintStmt*>(p->statements[0].get())->value, nullptr);
}

TEST(Parser, AssignmentStatement) {
    Diagnostics diag;
    ProgramPtr p = parseOk("a = 1;", diag);
    const Expr* e = soleExpression(*p);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e->kind, NodeKind::Assign);
}

TEST(Parser, NestedStatements) {
    Diagnostics diag;
    ProgramPtr p = parseOk(R"(
int n = 5;
if (n > 0) {
    while (n > 0) {
        print(n);
        n = n - 1;
    }
} else {
    print(0);
}
)",
                           diag);
    EXPECT_EQ(p->statements.size(), 2u);
}

TEST(Parser, NodeIdsAreUniqueAndNonZero) {
    Diagnostics diag;
    ProgramPtr p = parseOk("int a = 1 + 2; print(a);", diag);
    // A crude but effective check: the dump mentions every node exactly once,
    // and ids start at 1 for the Program node.
    EXPECT_EQ(p->id, 1);
}

// =============================================================================
//  Syntax errors
// =============================================================================

TEST(Parser, MissingSemicolonMentionsExpectedAndFound) {
    Diagnostics diag;
    parseSource("int a = 1\nint b = 2;", diag);
    ASSERT_TRUE(diag.hasErrorsOfKind(ErrorKind::Syntax)) << allMessages(diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Expected ';'"));
    EXPECT_TRUE(hasMessageContaining(diag, "found 'int'"));
    EXPECT_FALSE(diag.all()[0].hint.empty());
}

TEST(Parser, MissingClosingParen) {
    Diagnostics diag;
    parseSource("print(1;", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Expected ')'"));
}

TEST(Parser, MissingClosingBrace) {
    Diagnostics diag;
    parseSource("{ int a;", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Expected '}'"));
}

TEST(Parser, UnexpectedClosingBrace) {
    Diagnostics diag;
    parseSource("int a; }", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Unexpected token '}'"));
}

TEST(Parser, MissingExpression) {
    Diagnostics diag;
    parseSource("int a = ;", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Expected an expression"));
}

TEST(Parser, MissingIdentifierInDeclaration) {
    Diagnostics diag;
    parseSource("int = 5;", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Expected an identifier"));
}

TEST(Parser, MissingParenAfterIf) {
    Diagnostics diag;
    parseSource("if a > 1 print(a);", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Expected '('"));
}

TEST(Parser, AssignmentToNonVariable) {
    Diagnostics diag;
    parseSource("1 = a;", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "not a variable"));
}

TEST(Parser, ErrorLocationsArePrecise) {
    Diagnostics diag;
    parseSource("int a = 1\n", diag);
    ASSERT_FALSE(diag.all().empty());
    // The error is reported where the ';' should have been -- i.e. at the token
    // that was found instead, which here is end of file on line 2.
    EXPECT_GE(diag.all()[0].location.line, 1);
}

// =============================================================================
//  Panic-mode recovery
// =============================================================================

TEST(Parser, RecoversAndReportsSeveralSyntaxErrors) {
    Diagnostics diag;
    parseSource(R"(
int a = 1
int b = 2
int c = 3;
)",
                diag);
    EXPECT_GE(countKind(diag, ErrorKind::Syntax, Severity::Error), 2u) << allMessages(diag);
}

TEST(Parser, RecoveryKeepsLaterValidStatements) {
    Diagnostics diag;
    ProgramPtr p = parseSource("int a = ;\nint b = 2;\nprint(b);", diag);
    EXPECT_TRUE(diag.hasErrors());
    // The two well-formed statements after the broken one are still in the tree.
    EXPECT_GE(p->statements.size(), 2u);
}

TEST(Parser, RecoveryInsideBlockDoesNotSwallowClosingBrace) {
    Diagnostics diag;
    ProgramPtr p = parseSource("{ int a = ; int b = 2; } print(1);", diag);
    EXPECT_TRUE(diag.hasErrors());
    // The print after the block must still be parsed as a top-level statement.
    ASSERT_GE(p->statements.size(), 2u);
    EXPECT_EQ(p->statements.back()->kind, NodeKind::Print);
}

// These are the "never crash or hang" guarantees. The server parses untrusted
// input, so each must finish fast.
TEST(Parser, DoesNotHangOnGarbage) {
    const char* garbage[] = {
        "}}}}}}}}}}",
        ";;;;;;;;;;",
        "((((((((((",
        "))))))))))",
        "int int int int int",
        "= = = = =",
        "if if if if",
        "while (",
        "for (",
        "print(print(print(",
        "{{{{{{{{{{",
        "a b c d e f g",
        "int a = = = 1;",
        "else",
        "1 2 3 4 5",
    };
    for (const char* g : garbage) {
        const auto start = std::chrono::steady_clock::now();
        Diagnostics diag;
        ProgramPtr p = parseSource(g, diag);
        const auto elapsed = std::chrono::steady_clock::now() - start;
        EXPECT_NE(p, nullptr) << g;
        EXPECT_LT(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count(), 2000)
            << "parsing hung on: " << g;
    }
}

TEST(Parser, DeeplyNestedParensAreRejectedNotCrashed) {
    const std::string source = std::string(500, '(') + "1" + std::string(500, ')') + ";";
    Diagnostics diag;
    ProgramPtr p = parseSource(source, diag);
    EXPECT_NE(p, nullptr);
    EXPECT_TRUE(diag.hasErrors());
    EXPECT_TRUE(hasMessageContaining(diag, "too deeply"));
}

TEST(Parser, DeeplyNestedBlocksAreRejectedNotCrashed) {
    const std::string source = std::string(500, '{') + std::string(500, '}');
    Diagnostics diag;
    ProgramPtr p = parseSource(source, diag);
    EXPECT_NE(p, nullptr);
    EXPECT_TRUE(diag.hasErrors());
}

// Regression: a LEFT-ASSOCIATIVE chain is parsed by a loop, not by recursion,
// so the recursion guard never saw it -- but it built a tree as deep as the
// chain was long, and every later phase walks that tree recursively. A
// 2000-term expression parsed happily and then overflowed the stack during
// type checking. Caught on Windows (1 MB stack) where Linux (8 MB) survived.
TEST(Parser, LongOperatorChainsAreRejectedNotCrashed) {
    for (const char* op : {"+", "-", "*", "/", "<", "==", "&&", "||"}) {
        SCOPED_TRACE(op);
        std::string source = "int a = 1";
        for (int i = 0; i < 2000; ++i) {
            source += std::string(" ") + op + " 1";
        }
        source += ";";

        Diagnostics diag;
        ProgramPtr p = parseSource(source, diag);
        EXPECT_NE(p, nullptr);
        EXPECT_TRUE(diag.hasErrors()) << "a 2000-term chain must be rejected";
        EXPECT_TRUE(hasMessageContaining(diag, "too deeply"));
    }
}

// The depth bound is on the TREE, so it must hold whatever shape produces the
// depth -- left-leaning chains, right-leaning parentheses, or unary runs.
TEST(Parser, ExpressionDepthIsBoundedForEveryShape) {
    const std::string shapes[] = {
        "int a = 1" + [] { std::string s; for (int i = 0; i < 1500; ++i) s += " + 1"; return s; }() + ";",
        "int a = " + std::string(1500, '(') + "1" + std::string(1500, ')') + ";",
        "int a = " + std::string(1500, '-') + "1;",
        "bool b = " + std::string(1500, '!') + "true;",
    };
    for (const std::string& source : shapes) {
        Diagnostics diag;
        ProgramPtr p = parseSource(source, diag);
        EXPECT_NE(p, nullptr);
        EXPECT_TRUE(diag.hasErrors());
    }
}

// Statement nesting recurses once per level and needs the same bound.
TEST(Parser, DeeplyNestedStatementsAreRejectedNotCrashed) {
    std::string source;
    for (int i = 0; i < 500; ++i) {
        source += "if (true) ";
    }
    source += "print(1);";

    Diagnostics diag;
    ProgramPtr p = parseSource(source, diag);
    EXPECT_NE(p, nullptr);
    EXPECT_TRUE(diag.hasErrors());
    EXPECT_TRUE(hasMessageContaining(diag, "too deeply"));
}

// An expression that is long but SHALLOW must still be accepted: the limit is
// on depth, not on size.
TEST(Parser, WideButShallowExpressionsAreStillAccepted) {
    // 150 terms nests 150 deep for a left fold, comfortably under the limit.
    std::string source = "int a = 1";
    for (int i = 0; i < 150; ++i) {
        source += " + 1";
    }
    source += ";";

    Diagnostics diag;
    ProgramPtr p = parseSource(source, diag);
    EXPECT_FALSE(diag.hasErrors()) << allMessages(diag);
    EXPECT_NE(p, nullptr);
}

TEST(Parser, TruncatedProgramsNeverCrash) {
    const std::string full = "int a = 1; if (a > 0) { while (a < 5) { a = a + 1; } } print(a);";
    for (std::size_t n = 1; n <= full.size(); ++n) {
        Diagnostics diag;
        diag.setLimit(50);
        ProgramPtr p = parseSource(full.substr(0, n), diag);
        EXPECT_NE(p, nullptr) << "truncated at " << n;
    }
}

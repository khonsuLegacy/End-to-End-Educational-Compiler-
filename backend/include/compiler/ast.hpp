// =============================================================================
//  ast.hpp -- Abstract Syntax Tree for EduLang.
//
//  EDUCATIONAL NOTE
//  ----------------
//  The parse tree (what the grammar literally derives) contains one node per
//  grammar rule -- including the chain
//      expression -> logicalOr -> logicalAnd -> ... -> primary
//  that exists only to encode precedence. The ABSTRACT syntax tree throws that
//  scaffolding away and keeps only what later phases need:
//
//      a = b + c * d;
//
//      parse tree:  Assign -> LogicalOr -> ... -> Additive -> ...   (deep)
//      AST:         Assign(a, BinaryOp(+, b, BinaryOp(*, c, d)))    (shallow)
//
//  OWNERSHIP. Every child is a std::unique_ptr, so the tree owns its children
//  and destroying the root frees everything exactly once. There is no raw
//  new/delete anywhere in this project.
//
//  TRAVERSAL. Semantic analysis and IR generation use the Visitor interface
//  below (double dispatch through accept). Serialization instead uses a plain
//  recursive function over `const Node&`, because building a nested JSON value
//  wants a *return value* per node, which a void-returning visitor cannot give
//  without an awkward result stack.
// =============================================================================
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "compiler/common.hpp"
#include "compiler/token.hpp"

namespace educ {

// --- forward declarations ----------------------------------------------------
struct Program;
struct Block;
struct VarDecl;
struct ExprStmt;
struct IfStmt;
struct WhileStmt;
struct ForStmt;
struct PrintStmt;
struct Assign;
struct BinaryOp;
struct UnaryOp;
struct Identifier;
struct Literal;

class Visitor {
public:
    virtual ~Visitor() = default;
    virtual void visit(Program&) = 0;
    virtual void visit(Block&) = 0;
    virtual void visit(VarDecl&) = 0;
    virtual void visit(ExprStmt&) = 0;
    virtual void visit(IfStmt&) = 0;
    virtual void visit(WhileStmt&) = 0;
    virtual void visit(ForStmt&) = 0;
    virtual void visit(PrintStmt&) = 0;
    virtual void visit(Assign&) = 0;
    virtual void visit(BinaryOp&) = 0;
    virtual void visit(UnaryOp&) = 0;
    virtual void visit(Identifier&) = 0;
    virtual void visit(Literal&) = 0;
};

enum class NodeKind {
    Program,
    Block,
    VarDecl,
    ExprStmt,
    If,
    While,
    For,
    Print,
    Assign,
    BinaryOp,
    UnaryOp,
    Identifier,
    Literal
};

const char* node_kind_name(NodeKind kind);

// -----------------------------------------------------------------------------
// Node
// -----------------------------------------------------------------------------
struct Node {
    NodeKind kind;
    SourceLocation location;
    int id = 0;  // stable, parse-order id; the GUI uses it as a React key and
                 // to map a clicked tree node back to a source line.

    explicit Node(NodeKind k, SourceLocation loc) : kind(k), location(loc) {}
    virtual ~Node() = default;

    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;

    virtual void accept(Visitor& visitor) = 0;
};

// Expressions carry a type, filled in by the semantic analyzer. Before that
// pass runs it is Type::Unknown -- which is exactly what the GUI displays when
// a program has syntax errors and never reached semantic analysis.
struct Expr : Node {
    Type type = Type::Unknown;

    // How deep this subtree is (a leaf is 1). The parser maintains it and
    // refuses to build a tree deeper than its limit.
    //
    // This is not about parsing. A left-associative chain such as
    //     1 + 1 + 1 + ... (2000 terms)
    // is parsed ITERATIVELY by a loop, so no recursion guard can see it -- yet
    // it produces a tree 2000 levels deep, and every later phase walks that
    // tree RECURSIVELY: type checking, IR generation, JSON serialization, the
    // text dump, and the destructor itself. The expression parsed happily and
    // then overflowed the stack somewhere downstream.
    int depth = 1;

    using Node::Node;
};

struct Stmt : Node {
    using Node::Node;
};

using ExprPtr = std::unique_ptr<Expr>;
using StmtPtr = std::unique_ptr<Stmt>;

// -----------------------------------------------------------------------------
// Expressions
// -----------------------------------------------------------------------------

// A literal keeps its raw lexeme *and* a decoded value. Keeping the lexeme lets
// the GUI echo exactly what the student typed; keeping the decoded value lets
// the constant folder work without re-parsing text.
struct Literal : Expr {
    TokenType literalType;  // IntLiteral / FloatLiteral / CharLiteral / BoolLiteral
    std::string lexeme;

    long long intValue = 0;
    double floatValue = 0.0;
    char charValue = '\0';
    bool boolValue = false;

    Literal(TokenType lt, std::string lex, SourceLocation loc)
        : Expr(NodeKind::Literal, loc), literalType(lt), lexeme(std::move(lex)) {}

    void accept(Visitor& v) override { v.visit(*this); }
};

struct Identifier : Expr {
    std::string name;
    int symbolId = -1;  // filled by the semantic analyzer; -1 means unresolved

    Identifier(std::string n, SourceLocation loc)
        : Expr(NodeKind::Identifier, loc), name(std::move(n)) {}

    void accept(Visitor& v) override { v.visit(*this); }
};

struct BinaryOp : Expr {
    TokenType op;
    ExprPtr left;
    ExprPtr right;

    BinaryOp(TokenType o, ExprPtr l, ExprPtr r, SourceLocation loc)
        : Expr(NodeKind::BinaryOp, loc), op(o), left(std::move(l)), right(std::move(r)) {}

    void accept(Visitor& v) override { v.visit(*this); }

    bool isLogical() const { return op == TokenType::AndAnd || op == TokenType::OrOr; }
    bool isComparison() const {
        return op == TokenType::Equal || op == TokenType::NotEqual || op == TokenType::Less ||
               op == TokenType::LessEqual || op == TokenType::Greater ||
               op == TokenType::GreaterEqual;
    }
};

struct UnaryOp : Expr {
    TokenType op;  // Minus or Bang
    ExprPtr operand;

    UnaryOp(TokenType o, ExprPtr e, SourceLocation loc)
        : Expr(NodeKind::UnaryOp, loc), op(o), operand(std::move(e)) {}

    void accept(Visitor& v) override { v.visit(*this); }
};

// Assignment is an *expression* so that `a = b = 0` chains right-associatively
// and so the type checker handles it with the same machinery as everything
// else. Statement-level assignments are wrapped in an ExprStmt.
struct Assign : Expr {
    std::string name;
    SourceLocation nameLocation;
    ExprPtr value;
    int symbolId = -1;

    Assign(std::string n, SourceLocation nameLoc, ExprPtr v, SourceLocation loc)
        : Expr(NodeKind::Assign, loc),
          name(std::move(n)),
          nameLocation(nameLoc),
          value(std::move(v)) {}

    void accept(Visitor& v) override { v.visit(*this); }
};

// -----------------------------------------------------------------------------
// Statements
// -----------------------------------------------------------------------------

// One name in a declaration: `int a = 1, b;` has two declarators.
struct Declarator {
    std::string name;
    SourceLocation location;
    ExprPtr init;  // may be null
    int symbolId = -1;
};

struct VarDecl : Stmt {
    Type declaredType = Type::Unknown;
    std::string typeLexeme;
    std::vector<Declarator> declarators;

    VarDecl(Type t, std::string lex, SourceLocation loc)
        : Stmt(NodeKind::VarDecl, loc), declaredType(t), typeLexeme(std::move(lex)) {}

    void accept(Visitor& v) override { v.visit(*this); }
};

struct ExprStmt : Stmt {
    ExprPtr expression;

    ExprStmt(ExprPtr e, SourceLocation loc)
        : Stmt(NodeKind::ExprStmt, loc), expression(std::move(e)) {}

    void accept(Visitor& v) override { v.visit(*this); }
};

struct Block : Stmt {
    std::vector<StmtPtr> statements;
    int scopeId = -1;  // filled by the semantic analyzer, shown in the GUI

    explicit Block(SourceLocation loc) : Stmt(NodeKind::Block, loc) {}

    void accept(Visitor& v) override { v.visit(*this); }
};

struct IfStmt : Stmt {
    ExprPtr condition;
    StmtPtr thenBranch;
    StmtPtr elseBranch;  // may be null

    explicit IfStmt(SourceLocation loc) : Stmt(NodeKind::If, loc) {}

    void accept(Visitor& v) override { v.visit(*this); }
};

struct WhileStmt : Stmt {
    ExprPtr condition;
    StmtPtr body;

    explicit WhileStmt(SourceLocation loc) : Stmt(NodeKind::While, loc) {}

    void accept(Visitor& v) override { v.visit(*this); }
};

// `for (init; cond; update) body`
//   init   : a declaration or an expression statement, or null
//   cond   : an expression, or null (an absent condition means "true")
//   update : an expression, or null
// The for statement opens its own scope so that `for (int i = 0; ...)` does not
// leak `i` into the enclosing scope.
struct ForStmt : Stmt {
    StmtPtr init;
    ExprPtr condition;
    ExprPtr update;
    StmtPtr body;
    int scopeId = -1;

    explicit ForStmt(SourceLocation loc) : Stmt(NodeKind::For, loc) {}

    void accept(Visitor& v) override { v.visit(*this); }
};

// `print` is a statement rather than a library call: EduLang has no functions,
// and making output a first-class statement is what lets every example program
// be observable (and therefore testable by the interpreter and the VM).
struct PrintStmt : Stmt {
    ExprPtr value;

    explicit PrintStmt(SourceLocation loc) : Stmt(NodeKind::Print, loc) {}

    void accept(Visitor& v) override { v.visit(*this); }
};

struct Program : Node {
    std::vector<StmtPtr> statements;
    int scopeId = 0;  // the global scope

    Program() : Node(NodeKind::Program, SourceLocation(1, 1)) {}

    void accept(Visitor& v) override { v.visit(*this); }
};

using ProgramPtr = std::unique_ptr<Program>;

// --- helpers -----------------------------------------------------------------

// The label the GUI puts inside a tree node: "+" for a BinaryOp, the name for
// an Identifier, the lexeme for a Literal, and the kind name otherwise.
std::string node_label(const Node& node);

// Indented plain-text dump, used by the educc CLI and by golden tests.
std::string ast_to_text(const Node& node);

}  // namespace educ

// =============================================================================
//  semantic.hpp -- Scope resolution and type checking.
//
//  EDUCATIONAL NOTE
//  ----------------
//  The parser proves a program is well-FORMED. The semantic analyzer proves it
//  is well-DEFINED. `x = y + 1;` parses perfectly whether or not `x` and `y`
//  exist or have compatible types; only this pass can tell.
//
//  It is a single post-order walk of the AST that does three jobs at once:
//
//    1. RESOLUTION  -- bind each Identifier to a Symbol (scope stack lookup)
//    2. TYPE CHECK  -- compute a Type for every expression bottom-up, and
//                      verify each operator's operands
//    3. ANNOTATION  -- write the resolved type and symbol id back into the AST,
//                      so IR generation never has to ask again. This is why
//                      irgen can emit the right widening casts without
//                      re-running any analysis.
//
//  ERROR CASCADES AND THE POISON TYPE
//  Reporting one mistake must not trigger ten follow-ups. When a sub-expression
//  is bad the analyzer gives it Type::Error, and every rule treats Error as
//  "compatible with anything". So `undeclared + 1 > 2.0` reports exactly one
//  error (the undeclared name) instead of three.
//
//  WHY THE UNINITIALIZED CHECK IS A WARNING
//  Proving a variable is definitely assigned before use needs real dataflow
//  analysis over the control-flow graph. This pass is flow-INSENSITIVE: it
//  marks a variable initialized as soon as it walks past any assignment to it,
//  wherever that assignment sits. That is cheap and catches the common case,
//  but it can be wrong in both directions, so it reports a warning rather than
//  an error, and only once per variable to keep the error panel readable.
// =============================================================================
#pragma once

#include <unordered_set>

#include "compiler/ast.hpp"
#include "compiler/common.hpp"
#include "compiler/symbol_table.hpp"

namespace educ {

class SemanticAnalyzer : public Visitor {
public:
    explicit SemanticAnalyzer(Diagnostics& diagnostics);

    // Analyzes the whole program, annotating it in place.
    void analyze(Program& program);

    const SymbolTable& symbolTable() const { return symbols_; }
    SymbolTable& symbolTable() { return symbols_; }

    // --- Visitor ------------------------------------------------------------
    void visit(Program& node) override;
    void visit(Block& node) override;
    void visit(VarDecl& node) override;
    void visit(ExprStmt& node) override;
    void visit(IfStmt& node) override;
    void visit(WhileStmt& node) override;
    void visit(ForStmt& node) override;
    void visit(PrintStmt& node) override;
    void visit(Assign& node) override;
    void visit(BinaryOp& node) override;
    void visit(UnaryOp& node) override;
    void visit(Identifier& node) override;
    void visit(Literal& node) override;

private:
    // Visits an expression and returns its resolved type.
    Type typeOf(Expr* expr);

    // Checks that a condition expression is bool; reports otherwise.
    void requireBoolCondition(Expr* condition, const char* construct);

    // Reports `Operator 'op' cannot be applied to A and B`.
    void reportBadOperands(TokenType op, Type left, Type right, SourceLocation where);

    // True when the expression is a literal whose value is zero.
    static bool isLiteralZero(const Expr* expr);

    Diagnostics& diagnostics_;
    SymbolTable symbols_;

    // Variables already warned about, so a loop body cannot produce the same
    // "may be used before initialized" warning on every iteration of the walk.
    std::unordered_set<int> warnedUninitialized_;
};

// Convenience wrapper: analyzes and returns the populated symbol table.
SymbolTable analyze(Program& program, Diagnostics& diagnostics);

}  // namespace educ

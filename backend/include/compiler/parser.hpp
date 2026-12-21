// =============================================================================
//  parser.hpp -- Recursive-descent parser for EduLang.
//
//  EDUCATIONAL NOTE
//  ----------------
//  WHY ONE FUNCTION PER PRECEDENCE LEVEL
//  A grammar written as
//        expr -> expr '+' expr | expr '*' expr | ...
//  is ambiguous: it does not say whether a + b * c groups as (a+b)*c or
//  a+(b*c). The standard fix is to *stratify* the grammar, giving each
//  precedence level its own non-terminal, each of which calls the next-tighter
//  level:
//
//      assignment  ->  IDENT '=' assignment | logicalOr      (right assoc)
//      logicalOr   ->  logicalAnd  { '||' logicalAnd }       (loosest)
//      logicalAnd  ->  equality    { '&&' equality }
//      equality    ->  relational  { ('=='|'!=') relational }
//      relational  ->  additive    { ('<'|'<='|'>'|'>=') additive }
//      additive    ->  multiplicative { ('+'|'-') multiplicative }
//      multiplicative -> unary     { ('*'|'/'|'%') unary }
//      unary       ->  ('-'|'!') unary | primary             (tightest)
//      primary     ->  literal | IDENT | '(' expression ')'
//
//  Each non-terminal becomes exactly one function, and precedence falls out of
//  the *call order* -- no precedence table, no operator stack. Left-associative
//  levels use a `while` loop that folds leftwards; the one right-associative
//  level (assignment) uses recursion instead.
//
//  ERROR RECOVERY (PANIC MODE)
//  On an unexpected token the parser throws an internal sentinel, unwinds to
//  the enclosing statement loop, and then *synchronizes*: it discards tokens
//  until it is past a ';' or sitting on a token that can begin a statement.
//  That way one missing semicolon costs one error message instead of a cascade,
//  and several independent syntax errors are reported in a single run.
// =============================================================================
#pragma once

#include <memory>
#include <string>

#include "compiler/ast.hpp"
#include "compiler/common.hpp"
#include "compiler/token.hpp"

namespace educ {

class Parser {
public:
    Parser(TokenList tokens, Diagnostics& diagnostics);

    // Always returns a Program node, never null -- possibly a partial one when
    // errors occurred. Returning a partial tree is what lets the GUI show "the
    // parser got this far" instead of an empty panel.
    ProgramPtr parse();

private:
    // Internal sentinel for panic-mode recovery. It never escapes parse().
    struct ParseError {};

    // --- token cursor -------------------------------------------------------
    const Token& peek() const;
    const Token& previous() const;
    bool atEnd() const;
    bool check(TokenType type) const;
    const Token& advance();
    bool match(TokenType type);

    // Consumes `type` or reports "Expected X but found Y" and throws.
    const Token& expect(TokenType type, const std::string& context);

    [[noreturn]] void fail(const Token& token, std::string message, std::string hint = {});

    // Sets node.depth from its children and rejects a tree that is too deep.
    void setDepth(Expr& node, int childDepth);
    static int depthOf(const Expr* expr);
    void synchronize();
    static bool isStatementStart(TokenType type);

    // --- grammar ------------------------------------------------------------
    StmtPtr declarationOrStatement();
    bool looksLikeDeclaration() const;
    StmtPtr varDeclaration(bool consumeSemicolon);

    StmtPtr statement();
    StmtPtr block();
    StmtPtr ifStatement();
    StmtPtr whileStatement();
    StmtPtr forStatement();
    StmtPtr printStatement();
    StmtPtr expressionStatement();

    ExprPtr expression();
    ExprPtr assignment();
    ExprPtr logicalOr();
    ExprPtr logicalAnd();
    ExprPtr equality();
    ExprPtr relational();
    ExprPtr additive();
    ExprPtr multiplicative();
    ExprPtr unary();
    ExprPtr primary();

    // Stamps a sequential id on a freshly built node.
    template <typename T>
    std::unique_ptr<T> make(std::unique_ptr<T> node) {
        node->id = nextId_++;
        return node;
    }

    TokenList tokens_;
    Diagnostics& diagnostics_;
    std::size_t current_ = 0;
    int nextId_ = 1;
    int depth_ = 0;  // recursion guard against adversarial input like "((((((..."

    static constexpr int kMaxDepth = 200;
};

// Convenience wrapper.
ProgramPtr parse(TokenList tokens, Diagnostics& diagnostics);

}  // namespace educ

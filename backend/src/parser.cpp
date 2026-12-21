#include "compiler/parser.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace educ {
namespace {

// RAII recursion guard. Deeply nested input such as "((((((((1" must produce an
// error, not a stack overflow -- the server parses untrusted text.
struct DepthGuard {
    int& depth;
    explicit DepthGuard(int& d) : depth(d) { ++depth; }
    ~DepthGuard() { --depth; }
    DepthGuard(const DepthGuard&) = delete;
    DepthGuard& operator=(const DepthGuard&) = delete;
};

// Decodes a char literal's lexeme ('a', '\n', ...) into its value.
char decodeCharLiteral(const std::string& lexeme) {
    // lexeme includes the surrounding quotes.
    if (lexeme.size() < 3) {
        return '\0';
    }
    if (lexeme[1] != '\\') {
        return lexeme[1];
    }
    if (lexeme.size() < 4) {
        return '\0';
    }
    switch (lexeme[2]) {
        case 'n':  return '\n';
        case 't':  return '\t';
        case 'r':  return '\r';
        case '0':  return '\0';
        case '\\': return '\\';
        case '\'': return '\'';
        case '"':  return '"';
        default:   return lexeme[2];
    }
}

}  // namespace

Parser::Parser(TokenList tokens, Diagnostics& diagnostics)
    : tokens_(std::move(tokens)), diagnostics_(diagnostics) {
    if (tokens_.empty()) {
        tokens_.push_back(Token(TokenType::EndOfFile, "", 1, 1));
    }
}

// --- token cursor -----------------------------------------------------------

const Token& Parser::peek() const { return tokens_[current_]; }

const Token& Parser::previous() const {
    return tokens_[current_ == 0 ? 0 : current_ - 1];
}

bool Parser::atEnd() const { return peek().type == TokenType::EndOfFile; }

bool Parser::check(TokenType type) const { return peek().type == type; }

const Token& Parser::advance() {
    if (!atEnd()) {
        ++current_;
    }
    return previous();
}

bool Parser::match(TokenType type) {
    if (!check(type)) {
        return false;
    }
    advance();
    return true;
}

const Token& Parser::expect(TokenType type, const std::string& context) {
    if (check(type)) {
        return advance();
    }
    std::string hint;
    if (type == TokenType::Semicolon) {
        hint = "Every statement in EduLang ends with ';'.";
    } else if (type == TokenType::RParen) {
        hint = "Check that every '(' has a matching ')'.";
    } else if (type == TokenType::RBrace) {
        hint = "Check that every '{' has a matching '}'.";
    } else if (type == TokenType::Identifier) {
        hint = "An identifier starts with a letter or '_'.";
    }
    fail(peek(),
         "Expected " + describe_token_type(type) + " " + context + " but found " +
             describe_token(peek()),
         std::move(hint));
}

int Parser::depthOf(const Expr* expr) { return expr == nullptr ? 0 : expr->depth; }

void Parser::setDepth(Expr& node, int childDepth) {
    node.depth = childDepth + 1;
    if (node.depth > kMaxDepth) {
        // Reported at the current token, which is where the chain got too long.
        fail(peek(), "Expression is nested too deeply",
             "Split it into several statements, or use fewer operators in one "
             "expression.");
    }
}

void Parser::fail(const Token& token, std::string message, std::string hint) {
    diagnostics_.error(ErrorKind::Syntax, std::move(message), token.location(), std::move(hint),
                       token.length());
    throw ParseError{};
}

// Tokens that can legally begin a statement or declaration. These are the
// "anchor" tokens panic-mode recovery resynchronizes onto.
bool Parser::isStatementStart(TokenType type) {
    switch (type) {
        case TokenType::KwInt:
        case TokenType::KwFloat:
        case TokenType::KwChar:
        case TokenType::KwBool:
        case TokenType::KwIf:
        case TokenType::KwWhile:
        case TokenType::KwFor:
        case TokenType::KwPrint:
        case TokenType::LBrace:
        case TokenType::RBrace:
            return true;
        default:
            return false;
    }
}

void Parser::synchronize() {
    // Panic-mode recovery: discard tokens until the parser is somewhere it can
    // plausibly start a new statement.
    //
    // The subtle part is the FIRST token. Textbook versions unconditionally
    // consume the offending token, on the theory that the error happened in the
    // middle of a statement. But the single most common syntax error is a
    // missing ';', and there the offending token is the first token of the
    // *next* statement:
    //
    //      int a = 1        <- ';' missing
    //      int b = 2        <- reported here, on 'int'
    //
    // Consuming that 'int' would swallow the whole following declaration and
    // hide its own missing semicolon, so only one error would ever be reported.
    // Checking for an anchor token before consuming is what lets several
    // independent errors surface in one run.
    if (isStatementStart(peek().type)) {
        return;
    }
    if (!atEnd()) {
        advance();
    }
    while (!atEnd()) {
        // Just consumed a ';' -- the next token starts a fresh statement.
        if (previous().type == TokenType::Semicolon) {
            return;
        }
        if (isStatementStart(peek().type)) {
            return;
        }
        advance();
    }
}

// --- grammar ----------------------------------------------------------------

ProgramPtr Parser::parse() {
    auto program = std::make_unique<Program>();
    program->id = nextId_++;

    while (!atEnd()) {
        const std::size_t before = current_;
        try {
            if (check(TokenType::RBrace)) {
                // A stray '}' at top level: report once and drop it, rather
                // than letting statement() produce a confusing message.
                diagnostics_.error(ErrorKind::Syntax, "Unexpected token '}'", peek().location(),
                                   "There is no matching '{' for this closing brace.", 1);
                advance();
                continue;
            }
            if (auto stmt = declarationOrStatement()) {
                program->statements.push_back(std::move(stmt));
            }
        } catch (const ParseError&) {
            synchronize();
        }
        // Guarantee forward progress even if a recovery path consumed nothing.
        if (current_ == before && !atEnd()) {
            advance();
        }
        if (diagnostics_.limitReached()) {
            break;
        }
    }
    return program;
}

bool Parser::looksLikeDeclaration() const { return isTypeKeyword(peek().type); }

StmtPtr Parser::declarationOrStatement() {
    if (looksLikeDeclaration()) {
        return varDeclaration(/*consumeSemicolon=*/true);
    }
    return statement();
}

StmtPtr Parser::varDeclaration(bool consumeSemicolon) {
    const Token& typeToken = advance();  // the type keyword
    auto decl = std::make_unique<VarDecl>(typeFromKeyword(typeToken.type), typeToken.lexeme,
                                          typeToken.location());
    decl->id = nextId_++;

    // declarator { ',' declarator }
    do {
        const Token& nameToken = expect(TokenType::Identifier, "in declaration");
        Declarator d;
        d.name = nameToken.lexeme;
        d.location = nameToken.location();
        if (match(TokenType::Assign)) {
            // Note: the initializer is a full expression but NOT an assignment,
            // so `int a = b = 1;` is rejected. Keeping initializers simple
            // avoids a confusing interaction with multiple declarators.
            d.init = logicalOr();
        }
        decl->declarators.push_back(std::move(d));
    } while (match(TokenType::Comma));

    if (consumeSemicolon) {
        expect(TokenType::Semicolon, "after declaration");
    }
    return decl;
}

StmtPtr Parser::statement() {
    // Statements nest through if/while/for just as expressions nest through
    // parentheses, so statement recursion needs the same bound. Without it,
    //     if (true) if (true) if (true) ... print(1);
    // recurses once per 'if' with nothing to stop it. On Linux's 8 MB stack a
    // few hundred levels survive; Windows gives a thread 1 MB by default, and
    // the same input crashes. Found by Robustness.PathologicalNesting on MSVC.
    DepthGuard guard(depth_);
    if (depth_ > kMaxDepth) {
        fail(peek(), "Statements are nested too deeply",
             "Simplify the nesting of if, while and for statements.");
    }

    switch (peek().type) {
        case TokenType::LBrace:
            return block();
        case TokenType::KwIf:
            return ifStatement();
        case TokenType::KwWhile:
            return whileStatement();
        case TokenType::KwFor:
            return forStatement();
        case TokenType::KwPrint:
            return printStatement();
        case TokenType::Semicolon: {
            // The empty statement. Accepted and dropped: `while (c) ;` is a
            // legitimate (if odd) loop.
            advance();
            return nullptr;
        }
        default:
            return expressionStatement();
    }
}

StmtPtr Parser::block() {
    DepthGuard guard(depth_);
    if (depth_ > kMaxDepth) {
        fail(peek(), "Program is nested too deeply", "Simplify the nesting of blocks.");
    }

    const Token& brace = expect(TokenType::LBrace, "to open a block");
    auto blk = std::make_unique<Block>(brace.location());
    blk->id = nextId_++;

    while (!check(TokenType::RBrace) && !atEnd()) {
        const std::size_t before = current_;
        try {
            if (auto stmt = declarationOrStatement()) {
                blk->statements.push_back(std::move(stmt));
            }
        } catch (const ParseError&) {
            synchronize();
            // synchronize() stops *on* '}' so the enclosing block can close
            // itself normally rather than swallowing the brace.
        }
        if (current_ == before && !atEnd()) {
            advance();
        }
        if (diagnostics_.limitReached()) {
            break;
        }
    }
    expect(TokenType::RBrace, "to close a block");
    return blk;
}

StmtPtr Parser::ifStatement() {
    const Token& kw = advance();  // 'if'
    auto node = std::make_unique<IfStmt>(kw.location());
    node->id = nextId_++;

    expect(TokenType::LParen, "after 'if'");
    node->condition = expression();
    expect(TokenType::RParen, "after the if condition");
    node->thenBranch = statement();

    // The dangling-else problem: `if (a) if (b) x; else y;` is ambiguous in the
    // grammar. Binding `else` to the *nearest* unmatched `if` is the standard
    // resolution, and it happens automatically here because this recursive call
    // consumes the `else` before the outer invocation ever sees it.
    if (match(TokenType::KwElse)) {
        node->elseBranch = statement();
    }
    return node;
}

StmtPtr Parser::whileStatement() {
    const Token& kw = advance();  // 'while'
    auto node = std::make_unique<WhileStmt>(kw.location());
    node->id = nextId_++;

    expect(TokenType::LParen, "after 'while'");
    node->condition = expression();
    expect(TokenType::RParen, "after the while condition");
    node->body = statement();
    return node;
}

StmtPtr Parser::forStatement() {
    const Token& kw = advance();  // 'for'
    auto node = std::make_unique<ForStmt>(kw.location());
    node->id = nextId_++;

    expect(TokenType::LParen, "after 'for'");

    // init: declaration | expression | empty
    if (match(TokenType::Semicolon)) {
        node->init = nullptr;
    } else if (looksLikeDeclaration()) {
        node->init = varDeclaration(/*consumeSemicolon=*/true);
    } else {
        node->init = expressionStatement();
    }

    // condition: expression | empty (an absent condition means "always true")
    if (!check(TokenType::Semicolon)) {
        node->condition = expression();
    }
    expect(TokenType::Semicolon, "after the for condition");

    // update: expression | empty
    if (!check(TokenType::RParen)) {
        node->update = expression();
    }
    expect(TokenType::RParen, "after the for clauses");

    node->body = statement();
    return node;
}

StmtPtr Parser::printStatement() {
    const Token& kw = advance();  // 'print'
    auto node = std::make_unique<PrintStmt>(kw.location());
    node->id = nextId_++;

    expect(TokenType::LParen, "after 'print'");
    node->value = expression();
    expect(TokenType::RParen, "after the print argument");
    expect(TokenType::Semicolon, "after print statement");
    return node;
}

StmtPtr Parser::expressionStatement() {
    const Token& start = peek();
    ExprPtr expr = expression();
    expect(TokenType::Semicolon, "after expression");
    auto node = std::make_unique<ExprStmt>(std::move(expr), start.location());
    node->id = nextId_++;
    return node;
}

// --- expressions ------------------------------------------------------------

ExprPtr Parser::expression() { return assignment(); }

ExprPtr Parser::assignment() {
    DepthGuard guard(depth_);
    if (depth_ > kMaxDepth) {
        fail(peek(), "Expression is nested too deeply", "Split it into several statements.");
    }

    // Parse the next-tighter level first, then check for '='. This is the
    // standard trick for right-associative operators in recursive descent:
    // after seeing '=', recurse into assignment() again so that a = b = c
    // groups as a = (b = c).
    ExprPtr left = logicalOr();

    if (check(TokenType::Assign)) {
        const Token& eq = advance();
        ExprPtr value = assignment();  // right-associative

        // The left-hand side must be assignable. EduLang's only l-value is a
        // plain variable name, which makes this check a single `if`.
        if (left->kind != NodeKind::Identifier) {
            diagnostics_.error(ErrorKind::Syntax, "Left-hand side of '=' is not a variable",
                               left->location,
                               "You can only assign to a variable name, as in 'x = 1;'.", 1);
            throw ParseError{};
        }
        auto* ident = static_cast<Identifier*>(left.get());
        const int childDepth = depthOf(value.get());
        auto node = std::make_unique<Assign>(ident->name, ident->location, std::move(value),
                                            eq.location());
        node->id = nextId_++;
        setDepth(*node, childDepth);
        return node;
    }
    return left;
}

// Each of the following levels is the same shape: parse the tighter level, then
// fold any run of same-precedence operators leftwards. That loop is what makes
// these operators LEFT-associative: a - b - c becomes (a - b) - c.
ExprPtr Parser::logicalOr() {
    ExprPtr expr = logicalAnd();
    while (check(TokenType::OrOr)) {
        const Token& op = advance();
        ExprPtr right = logicalAnd();
        const int childDepth = std::max(depthOf(expr.get()), depthOf(right.get()));
        auto node = std::make_unique<BinaryOp>(op.type, std::move(expr), std::move(right),
                                               op.location());
        node->id = nextId_++;
        setDepth(*node, childDepth);
        expr = std::move(node);
    }
    return expr;
}

ExprPtr Parser::logicalAnd() {
    ExprPtr expr = equality();
    while (check(TokenType::AndAnd)) {
        const Token& op = advance();
        ExprPtr right = equality();
        const int childDepth = std::max(depthOf(expr.get()), depthOf(right.get()));
        auto node = std::make_unique<BinaryOp>(op.type, std::move(expr), std::move(right),
                                               op.location());
        node->id = nextId_++;
        setDepth(*node, childDepth);
        expr = std::move(node);
    }
    return expr;
}

ExprPtr Parser::equality() {
    ExprPtr expr = relational();
    while (check(TokenType::Equal) || check(TokenType::NotEqual)) {
        const Token& op = advance();
        ExprPtr right = relational();
        const int childDepth = std::max(depthOf(expr.get()), depthOf(right.get()));
        auto node = std::make_unique<BinaryOp>(op.type, std::move(expr), std::move(right),
                                               op.location());
        node->id = nextId_++;
        setDepth(*node, childDepth);
        expr = std::move(node);
    }
    return expr;
}

ExprPtr Parser::relational() {
    ExprPtr expr = additive();
    while (check(TokenType::Less) || check(TokenType::LessEqual) || check(TokenType::Greater) ||
           check(TokenType::GreaterEqual)) {
        const Token& op = advance();
        ExprPtr right = additive();
        const int childDepth = std::max(depthOf(expr.get()), depthOf(right.get()));
        auto node = std::make_unique<BinaryOp>(op.type, std::move(expr), std::move(right),
                                               op.location());
        node->id = nextId_++;
        setDepth(*node, childDepth);
        expr = std::move(node);
    }
    return expr;
}

ExprPtr Parser::additive() {
    ExprPtr expr = multiplicative();
    while (check(TokenType::Plus) || check(TokenType::Minus)) {
        const Token& op = advance();
        ExprPtr right = multiplicative();
        const int childDepth = std::max(depthOf(expr.get()), depthOf(right.get()));
        auto node = std::make_unique<BinaryOp>(op.type, std::move(expr), std::move(right),
                                               op.location());
        node->id = nextId_++;
        setDepth(*node, childDepth);
        expr = std::move(node);
    }
    return expr;
}

ExprPtr Parser::multiplicative() {
    ExprPtr expr = unary();
    while (check(TokenType::Star) || check(TokenType::Slash) || check(TokenType::Percent)) {
        const Token& op = advance();
        ExprPtr right = unary();
        const int childDepth = std::max(depthOf(expr.get()), depthOf(right.get()));
        auto node = std::make_unique<BinaryOp>(op.type, std::move(expr), std::move(right),
                                               op.location());
        node->id = nextId_++;
        setDepth(*node, childDepth);
        expr = std::move(node);
    }
    return expr;
}

ExprPtr Parser::unary() {
    DepthGuard guard(depth_);
    if (depth_ > kMaxDepth) {
        fail(peek(), "Expression is nested too deeply", "Split it into several statements.");
    }
    // Prefix operators are right-associative by nature: --x is -(-x).
    if (check(TokenType::Minus) || check(TokenType::Bang)) {
        const Token& op = advance();
        ExprPtr operand = unary();
        const int childDepth = depthOf(operand.get());
        auto node = std::make_unique<UnaryOp>(op.type, std::move(operand), op.location());
        node->id = nextId_++;
        setDepth(*node, childDepth);
        return node;
    }
    return primary();
}

ExprPtr Parser::primary() {
    DepthGuard guard(depth_);
    if (depth_ > kMaxDepth) {
        fail(peek(), "Expression is nested too deeply", "Split it into several statements.");
    }

    const Token& token = peek();
    switch (token.type) {
        case TokenType::IntLiteral: {
            advance();
            auto node = std::make_unique<Literal>(TokenType::IntLiteral, token.lexeme,
                                                  token.location());
            node->id = nextId_++;
            node->intValue = std::strtoll(token.lexeme.c_str(), nullptr, 10);
            return node;
        }
        case TokenType::FloatLiteral: {
            advance();
            auto node = std::make_unique<Literal>(TokenType::FloatLiteral, token.lexeme,
                                                  token.location());
            node->id = nextId_++;
            node->floatValue = std::strtod(token.lexeme.c_str(), nullptr);
            return node;
        }
        case TokenType::CharLiteral: {
            advance();
            auto node = std::make_unique<Literal>(TokenType::CharLiteral, token.lexeme,
                                                  token.location());
            node->id = nextId_++;
            node->charValue = decodeCharLiteral(token.lexeme);
            return node;
        }
        case TokenType::BoolLiteral: {
            advance();
            auto node = std::make_unique<Literal>(TokenType::BoolLiteral, token.lexeme,
                                                  token.location());
            node->id = nextId_++;
            node->boolValue = (token.lexeme == "true");
            return node;
        }
        case TokenType::Identifier: {
            advance();
            auto node = std::make_unique<Identifier>(token.lexeme, token.location());
            node->id = nextId_++;
            return node;
        }
        case TokenType::LParen: {
            advance();
            ExprPtr inner = expression();
            expect(TokenType::RParen, "to close a parenthesised expression");
            return inner;  // parentheses leave no node: they only affect shape
        }
        case TokenType::StringLiteral:
            fail(token, "String literals are not supported in expressions",
                 "EduLang lexes strings but its grammar has no use for them yet.");
        case TokenType::Invalid:
            fail(token, "Invalid token " + describe_token(token) + " in expression",
                 "See the lexical errors above.");
        default:
            fail(token, "Expected an expression but found " + describe_token(token),
                 "An expression is a number, a variable, or something built from them with "
                 "operators.");
    }
}

ProgramPtr parse(TokenList tokens, Diagnostics& diagnostics) {
    Parser parser(std::move(tokens), diagnostics);
    return parser.parse();
}

}  // namespace educ

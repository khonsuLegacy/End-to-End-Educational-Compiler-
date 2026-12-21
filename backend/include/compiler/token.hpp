// =============================================================================
//  token.hpp -- The lexer's output alphabet.
//
//  EDUCATIONAL NOTE
//  ----------------
//  Textbooks describe tokens with a coarse classification (KEYWORD, IDENTIFIER,
//  OPERATOR, ...). A real parser needs finer detail than that: it must tell '+'
//  from '*' to apply precedence. This file therefore carries BOTH:
//
//    TokenType     - fine grained (Plus, Star, KwWhile, ...) -> used by the parser
//    TokenCategory - the textbook class (OPERATOR, KEYWORD)  -> used by the GUI
//
//  Keeping the coarse label as a derived property (category_of) rather than a
//  separate field means the two can never drift out of sync.
// =============================================================================
#pragma once

#include <string>
#include <vector>

#include "compiler/common.hpp"

namespace educ {

enum class TokenType {
    // --- literals -----------------------------------------------------------
    IntLiteral,
    FloatLiteral,
    CharLiteral,
    BoolLiteral,
    StringLiteral,  // lexed but unused by the grammar (see docs/grammar.md)

    // --- identifiers --------------------------------------------------------
    Identifier,

    // --- keywords -----------------------------------------------------------
    KwInt,
    KwFloat,
    KwChar,
    KwBool,
    KwIf,
    KwElse,
    KwWhile,
    KwFor,
    KwPrint,

    // --- operators ----------------------------------------------------------
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    Assign,
    Equal,
    NotEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    AndAnd,
    OrOr,
    Bang,

    // --- separators ---------------------------------------------------------
    LParen,
    RParen,
    LBrace,
    RBrace,
    Semicolon,
    Comma,

    // --- control ------------------------------------------------------------
    EndOfFile,
    Invalid  // emitted for text the scanner could not classify
};

// The coarse, textbook-style classification shown in the GUI's token table.
enum class TokenCategory {
    Keyword,
    Identifier,
    IntLiteral,
    FloatLiteral,
    CharLiteral,
    BoolLiteral,
    StringLiteral,
    Operator,
    Separator,
    EndOfFile,
    Invalid
};

struct Token {
    TokenType type = TokenType::Invalid;
    std::string lexeme;  // exactly the characters that were matched
    int line = 0;        // 1-based
    int column = 0;      // 1-based, column of the token's first character

    Token() = default;
    Token(TokenType t, std::string lex, int ln, int col)
        : type(t), lexeme(std::move(lex)), line(ln), column(col) {}

    SourceLocation location() const { return SourceLocation(line, column); }

    // How many source characters this token occupies, for editor underlining.
    int length() const { return lexeme.empty() ? 1 : static_cast<int>(lexeme.size()); }
};

// --- classification helpers --------------------------------------------------

TokenCategory category_of(TokenType type);

// "KEYWORD", "IDENTIFIER", "OPERATOR", ... -- the label the GUI prints.
const char* category_label(TokenCategory category);

// A stable machine-readable name for the fine-grained type ("Plus", "KwWhile").
const char* token_type_name(TokenType type);

// A human-readable spelling used in parser error messages:
//   expected_description(TokenType::Semicolon) == "';'"
std::string describe_token_type(TokenType type);

// How a token that actually appeared is described in an error message.
std::string describe_token(const Token& token);

// True if the token type introduces a type name (int/float/char/bool).
bool isTypeKeyword(TokenType type);

// Maps a type keyword to the semantic Type. Returns Type::Unknown otherwise.
Type typeFromKeyword(TokenType type);

// Look a word up in the keyword table. Returns TokenType::Identifier when the
// word is not reserved. (Reserved words are recognised *after* scanning a full
// identifier -- the classic "identifier first, keyword lookup second" trick,
// which keeps the scanner's state machine small.)
TokenType keywordOrIdentifier(const std::string& word);

using TokenList = std::vector<Token>;

}  // namespace educ

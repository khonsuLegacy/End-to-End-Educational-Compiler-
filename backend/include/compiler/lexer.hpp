// =============================================================================
//  lexer.hpp -- Hand-written scanner for EduLang.
//
//  EDUCATIONAL NOTE
//  ----------------
//  This is a *hand-written* scanner, not a generated one (no lex/flex). It is
//  organised as a finite-state machine expressed directly in control flow:
//
//      start --digit-->  NUMBER  --'.'--> FRACTION --digit--> FRACTION
//      start --letter--> WORD    (then a keyword-table lookup)
//      start --'\''-->   CHARLIT
//      start --'"'-->    STRING
//      start --'/'-->    SLASH   --'/'--> LINE COMMENT
//                                --'*'--> BLOCK COMMENT
//
//  Two properties matter for a teaching tool and drive the whole design:
//
//   1. PRECISE POSITIONS. Every token records the 1-based line and column of
//      its first character, so the GUI can underline exactly the right text.
//      Positions are captured *before* consuming, never reconstructed after.
//
//   2. ERROR RECOVERY. A scanner that stops at the first bad character can
//      report only one problem per run. This one records the diagnostic,
//      skips the offending character, and keeps going -- so a student sees
//      every lexical error in a single compile.
// =============================================================================
#pragma once

#include <string>

#include "compiler/common.hpp"
#include "compiler/token.hpp"

namespace educ {

class Lexer {
public:
    // The lexer does not own the diagnostics sink: the pipeline does. Sharing
    // one sink across phases is what lets the GUI show lexical, syntax and
    // semantic problems in a single, ordered list.
    Lexer(std::string source, Diagnostics& diagnostics);

    // Scans the whole input. The returned list always ends with an EndOfFile
    // token, even when errors were reported, so the parser never has to
    // special-case an empty or truncated token stream.
    TokenList tokenize();

private:
    // --- character-level helpers (the FSM's transition primitives) ----------
    bool atEnd() const;
    char peek() const;         // current character, '\0' past the end
    char peekNext() const;     // one character of lookahead
    char advance();            // consume and return, maintaining line/column
    bool match(char expected);  // consume only if the next character matches

    void skipWhitespaceAndComments();

    // --- token scanners -----------------------------------------------------
    Token scanToken();
    Token scanNumber();
    Token scanWord();
    Token scanCharLiteral();
    Token scanStringLiteral();
    Token makeToken(TokenType type, std::string lexeme, int line, int column) const;

    void errorAt(int line, int column, std::string message, std::string hint = {}, int length = 1);

    std::string source_;
    Diagnostics& diagnostics_;

    std::size_t pos_ = 0;  // index of the next character to read
    int line_ = 1;         // 1-based
    int column_ = 1;       // 1-based
};

// Convenience wrapper for callers that only want the tokens.
TokenList tokenize(const std::string& source, Diagnostics& diagnostics);

}  // namespace educ

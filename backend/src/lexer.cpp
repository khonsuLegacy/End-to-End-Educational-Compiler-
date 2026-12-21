#include "compiler/lexer.hpp"

#include <cctype>

namespace educ {
namespace {

bool isIdentifierStart(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool isIdentifierPart(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool isDigit(char c) { return c >= '0' && c <= '9'; }

}  // namespace

Lexer::Lexer(std::string source, Diagnostics& diagnostics)
    : source_(std::move(source)), diagnostics_(diagnostics) {}

bool Lexer::atEnd() const { return pos_ >= source_.size(); }

char Lexer::peek() const { return atEnd() ? '\0' : source_[pos_]; }

char Lexer::peekNext() const {
    return (pos_ + 1 >= source_.size()) ? '\0' : source_[pos_ + 1];
}

char Lexer::advance() {
    if (atEnd()) {
        return '\0';
    }
    const char c = source_[pos_++];
    // Position bookkeeping lives in exactly one place. Every other function
    // goes through advance(), so line/column can never silently drift.
    if (c == '\n') {
        ++line_;
        column_ = 1;
    } else if (c == '\t') {
        // A tab advances to the next multiple-of-4 column. Editors differ, but
        // being consistent matters more than being universally right.
        column_ += 4 - ((column_ - 1) % 4);
    } else {
        ++column_;
    }
    return c;
}

bool Lexer::match(char expected) {
    if (atEnd() || source_[pos_] != expected) {
        return false;
    }
    advance();
    return true;
}

Token Lexer::makeToken(TokenType type, std::string lexeme, int line, int column) const {
    return Token(type, std::move(lexeme), line, column);
}

void Lexer::errorAt(int line, int column, std::string message, std::string hint, int length) {
    diagnostics_.error(ErrorKind::Lexical, std::move(message), SourceLocation(line, column),
                       std::move(hint), length);
}

void Lexer::skipWhitespaceAndComments() {
    for (;;) {
        const char c = peek();
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            advance();
            continue;
        }
        if (c == '/' && peekNext() == '/') {
            // Line comment: everything up to (but not including) the newline,
            // so the newline itself still updates the line counter.
            while (!atEnd() && peek() != '\n') {
                advance();
            }
            continue;
        }
        if (c == '/' && peekNext() == '*') {
            const int startLine = line_;
            const int startColumn = column_;
            advance();  // '/'
            advance();  // '*'
            bool closed = false;
            while (!atEnd()) {
                if (peek() == '*' && peekNext() == '/') {
                    advance();
                    advance();
                    closed = true;
                    break;
                }
                advance();
            }
            if (!closed) {
                errorAt(startLine, startColumn, "Unterminated block comment",
                        "Add a closing '*/' to end the comment.", 2);
            }
            continue;
        }
        return;
    }
}

Token Lexer::scanNumber() {
    const int startLine = line_;
    const int startColumn = column_;
    std::string lexeme;

    while (isDigit(peek())) {
        lexeme.push_back(advance());
    }

    bool isFloat = false;
    // A '.' only starts a fraction if a digit follows it. This keeps the door
    // open for a future '.' operator and rejects "12." cleanly.
    if (peek() == '.' && isDigit(peekNext())) {
        isFloat = true;
        lexeme.push_back(advance());  // '.'
        while (isDigit(peek())) {
            lexeme.push_back(advance());
        }
    }

    // --- malformed-number recovery -----------------------------------------
    // "1.2.3": a second '.' immediately after a float. Consume the whole run so
    // the parser is not handed the debris as separate tokens.
    if (peek() == '.' && isDigit(peekNext())) {
        while (peek() == '.' || isDigit(peek())) {
            lexeme.push_back(advance());
        }
        errorAt(startLine, startColumn, "Malformed number '" + lexeme + "': too many decimal points",
                "A float literal may contain only one '.', as in 1.23.",
                static_cast<int>(lexeme.size()));
        return makeToken(TokenType::Invalid, lexeme, startLine, startColumn);
    }

    // "12abc": a digit run glued to an identifier. Also a single bad token.
    if (isIdentifierStart(peek())) {
        while (isIdentifierPart(peek())) {
            lexeme.push_back(advance());
        }
        errorAt(startLine, startColumn, "Malformed number '" + lexeme + "'",
                "A number cannot be followed directly by letters. Did you mean to insert an "
                "operator or a space?",
                static_cast<int>(lexeme.size()));
        return makeToken(TokenType::Invalid, lexeme, startLine, startColumn);
    }

    // A trailing '.' with no digits after it, e.g. "12." at end of expression.
    if (peek() == '.') {
        lexeme.push_back(advance());
        errorAt(startLine, startColumn, "Malformed number '" + lexeme + "': missing digits after '.'",
                "Write 12.0 rather than 12.", static_cast<int>(lexeme.size()));
        return makeToken(TokenType::Invalid, lexeme, startLine, startColumn);
    }

    return makeToken(isFloat ? TokenType::FloatLiteral : TokenType::IntLiteral, lexeme, startLine,
                     startColumn);
}

Token Lexer::scanWord() {
    const int startLine = line_;
    const int startColumn = column_;
    std::string lexeme;
    while (isIdentifierPart(peek())) {
        lexeme.push_back(advance());
    }
    // Scan the maximal identifier first, then ask the keyword table. This is
    // the standard approach: it keeps the state machine small and makes adding
    // a keyword a one-line table change rather than a new FSM branch.
    return makeToken(keywordOrIdentifier(lexeme), lexeme, startLine, startColumn);
}

Token Lexer::scanCharLiteral() {
    const int startLine = line_;
    const int startColumn = column_;
    std::string lexeme;
    lexeme.push_back(advance());  // opening quote

    if (peek() == '\'') {
        lexeme.push_back(advance());
        errorAt(startLine, startColumn, "Empty character literal",
                "A character literal must contain exactly one character, as in 'a'.",
                static_cast<int>(lexeme.size()));
        return makeToken(TokenType::Invalid, lexeme, startLine, startColumn);
    }

    if (atEnd() || peek() == '\n') {
        errorAt(startLine, startColumn, "Unterminated character literal",
                "Add a closing single quote.", static_cast<int>(lexeme.size()));
        return makeToken(TokenType::Invalid, lexeme, startLine, startColumn);
    }

    // Escape sequences. Keeping this list short and explicit is deliberate:
    // an unknown escape is an error rather than a silent pass-through.
    if (peek() == '\\') {
        lexeme.push_back(advance());  // backslash
        if (atEnd() || peek() == '\n') {
            errorAt(startLine, startColumn, "Unterminated character literal",
                    "Add a closing single quote.", static_cast<int>(lexeme.size()));
            return makeToken(TokenType::Invalid, lexeme, startLine, startColumn);
        }
        const char esc = peek();
        if (esc != 'n' && esc != 't' && esc != 'r' && esc != '0' && esc != '\\' && esc != '\'' &&
            esc != '"') {
            errorAt(line_, column_, std::string("Unknown escape sequence '\\") + esc + "'",
                    "Valid escapes are \\n \\t \\r \\0 \\\\ \\' and \\\".", 2);
        }
        lexeme.push_back(advance());
    } else {
        lexeme.push_back(advance());  // the character itself
    }

    if (peek() != '\'') {
        // More than one character, e.g. 'ab'. Consume up to the closing quote
        // (or end of line) so the parser is not fed the remainder.
        while (!atEnd() && peek() != '\'' && peek() != '\n') {
            lexeme.push_back(advance());
        }
        if (peek() == '\'') {
            lexeme.push_back(advance());
            errorAt(startLine, startColumn, "Character literal " + lexeme + " contains more than one character",
                    "Use a string literal for more than one character.",
                    static_cast<int>(lexeme.size()));
        } else {
            errorAt(startLine, startColumn, "Unterminated character literal",
                    "Add a closing single quote.", static_cast<int>(lexeme.size()));
        }
        return makeToken(TokenType::Invalid, lexeme, startLine, startColumn);
    }

    lexeme.push_back(advance());  // closing quote
    return makeToken(TokenType::CharLiteral, lexeme, startLine, startColumn);
}

Token Lexer::scanStringLiteral() {
    const int startLine = line_;
    const int startColumn = column_;
    std::string lexeme;
    lexeme.push_back(advance());  // opening quote

    while (!atEnd() && peek() != '"' && peek() != '\n') {
        if (peek() == '\\') {
            lexeme.push_back(advance());
            if (atEnd() || peek() == '\n') {
                break;
            }
        }
        lexeme.push_back(advance());
    }

    if (peek() != '"') {
        errorAt(startLine, startColumn, "Unterminated string literal",
                "Add a closing double quote. Strings may not span lines in EduLang.",
                static_cast<int>(lexeme.size()));
        return makeToken(TokenType::Invalid, lexeme, startLine, startColumn);
    }

    lexeme.push_back(advance());  // closing quote
    return makeToken(TokenType::StringLiteral, lexeme, startLine, startColumn);
}

Token Lexer::scanToken() {
    const int startLine = line_;
    const int startColumn = column_;
    const char c = peek();

    if (isDigit(c)) {
        return scanNumber();
    }
    if (isIdentifierStart(c)) {
        return scanWord();
    }
    if (c == '\'') {
        return scanCharLiteral();
    }
    if (c == '"') {
        return scanStringLiteral();
    }

    advance();  // consume the punctuation character
    switch (c) {
        case '+': return makeToken(TokenType::Plus, "+", startLine, startColumn);
        case '-': return makeToken(TokenType::Minus, "-", startLine, startColumn);
        case '*': return makeToken(TokenType::Star, "*", startLine, startColumn);
        case '/': return makeToken(TokenType::Slash, "/", startLine, startColumn);
        case '%': return makeToken(TokenType::Percent, "%", startLine, startColumn);
        case '(': return makeToken(TokenType::LParen, "(", startLine, startColumn);
        case ')': return makeToken(TokenType::RParen, ")", startLine, startColumn);
        case '{': return makeToken(TokenType::LBrace, "{", startLine, startColumn);
        case '}': return makeToken(TokenType::RBrace, "}", startLine, startColumn);
        case ';': return makeToken(TokenType::Semicolon, ";", startLine, startColumn);
        case ',': return makeToken(TokenType::Comma, ",", startLine, startColumn);

        // Maximal munch: always prefer the two-character operator when the
        // second character is present. '=' vs '==' is the classic example.
        case '=':
            return match('=') ? makeToken(TokenType::Equal, "==", startLine, startColumn)
                              : makeToken(TokenType::Assign, "=", startLine, startColumn);
        case '!':
            return match('=') ? makeToken(TokenType::NotEqual, "!=", startLine, startColumn)
                              : makeToken(TokenType::Bang, "!", startLine, startColumn);
        case '<':
            return match('=') ? makeToken(TokenType::LessEqual, "<=", startLine, startColumn)
                              : makeToken(TokenType::Less, "<", startLine, startColumn);
        case '>':
            return match('=') ? makeToken(TokenType::GreaterEqual, ">=", startLine, startColumn)
                              : makeToken(TokenType::Greater, ">", startLine, startColumn);

        case '&':
            if (match('&')) {
                return makeToken(TokenType::AndAnd, "&&", startLine, startColumn);
            }
            errorAt(startLine, startColumn, "Invalid character '&'",
                    "EduLang has no bitwise '&'. Did you mean '&&' for logical and?");
            return makeToken(TokenType::Invalid, "&", startLine, startColumn);

        case '|':
            if (match('|')) {
                return makeToken(TokenType::OrOr, "||", startLine, startColumn);
            }
            errorAt(startLine, startColumn, "Invalid character '|'",
                    "EduLang has no bitwise '|'. Did you mean '||' for logical or?");
            return makeToken(TokenType::Invalid, "|", startLine, startColumn);

        default: {
            // Anything else -- '@', '#', '$', '?' ... -- is simply not part of
            // the language. Report it, consume it (already done above) and keep
            // scanning: that single skipped character is the recovery strategy.
            std::string lexeme(1, c);
            errorAt(startLine, startColumn, "Invalid character '" + lexeme + "' in source",
                    "This character is not part of EduLang. Remove it.");
            return makeToken(TokenType::Invalid, lexeme, startLine, startColumn);
        }
    }
}

TokenList Lexer::tokenize() {
    TokenList tokens;
    for (;;) {
        skipWhitespaceAndComments();
        if (atEnd()) {
            break;
        }
        const std::size_t before = pos_;
        Token token = scanToken();
        // Safety net: scanToken must always make progress. If a future edit
        // ever breaks that invariant this forces progress instead of hanging,
        // which matters because the server runs untrusted input.
        if (pos_ == before) {
            advance();
        }
        tokens.push_back(std::move(token));
        if (diagnostics_.limitReached()) {
            break;
        }
    }
    tokens.push_back(Token(TokenType::EndOfFile, "", line_, column_));
    return tokens;
}

TokenList tokenize(const std::string& source, Diagnostics& diagnostics) {
    Lexer lexer(source, diagnostics);
    return lexer.tokenize();
}

}  // namespace educ

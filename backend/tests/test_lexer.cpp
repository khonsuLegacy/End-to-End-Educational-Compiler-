// Unit tests for the scanner: one test per token class and one per lexical
// error, plus the position-tracking and recovery guarantees the GUI relies on.
#include <gtest/gtest.h>

#include "test_support.hpp"

using namespace educ;
using namespace educ::test;

namespace {

TokenList lexOk(const std::string& source) {
    Diagnostics diag;
    TokenList tokens = lexNoEof(source, diag);
    EXPECT_FALSE(diag.hasErrors()) << allMessages(diag);
    return tokens;
}

}  // namespace

// =============================================================================
//  Token classes
// =============================================================================

TEST(Lexer, EmptyInputYieldsOnlyEof) {
    Diagnostics diag;
    TokenList tokens = tokenize("", diag);
    ASSERT_EQ(tokens.size(), 1u);
    EXPECT_EQ(tokens[0].type, TokenType::EndOfFile);
    EXPECT_FALSE(diag.hasErrors());
}

TEST(Lexer, AlwaysEndsWithEof) {
    Diagnostics diag;
    TokenList tokens = tokenize("int a;", diag);
    ASSERT_FALSE(tokens.empty());
    EXPECT_EQ(tokens.back().type, TokenType::EndOfFile);
}

TEST(Lexer, Keywords) {
    TokenList t = lexOk("int float char bool if else while for print");
    EXPECT_EQ(types(t), (std::vector<TokenType>{
                            TokenType::KwInt, TokenType::KwFloat, TokenType::KwChar,
                            TokenType::KwBool, TokenType::KwIf, TokenType::KwElse,
                            TokenType::KwWhile, TokenType::KwFor, TokenType::KwPrint}));
    for (const auto& tok : t) {
        EXPECT_EQ(category_of(tok.type), TokenCategory::Keyword) << tok.lexeme;
        EXPECT_STREQ(category_label(category_of(tok.type)), "KEYWORD");
    }
}

TEST(Lexer, Identifiers) {
    TokenList t = lexOk("a _x x1 longName_2 Int INT intx");
    ASSERT_EQ(t.size(), 7u);
    for (const auto& tok : t) {
        EXPECT_EQ(tok.type, TokenType::Identifier) << tok.lexeme;
    }
    // Keyword matching is exact and case-sensitive: "Int" is NOT the keyword.
    EXPECT_EQ(t[4].lexeme, "Int");
    EXPECT_EQ(t[6].lexeme, "intx");
}

TEST(Lexer, IntegerLiterals) {
    TokenList t = lexOk("0 7 42 1000000");
    EXPECT_EQ(types(t), (std::vector<TokenType>(4, TokenType::IntLiteral)));
    EXPECT_EQ(lexemes(t), (std::vector<std::string>{"0", "7", "42", "1000000"}));
    EXPECT_EQ(category_of(t[0].type), TokenCategory::IntLiteral);
}

TEST(Lexer, FloatLiterals) {
    TokenList t = lexOk("3.14 0.5 100.0");
    EXPECT_EQ(types(t), (std::vector<TokenType>(3, TokenType::FloatLiteral)));
    EXPECT_EQ(lexemes(t), (std::vector<std::string>{"3.14", "0.5", "100.0"}));
}

TEST(Lexer, CharLiterals) {
    TokenList t = lexOk("'a' 'Z' '0' ' '");
    EXPECT_EQ(types(t), (std::vector<TokenType>(4, TokenType::CharLiteral)));
    EXPECT_EQ(t[0].lexeme, "'a'");
}

TEST(Lexer, CharLiteralEscapes) {
    TokenList t = lexOk("'\\n' '\\t' '\\\\' '\\''");
    EXPECT_EQ(types(t), (std::vector<TokenType>(4, TokenType::CharLiteral)));
}

TEST(Lexer, BoolLiterals) {
    TokenList t = lexOk("true false");
    EXPECT_EQ(types(t), (std::vector<TokenType>{TokenType::BoolLiteral, TokenType::BoolLiteral}));
    EXPECT_EQ(category_of(t[0].type), TokenCategory::BoolLiteral);
    EXPECT_STREQ(category_label(category_of(t[0].type)), "BOOL_LITERAL");
}

TEST(Lexer, StringLiteralIsLexedEvenThoughGrammarIgnoresIt) {
    TokenList t = lexOk("\"hello world\"");
    ASSERT_EQ(t.size(), 1u);
    EXPECT_EQ(t[0].type, TokenType::StringLiteral);
    EXPECT_EQ(t[0].lexeme, "\"hello world\"");
}

TEST(Lexer, AllOperators) {
    TokenList t = lexOk("+ - * / % = == != < <= > >= && || !");
    EXPECT_EQ(types(t), (std::vector<TokenType>{
                            TokenType::Plus, TokenType::Minus, TokenType::Star, TokenType::Slash,
                            TokenType::Percent, TokenType::Assign, TokenType::Equal,
                            TokenType::NotEqual, TokenType::Less, TokenType::LessEqual,
                            TokenType::Greater, TokenType::GreaterEqual, TokenType::AndAnd,
                            TokenType::OrOr, TokenType::Bang}));
    for (const auto& tok : t) {
        EXPECT_EQ(category_of(tok.type), TokenCategory::Operator) << tok.lexeme;
    }
}

TEST(Lexer, AllSeparators) {
    TokenList t = lexOk("( ) { } ; ,");
    EXPECT_EQ(types(t), (std::vector<TokenType>{TokenType::LParen, TokenType::RParen,
                                                TokenType::LBrace, TokenType::RBrace,
                                                TokenType::Semicolon, TokenType::Comma}));
    for (const auto& tok : t) {
        EXPECT_EQ(category_of(tok.type), TokenCategory::Separator) << tok.lexeme;
    }
}

// "Maximal munch": the scanner must always prefer the longest operator.
TEST(Lexer, MaximalMunchPrefersTwoCharacterOperators) {
    EXPECT_EQ(lexOk("==")[0].type, TokenType::Equal);
    EXPECT_EQ(lexOk("=")[0].type, TokenType::Assign);
    EXPECT_EQ(lexOk("<=")[0].type, TokenType::LessEqual);
    EXPECT_EQ(lexOk("<")[0].type, TokenType::Less);
    EXPECT_EQ(lexOk("!=")[0].type, TokenType::NotEqual);
    EXPECT_EQ(lexOk("!")[0].type, TokenType::Bang);

    // "a==b" must be three tokens, not four.
    TokenList t = lexOk("a==b");
    ASSERT_EQ(t.size(), 3u);
    EXPECT_EQ(t[1].type, TokenType::Equal);

    // "a= =b" is two separate '=' tokens: whitespace blocks the munch.
    TokenList u = lexOk("a= =b");
    ASSERT_EQ(u.size(), 4u);
    EXPECT_EQ(u[1].type, TokenType::Assign);
    EXPECT_EQ(u[2].type, TokenType::Assign);
}

// =============================================================================
//  Whitespace and comments
// =============================================================================

TEST(Lexer, SkipsLineComment) {
    TokenList t = lexOk("int a; // this is ignored\nint b;");
    EXPECT_EQ(t.size(), 6u);
    EXPECT_EQ(t[3].line, 2);
}

TEST(Lexer, SkipsBlockComment) {
    TokenList t = lexOk("int /* ignored */ a;");
    EXPECT_EQ(types(t), (std::vector<TokenType>{TokenType::KwInt, TokenType::Identifier,
                                                TokenType::Semicolon}));
}

TEST(Lexer, BlockCommentSpanningLinesKeepsLineCount) {
    TokenList t = lexOk("int a;\n/* line two\n   line three */\nint b;");
    ASSERT_EQ(t.size(), 6u);
    EXPECT_EQ(t[3].line, 4) << "token after a multi-line comment must report line 4";
}

TEST(Lexer, CommentMarkersInsideStringAreNotComments) {
    TokenList t = lexOk("\"a // b\"");
    ASSERT_EQ(t.size(), 1u);
    EXPECT_EQ(t[0].type, TokenType::StringLiteral);
}

// =============================================================================
//  Position tracking -- the GUI underlines using exactly these numbers
// =============================================================================

TEST(Lexer, TracksLineAndColumnOneBased) {
    TokenList t = lexOk("int a;\n  b = 2;");
    ASSERT_GE(t.size(), 7u);
    EXPECT_EQ(t[0].line, 1);
    EXPECT_EQ(t[0].column, 1);  // 'int'
    EXPECT_EQ(t[1].column, 5);  // 'a'
    EXPECT_EQ(t[2].column, 6);  // ';'
    EXPECT_EQ(t[3].line, 2);
    EXPECT_EQ(t[3].column, 3);  // 'b'
    EXPECT_EQ(t[4].column, 5);  // '='
    EXPECT_EQ(t[5].column, 7);  // '2'
}

TEST(Lexer, TabAdvancesToNextTabStop) {
    TokenList t = lexOk("\ta");
    ASSERT_EQ(t.size(), 1u);
    EXPECT_EQ(t[0].column, 5);
}

TEST(Lexer, TokenLengthCoversTheLexeme) {
    TokenList t = lexOk("while");
    EXPECT_EQ(t[0].length(), 5);
}

// =============================================================================
//  Lexical errors -- each is collected, not thrown, and scanning continues
// =============================================================================

TEST(Lexer, InvalidCharacterAt) {
    Diagnostics diag;
    TokenList t = lexNoEof("int a @ b;", diag);
    EXPECT_TRUE(diag.hasErrorsOfKind(ErrorKind::Lexical));
    EXPECT_TRUE(hasMessageContaining(diag, "Invalid character '@'"));
    ASSERT_FALSE(diag.all().empty());
    EXPECT_EQ(diag.all()[0].location.line, 1);
    EXPECT_EQ(diag.all()[0].location.column, 7);
    EXPECT_FALSE(diag.all()[0].hint.empty()) << "every lexical error carries a hint";
    // Recovery: 'b' and ';' are still scanned after the bad character.
    EXPECT_TRUE(hasMessageContaining(diag, "@"));
    EXPECT_EQ(t.back().type, TokenType::Semicolon);
}

TEST(Lexer, InvalidCharactersHashAndDollar) {
    for (const std::string bad : {"#", "$", "?", "~", "`"}) {
        Diagnostics diag;
        lexNoEof("a " + bad + " b", diag);
        EXPECT_TRUE(diag.hasErrorsOfKind(ErrorKind::Lexical)) << "expected an error for " << bad;
        EXPECT_TRUE(hasMessageContaining(diag, "Invalid character '" + bad + "'"));
    }
}

TEST(Lexer, CollectsSeveralLexicalErrorsInOneRun) {
    Diagnostics diag;
    lexNoEof("int a = @ ; int b = # ;", diag);
    EXPECT_EQ(countKind(diag, ErrorKind::Lexical, Severity::Error), 2u)
        << allMessages(diag);
}

TEST(Lexer, UnterminatedString) {
    Diagnostics diag;
    lexNoEof("\"no closing quote", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Unterminated string literal"));
}

TEST(Lexer, StringMayNotSpanLines) {
    Diagnostics diag;
    lexNoEof("\"abc\ndef\"", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Unterminated string literal"));
}

TEST(Lexer, UnterminatedCharLiteral) {
    Diagnostics diag;
    lexNoEof("'a", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Unterminated character literal"));
}

TEST(Lexer, EmptyCharLiteral) {
    Diagnostics diag;
    lexNoEof("''", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Empty character literal"));
}

TEST(Lexer, MultiCharacterCharLiteral) {
    Diagnostics diag;
    lexNoEof("'ab'", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "more than one character"));
}

TEST(Lexer, UnterminatedBlockComment) {
    Diagnostics diag;
    lexNoEof("int a; /* never closed", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Unterminated block comment"));
    ASSERT_FALSE(diag.all().empty());
    // The diagnostic points at the '/*', not at end of file.
    EXPECT_EQ(diag.all()[0].location.column, 8);
}

TEST(Lexer, MalformedNumberTooManyDecimalPoints) {
    Diagnostics diag;
    TokenList t = lexNoEof("1.2.3", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "too many decimal points"));
    ASSERT_EQ(t.size(), 1u) << "the whole malformed run is one token, not three";
    EXPECT_EQ(t[0].type, TokenType::Invalid);
}

TEST(Lexer, MalformedNumberDigitsThenLetters) {
    Diagnostics diag;
    TokenList t = lexNoEof("12abc", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Malformed number '12abc'"));
    ASSERT_EQ(t.size(), 1u);
    EXPECT_EQ(t[0].type, TokenType::Invalid);
}

TEST(Lexer, MalformedNumberTrailingDot) {
    Diagnostics diag;
    lexNoEof("12.", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "missing digits after '.'"));
}

TEST(Lexer, SingleAmpersandAndPipeAreErrorsWithHelpfulHints) {
    {
        Diagnostics diag;
        lexNoEof("a & b", diag);
        EXPECT_TRUE(hasMessageContaining(diag, "Invalid character '&'"));
        EXPECT_TRUE(hasMessageContaining(diag, "&"));
    }
    {
        Diagnostics diag;
        lexNoEof("a | b", diag);
        EXPECT_TRUE(hasMessageContaining(diag, "Invalid character '|'"));
    }
}

TEST(Lexer, UnknownEscapeSequenceIsReported) {
    Diagnostics diag;
    lexNoEof("'\\q'", diag);
    EXPECT_TRUE(hasMessageContaining(diag, "Unknown escape sequence"));
}

// =============================================================================
//  Robustness
// =============================================================================

TEST(Lexer, DoesNotHangOnLongRunOfInvalidCharacters) {
    Diagnostics diag;
    diag.setLimit(50);
    const std::string junk(5000, '@');
    TokenList t = tokenize(junk, diag);
    EXPECT_FALSE(t.empty());
    EXPECT_TRUE(diag.limitReached());
}

TEST(Lexer, HandlesNulAndControlBytes) {
    Diagnostics diag;
    std::string source = "int a;";
    source.push_back('\0');
    source += "int b;";
    TokenList t = tokenize(source, diag);
    EXPECT_FALSE(t.empty());
    EXPECT_TRUE(diag.hasErrorsOfKind(ErrorKind::Lexical));
}

TEST(Lexer, RealProgramLexesCleanly) {
    TokenList t = lexOk(R"(
// greatest common divisor
int a = 48;
int b = 18;
while (b != 0) {
    int t = b;
    b = a % b;
    a = t;
}
print(a);
)");
    EXPECT_GT(t.size(), 25u);
}

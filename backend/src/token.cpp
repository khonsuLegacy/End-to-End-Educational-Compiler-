#include "compiler/token.hpp"

#include <unordered_map>

namespace educ {

TokenCategory category_of(TokenType type) {
    switch (type) {
        case TokenType::IntLiteral:
            return TokenCategory::IntLiteral;
        case TokenType::FloatLiteral:
            return TokenCategory::FloatLiteral;
        case TokenType::CharLiteral:
            return TokenCategory::CharLiteral;
        case TokenType::BoolLiteral:
            return TokenCategory::BoolLiteral;
        case TokenType::StringLiteral:
            return TokenCategory::StringLiteral;
        case TokenType::Identifier:
            return TokenCategory::Identifier;

        case TokenType::KwInt:
        case TokenType::KwFloat:
        case TokenType::KwChar:
        case TokenType::KwBool:
        case TokenType::KwIf:
        case TokenType::KwElse:
        case TokenType::KwWhile:
        case TokenType::KwFor:
        case TokenType::KwPrint:
            return TokenCategory::Keyword;

        case TokenType::Plus:
        case TokenType::Minus:
        case TokenType::Star:
        case TokenType::Slash:
        case TokenType::Percent:
        case TokenType::Assign:
        case TokenType::Equal:
        case TokenType::NotEqual:
        case TokenType::Less:
        case TokenType::LessEqual:
        case TokenType::Greater:
        case TokenType::GreaterEqual:
        case TokenType::AndAnd:
        case TokenType::OrOr:
        case TokenType::Bang:
            return TokenCategory::Operator;

        case TokenType::LParen:
        case TokenType::RParen:
        case TokenType::LBrace:
        case TokenType::RBrace:
        case TokenType::Semicolon:
        case TokenType::Comma:
            return TokenCategory::Separator;

        case TokenType::EndOfFile:
            return TokenCategory::EndOfFile;
        case TokenType::Invalid:
            return TokenCategory::Invalid;
    }
    return TokenCategory::Invalid;
}

const char* category_label(TokenCategory category) {
    switch (category) {
        case TokenCategory::Keyword:
            return "KEYWORD";
        case TokenCategory::Identifier:
            return "IDENTIFIER";
        case TokenCategory::IntLiteral:
            return "INT_LITERAL";
        case TokenCategory::FloatLiteral:
            return "FLOAT_LITERAL";
        case TokenCategory::CharLiteral:
            return "CHAR_LITERAL";
        case TokenCategory::BoolLiteral:
            return "BOOL_LITERAL";
        case TokenCategory::StringLiteral:
            return "STRING_LITERAL";
        case TokenCategory::Operator:
            return "OPERATOR";
        case TokenCategory::Separator:
            return "SEPARATOR";
        case TokenCategory::EndOfFile:
            return "EOF";
        case TokenCategory::Invalid:
            return "INVALID";
    }
    return "INVALID";
}

const char* token_type_name(TokenType type) {
    switch (type) {
        case TokenType::IntLiteral:       return "IntLiteral";
        case TokenType::FloatLiteral:     return "FloatLiteral";
        case TokenType::CharLiteral:      return "CharLiteral";
        case TokenType::BoolLiteral:      return "BoolLiteral";
        case TokenType::StringLiteral:    return "StringLiteral";
        case TokenType::Identifier:       return "Identifier";
        case TokenType::KwInt:            return "KwInt";
        case TokenType::KwFloat:          return "KwFloat";
        case TokenType::KwChar:           return "KwChar";
        case TokenType::KwBool:           return "KwBool";
        case TokenType::KwIf:             return "KwIf";
        case TokenType::KwElse:           return "KwElse";
        case TokenType::KwWhile:          return "KwWhile";
        case TokenType::KwFor:            return "KwFor";
        case TokenType::KwPrint:          return "KwPrint";
        case TokenType::Plus:             return "Plus";
        case TokenType::Minus:            return "Minus";
        case TokenType::Star:             return "Star";
        case TokenType::Slash:            return "Slash";
        case TokenType::Percent:          return "Percent";
        case TokenType::Assign:           return "Assign";
        case TokenType::Equal:            return "Equal";
        case TokenType::NotEqual:         return "NotEqual";
        case TokenType::Less:             return "Less";
        case TokenType::LessEqual:        return "LessEqual";
        case TokenType::Greater:          return "Greater";
        case TokenType::GreaterEqual:     return "GreaterEqual";
        case TokenType::AndAnd:           return "AndAnd";
        case TokenType::OrOr:             return "OrOr";
        case TokenType::Bang:             return "Bang";
        case TokenType::LParen:           return "LParen";
        case TokenType::RParen:           return "RParen";
        case TokenType::LBrace:           return "LBrace";
        case TokenType::RBrace:           return "RBrace";
        case TokenType::Semicolon:        return "Semicolon";
        case TokenType::Comma:            return "Comma";
        case TokenType::EndOfFile:        return "EndOfFile";
        case TokenType::Invalid:          return "Invalid";
    }
    return "Invalid";
}

std::string describe_token_type(TokenType type) {
    switch (type) {
        case TokenType::Identifier:    return "an identifier";
        case TokenType::IntLiteral:    return "an integer literal";
        case TokenType::FloatLiteral:  return "a float literal";
        case TokenType::CharLiteral:   return "a character literal";
        case TokenType::BoolLiteral:   return "'true' or 'false'";
        case TokenType::StringLiteral: return "a string literal";
        case TokenType::EndOfFile:     return "end of file";
        case TokenType::Invalid:       return "an invalid token";
        case TokenType::KwInt:         return "'int'";
        case TokenType::KwFloat:       return "'float'";
        case TokenType::KwChar:        return "'char'";
        case TokenType::KwBool:        return "'bool'";
        case TokenType::KwIf:          return "'if'";
        case TokenType::KwElse:        return "'else'";
        case TokenType::KwWhile:       return "'while'";
        case TokenType::KwFor:         return "'for'";
        case TokenType::KwPrint:       return "'print'";
        case TokenType::Plus:          return "'+'";
        case TokenType::Minus:         return "'-'";
        case TokenType::Star:          return "'*'";
        case TokenType::Slash:         return "'/'";
        case TokenType::Percent:       return "'%'";
        case TokenType::Assign:        return "'='";
        case TokenType::Equal:         return "'=='";
        case TokenType::NotEqual:      return "'!='";
        case TokenType::Less:          return "'<'";
        case TokenType::LessEqual:     return "'<='";
        case TokenType::Greater:       return "'>'";
        case TokenType::GreaterEqual:  return "'>='";
        case TokenType::AndAnd:        return "'&&'";
        case TokenType::OrOr:          return "'||'";
        case TokenType::Bang:          return "'!'";
        case TokenType::LParen:        return "'('";
        case TokenType::RParen:        return "')'";
        case TokenType::LBrace:        return "'{'";
        case TokenType::RBrace:        return "'}'";
        case TokenType::Semicolon:     return "';'";
        case TokenType::Comma:         return "','";
    }
    return "a token";
}

std::string describe_token(const Token& token) {
    if (token.type == TokenType::EndOfFile) {
        return "end of file";
    }
    if (token.lexeme.empty()) {
        return describe_token_type(token.type);
    }
    return "'" + token.lexeme + "'";
}

bool isTypeKeyword(TokenType type) {
    return type == TokenType::KwInt || type == TokenType::KwFloat ||
           type == TokenType::KwChar || type == TokenType::KwBool;
}

Type typeFromKeyword(TokenType type) {
    switch (type) {
        case TokenType::KwInt:
            return Type::Int;
        case TokenType::KwFloat:
            return Type::Float;
        case TokenType::KwChar:
            return Type::Char;
        case TokenType::KwBool:
            return Type::Bool;
        default:
            return Type::Unknown;
    }
}

TokenType keywordOrIdentifier(const std::string& word) {
    // A static table beats a chain of string comparisons and, more importantly,
    // documents the complete reserved-word set of the language in one place.
    static const std::unordered_map<std::string, TokenType> kKeywords = {
        {"int", TokenType::KwInt},     {"float", TokenType::KwFloat},
        {"char", TokenType::KwChar},   {"bool", TokenType::KwBool},
        {"if", TokenType::KwIf},       {"else", TokenType::KwElse},
        {"while", TokenType::KwWhile}, {"for", TokenType::KwFor},
        {"print", TokenType::KwPrint}, {"true", TokenType::BoolLiteral},
        {"false", TokenType::BoolLiteral},
    };
    auto it = kKeywords.find(word);
    return it == kKeywords.end() ? TokenType::Identifier : it->second;
}

}  // namespace educ

// Small helpers shared by the unit test binaries.
#pragma once

#include <algorithm>
#include <string>
#include <vector>

#include "compiler/common.hpp"
#include "compiler/lexer.hpp"
#include "compiler/parser.hpp"
#include "compiler/token.hpp"

namespace educ {
namespace test {

// Tokens without the trailing EndOfFile, which almost no test cares about.
inline TokenList lexNoEof(const std::string& source, Diagnostics& diag) {
    TokenList tokens = tokenize(source, diag);
    if (!tokens.empty() && tokens.back().type == TokenType::EndOfFile) {
        tokens.pop_back();
    }
    return tokens;
}

inline std::vector<TokenType> types(const TokenList& tokens) {
    std::vector<TokenType> out;
    out.reserve(tokens.size());
    for (const auto& t : tokens) {
        out.push_back(t.type);
    }
    return out;
}

inline std::vector<std::string> lexemes(const TokenList& tokens) {
    std::vector<std::string> out;
    out.reserve(tokens.size());
    for (const auto& t : tokens) {
        out.push_back(t.lexeme);
    }
    return out;
}

// True when any diagnostic of the given kind/severity mentions `needle`.
inline bool hasMessageContaining(const Diagnostics& diag, const std::string& needle) {
    return std::any_of(diag.all().begin(), diag.all().end(), [&](const CompileError& e) {
        return e.message.find(needle) != std::string::npos;
    });
}

// True when any diagnostic's hint mentions `needle`.
inline bool hasHintContaining(const Diagnostics& diag, const std::string& needle) {
    return std::any_of(diag.all().begin(), diag.all().end(), [&](const CompileError& e) {
        return e.hint.find(needle) != std::string::npos;
    });
}

inline bool hasKind(const Diagnostics& diag, ErrorKind kind) {
    return std::any_of(diag.all().begin(), diag.all().end(),
                       [&](const CompileError& e) { return e.kind == kind; });
}

inline std::size_t countKind(const Diagnostics& diag, ErrorKind kind, Severity sev) {
    return static_cast<std::size_t>(
        std::count_if(diag.all().begin(), diag.all().end(), [&](const CompileError& e) {
            return e.kind == kind && e.severity == sev;
        }));
}

// All diagnostic messages joined, for failure output.
inline std::string allMessages(const Diagnostics& diag) {
    std::string out;
    for (const auto& e : diag.all()) {
        out += std::string(to_string(e.kind)) + " " + to_string(e.severity) + " @" +
               std::to_string(e.location.line) + ":" + std::to_string(e.location.column) + " " +
               e.message + "\n";
    }
    return out;
}

// Lex + parse in one step.
inline ProgramPtr parseSource(const std::string& source, Diagnostics& diag) {
    TokenList tokens = tokenize(source, diag);
    return parse(std::move(tokens), diag);
}

}  // namespace test
}  // namespace educ

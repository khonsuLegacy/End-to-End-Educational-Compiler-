#include "compiler/common.hpp"

#include <algorithm>

namespace educ {

const char* to_string(ErrorKind kind) {
    switch (kind) {
        case ErrorKind::Lexical:
            return "lexical";
        case ErrorKind::Syntax:
            return "syntax";
        case ErrorKind::Semantic:
            return "semantic";
        case ErrorKind::Internal:
            return "internal";
    }
    return "unknown";
}

const char* to_string(Severity severity) {
    switch (severity) {
        case Severity::Error:
            return "error";
        case Severity::Warning:
            return "warning";
    }
    return "unknown";
}

const char* to_string(Stage stage) {
    switch (stage) {
        case Stage::None:
            return "none";
        case Stage::Lexing:
            return "lexing";
        case Stage::Parsing:
            return "parsing";
        case Stage::SemanticAnalysis:
            return "semantic";
        case Stage::IrGeneration:
            return "ir";
        case Stage::Optimization:
            return "optimization";
        case Stage::CodeGeneration:
            return "codegen";
        case Stage::Execution:
            return "execution";
        case Stage::Complete:
            return "complete";
    }
    return "unknown";
}

void Diagnostics::report(ErrorKind kind, Severity severity, std::string message,
                         SourceLocation location, std::string hint, int length) {
    if (limitReached()) {
        return;
    }
    CompileError e;
    e.kind = kind;
    e.severity = severity;
    e.message = std::move(message);
    e.location = location;
    e.length = length < 1 ? 1 : length;
    e.hint = std::move(hint);
    items_.push_back(std::move(e));
}

void Diagnostics::error(ErrorKind kind, std::string message, SourceLocation location,
                        std::string hint, int length) {
    report(kind, Severity::Error, std::move(message), location, std::move(hint), length);
}

void Diagnostics::warning(ErrorKind kind, std::string message, SourceLocation location,
                          std::string hint, int length) {
    report(kind, Severity::Warning, std::move(message), location, std::move(hint), length);
}

bool Diagnostics::hasErrors() const {
    return std::any_of(items_.begin(), items_.end(),
                       [](const CompileError& e) { return e.severity == Severity::Error; });
}

bool Diagnostics::hasErrorsOfKind(ErrorKind kind) const {
    return std::any_of(items_.begin(), items_.end(), [kind](const CompileError& e) {
        return e.severity == Severity::Error && e.kind == kind;
    });
}

std::size_t Diagnostics::countErrors() const {
    return static_cast<std::size_t>(std::count_if(
        items_.begin(), items_.end(), [](const CompileError& e) { return e.severity == Severity::Error; }));
}

std::size_t Diagnostics::countWarnings() const {
    return static_cast<std::size_t>(
        std::count_if(items_.begin(), items_.end(),
                      [](const CompileError& e) { return e.severity == Severity::Warning; }));
}

void Diagnostics::sortByLocation() {
    std::stable_sort(items_.begin(), items_.end(),
                     [](const CompileError& a, const CompileError& b) {
                         if (!(a.location == b.location)) {
                             return a.location < b.location;
                         }
                         // Errors before warnings at the same spot.
                         return a.severity < b.severity;
                     });
}

const char* type_name(Type type) {
    switch (type) {
        case Type::Unknown:
            return "unknown";
        case Type::Int:
            return "int";
        case Type::Float:
            return "float";
        case Type::Char:
            return "char";
        case Type::Bool:
            return "bool";
        case Type::Error:
            return "<error>";
    }
    return "unknown";
}

bool isAssignable(Type from, Type to) {
    // The poison type is assignable to everything so that a single earlier
    // error does not generate a second, misleading "type mismatch".
    if (from == Type::Error || to == Type::Error) {
        return true;
    }
    if (from == to) {
        return true;
    }
    // The one and only implicit conversion in EduLang.
    return from == Type::Int && to == Type::Float;
}

Type arithmeticResult(Type a, Type b) {
    if (a == Type::Error || b == Type::Error) {
        return Type::Error;
    }
    if (!isArithmetic(a) || !isArithmetic(b)) {
        return Type::Error;
    }
    return (a == Type::Float || b == Type::Float) ? Type::Float : Type::Int;
}

}  // namespace educ

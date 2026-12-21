// =============================================================================
//  common.hpp -- Shared vocabulary types for every compiler phase.
//
//  EDUCATIONAL NOTE
//  ----------------
//  A real compiler is a pipeline of passes that must agree on three things:
//    1. how to describe a position in the source  -> SourceLocation
//    2. how to describe a problem                 -> CompileError / Diagnostics
//    3. how to describe the type of an expression -> Type
//  Putting these in one header (and nothing else) keeps every later phase
//  independent of the others: the lexer does not need the parser's headers,
//  the optimizer does not need the lexer's, and none of them need JSON or HTTP.
// =============================================================================
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace educ {

// -----------------------------------------------------------------------------
// SourceLocation
// -----------------------------------------------------------------------------
// Line and column are 1-based, which is what humans and editors expect.
// Column counts characters, not bytes, for ASCII source (EduLang is ASCII-only).
struct SourceLocation {
    int line = 0;
    int column = 0;

    SourceLocation() = default;
    SourceLocation(int l, int c) : line(l), column(c) {}

    bool valid() const { return line > 0 && column > 0; }
};

inline bool operator==(const SourceLocation& a, const SourceLocation& b) {
    return a.line == b.line && a.column == b.column;
}
inline bool operator<(const SourceLocation& a, const SourceLocation& b) {
    return a.line != b.line ? a.line < b.line : a.column < b.column;
}

// -----------------------------------------------------------------------------
// Diagnostics
// -----------------------------------------------------------------------------
// Which phase produced the problem. The GUI groups the error panel by this.
enum class ErrorKind {
    Lexical,   // produced by the scanner: bad character, malformed number, ...
    Syntax,    // produced by the parser: token does not fit the grammar
    Semantic,  // produced by the analyzer: grammatically fine but meaningless
    Internal   // a bug in the compiler itself; should never reach the user
};

// Errors stop the pipeline; warnings never do.
enum class Severity { Error, Warning };

const char* to_string(ErrorKind kind);
const char* to_string(Severity severity);

// A single, self-contained, student-friendly report.
//   `length` is how many characters the GUI should underline (>= 1).
//   `hint`   is the "what you probably meant" line. It is optional, but good
//            error messages are the single most valuable feature of a teaching
//            compiler, so almost every diagnostic in this project carries one.
struct CompileError {
    ErrorKind kind = ErrorKind::Internal;
    Severity severity = Severity::Error;
    std::string message;
    SourceLocation location;
    int length = 1;
    std::string hint;
};

// Collects diagnostics instead of throwing. Collecting (rather than aborting on
// the first problem) is what lets the compiler report *several* errors per run,
// which is the behaviour students actually want from a compiler.
class Diagnostics {
public:
    void report(ErrorKind kind, Severity severity, std::string message, SourceLocation location,
                std::string hint = {}, int length = 1);

    void error(ErrorKind kind, std::string message, SourceLocation location, std::string hint = {},
               int length = 1);

    void warning(ErrorKind kind, std::string message, SourceLocation location,
                 std::string hint = {}, int length = 1);

    const std::vector<CompileError>& all() const { return items_; }

    bool hasErrors() const;
    bool hasErrorsOfKind(ErrorKind kind) const;
    bool empty() const { return items_.empty(); }
    std::size_t size() const { return items_.size(); }

    std::size_t countErrors() const;
    std::size_t countWarnings() const;

    // Stable sort by source position, so the error panel reads top-to-bottom.
    void sortByLocation();

    void clear() { items_.clear(); }

    // Guard against pathological inputs producing millions of diagnostics.
    void setLimit(std::size_t limit) { limit_ = limit; }
    bool limitReached() const { return items_.size() >= limit_; }

private:
    std::vector<CompileError> items_;
    std::size_t limit_ = 200;
};

// -----------------------------------------------------------------------------
// Types
// -----------------------------------------------------------------------------
// EduLang's type lattice is deliberately tiny:
//
//        Float            <- int widens to float, never the reverse
//          ^
//        Int
//
//   Char and Bool are *not* arithmetic types here. Many teaching languages let
//   char behave as a small int; EduLang does not, because forbidding it gives
//   students a clean, demonstrable "invalid operand type" error.
enum class Type {
    Unknown,  // not yet resolved (before semantic analysis)
    Int,
    Float,
    Char,
    Bool,
    Error  // poison type: an error was already reported for this node.
           // Propagating Error (instead of guessing) stops one mistake from
           // producing a cascade of follow-up errors.
};

const char* type_name(Type type);

// True for the types arithmetic (+ - * / %) accepts.
inline bool isArithmetic(Type t) { return t == Type::Int || t == Type::Float; }

// True when a value of `from` may be stored into a slot of `to` without a cast.
// int -> float is allowed (widening); float -> int is not (would lose data).
bool isAssignable(Type from, Type to);

// The result type of an arithmetic operation on two arithmetic types.
// int op int -> int;  anything involving float -> float.
Type arithmeticResult(Type a, Type b);

// -----------------------------------------------------------------------------
// Pipeline stages
// -----------------------------------------------------------------------------
// How far the compiler got. The GUI's progress bar is driven directly by this:
// every stage up to `stage_reached` is green, the one that failed is red, and
// anything after it is grey.
enum class Stage {
    None,
    Lexing,
    Parsing,
    SemanticAnalysis,
    IrGeneration,
    Optimization,
    CodeGeneration,
    Execution,
    Complete
};

const char* to_string(Stage stage);

}  // namespace educ

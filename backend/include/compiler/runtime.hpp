// =============================================================================
//  runtime.hpp -- Values and results shared by the two execution engines.
//
//  The project executes a program twice over: once as three-address code
//  (interpreter.hpp) and once as generated target code (vm.hpp). Comparing the
//  two is how optimization and code generation are verified, so both must agree
//  on what a value IS and on how a result is reported. Those definitions live
//  here rather than in either engine.
// =============================================================================
#pragma once

#include <string>
#include <vector>

#include "compiler/common.hpp"
#include "compiler/tac.hpp"

namespace educ {

// A runtime value. EduLang has four types and no aggregates, so a small tagged
// struct is plenty -- std::variant would add ceremony without adding clarity.
struct Value {
    Type type = Type::Int;
    long long i = 0;
    double f = 0.0;
    char c = '\0';
    bool b = false;

    static Value makeInt(long long v);
    static Value makeFloat(double v);
    static Value makeChar(char v);
    static Value makeBool(bool v);

    double asNumber() const;  // widened to double, for arithmetic
    bool asBool() const;
    std::string text() const;  // how `print` renders it
};

// A variable's value at the end of execution, in declaration order.
struct VariableState {
    std::string name;
    std::string type;
    std::string value;
};

struct ExecutionResult {
    bool ok = true;
    std::string error;  // empty when ok

    std::vector<std::string> output;  // one entry per `print`
    std::vector<VariableState> variables;

    long long steps = 0;
    bool stepLimitExceeded = false;

    // Convenience for tests: the printed output joined with newlines.
    std::string joinedOutput() const;
};

}  // namespace educ

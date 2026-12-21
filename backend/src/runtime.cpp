#include "compiler/runtime.hpp"

namespace educ {

Value Value::makeInt(long long v) {
    Value x;
    x.type = Type::Int;
    x.i = v;
    return x;
}
Value Value::makeFloat(double v) {
    Value x;
    x.type = Type::Float;
    x.f = v;
    return x;
}
Value Value::makeChar(char v) {
    Value x;
    x.type = Type::Char;
    x.c = v;
    return x;
}
Value Value::makeBool(bool v) {
    Value x;
    x.type = Type::Bool;
    x.b = v;
    return x;
}

double Value::asNumber() const {
    switch (type) {
        case Type::Int:   return static_cast<double>(i);
        case Type::Float: return f;
        case Type::Char:  return static_cast<double>(static_cast<unsigned char>(c));
        case Type::Bool:  return b ? 1.0 : 0.0;
        default:          return 0.0;
    }
}

bool Value::asBool() const {
    switch (type) {
        case Type::Bool:  return b;
        case Type::Int:   return i != 0;
        case Type::Float: return f != 0.0;
        case Type::Char:  return c != '\0';
        default:          return false;
    }
}

std::string Value::text() const {
    switch (type) {
        case Type::Int:   return std::to_string(i);
        case Type::Float: return format_float(f);
        case Type::Char:  return std::string(1, c);
        case Type::Bool:  return b ? "true" : "false";
        default:          return "?";
    }
}

std::string ExecutionResult::joinedOutput() const {
    std::string s;
    for (std::size_t k = 0; k < output.size(); ++k) {
        if (k > 0) {
            s += "\n";
        }
        s += output[k];
    }
    return s;
}

}  // namespace educ

#include "compiler/interpreter.hpp"

#include <cmath>
#include <sstream>
#include <unordered_map>

namespace educ {

namespace {

Value defaultValue(Type type) {
    switch (type) {
        case Type::Float: return Value::makeFloat(0.0);
        case Type::Char:  return Value::makeChar('\0');
        case Type::Bool:  return Value::makeBool(false);
        default:          return Value::makeInt(0);
    }
}

Value fromConstant(const Addr& a) {
    switch (a.kind) {
        case Addr::Kind::ConstInt:   return Value::makeInt(a.intValue);
        case Addr::Kind::ConstFloat: return Value::makeFloat(a.floatValue);
        case Addr::Kind::ConstChar:  return Value::makeChar(a.charValue);
        case Addr::Kind::ConstBool:  return Value::makeBool(a.boolValue);
        default:                     return Value::makeInt(0);
    }
}

class Machine {
public:
    Machine(const InstructionList& instructions, const SymbolTable* symbols, long long stepLimit)
        : instructions_(instructions), symbols_(symbols), stepLimit_(stepLimit) {}

    ExecutionResult run() {
        buildLabelMap();
        seedDeclaredVariables();

        std::size_t pc = 0;
        while (pc < instructions_.size()) {
            if (++result_.steps > stepLimit_) {
                result_.ok = false;
                result_.stepLimitExceeded = true;
                result_.error =
                    "Execution exceeded " + std::to_string(stepLimit_) +
                    " steps -- the program probably contains an infinite loop.";
                break;
            }

            const Instruction& in = instructions_[pc];
            std::size_t next = pc + 1;

            switch (in.op) {
                case TacOp::Label:
                    break;

                case TacOp::Goto: {
                    if (!jumpTo(in.arg1.name, next)) {
                        return fail(pc, "jump to unknown label '" + in.arg1.name + "'");
                    }
                    break;
                }
                case TacOp::IfGoto: {
                    if (read(in.arg1).asBool() && !jumpTo(in.arg2.name, next)) {
                        return fail(pc, "jump to unknown label '" + in.arg2.name + "'");
                    }
                    break;
                }
                case TacOp::IfFalseGoto: {
                    if (!read(in.arg1).asBool() && !jumpTo(in.arg2.name, next)) {
                        return fail(pc, "jump to unknown label '" + in.arg2.name + "'");
                    }
                    break;
                }

                case TacOp::Print: {
                    Value v = read(in.arg1);
                    // The instruction records the declared type of the printed
                    // expression. Optimization can replace an operand with a
                    // constant of a wider type, so the instruction's type wins.
                    if (in.type != Type::Unknown && in.type != v.type) {
                        v = convert(v, in.type);
                    }
                    result_.output.push_back(v.text());
                    break;
                }

                case TacOp::Copy: {
                    Value v = read(in.arg1);
                    if (in.type != Type::Unknown) {
                        v = convert(v, in.type);
                    }
                    write(in.result, v);
                    break;
                }

                case TacOp::Cast:
                    write(in.result, convert(read(in.arg1), in.type));
                    break;

                case TacOp::Neg: {
                    const Value v = read(in.arg1);
                    write(in.result, v.type == Type::Float ? Value::makeFloat(-v.f)
                                                           : Value::makeInt(-v.i));
                    break;
                }
                case TacOp::Not:
                    write(in.result, Value::makeBool(!read(in.arg1).asBool()));
                    break;

                default: {
                    if (!tac_is_binary(in.op)) {
                        return fail(pc, std::string("unsupported opcode ") + tac_op_name(in.op));
                    }
                    std::string error;
                    const Value v = applyBinary(in, error);
                    if (!error.empty()) {
                        return fail(pc, error);
                    }
                    write(in.result, v);
                    break;
                }
            }
            pc = next;
        }

        collectVariables();
        return result_;
    }

private:
    ExecutionResult fail(std::size_t pc, const std::string& what) {
        result_.ok = false;
        result_.error = "Runtime error at instruction " + std::to_string(pc) + ": " + what;
        collectVariables();
        return result_;
    }

    void buildLabelMap() {
        for (std::size_t i = 0; i < instructions_.size(); ++i) {
            if (instructions_[i].op == TacOp::Label) {
                labels_[instructions_[i].arg1.name] = i;
            }
        }
    }

    // Pre-create every declared variable with its zero value, so the final
    // variable listing is identical whether or not a particular optimized
    // version happened to write to a given variable.
    void seedDeclaredVariables() {
        if (symbols_ == nullptr) {
            return;
        }
        for (const Symbol& s : symbols_->symbols()) {
            if (variables_.find(s.irName) == variables_.end()) {
                variables_.emplace(s.irName, defaultValue(s.type));
                order_.push_back(s.irName);
            }
        }
    }

    bool jumpTo(const std::string& label, std::size_t& next) {
        auto it = labels_.find(label);
        if (it == labels_.end()) {
            return false;
        }
        next = it->second;
        return true;
    }

    Value read(const Addr& a) {
        if (a.isConstant()) {
            return fromConstant(a);
        }
        if (a.isTemp()) {
            auto it = temps_.find(a.name);
            return it == temps_.end() ? defaultValue(a.type) : it->second;
        }
        if (a.isVar()) {
            auto it = variables_.find(a.name);
            return it == variables_.end() ? defaultValue(a.type) : it->second;
        }
        return Value::makeInt(0);
    }

    void write(const Addr& a, const Value& v) {
        if (a.isTemp()) {
            temps_[a.name] = v;
            return;
        }
        if (a.isVar()) {
            auto it = variables_.find(a.name);
            if (it == variables_.end()) {
                variables_.emplace(a.name, v);
                order_.push_back(a.name);
            } else {
                it->second = v;
            }
        }
    }

    static Value convert(const Value& v, Type target) {
        switch (target) {
            case Type::Float:
                return Value::makeFloat(v.asNumber());
            case Type::Int:
                return Value::makeInt(v.type == Type::Float ? static_cast<long long>(v.f) : v.i);
            case Type::Bool:
                return Value::makeBool(v.asBool());
            case Type::Char:
                return v.type == Type::Char ? v
                                            : Value::makeChar(static_cast<char>(v.asNumber()));
            default:
                return v;
        }
    }

    Value applyBinary(const Instruction& in, std::string& error) {
        const Value lhs = read(in.arg1);
        const Value rhs = read(in.arg2);
        const bool useFloat = in.type == Type::Float || lhs.type == Type::Float ||
                              rhs.type == Type::Float;

        if (tac_is_comparison(in.op)) {
            const double a = lhs.asNumber();
            const double b = rhs.asNumber();
            switch (in.op) {
                case TacOp::Lt: return Value::makeBool(a < b);
                case TacOp::Le: return Value::makeBool(a <= b);
                case TacOp::Gt: return Value::makeBool(a > b);
                case TacOp::Ge: return Value::makeBool(a >= b);
                case TacOp::Eq: return Value::makeBool(a == b);
                case TacOp::Ne: return Value::makeBool(a != b);
                default:        break;
            }
        }

        if (in.op == TacOp::Mod) {
            if (rhs.i == 0) {
                error = "modulo by zero";
                return Value::makeInt(0);
            }
            return Value::makeInt(lhs.i % rhs.i);
        }

        if (useFloat) {
            const double a = lhs.asNumber();
            const double b = rhs.asNumber();
            switch (in.op) {
                case TacOp::Add: return Value::makeFloat(a + b);
                case TacOp::Sub: return Value::makeFloat(a - b);
                case TacOp::Mul: return Value::makeFloat(a * b);
                case TacOp::Div:
                    if (b == 0.0) {
                        error = "division by zero";
                        return Value::makeFloat(0.0);
                    }
                    return Value::makeFloat(a / b);
                default: break;
            }
        } else {
            const long long a = lhs.type == Type::Char
                                    ? static_cast<long long>(static_cast<unsigned char>(lhs.c))
                                    : lhs.i;
            const long long b = rhs.type == Type::Char
                                    ? static_cast<long long>(static_cast<unsigned char>(rhs.c))
                                    : rhs.i;
            switch (in.op) {
                case TacOp::Add: return Value::makeInt(a + b);
                case TacOp::Sub: return Value::makeInt(a - b);
                case TacOp::Mul: return Value::makeInt(a * b);
                case TacOp::Div:
                    if (b == 0) {
                        error = "division by zero";
                        return Value::makeInt(0);
                    }
                    return Value::makeInt(a / b);
                default: break;
            }
        }

        error = std::string("unsupported binary opcode ") + tac_op_name(in.op);
        return Value::makeInt(0);
    }

    void collectVariables() {
        result_.variables.clear();
        for (const std::string& name : order_) {
            auto it = variables_.find(name);
            if (it == variables_.end()) {
                continue;
            }
            VariableState state;
            state.name = name;
            state.type = type_name(it->second.type);
            state.value = it->second.text();
            result_.variables.push_back(std::move(state));
        }
    }

    const InstructionList& instructions_;
    const SymbolTable* symbols_;
    long long stepLimit_;

    std::unordered_map<std::string, std::size_t> labels_;
    std::unordered_map<std::string, Value> temps_;
    std::unordered_map<std::string, Value> variables_;
    std::vector<std::string> order_;  // declaration / first-write order

    ExecutionResult result_;
};

}  // namespace

ExecutionResult interpret(const InstructionList& instructions, const SymbolTable* symbols,
                          long long stepLimit) {
    Machine machine(instructions, symbols, stepLimit);
    return machine.run();
}

}  // namespace educ

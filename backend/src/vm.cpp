#include "compiler/vm.hpp"

#include <unordered_map>
#include <vector>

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

Value convert(const Value& v, Type target) {
    switch (target) {
        case Type::Float:
            return Value::makeFloat(v.asNumber());
        case Type::Int:
            return Value::makeInt(v.type == Type::Float ? static_cast<long long>(v.f) : v.i);
        case Type::Bool:
            return Value::makeBool(v.asBool());
        case Type::Char:
            return v.type == Type::Char ? v : Value::makeChar(static_cast<char>(v.asNumber()));
        default:
            return v;
    }
}

class Machine {
public:
    Machine(const TargetProgram& program, const SymbolTable* symbols, const VmOptions& options)
        : program_(program),
          symbols_(symbols),
          options_(options),
          registers_(static_cast<std::size_t>(options.registerCount < 1 ? 1
                                                                        : options.registerCount)) {}

    ExecutionResult run() {
        buildLabelMap();
        seedDeclaredVariables();

        std::size_t pc = 0;
        while (pc < program_.size()) {
            if (++result_.steps > options_.stepLimit) {
                result_.ok = false;
                result_.stepLimitExceeded = true;
                result_.error = "Execution exceeded " + std::to_string(options_.stepLimit) +
                                " steps -- the program probably contains an infinite loop.";
                break;
            }

            const TargetInstruction& in = program_[pc];
            std::size_t next = pc + 1;

            switch (in.op) {
                case TargetOp::Label:
                    break;

                case TargetOp::Halt:
                    pc = program_.size();
                    continue;

                case TargetOp::Load: {
                    Value v = memoryAt(in.src.name, in.type);
                    if (in.type != Type::Unknown) {
                        v = convert(v, in.type);
                    }
                    setRegister(in.dst.reg, v);
                    break;
                }

                case TargetOp::LoadImm:
                    setRegister(in.dst.reg, in.src.immediate);
                    break;

                case TargetOp::Store: {
                    Value v = reg(in.src.reg);
                    if (in.type != Type::Unknown) {
                        v = convert(v, in.type);
                    }
                    writeMemory(in.dst.name, v);
                    break;
                }

                case TargetOp::Move:
                    setRegister(in.dst.reg, reg(in.src.reg));
                    break;

                case TargetOp::Add:
                case TargetOp::Sub:
                case TargetOp::Mul:
                case TargetOp::Div:
                case TargetOp::Mod: {
                    std::string error;
                    const Value v = arithmetic(in, error);
                    if (!error.empty()) {
                        return fail(pc, error);
                    }
                    setRegister(in.dst.reg, v);
                    break;
                }

                case TargetOp::Neg: {
                    const Value v = reg(in.dst.reg);
                    setRegister(in.dst.reg, (in.type == Type::Float || v.type == Type::Float)
                                                ? Value::makeFloat(-v.asNumber())
                                                : Value::makeInt(-v.i));
                    break;
                }

                case TargetOp::Not:
                    setRegister(in.dst.reg, Value::makeBool(!reg(in.dst.reg).asBool()));
                    break;

                case TargetOp::Cvtf:
                    setRegister(in.dst.reg, Value::makeFloat(reg(in.dst.reg).asNumber()));
                    break;

                case TargetOp::Cmp: {
                    // The flag register keeps the two compared magnitudes, which
                    // is enough for every conditional jump and keeps the model
                    // simple to explain.
                    flagLeft_ = reg(in.dst.reg).asNumber();
                    flagRight_ = operandValue(in).asNumber();
                    flagsValid_ = true;
                    break;
                }

                case TargetOp::SetLt: setRegister(in.dst.reg, Value::makeBool(flagLeft_ <  flagRight_)); break;
                case TargetOp::SetLe: setRegister(in.dst.reg, Value::makeBool(flagLeft_ <= flagRight_)); break;
                case TargetOp::SetGt: setRegister(in.dst.reg, Value::makeBool(flagLeft_ >  flagRight_)); break;
                case TargetOp::SetGe: setRegister(in.dst.reg, Value::makeBool(flagLeft_ >= flagRight_)); break;
                case TargetOp::SetEq: setRegister(in.dst.reg, Value::makeBool(flagLeft_ == flagRight_)); break;
                case TargetOp::SetNe: setRegister(in.dst.reg, Value::makeBool(flagLeft_ != flagRight_)); break;

                case TargetOp::Jmp:
                    if (!jumpTo(in.dst.name, next)) {
                        return fail(pc, "jump to unknown label '" + in.dst.name + "'");
                    }
                    break;

                case TargetOp::Jz:
                    if (!reg(in.dst.reg).asBool() && !jumpTo(in.src.name, next)) {
                        return fail(pc, "jump to unknown label '" + in.src.name + "'");
                    }
                    break;

                case TargetOp::Jnz:
                    if (reg(in.dst.reg).asBool() && !jumpTo(in.src.name, next)) {
                        return fail(pc, "jump to unknown label '" + in.src.name + "'");
                    }
                    break;

                case TargetOp::Jlt:
                case TargetOp::Jle:
                case TargetOp::Jgt:
                case TargetOp::Jge:
                case TargetOp::Jeq:
                case TargetOp::Jne: {
                    if (!flagsValid_) {
                        return fail(pc, "conditional jump with no preceding CMP");
                    }
                    bool take = false;
                    switch (in.op) {
                        case TargetOp::Jlt: take = flagLeft_ <  flagRight_; break;
                        case TargetOp::Jle: take = flagLeft_ <= flagRight_; break;
                        case TargetOp::Jgt: take = flagLeft_ >  flagRight_; break;
                        case TargetOp::Jge: take = flagLeft_ >= flagRight_; break;
                        case TargetOp::Jeq: take = flagLeft_ == flagRight_; break;
                        default:            take = flagLeft_ != flagRight_; break;
                    }
                    if (take && !jumpTo(in.dst.name, next)) {
                        return fail(pc, "jump to unknown label '" + in.dst.name + "'");
                    }
                    break;
                }

                case TargetOp::Print: {
                    Value v = reg(in.dst.reg);
                    if (in.type != Type::Unknown && in.type != v.type) {
                        v = convert(v, in.type);
                    }
                    result_.output.push_back(v.text());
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
        for (std::size_t i = 0; i < program_.size(); ++i) {
            if (program_[i].op == TargetOp::Label) {
                labels_[program_[i].dst.name] = i;
            }
        }
    }

    void seedDeclaredVariables() {
        if (symbols_ == nullptr) {
            return;
        }
        for (const Symbol& s : symbols_->symbols()) {
            if (memory_.find(s.irName) == memory_.end()) {
                memory_.emplace(s.irName, defaultValue(s.type));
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

    const Value& reg(int index) const {
        static const Value zero = Value::makeInt(0);
        if (index < 0 || static_cast<std::size_t>(index) >= registers_.size()) {
            return zero;
        }
        return registers_[static_cast<std::size_t>(index)];
    }

    void setRegister(int index, const Value& v) {
        if (index >= 0 && static_cast<std::size_t>(index) < registers_.size()) {
            registers_[static_cast<std::size_t>(index)] = v;
        }
    }

    Value memoryAt(const std::string& name, Type hint) {
        auto it = memory_.find(name);
        if (it == memory_.end()) {
            return defaultValue(hint);
        }
        return it->second;
    }

    void writeMemory(const std::string& name, const Value& v) {
        auto it = memory_.find(name);
        if (it == memory_.end()) {
            memory_.emplace(name, v);
            order_.push_back(name);
        } else {
            it->second = v;
        }
    }

    // The second operand of an ALU or CMP instruction: a register, a memory
    // location, or an immediate.
    Value operandValue(const TargetInstruction& in) {
        switch (in.src.kind) {
            case TargetOperand::Kind::Register:  return reg(in.src.reg);
            case TargetOperand::Kind::Memory:    return memoryAt(in.src.name, in.type);
            case TargetOperand::Kind::Immediate: return in.src.immediate;
            default:                             return Value::makeInt(0);
        }
    }

    Value arithmetic(const TargetInstruction& in, std::string& error) {
        const Value lhs = reg(in.dst.reg);
        const Value rhs = operandValue(in);
        const bool useFloat =
            in.type == Type::Float || lhs.type == Type::Float || rhs.type == Type::Float;

        if (in.op == TargetOp::Mod) {
            const long long b = rhs.i;
            if (b == 0) {
                error = "modulo by zero";
                return Value::makeInt(0);
            }
            return Value::makeInt(lhs.i % b);
        }

        if (useFloat) {
            const double a = lhs.asNumber();
            const double b = rhs.asNumber();
            switch (in.op) {
                case TargetOp::Add: return Value::makeFloat(a + b);
                case TargetOp::Sub: return Value::makeFloat(a - b);
                case TargetOp::Mul: return Value::makeFloat(a * b);
                case TargetOp::Div:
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
                case TargetOp::Add: return Value::makeInt(a + b);
                case TargetOp::Sub: return Value::makeInt(a - b);
                case TargetOp::Mul: return Value::makeInt(a * b);
                case TargetOp::Div:
                    if (b == 0) {
                        error = "division by zero";
                        return Value::makeInt(0);
                    }
                    return Value::makeInt(a / b);
                default: break;
            }
        }

        error = std::string("unsupported opcode ") + target_op_name(in.op);
        return Value::makeInt(0);
    }

    void collectVariables() {
        result_.variables.clear();
        for (const std::string& name : order_) {
            // Spilled temporaries also live in memory; they are not part of the
            // program's observable state, so they are filtered out here. A
            // temporary is recognisable by its generated name.
            if (symbols_ != nullptr && !isDeclared(name)) {
                continue;
            }
            auto it = memory_.find(name);
            if (it == memory_.end()) {
                continue;
            }
            VariableState state;
            state.name = name;
            state.type = type_name(it->second.type);
            state.value = it->second.text();
            result_.variables.push_back(std::move(state));
        }
    }

    bool isDeclared(const std::string& name) const {
        for (const Symbol& s : symbols_->symbols()) {
            if (s.irName == name) {
                return true;
            }
        }
        return false;
    }

    const TargetProgram& program_;
    const SymbolTable* symbols_;
    VmOptions options_;

    std::vector<Value> registers_;
    std::unordered_map<std::string, Value> memory_;
    std::vector<std::string> order_;
    std::unordered_map<std::string, std::size_t> labels_;

    double flagLeft_ = 0.0;
    double flagRight_ = 0.0;
    bool flagsValid_ = false;

    ExecutionResult result_;
};

}  // namespace

ExecutionResult run_target(const TargetProgram& program, const SymbolTable* symbols,
                           const VmOptions& options) {
    Machine machine(program, symbols, options);
    return machine.run();
}

}  // namespace educ

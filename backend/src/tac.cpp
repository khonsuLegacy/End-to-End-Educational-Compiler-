#include "compiler/tac.hpp"

#include <cmath>
#include <iomanip>
#include <sstream>
#include <unordered_map>
#include <utility>

namespace educ {

std::string format_float(double value) {
    if (std::isnan(value)) {
        return "nan";
    }
    if (std::isinf(value)) {
        return value > 0 ? "inf" : "-inf";
    }
    std::ostringstream out;
    // Six significant digits, trailing zeros trimmed, but always at least one
    // decimal place so a float never prints as if it were an int.
    out << std::setprecision(6) << std::fixed << value;
    std::string s = out.str();
    const std::size_t dot = s.find('.');
    if (dot != std::string::npos) {
        std::size_t last = s.find_last_not_of('0');
        if (last == dot) {
            last = dot + 1;  // keep "2.0" rather than "2."
        }
        s.erase(last + 1);
    }
    return s;
}

const char* tac_op_name(TacOp op) {
    switch (op) {
        case TacOp::Add:         return "Add";
        case TacOp::Sub:         return "Sub";
        case TacOp::Mul:         return "Mul";
        case TacOp::Div:         return "Div";
        case TacOp::Mod:         return "Mod";
        case TacOp::Lt:          return "Lt";
        case TacOp::Le:          return "Le";
        case TacOp::Gt:          return "Gt";
        case TacOp::Ge:          return "Ge";
        case TacOp::Eq:          return "Eq";
        case TacOp::Ne:          return "Ne";
        case TacOp::Neg:         return "Neg";
        case TacOp::Not:         return "Not";
        case TacOp::Copy:        return "Copy";
        case TacOp::Cast:        return "Cast";
        case TacOp::Label:       return "Label";
        case TacOp::Goto:        return "Goto";
        case TacOp::IfGoto:      return "IfGoto";
        case TacOp::IfFalseGoto: return "IfFalseGoto";
        case TacOp::Print:       return "Print";
    }
    return "?";
}

const char* tac_op_symbol(TacOp op) {
    switch (op) {
        case TacOp::Add:         return "+";
        case TacOp::Sub:         return "-";
        case TacOp::Mul:         return "*";
        case TacOp::Div:         return "/";
        case TacOp::Mod:         return "%";
        case TacOp::Lt:          return "<";
        case TacOp::Le:          return "<=";
        case TacOp::Gt:          return ">";
        case TacOp::Ge:          return ">=";
        case TacOp::Eq:          return "==";
        case TacOp::Ne:          return "!=";
        case TacOp::Neg:         return "-";
        case TacOp::Not:         return "!";
        case TacOp::Copy:        return "=";
        case TacOp::Cast:        return "cast";
        case TacOp::Label:       return "label";
        case TacOp::Goto:        return "goto";
        case TacOp::IfGoto:      return "if";
        case TacOp::IfFalseGoto: return "ifFalse";
        case TacOp::Print:       return "print";
    }
    return "?";
}

bool tac_is_jump(TacOp op) {
    return op == TacOp::Goto || op == TacOp::IfGoto || op == TacOp::IfFalseGoto;
}

bool tac_is_binary(TacOp op) {
    switch (op) {
        case TacOp::Add:
        case TacOp::Sub:
        case TacOp::Mul:
        case TacOp::Div:
        case TacOp::Mod:
        case TacOp::Lt:
        case TacOp::Le:
        case TacOp::Gt:
        case TacOp::Ge:
        case TacOp::Eq:
        case TacOp::Ne:
            return true;
        default:
            return false;
    }
}

bool tac_is_comparison(TacOp op) {
    switch (op) {
        case TacOp::Lt:
        case TacOp::Le:
        case TacOp::Gt:
        case TacOp::Ge:
        case TacOp::Eq:
        case TacOp::Ne:
            return true;
        default:
            return false;
    }
}

bool tac_writes_result(TacOp op) {
    switch (op) {
        case TacOp::Label:
        case TacOp::Goto:
        case TacOp::IfGoto:
        case TacOp::IfFalseGoto:
        case TacOp::Print:
            return false;
        default:
            return true;
    }
}

// -----------------------------------------------------------------------------
//  Addr
// -----------------------------------------------------------------------------

Addr Addr::temp(std::string name, Type type) {
    Addr a;
    a.kind = Kind::Temp;
    a.name = std::move(name);
    a.type = type;
    return a;
}

Addr Addr::var(std::string name, Type type, int symbolId) {
    Addr a;
    a.kind = Kind::Var;
    a.name = std::move(name);
    a.type = type;
    a.symbolId = symbolId;
    return a;
}

Addr Addr::label(std::string name) {
    Addr a;
    a.kind = Kind::Label;
    a.name = std::move(name);
    return a;
}

Addr Addr::constInt(long long v) {
    Addr a;
    a.kind = Kind::ConstInt;
    a.type = Type::Int;
    a.intValue = v;
    return a;
}

Addr Addr::constFloat(double v) {
    Addr a;
    a.kind = Kind::ConstFloat;
    a.type = Type::Float;
    a.floatValue = v;
    return a;
}

Addr Addr::constChar(char v) {
    Addr a;
    a.kind = Kind::ConstChar;
    a.type = Type::Char;
    a.charValue = v;
    return a;
}

Addr Addr::constBool(bool v) {
    Addr a;
    a.kind = Kind::ConstBool;
    a.type = Type::Bool;
    a.boolValue = v;
    return a;
}

double Addr::numeric() const {
    switch (kind) {
        case Kind::ConstInt:   return static_cast<double>(intValue);
        case Kind::ConstFloat: return floatValue;
        case Kind::ConstChar:  return static_cast<double>(static_cast<unsigned char>(charValue));
        case Kind::ConstBool:  return boolValue ? 1.0 : 0.0;
        default:               return 0.0;
    }
}

std::string Addr::text() const {
    switch (kind) {
        case Kind::Empty:
            return "-";
        case Kind::Temp:
        case Kind::Var:
        case Kind::Label:
            return name;
        case Kind::ConstInt:
            return std::to_string(intValue);
        case Kind::ConstFloat:
            return format_float(floatValue);
        case Kind::ConstChar: {
            // Printable characters show as 'a'; control characters as escapes.
            switch (charValue) {
                case '\n': return "'\\n'";
                case '\t': return "'\\t'";
                case '\r': return "'\\r'";
                case '\0': return "'\\0'";
                case '\\': return "'\\\\'";
                case '\'': return "'\\''";
                default:   return std::string("'") + charValue + "'";
            }
        }
        case Kind::ConstBool:
            return boolValue ? "true" : "false";
    }
    return "?";
}

bool operator==(const Addr& a, const Addr& b) {
    if (a.kind != b.kind) {
        return false;
    }
    switch (a.kind) {
        case Addr::Kind::Empty:
            return true;
        case Addr::Kind::Temp:
        case Addr::Kind::Var:
        case Addr::Kind::Label:
            return a.name == b.name;
        case Addr::Kind::ConstInt:
            return a.intValue == b.intValue;
        case Addr::Kind::ConstFloat:
            return a.floatValue == b.floatValue;
        case Addr::Kind::ConstChar:
            return a.charValue == b.charValue;
        case Addr::Kind::ConstBool:
            return a.boolValue == b.boolValue;
    }
    return false;
}

// -----------------------------------------------------------------------------
//  Instruction rendering
// -----------------------------------------------------------------------------

std::string Instruction::text() const {
    switch (op) {
        case TacOp::Label:
            return arg1.text() + ":";
        case TacOp::Goto:
            return "goto " + arg1.text();
        case TacOp::IfGoto:
            return "if " + arg1.text() + " goto " + arg2.text();
        case TacOp::IfFalseGoto:
            return "ifFalse " + arg1.text() + " goto " + arg2.text();
        case TacOp::Print:
            return "print " + arg1.text();
        case TacOp::Copy:
            return result.text() + " = " + arg1.text();
        case TacOp::Cast:
            return result.text() + " = (" + type_name(type) + ") " + arg1.text();
        case TacOp::Neg:
        case TacOp::Not:
            return result.text() + " = " + tac_op_symbol(op) + arg1.text();
        default:
            return result.text() + " = " + arg1.text() + " " + tac_op_symbol(op) + " " +
                   arg2.text();
    }
}

void renumber(InstructionList& instructions) {
    for (std::size_t i = 0; i < instructions.size(); ++i) {
        instructions[i].index = static_cast<int>(i);
    }
}

std::string instructions_to_text(const InstructionList& instructions) {
    std::ostringstream out;
    for (const auto& instr : instructions) {
        // Labels sit flush left; everything else is indented, the way assembly
        // listings are conventionally laid out.
        if (instr.op == TacOp::Label) {
            out << instr.text() << "\n";
        } else {
            out << "    " << instr.text() << "\n";
        }
    }
    return out.str();
}

// -----------------------------------------------------------------------------
//  Derived views
// -----------------------------------------------------------------------------

std::vector<Quadruple> to_quadruples(const InstructionList& instructions) {
    std::vector<Quadruple> quads;
    quads.reserve(instructions.size());
    for (std::size_t i = 0; i < instructions.size(); ++i) {
        const Instruction& in = instructions[i];
        Quadruple q;
        q.index = static_cast<int>(i);
        q.op = tac_op_symbol(in.op);
        q.arg1 = in.arg1.empty() ? "-" : in.arg1.text();
        q.arg2 = in.arg2.empty() ? "-" : in.arg2.text();
        q.result = in.result.empty() ? "-" : in.result.text();

        // Jumps carry their target in the result column, which is how the
        // textbook quadruple for "goto L" is usually written: (goto, -, -, L).
        if (in.op == TacOp::Goto) {
            q.arg1 = "-";
            q.result = in.arg1.text();
        } else if (in.op == TacOp::IfGoto || in.op == TacOp::IfFalseGoto) {
            q.arg2 = "-";
            q.result = in.arg2.text();
        } else if (in.op == TacOp::Label) {
            q.arg1 = "-";
            q.result = in.arg1.text();
        } else if (in.op == TacOp::Cast) {
            q.arg2 = type_name(in.type);
        }
        quads.push_back(std::move(q));
    }
    return quads;
}

std::vector<Triple> to_triples(const InstructionList& instructions) {
    // A triple has no result column: whoever needs an instruction's result
    // refers to it by index. So the first step is a map from each temporary to
    // the index of the triple that computes it.
    std::unordered_map<std::string, int> tempDefinition;
    for (std::size_t i = 0; i < instructions.size(); ++i) {
        const Instruction& in = instructions[i];
        if (tac_writes_result(in.op) && in.result.isTemp()) {
            tempDefinition[in.result.name] = static_cast<int>(i);
        }
    }

    auto render = [&](const Addr& a) -> std::string {
        if (a.empty()) {
            return "-";
        }
        if (a.isTemp()) {
            auto it = tempDefinition.find(a.name);
            if (it != tempDefinition.end()) {
                return "(" + std::to_string(it->second) + ")";
            }
        }
        return a.text();
    };

    std::vector<Triple> triples;
    triples.reserve(instructions.size());
    for (std::size_t i = 0; i < instructions.size(); ++i) {
        const Instruction& in = instructions[i];
        Triple t;
        t.index = static_cast<int>(i);
        t.op = tac_op_symbol(in.op);

        switch (in.op) {
            case TacOp::Label:
            case TacOp::Goto:
                t.arg1 = in.arg1.text();
                t.arg2 = "-";
                break;
            case TacOp::IfGoto:
            case TacOp::IfFalseGoto:
                t.arg1 = render(in.arg1);
                t.arg2 = in.arg2.text();  // the label, never a temp reference
                break;
            case TacOp::Print:
                t.arg1 = render(in.arg1);
                t.arg2 = "-";
                break;
            case TacOp::Cast:
                t.op = "(" + std::string(type_name(in.type)) + ")";
                t.arg1 = render(in.arg1);
                t.arg2 = "-";
                break;
            case TacOp::Neg:
            case TacOp::Not:
                t.arg1 = render(in.arg1);
                t.arg2 = "-";
                break;
            case TacOp::Copy:
                // Writing into a named variable keeps the variable as arg1:
                //     a = t2     ->     (=, a, (2))
                // A copy into a temporary needs no destination at all, since
                // the triple index is the destination.
                if (in.result.isVar()) {
                    t.arg1 = in.result.text();
                    t.arg2 = render(in.arg1);
                } else {
                    t.arg1 = render(in.arg1);
                    t.arg2 = "-";
                }
                break;
            default:
                t.arg1 = render(in.arg1);
                t.arg2 = render(in.arg2);
                // An arithmetic instruction whose result is a *variable* rather
                // than a temporary (produced by copy propagation) needs the
                // destination recorded, so it becomes two triples' worth of
                // information; we keep it readable by naming the variable.
                if (in.result.isVar()) {
                    t.op = std::string(tac_op_symbol(in.op)) + "=>" + in.result.text();
                }
                break;
        }
        triples.push_back(std::move(t));
    }
    return triples;
}

}  // namespace educ

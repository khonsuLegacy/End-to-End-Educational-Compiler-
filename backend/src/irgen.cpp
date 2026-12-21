#include "compiler/irgen.hpp"

#include <utility>

namespace educ {
namespace {

// Maps a source-level binary operator to its TAC opcode.
TacOp tacOpFor(TokenType op) {
    switch (op) {
        case TokenType::Plus:         return TacOp::Add;
        case TokenType::Minus:        return TacOp::Sub;
        case TokenType::Star:         return TacOp::Mul;
        case TokenType::Slash:        return TacOp::Div;
        case TokenType::Percent:      return TacOp::Mod;
        case TokenType::Less:         return TacOp::Lt;
        case TokenType::LessEqual:    return TacOp::Le;
        case TokenType::Greater:      return TacOp::Gt;
        case TokenType::GreaterEqual: return TacOp::Ge;
        case TokenType::Equal:        return TacOp::Eq;
        case TokenType::NotEqual:     return TacOp::Ne;
        default:                      return TacOp::Copy;
    }
}

}  // namespace

IrGenerator::IrGenerator(const SymbolTable& symbols) : symbols_(symbols) {}

InstructionList IrGenerator::generate(Program& program) {
    instructions_.clear();
    tempCounter_ = 0;
    labelCounter_ = 0;
    program.accept(*this);
    renumber(instructions_);
    return instructions_;
}

Addr IrGenerator::newTemp(Type type) {
    ++tempCounter_;
    return Addr::temp("t" + std::to_string(tempCounter_), type);
}

Addr IrGenerator::newLabel() {
    ++labelCounter_;
    return Addr::label("L" + std::to_string(labelCounter_));
}

void IrGenerator::emit(Instruction instruction) {
    if (instruction.location.line == 0) {
        instruction.location = currentLocation_;
    }
    instruction.index = static_cast<int>(instructions_.size());
    instructions_.push_back(std::move(instruction));
}

void IrGenerator::emitLabel(const Addr& label, SourceLocation where) {
    Instruction in;
    in.op = TacOp::Label;
    in.arg1 = label;
    in.location = where;
    emit(std::move(in));
}

Addr IrGenerator::evaluate(Expr* expr) {
    if (expr == nullptr) {
        return Addr{};
    }
    value_ = Addr{};
    expr->accept(*this);
    return value_;
}

Addr IrGenerator::coerce(const Addr& value, Type target, SourceLocation where) {
    // The only implicit conversion in EduLang is int -> float.
    if (target != Type::Float || value.type == Type::Float) {
        return value;
    }
    if (value.type != Type::Int) {
        return value;
    }
    // Fold the conversion of a literal rather than emitting an instruction for
    // it: `1 + 2.0` should not cost a runtime cast.
    if (value.kind == Addr::Kind::ConstInt) {
        return Addr::constFloat(static_cast<double>(value.intValue));
    }
    Addr t = newTemp(Type::Float);
    Instruction in;
    in.op = TacOp::Cast;
    in.result = t;
    in.arg1 = value;
    in.type = Type::Float;
    in.location = where;
    emit(std::move(in));
    return t;
}

// =============================================================================
//  Statements
// =============================================================================

void IrGenerator::visit(Program& node) {
    for (auto& stmt : node.statements) {
        if (stmt) {
            stmt->accept(*this);
        }
    }
}

void IrGenerator::visit(Block& node) {
    // Blocks produce no instructions of their own: scoping was resolved during
    // semantic analysis, and every variable already has a unique symbol.
    for (auto& stmt : node.statements) {
        if (stmt) {
            stmt->accept(*this);
        }
    }
}

void IrGenerator::visit(VarDecl& node) {
    currentLocation_ = node.location;
    for (auto& decl : node.declarators) {
        if (!decl.init) {
            // A declaration without an initializer generates nothing. Storage
            // is implicit; the VM and interpreter default it to zero.
            continue;
        }
        currentLocation_ = decl.location;
        Addr value = evaluate(decl.init.get());
        value = coerce(value, node.declaredType, decl.location);

        const Symbol* symbol = symbols_.byId(decl.symbolId);
        // Use the symbol's IR name, not the source name: a shadowing
        // declaration must not share storage with the one it shadows.
        Addr target = Addr::var(symbol != nullptr ? symbol->irName : decl.name,
                                node.declaredType,
                                symbol != nullptr ? symbol->id : decl.symbolId);

        Instruction in;
        in.op = TacOp::Copy;
        in.result = target;
        in.arg1 = value;
        in.type = node.declaredType;
        in.location = decl.location;
        emit(std::move(in));
    }
}

void IrGenerator::visit(ExprStmt& node) {
    currentLocation_ = node.location;
    evaluate(node.expression.get());
}

void IrGenerator::visit(IfStmt& node) {
    currentLocation_ = node.location;
    //      <cond>
    //      ifFalse c goto Lelse        (or Lend when there is no else)
    //      <then>
    //      goto Lend                   (only emitted when there is an else)
    //    Lelse:
    //      <else>
    //    Lend:
    const Addr condition = evaluate(node.condition.get());
    const Addr elseLabel = newLabel();
    const Addr endLabel = node.elseBranch ? newLabel() : elseLabel;

    Instruction branch;
    branch.op = TacOp::IfFalseGoto;
    branch.arg1 = condition;
    branch.arg2 = elseLabel;
    branch.location = node.location;
    emit(std::move(branch));

    if (node.thenBranch) {
        node.thenBranch->accept(*this);
    }

    if (node.elseBranch) {
        Instruction jump;
        jump.op = TacOp::Goto;
        jump.arg1 = endLabel;
        jump.location = node.location;
        emit(std::move(jump));

        emitLabel(elseLabel, node.elseBranch->location);
        node.elseBranch->accept(*this);
        emitLabel(endLabel, node.location);
    } else {
        emitLabel(elseLabel, node.location);
    }
}

void IrGenerator::visit(WhileStmt& node) {
    currentLocation_ = node.location;
    //    Lcond:
    //      <cond>
    //      ifFalse c goto Lend
    //      <body>
    //      goto Lcond
    //    Lend:
    const Addr condLabel = newLabel();
    const Addr endLabel = newLabel();

    emitLabel(condLabel, node.location);
    const Addr condition = evaluate(node.condition.get());

    Instruction branch;
    branch.op = TacOp::IfFalseGoto;
    branch.arg1 = condition;
    branch.arg2 = endLabel;
    branch.location = node.location;
    emit(std::move(branch));

    if (node.body) {
        node.body->accept(*this);
    }

    Instruction back;
    back.op = TacOp::Goto;
    back.arg1 = condLabel;
    back.location = node.location;
    emit(std::move(back));

    emitLabel(endLabel, node.location);
}

void IrGenerator::visit(ForStmt& node) {
    currentLocation_ = node.location;
    //      <init>
    //    Lcond:
    //      <cond>                      (omitted entirely when absent)
    //      ifFalse c goto Lend
    //      <body>
    //      <update>
    //      goto Lcond
    //    Lend:
    if (node.init) {
        node.init->accept(*this);
    }

    const Addr condLabel = newLabel();
    const Addr endLabel = newLabel();

    emitLabel(condLabel, node.location);

    if (node.condition) {
        const Addr condition = evaluate(node.condition.get());
        Instruction branch;
        branch.op = TacOp::IfFalseGoto;
        branch.arg1 = condition;
        branch.arg2 = endLabel;
        branch.location = node.condition->location;
        emit(std::move(branch));
    }

    if (node.body) {
        node.body->accept(*this);
    }
    if (node.update) {
        currentLocation_ = node.update->location;
        evaluate(node.update.get());
    }

    Instruction back;
    back.op = TacOp::Goto;
    back.arg1 = condLabel;
    back.location = node.location;
    emit(std::move(back));

    emitLabel(endLabel, node.location);
}

void IrGenerator::visit(PrintStmt& node) {
    currentLocation_ = node.location;
    const Addr value = evaluate(node.value.get());
    Instruction in;
    in.op = TacOp::Print;
    in.arg1 = value;
    in.type = node.value ? node.value->type : Type::Unknown;
    in.location = node.location;
    emit(std::move(in));
}

// =============================================================================
//  Expressions
// =============================================================================

void IrGenerator::visit(Assign& node) {
    Addr value = evaluate(node.value.get());

    const Symbol* symbol = symbols_.byId(node.symbolId);
    const Type targetType = symbol != nullptr ? symbol->type : node.type;
    value = coerce(value, targetType, node.location);

    Addr target = Addr::var(symbol != nullptr ? symbol->irName : node.name, targetType,
                            node.symbolId);

    Instruction in;
    in.op = TacOp::Copy;
    in.result = target;
    in.arg1 = value;
    in.type = targetType;
    in.location = node.location;
    emit(std::move(in));

    // An assignment's value is the variable itself, so `a = b = c` works and
    // `print(a = 1)` would print a's new value.
    value_ = target;
}

Addr IrGenerator::generateShortCircuit(BinaryOp& node) {
    // See the header comment for the emitted shape.
    const Addr result = newTemp(Type::Bool);
    const Addr shortLabel = newLabel();  // taken when the left operand decides
    const Addr endLabel = newLabel();

    const Addr left = evaluate(node.left.get());

    Instruction branch;
    // '&&' short-circuits on FALSE, '||' short-circuits on TRUE.
    branch.op = (node.op == TokenType::AndAnd) ? TacOp::IfFalseGoto : TacOp::IfGoto;
    branch.arg1 = left;
    branch.arg2 = shortLabel;
    branch.location = node.location;
    emit(std::move(branch));

    // The left operand did not decide the answer, so the result is whatever the
    // right operand evaluates to.
    const Addr right = evaluate(node.right.get());
    Instruction copyRight;
    copyRight.op = TacOp::Copy;
    copyRight.result = result;
    copyRight.arg1 = right;
    copyRight.type = Type::Bool;
    copyRight.location = node.location;
    emit(std::move(copyRight));

    Instruction jump;
    jump.op = TacOp::Goto;
    jump.arg1 = endLabel;
    jump.location = node.location;
    emit(std::move(jump));

    emitLabel(shortLabel, node.location);
    Instruction copyShort;
    copyShort.op = TacOp::Copy;
    copyShort.result = result;
    copyShort.arg1 = Addr::constBool(node.op == TokenType::OrOr);
    copyShort.type = Type::Bool;
    copyShort.location = node.location;
    emit(std::move(copyShort));

    emitLabel(endLabel, node.location);
    return result;
}

void IrGenerator::visit(BinaryOp& node) {
    if (node.isLogical()) {
        value_ = generateShortCircuit(node);
        return;
    }

    Addr left = evaluate(node.left.get());
    Addr right = evaluate(node.right.get());

    // Decide the type the operation is performed in. For a comparison the
    // result is bool, but the COMPARISON itself still happens in int or float,
    // so the operand type has to be worked out separately from node.type.
    Type operationType = node.type;
    if (node.isComparison()) {
        operationType = (left.type == Type::Float || right.type == Type::Float) ? Type::Float
                                                                               : left.type;
    }

    if (operationType == Type::Float) {
        left = coerce(left, Type::Float, node.location);
        right = coerce(right, Type::Float, node.location);
    }

    const Addr result = newTemp(node.type);
    Instruction in;
    in.op = tacOpFor(node.op);
    in.result = result;
    in.arg1 = left;
    in.arg2 = right;
    in.type = operationType;
    in.location = node.location;
    emit(std::move(in));

    value_ = result;
}

void IrGenerator::visit(UnaryOp& node) {
    const Addr operand = evaluate(node.operand.get());
    const Addr result = newTemp(node.type);

    Instruction in;
    in.op = (node.op == TokenType::Minus) ? TacOp::Neg : TacOp::Not;
    in.result = result;
    in.arg1 = operand;
    in.type = node.type;
    in.location = node.location;
    emit(std::move(in));

    value_ = result;
}

void IrGenerator::visit(Identifier& node) {
    // A variable already IS an address: no temporary, no instruction. This is
    // the rule that keeps `a = b + c * d` down to three instructions.
    const Symbol* symbol = symbols_.byId(node.symbolId);
    value_ = Addr::var(symbol != nullptr ? symbol->irName : node.name, node.type, node.symbolId);
}

void IrGenerator::visit(Literal& node) {
    // Likewise a constant is its own address.
    switch (node.literalType) {
        case TokenType::IntLiteral:
            value_ = Addr::constInt(node.intValue);
            break;
        case TokenType::FloatLiteral:
            value_ = Addr::constFloat(node.floatValue);
            break;
        case TokenType::CharLiteral:
            value_ = Addr::constChar(node.charValue);
            break;
        case TokenType::BoolLiteral:
            value_ = Addr::constBool(node.boolValue);
            break;
        default:
            value_ = Addr{};
            break;
    }
}

InstructionList generate_ir(Program& program, const SymbolTable& symbols) {
    IrGenerator generator(symbols);
    return generator.generate(program);
}

}  // namespace educ

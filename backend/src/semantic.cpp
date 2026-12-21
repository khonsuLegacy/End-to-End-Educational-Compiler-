#include "compiler/semantic.hpp"

#include <string>

namespace educ {
namespace {

std::string opText(TokenType op) {
    switch (op) {
        case TokenType::Plus:         return "+";
        case TokenType::Minus:        return "-";
        case TokenType::Star:         return "*";
        case TokenType::Slash:        return "/";
        case TokenType::Percent:      return "%";
        case TokenType::Equal:        return "==";
        case TokenType::NotEqual:     return "!=";
        case TokenType::Less:         return "<";
        case TokenType::LessEqual:    return "<=";
        case TokenType::Greater:      return ">";
        case TokenType::GreaterEqual: return ">=";
        case TokenType::AndAnd:       return "&&";
        case TokenType::OrOr:         return "||";
        case TokenType::Bang:         return "!";
        default:                      return token_type_name(op);
    }
}

}  // namespace

SemanticAnalyzer::SemanticAnalyzer(Diagnostics& diagnostics) : diagnostics_(diagnostics) {}

void SemanticAnalyzer::analyze(Program& program) { program.accept(*this); }

Type SemanticAnalyzer::typeOf(Expr* expr) {
    if (expr == nullptr) {
        return Type::Error;
    }
    expr->accept(*this);
    return expr->type;
}

bool SemanticAnalyzer::isLiteralZero(const Expr* expr) {
    if (expr == nullptr || expr->kind != NodeKind::Literal) {
        return false;
    }
    const auto* lit = static_cast<const Literal*>(expr);
    if (lit->literalType == TokenType::IntLiteral) {
        return lit->intValue == 0;
    }
    if (lit->literalType == TokenType::FloatLiteral) {
        return lit->floatValue == 0.0;
    }
    return false;
}

void SemanticAnalyzer::reportBadOperands(TokenType op, Type left, Type right,
                                         SourceLocation where) {
    // Suppress follow-up noise: an operand that is already poisoned had its own
    // error reported where it originated.
    if (left == Type::Error || right == Type::Error) {
        return;
    }
    std::string hint;
    if (op == TokenType::AndAnd || op == TokenType::OrOr) {
        hint = "'&&' and '||' need bool operands. Compare values first, as in 'a > 0 && b > 0'.";
    } else if (op == TokenType::Percent) {
        hint = "'%' requires two int operands.";
    } else if (left == Type::Char || right == Type::Char) {
        hint = "EduLang does not treat char as a number. Compare chars with '==' instead.";
    } else if (left == Type::Bool || right == Type::Bool) {
        hint = "bool values cannot take part in arithmetic.";
    }
    diagnostics_.error(ErrorKind::Semantic,
                       "Operator '" + opText(op) + "' cannot be applied to " + type_name(left) +
                           " and " + type_name(right),
                       where, std::move(hint));
}

void SemanticAnalyzer::requireBoolCondition(Expr* condition, const char* construct) {
    if (condition == nullptr) {
        return;  // 'for (;;)' -- an absent condition means "always true"
    }
    const Type t = condition->type;
    if (t == Type::Bool || t == Type::Error || t == Type::Unknown) {
        return;
    }
    // See docs/grammar.md section 4.3: conditions are STRICTLY bool. C's
    // "nonzero is true" rule hides the '=' vs '==' mistake, which is precisely
    // the error a teaching compiler should surface.
    std::string hint = "Conditions in EduLang must be bool.";
    if (t == Type::Int || t == Type::Float) {
        hint += " Write an explicit comparison, as in 'x != 0'.";
    }
    diagnostics_.error(ErrorKind::Semantic,
                       std::string("Condition of '") + construct + "' must be bool, found " +
                           type_name(t),
                       condition->location, std::move(hint));
}

// =============================================================================
//  Statements
// =============================================================================

void SemanticAnalyzer::visit(Program& node) {
    // The global scope is opened by SymbolTable's constructor.
    node.scopeId = symbols_.currentScopeId();
    for (auto& stmt : node.statements) {
        if (stmt) {
            stmt->accept(*this);
        }
    }
}

void SemanticAnalyzer::visit(Block& node) {
    node.scopeId = symbols_.enterScope(node.location, "block");
    for (auto& stmt : node.statements) {
        if (stmt) {
            stmt->accept(*this);
        }
    }
    symbols_.exitScope();
}

void SemanticAnalyzer::visit(VarDecl& node) {
    for (auto& decl : node.declarators) {
        // The initializer is analyzed BEFORE the name is declared, so
        //     int a = a;
        // reports "Undeclared variable 'a'" instead of quietly reading
        // uninitialized storage. (It also makes `int a = 1, b = a;` work,
        // because 'a' is already declared by the time 'b' is processed.)
        Type initType = Type::Unknown;
        if (decl.init) {
            initType = typeOf(decl.init.get());
        }

        Symbol* symbol = symbols_.declare(decl.name, node.declaredType, decl.location);
        if (symbol == nullptr) {
            const Symbol* existing = symbols_.lookupInCurrentScope(decl.name);
            std::string hint = "Pick a different name, or remove this declaration.";
            if (existing != nullptr) {
                hint = "'" + decl.name + "' was already declared on line " +
                       std::to_string(existing->declaredAt.line) +
                       ". Shadowing is only allowed in an inner '{ }' block.";
            }
            diagnostics_.error(ErrorKind::Semantic,
                               "Variable '" + decl.name + "' is already declared in this scope",
                               decl.location, std::move(hint),
                               static_cast<int>(decl.name.size()));
            // Bind to the existing symbol anyway so later phases have something
            // consistent to work with.
            if (existing != nullptr) {
                decl.symbolId = existing->id;
            }
            continue;
        }

        decl.symbolId = symbol->id;

        if (decl.init) {
            if (!isAssignable(initType, node.declaredType) && initType != Type::Unknown) {
                std::string hint;
                if (initType == Type::Float && node.declaredType == Type::Int) {
                    hint = "Assigning float to int would silently lose the fractional part, so "
                           "EduLang rejects it. Declare the variable as float instead.";
                } else {
                    hint = std::string("The initializer has type ") + type_name(initType) +
                           " but the variable is declared " + type_name(node.declaredType) + ".";
                }
                diagnostics_.error(ErrorKind::Semantic,
                                   std::string("Cannot initialize ") +
                                       type_name(node.declaredType) + " variable '" + decl.name +
                                       "' with " + type_name(initType),
                                   decl.init->location, std::move(hint));
            }
            symbol->initialized = true;
        }
    }
}

void SemanticAnalyzer::visit(ExprStmt& node) {
    if (node.expression) {
        typeOf(node.expression.get());
    }
}

void SemanticAnalyzer::visit(IfStmt& node) {
    if (node.condition) {
        typeOf(node.condition.get());
        requireBoolCondition(node.condition.get(), "if");
    }
    if (node.thenBranch) {
        node.thenBranch->accept(*this);
    }
    if (node.elseBranch) {
        node.elseBranch->accept(*this);
    }
}

void SemanticAnalyzer::visit(WhileStmt& node) {
    if (node.condition) {
        typeOf(node.condition.get());
        requireBoolCondition(node.condition.get(), "while");
    }
    if (node.body) {
        node.body->accept(*this);
    }
}

void SemanticAnalyzer::visit(ForStmt& node) {
    // The for statement owns a scope so that `for (int i = 0; ...)` does not
    // leak 'i' into the enclosing scope.
    node.scopeId = symbols_.enterScope(node.location, "for");
    if (node.init) {
        node.init->accept(*this);
    }
    if (node.condition) {
        typeOf(node.condition.get());
        requireBoolCondition(node.condition.get(), "for");
    }
    if (node.update) {
        typeOf(node.update.get());
    }
    if (node.body) {
        node.body->accept(*this);
    }
    symbols_.exitScope();
}

void SemanticAnalyzer::visit(PrintStmt& node) {
    if (!node.value) {
        return;
    }
    const Type t = typeOf(node.value.get());
    if (t == Type::Unknown) {
        diagnostics_.error(ErrorKind::Semantic, "Cannot determine the type of the printed value",
                           node.value->location, {});
    }
}

// =============================================================================
//  Expressions
// =============================================================================

void SemanticAnalyzer::visit(Assign& node) {
    Symbol* symbol = symbols_.lookup(node.name);
    const Type valueType = typeOf(node.value.get());

    if (symbol == nullptr) {
        diagnostics_.error(ErrorKind::Semantic, "Undeclared variable '" + node.name + "'",
                           node.nameLocation,
                           "Did you forget to declare '" + node.name + "', as in 'int " +
                               node.name + ";'?",
                           static_cast<int>(node.name.size()));
        node.type = Type::Error;
        return;
    }

    node.symbolId = symbol->id;
    node.type = symbol->type;

    if (!isAssignable(valueType, symbol->type) && valueType != Type::Unknown) {
        std::string hint;
        if (valueType == Type::Float && symbol->type == Type::Int) {
            hint = "Assigning float to int would silently lose the fractional part, so EduLang "
                   "rejects it.";
        } else {
            hint = std::string("'") + node.name + "' is declared " + type_name(symbol->type) +
                   " on line " + std::to_string(symbol->declaredAt.line) + ".";
        }
        diagnostics_.error(ErrorKind::Semantic,
                           std::string("Cannot assign ") + type_name(valueType) + " to " +
                               type_name(symbol->type) + " variable '" + node.name + "'",
                           node.location, std::move(hint));
    }

    // Flow-insensitive: walking past any assignment marks the variable
    // initialized from here on. See the note in semantic.hpp.
    symbol->initialized = true;
}

void SemanticAnalyzer::visit(BinaryOp& node) {
    const Type left = typeOf(node.left.get());
    const Type right = typeOf(node.right.get());

    // Poison propagation: an operand that already failed produces no new error.
    if (left == Type::Error || right == Type::Error) {
        node.type = (node.isComparison() || node.isLogical()) ? Type::Bool : Type::Error;
        return;
    }

    switch (node.op) {
        // --- logical: bool && bool -> bool ----------------------------------
        case TokenType::AndAnd:
        case TokenType::OrOr: {
            if (left != Type::Bool || right != Type::Bool) {
                reportBadOperands(node.op, left, right, node.location);
            }
            node.type = Type::Bool;
            break;
        }

        // --- ordering: arithmetic vs arithmetic -> bool ----------------------
        case TokenType::Less:
        case TokenType::LessEqual:
        case TokenType::Greater:
        case TokenType::GreaterEqual: {
            if (!isArithmetic(left) || !isArithmetic(right)) {
                reportBadOperands(node.op, left, right, node.location);
            }
            node.type = Type::Bool;
            break;
        }

        // --- equality: same-kind operands -> bool ----------------------------
        case TokenType::Equal:
        case TokenType::NotEqual: {
            const bool bothArithmetic = isArithmetic(left) && isArithmetic(right);
            const bool bothChar = left == Type::Char && right == Type::Char;
            const bool bothBool = left == Type::Bool && right == Type::Bool;
            if (!bothArithmetic && !bothChar && !bothBool) {
                reportBadOperands(node.op, left, right, node.location);
            }
            node.type = Type::Bool;
            break;
        }

        // --- modulo: int % int -> int ----------------------------------------
        case TokenType::Percent: {
            if (left != Type::Int || right != Type::Int) {
                reportBadOperands(node.op, left, right, node.location);
                node.type = Type::Error;
                break;
            }
            if (isLiteralZero(node.right.get())) {
                diagnostics_.error(ErrorKind::Semantic, "Modulo by zero", node.right->location,
                                   "The right operand of '%' must not be zero.");
            }
            node.type = Type::Int;
            break;
        }

        // --- arithmetic -------------------------------------------------------
        case TokenType::Plus:
        case TokenType::Minus:
        case TokenType::Star:
        case TokenType::Slash: {
            if (!isArithmetic(left) || !isArithmetic(right)) {
                reportBadOperands(node.op, left, right, node.location);
                node.type = Type::Error;
                break;
            }
            if (node.op == TokenType::Slash && isLiteralZero(node.right.get())) {
                // Only a *literal* zero is caught here. A zero that constant
                // propagation produces later is caught by the optimizer, which
                // refuses to fold it -- see optimizer.cpp.
                diagnostics_.error(ErrorKind::Semantic, "Division by zero", node.right->location,
                                   "The right operand of '/' must not be zero.");
            }
            node.type = arithmeticResult(left, right);
            break;
        }

        default:
            node.type = Type::Error;
            break;
    }
}

void SemanticAnalyzer::visit(UnaryOp& node) {
    const Type operand = typeOf(node.operand.get());
    if (operand == Type::Error) {
        node.type = (node.op == TokenType::Bang) ? Type::Bool : Type::Error;
        return;
    }

    if (node.op == TokenType::Minus) {
        if (!isArithmetic(operand)) {
            diagnostics_.error(ErrorKind::Semantic,
                               std::string("Operator '-' cannot be applied to ") +
                                   type_name(operand),
                               node.location, "Unary '-' needs an int or float operand.");
            node.type = Type::Error;
            return;
        }
        node.type = operand;
        return;
    }

    // '!' requires bool
    if (operand != Type::Bool) {
        diagnostics_.error(ErrorKind::Semantic,
                           std::string("Operator '!' cannot be applied to ") + type_name(operand),
                           node.location,
                           "'!' needs a bool operand. Compare first, as in '!(x > 0)'.");
    }
    node.type = Type::Bool;
}

void SemanticAnalyzer::visit(Identifier& node) {
    Symbol* symbol = symbols_.lookup(node.name);
    if (symbol == nullptr) {
        diagnostics_.error(ErrorKind::Semantic, "Undeclared variable '" + node.name + "'",
                           node.location,
                           "Did you forget to declare '" + node.name + "', as in 'int " +
                               node.name + ";'?",
                           static_cast<int>(node.name.size()));
        node.type = Type::Error;
        node.symbolId = -1;
        return;
    }

    node.symbolId = symbol->id;
    node.type = symbol->type;
    ++symbol->useCount;

    if (!symbol->initialized && warnedUninitialized_.insert(symbol->id).second) {
        diagnostics_.warning(ErrorKind::Semantic,
                             "Variable '" + node.name + "' may be used before it is initialized",
                             node.location,
                             "Give '" + node.name + "' a value first, as in '" + node.name +
                                 " = 0;'.",
                             static_cast<int>(node.name.size()));
    }
}

void SemanticAnalyzer::visit(Literal& node) {
    switch (node.literalType) {
        case TokenType::IntLiteral:
            node.type = Type::Int;
            break;
        case TokenType::FloatLiteral:
            node.type = Type::Float;
            break;
        case TokenType::CharLiteral:
            node.type = Type::Char;
            break;
        case TokenType::BoolLiteral:
            node.type = Type::Bool;
            break;
        default:
            node.type = Type::Error;
            break;
    }
}

SymbolTable analyze(Program& program, Diagnostics& diagnostics) {
    SemanticAnalyzer analyzer(diagnostics);
    analyzer.analyze(program);
    return analyzer.symbolTable();
}

}  // namespace educ

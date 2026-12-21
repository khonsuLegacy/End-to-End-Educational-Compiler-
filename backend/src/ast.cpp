#include "compiler/ast.hpp"

#include <sstream>

namespace educ {

const char* node_kind_name(NodeKind kind) {
    switch (kind) {
        case NodeKind::Program:    return "Program";
        case NodeKind::Block:      return "Block";
        case NodeKind::VarDecl:    return "VarDecl";
        case NodeKind::ExprStmt:   return "ExprStmt";
        case NodeKind::If:         return "If";
        case NodeKind::While:      return "While";
        case NodeKind::For:        return "For";
        case NodeKind::Print:      return "Print";
        case NodeKind::Assign:     return "Assign";
        case NodeKind::BinaryOp:   return "BinaryOp";
        case NodeKind::UnaryOp:    return "UnaryOp";
        case NodeKind::Identifier: return "Identifier";
        case NodeKind::Literal:    return "Literal";
    }
    return "Unknown";
}

namespace {

// The operator spelling, without the surrounding quotes that
// describe_token_type adds.
std::string operator_text(TokenType op) {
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
        case TokenType::Assign:       return "=";
        default:                      return token_type_name(op);
    }
}

void dump(const Node& node, int indent, std::ostringstream& out);

void dumpChild(const Node* node, int indent, std::ostringstream& out) {
    if (node != nullptr) {
        dump(*node, indent, out);
    }
}

void dumpLabelled(const char* label, const Node* node, int indent, std::ostringstream& out) {
    if (node == nullptr) {
        return;
    }
    out << std::string(static_cast<std::size_t>(indent) * 2, ' ') << label << ":\n";
    dump(*node, indent + 1, out);
}

void dump(const Node& node, int indent, std::ostringstream& out) {
    const std::string pad(static_cast<std::size_t>(indent) * 2, ' ');
    out << pad << node_kind_name(node.kind);

    const std::string label = node_label(node);
    if (label != node_kind_name(node.kind)) {
        out << " " << label;
    }

    // Expressions print their resolved type once semantic analysis has run.
    if (const auto* expr = dynamic_cast<const Expr*>(&node)) {
        if (expr->type != Type::Unknown) {
            out << " : " << type_name(expr->type);
        }
    }
    out << "  @" << node.location.line << ":" << node.location.column << "\n";

    switch (node.kind) {
        case NodeKind::Program: {
            const auto& n = static_cast<const Program&>(node);
            for (const auto& s : n.statements) {
                dumpChild(s.get(), indent + 1, out);
            }
            break;
        }
        case NodeKind::Block: {
            const auto& n = static_cast<const Block&>(node);
            for (const auto& s : n.statements) {
                dumpChild(s.get(), indent + 1, out);
            }
            break;
        }
        case NodeKind::VarDecl: {
            const auto& n = static_cast<const VarDecl&>(node);
            for (const auto& d : n.declarators) {
                out << std::string(static_cast<std::size_t>(indent + 1) * 2, ' ') << "Declarator "
                    << d.name << "  @" << d.location.line << ":" << d.location.column << "\n";
                dumpChild(d.init.get(), indent + 2, out);
            }
            break;
        }
        case NodeKind::ExprStmt:
            dumpChild(static_cast<const ExprStmt&>(node).expression.get(), indent + 1, out);
            break;
        case NodeKind::If: {
            const auto& n = static_cast<const IfStmt&>(node);
            dumpLabelled("cond", n.condition.get(), indent + 1, out);
            dumpLabelled("then", n.thenBranch.get(), indent + 1, out);
            dumpLabelled("else", n.elseBranch.get(), indent + 1, out);
            break;
        }
        case NodeKind::While: {
            const auto& n = static_cast<const WhileStmt&>(node);
            dumpLabelled("cond", n.condition.get(), indent + 1, out);
            dumpLabelled("body", n.body.get(), indent + 1, out);
            break;
        }
        case NodeKind::For: {
            const auto& n = static_cast<const ForStmt&>(node);
            dumpLabelled("init", n.init.get(), indent + 1, out);
            dumpLabelled("cond", n.condition.get(), indent + 1, out);
            dumpLabelled("update", n.update.get(), indent + 1, out);
            dumpLabelled("body", n.body.get(), indent + 1, out);
            break;
        }
        case NodeKind::Print:
            dumpChild(static_cast<const PrintStmt&>(node).value.get(), indent + 1, out);
            break;
        case NodeKind::Assign:
            dumpChild(static_cast<const Assign&>(node).value.get(), indent + 1, out);
            break;
        case NodeKind::BinaryOp: {
            const auto& n = static_cast<const BinaryOp&>(node);
            dumpChild(n.left.get(), indent + 1, out);
            dumpChild(n.right.get(), indent + 1, out);
            break;
        }
        case NodeKind::UnaryOp:
            dumpChild(static_cast<const UnaryOp&>(node).operand.get(), indent + 1, out);
            break;
        case NodeKind::Identifier:
        case NodeKind::Literal:
            break;
    }
}

}  // namespace

std::string node_label(const Node& node) {
    switch (node.kind) {
        case NodeKind::BinaryOp:
            return operator_text(static_cast<const BinaryOp&>(node).op);
        case NodeKind::UnaryOp:
            return operator_text(static_cast<const UnaryOp&>(node).op);
        case NodeKind::Identifier:
            return static_cast<const Identifier&>(node).name;
        case NodeKind::Literal:
            return static_cast<const Literal&>(node).lexeme;
        case NodeKind::Assign:
            return static_cast<const Assign&>(node).name + " =";
        case NodeKind::VarDecl: {
            const auto& n = static_cast<const VarDecl&>(node);
            std::string s = n.typeLexeme;
            for (std::size_t i = 0; i < n.declarators.size(); ++i) {
                s += (i == 0 ? " " : ", ");
                s += n.declarators[i].name;
            }
            return s;
        }
        default:
            return node_kind_name(node.kind);
    }
}

std::string ast_to_text(const Node& node) {
    std::ostringstream out;
    dump(node, 0, out);
    return out.str();
}

}  // namespace educ

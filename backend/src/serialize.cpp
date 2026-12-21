#include "compiler/serialize.hpp"

#include <utility>

namespace educ {

// -----------------------------------------------------------------------------
//  Diagnostics
// -----------------------------------------------------------------------------

json to_json(const SourceLocation& location) {
    return json{{"line", location.line}, {"column", location.column}};
}

json to_json(const CompileError& diagnostic) {
    return json{
        {"kind", to_string(diagnostic.kind)},
        {"severity", to_string(diagnostic.severity)},
        {"message", diagnostic.message},
        {"line", diagnostic.location.line},
        {"column", diagnostic.location.column},
        {"length", diagnostic.length},
        {"hint", diagnostic.hint},
    };
}

json to_json(const Diagnostics& diagnostics) {
    json array = json::array();
    for (const auto& d : diagnostics.all()) {
        array.push_back(to_json(d));
    }
    return array;
}

// -----------------------------------------------------------------------------
//  Tokens
// -----------------------------------------------------------------------------

json to_json(const Token& token) {
    return json{
        {"type", token_type_name(token.type)},
        {"category", category_label(category_of(token.type))},
        {"lexeme", token.lexeme},
        {"line", token.line},
        {"column", token.column},
        {"length", token.length()},
    };
}

json to_json(const TokenList& tokens) {
    json array = json::array();
    int index = 0;
    for (const auto& t : tokens) {
        json entry = to_json(t);
        entry["index"] = index++;
        array.push_back(std::move(entry));
    }
    return array;
}

// -----------------------------------------------------------------------------
//  AST
// -----------------------------------------------------------------------------

namespace {

void appendChild(json& children, const Node* node, const char* role) {
    if (node != nullptr) {
        children.push_back(ast_to_json(*node, role));
    }
}

}  // namespace

json ast_to_json(const Node& node, const std::string& role) {
    json out{
        {"id", node.id},
        {"kind", node_kind_name(node.kind)},
        {"label", node_label(node)},
        {"line", node.location.line},
        {"column", node.location.column},
    };
    if (!role.empty()) {
        out["role"] = role;
    }

    // Expressions carry the type the semantic analyzer resolved for them. The
    // field is omitted when analysis never ran, so the GUI can tell "int" from
    // "not analyzed yet".
    if (const auto* expr = dynamic_cast<const Expr*>(&node)) {
        if (expr->type != Type::Unknown) {
            out["type"] = type_name(expr->type);
        }
    }

    json children = json::array();
    switch (node.kind) {
        case NodeKind::Program: {
            const auto& n = static_cast<const Program&>(node);
            out["scopeId"] = n.scopeId;
            for (const auto& s : n.statements) {
                appendChild(children, s.get(), "");
            }
            break;
        }
        case NodeKind::Block: {
            const auto& n = static_cast<const Block&>(node);
            out["scopeId"] = n.scopeId;
            for (const auto& s : n.statements) {
                appendChild(children, s.get(), "");
            }
            break;
        }
        case NodeKind::VarDecl: {
            const auto& n = static_cast<const VarDecl&>(node);
            out["declaredType"] = type_name(n.declaredType);
            // Declarators are not Nodes, so they are rendered as synthetic
            // children -- the GUI shows one branch per declared name.
            for (const auto& d : n.declarators) {
                json child{
                    {"id", -d.symbolId - 1000},  // a stable id outside the node-id range
                    {"kind", "Declarator"},
                    {"label", d.name},
                    {"line", d.location.line},
                    {"column", d.location.column},
                    {"symbolId", d.symbolId},
                    {"type", type_name(n.declaredType)},
                };
                json grandchildren = json::array();
                appendChild(grandchildren, d.init.get(), "init");
                child["children"] = std::move(grandchildren);
                children.push_back(std::move(child));
            }
            break;
        }
        case NodeKind::ExprStmt:
            appendChild(children, static_cast<const ExprStmt&>(node).expression.get(), "");
            break;
        case NodeKind::If: {
            const auto& n = static_cast<const IfStmt&>(node);
            appendChild(children, n.condition.get(), "condition");
            appendChild(children, n.thenBranch.get(), "then");
            appendChild(children, n.elseBranch.get(), "else");
            break;
        }
        case NodeKind::While: {
            const auto& n = static_cast<const WhileStmt&>(node);
            appendChild(children, n.condition.get(), "condition");
            appendChild(children, n.body.get(), "body");
            break;
        }
        case NodeKind::For: {
            const auto& n = static_cast<const ForStmt&>(node);
            out["scopeId"] = n.scopeId;
            appendChild(children, n.init.get(), "init");
            appendChild(children, n.condition.get(), "condition");
            appendChild(children, n.update.get(), "update");
            appendChild(children, n.body.get(), "body");
            break;
        }
        case NodeKind::Print:
            appendChild(children, static_cast<const PrintStmt&>(node).value.get(), "");
            break;
        case NodeKind::Assign: {
            const auto& n = static_cast<const Assign&>(node);
            out["name"] = n.name;
            out["symbolId"] = n.symbolId;
            appendChild(children, n.value.get(), "value");
            break;
        }
        case NodeKind::BinaryOp: {
            const auto& n = static_cast<const BinaryOp&>(node);
            out["operator"] = node_label(node);
            appendChild(children, n.left.get(), "left");
            appendChild(children, n.right.get(), "right");
            break;
        }
        case NodeKind::UnaryOp: {
            const auto& n = static_cast<const UnaryOp&>(node);
            out["operator"] = node_label(node);
            appendChild(children, n.operand.get(), "operand");
            break;
        }
        case NodeKind::Identifier: {
            const auto& n = static_cast<const Identifier&>(node);
            out["name"] = n.name;
            out["symbolId"] = n.symbolId;
            break;
        }
        case NodeKind::Literal: {
            const auto& n = static_cast<const Literal&>(node);
            out["lexeme"] = n.lexeme;
            break;
        }
    }
    out["children"] = std::move(children);
    return out;
}

// -----------------------------------------------------------------------------
//  Symbol table
// -----------------------------------------------------------------------------

json to_json(const Symbol& symbol) {
    return json{
        {"id", symbol.id},
        {"name", symbol.name},
        {"irName", symbol.irName},
        {"type", type_name(symbol.type)},
        {"scopeId", symbol.scopeId},
        {"scopeLevel", symbol.scopeLevel},
        {"line", symbol.declaredAt.line},
        {"column", symbol.declaredAt.column},
        {"initialized", symbol.initialized},
        {"offset", symbol.offset},
        {"size", symbol.size},
        {"useCount", symbol.useCount},
        {"shadowed", symbol.irName != symbol.name},
    };
}

json to_json(const Scope& scope) {
    return json{
        {"id", scope.id},
        {"level", scope.level},
        {"parentId", scope.parentId},
        {"line", scope.openedAt.line},
        {"column", scope.openedAt.column},
        {"description", scope.description},
    };
}

json to_json(const SymbolTable& table) {
    json symbols = json::array();
    for (const auto& s : table.symbols()) {
        symbols.push_back(to_json(s));
    }
    json scopes = json::array();
    for (const auto& s : table.scopes()) {
        scopes.push_back(to_json(s));
    }
    return json{
        {"symbols", std::move(symbols)},
        {"scopes", std::move(scopes)},
        {"totalBytes", table.totalSize()},
    };
}

// -----------------------------------------------------------------------------
//  Intermediate code
// -----------------------------------------------------------------------------

namespace {

const char* addr_kind_name(Addr::Kind kind) {
    switch (kind) {
        case Addr::Kind::Empty:      return "empty";
        case Addr::Kind::Temp:       return "temp";
        case Addr::Kind::Var:        return "var";
        case Addr::Kind::ConstInt:   return "int";
        case Addr::Kind::ConstFloat: return "float";
        case Addr::Kind::ConstChar:  return "char";
        case Addr::Kind::ConstBool:  return "bool";
        case Addr::Kind::Label:      return "label";
    }
    return "empty";
}

}  // namespace

json to_json(const Addr& address) {
    if (address.empty()) {
        return nullptr;
    }
    json out{{"kind", addr_kind_name(address.kind)}, {"text", address.text()}};
    if (!address.name.empty()) {
        out["name"] = address.name;
    }
    if (address.type != Type::Unknown) {
        out["type"] = type_name(address.type);
    }
    if (address.symbolId >= 0) {
        out["symbolId"] = address.symbolId;
    }
    return out;
}

json to_json(const Instruction& instruction) {
    return json{
        {"index", instruction.index},
        {"op", tac_op_name(instruction.op)},
        {"symbol", tac_op_symbol(instruction.op)},
        {"text", instruction.text()},
        {"result", to_json(instruction.result)},
        {"arg1", to_json(instruction.arg1)},
        {"arg2", to_json(instruction.arg2)},
        {"type", type_name(instruction.type)},
        {"line", instruction.location.line},
        {"column", instruction.location.column},
    };
}

json to_json(const InstructionList& instructions) {
    json array = json::array();
    for (const auto& in : instructions) {
        array.push_back(to_json(in));
    }
    return array;
}

json to_json(const Quadruple& quadruple) {
    return json{
        {"index", quadruple.index}, {"op", quadruple.op},         {"arg1", quadruple.arg1},
        {"arg2", quadruple.arg2},   {"result", quadruple.result},
    };
}

json to_json(const Triple& triple) {
    return json{
        {"index", triple.index},
        {"op", triple.op},
        {"arg1", triple.arg1},
        {"arg2", triple.arg2},
    };
}

json to_json(const ControlFlowGraph& cfg, const InstructionList& instructions) {
    const std::vector<bool> reachable = cfg.reachableBlocks();
    json blocks = json::array();
    for (const auto& b : cfg.blocks) {
        json lines = json::array();
        for (int i = b.first; i <= b.last; ++i) {
            if (i >= 0 && static_cast<std::size_t>(i) < instructions.size()) {
                lines.push_back(json{
                    {"index", i},
                    {"text", instructions[static_cast<std::size_t>(i)].text()},
                });
            }
        }
        blocks.push_back(json{
            {"id", b.id},
            {"label", b.label},
            {"first", b.first},
            {"last", b.last},
            {"successors", b.successors},
            {"predecessors", b.predecessors},
            {"reachable", reachable.empty() ? true : reachable[static_cast<std::size_t>(b.id)]},
            {"instructions", std::move(lines)},
        });
    }
    return json{{"blocks", std::move(blocks)}};
}

// -----------------------------------------------------------------------------
//  Optimizer
// -----------------------------------------------------------------------------

json to_json(const OptimizationChange& change) {
    return json{
        {"pass", change.pass},
        {"passDisplay", change.passDisplay},
        {"iteration", change.iteration},
        {"index", change.index},
        {"before", change.before},
        {"after", change.after},
        {"explanation", change.explanation},
        {"removed", change.removed},
    };
}

json to_json(const OptimizationStats& stats) {
    json perPass = json::object();
    for (const auto& entry : stats.changesPerPass) {
        perPass[entry.first] = entry.second;
    }
    return json{
        {"instructionsBefore", stats.instructionsBefore},
        {"instructionsAfter", stats.instructionsAfter},
        {"reductionPercent", stats.reductionPercent},
        {"iterations", stats.iterations},
        {"iterationLimitReached", stats.iterationLimitReached},
        {"changesPerPass", std::move(perPass)},
    };
}

// -----------------------------------------------------------------------------
//  Target code
// -----------------------------------------------------------------------------

json to_json(const TargetInstruction& instruction) {
    return json{
        {"opcode", target_op_name(instruction.op)},
        {"text", instruction.text()},
        {"textWithComment", instruction.textWithComment()},
        {"dst", instruction.dst.text()},
        {"src", instruction.src.text()},
        {"comment", instruction.comment},
        {"tacIndex", instruction.tacIndex},
        {"isLabel", instruction.op == TargetOp::Label},
    };
}

json to_json(const CodegenResult& codegen) {
    json array = json::array();
    int index = 0;
    for (const auto& in : codegen.instructions) {
        json entry = to_json(in);
        entry["index"] = index++;
        array.push_back(std::move(entry));
    }
    return json{
        {"instructions", std::move(array)},
        {"registersUsed", codegen.registersUsed},
        {"spillCount", codegen.spillCount},
        {"loadCount", codegen.loadCount},
        {"storeCount", codegen.storeCount},
        {"notes", codegen.notes},
        {"text", target_to_text(codegen.instructions, true)},
    };
}

// -----------------------------------------------------------------------------
//  Execution and timings
// -----------------------------------------------------------------------------

json to_json(const ExecutionResult& execution) {
    json variables = json::array();
    for (const auto& v : execution.variables) {
        variables.push_back(json{{"name", v.name}, {"type", v.type}, {"value", v.value}});
    }
    return json{
        {"ok", execution.ok},
        {"error", execution.error},
        {"output", execution.output},
        {"variables", std::move(variables)},
        {"steps", execution.steps},
        {"stepLimitExceeded", execution.stepLimitExceeded},
    };
}

json to_json(const PhaseTiming& timing) {
    return json{
        {"phase", timing.phase},
        {"milliseconds", timing.milliseconds},
        {"ran", timing.ran},
        {"ok", timing.ok},
    };
}

// -----------------------------------------------------------------------------
//  The whole result
// -----------------------------------------------------------------------------

json to_json(const CompileResult& result) {
    json out;
    out["success"] = result.success;
    out["stageReached"] = to_string(result.stageReached);
    out["diagnostics"] = to_json(result.diagnostics);

    json counts{
        {"errors", result.diagnostics.countErrors()},
        {"warnings", result.diagnostics.countWarnings()},
    };
    out["diagnosticCounts"] = std::move(counts);

    out["tokens"] = to_json(result.tokens);
    out["ast"] = result.ast ? ast_to_json(*result.ast) : json(nullptr);
    out["symbolTable"] = to_json(result.symbols);

    out["tac"] = to_json(result.tac);
    out["tacText"] = instructions_to_text(result.tac);

    json quads = json::array();
    for (const auto& q : result.quadruples) {
        quads.push_back(to_json(q));
    }
    out["quadruples"] = std::move(quads);

    json triples = json::array();
    for (const auto& t : result.triples) {
        triples.push_back(to_json(t));
    }
    out["triples"] = std::move(triples);

    out["cfg"] = to_json(result.cfg, result.tac);

    out["optimizedTac"] = to_json(result.optimizedTac);
    out["optimizedTacText"] = instructions_to_text(result.optimizedTac);
    out["optimizedCfg"] = to_json(result.optimizedCfg, result.optimizedTac);

    json log = json::array();
    for (const auto& c : result.optimizationLog) {
        log.push_back(to_json(c));
    }
    out["optimizationLog"] = std::move(log);
    out["optimizationStats"] = to_json(result.optimizationStats);
    out["appliedPasses"] = result.appliedPasses;

    out["targetCode"] = to_json(result.target);

    out["executed"] = result.executed;
    if (result.executed) {
        out["execution"] = to_json(result.execution);
        out["tacExecution"] = to_json(result.tacExecution);
        out["executionsAgree"] = result.executionsAgree;
    }

    json timings = json::array();
    for (const auto& t : result.timings) {
        timings.push_back(to_json(t));
    }
    out["timings"] = std::move(timings);

    double total = 0.0;
    for (const auto& t : result.timings) {
        total += t.milliseconds;
    }
    out["totalMilliseconds"] = total;

    return out;
}

// -----------------------------------------------------------------------------
//  Examples and options
// -----------------------------------------------------------------------------

json to_json(const Example& example) {
    return json{
        {"id", example.id},
        {"title", example.title},
        {"description", example.description},
        {"source", example.source},
    };
}

json examples_to_json() {
    json array = json::array();
    for (const auto& e : builtin_examples()) {
        array.push_back(to_json(e));
    }
    return array;
}

CompileOptions options_from_json(const json& value) {
    CompileOptions options;
    if (!value.is_object()) {
        return options;
    }

    if (value.contains("optimize") && value["optimize"].is_boolean()) {
        options.optimize = value["optimize"].get<bool>();
    }
    if (value.contains("runProgram") && value["runProgram"].is_boolean()) {
        options.runProgram = value["runProgram"].get<bool>();
    }
    if (value.contains("registers") && value["registers"].is_number_integer()) {
        const int registers = value["registers"].get<int>();
        options.registers = (registers < 1) ? 1 : (registers > 16 ? 16 : registers);
    }
    if (value.contains("fuseComparisons") && value["fuseComparisons"].is_boolean()) {
        options.fuseComparisons = value["fuseComparisons"].get<bool>();
    }

    // An explicit `passes` list means "only these passes", so everything is
    // switched off first and then re-enabled by name.
    if (value.contains("passes") && value["passes"].is_array()) {
        options.optimizationOptions.disableAll();
        for (const auto& entry : value["passes"]) {
            if (!entry.is_string()) {
                continue;
            }
            PassKind kind{};
            if (pass_kind_from_name(entry.get<std::string>(), kind)) {
                options.optimizationOptions.setEnabled(kind, true);
            }
        }
    }
    return options;
}

}  // namespace educ

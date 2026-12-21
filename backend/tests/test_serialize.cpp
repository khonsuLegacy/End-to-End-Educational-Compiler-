// Tests for the JSON layer: the shapes documented in docs/api.md are what the
// frontend is written against, so a change here is a breaking change there.
#include <gtest/gtest.h>

#include <string>

#include "compiler/examples.hpp"
#include "compiler/pipeline.hpp"
#include "compiler/serialize.hpp"
#include "test_support.hpp"

using namespace educ;
using namespace educ::test;

namespace {

json compileToJson(const std::string& source, bool run = false) {
    CompileOptions options;
    options.runProgram = run;
    const CompileResult result = compile(source, options);
    return to_json(result);
}

}  // namespace

// =============================================================================
//  Top-level shape
// =============================================================================

TEST(Serialize, CompileResultHasEveryDocumentedField) {
    const json j = compileToJson("int a; int b = 1; int c = 2; int d = 3; a = b + c * d;", true);

    for (const char* key : {"success", "stageReached", "diagnostics", "diagnosticCounts",
                            "tokens", "ast", "symbolTable", "tac", "tacText", "quadruples",
                            "triples", "cfg", "optimizedTac", "optimizedTacText", "optimizedCfg",
                            "optimizationLog", "optimizationStats", "appliedPasses", "targetCode",
                            "executed", "timings", "totalMilliseconds"}) {
        EXPECT_TRUE(j.contains(key)) << "missing field: " << key;
    }
    EXPECT_TRUE(j["success"].get<bool>());
    EXPECT_EQ(j["stageReached"].get<std::string>(), "complete");
}

TEST(Serialize, RoundTripsThroughAStringWithoutLoss) {
    const json j = compileToJson("int a = 1; print(a);", true);
    const std::string text = j.dump();
    const json reparsed = json::parse(text);
    EXPECT_EQ(j, reparsed);
}

// =============================================================================
//  Tokens
// =============================================================================

TEST(Serialize, Tokens) {
    const json j = compileToJson("int a = 1;");
    ASSERT_TRUE(j["tokens"].is_array());
    ASSERT_GE(j["tokens"].size(), 5u);

    const json& first = j["tokens"][0];
    EXPECT_EQ(first["type"].get<std::string>(), "KwInt");
    EXPECT_EQ(first["category"].get<std::string>(), "KEYWORD");
    EXPECT_EQ(first["lexeme"].get<std::string>(), "int");
    EXPECT_EQ(first["line"].get<int>(), 1);
    EXPECT_EQ(first["column"].get<int>(), 1);
    EXPECT_EQ(first["index"].get<int>(), 0);
    EXPECT_EQ(first["length"].get<int>(), 3);
}

// =============================================================================
//  AST
// =============================================================================

TEST(Serialize, AstIsARenderableTree) {
    const json j = compileToJson("int a; a = 1 + 2;");
    const json& ast = j["ast"];
    ASSERT_TRUE(ast.is_object());
    EXPECT_EQ(ast["kind"].get<std::string>(), "Program");
    ASSERT_TRUE(ast["children"].is_array());
    EXPECT_FALSE(ast["children"].empty());

    for (const auto& child : ast["children"]) {
        EXPECT_TRUE(child.contains("id"));
        EXPECT_TRUE(child.contains("kind"));
        EXPECT_TRUE(child.contains("label"));
        EXPECT_TRUE(child.contains("line"));
        EXPECT_TRUE(child.contains("column"));
        EXPECT_TRUE(child.contains("children"));
    }
}

TEST(Serialize, AstNodesCarryResolvedTypes) {
    const json j = compileToJson("int i = 1; float f = 2.0; float r = i + f;");
    // Walk to find a BinaryOp and check it was annotated.
    bool foundTypedBinary = false;
    std::vector<const json*> stack{&j["ast"]};
    while (!stack.empty()) {
        const json* node = stack.back();
        stack.pop_back();
        if ((*node).value("kind", "") == "BinaryOp") {
            EXPECT_TRUE(node->contains("type"));
            EXPECT_EQ((*node)["type"].get<std::string>(), "float");
            foundTypedBinary = true;
        }
        if (node->contains("children")) {
            for (const auto& child : (*node)["children"]) {
                stack.push_back(&child);
            }
        }
    }
    EXPECT_TRUE(foundTypedBinary);
}

TEST(Serialize, AstChildrenCarryRolesForBranchingNodes) {
    const json j = compileToJson("bool c = true; if (c) print(1); else print(2);");
    bool foundIf = false;
    std::vector<const json*> stack{&j["ast"]};
    while (!stack.empty()) {
        const json* node = stack.back();
        stack.pop_back();
        if ((*node).value("kind", "") == "If") {
            foundIf = true;
            std::vector<std::string> roles;
            for (const auto& child : (*node)["children"]) {
                roles.push_back(child.value("role", ""));
            }
            EXPECT_EQ(roles, (std::vector<std::string>{"condition", "then", "else"}));
        }
        if (node->contains("children")) {
            for (const auto& child : (*node)["children"]) {
                stack.push_back(&child);
            }
        }
    }
    EXPECT_TRUE(foundIf);
}

TEST(Serialize, AstIsNullWhenLexingFailed) {
    const json j = compileToJson("int a = @;");
    EXPECT_TRUE(j["ast"].is_null());
    EXPECT_FALSE(j["tokens"].empty()) << "tokens are still returned";
}

// =============================================================================
//  Symbol table
// =============================================================================

TEST(Serialize, SymbolTableIncludesClosedScopes) {
    const json j = compileToJson("int outer = 1; { int inner = 2; print(inner); } print(outer);");
    const json& table = j["symbolTable"];
    ASSERT_TRUE(table["symbols"].is_array());
    EXPECT_GE(table["symbols"].size(), 2u);
    EXPECT_GE(table["scopes"].size(), 2u);

    bool foundInner = false;
    for (const auto& s : table["symbols"]) {
        for (const char* key : {"id", "name", "irName", "type", "scopeId", "scopeLevel", "line",
                                "column", "initialized", "offset", "size", "useCount",
                                "shadowed"}) {
            EXPECT_TRUE(s.contains(key)) << "symbol missing " << key;
        }
        if (s["name"].get<std::string>() == "inner") {
            foundInner = true;
            EXPECT_EQ(s["scopeLevel"].get<int>(), 1);
        }
    }
    EXPECT_TRUE(foundInner);
}

TEST(Serialize, ShadowedSymbolsAreFlagged) {
    const json j = compileToJson("int x = 1; { int x = 2; print(x); }");
    int shadowed = 0;
    for (const auto& s : j["symbolTable"]["symbols"]) {
        if (s["shadowed"].get<bool>()) {
            ++shadowed;
            EXPECT_NE(s["irName"].get<std::string>(), s["name"].get<std::string>());
        }
    }
    EXPECT_EQ(shadowed, 1);
}

// =============================================================================
//  IR views
// =============================================================================

TEST(Serialize, TacQuadruplesAndTriplesAgree) {
    const json j = compileToJson("int a; int b = 1; int c = 2; int d = 3; a = b + c * d;");
    EXPECT_EQ(j["tac"].size(), j["quadruples"].size());
    EXPECT_EQ(j["tac"].size(), j["triples"].size());
    EXPECT_FALSE(j["tacText"].get<std::string>().empty());

    for (const auto& in : j["tac"]) {
        for (const char* key : {"index", "op", "symbol", "text", "result", "arg1", "arg2", "type",
                                "line", "column"}) {
            EXPECT_TRUE(in.contains(key)) << "instruction missing " << key;
        }
    }
}

TEST(Serialize, TriplesUseIndexReferences) {
    const json j = compileToJson("int a; int b = 1; int c = 2; int d = 3; a = b + c * d;");
    bool sawReference = false;
    for (const auto& t : j["triples"]) {
        if (t["arg1"].get<std::string>().rfind('(', 0) == 0 ||
            t["arg2"].get<std::string>().rfind('(', 0) == 0) {
            sawReference = true;
        }
    }
    EXPECT_TRUE(sawReference);
}

TEST(Serialize, ControlFlowGraph) {
    const json j = compileToJson("int n = 3; while (n > 0) n = n - 1;");
    ASSERT_TRUE(j["cfg"]["blocks"].is_array());
    EXPECT_GE(j["cfg"]["blocks"].size(), 2u);
    for (const auto& b : j["cfg"]["blocks"]) {
        for (const char* key : {"id", "label", "first", "last", "successors", "predecessors",
                                "reachable", "instructions"}) {
            EXPECT_TRUE(b.contains(key)) << "block missing " << key;
        }
    }
}

// =============================================================================
//  Optimizer
// =============================================================================

TEST(Serialize, OptimizationLogAndStats) {
    const json j = compileToJson("int a; a = 2 * 3 + 4 * 5;");
    ASSERT_TRUE(j["optimizationLog"].is_array());
    EXPECT_FALSE(j["optimizationLog"].empty());
    for (const auto& change : j["optimizationLog"]) {
        for (const char* key : {"pass", "passDisplay", "iteration", "index", "before", "after",
                                "explanation", "removed"}) {
            EXPECT_TRUE(change.contains(key)) << "change missing " << key;
        }
        EXPECT_FALSE(change["explanation"].get<std::string>().empty());
    }

    const json& stats = j["optimizationStats"];
    for (const char* key : {"instructionsBefore", "instructionsAfter", "reductionPercent",
                            "iterations", "iterationLimitReached", "changesPerPass"}) {
        EXPECT_TRUE(stats.contains(key)) << "stats missing " << key;
    }
    EXPECT_GT(stats["instructionsBefore"].get<int>(), 0);
}

// =============================================================================
//  Target code and execution
// =============================================================================

TEST(Serialize, TargetCode) {
    const json j = compileToJson("int a; int b; int c; int d; a = b + c * d;");
    const json& target = j["targetCode"];
    for (const char* key : {"instructions", "registersUsed", "spillCount", "loadCount",
                            "storeCount", "notes", "text"}) {
        EXPECT_TRUE(target.contains(key)) << "targetCode missing " << key;
    }
    ASSERT_FALSE(target["instructions"].empty());
    const json& first = target["instructions"][0];
    EXPECT_EQ(first["opcode"].get<std::string>(), "LOAD");
    EXPECT_EQ(first["comment"].get<std::string>(), "t1 = c * d");
    EXPECT_GE(first["tacIndex"].get<int>(), 0);
}

TEST(Serialize, ExecutionIsOnlyPresentWhenRequested) {
    EXPECT_FALSE(compileToJson("print(1);", false).contains("execution"));

    const json j = compileToJson("print(1);", true);
    ASSERT_TRUE(j.contains("execution"));
    const json& execution = j["execution"];
    for (const char* key : {"ok", "error", "output", "variables", "steps", "stepLimitExceeded"}) {
        EXPECT_TRUE(execution.contains(key)) << "execution missing " << key;
    }
    EXPECT_EQ(execution["output"].size(), 1u);
    EXPECT_EQ(execution["output"][0].get<std::string>(), "1");
    EXPECT_TRUE(j["executionsAgree"].get<bool>());
}

// =============================================================================
//  Diagnostics
// =============================================================================

TEST(Serialize, DiagnosticsCarryEverythingTheErrorPanelNeeds) {
    const json j = compileToJson("int a = 1.5;\nprint(ghost);\n");
    ASSERT_FALSE(j["diagnostics"].empty());
    for (const auto& d : j["diagnostics"]) {
        for (const char* key : {"kind", "severity", "message", "line", "column", "length",
                                "hint"}) {
            EXPECT_TRUE(d.contains(key)) << "diagnostic missing " << key;
        }
        EXPECT_GT(d["line"].get<int>(), 0);
        EXPECT_GT(d["column"].get<int>(), 0);
        EXPECT_FALSE(d["message"].get<std::string>().empty());
        EXPECT_FALSE(d["hint"].get<std::string>().empty());
    }
    EXPECT_EQ(j["diagnosticCounts"]["errors"].get<int>(), 2);
}

TEST(Serialize, DiagnosticKindsAreTheDocumentedStrings) {
    {
        const json j = compileToJson("int a = @;");
        EXPECT_EQ(j["diagnostics"][0]["kind"].get<std::string>(), "lexical");
    }
    {
        const json j = compileToJson("int a = 1\nint b = 2;");
        EXPECT_EQ(j["diagnostics"][0]["kind"].get<std::string>(), "syntax");
    }
    {
        const json j = compileToJson("print(ghost);");
        EXPECT_EQ(j["diagnostics"][0]["kind"].get<std::string>(), "semantic");
    }
}

// =============================================================================
//  Examples and options parsing
// =============================================================================

TEST(Serialize, Examples) {
    const json j = examples_to_json();
    ASSERT_TRUE(j.is_array());
    EXPECT_GE(j.size(), 15u);
    for (const auto& e : j) {
        for (const char* key : {"id", "title", "description", "source"}) {
            EXPECT_TRUE(e.contains(key)) << "example missing " << key;
            EXPECT_FALSE(e[key].get<std::string>().empty());
        }
    }
}

TEST(Serialize, OptionsFromJson) {
    {
        const CompileOptions o = options_from_json(json::object());
        EXPECT_TRUE(o.optimize);
        EXPECT_FALSE(o.runProgram);
        EXPECT_EQ(o.registers, 4);
    }
    {
        const CompileOptions o = options_from_json(
            json{{"optimize", false}, {"runProgram", true}, {"registers", 2}});
        EXPECT_FALSE(o.optimize);
        EXPECT_TRUE(o.runProgram);
        EXPECT_EQ(o.registers, 2);
    }
    {
        // An explicit pass list means "only these".
        const CompileOptions o = options_from_json(json{{"passes", {"cse", "folding"}}});
        EXPECT_TRUE(o.optimizationOptions.commonSubexpressionElimination);
        EXPECT_TRUE(o.optimizationOptions.constantFolding);
        EXPECT_FALSE(o.optimizationOptions.deadCodeElimination);
        EXPECT_FALSE(o.optimizationOptions.algebraicSimplification);
    }
    {
        // Nonsense is ignored rather than fatal.
        const CompileOptions o = options_from_json(
            json{{"optimize", "yes"}, {"registers", "lots"}, {"passes", {"nope", 7}}});
        EXPECT_TRUE(o.optimize);
        EXPECT_EQ(o.registers, 4);
    }
    {
        const CompileOptions o = options_from_json(json{{"registers", 999}});
        EXPECT_LE(o.registers, 16) << "an absurd register count is clamped";
    }
    {
        const CompileOptions o = options_from_json(json("not an object"));
        EXPECT_TRUE(o.optimize);
    }
}

TEST(Serialize, EveryExampleSerializesWithoutThrowing) {
    for (const auto& e : builtin_examples()) {
        SCOPED_TRACE(e.id);
        CompileOptions options;
        options.runProgram = e.id.find("error") == std::string::npos;
        const CompileResult result = compile(e.source, options);
        EXPECT_NO_THROW({
            const std::string text = to_json(result).dump();
            EXPECT_FALSE(text.empty());
        });
    }
}

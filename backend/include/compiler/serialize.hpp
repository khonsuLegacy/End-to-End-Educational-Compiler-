// =============================================================================
//  serialize.hpp -- JSON for every compiler structure.
//
//  EDUCATIONAL NOTE
//  ----------------
//  This is the ONLY file in the backend that includes nlohmann/json. Every
//  phase -- lexer, parser, analyzer, optimizer, code generator -- is written
//  against the plain C++ structures and knows nothing about JSON or HTTP.
//
//  That separation is what makes each phase unit-testable on its own, and it is
//  why the test suite can exercise the whole compiler without starting a
//  server. If a phase ever needed to "return JSON", the design would have gone
//  wrong.
//
//  The schemas produced here are documented, with examples, in docs/api.md.
// =============================================================================
#pragma once

#include <nlohmann/json.hpp>
#include <string>

#include "compiler/ast.hpp"
#include "compiler/cfg.hpp"
#include "compiler/codegen.hpp"
#include "compiler/common.hpp"
#include "compiler/examples.hpp"
#include "compiler/optimizer.hpp"
#include "compiler/pipeline.hpp"
#include "compiler/runtime.hpp"
#include "compiler/symbol_table.hpp"
#include "compiler/tac.hpp"
#include "compiler/token.hpp"

namespace educ {

using json = nlohmann::json;

json to_json(const SourceLocation& location);
json to_json(const CompileError& diagnostic);
json to_json(const Diagnostics& diagnostics);

json to_json(const Token& token);
json to_json(const TokenList& tokens);

// A tree the frontend can render directly:
//   { id, kind, label, type, line, column, role, children: [ ... ] }
json ast_to_json(const Node& node, const std::string& role = "");

json to_json(const Symbol& symbol);
json to_json(const Scope& scope);
json to_json(const SymbolTable& table);

json to_json(const Addr& address);
json to_json(const Instruction& instruction);
json to_json(const InstructionList& instructions);
json to_json(const Quadruple& quadruple);
json to_json(const Triple& triple);
json to_json(const ControlFlowGraph& cfg, const InstructionList& instructions);

json to_json(const OptimizationChange& change);
json to_json(const OptimizationStats& stats);

json to_json(const TargetInstruction& instruction);
json to_json(const CodegenResult& codegen);

json to_json(const ExecutionResult& execution);
json to_json(const PhaseTiming& timing);

// The complete /api/compile response.
json to_json(const CompileResult& result);

json to_json(const Example& example);
json examples_to_json();

// Parses an options object from a request body. Unknown fields are ignored;
// malformed values fall back to the defaults rather than failing the request.
CompileOptions options_from_json(const json& value);

}  // namespace educ

// =============================================================================
//  irgen.hpp -- AST  ->  three-address code.
//
//  EDUCATIONAL NOTE
//  ----------------
//  THE SHAPE OF THE TRANSLATION
//  Expression translation is a post-order walk that returns an *address*:
//  generate the operands, then emit one instruction combining them. The
//  returned address is where the value lives.
//
//  LEAVES DO NOT GET TEMPORARIES. This is the single most important rule here.
//  A variable already has an address (its name) and a constant already has one
//  (itself), so neither needs `t = a` first. Without that rule,
//      a = b + c * d
//  would translate to five instructions (t1=c, t2=d, t3=t1*t2, ...) instead of
//  the canonical three:
//      t1 = c * d
//      t2 = b + t1
//      a  = t2
//
//  SHORT-CIRCUIT LOGIC IS REAL CONTROL FLOW
//  `a && b` does not evaluate `b` when `a` is false, so it cannot be a single
//  And instruction -- it has to become branches:
//      <code for a> -> ta
//      ifFalse ta goto Lfalse
//      <code for b> -> tb
//      t = tb
//      goto Lend
//    Lfalse:
//      t = false
//    Lend:
//  Emitting the jumps here, before the optimizer runs, is what keeps constant
//  folding from changing evaluation order later.
//
//  WIDENING CASTS ARE EXPLICIT
//  The semantic analyzer has already annotated every expression with its type,
//  so this pass can see when an int operand feeds a float operation and emit an
//  explicit `t = (float) x`. Making the conversion visible in the IR means the
//  code generator never has to infer it.
// =============================================================================
#pragma once

#include <string>
#include <vector>

#include "compiler/ast.hpp"
#include "compiler/common.hpp"
#include "compiler/symbol_table.hpp"
#include "compiler/tac.hpp"

namespace educ {

class IrGenerator : public Visitor {
public:
    explicit IrGenerator(const SymbolTable& symbols);

    // Translates the program. Requires that semantic analysis has already run
    // and reported no errors.
    InstructionList generate(Program& program);

    // --- Visitor ------------------------------------------------------------
    void visit(Program& node) override;
    void visit(Block& node) override;
    void visit(VarDecl& node) override;
    void visit(ExprStmt& node) override;
    void visit(IfStmt& node) override;
    void visit(WhileStmt& node) override;
    void visit(ForStmt& node) override;
    void visit(PrintStmt& node) override;
    void visit(Assign& node) override;
    void visit(BinaryOp& node) override;
    void visit(UnaryOp& node) override;
    void visit(Identifier& node) override;
    void visit(Literal& node) override;

private:
    // Visits an expression and returns the address holding its value.
    Addr evaluate(Expr* expr);

    Addr newTemp(Type type);
    Addr newLabel();

    void emit(Instruction instruction);
    void emitLabel(const Addr& label, SourceLocation where);

    // Emits `t = (float) value` when `value` is an int feeding a float context.
    Addr coerce(const Addr& value, Type target, SourceLocation where);

    // Generates the jump-based form of && and ||.
    Addr generateShortCircuit(BinaryOp& node);

    const SymbolTable& symbols_;
    InstructionList instructions_;

    Addr value_;        // the result of the expression just visited
    int tempCounter_ = 0;
    int labelCounter_ = 0;
    SourceLocation currentLocation_;
};

// Convenience wrapper.
InstructionList generate_ir(Program& program, const SymbolTable& symbols);

}  // namespace educ

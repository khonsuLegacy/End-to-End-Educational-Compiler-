// =============================================================================
//  tac.hpp -- Three-Address Code: the compiler's intermediate representation.
//
//  EDUCATIONAL NOTE
//  ----------------
//  WHY AN IR AT ALL
//  Optimizing an AST is awkward (it is a tree, and control flow is implicit in
//  its shape) and optimizing assembly is too late (registers and addressing
//  modes are already baked in). Three-address code sits between them: it is
//  linear, control flow is explicit as labels and jumps, and every instruction
//  has at most three operands -- hence the name.
//
//      a = b + c * d      becomes      t1 = c * d
//                                      t2 = b + t1
//                                      a  = t2
//
//  Notice what the translation did: it gave every intermediate result a name
//  (a "temporary"), which is exactly what makes later analysis easy -- each
//  value has a place to live and a single point of definition.
//
//  ONE LIST, THREE VIEWS
//  Textbooks present quadruples and triples as alternative representations.
//  Here they are not alternatives: `Instruction` below is the single canonical
//  form, and quadruples and triples are *derived* from it (see to_quadruples /
//  to_triples). That guarantees the GUI's three tabs can never disagree, which
//  a reimplementation of each would not.
//
//      quadruple:  (op, arg1, arg2, result)     result is named explicitly
//      triple:     (op, arg1, arg2)             the result IS the triple index,
//                                               referenced elsewhere as "(3)"
// =============================================================================
#pragma once

#include <string>
#include <vector>

#include "compiler/common.hpp"

namespace educ {

enum class TacOp {
    // --- three-address arithmetic:  result = arg1 op arg2 -------------------
    Add,
    Sub,
    Mul,
    Div,
    Mod,

    // --- comparisons: result = arg1 op arg2, result is always bool ----------
    Lt,
    Le,
    Gt,
    Ge,
    Eq,
    Ne,

    // --- unary: result = op arg1 -------------------------------------------
    Neg,
    Not,

    // --- data movement ------------------------------------------------------
    Copy,  // result = arg1
    Cast,  // result = (type) arg1   -- only ever int -> float widening

    // --- control flow -------------------------------------------------------
    Label,        // L:
    Goto,         // goto L
    IfGoto,       // if arg1 goto L
    IfFalseGoto,  // ifFalse arg1 goto L

    // --- observable side effect --------------------------------------------
    Print  // print arg1
};

// One shared renderer for floating-point values, used by operand printing, the
// TAC interpreter and the virtual machine. Having exactly one of these is what
// lets the semantic-preservation tests compare interpreter output against VM
// output as plain strings.
std::string format_float(double value);

const char* tac_op_name(TacOp op);     // "Add", "IfFalseGoto"
const char* tac_op_symbol(TacOp op);   // "+", "ifFalse"
bool tac_is_jump(TacOp op);            // Goto / IfGoto / IfFalseGoto
bool tac_is_binary(TacOp op);          // has two operands
bool tac_is_comparison(TacOp op);
bool tac_writes_result(TacOp op);      // defines `result`

// -----------------------------------------------------------------------------
//  Addr -- an operand
// -----------------------------------------------------------------------------
// A three-address operand is one of: a compiler-generated temporary, a source
// variable, a compile-time constant, or a label. Keeping constants *inside* the
// operand (rather than forcing `t1 = 5` first) is what makes constant folding
// and propagation expressible as simple rewrites of the instruction list.
struct Addr {
    enum class Kind { Empty, Temp, Var, ConstInt, ConstFloat, ConstChar, ConstBool, Label };

    Kind kind = Kind::Empty;
    std::string name;  // "t1" / "a" / "L3"
    Type type = Type::Unknown;
    int symbolId = -1;  // for Kind::Var

    long long intValue = 0;
    double floatValue = 0.0;
    char charValue = '\0';
    bool boolValue = false;

    bool empty() const { return kind == Kind::Empty; }
    bool isConstant() const {
        return kind == Kind::ConstInt || kind == Kind::ConstFloat || kind == Kind::ConstChar ||
               kind == Kind::ConstBool;
    }
    bool isTemp() const { return kind == Kind::Temp; }
    bool isVar() const { return kind == Kind::Var; }
    bool isValue() const { return isTemp() || isVar() || isConstant(); }

    // How the operand prints inside an instruction.
    std::string text() const;

    // --- factories ----------------------------------------------------------
    static Addr temp(std::string name, Type type);
    static Addr var(std::string name, Type type, int symbolId);
    static Addr label(std::string name);
    static Addr constInt(long long v);
    static Addr constFloat(double v);
    static Addr constChar(char v);
    static Addr constBool(bool v);

    // Numeric value of a constant operand, widened to double. Only meaningful
    // when isConstant() is true.
    double numeric() const;
};

bool operator==(const Addr& a, const Addr& b);
inline bool operator!=(const Addr& a, const Addr& b) { return !(a == b); }

// -----------------------------------------------------------------------------
//  Instruction
// -----------------------------------------------------------------------------
struct Instruction {
    TacOp op = TacOp::Copy;
    Addr result;
    Addr arg1;
    Addr arg2;

    // The type the operation is carried out in (int vs float arithmetic).
    Type type = Type::Unknown;

    int index = 0;  // position in the canonical list, kept in sync by renumber()
    SourceLocation location;  // which source line produced this -- the GUI maps
                              // a clicked TAC line back to the editor with it

    // Rendered form, e.g. "t2 = b + t1" or "ifFalse t1 goto L2".
    std::string text() const;
};

using InstructionList = std::vector<Instruction>;

// Rewrites the `index` field of every instruction to match its position. Any
// pass that inserts or deletes instructions must call this afterwards.
void renumber(InstructionList& instructions);

std::string instructions_to_text(const InstructionList& instructions);

// -----------------------------------------------------------------------------
//  Derived views
// -----------------------------------------------------------------------------
struct Quadruple {
    int index = 0;
    std::string op;
    std::string arg1;
    std::string arg2;
    std::string result;
};

struct Triple {
    int index = 0;
    std::string op;
    std::string arg1;
    std::string arg2;
};

std::vector<Quadruple> to_quadruples(const InstructionList& instructions);

// Triples have no explicit result column: an instruction refers to an earlier
// instruction's result by that instruction's index, written "(3)". This mapping
// is built from the canonical list, so triples and quadruples describe exactly
// the same program.
std::vector<Triple> to_triples(const InstructionList& instructions);

}  // namespace educ

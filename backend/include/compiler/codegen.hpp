// =============================================================================
//  codegen.hpp -- Three-address code -> target code for the EduMachine.
//
//  EDUCATIONAL NOTE
//  ----------------
//  TAC assumes an unlimited supply of named values. Real hardware has a handful
//  of registers and a lot of memory, so the code generator's job is to decide,
//  for every value, whether it lives in a register and which one -- and to emit
//  LOADs and STOREs wherever that decision changes.
//
//  THE ALLOCATOR (getReg)
//  This is a classic descriptor-based allocator. Two tables are maintained:
//
//      register descriptor : which value does each register currently hold?
//      address descriptor  : where does each value currently live?
//
//  To generate `result = arg1 op arg2` the allocator prefers, in order:
//
//    1. a register that ALREADY holds arg1 and whose value dies here -- the
//       result can simply overwrite it, costing no LOAD and no STORE;
//    2. for a COMMUTATIVE operator, a register that already holds arg2 and
//       dies here -- the operands are swapped and case 1 applies;
//    3. any free register, with a LOAD to bring arg1 in;
//    4. none free: spill a victim with a STORE, then as case 3.
//
//  Case 2 is what makes the specification's acceptance example come out at
//  exactly four instructions:
//
//      t1 = c * d          LOAD  R1, c
//      t2 = b + t1         MUL   R1, d
//      a  = t2             ADD   R1, b      <- t1 is already in R1 and dies
//                          STORE a, R1         here, and '+' commutes
//
//  A textbook allocator that always loads arg1 first would emit six.
//
//  BLOCK BOUNDARIES
//  Register state is reset at the start of every basic block and every dirty
//  register is flushed to memory at its end. Control can enter a block from
//  anywhere, so no assumption about register contents survives a label -- the
//  same reasoning that makes the optimizer's propagation block-local.
//
//  THE COMPARISON PEEPHOLE
//  TAC materializes a comparison into a bool (`t = a < b`) and branches on it
//  separately. When that temporary feeds only the immediately following
//  branch, the generator fuses the pair into CMP plus a conditional jump
//  (`CMP R1, b` / `JGE L`), which is how real machines do it and is why the ISA
//  has JLT/JGE/... at all.
// =============================================================================
#pragma once

#include <string>
#include <vector>

#include "compiler/common.hpp"
#include "compiler/runtime.hpp"
#include "compiler/symbol_table.hpp"
#include "compiler/tac.hpp"

namespace educ {

enum class TargetOp {
    Label,
    Load,    // LOAD  Rd, mem
    LoadImm, // LOADI Rd, #imm
    Store,   // STORE mem, Rs
    Move,    // MOV   Rd, Rs
    Add, Sub, Mul, Div, Mod,  // OP Rd, src   ->  Rd = Rd op src
    Neg,     // NEG Rd
    Not,     // NOT Rd
    Cvtf,    // CVTF Rd      -- int -> float in place
    Cmp,     // CMP Rd, src  -- sets the flag register
    SetLt, SetLe, SetGt, SetGe, SetEq, SetNe,  // SETcc Rd  -> 0 or 1
    Jmp,     // JMP L
    Jz,      // JZ  Rs, L    -- jump if the register is zero/false
    Jnz,     // JNZ Rs, L
    Jlt, Jle, Jgt, Jge, Jeq, Jne,  // conditional jumps on the flag register
    Print,   // PRINT Rs
    Halt
};

const char* target_op_name(TargetOp op);

struct TargetOperand {
    enum class Kind { None, Register, Memory, Immediate, Label };

    Kind kind = Kind::None;
    int reg = -1;
    std::string name;  // memory location or label
    Value immediate;

    std::string text() const;

    static TargetOperand none();
    static TargetOperand reg_(int index);
    static TargetOperand memory(std::string name);
    static TargetOperand immediate_(Value v);
    static TargetOperand label(std::string name);
};

struct TargetInstruction {
    TargetOp op = TargetOp::Halt;
    TargetOperand dst;
    TargetOperand src;
    Type type = Type::Unknown;

    // Which TAC instruction this came from, and the rendered TAC itself. The
    // GUI shows the latter as a trailing comment so students can line the two
    // listings up.
    int tacIndex = -1;
    std::string comment;

    std::string text() const;             // without the comment
    std::string textWithComment() const;  // "LOAD  R1, c        ; t1 = c * d"
};

using TargetProgram = std::vector<TargetInstruction>;

struct CodegenOptions {
    int registerCount = 4;  // R1..Rn
    bool fuseComparisons = true;
    bool emitComments = true;
};

struct CodegenResult {
    TargetProgram instructions;
    int registersUsed = 0;
    int spillCount = 0;       // how many times a register had to be flushed
    int loadCount = 0;
    int storeCount = 0;
    std::vector<std::string> notes;  // e.g. "spilled t7 to make room for t9"
};

CodegenResult generate_target(const InstructionList& tac, const SymbolTable& symbols,
                              const CodegenOptions& options = {});

std::string target_to_text(const TargetProgram& program, bool withComments = true);

}  // namespace educ

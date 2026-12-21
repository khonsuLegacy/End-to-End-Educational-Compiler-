#include "compiler/codegen.hpp"

#include <algorithm>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "compiler/cfg.hpp"

namespace educ {

const char* target_op_name(TargetOp op) {
    switch (op) {
        case TargetOp::Label:   return "LABEL";
        case TargetOp::Load:    return "LOAD";
        case TargetOp::LoadImm: return "LOADI";
        case TargetOp::Store:   return "STORE";
        case TargetOp::Move:    return "MOV";
        case TargetOp::Add:     return "ADD";
        case TargetOp::Sub:     return "SUB";
        case TargetOp::Mul:     return "MUL";
        case TargetOp::Div:     return "DIV";
        case TargetOp::Mod:     return "MOD";
        case TargetOp::Neg:     return "NEG";
        case TargetOp::Not:     return "NOT";
        case TargetOp::Cvtf:    return "CVTF";
        case TargetOp::Cmp:     return "CMP";
        case TargetOp::SetLt:   return "SETLT";
        case TargetOp::SetLe:   return "SETLE";
        case TargetOp::SetGt:   return "SETGT";
        case TargetOp::SetGe:   return "SETGE";
        case TargetOp::SetEq:   return "SETEQ";
        case TargetOp::SetNe:   return "SETNE";
        case TargetOp::Jmp:     return "JMP";
        case TargetOp::Jz:      return "JZ";
        case TargetOp::Jnz:     return "JNZ";
        case TargetOp::Jlt:     return "JLT";
        case TargetOp::Jle:     return "JLE";
        case TargetOp::Jgt:     return "JGT";
        case TargetOp::Jge:     return "JGE";
        case TargetOp::Jeq:     return "JEQ";
        case TargetOp::Jne:     return "JNE";
        case TargetOp::Print:   return "PRINT";
        case TargetOp::Halt:    return "HALT";
    }
    return "???";
}

TargetOperand TargetOperand::none() { return TargetOperand{}; }

TargetOperand TargetOperand::reg_(int index) {
    TargetOperand o;
    o.kind = Kind::Register;
    o.reg = index;
    return o;
}

TargetOperand TargetOperand::memory(std::string name) {
    TargetOperand o;
    o.kind = Kind::Memory;
    o.name = std::move(name);
    return o;
}

TargetOperand TargetOperand::immediate_(Value v) {
    TargetOperand o;
    o.kind = Kind::Immediate;
    o.immediate = v;
    return o;
}

TargetOperand TargetOperand::label(std::string name) {
    TargetOperand o;
    o.kind = Kind::Label;
    o.name = std::move(name);
    return o;
}

std::string TargetOperand::text() const {
    switch (kind) {
        case Kind::None:      return "";
        case Kind::Register:  return "R" + std::to_string(reg + 1);
        case Kind::Memory:    return name;
        case Kind::Label:     return name;
        case Kind::Immediate: return "#" + immediate.text();
    }
    return "";
}

std::string TargetInstruction::text() const {
    if (op == TargetOp::Label) {
        return dst.name + ":";
    }
    std::ostringstream out;
    out << target_op_name(op);
    const std::string a = dst.text();
    const std::string b = src.text();
    if (!a.empty() || !b.empty()) {
        // Pad the mnemonic so the operand columns line up in the listing.
        for (std::size_t pad = std::string(target_op_name(op)).size(); pad < 6; ++pad) {
            out << ' ';
        }
        out << a;
        if (!b.empty()) {
            out << ", " << b;
        }
    }
    return out.str();
}

std::string TargetInstruction::textWithComment() const {
    const std::string base = text();
    if (comment.empty()) {
        return base;
    }
    std::string padded = base;
    while (padded.size() < 24) {
        padded.push_back(' ');
    }
    return padded + "; " + comment;
}

std::string target_to_text(const TargetProgram& program, bool withComments) {
    std::ostringstream out;
    for (const auto& in : program) {
        if (in.op == TargetOp::Label) {
            out << in.text() << "\n";
        } else {
            out << "    " << (withComments ? in.textWithComment() : in.text()) << "\n";
        }
    }
    return out.str();
}

namespace {

Value valueOf(const Addr& a) {
    switch (a.kind) {
        case Addr::Kind::ConstInt:   return Value::makeInt(a.intValue);
        case Addr::Kind::ConstFloat: return Value::makeFloat(a.floatValue);
        case Addr::Kind::ConstChar:  return Value::makeChar(a.charValue);
        case Addr::Kind::ConstBool:  return Value::makeBool(a.boolValue);
        default:                     return Value::makeInt(0);
    }
}

TargetOp arithmeticOpcode(TacOp op) {
    switch (op) {
        case TacOp::Add: return TargetOp::Add;
        case TacOp::Sub: return TargetOp::Sub;
        case TacOp::Mul: return TargetOp::Mul;
        case TacOp::Div: return TargetOp::Div;
        case TacOp::Mod: return TargetOp::Mod;
        default:         return TargetOp::Add;
    }
}

TargetOp setOpcode(TacOp op) {
    switch (op) {
        case TacOp::Lt: return TargetOp::SetLt;
        case TacOp::Le: return TargetOp::SetLe;
        case TacOp::Gt: return TargetOp::SetGt;
        case TacOp::Ge: return TargetOp::SetGe;
        case TacOp::Eq: return TargetOp::SetEq;
        default:        return TargetOp::SetNe;
    }
}

// The conditional jump taken when the comparison HOLDS.
TargetOp jumpIfTrue(TacOp op) {
    switch (op) {
        case TacOp::Lt: return TargetOp::Jlt;
        case TacOp::Le: return TargetOp::Jle;
        case TacOp::Gt: return TargetOp::Jgt;
        case TacOp::Ge: return TargetOp::Jge;
        case TacOp::Eq: return TargetOp::Jeq;
        default:        return TargetOp::Jne;
    }
}

// ...and the one taken when it does NOT, used for `ifFalse`.
TargetOp jumpIfFalse(TacOp op) {
    switch (op) {
        case TacOp::Lt: return TargetOp::Jge;
        case TacOp::Le: return TargetOp::Jgt;
        case TacOp::Gt: return TargetOp::Jle;
        case TacOp::Ge: return TargetOp::Jlt;
        case TacOp::Eq: return TargetOp::Jne;
        default:        return TargetOp::Jeq;
    }
}

bool isCommutative(TacOp op) {
    return op == TacOp::Add || op == TacOp::Mul || op == TacOp::Eq || op == TacOp::Ne;
}

class Generator {
public:
    Generator(const InstructionList& tac, const SymbolTable& symbols, CodegenOptions options)
        : tac_(tac),
          symbols_(symbols),
          options_(options),
          registerCount_(options.registerCount < 1 ? 1 : options.registerCount),
          regValue_(static_cast<std::size_t>(registerCount_)),
          regDirty_(static_cast<std::size_t>(registerCount_), false) {
        (void)symbols_;
    }

    CodegenResult run() {
        computeUses();
        const ControlFlowGraph cfg = build_cfg(tac_);

        if (cfg.blocks.empty()) {
            emitHalt();
            return finish();
        }

        for (const BasicBlock& block : cfg.blocks) {
            // Control can enter a block from anywhere, so nothing is known
            // about register contents here.
            clearDescriptors();

            // Work out where the dirty registers must be flushed: just before
            // the block's terminator, or before a fused comparison that feeds
            // it (so no STORE lands between CMP and the conditional jump).
            int flushAt = block.last + 1;
            if (tac_is_jump(tac_[static_cast<std::size_t>(block.last)].op)) {
                flushAt = block.last;
                if (options_.fuseComparisons && block.last > block.first &&
                    fusesWithNext(block.last - 1)) {
                    flushAt = block.last - 1;
                }
            }

            for (int i = block.first; i <= block.last; ++i) {
                if (i == flushAt) {
                    flushDirty(i);
                }
                if (i == skipIndex_) {
                    continue;  // consumed by the preceding fused comparison
                }
                generate(i, block);
            }
            if (flushAt > block.last) {
                flushDirty(block.last + 1);
            }
        }

        emitHalt();
        return finish();
    }

private:
    // ----------------------------------------------------------------- setup
    void computeUses() {
        for (std::size_t i = 0; i < tac_.size(); ++i) {
            const Instruction& in = tac_[i];
            if (in.op == TacOp::Label || in.op == TacOp::Goto) {
                continue;
            }
            auto note = [&](const Addr& a) {
                if (a.isTemp() || a.isVar()) {
                    uses_[a.name].push_back(static_cast<int>(i));
                }
            };
            note(in.arg1);
            if (tac_is_binary(in.op)) {
                note(in.arg2);
            }
        }
    }

    // The next instruction at or after `from` that reads `name`.
    int nextUse(const std::string& name, int from) const {
        auto it = uses_.find(name);
        if (it == uses_.end()) {
            return kNever;
        }
        for (const int use : it->second) {
            if (use >= from) {
                return use;
            }
        }
        return kNever;
    }

    // True when the value in `name` is not read again at or after `from`.
    bool isDead(const std::string& name, int from) const { return nextUse(name, from) == kNever; }

    bool fusesWithNext(int index) const {
        if (index < 0 || static_cast<std::size_t>(index + 1) >= tac_.size()) {
            return false;
        }
        const Instruction& cmp = tac_[static_cast<std::size_t>(index)];
        const Instruction& branch = tac_[static_cast<std::size_t>(index + 1)];
        if (!tac_is_comparison(cmp.op) || !cmp.result.isTemp()) {
            return false;
        }
        if (branch.op != TacOp::IfGoto && branch.op != TacOp::IfFalseGoto) {
            return false;
        }
        if (!branch.arg1.isTemp() || branch.arg1.name != cmp.result.name) {
            return false;
        }
        // Only safe if the branch is the temporary's ONLY remaining reader.
        return isDead(cmp.result.name, index + 2);
    }

    // ------------------------------------------------------------- emission
    void emit(TargetOp op, TargetOperand dst, TargetOperand src, Type type, int tacIndex) {
        TargetInstruction in;
        in.op = op;
        in.dst = std::move(dst);
        in.src = std::move(src);
        in.type = type;
        in.tacIndex = tacIndex;
        if (options_.emitComments && tacIndex >= 0 &&
            static_cast<std::size_t>(tacIndex) < tac_.size()) {
            in.comment = tac_[static_cast<std::size_t>(tacIndex)].text();
        }
        if (op == TargetOp::Load || op == TargetOp::LoadImm) {
            ++result_.loadCount;
        }
        if (op == TargetOp::Store) {
            ++result_.storeCount;
        }
        result_.instructions.push_back(std::move(in));
    }

    void emitHalt() { emit(TargetOp::Halt, TargetOperand::none(), TargetOperand::none(),
                           Type::Unknown, -1); }

    // -------------------------------------------------------- descriptors
    void clearDescriptors() {
        for (std::size_t r = 0; r < regValue_.size(); ++r) {
            regValue_[r].clear();
            regDirty_[r] = false;
        }
        valueReg_.clear();
    }

    void setRegister(int r, const std::string& name, bool dirty) {
        const auto index = static_cast<std::size_t>(r);
        if (!regValue_[index].empty()) {
            valueReg_.erase(regValue_[index]);
        }
        regValue_[index] = name;
        regDirty_[index] = dirty;
        if (!name.empty()) {
            valueReg_[name] = r;
        }
        result_.registersUsed = std::max(result_.registersUsed, r + 1);
    }

    void dropRegister(int r) {
        const auto index = static_cast<std::size_t>(r);
        if (!regValue_[index].empty()) {
            valueReg_.erase(regValue_[index]);
        }
        regValue_[index].clear();
        regDirty_[index] = false;
    }

    int registerHolding(const Addr& a) const {
        if (!a.isTemp() && !a.isVar()) {
            return -1;
        }
        auto it = valueReg_.find(a.name);
        return it == valueReg_.end() ? -1 : it->second;
    }

    // Writes back every dirty register whose value is still needed, then
    // forgets all register contents.
    void flushDirty(int atIndex) {
        for (int r = 0; r < registerCount_; ++r) {
            const auto index = static_cast<std::size_t>(r);
            if (regDirty_[index] && !regValue_[index].empty() &&
                !isDead(regValue_[index], atIndex)) {
                emit(TargetOp::Store, TargetOperand::memory(regValue_[index]),
                     TargetOperand::reg_(r), Type::Unknown, -1);
            }
        }
        clearDescriptors();
    }

    // Finds a register to use, spilling if necessary. `protect` is a register
    // the caller is mid-way through using and must not lose.
    int obtainRegister(int currentIndex, int protect = -1) {
        // 1. a register that is free
        for (int r = 0; r < registerCount_; ++r) {
            if (r != protect && regValue_[static_cast<std::size_t>(r)].empty()) {
                return r;
            }
        }
        // 2. a register whose value nobody will read again
        for (int r = 0; r < registerCount_; ++r) {
            if (r == protect) {
                continue;
            }
            const std::string& held = regValue_[static_cast<std::size_t>(r)];
            if (isDead(held, currentIndex)) {
                dropRegister(r);
                return r;
            }
        }
        // 3. spill the value whose next use is furthest away
        int victim = (protect == 0 && registerCount_ > 1) ? 1 : 0;
        int furthest = -1;
        for (int r = 0; r < registerCount_; ++r) {
            if (r == protect) {
                continue;
            }
            const int use = nextUse(regValue_[static_cast<std::size_t>(r)], currentIndex);
            if (use > furthest) {
                furthest = use;
                victim = r;
            }
        }
        const auto index = static_cast<std::size_t>(victim);
        if (regDirty_[index] && !regValue_[index].empty()) {
            emit(TargetOp::Store, TargetOperand::memory(regValue_[index]),
                 TargetOperand::reg_(victim), Type::Unknown, -1);
            result_.notes.push_back("spilled '" + regValue_[index] + "' from R" +
                                    std::to_string(victim + 1) + " to make room");
            ++result_.spillCount;
        }
        dropRegister(victim);
        return victim;
    }

    // Brings `a` into some register and returns it.
    int loadIntoRegister(const Addr& a, int currentIndex, int tacIndex, int protect = -1) {
        const int existing = registerHolding(a);
        if (existing >= 0) {
            return existing;
        }
        const int r = obtainRegister(currentIndex, protect);
        if (a.isConstant()) {
            emit(TargetOp::LoadImm, TargetOperand::reg_(r),
                 TargetOperand::immediate_(valueOf(a)), a.type, tacIndex);
            setRegister(r, "", false);
            result_.registersUsed = std::max(result_.registersUsed, r + 1);
        } else {
            emit(TargetOp::Load, TargetOperand::reg_(r), TargetOperand::memory(a.name), a.type,
                 tacIndex);
            setRegister(r, a.name, false);
        }
        return r;
    }

    // How an operand is referenced by an ALU instruction: a register if it
    // already lives in one, otherwise memory or an immediate directly -- the
    // EduMachine's ALU can read one memory operand, which is what keeps
    // `MUL R1, d` down to a single instruction.
    TargetOperand operandFor(const Addr& a) {
        if (a.isConstant()) {
            return TargetOperand::immediate_(valueOf(a));
        }
        const int r = registerHolding(a);
        if (r >= 0) {
            return TargetOperand::reg_(r);
        }
        return TargetOperand::memory(a.name);
    }

    // ------------------------------------------------------------ the walk
    void generate(int i, const BasicBlock& block) {
        const Instruction& in = tac_[static_cast<std::size_t>(i)];

        switch (in.op) {
            case TacOp::Label:
                emit(TargetOp::Label, TargetOperand::label(in.arg1.name), TargetOperand::none(),
                     Type::Unknown, i);
                break;

            case TacOp::Goto:
                emit(TargetOp::Jmp, TargetOperand::label(in.arg1.name), TargetOperand::none(),
                     Type::Unknown, i);
                break;

            case TacOp::IfGoto:
            case TacOp::IfFalseGoto: {
                const int r = loadIntoRegister(in.arg1, i, i);
                emit(in.op == TacOp::IfGoto ? TargetOp::Jnz : TargetOp::Jz,
                     TargetOperand::reg_(r), TargetOperand::label(in.arg2.name), in.arg1.type, i);
                break;
            }

            case TacOp::Print: {
                const int r = loadIntoRegister(in.arg1, i, i);
                emit(TargetOp::Print, TargetOperand::reg_(r), TargetOperand::none(), in.type, i);
                break;
            }

            case TacOp::Copy:
                generateCopy(i, in);
                break;

            case TacOp::Cast: {
                const int r = materializeInto(in.arg1, i, i, in.result);
                emit(TargetOp::Cvtf, TargetOperand::reg_(r), TargetOperand::none(), Type::Float,
                     i);
                commitResult(in.result, r, i);
                break;
            }

            case TacOp::Neg:
            case TacOp::Not: {
                const int r = materializeInto(in.arg1, i, i, in.result);
                emit(in.op == TacOp::Neg ? TargetOp::Neg : TargetOp::Not, TargetOperand::reg_(r),
                     TargetOperand::none(), in.type, i);
                commitResult(in.result, r, i);
                break;
            }

            default:
                if (tac_is_comparison(in.op)) {
                    generateComparison(i, in, block);
                } else if (tac_is_binary(in.op)) {
                    generateArithmetic(i, in);
                }
                break;
        }
    }

    void generateCopy(int i, const Instruction& in) {
        if (in.result.isVar()) {
            // A store to a declared variable always reaches memory, so the
            // variable's value is never left live only in a register.
            const int r = loadIntoRegister(in.arg1, i, i);
            emit(TargetOp::Store, TargetOperand::memory(in.result.name), TargetOperand::reg_(r),
                 in.type, i);

            // The register now holds a value that is BOTH the source and the
            // variable. The descriptor can only name one of them, and naming
            // the wrong one loses a value:
            //
            //     t1 = b * c        ; t1 computed into R1, not yet in memory
            //     x  = t1           ; STORE x, R1
            //     t2 = t1           ; <- t1 must still be findable in R1
            //
            // Relabelling R1 as "x" here would make the third instruction load
            // t1 from a memory slot nothing ever wrote. So the source keeps the
            // register while it is still live; only once it is dead does the
            // register become a cached copy of the variable.
            if (!in.arg1.isValue() || isDead(in.arg1.name, i + 1)) {
                setRegister(r, in.result.name, false);
            }
            return;
        }

        // result is a temporary: keep it in a register.
        const int source = registerHolding(in.arg1);
        if (source >= 0 && isDead(in.arg1.name, i + 1)) {
            // The source value dies here, so the temporary can simply take
            // over its register -- no instruction at all.
            setRegister(source, in.result.name, true);
            return;
        }
        const int r = obtainRegister(i, source);
        if (in.arg1.isConstant()) {
            emit(TargetOp::LoadImm, TargetOperand::reg_(r), TargetOperand::immediate_(valueOf(in.arg1)),
                 in.arg1.type, i);
        } else if (source >= 0) {
            emit(TargetOp::Move, TargetOperand::reg_(r), TargetOperand::reg_(source),
                 in.type, i);
        } else {
            emit(TargetOp::Load, TargetOperand::reg_(r), TargetOperand::memory(in.arg1.name),
                 in.arg1.type, i);
        }
        setRegister(r, in.result.name, true);
    }

    // Gets `source` into a register that the result may then OVERWRITE.
    int materializeInto(const Addr& source, int currentIndex, int tacIndex, const Addr& result) {
        (void)result;
        const int existing = registerHolding(source);
        if (existing >= 0) {
            if (isDead(source.name, currentIndex + 1)) {
                return existing;  // reuse: the operand's value dies here anyway
            }
            // The operand is still needed later and the caller is about to
            // clobber whatever register it gets, so hand back a copy. (A
            // register holding a temporary may be the ONLY place that value
            // exists, so reusing it here would destroy it.)
            const int r = obtainRegister(currentIndex, existing);
            emit(TargetOp::Move, TargetOperand::reg_(r), TargetOperand::reg_(existing),
                 source.type, tacIndex);
            return r;
        }
        // Not in a register: load a fresh copy. The value stays in memory, so
        // clobbering the register is safe.
        return loadIntoRegister(source, currentIndex, tacIndex);
    }

    void commitResult(const Addr& result, int r, int i) {
        if (result.isVar()) {
            emit(TargetOp::Store, TargetOperand::memory(result.name), TargetOperand::reg_(r),
                 result.type, i);
            setRegister(r, result.name, false);
        } else {
            setRegister(r, result.name, true);
        }
    }

    void generateArithmetic(int i, const Instruction& in) {
        Addr left = in.arg1;
        Addr right = in.arg2;

        // --- allocator preference 1 and 2 (see codegen.hpp) -----------------
        int target = -1;
        const int leftReg = registerHolding(left);
        if (leftReg >= 0 && isDead(left.name, i + 1)) {
            target = leftReg;
        } else if (isCommutative(in.op)) {
            const int rightReg = registerHolding(right);
            if (rightReg >= 0 && isDead(right.name, i + 1)) {
                std::swap(left, right);
                target = rightReg;
            }
        }

        if (target < 0) {
            // preference 3 and 4: load the left operand into some register
            target = materializeInto(left, i, i, in.result);
        }

        const TargetOperand rhs = operandFor(right);
        emit(arithmeticOpcode(in.op), TargetOperand::reg_(target), rhs, in.type, i);
        commitResult(in.result, target, i);
    }

    void generateComparison(int i, const Instruction& in, const BasicBlock& block) {
        const bool fuse = options_.fuseComparisons && i < block.last && fusesWithNext(i);

        const int leftReg = loadIntoRegister(in.arg1, i, i);
        const TargetOperand rhs = operandFor(in.arg2);
        emit(TargetOp::Cmp, TargetOperand::reg_(leftReg), rhs, in.type, i);

        if (fuse) {
            const Instruction& branch = tac_[static_cast<std::size_t>(i + 1)];
            const TargetOp jump = (branch.op == TacOp::IfGoto) ? jumpIfTrue(in.op)
                                                               : jumpIfFalse(in.op);
            emit(jump, TargetOperand::label(branch.arg2.name), TargetOperand::none(), in.type,
                 i + 1);
            skipIndex_ = i + 1;  // the branch has been folded into this jump
            return;
        }

        // Not fused: materialize the boolean with SETcc.
        int target = leftReg;
        if (!isDead(in.arg1.name, i + 1) || in.arg1.isConstant()) {
            target = obtainRegister(i, leftReg);
        }
        emit(setOpcode(in.op), TargetOperand::reg_(target), TargetOperand::none(), Type::Bool, i);
        commitResult(in.result, target, i);
    }

    CodegenResult finish() {
        if (result_.registersUsed == 0 && !result_.instructions.empty()) {
            result_.registersUsed = 1;
        }
        return std::move(result_);
    }

    static constexpr int kNever = 1 << 30;

    const InstructionList& tac_;
    const SymbolTable& symbols_;
    CodegenOptions options_;
    int registerCount_;

    std::vector<std::string> regValue_;
    std::vector<bool> regDirty_;
    std::unordered_map<std::string, int> valueReg_;
    std::unordered_map<std::string, std::vector<int>> uses_;

    int skipIndex_ = -1;
    CodegenResult result_;
};

}  // namespace

CodegenResult generate_target(const InstructionList& tac, const SymbolTable& symbols,
                              const CodegenOptions& options) {
    Generator generator(tac, symbols, options);
    return generator.run();
}

}  // namespace educ

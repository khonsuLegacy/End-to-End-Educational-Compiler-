#include "compiler/optimizer.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "compiler/cfg.hpp"

namespace educ {

const char* pass_name(PassKind kind) {
    switch (kind) {
        case PassKind::ConstantFolding:                return "constant-folding";
        case PassKind::ConstantPropagation:            return "constant-propagation";
        case PassKind::AlgebraicSimplification:        return "algebraic-simplification";
        case PassKind::CommonSubexpressionElimination: return "common-subexpression-elimination";
        case PassKind::DeadCodeElimination:            return "dead-code-elimination";
        case PassKind::StrengthReduction:              return "strength-reduction";
    }
    return "unknown";
}

const char* pass_display_name(PassKind kind) {
    switch (kind) {
        case PassKind::ConstantFolding:                return "Constant Folding";
        case PassKind::ConstantPropagation:            return "Constant Propagation";
        case PassKind::AlgebraicSimplification:        return "Algebraic Simplification";
        case PassKind::CommonSubexpressionElimination: return "Common Subexpression Elimination";
        case PassKind::DeadCodeElimination:            return "Dead Code Elimination";
        case PassKind::StrengthReduction:              return "Strength Reduction";
    }
    return "Unknown";
}

bool pass_kind_from_name(const std::string& name, PassKind& out) {
    static const std::pair<const char*, PassKind> kTable[] = {
        {"constant-folding", PassKind::ConstantFolding},
        {"constant-propagation", PassKind::ConstantPropagation},
        {"algebraic-simplification", PassKind::AlgebraicSimplification},
        {"common-subexpression-elimination", PassKind::CommonSubexpressionElimination},
        {"dead-code-elimination", PassKind::DeadCodeElimination},
        {"strength-reduction", PassKind::StrengthReduction},
        // Short aliases accepted by the REST API.
        {"folding", PassKind::ConstantFolding},
        {"propagation", PassKind::ConstantPropagation},
        {"algebraic", PassKind::AlgebraicSimplification},
        {"cse", PassKind::CommonSubexpressionElimination},
        {"dce", PassKind::DeadCodeElimination},
        {"strength", PassKind::StrengthReduction},
    };
    for (const auto& entry : kTable) {
        if (name == entry.first) {
            out = entry.second;
            return true;
        }
    }
    return false;
}

bool OptimizationOptions::enabled(PassKind kind) const {
    switch (kind) {
        case PassKind::ConstantFolding:                return constantFolding;
        case PassKind::ConstantPropagation:            return constantPropagation;
        case PassKind::AlgebraicSimplification:        return algebraicSimplification;
        case PassKind::CommonSubexpressionElimination: return commonSubexpressionElimination;
        case PassKind::DeadCodeElimination:            return deadCodeElimination;
        case PassKind::StrengthReduction:              return strengthReduction;
    }
    return false;
}

void OptimizationOptions::setEnabled(PassKind kind, bool value) {
    switch (kind) {
        case PassKind::ConstantFolding:                constantFolding = value; break;
        case PassKind::ConstantPropagation:            constantPropagation = value; break;
        case PassKind::AlgebraicSimplification:        algebraicSimplification = value; break;
        case PassKind::CommonSubexpressionElimination: commonSubexpressionElimination = value; break;
        case PassKind::DeadCodeElimination:            deadCodeElimination = value; break;
        case PassKind::StrengthReduction:              strengthReduction = value; break;
    }
}

void OptimizationOptions::disableAll() {
    constantFolding = false;
    constantPropagation = false;
    algebraicSimplification = false;
    commonSubexpressionElimination = false;
    deadCodeElimination = false;
    strengthReduction = false;
}

namespace {

// ---------------------------------------------------------------------------
//  Small helpers
// ---------------------------------------------------------------------------

bool isZero(const Addr& a) {
    return a.isConstant() && a.numeric() == 0.0;
}

bool isOne(const Addr& a) {
    return a.isConstant() && a.numeric() == 1.0;
}

// An instruction may trap at run time, so it must never be deleted even when
// its result is unused -- the same rule real compilers apply to faulting
// instructions.
bool mayTrap(const Instruction& in) {
    return in.op == TacOp::Div || in.op == TacOp::Mod;
}

// Builds a constant Addr of the given type from a numeric value.
Addr makeConstant(double value, Type type) {
    switch (type) {
        case Type::Float:
            return Addr::constFloat(value);
        case Type::Bool:
            return Addr::constBool(value != 0.0);
        case Type::Char:
            return Addr::constChar(static_cast<char>(value));
        default:
            return Addr::constInt(static_cast<long long>(value));
    }
}

// Turns an instruction into `result = value`, preserving position and location.
void rewriteAsCopy(Instruction& in, const Addr& value) {
    in.op = TacOp::Copy;
    in.arg1 = value;
    in.arg2 = Addr{};
}

// ---------------------------------------------------------------------------
//  Driver state
// ---------------------------------------------------------------------------

class Optimizer {
public:
    Optimizer(InstructionList instructions, OptimizationOptions options)
        : code_(std::move(instructions)), options_(options) {}

    OptimizationResult run() {
        result_.stats.instructionsBefore = static_cast<int>(code_.size());

        // Fixed point: repeat the whole sequence until a sweep changes nothing.
        // Each pass only ever removes or simplifies instructions, so the loop is
        // guaranteed to terminate; the cap exists to make a future buggy pass
        // fail visibly instead of spinning.
        int iteration = 0;
        for (; iteration < options_.maxIterations; ++iteration) {
            iteration_ = iteration + 1;
            bool changed = false;

            if (options_.constantFolding) {
                changed |= constantFolding();
            }
            if (options_.constantPropagation) {
                changed |= constantPropagation();
            }
            if (options_.algebraicSimplification) {
                changed |= algebraicSimplification();
            }
            if (options_.strengthReduction) {
                changed |= strengthReduction();
            }
            if (options_.commonSubexpressionElimination) {
                changed |= commonSubexpressionElimination();
            }
            if (options_.deadCodeElimination) {
                changed |= deadCodeElimination();
            }

            if (!changed) {
                break;
            }
        }

        result_.stats.iterations = iteration;
        result_.stats.iterationLimitReached = (iteration >= options_.maxIterations);
        renumber(code_);
        result_.optimized = code_;
        result_.stats.instructionsAfter = static_cast<int>(code_.size());

        if (result_.stats.instructionsBefore > 0) {
            const double before = static_cast<double>(result_.stats.instructionsBefore);
            const double after = static_cast<double>(result_.stats.instructionsAfter);
            result_.stats.reductionPercent = (before - after) / before * 100.0;
        }

        for (const auto& entry : result_.stats.changesPerPass) {
            if (entry.second > 0) {
                result_.appliedPasses.push_back(entry.first);
            }
        }
        return result_;
    }

private:
    void record(PassKind kind, int index, const std::string& before, const std::string& after,
                std::string explanation, bool removed = false) {
        OptimizationChange change;
        change.pass = pass_name(kind);
        change.passDisplay = pass_display_name(kind);
        change.iteration = iteration_;
        change.index = index;
        change.before = before;
        change.after = after;
        change.explanation = std::move(explanation);
        change.removed = removed;
        result_.log.push_back(std::move(change));
        ++result_.stats.changesPerPass[pass_name(kind)];
    }

    // =======================================================================
    //  Pass 1 -- constant folding
    // =======================================================================
    // Evaluates operations whose operands are already known at compile time.
    bool constantFolding() {
        bool changed = false;
        for (std::size_t i = 0; i < code_.size(); ++i) {
            Instruction& in = code_[i];
            const std::string before = in.text();

            if (tac_is_binary(in.op) && in.arg1.isConstant() && in.arg2.isConstant()) {
                // (b) from the header: a division by a zero that propagation
                // produced must NOT be folded.
                if ((in.op == TacOp::Div || in.op == TacOp::Mod) && isZero(in.arg2)) {
                    continue;
                }

                const bool useFloat = in.type == Type::Float;
                const double a = in.arg1.numeric();
                const double b = in.arg2.numeric();
                Addr folded;
                bool ok = true;

                switch (in.op) {
                    case TacOp::Add:
                        folded = useFloat ? Addr::constFloat(a + b)
                                          : Addr::constInt(in.arg1.intValue + in.arg2.intValue);
                        break;
                    case TacOp::Sub:
                        folded = useFloat ? Addr::constFloat(a - b)
                                          : Addr::constInt(in.arg1.intValue - in.arg2.intValue);
                        break;
                    case TacOp::Mul:
                        folded = useFloat ? Addr::constFloat(a * b)
                                          : Addr::constInt(in.arg1.intValue * in.arg2.intValue);
                        break;
                    case TacOp::Div:
                        folded = useFloat ? Addr::constFloat(a / b)
                                          : Addr::constInt(in.arg1.intValue / in.arg2.intValue);
                        break;
                    case TacOp::Mod:
                        folded = Addr::constInt(in.arg1.intValue % in.arg2.intValue);
                        break;
                    // Relational and equality operators fold too: `2 < 3`
                    // becomes `true`, which then lets dead-code elimination
                    // delete a whole never-taken branch.
                    case TacOp::Lt: folded = Addr::constBool(a < b);  break;
                    case TacOp::Le: folded = Addr::constBool(a <= b); break;
                    case TacOp::Gt: folded = Addr::constBool(a > b);  break;
                    case TacOp::Ge: folded = Addr::constBool(a >= b); break;
                    case TacOp::Eq: folded = Addr::constBool(a == b); break;
                    case TacOp::Ne: folded = Addr::constBool(a != b); break;
                    default: ok = false; break;
                }

                if (ok) {
                    rewriteAsCopy(in, folded);
                    record(PassKind::ConstantFolding, static_cast<int>(i), before, in.text(),
                           "Both operands are compile-time constants, so the operation is "
                           "evaluated now instead of at run time.");
                    changed = true;
                    continue;
                }
            }

            // Unary operators on constants.
            if (in.op == TacOp::Neg && in.arg1.isConstant()) {
                const Addr folded = in.type == Type::Float
                                        ? Addr::constFloat(-in.arg1.numeric())
                                        : Addr::constInt(-in.arg1.intValue);
                rewriteAsCopy(in, folded);
                record(PassKind::ConstantFolding, static_cast<int>(i), before, in.text(),
                       "Negation of a constant is evaluated at compile time.");
                changed = true;
                continue;
            }
            if (in.op == TacOp::Not && in.arg1.isConstant()) {
                rewriteAsCopy(in, Addr::constBool(in.arg1.numeric() == 0.0));
                record(PassKind::ConstantFolding, static_cast<int>(i), before, in.text(),
                       "Logical negation of a constant is evaluated at compile time.");
                changed = true;
                continue;
            }
            // A cast of a constant needs no runtime instruction.
            if (in.op == TacOp::Cast && in.arg1.isConstant()) {
                rewriteAsCopy(in, makeConstant(in.arg1.numeric(), in.type));
                record(PassKind::ConstantFolding, static_cast<int>(i), before, in.text(),
                       "Converting a constant to another type happens at compile time.");
                changed = true;
                continue;
            }
        }
        return changed;
    }

    // =======================================================================
    //  Pass 2 -- constant propagation (block-local)
    // =======================================================================
    bool constantPropagation() {
        bool changed = false;
        const ControlFlowGraph cfg = build_cfg(code_);

        for (const BasicBlock& block : cfg.blocks) {
            // (a) from the header: knowledge is reset at every block entry.
            std::unordered_map<std::string, Addr> known;

            for (int i = block.first; i <= block.last; ++i) {
                Instruction& in = code_[static_cast<std::size_t>(i)];
                const std::string before = in.text();
                bool localChange = false;

                // Substitute known constants into the operands.
                auto substitute = [&](Addr& operand) {
                    if (!operand.isTemp() && !operand.isVar()) {
                        return;
                    }
                    auto it = known.find(operand.name);
                    if (it == known.end()) {
                        return;
                    }
                    operand = it->second;
                    localChange = true;
                };

                // A label's operand is a label, and a jump's target must stay a
                // label -- only value operands are substituted.
                if (in.op != TacOp::Label && in.op != TacOp::Goto) {
                    substitute(in.arg1);
                    if (tac_is_binary(in.op)) {
                        substitute(in.arg2);
                    }
                }

                if (localChange) {
                    record(PassKind::ConstantPropagation, i, before, in.text(),
                           "The operand's value is known to be constant at this point, so the "
                           "constant is used directly.");
                    changed = true;
                }

                // Update what is known after this instruction.
                if (tac_writes_result(in.op) && (in.result.isTemp() || in.result.isVar())) {
                    if (in.op == TacOp::Copy && in.arg1.isConstant()) {
                        known[in.result.name] = in.arg1;
                    } else {
                        // Any other write makes the old knowledge stale.
                        known.erase(in.result.name);
                    }
                }
            }
        }
        return changed;
    }

    // =======================================================================
    //  Pass 3 -- algebraic simplification
    // =======================================================================
    // Identities that hold for every value of x, so no knowledge of x is
    // needed. Note what is NOT here: x / x -> 1 is omitted because it is wrong
    // when x is zero.
    bool algebraicSimplification() {
        bool changed = false;
        for (std::size_t i = 0; i < code_.size(); ++i) {
            Instruction& in = code_[i];
            if (!tac_is_binary(in.op) || tac_is_comparison(in.op)) {
                continue;
            }
            const std::string before = in.text();
            const Addr& a = in.arg1;
            const Addr& b = in.arg2;

            auto apply = [&](const Addr& replacement, const char* why) {
                rewriteAsCopy(in, replacement);
                record(PassKind::AlgebraicSimplification, static_cast<int>(i), before, in.text(),
                       why);
                changed = true;
            };

            switch (in.op) {
                case TacOp::Add:
                    if (isZero(b)) {
                        apply(a, "Adding zero leaves the value unchanged (x + 0 = x).");
                    } else if (isZero(a)) {
                        apply(b, "Adding zero leaves the value unchanged (0 + x = x).");
                    }
                    break;

                case TacOp::Sub:
                    if (isZero(b)) {
                        apply(a, "Subtracting zero leaves the value unchanged (x - 0 = x).");
                    } else if (a.isValue() && !a.isConstant() && a == b) {
                        apply(makeConstant(0.0, in.type),
                              "Any value minus itself is zero (x - x = 0).");
                    }
                    break;

                case TacOp::Mul:
                    if (isOne(b)) {
                        apply(a, "Multiplying by one leaves the value unchanged (x * 1 = x).");
                    } else if (isOne(a)) {
                        apply(b, "Multiplying by one leaves the value unchanged (1 * x = x).");
                    } else if (isZero(b) || isZero(a)) {
                        apply(makeConstant(0.0, in.type),
                              "Multiplying by zero always gives zero (x * 0 = 0).");
                    }
                    break;

                case TacOp::Div:
                    if (isOne(b)) {
                        apply(a, "Dividing by one leaves the value unchanged (x / 1 = x).");
                    }
                    // x / x is deliberately NOT simplified: it is undefined when
                    // x is zero, so the rewrite would not preserve semantics.
                    break;

                case TacOp::Mod:
                    if (isOne(b)) {
                        apply(makeConstant(0.0, in.type),
                              "Any integer modulo one is zero (x % 1 = 0).");
                    }
                    break;

                default:
                    break;
            }
        }
        return changed;
    }

    // =======================================================================
    //  Extra -- strength reduction (opt-in)
    // =======================================================================
    bool strengthReduction() {
        bool changed = false;
        for (std::size_t i = 0; i < code_.size(); ++i) {
            Instruction& in = code_[i];
            if (in.op != TacOp::Mul) {
                continue;
            }
            // x * 2 -> x + x. Only when the surviving operand is a value we can
            // safely mention twice (a variable or temporary, never an
            // expression with side effects -- TAC has none, so this is simply a
            // readability guard).
            const bool rightIsTwo = in.arg2.isConstant() && in.arg2.numeric() == 2.0;
            const bool leftIsTwo = in.arg1.isConstant() && in.arg1.numeric() == 2.0;
            if (!rightIsTwo && !leftIsTwo) {
                continue;
            }
            const Addr value = rightIsTwo ? in.arg1 : in.arg2;
            if (!value.isTemp() && !value.isVar()) {
                continue;
            }
            const std::string before = in.text();
            in.op = TacOp::Add;
            in.arg1 = value;
            in.arg2 = value;
            record(PassKind::StrengthReduction, static_cast<int>(i), before, in.text(),
                   "Addition is cheaper than multiplication on most hardware (x * 2 = x + x).");
            changed = true;
        }
        return changed;
    }

    // =======================================================================
    //  Pass 4 -- local common subexpression elimination
    // =======================================================================
    bool commonSubexpressionElimination() {
        bool changed = false;
        const ControlFlowGraph cfg = build_cfg(code_);

        for (const BasicBlock& block : cfg.blocks) {
            // expression key -> the address already holding its value
            std::unordered_map<std::string, Addr> available;
            // operand name -> keys that mention it, so a redefinition can
            // invalidate exactly the affected entries
            std::unordered_map<std::string, std::vector<std::string>> dependents;

            auto invalidate = [&](const std::string& name) {
                auto it = dependents.find(name);
                if (it != dependents.end()) {
                    for (const std::string& key : it->second) {
                        available.erase(key);
                    }
                    dependents.erase(it);
                }
                // Also drop any entry whose stored RESULT is this name: the
                // value it used to hold is gone.
                for (auto e = available.begin(); e != available.end();) {
                    e = (e->second.name == name) ? available.erase(e) : std::next(e);
                }
            };

            for (int i = block.first; i <= block.last; ++i) {
                Instruction& in = code_[static_cast<std::size_t>(i)];

                const bool candidate = tac_is_binary(in.op) && !mayTrap(in);
                std::string key;
                bool reused = false;

                // --- step 1: can this expression reuse an earlier result? ---
                if (candidate) {
                    key = std::string(tac_op_name(in.op)) + "|" + in.arg1.text() + "|" +
                          in.arg2.text() + "|" + type_name(in.type);
                    auto found = available.find(key);
                    if (found != available.end() && found->second != in.result) {
                        const std::string before = in.text();
                        rewriteAsCopy(in, found->second);
                        record(PassKind::CommonSubexpressionElimination, i, before, in.text(),
                               "This expression was already computed earlier in the same basic "
                               "block, so the previous result is reused.");
                        changed = true;
                        reused = true;
                    }
                }

                // --- step 2: this instruction's write kills stale entries ----
                // This has to happen BEFORE recording the new expression,
                // otherwise an instruction would invalidate the very entry it
                // just created (its own result name is what the entry holds).
                const bool writes =
                    tac_writes_result(in.op) && (in.result.isTemp() || in.result.isVar());
                if (writes) {
                    invalidate(in.result.name);
                }

                // --- step 3: record the expression as available --------------
                if (candidate && !reused && writes) {
                    // Skip a self-referential definition such as `t = t + 1`:
                    // the result it names is exactly the operand the definition
                    // overwrites, so the entry would describe a value that no
                    // longer exists.
                    const bool selfReferential = (in.arg1.isValue() && in.arg1.name == in.result.name) ||
                                                 (in.arg2.isValue() && in.arg2.name == in.result.name);
                    if (!selfReferential) {
                        available[key] = in.result;
                        if (in.arg1.isTemp() || in.arg1.isVar()) {
                            dependents[in.arg1.name].push_back(key);
                        }
                        if (in.arg2.isTemp() || in.arg2.isVar()) {
                            dependents[in.arg2.name].push_back(key);
                        }
                    }
                }
            }
        }
        return changed;
    }

    // =======================================================================
    //  Pass 5 -- dead code elimination
    // =======================================================================
    bool deadCodeElimination() {
        bool changed = false;
        changed |= removeUnreachableCode();
        changed |= removeDeadTemporaries();
        changed |= removeRedundantJumps();
        changed |= removeUnusedLabels();
        return changed;
    }

    // Instructions in blocks the control-flow graph cannot reach.
    bool removeUnreachableCode() {
        const ControlFlowGraph cfg = build_cfg(code_);
        if (cfg.blocks.empty()) {
            return false;
        }
        const std::vector<bool> reachable = cfg.reachableBlocks();

        std::vector<bool> drop(code_.size(), false);
        bool changed = false;
        for (const BasicBlock& block : cfg.blocks) {
            if (reachable[static_cast<std::size_t>(block.id)]) {
                continue;
            }
            for (int i = block.first; i <= block.last; ++i) {
                drop[static_cast<std::size_t>(i)] = true;
                record(PassKind::DeadCodeElimination, i,
                       code_[static_cast<std::size_t>(i)].text(), "",
                       "No path through the program reaches this instruction, so it can never "
                       "run.",
                       true);
                changed = true;
            }
        }
        if (changed) {
            compact(drop);
        }
        return changed;
    }

    // A temporary whose value no instruction ever reads.
    bool removeDeadTemporaries() {
        // One global sweep collects every temporary that is READ anywhere.
        // Being global rather than per-block matters: a loop body jumps
        // backwards, so "used later in the list" is not the same as "used".
        std::unordered_set<std::string> used;
        for (const Instruction& in : code_) {
            if (in.op == TacOp::Label || in.op == TacOp::Goto) {
                continue;
            }
            if ((in.arg1.isTemp() || in.arg1.isVar())) {
                used.insert(in.arg1.name);
            }
            if (tac_is_binary(in.op) && (in.arg2.isTemp() || in.arg2.isVar())) {
                used.insert(in.arg2.name);
            }
        }

        std::vector<bool> drop(code_.size(), false);
        bool changed = false;
        for (std::size_t i = 0; i < code_.size(); ++i) {
            const Instruction& in = code_[i];
            if (!tac_writes_result(in.op) || !in.result.isTemp()) {
                continue;  // (c) from the header: never a declared variable
            }
            if (mayTrap(in)) {
                continue;  // a division could fault; keep it even if unused
            }
            if (used.count(in.result.name) != 0) {
                continue;
            }
            drop[i] = true;
            record(PassKind::DeadCodeElimination, static_cast<int>(i), in.text(), "",
                   "The temporary '" + in.result.name +
                       "' is never read afterwards, so computing it has no effect.",
                   true);
            changed = true;
        }
        if (changed) {
            compact(drop);
        }
        return changed;
    }

    // `goto L` immediately followed by `L:`.
    bool removeRedundantJumps() {
        std::vector<bool> drop(code_.size(), false);
        bool changed = false;
        for (std::size_t i = 0; i + 1 < code_.size(); ++i) {
            const Instruction& in = code_[i];
            if (in.op != TacOp::Goto) {
                continue;
            }
            const Instruction& next = code_[i + 1];
            if (next.op == TacOp::Label && next.arg1.name == in.arg1.name) {
                drop[i] = true;
                record(PassKind::DeadCodeElimination, static_cast<int>(i), in.text(), "",
                       "This jump targets the very next instruction, so control reaches it "
                       "anyway.",
                       true);
                changed = true;
            }
        }
        if (changed) {
            compact(drop);
        }
        return changed;
    }

    // A label nothing jumps to. Removing it merges two basic blocks, which lets
    // propagation and CSE see across what used to be a boundary -- a good
    // illustration of why the passes are run repeatedly.
    bool removeUnusedLabels() {
        std::unordered_set<std::string> targets;
        for (const Instruction& in : code_) {
            if (in.op == TacOp::Goto) {
                targets.insert(in.arg1.name);
            } else if (in.op == TacOp::IfGoto || in.op == TacOp::IfFalseGoto) {
                targets.insert(in.arg2.name);
            }
        }

        std::vector<bool> drop(code_.size(), false);
        bool changed = false;
        for (std::size_t i = 0; i < code_.size(); ++i) {
            const Instruction& in = code_[i];
            if (in.op == TacOp::Label && targets.count(in.arg1.name) == 0) {
                drop[i] = true;
                record(PassKind::DeadCodeElimination, static_cast<int>(i), in.text(), "",
                       "No jump targets this label, so it is not needed.", true);
                changed = true;
            }
        }
        if (changed) {
            compact(drop);
        }
        return changed;
    }

    void compact(const std::vector<bool>& drop) {
        InstructionList kept;
        kept.reserve(code_.size());
        for (std::size_t i = 0; i < code_.size(); ++i) {
            if (!drop[i]) {
                kept.push_back(code_[i]);
            }
        }
        code_ = std::move(kept);
        renumber(code_);
    }

    InstructionList code_;
    OptimizationOptions options_;
    OptimizationResult result_;
    int iteration_ = 0;
};

}  // namespace

OptimizationResult optimize(const InstructionList& instructions,
                            const OptimizationOptions& options) {
    Optimizer optimizer(instructions, options);
    return optimizer.run();
}

}  // namespace educ

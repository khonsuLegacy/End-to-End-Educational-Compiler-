// =============================================================================
//  optimizer.hpp -- Five classical optimization passes over three-address code.
//
//  EDUCATIONAL NOTE
//  ----------------
//  THE ONE RULE: an optimization must not change what the program MEANS. Every
//  pass here is checked against that rule by running the unoptimized and
//  optimized IR through the interpreter and requiring identical output (see
//  interpreter.hpp and the semantic-preservation tests).
//
//  THE PASSES
//    1. Constant folding        2 * 3            ->  6
//    2. Constant propagation    x = 5; y = x+1   ->  y = 5+1
//    3. Algebraic simplification  x * 1          ->  x
//    4. Common subexpression elimination
//                               t1 = b*c; t2 = b*c  ->  t2 = t1
//    5. Dead code elimination   remove values nobody reads, and code nothing
//                               can reach
//
//  WHY THEY RUN TO A FIXED POINT
//  The passes feed each other. Propagation turns `y = x + 1` into `y = 5 + 1`,
//  which folding then turns into `y = 6`, which propagation can push further
//  still. One sweep is not enough, so the driver repeats the whole sequence
//  until nothing changes -- with an iteration cap, because a buggy pass that
//  oscillates must fail loudly instead of hanging the server.
//
//  THREE CORRECTNESS SUBTLETIES WORTH READING
//
//  (a) BLOCK BOUNDARIES RESET KNOWLEDGE. Propagation and CSE are *local*: they
//      reset at the start of every basic block. Carrying facts across a label
//      would be wrong, because control may arrive there from somewhere else:
//            x = 1
//            if c goto L
//            x = 2
//          L: y = x        <- x is NOT 1 here
//
//  (b) DIVISION BY ZERO IS NEVER FOLDED. The semantic analyzer rejects a
//      *literal* `x / 0`, but constant propagation can manufacture one that it
//      never saw:
//            int z = 0; y = 10 / z;      ->      y = 10 / 0
//      Folding that would bake a wrong answer into the program, so the folder
//      refuses and leaves the division for the runtime to report.
//
//  (c) USER VARIABLES ARE LIVE AT PROGRAM EXIT. Dead-code elimination removes
//      only temporaries and unreachable code -- never a store to a declared
//      variable. Two reasons: EduLang has no function boundary that would make
//      such a store provably dead, and the GUI reports final variable values,
//      so deleting a "dead" store would visibly change the program's observable
//      result and break the equivalence tests.
// =============================================================================
#pragma once

#include <map>
#include <string>
#include <vector>

#include "compiler/tac.hpp"

namespace educ {

enum class PassKind {
    ConstantFolding,
    ConstantPropagation,
    AlgebraicSimplification,
    CommonSubexpressionElimination,
    DeadCodeElimination,
    StrengthReduction  // extra credit; off by default (see options)
};

const char* pass_name(PassKind kind);        // "constant-folding"
const char* pass_display_name(PassKind kind);  // "Constant Folding"
bool pass_kind_from_name(const std::string& name, PassKind& out);

// One recorded rewrite. This is what the GUI's "what changed and why" panel
// renders, and it is the main reason the optimizer is worth looking at in a
// teaching tool at all.
struct OptimizationChange {
    std::string pass;         // pass_name(kind)
    std::string passDisplay;  // pass_display_name(kind)
    int iteration = 0;        // which fixed-point sweep
    int index = 0;            // instruction index at the time of the change
    std::string before;
    std::string after;  // empty when the instruction was removed
    std::string explanation;
    bool removed = false;
};

struct OptimizationStats {
    int instructionsBefore = 0;
    int instructionsAfter = 0;
    double reductionPercent = 0.0;
    int iterations = 0;
    bool iterationLimitReached = false;
    std::map<std::string, int> changesPerPass;  // pass_name -> number of rewrites
};

struct OptimizationOptions {
    bool constantFolding = true;
    bool constantPropagation = true;
    bool algebraicSimplification = true;
    bool commonSubexpressionElimination = true;
    bool deadCodeElimination = true;

    // x * 2 -> x + x. Genuinely an optimization on old hardware, but it makes
    // the generated code harder to read, so it is opt-in.
    bool strengthReduction = false;

    int maxIterations = 12;

    bool enabled(PassKind kind) const;
    void setEnabled(PassKind kind, bool value);

    // Turns every pass off; used by the API when an explicit `passes` list is
    // supplied so only the named passes run.
    void disableAll();
};

struct OptimizationResult {
    InstructionList optimized;
    std::vector<OptimizationChange> log;
    OptimizationStats stats;

    // Only passes that actually rewrote something. The specification is
    // explicit that a technique must not be reported as applied unless it
    // changed the program.
    std::vector<std::string> appliedPasses;
};

OptimizationResult optimize(const InstructionList& instructions,
                            const OptimizationOptions& options = {});

}  // namespace educ

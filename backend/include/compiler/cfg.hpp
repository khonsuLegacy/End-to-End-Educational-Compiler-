// =============================================================================
//  cfg.hpp -- Basic blocks and the control-flow graph.
//
//  EDUCATIONAL NOTE
//  ----------------
//  A BASIC BLOCK is a maximal run of instructions with one entry (the first
//  instruction) and one exit (the last): control cannot jump into the middle of
//  it and cannot leave from the middle of it. That property is what makes local
//  optimization sound -- inside a block you know the instructions run in order,
//  every time, so you can reason about values without any dataflow analysis.
//
//  LEADERS. A block begins at every "leader" instruction, where a leader is:
//    1. the first instruction of the program,
//    2. any instruction that is a jump target (here: every label), and
//    3. any instruction immediately following a jump.
//  Blocks are then simply the runs between consecutive leaders.
//
//  Rule 2 is deliberately conservative: it treats every label as a target
//  rather than checking which labels are actually jumped to. Being conservative
//  can only split a block that could have stayed whole, which costs a missed
//  optimization, never a wrong one.
//
//  WHY THE OPTIMIZER NEEDS THIS
//  Constant propagation inside a block is easy ("x was 5 three instructions
//  ago, so it is still 5"). Across a block boundary it is wrong, because
//  control may have arrived from somewhere else entirely:
//
//        x = 1
//        if c goto L
//        x = 2
//      L:
//        y = x        <- x is NOT known here
//
//  The optimizer therefore resets what it knows at every block entry, and this
//  graph is what tells it where those entries are.
// =============================================================================
#pragma once

#include <string>
#include <vector>

#include "compiler/tac.hpp"

namespace educ {

struct BasicBlock {
    int id = 0;
    int first = 0;  // index of the first instruction (inclusive)
    int last = 0;   // index of the last instruction (inclusive)

    std::vector<int> successors;
    std::vector<int> predecessors;

    // The label this block starts with, if any. Shown as the node caption in
    // the GUI's CFG view.
    std::string label;

    int size() const { return last - first + 1; }
};

struct ControlFlowGraph {
    std::vector<BasicBlock> blocks;

    // Which block an instruction belongs to; -1 if out of range.
    int blockOfInstruction(int instructionIndex) const;

    // Blocks reachable from block 0, by forward edges.
    std::vector<bool> reachableBlocks() const;

    bool empty() const { return blocks.empty(); }
};

ControlFlowGraph build_cfg(const InstructionList& instructions);

// Human-readable dump, used by the educc CLI and the test suite.
std::string cfg_to_text(const ControlFlowGraph& cfg, const InstructionList& instructions);

}  // namespace educ

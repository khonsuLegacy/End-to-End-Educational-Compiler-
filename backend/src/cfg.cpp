#include "compiler/cfg.hpp"

#include <algorithm>
#include <sstream>
#include <unordered_map>

namespace educ {

int ControlFlowGraph::blockOfInstruction(int instructionIndex) const {
    for (const auto& b : blocks) {
        if (instructionIndex >= b.first && instructionIndex <= b.last) {
            return b.id;
        }
    }
    return -1;
}

std::vector<bool> ControlFlowGraph::reachableBlocks() const {
    std::vector<bool> seen(blocks.size(), false);
    if (blocks.empty()) {
        return seen;
    }
    std::vector<int> stack{0};
    seen[0] = true;
    while (!stack.empty()) {
        const int id = stack.back();
        stack.pop_back();
        for (const int next : blocks[static_cast<std::size_t>(id)].successors) {
            if (next >= 0 && static_cast<std::size_t>(next) < blocks.size() &&
                !seen[static_cast<std::size_t>(next)]) {
                seen[static_cast<std::size_t>(next)] = true;
                stack.push_back(next);
            }
        }
    }
    return seen;
}

ControlFlowGraph build_cfg(const InstructionList& instructions) {
    ControlFlowGraph cfg;
    if (instructions.empty()) {
        return cfg;
    }

    const std::size_t n = instructions.size();

    // --- step 1: find the leaders ------------------------------------------
    std::vector<bool> isLeader(n, false);
    isLeader[0] = true;  // rule 1: the program entry
    for (std::size_t i = 0; i < n; ++i) {
        if (instructions[i].op == TacOp::Label) {
            isLeader[i] = true;  // rule 2: a jump target
        }
        if (tac_is_jump(instructions[i].op) && i + 1 < n) {
            isLeader[i + 1] = true;  // rule 3: the instruction after a jump
        }
    }

    // --- step 2: cut the list into blocks ----------------------------------
    for (std::size_t i = 0; i < n; ++i) {
        if (!isLeader[i]) {
            continue;
        }
        BasicBlock block;
        block.id = static_cast<int>(cfg.blocks.size());
        block.first = static_cast<int>(i);
        std::size_t j = i + 1;
        while (j < n && !isLeader[j]) {
            ++j;
        }
        block.last = static_cast<int>(j - 1);
        if (instructions[i].op == TacOp::Label) {
            block.label = instructions[i].arg1.name;
        }
        cfg.blocks.push_back(std::move(block));
    }

    // --- step 3: wire the edges --------------------------------------------
    // Where does each label live?
    std::unordered_map<std::string, int> labelToBlock;
    for (const auto& b : cfg.blocks) {
        if (!b.label.empty()) {
            labelToBlock[b.label] = b.id;
        }
    }

    auto addEdge = [&cfg](int from, int to) {
        if (to < 0 || static_cast<std::size_t>(to) >= cfg.blocks.size()) {
            return;
        }
        auto& successors = cfg.blocks[static_cast<std::size_t>(from)].successors;
        if (std::find(successors.begin(), successors.end(), to) == successors.end()) {
            successors.push_back(to);
        }
        auto& predecessors = cfg.blocks[static_cast<std::size_t>(to)].predecessors;
        if (std::find(predecessors.begin(), predecessors.end(), from) == predecessors.end()) {
            predecessors.push_back(from);
        }
    };

    for (std::size_t bi = 0; bi < cfg.blocks.size(); ++bi) {
        const BasicBlock& block = cfg.blocks[bi];
        const Instruction& terminator = instructions[static_cast<std::size_t>(block.last)];
        const int fallthrough = (bi + 1 < cfg.blocks.size()) ? static_cast<int>(bi + 1) : -1;

        switch (terminator.op) {
            case TacOp::Goto: {
                // Unconditional: exactly one successor, and NO fallthrough --
                // which is what makes the code after it unreachable.
                auto it = labelToBlock.find(terminator.arg1.name);
                addEdge(block.id, it == labelToBlock.end() ? -1 : it->second);
                break;
            }
            case TacOp::IfGoto:
            case TacOp::IfFalseGoto: {
                // Conditional: two successors, the target and the fallthrough.
                auto it = labelToBlock.find(terminator.arg2.name);
                addEdge(block.id, it == labelToBlock.end() ? -1 : it->second);
                addEdge(block.id, fallthrough);
                break;
            }
            default:
                addEdge(block.id, fallthrough);
                break;
        }
    }

    return cfg;
}

std::string cfg_to_text(const ControlFlowGraph& cfg, const InstructionList& instructions) {
    std::ostringstream out;
    const std::vector<bool> reachable = cfg.reachableBlocks();

    for (const auto& b : cfg.blocks) {
        out << "B" << b.id;
        if (!b.label.empty()) {
            out << " (" << b.label << ")";
        }
        out << "  instructions " << b.first << ".." << b.last;
        if (!reachable[static_cast<std::size_t>(b.id)]) {
            out << "  [unreachable]";
        }
        out << "\n";

        for (int i = b.first; i <= b.last; ++i) {
            out << "    " << i << ": "
                << instructions[static_cast<std::size_t>(i)].text() << "\n";
        }

        out << "    -> ";
        if (b.successors.empty()) {
            out << "exit";
        } else {
            for (std::size_t k = 0; k < b.successors.size(); ++k) {
                out << (k == 0 ? "" : ", ") << "B" << b.successors[k];
            }
        }
        out << "\n";
    }
    return out.str();
}

}  // namespace educ

#include "compiler/examples.hpp"

namespace educ {

const Example* find_example(const std::string& id) {
    for (const Example& e : builtin_examples()) {
        if (e.id == id) {
            return &e;
        }
    }
    return nullptr;
}

}  // namespace educ

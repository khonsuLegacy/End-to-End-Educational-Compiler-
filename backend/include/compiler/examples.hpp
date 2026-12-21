// =============================================================================
//  examples.hpp -- The built-in sample programs served by /api/examples.
//
//  The programs themselves live in backend/examples/*.edu and are compiled into
//  the binary by cmake/embed_examples.cmake, so the server does not depend on
//  its working directory to find them.
// =============================================================================
#pragma once

#include <string>
#include <vector>

namespace educ {

struct Example {
    std::string id;           // file stem, e.g. "05-while-gcd"
    std::string title;        // from the "// title:" header line
    std::string description;  // from the "// description:" header line
    std::string source;       // the complete program text
};

const std::vector<Example>& builtin_examples();

// Returns nullptr when no example has that id.
const Example* find_example(const std::string& id);

}  // namespace educ

// =============================================================================
//  symbol_table.hpp -- Scoped symbol table with a retained history.
//
//  EDUCATIONAL NOTE
//  ----------------
//  A symbol table answers one question: "given a name at this point in the
//  program, which declaration does it refer to?" Block scoping makes the answer
//  depend on *where* you ask, so the table is a STACK of scopes:
//
//      int a;            scope 0:  a
//      {                 push scope 1
//          int a;        scope 1:  a      <- shadows the outer 'a'
//          int b;        scope 1:  a, b
//      }                 pop scope 1      <- 'b' is gone, outer 'a' visible again
//      a = 1;            resolves to scope 0's 'a'
//
//  Lookup walks the stack from the innermost scope outwards and stops at the
//  first match -- that single rule is what implements shadowing.
//
//  THE HISTORY TWIST
//  A compiler can throw a scope away the moment it closes. A *teaching* tool
//  cannot: the GUI must still display `b` after the block ends, or the symbol
//  table panel would be empty for most programs. So this table never erases
//  anything. `symbols_` and `scopes_` are append-only histories; the scope
//  stack holds only indices into them. Closing a scope pops the stack but
//  leaves the records intact.
// =============================================================================
#pragma once

#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

#include "compiler/common.hpp"

namespace educ {

struct Symbol {
    int id = -1;  // stable index into the history; AST nodes store this
    std::string name;
    Type type = Type::Unknown;

    // The name this symbol gets in the IR and the generated code. It equals
    // `name` for the common case, but a declaration that SHADOWS an earlier one
    // is renamed ("x" -> "x.2", where 2 is the scope id). Without this the IR
    // would use bare source names, and
    //     int x = 1; { int x = 2; print(x); } print(x);
    // would emit two writes to one cell and print 2 twice.
    std::string irName;

    int scopeId = 0;     // which scope record it belongs to
    int scopeLevel = 0;  // nesting depth: 0 = global
    SourceLocation declaredAt;

    // True once the variable has definitely been given a value by an
    // initializer or an assignment the analyzer has already walked past.
    // See semantic.hpp for why this analysis is intentionally simple.
    bool initialized = false;

    // A stable pseudo-address, shown in the GUI's "offset" column, so students
    // can see that variables occupy distinct storage. The allocator bumps
    // monotonically (it never reuses the slot of a closed scope) because a
    // table that shows every scope at once is far easier to read when every
    // variable has a unique address.
    int offset = 0;
    int size = 0;  // bytes, by type

    // Set when the variable is read at least once. Drives the GUI's
    // "declared but never used" styling.
    int useCount = 0;
};

struct Scope {
    int id = 0;
    int level = 0;
    int parentId = -1;
    SourceLocation openedAt;
    std::string description;  // "global", "block", "for"
};

// Bytes occupied by a value of each type on the educational target machine.
int type_size(Type type);

class SymbolTable {
public:
    SymbolTable();

    // --- scope management ---------------------------------------------------
    int enterScope(SourceLocation where, std::string description);
    void exitScope();

    int currentScopeId() const;
    int currentScopeLevel() const;

    // --- declaration and lookup --------------------------------------------
    // Declares `name` in the current scope. Returns nullptr if a symbol of the
    // same name already exists *in this scope* (shadowing an outer one is
    // fine); the caller reports the duplicate-declaration error.
    Symbol* declare(const std::string& name, Type type, SourceLocation where);

    // Innermost-outwards lookup. Returns nullptr when the name is undeclared.
    Symbol* lookup(const std::string& name);

    // Only the current scope -- used to detect duplicate declarations.
    Symbol* lookupInCurrentScope(const std::string& name);

    Symbol* byId(int id);
    const Symbol* byId(int id) const;

    // --- retained history (for the GUI) -------------------------------------
    const std::deque<Symbol>& symbols() const { return symbols_; }
    const std::vector<Scope>& scopes() const { return scopes_; }

    // Total bytes handed out by the offset allocator.
    int totalSize() const { return nextOffset_; }

private:
    // A deque, not a vector: declare() and lookup() hand out Symbol*, and a
    // deque never invalidates references to existing elements when it grows.
    // With a vector, one later declaration could dangle every pointer the
    // analyzer is still holding -- a bug that would only show up on large
    // programs, which is exactly the kind this design rules out.
    std::deque<Symbol> symbols_;   // append-only
    std::vector<Scope> scopes_;    // append-only

    // The live scope stack: each entry maps a name to an index in `symbols_`.
    struct ActiveScope {
        int scopeId;
        std::unordered_map<std::string, int> names;
    };
    std::vector<ActiveScope> stack_;

    int nextOffset_ = 0;
};

}  // namespace educ

#include "compiler/symbol_table.hpp"

#include <utility>

namespace educ {

int type_size(Type type) {
    switch (type) {
        case Type::Int:
            return 4;
        case Type::Float:
            return 8;
        case Type::Char:
            return 1;
        case Type::Bool:
            return 1;
        case Type::Unknown:
        case Type::Error:
            return 0;
    }
    return 0;
}

SymbolTable::SymbolTable() {
    // The global scope exists from the start, so a declaration at top level
    // never has to special-case "no scope open yet".
    enterScope(SourceLocation(1, 1), "global");
}

int SymbolTable::enterScope(SourceLocation where, std::string description) {
    Scope s;
    s.id = static_cast<int>(scopes_.size());
    s.level = static_cast<int>(stack_.size());
    s.parentId = stack_.empty() ? -1 : stack_.back().scopeId;
    s.openedAt = where;
    s.description = std::move(description);
    scopes_.push_back(s);

    ActiveScope active;
    active.scopeId = s.id;
    stack_.push_back(std::move(active));
    return s.id;
}

void SymbolTable::exitScope() {
    // Pop the live stack but keep the records: the GUI shows closed scopes too.
    // The global scope is never popped.
    if (stack_.size() > 1) {
        stack_.pop_back();
    }
}

int SymbolTable::currentScopeId() const {
    return stack_.empty() ? 0 : stack_.back().scopeId;
}

int SymbolTable::currentScopeLevel() const {
    return stack_.empty() ? 0 : static_cast<int>(stack_.size()) - 1;
}

Symbol* SymbolTable::declare(const std::string& name, Type type, SourceLocation where) {
    if (stack_.empty()) {
        return nullptr;
    }
    ActiveScope& active = stack_.back();
    if (active.names.find(name) != active.names.end()) {
        return nullptr;  // duplicate in this scope -- caller reports it
    }

    Symbol s;
    s.id = static_cast<int>(symbols_.size());
    s.name = name;

    // Give shadowing declarations a distinct IR name. Scoping is a front-end
    // concept: once the AST is resolved, every later phase works with flat
    // names, so those names have to be unique or two different variables would
    // share one storage location.
    s.irName = name;
    for (const Symbol& existing : symbols_) {
        if (existing.name == name) {
            s.irName = name + "." + std::to_string(active.scopeId);
            break;
        }
    }

    s.type = type;
    s.scopeId = active.scopeId;
    s.scopeLevel = currentScopeLevel();
    s.declaredAt = where;
    s.initialized = false;
    s.size = type_size(type);

    // Align each variable to its own size, the way a real stack frame would.
    const int align = s.size > 0 ? s.size : 1;
    if (nextOffset_ % align != 0) {
        nextOffset_ += align - (nextOffset_ % align);
    }
    s.offset = nextOffset_;
    nextOffset_ += s.size;

    symbols_.push_back(std::move(s));
    const int index = static_cast<int>(symbols_.size()) - 1;
    active.names.emplace(name, index);
    return &symbols_[static_cast<std::size_t>(index)];
}

Symbol* SymbolTable::lookup(const std::string& name) {
    // Innermost scope first; the first hit wins. This one loop is the whole
    // implementation of lexical scoping and shadowing.
    for (auto it = stack_.rbegin(); it != stack_.rend(); ++it) {
        auto found = it->names.find(name);
        if (found != it->names.end()) {
            return &symbols_[static_cast<std::size_t>(found->second)];
        }
    }
    return nullptr;
}

Symbol* SymbolTable::lookupInCurrentScope(const std::string& name) {
    if (stack_.empty()) {
        return nullptr;
    }
    auto found = stack_.back().names.find(name);
    if (found == stack_.back().names.end()) {
        return nullptr;
    }
    return &symbols_[static_cast<std::size_t>(found->second)];
}

Symbol* SymbolTable::byId(int id) {
    if (id < 0 || static_cast<std::size_t>(id) >= symbols_.size()) {
        return nullptr;
    }
    return &symbols_[static_cast<std::size_t>(id)];
}

const Symbol* SymbolTable::byId(int id) const {
    if (id < 0 || static_cast<std::size_t>(id) >= symbols_.size()) {
        return nullptr;
    }
    return &symbols_[static_cast<std::size_t>(id)];
}

}  // namespace educ

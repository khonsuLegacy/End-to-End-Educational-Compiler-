# End-to-End Educational Compiler

A complete, working compiler for a small C-like language — with a GUI that
shows you **every phase**.

You type a program in **EduLang**. A C++17 engine runs it through scanning,
parsing, scope resolution, type checking, three-address code generation, five
classical optimizations and register allocation, then executes the result on a
small virtual machine. The React front end shows the output of each phase side
by side, including *what the optimizer changed and why*.

```
Source ─> Lexer ─> Parser ─> Semantic analysis ─> TAC ─> Optimizer ─> Target code ─> GUI
            │         │              │                                      │
          tokens     AST      symbol table            quadruples · triples · CFG
```

---

## Quick start

### Linux / macOS

```bash
git clone <this-repo> educational-compiler
cd educational-compiler

./scripts/build.sh          # builds the backend and the GUI
./scripts/run-dev.sh        # starts both; open the Vite URL it prints
```

### Windows

```bat
scripts\check-toolchain.bat   :: tells you exactly what is missing, if anything
scripts\build.bat
scripts\run-dev.bat
```

With MSVC, run these from an **x64 Native Tools Command Prompt for VS**.
`check-toolchain.bat` prints the exact `winget` command for anything you lack.

Then press **Compile** (or Ctrl+Enter) and click through the tabs.

---

## Requirements

| | Needed for | Minimum |
|---|---|---|
| **CMake** | everything | 3.19 |
| **A C++17 compiler** | everything | GCC 9, Clang 10, MSVC 2019, or MinGW-w64 |
| **Git** | CMake fetches dependencies with it | any |
| **Node.js** | the GUI only | 18 |

Nothing has to be installed by hand: CMake downloads Crow, standalone Asio,
nlohmann/json, GoogleTest and the SQLite amalgamation on the first configure.
You do need internet access for that first run.

---

## Building by hand

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure

cd frontend && npm install && npm run build
```

Useful options:

| Option | Default | Effect |
|---|---|---|
| `-DEDUC_BUILD_TESTS=OFF` | ON | skip GoogleTest and the test binaries |
| `-DEDUC_BUILD_SERVER=OFF` | ON | skip Crow and Asio; builds only the engine and the CLI |
| `-DEDUC_ENABLE_SQLITE=OFF` | ON | compile history stays in memory instead |
| `-DEDUC_ENABLE_SANITIZERS=ON` | OFF | AddressSanitizer + UndefinedBehaviorSanitizer |
| `-DEDUC_WARNINGS_AS_ERRORS=ON` | OFF | treat every warning as an error |

### Running it

```bash
./build/bin/educ_server              # http://localhost:8080
```

When `frontend/dist` exists the server serves the GUI itself, so the one URL
is all you need. During development, `run-dev.sh` additionally starts Vite,
whose dev server proxies `/api` to the backend and gives you hot reload.

---

## The command-line tool

`educc` shows any phase for a file, with no server and no browser:

```bash
./build/bin/educc --list-examples
./build/bin/educc --tokens backend/examples/05-while-gcd.edu
./build/bin/educc --tac --target backend/examples/02-arithmetic-precedence.edu
./build/bin/educc --opt --example 18-everything       # optimizer change log
./build/bin/educc --run backend/examples/06-for-sum.edu
./build/bin/educc --json my-program.edu > result.json # exactly what the API returns
```

With no phase selector it prints all of them. `educc --help` lists the rest.

---

## EduLang in one screen

```c
// Euclid's algorithm
int a = 48;
int b = 18;

while (b != 0) {
    int t = b;          // 't' lives only inside this block
    b = a % b;
    a = t;
}

print(a);               // 6
```

Types `int`, `float`, `char`, `bool`. Declarations with multiple declarators,
assignment, blocks, `if`/`else`, `while`, `for`, and `print` as a statement.
Full operator precedence, short-circuit `&&` and `||`, block scoping with
shadowing, and line and block comments.

Three rules differ from C on purpose, because each one turns a silent bug into
a visible error message:

* **Conditions must be `bool`.** `if (x)` where `x` is an `int` is an error —
  which is what catches `=` written for `==`.
* **`float` to `int` is an error**, not a silent truncation.
* **`char` and `bool` are not numbers.** `'a' + 1` is an error.

The complete grammar, the precedence table, every diagnostic and the reasoning
behind each decision are in **[docs/grammar.md](docs/grammar.md)**.

---

## What each tab shows

| Tab | What you are looking at |
|---|---|
| **Tokens** | Every token with its category, lexeme, line and column. Colour-coded by class. |
| **AST** | The abstract syntax tree, collapsible. Each node shows its resolved type; click one to highlight the source line it came from. |
| **Symbols** | The symbol table — **including scopes that have already closed**, so shadowing is visible rather than implied. Types, scope levels, memory offsets, initialization and use counts. |
| **TAC** | Three-address code. `a = b + c * d` becomes exactly `t1 = c * d`, `t2 = b + t1`, `a = t2`. |
| **Quadruples** | The same program as `(op, arg1, arg2, result)`. |
| **Triples** | The same program again, with no result column — instructions refer to earlier results by index, as `(3)`. All three views are derived from one instruction list, so they cannot disagree. |
| **CFG** | Basic blocks, their successors and predecessors, and which blocks are unreachable. |
| **Optimizer** | Original and optimized code side by side with changed lines highlighted, plus a log of every rewrite with a one-line explanation of *why*, and before/after statistics. |
| **Target Code** | Generated EduMachine assembly, each instruction annotated with the TAC it came from, plus register and spill counts. |
| **Output** | What the program printed when the generated code ran on the virtual machine, and the final value of every variable. |
| **History** | Recent compilations; click one to load it back into the editor. |

Diagnostics are grouped by phase, colour-coded, and clickable to jump to the
line. Every one carries a hint.

---

## The five optimizations

All run to a fixed point and can be toggled individually in the GUI.

| Pass | Example |
|---|---|
| Constant folding | `t1 = 2 * 3` → `t1 = 6` |
| Constant propagation | `x = 5; y = x + 1` → `y = 5 + 1` |
| Algebraic simplification | `x * 1` → `x`, `x + 0` → `x`, `x - x` → `0` |
| Common subexpression elimination | the second `b * c` reuses the first result |
| Dead code elimination | unread temporaries and unreachable code removed |

Three refusals are as important as the rewrites, and each has a test:

* **Division by zero is never folded.** The type checker rejects a literal
  `x / 0`, but constant propagation can manufacture one it never saw
  (`int z = 0; y = 10 / z;`). The folder leaves it for the runtime.
* **`x / x` is never simplified to `1`** — it is undefined when `x` is zero.
* **Stores to declared variables are never removed.** Only temporaries and
  unreachable code are dead-code-eliminated; see
  [docs/architecture.md §5](docs/architecture.md).

### Why you can trust them

Every valid program is executed **three ways** — unoptimized TAC through an
interpreter, optimized TAC through the same interpreter, and the generated
machine code on the virtual machine — and all three must produce identical
output and identical final variable values. This runs over every built-in
example, at five register budgets, under all 32 combinations of the five
passes.

That check found both real bugs in this project during development. The server
performs it live too and reports `executionsAgree` on every run.

---

## Testing

```bash
./scripts/test.sh                    # C++ suite + frontend suite
./scripts/build.sh --asan && ./scripts/test.sh --asan   # ASan + UBSan
```

**317 C++ tests** and **23 frontend tests**, covering every token class, every
lexical / syntax / semantic error, golden IR and target-code listings, each
optimization pass alone and combined, the live REST API over a real socket, and
a fuzz suite of ~900 random and pathological inputs — each under a wall-clock
budget, so a hang fails rather than stalls.

The full plan, including what is deliberately *not* covered, is in
**[docs/test-plan.md](docs/test-plan.md)**.

---

## Project layout

```
educational-compiler/
├── CMakeLists.txt              warning policy, options, sanitizers
├── cmake/embed_examples.cmake  compiles backend/examples/*.edu into the binary
├── docs/
│   ├── grammar.md              EBNF, precedence, type rules, decisions
│   ├── architecture.md         diagrams, the EduMachine ISA, build notes
│   ├── api.md                  REST endpoints and JSON schemas
│   └── test-plan.md            what is verified and how
├── backend/
│   ├── include/compiler/       one header per phase
│   ├── src/                    the engine (no JSON, no HTTP)
│   ├── server/                 Crow routes, CORS, static serving, history
│   ├── tools/educc.cpp         command-line driver
│   ├── examples/*.edu          27 sample programs, valid and deliberately broken
│   └── tests/                  10 test binaries
├── frontend/
│   └── src/components/         Editor, tabs, tables, tree, diff, panels
└── scripts/                    build / test / run-dev, for sh, bat and ps1
```

### The dependency rule

`educ_core` — the compiler — depends on nothing but the C++ standard library.
It has no idea JSON or HTTP exist. All serialization lives in one file,
`serialize.cpp`, and the HTTP layer sits above that.

That is why the whole test suite can exercise every phase without starting a
server, and why the CLI and the web server share one engine with no
duplication.

---

## Where to start reading

Each header opens with an explanation of the compiler concept it implements,
not just of the code:

1. **`backend/include/compiler/parser.hpp`** — why one function per precedence
   level, and how panic-mode recovery works.
2. **`backend/include/compiler/symbol_table.hpp`** — the scope stack, and why
   this one keeps a history of closed scopes.
3. **`backend/include/compiler/tac.hpp`** — why an IR exists at all, and how
   quadruples and triples are derived from one list.
4. **`backend/include/compiler/optimizer.hpp`** — the five passes, why they run
   to a fixed point, and three correctness traps worth understanding.
5. **`backend/include/compiler/codegen.hpp`** — the register allocator, and the
   exact reason `a = b + c * d` compiles to four instructions instead of six.

---

## Bonus items

All of the specification's optional items are implemented: the control-flow
graph, the TAC interpreter, the target-code virtual machine with program output
and final variable values, and the SQLite-backed compile history.

Two deliberate substitutions, both explained in
[docs/architecture.md §6](docs/architecture.md):

* The editor is a textarea with a line-number gutter and squiggly error
  underlines rather than Monaco or CodeMirror, which keeps the dependency list
  short.
* The CFG view is a block list with edge labels rather than a laid-out graph.

Known limitations are listed in the same section.

---

## Licence

Written as a Compiler Design course project. Use it freely for teaching and
learning.

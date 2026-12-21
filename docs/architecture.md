# Architecture

This document covers the system layout, the data flow through the compiler, the
EduMachine instruction set, the build configuration, and the decisions and
limitations worth knowing about.

See also: [grammar.md](grammar.md) for the language, [api.md](api.md) for the
REST schemas, [test-plan.md](test-plan.md) for what is verified and how.

---

## 1. System architecture

```mermaid
graph TD
    subgraph Browser
        GUI["React + Vite GUI<br/>(renders only; compiles nothing)"]
    end

    subgraph "Backend process (C++17)"
        REST["Crow REST API<br/>/api/compile, /api/tokens, ..."]
        SER["serialize.cpp<br/>(the only JSON-aware file)"]
        PIPE["pipeline.cpp<br/>(phase order + error policy)"]

        subgraph "educ_core (no JSON, no HTTP)"
            LEX["Lexer"]
            PAR["Parser"]
            SEM["Semantic analyzer<br/>+ Symbol table"]
            IR["IR generator<br/>TAC / quads / triples"]
            CFG["CFG builder"]
            OPT["Optimizer<br/>5 passes to a fixed point"]
            CG["Code generator<br/>register allocator"]
            VM["EduMachine VM"]
            INT["TAC interpreter"]
        end

        HIST["History<br/>(SQLite, optional)"]
    end

    GUI -->|"HTTP + JSON"| REST
    REST --> SER
    SER --> PIPE
    PIPE --> LEX --> PAR --> SEM --> IR --> CFG --> OPT --> CG --> VM
    IR -.->|"cross-check"| INT
    VM -.->|"must agree"| INT
    REST --> HIST
    SER -->|"CompileResult as JSON"| GUI
```

The **dependency rule** is the important part: `educ_core` depends on nothing
but the C++ standard library. It has no idea JSON or HTTP exist. Serialization
lives entirely in `serialize.cpp`, and the HTTP layer sits above that. This is
what lets the full test suite exercise every phase without starting a server,
and it is why `educc` (the CLI) and `educ_server` can share one engine.

---

## 2. Compilation flow

```mermaid
flowchart LR
    SRC["Source text"] --> LEX["Lexer"]
    LEX -->|tokens| PAR["Parser"]
    PAR -->|AST| SEM["Semantic analysis"]
    SEM -->|"typed AST +<br/>symbol table"| IR["IR generation"]
    IR -->|"TAC"| OPT["Optimizer"]
    OPT -->|"optimized TAC"| CG["Code generation"]
    CG -->|"target code"| OUT["GUI"]

    LEX -. "lexical errors" .-> ERR["Diagnostics"]
    PAR -. "syntax errors" .-> ERR
    SEM -. "semantic errors<br/>+ warnings" .-> ERR
    ERR --> OUT

    IR --> QT["Quadruples<br/>Triples<br/>CFG"] --> OUT
    OPT --> LOG["Change log<br/>+ statistics"] --> OUT
    CG --> RUN["Virtual machine"] --> OUT
```

### Error policy

| Error class | Pipeline stops after | Still returned to the GUI |
|---|---|---|
| Lexical | lexing | tokens |
| Syntax | parsing | tokens, partial AST |
| Semantic | semantic analysis | tokens, AST, symbol table |
| none | runs to the end | everything |

Warnings never stop anything. The reasoning behind each choice is in
[grammar.md §4.3](grammar.md).

---

## 3. The EduMachine target

A deliberately small register machine: enough to show register allocation,
spilling and conditional branching without the noise of a real ISA.

### 3.1 Machine model

| Component | Description |
|---|---|
| Registers | `R1` … `RN` (N configurable, default 4), each holding a typed value |
| Memory | flat and name-addressed — variables and spilled temporaries |
| Flag register | set by `CMP`, read by the conditional jumps |
| Program counter | implicit |

Values are typed (`int`, `float`, `char`, `bool`) rather than raw words. A real
machine would not work this way, but it keeps the VM short and lets the
generated code be read without tracking widths.

### 3.2 Instruction set

Operand notation: `Rd`/`Rs` = register, `mem` = a variable or temporary,
`#imm` = an immediate, `src` = any of register / mem / immediate, `L` = label.

| Instruction | Effect |
|---|---|
| `LOAD Rd, mem` | `Rd ← mem` |
| `LOADI Rd, #imm` | `Rd ← imm` |
| `STORE mem, Rs` | `mem ← Rs` |
| `MOV Rd, Rs` | `Rd ← Rs` |
| `ADD Rd, src` | `Rd ← Rd + src` |
| `SUB Rd, src` | `Rd ← Rd - src` |
| `MUL Rd, src` | `Rd ← Rd * src` |
| `DIV Rd, src` | `Rd ← Rd / src` (traps on zero) |
| `MOD Rd, src` | `Rd ← Rd % src` (traps on zero, ints only) |
| `NEG Rd` | `Rd ← -Rd` |
| `NOT Rd` | `Rd ← !Rd` (logical, yields 0 or 1) |
| `CVTF Rd` | `Rd ← (float) Rd` |
| `CMP Rd, src` | set the flag register from `Rd` against `src` |
| `SETLT/SETLE/SETGT/SETGE/SETEQ/SETNE Rd` | `Rd ← 0 or 1` from the flags |
| `JMP L` | jump |
| `JZ Rs, L` | jump if `Rs` is zero/false |
| `JNZ Rs, L` | jump if `Rs` is non-zero/true |
| `JLT/JLE/JGT/JGE/JEQ/JNE L` | jump on the flags from the last `CMP` |
| `PRINT Rs` | emit `Rs` to the program's output |
| `HALT` | stop |
| `L:` | label |

`LOAD`, `LOADI`, `STORE` and `MOV` do **not** disturb the flag register, so a
spill may be inserted between a `CMP` and its conditional jump.

The ALU instructions take one memory or immediate operand directly, x86-style.
That is what keeps `t = c * d` down to `LOAD R1, c` + `MUL R1, d` instead of
needing a second load.

### 3.3 Register allocation

A classic descriptor-based allocator keeping two tables: which value each
register holds, and where each value currently lives. For
`result = arg1 op arg2` it prefers, in order:

1. a register already holding `arg1` whose value dies at this instruction —
   the result overwrites it, costing no `LOAD` and no `STORE`;
2. for a **commutative** operator, a register already holding `arg2` that dies
   here — swap the operands and apply case 1;
3. any free register, with a `LOAD`;
4. none free — spill the value whose next use is furthest away, then case 3.

Case 2 is what produces the specification's acceptance example in exactly four
instructions:

```
TAC                 Target code
t1 = c * d          LOAD  R1, c
t2 = b + t1         MUL   R1, d
a  = t2             ADD   R1, b        <- t1 is in R1, dies here, '+' commutes
                    STORE a, R1
```

A textbook allocator that always loads `arg1` first emits six.

**Block boundaries.** Register state is cleared at the start of every basic
block, and dirty registers are flushed to memory at its end. Control can enter
a block from anywhere, so no assumption about register contents survives a
label.

**The subtle part.** When a temporary is stored into a variable, the register
then holds a value that is *both* of them. The descriptor can name only one, and
naming the wrong one loses a value: relabelling the register as the variable
makes a later read of the temporary load from a memory slot nothing ever wrote.
The source therefore keeps the register while it is still live. This was a real
bug, caught by the interpreter-versus-VM equivalence test; there is a named
regression test for it.

### 3.4 The comparison peephole

TAC materializes a comparison into a boolean and branches on it separately. When
that temporary feeds only the immediately following branch, the generator fuses
the pair:

```
t1 = a > 0          CMP  R1, #0
ifFalse t1 goto L1  JLE  L1
```

This is why the ISA has `JLT`/`JGE`/… at all. It can be switched off
(`fuseComparisons: false`), and the equivalence tests run both ways.

---

## 4. Build configuration

### 4.1 Dependencies

| Dependency | Version | How it is obtained |
|---|---|---|
| nlohmann/json | v3.11.3 | `FetchContent`, normal `add_subdirectory` |
| Asio (standalone) | asio-1-30-2 | `FetchContent`, headers only |
| Crow | v1.3.5 | `FetchContent`, headers only |
| GoogleTest | v1.15.2 | `FetchContent` |
| SQLite amalgamation | 3.55.0 | `FetchContent`, compiled as its own target |

### 4.2 The Crow / Asio problem, and the working configuration

Crow and Asio are header-only, but **Crow's own `CMakeLists.txt` runs
`find_package(Asio)`**, which fails on any machine without a system-installed
Asio — which is most machines. Letting `FetchContent_MakeAvailable` call
`add_subdirectory` on Crow therefore breaks the configure step.

The fix used here is `SOURCE_SUBDIR` pointing at a directory that contains no
`CMakeLists.txt`:

```cmake
FetchContent_Declare(crow
    GIT_REPOSITORY https://github.com/CrowCpp/Crow.git
    GIT_TAG        v1.3.5
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  no-cmake-here)     # sources are fetched, add_subdirectory is skipped
FetchContent_MakeAvailable(crow)
```

CMake ≥ 3.18 skips `add_subdirectory()` when the `SOURCE_SUBDIR` has no
`CMakeLists.txt`, so the sources are downloaded and nothing is configured. The
headers are then wired up by hand:

```cmake
add_library(educ_http INTERFACE)
target_include_directories(educ_http SYSTEM INTERFACE
    ${asio_SOURCE_DIR}/asio/include
    ${crow_SOURCE_DIR}/include)
target_compile_definitions(educ_http INTERFACE ASIO_STANDALONE)
target_link_libraries(educ_http INTERFACE Threads::Threads)
```

`CROW_USE_BOOST` is never set, so Crow uses standalone Asio. On Windows,
`_WIN32_WINNT=0x0601`, `WIN32_LEAN_AND_MEAN` and `NOMINMAX` are defined and
`ws2_32`/`mswsock` are linked. The project requires **CMake 3.19 or newer**.

### 4.3 Warnings and sanitizers

One interface target carries the policy so every target opts in identically.

* GCC/Clang: `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
  -Wold-style-cast -Wnon-virtual-dtor -Wcast-align -Woverloaded-virtual
  -Wdouble-promotion -Wformat=2`
* MSVC: `/W4 /permissive- /utf-8 /bigobj`
* `-DEDUC_WARNINGS_AS_ERRORS=ON` promotes all of them to errors.
* `-DEDUC_ENABLE_SANITIZERS=ON` adds ASan + UBSan (ASan only on MSVC).

Third-party code is excluded: SQLite compiles with warnings off, and Crow,
Asio, json and GoogleTest headers are included with `SYSTEM`.

### 4.4 Examples are compiled in, not read from disk

`backend/examples/*.edu` are the source of truth for the sample programs, but a
server that reads them at run time depends on its working directory.
`cmake/embed_examples.cmake` turns them into a generated C++ source file at
build time, parsing the `// title:` and `// description:` header lines. Adding
an example is: drop in a `.edu` file, rebuild.

---

## 5. Design decisions

Language-level choices (strict `bool` conditions, `float`→`int` as an error,
and so on) are recorded in [grammar.md §4.3](grammar.md). The ones that shaped
the implementation:

1. **Leaves get no temporaries.** A variable and a constant are already
   addresses, so neither needs `t = x` first. Without this the canonical
   `a = b + c * d` translation would be five instructions instead of three.

2. **User variables are live at program exit.** Dead-code elimination removes
   only temporaries and unreachable code. EduLang has no function boundary that
   would make a store to a declared variable provably dead, and the GUI reports
   final variable values — deleting a "dead" store would visibly change the
   program's observable result and break the equivalence tests.

3. **Trapping instructions are never deleted.** A division whose result is
   unused is kept, because removing it would remove a runtime error that the
   unoptimized program would have raised.

4. **Division by zero is never folded.** The semantic analyzer rejects a
   *literal* `x / 0`, but constant propagation can manufacture one it never
   saw (`int z = 0; y = 10 / z;`). The folder refuses and leaves the division
   for the runtime.

5. **`x / x` is not simplified to 1.** It is undefined when `x` is zero, so the
   rewrite would not preserve semantics. `x - x → 0` *is* applied, because it
   holds for every value.

6. **Propagation and CSE are block-local.** Both reset at every basic-block
   entry. Carrying facts across a label would be wrong, because control may
   arrive from elsewhere.

7. **Shadowed variables are renamed in the IR.** Scoping is a front-end
   concept; once the AST is resolved every later phase works with flat names, so
   a shadowing declaration becomes `x.2`. Without this, two different variables
   would share one storage location.

8. **Three executions must agree.** Unoptimized TAC (interpreter), optimized
   TAC (interpreter) and target code (VM) are all run and compared on every
   valid example. This is what turns "the optimizer looks right" into "the
   optimizer is verified", and it is how both real bugs found during
   development were caught.

9. **Errors carry hints.** Every diagnostic has a student-facing suggestion.
   For a teaching compiler the error messages are the product.

---

## 6. Known limitations

* **`print` of a `float` uses six decimal places with trailing zeros trimmed.**
  One shared formatter is used by the interpreter and the VM so their outputs
  can be compared as strings; it is not configurable.
* **The uninitialized-variable check is flow-insensitive.** It marks a variable
  initialized as soon as the walk passes any assignment to it, wherever that
  assignment sits. It can therefore be wrong in both directions, which is
  exactly why it reports a warning rather than an error.
* **No cross-block (global) optimization.** Constant propagation and CSE stop
  at block boundaries. Real dataflow analysis over the CFG would go further; the
  CFG is built and exposed, so it is the natural next extension.
* **Floating point is `double` throughout**, including for `float`. EduLang has
  one floating type, so there is nothing to distinguish.
* **The editor is a textarea with a gutter**, not Monaco or CodeMirror. It has
  line numbers, tab support and squiggly error underlines positioned from the
  compiler's line/column data; it has no syntax highlighting while typing.
* **The CFG view is a block list with edge labels**, not a laid-out graph. Each
  block shows its instructions, successors and predecessors, and unreachable
  blocks are marked, but there is no arrow drawing.
* **Register values in the VM are typed**, where real hardware would hold raw
  words. This hides nothing a student needs for register allocation and makes
  the generated code readable.
* **Expression trees are capped at 200 levels deep and statements at 200 levels
  of nesting.** Past that the parser reports "nested too deeply" rather than
  building a tree that later phases cannot walk. Note that the limit is on
  DEPTH, not size: an expression with hundreds of terms is fine as long as it
  does not nest. This matters more than it looks -- a left-associative chain
  like `1 + 1 + 1 + ...` is parsed by a loop, so no recursion guard sees it,
  but it builds a tree as deep as the chain is long, and type checking, IR
  generation, serialization and the destructor all walk that tree recursively.
  Windows gives a thread a 1 MB stack against Linux's 8 MB, so a 2000-term
  expression parsed happily on Linux and crashed on Windows. The executables
  are additionally linked with an 8 MB stack on both MSVC and MinGW.

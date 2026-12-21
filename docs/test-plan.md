# Test plan

A compiler is a program whose output is another program, so "it ran without
crashing" proves almost nothing. This plan sets out what is verified, how, and
— for the parts that cannot be unit-tested directly — what stands in for a
proof.

Run everything with `./scripts/test.sh` (or `scripts\test.bat`).

---

## 1. The central idea: three executions must agree

The strongest guarantee in the project is not any single assertion; it is that
the same program is executed three independent ways and the answers are
required to match:

```
source ─┬─> TAC ──────────────> interpreter ──> output A
        ├─> optimized TAC ────> interpreter ──> output B
        └─> target code ──────> virtual machine ──> output C
```

"Match" means both the printed output **and** the final value of every declared
variable. This single check verifies the optimizer and the register allocator
at once: a pass that changes meaning, or a mis-assigned register, shows up
immediately as a wrong answer rather than as code that merely looks odd.

It is applied:

* to a hand-written corpus of representative programs (`test_optimizer.cpp`,
  `test_codegen.cpp`);
* to **every valid built-in example**, at register budgets 1, 2, 3, 4 and 8
  (`test_robustness.cpp`);
* to every valid example under **all 32 combinations** of the five optimization
  passes (`test_robustness.cpp`);
* with comparison fusion on and off (`test_codegen.cpp`);
* and at run time by the server itself, which reports `executionsAgree` in
  every `/api/compile` response that ran the program.

Both genuine bugs found while building this project were caught here, not by a
unit test:

1. **CSE invalidated the entry it had just inserted** — an instruction's own
   result name wiped the available-expression entry it had just recorded, so
   common subexpressions were never actually reused.
2. **Storing a temporary into a variable lost the temporary** — the register
   descriptor was relabelled as the variable, so a later read of the still-live
   temporary loaded from a memory slot nothing had written.

Both now have named regression tests.

---

## 2. Coverage by phase

### 2.1 Lexer — `test_lexer.cpp`

| What | How |
|---|---|
| Every token class | one test per class: keywords, identifiers, int / float / char / bool / string literals, every operator, every separator, EOF |
| Maximal munch | `==` vs `=`, `<=` vs `<`, `!=` vs `!`, and that whitespace blocks the munch |
| Comments | line, block, multi-line (line counting), comment markers inside a string |
| Positions | 1-based line and column, tab stops, token length |
| Every lexical error | invalid character (`@ # $ ? ~ \``), lone `&` / `\|`, malformed numbers (`1.2.3`, `12abc`, `12.`), empty / multi-character / unterminated char literal, unterminated string, unterminated block comment, unknown escape |
| Recovery | several lexical errors reported in one run; scanning continues past a bad character |
| Robustness | 5 000 invalid characters; embedded NUL bytes |

### 2.2 Parser — `test_parser.cpp`

| What | How |
|---|---|
| Precedence | each adjacent pair, plus the full ladder `a \|\| b && c == d < e + f * -g` checked node by node |
| Associativity | `-` and `/` left, `=` and unary right |
| Parentheses | override grouping and create no AST node |
| Every statement form | declaration (single, initialized, multiple declarators, all four types), block, empty block, if, if/else, dangling else, while, while with empty body, for (declaration init, expression init, all clauses empty), print, assignment |
| Every syntax error | missing `;`, missing `)`, missing `}`, unexpected `}`, missing expression, missing identifier, missing `(` after `if`, assignment to a non-variable |
| Panic-mode recovery | several syntax errors in one run; valid statements after a broken one survive; recovery inside a block does not swallow the closing brace |
| Termination | 15 garbage inputs, each under a 2 s budget; 500-deep parens and braces rejected rather than crashing; **every prefix** of a nested program |

### 2.3 Semantic analysis — `test_semantic.cpp`

One test per rule in [grammar.md §4.5](grammar.md): undeclared variable (read
and write), variable used in its own initializer, duplicate declaration (same
statement and separate statements), every type-mismatch shape, arithmetic on
`bool` / `char`, logical operators on non-`bool`, `!` on non-`bool`, unary `-`
on `bool`, `%` on non-`int`, non-`bool` condition for `if` / `while` / `for`,
and division or modulo by a literal zero.

Also verified: type annotations reach the AST (IR generation depends on them),
symbol-table contents including **closed scopes**, distinct and aligned
offsets, use counts, shadowing, scope escape, and that every diagnostic carries
a hint.

**Error cascades** get their own tests: one undeclared name must produce
exactly one error, not three.

### 2.4 IR, CFG and interpreter — `test_ir.cpp`

| What | How |
|---|---|
| The canonical translation | `a = b + c * d` produces exactly `t1 = c * d`, `t2 = b + t1`, `a = t2` |
| Leaves get no temporaries | checked directly |
| Casts | widening inserted where needed, folded for literals, absent when both operands are `int` |
| Control flow | golden instruction listings for if, if/else, while, for |
| Short-circuit | golden listings for `&&` and `\|\|`, **plus** a behavioural test: `z > 0 && 10 / z > 1` must not divide by zero |
| Quadruples / triples | same length as the instruction list; golden values; triples really use `(n)` index references; jump targets stay labels |
| CFG | straight-line code is one block; if/else is four; a loop has a back edge; an unconditional jump has no fallthrough; predecessors recorded; unreachable blocks detected |
| Interpreter | arithmetic, integer vs float division, all four print types, while, for, nested control flow, final variable values, defaults for undeclared-but-unwritten variables, shadowing, division and modulo by zero at run time, and the step limit |

### 2.5 Optimizer — `test_optimizer.cpp`

Each pass is tested **in isolation** (every other pass disabled) so a rewrite
can be attributed, then all five are tested together.

* **Constant folding**: each arithmetic operator, float arithmetic, relational
  and equality folding, unary folding; and the two refusals — division and
  modulo by a zero that propagation created.
* **Constant propagation**: substitution; **stopping at block boundaries**;
  invalidation on redefinition; never rewriting a jump target.
* **Algebraic simplification**: all nine identities; `x / x` deliberately *not*
  simplified; comparisons left alone.
* **Strength reduction**: off by default, rewrites `x * 2` when enabled.
* **CSE**: reuse; invalidation when an operand is redefined; not reaching
  across basic blocks; division excluded because it can trap.
* **DCE**: unused temporaries removed; `print` kept; **stores to declared
  variables never removed**; unreachable code removed; redundant jumps removed;
  a division kept even when its result is unused.
* **The driver**: passes feed each other to a fixed point; statistics; only
  passes that actually changed something are reported; disabled passes do
  nothing; pass names round-trip; empty input.

### 2.6 Code generation and VM — `test_codegen.cpp`

| What | How |
|---|---|
| The acceptance example | `a = b + c * d` produces exactly `LOAD R1,c; MUL R1,d; ADD R1,b; STORE a,R1`, with 1 register and 0 spills |
| TAC mapping | every instruction carries its source TAC as a comment |
| Instruction selection | immediates, one memory operand per ALU instruction, every arithmetic opcode, unary operators, `CVTF`, `HALT` |
| Comparison fusion | `CMP` + the right conditional jump for all six comparisons; `SETcc` when the boolean is also stored; fusion can be disabled |
| Allocation | spilling under a tight budget; the register budget is never exceeded, for budgets 1 through 8; variables stored before a block ends |
| VM | arithmetic, all print types, final variable values, spilled temporaries excluded from the variable listing, division by zero, step limit |
| Regressions | the two named bugs from §1 |

### 2.7 Pipeline — `test_pipeline.cpp`

The error policy, stage by stage: a lexical error stops before parsing but
returns tokens; a syntax error stops before semantics but returns the partial
AST; a semantic error returns the symbol table; warnings stop nothing.
Also timings, option handling, the oversize guard, the empty program, and:

* every built-in example is non-empty and carries a title and description;
* **every example named `…error…` must fail to compile**, and every other
  example must compile, run, and have its two executions agree;
* each optimization example really triggers the pass it demonstrates;
* `18-everything.edu` triggers all five.

That last group is what stops an example from quietly rotting into a program
that no longer shows what its description claims.

### 2.8 Serialization — `test_serialize.cpp`

Every field documented in [api.md](api.md) is asserted present, with the right
shape and the documented string values: token categories, AST node roles and
types, symbol-table records including the shadowing flag, instruction operands,
CFG blocks, the optimization log and statistics, target instructions, execution
results, and diagnostics. Plus a JSON round-trip, option parsing (including
nonsense values being ignored rather than fatal), and that every example
serializes without throwing.

### 2.9 REST API — `test_server.cpp`

An **integration** test in the real sense: it starts the actual Crow server on
a loopback port in a background thread and talks to it over a real TCP socket
with a small hand-written HTTP client.

Covered: health; CORS headers; the `OPTIONS` preflight; examples; `/api/compile`
for a valid program, for a program with errors (200 with `success:false`), with
options and with a selected pass list; the three phase-specific endpoints and
where each stops; history recording and retrieval; static serving and the
"frontend not built" message; **path traversal refused**; every bad-request
shape (malformed JSON, empty body, missing / non-string `source`, non-object
body, empty source, oversize source, unknown route); seven garbage payloads
with the server still alive afterwards; and eight concurrent compiles.

If the sandbox has no loopback networking the tests **skip** rather than fail,
so a restricted CI does not produce a false red.

### 2.10 Robustness and fuzz — `test_robustness.cpp`

| What | Scale |
|---|---|
| Random printable bytes | 300 inputs |
| Random bytes including control characters | 200 inputs |
| Random token soup | 400 inputs built from the real token alphabet |
| Truncation | every 7th prefix of every built-in example |
| Pathological shapes | 18 cases: 2 000-deep parens and braces (balanced and not), 2 000 unary operators, 5 000 semicolons, 5 000-character identifiers and numbers, 20 000-character comments and strings, 300-deep nested ifs and blocks, a 2 000-term expression |
| Diagnostic flooding | 20 000 bad characters must produce a bounded number of diagnostics |
| Loop termination | five infinite loops, each stopped by the step limit |

Every case runs with a 3 s wall-clock budget, so a hang fails the suite instead
of stalling it.

### 2.11 Frontend — Vitest + React Testing Library

`TokenTable`, `ErrorPanel` and `OptimizerDiff`, 23 tests: empty states, row and
group counts, category colour classes, grouping by phase, hint rendering,
warning-versus-error styling, click-to-jump callbacks, keyboard reachability,
the diff marking added / removed / unchanged lines, the change log, removals
rendered as removals, applied-pass pills, and the optimization-disabled state.

---

## 3. Memory safety and undefined behaviour

```bash
./scripts/build.sh --asan
./scripts/test.sh --asan
```

Builds everything with `-fsanitize=address,undefined
-fno-sanitize-recover=all` and runs the entire suite. The project is expected
to be clean; at the time of writing all 317 tests pass with zero findings.

The fuzz tests matter most here: random input through the sanitized binary is
what would surface an out-of-bounds read in the lexer or a stale pointer in the
symbol table.

---

## 4. Warnings

The build is expected to be **warning-free** under
`-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
-Wold-style-cast -Wnon-virtual-dtor -Wcast-align -Woverloaded-virtual
-Wdouble-promotion -Wformat=2` (GCC/Clang) and `/W4 /permissive-` (MSVC).

```bash
cmake -B build -DEDUC_WARNINGS_AS_ERRORS=ON && cmake --build build
```

Third-party code is excluded: SQLite compiles with warnings off, and Crow,
Asio, nlohmann/json and GoogleTest are included as SYSTEM headers.

---

## 5. What is *not* covered

Honesty is more useful than a coverage number:

* **No end-to-end browser test.** The GUI's components are unit-tested and the
  API is integration-tested, but nothing drives a real browser against a
  running stack in CI.
* **No property-based testing of the optimizer.** The equivalence checks run
  over a fixed corpus and all 32 pass combinations, not over generated
  programs. A generator for random *valid* EduLang programs is the single
  highest-value addition this suite could get.
* **No performance regression tests.** Phase timings are measured and reported,
  but nothing fails if a phase gets slower.
* **Windows is not covered by automated tests here.** The CMake is written for
  MSVC and MinGW and the Windows-specific definitions are in place, but the
  suite in this repository was run on Linux with GCC 13. `scripts\test.bat`
  runs the same tests on Windows.
* **The uninitialized-variable warning is flow-insensitive** and is tested as
  such — the tests assert the behaviour that is implemented, not an idealized
  version of it.

---

## 6. Test inventory

| Binary | Area |
|---|---|
| `test_lexer` | scanner |
| `test_parser` | grammar, precedence, recovery |
| `test_semantic` | scopes, types, diagnostics |
| `test_ir` | TAC, quadruples, triples, CFG, interpreter |
| `test_optimizer` | five passes, fixed point, semantic preservation |
| `test_codegen` | instruction selection, register allocation, VM |
| `test_pipeline` | phase order, error policy, built-in examples |
| `test_serialize` | JSON schemas |
| `test_robustness` | fuzz, truncation, pathological input |
| `test_server` | the live REST API |
| Vitest | React components |

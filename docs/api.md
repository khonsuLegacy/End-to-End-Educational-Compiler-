# REST API reference

The backend listens on `0.0.0.0:8080` by default and speaks JSON everywhere.
Every response carries permissive CORS headers so the Vite dev server on
`:5173` can call it directly; a preflight `OPTIONS` is answered with `204`.

All schemas below are produced by `backend/src/serialize.cpp` and are covered
by `backend/tests/test_serialize.cpp` and `backend/tests/test_server.cpp`, so
this document and the implementation cannot quietly drift apart.

---

## Status codes

| Code | Meaning |
|---|---|
| `200` | The request was understood. **A program with compile errors is still a 200** — the request succeeded, the compilation did not. Check `success`. |
| `400` | The request itself is wrong: malformed JSON, body that is not an object, missing or non-string `source`, empty `source`, bad query parameter. |
| `404` | No such route, or a static asset that does not exist. |
| `413` | The body or the source exceeds the size limit (100 KB by default). |
| `500` | An internal compiler error. This is a bug; the response says so. |

Error responses look like:

```json
{
  "success": false,
  "error": "Missing required field \"source\" (a string)",
  "hint": "Send {\"source\": \"print(1);\"}."
}
```

---

## `GET /api/health`

```json
{
  "status": "ok",
  "version": "1.0.0",
  "language": "EduLang",
  "features": {
    "history": true,
    "historyBackend": "sqlite",
    "frontend": true
  }
}
```

`features.frontend` reports whether `frontend/dist/index.html` exists, so the
GUI can tell a production deployment from a dev-server session.

---

## `POST /api/compile`

The whole pipeline. This is the endpoint the GUI uses.

### Request

```json
{
  "source": "int a; int b = 2; int c = 3; int d = 4; a = b + c * d; print(a);",
  "options": {
    "optimize": true,
    "passes": ["constant-folding", "dead-code-elimination"],
    "runProgram": true,
    "registers": 4,
    "fuseComparisons": true
  }
}
```

| Option | Type | Default | Meaning |
|---|---|---|---|
| `optimize` | bool | `true` | Run the optimizer at all. |
| `passes` | string[] | *(all)* | **Only** these passes run. Omit the field to run them all. |
| `runProgram` | bool | `false` | Execute the generated code on the VM. |
| `registers` | int | `4` | Size of the register pool, clamped to 1–16. |
| `fuseComparisons` | bool | `true` | Fuse a comparison with the branch that consumes it. |

Pass names, with short aliases accepted:

| Canonical | Alias |
|---|---|
| `constant-folding` | `folding` |
| `constant-propagation` | `propagation` |
| `algebraic-simplification` | `algebraic` |
| `common-subexpression-elimination` | `cse` |
| `dead-code-elimination` | `dce` |
| `strength-reduction` | `strength` |

Unknown option values are ignored rather than rejected, so an older GUI never
breaks against a newer server.

### Response

```jsonc
{
  "success": true,
  "stageReached": "complete",     // none|lexing|parsing|semantic|ir|optimization|codegen|execution|complete
  "diagnostics": [ /* see below */ ],
  "diagnosticCounts": { "errors": 0, "warnings": 0 },

  "tokens": [ /* see below */ ],
  "ast": { /* see below */ },      // null when lexing failed
  "symbolTable": { "symbols": [...], "scopes": [...], "totalBytes": 16 },

  "tac": [ /* instructions */ ],
  "tacText": "    t1 = c * d\n    t2 = b + t1\n    a = t2\n",
  "quadruples": [...],
  "triples": [...],
  "cfg": { "blocks": [...] },

  "optimizedTac": [...],
  "optimizedTacText": "...",
  "optimizedCfg": { "blocks": [...] },
  "optimizationLog": [...],
  "optimizationStats": {...},
  "appliedPasses": ["constant-folding"],

  "targetCode": {...},

  "executed": true,                // the next three only when runProgram was set
  "execution": {...},
  "tacExecution": {...},
  "executionsAgree": true,

  "timings": [ { "phase": "lexer", "milliseconds": 0.02, "ran": true, "ok": true } ],
  "totalMilliseconds": 0.31
}
```

#### `diagnostics[]`

```json
{
  "kind": "semantic",
  "severity": "error",
  "message": "Undeclared variable 'ghost'",
  "line": 2,
  "column": 7,
  "length": 5,
  "hint": "Did you forget to declare 'ghost', as in 'int ghost;'?"
}
```

`kind` is `lexical` | `syntax` | `semantic` | `internal`; `severity` is `error`
| `warning`. Diagnostics are sorted by source position. `length` is how many
characters to underline.

#### `tokens[]`

```json
{
  "index": 0,
  "type": "KwInt",
  "category": "KEYWORD",
  "lexeme": "int",
  "line": 1,
  "column": 1,
  "length": 3
}
```

`category` is the textbook class (`KEYWORD`, `IDENTIFIER`, `INT_LITERAL`,
`FLOAT_LITERAL`, `CHAR_LITERAL`, `BOOL_LITERAL`, `STRING_LITERAL`, `OPERATOR`,
`SEPARATOR`, `EOF`, `INVALID`). `type` is the fine-grained name the parser uses.

#### `ast`

A recursive tree, ready to render:

```json
{
  "id": 1,
  "kind": "BinaryOp",
  "label": "+",
  "type": "int",
  "line": 10,
  "column": 7,
  "role": "right",
  "children": [ ... ]
}
```

`type` is present only after semantic analysis, so the GUI can tell "int" from
"not analyzed yet". `role` names a child's position (`condition`, `then`,
`else`, `init`, `update`, `body`, `left`, `right`, `value`). Branch nodes also
carry `scopeId`; identifiers and assignments carry `symbolId`.

#### `symbolTable`

```json
{
  "symbols": [{
    "id": 0, "name": "x", "irName": "x.1", "type": "int",
    "scopeId": 1, "scopeLevel": 1, "line": 4, "column": 9,
    "initialized": true, "offset": 4, "size": 4, "useCount": 2,
    "shadowed": true
  }],
  "scopes": [{ "id": 0, "level": 0, "parentId": -1, "line": 1, "column": 1,
               "description": "global" }],
  "totalBytes": 12
}
```

Closed scopes stay in the list — the GUI shows the whole program's symbols, not
just the ones in scope at the end. `irName` differs from `name` only for a
shadowing declaration.

#### `tac[]`

```json
{
  "index": 3,
  "op": "Mul",
  "symbol": "*",
  "text": "t1 = c * d",
  "result": { "kind": "temp", "text": "t1", "name": "t1", "type": "int" },
  "arg1":   { "kind": "var",  "text": "c",  "name": "c",  "type": "int", "symbolId": 1 },
  "arg2":   { "kind": "var",  "text": "d",  "name": "d",  "type": "int", "symbolId": 2 },
  "type": "int",
  "line": 10,
  "column": 11
}
```

An operand is `null` when absent. `kind` is `temp` | `var` | `int` | `float` |
`char` | `bool` | `label`.

#### `quadruples[]` and `triples[]`

```json
{ "index": 3, "op": "*", "arg1": "c", "arg2": "d", "result": "t1" }
{ "index": 4, "op": "+", "arg1": "b", "arg2": "(3)" }
```

Both are derived from the same instruction list, so they always agree. A
triple has no result column: `(3)` refers to the result of triple 3.

#### `cfg`

```json
{
  "blocks": [{
    "id": 0, "label": "", "first": 0, "last": 4,
    "successors": [1], "predecessors": [],
    "reachable": true,
    "instructions": [{ "index": 0, "text": "a = 48" }]
  }]
}
```

#### `optimizationLog[]` and `optimizationStats`

```json
{
  "pass": "constant-folding",
  "passDisplay": "Constant Folding",
  "iteration": 2,
  "index": 3,
  "before": "t1 = 2 * 3",
  "after": "t1 = 6",
  "explanation": "Both operands are compile-time constants, so the operation is evaluated now instead of at run time.",
  "removed": false
}
```

```json
{
  "instructionsBefore": 13,
  "instructionsAfter": 6,
  "reductionPercent": 53.8,
  "iterations": 4,
  "iterationLimitReached": false,
  "changesPerPass": { "constant-folding": 3, "dead-code-elimination": 5 }
}
```

`appliedPasses` lists only passes that actually rewrote something.

#### `targetCode`

```json
{
  "instructions": [{
    "index": 0, "opcode": "LOAD", "text": "LOAD  R1, c",
    "textWithComment": "LOAD  R1, c             ; t1 = c * d",
    "dst": "R1", "src": "c", "comment": "t1 = c * d",
    "tacIndex": 0, "isLabel": false
  }],
  "registersUsed": 1,
  "spillCount": 0,
  "loadCount": 1,
  "storeCount": 1,
  "notes": [],
  "text": "    LOAD  R1, c             ; t1 = c * d\n..."
}
```

`tacIndex` maps each target instruction back to the TAC it came from.

#### `execution` and `tacExecution`

```json
{
  "ok": true,
  "error": "",
  "output": ["14"],
  "variables": [{ "name": "a", "type": "int", "value": "14" }],
  "steps": 11,
  "stepLimitExceeded": false
}
```

`execution` is the generated code on the virtual machine; `tacExecution` is the
same program run as unoptimized three-address code. `executionsAgree` says
whether they matched — a `false` there means a compiler bug, and the GUI shows
it rather than hiding it.

---

## `POST /api/tokens`

Lexer only.

```json
{ "success": true, "stageReached": "lexing", "tokens": [...], "diagnostics": [...] }
```

## `POST /api/parse`

Lexer and parser.

```json
{ "success": true, "stageReached": "parsing", "tokens": [...], "ast": {...},
  "diagnostics": [...] }
```

`ast` is `null` when lexical errors stopped the pipeline; the tokens are still
returned.

## `POST /api/analyze`

Through semantic analysis.

```json
{ "success": true, "stageReached": "semantic", "tokens": [...], "ast": {...},
  "symbolTable": {...}, "diagnostics": [...] }
```

The AST here is the annotated one, so every expression carries its `type`.

---

## `GET /api/examples`

The built-in sample programs, generated from `backend/examples/*.edu`.

```json
[
  {
    "id": "05-while-gcd",
    "title": "while loop (gcd)",
    "description": "Euclid's algorithm. The CFG tab shows the loop's back edge.",
    "source": "int a = 48;\n..."
  }
]
```

## `GET /api/history`

Recent compilations. Optional query parameter `limit` (default 50, max 500); a
non-numeric `limit` is a `400`.

```json
{
  "enabled": true,
  "backend": "sqlite",
  "persistent": true,
  "entries": [{
    "id": 7,
    "timestamp": "2026-12-21T01:40:12Z",
    "source": "print(1);",
    "success": true,
    "errorCount": 0,
    "warningCount": 0,
    "stageReached": "complete",
    "tacInstructions": 1,
    "optimizedInstructions": 1,
    "totalMilliseconds": 0.21
  }]
}
```

When the server is built without SQLite, or the database file cannot be opened,
`backend` is `"memory"` and `persistent` is `false` — the endpoint keeps
working, it just forgets on restart. Running with `--history ""` disables it,
and `enabled` is then `false`.

---

## `GET /` and static assets

Serves `frontend/dist`. When the frontend has not been built, `/` returns a
`404` whose body explains how to build it. Paths containing `..`, a leading
separator or a drive letter are rejected with `400`.

---

## Command-line options

```
educ_server [--port N] [--bind ADDRESS] [--frontend DIR]
            [--history PATH] [--history-limit N]
            [--max-body N] [--threads N] [-v]
```

`--history :memory:` keeps the history for the lifetime of the process;
`--history ""` turns it off.

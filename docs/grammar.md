# EduLang — Language Reference and Grammar

EduLang is the small C-like language the educational compiler accepts. It is
deliberately minimal: just large enough to exercise every compiler phase
(scanning, parsing, scoping, type checking, three-address code, five
optimizations, register allocation) and small enough that a student can hold the
whole grammar in their head.

The implementation follows this document exactly. If the two ever disagree,
that is a bug in the implementation.

---

## 1. Lexical structure

### 1.1 Character set

ASCII only. Any other byte is a lexical error.

### 1.2 Comments

```
// line comment, runs to the end of the line
/* block comment,
   may span lines */
```

Block comments do **not** nest. An unterminated block comment is a lexical
error reported at the opening `/*`.

### 1.3 Whitespace

Space, tab, carriage return and newline separate tokens and are otherwise
ignored. A tab advances the reported column to the next multiple of 4 (plus 1),
so `\ta` reports column 5.

### 1.4 Token classes

| Class | Examples | Notes |
|---|---|---|
| `KEYWORD` | `int` `float` `char` `bool` `if` `else` `while` `for` `print` | reserved; case-sensitive |
| `IDENTIFIER` | `a` `_x` `total2` | `[A-Za-z_][A-Za-z0-9_]*` |
| `INT_LITERAL` | `0` `42` | `[0-9]+` |
| `FLOAT_LITERAL` | `3.14` `0.5` | `[0-9]+\.[0-9]+` — digits required on both sides |
| `CHAR_LITERAL` | `'a'` `'\n'` | exactly one character or one escape |
| `BOOL_LITERAL` | `true` `false` | reserved words, lexed as literals |
| `STRING_LITERAL` | `"hello"` | **lexed but unusable** — see §1.7 |
| `OPERATOR` | `+ - * / % = == != < <= > >= && \|\| !` | |
| `SEPARATOR` | `( ) { } ; ,` | |
| `EOF` | | always the final token |

Escape sequences inside a character literal: `\n` `\t` `\r` `\0` `\\` `\'` `\"`.
Any other escape is an error.

### 1.5 Maximal munch

The scanner always prefers the longest operator that matches, so `==` is one
token and never two `=` tokens. Whitespace blocks this: `= =` really is two
assignment operators.

### 1.6 Lexical errors

Each is reported with line and column, and scanning **continues** afterwards so
that one compile reports every lexical problem:

| Error | Example | Recovery |
|---|---|---|
| Invalid character | `a @ b` | skip the character |
| Lone `&` or `|` | `a & b` | skip, hint to use `&&` / `\|\|` |
| Malformed number — two dots | `1.2.3` | consume the whole run as one bad token |
| Malformed number — trailing letters | `12abc` | consume the whole run as one bad token |
| Malformed number — trailing dot | `12.` | consume as one bad token |
| Empty character literal | `''` | consume |
| Multi-character literal | `'ab'` | consume to the closing quote |
| Unterminated character literal | `'a` | consume to end of line |
| Unterminated string literal | `"abc` | consume to end of line |
| Unterminated block comment | `/* ...` | consume to end of file |
| Unknown escape | `'\q'` | consume |

### 1.7 String literals

Strings are scanned so that students can see the token class in the GUI, but
the grammar has no production that accepts one. Using a string in an expression
is a **syntax** error with an explanatory hint. This is deliberate: it shows
that lexing and parsing are genuinely separate concerns.

---

## 2. Grammar (EBNF)

Notation: `{ x }` means zero or more, `[ x ]` means optional, `|` means
alternative, quoted text is a literal token.

```ebnf
program        = { declaration | statement } EOF ;

declaration    = type declarator { "," declarator } ";" ;
type           = "int" | "float" | "char" | "bool" ;
declarator     = IDENTIFIER [ "=" logicalOr ] ;

statement      = block
               | ifStatement
               | whileStatement
               | forStatement
               | printStatement
               | expressionStatement
               | ";" ;                         (* the empty statement *)

block          = "{" { declaration | statement } "}" ;
ifStatement    = "if" "(" expression ")" statement [ "else" statement ] ;
whileStatement = "while" "(" expression ")" statement ;
forStatement   = "for" "(" forInit [ expression ] ";" [ expression ] ")" statement ;
forInit        = declaration | expressionStatement | ";" ;
printStatement = "print" "(" expression ")" ";" ;
expressionStatement = expression ";" ;

expression     = assignment ;
assignment     = IDENTIFIER "=" assignment
               | logicalOr ;                   (* right-associative *)
logicalOr      = logicalAnd      { "||" logicalAnd } ;
logicalAnd     = equality        { "&&" equality } ;
equality       = relational      { ( "==" | "!=" ) relational } ;
relational     = additive        { ( "<" | "<=" | ">" | ">=" ) additive } ;
additive       = multiplicative  { ( "+" | "-" ) multiplicative } ;
multiplicative = unary           { ( "*" | "/" | "%" ) unary } ;
unary          = ( "-" | "!" ) unary
               | primary ;
primary        = INT_LITERAL | FLOAT_LITERAL | CHAR_LITERAL | BOOL_LITERAL
               | IDENTIFIER
               | "(" expression ")" ;
```

### 2.1 Why one non-terminal per precedence level

Written naively, `expr = expr "+" expr | expr "*" expr` is ambiguous: nothing in
it says whether `a + b * c` groups as `(a+b)*c` or `a+(b*c)`. Stratifying the
grammar — giving each precedence level its own non-terminal that calls the
next-tighter one — removes the ambiguity, and makes the parser fall out as one
function per level with no precedence table and no operator stack.

Left-associative levels are written with a `{ ... }` repetition and implemented
with a `while` loop that folds leftwards. The one right-associative level,
assignment, is written with recursion instead.

### 2.2 LL(1) properties

Every decision is made on a single token of lookahead:

* `declaration` vs `statement` — a type keyword starts a declaration.
* Each `statement` alternative starts with a distinct token (`{`, `if`, `while`,
  `for`, `print`, `;`); anything else is an expression statement.
* `assignment` is the one place needing care: the parser parses `logicalOr`
  first and only then looks for `=`. This is the standard technique and keeps
  the grammar effectively LL(1) without backtracking.

### 2.3 The dangling else

`if (a) if (b) x; else y;` is grammatically ambiguous. EduLang resolves it the
same way C does: **`else` binds to the nearest unmatched `if`**. In a recursive
descent parser this happens automatically, because the inner recursive call
consumes the `else` before the outer call ever looks for one.

### 2.4 Initializers are not assignments

A declarator's initializer is `logicalOr`, not `assignment`, so `int a = b = 1;`
is rejected. Allowing it would interact confusingly with multiple declarators.

---

## 3. Operator precedence

Highest (binds tightest) to lowest:

| Level | Operators | Associativity | Parser function |
|---|---|---|---|
| 1 | `(` `)` grouping | — | `primary` |
| 2 | `-` `!` (unary prefix) | right | `unary` |
| 3 | `*` `/` `%` | left | `multiplicative` |
| 4 | `+` `-` | left | `additive` |
| 5 | `<` `<=` `>` `>=` | left | `relational` |
| 6 | `==` `!=` | left | `equality` |
| 7 | `&&` | left | `logicalAnd` |
| 8 | `\|\|` | left | `logicalOr` |
| 9 | `=` | right | `assignment` |

So `a || b && c == d < e + f * -g` parses as
`a || (b && (c == (d < (e + (f * (-g))))))`.

---

## 4. Static semantics

### 4.1 Types

`int`, `float`, `char`, `bool`. There is exactly one implicit conversion:

```
int  →  float      (widening, always allowed)
float → int        NOT allowed
```

`char` and `bool` are **not** arithmetic types. This differs from C and is
deliberate: forbidding `'a' + 1` gives a clean, demonstrable "invalid operand
type" error instead of silent integer promotion.

### 4.2 Operator typing rules

| Operator | Operands | Result |
|---|---|---|
| `+ - * / %` | both `int` → `int`; any `float` → `float` | `int` or `float` |
| `%` | both `int` only | `int` |
| `-` (unary) | `int` or `float` | same as operand |
| `< <= > >=` | both arithmetic | `bool` |
| `== !=` | both arithmetic, or both `char`, or both `bool` | `bool` |
| `&& \|\|` | both `bool` | `bool` |
| `!` | `bool` | `bool` |
| `=` | right-hand side assignable to the variable's type | the variable's type |

### 4.3 Documented decisions

The project specification left several choices open. EduLang resolves them as
follows, consistently across the implementation, the tests and the GUI:

1. **`float` → `int` assignment is an ERROR**, not a warning. Silent truncation
   is exactly the class of bug a teaching compiler should surface.
2. **Conditions must be strictly `bool`.** `if (1)` and `while (x)` where `x`
   is `int` are errors. C's "nonzero is true" rule is convenient but hides the
   `=` vs `==` mistake, which is the error students most need to see.
3. **Division or modulo by a literal zero is a semantic error.** The optimizer
   additionally refuses to fold a division by zero that *constant propagation*
   created (`int x = 0; y = 10 / x;`), because the semantic pass cannot see it.
4. **Use of an uninitialized variable is a WARNING**, not an error. The analysis
   is deliberately simple (flow-insensitive within a scope), so making it an
   error would produce false positives on correct programs.
5. **Modulo requires two `int` operands.** Floating-point `%` would need a
   runtime helper the educational VM does not have.
6. **Lexical errors stop the pipeline before parsing.** The token list is still
   returned, so the GUI's Tokens tab works, but a token stream containing
   invalid tokens produces only noise in the parser.

### 4.4 Scoping

* The program body is scope 0 (global).
* Every `{ ... }` block opens a new scope.
* A `for` statement opens a scope around its init clause, so
  `for (int i = 0; ...)` does not leak `i`.
* **Shadowing is allowed** in an inner scope.
* **Redeclaration in the same scope is an error.**
* A variable must be declared before it is used, textually.

### 4.5 Semantic checks

| Check | Severity | Message shape |
|---|---|---|
| Use of undeclared variable | error | `Undeclared variable 'x'` |
| Duplicate declaration in same scope | error | `Variable 'x' is already declared in this scope` |
| Type mismatch in assignment | error | `Cannot assign float to int variable 'x'` |
| Type mismatch in initialization | error | `Cannot initialize int variable 'x' with float` |
| Invalid operand types | error | `Operator '+' cannot be applied to bool and int` |
| Non-bool condition | error | `Condition of 'if' must be bool, found int` |
| Division/modulo by zero | error | `Division by zero` |
| Use before initialization | warning | `Variable 'x' may be used before it is initialized` |

Every diagnostic carries a student-facing `hint`.

---

## 5. Example program

```c
// Euclid's algorithm
int a = 48;
int b = 18;

while (b != 0) {
    int t = b;          // 't' lives only in this block
    b = a % b;
    a = t;
}

print(a);               // 6
```

---

## 6. What EduLang deliberately does not have

No functions, arrays, pointers, structs, strings-as-values, `break`/`continue`,
`do-while`, `switch`, increment/decrement operators, bitwise operators, or a
ternary conditional. Each would add parser and IR complexity without
demonstrating a compiler concept the existing features do not already cover.

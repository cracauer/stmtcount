# stmtcount

A lines-of-code counter that also counts statements. Unlike line counts,
statement counts don't change when code is reformatted.

Supported languages: C, C++, JavaScript, TypeScript, Python, Rust, Go,
Common Lisp and Scheme.

## Build

Needs a C++17 compiler and nothing else.

```sh
make
```

## Install

```sh
sudo make install
```

This installs the program and its manual page, `stmtcount(1)`, under
`/usr/local`. Set `PREFIX` to use another place, for example
`make install PREFIX=$HOME/.local`. `make uninstall` removes both files.

## Usage

```sh
./stmtcount [-s] [-l lang] [file|directory ...]
```

- Directories are searched recursively for files with a known extension.
- With no files, or `-`, it reads standard input.
- `-s` prints only the totals.
- `-l lang` forces the language: `c`, `cpp`, `js`, `ts`, `py`, `rs`,
  `go`, `lisp` or `scheme`.
  Standard input is treated as C unless you set this.

Example:

```
$ ./stmtcount tests/sample.cpp tests/sample.py
   lines    blank  comment     code    stmts     pp  lang    file
      25        2        2       21       26      2  C/C++   tests/sample.cpp
      23        1        4       18       15      0  Python  tests/sample.py
      25        2        2       21       26      2  C/C++   subtotal (1 files)
      23        1        4       18       15      0  Python  subtotal (1 files)
      48        3        6       39       41      2  all     total (2 files)
```

`comment` counts lines that contain only comments. `pp` counts C/C++
preprocessor directives, which are not included in `stmts`.

## What counts as a statement

**C, C++, JavaScript, TypeScript**

- Each simple statement or declaration. Empty statements and the semicolons in
  a `for (;;)` header don't count.
- Each `if`, `for`, `while`, `switch`, `try` and `catch`. `else`, `do` and
  `finally` don't count; a do-while loop counts once.
- Each function, namespace or other braced definition.
- In JavaScript and TypeScript, statements without semicolons are found using
  an approximation of the automatic semicolon insertion rules.

**Python**

- Each simple statement, including each part of a line split by `;`.
- Each compound statement header (`if`, `for`, `def`, `except`, ...), except
  `else:` and `finally:`.
- A string standing alone, such as a docstring, counts as a comment.

**Rust**

- Each item (`fn`, `struct`, `enum`, `impl`, `trait`, `mod`, `use`, ...), each
  `let`, and each expression statement, including a block's final expression.
- Each `if`, `while`, `for`, `loop` and `match`, also when used inside another
  expression. `else` and plain or `unsafe` blocks don't count.
- Each match arm body that is an expression without braces.
- Fields, enum variants, match guards and attributes don't count.

**Go**

- Each statement and declaration, including `package` and each function. In a
  grouped declaration such as `import ( ... )`, each entry counts instead of
  the group.
- Each `if`, `for`, `switch` and `select`, but not the statements in its header.
  `else`, plain blocks, `case` and labels don't count.
- Struct fields and interface methods don't count.

**Common Lisp and Scheme**

- Lisp has no statements, so each list that is code counts as one. Quoted data,
  lambda lists, `let` binding lists, `cond`/`case` clauses and declarations
  don't count. Init forms inside bindings do.

## Limitations

The program scans tokens and does not fully parse the code, so some counts are
approximate:

- Text inside JSX/TSX markup can be miscounted.
- `static struct { ... } a;` in C/C++ counts the declaration twice. Without the
  leading qualifier it is counted correctly.
- Rust macro input is not examined, so `println!(...)` counts as one statement
  and a `macro_rules!` definition as one item.
- A Rust closure body counts only if it is in braces.
- Lisp and Scheme macros it doesn't know are treated as ordinary forms, so every list
  inside them counts.
- The contents of `defclass`, `defstruct` and `define-condition` are not
  examined; each counts as one form.

## Tests

`make test` runs the program on the samples in `tests/`, whose comments give the
expected counts. It prints the results but does not compare them automatically.

## License

BSD 2-Clause. See [LICENSE](LICENSE).

// stmtcount - count statements (logical lines) in source code.
//
// Works like a lines-of-code counter, but in addition to physical lines it
// counts *statements*, which do not depend on formatting style.
// Supported: C, C++, JavaScript, TypeScript, Python, Rust, Go,
// Common Lisp, Scheme.
//
// What counts as one statement:
//
//  C / C++ / JavaScript / TypeScript
//   * Each simple statement or declaration (normally: each terminating ';').
//     Semicolons inside ( ) or [ ] - e.g. a for(;;) header - do not count;
//     empty statements do not count.
//   * Each if, for, while, switch, try, catch (else / do / finally do not;
//     a do-while loop counts once).
//   * Each function, namespace, or other braced definition not ended by ';'.
//   * JS/TS: statements without ';' are found with automatic-semicolon-
//     insertion rules (a newline ends a complete statement).
//   * C/C++ preprocessor directives are counted separately ("pp" column).
//
//  Python
//   * Each simple statement (logical line, or ';'-separated part of one).
//   * Each compound statement header (if, elif, for, while, try, except, with,
//     def, class, match, case, ...), except bare else: / finally:.
//   * A string literal standing alone (docstring) is counted as a comment.
//
//  Rust
//   * Each item (fn, struct, enum, impl, trait, mod, use, const, ...), let and
//     expression statement, including a block's final expression without ';'.
//   * Each if, while, for, loop, match, also when used inside an expression.
//   * Each match arm whose body is an expression not in braces.
//   * Fields, enum variants, attributes and macro input do not count.
//
//  Go
//   * Each statement and declaration; in a grouped declaration such as
//     import ( ... ), each entry instead of the group.
//   * Each if, for, switch, select, but not the parts of its header, nor else.
//   * Struct fields, interface methods, case labels and labels do not count.
//
//  Common Lisp and Scheme
//   * Each evaluated form, i.e. each list that is code. Quoted data, lambda
//     lists, let bindings, cond/case clauses and declarations are not forms;
//     the init forms inside bindings are.
//
// Build:  c++ -std=c++17 -O2 -o stmtcount stmtcount.cpp
// Usage:  stmtcount [-s] [-l lang] [file|dir ...]   (no files or "-": stdin)

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using StrSet = std::set<std::string>;

enum class Lang { None, C, JS, TS, Python, Rust, Go, Lisp, Scheme };

static const char* langName(Lang l) {
    switch (l) {
        case Lang::C: return "C/C++";
        case Lang::JS: return "JS";
        case Lang::TS: return "TS";
        case Lang::Python: return "Python";
        case Lang::Rust: return "Rust";
        case Lang::Go: return "Go";
        case Lang::Lisp: return "Lisp";
        case Lang::Scheme: return "Scheme";
        default: return "?";
    }
}

struct Counts {
    long files = 0, lines = 0, blank = 0, comment = 0, code = 0, stmts = 0, directives = 0;
    Counts& operator+=(const Counts& o) {
        files += o.files; lines += o.lines; blank += o.blank; comment += o.comment;
        code += o.code; stmts += o.stmts; directives += o.directives;
        return *this;
    }
};

enum class Kind { Ident, Punct, Literal, Newline };
struct Token {
    Kind kind;
    std::string text;
};

// ---------------------------------------------------------------------------
// Common scanner state: the source text, position, and per-line flags that
// record whether each physical line contains code and/or comment.
// ---------------------------------------------------------------------------
class Scanner {
public:
    explicit Scanner(std::string src) : s(std::move(src)), n(s.size()) { flags.assign(1, 0); }
    std::vector<unsigned char> flags;  // per line: bit 0 = code, bit 1 = comment
    long directives = 0;

protected:
    static constexpr unsigned char CODE = 1, COMMENT = 2;
    std::string s;
    size_t n, i = 0;
    std::vector<Token> toks;

    char peek(size_t k) const { return i + k < n ? s[i + k] : '\0'; }
    static bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v'; }
    static bool isDigit(char c) { return c >= '0' && c <= '9'; }
    static bool isIdentStart(char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '$' ||
               static_cast<unsigned char>(c) >= 0x80;
    }
    static bool isIdentChar(char c) { return isIdentStart(c) || isDigit(c); }

    void newline() { flags.push_back(0); }
    void markCode() { flags.back() |= CODE; }
    void markComment() { flags.back() |= COMMENT; }
    void push(Kind k, std::string t) { toks.push_back({k, std::move(t)}); }

    // Comment running to end of line; honours backslash line splices if asked.
    void lineComment(size_t prefixLen, bool splices) {
        markComment();
        i += prefixLen;
        while (i < n && s[i] != '\n') {
            if (splices && s[i] == '\\' && peek(1) == '\n') { i += 2; newline(); markComment(); continue; }
            ++i;
        }
    }

    // "/* ... */"
    void blockComment() {
        markComment();
        i += 2;
        while (i < n && !(s[i] == '*' && peek(1) == '/')) {
            if (s[i] == '\n') newline();
            else if (!isSpace(s[i])) markComment();
            ++i;
        }
        i = std::min(n, i + 2);
    }

    // "..." or '...' starting at s[i]; stops at an unescaped newline.
    void quoted() {
        char q = s[i++];
        while (i < n) {
            char c = s[i];
            if (c == '\\' && i + 1 < n) {
                if (s[i + 1] == '\n') { newline(); markCode(); }
                i += 2;
                continue;
            }
            if (c == '\n') return;
            ++i;
            if (c == q) return;
        }
    }

    // Longest match from a list of multi-character operators, else one char.
    void op() {
        static const char* ops[] = {">>>=", "...", "===", "!==", "**=", "<<=", ">>=", ">>>", "&&=", "||=",
                                    "\?\?=", "->*", "=>", "::", "?.", "++", "--", "&&", "||", "\?\?", "==",
                                    "!=", "<=", ">=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<",
                                    ">>", "**", "->", ":="};
        for (const char* o : ops) {
            size_t len = std::char_traits<char>::length(o);
            if (s.compare(i, len, o) == 0) { push(Kind::Punct, o); i += len; return; }
        }
        push(Kind::Punct, std::string(1, s[i++]));
    }
};

// ---------------------------------------------------------------------------
// Lexer for C, C++, JavaScript and TypeScript.
// ---------------------------------------------------------------------------
class CLexer : public Scanner {
public:
    CLexer(std::string src, bool js) : Scanner(std::move(src)), js(js) {}

    std::vector<Token> run() {
        bool lineStart = true;  // only whitespace seen so far on this line
        if (s.compare(0, 2, "#!") == 0) lineComment(2, false);  // shebang
        while (i < n) {
            char c = s[i];
            if (c == '\n') { push(Kind::Newline, ""); newline(); ++i; lineStart = true; continue; }
            if (isSpace(c)) { ++i; continue; }
            if (c == '\\' && peek(1) == '\n') { i += 2; newline(); continue; }
            if (c == '/' && peek(1) == '/') { lineComment(2, !js); continue; }
            if (c == '/' && peek(1) == '*') { blockComment(); continue; }
            if (c == '#' && lineStart && !js) { directive(); continue; }

            lineStart = false;
            markCode();
            if (isIdentStart(c)) { identOrPrefixedLiteral(); continue; }
            if (isDigit(c) || (c == '.' && isDigit(peek(1)))) { number(); continue; }
            if (c == '"' || c == '\'') { quoted(); push(Kind::Literal, "\"\""); continue; }
            if (js && c == '`') { templateLiteral(); push(Kind::Literal, "``"); continue; }
            if (js && c == '/' && regexAllowed()) { regex(); push(Kind::Literal, "//"); continue; }
            op();
        }
        return std::move(toks);
    }

private:
    bool js;

    const Token* lastSig() const {
        for (auto it = toks.rbegin(); it != toks.rend(); ++it)
            if (it->kind != Kind::Newline) return &*it;
        return nullptr;
    }

    void identOrPrefixedLiteral() {
        size_t start = i;
        while (i < n && isIdentChar(s[i])) ++i;
        std::string id = s.substr(start, i - start);
        static const StrSet prefixes = {"L", "u", "U", "u8", "R", "LR", "uR", "UR", "u8R"};
        if (!js && i < n && (s[i] == '"' || s[i] == '\'') && prefixes.count(id)) {
            if (!(id.back() == 'R' && s[i] == '"' && rawString())) quoted();
            push(Kind::Literal, "\"\"");
            return;
        }
        push(Kind::Ident, id);
    }

    // C++ R"delim( ... )delim" - i points at the opening quote.
    bool rawString() {
        size_t open = s.find('(', i + 1);
        if (open == std::string::npos || open - i - 1 > 16) return false;
        std::string delim = s.substr(i + 1, open - i - 1);
        if (delim.find_first_of(" \t\n\\)") != std::string::npos) return false;
        std::string close = ")" + delim + "\"";
        size_t end = s.find(close, open + 1);
        end = (end == std::string::npos) ? n : end + close.size();
        for (; i < end; ++i)
            if (s[i] == '\n') { newline(); markCode(); }
        return true;
    }

    // pp-number: covers 0x1F, 1e-5, 1'000'000, 3.14f, 10n, 1_000 ...
    void number() {
        while (i < n) {
            char c = s[i];
            if ((c == 'e' || c == 'E' || c == 'p' || c == 'P') && (peek(1) == '+' || peek(1) == '-')) { i += 2; continue; }
            if (!js && c == '\'' && isIdentChar(peek(1))) { i += 2; continue; }
            if (isIdentChar(c) || c == '.') { ++i; continue; }
            break;
        }
        push(Kind::Literal, "0");
    }

    // A preprocessor directive: '#' through the end of the logical line.
    void directive() {
        ++directives;
        markCode();
        ++i;
        while (i < n && s[i] != '\n') {
            char c = s[i];
            if (c == '\\' && peek(1) == '\n') { i += 2; newline(); markCode(); continue; }
            if (c == '/' && peek(1) == '/') { lineComment(2, true); break; }
            if (c == '/' && peek(1) == '*') { blockComment(); continue; }
            if (c == '"' || c == '\'') { quoted(); continue; }
            ++i;
        }
    }

    // JS `template ${ expr } literal`, possibly nested.
    void templateLiteral() {
        ++i;
        while (i < n) {
            char c = s[i];
            if (c == '\\' && i + 1 < n) { if (s[i + 1] == '\n') { newline(); markCode(); } i += 2; continue; }
            if (c == '`') { ++i; return; }
            if (c == '$' && peek(1) == '{') { i += 2; skipBalancedBraces(); continue; }
            if (c == '\n') { newline(); markCode(); }
            ++i;
        }
    }

    void skipBalancedBraces() {
        int depth = 1;
        while (i < n && depth > 0) {
            char c = s[i];
            if (c == '"' || c == '\'') { quoted(); continue; }
            if (c == '`') { templateLiteral(); continue; }
            if (c == '/' && peek(1) == '*') { blockComment(); markCode(); continue; }
            if (c == '\n') { newline(); markCode(); }
            else if (c == '{') ++depth;
            else if (c == '}') --depth;
            ++i;
        }
    }

    // A '/' starts a regex literal where an expression is expected.
    bool regexAllowed() const {
        const Token* p = lastSig();
        if (!p) return true;
        if (p->kind == Kind::Punct) return !(p->text == ")" || p->text == "]" || p->text == "}" ||
                                             p->text == "++" || p->text == "--");
        static const StrSet kw = {"return", "typeof", "instanceof", "in", "of", "new", "delete",
                                  "void", "throw", "case", "do", "else", "yield", "await"};
        return p->kind == Kind::Ident && kw.count(p->text);
    }

    void regex() {
        ++i;
        bool inClass = false;
        while (i < n && s[i] != '\n') {
            char c = s[i];
            if (c == '\\') { i += 2; continue; }
            ++i;
            if (c == '[') inClass = true;
            else if (c == ']') inClass = false;
            else if (c == '/' && !inClass) break;
        }
        while (i < n && isIdentChar(s[i])) ++i;  // flags
    }
};

// ---------------------------------------------------------------------------
// Statement counting for C, C++, JavaScript, TypeScript.
// ---------------------------------------------------------------------------
static long countCFamily(const std::vector<Token>& t, bool js) {
    // Statement state: does the current statement have content yet, and its first token.
    struct Stmt { bool dirty = false; std::string first; int ntok = 0; };
    // Open brackets: 'b' = statement block, 'e' = expression braces (object
    // literal, initializer), '(' and '['. Each remembers the statement it
    // interrupted.
    struct Level { char kind; Stmt saved; };

    std::vector<Level> nest;
    std::vector<size_t> doDepths;  // nesting depth of each pending 'do'
    std::set<size_t> cleanAt;      // ')' closing a control-statement header
    Stmt st;
    long count = 0;

    auto atStmtLevel = [&] { return nest.empty() || nest.back().kind == 'b'; };
    auto sig = [&](size_t k, int dir) -> const Token* {  // nearest non-newline token
        for (long j = static_cast<long>(k) + dir; j >= 0 && j < static_cast<long>(t.size()); j += dir)
            if (t[j].kind != Kind::Newline) return &t[j];
        return nullptr;
    };
    auto sigIndex = [&](size_t k) -> size_t {
        for (size_t j = k + 1; j < t.size(); ++j)
            if (t[j].kind != Kind::Newline) return j;
        return t.size();
    };
    auto matchingParen = [&](size_t k) -> size_t {
        int depth = 0;
        for (; k < t.size(); ++k) {
            if (t[k].kind != Kind::Punct) continue;
            if (t[k].text == "(") ++depth;
            else if (t[k].text == ")" && --depth == 0) return k;
        }
        return t.size();
    };
    auto touch = [&](const Token& tok) {
        if (!st.dirty) { st.dirty = true; st.first = tok.text; st.ntok = 0; }
        ++st.ntok;
    };
    auto endStmt = [&] {
        if (st.dirty) ++count;
        st = Stmt();
    };
    auto isPunct = [](const Token* p, const char* txt) { return p && p->kind == Kind::Punct && p->text == txt; };

    // JS automatic semicolon insertion: does the statement continue past the newline at k?
    auto continuesAfterNewline = [&](size_t k) {
        const Token* last = sig(k, -1);
        const Token* next = sig(k, +1);
        if (!next) return false;
        if (last && last->kind == Kind::Punct) {
            static const StrSet enders = {")", "]", "}", "++", "--"};
            if (!enders.count(last->text)) return true;
        }
        static const StrSet contKw = {"in", "of", "instanceof", "typeof", "new", "extends", "implements",
                                      "as", "keyof", "satisfies", "delete", "void"};
        if (last && last->kind == Kind::Ident && contKw.count(last->text)) return true;
        if (next->kind == Kind::Punct) {
            static const StrSet starters = {"++", "--", "}", ";", "!", "~", "@", "#"};
            if (!starters.count(next->text)) return true;
        }
        return false;
    };

    // Is the '{' at index k a statement block or expression braces?
    auto braceKind = [&](size_t k) -> char {
        const Token* p = sig(k, -1);
        if (!p) return 'b';
        if (p->kind == Kind::Punct) {
            static const StrSet blockBefore = {")", "]", "}", ";", "{", ">", "=>"};
            if (blockBefore.count(p->text)) return 'b';
            if (p->text == ":") return atStmtLevel() ? 'b' : 'e';
            return 'e';
        }
        static const StrSet exprBefore = {"return", "yield", "await", "typeof", "case", "in", "of", "throw",
                                          "new", "delete", "void", "default", "export", "import"};
        if (p->kind == Kind::Ident && exprBefore.count(p->text)) return 'e';
        return 'b';
    };

    static const StrSet control = {"if", "for", "while", "switch", "catch"};
    static const StrSet clean = {"else", "do", "try", "finally"};
    static const StrSet labelStart = {"case", "default", "public", "private", "protected", "signals", "slots"};
    static const StrSet needsSemicolon = {"struct", "class", "union", "enum", "typedef"};

    for (size_t k = 0; k < t.size(); ++k) {
        const Token& tok = t[k];
        if (tok.kind == Kind::Newline) {
            if (js && st.dirty && atStmtLevel() && !continuesAfterNewline(k)) endStmt();
            continue;
        }

        if (tok.kind == Kind::Ident && atStmtLevel()) {
            const Token* p = sig(k, -1);
            bool member = p && p->kind == Kind::Punct &&
                          (p->text == "." || p->text == "?." || p->text == "->" || p->text == "::");
            const std::string& w = tok.text;
            if (!member && w == "while" && !doDepths.empty() && doDepths.back() == nest.size()) {
                doDepths.pop_back();  // the 'while' ending a do-while: statement ends at its ';'
                touch(tok);
                continue;
            }
            if (!member && control.count(w)) {
                ++count;
                st = Stmt();
                size_t j = sigIndex(k);
                if (j < t.size() && t[j].kind == Kind::Ident) j = sigIndex(j);  // for await, if constexpr
                if (j < t.size() && t[j].text == "(") cleanAt.insert(matchingParen(j));
                continue;
            }
            if (!member && clean.count(w)) {
                if (w == "try") ++count;
                if (w == "do") doDepths.push_back(nest.size());
                st = Stmt();
                continue;
            }
        }
        if (tok.kind != Kind::Punct) { touch(tok); continue; }

        const std::string& x = tok.text;
        if (x == "{") {
            char kind = braceKind(k);
            nest.push_back({kind, st});
            st = Stmt();
        } else if (x == "(" || x == "[") {
            touch(tok);
            nest.push_back({x[0], st});
        } else if (x == "}") {
            if (nest.empty()) continue;
            Level lv = nest.back();
            if (lv.kind == 'b' && js && st.dirty) ++count;  // ASI before '}'
            nest.pop_back();
            st = lv.saved;
            if (lv.kind == 'e') { touch(tok); continue; }
            // A braced definition with a header (function, namespace, ...)
            // that is not continued by ';' or an operator is a statement.
            const Token* next = sig(k, +1);
            bool ends = !next || next->kind != Kind::Punct || isPunct(next, "}");
            if (st.dirty && atStmtLevel() && ends && !needsSemicolon.count(st.first)) endStmt();
        } else if (x == ")" || x == "]") {
            if (!nest.empty()) { st = nest.back().saved; nest.pop_back(); }
            touch(tok);
            if (cleanAt.count(k)) st = Stmt();
        } else if (x == ";") {
            if (atStmtLevel()) endStmt();
        } else if (x == ":" && atStmtLevel() && st.dirty &&
                   (labelStart.count(st.first) || (st.ntok == 1 && !js))) {
            st = Stmt();  // label: "case 1:", "public:", "again:"
        } else {
            touch(tok);
        }
    }
    if (js && st.dirty) ++count;
    return count;
}

// ---------------------------------------------------------------------------
// Python lexer and statement counter.
// ---------------------------------------------------------------------------
class PyLexer : public Scanner {
public:
    using Scanner::Scanner;

    std::vector<Token> run() {
        bool lineStart = true;
        while (i < n) {
            char c = s[i];
            if (c == '\n') { push(Kind::Newline, ""); newline(); ++i; lineStart = true; continue; }
            if (isSpace(c)) { ++i; continue; }
            if (c == '\\' && peek(1) == '\n') { i += 2; newline(); lineStart = false; continue; }
            if (c == '#') { lineComment(1, false); continue; }

            bool atStart = lineStart && depth == 0;
            lineStart = false;
            if (isIdentStart(c)) {
                size_t start = i;
                while (i < n && isIdentChar(s[i])) ++i;
                std::string id = s.substr(start, i - start);
                if (i < n && (s[i] == '"' || s[i] == '\'') && isStringPrefix(id)) { string(atStart); continue; }
                markCode();
                push(Kind::Ident, id);
                continue;
            }
            if (c == '"' || c == '\'') { string(atStart); continue; }
            markCode();
            if (isDigit(c) || (c == '.' && isDigit(peek(1)))) {
                while (i < n && (isIdentChar(s[i]) || s[i] == '.' ||
                                 ((s[i] == '+' || s[i] == '-') && (s[i - 1] == 'e' || s[i - 1] == 'E'))))
                    ++i;
                push(Kind::Literal, "0");
                continue;
            }
            if (c == '(' || c == '[' || c == '{') ++depth;
            if ((c == ')' || c == ']' || c == '}') && depth > 0) --depth;
            op();
        }
        return std::move(toks);
    }

private:
    int depth = 0;

    static bool isStringPrefix(std::string p) {
        if (p.size() > 2) return false;
        for (char& ch : p) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        static const StrSet ok = {"r", "u", "b", "f", "br", "rb", "fr", "rf", "t", "tr", "rt"};
        return ok.count(p) > 0;
    }

    // String literal at s[i]. A string standing alone on its line(s) at
    // statement start is a docstring and counts as comment, not code.
    void string(bool atStart) {
        size_t firstLine = flags.size() - 1;
        char q = s[i];
        bool triple = peek(1) == q && peek(2) == q;
        i += triple ? 3 : 1;
        while (i < n) {
            char c = s[i];
            if (c == '\\' && i + 1 < n) { if (s[i + 1] == '\n') newline(); i += 2; continue; }
            if (c == '\n') { if (!triple) break; newline(); ++i; continue; }
            ++i;
            if (c == q && (!triple || (i + 1 < n && s[i] == q && s[i + 1] == q))) {
                if (triple) i += 2;
                break;
            }
        }
        size_t j = i;  // docstring if only whitespace or a comment follows
        while (j < n && isSpace(s[j])) ++j;
        bool doc = atStart && (j >= n || s[j] == '\n' || s[j] == '#');
        for (size_t l = firstLine; l < flags.size(); ++l) flags[l] |= doc ? COMMENT : CODE;
        if (!doc) push(Kind::Literal, "\"\"");
    }
};

static long countPython(const std::vector<Token>& t) {
    static const StrSet compound = {"if", "elif", "else", "for", "while", "try", "except", "finally",
                                    "with", "def", "class", "async", "match", "case"};
    static const StrSet uncounted = {"else", "finally"};
    long count = 0;
    int depth = 0;
    bool dirty = false, headerDone = false;
    std::string first;
    for (const Token& tok : t) {
        if (tok.kind == Kind::Newline) {
            if (depth == 0) { if (dirty) ++count; dirty = false; headerDone = false; }
            continue;
        }
        if (tok.kind == Kind::Punct) {
            const std::string& x = tok.text;
            if (x == "(" || x == "[" || x == "{") ++depth;
            else if ((x == ")" || x == "]" || x == "}") && depth > 0) --depth;
            else if (depth == 0 && x == ";") { if (dirty) ++count; dirty = false; continue; }
            else if (depth == 0 && x == ":" && dirty && !headerDone && compound.count(first)) {
                headerDone = true;  // "if x:" - anything after the colon is a new statement
                if (!uncounted.count(first)) ++count;
                dirty = false;
                continue;
            }
        }
        if (!dirty) { dirty = true; first = tok.text; }
    }
    if (dirty) ++count;
    return count;
}

// ---------------------------------------------------------------------------
// Rust lexer and statement counter.
// ---------------------------------------------------------------------------
class RustLexer : public Scanner {
public:
    using Scanner::Scanner;

    std::vector<Token> run() {
        if (s.compare(0, 2, "#!") == 0 && peek(2) != '[') lineComment(2, false);  // shebang
        while (i < n) {
            char c = s[i];
            if (c == '\n') { newline(); ++i; continue; }
            if (isSpace(c)) { ++i; continue; }
            if (c == '/' && peek(1) == '/') { lineComment(2, false); continue; }
            if (c == '/' && peek(1) == '*') { nestedComment(); continue; }

            markCode();
            if (isIdentStart(c)) identOrPrefixedLiteral();
            else if (isDigit(c)) number();
            else if (c == '"') { string(); push(Kind::Literal, "\"\""); }
            else if (c == '\'') charOrLifetime();
            else if (s.compare(i, 3, "..=") == 0) { push(Kind::Punct, "..="); i += 3; }
            else op();
        }
        return withoutAttributes();
    }

private:
    void nestedComment() {  // "/* ... */", nestable
        int depth = 0;
        while (i < n) {
            if (s[i] == '\n') { newline(); ++i; continue; }
            if (!isSpace(s[i])) markComment();
            if (s[i] == '/' && peek(1) == '*') { ++depth; i += 2; continue; }
            if (s[i] == '*' && peek(1) == '/') { i += 2; if (--depth == 0) return; continue; }
            ++i;
        }
    }

    void string() {  // "...", may span lines
        ++i;
        while (i < n && s[i] != '"') {
            if (s[i] == '\\') ++i;
            if (i < n && s[i] == '\n') { newline(); markCode(); }
            ++i;
        }
        i = std::min(n, i + 1);
    }

    void identOrPrefixedLiteral() {
        size_t start = i;
        while (i < n && isIdentChar(s[i])) ++i;
        std::string id = s.substr(start, i - start);
        if (id == "r" || id == "br" || id == "cr") {
            size_t j = i;
            while (j < n && s[j] == '#') ++j;
            if (j < n && s[j] == '"') {  // r#"..."#
                std::string close = "\"" + std::string(j - i, '#');
                size_t end = s.find(close, j + 1);
                end = (end == std::string::npos) ? n : end + close.size();
                for (; i < end; ++i)
                    if (s[i] == '\n') { newline(); markCode(); }
                push(Kind::Literal, "\"\"");
                return;
            }
            if (id == "r" && j == i + 1 && isIdentStart(peek(1))) {  // raw identifier r#type
                ++i;
                while (i < n && isIdentChar(s[i])) ++i;
                push(Kind::Ident, s.substr(start, i - start));
                return;
            }
        }
        if ((id == "b" || id == "c") && peek(0) == '"') { string(); push(Kind::Literal, "\"\""); return; }
        if (id == "b" && peek(0) == '\'') { quoted(); push(Kind::Literal, "''"); return; }
        push(Kind::Ident, id);
    }

    void number() {
        while (i < n) {
            char c = s[i];
            if ((c == 'e' || c == 'E') && (peek(1) == '+' || peek(1) == '-') && isDigit(peek(2))) { i += 2; continue; }
            if (isIdentChar(c) || (c == '.' && isDigit(peek(1)))) { ++i; continue; }  // not the ranges in 1..2
            break;
        }
        push(Kind::Literal, "0");
    }

    // 'x' is a character, 'x without closing quote a lifetime or loop label.
    void charOrLifetime() {
        size_t len = 1;
        while (len < 4 && (static_cast<unsigned char>(peek(1 + len)) & 0xC0) == 0x80) ++len;  // UTF-8
        if (peek(1) == '\\' || peek(1 + len) == '\'') {
            if (peek(1) == '\'') ++i;
            quoted();
            push(Kind::Literal, "''");
            return;
        }
        size_t start = i++;
        while (i < n && isIdentChar(s[i])) ++i;
        push(Kind::Literal, s.substr(start, i - start));
    }

    // Drops #[...] and #![...]; attributes are code, but not statements.
    std::vector<Token> withoutAttributes() const {
        std::vector<Token> out;
        for (size_t k = 0; k < toks.size(); ++k) {
            if (toks[k].text == "#") {
                size_t j = k + 1;
                if (j < toks.size() && toks[j].text == "!") ++j;
                if (j < toks.size() && toks[j].text == "[") {
                    int depth = 0;
                    for (; j < toks.size(); ++j) {
                        if (toks[j].text == "[") ++depth;
                        else if (toks[j].text == "]" && --depth == 0) break;
                    }
                    k = j;
                    continue;
                }
            }
            out.push_back(toks[k]);
        }
        return out;
    }
};

// Rust braces hold statements, match arms, fields or macro input, and blocks
// are expressions, so this walks the nesting recursively.
class RustCounter {
public:
    explicit RustCounter(std::vector<Token> tokens) : t(std::move(tokens)) {}

    long run() {
        while (p < t.size()) {
            block();  // returns early only at an unbalanced '}'
        }
        return count;
    }

private:
    std::vector<Token> t;
    size_t p = 0;
    long count = 0;

    bool at(size_t k, const char* x) const { return k < t.size() && t[k].kind != Kind::Literal && t[k].text == x; }
    bool is(const char* x) const { return at(p, x); }
    bool isIdent(size_t k) const { return k < t.size() && t[k].kind == Kind::Ident; }
    bool isOpener() const { return is("(") || is("[") || is("{"); }
    bool isCloser() const { return is(")") || is("]") || is("}"); }
    bool continues() const { return is(".") || is("?"); }  // "match x { ... }.foo()"
    bool isControl() const {
        return is("if") || is("while") || is("loop") || is("match") || (is("for") && !at(p + 1, "<"));
    }
    bool isName(size_t k) const {  // identifier that is not an expression keyword
        static const StrSet kw = {"as", "async", "break", "const", "dyn", "else", "for", "if", "in", "let", "loop",
                                  "match", "move", "mut", "ref", "return", "static", "try", "unsafe", "where",
                                  "while", "yield"};
        return isIdent(k) && !kw.count(t[k].text);
    }

    void skipBalanced() {  // from an opening bracket past its closing one
        int depth = 0;
        for (; p < t.size(); ++p) {
            if (isOpener()) ++depth;
            else if (isCloser() && --depth == 0) { ++p; return; }
        }
    }

    // Skips a pattern up to the token x (or an enclosing closer).
    void skipPattern(const char* x) {
        while (p < t.size() && !is(x) && !isCloser()) {
            if (isOpener()) skipBalanced();
            else ++p;
        }
    }

    // Statements up to and including the closing '}'; the '{' is already consumed.
    void block() {
        while (p < t.size()) {
            if (is("}")) { ++p; return; }
            if (isCloser()) { ++p; continue; }  // unbalanced
            statement();
        }
    }

    // Item header up to its body, which is walked if it holds items or statements.
    void item(bool walkBody) {
        ++count;
        while (p < t.size() && !is("{") && !is(";") && !isCloser()) {
            if (isOpener()) skipBalanced();
            else ++p;
        }
        if (is(";")) ++p;
        else if (is("{")) {
            if (walkBody) { ++p; block(); }
            else skipBalanced();
        }
    }

    void statement() {
        if (is(";")) { ++p; return; }

        // Look past modifiers for the keyword that decides what this is.
        size_t j = p;
        bool ext = false;
        for (;;) {
            if (at(j, "pub")) {
                ++j;
                if (at(j, "(")) { while (j < t.size() && !at(j, ")")) ++j; ++j; }
            } else if (at(j, "extern")) {
                ext = true;
                ++j;
                if (j < t.size() && t[j].kind == Kind::Literal) ++j;
            } else if (at(j, "unsafe") || at(j, "async") || at(j, "const") ||
                       ((at(j, "default") || at(j, "safe")) && isIdent(j + 1))) {
                ++j;
            } else break;
        }
        if ((at(j, "fn") || at(j, "trait") || at(j, "mod")) && isIdent(j + 1)) { p = j; item(true); return; }
        if (at(j, "impl") || (ext && at(j, "{"))) { p = j; item(true); return; }
        if ((at(j, "struct") || at(j, "enum") || at(j, "union")) && isIdent(j + 1)) { p = j; item(false); return; }

        // Macro invocation with braces, including macro_rules! name { ... }
        j = p;
        while (isName(j) || at(j, "::")) ++j;
        if (j > p && at(j, "!")) {
            ++j;
            if (isIdent(j)) ++j;
            if (at(j, "{")) {
                ++count;
                p = j;
                skipBalanced();
                if (continues()) expr(";");
                return;
            }
        }
        body(";");
    }

    // A statement or match arm body, ended by term or the enclosing '}'.
    void body(const char* term) {
        if (p + 1 < t.size() && t[p].kind == Kind::Literal && t[p].text.size() > 1 && t[p].text[0] == '\'' &&
            at(p + 1, ":"))
            p += 2;  // loop label
        if (isControl()) {
            control();
            if (continues()) expr(term);
            return;
        }
        size_t j = p;
        while (at(j, "unsafe") || at(j, "async") || at(j, "const") || at(j, "move")) ++j;
        if (at(j, "{")) {  // plain block: only its contents count
            p = j + 1;
            block();
            if (continues()) { ++count; expr(term); }
            return;
        }
        ++count;
        expr(term);
    }

    // Walks an expression, counting control flow and blocks inside it. Stops
    // after term, or before an unmatched closer. In the header of a control
    // expression it also stops before the '{' of the body.
    void expr(const char* term, bool header = false) {
        bool arrow = false;  // seen "->": a following '{' is a closure body
        while (p < t.size()) {
            if (is(term)) { ++p; return; }
            if (isCloser()) return;
            if (isOpener()) {
                bool macro = p >= 2 && at(p - 1, "!") && isName(p - 2);
                if (macro || (p > 0 && at(p - 1, "::"))) { skipBalanced(); continue; }  // macro input, use tree
                if (is("{")) {
                    bool afterBar = p > 0 && (at(p - 1, "|") || at(p - 1, "||"));
                    bool afterKw = p > 0 && (at(p - 1, "unsafe") || at(p - 1, "async") || at(p - 1, "move") ||
                                             at(p - 1, "const"));
                    if (header && !afterBar && !afterKw) return;
                    bool structLiteral =
                        !header && !arrow && p > 0 && (isName(p - 1) || at(p - 1, ">") || at(p - 1, ">>"));
                    arrow = false;
                    if (!structLiteral) { ++p; block(); continue; }
                }
                ++p;
                expr("");
                if (p < t.size()) ++p;
                continue;
            }
            if (isControl()) { control(); continue; }
            if (header && is("let")) { skipPattern("="); continue; }
            if (is("->")) arrow = true;
            else if (is("=") || is(",")) arrow = false;
            ++p;
        }
    }

    // if / while / for / loop / match, including else branches.
    void control() {
        ++count;
        bool isIf = is("if"), isMatch = is("match"), isFor = is("for");
        ++p;
        if (isFor) skipPattern("in");
        expr("", true);
        if (!is("{")) return;
        ++p;
        if (isMatch) { arms(); return; }
        block();
        if (isIf && is("else")) {
            ++p;
            if (is("if")) control();
            else if (is("{")) { ++p; block(); }
        }
    }

    void arms() {
        while (p < t.size()) {
            skipPattern("=>");  // includes any guard
            if (!is("=>")) { if (p < t.size()) ++p; return; }
            ++p;
            body(",");
            if (is(",")) ++p;
        }
    }
};

// ---------------------------------------------------------------------------
// Go lexer and statement counter.
// ---------------------------------------------------------------------------
class GoLexer : public Scanner {
public:
    using Scanner::Scanner;

    // Inserts the ';' tokens that Go's grammar puts at line ends.
    std::vector<Token> run() {
        while (i < n) {
            char c = s[i];
            if (c == '\n') { autoSemicolon(); newline(); ++i; continue; }
            if (isSpace(c)) { ++i; continue; }
            if (c == '/' && peek(1) == '/') { lineComment(2, false); continue; }
            if (c == '/' && peek(1) == '*') {
                size_t line = flags.size();
                blockComment();
                if (flags.size() > line) autoSemicolon();
                continue;
            }
            markCode();
            if (isIdentStart(c)) {
                size_t start = i;
                while (i < n && isIdentChar(s[i])) ++i;
                push(Kind::Ident, s.substr(start, i - start));
            } else if (isDigit(c) || (c == '.' && isDigit(peek(1)))) {
                while (i < n) {
                    char d = s[i];
                    if ((d == 'e' || d == 'E' || d == 'p' || d == 'P') && (peek(1) == '+' || peek(1) == '-')) i += 2;
                    else if (isIdentChar(d) || d == '.') ++i;
                    else break;
                }
                push(Kind::Literal, "0");
            } else if (c == '"' || c == '\'') {
                quoted();
                push(Kind::Literal, "\"\"");
            } else if (c == '`') {
                for (++i; i < n && s[i] != '`'; ++i)
                    if (s[i] == '\n') { newline(); markCode(); }
                i = std::min(n, i + 1);
                push(Kind::Literal, "``");
            } else {
                op();
            }
        }
        autoSemicolon();
        return std::move(toks);
    }

private:
    void autoSemicolon() {
        if (toks.empty()) return;
        const Token& last = toks.back();
        static const StrSet enders = {"++", "--", ")", "]", "}"};
        static const StrSet nonEnders = {"case", "chan", "const", "default", "defer", "else", "for", "func", "go",
                                         "goto", "if", "import", "interface", "map", "package", "range", "select",
                                         "struct", "switch", "type", "var"};
        if (last.kind == Kind::Literal || (last.kind == Kind::Ident && !nonEnders.count(last.text)) ||
            (last.kind == Kind::Punct && enders.count(last.text)))
            push(Kind::Punct, ";");
    }
};

class GoCounter {
public:
    explicit GoCounter(std::vector<Token> tokens) : t(std::move(tokens)) {}

    long run() {
        while (p < t.size()) {
            if (isCloser()) ++p;  // unbalanced
            else if (is("func")) function();
            else statement();
        }
        return count;
    }

private:
    std::vector<Token> t;
    size_t p = 0;
    long count = 0;

    bool at(size_t k, const char* x) const { return k < t.size() && t[k].kind != Kind::Literal && t[k].text == x; }
    bool is(const char* x) const { return at(p, x); }
    bool isIdent() const { return p < t.size() && t[p].kind == Kind::Ident; }
    bool isOpener() const { return is("(") || is("[") || is("{"); }
    bool isCloser() const { return is(")") || is("]") || is("}"); }

    // Can an operand (as opposed to an operator, index or call) start at p?
    bool operandExpected() const {
        if (p == 0) return true;
        const Token& q = t[p - 1];
        if (q.kind == Kind::Literal) return false;
        if (q.kind == Kind::Punct) return !(q.text == ")" || q.text == "]" || q.text == "}");
        static const StrSet kw = {"case", "chan", "defer", "go", "if", "for", "range", "return", "switch"};
        return kw.count(q.text) > 0;
    }

    void skipBalanced() {
        int depth = 0;
        for (; p < t.size(); ++p) {
            if (isOpener()) ++depth;
            else if (isCloser() && --depth == 0) { ++p; return; }
        }
    }

    void block() {  // at '{'
        ++p;
        while (p < t.size()) {
            if (is("}")) { ++p; return; }
            if (isCloser()) ++p;  // unbalanced
            else statement();
        }
    }

    // Skips a type, so that a following '{' is known to open a literal.
    void type() {
        while (p < t.size()) {
            if (is("*") || is("**") || is("<") || is("-") || is("chan")) ++p;  // *T, <-chan T
            else if (is("[")) skipBalanced();
            else if (is("map")) { ++p; if (is("[")) skipBalanced(); }
            else break;
        }
        if (is("(")) skipBalanced();
        else if (is("func")) { ++p; signature(); }
        else if (is("struct") || is("interface")) { ++p; if (is("{")) skipBalanced(); }
        else if (isIdent()) {
            ++p;
            while (is(".")) p += 2;
            if (is("[")) skipBalanced();  // type arguments
        }
    }

    void signature() {  // parameters and results
        if (is("(")) skipBalanced();
        if (isIdent() || is("(") || is("[") || is("*") || is("**") || (is("<") && at(p + 1, "-"))) type();
    }

    void function() {  // top-level function or method
        ++count;
        ++p;
        if (is("(")) skipBalanced();  // receiver
        if (isIdent()) ++p;
        if (is("[")) skipBalanced();  // type parameters
        signature();
        if (is("{")) block();
    }

    void statement() {
        if (is(";")) { ++p; return; }
        if (is("{")) { block(); return; }
        if (is("case") || is("default")) { ++p; expr(":"); return; }
        if (isIdent() && at(p + 1, ":")) { p += 2; return; }  // label
        if (is("if") || is("for") || is("switch") || is("select")) { control(); return; }
        if ((is("import") || is("const") || is("var") || is("type")) && at(p + 1, "(")) {
            p += 2;  // grouped declaration: each entry counts, not the group
            while (p < t.size() && !isCloser()) {
                if (is(";")) { ++p; continue; }
                ++count;
                expr(";");
            }
            if (p < t.size()) ++p;
            return;
        }
        ++count;
        expr(";");
    }

    void control() {
        bool isIf = is("if");
        ++count;
        ++p;
        expr("", true);
        if (is("{")) block();
        if (isIf && is("else")) {
            ++p;
            if (is("if")) control();
            else if (is("{")) block();
        }
    }

    // Walks an expression or declaration, counting the statements of function
    // literals in it. Stops after term or before an unmatched closer; in the
    // header of a control statement also before the '{' of the body.
    void expr(const char* term, bool header = false) {
        while (p < t.size()) {
            if (is(term)) { ++p; return; }
            if (isCloser()) return;
            if (is("func")) {
                ++p;
                signature();
                if (is("{")) block();
            } else if ((is("[") || is("map") || is("struct") || is("interface")) && operandExpected()) {
                type();
                if (is("{")) group();  // literal such as []T{...}, valid in headers too
            } else if (is("struct") || is("interface")) {
                type();
            } else if (is("{") && header) {
                return;
            } else if (isOpener()) {
                group();
            } else {
                ++p;
            }
        }
    }

    void group() {  // bracketed expressions
        ++p;
        expr("");
        if (p < t.size()) ++p;
    }
};

// ---------------------------------------------------------------------------
// Common Lisp and Scheme reader and form counter.
// ---------------------------------------------------------------------------
struct Node {
    enum Type { Atom, List, Quote, Backquote, Comma, Transparent } type = Atom;
    std::string atom;
    std::vector<Node> kids;
};

class LispReader : public Scanner {
public:
    LispReader(std::string src, bool scheme) : Scanner(std::move(src)), scheme(scheme) {}

    std::vector<Node> run() {
        std::vector<Node> top;
        if (s.compare(0, 2, "#!") == 0) scriptHeader();
        for (;;) {
            skipWs();
            if (i >= n) break;
            if (isClose(s[i])) { markCode(); ++i; continue; }  // unbalanced
            Node nd;
            if (read(nd)) top.push_back(std::move(nd));
        }
        return top;
    }

private:
    bool scheme;
    bool discarding = false;  // inside a Scheme "#;" datum comment

    void markCode() { if (discarding) markComment(); else Scanner::markCode(); }

    // Scheme dialects also accept [ ] and { } as parentheses.
    bool isOpen(char c) const { return c == '(' || (scheme && (c == '[' || c == '{')); }
    bool isClose(char c) const { return c == ')' || (scheme && (c == ']' || c == '}')); }
    bool isDelim(char c) const {
        if (isSpace(c) || c == '\n' || isOpen(c) || isClose(c) || c == '"' || c == ';') return true;
        return !scheme && (c == '\'' || c == '`' || c == ',');  // Scheme allows names like x'
    }

    void scriptHeader() {  // "#!/bin/sh ..." line, or Guile's "#! ... !#"
        size_t end = scheme ? s.find("\n!#") : std::string::npos;
        if (end == std::string::npos) { lineComment(2, false); return; }
        markComment();
        for (end += 3; i < end; ++i)
            if (s[i] == '\n') { newline(); markComment(); }
    }

    void skipWs() {
        while (i < n) {
            char c = s[i];
            if (c == '\n') { newline(); ++i; }
            else if (isSpace(c)) ++i;
            else if (c == ';') lineComment(1, false);
            else if (c == '#' && peek(1) == '|') nestedComment();
            else if (scheme && c == '#' && peek(1) == '!' && (isSpace(peek(2)) || peek(2) == '\n') &&
                     s.find("!#", i + 2) != std::string::npos) {  // Guile's #! ... !#
                markComment();
                for (size_t end = s.find("!#", i + 2) + 2; i < end; ++i) {
                    if (s[i] == '\n') newline();
                    else if (!isSpace(s[i])) markComment();
                }
            }
            else if (scheme && c == '#' && peek(1) == ';') {
                bool outer = discarding;
                discarding = true;
                markComment();
                i += 2;
                skipWs();
                Node ignored;
                if (i < n && !isClose(s[i])) read(ignored);
                discarding = outer;
            }
            else break;
        }
    }

    void nestedComment() {  // #| ... |#, nestable
        markComment();
        int depth = 0;
        while (i < n) {
            if (s[i] == '#' && peek(1) == '|') { ++depth; i += 2; continue; }
            if (s[i] == '|' && peek(1) == '#') { i += 2; if (--depth == 0) return; continue; }
            if (s[i] == '\n') newline();
            else if (!isSpace(s[i])) markComment();
            ++i;
        }
    }

    void string() {
        ++i;
        while (i < n && s[i] != '"') {
            if (s[i] == '\\') ++i;
            if (i < n && s[i] == '\n') { newline(); markCode(); }
            ++i;
        }
        ++i;
    }

    void symbolChars() {
        while (i < n && !isDelim(s[i])) {
            if (s[i] == '\\') ++i;
            else if (s[i] == '|') { ++i; while (i < n && s[i] != '|') { if (s[i] == '\n') { newline(); markCode(); } ++i; } }
            ++i;
        }
        i = std::min(i, n);
    }

    bool prefixed(Node& out, Node::Type type) {
        out.type = type;
        skipWs();
        Node kid;
        if (i < n && !isClose(s[i]) && read(kid)) out.kids.push_back(std::move(kid));
        return true;
    }

    bool read(Node& out) {
        markCode();
        char c = s[i];
        if (isOpen(c)) {
            ++i;
            out.type = Node::List;
            for (;;) {
                skipWs();
                if (i >= n) break;
                if (isClose(s[i])) { markCode(); ++i; break; }
                Node kid;
                if (read(kid)) out.kids.push_back(std::move(kid));
            }
            return true;
        }
        if (c == '\'') { ++i; return prefixed(out, Node::Quote); }
        if (c == '`') { ++i; return prefixed(out, Node::Backquote); }
        if (c == ',') { ++i; if (i < n && s[i] == '@') ++i; return prefixed(out, Node::Comma); }
        if (c == '"') { string(); out.atom = "\"\""; return true; }
        if (c == '#' && scheme) return schemeHash(out);
        if (c == '#') {
            size_t j = i + 1;
            while (j < n && isDigit(s[j])) ++j;  // numeric argument, as in #2A
            char d = j < n ? s[j] : '\0';
            if (d == '\'' || d == '.') { i = j + 1; return prefixed(out, Node::Transparent); }
            if (d == '\\') { i = j + 2; symbolChars(); out.atom = "#\\"; return true; }  // character
            if (d == '+' || d == '-') {  // feature expression applies to the next form
                i = j + 1;
                skipWs();
                Node feature;
                if (i < n && s[i] != ')') read(feature);
                skipWs();
                return i < n && s[i] != ')' && read(out);
            }
            if (d == '(') { i = j; return prefixed(out, Node::Quote); }  // vector
            i = std::min(n, j + 1);  // #:sym #x1F #p"..." #A(...) #S(...) #C(...)
            if (i < n && s[i] == '"') string();
            else if (i < n && s[i] == '(') return prefixed(out, Node::Quote);
            else symbolChars();
            out.atom = "#";
            return true;
        }
        size_t start = i;
        symbolChars();
        if (i == start) ++i;  // stray character
        out.atom = s.substr(start, i - start);
        return true;
    }

    bool schemeHash(Node& out) {
        char d = peek(1);
        out.atom = "#";
        if (d == '\'' || d == '`') { i += 2; return prefixed(out, Node::Backquote); }  // syntax templates
        if (d == ',') { i += peek(2) == '@' ? 3 : 2; return prefixed(out, Node::Comma); }
        if (d == '\\') {  // character, possibly multibyte or a delimiter such as #\(
            i = std::min(n, i + 3);
            symbolChars();
            return true;
        }
        size_t start = i++;
        symbolChars();
        std::string name = s.substr(start, i - start);
        if (i < n && s[i] == '"' && name != "#t" && name != "#f") string();  // #rx"..."
        else if (i < n && isOpen(s[i]) && name != "#t" && name != "#f" && name != "#true" && name != "#false" &&
                 name.compare(0, 2, "#:") != 0)
            return prefixed(out, Node::Quote);  // vectors: #( #u8(
        return true;
    }
};

static std::string headName(const Node& n) {
    if (n.kids.empty() || n.kids[0].type != Node::Atom) return "";
    std::string h = n.kids[0].atom;
    size_t colon = h.rfind(':');
    if (colon != std::string::npos && colon > 0) h = h.substr(colon + 1);  // cl:defun -> defun
    for (char& ch : h) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return h;
}

// Counts the forms that are code, skipping data and binding syntax.
class FormCounter {
public:
    explicit FormCounter(bool scheme) : scheme(scheme) {}

    long walk(const Node& n, bool quoted) const {
        switch (n.type) {
            case Node::Atom: return 0;
            case Node::Quote: case Node::Backquote: return kids(n, 0, true);
            case Node::Comma: return kids(n, 0, false);
            case Node::Transparent: return kids(n, 0, quoted);
            case Node::List: break;
        }
        if (quoted) return kids(n, 0, true);  // data; only ,unquoted parts are code
        return scheme ? schemeForm(n) : lispForm(n);
    }

private:
    bool scheme;

    long kids(const Node& n, size_t from, bool quoted = false) const {
        long c = 0;
        for (size_t k = from; k < n.kids.size(); ++k) c += walk(n.kids[k], quoted);
        return c;
    }

    long lispForm(const Node& n) const {
        static const StrSet defLike = {"defun", "defmacro", "define-compiler-macro", "defgeneric", "deftype",
                                       "define-modify-macro", "define-setf-expander"};
        static const StrSet letLike = {"let", "let*", "prog", "prog*", "symbol-macrolet", "do", "do*"};
        static const StrSet fletLike = {"flet", "labels", "macrolet"};
        static const StrSet skipSecond = {"destructuring-bind", "multiple-value-bind", "with-slots", "with-accessors",
                                          "lambda"};
        static const StrSet dolistLike = {"dolist", "dotimes", "do-symbols", "do-external-symbols",
                                          "do-all-symbols", "with-open-file", "with-open-stream",
                                          "with-output-to-string", "with-input-from-string"};
        static const StrSet caseLike = {"case", "ecase", "ccase", "typecase", "etypecase", "ctypecase"};
        static const StrSet noCode = {"defclass", "defstruct", "defpackage", "in-package", "define-condition"};

        const std::string h = headName(n);
        const auto& k = n.kids;
        auto isList = [&](size_t j) { return j < k.size() && k[j].type == Node::List; };

        if (h == "declare" || h == "quote") return 0;
        long c = 1;
        if (noCode.count(h)) return c;
        if (defLike.count(h)) return c + kids(n, 3);
        if (h == "defmethod") {
            size_t j = 2;
            while (j < k.size() && k[j].type != Node::List) ++j;  // skip qualifiers
            return c + kids(n, j + 1);
        }
        if (skipSecond.count(h)) return c + kids(n, 2);
        if (letLike.count(h)) {
            if (isList(1))
                for (const Node& b : k[1].kids)
                    if (b.type == Node::List) c += kids(b, 1);  // init forms
            size_t rest = 2;
            if (h == "do" || h == "do*") {
                if (isList(2)) c += kids(k[2], 0);  // end test clause
                rest = 3;
            }
            return c + kids(n, rest);
        }
        if (fletLike.count(h)) {
            if (isList(1))
                for (const Node& d : k[1].kids)
                    if (d.type == Node::List) c += 1 + kids(d, 2);  // local function bodies
            return c + kids(n, 2);
        }
        if (dolistLike.count(h)) {
            if (isList(1)) c += kids(k[1], 1);
            return c + kids(n, 2);
        }
        if (h == "cond") {
            for (size_t j = 1; j < k.size(); ++j) c += isList(j) ? kids(k[j], 0) : walk(k[j], false);
            return c;
        }
        if (caseLike.count(h) || h == "handler-case") {
            if (k.size() > 1) c += walk(k[1], false);
            for (size_t j = 2; j < k.size(); ++j)
                if (isList(j)) c += (h == "handler-case") ? 1 + kids(k[j], 2) : kids(k[j], 1);
            return c;
        }
        return c + kids(n, 0);
    }

    long schemeForm(const Node& n) const {
        static const StrSet defLike = {"define", "define*", "define-public", "define-values", "define-integrable",
                                       "define-inline", "define-macro", "defmacro", "lambda", "lambda*", "receive",
                                       "library", "define-library"};
        static const StrSet letLike = {"let", "let*", "letrec", "letrec*", "let-values", "let*-values", "fluid-let",
                                       "parameterize", "let-syntax", "letrec-syntax", "and-let*"};
        static const StrSet clauses = {"case-lambda", "cond-expand"};
        static const StrSet matchLike = {"case", "match"};
        static const StrSet noCode = {"define-record-type", "define-structure", "define-module", "syntax-rules",
                                      "define-syntax-rule", "import", "export", "use-modules", "include"};

        std::string h = n.kids.empty() || n.kids[0].type != Node::Atom ? "" : n.kids[0].atom;
        const auto& k = n.kids;
        auto isList = [&](size_t j) { return j < k.size() && k[j].type == Node::List; };
        // Sum over the lists among n's elements from j on, each walked from its own element "from".
        auto each = [&](const Node& list, size_t j, size_t from) {
            long c = 0;
            for (; j < list.kids.size(); ++j)
                if (list.kids[j].type == Node::List) c += kids(list.kids[j], from);
            return c;
        };

        if (h == "quote" || h == "syntax" || h == "declare") return 0;
        if (h == "quasiquote" || h == "quasisyntax") return kids(n, 1, true);
        long c = 1;
        if (noCode.count(h)) return c;
        if (defLike.count(h)) return c + kids(n, 2);
        if (h == "named-lambda" || h == "define-syntax") return c + kids(n, 2);
        if (h == "module") return c + kids(n, 3);
        if (letLike.count(h)) {
            size_t b = (h == "let" && k.size() > 1 && k[1].type == Node::Atom) ? 2 : 1;  // named let
            if (isList(b))
                for (const Node& x : k[b].kids)
                    if (x.type == Node::List) c += kids(x, x.kids.size() == 1 ? 0 : 1);  // init forms
            return c + kids(n, b + 1);
        }
        if (h == "do") {
            if (isList(1)) c += each(k[1], 0, 1);
            if (isList(2)) c += kids(k[2], 0);  // end test clause
            return c + kids(n, 3);
        }
        if (h == "cond") return c + each(n, 1, 0);
        if (clauses.count(h)) return c + each(n, 1, 1);
        if (matchLike.count(h)) return c + (k.size() > 1 ? walk(k[1], false) : 0) + each(n, 2, 1);
        if (h == "syntax-case") return c + (k.size() > 1 ? walk(k[1], false) : 0) + each(n, 3, 1);
        if (h == "guard") return c + (isList(1) ? each(k[1], 1, 0) : 0) + kids(n, 2);
        return c + kids(n, 0);
    }
};

// ---------------------------------------------------------------------------
// Per-file analysis.
// ---------------------------------------------------------------------------
static Counts analyze(std::string src, Lang lang) {
    src.erase(std::remove(src.begin(), src.end(), '\r'), src.end());

    Counts c;
    c.files = 1;
    std::vector<unsigned char> flags;
    switch (lang) {
        case Lang::C: case Lang::JS: case Lang::TS: {
            bool js = lang != Lang::C;
            CLexer lx(src, js);
            c.stmts = countCFamily(lx.run(), js);
            flags = lx.flags;
            c.directives = lx.directives;
            break;
        }
        case Lang::Python: {
            PyLexer lx(src);
            c.stmts = countPython(lx.run());
            flags = lx.flags;
            break;
        }
        case Lang::Rust: {
            RustLexer lx(src);
            c.stmts = RustCounter(lx.run()).run();
            flags = lx.flags;
            break;
        }
        case Lang::Go: {
            GoLexer lx(src);
            c.stmts = GoCounter(lx.run()).run();
            flags = lx.flags;
            break;
        }
        case Lang::Lisp: case Lang::Scheme: {
            bool scheme = lang == Lang::Scheme;
            LispReader rd(src, scheme);
            FormCounter counter(scheme);
            for (const Node& form : rd.run()) c.stmts += counter.walk(form, false);
            flags = rd.flags;
            break;
        }
        case Lang::None: break;
    }

    // Line count like wc, plus one for a final line without trailing newline.
    c.lines = std::count(src.begin(), src.end(), '\n') + (!src.empty() && src.back() != '\n');
    flags.resize(std::max<size_t>(flags.size(), c.lines), 0);
    for (long l = 0; l < c.lines; ++l) {
        if (flags[l] & 1) ++c.code;
        else if (flags[l] & 2) ++c.comment;
        else ++c.blank;
    }
    return c;
}

// ---------------------------------------------------------------------------
// Command line handling.
// ---------------------------------------------------------------------------
static std::string lower(std::string x) {
    for (char& ch : x) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return x;
}

static Lang langFromName(const std::string& name) {
    static const std::map<std::string, Lang> names = {
        {"c", Lang::C}, {"cpp", Lang::C}, {"c++", Lang::C}, {"cxx", Lang::C},
        {"js", Lang::JS}, {"javascript", Lang::JS}, {"ts", Lang::TS}, {"typescript", Lang::TS},
        {"py", Lang::Python}, {"python", Lang::Python},
        {"rs", Lang::Rust}, {"rust", Lang::Rust},
        {"go", Lang::Go}, {"golang", Lang::Go}, {"scheme", Lang::Scheme}, {"scm", Lang::Scheme},
        {"lisp", Lang::Lisp}, {"cl", Lang::Lisp}, {"commonlisp", Lang::Lisp}};
    auto it = names.find(lower(name));
    return it == names.end() ? Lang::None : it->second;
}

static Lang langFromPath(const fs::path& p) {
    static const std::map<std::string, Lang> exts = {
        {".c", Lang::C}, {".cc", Lang::C}, {".cpp", Lang::C}, {".cxx", Lang::C}, {".c++", Lang::C},
        {".cp", Lang::C}, {".h", Lang::C}, {".hh", Lang::C}, {".hpp", Lang::C}, {".hxx", Lang::C},
        {".h++", Lang::C}, {".inl", Lang::C}, {".ipp", Lang::C}, {".tpp", Lang::C}, {".txx", Lang::C},
        {".ixx", Lang::C}, {".cppm", Lang::C}, {".cu", Lang::C}, {".cuh", Lang::C},
        {".js", Lang::JS}, {".mjs", Lang::JS}, {".cjs", Lang::JS}, {".jsx", Lang::JS},
        {".ts", Lang::TS}, {".mts", Lang::TS}, {".cts", Lang::TS}, {".tsx", Lang::TS},
        {".py", Lang::Python}, {".pyw", Lang::Python}, {".pyi", Lang::Python},
        {".rs", Lang::Rust}, {".go", Lang::Go},
        {".scm", Lang::Scheme}, {".ss", Lang::Scheme}, {".sch", Lang::Scheme}, {".sld", Lang::Scheme},
        {".sls", Lang::Scheme}, {".sps", Lang::Scheme},
        {".lisp", Lang::Lisp}, {".lsp", Lang::Lisp}, {".cl", Lang::Lisp}, {".asd", Lang::Lisp}};
    auto it = exts.find(lower(p.extension().string()));
    return it == exts.end() ? Lang::None : it->second;
}

static void printHeader() {
    std::printf("%8s %8s %8s %8s %8s %6s  %-6s  %s\n", "lines", "blank", "comment", "code", "stmts", "pp",
                "lang", "file");
}

static void printRow(const Counts& c, const char* lang, const std::string& name) {
    std::printf("%8ld %8ld %8ld %8ld %8ld %6ld  %-6s  %s\n", c.lines, c.blank, c.comment, c.code, c.stmts,
                c.directives, lang, name.c_str());
}

static void usage(const char* prog) {
    std::fprintf(stderr,
        "usage: %s [-s] [-l lang] [file|directory ...]\n"
        "  Counts lines and statements in C, C++, JavaScript, TypeScript, Python,\n"
        "  Rust, Go, Common Lisp and Scheme sources. The language comes from the file extension.\n"
        "  Directories are searched recursively; no files (or \"-\") reads stdin.\n"
        "  -s        print only the totals\n"
        "  -l lang   force the language: c, cpp, js, ts, py, rs, go, lisp, scheme\n"
        "            (default for stdin: c)\n"
        "Columns: lines, blank, comment(-only) lines, code lines, statements,\n"
        "         preprocessor directives (C/C++). For Lisp and Scheme, stmts\n"
        "         counts code forms.\n",
        prog);
}

int main(int argc, char** argv) {
    bool summaryOnly = false;
    Lang forced = Lang::None;
    std::vector<std::string> args;
    for (int a = 1; a < argc; ++a) {
        std::string arg = argv[a];
        if (arg == "-s") summaryOnly = true;
        else if (arg == "-h" || arg == "--help") { usage(argv[0]); return 0; }
        else if (arg == "-l" && a + 1 < argc) {
            forced = langFromName(argv[++a]);
            if (forced == Lang::None) { std::fprintf(stderr, "stmtcount: unknown language %s\n", argv[a]); return 2; }
        }
        else if (arg.size() > 1 && arg[0] == '-') { usage(argv[0]); return 2; }
        else args.push_back(arg);
    }
    if (args.empty()) args.push_back("-");

    // Expand directories into the sorted list of source files they contain.
    std::vector<std::pair<std::string, Lang>> files;
    int status = 0;
    for (const auto& a : args) {
        std::error_code ec;
        if (a == "-") {
            files.emplace_back(a, forced == Lang::None ? Lang::C : forced);
        } else if (fs::is_directory(a, ec)) {
            std::vector<std::pair<std::string, Lang>> found;
            for (auto it = fs::recursive_directory_iterator(a, fs::directory_options::skip_permission_denied, ec);
                 it != fs::recursive_directory_iterator(); it.increment(ec)) {
                if (ec) break;
                Lang l = langFromPath(it->path());
                if (l != Lang::None && it->is_regular_file(ec))
                    found.emplace_back(it->path().string(), forced == Lang::None ? l : forced);
            }
            std::sort(found.begin(), found.end());
            files.insert(files.end(), found.begin(), found.end());
        } else {
            Lang l = forced != Lang::None ? forced : langFromPath(a);
            if (l == Lang::None) {
                std::fprintf(stderr, "stmtcount: %s: unknown language (use -l)\n", a.c_str());
                status = 1;
                continue;
            }
            files.emplace_back(a, l);
        }
    }

    printHeader();
    Counts total;
    std::map<Lang, Counts> perLang;
    for (const auto& [f, lang] : files) {
        std::string src;
        if (f == "-") {
            src.assign(std::istreambuf_iterator<char>(std::cin), {});
        } else {
            std::ifstream in(f, std::ios::binary);
            if (!in) { std::fprintf(stderr, "stmtcount: cannot open %s\n", f.c_str()); status = 1; continue; }
            std::ostringstream ss;
            ss << in.rdbuf();
            src = ss.str();
        }
        Counts c = analyze(std::move(src), lang);
        if (!summaryOnly) printRow(c, langName(lang), f);
        total += c;
        perLang[lang] += c;
    }
    if (perLang.size() > 1)
        for (const auto& [lang, c] : perLang)
            printRow(c, langName(lang), "subtotal (" + std::to_string(c.files) + " files)");
    if (summaryOnly || total.files > 1)
        printRow(total, "all", "total (" + std::to_string(total.files) + " files)");
    return status;
}

// scilab.cpp - lexer and recursive-descent parser for Scilab 6+ (.sce / .sci) sources.
//
// Produces the same AST as the Octave front end, so one code generator serves both languages. What
// differs is lexical (// comments, `..` continuation, %pi-style names, two interchangeable string
// quotes), syntactic (then/do, select, endfunction, named arguments, `$`) and in operator precedence
// (^ is right-associative). The semantics that differ live in runtime/octrt_sci.c.
// Precedence (low -> high): || , && , | , & , comparison , : , + - , * / \ and dotted forms ,
// unary + - ~ , ^ .^ (right-assoc) , ' .' and postfix indexing.
// SPDX-License-Identifier: MIT
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <sstream>

#include "octc.hpp"

namespace fs = std::filesystem;

namespace octc {

namespace {

const std::set<std::string> kSciKeywords = {"if",       "then",  "else",        "elseif", "end",      "while",
                                            "do",       "for",   "select",      "switch", "case",     "otherwise",
                                            "function", "break", "endfunction", "return", "continue", "try",
                                            "catch"};

// ------------------------------------------------------------------ lexer
struct SciLexer {
  const std::string &s;
  const std::string &file;
  size_t i = 0;
  int line = 1;
  size_t lineStart = 0;
  std::vector<Token> out;
  std::vector<char> brackets;  // 'M' matrix/cell literal, 'P' paren/index
  bool pendingSpace = false;

  SciLexer(const std::string &src, const std::string &f) : s(src), file(f) {}

  [[noreturn]] void fail(const std::string &m) { throw CompileError(file, line, (int)(i - lineStart) + 1, m); }
  char peek(size_t k = 0) const { return i + k < s.size() ? s[i + k] : '\0'; }
  bool inMatrix() const { return !brackets.empty() && brackets.back() == 'M'; }

  static bool idStart(char c) {
    unsigned char u = (unsigned char)c;
    return std::isalpha(u) || c == '_' || c == '%' || c == '#' || c == '$' || c == '!' || c == '?' || u >= 128;
  }
  static bool idCont(char c) {
    unsigned char u = (unsigned char)c;
    return std::isalnum(u) || c == '_' || c == '#' || c == '$' || c == '!' || c == '?' || u >= 128;
  }

  bool prevIsValue() const {
    if (out.empty()) return false;
    const Token &t = out.back();
    switch (t.kind) {
      case T::Num: case T::Id: case T::RParen: case T::RBrack: case T::RBrace: case T::Str: return true;
      case T::Kw: return t.text == "end" && !brackets.empty();
      case T::Op: return t.text == "'" || t.text == ".'" || t.text == "$";
      default: return false;
    }
  }

  void push(T k, const std::string &text, size_t start) {
    Token t;
    t.kind = k;
    t.text = text;
    t.sb = pendingSpace;
    t.line = line;
    t.col = (int)(start - lineStart) + 1;
    t.off = start;
    t.end = i;
    out.push_back(t);
    pendingSpace = false;
  }
  void newline() {
    line++;
    lineStart = i;
  }
  void skipToEol() {
    while (i < s.size() && s[i] != '\n') i++;
  }

  // `..` (two or more dots) followed only by blanks or a comment continues the statement on the next line.
  bool atContinuation() const {
    size_t p = i;
    while (p < s.size() && s[p] == '.') p++;
    if (p - i < 2) return false;
    while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r')) p++;
    return p >= s.size() || s[p] == '\n' || (s[p] == '/' && p + 1 < s.size() && (s[p + 1] == '/' || s[p + 1] == '*'));
  }

  void lexNumber() {
    size_t start = i;
    while (std::isdigit((unsigned char)peek())) i++;
    // `1./x`, `1.*x`, `1.^x` and `1.'` are the elementwise operators; `1..` starts a continuation
    char n = peek(1);
    bool dots = n == '.' && peek(2) && std::strchr("*/\\^", peek(2)) && peek(2) != '\0';  // 1../x is 1. ./ x
    if (peek() == '.' && !(n == '*' || n == '/' || n == '\\' || n == '^' || n == '\'' || (n == '.' && !dots))) {
      i++;
      while (std::isdigit((unsigned char)peek())) i++;
    }
    char e = peek();
    if ((e == 'e' || e == 'E' || e == 'd' || e == 'D') &&
        (std::isdigit((unsigned char)peek(1)) ||
         ((peek(1) == '+' || peek(1) == '-') && std::isdigit((unsigned char)peek(2))))) {
      i += 2;
      while (std::isdigit((unsigned char)peek())) i++;
    }
    std::string txt = s.substr(start, i - start), conv = txt;
    if (idStart(peek()) && peek() != '%' && peek() != '$')
      fail("Can't convert '" + txt + std::string(1, peek()) + "...' to a valid number nor identifier");
    for (auto &ch : conv)
      if (ch == 'd' || ch == 'D') ch = 'e';
    push(T::Num, txt, start);
    out.back().num = std::strtod(conv.c_str(), nullptr);
  }

  // Strings open and close with ' or "; of two quotes in a row the second one is taken literally.
  void lexString(char q) {
    size_t start = i;
    std::string val;
    i++;
    for (;;) {
      if (i >= s.size() || s[i] == '\n') fail(std::string("unterminated string: it must end with the quote it starts with (") + q + ")");
      char c = s[i];
      if (c == '\'' || c == '"') {
        if (peek(1) == '\'' || peek(1) == '"') {
          val += peek(1);
          i += 2;
          continue;
        }
        if (c == q) {
          i++;
          break;
        }
      }
      if (c == '.' && atContinuation() && s.find(q, i) != std::string::npos && s.find(q, i) > s.find('\n', i)) {
        skipToEol();  // a string continued with `..`
        if (i < s.size()) {
          i++;
          newline();
          while (peek() == ' ' || peek() == '\t') i++;
        }
        continue;
      }
      if (c != '\r') val += c;
      i++;
    }
    push(T::Str, val, start);
  }

  void run() {
    if (s.compare(0, 2, "#!") == 0) skipToEol();
    while (i < s.size()) {
      char c = s[i];
      if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
        i++;
        pendingSpace = true;
        continue;
      }
      if (c == '/' && peek(1) == '/') {
        skipToEol();
        continue;
      }
      if (c == '/' && peek(1) == '*') {
        i += 2;
        while (i < s.size() && !(s[i] == '*' && peek(1) == '/')) {
          if (s[i++] == '\n') newline();
        }
        if (i >= s.size()) fail("unterminated block comment");
        i += 2;
        pendingSpace = true;
        continue;
      }
      if (c == '.' && peek(1) == '.' && atContinuation()) {
        while (peek() == '.') i++;
        while (peek() == ' ' || peek() == '\t' || peek() == '\r') i++;
        if (peek() == '/' && peek(1) == '*') {  // block comment after the dots: skipped above on the next pass
          continue;
        }
        skipToEol();
        if (i < s.size()) {
          i++;
          newline();
        }
        pendingSpace = true;
        continue;
      }
      if (c == '\n') {
        size_t start = i++;
        if (!brackets.empty() && brackets.back() == 'P') {
          newline();
          pendingSpace = true;
          continue;
        }
        push(T::Newline, "\n", start);
        newline();
        pendingSpace = true;
        continue;
      }
      if (std::isdigit((unsigned char)c) || (c == '.' && std::isdigit((unsigned char)peek(1)))) {
        lexNumber();
        continue;
      }
      if (idStart(c)) {
        size_t start = i++;
        while (i < s.size() && idCont(s[i])) i++;
        std::string w = s.substr(start, i - start);
        if (w == "$") {
          push(T::Op, "$", start);
          continue;
        }
        bool afterDot = !out.empty() && out.back().kind == T::Op && out.back().text == "." && !pendingSpace;
        push(kSciKeywords.count(w) && !afterDot ? T::Kw : T::Id, w, start);
        continue;
      }
      if (c == '"' || c == '\'') {
        if (c == '\'' && prevIsValue() && !(inMatrix() && pendingSpace)) {
          size_t start = i++;
          push(T::Op, "'", start);
        } else
          lexString(c);
        continue;
      }
      size_t start = i;
      bool index = c == '{' && prevIsValue() && !(inMatrix() && pendingSpace);
      switch (c) {
        case '(': i++; push(T::LParen, "(", start); brackets.push_back('P'); continue;
        case '[': i++; push(T::LBrack, "[", start); brackets.push_back('M'); continue;
        case '{': i++; push(T::LBrace, "{", start); brackets.push_back(index ? 'P' : 'M'); continue;
        case ')': case ']': case '}':
          i++;
          if (!brackets.empty()) brackets.pop_back();
          push(c == ')' ? T::RParen : (c == ']' ? T::RBrack : T::RBrace), std::string(1, c), start);
          continue;
        case ';': i++; push(T::Semi, ";", start); continue;
        case ',': i++; push(T::Comma, ",", start); continue;
        default: break;
      }
      static const char *ops[] = {".*.", "./.", ".\\.", ".**", "**", "==", "~=", "@=", "<>", "<=", ">=", "&&",
                                  "||",  ".*",  "/.",  "./",   ".\\", ".^", ".'", nullptr};
      std::string op;
      for (int k = 0; ops[k]; k++) {
        size_t n = std::char_traits<char>::length(ops[k]);
        if (s.compare(i, n, ops[k]) != 0) continue;
        // `a.*.5` is a .* 0.5, not a Kronecker product
        if (n == 3 && ops[k][2] == '.' && std::isdigit((unsigned char)peek(3))) continue;
        if (!std::strcmp(ops[k], "/.") && std::strchr("0123456789*/\\^'.", peek(2))) continue;  // 1/.5 divides
        op = ops[k];
        break;
      }
      if (op.empty() && (c == '<' || c == '>') && peek(1) == ' ') {  // `< =` is `<=`
        size_t j = i + 1;
        while (j < s.size() && s[j] == ' ') j++;
        if (s.compare(j, 1, "=") == 0 && s.compare(j, 2, "==") != 0) {
          op = std::string(1, c) + "=";
          i = j + 1 - op.size();
        }
      }
      if (!op.empty()) {
        i += op.size();
        if (op == "**") op = "^";
        if (op == ".**") op = ".^";
        if (op == "<>" || op == "@=") op = "~=";
        push(T::Op, op, start);
        continue;
      }
      if (std::string("+-*/\\^<>=&|~@:.").find(c) != std::string::npos) {
        i++;
        push(T::Op, std::string(1, c == '@' ? '~' : c), start);
        continue;
      }
      fail(std::string("unexpected character '") + c + "'");
    }
    Token t;
    t.kind = T::Eof;
    t.line = line;
    t.col = (int)(i - lineStart) + 1;
    t.off = t.end = s.size();
    t.sb = true;
    out.push_back(t);
  }
};

// ------------------------------------------------------------------ parser
struct SciParser {
  std::string file;
  const std::string &src;
  std::vector<Token> toks;
  size_t p = 0;
  std::vector<char> ctx;  // 'M' matrix element context, 'P' paren/index
  int indexDepth = 0;     // >0 while parsing index arguments ($ is the last index there)
  int fileId = 0;
  std::set<std::string> vars;
  int depth = 0;             // >0 inside a function definition
  Block *stmts = nullptr;    // the block the current statement goes to
  std::vector<FunctionP> funcs;  // every function of the file, including nested definitions and deff()
  std::map<std::string, std::string> env;  // string variables with a compile-time value (for exec paths)
  std::vector<std::string> *includeStack;
  std::vector<std::string> *libDirs;

  SciParser(const std::string &f, const std::string &s, int id, std::vector<std::string> *inc,
            std::vector<std::string> *libs)
      : file(f), src(s), fileId(id), includeStack(inc), libDirs(libs) {
    SciLexer L(s, file);
    L.run();
    toks = std::move(L.out);
  }

  const Token &cur() const { return toks[p]; }
  const Token &ahead(size_t k = 1) const { return toks[std::min(p + k, toks.size() - 1)]; }
  bool is(T k) const { return cur().kind == k; }
  bool isOp(const char *o) const { return cur().kind == T::Op && cur().text == o; }
  bool isKw(const char *w) const { return cur().kind == T::Kw && cur().text == w; }
  Token next() { return toks[p < toks.size() - 1 ? p++ : p]; }
  bool inMatrix() const { return !ctx.empty() && ctx.back() == 'M'; }

  [[noreturn]] void failAt(const Token &t, const std::string &m) { throw CompileError(file, t.line, t.col, m); }
  [[noreturn]] void fail(const std::string &m) { failAt(cur(), m); }
  std::string near() const {
    if (is(T::Eof)) return "end of file";
    if (is(T::Newline)) return "end of line";
    return "'" + cur().text + "'";
  }
  void expectOp(const char *o) {
    if (!isOp(o)) fail(std::string("syntax error, unexpected ") + near() + ", expecting '" + o + "'");
    next();
  }

  ExprP mk(EK k, const Token &t) {
    auto e = std::make_shared<Expr>(k);
    e->line = t.line;
    e->col = t.col;
    return e;
  }
  ExprP mkId(const std::string &n, const Token &t) {
    ExprP e = mk(EK::Id, t);
    e->name = n;
    return e;
  }
  ExprP mkCall(const std::string &n, std::vector<ExprP> args, const Token &t) {
    ExprP e = mk(EK::Index, t);
    e->a = mkId(n, t);
    e->args = std::move(args);
    return e;
  }
  ExprP bin(int op, const Token &t, ExprP l, ExprP r) {
    ExprP e = mk(EK::Bin, t);
    e->op = op;
    e->a = l;
    e->b = r;
    return e;
  }

  // ---------------------------------------------------------------- expressions
  // Every recursive rule holds one of these, so that absurd nesting is an error and not a stack overflow.
  int exprDepth = 0, blockDepth = 0;
  struct Nested {
    int &d;
    Nested(SciParser &p, int &depth, int most, const char *what) : d(depth) {
      if (d >= most) p.fail(std::string(what) + " nested more than " + std::to_string(most) + " deep");
      d++;
    }
    ~Nested() { d--; }
  };

  ExprP parseExpr() {
    Nested nest(*this, exprDepth, kMaxExprDepth, "expressions");
    return parseLogic(0);
  }
  ExprP parseLogic(int lvl) {
    static const char *ops[] = {"||", "&&", "|", "&"};
    if (lvl == 4) return parseCmp();
    ExprP l = parseLogic(lvl + 1);
    while (isOp(ops[lvl])) {
      Token t = next();
      skipMatrixNl();
      ExprP r = parseLogic(lvl + 1);
      if (lvl < 2) {
        ExprP e = mk(lvl ? EK::AndAnd : EK::OrOr, t);
        e->a = l;
        e->b = r;
        l = e;
      } else
        l = bin(lvl == 2 ? B_OR : B_AND, t, l, r);
    }
    return l;
  }
  void skipMatrixNl() {
    if (inMatrix())
      while (is(T::Newline)) next();
  }
  ExprP parseCmp() {
    ExprP l = parseRange();
    for (;;) {
      int op = isOp("==") ? B_EQ : isOp("~=") ? B_NE : isOp("<") ? B_LT : isOp("<=") ? B_LE : isOp(">") ? B_GT
               : isOp(">=") ? B_GE : -1;
      if (op < 0) return l;
      Token t = next();
      l = bin(op, t, l, parseRange());
    }
  }
  bool colonEndsArg() const {
    const Token &n = ahead();
    return n.kind == T::Comma || n.kind == T::RParen || n.kind == T::RBrace;
  }
  ExprP parseRange() {
    if (isOp(":") && indexDepth > 0 && colonEndsArg()) return mk(EK::Colon, next());
    ExprP l = parseAdd();
    if (!isOp(":")) return l;
    Token t = next();
    ExprP m = parseAdd(), e = mk(EK::Range, t);
    e->a = l;
    if (isOp(":")) {
      next();
      e->b = m;
      e->c = parseAdd();
    } else
      e->c = m;
    return e;
  }
  ExprP parseAdd() {
    ExprP l = parseMul();
    for (;;) {
      int op = isOp("+") ? B_ADD : isOp("-") ? B_SUB : -1;
      if (op < 0) return l;
      if (inMatrix() && cur().sb && !ahead().sb) return l;  // [a -b] is two elements
      Token t = next();
      l = bin(op, t, l, parseMul());
    }
  }
  ExprP parseMul() {
    ExprP l = parseUnary();
    for (;;) {
      if (isOp("/.")) {  // feedback: a /. b = a / (1 + b * a)
        Token t = next();
        ExprP r = parseUnary();
        l = mkCall("%sci_feedback", {l, r}, t);
        continue;
      }
      if (isOp(".*.") || isOp("./.") || isOp(".\\.")) {  // Kronecker product and its quotients
        Token t = next();
        ExprP r = parseUnary();
        ExprP one = mk(EK::Num, t);
        one->num = 1;
        one->str = "1";
        if (t.text == "./.") r = bin(B_EDIV, t, one, r);
        if (t.text == ".\\.") l = bin(B_EDIV, t, one, l);
        l = mkCall("kron", {l, r}, t);
        continue;
      }
      int op = isOp("*") ? B_MUL : isOp("/") ? B_DIV : isOp("\\") ? B_LDIV : isOp(".*") ? B_EMUL
               : isOp("./") ? B_EDIV : isOp(".\\") ? B_ELDIV : -1;
      if (op < 0) return l;
      Token t = next();
      l = bin(op, t, l, parseUnary());
    }
  }
  ExprP parseUnary() {
    if (isOp("-") || isOp("+") || isOp("~")) {
      Nested nest(*this, exprDepth, kMaxExprDepth, "operators");
      Token t = next();
      ExprP x = parseUnary();
      if (t.text == "-" && x->k == EK::Num && !x->paren && x->num != 0) {
        x->num = -x->num;
        x->str = "-" + x->str;
        return x;
      }
      ExprP e = mk(EK::Un, t);
      e->op = t.text == "-" ? U_NEG : (t.text == "+" ? U_PLUS : U_NOT);
      e->a = x;
      return e;
    }
    return parsePower();
  }
  ExprP parsePower() {
    ExprP l = parsePostfix();
    if (!isOp("^") && !isOp(".^")) return l;
    Token t = next();
    ExprP r = (isOp("-") || isOp("+") || isOp("~")) ? parseUnary() : parsePower();  // right-associative
    return bin(t.text == "^" ? B_POW : B_EPOW, t, l, r);
  }

  // arguments of a call or an index; `name = value` is a named argument
  std::vector<ExprP> parseArgs(T close) {
    std::vector<ExprP> args;
    ctx.push_back('P');
    indexDepth++;
    while (is(T::Newline)) next();
    while (!is(close)) {
      if (is(T::Comma)) {  // f(a, , b): an omitted argument (list(1,,3))
        args.push_back(mkCall("%sci_void", {}, cur()));
        next();
        if (is(close)) args.push_back(mkCall("%sci_void", {}, cur()));
        continue;
      }
      if (is(T::Id) && ahead().kind == T::Op && ahead().text == "=") {
        Token n = next();
        ExprP e = mk(EK::AssignExpr, next());
        e->a = mkId(n.text, n);
        e->b = parseExpr();
        args.push_back(e);
      } else
        args.push_back(parseExpr());
      while (is(T::Newline)) next();
      if (is(T::Comma)) {
        next();
        while (is(T::Newline)) next();
        if (is(close)) fail("syntax error, unexpected " + near());
        continue;
      }
      break;
    }
    indexDepth--;
    ctx.pop_back();
    if (!is(close)) fail("syntax error, unexpected " + near() + ", expecting '" + (close == T::RParen ? ")" : "}") + "'");
    next();
    return args;
  }

  ExprP parsePostfix() {
    ExprP e = parsePrimary();
    for (;;) {
      if (isOp("'") || isOp(".'")) {
        Token t = next();
        ExprP x = mk(EK::Postfix, t);
        x->op = t.text == "'" ? U_CTRANSPOSE : U_TRANSPOSE;
        x->a = e;
        e = x;
        continue;
      }
      if ((is(T::LParen) || is(T::LBrace)) && !(inMatrix() && cur().sb)) {
        Token t = next();
        ExprP x = mk(EK::Index, t);
        x->a = e;
        x->line = e->line;
        x->col = e->col;
        x->brk = t.kind == T::LParen ? '(' : '{';
        x->args = parseArgs(t.kind == T::LParen ? T::RParen : T::RBrace);
        e = x;
        if (compileDeff(e)) {  // the value of deff() is the function
          e = mkId(lastDeff, t);
          e->str = "deff";
        }
        continue;
      }
      if (isOp(".") && !(inMatrix() && cur().sb)) {
        Token t = next();
        if (!is(T::Id) && !is(T::Kw)) fail("syntax error, unexpected " + near() + " after '.'");
        ExprP x = mk(EK::Field, t);
        x->a = e;
        x->name = next().text;
        e = x;
        continue;
      }
      return e;
    }
  }

  ExprP parseMatrix(T close, EK kind, const Token &open) {
    ExprP m = mk(kind, open);
    ctx.push_back('M');
    int saveIdx = indexDepth;
    std::vector<ExprP> row;
    auto endRow = [&]() {
      if (!row.empty()) m->rows.push_back(row);
      row.clear();
    };
    bool comma = false;
    while (!is(close)) {
      if (is(T::Eof)) fail("syntax error, unterminated matrix");
      if (is(T::Semi) || is(T::Newline)) {
        if (is(T::Semi) || !comma) endRow();
        next();
        continue;
      }
      if (is(T::Comma)) {
        next();
        comma = !(is(T::Newline));  // `1,2,<newline>3` still starts a new row
        continue;
      }
      comma = false;
      row.push_back(parseExpr());
    }
    next();
    endRow();
    ctx.pop_back();
    indexDepth = saveIdx;
    return m;
  }

  // #(x, y) -> (body): one expression, or statements the last of which gives the value
  ExprP parseLambda(const Token &t) {
    ExprP f = mk(EK::Anon, t);
    next();
    while (!is(T::RParen)) {
      if (is(T::Comma)) {
        next();
        continue;
      }
      if (!is(T::Id)) fail("syntax error in the parameters of a function, unexpected " + near());
      f->params.push_back(next().text);
    }
    next();
    expectOp("-");
    expectOp(">");
    if (!is(T::LParen)) fail("syntax error, unexpected " + near() + ", expecting '('");
    next();
    ctx.push_back('P');
    int saveIdx = indexDepth;
    indexDepth = 0;
    size_t back = p;
    std::set<std::string> saveVars = vars;
    for (auto &n : f->params) vars.insert(n);
    ExprP e = is(T::RParen) ? nullptr : parseExpr();
    while (is(T::Newline)) next();
    if (e && is(T::RParen)) {
      f->a = e;
    } else {  // several statements: a function of its own
      static int count = 0;
      p = back;
      auto g = std::make_shared<Function>();
      g->file = file;
      g->fileId = fileId;
      g->line = t.line;
      g->scilab = true;
      g->name = "%lambda" + std::to_string(++count);
      g->params = f->params;
      if (!g->params.empty() && g->params.back() == "varargin") {
        g->varargin = true;
        g->params.pop_back();
      }
      ctx.push_back('L');
      inLambda = true;
      while (!is(T::RParen)) {
        if (is(T::Newline) || is(T::Semi) || is(T::Comma)) {
          next();
          continue;
        }
        if (is(T::Eof)) fail("syntax error, unterminated function");
        parseStatement(g->body);
      }
      inLambda = false;
      ctx.pop_back();
      if (!g->body.empty() && g->body.back()->k == SK::Expr && !g->body.back()->e->paren) {
        auto s = mks(SK::Assign, t);
        s->lhs.push_back(mkId("%result", t));
        s->e = g->body.back()->e;
        g->body.back() = s;
        g->outs.push_back("%result");
      }
      addFunction(g);
      f = mkId(g->name, t);
    }
    vars = saveVars;
    indexDepth = saveIdx;
    ctx.pop_back();
    if (!is(T::RParen)) fail("syntax error, unexpected " + near() + ", expecting ')'");
    next();
    return f;
  }

  // arguments ... end at the top of a function: `name (dims) type {validators} = default` per line,
  // rewritten into checks and assignments in front of the body
  void parseArguments(const FunctionP &f) {
    Token at = next();
    Block checks;
    size_t minArgs = 0;
    auto num = [&](double v) {
      ExprP e = mk(EK::Num, at);
      e->num = v;
      return e;
    };
    auto str = [&](const std::string &v) {
      ExprP e = mk(EK::Str, at);
      e->str = v;
      return e;
    };
    auto pos = [&](const std::string &n) {
      for (size_t k = 0; k < f->params.size(); k++)
        if (f->params[k] == n) return (int)k + 1;
      return 0;
    };
    auto call = [&](ExprP e) {
      auto s = mks(SK::Expr, at);
      s->e = e;
      checks.push_back(s);
    };
    auto assign = [&](Block &b, const std::string &n, ExprP e) {
      auto s = mks(SK::Assign, at);
      s->lhs.push_back(mkId(n, at));
      s->e = e;
      b.push_back(s);
    };
    for (;;) {
      while (is(T::Newline) || is(T::Semi) || is(T::Comma)) next();
      if (isKw("end")) break;
      if (!is(T::Id)) fail("syntax error, unexpected " + near() + " in an arguments block");
      std::string n = next().text;
      int k = pos(n);
      std::vector<ExprP> dims, val;
      std::string type;
      ExprP def;
      if (is(T::LParen)) {
        next();
        ctx.push_back('P');
        while (!is(T::RParen)) {
          if (is(T::Comma)) {
            next();
            continue;
          }
          if (isOp(":")) {
            next();
            dims.push_back(num(-1));
          } else
            dims.push_back(parseExpr());
        }
        ctx.pop_back();
        next();
      }
      if (is(T::Id)) type = next().text;
      if (is(T::LBrace)) {
        next();
        ctx.push_back('P');
        while (!is(T::RBrace)) {
          if (is(T::Comma) || is(T::Newline)) {
            next();
            continue;
          }
          val.push_back(parseExpr());
        }
        ctx.pop_back();
        next();
      }
      if (isOp("=")) {
        next();
        def = parseExpr();
      }
      if (n == "varargin") continue;
      if (!k) fail("arguments: '" + n + "' is not a parameter of the function");
      if (def) {
        auto s = mks(SK::If, at);
        ExprP no = mk(EK::Un, at);
        no->op = U_NOT;
        no->a = mkCall("isdef", {str(n), str("local")}, at);
        Block b;
        assign(b, n, def);
        s->clauses.push_back({no, b});
        checks.push_back(s);
      } else
        minArgs = k;
      if (!dims.empty()) {
        std::vector<ExprP> a = {str(f->name), num(k), mkId(n, at)};
        a.insert(a.end(), dims.begin(), dims.end());
        call(mkCall("%sci_argsize", a, at));
      }
      if (!type.empty()) assign(checks, n, mkCall("%sci_argconv", {str(type), mkId(n, at)}, at));
      for (auto &v : val) {
        std::string kind = v->k == EK::Id ? v->name : (v->k == EK::Index && v->a->k == EK::Id ? v->a->name : "");
        if (kind.compare(0, 6, "mustBe") != 0) failAt(at, "arguments: a validation function is expected");
        std::vector<ExprP> a = {str(f->name), num(k), str(kind), mkId(n, at)};
        ExprP other;
        if (v->k == EK::Index)
          for (size_t q = 1; q < v->args.size(); q++) {
            a.push_back(v->args[q]);
            if (q == 1) other = v->args[q];
          }
        if (kind == "mustBeEqualDims" || kind == "mustBeSameType") a.push_back(num(other && other->k == EK::Id ? pos(other->name) : 0));
        call(mkCall("%sci_mustbe", a, at));
      }
    }
    next();
    if (minArgs > 0) {
      auto s = mks(SK::Expr, at);
      s->e = mkCall("%sci_argcount", {str(f->name), num((double)minArgs), num(f->varargin ? 1e9 : (double)f->params.size())}, at);
      f->body.push_back(s);
    }
    f->body.insert(f->body.end(), checks.begin(), checks.end());
  }

  ExprP parsePrimary() {
    Token t = cur();
    switch (t.kind) {
      case T::Num: {
        next();
        ExprP e = mk(EK::Num, t);
        e->num = t.num;
        e->str = t.text;
        return e;
      }
      case T::Str: {
        next();
        ExprP e = mk(EK::Str, t);
        e->str = t.text;
        return e;
      }
      case T::Id:
        next();
        if (t.text == "#" && is(T::LParen)) return parseLambda(t);
        return mkId(t.text, t);
      case T::LParen: {
        next();
        ctx.push_back('P');
        ExprP e = parseExpr();
        while (is(T::Newline)) next();
        ctx.pop_back();
        if (!is(T::RParen)) fail("syntax error, unexpected " + near() + ", expecting ')'");
        next();
        e->paren = true;
        return e;
      }
      case T::LBrack: next(); return parseMatrix(T::RBrack, EK::Matrix, t);
      case T::LBrace: next(); return parseMatrix(T::RBrace, EK::Cell, t);
      case T::Op:
        if (t.text == "$") {  // outside of an index it is a value: the polynomial `$`
          next();
          return mk(EK::End, t);
        }
        if (t.text == ":") {
          next();
          return mk(EK::Colon, t);
        }
        break;
      case T::Kw:
        if (t.text == "end" && indexDepth > 0) {
          next();
          return mk(EK::End, t);
        }
        break;
      default: break;
    }
    fail("syntax error, unexpected " + near());
  }

  // ---------------------------------------------------------------- compile-time strings
  // Value of a string expression known at compile time: literals, +, string matrices (joined with
  // newlines), get_absolute_file_path, pathconvert, fullfile and variables assigned such values.
  bool constStr(const ExprP &e, std::string &out) const {
    if (!e) return false;
    if (e->k == EK::Str) {
      out = e->str;
      return true;
    }
    if (e->k == EK::Id) {
      auto it = env.find(e->name);
      if (it == env.end()) return false;
      out = it->second;
      return true;
    }
    if (e->k == EK::Matrix) {
      out.clear();
      bool first = true;
      if (e->rows.empty()) return false;
      for (auto &r : e->rows)
        for (auto &x : r) {
          std::string v;
          if (!constStr(x, v)) return false;
          out += (first ? "" : "\n") + v;
          first = false;
        }
      return true;
    }
    if (e->k == EK::Bin && e->op == B_ADD) {
      std::string a, b;
      if (!constStr(e->a, a) || !constStr(e->b, b)) return false;
      out = a + b;
      return true;
    }
    if (e->k == EK::Index && e->a->k == EK::Id && e->brk == '(') {
      const std::string &f = e->a->name;
      std::vector<std::string> v;
      for (auto &x : e->args) {
        std::string t;
        if (!constStr(x, t)) {
          if (f == "pathconvert" && !v.empty()) break;
          return false;
        }
        v.push_back(t);
      }
      if (f == "get_absolute_file_path") {
        std::error_code ec;
        out = fs::absolute(fs::path(file), ec).parent_path().generic_string() + "/";
        return true;
      }
      if (f == "pathconvert" && !v.empty()) {
        out = v[0];
        return true;
      }
      if (f == "fullfile" && !v.empty()) {
        out = v[0];
        for (size_t k = 1; k < v.size(); k++) out += (out.empty() || out.back() == '/' ? "" : "/") + v[k];
        return true;
      }
    }
    return false;
  }

  fs::path resolvePath(const std::string &spec) const {
    fs::path q(spec);
    std::error_code ec;
    if (q.is_absolute()) return q;
    if (fs::exists(q, ec)) return q;
    return fs::absolute(fs::path(file), ec).parent_path() / q;
  }

  // ---------------------------------------------------------------- statements
  StmtP mks(SK k, const Token &t) {
    auto s = std::make_shared<Stmt>(k);
    s->line = t.line;
    s->col = t.col;
    return s;
  }
  bool inLambda = false;
  bool endStmt() {  // consumes the terminator; true when the result is displayed
    if (is(T::Semi)) {
      next();
      if (is(T::Newline)) next();
      return false;
    }
    if (is(T::Comma) || is(T::Newline)) {
      next();
      return true;
    }
    if (is(T::Eof) || is(T::Kw) || (inLambda && is(T::RParen))) return true;
    fail("syntax error, unexpected " + near() + ", expecting end of line or , or ;");
  }
  void skipSeps() {
    while (is(T::Newline) || is(T::Semi) || is(T::Comma)) next();
  }
  Block parseBlock(const std::set<std::string> &terms) {
    Block b;
    for (;;) {
      skipSeps();
      if (is(T::Eof) || (is(T::Kw) && terms.count(cur().text))) return b;
      parseStatement(b);
    }
  }
  void expectEnd(const char *what) {
    if (!isKw("end")) fail(std::string("syntax error, unexpected ") + near() + ", expecting end of " + what);
    next();
  }
  bool isLvalue(const ExprP &e) const {
    ExprP r = e;
    if (e->paren) return false;
    while (r && (r->k == EK::Index || r->k == EK::Field)) r = r->a;
    return r && r->k == EK::Id;
  }
  void noteAssigned(ExprP r) {
    bool plain = r && r->k == EK::Id;
    while (r && (r->k == EK::Index || r->k == EK::Field)) r = r->a;
    if (!r) return;
    vars.insert(r->name);
    if (!plain) env.erase(r->name);
  }

  bool looksLikeMultiAssign() const {
    if (!is(T::LBrack)) return false;
    int depth = 0;
    for (size_t k = p; k < toks.size(); k++) {
      const Token &t = toks[k];
      if (t.kind == T::LBrack || t.kind == T::LParen || t.kind == T::LBrace) depth++;
      else if (t.kind == T::RBrack || t.kind == T::RParen || t.kind == T::RBrace) {
        if (--depth == 0) return toks[std::min(k + 1, toks.size() - 1)].kind == T::Op && toks[k + 1].text == "=";
      } else if (t.kind == T::Eof)
        return false;
    }
    return false;
  }

  // `clear x y`, `exec file.sce`, `format long`: a function name followed by bare words
  bool looksLikeCommand() const {
    if (!is(T::Id) || vars.count(cur().text)) return false;
    const Token &n = ahead();
    if (n.line != cur().line || !n.sb) return false;
    if (n.kind == T::Id || n.kind == T::Num || n.kind == T::Str) return true;
    if (n.kind == T::Op && (n.text == "-" || n.text == "." || n.text == "/")) {
      const Token &nn = ahead(2);
      return !nn.sb && nn.line == n.line && nn.kind != T::Newline && nn.kind != T::Eof;
    }
    return false;
  }
  StmtP parseCommand() {
    Token nm = next();
    std::vector<ExprP> args;
    size_t k = toks[p].off;
    std::string w;
    bool any = false;
    char q = 0;
    auto flush = [&]() {
      if (any) {
        ExprP a = mk(EK::Str, nm);
        a->str = w;
        args.push_back(a);
      }
      w.clear();
      any = false;
    };
    for (; k < src.size(); k++) {
      char c = src[k];
      if (q) {
        if (c == q) q = 0;
        else w += c;
        continue;
      }
      if (c == '\n' || c == ';' || c == ',' || (c == '/' && k + 1 < src.size() && src[k + 1] == '/')) break;
      if (c == '"' || c == '\'') {
        q = c;
        any = true;
      } else if (c == ' ' || c == '\t' || c == '\r')
        flush();
      else {
        w += c;
        any = true;
      }
    }
    flush();
    while (!is(T::Eof) && toks[p].off < k) next();
    auto s = mks(SK::Expr, nm);
    s->e = mkCall(nm.text, args, nm);
    s->print = endStmt();
    return s;
  }

  static bool callTo(const ExprP &e, const char *name) {
    return e && e->k == EK::Index && e->brk == '(' && e->a->k == EK::Id && e->a->name == name;
  }

  // deff("[y]=f(x)", ["y=x+1"; "y=y*2"]) with literal text defines a compiled function
  std::string lastDeff;
  bool compileDeff(const ExprP &e) {
    if (!callTo(e, "deff") || e->args.size() < 2) return false;
    std::string head, body;
    if (!constStr(e->args[0], head) || !constStr(e->args[1], body))
      if (!(e->args[1]->k == EK::Matrix && e->args[1]->rows.empty()))
        return gDiag.warn(file, e->line, e->col, "deff: the header and body must be known at compile time; this call fails when it is reached"), false;
    std::string text = "function " + head + "\n" + body + "\nendfunction\n";
    SciParser sub(file, text, fileId, includeStack, libDirs);
    sub.skipSeps();
    sub.parseFunction();
    for (size_t k = 0; k + 1 < sub.funcs.size(); k++) addFunction(sub.funcs[k]);  // nested in the body
    FunctionP f = sub.funcs.back();
    f->line = e->line;
    Token t;
    t.line = e->line;
    t.col = e->col;
    defineFunction(f, t);
    lastDeff = f->name;
    return true;
  }

  // exec("file.sce" [, mode]): the file's functions join this program and its commands run in place
  bool compileExec(const ExprP &e, bool print, Block &out) {
    if (!callTo(e, "exec") || e->args.empty()) return false;
    std::string spec;
    if (!constStr(e->args[0], spec))
      return gDiag.warn(file, e->line, e->col, "exec: the file name must be known at compile time; this call fails when it is reached"), false;
    fs::path q = resolvePath(spec);
    std::ifstream in(q, std::ios::binary);
    if (!in) throw CompileError(file, e->line, e->col, "exec: Cannot open file " + spec + ".");
    std::string key = fs::weakly_canonical(q).string();
    for (auto &f : *includeStack)
      if (f == key) throw CompileError(file, e->line, e->col, "exec: '" + spec + "' executes itself");
    std::stringstream ss;
    ss << in.rdbuf();
    std::string text = ss.str();
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
    includeStack->push_back(key);
    SciParser sub(q.string(), text, fileId, includeStack, libDirs);
    sub.vars = vars;
    sub.env = env;
    sub.depth = depth;
    Block b = sub.parseBlock({});
    if (!sub.is(T::Eof)) sub.fail("syntax error, unexpected " + sub.near());
    includeStack->pop_back();
    for (auto &f : sub.funcs) addFunction(f);
    vars = sub.vars;
    env = sub.env;
    // the executed file has its own display mode: exec's second argument, silent for exec(f, -1) or exec(f);
    ExprP m;
    Token t;
    t.line = e->line;
    t.col = e->col;
    if (e->args.size() > 1) m = e->args[1];
    else {
      m = mk(EK::Num, t);
      m->num = print ? 0 : -1;
      m->str = print ? "0" : "-1";
    }
    auto save = mks(SK::Expr, t), rest = mks(SK::Expr, t);
    save->e = mkCall("%sci_exec_mode", {m}, t);
    rest->e = mkCall("%sci_exec_mode", {}, t);
    out.push_back(save);
    for (auto &s : b) out.push_back(s);
    out.push_back(rest);
    return true;
  }

  void addFunction(const FunctionP &f) {
    for (auto &g : funcs)
      if (g->name == f->name) {  // a later definition replaces the earlier one
        g = f;
        return;
      }
    funcs.push_back(f);
  }

  // A function defined inside another one, or defined again, is a variable that holds the function:
  // it gets a name of its own (shown without the %number) and an assignment where it is defined.
  void defineFunction(const FunctionP &f, const Token &t) {
    bool known = depth > 0;
    for (auto &g : funcs) known = known || g->name == f->name;
    if (!known || !stmts) return addFunction(f);
    static int uid = 0;
    std::string shown = f->name;
    f->name += "%" + std::to_string(++uid);
    addFunction(f);
    auto s = mks(SK::Assign, t);
    s->lhs.push_back(mkId(shown, t));
    s->e = mkId(f->name, t);
    noteAssigned(s->lhs[0]);
    stmts->push_back(s);
  }

  void pushExprStmt(const ExprP &e, bool print, const Token &t, Block &out) {
    if (e->k == EK::Id && e->str == "deff") return;  // deff(...) alone: the function is defined
    if (compileExec(e, print, out)) return;
    if (callTo(e, "getd") || callTo(e, "genlib")) {
      std::string d;
      size_t k = e->a->name == "genlib" ? 1 : 0;
      if (e->args.size() > k && constStr(e->args[k], d)) {
        libDirs->push_back(resolvePath(d).string());
        return;
      }
    }
    auto s = mks(SK::Expr, t);
    s->e = e;
    s->print = print;
    out.push_back(s);
  }

  void parseStatement(Block &out) {
    Nested nest(*this, blockDepth, kMaxBlockDepth, "statements");
    Block *save = stmts;
    stmts = &out;
    parseStatement1(out);
    stmts = save;
  }
  void parseStatement1(Block &out) {
    const Token t = cur();
    if (t.kind == T::Kw) {
      const std::string w = t.text;
      if (w == "function") return parseFunction();
      if (w == "if") return (void)out.push_back(parseIf());
      if (w == "for") return (void)out.push_back(parseFor());
      if (w == "select" || w == "switch") return (void)out.push_back(parseSelect());
      if (w == "while") {
        next();
        auto s = mks(SK::While, t);
        s->e = parseExpr();
        if (isKw("do") || isKw("then")) next();
        s->body = parseBlock({"end", "else"});
        if (isKw("else")) fail("while ... else is not supported by octc");
        expectEnd("while");
        out.push_back(s);
        return;
      }
      if (w == "try") {
        next();
        auto s = mks(SK::Try, t);
        s->body = parseBlock({"catch", "end"});
        if (isKw("catch")) {
          next();
          s->catchb = parseBlock({"end"});
        }
        expectEnd("try");
        out.push_back(s);
        return;
      }
      if (w == "break" || w == "continue" || w == "return") {
        next();
        if (w == "return" && is(T::LParen)) {  // return(values) without targets is a plain return
          next();
          parseArgs(T::RParen);
          auto s = mks(SK::Expr, t);
          ExprP m = mk(EK::Str, t);
          m->str = "With input arguments, return / resume expects output arguments.";
          s->e = mkCall("error", {m}, t);
          out.push_back(s);
        } else if (w == "return" && !is(T::Kw) && !is(T::Newline) && !is(T::Semi) && !is(T::Comma) && !is(T::Eof)) {
          parseExpr();
          auto s = mks(SK::Expr, t);
          ExprP m = mk(EK::Str, t);
          m->str = "With input arguments, return / resume expects output arguments.";
          s->e = mkCall("error", {m}, t);
          out.push_back(s);
        }
        auto s = mks(w == "break" ? SK::Break : (w == "continue" ? SK::Continue : SK::Return), t);
        if (!is(T::Kw)) endStmt();
        out.push_back(s);
        return;
      }
      fail("syntax error, unexpected " + near());
    }
    if (looksLikeCommand()) {
      StmtP s = parseCommand();
      if (s->e->a->name == "global") return pushGlobal(s->e->args, t, out);
      if (s->e->a->name == "exec" || s->e->a->name == "deff") return pushExprStmt(s->e, s->print, t, out);
      out.push_back(s);
      return;
    }
    std::vector<ExprP> lhs;
    ExprP e;
    if (looksLikeMultiAssign()) {
      next();
      ctx.push_back('M');
      while (!is(T::RBrack)) {
        if (is(T::Comma)) {
          next();
          continue;
        }
        if (isOp("~")) {
          next();
          lhs.push_back(nullptr);
          continue;
        }
        ExprP l = parsePostfix();
        if (!isLvalue(l)) failAt(t, "syntax error, invalid assignment target");
        lhs.push_back(l);
      }
      ctx.pop_back();
      next();
    } else {
      e = parseExpr();
      if (!isOp("=")) {
        bool pr = endStmt();
        if (callTo(e, "global") || (e->k == EK::Id && e->name == "global")) return pushGlobal(e->args, t, out);
        return pushExprStmt(e, pr, t, out);
      }
      if (!isLvalue(e)) fail("syntax error, unexpected '='");
      lhs.push_back(e);
    }
    expectOp("=");
    // [x, y] = return(a, b) / resume(a, b): assign in the calling context, then return
    if ((isKw("return") || (is(T::Id) && cur().text == "resume")) && ahead().kind == T::LParen) {
      Token rt = next();
      next();
      std::vector<ExprP> args = parseArgs(T::RParen);
      for (size_t k = 0; k < lhs.size() && k < args.size(); k++) {
        if (!lhs[k] || lhs[k]->k != EK::Id) failAt(rt, "resume: only plain variable names can be returned to the caller");
        ExprP nm = mk(EK::Str, rt);
        nm->str = lhs[k]->name;
        auto s = mks(SK::Expr, rt);
        s->e = mkCall("%sci_resume", {nm, args[k]}, rt);
        out.push_back(s);
        resumed().insert(lhs[k]->name);
      }
      out.push_back(mks(SK::Return, rt));
      endStmt();
      return;
    }
    ExprP rhs;
    if (!e && lhs.size() > 1 && is(T::LParen)) {  // [a, b] = (x, y)
      size_t back = p;
      Token pt = next();
      std::vector<ExprP> vals = parseArgs(T::RParen);
      if (vals.size() > 1) {
        ExprP c = mk(EK::Cell, pt), all = mk(EK::Colon, pt);
        c->rows.push_back(vals);
        rhs = mk(EK::Index, pt);
        rhs->a = c;
        rhs->brk = '{';
        rhs->args.push_back(all);
      } else
        p = back;
    }
    if (!rhs) rhs = parseExpr();
    auto s = mks(e ? SK::Assign : SK::MultiAssign, t);
    s->lhs = lhs;
    s->e = rhs;
    if (e && e->k == EK::Id) {
      std::string v;
      if (constStr(rhs, v) && ctxTop()) env[e->name] = v;
      else env.erase(e->name);
    }
    for (auto &l : lhs)
      if (l) noteAssigned(l);
    s->print = endStmt();
    // f = deff(...) / x = exec(...) forms: deff and exec return nothing useful
    out.push_back(s);
  }
  bool ctxTop() const { return true; }

  // names assigned through resume() anywhere: every function keeps a slot for them
  static std::set<std::string> &resumed() {
    static std::set<std::string> r;
    return r;
  }

  void pushGlobal(const std::vector<ExprP> &args, const Token &t, Block &out) {
    auto s = mks(SK::Global, t);
    for (auto &a : args) {
      if (a->k != EK::Str && a->k != EK::Id) failAt(t, "global: variable names expected");
      std::string n = a->k == EK::Str ? a->str : a->name;
      s->names.push_back(n);
      s->inits.push_back(nullptr);
      vars.insert(n);
    }
    out.push_back(s);
  }

  void skipThen() {
    while (is(T::Comma) || is(T::Newline) || is(T::Semi)) next();
    if (isKw("then")) next();
  }
  StmtP parseIf() {
    Token t = next();
    auto s = mks(SK::If, t);
    ExprP c = parseExpr();
    skipThen();
    s->clauses.push_back({c, parseBlock({"elseif", "else", "end"})});
    while (isKw("elseif")) {
      next();
      c = parseExpr();
      skipThen();
      s->clauses.push_back({c, parseBlock({"elseif", "else", "end"})});
    }
    if (isKw("else")) {
      next();
      s->hasElse = true;
      s->elseb = parseBlock({"end"});
    }
    expectEnd("if");
    return s;
  }
  StmtP parseFor() {
    Token t = next();
    auto s = mks(SK::For, t);
    bool paren = is(T::LParen) && ahead().kind == T::Id && ahead(2).kind == T::Op && ahead(2).text == "=";
    if (paren) next();
    if (!is(T::Id)) fail("syntax error, unexpected " + near() + ", expecting a loop variable");
    Token v = next();
    s->var = mkId(v.text, v);
    vars.insert(v.text);
    env.erase(v.text);
    expectOp("=");
    if (paren) ctx.push_back('P');
    s->e = parseExpr();
    if (paren) {
      ctx.pop_back();
      if (!is(T::RParen)) fail("syntax error, unexpected " + near() + ", expecting ')'");
      next();
    }
    while (is(T::Comma) || is(T::Newline) || is(T::Semi)) next();
    if (isKw("do") || isKw("then")) next();
    s->body = parseBlock({"end"});
    expectEnd("for");
    return s;
  }
  StmtP parseSelect() {
    Token t = next();
    auto s = mks(SK::Switch, t);
    s->e = parseExpr();
    skipSeps();
    while (isKw("case")) {
      next();
      ExprP v = parseExpr();
      skipThen();
      s->clauses.push_back({v, parseBlock({"case", "else", "otherwise", "end"})});
    }
    if (isKw("else") || isKw("otherwise")) {
      next();
      if (isKw("then")) next();
      s->hasElse = true;
      s->elseb = parseBlock({"end"});
    }
    expectEnd("select");
    return s;
  }

  void parseFunction() {
    const Token t0 = cur();
    Token t = next();
    auto f = std::make_shared<Function>();
    f->file = file;
    f->fileId = fileId;
    f->line = t.line;
    f->scilab = true;
    auto name = [&]() -> std::string {
      if (!is(T::Id)) fail("syntax error, unexpected " + near() + ", expecting a function name");
      return next().text;
    };
    if (is(T::LBrack)) {
      next();
      while (!is(T::RBrack)) {
        if (is(T::Comma)) {
          next();
          continue;
        }
        if (!is(T::Id)) fail("syntax error in function output list, unexpected " + near());
        f->outs.push_back(next().text);
      }
      next();
      expectOp("=");
      f->name = name();
    } else {
      f->name = name();
      if (isOp("=")) {
        next();
        f->outs.push_back(f->name);
        f->name = name();
      }
    }
    if (is(T::LParen)) {
      next();
      while (!is(T::RParen)) {
        if (is(T::Comma) || is(T::Newline)) {
          next();
          continue;
        }
        if (!is(T::Id)) fail("syntax error in function parameter list, unexpected " + near());
        f->params.push_back(next().text);
      }
      next();
    }
    if (!f->outs.empty() && f->outs.back() == "varargout") {
      f->varargout = true;
      f->outs.pop_back();
    }
    if (!f->params.empty() && f->params.back() == "varargin") {
      f->varargin = true;
      f->params.pop_back();
    }
    depth++;
    std::set<std::string> saveVars;
    std::map<std::string, std::string> saveEnv;
    saveVars.swap(vars);
    saveEnv.swap(env);
    for (auto &n : f->params) vars.insert(n);
    for (auto &n : f->outs) vars.insert(n);
    vars.insert("varargin");
    vars.insert("varargout");
    skipSeps();
    while (isKw("function")) {  // nested functions may come before the arguments block
      parseStatement(f->body);
      skipSeps();
    }
    if (is(T::Id) && cur().text == "arguments" && (ahead().kind == T::Newline || ahead().kind == T::Semi)) parseArguments(f);
    {
      Block b = parseBlock({"endfunction", "end"});
      f->body.insert(f->body.end(), b.begin(), b.end());
    }
    if (!isKw("endfunction") && !isKw("end")) fail("syntax error, missing endfunction for function " + f->name);
    next();
    vars.swap(saveVars);
    env.swap(saveEnv);
    depth--;
    defineFunction(f, t0);
  }

  SourceFile parseTop() {
    SourceFile sf;
    sf.path = file;
    sf.id = fileId;
    sf.scilab = true;
    auto script = std::make_shared<Function>();
    script->file = file;
    script->fileId = fileId;
    script->isScript = true;
    script->scilab = true;
    script->line = 1;
    script->body = parseBlock({});
    if (!is(T::Eof)) fail("syntax error, unexpected " + near());
    sf.funcs = funcs;
    // a file with commands is a script; a .sci file of function definitions only is a library
    sf.isScript = !script->body.empty() || funcs.empty();
    if (sf.isScript) sf.script = script;
    return sf;
  }
};

}  // namespace

bool isScilabPath(const std::string &path) {
  std::string e = fs::path(path).extension().string();
  for (auto &c : e) c = (char)std::tolower((unsigned char)c);
  return e == ".sce" || e == ".sci" || e == ".tst";
}

SourceFile parseScilabFile(const std::string &path, const std::string &src, int id, std::vector<std::string> *libDirs) {
  std::vector<std::string> inc, libs;
  std::error_code ec;
  inc.push_back(fs::weakly_canonical(fs::path(path), ec).string());
  SciParser P(path, src, id, &inc, libDirs ? libDirs : &libs);
  return P.parseTop();
}

const std::set<std::string> &scilabResumedNames() { return SciParser::resumed(); }
void scilabAddResumed(const std::string &name) { SciParser::resumed().insert(name); }

}  // namespace octc

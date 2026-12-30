// parser.cpp - recursive-descent parser for GNU Octave (.m) sources.
// Precedence (low -> high): || , && , | , & , comparison , : , + - , * / \ .* ./ .\ ,
// unary + - ! ~ , ^ .^ ' .' (left-assoc), postfix indexing.
// SPDX-License-Identifier: MIT
#include <cctype>
#include <sstream>

#include "octc.hpp"

namespace octc {

namespace {

struct Parser {
  std::string file;
  const std::string &src;
  std::vector<Token> toks;
  size_t p = 0;
  std::vector<char> ctx;          // 'M' matrix element context, 'P' paren/index
  int indexDepth = 0;             // >0 while parsing index arguments (end is valid)
  std::set<std::string> vars;     // names known as variables in the current function
  int curFileId = 0;
  bool terminated = false;        // every function in the file is closed by end/endfunction (nesting allowed)
  std::vector<Function *> fnStack;  // functions being parsed (innermost last)

  Parser(const std::string &f, const std::string &s) : file(f), src(s) { toks = lex(s, f); }

  const Token &cur() const { return toks[p]; }
  const Token &ahead(size_t k = 1) const { return toks[std::min(p + k, toks.size() - 1)]; }
  bool is(T k) const { return cur().kind == k; }
  bool isOp(const char *o) const { return cur().kind == T::Op && cur().text == o; }
  bool isKw(const char *w) const { return cur().kind == T::Kw && cur().text == w; }
  Token next() { return toks[p < toks.size() - 1 ? p++ : p]; }

  [[noreturn]] void fail(const std::string &m) {
    throw CompileError(file, cur().line, cur().col, m);
  }
  [[noreturn]] void failAt(const Token &t, const std::string &m) { throw CompileError(file, t.line, t.col, m); }

  void expectOp(const char *o) {
    if (!isOp(o)) fail(std::string("parse error: expected '") + o + "' near '" + cur().text + "'");
    next();
  }
  void expect(T k, const char *what) {
    if (!is(k)) fail(std::string("parse error: expected ") + what + " near '" + cur().text + "'");
    next();
  }

  bool inMatrix() const { return !ctx.empty() && ctx.back() == 'M'; }

  ExprP mk(EK k, const Token &t) {
    auto e = std::make_shared<Expr>(k);
    e->line = t.line;
    e->col = t.col;
    return e;
  }

  // Every recursive rule holds one of these, so that absurd nesting is an error and not a stack overflow.
  int exprDepth = 0, blockDepth = 0;
  struct Nested {
    int &d;
    Nested(Parser &p, int &depth, int most, const char *what) : d(depth) {
      if (d >= most) p.fail(std::string("parse error: ") + what + " nested more than " + std::to_string(most) + " deep");
      d++;
    }
    ~Nested() { d--; }
  };

  // ---------------------------------------------------------------- expressions
  ExprP parseExpr() {
    Nested nest(*this, exprDepth, kMaxExprDepth, "expressions");
    return parseOrOr();
  }

  ExprP parseOrOr() {
    ExprP l = parseAndAnd();
    while (isOp("||")) {
      Token t = next();
      ExprP r = parseAndAnd();
      ExprP e = mk(EK::OrOr, t);
      e->a = l;
      e->b = r;
      l = e;
    }
    return l;
  }
  ExprP parseAndAnd() {
    ExprP l = parseOr();
    while (isOp("&&")) {
      Token t = next();
      ExprP r = parseOr();
      ExprP e = mk(EK::AndAnd, t);
      e->a = l;
      e->b = r;
      l = e;
    }
    return l;
  }
  ExprP bin(int op, const Token &t, ExprP l, ExprP r) {
    ExprP e = mk(EK::Bin, t);
    e->op = op;
    e->a = l;
    e->b = r;
    return e;
  }
  ExprP parseOr() {
    ExprP l = parseAnd();
    while (isOp("|")) {
      Token t = next();
      ExprP r = parseAnd();
      l = bin(B_OR, t, l, r);
    }
    return l;
  }
  ExprP parseAnd() {
    ExprP l = parseCmp();
    while (isOp("&")) {
      Token t = next();
      ExprP r = parseCmp();
      l = bin(B_AND, t, l, r);
    }
    return l;
  }
  ExprP parseCmp() {
    ExprP l = parseRange();
    for (;;) {
      int op = -1;
      if (isOp("==")) op = B_EQ;
      else if (isOp("~=") || isOp("!=")) op = B_NE;
      else if (isOp("<")) op = B_LT;
      else if (isOp("<=")) op = B_LE;
      else if (isOp(">")) op = B_GT;
      else if (isOp(">=")) op = B_GE;
      if (op < 0) break;
      Token t = next();
      ExprP r = parseRange();
      l = bin(op, t, l, r);
    }
    return l;
  }
  bool colonEndsArg() const {
    // a ':' followed by ',' or ')' or '}' inside an index is a magic colon
    const Token &n = ahead();
    return n.kind == T::Comma || n.kind == T::RParen || n.kind == T::RBrace;
  }
  ExprP parseRange() {
    if (isOp(":") && indexDepth > 0 && colonEndsArg()) {
      Token t = next();
      return mk(EK::Colon, t);
    }
    ExprP l = parseAdd();
    if (isOp(":")) {
      Token t = next();
      ExprP m = parseAdd();
      ExprP e = mk(EK::Range, t);
      e->a = l;
      if (isOp(":")) {
        next();
        ExprP h = parseAdd();
        e->b = m;
        e->c = h;
      } else {
        e->c = m;
      }
      return e;
    }
    return l;
  }
  ExprP parseAdd() {
    ExprP l = parseMul();
    for (;;) {
      int op = -1;
      if (isOp("+")) op = B_ADD;
      else if (isOp("-")) op = B_SUB;
      if (op < 0) break;
      const Token &t0 = cur();
      if (inMatrix() && t0.sb && !ahead().sb) break;  // [a -b] -> two elements
      Token t = next();
      ExprP r = parseMul();
      l = bin(op, t, l, r);
    }
    return l;
  }
  ExprP parseMul() {
    ExprP l = parseUnary();
    for (;;) {
      int op = -1;
      if (isOp("*")) op = B_MUL;
      else if (isOp("/")) op = B_DIV;
      else if (isOp("\\")) op = B_LDIV;
      else if (isOp(".*")) op = B_EMUL;
      else if (isOp("./")) op = B_EDIV;
      else if (isOp(".\\")) op = B_ELDIV;
      if (op < 0) break;
      Token t = next();
      ExprP r = parseUnary();
      l = bin(op, t, l, r);
    }
    return l;
  }
  ExprP parseUnary() {
    if (isOp("-") || isOp("+") || isOp("!") || isOp("~") || isOp("++") || isOp("--")) {
      Nested nest(*this, exprDepth, kMaxExprDepth, "operators");
      Token t = next();
      ExprP x = parseUnary();
      if (t.text == "++" || t.text == "--") {
        if (!x || x->k != EK::Id) fail("parse error: prefix ++/-- requires a plain variable");
        ExprP e = mk(EK::Un, t);
        e->op = t.text == "++" ? U_PREINC : U_PREDEC;
        e->a = x;
        return e;
      }
      if (t.text == "+") {
        ExprP e = mk(EK::Un, t);
        e->op = U_PLUS;
        e->a = x;
        return e;
      }
      if (t.text == "-") {
        // fold negative numeric literals
        if (x->k == EK::Num && !x->paren && !x->imag) {  // -1i is -0-1i
          x->num = -x->num;
          x->str = "-" + x->str;
          return x;
        }
        ExprP e = mk(EK::Un, t);
        e->op = U_NEG;
        e->a = x;
        return e;
      }
      ExprP e = mk(EK::Un, t);
      e->op = U_NOT;
      e->a = x;
      return e;
    }
    return parsePower();
  }
  ExprP parsePowerOperand() {
    if (isOp("-") || isOp("+") || isOp("!") || isOp("~")) {
      Nested nest(*this, exprDepth, kMaxExprDepth, "operators");
      Token t = next();
      ExprP x = parsePowerOperand();
      ExprP e = mk(EK::Un, t);
      e->op = t.text == "-" ? U_NEG : (t.text == "+" ? U_PLUS : U_NOT);
      e->a = x;
      return e;
    }
    return parsePostfix();
  }
  ExprP parsePower() {
    ExprP l = parsePostfix();
    for (;;) {
      if (isOp("^") || isOp(".^")) {
        Token t = next();
        ExprP r = parsePowerOperand();  // ^ is LEFT-associative in Octave: 2^3^2 == (2^3)^2 == 64
        l = bin(t.text == "^" ? B_POW : B_EPOW, t, l, r);
        continue;
      }
      if (isOp("'") || isOp(".'")) {
        Token t = next();
        ExprP e = mk(EK::Postfix, t);
        e->op = t.text == "'" ? U_CTRANSPOSE : U_TRANSPOSE;
        e->a = l;
        l = parsePostfixTail(e);  // Octave allows indexing the result: Z.'(idx), x'(:)
        continue;
      }
      break;
    }
    return l;
  }

  std::vector<ExprP> parseArgs(T close) {
    std::vector<ExprP> args;
    ctx.push_back('P');
    indexDepth++;
    while (is(T::Newline)) next();
    if (!is(close)) {
      for (;;) {
        while (is(T::Newline)) next();
        args.push_back(parseValueOrAssign());
        while (is(T::Newline)) next();
        if (is(T::Comma)) {
          next();
          continue;
        }
        break;
      }
    }
    indexDepth--;
    ctx.pop_back();
    if (!is(close)) fail(std::string("parse error: expected '") + (close == T::RParen ? ")" : "}") + "' near '" + cur().text + "'");
    next();
    return args;
  }

  // Inside parentheses Octave accepts an assignment as a value: if (! iscell (x = f ())) ...
  ExprP parseValueOrAssign() {
    ExprP e = parseExpr();
    bool multi = e && e->k == EK::Matrix && e->rows.size() == 1 && !e->rows[0].empty();
    if (multi)
      for (auto &x : e->rows[0])
        if (!x || !isLvalue(x)) multi = false;
    if (e && !e->paren && isOp("=") && (isLvalue(e) || multi)) {
      // ([a, b] = f ()) yields the first output
      Token t = next();
      ExprP x = mk(EK::AssignExpr, t);
      x->a = e;
      if (multi)
        for (auto &l : e->rows[0]) noteAssigned(l);
      else
        noteAssigned(e);
      x->b = parseValueOrAssign();
      return x;
    }
    return e;
  }

  ExprP parsePostfix() { return parsePostfixTail(parsePrimary()); }

  ExprP parsePostfixTail(ExprP e) {
    for (;;) {
      if (is(T::LParen)) {
        if (inMatrix() && cur().sb) break;  // [f (1)] -> two elements
        Token t = next();
        ExprP x = mk(EK::Index, t);
        x->a = e;
        x->line = e->line;  // an index/call is positioned at its base, as Octave reports it
        x->col = e->col;
        x->brk = '(';
        x->args = parseArgs(T::RParen);
        e = x;
        continue;
      }
      if (is(T::LBrace)) {
        if (inMatrix() && cur().sb) break;
        Token t = next();
        ExprP x = mk(EK::Index, t);
        x->a = e;
        x->line = e->line;
        x->col = e->col;
        x->brk = '{';
        x->args = parseArgs(T::RBrace);
        e = x;
        continue;
      }
      if (isOp(".") && !(inMatrix() && cur().sb)) {
        Token t = next();
        if (is(T::Id) || is(T::Kw)) {
          Token n = next();
          ExprP x = mk(EK::Field, t);
          x->a = e;
          x->name = n.text;
          e = x;
          continue;
        }
        if (is(T::LParen)) {
          next();
          ctx.push_back('P');
          ExprP nm = parseExpr();
          ctx.pop_back();
          expect(T::RParen, "')'");
          ExprP x = mk(EK::DynField, t);
          x->a = e;
          x->b = nm;
          e = x;
          continue;
        }
        fail("parse error: invalid use of '.'");
      }
      break;
    }
    return e;
  }

  ExprP parseMatrix(T close, EK kind, const Token &open) {
    ExprP m = mk(kind, open);
    ctx.push_back('M');
    std::vector<ExprP> row;
    auto endRow = [&]() {
      if (!row.empty()) m->rows.push_back(row);
      row.clear();
    };
    for (;;) {
      if (is(close)) {
        next();
        break;
      }
      if (is(T::Eof)) fail("parse error: unterminated matrix literal");
      if (is(T::Semi) || is(T::Newline)) {
        next();
        endRow();
        continue;
      }
      if (is(T::Comma)) {
        next();
        continue;
      }
      row.push_back(parseExpr());
    }
    endRow();
    ctx.pop_back();
    return m;
  }

  ExprP parsePrimary() {
    const Token &t = cur();
    switch (t.kind) {
      case T::Num: {
        Token n = next();
        ExprP e = mk(EK::Num, n);
        e->num = n.num;
        e->imag = n.imag;
        e->str = n.text + (n.imag ? "i" : "");
        return e;
      }
      case T::Str: {
        Token n = next();
        ExprP e = mk(EK::Str, n);
        e->str = n.text;
        e->dq = n.dq;
        return e;
      }
      case T::Id: {
        Token n = next();
        if (isOp("@") && !cur().sb && ahead().kind == T::Id && !ahead().sb) {
          // name@Super(args): superclass constructor / method call inside a classdef
          next();
          std::string sup = next().text;
          while (isOp(".") && ahead().kind == T::Id) {
            next();
            sup += "." + next().text;
          }
          ExprP e = mk(EK::SuperCall, n);
          e->name = n.text;
          e->str = sup;
          if (is(T::LParen) && !(inMatrix() && cur().sb)) {
            next();
            e->args = parseArgs(T::RParen);
          }
          return e;
        }
        ExprP e = mk(EK::Id, n);
        e->name = n.text;
        return e;
      }
      case T::LParen: {
        Token n = next();
        ctx.push_back('P');
        int saveIdx = indexDepth;
        ExprP e = parseValueOrAssign();
        indexDepth = saveIdx;
        ctx.pop_back();
        expect(T::RParen, "')'");
        e->paren = true;
        (void)n;
        return e;
      }
      case T::LBrack: {
        Token n = next();
        return parseMatrix(T::RBrack, EK::Matrix, n);
      }
      case T::LBrace: {
        Token n = next();
        return parseMatrix(T::RBrace, EK::Cell, n);
      }
      case T::Kw:
        if (t.text == "end" && indexDepth > 0) {
          Token n = next();
          return mk(EK::End, n);
        }
        fail("parse error near keyword '" + t.text + "'");
      case T::Op:
        if (t.text == "@") {
          Token n = next();
          if (is(T::LParen)) {
            next();
            ExprP e = mk(EK::Anon, n);
            while (!is(T::RParen)) {
              if (is(T::Id)) e->params.push_back(next().text);
              else if (isOp("~")) {
                next();
                e->params.push_back("~");
              } else fail("parse error in anonymous function parameter list");
              if (is(T::Comma)) next();
              else if (!is(T::RParen)) fail("parse error in anonymous function parameter list");
            }
            next();
            // body: parse with fresh context (not in matrix)
            std::vector<char> saveCtx;
            saveCtx.swap(ctx);
            int saveIdx = indexDepth;
            indexDepth = 0;
            e->a = parseExpr();
            indexDepth = saveIdx;
            ctx.swap(saveCtx);
            return e;
          }
          if (is(T::Id)) {
            std::string name = next().text;
            while (isOp(".") && ahead().kind == T::Id) {
              next();
              name += "." + next().text;
            }
            ExprP e = mk(EK::FHandle, n);
            e->name = name;
            return e;
          }
          fail("parse error after '@'");
        }
        if (t.text == ":" && indexDepth > 0) {
          Token n = next();
          return mk(EK::Colon, n);
        }
        fail("parse error near '" + t.text + "'");
      default:
        if (t.kind == T::Eof) fail("parse error: unexpected end of input");
        fail("parse error near '" + t.text + "'");
    }
  }

  // ---------------------------------------------------------------- statements
  bool stmtEnd() const { return is(T::Newline) || is(T::Semi) || is(T::Comma) || is(T::Eof); }

  // consume statement terminator; returns true if output should print
  bool endStmt() {
    if (is(T::Semi)) {
      next();
      if (is(T::Newline)) next();
      return false;
    }
    if (is(T::Comma) || is(T::Newline)) {
      next();
      return true;
    }
    if (is(T::Eof)) return true;
    // statement directly followed by a keyword is allowed (e.g. "if x disp(1) end")
    if (is(T::Kw)) return true;
    fail("parse error near '" + cur().text + "'");
  }

  void skipNewlines() {
    while (is(T::Newline) || is(T::Semi) || is(T::Comma)) next();
  }

  bool isTerminator(const std::set<std::string> &terms) const {
    return is(T::Eof) || (cur().kind == T::Kw && terms.count(cur().text));
  }

  Block parseBlock(const std::set<std::string> &terms) {
    Block b;
    for (;;) {
      skipNewlines();
      if (isTerminator(terms)) break;
      if (isKw("function")) {
        if (terminated && !fnStack.empty()) {  // nested function: belongs to the enclosing function
          Function *parent = fnStack.back();
          FunctionP nf = parseFunction(curFileId);
          nf->parent = parent;
          parent->nested.push_back(nf);
          continue;
        }
        break;
      }
      b.push_back(parseStatement());
    }
    return b;
  }

  void expectEnd(const char *alt) {
    if (isKw("end") || isKw(alt)) {
      next();
      return;
    }
    fail(std::string("parse error: expected 'end' or '") + alt + "' near '" + cur().text + "'");
  }

  StmtP mks(SK k, const Token &t) {
    auto s = std::make_shared<Stmt>(k);
    s->line = t.line;
    s->col = t.col;
    return s;
  }

  void noteAssigned(const ExprP &lhs) {
    ExprP r = lhs;
    while (r && (r->k == EK::Index || r->k == EK::Field || r->k == EK::DynField)) r = r->a;
    if (r && r->k == EK::Id) vars.insert(r->name);
  }

  bool isLvalue(const ExprP &e) const {
    ExprP r = e;
    while (r && (r->k == EK::Index || r->k == EK::Field || r->k == EK::DynField)) r = r->a;
    return r && r->k == EK::Id && !e->paren;
  }

  // Detect "[a, b] = ..." multi-assignment.
  bool looksLikeMultiAssign() const {
    if (!is(T::LBrack)) return false;
    int depth = 0;
    for (size_t k = p; k < toks.size(); k++) {
      const Token &t = toks[k];
      if (t.kind == T::LBrack || t.kind == T::LParen || t.kind == T::LBrace) depth++;
      else if (t.kind == T::RBrack || t.kind == T::RParen || t.kind == T::RBrace) {
        depth--;
        if (depth == 0) {
          const Token &n = toks[std::min(k + 1, toks.size() - 1)];
          return n.kind == T::Op && n.text == "=";
        }
      } else if (t.kind == T::Newline || t.kind == T::Eof) return false;
    }
    return false;
  }

  // Command syntax: "hold on", "format long", "pkg load x", "warning off all"
  bool looksLikeCommand() const {
    if (!is(T::Id)) return false;
    if (vars.count(cur().text)) return false;
    const Token &n = ahead();
    if (n.line != cur().line || !n.sb) return false;
    switch (n.kind) {
      case T::Id: case T::Num: case T::Kw: return true;
      case T::Str: return true;
      case T::Op: {
        if (n.text == "=" || n.text == "'" ) return false;
        if (n.text == "@") return false;
        // binary operator followed by whitespace -> expression
        const Token &nn = ahead(2);
        static const std::set<std::string> binops = {"+", "-", "*", "/", "\\", "^", ".*", "./", ".\\", ".^", "==",
                                                     "~=", "!=", "<", "<=", ">", ">=", "&", "|", "&&", "||", ":"};
        if (binops.count(n.text)) return !nn.sb && nn.line == n.line && nn.kind != T::Newline && nn.kind != T::Eof;
        return false;
      }
      default: return false;
    }
  }

  StmtP parseCommand() {
    Token nameTok = next();
    size_t q = toks[p].off;
    // collect raw text to end of line (or ; / , outside quotes)
    std::vector<std::string> words;
    std::string w;
    bool inq = false, indq = false, any = false;
    size_t k = q;
    for (; k < src.size(); k++) {
      char c = src[k];
      if (indq) {
        if (c == '\\' && k + 1 < src.size() && src[k + 1] == '"') {
          w += '"';
          k++;
        } else if (c == '"') indq = false;
        else if (c == '\n') break;
        else w += c;
        continue;
      }
      if (inq) {
        if (c == '\'') {
          if (k + 1 < src.size() && src[k + 1] == '\'') {
            w += '\'';
            k++;
          } else inq = false;
        } else if (c == '\n') break;
        else w += c;
        continue;
      }
      if (c == '\n' || c == ';' || c == ',' || c == '%' || c == '#') break;
      if (c == '"') {
        indq = true;
        any = true;
        continue;
      }
      if (c == '\'' ) {
        inq = true;
        any = true;
        continue;
      }
      if (c == ' ' || c == '\t' || c == '\r') {
        if (any) words.push_back(w);
        w.clear();
        any = false;
        continue;
      }
      w += c;
      any = true;
    }
    if (any) words.push_back(w);
    // skip tokens up to k
    while (!is(T::Eof) && toks[p].off < k) next();
    auto s = mks(SK::Expr, nameTok);
    ExprP call = mk(EK::Index, nameTok);
    ExprP id = mk(EK::Id, nameTok);
    id->name = nameTok.text;
    call->a = id;
    call->brk = '(';
    for (auto &x : words) {
      ExprP a = mk(EK::Str, nameTok);
      a->str = x;
      call->args.push_back(a);
    }
    s->e = call;
    s->print = endStmt();
    return s;
  }

  StmtP parseStatement() {
    Nested nest(*this, blockDepth, kMaxBlockDepth, "statements");
    const Token t = cur();
    if (t.kind == T::Kw) {
      const std::string &w = t.text;
      if (w == "if") return parseIf();
      if (w == "while") {
        next();
        auto s = mks(SK::While, t);
        s->e = parseExpr();
        s->body = parseBlock({"end", "endwhile"});
        expectEnd("endwhile");
        return s;
      }
      if (w == "do") {
        next();
        auto s = mks(SK::DoUntil, t);
        s->body = parseBlock({"until"});
        if (!isKw("until")) fail("parse error: expected 'until'");
        next();
        s->e = parseExpr();
        return s;
      }
      if (w == "for" || w == "parfor") return parseFor();
      if (w == "switch") return parseSwitch();
      if (w == "try") return parseTry();
      if (w == "unwind_protect") {
        next();
        auto s = mks(SK::Unwind, t);
        s->body = parseBlock({"unwind_protect_cleanup", "end_unwind_protect", "end"});
        if (isKw("unwind_protect_cleanup")) {
          next();
          s->catchb = parseBlock({"end_unwind_protect", "end"});
        }
        expectEnd("end_unwind_protect");
        return s;
      }
      if (w == "break" || w == "continue" || w == "return") {
        next();
        auto s = mks(w == "break" ? SK::Break : (w == "continue" ? SK::Continue : SK::Return), t);
        if (!is(T::Kw) && !is(T::Eof)) endStmt();
        return s;
      }
      if (w == "global" || w == "persistent") {
        next();
        auto s = mks(w == "global" ? SK::Global : SK::Persistent, t);
        while (is(T::Id)) {
          std::string n = next().text;
          s->names.push_back(n);
          vars.insert(n);
          if (isOp("=")) {
            next();
            s->inits.push_back(parseExpr());
          } else {
            s->inits.push_back(nullptr);
          }
          if (is(T::Comma) && ahead().kind == T::Id) next();
        }
        if (!is(T::Eof) && !is(T::Kw)) endStmt();
        return s;
      }
      fail("parse error near keyword '" + w + "'");
    }
    if (looksLikeCommand()) return parseCommand();
    if (looksLikeMultiAssign()) {
      Token ob = next();  // [
      auto s = mks(SK::MultiAssign, t);
      ctx.push_back('M');
      while (!is(T::RBrack)) {
        if (is(T::Comma)) {
          next();
          continue;
        }
        if (isOp("~") || isOp("!")) {
          next();
          s->lhs.push_back(nullptr);
          continue;
        }
        ExprP l = parsePostfix();
        if (!isLvalue(l)) failAt(ob, "invalid assignment target in multiple assignment");
        s->lhs.push_back(l);
      }
      ctx.pop_back();
      next();       // ]
      expectOp("=");
      s->e = parseValueOrAssign();
      for (auto &l : s->lhs)
        if (l) noteAssigned(l);
      s->print = endStmt();
      return s;
    }
    ExprP e = parseExpr();
    if (isOp("=")) {
      if (!isLvalue(e)) fail("parse error: invalid assignment target");
      next();
      auto s = mks(SK::Assign, t);
      s->lhs.push_back(e);
      s->e = parseValueOrAssign();
      noteAssigned(e);
      s->print = endStmt();
      return s;
    }
    if (cur().kind == T::Op && (cur().text == "+=" || cur().text == "-=" || cur().text == "*=" || cur().text == "/=" ||
                                cur().text == "^=")) {
      if (!isLvalue(e)) fail("parse error: invalid assignment target");
      std::string o = next().text;
      auto s = mks(SK::Assign, t);
      s->lhs.push_back(e);
      s->aop = o == "+=" ? B_ADD : o == "-=" ? B_SUB : o == "*=" ? B_MUL : o == "/=" ? B_DIV : B_POW;
      s->e = parseExpr();
      noteAssigned(e);
      s->print = endStmt();
      return s;
    }
    if (isOp("++") || isOp("--")) {
      if (!isLvalue(e)) fail("parse error: invalid increment target");
      Token o = next();
      auto s = mks(SK::Assign, t);
      s->lhs.push_back(e);
      s->aop = o.text == "++" ? B_ADD : B_SUB;
      ExprP one = mk(EK::Num, o);
      one->num = 1;
      one->str = "1";
      s->e = one;
      noteAssigned(e);
      s->print = endStmt();
      return s;
    }
    auto s = mks(SK::Expr, t);
    s->e = e;
    s->print = endStmt();
    return s;
  }

  StmtP parseIf() {
    Token t = next();  // if
    auto s = mks(SK::If, t);
    ExprP c = parseExpr();
    Block b = parseBlock({"elseif", "else", "end", "endif"});
    s->clauses.push_back({c, b});
    for (;;) {
      if (isKw("elseif")) {
        next();
        skipNewlinesOnly();
        ExprP c2 = parseExpr();
        Block b2 = parseBlock({"elseif", "else", "end", "endif"});
        s->clauses.push_back({c2, b2});
        continue;
      }
      if (isKw("else")) {
        next();
        s->hasElse = true;
        s->elseb = parseBlock({"end", "endif"});
      }
      break;
    }
    expectEnd("endif");
    return s;
  }
  void skipNewlinesOnly() {
    while (is(T::Newline)) next();
  }

  StmtP parseFor() {
    Token t = next();
    auto s = mks(SK::For, t);
    bool paren = false;
    if (is(T::LParen)) {
      // for (i = 1:n) form: detect "( id ="
      if (ahead().kind == T::Id && ahead(2).kind == T::Op && ahead(2).text == "=") {
        paren = true;
        next();
      }
    }
    if (!is(T::Id)) fail("parse error: invalid for loop variable");
    Token v = next();
    ExprP var = mk(EK::Id, v);
    var->name = v.text;
    vars.insert(v.text);
    s->var = var;
    expectOp("=");
    if (paren) ctx.push_back('P');
    s->e = parseExpr();
    if (paren) {
      if (is(T::Comma)) {  // parfor (i = 1:n, maxproc)
        next();
        parseExpr();
      }
      ctx.pop_back();
      expect(T::RParen, "')'");
    }
    s->body = parseBlock({"end", "endfor", "endparfor"});
    if (isKw("end") || isKw("endfor") || isKw("endparfor")) next();
    else fail("parse error: expected 'end' or 'endfor'");
    return s;
  }

  StmtP parseSwitch() {
    Token t = next();
    auto s = mks(SK::Switch, t);
    s->e = parseExpr();
    skipNewlines();
    while (isKw("case")) {
      next();
      ExprP v = parseExpr();
      Block b = parseBlock({"case", "otherwise", "end", "endswitch"});
      s->clauses.push_back({v, b});
    }
    if (isKw("otherwise")) {
      next();
      s->hasElse = true;
      s->elseb = parseBlock({"end", "endswitch"});
    }
    expectEnd("endswitch");
    return s;
  }

  StmtP parseTry() {
    Token t = next();
    auto s = mks(SK::Try, t);
    if (is(T::Comma)) next();
    s->body = parseBlock({"catch", "end", "end_try_catch"});
    if (isKw("catch")) {
      Token c = next();
      if (is(T::Id) && cur().line == c.line) {
        const Token &n = ahead();
        if (n.kind == T::Newline || n.kind == T::Semi || n.kind == T::Comma || n.kind == T::Eof || n.line != cur().line) {
          s->ident = next().text;
          vars.insert(s->ident);
        }
      }
      s->catchb = parseBlock({"end", "end_try_catch"});
    }
    expectEnd("end_try_catch");
    return s;
  }

  FunctionP parseFunction(int fileId, bool decl = false) {
    Token t = decl ? cur() : next();  // function (declaration-only: first token of the signature)
    auto f = std::make_shared<Function>();
    f->file = file;
    f->fileId = fileId;
    f->line = t.line;
    std::set<std::string> saveVars;
    saveVars.swap(vars);
    // outputs
    if (is(T::LBrack)) {
      next();
      while (!is(T::RBrack)) {
        if (is(T::Comma)) {
          next();
          continue;
        }
        if (!is(T::Id)) fail("parse error in function output list");
        f->outs.push_back(next().text);
      }
      next();
      expectOp("=");
      if (!is(T::Id) && !isKw("end")) fail("parse error: expected function name");
      f->name = next().text;
    } else {
      if (!is(T::Id) && !isKw("end")) fail("parse error: expected function name");
      std::string first = next().text;
      if (isOp("=")) {
        next();
        f->outs.push_back(first);
        if (!is(T::Id) && !isKw("end")) fail("parse error: expected function name");
        f->name = next().text;
      } else {
        f->name = first;
      }
    }
    // property/class style names a.b are not supported
    while (isOp(".") && ahead().kind == T::Id) {
      next();
      f->name += "." + next().text;
    }
    if (is(T::LParen)) {
      next();
      while (!is(T::RParen)) {
        if (is(T::Comma)) {
          next();
          continue;
        }
        if (isOp("~")) {
          next();
          f->params.push_back("~");
          continue;
        }
        if (!is(T::Id)) fail("parse error in function parameter list");
        std::string pn = next().text;
        if (isOp("=")) {  // default values are not Octave syntax; reject clearly
          fail("parse error: default parameter values are not supported");
        }
        f->params.push_back(pn);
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
    for (auto &n : f->params) vars.insert(n);
    for (auto &n : f->outs) vars.insert(n);
    if (f->varargin) vars.insert("varargin");
    if (f->varargout) vars.insert("varargout");
    if (decl) {
      f->declOnly = true;
      vars.swap(saveVars);
      return f;
    }
    fnStack.push_back(f.get());
    f->body = parseBlock({"end", "endfunction"});
    fnStack.pop_back();
    if (isKw("end") || isKw("endfunction")) next();
    vars.swap(saveVars);
    return f;
  }

  // True when every `function` in the file is closed by end/endfunction, i.e. a `function`
  // inside another function's body is a nested function (not the start of the next one).
  bool filePrescanTerminated() const {
    static const std::set<std::string> openers = {"if", "while", "for", "parfor", "switch", "try", "unwind_protect",
                                                  "function", "do"};
    static const std::set<std::string> closers = {"end", "endif", "endwhile", "endfor", "endparfor", "endswitch",
                                                  "end_try_catch", "end_unwind_protect", "endfunction", "until"};
    int depth = 0, br = 0;
    bool anyFn = false;
    for (const Token &t : toks) {
      if (t.kind == T::LParen || t.kind == T::LBrack || t.kind == T::LBrace) br++;
      else if (t.kind == T::RParen || t.kind == T::RBrack || t.kind == T::RBrace) br = br > 0 ? br - 1 : 0;
      else if (t.kind == T::Kw && br == 0) {
        if (openers.count(t.text)) {
          depth++;
          if (t.text == "function") anyFn = true;
        } else if (closers.count(t.text)) depth--;
      }
    }
    return anyFn && depth == 0;
  }

  // ---------------------------------------------------------------- classdef
  using Attrs = std::map<std::string, std::string>;

  Attrs parseAttrs() {
    Attrs a;
    if (!is(T::LParen)) return a;
    next();
    while (!is(T::Eof)) {
      while (is(T::Comma) || is(T::Newline)) next();
      if (is(T::RParen)) {
        next();
        break;
      }
      std::string nm;
      if (isOp("~") || isOp("!")) {
        next();
        nm = "~";
      }
      if (!(is(T::Id) || is(T::Kw))) fail("parse error in attribute list near '" + cur().text + "'");
      nm += next().text;
      std::string val = "true";
      if (isOp("=")) {
        next();
        val.clear();
        int d = 0;
        while (!is(T::Eof)) {
          if (d == 0 && (is(T::Comma) || is(T::RParen))) break;
          if (is(T::LBrace) || is(T::LParen) || is(T::LBrack)) d++;
          if (is(T::RBrace) || is(T::RParen) || is(T::RBrack)) d--;
          val += cur().text;
          next();
        }
      }
      if (nm[0] == '~') {
        nm = nm.substr(1);
        val = "false";
      }
      a[nm] = val;
    }
    return a;
  }
  static bool attrTrue(const Attrs &a, const char *k) {
    auto it = a.find(k);
    return it != a.end() && it->second != "false" && it->second != "0";
  }
  bool atBlockEnd(const char *alt) const { return isKw("end") || (is(T::Id) && cur().text == alt); }

  void parsePropsBlock(ClassDef &cd) {
    next();  // properties
    Attrs a = parseAttrs();
    std::string acc = a.count("Access") ? a["Access"] : "public";
    std::string getA = a.count("GetAccess") ? a["GetAccess"] : acc, setA = a.count("SetAccess") ? a["SetAccess"] : acc;
    for (;;) {
      skipNewlines();
      if (is(T::Eof)) fail("parse error: unterminated properties block");
      if (atBlockEnd("endproperties")) {
        next();
        break;
      }
      if (!is(T::Id)) fail("parse error in properties block near '" + cur().text + "'");
      PropDef p;
      p.line = cur().line;
      p.name = next().text;
      int d = 0;
      while (!is(T::Eof)) {  // skip property validation syntax up to '=' or the end of the entry
        if (d == 0 && (is(T::Newline) || is(T::Semi) || is(T::Comma) || isOp("="))) break;
        if (is(T::LBrace) || is(T::LParen) || is(T::LBrack)) d++;
        if (is(T::RBrace) || is(T::RParen) || is(T::RBrack)) d--;
        next();
      }
      if (isOp("=")) {
        next();
        p.init = parseExpr();
      }
      p.constant = attrTrue(a, "Constant");
      p.dependent = attrTrue(a, "Dependent");
      p.hidden = attrTrue(a, "Hidden");
      p.transient = attrTrue(a, "Transient");
      p.getAccess = getA;
      p.setAccess = setA;
      cd.props.push_back(p);
      if (is(T::Semi) || is(T::Comma)) next();
    }
  }

  void parseMethodsBlock(ClassDef &cd, int id) {
    next();  // methods
    Attrs a = parseAttrs();
    bool st = attrTrue(a, "Static"), abs = attrTrue(a, "Abstract"), hid = attrTrue(a, "Hidden");
    std::string acc = a.count("Access") ? a["Access"] : "public";
    for (;;) {
      skipNewlines();
      if (is(T::Eof)) fail("parse error: unterminated methods block");
      if (atBlockEnd("endmethods")) {
        next();
        break;
      }
      MethodDef m;
      m.isStatic = st;
      m.isAbstract = abs;
      m.hidden = hid;
      m.access = acc;
      if (isKw("function")) m.fn = parseFunction(id);
      else m.fn = parseFunction(id, true);  // signature only: body lives in @Class/name.m (or abstract)
      m.fn->isStatic = st;
      if (m.fn->name == cd.name) m.fn->isCtor = true;
      cd.methods.push_back(m);
    }
  }

  void skipBlockDecl(const char *alt) {
    next();
    parseAttrs();
    while (!is(T::Eof) && !atBlockEnd(alt)) next();
    if (!is(T::Eof)) next();
  }

  void parseClassdef(SourceFile &sf, int id) {
    Token ct = next();  // classdef
    auto cd = std::make_shared<ClassDef>();
    cd->line = ct.line;
    Attrs ca = parseAttrs();
    cd->isAbstract = attrTrue(ca, "Abstract");
    if (!is(T::Id)) fail("parse error: expected class name");
    cd->name = next().text;
    if (isOp("<")) {
      next();
      for (;;) {
        if (!is(T::Id)) fail("parse error: expected superclass name");
        std::string n = next().text;
        while (isOp(".") && ahead().kind == T::Id) {
          next();
          n += "." + next().text;
        }
        cd->supers.push_back(n);
        if (isOp("&")) {
          next();
          continue;
        }
        break;
      }
    }
    for (;;) {
      skipNewlines();
      if (is(T::Eof)) fail("parse error: unterminated classdef");
      if (atBlockEnd("endclassdef")) {
        next();
        break;
      }
      if (!is(T::Id)) fail("parse error in classdef near '" + cur().text + "'");
      const std::string kw = cur().text;
      if (kw == "properties") parsePropsBlock(*cd);
      else if (kw == "methods") parseMethodsBlock(*cd, id);
      else if (kw == "events") skipBlockDecl("endevents");
      else if (kw == "enumeration") skipBlockDecl("endenumeration");
      else fail("parse error in classdef near '" + kw + "'");
    }
    for (auto &m : cd->methods) m.fn->ownerClass = cd->name;
    sf.cls = cd;
  }

  SourceFile parseFileTop(int id) {
    SourceFile sf;
    sf.path = file;
    sf.id = id;
    // decide script vs function file: first non-comment token
    size_t q = 0;
    while (q < toks.size() && (toks[q].kind == T::Newline || toks[q].kind == T::Semi)) q++;
    bool funcFile = q < toks.size() && toks[q].kind == T::Kw && toks[q].text == "function";
    bool classFile = q < toks.size() && toks[q].kind == T::Id && toks[q].text == "classdef";
    sf.isScript = !funcFile && !classFile;
    curFileId = id;
    terminated = classFile || filePrescanTerminated();
    if (classFile) {
      p = q;
      parseClassdef(sf, id);
      for (;;) {  // local functions after the classdef block
        skipNewlines();
        if (is(T::Eof)) break;
        if (!isKw("function")) fail("parse error: unexpected statement after classdef near '" + cur().text + "'");
        sf.funcs.push_back(parseFunction(id));
      }
      return sf;
    }
    auto script = std::make_shared<Function>();
    script->file = file;
    script->fileId = id;
    script->isScript = true;
    script->line = 1;
    for (;;) {
      skipNewlines();
      if (is(T::Eof)) break;
      if (isKw("function")) {
        sf.funcs.push_back(parseFunction(id));
        continue;
      }
      if (funcFile) {
        // Octave: a file with commands after its function definitions is a script
        // whose functions are local command-line functions.
        funcFile = false;
        sf.isScript = true;
      }
      script->body.push_back(parseStatement());
    }
    if (sf.isScript) sf.script = script;
    if (funcFile && sf.funcs.empty()) fail("function file contains no functions");
    return sf;
  }
};

// ------------------------------------------------------------------ unparse
const char *binText(int op) {
  static const char *t[] = {"+", "-", "*", "/", "\\", "^", ".*", "./", ".\\", ".^",
                            "<", "<=", ">", ">=", "==", "!=", "&", "|"};
  return t[op];
}

std::string quoteStr(const std::string &s, bool dq) {
  std::string o(1, dq ? '"' : '\'');
  for (char c : s) {
    if (dq) {
      switch (c) {
        case '\n': o += "\\n"; break;
        case '\t': o += "\\t"; break;
        case '\\': o += "\\\\"; break;
        case '"': o += "\\\""; break;
        default: o += c;
      }
    } else {
      if (c == '\'') o += "''";
      else o += c;
    }
  }
  o += dq ? '"' : '\'';
  return o;
}

}  // namespace

std::string unparse(const ExprP &e) {
  if (!e) return "";
  std::string r;
  switch (e->k) {
    case EK::Num: r = e->str; break;
    case EK::Str: r = quoteStr(e->str, e->dq); break;
    case EK::Id: r = e->name; break;
    case EK::Colon: r = ":"; break;
    case EK::End: r = "end"; break;
    case EK::Bin: r = unparse(e->a) + " " + binText(e->op) + " " + unparse(e->b); break;
    case EK::AndAnd: r = unparse(e->a) + " && " + unparse(e->b); break;
    case EK::OrOr: r = unparse(e->a) + " || " + unparse(e->b); break;
    case EK::Un:
      r = std::string(e->op == U_NEG ? "-" : (e->op == U_NOT ? "!" : (e->op == U_PREINC ? "++" : (e->op == U_PREDEC ? "--" : "+")))) +
          unparse(e->a);
      break;
    case EK::Postfix: r = unparse(e->a) + (e->op == U_CTRANSPOSE ? "'" : ".'"); break;
    case EK::Index: {
      r = unparse(e->a) + (e->brk == '(' ? " (" : "{");
      for (size_t i = 0; i < e->args.size(); i++) r += (i ? ", " : "") + unparse(e->args[i]);
      r += e->brk == '(' ? ")" : "}";
      break;
    }
    case EK::Field: r = unparse(e->a) + "." + e->name; break;
    case EK::DynField: r = unparse(e->a) + ".(" + unparse(e->b) + ")"; break;
    case EK::AssignExpr: r = unparse(e->a) + " = " + unparse(e->b); break;
    case EK::Matrix:
    case EK::Cell: {
      r = e->k == EK::Matrix ? "[" : "{";
      for (size_t i = 0; i < e->rows.size(); i++) {
        if (i) r += "; ";
        for (size_t j = 0; j < e->rows[i].size(); j++) r += (j ? ", " : "") + unparse(e->rows[i][j]);
      }
      r += e->k == EK::Matrix ? "]" : "}";
      break;
    }
    case EK::Range:
      r = unparse(e->a) + ":" + (e->b ? unparse(e->b) + ":" : "") + unparse(e->c);
      break;
    case EK::Anon: {
      r = "@(";
      for (size_t i = 0; i < e->params.size(); i++) r += (i ? ", " : "") + e->params[i];
      r += ") " + unparse(e->a);
      break;
    }
    case EK::FHandle: r = "@" + e->name; break;
    case EK::SuperCall: {
      r = e->name + "@" + e->str;
      if (!e->args.empty() || true) {
        r += " (";
        for (size_t i = 0; i < e->args.size(); i++) r += (i ? ", " : "") + unparse(e->args[i]);
        r += ")";
      }
      break;
    }
  }
  if (e->paren) r = "(" + r + ")";
  return r;
}

SourceFile parseFile(const std::string &path, const std::string &src, int id) {
  Parser P(path, src);
  return P.parseFileTop(id);
}

}  // namespace octc

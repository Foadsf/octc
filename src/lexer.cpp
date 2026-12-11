// lexer.cpp - context-sensitive GNU Octave tokenizer.
//
// Octave's lexical grammar is not context free: a quote is a transpose or a
// string depending on the previous token and whitespace, whitespace separates
// elements inside [] and {}, newlines are row separators inside brackets,
// `1./x` must not lex `1.` as a number, and `...` continues lines.
// SPDX-License-Identifier: MIT
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <set>

#include "octc.hpp"

namespace octc {

static const std::set<std::string> kKeywords = {
    "if", "elseif", "else", "end", "endif", "while", "endwhile", "for", "endfor", "parfor", "endparfor",
    "do", "until", "switch", "case", "otherwise", "endswitch", "function", "endfunction", "return",
    "break", "continue", "try", "catch", "end_try_catch", "unwind_protect", "unwind_protect_cleanup",
    "end_unwind_protect", "global", "persistent"};

namespace {

struct Lexer {
  const std::string &s;
  const std::string &file;
  size_t i = 0;
  int line = 1;
  size_t lineStart = 0;
  std::vector<Token> out;
  std::vector<char> brackets;  // 'M' matrix/cell literal, 'P' paren/index
  bool pendingSpace = false;

  Lexer(const std::string &src, const std::string &f) : s(src), file(f) {}

  [[noreturn]] void fail(const std::string &m) {
    throw CompileError(file, line, (int)(i - lineStart) + 1, m);
  }
  char peek(size_t k = 0) const { return i + k < s.size() ? s[i + k] : '\0'; }
  bool inMatrix() const { return !brackets.empty() && brackets.back() == 'M'; }
  bool inParen() const { return !brackets.empty() && brackets.back() == 'P'; }

  bool prevIsValue() const {
    if (out.empty()) return false;
    const Token &t = out.back();
    switch (t.kind) {
      case T::Num: case T::Id: case T::RParen: case T::RBrack: case T::RBrace: case T::Str:
        return true;
      case T::Kw: return t.text == "end" && !brackets.empty();
      case T::Op: return t.text == "'" || t.text == ".'";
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

  // Is the rest of the current line blank (for block comments)?
  bool restOfLineBlank(size_t p) const {
    while (p < s.size() && s[p] != '\n' && s[p] != '\r') {
      if (s[p] != ' ' && s[p] != '\t') return false;
      p++;
    }
    return true;
  }
  bool lineBlankBefore(size_t p) const {
    size_t q = p;
    while (q > 0 && s[q - 1] != '\n') {
      if (s[q - 1] != ' ' && s[q - 1] != '\t') return false;
      q--;
    }
    return true;
  }

  void skipToEol() {
    while (i < s.size() && s[i] != '\n') i++;
  }

  void lexNumber() {
    size_t start = i;
    std::string txt;
    if (peek() == '0' && (peek(1) == 'x' || peek(1) == 'X') && std::isxdigit((unsigned char)peek(2))) {
      i += 2;
      while (std::isxdigit((unsigned char)peek())) i++;
      txt = s.substr(start, i - start);
      Token t;
      push(T::Num, txt, start);
      out.back().num = (double)std::strtoull(txt.c_str() + 2, nullptr, 16);
      return;
    }
    while (std::isdigit((unsigned char)peek())) i++;
    if (peek() == '.' && !(peek(1) == '*' || peek(1) == '/' || peek(1) == '\\' || peek(1) == '^' ||
                           peek(1) == '\'' || (peek(1) == '.' && peek(2) == '.'))) {
      i++;
      while (std::isdigit((unsigned char)peek())) i++;
    }
    if ((peek() == 'e' || peek() == 'E' || peek() == 'd' || peek() == 'D') &&
        (std::isdigit((unsigned char)peek(1)) ||
         ((peek(1) == '+' || peek(1) == '-') && std::isdigit((unsigned char)peek(2))))) {
      i += 2;
      while (std::isdigit((unsigned char)peek())) i++;
    }
    txt = s.substr(start, i - start);
    std::string conv = txt;
    for (auto &ch : conv)
      if (ch == 'd' || ch == 'D') ch = 'e';
    double v = std::strtod(conv.c_str(), nullptr);
    bool imag = false;
    if ((peek() == 'i' || peek() == 'j' || peek() == 'I' || peek() == 'J') &&
        !(std::isalnum((unsigned char)peek(1)) || peek(1) == '_')) {
      imag = true;
      i++;
    }
    push(T::Num, txt, start);
    out.back().num = v;
    out.back().imag = imag;
  }

  void lexString(char q) {
    size_t start = i;
    std::string val;
    i++;  // opening quote
    for (;;) {
      if (i >= s.size() || s[i] == '\n') fail("unterminated character string constant");
      char c = s[i];
      if (c == q) {
        if (peek(1) == q) {
          val += q;
          i += 2;
          continue;
        }
        i++;
        break;
      }
      if (q == '"' && c == '\\' && i + 1 < s.size()) {
        char e = s[i + 1];
        i += 2;
        switch (e) {
          case 'n': val += '\n'; break;
          case 't': val += '\t'; break;
          case 'r': val += '\r'; break;
          case 'a': val += '\a'; break;
          case 'b': val += '\b'; break;
          case 'f': val += '\f'; break;
          case 'v': val += '\v'; break;
          case '\\': val += '\\'; break;
          case '"': val += '"'; break;
          case '\'': val += '\''; break;
          case '0': case '1': case '2': case '3': case '4': case '5': case '6': case '7': {
            int v = e - '0', d = 1;
            while (d < 3 && peek() >= '0' && peek() <= '7') v = v * 8 + (s[i++] - '0'), d++;
            val += (char)v;
            break;
          }
          case 'x': {
            int v = 0, d = 0;
            while (d < 2 && std::isxdigit((unsigned char)peek())) {
              char h = s[i++];
              v = v * 16 + (std::isdigit((unsigned char)h) ? h - '0' : (std::tolower((unsigned char)h) - 'a' + 10));
              d++;
            }
            val += (char)v;
            break;
          }
          case '\n': newline(); break;  // escaped newline continuation
          default: val += '\\'; val += e; break;
        }
        continue;
      }
      val += c;
      i++;
    }
    push(T::Str, val, start);
    out.back().dq = (q == '"');
  }

  void run() {
    // shebang
    if (s.compare(0, 2, "#!") == 0) skipToEol();
    while (i < s.size()) {
      char c = s[i];
      // whitespace
      if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
        i++;
        pendingSpace = true;
        continue;
      }
      // block comments %{ ... %} / #{ ... #} on lines of their own
      if ((c == '%' || c == '#') && peek(1) == '{' && lineBlankBefore(i) && restOfLineBlank(i + 2)) {
        int depth = 0;
        for (;;) {
          // at start of a comment-open or close line
          size_t ls = i;
          while (ls < s.size() && (s[ls] == ' ' || s[ls] == '\t')) ls++;
          if (ls + 1 < s.size() && (s[ls] == '%' || s[ls] == '#') && s[ls + 1] == '{' && restOfLineBlank(ls + 2)) depth++;
          else if (ls + 1 < s.size() && (s[ls] == '%' || s[ls] == '#') && s[ls + 1] == '}' && restOfLineBlank(ls + 2)) depth--;
          skipToEol();
          if (i >= s.size()) break;
          i++;
          newline();
          if (depth == 0) break;
        }
        if (depth > 0) fail("unterminated block comment");
        pendingSpace = true;
        // a block comment ends a statement like a newline
        if (!inMatrix() && !inParen()) push(T::Newline, "\n", i);
        continue;
      }
      if (c == '%' || c == '#') {
        skipToEol();
        continue;
      }
      // continuation
      if (c == '.' && peek(1) == '.' && peek(2) == '.') {
        skipToEol();
        if (i < s.size()) {
          i++;
          newline();
        }
        pendingSpace = true;
        continue;
      }
      if (c == '\n') {
        size_t start = i;
        i++;
        if (inParen()) {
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
      if (std::isalpha((unsigned char)c) || c == '_') {
        size_t start = i;
        while (i < s.size() && (std::isalnum((unsigned char)s[i]) || s[i] == '_')) i++;
        std::string w = s.substr(start, i - start);
        // keywords used as struct field names after '.' are identifiers
        bool afterDot = !out.empty() && out.back().kind == T::Op && out.back().text == "." && !pendingSpace;
        if (kKeywords.count(w) && !afterDot) push(T::Kw, w, start);
        else push(T::Id, w, start);
        continue;
      }
      if (c == '"') {
        lexString('"');
        continue;
      }
      if (c == '\'') {
        bool transpose = prevIsValue() && !(inMatrix() && pendingSpace);
        if (transpose) {
          size_t start = i;
          i++;
          push(T::Op, "'", start);
        } else {
          lexString('\'');
        }
        continue;
      }
      size_t start = i;
      switch (c) {
        case '(':
          i++;
          push(T::LParen, "(", start);
          brackets.push_back('P');
          continue;
        case ')':
          i++;
          if (!brackets.empty()) brackets.pop_back();
          push(T::RParen, ")", start);
          continue;
        case '[':
          i++;
          push(T::LBrack, "[", start);
          brackets.push_back('M');
          continue;
        case ']':
          i++;
          if (!brackets.empty()) brackets.pop_back();
          push(T::RBrack, "]", start);
          continue;
        case '{': {
          bool index = prevIsValue() && !(inMatrix() && pendingSpace);
          i++;
          push(T::LBrace, "{", start);
          brackets.push_back(index ? 'P' : 'M');
          continue;
        }
        case '}':
          i++;
          if (!brackets.empty()) brackets.pop_back();
          push(T::RBrace, "}", start);
          continue;
        case ';':
          i++;
          push(T::Semi, ";", start);
          continue;
        case ',':
          i++;
          push(T::Comma, ",", start);
          continue;
        default:
          break;
      }
      // operators (longest match)
      static const char *ops3[] = {".^'", nullptr};
      (void)ops3;
      static const char *ops2[] = {"==", "~=", "!=", "<=", ">=", "&&", "||", ".*", "./", ".\\", ".^", ".'",
                                   "++", "--", "+=", "-=", "*=", "/=", "^=", nullptr};
      std::string op;
      for (int k = 0; ops2[k]; k++) {
        if (s.compare(i, 2, ops2[k]) == 0) {
          op = ops2[k];
          break;
        }
      }
      if (!op.empty()) {
        bool keep = true;
        if (op == "++" || op == "--") {
          // only as statement postfix x++ / x--
          size_t p = i + 2;
          while (p < s.size() && (s[p] == ' ' || s[p] == '\t')) p++;
          bool endStmt = p >= s.size() || s[p] == ';' || s[p] == ',' || s[p] == '\n' || s[p] == '\r' ||
                         s[p] == '%' || s[p] == '#';
          keep = endStmt && !out.empty() && (out.back().kind == T::Id || out.back().kind == T::RParen) && !inMatrix();
          if (!keep && !prevIsValue()) keep = true;  // prefix ++x / --x
        } else if (op == "+=" || op == "-=" || op == "*=" || op == "/=" || op == "^=") {
          keep = !brackets.size() && !out.empty() &&
                 (out.back().kind == T::Id || out.back().kind == T::RParen || out.back().kind == T::RBrace);
        }
        if (keep) {
          i += 2;
          push(T::Op, op, start);
          continue;
        }
      }
      if (std::string("+-*/\\^<>=&|!~:.@?").find(c) != std::string::npos) {
        i++;
        push(T::Op, std::string(1, c), start);
        continue;
      }
      fail(std::string("parse error: invalid character '") + c + "'");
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

}  // namespace

std::vector<Token> lex(const std::string &src, const std::string &file) {
  Lexer L(src, file);
  L.run();
  return std::move(L.out);
}

}  // namespace octc

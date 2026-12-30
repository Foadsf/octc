// octc.hpp - shared declarations for the octc GNU Octave ahead-of-time compiler.
// SPDX-License-Identifier: MIT
#pragma once

#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace octc {

#define OCTC_VERSION "0.13.0"

// Deepest nesting the parsers accept. C compilers stop at 256 nested braces.
inline constexpr int kMaxExprDepth = 1000, kMaxBlockDepth = 200;

// ---------------------------------------------------------------- diagnostics
struct CompileError : std::runtime_error {
  std::string file;
  int line, col;
  CompileError(const std::string &f, int l, int c, const std::string &m)
      : std::runtime_error(m), file(f), line(l), col(c) {}
};

struct Diag {
  bool quiet = false;
  int warnings = 0;
  bool deferring = false;
  std::vector<std::string> deferred;
  void warn(const std::string &file, int line, int col, const std::string &msg);
  void deferBegin();
  void deferFlush();
  void deferDiscard();
};
extern Diag gDiag;

// ---------------------------------------------------------------- tokens
enum class T {
  Eof, Newline, Semi, Comma, Num, Str, Id, Kw, Op,
  LParen, RParen, LBrack, RBrack, LBrace, RBrace
};

struct Token {
  T kind = T::Eof;
  std::string text;  // identifier / keyword / operator / raw number text / string value
  double num = 0;
  bool imag = false;
  bool dq = false;   // double-quoted string
  bool sb = false;   // whitespace before this token
  int line = 1, col = 1;
  size_t off = 0;    // byte offset in source
  size_t end = 0;    // byte offset after the token
};

std::vector<Token> lex(const std::string &src, const std::string &file);

// ---------------------------------------------------------------- AST
enum class EK {
  Num, Str, Id, Colon, End, Bin, Un, Postfix, AndAnd, OrOr,
  Index, Field, DynField, Matrix, Cell, Range, Anon, FHandle,
  SuperCall,  // name@Super(args): superclass constructor (name = object variable) or method call (name = method)
  AssignExpr  // (x = expr) used as a value, as Octave allows: a = target (Id), b = value
};

// binary operator codes match runtime OC_OP_* values
enum BinOp {
  B_ADD, B_SUB, B_MUL, B_DIV, B_LDIV, B_POW, B_EMUL, B_EDIV, B_ELDIV, B_EPOW,
  B_LT, B_LE, B_GT, B_GE, B_EQ, B_NE, B_AND, B_OR
};
enum UnOp { U_NEG, U_NOT, U_PLUS, U_TRANSPOSE, U_CTRANSPOSE, U_PREINC, U_PREDEC };

struct Expr;
using ExprP = std::shared_ptr<Expr>;

struct Expr {
  EK k;
  int line = 0, col = 0;
  double num = 0;
  bool imag = false;
  std::string str;   // Str value / Num source text
  bool dq = false;
  std::string name;  // Id / Field name / FHandle name
  int op = 0;
  ExprP a, b, c;     // operands; Range: a=start b=step(opt) c=stop; Index/Field: a=base
  std::vector<ExprP> args;   // Index arguments
  char brk = '(';            // Index bracket: '(' or '{'
  std::vector<std::vector<ExprP>> rows;  // Matrix / Cell literal
  std::vector<std::string> params;       // Anon parameters
  bool paren = false;        // expression was parenthesized (stops cs-list / command semantics)
  explicit Expr(EK kind) : k(kind) {}
};

enum class SK {
  Expr, Assign, MultiAssign, If, While, DoUntil, For, Switch, Break, Continue, Return,
  Try, Unwind, Global, Persistent, NoOp
};

struct Stmt;
using StmtP = std::shared_ptr<Stmt>;
using Block = std::vector<StmtP>;

struct Stmt {
  SK k;
  int line = 0, col = 0;
  bool print = false;
  ExprP e;                  // expression / rhs / condition / switch value / for range
  std::vector<ExprP> lhs;   // assignment targets (nullptr = '~')
  int aop = -1;             // compound assignment operator (B_*), -1 = plain
  std::vector<std::pair<ExprP, Block>> clauses;  // if/elseif, switch cases
  Block body, elseb, catchb;  // bodies
  bool hasElse = false;
  ExprP var;                // for-loop variable (Id)
  std::string ident;        // catch identifier
  std::vector<std::string> names;  // global/persistent
  std::vector<ExprP> inits;
  explicit Stmt(SK kind) : k(kind) {}
};

struct Function {
  std::string name;
  std::string file;
  int fileId = 0;
  int line = 0;
  std::vector<std::string> params, outs;
  bool varargin = false, varargout = false;
  bool isScript = false;
  bool scilab = false;
  Block body;
  std::string cname;  // mangled C name
  Function *parent = nullptr;          // enclosing function (nested functions only)
  std::vector<std::shared_ptr<Function>> nested;  // functions defined inside this one
  // classdef roles
  bool isCtor = false;                 // class constructor (output = the object)
  bool isStatic = false;               // static method
  bool declOnly = false;               // method declared in the classdef block, defined in @Class/name.m
  std::string ownerClass;              // full class name for methods/constructors/property initializers
};
using FunctionP = std::shared_ptr<Function>;

// ---------------------------------------------------------------- classdef
struct PropDef {
  std::string name;
  ExprP init;                // default value expression (may be null)
  bool constant = false, dependent = false, hidden = false, transient = false;
  std::string getAccess = "public", setAccess = "public";
  int line = 0;
};

struct MethodDef {
  FunctionP fn;
  bool isStatic = false, isAbstract = false, hidden = false;
  std::string access = "public";
};

struct ClassDef {
  std::string name;                   // simple name as written after 'classdef'
  std::vector<std::string> supers;    // superclass names as written (may be dotted)
  bool isAbstract = false;
  std::vector<PropDef> props;
  std::vector<MethodDef> methods;
  int line = 0;
};
using ClassDefP = std::shared_ptr<ClassDef>;

struct SourceFile {
  std::string path;
  std::string src;
  int id = 0;
  bool isScript = false;
  bool scilab = false;
  std::string methodOf;          // full class name when this file defines one method of a classdef class
  std::string pkg;               // package prefix of a file under +pkg folders ("a.b"), else empty
  ClassDefP cls;                 // classdef file
  std::vector<FunctionP> funcs;  // for function files funcs[0] is the public function
  FunctionP script;              // script body (scripts only)
};

SourceFile parseFile(const std::string &path, const std::string &src, int id);

// Scilab front end (src/scilab.cpp): .sce / .sci files give the same AST. getd() and genlib() folders
// are appended to libDirs.
bool isScilabPath(const std::string &path);
SourceFile parseScilabFile(const std::string &path, const std::string &src, int id, std::vector<std::string> *libDirs);
void scilabAddResumed(const std::string &name);
const std::set<std::string> &scilabResumedNames();  // variables assigned through resume() anywhere

// Unparse an expression in Octave's normalized style (used for func2str).
std::string unparse(const ExprP &e);

// ---------------------------------------------------------------- builtins
bool isBuiltin(const std::string &name);
bool isGuiBuiltin(const std::string &name);

// ---------------------------------------------------------------- codegen
struct Program {
  std::vector<SourceFile> files;
  std::vector<std::string> searchPath;
  std::vector<std::string> compiledDirs;  // relative addpath arguments found at compile time, as written
  int entryFile = 0;
  bool usesGui = false;  // set by codegen: the program references graphics builtins
  bool scilab = false;   // the program is written in Scilab
  std::vector<std::pair<std::string, std::string>> dataFiles;  // --add-file: name next to the program, contents
};

struct CodegenOptions {
  int gui = -1;  // -1 auto (compile the GUI runtime in when graphics functions are used), 0 off, 1 on
  bool lineDirectives = false;
  bool fastScalars = true;
  int sciMode = -1;  // Scilab: the initial mode(), -1 = commands are not echoed (as `scilab-cli -f`)
};

std::string generateC(Program &prog, const CodegenOptions &opt);
const std::string &runtimeSource();
// Source of a library function/class written in the Octave language and embedded in octc (stdlib/*.m).
bool stdlibSource(const std::string &name, std::string &out);
bool scilabStdlibSource(const std::string &name, std::string &out);  // stdlib/scilab/*.sci

}  // namespace octc

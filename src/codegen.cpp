// codegen.cpp - lowers the Octave AST to portable C11 that targets the octrt runtime.
// SPDX-License-Identifier: MIT
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>

#include "octc.hpp"

namespace fs = std::filesystem;

namespace octc {

Diag gDiag;

void Diag::warn(const std::string &file, int line, int col, const std::string &msg) {
  warnings++;
  if (quiet) return;
  std::string m = file + ":" + std::to_string(line) + ":" + std::to_string(col) + ": warning: " + msg + "\n";
  if (deferring) deferred.push_back(m);
  else std::cerr << m;
}
void Diag::deferBegin() {
  deferring = true;
  deferred.clear();
}
void Diag::deferFlush() {
  deferring = false;
  for (auto &m : deferred) std::cerr << m;
  deferred.clear();
}
void Diag::deferDiscard() {
  deferring = false;
  deferred.clear();
}

static const char *kBuiltinNames[] = {
#define OC_BUILTIN(n) #n,
#include "../runtime/builtins.def"
#undef OC_BUILTIN
};

static const char *kGuiNames[] = {
#define OC_BUILTIN(n) #n,
#include "../runtime/gui/gui_builtins.def"
#undef OC_BUILTIN
};

bool isGuiBuiltin(const std::string &name) {
  static std::set<std::string> s(std::begin(kGuiNames), std::end(kGuiNames));
  return s.count(name) > 0;
}

bool isBuiltin(const std::string &name) {
  static std::set<std::string> s(std::begin(kBuiltinNames), std::end(kBuiltinNames));
  return s.count(name) > 0;
}

// Names handled specially by the compiler (they need the caller's frame).
static const std::set<std::string> kCompilerSpecial = {"clear", "clearvars", "narginchk", "nargoutchk", "nargin",
                                                        "nargout", "exist", "eval", "evalc", "isargout", "keyboard",
                                                        "evalin", "assignin", "who", "whos", "mfilename", "import",
                                                        "save", "load"};

static std::string cstr(const std::string &s) {
  std::string o = "\"";
  for (unsigned char c : s) {
    switch (c) {
      case '"': o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break;
      case '\t': o += "\\t"; break;
      case '\r': o += "\\r"; break;
      case '?': o += "\\?"; break;
      default:
        if (c < 32 || c >= 127) {
          char b[8];
          std::snprintf(b, sizeof b, "\\%03o", c);
          o += b;
        } else {
          o += (char)c;
        }
    }
  }
  return o + "\"";
}

static std::string dbl(double v) {
  if (std::isinf(v)) return v > 0 ? "INFINITY" : "(-INFINITY)";
  if (std::isnan(v)) return "NAN";
  char b[64];
  std::snprintf(b, sizeof b, "%.17g", v);
  std::string s = b;
  if (s.find_first_of(".eEn") == std::string::npos) s += ".0";
  return s;
}

// Scilab programs: the operations emitted below are the same as for Octave programs; these macros give
// them Scilab's semantics (runtime/octrt_sci.h).
static const char *kSciMacros =
    "#define oc_strn sci_strn\n#define oc_str_dq sci_strn\n#define oc_binary sci_binary\n#define oc_unary sci_unary\n"
    "#define oc_range sci_range\n#define oc_horzcat sci_horzcat\n#define oc_vertcat sci_vertcat\n"
    "#define oc_index sci_index\n#define oc_index_named sci_index_named\n#define oc_brace sci_brace\n"
    "#define oc_brace_list sci_brace_list\n#define oc_field sci_field\n#define oc_end sci_end\n"
    "#define oc_assign sci_assign\n#define oc_peek sci_peek\n#define oc_display sci_display\n#define oc_istrue sci_istrue\n"
    "#define oc_istrue_sc(v, op) sci_istrue(v)\n#define oc_switch_match sci_switch_match\n"
    "#define oc_index_cols sci_index_cols\n#define oc_var(v, n) sci_var_at(v, n, 0, 0)\n#define oc_var_at sci_var_at\n"
    "#define oc_call1 sci_call1\n#define oc_calln sci_calln\n#define oc_undefined sci_undefined\n\n";

// Scilab library functions implemented in C: name -> C function
static const std::map<std::string, std::string> &sciBuiltins() {
  static const std::map<std::string, std::string> m = {
#define SCI_FN(n, s) {n, "sci_bi_" #s},
#define SCI_OCT(n, f) {#n, "sci_oa_" #n},
#include "../runtime/sci_builtins.def"
#undef SCI_FN
#undef SCI_OCT
#define SCI_GUI(n) {"%gui_" #n, "sci_gui_" #n},
#define SCI_HG(n, s) {n, "sci_hg_" #s},
#define SCI_HGA(n, s) SCI_HG(n, s)
#include "../runtime/sci_gui.def"
#undef SCI_GUI
#undef SCI_HG
#undef SCI_HGA
  };
  return m;
}
static bool sciIsGui(const std::string &cname) { return cname.compare(0, 8, "sci_gui_") == 0 || cname.compare(0, 7, "sci_hg_") == 0; }
static bool sciPredef(const std::string &n) {
  static const std::set<std::string> s = {"%pi", "%e", "%eps", "%i", "%inf", "%nan", "%t", "%f", "%s", "%z", "%T", "%F", "%io",
                                          "%tk", "%gui", "%fftw", "%Inf", "%Nan", "%NaN", "TMPDIR", "home", "SCI", "gcbo"};
  return s.count(n) > 0;
}
static bool hasEndNode(const ExprP &x);
static void visitBlockExprs(const Block &b, const std::function<void(const ExprP &)> &fn);
// literal text of an execstr() argument: "..." or ["...", ...] joined line by line
static bool sciLiteralText(const ExprP &e, std::string &out) {
  if (e->k == EK::Str) {
    out = e->str;
    return true;
  }
  if (e->k != EK::Matrix || e->rows.empty()) return false;
  out.clear();
  for (auto &r : e->rows)
    for (auto &x : r) {
      if (x->k != EK::Str) return false;
      out += x->str + "\n";
    }
  return true;
}
static bool isCallTo(const ExprP &e, const char *name) {
  return e && e->k == EK::Index && e->brk == '(' && e->a && e->a->k == EK::Id && e->a->name == name;
}

struct Gen;

// ---------------------------------------------------------------- per-function generator
struct VarInfo {
  std::string lv;  // C lvalue of type OV*
  bool global = false;
  bool persistent = false;
};

struct Scope {
  std::vector<std::string> temps;
  std::vector<std::string> strs;
  std::ostringstream code;
};

struct CleanupEntry {
  enum Kind { Loop, Try, Unwind, IterVal } kind;
  std::string data;          // iterval name / loop continue label
  const Block *cleanup = nullptr;
  bool doUntil = false;
};

struct EndCtx {
  std::string base;  // temp holding the indexed value ("" = function call: invalid)
  int k, n;
};

struct FnGen {
  Gen &G;
  const Function *F;       // null for anonymous functions
  int fileId;
  std::string fname;       // display name
  std::string cname;
  std::map<std::string, VarInfo> vars;
  int nslots = 0;
  std::vector<Scope *> scopes;
  std::ostringstream body;
  int ind = 1;
  int tmpN = 0, lblN = 0;
  std::vector<CleanupEntry> cstack;
  std::vector<EndCtx> endStack;
  std::vector<std::string> paramNames;
  bool isAnon = false;
  bool sci = false;        // Scilab semantics
  bool tb = false;         // the C function links an oc_tbf record TB_ (traceback positions)
  std::string retLabel;
  // nested functions
  FnGen *parentG = nullptr;                       // generator of the enclosing function
  int depth = 0;                                  // number of enclosing functions
  std::map<std::string, std::string> kidC;        // own nested functions: name -> C name
  std::map<std::string, std::pair<std::string, int>> nestCapsOf;  // C name -> (caps expression, ncaps)

  FnGen(Gen &g, const Function *f, int fid) : G(g), F(f), fileId(fid) {}

  // Resolve a nested function visible from this function (children of this function and of
  // every enclosing function). Gives its C name and the caps expression/count to call it with.
  bool resolveNested(const std::string &name, std::string &cname, std::string &caps, int &ncap) {
    int k = 0;
    for (FnGen *g = this; g; g = g->parentG, k++) {
      auto it = g->kidC.find(name);
      if (it == g->kidC.end()) continue;
      cname = it->second;
      int dep = g->depth + 1;
      if (k == 0) caps = "NENV";
      else caps = "(caps + " + std::to_string(k - 1) + ")";
      ncap = dep;
      return true;
    }
    return false;
  }
  std::vector<std::string> imports;               // import pkg.* / import pkg.f (compile-time)
  bool isMethodCallForm(const ExprP &e) const;
  std::string genMethodOrIndex(const ExprP &e);
  std::string genSuperCall(const ExprP &e);
  bool inCtor() const { return F && F->isCtor && !F->outs.empty(); }
  void rewritePkgExpr(const ExprP &e, std::set<std::string> &bound);
  void rewritePkg(const Block &b);
  void scanImports(const Block &b);
  std::string capsArg(const std::string &fn) const {
    auto it = nestCapsOf.find(fn);
    return it == nestCapsOf.end() ? "NULL" : it->second.first;
  }

  // ---- emission helpers
  std::string pad() const { return std::string(ind * 2, ' '); }
  void line(const std::string &s) { body << pad() << s << "\n"; }
  Scope &S() { return *scopes.back(); }
  void sc(const std::string &s) { S().code << s << "\n"; }
  std::string tmp() {
    std::string t = "t" + std::to_string(++tmpN);
    S().temps.push_back(t);
    return t;
  }
  std::string strTmp() {
    std::string t = "s" + std::to_string(++tmpN);
    S().strs.push_back(t);
    return t;
  }
  // Release the temporaries of this scope now, except keep. A temporary that still refers to a variable makes the
  // runtime copy that variable when it is changed.
  void dropTemps(const std::vector<std::string> &keep) {
    for (auto &t : S().temps)
      if (std::find(keep.begin(), keep.end(), t) == keep.end()) sc("oc_unref(" + t + "); " + t + " = NULL;");
  }
  std::string uniq(const char *p) { return std::string(p) + std::to_string(++tmpN); }
  void beginScope() { scopes.push_back(new Scope()); }
  // close scope and emit it as a C block into the function body
  void endScope() {
    Scope *s = scopes.back();
    scopes.pop_back();
    std::string code = s->code.str();
    if (s->temps.empty() && s->strs.empty() && code.empty()) {
      delete s;
      return;
    }
    std::ostringstream o;
    o << pad() << "{";
    if (!s->temps.empty()) {
      o << " OV ";
      for (size_t i = 0; i < s->temps.size(); i++) o << (i ? ", *" : "*") << s->temps[i] << " = NULL";
      o << ";";
    }
    if (!s->strs.empty()) {
      o << " char ";
      for (size_t i = 0; i < s->strs.size(); i++) o << (i ? ", *" : "*") << s->strs[i] << " = NULL";
      o << ";";
    }
    o << "\n";
    std::istringstream in(code);
    std::string l;
    while (std::getline(in, l)) o << pad() << "  " << l << "\n";
    for (auto &t : s->temps) o << pad() << "  oc_unref(" << t << ");\n";
    for (auto &t : s->strs) o << pad() << "  free(" << t << ");\n";
    o << pad() << "}\n";
    body << o.str();
    delete s;
  }

  [[noreturn]] void fail(const ExprP &e, const std::string &m);
  [[noreturn]] void failS(const StmtP &s, const std::string &m);

  // ---- name resolution
  bool isVar(const std::string &n) const { return vars.count(n) > 0; }
  std::string resolveFn(const std::string &name, int line, int col);  // C function expression or ""

  // ---- codegen
  void collectVars(const Block &b);
  bool hasLoadCommand(const Block &b) const;
  void addLoadedNames(const Block &b);
  void addVar(const std::string &n);
  std::string gx(const ExprP &e);
  std::string genIndexValue(const ExprP &e);
  bool isCsList(const ExprP &e) const;
  std::string genArgs(const std::vector<ExprP> &args, const std::string &base, int &count, bool &isList,
                      std::string &listName);
  // rangeIx: the arguments go to oc_index or oc_index_named, which take ranges in short form
  void genArgsInto(const std::vector<ExprP> &args, const std::string &base, std::string &arr, std::string &cnt,
                   std::string &listName, bool rangeIx = false);
  void pushCs(const ExprP &e, const std::string &listName);
  std::string callFn(const std::string &fn, const std::string &name, const std::vector<ExprP> &args, int line,
                     int col);
  std::string genAnon(const ExprP &e);
  // Scilab: `name` is not a function known here, or a calling context may hold a variable of that name
  bool sciDyn(const std::string &name);
  void sciPoll();
  std::string sciCall(const std::string &name, const std::vector<ExprP> &args, const ExprP &e, bool &handled);
  std::string sciExecstr(const std::vector<ExprP> &args, const ExprP &e);
  std::string sciNames(std::ostringstream &o, int slots, const std::string &tag);  // name tables of the frame record
  void genStmt(const StmtP &s);
  void genBlock(const Block &b);
  void tbAt(int l, int c);
  void tbAtExpr(const ExprP &e);
  std::string undef(const std::string &name, int l, int c);
  bool genAppend(const std::string &root, const ExprP &rhs);
  void genAssign(const StmtP &s);
  void genMultiAssign(const StmtP &s);
  void genExprStmt(const StmtP &s);
  void assignTo(const ExprP &lhs, const std::string &val, bool print);
  std::string condition(const ExprP &e);
  std::string condValue(const ExprP &e);
  void emitCleanupsForJump(bool toLoop);
  bool specialCall(const StmtP &s, const ExprP &call, const std::string &name, const std::vector<ExprP> &args);
  std::string specialValue(const std::string &name, const std::vector<ExprP> &args, const ExprP &e, bool &handled);
  void display(const std::string &val, const std::string &name) {
    sc("oc_display(" + val + ", " + cstr(name) + ");");
  }
};

// ---------------------------------------------------------------- whole-program generator
struct FnRef {
  const Function *f;
  std::string cname;
  int fileId;
  bool isClass = false;  // constructor of a classdef class
};

// A classdef class known to the compiler.
struct ClassInfo {
  std::string full, pkg;
  int fileId = 0;
  ClassDef *def = nullptr;
  std::vector<std::string> supers;  // as written in the classdef line
  FunctionP ctor;
  std::string ctorC;
  std::vector<FunctionP> keep;      // synthesized functions (property initializers, default constructor)
  std::string reg;                  // registration code (octc_entry)
  bool finalized = false, emitted = false;
};

static bool isBuiltinClass(const std::string &n) {
  return n == "handle" || n == "matlab.mixin.Copyable" || n == "matlab.mixin.SetGet" || n == "dynamicprops";
}

// Anchored glob match for clear patterns: '*' matches any sequence, '?' one char.
static bool globMatch(const std::string &pat, const std::string &s) {
  size_t p = 0, n = 0, star = std::string::npos, mark = 0;
  while (n < s.size()) {
    if (p < pat.size() && (pat[p] == '?' || pat[p] == s[n])) {
      p++;
      n++;
    } else if (p < pat.size() && pat[p] == '*') {
      star = p++;
      mark = n;
    } else if (star != std::string::npos) {
      p = star + 1;
      n = ++mark;
    } else {
      return false;
    }
  }
  while (p < pat.size() && pat[p] == '*') p++;
  return p == pat.size();
}

// a Scilab function defined inside another one is named `name%number`; users see `name`
static std::string sciShown(const std::string &n) {
  size_t k = n.rfind('%');
  return k == std::string::npos || k == 0 || n.find_first_not_of("0123456789", k + 1) != std::string::npos ? n : n.substr(0, k);
}
static std::string mangleName(const std::string &s) {
  // injective mangling: '_' -> "__", any other non-alphanumeric -> "_xx" (hex), so
  // distinct names (e.g. "a.b" vs "a_b") never collide in generated C identifiers
  static const char *hex = "0123456789abcdef";
  std::string o;
  for (unsigned char c : s) {
    if (std::isalnum(c)) o += (char)c;
    else if (c == '_') o += "__";
    else {
      o += '_';
      o += hex[c >> 4];
      o += hex[c & 15];
    }
  }
  return o;
}

// Variable-sharing facts of one function taking part in nesting.
struct NestInfo {
  std::set<std::string> use, def, formal;                  // names in the function's own text
  std::map<std::string, const Function *> owner;           // name -> nearest enclosing function mentioning it
  std::map<std::string, const Function *> rootOwner;       // name -> function whose workspace holds it
  std::set<std::string> extra;                             // names defined only by nested children (owner side)
};

struct Gen {
  Program &prog;
  std::map<const Function *, NestInfo> nestInfo;
  const CodegenOptions &opt;
  std::vector<std::map<std::string, FnRef>> fileFns;
  std::map<std::string, FnRef> publicFns;
  std::vector<FnRef> worklist;
  std::set<std::string> generated;
  std::ostringstream protos, defs, statics, consts;
  std::map<std::string, std::string> constPool;
  int constN = 0, anonN = 0;
  std::set<std::string> sciVars;  // Scilab: names some user function or script assigns
  std::set<std::string> missingWarned;
  // classdef support
  std::vector<std::unique_ptr<ClassInfo>> classes;
  std::map<std::string, ClassInfo *> classByFull;
  std::vector<ClassInfo *> pendingClasses;
  std::set<std::string> methodNames;                // names of all class methods (instance and static)
  std::map<std::string, std::string> wrappers;      // dispatch wrappers: key -> C name

  Gen(Program &p, const CodegenOptions &o) : prog(p), opt(o) {}

  // Scilab callbacks are instructions given as text: "callback", "text" in calls, x.callback = "text".
  // Each one is compiled into a function without arguments, looked up by its text at run time.
  std::vector<std::pair<std::string, std::string>> sciCbs;  // text, function name
  static bool sciCbProp(const std::string &s) {
    std::string l;
    for (char c : s) l += (char)tolower((unsigned char)c);
    return l == "callback" || l == "closerequestfcn" || l == "resizefcn";
  }
  void sciCallback(SourceFile &sf, const ExprP &e) {
    std::string text;
    if (!e || !sciLiteralText(e, text)) return;
    if (!text.empty() && e->k != EK::Str) text.pop_back();
    if (text.find_first_not_of(" ;\n") == std::string::npos) return;
    for (auto &c : sciCbs)
      if (c.first == text) return;
    try {
      SourceFile cb = parseScilabFile(sf.path, text + "\n", sf.id, nullptr);
      if (!cb.funcs.empty() || !cb.script) return;
      FunctionP f = cb.script;
      f->isScript = false;
      f->name = "%cb%" + std::to_string(sciCbs.size() + 1);
      f->line = e->line;
      sciCbs.push_back({text, f->name});
      sf.funcs.push_back(f);
      FnGen t(*this, f.get(), sf.id);
      t.sci = true;
      t.collectVars(f->body);
      for (auto &kv : t.vars)
        if (kv.first != "ans" && !kv.second.global) scilabAddResumed(kv.first);
    } catch (CompileError &x) {
      gDiag.warn(sf.path, e->line, e->col, "the callback text \"" + text + "\" cannot be compiled: " + x.what());
    }
  }
  void sciCallbacks(int idx) {
    std::vector<ExprP> found;
    auto look = [&](const ExprP &x) {
      if (!x) return;
      if (x->k == EK::Index)
        for (size_t i = 0; i < x->args.size(); i++) {
          const ExprP &a = x->args[i];
          if (a && a->k == EK::Str && sciCbProp(a->str) && i + 1 < x->args.size()) found.push_back(x->args[i + 1]);
          if (a && a->k == EK::AssignExpr && a->a && a->a->k == EK::Id && sciCbProp(a->a->name)) found.push_back(a->b);
        }
    };
    std::function<void(const Block &)> assigns = [&](const Block &b) {
      for (auto &s : b) {
        if (s->k == SK::Assign && s->lhs.size() == 1 && s->lhs[0] && s->lhs[0]->k == EK::Field && sciCbProp(s->lhs[0]->name)) found.push_back(s->e);
        assigns(s->body);
        assigns(s->elseb);
        assigns(s->catchb);
        for (auto &c : s->clauses) assigns(c.second);
      }
    };
    SourceFile &sf = prog.files[idx];
    for (auto &f : sf.funcs) {
      visitBlockExprs(f->body, look);
      assigns(f->body);
    }
    if (sf.script) {
      visitBlockExprs(sf.script->body, look);
      assigns(sf.script->body);
    }
    for (auto &e : found) sciCallback(sf, e);
  }

  void registerFile(int idx) {
    if ((int)fileFns.size() <= idx) fileFns.resize(idx + 1);
    if (prog.scilab && prog.files[idx].path.rfind("<octc stdlib>", 0) != 0) sciCallbacks(idx);
    {
      SourceFile &sf = prog.files[idx];
      for (size_t i = 0; i < sf.funcs.size(); i++) {
        auto &f = sf.funcs[i];
        std::string cn = "F" + std::to_string(sf.id) + "_" + f->name;
        for (auto &ch : cn)
          if (ch == '.') ch = '_';
        if (prog.scilab) cn = "F" + std::to_string(sf.id) + "_" + mangleName(f->name);
        if (sf.methodOf.empty() || f->cname.empty()) f->cname = cn;
        else cn = f->cname;  // class method files keep the name given by registerClass
        FnRef r{f.get(), cn, sf.id};
        fileFns[idx][f->name] = r;
        // public: first function of a function file, or any function defined in a script
        if ((sf.isScript || i == 0 || prog.scilab) && !sf.cls && sf.methodOf.empty()) {
          std::string key = (sf.pkg.empty() ? "" : sf.pkg + ".") + f->name;
          if (!publicFns.count(key)) publicFns[key] = r;
        }
      }
      if (sf.script) {
        sf.script->cname = "S" + std::to_string(sf.id) + "_script";
        sf.script->name = fs::path(sf.path).stem().string();
      }
    }
    if (prog.files[idx].cls) registerClass(idx);
  }

  // ---- classdef ------------------------------------------------------------------
  int loadSideFile(const fs::path &p, const std::string &pkg, const std::string &methodOf) {
    std::error_code ec;
    for (auto &f : prog.files)
      if (fs::equivalent(fs::path(f.path), p, ec)) return f.id;
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    int id = (int)prog.files.size();
    SourceFile sf = parseFile(p.string(), ss.str(), id);
    sf.pkg = pkg;
    sf.methodOf = methodOf;
    prog.files.push_back(std::move(sf));
    registerFile(id);
    return id;
  }

  FunctionP synthFn(ClassInfo &ci, const std::string &name, const std::string &cname, const std::string &file, int line) {
    auto f = std::make_shared<Function>();
    f->name = name;
    f->cname = cname;
    f->file = file;
    f->fileId = ci.fileId;
    f->line = line;
    f->ownerClass = ci.full;
    ci.keep.push_back(f);
    return f;
  }

  void registerClass(int idx) {
    ClassInfo *ci;
    {
      SourceFile &sf = prog.files[idx];
      auto up = std::make_unique<ClassInfo>();
      ci = up.get();
      ci->def = sf.cls.get();
      ci->fileId = sf.id;
      ci->pkg = sf.pkg;
      ci->full = (sf.pkg.empty() ? "" : sf.pkg + ".") + sf.cls->name;
      ci->supers = sf.cls->supers;
      classes.push_back(std::move(up));
      classByFull[ci->full] = ci;
    }
    ClassDef &cd = *ci->def;
    std::string classPath = prog.files[idx].path, pkg = ci->pkg;
    const std::string mang = mangleName(ci->full);
    // methods defined in separate files of an @Class folder
    fs::path dir = fs::path(classPath).parent_path();
    if (dir.filename().string() == "@" + cd.name) {
      for (auto &m : cd.methods) {
        if (!m.fn->declOnly) continue;
        fs::path mp = dir / (m.fn->name + ".m");
        std::error_code ec;
        if (!fs::exists(mp, ec)) continue;
        int sid = loadSideFile(mp, pkg, ci->full);
        SourceFile &msf = prog.files[sid];
        if (msf.funcs.empty()) continue;
        FunctionP fn = msf.funcs[0];
        fn->isStatic = m.isStatic;
        fn->isCtor = m.fn->isCtor;
        m.fn = fn;
      }
      std::error_code ec;
      for (auto &it : fs::directory_iterator(dir, ec)) {
        if (it.path().extension() != ".m") continue;
        std::string stem = it.path().stem().string();
        if (stem == cd.name) continue;
        bool known = false;
        for (auto &m : cd.methods)
          if (m.fn->name == stem) known = true;
        if (known) continue;
        int sid = loadSideFile(it.path(), pkg, ci->full);
        SourceFile &msf = prog.files[sid];
        if (msf.funcs.empty() || msf.isScript) continue;
        MethodDef md;
        md.fn = msf.funcs[0];
        cd.methods.push_back(md);
      }
    }
    // methods
    for (auto &m : cd.methods) {
      if (m.fn->declOnly) continue;  // abstract declaration
      Function &f = *m.fn;
      f.ownerClass = ci->full;
      if (f.name == cd.name) f.isCtor = true;
      f.isStatic = m.isStatic;
      f.cname = (f.isCtor ? "CT" : "M") + std::to_string(f.fileId) + "_" + mang + "_" + mangleName(f.name);
      f.cname += f.isCtor ? "" : "";
      if (f.isCtor) {
        ci->ctor = m.fn;
        ci->ctorC = f.cname;
        worklist.push_back({&f, f.cname, f.fileId});
      } else {
        worklist.push_back({&f, f.cname, f.fileId});
        if (f.name.find('.') == std::string::npos) methodNames.insert(f.name);
        if (f.isStatic) publicFns[ci->full + "." + f.name] = FnRef{&f, f.cname, f.fileId};
      }
    }
    if (!ci->ctor) {  // default constructor
      auto f = synthFn(*ci, cd.name, "CT" + std::to_string(ci->fileId) + "_" + mang, classPath, cd.line);
      f->isCtor = true;
      f->outs.push_back("obj");
      f->varargin = true;  // Octave's implicit constructor accepts (and ignores) any arguments
      ci->ctor = f;
      ci->ctorC = f->cname;
      worklist.push_back({f.get(), f->cname, ci->fileId});
    }
    publicFns[ci->full] = FnRef{ci->ctor.get(), ci->ctorC, ci->ctor->fileId, true};
    // properties: default value / constant initializers
    for (auto &pd : cd.props) {
      std::string pc = "PI" + std::to_string(ci->fileId) + "_" + mang + "_" + mangleName(pd.name);
      if (pd.init || pd.constant) {
        auto f = synthFn(*ci, "property " + pd.name, pc, classPath, pd.line);
        f->outs.push_back("v");
        auto st = std::make_shared<Stmt>(SK::Assign);
        st->line = pd.line;
        auto lhs = std::make_shared<Expr>(EK::Id);
        lhs->name = "v";
        st->lhs.push_back(lhs);
        if (pd.init) st->e = pd.init;
        else st->e = std::make_shared<Expr>(EK::Matrix);
        f->body.push_back(st);
        worklist.push_back({f.get(), pc, ci->fileId});
        if (pd.constant) publicFns[ci->full + "." + pd.name] = FnRef{f.get(), pc, ci->fileId};
      }
    }
    pendingClasses.push_back(ci);
  }

  // Resolve superclasses (loading them), then build the registration code of every pending class.
  void finalizeClasses() {
    while (!pendingClasses.empty()) {
      ClassInfo *ci = pendingClasses.back();
      pendingClasses.pop_back();
      if (ci->finalized) continue;
      ci->finalized = true;
      for (auto &s : ci->supers) {
        if (isBuiltinClass(s) || classByFull.count(s)) continue;
        findFn(s, ci->fileId);
        if (!classByFull.count(s))
          throw CompileError(prog.files[ci->fileId].path, ci->def->line, 1,
                             "superclass '" + s + "' of class '" + ci->full + "' not found");
      }
    }
  }

  static std::string cflags(const std::string &acc, bool hidden) {
    std::string f;
    if (acc == "private") f += "|OC_ACC_PRIVATE";
    else if (acc == "protected") f += "|OC_ACC_PROTECTED";
    if (hidden) f += "|OC_ACC_HIDDEN";
    return f;
  }

  void emitClass(ClassInfo *ci, std::ostringstream &o) {
    if (ci->emitted) return;
    ci->emitted = true;
    std::string sup;
    for (auto &s : ci->supers) {
      auto it = classByFull.find(s);
      if (it != classByFull.end()) emitClass(it->second, o);
      sup += (sup.empty() ? "" : ";") + s;
    }
    o << "  { OClass *c_ = oc_class_register(" << cstr(ci->full) << ", " << (ci->def->isAbstract ? 1 : 0) << ", "
      << (sup.empty() ? "NULL" : cstr(sup)) << ", " << ci->ctorC << ");\n";
    const std::string mang = mangleName(ci->full);
    for (auto &pd : ci->def->props) {
      std::string pc = "PI" + std::to_string(ci->fileId) + "_" + mang + "_" + mangleName(pd.name);
      std::string fl = "0";
      if (pd.constant) fl += "|OC_PROP_CONSTANT";
      if (pd.dependent) fl += "|OC_PROP_DEPENDENT";
      if (pd.hidden) fl += "|OC_PROP_HIDDEN";
      if (pd.transient) fl += "|OC_PROP_TRANSIENT";
      if (pd.getAccess == "private") fl += "|OC_PROP_GET_PRIVATE";
      else if (pd.getAccess == "protected") fl += "|OC_PROP_GET_PROTECTED";
      if (pd.setAccess == "private" || pd.setAccess == "immutable") fl += "|OC_PROP_SET_PRIVATE";
      else if (pd.setAccess == "protected") fl += "|OC_PROP_SET_PROTECTED";
      o << "    oc_class_prop(c_, " << cstr(pd.name) << ", " << ((pd.init || pd.constant) ? pc : "NULL") << ", " << fl
        << ");\n";
    }
    for (auto &m : ci->def->methods) {
      if (m.fn->declOnly || m.fn->isCtor) continue;
      std::string fl = "0";
      if (m.fn->isStatic) fl += "|OC_METH_STATIC";
      if (m.isAbstract) fl += "|OC_METH_ABSTRACT";
      if (m.hidden) fl += "|OC_METH_HIDDEN";
      if (m.access == "private") fl += "|OC_METH_PRIVATE";
      else if (m.access == "protected") fl += "|OC_METH_PROTECTED";
      o << "    oc_class_method(c_, " << cstr(m.fn->name) << ", " << m.fn->cname << ", " << fl << ");\n";
    }
    o << "  }\n";
  }

  // Function wrapper that dispatches on class-object arguments (method call syntax method(obj, ...)).
  std::string dispatchWrapper(const std::string &name, const std::string &fallback) {
    std::string key = name + "|" + fallback;
    auto it = wrappers.find(key);
    if (it != wrappers.end()) return it->second;
    std::string cn = "D" + std::to_string(wrappers.size() + 1) + "_" + mangleName(name);
    wrappers[key] = cn;
    protos << "static void " << cn << "(OV *const *caps, int nin, OV **in, int nout, OV **out);\n";
    defs << "static void " << cn << "(OV *const *caps, int nin, OV **in, int nout, OV **out) {\n"
         << "  (void)caps; oc_dispatch(" << cstr(name) << ", " << (fallback.empty() ? "NULL" : fallback)
         << ", nin, in, nout, out);\n}\n\n";
    return cn;
  }

  // ---- compile-time evaluation of addpath(...) -------------------------------------
  // Octave programs extend the search path at run time, typically with
  //   addpath(fullfile(fileparts(mfilename('fullpath')), 'lib'))
  // octc resolves functions at compile time, so such calls are evaluated here when
  // their arguments are compile-time constants, and the directories join the search path.
  using Env = std::map<std::string, std::string>;

  static std::string parentDir(const std::string &p) {
    size_t k = p.find_last_of("/\\");
    if (k == std::string::npos) return "";
    if (k == 0) return p.substr(0, 1);
    return p.substr(0, k);
  }

  void genpathInto(const fs::path &d, std::string &out) {
    std::error_code ec;
    if (!fs::is_directory(d, ec)) return;
    if (!out.empty()) out += ';';
    out += d.string();
    for (auto &it : fs::directory_iterator(d, ec)) {
      std::string n = it.path().filename().string();
      if (n.empty() || n[0] == '.' || n[0] == '@' || n[0] == '+' || n == "private") continue;
      if (it.is_directory(ec)) genpathInto(it.path(), out);
    }
  }

  bool constStr(const ExprP &e, const std::string &file, const Env &env, std::string &out) {
    if (!e) return false;
    if (e->k == EK::Str) {
      out = e->str;
      return true;
    }
    if (e->k == EK::Id) {
      auto it = env.find(e->name);
      if (it != env.end()) {
        out = it->second;
        return true;
      }
      if (e->name == "mfilename") {
        out = fs::path(file).stem().string();
        return true;
      }
      if (e->name == "pwd") {
        std::error_code ec;
        out = fs::current_path(ec).string();
        return !ec;
      }
      return false;
    }
    if (e->k == EK::Matrix && e->rows.size() == 1) {
      std::string acc, s;
      for (auto &x : e->rows[0]) {
        if (!constStr(x, file, env, s)) return false;
        acc += s;
      }
      out = acc;
      return true;
    }
    if (e->k == EK::Index && e->brk == '(' && e->a && e->a->k == EK::Id && !env.count(e->a->name)) {
      const std::string &fn = e->a->name;
      std::vector<std::string> a;
      for (auto &x : e->args) {
        std::string s;
        if (!constStr(x, file, env, s)) return false;
        a.push_back(s);
      }
      std::error_code ec;
      fs::path abs = fs::absolute(fs::path(file), ec);
      if (fn == "mfilename") {
        if (a.empty()) out = abs.stem().string();
        else if (a[0] == "fullpath") out = (abs.parent_path() / abs.stem()).string();
        else if (a[0] == "fullpathext") out = abs.string();
        else return false;
        return true;
      }
      if (fn == "fileparts" && a.size() == 1) {
        out = parentDir(a[0]);
        return true;
      }
      if (fn == "fullfile") {
        std::string acc;
        for (auto &s : a) {
          if (s.empty()) continue;
          if (!acc.empty() && acc.back() != '/' && acc.back() != '\\') acc += '/';
          acc += s;
        }
        out = acc;
        return true;
      }
      if (fn == "genpath" && !a.empty()) {
        std::string acc;
        genpathInto(fs::path(a[0]), acc);
        out = acc.empty() ? a[0] : acc;
        return true;
      }
      if (fn == "pwd" && a.empty()) {
        out = fs::current_path(ec).string();
        return true;
      }
    }
    return false;
  }

  void addSearchDirs(const std::string &spec, const std::string &file) {
    std::vector<std::string> parts;
    std::string cur;
    for (size_t i = 0; i < spec.size(); i++) {
      char c = spec[i];
      bool drive = c == ':' && cur.size() == 1 && std::isalpha((unsigned char)cur[0]);  // C:\...
      if (c == ';' || (c == ':' && !drive)) {
        parts.push_back(cur);
        cur.clear();
      } else
        cur += c;
    }
    parts.push_back(cur);
    for (auto &p : parts) {
      if (p.empty() || p[0] == '-') continue;
      fs::path d(p);
      std::error_code ec;
      if (d.is_relative()) {  // relative to the calling file or, as in Octave, to the current directory
        fs::path here = fs::path(file).parent_path() / d;
        if (fs::is_directory(here, ec)) d = here;
        if (fs::is_directory(d, ec)) prog.compiledDirs.push_back(p);
      }
      if (!fs::is_directory(d, ec)) continue;
      std::string ds = fs::weakly_canonical(d, ec).string();
      if (std::find(prog.searchPath.begin(), prog.searchPath.end(), ds) == prog.searchPath.end())
        prog.searchPath.push_back(ds);
    }
  }

  // ---- Forge packages: `pkg load NAME` puts the installed package's directory on the search path, as
  // in Octave. Packages are found in OCTC_FORGE_PATH (directories holding NAME-VERSION folders, or the
  // package folders themselves) and in the package directories of installed GNU Octave versions.
  std::map<std::string, std::string> forgeIndex;  // package name -> directory (newest version)
  bool forgeScanned = false;
  // packages loaded by the program: functions their PKG_ADD registers with __all_opts__, and dependencies
  std::map<std::string, std::vector<std::string>> pkgOptFns, pkgDeps;

  static int cmpVersion(const std::string &a, const std::string &b) {
    size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
      long x = 0, y = 0;
      while (i < a.size() && std::isdigit((unsigned char)a[i])) x = x * 10 + (a[i++] - '0');
      while (j < b.size() && std::isdigit((unsigned char)b[j])) y = y * 10 + (b[j++] - '0');
      if (x != y) return x < y ? -1 : 1;
      if (i < a.size()) i++;
      if (j < b.size()) j++;
    }
    return 0;
  }

  void forgeAddRoot(const fs::path &root, std::map<std::string, std::string> &ver) {
    std::error_code ec;
    if (!fs::is_directory(root, ec)) return;
    auto consider = [&](const fs::path &d) {
      std::string n = d.filename().string();
      size_t dash = n.rfind('-');
      if (dash == std::string::npos || dash == 0 || dash + 1 >= n.size() || !std::isdigit((unsigned char)n[dash + 1]))
        return false;
      if (!fs::exists(d / "packinfo", ec) && !fs::exists(d / "PKG_ADD", ec)) return false;
      std::string name = n.substr(0, dash), v = n.substr(dash + 1);
      if (!forgeIndex.count(name) || cmpVersion(ver[name], v) < 0) {
        forgeIndex[name] = d.string();
        ver[name] = v;
      }
      return true;
    };
    if (consider(root)) return;
    for (auto &it : fs::directory_iterator(root, ec))
      if (it.is_directory(ec)) consider(it.path());
  }

  void scanForge() {
    if (forgeScanned) return;
    forgeScanned = true;
    std::map<std::string, std::string> ver;
    std::error_code ec;
    if (const char *e = std::getenv("OCTC_FORGE_PATH")) {
      std::string s = e, cur;
      if (s == "off" || s == "none" || s == "OFF" || s == "NONE") return;
#ifdef _WIN32
      const char sep = ';';
#else
      const char sep = ':';
#endif
      for (size_t i = 0; i <= s.size(); i++)
        if (i == s.size() || s[i] == sep) {
          if (!cur.empty()) forgeAddRoot(cur, ver);
          cur.clear();
        } else
          cur += s[i];
      if (!forgeIndex.empty()) return;  // an explicit Forge path replaces the auto-detected installations
    }
    std::vector<fs::path> octRoots;
#ifdef _WIN32
    for (const char *ev : {"LOCALAPPDATA", "ProgramFiles", "ProgramW6432"})
      if (const char *b = std::getenv(ev)) {
        fs::path base = fs::path(b) / (std::string(ev) == "LOCALAPPDATA" ? "Programs/GNU Octave" : "GNU Octave");
        if (fs::is_directory(base, ec))
          for (auto &it : fs::directory_iterator(base, ec)) octRoots.push_back(it.path() / "mingw64/share/octave/packages");
      }
    if (const char *a = std::getenv("APPDATA")) octRoots.push_back(fs::path(a) / "octave");
#else
    for (const char *d : {"/usr/share/octave/packages", "/usr/local/share/octave/packages",
                          "/opt/homebrew/share/octave/packages", "/opt/local/share/octave/packages"})
      octRoots.push_back(d);
    if (const char *h = std::getenv("HOME")) {
      fs::path u = fs::path(h) / ".local/share/octave";
      if (fs::is_directory(u, ec))
        for (auto &it : fs::directory_iterator(u, ec)) octRoots.push_back(it.path() / "packages");
    }
#endif
    // newest Octave installation last, so its package versions win ties
    std::sort(octRoots.begin(), octRoots.end());
    for (auto &r : octRoots) forgeAddRoot(r, ver);
  }

  void loadForgePackage(const std::string &name, const std::string &file) {
    scanForge();
    auto it = forgeIndex.find(name);
    if (it == forgeIndex.end()) {
      static const std::set<std::string> kBuiltinPkgs = {"optim", "signal", "statistics", "control", "io"};
      if (kBuiltinPkgs.count(name)) {
        pkgOptFns[name];  // allow `pkg load <name>` at runtime using octc's embedded stdlib/runtime
        return;
      }
      gDiag.warn(file, 1, 1, "Forge package '" + name + "' is not installed (set OCTC_FORGE_PATH)");
      return;
    }
    std::error_code ec;
    std::string ds = fs::weakly_canonical(it->second, ec).string();
    if (std::find(prog.searchPath.begin(), prog.searchPath.end(), ds) != prog.searchPath.end()) return;
    prog.searchPath.insert(prog.searchPath.begin(), ds);  // pkg load prepends, like addpath
    {
      std::vector<std::string> &reg = pkgOptFns[name];
      std::ifstream pa(fs::path(it->second) / "PKG_ADD");
      std::string ln;
      while (std::getline(pa, ln)) {
        size_t a = ln.find("__all_opts__");
        if (a == std::string::npos) continue;
        size_t q1 = ln.find('"', a), q2 = q1 == std::string::npos ? q1 : ln.find('"', q1 + 1);
        if (q2 != std::string::npos) reg.push_back(ln.substr(q1 + 1, q2 - q1 - 1));
      }
    }
    // like pkg load, also load the packages named in DESCRIPTION's Depends: (except octave itself)
    std::ifstream in(fs::path(it->second) / "packinfo" / "DESCRIPTION");
    std::string line, deps;
    bool inDeps = false;
    while (std::getline(in, line)) {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      if (line.rfind("Depends:", 0) == 0) {
        inDeps = true;
        deps += line.substr(8);
      } else if (inDeps && !line.empty() && (line[0] == ' ' || line[0] == '\t'))
        deps += line;
      else
        inDeps = false;
    }
    std::string cur;
    for (size_t i = 0; i <= deps.size(); i++) {
      if (i == deps.size() || deps[i] == ',') {
        size_t a = cur.find_first_not_of(" \t");
        std::string nm;
        for (size_t j = a == std::string::npos ? cur.size() : a; j < cur.size(); j++) {
          char ch = cur[j];
          if (!(std::isalnum((unsigned char)ch) || ch == '_' || ch == '-')) break;
          nm += ch;
        }
        std::transform(nm.begin(), nm.end(), nm.begin(), ::tolower);
        if (!nm.empty() && nm != "octave") {
          pkgDeps[name].push_back(nm);
          loadForgePackage(nm, file);
        }
        cur.clear();
      } else
        cur += deps[i];
    }
  }

  // `pkg load NAME...` / pkg("load", ...): constant names load directly; names computed at run time
  // (pkg("load", p{1}) in a loop) resolve to the installed packages named by string literals in the file.
  void scanPkgLoad(const ExprP &call, const std::string &file, const Env &env) {
    std::vector<std::string> names;
    bool dynamic = false;
    std::string verb;
    if (call->args.empty() || !constStr(call->args[0], file, env, verb) || verb != "load") return;
    for (size_t i = 1; i < call->args.size(); i++) {
      std::string v;
      if (constStr(call->args[i], file, env, v)) names.push_back(v);
      else dynamic = true;
    }
    if (dynamic) {
      scanForge();
      std::ifstream in(file, std::ios::binary);
      std::stringstream ss;
      ss << in.rdbuf();
      std::string src = ss.str();
      for (size_t i = 0; i < src.size(); i++) {
        char q = src[i];
        if (q != '\'' && q != '"') continue;
        size_t j = i + 1;
        while (j < src.size() && (std::isalnum((unsigned char)src[j]) || src[j] == '_' || src[j] == '-')) j++;
        if (j < src.size() && src[j] == q && j > i + 1) {
          std::string w = src.substr(i + 1, j - i - 1);
          if (forgeIndex.count(w)) names.push_back(w);
        }
      }
    }
    for (auto &n : names) loadForgePackage(n, file);
  }

  void scanBlock(const Block &b, const std::string &file, Env &env) {
    for (auto &s : b) {
      if (!s) continue;
      if (s->k == SK::Assign && s->lhs.size() == 1 && s->lhs[0] && s->lhs[0]->k == EK::Id && s->aop < 0) {
        std::string v;
        if (constStr(s->e, file, env, v)) env[s->lhs[0]->name] = v;
        else env.erase(s->lhs[0]->name);
      }
      const ExprP &call = s->e;
      if ((s->k == SK::Expr || s->k == SK::Assign) && call && call->k == EK::Index && call->a &&
          call->a->k == EK::Id && call->a->name == "addpath") {
        for (auto &x : call->args) {
          std::string v;
          if (constStr(x, file, env, v)) addSearchDirs(v, file);
        }
      }
      if ((s->k == SK::Expr || s->k == SK::Assign) && call && call->k == EK::Index && call->a &&
          call->a->k == EK::Id && call->a->name == "pkg")
        scanPkgLoad(call, file, env);
      for (auto &cl : s->clauses) scanBlock(cl.second, file, env);
      scanBlock(s->body, file, env);
      scanBlock(s->elseb, file, env);
      scanBlock(s->catchb, file, env);
    }
  }

  void scanAddpath(int idx) {
    notePrivateScan(idx);
    SourceFile &sf = prog.files[idx];
    std::string path = sf.path;
    std::vector<FunctionP> fns = sf.funcs;
    FunctionP scr = sf.script;
    for (auto &f : fns) {
      Env env;
      scanBlock(f->body, path, env);
    }
    if (scr) {
      Env env;
      scanBlock(scr->body, path, env);
    }
  }

  // Source files that may define `name` below directory `dir`: name.m, @name/name.m, and for a
  // dotted name a.b.c the same inside +a/+b.
  static void sourceCandidates(const std::string &name, const fs::path &dir, std::vector<fs::path> &out,
                               std::string &pkg, bool sci) {
    std::vector<std::string> seg;
    std::string cur;
    for (char c : name) {
      if (c == '.') {
        seg.push_back(cur);
        cur.clear();
      } else
        cur += c;
    }
    seg.push_back(cur);
    fs::path base = dir;
    pkg.clear();
    for (size_t i = 0; i + 1 < seg.size(); i++) {
      base /= "+" + seg[i];
      pkg += (pkg.empty() ? "" : ".") + seg[i];
    }
    const std::string &leaf = seg.back();
    if (sci) {
      out.push_back(base / (leaf + ".sci"));
      return;
    }
    out.push_back(base / (leaf + ".m"));
    out.push_back(base / ("@" + leaf) / (leaf + ".m"));
  }

  bool isPackageRoot(const std::string &seg) {
    std::error_code ec;
    for (auto &dir : prog.searchPath)
      if (fs::is_directory(fs::path(dir) / ("+" + seg), ec)) return true;
    return seg == "containers" && !prog.scilab;  // containers.Map is in the embedded library
  }

  // Look for name.m on the search path; parse and register it.
  bool loadFromPath(const std::string &name) {
    for (auto &dir : prog.searchPath) {
      std::vector<fs::path> cands;
      std::string pkg;
      sourceCandidates(name, fs::path(dir), cands, pkg, prog.scilab);
      for (auto &p : cands) {
        std::error_code ec;
        if (!fs::exists(p, ec)) continue;
        for (auto &f : prog.files)
          if (fs::equivalent(fs::path(f.path), p, ec)) return false;
        std::ifstream in(p, std::ios::binary);
        std::stringstream ss;
        ss << in.rdbuf();
        int id = (int)prog.files.size();
        SourceFile sf = prog.scilab ? parseScilabFile(p.string(), ss.str(), id, nullptr) : parseFile(p.string(), ss.str(), id);
        sf.pkg = pkg;
        prog.files.push_back(std::move(sf));
        registerFile(id);
        SourceFile &nf = prog.files[id];
        if (nf.isScript) {
          gDiag.warn(p.string(), 1, 1, "'" + name + "' is a script file; calling scripts as functions is not supported");
          return false;
        }
        scanAddpath(id);
        if (nf.cls) {
          for (auto &f : nf.funcs) worklist.push_back(fileFns[id][f->name]);
          finalizeClasses();
          return true;
        }
        if (!publicFns.count(name)) publicFns[name] = fileFns[id][nf.funcs[0]->name];
        for (auto &f : nf.funcs) worklist.push_back(fileFns[id][f->name]);
        return true;
      }
    }
    return false;
  }
  // Library sources embedded in octc (stdlib/*.m): used when nothing on the search path defines `name`.
  bool loadFromStdlib(const std::string &name) {
    std::string src;
    if (!(prog.scilab ? scilabStdlibSource(name, src) : stdlibSource(name, src))) return false;
    std::string path = "<octc stdlib>/" + name + (prog.scilab ? ".sci" : ".m");
    for (auto &f : prog.files)
      if (f.path == path) return false;
    int id = (int)prog.files.size();
    SourceFile sf = prog.scilab ? parseScilabFile(path, src, id, nullptr) : parseFile(path, src, id);
    if (size_t dot = name.rfind('.'); dot != std::string::npos) sf.pkg = name.substr(0, dot);
    prog.files.push_back(std::move(sf));
    registerFile(id);
    SourceFile &nf = prog.files[id];
    if (nf.isScript) return false;
    if (nf.cls) {
      for (auto &f : nf.funcs) worklist.push_back(fileFns[id][f->name]);
      finalizeClasses();
      return true;
    }
    if (!publicFns.count(name)) publicFns[name] = fileFns[id][nf.funcs[0]->name];
    for (auto &f : nf.funcs) worklist.push_back(fileFns[id][f->name]);
    return true;
  }

  // private/ functions: visible to the files of the directory that holds the private folder (and to the
  // other files inside it). Octave's precedence puts them after subfunctions, before the path.
  std::map<std::string, FnRef> privateFns;  // "<private dir>|name" -> function
  std::set<std::string> privateMiss;
  // files that look functions up by name at run time (str2func, feval): their whole private folder is
  // compiled in and registered, since the name may be any of its functions
  std::vector<std::pair<std::string, int>> privScan;
  std::set<std::string> privScanned;

  void notePrivateScan(int idx) {
    const std::string &fp = prog.files[idx].path;
    if (fp.rfind("<octc", 0) == 0) return;
    std::error_code ec;
    fs::path dir = fs::absolute(fs::path(fp), ec).parent_path();
    fs::path pdir = dir.filename() == "private" ? dir : dir / "private";
    if (privScanned.count(pdir.string()) || !fs::is_directory(pdir, ec)) return;
    std::ifstream in(fp, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    std::string src = ss.str();
    if (src.find("str2func") == std::string::npos && src.find("feval") == std::string::npos) return;
    privScanned.insert(pdir.string());
    privScan.push_back({pdir.string(), idx});
  }

  const FnRef *findPrivate(const std::string &name, int fileId) {
    if (fileId < 0 || fileId >= (int)prog.files.size() || name.find('.') != std::string::npos) return nullptr;
    const std::string &fp = prog.files[fileId].path;
    if (fp.rfind("<octc", 0) == 0) return nullptr;
    std::error_code ec;
    fs::path dir = fs::absolute(fs::path(fp), ec).parent_path();
    fs::path pdir = dir.filename() == "private" ? dir : dir / "private";
    std::string key = pdir.string() + "|" + name;
    auto it = privateFns.find(key);
    if (it != privateFns.end()) return &it->second;
    if (privateMiss.count(key)) return nullptr;
    fs::path p = pdir / (name + ".m");
    if (!fs::exists(p, ec)) {
      privateMiss.insert(key);
      return nullptr;
    }
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    int id = (int)prog.files.size();
    prog.files.push_back(parseFile(p.string(), ss.str(), id));
    registerFile(id);
    if (prog.files[id].isScript || prog.files[id].cls || prog.files[id].funcs.empty()) {
      privateMiss.insert(key);
      return nullptr;
    }
    scanAddpath(id);
    for (auto &f : prog.files[id].funcs) worklist.push_back(fileFns[id][f->name]);
    privateFns[key] = fileFns[id][prog.files[id].funcs[0]->name];
    return &privateFns[key];
  }

  const FnRef *findFn(const std::string &name, int fileId) {
    if (prog.scilab) {
      auto pit = publicFns.find(name);
      if (pit != publicFns.end()) return &pit->second;
      if (!sciBuiltins().count(name) && (loadFromPath(name) || loadFromStdlib(name))) {
        pit = publicFns.find(name);
        if (pit != publicFns.end()) return &pit->second;
      }
      return nullptr;
    }
    if (fileId < (int)fileFns.size()) {
      auto it = fileFns[fileId].find(name);
      if (it != fileFns[fileId].end()) return &it->second;
    }
    if (const FnRef *pr = findPrivate(name, fileId)) return pr;
    auto it = publicFns.find(name);
    if (it != publicFns.end()) return &it->second;
    if (!isBuiltin(name) && (loadFromPath(name) || loadFromStdlib(name))) {
      auto it2 = publicFns.find(name);
      if (it2 != publicFns.end()) return &it2->second;
    }
    return nullptr;
  }

  std::string constant(const std::string &key, const std::string &init) {
    auto it = constPool.find(key);
    if (it != constPool.end()) return it->second;
    std::string n = "K" + std::to_string(++constN);
    constPool[key] = n;
    statics << "static OV *" << n << ";\n";
    consts << "  " << n << " = " << init << "; " << n << "->refc = 1 << 30;\n";
    return n;
  }

  void genFunction(const Function &f, int fileId, FnGen *parentG = nullptr);
  bool hasClasses() const { return !classes.empty(); }
  void analyzeNest(const Function &f);
  void resolveNest(const Function &f);
  std::string run();
};

void FnGen::fail(const ExprP &e, const std::string &m) {
  throw CompileError(F ? F->file : G.prog.files[fileId].path, e ? e->line : 0, e ? e->col : 0, m);
}
void FnGen::failS(const StmtP &s, const std::string &m) {
  throw CompileError(F ? F->file : G.prog.files[fileId].path, s ? s->line : 0, s ? s->col : 0, m);
}

std::string FnGen::resolveFn(const std::string &name, int line, int col) {
  if (sci) {
    if (const FnRef *r = G.findFn(name, fileId)) return r->cname;
    auto it = sciBuiltins().find(name);
    if (it != sciBuiltins().end() && sciIsGui(it->second)) G.prog.usesGui = true;
    return it == sciBuiltins().end() ? "" : it->second;
  }
  {
    std::string cn, caps;
    int nc;
    if (resolveNested(name, cn, caps, nc)) {
      nestCapsOf[cn] = {caps, nc};
      return cn;
    }
  }
  const bool isMethodName = G.methodNames.count(name) > 0;
  const FnRef *r = G.findFn(name, fileId);
  if (r) return (isMethodName && !r->isClass) ? G.dispatchWrapper(name, r->cname) : r->cname;
  if (!imports.empty() && name.find('.') == std::string::npos) {
    for (auto &im : imports) {
      std::string cand;
      if (im.size() > 2 && im.compare(im.size() - 2, 2, ".*") == 0) cand = im.substr(0, im.size() - 1) + name;
      else if (im.size() > name.size() + 1 && im.compare(im.size() - name.size() - 1, name.size() + 1, "." + name) == 0)
        cand = im;
      if (cand.empty()) continue;
      const FnRef *ri = G.findFn(cand, fileId);
      if (ri) return ri->cname;
    }
  }
  if (isBuiltin(name)) {
    if (isGuiBuiltin(name)) G.prog.usesGui = true;
    return isMethodName ? G.dispatchWrapper(name, "oc_bi_" + name) : "oc_bi_" + name;
  }
  if (isMethodName) return G.dispatchWrapper(name, "");
  if (!G.missingWarned.count(name)) {
    G.missingWarned.insert(name);
    gDiag.warn(F ? F->file : G.prog.files[fileId].path, line, col,
               "'" + name + "' is not a known variable or function; it will be looked up at run time");
  }
  return "";
}
// ---------------------------------------------------------------- packages
// `pkg.sub.f` where pkg is a +pkg folder: collapse the field chain into one dotted identifier
// so that it resolves like any other function name (calls, handles, feval).
void FnGen::rewritePkgExpr(const ExprP &e, std::set<std::string> &bound) {
  if (!e) return;
  if (e->k == EK::Anon) {
    std::set<std::string> b2 = bound;
    for (auto &p : e->params) b2.insert(p);
    rewritePkgExpr(e->a, b2);
    return;
  }
  rewritePkgExpr(e->a, bound);
  rewritePkgExpr(e->b, bound);
  rewritePkgExpr(e->c, bound);
  for (auto &x : e->args) rewritePkgExpr(x, bound);
  for (auto &r : e->rows)
    for (auto &x : r) rewritePkgExpr(x, bound);
  if (e->k != EK::Field) return;
  std::string dotted;
  ExprP r = e;
  while (r && r->k == EK::Field) {
    dotted = "." + r->name + dotted;
    r = r->a;
  }
  if (!r || r->k != EK::Id || isVar(r->name) || bound.count(r->name)) return;
  if (r->name.find('.') == std::string::npos && !G.isPackageRoot(r->name)) {
    const FnRef *cr = G.findFn(r->name, fileId);  // Class.staticMethod / Class.CONSTANT
    if (!cr || !cr->isClass) return;
  }
  dotted = r->name + dotted;
  const FnRef *ref = G.findFn(dotted, fileId);
  if (!ref) return;
  e->k = EK::Id;
  e->name = dotted;
  e->a = nullptr;
}

void FnGen::rewritePkg(const Block &b) {
  std::set<std::string> none;
  for (auto &s : b) {
    if (!s) continue;
    rewritePkgExpr(s->e, none);
    for (auto &l : s->lhs) rewritePkgExpr(l, none);
    for (auto &i : s->inits) rewritePkgExpr(i, none);
    for (auto &cl : s->clauses) {
      rewritePkgExpr(cl.first, none);
      rewritePkg(cl.second);
    }
    rewritePkg(s->body);
    rewritePkg(s->elseb);
    rewritePkg(s->catchb);
  }
}

void FnGen::scanImports(const Block &b) {
  for (auto &s : b) {
    if (!s) continue;
    if (s->k == SK::Expr && s->e && s->e->k == EK::Index && s->e->a->k == EK::Id && s->e->a->name == "import")
      for (auto &a : s->e->args)
        if (a->k == EK::Str) imports.push_back(a->str);
    for (auto &cl : s->clauses) scanImports(cl.second);
    scanImports(s->body);
    scanImports(s->elseb);
    scanImports(s->catchb);
  }
}

// ---------------------------------------------------------------- variable collection
void FnGen::addVar(const std::string &n) {
  if (n.empty() || n == "~" || vars.count(n)) return;
  VarInfo v;
  v.lv = "L[" + std::to_string(nslots++) + "]";
  vars[n] = v;
}

static std::string rootName(const ExprP &e) {
  ExprP r = e;
  while (r && (r->k == EK::Index || r->k == EK::Field || r->k == EK::DynField)) r = r->a;
  return r && r->k == EK::Id ? r->name : "";
}

static void collectAssignExprs(const ExprP &e, std::vector<std::string> &out) {
  if (!e) return;
  if (e->k == EK::AssignExpr && e->a && !e->a->paren) {
    const Expr *r = e->a.get();
    std::vector<const Expr *> tg;
    if (e->a->k == EK::Matrix && !e->a->rows.empty())
      for (auto &x : e->a->rows[0]) tg.push_back(x.get());
    else
      tg.push_back(r);
    for (const Expr *q : tg) {
      while (q && (q->k == EK::Index || q->k == EK::Field || q->k == EK::DynField)) q = q->a.get();
      if (q && q->k == EK::Id) out.push_back(q->name);
    }
  }
  if (e->k == EK::Anon) return;  // an anonymous function body has its own workspace
  collectAssignExprs(e->a, out);
  collectAssignExprs(e->b, out);
  collectAssignExprs(e->c, out);
  for (auto &x : e->args) collectAssignExprs(x, out);
  for (auto &r : e->rows)
    for (auto &x : r) collectAssignExprs(x, out);
}

void FnGen::collectVars(const Block &b) {
  for (auto &s : b) {
    if (sci && s->e && (s->k == SK::Assign || s->k == SK::MultiAssign || s->k == SK::Expr) && isCallTo(s->e, "execstr") && !s->e->args.empty()) {
      std::string text;
      if (sciLiteralText(s->e->args[0], text)) {
        SourceFile sf = parseScilabFile(F ? F->file : "<execstr>", text + "\n", -1, nullptr);
        if (sf.script) collectVars(sf.script->body);
      }
    }
    if (!sci) {
      std::vector<std::string> av;
      collectAssignExprs(s->e, av);
      for (auto &l : s->lhs) collectAssignExprs(l, av);
      for (auto &cl : s->clauses) collectAssignExprs(cl.first, av);
      for (auto &n : av) addVar(n);
    }
    switch (s->k) {
      case SK::Assign:
      case SK::MultiAssign:
        for (auto &l : s->lhs)
          if (l) addVar(rootName(l));
        // x = evalc("y = ...") also defines the variables its code assigns
        if (s->e && s->e->k == EK::Index && s->e->a->k == EK::Id && s->e->a->name == "evalc" &&
            !s->e->args.empty() && s->e->args[0]->k == EK::Str) {
          try {
            SourceFile sf = parseFile("<evalc>", s->e->args[0]->str + "\n", -1);
            if (sf.script) collectVars(sf.script->body);
          } catch (...) {
          }
        }
        break;
      case SK::For: addVar(s->var->name); break;
      case SK::Try:
        if (!s->ident.empty()) addVar(s->ident);
        break;
      case SK::Global:
      case SK::Persistent:
        for (auto &n : s->names) addVar(n);
        break;
      case SK::Expr: {
        // eval("x = ...") with a literal string defines variables
        ExprP e = s->e;
        if (e && e->k == EK::Index && e->a->k == EK::Id && e->a->name == "eval" && !e->args.empty() &&
            e->args[0]->k == EK::Str) {
          try {
            SourceFile sf = parseFile("<eval>", e->args[0]->str + "\n", -1);
            if (sf.script) collectVars(sf.script->body);
          } catch (...) {
          }
        }
        break;
      }
      default: break;
    }
    collectVars(s->body);
    collectVars(s->elseb);
    collectVars(s->catchb);
    for (auto &c : s->clauses) collectVars(c.second);
  }
}

// `load file` without outputs creates variables at run time: treat every identifier that is
// read in the function and is not a known function as a variable.
bool FnGen::hasLoadCommand(const Block &b) const {
  for (auto &s : b) {
    if (s->k == SK::Expr && s->e) {
      ExprP e = s->e;
      if (e->k == EK::Id && e->name == "load") return true;
      if (e->k == EK::Index && e->brk == '(' && e->a && e->a->k == EK::Id && e->a->name == "load") return true;
    }
    if (hasLoadCommand(s->body) || hasLoadCommand(s->elseb) || hasLoadCommand(s->catchb)) return true;
    for (auto &c : s->clauses)
      if (hasLoadCommand(c.second)) return true;
  }
  return false;
}

static void freeNames(const ExprP &e, const std::set<std::string> &bound, std::vector<std::string> &out);
static void collectFreeIds(const Block &b, std::vector<std::string> &out);
static void collectFreeIdsStmt(const StmtP &s, std::vector<std::string> &out) {
  std::set<std::string> none;
  if (s->e) freeNames(s->e, none, out);
  for (auto &l : s->lhs)
    if (l) freeNames(l, none, out);
  for (auto &c : s->clauses) {
    if (c.first) freeNames(c.first, none, out);
    collectFreeIds(c.second, out);
  }
  collectFreeIds(s->body, out);
  collectFreeIds(s->elseb, out);
  collectFreeIds(s->catchb, out);
}
static void collectFreeIds(const Block &b, std::vector<std::string> &out) {
  for (auto &s : b) collectFreeIdsStmt(s, out);
}

void FnGen::addLoadedNames(const Block &b) {
  std::vector<std::string> ids;
  collectFreeIds(b, ids);
  for (auto &n : ids)
    if (!isVar(n) && !G.findFn(n, fileId) && !isBuiltin(n) && !kCompilerSpecial.count(n) && n != "load") addVar(n);
}
// ---------------------------------------------------------------- expressions
bool FnGen::isCsList(const ExprP &e) const {
  if (!e || e->paren) return false;
  if (e->k == EK::Index && e->brk == '{') return true;
  if (sci) {  // l(1:2), varargin(:): a list gives several values
    if (e->k != EK::Index || e->args.size() != 1) return false;
    if (e->a->k == EK::Id && !isVar(e->a->name) && !const_cast<FnGen *>(this)->sciDyn(e->a->name)) return false;
    EK k = e->args[0]->k;
    return k == EK::Colon || k == EK::Range || k == EK::Matrix;
  }
  if (e->k == EK::Field || e->k == EK::DynField) return true;
  return false;
}

// Push the values of a cs-list producing expression onto list `listName`.
void FnGen::pushCs(const ExprP &e, const std::string &listName) {
  if (e->k == EK::Index) {
    std::string base = gx(e->a);
    std::string arr, cnt, ln;
    endStack.push_back({base, 0, (int)e->args.size()});
    genArgsInto(e->args, base, arr, cnt, ln);
    endStack.pop_back();
    std::string v = uniq("cv"), n = uniq("cn");
    sc("{ OV **" + v + "; int " + n + (e->brk == '(' ? " = sci_index_list(" : " = oc_brace_list(") + base + ", " + cnt + ", " + arr + ", &" + v +
       "); oc_list_push_cs(&" + listName + ", " + n + ", " + v + "); }");
    if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
    return;
  }
  std::string base = gx(e->a);
  std::string nm;
  if (e->k == EK::Field) nm = cstr(e->name);
  else {
    std::string t = gx(e->b);
    nm = strTmp();
    sc(nm + " = oc_to_cstr(oc_dynfield_name(" + t + ")); oc_unref(" + t + ");");
  }
  std::string v = uniq("cv"), n = uniq("cn");
  sc("{ OV **" + v + "; int " + n + " = oc_field_list(" + base + ", " + nm + ", &" + v + "); oc_list_push_cs(&" +
     listName + ", " + n + ", " + v + "); }");
}

// Evaluate argument expressions into a C array (or an oc_list when cs-lists are present).
void FnGen::genArgsInto(const std::vector<ExprP> &args, const std::string &base, std::string &arr, std::string &cnt,
                        std::string &listName, bool rangeIx) {
  bool anyCs = false;
  for (auto &a : args)
    if (isCsList(a)) anyCs = true;
  if (args.empty()) {
    arr = "NULL";
    cnt = "0";
    listName.clear();
    return;
  }
  if (!anyCs) {
    std::vector<std::string> ts;
    for (size_t i = 0; i < args.size(); i++) {
      if (!base.empty() && !endStack.empty()) endStack.back().k = (int)i;
      const ExprP &a = args[i];
      if (rangeIx && a->k == EK::Range) {
        std::string lo = gx(a->a), step = a->b ? gx(a->b) : "NULL", hi = gx(a->c), t = tmp();
        sc(t + " = oc_range_ix(" + lo + ", " + step + ", " + hi + ");");
        ts.push_back(t);
      } else
        ts.push_back(gx(a));
    }
    arr = uniq("a");
    std::string decl = "OV *" + arr + "[" + std::to_string(ts.size()) + "] = {";
    for (size_t i = 0; i < ts.size(); i++) decl += (i ? ", " : "") + ts[i];
    sc(decl + "};");
    cnt = std::to_string(ts.size());
    listName.clear();
    return;
  }
  listName = uniq("l");
  sc("oc_list " + listName + " = {0, 0, NULL};");
  for (size_t i = 0; i < args.size(); i++) {
    if (!base.empty() && !endStack.empty()) endStack.back().k = (int)i;
    if (isCsList(args[i])) {
      pushCs(args[i], listName);
    } else {
      std::string t = gx(args[i]);
      sc("oc_list_push(&" + listName + ", " + t + "); " + t + " = NULL;");
    }
  }
  arr = listName + ".v";
  cnt = listName + ".n";
}

std::string FnGen::callFn(const std::string &fn, const std::string &name, const std::vector<ExprP> &args, int line,
                          int col) {
  std::string arr, cnt, ln;
  genArgsInto(args, "", arr, cnt, ln);
  std::string t = tmp();
  bool pushNames = !sci && !args.empty() && ln.empty() && !fn.empty() && fn.rfind("oc_bi_", 0) != 0;
  std::string an, pan, pnan;
  if (pushNames) {
    an = uniq("an");
    pan = uniq("pan");
    pnan = uniq("pnan");
    std::string decl = "static const char *const " + an + "[" + std::to_string(args.size()) + "] = {";
    for (size_t i = 0; i < args.size(); i++) {
      std::string nm = (args[i] && args[i]->k == EK::Id && !args[i]->paren) ? args[i]->name : "";
      decl += (i ? ", " : "") + cstr(nm);
    }
    sc("{ " + decl + "}; const char *const *" + pan + " = oc_cur_argnames; int " + pnan +
       " = oc_cur_nargnames; oc_cur_argnames = " + an + "; oc_cur_nargnames = " + std::to_string(args.size()) + ";");
  }
  if (fn.empty() && tb && line > 0)
    sc(t + " = oc_call_named_at(" + cstr(name) + ", " + cnt + ", " + arr + ", " + std::to_string(line) + ", " +
       std::to_string(col) + ");");
  else if (fn.empty()) sc(t + " = oc_call_named(" + cstr(name) + ", " + cnt + ", " + arr + ");");
  else if (capsArg(fn) != "NULL")
    sc(t + " = oc_call1c(" + fn + ", " + capsArg(fn) + ", " + cstr(name) + ", " + cnt + ", " + arr + ");");
  else sc(t + " = oc_call1(" + fn + ", " + cstr(name) + ", " + cnt + ", " + arr + ");");
  if (pushNames)
    sc("oc_cur_argnames = " + pan + "; oc_cur_nargnames = " + pnan + "; }");
  if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
  (void)line;
  (void)col;
  return t;
}

bool FnGen::sciDyn(const std::string &n) {
  if (!sci) return false;
  if (!G.findFn(n, fileId) && !sciBuiltins().count(n)) {
    if (!G.sciVars.count(n) && !sciPredef(n) && !G.missingWarned.count(n)) {
      G.missingWarned.insert(n);
      gDiag.warn(F ? F->file : G.prog.files[fileId].path, F ? F->line : 0, 1,
                 "'" + n + "' is not a known variable or function; it will be looked up at run time");
    }
    return true;
  }
  if (sciBuiltins().count(n)) resolveFn(n, 0, 0);  // notes the use of the graphics runtime
  if (!F || F->isScript || F->file.rfind("<octc stdlib>", 0) == 0) return false;
  return G.sciVars.count(n) > 0;
}

// Calls the compiler treats specially in Scilab programs.
std::string FnGen::sciCall(const std::string &name, const std::vector<ExprP> &args, const ExprP &e, bool &handled) {
  handled = true;
  if (name == "execstr" && !args.empty()) {
    std::string text;
    if (sciLiteralText(args[0], text)) return sciExecstr(args, e);
  }
  if (name == "integrate" && args.size() >= 4 && args[0]->k == EK::Str && args[1]->k == EK::Str) {
    // the integrand is text: compile it into a function of the integration variable
    SourceFile sf = parseScilabFile(F ? F->file : "<integrate>", "%integrand=(" + args[0]->str + ")\n", -1, nullptr);
    auto an = std::make_shared<Expr>(EK::Anon);
    an->line = e->line;
    an->col = e->col;
    an->params = {args[1]->str};
    an->a = sf.script->body.at(0)->e;
    std::vector<ExprP> a2 = args;
    a2[0] = an;
    return callFn("sci_bi_integrate", name, a2, e->line, e->col);
  }
  if (name == "part" && args.size() == 2 && hasEndNode(args[1])) {
    std::string s = gx(args[0]), b = tmp(), t = tmp(), arr = uniq("a");
    sc(b + " = sci_part_base(" + s + ");");
    endStack.push_back({b, 0, 1});
    std::string ix = gx(args[1]);
    endStack.pop_back();
    sc("OV *" + arr + "[2] = {" + s + ", " + ix + "};");
    sc(t + " = oc_call1(sci_bi_part, \"part\", 2, " + arr + ");");
    return t;
  }
  handled = false;
  return "";
}

// execstr with literal text: compiled in place; its value is the error code (with "errcatch")
std::string FnGen::sciExecstr(const std::vector<ExprP> &args, const ExprP &e) {
  std::string text, t = tmp(), code = uniq("ec"), md = uniq("md");
  sciLiteralText(args[0], text);
  bool errcatch = false;
  for (size_t i = 1; i < args.size(); i++) errcatch |= args[i]->k == EK::Str && args[i]->str == "errcatch";
  SourceFile sf = parseScilabFile(F ? F->file : "<execstr>", text + "\n", -1, nullptr);
  if (!sf.funcs.empty()) fail(e, "execstr: function definitions inside execstr are not supported; use deff");
  std::ostringstream sub;
  std::swap(body, sub);
  int savedInd = ind;
  ind = 0;
  line("int " + code + " = 0, " + md + " = TB_.mode; TB_.mode = -1;");
  if (errcatch) {
    std::string tr = uniq("tr");
    line("{ oc_try " + tr + "; oc_try_push(&" + tr + ");");
    line("if (setjmp(" + tr + ".jb) == 0) {");
    cstack.push_back({CleanupEntry::Try, "", nullptr, false});
    if (sf.script) genBlock(sf.script->body);
    cstack.pop_back();
    line("oc_try_pop();");
    line("} else { oc_try_caught(&" + tr + "); " + code + " = sci_errcode(); } }");
  } else if (sf.script)
    genBlock(sf.script->body);
  line("TB_.mode = " + md + ";");
  line(t + " = oc_scalar(" + code + ");");
  ind = savedInd;
  std::swap(body, sub);
  sc("{\n" + sub.str() + "}");
  return t;
}

// static tables with the names of the slots and of the globals, for lookups from called functions;
// returns the initializers that follow `prev` in the frame record
std::string FnGen::sciNames(std::ostringstream &o, int slots, const std::string &tag) {
  std::vector<std::string> nm(slots), gl;
  for (auto &kv : vars) {
    if (kv.second.global) gl.push_back(kv.first);
    else if (kv.second.lv.compare(0, 2, "L[") == 0) nm[std::stoi(kv.second.lv.substr(2))] = kv.first;
  }
  o << "static const char *const VN_" << tag << "[] = {";
  for (auto &n : nm) o << cstr(n) << ", ";
  o << "NULL};\nstatic const char *const GN_" << tag << "[] = {";
  for (auto &n : gl) o << cstr(n) << ", ";
  o << "NULL};\n";
  return ", VN_" + tag + ", L, " + std::to_string(slots) + ", nin, nout, " +
         std::to_string(F && F->isScript && !isAnon ? G.opt.sciMode : -1) + ", GN_" + tag + ", " + std::to_string(gl.size());
}

// loops of the program let the windows react (a Stop button can end a running computation)
void FnGen::sciPoll() {
  if (sci && F && F->file.rfind("<octc stdlib>", 0) != 0) line("SCI_POLL();");
}

std::string FnGen::specialValue(const std::string &name, const std::vector<ExprP> &args, const ExprP &e,
                                bool &handled) {
  handled = true;
  if (name == "evalc") {
    // evalc('code' [, 'catch']): compile the literal code inline and capture
    // everything it writes to stdout/stderr at run time.
    if (args.empty() || args[0]->k != EK::Str)
      fail(e, "evalc: only a literal string argument can be compiled ahead of time");
    SourceFile sf = parseFile(F ? F->file : "<evalc>", args[0]->str + "\n", -1);
    if (!sf.script) fail(e, "evalc: function definitions inside evalc are not supported");
    std::string cap = uniq("cap"), tr = uniq("tr"), t = tmp();
    std::ostringstream sub;
    std::swap(body, sub);
    int savedInd = ind;
    ind = 0;
    line("int " + cap + " = oc_capture_begin();");
    line("{ oc_try " + tr + "; oc_try_push(&" + tr + ");");
    line("if (setjmp(" + tr + ".jb) == 0) {");
    cstack.push_back({CleanupEntry::Try, "", nullptr, false});
    genBlock(sf.script->body);
    cstack.pop_back();
    line("oc_try_pop();");
    line("} else {");
    line("oc_try_caught(&" + tr + ");");
    if (args.size() >= 2 && args[1]->k == EK::Str) {
      // evalc(try, catch): the catch code's output is captured too
      SourceFile cf = parseFile(F ? F->file : "<evalc>", args[1]->str + "\n", -1);
      if (cf.script) genBlock(cf.script->body);
    } else {
      // restore the streams, then let the error propagate
      line("oc_capture_abort(" + cap + "); oc_rethrow_last();");
    }
    line("} }");
    line(t + " = oc_capture_end(" + cap + ");");
    ind = savedInd;
    std::swap(body, sub);
    sc("{\n" + sub.str() + "}");
    return t;
  }
  if (name == "nargin" && args.empty()) {
    std::string t = tmp();
    sc(t + " = oc_scalar((double)nin);");
    return t;
  }
  if ((name == "nargin" || name == "nargout") && args.size() == 1) {
    std::string a = gx(args[0]), t = tmp();
    sc(t + " = oc_nargin_of(" + a + ", " + (name == "nargout" ? "1" : "0") + ");");
    return t;
  }
  if (name == "nargout" && args.empty()) {
    std::string t = tmp();
    sc(t + " = oc_scalar((double)nout);");
    return t;
  }
  if (name == "mfilename" && args.size() <= 1) {
    std::string file = F ? F->file : G.prog.files[fileId].path;
    std::string stem = fs::path(file).stem().string();
    std::string mode = args.size() == 1 && args[0]->k == EK::Str ? args[0]->str : "";
    std::string t = tmp();
    if (mode == "fullpath" || mode == "fullpathext")
      sc(t + " = oc_mfilename_full(" + cstr(stem) + ", " + (mode == "fullpathext" ? "1" : "0") + ");");
    else
      sc(t + " = oc_str(" + cstr(stem) + ");");
    return t;
  }
  if (name == "isargout") {
    std::string t = tmp();
    if (args.size() == 1) {
      std::string a = gx(args[0]);
      sc(t + " = oc_logical(oc_to_double(" + a + ", \"isargout\") <= (nout > 1 ? nout : 1));");
    } else {
      sc(t + " = oc_logical(1);");
    }
    return t;
  }
  if (name == "exist" && !args.empty() && args[0]->k == EK::Str) {
    std::string n = args[0]->str;
    std::string kind = args.size() > 1 && args[1]->k == EK::Str ? args[1]->str : "";
    std::string t = tmp();
    if (isVar(n) && (kind.empty() || kind == "var")) {
      sc(t + " = oc_scalar(" + vars[n].lv + " ? 1.0 : 0.0);");
      return t;
    }
    if (kind == "var") {
      sc(t + " = oc_scalar(0);");
      return t;
    }
    const FnRef *r = G.findFn(n, fileId);
    double code = r ? 2 : (isBuiltin(n) ? 5 : 0);
    if (code == 0) {
      // fall back to runtime file checks
      std::string a = gx(args[0]);
      sc(t + " = oc_call1(oc_bi_exist, \"exist\", 1, &" + a + ");");
      return t;
    }
    sc(t + " = oc_scalar(" + dbl(code) + ");");
    return t;
  }
  if (name == "eval" || name == "evalin" || name == "assignin") {
    if (name == "eval") fail(e, "eval: only statements with a literal string argument can be compiled by octc");
    fail(e, name + ": dynamic workspace access is not supported by octc");
  }
  handled = false;
  return "";
}

static bool hasEndNode(const ExprP &x) {
  if (!x) return false;
  if (x->k == EK::End) return true;
  if (hasEndNode(x->a) || hasEndNode(x->b) || hasEndNode(x->c)) return true;
  for (auto &y : x->args)
    if (hasEndNode(y)) return true;
  for (auto &r : x->rows)
    for (auto &y : r)
      if (hasEndNode(y)) return true;
  return false;
}

// obj.method(args): when `method` is the name of some class method the call form is chosen at run time.
bool FnGen::isMethodCallForm(const ExprP &e) const {
  if (e->k != EK::Index || e->brk != '(' || e->paren || !e->a || e->a->k != EK::Field || e->a->paren) return false;
  if (!G.methodNames.count(e->a->name)) return false;
  for (auto &a : e->args)
    if (hasEndNode(a)) return false;
  return true;
}

std::string FnGen::genMethodOrIndex(const ExprP &e) {
  ExprP fld = e->a;
  std::string base = gx(fld->a);
  std::string arr, cnt, ln;
  genArgsInto(e->args, "", arr, cnt, ln);
  std::string t = tmp();
  sc("if (oc_is_method_call(" + base + ", " + cstr(fld->name) + ")) {");
  sc(t + " = oc_obj_call1(" + base + ", " + cstr(fld->name) + ", " + cnt + ", " + arr + ");");
  sc("} else {");
  sc("OV *fv_ = oc_field(" + base + ", " + cstr(fld->name) + "); " + t + " = oc_index(fv_, " + cnt + ", " + arr +
     "); oc_unref(fv_);");
  sc("}");
  if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
  return t;
}

// name@Super(args): superclass constructor (inside a constructor, name = the object) or method call.
std::string FnGen::genSuperCall(const ExprP &e) {
  std::string arr, cnt, ln;
  std::string t = tmp();
  if (inCtor() && e->name == F->outs[0]) {
    if (isBuiltinClass(e->str)) {
      genArgsInto(e->args, "", arr, cnt, ln);
      sc(t + " = oc_ref(" + vars[e->name].lv + ");");
      if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
      return t;
    }
    auto it = G.classByFull.find(e->str);
    if (it == G.classByFull.end()) {
      G.findFn(e->str, fileId);
      it = G.classByFull.find(e->str);
    }
    if (it == G.classByFull.end()) fail(e, "superclass '" + e->str + "' not found");
    genArgsInto(e->args, "", arr, cnt, ln);
    sc("{ OV *sc_[1] = {" + vars[e->name].lv + "}; " + t + " = oc_call1c(" + it->second->ctorC + ", sc_, " +
       cstr(e->str) + ", " + cnt + ", " + arr + "); }");
    if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
    return t;
  }
  genArgsInto(e->args, "", arr, cnt, ln);
  sc(t + " = oc_super_call1(" + cstr(e->str) + ", " + cstr(e->name) + ", " + cnt + ", " + arr + ");");
  if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
  return t;
}

std::string FnGen::genIndexValue(const ExprP &e) {
  if (!sci && isMethodCallForm(e)) return genMethodOrIndex(e);
  // e->k == EK::Index
  ExprP base = e->a;
  if (base->k == EK::Id && !isVar(base->name) && !(sci && (e->brk == '{' || sciDyn(base->name)))) {
    const std::string &name = base->name;
    if (sci) {
      bool handled;
      std::string t = sciCall(name, e->args, e, handled);
      if (handled) return t;
      return callFn(resolveFn(name, e->line, e->col), name, e->args, e->line, e->col);
    }
    if (e->brk == '{') fail(e, "'" + name + "' undefined (brace indexing of a function)");
    if (kCompilerSpecial.count(name) && !G.findFn(name, fileId)) {
      bool handled;
      std::string t = specialValue(name, e->args, e, handled);
      if (handled) return t;
    }
    std::string fn = resolveFn(name, e->line, e->col);
    if (fn == "oc_bi_typeinfo" && e->args.size() == 1) {  // a literal [], '' or "" has a type of its own
      const ExprP &a = e->args[0];
      const char *null = a->k == EK::Matrix && a->rows.empty() ? "null_matrix"
                         : a->k == EK::Str && a->str.empty()   ? (a->dq ? "null_string" : "null_sq_string")
                                                               : nullptr;
      if (null) {
        std::string t = tmp();
        sc(t + " = oc_str(\"" + null + "\");");
        return t;
      }
    }
    return callFn(fn, name, e->args, e->line, e->col);
  }
  std::string b = gx(base);
  std::string arr, cnt, ln;
  endStack.push_back({b, 0, (int)e->args.size()});
  genArgsInto(e->args, b, arr, cnt, ln, !sci && e->brk == '(');
  endStack.pop_back();
  std::string t = tmp();
  if (e->brk == '(' && base->k == EK::Id)
    sc(t + " = oc_index_named(" + b + ", " + cnt + ", " + arr + ", " + cstr(base->name) + ");");
  else if (e->brk == '(') sc(t + " = oc_index(" + b + ", " + cnt + ", " + arr + ");");
  else sc(t + " = oc_brace(" + b + ", " + cnt + ", " + arr + ");");
  if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
  return t;
}

std::string FnGen::gx(const ExprP &e) {
  switch (e->k) {
    case EK::Num: {
      std::string init = e->imag ? "oc_complex(0.0, " + dbl(e->num) + ")" : "oc_scalar(" + dbl(e->num) + ")";
      std::string k = G.constant((e->imag ? "i:" : "n:") + dbl(e->num), init);
      std::string t = tmp();
      sc(t + " = oc_ref(" + k + ");");
      return t;
    }
    case EK::Str: {
      // a name in quotes may be a function passed by name: make sure library functions are compiled in
      if (sci && !e->str.empty() && e->str.size() < 64 &&
          e->str.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_%") == std::string::npos)
        G.findFn(e->str, fileId);
      std::string init = e->dq ? "oc_str_dq(" + cstr(e->str) + ", " + std::to_string(e->str.size()) + ")"
                               : "oc_strn(" + cstr(e->str) + ", " + std::to_string(e->str.size()) + ")";
      std::string k = G.constant((e->dq ? "d:" : "s:") + e->str, init);
      std::string t = tmp();
      sc(t + " = oc_ref(" + k + ");");
      return t;
    }
    case EK::Id: {
      if (isVar(e->name)) {
        std::string t = tmp();
        if (tb && e->line > 0)
          sc(t + " = oc_var_at(" + vars[e->name].lv + ", " + cstr(e->name) + ", " + std::to_string(e->line) + ", " +
             std::to_string(e->col) + ");");
        else
          sc(t + " = oc_var(" + vars[e->name].lv + ", " + cstr(e->name) + ");");
        return t;
      }
      if (sci) {
        std::string t = tmp();
        if (sciPredef(e->name) && e->name != "gcbo" && !G.sciVars.count(e->name) && !G.findFn(e->name, fileId))
          sc(t + " = oc_ref(" + G.constant("c:" + e->name, "sci_const(" + cstr(e->name) + ")") + ");");
        else if (sciDyn(e->name)) sc(t + " = sci_lookup(" + cstr(e->name) + ");");
        else sc(t + " = oc_fhandle(" + resolveFn(e->name, e->line, e->col) + ", " + cstr(e->name) + ");");
        return t;
      }
      if (kCompilerSpecial.count(e->name) && !G.findFn(e->name, fileId)) {
        bool handled;
        std::string t = specialValue(e->name, {}, e, handled);
        if (handled) return t;
      }
      std::string fn = resolveFn(e->name, e->line, e->col);
      return callFn(fn, e->name, {}, e->line, e->col);
    }
    case EK::Colon: {
      std::string t = tmp();
      sc(t + " = oc_magic_colon();");
      return t;
    }
    case EK::End: {
      if (sci && (endStack.empty() || endStack.back().base[0] == '@')) {  // `$` as a value
        std::string t = tmp();
        sc(t + " = sci_const(\"$\");");
        return t;
      }
      if (endStack.empty() || endStack.back().base[0] == '@')
        fail(e, "'end': nonconformant arguments (end used outside of an index expression)");
      EndCtx &c = endStack.back();
      std::string t = tmp();
      sc(t + " = oc_end(" + c.base + ", " + std::to_string(c.k) + ", " + std::to_string(c.n) + ");");
      return t;
    }
    case EK::Bin: {
      if (!sci && e->op == B_MUL && e->a->k == EK::Postfix && (e->a->op == U_CTRANSPOSE || e->a->op == U_TRANSPOSE)) {
        std::string a = gx(e->a->a), b = gx(e->b), t = tmp();
        sc(t + " = oc_tmul(" + (e->a->op == U_CTRANSPOSE ? "OC_OP_CTRANSPOSE" : "OC_OP_TRANSPOSE") + ", " + a + ", " + b + ");");
        return t;
      }
      std::string a = gx(e->a);
      std::string b = gx(e->b);
      std::string t = tmp();
      sc(t + " = oc_binary(" + std::to_string(e->op) + ", " + a + ", " + b + ");");
      return t;
    }
    case EK::Un: {
      if (e->op == U_PREINC || e->op == U_PREDEC) {
        // prefix ++x / --x: x = x +/- 1, value is the new value (plain Id only; the parser rejects other targets)
        ExprP one = std::make_shared<Expr>(*e);
        one->k = EK::Num;
        one->num = 1;
        one->str = "1";
        one->imag = false;
        ExprP b = std::make_shared<Expr>(*e);
        b->k = EK::Bin;
        b->op = e->op == U_PREINC ? B_ADD : B_SUB;
        b->a = e->a;
        b->b = one;
        std::string t = tmp();
        sc(t + " = " + gx(b) + "; " + t + " = " + t + " ? oc_ref(" + t + ") : NULL;");
        assignTo(e->a, t, false);
        return t;
      }
      std::string a = gx(e->a);
      std::string t = tmp();
      int op = e->op == U_NEG ? 0 : (e->op == U_NOT ? 1 : 2);
      sc(t + " = oc_unary(" + std::to_string(op) + ", " + a + ");");
      return t;
    }
    case EK::Postfix: {
      std::string a = gx(e->a);
      std::string t = tmp();
      sc(t + " = oc_unary(" + std::string(e->op == U_CTRANSPOSE ? "4" : "3") + ", " + a + ");");
      return t;
    }
    case EK::AndAnd:
    case EK::OrOr: {
      bool isAnd = e->k == EK::AndAnd;
      std::string t = tmp();
      std::string a = gx(e->a);
      std::string c = uniq("c");
      sc("int " + c + " = oc_istrue_sc(" + a + ", " + cstr(isAnd ? "&&" : "||") + ");");
      sc(std::string("if (") + (isAnd ? "" : "!") + c + ") {");
      std::string b = gx(e->b);
      sc(t + " = oc_logical(oc_istrue_sc(" + b + ", " + cstr(isAnd ? "&&" : "||") + "));");
      sc("} else {");
      sc(t + " = oc_logical(" + std::string(isAnd ? "0" : "1") + ");");
      sc("}");
      return t;
    }
    case EK::Range: {
      std::string a = gx(e->a);
      std::string b = e->b ? gx(e->b) : "NULL";
      std::string c = gx(e->c);
      std::string t = tmp();
      sc(t + " = oc_range(" + a + ", " + b + ", " + c + ");");
      return t;
    }
    case EK::Index: return genIndexValue(e);
    case EK::Field: {
      std::string b = gx(e->a);
      std::string t = tmp();
      sc(t + " = oc_field(" + b + ", " + cstr(e->name) + ");");
      return t;
    }
    case EK::DynField: {
      std::string b = gx(e->a);
      std::string n = gx(e->b);
      std::string s = strTmp();
      std::string t = tmp();
      sc(s + " = oc_to_cstr(" + n + ");");
      sc(t + " = oc_field(" + b + ", " + s + ");");
      return t;
    }
    case EK::Matrix:
    case EK::Cell: {
      bool cell = e->k == EK::Cell;
      std::string t = tmp();
      if (e->rows.empty()) {
        sc(t + (cell ? " = oc_cell_new(0, 0);" : " = oc_empty();"));
        return t;
      }
      std::vector<std::string> rowVals;
      for (auto &row : e->rows) {
        bool anyCs = false;
        for (auto &x : row)
          if (isCsList(x)) anyCs = true;
        std::string rv = tmp();
        if (!anyCs && !cell && row.size() == 1) {
          std::string v = gx(row[0]);
          sc(rv + " = " + (sci || row[0]->k == EK::Num ? v : "oc_plain_matrix(" + v + ")") + "; " + v + " = NULL;");
        } else if (!anyCs) {
          std::vector<std::string> ts;
          for (auto &x : row) ts.push_back(gx(x));
          std::string arr = uniq("a");
          std::string decl = "OV *" + arr + "[" + std::to_string(ts.size()) + "] = {";
          for (size_t i = 0; i < ts.size(); i++) decl += (i ? ", " : "") + ts[i];
          sc(decl + "};");
          if (cell) sc(rv + " = oc_cell_from_values(" + std::to_string(ts.size()) + ", " + arr + ", 1);");
          else sc(rv + " = oc_horzcat(" + std::to_string(ts.size()) + ", " + arr + ");");
        } else {
          std::string ln = uniq("l");
          sc("oc_list " + ln + " = {0, 0, NULL};");
          for (auto &x : row) {
            if (isCsList(x)) pushCs(x, ln);
            else {
              std::string v = gx(x);
              sc("oc_list_push(&" + ln + ", " + v + "); " + v + " = NULL;");
            }
          }
          if (cell) sc(rv + " = oc_cell_from_values(" + ln + ".n, " + ln + ".v, 1);");
          else sc(rv + " = oc_horzcat(" + ln + ".n, " + ln + ".v);");
          sc("oc_list_free(&" + ln + ");");
        }
        rowVals.push_back(rv);
      }
      if (rowVals.size() == 1) {
        sc(t + " = " + rowVals[0] + "; " + rowVals[0] + " = NULL;");
      } else {
        std::string arr = uniq("a");
        std::string decl = "OV *" + arr + "[" + std::to_string(rowVals.size()) + "] = {";
        for (size_t i = 0; i < rowVals.size(); i++) decl += (i ? ", " : "") + rowVals[i];
        sc(decl + "};");
        sc(t + " = oc_vertcat(" + std::to_string(rowVals.size()) + ", " + arr + ");");
      }
      return t;
    }
    case EK::Anon: return genAnon(e);
    case EK::SuperCall: return genSuperCall(e);
    case EK::AssignExpr: {
      if (sci) {  // f(name=value)
        std::string v = gx(e->b), t = tmp();
        sc(t + " = sci_named(" + cstr(e->a->name) + ", " + v + ");");
        return t;
      }
      if (e->a->k == EK::Matrix) {
        // ([a, b] = f (...)): the multiple assignment, then the first target's value
        auto st = std::make_shared<Stmt>(SK::MultiAssign);
        st->line = e->line;
        st->col = e->col;
        st->lhs = e->a->rows[0];
        st->e = e->b;
        genMultiAssign(st);
        return gx(e->a->rows[0][0]);
      }
      // (x = value): assign, then use the value
      std::string v = gx(e->b), t = tmp();
      if (e->a->k == EK::Id) {
        const std::string &lv = vars[e->a->name].lv;
        sc("oc_set(&" + lv + ", oc_ref(" + v + ")); " + t + " = " + v + "; " + v + " = NULL;");
      } else {
        sc(t + " = oc_ref(" + v + ");");
        assignTo(e->a, v, false);
      }
      return t;
    }
    case EK::FHandle: {
      std::string t = tmp();
      std::string fn = resolveFn(e->name, e->line, e->col);
      if (fn.empty()) {
        sc("{ oc_fn f_ = oc_lookup_fn(" + cstr(e->name) + "); if (!f_) oc_error(\"@" + e->name +
           ": function not found\"); " + t + " = oc_fhandle(f_, " + cstr(e->name) + "); }");
      } else if (capsArg(fn) != "NULL") {
        sc(t + " = oc_nest_handle(" + fn + ", " + cstr(e->name) + ", " + std::to_string(nestCapsOf[fn].second) + ", " +
           capsArg(fn) + ");");
      } else {
        sc(t + " = oc_fhandle(" + fn + ", " + cstr(e->name) + ");");
      }
      return t;
    }
  }
  fail(e, "internal error: unknown expression");
}

// Free variables of an anonymous function body.
static void freeNames(const ExprP &e, const std::set<std::string> &bound, std::vector<std::string> &out) {
  if (!e) return;
  if (e->k == EK::Id) {
    if (!bound.count(e->name) && std::find(out.begin(), out.end(), e->name) == out.end()) out.push_back(e->name);
    return;
  }
  if (e->k == EK::Anon) {
    std::set<std::string> b2 = bound;
    for (auto &p : e->params) b2.insert(p);
    freeNames(e->a, b2, out);
    return;
  }
  freeNames(e->a, bound, out);
  freeNames(e->b, bound, out);
  freeNames(e->c, bound, out);
  for (auto &x : e->args) freeNames(x, bound, out);
  for (auto &r : e->rows)
    for (auto &x : r) freeNames(x, bound, out);
}

// ---------------------------------------------------------------- statements
std::string FnGen::condition(const ExprP &e) {
  // Returns name of an int holding the truth value. Emits a scope.
  std::string c = uniq("c");
  line("int " + c + ";");
  beginScope();
  sc(c + " = " + condValue(e) + ";");
  endScope();
  return c;
}

// Conditions: || and && short-circuit. Octave >= 7 does NOT short-circuit | and &
// inside if/while conditions (unlike Matlab), so they are evaluated elementwise.
std::string FnGen::condValue(const ExprP &e) {
  if (e->k == EK::AndAnd || e->k == EK::OrOr) {
    bool isOr = e->k == EK::OrOr;
    std::string r = uniq("c");
    std::string a = gx(e->a);
    sc("int " + r + " = oc_istrue_sc(" + a + ", " + cstr(isOr ? "||" : "&&") + ");");
    sc(std::string("if (") + (isOr ? "!" : "") + r + ") {");
    std::string b = gx(e->b);
    sc(r + " = oc_istrue_sc(" + b + ", " + cstr(isOr ? "||" : "&&") + ");");
    sc("}");
    return r;
  }
  std::string t = gx(e);
  return "oc_istrue(" + t + ")";
}

void FnGen::emitCleanupsForJump(bool toLoop) {
  for (int i = (int)cstack.size() - 1; i >= 0; i--) {
    CleanupEntry &c = cstack[i];
    if (c.kind == CleanupEntry::Loop) {
      if (toLoop) return;
      continue;
    }
    if (c.kind == CleanupEntry::Try) line("oc_try_pop();");
    else if (c.kind == CleanupEntry::Unwind) {
      line("oc_try_pop();");
      // run cleanup block inline (without this entry to avoid recursion)
      std::vector<CleanupEntry> save(cstack.begin() + i, cstack.end());
      cstack.erase(cstack.begin() + i, cstack.end());
      line("{");
      ind++;
      genBlock(*c.cleanup);
      ind--;
      line("}");
      cstack.insert(cstack.end(), save.begin(), save.end());
    } else if (c.kind == CleanupEntry::IterVal) {
      line("oc_unref(" + c.data + "); " + c.data + " = NULL;");
    }
  }
}

void FnGen::genBlock(const Block &b) {
  for (auto &s : b) genStmt(s);
}

void FnGen::assignTo(const ExprP &lhs, const std::string &val, bool print) {
  // val: temp holding the value (ownership stays with the temp)
  std::string root = rootName(lhs);
  if (sci && root[0] == '%' && sciPredef(root)) sc("oc_error(\"Redefining permanent variable.\\n\");");
  VarInfo &v = vars[root];
  if (lhs->k == EK::Id) {
    sc("oc_set(&" + v.lv + ", oc_ref(" + val + "));");
  } else {
    if (sci) sc("sci_fetch(&" + v.lv + ", " + cstr(root) + ");");  // a variable of a caller is copied first
    // flatten chain
    std::vector<ExprP> chain;
    for (ExprP r = lhs; r->k != EK::Id; r = r->a) chain.push_back(r);
    std::reverse(chain.begin(), chain.end());
    std::string subs = uniq("sub");
    std::vector<std::string> lists, peeks;
    sc("oc_sub " + subs + "[" + std::to_string(chain.size()) + "];");
    for (size_t k = 0; k < chain.size(); k++) {
      ExprP c = chain[k];
      std::string sk = subs + "[" + std::to_string(k) + "]";
      if (c->k == EK::Field) {
        sc(sk + ".kind = OC_SUB_FIELD; " + sk + ".n = 0; " + sk + ".idx = NULL; " + sk + ".name = " + cstr(c->name) +
           ";");
      } else if (c->k == EK::DynField) {
        std::string n = gx(c->b);
        std::string s = strTmp();
        sc(s + " = oc_to_cstr(" + n + ");");
        sc(sk + ".kind = OC_SUB_FIELD; " + sk + ".n = 0; " + sk + ".idx = NULL; " + sk + ".name = " + s + ";");
      } else {
        bool usesEnd = false;
        std::function<bool(const ExprP &)> hasEnd = [&](const ExprP &x) -> bool {
          if (!x) return false;
          if (x->k == EK::End) return true;
          if (x->k == EK::Index) {
            // indexing a variable opens its own `end` context; a function call does not
            bool ownCtx = !(x->a->k == EK::Id && !isVar(x->a->name) && !sciDyn(x->a->name));
            if (ownCtx) return hasEnd(x->a);
            for (auto &y : x->args)
              if (hasEnd(y)) return true;
            return false;
          }
          if (hasEnd(x->a) || hasEnd(x->b) || hasEnd(x->c)) return true;
          for (auto &r : x->rows)
            for (auto &y : r)
              if (hasEnd(y)) return true;
          return false;
        };
        for (auto &a : c->args)
          if (hasEnd(a)) usesEnd = true;
        std::string base = "NULL";
        if (usesEnd) {
          base = tmp();
          peeks.push_back(base);
          sc(base + " = oc_peek(" + v.lv + ", " + std::to_string(k) + ", " + subs + ");");
        }
        std::string arr, cnt, ln;
        endStack.push_back({base == "NULL" ? "@noend" : base, 0, (int)c->args.size()});
        genArgsInto(c->args, base, arr, cnt, ln);
        endStack.pop_back();
        sc(sk + ".kind = " + std::string(c->brk == '(' ? "OC_SUB_PAREN" : "OC_SUB_BRACE") + "; " + sk + ".n = " + cnt +
           "; " + sk + ".idx = " + arr + "; " + sk + ".name = NULL;");
        if (!ln.empty()) lists.push_back(ln);  // must stay alive until oc_assign
      }
    }
    for (auto &b : peeks) sc("oc_unref(" + b + "); " + b + " = NULL;");  // or the assignment would copy the array
    sc("oc_assign(&" + v.lv + ", " + std::to_string(chain.size()) + ", " + subs + ", " + val + ");");
    for (auto &ln : lists) sc("oc_list_free(&" + ln + ");");
  }
  if (print) display(v.lv, root);
}

// x = [x, a, ...] and x = [x; a; ...] add to x in place when nothing else refers to it
bool FnGen::genAppend(const std::string &root, const ExprP &rhs) {
  if (rhs->k != EK::Matrix || rhs->rows.empty() || rhs->rows[0].empty()) return false;
  const ExprP &x = rhs->rows[0][0];
  if (x->k != EK::Id || x->name != root || !isVar(root)) return false;
  bool vert = rhs->rows.size() > 1;
  std::vector<ExprP> parts;
  for (auto &row : rhs->rows) {
    if (vert && row.size() != 1) return false;
    for (auto &e : row) {
      if (isCsList(e)) return false;
      parts.push_back(e);
    }
  }
  if (parts.size() < 2) return false;
  std::vector<std::string> ts;
  for (auto &e : parts) ts.push_back(gx(e));
  dropTemps(ts);
  std::string arr = uniq("a"), decl = "OV *" + arr + "[" + std::to_string(ts.size()) + "] = {";
  for (size_t i = 0; i < ts.size(); i++) decl += (i ? ", " : "") + ts[i];
  sc(decl + "};");
  for (auto &t : ts) sc(t + " = NULL;");
  sc("oc_append(&" + vars[root].lv + ", " + std::to_string(ts.size()) + ", " + arr + ", " + (vert ? "1" : "0") + ");");
  return true;
}

void FnGen::genAssign(const StmtP &s) {
  ExprP lhs = s->lhs[0];
  ExprP rhs = s->e;
  if (s->aop >= 0) {
    auto b = std::make_shared<Expr>(EK::Bin);
    b->op = s->aop;
    b->a = lhs;
    b->b = rhs;
    b->line = s->line;
    b->col = s->col;
    rhs = b;
  }
  beginScope();
  std::string root = rootName(lhs);
  if (lhs->k == EK::Id && !sci && genAppend(root, rhs)) {
    if (s->print) display(vars[root].lv, root);
  } else if (lhs->k == EK::Id) {
    std::string t = gx(rhs);
    if (sci && root[0] == '%' && sciPredef(root)) sc("oc_error(\"Redefining permanent variable.\\n\");");
    sc("oc_set(&" + vars[root].lv + ", " + t + "); " + t + " = NULL;");
    if (s->print) display(vars[root].lv, root);
  } else {
    std::string t;
    bool blank = (rhs->k == EK::Matrix && rhs->rows.empty()) || (rhs->k == EK::Str && rhs->str.empty());
    if (!sci && blank && lhs->k == EK::Index && lhs->brk == '(') {
      t = tmp();
      sc(t + " = oc_null(" + (rhs->k == EK::Str ? "OC_CHAR" : "OC_DOUBLE") + ");" + (rhs->k == EK::Str && rhs->dq ? " " + t + "->dq = 1;" : ""));
    } else
      t = gx(rhs);
    dropTemps({t});
    assignTo(lhs, t, s->print);
  }
  endScope();
}

void FnGen::genMultiAssign(const StmtP &s) {
  int n = (int)s->lhs.size();
  beginScope();
  std::string o = uniq("o");
  // targets such as varargout{1:n} or c{:} receive as many outputs as the index selects
  std::vector<int> dynIdx;
  std::vector<std::string> dynVal(n), dynCnt(n);
  std::vector<char> dynField(n, 0);  // [s.f] / [s.(name)]: one output per element of the struct array s
  for (int i = 0; i < n && !sci; i++) {
    const ExprP &l = s->lhs[i];
    if (l && l->k == EK::Index && l->brk == '{' && !l->paren && l->args.size() == 1 && l->a->k == EK::Id &&
        (l->args[0]->k == EK::Range || l->args[0]->k == EK::Colon))
      dynIdx.push_back(i);
    else if (l && (l->k == EK::Field || l->k == EK::DynField) && !l->paren && l->a && l->a->k == EK::Id &&
             isVar(l->a->name)) {
      dynIdx.push_back(i);
      dynField[i] = 1;
    }
  }
  std::string ns = std::to_string(n);
  if (dynIdx.empty()) {
    sc("OV *" + o + "[" + std::to_string(n) + "] = {0};");
  } else {
    std::string nt = uniq("nt");
    sc("int " + nt + " = " + std::to_string(n - (int)dynIdx.size()) + ";");
    for (int i : dynIdx) {
      const ExprP &l = s->lhs[i];
      if (dynField[i]) {
        const std::string &bv = vars[l->a->name].lv;
        dynVal[i] = l->k == EK::DynField ? gx(l->b) : "";
        dynCnt[i] = uniq("cn");
        sc("int " + dynCnt[i] + " = (" + bv + " && (" + bv + "->cls == OC_STRUCT || " + bv + "->cls == OC_OBJECT) && oc_numel(" +
           bv + ") > 1) ? (int)oc_numel(" + bv + ") : 1; " + nt + " += " + dynCnt[i] + ";");
        continue;
      }
      std::string bt = tmp();
      sc(bt + " = " + vars[l->a->name].lv + " ? oc_ref(" + vars[l->a->name].lv + ") : oc_empty();");
      endStack.push_back({bt, 0, 1});
      dynVal[i] = gx(l->args[0]);
      endStack.pop_back();
      dynCnt[i] = uniq("cn");
      sc("int " + dynCnt[i] + " = (int)oc_cs_count(" + dynVal[i] + ", " + bt + "); " + nt + " += " + dynCnt[i] + ";");
    }
    sc("OV **" + o + " = (OV **)oc_calloc((size_t)" + nt + " + 1, sizeof(OV *));");
    ns = nt;
  }
  ExprP r = s->e;
  auto callNamed = [&](const std::string &name, const std::vector<ExprP> &args, const ExprP &at) {
    std::string fn = resolveFn(name, at->line, at->col);
    std::string arr, cnt, ln;
    genArgsInto(args, "", arr, cnt, ln);
    if (fn.empty()) {
      sc("{ oc_fn f_ = oc_lookup_fn(" + cstr(name) + "); if (!f_) " + undef(name, at->line, at->col) + "; oc_calln(f_, " +
         cstr(name) + ", " + cnt + ", " + arr + ", " + ns + ", " + o + "); }");
    } else if (capsArg(fn) != "NULL") {
      sc("oc_callnc(" + fn + ", " + capsArg(fn) + ", " + cstr(name) + ", " + cnt + ", " + arr + ", " + ns + ", " + o +
         ");");
    } else {
      sc("oc_calln(" + fn + ", " + cstr(name) + ", " + cnt + ", " + arr + ", " + ns + ", " + o + ");");
    }
    if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
  };
  if (!sci && isMethodCallForm(r)) {
    ExprP fld = r->a;
    std::string base = gx(fld->a);
    std::string arr, cnt, ln;
    genArgsInto(r->args, "", arr, cnt, ln);
    sc("if (oc_is_method_call(" + base + ", " + cstr(fld->name) + ")) oc_obj_calln(" + base + ", " + cstr(fld->name) + ", " +
       cnt + ", " + arr + ", " + ns + ", " + o + "); else { OV *fv_ = oc_field(" + base + ", " + cstr(fld->name) + "); " + o +
       "[0] = oc_index(fv_, " + cnt + ", " + arr + "); oc_unref(fv_); }");
    if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
  } else if (r->k == EK::SuperCall && !(inCtor() && r->name == F->outs[0])) {
    std::string arr, cnt, ln;
    genArgsInto(r->args, "", arr, cnt, ln);
    sc("oc_super_calln(" + cstr(r->str) + ", " + cstr(r->name) + ", " + cnt + ", " + arr + ", " + ns + ", " + o + ");");
    if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
  } else if (r->k == EK::Id && !isVar(r->name) && !sci) {
    callNamed(r->name, {}, r);
  } else if (sci && n == 1 && isCallTo(r, "execstr")) {
    std::string t = gx(r);
    sc(o + "[0] = " + t + "; " + t + " = NULL;");
  } else if (r->k == EK::Index && r->brk == '(' && r->a->k == EK::Id && !isVar(r->a->name) && !sciDyn(r->a->name)) {
    callNamed(r->a->name, r->args, r);
  } else if (r->k == EK::Index && r->brk == '(' && !r->paren) {
    std::string b = gx(r->a);
    std::string arr, cnt, ln;
    endStack.push_back({b, 0, (int)r->args.size()});
    genArgsInto(r->args, b, arr, cnt, ln, !sci);
    endStack.pop_back();
    sc("if (" + b + "->cls == OC_FUNC) { oc_index_args(" + b + ", " + cnt + ", " + arr + "); oc_call(" + b + ", " + cnt + ", " + arr + ", " + ns + ", " + o +
       "); } else { " + (sci ? "sci_index_multi(" + b + ", " + cnt + ", " + arr + ", " + ns + ", " + o + "); }"
                         : o + "[0] = oc_index(" + b + ", " + cnt + ", " + arr + "); }"));
    if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
  } else if (isCsList(r)) {
    std::string ln = uniq("l");
    sc("oc_list " + ln + " = {0, 0, NULL};");
    pushCs(r, ln);
    sc("if (" + ln + ".n < " + ns + ") oc_error(\"some elements undefined in index list\");");
    sc("{ int q_; for (q_ = 0; q_ < " + ns + "; q_++) " + o + "[q_] = oc_ref(" + ln + ".v[q_]); }");
    sc("oc_list_free(&" + ln + ");");
  } else {
    if (n > 1 && sci) sc("oc_error(\"Wrong number of output arguments.\");");
    else if (n > 1) failS(s, "invalid number of output arguments for this expression");
    std::string t = gx(r);
    sc(o + "[0] = " + t + "; " + t + " = NULL;");
  }
  std::string posBase;  // symbolic offset into o[] accumulated over dynamic targets
  int k0 = 0;
  for (int i = 0; i < n; i++) {
    if (dynField[i]) {
      const ExprP &l = s->lhs[i];
      const std::string lv = vars[l->a->name].lv;
      std::string at = "(" + (posBase.empty() ? std::string("0") : posBase) + " + " + std::to_string(k0) + ")";
      std::string nm = l->k == EK::DynField ? "fn_" : cstr(l->name);
      sc("{ int q_; " + std::string(l->k == EK::DynField ? "char *fn_ = oc_to_cstr(" + dynVal[i] + "); " : "") +
         "for (q_ = 0; q_ < " + dynCnt[i] + "; q_++) { OV *v_ = " + o + "[" + at + " + q_]; oc_sub sb_[2]; OV *ix_; " +
         "if (!v_) oc_error(\"element number %d undefined in return list\", " + at + " + q_ + 1); ix_ = oc_scalar(q_ + 1); " +
         "sb_[0].kind = OC_SUB_PAREN; sb_[0].n = 1; sb_[0].idx = &ix_; sb_[0].name = NULL; " +
         "sb_[1].kind = OC_SUB_FIELD; sb_[1].n = 0; sb_[1].idx = NULL; sb_[1].name = " + nm + "; " +
         "oc_assign(&" + lv + ", 2, sb_, v_); oc_unref(ix_); oc_unref(v_); " + o + "[" + at + " + q_] = NULL; }" +
         std::string(l->k == EK::DynField ? " free(fn_);" : "") + " }");
      posBase += (posBase.empty() ? "" : " + ") + dynCnt[i];
      if (s->print) display(lv, l->a->name);
      continue;
    }
    if (!dynVal[i].empty()) {
      const std::string lv = vars[s->lhs[i]->a->name].lv;
      std::string at = "(" + (posBase.empty() ? std::string("0") : posBase) + " + " + std::to_string(k0) + ")";
      sc("{ int q_; for (q_ = 0; q_ < " + dynCnt[i] + "; q_++) { OV *v_ = " + o + "[" + at + " + q_]; if (!v_) oc_error(\"element number %d undefined in return list\", " + at + " + q_ + 1); oc_cs_assign(&" + lv + ", " + dynVal[i] + ", q_, v_); oc_unref(v_); " + o + "[" + at + " + q_] = NULL; } }");
      posBase += (posBase.empty() ? "" : " + ") + dynCnt[i];
      if (s->print) display(lv, s->lhs[i]->a->name);
      continue;
    }
    std::string oi = o + "[" + (posBase.empty() ? std::to_string(k0) : "(" + posBase + " + " + std::to_string(k0) + ")") + "]";
    k0++;
    if (!s->lhs[i]) {
      sc("oc_unref(" + oi + ");");
      continue;
    }
    if (sci) sc("if (!" + oi + ") oc_error(\"Wrong number of output arguments.\");");
    else sc("if (!" + oi + ") oc_error(\"element number " + std::to_string(i + 1) + " undefined in return list\");");
    std::string root = rootName(s->lhs[i]);
    if (s->lhs[i]->k == EK::Id) {
      sc("oc_set(&" + vars[root].lv + ", " + oi + "); " + oi + " = NULL;");
      if (s->print) display(vars[root].lv, root);
    } else {
      std::string t = tmp();
      sc(t + " = " + oi + "; " + oi + " = NULL;");
      assignTo(s->lhs[i], t, s->print);
    }
  }
  if (!dynIdx.empty()) sc("free(" + o + ");");
  endScope();
}

bool FnGen::specialCall(const StmtP &s, const ExprP &call, const std::string &name, const std::vector<ExprP> &args) {
  (void)call;
  if (name == "clear" || name == "clearvars") {
    std::vector<std::string> names;
    bool all = args.empty();
    for (auto &a : args) {
      if (a->k != EK::Str) failS(s, "clear: only literal variable names are supported");
      if (a->str == "all" || a->str == "-all" || a->str == "-a" || a->str == "variables" || a->str == "-v")
        all = true;
      else if (a->str == "functions" || a->str == "-f" || a->str == "global" || a->str == "-g") {
      } else names.push_back(a->str);
    }
    for (auto &kv : vars) {
      bool hit = all;
      for (auto &pat : names) {
        if (pat.find_first_of("*?") != std::string::npos) {
          if (globMatch(pat, kv.first)) hit = true;
        } else if (pat == kv.first) hit = true;
      }
      if (hit && !kv.second.global && !kv.second.persistent) line("oc_set(&" + kv.second.lv + ", NULL);");
    }
    return true;
  }
  if (name == "save") {
    // save needs the caller's variables: pass every defined variable by name
    beginScope();
    std::string arr, cnt, ln;
    genArgsInto(args, "", arr, cnt, ln);
    std::string nm = uniq("sn"), vl = uniq("sv"), nn = uniq("sk");
    std::string cap = std::to_string(vars.size() + 1);
    sc("OV *" + nm + "[" + cap + "]; OV *" + vl + "[" + cap + "]; int " + nn + " = 0;");
    for (auto &kv : vars)
      sc("if (" + kv.second.lv + ") { " + nm + "[" + nn + "] = oc_str(" + cstr(kv.first) + "); " + vl + "[" + nn + "] = " +
         kv.second.lv + "; " + nn + "++; }");
    sc("oc_save_hook(" + cnt + ", " + arr + ", " + nn + ", " + nm + ", " + vl + ");");
    sc("{ int i_; for (i_ = 0; i_ < " + nn + "; i_++) oc_unref(" + nm + "[i_]); }");
    if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
    endScope();
    return true;
  }
  if (name == "load") {
    // load FILE [vars]: the variables stored in the file are assigned to the same-named
    // variables of this function
    beginScope();
    std::string arr, cnt, ln;
    genArgsInto(args, "", arr, cnt, ln);
    std::string t = tmp();
    sc("{ OV *o_[1] = {0}; oc_bi_load(NULL, " + cnt + ", " + arr + ", 0, o_); " + t + " = o_[0]; }");
    for (auto &kv : vars)
      if (kv.first != "ans")
        sc("{ OV *f_ = oc_load_field(" + t + ", " + cstr(kv.first) + "); if (f_) oc_set(&" + kv.second.lv + ", f_); }");
    if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
    endScope();
    return true;
  }  if (name == "narginchk" || name == "nargoutchk") {
    if (args.size() != 2) failS(s, name + ": requires two arguments");
    beginScope();
    std::string lo = gx(args[0]), hi = gx(args[1]);
    std::string who = name == "narginchk" ? "nin" : "nout";
    sc("if (" + who + " < oc_to_double(" + lo + ", \"" + name + "\")) oc_error(\"" + name + ": not enough " +
       (name == "narginchk" ? "input" : "output") + " arguments\");");
    sc("if (" + who + " > oc_to_double(" + hi + ", \"" + name + "\")) oc_error(\"" + name + ": too many " +
       (name == "narginchk" ? "input" : "output") + " arguments\");");
    endScope();
    return true;
  }
  if (name == "keyboard" || name == "who" || name == "whos") return true;
  if (name == "import") return true;  // compile-time: see scanImports
  if (name == "evalc") {
    // statement form: run the code with its output captured and discarded
    beginScope();
    bool handled;
    specialValue(name, args, call, handled);
    endScope();
    return true;
  }
  if (name == "eval") {
    if (args.empty() || args[0]->k != EK::Str)
      failS(s, "eval: only a literal string argument can be compiled ahead of time");
    SourceFile sf;
    try {
      sf = parseFile(F ? F->file : "<eval>", args[0]->str + "\n", -1);
    } catch (CompileError &ce) {
      if (args.size() >= 2 && args[1]->k == EK::Str) {
        sf = parseFile(F ? F->file : "<eval>", args[1]->str + "\n", -1);
      } else {
        throw;
      }
    }
    if (!sf.script) failS(s, "eval: function definitions inside eval are not supported");
    if (args.size() >= 2 && args[1]->k == EK::Str) {
      // eval(try, catch)
      SourceFile cf = parseFile(F ? F->file : "<eval>", args[1]->str + "\n", -1);
      auto t = std::make_shared<Stmt>(SK::Try);
      t->line = s->line;
      t->body = sf.script->body;
      if (cf.script) t->catchb = cf.script->body;
      genStmt(t);
    } else {
      genBlock(sf.script->body);
    }
    return true;
  }
  return false;
}

void FnGen::genExprStmt(const StmtP &s) {
  ExprP e = s->e;
  // statement-level calls: nargout = 0, result goes to ans
  std::string fnName;
  std::vector<ExprP> args;
  bool isCall = false;
  if (sci && e->k == EK::Id && !e->paren) {
    std::string ans = vars["ans"].lv, pr = s->print ? "1" : "0";
    if (isVar(e->name)) {
      const std::string &lv = vars[e->name].lv;
      line("if (" + lv + ") {" + (s->print ? " oc_display(" + lv + ", " + cstr(e->name) + ");" : "") + " } else sci_stmt_id(" +
           cstr(e->name) + ", &" + ans + ", " + pr + ");");
    } else {
      if (!sciPredef(e->name)) sciDyn(e->name);  // compiles the function in, or warns
      line("sci_stmt_id(" + cstr(e->name) + ", &" + ans + ", " + pr + ");");
    }
    return;
  }
  if (e->k == EK::Id && !isVar(e->name) && !e->paren) {
    fnName = e->name;
    isCall = true;
  } else if (e->k == EK::Index && e->brk == '(' && !e->paren && e->a->k == EK::Id && !isVar(e->a->name) &&
             !sciDyn(e->a->name)) {
    fnName = e->a->name;
    args = e->args;
    isCall = true;
  }
  if (isCall) {
    if (sci && (fnName == "execstr" || fnName == "integrate" || fnName == "part")) {
      beginScope();
      bool handled;
      std::string t = sciCall(fnName, args, e, handled);
      if (handled && fnName != "execstr")
        sc("sci_store_ans(&" + vars["ans"].lv + ", " + t + ", " + (s->print ? "1" : "0") + "); " + t + " = NULL;");
      endScope();
      if (handled) return;
    }
    if (!sci && kCompilerSpecial.count(fnName) && !G.findFn(fnName, fileId)) {
      if (specialCall(s, e, fnName, args)) return;
    }
    beginScope();
    std::string fn = resolveFn(fnName, e->line, e->col);
    std::string arr, cnt, ln;
    genArgsInto(args, "", arr, cnt, ln);
    std::string o = uniq("o");
    sc("OV *" + o + "[1] = {0};");
    if (fn.empty()) {
      sc("{ oc_fn f_ = oc_lookup_fn(" + cstr(fnName) + "); if (!f_) " + undef(fnName, e->line, e->col) + "; f_(NULL, " +
         cnt + ", " + arr + ", 0, " + o + "); }");
    } else {
      sc(fn + "(" + capsArg(fn) + ", " + cnt + ", " + arr + ", 0, " + o + ");");
    }
    if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
    std::string ans = vars["ans"].lv;
    if (sci) sc("sci_store_ans(&" + ans + ", " + o + "[0], " + (s->print ? "1" : "0") + ");");
    else sc("if (" + o + "[0]) { oc_set(&" + ans + ", " + o + "[0]);" + (s->print ? " oc_display(" + ans + ", \"ans\");" : "") +
       " }");
    endScope();
    return;
  }
  beginScope();
  if (e->k == EK::Id && isVar(e->name)) {
    std::string t = gx(e);
    if (s->print) display(t, e->name);
    endScope();
    return;
  }
  std::string ans = vars["ans"].lv;
  if (e->k == EK::SuperCall && inCtor() && e->name == F->outs[0]) {
    // obj@Super(args);  initializes the superclass part of the object under construction
    std::string t = gx(e);
    sc("oc_set(&" + vars[e->name].lv + ", " + t + "); " + t + " = NULL;");
    endScope();
    return;
  }
  if (!sci && isMethodCallForm(e)) {
    ExprP fld = e->a;
    std::string base = gx(fld->a);
    std::string arr, cnt, ln;
    genArgsInto(e->args, "", arr, cnt, ln);
    std::string t = tmp();
    sc("if (oc_is_method_call(" + base + ", " + cstr(fld->name) + ")) { OV *o_[1] = {0}; oc_obj_call(" + base + ", " +
       cstr(fld->name) + ", " + cnt + ", " + arr + ", 0, o_); " + t + " = o_[0]; } else { OV *fv_ = oc_field(" + base +
       ", " + cstr(fld->name) + "); " + t + " = oc_index(fv_, " + cnt + ", " + arr + "); oc_unref(fv_); }");
    if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
    sc("if (" + t + ") { oc_set(&" + ans + ", oc_ref(" + t + "));" + (s->print ? " oc_display(" + ans + ", \"ans\");" : "") +
       " }");
    endScope();
    return;
  }
  if (e->k == EK::Index && e->brk == '(' && !e->paren) {
    // x(...) where x may hold a function handle: call with nargout = 0
    std::string b = gx(e->a);
    std::string arr, cnt, ln;
    endStack.push_back({b, 0, (int)e->args.size()});
    genArgsInto(e->args, b, arr, cnt, ln, !sci);
    endStack.pop_back();
    std::string t = tmp();
    sc("if (" + b + "->cls == OC_FUNC) { OV *o_[1] = {0}; oc_index_args(" + b + ", " + cnt + ", " + arr + "); oc_call(" + b + ", " + cnt + ", " + arr + ", 0, o_); " + t +
       " = o_[0]; } else " + t +
       (e->a->k == EK::Id ? " = oc_index_named(" + b + ", " + cnt + ", " + arr + ", " + cstr(e->a->name) + ");"
                          : " = oc_index(" + b + ", " + cnt + ", " + arr + ");"));
    if (!ln.empty()) sc("oc_list_free(&" + ln + ");");
    if (sci) sc("sci_store_ans(&" + ans + ", " + t + ", " + (s->print ? "1" : "0") + "); " + t + " = NULL;");
    else sc("if (" + t + ") { oc_set(&" + ans + ", oc_ref(" + t + "));" + (s->print ? " oc_display(" + ans + ", \"ans\");" : "") +
       " }");
    endScope();
    return;
  }
  if (!sci && isCsList(e)) {
    std::string ln = uniq("l");
    sc("oc_list " + ln + " = {0, 0, NULL};");
    pushCs(e, ln);
    sc("{ int q_; for (q_ = 0; q_ < " + ln + ".n; q_++) { oc_set(&" + ans + ", oc_ref(" + ln + ".v[q_]));" +
       (s->print ? " oc_display(" + ans + ", \"ans\");" : "") + " } }");
    sc("oc_list_free(&" + ln + ");");
    endScope();
    return;
  }
  std::string t = gx(e);
  if (sci) {
    sc("sci_store_ans(&" + ans + ", " + t + ", " + (s->print ? "1" : "0") + "); " + t + " = NULL;");
    endScope();
    return;
  }
  sc("oc_set(&" + ans + ", " + t + "); " + t + " = NULL;");
  if (s->print) display(ans, "ans");
  endScope();
}

// Leftmost source position of an expression (Octave reports a condition's or anonymous body's
// position as that of its first token, looking through parentheses and binary operators).
static void exprStart(const ExprP &e, int &l, int &c) {
  const Expr *x = e.get();
  while (x && x->a && (x->k == EK::Bin || x->k == EK::AndAnd || x->k == EK::OrOr || x->k == EK::Range ||
                       x->k == EK::Postfix || x->k == EK::Index || x->k == EK::Field || x->k == EK::DynField))
    x = x->a.get();
  l = x ? x->line : 0;
  c = x ? x->col : 0;
}

// The name Octave's traceback shows for a function: the file's main function and classdef methods by
// name, subfunctions and nested functions as file>name, a script by its file name. octc's embedded
// library functions get no frame (in Octave most of them are builtins, which have none).
static std::string tbName(const Function &f) {
  if (f.scilab) return f.isScript ? "@" + f.file : sciShown(f.name) + " ( " + f.file + " )";
  if (f.file.rfind("<octc stdlib>", 0) == 0) return "";
  std::string stem = fs::path(f.file).stem().string();
  if (f.isScript) return stem;
  if (!f.ownerClass.empty()) return f.name;
  if (f.parent || f.name != stem) return stem + ">" + f.name;
  return f.name;
}
static std::string tbAnonName(const Function *f) {
  if (!f || f->isScript) return "@<anonymous>";
  return f->name + ">@<anonymous>";
}
void FnGen::tbAt(int l, int c) {
  if (tb && l > 0) line("TB_.line = " + std::to_string(l) + "; TB_.col = " + std::to_string(c) + ";");
}
// raising "undefined" for `name` (traced code names the identifier's position, as Octave does)
std::string FnGen::undef(const std::string &name, int l, int c) {
  if (tb && l > 0) return "oc_undefined_at(" + cstr(name) + ", " + std::to_string(l) + ", " + std::to_string(c) + ")";
  return "oc_undefined(" + cstr(name) + ")";
}
void FnGen::tbAtExpr(const ExprP &e) {
  int l, c;
  if (!tb || !e) return;
  exprStart(e, l, c);
  tbAt(l, c);
}

void FnGen::genStmt(const StmtP &s) {
  if (G.opt.lineDirectives && F) line("#line " + std::to_string(s->line) + " " + cstr(F->file));
  if (tb) switch (s->k) {  // the position Octave's traceback names for this statement
      case SK::Expr:
      case SK::Assign:
      case SK::For:
      case SK::Switch:
      case SK::Global:
      case SK::Persistent: tbAt(s->line, s->col); break;
      case SK::MultiAssign: {
        ExprP first;
        for (auto &t : s->lhs)
          if (t) { first = t; break; }
        if (first) tbAtExpr(first);
        else tbAt(s->line, s->col);
        break;
      }
      default: break;
    }
  switch (s->k) {
    case SK::NoOp: return;
    case SK::Expr: genExprStmt(s); return;
    case SK::Assign: genAssign(s); return;
    case SK::MultiAssign: genMultiAssign(s); return;
    case SK::If: {
      int opened = 0;
      for (size_t i = 0; i < s->clauses.size(); i++) {
        tbAtExpr(s->clauses[i].first);
        std::string c = condition(s->clauses[i].first);
        line("if (" + c + ") {");
        ind++;
        genBlock(s->clauses[i].second);
        ind--;
        line("} else {");
        ind++;
        opened++;
      }
      if (s->hasElse) genBlock(s->elseb);
      for (int i = 0; i < opened; i++) {
        ind--;
        line("}");
      }
      return;
    }
    case SK::While: {
      line("for (;;) {");
      ind++;
      tbAtExpr(s->e);
      std::string c = condition(s->e);
      line("if (!" + c + ") break;");
      sciPoll();
      cstack.push_back({CleanupEntry::Loop, "", nullptr, false});
      genBlock(s->body);
      cstack.pop_back();
      ind--;
      line("}");
      return;
    }
    case SK::DoUntil: {
      std::string lbl = uniq("Lcont");
      line("for (;;) {");
      ind++;
      CleanupEntry ce{CleanupEntry::Loop, lbl, nullptr, true};
      cstack.push_back(ce);
      genBlock(s->body);
      cstack.pop_back();
      line(lbl + ": ;");
      tbAtExpr(s->e);
      std::string c = condition(s->e);
      line("if (" + c + ") break;");
      ind--;
      line("}");
      return;
    }
    case SK::For: {
      std::string var = vars[s->var->name].lv;
      ExprP r = s->e;
      if (r->k == EK::Range && !r->paren) {
        std::string b = uniq("rb"), st = uniq("rs"), l = uniq("rl"), n = uniq("rn"), k = uniq("rk");
        line("{");
        ind++;
        line("double " + b + ", " + st + " = 1.0, " + l + "; oc_idx " + n + ", " + k + ";" + (sci ? " int rc_ = OC_DOUBLE;" : ""));
        beginScope();
        std::string ta = gx(r->a);
        std::string tb = r->b ? gx(r->b) : "";
        std::string tc = gx(r->c);
        if (sci) sc("sci_range_check(" + ta + ", " + (r->b ? tb : "NULL") + ", " + tc + ", &rc_);");
        sc(b + " = oc_numel(" + ta + ") ? oc_to_double(" + ta + ", \"for\") : NAN;");
        if (r->b) sc(st + " = oc_numel(" + tb + ") ? oc_to_double(" + tb + ", \"for\") : NAN;");
        sc(l + " = oc_numel(" + tc + ") ? oc_to_double(" + tc + ", \"for\") : NAN;");
        endScope();
        line(n + " = oc_range_count(" + b + ", " + st + ", " + l + "); if (" + n + " < 0) " + n + " = 0;");
        line("if (" + n + " == 0) oc_set(&" + var + ", " + (sci ? "oc_empty()" : "oc_alloc(OC_DOUBLE, 1, 0)") + ");");
        line("for (" + k + " = 0; " + k + " < " + n + "; " + k + "++) {");
        ind++;
        line("double v_ = " + b + " + (double)" + k + " * " + st + "; if ((" + st + " > 0 && v_ > " + l + ") || (" + st +
             " < 0 && v_ < " + l + ")) v_ = " + l + ";");
        sciPoll();
        line("oc_set(&" + var + (sci ? ", rc_ == OC_DOUBLE ? oc_scalar(v_) : oc_typed_scalar((oc_class)rc_, v_));" : ", oc_scalar(v_));"));
        cstack.push_back({CleanupEntry::Loop, "", nullptr, false});
        genBlock(s->body);
        cstack.pop_back();
        ind--;
        line("}");
        ind--;
        line("}");
        return;
      }
      std::string it = uniq("it"), nc = uniq("nc"), k = uniq("k");
      line("{");
      ind++;
      line("OV *" + it + " = NULL; oc_idx " + nc + ", " + k + ";");
      beginScope();
      std::string t = gx(r);
      sc(it + " = " + t + "; " + t + " = NULL;");
      endScope();
      if (sci) line(nc + " = sci_iter_count(" + it + ");");
      else line(nc + " = oc_numel(" + it + ") == 0 ? 0 : (" + it + "->cls == OC_FUNC ? 1 : " + it + "->c);");
      if (!sci) line("if (" + nc + " == 0) oc_set(&" + var + ", oc_empty());");
      line("for (" + k + " = 0; " + k + " < " + nc + "; " + k + "++) {");
      ind++;
      sciPoll();
      line("oc_set(&" + var + ", oc_index_cols(" + it + ", " + k + "));");
      cstack.push_back({CleanupEntry::IterVal, it, nullptr, false});
      cstack.push_back({CleanupEntry::Loop, "", nullptr, false});
      genBlock(s->body);
      cstack.pop_back();
      cstack.pop_back();
      ind--;
      line("}");
      line("oc_unref(" + it + ");");
      ind--;
      line("}");
      return;
    }
    case SK::Switch: {
      std::string sw = uniq("sw");
      line("{");
      ind++;
      line("OV *" + sw + " = NULL;");
      beginScope();
      std::string t = gx(s->e);
      sc(sw + " = " + t + "; " + t + " = NULL;");
      endScope();
      cstack.push_back({CleanupEntry::IterVal, sw, nullptr, false});
      int opened = 0;
      for (auto &cl : s->clauses) {
        std::string c = uniq("c");
        line("int " + c + ";");
        beginScope();
        std::string cv = gx(cl.first);
        sc(c + " = oc_switch_match(" + sw + ", " + cv + ");");
        endScope();
        line("if (" + c + ") {");
        ind++;
        genBlock(cl.second);
        ind--;
        line("} else {");
        ind++;
        opened++;
      }
      if (s->hasElse) genBlock(s->elseb);
      for (int i = 0; i < opened; i++) {
        ind--;
        line("}");
      }
      cstack.pop_back();  // IterVal(sw)
      line("oc_unref(" + sw + ");");
      ind--;
      line("}");
      return;
    }
    case SK::Break:
    case SK::Continue: {
      // Octave: break/continue inside a switch target the enclosing LOOP
      // (there is no C-style switch break; a break with no enclosing loop
      // is a parse error in Octave).
      bool inLoop = false;
      const CleanupEntry *loop = nullptr;
      for (int i = (int)cstack.size() - 1; i >= 0; i--)
        if (cstack[i].kind == CleanupEntry::Loop) {
          inLoop = true;
          loop = &cstack[i];
          break;
        }
      if (!inLoop) {
        if (s->k == SK::Break) {
          emitCleanupsForJump(false);
          line("goto " + retLabel + ";");
        }
        return;
      }
      std::string lbl = loop->doUntil && s->k == SK::Continue ? loop->data : "";
      emitCleanupsForJump(true);
      if (s->k == SK::Break) line("break;");
      else if (!lbl.empty()) line("goto " + lbl + ";");
      else line("continue;");
      return;
    }
    case SK::Return:
      emitCleanupsForJump(false);
      line("goto " + retLabel + ";");
      return;
    case SK::Try: {
      std::string tr = uniq("tr");
      line("{");
      ind++;
      line("oc_try " + tr + "; oc_try_push(&" + tr + ");");
      line("if (setjmp(" + tr + ".jb) == 0) {");
      ind++;
      cstack.push_back({CleanupEntry::Try, "", nullptr, false});
      genBlock(s->body);
      cstack.pop_back();
      line("oc_try_pop();");
      ind--;
      line("} else {");
      ind++;
      line("oc_try_caught(&" + tr + ");");
      if (!s->ident.empty()) line("oc_set(&" + vars[s->ident].lv + ", oc_lasterror());");
      genBlock(s->catchb);
      ind--;
      line("}");
      ind--;
      line("}");
      return;
    }
    case SK::Unwind: {
      std::string tr = uniq("tr"), err = uniq("ue");
      line("{");
      ind++;
      line("oc_try " + tr + "; int " + err + " = 0; oc_try_push(&" + tr + ");");
      line("if (setjmp(" + tr + ".jb) == 0) {");
      ind++;
      CleanupEntry ce{CleanupEntry::Unwind, "", &s->catchb, false};
      cstack.push_back(ce);
      genBlock(s->body);
      cstack.pop_back();
      line("oc_try_pop();");
      ind--;
      line("} else {");
      ind++;
      line("oc_try_caught(&" + tr + "); " + err + " = 1;");
      ind--;
      line("}");
      genBlock(s->catchb);
      line("if (" + err + ") oc_rethrow_last();");
      ind--;
      line("}");
      return;
    }
    case SK::Global: {
      for (size_t i = 0; i < s->names.size(); i++) {
        VarInfo &v = vars[s->names[i]];
        if (s->inits[i]) {
          beginScope();
          std::string t = gx(s->inits[i]);
          sc("if (oc_isempty(" + v.lv + ") && " + v.lv + "->cls == OC_DOUBLE) { oc_set(&" + v.lv + ", " + t + "); " + t +
             " = NULL; }");
          endScope();
        }
      }
      return;
    }
    case SK::Persistent: {
      for (size_t i = 0; i < s->names.size(); i++) {
        VarInfo &v = vars[s->names[i]];
        line("if (!" + v.lv + ") {");
        ind++;
        if (s->inits[i]) {
          beginScope();
          std::string t = gx(s->inits[i]);
          sc(v.lv + " = " + t + "; " + t + " = NULL;");
          endScope();
        } else {
          line(v.lv + " = oc_empty();");
        }
        ind--;
        line("}");
      }
      return;
    }
  }
}

std::string FnGen::genAnon(const ExprP &e) {
  // captured names: free identifiers that are variables in this scope
  std::set<std::string> bound(e->params.begin(), e->params.end());
  std::vector<std::string> fr, caps;
  freeNames(e->a, bound, fr);
  std::set<std::string> nestedCaps;  // nested functions called from the body: captured as handles
  for (auto &n : fr) {
    if (isVar(n)) caps.push_back(n);
    else {
      std::string cn, ce;
      int nc;
      if (resolveNested(n, cn, ce, nc)) {
        caps.push_back(n);
        nestedCaps.insert(n);
      }
    }
  }
  int id = ++G.anonN;
  std::string cname = "A" + std::to_string(id);
  FnGen sub(G, F, fileId);
  sub.isAnon = true;
  sub.sci = sci;
  sub.tb = tb;  // positions in the body of an anonymous function of traced code
  sub.cname = cname;
  sub.fname = "@<anonymous>";
  sub.retLabel = "Lret_" + cname;
  sub.vars.clear();
  sub.addVar("ans");
  for (auto &p : e->params) sub.addVar(p);
  for (auto &c : caps) sub.addVar(c);
  // body
  sub.ind = 1;
  ExprP b = e->a;
  sub.beginScope();
  bool passthrough = false;
  if (b->k == EK::Index && b->brk == '(' && !b->paren && b->a->k == EK::Id && !sub.isVar(b->a->name) &&
      !(sci ? sub.sciDyn(b->a->name) || b->a->name == "execstr" || b->a->name == "integrate" || b->a->name == "part"
            : kCompilerSpecial.count(b->a->name) > 0)) {
    std::string fn = sub.resolveFn(b->a->name, b->line, b->col);
    std::string arr, cnt, ln;
    sub.genArgsInto(b->args, "", arr, cnt, ln);
    if (fn.empty())
      sub.sc("{ oc_fn f_ = oc_lookup_fn(" + cstr(b->a->name) + "); if (!f_) " +
             sub.undef(b->a->name, b->a->line, b->a->col) + "; f_(NULL, " + cnt + ", " + arr + ", nout, out); }");
    else sub.sc(fn + "(" + sub.capsArg(fn) + ", " + cnt + ", " + arr + ", nout, out);");
    if (!ln.empty()) sub.sc("oc_list_free(&" + ln + ");");
    passthrough = true;
  } else if (b->k == EK::Index && b->brk == '(' && !b->paren && b->a->k == EK::Id && sub.isVar(b->a->name)) {
    std::string bv = sub.gx(b->a);
    std::string arr, cnt, ln;
    sub.endStack.push_back({bv, 0, (int)b->args.size()});
    sub.genArgsInto(b->args, bv, arr, cnt, ln, !sci);
    sub.endStack.pop_back();
    sub.sc("if (" + bv + "->cls == OC_FUNC) { oc_index_args(" + bv + ", " + cnt + ", " + arr + "); oc_call(" + bv + ", " + cnt + ", " + arr + ", nout, out); } else out[0] = oc_index_named(" +
           bv + ", " + cnt + ", " + arr + ", " + cstr(b->a->name) + ");");
    if (!ln.empty()) sub.sc("oc_list_free(&" + ln + ");");
    passthrough = true;
  }
  if (!passthrough) {
    std::string t = sub.gx(b);
    sub.sc("out[0] = " + t + "; " + t + " = NULL;");
  }
  sub.endScope();
  std::ostringstream fo;
  std::string sciInit = sci ? sub.sciNames(fo, sub.nslots, cname) : "";
  fo << "static void " << cname << "(OV *const *caps, int nin, OV **in, int nout, OV **out) {\n";
  bool anonTb = tb;  // anonymous functions of traced code are traced at their body's position
  if (anonTb) {
    int bl, bc;
    exprStart(e->a, bl, bc);
    if (sci) fo << "  OV **L = oc_frame_push(" << sub.nslots << ");\n";
    fo << "  oc_tbf TB_ = {" << cstr(tbAnonName(F)) << ", " << bl << ", " << bc << ", oc_tb_top" << sciInit << "}; oc_tb_top = &TB_;\n";
  }
  if (!sci) fo << "  OV **L = oc_frame_push(" << sub.nslots << ");\n";
  fo << "  (void)caps; (void)nin; (void)in; (void)nout; (void)out;\n";
  int np = 0;
  if (sci && (e->params.empty() || e->params.back() != "varargin"))
    fo << "  if (nin > " << e->params.size() << ") oc_error(\"Wrong number of input arguments.\");\n";
  for (auto &p : e->params) {
    if (p == "varargin" && sci) {
      fo << "  " << sub.vars[p].lv << " = sci_varargs(nin, in, " << np << ");\n";
    } else if (p == "varargin") {
      fo << "  " << sub.vars[p].lv << " = oc_cell_from_values(nin > " << np << " ? nin - " << np << " : 0, in + (nin > "
         << np << " ? " << np << " : nin), 1);\n";
    } else if (p != "~") {
      fo << "  if (nin > " << np << ") " << sub.vars[p].lv << " = oc_ref(in[" << np << "]);\n";
    }
    np++;
  }
  for (size_t i = 0; i < caps.size(); i++) fo << "  " << sub.vars[caps[i]].lv << " = oc_ref(caps[" << i << "]);\n";
  fo << sub.body.str();
  fo << "  goto " << sub.retLabel << ";\n" << sub.retLabel << ":\n";
  if (anonTb) fo << "  oc_tb_top = TB_.prev;\n";
  fo << "  oc_frame_pop(L, " << sub.nslots << ");\n}\n\n";
  G.protos << "static void " << cname << "(OV *const *caps, int nin, OV **in, int nout, OV **out);\n";
  G.defs << fo.str();
  // creation site
  std::string text = unparse(e);
  std::string t = tmp();
  if (caps.empty()) {
    sc(t + " = oc_anon(" + cname + ", " + cstr(text) + ", 0, NULL);");
  } else {
    std::string arr = uniq("cap");
    std::string decl = "OV *" + arr + "[" + std::to_string(caps.size()) + "] = {";
    for (size_t i = 0; i < caps.size(); i++) {
      std::string val;
      if (nestedCaps.count(caps[i])) {
        std::string fnc = resolveFn(caps[i], e->line, e->col);
        val = tmp();
        sc(val + " = oc_nest_handle(" + fnc + ", " + cstr(caps[i]) + ", " + std::to_string(nestCapsOf[fnc].second) +
           ", " + capsArg(fnc) + ");");
      } else {
        val = vars[caps[i]].lv;
      }
      decl += (i ? ", " : "") + val;
    }
    sc(decl + "};");
    sc(t + " = oc_anon(" + cname + ", " + cstr(text) + ", " + std::to_string(caps.size()) + ", " + arr + ");");
  }
  return t;
}

// ---------------------------------------------------------------- nested functions
static void useExpr(const ExprP &e, std::set<std::string> &use, std::set<std::string> &bound) {
  if (!e) return;
  if (e->k == EK::Id) {
    if (!bound.count(e->name)) use.insert(e->name);
    return;
  }
  if (e->k == EK::Anon) {
    std::set<std::string> b2 = bound;
    for (auto &p : e->params) b2.insert(p);
    useExpr(e->a, use, b2);
    return;
  }
  useExpr(e->a, use, bound);
  useExpr(e->b, use, bound);
  useExpr(e->c, use, bound);
  for (auto &x : e->args) useExpr(x, use, bound);
  for (auto &r : e->rows)
    for (auto &x : r) useExpr(x, use, bound);
}

static void useBlock(const Block &b, std::set<std::string> &use, std::set<std::string> &def,
                     std::set<std::string> &local) {
  std::set<std::string> none;
  for (auto &s : b) {
    if (!s) continue;
    useExpr(s->e, use, none);
    useExpr(s->var, use, none);
    for (auto &l : s->lhs) {
      if (!l) continue;
      useExpr(l, use, none);
      std::string r = rootName(l);
      if (!r.empty()) def.insert(r);
    }
    if (s->k == SK::For && s->var) def.insert(s->var->name);
    if (s->k == SK::Try && !s->ident.empty()) {
      use.insert(s->ident);
      def.insert(s->ident);
    }
    if (s->k == SK::Global || s->k == SK::Persistent)
      for (size_t i = 0; i < s->names.size(); i++) {
        use.insert(s->names[i]);
        def.insert(s->names[i]);
        local.insert(s->names[i]);
        if (i < s->inits.size()) useExpr(s->inits[i], use, none);
      }
    for (auto &cl : s->clauses) {
      useExpr(cl.first, use, none);
      useBlock(cl.second, use, def, local);
    }
    useBlock(s->body, use, def, local);
    useBlock(s->elseb, use, def, local);
    useBlock(s->catchb, use, def, local);
  }
}

void Gen::analyzeNest(const Function &f) {
  NestInfo &ni = nestInfo[&f];
  ni.formal.insert("ans");
  for (auto &p : f.params) ni.formal.insert(p);
  for (auto &o : f.outs) ni.formal.insert(o);
  if (f.varargin) ni.formal.insert("varargin");
  if (f.varargout) ni.formal.insert("varargout");
  std::set<std::string> local;
  useBlock(f.body, ni.use, ni.def, local);
  for (auto &n : ni.formal) ni.use.insert(n);
  for (auto &n : ni.formal) ni.def.insert(n);
  for (auto &n : local) ni.formal.insert(n);  // global/persistent names stay local to their function
  for (auto &k : f.nested) analyzeNest(*k);
}

// Octave's rule: a name used in a nested function that is not one of its own parameters/outputs
// refers to the workspace of the nearest enclosing function that also mentions it.
void Gen::resolveNest(const Function &f) {
  NestInfo &ni = nestInfo[&f];
  if (f.parent) {
    for (auto &n : ni.use) {
      if (ni.formal.count(n)) continue;
      for (const Function *a = f.parent; a; a = a->parent)
        if (nestInfo[a].use.count(n)) {
          ni.owner[n] = a;
          break;
        }
    }
    for (auto &kv : ni.owner) {
      const Function *r = kv.second;
      while (nestInfo[r].owner.count(kv.first)) r = nestInfo[r].owner[kv.first];
      ni.rootOwner[kv.first] = r;
    }
    for (auto &kv : ni.rootOwner)
      if (ni.def.count(kv.first) && !nestInfo[kv.second].def.count(kv.first)) nestInfo[kv.second].extra.insert(kv.first);
  }
  for (auto &k : f.nested) resolveNest(*k);
}

static void visitExpr(const ExprP &e, const std::function<void(const ExprP &)> &fn) {
  if (!e) return;
  fn(e);
  visitExpr(e->a, fn);
  visitExpr(e->b, fn);
  visitExpr(e->c, fn);
  for (auto &x : e->args) visitExpr(x, fn);
  for (auto &r : e->rows)
    for (auto &x : r) visitExpr(x, fn);
}

static void visitBlockExprs(const Block &b, const std::function<void(const ExprP &)> &fn) {
  for (auto &s : b) {
    if (!s) continue;
    visitExpr(s->e, fn);
    for (auto &l : s->lhs) visitExpr(l, fn);
    for (auto &i : s->inits) visitExpr(i, fn);
    for (auto &cl : s->clauses) {
      visitExpr(cl.first, fn);
      visitBlockExprs(cl.second, fn);
    }
    visitBlockExprs(s->body, fn);
    visitBlockExprs(s->elseb, fn);
    visitBlockExprs(s->catchb, fn);
  }
}

// ---------------------------------------------------------------- functions

void Gen::genFunction(const Function &f, int fileId, FnGen *parentG) {
  FnGen g(*this, &f, fileId);
  g.parentG = parentG;
  std::string tbn = tbName(f);
  g.tb = !tbn.empty();
  g.sci = prog.scilab;
  g.depth = parentG ? parentG->depth + 1 : 0;
  if (!parentG && !f.nested.empty()) {
    analyzeNest(f);
    resolveNest(f);
  }
  for (auto &k : f.nested) {
    k->cname = f.cname + "_" + k->name;
    g.kidC[k->name] = k->cname;
  }
  g.cname = f.cname;
  g.fname = f.name;
  g.retLabel = "Lret_" + f.cname;
  g.addVar("ans");
  for (auto &p : f.params) g.addVar(p);
  for (auto &o : f.outs) g.addVar(o);
  if (f.varargin) g.addVar("varargin");
  if (f.varargout) g.addVar("varargout");
  // variables shared with enclosing functions live in the owner's frame
  if (parentG) {
    NestInfo &ni = nestInfo[&f];
    for (auto &kv : ni.rootOwner) {
      const Function *r = kv.second;
      int k = 1;
      FnGen *a = parentG;
      while (a && a->F != r) {
        a = a->parentG;
        k++;
      }
      if (!a) continue;
      auto it = a->vars.find(kv.first);
      if (it == a->vars.end() || it->second.lv.compare(0, 2, "L[") != 0) continue;  // not (yet) a shared variable
      VarInfo vi;
      vi.lv = "PF" + std::to_string(k) + it->second.lv.substr(1);
      g.vars[kv.first] = vi;
    }
  }
  g.collectVars(f.body);
  if (g.sci)
    for (auto &n : scilabResumedNames()) g.addVar(n);
  if (nestInfo.count(&f))
    for (auto &n : nestInfo[&f].extra) g.addVar(n);
  if (!g.sci && g.hasLoadCommand(f.body)) g.addLoadedNames(f.body);
  // globals & persistents
  std::function<void(const Block &)> scan = [&](const Block &b) {
    for (auto &s : b) {
      if (s->k == SK::Global)
        for (auto &n : s->names) {
          g.vars[n].global = true;
          g.vars[n].lv = "(*G_" + (g.sci ? mangleName(n) : n) + ")";
        }
      if (s->k == SK::Persistent)
        for (auto &n : s->names) {
          g.vars[n].persistent = true;
          g.vars[n].lv = "P_" + f.cname + "_" + n;
        }
      scan(s->body);
      scan(s->elseb);
      scan(s->catchb);
      for (auto &c : s->clauses) scan(c.second);
    }
  };
  scan(f.body);
  if (!g.sci) {
    g.scanImports(f.body);
    g.rewritePkg(f.body);
  }
  for (auto &k : f.nested) genFunction(*k, fileId, &g);
  g.genBlock(f.body);

  std::ostringstream fo;
  std::string sig = "void " + f.cname + "(OV *const *caps, int nin, OV **in, int nout, OV **out)";
  protos << "static " << sig << ";\n";
  for (auto &kv : g.vars)
    if (kv.second.persistent) statics << "static OV *" << kv.second.lv << " = NULL;\n";
  std::string sciInit = g.sci ? g.sciNames(fo, g.nslots, f.cname) : "";
  fo << "static " << sig << " {\n";
  if (g.sci) fo << "  OV **L = oc_frame_push(" << g.nslots << ");\n";
  if (g.tb) fo << "  oc_tbf TB_ = {" << cstr(tbn) << ", 0, 0, oc_tb_top" << sciInit << "}; oc_tb_top = &TB_;\n";
  if (!g.sci) fo << "  OV **L = oc_frame_push(" << g.nslots << ");\n";
  fo << "  (void)caps; (void)nin; (void)in; (void)nout; (void)out;\n";
  for (int k = 1; k <= g.depth; k++)
    fo << "  OV **PF" << k << " = (OV **)caps[" << (k - 1) << "]->cell; (void)PF" << k << ";\n";
  if (!f.nested.empty()) {
    fo << "  OV NBOX_; oc_box_init(&NBOX_, L);\n";
    fo << "  OV *NENV[" << (1 + g.depth) << "] = {&NBOX_";
    for (int k = 0; k < g.depth; k++) fo << ", caps[" << k << "]";
    fo << "}; (void)NENV;\n";
  }
  for (auto &kv : g.vars)
    if (kv.second.global) fo << "  OV **G_" << (g.sci ? mangleName(kv.first) : kv.first) << " = oc_global(" << cstr(kv.first) << ");\n";
  if (g.sci && !f.isScript) {
    size_t np = f.params.size();
    if (!f.varargout) fo << "  if (nout > " << f.outs.size() << ") oc_error(\"Wrong number of output arguments.\");\n";
    if (np) {
      fo << "  { static const char *const pn_[] = {";
      for (auto &p : f.params) fo << cstr(p) << ", ";
      fo << "NULL}; static const int ps_[] = {";
      for (auto &p : f.params) fo << std::stoi(g.vars[p].lv.substr(2)) << ", ";
      fo << "-1};\n    sci_bind(" << cstr(sciShown(f.name)) << ", nin, in, " << np << ", pn_, ps_, L, " << (f.varargin ? 1 : 0) << "); }\n";
    } else if (!f.varargin)
      fo << "  if (nin > 0) oc_error(\"Wrong number of input arguments.\");\n";
    if (f.varargin) fo << "  " << g.vars["varargin"].lv << " = sci_varargs(nin, in, " << np << ");\n";
    if (f.varargout) fo << "  " << g.vars["varargout"].lv << " = sci_varargs(0, NULL, 0);\n";
  }
  if (!f.isScript && !g.sci) {
    std::string disp = f.name;
    if (!f.varargin)
      fo << "  if (nin > " << f.params.size() << ") oc_error_id(\"Octave:invalid-fun-call\", \"" << disp
         << ": function called with too many inputs\");\n";
    if (!f.varargout)
      fo << "  if (nout > " << std::max<size_t>(f.outs.size(), 1) << ") oc_error_id(\"Octave:invalid-fun-call\", \""
         << disp << ": function called with too many outputs\");\n";
    for (size_t i = 0; i < f.params.size(); i++) {
      if (f.params[i] == "~") continue;
      fo << "  if (nin > " << i << ") " << g.vars[f.params[i]].lv << " = oc_ref(in[" << i << "]);\n";
    }
    if (f.varargin) {
      size_t np = f.params.size();
      fo << "  " << g.vars["varargin"].lv << " = oc_cell_from_values(nin > " << np << " ? nin - " << np
         << " : 0, in + (nin > " << np << " ? " << np << " : nin), 1);\n";
    }
  }
  if (f.isCtor && !f.outs.empty()) {
    // constructor: the object is created (or handed in by a subclass constructor) before the body runs
    const std::string objLv = g.vars[f.outs[0]].lv;
    fo << "  { static OClass *kc_ = NULL; if (!kc_) kc_ = oc_class_get(" << cstr(f.ownerClass) << ");\n";
    fo << "    " << objLv << " = (caps && caps[0]) ? oc_ref(caps[0]) : oc_obj_new(kc_); }\n";
    auto cit = classByFull.find(f.ownerClass);
    if (cit != classByFull.end()) {
      std::set<std::string> explicitSupers;
      visitBlockExprs(f.body, [&](const ExprP &x) {
        if (x->k == EK::SuperCall && x->name == f.outs[0]) explicitSupers.insert(x->str);
      });
      for (auto &s : cit->second->supers) {
        if (isBuiltinClass(s) || explicitSupers.count(s)) continue;
        auto sit = classByFull.find(s);
        if (sit == classByFull.end()) continue;
        fo << "  { OV *sc_[1] = {" << objLv << "}; OV *so_[1] = {0}; " << sit->second->ctorC
           << "(sc_, 0, NULL, 1, so_); if (so_[0]) oc_set(&" << objLv << ", so_[0]); }\n";
      }
    }
  }
  fo << g.body.str();
  fo << "  goto " << g.retLabel << ";\n" << g.retLabel << ":\n";
  if (g.sci && f.isScript && fileId == prog.files[prog.entryFile].id) fo << "  sci_script_end();\n";
  if (g.sci && f.name.compare(0, 4, "%cb%") == 0)
    for (auto &kv : g.vars)
      if (kv.first != "ans" && !kv.second.global && !kv.second.persistent) fo << "  sci_cb_store(" << cstr(kv.first) << ", " << kv.second.lv << ");\n";
  if (g.sci && !f.isScript) {
    for (size_t i = 0; i < f.outs.size(); i++)
      fo << "  if (" << i << " < (nout > 0 ? nout : 1)) sci_need_out(out, " << i << ", " << g.vars[f.outs[i]].lv << ", "
         << cstr(f.outs[i]) << ", " << cstr(sciShown(f.name)) << ", 1);\n";
    if (f.varargout) {
      size_t nf = f.outs.size();
      fo << "  { int k_; OV *vo_ = " << g.vars["varargout"].lv << ";\n    for (k_ = " << nf << "; k_ < (nout > 0 ? nout : 1); k_++)\n"
         << "      if (vo_ && vo_->cls == OC_CELL && k_ - " << nf << " < oc_numel(vo_)) out[k_] = oc_ref(vo_->cell[k_ - " << nf
         << "]);\n      else if (k_ < nout) oc_error(\"Wrong number of output arguments.\"); }\n";
    }
  }
  if (!f.isScript && !g.sci) {
    for (size_t i = 0; i < f.outs.size(); i++) {
      std::string lv = g.vars[f.outs[i]].lv;
      fo << "  if (" << i << " < (nout > 0 ? nout : 1)) {\n";
      fo << "    if (" << lv << ") { out[" << i << "] = oc_ref(" << lv << "); }\n";
      fo << "    else if (" << i << " < nout) { oc_frame_pop(L, " << g.nslots << "); oc_error(\"" << f.name
         << ": some elements undefined in return list ('" << f.outs[i] << "' undefined)\"); }\n";
      fo << "  }\n";
    }
    if (f.varargout) {
      std::string lv = g.vars["varargout"].lv;
      size_t nf = f.outs.size();
      fo << "  if (nout > " << nf << " || (nout <= 1 && " << nf << " == 0)) {\n";
      fo << "    int k_, want_ = nout > 0 ? nout : 1;\n";
      fo << "    for (k_ = " << nf << "; k_ < want_; k_++) {\n";
      fo << "      if (" << lv << " && " << lv << "->cls == OC_CELL && k_ - " << nf << " < oc_numel(" << lv
         << ")) out[k_] = oc_ref(" << lv << "->cell[k_ - " << nf << "]);\n";
      fo << "      else if (k_ < nout) { oc_error(\"" << f.name
         << ": some elements undefined in return list\"); }\n";
      fo << "    }\n  }\n";
    }
  }
  if (g.tb) fo << "  oc_tb_top = TB_.prev;\n";
  fo << "  oc_frame_pop(L, " << g.nslots << ");\n}\n\n";
  defs << fo.str();
}

std::string Gen::run() {
  for (size_t i = 0; i < prog.files.size(); i++) registerFile((int)i);
  finalizeClasses();
  if (prog.scilab) {
    for (size_t i = 0; i < prog.files.size(); i++) {
      std::vector<FunctionP> fs2 = prog.files[i].funcs;
      if (prog.files[i].script) fs2.push_back(prog.files[i].script);
      for (auto &f : fs2) {
        FnGen t(*this, f.get(), (int)i);
        t.sci = true;
        for (auto &p : f->params) t.addVar(p);
        for (auto &p : f->outs) t.addVar(p);
        t.collectVars(f->body);
        for (auto &kv : t.vars) sciVars.insert(kv.first);
      }
    }
    for (auto &n : scilabResumedNames()) sciVars.insert(n);
  }
  for (size_t i = 0; i < prog.files.size() && !prog.scilab; i++) scanAddpath((int)i);
  // NOTE: prog.files grows while generating (functions loaded from the search path),
  // so never hold references into it across generation.
  size_t initialFiles = prog.files.size();
  for (size_t i = 0; i < initialFiles; i++) {
    if (!prog.files[i].methodOf.empty()) continue;  // class methods are queued by registerClass
    for (auto &f : prog.files[i].funcs) worklist.push_back(fileFns[i][f->name]);
  }
  FunctionP entryScript = prog.files[prog.entryFile].script;
  if (entryScript) genFunction(*entryScript, prog.files[prog.entryFile].id);
  std::set<std::string> regDone;
  for (;;) {
    while (!worklist.empty()) {
      FnRef r = worklist.back();
      worklist.pop_back();
      if (generated.count(r.cname)) continue;
      generated.insert(r.cname);
      genFunction(*r.f, r.fileId);
    }
    // functions that loaded packages register with __all_opts__ (their PKG_ADD) are compiled in too
    bool more = false;
    for (auto &kv : pkgOptFns)
      for (auto &fn : kv.second) {
        std::string key = kv.first + "|" + fn;
        if (regDone.count(key)) continue;
        regDone.insert(key);
        if (!findFn("__all_opts__", prog.entryFile)) continue;
        try {
          if (findFn(fn, prog.entryFile)) more = true;
        } catch (CompileError &) {
          gDiag.warn(prog.files[prog.entryFile].path, 1, 1, "'" + fn + "' (registered by package " + kv.first +
                                                                    ") could not be compiled; its options are not registered");
        }
      }
    while (!privScan.empty()) {
      auto ps = privScan.back();
      privScan.pop_back();
      std::error_code ec;
      std::vector<std::string> stems;
      for (auto &it : fs::directory_iterator(ps.first, ec))
        if (it.path().extension() == ".m") stems.push_back(it.path().stem().string());
      std::sort(stems.begin(), stems.end());
      for (auto &st : stems) {
        try {
          if (findPrivate(st, ps.second)) more = true;
        } catch (CompileError &) {
          gDiag.warn(ps.first, 1, 1, "private function '" + st + "' could not be compiled");
        }
      }
    }
    if (!more && worklist.empty()) break;
  }
  // names that are class methods are registered as dispatching wrappers (feval, cellfun('name', ...))
  std::map<std::string, std::string> methodWrapperFor;
  for (auto &mn : methodNames) {
    std::string fb;
    auto pit = publicFns.find(mn);
    if (pit != publicFns.end() && !pit->second.isClass) fb = pit->second.cname;
    else if (isBuiltin(mn)) fb = "oc_bi_" + mn;
    methodWrapperFor[mn] = dispatchWrapper(mn, fb);
  }
  const SourceFile &entry = prog.files[prog.entryFile];
  if (!entry.script && entry.funcs.empty())
    throw CompileError(entry.path, 1, 1,
                       "cannot build " + entry.path +
                           ": the entry file defines no function (e.g. a classdef file cannot be an entry point)");
  if (!entry.script && entry.cls)
    throw CompileError(entry.path, 1, 1,
                       "cannot build " + entry.path +
                           ": the entry file is a classdef file and cannot be an entry point");
  std::ostringstream o;
  o << "/* Generated by octc " OCTC_VERSION " - GNU Octave ahead-of-time compiler. Do not edit. */\n";
  if (opt.gui == 1 || (opt.gui < 0 && prog.usesGui)) {
    prog.usesGui = true;
    o << "#define OCTC_GUI 1\n";
  } else
    prog.usesGui = false;
  if (prog.scilab) o << "#define OCTC_SCILAB 1\n";
  o << runtimeSource() << "\n";
  o << "/* ======================= compiled program ======================= */\n";
  if (prog.scilab) {
    o << kSciMacros << "static const sci_sig octc_sigs[] = {\n";  // declarations, shown when a function is displayed
    for (auto &kv : publicFns) {
      if (!kv.second.f) continue;
      const Function &f = *kv.second.f;
      std::vector<std::string> outs = f.outs, ins = f.params;
      if (f.varargout) outs.push_back("varargout");
      if (f.varargin) ins.push_back("varargin");
      auto join = [](const std::vector<std::string> &v) {
        std::string s;
        for (auto &x : v) s += (s.empty() ? "" : ",") + x;
        return s;
      };
      o << "  {" << cstr(kv.first) << ", " << cstr("[" + join(outs) + "]=\001(" + join(ins) + ")") << "},\n";
    }
    o << "  {NULL, NULL}};\n";
  }
  o << statics.str() << "\n" << protos.str() << "\n" << defs.str();
  if (!pkgOptFns.empty()) {
    // pkg load NAME at run time: known packages succeed once; their PKG_ADD option registrations replay
    const FnRef *ao = publicFns.count("__all_opts__") ? &publicFns["__all_opts__"] : nullptr;
    o << "static int octc_pkg_add(const char *p_);\nstatic int octc_pkg_add(const char *p_) {\n";
    for (auto &kv : pkgOptFns) {
      o << "  if (!strcmp(p_, " << cstr(kv.first) << ")) {\n    static int done_ = 0;\n    if (done_) return 1;\n    done_ = 1;\n";
      for (auto &d : pkgDeps[kv.first]) o << "    octc_pkg_add(" << cstr(d) << ");\n";
      std::vector<std::string> ok;
      for (auto &fn : kv.second)
        if (publicFns.count(fn)) ok.push_back(fn);
      if (ao && !ok.empty()) {
        o << "    { OV *a_[" << ok.size() << "]; OV *o_[1] = {0}; int i_;\n";
        for (size_t i = 0; i < ok.size(); i++) o << "      a_[" << i << "] = oc_str(" << cstr(ok[i]) << ");\n";
        o << "      " << ao->cname << "(NULL, " << ok.size() << ", a_, 0, o_);\n";
        o << "      for (i_ = 0; i_ < " << ok.size() << "; i_++) oc_unref(a_[i_]);\n      if (o_[0]) oc_unref(o_[0]); }\n";
      }
      o << "    return 1;\n  }\n";
    }
    o << "  return 0;\n}\n";
  }
  if (prog.scilab) {
    o << "static const sci_cb_entry octc_cbs[] = {\n";
    for (auto &c : sciCbs)
      if (const FnRef *r = findFn(c.second, prog.entryFile)) o << "  {" << cstr(c.first) << ", " << r->cname << "},\n";
    o << "  {NULL, NULL}};\n";
  }
  o << "static void octc_entry(void) {\n";
  if (prog.scilab) o << "  oc_sci_sigs = octc_sigs; oc_sci_nsigs = (int)(sizeof octc_sigs / sizeof octc_sigs[0]) - 1;\n"
                       "  oc_sci_cbs = octc_cbs; oc_sci_ncbs = (int)(sizeof octc_cbs / sizeof octc_cbs[0]) - 1;\n";
  if (!pkgOptFns.empty()) o << "  oc_pkg_load_hook = octc_pkg_add;\n";
  o << consts.str();
  for (auto &ci : classes) emitClass(ci.get(), o);
  {
    auto arity = [](const Function &f, bool out) {
      const std::vector<std::string> &v = out ? f.outs : f.params;
      bool var = out ? f.varargout : f.varargin;
      const char *vn = out ? "varargout" : "varargin";
      int n = (int)v.size();
      if (var && std::find(v.begin(), v.end(), vn) == v.end()) n++;
      return var ? -n : n;
    };
    for (auto &kv : publicFns)
      if (kv.second.f && !kv.second.isClass)
        o << "  oc_register_arity(" << cstr(kv.first) << ", " << arity(*kv.second.f, false) << ", "
          << arity(*kv.second.f, true) << ");\n";
    // private functions reachable by name at run time (str2func / feval in their directory)
    std::set<std::string> seen;
    for (auto &kv : privateFns) {
      std::string nm = kv.first.substr(kv.first.rfind('|') + 1);
      if (publicFns.count(nm) || !seen.insert(nm).second || !kv.second.f) continue;
      o << "  oc_register_fn(" << cstr(nm) << ", " << kv.second.cname << ");\n";
      o << "  oc_register_arity(" << cstr(nm) << ", " << arity(*kv.second.f, false) << ", " << arity(*kv.second.f, true)
        << ");\n";
    }
  }
  for (auto &kv : publicFns) {
    auto wit = methodWrapperFor.find(kv.first);
    o << "  oc_register_fn(" << cstr(kv.first) << ", "
      << ((wit != methodWrapperFor.end() && !kv.second.isClass) ? wit->second : kv.second.cname) << ");\n";
  }
  for (auto &kv : methodWrapperFor)
    if (!publicFns.count(kv.first)) o << "  oc_register_fn(" << cstr(kv.first) << ", " << kv.second << ");\n";
  for (size_t i = 0; i < fileFns.size(); i++) {
    if (i < prog.files.size() && (!prog.files[i].pkg.empty() || prog.files[i].cls || !prog.files[i].methodOf.empty()))
      continue;  // package functions / class files are reachable only by their qualified names
    for (auto &kv : fileFns[i])
      if (!publicFns.count(kv.first)) o << "  oc_register_fn(" << cstr(kv.first) << ", " << kv.second.cname << ");\n";
  }
  if (entry.script) {
    o << "  { OV *o_[1] = {0}; " << entry.script->cname << "(NULL, 0, NULL, 0, o_); oc_unref(o_[0]); }\n";
  } else {
    o << "  {\n    int n_ = oc_argc() > 1 ? oc_argc() - 1 : 0, k_;\n";
    o << "    OV **a_ = (OV **)oc_calloc((size_t)(n_ + 1), sizeof(OV *));\n";
    o << "    OV *o_[1] = {0};\n";
    o << "    for (k_ = 0; k_ < n_; k_++) a_[k_] = " << (prog.scilab ? "sci_strn(oc_argv()[k_ + 1], strlen(oc_argv()[k_ + 1]))" : "oc_str(oc_argv()[k_ + 1])") << ";\n";
    o << "    " << entry.funcs[0]->cname << "(NULL, n_, a_, 0, o_);\n";
    // `octave file.m` runs a function file with nargout = 0 and does not display its value
    o << "    if (o_[0]) oc_unref(o_[0]);\n";
    o << "    for (k_ = 0; k_ < n_; k_++) oc_unref(a_[k_]);\n    free(a_);\n  }\n";
  }
  o << "}\n\n";
  for (size_t i = 0; i < prog.dataFiles.size(); i++) {
    const std::string &d = prog.dataFiles[i].second;
    o << "static const unsigned char octc_file_" << i << "[] = {";
    for (size_t k = 0; k < d.size(); k++) o << (k % 32 ? "" : "\n") << (int)(unsigned char)d[k] << ",";
    o << "0};\n";
  }
  o << "int main(int argc, char **argv) {\n  oc_init(argc, argv);\n";
  for (size_t i = 0; i < prog.dataFiles.size(); i++)
    o << "  oc_add_file(" << cstr(prog.dataFiles[i].first) << ", octc_file_" << i << ", " << prog.dataFiles[i].second.size()
      << "u);\n";
  for (auto &d : std::set<std::string>(prog.compiledDirs.begin(), prog.compiledDirs.end()))
    o << "  oc_compiled_dir(" << cstr(d) << ");\n";
  o << "  oc_run_main(octc_entry);\n  return 0;\n}\n";
  return o.str();
}

std::string generateC(Program &prog, const CodegenOptions &opt) {
  // Pass 1 discovers every classdef class reachable from the program (they are loaded lazily when
  // first named); pass 2 then knows all method names, so calls such as method(obj, ...) can be
  // compiled with class dispatch. Programs without classes are done after pass 1.
  gDiag.deferBegin();
  std::set<std::string> methods;
  std::string out;
  bool any = false;
  try {
    Gen g1(prog, opt);
    out = g1.run();
    any = g1.hasClasses();
    methods = g1.methodNames;
  } catch (...) {
    gDiag.deferDiscard();
    throw;
  }
  if (!any) {
    gDiag.deferFlush();
    return out;
  }
  gDiag.deferDiscard();
  Gen g2(prog, opt);
  g2.methodNames = methods;
  return g2.run();
}

}  // namespace octc

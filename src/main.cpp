// main.cpp - octc command-line driver.
//
//   octc build prog.m -o prog            native monolithic executable
//   octc build prog.m --target linux-arm64
//   octc build prog.m --target all       every supported platform
//   octc run prog.m -- args...           compile to a temp dir and run
//   octc emit-c prog.m -o prog.c         portable C11 (compile with any C compiler)
//   octc check prog.m                    parse + analyze only
//   octc targets | doctor | version
//
// SPDX-License-Identifier: MIT
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>

#include "octc.hpp"
#include "pe_resources.hpp"
#include "toolchain_bundle.hpp"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <pthread.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using namespace octc;

#include "runtime_embed.inc"
#include "stdlib_embed.inc"
#include "stdlib_sci_embed.inc"

namespace octc {
const std::string &runtimeSource() {
  static const std::string s(reinterpret_cast<const char *>(kOctcRuntime), kOctcRuntimeLen);
  return s;
}
bool stdlibSource(const std::string &name, std::string &out) {
  for (int i = 0; kOctcStdlib[i].name; i++)
    if (name == kOctcStdlib[i].name) {
      out.assign(reinterpret_cast<const char *>(kOctcStdlib[i].data), kOctcStdlib[i].len);
      return true;
    }
  return false;
}
bool scilabStdlibSource(const std::string &name, std::string &out) {
  for (int i = 0; kOctcSciStdlib[i].name; i++)
    if (name == kOctcSciStdlib[i].name) {
      out.assign(reinterpret_cast<const char *>(kOctcSciStdlib[i].data), kOctcSciStdlib[i].len);
      return true;
    }
  return false;
}
}  // namespace octc

// ---------------------------------------------------------------- utilities
static bool gVerbose = false;

static std::string readFile(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  if (!in) throw std::runtime_error("cannot open '" + p.string() + "'");
  std::stringstream ss;
  ss << in.rdbuf();
  std::string s = ss.str();
  if (s.size() >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF)
    s.erase(0, 3);  // UTF-8 BOM
  return s;
}

static void writeFile(const fs::path &p, const std::string &s) {
  if (p.has_parent_path()) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
  }
  std::ofstream out(p, std::ios::binary);
  if (!out) throw std::runtime_error("cannot write '" + p.string() + "'");
  out << s;
}

static std::string quote(const std::string &a) {
  if (!a.empty() && a.find_first_of(" \t\"&|<>^()") == std::string::npos) return a;
  std::string o = "\"";
  for (char c : a) {
    if (c == '"') o += "\\\"";
    else o += c;
  }
  return o + "\"";
}

static int runCommand(const std::vector<std::string> &argv) {
  // No shell: exec the argv directly so metacharacters in file names (e.g. "$()") are inert.
  if (gVerbose) {
    std::string cmd;
    for (size_t i = 0; i < argv.size(); i++) cmd += (i ? " " : "") + quote(argv[i]);
    std::cerr << "+ " << cmd << "\n";
  }
  std::cout.flush();
  if (argv.empty()) return 127;
#ifdef _WIN32
  std::string cmd;
  for (size_t i = 0; i < argv.size(); i++) cmd += (i ? " " : "") + quote(argv[i]);
  STARTUPINFOA si{};
  PROCESS_INFORMATION pi{};
  si.cb = sizeof(si);
  std::string mutableCmd = cmd;  // CreateProcessA may modify its command line
  if (!CreateProcessA(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
    return 127;
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return (int)code;
#else
  pid_t pid = fork();
  if (pid < 0) return 127;
  if (pid == 0) {
    std::vector<char *> args;
    args.reserve(argv.size() + 1);
    for (auto &a : argv) args.push_back(const_cast<char *>(a.c_str()));
    args.push_back(nullptr);
    execvp(args[0], args.data());
    _exit(127);
  }
  int status = 0;
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  if (WIFEXITED(status)) return WEXITSTATUS(status);
  return 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
#endif
}

static std::string findExe(const std::string &name) {
  if (name.find('/') != std::string::npos || name.find('\\') != std::string::npos) {
    std::error_code ec;
    if (fs::exists(name, ec)) return name;
#ifdef _WIN32
    if (fs::exists(name + ".exe", ec)) return name + ".exe";
#endif
    return "";
  }
  const char *path = std::getenv("PATH");
  if (!path) return "";
#ifdef _WIN32
  const char sep = ';';
  std::vector<std::string> exts = {".exe", ".cmd", ".bat", ""};
#else
  const char sep = ':';
  std::vector<std::string> exts = {""};
#endif
  std::string p = path;
  size_t start = 0;
  while (start <= p.size()) {
    size_t end = p.find(sep, start);
    if (end == std::string::npos) end = p.size();
    std::string dir = p.substr(start, end - start);
    if (!dir.empty()) {
      for (auto &e : exts) {
        fs::path cand = fs::path(dir) / (name + e);
        std::error_code ec;
        if (fs::is_regular_file(cand, ec)) return cand.string();
      }
    }
    start = end + 1;
  }
  return "";
}

static bool hostArchIsArm() {
#if defined(__aarch64__) || defined(_M_ARM64) || defined(__arm__)
  return true;
#else
  return false;
#endif
}

static const char *hostLinuxMuslTriple() {
#if defined(__x86_64__)
  return "x86_64-linux-musl";
#elif defined(__aarch64__)
  return "aarch64-linux-musl";
#elif defined(__arm__)
  return "arm-linux-musleabihf";
#elif defined(__riscv) && (__riscv_xlen == 64)
  return "riscv64-linux-musl";
#elif defined(__i386__)
  return "x86-linux-musl";
#elif defined(__powerpc64__) && defined(__LITTLE_ENDIAN__)
  return "powerpc64le-linux-musl";
#elif defined(__s390x__)
  return "s390x-linux-musl";
#elif defined(__loongarch64)
  return "loongarch64-linux-musl";
#else
  return "";
#endif
}

static std::string hostOS() {
#if defined(_WIN32)
  return "windows";
#elif defined(__APPLE__)
  return "macos";
#elif defined(__linux__)
  return "linux";
#elif defined(__FreeBSD__)
  return "freebsd";
#else
  return "unknown";
#endif
}

// ---------------------------------------------------------------- targets
struct TargetInfo {
  const char *name;
  const char *triple;
  const char *desc;
};
static const TargetInfo kTargets[] = {
    {"linux-x64", "x86_64-linux-musl", "Linux x86-64, static (musl), any distribution"},
    {"linux-arm64", "aarch64-linux-musl", "Linux ARM64, static (musl): Graviton, Ampere, Raspberry Pi 4/5"},
    {"linux-armv7", "arm-linux-musleabihf", "Linux ARMv7 hard-float, static (musl)"},
    {"linux-x86", "x86-linux-musl", "Linux 32-bit x86, static (musl)"},
    {"linux-riscv64", "riscv64-linux-musl", "Linux RISC-V 64 (RV64GC), static (musl)"},
    {"linux-ppc64le", "powerpc64le-linux-musl", "Linux POWER little-endian, static (musl)"},
    {"linux-s390x", "s390x-linux-musl", "Linux IBM Z, static (musl)"},
    {"linux-loongarch64", "loongarch64-linux-musl", "Linux LoongArch64, static (musl)"},
    {"windows-x64", "x86_64-windows-gnu", "Windows x86-64 .exe, no runtime DLLs beyond the OS"},
    {"windows-arm64", "aarch64-windows-gnu", "Windows on ARM64 .exe"},
    {"windows-x86", "x86-windows-gnu", "Windows 32-bit x86 .exe"},
    {"macos-arm64", "aarch64-macos", "macOS Apple Silicon (Mach-O)"},
    {"macos-x64", "x86_64-macos", "macOS Intel (Mach-O)"},
};
static const char *kAllTargets[] = {"linux-x64", "linux-arm64", "linux-riscv64", "windows-x64",
                                    "windows-arm64", "macos-arm64", "macos-x64"};

static std::string tripleFor(const std::string &t) {
  for (auto &x : kTargets)
    if (t == x.name) return x.triple;
  return t;  // assume a raw zig/clang triple
}
// IMAGE_FILE_MACHINE_* of a Windows triple; of this octc itself for the host
static uint16_t windowsMachine(const std::string &tr) {
  if (tr.empty()) {
#if defined(__aarch64__) || defined(_M_ARM64)
    return 0xAA64;
#elif defined(__i386__) || defined(_M_IX86)
    return 0x14C;
#else
    return 0x8664;
#endif
  }
  if (tr.rfind("aarch64", 0) == 0) return 0xAA64;
  if (tr.rfind("arm", 0) == 0 || tr.rfind("thumb", 0) == 0) return 0x1C4;
  if (tr.rfind("x86_64", 0) == 0) return 0x8664;
  return 0x14C;
}
static bool tripleIsWindows(const std::string &tr) { return tr.find("windows") != std::string::npos; }

// ---------------------------------------------------------------- options
struct Options {
  std::string cmd = "build";
  std::vector<std::string> inputs;
  std::string output;
  std::vector<std::string> targets;
  std::string opt = "-O2";
  std::string cc;
  std::vector<std::string> includes;
  std::vector<std::string> extraCflags;
  std::vector<std::string> runArgs;
  bool emitC = false, keep = false, debug = false, dynamic = false, strip = true, nativeCpu = false;
  bool lineDirectives = false, quiet = false;
  bool noHarden = false;   // --no-harden: no stack protector, control-flow guard or position-independent Linux programs
  bool noCache = false;    // --no-cache: compile the runtime afresh instead of using the cached object
  bool singleTu = false;   // --single-tu: compile runtime and program as one translation unit
  int gui = -1;            // --gui / --no-gui (default: automatic)
  bool windowed = false;   // --windowed: GUI-subsystem executable on Windows (no console window)
  std::string icon, manifest;  // --icon, --manifest: Windows resources
  std::vector<std::pair<std::string, std::string>> versionInfo;  // --version-info Key=Value
  std::vector<std::string> dataFiles;                            // --add-file <file>[=<name>]
  bool usesGui = false;    // set after code generation
  int sciMode = -1;        // --mode: initial mode() of a Scilab program
};

static void usage(std::ostream &o) {
  o << "octc " OCTC_VERSION " - ahead-of-time compiler for GNU Octave (.m) and Scilab (.sce, .sci) programs\n\n"
       "Usage:\n"
       "  octc [build] <main.m> [more.m ...] [options]   compile to a native executable\n"
       "  octc run <main.m> [options] [-- args...]       compile and run\n"
       "  octc emit-c <main.m> [-o out.c]                write portable, self-contained C11\n"
       "  octc check <main.m>                            parse and analyze only\n"
       "  octc targets                                   list cross-compilation targets\n"
       "  octc doctor                                    report available C toolchains\n"
       "  octc version | help\n\n"
       "Options:\n"
       "  -o <file>            output file (default: <main> or <main>.exe)\n"
       "  -t, --target <t>     cross-compile (repeatable): a name from `octc targets`, a zig\n"
       "                       triple, or `all`. Cross-compiling uses Zig (https://ziglang.org).\n"
       "  -O0|-O1|-O2|-O3|-Os  optimization level of the generated code (default -O2)\n"
       "  -I <dir>             add a directory to the function search path\n"
       "  --cc <compiler>      C compiler to drive: zig, clang, gcc, cc, cl or a path\n"
       "                       (default: $OCTC_CC, then zig, clang, gcc, cc, cl)\n"
       "  --cpu native         tune for this machine's CPU (default: portable baseline ISA)\n"
       "  --dynamic            link the C runtime dynamically (default: static/monolithic)\n"
       "  --gui | --no-gui     force the native GUI runtime in or out (default: included when the\n"
       "                       program calls graphics functions such as figure, uicontrol, plot)\n"
       "  --windowed           Windows: build a GUI-subsystem executable (no console window)\n"
       "  --icon <file.ico>    Windows: icon of the executable and of its windows\n"
       "  --version-info <k=v> Windows: a version string such as ProductName=App or FileVersion=1.2\n"
       "                       (repeatable)\n"
       "  --manifest <file>    Windows: use this application manifest instead of octc's own\n"
       "  --add-file <f>[=<n>] compile a data file in; the program reads it as file <n> in its own folder\n"
       "                       (default <n>: the path relative to the main program; repeatable)\n"
       "  --mode <n>           Scilab: initial mode(); 0 echoes results as in the console, -1 is silent\n"
       "                       (default: -1, as `scilab-cli -f main.sce`)\n"
       "  -g                   include debug info (implies --no-strip)\n"
       "  --no-strip           keep symbols\n"
       "  --line               emit #line directives that map C back to .m lines\n"
       "  --keep               keep the generated C file next to the output\n"
        "  --no-harden          leave out the stack protector, Control Flow Guard (cl) and random\n"
        "                       load addresses (Linux)\n"
       "  --no-cache           recompile the runtime instead of reusing the cached object\n"
       "                       (cache: $OCTC_CACHE_DIR, default the user cache folder; 'off' disables)\n"
       "  --single-tu          compile the runtime and the program as one translation unit\n"
       "  -X <flag>            pass an extra flag to the C compiler\n"
       "  -q                   suppress compiler warnings\n"
       "  -v                   print the commands being run\n";
}

// Command-line text that ends up inside the program: UTF-8 also where the system code page is another one
static std::string utf8Arg(const std::string &s) {
#ifdef _WIN32
  int n = MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), nullptr, 0);
  std::wstring w((size_t)n, L'\0');
  MultiByteToWideChar(CP_ACP, 0, s.data(), (int)s.size(), w.data(), n);
  int m = WideCharToMultiByte(CP_UTF8, 0, w.data(), n, nullptr, 0, nullptr, nullptr);
  std::string r((size_t)m, '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), n, r.data(), m, nullptr, nullptr);
  return r;
#else
  return s;
#endif
}

static Options parseArgs(int argc, char **argv) {
  Options o;
  int i = 1;
  if (i < argc) {
    std::string a = argv[1];
    if (a == "build" || a == "run" || a == "emit-c" || a == "check" || a == "targets" || a == "doctor" ||
        a == "version" || a == "help") {
      o.cmd = a;
      i++;
    }
  }
  if (o.cmd == "emit-c") o.emitC = true;
  for (; i < argc; i++) {
    std::string a = argv[i];
    auto need = [&](const char *what) -> std::string {
      if (i + 1 >= argc) throw std::runtime_error(std::string("missing argument for ") + what);
      return argv[++i];
    };
    if (a == "--") {
      for (i++; i < argc; i++) o.runArgs.push_back(argv[i]);
      break;
    } else if (a == "-o") o.output = need("-o");
    else if (a == "-t" || a == "--target") o.targets.push_back(need("--target"));
    else if (a.rfind("--target=", 0) == 0) o.targets.push_back(a.substr(9));
    else if (a == "-O0" || a == "-O1" || a == "-O2" || a == "-O3" || a == "-Os" || a == "-Oz") o.opt = a;
    else if (a == "-I") o.includes.push_back(need("-I"));
    else if (a.rfind("-I", 0) == 0 && a.size() > 2) o.includes.push_back(a.substr(2));
    else if (a == "--cc") o.cc = need("--cc");
    else if (a.rfind("--cc=", 0) == 0) o.cc = a.substr(5);
    else if (a == "--cpu") {
      std::string c = need("--cpu");
      o.nativeCpu = (c == "native");
    } else if (a == "--emit-c") o.emitC = true;
    else if (a == "--dynamic") o.dynamic = true;
    else if (a == "--static") o.dynamic = false;
    else if (a == "--gui") o.gui = 1;
    else if (a == "--no-gui") o.gui = 0;
    else if (a == "--windowed") o.windowed = true;
    else if (a == "--icon") o.icon = need("--icon");
    else if (a == "--manifest") o.manifest = need("--manifest");
    else if (a == "--version-info") {
      std::string kv = utf8Arg(need("--version-info"));
      size_t eq = kv.find('=');
      if (eq == std::string::npos || eq == 0) throw std::runtime_error("--version-info needs Key=Value, not '" + kv + "'");
      o.versionInfo.push_back({kv.substr(0, eq), kv.substr(eq + 1)});
    } else if (a == "--add-file") o.dataFiles.push_back(need("--add-file"));
    else if (a == "--mode") o.sciMode = std::atoi(need("--mode").c_str());
    else if (a == "-g") {
      o.debug = true;
      o.strip = false;
    } else if (a == "--no-strip") o.strip = false;
    else if (a == "--line") o.lineDirectives = true;
    else if (a == "--keep") o.keep = true;
    else if (a == "--no-harden") o.noHarden = true;
    else if (a == "--no-cache") o.noCache = true;
    else if (a == "--single-tu") o.singleTu = true;
    else if (a == "-X") o.extraCflags.push_back(need("-X"));
    else if (a == "-q") o.quiet = true;
    else if (a == "-v" || a == "--verbose") gVerbose = true;
    else if (a == "-h" || a == "--help") o.cmd = "help";
    else if (a == "--version") o.cmd = "version";
    else if (!a.empty() && a[0] == '-') throw std::runtime_error("unknown option '" + a + "' (see octc help)");
    else if (o.cmd == "run" && !o.inputs.empty()) {
      for (; i < argc; i++) o.runArgs.push_back(argv[i]);
      break;
    } else o.inputs.push_back(a);
  }
  return o;
}

// ---------------------------------------------------------------- toolchains
struct Toolchain {
  std::string kind;  // zig, clang, gcc, msvc
  std::string exe;
};

static Toolchain classify(const std::string &exe) {
  std::string base = fs::path(exe).stem().string();
  std::transform(base.begin(), base.end(), base.begin(), ::tolower);
  Toolchain t;
  t.exe = exe;
  if (base == "zig") t.kind = "zig";
  else if (base == "cl") t.kind = "msvc";
  else if (base.find("clang") != std::string::npos) t.kind = "clang";
  else t.kind = "gcc";
  return t;
}

static fs::path cacheDir(const Options &o);

static void ensureZigCacheEnv(const fs::path &cacheRoot) {
  fs::path zc = cacheRoot.empty() ? (fs::temp_directory_path() / "octc-zig-cache") : (cacheRoot / "zig-cache");
  std::error_code ec;
  fs::create_directories(zc, ec);
  std::string s = zc.string();
#ifdef _WIN32
  if (!std::getenv("ZIG_GLOBAL_CACHE_DIR")) _putenv_s("ZIG_GLOBAL_CACHE_DIR", s.c_str());
  if (!std::getenv("ZIG_LOCAL_CACHE_DIR")) _putenv_s("ZIG_LOCAL_CACHE_DIR", s.c_str());
#else
  if (!std::getenv("ZIG_GLOBAL_CACHE_DIR")) setenv("ZIG_GLOBAL_CACHE_DIR", s.c_str(), 0);
  if (!std::getenv("ZIG_LOCAL_CACHE_DIR")) setenv("ZIG_LOCAL_CACHE_DIR", s.c_str(), 0);
#endif
}

static Toolchain findToolchain(const Options &o, bool cross) {
  std::vector<std::string> cands;
  bool wantBundled = false;
  if (!o.cc.empty()) {
    std::string c = o.cc;
    std::string lc = c;
    std::transform(lc.begin(), lc.end(), lc.begin(), ::tolower);
    if (lc == "bundled" || lc == "embedded") {
      wantBundled = true;
    } else {
      if (lc == "msvc") c = "cl";  // toolchain kind accepted as a compiler name
      cands.push_back(c);
    }
  } else {
    if (const char *e = std::getenv("OCTC_CC")) {
      std::string es = e, les = es;
      std::transform(les.begin(), les.end(), les.begin(), ::tolower);
      if (les == "bundled" || les == "embedded") wantBundled = true;
      else cands.push_back(es);
    }
    if (cands.empty() && !wantBundled && hasEmbeddedToolchain()) {
      wantBundled = true;
    }
    if (!wantBundled) {
      if (cross) cands.push_back("zig");
      else {
#ifdef _WIN32
        cands.insert(cands.end(), {"zig", "clang", "gcc", "cl"});  // `cc` is rarely a C compiler on Windows
#else
        cands.insert(cands.end(), {"zig", "clang", "gcc", "cc"});
#endif
      }
    }
  }
  if (wantBundled) {
    fs::path cr = cacheDir(o);
    std::string bundled = ensureEmbeddedToolchain(cr, o.quiet, gVerbose);
    if (!bundled.empty()) {
      ensureZigCacheEnv(cr);
      Toolchain t;
      t.kind = "zig";
      t.exe = bundled;
      return t;
    }
    if (!o.cc.empty()) throw std::runtime_error("this octc build does not contain an embedded C11 toolchain");
  }
  for (auto &c : cands) {
    std::string p = findExe(c);
    if (!p.empty()) {
      Toolchain t = classify(p);
      if (cross && t.kind != "zig" && t.kind != "clang") continue;
      return t;
    }
  }
  return {};
}

static fs::path makeTempDir();

// Can the system's gcc or clang link a static program that loads at a random address? Old compilers and some C
// libraries (Debian's for armhf) cannot.
static bool linksStaticPie(const Toolchain &tc) {
  fs::path dir = makeTempDir();
  int rc = runCommand({"/bin/sh", "-c", "echo 'int main(void) { return 0; }' | \"$1\" -x c -fPIE -static-pie - -o \"$2\" 2>/dev/null",
                       "sh", tc.exe, (dir / "t").string()});
  std::error_code ec;
  fs::remove_all(dir, ec);
  return rc == 0;
}

// Compile one C file to an object (objOnly), or compile and link `inputs` (C files and objects) into `out`.
static std::vector<std::string> compileCommand(const Toolchain &tc, const Options &o, std::string triple,
                                               const std::vector<fs::path> &inputs, const fs::path &out,
                                               bool objOnly = false) {
  std::vector<std::string> c;
  bool win = triple.empty() ? hostOS() == "windows" : tripleIsWindows(triple);
  if (tc.kind == "msvc") {
    c = {tc.exe, "/nologo", "/std:c11", o.dynamic ? "/MD" : "/MT", "/w"};
    if (!o.noHarden) c.push_back("/guard:cf");
    if (objOnly) {
      c.push_back("/c");
      c.push_back("/Fo:" + out.string());
    } else {
      c.push_back("/Fe:" + out.string());
      c.push_back("/Fo:" + (out.string() + ".obj"));
    }
    c.push_back(o.opt == "-O0" ? "/Od" : (o.opt == "-Os" || o.opt == "-Oz" ? "/O1" : "/O2"));
    if (o.debug) c.push_back("/Zi");
    for (auto &x : o.extraCflags) c.push_back(x);
    for (auto &f : inputs) c.push_back(f.string());
    if (objOnly) return c;
    if (o.usesGui) {
      c.push_back("user32.lib");
      c.push_back("gdi32.lib");
    }
    if (!o.noHarden || o.windowed) c.push_back("/link");
    if (!o.noHarden) c.push_back("/guard:cf");
    if (o.windowed) {
      c.push_back("/SUBSYSTEM:WINDOWS");
      c.push_back("/ENTRY:mainCRTStartup");
    }
    return c;
  }
  if (tc.kind == "zig") c = {tc.exe, "cc"};
  else c = {tc.exe};
  bool isNativeTarget = triple.empty();
  // Zig treats "native OS + -mcpu=baseline" as a foreign target and then links no libSystem on
  // macOS; naming the macOS triple explicitly makes it use its bundled libSystem stubs.
  if (tc.kind == "zig" && triple.empty() && hostOS() == "macos" && !o.nativeCpu)
    triple = std::string(hostArchIsArm() ? "aarch64" : "x86_64") + "-macos";
  // Zig's bundled glibc only ships dynamic stubs (cannot -static link); target musl when
  // building static native Linux executables with Zig so builds work on any Linux distro
  // regardless of host glibc version or installed -dev packages.
  if (tc.kind == "zig" && triple.empty() && hostOS() == "linux" && !o.dynamic) {
    const char *mt = hostLinuxMuslTriple();
    if (mt && *mt) triple = mt;
  }
  if (!triple.empty()) {
    c.push_back("-target");
    c.push_back(triple);
  }
  if (tc.kind == "zig") c.push_back(o.nativeCpu && isNativeTarget ? "-mcpu=native" : "-mcpu=baseline");
  else if (o.nativeCpu) c.push_back("-march=native");
  c.push_back("-std=c11");
  c.push_back(o.opt);
  c.push_back("-w");
  c.push_back("-Werror=implicit-function-declaration");  // an undeclared call would truncate pointers
  c.push_back("-fno-strict-aliasing");
  c.push_back("-ffp-contract=off");  // same rounding on CPUs with fused multiply-add (ARM, --cpu native)
  if (!o.noHarden) {
    c.push_back("-fstack-protector-strong");
    c.push_back("-DOC_HARDENED=1");  // Zig 0.15 leaves the flag above out of its cache key and would reuse other objects
  }
  // a static Linux program that loads at a random address, like the programs of the other systems
  bool pie = !o.noHarden && !o.dynamic && (triple.empty() ? hostOS() == "linux" : triple.find("linux") != std::string::npos);
  if (pie) c.push_back("-fPIE");
  if (o.debug) c.push_back("-g");
  if (objOnly) {
    if (tc.kind == "clang" && win && !o.dynamic) c.push_back("-fms-runtime-lib=static");
    for (auto &x : o.extraCflags) c.push_back(x);
    c.push_back("-c");
    for (auto &f : inputs) c.push_back(f.string());
    c.push_back("-o");
    c.push_back(out.string());
    return c;
  }
  if (o.strip && !o.debug && !(hostOS() == "macos" && triple.empty())) c.push_back("-s");
  if (!o.dynamic) {
    if (tc.kind == "zig") {
      if (triple.find("linux") != std::string::npos || (triple.empty() && hostOS() == "linux")) c.push_back("-static");
      if (pie) c.push_back("-pie");
    } else if (tc.kind == "clang" && win) {
      c.push_back("-fms-runtime-lib=static");
    } else if (hostOS() == "linux" || (win && tc.kind == "gcc")) {
      c.push_back(pie && !win && linksStaticPie(tc) ? "-static-pie" : "-static");
    }
  }
  for (auto &x : o.extraCflags) c.push_back(x);
  for (auto &f : inputs) c.push_back(f.string());
  c.push_back("-o");
  c.push_back(out.string());
  if (!win) c.push_back("-lm");
  if (win && o.usesGui) {
    c.push_back("-luser32");
    c.push_back("-lgdi32");
  }
  if (win && o.windowed) {
    if (tc.kind == "clang" && triple.empty()) c.push_back("-Wl,/SUBSYSTEM:WINDOWS,/ENTRY:mainCRTStartup");
    else if (tc.kind == "zig") c.push_back("-Wl,--subsystem,windows");  // zig cc accepts -mwindows and ignores it
    else c.push_back("-mwindows");
  }
  return c;
}

// ---------------------------------------------------------------- compile pipeline
static Program loadProgram(const Options &o) {
  Program prog;
  std::vector<std::string> libDirs;
  prog.scilab = isScilabPath(o.inputs[0]);
  for (size_t i = 0; i < o.inputs.size(); i++) {
    fs::path p = o.inputs[i];
    std::string src = readFile(p);
    if (isScilabPath(p.string()) != prog.scilab) throw std::runtime_error("Octave and Scilab files cannot be mixed in one program");
    SourceFile sf = prog.scilab ? parseScilabFile(p.string(), src, (int)i, &libDirs) : parseFile(p.string(), src, (int)i);
    // a file inside +pkg folders belongs to that package; its parent directory joins the search path
    fs::path d = fs::absolute(p).parent_path();
    std::string pkg;
    while (!d.empty() && d.filename().string().size() > 1 && d.filename().string()[0] == '+') {
      pkg = d.filename().string().substr(1) + (pkg.empty() ? "" : ".") + pkg;
      d = d.parent_path();
    }
    if (!pkg.empty()) {
      sf.pkg = pkg;
      prog.searchPath.push_back(d.string());
    }
    prog.files.push_back(std::move(sf));
  }
  // getd(folder) / genlib(name, folder): every .sci file of the folder joins the program
  for (size_t k = 0; k < libDirs.size(); k++) {
    std::error_code ec;
    std::vector<fs::path> found;
    for (auto &it : fs::directory_iterator(libDirs[k], ec))
      if (it.path().extension() == ".sci") found.push_back(it.path());
    std::sort(found.begin(), found.end());
    for (auto &p : found) {
      bool have = false;
      for (auto &f : prog.files) have |= fs::equivalent(f.path, p, ec);
      if (!have) prog.files.push_back(parseScilabFile(p.string(), readFile(p), (int)prog.files.size(), &libDirs));
    }
  }
  prog.entryFile = 0;
  fs::path dir = fs::absolute(fs::path(o.inputs[0])).parent_path();
  prog.searchPath.push_back(dir.string());
  for (auto &d : o.includes) prog.searchPath.push_back(d);
  if (const char *e = std::getenv("OCTC_PATH")) {
#ifdef _WIN32
    const char sep = ';';
#else
    const char sep = ':';
#endif
    std::string s = e;
    size_t st = 0;
    while (st <= s.size()) {
      size_t en = s.find(sep, st);
      if (en == std::string::npos) en = s.size();
      if (en > st) prog.searchPath.push_back(s.substr(st, en - st));
      st = en + 1;
    }
  }
  return prog;
}

// --add-file FILE[=NAME]: contents of FILE under NAME, by default its path relative to the main program's folder
// (just the file name when it lies outside)
static void loadDataFiles(const Options &o, Program &prog) {
  for (auto &spec : o.dataFiles) {
    std::error_code ec;
    std::string file = spec, name;
    size_t eq = spec.rfind('=');
    if (eq != std::string::npos && !fs::exists(spec, ec)) {
      file = spec.substr(0, eq);
      name = fs::path(spec.substr(eq + 1)).lexically_normal().generic_string();
    }
    if (!fs::is_regular_file(file, ec)) throw std::runtime_error("--add-file: no file '" + file + "'");
    if (name.empty()) {
      fs::path base = fs::absolute(fs::path(o.inputs[0])).parent_path().lexically_normal();
      name = fs::absolute(file).lexically_normal().lexically_relative(base).generic_string();
      if (name.empty() || name.rfind("..", 0) == 0) name = fs::path(file).filename().string();
    }
    if (fs::path(name).is_absolute() || name.rfind("..", 0) == 0)
      throw std::runtime_error("--add-file: '" + name + "' is not a name inside the program's folder");
    std::ifstream in(file, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    prog.dataFiles.push_back({utf8Arg(name), ss.str()});
  }
}

static fs::path makeTempDir() {
  std::random_device rd;
  std::mt19937_64 g(rd() ^ (uint64_t)std::chrono::steady_clock::now().time_since_epoch().count());
  for (int k = 0; k < 100; k++) {
    fs::path p = fs::temp_directory_path() / ("octc-" + std::to_string(g() % 100000000ULL));
    std::error_code ec;
    if (fs::create_directory(p, ec)) return p;
  }
  throw std::runtime_error("cannot create a temporary directory");
}

// ---------------------------------------------------------------- runtime object cache
// The runtime is the same for every program (one variant with and one without the GUI), so it is compiled
// once per compiler, flag set and target and kept as an object file; each build then compiles only the
// program's own C code and links. OCTC_CACHE_DIR picks the directory; "off" (or --no-cache) disables it.
static fs::path cacheDir(const Options &o) {
  if (o.noCache) return {};
  const char *e = std::getenv("OCTC_CACHE_DIR");
  fs::path d;
  if (e && *e) {
    std::string s = e;
    if (s == "off" || s == "0" || s == "none") return {};
    d = s;
  } else {
#ifdef _WIN32
    if (const char *l = std::getenv("LOCALAPPDATA")) d = fs::path(l) / "octc" / "cache";
#else
    const char *x = std::getenv("XDG_CACHE_HOME"), *h = std::getenv("HOME");
    if (hostOS() == "macos" && h) d = fs::path(h) / "Library" / "Caches" / "octc";
    else if (x && *x) d = fs::path(x) / "octc";
    else if (h) d = fs::path(h) / ".cache" / "octc";
#endif
  }
  if (d.empty()) return {};
  std::error_code ec;
  fs::create_directories(d, ec);
  if (!fs::is_directory(d, ec)) return {};
  return d;
}

static uint64_t fnv1a(uint64_t h, const std::string &s) {
  for (unsigned char ch : s) {
    h ^= ch;
    h *= 1099511628211ULL;
  }
  return h;
}

// Object file of the runtime part `rtsrc` for this toolchain/target/flags: from the cache when present,
// otherwise compiled (into the cache, or into tmp when caching is off). Empty path on failure.
static fs::path runtimeObject(const Toolchain &tc, const Options &o, const std::string &triple, const std::string &rtsrc,
                              const fs::path &tmp) {
  const char *ext = tc.kind == "msvc" ? ".obj" : ".o";
  std::vector<std::string> proto = compileCommand(tc, o, triple, {fs::path("octrt.c")}, fs::path("octrt.o"), true);
  uint64_t h = fnv1a(1469598103934665603ULL, rtsrc);
  for (auto &a : proto) h = fnv1a(h, a + '\x1f');
  std::error_code ec;
  auto sz = fs::file_size(tc.exe, ec);
  h = fnv1a(h, std::to_string(ec ? 0 : (unsigned long long)sz));
  auto mt = fs::last_write_time(tc.exe, ec);
  h = fnv1a(h, std::to_string(ec ? 0 : (long long)mt.time_since_epoch().count()));
  char hex[17];
  snprintf(hex, sizeof hex, "%016llx", (unsigned long long)h);
  fs::path dir = cacheDir(o);
  fs::path cached = dir.empty() ? fs::path() : dir / (std::string("octrt-") + hex + ext);
  if (!cached.empty() && fs::exists(cached, ec)) {
    if (gVerbose) std::cerr << "octc: runtime object from cache " << cached.string() << "\n";
    return cached;
  }
  fs::path src = tmp / "octrt.c", obj = tmp / (std::string("octrt-") + hex + ext);
  writeFile(src, rtsrc);
  if (!o.quiet && !dir.empty())
    std::cerr << "octc: compiling the runtime for " << (triple.empty() ? "this host" : triple)
              << " (once; cached for later builds)\n";
  if (runCommand(compileCommand(tc, o, triple, {src}, obj, true)) != 0) return {};
  if (cached.empty()) return obj;
  fs::path part = dir / (std::string("octrt-") + hex + "-" + fs::path(tmp).filename().string() + ext);
  fs::copy_file(obj, part, fs::copy_options::overwrite_existing, ec);
  if (!ec) fs::rename(part, cached, ec);  // atomic publish; a concurrent build may have won the race
  if (ec) fs::remove(part, ec);
  return fs::exists(cached, ec) ? cached : obj;
}

static int cmdDoctor() {
  std::cout << "octc " OCTC_VERSION " on " << hostOS() << "\n\nC toolchains:\n";
  bool bundled = hasEmbeddedToolchain();
  bool any = bundled, zig = bundled;
  std::cout << "  bundled  " << (bundled ? "embedded C11 backend (self-contained)" : "-") << "\n";
  for (const char *c : {"zig", "clang", "gcc", "cc", "cl"}) {
    std::string p = findExe(c);
    std::cout << "  " << c << std::string(8 - std::strlen(c), ' ') << (p.empty() ? "-" : p) << "\n";
    if (!p.empty()) any = true;
    if (!p.empty() && std::string(c) == "zig") zig = true;
  }
  if (const char *e = std::getenv("OCTC_CC")) std::cout << "  OCTC_CC=" << e << "\n";
  std::cout << "\n";
  if (bundled)
    std::cout << "Bundled C11 backend embedded: native builds and cross-compilation work with zero external compilers.\n";
  else if (zig)
    std::cout << "Zig found: native builds and cross-compilation to every target are available.\n";
  else if (any)
    std::cout << "Native builds are available. Install Zig (https://ziglang.org/download) to cross-compile\n"
                 "to other operating systems and architectures.\n";
  else
    std::cout << "No C toolchain found. Install Zig (a single portable download) or clang/gcc.\n"
                 "You can still use `octc emit-c` and compile the C file anywhere.\n";
  return any ? 0 : 3;
}

static int cmdTargets() {
  std::cout << "Cross-compilation targets (require Zig):\n\n";
  for (auto &t : kTargets) {
    std::string n = t.name;
    std::cout << "  " << n << std::string(20 - n.size(), ' ') << t.triple << std::string(26 - std::strlen(t.triple), ' ')
              << t.desc << "\n";
  }
  std::cout << "\n  all                 ";
  for (auto *a : kAllTargets) std::cout << a << " ";
  std::cout << "\n\nAny other Zig target triple is accepted as well. Executables use the baseline ISA of each\n"
               "architecture (no vendor-specific extensions), so they run on any CPU of that family.\n";
  return 0;
}

static int compileAndBuild(Options &o, fs::path *builtOut) {
  if (o.inputs.empty()) throw std::runtime_error("no input files (see octc help)");
  gDiag.quiet = o.quiet;
  Program prog = loadProgram(o);
  loadDataFiles(o, prog);
  PeResources res;
  if (!o.icon.empty()) res.icon = readFile(o.icon);
  if (!o.manifest.empty()) res.manifest = readFile(o.manifest);
  res.version = o.versionInfo;
  CodegenOptions co;
  co.lineDirectives = o.lineDirectives;
  co.gui = o.gui;
  co.sciMode = o.sciMode;
  std::string csrc = generateC(prog, co);
  o.usesGui = prog.usesGui;
  if (gVerbose && o.usesGui) std::cerr << "octc: graphics functions used: including the native GUI runtime\n";
  fs::path in0 = o.inputs[0];
  std::string stem = in0.stem().string();
  if (o.cmd == "check") {
    std::cout << in0.string() << ": ok (" << prog.files.size() << " file(s))\n";
    return 0;
  }
  if (o.emitC) {
    fs::path out = o.output.empty() ? fs::path(stem + ".c") : fs::path(o.output);
    writeFile(out, csrc);
    if (gVerbose) std::cerr << "wrote " << out.string() << "\n";
    return 0;
  }
  std::vector<std::string> targets = o.targets;
  if (targets.size() == 1 && targets[0] == "all") targets.assign(std::begin(kAllTargets), std::end(kAllTargets));
  bool multi = targets.size() > 1;
  if (targets.empty()) targets.push_back("");
  fs::path tmp = makeTempDir();
  fs::path cfile = tmp / (stem + ".c");
  writeFile(cfile, csrc);
  // split into the program-independent runtime and the program (runtime header + compiled code)
  std::string rtsrc, progsrc;
  {
    const std::string pmark = "/* ======================= compiled program ======================= */";
    const std::string cmark = "/* ---- octrt_core.c ---- */";
    size_t pi = csrc.find(pmark), ci = csrc.find(cmark);
    if (pi != std::string::npos && ci != std::string::npos && ci < pi && !o.singleTu) {
      rtsrc = csrc.substr(0, pi);
      progsrc = csrc.substr(0, ci) + "\n" + csrc.substr(pi);
    }
  }
  fs::path pfile = tmp / (stem + "_main.c");
  if (!progsrc.empty()) writeFile(pfile, progsrc);
  if (o.keep) {
    fs::path keepPath = (o.output.empty() ? fs::path(stem) : fs::path(o.output)).replace_extension(".c");
    writeFile(keepPath, csrc);
  }
  int rc = 0;
  for (auto &t : targets) {
    std::string triple = t.empty() ? "" : tripleFor(t);
    Toolchain tc = findToolchain(o, !triple.empty());
    if (tc.exe.empty()) {
      std::error_code ec;
      fs::remove_all(tmp, ec);
      if (!triple.empty())
        throw std::runtime_error("cross-compiling to '" + t +
                                 "' needs Zig on PATH (https://ziglang.org/download), or pass --cc clang with a "
                                 "matching sysroot; `octc emit-c` produces C you can build elsewhere");
      throw std::runtime_error("no C toolchain found; install Zig or clang/gcc (see `octc doctor`)");
    }
    bool win = triple.empty() ? hostOS() == "windows" : tripleIsWindows(triple);
    fs::path out;
    if (!o.output.empty() && !multi) out = o.output;
    else if (multi) out = (o.output.empty() ? stem : o.output) + "-" + t;
    else out = stem;
    if (win && out.extension() != ".exe") out += ".exe";
    if (out.has_parent_path()) {
      std::error_code dec;
      fs::create_directories(out.parent_path(), dec);  // -o dist/App creates dist/
    }
    std::vector<fs::path> inputs = {cfile};
    if (!progsrc.empty()) {
      fs::path rto = runtimeObject(tc, o, triple, rtsrc, tmp);
      if (!rto.empty()) inputs = {pfile, rto};  // else: fall back to the single translation unit
    }
    if (win) {
      uint16_t machine = inputs.size() > 1 ? coffMachine(readFile(inputs[1])) : 0;  // what this compiler builds for
      if (!machine) machine = windowsMachine(triple);
      fs::path rs = tmp / (tc.kind == "msvc" ? "resources.obj" : "resources.o");
      writeFile(rs, resourceObject(machine, res));
      inputs.push_back(rs);
    }
    std::vector<std::string> cmd = compileCommand(tc, o, triple, inputs, out);
    int r = runCommand(cmd);
    if (r != 0) {
      std::cerr << "octc: C compilation failed for " << (t.empty() ? "host" : t) << " (exit " << r << ")";
      if (!gVerbose) std::cerr << "; rerun with -v to see the command";
      std::cerr << "\n";
      rc = 4;
      continue;
    }
    std::error_code ec;
    fs::remove(out.string() + ".obj", ec);
    if (builtOut) *builtOut = out;
    if (!o.quiet && o.cmd != "run") std::cerr << "octc: wrote " << out.string() << "\n";
  }
  std::error_code ec;
  fs::remove_all(tmp, ec);
  return rc;
}

static int octcMain(int argc, char **argv) {
  Options o;
  try {
    o = parseArgs(argc, argv);
  } catch (std::exception &e) {
    std::cerr << "octc: " << e.what() << "\n";
    return 2;
  }
  if (o.cmd == "help" || (argc < 2)) {
    usage(std::cout);
    return argc < 2 ? 2 : 0;
  }
  if (o.cmd == "version") {
    std::cout << "octc " OCTC_VERSION " (GNU Octave and Scilab languages, C11 backend; host " << hostOS() << ")\n";
    return 0;
  }
  if (o.cmd == "doctor") return cmdDoctor();
  if (o.cmd == "targets") return cmdTargets();
  try {
    if (o.cmd == "run") {
      Options b = o;
      fs::path tmp = makeTempDir();
      std::string stem = fs::path(o.inputs.empty() ? "a" : o.inputs[0]).stem().string();
      b.output = (tmp / stem).string();
      b.targets.clear();
      fs::path out;
      int rc = compileAndBuild(b, &out);
      if (rc != 0) return rc;
      std::vector<std::string> cmd = {fs::absolute(out).string()};
      for (auto &a : o.runArgs) cmd.push_back(a);
      int r = runCommand(cmd);
      std::error_code ec;
      fs::remove_all(tmp, ec);
      return r;
    }
    return compileAndBuild(o, nullptr);
  } catch (CompileError &e) {
    std::cerr << e.file << ":" << e.line << ":" << e.col << ": error: " << e.what() << "\n";
    return 1;
  } catch (std::exception &e) {
    std::cerr << "octc: error: " << e.what() << "\n";
    return 1;
  }
}

// The compiler walks the syntax tree recursively, and generated programs hold sums of thousands of terms:
// run it on a thread with a large stack (address space only, memory is used as the stack grows).
struct MainArgs {
  int argc;
  char **argv;
  int result;
};
#ifdef _WIN32
static DWORD WINAPI mainThread(void *p) {
  MainArgs *a = static_cast<MainArgs *>(p);
  a->result = octcMain(a->argc, a->argv);
  return 0;
}
#else
static void *mainThread(void *p) {
  MainArgs *a = static_cast<MainArgs *>(p);
  a->result = octcMain(a->argc, a->argv);
  return nullptr;
}
#endif

int main(int argc, char **argv) {
  const size_t stack = sizeof(void *) == 8 ? size_t(256) << 20 : size_t(64) << 20;
  MainArgs a{argc, argv, 0};
#ifdef _WIN32
  HANDLE h = CreateThread(nullptr, stack, mainThread, &a, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
  if (!h) return octcMain(argc, argv);
  WaitForSingleObject(h, INFINITE);
  CloseHandle(h);
#else
  pthread_attr_t at;
  pthread_t th;
  pthread_attr_init(&at);
  if (pthread_attr_setstacksize(&at, stack) != 0 || pthread_create(&th, &at, mainThread, &a) != 0) return octcMain(argc, argv);
  pthread_join(th, nullptr);
#endif
  return a.result;
}

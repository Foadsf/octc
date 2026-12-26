// SPDX-License-Identifier: MIT
// Self-contained reader/extractor for an embedded C11 toolchain payload ("OCTCTC01").
// Payload storage:
//   - macOS Mach-O: section (__DATA, __octc_tc) (-Wl,-sectcreate, or .incbin when cross-built)
//   - Linux ELF / Windows PE (and macOS fallback): payload appended to executable + 40-byte footer:
//       [0..7]   "OCTCTC01"
//       [8..15]  uint64_t payloadOffset (LE)
//       [16..23] uint64_t payloadSize   (LE)
//       [24..31] uint64_t payloadHash   (LE)
//       [32..39] "10CTCTCO"
// Payload layout:
//   [0..7]   "OCTCTC01"
//   [8..15]  uint64_t payloadHash (LE)
//   [16..19] uint32_t numChunks   (LE)
//   Followed by `numChunks` chunks:
//     uint32_t compLen (LE), uint32_t rawLen (LE), uint32_t crc32 (LE), bytes[compLen]
//     (compLen == rawLen => stored raw; else raw-deflate compressed, RFC 1951)
// Decompressed stream layout:
//   Repeated until kind == 0:
//     uint8_t  kind     (0=EOF, 1=file, 2=executable, 3=symlink)
//     uint16_t pathLen  (LE)
//     char     path[pathLen]  (relative POSIX path, no "..", no leading '/')
//     uint64_t dataLen  (LE)
//     uint8_t  data[dataLen]

#include "toolchain_bundle.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <process.h>
#include <windows.h>
#else
#include <sys/stat.h>
#include <unistd.h>
#endif

#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
// Declared here because Zig's macOS headers have neither <mach-o/getsect.h> nor <mach-o/ldsyms.h>.
extern "C" uint8_t *getsectiondata(const struct mach_header_64 *, const char *, const char *, unsigned long *);
extern "C" const struct mach_header_64 _mh_execute_header;
#endif

namespace fs = std::filesystem;

namespace octc {
namespace {

static constexpr char kMagic1[8] = {'O', 'C', 'T', 'C', 'T', 'C', '0', '1'};
static constexpr char kMagic2[8] = {'1', '0', 'C', 'T', 'C', 'T', 'C', 'O'};
static constexpr size_t kFooterSize = 40;
static constexpr uint32_t kMaxChunkRaw = 64u * 1024u * 1024u;

static uint16_t rd16(const uint8_t *p) {
  return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}
static uint32_t rd32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint64_t rd64(const uint8_t *p) {
  return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

// ---- CRC-32 (IEEE 802.3) ----
static uint32_t tcCrc32(const uint8_t *p, size_t n) {
  static uint32_t tab[256];
  static bool ready = false;
  if (!ready) {
    for (uint32_t j = 0; j < 256; j++) {
      uint32_t c = j;
      for (int k = 0; k < 8; k++) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
      tab[j] = c;
    }
    ready = true;
  }
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) crc = tab[(crc ^ p[i]) & 0xFFu] ^ (crc >> 8);
  return ~crc;
}

// ---- Self-contained RFC 1951 raw deflate decompressor ----
struct InflState {
  const uint8_t *in;
  size_t len, pos;
  uint64_t bitbuf;
  int bitcnt;
  uint8_t *out;
  size_t outPos;
  size_t maxOut;
};

static constexpr int kFastBits = 10;
static constexpr int kFastSize = 1 << kFastBits;
static constexpr uint64_t kFastMask = (uint64_t)(kFastSize - 1);

struct Huff {
  int16_t count[16];
  int16_t symbol[288];
  uint16_t fast[kFastSize];  // (len << 10) | sym for 1 <= len <= kFastBits, else 0
};

static inline void inflRefill(InflState *s) {
  while (s->bitcnt <= 56 && s->pos < s->len) {
    s->bitbuf |= (uint64_t)s->in[s->pos++] << s->bitcnt;
    s->bitcnt += 8;
  }
}

static inline int inflBits(InflState *s, int need) {
  if (need == 0) return 0;
  if (s->bitcnt < need) inflRefill(s);
  if (s->bitcnt < need) return -1;
  int v = (int)(s->bitbuf & ((1ull << need) - 1ull));
  s->bitbuf >>= need;
  s->bitcnt -= need;
  return v;
}

static inline int inflDecode(InflState *s, const Huff *h) {
  if (s->bitcnt < 15) inflRefill(s);
  uint16_t e = h->fast[s->bitbuf & kFastMask];
  if (e != 0) {
    int len = e >> 10;
    if (len <= s->bitcnt) {
      s->bitbuf >>= len;
      s->bitcnt -= len;
      return (int)(e & 0x3FFu);
    }
  }
  int code = 0, first = 0, index = 0;
  for (int len = 1; len <= 15; len++) {
    int b = inflBits(s, 1);
    if (b < 0) return -1;
    code |= b;
    int count = h->count[len];
    if (code - count < first) return h->symbol[index + (code - first)];
    index += count;
    first += count;
    first <<= 1;
    code <<= 1;
  }
  return -2;
}

static int inflConstruct(Huff *h, const int16_t *lengths, int n) {
  int16_t offs[16];
  for (int len = 0; len <= 15; len++) h->count[len] = 0;
  std::memset(h->fast, 0, sizeof h->fast);
  for (int sym = 0; sym < n; sym++) h->count[lengths[sym]]++;
  if (h->count[0] == n) return 0;
  int left = 1;
  for (int len = 1; len <= 15; len++) {
    left <<= 1;
    left -= h->count[len];
    if (left < 0) return left;
  }
  offs[1] = 0;
  for (int len = 1; len < 15; len++) offs[len + 1] = (int16_t)(offs[len] + h->count[len]);
  for (int sym = 0; sym < n; sym++)
    if (lengths[sym] != 0) h->symbol[offs[lengths[sym]]++] = (int16_t)sym;
  // Populate fast lookup table for codes of length 1..kFastBits.
  int code = 0, idx = 0;
  for (int len = 1; len <= kFastBits; len++) {
    int cnt = h->count[len];
    for (int i = 0; i < cnt; i++) {
      uint16_t sym = (uint16_t)h->symbol[idx++];
      int rev = 0;
      for (int b = 0; b < len; b++) rev = (rev << 1) | ((code >> b) & 1);
      uint16_t entry = (uint16_t)((len << 10) | sym);
      int step = 1 << len;
      for (int slot = rev; slot < kFastSize; slot += step) h->fast[slot] = entry;
      code++;
    }
    code <<= 1;
  }
  return left;
}

static int inflCodes(InflState *s, const Huff *lcode, const Huff *dcode) {
  static const int16_t lens[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                   31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
  static const int16_t lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                   2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
  static const int16_t dists[30] = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                    33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
  static const int16_t dext[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                   6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
  uint8_t *out = s->out;
  size_t outPos = s->outPos;
  const size_t maxOut = s->maxOut;
  for (;;) {
    int sym = inflDecode(s, lcode);
    if (sym < 0) { s->outPos = outPos; return sym; }
    if (sym < 256) {
      if (outPos >= maxOut) { s->outPos = outPos; return -30; }
      out[outPos++] = (uint8_t)sym;
    } else if (sym == 256) {
      s->outPos = outPos;
      return 0;
    } else {
      sym -= 257;
      if (sym >= 29) { s->outPos = outPos; return -3; }
      int eb = inflBits(s, lext[sym]);
      if (eb < 0) { s->outPos = outPos; return -1; }
      size_t len = (size_t)(lens[sym] + eb);
      sym = inflDecode(s, dcode);
      if (sym < 0) { s->outPos = outPos; return sym; }
      if (sym >= 30) { s->outPos = outPos; return -4; }
      eb = inflBits(s, dext[sym]);
      if (eb < 0) { s->outPos = outPos; return -1; }
      size_t dist = (size_t)(dists[sym] + eb);
      if (dist > outPos) { s->outPos = outPos; return -5; }
      if (outPos + len > maxOut) { s->outPos = outPos; return -30; }
      uint8_t *dst = out + outPos;
      const uint8_t *src = dst - dist;
      if (dist >= len) {
        std::memcpy(dst, src, len);
      } else {
        for (size_t k = 0; k < len; k++) dst[k] = src[k];
      }
      outPos += len;
    }
  }
}

static bool tcInflateRaw(const uint8_t *in, size_t inLen, size_t expectedOut, std::vector<uint8_t> &out) {
  static const int16_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
  out.resize(expectedOut);
  InflState s{in, inLen, 0, 0, 0, out.data(), 0, expectedOut};
  int last = 0;
  do {
    last = inflBits(&s, 1);
    int type = inflBits(&s, 2);
    if (last < 0 || type < 0) return false;
    if (type == 0) {
      int skip = s.bitcnt & 7;
      s.bitbuf >>= skip;
      s.bitcnt -= skip;
      uint8_t hdr[4];
      for (int i = 0; i < 4; i++) {
        int b = inflBits(&s, 8);
        if (b < 0) return false;
        hdr[i] = (uint8_t)b;
      }
      uint16_t len = rd16(hdr);
      uint16_t nlen = rd16(hdr + 2);
      if ((uint16_t)(len ^ nlen) != 0xFFFFu) return false;
      if (s.outPos + len > expectedOut) return false;
      size_t rem = len;
      while (rem > 0 && s.bitcnt >= 8) {
        s.out[s.outPos++] = (uint8_t)(s.bitbuf & 0xFFu);
        s.bitbuf >>= 8;
        s.bitcnt -= 8;
        rem--;
      }
      if (s.pos + rem > s.len) return false;
      if (rem > 0) {
        std::memcpy(s.out + s.outPos, s.in + s.pos, rem);
        s.pos += rem;
        s.outPos += rem;
      }
    } else if (type == 1) {
      Huff lc, dc;
      int16_t lengths[288];
      int i = 0;
      for (; i < 144; i++) lengths[i] = 8;
      for (; i < 256; i++) lengths[i] = 9;
      for (; i < 280; i++) lengths[i] = 7;
      for (; i < 288; i++) lengths[i] = 8;
      inflConstruct(&lc, lengths, 288);
      for (i = 0; i < 30; i++) lengths[i] = 5;
      inflConstruct(&dc, lengths, 30);
      if (inflCodes(&s, &lc, &dc) != 0) return false;
    } else if (type == 2) {
      Huff cc, lc, dc;
      int16_t lengths[320];
      int nlen = inflBits(&s, 5);
      int ndist = inflBits(&s, 5);
      int ncode = inflBits(&s, 4);
      if (nlen < 0 || ndist < 0 || ncode < 0) return false;
      nlen += 257;
      ndist += 1;
      ncode += 4;
      if (nlen > 286 || ndist > 30) return false;
      for (int i = 0; i < 19; i++) lengths[i] = 0;
      for (int i = 0; i < ncode; i++) {
        int v = inflBits(&s, 3);
        if (v < 0) return false;
        lengths[order[i]] = (int16_t)v;
      }
      if (inflConstruct(&cc, lengths, 19) != 0) return false;
      int idx = 0;
      while (idx < nlen + ndist) {
        int sym = inflDecode(&s, &cc);
        if (sym < 0) return false;
        if (sym < 16) {
          lengths[idx++] = (int16_t)sym;
        } else {
          int16_t val = 0;
          int rep = 0;
          if (sym == 16) {
            if (idx == 0) return false;
            val = lengths[idx - 1];
            rep = inflBits(&s, 2);
            if (rep < 0) return false;
            rep += 3;
          } else if (sym == 17) {
            rep = inflBits(&s, 3);
            if (rep < 0) return false;
            rep += 3;
          } else {
            rep = inflBits(&s, 7);
            if (rep < 0) return false;
            rep += 11;
          }
          if (idx + rep > nlen + ndist) return false;
          while (rep--) lengths[idx++] = val;
        }
      }
      if (lengths[256] == 0) return false;
      int e1 = inflConstruct(&lc, lengths, nlen);
      if (e1 < 0 || (e1 > 0 && nlen - lc.count[0] != 1)) return false;
      int e2 = inflConstruct(&dc, lengths + nlen, ndist);
      if (e2 < 0 || (e2 > 0 && ndist - dc.count[0] != 1)) return false;
      if (inflCodes(&s, &lc, &dc) != 0) return false;
    } else {
      return false;
    }
  } while (!last);
  return s.outPos == expectedOut;
}

// ---- Locate current executable ----
static fs::path selfExePath() {
#ifdef _WIN32
  std::wstring buf(32768, L'\0');
  DWORD n = GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size());
  if (n == 0 || n >= buf.size()) return {};
  buf.resize(n);
  return fs::path(buf);
#elif defined(__APPLE__)
  uint32_t sz = 0;
  _NSGetExecutablePath(nullptr, &sz);
  std::string buf(sz + 1, '\0');
  if (_NSGetExecutablePath(buf.data(), &sz) != 0) return {};
  return fs::path(buf.c_str());
#else
  std::error_code ec;
  fs::path p = fs::read_symlink("/proc/self/exe", ec);
  return ec ? fs::path() : p;
#endif
}

struct PayloadSource {
  bool found = false;
  const uint8_t *mem = nullptr;  // non-null for macOS Mach-O section
  fs::path file;                 // non-empty for ELF/PE trailer
  uint64_t offset = 0;
  uint64_t size = 0;
  uint64_t hash = 0;
};

static PayloadSource locatePayload() {
  PayloadSource ps;
#ifdef __APPLE__
  unsigned long sectSize = 0;
  const uint8_t *sect = getsectiondata(&_mh_execute_header, "__DATA", "__octc_tc", &sectSize);
  if (sect && sectSize >= 20 && std::memcmp(sect, kMagic1, 8) == 0) {
    ps.found = true;
    ps.mem = sect;
    ps.offset = 0;
    ps.size = sectSize;
    ps.hash = rd64(sect + 8);
    return ps;
  }
#endif
  fs::path exe = selfExePath();
  if (exe.empty()) return ps;
  std::ifstream in(exe, std::ios::binary | std::ios::ate);
  if (!in) return ps;
  auto endPos = in.tellg();
  if (endPos < (std::streamoff)(kFooterSize + 20)) return ps;
  uint64_t fsz = (uint64_t)endPos;
  uint8_t foot[kFooterSize];
  in.seekg((std::streamoff)(fsz - kFooterSize), std::ios::beg);
  if (!in.read(reinterpret_cast<char *>(foot), kFooterSize)) return ps;
  if (std::memcmp(foot, kMagic1, 8) != 0 || std::memcmp(foot + 32, kMagic2, 8) != 0) return ps;
  uint64_t off = rd64(foot + 8);
  uint64_t sz = rd64(foot + 16);
  uint64_t h = rd64(foot + 24);
  if (sz < 20 || off > fsz - kFooterSize || sz != fsz - kFooterSize - off) return ps;
  uint8_t hdr[20];
  in.seekg((std::streamoff)off, std::ios::beg);
  if (!in.read(reinterpret_cast<char *>(hdr), sizeof hdr)) return ps;
  if (std::memcmp(hdr, kMagic1, 8) != 0 || rd64(hdr + 8) != h) return ps;
  ps.found = true;
  ps.file = exe;
  ps.offset = off;
  ps.size = sz;
  ps.hash = h;
  return ps;
}

// Streaming reader over the chunked-deflate payload (peak RAM = 1 chunk).
struct ChunkStream {
  const PayloadSource &ps;
  std::ifstream ifs;
  uint64_t srcPos = 0;
  uint32_t totalChunks = 0;
  uint32_t nextChunk = 0;
  std::vector<uint8_t> compBuf;
  std::vector<uint8_t> chunk;
  size_t chunkPos = 0;

  explicit ChunkStream(const PayloadSource &p) : ps(p) {
    if (!ps.mem) {
      ifs.open(ps.file, std::ios::binary);
      if (!ifs) throw std::runtime_error("cannot open octc executable to unpack bundled toolchain");
      ifs.seekg((std::streamoff)ps.offset, std::ios::beg);
    }
    uint8_t hdr[20];
    readRaw(hdr, sizeof hdr);
    if (std::memcmp(hdr, kMagic1, 8) != 0)
      throw std::runtime_error("corrupt bundled toolchain header");
    totalChunks = rd32(hdr + 16);
  }

  void readRaw(uint8_t *dst, size_t n) {
    if (srcPos + n > ps.size) throw std::runtime_error("truncated bundled toolchain payload");
    if (ps.mem) {
      std::memcpy(dst, ps.mem + srcPos, n);
    } else {
      if (!ifs.read(reinterpret_cast<char *>(dst), (std::streamsize)n))
        throw std::runtime_error("read error unpacking bundled toolchain");
    }
    srcPos += n;
  }

  void loadNextChunk() {
    if (nextChunk >= totalChunks) throw std::runtime_error("unexpected end of bundled toolchain stream");
    uint8_t chdr[12];
    readRaw(chdr, sizeof chdr);
    uint32_t compLen = rd32(chdr);
    uint32_t rawLen = rd32(chdr + 4);
    uint32_t wantCrc = rd32(chdr + 8);
    if (rawLen == 0 || rawLen > kMaxChunkRaw || compLen > kMaxChunkRaw)
      throw std::runtime_error("invalid chunk size in bundled toolchain");
    compBuf.resize(compLen);
    readRaw(compBuf.data(), compLen);
    if (compLen == rawLen) {
      chunk.swap(compBuf);
    } else {
      if (!tcInflateRaw(compBuf.data(), compLen, rawLen, chunk))
        throw std::runtime_error("decompression failed while unpacking bundled toolchain");
    }
    if (tcCrc32(chunk.data(), chunk.size()) != wantCrc)
      throw std::runtime_error("checksum mismatch while unpacking bundled toolchain");
    chunkPos = 0;
    nextChunk++;
  }

  void readBytes(uint8_t *dst, size_t n) {
    while (n > 0) {
      if (chunkPos >= chunk.size()) loadNextChunk();
      size_t avail = chunk.size() - chunkPos;
      size_t take = n < avail ? n : avail;
      std::memcpy(dst, chunk.data() + chunkPos, take);
      dst += take;
      chunkPos += take;
      n -= take;
    }
  }

  uint8_t u8() { uint8_t b; readBytes(&b, 1); return b; }
  uint16_t u16() { uint8_t b[2]; readBytes(b, 2); return rd16(b); }
  uint64_t u64() { uint8_t b[8]; readBytes(b, 8); return rd64(b); }
};

static bool isSafeRelPath(const std::string &p) {
  if (p.empty() || p[0] == '/' || p[0] == '\\') return false;
  if (p.find('\\') != std::string::npos || p.find(':') != std::string::npos) return false;
  size_t i = 0;
  while (i < p.size()) {
    size_t j = p.find('/', i);
    if (j == std::string::npos) j = p.size();
    size_t len = j - i;
    if (len == 0 || (len == 2 && p[i] == '.' && p[i + 1] == '.')) return false;
    i = j + 1;
  }
  return true;
}

static void extractPayloadTo(const PayloadSource &ps, const fs::path &destDir) {
  ChunkStream cs(ps);
  std::vector<uint8_t> ioBuf(65536);
  fs::path lastParent;
  for (;;) {
    uint8_t kind = cs.u8();
    if (kind == 0) break;
    uint16_t plen = cs.u16();
    std::string rel(plen, '\0');
    if (plen) cs.readBytes(reinterpret_cast<uint8_t *>(rel.data()), plen);
    if (!isSafeRelPath(rel))
      throw std::runtime_error("unsafe path in bundled toolchain: " + rel);
    uint64_t dlen = cs.u64();
    fs::path outPath = destDir / fs::path(rel);
    std::error_code ec;
    fs::path parent = outPath.parent_path();
    if (!parent.empty() && parent != lastParent) {
      fs::create_directories(parent, ec);
      lastParent = parent;
    }
    if (kind == 1 || kind == 2) {
      std::ofstream ofs(outPath, std::ios::binary);
      if (!ofs) throw std::runtime_error("cannot write bundled toolchain file: " + outPath.string());
      uint64_t rem = dlen;
      while (rem > 0) {
        size_t take = rem > ioBuf.size() ? ioBuf.size() : (size_t)rem;
        cs.readBytes(ioBuf.data(), take);
        ofs.write(reinterpret_cast<const char *>(ioBuf.data()), (std::streamsize)take);
        if (!ofs) throw std::runtime_error("write error unpacking bundled toolchain");
        rem -= take;
      }
      ofs.close();
#ifndef _WIN32
      if (kind == 2) chmod(outPath.c_str(), 0755);
#endif
    } else if (kind == 3) {
      if (dlen > 4096) throw std::runtime_error("invalid symlink length in bundled toolchain");
      std::string target((size_t)dlen, '\0');
      if (dlen) cs.readBytes(reinterpret_cast<uint8_t *>(target.data()), (size_t)dlen);
      fs::create_symlink(target, outPath, ec);
      if (ec) {
        // Fallback if symlinks are disallowed: copy target if it already exists relative to outPath.
        fs::path resolved = outPath.parent_path() / target;
        if (fs::exists(resolved, ec)) fs::copy_file(resolved, outPath, fs::copy_options::overwrite_existing, ec);
      }
    } else {
      throw std::runtime_error("unknown entry kind in bundled toolchain");
    }
  }
}

}  // namespace

bool hasEmbeddedToolchain() {
  static int cached = -1;
  if (cached < 0) cached = locatePayload().found ? 1 : 0;
  return cached != 0;
}

std::string ensureEmbeddedToolchain(const fs::path &cacheRoot, bool quiet, bool verbose) {
  PayloadSource ps = locatePayload();
  if (!ps.found) return {};
  fs::path base = cacheRoot;
  std::error_code ec;
  if (base.empty()) base = fs::temp_directory_path(ec) / "octc-cache";
  fs::create_directories(base, ec);
  char hex[17];
  std::snprintf(hex, sizeof hex, "%016llx", (unsigned long long)ps.hash);
  fs::path tcDir = base / (std::string("tc-") + hex);
  fs::path ready = tcDir / ".ready";
#ifdef _WIN32
  fs::path zigExe = tcDir / "zig.exe";
#else
  fs::path zigExe = tcDir / "zig";
#endif
  if (fs::exists(ready, ec) && fs::exists(zigExe, ec)) {
    if (verbose) std::cerr << "octc: using bundled C11 toolchain from " << tcDir.string() << "\n";
    return zigExe.string();
  }
  if (!quiet)
    std::cerr << "octc: unpacking bundled C11 toolchain (once; cached for later builds)\n";
  std::random_device rd;
  uint64_t r = ((uint64_t)rd() << 32) ^ (uint64_t)std::chrono::steady_clock::now().time_since_epoch().count();
#ifdef _WIN32
  int pid = _getpid();
#else
  int pid = (int)getpid();
#endif
  fs::path tmpDir = base / (std::string("tc-") + hex + ".tmp-" + std::to_string(pid) + "-" + std::to_string(r & 0xFFFFu));
  fs::create_directories(tmpDir, ec);
  try {
    extractPayloadTo(ps, tmpDir);
    std::ofstream rf(tmpDir / ".ready", std::ios::binary);
    rf << "ok\n";
    rf.close();
  } catch (...) {
    fs::remove_all(tmpDir, ec);
    throw;
  }
  fs::rename(tmpDir, tcDir, ec);
  if (ec) {
    // Another concurrent octc process may have finished extracting first.
    if (fs::exists(ready, ec) && fs::exists(zigExe, ec)) {
      fs::remove_all(tmpDir, ec);
      return zigExe.string();
    }
    // Fall back to keeping tmpDir if rename failed across filesystems.
#ifdef _WIN32
    fs::path tmpExe = tmpDir / "zig.exe";
#else
    fs::path tmpExe = tmpDir / "zig";
#endif
    if (fs::exists(tmpExe, ec)) return tmpExe.string();
    throw std::runtime_error("cannot publish bundled toolchain directory: " + tcDir.string());
  }
  return zigExe.string();
}

}  // namespace octc

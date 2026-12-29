// pe_resources.cpp - writes the .rsrc section of Windows executables without a resource compiler.
//
// The C toolchains octc drives do not share one: rc.exe belongs to MSVC, windres to MinGW, and the
// bundled Zig has neither. All their linkers take a COFF object with a ready .rsrc section, though.
//
// SPDX-License-Identifier: MIT
#include "pe_resources.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <stdexcept>

namespace octc {

const std::string &defaultManifest() {
  static const std::string m =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"
      "<assembly xmlns=\"urn:schemas-microsoft-com:asm.v1\" manifestVersion=\"1.0\">\n"
      "  <trustInfo xmlns=\"urn:schemas-microsoft-com:asm.v3\"><security><requestedPrivileges>\n"
      "    <requestedExecutionLevel level=\"asInvoker\" uiAccess=\"false\"/>\n"
      "  </requestedPrivileges></security></trustInfo>\n"
      "  <compatibility xmlns=\"urn:schemas-microsoft-com:compatibility.v1\"><application>\n"
      "    <supportedOS Id=\"{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}\"/>\n"
      "  </application></compatibility>\n"
      "  <application xmlns=\"urn:schemas-microsoft-com:asm.v3\"><windowsSettings>\n"
      "    <activeCodePage xmlns=\"http://schemas.microsoft.com/SMI/2019/WindowsSettings\">UTF-8</activeCodePage>\n"
      "    <longPathAware xmlns=\"http://schemas.microsoft.com/SMI/2016/WindowsSettings\">true</longPathAware>\n"
      "  </windowsSettings></application>\n"
      "</assembly>\n";
  return m;
}

namespace {

void put16(std::string &s, uint32_t v) {
  s += (char)(v & 255);
  s += (char)(v >> 8 & 255);
}
void put32(std::string &s, uint32_t v) {
  put16(s, v & 0xFFFF);
  put16(s, v >> 16);
}
void set16(std::string &s, size_t at, uint32_t v) {
  s[at] = (char)(v & 255);
  s[at + 1] = (char)(v >> 8 & 255);
}
void set32(std::string &s, size_t at, uint32_t v) {
  set16(s, at, v & 0xFFFF);
  set16(s, at + 2, v >> 16);
}
uint32_t get16(const std::string &s, size_t at) {
  return (uint32_t)(unsigned char)s[at] | (uint32_t)(unsigned char)s[at + 1] << 8;
}
uint32_t get32(const std::string &s, size_t at) { return get16(s, at) | get16(s, at + 2) << 16; }
void align(std::string &s, size_t n) {
  while (s.size() % n) s += '\0';
}

// UTF-8 to UTF-16LE code units; malformed bytes become U+FFFD
std::vector<uint16_t> utf16(const std::string &s) {
  std::vector<uint16_t> r;
  for (size_t i = 0; i < s.size();) {
    unsigned char c = (unsigned char)s[i];
    int n = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
    uint32_t u = n <= 0 ? c : c & (0x3F >> n);
    bool ok = n >= 0 && i + (size_t)n < s.size();
    for (int k = 1; ok && k <= n; k++) {
      unsigned char d = (unsigned char)s[i + (size_t)k];
      ok = (d & 0xC0) == 0x80;
      u = u << 6 | (d & 0x3Fu);
    }
    if (!ok) {
      r.push_back(0xFFFD);
      i++;
      continue;
    }
    i += (size_t)n + 1;
    if (u < 0x10000) r.push_back((uint16_t)u);
    else {
      r.push_back((uint16_t)(0xD800 + ((u - 0x10000) >> 10)));
      r.push_back((uint16_t)(0xDC00 + ((u - 0x10000) & 0x3FF)));
    }
  }
  return r;
}
void putWide(std::string &s, const std::string &text) {
  for (uint16_t u : utf16(text)) put16(s, u);
  put16(s, 0);
}

// "1.2.3" or "1.2.3.4" (anything after the number is ignored) as the two words of VS_FIXEDFILEINFO
std::pair<uint32_t, uint32_t> versionWords(const std::string &text) {
  uint32_t v[4] = {0, 0, 0, 0};
  const char *p = text.c_str();
  for (int k = 0; k < 4; k++) {
    char *end;
    if (*p < '0' || *p > '9') break;
    v[k] = (uint32_t)std::strtoul(p, &end, 10) & 0xFFFF;
    if (*end != '.') break;
    p = end + 1;
  }
  return {v[0] << 16 | v[1], v[2] << 16 | v[3]};
}

// One node of a VS_VERSIONINFO tree: length, value length, type, key, value, children
std::string versionNode(const std::string &key, const std::string &value, uint32_t valueLen, bool text,
                        const std::vector<std::string> &children) {
  std::string s;
  put16(s, 0);
  put16(s, valueLen);
  put16(s, text ? 1 : 0);
  putWide(s, key);
  align(s, 4);
  s += value;
  for (auto &c : children) {
    align(s, 4);
    s += c;
  }
  if (s.size() > 0xFFFF) throw std::runtime_error("version information is too long");
  set16(s, 0, (uint32_t)s.size());
  return s;
}

std::string versionResource(const std::vector<std::pair<std::string, std::string>> &version) {
  std::pair<uint32_t, uint32_t> file{0, 0}, product{0, 0};
  bool haveProduct = false;
  std::vector<std::string> strings;
  for (auto &kv : version) {
    if (kv.first == "FileVersion") file = versionWords(kv.second);
    if (kv.first == "ProductVersion") {
      product = versionWords(kv.second);
      haveProduct = true;
    }
    std::string value;
    putWide(value, kv.second);
    strings.push_back(versionNode(kv.first, value, (uint32_t)(value.size() / 2), true, {}));
  }
  if (!haveProduct) product = file;
  std::string fixed;
  for (uint32_t v : {0xFEEF04BDu, 0x00010000u, file.first, file.second, product.first, product.second, 0x3Fu, 0u,
                     0x00040004u /* VOS_NT_WINDOWS32 */, 1u /* VFT_APP */, 0u, 0u, 0u})
    put32(fixed, v);
  std::string translation;
  put16(translation, 0x0409);
  put16(translation, 1200);
  return versionNode("VS_VERSION_INFO", fixed, (uint32_t)fixed.size(), false,
                     {versionNode("StringFileInfo", "", 0, true, {versionNode("040904B0", "", 0, true, strings)}),
                      versionNode("VarFileInfo", "", 0, true, {versionNode("Translation", translation, 4, false, {})})});
}

}  // namespace

uint16_t coffMachine(const std::string &obj) {
  if (obj.size() < 20) return 0;
  uint32_t m = get16(obj, 0);
  if (m == 0 && get16(obj, 2) == 0xFFFF) m = get16(obj, 6);  // /bigobj
  return m == 0x8664 || m == 0xAA64 || m == 0x14C || m == 0x1C4 ? (uint16_t)m : 0;
}

std::string resourceObject(uint16_t machine, const PeResources &r) {
  uint16_t reloc;  // IMAGE_REL_*_ADDR32NB: 32-bit address relative to the image base
  switch (machine) {
    case 0x8664: reloc = 3; break;
    case 0xAA64: reloc = 2; break;
    case 0x14C: reloc = 7; break;
    case 0x1C4: reloc = 2; break;
    default: throw std::runtime_error("no Windows resources for this processor");
  }
  std::map<uint32_t, std::map<uint32_t, std::string>> tree;  // type -> id -> data; both sorted, as the format wants
  tree[24][1] = r.manifest.empty() ? defaultManifest() : r.manifest;  // RT_MANIFEST
  if (!r.version.empty()) tree[16][1] = versionResource(r.version);   // RT_VERSION
  if (!r.icon.empty()) {
    const std::string &ico = r.icon;
    if (ico.size() < 6 || get16(ico, 0) != 0 || get16(ico, 2) != 1) throw std::runtime_error("the icon is not an .ico file");
    uint32_t n = get16(ico, 4);
    if (n == 0 || ico.size() < 6 + 16 * (size_t)n) throw std::runtime_error("the icon file is damaged");
    std::string group = ico.substr(0, 6);
    for (uint32_t k = 0; k < n; k++) {
      size_t e = 6 + 16 * (size_t)k;
      size_t len = get32(ico, e + 8), at = get32(ico, e + 12);
      if (len == 0 || at > ico.size() || len > ico.size() - at) throw std::runtime_error("the icon file is damaged");
      tree[3][k + 1] = ico.substr(at, len);  // RT_ICON
      group += ico.substr(e, 12);
      put16(group, k + 1);
    }
    tree[14][1] = group;  // RT_GROUP_ICON
  }

  // three directory levels (type, id, language), then one data entry per resource, then the data
  size_t ids = 0;
  for (auto &t : tree) ids += t.second.size();
  size_t idDirs = 16 + 8 * tree.size();
  size_t langDirs = idDirs + 16 * tree.size() + 8 * ids;
  size_t entries = langDirs + 24 * ids;
  std::string sec(entries + 16 * ids, '\0');
  std::vector<size_t> relocs;
  size_t at = idDirs, j = 0, ti = 0;
  set16(sec, 14, (uint32_t)tree.size());
  for (auto &t : tree) {
    set32(sec, 16 + 8 * ti, t.first);
    set32(sec, 20 + 8 * ti, 0x80000000u | (uint32_t)at);
    ti++;
    set16(sec, at + 14, (uint32_t)t.second.size());
    at += 16;
    for (auto &d : t.second) {
      size_t lang = langDirs + 24 * j, entry = entries + 16 * j;
      set32(sec, at, d.first);
      set32(sec, at + 4, 0x80000000u | (uint32_t)lang);
      at += 8;
      set16(sec, lang + 14, 1);
      set32(sec, lang + 16, 0x0409);
      set32(sec, lang + 20, (uint32_t)entry);
      align(sec, 8);
      set32(sec, entry, (uint32_t)sec.size());
      set32(sec, entry + 4, (uint32_t)d.second.size());
      relocs.push_back(entry);
      sec += d.second;
      j++;
    }
  }
  align(sec, 8);

  std::string o;
  uint32_t raw = 60, rel = raw + (uint32_t)sec.size(), sym = rel + 10 * (uint32_t)relocs.size();
  put16(o, machine);
  put16(o, 1);
  put32(o, 0);  // no time stamp: the same input gives the same file
  put32(o, sym);
  put32(o, 1);
  put32(o, 0);
  o += std::string(".rsrc\0\0\0", 8);
  put32(o, 0);
  put32(o, 0);
  put32(o, (uint32_t)sec.size());
  put32(o, raw);
  put32(o, rel);
  put32(o, 0);
  put16(o, (uint32_t)relocs.size());
  put16(o, 0);
  put32(o, 0x40400040);  // initialized data, readable, 8-byte alignment
  o += sec;
  for (size_t x : relocs) {
    put32(o, (uint32_t)x);
    put32(o, 0);
    put16(o, reloc);
  }
  o += std::string(".rsrc\0\0\0", 8);
  put32(o, 0);
  put16(o, 1);
  put16(o, 0);
  o += (char)3;  // IMAGE_SYM_CLASS_STATIC
  o += (char)0;
  put32(o, 4);  // empty string table
  return o;
}

}  // namespace octc

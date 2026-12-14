// hn_presets.h - write the imported factory programs as MPC preset files (.xpl), one folder per bank, so they can be
// browsed in the MPC's preset browser (its preset menu lists only a plugin's first 128 programs).
//
// SPDX-License-Identifier: MIT
//
// Format copied from a preset the MPC itself saved for HyperNova (MPC OS 3.10.1):
//   <MPC Documents>/Plugin Presets/Instruments/<plugin folder>/<name>.xpl
//   XML: <pluginstate> <version file="1" date=".."/> <PLUGIN name format category manufacturer version file uid
//        isInstrument fileTime infoUpdateTime numInputs numOutputs isShell/> <preset>name</preset> <state>..</state>
//   state: JUCE MemoryBlock text ("<size>." + 6-bit groups, LSB first, alphabet ".A-Za-z0-9+") of a VST bank:
//          "CcnK" 0 "FBCh" 1 <uid> <version> <numPrograms> 128 zero bytes <chunk size> <plugin chunk> (big endian)
//   plugin chunk: the framework's "MPCP" v2 state (id, plain, normalised per parameter) + HyperNova's extra state.
// Only the Supernova parameters (and Bank/Program) go into a preset, so loading one keeps the user's Volume,
// Polyphony and other plugin settings.
#pragma once
#include "hn_params.h"
#include "hn_rom.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

namespace hn {

constexpr uint8_t kPresetStateVersion = 2;

inline std::string juceBase64(const std::vector<uint8_t>& b)
{
    static const char T[] = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+";
    const size_t n = b.size(), nchars = (n * 8 + 5) / 6;
    std::string s = std::to_string(n) + ".";
    s.reserve(s.size() + nchars);
    for (size_t i = 0; i < nchars; ++i)
    {
        size_t start = i * 6, byte = start >> 3, off = start & 7, got = 0, need = 6;
        int res = 0;
        while (need > 0 && byte < n)
        {
            size_t take = need < 8 - off ? need : 8 - off;
            int mask = (0xFF >> (8 - take)) << off;
            res |= ((b[byte] & mask) >> off) << got;
            got += take; need -= take; ++byte; off = 0;
        }
        s += T[res];
    }
    return s;
}

inline bool juceBase64Decode(const std::string& s, std::vector<uint8_t>& out)
{
    static const char T[] = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+";
    size_t dot = s.find('.');
    if (dot == std::string::npos) return false;
    size_t n = (size_t)std::strtoul(s.substr(0, dot).c_str(), nullptr, 10);
    out.clear();
    uint32_t acc = 0;
    int bits = 0;
    for (size_t i = dot + 1; i < s.size() && out.size() < n; ++i)
    {
        const char* p = std::strchr(T, s[i]);
        if (!p || !*p) return false;
        acc |= (uint32_t)(p - T) << bits;
        bits += 6;
        while (bits >= 8 && out.size() < n) { out.push_back((uint8_t)(acc & 0xFF)); acc >>= 8; bits -= 8; }
    }
    return out.size() == n;
}

// The framework's state chunk ("MPCP" v2) for a program: Supernova parameters + Bank/Program, then extra state.
inline std::vector<uint8_t> presetChunk(const int* vals, int bank, int prog)
{
    std::vector<uint8_t> out;
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back((uint8_t)(v >> (8 * i))); };
    auto f32 = [&](float f) { uint32_t v; std::memcpy(&v, &f, 4); u32(v); };
    out.insert(out.end(), {'M', 'P', 'C', 'P'});
    u32(2);
    std::vector<int> idx;
    for (int i = 0; i < kNumParams; ++i)
        if (!kParams[i].plugin || i == P_BANK || i == P_PROG) idx.push_back(i);
    u32((uint32_t)idx.size());
    for (int i : idx)
    {
        const ParamDef& d = kParams[i];
        int v = i == P_BANK ? bank : (i == P_PROG ? prog : vals[i]);
        size_t len = std::strlen(d.id);
        out.push_back((uint8_t)len);
        out.insert(out.end(), d.id, d.id + len);
        float norm = d.hi == d.lo ? 0.0f : (float)(v - d.lo) / (float)(d.hi - d.lo);
        f32((float)v);
        f32(norm);
    }
    u32(3);                                   // extra state (HyperNova::saveExtraState): version, loaded bank / program
    out.push_back(kPresetStateVersion);
    out.push_back((uint8_t)bank);
    out.push_back((uint8_t)prog);
    return out;
}

// The VST bank wrapper the MPC stores around a plugin chunk.
inline std::vector<uint8_t> bankWrap(const std::vector<uint8_t>& chunk, uint32_t uid, int version, int numPrograms)
{
    std::vector<uint8_t> b;
    auto be = [&](uint32_t v) { for (int i = 3; i >= 0; --i) b.push_back((uint8_t)(v >> (8 * i))); };
    b.insert(b.end(), {'C', 'c', 'n', 'K'});
    be(0);
    b.insert(b.end(), {'F', 'B', 'C', 'h'});
    be(1);
    be(uid);
    be((uint32_t)version);
    be((uint32_t)numPrograms);
    b.insert(b.end(), 128, 0);
    be((uint32_t)chunk.size());
    b.insert(b.end(), chunk.begin(), chunk.end());
    return b;
}

inline std::string xmlEscape(const std::string& s)
{
    std::string o;
    for (char c : s)
        switch (c)
        {
            case '&': o += "&amp;"; break;
            case '<': o += "&lt;"; break;
            case '>': o += "&gt;"; break;
            case '"': o += "&quot;"; break;
            default: o += c;
        }
    return o;
}

// "12" -> "0.0.1.2" (how the MPC writes a VST2 plugin's version)
inline std::string versionString(int v)
{
    std::string d = std::to_string(v);
    while (d.size() < 4) d = "0" + d;
    std::string o;
    for (size_t i = 0; i < d.size(); ++i) { if (i) o += '.'; o += d[i]; }
    return o;
}

struct PresetTarget
{
    std::string name, manufacturer, category, libraryFile;
    uint32_t uid = 0;
    int version = 0, numPrograms = 0, numInputs = 0, numOutputs = 2;
    std::string fileTime, infoTime;          // hex milliseconds; copied from an MPC-saved preset when there is one
};

inline std::string presetXml(const PresetTarget& t, const std::string& presetName, const std::vector<uint8_t>& state)
{
    std::time_t now = std::time(nullptr);
    std::tm tmv = *std::localtime(&now);
    char date[32];
    std::snprintf(date, sizeof(date), "%04d-%02d-%02d-%02d-%02d", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
    char uid[16];
    std::snprintf(uid, sizeof(uid), "%08x", (unsigned)t.uid);
    std::string x = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\n<pluginstate>\n";
    x += "  <version file=\"1\" date=\"" + std::string(date) + "\"/>\n";
    x += "  <PLUGIN name=\"" + xmlEscape(t.name) + "\" format=\"VST\" category=\"" + xmlEscape(t.category) + "\" manufacturer=\"" +
         xmlEscape(t.manufacturer) + "\"\n";
    x += "          version=\"" + versionString(t.version) + "\" file=\"" + xmlEscape(t.libraryFile) + "\"\n";
    x += "          uid=\"" + std::string(uid) + "\" isInstrument=\"1\" fileTime=\"" + t.fileTime + "\" infoUpdateTime=\"" + t.infoTime + "\"\n";
    x += "          numInputs=\"" + std::to_string(t.numInputs) + "\" numOutputs=\"" + std::to_string(t.numOutputs) + "\" isShell=\"0\"/>\n";
    x += "  <preset>" + xmlEscape(presetName) + "</preset>\n";
    x += "  <state>" + juceBase64(state) + "</state>\n";
    x += "</pluginstate>\n";
    // the MPC writes CRLF line ends (JUCE's XML writer); match it
    std::string crlf;
    crlf.reserve(x.size() + 16);
    for (char c : x) { if (c == '\n') crlf += '\r'; crlf += c; }
    return crlf;
}

inline std::string safeFileName(const std::string& s)
{
    std::string o;
    for (char c : s) o += (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') ? '_' : c;
    while (!o.empty() && (o.back() == ' ' || o.back() == '.')) o.pop_back();
    return o;
}

inline const char* bankFolder(int bank) { static const char* f[10] = {"Bank A", "Bank B", "Bank C", "Bank D", "Bank E", "Bank F", "Bank G", "Bank H", "Drums", "Drums"}; return f[bank < 0 ? 0 : (bank > 9 ? 9 : bank)]; }

// Take fileTime / infoUpdateTime from a preset the MPC saved for this plugin, if there is one in 'dir'.
inline void timesFromSavedPreset(const std::string& dir, PresetTarget& t)
{
#if !defined(_WIN32)
    if (DIR* d = opendir(dir.c_str()))
    {
        while (dirent* e = readdir(d))
        {
            std::string n = e->d_name;
            if (!endsWithCI(n, ".xpl")) continue;
            std::FILE* f = std::fopen((dir + "/" + n).c_str(), "rb");
            if (!f) continue;
            char buf[2048];
            size_t got = std::fread(buf, 1, sizeof(buf) - 1, f);
            std::fclose(f);
            buf[got] = 0;
            std::string s(buf);
            auto attr = [&](const char* key) {
                size_t p = s.find(std::string(key) + "=\"");
                if (p == std::string::npos) return std::string();
                p += std::strlen(key) + 2;
                size_t q = s.find('"', p);
                return q == std::string::npos ? std::string() : s.substr(p, q - p);
            };
            std::string ft = attr("fileTime"), it = attr("infoUpdateTime");
            if (!ft.empty() && !it.empty()) { t.fileTime = ft; t.infoTime = it; break; }
        }
        closedir(d);
    }
#endif
    if (t.fileTime.empty())
    {
        char h[24];
        std::snprintf(h, sizeof(h), "%llx", (unsigned long long)std::time(nullptr) * 1000ull);
        t.fileTime = t.infoTime = h;
    }
}

// Write every program of 'b' as presets under 'root' (= .../Plugin Presets/Instruments/<plugin folder>).
// Returns the number written; 'err' gets a reason when nothing could be written.
inline int writePresetFolders(const Banks& b, const std::string& root, PresetTarget t, std::string& err)
{
    timesFromSavedPreset(root, t);
    int written = 0;
    int vals[kNumParams];
    for (int f = 0; f < b.flatCount(); ++f)
    {
        int bank, prog;
        if (!b.flatToBankProg(f, bank, prog)) break;
        const Slot* s = b.find(bank, prog);
        if (!s) continue;
        std::string dir = root + "/" + bankFolder(bank);
        if (!makeDir(dir)) { err = "cannot create " + dir; return written; }
        char tag[8];
        Banks::tag(bank, prog, tag, sizeof(tag));
        std::string name = std::string(tag) + " " + programName(*s);
        for (int i = 0; i < kNumParams; ++i) vals[i] = kParams[i].def;
        decodeProgram(*s, vals);
        std::string xml = presetXml(t, name, bankWrap(presetChunk(vals, bank, prog), t.uid, t.version, t.numPrograms));
        std::string path = dir + "/" + safeFileName(name) + ".xpl";
        std::FILE* fp = std::fopen(path.c_str(), "wb");
        if (!fp) { err = "cannot write " + path; return written; }
        bool ok = std::fwrite(xml.data(), 1, xml.size(), fp) == xml.size();
        ok = std::fclose(fp) == 0 && ok;
        if (!ok) { err = "write error in " + dir; return written; }
        ++written;
    }
    return written;
}

} // namespace hn

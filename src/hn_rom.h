// hn_rom.h - HyperNova ROM import: read the user's Supernova II OS EPROM images (loose .bin or inside a .zip),
// take the factory programs out of them and decode a program into parameter values.
//
// SPDX-License-Identifier: MIT
//
// Nothing here ships any Novation data. The user copies their own EPROM pack onto the MPC; Import reads it there and
// writes the factory banks to <drive>/ROMs/HyperNova/banks.dat, which later instances load (and which survives
// plugin updates, since those replace the whole plugin folder). Format of the EPROM data:
// docs/ROM-FORMAT.md (worked out from the OS 2.0 image: the firmware's CC/NRPN offset tables, the Init Program).
//
// Images are told apart by their 32-bit byte sum (the number in each file name of the pack). Banks:
//   A-D = the OS 2.0 factory set (Keyboard or Rack OS 2.0), E-H = the older OS 1.x factory set, Drum = 200 drum voices.
// File access uses only fopen/fread/opendir/readdir/mkdir (no stat: its arm32 ABI broke DualBank).
#pragma once
#include "hn_params.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#if !defined(_WIN32)
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#else
#include "win_files.h"
#endif

namespace hn {
#if defined(_WIN32)
using namespace winfs;
#endif

constexpr int kRecSize = 286, kExtSize = 88, kNumProg = 512, kNumDrum = 200;
constexpr uint32_t kProgBase = 0x80000, kExtBase = 0xC0000, kDrumBase = 0xE9000, kImageSize = 1u << 20;

// ---------------------------------------------------------------------------------------------------------------
// Inflate (RFC 1951, raw deflate as used in .zip). Written for this project; small and allocation-free per call
// except for the output vector.
// ---------------------------------------------------------------------------------------------------------------
class Inflater
{
public:
    static bool run(const uint8_t* src, size_t srcLen, std::vector<uint8_t>& out, size_t expect)
    {
        Inflater s(src, srcLen, out);
        out.clear();
        out.reserve(expect);
        int last;
        do
        {
            last = s.bits(1);
            int type = s.bits(2);
            int err = type == 0 ? s.stored() : (type == 1 ? s.fixed() : (type == 2 ? s.dynamic() : -1));
            if (err != 0 || s.bad_) return false;
        } while (!last);
        return expect == 0 || out.size() == expect;
    }

private:
    struct Huff { short count[16]; short symbol[320]; };
    const uint8_t* in_;
    size_t inLen_, inPos_ = 0;
    std::vector<uint8_t>& out_;
    uint32_t bitBuf_ = 0;
    int bitCnt_ = 0;
    bool bad_ = false;

    Inflater(const uint8_t* s, size_t n, std::vector<uint8_t>& o) : in_(s), inLen_(n), out_(o) {}

    int bits(int need)
    {
        uint32_t val = bitBuf_;
        while (bitCnt_ < need)
        {
            if (inPos_ >= inLen_) { bad_ = true; return 0; }
            val |= (uint32_t)in_[inPos_++] << bitCnt_;
            bitCnt_ += 8;
        }
        bitBuf_ = val >> need;
        bitCnt_ -= need;
        return (int)(val & ((1u << need) - 1));
    }

    int stored()
    {
        bitBuf_ = 0; bitCnt_ = 0;
        if (inPos_ + 4 > inLen_) return -1;
        unsigned len = in_[inPos_] | (in_[inPos_ + 1] << 8);
        unsigned nlen = in_[inPos_ + 2] | (in_[inPos_ + 3] << 8);
        inPos_ += 4;
        if (len != (~nlen & 0xFFFFu) || inPos_ + len > inLen_) return -1;
        out_.insert(out_.end(), in_ + inPos_, in_ + inPos_ + len);
        inPos_ += len;
        return 0;
    }

    int decode(const Huff& h)
    {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len)
        {
            code |= bits(1);
            if (bad_) return -1;
            int count = h.count[len];
            if (code - count < first) return h.symbol[index + (code - first)];
            index += count; first += count; first <<= 1; code <<= 1;
        }
        return -1;
    }

    static int construct(Huff& h, const short* length, int n)
    {
        for (int len = 0; len < 16; ++len) h.count[len] = 0;
        for (int s = 0; s < n; ++s) h.count[length[s]]++;
        if (h.count[0] == n) return 0;
        int left = 1;
        for (int len = 1; len < 16; ++len) { left <<= 1; left -= h.count[len]; if (left < 0) return left; }
        short offs[16];
        offs[1] = 0;
        for (int len = 1; len < 15; ++len) offs[len + 1] = (short)(offs[len] + h.count[len]);
        for (int s = 0; s < n; ++s) if (length[s] != 0) h.symbol[offs[length[s]]++] = (short)s;
        return left;
    }

    int codes(const Huff& lencode, const Huff& distcode)
    {
        static const short lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const short lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const short dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static const short dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;)
        {
            int sym = decode(lencode);
            if (sym < 0) return -1;
            if (sym < 256) { out_.push_back((uint8_t)sym); continue; }
            if (sym == 256) return 0;
            sym -= 257;
            if (sym >= 29) return -1;
            int len = lbase[sym] + bits(lext[sym]);
            int ds = decode(distcode);
            if (ds < 0 || ds >= 30) return -1;
            size_t dist = (size_t)(dbase[ds] + bits(dext[ds]));
            if (bad_ || dist > out_.size()) return -1;
            size_t from = out_.size() - dist;
            for (int i = 0; i < len; ++i) out_.push_back(out_[from + (size_t)i]);
        }
    }

    int fixed()
    {
        static Huff lc, dc;
        static bool built = false;
        if (!built)
        {
            short len[288];
            int s = 0;
            for (; s < 144; ++s) len[s] = 8;
            for (; s < 256; ++s) len[s] = 9;
            for (; s < 280; ++s) len[s] = 7;
            for (; s < 288; ++s) len[s] = 8;
            construct(lc, len, 288);
            for (s = 0; s < 30; ++s) len[s] = 5;
            construct(dc, len, 30);
            built = true;
        }
        return codes(lc, dc);
    }

    int dynamic()
    {
        static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        int nlen = bits(5) + 257, ndist = bits(5) + 1, ncode = bits(4) + 4;
        if (bad_ || nlen > 286 || ndist > 30) return -1;
        short lengths[320];
        int index;
        for (index = 0; index < ncode; ++index) lengths[order[index]] = (short)bits(3);
        for (; index < 19; ++index) lengths[order[index]] = 0;
        Huff lencode, distcode;
        if (construct(lencode, lengths, 19) != 0) return -1;
        index = 0;
        while (index < nlen + ndist)
        {
            int sym = decode(lencode);
            if (sym < 0) return -1;
            if (sym < 16) { lengths[index++] = (short)sym; continue; }
            short len = 0;
            int rep;
            if (sym == 16) { if (index == 0) return -1; len = lengths[index - 1]; rep = 3 + bits(2); }
            else if (sym == 17) rep = 3 + bits(3);
            else rep = 11 + bits(7);
            if (index + rep > nlen + ndist) return -1;
            while (rep--) lengths[index++] = len;
        }
        if (lengths[256] == 0) return -1;
        int err = construct(lencode, lengths, nlen);
        if (err < 0 || (err > 0 && nlen - lencode.count[0] != 1)) return -1;
        err = construct(distcode, lengths + nlen, ndist);
        if (err < 0 || (err > 0 && ndist - distcode.count[0] != 1)) return -1;
        return codes(lencode, distcode);
    }
};

// ---------------------------------------------------------------------------------------------------------------
// Zip: list the 1 MB entries and extract them (stored or deflated; no zip64, no encryption)
// ---------------------------------------------------------------------------------------------------------------
struct ZipEntry { std::string name; uint32_t method = 0, csize = 0, usize = 0, localOff = 0; };

inline uint32_t rd16(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
inline uint32_t rd32(const uint8_t* p) { return rd16(p) | (rd16(p + 2) << 16); }

inline bool zipList(const std::vector<uint8_t>& z, std::vector<ZipEntry>& out)
{
    out.clear();
    if (z.size() < 22) return false;
    size_t eocd = 0;
    bool found = false;
    for (size_t i = z.size() - 22 + 1; i-- > 0 && z.size() - i < 66000;)
        if (rd32(&z[i]) == 0x06054b50u) { eocd = i; found = true; break; }
    if (!found) return false;
    uint32_t count = rd16(&z[eocd + 10]), cdOff = rd32(&z[eocd + 16]);
    size_t p = cdOff;
    for (uint32_t k = 0; k < count; ++k)
    {
        if (p + 46 > z.size() || rd32(&z[p]) != 0x02014b50u) return false;
        ZipEntry e;
        e.method = rd16(&z[p + 10]);
        e.csize = rd32(&z[p + 20]);
        e.usize = rd32(&z[p + 24]);
        uint32_t nl = rd16(&z[p + 28]), xl = rd16(&z[p + 30]), cl = rd16(&z[p + 32]);
        e.localOff = rd32(&z[p + 42]);
        if (p + 46 + nl > z.size()) return false;
        e.name.assign((const char*)&z[p + 46], nl);
        out.push_back(e);
        p += 46 + nl + xl + cl;
    }
    return true;
}

inline bool zipExtract(const std::vector<uint8_t>& z, const ZipEntry& e, std::vector<uint8_t>& out)
{
    size_t p = e.localOff;
    if (p + 30 > z.size() || rd32(&z[p]) != 0x04034b50u) return false;
    size_t data = p + 30 + rd16(&z[p + 26]) + rd16(&z[p + 28]);
    if (data + e.csize > z.size()) return false;
    if (e.method == 0) { out.assign(z.begin() + (long)data, z.begin() + (long)(data + e.csize)); return out.size() == e.usize; }
    if (e.method == 8) return Inflater::run(&z[data], e.csize, out, e.usize);
    return false;
}

// ---------------------------------------------------------------------------------------------------------------
// EPROM images
// ---------------------------------------------------------------------------------------------------------------
inline uint32_t byteSum(const std::vector<uint8_t>& d) { uint32_t s = 0; for (uint8_t b : d) s += b; return s; }

inline const char* knownImage(uint32_t sum)
{
    switch (sum)
    {
        case 0x04093E11u: return "Keyboard OS 1.5";
        case 0x035137EFu: return "Keyboard OS 2.0";
        case 0x05130994u: return "Rack OS 1.3";
        case 0x04736430u: return "Rack OS 1.5";
        case 0x03CEE713u: return "Rack OS 2.0";
        default: return nullptr;
    }
}

inline bool validRecord(const uint8_t* r)
{
    for (int i = 0; i < 16; ++i) if (r[i] < 32 || r[i] > 126) return false;
    for (int i = 16; i < kRecSize; ++i) if (r[i] > 127) return false;
    return true;
}

struct Slot { uint8_t rec[kRecSize]; uint8_t ext[kExtSize]; uint8_t hasExt; };

// The factory content of one image. 'generation' 2 = OS 2.0 set, 1 = OS 1.x set.
struct ImageSet
{
    std::string label;
    int generation = 0;
    std::vector<Slot> progs, drums;
};

inline bool readImage(const std::vector<uint8_t>& img, ImageSet& s)
{
    if (img.size() != kImageSize) return false;
    s.progs.clear(); s.drums.clear();
    for (int k = 0; k < kNumProg; ++k)
    {
        const uint8_t* r = &img[kProgBase + (uint32_t)(k * kRecSize)];
        if (!validRecord(r)) return false;
        Slot sl;
        std::memcpy(sl.rec, r, kRecSize);
        const uint8_t* x = &img[kExtBase + (uint32_t)(k * kExtSize)];
        bool ok = true;
        for (int i = 0; i < kExtSize; ++i) if (x[i] > 127) ok = false;
        if (ok) std::memcpy(sl.ext, x, kExtSize); else std::memset(sl.ext, 0, kExtSize);
        sl.hasExt = ok ? 1 : 0;
        s.progs.push_back(sl);
    }
    for (int k = 0; k < kNumDrum; ++k)
    {
        uint32_t o = kDrumBase + (uint32_t)(k * kRecSize);
        if (o + kRecSize > img.size() || !validRecord(&img[o])) break;
        Slot sl;
        std::memcpy(sl.rec, &img[o], kRecSize);
        std::memset(sl.ext, 0, kExtSize);
        sl.hasExt = 0;
        s.drums.push_back(sl);
    }
    uint32_t sum = byteSum(img);
    const char* known = knownImage(sum);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%s", known ? known : "Unknown OS");
    s.label = buf;
    // the OS 2.0 factory set starts with "Uni*Syn"; anything else is the older set
    s.generation = std::memcmp(s.progs[0].rec, "Uni*Syn", 7) == 0 ? 2 : 1;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// The bank store written by Import: <drive>/ROMs/HyperNova/banks.dat (outside the plugin folder, so replacing the
// plugin with a new version keeps it; falls back to <plugin folder>/ROM/banks.dat on a read-only drive)
//   "HNBANKS1", then 3 sections (A-D, E-H, Drum): u32 count, char label[32], count x Slot
// ---------------------------------------------------------------------------------------------------------------
struct Banks
{
    std::string label[3];            // per section: source image name, "" when absent
    std::vector<Slot> sec[3];

    bool any() const { return !sec[0].empty() || !sec[1].empty() || !sec[2].empty(); }
    int count() const { return (int)(sec[0].size() + sec[1].size() + sec[2].size()); }

    // bank 0..7 = A..H (128 each), 8 = Drum (voices 0-127), 9 = Drum 2 (voices 128-199)
    const Slot* find(int bank, int prog) const
    {
        if (bank < 0 || bank > 9 || prog < 0 || prog > 127) return nullptr;
        if (bank >= 8)
        {
            int i = prog + (bank == 9 ? 128 : 0);
            return i < (int)sec[2].size() ? &sec[2][(size_t)i] : nullptr;
        }
        const auto& s = sec[bank / 4];
        int i = (bank % 4) * 128 + prog;
        return i < (int)s.size() ? &s[(size_t)i] : nullptr;
    }

    // flat program index used for the host's program list
    int flatCount() const { return count(); }
    bool flatToBankProg(int flat, int& bank, int& prog) const
    {
        int a = (int)sec[0].size(), b = (int)sec[1].size(), c = (int)sec[2].size();
        if (flat < a) { bank = flat / 128; prog = flat % 128; return true; }
        flat -= a;
        if (flat < b) { bank = 4 + flat / 128; prog = flat % 128; return true; }
        flat -= b;
        if (flat < c) { bank = flat < 128 ? 8 : 9; prog = flat % 128; return true; }
        return false;
    }
    int toFlat(int bank, int prog) const
    {
        int a = (int)sec[0].size(), b = (int)sec[1].size();
        if (!find(bank, prog)) return -1;
        if (bank < 4) return bank * 128 + prog;
        if (bank < 8) return a + (bank - 4) * 128 + prog;
        return a + b + prog + (bank == 9 ? 128 : 0);
    }
    // display prefix: A000 .. H127, R000 .. R199 for the drum voices
    static void tag(int bank, int prog, char* out, size_t n)
    {
        if (bank >= 8) std::snprintf(out, n, "R%03d", prog + (bank == 9 ? 128 : 0));
        else std::snprintf(out, n, "%c%03d", (char)('A' + bank), prog);
    }
};

inline bool saveBanks(const std::string& path, const Banks& b)
{
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite("HNBANKS1", 1, 8, f) == 8;
    for (int s = 0; s < 3 && ok; ++s)
    {
        uint32_t n = (uint32_t)b.sec[s].size();
        char lab[32] = {};
        std::snprintf(lab, sizeof(lab), "%s", b.label[s].c_str());
        ok = std::fwrite(&n, 4, 1, f) == 1 && std::fwrite(lab, 1, 32, f) == 32;
        if (ok && n) ok = std::fwrite(b.sec[s].data(), sizeof(Slot), n, f) == n;
    }
    ok = std::fclose(f) == 0 && ok;
    return ok;
}

inline bool loadBanks(const std::string& path, Banks& b)
{
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char magic[8];
    bool ok = std::fread(magic, 1, 8, f) == 8 && std::memcmp(magic, "HNBANKS1", 8) == 0;
    for (int s = 0; s < 3 && ok; ++s)
    {
        uint32_t n = 0;
        char lab[33] = {};
        ok = std::fread(&n, 4, 1, f) == 1 && std::fread(lab, 1, 32, f) == 32 && n <= 1024;
        if (!ok) break;
        b.label[s] = lab;
        b.sec[s].resize(n);
        if (n) ok = std::fread(b.sec[s].data(), sizeof(Slot), n, f) == n;
    }
    std::fclose(f);
    if (!ok) { b = Banks(); return false; }
    for (int s = 0; s < 3; ++s)
        for (auto& sl : b.sec[s]) if (!validRecord(sl.rec)) { b = Banks(); return false; }
    return true;
}

// Import every usable image from one .zip or .bin into 'b' (merging with what is already there).
// Returns a short status text for the screen.
inline std::string importFile(const std::string& path, Banks& b)
{
    std::vector<uint8_t> file;
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return "Cannot open file";
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 64L * 1024 * 1024) { std::fclose(f); return "File too big"; }
    file.resize((size_t)sz);
    size_t got = std::fread(file.data(), 1, file.size(), f);
    std::fclose(f);
    if (got != file.size()) return "Read error";
    std::vector<std::vector<uint8_t>> imgs;
    std::vector<ZipEntry> entries;
    if (file.size() == kImageSize) imgs.push_back(file);
    else if (zipList(file, entries))
    {
        for (auto& e : entries)
            if (e.usize == kImageSize)
            {
                std::vector<uint8_t> img;
                if (zipExtract(file, e, img)) imgs.push_back(std::move(img));
            }
    }
    else return "Not a zip or 1 MB image";
    int used = 0;
    std::string names;
    for (auto& img : imgs)
    {
        ImageSet s;
        if (!readImage(img, s)) continue;
        int sec = s.generation == 2 ? 0 : 1;
        // prefer the Rack/Keyboard OS 2.0 set for A-D; the newest OS 1.x for E-H (later files replace earlier ones)
        b.sec[sec] = s.progs;
        b.label[sec] = s.label;
        if (!s.drums.empty() && (b.sec[2].empty() || s.generation == 2)) { b.sec[2] = s.drums; b.label[2] = s.label; }
        ++used;
    }
    if (!used) return "No Supernova II image found";
    char buf[96];
    std::snprintf(buf, sizeof(buf), "Imported %d programs", b.count());   // short: the host shows 31 characters
    return buf;
}

// ---------------------------------------------------------------------------------------------------------------
// Decode one program into plain parameter values (only the synth parameters; plugin ones are left alone).
// Must agree with tools/romtool.py decode().
// ---------------------------------------------------------------------------------------------------------------
inline int chorusFromName(const uint8_t* rec)
{
    char n[17];
    for (int i = 0; i < 16; ++i) { char c = (char)rec[i]; n[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }
    n[16] = 0;
    if (std::strstr(n, "phas")) return 0;
    if (std::strstr(n, "rotary") || std::strstr(n, "leslie") || std::strstr(n, "organ")) return 4;
    if (std::strstr(n, "ensem") || std::strstr(n, "string") || std::strstr(n, "strg")) return 3;
    if (std::strstr(n, "quad")) return 2;
    return 1;
}

inline void decodeProgram(const Slot& s, int* out)
{
    const uint8_t* rec = s.rec;
    const uint8_t* ext = s.hasExt ? s.ext : nullptr;
    for (int i = 0; i < kNumParams; ++i)
    {
        const ParamDef& p = kParams[i];
        if (p.plugin) continue;
        int v = p.def;
        switch (p.fn)
        {
            case Fn::EnvTrig:
            {
                int k = (int)rec[235] - 34;
                k = k < 0 ? 0 : (k > 7 ? 7 : k);
                int bit = i == P_E1MULTI ? 4 : (i == P_E2MULTI ? 2 : 1);
                v = (k & bit) ? 0 : 1;
                break;
            }
            case Fn::Poly: v = (rec[238] & 3) == 1 ? 0 : 1; break;
            case Fn::UniVoices: v = rec[237] & 7; break;
            case Fn::ArpOn: v = rec[250] == 72 ? 1 : 0; break;
            case Fn::ArpKey: v = rec[243] == 74 ? 1 : 0; break;
            case Fn::ChorusType: v = chorusFromName(rec); break;
            case Fn::DelayRatio:
                if (rec[281] >= 96 && rec[281] <= 106) v = rec[281] - 96;
                break;
            case Fn::None:
                switch (p.src)
                {
                    case Src::Rec: v = (int)rec[p.off] - p.base; break;
                    case Src::RecBits: v = ((int)rec[p.off] >> p.base) & p.mask; break;
                    case Src::Ext: if (ext) v = (int)ext[p.off] - p.base; break;
                    case Src::ExtBits: if (ext) v = ((int)ext[p.off] >> p.base) & p.mask; break;
                    case Src::None: break;
                }
                break;
        }
        out[i] = v < p.lo ? p.lo : (v > p.hi ? p.hi : v);
    }
}

inline std::string programName(const Slot& s)
{
    std::string n((const char*)s.rec, 16);
    while (!n.empty() && n.back() == ' ') n.pop_back();
    return n;
}

// ---------------------------------------------------------------------------------------------------------------
// Finding the user's files on the MPC: the plugin's ROM folder, the plugin folder, the drive root and its ROMs
// folder, and the root of every drive under /media.
// ---------------------------------------------------------------------------------------------------------------
inline bool endsWithCI(const std::string& s, const char* suf)
{
    size_t n = std::strlen(suf);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; ++i)
    {
        char a = s[s.size() - n + i], c = suf[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (a != c) return false;
    }
    return true;
}

inline void listCandidates(const std::string& dir, std::vector<std::string>& out, size_t maxN)
{
    DIR* d = opendir(dir.c_str());
    if (!d) return;
    while (dirent* e = readdir(d))
    {
        if (out.size() >= maxN) break;
        std::string n = e->d_name;
        if (n.empty() || n[0] == '.') continue;
        if (!(endsWithCI(n, ".zip") || endsWithCI(n, ".bin"))) continue;
        std::string full = dir + "/" + n;
        bool dup = false;
        for (auto& o : out) if (o == full) dup = true;
        if (!dup) out.push_back(full);
    }
    closedir(d);
}

// The drive a plugin folder sits on: <drive>/VST2 Plugins/<plugin folder>
inline std::string driveOf(const std::string& pluginFolder)
{
#if defined(_WIN32)
    (void)pluginFolder;
    return winfs::documents();                                       // Program Files cannot be written
#else
    std::string drive = pluginFolder;
    for (int up = 0; up < 2; ++up) { size_t k = drive.find_last_of('/'); if (k != std::string::npos && k > 0) drive.resize(k); }
    return drive;
#endif
}

inline std::vector<std::string> scanRomFiles(const std::string& pluginFolder, size_t maxN = 16)
{
    std::vector<std::string> out;
    const std::string drive = driveOf(pluginFolder);
    listCandidates(pluginFolder + "/ROM", out, maxN);
    listCandidates(pluginFolder + "/Content/Banks", out, maxN);         // the GreasyCratez standard place (gc_banks, handbook)
    listCandidates(pluginFolder + "/Banks", out, maxN);
    listCandidates(pluginFolder, out, maxN);
#if !defined(_WIN32)                                                 // (Windows: only Documents/ROMs, not all of Documents)
    listCandidates(drive, out, maxN);
#endif
    listCandidates(drive + "/ROMs", out, maxN);
    listCandidates(drive + "/ROM", out, maxN);
#if !defined(_WIN32)
    if (DIR* d = opendir("/media"))
    {
        while (dirent* e = readdir(d))
        {
            std::string n = e->d_name;
            if (n.empty() || n[0] == '.') continue;
            listCandidates("/media/" + n, out, maxN);
            listCandidates("/media/" + n + "/ROMs", out, maxN);
        }
        closedir(d);
    }
#endif
    // keep only likely files: zips, and .bin files of exactly 1 MB
    std::vector<std::string> keep;
    for (auto& p : out)
    {
        if (endsWithCI(p, ".zip")) { keep.push_back(p); continue; }
        if (std::FILE* f = std::fopen(p.c_str(), "rb"))
        {
            std::fseek(f, 0, SEEK_END);
            long sz = std::ftell(f);
            std::fclose(f);
            if (sz == (long)kImageSize) keep.push_back(p);
        }
    }
    return keep;
}

inline bool makeDir(const std::string& p)
{
    if (mkdir(p.c_str(), 0775) == 0) return true;
    if (DIR* d = opendir(p.c_str())) { closedir(d); return true; }
    return false;
}

} // namespace hn

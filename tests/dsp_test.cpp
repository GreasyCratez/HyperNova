// HyperNova DSP tests (no framework): ROM/zip reading, program decoding, voices, effects, arpeggiator, CPU.
//   g++ -std=c++17 -O2 -Isrc tests/dsp_test.cpp -o build/dsp_test && ./build/dsp_test
// With HN_ROM_ZIP pointing at the user's EPROM pack, the ROM tests run on it (it is read in place, never copied),
// decoded programs are compared with tools/romtool.py (build/vectors.txt), and a few factory programs are rendered
// to build/demo_*.wav for listening.
#include "hn_params.h"
#include "hn_synth.h"
#include "hn_fx.h"
#include "hn_arp.h"
#include "hn_rom.h"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace hn;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static const float SR = 44100.0f;

struct Rig
{
    int pv[kNumParams];
    Synth synth;
    Effects fx;
    std::vector<float> mono, L, R;
    Rig()
    {
        for (int i = 0; i < kNumParams; ++i) pv[i] = kParams[i].def;
        synth.prepare(SR);
        fx.prepare(SR, 128);
        mono.assign(128, 0.0f); L.assign(128, 0.0f); R.assign(128, 0.0f);
    }
    // render n blocks of 128; returns peak, sets finite flag
    float run(int blocks, bool& finite, std::vector<float>* outL = nullptr, std::vector<float>* outR = nullptr)
    {
        float peak = 0.0f;
        for (int b = 0; b < blocks; ++b)
        {
            std::fill(mono.begin(), mono.end(), 0.0f);
            synth.render(pv, mono.data(), 128);
            fx.process(pv, mono.data(), L.data(), R.data(), 128);
            for (int i = 0; i < 128; ++i)
            {
                float g = 0.5f;   // the plugin's gain at Volume 100
                float l = L[i] * g, r = R[i] * g;
                if (!std::isfinite(l) || !std::isfinite(r)) finite = false;
                peak = std::max(peak, std::max(std::fabs(l), std::fabs(r)));
                if (outL) { outL->push_back(l); outR->push_back(r); }
            }
        }
        return peak;
    }
};

static void writeWav(const std::string& path, const std::vector<float>& l, const std::vector<float>& r)
{
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    uint32_t n = (uint32_t)l.size(), data = n * 4, riff = 36 + data, sr = 44100, br = sr * 4, fmt = 16;
    uint16_t pcm = 1, ch = 2, ba = 4, bits = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f);
    std::fwrite(&fmt, 4, 1, f); std::fwrite(&pcm, 2, 1, f); std::fwrite(&ch, 2, 1, f); std::fwrite(&sr, 4, 1, f);
    std::fwrite(&br, 4, 1, f); std::fwrite(&ba, 2, 1, f); std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f);
    std::fwrite(&data, 4, 1, f);
    for (uint32_t i = 0; i < n; ++i)
    {
        int16_t a = (int16_t)std::lround(clampf(l[i], -1.0f, 1.0f) * 32767.0f), b = (int16_t)std::lround(clampf(r[i], -1.0f, 1.0f) * 32767.0f);
        std::fwrite(&a, 2, 1, f); std::fwrite(&b, 2, 1, f);
    }
    std::fclose(f);
}

static int idxOf(const std::string& id)
{
    for (int i = 0; i < kNumParams; ++i) if (id == kParams[i].id) return i;
    return -1;
}

// ------------------------------------------------------------------------------------------------- inflate basics
static void testInflateStored()
{
    // a stored (uncompressed) deflate block: BFINAL=1 BTYPE=00, LEN=5, NLEN=~5, "hello"
    const uint8_t s[] = {0x01, 0x05, 0x00, 0xFA, 0xFF, 'h', 'e', 'l', 'l', 'o'};
    std::vector<uint8_t> out;
    CHECK(Inflater::run(s, sizeof(s), out, 5) && std::memcmp(out.data(), "hello", 5) == 0, "stored block");
    // fixed Huffman stream of "aaaaaaaaaa" (zlib raw deflate output)
    const uint8_t fx[] = {0x4b, 0x4c, 0x84, 0x01, 0x00};
    CHECK(Inflater::run(fx, sizeof(fx), out, 10) && out.size() == 10 && out[0] == 'a' && out[9] == 'a', "fixed block with a match");
    const uint8_t junk[] = {0x07, 0x00};
    CHECK(!Inflater::run(junk, sizeof(junk), out, 4), "reserved block type rejected");
}

// ------------------------------------------------------------------------------------------------- ROM
static void testRom(const char* zipPath, Banks& banks)
{
    std::vector<uint8_t> z;
    {
        std::FILE* f = std::fopen(zipPath, "rb");
        CHECK(f != nullptr, "open %s", zipPath);
        if (!f) return;
        std::fseek(f, 0, SEEK_END); long n = std::ftell(f); std::fseek(f, 0, SEEK_SET);
        z.resize((size_t)n);
        CHECK(std::fread(z.data(), 1, z.size(), f) == z.size(), "read zip");
        std::fclose(f);
    }
    std::vector<ZipEntry> es;
    CHECK(zipList(z, es), "zip directory");
    int images = 0;
    for (auto& e : es)
    {
        if (e.usize != kImageSize) continue;
        std::vector<uint8_t> img;
        bool ok = zipExtract(z, e, img);
        CHECK(ok, "extract %s", e.name.c_str());
        if (!ok) continue;
        uint32_t sum = byteSum(img);
        char hex[16];
        std::snprintf(hex, sizeof(hex), "0x%08X", sum);
        CHECK(e.name.find(hex) != std::string::npos, "%s: byte sum %s matches the file name", e.name.c_str(), hex);
        CHECK(knownImage(sum) != nullptr, "%s is a known image", e.name.c_str());
        ImageSet s;
        CHECK(readImage(img, s) && s.progs.size() == 512 && s.drums.size() == 200, "%s: 512 programs + 200 drums", e.name.c_str());
        ++images;
    }
    CHECK(images == 5, "5 images in the pack (%d)", images);
    std::string msg = importFile(zipPath, banks);
    std::printf("  import: %s\n", msg.c_str());
    CHECK(banks.sec[0].size() == 512 && banks.sec[1].size() == 512 && banks.sec[2].size() == 200, "banks A-D, E-H, Drum filled");
    CHECK(programName(*banks.find(0, 0)) == "Uni*Syn", "A000 is Uni*Syn");
    CHECK(programName(*banks.find(0, 21)) == "New World Pluck", "A021 is New World Pluck (%s)", programName(*banks.find(0, 21)).c_str());
    // save / load round trip
    std::string tmp = "build/test_banks.dat";
    CHECK(saveBanks(tmp, banks), "save banks");
    Banks b2;
    CHECK(loadBanks(tmp, b2) && b2.count() == banks.count() && std::memcmp(b2.find(1, 5)->rec, banks.find(1, 5)->rec, kRecSize) == 0, "load banks");
    std::remove(tmp.c_str());
    // decoded values agree with the Python reference (tools/romtool.py vectors, from the first image in the pack =
    // Keyboard OS 1.5, i.e. our E-H set)
    std::ifstream vf("build/vectors.txt");
    int lines = 0, mism = 0;
    std::string line;
    while (std::getline(vf, line))
    {
        std::istringstream is(line);
        int k;
        is >> k;
        int vals[kNumParams];
        decodeProgram(*banks.find(4 + k / 128, k % 128), vals);
        std::string kv;
        while (is >> kv)
        {
            size_t eq = kv.find('=');
            int i = idxOf(kv.substr(0, eq));
            int v = std::atoi(kv.c_str() + eq + 1);
            if (i < 0 || vals[i] != v) { if (mism < 5) std::printf("  mismatch prog %d %s: c++ %d, python %d\n", k, kv.c_str(), i >= 0 ? vals[i] : -1, v); ++mism; }
        }
        ++lines;
    }
    if (lines) CHECK(mism == 0 && lines == 8, "C++ decoder == Python decoder (%d programs, %d mismatches)", lines, mism);
    else std::printf("  (no build/vectors.txt: decoder comparison skipped)\n");
}

// ------------------------------------------------------------------------------------------------- synth
static void chord(Rig& r, std::initializer_list<int> notes, int vel = 100)
{
    for (int n : notes) r.synth.noteOn(r.pv, n, vel);
}

static void testSynthBasics()
{
    {
        Rig r;
        bool fin = true;
        chord(r, {48, 60, 64, 67});
        float pk = r.run(200, fin);
        CHECK(fin, "init patch finite");
        CHECK(pk > 0.05f && pk < 1.2f, "init patch level sensible (peak %.3f)", pk);
        for (int n : {48, 60, 64, 67}) r.synth.noteOff(r.pv, n);
        r.run(400, fin);
        float tail = r.run(10, fin);
        CHECK(tail < 1e-3f && r.synth.activeVoices() == 0, "release ends (tail %.5f, voices %d)", tail, r.synth.activeVoices());
    }
    // every filter type and slope, high resonance, overdrive, with envelope sweeps
    for (int t = 0; t < 12; ++t)
        for (int s = 0; s < 3; ++s)
        {
            Rig r;
            r.pv[P_FTYPE] = t; r.pv[P_FSLOPE] = s; r.pv[P_FRES] = 127; r.pv[P_FFREQ] = 60; r.pv[P_FDRIVE] = 100;
            r.pv[P_FFE2] = 120; r.pv[P_E2D] = 70; r.pv[P_E2S] = 0; r.pv[P_FWIDTH] = 24; r.pv[P_FRE3] = 0;
            bool fin = true;
            chord(r, {36, 60, 84});
            float pk = r.run(120, fin);
            CHECK(fin && pk < 4.0f, "filter type %d slope %d finite/bounded (peak %.2f)", t, s, pk);
        }
    // oscillator features: sync with skew and formant, double saw, square PWM, hardness, FM, ring mods, noise
    {
        Rig r;
        for (int o = 0; o < 3; ++o)
        {
            int b = P_W1 + 34 * o;
            r.pv[b] = o == 1 ? WDblSaw : (o == 0 ? WSquare : WSaw);
            r.pv[b + 25] = 90; r.pv[b + 27] = 100; r.pv[b + 32] = 20 + 40 * o; r.pv[b + 33] = 60; r.pv[b + 13] = 30 * o;
            r.pv[b + 23] = 127; r.pv[b + 9] = 80;
        }
        r.pv[P_L1SPD] = 90; r.pv[P_L1RANGE] = 1;
        r.pv[P_MIX_R13] = 90; r.pv[P_MIX_R23] = 90; r.pv[P_MIX_NZ] = 60; r.pv[P_NHARD] = 40;
        r.pv[P_FM13] = 1; r.pv[P_ME3_R13] = 110;
        bool fin = true;
        chord(r, {40, 52, 71, 88}, 127);
        float pk = r.run(300, fin);
        CHECK(fin && pk > 0.01f && pk < 2.0f, "osc features finite (peak %.3f)", pk);
    }
    // unison 8 voices, mono, glide, polyphony limit, voice stealing
    {
        Rig r;
        r.pv[P_UNISON] = 1; r.pv[P_UNIV] = 6; r.pv[P_UNIDET] = 80; r.pv[P_MAXVOICES] = 16;
        bool fin = true;
        chord(r, {60, 64});
        r.run(20, fin);
        CHECK(r.synth.activeVoices() == 16, "unison 8 x 2 notes = 16 voices (%d)", r.synth.activeVoices());
        chord(r, {67});
        r.run(20, fin);
        CHECK(r.synth.liveVoices() == 16 && fin, "voice stealing keeps the limit (%d)", r.synth.liveVoices());
        r.run(20, fin);
        CHECK(r.synth.activeVoices() == 16, "stolen voices faded out within 60 ms (%d slots busy)", r.synth.activeVoices());
    }
    {
        Rig r;
        r.pv[P_POLY] = 0; r.pv[P_PORTA] = 70; r.pv[P_GLIDE] = 1;
        bool fin = true;
        chord(r, {48});
        r.run(20, fin);
        chord(r, {60});
        r.run(20, fin);
        CHECK(r.synth.activeVoices() == 1, "mono: one voice (%d)", r.synth.activeVoices());
        r.synth.noteOff(r.pv, 60);
        r.run(10, fin);
        CHECK(r.synth.activeVoices() == 1 && fin, "mono: falls back to the held note");
    }
    // envelopes: A-D repeat, sustain rate/time, delay, level tracking
    {
        Rig r;
        r.pv[P_E1REP] = 3; r.pv[P_E1D] = 40; r.pv[P_E1S] = 50; r.pv[P_E1SRATE] = 20; r.pv[P_E1STIME] = 60;
        r.pv[P_E2DELAY] = 40; r.pv[P_E1LTRK] = 100; r.pv[P_E1LNOTE] = 60;
        bool fin = true;
        chord(r, {72});
        float pk = r.run(300, fin);
        CHECK(fin && pk > 0.01f, "OS 2.0 envelope features run (peak %.3f)", pk);
        float tail = r.run(400, fin);
        CHECK(tail < 0.05f, "sustain time releases a held note (tail %.3f)", tail);
    }
}

// A pure sine (hardness 0) with attack and release 0: the start and the end of the note may not step harder than
// the sine itself moves (the panel's "instantaneous" still takes a few ms on a real envelope).
static void testDeclick()
{
    for (int pass = 0; pass < 2; ++pass)
    {
        Rig r;
        r.pv[P_W1] = WSquare; r.pv[P_HARD1] = 0; r.pv[P_MIX_O2] = 0; r.pv[P_MIX_O3] = 0; r.pv[P_MIX_O1] = 127;
        r.pv[P_E1A] = 0; r.pv[P_E1D] = 0; r.pv[P_E1S] = 127; r.pv[P_E1R] = 0; r.pv[P_FXBYPASS] = 1;
        r.pv[P_POLY] = pass;                               // mono and poly
        std::vector<float> L, R;
        bool fin = true;
        r.synth.noteOn(r.pv, 45, 127);                     // 110 Hz
        r.run(60, fin, &L, &R);
        size_t off = L.size();
        r.synth.noteOff(r.pv, 45);
        r.run(20, fin, &L, &R);
        auto d2 = [&](size_t a, size_t b) { float m = 0; for (size_t i = a + 2; i < b && i < L.size(); ++i) m = std::max(m, std::fabs(L[i] - 2 * L[i - 1] + L[i - 2])); return m; };
        float steady = d2(2000, off), onset = d2(0, 600), release = d2(off, off + 2000);
        CHECK(onset < 3.0f * steady && release < 3.0f * steady, "%s: no click (steady %.5f, note on %.5f, note off %.5f)",
              pass ? "poly" : "mono", steady, onset, release);
    }
}

// LFO speeds against the factory programs' vibratos (Slow ~94-101, Normal ~27-31 -> about 5 Hz)
static void testLfoSpeeds()
{
    for (int v : {94, 101}) { float h = Synth::lfoHz(0, (float)v); CHECK(h > 3.5f && h < 8.0f, "slow %d = %.2f Hz (vibrato)", v, h); }
    for (int v : {27, 31}) { float h = Synth::lfoHz(1, (float)v); CHECK(h > 3.5f && h < 8.0f, "normal %d = %.2f Hz (vibrato)", v, h); }
    CHECK(Synth::lfoHz(0, 0.0f) == 0.0f && Synth::lfoHz(2, 127.0f) > 1000.0f, "0 = stopped, fast reaches kHz");
}

static void testStereo()
{
    int pv[kNumParams];
    for (int i = 0; i < kNumParams; ++i) pv[i] = kParams[i].def;
    const auto render = [&]()
    {
        Effects fx;
        fx.prepare(SR, 128);
        std::vector<float> result;
        for (int block = 0; block < 220; ++block)
        {
            float mono[128], left[128], right[128];
            for (int i = 0; i < 128; ++i)
                mono[i] = 0.3f * fastSin01((float)(block * 128 + i) * (220.0f / SR));
            fx.process(pv, mono, left, right, 128);
            for (int i = 0; i < 128; ++i) { result.push_back(left[i]); result.push_back(right[i]); }
        }
        return result;
    };
    const auto channel = [](const std::vector<float>& samples, int side)
    {
        std::vector<float> out;
        for (size_t i = (size_t)side; i < samples.size(); i += 2) out.push_back(samples[i]);
        return out;
    };
    const auto silent = [](const std::vector<float>& samples)
    {
        return std::all_of(samples.begin(), samples.end(), [](float v) { return std::fabs(v) < 1e-7f; });
    };
    auto center = render();
    CHECK(channel(center, 0) == channel(center, 1) && !silent(center), "Init is centered");
    pv[P_PAN] = 127;
    CHECK(silent(channel(render(), 0)), "Pan right mutes the dry left channel");
    pv[P_PAN] = 0;
    CHECK(silent(channel(render(), 1)), "Pan left mutes the dry right channel");

    pv[P_PAN] = 64;
    pv[P_FXDRY] = 0;
    pv[P_DLSEND] = 127;
    pv[P_DLRATIO] = 5;
    pv[P_DLWIDTH] = 0;
    auto delay = render();
    CHECK(channel(delay, 0) == channel(delay, 1) && !silent(delay), "Delay Width zero sums unequal taps");
    pv[P_DLWIDTH] = 127;
    auto wideDelay = render();
    CHECK(channel(wideDelay, 0) != channel(wideDelay, 1), "Delay Width full keeps the taps separate");
    pv[P_PAN] = 127;
    pv[P_PANFX] = 1;
    CHECK(silent(channel(render(), 0)), "Pan Effects pans the stereo return to one side");
    pv[P_PAN] = 64;
    pv[P_PANFX] = 0;
    pv[P_OUTWIDTH] = 0;
    auto mono = render();
    CHECK(channel(mono, 0) == channel(mono, 1), "Output Width zero sums wet and dry");
    pv[P_OUTBAL] = 127;
    CHECK(silent(channel(render(), 0)), "Output Balance trims the opposite channel");

    pv[P_OUTBAL] = 64;
    pv[P_OUTWIDTH] = 100;
    pv[P_DLSEND] = 0;
    pv[P_CHSEND] = 127;
    pv[P_CHWIDTH] = 0;
    for (int type = 0; type < 5; ++type)
    {
        pv[P_CHTYPE] = type;
        auto chorus = render();
        CHECK(channel(chorus, 0) == channel(chorus, 1) && !silent(chorus), "Chorus type %d Width zero is mono", type);
    }
    pv[P_CHSEND] = 0;
    pv[P_FXCFG] = 1;
    pv[P_FXMORPH] = 127;
    CHECK(silent(render()), "Serial Dry Level zero removes the direct signal");
    pv[P_DLSEND] = 127;
    pv[P_RVSEND] = 127;
    auto serial = render();
    pv[P_FXMORPH] = 0;
    auto parallel = render();
    pv[P_FXCFG] = 0;
    CHECK(parallel == render() && parallel != serial, "Morph zero uses parallel routing, full uses the selected routing");

    pv[P_FXBYPASS] = 0;
    pv[P_FXDRY] = 127;
    pv[P_DLSEND] = pv[P_RVSEND] = 0;
    pv[P_PANDEP] = 80;
    pv[P_PANSYNC] = 10;
    auto synced = render();
    pv[P_PANSPD] = 127;
    CHECK(synced == render(), "Pan Sync follows tempo in place of the free speed");
    pv[P_PANSYNC] = 0;
    CHECK(synced != render(), "Free and synced panning move at different rates");

    Slot slot{};
    for (int code : {96, 98, 106, 127})
    {
        slot.rec[281] = (uint8_t)code;
        decodeProgram(slot, pv);
        CHECK(pv[P_DLRATIO] == (code <= 106 ? code - 96 : 0), "Packed Delay Ratio %d", code);
    }
}

static void testFx()
{
    for (int cfg = 0; cfg < 19; ++cfg)
        for (int rt = 0; rt < 16; rt += (cfg == 0 ? 1 : 5))
        {
            Rig r;
            r.pv[P_FXCFG] = cfg; r.pv[P_RVTYPE] = rt;
            r.pv[P_FXMORPH] = 127;
            r.pv[P_DLSEND] = 100; r.pv[P_RVSEND] = 100; r.pv[P_CHSEND] = 100; r.pv[P_DLFB] = 120; r.pv[P_RVDECAY] = 127;
            r.pv[P_DIST] = 60; r.pv[P_COMBOOST] = 120; r.pv[P_EQBASS] = 110; r.pv[P_EQTREB] = 20;
            r.pv[P_CHTYPE] = (cfg + rt) % 5; r.pv[P_PANDEP] = 90; r.pv[P_PANTYPE] = cfg % 4;
            bool fin = true;
            chord(r, {48, 60, 67});
            float pk = r.run(200, fin);
            for (int n : {48, 60, 67}) r.synth.noteOff(r.pv, n);
            pk = std::max(pk, r.run(300, fin));
            // extreme settings (feedback near 1, all sends high, serial): must stay finite and not run away
            CHECK(fin && pk < 12.0f, "stress: fx config %d reverb %d chorus %d finite/bounded (peak %.2f)", cfg, rt, r.pv[P_CHTYPE], pk);
        }
    // realistic settings: the plugin's output stays in range before its limiter
    float worst = 0.0f;
    for (int cfg = 0; cfg < 19; ++cfg)
        for (int rt = 0; rt < 16; rt += 3)
        {
            Rig r;
            r.pv[P_FXCFG] = cfg; r.pv[P_RVTYPE] = rt; r.pv[P_DLSEND] = 50; r.pv[P_RVSEND] = 60; r.pv[P_CHSEND] = 70;
            r.pv[P_FXMORPH] = rt % 2 == 0 ? 127 : 63;
            r.pv[P_DLFB] = 60; r.pv[P_RVDECAY] = 90; r.pv[P_CHTYPE] = (cfg + rt) % 5;
            bool fin = true;
            chord(r, {48, 60, 64, 67}, 120);
            float pk = r.run(250, fin);
            worst = std::max(worst, pk);
            CHECK(fin && pk < 1.6f, "fx config %d reverb %d at normal settings (peak %.2f)", cfg, rt, pk);
        }
    std::printf("  FX at normal settings, 4-note chord: worst peak %.2f\n", worst);
}

static void testArp()
{
    int pv[kNumParams];
    for (int i = 0; i < kNumParams; ++i) pv[i] = kParams[i].def;
    pv[P_ARPON] = 1; pv[P_ARPSYNC] = 4; pv[P_ARPORDER] = 0; pv[P_ARPOCT] = 1;
    Arp a;
    a.reset();
    a.noteOn(60, 100, false); a.noteOn(64, 100, false); a.noteOn(67, 100, false);
    std::vector<int> ons;
    ArpEvent ev[16];
    for (int b = 0; b < 200; ++b)
    {
        int n = a.process(pv, 128, SR, 120.0, ev, 16);
        for (int k = 0; k < n; ++k) if (ev[k].on) ons.push_back(ev[k].note);
    }
    // 200 * 128 samples at 120 bpm 16ths (5512.5 samples) = ~4.6 steps per second -> ~4-5 notes
    CHECK(ons.size() >= 4, "arp plays (%d notes)", (int)ons.size());
    if (ons.size() >= 4) CHECK(ons[0] == 60 && ons[1] == 64 && ons[2] == 67 && ons[3] == 72, "up order over 2 octaves: %d %d %d %d", ons[0], ons[1], ons[2], ons[3]);
}

[[maybe_unused]] static void testCpu()
{
    Rig r;
    for (int o = 0; o < 3; ++o) { int b = P_W1 + 34 * o; r.pv[b] = o == 1 ? WDblSaw : WSaw; r.pv[b + 25] = 60; r.pv[b + 13] = 90; }
    r.pv[P_FSLOPE] = 2; r.pv[P_FTYPE] = FLpBp; r.pv[P_FRES] = 90; r.pv[P_MIX_NZ] = 30;
    r.pv[P_DLSEND] = 60; r.pv[P_RVSEND] = 60; r.pv[P_CHSEND] = 60; r.pv[P_CHTYPE] = 2; r.pv[P_DIST] = 20; r.pv[P_COMBOOST] = 90;
    r.pv[P_MAXVOICES] = 8;
    chord(r, {36, 48, 55, 60, 64, 67, 71, 74});
    bool fin = true;
    auto t0 = std::chrono::steady_clock::now();
    const int blocks = (int)(10.0f * SR / 128.0f);
    r.run(blocks, fin);
    double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("  CPU: 8 voices (3 osc, dual filter, all FX) = %.2f %% of one core on this PC (10 s in %.3f s)\n", sec / 10.0 * 100.0, sec);
    CHECK(fin, "cpu run finite");
}

[[maybe_unused]] static void demos(const Banks& banks)
{
    struct D { int bank, prog; std::vector<int> notes; };
    std::vector<D> list = {{0, 0, {48, 55, 60, 64}}, {0, 4, {48, 60, 64, 67}}, {0, 9, {36}}, {0, 20, {48, 55, 60, 63}},
                           {0, 21, {60, 64, 67, 72}}, {0, 24, {48}}, {0, 47, {36}}, {1, 6, {60}}, {2, 0, {48, 60, 63, 67}},
                           {3, 10, {48, 55, 60}}, {8, 0, {36}}};
    for (auto& d : list)
    {
        const Slot* s = banks.find(d.bank, d.prog);
        if (!s) continue;
        Rig r;
        decodeProgram(*s, r.pv);
        std::vector<float> L, R;
        bool fin = true;
        for (int rep = 0; rep < 2; ++rep)
        {
            for (int n : d.notes) r.synth.noteOn(r.pv, n, 100);
            r.run(300, fin, &L, &R);
            for (int n : d.notes) r.synth.noteOff(r.pv, n);
            r.run(150, fin, &L, &R);
        }
        r.run(250, fin, &L, &R);
        float pk = 0.0f;
        for (float v : L) pk = std::max(pk, std::fabs(v));
        char path[128];
        std::string nm = programName(*s);
        for (char& c : nm) if (!std::isalnum((unsigned char)c)) c = '_';
        std::snprintf(path, sizeof(path), "build/demo_%c%03d_%s.wav", d.bank == 8 ? 'R' : 'A' + d.bank, d.prog, nm.c_str());
        writeWav(path, L, R);
        std::printf("  %s  peak %.3f%s\n", path, pk, fin ? "" : "  NOT FINITE");
        CHECK(fin, "%s finite", path);
        CHECK(pk > 0.003f, "%s makes sound", path);
    }
}

int main()
{
    testInflateStored();
    Banks banks;
    const char* zip = std::getenv("HN_ROM_ZIP");
    if (zip && *zip) testRom(zip, banks);
    else std::printf("  (HN_ROM_ZIP not set: ROM tests skipped)\n");
    testSynthBasics();
    testDeclick();
    testLfoSpeeds();
    testStereo();
    testFx();
    testArp();
#ifndef HN_ASAN
    testCpu();
    if (banks.any()) demos(banks);
#endif
    if (fails) { std::printf("dsp_test: %d FAILED\n", fails); return 1; }
    std::printf("dsp_test: all passed\n");
    return 0;
}

// hn_fx.h - HyperNova effects: the Supernova II's seven effects per program.
//
// SPDX-License-Identifier: MIT
//
// Voice sum -> Distortion -> EQ -> Comb -> dry and stereo FX sends -> Pan/Tremolo -> output Balance/Width.
// Chorus block types: Phaser, Chorus/Flanger, Quad Chorus, Ensemble, Rotary Speaker (Speed 2, Inertia, wheel
// threshold). Reverb: 4 gated types (tap clusters) and 12 rooms/plates (8-line feedback delay network) with early
// reflections. All buffers are allocated in prepare(); process() never allocates.
#pragma once
#include "hn_dsp.h"
#include "hn_params.h"
#include <vector>

namespace hn {

struct Delayline
{
    std::vector<float> b;
    int w = 0, mask = 0;
    void init(int minLen)
    {
        int n = 1;
        while (n < minLen) n <<= 1;
        b.assign((size_t)n, 0.0f);
        mask = n - 1;
        w = 0;
    }
    void clear() { std::fill(b.begin(), b.end(), 0.0f); w = 0; }
    inline void push(float x) { b[(size_t)w] = x; w = (w + 1) & mask; }
    inline float at(int d) const { return b[(size_t)((w - 1 - d) & mask)]; }            // d = 0: newest
    inline float frac(float d) const
    {
        if (d < 0.0f) d = 0.0f;
        int i = (int)d;
        float f = d - (float)i;
        return at(i) + (at(i + 1) - at(i)) * f;
    }
};

struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    inline float run(float x) { float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void shelf(bool high, float fs, float f0, float dB)
    {
        float A = std::pow(10.0f, dB / 40.0f), w = kTwoPi * f0 / fs, c = std::cos(w), s = std::sin(w);
        float al = s / 2.0f * std::sqrt(2.0f), sq = 2.0f * std::sqrt(A) * al;
        float a0;
        if (!high)
        {
            b0 = A * ((A + 1) - (A - 1) * c + sq); b1 = 2 * A * ((A - 1) - (A + 1) * c); b2 = A * ((A + 1) - (A - 1) * c - sq);
            a0 = (A + 1) + (A - 1) * c + sq; a1 = -2 * ((A - 1) + (A + 1) * c); a2 = (A + 1) + (A - 1) * c - sq;
        }
        else
        {
            b0 = A * ((A + 1) + (A - 1) * c + sq); b1 = -2 * A * ((A - 1) + (A + 1) * c); b2 = A * ((A + 1) + (A - 1) * c - sq);
            a0 = (A + 1) - (A - 1) * c + sq; a1 = 2 * ((A - 1) - (A + 1) * c); a2 = (A + 1) - (A - 1) * c - sq;
        }
        b0 /= a0; b1 /= a0; b2 /= a0; a1 /= a0; a2 /= a0;
    }
};

class Effects
{
public:
    double bpm = 120.0;
    float wheel = 0.0f;

    void prepare(float sr, int maxBlock)
    {
        sr_ = sr;
        maxBlock_ = maxBlock;
        monoBuf_.assign((size_t)maxBlock, 0.0f);
        inputL_.assign((size_t)maxBlock, 0.0f);
        inputR_.assign((size_t)maxBlock, 0.0f);
        for (auto* buffers : {&wetL_, &wetR_})
            for (auto& buffer : *buffers) buffer.assign((size_t)maxBlock, 0.0f);
        comb_[0].init(4096); comb_[1].init(4096);
        chL_.init(8192); chR_.init(8192);
        dlL_.init((int)(sr * 2.1f)); dlR_.init((int)(sr * 2.1f));
        gate_.init((int)(sr * 0.6f));
        er_.init((int)(sr * 0.2f));
        for (int i = 0; i < 8; ++i) fdn_[i].init(8192);
        for (int i = 0; i < 4; ++i) ap_[i].init(2048);
        reset();
    }

    void reset()
    {
        comb_[0].clear(); comb_[1].clear(); chL_.clear(); chR_.clear(); dlL_.clear(); dlR_.clear(); gate_.clear(); er_.clear();
        for (auto& d : fdn_) d.clear();
        for (auto& d : ap_) d.clear();
        for (auto& f : fdnLp_) f = 0.0f;
        for (auto& f : phz_) f = 0.0f;
        eqKey_ = -1;
        dlLpL_ = dlLpR_ = 0.0f;
        chSpeed_ = -1.0f;
        chFbL_ = chFbR_ = phFbL_ = phFbR_ = 0.0f;
        panPh_ = chPh_ = combPh_ = 0.0f;
    }

    // mono in (n frames) -> stereo out
    void process(const int* pv, const float* in, float* L, float* R, int n)
    {
        if (n > maxBlock_) n = maxBlock_;
        float* x = monoBuf_.data();
        for (int i = 0; i < n; ++i) x[i] = in[i];
        const bool bypass = pv[P_FXBYPASS] != 0;
        float dry = 1.0f;
        if (bypass)
        {
            std::fill_n(L, n, 0.0f);
            std::fill_n(R, n, 0.0f);
        }
        else
        {
            distortion(pv, x, n);
            eq(pv, x, n);
            comb(pv, x, n);
            dry = routing(pv, x, L, R, n);
        }
        panner(pv, x, L, R, n, dry, bypass);
    }

private:
    float sr_ = 44100.0f;
    int maxBlock_ = 512;
    std::vector<float> monoBuf_, inputL_, inputR_;
    std::vector<float> wetL_[3], wetR_[3];
    Biquad lo_, hi_;
    int eqKey_ = -1;
    Delayline comb_[2];
    float combPh_ = 0.0f;
    Delayline chL_, chR_;
    float chPh_ = 0.0f, chSpeed_ = -1.0f, chFbL_ = 0.0f, chFbR_ = 0.0f;
    float phz_[12] = {};
    float phFbL_ = 0.0f, phFbR_ = 0.0f;
    Delayline dlL_, dlR_;
    float dlLpL_ = 0.0f, dlLpR_ = 0.0f;
    Delayline gate_, er_;
    Delayline fdn_[8], ap_[4];
    float fdnLp_[8] = {};
    float panPh_ = 0.0f;

    float syncSec(int idx) const { return idx > 0 && idx < 35 ? kSyncQN[idx] * 60.0f / (float)std::max(20.0, bpm) : 0.0f; }
    static float rateHz(int v, float lo, float hi) { return lo * std::pow(hi / lo, clampf((float)v / 127.0f, 0.0f, 1.0f)); }

    // ------------------------------------------------------------------------------------------------- distortion
    void distortion(const int* pv, float* x, int n)
    {
        float a = clampf(uni(pv[P_DIST]) + bip(pv[P_DISTWH]) * wheel, 0.0f, 1.0f);
        if (a <= 0.001f) return;
        // up to +24 dB of drive into a soft clipper; make-up gain 1/sqrt(drive) (Gain Comp moves it between
        // 1/drive and none), so the level rises moderately and the filter's tone still comes through
        const float drive = 1.0f + 15.0f * a * a;
        const float c = bip(pv[P_DISTCURVE]);
        const float comp = bip(pv[P_DISTCOMP]);
        float out = uni(pv[P_DISTOUT]) * std::pow(drive, -0.5f - 0.5f * comp);
        for (int i = 0; i < n; ++i)
        {
            float y = x[i] * drive;
            if (c < 0.0f) y += -c * 0.5f * y * y;
            y = fastTanh(y);
            if (c > 0.0f) y = fastTanh(y * (1.0f + 3.0f * c));
            x[i] = y * out;
        }
    }

    // ------------------------------------------------------------------------------------------------- EQ
    void eq(const int* pv, float* x, int n)
    {
        int key = pv[P_EQBASS] * 128 + pv[P_EQTREB];
        if (pv[P_EQBASS] == 64 && pv[P_EQTREB] == 64) return;
        if (key != eqKey_)
        {
            eqKey_ = key;
            lo_.shelf(false, sr_, 180.0f, bip(pv[P_EQBASS]) * 15.0f);
            hi_.shelf(true, sr_, 4500.0f, bip(pv[P_EQTREB]) * 15.0f);
        }
        for (int i = 0; i < n; ++i) x[i] = hi_.run(lo_.run(x[i]));
    }

    // ------------------------------------------------------------------------------------------------- comb
    void comb(const int* pv, float* x, int n)
    {
        float boost = clampf(bip(pv[P_COMBOOST]) + bip(pv[P_COMBBWH]) * wheel, -1.0f, 1.0f);
        if (std::fabs(boost) < 0.01f) { for (int i = 0; i < n; ++i) { comb_[0].push(0.0f); comb_[1].push(0.0f); } return; }
        float fu = (float)pv[P_COMBFREQ] + bip(pv[P_COMBFWH]) * wheel * 127.0f;
        float f = 40.0f * fastExp2(clampf(fu, 0.0f, 127.0f) * (7.0f / 127.0f));
        float period = clampf(sr_ / f, 2.0f, 4000.0f);
        float spread = bip(pv[P_COMBSPR]);
        float period2 = clampf(period * fastExp2(std::fabs(spread) * 0.5f), 2.0f, 4000.0f);
        float depth = bip(pv[P_COMBDEP]);
        int sync = pv[P_COMBSYNC];
        float hz = sync > 0 ? 1.0f / std::max(1e-3f, syncSec(sync)) : rateHz(pv[P_COMBSPD], 0.03f, 12.0f);
        float fb = boost * 0.92f;
        float fb2 = spread < 0.0f ? -fb : fb;
        float norm = 1.0f - 0.5f * std::fabs(fb);
        for (int i = 0; i < n; ++i)
        {
            combPh_ += hz / sr_;
            if (combPh_ >= 1.0f) combPh_ -= 1.0f;
            float l = fastSin01(combPh_);
            float m1 = 1.0f + 0.3f * std::fabs(depth) * l;
            float m2 = 1.0f + 0.3f * depth * l;
            float y1 = x[i] + fb * comb_[0].frac(period * m1 - 1.0f);
            float y2 = x[i] + fb2 * comb_[1].frac(period2 * m2 - 1.0f);
            comb_[0].push(y1);
            comb_[1].push(y2);
            x[i] = 0.5f * (y1 + y2) * norm;
        }
    }

    // ------------------------------------------------------------------------------------------------- pan / trem
    static float panPosition(int raw)
    {
        const int offset = raw - 64;
        return (float)offset / (offset < 0 ? 64.0f : 63.0f);
    }

    void panner(const int* pv, const float* x, float* L, float* R, int n, float dry, bool bypass)
    {
        const float pos = panPosition(pv[P_PAN]);
        const float depth = bypass ? 0.0f : uni(pv[P_PANDEP]);
        const int type = pv[P_PANTYPE];
        const float period = syncSec(pv[P_PANSYNC]);
        const float hz = period > 0.0f ? 1.0f / period : rateHz(pv[P_PANSPD], 0.05f, 15.0f);
        const float step = hz / sr_;
        const float balance = panPosition(pv[P_OUTBAL]);
        const float gainL = 1.0f - std::max(balance, 0.0f);
        const float gainR = 1.0f + std::min(balance, 0.0f);
        const float width = (float)pv[P_OUTWIDTH] * 0.01f;
        const bool panWet = pv[P_PANFX] != 0;
        for (int i = 0; i < n; ++i)
        {
            float p = pos, amp = 1.0f;
            if (depth > 0.0f)
            {
                float s = fastSin01(panPh_);
                if (type == 0) p += depth * s;
                else if (type == 1) amp = 1.0f - depth * 0.5f * (1.0f + s);
                else if (type == 2) p += depth * (2.0f * panPh_ - 1.0f);
                else p += depth * (1.0f - 2.0f * panPh_);
            }
            panPh_ += step;
            if (panPh_ >= 1.0f) panPh_ -= 1.0f;
            const float a = (clampf(p, -1.0f, 1.0f) + 1.0f) * 0.125f;
            const float gl = amp * fastSin01(a + 0.25f) * 1.4142f;
            const float gr = amp * fastSin01(a) * 1.4142f;
            float l = L[i], r = R[i];
            const float drySample = dry * x[i];
            if (panWet)
            {
                const float mono = drySample + 0.5f * (l + r);
                l = mono * gl;
                r = mono * gr;
            }
            else
            {
                l = drySample * gl + amp * l;
                r = drySample * gr + amp * r;
            }
            if (width != 1.0f)
            {
                const float mid = 0.5f * (l + r);
                const float side = 0.5f * width * (l - r);
                l = mid + side;
                r = mid - side;
            }
            L[i] = l * gainL;
            R[i] = r * gainR;
        }
    }

    // ------------------------------------------------------------------------------------------------- routing
    enum Blk { D = 0, Rv = 1, C = 2 };

    float send(const int* pv, int blk) const
    {
        switch (blk)
        {
            case D: return clampf(uni(pv[P_DLSEND]) + bip(pv[P_DLWH]) * wheel, 0.0f, 1.0f);
            case Rv: return clampf(uni(pv[P_RVSEND]) + bip(pv[P_RVWH]) * wheel, 0.0f, 1.0f);
            default:
                if (pv[P_CHWMODE] == 1) return uni(pv[P_CHSEND]);
                return clampf(uni(pv[P_CHSEND]) + bip(pv[P_CHWH]) * wheel, 0.0f, 1.0f);
        }
    }

    // wet-only output of a block into (oL, oR)
    void wet(const int* pv, int blk, const float* iL, const float* iR, float* oL, float* oR, int n)
    {
        if (blk == D) delay(pv, iL, iR, oL, oR, n);
        else if (blk == Rv) reverb(pv, iL, iR, oL, oR, n);
        else chorus(pv, iL, iR, oL, oR, n);
    }

    // Interpolate the connections from parallel sends to the chosen graph, evaluating each FX only once.
    // Each serial insert keeps some of its input. Track that dry component separately from the wet returns.
    float routing(const int* pv, const float* x, float* L, float* R, int n)
    {
        static const int order[19][3] = {{D, Rv, C}, {D, Rv, C}, {D, C, Rv}, {Rv, D, C}, {Rv, C, D}, {C, D, Rv}, {C, Rv, D},
                                         {D, Rv, C}, {D, C, Rv}, {Rv, D, C}, {Rv, C, D}, {C, D, Rv}, {C, Rv, D},
                                         {D, Rv, C}, {Rv, D, C}, {C, D, Rv}, {Rv, C, D}, {D, C, Rv}, {D, Rv, C}};
        const int cfg = pv[P_FXCFG];
        const float morph = cfg == 0 ? 0.0f : uni(pv[P_FXMORPH]);
        const int* blocks = order[morph == 0.0f ? 0 : cfg];
        const float sends[3] = {send(pv, blocks[0]), send(pv, blocks[1]), send(pv, blocks[2])};
        const float keepA = 1.0f - 0.5f * sends[0];
        const float keepB = 1.0f - 0.5f * sends[1];
        const float keepC = 1.0f - 0.5f * sends[2];
        float inputDry[3] = {1.0f, 1.0f, 1.0f};
        float fromA[3] = {};
        float fromB[3] = {};
        float output[3] = {1.0f, 1.0f, 1.0f};
        float outputDry = 1.0f;
        if (cfg >= 1 && cfg <= 6)       // A > B > C
        {
            inputDry[1] = keepA; inputDry[2] = keepA * keepB;
            fromA[1] = 1.0f; fromA[2] = keepB; fromB[2] = 1.0f;
            output[0] = keepB * keepC; output[1] = keepC;
            outputDry = keepA * keepB * keepC;
        }
        else if (cfg >= 7 && cfg <= 12) // A + [B > C]
        {
            inputDry[2] = keepB; fromB[2] = 1.0f;
            output[1] = keepC;
        }
        else if (cfg >= 13 && cfg <= 15) // A > [B + C]
        {
            inputDry[1] = inputDry[2] = keepA; fromA[1] = fromA[2] = 1.0f;
            outputDry = keepA;
        }
        else if (cfg >= 16)             // [A + B] > C
        {
            fromA[2] = fromB[2] = 1.0f;
            output[0] = output[1] = keepC;
            outputDry = keepC;
        }

        std::fill_n(L, n, 0.0f);
        std::fill_n(R, n, 0.0f);
        for (int k = 0; k < 3; ++k)
        {
            const float* inL = x;
            const float* inR = x;
            float* wL = wetL_[k].data();
            float* wR = wetR_[k].data();
            if (sends[k] <= 0.0f)
            {
                std::fill_n(wL, n, 0.0f);
                std::fill_n(wR, n, 0.0f);
                continue;
            }
            const float a = morph * fromA[k], b = morph * fromB[k];
            if (a != 0.0f || b != 0.0f)
            {
                const float gain = 1.0f + morph * (inputDry[k] - 1.0f);
                for (int i = 0; i < n; ++i)
                {
                    const float dry = gain * x[i];
                    const float wetA_L = a * wetL_[0][i], wetA_R = a * wetR_[0][i];
                    const float wetB_L = b != 0.0f ? b * wetL_[1][i] : 0.0f;
                    const float wetB_R = b != 0.0f ? b * wetR_[1][i] : 0.0f;
                    inputL_[i] = dry + wetA_L + wetB_L;
                    inputR_[i] = dry + wetA_R + wetB_R;
                }
                inL = inputL_.data(); inR = inputR_.data();
            }
            wet(pv, blocks[k], inL, inR, wL, wR, n);
            const float gain = 1.0f + morph * (output[k] - 1.0f);
            for (int i = 0; i < n; ++i)
            {
                wL[i] *= sends[k]; wR[i] *= sends[k];
                L[i] += gain * wL[i]; R[i] += gain * wR[i];
            }
        }
        return uni(pv[P_FXDRY]) * (1.0f + morph * (outputDry - 1.0f));
    }

    // ------------------------------------------------------------------------------------------------- delay
    void delay(const int* pv, const float* iL, const float* iR, float* oL, float* oR, int n)
    {
        static const float ratioL[13] = {1, 1, 0.75f, 1, 0.66f, 1, 0.5f, 1, 0.33f, 1, 0.25f, 1, 0};
        static const float ratioR[13] = {1, 0.75f, 1, 0.66f, 1, 0.5f, 1, 0.33f, 1, 0.25f, 1, 0, 1};
        int sync = pv[P_DLSYNC];
        float sec = sync > 0 ? syncSec(sync) : 0.001f + 1.999f * uni(pv[P_DLTIME]) * uni(pv[P_DLTIME]);
        sec = clampf(sec, 0.001f, 2.0f);
        int r = pv[P_DLRATIO];
        float dL = clampf(sec * ratioL[r] * sr_, 1.0f, sr_ * 2.0f), dR = clampf(sec * ratioR[r] * sr_, 1.0f, sr_ * 2.0f);
        float fb = uni(pv[P_DLFB]) * 0.97f;
        float damp = 1.0f - 0.95f * uni(pv[P_DLDAMP]);
        float width = uni(pv[P_DLWIDTH]);
        for (int i = 0; i < n; ++i)
        {
            float m = 0.5f * (iL[i] + iR[i]);
            float inL = m + (iL[i] - m) * width, inR = m + (iR[i] - m) * width;
            float yL = ratioL[r] > 0 ? dlL_.frac(dL - 1.0f) : 0.0f;
            float yR = ratioR[r] > 0 ? dlR_.frac(dR - 1.0f) : 0.0f;
            dlLpL_ += damp * (yL - dlLpL_);
            dlLpR_ += damp * (yR - dlLpR_);
            // width also spreads the feedback (ping-pong at full width)
            float fL = dlLpL_ * (1.0f - width * 0.5f) + dlLpR_ * width * 0.5f;
            float fR = dlLpR_ * (1.0f - width * 0.5f) + dlLpL_ * width * 0.5f;
            dlL_.push(inL + fb * fL);
            dlR_.push(inR + fb * fR);
            const float mid = 0.5f * (yL + yR);
            const float side = 0.5f * width * (yL - yR);
            oL[i] = mid + side; oR[i] = mid - side;
        }
    }

    // ------------------------------------------------------------------------------------------------- reverb
    void reverb(const int* pv, const float* iL, const float* iR, float* oL, float* oR, int n)
    {
        const int type = pv[P_RVTYPE];
        const float decay = uni(pv[P_RVDECAY]);
        const float damp = 0.05f + 0.9f * (1.0f - uni(pv[P_RVDAMP]));
        const float erLvl = (float)pv[P_RVER] / 7.0f;
        if (type < 4)
        {
            // gated types: 24 taps over the gate time, shaped (reverse/rising rise, gentle flat, falling decays)
            const float gateSec = 0.08f + 0.42f * decay;
            for (int i = 0; i < n; ++i)
            {
                float m = 0.5f * (iL[i] + iR[i]);
                gate_.push(m);
                float sl = 0.0f, sr = 0.0f;
                for (int t = 0; t < 24; ++t)
                {
                    float pos = (float)(t + 1) / 24.0f;
                    float g = type == 0 ? pos * pos : (type == 1 ? 0.4f + 0.6f * pos : (type == 2 ? 1.0f : 1.0f - 0.7f * pos));
                    float v = gate_.at((int)(pos * gateSec * sr_ * (0.9f + 0.1f * (float)((t * 7) % 5) / 5.0f))) * g;
                    if (t & 1) sr += v; else sl += v;
                }
                oL[i] = sl * 0.12f; oR[i] = sr * 0.12f;
            }
            return;
        }
        // rooms and plates: 8-line FDN, size by type
        static const float sizeOf[12] = {0.12f, 0.2f, 0.28f, 0.42f, 0.5f, 0.58f, 0.5f, 0.6f, 0.75f, 0.85f, 0.8f, 1.0f};
        static const int base[8] = {1117, 1277, 1423, 1553, 1747, 1871, 2003, 2203};
        const float size = sizeOf[type - 4];
        const bool plate = type == 10 || type == 11 || type == 14 || type == 15;
        const float rt60 = 0.15f + 11.0f * decay * decay * (0.4f + 0.6f * size);
        int len[8];
        float g[8];
        for (int k = 0; k < 8; ++k)
        {
            len[k] = (int)((float)base[k] * size * 1.6f * sr_ / 44100.0f) + 20;
            g[k] = std::pow(10.0f, -3.0f * (float)len[k] / (rt60 * sr_));
        }
        static const int erTap[6] = {173, 411, 701, 1021, 1543, 2083};
        for (int i = 0; i < n; ++i)
        {
            float m = 0.5f * (iL[i] + iR[i]);
            er_.push(m);
            float x = m;
            // input diffusion (plates diffuse more)
            for (int a = 0; a < (plate ? 4 : 2); ++a)
            {
                static const int apl[4] = {142, 107, 379, 277};
                float d = ap_[a].at(apl[a]);
                float v = x + 0.6f * d;
                ap_[a].push(v);
                x = d - 0.6f * v;
            }
            float o[8];
            for (int k = 0; k < 8; ++k)
            {
                o[k] = fdn_[k].at(len[k]);
                fdnLp_[k] += damp * (o[k] - fdnLp_[k]);
                o[k] = fdnLp_[k] * g[k];
            }
            // Hadamard mix
            float h[8];
            for (int k = 0; k < 8; ++k) h[k] = o[k];
            for (int s = 1; s < 8; s <<= 1)
                for (int k = 0; k < 8; k += 2 * s)
                    for (int j = k; j < k + s; ++j) { float a2 = h[j], b2 = h[j + s]; h[j] = a2 + b2; h[j + s] = a2 - b2; }
            for (int k = 0; k < 8; ++k) fdn_[k].push(x * 0.35f + h[k] * 0.35355f);
            float erL = 0.0f, erR = 0.0f;
            for (int t = 0; t < 6; ++t) { float v = er_.at((int)((float)erTap[t] * (0.4f + size))); if (t & 1) erR += v; else erL += v; }
            // Both returns read all eight lines. Orthogonal sign patterns share the energy of the
            // shorter taps and keep the coherent component of the feedback network centered.
            const float lateL = (o[0] - o[1]) + (o[2] - o[3]) + (o[4] - o[5]) + (o[6] - o[7]);
            const float lateR = (o[0] + o[1]) - (o[2] + o[3]) + (o[4] + o[5]) - (o[6] + o[7]);
            oL[i] = lateL * 0.15556f + erL * erLvl * 0.25f;
            oR[i] = lateR * 0.15556f + erR * erLvl * 0.25f;
        }
    }

    // ------------------------------------------------------------------------------------------------- chorus block
    inline float lfoShape(float ph, float w) const
    {
        float tri = ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
        float s = fastSin01(ph);
        return tri + (s - tri) * std::fabs(w);
    }

    void chorus(const int* pv, const float* iL, const float* iR, float* oL, float* oR, int n)
    {
        const int type = pv[P_CHTYPE];
        int sync = pv[P_CHSYNC];
        float target = sync > 0 ? 1.0f / std::max(1e-3f, syncSec(sync)) : rateHz(pv[P_CHSPD], 0.03f, 12.0f);
        if (pv[P_CHWMODE] == 1 && wheel * 127.0f >= (float)pv[P_CHWH]) target = rateHz(pv[P_CHSPD2], 0.03f, 12.0f);
        if (chSpeed_ < 0.0f) chSpeed_ = target;
        const float inertia = 1.0f - std::exp(-(float)n / (sr_ * (0.02f + 3.0f * uni(pv[P_CHINERT]))));
        chSpeed_ += (target - chSpeed_) * inertia;
        const float depth = uni(pv[P_CHDEP]);
        const float fb = bip(pv[P_CHFB]) * 0.9f;
        const float width = uni(pv[P_CHWIDTH]);
        const float wv = bip(pv[P_CHWAVE]);
        const float baseMs = type == 1 ? 0.3f + 25.0f * uni(pv[P_CHDELAY]) : 6.0f + 20.0f * uni(pv[P_CHDELAY]);
        const float base = baseMs * 0.001f * sr_;
        const float inc = chSpeed_ / sr_;
        for (int i = 0; i < n; ++i)
        {
            chPh_ += inc;
            if (chPh_ >= 1.0f) chPh_ -= 1.0f;
            float m = 0.5f * (iL[i] + iR[i]);
            float xl = m + (iL[i] - m) * width, xr = m + (iR[i] - m) * width;
            float yl = 0.0f, yr = 0.0f;
            if (type == 0)   // phaser: 6 all-passes per side
            {
                float swL = lfoShape(chPh_, wv), ph2 = chPh_ + 0.25f * width; if (ph2 >= 1.0f) ph2 -= 1.0f;
                float swR = lfoShape(ph2, wv);
                float fL = 300.0f * fastExp2(2.5f * depth * (swL + 1.0f)), fR = 300.0f * fastExp2(2.5f * depth * (swR + 1.0f));
                float aL = (1.0f - kPi * fL / sr_) / (1.0f + kPi * fL / sr_), aR = (1.0f - kPi * fR / sr_) / (1.0f + kPi * fR / sr_);
                float vL = xl + fb * phFbL_, vR = xr + fb * phFbR_;
                for (int s = 0; s < 6; ++s)
                {
                    float o1 = aL * vL + phz_[s]; phz_[s] = vL - aL * o1; vL = o1;
                    float o2 = aR * vR + phz_[6 + s]; phz_[6 + s] = vR - aR * o2; vR = o2;
                }
                phFbL_ = vL; phFbR_ = vR;
                yl = vL; yr = vR;
                oL[i] = yl; oR[i] = yr;
                continue;
            }
            chL_.push(xl + fb * chFbL_);
            chR_.push(xr + fb * chFbR_);
            float d = base * (type == 1 ? 0.9f : 0.5f) * depth;
            if (type == 1)          // chorus / flanger: one tap per side
            {
                float ph2 = chPh_ + 0.5f * width; if (ph2 >= 1.0f) ph2 -= 1.0f;
                yl = chL_.frac(base + d * lfoShape(chPh_, wv));
                yr = chR_.frac(base + d * lfoShape(ph2, wv));
            }
            else if (type == 2)     // quad chorus: four taps
            {
                for (int t = 0; t < 4; ++t)
                {
                    float p = chPh_ + 0.25f * (float)t; if (p >= 1.0f) p -= 1.0f;
                    float v = (t & 1 ? chR_ : chL_).frac(base + d * lfoShape(p, wv));
                    if (t & 1) yr += v * 0.7f; else yl += v * 0.7f;
                }
            }
            else if (type == 3)     // ensemble: three phases, slow + fast modulation
            {
                for (int t = 0; t < 3; ++t)
                {
                    float p = chPh_ + (float)t / 3.0f; if (p >= 1.0f) p -= 1.0f;
                    float p2 = p * 7.0f; p2 -= std::floor(p2);
                    float v = chL_.frac(base + d * (fastSin01(p) + 0.15f * fastSin01(p2)));
                    yl += v * (t == 2 ? 0.35f : 0.5f);
                    yr += v * (t == 0 ? 0.35f : 0.5f);
                }
            }
            else                    // rotary: Doppler on a short delay + amplitude rotation, rotor slightly slower
            {
                float s = fastSin01(chPh_);
                float dop = 1.0f + 0.5f * (depth + 0.2f) * s;
                yl = chL_.frac(base * 0.25f * dop) * (1.0f + 0.5f * s);
                yr = chR_.frac(base * 0.25f * (2.0f - dop)) * (1.0f - 0.5f * s);
            }
            chFbL_ = yl; chFbR_ = yr;
            if (type >= 2)
            {
                const float mid = 0.5f * (yl + yr);
                const float side = 0.5f * width * (yl - yr);
                yl = mid + side; yr = mid - side;
            }
            oL[i] = yl; oR[i] = yr;
        }
    }
};

} // namespace hn

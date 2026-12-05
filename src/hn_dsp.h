// hn_dsp.h - HyperNova building blocks: maths helpers, oscillator, filter, envelope, LFO. No framework, no allocation.
//
// SPDX-License-Identifier: MIT
//
// Behaviour follows the Supernova II manual (OS 2.0): virtual sync (one oscillator holds its own "virtual slave"),
// sync key follow, sync skew, formant width, hardness, double saw; 12/18/24 dB filter with LPF/BPF/HPF and the
// nine dual "special" types; envelopes with delay, sustain rate, sustain time, A-D repeat, key and level tracking;
// LFOs with slow/normal/fast ranges, offset, delay (fade in/out, gate), slew and tempo sync.
// The exact curves of the original are not published; the scalings here are chosen by ear (docs/DESIGN.md).
#pragma once
#include <cmath>
#include <cstdint>

namespace hn {

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 6.28318530717959f;

inline float clampf(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
inline float bip(int v) { return (float)(v - 64) * (1.0f / 64.0f); }   // -1 .. +0.984
inline float uni(int v) { return (float)v * (1.0f / 127.0f); }

// 2^x for |x| < ~30, ~1e-4 relative error, no libm call (used per control tick, many times per voice).
inline float fastExp2(float x)
{
    x = clampf(x, -30.0f, 30.0f);
    float fl = std::floor(x);
    float f = x - fl;
    float p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f)));
    union { float f; int32_t i; } u;
    u.i = ((int32_t)fl + 127) << 23;
    return p * u.f;
}

// cubic soft clip: linear near 0, smooth to +-1 at |x| = 1.5, no division
inline float softClip(float x)
{
    x = x < -1.5f ? -1.5f : (x > 1.5f ? 1.5f : x);
    return x - (4.0f / 27.0f) * x * x * x;
}

// tan(x) for 0 <= x < ~1.45 (Pade), used for filter coefficients at control rate
inline float fastTan(float x) { float x2 = x * x; return x * (15.0f - x2) / (15.0f - 6.0f * x2); }

inline float fastTanh(float x)
{
    x = clampf(x, -4.5f, 4.5f);
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// sin(2*pi*p) for p in [0,1): parabolic approximation with one correction step (error < 0.1 %).
inline float fastSin01(float p)
{
    float x = p < 0.5f ? p : p - 1.0f;          // -0.5 .. 0.5
    float y = 8.0f * x - 16.0f * x * std::fabs(x);
    return 0.225f * (y * std::fabs(y) - y) + y;
}

struct Rng
{
    uint32_t s = 0x9E3779B9u;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float bipolar() { return (float)(int32_t)next() * (1.0f / 2147483648.0f); }
    float unit() { return (float)(next() >> 8) * (1.0f / 16777216.0f); }
};

// Supernova time knobs (envelopes, LFO delay, slew): 0 = instant, 127 = about 20 s, exponential in between.
inline float knobSeconds(int v, float maxSec = 20.0f)
{
    if (v <= 0) return 0.0f;
    return maxSec * (fastExp2((float)v * (14.0f / 127.0f)) - 1.0f) * (1.0f / 16383.0f);
}

// PolyBLEP residual for a step of height 1 at phase 0 with phase increment dt.
inline float polyBlep(float t, float dt)
{
    if (dt <= 0.0f) return 0.0f;
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

// ---------------------------------------------------------------------------------------------------------------
// Oscillator. One instance per oscillator per voice.
// ---------------------------------------------------------------------------------------------------------------
enum OscWave { WSquare = 0, WSaw = 1, WIn1 = 2, WIn2 = 3, WDblSaw = 4 };

struct OscParams            // per control tick
{
    float inc = 0.0f;       // master phase increment (cycles per sample)
    int wave = WSaw;
    float pw = 0.5f;        // pulse width (square) 0.01..0.5
    float dblOffset = 0.0f; // double saw phase offset in cycles (any value, wraps)
    float syncRatio = 1.0f; // virtual slave / master frequency (1 = no sync)
    float skew = 0.0f;      // phase warp a (> -1): p' = p(1+a)/(1+a p); 0 = none
    float formant = 1.0f;   // level kept from one slave cycle to the next (1 = all)
    float hard = 1.0f;      // 0 = sine, 1 = raw (band-limited) wave
    float lpG = 1.0f;       // hardness low-pass coefficient (1 = bypass)
    float fm = 0.0f;        // phase modulation input scale (cycles per unit of modulator)
};

struct Osc
{
    float ph = 0.0f, sph = 0.0f, gain = 1.0f, lp1 = 0.0f, lp2 = 0.0f, lastRaw = 0.0f;

    void reset(float phase) { ph = phase; sph = phase; gain = 1.0f; lp1 = lp2 = 0.0f; lastRaw = 0.0f; }

    static inline float warp(float p, float a) { return a == 0.0f ? p : p * (1.0f + a) / (1.0f + a * p); }
    static inline float warpInv(float q, float a) { return a == 0.0f ? q : q / (1.0f + a - a * q); }

    // naive wave value at warped phase q, plus band-limiting corrections for the edges inside this sample.
    static inline float shape(int wave, float q, float pw, float dtq)
    {
        if (wave == WSquare)
        {
            float v = q < pw ? 1.0f : -1.0f;
            v += polyBlep(q, dtq);
            float t = q - pw; if (t < 0.0f) t += 1.0f;
            v -= polyBlep(t, dtq);
            return v;
        }
        float v = 2.0f * q - 1.0f;     // rising saw (the Supernova's is drawn rising)
        v -= polyBlep(q, dtq);
        return v;
    }

    // One sample. 'mod' is the modulating signal for FM (phase modulation), already scaled by p.fm.
    inline float tick(const OscParams& p, float mod)
    {
        if (p.wave == WIn1 || p.wave == WIn2) { ph += p.inc; if (ph >= 1.0f) ph -= 1.0f; return 0.0f; }
        ph += p.inc;
        bool masterWrap = false;
        if (ph >= 1.0f) { ph -= 1.0f; masterWrap = true; }
        float out;
        const bool sync = p.syncRatio > 1.001f;
        float base = ph;
        if (mod != 0.0f) { base += mod * p.fm; base -= std::floor(base); }
        if (sync)
        {
            float sinc = p.inc * p.syncRatio;
            if (masterWrap) { sph = ph * p.syncRatio; gain = 1.0f; }
            else { sph += sinc; if (sph >= 1.0f) { sph -= std::floor(sph); gain *= p.formant; } }
            float q = warp(sph, p.skew);
            out = gain * shape(p.wave == WDblSaw ? WSaw : p.wave, q, p.pw, sinc * (1.0f + std::fabs(p.skew)));
            // the master reset is a step from the last slave value to the new one: band-limit it (one-sided BLEP)
            if (masterWrap) out += 0.5f * (out - lastRaw) * polyBlep(ph, p.inc);
            lastRaw = out;
        }
        else
        {
            float dtq = p.inc * (1.0f + std::fabs(p.skew));
            float q = warp(base, p.skew);
            if (p.wave == WDblSaw)
            {
                float q2 = base + p.dblOffset;
                q2 -= std::floor(q2);
                q2 = warp(q2, p.skew);
                out = shape(WSaw, q, 0.5f, dtq) + shape(WSaw, q2, 0.5f, dtq);
            }
            else out = shape(p.wave, q, p.pw, dtq);
            lastRaw = out;
        }
        // hardness: two one-pole low-passes, then a blend toward a sine at the same phase (0 = pure sine)
        if (p.lpG < 0.999f)
        {
            lp1 += p.lpG * (out - lp1);
            lp2 += p.lpG * (lp1 - lp2);
            out = lp2;
        }
        else { lp1 = lp2 = out; }
        if (p.hard < 0.999f)
        {
            float s = fastSin01(sync ? warp(sph, p.skew) : base);
            out = s + (out - s) * p.hard;
        }
        return out;
    }
};

// ---------------------------------------------------------------------------------------------------------------
// State-variable filter (topology-preserving transform). g = tan(pi fc / fs), k = 1/Q.
// ---------------------------------------------------------------------------------------------------------------
struct Svf
{
    float s1 = 0.0f, s2 = 0.0f;
    void reset() { s1 = s2 = 0.0f; }
    // returns lp, writes bp and hp
    // a1 = 1 / (1 + g (g + k)), computed once per control tick
    inline float run(float x, float g, float k, float a1, float& bp, float& hp)
    {
        float v3 = x - s2;
        float v1 = a1 * (s1 + g * v3);
        // the band state saturates like an analogue filter's integrator: resonance stays loud but bounded
        v1 = 2.5f * softClip(v1 * 0.4f);
        float v2 = s2 + g * v1;
        s1 = 2.0f * v1 - s1;
        s2 = 2.0f * v2 - s2;
        bp = v1;
        float lp = v2;
        hp = x - k * v1 - lp;
        return lp;
    }
};

enum FilterType { FLP, FBP, FHP, FResLP, FResBP, FResHP, FNotch, FLpLp, FBpBp, FHpHp, FLpBp, FBpHp };

struct FilterParams        // per control tick
{
    int type = FLP, slope = 0;       // slope 0/1/2 = 12/18/24 dB
    float g1 = 0.5f, g2 = 0.5f;      // tan(pi f/fs) for element 1 and 2 (2 = special width offset)
    float k = 1.4f;                  // damping from resonance
    float drive = 1.0f, driveNorm = 1.0f, curve = 0.0f, outGain = 1.0f;
    float a11 = 0.5f, a12 = 0.5f, a1g = 0.5f;   // 1/(1+g(g+k)) for element 1, element 2, and the gentle first stage

    void update()
    {
        a11 = 1.0f / (1.0f + g1 * (g1 + k));
        a12 = 1.0f / (1.0f + g2 * (g2 + k));
        a1g = 1.0f / (1.0f + g1 * (g1 + 1.85f));
        driveNorm = 1.0f / softClip(drive < 1.5f ? drive : 1.5f);
    }
};

struct Filter
{
    Svf a, b;
    float op = 0.0f;
    void reset() { a.reset(); b.reset(); op = 0.0f; }

    static inline float pick(int mode, float lp, float bp, float hp) { return mode == 0 ? lp : (mode == 1 ? bp : hp); }

    inline float tick(float x, const FilterParams& p)
    {
        // overdrive: saturation before the filter; 'curve' adds asymmetric (negative) or symmetric (positive) colour
        if (p.drive > 1.001f || p.curve != 0.0f)
        {
            float d = x * p.drive;
            if (p.curve < 0.0f) d += -p.curve * 0.35f * d * d;               // even harmonics
            d = softClip(d);
            if (p.curve > 0.0f) d = softClip(d * (1.0f + 2.0f * p.curve)); // harder clip
            x = d * p.driveNorm;
        }
        float bp, hp, bp2, hp2, lp, lp2, y;
        switch (p.type)
        {
            case FLP: case FBP: case FHP:
            {
                const int mode = p.type;
                if (p.slope == 0)
                {
                    lp = a.run(x, p.g1, p.k, p.a11, bp, hp);
                    y = pick(mode, lp, bp, hp);
                }
                else
                {
                    // first stage gentle, second stage carries the resonance
                    lp = a.run(x, p.g1, 1.85f, p.a1g, bp, hp);
                    float s1 = pick(mode, lp, bp, hp);
                    lp2 = b.run(s1, p.g1, p.k, p.a11, bp2, hp2);
                    float s2 = pick(mode, lp2, bp2, hp2);
                    // 18 dB: a blend of the 2- and 4-pole outputs (a 3-pole SVF does not exist)
                    y = p.slope == 1 ? 0.35f * s1 + 0.65f * s2 : s2;
                }
                break;
            }
            case FResLP: case FResBP: case FResHP:
            {
                const int mode = p.type - FResLP;
                // "hyper resonant": two resonant stages in series; take one stage's peak gain back out
                lp = a.run(x, p.g1, p.k, p.a11, bp, hp);
                float s1 = pick(mode, lp, bp, hp) * std::sqrt(p.k * 0.5f);
                lp2 = b.run(s1, p.g2, p.k, p.a12, bp2, hp2);
                y = pick(mode, lp2, bp2, hp2) * std::sqrt(p.k * 0.5f);
                break;
            }
            case FNotch:
            {
                lp = a.run(x, p.g1, p.k, p.a11, bp, hp);
                lp2 = b.run(x, p.g2, p.k, p.a12, bp2, hp2);
                y = lp + hp2;
                break;
            }
            default:
            {
                static const int m1[] = {0, 1, 2, 0, 1};
                static const int m2[] = {0, 1, 2, 1, 2};
                const int i = p.type - FLpLp;
                lp = a.run(x, p.g1, p.k, p.a11, bp, hp);
                lp2 = b.run(x, p.g2, p.k, p.a12, bp2, hp2);
                y = (0.4f + 0.3f * p.k) * (pick(m1[i], lp, bp, hp) + pick(m2[i], lp2, bp2, hp2));
                break;
            }
        }
        return y * p.outGain;
    }
};

// ---------------------------------------------------------------------------------------------------------------
// Envelope (Supernova II, OS 2.0): delay, attack, decay, sustain, release + sustain rate / time, A-D repeat.
// Advanced once per control tick of 'dt' seconds.
// ---------------------------------------------------------------------------------------------------------------
struct EnvParams
{
    float delay = 0, attack = 0, decay = 0, release = 0;     // seconds (key tracking already applied)
    float sustain = 1.0f;
    float susRate = 0.0f;       // per second toward 1 (+) or 0 (-)
    float susTime = -1.0f;      // seconds, < 0 = hold until key up
    int repeats = 0;            // A-D repeats before sustain (0 = none, < 0 = infinite)
};

struct Env
{
    enum Stage { Idle, Delay, Attack, Decay, Sustain, Release };
    Stage st = Idle;
    float lvl = 0.0f, t = 0.0f;
    int rep = 0;

    void gate(bool on, bool retrigger)
    {
        if (on)
        {
            if (retrigger || st == Idle || st == Release) { st = Delay; t = 0.0f; rep = 0; }
        }
        else if (st != Idle) st = Release;
    }
    bool active() const { return st != Idle; }

    inline float tick(const EnvParams& p, float dt)
    {
        switch (st)
        {
            case Idle: lvl = 0.0f; break;
            case Delay:
                t += dt;
                if (t >= p.delay) { st = Attack; t = 0.0f; }
                break;
            case Attack:
                // 0 = "instantaneous" on the panel; a real envelope still takes ~2 ms (a 0-sample step clicks)
                lvl += dt / (p.attack > 0.002f ? p.attack : 0.002f);
                if (lvl >= 1.0f) { lvl = 1.0f; st = Decay; t = 0.0f; }
                break;
            case Decay:
            {
                float tc = p.decay * 0.25f;
                if (tc < 0.0012f) tc = 0.0012f;          // ~5 ms minimum decay
                lvl = p.sustain + (lvl - p.sustain) * std::exp(-dt / tc);
                t += dt;
                if (std::fabs(lvl - p.sustain) < 0.002f || t > p.decay * 1.5f + 0.001f)
                {
                    if (p.repeats != 0 && (p.repeats < 0 || rep < p.repeats)) { ++rep; st = Attack; break; }
                    lvl = p.sustain; st = Sustain; t = 0.0f;
                }
                break;
            }
            case Sustain:
                if (p.susRate > 0.0f) lvl += (1.0f - lvl) * clampf(p.susRate * dt, 0.0f, 1.0f);
                else if (p.susRate < 0.0f) lvl += (0.0f - lvl) * clampf(-p.susRate * dt, 0.0f, 1.0f);
                t += dt;
                if (p.susTime >= 0.0f && t >= p.susTime) st = Release;
                break;
            case Release:
            {
                float tc = p.release * 0.25f;
                if (tc < 0.0012f) tc = 0.0012f;          // ~5 ms minimum release: no click at note off
                lvl = lvl * std::exp(-dt / tc);
                if (lvl < 0.0005f) { lvl = 0.0f; st = Idle; }
                break;
            }
        }
        return lvl;
    }
};

// ---------------------------------------------------------------------------------------------------------------
// LFO
// ---------------------------------------------------------------------------------------------------------------
struct LfoParams
{
    int wave = 2;             // 0 square, 1 saw, 2 triangle, 3 S&H
    float hz = 0.0f;
    float offset = 0.0f;      // 0 = bipolar, 1 = unipolar positive
    float delay = 0.0f;       // seconds
    int delayMode = 0;        // 0 fade in, 1 fade out, 2 gate
    float slew = 0.0f;        // smoothing coefficient per tick (0 = none)
};

struct Lfo
{
    float ph = 0.0f, sh = 0.0f, out = 0.0f, dl = 0.0f;
    void restartDelay() { dl = 0.0f; }

    inline float tick(const LfoParams& p, float dt, Rng& rng)
    {
        ph += p.hz * dt;
        if (ph >= 1.0f) { ph -= std::floor(ph); sh = rng.bipolar(); }
        float v;
        switch (p.wave)
        {
            case 0: v = ph < 0.5f ? 1.0f : -1.0f; break;
            case 1: v = 1.0f - 2.0f * ph; break;              // falling saw
            case 3: v = sh; break;
            default: v = ph < 0.25f ? 4.0f * ph : (ph < 0.75f ? 2.0f - 4.0f * ph : 4.0f * ph - 4.0f); break;
        }
        v = v * (1.0f - 0.5f * p.offset) + 0.5f * p.offset;
        float depth = 1.0f;
        if (p.delay > 0.0f)
        {
            dl += dt;
            float r = clampf(dl / p.delay, 0.0f, 1.0f);
            depth = p.delayMode == 0 ? r : (p.delayMode == 1 ? 1.0f - r : (r >= 1.0f ? 1.0f : 0.0f));
        }
        else if (p.delayMode == 1) depth = 0.0f;
        v *= depth;
        out = p.slew > 0.0f ? out + (v - out) * p.slew : v;
        return out;
    }
};

} // namespace hn

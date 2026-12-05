// hn_synth.h - HyperNova voice engine: voice allocation, modulation matrix, oscillators -> mixer -> filter -> amp.
//
// SPDX-License-Identifier: MIT
//
// Signal flow of one voice (as the Supernova II):
//   Osc 1, Osc 2, Osc 3 (each: virtual sync, skew, formant, hardness, pulse width / double-saw phase)
//   Ring 1*3 = osc1 x osc3, Ring 2*3 = osc2 x osc3, Noise (with its own hardness)
//   "fm" buttons: 1*3 / 2*3 / noise level (and its modulation) becomes FM depth into osc 3 instead of a ring level
//   -> mixer (6 levels, each modulated by LFO 1/2, Env 2/3, wheel) -> overdrive -> filter -> Env 1 (amp)
// Modulation sources: LFO 1, LFO 2 (per voice), Env 2, Env 3, mod wheel, aftertouch, pitch bend.
// Parameter values arrive as the Supernova's own 0..127 values (see tools/spec.py); this file turns them into
// frequencies, depths and times once per control tick (kCtl samples) and interpolates where it matters.
#pragma once
#include "hn_dsp.h"
#include "hn_params.h"
#include <algorithm>
#include <cstring>

namespace hn {

constexpr int kMaxVoices = 16;   // the Polyphony parameter's maximum
constexpr int kPool = 24;        // voice slots: a stolen voice fades out (5 ms) on its slot while a spare one plays
constexpr int kCtl = 16;         // control tick in samples (2.76 kHz at 44.1 kHz)

struct Controllers
{
    float wheel = 0.0f, at = 0.0f, bend = 0.0f;   // bend -1..1
    bool sustain = false;
};

struct Voice
{
    bool active = false, gate = false, held = false;   // held = key down (gate may be held by sustain pedal)
    bool fading = false;                               // stolen: quick fade-out, not counted as a voice
    int note = 60, group = 0;                          // group = the key press this voice belongs to
    float vel = 1.0f;
    uint32_t age = 0;
    float pitch = 60.0f, target = 60.0f;               // glide pitch / target (note units)
    float uniOffset = 0.0f;                            // unison detune in semitones
    float drift[3] = {0, 0, 0}, driftTarget[3] = {0, 0, 0};
    int driftCount = 0;
    Osc osc[3];
    Filter flt;
    Env env[3];
    Lfo lfo[2];
    OscParams op[3];
    FilterParams fp;
    float nzLp = 0.0f, nzLp2 = 0.0f, nzG = 1.0f;
    float gain[6] = {0, 0, 0, 0, 0, 0}, gainD[6] = {0, 0, 0, 0, 0, 0};
    float fmDepth[3] = {0, 0, 0};
    float amp = 0.0f, ampD = 0.0f, ampS = 0.0f;   // ampS: the level after a 1 ms smoother (no corners = no clicks)
    float incStart[3] = {0, 0, 0}, incD[3] = {0, 0, 0};
};

class Synth
{
public:
    Controllers ctl;
    double bpm = 120.0;

    void prepare(float sampleRate)
    {
        sr_ = sampleRate;
        dtCtl_ = (float)kCtl / sr_;
        ampSmooth_ = 1.0f - std::exp(-1.0f / (0.001f * sr_));
        reset();
    }

    void reset()
    {
        for (auto& v : voices_) { v = Voice(); }
        heldCount_ = 0;
        stackN_ = 0;
        ctlLeft_ = 0;
        lastPitch_ = -1.0f;
    }

    int activeVoices() const { int n = 0; for (auto& v : voices_) n += v.active ? 1 : 0; return n; }
    int liveVoices() const { int n = 0; for (auto& v : voices_) n += (v.active && !v.fading) ? 1 : 0; return n; }

    // ---------------------------------------------------------------------------------------------------------------
    // notes
    // ---------------------------------------------------------------------------------------------------------------
    void noteOn(const int* pv, int note, int velocity)
    {
        const float vel = (float)velocity / 127.0f;
        const bool mono = pv[P_POLY] == 0;
        const int uni = pv[P_UNISON] ? 2 + pv[P_UNIV] : 1;
        const bool legato = heldCount_ > 0;
        pushStack(note);
        ++heldCount_;
        ++groupSeq_;
        if (mono)
        {
            // one group of 'uni' voices; legato notes move the pitch, retrigger depends on the env trigger modes
            bool any = false;
            for (auto& v : voices_) if (v.active && v.group == monoGroup_ && v.gate) { any = true; break; }
            if (!any || !legato)
            {
                monoGroup_ = groupSeq_;
                startGroup(pv, note, vel, uni, monoGroup_, legato);
            }
            else
            {
                for (auto& v : voices_)
                    if (v.active && v.group == monoGroup_)
                    {
                        v.note = note; v.vel = vel; v.held = true;
                        v.target = (float)note;
                        retrigger(pv, v, true);
                    }
            }
            return;
        }
        if (pv[P_POLYMODE] == 1)   // Mode 2: a note already sounding is soft-retriggered, no new voice
        {
            for (auto& v : voices_)
                if (v.active && v.note == note)
                {
                    v.vel = vel; v.held = true; v.gate = true;
                    retrigger(pv, v, false);
                    if (uni == 1) return;
                }
        }
        startGroup(pv, note, vel, uni, groupSeq_, legato);
    }

    void noteOff(const int* pv, int note)
    {
        popStack(note);
        if (heldCount_ > 0) --heldCount_;
        const bool mono = pv[P_POLY] == 0;
        if (mono && stackN_ > 0)
        {
            // fall back to the previous held note (last-note priority)
            int prev = stack_[stackN_ - 1];
            for (auto& v : voices_)
                if (v.active && v.group == monoGroup_ && v.note == note)
                {
                    v.note = prev; v.target = (float)prev;
                    retrigger(pv, v, true);
                }
            return;
        }
        if (pv[P_ONESHOT]) { for (auto& v : voices_) if (v.active && v.note == note) v.held = false; return; }
        for (auto& v : voices_)
            if (v.active && v.note == note && v.held)
            {
                v.held = false;
                if (!ctl.sustain) release(v);
            }
    }

    void sustain(bool on)
    {
        ctl.sustain = on;
        if (!on) for (auto& v : voices_) if (v.active && !v.held && v.gate) release(v);
    }

    void allNotesOff()
    {
        for (auto& v : voices_) if (v.active) { v.held = false; release(v); }
        heldCount_ = 0; stackN_ = 0;
    }

    // ---------------------------------------------------------------------------------------------------------------
    // audio: adds the mono voice sum into out[0..n)
    // ---------------------------------------------------------------------------------------------------------------
    void render(const int* pv, float* out, int n)
    {
        int i = 0;
        while (i < n)
        {
            if (ctlLeft_ == 0) { control(pv); ctlLeft_ = kCtl; }
            int m = std::min(ctlLeft_, n - i);
            for (auto& v : voices_)
                if (v.active) renderVoice(pv, v, out + i, m);
            ctlLeft_ -= m;
            i += m;
        }
    }

private:
    float sr_ = 44100.0f, dtCtl_ = kCtl / 44100.0f, ampSmooth_ = 0.0224f;
    Voice voices_[kPool];
    uint32_t ageSeq_ = 0;
    int groupSeq_ = 0, monoGroup_ = 0;
    int heldCount_ = 0;
    int stack_[32] = {};
    int stackN_ = 0;
    int ctlLeft_ = 0;
    float lastPitch_ = -1.0f;
    Rng rng_;

    void pushStack(int note)
    {
        popStack(note);
        if (stackN_ < 32) stack_[stackN_++] = note;
    }
    void popStack(int note)
    {
        for (int i = 0; i < stackN_; ++i)
            if (stack_[i] == note) { for (int j = i; j + 1 < stackN_; ++j) stack_[j] = stack_[j + 1]; --stackN_; return; }
    }

    static float semisOf(int choiceIdx) { return (float)(choiceIdx - 12); }

    Voice* allocate(const int* pv)
    {
        const int maxV = std::max(1, std::min(kMaxVoices, pv[P_MAXVOICES]));
        int live = 0;
        for (auto& v : voices_) live += (v.active && !v.fading) ? 1 : 0;
        if (live >= maxV)
        {
            // over the polyphony: the oldest released voice (else the oldest) fades out quickly instead of being cut
            Voice* victim = nullptr;
            for (auto& v : voices_)
                if (v.active && !v.fading && !v.gate && (!victim || v.age < victim->age)) victim = &v;
            if (!victim)
                for (auto& v : voices_)
                    if (v.active && !v.fading && (!victim || v.age < victim->age)) victim = &v;
            if (victim) { victim->fading = true; victim->held = false; release(*victim); }
        }
        for (auto& v : voices_) if (!v.active) return &v;
        // every slot busy (many fading at once): take the quietest fading voice
        Voice* best = nullptr;
        for (auto& v : voices_)
            if (v.fading && (!best || v.env[0].lvl < best->env[0].lvl)) best = &v;
        return best ? best : &voices_[0];
    }

    void startGroup(const int* pv, int note, float vel, int uni, int group, bool legato)
    {
        const float spread = (float)pv[P_UNIDET] * (0.6f / 127.0f);
        for (int u = 0; u < uni; ++u)
        {
            Voice* vp = allocate(pv);
            Voice& v = *vp;
            const bool stolen = v.active;
            v.active = true; v.gate = true; v.held = true; v.fading = false;
            v.note = note; v.group = group; v.vel = vel; v.age = ++ageSeq_;
            v.uniOffset = uni > 1 ? spread * ((float)u / (float)(uni - 1) * 2.0f - 1.0f) : 0.0f;
            // glide start
            float start = (float)note;
            const int glide = pv[P_GLIDE];
            const bool porta = pv[P_PORTA] > 0;
            if (glide >= 2)
            {
                static const float pre[] = {-2, 2, -5, 5, -7, 7, -12, 12};
                start = (float)note + pre[glide - 2];
            }
            else if (porta && pv[P_POLY] == 0 && lastPitch_ >= 0.0f && (glide == 0 || legato))
                start = lastPitch_;
            v.pitch = start;
            v.target = (float)note;
            // oscillators: percussive mode resets the phase at note on, ensemble lets them run free
            const float sp = (float)pv[P_STARTPH] / 128.0f;
            for (int o = 0; o < 3; ++o)
            {
                if (pv[P_OSCMODE] == 0) v.osc[o].reset(sp);
                else if (!stolen) v.osc[o].reset(rng_.unit());
                v.drift[o] = v.driftTarget[o] = 0.0f;
            }
            if (!stolen) { v.flt.reset(); v.lfo[0].ph = rng_.unit(); v.lfo[1].ph = rng_.unit(); }
            v.amp = 0.0f; v.ampD = 0.0f;
            if (!stolen) v.ampS = 0.0f;
            for (int k = 0; k < 6; ++k) { v.gain[k] = 0.0f; v.gainD[k] = 0.0f; }
            retrigger(pv, v, false, legato, true);
        }
        lastPitch_ = (float)note;
    }

    // (re)start envelopes and LFO delays according to the trigger modes. 'monoLegato' = a mono pitch change.
    void retrigger(const int* pv, Voice& v, bool monoLegato, bool legato = false, bool fresh = false)
    {
        const bool anyHeld = monoLegato || legato;
        for (int e = 0; e < 3; ++e)
        {
            const bool multi = pv[e == 0 ? P_E1MULTI : (e == 1 ? P_E2MULTI : P_E3MULTI)] != 0;
            if (fresh || multi || !anyHeld) v.env[e].gate(true, true);
            else v.env[e].gate(true, false);
        }
        v.gate = true;
        for (int l = 0; l < 2; ++l)
        {
            const bool keysync = (l == 0 ? pv[P_L1TRIG] : pv[P_L2TRIG]) == 1;
            const bool single = (l == 0 ? pv[P_L1DTRIG] : pv[P_L2DTRIG]) == 1;
            if (keysync && (!single || !anyHeld)) v.lfo[l].ph = 0.0f;
            if (!single || !anyHeld) v.lfo[l].restartDelay();
        }
        if (!monoLegato) lastPitch_ = (float)v.note;
    }

    void release(Voice& v)
    {
        v.gate = false;
        for (auto& e : v.env) e.gate(false, false);
    }

    // ---------------------------------------------------------------------------------------------------------------
    // control tick: modulation matrix, every voice
    // ---------------------------------------------------------------------------------------------------------------
    static inline float sq(float b) { return b * std::fabs(b); }       // signed square: fine control near zero

public:
    // LFO speed. Calibrated on the factory programs: their vibratos sit at Slow ~94-101 and Normal ~27-31, which must
    // both come out near 5 Hz; Slow reaches "moderate" speeds, Fast "several kHz" (manual). 0 = stopped.
    static float lfoHz(int range, float value)
    {
        static const float maxHz[3] = {15.0f, 200.0f, 3000.0f};
        float v = clampf(value, 0.0f, 127.0f);
        if (v <= 0.0f) return 0.0f;
        return maxHz[range < 0 ? 0 : (range > 2 ? 2 : range)] * (fastExp2(v * (6.0f / 127.0f)) - 1.0f) * (1.0f / 63.0f);
    }
private:

    float syncSeconds(int idx) const
    {
        if (idx <= 0 || idx >= 35) return 0.0f;
        return kSyncQN[idx] * 60.0f / (float)std::max(20.0, bpm);
    }

    float velScale(int velParam, float vel) const
    {
        float b = bip(velParam);
        return b >= 0.0f ? 1.0f - b * (1.0f - vel) : 1.0f + b * vel;
    }

    float levelTrack(int trk, int lnote, int note) const
    {
        float b = bip(trk);
        if (std::fabs(b) < 0.01f) return 1.0f;
        float span = 2.0f + 46.0f * (1.0f - std::fabs(b));
        float r = b > 0.0f ? ((float)(note - lnote) + span) / span : ((float)(lnote - note) + span) / span;
        return clampf(r, 0.0f, 1.0f);
    }

    void envParams(const int* pv, int e, EnvParams& ep) const
    {
        int a, d, s, r, dl, trk, rep, stime, srate;
        if (e == 0) { a = pv[P_E1A]; d = pv[P_E1D]; s = pv[P_E1S]; r = pv[P_E1R]; dl = 0; }
        else if (e == 1) { a = pv[P_E2A]; d = pv[P_E2D]; s = pv[P_E2S]; r = pv[P_E2R]; dl = pv[P_E2DELAY]; }
        else { a = pv[P_E3A]; d = pv[P_E3D]; s = pv[P_E3S]; r = pv[P_E3R]; dl = pv[P_E3DELAY]; }
        trk = pv[P_E1TRK + e * (P_E2TRK - P_E1TRK)];
        rep = pv[P_E1REP + e * (P_E2REP - P_E1REP)];
        stime = pv[P_E1STIME + e * (P_E2STIME - P_E1STIME)];
        srate = pv[P_E1SRATE + e * (P_E2SRATE - P_E1SRATE)];
        (void)trk;
        ep.delay = knobSeconds(dl, 10.0f);
        ep.attack = knobSeconds(a);
        ep.decay = knobSeconds(d);
        ep.release = knobSeconds(r);
        ep.sustain = uni(s);
        float sb = bip(srate);
        ep.susRate = std::fabs(sb) < 0.01f ? 0.0f : (sb > 0 ? 1.0f : -1.0f) / std::max(0.01f, knobSeconds((int)((1.0f - std::fabs(sb)) * 127.0f), 20.0f));
        ep.susTime = stime >= 127 ? -1.0f : knobSeconds(stime);
        ep.repeats = rep >= 127 ? -1 : rep;
    }

    void control(const int* pv)
    {
        const float wheel = ctl.wheel, at = ctl.at, bend = ctl.bend;
        // glide
        const float portSec = knobSeconds(pv[P_PORTA], 10.0f);
        const bool lin = pv[P_PORMODE] == 0, gliss = pv[P_PORTYPE] == 1;
        const bool fmOn[3] = {pv[P_FM13] != 0, pv[P_FM23] != 0, pv[P_FMNZ] != 0};
        // per-tick constants
        EnvParams epBase[3], ep[3];
        for (int e = 0; e < 3; ++e) envParams(pv, e, epBase[e]);
        LfoParams lp[2];
        for (int l = 0; l < 2; ++l)
        {
            const int b = l == 0 ? P_L1DELAY : P_L2DELAY;
            lp[l].wave = pv[b + 1];
            lp[l].offset = uni(pv[b + 2]);
            const int ds = l == 0 ? pv[P_L1DSYNC] : pv[P_L2DSYNC];
            lp[l].delay = ds > 0 ? syncSeconds(ds) : knobSeconds(pv[b], 10.0f);
            lp[l].delayMode = l == 0 ? pv[P_L1DMODE] : pv[P_L2DMODE];
            const int sl = l == 0 ? pv[P_L1SLEW] : pv[P_L2SLEW];
            lp[l].slew = sl <= 0 ? 0.0f : clampf(dtCtl_ / (knobSeconds(sl, 2.0f) + 1e-4f), 0.0f, 1.0f);
        }
        for (auto& v : voices_)
        {
            if (!v.active) continue;
            // envelopes
            for (int e = 0; e < 3; ++e)
            {
                ep[e] = epBase[e];
                if (v.fading && e == 0 && ep[e].release > 0.02f) ep[e].release = 0.02f;   // 5 ms time constant
                const int trk = pv[P_E1TRK + e * (P_E2TRK - P_E1TRK)];
                if (trk != 64)
                {
                    const float kt = fastExp2(-bip(trk) * (float)(v.note - 60) / 24.0f);
                    ep[e].attack *= kt; ep[e].decay *= kt; ep[e].release *= kt;
                }
            }
            float env[3];
            for (int e = 0; e < 3; ++e) env[e] = v.env[e].tick(ep[e], dtCtl_);
            if (!v.env[0].active()) { v.active = false; continue; }
            const float e2 = env[1] * velScale(pv[P_E2VEL], v.vel) * levelTrack(pv[P_E2LTRK], pv[P_E2LNOTE], v.note);
            const float e3 = env[2] * velScale(pv[P_E3VEL], v.vel) * levelTrack(pv[P_E3LTRK], pv[P_E3LNOTE], v.note);
            // LFOs (speed modulated by env 3, wheel, aftertouch)
            float lfo[2];
            for (int l = 0; l < 2; ++l)
            {
                const int b = l == 0 ? P_L1DELAY : P_L2DELAY;
                const int sync = pv[b + 7];
                float spd = (float)pv[b + 3] + 127.0f * (bip(pv[b + 4]) * e3 + bip(pv[b + 5]) * wheel + bip(pv[b + 6]) * at);
                lp[l].hz = sync > 0 ? 1.0f / std::max(1e-3f, syncSeconds(sync)) : lfoHz(pv[l == 0 ? P_L1RANGE : P_L2RANGE], spd);
                lfo[l] = v.lfo[l].tick(lp[l], dtCtl_, rng_);
            }
            // glide toward target
            if (v.pitch != v.target)
            {
                if (portSec <= 0.0005f) v.pitch = v.target;
                else if (lin)
                {
                    float step = 12.0f * dtCtl_ / portSec;
                    float d = v.target - v.pitch;
                    v.pitch = std::fabs(d) <= step ? v.target : v.pitch + (d > 0 ? step : -step);
                }
                else
                {
                    v.pitch = v.target + (v.pitch - v.target) * std::exp(-dtCtl_ * 4.0f / portSec);
                    if (std::fabs(v.pitch - v.target) < 0.001f) v.pitch = v.target;
                }
            }
            const float notePitch = gliss ? std::round(v.pitch) : v.pitch;
            // VCO drift: slow random walk per oscillator
            const float driftAmt = (float)pv[P_DRIFT] * (0.25f / 127.0f);
            if (++v.driftCount >= 2000) { v.driftCount = 0; for (int o = 0; o < 3; ++o) v.driftTarget[o] = rng_.bipolar(); }
            for (int o = 0; o < 3; ++o) v.drift[o] += (v.driftTarget[o] - v.drift[o]) * 0.0015f;
            // oscillators
            for (int o = 0; o < 3; ++o)
            {
                const int b = P_W1 + 34 * o;
                OscParams& op = v.op[o];
                op.wave = pv[b];
                float pitch = 60.0f + (notePitch - 60.0f) * uni(pv[b + 5])
                              + (float)(pv[b + 1] - 2) * 12.0f + semisOf(pv[b + 2]) + bip(pv[b + 3]) * 0.64f
                              + bend * semisOf(pv[b + 4]) + wheel * (float)(pv[b + 6] - 64)
                              + sq(bip(pv[b + 7])) * 60.0f * e2 + sq(bip(pv[b + 8])) * 60.0f * e3
                              + sq(bip(pv[b + 9])) * 24.0f * lfo[0] + sq(bip(pv[b + 10])) * 24.0f * lfo[1]
                              + lfo[0] * (wheel * bip(pv[b + 11]) + at * bip(pv[b + 12])) * 4.0f
                              + v.uniOffset + v.drift[o] * driftAmt;
                float hz = 440.0f * fastExp2((pitch - 69.0f) * (1.0f / 12.0f));
                float inc = clampf(hz / sr_, 0.0f, 0.45f);
                v.incD[o] = 0.0f;
                op.inc = inc;
                // hardness
                float hard = (float)pv[b + 13] + 127.0f * (bip(pv[b + 14]) * wheel + bip(pv[b + 15]) * e2 + bip(pv[b + 16]) * e3
                                                           + bip(pv[b + 17]) * lfo[0] + bip(pv[b + 18]) * lfo[1]);
                float h = clampf(hard / 127.0f, 0.0f, 1.0f);
                op.hard = h * std::sqrt(h);
                float fc = hz * fastExp2(1.0f + h * 8.0f);
                op.lpG = fc > 0.35f * sr_ ? 1.0f : clampf(kTwoPi * fc / sr_, 0.0f, 1.0f);
                // width: pulse width or double-saw phase offset
                float w = (float)(pv[b + 19] - 64) + 64.0f * (bip(pv[b + 20]) * wheel + bip(pv[b + 21]) * e2 + bip(pv[b + 22]) * e3
                                                              + bip(pv[b + 23]) * lfo[0] + bip(pv[b + 24]) * lfo[1]);
                op.pw = clampf(0.5f - 0.25f * (w + 64.0f) / 64.0f, 0.01f, 0.5f);
                op.dblOffset = w / 128.0f;
                // virtual sync
                float s = (float)pv[b + 25] + 127.0f * (bip(pv[b + 26]) * wheel + bip(pv[b + 27]) * e2 + bip(pv[b + 28]) * e3
                                                        + bip(pv[b + 29]) * lfo[0] + bip(pv[b + 30]) * lfo[1]);
                if (s <= 0.5f) op.syncRatio = 1.0f;
                else
                {
                    float kf = uni(pv[b + 31]);
                    op.syncRatio = fastExp2(clampf(s, 0.0f, 127.0f) * (4.0f / 127.0f) - kf * (notePitch - 60.0f) / 12.0f);
                    op.syncRatio = clampf(op.syncRatio, 1.0f, 0.45f / std::max(inc, 1e-6f));
                }
                op.skew = fastExp2(-bip(pv[b + 32]) * 4.0f) - 1.0f;
                op.formant = uni(pv[b + 33]);
            }
            // mixer levels (and FM depths)
            for (int m = 0; m < 6; ++m)
            {
                const int b = P_MIX_O1 + 6 * m;
                float lvl = (float)pv[b] + 127.0f * (bip(pv[b + 1]) * wheel + bip(pv[b + 2]) * e2 + bip(pv[b + 3]) * e3
                                                     + bip(pv[b + 4]) * lfo[0] + bip(pv[b + 5]) * lfo[1]);
                float g = clampf(lvl / 127.0f, 0.0f, 1.0f);
                g *= g;
                if (m >= 3 && fmOn[m - 3]) { v.fmDepth[m - 3] = g * 2.0f; g = 0.0f; }
                else if (m >= 3) v.fmDepth[m - 3] = 0.0f;
                v.gainD[m] = (g - v.gain[m]) / (float)kCtl;
            }
            v.op[2].fm = 1.0f;
            // noise hardness
            float nh = (float)pv[P_NHARD] + 127.0f * (uni(pv[P_NHWH]) * wheel + bip(pv[P_NHE2]) * e2 + bip(pv[P_NHE3]) * e3
                                                     + bip(pv[P_NHL1]) * lfo[0] + bip(pv[P_NHL2]) * lfo[1]);
            float nfc = 100.0f * fastExp2(clampf(nh / 127.0f, 0.0f, 1.0f) * 8.0f);
            v.nzG = nfc > 0.35f * sr_ ? 1.0f : clampf(kTwoPi * nfc / sr_, 0.0f, 1.0f);
            // filter
            FilterParams& fp = v.fp;
            fp.type = pv[P_FTYPE];
            fp.slope = pv[P_FSLOPE];
            const bool special = fp.type >= FResLP;
            float cut = (float)pv[P_FFREQ] + uni(pv[P_FTRACK]) * (notePitch - 60.0f) * 1.061f
                        + 127.0f * (bip(pv[P_FFL1]) * lfo[0] + bip(pv[P_FFL2]) * lfo[1] + bip(pv[P_FFE2]) * e2 + bip(pv[P_FFE3]) * e3
                                    + bip(pv[P_FFWH]) * wheel + bip(pv[P_FFAT]) * at
                                    + (bip(pv[P_FFWL2]) * wheel + bip(pv[P_FFAL2]) * at) * lfo[1]);
            float resMod = 127.0f * (bip(pv[P_FRL1]) * lfo[0] + bip(pv[P_FRL2]) * lfo[1] + bip(pv[P_FRE2]) * e2 + bip(pv[P_FRE3]) * e3
                                     + bip(pv[P_FRWH]) * wheel + bip(pv[P_FRAT]) * at
                                     + (bip(pv[P_FRWL2]) * wheel + bip(pv[P_FRAL2]) * at) * lfo[1]);
            float res = (float)pv[P_FRES] + (special ? 0.0f : resMod);
            float width = (float)pv[P_FWIDTH] + (special ? resMod : 0.0f);
            float f1 = 20.0f * fastExp2(clampf(cut, -20.0f, 140.0f) * (9.97f / 127.0f));
            f1 = clampf(f1, 10.0f, 0.45f * sr_);
            float f2 = clampf(f1 * fastExp2(clampf(width, 0.0f, 127.0f) / 12.0f), 10.0f, 0.45f * sr_);
            fp.g1 = fastTan(kPi * f1 / sr_);
            fp.g2 = fastTan(kPi * f2 / sr_);
            float rn = clampf(res / 127.0f, 0.0f, 1.0f);
            fp.k = 2.0f - 1.97f * std::sqrt(rn);
            fp.drive = fastExp2((float)pv[P_FDRIVE] * (5.0f / 127.0f));
            fp.curve = bip(pv[P_FCURVE]);
            const float qn = uni(pv[P_FQNORM]);
            fp.outGain = (1.0f - qn) * (1.0f + 0.8f * rn) + qn * (1.0f / (1.0f + 0.6f * rn));
            fp.update();
            // amp: env 1, velocity, level tracking, wheel and aftertouch, program level
            float a = env[0] * velScale(pv[P_E1VEL], v.vel) * levelTrack(pv[P_E1LTRK], pv[P_E1LNOTE], v.note)
                      * clampf(1.0f + bip(pv[P_E1WH]) * wheel + bip(pv[P_E1AT]) * at, 0.0f, 2.0f)
                      * (float)pv[P_PROGLVL] * (0.55f / 127.0f);
            v.ampD = (a - v.amp) / (float)kCtl;
        }
    }

    // ---------------------------------------------------------------------------------------------------------------
    void renderVoice(const int* pv, Voice& v, float* out, int n)
    {
        const bool bypass = pv[P_OSCBYPASS] != 0;
        const bool useNoise = v.gain[5] > 0.0f || v.gainD[5] != 0.0f || v.fmDepth[2] > 0.0f;
        for (int i = 0; i < n; ++i)
        {
            float o1 = v.osc[0].tick(v.op[0], 0.0f);
            float o2 = v.osc[1].tick(v.op[1], 0.0f);
            float nz = 0.0f;
            if (useNoise) nz = rng_.bipolar();
            if (useNoise && v.nzG < 0.999f) { v.nzLp += v.nzG * (nz - v.nzLp); v.nzLp2 += v.nzG * (v.nzLp - v.nzLp2); nz = v.nzLp2 * 1.6f; }
            float fm = o1 * v.fmDepth[0] + o2 * v.fmDepth[1] + nz * v.fmDepth[2];
            float o3 = v.osc[2].tick(v.op[2], fm);
            for (int k = 0; k < 6; ++k) v.gain[k] += v.gainD[k];
            float oscs = v.gain[0] * o1 + v.gain[1] * o2 + v.gain[2] * o3 + v.gain[3] * o1 * o3 + v.gain[4] * o2 * o3;
            float noise = v.gain[5] * nz;
            float y;
            if (bypass) y = oscs + v.flt.tick(noise, v.fp);
            else y = v.flt.tick(oscs + noise, v.fp);
            v.amp += v.ampD;
            v.ampS += (v.amp - v.ampS) * ampSmooth_;
            out[i] += y * v.ampS;
        }
        // de-zipper ramps end exactly at their targets at a control tick
        (void)pv;
    }
};

} // namespace hn

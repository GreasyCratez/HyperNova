// hn_arp.h - HyperNova arpeggiator (instruments may play their own notes; the MPC drops plugin MIDI output).
//
// SPDX-License-Identifier: MIT
//
// Note order Up / Down / Played, each with "Fill" (here: the sequence turns round at the top and comes back, see
// docs/DESIGN.md), 1..4 octaves, tempo-synced steps (the MPC's tempo, or Arp Tempo when the host gives none),
// gate time, velocity (played / full / half), latch and key sync. The Supernova's ROM rhythm patterns (Mono/Poly
// pattern banks) are not decoded yet; every step plays.
#pragma once
#include "hn_params.h"
#include <algorithm>

namespace hn {

struct ArpEvent { int offset; int note; int vel; bool on; };

class Arp
{
public:
    void reset() { n_ = 0; step_ = 0; pos_ = 0.0; sounding_ = -1; latchedRelease_ = false; seq_ = 0; }

    void noteOn(int note, int vel, bool latch)
    {
        if (latch && latchedRelease_) { n_ = 0; latchedRelease_ = false; }
        if (n_ == 0) restart_ = true;
        for (int i = 0; i < n_; ++i) if (notes_[i].note == note) return;
        if (n_ < 32) notes_[n_++] = {note, vel, ++seq_};
        keysDown_++;
    }

    void noteOff(int note, bool latch)
    {
        if (keysDown_ > 0) --keysDown_;
        if (latch) { if (keysDown_ == 0) latchedRelease_ = true; return; }
        for (int i = 0; i < n_; ++i)
            if (notes_[i].note == note) { for (int j = i; j + 1 < n_; ++j) notes_[j] = notes_[j + 1]; --n_; break; }
    }

    void latchOff() { if (keysDown_ == 0) n_ = 0; latchedRelease_ = false; }
    bool empty() const { return n_ == 0; }
    int sounding() const { return sounding_; }

    // Generate note events for 'frames' samples. Returns the number written to ev.
    int process(const int* pv, int frames, double sr, double bpm, ArpEvent* ev, int maxEv)
    {
        int ne = 0;
        int sync = pv[P_ARPSYNC];
        double qn = sync > 0 && sync < 35 ? (double)kSyncQN[sync] : 0.25;
        double stepSamples = std::max(32.0, qn * 60.0 / std::max(20.0, bpm) * sr);
        double gate = pv[P_ARPGATE] <= 0 ? 0.5 : 0.04 + 0.95 * (double)pv[P_ARPGATE] / 127.0;
        if (restart_ && pv[P_ARPKEY]) { pos_ = 0.0; step_ = 0; }
        if (restart_ && !pv[P_ARPKEY] && sounding_ < 0) pos_ = 0.0;
        restart_ = false;
        for (int i = 0; i < frames; ++i)
        {
            if (sounding_ >= 0 && pos_ >= gate * stepSamples)
            {
                if (ne < maxEv) ev[ne++] = {i, sounding_, 0, false};
                sounding_ = -1;
            }
            if (pos_ <= 0.0)
            {
                if (sounding_ >= 0 && ne < maxEv) { ev[ne++] = {i, sounding_, 0, false}; sounding_ = -1; }
                if (n_ > 0)
                {
                    int note, vel;
                    pick(pv, note, vel);
                    if (ne < maxEv) { ev[ne++] = {i, note, vel, true}; sounding_ = note; }
                    ++step_;
                }
            }
            pos_ += 1.0;
            if (pos_ >= stepSamples) pos_ = 0.0;
        }
        if (n_ == 0 && sounding_ >= 0 && ne < maxEv) { ev[ne++] = {frames > 0 ? frames - 1 : 0, sounding_, 0, false}; sounding_ = -1; }
        return ne;
    }

private:
    struct N { int note, vel; unsigned seq; };
    N notes_[32];
    int n_ = 0, step_ = 0, sounding_ = -1, keysDown_ = 0;
    unsigned seq_ = 0;
    double pos_ = 0.0;
    bool restart_ = false, latchedRelease_ = false;

    void pick(const int* pv, int& note, int& vel)
    {
        N sorted[32];
        for (int i = 0; i < n_; ++i) sorted[i] = notes_[i];
        const int order = pv[P_ARPORDER];
        const int mode = order / 2;          // 0 up, 1 down, 2 played
        const bool fill = (order & 1) != 0;
        if (mode == 2) std::sort(sorted, sorted + n_, [](const N& a, const N& b) { return a.seq < b.seq; });
        else std::sort(sorted, sorted + n_, [](const N& a, const N& b) { return a.note < b.note; });
        const int oct = pv[P_ARPOCT] + 1;
        const int len = n_ * oct;
        int k;
        if (fill && len > 1)
        {
            int cyc = 2 * len - 2;
            int s = step_ % cyc;
            k = s < len ? s : cyc - s;
        }
        else k = step_ % len;
        if (mode == 1) k = len - 1 - k;
        const N& nn = sorted[k % n_];
        note = std::min(127, nn.note + 12 * (k / n_));
        switch (pv[P_ARPVEL])
        {
            case 1: vel = 127; break;
            case 2: vel = 64; break;
            default: vel = nn.vel; break;
        }
    }
};

} // namespace hn

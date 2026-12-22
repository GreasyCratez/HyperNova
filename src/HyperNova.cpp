// HyperNova.cpp - HyperNova: a polyphonic synth for standalone MPCs after the Novation Supernova II.
//
// SPDX-License-Identifier: MIT
//
// Signal flow: MIDI -> (arpeggiator) -> voices (src/hn_synth.h: 3 oscillators, ring/FM, noise, mixer, filter, amp)
//              -> effects (src/hn_fx.h: distortion, EQ, comb, pan/tremolo, delay/reverb/chorus by FX Config)
//              -> Volume -> soft limiter -> out.
// Parameters (tools/spec.py, generated into src/hn_params.h) hold the Supernova's own 0..127 values, so a factory
// program from the user's EPROM (src/hn_rom.h) loads 1:1, and the Supernova's MIDI CC map drives them.
//
// Threads: process() reads parameters, plays notes and renders; it never allocates, locks or touches files.
// A low-priority worker thread does everything else: ROM import and file scanning, loading a program into the
// parameters (from the Bank/Program knobs or the MPC's preset menu), and telling the host about values it changed.

#include "mpc_plugin.h"
#include "hn_params.h"
#include "hn_synth.h"
#include "hn_fx.h"
#include "hn_arp.h"
#include "hn_rom.h"
#include "hn_presets.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#if defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

using namespace hn;

class HyperNova : public mpc::Plugin
{
public:
    HyperNova() : mpc::Plugin(makeInfo())
    {
        for (int i = 0; i < kNumParams; ++i)
        {
            const ParamDef& d = kParams[i];
            mpc::Param p;
            if (d.kind == Kind::Choice)
            {
                std::vector<std::string> ch;
                for (int c = 0; c < d.nchoices; ++c) ch.push_back(d.choices[c]);
                p = mpc::choiceParam(d.id, d.name, ch, d.def);
            }
            else if (d.kind == Kind::Bool) p = mpc::boolParam(d.id, d.name, d.def != 0);
            else p = mpc::intParam(d.id, d.name, d.lo, d.hi, d.def);
            p.automatable = d.automatable;
            addParam(p);
        }
        // the factory banks imported earlier (banks.dat) become the MPC's preset list
        // not mpc::pluginFolder(): its function-local static string outlives a dlclose with the zig build and
        // crashes the host at exit; compute the folder once and keep it here
        pluginDir_ = mpc::detail::computePluginFolder();
        // banks.dat lives on the drive (ROMs/HyperNova), not in the plugin folder: an update replaces the whole
        // plugin folder. 0.1.0 wrote it to <plugin folder>/ROM; such a file is moved over on first load.
        storeDir_ = driveOf(pluginDir_) + "/ROMs/HyperNova";
        presetDir_ = driveOf(pluginDir_) + "/MPC Documents/Plugin Presets/Instruments/" + mpc::detail::baseNameOf(pluginDir_);
        legacyDir_ = pluginDir_ + "/ROM";
        if (!loadBanks(storeDir_ + "/banks.dat", banks_) && loadBanks(legacyDir_ + "/banks.dat", banks_))
        {
            if (makeDir(driveOf(pluginDir_) + "/ROMs") && makeDir(storeDir_) && saveBanks(storeDir_ + "/banks.dat", banks_))
                std::remove((legacyDir_ + "/banks.dat").c_str());
        }
        if (banks_.any())
        {
            for (int f = 0; f < banks_.flatCount(); ++f)
            {
                int b, pr;
                banks_.flatToBankProg(f, b, pr);
                char lab[8], nm[40];
                Banks::tag(b, pr, lab, sizeof(lab));
                std::snprintf(nm, sizeof(nm), "%s %s", lab, hn::programName(*banks_.find(b, pr)).c_str());
                addProgram(nm, {});
            }
        }
        else addProgram("Init (import ROM)", {});
        romFiles_ = scanRomFiles(pluginDir_);
        updateStatus("");
        startedAt_ = now();
        worker_ = std::thread([this] { workerLoop(); });
    }

    ~HyperNova() override
    {
        { std::lock_guard<std::mutex> lk(wm_); quit_ = true; }
        wcv_.notify_all();
        if (worker_.joinable()) worker_.join();
    }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        sr_ = (float)sampleRate;
        synth_.prepare(sr_);
        fx_.prepare(sr_, std::max(64, maxBlockSize));
        mono_.assign((size_t)std::max(64, maxBlockSize), 0.0f);
        arp_.reset();
    }

    void reset() override
    {
        synth_.reset();
        fx_.reset();
        arp_.reset();
    }

    void process(mpc::ProcessContext& ctx) override
    {
        int pv[kNumParams];
        for (int i = 0; i < kNumParams; ++i) pv[i] = getInt(i);
        const double bpm = ctx.transport.tempoValid ? ctx.transport.bpm : (double)pv[P_ARPBPM];
        synth_.bpm = bpm;
        fx_.bpm = bpm;
        float* L = ctx.outputs[0];
        float* R = ctx.numOutputs > 1 ? ctx.outputs[1] : ctx.outputs[0];
        const int n = ctx.numFrames;
        const bool arpOn = pv[P_ARPON] != 0;
        if (arpOn != arpWasOn_)
        {
            synth_.allNotesOff();
            arp_.reset();
            arpWasOn_ = arpOn;
        }
        if (!pv[P_LATCH] && latchWasOn_) arp_.latchOff();
        latchWasOn_ = pv[P_LATCH] != 0;
        int ev = 0;
        const int sub = 32;
        for (int start = 0; start < n; start += sub)
        {
            const int m = std::min(sub, n - start);
            while (ev < ctx.numMidiEvents && ctx.midi[ev].sampleOffset < start + m) handleMidi(pv, ctx.midi[ev++], arpOn);
            if (arpOn)
            {
                ArpEvent ae[16];
                int na = arp_.process(pv, m, sr_, bpm, ae, 16);
                for (int k = 0; k < na; ++k)
                    if (ae[k].on) synth_.noteOn(pv, ae[k].note, ae[k].vel);
                    else synth_.noteOff(pv, ae[k].note);
            }
            float* mono = mono_.data();
            std::fill(mono, mono + m, 0.0f);
            synth_.render(pv, mono, m);
            fx_.wheel = synth_.ctl.wheel;
            fx_.process(pv, mono, L + start, R + start, m);
        }
        const float vol = (float)pv[P_VOLUME] / 100.0f;
        const float g = vol * vol * 0.5f;
        for (int i = 0; i < n; ++i)
        {
            L[i] = softLimit(L[i] * g);
            if (R != L) R[i] = softLimit(R[i] * g);
        }
        voicesShown_.store(synth_.activeVoices(), std::memory_order_relaxed);
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        const ParamDef& d = kParams[index];
        const int v = (int)std::lround(plain);
        char buf[64];
        if (index == P_OUTWIDTH)
        {
            std::snprintf(buf, sizeof(buf), "%d%%", v);
            out = buf;
            return true;
        }
        switch (d.disp)
        {
            case Disp::Bipolar:
                if (v == 64) out = "0"; else { std::snprintf(buf, sizeof(buf), "%+d", v - 64); out = buf; }
                return true;
            case Disp::Note:
            {
                static const char* nn[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
                std::snprintf(buf, sizeof(buf), "%s%d", nn[v % 12], v / 12 - 2);   // the Supernova calls 60 "C3"
                out = buf;
                return true;
            }
            case Disp::Program:
            {
                std::lock_guard<std::mutex> lk(txt_);
                int bank = getInt(P_BANK);
                const Slot* s = banks_.find(bank, v);
                char lab[8];
                Banks::tag(bank, v, lab, sizeof(lab));
                std::snprintf(buf, sizeof(buf), "%s %s", lab, s ? hn::programName(*s).c_str() : "(empty)");
                out = buf;
                return true;
            }
            case Disp::RomFile:
            {
                std::lock_guard<std::mutex> lk(txt_);
                if (v < (int)romFiles_.size())
                {
                    const std::string& p = romFiles_[(size_t)v];
                    size_t k = p.find_last_of('/');
                    out = k == std::string::npos ? p : p.substr(k + 1);
                    if (out.size() > 31) out = out.substr(0, 29) + "..";
                }
                else out = romFiles_.empty() ? "(no .zip / .bin found)" : "-";
                return true;
            }
            case Disp::RomStatus:
            {
                std::lock_guard<std::mutex> lk(txt_);
                out = status_;
                return true;
            }
            default:
                return false;
        }
    }

    void saveExtraState(std::vector<uint8_t>& out) override
    {
        out.push_back(kPresetStateVersion);
        out.push_back((uint8_t)loadedBank_.load());
        out.push_back((uint8_t)loadedProg_.load());
    }

    void loadExtraState(const uint8_t* data, size_t size) override
    {
        if (size >= 3 && (data[0] == 1 || data[0] == kPresetStateVersion))
        {
            loadedBank_.store(data[1]);
            loadedProg_.store(data[2]);
        }
        else
        {
            loadedBank_.store(getInt(P_BANK));
            loadedProg_.store(getInt(P_PROG));
        }
        if (size >= 3 && data[0] == 1)
        {
            set(P_PANSYNC, (float)kParams[P_PANSYNC].def);
            set(P_PANFX, (float)kParams[P_PANFX].def);
        }
        quietUntil_.store(now() + 1500);
        closeLists_.store(true);                      // a project or preset never opens with a pick-list showing
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo i;
        i.name = "HyperNova";
        i.vendor = "GreasyCratez";
        i.uniqueId = MPC_FOURCC('H', 'p', 'N', 'v');
        i.version = 14;    // engine version written into exported presets
        i.isInstrument = true;
        i.numInputs = 0;
        i.numOutputs = 2;
        i.tailSamples = 0;
        return i;
    }

    static inline float softLimit(float x)
    {
        // transparent below ~0.7, smooth to 1.0 above
        float a = std::fabs(x);
        if (a < 0.7f) return x;
        float y = 0.7f + 0.3f * fastTanh((a - 0.7f) / 0.3f);
        return x < 0.0f ? -y : y;
    }

    static int64_t now()
    {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    void handleMidi(const int* pv, const mpc::MidiEvent& e, bool arpOn)
    {
        if (e.isNoteOn())
        {
            if (arpOn) arp_.noteOn(e.note(), e.velocity(), pv[P_LATCH] != 0);
            else synth_.noteOn(pv, e.note(), e.velocity());
        }
        else if (e.isNoteOff())
        {
            if (arpOn) arp_.noteOff(e.note(), pv[P_LATCH] != 0);
            else synth_.noteOff(pv, e.note());
        }
        else if (e.isPitchBend()) synth_.ctl.bend = (float)e.pitchBend() / 8192.0f;
        else if (e.isAftertouch()) synth_.ctl.at = (float)e.data[1] / 127.0f;
        else if (e.status() == 0xA0) synth_.ctl.at = (float)e.data[2] / 127.0f;   // poly AT treated as channel AT
        else if (e.isController())
        {
            const int cc = e.controller(), val = e.controllerValue();
            if (cc == 1) synth_.ctl.wheel = (float)val / 127.0f;
            else if (cc == 64) synth_.sustain(val >= 64);
            else if (e.isAllNotesOff()) { synth_.allNotesOff(); arp_.reset(); }
            else if (cc == 100)                       // reverb type (bits 3-6) and early reflections (bits 0-2)
            {
                set(P_RVTYPE, (float)std::min(15, val >> 3));
                set(P_RVER, (float)(val & 7));
                ccDirty_[P_RVTYPE].store(true); ccDirty_[P_RVER].store(true);
            }
            else if (kCcParam[cc] >= 0)
            {
                const int pi = kCcParam[cc];
                const ParamDef& d = kParams[pi];
                int v = val - (d.src == Src::Rec ? d.base : 0);
                set(pi, (float)std::max(d.lo, std::min(d.hi, v)));
                ccDirty_[pi].store(true);
            }
        }
    }

    // The host shows at most 31 characters of a parameter's text: keep every status short, the point first.
    void updateStatus(const std::string& msg)
    {
        std::lock_guard<std::mutex> lk(txt_);
        if (!msg.empty()) status_ = msg;
        else if (!banks_.any()) status_ = "No ROM yet - copy zip to MPC";
        else
        {
            char buf[48];
            std::snprintf(buf, sizeof(buf), "%d programs ready", banks_.flatCount());
            status_ = buf;
        }
        if (status_.size() > 31) status_.resize(31);
    }

    // ----- worker ----------------------------------------------------------------------------------------------
    void workerLoop()
    {
#if defined(__linux__)
        setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);
#endif
        int64_t lastScan = now();
        std::unique_lock<std::mutex> lk(wm_);
        while (!quit_)
        {
            wcv_.wait_for(lk, std::chrono::milliseconds(25));
            if (quit_) break;
            lk.unlock();
            workerTick(lastScan);
            lk.lock();
        }
    }

    void workerTick(int64_t& lastScan)
    {
        const int64_t t = now();
        // CCs received: tell the host so the screen follows
        for (int i = 0; i < kNumParams; ++i)
            if (ccDirty_[i].exchange(false)) notifyHostParameterChanged(i);
        // pick-lists (drawn by the skin while Open List says which): close the list once its parameter was set
        // from it (or by anything else), and whenever a project or preset was loaded
        {
            const int open = getInt(P_UIOPEN);
            const bool forced = closeLists_.exchange(false);
            if (open != 0 && (forced || (open == uiSeen_ && getInt(kMenuParam[open - 1]) != uiValue_)))
            {
                set(P_UIOPEN, 0.0f);
                notifyHostParameterChanged(P_UIOPEN);
                uiSeen_ = 0;
            }
            else if (open != uiSeen_)
            {
                uiSeen_ = open;
                if (open > 0) uiValue_ = getInt(kMenuParam[open - 1]);
            }
        }
        // import
        if (getInt(P_IMPORT))
        {
            std::string msg;
            int idx = getInt(P_ROMFILE);
            std::string path;
            { std::lock_guard<std::mutex> lk(txt_); if (idx < (int)romFiles_.size()) path = romFiles_[(size_t)idx]; }
            if (path.empty()) msg = "Pick a file first";
            else
            {
                updateStatus("Importing...");
                notifyHostParameterChanged(P_ROMSTAT);
                Banks nb;
                { std::lock_guard<std::mutex> lk(txt_); nb = banks_; }
                msg = importFile(path, nb);
                if (nb.any() && msg.rfind("Imported", 0) == 0)
                {
                    const bool onDrive = makeDir(driveOf(pluginDir_) + "/ROMs") && makeDir(storeDir_)
                                         && saveBanks(storeDir_ + "/banks.dat", nb);
                    {
                        std::lock_guard<std::mutex> lk(txt_);
                        banks_ = nb;
                    }
                    if (!onDrive && !(makeDir(legacyDir_) && saveBanks(legacyDir_ + "/banks.dat", nb)))
                        msg = "Imported, but banks.dat not saved";
                    else
                    {
                        updateStatus(msg);
                        notifyHostParameterChanged(P_ROMSTAT);
#if !defined(_WIN32)
                        msg = writePresets();
#endif
                    }
                }
            }
            updateStatus(msg);
            set(P_IMPORT, 0.0f);
            notifyHostParameterChanged(P_IMPORT);
            notifyHostParameterChanged(P_ROMSTAT);
            notifyHostParameterChanged(P_PROG);
            lastScan = 0;
        }
        if (t - lastScan > 4000)
        {
            lastScan = t;
            auto files = scanRomFiles(pluginDir_);
            bool changed;
            {
                std::lock_guard<std::mutex> lk(txt_);
                changed = files != romFiles_;
                romFiles_ = files;
            }
            if (changed) notifyHostParameterChanged(P_ROMFILE);
        }
        const bool quiet = t < startedAt_ + 1500 || t < quietUntil_.load();
        // banks imported by an older version (or presets deleted): write the preset folders once
        if (!presetsChecked_ && !quiet)
        {
            presetsChecked_ = true;
            if (banks_.any() && !presetsPresent())
            {
                updateStatus(writePresets());
                notifyHostParameterChanged(P_ROMSTAT);
            }
        }
        // the MPC's preset menu picked a program
        const int cur = currentProgram();
        if (cur != lastHostProgram_)
        {
            lastHostProgram_ = cur;
            if (!quiet)
            {
                int b = 0, p = 0;
                if (banks_.any() && banks_.flatToBankProg(cur, b, p))
                {
                    set(P_BANK, (float)b); set(P_PROG, (float)p);
                    notifyHostParameterChanged(P_BANK); notifyHostParameterChanged(P_PROG);
                }
                else loadInit();
            }
        }
        // BANK -/+ and PROG -/+ buttons: one step per tap, then load at once
        stepButton(P_PROGDN, -1, false, quiet);
        stepButton(P_PROGUP, +1, false, quiet);
        stepButton(P_BANKDN, -1, true, quiet);
        stepButton(P_BANKUP, +1, true, quiet);
        // Bank / Program changed some other way (data wheel, automation): load once the value has settled
        const int bank = getInt(P_BANK), prog = getInt(P_PROG);
        if (bank != loadedBank_.load() || prog != loadedProg_.load())
        {
            if (quiet) { loadedBank_.store(bank); loadedProg_.store(prog); }
            else if (bank != pendBank_ || prog != pendProg_) { pendBank_ = bank; pendProg_ = prog; pendSince_ = t; }
            else if (t - pendSince_ >= 150) loadProgram(bank, prog);
        }
    }

    // A momentary step button: move one program (across banks) or one bank, skipping empty banks, and load it.
    void stepButton(int param, int dir, bool bankStep, bool quiet)
    {
        if (!getInt(param)) return;
        set(param, 0.0f);
        notifyHostParameterChanged(param);
        if (quiet || !banks_.any()) return;
        int bank = getInt(P_BANK), prog = getInt(P_PROG);
        const int total = banks_.flatCount();
        if (bankStep)
        {
            for (int k = 1; k <= 10; ++k)
            {
                int b = ((bank + dir * k) % 10 + 10) % 10;
                if (banks_.find(b, 0)) { bank = b; break; }
            }
            while (prog > 0 && !banks_.find(bank, prog)) --prog;
        }
        else
        {
            int f = banks_.toFlat(bank, prog);
            f = f < 0 ? 0 : ((f + dir) % total + total) % total;
            banks_.flatToBankProg(f, bank, prog);
        }
        set(P_BANK, (float)bank);
        set(P_PROG, (float)prog);
        notifyHostParameterChanged(P_BANK);
        loadProgram(bank, prog);
    }

    // MPC preset files, one folder per bank (the MPC's preset menu lists only a plugin's first 128 programs)
    bool presetsPresent() const
    {
#if defined(_WIN32)
        return true;                                                 // .xpl preset files are for the MPC only
#else
        std::FILE* f = std::fopen((presetDir_ + "/.hypernova-presets").c_str(), "rb");
        if (!f) return false;
        int n = 0;
        bool ok = std::fscanf(f, "%d", &n) == 1 && n == banks_.flatCount();
        std::fclose(f);
        if (!ok) return false;
        DIR* d = opendir((presetDir_ + "/" + bankFolder(0)).c_str());
        if (!d) return false;
        closedir(d);
        return true;
#endif
    }

    std::string writePresets()
    {
        updateStatus("Writing presets...");
        notifyHostParameterChanged(P_ROMSTAT);
        const std::string docs = driveOf(pluginDir_) + "/MPC Documents";
        if (!(makeDir(docs) && makeDir(docs + "/Plugin Presets") && makeDir(docs + "/Plugin Presets/Instruments") && makeDir(presetDir_)))
            return "Presets: no MPC Documents";
        PresetTarget t;
        t.name = makeInfo().name;
        t.manufacturer = makeInfo().vendor;
        t.category = "Synth";
        t.libraryFile = mpc::detail::libraryPath();
        t.uid = makeInfo().uniqueId;
        t.version = makeInfo().version;
        t.numPrograms = banks_.flatCount();
        t.numOutputs = 2;
        std::string err;
        int n = writePresetFolders(banks_, presetDir_, t, err);
        if (n == banks_.flatCount())
            if (std::FILE* f = std::fopen((presetDir_ + "/.hypernova-presets").c_str(), "wb")) { std::fprintf(f, "%d\n", n); std::fclose(f); }
        char buf[48];
        if (!err.empty()) std::snprintf(buf, sizeof(buf), "Presets stopped at %d (disk?)", n);
        else std::snprintf(buf, sizeof(buf), "%d programs + presets", n);
        return buf;
    }

    void applyValues(const int* vals)
    {
        for (int i = 0; i < kNumParams; ++i)
        {
            if (kParams[i].plugin) continue;
            if (getInt(i) != vals[i])
            {
                set(i, (float)vals[i]);
                notifyHostParameterChanged(i);
            }
        }
    }

    void loadInit()
    {
        int vals[kNumParams];
        for (int i = 0; i < kNumParams; ++i) vals[i] = kParams[i].def;
        applyValues(vals);
    }

    void loadProgram(int bank, int prog)
    {
        loadedBank_.store(bank);
        loadedProg_.store(prog);
        Slot s;
        bool have = false;
        {
            std::lock_guard<std::mutex> lk(txt_);
            if (const Slot* p = banks_.find(bank, prog)) { s = *p; have = true; }
        }
        if (!have) { notifyHostParameterChanged(P_PROG); return; }
        int vals[kNumParams];
        decodeProgram(s, vals);
        applyValues(vals);
        notifyHostParameterChanged(P_PROG);
    }

    float sr_ = 44100.0f;
    Synth synth_;
    Effects fx_;
    Arp arp_;
    std::vector<float> mono_;
    bool arpWasOn_ = false, latchWasOn_ = false;
    std::atomic<int> voicesShown_{0};

    Banks banks_;
    std::string pluginDir_, storeDir_, legacyDir_, presetDir_;
    bool presetsChecked_ = false;
    std::vector<std::string> romFiles_;
    std::string status_;
    std::mutex txt_;
    std::atomic<int> loadedBank_{0}, loadedProg_{0};
    std::atomic<int64_t> quietUntil_{0};
    int64_t startedAt_ = 0;
    int lastHostProgram_ = 0;
    int pendBank_ = -1, pendProg_ = -1;
    int64_t pendSince_ = 0;
    std::atomic<bool> ccDirty_[kNumParams] = {};
    std::atomic<bool> closeLists_{true};              // put Open List back to 0 (set on load)
    int uiSeen_ = 0, uiValue_ = 0;                    // the pick-list that is open and the value it opened on

    std::thread worker_;
    std::mutex wm_;
    std::condition_variable wcv_;
    bool quit_ = false;
};

MPC_PLUGIN_ENTRY(HyperNova)

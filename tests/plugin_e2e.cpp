// End-to-end check of the REAL HyperNova library, driven through the VST2 interface the way the MPC drives it:
//   * parameter layout and value texts,
//   * ROM import from the ROM page (file list, Import button, status, ROM/banks.dat) in a temporary plugin folder,
//   * loading programs with the Bank / Program knobs and with the host's preset list (a new instance lists them),
//   * the Supernova II MIDI CC map, notes making sound,
//   * the pick-lists: Open List opens one, a choice closes it, a loaded project never shows one,
//   * a restored project is not overwritten by a ROM program, and host notifications never come from the audio thread.
//   g++ -std=c++17 -O2 -I<sdk>/framework -Isrc tests/plugin_e2e.cpp -ldl -lpthread -o plugin_e2e
//   HN_ROM_ZIP=<your EPROM zip> ./plugin_e2e <hypernova.so>      (the zip is copied to a temp folder and removed again)
#include "mpc_vst2_abi.h"
#include "hn_params.h"
#include "hn_rom.h"
#include "hn_presets.h"
#include <fstream>
#include <sstream>
#include <dlfcn.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using namespace hn;

static std::atomic<int> automates{0}, automatesOnAudio{0};
static std::thread::id audioThread;

static VstIntPtr host(AEffect*, VstInt32 op, VstInt32 index, VstIntPtr, void*, float)
{
    if (op == audioMasterAutomate && index >= 0 && index < kNumParams)
    {
        ++automates;
        if (std::this_thread::get_id() == audioThread) ++automatesOnAudio;
    }
    return op == 1 ? 2400 : 0;
}

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
static void settle(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

typedef AEffect* (*Main)(audioMasterCallback);
static Main entryFn = nullptr;
static AEffect* e = nullptr;
static std::vector<float> bufL(256), bufR(256);

static float peakOf(int blocks, const std::vector<std::vector<uint8_t>>& midi = {})
{
    float pk = 0.0f;
    for (int b = 0; b < blocks; ++b)
    {
        if (b == 0 && !midi.empty())
        {
            static VstMidiEvent ev[16];
            static struct { VstInt32 numEvents; VstIntPtr reserved; VstEvent* events[16]; } list;
            list.numEvents = (VstInt32)midi.size();
            for (size_t i = 0; i < midi.size() && i < 16; ++i)
            {
                std::memset(&ev[i], 0, sizeof(ev[i]));
                ev[i].type = kVstMidiType; ev[i].byteSize = sizeof(VstMidiEvent);
                for (size_t k = 0; k < 3; ++k) ev[i].midiData[k] = (char)midi[i][k];
                list.events[i] = (VstEvent*)&ev[i];
            }
            e->dispatcher(e, effProcessEvents, 0, 0, &list, 0);
        }
        else
        {
            static struct { VstInt32 numEvents; VstIntPtr reserved; VstEvent* events[2]; } none = {0, 0, {}};
            e->dispatcher(e, effProcessEvents, 0, 0, &none, 0);
        }
        float* io[2] = {bufL.data(), bufR.data()};
        e->processReplacing(e, io, io, 256);
        for (int i = 0; i < 256; ++i) pk = std::max(pk, std::max(std::fabs(bufL[i]), std::fabs(bufR[i])));
    }
    return pk;
}

static std::string display(int i) { char buf[256] = {}; e->dispatcher(e, effGetParamDisplay, i, 0, buf, 0); return buf; }
static std::string pname(int i) { char buf[256] = {}; e->dispatcher(e, effGetParamName, i, 0, buf, 0); return buf; }
static float normOf(int i, int v)
{
    const ParamDef& d = kParams[i];
    return d.hi == d.lo ? 0.0f : (float)(v - d.lo) / (float)(d.hi - d.lo);
}
static int plainOf(int i) { const ParamDef& d = kParams[i]; return (int)std::lround(d.lo + e->getParameter(e, i) * (d.hi - d.lo)); }
static void setp(int i, int v) { e->setParameter(e, i, normOf(i, v)); }

static AEffect* openOne()
{
    AEffect* a = entryFn(host);
    a->dispatcher(a, effOpen, 0, 0, nullptr, 0);
    a->dispatcher(a, effSetSampleRate, 0, 0, nullptr, 44100.0f);
    a->dispatcher(a, effSetBlockSize, 0, 256, nullptr, 0);
    a->dispatcher(a, effMainsChanged, 0, 1, nullptr, 0);
    return a;
}
static void closeOne(AEffect* a) { a->dispatcher(a, effMainsChanged, 0, 0, nullptr, 0); a->dispatcher(a, effClose, 0, 0, nullptr, 0); }

static bool waitFor(int ms, bool (*cond)())
{
    for (int t = 0; t < ms; t += 50) { if (cond()) return true; settle(50); }
    return cond();
}

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("usage: plugin_e2e <hypernova.so>\n"); return 2; }
    audioThread = std::this_thread::get_id();
    const char* zip = std::getenv("HN_ROM_ZIP");
    // a drive laid out like the MPC's: <drive>/VST2 Plugins/<plugin folder>, the zip in <drive>/ROMs
    const std::string root = "/tmp/hn_e2e", drive = root + "/drive";
    const std::string tmp = drive + "/VST2 Plugins/GreasyCratez - VST - HyperNova";
    const std::string store = drive + "/ROMs/HyperNova/banks.dat";
    if (std::system(("rm -rf '" + root + "' && mkdir -p '" + tmp + "' '" + drive + "/ROMs'").c_str())) {}
    if (zip && *zip && std::system(("cp '" + std::string(zip) + "' '" + drive + "/ROMs/pack.zip'").c_str())) {}
    setenv("MPC_PLUGIN_FOLDER", tmp.c_str(), 1);

    void* lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!lib) { std::printf("dlopen: %s\n", dlerror()); return 2; }
    entryFn = (Main)dlsym(lib, "VSTPluginMain");
    e = openOne();
    CHECK(e->numParams == kNumParams, "parameter count %d", e->numParams);
    for (int i = 0; i < kNumParams; ++i) CHECK(pname(i) == kParams[i].name, "param %d name %s", i, pname(i).c_str());
    CHECK(e->numPrograms == 1, "no ROM yet: one Init program (%d)", e->numPrograms);
    CHECK(display(P_ROMSTAT) == "No ROM yet - copy zip to MPC", "status '%s'", display(P_ROMSTAT).c_str());
    CHECK(display(P_CENT1) == "0" && display(P_E1LNOTE) == "C3", "value texts: cents '%s', level note '%s'", display(P_CENT1).c_str(), display(P_E1LNOTE).c_str());
    float pk = peakOf(40, {{0x90, 60, 100}, {0x90, 64, 100}});
    CHECK(pk > 0.02f && pk <= 1.0f, "notes sound and stay under full scale (peak %.3f)", pk);
    peakOf(4, {{0x80, 60, 0}, {0x80, 64, 0}});
    // Supernova CC map: CC 105 = filter frequency, CC 106 = resonance, CC 100 = reverb type / early reflections
    peakOf(1, {{0xB0, 105, 33}, {0xB0, 106, 77}, {0xB0, 100, (5 << 3) | 2}});
    CHECK(plainOf(P_FFREQ) == 33 && plainOf(P_FRES) == 77, "CC105/106 -> frequency %d resonance %d", plainOf(P_FFREQ), plainOf(P_FRES));
    CHECK(plainOf(P_RVTYPE) == 5 && plainOf(P_RVER) == 2, "CC100 -> reverb type %d, early refl %d", plainOf(P_RVTYPE), plainOf(P_RVER));
    settle(200);
    CHECK(automates.load() > 0, "CC changes announced to the host");

    // ----- pick-lists (drawn by the skin): Open List says which is showing; choosing closes it, and so does a load
    {
        CHECK(P_UIOPEN == kNumParams - 1 && kParams[P_UIOPEN].nchoices == kNumMenus + 1 && kParams[P_UIOPEN].plugin,
              "Open List is the last parameter, one value per menu (%d, %d)", (int)P_UIOPEN, kParams[P_UIOPEN].nchoices);
        for (int k = 0; k < kNumMenus; ++k) CHECK(kParams[kMenuParam[k]].kind == Kind::Choice, "menu %d is not a choice", k);
        CHECK(plainOf(P_UIOPEN) == 0, "a list is open at the start (%d)", plainOf(P_UIOPEN));
        int kFtype = -1, kRv = -1, kSync = -1;
        for (int k = 0; k < kNumMenus; ++k)
        {
            if (kMenuParam[k] == P_FTYPE) kFtype = k + 1;
            if (kMenuParam[k] == P_RVTYPE) kRv = k + 1;
            if (kMenuParam[k] == P_L2DSYNC) kSync = k + 1;
        }
        CHECK(kFtype > 0 && kRv > 0 && kSync > 0, "filter type, reverb type and LFO2 delay sync have lists");
        CHECK(display(P_UIOPEN) == "Closed", "Open List text '%s'", display(P_UIOPEN).c_str());
        setp(P_UIOPEN, kFtype);                                                // the filter type box was touched
        settle(150);
        CHECK(plainOf(P_UIOPEN) == kFtype && display(P_UIOPEN) == "Filter Type", "the list closed by itself (%d '%s')", plainOf(P_UIOPEN), display(P_UIOPEN).c_str());
        setp(P_RVTYPE, 3);                                                     // another menu's parameter moves: stays open
        setp(P_FFREQ, 40);
        settle(150);
        CHECK(plainOf(P_UIOPEN) == kFtype, "the filter list closed on a reverb type change (%d)", plainOf(P_UIOPEN));
        const int before = automates.load();
        setp(P_FTYPE, 7);                                                      // a name in the list was touched
        CHECK(waitFor(1000, [] { return plainOf(P_UIOPEN) == 0; }), "the list stays open after a choice (%d)", plainOf(P_UIOPEN));
        CHECK(automates.load() > before, "the host was not told that the list closed");
        CHECK(plainOf(P_FTYPE) == 7 && display(P_FTYPE) == "LPF+LPF", "the choice itself: %d '%s'", plainOf(P_FTYPE), display(P_FTYPE).c_str());
        // straight from one list to another; the close key and the dimmed page set 0 themselves
        setp(P_UIOPEN, kRv); settle(100);
        setp(P_UIOPEN, kSync); settle(100);
        setp(P_RVTYPE, 9);
        settle(200);
        CHECK(plainOf(P_UIOPEN) == kSync, "the LFO2 delay sync list closed on a reverb type change (%d)", plainOf(P_UIOPEN));
        setp(P_L2DSYNC, 34);                                                   // the last of its 35 names
        CHECK(waitFor(1000, [] { return plainOf(P_UIOPEN) == 0; }), "the sync list stays open (%d)", plainOf(P_UIOPEN));
        CHECK(display(P_L2DSYNC) == "8BarD", "last sync name '%s'", display(P_L2DSYNC).c_str());
        setp(P_UIOPEN, kRv); settle(100);
        setp(P_UIOPEN, 0); settle(150);                                        // close key
        CHECK(plainOf(P_UIOPEN) == 0 && plainOf(P_RVTYPE) == 9, "closing without choosing changed something (%d, %d)", plainOf(P_UIOPEN), plainOf(P_RVTYPE));
        setp(P_RVTYPE, 5); settle(150);                                        // ... and the closed list does not come back
        CHECK(plainOf(P_UIOPEN) == 0, "a closed list reopened (%d)", plainOf(P_UIOPEN));
        // saved with a list open: the project comes back with it closed, everything else as saved
        setp(P_UIOPEN, kFtype); settle(100);
        void* chunk = nullptr;
        const VstIntPtr len = e->dispatcher(e, effGetChunk, 0, 0, &chunk, 0);
        std::vector<uint8_t> saved((uint8_t*)chunk, (uint8_t*)chunk + len);
        setp(P_UIOPEN, 0); setp(P_FTYPE, 2); settle(100);
        e->dispatcher(e, effSetChunk, 0, (VstIntPtr)saved.size(), saved.data(), 0);
        CHECK(waitFor(1000, [] { return plainOf(P_UIOPEN) == 0; }), "a project opened with a pick-list showing (%d)", plainOf(P_UIOPEN));
        CHECK(plainOf(P_FTYPE) == 7 && plainOf(P_L2DSYNC) == 34, "the restored choices (%d, %d)", plainOf(P_FTYPE), plainOf(P_L2DSYNC));
        setp(P_FTYPE, 0); setp(P_L2DSYNC, 0); setp(P_RVTYPE, 5); setp(P_FFREQ, 33);
        settle(1600);                                                          // past the guard a load starts
    }

    if (zip && *zip)
    {
        CHECK(waitFor(6000, [] { return display(P_ROMFILE) == "pack.zip"; }), "ROM page lists the zip ('%s')", display(P_ROMFILE).c_str());
        setp(P_ROMFILE, 0);
        setp(P_IMPORT, 1);
        CHECK(waitFor(20000, [] { return display(P_ROMSTAT).find("programs") != std::string::npos; }), "import finished: '%s'", display(P_ROMSTAT).c_str());
        std::printf("  status: %s\n", display(P_ROMSTAT).c_str());
        CHECK(plainOf(P_IMPORT) == 0, "Import button released by the plugin");
        Banks b;
        CHECK(loadBanks(store, b) && b.count() == 1224, "banks.dat written to <drive>/ROMs/HyperNova (%d programs)", b.count());
        CHECK(std::system(("test ! -e '" + tmp + "/ROM/banks.dat'").c_str()) == 0, "nothing written into the plugin folder");
        // MPC preset files, one folder per bank
        const std::string pdir = drive + "/MPC Documents/Plugin Presets/Instruments/GreasyCratez - VST - HyperNova";
        CHECK(waitFor(30000, [] { return display(P_ROMSTAT) == "1224 programs + presets"; }), "presets written: '%s'", display(P_ROMSTAT).c_str());
        CHECK(std::system(("test $(ls '" + pdir + "/Bank A' | wc -l) -eq 128 && test $(ls '" + pdir + "/Bank H' | wc -l) -eq 128 && test $(ls '" + pdir + "/Drums' | wc -l) -eq 200").c_str()) == 0,
              "128 presets per bank folder, 200 in Drums");
        {
            std::ifstream xf(pdir + "/Bank A/A021 New World Pluck.xpl");
            std::stringstream ss; ss << xf.rdbuf();
            std::string x = ss.str();
            CHECK(x.find("<preset>A021 New World Pluck</preset>") != std::string::npos && x.find("uid=\"48704e76\"") != std::string::npos
                  && x.find("format=\"VST\" category=\"Synth\" manufacturer=\"GreasyCratez\"") != std::string::npos, "preset XML like the MPC's own");
            size_t a = x.find("<state>"), z = x.find("</state>");
            std::vector<uint8_t> st;
            CHECK(a != std::string::npos && z != std::string::npos && juceBase64Decode(x.substr(a + 7, z - a - 7), st) && st.size() > 160
                  && std::memcmp(st.data(), "CcnK", 4) == 0 && std::memcmp(st.data() + 160, "MPCP", 4) == 0, "state decodes to a VST bank holding the plugin chunk");
            if (st.size() > 160)
            {
                setp(P_VOLUME, 77);
                setp(P_BANK, 3); setp(P_PROG, 5); settle(400);     // something else first
                e->dispatcher(e, effSetChunk, 0, (VstIntPtr)(st.size() - 160), st.data() + 160, 0);
                settle(2000);
                int want[kNumParams];
                decodeProgram(*b.find(0, 21), want);
                int bad = 0;
                for (int i = 0; i < kNumParams; ++i) if (!kParams[i].plugin && plainOf(i) != want[i]) ++bad;
                CHECK(bad == 0 && plainOf(P_BANK) == 0 && plainOf(P_PROG) == 21, "loading the A021 preset file sets the program (%d differ)", bad);
                CHECK(plainOf(P_VOLUME) == 77, "a preset keeps the user's Volume (%d)", plainOf(P_VOLUME));
                setp(P_VOLUME, 100);
            }
        }
        // load A021 with the knobs (after the start-up guard that protects a project being restored)
        settle(1600);
        setp(P_BANK, 0);
        setp(P_PROG, 21);
        settle(400);
        int want[kNumParams];
        decodeProgram(*b.find(0, 21), want);
        int bad = 0;
        for (int i = 0; i < kNumParams; ++i)
            if (!kParams[i].plugin && plainOf(i) != want[i]) { if (bad < 4) std::printf("  %s: %d, want %d\n", kParams[i].id, plainOf(i), want[i]); ++bad; }
        CHECK(bad == 0, "Program knob loaded A021 into every parameter (%d differ)", bad);
        CHECK(display(P_PROG) == "A021 New World Pluck", "program display '%s'", display(P_PROG).c_str());
        // step buttons: one program / one bank per tap, released by the plugin
        setp(P_PROGUP, 1); settle(300);
        CHECK(plainOf(P_PROG) == 22 && plainOf(P_PROGUP) == 0, "PROG + -> A022 (%d), button released (%d)", plainOf(P_PROG), plainOf(P_PROGUP));
        setp(P_PROGDN, 1); settle(300);
        setp(P_BANKUP, 1); settle(300);
        CHECK(plainOf(P_BANK) == 1 && plainOf(P_PROG) == 21, "BANK + -> B021 (%d/%d)", plainOf(P_BANK), plainOf(P_PROG));
        decodeProgram(*b.find(1, 21), want);
        CHECK(plainOf(P_FFREQ) == want[P_FFREQ] && plainOf(P_E1R) == want[P_E1R], "B021 loaded by the bank button");
        setp(P_BANKDN, 1); settle(300);
        setp(P_PROG, 127); settle(400);
        setp(P_PROGUP, 1); settle(300);
        CHECK(plainOf(P_BANK) == 1 && plainOf(P_PROG) == 0, "PROG + past A127 goes on to B000 (%d/%d)", plainOf(P_BANK), plainOf(P_PROG));
        setp(P_BANK, 0); setp(P_PROG, 21); settle(400);
        decodeProgram(*b.find(0, 21), want);
        pk = peakOf(60, {{0x90, 60, 100}});
        CHECK(pk > 0.01f, "A021 sounds (peak %.3f)", pk);
        peakOf(4, {{0x80, 60, 0}});
        // state: edit, save, load another program, restore -> the edit comes back and no ROM program overwrites it
        setp(P_FFREQ, 11);
        void* chunk = nullptr;
        VstIntPtr len = e->dispatcher(e, effGetChunk, 0, 0, &chunk, 0);
        std::vector<uint8_t> saved((uint8_t*)chunk, (uint8_t*)chunk + len);
        setp(P_PROG, 22);
        settle(400);
        CHECK(plainOf(P_FFREQ) != 11 || want[P_FFREQ] == 11, "another program loaded");
        e->dispatcher(e, effSetChunk, 0, (VstIntPtr)saved.size(), saved.data(), 0);
        settle(2000);
        CHECK(plainOf(P_PROG) == 21 && plainOf(P_FFREQ) == 11, "restored state kept (prog %d, freq %d)", plainOf(P_PROG), plainOf(P_FFREQ));
        closeOne(e);
        // a plugin update replaces the whole plugin folder: the banks must survive it
        if (std::system(("rm -rf '" + tmp + "' && mkdir -p '" + tmp + "'").c_str())) {}
        // a new instance lists the factory programs; picking one from the host loads it
        e = openOne();
        CHECK(e->numPrograms == 1224, "new instance lists 1224 programs (%d)", e->numPrograms);
        char nm[64] = {};
        e->dispatcher(e, effGetProgramNameIndexed, 21, 0, nm, 0);
        CHECK(std::string(nm) == "A021 New World Pluck", "program 21 name '%s'", nm);
        e->dispatcher(e, effGetProgramNameIndexed, 1024, 0, nm, 0);
        CHECK(std::string(nm).rfind("R000 ", 0) == 0, "drum programs follow ('%s')", nm);
        settle(1700);                           // past the start-up guard
        e->dispatcher(e, effSetProgram, 0, 600, nullptr, 0);   // E088
        settle(500);
        CHECK(plainOf(P_BANK) == 4 && plainOf(P_PROG) == 88, "host preset 600 -> bank E program 88 (%d/%d)", plainOf(P_BANK), plainOf(P_PROG));
        decodeProgram(*b.find(4, 88), want);
        CHECK(plainOf(P_FFREQ) == want[P_FFREQ] && plainOf(P_W1) == want[P_W1] && plainOf(P_E1R) == want[P_E1R], "E088 values loaded");
        e->dispatcher(e, effSetProgram, 0, 1024 + 150, nullptr, 0);   // drum voice 150 -> bank Drum 2
        settle(500);
        CHECK(plainOf(P_BANK) == 9 && plainOf(P_PROG) == 22 && display(P_PROG).rfind("R150 ", 0) == 0,
              "host preset 1174 -> Drum 2 / 22 '%s'", display(P_PROG).c_str());
    }
    if (zip && *zip)
    {
        // 0.1.0 kept banks.dat in <plugin folder>/ROM: such a file is moved to the drive on first load
        closeOne(e);
        if (std::system(("mkdir -p '" + tmp + "/ROM' && mv '" + store + "' '" + tmp + "/ROM/banks.dat'").c_str())) {}
        e = openOne();
        CHECK(e->numPrograms == 1224, "legacy ROM/banks.dat still loads (%d programs)", e->numPrograms);
        Banks m;
        CHECK(loadBanks(store, m) && m.count() == 1224 && std::system(("test ! -e '" + tmp + "/ROM/banks.dat'").c_str()) == 0,
              "legacy banks.dat moved to <drive>/ROMs/HyperNova");
    }
    else std::printf("  (HN_ROM_ZIP not set: ROM import part skipped)\n");
    CHECK(automatesOnAudio.load() == 0, "%d host notifications came from the audio thread", automatesOnAudio.load());
    closeOne(e);
    if (std::system(("rm -rf '" + root + "'").c_str())) {}
    if (fails) { std::printf("plugin_e2e: %d FAILED\n", fails); return 1; }
    std::printf("plugin_e2e: all passed\n");
    return 0;
}

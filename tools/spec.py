#!/usr/bin/env python3
"""HyperNova: the single source of truth for parameters, ROM decoding and the screen layout.

Every Supernova II program parameter is stored with the value the original instrument uses (its 7-bit byte), so a
factory program from the user's OS EPROM loads 1:1. Where the original stores an enumeration as a "packed NRPN"
value (for example LFO 2 waves 20..23) the parameter is the index (value - base).

Where each value lives in the EPROM (found in the OS 2.0 image, docs/ROM-FORMAT.md):
  R n   byte n of a 286-byte program record (16-char name + 270 data bytes, 512 records from 0x80000). The offsets come
        from the firmware's own CC->offset table (0x6525C) and NRPN 0-127 table (0x6535C), so they are exact.
  X n   byte n of the 88-byte OS 2.0 extension record that belongs to the same program (512 records from 0xC0000).
  RB n,shift,mask / XB ...  a bit field inside such a byte.
  FN    computed by the loader (named in the 'fn' field).
  None  a plugin-only parameter (not stored by the original).
'guess' marks decodings inferred from the data (statistics over the 512 factory programs), not proven by a firmware
table. docs/ROM-FORMAT.md lists them.

Parameter order is FROZEN once anyone has projects: append only.
"""

SYNC = ["Off", "32T", "32nd", "16T", "16th", "8T", "16D", "8th", "4T", "8D", "4th", "2T", "4D", "2nd", "1BarT", "2D",
        "1 Bar", "2BarT", "1BarD", "2 Bars", "4BarT", "3 Bars", "5BarT", "4 Bars", "3BarD", "7BarT", "5 Bars", "8BarT",
        "6 Bars", "7 Bars", "5BarD", "8 Bars", "6BarD", "7BarD", "8BarD"]
# length of each SYNC entry in quarter notes (index 0 = Off)
SYNC_QN = [0, 1 / 12, 1 / 8, 1 / 6, 1 / 4, 1 / 3, 3 / 8, 1 / 2, 2 / 3, 3 / 4, 1, 4 / 3, 3 / 2, 2, 8 / 3, 3, 4, 16 / 3, 6, 8,
           32 / 3, 12, 40 / 3, 16, 18, 56 / 3, 20, 64 / 3, 24, 28, 30, 32, 36, 42, 48]
SEMIS = ["%+d" % s if s else "0" for s in range(-12, 13)]
OSC_WAVES = ["Square", "Saw", "Audio In1", "Audio In2", "Dbl Saw"]
FILTER_TYPES = ["LPF", "BPF", "HPF", "Res LPF", "Res BPF", "Res HPF", "Notch", "LPF+LPF", "BPF+BPF", "HPF+HPF",
                "LPF+BPF", "BPF+HPF"]
GLIDES = ["Normal", "Auto", "2 Down", "2 Up", "5 Down", "5 Up", "7 Down", "7 Up", "12 Down", "12 Up"]
REVERBS = ["Gated Rev", "Gated Rise", "Gated Gentle", "Gated Fall", "Dry Chamber", "Echo Chamb", "Small Room",
           "Big Room", "Medium 1", "Medium 2", "Med Plate 1", "Med Plate 2", "Large 1", "Large 2", "Lg Plate 1",
           "Lg Plate 2"]
FX_CONFIGS = ["D+R+C", "D>R>C", "D>C>R", "R>D>C", "R>C>D", "C>D>R", "C>R>D", "D+[R>C]", "D+[C>R]", "R+[D>C]",
              "R+[C>D]", "C+[D>R]", "C+[R>D]", "D>[R+C]", "R>[D+C]", "C>[D+R]", "[R+C]>D", "[D+C]>R", "[D+R]>C"]
CHORUS_TYPES = ["Phaser", "Chorus/Flg", "Quad Chorus", "Ensemble", "Rotary"]
DELAY_RATIOS = ["1:1", "1:0.75", "0.75:1", "1:0.66", "0.66:1", "1:0.5", "0.5:1", "1:0.33", "0.33:1", "1:0.25",
                "0.25:1", "1:Off", "Off:1"]
ARP_ORDERS = ["Up", "Up Fill", "Down", "Down Fill", "Played", "Played Fill"]
BANKS = ["A", "B", "C", "D", "E", "F", "G", "H", "Drum", "Drum 2"]

PARAMS = []


def _add(pid, name, kind, lo=0, hi=127, default=0, choices=None, disp="u", src=None, fn=None, guess=False,
         automatable=True, plugin=False):
    PARAMS.append(dict(id=pid, name=name, kind=kind, lo=lo, hi=hi, default=default, choices=choices, disp=disp,
                       src=src, fn=fn, guess=guess, automatable=automatable, plugin=plugin))


def U(pid, name, src, default=0, **kw):        # 0..127
    _add(pid, name, "int", 0, 127, default, disp="u", src=src, **kw)


def BI(pid, name, src, default=64, **kw):      # -64..+63, stored 0..127
    _add(pid, name, "int", 0, 127, default, disp="b", src=src, **kw)


def CH(pid, name, choices, src, default=0, **kw):   # src = (where, offset, base)
    _add(pid, name, "choice", 0, len(choices) - 1, default, choices=list(choices), disp="c", src=src, **kw)


def SW(pid, name, src, default=0, **kw):
    _add(pid, name, "bool", 0, 1, default, choices=["Off", "On"], disp="c", src=src, **kw)


# ---------------------------------------------------------------------------------------------------------------
# 0..: plugin + program selection (parameter 0 must be harmless: the host nudges it on every load)
# ---------------------------------------------------------------------------------------------------------------
U("volume", "Volume", None, 100, plugin=True)
CH("bank", "Bank", BANKS, None, 0, plugin=True)
_add("prog", "Program", "int", 0, 127, 0, disp="prog", plugin=True)
_add("romfile", "ROM File", "int", 0, 15, 0, disp="romfile", plugin=True)
SW("import", "Import ROM", None, 0, plugin=True)
_add("romstat", "ROM Status", "int", 0, 15, 0, disp="romstat", plugin=True, automatable=False)
_add("maxvoices", "Polyphony", "int", 1, 16, 8, disp="n", plugin=True)
SW("latch", "Arp Latch", None, 0, plugin=True)
_add("arpbpm", "Arp Tempo", "int", 40, 240, 120, disp="n", plugin=True)
SW("fxbypass", "FX Bypass", None, 0, plugin=True)
SW("oneshot", "Drum 1-Shot", None, 0, plugin=True)
SW("oscbypass", "Osc Flt Byp", None, 0, plugin=True)

# ---------------------------------------------------------------------------------------------------------------
# Oscillators 1..3: 34-byte blocks at R22, R56, R90
# ---------------------------------------------------------------------------------------------------------------
INIT_WAVE = 1
for n in (1, 2, 3):
    b = 22 + 34 * (n - 1)
    CH("w%d" % n, "Osc%d Wave" % n, OSC_WAVES, ("R", b, 10 * (n - 1)), INIT_WAVE)
    CH("oct%d" % n, "Osc%d Octave" % n, ["-2", "-1", "0", "+1", "+2"], ("R", b + 1, 30 + 5 * (n - 1)), 2)
    CH("semi%d" % n, "Osc%d Semi" % n, SEMIS, ("R", b + 2, 45 + 25 * (n - 1)), 12)
    BI("cent%d" % n, "Osc%d Cents" % n, ("R", b + 3))
    CH("bend%d" % n, "Osc%d Bend" % n, SEMIS, ("R", b + 4, 52), 14)
    U("ptrk%d" % n, "Osc%d PitchTrk" % n, ("R", b + 5), 127)
    BI("pwh%d" % n, "Osc%d Pitch Wh" % n, ("R", b + 6))
    BI("pe2%d" % n, "Osc%d Pitch E2" % n, ("R", b + 7))
    BI("pe3%d" % n, "Osc%d Pitch E3" % n, ("R", b + 8))
    BI("pl1%d" % n, "Osc%d Pitch L1" % n, ("R", b + 9))
    BI("pl2%d" % n, "Osc%d Pitch L2" % n, ("R", b + 10))
    BI("whl1%d" % n, "Osc%d Wh>LFO1" % n, ("R", b + 11), 70)
    BI("atl1%d" % n, "Osc%d AT>LFO1" % n, ("R", b + 12), 70)
    U("hard%d" % n, "Osc%d Hardness" % n, ("R", b + 13), 127)
    BI("hwh%d" % n, "Osc%d Hard Wh" % n, ("R", b + 14))
    BI("he2%d" % n, "Osc%d Hard E2" % n, ("R", b + 15))
    BI("he3%d" % n, "Osc%d Hard E3" % n, ("R", b + 16))
    BI("hl1%d" % n, "Osc%d Hard L1" % n, ("R", b + 17))
    BI("hl2%d" % n, "Osc%d Hard L2" % n, ("R", b + 18))
    BI("wid%d" % n, "Osc%d Width" % n, ("R", b + 19))
    BI("wwh%d" % n, "Osc%d Width Wh" % n, ("R", b + 20))
    BI("we2%d" % n, "Osc%d Width E2" % n, ("R", b + 21))
    BI("we3%d" % n, "Osc%d Width E3" % n, ("R", b + 22))
    BI("wl1%d" % n, "Osc%d Width L1" % n, ("R", b + 23))
    BI("wl2%d" % n, "Osc%d Width L2" % n, ("R", b + 24))
    U("sync%d" % n, "Osc%d Sync" % n, ("R", b + 25), 0)
    BI("swh%d" % n, "Osc%d Sync Wh" % n, ("R", b + 26))
    BI("se2%d" % n, "Osc%d Sync E2" % n, ("R", b + 27))
    BI("se3%d" % n, "Osc%d Sync E3" % n, ("R", b + 28))
    BI("sl1%d" % n, "Osc%d Sync L1" % n, ("R", b + 29))
    BI("sl2%d" % n, "Osc%d Sync L2" % n, ("R", b + 30))
    U("skf%d" % n, "Osc%d SyncKey" % n, ("R", b + 31), 0)
    BI("skew%d" % n, "Osc%d Skew" % n, ("R", b + 32))
    U("fmt%d" % n, "Osc%d Formant" % n, ("R", b + 33), 127)

# ---------------------------------------------------------------------------------------------------------------
# Mixer: 6 sources x (level, wheel, env2, env3, lfo1, lfo2) at R124..R159
# ---------------------------------------------------------------------------------------------------------------
MIX_SRC = [("o1", "Osc1", 64), ("o2", "Osc2", 64), ("o3", "Osc3", 64), ("r13", "Ring1*3", 0), ("r23", "Ring2*3", 0),
           ("nz", "Noise", 0)]
for i, (sid, sname, dflt) in enumerate(MIX_SRC):
    b = 124 + 6 * i
    U("mix_%s" % sid, "%s Mix" % sname, ("R", b), dflt)
    BI("mwh_%s" % sid, "%s Mix Wh" % sname, ("R", b + 1))
    BI("me2_%s" % sid, "%s Mix E2" % sname, ("R", b + 2))
    BI("me3_%s" % sid, "%s Mix E3" % sname, ("R", b + 3))
    BI("ml1_%s" % sid, "%s Mix L1" % sname, ("R", b + 4))
    BI("ml2_%s" % sid, "%s Mix L2" % sname, ("R", b + 5))
U("nhard", "Noise Hard", ("R", 201), 127)
U("nhwh", "Noise Hard Wh", ("R", 202), 0)
BI("nhe2", "Noise Hard E2", ("R", 203))
BI("nhe3", "Noise Hard E3", ("R", 204))
BI("nhl1", "Noise Hard L1", ("R", 205))
BI("nhl2", "Noise Hard L2", ("R", 206))
SW("fm13", "FM 1*3", ("XB", 3, 0, 1), 0)
SW("fm23", "FM 2*3", ("XB", 3, 1, 1), 0)
SW("fmnz", "FM Noise", ("XB", 3, 2, 1), 0, guess=True)

# ---------------------------------------------------------------------------------------------------------------
# LFOs
# ---------------------------------------------------------------------------------------------------------------
for n, b, wb, tb, db, rb, rbase, x in ((1, 160, 16, 24, 124, 180, 28, 0), (2, 170, 20, 26, 126, 181, 31, 1)):
    U("l%ddelay" % n, "LFO%d Delay" % n, ("R", b))
    CH("l%dwave" % n, "LFO%d Wave" % n, ["Square", "Saw", "Triangle", "S&H"], ("R", b + 1, wb), 2)
    U("l%doff" % n, "LFO%d Offset" % n, ("R", b + 2))
    U("l%dspd" % n, "LFO%d Speed" % n, ("R", b + 3), 0)
    BI("l%dse3" % n, "LFO%d Spd E3" % n, ("R", b + 4))
    BI("l%dswh" % n, "LFO%d Spd Wh" % n, ("R", b + 5))
    BI("l%dsat" % n, "LFO%d Spd AT" % n, ("R", b + 6))
    CH("l%dsync" % n, "LFO%d Sync" % n, SYNC, ("R", b + 7, 0), 0)
    CH("l%dtrig" % n, "LFO%d Trigger" % n, ["Freewheel", "Keysync"], ("R", b + 8, tb), 1)
    CH("l%ddtrig" % n, "LFO%d DlyTrig" % n, ["Multi", "Single"], ("R", b + 9, db), 0)
    CH("l%drange" % n, "LFO%d Range" % n, ["Slow", "Normal", "Fast"], ("R", rb, rbase), 0)
    U("l%dslew" % n, "LFO%d Slew" % n, ("X", x), 0)
    CH("l%ddsync" % n, "LFO%d DlySync" % n, SYNC, ("X", 38 + x, 0), 0, guess=True)
    CH("l%ddmode" % n, "LFO%d DlyMode" % n, ["Fade In", "Fade Out", "Gate"], ("X", 56 + x, 0), 0, guess=True)

# ---------------------------------------------------------------------------------------------------------------
# Envelopes (env 1 = amp)
# ---------------------------------------------------------------------------------------------------------------
U("e1a", "Env1 Attack", ("R", 194), 8)
U("e1d", "Env1 Decay", ("R", 195), 0)
U("e1s", "Env1 Sustain", ("R", 196), 127)
U("e1r", "Env1 Release", ("R", 197), 8)
BI("e1vel", "Env1 Velocity", ("R", 198))
BI("e1wh", "Env1 Wheel", ("R", 199))
BI("e1at", "Env1 AT", ("R", 200))
for n, b in ((2, 188), (3, 182)):
    U("e%da" % n, "Env%d Attack" % n, ("R", b), 0)
    U("e%dd" % n, "Env%d Decay" % n, ("R", b + 1), 0)
    U("e%ds" % n, "Env%d Sustain" % n, ("R", b + 2), 127)
    U("e%dr" % n, "Env%d Release" % n, ("R", b + 3), 0)
    BI("e%dvel" % n, "Env%d Velocity" % n, ("R", b + 4))
    U("e%ddelay" % n, "Env%d Delay" % n, ("R", b + 5), 0)
for n in (1, 2, 3):
    SW("e%dmulti" % n, "Env%d Multi" % n, None, 1, fn="envtrig")
    BI("e%dtrk" % n, "Env%d KeyTrk" % n, ("X", 3 + n))
    U("e%drep" % n, "Env%d AD Rep" % n, ("X", 12 + n), 0)
    U("e%dstime" % n, "Env%d SusTime" % n, ("X", 15 + n), 127)
    BI("e%dltrk" % n, "Env%d LvlTrk" % n, ("X", 18 + n))
    BI("e%dsrate" % n, "Env%d SusRate" % n, ("X", 21 + n))
    _add("e%dlnote" % n, "Env%d LvlNote" % n, "int", 0, 127, 60, disp="note", src=("X", 24 + n))

# ---------------------------------------------------------------------------------------------------------------
# Filter
# ---------------------------------------------------------------------------------------------------------------
CH("ftype", "Filter Type", FILTER_TYPES, ("R", 207, 3), 0)
CH("fslope", "Filter Slope", ["12 dB", "18 dB", "24 dB"], ("R", 208, 0), 0)
U("ffreq", "Frequency", ("R", 211), 127)
U("fres", "Resonance", ("R", 221), 0)
U("fdrive", "Overdrive", ("R", 210), 16)
U("fqnorm", "Q Normalise", ("R", 230), 0)
U("ftrack", "Flt Tracking", ("R", 220), 127)
U("fwidth", "Flt Width", ("X", 7), 0)
BI("fcurve", "OD Curve", ("X", 30))
BI("ffwh", "Freq Wheel", ("R", 212))
BI("ffat", "Freq AT", ("R", 213))
BI("ffe2", "Freq Env2", ("R", 214))
BI("ffe3", "Freq Env3", ("R", 215))
BI("ffl1", "Freq LFO1", ("R", 216))
BI("ffl2", "Freq LFO2", ("R", 217))
BI("ffwl2", "Freq Wh>L2", ("R", 218))
BI("ffal2", "Freq AT>L2", ("R", 219))
BI("frwh", "Res Wheel", ("R", 222))
BI("frat", "Res AT", ("R", 223))
BI("fre2", "Res Env2", ("R", 224))
BI("fre3", "Res Env3", ("R", 225))
BI("frl1", "Res LFO1", ("R", 226))
BI("frl2", "Res LFO2", ("R", 227))
BI("frwl2", "Res Wh>L2", ("R", 228))
BI("fral2", "Res AT>L2", ("R", 229))

# ---------------------------------------------------------------------------------------------------------------
# Voice control
# ---------------------------------------------------------------------------------------------------------------
U("proglvl", "Prog Level", ("R", 236), 63)
U("porta", "Portamento", ("R", 231), 0)
CH("glide", "Glide Type", GLIDES, ("R", 232, 42), 0)
CH("portype", "Porta Type", ["Porta", "Gliss"], ("R", 233, 120), 0)
CH("pormode", "Porta Mode", ["Linear", "Exp"], ("R", 234, 122), 1)
CH("poly", "Voice Mode", ["Mono", "Poly"], None, 1, fn="poly")
SW("unison", "Unison", ("RB", 238, 5, 1), 0)
CH("univ", "Uni Voices", ["2", "3", "4", "5", "6", "7", "8"], None, 0, fn="univ")
U("unidet", "Uni Detune", ("X", 2), 0)
U("drift", "VCO Drift", ("X", 8), 0)
CH("polymode", "Poly Mode", ["Mode 1", "Mode 2"], ("RB", 253, 0, 1), 0, guess=True)
CH("oscmode", "Osc Mode", ["Percussive", "Ensemble"], ("RB", 253, 1, 1), 1, guess=True)
U("startph", "Start Phase", ("X", 28), 0)

# ---------------------------------------------------------------------------------------------------------------
# Arpeggiator
# ---------------------------------------------------------------------------------------------------------------
SW("arpon", "Arp On", None, 0, fn="arpon")
_add("arppat", "Arp Pattern", "int", 0, 127, 56, disp="n", src=("R", 239), guess=True)
CH("arpbank", "Arp Bank", ["Mono", "Poly", "User"], ("R", 240, 76), 0)
CH("arpsync", "Arp Sync", SYNC, ("R", 252, 0), 4)
U("arpgate", "Arp Gate", ("R", 241), 0, guess=True)
CH("arpvel", "Arp Velocity", ["Played", "Full", "Half", "Pattern"], ("R", 242, 86), 0)
SW("arpkey", "Arp Keysync", None, 0, fn="arpkey")
CH("arporder", "Arp Order", ARP_ORDERS, ("R", 244, 122), 1)
CH("arpquant", "Arp Quantize", ["Off", "Mode 1", "Mode 2", "Mode 3", "Mode 4"], ("R", 245, 81), 4)
CH("arpoct", "Arp Octaves", ["1", "2", "3", "4"], ("R", 246, 1), 0)
CH("arpltype", "Arp LatchTyp", ["Constant", "Pattern"], ("R", 248, 79), 0)

# ---------------------------------------------------------------------------------------------------------------
# Effects (R254.. is the effects block; the firmware's CC table gives its slots as 10000+k)
# ---------------------------------------------------------------------------------------------------------------
CH("fxcfg", "FX Config", FX_CONFIGS, ("R", 275, 36), 1)
U("fxmorph", "FX Morph", ("R", 285), 0)
U("fxdry", "Dry Level", ("R", 260), 127)
U("dist", "Distortion", ("R", 254), 0)
BI("distwh", "Dist Wheel", ("R", 255))
BI("distcurve", "Dist Curve", ("X", 59), guess=True)
BI("distcomp", "Gain Comp", ("X", 58), guess=True)
U("distout", "Dist Output", ("X", 68), 127, guess=True)
BI("eqbass", "EQ Bass", ("R", 256))
BI("eqtreb", "EQ Treble", ("R", 257))
U("combfreq", "Comb Freq", ("R", 258), 64)
BI("comboost", "Comb Boost", ("R", 259))
U("combspd", "Comb Speed", ("X", 66), 0, guess=True)
BI("combdep", "Comb Depth", ("X", 67), guess=True)
BI("combspr", "Comb Spread", ("X", 65), guess=True)
BI("combbwh", "Comb Boost Wh", ("X", 70), guess=True)
BI("combfwh", "Comb Freq Wh", None)
CH("combsync", "Comb Sync", SYNC, None, 0)
U("chsend", "Chorus Level", ("R", 270), 0)
BI("chwh", "Chorus Wheel", ("R", 271))
U("chspd", "Chorus Speed", ("R", 272), 27)
U("chdep", "Chorus Depth", ("R", 273), 33)
BI("chfb", "Chorus Fdbk", ("R", 274))
CH("chtype", "Chorus Type", CHORUS_TYPES, None, 1, fn="chtype")
CH("chsync", "Chorus Sync", SYNC, ("R", 284, 0), 0, guess=True)
U("chdelay", "Chorus Delay", ("X", 60), 32, guess=True)
BI("chwave", "Chorus Wave", ("X", 61), guess=True)
U("chspd2", "Speed 2", ("X", 62), 80, guess=True)
U("chinert", "Inertia", ("X", 63), 32, guess=True)
U("chwidth", "Chorus Width", ("X", 64), 32, guess=True)
CH("chwmode", "Wheel Mode", ["FX Amount", "Threshold"], None, 0)
U("dlsend", "Delay Level", ("R", 276), 0)
BI("dlwh", "Delay Wheel", ("R", 277))
U("dltime", "Delay Time", ("R", 278), 75)
U("dlfb", "Delay Fdbk", ("R", 279), 20)
U("dldamp", "Delay Damp", ("R", 280), 20)
U("dlwidth", "Delay Width", ("R", 282), 127)
CH("dlsync", "Delay Sync", SYNC, ("R", 283, 0), 7)
CH("dlratio", "Delay Ratio", DELAY_RATIOS, None, 0, fn="dlratio")
U("rvsend", "Reverb Level", ("R", 265), 0)
BI("rvwh", "Reverb Wheel", ("R", 266))
U("rvdecay", "Reverb Decay", ("R", 267), 80)
U("rvdamp", "Reverb Damp", ("R", 268), 20)
CH("rvtype", "Reverb Type", REVERBS, ("RB", 269, 3, 15), 9)
CH("rver", "Early Refl", [str(i) for i in range(8)], ("RB", 269, 0, 7), 6)
BI("pan", "Pan", ("R", 261))
CH("pantype", "Pan Type", ["Autopan", "Tremolo", "L-R", "R-L"], ("R", 264, 55), 0)
U("panspd", "Pan Speed", ("R", 262), 34)
U("pandep", "Pan Depth", ("R", 263), 0)

# 0.1.2: step buttons like the Supernova's bank / prog arrow buttons (momentary; the plugin releases them)
SW("progdn", "Prog -", None, 0, plugin=True)
SW("progup", "Prog +", None, 0, plugin=True)
SW("bankdn", "Bank -", None, 0, plugin=True)
SW("bankup", "Bank +", None, 0, plugin=True)

# 0.1.6 (appended): which pick-list is showing (0 = none). The MPC's own menu overlay opens with empty rows for a
# third-party plugin (MPC OS 3.10.1.12), so the lists are drawn by the skin: touching a menu box sets this, the list
# of that menu is shown while it has that value, and the plugin puts it back to 0 once a choice was made (and when a
# project or preset is loaded). Value k + 1 = MENUS[k]: append only, like the parameters.
# (An ordinary, automatable parameter on purpose: the touch keys known to work on the device are all of that kind.)
MENUS = ["ftype", "l1sync", "l1dsync", "l1dmode", "l2sync", "l2dsync", "l2dmode", "arpbank", "arpvel", "arpquant",
         "arpltype", "glide", "portype", "pormode", "polymode", "oscmode", "fxcfg", "combsync", "chsync", "chwmode",
         "dlsync", "dlratio", "rvtype", "rver"]
CH("uiopen", "Open List", ["Closed"], None, 0, plugin=True)

# 0.2.0: append controls so older projects and automation retain their parameter indices.
CH("pansync", "Pan Sync", SYNC, None)
SW("panfx", "Pan Effects", None)
BI("outbal", "Balance", None, plugin=True)
_add("outwidth", "Output Width", "int", 0, 200, 100, disp="n", plugin=True)
MENUS.append("pansync")

IDX ={p["id"]: i for i, p in enumerate(PARAMS)}
PARAMS[IDX["uiopen"]].update(choices=["Closed"] + [PARAMS[IDX[m]]["name"] for m in MENUS], hi=len(MENUS))

# ---------------------------------------------------------------------------------------------------------------
# Screen: six function keys (all visible at once on the MPC), each a section of the Supernova II panel, with
# sub-tabs. Each page lists its Q-Link groups: 'groups' = up to 4 groups of up to 4 parameter ids, 'dir' = Column
# (a group is a vertical column, like the original's destination columns) or Row (a group runs left to right, like
# the envelope sliders). Where everything sits on the page, and the touch-only buttons and menus beside the knobs,
# is tools/make_skin.py (one layout function per page, named by 'lay').
#
#   PROGRAM  PROGRAM, ARP, ROM              the keyboard's lower deck: display, bank / prog, arpeggiator
#   OSC      OSC 1, OSC 2, OSC 3, MIXER     the Oscillators section
#   MOD      MOD 1, MOD 2, MOD 3, MIX MOD   its "modulation" block: destination x source, the whole matrix per page
#   FILTER   FILTER, FLT MOD
#   LFO/ENV  LFOs, ENV 1, ENV 2, ENV 3
#   FX       DIST/EQ, CHORUS, DLY/REV
# ---------------------------------------------------------------------------------------------------------------
def _osc_page(n):
    return dict(key="OSC", tab="OSC %d" % n, title="Oscillator %d" % n, dir="Column", lay="osc", n=n,
                groups=[("tune", ["oct%d" % n, "semi%d" % n, "cent%d" % n, "ptrk%d" % n]),
                        ("level / shape", ["mix_o%d" % n, "wid%d" % n, "hard%d" % n]),
                        ("sync", ["sync%d" % n, "skf%d" % n, "skew%d" % n, "fmt%d" % n]),
                        ("bend / vibrato", ["bend%d" % n, "whl1%d" % n, "atl1%d" % n])])


def _mod_page(n):
    # columns = destinations, rows = sources (lfo 1, lfo 2, env 2, env 3 on the Q-Links); the wheel row and the mix
    # column are touch knobs around the Q-Link block, so one page shows the oscillator's whole matrix
    return dict(key="MOD", tab="MOD %d" % n, title="Oscillator %d modulation" % n, dir="Column", lay="matrix", n=n,
                groups=[("pitch", ["pl1%d" % n, "pl2%d" % n, "pe2%d" % n, "pe3%d" % n]),
                        ("width", ["wl1%d" % n, "wl2%d" % n, "we2%d" % n, "we3%d" % n]),
                        ("sync", ["sl1%d" % n, "sl2%d" % n, "se2%d" % n, "se3%d" % n]),
                        ("hardness", ["hl1%d" % n, "hl2%d" % n, "he2%d" % n, "he3%d" % n])],
                wheel=["pwh%d" % n, "wwh%d" % n, "swh%d" % n, "hwh%d" % n],
                extra=("mix", ["ml1_o%d" % n, "ml2_o%d" % n, "me2_o%d" % n, "me3_o%d" % n, "mwh_o%d" % n]))


def _env_page(n):
    rows = [("envelope", ["e%da" % n, "e%dd" % n, "e%ds" % n, "e%dr" % n])]
    if n == 1:
        rows += [("response", ["e1vel", "e1trk", "e1wh", "e1at"]),
                 ("sustain", ["e1srate", "e1stime", "e1rep", "proglvl"]),
                 ("level", ["e1ltrk", "e1lnote", "volume"])]
    else:
        rows += [("response", ["e%ddelay" % n, "e%dvel" % n, "e%dtrk" % n, "e%drep" % n]),
                 ("sustain", ["e%dsrate" % n, "e%dstime" % n, "e%dltrk" % n, "e%dlnote" % n])]
    return dict(key="LFO/ENV", tab="ENV %d" % n, title="Envelope %d%s" % (n, " (amp)" if n == 1 else ""), dir="Row",
                lay="env", n=n, groups=rows)


PAGES = [
    # Programs are picked with the MPC's PRESET menu or the bank / prog step buttons, not with Q-Links (a Q-Link
    # sweeping 128 programs loads one per click)
    dict(key="PROGRAM", tab="PROGRAM", title="Program", dir="Row", lay="program",
         groups=[("level", ["volume", "proglvl", "maxvoices", "univ"]),
                 ("voice", ["porta", "unidet", "drift", "startph"])]),
    dict(key="PROGRAM", tab="ARP", title="Arpeggiator", dir="Row", lay="arp",
         groups=[("clock", ["arpsync", "arpgate", "arpbpm"])]),
    dict(key="PROGRAM", tab="ROM", title="ROM import", dir="Row", lay="rom",
         groups=[("ROM", ["romfile", "volume"]), ("Import", ["import"])]),
    _osc_page(1), _osc_page(2), _osc_page(3),
    dict(key="OSC", tab="MIXER", title="Mixer", dir="Row", lay="mixer",
         groups=[("mixer", ["mix_o1", "mix_o2", "mix_o3", "mix_nz"]),
                 ("ring mod / noise", ["mix_r13", "mix_r23", "nhard", "proglvl"])]),
    _mod_page(1), _mod_page(2), _mod_page(3),
    dict(key="MOD", tab="MIX MOD", title="Noise and ring modulation", dir="Column", lay="matrix", n=0,
         groups=[("noise", ["ml1_nz", "ml2_nz", "me2_nz", "me3_nz"]),
                 ("ring 1*3", ["ml1_r13", "ml2_r13", "me2_r13", "me3_r13"]),
                 ("ring 2*3", ["ml1_r23", "ml2_r23", "me2_r23", "me3_r23"]),
                 ("noise hard", ["nhl1", "nhl2", "nhe2", "nhe3"])],
         wheel=["mwh_nz", "mwh_r13", "mwh_r23", "nhwh"], extra=None),
    dict(key="FILTER", tab="FILTER", title="Filter", dir="Column", lay="filter",
         groups=[("filter", ["ffreq", "fres", "fdrive", "fqnorm"]),
                 ("shape", ["ftrack", "fwidth", "fcurve", "proglvl"]),
                 ("freq", ["ffl1", "ffl2", "ffe2", "ffe3"]),
                 ("reso / width", ["frl1", "frl2", "fre2", "fre3"])]),
    dict(key="FILTER", tab="FLT MOD", title="Filter modulation", dir="Column", lay="fltmod",
         groups=[("freq", ["ffl1", "ffl2", "ffe2", "ffe3"]),
                 ("reso / width", ["frl1", "frl2", "fre2", "fre3"]),
                 ("freq", ["ffwh", "ffat", "ffwl2", "ffal2"]),
                 ("reso / width", ["frwh", "frat", "frwl2", "fral2"])]),
    dict(key="LFO/ENV", tab="LFOs", title="LFOs", dir="Column", lay="lfo",
         groups=[("LFO 1", ["l1spd", "l1delay", "l1off", "l1slew"]),
                 ("speed mod", ["l1se3", "l1swh", "l1sat"]),
                 ("LFO 2", ["l2spd", "l2delay", "l2off", "l2slew"]),
                 ("speed mod", ["l2se3", "l2swh", "l2sat"])]),
    _env_page(1), _env_page(2), _env_page(3),
    dict(key="FX", tab="DIST/EQ", title="Distortion, EQ, comb, pan", dir="Column", lay="disteq",
         groups=[("distortion", ["dist", "distwh", "distcurve", "distcomp"]),
                 ("EQ / pan", ["eqbass", "eqtreb", "pan", "fxdry"]),
                 ("comb filter", ["combfreq", "comboost", "combspd", "combdep"]),
                 ("comb mod", ["combspr", "combbwh", "combfwh", "distout"])]),
    dict(key="FX", tab="CHORUS", title="Chorus / flanger / phaser", dir="Column", lay="chorus",
         groups=[("chorus", ["chsend", "chspd", "chdep", "chfb"]),
                 ("shape", ["chdelay", "chwave", "chwidth", "chwh"]),
                 ("rotary / pan", ["chspd2", "chinert", "panspd", "pandep"])]),
    dict(key="FX", tab="DLY/REV", title="Delay and reverb", dir="Column", lay="dlyrev",
         groups=[("delay", ["dlsend", "dltime", "dlfb", "dldamp"]),
                 ("delay 2", ["dlwidth", "dlwh", "fxdry"]),
                 ("reverb", ["rvsend", "rvdecay", "rvdamp", "rvwh"])]),
    dict(key="FX", tab="STEREO", title="Stereo routing", dir="Column", lay="stereo",
         groups=[("pan", ["pan", "panspd", "pandep"]),
                 ("routing", ["fxmorph", "fxdry"]),
                 ("output", ["outbal", "outwidth"])]),
]

PROGRAM_QLINKS = ["ffreq", "fres", "fdrive", "ffe2", "e1a", "e1d", "e1s", "e1r", "e2a", "e2d", "e2s", "e2r",
                  "porta", "chsend", "dlsend", "rvsend"]


def check():
    ids = [p["id"] for p in PARAMS]
    assert len(ids) == len(set(ids)), "duplicate ids"
    keys = []
    for pg in PAGES:
        if pg["key"] not in keys:
            keys.append(pg["key"])
        assert len(pg["groups"]) <= 4, pg["tab"]
        seen = set()
        for _, g in pg["groups"]:
            assert 1 <= len(g) <= 4, (pg["tab"], g)
            for pid in g:
                assert pid in IDX, pid
                assert pid not in seen, (pg["tab"], pid)
                seen.add(pid)
        for pid in list(pg.get("wheel", [])) + list((pg.get("extra") or (None, []))[1]):
            assert pid in IDX, pid
    # six keys fit the MPC's function-key bar without paging; at most 8 sub-tabs per key, 32 tabs in all
    assert len(keys) <= 6 and len(PAGES) <= 32, (keys, len(PAGES))
    for k in keys:
        assert sum(1 for pg in PAGES if pg["key"] == k) <= 8, k
    for pid in PROGRAM_QLINKS:
        assert pid in IDX, pid
    assert len(PARAMS[IDX["uiopen"]]["choices"]) == len(MENUS) + 1 and len(set(MENUS)) == len(MENUS)
    for pid in MENUS:
        assert PARAMS[IDX[pid]]["kind"] == "choice", pid
    return len(PARAMS)


if __name__ == "__main__":
    print(check(), "parameters,", len(PAGES), "pages")


# ---------------------------------------------------------------------------------------------------------------
# The Supernova II's MIDI CC map: CC number -> program record offset, from the firmware's own table (OS 2.0,
# ROM 0x6525C). Offsets >= 254 are the effects block (the firmware's 10000+k). CC 100 packs reverb type and early
# reflections (handled in code). Used so that a controller or an MPC MIDI track sending Supernova CCs plays the plugin.
# ---------------------------------------------------------------------------------------------------------------
CC_TO_REC = {4: 148, 5: 231, 7: 236, 11: 25, 12: 93, 13: 35, 14: 69, 15: 103, 16: 163, 17: 160, 18: 173, 19: 170,
             20: 29, 21: 31, 22: 41, 23: 59, 24: 201, 25: 63, 26: 65, 27: 75, 28: 124, 29: 130, 30: 154, 31: 142,
             33: 136, 34: 220, 35: 217, 36: 126, 37: 132, 38: 138, 39: 156, 40: 97, 41: 99, 42: 109, 43: 43, 44: 77,
             45: 111, 46: 45, 47: 79, 48: 113, 49: 47, 50: 81, 51: 115, 52: 49, 53: 83, 54: 117, 55: 51, 56: 85,
             57: 119, 59: 215, 60: 216, 61: 37, 62: 71, 63: 105, 66: 30, 67: 64, 68: 98, 69: 46, 70: 80, 71: 114,
             72: 224, 73: 226, 74: 187, 75: 182, 76: 183, 77: 184, 78: 185, 79: 186, 80: 164, 81: 174, 82: 162,
             83: 172, 85: 225, 86: 227, 104: 210, 105: 211, 106: 221, 107: 214, 108: 194, 109: 195, 110: 196,
             111: 197, 112: 198, 113: 193, 114: 188, 115: 189, 116: 190, 117: 191, 118: 192,
             # effects block (10000 + k -> 254 + k)
             8: 285, 10: 261, 58: 255, 84: 266, 87: 272, 88: 273, 89: 274, 90: 254, 91: 265, 92: 276, 93: 270,
             94: 271, 95: 267, 96: 268, 101: 278, 102: 279, 103: 280, 119: 277}


def cc_params():
    """CC -> parameter index (-1 = none)."""
    by_off = {}
    for i, p in enumerate(PARAMS):
        if p["src"] and p["src"][0] == "R" and not p["fn"]:
            by_off[p["src"][1]] = i
    out = [-1] * 128
    for cc, off in CC_TO_REC.items():
        if off in by_off:
            out[cc] = by_off[off]
    return out

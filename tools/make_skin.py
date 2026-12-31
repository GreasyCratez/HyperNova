#!/usr/bin/env python3
"""HyperNova skin: writes Plugin Skins (TUI.json, Q-Links.json, PNGs) from tools/spec.py, plus previews.

Look: the Supernova II front panel, from photos of the rack and the keyboard. Cobalt-blue metal, darker inset blocks
with a coloured title (red oscillators, cyan filter, green LFOs / envelopes, pink effects and arpeggiator), black
tapered knobs with a white line inside a ring of dots in the section colour, dark oval keys that glow red when lit,
lower-case lettering, the keyboard's envelope sliders and its black lower deck with the blue display.

Every page is one section of that panel:
  * knobs on the Q-Links sit in line, four to a group, as a column or a row (spec.PAGES); the MPC frames the group
    whose knobs are live.
  * buttons and menus sit beside the knobs they belong to, each with its own touch area (checked: no two touch areas
    overlap, and no Q-Link frame cuts through a control). They are parameters too: automatable and MIDI-mappable.
  * a menu box opens a pick-list drawn by this skin over the page (see "Pick-lists" below), not the MPC's own menu
    overlay, which shows empty rows for a third-party plugin.

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>]
"""
import argparse
import json
import math
import os
import random
import re
import shutil
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
import spec  # noqa: E402
from gen_ui import (Obj, obj, dump_json, entry, component_definition, action, knob_filmstrip_data,  # noqa: E402
                    button_data, knob_overlay_data, overlay_component)

FONT_SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")
FONT_MED = os.path.join(HERE, "fonts", "BarlowSemiCondensed-Medium.ttf")
FONT_NAME = "Titillium Web"
P = spec.IDX
W, HT, SS = 1280, 628, 4

# palette (from photos of the Supernova II rack and keyboard)
PANEL_TOP, PANEL_BOT = (56, 100, 176), (36, 70, 140)
INSET, DECK = (28, 50, 112), (12, 14, 22)
EDGE = (8, 14, 34)
RED, CYAN, GREEN, PINK, SKY = (255, 100, 84), (88, 202, 255), (80, 230, 156), (255, 98, 196), (150, 214, 255)
WHITE, DIM = (255, 255, 255), (170, 192, 236)
VALUE = (186, 228, 255)
LCD_BG, LCD_TEXT = (14, 28, 74), (176, 220, 255)
SECTION = {"PROGRAM": SKY, "OSC": RED, "MOD": RED, "FILTER": CYAN, "LFO/ENV": GREEN, "FX": PINK}
TAB_COLOUR = {"ARP": PINK}

# geometry
K, KM = 64, 56                    # knob: with a label / in a matrix
CW = 116                          # knob cell width (touch area)
CELL_H, CELL_HM = K + 47, KM + 28
# Live text is drawn by the MPC: a font "height" there is the whole line, so digits come out about 0.6 of it.
# Sizes below were checked on a Key 61 (screen grabs), not only in the previews.
VAL_FONT, MENU_FONT, VAL_BOX = 24.0, 23.0, 24
SW, SH, SFR = 60, 280, 58         # envelope slider frame and frame count (58 x 280 px stays under 16384)
SLW = 88
OV = {False: (96, 72, 84, 44), True: (76, 62, 66, 36)}     # oval key image w, h and the key itself (large, small)
ROWS4 = [106, 240, 374, 508]      # knob rows of a four-knob column
COLX = [367, 626, 885, 1144]      # the four columns right of a 224 px side block
MENU_H = 38


def H(pid):
    return "Parameter %d" % P[pid]


def font(path, size):
    return ImageFont.truetype(path, size)


def rgba(c, a=255):
    return tuple(c) + (a,)


def argb(c, a=255):
    return "%02x%02x%02x%02x" % (a, c[0], c[1], c[2])


def mix(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


# ------------------------------------------------------------------------------------------------------------------
# lettering: the panel's rounded bold face, made from Barlow with a round same-colour stroke (drawn 4x, scaled down)
# ------------------------------------------------------------------------------------------------------------------
_TEXT = {}


def soft_text(s, size, fill, stroke=0.5, stretch=1.08):
    key = (s, size, tuple(fill), stroke, stretch)
    if key not in _TEXT:
        f = font(FONT_SEMI, size * SS)
        sw = int(round(stroke * SS))
        l, t, r, b = f.getbbox(s, stroke_width=sw)
        asc, desc = f.getmetrics()
        w, h = r - l + 2 * SS, asc + desc + 2 * sw + 2 * SS
        m = Image.new("L", (w, h), 0)
        ImageDraw.Draw(m).text((SS - l, SS + sw), s, font=f, fill=255, stroke_width=sw, stroke_fill=255)
        m = m.resize((max(1, int(round(w * stretch / SS))), max(1, h // SS)), Image.LANCZOS)
        g = Image.new("RGBA", m.size, tuple(fill) + (0,))
        g.putalpha(m)
        _TEXT[key] = g
    return _TEXT[key]


def put(im, g, xy, anchor="mm"):
    x, y = xy
    w, h = g.size
    x -= {"l": 0, "m": w / 2.0, "r": w}[anchor[0]]
    y -= {"t": 0, "m": h / 2.0, "b": h}[anchor[1]]
    im.alpha_composite(g, (int(round(x)), int(round(y))))


def label(im, xy, s, size=16, fill=WHITE, anchor="mm", stroke=0.45):
    """One or two lines (split at ' / ' markers written as '|')."""
    lines = s.split("|")
    for i, ln in enumerate(lines):
        put(im, soft_text(ln, size, fill, stroke), (xy[0], xy[1] + i * (size + 1)), anchor)


def plain(d, xy, s, size, fill, anchor="lm"):
    d.text(xy, s, font=font(FONT_MED, size), fill=fill, anchor=anchor)


# ------------------------------------------------------------------------------------------------------------------
# short labels, lower case like the panel
# ------------------------------------------------------------------------------------------------------------------
LABELS = {"volume": "volume", "proglvl": "prog level", "maxvoices": "polyphony", "univ": "uni voices",
          "porta": "portamento", "unidet": "uni detune", "drift": "vco drift", "startph": "start phase",
          "romfile": "rom file", "arpsync": "rate", "arpgate": "gate time", "arpbpm": "tempo",
          "mix_o1": "osc 1", "mix_o2": "osc 2", "mix_o3": "osc 3", "mix_nz": "noise", "mix_r13": "ring 1*3",
          "mix_r23": "ring 2*3", "nhard": "noise hardness",
          "ffreq": "frequency", "fres": "resonance", "fdrive": "overdrive", "fqnorm": "Q norm", "ftrack": "tracking",
          "fwidth": "width", "fcurve": "od curve",
          "dist": "level", "distwh": "wheel", "distcurve": "curve", "distcomp": "gain comp", "distout": "dist output",
          "eqbass": "bass", "eqtreb": "treble", "pan": "pan", "fxdry": "dry level", "combfreq": "frequency",
          "comboost": "boost", "combspd": "speed", "combdep": "depth", "combspr": "spread", "combbwh": "boost wheel",
          "combfwh": "freq wheel", "chsend": "level", "chspd": "speed", "chdep": "depth", "chfb": "feedback",
          "chdelay": "delay", "chwave": "lfo wave", "chwidth": "width", "chwh": "wheel", "chspd2": "speed 2",
          "chinert": "inertia", "panspd": "pan speed", "pandep": "pan depth", "dlsend": "level", "dltime": "time",
          "dlfb": "feedback", "dldamp": "hf damp", "dlwidth": "width", "dlwh": "wheel", "rvsend": "level",
          "rvdecay": "decay", "rvdamp": "hf damp", "rvwh": "wheel"}
BY_STEM = [(r"^oct\d$", "octave"), (r"^semi\d$", "semitone"), (r"^cent\d$", "cents"), (r"^ptrk\d$", "pitch track"),
           (r"^mix_o\d$", "level"), (r"^wid\d$", "width"), (r"^hard\d$", "hardness"), (r"^sync\d$", "sync"),
           (r"^skf\d$", "key follow"), (r"^skew\d$", "skew"), (r"^fmt\d$", "formant"), (r"^bend\d$", "bend range"),
           (r"^whl1\d$", "wheel > lfo 1"), (r"^atl1\d$", "AT > lfo 1"),
           (r"^l\dspd$", "speed"), (r"^l\ddelay$", "delay"), (r"^l\doff$", "offset"), (r"^l\dslew$", "slew"),
           (r"^l\dse3$", "env 3"), (r"^l\dswh$", "wheel"), (r"^l\dsat$", "aftertouch"),
           (r"^e\da$", "attack"), (r"^e\dd$", "decay"), (r"^e\ds$", "sustain"), (r"^e\dr$", "release"),
           (r"^e\dvel$", "velocity"), (r"^e\dtrk$", "key track"), (r"^e\dwh$", "wheel"), (r"^e\dat$", "aftertouch"),
           (r"^e\dsrate$", "sustain rate"), (r"^e\dstime$", "sustain time"), (r"^e\drep$", "AD repeat"),
           (r"^e\dltrk$", "level track"), (r"^e\dlnote$", "level note"), (r"^e\ddelay$", "delay")]


def lab(pid, page=None):
    if page == "osc" or pid not in LABELS:
        for pat, t in BY_STEM:
            if re.match(pat, pid):
                return t
    return LABELS.get(pid, spec.PARAMS[P[pid]]["name"].lower())


def bipolar(pid):
    return spec.PARAMS[P[pid]]["disp"] == "b"


# ------------------------------------------------------------------------------------------------------------------
# layout: what sits where on a page
# ------------------------------------------------------------------------------------------------------------------
class Lay:
    def __init__(self, pg):
        self.pg = pg
        self.colour = TAB_COLOUR.get(pg["tab"], SECTION[pg["key"]])
        self.w = []          # controls (touchable or live text)
        self.d = []          # painted decoration, in order
        self.q = {pid: g for g, (_, ids) in enumerate(pg["groups"]) for pid in ids}

    # decoration ------------------------------------------------------------------------------------------------
    def panel(self, x0, y0, x1, y1, title=None, fill=None, size=21):
        """A section of the panel: the blue metal inside a black line, like the panel's printed frames."""
        self.d.append(("panel", x0, y0, x1, y1, fill))
        if title:
            self.d.append(("title", x0 + 16, y0 + 19, title, size, self.colour))

    def block(self, x0, y0, x1, y1, title=None, size=21):
        """A darker block set into a section: key clusters and the modulation areas."""
        self.panel(x0, y0, x1, y1, title, INSET, size)

    def text(self, x, y, s, size=16, fill=WHITE, anchor="mm", stroke=0.45):
        self.d.append(("text", x, y, s, size, fill, anchor, stroke))

    def head(self, x, y, s, anchor="mm"):
        self.d.append(("title", x, y, s, 17, self.colour, anchor))

    def note(self, x, y, lines, size=17, fill=DIM):
        self.d.append(("note", x, y, lines, size, fill))

    def line(self, x0, y0, x1, y1):
        self.d.append(("line", x0, y0, x1, y1))

    def art(self, kind, *a):
        self.d.append((kind,) + a)

    # controls --------------------------------------------------------------------------------------------------
    def knob(self, pid, cx, cy, text=None, matrix=False, value=True):
        self.w.append(dict(kind="knob", param=pid, cx=cx, cy=cy, size=KM if matrix else K, matrix=matrix, value=value,
                           label=None if matrix else (text or lab(pid, self.pg["lay"])), qlink=pid in self.q))

    def column(self, ids, cx, rows=ROWS4, labels=None):
        for r, pid in enumerate(ids):
            self.knob(pid, cx, rows[r], labels[r] if labels else None)

    def slider(self, pid, cx, y):
        self.w.append(dict(kind="slider", param=pid, cx=cx, y=y, label=lab(pid), qlink=pid in self.q))

    def oval(self, pid, cx, y, text, idx=None, small=False):
        p = spec.PARAMS[P[pid]]
        self.w.append(dict(kind="oval", param=pid, cx=cx, y=y, label=text, small=small,
                           idx=1 if idx is None else idx, n=1 if idx is None else len(p["choices"])))

    def menu(self, pid, cx, y, w, text):
        self.w.append(dict(kind="menu", param=pid, cx=cx, y=y, w=w, h=MENU_H, label=text))

    def lcd(self, pid, x, y, w, h, size):
        self.w.append(dict(kind="lcd", param=pid, x=x, y=y, w=w, h=h, size=size))

    def status(self, pid, x, y, w, h, size=24):
        self.w.append(dict(kind="status", param=pid, x=x, y=y, w=w, h=h, size=size))

    def push(self, pid, x, y, w, h, text):
        self.w.append(dict(kind="push", param=pid, x=x, y=y, w=w, h=h, text=text, qlink=pid in self.q,
                           cx=x + w // 2, cy=y + h // 2))


def bounds(wd):
    """Touch / draw area of a control as (x, y, w, h)."""
    k = wd["kind"]
    if k == "knob":
        return wd["cx"] - CW // 2, wd["cy"] - wd["size"] // 2, CW, CELL_HM if wd["matrix"] else CELL_H
    if k == "slider":
        return wd["cx"] - SLW // 2, wd["y"], SLW, SH + 48
    if k == "oval":
        iw, ih = OV[wd["small"]][:2]
        return wd["cx"] - iw // 2, wd["y"], iw, ih
    if k == "menu":
        return wd["cx"] - wd["w"] // 2, wd["y"], wd["w"], wd["h"]
    return wd["x"], wd["y"], wd["w"], wd["h"]


def side_block(L, title):
    L.block(10, 8, 234, 620, title)


def knob_panels(L, spans, heads=None, dark=()):
    """Sections for the four knob columns: spans = [(first col, last col, title)]; 'dark' spans are modulation
    blocks; heads = {column: text} under the title."""
    edges = [242, 501, 760, 1019, 1270]
    for i, (a, b, title) in enumerate(spans):
        (L.block if i in dark else L.panel)(edges[a], 8, edges[b + 1] - 8 if b < 3 else 1270, 620, title)
    for c, (name, ids) in enumerate(L.pg["groups"]):
        if heads and c in heads:
            L.head(COLX[c], 50, heads[c])
        L.column(ids, COLX[c])


def wave_glyph(kind):
    pts = {"square": [(0, 20), (0, 2), (22, 2), (22, 20), (44, 20), (44, 2), (58, 2)],
           "saw": [(0, 20), (26, 2), (26, 20), (52, 2), (52, 20), (58, 16)],
           "double saw": [(0, 20), (13, 2), (13, 20), (26, 8), (26, 20), (39, 2), (39, 20), (52, 8), (52, 20), (58, 17)],
           "tri": [(0, 20), (14, 2), (29, 20), (44, 2), (58, 20)],
           "s/h": [(0, 14), (10, 14), (10, 4), (22, 4), (22, 18), (34, 18), (34, 9), (46, 9), (46, 2), (58, 2)],
           "input": [(0, 11), (6, 6), (10, 16), (15, 3), (20, 19), (25, 8), (30, 13), (35, 2), (40, 20), (46, 7),
                     (52, 14), (58, 10)]}
    return pts[kind]


def lay_osc(L):
    n = L.pg["n"]
    side_block(L, "waveform")
    for i, (t, idx, gl) in enumerate((("square", 0, "square"), ("saw", 1, "saw"), ("double saw", 4, "double saw"),
                                      ("input 1", 2, "input"), ("input 2", 3, "input"))):
        y = 52 + i * 112
        L.oval("w%d" % n, 70, y, t, idx=idx)
        L.art("glyph", 140, y + 13, wave_glyph(gl))
    knob_panels(L, [(c, c, name) for c, (name, _) in enumerate(L.pg["groups"])])


def lay_matrix(L):
    pg = L.pg
    MX, MIXX, MY, WY = [262, 452, 642, 832], 1076, [128, 228, 328, 428], 550
    rows = ["lfo 1", "lfo 2", "env 2", "env 3"]
    L.panel(10, 8, 1270, 620, "modulation")
    L.head(MX[0] - 88, 27, "destination", "lm")
    L.head(30, 66, "source", "lm")
    L.block(MX[0] - 96, 44, MX[3] + 96, 494)                   # the block on the Q-Links
    L.block(MX[0] - 96, 502, MX[3] + 96, 612)                  # wheel row
    for c, (name, ids) in enumerate(pg["groups"]):
        L.text(MX[c], 66, name, 18)
        for r, pid in enumerate(ids):
            L.knob(pid, MX[c], MY[r], matrix=True)
        L.knob(pg["wheel"][c], MX[c], WY, matrix=True)
    for r, t in enumerate(rows + ["wheel"]):
        y = (MY + [WY])[r]
        L.text(34, y, t, 18, WHITE, "lm")
        L.line(104, y, MX[0] - 104, y)
    L.block(MIXX - 96, 44, MIXX + 96, 612)
    if pg["extra"]:
        name, ids = pg["extra"]
        L.text(MIXX, 66, name, 18)
        for r, pid in enumerate(ids):
            L.knob(pid, MIXX, (MY + [WY])[r], matrix=True)
    else:
        L.note(MIXX - 78, 78, ["Mix modulation of", "oscillators 1 - 3:", "the mix column on", "MOD 1 - MOD 3."], 17, WHITE)


def lay_mixer(L):
    g = L.pg["groups"]
    RX = [150, 440, 730, 1020]
    L.panel(10, 8, 1270, 310, g[0][0])
    L.panel(10, 318, 1270, 620, g[1][0])
    for r, cy in enumerate((122, 432)):
        for c, pid in enumerate(g[r][1]):
            L.knob(pid, RX[c], cy)
    # like the panel: an fm key under each of 1*3, 2*3 and noise
    L.oval("fmnz", RX[3], 122 + 90, "fm")
    L.oval("fm13", RX[0], 432 + 90, "fm")
    L.oval("fm23", RX[1], 432 + 90, "fm")
    L.oval("oscbypass", RX[3], 432 + 90, "filter bypass")
    L.note(RX[1] + 76, 432 + 104, ["fm lit: the knob above is how much osc 1 (or osc 2)", "frequency-modulates osc 3, instead of ring mod"], 15)
    L.note(RX[3] + 76, 122 + 104, ["fm lit: noise frequency-", "modulates osc 3"], 15)


def lay_filter(L):
    side_block(L, "filter type")
    L.head(66, 56, "slope")
    L.head(178, 56, "type")
    for i, t in enumerate(("12dB", "18dB", "24dB")):
        L.oval("fslope", 66, 70 + i * 96, t, idx=i)
    for i, t in enumerate(("low", "band", "high")):
        L.oval("ftype", 178, 70 + i * 96, t, idx=i)
    L.menu("ftype", 122, 420, 196, "special")
    L.note(26, 486, ["special: the nine dual and", "resonant types (tap the box)"], 15)
    knob_panels(L, [(0, 1, "filter"), (2, 3, "modulation")], heads={2: "freq", 3: "reso / width"}, dark=(1,))
    for wd in L.w:
        if wd["kind"] == "knob" and L.q.get(wd["param"], 0) >= 2:
            wd["label"] = ["lfo 1", "lfo 2", "env 2", "env 3"][ROWS4.index(wd["cy"])]


def lay_fltmod(L):
    L.panel(10, 8, 234, 620, "filter mod")
    L.note(26, 60, ["Every modulation of", "the filter on one page.", "", "left: LFOs and", "envelopes 2 and 3", "",
                    "right: mod wheel and", "aftertouch, direct or", "through LFO 2"], 16)
    knob_panels(L, [(0, 1, "lfo / envelope"), (2, 3, "wheel / aftertouch")],
                heads={0: "freq", 1: "reso / width", 2: "freq", 3: "reso / width"}, dark=(0, 1))
    names = (["lfo 1", "lfo 2", "env 2", "env 3"], ["wheel", "aftertouch", "wheel > lfo 2", "AT > lfo 2"])
    for wd in L.w:
        if wd["kind"] == "knob":
            wd["label"] = names[L.q[wd["param"]] // 2][ROWS4.index(wd["cy"])]


def lay_lfo(L):
    g = L.pg["groups"]
    for h, n in enumerate((1, 2)):
        x0 = 10 + h * 634
        L.panel(x0, 8, x0 + 626, 620, "LFO %d" % n)
        L.block(x0 + 10, 40, x0 + 246, 500)
        bx = [x0 + 72, x0 + 184]
        L.head(x0 + 24, 58, "wave", "lm")
        for i, t in enumerate(("square", "saw", "tri", "s/h")):
            L.oval("l%dwave" % n, bx[i % 2], 68 + (i // 2) * 76, t, idx=i)
        L.head(x0 + 24, 232, "range", "lm")
        for i, t in enumerate(("slow", "normal", "fast")):
            L.oval("l%drange" % n, x0 + 50 + i * 78, 242, t, idx=i, small=True)
        L.head(x0 + 24, 318, "trigger", "lm")
        L.oval("l%dtrig" % n, bx[0], 328, "key sync")
        L.oval("l%ddtrig" % n, bx[1], 328, "delay once")
        L.head(x0 + 24, 418, "clock sync", "lm")
        L.menu("l%dsync" % n, bx[0], 448, 108, "speed")
        L.menu("l%ddsync" % n, bx[1], 448, 108, "delay")
        ca, cb = x0 + 344, x0 + 522
        L.column(g[2 * h][1], ca)
        L.head(cb, 50, g[2 * h + 1][0])
        L.column(g[2 * h + 1][1], cb)
        L.menu("l%ddmode" % n, cb, ROWS4[3] - 8, 124, "delay mode")     # in the speed-mod column's fourth place


def lay_env(L):
    n = L.pg["n"]
    g = L.pg["groups"]
    L.panel(10, 8, 508, 620, "envelope %d%s" % (n, " (amp)" if n == 1 else ""))
    L.block(112, 42, 494, 404)
    SX = [164, 256, 348, 440]
    for i, pid in enumerate(g[0][1]):
        L.slider(pid, SX[i], 62)
    L.oval("e%dmulti" % n, 62, 150, "multi|trigger")
    L.art("adsr", 150, 430, 320, 166)
    RX = [640, 810, 980, 1150]
    tops = [8, 214, 420]
    for r in range(3):
        if r + 1 < len(g):
            L.panel(516, tops[r], 1270, tops[r] + 200, g[r + 1][0])
            for c, pid in enumerate(g[r + 1][1]):
                L.knob(pid, RX[c], tops[r] + 82)
        else:
            L.block(516, tops[r], 1270, tops[r] + 200, "routing")
            L.note(536, tops[r] + 62, ["Envelope %d is a modulation source: set how far it moves pitch, width," % n,
                                       "sync, hardness and mix on MOD 1 - 3, and the filter on FILTER.",
                                       "Envelope 1 is the amplifier envelope."], 17, WHITE)


def lay_arp(L):
    g = L.pg["groups"]
    L.panel(10, 8, 1270, 318, "Arpeggiator", fill=DECK, size=24)
    for i, (pid, t) in enumerate((("arpon", "on"), ("latch", "latch"), ("arpkey", "key sync"))):
        L.oval(pid, 96 + i * 118, 82, t)
    L.line(416, 56, 416, 292)
    L.head(446, 62, "direction", "lm")
    for i, t in enumerate(("up", "up fill", "down", "down fill", "played", "played fill")):
        L.oval("arporder", 494 + i * 136, 82, t, idx=i)
    L.head(446, 178, "octaves", "lm")
    for i, t in enumerate(("1 oct", "2 oct", "3 oct", "4 oct")):
        L.oval("arpoct", 494 + i * 136, 198, t, idx=i)
    L.panel(10, 326, 640, 620, g[0][0])
    for c, pid in enumerate(g[0][1]):
        L.knob(pid, 120 + c * 205, 438)
    L.panel(648, 326, 1270, 620, "pattern")
    for i, (pid, t) in enumerate((("arpbank", "pattern bank"), ("arpvel", "velocity"), ("arpquant", "quantise"),
                                  ("arpltype", "latch type"))):
        L.menu(pid, 808 + (i % 2) * 304, 396 + (i // 2) * 104, 250, t)


def deck(L, title):
    L.panel(10, 8, 1270, 214, None, fill=DECK)
    L.art("logo", 34, 30)
    L.text(1250, 30, title, 22, L.colour, "rm", 0.7)


def lay_program(L):
    g = L.pg["groups"]
    deck(L, "Program")
    L.lcd("prog", 30, 62, 660, 132, 58)
    for i, (word, dn, up) in enumerate((("bank", "bankdn", "bankup"), ("prog", "progdn", "progup"))):
        cx = 830 + i * 290
        L.text(cx, 78, word, 19)
        L.oval(dn, cx - 58, 96, "<dn>")
        L.oval(up, cx + 58, 96, "<up>")
    L.note(720, 188, ["or pick any program from the MPC's PRESET menu above"], 15)
    RX = [110, 290, 470, 650]
    for r, top in enumerate((222, 424)):
        L.panel(10, top, 760, top + 196, g[r][0])
        for c, pid in enumerate(g[r][1]):
            L.knob(pid, RX[c], top + 80)
    L.panel(768, 222, 1270, 620, "voice control")
    L.block(778, 258, 1260, 366)
    for i, (pid, t) in enumerate((("poly", "poly"), ("unison", "unison"), ("oneshot", "drum|one-shot"))):
        L.oval(pid, 870 + i * 150, 268, t)
    for i, (pid, t) in enumerate((("glide", "glide type"), ("portype", "portamento type"), ("pormode", "portamento curve"),
                                  ("polymode", "poly mode"), ("oscmode", "osc mode"))):
        L.menu(pid, 893 + (i % 2) * 252, 396 + (i // 2) * 76, 220, t)


def lay_rom(L):
    g = L.pg["groups"]
    deck(L, "ROM import")
    L.lcd("prog", 30, 62, 520, 132, 46)
    L.push("import", 580, 62, 250, 62, "import rom")
    L.text(850, 92, "status", 16, WHITE, "lm")
    L.status("romstat", 580, 136, 670, 58)
    L.panel(10, 222, 1270, 418, g[0][0])
    L.knob("romfile", 110, 312, value=False)
    L.knob("volume", 290, 312)
    L.text(410, 262, "selected file (turn rom file)", 16, WHITE, "lm")
    L.status("romfile", 400, 280, 850, 60, 24)
    L.block(10, 426, 1270, 620, "how to")
    L.note(34, 470, ["1. Copy your Supernova II EPROM pack (.zip, or the 1 MB .BIN images) onto the MPC: the drive's ROMs folder,",
                     "    the drive root, or ROM/ inside this plugin's folder.    2. Turn rom file to it and press import rom.",
                     "3. Banks A-D get the OS 2.0 factory set, E-H the older OS 1.x set, Drums the 200 drum voices.",
                     "4. Every program is also written as an MPC preset: open the preset browser (folder icon at the top) for",
                     "    the folders Bank A ... Bank H and Drums. Your ROMs stay on your MPC."], 17, WHITE)


def lay_disteq(L):
    side_block(L, "effects")
    L.oval("fxbypass", 122, 60, "bypass")
    L.menu("fxcfg", 122, 190, 196, "config (routing)")
    L.menu("combsync", 122, 286, 196, "comb clock sync")
    L.note(26, 350, ["config: the order of delay (D),", "reverb (R) and chorus (C);", "+ is parallel, > is in series"], 15)
    knob_panels(L, [(c, c, name) for c, (name, _) in enumerate(L.pg["groups"])])


def lay_chorus(L):
    side_block(L, "type")
    for i, t in enumerate(("phaser", "chorus|flanger", "quad chorus", "ensemble", "rotary")):
        L.oval("chtype", 122, 52 + i * 112, t, idx=i)
    knob_panels(L, [(c, c, name) for c, (name, _) in enumerate(L.pg["groups"])])
    L.block(1019, 8, 1270, 620, "pan / clock")
    L.head(COLX[3], 52, "pan type")
    for i, t in enumerate(("autopan", "tremolo", "L - R", "R - L")):
        L.oval("pantype", COLX[3] - 56 + (i % 2) * 112, 68 + (i // 2) * 84, t, idx=i)
    L.menu("chsync", COLX[3], 290, 200, "chorus clock sync")
    L.menu("chwmode", COLX[3], 386, 200, "wheel mode")


def lay_dlyrev(L):
    side_block(L, "effects")
    L.oval("fxbypass", 122, 60, "bypass")
    L.menu("fxcfg", 122, 190, 196, "config (routing)")
    L.note(26, 256, ["config: the order of delay (D),", "reverb (R) and chorus (C);", "+ is parallel, > is in series"], 15)
    knob_panels(L, [(c, c, name) for c, (name, _) in enumerate(L.pg["groups"])])
    L.menu("dlsync", COLX[1], ROWS4[3] - 26, 200, "clock sync")
    L.menu("dlratio", COLX[1], ROWS4[3] + 50, 200, "left : right ratio")
    L.block(1019, 8, 1270, 620, "reverb type")
    L.menu("rvtype", COLX[3], 86, 210, "type")
    L.menu("rver", COLX[3], 182, 210, "early reflections")


def lay_stereo(L):
    side_block(L, "pan mode")
    for i, t in enumerate(("autopan", "tremolo", "L - R", "R - L")):
        L.oval("pantype", 122, 54 + i * 108, t, idx=i)
    knob_panels(L, [(c, c, name) for c, (name, _) in enumerate(L.pg["groups"])])
    L.menu("pansync", COLX[0], ROWS4[3], 200, "pan sync")
    L.menu("fxcfg", COLX[1], ROWS4[2], 200, "config (routing)")
    L.block(1019, 8, 1270, 620, "FX")
    L.oval("panfx", COLX[3], 54, "pan effects")
    L.oval("fxbypass", COLX[3], 162, "bypass")


LAYOUTS = {"osc": lay_osc, "matrix": lay_matrix, "mixer": lay_mixer, "filter": lay_filter, "fltmod": lay_fltmod,
           "lfo": lay_lfo, "env": lay_env, "arp": lay_arp, "program": lay_program, "rom": lay_rom,
           "disteq": lay_disteq, "chorus": lay_chorus, "dlyrev": lay_dlyrev, "stereo": lay_stereo}


def page_layout(pg):
    """Lay a page out; return (Lay, Q-Link rectangles). Checks the layout rules."""
    L = Lay(pg)
    LAYOUTS[pg["lay"]](L)
    touch = [wd for wd in L.w if wd["kind"] in ("knob", "slider", "oval", "menu", "push")]
    rects = []
    for g, (gname, ids) in enumerate(pg["groups"]):
        cells = []
        for pid in ids:
            hit = [wd for wd in touch if wd["param"] == pid and wd.get("qlink")]
            assert len(hit) == 1, "%s: %s is not placed exactly once as a Q-Link control" % (pg["tab"], pid)
            cells.append(hit[0])
        axis = "cx" if pg["dir"] == "Column" else ("y" if cells[0]["kind"] == "slider" else "cy")
        assert len({c[axis] for c in cells}) == 1, "%s: group %s is not in line" % (pg["tab"], gname)
        order = [bounds(c)[1 if pg["dir"] == "Column" else 0] for c in cells]
        assert order == sorted(order), "%s: group %s is out of order" % (pg["tab"], gname)
        bs = [bounds(c) for c in cells]
        x0, y0 = min(b[0] for b in bs) - 5, min(b[1] for b in bs) - 12
        x1, y1 = max(b[0] + b[2] for b in bs) + 5, max(b[1] + b[3] for b in bs) + 5
        rects.append((x0, y0, x1 - x0, y1 - y0))
        for wd in touch:                                    # a frame must not cut through somebody else's control
            if wd in cells:
                continue
            bx, by, bw, bh = bounds(wd)
            assert bx >= x1 or bx + bw <= x0 or by >= y1 or by + bh <= y0, \
                "%s: the %s frame cuts %s %s" % (pg["tab"], gname, wd["kind"], wd["param"])
    for i, a in enumerate(touch):                           # room to hit each control without hitting its neighbour
        ax, ay, aw, ah = bounds(a)
        assert ax >= 0 and ay >= 0 and ax + aw <= W and ay + ah <= HT, "%s: %s %s is off the page" % (pg["tab"], a["kind"], a["param"])
        for b in touch[i + 1:]:
            bx, by, bw, bh = bounds(b)
            assert ax >= bx + bw or bx >= ax + aw or ay >= by + bh or by >= ay + ah, \
                "%s: %s %s overlaps %s %s" % (pg["tab"], a["kind"], a["param"], b["kind"], b["param"])
    return L, ["%d %d %d %d" % r for r in rects]


# ------------------------------------------------------------------------------------------------------------------
# images
# ------------------------------------------------------------------------------------------------------------------
def knob_strip(size, frames=128):
    """Black tapered knob seen from above: skirt, side wall, glossy cap, white line from the cap to the skirt."""
    big = size * SS
    c, cy, R = big / 2.0, big * 0.47, big * 0.455
    base = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    sh = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    ImageDraw.Draw(sh).ellipse([c - R + big * 0.05, cy - R + big * 0.085, c + R + big * 0.05, cy + R + big * 0.085], fill=(2, 6, 20, 175))
    base = Image.alpha_composite(base, sh.filter(ImageFilter.GaussianBlur(big * 0.03)))
    d = ImageDraw.Draw(base)
    for i in range(40):                                      # skirt
        t = i / 39.0
        r = R * (1 - 0.16 * t)
        d.ellipse([c - r, cy - r, c + r, cy + r], fill=rgba(mix((58, 60, 70), (20, 21, 26), t)))
    d.ellipse([c - R, cy - R, c + R, cy + R], outline=(6, 6, 9, 255), width=SS)
    rb = R * 0.80
    for i in range(30):                                      # side wall
        t = i / 29.0
        r = rb * (1 - 0.13 * t)
        d.ellipse([c - r, cy - r, c + r, cy + r], fill=rgba(mix((13, 14, 18), (42, 44, 52), t)))
    rc = rb * 0.84
    cap = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    cd = ImageDraw.Draw(cap)
    for i in range(32):
        t = i / 31.0
        r = rc * (1.0 - 0.55 * t)
        ox, oy = -rc * 0.22 * t, -rc * 0.30 * t
        cd.ellipse([c + ox - r, cy + oy - r, c + ox + r, cy + oy + r], fill=rgba(mix((34, 36, 43), (98, 102, 116), t ** 1.6)))
    mask = Image.new("L", (big, big), 0)
    ImageDraw.Draw(mask).ellipse([c - rc, cy - rc, c + rc, cy + rc], fill=255)
    base.paste(cap, (0, 0), mask)
    ImageDraw.Draw(base).ellipse([c - rc, cy - rc, c + rc, cy + rc], outline=(10, 10, 14, 255), width=max(1, SS // 2))
    strip = Image.new("RGBA", (size, size * frames), (0, 0, 0, 0))
    for fi in range(frames):
        ang = math.radians(-90 - 150 + 300 * fi / (frames - 1.0))
        im = base.copy()
        dd = ImageDraw.Draw(im)
        p0 = (c + math.cos(ang) * rc * 0.16, cy + math.sin(ang) * rc * 0.16)
        p1 = (c + math.cos(ang) * R * 0.90, cy + math.sin(ang) * R * 0.90)
        dd.line([p0, p1], fill=(0, 0, 0, 130), width=int(big * 0.088))
        dd.line([p0, p1], fill=(248, 248, 252, 255), width=int(big * 0.054))
        for p in (p0, p1):
            rr = big * 0.027
            dd.ellipse([p[0] - rr, p[1] - rr, p[0] + rr, p[1] + rr], fill=(248, 248, 252, 255))
        strip.paste(im.resize((size, size), Image.LANCZOS), (0, fi * size))
    return strip


def slider_y(v):
    """Cap centre (px from the top of the slider) for value 0..1."""
    return 24 + (1.0 - v) * (SH - 48)


def slider_strip():
    """The keyboard's envelope fader cap; the slot and its scale lines are painted into the page."""
    cw, ch = 46, 36
    cap = Image.new("RGBA", (SW * SS, (ch + 16) * SS), (0, 0, 0, 0))
    sh = Image.new("RGBA", cap.size, (0, 0, 0, 0))
    x0 = (SW - cw) // 2 * SS
    ImageDraw.Draw(sh).rounded_rectangle([x0 + 2 * SS, 6 * SS, x0 + cw * SS + 2 * SS, (ch + 10) * SS], radius=7 * SS, fill=(0, 4, 16, 190))
    cap = Image.alpha_composite(cap, sh.filter(ImageFilter.GaussianBlur(3 * SS)))
    d = ImageDraw.Draw(cap)
    y0 = 3 * SS
    d.rounded_rectangle([x0, y0, x0 + cw * SS, y0 + ch * SS], radius=7 * SS, fill=(9, 10, 13, 255))
    for i in range(ch * SS - 2 * SS):                        # dished top: light at the upper lip, dark middle
        t = i / float(ch * SS - 2 * SS - 1)
        shade = 0.5 + 0.5 * math.cos(t * 2 * math.pi)
        col = mix((26, 28, 34), (88, 92, 104), shade * (1.0 - 0.45 * t))
        d.line([(x0 + 2 * SS, y0 + SS + i), (x0 + cw * SS - 2 * SS, y0 + SS + i)], fill=rgba(col))
    d.rounded_rectangle([x0, y0, x0 + cw * SS, y0 + ch * SS], radius=7 * SS, outline=(6, 6, 9, 255), width=SS)
    my = y0 + ch * SS // 2
    d.line([(x0 + 4 * SS, my), (x0 + cw * SS - 4 * SS, my)], fill=(250, 250, 252, 255), width=int(2.6 * SS))
    cap = cap.resize((SW, ch + 16), Image.LANCZOS)
    strip = Image.new("RGBA", (SW, SH * SFR), (0, 0, 0, 0))
    for fi in range(SFR):
        y = int(round(slider_y(fi / (SFR - 1.0)))) - 3 - ch // 2
        strip.alpha_composite(cap, (0, fi * SH + y))
    return strip


def oval_img(small, on):
    """A dark oval key like the Supernova II keyboard's; it glows red from inside when lit."""
    iw, ih, ow, oh = OV[small]
    big = Image.new("RGBA", (iw * SS, ih * SS), (0, 0, 0, 0))
    bx = (iw - ow) // 2 * SS
    box = [bx, 3 * SS, bx + ow * SS, 3 * SS + (oh - 3) * SS]
    sh = Image.new("RGBA", big.size, (0, 0, 0, 0))
    ImageDraw.Draw(sh).ellipse([box[0] + SS, box[1] + 3 * SS, box[2] + SS, box[3] + 4 * SS], fill=(0, 4, 16, 200))
    big = Image.alpha_composite(big, sh.filter(ImageFilter.GaussianBlur(2.2 * SS)))
    if on:
        gl = Image.new("RGBA", big.size, (0, 0, 0, 0))
        ImageDraw.Draw(gl).ellipse([box[0] - 2 * SS, box[1] - 2 * SS, box[2] + 2 * SS, box[3] + 2 * SS], fill=(255, 40, 30, 130))
        big = Image.alpha_composite(big, gl.filter(ImageFilter.GaussianBlur(4 * SS)))
    d = ImageDraw.Draw(big)
    d.ellipse(box, fill=(9, 10, 14, 255))
    b2 = [box[0] + 2 * SS, box[1] + 2 * SS, box[2] - 2 * SS, box[3] - 2 * SS]
    bw, bh = b2[2] - b2[0], b2[3] - b2[1]
    for i in range(26):
        t = i / 25.0
        col = mix((118, 10, 12), (255, 74, 50), t ** 0.9) if on else mix((28, 30, 36), (58, 60, 68), t ** 1.4)
        ix, iy = bw * 0.45 * t, bh * 0.45 * t
        d.ellipse([b2[0] + ix, b2[1] + iy - bh * 0.08 * t, b2[2] - ix, b2[3] - iy - bh * 0.08 * t], fill=rgba(col))
    hl = Image.new("RGBA", big.size, (0, 0, 0, 0))
    ImageDraw.Draw(hl).ellipse([b2[0] + bw * 0.16, b2[1] + SS, b2[2] - bw * 0.16, b2[1] + bh * 0.46], fill=(255, 255, 255, 74 if on else 46))
    big = Image.alpha_composite(big, hl.filter(ImageFilter.GaussianBlur(1.2 * SS)))
    return big.resize((iw, ih), Image.LANCZOS)


def rounded(w, h, fill, radius, outline=None, ow=1, grad=None):
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    if grad:
        g = Image.new("RGB", (1, h * SS))
        for y in range(h * SS):
            g.putpixel((0, y), mix(grad[0], grad[1], y / max(1, h * SS - 1)))
        g = g.resize((w * SS, h * SS)).convert("RGBA")
        m = Image.new("L", (w * SS, h * SS), 0)
        ImageDraw.Draw(m).rounded_rectangle([0, 0, w * SS - 1, h * SS - 1], radius=radius * SS, fill=255)
        big.paste(g, (0, 0), m)
        if outline:
            d.rounded_rectangle([0, 0, w * SS - 1, h * SS - 1], radius=radius * SS, outline=rgba(outline), width=ow * SS)
    else:
        d.rounded_rectangle([0, 0, w * SS - 1, h * SS - 1], radius=radius * SS, fill=fill,
                            outline=rgba(outline) if outline else None, width=ow * SS)
    return big.resize((w, h), Image.LANCZOS)


def push_img(text_, on, w, h):
    im = rounded(w, h, None, h // 2, outline=(6, 6, 9), ow=2,
                 grad=((255, 84, 58), (150, 20, 22)) if on else ((66, 70, 80), (22, 23, 29)))
    hl = Image.new("RGBA", im.size, (0, 0, 0, 0))
    ImageDraw.Draw(hl).rounded_rectangle([14, 4, w - 14, h // 2 - 2], radius=h // 4, fill=(255, 255, 255, 30))
    im = Image.alpha_composite(im, hl.filter(ImageFilter.GaussianBlur(2)))
    label(im, (w // 2, h // 2 - 1), text_, 22, WHITE, stroke=0.6)
    return im


def menu_box(w, h):
    im = rounded(w, h, None, 6, outline=(4, 8, 22), ow=2, grad=((24, 44, 104), LCD_BG))
    # the arrow goes on a layer of its own and is composited: drawing a translucent colour straight onto an RGBA
    # image REPLACES the pixels (the arrow was a see-through hole in the box, not a soft arrow on it)
    ov = Image.new("RGBA", im.size, (0, 0, 0, 0))
    ImageDraw.Draw(ov).polygon([(w - 20, h // 2 - 3), (w - 10, h // 2 - 3), (w - 15, h // 2 + 4)], fill=rgba(LCD_TEXT, 150))
    return Image.alpha_composite(im, ov)


# ------------------------------------------------------------------------------------------------------------------
# Pick-lists. The MPC's own MenuOverlay opens with empty rows for a third-party plugin (seen on MPC OS 3.10.1.12 with
# replacementStrings written as documented), so every menu is drawn here: touching the menu box sets "Open List" to
# that menu's number, and while it has that number the page shows, on top of everything else,
#   a dimming layer over the whole page (touch it: Open List = 0, the list closes),
#   the list panel with the names baked in, one radio Button per name on the menu's own parameter,
#   and a close key.
# The plugin sets Open List back to 0 as soon as the menu's parameter changes. Long lists run in columns (down the
# first column, then the next) so that every panel fits the page with the names at LIST_FONT.
# ------------------------------------------------------------------------------------------------------------------
LIST_CH, LIST_GAP, LIST_HEAD, LIST_PAD = 52, 8, 60, 16
LIST_ROWS, LIST_FONT, LIST_MIN_CW = 7, 24, 150         # rows per column of a long list; name size; narrowest cell
CLOSE, CLOSE_TEXT, DIM_LAYER = (112, 44), "close", (2, 6, 22, 160)
NLIST = len(spec.MENUS) + 1                             # values of "Open List": 0 = none, k + 1 = spec.MENUS[k]
_GEOM = {}


def list_geom(pid):
    if pid not in _GEOM:
        p = spec.PARAMS[P[pid]]
        n = len(p["choices"])
        cols = 1 if n <= 6 else (n + LIST_ROWS - 1) // LIST_ROWS
        rows = (n + cols - 1) // cols
        cw = max(LIST_MIN_CW, 20 + max(soft_text(c, LIST_FONT, WHITE).size[0] for c in p["choices"]) + 42)
        need = LIST_PAD + 18 + soft_text(p["name"], 22, WHITE, 0.7).size[0] + 28 + CLOSE[0] + LIST_PAD   # the head line
        pw = 2 * LIST_PAD + cols * cw + (cols - 1) * LIST_GAP
        if pw < need:
            cw += (need - pw + cols - 1) // cols
            pw = 2 * LIST_PAD + cols * cw + (cols - 1) * LIST_GAP
        ph = LIST_HEAD + rows * LIST_CH + (rows - 1) * LIST_GAP + LIST_PAD
        assert pw <= W - 8 and ph <= HT - 8, "the %s list (%d names) does not fit the page: %d x %d" % (pid, n, pw, ph)
        px, py = (W - pw) // 2, (HT - ph) // 2
        cells = [(px + LIST_PAD + (j // rows) * (cw + LIST_GAP), py + LIST_HEAD + (j % rows) * (LIST_CH + LIST_GAP)) for j in range(n)]
        _GEOM[pid] = dict(px=px, py=py, pw=pw, ph=ph, cw=cw, cols=cols, rows=rows, cells=cells,
                          close=(px + pw - LIST_PAD - CLOSE[0], py + 8))
    return _GEOM[pid]


def list_panel(pid):
    """The panel of one pick-list: title and the names in their cells (the close key lies over its corner)."""
    g = list_geom(pid)
    p = spec.PARAMS[P[pid]]
    im = rounded(g["pw"], g["ph"], None, 12, outline=(2, 4, 14), ow=2, grad=((40, 66, 138), (20, 36, 92)))
    ImageDraw.Draw(im).rectangle([LIST_PAD, 20, LIST_PAD + 6, 40], fill=rgba(SKY))
    label(im, (LIST_PAD + 18, 30), p["name"], 22, SKY, "lm", 0.7)
    for j, name in enumerate(p["choices"]):
        x, y = g["cells"][j][0] - g["px"], g["cells"][j][1] - g["py"]
        im.alpha_composite(rounded(g["cw"], LIST_CH, None, 7, outline=(4, 8, 22), ow=1, grad=((24, 44, 104), LCD_BG)), (x, y))
        label(im, (x + 20, y + LIST_CH // 2 - 1), name, LIST_FONT, WHITE, "lm")
    return im


def opt_img(cw, on):
    """What lies over a name in a pick-list: nothing, or the red-lit frame round the current choice."""
    if not on:
        return Image.new("RGBA", (cw, LIST_CH), (0, 0, 0, 0))
    big = Image.new("RGBA", (cw * SS, LIST_CH * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([SS, SS, cw * SS - SS - 1, LIST_CH * SS - SS - 1], radius=7 * SS, fill=(255, 60, 40, 50),
                        outline=(255, 120, 96, 255), width=3 * SS)
    d.ellipse([(cw - 32) * SS, (LIST_CH // 2 - 7) * SS, (cw - 14) * SS, (LIST_CH // 2 + 7) * SS], fill=(255, 84, 58, 255),
              outline=(110, 8, 8, 255), width=max(1, SS // 2))
    return big.resize((cw, LIST_CH), Image.LANCZOS)


def page_menus(L):
    out = []
    for wd in L.w:
        if wd["kind"] == "menu" and wd["param"] not in out:
            out.append(wd["param"])
    return out


# ------------------------------------------------------------------------------------------------------------------
# backgrounds
# ------------------------------------------------------------------------------------------------------------------
_BASE = []
ASSET_CACHE = {}


def panel_base():
    """Blue metal panel: vertical gradient, a fine brushed grain (per row, so the PNGs stay small), darker edges."""
    if not _BASE:
        rnd = random.Random(2000)
        im = Image.new("RGB", (W, HT))
        px = im.load()
        for y in range(HT):
            c = mix(PANEL_TOP, PANEL_BOT, y / (HT - 1.0))
            n = rnd.randint(-2, 2)
            for x in range(W):
                k = 0.90 + 0.10 * min(x, W - 1 - x, 64) / 64.0
                px[x, y] = (int(c[0] * k) + n, int(c[1] * k) + n, int(c[2] * k) + n)
        _BASE.append(im.convert("RGBA"))
    return _BASE[0].copy()


def inset(im, x0, y0, x1, y1, fill):
    """A printed frame on the panel: black line round the blue metal (fill None), a darker block, or the black deck."""
    w, h = x1 - x0, y1 - y0
    big = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(big)
    d.rounded_rectangle([0, 0, w * SS - 1, h * SS - 1], radius=9 * SS, fill=rgba(EDGE))
    inner = [2 * SS, 2 * SS, w * SS - 1 - 2 * SS, h * SS - 1 - 2 * SS]
    if fill is None:                                         # let the sprayed metal show, a touch deeper
        hole = Image.new("L", big.size, 255)
        ImageDraw.Draw(hole).rounded_rectangle(inner, radius=7 * SS, fill=26)
        big.putalpha(ImageChops.multiply(big.getchannel("A"), hole))
    else:
        d.rounded_rectangle(inner, radius=7 * SS, fill=rgba(fill, 255 if fill == DECK else 232))
    im.alpha_composite(big.resize((w, h), Image.LANCZOS), (x0, y0))
    d2 = ImageDraw.Draw(im, "RGBA")
    d2.line([(x0 + 10, y0 + 3), (x1 - 10, y0 + 3)], fill=(255, 255, 255, 24 if fill is None else 14), width=1)
    d2.line([(x0 + 10, y1 - 3), (x1 - 10, y1 - 3)], fill=(0, 0, 0, 50), width=1)


_DOTS = {}


def draw_dots(im, cx, cy, size, colour, bip):
    """The ring of scale dots in the section colour, larger at both ends (and at the centre of a bipolar knob)."""
    key = (size, tuple(colour), bip)
    if key not in _DOTS:
        n = (size + 40) * SS
        big = Image.new("RGBA", (n, n), (0, 0, 0, 0))
        d = ImageDraw.Draw(big)
        r = size * 0.64 * SS
        for i in range(11):
            a = math.radians(-90 - 150 + 30 * i)
            end = i in (0, 10) or (bip and i == 5)
            pr = (3.1 if end else 1.7) * SS
            x, y = n / 2.0 + math.cos(a) * r, n / 2.0 + math.sin(a) * r
            d.ellipse([x - pr, y - pr, x + pr, y + pr], fill=rgba(colour, 255 if end else 225))
        _DOTS[key] = big.resize((size + 40, size + 40), Image.LANCZOS)
    g = _DOTS[key]
    im.alpha_composite(g, (int(cx - g.size[0] // 2), int(cy - size * 0.03 - g.size[1] // 2)))


def draw_pill(im, cx, cy, w=84, h=VAL_BOX):
    ImageDraw.Draw(im, "RGBA").rounded_rectangle([cx - w // 2, cy - h // 2, cx + w // 2, cy + h // 2], radius=7, fill=(4, 10, 34, 120))


def draw_lcd(im, x, y, w, h):
    d = ImageDraw.Draw(im, "RGBA")
    d.rounded_rectangle([x - 8, y - 8, x + w + 8, y + h + 8], radius=8, fill=(3, 4, 8, 255), outline=(40, 44, 58, 255), width=1)
    g = Image.new("RGB", (1, h))
    for yy in range(h):
        t = yy / (h - 1.0)
        g.putpixel((0, yy), mix((22, 46, 128), LCD_BG, abs(t - 0.42) * 1.7 if t > 0.42 else (0.42 - t) * 1.2))
    im.paste(g.resize((w, h)).convert("RGBA"), (x, y))
    # Shading goes on layers of their own and is composited: drawing a translucent colour straight onto an RGBA image
    # REPLACES the pixels, and the page is flattened afterwards (up to 0.1.5 the faint dot-matrix lines came out as a
    # solid black grid that way, and the glass reflection as a white line).
    rows, cols, glass = (Image.new("RGBA", (w + 1, h + 1), (0, 0, 0, 0)) for _ in range(3))
    dr, dc, dg = ImageDraw.Draw(rows), ImageDraw.Draw(cols), ImageDraw.Draw(glass)
    for yy in range(1, h, 3):                                 # dot-matrix rows
        dr.line([(1, yy), (w - 1, yy)], fill=(0, 0, 0, 34))
    for xx in range(1, w, 3):
        dc.line([(xx, 1), (xx, h - 1)], fill=(0, 0, 0, 16))
    dg.line([(6, 4), (w - 6, 4)], fill=(255, 255, 255, 16), width=2)                  # glass reflection
    for layer in (rows, cols, glass):
        im.alpha_composite(layer, (x, y))
    ImageDraw.Draw(im).rectangle([x, y, x + w, y + h], outline=(2, 6, 22, 255), width=2)


def draw_logo(im, x, y):
    """HYPERNOVA II in the panel's wide outlined capitals, with the spaced strap line under it."""
    s, size, sw = "HYPERNOVA II", 24, 5
    f = font(FONT_SEMI, size * SS)
    l, t, r, b = f.getbbox(s)
    pad = 4 * SS
    m = Image.new("L", (r - l + 2 * pad, b - t + 2 * pad), 0)
    ImageDraw.Draw(m).text((pad - l, pad - t), s, font=f, fill=255)
    m = m.resize((int(m.size[0] * 1.75), m.size[1]), Image.LANCZOS)
    ring = ImageChops.subtract(m.filter(ImageFilter.MaxFilter(2 * sw + 1)), m.filter(ImageFilter.MinFilter(3)))
    ring = ring.resize((ring.size[0] // SS, ring.size[1] // SS), Image.LANCZOS)
    g = Image.new("RGBA", ring.size, WHITE + (0,))
    g.putalpha(ring)
    im.alpha_composite(g, (x - 4, y - ring.size[1] // 2))
    xx = x + ring.size[0] + 26
    for ch in "polyphonic synthesiser":
        if ch != " ":
            gl = soft_text(ch, 14, DIM, 0.3)
            im.alpha_composite(gl, (xx, y - gl.size[1] // 2 + 1))
        xx += 15


def draw_slider_track(im, cx, y):
    d = ImageDraw.Draw(im, "RGBA")
    y0, y1 = int(slider_y(1.0)), int(slider_y(0.0))
    for i in range(11):                                       # scale lines either side of the slot
        yy = y + y0 + (y1 - y0) * i / 10.0
        a = 235 if i in (0, 5, 10) else 130
        d.line([(cx - 32, yy), (cx - 9, yy)], fill=(255, 255, 255, a), width=2 if i in (0, 5, 10) else 1)
        d.line([(cx + 9, yy), (cx + 32, yy)], fill=(255, 255, 255, a), width=2 if i in (0, 5, 10) else 1)
    d.rounded_rectangle([cx - 5, y + y0 - 14, cx + 5, y + y1 + 14], radius=5, fill=(2, 4, 12, 255), outline=(60, 80, 130, 120), width=1)


def draw_adsr(im, x, y, w, h, colour):
    """The envelope's shape as panel print (decoration)."""
    d = ImageDraw.Draw(im, "RGBA")
    base, top = y + h - 26, y + 12
    pts = [(x, base), (x + w * 0.18, top), (x + w * 0.40, y + h * 0.42), (x + w * 0.72, y + h * 0.42), (x + w, base)]
    g = Image.new("RGBA", ((w + 8) * SS, (h + 8) * SS), (0, 0, 0, 0))
    ImageDraw.Draw(g).line([((px_ - x + 4) * SS, (py_ - y + 4) * SS) for px_, py_ in pts], fill=rgba(colour, 190),
                           width=3 * SS, joint="curve")
    im.alpha_composite(g.resize((w + 8, h + 8), Image.LANCZOS), (x - 4, y - 4))
    d = ImageDraw.Draw(im, "RGBA")
    d.line([(x, base), (x + w, base)], fill=(255, 255, 255, 50), width=1)
    for px_, t in ((0.09, "A"), (0.29, "D"), (0.56, "S"), (0.86, "R")):
        label(im, (x + w * px_, base + 14), t, 15, DIM)
    for xx in (pts[1][0], pts[2][0], pts[3][0]):
        d.line([(xx, top - 4), (xx, base)], fill=(255, 255, 255, 34), width=1)


def draw_bg(L):
    im = panel_base()
    for op in L.d:
        k = op[0]
        if k == "panel":
            inset(im, op[1], op[2], op[3], op[4], op[5])
        elif k == "title":                                   # section lettering, with a soft shadow to lift it
            anchor = op[6] if len(op) > 6 else "lm"
            label(im, (op[1] + 1, op[2] + 1), op[3], op[4], (4, 10, 40), anchor, 0.7 if op[4] > 18 else 0.5)
            label(im, (op[1], op[2]), op[3], op[4], op[5], anchor, 0.7 if op[4] > 18 else 0.5)
        elif k == "text":
            label(im, (op[1], op[2]), op[3], op[4], op[5], op[6], op[7])
        elif k == "note":
            d = ImageDraw.Draw(im, "RGBA")
            for i, s in enumerate(op[3]):
                plain(d, (op[1], op[2] + i * (op[4] + 7)), s, op[4], rgba(op[5]))
        elif k == "line":
            ImageDraw.Draw(im, "RGBA").line([(op[1], op[2]), (op[3], op[4])], fill=(150, 180, 240, 46), width=1)
        elif k == "glyph":
            g = Image.new("RGBA", (64 * SS, 26 * SS), (0, 0, 0, 0))
            ImageDraw.Draw(g).line([((px_ + 3) * SS, (py_ + 2) * SS) for px_, py_ in op[3]], fill=rgba(WHITE, 235),
                                   width=2 * SS, joint="curve")
            im.alpha_composite(g.resize((64, 26), Image.LANCZOS), (op[1] - 3, op[2] - 2))
        elif k == "logo":
            draw_logo(im, op[1], op[2])
        elif k == "adsr":
            draw_adsr(im, op[1], op[2], op[3], op[4], L.colour)
    for wd in L.w:
        k = wd["kind"]
        if k == "knob":
            s, cx, cy = wd["size"], wd["cx"], wd["cy"]
            draw_dots(im, cx, cy, s, L.colour, bipolar(wd["param"]))
            if wd["matrix"]:
                draw_pill(im, cx, cy + s // 2 + 16)
            else:
                label(im, (cx, cy + s // 2 + 13), wd["label"], 16)
                if wd["value"]:
                    draw_pill(im, cx, cy + s // 2 + 34)
        elif k == "slider":
            draw_slider_track(im, wd["cx"], wd["y"])
            label(im, (wd["cx"], wd["y"] + SH + 12), wd["label"], 16)
            draw_pill(im, wd["cx"], wd["y"] + SH + 35)
        elif k == "oval":
            iw, ih, ow, oh = OV[wd["small"]]
            ly = wd["y"] + oh + (13 if not wd["small"] else 11)
            if wd["label"] in ("<up>", "<dn>"):
                up = wd["label"] == "<up>"
                ImageDraw.Draw(im, "RGBA").polygon([(wd["cx"] - 9, ly + (5 if up else -5)), (wd["cx"] + 9, ly + (5 if up else -5)),
                                                    (wd["cx"], ly + (-6 if up else 6))], fill=rgba(WHITE))
            else:
                label(im, (wd["cx"], ly), wd["label"], 16 if not wd["small"] else 15)
        elif k == "menu":
            label(im, (wd["cx"], wd["y"] - 12), wd["label"], 15, WHITE)
            im.alpha_composite(ASSET_CACHE["menu_%d.png" % wd["w"]], (wd["cx"] - wd["w"] // 2, wd["y"]))
        elif k == "lcd":
            draw_lcd(im, wd["x"], wd["y"], wd["w"], wd["h"])
        elif k == "status":
            x, y, w, h = bounds(wd)
            ImageDraw.Draw(im, "RGBA").rounded_rectangle([x, y, x + w, y + h], radius=7, fill=rgba(LCD_BG), outline=(4, 8, 22, 255), width=2)
    return im.convert("RGB")


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
def tlabel(kind, colour, height, just="horizontallyCentred verticallyCentred", txt=None):
    pairs = [("version", 1),
             ("textStyle", obj(("version", 1),
                               ("font", obj(("version", 1), ("name", FONT_NAME), ("style", "SemiBold"), ("height", float(height)))),
                               ("colour", colour), ("justification", just), ("case", "Original"))),
             ("type", kind), ("handleName", "Data")]
    if txt is not None:
        pairs.append(("text", txt))
    return Obj(pairs)


def focus_child(w, h):
    return entry("focus", "Focus", obj(("version", 1), ("backgroundColour", "14ffffff"), ("outlineColour", "ccffffff"),
                                       ("backgroundInset", 2.0), ("outlineThickness", 1.0)),
                 "0 0 %d %d" % (w, h), "No", "Show", "WhenFocussed")


def cell_def(kind, qlink, value=True):
    """Reusable cell: the film strip (knob or slider cap) with its value text; the label is page print."""
    if kind == "slider":
        w, h, strip, frames, sx, sw_, sh_, vy = SLW, SH + 48, "slider.png", SFR, (SLW - SW) // 2, SW, SH, SH + 23
    else:
        size = KM if kind == "matrix" else K
        w, h, strip, frames, sx, sw_, sh_ = CW, (CELL_HM if kind == "matrix" else CELL_H), "knob_%d.png" % size, 128, (CW - size) // 2, size, size
        vy = size + (4 if kind == "matrix" else 22)
    acts = []
    if qlink:
        acts.append(action("Mouse Down", "Q-Link", "Data", ""))
    acts += [action("Double Click", "Show Overlay", "Data", "knob overlay"),
             action("Enter Pressed", "Show Overlay", "Data", "knob overlay")]
    children = [focus_child(w, h),
                entry("strip", "Knob", knob_filmstrip_data(strip, frames), "%d 0 %d %d" % (sx, sw_, sh_), "No", "Show", "Always")]
    if value:
        children.append(entry("value", "Label", tlabel("Value", argb(VALUE), VAL_FONT), "0 %d %d %d" % (vy, w, VAL_BOX), "No", "Show", "Always"))
    return component_definition(acts, children, "00000000")


def btn_name(text_):
    return re.sub(r"[^a-z0-9]+", "_", text_.lower()).strip("_")


def cell_name(wd):
    kind = "slider" if wd["kind"] == "slider" else ("matrix" if wd["matrix"] else "knob")
    return "%s%s%s" % (kind, "_q" if wd["qlink"] else "_t", "" if wd.get("value", True) else "_n"), kind


def build(pages_w, out_dir):
    defs = []
    for kind in ("knob", "matrix", "slider"):
        for q in (True, False):
            defs.append(("%s%s" % (kind, "_q" if q else "_t"), cell_def(kind, q)))
    defs.append(("knob_q_n", cell_def("knob", True, value=False)))
    bgc = "ff0c1430"
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), bgc)))

    def children(L):
        ch = []
        for i, wd in enumerate(L.w):
            k = wd["kind"]
            remap = [("Data", H(wd["param"]))]
            nm = "%s %d" % (wd["param"], i)
            b = "%d %d %d %d" % bounds(wd)
            if k in ("knob", "slider"):
                ch.append(entry(nm, cell_name(wd)[0], obj(("version", 1), ("handleName", "Data")), b, "Yes", "Hide", "Always", remap=remap))
            elif k == "menu":
                # the current choice as text, under a see-through key that opens the pick-list of this menu
                bx, by, bw, bh = bounds(wd)
                ch.append(entry(nm, "Label", tlabel("Value", argb(LCD_TEXT), MENU_FONT), "%d %d %d %d" % (bx + 6, by, bw - 28, bh),
                                "No", "Show", "Always", remap=remap))
                ch.append(entry(nm + " open", "Button", button_data("hit_%d.png" % bw, "hit_%d.png" % bw, spec.MENUS.index(wd["param"]) + 1, NLIST),
                                b, "No", "Hide", "Always", remap=[("Data", H("uiopen"))]))
            elif k == "oval":
                img = "oval_s" if wd["small"] else "oval"
                ch.append(entry(nm, "Button", button_data(img + "_on.png", img + "_off.png", wd["idx"], wd["n"]), b, "No", "Hide", "Always", remap=remap))
            elif k == "push":
                ch.append(entry(nm, "Button", button_data("push_on.png", "push_off.png", 1, 1), b, "No", "Hide", "Always", remap=remap))
            elif k == "lcd":
                ch.append(entry(nm, "Label", tlabel("Value", argb(LCD_TEXT), float(wd["size"]), "left verticallyCentred"),
                                "%d %d %d %d" % (wd["x"] + 26, wd["y"], wd["w"] - 40, wd["h"]), "No", "Show", "Always", remap=remap))
            elif k == "status":
                ch.append(entry(nm, "Label", tlabel("Value", argb(LCD_TEXT), float(wd["size"]), "left verticallyCentred"),
                                "%d %d %d %d" % (wd["x"] + 16, wd["y"], wd["w"] - 24, wd["h"]), "No", "Show", "Always", remap=remap))
        # the pick-lists of this page, last = on top of everything; each shows only while Open List names it
        for pid in page_menus(L):
            k_open = spec.MENUS.index(pid) + 1
            vis = ["IndexedEnabling/%d/%d/%s" % (k_open, NLIST, H("uiopen"))]
            g = list_geom(pid)
            n = len(spec.PARAMS[P[pid]]["choices"])
            ropen = [("Data", H("uiopen"))]
            ch.append(entry("list %s dim" % pid, "Button", button_data("list_dim.png", "list_dim.png", 0, NLIST), "0 0 %d %d" % (W, HT),
                            "No", "Hide", "Always", remap=ropen, invalidating=vis))
            ch.append(entry("list %s panel" % pid, "Button", button_data("list_%s.png" % pid, "list_%s.png" % pid, k_open, NLIST),
                            "%d %d %d %d" % (g["px"], g["py"], g["pw"], g["ph"]), "No", "Hide", "Always", remap=ropen, invalidating=vis))
            for j, (cx_, cy_) in enumerate(g["cells"]):
                ch.append(entry("list %s %d" % (pid, j), "Button", button_data("opt_on_%d.png" % g["cw"], "opt_off_%d.png" % g["cw"], j, n),
                                "%d %d %d %d" % (cx_, cy_, g["cw"], LIST_CH), "No", "Hide", "Always",
                                remap=[("Data", H(pid))], invalidating=vis))
            ch.append(entry("list %s close" % pid, "Button", button_data("list_close.png", "list_close.png", 0, NLIST),
                            "%d %d %d %d" % (g["close"][0], g["close"][1], CLOSE[0], CLOSE[1]), "No", "Hide", "Always", remap=ropen, invalidating=vis))
        return ch

    keys = []
    for pg, _, _, _ in pages_w:
        if pg["key"] not in keys:
            keys.append(pg["key"])
    tabs, qmaps = [], []
    sub = {k: 0 for k in keys}
    for pg, L, rects, _ in pages_w:
        fk = keys.index(pg["key"])
        si = sub[pg["key"]]
        sub[pg["key"]] += 1
        bg = "bg_%s.png" % btn_name(pg["tab"])
        tabs.append(obj(("version", 1), ("tabName", pg["tab"]), ("fnKeyIndex", fk), ("fnKeySubIndex", si),
                        ("componentDefinition", component_definition([], children(L), "ff24468c", bg_image=bg)),
                        ("qlinkBoundsData", rects)))
        m = {}
        for g, (_, ids) in enumerate(pg["groups"]):
            for k, pid in enumerate(ids):
                q = 13 + g - 4 * k if pg["dir"] == "Column" else 13 + k - 4 * g
                m[q] = P[pid]
        qmaps.append(obj(("Tab", fk + 1), ("SubTab", si + 1),
                         ("Bank Direction", "Column" if pg["dir"] == "Column" else "RowTopDown"),
                         ("Q-Links", Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17)))))
    reps = []
    for p in spec.PARAMS:
        if p["kind"] in ("choice", "bool"):
            reps.append(obj(("key", H(p["id"])), ("value", list(p["choices"]))))
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", reps),
               ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("tabs", tabs))
    tui = obj(("pageData", page))
    prog = Obj(("Q-Link %d" % (i + 1), P[pid]) for i, pid in enumerate(spec.PROGRAM_QLINKS))
    ql = obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
             ("Screen Mode Q-Links", obj(("version", 4), ("map", qmaps))),
             ("Program Mode Q-Links", prog))
    with open(os.path.join(out_dir, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(tui) + "\n")
    with open(os.path.join(out_dir, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(ql) + "\n")
    return len(tabs), keys


# ------------------------------------------------------------------------------------------------------------------
# previews (default values, as the MPC shows a page)
# ------------------------------------------------------------------------------------------------------------------
NOTE = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]


def demo_text(pid):
    p = spec.PARAMS[P[pid]]
    v = p["default"]
    if pid == "prog":
        return "A000 Uni*Syn"
    if pid == "romfile":
        return "your-eprom-pack.zip"
    if pid == "romstat":
        return "1224 programs + presets"
    if p["kind"] in ("choice", "bool"):
        return p["choices"][v]
    if p["disp"] == "b":
        return "0" if v == 64 else "%+d" % (v - 64)
    if p["disp"] == "note":
        return "%s%d" % (NOTE[v % 12], v // 12 - 2)
    return str(v)


def norm(pid):
    p = spec.PARAMS[P[pid]]
    return (p["default"] - p["lo"]) / float(max(1, p["hi"] - p["lo"]))


def preview(bg, L, assets, qrect):
    im = bg.convert("RGBA")
    d = ImageDraw.Draw(im, "RGBA")
    tw = font(FONT_MED, 17)        # about what the MPC draws at VAL_FONT
    for wd in L.w:
        k = wd["kind"]
        x, y, w, h = bounds(wd)
        if k == "knob":
            s = wd["size"]
            st = assets["knob_%d.png" % s]
            fi = int(round(norm(wd["param"]) * 127))
            im.alpha_composite(st.crop((0, fi * s, s, (fi + 1) * s)), (wd["cx"] - s // 2, y))
            if wd["value"]:
                d.text((wd["cx"], y + s + (16 if wd["matrix"] else 34)), demo_text(wd["param"]), font=tw, fill=rgba(VALUE), anchor="mm")
        elif k == "slider":
            fi = int(round(norm(wd["param"]) * (SFR - 1)))
            im.alpha_composite(assets["slider.png"].crop((0, fi * SH, SW, (fi + 1) * SH)), (wd["cx"] - SW // 2, y))
            d.text((wd["cx"], y + SH + 35), demo_text(wd["param"]), font=tw, fill=rgba(VALUE), anchor="mm")
        elif k == "menu":
            d.text((wd["cx"] - 8, y + h // 2), demo_text(wd["param"]), font=tw, fill=rgba(LCD_TEXT), anchor="mm")
        elif k == "oval":
            on = spec.PARAMS[P[wd["param"]]]["default"] == wd["idx"]
            im.alpha_composite(assets[("oval_s" if wd["small"] else "oval") + ("_on.png" if on else "_off.png")], (x, y))
        elif k == "push":
            im.alpha_composite(assets["push_off.png"], (x, y))
        elif k == "lcd":
            d.text((x + 26, y + h // 2), demo_text(wd["param"]), font=font(FONT_SEMI, int(wd["size"] * 0.72)), fill=rgba(LCD_TEXT), anchor="lm")
        elif k == "status":
            d.text((x + 16, y + h // 2), demo_text(wd["param"]), font=font(FONT_SEMI, int(wd["size"] * 0.72)), fill=rgba(LCD_TEXT), anchor="lm")
    if qrect:
        x, y, w, h = map(int, qrect.split())
        d.rounded_rectangle([x, y, x + w, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
    return im.convert("RGB")


def check_params(path):
    with open(path, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
    want = [p["name"] for p in spec.PARAMS]
    if names != want:
        for i, (a, b) in enumerate(zip(names, want)):
            if a != b:
                sys.exit('make_skin: parameter %d is "%s", the skin expects "%s"' % (i, a, b))
        sys.exit("make_skin: the plugin has %d parameters, the skin expects %d" % (len(names), len(want)))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    a = ap.parse_args()
    spec.check()
    check_params(a.params)
    laid = [(pg,) + page_layout(pg) for pg in spec.PAGES]      # layout rules are checked before anything is written
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)
        ASSET_CACHE[name] = im

    save("knob_%d.png" % K, knob_strip(K))
    save("knob_%d.png" % KM, knob_strip(KM))
    save("slider.png", slider_strip())
    for small in (False, True):
        for on in (False, True):
            save("oval%s_%s.png" % ("_s" if small else "", "on" if on else "off"), oval_img(small, on))
    save("push_on.png", push_img("import rom", True, 250, 62))
    save("push_off.png", push_img("import rom", False, 250, 62))
    for _, L, _ in laid:
        for wd in L.w:
            if wd["kind"] == "menu" and "menu_%d.png" % wd["w"] not in assets:
                save("menu_%d.png" % wd["w"], menu_box(wd["w"], wd["h"]))
                save("hit_%d.png" % wd["w"], Image.new("RGBA", (wd["w"], wd["h"]), (0, 0, 0, 0)))
            if wd["kind"] == "menu":
                assert wd["param"] in spec.MENUS, "%s: the menu %s has no pick-list (spec.MENUS)" % (L.pg["tab"], wd["param"])
    save("list_dim.png", Image.new("RGBA", (W, HT), DIM_LAYER))
    save("list_close.png", push_img(CLOSE_TEXT, False, CLOSE[0], CLOSE[1]))
    for pid in spec.MENUS:
        g = list_geom(pid)
        save("list_%s.png" % pid, list_panel(pid))
        if "opt_on_%d.png" % g["cw"] not in assets:
            save("opt_on_%d.png" % g["cw"], opt_img(g["cw"], True))
            save("opt_off_%d.png" % g["cw"], opt_img(g["cw"], False))
    pages_w = []
    for pg, L, rects in laid:
        bg = draw_bg(L)
        bg.save(os.path.join(a.out, "bg_%s.png" % btn_name(pg["tab"])), optimize=True)
        pages_w.append((pg, L, rects, bg))
    ntabs, keys = build(pages_w, a.out)
    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        for f in os.listdir(a.preview):
            if f.startswith("HyperNova - "):
                os.remove(os.path.join(a.preview, f))
        shown = set()
        for pg, L, rects, bg in pages_w:
            pv = preview(bg, L, assets, rects[0] if rects else None)
            pv.save(os.path.join(a.preview, "HyperNova - %s.png" % pg["tab"].replace("/", "-")))
            for pid in page_menus(L):                        # every pick-list once, open over the page it belongs to
                if pid in shown:
                    continue
                shown.add(pid)
                g = list_geom(pid)
                im = pv.convert("RGBA")
                im.alpha_composite(assets["list_dim.png"])
                im.alpha_composite(assets["list_%s.png" % pid], (g["px"], g["py"]))
                im.alpha_composite(assets["opt_on_%d.png" % g["cw"]], g["cells"][spec.PARAMS[P[pid]]["default"]])
                im.alpha_composite(assets["list_close.png"], g["close"])
                im.convert("RGB").save(os.path.join(a.preview, "HyperNova - list %s.png" % pid))
        assert shown == set(spec.MENUS), "pick-lists on no page: %s" % sorted(set(spec.MENUS) - shown)
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d tabs on %d function keys (%s), %d files, %.1f KB" % (ntabs, len(keys), ", ".join(keys),
                                                                             len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()

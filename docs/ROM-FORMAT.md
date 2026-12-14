# Supernova II OS EPROM: where the factory programs are

This note describes the layout of the Supernova II Rack and Keyboard OS 1.3, 1.5 and 2.0 EPROM images (M27C801, 1 MB
each). This project contains no ROM data. `tools/romtool.py` and `src/hn_rom.h` read the images that the owner supplies.

## Identification

The 32-bit sum of all bytes is the number in each file name of the pack:
`0x04093E11` Keyboard OS 1.5, `0x035137EF` Keyboard OS 2.0, `0x05130994` Rack OS 1.3, `0x04736430` Rack OS 1.5,
`0x03CEE713` Rack OS 2.0. The host CPU is an H8/300H (vector table at 0, `5470` = RTS in many places).

## Layout (same in all five images)

| Offset | What |
|---|---|
| `0x80000` | 512 factory programs (banks A-D), 286 bytes each: 16-char name + 270 data bytes. OS 2.0 images hold the OS 2.0 set (A000 "Uni*Syn"), OS 1.x images an older set (A000 "Sintillator M-Wh") |
| `0xC0000` | 512 (+1) OS 2.0 extension records, 88 bytes each, one per program (OS 1.x images carry defaults) |
| `0xE9000` | 200 drum programs (same 286-byte format) |
| after the banks | performances (372 bytes: name + 8 parts x 44), arpeggio pattern banks |
| `0x5016B` (OS 2.0 Rack) | "Init Program" record followed by its extension block as a SysEx message (`F0 00 20 29 01 22 7F 1E ...`) |

A program record is exactly the payload of the Supernova's edit-buffer SysEx dump (296 bytes = 9 header + 16 name +
270 data + F7), whose header is `F0 00 20 29 01 <model> <dev> 00 <loc>`.

## Which byte is which

* **CC table** at `0x6525C` (OS 2.0 Rack; other images elsewhere): 128 big-endian 16-bit offsets into the record, one per
  MIDI CC; `0xFFFF` = not a program parameter; values `10000+k` = slot k of the effects block, which starts at record
  offset 254. Found by searching for a table where osc 1/2/3 fine tune (CC 11/23/12), pitch env 2 (20/25/40) etc.
  are 34 bytes apart (the oscillator block stride).
* **NRPN 0-127 table** at `0x6535C`, same form (mod-matrix depths, sync key follow/skew/formant, filter wheel/AT ...).
* **Packed NRPN 0 table** at `0x6545C`: record offsets of oscillator wave/octave/semitone, porta type/mode and LFO
  delay triggers. Packed values are stored as the manual's NRPN data values (e.g. osc 2 waves 10-14, LFO 2 waves 20-23,
  filter types 3-14); the parameter is value - base.
* The other record bytes were matched by value range against the manual's packed-NRPN tables and checked against
  the Init Program. HyperNova's Init uses Pan 64 for a centered output. ROM programs still use their stored Pan.
* **Delay ratio** is record byte 281. Packed values 96–106 select the eleven two-sided ratios listed in the
  Supernova II manual. The two single-sided delay modes are available in the UI. Their ROM encoding, Pan Sync
  and Pan Effects are unverified.
* **Extension record** (88 bytes): LFO slew x2, unison detune, FM switches (bits), env key tracking x3, special filter
  width, VCO drift, env A-D repeat x3, sustain time x3, level track x3, sustain rate x3, level note x3, osc start phase,
  overdrive curve, then effects extras. Order follows the manual's OS 2.0 extended NRPN list (LSB 120 then 122).

The full table is `tools/spec.py` (every parameter with its source). `tools/romtool.py check <zip>` decodes all
programs and reports out-of-range values (a handful per image, clamped).

## Inferred, not proven (marked `guess=True` in the spec)

FM noise bit, LFO delay sync / delay mode, poly mode and osc mode bits (record 253), arp pattern (239) and gate (241),
chorus sync (284), and the OS 2.0 effects extras (distortion curve/compensation/output, comb speed/depth/spread/boost
wheel, chorus delay/wave/speed 2/inertia/width). Chorus **type** was not found in either record; the loader guesses it
from the program name (Phas* = phaser, Organ/Rotary = rotary, Strings/Ensem* = ensemble, otherwise chorus/flanger).
Record bytes 17-21 and parts of 237-238 / 247 / 249 are bit fields that are not decoded (unison voices = 237 bits 0-2
and unison on = 238 bit 5, poly = 238 bits 0-1 are decoded); the whole record is kept in `banks.dat` (`<drive>/ROMs/HyperNova/`), so a later
version can decode more without a new import.

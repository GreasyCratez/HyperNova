# HyperNova

A Supernova II-style polyphonic synthesizer for Akai MPC standalone devices. It imports the factory programs from your
own OS EPROM images. It contains no ROM data.

![HyperNova PROGRAM page](docs/screenshots/hypernova.png)

* Three oscillators: square, saw and double saw, virtual sync with key follow, skew and formant, hardness.
* Ring modulation 1*3 and 2*3, FM into oscillator 3, noise.
* Filter: 12, 18 and 24 dB low-pass, band-pass and high-pass, and nine dual and resonant types.
* Three envelopes, two LFOs, a modulation matrix per oscillator.
* Unison (2-8 voices), portamento, arpeggiator synchronised to the MPC tempo.
* Seven effects in 19 configurations: distortion, EQ, comb filter, chorus block, delay, reverb, pan/tremolo.

Not affiliated with or endorsed by the makers of the original hardware.

The full manual is [docs/MANUAL.md](docs/MANUAL.md).

## Requirements

* MPC OS 3.10.1 or later.
* On the MPC: Preferences > Enhancements (Beta) > Enable Enhancements and External Plugin Support.
* **Your own Supernova II OS EPROM images** for the factory programs. HyperNova ships no ROM data. Without the images,
  it has one program, "Init (import ROM)".
* Does not run on the MPC Sample.

**HyperNova writes outside its folder.** The ROM import writes `ROMs/HyperNova/banks.dat` and one preset folder per bank
in `MPC Documents/Plugin Presets/Instruments/GreasyCratez - VST - HyperNova/` on the drive that holds the plugin.

## Install

1. Get `HyperNova-<version>-mpc-sdk.zip` from the [Releases](../../releases) page and unzip it.
2. Copy the folder `GreasyCratez - VST - HyperNova` into a folder named `VST2 Plugins` at the root of an MPC drive.
3. Restart the MPC.
4. On a plugin track, select External VST Plugins > GreasyCratez > HyperNova.

Or install it with the OpenMPC Plugin Manager. The `-mpc-armv7.zip` (32-bit MPCs) and `-mpc-aarch64.zip` (64-bit MPCs)
are its packages.

## Import your ROM (one time)

1. Copy your EPROM images (`.zip`, or the 1 MB `.bin` files) into the `ROMs` folder of a drive, the drive root, or
   `Content/Banks` (or `ROM/`) in the plugin folder. An update replaces the plugin folder, so keep a copy.
2. Push PROGRAM three times to show the ROM page.
3. Turn **rom file** (Q-Link 1) to the file.
4. Touch **import rom**.

Banks A-D get the OS 2.0 factory set, E-H the OS 1.x set, Drum and Drum 2 the 200 drum voices. Select programs with the
**bank** and **prog** keys on the PROGRAM page, or in the preset browser.

## Pages and Q-Links

Six function keys. Push a key again to show its next page. Each table column is one Q-Link bank. On row pages a bank is
a row on the screen (left to right); on column pages it is a column (top to bottom). Touch keys and menus are in the
[manual](docs/MANUAL.md).

**PROGRAM** (rows)

| Bank 1 | Bank 2 |
|---|---|
| volume | portamento |
| prog level | uni detune |
| polyphony | vco drift |
| uni voices | start phase |

**ARP** (rows): Bank 1 = rate, gate time, tempo. **ROM** (rows): Bank 1 = rom file, volume.

**OSC 1, OSC 2, OSC 3** (columns)

| tune | level / shape | sync | bend / vibrato |
|---|---|---|---|
| octave | level | sync | bend range |
| semitone | width | key follow | wheel > lfo 1 |
| cents | hardness | skew | AT > lfo 1 |
| pitch track | | formant | |

**MIXER** (rows)

| Bank 1 | Bank 2 |
|---|---|
| osc 1 | ring 1*3 |
| osc 2 | ring 2*3 |
| osc 3 | noise hardness |
| noise | prog level |

**MOD 1, MOD 2, MOD 3** (columns: destinations; positions: sources)

| pitch | width | sync | hardness |
|---|---|---|---|
| lfo 1 | lfo 1 | lfo 1 | lfo 1 |
| lfo 2 | lfo 2 | lfo 2 | lfo 2 |
| env 2 | env 2 | env 2 | env 2 |
| env 3 | env 3 | env 3 | env 3 |

**MIX MOD** (columns): the same sources for noise, ring 1*3, ring 2*3 and noise hardness.

**FILTER** (columns)

| filter | shape | freq mod | reso / width mod |
|---|---|---|---|
| frequency | tracking | lfo 1 | lfo 1 |
| resonance | width | lfo 2 | lfo 2 |
| overdrive | od curve | env 2 | env 2 |
| Q norm | prog level | env 3 | env 3 |

**FLT MOD** (columns)

| freq | reso / width | freq | reso / width |
|---|---|---|---|
| lfo 1 | lfo 1 | wheel | wheel |
| lfo 2 | lfo 2 | aftertouch | aftertouch |
| env 2 | env 2 | wheel > lfo 2 | wheel > lfo 2 |
| env 3 | env 3 | AT > lfo 2 | AT > lfo 2 |

**LFOs** (columns)

| LFO 1 | LFO 1 speed mod | LFO 2 | LFO 2 speed mod |
|---|---|---|---|
| speed | env 3 | speed | env 3 |
| delay | wheel | delay | wheel |
| offset | aftertouch | offset | aftertouch |
| slew | | slew | |

**ENV 1** (rows; envelope 1 is the amplifier)

| Bank 1 | Bank 2 | Bank 3 | Bank 4 |
|---|---|---|---|
| attack | velocity | sustain rate | level track |
| decay | key track | sustain time | level note |
| sustain | wheel | AD repeat | volume |
| release | aftertouch | prog level | |

**ENV 2, ENV 3** (rows)

| Bank 1 | Bank 2 | Bank 3 |
|---|---|---|
| attack | delay | sustain rate |
| decay | velocity | sustain time |
| sustain | key track | level track |
| release | AD repeat | level note |

**DIST/EQ** (columns)

| distortion | EQ / pan | comb filter | comb mod |
|---|---|---|---|
| level | bass | frequency | spread |
| wheel | treble | boost | boost wheel |
| curve | pan | speed | freq wheel |
| gain comp | dry level | depth | dist output |

**CHORUS** (columns)

| chorus | shape | rotary / pan |
|---|---|---|
| level | delay | speed 2 |
| speed | lfo wave | inertia |
| depth | width | pan speed |
| feedback | wheel | pan depth |

**DLY/REV** (columns)

| delay | delay 2 | reverb |
|---|---|---|
| level | width | level |
| time | wheel | decay |
| feedback | dry level | hf damp |
| hf damp | | wheel |

**STEREO** (columns)

| pan | routing | output |
|---|---|---|
| pan | FX morph | balance |
| pan speed | dry level | output width |
| pan depth | | |

Pan Sync and Pan Effects are on the same tab. Balance and Output Width act on the final dry and wet mix.

PROGRAM mode (track) Q-Links: 1-4 filter frequency, resonance, overdrive, env 2 > frequency; 5-8 envelope 1 ADSR;
9-12 envelope 2 ADSR; 13-16 portamento, chorus level, delay level, reverb level.

## Pages

| | | |
|---|---|---|
| ![OSC 1](docs/skin-preview/HyperNova%20-%20OSC%201.png) | ![MOD 1](docs/skin-preview/HyperNova%20-%20MOD%201.png) | ![FILTER](docs/skin-preview/HyperNova%20-%20FILTER.png) |
| ![ENV 1](docs/skin-preview/HyperNova%20-%20ENV%201.png) | ![LFOs](docs/skin-preview/HyperNova%20-%20LFOs.png) | ![CHORUS](docs/skin-preview/HyperNova%20-%20CHORUS.png) |

All pages are in [docs/skin-preview](docs/skin-preview).

## Tested on

From [tested.json](tested.json):

| Version | Device | MPC OS | Date |
|---|---|---|---|
| 0.1.5 | MPC Key 61 | 3.10.1.12 | 2026-12-05 |
| 0.2.0 | MPC Key 61 | 3.10.1.12 | 2026-12-14 |
| 0.2.1 | MPC Key 61 | 3.10.1.12 | 2026-12-14 |

Version 0.2.0 passed desktop DSP and ROM tests, Akai SDK validation, and the host simulator. Windows editor
snapshots cover all 21 tabs. 0.2.0 and 0.2.1 were tested on the MPC Key 61. 0.2.2 only adds the Sounds mode tile and Track Edit icon to 0.2.1 and has not been on an MPC itself.

## Build from source

Clone [Akai's MPC Plugin SDK](https://github.com/inmusic-software/mpc-plugin-builder-sdk), clone this repo into its
`plugins/HyperNova` folder, then run `python tools/build_all.py` (Python with Pillow). `tools/release.py` makes the
release zips ([docs/RELEASING.md](docs/RELEASING.md)).

The ROM tests use your own images: set `HN_ROM_ZIP=<your .zip or .bin>`. The tests read the file where it is and
write nothing from it into the repo. [docs/ROM-FORMAT.md](docs/ROM-FORMAT.md) describes the ROM layout.

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). New releases and announcements:
[Discord](https://greasy.wtf/discord). Made something with it? We love being tagged:
[X @GreasyCratez](https://x.com/GreasyCratez) · [Instagram @greasy.wtf](https://instagram.com/greasy.wtf),
or post it in #show-and-tell on [Discord](https://greasy.wtf/discord).
All GreasyCratez plugins: [greasy.wtf/cratez](https://greasy.wtf/cratez) and [mpcplug.com](https://mpcplug.com).
The plugins are free. [Leave a tip](https://ko-fi.com/greazy).

## Licence

MIT ([LICENSE](LICENSE)). All code was written for this project. The zip inflater follows RFC 1951. No ROM or other data
from the original instrument is included. Skin font: Barlow Semi Condensed (SIL Open Font License,
[tools/fonts/OFL.txt](tools/fonts/OFL.txt)). Built with Akai's MPC Plugin SDK.

Supernova is a trademark of its owner. HyperNova is not affiliated with or endorsed by the makers of the original
hardware, Akai Professional or inMusic.

## Changes

**0.2.3**

* A ROM can also go in `Content/Banks` in the plugin folder. **import rom** is on a Q-Link too, so it works without a touch screen. Tested on the MPC Key 61 (MPC OS 3.11.0.12).

**0.2.2**

* Sounds mode tile and Track Edit icon added. Sound, parameters and Q-Links unchanged.

**0.2.1**

* Skin only: the envelope sliders use fewer animation frames, so the skin image stays under the 16384 px size limit. Sound, parameters and programs unchanged.

**0.2.0**

* Centered Init, corrected the pan endpoints, and adjusted stereo reverb and rotary returns.
* Added Pan Sync, Pan Effects, and post-effects Balance and Output Width on FX > STEREO.
* Restored FX Morph, Dry Level across all routings, and the stored delay ratios from the ROM banks.
  Older exported MPC preset files can be refreshed by importing the EPROM pack again.

**0.1.6** (not run on an MPC yet)
* The menus open HyperNova's own lists. The MPC's menu overlay shows empty rows for a third-party plugin
  (MPC OS 3.10.1.12). This applies to all 24 menus.
* New parameter at the end: "Open List" (330 parameters). It shows which list is open. It is not part of a program or
  preset. The plugin closes the list after a selection, and when a project or preset loads.
* The menu arrows are drawn correctly.
* The sound engine, the other parameters, the Q-Links, the page backgrounds, your banks and your presets do not change.

**0.1.5** (tested on an MPC Key 61): larger value text.

**0.1.4**: new screen with six function keys; the oscillator modulation is on the MOD key, one matrix per page; keys
are next to their knobs. Sound, parameters, banks and presets do not change.

**0.1.3**: no more clicks (minimum envelope times, a level smoother per voice, a 5 ms fade for stolen voices); gentler
distortion; per-bank preset folders; ROM status text fits the MPC display; LFO speeds corrected (factory vibratos now
run at about 5 Hz).

**0.1.2**: programs from the MPC PRESET menu and the bank and prog keys; Drum 2 bank for drum voices 128-199; value text
centred.

**0.1.1**: imported banks are stored on the drive, so plugin updates keep them.

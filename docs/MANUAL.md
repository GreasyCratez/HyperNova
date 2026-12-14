# HyperNova manual

HyperNova is a polyphonic analogue-modelling synthesizer for Akai MPC standalone devices. Its engine and panel follow
the Supernova II (Supernova II-style). It can import the factory programs from your own Supernova II OS EPROM images.
HyperNova contains no ROM data.

Not affiliated with or endorsed by the makers of the original hardware.

## Contents

1. [Requirements](#requirements)
2. [Install](#install)
3. [Import your ROM](#import-your-rom)
4. [The screen](#the-screen)
5. [Pages and controls](#pages-and-controls)
6. [Programs](#programs)
7. [MIDI](#midi)
8. [Procedures](#procedures)
9. [Limits](#limits)
10. [CPU](#cpu)

## Requirements

* An MPC with MPC OS 3.10.1 or later.
* On the MPC: Preferences > Enhancements (Beta) > Enable Enhancements and External Plugin Support.
* For the factory programs: your own Supernova II OS EPROM images (the 1 MB `.bin` files, or a `.zip` that holds
  them). Without them, HyperNova has one program, "Init (import ROM)".
* HyperNova is an instrument. It does not run on the MPC Sample.

## Install

1. Copy the folder `GreasyCratez - VST - HyperNova` into a folder named `VST2 Plugins` at the root of an MPC drive.
   Or install HyperNova with the OpenMPC Plugin Manager.
2. Restart the MPC.
3. On a plugin track, select External VST Plugins > GreasyCratez > HyperNova.

One folder works on all MPC models, 32-bit and 64-bit.

To remove HyperNova, delete the folder. You can also delete `ROMs/HyperNova` and the preset folder (see
[Files outside the plugin folder](#files-outside-the-plugin-folder)).

## Import your ROM

Do this procedure one time.

1. Copy your EPROM images (`.zip`, or the 1 MB `.bin` files) to the MPC. Put them in one of these locations:
   * the `ROMs` folder on a drive,
   * the root of a drive,
   * the `ROM` folder inside the plugin folder.
2. Push PROGRAM three times to show the ROM page.
3. Turn **rom file** (Q-Link 1) to select the file.
4. Touch **import rom**.
5. Read the status. It shows the number of programs imported.

HyperNova identifies each image by the sum of its bytes. It reads these images:

| Image | Banks it fills |
|---|---|
| Keyboard OS 2.0 or Rack OS 2.0 | A-D (the OS 2.0 factory set) |
| Rack OS 1.3, Rack OS 1.5 or Keyboard OS 1.5 | E-H (the older OS 1.x set) |
| Each image | Drum and Drum 2 (the 200 drum voices) |

After the import, the EPROM files are not necessary. No data leaves the MPC.

### Files outside the plugin folder

The import writes these files on the drive that holds the plugin:

* `ROMs/HyperNova/banks.dat`: the imported banks. Plugin updates keep this file.
* `MPC Documents/Plugin Presets/Instruments/GreasyCratez - VST - HyperNova/`: one MPC preset file per program, in the
  folders `Bank A` to `Bank H` and `Drums`.

HyperNova writes nothing else outside its folder.

## The screen

HyperNova has six function keys. Push a key again to show its next page.

| Key | Pages |
|---|---|
| PROGRAM | PROGRAM, ARP, ROM |
| OSC | OSC 1, OSC 2, OSC 3, MIXER |
| MOD | MOD 1, MOD 2, MOD 3, MIX MOD |
| FILTER | FILTER, FLT MOD |
| LFOs, ENV | LFOs, ENV 1, ENV 2, ENV 3 |
| FX | DIST/EQ, CHORUS, DLY/REV, STEREO |

### Q-Links

The Q-Links control the knobs and sliders in banks of four. The MPC draws a frame around the bank that is live.

* On the PROGRAM, ARP, ROM, MIXER and ENV pages, a bank is a row, read from left to right.
* On the OSC, MOD, MIX MOD, FILTER, FLT MOD, LFOs and FX pages, a bank is a column, read from top to bottom.

In the tables below, "Bank 2, 3" means the third control of the second row bank. "Column 2, 3" means the third
control (from the top) of the second column bank.

Touch a control to move its bank to the Q-Links. Double-tap a knob to open the large editor.

In PROGRAM mode (track Q-Links), the 16 Q-Links are:

| Q-Links | Controls |
|---|---|
| 1-4 | filter frequency, resonance, overdrive, env 2 > frequency |
| 5-8 | envelope 1 attack, decay, sustain, release |
| 9-12 | envelope 2 attack, decay, sustain, release |
| 13-16 | portamento, chorus level, delay level, reverb level |

### Keys and menus

The oval keys and the menu boxes are touch controls. They are also parameters, so you can automate them and map
them to MIDI.

A menu box has a small arrow. Touch it to open its list over the page. Touch a name to select it. The list closes.
To close the list with no change, touch **close** or touch the dimmed page. Long lists show in columns: read down the
first column, then the next.

HyperNova draws these lists itself. The MPC's own menu shows empty rows for a third-party plugin (MPC OS 3.10.1.12).

## Pages and controls

The values are the values of the original instrument (0 to 127, or -64 to +63 for a bipolar control). 0 on a
bipolar modulation knob is no modulation.

### PROGRAM

| Control | Range | Q-Link | What it does |
|---|---|---|---|
| display | - | - | Shows the bank, number and name of the current program. |
| bank down / up | touch | - | Touch to go to the previous or next bank. |
| prog down / up | touch | - | Touch to go to the previous or next program in the bank. |
| volume | 0 to 127 | Bank 1, 1 | Sets the output level of the plugin. It is not part of a program. |
| prog level | 0 to 127 | Bank 1, 2 | Sets the level of the program. It is part of the program. |
| polyphony | 1 to 16 voices | Bank 1, 3 | Sets the maximum number of voices. Unison voices come from this number. |
| uni voices | 2, 3, 4, 5, 6, 7, 8 | Bank 1, 4 | Sets the number of voices per note when unison is on. |
| portamento | 0 to 127 | Bank 2, 1 | Sets the glide time between notes in mono (poly not lit). 0 is off. |
| uni detune | 0 to 127 | Bank 2, 2 | Sets the pitch spread of the unison voices. |
| vco drift | 0 to 127 | Bank 2, 3 | Adds a slow random pitch movement to each oscillator. |
| start phase | 0 to 127 | Bank 2, 4 | Sets the oscillator start phase at note on when osc mode is Percussive. |
| poly | Mono, Poly | - | Lit: polyphonic. Not lit: monophonic. |
| unison | Off, On | - | Lit: each note plays the number of voices set by uni voices. |
| drum one-shot | Off, On | - | Lit: notes play their envelopes to the end and ignore note off. |
| glide type | Normal to 12 Up (10 values) | - | Normal: every note glides. Auto: only legato notes glide. The other values start each note 2, 5, 7 or 12 semitones below (Down) or above (Up) and glide to it. |
| portamento type | Porta, Gliss | - | Porta glides smoothly. Gliss glides in semitone steps. |
| portamento curve | Linear, Exp | - | Linear: constant time. Exp: the glide slows near the target note. |
| poly mode | Mode 1, Mode 2 | - | Mode 1: a repeated note takes a new voice. Mode 2: a repeated note restarts the voice that already plays it. |
| osc mode | Percussive, Ensemble | - | Percussive: oscillators restart at each note (see start phase). Ensemble: they run free. |

Bank and Program are not on Q-Links: a Q-Link turn would load one program per step.

### ARP

| Control | Range | Q-Link | What it does |
|---|---|---|---|
| on | Off, On | - | Lit: the arpeggiator plays the held notes. |
| latch | Off, On | - | Lit: the arpeggio continues after you release the keys. A new chord replaces it. |
| key sync | Off, On | - | Lit: the pattern restarts at each new note. |
| direction | Up, Up Fill, Down, Down Fill, Played, Played Fill | - | The note order. Fill variants repeat the end notes. |
| octaves | 1, 2, 3, 4 | - | The number of octaves the arpeggio plays over. |
| rate | Off to 8BarD (35 values) | Bank 1, 1 | The step length as a note value, synchronised to the MPC tempo. |
| gate time | 0 to 127 | Bank 1, 2 | The note length of each step, from short (1) to almost the full step (127). 0 gives half a step. |
| tempo | 40 to 240 BPM | Bank 1, 3 | The tempo the arpeggiator uses when the MPC sends no tempo. |
| pattern bank | Mono, Poly, User | - | Stored with the program. Not used for the sound (see Limits). |
| velocity | Played, Full, Half, Pattern | - | Played: the key velocity. Full: 127. Half: 64. Pattern: the key velocity (the patterns are not used). |
| quantise | Off, Mode 1, Mode 2, Mode 3, Mode 4 | - | Stored with the program. Not used for the sound (see Limits). |
| latch type | Constant, Pattern | - | Stored with the program. |

### ROM

| Control | Range | Q-Link | What it does |
|---|---|---|---|
| rom file | 0 to 15 | Bank 1, 1 | Selects one of the EPROM files the plugin found on the MPC drives. |
| volume | 0 to 127 | Bank 1, 2 | The same control as volume on the PROGRAM page. |
| import rom | touch | - | Touch to import the factory programs from the selected file. |
| status | 0 to 15 | - | Shows the result of the last import, or the number of programs found. |

### OSC 1, OSC 2, OSC 3

The three pages are the same. Each page controls one oscillator (n = 1, 2 or 3).

| Control | Range | Q-Link | What it does |
|---|---|---|---|
| waveform | Square, Saw, Audio In1, Audio In2, Dbl Saw | - | Square (pulse), Saw or Dbl Saw. Audio In1 and Audio In2 are silent (an MPC instrument has no audio input). |
| octave | -2, -1, 0, +1, +2 | Column 1, 1 | Transposes the oscillator in octaves. |
| semitone | -12 to +12 (25 values) | Column 1, 2 | Transposes the oscillator in semitones. |
| cents | -64 to +63 | Column 1, 3 | Fine tunes the oscillator. |
| pitch track | 0 to 127 | Column 1, 4 | How much the pitch follows the keys. 127 is normal tracking. 0 is a fixed pitch. |
| level | 0 to 127 | Column 2, 1 | The oscillator level in the mixer (the same control as on the MIXER page). |
| width | -64 to +63 | Column 2, 2 | Square: the pulse width. Dbl Saw: the phase offset of the two saws. |
| hardness | 0 to 127 | Column 2, 3 | 127 is the full wave. Lower values make the wave softer, down to a sine. |
| sync | 0 to 127 | Column 3, 1 | The virtual sync amount. It adds the harmonics of a hard-synced oscillator without a second oscillator. |
| key follow | 0 to 127 | Column 3, 2 | How much the sync amount follows the keys. |
| skew | -64 to +63 | Column 3, 3 | Skews the synced wave cycle. |
| formant | 0 to 127 | Column 3, 4 | The formant width of the synced wave. |
| bend range | -12 to +12 (25 values) | Column 4, 1 | The pitch bend range in semitones. |
| wheel > lfo 1 | -64 to +63 | Column 4, 2 | How much the modulation wheel adds LFO 1 vibrato to the pitch. |
| AT > lfo 1 | -64 to +63 | Column 4, 3 | How much aftertouch adds LFO 1 vibrato to the pitch. |

### MIXER

| Control | Range | Q-Link | What it does |
|---|---|---|---|
| osc 1, osc 2, osc 3 | 0 to 127 | Bank 1, 1-3 | The level of each oscillator. |
| noise | 0 to 127 | Bank 1, 4 | The level of the noise source. |
| ring 1*3 | 0 to 127 | Bank 2, 1 | The level of the ring modulation of oscillators 1 and 3. With fm lit: the FM depth from osc 1 into osc 3. |
| ring 2*3 | 0 to 127 | Bank 2, 2 | The level of the ring modulation of oscillators 2 and 3. With fm lit: the FM depth from osc 2 into osc 3. |
| noise hardness | 0 to 127 | Bank 2, 3 | 127 is white noise. Lower values make the noise darker. |
| prog level | 0 to 127 | Bank 2, 4 | The same control as prog level on the PROGRAM page. |
| fm (under 1*3, 2*3, noise) | Off, On | - | Lit: the source above it frequency-modulates oscillator 3 instead of the ring modulation or noise level. |
| filter bypass | Off, On | - | Lit: the oscillators go past the filter. |

### MOD 1, MOD 2, MOD 3

Each page is the modulation matrix of one oscillator. Each knob sets how far a source moves a destination. All knobs have the range -64 to +63; 0 is no modulation.

| Source | pitch | width | sync | hardness | mix |
|---|---|---|---|---|---|
| lfo 1 | Column 1, 1 | Column 2, 1 | Column 3, 1 | Column 4, 1 | touch |
| lfo 2 | Column 1, 2 | Column 2, 2 | Column 3, 2 | Column 4, 2 | touch |
| env 2 | Column 1, 3 | Column 2, 3 | Column 3, 3 | Column 4, 3 | touch |
| env 3 | Column 1, 4 | Column 2, 4 | Column 3, 4 | Column 4, 4 | touch |
| wheel | touch | touch | touch | touch | touch |

The mix column modulates the oscillator level in the mixer.

### MIX MOD

The modulation of the noise and ring sources, in the same form as MOD 1-3 (range -64 to +63).

| Source | noise | ring 1*3 | ring 2*3 | noise hardness |
|---|---|---|---|---|
| lfo 1 | Column 1, 1 | Column 2, 1 | Column 3, 1 | Column 4, 1 |
| lfo 2 | Column 1, 2 | Column 2, 2 | Column 3, 2 | Column 4, 2 |
| env 2 | Column 1, 3 | Column 2, 3 | Column 3, 3 | Column 4, 3 |
| env 3 | Column 1, 4 | Column 2, 4 | Column 3, 4 | Column 4, 4 |
| wheel | touch | touch | touch | touch (0 to 127) |

### FILTER

| Control | Range | Q-Link | What it does |
|---|---|---|---|
| slope (12dB, 18dB, 24dB) | 12 dB, 18 dB, 24 dB | - | The filter slope of the LPF, BPF and HPF types. |
| type (low, band, high) | LPF to BPF+HPF (12 values) | - | LPF, BPF or HPF. |
| special | LPF to BPF+HPF (12 values) | - | The nine dual and resonant types: Res LPF, Res BPF, Res HPF, Notch, LPF+LPF, BPF+BPF, HPF+HPF, LPF+BPF, BPF+HPF. |
| frequency | 0 to 127 | Column 1, 1 | The cutoff frequency. |
| resonance | 0 to 127 | Column 1, 2 | The resonance. |
| overdrive | 0 to 127 | Column 1, 3 | The drive into the filter. |
| Q norm | 0 to 127 | Column 1, 4 | Keeps the level steady when the resonance is high. |
| tracking | 0 to 127 | Column 2, 1 | How much the cutoff follows the keys. 127 is full tracking. |
| width | 0 to 127 | Column 2, 2 | The distance between the two filters of a dual type. |
| od curve | -64 to +63 | Column 2, 3 | The shape of the overdrive curve. |
| prog level | 0 to 127 | Column 2, 4 | The same control as prog level on the PROGRAM page. |
| freq: lfo 1, lfo 2, env 2, env 3 | -64 to +63 | Column 3, 1-4 | How far each source moves the cutoff. |
| reso / width: lfo 1, lfo 2, env 2, env 3 | -64 to +63 | Column 4, 1-4 | How far each source moves the resonance (or the width of a dual type). |

### FLT MOD

All filter modulation on one page. All knobs have the range -64 to +63.

| Position | Column 1: freq | Column 2: reso / width | Column 3: freq | Column 4: reso / width |
|---|---|---|---|---|
| 1 | lfo 1 | lfo 1 | wheel | wheel |
| 2 | lfo 2 | lfo 2 | aftertouch | aftertouch |
| 3 | env 2 | env 2 | wheel > lfo 2 | wheel > lfo 2 |
| 4 | env 3 | env 3 | AT > lfo 2 | AT > lfo 2 |

wheel > lfo 2 and AT > lfo 2 set how much the wheel or aftertouch adds LFO 2 modulation.

### LFOs

The page has LFO 1 on the left and LFO 2 on the right.

| Control | Range | Q-Link | What it does |
|---|---|---|---|
| wave | Square, Saw, Triangle, S&H | - | Square, saw, triangle or sample and hold. |
| range | Slow, Normal, Fast | - | Slow (up to about 15 Hz), Normal (up to about 200 Hz) or Fast (up to about 3 kHz). |
| key sync | Freewheel, Keysync | - | Lit: the LFO restarts at each note. Not lit: it runs free. |
| delay once | Multi, Single | - | Lit: the delay starts only on the first note of a phrase (Single). Not lit: on every note (Multi). |
| clock sync: speed | Off to 8BarD (35 values) | - | Off, or a note value: the LFO rate follows the MPC tempo. |
| clock sync: delay | Off to 8BarD (35 values) | - | Off, or a note value: the delay time follows the MPC tempo. |
| delay mode | Fade In, Fade Out, Gate | - | Fade In, Fade Out or Gate: how the LFO behaves during the delay. |
| speed | 0 to 127 | Column 1 (LFO 1) or 3 (LFO 2), 1 | The LFO rate inside the selected range. |
| delay | 0 to 127 | Column 1 or 3, 2 | The time from note on to the start of the LFO. |
| offset | 0 to 127 | Column 1 or 3, 3 | Moves the LFO wave up so that it is no longer centred on zero. |
| slew | 0 to 127 | Column 1 or 3, 4 | Smooths the corners of the wave. |
| env 3 | -64 to +63 | Column 2 or 4, 1 | How far envelope 3 changes the LFO speed. |
| wheel | -64 to +63 | Column 2 or 4, 2 | How far the modulation wheel changes the LFO speed. |
| aftertouch | -64 to +63 | Column 2 or 4, 3 | How far aftertouch changes the LFO speed. |

### ENV 1, ENV 2, ENV 3

Envelope 1 is the amplifier envelope. Envelopes 2 and 3 are modulation sources (set their amounts on MOD 1-3, MIX MOD, FILTER and FLT MOD).

| Control | Range | Q-Link | What it does |
|---|---|---|---|
| multi trigger | Off, On | - | Lit: each new note restarts the envelope. Not lit: legato notes continue it. |
| attack, decay, sustain, release | 0 to 127 | Bank 1, 1-4 | The four envelope stages (sliders). |
| delay (ENV 2, 3) | 0 to 127 | Bank 2, 1 | The time from note on to the start of the attack. |
| velocity | -64 to +63 | ENV 1: Bank 2, 1. ENV 2, 3: Bank 2, 2 | How much the key velocity changes the envelope level. |
| key track | -64 to +63 | ENV 1: Bank 2, 2. ENV 2, 3: Bank 2, 3 | How much the keys change the envelope times. |
| wheel (ENV 1) | -64 to +63 | Bank 2, 3 | How much the modulation wheel changes the level. |
| aftertouch (ENV 1) | -64 to +63 | Bank 2, 4 | How much aftertouch changes the level. |
| AD repeat | 0 to 127 | ENV 1: Bank 3, 3. ENV 2, 3: Bank 2, 4 | Repeats the attack and decay stages. 0 is off. |
| sustain rate | -64 to +63 | Bank 3, 1 | Makes the sustain level fall (negative) or rise (positive) while the key is held. |
| sustain time | 0 to 127 | Bank 3, 2 | The time the sustain stage lasts. 127 is as long as the key is held. |
| prog level (ENV 1) | 0 to 127 | Bank 3, 4 | The same control as prog level on the PROGRAM page. |
| level track | -64 to +63 | ENV 1: Bank 4, 1. ENV 2, 3: Bank 3, 3 | How much the envelope level changes above and below the level note. |
| level note | C-2 to G8 | ENV 1: Bank 4, 2. ENV 2, 3: Bank 3, 4 | The centre note for level track. |
| volume (ENV 1) | 0 to 127 | Bank 4, 3 | The same control as volume on the PROGRAM page. |

### DIST/EQ

| Control | Range | Q-Link | What it does |
|---|---|---|---|
| bypass | Off, On | - | Lit: all effects are off. |
| config (routing) | D+R+C to [D+R]>C (19 values) | - | The order of delay (D), reverb (R) and chorus (C). + is parallel, > is in series. |
| comb clock sync | Off to 8BarD (35 values) | - | Off, or a note value: the comb LFO follows the MPC tempo. |
| level | 0 to 127 | Column 1, 1 | The distortion amount. |
| wheel | -64 to +63 | Column 1, 2 | How far the modulation wheel changes the distortion. |
| curve | -64 to +63 | Column 1, 3 | The shape of the distortion curve. |
| gain comp | -64 to +63 | Column 1, 4 | Lowers the level as the distortion increases. |
| bass | -64 to +63 | Column 2, 1 | Cuts or boosts the low frequencies. |
| treble | -64 to +63 | Column 2, 2 | Cuts or boosts the high frequencies. |
| pan | -64 to +63 | Column 2, 3 | The stereo position. |
| dry level | 0 to 127 | Column 2, 4 | The level of the signal that goes past the delay, reverb and chorus. |
| frequency | 0 to 127 | Column 3, 1 | The comb filter frequency. |
| boost | -64 to +63 | Column 3, 2 | The comb filter amount. 0 is off. |
| speed | 0 to 127 | Column 3, 3 | The rate of the comb filter LFO. |
| depth | -64 to +63 | Column 3, 4 | How far the comb LFO moves the frequency. |
| spread | -64 to +63 | Column 4, 1 | The stereo spread of the two comb filters. |
| boost wheel | -64 to +63 | Column 4, 2 | How far the modulation wheel changes the boost. |
| freq wheel | -64 to +63 | Column 4, 3 | How far the modulation wheel changes the frequency. |
| dist output | 0 to 127 | Column 4, 4 | The output level of the distortion. |

### CHORUS

| Control | Range | Q-Link | What it does |
|---|---|---|---|
| type | Phaser, Chorus/Flg, Quad Chorus, Ensemble, Rotary | - | Phaser, Chorus/Flanger, Quad Chorus, Ensemble or Rotary. |
| pan type | Autopan, Tremolo, L-R, R-L | - | Autopan, Tremolo, L - R or R - L. |
| chorus clock sync | Off to 8BarD (35 values) | - | Off, or a note value: the chorus rate follows the MPC tempo. |
| wheel mode | FX Amount, Threshold | - | FX Amount: the wheel sets the level. Threshold: above the wheel knob value, the rotary speed changes to speed 2. |
| level | 0 to 127 | Column 1, 1 | The chorus level. |
| speed | 0 to 127 | Column 1, 2 | The chorus rate. |
| depth | 0 to 127 | Column 1, 3 | The chorus depth. |
| feedback | -64 to +63 | Column 1, 4 | The feedback amount (flanger and phaser sound). |
| delay | 0 to 127 | Column 2, 1 | The base delay time of the chorus. |
| lfo wave | -64 to +63 | Column 2, 2 | The shape of the chorus LFO. |
| width | 0 to 127 | Column 2, 3 | The stereo width. |
| wheel | -64 to +63 | Column 2, 4 | How far the modulation wheel changes the chorus (see wheel mode). |
| speed 2 | 0 to 127 | Column 3, 1 | The second rotary speed. |
| inertia | 0 to 127 | Column 3, 2 | How slowly the rotary changes between speeds. |
| pan speed | 0 to 127 | Column 3, 3 | The rate of the pan or tremolo effect. |
| pan depth | 0 to 127 | Column 3, 4 | The depth of the pan or tremolo effect. 0 is off. |

### DLY/REV

| Control | Range | Q-Link | What it does |
|---|---|---|---|
| bypass | Off, On | - | The same control as on DIST/EQ. |
| config (routing) | D+R+C to [D+R]>C (19 values) | - | The same control as on DIST/EQ. |
| clock sync | Off to 8BarD (35 values) | - | Off, or a note value: the delay time follows the MPC tempo. |
| left : right ratio | 1:1 to Off:1 (13 values) | - | The ratio of the left and right delay times. |
| type | Gated Rev to Lg Plate 2 (16 values) | - | Four gated types and twelve rooms and plates. |
| early reflections | 0, 1, 2, 3, 4, 5, 6, 7 | - | The early reflection pattern. |
| level | 0 to 127 | Column 1, 1 | The delay level. |
| time | 0 to 127 | Column 1, 2 | The delay time when clock sync is Off. |
| feedback | 0 to 127 | Column 1, 3 | The number of repeats. |
| hf damp | 0 to 127 | Column 1, 4 | Makes each repeat darker. |
| width | 0 to 127 | Column 2, 1 | The stereo width of the delay. |
| wheel | -64 to +63 | Column 2, 2 | How far the modulation wheel changes the delay level. |
| dry level | 0 to 127 | Column 2, 3 | The same control as on DIST/EQ. |
| level | 0 to 127 | Column 3, 1 | The reverb level. |
| decay | 0 to 127 | Column 3, 2 | The reverb time. |
| hf damp | 0 to 127 | Column 3, 3 | Makes the reverb darker. |
| wheel | -64 to +63 | Column 3, 4 | How far the modulation wheel changes the reverb level. |

### STEREO

| Control | Range | Q-Link | What it does |
|---|---|---|---|
| pan | −64 to +63 | Column 1, 1 | Pans the dry signal. A value of 0 is center. |
| pan speed | 0 to 127 | Column 1, 2 | Sets the free-running pan or tremolo rate. |
| pan depth | 0 to 127 | Column 1, 3 | Sets the amount of autopan or tremolo. |
| pan sync | Off to 8BarD | - | Locks the pan or tremolo rate to the MPC tempo. |
| FX morph | 0 to 127 | Column 2, 1 | Moves from parallel sends at 0 to the selected routing at 127. |
| dry level | 0 to 127 | Column 2, 2 | Sets the direct synth level. At 0 only the effects are heard. |
| balance | −64 to +63 | Column 3, 1 | Trims either side of the final mix. |
| output width | 0% to 200% | Column 3, 2 | Folds the final mix to mono at 0%, passes its existing width at 100%, and widens it above 100%. |
| pan effects | Off, On | - | On folds the effect returns to mono before panning them with the dry signal. Off keeps the returns stereo. |

Balance and Output Width are instance settings and stay in place when you change programs. Imported programs retain
their stored pan and use Pan Sync Off and Pan Effects Off until you edit them. The Bank and Program controls read
the updated Delay Ratio directly from the stored ROM banks. To refresh older exported MPC presets with the restored
ratios, import your EPROM pack again. The importer rewrites its factory preset files.

## Programs

| Bank | Programs | Source |
|---|---|---|
| A, B, C, D | 128 each | OS 2.0 image |
| E, F, G, H | 128 each | OS 1.x image |
| Drum | 128 | drum voices 0-127 |
| Drum 2 | 72 | drum voices 128-199 |

Without an import, the only program is "Init (import ROM)".

There are three ways to select a program:

* On the PROGRAM page, touch the **bank** and **prog** arrow keys. Each touch moves one bank or one program.
* Use the MPC's PRESET menu. It shows only the first 128 programs (bank A).
* Use the preset browser (the folder icon at the top of the plugin screen). It shows all the imported banks.

A preset file holds only the sound. When you load one, Volume and Polyphony do not change.

If automation or the data wheel changes Bank or Program, the program loads when the value stops changing.

## MIDI

HyperNova uses the Supernova II MIDI CC map. A controller or an MPC MIDI track that sends these CCs changes the same
controls. Examples:

| CC | Control |
|---|---|
| 105 | filter frequency |
| 106 | filter resonance |
| 108, 109, 110, 111 | envelope 1 attack, decay, sustain, release |

The modulation wheel and aftertouch are modulation sources (see the MOD, FLT MOD, LFOs and ENV pages). Pitch bend
uses the bend range of each oscillator (OSC pages).

## Procedures

### Let the filter follow the keys

A program with filter tracking at 0 keeps its cutoff fixed. With a low frequency, high notes then become quiet.

1. Push FILTER.
2. Turn **tracking** (Column 2, 1) up.

### Make a squashed program clean

Some factory programs are much louder than others. A soft limiter keeps the output below full scale.

1. Push PROGRAM.
2. Turn **prog level** (Bank 1, 2) down.
3. If the sound is still squashed, turn **volume** (Bank 1, 1) down.

### Lower the CPU load

1. Push PROGRAM.
2. Turn **polyphony** (Bank 1, 3) down.
3. If you use unison, turn **uni voices** (Bank 1, 4) down. Unison voices come from the polyphony.

### Play an arpeggio in time with the MPC

1. Push PROGRAM two times to show the ARP page.
2. Touch **on**.
3. Turn **rate** (Bank 1, 1) to the note value.
4. Play and hold a chord.
5. To keep the arpeggio after you release the keys, touch **latch**.

## Limits

* The engine is new code written from the published description of the original. Programs load with the exact
  stored values, but the curves and scales are set by ear. The sound is close to the original, not identical. Nobody
  compared it with the hardware.
* Not modelled: the vocoder and the audio inputs (an MPC instrument has no audio input, so Audio In1 and Audio In2
  are silent), 8-part performances (use MPC tracks), the arpeggiator's ROM rhythm patterns (every step
  plays; pattern bank and the pattern number are kept with the program but not used), arpeggiator quantise,
  footswitch and pedal options, favourites.
* About a dozen stored values are decoded by inference, not from a firmware table: the FM noise switch, LFO delay sync
  and delay mode, poly mode, osc mode, arpeggiator pattern and gate, chorus sync and the OS 2.0 effects extras. The
  chorus type is not stored where it was found, so the import selects it from the program name. See
  [ROM-FORMAT.md](ROM-FORMAT.md).

## CPU

Measured on a desktop computer (x86): 8 voices with three oscillators and a dual filter use about 1.6-2 % of one core;
all effects use about 0.3 %. This is about twice the load of DualBank, which runs well on an MPC Key 61. The CPU load on
the MPC is not measured. If the MPC cannot keep up, lower **polyphony** (default 8, maximum 16).

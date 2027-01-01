# Short labels: what each one means

On 28 Nov 2026 the app's wording was cut back to the short labels a sound desk uses, and most
of the on-screen tips were taken away, to leave more room for the controls (Tom's ask). Nothing
about the sound changed, and no preset, song or mixer file changed: only the words on screen.

This page is the key. The older test steps in the README and the other guides were written
before the change and may still use a long name; look it up here. A set-up manual for a new
user (the blank-slate starter) can be built from this page.

## Copies of real gear: the original's own words

Tom, 27 Dec 2026: an effect that copies a real piece of gear uses **the same words the original has on its panel**,
even where a sound desk would say it another way, so that the original's own manual works as a guide to ours. Short
forms are fine where the panel has no room (Mode Enh for Mode Enhancement), and the full word goes in this page. Only
where the copy does something the original never could (Freeze, Width, a Mix knob on a unit that was only ever an
echo return) does it use the desk words above. When building a copy, find the original's manual first and take the
names and ranges from it; say in `docs/effects.md` where the manual is and what of the original was left out. The
maker's name and model number still never go in the repository (`Gear names.txt` only).

**What the copy adds goes under the face** (Tom, 27 Dec 2026, first on the compressors): a control the original never had
(our SC HPF, a Mix knob, Attack and Release on a unit whose own timing was fixed, the channel compressor's Key) is not
squeezed onto the copy's panel. It sits as a plain knob on a dark strip under the face (`add` in a `FACES` entry,
`remote/gear.js`), so the face stays the original's own and the strip shows at a glance what is ours.

**The compact pedals** (`bd`, `chorus`, `flanger`, `vibrato`, `tremolo`, `gate`, `eq`; 30 Dec 2026, Tom: "a much better match")
carry the words the late-1980s boxes print. The vibrato has the original's **Rate**, **Depth** and **Rise Time** (new that day:
how long the wobble takes to grow after the pedal is switched on, 0 to 5 s; the original goes from 0.15 to 5 s, and 0, ours, is
the vibrato of every build before, at full depth at once). **Rate** now runs 0.5 to 15 Hz: the original's is 2 to 15, and ours
still goes slower. **Circuit** (ours, on the strip under the face) picks the pedal worked out from its published figures, or, off,
the first vibrato exactly as it always sounded (`docs/effects.md`, "The vibrato, from the pedal's own figures"). The original's
**Mode** switch (Unlatch, Bypass, Latch: how its foot switch behaves) is not copied: Latch is the slot's on/off switch, Bypass is
the slot off, and Unlatch would need a new "on while held" switch job. The noise gate has **Threshold** and **Decay** with **MIN** and **MAX** at their ends, the red
**REDUCTION** lamp (lit while it is turning the sound down) and **CHECK/MUTE** over its foot lamp; its **Depth** (how far down it
turns) is on the strip under the face, because the original has no such knob, and the original's **Mode** (Reduction or Mute) is
not copied: its "off still reduces" half cannot work through the rig's on and off switch.

**The gold overdrive from its circuit** (`horseman`, 29 Dec 2026; `docs/effects.md`, "The gold overdrive, from the circuit")
has the pedal's own **Gain**, **Treble** and **Output**, 0 to 10 as its knobs are marked. Nothing of ours is on it.

**The round fuzz from its circuit** (`facefuzz`, 30 Dec 2026; `docs/effects.md`, "The round fuzz, from the circuit")
has the pedal's own two knobs, **Fuzz** and **Volume**, 0 to 10. Nothing of ours is on it; only how the Fuzz knob is
spread over its turn is ours (the same 3 dB of gain for each number; 0 and 10 are the pedal's own).

**The blue overdrive from its circuit** (`bluescircuit`, 30 Dec 2026; `docs/effects.md`, "The blue overdrive, from the circuit")
has the pedal's own three knobs in the panel's order, **Level**, **Tone** and **Gain**, 0 to 10. Nothing of ours is on it.

**Circuit** on the green overdrive's strip (`ts`, 30 Dec 2026; `docs/effects.md`, "The green overdrive's tone stage,
from the circuit"): a switch. On, the Tone knob works the pedal's own tone circuit; off, the tone stage of the first
copy, which is how every saved sound has it.

**Circuit** on the FET limiter's strip (`comp`, 30 Dec 2026; `docs/effects.md`, "The FET limiter, from the circuit"):
a switch. On, the compressor is the real unit's gain reduction loop worked out from its circuit; off, the compressor of
every build before, which is what every saved preset and song still plays. One added new starts with it on.

**The photocell vibe from its circuit** (`lampvibe`, 29 Dec 2026; `docs/effects.md`, "The photocell vibe, from the circuit")
has the unit's own **Volume** and **Intensity** (both 0 to 10, as its knobs are marked), its **Chorus / Vibrato** switch
and **Speed** (the unit's foot pedal, shown in Hz, 0.5 to 7.6; on the strip, since the face is the console alone). Nothing of ours is on it.
Its face also prints, only as pictures of the panel, the console's other words: **Instruments** (its two inputs, 1 and 2),
**Output**, **Foot Control** (the socket for the foot pedal), **Power Sw.** and **On**.

**Printed only, on the round fuzz and the green overdrive** (30 Dec 2026): **In** and **Out** on the fuzz's hump, **Output** and
**Input** on the green overdrive's frame, as the originals print them. They are pictures: nothing to press.

**The wah from its circuit** (`circuitwah`, 30 Dec 2026; `docs/effects.md`, "The wah, from the circuit"). The real pedal
has a rocker and no knobs, so the face has only the rocker (**Toe**); since 30 Dec 2026 the face is drawn as the pedal the
**Model** switch picks (**Classic**, **Sixties**), and Model sits first on the strip with everything else that is ours: **Q** (the resistor across the coil, in kilohms: bigger is a
sharper peak; 33 is the pedal's own), **Range** (the sweep capacitor, in nanofarads: bigger is a lower sweep; 10 is the
pedal's own), **Heel Stop** and **Toe Stop** (where on the pot's track the rocker's two ends are), **Gear** (the rack
moved along the pot, plus toward the bright end), **Taper** (the pot's law: 15 an audio pot, 50 a straight-line one),
**Glide** and **Level**.

**The valve combo with the bright channel** (amp face `amp.topboost`, 30 Dec 2026; `docs/remote.md`, "Each amp capture drawn as its
own gear") prints its panel's own words: **TOP BOOST Volume** is how hard the capture is hit (the amp's Input setting, in dB) and
**MASTER Volume** its level after (the amp's Output). **Power** switches the amp on and off. Tone Cut, Depth, Speed, Level, Bass,
Treble, the Normal channel's Volume and **Standby** are printed only, so the panel looks like the real one: a capture holds its tone
controls where they were when it was made, and they turn nothing. *Since 30 Dec 2026 **Bass** and **Treble** turn: they are the amp's
tone knobs below.*

**The amp's tone knobs** (30 Dec 2026, Tom: "kind of like adjusting the EQ on a real amp"): **Bass**, **Middle**, **Treble** and
**Presence** on an amp face are an EQ between the capture and its cab, 5 = flat (the capture exactly as it was made). Bass a shelf at
110 Hz, Middle a bell at 650 Hz, Treble a shelf at 2.6 kHz (each about 12 dB from 0 to 10), Presence a shelf at 5 kHz (8 dB). Each
face shows the knobs its real panel has (the blackface Volume, Treble, Bass, Master; the Top Boost Bass and Treble; the two big British heads
all four). **They are kept per capture, not per song**: set once, they come back whenever the amp switch or a song picks that capture
(Tom's file `Amp models/Amp tones.txt`). For one song's colour use an EQ pedal in the chain.

**The two big British heads** (amp faces `amp.dualreverb` and `amp.fourchannel`, 30 Dec 2026) print their panels' own words: on the dual reverb head
**Lead Gain** (Preamp Ch B) is how hard the capture is hit and **Volume** (Master Ch B) its level after; on the four-channel head the OD1 row (or the
OD2 row for an OD2 capture) has **Gain** and **Volume** the same way. **Power** is the on switch; every other knob, button and jack is
printed only. The maker's logo is drawn from Tom's own folder (`docs/remote.md`, "The makers' logos").

**The bass head** (amp face `amp.head`; its tone controls 1 Jan 2027, Tom: "building the EQ into the amp"; `docs/effects.md`, "The bass head's
own tone controls") prints its panel's words, left to right: **Gain** (how hard the capture is hit, the amp's Input), **Ultra Hi** (a button: 9 dB
up at 8 kHz), **Ultra Lo** (a button: 2 dB up at 40 Hz and 10 dB down at 500 Hz, the scooped sound), **Bass** (12 dB either way at 40 Hz),
**Midrange** (10 dB up or 20 dB down at the Frequency switch's place), **Frequency** (five places: 220, 450, 800, 1.6k, 3k), **Treble** (15 dB
up or 20 dB down at 4 kHz) and **Master** (its level after, the amp's Output). Knobs at 5 are flat, as on the real head. Like the tone knobs
above they are **kept per capture** in `Amp tones.txt`, not per song. Nothing of ours is on it.

**The two studio equalisers** (28 Dec 2026; `docs/effects.md`, "The two studio equalisers") keep their panels' own words:

| On the face | Means |
| --- | --- |
| **BOOST**, **ATTEN** (left pair) | The passive program equaliser's low shelf: boost and cut, both at the frequency **CPS** picks. Dials 0 to 10. |
| **CPS** | Cycles per second, the old word for Hz: 20, 30, 60 or 100. |
| **BOOST**, **BANDWIDTH**, **KCS** | Its high bell: how much, how wide (0 SHARP to 10 BROAD), and where, in thousands of cycles a second (kHz): 3, 4, 5, 8, 10, 12, 16. |
| **ATTEN**, **ATTEN SEL** (right) | Its high shelf cut, and where that cut starts: 5, 10 or 20 (kHz). |
| **IN** (the small metal switch) | Up, the equaliser is in the path; down, out of it. The valve stage and transformers stay in, as on the unit. |
| **LINE** (red knob) | The console equaliser's sensitivity switch, in 5 dB steps: toward -20 is more gain into its amplifiers. |
| The three symbols over its grey knobs | Its three bands, drawn as the module draws them and not written: a line that opens to the right is the **high** shelf, a ring on a line is the **mid** bell (ring switch in **KHz**), a line that opens to the left is the **low** shelf (ring switch in **Hz**). Each grey knob has its 0 at the bottom, **+** up the left side and **-** up the right, as on the module. Mid and low have the gain knob in the middle and the frequency switch as the silver ring round it; **OFF** is on the ring, at the right. |
| The corner symbol (blue knob) | Its high-pass filter, in Hz: OFF, 50, 80, 160, 300. |
| **EQL** (ivory key) | The console equaliser in or out. The key glows amber when it is in. |
| **PHASE** (ivory key) | Turns the signal upside down. Amber when it is turned. |
| The round metal button at its end | Ours, standing where the module has its release button: the whole block on or off (its small lamp is red when on). |
| **Drive** (strip) | Ours: how hard the program equaliser's valve stage is driven; the level stays put. |
| **Auto** (strip) | Ours: the console equaliser's level stays put as the red knob is turned, so the knob is colour only. Off, the knob is also a gain, as on the unit. |
| **Out** (strip) | Ours: an output trim. |
| **Curve**, **Console**, **Program** | The three kinds of EQ a channel's EQ place can hold (`docs/mixer.md`, "Three kinds of channel EQ"). |

**The de-esser** (30 Dec 2026, the classic studio module, from its manual; `docs/effects.md`, "The de-esser, from the manual"):

| On the face | Means |
| --- | --- |
| **GAIN REDUCTION dB** | The ten red lamps down the left: how far it is turning the voice down right now (1, 2, 3, 4, 6, 8, 10, 12, 15, 20 dB). They flash with each s. |
| **IN** | The round button and its red lamp: the de-esser in (lamp lit) or out. |
| **MODE** | The round button: out is Normal (the whole voice is turned down on an s, the one for voices); in, its lamp **HF ONLY** lit, only the highs over Frequency are turned down. |
| **FREQUENCY** | The yellow knob, 800Hz to 8KHz: where the highs it listens to (and, in HF ONLY, turns down) begin. 2.5K at twelve o'clock is the manual's start for a voice. |
| **RANGE** | The black knob, 0dB to 20dB: the most it will turn down. **NORM** (5 dB) is the manual's starting point; it has no threshold, so Range is also how readily it acts. |

**The source enhancer** (28 Dec 2026, from the unit's manual; `docs/effects.md`, "The source enhancer, from the manual"):

| On the face | Means |
| --- | --- |
| **Threshold** | Printed -18 to +12, in dBu as on the unit (-3 at twelve o'clock). We read 0 dBFS as +24 dBu, so -18 dBu is -42 dBFS. Under it the channel is turned down. |
| **Depth** | Printed 0 to -20: how far it turns the channel down under Threshold (-10 at twelve o'clock). 0 does nothing. |
| **Time Constant** | A to F, fast to slow: the detector's own time, as the unit's specification gives it (RMS: 50 ms, 100 ms, 200 ms, 750 ms, 1.5 s, 3 s, up and down alike; Peak: up in 20 ms, down in 20 ms, 200 ms, 1 s, 2 s, 5 s, 30 s). |
| **RMS / Peak** | The unit's lit button: RMS (out) listens to the average, Peak (lit) to the sharpest sounds and opens faster. |
| **Active** | The green lamp: lit while the sound is over Threshold. Set Threshold so it is lit on words and dark between them. |
| **SC Filter** (strip) | Ours: the detector hears only the voice's part of the sound (about 150 Hz to 5 kHz), so a kick by the microphone opens it less. Off, as on the unit. |

## Words used everywhere

| Label | Means |
| --- | --- |
| **HPF** | High-pass filter: the low cut. At 20 Hz it is off. |
| **LPF** | Low-pass filter: the high cut. At 20 kHz it is off. |
| **Freq** | Frequency, where a band sits. Was "... at". |
| **Gain** | Boost or cut of a band, in dB. |
| **Q** | How narrow a band is. A higher number is narrower. Was "width". |
| **LS**, **HS** | Low shelf, high shelf. |
| **SAT** | The saturator (`docs/effects.md`, "The saturator"). |
| **X-Over** | Crossover: the frequency where one band of the saturator ends and the next begins. |
| **Trans**, **Solid** | Saturator types: transformer, solid-state (transistor). |
| **Ge**, **Si** | Germanium, silicon: kinds of transistor or diode. |
| **Dyn** | Dynamics on the saturator: right puts the punch back, left thickens. |
| **Thump**, **Steep**, **Punish**, **Auto** | Saturator switches: a bass bump at the Low Cut; a sharper High Cut; 20 dB more drive; steady level as Drive goes up. |
| **IPS** | Inches per second: tape speed. |
| **B1** to **B6** | The six sweepable bands of the mixer EQ (B5 and B6 added 7 Dec 2026). Was "Band 1" to "Band 4". With Q fully up a band is a notch. |
| **LF**, **LMF**, **HMF**, **HF** | The low, low-mid, high-mid and high bands of the Channel EQ. |
| **N1** to **N6** | The six notch filters. "N1 Cut" is how deep notch 1 is. Off the screens since 7 Dec 2026 (an EQ band does it); shown only for a venue saved with notch cuts. |
| **Thresh** | Threshold. |
| **Makeup** | Make-up gain after a compressor. |
| **Knee** | 0 dB is a hard knee. |
| **SC HPF** | Side-chain high-pass, on every compressor: a low cut on what the compressor listens to, never on the sound. Fully down is **Off**. Was "Ignore bass below" on the bus compressor. |
| **Direct** | On a channel's Input page: its festival direct out, the channel alone (after its effects and Trim, with its loops, no mixer) on one of Out 1 to Out 4 or an in-ear jack side, for a sound crew. **Off** is none. "Off: Direct" on an In-ears page: a direct is on its jack. `docs/mixer.md`, "Festival direct outs". |
| **Colour** | On a channel's Input page, beside Name: the colour the channel strip is drawn in on every screen. **Auto** is the colour of its sound (the effects chain on its socket, the duo partner green), as every channel starts. Saved with the act; changes nothing that is heard. `docs/mixer.md`, "A channel's colour". |
| **Key** | On a channel's Compressor: the other channel it listens to in place of its own (the stomp ducking the bass). **Off** is an ordinary compressor. **Post looper** beside it: with a key it works after the looper, so loops are ducked too. |
| **DI**, **AMP**, **DRY** | On the pedalboard, the two lanes of a split (27 Dec 2026): **DI** is the side from Split to Amp side, **AMP** the side from Amp side to Join, **DRY** the sound as it reached Split when there is no Amp side. A lane drawn faint, its wire dashed, is not heard (Join off, or Blend at the other end). |
| **SPLIT**, **JOIN** | The fork and the blend at each end of a split on the pedalboard; **JOIN** shows DI and AMP as the share of each in the blend. On Join's page, the **DI** and **AMP** marks are the two ends of **Blend**. |
| **Gain**, **Master**, **Drive**, **Level**, **Volume** | The amp's two settings (Input and Output) as each capture's gear names them: a bass head's Gain and Master, a DI box's Drive and Level, a flip-top's Volume and Master, a combo's Volume and Master. Only the words change. |
| **Detect** | What the source enhancer measured: RMS or peak. Was "Listens to"; since 28 Dec 2026 the face says **RMS / Peak**, as the unit. |
| **Fdbk** | Feedback of a delay. Was "Repeats". |
| **Sync**, **Div** | A delay follows the tempo, and the note value it plays. Was "Follow tempo" and "Note value". |
| **Glide** | How long the wah or whammy takes to travel heel to toe. Was "Sweep time" and "Bend time". |
| **Pre**, **Post** | Before or after something. On the EQ's RTA row: the sound before or after the EQ. |
| **RTA** | The live picture of the sound behind the EQ curve. |
| **Peak** (RTA row) | Adds a faint amber line that holds the highest the live picture has been for a moment. (The **Fast** and **Slow** chips left on 16 Dec 2026: both are now drawn together, Slow as the filled shape and Fast as the bright line.) |
| **Point** | On the Mixer tab's EQ curve: which of the eight points the Freq, Gain and Q sliders beside the graph belong to. |
| **HP**, **LP**, **L**, **H**, **1** to **4** | The marks on the EQ curve's points: HPF, LPF, low shelf, high shelf and bands B1 to B4. |
| **Flat** | Puts the whole EQ back to no boost or cut. On the Mixer tab it acts on the second press. |
| **Full**, **Close** | On the phone or tablet's EQ curve: **Full** pops that EQ out to fill the whole screen (for walking the room at soundcheck); **Close** (or Escape on a keyboard) puts it back. |
| **Lock** | On the Mixer tab: locks every control while the sound carries on (stands in for pushing ENC 1 and the Adjust encoder together for 2 seconds). The locked screen's **Hold to unlock** is a button held for 2 seconds. |
| **To do**, **Pass**, **Fail**, **Look** | On the Board check (Rig screen): a part not tested yet, one that works, one that does not, and one that works with something worth a look (a contact that bounces, a supply that sags). |
| **FX** | Effects. On the mixer: its reverbs and delays (the effect slots). |
| **Mon** | A monitor output. |
| **IEM** | In-ear monitors. On a monitor's page, **Type: IEM** means that monitor is in-ears, not a wedge. On a channel, **IEM** says which singer's in-ears it is an in-ear channel for (Off = an ordinary channel). Over a fader, **IEM 1** or **IEM Tom** (teal) marks an in-ear channel: its fader is its send into that singer's in-ears, not a main fader. |
| **Knob** | On a monitor's Level page, while its in-ears are on a socket: what the board's MON knob for that monitor turns and mutes. **Wedge** = the monitor itself; **IEM** = its in-ears (In-ears 1 or 2). Changes nothing that is heard. |
| **IEM ch** | An in-ear channel. On a monitor's page, **IEM ch 8** switches that in-ear channel on or off (one that is off is not drawn on the faders). Beside an ordinary channel's monitor send it means the send is taken over by that channel. |
| **Fill** | A fill speaker output (Fill 1, Fill 2): a delay speaker at the back, or an aux or sub send. |
| **Feed** | Where a fill or a monitor gets its sound: **Main mix** (the main mix's balance as front of house gets it; a fill's delayed) or **Own sends** (each channel sends to it, an aux). A monitor starts on Own sends. |
| **Dist** | A speaker delay as a distance, in metres, from the main speakers (about 2.9 ms a metre; on a fill 2 ms more, so the band still leads). On the phone, tablet and board it is the metres in the **Delay** knob's readout; on the laptop's Mixer tab it is a control of its own. |
| **Rev** | An in-ear channel's own reverb: the **Rev** switch turns it on, the **Rev** knob sets how much (0 to 100, the steel plate's Mix) and **Decay** beside it how long it rings, in seconds. Heard only in that singer's in-ears. |
| **Decay** | How long a reverb rings. |
| **aux**, **fill** (under an output's fader on the phone) | That fill is on its own sends, or follows the main mix. |
| **PC** | The program change number Songbook Pro sends to load a song. 0 means none. |
| **DSP** | How much of its time the computer is using for the sound. |
| **GR** | Gain reduction: how much the compressors are turning a channel down. |
| **L**, **R**, **C** | Left, right, centre (a pan of L30 is 30% left). |
| **ENC 5** | The venue knob on the board, and the buttons that stand in for it. |
| **\*** after a preset's name | It has been changed since it was loaded. |

## On the lid: the knobs (6 Dec 2026)

Engraved under each knob in three lines (Tom's pick, 6 Dec 2026): the **name** in 4 mm letters is what a turn does, a
**dot** in front of a word is what a push does, and a word in a **box** is what a one-second hold does (3 mm letters).
What each does in full: `docs/bench-test.md`, "What the knobs do".

| Knob | Name (turn) | Dot (push) | Box (hold) |
|---|---|---|---|
| ENC 1 | **FOH**: the FOH fader, over the main mix and both fills (was MAIN until 10 Dec 2026) | **MUTE**: the FOH mute | **LOCK +ADJ**: held with ADJUST for 2 seconds, the carry lock |
| ENC 2 | **MON 1**: monitor 1 level, or In-ears 1 when Mon 1's **Knob** is IEM | **MUTE** | **MUTE IN**: mute inputs, for a set break |
| ENC 3 | **MON 2**: monitor 2 level, or In-ears 2 when Mon 2's **Knob** is IEM | **MUTE** | **REC**: start and stop a recording |
| ENC 4 | **SONG**: browse the songs | **LOAD** | **RELOAD**: the loaded song's sounds set afresh |
| ENC 5 | **VENUE**: browse the venues (was PA/VENUE) | **LOAD** | **BREAK**: the knob works the break music |
| ENC 6 | **ADJUST**: whatever is picked on the screen | **FINE**: fine and coarse steps | **LOCK +FOH** (was LOCK +MAIN) |

The app's own lines still say "ENC 5 (PA/VENUE)": only the engraving was shortened.

## On the gear faces (2 Dec 2026)

Each effect on the phone, tablet and board screen is drawn like the gear it copies (docs/remote.md,
"The gear faces"), and its knobs carry the words that gear prints. These are the ones not in the
table above. The setting behind each is unchanged: only the word on the knob is different.

| Label | Means |
| --- | --- |
| **IN** (a studio unit), **ON** (an amp's red lamp), the lamp and the foot switch (a pedal) | The effect on or off: the same as the switch beside its name. |
| **Peak Reduction** | On the levelling amplifier: how hard it compresses. |
| **Meter: GR, OFF** | The peak limiter's in/out switch, as that unit has it: GR is in (the meter shows gain reduction), OFF is out. |
| **Engage** | The source enhancer's in/out button. |
| **Time Constant** | The source enhancer's Time, as a stepped switch (A to F, fast to slow): the unit's own times since 28 Dec 2026 (above). |
| **Match** | On the strip under every drive, boost and fuzz in a chain (31 Dec 2026): press it and play, and the rig sets that effect's level so it is as loud switched on as bypassed. It reads **Stop** while it listens. `docs/effects.md`, "Swapping drives". |
| **SC HPF** | On the strip under three compressors (peak limiter, levelling amplifier, channel compressor): their side-chain high-pass. Bass below it does not make it compress. Fully down is Off. |
| **HPF** (bus compressor) | The same side-chain high-pass, on the bus compressor's face under its original's own word: that unit has it on its panel. |
| **Below**, **Above** | The channel compressor's two lamps under the word Threshold: Above lights while it is turning the sound down. |
| **Auto**, **Manual** (the channel compressor's switch, under its face) | Auto: the original unit's own timing, which has no attack or release knob (it grabs faster the harder it is hit and lets go at 120 dB a second). Manual: the compressor of every build before, with Attack, Release and Knee. A mix saved before 28 Dec 2026 is on Manual. `docs/mixer.md`, "The compressors, made as the originals". |
| **.01 to 3** round the channel compressor's Threshold | Volts, as the original's panel prints its threshold. The figure under the knob is the same threshold in dB. |
| **∞** on the channel compressor's Compression | Infinity to 1: fully up it is a limiter. |
| **Decibels** (the channel compressor's meter) | The original's meter on its GAIN CHANGE button: it rests at 0 and swings left by as many dB as the compressor is turning down. |
| **∞, 48, 36 ... 0** round the 1176 style's Input and Output | As the original prints them: how many dB the knob is turned down from full. The figure under the knob is the gain. |
| **HPF** on the Bus comp, **Off, 30, 60, 105, 125, 185** | Its SC HPF under the rack module's own name, with the module's six places in Hz. |
| **AUTO** on the Bus comp's Release | The original's two-stage release: a short peak is let go at once, a long loud passage over about five seconds. |
| **Auto Make Up** on the Bus comp | Ours, under the face, off to start. On, the rig gives back what the loud parts of the mix lose, so the mix stays as loud while Threshold and Ratio are turned. Make Up is added on top. |
| **Meter: Input, Output, Gain Change** | The channel compressor's meter buttons as its panel has them. Ours always shows the gain change, so that one stays pressed. |
| **Attack ms**, **Release s** | The bus compressor's stepped switches, in milliseconds and seconds. |
| **LF**, **HF** | The Channel EQ's low and high bands. |
| **Reverb Time** | The plate's needle: it shows the Decay setting, not a sound. |
| **Repeat Rate**, **Intensity**, **Echo Volume** | The tape echo's time, feedback and mix. Its **Mode Selector** dial is the note length. |
| **Res** | Resonance (the flanger). |
| **Overdrive** | The green overdrive's drive. |
| **Mixer**, **Dwell** | The spring reverb's mix, and how hard the springs are driven. |
| **CHECK** | The lamp on a compact pedal: lit when it is on. |
| **Compression**, **Output Gain** | The mixer compressor's ratio and make-up gain, as that unit prints them. **Make Up** on the bus compressor is the same thing. |
| **Active** | The source enhancer's green lamp: lit while the sound is over Threshold (until 28 Dec 2026 it only showed the effect was in). |
| **LF**, **LMF**, **HMF**, **HF** tags with **dB** and **Hz** knobs | The Channel EQ's four bands, each with its boost or cut, and for the two middle bands where it sits. |
| **← OUTPUT**, **INPUT ←** | Printed on a compact pedal as on the real ones: only decoration. |
| **0 to 100** round a knob | The levelling amplifier's printed scale. It is only a scale: the figure under the knob is the real setting. |
| **Mode** | Compress or Limit (levelling amplifier), Chorus or Vibrato (vibe), the whammy's interval, and the source enhancer's RMS or Peak. |
| **Program** | The room reverb's size: Small room, Room or Hall. |
| **Volume**, **Master** | The amp model's input and output. |
| **Delay Time**, **Repeats**, **Tweak Rate**, **Tweez Mod**, **Mode** | The digital delay's time, feedback, modulation rate, modulation depth and note length, as a green delay modeller prints them. Its four small switches: **On**, **Sync** (follow the tempo), **Throw** (the delay throw made ready) and **Catch** (the throw catching, as while its switch is held). |
| **Regen** | Feedback (the analog delay). |
| **Manual** | Where the flanger's sweep sits. |
| **Rate**, **Wave** | A modulation's speed, and the tremolo's shape. |
| **Vibrato**, **Speed**, **Intensity** (the amp's face, 30 Dec 2026) | The amp's own tremolo, named as the amp's panel names it: its on switch (ours: the real amp has a footswitch), how fast it pulses (1 to 10, about 3 to 11 times a second) and how deep (1 = none, 10 = nearly to silence). Only on a capture drawn as the combo. |
| **Reverb** (the amp's face, 30 Dec 2026) | The amp's own spring reverb, numbered as the amp's panel numbers it: 1 is off, 2 to 4 is the modest setting, 10 is as much reverb as guitar. Only on a capture drawn as the combo. |
| **Rate**, **Wave**, **Depth** (the tremolo pedal, 30 Dec 2026) | The pedal's own three knobs, 0 to 10: how fast, the pulse's shape (0 a triangle, 10 a square) and how deep. **Level** on the strip under it is ours: the real pedal is a little quieter than the guitar, and Level gives that back. |
| **Mids Q** (Channel EQ, 29 Dec 2026) | One Q for both middle bands at once, LMF and HMF together. Was "Mid Q". |
| **LM Gain**, **HM Gain** | The Channel EQ's low-mid and high-mid boost or cut (LMF and HMF are where they sit). |
| **Toe**, **Toe F**, **Heel** | Where a rocker pedal is now (drag the treadle up for toe), and the wah's frequency at the toe and the heel. |
| **Track**, **Vol**, **CTRL 1 Sub**, **CTRL 2 Tone**, **Lo Mid** | The bass machine's tracking speed, level, sub octave mix, tone and low-mid. |
| **Thresh**, **Sens**, **Level**, **Decay**, **Tone**, **Fast**, **Gap**, **Early** on the noise snare | The noise snare only (the short burst of noise under a muted hit on the acoustic, 17 Dec 2026). Thresh: how hard a hit must be to count at all, in dB. Sens: how readily a hit is taken as muted, 0 to 10 (up = more hits get the burst; down = only the deadest slaps). Level: how loud the burst is against the hit it sits under, in dB. Decay: how long the burst takes to die away, in ms. Tone: dark to bright. Fast (a switch): on, every hit gets its burst at once, with no wait, but strums and picked notes get one too: for bars played as a snare drum. Gap: with Fast on, the shortest time between two bursts, in ms, so a slower hand across the strings makes one burst. Early (a switch, on to start): with Fast off, the burst starts the moment the hand lands, softer, and grows for a muted hit or fades for a strum; off, the burst waits until the hit is known to be muted (about 50 ms) and a strum gets none. |
| **Low**, **High**, **Floor**, **Hold**, **Pure**, **Clean**, **Stay**, **Tilt**, **Change**, **Swell**, **Even** | The chord bass only (the bass that follows the lowest note of a chord). Low and High: the lowest and highest note it will follow, in Hz. Floor: how far under the loudest note a tone can be and still count as played, in dB. Hold: how far the note it is holding must have died away, in dB, before a higher note may take the bass over. High is also the ceiling: notes picked above it never move the bass and never shake it off the low note. Pure: how far the parts of the low note's sound that the chord's other notes share are turned down, in percent (100 = only the note and its octaves, cleanest and plainest; 0 = everything, richest, with the chord's fifth heard in the bass). Clean: how closely every part of the low note's sound, its octaves too, is held to what the low string alone would give, in percent (0 = not held at all, as before the knob; 80 = as a low string alone; 100 = tighter still, plainest). Stay (a switch): on, a string picked on its own above the bass note never takes the bass, so arpeggios and picked notes leave it on the low note; only a strummed chord, or a note played after the others have stopped, moves it up. Off, any note under High that is struck can take the bass once the held one has died away. Tilt: how much the chord bass favours lower notes when it judges which notes are loud, in dB for each octave above Low (0 = every note as it is heard; 4 = where it starts). It changes only which note is picked, never the bass's sound. Change: 0 to 10, how strong a lower note must be to move the bass while the note it holds is still ringing (0 = no test; 7 = no more than 9 dB under the held note; 8 = within 6 dB, where it starts; 10 = as loud). A string caught softly by accident on a strum is left out; one picked on purpose, a chord change after a gap, or a note after the held one has faded still moves it. Swell: how long each new bass note takes to swell in, in ms, after a short dip (0 = the plucked start; 40 = where it starts; 80 = a slow pump). It changes only how a note starts, never which note. Even: how far each bass note is pulled to one level, whatever the strike of its string, in percent (0 = as played; 100 = where it starts, the most even). It never changes which note. |
| **Blend**, **Align** | Join only (the end of a Split, where the DI side and the amp side meet). Blend: how much of the amp side, in percent (0 = the DI side alone, 50 = half each, where it starts, 100 = the amp side alone). Align: how much later the DI side is heard, in ms (minus = earlier), to put back the body a microphone's delay in a capture takes away. Each side's own delay is lined up by itself. |
| **Dyn**, **Range**, **Att**, **Rel**, **Ratio** on the mixer EQ | A band's dynamics (18 Dec 2026). Dyn marks the row. Range: how far the band moves from its Gain while it is loud, in dB (0 = an ordinary band; minus cuts, plus lifts). Thresh: how loud the band's own part of the sound must be before it moves. Att and Rel: how fast it moves and lets go, in ms. Ratio: how far it moves per dB over Thresh. A **D** on a band's button means it has a Range; the dashed line on the graph is as far as the dynamic bands can take the curve. |
| **Space**, **Size**, **Pre**, **Early**, **Low x**, **Diff** on the hall reverb | Space: Hall, Chamber or Church. Size: how big within it. Pre: pre-delay in ms. Early: how loud the first reflections are. Low x: how long the lows ring against the middle (1.5x = half as long again). Diff: how smooth the tail starts (diffusion). Mix is the amount of reverb. |
| **Width** on the reverbs (hall, plate, room) and the delays (studio, digital, tape, analog; all but the spring) | Stereo. 0 = mono. Up = the reverb different in each ear, the delay's repeats left, right, left. Heard on stereo outputs only; a mono output never changes with it. |
| **Duck**, **Diff**, **Drive**, **Div** on the studio delay | Duck: how far the repeats are held down while you sing or play, in dB (0 = off). Diff: smears the repeats into a wash. Drive: saturation on the repeats. Div: the note value when Sync is on. HPF and LPF are inside the repeats. |
| **Program**, **Bass**, **Mid**, **Cross**, **Treble**, **Depth**, **Pre-Dly**, **Diff**, **Mode Enh**, **Decay Opt**, **Vintage**, **Freeze** on the classic digital reverb | The unit's own words: its owner's manual, section 2.2, explains each one (`docs/effects.md`, "The classic digital reverb"). Program: which of its eight sounds, named as on the unit (Sm Hall B = Small Concert Hall B, CD Plate A = Constant Density Plate A). Bass and Mid: how long the reverb rings, in seconds, under and over Cross (the manual's Crossover, in Hz; its own panel says CROSS). Treble (the manual's Treble Decay): where the highs start dying away sooner (low = dark). Depth: how far away it sounds (0 close, 71 far, the unit's scale). Pre-Dly: the manual's Pre-Delay, in ms. Diff (Diffusion): how dense the start is. Mode Enh (Mode Enhancement): the slow movement in the tail. Decay Opt (the manual's Decay Optimization, a switch, on to start): the tail rings shorter while you play and in full when you stop. **Voice 1** to **Voice 4**: what Bass, Mid, Cross and Treble are called while the program is Chorus A, each the level of one pair of voices, as on the unit. Vintage (a switch, on to start): the old machine's grit and 10 kHz top. Freeze (a switch, not on the unit): holds the tail for ever, nothing new goes in. Mix is the amount, HPF and Width as on the hall. **E/L** and **Early** (not on the unit, on the strip under it; 28 Dec 2026): E/L (a switch, off to start) splits the reverb into its early reflections and its tail; Early is the early part's share in per cent (95 nearly all early reflections, 5 nearly all tail). Off, the reverb is as it always was. |
| **Plate Select**, **Reverberation Time**, **Input Filter**, **Width**, **Balance**, **Rate**, **Depth**, **Equalizer** (Out, In), **Gain**, **Pre Delay**, **Mix**, **Wet Solo** on the steel plate reverb | The panel's own words: the well-known plug-in copy's manual explains each one (`docs/effects.md`, "The steel plate reverb"). Plate Select: which of three plates, A brightest, C darkest. Reverberation Time: how long the plate rings at 500 Hz, in seconds, one gauge per plate (the gauge's own words: max., sek., min.; - and + move it a tenth). Input Filter: a low cut on what goes into the plate (red figures: the cut-off in Hz, 12 dB an octave; black figures: a shelf at 80 Hz, in dB). Width and Balance: how wide the two pickups are heard and which way they lean (C = centre). Rate (Hz) and Depth (c = cents): a slow drift of pitch in the tail. Equalizer: two shelves on the reverb, each with its frequency (the knob under the shelf sign: **LF** left, **HF** right, as the Adjust knob and the report call them) and its Gain. Pre Delay: ms before the reverb starts. Mix: the reverb's level. Wet Solo: a tag, not a switch: a mixer slot always gives the reverb alone. Figures are printed the panel's way (0,1 Hz; 2 kHz). |
| **Mod**, **Pan Mod**, **Dyn Mod**, **Waveform** (SINE, RAND, ENV, TRIG), **Speed**, **Depth**, **Reverse**, **Delay** (in Pan), **High**, **Low**, **F.Back Inv** on the dynamic digital delay | The unit's own words: its owner's manual, sections 3.7 to 3.9 and 5.2 to 5.7, explains each one (`docs/effects.md`, "The dynamic digital delay"). Three things can be modulated, each with its own Waveform, Speed and Depth: the delay time (Mod: chorus, flanger), the echo's place (Pan Mod) and the echo's level (Dyn Mod: on TRIG the echo ducks while you play and comes up in the gaps; Reverse makes it a gate). High and Low are filters on the repeats only. Ours, not the unit's: Sync, Div, Mix, Thresh. |
| **Mode Selector**, **Repeat Rate**, **Intensity**, **Echo Volume**, **Reverb Volume**, **Bass**, **Treble** on the three-head tape echo | The machine's own words: its owner's manual explains each one (`docs/effects.md`, "The three-head tape echo"). Mode Selector: which of the three playback heads are heard and whether the spring reverb is in (1 to 4 echo, 5 to 11 echo and reverb, R reverb only). Repeat Rate: the tape's speed (up = echoes sooner). Intensity: how much echo goes back to the tape (past 6 or 7 it sings by itself). Bass and Treble: on the echo only, flat at 5. Ours, on the strip under it: Input (how hard the tape is hit), Tape (New, Used, Old), Sync, Div, Width, Mix. |
| **Input**, **Feedback**, **Fdbk Inv**, **Hi Cut**, **Output Mix**, **Dly Inv**, **Delay**, **X2**, **Inf Rpt**, **Manual** (X.5 to X1.5), **Depth**, **Waveform** (SINE, ENV, SQ), **Rate** on the digital delay processor | The unit's own words: its owner's manual explains each one (`docs/effects.md`, "The digital delay processor"). Delay is the figure in the window; X2 doubles it (and dulls it); Inf Rpt (infinite repeat) holds what is in the memory. Manual, Depth, Waveform and Rate are the VCO Sweep: the clock that reads the memory, moved by hand or by itself. Ours, not the unit's, on the strip under the face: Sync, Div, Width. |
| **Input Control**, **Length of Swell**, **Volume**, **Bass/Treble**, **Selector** (Echo, Rep, Swell), **Switch** (1 to 12) on the drum echo | The unit's own words: its owner's booklet explains each one (`docs/effects.md`, "The drum echo"). Length of Swell is the feedback. Selector: Echo plays each head once, Rep repeats, Swell piles all four heads into a wash. Switch picks which of the four heads. Ours, on the strip under the face: Delay (the drum's speed as the fourth head's time), Sync, Div, Drum (New, Used, Old), Width, Mix. |
| **Delay A/B**, **Decay A/B**, **Pan A/B**, **Echo Volume A/B**, **HP Filter**, **Treble**, **Bass**, **Coils** (1, 2), **Color** (A, B), **Send** on the tube doubler | The words of the hardware's well-known plug-in copy, whose manual explains each one (`docs/effects.md`, "The tube doubler"). Decay is the feedback. Coils: one tube or both joined. Color: A the hardware's nasal tube, B a flatter one. Send off stops new sound going in. Ours, on the strip under the face: Sync, Div A, Div B, Mix. |
| **Bypass**, **Dimension Mode** (OFF, 1, 2, 3, 4), **Output Level**, **Remote**, **Power** on the spatial chorus | The words on the rack chorus's own panel. Bypass and OFF both switch the effect off. 4 can be pushed in beside 1 or 2 (shown as 1+4, 2+4 in a list). Output Level is ten lamps from +5 to -30. Remote and Power are drawn only. **Mix** and **Width** are ours, on the strip under the face. |
| **Level**, **Blend**, **Feedback**, **Delay**, **Chorus/Vibrato** on the deluxe analog delay | The pedal's own words (`docs/effects.md`, "The deluxe analog delay"). Level is the preamp into the delay; Blend the mix of direct and delayed sound; Chorus/Vibrato how deep the wobble is, with its switch. Ours, on the strip under the face: Sync, Div. |
| **Type** (a mixer effect slot's page), with **Reverbs** and **Delays** | The drop-down that picks which reverb or delay the slot holds (28 Dec 2026; it was a row of buttons: Plate, Room, Spring, Digital, Tape, Analog, Hall, Studio). The names in it are the effects' own, without the word reverb or delay. |
| **+ FX** (Mixer, FX bank) | Add an effect slot: switches the next spare slot (FX 5 to FX 8) on and opens its page. Spare slots that are off are on no screen. |
| **FX 1/2**, **FX 2/2** (the FX tab on an upright phone) | More than five faders to show: tap the lit tab again to turn the page. |
| **FX 1** to **FX 8** | The mixer's effect slots as a fresh rig names them (FX 5 to FX 8 are spare: off and hidden until **+ FX**). **Name** and **Colour** on a slot's Setup page rename and colour it; both are saved with the act. |
| **Setup** (first page of an effect slot) | The slot's basics, as a channel's Input page: Name, Colour, On / Off, Save to song, Save as default, Remove FX. |
| **Feeds** (an effect slot) | Every channel's send to this effect, one fader each. The same sends as on each channel's Sends page. |
| **Reset** (an effect slot's Setup page) | Name, colour, effect and EQ back to a fresh slot's. Levels and sends stay. |
| **+ IEM** (after a monitor's name on an effect's Sends page) | That send also feeds the same person's in-ears. |
| **Duck key**, **Depth**, **Thresh**, **Rel** (an effect slot's Setup page) | Duck: the channel that turns this effect down while it sounds, how far it dips, how loud the key must be, and how long the effect takes to come back. The small figure beside them is how far it is down now. |
| **Tom IEM** (an effect's Sends page; the monitor's own name) | The effect's own level in that person's in-ears. Until it is moved it follows the monitor's fader, which then reads **+ IEM**. |
| **Follow** (under an effect's **Tom IEM** fader) | Lit: the in-ear level follows the monitor's send. Dark: it has its own level. Press it, or tap the fader twice, to follow again. |
| **Remove FX** | Clears the slot, switches it off, takes away every send to it and takes it off the screens. **+ FX** brings a fresh one back. |
| **OFF** (under a name on the FX faders) | That effect slot is switched off. |
| **Harmony**, **Voice 2**, **Level 2** | The vocal harmony's first voice, its second voice and the second voice's level. |
| **Reverberation Time**, **Input Filter**, **Equalizer**, **Blend**, **Pre Delay** | The plate's boxes: decay (the gauge with the red line, dragged up and down), the HPF, tone, and the pre-delay and mix. Its meter is only lit: the plate has no reading for it. |
| **Treble** (the booster) | Its Bright setting, as a white booster pedal prints it. **Gain** is the boost. |
| **Input**, **Output**, **IPS**, **REPRO** (the tape machine) | Its drive, its level, the tape speed in inches per second, and the button that switches it in. Its meter is only lit. |
| **Rev** | On the volume pedal: reverse (toe down is quiet). |
| **Throw**, **Hold** | Off, Ready or held, for the delay throw and the harmony's switch. |
| **Sliders** | Turns that kind of effect back into plain sliders on this phone or screen. **Face** turns it back. |

## Record points (Recording tab, and Record on the phone)

| Label | Was | File name says |
| --- | --- | --- |
| **Off** | Nothing | (no file) |
| **Raw input** | The plain socket | `raw` |
| **Post FX** | After its effects | `after effects` |
| **Post looper** | After the looper | `after looper` |
| **Post EQ/comp** | After the looper, with its EQ and compressors | `after channel processing` |

The file names are unchanged, so old and new recordings sit together.

## Recording and soundcheck

| Label | Was |
| --- | --- |
| **Rec mix** | Recording mix |
| **Phone** (Rec mix's last page) | The phone feed: the recording mix to the USB OUT socket, at its own level |
| **Pre** (after a reverb's or delay's name on Rec mix, Balance; 27 Dec 2026) | Its level in the recording mix is its own: the room's level of that reverb does not move it. Channels there are post-fader. |
| **Pk** (Rec mix, the meter bar over every page) | The recording mix's highest peak in the last three seconds, in dB (aim for about -6). |
| **LUFS I / S / M** (Rec mix, the meter bar over every page; 28 Dec 2026) | The recording mix's loudness: Integrated (since the reset), Short-term (3 s), Momentary (0.4 s). **Reset** starts it afresh. |
| **VU**, **REC MIX** (Rec mix, the meter bar; 28 Dec 2026) | A VU meter of the finished recording mix, the louder side; 0 VU is -18 dB. |
| **Order**, **Standard** (Rec mix; 28 Dec 2026) | The master chain's working order, a row a block with up and down; Standard puts back the usual order. Saved with the act. |
| **Comp 1**, **Comp 2** (Rec mix) | The two clean mastering compressors in series: the first quick, the second slower. |
| **Threshold**, **Peak Crest**, **Soft Knee**, **Ratio**, **Attack**, **Release Peak**, **Release RMS**, **Low Freq Relax**, **Slope**, **Stereo Diff**, **Makeup**, **Dry Mix**, **Output** (Mastering compressor) | The plug-in's own words: the RMS detector's threshold; how much higher the peak detector's is (full left RMS off, full right peak off); the knee's width; the ratio; the peak detector's attack; how fast each detector lets go; a high pass on what it listens to (Off, 3, 6 or 12 dB an octave); 0 % listens to the sum, 100 % to the louder side; the compressed sound's level; the untouched sound added back (fully down off); the level out. |
| **Mid Air**, **High Air**, **Link**, **Trim** (Air) | The plug-in's own words: the lift above 3 kHz and above 9 kHz, both turned together, and the level out. |
| **Input**, **Ceiling**, **Knee**, **Output** (Clipper) | Into it, where it shaves, 0 % a hard corner to 100 % a rounded shoulder, and out. |
| **St** (Mid / Side EQ) | Where a band works: Stereo (both sides alike), Left, Right, Mid (the centre) or Side (the edges). |
| **Width** (Mid / Side EQ) | The sides' level: 100 % as it came, 0 % mono, 200 % twice as wide. |
| **Effect**, **Curve**, **Clip 0dB**, **Band Split**, **EFFECT IN** (Inflator) | The plug-in's own words: how much of the curve, its shape (0 the original's, up more low-level lift), hold anything over full level at full level first, shape three bands apart, the block's switch. |
| **Threshold**, **Out Ceiling**, **Auto** (Mastering limiter) | How far the mix is pulled up into the limiter (-6 = 6 dB louder), the most any sample may reach, and the automatic release. |
| **Hear** (Rec mix, Level) | The main speakers play the recording mix instead of the main mix, at the main's level and under the FOH fader. Never saved. **On main** shows while it is on. |
| **Phone out** (page title) | The same |
| **L**, **C**, **R** (over a pan fader) | Left, centre, right. The read-out beside it says **C**, or **L 35** for 35% left. |
| **∞** (on the big Level knob) | Fully down: off. |
| **FX returns** | Reverbs and delays (each mixer effect as a file of its own) |
| **Raw inputs** (phone) | Soundcheck copy: a raw copy of every socket, for a virtual soundcheck |
| **Soundcheck** (a recording's page, Playback; was Virtual soundcheck) | Play as a soundcheck |
| **Loop** | Round and round |
| **Footwork** (was Replay footwork) | With its loops, kicks and switches |
| **Soundcheck** bar (18 Dec 2026; along the bottom since 28 Dec 2026): **Top**, **⏮**, **▶**, **❚❚**, **⏭**, **Rpt**, **● Rec**, **✕** | The player bar while a soundcheck plays: the very start, the start of this song (again: the one before), Play, Pause, the next song, Repeat this song, record it again as a new recording, Stop. The timeline's songs are tapped to go there. `docs/recording.md`, "The soundcheck controls". |
| **Master** bar (28 Dec 2026): **Top**, **⏮**, **▶**, **❚❚**, **Loop**, **Clr**, **● Rec**, **✕** | The player bar while a recording is open for mastering again: Loop plays the marked section round and round, Clr clears the section, Rec writes a new master. `docs/recording.md`, "Mastering a recording again". |
| **Remix**, **Remaster**, **Stems** (a recording's page; Remaster was Master again; Stems is in the Rec pop-up only since 29 Dec 2026) | Open the Remix window on this recording; open it in the master player; a file per channel and effect too when it is recorded again. |
| **Stems: off**, **Stems: ch**, **Stems: loops**, **Stems: raw** (a press steps to the next) | Only the mixes; a file per channel (its loops in it) and per mixer effect too; each channel's live sound in one file and every loop and every overdub in a file of its own; every input and every loop and overdub with no effects or processing. |
| **Record setup**, **Post production** (the Record screen's front page); **Playback**, **Post production**, **Manage** (a recording's page; 1 Jan 2027, Tom: desk words, were Tonight: what is recorded, After the gig, Play it back, Make a new mix, Look after it) | The groups, by job and colour: red for tonight and playing back, amber for making a new mix (1 Tune vocal, 2 Remix, 3 Remaster, 4 Client copy, in the order the work is done), grey for the files. `docs/recording.md`, "The Record screen, by job". |
| **4 Client copy** (a recording's page, Post production, 29 Dec 2026); **Keep + client copy** (the Remaster window's Keep step) | The master as a small MP3 to send to a client, named by song and date, in the same recording's folder. With several masters it asks which. `docs/recording.md`, "The client copy". |
| **Files** (the Record screen's front page) | Which files a recording writes (Rec mix, Main mix, FX returns, Raw inputs) and the list of them. |
| **master chain** | The recording mix's row of effects (EQ to Mastering limiter): one chain, the same one on the Rec mix page, the Remix window's **Chain** button and the Remaster window. |
| **vocal tuned**, **2 masters** (a recording in the list) | A tuned copy of a raw vocal is in use; masters written from it. |
| **Speakers**, **OUT 1+2**, **STUDIO · OUT 1+2** (Remix window, top bar) | The level to the studio monitors; the recording mix on outputs 1 and 2 (Studio) on or off; the chip that shows on every screen while it is on. |
| **Exit**, **Ch**, **FX**, **Mixer**, **Chain**, **Spk**, **Songs**, **From here** (Remix and Remaster windows, the player bar) | Exit leaves the full-screen window; Ch and FX turn the Remix faders between channels and effects; Mixer and Chain (was Master) open the Mixer screen and the master chain; Spk is the studio monitors' level; Songs is the list of the recording's songs with their times; From here starts the new recording where the soundcheck is playing. |
| **Start**, **Listen**, **Put back**, **Back to start**, **LISTEN · NO LOOPS** (the Song start pop-up and the player bar) | Start moves where a song begins in a soundcheck (never past its first looper press); Listen plays from any point with the loops left out; Put back makes the start the place the song was opened; Back to start leaves listening and builds the loops again; the bar says LISTEN · NO LOOPS while listening. |
| **Loops**, **LOOPING**, **T1**, **T1.2**, **Under**, **Section**, **Start (bars)**, **4 bars**, **↻ Loop**, **Stop**, **Back to song** (the Loops window and the player bar, 29 Dec 2026) | Loops opens the list of loops recorded in the song; LOOPING says one is playing over and over; T1 is track 1's loop and T1.2 its first overdub; Under plays that loop under the section; Section is a live piece of the song; Start (bars) moves its start a bar at a time; 4 bars is a length; ↻ Loop starts it; Stop is silence; Back to song plays the song from its start. `docs/recording.md`, "Loop blocks". |
| **Moves**, **Undo pass**, **Clear** (the Remix window) | Moves shows how many fader and send moves are remembered from the passes recorded so far; Undo pass takes back the last pass's; Clear forgets them all. |
| **Keep it?**, **Keep**, **Discard**, **Keep, then master** | Asked when a recording made from a soundcheck, or a master, stops: Discard deletes it. |
| **Clear copied**, **Clear all** (phone) | Clear the copied ones, Clear all but the kept |

## Tune vocal (28 Dec 2026; `docs/vocal-tune.md`)

| Label | Means |
| --- | --- |
| **Tune vocal** (page title) | Subtle pitch correction of a recording's raw vocal, before a remix |
| **TUNED / ORIGINAL** | Hear the tuned vocal or the raw one, in place |
| **Loop: drag** | Drag across the picture to play that stretch round and round; the button then clears it |
| **Key**, **Scale** | The notes a sung note may be moved to (Major, Minor, Chromatic) |
| **Ref** | The band's tuning in cents from A 440 |
| **Find key** | Sets Key, Scale and Ref from what was sung |
| **Correction** (card) | Amount, Speed, Tol, Reach, Gate |
| **Amount** | How much of the stages' correction is used |
| **Speed** | All three stages faster or slower together (100% as set) |
| **Tol** | Tolerance: a note this close to its note is left alone |
| **Reach** | A note further than this from its note is left as sung (100 = no limit) |
| **Gate** | Quieter than this is never moved; **Auto** sets it from the take |
| **Stage 1 / 2 / 3** (Gentle, Firmer, Firmest) | The three correctors in series; each has **Speed** (ms) and **Amount** |
| **Keep this song**, **Keep again**, **Kept** | Write this song into the tuned copy (the raw file is never changed) |
| **Put back** | This song's raw sound back into the tuned copy |
| **Use: Tuned / Raw** | Which file the soundcheck plays in this socket |

## Recall (4 Dec 2026)

| Label | Meaning |
| --- | --- |
| **Venues** (Presets) | Opens the Venue page: the list of venues, to load, save and make new ones. |
| **Load** (a venue) | Load this venue as it was saved. |
| **Last time** | Load this venue as it was left at the end of the last night there, where that night's changes were never saved. |
| **Saved** | Load this venue as it was last saved (shown beside **Last time**). |
| **New venue** | Save the room as it is set now under a new name. |
| **Room EQ** | Jump to the main output's EQ, full screen. |
| **Limiter on / off** (Venue page) | Jump to the main output's limiter; the words say whether it is on. |
| **Recalls: ...** | What loading this preset brings back. **FX level** is the fader of each reverb and delay (FX bank). |
| **Act keeps: ...** | What a venue never touches because it belongs to the act. |
| **Main comp**, **Bus comp**, **Tape** | The main output's compressor, bus compressor and tape. They travel with the act. |
| **Name** (a channel's Input page) | The channel's name, saved with the act. |
| **Song name off** | Shown only when the loaded song's file still gives this channel a name of its own: takes that line out of the song's file. (The button that set one was taken off the page on 11 Dec 2026; Tom never needs it.) |

## Laptop tabs

| Label | Was |
| --- | --- |
| **Source** (Mixer, a channel) | Comes from (after its effects chain) |
| **Pedal** (tab, 14 Dec 2026) | Pedal (RC-600): its RC-600 part shows only while one is plugged in |
| **To 48k / 32**, **To 96k / 64** (Audio tab, 12 Dec 2026) | The emergency rate switch: goes to the other rate (new) |
| **Rec point** | When recording, record |
| **Width** (Kick pad tab, 17 Dec 2026) | How broad the built-in kick's note is (new; `docs/kick-pad.md`) |
| **Direct out** | Direct out for a sound crew |
| **Stereo link** | Stereo (keys, a backing track) |
| **FX sends: Per song (not act)** | Reverb and delay sends: Belong to this song, not the act |
| **Type + settings: Per song (not act)** | Which reverb or delay this is: Belong to this song, not the act (read "not venue" before 6 Dec 2026) |
| **HPF (wet)**, **LPF (wet)** | Low cut and high cut on the wet sound. Gone since 7 Dec 2026: they are the HPF and LPF of the effect's EQ. |
| **Send EQ: LS, A, B, HS** | Into it: low shelf, band A, band B, high shelf |
| **Sends: Pre-fader** (an output, on the laptop's Mixer tab) | Its sends are taken before the faders and mutes. Off (how every output starts since 7 Dec 2026): after them. A send with a choice of its own goes by that. |
| **Post**, **Pre** (under a send's fader) | That one send is taken after the channel's fader and mute (Post, how it starts) or before them (Pre). |
| **PRE** (a red line under a fader, on a monitor's or fill's sends) | That channel's send to the output being shown is Pre. Dark means Post. |
| **Pre tap**: **In**, **Post EQ**, **Post comp** | Where a channel's Pre sends to the monitors are taken: before its processing, after its EQ, or after its compressors (how it starts). Shown only while one of its sends is Pre. |
| **In-ears 1**, **In-ears 2** | The two in-ear mixes on the Outputs tab, always on, on the rig's two in-ear sockets. Each is its monitor's sends with that singer's in-ear channel. |
| **Tap: Pre all, Post EQ, Post comp** | From where in each channel: before its processing, after its gate and EQ, after its compressors |
| **Pair: Stereo** | Two returns: And the next one |
| **To** (an output's Level page) | The output socket it leaves on, saved with the venue. The main mix: **Out 1 + 2** (mono, the same signal on both, until **Stereo** beside it is switched on; since 27 Dec 2026) or one socket in mono, which frees the other. A monitor or a fill: None or any of Out 1 to Out 4 the main mix is not on, and then it has that socket to itself. The in-ears are fixed on IEM 1 and IEM 2. |
| **Out 1** to **Out 4** (were Main L, Main R, Aux 1, Aux 2 until 9 Dec 2026), **IEM 1 L** to **IEM 2 R** | The rig's six output sockets (each in-ear socket is two signals, left and right). On the CQ12T the boxes say **Ret 1** to **Ret 8** (the laptop: Return 1 to 8), its own returns. |
| **Act settings**, **Song settings** (a mixer effect's page) | Whose this reverb or delay is: the act's own, or the loaded song's. |
| **Inputs**, **FX**, **Outputs** (Mixer, faders page) | The three fader banks, as tabs (30 Nov 2026; were the headings INPUTS, FX, OUTPUTS over one row of strips) |
| **-1**, **-0.1**, **+0.1**, **+1** (Mixer tab on the laptop) | Moves the picked fader by that many dB, standing in for ENC 6. The arrow keys do the same: up and down 1 dB, with Shift 0.1 dB. Taken off the page's faders screen on 23 Dec 2026 (Tom: the faders get the height). |
| **Open** (under a fader) | Opens that strip's own page |
| **< Faders**, **<**, **>** (a strip's page) | Back to the faders; the strip before or after this one |
| **Gain** (a channel's Input page) | The interface's own preamp gain for that channel's socket, in dB, saved with the act (docs/mixer.md, "Gain"). **No control**: the rig cannot set this interface's (or this socket's) gain, so use the knob on the interface and Trim here. **Not set**: never set from the rig, so the preamp is left as it is. **Not ready**: the interface could be set but its helper program is not running (docs/linux-setup.md, "The Scarlett's controls"). **(unit)** after the figure: the interface's own setting, read back, on a channel never set from the rig. |
| **48V**, **Inst** (under Gain) | Phantom power for a condenser mic on that socket (red while on; switching on always asks first; saved with the act, and an act that wants it asks once, "48V on In 1. Are you sure?", **Continue** or **Not now**; the rig mutes the channel by itself for a few seconds while 48V switches), and the socket's instrument-level setting (saved with the act). Shown only where the interface lets the rig switch them (docs/mixer.md, "Gain, 48V and Inst on the Scarlett"). |
| **Air**, **Air Pres**, **Air Drive**, **Safe** (under Gain, the Scarlett) | The Scarlett's own Air (Off, Presence, Presence + Drive: one button that steps through them, as the AIR button on the unit does) and Safe (Clip Safe: the unit turns its own Gain down a little before the converter would clip). Both saved with the act like Inst; a press on the unit itself is taken into the act. Shown only where the rig can switch them (docs/mixer.md, "Gain, 48V and Inst on the Scarlett"). |
| **Auto**, **Listening**, **Auto: Set**, **Too quiet**, **Too loud**, **At max**, **At min**, **Stopped**, **No answer** (under Gain, the Scarlett) | Runs the Scarlett's own Auto Gain on that input: Listening while it listens (play as loud as in the show, about ten seconds), then how it ended. Set = done; Too quiet / Too loud = what it heard was not usable; At max / At min = the Gain needed is past the end of the range; Stopped = stopped on the unit (pressed again on the page, the button simply says Auto again, Tom 13 Dec 2026); No answer = the unit never started or ran over 30 s. The Gain it leaves goes into the act (docs/mixer.md, "Gain, 48V and Inst on the Scarlett"). |
| **In 6**, **dBFS**, **CLIP** (a channel's Input page) | The meter for setting Gain: the socket's own level before Trim. **dBFS** counts down from 0, the most the interface can send. **CLIP** stays lit once the sound has reached 0, until the meter is tapped (docs/mixer.md, "Gain"). |
| **Input**, **Sends** (a channel's page) | Its socket, name, Gain, Trim, Pan, Rec point, Direct out, IEM and link; its sends to monitors, fills and the four FX |
| **Levels**, **Send EQ** (a mixer effect's page) | Its type, cuts and sends to monitors; the EQ on what goes into it |
| **Output** (an output's page) | Which socket it goes out on, stereo or mono, and its presets. Off the CQ12T it lists the rig's four sockets, Out 1 to Out 4. |
| **(off)** after a block's name | That block is switched out |
| **Looper in** (Effects) | Looper hears it as |
| **Monitor** (Effects) | Listen to |
| **Spillover** (Songs) | Delays and reverbs ring out when the sound changes |
| **Auto fade down on: Footswitch, Song load, Input above** (Break music) | Fade down by itself when ... |

The laptop's buttons kept their names, so the click-by-click steps in the guides still work.
Since 30 Nov 2026 a mixer strip's controls are on its own page: where an older step says to
press a strip's name on the Mixer tab, press **Open** under it (on the **FX** or **Outputs** tab
for an effect or an output), then the button down the left that holds the control.

## Phone and tablet screen

| Label | Was |
| --- | --- |
| **Save sounds to song**, **Reload sounds**, **Looper layout** (Songs) | Keep these sounds for this song, Put the song's sounds back, Change its looper layout |
| **Add effect**, **◂ Move**, **Move ▸** (Effects) | Add an effect, Move earlier, Move later |
| **Presets: Load, Save as, Update** (Effects) | Load preset, Save as a preset, Update its presets |
| **Presets** (Mixer) | Set-ups. **Save** writes over the one loaded, **Save as** makes a new one. |
| **Inputs**, **FX**, **Outputs** (Mixer) | The three fader banks. FX was "Effects". |
| **+ Ch** (Mixer, after the last input fader) | Set up a spare channel (channels 10 to 12): opens its page. Shown while one is still off. |
| **BT** (Mixer, the last of the Inputs since 1 Jan 2027; the rig computer only) | The Bluetooth fader: a phone's sound to the main output. Its **On** button lights green when it is sounding. |
| **Custom** (Mixer, right end of the fader tabs) | Lit: the tabs are your own banks. Not lit: the standard Inputs, FX and Outputs |
| **FOH** (Mixer, Outputs, the first strip) | The FOH fader: one level over the main mix and both fills, break music and Bluetooth included. Its **Mute** silences everything to the audience, break music too, and leaves the monitors and the in-ears (`docs/mixer.md`, "The FOH fader") |
| **FOH MUTED** (red chip, every screen) | The FOH mute is on. A tap unmutes |
| **Mute in** (Mixer, beside Banks) | Mute inputs: every microphone, instrument and the stomp, for a set break. Red while on. Never the break music or Bluetooth |
| **INPUTS MUTED** (top of every screen, red) | Mute inputs is on. Tap it to bring the inputs back |
| **REC MIX ON MAIN** (top of every screen, amber) | Hear is on: the main speakers are playing the recording mix in place of the main mix. Tap it to put the main mix back |
| **MIXER SILENCED · RESET** (top of every screen, red) | The mixer turned itself off because its main mix howled (a loop). Find the loop, then tap it |
| **Banks** (Mixer, beside Presets) | Your own fader banks: make, change or remove a page of the faders you choose. Saved with the act. |
| **More** (Mixer, beside Presets, on a phone on its side only) | Opens Banks, Mute in, the limiter reading (Lim) and Mixer off, which have no room on that row. Red edge while Mute in is on. |
| **Edit bank** (Mixer, above the faders of one of your banks) | Change that bank's name and faders |
| **Main levels** (Mixer, on one of your banks) | Every fader on this page is its own level in the main mix, not a send |
| **From** (a channel's Input page) | The input socket the channel listens to. "In 3" is socket 3; None is no socket. The laptop calls it Comes from. |
| **Sends on faders** | The faders are sending to |
| **+10**, **0**, **−10** ... **−60** (beside every fader, 3 Dec 2026) | The fader's dB marks, as printed on a desk. **0** (the brighter mark) is unity: the sound goes through at the level it came in. The short marks between are +5, −5 and −40. |
| **Return** (a mixer effect) | Level back into the main mix |
| **Filters** (a mixer effect) | Cuts. Gone since 7 Dec 2026: the effect's **EQ** page has the HPF and LPF. |
| **Sends** (a mixer effect) | Where the effect goes, as faders: **Main** is its level back into the main mix (its return), then each monitor. |
| **Mode: Stereo**, **Mono** (a channel's Input page) | The button that makes this channel stereo: one strip and one fader for two sockets. It reads what the channel is now. Any channel but an in-ear one. |
| **BPM tap** (top bar; the Looper screen's Tap pad reads **Tap 120.0**) | The tempo tapped on the Tap switch, in use for the synced delays until a loop sets the tempo. |
| **L from** | The socket the left side of a stereo channel listens to (**From** on a mono channel). |
| **stereo** (under a strip's name) | This strip is a stereo channel. |
| **R from** | The socket the right side of a stereo channel listens to. |
| **L + R** in place of Pan | A stereo channel: left side hard left, right side hard right, so it has no pan of its own. |
| **C**, **L 40**, **R 100** (under Pan) | Centre, 40% left, hard right. |
| **delay**, **aux**, **no socket** (under an output's name) | A fill that follows the main mix (a delay speaker), a fill on its own sends, an output that leaves on no socket yet. |
| **Save to song** (a mixer effect) | Keep this effect for this song |
| **Mute: Guitars only / Main mix / Nothing** (Tuner) | While tuning, silence |
| **Input**, **A =**, **Full screen** (Tuner) | Listen to, Tune A to, Fill the screen |
| **Restart**, **Fade up**, **Fade down** (Break music) | From the start, Bring the music up, Fade it down |
| **Pages** (Tools, 3 Dec 2026) | The page turner: Songbook Pro's pages and songs from the rig (`docs/page-turner.md`) |
| **Page ▾**, **Page ▴**, **◂ Song**, **Song ▸** (Pages) | Page down, Page up, Previous song, Next song: what the PAGE switch asks for, by hand |
| **Tablet** / **No tablet** (Pages) | Next and previous song go to Songbook Pro / step the rig's own song list |
| **Out** (Pages) | Where page turns are sent: **Rig page turner** (the small Bluetooth board) or another MIDI output |
| **Songs: Auto / Songbook / Rig** (Pages) | Who changes the song: Songbook Pro when a tablet is connected and the rig when not / always Songbook Pro / always the rig's own list |
| **Msg: CC / Note / PC**, **Ch**, **First** (Pages) | The kind of MIDI message that turns a page (control change, note, program change), its MIDI channel, and the number of the first of the four |
| **Mode: BT MIDI / BT keys / Both** (Pages) | What the page turner is to the tablet: a Bluetooth MIDI device, a Bluetooth keyboard, or both |
| **Rec > Play > Dub** (Build, Options) | After recording a track plays, then overdubs on the next press |
| **Restart: In place / First bar / First note** (Build) | When started again it comes back ... |
| **Stop: Immediate / Loop end** (Build) | When stopped it stops ... |
| **Copy from song**, **Save as new song** (Build) | Start from another song, Save as a new song |
| **DSP peak** (Rig) | Busiest moment |
| **Late** (Rig, 14 Dec 2026) | Late blocks |
| **Adj** (top bar, board's screen and tablet) | The control the Adjust knob (ENC 6) is working on, and its value |
| **Fine** (top bar) | The Adjust knob is moving in small steps (push the knob, or tap the Adj box, for big steps) |
| **Feet: Pick** / **Feet: Play** (Switches screen) | Pick: stepping on a switch opens its page and nothing plays. Play: the switches work as on stage |

## The Effects screen's pages (on the phone)

Added 1 Dec 2026 with the Order, Drive and Switches pages. The words saved in song files did not change.

| Label | Means |
| --- | --- |
| **Order** | The chain's effects in order, to move them. **Moving**: the one picked up. **▲ Here**, **▼ Here**: tap to put it there. |
| **Edit** | Opens that effect's own page with its knobs. |
| **Drive** | The chain's drives and boosts, and the drive preset. **Preset**: which drive preset the chain uses; one tap swaps it. **Baseline** under a name: one of the starters built into the app. |
| **Amp** | The chain's amp: which amp model it plays. **Model**: the amp models as buttons (**Clean**, **Break Up**, **Driven**; the name under each is the amp they were captured from, **Dream 65**). Also under the knobs on the amp's own page. **Input / Output**: the amp's two knobs (how hard the model is driven, and its level). |
| **Add drive** | Stacks a drive preset on a chain that has none, in front of the amp. |
| **Update preset** | Saves the knobs turned back into the presets the chain was made from (every song that names them gets the change). |
| **Keep for song** | Keeps the chain as it is now (which presets, which knobs) for the loaded song. |
| **Looper** | On a switch: the effects leave it alone and the looper has it. |
| **FX on/off** | A switch turns one effect on and off. **FX** then picks which. |
| **Chain** | A switch turns a whole chain on and off. |
| **A/B** | A switch flips a chain between its effects and the dry or reference sound. |
| **Wah**, **Whammy** | The wah or whammy rocks toe down while the switch is held. |
| **Throw** | Delay throw: the chain's delay catches what is played or sung while held. |
| **Harmony** | The harmony sings only while the switch is held. |
| **Next amp**, **Prev amp** | Steps the chain's amp to the next (or previous) amp sound. |
| **Next drive**, **Prev drive** | Swaps the chain's drive preset for the next (or previous) one (3 Dec 2026). On the switch's screen, the drive in now is under the words. |
| **Looper: On**, **Looper: Off** | Whether the loaded song uses the looper (3 Dec 2026). Off: no loops, and every switch is free for the effects. |
| **Free** | On a switch while the looper is off: nothing is on it. **None** (in place of **Looper**) takes a switch's effects off it. |
| **no looper** | On a song in the Songs list: that song has the looper off. |
| **Toe sw** | The expression pedal's toe switch. |
| **Exp pedal**: **Learn** / **Done**, **Swap**, **Forget**, **Toe** (Tools screen, 18 Dec 2026) | The expression pedal's card. Learn: rock it fully both ways and click its toe switch, then Done. Swap turns heel and toe round. Forget forgets it. The **Toe** lamp is lit while its toe switch is down; the tag says **Pedal + toe**, **Pedal** or **None**. |
| **Tap**, **Take** | Tap tempo; the test take (record, play round and round, stop). |
| **Pedal toe** | The switch stands in for the expression pedal: toe down while held. |
| **Held** | Under an action: it lasts only while the switch is held down. |
| **Song's own**, **Default's**, **None saved** | Where the switches shown came from. **Changed, not saved**: changed since, and not in the song yet. |
| **Save as default**, **Use default** | The switches as they are now become the default's; take the song's own out so it follows the default. |
| **Stomp** (21 Dec 2026) | The stomp's own sound, drawn like a drum module. **Sound**: **Classic**, **Tight**, **Deep** or **Rec:** a recording of your own. **DRUM**: Pitch, Length, Click, Width, Touch. **EQ**: **Low** (thump), **Mid** with its **Freq** (150 to 800 Hz, the cardboard), **High** (beater). **DYN**: **Punch** (holds the hit, brings the ring up). **OUT**: **Level**. **TAP**: plays one kick. |
| **Use for this song**, **Use for every song**, **Song: none** | The stomp preset in use goes in the loaded song (or every song without its own); none takes the song's own out. |

## The Switches screen (12 Dec 2026)

Every switch's job, the looper's and the effects', in one place. The words saved in song files did not change.

| Label | Means |
| --- | --- |
| **Switches** | The screen's button (lime). |
| **Job** | A switch's main job: **Looper**, **FX**, **Free**, or its own (**Tuner**, **Tap**). |
| **LOOP**, **FX** | In a tile's corner: the job is the looper's, or the effects'. |
| **SW 1** to **SW 18** | The switch's number on the board. Not drawn on the board look of the Looper and Switches screens since 27 Dec 2026 (Tom: the room goes to the small screens); the LOOP and FX tags are not drawn there either. |
| **Free** | Nothing is on the switch (a combo may still be). |
| **Also** | What else the same press does. **Looper:** a looper action (a combo); **FX:** another effect. |
| **Looper jobs wait for Try** | A looper change is not on the looper yet, because loops are recorded and trying it would clear them. |
| **FX jobs as default**, **FX jobs: use default** | The effect jobs as they are now become the default's; take the song's own out so it follows the default. |
| **Undo looper changes** | Throws away looper changes not yet tried or saved. |
| **Vibrato** (a switch job, 30 Dec 2026) | Switches the amp's own Vibrato on and off on one chain. **On** on its tile while it pulses. In a song file: `amp vibrato`. |
| **BASS** | SW 7's own job in every song (18 Dec 2026): mutes the guitars and brings the bass chain in. **On** on its tile while the bass plays. |
| **Bass chain** | On the BASS page: which chain is the bass. **Auto** finds it (a chain called Bass, or with the Bass9 copy). |
| **Pedal** | On the BASS page: the guitar the expression pedal brings back over the bass (heel nothing, toe full). **Auto** = the Electric; **None** = the pedal does nothing while the bass plays. |
| **Now** | On the BASS page: the same as a foot on SW 7. On the Songs page: load the waiting song now, loops or not. |
| **Switch: BASS / Off** | SW 7 is the BASS switch, or (Off) the song's own CTL3 job again. |
| **Not allowed** | The pop-up when a switch job could leave the looper stuck (Bank 2 with no way back, combos round a circle, a loop nothing can stop). The job is not made. |
| **Next: (song)** | On the Songs page: picked while loops play; it loads when the longest loop ends. **Cancel** forgets it. |

## What was left alone

- The names of the effects themselves.
- The tabs that are tests or one-off set-up (Device check, Audio, Pedal test, Kick pad, Amp
  capture, Switch screens, Remote screen): their steps are still spelled out.
- Questions that ask before something is lost, and every warning.
- The report (**Copy report**), apart from the settings' new names.
- Pop-up tips that only show when the mouse rests on a control: they take no room.

## The Build screen (the looper arrangement builder, on the phone)

Added 30 Nov 2026 with the big-button builder. The words saved in song files did not change.

| Label | Means |
| --- | --- |
| **T1** to **T6** | Looper tracks 1 to 6. |
| **Cur** | The current track: the one used last. |
| **SW1** to **SW9**, **B2** | The looper's nine switches; B2 means bank 2. |
| **RC-600**, **Board** | Which footswitches the Switches screen and the Looper screen draw: the RC-600's eleven, or the board's in three rows (the 17 that can be given a job; PAGE, the 18th, has a fixed one). Picks itself once the board has been heard. |
| **SW 8 Tuner**, **SW 9 Tap** | The board's own tuner and tap tempo switches. They keep these jobs unless a song's effects take the switch. |
| **FX A** to **FX E** | The board's five effect switches along the top row. FX A is the RC-600's CTL4; FX B to E exist only on the board. **Bass** is SW 7, the RC-600's CTL3. |
| **In** | The inputs a track records. Each socket gets its own lane. |
| **Every input** | All five of Tom's own inputs (vocal, acoustic, stomp, bass, electric). |
| *(a channel's name, e.g. Duo vocal)* | Since 14 Dec 2026 **In** also lists every other mixer input, named as its channel strip is in the act loaded now (Bianca vocal, Keys); Tom's own five take their channel's name too, unless two share a socket. A track keeps it by its socket, so renaming the channel or loading another act never changes the layout. **Off**: that channel is switched off in this act. **Not in act**: no channel of this act is on that socket (shown by its In name); the track keeps it and records silence there. |
| **Unused** | A track no switch or link reaches. |
| **Restart: In place, Bar 1, 1st note** | Where a stopped track starts again: where the loop is now, its first bar, or its first note. |
| **Stop: Now, Loop end** | A track stops at once, or at the end of its loop. **Fade (old)** shows only on a layout from the RC-600 that already fades. |
| **Rec/Play** | Record, then play, then overdub, press by press. |
| **Play/Stop**, **Stop**, **Clear**, **Undo** | What a press does to its track. Undo undoes, a second press redoes. |
| **All**, **Clr all** | All tracks start or stop together; clear every track. |
| **Bank** | Changes between bank 1 and bank 2. |
| **Tap only** | No hold or double press. |
| *(a held effect switch)* | No label: holding a switch that works an effect for two seconds opens that effect's page on the board's screen (`docs/remote.md`, "Hold an effect switch to open its page"). |
| **Hold:**, **2x:** | What holding the switch, or pressing it twice quickly, does. **Undo/Clr** is undo, or clear when the track is stopped. |
| **Also on this press** | Extra actions the same press makes (on the RC-600: assigns). |
| **Combo**, **Does (combo)** | One press that does several things, usually on a spare switch. **Spare**: a switch with nothing of its own to do. |
| **Recs**, **Plays** | On a link: when the track starts to record, or to play. |
| **After Rec: Play, Dub** | After recording a track plays, or overdubs first. |
| **Rec start: Bar, Now** | A later track starts recording on the next bar, or at once. |
| **Tempo: Free, Guide, Tap** | The first loop always sets the tempo. Free: its bar count is whichever puts the tempo between 80 and 160 BPM. Guide: about how fast the song is, kept with the song, so a very slow or fast song is not counted at double or half speed (said Saved until 6 Dec 2026). Tap: tap the guide in. |
| **Try**, **Save**, **⋯** | Put the draft on the looper without saving; save it into the song; more choices. |

## Rig screen (3 Dec 2026)

| Label | Means |
|---|---|
| **Health: All good, Check, Fix first** | The worst of the health list: everything green, something amber, something red. |
| **Backup**, **Wi-Fi**, **Brightness**, **Clock**, **History**, **Audio**, **Spare drive**, **Crash recovery**, **Report**, **Demo** (front page buttons, 1 Jan 2027) | Each opens that card on its own page. **Audio** also shows the rig's facts, **Report** also has Tom's Notes. **Demo** is in the demo only. |
| **Tuner**, **Break music**, **Pages**, **Exp pedal**, **ENC 5** (chips on Tools, 1 Jan 2027) | Which one of the Tools cards is shown. |
| **1 ...**, **2 ...** (chips on the Amp page, 1 Jan 2027) | One chip for each amp in a chain with more than one, numbered in order with the capture's name. A dim chip is an amp that is switched off. |
| **Audio**, **DSP**, **Late**, **Pedal**, **Disk**, **Backup**, **Restore**, **Lock** | The health list's lines: the audio device, how busy the busiest block was, late blocks since the start, the board heard (the RC-600 is named only while one is plugged in), space for recordings, how old the newest backup is, a backup put back or waiting, the carry lock. |
| **Trend** | A health line: dropouts and seconds close to overload in the last 7 days against the 30 days before. Amber when they are coming more often (`docs/health-warning.md`). |
| **DROPOUT**, **SOUND LOST**, **DSP 180%**, **DSP x3** (top bar) | The health warning's chip. Red SOUND LOST: the interface is taking less sound than the sample rate calls for, so part of it is missing (use a bigger buffer). Red DROPOUT: a block of audio came late or the driver counted a dropout, so the sound may have clicked. Amber DSP 180%: a block used 175% or more of its time. Amber DSP x3: three blocks in a row ran over their time and together came as close. It goes by itself after 30 seconds. |
| **History**: **Day**, **Hrs**, **Drop**, **Hot s**, **Peak**, **Crash** | One row for each day the rig ran: hours with the audio open, dropouts, seconds close to overload, the busiest block, starts that came back after a crash. |
| **Audio**: **96k / 64**, **48k / 32** (card, 12 Dec 2026) | The emergency rate switch: 96 kHz with a buffer of 64 (Tom's standard) or 48 kHz with 32 (the fallback). Remembered for the next start; loops are cleared. |
| **Scarlett inputs** (Audio card and Audio tab, 12 Dec 2026) | On: the Scarlett's sockets land where songs and acts expect them (In 1 electric, In 2 vocal ...; `docs/linux-setup.md`, "The Scarlett's inputs"). Off: each socket as numbered. Shown only with a Scarlett. |
| **In 1** ... (everywhere a socket is named) | Since 12 Dec 2026 always the interface's own socket, as engraved on it. |
| **Clock**: **-1 h**, **+1 h**, **-1 min**, **+1 min**, **Reset** | Shifts the time the screens show; the computer's own clock is not changed. Reset takes the shift off. |
| **Shut down** (18 Dec 2026) | Shuts the rig computer down the ordinary way. **SHUTTING DOWN** then fills every screen: switch off at the wall once the rig's screen has gone dark. |
| **Day**, **Night**, **Saver** (top bar chip, and the Brightness card) | The screens' three brightness set-ups (`docs/brightness.md`). The chip goes between Day and Night with one tap. Saver is for running from a USB bank. |
| **Main**, **Sw scr** (Brightness) | How bright the main screen and the 18 small switch screens look, 10 to 100, in the set-up in use. |
| **Wake**, **For** | A touch on the board's screen or any knob lights a dimmed main screen up, for that many seconds after the last touch. Footswitches never wake it. |
| **Main by**: **Picture**, **DDC**, **Wire** | How the main screen is dimmed: the page darkening itself, the screen's own backlight down its HDMI lead, or a dimming wire from the controller's pin 7. |
| **Night by**: **Hand**, **Sunset**, **Time** | When Day turns to Night by itself: never, at sunset (worked out for Hobart from the date, no internet needed), or at the **Night at** time. Day comes back at sunrise. |
| **Night at** | The time Night begins when **Night by** is Time (7:00 pm to start with). |
| **BAT nn%** | Top bar, only with the battery wire fitted: about how full the battery pack is. Amber at 20% or under, red at 10%. A tap says the volts (`docs/brightness.md`, "The battery"). |
| **Saver by**: **Hand**, **Wire** | Wire: with the power sense wire fitted (controller pin 20), Saver comes on by itself when the mains goes and leaves when it returns. |
| **Sw scr by**: **Picture**, **Backlight** | How the small screens are dimmed: the controller darkening their picture, or a transistor on the controller's pin 6 switching their backlight. |
| **Recover** | A health line that is only there after a crash: what came back at this start (the song, how many loops), or amber when the drive will not take the loop files (`docs/crash-recovery.md`). |
| **Phone** | A health line only while a phone is plugged in with USB tethering: green when it carries the internet (song searches at a gig), plain when the home Wi-Fi does, amber when it has no internet yet or its addresses clash with the rig's Wi-Fi (`docs/rig-wifi.md`, "Internet from the phone"). |
| **Wi-Fi** | A health line that is only there once the rig's own Wi-Fi is set up: on the home Wi-Fi or the hotspot is on, with the tablet's address; amber when the hotspot would not start or there is no Wi-Fi (`docs/rig-wifi.md`). |
| **Spare** | A health line that is only there once a spare drive is set up: when it was last marked as good and which build it holds; amber when a copy did not finish, the drive is missing, the computer is running from the spare, or it is time to mark as good again (`docs/spare-drive.md`). |
| **Mark as good** | The spare drive: copy the whole rig as it is now (system, app, settings, songs, sounds) to the second drive inside the computer, to go back to later. |
| **Keep loops** | Crash recovery: copy each finished loop to the computer's drive, so it comes back, stopped, if the app crashes and starts again. |
| **Back up now** | Copy songs, presets, mixer set-ups and settings to the chosen drive, each file read back and checked. |
| **Put one back** | Pick a backup to put back. It goes in place when the app restarts; what was there is kept first as **Before restore**. |
| **Restart now**, **Forget it** | Close and open the app so a waiting backup goes in; or drop the waiting backup. |
| **Notes**, **Save notes** | Tom's notes for a later Claude: kept on the rig, backed up, and at the end of the report. |
| **In**, **Song** | Two more health lines (3 Dec 2026): every input in use has been heard since the start (or since **Check again**), and which song is loaded. |
| **Start-up check** | The page to look at before a gig: every health line as a big coloured tile. The board's screen opens it by itself each time the rig starts. |
| **READY**, **CHECK**, **FIX FIRST** | Across the top of the start-up check: all green, something amber, something red. |
| **OK**, **Check**, **Fix**, **Note** | The word on each tile: green, amber, red, grey. |
| **in 3** | On the In tile's meters: the input socket number. A tick means heard; **Full** (red) means it touched full scale, so turn that input's gain down. |
| **Check again** | Every input starts again unheard, so each one has to be played or spoken into again. |
| **Ready** | Leave the start-up check and go to the Looper. |
| **Gig mode** (card, 18 Dec 2026) and **GIG** (top bar chip) | On: nothing saved can be changed from the screens; Build and Switches are closed. Playing, faders, mutes, EQ, songs and the soundcheck controls work as normal. `docs/gig-mode.md`. Not the carry lock. |

## The Book screen (the songbook)

Added 19 Dec 2026 (`docs/songbook.md`).

| Label | Means |
| --- | --- |
| **Book** | The songbook: words and chords. Tablet and phone only, not the board's screen. |
| **☰** | Hides or shows the song column. |
| **A · capo 2** (the key button) | The key the song sounds in, and the capo. Opens **Key** (Transpose, Capo). |
| **Song's own** (Key, in a setlist) | Takes this setlist's own key off the song: it shows in its usual key again. |
| **▶ Scroll**, **■ in 7**, **■ 1:20 / 3:45** | Start the auto scroll; waiting, seconds to go; scrolling, time gone and the song's time. A tap stops it. |
| **A−**, **A+** | Smaller and bigger text, kept with the song. |
| **‹**, **›** | Previous and next song of the list showing. |
| **⋯** | The open song's menu: edit, key, scroll time, folders, setlist, sounds, delete. |
| **Full** / **Rig** | Hide the rig's top bar and screen buttons / bring them back. |
| **+ Add** | Bring songs in: write one, Ultimate Guitar, a Songbook Pro backup. |
| **Sets** | Setlists: the songs of one gig, in order. |
| **Folders** | Song lists for each act. A song can be in several. |
| **ver 2**, **★ 4.8 (1482)** | In an Ultimate Guitar search: the version's number, its star rating and how many people rated it. |
| **Sounds** | Which rig song (sounds and looper layout) opening this song loads. **Its own sounds** makes one for it. |

## A mixer channel's Order page

Added 3 Dec 2026 with Rearrange (`docs/mixer.md`, "Rearranging a channel").

| Label | Means |
| --- | --- |
| **Order** (a channel's page, top right) | The channel's processing blocks in the order the sound meets them, to move them. **Moving**, **▲ Here**, **▼ Here** as on the Effects Order page. |
| **⇅** (beside a channel's number) | This channel's blocks are not in the standard order. |
| **Standard** / **Rearranged** | The channel's order is the one it starts with, or has been changed. |
| **Reset** | Puts the standard order back (it asks first). |
| **IN · In 5 · Trim** | The channel's input and Trim: always first, cannot be moved. |
| **OUT · Loops · Fader · Sends** | Where loops leave and rejoin, then the fader and sends: always after the whole chain. |

## The Amp capture tab (laptop window)

| Label | Means |
| --- | --- |
| **What comes back** | **Direct**: the amp's (or amp pedal's) own output comes back into an input. **Mic on a cab**: a microphone on the amp's speaker does (13 Dec 2026). |
| **Match level** | Plays a quiet tone out of the chosen output into the guitar's input and sets **Test sound peak** so the test sound reaches the amp as loud as the guitar would. |
| **Check room noise** | Mic on a cab only: three seconds of the mic with nobody playing, to say whether the room is quiet enough. |

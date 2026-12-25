# Changelog

## 0.9.0

Your own one-shots on the pads, modulation, and a DAW channel for every pad.

- **One-shots.** Drop a sound file on any pad and the pad plays that file, as it was recorded. It has Start, End and Fade, and **Grains** turns it from the plain file into grains. **Files** in the pad panel shows your sample folders with their waves: click a sound to hear it on the chosen pad, or drag it onto any pad. The arrows beside the name step through the folder. The files are saved inside sessions and kits.
- **Modulation.** A Mod tab with five sources for the whole kit: Envelope, LFO 1, LFO 2, Random and Velocity. Drag a source onto a knob to connect it, and turn the dot at the knob to set how much.
- **DAW channels.** In the Mixer every pad, and what comes back from sends A and B, can go to a channel of its own in your DAW, named after the pad. Everything starts in Main, as before. A pad on its own channel skips Drive, Out's Level and the FX page. In VST3 a pad stays in Main until your DAW opens its channel. In AU and CLAP it leaves Main at once, so pick the channel on a track to hear it.
- **Tracks.** Beside Loop: drag out the four bars as one WAV for each pad that plays.
- **Swap pads.** Drag a pad onto another and the two trade places, with their sound, settings, steps, modulation and DAW channel.
- **All pads in colour.** Each row is a lane in its pad's colour, and only hits are boxes. A button turns the colours off.
- **Locks and Mod** have new pages, with every knob you can lock or modulate in view.
- **Random** in the top bar now rolls the pattern too, along with the sound and the pads, as one Undo. Right-click it to leave the pattern alone, as before.
- **Play** is on in a new Granular Drums. Right-click it to start with Play off.
- New top bar, pad header and step row, with icons.
- **Less CPU for the same sound, bit for bit**: about 20% less for the pads, and up to 30% less for a busy kit.
- Dropping a sound no longer makes the window flicker, and the start and end points go smoothly up to the edge.
- Undo also moves the start and end points in the window, and it keeps working after the window was closed in the middle of a drag.

Sessions and kits from before sound the same.

## 0.8.0

A Mixer with two send channels, and a Source mode that lets the recording decide more of the sound.

- **Mixer.** A new tab between Pads and Effects: a strip for every pad (Level, Pan, a meter, mute and solo), the Out section, and **two send channels, A and B**, with three places each for the five free effects. Every pad has its own amount for A and for B, after its Level. What comes back has a Return level, Pan, mute and solo, and goes through Out with the pads. DELAY and REVERB start at 100% Mix in a send.
- Both sends start empty. A send with no effect on is silent. Sends are saved with sessions and kits, and are in dragged-out loops and one-shots. Sessions and kits from before sound the same.
- **Character: Classic | Source**, a new switch in the Kit row. Classic is the sound as it was. In **Source** the recording decides more of it itself: no fixed transpose per pad, filters that rest where the recording's own low, middle and high ends are, and a body made of the slice's own notes in place of one sine.
- With Source and a sound of your own, the darkest slices go to the kicks and the brightest to the hats. Classic puts them back as they were. Kits and pads you rolled keep their slices.
- In Source the pad panel shows the slice's spectrum behind the filter, the cutoff you hear, and the notes of the body.
- Sessions and kits from before open as Classic and sound the same.
- **Lighter, for the same sound, bit for bit.** REVERB's springs, DELAY's BBD, Dub and Reverse, DIODE and the pads use less CPU. Effects you don't use take next to no memory, and All pads redraws only the steps that change while it plays.
- **Small fixes to the window.** Pad flags over the sample no longer cover each other, and pads that share a slice each show theirs. The two end handles are whole, buttons and rows line up, the effect cards have the mode beside the name, dotted times read "1/8 dot", and the knob under the mouse turns grey like the buttons do.
- The AU no longer crashes when a host asks it for a setting's current value as text.

## 0.7.0

Kit effects, and a lighter, smoother plug-in.

- **Kit effects.** A new **Pads | Effects** switch in the top bar. The Effects page has five slots after Out, for the whole kit, and starts empty: click a slot to pick one of the five free SpaceKidLabs signature effects (DIODE, PHASER, CHORUS, DELAY, REVERB). Each effect can be in the rack once. Every slot has a mode, a big knob, three small ones, Mix, on/off and ×. DELAY times and PHASER's Sync sweep follow the DAW's tempo, or the plug-in's with INT; PHASER's Hits mode moves with the drums.
- The effects are saved with the session and with kits. Kits and sessions from before open with the rack empty.
- Dragged-out loops and one-shots go through the kit effects too.
- **Uses about 40% less CPU** for the same sound, bit for bit: the grains only work on the ones that are playing.
- The window redraws less: the steps only when something in them changes, the pad pictures only for the pad that changed.
- Long kit names end in … inside the kit box instead of running under the arrows.
- In DAW mode the BPM box shows the DAW's tempo on grey, with the same outline as Play and DAW, instead of looking faded and broken.
- The effect menu opens where you click.

## 0.6.1

- The macOS installer is now signed with a Developer ID and notarized by Apple: it opens with no "unidentified developer" warning, and there is no Open Anyway step any more.
- The installer removes older copies of Granular Drums from ~/Library/Audio/Plug-Ins, so your DAW doesn't find two.

## 0.6.0

A new look, and dragging audio out that sounds like the plug-in.

- **New look.** The title in Space Grotesk with the SpaceKidLabs logo. A new top bar: ‹ kit › with Save and Random, the Sound menu named after the sound, and Play | BPM | INT/DAW as one control. Knobs under the envelope, filter and grains pictures, in each pad's colour. Grains drawn as dots: size, spray, density and reverse at a glance. Kit and Sweep share one box; **Out** has Drive, a Level fader and a stereo output meter. Numbered steps grouped in beats.
- **Mackity is always on**: its on/off switch is gone, **Drive** is its only control. Sessions saved with it off now play with it on (it is loudness-matched, so only the character changes).
- **INT / DAW** switches by click: INT plays at the plug-in's own tempo with Play, even inside a DAW. DAW follows the DAW (the default). Saved with the session and kept when kits change.
- **Drag out a Loop**: four bars of the pattern as you hear it, through Drive and Level, with mute and solo. It loops without a seam: tails from the end come round to the start. Steps with a chance are rolled for each bar. Named with the BPM.
- **Drag a pad** out of the pad grid for its one-shot as a WAV, through Drive and Level, tail not cut.
- **A dice on every row**, beside M and S, rolls a pattern for that pad only. It always gives the pad hits, and new ones.
- **Init** is the first kit: no sound, every control at its default, no steps.
- A new Granular Drums opens **empty**, showing where to drop your own sound. The Sound menu and the kits are one click away.
- Menus and tooltips are in the plug-in's look. Tooltips show now (they never did).
- New windows open at the size you last used. Saved sessions keep their own size.
- In the one-pad view, the pad's name, sound and a dot that lights while it plays sit left of the steps.

Sessions and kits from 0.5.x open the same.

## 0.5.1

- Changes to the pattern, the sound and the pads now mark the project as changed in your DAW, so saving keeps them. Some DAWs (Ableton Live among them) saved the old state before (#48).
- **Undo** now also takes back edits by hand: steps (a whole drag at once), velocity, chance and ratchet drags, locks, every knob and button, mute and solo, and a new selection on the waveform. Opening a project starts Undo afresh (#48).
- Projects open and save faster and are about a quarter smaller: the sound inside them is now stored in binary instead of as text. Projects from older versions still open. Projects saved with this version won't open in 0.5.0 (#48).
- A 32-bit float sample is now kept in the project as 24-bit FLAC instead of raw floats: about five times smaller (a 3-minute stereo sample went from 92 MB to 14 MB per instance). It differs from the file by at most one 24-bit step, far below hearing. Samples louder than 0 dB keep their level (#48).

## 0.5.0

- The Locks page shows which steps are on: on steps are solid, off steps empty. Clicking a step there only picks it, and an off step can hold locks too: they play once you turn the step on. A dot marks every step with locks (#44).
- Next to a pad's **Random sound** (it was called Randomise), **Random pattern** rolls just that pad's steps and **Clear** empties them. Both go into Undo (#45).
- **Shift-click** steps to pick several, across rows in All pads. Drag one of them on Velocity, Chance or Ratchet and they all move by the same amount; on Locks, a knob locks them all, and Clear locks clears them all. A plain click elsewhere drops the pick. Dragging a whole row is now **Cmd-drag** (Ctrl on Windows) (#46).
- Dragging one hit of a ratchet no longer moves the other hits with it (#47).

## 0.4.0

- Switching kits keeps your pattern playing: a kit brings its sound, pads and settings, not its groove. A factory kit's own pattern is still in the kit menu, under **Load with its pattern** (#38).
- **Randomise kit** also picks a new factory sound, then new pads, while the pattern keeps playing. Option-click (Alt-click) keeps the sound and only rolls the pads, as before (#36).
- **Undo** in the header (or Cmd+Z, Ctrl+Z on Windows) steps back through random rolls and clears: of the kit, a pad, the pattern or one row. It replaces the pattern's Back button (#39).
- Every sequencer row has **M** (mute) and **S** (solo). They are host parameters, saved with the session, and silence the pad for MIDI too. Right-click a row's name to randomise or clear just that row (#40).
- A step can lock every knob of its pad: attack, hold, decay, body, cutoff, resonance, drive, level and pan, as well as pitch and the grain settings. Choke and Mono stay with the pad (#41).
- Each hit of a ratchet has its own velocity, chance and locks: drag inside one slice of a ratcheted step to change that hit, or click it in Locks mode. Alt-drag changes the whole step again. Hits you haven't changed follow the first (#42).
- The pads and sequencer rows show each hit as it sounds, with its envelope, filter and grains, on one time scale, and follow the knobs as you turn them (#43).
- The factory sounds are installed once, in /Library/Application Support/SpaceKidLabs/Granular Drums/Sounds, instead of inside each plug-in, so the installer is much smaller (#37).

Sessions and kits from 0.3.x open the same.

## 0.3.2

- AU (Audio Unit) version, so Granular Drums runs in Logic Pro and GarageBand. The installer puts it in /Library/Audio/Plug-Ins/Components next to the VST3 and CLAP (#35).

The sound, the kits and the parameters are the same as 0.3.1.

## 0.3.1

- When a newer version is out, a banner at the bottom of the window, over the sequencer says so and links to its release page. It checks spacekidlabs.com at most once a day, never while the audio runs, and shows nothing when you're offline. **Not now** hides it until the next version; **Stop checking** turns it off.

The sound, the kits and the parameters are the same as 0.3.0.

## 0.3.0

- Eight factory kits, each a factory sound with its pads, settings and a pattern: Boom Bap, Four on the Floor, Trap Glass, Junkyard, Found Objects, Perc Ritual, Tape Haze and Noise Forge.
- A kit menu in the header, in place of Load kit: the factory kits, then yours, with < and > to step through them. It can still open a kit file from anywhere and show your kits folder.
- Save kit saves into ~/Library/Application Support/SpaceKidLabs/Granular Drums/Kits by default, so your kits show in the menu. The header shows the kit you loaded or saved last, until you load another sound.

## 0.2.0

- 32 more factory sounds, 40 in all: jams, synths, junk, noise, water, textures and processed recordings, for different timbres. A new instance still opens with the same one.

## 0.1.0

The first release. The list is against the earlier development builds.

- JUCE 8.0.17 and the VST3 SDK 3.8.0 (MIT). Reading malformed WAV and AIFF files no longer crashes.
- Eight factory sounds, under Sounds. A new instance opens with the first one; saved sessions keep theirs.
- The vendor is SpaceKidLabs, and the plug-in IDs and codes changed with it. Sessions made with earlier builds look for the old plug-in; keep that copy installed to open them.
- The four mod slots, the LFO and the resonator are gone (17 parameters). Sessions that used them still open and play without them; automation of those parameters does nothing.
- Files are loaded safely: the latest one dropped wins, and a file that can't be read, is empty or is longer than 10 minutes says so and leaves the kit alone.
- Moving the selection only changes the pads whose region leaves it, and moving it back brings the kit back.
- A session keeps its own exact copy of the sample (FLAC, or 32-bit float when FLAC isn't exact) and always uses it, even if the file on disk changed. The file's path is no longer stored, only its name.
- Velocity changes the loudness: half velocity is 9 dB softer, full velocity is as loud as before. Existing MIDI parts play with more dynamics.
- Mackity's loudness is matched: the drive and the on/off switch change the character only, and switching doesn't click. Its Level is now the output level whether Mackity is on or off (sessions saved with it off keep their level). Kits that relied on Mackity's extra loudness will be quieter.
- One Variation knob instead of drift, size, pitch and pan jitter: at 0 a pad repeats the same hit exactly. One Direct to Grains knob instead of layer balance, delay and detune. Old sessions open with the nearest settings; layer delay and detune are lost, and automation of the old parameters does nothing.
- Pads start where their texture is loudest, instead of on a fixed grid, and a region ends before anything louder than its start. Saved kits keep their regions.
- Pads have fixed roles: 1-4 kicks, 5-8 snares, 9-12 hats, 13-16 toms and percussion. The role sets pitch, sweep, filter and decay, and the pitch is only random when you randomise. Old kits open, but sound different.
- Attack and hold per pad, next to the decay. Sessions saved before get the old attack and no hold; their decays are shaped a little differently.
- A tuned sine (Body) under kicks and toms, available on every pad. Sessions saved before have none.
- Soft hits are darker, on every role.
- Level, pan and choke group per pad. The hats choke each other by default (not in sessions saved before).
- Grain size, spray, density and reverse per pad, instead of one setting for all. Saved sessions give every pad their old setting; automation of the old parameters does nothing.
- Cutoff, resonance and level-matched drive per pad, instead of one filter Q for all. The cutoff is where the role's filter rests after its sweep. Saved sessions keep their Q; they get the cutoffs of the roles.
- Velocity, chance and ratchets per step. Pick what the mouse edits above the grid: drag up and down for the value, sideways to take other steps along, with Shift for the whole row.
- The sequencer has its own Play button and follows the host only while it's on. A new instance starts with it off; saved sessions open with it on, as they played before.
- A step can lock the pad's pitch, grain size, spray, density or reverse for its hit. Locked steps show a dot.
- Randomise pattern plays each role as that role, with a density; Back returns the earlier pattern, also after Clear.
- Drag the pattern out as MIDI, and the kit as WAVs (32-bit float, whole tails, before the Mackity section). Steps with a chance under 50% and step locks aren't in the MIDI.
- Save kit and Load kit: a kit is one `.gdkit` file with its sound, settings and pattern, which can also be dropped on the window. A damaged file says so and leaves the kit alone.
- A new interface on one page: waveform, pads, every setting of the selected pad, and its 16 steps. All pads shows the whole pattern, and locks are edited in the pad's own settings. Pads show their pattern, and the flags on the waveform are the pads' starts. The window is at least 900 wide; sessions saved with a smaller one open at that size.
- A kit file loads when it's dropped on the window, not already when it's dragged over it.
- THIRD_PARTY.md lists the software in the plug-ins with its licences, and is inside the installed plug-ins.

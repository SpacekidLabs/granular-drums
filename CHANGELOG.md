# Changelog

## Unreleased

- The four mod slots, the LFO and the resonator are gone (17 parameters). Sessions that used them still open and play without them; automation of those parameters does nothing.
- Files are loaded safely: the latest one dropped wins, and a file that can't be read, is empty or is longer than 10 minutes says so and leaves the kit alone.
- Moving the selection only changes the pads whose region leaves it, and moving it back brings the kit back.
- A session keeps its own exact copy of the sample (FLAC, or 32-bit float when FLAC isn't exact) and always uses it, even if the file on disk changed. The file's path is no longer stored, only its name.
- Velocity changes the loudness: half velocity is 9 dB softer, full velocity is as loud as before. Existing MIDI parts play with more dynamics.

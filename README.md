# ChordDeck (VST3)

Give it a melody, get chords that fit it. Pick a mode (major, minor, dorian,
phrygian, lydian, mixolydian, harmonic minor) and a mood (uplifting, epic, happy,
sad, melancholic, dark, dreamy, tense), then **drag the chords onto a REAPER track**.

Its own plugin name and ID, so it can sit next to Trance Writer.

## Install (Windows)
1. Open the **Actions** tab of this repository and click the latest green run.
2. Under **Artifacts**, download **ChordDeck-VST3-Windows** and unzip it.
3. Copy the `ChordDeck.vst3` folder into `C:\Program Files\Common Files\VST3`.
4. In REAPER: Options > Preferences > Plug-ins > VST > **Re-scan**.

## Getting the melody in
- **REAPER**: reads the selected MIDI item (or, if none is selected, the first MIDI item on ChordDeck's track).
- **LISTEN**: press it, then play the melody (press play in REAPER, or play your keyboard). It stops by itself when REAPER stops or loops; or press **STOP**.
- **LOAD** or drop a `.mid` file onto the window.

## Using it
- Put ChordDeck on the melody's track, before your synth. **PLAY** sends the chords out with the transport, **THRU** lets your melody through too.
- **Click a chord** to hear it and see swaps underneath. **Right-click** a chord to lock it: **NEW IDEA** keeps locked chords and rewrites the rest. **BACK** undoes.
- **Complexity** goes from simple held triads (1) to rich 7ths/9ths with busy rhythms (5). **Rhythm AUTO** follows complexity; pick one to override.
- **Melody fit** decides how strictly chords follow the melody versus the mood.
- **DRAG** drops a MIDI item on a track. The pill next to it chooses what's in it: chords + bass, chords, bass, or everything plus the melody.
- **SAVE** writes the .mid to `Documents\ChordDeck`. Right-click SAVE opens that folder.
- Drag the bottom-right corner to resize. The size is remembered.
